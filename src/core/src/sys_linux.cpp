// Linux implementation of the system primitives (sys.hpp).

#include "sys.hpp"

#include "cyi/error.hpp"
#include "cyi/text.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace cyi::sys {

namespace {

[[noreturn]] void throw_errno(const std::string& what, int err)
{
    throw Error(ExitCode::Error, what + ": " + std::strerror(err) + " (" + std::to_string(err) + ")");
}

} // namespace

bool rename_path(const fs::path& from, const fs::path& to, bool replace)
{
    int rc = 0;
    if (replace) {
        rc = ::rename(from.c_str(), to.c_str());
    } else {
        rc = ::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE);
        if (rc != 0 && (errno == EINVAL || errno == ENOSYS)) {   // file system without RENAME_NOREPLACE
            struct stat st {};
            if (::lstat(to.c_str(), &st) == 0) throw_errno("cannot move " + path_to_utf8(from) + " to " + path_to_utf8(to), EEXIST);
            rc = ::rename(from.c_str(), to.c_str());
        }
    }
    if (rc == 0) {
        // Make the rename durable: sync the destination folder.
        const int dir = ::open(to.parent_path().empty() ? "." : to.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir >= 0) {
            ::fsync(dir);
            ::close(dir);
        }
        return true;
    }
    if (errno == EXDEV) return false;
    throw_errno("cannot move " + path_to_utf8(from) + " to " + path_to_utf8(to), errno);
}

bool delete_file(const fs::path& file, std::string& error)
{
    if (::unlink(file.c_str()) == 0 || errno == ENOENT || errno == ENOTDIR) return true;
    error = std::strerror(errno);
    return false;
}

bool remove_empty_directory(const fs::path& dir) { return ::rmdir(dir.c_str()) == 0; }

void remove_entry(const fs::path& p, std::vector<std::string>& errors)
{
    struct stat st {};
    if (::lstat(p.c_str(), &st) != 0) return;   // already gone
    if (S_ISDIR(st.st_mode)) {
        // Real directory: recurse, never following links found inside (lstat above, unlink below).
        if (DIR* d = ::opendir(p.c_str())) {
            while (const dirent* e = ::readdir(d)) {
                const std::string_view name = e->d_name;
                if (name == "." || name == "..") continue;
                remove_entry(p / e->d_name, errors);
            }
            ::closedir(d);
        }
        if (::rmdir(p.c_str()) != 0) errors.push_back(path_to_utf8(p) + ": " + std::strerror(errno));
        return;
    }
    if (::unlink(p.c_str()) != 0 && errno != ENOENT) errors.push_back(path_to_utf8(p) + ": " + std::strerror(errno));
}

void clear_readonly(const fs::path& p)
{
    struct stat st {};
    if (::lstat(p.c_str(), &st) == 0 && !S_ISLNK(st.st_mode) && !(st.st_mode & S_IWUSR)) ::chmod(p.c_str(), st.st_mode | S_IWUSR);
}

bool is_link(const fs::path& p)
{
    struct stat st {};
    return ::lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode);
}

bool create_new_directory(const fs::path& dir)
{
    if (::mkdir(dir.c_str(), 0755) == 0) return true;
    if (errno == EEXIST) return false;
    throw_errno("cannot create " + path_to_utf8(dir), errno);
}

uint64_t free_space(const fs::path& p)
{
    fs::path existing = p;
    struct stat st {};
    while (!existing.empty() && ::stat(existing.c_str(), &st) != 0) {
        if (existing == existing.parent_path()) break;
        existing = existing.parent_path();
    }
    struct statvfs vfs {};
    if (::statvfs(existing.empty() ? "/" : existing.c_str(), &vfs) != 0) return UINT64_MAX;
    return static_cast<uint64_t>(vfs.f_bavail) * vfs.f_frsize;
}

std::FILE* open_file(const fs::path& file, const char* mode)
{
    const std::string m = std::string(mode) + "e";   // O_CLOEXEC: never inherited by a child process
    return std::fopen(file.c_str(), m.c_str());
}

bool sync_file(std::FILE* file)
{
    if (!file || std::fflush(file) != 0) return false;
    return ::fsync(::fileno(file)) == 0;
}

void set_executable(const fs::path& file, bool executable) { ::chmod(file.c_str(), executable ? 0755 : 0644); }

void random_bytes(uint8_t* out, size_t size)
{
    while (size > 0) {
        const ssize_t n = ::getrandom(out, size, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            throw Error(ExitCode::Error, "cannot generate random bytes");
        }
        out += n;
        size -= static_cast<size_t>(n);
    }
}

void* lock_file(const fs::path& file, const std::string& content)
{
    const int fd = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) throw_errno("cannot create lock file " + path_to_utf8(file), errno);
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        const int err = errno;
        ::close(fd);
        if (err == EWOULDBLOCK) return nullptr;
        throw_errno("cannot lock " + path_to_utf8(file), err);
    }
    if (::ftruncate(fd, 0) == 0) {
        const ssize_t ignored = ::write(fd, content.data(), content.size());
        (void)ignored;
    }
    return reinterpret_cast<void*>(static_cast<intptr_t>(fd) + 1);   // never nullptr, even for fd 0
}

void unlock_file(void* handle) noexcept
{
    if (handle) ::close(static_cast<int>(reinterpret_cast<intptr_t>(handle) - 1));   // releases the flock
}

void restrict_to_administrators(const fs::path& dir)
{
    // Created by root: root may write, everybody may read.
    ::chmod(dir.c_str(), 0755);
}

} // namespace cyi::sys
