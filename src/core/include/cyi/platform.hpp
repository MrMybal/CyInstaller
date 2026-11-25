#pragma once

#include "cyi/fs_safety.hpp"
#include "cyi/manifest.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

// Well-known folders for a scope (docs/03-manifest.md §2).
//
// Sandbox mode: when the environment variable CYI_SANDBOX points to a directory, every folder is
// redirected below it and registry entries go to HKCU\Software\CyInstaller-Sandbox. Used by tests.
struct KnownFolders {
    fs::path programs;
    fs::path programfiles;
    fs::path appdata;
    fs::path localappdata;
    fs::path programdata;
    fs::path documents;
    fs::path desktop;
    fs::path startmenu;   // "Programs" folder of the Start menu
    fs::path startup;
    fs::path home;
    fs::path temp;
    fs::path windows;
    fs::path cyi_state;
    fs::path cache_home;   // XDG_CACHE_HOME on Linux, = localappdata on Windows
    fs::path state_home;   // XDG_STATE_HOME on Linux, = localappdata on Windows
};

KnownFolders           known_folders(Scope scope);
ProtectedFolders       protected_folders(Scope scope);
std::optional<fs::path> sandbox_root();   // CYI_SANDBOX, if set

bool     is_elevated();
fs::path current_executable();
std::string system_arch();   // "x64", "arm64", "x86"
std::string os_name();

// The file name of a program of the engine: "cyinstall" -> "cyinstall.exe" on Windows.
inline std::string exe_name(std::string_view base)
{
#ifdef _WIN32
    return std::string(base) + ".exe";
#else
    return std::string(base);
#endif
}       // "win" or "linux": prefix of the release platforms ("win-x64", "linux-x64")

// --- Shortcuts -------------------------------------------------------------------------------

struct ShortcutSpec {
    fs::path     link;   // full path of the shortcut (.lnk, .desktop)
    fs::path     target;
    std::wstring arguments;
    fs::path     working_dir;
    fs::path     icon;
    int          icon_index = 0;
    std::wstring description;
};

void create_shortcut(const ShortcutSpec& spec);
std::string shortcut_extension();   // ".lnk" on Windows, ".desktop" on Linux

// --- Registry --------------------------------------------------------------------------------

struct RegistryLocation {
    std::string hive;   // "HKCU" or "HKLM"
    std::string key;    // forward slashes, e.g. "Software/Microsoft/Windows/CurrentVersion/Uninstall/x.y"
};

struct UninstallEntry {
    std::string app_id;
    std::string display_name;
    std::string display_version;
    std::string publisher;
    std::string display_icon;
    std::string install_location;
    std::string url_info_about;
    std::string uninstall_string;
    std::string quiet_uninstall_string;
    std::string modify_path;   // empty = NoModify
    uint32_t    estimated_size_kb = 0;
};

// Writes the "Apps & features" entry and returns where it was written.
RegistryLocation write_uninstall_entry(Scope scope, const UninstallEntry& entry);
bool             registry_key_exists(const RegistryLocation& location);
void             delete_registry_key(const RegistryLocation& location);   // recursive; missing key is not an error

// A key relative to HKCU (user scope) or HKLM (machine scope). In sandbox mode every key is
// redirected below HKCU\Software\CyInstaller-Sandbox\<hive>\.
RegistryLocation registry_location(Scope scope, std::string_view key);
// "HKCU/Software/..." or "HKLM/Software/..." (also accepts backslashes and HKEY_* names).
RegistryLocation registry_location_absolute(std::string_view path);

// Value helpers. An empty name is the key's default value. Keys are created when needed.
void                       registry_set_string(const RegistryLocation& loc, std::string_view name,
                                               const std::string& value, bool expandable = false);
void                       registry_set_dword(const RegistryLocation& loc, std::string_view name, uint32_t value);
std::optional<std::string> registry_get_string(const RegistryLocation& loc, std::string_view name);
bool                       registry_value_exists(const RegistryLocation& loc, std::string_view name);
void                       registry_delete_value(const RegistryLocation& loc, std::string_view name);
bool                       registry_key_is_empty(const RegistryLocation& loc);   // no values and no subkeys

// Exact copy of a key (values with their raw data, subkeys), to restore it after a rollback.
std::optional<nlohmann::json> registry_snapshot(const RegistryLocation& loc);   // nullopt = key missing
void                          registry_restore(const RegistryLocation& loc, const nlohmann::json& snapshot);
// Same for a single value (nullopt = value missing; restoring nullopt deletes the value).
std::optional<nlohmann::json> registry_value_snapshot(const RegistryLocation& loc, std::string_view name);
void registry_value_restore(const RegistryLocation& loc, std::string_view name, const std::optional<nlohmann::json>& snapshot);

