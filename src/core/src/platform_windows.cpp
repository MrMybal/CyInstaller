#include "cyi/platform.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/text.hpp"
#include "win_util.hpp"

#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>

namespace cyi {
namespace {

fs::path known_folder(REFKNOWNFOLDERID id)
{
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &raw))) {
        CoTaskMemFree(raw);
        return {};
    }
    fs::path p(raw);
    CoTaskMemFree(raw);
    return normalize_path(p);
}

fs::path temp_folder()
{
    wchar_t buf[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    return n ? normalize_path(fs::path(std::wstring(buf, n))) : fs::path();
}

KnownFolders real_known_folders(Scope scope)
{
    const bool   machine = scope == Scope::Machine;
    KnownFolders k;
    k.programfiles = known_folder(FOLDERID_ProgramFiles);
    k.programs     = machine ? k.programfiles : known_folder(FOLDERID_UserProgramFiles);
    if (k.programs.empty()) k.programs = known_folder(FOLDERID_LocalAppData) / L"Programs";
    k.appdata      = known_folder(FOLDERID_RoamingAppData);
    k.localappdata = known_folder(FOLDERID_LocalAppData);
    k.programdata  = known_folder(FOLDERID_ProgramData);
    k.documents    = known_folder(FOLDERID_Documents);
    k.desktop      = known_folder(machine ? FOLDERID_PublicDesktop : FOLDERID_Desktop);
    k.startmenu    = known_folder(machine ? FOLDERID_CommonPrograms : FOLDERID_Programs);
    k.startup      = known_folder(machine ? FOLDERID_CommonStartup : FOLDERID_Startup);
    k.home         = known_folder(FOLDERID_Profile);
    k.temp         = temp_folder();
    k.windows      = known_folder(FOLDERID_Windows);
    k.cyi_state    = (machine ? k.programdata : k.localappdata) / L"CyInstaller";
    k.cache_home   = k.localappdata;
    k.state_home   = k.localappdata;
    return k;
}

KnownFolders sandbox_known_folders(const fs::path& root, Scope scope)
{
    const bool   machine = scope == Scope::Machine;
    KnownFolders k;
    k.programfiles = root / L"ProgramFiles";
    k.programs     = machine ? k.programfiles : root / L"LocalAppData" / L"Programs";
    k.appdata      = root / L"AppData";
    k.localappdata = root / L"LocalAppData";
    k.programdata  = root / L"ProgramData";
    k.documents    = root / L"Documents";
    k.desktop      = root / (machine ? L"PublicDesktop" : L"Desktop");
    k.startmenu    = root / (machine ? L"CommonStartMenu" : L"StartMenu");
    k.startup      = k.startmenu / L"Startup";
    k.home         = root / L"Home";
    k.temp         = root / L"Temp";
    k.windows      = known_folder(FOLDERID_Windows);
    k.cyi_state    = (machine ? k.programdata : k.localappdata) / L"CyInstaller";
    k.cache_home   = k.localappdata;
    k.state_home   = k.localappdata;
    return k;
}

void append_known(ProtectedFolders& pf, const KnownFolders& k)
{
    for (const auto* p : {&k.programs, &k.appdata, &k.localappdata, &k.documents, &k.desktop, &k.startmenu,
                          &k.startup, &k.home, &k.temp, &k.cyi_state})
        if (!p->empty()) pf.known.push_back(*p);
    for (const auto* p : {&k.programfiles, &k.programdata})
        if (!p->empty()) pf.roots.push_back(*p);
    if (!k.windows.empty()) pf.system.push_back(k.windows);
}

HKEY hive_handle(const std::string& hive)
{
    if (hive == "HKLM") return HKEY_LOCAL_MACHINE;
    if (hive == "HKCU") return HKEY_CURRENT_USER;
    throw Error(ExitCode::Error, "unsupported registry hive " + hive);
}

std::wstring registry_path(const std::string& key)
{
    std::wstring w = widen(key);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return w;
}

void set_string(HKEY key, const wchar_t* name, const std::string& value)
{
    if (value.empty()) return;
    const std::wstring w = widen(value);
    const LSTATUS      s = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(w.c_str()),
                                          static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t)));
    if (s != ERROR_SUCCESS) win::throw_error("cannot write registry value", static_cast<DWORD>(s));
}

