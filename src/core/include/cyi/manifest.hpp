#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;
using json   = nlohmann::json;

inline constexpr int kManifestSchemaVersion = 1;

enum class Scope { User, Machine };
std::string_view     to_string(Scope s) noexcept;
std::optional<Scope> scope_from_string(std::string_view s) noexcept;

// A string, or an object { "en": "...", "fr": "..." }.
struct LocalizedText {
    std::map<std::string, std::string> values;   // "" = language-neutral

    static LocalizedText from_json(const json& j);
    std::string          get(std::string_view lang) const;   // lang -> "en" -> "" -> first
    bool                 empty() const noexcept { return values.empty(); }
};

enum class PathCategory { Install, Config, Data, Cache, Logs, UserFiles };
std::string_view            to_string(PathCategory c) noexcept;
std::optional<PathCategory> path_category_from_string(std::string_view s) noexcept;

struct AppInfo {
    std::string   id;
    std::string   name;
    std::string   file_name;
    std::string   publisher;
    LocalizedText description;
    std::string   homepage;
    std::string   icon;      // relative to .cyinstaller/
    std::string   banner;
    std::string   license;
};

// platforms.windows / platforms.linux: what the application provides for one system.
struct PlatformSection {
    bool                     declared = false;   // present in the manifest
    std::vector<std::string> archs{"x64"};
    std::string              min_os;
    std::string              main_executable;
};
using WindowsPlatform = PlatformSection;

struct InstallConfig {
    std::vector<Scope>          scopes{Scope::User};
    Scope                       default_scope = Scope::User;
    std::map<Scope, std::string> default_dir;   // unresolved
    bool                        allow_custom_dir     = true;
    bool                        launch_after_install = true;
};

struct ExtraPath {
    std::string  path;   // unresolved
    PathCategory category = PathCategory::Data;
};

struct PathsConfig {   // unresolved
    std::string            config;
    std::string            data;
    std::string            cache;
    std::string            logs;
    std::vector<ExtraPath> extra;
};

enum class OptionType { Bool, String, Int, Number, Choice, MultiChoice, Path, Text };
std::string_view          to_string(OptionType t) noexcept;
std::optional<OptionType> option_type_from_string(std::string_view s) noexcept;

struct OptionChoice {
    std::string   value;
    LocalizedText label;
};

struct OptionDef {
    std::string               id;
    OptionType                type = OptionType::Bool;
    LocalizedText             label;
    LocalizedText             description;
    json                      default_value;   // may contain {variables} in strings
    std::string               page = "general";
    bool                      required   = false;
    bool                      modifiable = true;
    json                      when;            // null = always
    std::vector<OptionChoice> choices;
    std::optional<double>     min;
    std::optional<double>     max;
    std::optional<size_t>     min_length;
    std::optional<size_t>     max_length;
    std::string               pattern;
    std::string               path_kind = "directory";
    bool                      create    = false;
    bool                      builtin   = false;   // engine-provided (desktop_shortcut, ...)
};

enum class ShortcutLocation { StartMenu, Desktop, Startup };
std::string_view                to_string(ShortcutLocation l) noexcept;
std::optional<ShortcutLocation> shortcut_location_from_string(std::string_view s) noexcept;

struct ShortcutDef {
    ShortcutLocation location = ShortcutLocation::StartMenu;
    std::string      name;
    std::string      target;
    std::string      args;
    std::string      icon;
    std::string      working_dir;
    std::string      description;
    json             when;   // null = always
};

struct ProcessesConfig {
    std::string              close_strategy     = "ask";   // ask | graceful | force
    int                      graceful_timeout_s = 10;
    std::vector<std::string> extra_names;
};

struct SigningConfig {
    std::string mode = "ed25519";          // ed25519 | root | sigstore | cosign | github
    std::string publisher_key;            // "ed25519:<base64>"
    std::string root_key;                 // separate Ed25519 authority (root mode)
    std::string cosign_public_key;        // PEM SubjectPublicKeyInfo, never a KMS credential
    std::string certificate_identity;     // exact Fulcio identity (no regular expression)
    std::string certificate_oidc_issuer;  // exact HTTPS OIDC issuer
    std::string authenticode_publisher;   // reserved, see docs/09-security.md §4
};

struct UpdateConfig {
    std::vector<std::string> channels{"stable"};
    std::string              default_channel      = "stable";
    int                      check_interval_hours = 24;
    bool                     auto_download        = true;
    bool                     confirm_startup      = false;   // the app calls `confirm` once it started correctly
    int                      confirm_attempts     = 3;       // launches without confirmation before offering a rollback
};

struct ComponentDef {
    std::string              id;
    LocalizedText            label;
    LocalizedText            description;
    bool                     required         = false;
    bool                     default_selected = true;
    std::vector<std::string> files;   // globs relative to the payload root
};

struct OptionPage {
    std::string   id;
    LocalizedText title;
    LocalizedText description;
    bool          collapsed = false;
};

struct FileAssociationDef {
    std::string extension;   // ".monapp"
    std::string prog_id;
    std::string description;
    std::string icon;
    std::string command;
    json        when;
};