// Reading with an explicit registry view (32-bit programs write to WOW6432Node on 64-bit Windows).
enum class RegistryView { Native64, Wow32 };
std::optional<std::string> registry_read_value(const RegistryLocation& loc, std::string_view name, RegistryView view);   // REG_SZ or DWORD as text
std::vector<std::string>   registry_value_names(const RegistryLocation& loc, RegistryView view);
std::vector<std::string>   registry_subkey_names(const RegistryLocation& loc, RegistryView view);

// Version resource of an executable or DLL ("14.40.33810.0"), or empty.
std::string file_version(const fs::path& file);

// Name of the signer of a valid Authenticode signature embedded in the file (e.g. "Microsoft Corporation"),
// or nothing if the file is not signed or the signature is invalid.
std::optional<std::string> authenticode_signer(const fs::path& file);

// Full path of a program found through PATH (with .exe added if needed), or empty.
fs::path find_in_path(const std::string& program);

// Where the PATH variable of the scope is stored.
RegistryLocation environment_location(Scope scope);

void notify_environment_changed();    // WM_SETTINGCHANGE "Environment"
void notify_associations_changed();   // SHChangeNotify(SHCNE_ASSOCCHANGED)

// --- Processes -------------------------------------------------------------------------------

struct ProcessInfo {
    uint32_t pid = 0;
    fs::path image;
};

// Processes whose executable is inside `dir` (excluding `exclude_dir` and the current process),
// plus processes named in `extra_names`.
std::vector<ProcessInfo> find_processes(const fs::path& dir, const std::vector<std::string>& extra_names,
                                        const fs::path& exclude_dir = {});

// Sends WM_CLOSE to the processes' top-level windows and waits. Returns the processes still running.
std::vector<ProcessInfo> close_processes(const std::vector<ProcessInfo>& processes, std::chrono::seconds timeout);

// Terminates the processes. Returns the processes that could not be terminated.
std::vector<ProcessInfo> terminate_processes(const std::vector<ProcessInfo>& processes);

bool wait_for_process_exit(uint32_t pid, std::chrono::milliseconds timeout);

// Starts a detached command that deletes these paths a few seconds later, after the current
// process (and the process that started it) have exited. Used to delete files still in use,
// such as the engine executable itself.
struct DelayedDelete {
    fs::path path;
    bool     recursive = true;   // directories: delete content too; false = only if empty
};
void schedule_delayed_delete(const std::vector<DelayedDelete>& items);

// Runs `exe` with `args` (already quoted), inheriting the standard handles, waits and returns its exit code.
int run_and_wait(const fs::path& exe, const std::wstring& args, const fs::path& working_dir);

struct RunOptions {
    fs::path                                         working_dir;
    std::vector<std::pair<std::wstring, std::wstring>> environment;   // added to the current environment
    std::chrono::seconds                             timeout{60};
    bool                                             hidden = true;
    std::function<void(const std::string&)>          on_output;      // stdout + stderr, line by line
};

struct RunResult {
    int  exit_code = -1;
    bool timed_out = false;
};

// Runs a program, captures its output and kills it after the timeout.
RunResult run_captured(const fs::path& exe, const std::wstring& args, const RunOptions& options);

// Runs a program elevated (UAC prompt) and waits for it. Output is not captured; environment
// variables are not inherited. Throws Error(ElevationDenied) if the user refuses.
RunResult run_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir,
                       std::chrono::seconds timeout, bool hidden);

// Administrator rights for a machine-wide installation. In a sandbox they are not needed, unless
// CYI_TEST_REQUIRE_ELEVATION=1 (tests of the elevation path); a process started by
// start_elevated in test mode then has them (CYI_TEST_ELEVATED=1).
bool has_admin_rights_for_machine();

// Starts a program elevated (one UAC prompt) with a visible or hidden window. `wait`: waits and
// returns its exit code; otherwise returns 0 as soon as it started. Throws Error(ElevationDenied)
// if the user refuses. In a sandbox with CYI_TEST_NO_ELEVATION=1, starts it normally instead,
// with CYI_TEST_ELEVATED=1. `while_waiting` (with `wait`) is called about every 50 ms until it ends.
int start_elevated(const fs::path& exe, const std::wstring& args, const fs::path& working_dir, bool wait, bool hidden,
                   const std::function<void()>& while_waiting = {});

// Linux, running as root for someone (pkexec, sudo): that person. Their folders stay "the user's"
// folders ({documents}, the per-user state of machine-wide applications...), and what the engine
// creates in them is given back to them. Never set on Windows (an elevated process keeps its user),
// nor in a sandbox.
struct InvokingUser {
    uint32_t    uid = 0;
    uint32_t    gid = 0;
    std::string name;
    fs::path    home;
};
std::optional<InvokingUser> invoking_user();

