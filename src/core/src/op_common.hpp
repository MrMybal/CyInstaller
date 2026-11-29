#pragma once
#include "cyi/portable.hpp"

// Helpers shared by the operations (internal).

#include "cyi/context.hpp"
#include "cyi/events.hpp"
#include "cyi/manifest.hpp"
#include "cyi/platform.hpp"
#include "cyi/state.hpp"
#include "cyi/text.hpp"
#include "cyi/variables.hpp"
#include "hooks.hpp"

#include <ctime>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cyi {
class Transaction;
struct RepairRequest;
}

namespace cyi::detail {

// Sends events both to the caller's sink and to a log file.
class OperationLog {
public:
    OperationLog(EventSink& outer, const fs::path& log_file)
    {
        tee_.add(&outer);
        std::error_code ec;
        fs::create_directories(log_file.parent_path(), ec);
        if (!ec) {
            file_ = std::make_unique<FileEventSink>(log_file.wstring());
            tee_.add(file_.get());
        }
        path_ = log_file;
    }
    EventSink&      events() { return tee_; }
    const fs::path& path() const { return path_; }

private:
    TeeEventSink                   tee_;
    std::unique_ptr<FileEventSink> file_;
    fs::path                       path_;
};

inline std::string log_file_stamp()
{
    std::string s = utc_now_iso8601();   // 2026-11-24T10:00:00Z -> 2026-11-24T10-00-00
    for (auto& c : s)
        if (c == ':') c = '-';
    if (!s.empty() && s.back() == 'Z') s.pop_back();
    return s;
}

inline fs::path operation_log_path(Scope scope, std::string_view app_id, std::string_view operation)
{
    return app_state_dir(scope, app_id) / L"logs" / widen(log_file_stamp() + "_" + std::string(operation) + ".log");
}

// Variables available before options and install_dir are known (docs/03-manifest.md §2).
Variables base_variables(const Manifest& m, Scope scope, const std::string& version, const std::string& arch);

// Every variable of an existing installation (options, install_dir, paths.*).
Variables receipt_variables(const Manifest& m, const Receipt& r);

inline fs::path shortcut_folder(const KnownFolders& k, ShortcutLocation location)
{
    switch (location) {
    case ShortcutLocation::StartMenu: return k.startmenu;
    case ShortcutLocation::Desktop:   return k.desktop;
    case ShortcutLocation::Startup:   return k.startup;
    }
    return k.startmenu;
}

// --- Components -------------------------------------------------------------------------------

// The component a payload file belongs to: the one with the most specific matching pattern.
// "" = no component designates it (always installed).
std::string component_of(const Manifest& m, std::string_view path);

// Validated selection: required components are always included. `requested` empty = defaults
// (or `current` when given).
std::vector<std::string> select_components(const Manifest& m, const std::optional<std::vector<std::string>>& requested,
                                           const std::vector<std::string>* current);

// Whether a payload file is installed with this component selection (files.exclude applied).
bool file_selected(const Manifest& m, std::string_view path, const std::vector<std::string>& components);

// --- Options ----------------------------------------------------------------------------------

// Validates `values` (complete or partial) against the manifest, over `base`. Throws Error(InvalidArgs).
nlohmann::json validated_options(const Manifest& m, const nlohmann::json& base, const nlohmann::json& values);

// --- Payload ----------------------------------------------------------------------------------

struct PayloadSource {
    std::string source;            // local path, https URL, or empty = GitHub release of the version
    std::string expected_sha256;   // checked if not empty
};

// Returns a local, verified package. Downloads go to {cyi_state}/apps/<id>/cache/.
fs::path obtain_payload(const PayloadSource& src, const Manifest& m, Scope scope, const std::string& version,
                        const std::string& arch, OperationContext& ctx, EventSink& ev);

// The conventional release URL of a package (docs/02-repository-convention.md §6).
std::string release_payload_url(const Manifest& m, const std::string& version, const std::string& arch);

// --- Installation pieces ----------------------------------------------------------------------

// Copies cyinstall(.exe, -ui.exe) and the manifest into `engine_dir`, recording the undo in `tx`.
void copy_engine(const fs::path& engine_src_dir, const fs::path& manifest_file, const fs::path& engine_dir,
                 Transaction& tx);

nlohmann::json app_install_json(const Receipt& r);
void           write_app_install_json(const Receipt& r, Transaction& tx);

// Writes the "Apps & features" entry and returns its integration record.
nlohmann::json register_uninstall_entry(const Manifest& m, const Receipt& r, Transaction& tx);

// The manifest copy of an installation (_cyinstall/cyinstaller.json).
std::optional<Manifest> load_installed_manifest(const Receipt& r);
// Only an absent directory qualifies; inaccessible folders and dangling links do not.
bool installation_folder_missing(const Receipt& r);
// A folder that is not empty but is this application's own: it still holds the engine record of this
// application (_cyinstall/app-install.json), or the uninstallation of this application left it
// behind (files it did not own, or could not delete). Its setup installs there again; any other
// occupied folder is refused.
bool is_own_install_dir(const Manifest& m, Scope scope, const fs::path& dir);
// The folder an uninstallation could not remove, remembered in the state of the application.
void remember_former_folder(const Receipt& r);
void forget_former_folder(Scope scope, std::string_view app_id);
inline constexpr wchar_t kFormerInstallFile[] = L"former-install.json";
// A setup may restore exactly the manifest recorded by the installation, never a new policy.
std::optional<Manifest> load_repair_manifest(const Receipt& r, const fs::path& file);

HookContext hook_context(const Receipt& r, std::string_view operation, const OperationContext& ctx);

// Closes the application's running processes (docs/05-installer.md §4). Throws Error(AppRunning).
void close_running_app(const Receipt& r, const ProcessesConfig& cfg, OperationContext& ctx, EventSink& ev);

// Folders created for "path" options with "create": true.
void create_option_folders(const Manifest& m, const nlohmann::json& options, Receipt& r, Transaction& tx);

// --- Shared by maintenance and update ---------------------------------------------------------

inline fs::path sibling(const fs::path& p, const wchar_t* suffix)
{
    return portable_work_path(p,suffix);
}

// Identity of an integration record (to compare two lists of records).
std::string integration_key(const nlohmann::json& record);

// Replaces the receipt, keeping the previous one restorable.
void save_receipt_tx(const Receipt& r, Transaction& tx);

// Options of an installation over the manifest defaults (new options get their default value,
// options removed from the manifest are dropped).
nlohmann::json current_options(const Manifest& m, const Receipt& r);

struct Opened {
    Receipt  receipt;
    Manifest manifest;
};
// Undoes what an operation that died left on `app_id` (its journal), under the lock of the application,
// in the scopes this process may write. Called before the state of the application is read: files
// without a receipt, or a receipt that no longer matches the files, are never taken as the current
// state. Throws Error(Locked) when another operation is running.
void recover_interrupted(const std::string& app_id, std::optional<Scope> scope, EventSink& events);

// The receipt and the manifest copy of an installation, after recover_interrupted. Throws
// NotInstalled / ElevationDenied / InvalidManifest.
// `require_admin` = false: the operation only reads the installation (update --download-only).
// `stand_in`: the manifest used when the copy of the installation is lost and nothing else can
// replace it (the manifest of the package a setup updates with).
Opened open_installation(const std::string& app_id, std::optional<Scope> scope, EventSink& events, bool require_admin = true,
                         const fs::path& repair_manifest = {}, const Manifest* stand_in = nullptr);

// The receipt of an installation whose receipt was lost or damaged, rebuilt from its folder
// (op_maintenance.cpp) and saved, marked `rebuilt`. Throws NotInstalled when no folder is found.
Receipt rebuild_lost_receipt(const RepairRequest& req, EventSink& ev);

// Backup folders that could not be deleted (a running engine) are deleted after exit.
void schedule_leftover_backups(const Receipt& r);

// Removes the integrations of `old_records` that are not in `new_records` (undoable).
void remove_obsolete_integrations(const Receipt& r, const std::vector<nlohmann::json>& old_records,
                                  const std::vector<nlohmann::json>& new_records, Transaction& tx, EventSink& ev);

} // namespace cyi::detail
