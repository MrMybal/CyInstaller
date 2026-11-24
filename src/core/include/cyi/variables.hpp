#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace cyi {

namespace fs = std::filesystem;

// Resolves "{name}" placeholders (docs/03-manifest.md §2). "{{" and "}}" produce literal braces.
class Variables {
public:
    void set(std::string name, std::string value);
    void set_path(std::string name, const fs::path& value);   // stored with forward slashes
    bool has(std::string_view name) const;
    const std::string* find(std::string_view name) const;

    // Throws cyi::Error(InvalidManifest) for unknown or empty variables.
    std::string resolve(std::string_view text) const;
    fs::path    resolve_path(std::string_view text) const;   // resolve + absolute + normalized

    const std::map<std::string, std::string, std::less<>>& all() const noexcept { return vars_; }

private:
    std::map<std::string, std::string, std::less<>> vars_;
};

} // namespace cyi
