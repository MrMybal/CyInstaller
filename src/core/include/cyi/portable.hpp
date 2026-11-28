#pragma once
#include "cyi/manifest.hpp"
#include <optional>

namespace cyi {
// Configured once before CLI/UI worker threads. Each portable copy owns its state.
void configure_portable(const fs::path& explicit_root = {});
std::optional<fs::path> portable_root();
std::string portable_app_id();
std::wstring portable_argument();
bool valid_portable_path(const std::string& path);
fs::path resolve_portable_path(const fs::path& relative);
fs::path portable_work_path(const fs::path& path, const wchar_t* suffix);
void apply_portable_policy(Manifest& manifest);
}
