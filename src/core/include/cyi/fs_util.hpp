#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

// Writes to a temporary file beside `file`, has its data written to the disk, then atomically replaces `file`.
void write_text_atomic(const fs::path& file, const std::string& content);
void write_json_atomic(const fs::path& file, const nlohmann::json& value);

nlohmann::json read_json_file(const fs::path& file);   // throws cyi::Error on failure

// Renames a file or directory (same volume), replacing nothing. Throws cyi::Error on failure.
void move_path(const fs::path& from, const fs::path& to);

// Free bytes available to the caller on the volume containing `p` (or its nearest existing parent).
uint64_t free_disk_space(const fs::path& p);

bool is_directory_empty(const fs::path& dir);

// A unique, newly created directory under `parent`, named "<prefix><random>".
fs::path create_unique_directory(const fs::path& parent, const std::wstring& prefix);

} // namespace cyi
