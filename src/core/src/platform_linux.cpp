// Linux implementation of cyi/platform.hpp.
//
// - Folders follow XDG (docs/11-roadmap.md §2): user installations in ~/.local/opt, state in
//   ~/.local/share/cyinstaller; machine-wide ones in /opt and /var/lib/cyinstaller.
// - There is no registry: the registry functions keep the same keys and values in a JSON file of
//   the state folder (registry.json, one per scope). The engine's own records (the "Apps & features"
//   entry, used by repair to find a lost installation) and the undo of the transactions work as on
//   Windows; registry entries of a manifest are kept there and have no other effect.
// - Shortcuts are .desktop files; processes are found in /proc and closed with SIGTERM.
// - Command lines use the Windows quoting rules (quote_argument / split): the engine builds them
//   the same way on every system and they are split here into argv.

#include "cyi/platform.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/text.hpp"
#include "sys.hpp"

#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

extern char** environ;

namespace cyi {

using json = nlohmann::json;

// --- Command lines --------------------------------------------------------------------------------

std::wstring quote_argument(const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t       backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        out.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');
    return out + L"\"";
}

namespace {

// Splits a command line written with the Windows rules (the inverse of quote_argument).
std::vector<std::string> split_arguments(const std::wstring& line)
{
    std::vector<std::string> out;
    std::wstring             cur;
    bool                     in_quotes = false, have = false;
    for (size_t i = 0; i < line.size();) {
        const wchar_t c = line[i];
        if (c == L'\\') {
            size_t n = 0;
            while (i < line.size() && line[i] == L'\\') ++n, ++i;
            if (i < line.size() && line[i] == L'"') {
                cur.append(n / 2, L'\\');
                if (n % 2) {
                    cur += L'"';
                    ++i;
                }
            } else {
                cur.append(n, L'\\');
            }
            have = true;
            continue;
        }
        if (c == L'"') {
            if (in_quotes && i + 1 < line.size() && line[i + 1] == L'"') {   // "" inside quotes
                cur += L'"';
                i += 2;
                continue;
            }
            in_quotes = !in_quotes;
            have      = true;
            ++i;
            continue;
        }
        if (!in_quotes && (c == L' ' || c == L'\t')) {
            if (have) out.push_back(narrow(cur));
            cur.clear();
            have = false;
            ++i;
            continue;
        }
        cur += c;
        have = true;
        ++i;
    }
    if (have) out.push_back(narrow(cur));
    return out;
}

std::string shell_quote(const std::string& s)
{
    std::string out = "'";
    for (char c : s) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}

[[noreturn]] void throw_errno(const std::string& what, int err)
{
    throw Error(ExitCode::Error, what + ": " + std::strerror(err));
}

// argv for execve: the program, then the arguments of the Windows-style line.
struct Argv {
    std::vector<std::string> storage;
    std::vector<char*>       ptrs;
    Argv(const fs::path& exe, const std::wstring& args)
    {
        storage.push_back(exe.string());
        for (auto& a : split_arguments(args)) storage.push_back(std::move(a));
        for (auto& s : storage) ptrs.push_back(s.data());
        ptrs.push_back(nullptr);
    }
};

// The current environment plus `extra` (UTF-8 "K=V" strings for execve).
std::vector<std::string> environment_with(const std::vector<std::pair<std::wstring, std::wstring>>& extra)
{
    std::vector<std::string> env;
    for (char** e = environ; e && *e; ++e) {
        const std::string kv = *e;
        const std::string k  = kv.substr(0, kv.find('='));
        if (std::none_of(extra.begin(), extra.end(), [&](const auto& p) { return narrow(p.first) == k; })) env.push_back(kv);
    }
    for (const auto& [k, v] : extra) env.push_back(narrow(k) + "=" + narrow(v));
    return env;
}

// Starts a process with posix_spawn. `new_session`: its own session (detached from our terminal).
pid_t spawn(const fs::path& exe, const std::wstring& args, const fs::path& working_dir,
            const std::vector<std::pair<std::wstring, std::wstring>>& extra_env, int stdout_fd, bool new_session)
{
    Argv                     argv(exe, args);
    std::vector<std::string> env = environment_with(extra_env);
    std::vector<char*>       envp;
    for (auto& s : env) envp.push_back(s.data());
    envp.push_back(nullptr);

    // posix_spawn_file_actions_addchdir_np exists from glibc 2.29: looked up at run time, so that the
    // engine built on glibc 2.28 uses it where it exists. Without it, /bin/sh changes the folder.
    using AddChdir           = int (*)(posix_spawn_file_actions_t*, const char*);
    static const auto add_chdir = reinterpret_cast<AddChdir>(::dlsym(RTLD_DEFAULT, "posix_spawn_file_actions_addchdir_np"));
    fs::path          program   = exe;
    if (!working_dir.empty() && !add_chdir) {
        std::vector<std::string> wrapped = {"/bin/sh", "-c", "cd -- \"$1\" || exit 127; shift; exec \"$@\"", "sh", working_dir.string()};
        wrapped.insert(wrapped.end(), argv.storage.begin(), argv.storage.end());
        argv.storage = std::move(wrapped);
        argv.ptrs.clear();
        for (auto& a : argv.storage) argv.ptrs.push_back(a.data());
        argv.ptrs.push_back(nullptr);
        program = "/bin/sh";
    }

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (!working_dir.empty() && add_chdir) add_chdir(&actions, working_dir.c_str());
    if (stdout_fd >= 0) {
        posix_spawn_file_actions_adddup2(&actions, stdout_fd, STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&actions, stdout_fd, STDERR_FILENO);
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    }
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    // A captured program gets its own process group: a timeout kills the whole group. One that keeps
    // our terminal (pkexec asking a password in a console, a delegated engine) stays in our group: in a
    // background group, reading the terminal would stop it for good, and Ctrl+C would not reach it.
    short flags = stdout_fd >= 0 ? POSIX_SPAWN_SETPGROUP : 0;
    if (new_session) flags = POSIX_SPAWN_SETSID;
    posix_spawnattr_setflags(&attr, flags);
    posix_spawnattr_setpgroup(&attr, 0);

    pid_t     pid = 0;
    const int rc  = posix_spawn(&pid, program.c_str(), &actions, &attr, argv.ptrs.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    if (rc != 0) throw_errno("cannot start " + path_to_utf8(exe), rc);
    return pid;
}

int wait_exit_code(pid_t pid, const std::function<void()>& while_waiting = {})
{
    int  status = 0;
    bool reaped = false;
    if (while_waiting) {
        for (;;) {
            const pid_t r = ::waitpid(pid, &status, WNOHANG);
            if (r == pid) reaped = true;
            if (r == pid || (r < 0 && errno != EINTR)) break;
            while_waiting();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    } else {
        pid_t r = 0;
        while ((r = ::waitpid(pid, &status, 0)) < 0 && errno == EINTR) {
        }
        reaped = r == pid;
    }
    if (!reaped) return -1;   // its exit code is unknown: never reported as a success
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
}

bool sandbox_flag(const char* name) { return sandbox_root() && env_var(name).value_or("") == "1"; }

fs::path home_dir()
{
    if (const auto u = invoking_user()) return u->home;   // root for someone: their home folder
    if (auto h = env_var("HOME"); h && !h->empty()) return fs::path(*h);
    if (const passwd* pw = ::getpwuid(::getuid())) return fs::path(pw->pw_dir);
    return fs::path("/tmp");
}

fs::path xdg(const char* var, const fs::path& fallback)
{
    if (auto v = env_var(var); v && !v->empty() && fs::path(*v).is_absolute()) return fs::path(*v);
    return fallback;
}

// A folder of the person as the desktop names it (xdg-user-dirs: <config>/user-dirs.dirs), for
// instance XDG_DESKTOP_DIR="$HOME/Bureau" on a French session. `fallback` when it is not set there.
fs::path xdg_user_dir(const fs::path& config_home, const fs::path& home, const char* name, const fs::path& fallback)
{
    std::ifstream in(config_home / "user-dirs.dirs");
    std::string   line;
    const std::string key = std::string(name) + "=";
    while (std::getline(in, line)) {
        const size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line.compare(start, key.size(), key) != 0) continue;
        std::string value = line.substr(start + key.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' ' || value.back() == '\t')) value.pop_back();
        if (value.size() < 2 || value.front() != '"' || value.back() != '"') continue;
        value = value.substr(1, value.size() - 2);
        std::string path;
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '\\' && i + 1 < value.size()) path += value[++i];
            else path += value[i];
        }
        fs::path dir;
        if (path.rfind("$HOME/", 0) == 0) dir = home / path.substr(6);
        else if (!path.empty() && path.front() == '/') dir = path;
        // "$HOME" alone, or "$HOME/": the folder is disabled on this desktop.
        if (!dir.empty() && dir.lexically_normal() != home.lexically_normal()) return dir;
    }
    return fallback;
}

} // namespace

