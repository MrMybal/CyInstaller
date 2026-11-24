#pragma once

#include "cyi/context.hpp"
#include "cyi/manifest.hpp"
#include "cyi/variables.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

// Prerequisites: catalog, detection, download, verification, installation (docs/06-prerequisites.md).

struct PrereqDetectRule {
    std::string              type;   // registry | registry_names | file | command | uninstall_entry | package
    std::string              key;
    std::string              value;
    std::string              view = "64";   // 64 | 32 | both
    std::string              path;
    std::string              command;
    std::vector<std::string> args;
    std::string              version_regex;
    std::string              display_name_regex;
    std::vector<std::string> ignore_versions;
    bool                     same_major = false;   // the version must have the major version of min_version
    std::map<std::string, std::vector<std::string>> packages;   // package: manager -> names (the first installed counts)
};

struct PrereqSource {
    std::string                        type;   // url | url_by_arch | github_release | dotnet_release_metadata | system_package
    std::string                        url;
    std::map<std::string, std::string> urls;
    std::string                        file_name;
    std::string                        repo;
    std::string                        asset_regex;
    std::string                        tag;
    std::string                        product;
    std::string                        channel;
    std::map<std::string, std::vector<std::string>> packages;   // system_package: manager -> packages to install
};

struct PrereqVerify {
    std::string sha256;
    bool        sha256_from_source = false;
    bool        sha512_from_source = false;
    std::vector<std::string> authenticode_publishers;   // "authenticode_publisher": a name or a list of accepted names
};

struct PrereqInstall {
    std::vector<std::string> args_silent;
    std::vector<std::string> args_interactive;
    bool                     requires_admin = true;
    std::vector<int>         success_codes{0};
    std::vector<int>         already_installed_codes;
    std::vector<int>         reboot_codes{3010, 1641};
    int                      timeout_s              = 600;
    bool                     msi                    = false;
    bool                     reboot_before_continue = false;
};

struct PrereqDefinition {
    std::string                   id;
    std::string                   name;
    std::string                   homepage;
    std::vector<std::string>      platforms;   // win-x64 ... (empty = all)
    std::vector<PrereqDetectRule> detect;
    PrereqSource                  source;
    PrereqVerify                  verify;
    PrereqInstall                 install;
    std::string                   winget_id;
    std::string                   manual_url;
};

PrereqDefinition                     parse_prereq_definition(const nlohmann::json& j, std::vector<std::string>& errors);
const std::vector<PrereqDefinition>& prereq_catalog();   // embedded catalog/prerequisites.json
const PrereqDefinition*              find_catalog_prereq(std::string_view id);

// Linux package managers ("apt", "dnf", "zypper", "pacman"): the one of this system, "" if none.
std::string system_package_manager();
// Installed version of a package ("" if installed with an unreadable version), nothing if not installed.
std::optional<std::string> installed_package_version(const std::string& manager, const std::string& package);
// Upstream part of a distribution version: "1:2.43.0-1ubuntu7" -> "2.43.0" ("" if not numeric).
std::string upstream_version(std::string_view package_version);
// A package name that cannot be taken for an option: letters, digits, . + _ : @ -, not starting with -.
bool valid_package_name(std::string_view name) noexcept;

// Loose numeric versions: "14.40.33810.00", "v14.51", "8.0" (missing parts count as 0).
bool is_loose_version(std::string_view v) noexcept;
int  compare_loose_versions(std::string_view a, std::string_view b) noexcept;   // <0, 0, >0

// One prerequisite of an application, resolved for this machine.
struct PrereqItem {
    PrereqRequirement requirement;
    PrereqDefinition  definition;
    Variables         vars;          // {arch}, {channel}, {system}...
    std::string       name;          // display name, variables resolved
    std::string       state;         // present | missing | too_old
    std::string       found_version;

    bool satisfied() const noexcept { return state == "present"; }
    nlohmann::json to_json(const std::string& lang) const;
};

// The prerequisites of `m` that apply (conditions on `options`, platform), detected now.
std::vector<PrereqItem> evaluate_prerequisites(const Manifest& m, const nlohmann::json& options, const std::string& arch);

// Re-runs the detection of one item.
void detect_prerequisite(PrereqItem& item);

struct PrereqPolicy {
    bool install_required = false;   // --install-prereqs
    bool install_optional = false;   // --install-optional-prereqs
    bool decided          = false;   // the choice was already made (setup pages): never ask
};

struct PrereqOutcome {
    std::vector<nlohmann::json> records;          // for the receipt: { id, found_version, installed_by_cyinstaller }
    bool                        reboot_required        = false;
    bool                        reboot_before_continue = false;
};

// Checks the prerequisites and installs what is missing according to the policy and the user's answers.
// Throws Error(PrereqMissing) if a required prerequisite is still missing.
PrereqOutcome ensure_prerequisites(const Manifest& m, const nlohmann::json& options, const std::string& arch,
                                   const PrereqPolicy& policy, OperationContext& ctx, EventSink& ev);

// Downloads and verifies the installer of one item, without running it. Returns its path.
fs::path download_prerequisite(const PrereqItem& item, OperationContext& ctx, EventSink& ev);

// Executes a plan written by the engine (internal command "prereq-elevated", runs elevated).
// Each installer is verified again (SHA-256) before it runs.
nlohmann::json run_prereq_plan(const nlohmann::json& plan, EventSink& ev);

} // namespace cyi
