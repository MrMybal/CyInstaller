#pragma once
#include <filesystem>
#include <string>

namespace cyi::studio {
inline constexpr const char* kStudioAppId = "cyberalien.cyinstallerstudio";

// Resolves only Studio's own managed engine, independently of the open authoring project.
std::filesystem::path self_update_engine(const std::filesystem::path& application_root);
void open_self_update(const std::filesystem::path& application_root, const std::string& language);
}
