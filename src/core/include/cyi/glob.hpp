#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cyi {

// Case-insensitive glob matching on relative paths with forward slashes.
//   *   any characters except '/'
//   **  any characters including '/' ("dir/**" matches everything below dir, "**/x" also matches "x")
//   ?   one character except '/'
bool glob_match(std::string_view pattern, std::string_view path) noexcept;
bool glob_match_any(const std::vector<std::string>& patterns, std::string_view path) noexcept;

// How specific a pattern is: number of literal characters (used to pick the best component).
size_t glob_specificity(std::string_view pattern) noexcept;

} // namespace cyi
