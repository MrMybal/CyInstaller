#pragma once
#include "cyi/release.hpp"
#include "cyi/context.hpp"

namespace cyi {
struct GitHubSigningRequest {
    fs::path directory;
    fs::path gh_executable;
    fs::path verifier_dir;
    SigningSession verification_session; // public tool resources only; no private key is sent
    std::string workflow = "sign-release.yml";
    std::string ref = "main";
    bool publish = false;
};

// Explicit authoring operations: never called by an application's updater or by local generation.
json sign_release_on_github(const GitHubSigningRequest& request, OperationContext& context);
json publish_root_authorization(const fs::path& document, const Manifest& manifest, const fs::path& gh_executable = {});
} // namespace cyi
