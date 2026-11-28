#pragma once

#include "cyi/events.hpp"
#include "cyi/security.hpp"

#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

namespace cyi {

namespace fs = std::filesystem;

// Everything a release needs, from the built application (docs/10-ci-pipeline.md).
// `cyinstall release` runs this; the reusable GitHub workflow calls that command, so a release
// built on a developer machine and one built by the CI are identical.
struct ReleaseRequest {
    fs::path    manifest_file;    // .cyinstaller/cyinstaller.json
    fs::path    changelog_file;   // CHANGELOG.md
    fs::path    app_dir;          // the built application (what goes into the installation folder)
    fs::path    portable_app_dir; // optional portable-ready build; defaults to app_dir
    fs::path    out_dir;          // must not exist or be empty
    std::string version;
    std::string platform;         // "win-x64", "linux-x64"... (default: the system running the command)
    std::string secret_key;       // "ed25519-secret:..." (CYINSTALLER_SIGNING_KEY)
    fs::path    engine_dir;       // cyinstall.exe + cyinstall-ui.exe to ship
    fs::path    hooks_dir;        // default: <manifest folder>/hooks, copied into _hooks/
    bool        websetup = true;
    std::string sign_command;     // optional Authenticode command, "{file}" = the exe to sign
    fs::path    previous_update;  // update.json of the previous release, for the checks
    fs::path    notes_file;       // optional: writes the release notes (Markdown) there
    int         history = 20;
    std::string rotate_from_secret;   // previous secret key: adds a key rotation link (docs/09 §3)
    SigningSession signing_session;
    bool defer_signing = false; // explicit draft preparation for a remote/manual signing step
};

// Builds the release folder: payload zip, setup, websetup, engine zip, cyinstaller.json,
// update.json (+ .sig) and SHA256SUMS.txt. Returns a summary. Throws cyi::Error.
nlohmann::json build_release(const ReleaseRequest& request, EventSink& events);
// Signs an already prepared directory after rechecking every asset against update.json.
nlohmann::json finalize_release(const fs::path& directory, const SigningSession& session, const fs::path& verifier_dir);
UpdateManifest inspect_prepared_release(const fs::path& directory);

} // namespace cyi