void set_dword(HKEY key, const wchar_t* name, DWORD value)
{
    const LSTATUS s = RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    if (s != ERROR_SUCCESS) win::throw_error("cannot write registry value", static_cast<DWORD>(s));
}

} // namespace

std::optional<fs::path> sandbox_root()
{
    wchar_t*    value = nullptr;
    size_t      len   = 0;
    if (_wdupenv_s(&value, &len, L"CYI_SANDBOX") != 0 || !value) return std::nullopt;
    std::wstring s(value);
    std::free(value);
    if (s.empty()) return std::nullopt;
    return normalize_path(fs::absolute(fs::path(s)));
}

KnownFolders known_folders(Scope scope)
{
    if (auto root = sandbox_root()) return sandbox_known_folders(*root, scope);
    return real_known_folders(scope);
}

ProtectedFolders protected_folders(Scope scope)
{
    ProtectedFolders pf;
    append_known(pf, known_folders(scope));
    append_known(pf, known_folders(scope == Scope::User ? Scope::Machine : Scope::User));
    if (sandbox_root()) {   // the real folders stay protected in sandbox mode
        append_known(pf, real_known_folders(Scope::User));
        append_known(pf, real_known_folders(Scope::Machine));
    }
    if (auto x86 = known_folder(FOLDERID_ProgramFilesX86); !x86.empty()) pf.roots.push_back(x86);
    return pf;
}

bool is_elevated()
{
    win::Handle token;
    HANDLE      raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) return false;
    token = win::Handle(raw);
    TOKEN_ELEVATION elevation{};
    DWORD           size = 0;
    return GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &size) &&
           elevation.TokenIsElevated;
}

fs::path current_executable()
{
    std::wstring buf(MAX_PATH, L'\0');
    while (true) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) win::throw_error("GetModuleFileName failed");
        if (n < buf.size()) {
            buf.resize(n);
            return fs::path(buf);
        }
        buf.resize(buf.size() * 2);
    }
}

std::string system_arch()
{
    USHORT process = 0, native = 0;
    if (IsWow64Process2(GetCurrentProcess(), &process, &native)) {
        switch (native) {
        case IMAGE_FILE_MACHINE_ARM64: return "arm64";
        case IMAGE_FILE_MACHINE_AMD64: return "x64";
        case IMAGE_FILE_MACHINE_I386:  return "x86";
        default: break;
        }
    }
    return "x64";
}

void create_shortcut(const ShortcutSpec& spec)
{
    win::ComScope com;
    IShellLinkW*  link = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (FAILED(hr)) win::throw_error("cannot create shell link object", static_cast<DWORD>(hr));

    link->SetPath(spec.target.c_str());
    if (!spec.arguments.empty()) link->SetArguments(spec.arguments.c_str());
    link->SetWorkingDirectory((spec.working_dir.empty() ? spec.target.parent_path() : spec.working_dir).c_str());
    link->SetIconLocation((spec.icon.empty() ? spec.target : spec.icon).c_str(), spec.icon_index);
    if (!spec.description.empty()) link->SetDescription(spec.description.c_str());

    IPersistFile* file = nullptr;
    hr = link->QueryInterface(IID_PPV_ARGS(&file));
    if (SUCCEEDED(hr)) {
        fs::create_directories(spec.link.parent_path());
        hr = file->Save(spec.link.c_str(), TRUE);
        file->Release();
    }
    link->Release();
    if (FAILED(hr)) win::throw_error("cannot save shortcut " + path_to_utf8(spec.link), static_cast<DWORD>(hr));
}