std::wstring current_arguments()
{
    std::ifstream in("/proc/self/cmdline", std::ios::binary);
    std::string   all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::wstring  out;
    size_t        start = all.find('\0');   // skip argv[0]
    while (start != std::string::npos && start + 1 < all.size()) {
        const size_t end = all.find('\0', start + 1);
        out += (out.empty() ? L"" : L" ") + quote_argument(widen(all.substr(start + 1, end - start - 1)));
        start = end;
    }
    return out;
}

std::pair<fs::path, std::wstring> split_command_line(const std::wstring& command_line)
{
    auto parts = split_arguments(command_line);
    if (parts.empty()) return {};
    std::wstring rest;
    for (size_t i = 1; i < parts.size(); ++i) rest += (rest.empty() ? L"" : L" ") + quote_argument(widen(parts[i]));
    return {path_from_utf8(parts[0]), rest};
}

// --- Folders --------------------------------------------------------------------------------------

std::optional<fs::path> sandbox_root()
{
    auto s = env_var("CYI_SANDBOX");
    if (!s || s->empty()) return std::nullopt;
    return normalize_path(fs::absolute(path_from_utf8(*s)));
}

KnownFolders known_folders(Scope scope)
{
    const bool     machine = scope == Scope::Machine;
    const auto     sandbox = sandbox_root();
    const fs::path root    = sandbox ? *sandbox : fs::path("/");
    const fs::path home    = sandbox ? root / "home" : home_dir();
    const auto     user    = [&](const char* var, const fs::path& fallback) { return sandbox ? fallback : xdg(var, fallback); };

    KnownFolders k;
    k.home         = home;
    k.appdata      = user("XDG_CONFIG_HOME", home / ".config");
    k.localappdata = user("XDG_DATA_HOME", home / ".local/share");
    k.programfiles = root / "opt";
    k.programs     = machine ? k.programfiles : home / ".local/opt";
    k.programdata  = root / "var/lib";
    // The names the desktop gave them (~/Bureau on a French session), not always "Desktop"/"Documents".
    k.documents    = sandbox ? home / "Documents" : xdg_user_dir(k.appdata, home, "XDG_DOCUMENTS_DIR", home / "Documents");
    k.desktop      = sandbox ? home / "Desktop" : xdg_user_dir(k.appdata, home, "XDG_DESKTOP_DIR", home / "Desktop");
    k.startmenu    = machine ? root / "usr/local/share/applications" : k.localappdata / "applications";
    k.startup      = machine ? root / "etc/xdg/autostart" : k.appdata / "autostart";
    k.temp         = sandbox ? root / "tmp" : fs::path(env_var("TMPDIR").value_or("/tmp"));
    k.cyi_state    = machine ? k.programdata / "cyinstaller" : k.localappdata / "cyinstaller";
    k.cache_home   = user("XDG_CACHE_HOME", home / ".cache");
    k.state_home   = user("XDG_STATE_HOME", home / ".local/state");
    return k;
}

ProtectedFolders protected_folders(Scope scope)
{
    ProtectedFolders pf;
    for (Scope s : {Scope::User, Scope::Machine}) {
        const KnownFolders k = known_folders(s);
        for (const auto* p : {&k.programs, &k.appdata, &k.localappdata, &k.documents, &k.desktop, &k.startmenu, &k.startup,
                              &k.home, &k.temp, &k.cyi_state, &k.cache_home, &k.state_home})
            if (!p->empty()) pf.known.push_back(*p);
        for (const auto* p : {&k.programfiles, &k.programdata}) pf.roots.push_back(*p);
    }
    for (const char* sys_dir : {"/bin", "/boot", "/dev", "/etc", "/lib", "/lib64", "/proc", "/sbin", "/sys", "/usr", "/var"})
        pf.system.push_back(sys_dir);
    pf.roots.push_back("/usr/local/share/applications");
    (void)scope;
    return pf;
}

bool is_elevated() { return ::geteuid() == 0; }

std::optional<InvokingUser> invoking_user()
{
    if (::geteuid() != 0 || sandbox_root()) return std::nullopt;
    std::optional<std::string> uid = env_var("PKEXEC_UID");
    if (!uid || uid->empty()) uid = env_var("SUDO_UID");
    if (!uid || uid->empty() || uid->find_first_not_of("0123456789") != std::string::npos || uid->size() > 9) return std::nullopt;
    const passwd* pw = ::getpwuid(static_cast<uid_t>(std::stoul(*uid)));
    if (!pw || pw->pw_uid == 0 || !pw->pw_dir || !*pw->pw_dir) return std::nullopt;
    return InvokingUser{static_cast<uint32_t>(pw->pw_uid), static_cast<uint32_t>(pw->pw_gid), pw->pw_name, fs::path(pw->pw_dir)};
}

