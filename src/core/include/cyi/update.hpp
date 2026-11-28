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

// Key rotation (docs/09-security.md §3): `to` becomes trusted because `from` signed it. The chain
// is kept in every later update.json, so an installation that skipped releases can follow it.
struct KeyRotation {
    std::string from;
    std::string to;
    std::string signature;   // of key_rotation_message(app_id, from, to) by `from`
};

std::string key_rotation_message(std::string_view app_id, std::string_view from, std::string_view to);
KeyRotation make_key_rotation(const std::string& app_id, const std::string& old_secret_key, const std::string& new_public_key);
// The last key reached from `trusted` through correctly signed links (`trusted` if none applies).
std::string follow_key_rotations(const std::vector<KeyRotation>& chain, const std::string& app_id, std::string trusted);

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
    std::vector<KeyRotation>    key_rotations;                       // oldest first
    SigningConfig              signing;
    bool                       has_signing_policy = false;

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
    std::vector<KeyRotation> key_rotations;
};
nlohmann::json build_update_json(const ReleaseManifestInput& input);

// The key rotation chain of a new release: the chain of the previous update.json, plus a new link
// when `rotate_from_secret` (the previous secret key) is given. When the previous update.json has
// its .sig next to it, checks that the manifest's publisher_key can be reached from the key that
// signed it (otherwise installed copies could never update). Throws Error.
std::vector<KeyRotation> release_key_rotations(const Manifest& m, const fs::path& previous_update,
                                               const std::string& rotate_from_secret);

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

// Startup confirmation after an update ({cyi_state}/apps/<id>/startup.json, docs/08 §3).
struct PendingConfirmation {
    std::string version;            // the version that must confirm
    std::string previous_version;   // the version a rollback would restore
    int         launches     = 0;   // launches seen by `startup` without confirmation
    int         max_launches = 3;
    std::string since;              // ISO 8601

    nlohmann::json             to_json() const;
    static PendingConfirmation from_json(const nlohmann::json& j);
};

std::optional<PendingConfirmation> load_pending_confirmation(Scope scope, std::string_view app_id);
void save_pending_confirmation(Scope scope, std::string_view app_id, const PendingConfirmation& p);
void clear_pending_confirmation(Scope scope, std::string_view app_id);

UpdateSettings load_update_settings(Scope scope, std::string_view app_id);
void           save_update_settings(Scope scope, std::string_view app_id, const UpdateSettings& settings);

} // namespace cyi