RegistryLocation write_uninstall_entry(Scope scope, const UninstallEntry& e)
{
    const RegistryLocation loc =
        registry_location(scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + e.app_id);

    win::RegKey   key;
    const LSTATUS s = RegCreateKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, nullptr,
                                      REG_OPTION_NON_VOLATILE, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, key.out(),
                                      nullptr);
    if (s != ERROR_SUCCESS) win::throw_error("cannot create registry key " + loc.key, static_cast<DWORD>(s));

    char date[16];
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        snprintf(date, sizeof(date), "%04u%02u%02u", st.wYear, st.wMonth, st.wDay);
    }

    set_string(key.get(), L"DisplayName", e.display_name);
    set_string(key.get(), L"DisplayVersion", e.display_version);
    set_string(key.get(), L"Publisher", e.publisher);
    set_string(key.get(), L"DisplayIcon", e.display_icon);
    set_string(key.get(), L"InstallLocation", e.install_location);
    set_string(key.get(), L"InstallDate", date);
    set_string(key.get(), L"URLInfoAbout", e.url_info_about);
    set_string(key.get(), L"UninstallString", e.uninstall_string);
    set_string(key.get(), L"QuietUninstallString", e.quiet_uninstall_string);
    set_dword(key.get(), L"EstimatedSize", e.estimated_size_kb);
    if (!e.modify_path.empty()) set_string(key.get(), L"ModifyPath", e.modify_path);
    set_dword(key.get(), L"NoModify", e.modify_path.empty() ? 1 : 0);
    set_dword(key.get(), L"NoRepair", 1);   // Windows only offers "Repair" for MSI packages
    set_dword(key.get(), L"CyInstaller", 1);
    return loc;
}

bool registry_key_exists(const RegistryLocation& loc)
{
    win::RegKey key;
    return RegOpenKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, KEY_READ | KEY_WOW64_64KEY,
                         key.out()) == ERROR_SUCCESS;
}

void delete_registry_key(const RegistryLocation& loc)
{
    const LSTATUS s = RegDeleteTreeW(hive_handle(loc.hive), registry_path(loc.key).c_str());
    if (s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND) {
        RegDeleteKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), KEY_WOW64_64KEY, 0);
        return;
    }
    win::throw_error("cannot delete registry key " + loc.key, static_cast<DWORD>(s));
}

RegistryLocation registry_location(Scope scope, std::string_view key)
{
    const std::string hive = scope == Scope::Machine ? "HKLM" : "HKCU";
    if (sandbox_root()) return {"HKCU", "Software/CyInstaller-Sandbox/" + hive + "/" + std::string(key)};
    return {hive, std::string(key)};
}

RegistryLocation registry_location_absolute(std::string_view path)
{
    std::string p(path);
    std::replace(p.begin(), p.end(), '\\', '/');
    const size_t slash = p.find('/');
    std::string  hive  = to_lower_ascii(p.substr(0, slash));
    std::string  key   = slash == std::string::npos ? "" : p.substr(slash + 1);
    Scope        scope;
    if (hive == "hkcu" || hive == "hkey_current_user") scope = Scope::User;
    else if (hive == "hklm" || hive == "hkey_local_machine") scope = Scope::Machine;
    else throw Error(ExitCode::InvalidManifest, "unsupported registry path \"" + std::string(path) + "\" (use HKCU/ or HKLM/)");
    return registry_location(scope, key);
}

namespace {

win::RegKey open_key(const RegistryLocation& loc, REGSAM access, bool create)
{
    win::RegKey   key;
    const LSTATUS s = create ? RegCreateKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, nullptr,
                                               REG_OPTION_NON_VOLATILE, access | KEY_WOW64_64KEY, nullptr, key.out(),
                                               nullptr)
                             : RegOpenKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0,
                                             access | KEY_WOW64_64KEY, key.out());
    if (s != ERROR_SUCCESS && create) win::throw_error("cannot open registry key " + loc.hive + "/" + loc.key, static_cast<DWORD>(s));
    return key;
}

} // namespace

