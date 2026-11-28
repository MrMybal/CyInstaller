#pragma once

#include "cyi/manifest.hpp"
#include "cyi/update.hpp"
#include "cyi/releases.hpp"
#include <functional>

namespace cyi {
struct Receipt;
class EventSink;

// Public verification policy. Private keys are session inputs, never part of it.
json signing_policy_json(const SigningConfig& policy);
SigningConfig signing_policy_from_json(const json& value);
void validate_signing_policy(const SigningConfig& policy);
SigningConfig installed_signing_policy(const Receipt& receipt);
std::vector<std::string> security_engine_files(const SigningConfig& policy);
// An update keeps the installed authority. The one exception goes one way only: an installation that
// trusts its repository alone ("github") may adopt the signed policy (ed25519 or root) of a release.
void validate_signing_transition(const SigningConfig& previous, const SigningConfig& next, bool authorized_key = false);
// The policy a downloaded update.json is verified with: the installed one, or the signed policy it
// introduces to an installation in "github" mode.
SigningConfig release_policy(const fs::path& update_file, const SigningConfig& installed);

struct SigningSession {
    std::string secret_key;
    fs::path root_policy;   // public, root-signed authorization document
};

void sign_release_metadata(const fs::path& update_file, const Manifest& manifest,
                           const SigningSession& session, const fs::path& verifier_dir);

// The installer supplies the trusted policy; a downloaded update cannot select a weaker verifier.
UpdateManifest verify_release_metadata(const fs::path& update_file, const SigningConfig& trusted,
                                      const std::string& app_id, const fs::path& verifier_dir,
                                      const std::vector<fs::path>& known_root_policies = {});
json effective_root_policy(const SigningConfig& policy, const std::string& app_id, const std::vector<fs::path>& documents);
std::vector<std::string> release_proof_files(const SigningConfig& policy);
// `directory` already holds update.json: the proofs fetched are those of release_policy.
void fetch_release_proofs(ReleaseSource& source, const std::string& tag, const fs::path& directory,
                          const SigningConfig& installed, const DownloadOptions& options = {});
UpdateManifest verify_installed_release(const fs::path& file, const Receipt& receipt);
bool is_engine_security_file(const std::string& name);

// Root documents contain a monotonic version, expiration and an explicit list of authorized release keys.
json create_root_policy(const std::string& app_id, const std::string& root_secret,
                        const std::vector<std::string>& authorized_keys, uint64_t version,
                        int64_t expires_unix);
json verify_root_policy(const json& document, const std::string& app_id, const std::string& root_public,
                        uint64_t minimum_version = 0, bool require_current = true);
// The root document packaged with an engine. It must be current when a release or a setup is built;
// an installation or an update only checks that it is authentic (require_current_root = false): the
// authorization in force is the newest one known or published, not the copy of the day of the build.
void validate_security_resources(const SigningConfig& policy, const fs::path& engine_dir, bool require_current_root = true);
void stage_security_resources(const SigningConfig& policy, const fs::path& source_engine,
                              const SigningSession& session, const fs::path& destination);
} // namespace cyi
