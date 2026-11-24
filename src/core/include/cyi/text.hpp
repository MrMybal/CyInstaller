#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace cyi {

namespace fs = std::filesystem;

// UTF-8 <-> UTF-16 conversions (Windows APIs use UTF-16, JSON files use UTF-8).
std::wstring widen(std::string_view utf8);
std::string  narrow(std::wstring_view wide);

// Paths are stored in JSON as UTF-8 with forward slashes.
std::string path_to_utf8(const fs::path& p);
fs::path    path_from_utf8(std::string_view utf8);

std::string to_lower_ascii(std::string_view s);
bool        iequals(std::string_view a, std::string_view b) noexcept;
bool        iequals(std::wstring_view a, std::wstring_view b) noexcept;

// Case-insensitive, component-wise comparisons of absolute, normalized paths.
bool path_equals(const fs::path& a, const fs::path& b);
bool path_is_within(const fs::path& child, const fs::path& parent);   // child == parent or below it

// Removes trailing separators and "." / ".." components (lexically).
fs::path normalize_path(const fs::path& p);

// Current UTC time as ISO 8601 ("2026-11-24T10:00:00Z").
std::string utc_now_iso8601();

// User interface language: "fr", "en", ...
std::string ui_language();

} // namespace cyi
