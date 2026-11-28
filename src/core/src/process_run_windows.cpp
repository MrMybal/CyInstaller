#include "cyi/platform.hpp"

#include "cyi/fs_util.hpp"
#include "cyi/text.hpp"
#include "win_util.hpp"

#include <shellapi.h>

#include <algorithm>
#include <cstdlib>
#include <atomic>
#include <map>
#include <thread>

namespace cyi {
namespace {

struct CaseInsensitiveLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const
    {
        return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) ==
               CSTR_LESS_THAN;
    }
};

// Current environment + additions, as a sorted CREATE_UNICODE_ENVIRONMENT block.
std::wstring build_environment(const std::vector<std::pair<std::wstring, std::wstring>>& additions)
{
    std::map<std::wstring, std::wstring, CaseInsensitiveLess> vars;
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* p = block; *p; p += wcslen(p) + 1) {
            const std::wstring entry(p);
            const size_t       eq = entry.find(L'=', 1);   // "=C:=C:\x" entries start with '='
            if (eq == std::wstring::npos) continue;
            vars[entry.substr(0, eq)] = entry.substr(eq + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    for (const auto& [k, v] : additions) vars[k] = v;

    std::wstring out;
    for (const auto& [k, v] : vars) {
        out += k + L"=" + v;
        out.push_back(L'\0');
    }
    out.push_back(L'\0');
    return out;
}

} // namespace

std::pair<fs::path, std::wstring> split_command_line(const std::wstring& command_line)
{
    int     argc = 0;
    LPWSTR* argv = CommandLineToArgvW(command_line.c_str(), &argc);
    if (!argv || argc == 0) {
        if (argv) LocalFree(argv);
        return {};
    }
    std::pair<fs::path, std::wstring> out{fs::path(argv[0]), L""};
    for (int i = 1; i < argc; ++i) {
        if (!out.second.empty()) out.second += L' ';
        out.second += quote_argument(argv[i]);
    }
    LocalFree(argv);
    return out;
}

RunResult run_captured(const fs::path& exe, const std::wstring& args, const RunOptions& options)
{
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE              read_raw = nullptr, write_raw = nullptr;
    if (!CreatePipe(&read_raw, &write_raw, &sa, 0)) win::throw_error("cannot create pipe");
    win::Handle read_end(read_raw), write_end(write_raw);
    SetHandleInformation(read_end.get(), HANDLE_FLAG_INHERIT, 0);
    win::Handle nul(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr));

    STARTUPINFOW si{sizeof(si)};
    si.dwFlags     = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = options.hidden ? SW_HIDE : SW_SHOWNORMAL;
    si.hStdInput   = nul.get();
    si.hStdOutput  = write_end.get();
    si.hStdError   = write_end.get();

    std::wstring       command_line = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    std::wstring       env          = build_environment(options.environment);
    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | (options.hidden ? CREATE_NO_WINDOW : 0);
    if (!CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, TRUE, flags, env.data(),
                        options.working_dir.empty() ? nullptr : options.working_dir.c_str(), &si, &pi))
        win::throw_error("cannot start " + path_to_utf8(exe));
    win::Handle process(pi.hProcess), thread(pi.hThread);
    write_end.reset();   // the child holds the only write end now

    // A job lets us kill the whole process tree on timeout.
    win::Handle job(CreateJobObjectW(nullptr, nullptr));
    if (job) AssignProcessToJobObject(job.get(), process.get());
    ResumeThread(thread.get());

    std::atomic<bool> finished{false};
    std::thread reader([&] {
        struct Done {
            std::atomic<bool>& flag;
            ~Done() { flag = true; }
        } done{finished};
        std::string pending;
        char        buf[4096];
        DWORD       n = 0;
        while (ReadFile(read_end.get(), buf, sizeof(buf), &n, nullptr) && n > 0) {
            pending.append(buf, n);
            size_t pos;
            while ((pos = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (options.on_output) options.on_output(line);
                pending.erase(0, pos + 1);
            }
        }
        if (!pending.empty() && options.on_output) options.on_output(pending);
    });

    RunResult  result;
    const auto ms = static_cast<DWORD>(std::min<long long>(options.timeout.count() * 1000LL, 0x7FFFFFFFLL));
    if (WaitForSingleObject(process.get(), ms) == WAIT_TIMEOUT) {
        result.timed_out = true;
        if (job) TerminateJobObject(job.get(), 1);
        else TerminateProcess(process.get(), 1);
        WaitForSingleObject(process.get(), 5000);
    }
    DWORD code = 1;
    GetExitCodeProcess(process.get(), &code);
    result.exit_code = static_cast<int>(code);

    // A grandchild (e.g. the application started by a hook) may keep the pipe open.
    for (int i = 0; i < 30 && !finished; ++i) Sleep(100);
    if (!finished) CancelSynchronousIo(reader.native_handle());
    reader.join();
    return result;
}

