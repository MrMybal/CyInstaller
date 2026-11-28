#pragma once

#include "cyi/manifest.hpp"
#include "cyi/platform.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cyi {

namespace fs = std::filesystem;

inline constexpr int kReceiptSchemaVersion = 1;

struct ResolvedPaths {
    fs::path                                  config;
    fs::path                                  data;
    fs::path                                  cache;
    fs::path                                  logs;
    std::vector<std::pair<fs::path, PathCategory>> extra;
};

struct ReceiptFile {
    std::string path;   // relative to install_dir, forward slashes
    std::string sha256;
    uint64_t    size = 0;
    std::string component;
};

// What the engine actually installed (docs/05-installer.md §2).
struct Receipt {
    int                      schema_version = kReceiptSchemaVersion;
    std::string              app_id;
    std::string              name;
    std::string              file_name;
    std::string              publisher;
    std::string              version;
    std::string              channel = "stable";
    Scope                    scope   = Scope::User;
    bool                     portable = false;
    std::string              package_name;     // nonempty only for dpkg-owned Debian installations
    std::string              package_version;  // Debian version (SemVer prerelease uses ~)
    std::string              arch    = "x64";
    fs::path                 install_dir;
    std::string              github;
    std::string              installed_at;
    std::string              updated_at;
    std::string              engine_version;
    int                      engine_protocol = 0;
    std::string              manifest_sha256;
    std::string              publisher_key;
    SigningConfig            signing;
    nlohmann::json           options = nlohmann::json::object();
    std::vector<std::string> components;
    ResolvedPaths            paths;
    std::vector<ReceiptFile> files;
    std::vector<nlohmann::json> integrations;   // { "type": "shortcut" | "registry_key", ... }
    std::vector<fs::path>    created_dirs;
    std::vector<nlohmann::json> prerequisites;   // { id, found_version, state, installed_by_cyinstaller }
    std::string              previous_version;
    // Rebuilt from the installation folder after the original was lost or damaged: the file list is
    // not known yet. The next repair restores every file of the package and clears it.
    bool                     rebuilt = false;
    struct Payload {
        std::string file;     // file name of the package
        std::string sha256;
        uint64_t    size = 0;
    } payload;               // the package this version was installed from (used by repair / modify)

    nlohmann::json to_json() const;
    static Receipt from_json(const nlohmann::json& j);   // throws cyi::Error(InvalidManifest)

    AppIdentity identity() const;
};

fs::path state_root(Scope scope);
fs::path app_state_dir(Scope scope, std::string_view app_id);

// The per-user part of an application's state: update cache, update settings, startup
// confirmation. For a "user" installation it is app_state_dir; for a "machine" installation it is
// %LOCALAPPDATA%\CyInstaller\machine-apps\<id>, so that what a person without administrator
// rights does (check, download, settings, confirm) never writes into %ProgramData% (docs/05 §2).
fs::path app_user_state_dir(Scope scope, std::string_view app_id);

// Restricts %ProgramData%\CyInstaller to SYSTEM and Administrators (users can only read), so that
// nothing an elevated operation relies on can be planted or changed by a user. A folder somebody
// without rights created beforehand is set aside, never read. Once per process, before the first
// access with administrator rights (state_root does it); nothing without those rights or in a sandbox.
void secure_machine_state_root();
fs::path receipt_path(Scope scope, std::string_view app_id);

// The receipt of an installation, or nothing when there is none. A receipt that cannot be understood
// (damaged file) is set aside as receipt.damaged.json and reported as missing: repair, or the setup
// run again, rebuilds it from the installation folder like a lost one. Throws for a receipt written
// by a newer engine, or a file that cannot be read.
std::optional<Receipt> load_receipt(Scope scope, std::string_view app_id);
void                   save_receipt(const Receipt& receipt);
std::vector<Receipt>   list_receipts(Scope scope);

// The installation of `app_id` in `scope`, or in either scope (user first) if `scope` is empty.
std::optional<Receipt> find_installed(std::string_view app_id, std::optional<Scope> scope = std::nullopt);

// The application an engine copy belongs to, when `exe` runs from the _cyinstall folder of an installation
// (read from app-install.json next to it). Lets an application call its updater without --app.
std::optional<std::string> app_id_of_engine(const fs::path& exe);

// Exclusive per-application operation lock ({cyi_state}/apps/<id>/lock).
// The lock file is deleted when the handle is closed, including when the process dies.
class OperationLock {
public:
    OperationLock(Scope scope, std::string_view app_id, std::string_view operation);   // throws Error(Locked)
    ~OperationLock();
    OperationLock(const OperationLock&)            = delete;
    OperationLock& operator=(const OperationLock&) = delete;

    void release() noexcept;

private:
    void* handle_ = nullptr;
};

} // namespace cyi