void give_back_to_user(const fs::path& path)
{
    const auto user = invoking_user();
    if (!user || path.empty()) return;
    const fs::path home = normalize_path(user->home);
    const fs::path p    = normalize_path(fs::absolute(path));
    if (p == home || !path_is_within(p, home)) return;
    const auto give = [&](const fs::path& f) {
        struct stat st {};
        if (::lstat(f.c_str(), &st) == 0 && st.st_uid == 0 && ::lchown(f.c_str(), user->uid, user->gid) != 0) {
            // left to root: the person can still read it
        }
    };
    std::error_code ec;
    if (fs::is_directory(fs::symlink_status(p, ec))) {
        for (auto it = fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            give(it->path());   // links are changed themselves (lchown), never followed
    }
    for (fs::path f = p; f != home && path_is_within(f, home); f = f.parent_path()) give(f);
}

void give_back_user_folders()
{
    if (!invoking_user()) return;
    const KnownFolders k = known_folders(Scope::User);
    for (const fs::path& dir : {k.cyi_state, k.cache_home / "cyinstaller", k.state_home / "cyinstaller"}) {
        std::error_code ec;
        if (fs::exists(dir, ec)) give_back_to_user(dir);
    }
}

void prepare_process()
{
    if (::geteuid() == 0) ::umask(022);   // installed files readable by every user
    // The program that reads our output may go away (an application that started its updater through
    // a pipe, then quit as asked): the next write must fail quietly, not kill the update half-way.
    ::signal(SIGPIPE, SIG_IGN);
    // Children are waited for: with SIGCHLD ignored (inherited from the program that started us),
    // waitpid would fail and every child would look successful.
    ::signal(SIGCHLD, SIG_DFL);
}

fs::path current_executable()
{
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec);
}

std::string system_arch()
{
    utsname u{};
    if (::uname(&u) != 0) return "x64";
    const std::string m = u.machine;
    if (m == "aarch64" || m == "arm64") return "arm64";
    if (m == "x86_64" || m == "amd64") return "x64";
    return m;
}

std::string os_name() { return "linux"; }

// --- Shortcuts ------------------------------------------------------------------------------------

std::string shortcut_extension() { return ".desktop"; }

namespace {

// Exec= quoting of the Desktop Entry specification.
std::string desktop_quote(const std::string& s)
{
    if (s.find_first_of(" \t\n\"'\\><~|&;$*?#()`") == std::string::npos && !s.empty()) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

std::string desktop_value(std::string s)
{
    std::replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

} // namespace

void create_shortcut(const ShortcutSpec& spec)
{
    std::string exec = desktop_quote(spec.target.string());
    for (const auto& a : split_arguments(spec.arguments)) exec += " " + desktop_quote(a);
    std::ostringstream d;
    d << "[Desktop Entry]\n"
      << "Type=Application\n"
      << "Version=1.5\n"
      << "Name=" << desktop_value(spec.link.stem().string()) << "\n"
      << "Exec=" << exec << "\n";
    if (!spec.working_dir.empty()) d << "Path=" << spec.working_dir.string() << "\n";
    // A Windows icon ("app.exe,0") means nothing here: only image files are kept.
    const std::string ext = to_lower_ascii(spec.icon.extension().string());
    if (ext == ".png" || ext == ".svg" || ext == ".xpm") d << "Icon=" << spec.icon.string() << "\n";
    if (!spec.description.empty()) d << "Comment=" << desktop_value(narrow(spec.description)) << "\n";
    d << "Terminal=false\n";
    write_text_atomic(spec.link, d.str());
    ::chmod(spec.link.c_str(), 0755);   // a launcher on the desktop must be executable to be trusted
    give_back_to_user(spec.link);
}

// --- freedesktop.org integrations ---------------------------------------------------------------------

namespace {

struct DesktopDirs {
    fs::path applications, mime, mimeapps, bin;
};

DesktopDirs desktop_dirs(Scope scope)
{
    const KnownFolders k       = known_folders(scope);
    const auto         sandbox = sandbox_root();
    if (scope == Scope::Machine) {
        const fs::path root = sandbox ? *sandbox : fs::path("/");
        return {root / "usr/local/share/applications", root / "usr/local/share/mime", {}, root / "usr/local/bin"};
    }
    return {k.startmenu, k.localappdata / "mime", k.appdata / "mimeapps.list", k.home / ".local/bin"};
}

std::string xml_escape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

// Exec= of a handler: "%1" of the Windows-style command becomes the field code (%f or %u).
std::string handler_exec(const std::wstring& command, const char* field)
{
    std::string exec;
    bool        has_field = false;
    for (const auto& a : split_arguments(command)) {
        std::string part = a;
        if (const size_t pos = part.find("%1"); pos != std::string::npos) {
            exec += (exec.empty() ? "" : " ") + std::string(field);   // a field code stands alone
            has_field = true;
            continue;
        }
        exec += (exec.empty() ? "" : " ") + desktop_quote(part);
    }
    if (!has_field) exec += std::string(" ") + field;
    return exec;
}

json file_record(const fs::path& p) { return {{"type", "file"}, {"path", path_to_utf8(p)}}; }

fs::path write_handler(const DesktopDirs& d, const DesktopHandler& h, const std::string& mime, const char* field)
{
    const fs::path file = d.applications / (h.app_id + "-" + h.name + ".desktop");
    std::ostringstream s;
    s << "[Desktop Entry]\nType=Application\nVersion=1.5\nName=" << desktop_value(h.app_name) << "\n"
      << "Exec=" << handler_exec(h.command, field) << "\n"
      << "MimeType=" << mime << ";\nNoDisplay=true\nTerminal=false\n";
    const std::string ext = to_lower_ascii(h.icon.extension().string());
    if (ext == ".png" || ext == ".svg" || ext == ".xpm") s << "Icon=" << h.icon.string() << "\n";
    write_text_atomic(file, s.str());
    return file;
}

// [Default Applications] of mimeapps.list: the current handler of `mime`, or empty.
std::string read_default(const fs::path& mimeapps, const std::string& mime)
{
    std::ifstream in(mimeapps);
    bool          section = false;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.front() == '[') {
            section = line.rfind("[Default Applications]", 0) == 0;
            continue;
        }
        if (section && line.rfind(mime + "=", 0) == 0) {
            std::string v = line.substr(mime.size() + 1);
            return v.substr(0, v.find(';'));
        }
    }
    return {};
}

// Sets (or removes, with an empty desktop) the default handler of `mime` in mimeapps.list.
void write_default(const fs::path& mimeapps, const std::string& mime, const std::string& desktop)
{
    std::vector<std::string> lines;
    {
        std::ifstream in(mimeapps);
        for (std::string line; std::getline(in, line);) lines.push_back(line);
    }
    bool   section = false, done = desktop.empty();
    size_t section_end = lines.size(), section_start = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!lines[i].empty() && lines[i].front() == '[') {
            if (section) section_end = i;
            section = lines[i].rfind("[Default Applications]", 0) == 0;
            if (section) section_start = i;
            continue;
        }
        if (section && lines[i].rfind(mime + "=", 0) == 0) {
            if (desktop.empty()) lines[i] = "\x01";   // removed below
            else lines[i] = mime + "=" + desktop + ";";
            done = true;
        }
    }
    if (!done) {
        if (section_start == lines.size()) {
            lines.push_back("[Default Applications]");
            lines.push_back(mime + "=" + desktop + ";");
        } else {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(std::min(section_end, lines.size())), mime + "=" + desktop + ";");
        }
    }
    std::string out;
    for (const auto& l : lines)
        if (l != "\x01") out += l + "\n";
    write_text_atomic(mimeapps, out);
}

} // namespace

