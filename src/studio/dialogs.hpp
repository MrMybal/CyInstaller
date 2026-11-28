#pragma once
#include <filesystem>
#include <optional>
namespace cyi::studio {
std::optional<std::filesystem::path> pick_file(const std::filesystem::path& start);
}
