#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace cyi::cli {

// If the running executable is inside `install_dir`, copies the engine to a temporary folder,
// runs the same command from there (adding `extra_args` and "--relocated <folder>"), waits and
// returns its exit code. Returns nothing if no relocation is needed. See docs/05-installer.md §11.
std::optional<int> run_relocated_if_needed(const std::filesystem::path& install_dir, const std::wstring& extra_args = L"");

} // namespace cyi::cli
