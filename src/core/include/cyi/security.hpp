#pragma once

#include "cyi/manifest.hpp"
#include "cyi/update.hpp"
#include "cyi/releases.hpp"
#include <functional>

namespace cyi {
struct Receipt;
class EventSink;

// Public verification policy. Private keys, KMS references and local tool paths are session inputs.
json signing_policy_json(const SigningConfig& policy);
SigningConfig signing_policy_from_json(const json& value);
void validate_signing_policy(const SigningConfig& policy);
SigningConfig installed_signing_policy(const Receipt& receipt);
bool needs_cosign(const SigningConfig& policy);
std::vector<std::string> security_engine_files(const SigningConfig& policy);
void validate_signing_transition(const SigningConfig& previous, const SigningConfig& next, bool authorized_key = false);

struct SigningSession {
    std::string secret_key;
    fs::path cosign_exe;
    fs::path trusted_root; // public Sigstore trust material, packaged with the verifier
    std::string cosign_key; // local encrypted cosign key or KMS URI; never serialized
    std::optional<std::string> cosign_password; // optional session override of COSIGN_PASSWORD
    fs::path root_policy;   // public, root-signed authorization document
    bool allow_identity_login = false; // explicit consent to OIDC login/public transparency services
};

// Only compiled-in official Cosign hashes are accepted (currently v3.1.4).
// Every invocation is checked, including --version; no environment/manifest hash override.
void validate_cosign(const fs::path& executable);
std::string cosign_public_key(const fs::path& executable, const std::string& key_reference,
                              const std::optional<std::string>& password = {});
void fetch_sigstore_trusted_root(const fs::path& cosign_executable, const fs::path& destination);
void validate_sigstore_trusted_root(const fs::path& file);
void verify_cosign_bundle(const fs::path& blob, const fs::path& bundle,
                          const SigningConfig& trusted, const fs::path& verifier_dir);
void sign_release_metadata(const fs::path& update_file, const Manifest& manifest,
                           const SigningSession& session, const fs::path& verifier_dir);

// The installer supplies trusted executable/root material; a downloaded update cannot select a verifier.
UpdateManifest verify_release_metadata(const fs::path& update_file, const SigningConfig& trusted,
                                      const std::string& app_id, const fs::path& verifier_dir,
                                      const std::vector<fs::path>& known_root_policies = {});
json effective_root_policy(const SigningConfig& policy, const std::string& app_id, const std::vector<fs::path>& documents);
std::vector<std::string> release_proof_files(const SigningConfig& policy);
void fetch_release_proofs(ReleaseSource& source, const std::string& tag, const fs::path& directory,
                          const SigningConfig& policy, const DownloadOptions& options = {});
UpdateManifest verify_installed_release(const fs::path& file, const Receipt& receipt);
bool is_engine_security_file(const std::string& name);

// Root documents contain a monotonic version, expiration and an explicit list of authorized release keys.
json create_root_policy(const std::string& app_id, const std::string& root_secret,
                        const std::vector<std::string>& authorized_keys, uint64_t version,
                        int64_t expires_unix);
json verify_root_policy(const json& document, const std::string& app_id, const std::string& root_public,
                        uint64_t minimum_version = 0, bool require_current = true);
void validate_security_resources(const SigningConfig& policy, const fs::path& engine_dir);
void stage_security_resources(const SigningConfig& policy, const fs::path& source_engine,
                              const SigningSession& session, const fs::path& destination);
} // namespace cyi