void launch_detached(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    std::wstring        command_line = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW        si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NEW_PROCESS_GROUP | CREATE_BREAKAWAY_FROM_JOB | CREATE_UNICODE_ENVIRONMENT;
    const wchar_t* cwd = working_dir.empty() ? nullptr : working_dir.c_str();
    BOOL ok = CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, FALSE, flags, nullptr, cwd, &si, &pi);
    if (!ok) {
        flags &= ~static_cast<DWORD>(CREATE_BREAKAWAY_FROM_JOB);
        ok = CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, FALSE, flags, nullptr, cwd, &si, &pi);
    }
    if (!ok) win::throw_error("cannot start " + path_to_utf8(exe));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

void launch_as_desktop_user(const fs::path& exe, const std::wstring& args, const fs::path& working_dir)
{
    if (!is_elevated()) return launch_detached(exe, args, working_dir);
    // The token of the desktop shell (explorer.exe): the user's normal, non-elevated rights.
    DWORD      shell_pid = 0;
    const HWND shell     = GetShellWindow();
    if (shell) GetWindowThreadProcessId(shell, &shell_pid);
    win::Handle shell_process(shell_pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, shell_pid) : nullptr);
    HANDLE      shell_token = nullptr, user_token = nullptr;
    if (!shell_process || !OpenProcessToken(shell_process.get(), TOKEN_DUPLICATE, &shell_token))
        throw Error(ExitCode::Error, "cannot start " + path_to_utf8(exe) + " for the desktop user (no desktop shell)");
    win::Handle shell_token_h(shell_token);
    if (!DuplicateTokenEx(shell_token, TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_DUPLICATE | TOKEN_ADJUST_DEFAULT |
                                           TOKEN_ADJUST_SESSIONID,
                          nullptr, SecurityImpersonation, TokenPrimary, &user_token))
        win::throw_error("cannot start " + path_to_utf8(exe) + " for the desktop user");
    win::Handle  user_token_h(user_token);
    std::wstring command_line = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessWithTokenW(user_token, 0, exe.c_str(), command_line.data(), CREATE_UNICODE_ENVIRONMENT, nullptr,
                                 working_dir.empty() ? nullptr : working_dir.c_str(), &si, &pi))
        win::throw_error("cannot start " + path_to_utf8(exe) + " for the desktop user");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

std::wstring current_arguments()
{
    int          argc = 0;
    LPWSTR*      argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring out;
    for (int i = 1; argv && i < argc; ++i) out += (out.empty() ? L"" : L" ") + quote_argument(argv[i]);
    if (argv) LocalFree(argv);
    return out;
}

RunResult run_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir,
                       std::chrono::seconds timeout, bool hidden)
{
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb       = L"runas";
    sei.lpFile       = exe.c_str();
    sei.lpParameters = args.c_str();
    sei.lpDirectory  = working_dir.empty() ? nullptr : working_dir.c_str();
    sei.nShow        = hidden ? SW_HIDE : SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        const DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) throw Error(ExitCode::ElevationDenied, "administrator rights were refused");
        win::throw_error("cannot start " + path_to_utf8(exe) + " elevated", err);
    }
    win::Handle process(sei.hProcess);
    RunResult   result;
    if (!process) return result;
    const auto ms = static_cast<DWORD>(std::min<long long>(timeout.count() * 1000LL, 0x7FFFFFFFLL));
    if (WaitForSingleObject(process.get(), ms) == WAIT_TIMEOUT) {
        result.timed_out = true;
        if (TerminateProcess(process.get(), 1)) WaitForSingleObject(process.get(), 5000);
    }
    DWORD code = 1;
    GetExitCodeProcess(process.get(), &code);
    result.exit_code = code == STILL_ACTIVE ? -1 : static_cast<int>(code);   // could not be stopped: no exit code yet
    return result;
}

namespace {

bool sandbox_env_flag(const wchar_t* name) { return sandbox_root() && env_var(narrow(name)).value_or("") == "1"; }

} // namespace

bool has_admin_rights_for_machine()
{
    if (is_elevated()) return true;
    if (!sandbox_root()) return false;
    return !sandbox_env_flag(L"CYI_TEST_REQUIRE_ELEVATION") || sandbox_env_flag(L"CYI_TEST_ELEVATED");
}