struct UrlProtocolDef {
    std::string scheme;
    std::string command;
    std::string description;
    json        when;
};

struct PathEnvDef {
    std::vector<std::string> dirs;
    json                     when;
};

struct RegistryDef {
    std::string key;      // relative to HKCU (user) or HKLM (machine)
    json        values;   // { "Name": "string" | integer }
    json        when;
};

struct HookDef {
    std::string              run;
    std::vector<std::string> args;
    int                      timeout_s  = 60;
    std::string              on_failure = "rollback";   // rollback | warn | ignore
    bool                     elevated   = false;
    bool                     hidden     = true;
};

inline constexpr std::string_view kHookNames[] = {"pre_install", "post_install", "pre_update",  "post_update",
                                                  "post_repair", "post_modify",  "pre_uninstall", "post_uninstall"};

struct LegacyDetect {
    std::string type;   // registry_key | registry_value | path
    std::string key;
    std::string name;
    json        equals;
    std::string path;
};

struct LegacyAction {
    std::string              type;   // run_uninstaller | migrate | delete_path | delete_registry | delete_shortcut | hook
    std::string              from_registry;
    std::string              path;
    std::vector<std::string> args;
    int                      timeout_s = 120;
    std::string              from;
    std::string              to;
    std::string              mode = "move_if_target_empty";
    std::string              key;
    std::string              run;
    bool                     elevated   = false;
    std::string              on_failure = "warn";   // warn | abort
};

struct LegacyConfig {
    std::vector<LegacyDetect> detect;
    std::vector<LegacyAction> actions;
    bool                      empty() const noexcept { return actions.empty(); }
};

// An entry of "prerequisites" (docs/06-prerequisites.md). The definition comes from the catalog
// (by id) or from the "definition" object; it is interpreted by cyi/prereq.hpp.
struct PrereqRequirement {
    std::string   id;
    std::string   min_version;
    std::string   arch;          // empty = the application's architecture
    bool          required = true;
    LocalizedText reason;
    json          when;
    json          definition;    // null = catalog entry
};

struct LinuxPackagesConfig {
    bool run = true;
    struct Debian {
        bool enabled = false;
        std::string package;       // defaults to app.id
        std::string maintainer;    // explicit Debian Maintainer field
        std::string depends;
        std::string section = "utils";
        struct Apt {
            bool enabled = false;  // optional publisher repository; GitHub updates still work without it
            std::string uri;
            std::string suite = "stable";
            std::vector<std::string> components{"main"};
            std::string key_file;  // ASCII-armored OpenPGP public key, relative to the manifest
        } apt;
    } deb;
};

struct Manifest {
    LinuxPackagesConfig linux_packages;
    struct PortableConfig {
        bool windows = false;
        bool linux_enabled = false;
        std::string config = "UserData/config";
        std::string data = "UserData/data";
        std::string cache = "UserData/cache";
        std::string logs = "UserData/logs";
        std::vector<std::string> preserve;
    } portable;
    int                             schema_version = kManifestSchemaVersion;
    std::vector<PrereqRequirement>  prerequisites;
    AppInfo                         app;
    std::string                     github;   // "owner/repo"
    PlatformSection                 windows;
    PlatformSection                 linux_platform;

    // The section of the system the engine runs on ("win" or "linux", see os_name()).
    const PlatformSection& target() const;
    // The section for "win" or "linux", nullptr for another name or an undeclared section.
    const PlatformSection* section(std::string_view os) const;
    InstallConfig                   install;
    PathsConfig                     paths;
    std::vector<std::string>        mutable_files;
    std::vector<std::string>        exclude_files;
    std::vector<ComponentDef>       components;
    std::vector<OptionDef>          options;
    std::vector<OptionPage>         option_pages;
    std::vector<ShortcutDef>        shortcuts;
    std::vector<FileAssociationDef> file_associations;
    std::vector<UrlProtocolDef>     url_protocols;
    std::vector<PathEnvDef>         path_env;
    std::vector<RegistryDef>        registry;
    ProcessesConfig                 processes;
    std::map<std::string, HookDef>  hooks;
    LegacyConfig                    legacy;
    UpdateConfig                    update;
    SigningConfig                   signing;
    json                            raw;   // the original document

    const OptionDef*    find_option(std::string_view id) const noexcept;
    const ComponentDef* find_component(std::string_view id) const noexcept;
    const HookDef*      find_hook(std::string_view name) const noexcept;
    const OptionPage*   find_page(std::string_view id) const noexcept;
};

struct Diagnostic {
    enum class Severity { Error, Warning };
    Severity    severity = Severity::Error;
    std::string pointer;   // JSON pointer, e.g. "/app/id"
    std::string message;
};

struct ManifestLoadResult {
    std::optional<Manifest> manifest;
    std::vector<Diagnostic> diagnostics;

    bool        ok() const noexcept { return manifest.has_value(); }
    std::string error_summary() const;   // errors only, one per line
};

ManifestLoadResult parse_manifest(const json& document);
ManifestLoadResult load_manifest_file(const fs::path& file);

bool is_valid_app_id(std::string_view id) noexcept;

} // namespace cyi
