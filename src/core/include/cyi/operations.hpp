#pragma once

#include "cyi/context.hpp"
#include "cyi/manifest.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace cyi {
struct Receipt;

namespace fs = std::filesystem;

// The folder inside an installation that holds the engine copy.
inline constexpr std::wstring_view kEngineFolder = L"_cyinstall";

struct InstallRequest {
    std::string                             repo;             // "owner/repo": everything comes from its releases
    fs::path                                trusted_manifest; // with repo: the manifest of an online setup, whose policy the release must keep
    fs::path                                manifest_file;    // cyinstaller.json
    std::string                             payload;          // local .zip path or https:// URL
    std::string                             payload_sha256;   // optional for a local file, required for a URL
    std::string                             version;          // version being installed (SemVer)
    std::optional<Scope>                    scope;
    std::optional<fs::path>                 install_dir;
    std::string                             channel;          // default: manifest update.default_channel
    nlohmann::json                          options;          // provided option values (object) or null
    std::optional<std::vector<std::string>> components;       // empty = defaults
    bool                                    ask       = false;   // ask options/components through ctx.prompt
    bool                                    ask_all   = false;   // include collapsed option pages
    fs::path                                engine_dir;       // folder containing cyinstall.exe to copy
    bool                                    install_prereqs          = false;   // --install-prereqs
    bool                                    install_optional_prereqs = false;
    bool prereqs_decided = false;   // interface: the prerequisite choice was made on a page, never ask   // --install-optional-prereqs
    // When a prerequisite needs a restart before the installation can go on (reboot_before_continue): the
    // program and arguments that continue it, started once at the next sign-in. Called only then; nothing
    // returned (or no function) = the person runs the installation again by hand.
    std::function<std::optional<std::pair<fs::path, std::wstring>>()> resume_after_restart;
};

// Name of the entry that continues the installation of `app_id` after a restart.
std::string resume_entry_name(std::string_view app_id);

struct UninstallRequest {
    std::string            app_id;
    std::optional<Scope>   scope;
    bool                   clean = false;
    std::set<PathCategory> keep;             // with clean: categories to keep (config, data)
    std::set<PathCategory> include;          // categories deleted in addition (user_files)
    fs::path               relocation_dir;   // temporary copy of the engine to delete at the end
};

struct VerifyRequest {
    std::string          app_id;
    std::optional<Scope> scope;
};

struct RepairRequest {
    std::string          app_id;
    std::optional<Scope> scope;
    std::string          payload;          // local .zip or URL; empty = GitHub release of the installed version
    std::string          payload_sha256;
    fs::path             manifest_file;    // optional exact copy verified against the receipt's manifest hash
    fs::path             install_dir;      // lost receipt: the installation folder (default: Apps & features entry)
    bool                 full          = false;   // reinstall every file
    bool                 reset_options = false;
    bool                 reset_config  = false;
    bool                 ask           = false;
    fs::path             engine_dir;
    fs::path             relocation_dir;
    bool                 install_prereqs          = false;
    bool                 install_optional_prereqs = false;
    bool prereqs_decided = false;   // interface: the prerequisite choice was made on a page, never ask
};

struct ModifyRequest {
    std::string                             app_id;
    std::optional<Scope>                    scope;
    nlohmann::json                          options;      // values to change (object) or null
    std::optional<std::vector<std::string>> components;   // new selection, or keep the current one
    std::string                             payload;      // needed only when components are added
    std::string                             payload_sha256;
    bool                                    ask     = false;
    bool                                    ask_all = false;
    bool                                    install_prereqs          = false;
    bool                                    install_optional_prereqs = false;
    bool prereqs_decided = false;   // interface: the prerequisite choice was made on a page, never ask
};

struct CheckRequest {
    std::string          app_id;
    std::optional<Scope> scope;
    std::string          channel;      // empty = settings / installation channel
    bool                 auto_mode = false;   // --auto: respects auto_check and check_interval_hours
};

struct UpdateRequest {
    std::string          app_id;
    std::optional<Scope> scope;
    std::string          version;               // empty = newest of the channel
    std::string          channel;
    bool                 download_only = false;
    bool                 apply_only    = false;   // --apply: use what --download-only prepared when possible
    uint32_t             wait_pid      = 0;
    bool                 relaunch      = false;
    std::string          relaunch_args;
    fs::path             engine_dir;              // engine to install when the release has none
    std::string          debian_previous_key;      // protected native rollback trust anchor, never a CLI argument
    std::string          debian_previous_mode;     // verification mode of that previous release, same origin
    bool                 reinstall = false;       // native Debian repair, same signed version
    bool                 delegated = false;       // internal: already running a newer engine
    bool                 allow_downgrade = false; // with an exact `version` older than the installed one
    bool                 install_prereqs          = false;
    bool                 install_optional_prereqs = false;
    bool prereqs_decided = false;   // interface: the prerequisite choice was made on a page, never ask
};

