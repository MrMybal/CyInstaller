// Read-only queries used by prerequisite detection: registry views, file versions, Authenticode.

#include "cyi/platform.hpp"

#include "cyi/text.hpp"
#include "win_util.hpp"

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <vector>

namespace cyi {
namespace {

HKEY hive_of(const std::string& hive)
{
    if (hive == "HKLM") return HKEY_LOCAL_MACHINE;
    if (hive == "HKCU") return HKEY_CURRENT_USER;
    throw Error(ExitCode::Error, "unsupported registry hive " + hive);
}

win::RegKey open_read(const RegistryLocation& loc, RegistryView view)
{
    std::wstring key = widen(loc.key);
    std::replace(key.begin(), key.end(), L'/', L'\\');
    win::RegKey k;
    const REGSAM sam = KEY_READ | (view == RegistryView::Wow32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY);
    if (RegOpenKeyExW(hive_of(loc.hive), key.c_str(), 0, sam, k.out()) != ERROR_SUCCESS) return win::RegKey();
    return k;
}

} // namespace

std::optional<std::string> registry_read_value(const RegistryLocation& loc, std::string_view name, RegistryView view)
{
    win::RegKey key = open_read(loc, view);
    if (!key.get()) return std::nullopt;
    const std::wstring n    = widen(name);
    DWORD              type = 0, size = 0;
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type, nullptr, &size) != ERROR_SUCCESS)
        return std::nullopt;
    std::vector<BYTE> data(size + sizeof(wchar_t));
    if (RegQueryValueExW(key.get(), n.empty() ? nullptr : n.c_str(), nullptr, &type, data.data(), &size) != ERROR_SUCCESS)
        return std::nullopt;
    if (type == REG_SZ || type == REG_EXPAND_SZ) {
        const auto* w = reinterpret_cast<const wchar_t*>(data.data());
        return narrow(std::wstring(w, wcsnlen(w, size / sizeof(wchar_t))));
    }
    if (type == REG_DWORD && size >= sizeof(DWORD)) return std::to_string(*reinterpret_cast<const DWORD*>(data.data()));
    if (type == REG_QWORD && size >= sizeof(ULONGLONG)) return std::to_string(*reinterpret_cast<const ULONGLONG*>(data.data()));
    return std::string();
}

std::vector<std::string> registry_value_names(const RegistryLocation& loc, RegistryView view)
{
    std::vector<std::string> out;
    win::RegKey              key = open_read(loc, view);
    if (!key.get()) return out;
    wchar_t name[16384];
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(std::size(name));
        if (RegEnumValueW(key.get(), i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.push_back(narrow(std::wstring_view(name, len)));
    }
    return out;
}

std::vector<std::string> registry_subkey_names(const RegistryLocation& loc, RegistryView view)
{
    std::vector<std::string> out;
    win::RegKey              key = open_read(loc, view);
    if (!key.get()) return out;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(std::size(name));
        if (RegEnumKeyExW(key.get(), i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out.push_back(narrow(std::wstring_view(name, len)));
    }
    return out;
}

std::string file_version(const fs::path& file)
{
    DWORD       handle = 0;
    const DWORD size   = GetFileVersionInfoSizeW(file.c_str(), &handle);
    if (size == 0) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data())) return {};
    VS_FIXEDFILEINFO* info = nullptr;
    UINT              len  = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &len) || !info) return {};
    return std::to_string(HIWORD(info->dwFileVersionMS)) + "." + std::to_string(LOWORD(info->dwFileVersionMS)) + "." +
           std::to_string(HIWORD(info->dwFileVersionLS)) + "." + std::to_string(LOWORD(info->dwFileVersionLS));
}

std::optional<std::string> authenticode_signer(const fs::path& file)
{
    WINTRUST_FILE_INFO fi{sizeof(fi)};
    fi.pcwszFilePath = file.c_str();

    WINTRUST_DATA wd{sizeof(wd)};
    wd.dwUIChoice          = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;   // works offline; the chain itself is still verified
    wd.dwUnionChoice       = WTD_CHOICE_FILE;
    wd.pFile               = &fi;
    wd.dwStateAction       = WTD_STATEACTION_VERIFY;
    wd.dwProvFlags         = WTD_CACHE_ONLY_URL_RETRIEVAL;

    GUID       action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &wd);

    std::optional<std::string> signer;
    if (status == ERROR_SUCCESS) {
        if (CRYPT_PROVIDER_DATA* prov = WTHelperProvDataFromStateData(wd.hWVTStateData)) {
            if (CRYPT_PROVIDER_SGNR* sgnr = WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0)) {
                if (sgnr->csCertChain > 0 && sgnr->pasCertChain && sgnr->pasCertChain[0].pCert) {
                    wchar_t name[512];
                    if (CertGetNameStringW(sgnr->pasCertChain[0].pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name,
                                           static_cast<DWORD>(std::size(name))) > 1)
                        signer = narrow(name);
                }
            }
        }
    }
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &wd);
    return signer;
}

fs::path find_in_path(const std::string& program)
{
    // An explicit list of folders: the folder of this executable (a setup run from Downloads) and the
    // current folder are never searched, and what an installer just added to PATH in the registry is
    // seen without starting this process again.
    std::wstring list;
    const auto   add = [&](const std::wstring& value) {
        if (value.empty()) return;
        if (!list.empty()) list += L';';
        list += value;
    };
    if (const DWORD size = GetEnvironmentVariableW(L"PATH", nullptr, 0)) {
        std::wstring value(size, L'\0');
        value.resize(GetEnvironmentVariableW(L"PATH", value.data(), size));
        add(value);
    }
    const std::pair<HKEY, const wchar_t*> sources[] = {
        {HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"},
        {HKEY_CURRENT_USER, L"Environment"}};
    for (const auto& [hive, key] : sources) {
        std::vector<wchar_t> raw(32768);
        DWORD                bytes = static_cast<DWORD>(raw.size() * sizeof(wchar_t));
        if (RegGetValueW(hive, key, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, raw.data(), &bytes) != ERROR_SUCCESS)
            continue;
        std::vector<wchar_t> expanded(32768);
        const DWORD          n = ExpandEnvironmentStringsW(raw.data(), expanded.data(), static_cast<DWORD>(expanded.size()));
        add(n > 0 && n <= expanded.size() ? std::wstring(expanded.data()) : std::wstring(raw.data()));
    }
    std::vector<wchar_t> buf(32768);
    const DWORD n = SearchPathW(list.c_str(), widen(program).c_str(), L".exe", static_cast<DWORD>(buf.size()), buf.data(), nullptr);
    if (n == 0 || n >= buf.size()) return {};
    return fs::path(std::wstring(buf.data(), n));
}

} // namespace cyi