bool uses_registry_integrations() { return false; }

DesktopResult desktop_file_association(Scope scope, const DesktopHandler& handler, const std::string& extension,
                                       const std::string& prog_id, const std::string& description)
{
    const DesktopDirs d = desktop_dirs(scope);
    std::string       mime_name = to_lower_ascii(prog_id);
    std::replace(mime_name.begin(), mime_name.end(), '.', '-');
    const std::string mime = "application/x-" + mime_name;
    DesktopResult     r;

    const fs::path xml = d.mime / "packages" / (handler.app_id + "-" + mime_name + ".xml");
    write_text_atomic(xml, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                           "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
                           "  <mime-type type=\"" + mime + "\">\n"
                           "    <comment>" + xml_escape(description) + "</comment>\n"
                           "    <glob pattern=\"*" + xml_escape(extension) + "\"/>\n"
                           "  </mime-type>\n"
                           "</mime-info>\n");
    r.records.push_back(file_record(xml));
    DesktopHandler h = handler;
    h.name           = "open-" + mime_name;
    r.records.push_back(file_record(write_handler(d, h, mime, "%f")));
    return r;
}

DesktopResult desktop_url_scheme(Scope scope, const DesktopHandler& handler, const std::string& scheme)
{
    const DesktopDirs d    = desktop_dirs(scope);
    const std::string mime = "x-scheme-handler/" + scheme;
    DesktopHandler    h    = handler;
    h.name                 = "url-" + scheme;
    const std::string desktop = h.app_id + "-" + h.name + ".desktop";
    DesktopResult     r;
    if (!d.mimeapps.empty()) {
        const std::string current = read_default(d.mimeapps, mime);
        if (!current.empty() && current != desktop) {
            r.warnings.push_back("URL scheme \"" + scheme + ":\" is already registered by another application: skipped");
            return r;
        }
    }
    r.records.push_back(file_record(write_handler(d, h, mime, "%u")));
    if (!d.mimeapps.empty()) {
        write_default(d.mimeapps, mime, desktop);
        r.records.push_back({{"type", "mime_default"}, {"mime", mime}, {"desktop", desktop}, {"file", path_to_utf8(d.mimeapps)}});
    }
    return r;
}

DesktopResult desktop_path_links(Scope scope, const fs::path& dir)
{
    const DesktopDirs d = desktop_dirs(scope);
    DesktopResult     r;
    std::error_code   ec;
    fs::create_directories(d.bin, ec);
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        struct stat st {};
        if (::stat(e.path().c_str(), &st) != 0 || !S_ISREG(st.st_mode) || !(st.st_mode & S_IXUSR)) continue;
        const fs::path link = d.bin / e.path().filename();
        std::error_code lec;
        if (fs::is_symlink(link, lec) && fs::read_symlink(link, lec) == e.path()) {
            r.records.push_back(file_record(link));   // already ours
            continue;
        }
        if (fs::exists(fs::symlink_status(link, lec))) {
            r.warnings.push_back(path_to_utf8(link) + " already exists: not replaced");
            continue;
        }
        fs::create_symlink(e.path(), link, lec);
        if (lec) r.warnings.push_back("cannot create " + path_to_utf8(link) + ": " + lec.message());
        else r.records.push_back(file_record(link));
    }
    return r;
}

void remove_desktop_record(const json& record)
{
    const std::string type = record.value("type", "");
    if (type == "file") {
        ::unlink(path_from_utf8(record.value("path", "")).c_str());
    } else if (type == "mime_default") {
        const fs::path file = path_from_utf8(record.value("file", ""));
        if (read_default(file, record.value("mime", "")) == record.value("desktop", "")) write_default(file, record.value("mime", ""), "");
    }
}

bool desktop_record_present(const json& record)
{
    if (record.value("type", "") != "file") return true;   // a default handler may be changed by the user
    std::error_code ec;
    return fs::exists(fs::symlink_status(path_from_utf8(record.value("path", "")), ec));
}

// --- Registry (emulated in registry.json) -----------------------------------------------------------