struct RollbackRequest {
    std::string          app_id;
    std::optional<Scope> scope;
};

// Each returns the "result" payload or throws cyi::Error. `run_verify` reports problems with
// code 13 (VERIFY_FAILED) in the returned object instead of throwing.
nlohmann::json run_install(const InstallRequest& request, OperationContext& ctx);
nlohmann::json run_uninstall(const UninstallRequest& request, OperationContext& ctx);

// The receipt of an installation, rebuilt when it is lost from what the installation still says
// about itself (its folder, the Apps & features entry), without the network: enough to open the
// maintenance window or to uninstall. nullopt when nothing of the application is found.
std::optional<Receipt> recover_lost_receipt(const std::string& app_id, std::optional<Scope> scope);
// True when the setup of this version has something to put back: files, registrations or records.
bool installation_damaged(const Receipt& receipt);

// The offline setup of an application that is installed, run again without a window, on every
// system: a newer setup updates; the setup of the installed version repairs what is damaged and
// answers ALREADY_INSTALLED (18) when nothing is; an older setup changes nothing ("up_to_date")
// unless a downgrade is asked for.
struct SetupAgainRequest {
    std::string          app_id;
    std::optional<Scope> scope;
    fs::path             manifest_file;
    std::string          payload;
    std::string          payload_sha256;
    std::string          version;
    fs::path             engine_dir;
    bool                 install_prereqs          = false;
    bool                 install_optional_prereqs = false;
    bool                 allow_downgrade          = false;   // an older setup replaces a newer version
};
nlohmann::json run_setup_again(const SetupAgainRequest& request, OperationContext& ctx);
nlohmann::json run_verify(const VerifyRequest& request, OperationContext& ctx);
nlohmann::json run_repair(const RepairRequest& request, OperationContext& ctx);
nlohmann::json run_modify(const ModifyRequest& request, OperationContext& ctx);

// Updates (docs/08-updater.md). `run_check` returns code 0, 100 (update available) or 102 (ready).
// `run_update` may return {"delegated_exit_code": n} when a newer engine ran the operation itself.
nlohmann::json run_check(const CheckRequest& request, OperationContext& ctx);
nlohmann::json run_update(const UpdateRequest& request, OperationContext& ctx);
nlohmann::json run_rollback(const RollbackRequest& request, OperationContext& ctx);
// An update asked with `relaunch` could not happen after the application was told to quit: starts the
// version that is still installed again, once the application has exited and unless it still runs.
// `run_update` does it by itself; front ends call it when they fail before reaching it (rights refused).
void restart_after_failed_update(const UpdateRequest& request, EventSink& events) noexcept;
nlohmann::json run_skip(const std::string& app_id, std::optional<Scope> scope, const std::string& version);
// Startup confirmation (docs/08 §3): `startup` counts a launch of an updated version that has not
// confirmed yet (code 103 once too many), `confirm` ends the watch.
// `count` = false only evaluates (the interface, started after the application counted its launch).
nlohmann::json run_startup(const std::string& app_id, std::optional<Scope> scope, bool count = true);
nlohmann::json run_confirm(const std::string& app_id, std::optional<Scope> scope);
nlohmann::json run_config(const std::string& app_id, std::optional<Scope> scope, const std::string& key,
                          const std::optional<std::string>& value);

// Prerequisites of an installed application or of a manifest (docs/06-prerequisites.md).
struct PrereqRequest {
    std::string          app_id;          // or
    fs::path             manifest_file;
    std::optional<Scope> scope;
    nlohmann::json       options;         // for a manifest: option values (defaults otherwise)
    bool                 install          = false;   // false = check only
    bool                 download_only    = false;   // download and verify the missing ones, do not run them
    bool                 include_optional = false;
};
nlohmann::json run_prereq(const PrereqRequest& request, OperationContext& ctx);
nlohmann::json run_prereq_elevated(const fs::path& plan_file, const fs::path& result_file, OperationContext& ctx);

// Update from a local package (an offline setup newer than the installed version): same as `update`,
// without network. The manifest must declare the publisher key recorded at installation.
struct PackageUpdateRequest {
    std::string          app_id;
    std::optional<Scope> scope;
    fs::path             manifest_file;
    fs::path             payload_file;
    std::string          version;
    fs::path             engine_dir;
    bool                 install_prereqs          = false;
    bool                 install_optional_prereqs = false;
    bool                 prereqs_decided          = false;
    bool                 allow_downgrade          = false;   // the package may be older than the installation
};
nlohmann::json run_update_from_package(const PackageUpdateRequest& request, OperationContext& ctx);

// The folder next to an installation that keeps the previous version after an update.
fs::path previous_version_dir(const fs::path& install_dir);

// Option tools for `cyinstall options` (docs/07-cli.md).
nlohmann::json option_defaults_document(const Manifest& manifest, Scope scope);   // answer file with defaults
nlohmann::json option_schema_document(const Manifest& manifest, const std::string& lang);

} // namespace cyi