void registry_set_string(const RegistryLocation& loc, std::string_view name, const std::string& value, bool expandable)
{
    win::RegKey        key = open_key(loc, KEY_SET_VALUE, true);
    const std::wstring w   = widen(value);
    const std::wstring n   = widen(name);
    const LSTATUS      s   = RegSetValueExW(key.get(), n.empty() ? nullptr : n.c_str(), 0, expandable ? REG_EXPAND_SZ : REG_SZ,
                                            reinterpret_cast<const BYTE*>(w.c_str()), static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t)));
    if (s != ERROR_SUCCESS) win::throw_error("cannot write registry value", static_cast<DWORD>(s));
}

void registry_set_dword(const RegistryLocation& loc, std::string_view name, uint32_t value)
{
    win::RegKey        key = open_key(loc, KEY_SET_VALUE, true);
    const std::wstring n   = widen(name);
    const DWORD        v   = value;
    const LSTATUS      s   = RegSetValueExW(key.get(), n.empty() ? nullptr : n.c_str(), 0, REG_DWORD,
                                            reinterpret_cast<const BYTE*>(&v), sizeof(v));
    if (s != ERROR_SUCCESS) win::throw_error("cannot write registry value", static_cast<DWORD>(s));
}

std::optional<std::string> registry_get_string(const RegistryLocation& loc, std::string_view name)
{
    win::RegKey key = open_key(loc, KEY_QUERY_VALUE, false);
    if (!key.get()) return std::nullopt;
    const std::wstring n    = widen(name);
    DWORD              type = 0, size = 0;
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
        return std::nullopt;
    if (type != REG_SZ && type != REG_EXPAND_SZ) return std::nullopt;
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type,
                         reinterpret_cast<BYTE*>(buf.data()), &size) != ERROR_SUCCESS)
        return std::nullopt;
    buf.resize(wcsnlen(buf.c_str(), buf.size()));
    return narrow(buf);
}

bool registry_value_exists(const RegistryLocation& loc, std::string_view name)
{
    win::RegKey key = open_key(loc, KEY_QUERY_VALUE, false);
    if (!key.get()) return false;
    const std::wstring n = widen(name);
    return RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void registry_delete_value(const RegistryLocation& loc, std::string_view name)
{
    win::RegKey key = open_key(loc, KEY_SET_VALUE, false);
    if (!key.get()) return;
    const std::wstring n = widen(name);
    const LSTATUS      s = RegDeleteValueW(key.get(), n.empty() ? nullptr : n.c_str());
    if (s != ERROR_SUCCESS && s != ERROR_FILE_NOT_FOUND) win::throw_error("cannot delete registry value", static_cast<DWORD>(s));
}

bool registry_key_is_empty(const RegistryLocation& loc)
{
    win::RegKey key = open_key(loc, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, false);
    if (!key.get()) return true;
    DWORD subkeys = 0, values = 0;
    if (RegQueryInfoKeyW(key.get(), nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr,
                         nullptr, nullptr) != ERROR_SUCCESS)
        return false;
    return subkeys == 0 && values == 0;
}

RegistryLocation environment_location(Scope scope)
{
    if (scope == Scope::Machine) return registry_location(scope, "SYSTEM/CurrentControlSet/Control/Session Manager/Environment");
    return registry_location(scope, "Environment");
}

void notify_environment_changed()
{
    if (sandbox_root()) return;
    DWORD_PTR result = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 2000, &result);
}

