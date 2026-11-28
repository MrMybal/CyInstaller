#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

// Setup executables (docs/01-architecture.md §2): a copy of cyinstall-ui.exe with resources.
//
//   RCDATA "CYI_SETUP"       JSON: { schema_version, app_id, name, version, online, repo, channel, payload_file, payload_sha256 }
//   RCDATA "CYI_MANIFEST"    cyinstaller.json
//   RCDATA "CYI_PAYLOAD"     the package (offline setup only)
//   RCDATA "CYI_ENGINE_CLI"  cyinstall.exe       } copied into _cyinstall\ of the installation
//   RCDATA "CYI_ENGINE_UI"   cyinstall-ui.exe    } (the setup itself is not, it carries the payload)
//   RCDATA "CYI_LICENSE"     license text (optional)
//   ICON group 1             the application icon (optional)
//
// Resources are added before any Authenticode signature, so signing the setup stays possible.

struct PackRequest {
    fs::path    manifest_file;
    fs::path    payload_file;    // required unless online
    std::string version;
    bool        online = false;
    std::string channel = "stable";
    fs::path    ui_exe;          // cyinstall-ui.exe used as the setup program
    fs::path    cli_exe;         // cyinstall.exe
    fs::path    security_dir;    // optional verifier resources (default: beside cli_exe)
    fs::path    assets_dir;      // where app.icon and app.license are (default: the manifest's folder)
    fs::path    out_file;
};

// Builds the setup. Returns a summary (file, size, sha256...). Throws cyi::Error.
nlohmann::json pack_setup(const PackRequest& request);

// Exit code of cyinstall-ui started by a Linux setup (--setup-dir) that could not open its window (no
// display libraries, display unreachable): the setup goes on in the terminal. Internal, never shown.
constexpr int kSetupWindowUnavailable = 120;

struct EmbeddedSetup {
    nlohmann::json info;
    fs::path       dir;          // extraction folder
    fs::path       manifest;
    fs::path       payload;      // empty for an online setup
    fs::path       engine_dir;   // cyinstall.exe + cyinstall-ui.exe
    std::string    license;      // text, may be empty
};

// The setup information of the running executable, if it is a setup.
std::optional<nlohmann::json> embedded_setup_info();

// Writes the embedded files into `dir`.
EmbeddedSetup extract_embedded_setup(const fs::path& dir);

// Linux: the files of a setup already extracted by it (`files` holds setup.json, cyinstaller.json,
// the package, engine/ and license.txt); the interface is started on them (--setup-dir).
EmbeddedSetup open_extracted_setup(const fs::path& files);

} // namespace cyi