namespace {

std::mutex g_registry_mutex;

fs::path registry_file(const std::string& hive)
{
    return known_folders(hive == "HKLM" ? Scope::Machine : Scope::User).cyi_state / "registry.json";
}

json load_hive(const std::string& hive)
{
    std::error_code ec;
    const fs::path  f = registry_file(hive);
    if (!fs::exists(f, ec)) return json{{"keys", json::object()}, {"values", json::object()}};
    try {
        return read_json_file(f);
    } catch (const std::exception&) {
        return json{{"keys", json::object()}, {"values", json::object()}};
    }
}

void save_hive(const std::string& hive, const json& data) { write_json_atomic(registry_file(hive), data); }

std::vector<std::string> key_parts(const std::string& key)
{
    std::vector<std::string> parts;
    std::string              cur;
    for (char c : key) {
        if (c == '/' || c == '\\') {
            if (!cur.empty()) parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

// Children are matched without case, like the Windows registry.
json* find_child(json& node, const std::string& name)
{
    for (auto& [k, v] : node["keys"].items())
        if (iequals(k, name)) return &v;
    return nullptr;
}

json* find_key(json& root, const std::string& key, bool create)
{
    json* node = &root;
    for (const auto& part : key_parts(key)) {
        json* child = find_child(*node, part);
        if (!child) {
            if (!create) return nullptr;
            (*node)["keys"][part] = json{{"keys", json::object()}, {"values", json::object()}};
            child                 = &(*node)["keys"][part];
        }
        node = child;
    }
    return node;
}

json* find_value(json& key, std::string_view name)
{
    for (auto& [k, v] : key["values"].items())
        if (iequals(k, std::string(name))) return &v;
    return nullptr;
}

template <typename F>
auto with_hive(const std::string& hive, bool write, F&& f)
{
    std::lock_guard lock(g_registry_mutex);
    json            root = load_hive(hive);
    if constexpr (std::is_void_v<decltype(f(root))>) {
        f(root);
        if (write) save_hive(hive, root);
    } else {
        auto result = f(root);
        if (write) save_hive(hive, root);
        return result;
    }
}

} // namespace

RegistryLocation registry_location(Scope scope, std::string_view key)
{
    return {scope == Scope::Machine ? "HKLM" : "HKCU", std::string(key)};
}

RegistryLocation registry_location_absolute(std::string_view path)
{
    std::string p(path);
    std::replace(p.begin(), p.end(), '\\', '/');
    const size_t      slash = p.find('/');
    const std::string hive  = to_lower_ascii(p.substr(0, slash));
    const std::string rest  = slash == std::string::npos ? "" : p.substr(slash + 1);
    if (hive == "hkcu" || hive == "hkey_current_user") return registry_location(Scope::User, rest);
    if (hive == "hklm" || hive == "hkey_local_machine") return registry_location(Scope::Machine, rest);
    throw Error(ExitCode::InvalidManifest, "unsupported registry path \"" + std::string(path) + "\" (use HKCU/ or HKLM/)");
}

RegistryLocation write_uninstall_entry(Scope scope, const UninstallEntry& e)
{
    const RegistryLocation loc = registry_location(scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + e.app_id);
    delete_registry_key(loc);
    for (const auto& [name, value] : std::initializer_list<std::pair<const char*, const std::string*>>{
             {"DisplayName", &e.display_name},         {"DisplayVersion", &e.display_version}, {"Publisher", &e.publisher},
             {"DisplayIcon", &e.display_icon},         {"InstallLocation", &e.install_location},
             {"URLInfoAbout", &e.url_info_about},      {"UninstallString", &e.uninstall_string},
             {"QuietUninstallString", &e.quiet_uninstall_string}, {"ModifyPath", &e.modify_path}})
        if (!value->empty()) registry_set_string(loc, name, *value);
    registry_set_string(loc, "InstallDate", utc_now_iso8601().substr(0, 10));
    registry_set_dword(loc, "EstimatedSize", e.estimated_size_kb);
    registry_set_dword(loc, "NoModify", e.modify_path.empty() ? 1 : 0);
    registry_set_dword(loc, "NoRepair", 1);
    return loc;
}

bool registry_key_exists(const RegistryLocation& loc)
{
    return with_hive(loc.hive, false, [&](json& root) { return find_key(root, loc.key, false) != nullptr; });
}

void delete_registry_key(const RegistryLocation& loc)
{
    with_hive(loc.hive, true, [&](json& root) {
        auto parts = key_parts(loc.key);
        if (parts.empty()) return;
        const std::string leaf = parts.back();
        parts.pop_back();
        std::string parent_key;
        for (const auto& p : parts) parent_key += p + "/";
        if (json* parent = find_key(root, parent_key, false))
            for (auto it = (*parent)["keys"].begin(); it != (*parent)["keys"].end(); ++it)
                if (iequals(it.key(), leaf)) {
                    (*parent)["keys"].erase(it);
                    break;
                }
    });
}

void registry_set_string(const RegistryLocation& loc, std::string_view name, const std::string& value, bool expandable)
{
    with_hive(loc.hive, true, [&](json& root) {
        json* key = find_key(root, loc.key, true);
        if (json* v = find_value(*key, name)) *v = json{{"type", expandable ? "REG_EXPAND_SZ" : "REG_SZ"}, {"data", value}};
        else (*key)["values"][std::string(name)] = json{{"type", expandable ? "REG_EXPAND_SZ" : "REG_SZ"}, {"data", value}};
    });
}

void registry_set_dword(const RegistryLocation& loc, std::string_view name, uint32_t value)
{
    with_hive(loc.hive, true, [&](json& root) {
        json* key = find_key(root, loc.key, true);
        if (json* v = find_value(*key, name)) *v = json{{"type", "REG_DWORD"}, {"data", value}};
        else (*key)["values"][std::string(name)] = json{{"type", "REG_DWORD"}, {"data", value}};
    });
}

std::optional<std::string> registry_get_string(const RegistryLocation& loc, std::string_view name)
{
    return with_hive(loc.hive, false, [&](json& root) -> std::optional<std::string> {
        json* key = find_key(root, loc.key, false);
        json* v   = key ? find_value(*key, name) : nullptr;
        if (!v || !(*v)["data"].is_string()) return std::nullopt;
        return (*v)["data"].get<std::string>();
    });
}

bool registry_value_exists(const RegistryLocation& loc, std::string_view name)
{
    return with_hive(loc.hive, false, [&](json& root) {
        json* key = find_key(root, loc.key, false);
        return key && find_value(*key, name) != nullptr;
    });
}

void registry_delete_value(const RegistryLocation& loc, std::string_view name)
{
    with_hive(loc.hive, true, [&](json& root) {
        json* key = find_key(root, loc.key, false);
        if (!key) return;
        for (auto it = (*key)["values"].begin(); it != (*key)["values"].end(); ++it)
            if (iequals(it.key(), std::string(name))) {
                (*key)["values"].erase(it);
                break;
            }
    });
}

bool registry_key_is_empty(const RegistryLocation& loc)
{
    return with_hive(loc.hive, false, [&](json& root) {
        json* key = find_key(root, loc.key, false);
        return !key || ((*key)["keys"].empty() && (*key)["values"].empty());
    });
}

std::optional<json> registry_snapshot(const RegistryLocation& loc)
{
    return with_hive(loc.hive, false, [&](json& root) -> std::optional<json> {
        json* key = find_key(root, loc.key, false);
        if (!key) return std::nullopt;
        return *key;
    });
}

void registry_restore(const RegistryLocation& loc, const json& snapshot)
{
    delete_registry_key(loc);
    with_hive(loc.hive, true, [&](json& root) { *find_key(root, loc.key, true) = snapshot; });
}

std::optional<json> registry_value_snapshot(const RegistryLocation& loc, std::string_view name)
{
    return with_hive(loc.hive, false, [&](json& root) -> std::optional<json> {
        json* key = find_key(root, loc.key, false);
        json* v   = key ? find_value(*key, name) : nullptr;
        if (!v) return std::nullopt;
        return *v;
    });
}

void registry_value_restore(const RegistryLocation& loc, std::string_view name, const std::optional<json>& snapshot)
{
    registry_delete_value(loc, name);
    if (!snapshot) return;
    with_hive(loc.hive, true, [&](json& root) { (*find_key(root, loc.key, true))["values"][std::string(name)] = *snapshot; });
}

std::optional<std::string> registry_read_value(const RegistryLocation& loc, std::string_view name, RegistryView)
{
    return with_hive(loc.hive, false, [&](json& root) -> std::optional<std::string> {
        json* key = find_key(root, loc.key, false);
        json* v   = key ? find_value(*key, name) : nullptr;
        if (!v) return std::nullopt;
        const json& d = (*v)["data"];
        return d.is_string() ? d.get<std::string>() : d.dump();
    });
}

std::vector<std::string> registry_value_names(const RegistryLocation& loc, RegistryView)
{
    return with_hive(loc.hive, false, [&](json& root) {
        std::vector<std::string> names;
        if (json* key = find_key(root, loc.key, false))
            for (auto& [k, v] : (*key)["values"].items()) names.push_back(k);
        return names;
    });
}

std::vector<std::string> registry_subkey_names(const RegistryLocation& loc, RegistryView)
{
    return with_hive(loc.hive, false, [&](json& root) {
        std::vector<std::string> names;
        if (json* key = find_key(root, loc.key, false))
            for (auto& [k, v] : (*key)["keys"].items()) names.push_back(k);
        return names;
    });
}

// --- Files and programs ---------------------------------------------------------------------------

std::string file_version(const fs::path&) { return {}; }

std::optional<std::string> authenticode_signer(const fs::path&) { return std::nullopt; }

fs::path find_in_path(const std::string& program)
{
    if (program.find('/') != std::string::npos) return ::access(program.c_str(), X_OK) == 0 ? fs::path(program) : fs::path();
    std::stringstream dirs(env_var("PATH").value_or("/usr/local/bin:/usr/bin:/bin"));
    for (std::string dir; std::getline(dirs, dir, ':');) {
        if (dir.empty()) continue;
        const fs::path candidate = fs::path(dir) / program;
        if (::access(candidate.c_str(), X_OK) == 0) return candidate;
    }
    return {};
}

RegistryLocation environment_location(Scope scope) { return registry_location(scope, "Environment"); }

void notify_environment_changed() {}

void notify_associations_changed()
{
    for (Scope s : {Scope::User, Scope::Machine}) {
        if (s == Scope::Machine && !is_elevated() && !sandbox_root()) continue;
        if (s == Scope::User && invoking_user()) continue;   // root for someone: their caches stay theirs
        const DesktopDirs d = desktop_dirs(s);
        std::error_code   ec;
        RunOptions        o;
        o.timeout = std::chrono::seconds(30);
        if (fs::is_directory(d.mime / "packages", ec))
            if (const fs::path tool = find_in_path("update-mime-database"); !tool.empty())
                run_captured(tool, quote_argument(d.mime.wstring()), o);
        if (fs::is_directory(d.applications, ec))
            if (const fs::path tool = find_in_path("update-desktop-database"); !tool.empty())
                run_captured(tool, quote_argument(d.applications.wstring()), o);
    }
}

// --- Processes --------------------------------------------------------------------------------------

namespace {

// A program run by a user-mode emulator (qemu-user through binfmt_misc, FEX, box64: another architecture)
// shows the emulator in /proc/<pid>/exe; the program itself is one of the files it maps.
bool is_emulator(const fs::path& image)
{
    const std::string n = image.filename().string();
    return n.rfind("qemu-", 0) == 0 || n == "FEXInterpreter" || n == "FEXLoader" || n == "box64" || n == "box86";
}

std::vector<fs::path> mapped_files(const std::string& pid)
{
    std::vector<fs::path> out;
    std::ifstream         maps("/proc/" + pid + "/maps");
    std::string           line;
    while (std::getline(maps, line)) {
        const size_t slash = line.find(" /");
        if (slash == std::string::npos) continue;
        std::string file = line.substr(slash + 1);
        if (const auto deleted = file.rfind(" (deleted)"); deleted != std::string::npos && deleted + 10 == file.size())
            file.resize(deleted);
        fs::path p = file;
        if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(std::move(p));
    }
    return out;
}

} // namespace

std::vector<ProcessInfo> find_processes(const fs::path& dir, const std::vector<std::string>& extra_names, const fs::path& exclude_dir)
{
    std::vector<ProcessInfo> out;
    const pid_t              self = ::getpid();
    DIR*                     proc = ::opendir("/proc");
    if (!proc) return out;
    while (const dirent* e = ::readdir(proc)) {
        const std::string name = e->d_name;
        if (name.empty() || !std::all_of(name.begin(), name.end(), ::isdigit)) continue;
        const pid_t pid = static_cast<pid_t>(std::stol(name));
        if (pid == self) continue;
        std::error_code ec;
        std::string     image = fs::read_symlink(fs::path("/proc") / name / "exe", ec).string();
        if (ec || image.empty()) continue;   // another user's process, or a kernel thread
        if (const auto deleted = image.rfind(" (deleted)"); deleted != std::string::npos && deleted + 10 == image.size())
            image.resize(deleted);   // replaced by an update while running
        const auto matches = [&](const fs::path& p) {
            const bool in_dir  = !dir.empty() && path_is_within(p, dir) && (exclude_dir.empty() || !path_is_within(p, exclude_dir));
            const bool by_name = std::find(extra_names.begin(), extra_names.end(), p.filename().string()) != extra_names.end();
            return in_dir || by_name;
        };
        std::vector<fs::path> candidates{image};
        if (is_emulator(image)) candidates = mapped_files(name);
        for (const auto& p : candidates)
            if (matches(p)) {
                out.push_back({static_cast<uint32_t>(pid), p});
                break;
            }
    }
    ::closedir(proc);
    return out;
}

namespace {

bool alive(uint32_t pid)
{
    int status = 0;
    if (::waitpid(static_cast<pid_t>(pid), &status, WNOHANG) == static_cast<pid_t>(pid)) return false;   // our child, now reaped
    if (::kill(static_cast<pid_t>(pid), 0) != 0) return errno == EPERM;
    std::ifstream stat("/proc/" + std::to_string(pid) + "/stat");
    std::string   line;
    std::getline(stat, line);
    const size_t close = line.rfind(')');
    return !(close != std::string::npos && close + 2 < line.size() && line[close + 2] == 'Z');   // a zombie has exited
}

std::vector<ProcessInfo> signal_and_wait(const std::vector<ProcessInfo>& processes, int sig, std::chrono::milliseconds timeout)
{
    for (const auto& p : processes) ::kill(static_cast<pid_t>(p.pid), sig);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    std::vector<ProcessInfo> left = processes;
    while (true) {
        left.erase(std::remove_if(left.begin(), left.end(), [](const ProcessInfo& p) { return !alive(p.pid); }), left.end());
        if (left.empty() || std::chrono::steady_clock::now() >= deadline) return left;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

} // namespace

std::vector<ProcessInfo> close_processes(const std::vector<ProcessInfo>& processes, std::chrono::seconds timeout)
{
    return signal_and_wait(processes, SIGTERM, timeout);   // the polite request to quit
}

std::vector<ProcessInfo> terminate_processes(const std::vector<ProcessInfo>& processes)
{
    return signal_and_wait(processes, SIGKILL, std::chrono::seconds(5));
}

bool wait_for_process_exit(uint32_t pid, std::chrono::milliseconds timeout)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (alive(pid)) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return true;
}

void schedule_delayed_delete(const std::vector<DelayedDelete>& items)
{
    if (items.empty()) return;
    std::string script = "sleep 3";
    for (const auto& i : items)
        script += i.recursive ? "; rm -rf -- " + shell_quote(i.path.string()) : "; rmdir -- " + shell_quote(i.path.string()) + " 2>/dev/null";
    try {
        launch_detached("/bin/sh", L"-c " + quote_argument(widen(script)), "/");
    } catch (const std::exception&) {
    }
}

int run_and_wait(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    return wait_exit_code(spawn(exe, args, working_dir, {}, -1, false));
}

RunResult run_captured(const fs::path& exe, const std::wstring& args, const RunOptions& options)
{
    int fds[2];
    if (::pipe2(fds, O_CLOEXEC) != 0) throw_errno("cannot create a pipe", errno);
    pid_t pid = 0;
    try {
        pid = spawn(exe, args, options.working_dir, options.environment, fds[1], false);
    } catch (...) {
        ::close(fds[0]);
        ::close(fds[1]);
        throw;
    }
    ::close(fds[1]);

    RunResult   result;
    std::string pending;
    const auto  deadline = std::chrono::steady_clock::now() + options.timeout;
    const auto  flush    = [&](bool all) {
        for (size_t pos; (pos = pending.find('\n')) != std::string::npos;) {
            std::string line = pending.substr(0, pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (options.on_output) options.on_output(line);
            pending.erase(0, pos + 1);
        }
        if (all && !pending.empty() && options.on_output) options.on_output(pending);
    };
    // The program is done when it exits, not when its output closes: a script that starts something
    // in the background ("app &") leaves the pipe open in that child. Once the program has exited,
    // what is left to read is read for a moment, then the wait ends, without killing anything.
    int                                   status = 0;
    bool                                  reaped = false;
    std::chrono::steady_clock::time_point grace{};
    while (true) {
        const auto now = std::chrono::steady_clock::now();
        if (reaped && now >= grace) break;
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        if (!reaped && left.count() <= 0) {
            result.timed_out = true;
            ::kill(-pid, SIGKILL);   // the whole process group
            break;
        }
        pollfd p{fds[0], POLLIN, 0};
        const int r = ::poll(&p, 1, reaped ? 50 : static_cast<int>(std::min<long long>(left.count(), 200)));
        if (r < 0 && errno == EINTR) continue;
        if (r > 0) {
            char          buf[4096];
            const ssize_t n = ::read(fds[0], buf, sizeof(buf));
            if (n <= 0) break;   // every holder closed the output
            pending.append(buf, static_cast<size_t>(n));
            flush(false);
            continue;
        }
        if (!reaped && ::waitpid(pid, &status, WNOHANG) == pid) {
            reaped = true;
            grace  = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
        }
    }
    flush(true);
    ::close(fds[0]);
    if (reaped) result.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    else result.exit_code = wait_exit_code(pid);
    if (result.timed_out) result.exit_code = -1;
    return result;
}

// --- Elevation --------------------------------------------------------------------------------------

namespace {

// pkexec: 126 = authorization refused or dialog dismissed, 127 = not authorized / not found.
int run_pkexec(const fs::path& exe, const std::wstring& args, const fs::path& working_dir, bool wait,
               const std::function<void()>& while_waiting = {})
{
    const fs::path pkexec = find_in_path("pkexec");
    if (pkexec.empty()) throw Error(ExitCode::ElevationDenied, "pkexec is not available: run the command with sudo");
    // pkexec starts in the home folder of root and clears the environment: the working folder is given
    // through a shell.
    std::wstring line = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    std::string  cmd  = "cd " + shell_quote(working_dir.empty() ? "/" : working_dir.string()) + " && exec /usr/bin/env";
    // pkexec clears the environment: the screen and the language go along, so that an elevated
    // interface opens its window where the person is, in their language.
    for (const char* name : {"DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "XDG_SESSION_TYPE", "LANG",
                             "LANGUAGE", "LC_ALL", "LC_MESSAGES"})
        if (auto v = env_var(name); v && !v->empty()) cmd += " " + shell_quote(std::string(name) + "=" + *v);
    if (!env_var("XAUTHORITY") && env_var("DISPLAY")) {   // X11 reads ~/.Xauthority by default: root would not find it
        const fs::path xauth = home_dir() / ".Xauthority";
        std::error_code ec;
        if (fs::exists(xauth, ec)) cmd += " " + shell_quote("XAUTHORITY=" + xauth.string());
    }
    for (const auto& a : split_arguments(line)) cmd += " " + shell_quote(a);
    const std::wstring pk_args = L"/bin/sh -c " + quote_argument(widen(cmd));
    if (!wait) {
        launch_detached(pkexec, pk_args, "/");
        return 0;
    }
    const int code = wait_exit_code(spawn(pkexec, pk_args, "/", {}, -1, false), while_waiting);
    if (code == 126 || code == 127) throw Error(ExitCode::ElevationDenied, "administrator rights were refused");
    return code;
}

} // namespace

RunResult run_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir, std::chrono::seconds timeout,
                       bool hidden)
{
    RunResult r;
    if (is_elevated()) {
        RunOptions o;
        o.working_dir = working_dir;
        o.timeout     = timeout;
        return run_captured(exe, args, o);
    }
    r.exit_code = run_pkexec(exe, args, working_dir, true);
    return r;
}

bool has_admin_rights_for_machine()
{
    if (is_elevated()) return true;
    if (!sandbox_root()) return false;
    return !sandbox_flag("CYI_TEST_REQUIRE_ELEVATION") || sandbox_flag("CYI_TEST_ELEVATED");
}

int start_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir, bool wait, bool hidden,
                   const std::function<void()>& while_waiting)
{
    if (sandbox_flag("CYI_TEST_NO_ELEVATION")) {   // tests: no prompt, the child believes it is elevated
        const pid_t pid = spawn(exe, args, working_dir, {{L"CYI_TEST_ELEVATED", L"1"}}, -1, !wait);
        return wait ? wait_exit_code(pid, while_waiting) : 0;
    }
    return run_pkexec(exe, args, working_dir, wait, while_waiting);
}

void launch_detached(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    // Double fork: the program is adopted by init and never stays a zombie of ours.
    Argv                     argv(exe, args);
    const std::string        dir = working_dir.string();
    const pid_t              pid = ::fork();
    if (pid < 0) throw_errno("cannot start " + path_to_utf8(exe), errno);
    if (pid == 0) {
        ::setsid();
        if (::fork() == 0) {
            if (!dir.empty() && ::chdir(dir.c_str()) != 0) _exit(127);
            const int null = ::open("/dev/null", O_RDWR);
            if (null >= 0) {
                ::dup2(null, STDIN_FILENO);
                ::dup2(null, STDOUT_FILENO);
                ::dup2(null, STDERR_FILENO);
            }
            ::execv(argv.ptrs[0], argv.ptrs.data());
            _exit(127);
        }
        _exit(0);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
}

void launch_as_desktop_user(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    // Started by pkexec or sudo: back to the user who asked, never as root.
    std::optional<std::string> uid = is_elevated() ? env_var("PKEXEC_UID") : std::nullopt;
    if (is_elevated() && !uid) uid = env_var("SUDO_UID");
    if (!uid) return launch_detached(exe, args, working_dir);
    const passwd* pw = ::getpwuid(static_cast<uid_t>(std::stoul(*uid)));
    if (!pw) return;
    const fs::path runuser = find_in_path("runuser");
    if (runuser.empty()) return;
    launch_detached(runuser, L"-u " + quote_argument(widen(pw->pw_name)) + L" -- " + quote_argument(exe.wstring()) +
                                 (args.empty() ? L"" : L" " + args),
                    working_dir);
}

// --- Once at the next sign-in -------------------------------------------------------------------------

namespace {

struct RunOnceFiles {
    fs::path desktop, script;
};

RunOnceFiles run_once_files(Scope scope, const std::string& name)
{
    std::string id;
    for (char c : name) id += std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' ? c : '-';
    const KnownFolders k = known_folders(scope);
    return {k.startup / ("cyinstaller-resume-" + id + ".desktop"), k.cyi_state / "resume" / (id + ".sh")};
}

} // namespace

// An autostart entry runs a small script that deletes the entry and itself, then starts the program.
void run_once_at_next_login(Scope scope, const std::string& name, const fs::path& exe, const std::wstring& args)
{
    const RunOnceFiles f = run_once_files(scope, name);
    std::string        command = "exec " + shell_quote(exe.string());
    for (const auto& a : split_arguments(args)) command += " " + shell_quote(a);
    // Machine-wide, the entry is in the autostart folder of every user: only the person who started the
    // installation goes on with it (others cannot delete the entry, and it is not theirs to finish).
    std::string only_for;
    if (scope == Scope::Machine)
        if (const auto user = invoking_user()) only_for = "[ \"$(id -u)\" = \"" + std::to_string(user->uid) + "\" ] || exit 0\n";
    write_text_atomic(f.script, "#!/bin/sh\n" + only_for + "rm -f " + shell_quote(f.desktop.string()) + " \"$0\"\n" + command + "\n");
    std::string exec;   // desktop entry Exec: inside double quotes, " ` $ and \ are escaped
    for (char c : f.script.string()) exec += (c == '"' || c == '`' || c == '$' || c == '\\') ? std::string("\\") + c : std::string(1, c);
    write_text_atomic(f.desktop, "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=/bin/sh \"" + exec +
                                     "\"\nNoDisplay=true\nX-GNOME-Autostart-enabled=true\n");
    give_back_to_user(f.script);
    give_back_to_user(f.desktop);
}

void cancel_run_once(Scope scope, const std::string& name)
{
    const RunOnceFiles f = run_once_files(scope, name);
    std::error_code    ec;
    fs::remove(f.desktop, ec);
    fs::remove(f.script, ec);
}

bool run_once_registered(Scope scope, const std::string& name)
{
    std::error_code ec;
    return fs::exists(run_once_files(scope, name).desktop, ec);
}

// --- Environment and scripts ----------------------------------------------------------------------

std::optional<std::string> env_var(std::string_view name)
{
    const char* v = std::getenv(std::string(name).c_str());
    if (!v) return std::nullopt;
    return std::string(v);
}

void set_env_var(std::string_view name, const std::optional<std::string>& value)
{
    if (value) ::setenv(std::string(name).c_str(), value->c_str(), 1);
    else ::unsetenv(std::string(name).c_str());
}

uint32_t current_process_id() { return static_cast<uint32_t>(::getpid()); }

fs::path system_directory() { return "/usr/bin"; }

std::pair<fs::path, std::wstring> script_command(const fs::path& file, const std::wstring& args)
{
    const std::string ext = to_lower_ascii(file.extension().string());
    if (ext == ".sh") return {"/bin/sh", quote_argument(file.wstring()) + (args.empty() ? L"" : L" " + args)};
    return {file, args};
}

std::pair<fs::path, std::wstring> shell_command(const std::wstring& command_line)
{
    return {"/bin/sh", L"-c " + quote_argument(command_line)};
}

std::pair<fs::path, std::wstring> environment_wrapper(const fs::path& dir, const fs::path& exe, const std::wstring& args,
                                                      const fs::path& working_dir,
                                                      const std::vector<std::pair<std::wstring, std::wstring>>& env)
{
    const fs::path file   = dir / "run-elevated.sh";
    std::string    script = "#!/bin/sh\n";
    for (const auto& [k, v] : env) script += "export " + narrow(k) + "=" + shell_quote(narrow(v)) + "\n";
    if (!working_dir.empty()) script += "cd " + shell_quote(working_dir.string()) + " || exit 1\n";
    script += "exec " + shell_quote(exe.string());
    for (const auto& a : split_arguments(args)) script += " " + shell_quote(a);
    script += "\n";
    write_text_atomic(file, script);
    ::chmod(file.c_str(), 0700);
    return {"/bin/sh", quote_argument(file.wstring())};
}

} // namespace cyi
