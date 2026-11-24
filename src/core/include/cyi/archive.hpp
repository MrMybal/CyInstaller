#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

struct ArchiveEntry {
    std::string path;   // normalized, forward slashes, relative
    uint64_t    size   = 0;
    bool        is_dir = false;
};

struct ExtractedFile {
    std::string path;   // relative, forward slashes
    uint64_t    size = 0;
    std::string sha256;
};

// Returns false for paths that must never be extracted: absolute paths, drive letters, "..",
// reserved device names, alternate data streams, trailing dots/spaces...
bool is_safe_archive_path(std::string_view path) noexcept;

// Lists and validates every entry. Throws cyi::Error(IntegrityFailed) on any unsafe entry
// (unsafe path, symbolic link, encrypted entry, case-insensitive duplicate).
std::vector<ArchiveEntry> list_archive(const fs::path& zip);

// Progress callback: (bytes written, total bytes). Return false to cancel.
using ProgressFn = std::function<bool(uint64_t, uint64_t)>;

// Writes a zip from (archive path, source file) pairs. Archive paths use '/' and must pass
// is_safe_archive_path. Throws cyi::Error.
// Every entry gets Unix permissions (0644, or 0755 for the names in `executables` and, on Linux, for
// files that are executable), so that programs stay runnable when the package is extracted on Linux.
void create_archive(const fs::path& zip, const std::vector<std::pair<std::string, fs::path>>& entries,
                    const std::set<std::string>& executables = {});

// Every file below `dir`, as (relative path with '/', file), sorted.
std::vector<std::pair<std::string, fs::path>> directory_entries(const fs::path& dir);

// Selects the entries to extract (relative path, forward slashes). Empty = everything.
using EntryFilter = std::function<bool(const std::string&)>;

// Extracts into `destination` (created if needed). Every file's SHA-256 is computed while writing.
std::vector<ExtractedFile> extract_archive(const fs::path& zip, const fs::path& destination,
                                           const ProgressFn& progress = {}, const EntryFilter& filter = {});

} // namespace cyi
