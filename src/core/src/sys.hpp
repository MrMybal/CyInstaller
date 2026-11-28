#pragma once

// Operating system primitives used by the portable code of the engine (docs/01-architecture.md §3).
// One implementation per system: sys_windows.cpp (sys_linux.cpp to come). Nothing here knows about
// applications, receipts or manifests.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace cyi::sys {

namespace fs = std::filesystem;

// Renames `from` to `to` on the same volume, replacing `to` if `replace`; data written through to
// disk. Returns false (without throwing) only when the two paths are on different volumes, so that
// the caller can copy instead. Throws Error otherwise.
bool rename_path(const fs::path& from, const fs::path& to, bool replace);

// Deletes one file (a read-only one too). True if it is gone (or was already); otherwise false and
// `error` describes why.
bool delete_file(const fs::path& file, std::string& error);

// Deletes an empty directory; false if it is not empty or cannot be deleted.
bool remove_empty_directory(const fs::path& dir);

// Deletes a file or a directory tree without ever following a link found inside (a link is deleted
// as a link). Errors are appended; a missing path is not an error.
void remove_entry(const fs::path& path, std::vector<std::string>& errors);

// Makes a file writable again (read-only attribute or permission), so that it can be moved or deleted.
void clear_readonly(const fs::path& path);

// A symbolic link, junction or other reparse point.
bool is_link(const fs::path& path);

// Creates `dir`, which must not exist yet: false if it already exists, throws on any other error.
bool create_new_directory(const fs::path& dir);

// Free space for the current user on the volume of `path` (its first existing parent).
uint64_t free_space(const fs::path& path);

// Opens a file with a C stdio mode ("rb", "wb", "ab"): nullptr on failure.
std::FILE* open_file(const fs::path& file, const char* mode);

// Flushes a stdio file and asks the system to write its data to the disk (survives a power loss).
// False if the data could not be written.
bool sync_file(std::FILE* file);

// Linux: makes a file executable (0755) or not (0644), as stored in a package. Nothing on Windows.
void set_executable(const fs::path& file, bool executable);

// Cryptographically secure random bytes. Throws Error on failure.
void random_bytes(uint8_t* out, size_t size);

// Exclusive lock on a file that other processes cannot take at the same time; released by
// unlock_file (and by the system if the process dies). Returns nullptr if another process holds it.
void* lock_file(const fs::path& file, const std::string& content);
void  unlock_file(void* handle) noexcept;

// Gives a machine-wide folder to the system and administrators only (users read), inherited below.
// A folder that somebody else created beforehand (another owner, a link) cannot be trusted: its
// owner is replaced and its content, which that person may have prepared, is deleted. Throws Error
// when the folder cannot be secured.
void restrict_to_administrators(const fs::path& dir);

} // namespace cyi::sys
