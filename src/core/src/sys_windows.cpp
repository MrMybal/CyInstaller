// Windows implementation of the system primitives (sys.hpp).

#include "sys.hpp"

#include "cyi/text.hpp"
#include "win_util.hpp"

#include <aclapi.h>
#include <bcrypt.h>
#include <sddl.h>

namespace cyi::sys {

bool rename_path(const fs::path& from, const fs::path& to, bool replace)
{
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (MoveFileExW(from.c_str(), to.c_str(), flags)) return true;
    const DWORD err = GetLastError();
    if (err == ERROR_NOT_SAME_DEVICE) return false;
    win::throw_error("cannot move " + path_to_utf8(from) + " to " + path_to_utf8(to), err);
}

bool delete_file(const fs::path& file, std::string& error)
{
    SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
    if (DeleteFileW(file.c_str())) return true;
    const DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return true;
    error = win::format_error(err);
    return false;
}

bool remove_empty_directory(const fs::path& dir) { return RemoveDirectoryW(dir.c_str()) != 0; }

void remove_entry(const fs::path& p, std::vector<std::string>& errors)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return;   // already gone
    if (attrs & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(p.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);

    const bool is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (is_dir && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
        // Real directory: recurse, never following links found inside.
        WIN32_FIND_DATAW fd;
        HANDLE           h = FindFirstFileExW((p / L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch,
                                              nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                const std::wstring_view name = fd.cFileName;
                if (name == L"." || name == L"..") continue;
                remove_entry(p / fd.cFileName, errors);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }

    // Directories (real or link) are removed with RemoveDirectory; a directory link is removed as a link.
    const BOOL ok = is_dir ? RemoveDirectoryW(p.c_str()) : DeleteFileW(p.c_str());
    if (!ok) errors.push_back(path_to_utf8(p) + ": " + win::format_error(GetLastError()));
}

void clear_readonly(const fs::path& p)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(p.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
}

bool is_link(const fs::path& p)
{
    const DWORD attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

bool create_new_directory(const fs::path& dir)
{
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return false;
    win::throw_error("cannot create " + path_to_utf8(dir));
}

uint64_t free_space(const fs::path& p)
{
    fs::path existing = p;
    while (!existing.empty() && GetFileAttributesW(existing.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (existing == existing.parent_path()) break;
        existing = existing.parent_path();
    }
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(existing.c_str(), &available, nullptr, nullptr)) return UINT64_MAX;
    return available.QuadPart;
}

std::FILE* open_file(const fs::path& file, const char* mode)
{
    std::FILE* f = nullptr;
    return _wfopen_s(&f, file.c_str(), widen(mode).c_str()) == 0 ? f : nullptr;
}

void set_executable(const fs::path&, bool) {}

void random_bytes(uint8_t* out, size_t size)
{
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw Error(ExitCode::Error, "cannot generate random bytes");
}

void* lock_file(const fs::path& file, const std::string& content)
{
    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0 /* exclusive */, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) return nullptr;
        win::throw_error("cannot create lock file " + path_to_utf8(file), err);
    }
    DWORD written = 0;
    WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    return h;
}

void unlock_file(void* handle) noexcept
{
    if (handle) CloseHandle(static_cast<HANDLE>(handle));
}

void restrict_to_administrators(const fs::path& dir)
{
    // SYSTEM and Administrators: full control; Users: read and execute. Inherited by everything below.
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)",
                                                              SDDL_REVISION_1, &sd, nullptr))
        return;
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl    = nullptr;
    if (GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) && present) {
        std::wstring path = dir.wstring();
        SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, dacl, nullptr);
    }
    LocalFree(sd);
}

} // namespace cyi::sys