// Gives `path` (recursively for a folder) and the folders above it, up to the home folder, back to
// the invoking user when root created them. Does nothing outside their home folder or without one.
void give_back_to_user(const fs::path& path);

// End of an elevated process: gives the CyInstaller folders of the invoking user back to them.
void give_back_user_folders();

// Start of a process: as root, files are created readable by everybody (umask 022). Nothing on Windows.
void prepare_process();

// Starts a program without waiting for it (the relaunched application after an update).
void launch_detached(const fs::path& exe, const std::wstring& args, const fs::path& working_dir);

// Starts the application for the person at the desktop: from an elevated process (an update of a
// machine-wide installation), it runs with the rights of the desktop shell, never as administrator.
// Otherwise the same as launch_detached.
void launch_as_desktop_user(const fs::path& exe, const std::wstring& args, const fs::path& working_dir);

// Starts a program once, at the next sign-in (an installation that goes on after a restart). One entry
// per `name`: registering again replaces it. Windows: RunOnce of HKCU (user) or HKLM (machine), which
// Windows deletes before running it; Linux: an autostart entry in ~/.config/autostart (user) or
// /etc/xdg/autostart (machine) that deletes itself. Throws cyi::Error when the command cannot be kept.
void run_once_at_next_login(Scope scope, const std::string& name, const fs::path& exe, const std::wstring& args);
void cancel_run_once(Scope scope, const std::string& name);   // no entry is not an error
bool run_once_registered(Scope scope, const std::string& name);

// --- Desktop integration without a registry (Linux, freedesktop.org) --------------------------------
// Windows keeps file associations, URL protocols and PATH in the registry (integration.cpp). On
// Linux these functions write the freedesktop.org equivalents and return the integration records of
// what they created: {"type": "file", "path"} (a .desktop file, a MIME definition, a link in a bin
// folder) or {"type": "mime_default", "mime", "desktop"} (default handler in mimeapps.list).
bool uses_registry_integrations();   // true on Windows

struct DesktopHandler {
    std::string  app_id;
    std::string  app_name;
    std::string  name;         // part of the file names: <app_id>-<name>.desktop
    std::wstring command;      // Windows-style command line, "%1" = the file or URL
    fs::path     icon;
};

struct DesktopResult {
    std::vector<nlohmann::json> records;
    std::vector<std::string>    warnings;
};

// Extension ".ext" opened by the application: MIME type application/x-<prog_id>, glob *.ext.
DesktopResult desktop_file_association(Scope scope, const DesktopHandler& handler, const std::string& extension,
                                       const std::string& prog_id, const std::string& description);
// URL scheme handled by the application; default handler only if the scheme has none.
DesktopResult desktop_url_scheme(Scope scope, const DesktopHandler& handler, const std::string& scheme);
// The executables of `dir` linked into ~/.local/bin (/usr/local/bin for "machine"); existing names are kept.
DesktopResult desktop_path_links(Scope scope, const fs::path& dir);
void          remove_desktop_record(const nlohmann::json& record);
bool          desktop_record_present(const nlohmann::json& record);

// --- Environment and scripts ----------------------------------------------------------------------

std::optional<std::string> env_var(std::string_view name);   // UTF-8; nullopt if not set
void                       set_env_var(std::string_view name, const std::optional<std::string>& value);
uint32_t                   current_process_id();

// Folder of the system programs: System32 on Windows, /usr/bin elsewhere.
fs::path system_directory();

// How to run a script file followed by `args` (already quoted), chosen by extension: .ps1 with
// Windows PowerShell and .cmd/.bat with cmd.exe on Windows, .sh with /bin/sh elsewhere; any other
// file is run directly.
std::pair<fs::path, std::wstring> script_command(const fs::path& file, const std::wstring& args);

// A command line run by the system shell (cmd.exe /d /s /c on Windows, /bin/sh -c elsewhere).
std::pair<fs::path, std::wstring> shell_command(const std::wstring& command_line);

// An elevated program does not inherit our environment: writes into `dir` a script that sets `env`,
// goes to `working_dir` and runs exe + args, and returns how to run that script.
std::pair<fs::path, std::wstring> environment_wrapper(const fs::path& dir, const fs::path& exe, const std::wstring& args,
                                                      const fs::path& working_dir,
                                                      const std::vector<std::pair<std::wstring, std::wstring>>& env);

// The arguments of the current process (without the program), quoted again.
std::wstring current_arguments();

// Splits a Windows command line into the program and the rest of the arguments.
std::pair<fs::path, std::wstring> split_command_line(const std::wstring& command_line);

std::wstring quote_argument(const std::wstring& arg);

} // namespace cyi
