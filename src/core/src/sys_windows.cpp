// Windows implementation of the system primitives (sys.hpp).

#include "sys.hpp"

#include "cyi/text.hpp"
#include "win_util.hpp"

#include <aclapi.h>
#include <bcrypt.h>
#include <io.h>
#include <sddl.h>

namespace cyi::sys {

bool rename_path(const fs::path& from, const fs::path& to, bool replace)
{
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    // An antivirus or the indexer may hold a new file open for a moment: a few short retries.
    DWORD err = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (MoveFileExW(from.c_str(), to.c_str(), flags)) return true;
        err = GetLastError();
        if (err == ERROR_NOT_SAME_DEVICE) return false;
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) break;
        if (GetFileAttributesW(from.c_str()) == INVALID_FILE_ATTRIBUTES) break;   // nothing to move: no point in waiting
        Sleep(40 * (attempt + 1));
    }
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

bool sync_file(std::FILE* file)
{
    if (!file || std::fflush(file) != 0) return false;
    const HANDLE h = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
    return h != INVALID_HANDLE_VALUE && FlushFileBuffers(h) != 0;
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
        if (err == ERROR_SHARING_VIOLATION) return nullptr;
        if (err == ERROR_ACCESS_DENIED) {
            // The lock of another process being deleted answers "access denied" too. No file at all:
            // this process simply may not write here (a machine-wide state folder without rights).
            const bool absent = GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES &&
                                (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND);
            if (!absent) return nullptr;
        }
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

namespace {

// Owned by the system or the administrators group, and a real folder (no junction to somewhere else).
bool is_trusted_machine_folder(const fs::path& dir)
{
    const DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    PSID                 owner = nullptr;
    PSECURITY_DESCRIPTOR sd    = nullptr;
    std::wstring         path  = dir.wstring();
    if (GetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &sd) != ERROR_SUCCESS)
        return false;
    const bool trusted = owner && (IsWellKnownSid(owner, WinBuiltinAdministratorsSid) || IsWellKnownSid(owner, WinLocalSystemSid));
    LocalFree(sd);
    return trusted;
}

} // namespace

void restrict_to_administrators(const fs::path& dir)
{
    // SYSTEM and Administrators: full control; Users: read and execute. Inherited by everything below.
    // The owner is the administrators group whatever the account and the policies of the machine.
    static const wchar_t* const kWithOwner = L"O:BAG:BAD:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)";
    static const wchar_t* const kDaclOnly  = L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)";
    struct Descriptor {
        PSECURITY_DESCRIPTOR sd = nullptr;
        explicit Descriptor(const wchar_t* sddl) { ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr); }
        ~Descriptor() { if (sd) LocalFree(sd); }
    };
    const Descriptor with_owner(kWithOwner), dacl_only(kDaclOnly);
    if (!with_owner.sd || !dacl_only.sd) win::throw_error("cannot prepare the protection of " + path_to_utf8(dir));

    for (int attempt = 0; attempt < 3; ++attempt) {
        // New folder: protected from its creation, nobody can slip anything into it.
        SECURITY_ATTRIBUTES sa{sizeof(sa), with_owner.sd, FALSE};
        if (CreateDirectoryW(dir.c_str(), &sa)) return;
        DWORD err = GetLastError();
        if (err == ERROR_INVALID_OWNER) {   // this account may not give ownership to the group: itself then
            sa.lpSecurityDescriptor = dacl_only.sd;
            if (CreateDirectoryW(dir.c_str(), &sa)) return;
            err = GetLastError();
        }
        if (err != ERROR_ALREADY_EXISTS) win::throw_error("cannot create " + path_to_utf8(dir), err);
        if (is_trusted_machine_folder(dir)) break;

        // Somebody without administrator rights created it first (any user may create a folder in
        // %ProgramData%): what it holds was not written by the engine. It is set aside, never read.
        uint8_t random[6];
        random_bytes(random, sizeof(random));
        std::wstring suffix = L".untrusted-";
        for (const uint8_t b : random) {
            static const wchar_t hex[] = L"0123456789abcdef";
            suffix += hex[b >> 4];
            suffix += hex[b & 15];
        }
        fs::path aside = dir;
        aside += suffix;
        if (!MoveFileExW(dir.c_str(), aside.c_str(), 0))
            win::throw_error("cannot set aside " + path_to_utf8(dir) + ", which was not created by an administrator");
    }
    if (!is_trusted_machine_folder(dir))
        throw Error(ExitCode::Error, path_to_utf8(dir) + " cannot be protected: it does not belong to the administrators");

    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl    = nullptr;
    if (!GetSecurityDescriptorDacl(dacl_only.sd, &present, &dacl, &defaulted) || !present)
        win::throw_error("cannot prepare the protection of " + path_to_utf8(dir));
    std::wstring path = dir.wstring();
    const DWORD  rc   = SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                              nullptr, nullptr, dacl, nullptr);
    if (rc != ERROR_SUCCESS) win::throw_error("cannot protect " + path_to_utf8(dir), rc);
}

} // namespace cyi::sys
