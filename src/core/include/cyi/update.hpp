#pragma once

#include "cyi/manifest.hpp"
#include "cyi/version.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

inline constexpr int kUpdateSchemaVersion = 1;

// optional < recommended < critical
int  severity_rank(std::string_view severity) noexcept;   // -1 if unknown
bool is_valid_severity(std::string_view severity) noexcept;

struct ChangelogEntry {
    std::string version;
    std::string date;
    std::string severity = "recommended";
    bool        security = false;
    std::string minimum_version;
    std::string notes;   // Markdown
};

struct AssetRef {
    std::string file;
    std::string sha256;
    uint64_t    size           = 0;
    uint64_t    installed_size = 0;
};

// update.json (docs/04-update-manifest.md).
struct UpdateManifest {
    int                         schema_version = kUpdateSchemaVersion;
    std::string                 app_id;
    SemVer                      version;
    std::string                 channel = "stable";
    std::string                 released_at;
    std::string                 release_url;
    std::string                 severity = "recommended";
    bool                        security = false;
    std::optional<SemVer>       minimum_version;
    int                         engine_min_protocol = 1;
    std::string                 engine_version;
    AssetRef                    manifest;
    std::map<std::string, std::map<std::string, AssetRef>> assets;   // "win-x64" -> "payload" | "setup" | "engine"
    std::vector<ChangelogEntry> changelog;                           // newest first

    static UpdateManifest parse(const nlohmann::json& j);   // throws Error(InvalidManifest)
    const AssetRef*       asset(const std::string& platform, const std::string& kind) const noexcept;
};

// What an update means for an installed version (docs/04-update-manifest.md §3).
struct UpdateEvaluation {
    std::string                 severity = "optional";
    bool                        security  = false;
    bool                        mandatory = false;
    bool                        truncated = false;   // the installed version is older than the oldest entry
    std::vector<ChangelogEntry> missed;              // versions > installed, newest first
};

UpdateEvaluation evaluate_update(const UpdateManifest& update, const SemVer& installed);

// CHANGELOG.md in the "Keep a Changelog" format with <!-- cyinstaller: key=value ... --> metadata.
std::vector<ChangelogEntry> parse_changelog(const std::string& markdown);   // newest first

// Builds update.json for `version` from the manifest, the CHANGELOG and the release files in
// `assets_dir` (docs/10-ci-pipeline.md). Throws Error(InvalidManifest) on any inconsistency.
struct ReleaseManifestInput {
    fs::path    manifest_file;
    fs::path    changelog_file;
    fs::path    assets_dir;
    std::string version;
    int         history = 20;
};
nlohmann::json build_update_json(const ReleaseManifestInput& input);

// Per-application update settings ({cyi_state}/apps/<id>/settings.json).
struct UpdateSettings {
    std::string              channel;   // empty = installation channel
    bool                     auto_check = true;
    std::optional<bool>      auto_download;   // empty = manifest default
    std::vector<std::string> skipped_versions;
    int64_t                  last_check = 0;   // Unix time

    nlohmann::json        to_json() const;
    static UpdateSettings from_json(const nlohmann::json& j);
};

UpdateSettings load_update_settings(Scope scope, std::string_view app_id);
void           save_update_settings(Scope scope, std::string_view app_id, const UpdateSettings& settings);

} // namespace cyi