void notify_associations_changed()
{
    if (sandbox_root()) return;
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

namespace {

std::string to_hex(const BYTE* data, DWORD size)
{
    static const char* digits = "0123456789abcdef";
    std::string        out;
    out.reserve(size * 2);
    for (DWORD i = 0; i < size; ++i) {
        out += digits[data[i] >> 4];
        out += digits[data[i] & 0xF];
    }
    return out;
}

std::vector<BYTE> from_hex(const std::string& hex)
{
    std::vector<BYTE> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<BYTE>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return out;
}

nlohmann::json snapshot_key(HKEY key)
{
    nlohmann::json values = nlohmann::json::array();
    nlohmann::json subkeys = nlohmann::json::object();

    DWORD max_name = 0, max_data = 0, max_subkey = 0;
    RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, &max_subkey, nullptr, nullptr, &max_name, &max_data, nullptr,
                     nullptr);
    std::vector<wchar_t> name(max_name + 2);
    std::vector<BYTE>    data(max_data + 2);
    for (DWORD i = 0;; ++i) {
        DWORD name_len = static_cast<DWORD>(name.size()), data_len = static_cast<DWORD>(data.size()), type = 0;
        if (RegEnumValueW(key, i, name.data(), &name_len, nullptr, &type, data.data(), &data_len) != ERROR_SUCCESS) break;
        values.push_back({{"name", narrow(std::wstring_view(name.data(), name_len))},
                          {"type", type},
                          {"hex", to_hex(data.data(), data_len)}});
    }
    std::vector<wchar_t> sub(max_subkey + 2);
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(sub.size());
        if (RegEnumKeyExW(key, i, sub.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        const std::wstring child_name(sub.data(), len);
        win::RegKey        child;
        if (RegOpenKeyExW(key, child_name.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, child.out()) == ERROR_SUCCESS)
            subkeys[narrow(child_name)] = snapshot_key(child.get());
    }
    return {{"values", values}, {"keys", subkeys}};
}

void restore_key(const RegistryLocation& loc, const nlohmann::json& snap)
{
    win::RegKey   key;
    const LSTATUS s = RegCreateKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, nullptr,
                                      REG_OPTION_NON_VOLATILE, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, key.out(), nullptr);
    if (s != ERROR_SUCCESS) win::throw_error("cannot restore registry key " + loc.key, static_cast<DWORD>(s));
    for (const auto& v : snap.value("values", nlohmann::json::array())) {
        const std::wstring      name = widen(v.value("name", ""));
        const std::vector<BYTE> data = from_hex(v.value("hex", ""));
        RegSetValueExW(key.get(), name.empty() ? nullptr : name.c_str(), 0, v.value("type", REG_SZ),
                       data.empty() ? nullptr : data.data(), static_cast<DWORD>(data.size()));
    }
    for (const auto& [child, child_snap] : snap.value("keys", nlohmann::json::object()).items())
        restore_key({loc.hive, loc.key + "/" + child}, child_snap);
}

} // namespace

std::optional<nlohmann::json> registry_snapshot(const RegistryLocation& loc)
{
    win::RegKey key;
    if (RegOpenKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, KEY_READ | KEY_WOW64_64KEY, key.out()) !=
        ERROR_SUCCESS)
        return std::nullopt;
    return snapshot_key(key.get());
}

void registry_restore(const RegistryLocation& loc, const nlohmann::json& snapshot)
{
    delete_registry_key(loc);
    restore_key(loc, snapshot);
}

std::optional<nlohmann::json> registry_value_snapshot(const RegistryLocation& loc, std::string_view name)
{
    win::RegKey key;
    if (RegOpenKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY,
                      key.out()) != ERROR_SUCCESS)
        return std::nullopt;
    const std::wstring n    = widen(name);
    DWORD              type = 0, size = 0;
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
        return std::nullopt;
    std::vector<BYTE> data(size + 2);
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type, data.data(), &size) != ERROR_SUCCESS)
        return std::nullopt;
    return nlohmann::json{{"type", type}, {"hex", to_hex(data.data(), size)}};
}

void registry_value_restore(const RegistryLocation& loc, std::string_view name, const std::optional<nlohmann::json>& snapshot)
{
    if (!snapshot) {
        registry_delete_value(loc, name);
        return;
    }
    win::RegKey   key;
    const LSTATUS s = RegCreateKeyExW(hive_handle(loc.hive), registry_path(loc.key).c_str(), 0, nullptr,
                                      REG_OPTION_NON_VOLATILE, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, key.out(), nullptr);
    if (s != ERROR_SUCCESS) win::throw_error("cannot restore registry value in " + loc.key, static_cast<DWORD>(s));
    const std::wstring      n    = widen(name);
    const std::vector<BYTE> data = from_hex(snapshot->value("hex", ""));
    RegSetValueExW(key.get(), n.empty() ? nullptr : n.c_str(), 0, snapshot->value("type", REG_SZ),
                   data.empty() ? nullptr : data.data(), static_cast<DWORD>(data.size()));
}