namespace {

int wait_process(HANDLE process, const std::function<void()>& while_waiting)
{
    while (WaitForSingleObject(process, while_waiting ? 50 : INFINITE) == WAIT_TIMEOUT) while_waiting();
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    return static_cast<int>(code);
}

} // namespace

int start_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir, bool wait, bool hidden,
                   const std::function<void()>& while_waiting)
{
    if (sandbox_env_flag(L"CYI_TEST_NO_ELEVATION")) {   // tests: no UAC, the child believes it is elevated
        SetEnvironmentVariableW(L"CYI_TEST_ELEVATED", L"1");
        std::wstring        line = quote_argument(exe.wstring()) + L" " + args;
        STARTUPINFOW        si{sizeof(si)};
        si.dwFlags     = STARTF_USESHOWWINDOW;
        si.wShowWindow = hidden ? SW_HIDE : SW_SHOWNORMAL;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                       working_dir.empty() ? nullptr : working_dir.c_str(), &si, &pi);
        SetEnvironmentVariableW(L"CYI_TEST_ELEVATED", nullptr);
        if (!ok) win::throw_error("cannot start " + path_to_utf8(exe), GetLastError());
        win::Handle thread(pi.hThread), process(pi.hProcess);
        if (!wait) return 0;
        return wait_process(process.get(), while_waiting);
    }
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.lpVerb       = L"runas";
    sei.lpFile       = exe.c_str();
    sei.lpParameters = args.c_str();
    sei.lpDirectory  = working_dir.empty() ? nullptr : working_dir.c_str();
    sei.nShow        = hidden ? SW_HIDE : SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        const DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) throw Error(ExitCode::ElevationDenied, "administrator rights were refused");
        win::throw_error("cannot start " + path_to_utf8(exe) + " elevated", err);
    }
    win::Handle process(sei.hProcess);
    if (!wait || !process) return 0;
    return wait_process(process.get(), while_waiting);
}

// --- Scripts --------------------------------------------------------------------------------------

std::pair<fs::path, std::wstring> script_command(const fs::path& file, const std::wstring& args)
{
    const std::wstring extra = args.empty() ? L"" : L" " + args;
    const std::string  ext   = to_lower_ascii(narrow(file.extension().wstring()));
    if (ext == ".ps1") {
        return {system_directory() / L"WindowsPowerShell" / L"v1.0" / L"powershell.exe",
                L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + quote_argument(file.wstring()) + extra};
    }
    if (ext == ".cmd" || ext == ".bat") {
        // Always between quotes: a path with & ( ) or ^ and no space would be cut by cmd.exe.
        return {system_directory() / L"cmd.exe", L"/d /s /c \"\"" + file.wstring() + L"\"" + extra + L"\""};
    }
    return {file, args};
}

std::pair<fs::path, std::wstring> shell_command(const std::wstring& command_line)
{
    return {system_directory() / L"cmd.exe", L"/d /s /c \"" + command_line + L"\""};
}

std::pair<fs::path, std::wstring> environment_wrapper(const fs::path& dir, const fs::path& exe, const std::wstring& args,
                                                      const fs::path& working_dir,
                                                      const std::vector<std::pair<std::wstring, std::wstring>>& env)
{
    const fs::path file = dir / L"run-elevated.cmd";
    std::string    script = "@echo off\r\nchcp 65001 >nul\r\n";
    for (const auto& [k, v] : env) {
        std::string value = narrow(v);
        std::string escaped;
        for (char c : value) escaped += (c == '%') ? std::string("%%") : std::string(1, c);
        script += "set \"" + narrow(k) + "=" + escaped + "\"\r\n";
    }
    const auto percent = [](const std::string& text) {   // % is special in a .cmd file
        std::string out;
        for (char c : text) out += (c == '%') ? std::string("%%") : std::string(1, c);
        return out;
    };
    if (!working_dir.empty()) script += "cd /d \"" + percent(narrow(working_dir.wstring())) + "\"\r\n";
    script += "\"" + percent(narrow(exe.wstring())) + "\" " + percent(narrow(args)) + "\r\nexit /b %errorlevel%\r\n";
    write_text_atomic(file, script);
    // /s and outer quotes: the path is taken as it is, even with & ( ) or ^ in it.
    return {system_directory() / L"cmd.exe", L"/d /s /c \"\"" + file.wstring() + L"\"\""};
}

} // namespace cyi