// --- Environment ----------------------------------------------------------------------------------

std::optional<std::string> env_var(std::string_view name)
{
    wchar_t* value = nullptr;
    size_t   len   = 0;
    if (_wdupenv_s(&value, &len, widen(name).c_str()) != 0 || !value) return std::nullopt;
    std::string out = narrow(value);
    std::free(value);
    return out;
}

void set_env_var(std::string_view name, const std::optional<std::string>& value)
{
    // _wputenv_s updates both the C runtime copy (read by env_var) and the process environment
    // (inherited by child processes); an empty value removes the variable.
    _wputenv_s(widen(name).c_str(), value ? widen(*value).c_str() : L"");
}

uint32_t current_process_id() { return GetCurrentProcessId(); }

std::string os_name() { return "win"; }

std::string shortcut_extension() { return ".lnk"; }

// The registry does all of it on Windows (integration.cpp).
bool          uses_registry_integrations() { return true; }
DesktopResult desktop_file_association(Scope, const DesktopHandler&, const std::string&, const std::string&, const std::string&) { return {}; }
DesktopResult desktop_url_scheme(Scope, const DesktopHandler&, const std::string&) { return {}; }
DesktopResult desktop_path_links(Scope, const fs::path&) { return {}; }
void          remove_desktop_record(const nlohmann::json&) {}
bool          desktop_record_present(const nlohmann::json&) { return true; }

fs::path system_directory()
{
    wchar_t buf[MAX_PATH];
    GetSystemDirectoryW(buf, MAX_PATH);
    return fs::path(buf);
}

// An elevated process keeps its user on Windows: nothing to give back.
std::optional<InvokingUser> invoking_user() { return std::nullopt; }
void                        give_back_to_user(const fs::path&) {}
void                        give_back_user_folders() {}
void                        prepare_process() {}

// --- Once at the next sign-in -------------------------------------------------------------------------

namespace {

RegistryLocation run_once_key(Scope scope) { return registry_location(scope, "Software/Microsoft/Windows/CurrentVersion/RunOnce"); }

// Where a command too long for RunOnce is kept.
fs::path run_once_script(Scope scope, const std::string& name)
{
    std::wstring id;
    for (wchar_t c : widen(name)) id += iswalnum(c) || c == L'.' || c == L'-' ? c : L'-';
    return known_folders(scope).cyi_state / L"resume" / (id + L".cmd");
}

} // namespace

void run_once_at_next_login(Scope scope, const std::string& name, const fs::path& exe, const std::wstring& args)
{
    std::wstring command = quote_argument(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    // Windows ignores RunOnce commands longer than 259 characters (full paths add up quickly): a script
    // starts the command, then deletes itself.
    const fs::path script = run_once_script(scope, name);
    std::error_code ec;
    fs::remove(script, ec);
    if (command.size() > 259) {
        std::wstring escaped;   // % is special in a .cmd file
        for (wchar_t c : command) escaped += c == L'%' ? std::wstring(L"%%") : std::wstring(1, c);
        write_text_atomic(script, "@echo off\r\nchcp 65001 >nul\r\nstart \"\" " + narrow(escaped) + "\r\n(goto) 2>nul & del \"%~f0\"\r\n");
        command = quote_argument((system_directory() / L"cmd.exe").wstring()) + L" /d /s /c \"\"" + script.wstring() + L"\"\"";
        if (command.size() > 259)
            throw Error(ExitCode::InvalidArgs, "the command to run after the restart is longer than 259 characters");
    }
    registry_set_string(run_once_key(scope), name, narrow(command));
}

void cancel_run_once(Scope scope, const std::string& name)
{
    if (registry_value_exists(run_once_key(scope), name)) registry_delete_value(run_once_key(scope), name);
    std::error_code ec;
    fs::remove(run_once_script(scope, name), ec);
}

bool run_once_registered(Scope scope, const std::string& name) { return registry_value_exists(run_once_key(scope), name); }

} // namespace cyi
