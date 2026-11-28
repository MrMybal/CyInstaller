#include "cyi/security.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/operations.hpp"
#include "cyi/signing.hpp"
#include "cyi/state.hpp"
#include "cyi/text.hpp"
#include <algorithm>
#include <ctime>
#include <set>

namespace cyi {
namespace {
[[noreturn]] void policy_error(const std::string& message) {
    throw Error(ExitCode::InvalidManifest, "signing: " + message);
}
[[noreturn]] void untrusted(const std::string& message) {
    throw Error(ExitCode::IntegrityFailed, "update trust: " + message);
}
bool ed_key(const std::string& value) {
    try { return value.starts_with("ed25519:") && base64_decode(value.substr(8)).size() == 32; }
    catch (...) { return false; }
}
std::string root_message(const json& body) { return "CyInstaller root policy v1\n" + body.dump(); }
std::span<const uint8_t> as_bytes(const std::string& text) {
    return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}
json newest_root(const std::vector<fs::path>& documents, const SigningConfig& policy, const std::string& app_id) {
    json result;
    for (const auto& path : documents) {
        if (path.empty() || !fs::is_regular_file(path)) continue;
        if (fs::file_size(path) > 65536) untrusted("the root authorization document is too large");
        auto doc = read_json_file(path);
        // Even expired documents establish a minimum known version, but cannot authorize a release.
        const auto body = doc.at("signed");
        const auto msg = root_message(body);
        if (!verify_signature(as_bytes(msg), doc.at("signature").get<std::string>(), policy.root_key) ||
            body.value("app_id", "") != app_id || !body.contains("version") || !body["version"].is_number_unsigned())
            untrusted("the root authorization document is invalid");
        if (result.is_null() || body.at("version").get<uint64_t>() > result.at("signed").at("version").get<uint64_t>()) result = doc;
        else if (body.at("version") == result.at("signed").at("version") && body != result.at("signed"))
            untrusted("different root documents reuse the same version");
    }
    if (result.is_null()) untrusted("a signed root authorization document is required");
    (void)verify_root_policy(result, app_id, policy.root_key);
    return result;
}
} // namespace

json signing_policy_json(const SigningConfig& p) {
    json j = {{"mode", p.mode}};
    if (!p.publisher_key.empty()) j["publisher_key"] = p.publisher_key;
    if (!p.root_key.empty()) j["root_key"] = p.root_key;
    return j;
}
SigningConfig signing_policy_from_json(const json& j) {
    if (!j.is_object()) policy_error("must be an object");
    static const std::set<std::string> fields = {"mode", "publisher_key", "root_key", "authenticode_publisher"};
    for (auto it = j.begin(); it != j.end(); ++it) if (!fields.contains(it.key()) || !it.value().is_string())
        policy_error("unknown field or non-string value: " + it.key());
    SigningConfig p;
    p.mode = j.value("mode", "ed25519"); p.publisher_key = j.value("publisher_key", "");
    p.root_key = j.value("root_key", "");
    p.authenticode_publisher = j.value("authenticode_publisher", "");
    validate_signing_policy(p);
    const std::set<std::string> public_fields = [&] {
        std::set<std::string> allowed = {"mode", "authenticode_publisher"};
        if (p.mode == "ed25519" || p.mode == "root") allowed.insert("publisher_key");
        if (p.mode == "root") allowed.insert("root_key");
        return allowed;
    }();
    for (auto it = j.begin(); it != j.end(); ++it) if (!public_fields.contains(it.key())) policy_error("remove fields belonging to another verification mode: " + it.key());
    return p;
}
void validate_signing_policy(const SigningConfig& p) {
    if (p.mode != "ed25519" && p.mode != "root" && p.mode != "github")
        policy_error("mode must be ed25519, root or github");
    if ((p.mode == "ed25519" || p.mode == "root") && !ed_key(p.publisher_key)) policy_error("provide a valid Ed25519 publisher_key");
    if (p.mode == "root" && (!ed_key(p.root_key) || p.root_key == p.publisher_key)) policy_error("root_key must be a separate Ed25519 public key");
    if (p.mode != "root" && !p.root_key.empty()) policy_error("root_key is only valid in root mode");
    if (p.mode == "github" && !p.publisher_key.empty()) policy_error("clear publisher_key when selecting another verification mode");
}
SigningConfig installed_signing_policy(const Receipt& r) {
    auto p = r.signing;
    if (p.mode == "ed25519" || p.mode == "root") p.publisher_key = r.publisher_key;
    return p;
}
bool is_engine_security_file(const std::string& name) { return name == "cyinstaller-trust.json"; }
std::vector<std::string> security_engine_files(const SigningConfig& p) {
    std::vector<std::string> names;
    if (p.mode == "root") names.push_back("cyinstaller-trust.json");
    return names;
}
json effective_root_policy(const SigningConfig& p, const std::string& id, const std::vector<fs::path>& documents) {
    return newest_root(documents, p, id);
}
void validate_signing_transition(const SigningConfig& previous, const SigningConfig& next, bool authorized_key) {
    validate_signing_policy(previous); validate_signing_policy(next);
    // One way only. An installation that trusts its repository alone may start requiring signatures:
    // who publishes there already decides what is installed, so naming the key grants nothing more.
    // The reverse, and any other change of authority, needs a trusted new installer.
    if (previous.mode == "github" && next.mode != "github") return;
    if (previous.mode != next.mode) untrusted("an update cannot change the installed verification mode; use a trusted new installer");
    auto a = signing_policy_json(previous), b = signing_policy_json(next);
    if (authorized_key && (previous.mode == "ed25519" || previous.mode == "root")) { a.erase("publisher_key"); b.erase("publisher_key"); }
    if (a != b) untrusted("an update cannot replace its trusted authority, identity or public key");
}
SigningConfig release_policy(const fs::path& update_file, const SigningConfig& installed) {
    if (installed.mode != "github") return installed;
    try {
        std::error_code ec;
        if (!fs::is_regular_file(update_file, ec) || fs::file_size(update_file) > 8 * 1024 * 1024) return installed;
        const auto doc = read_json_file(update_file);
        if (doc.is_object() && doc.contains("signing"))
            if (auto next = signing_policy_from_json(doc.at("signing")); next.mode != "github") return next;
    } catch (const std::exception&) {
        // not readable as a policy: verify_release_metadata reports it
    }
    return installed;
}
void validate_security_resources(const SigningConfig& p, const fs::path& engine, bool require_current_root) {
    validate_signing_policy(p);
    if (p.mode == "root") {
        const auto file = engine / "cyinstaller-trust.json";
        if (!fs::is_regular_file(file) || fs::file_size(file) > 65536) policy_error("package a bounded public root authorization document with the engine");
        const auto doc = read_json_file(file);
        if (!doc.is_object() || !doc.contains("signed") || !doc["signed"].is_object() || !doc["signed"].value("app_id", json()).is_string())
            untrusted("malformed root authorization");
        (void)verify_root_policy(doc, doc["signed"]["app_id"].get<std::string>(), p.root_key, 0, require_current_root);
    }
}
void stage_security_resources(const SigningConfig& p, const fs::path& source, const SigningSession& session, const fs::path& destination) {
    fs::create_directories(destination);
    for (const auto& name : security_engine_files(p)) {
        fs::path from = source / name;
        if (name == "cyinstaller-trust.json" && !session.root_policy.empty()) from = session.root_policy;
        if (!fs::is_regular_file(from)) policy_error("missing public verifier resource: " + name);
        fs::copy_file(from, destination / name, fs::copy_options::overwrite_existing);
    }
    validate_security_resources(p, destination);
}
json create_root_policy(const std::string& app_id, const std::string& secret, const std::vector<std::string>& keys,
                        uint64_t version, int64_t expires) {
    if (!is_valid_app_id(app_id) || !version || keys.size() > 32 || expires <= std::time(nullptr))
        policy_error("root authorization needs app_id, increasing version, future expiration and at most 32 keys");
    std::set<std::string> unique;
    for (const auto& key : keys) if (!ed_key(key) || key == public_key_of(secret) || !unique.insert(key).second)
        policy_error("authorized release keys must be valid, distinct and different from the root key");
    json body = {{"type", "cyinstaller-root"}, {"schema_version", 1}, {"app_id", app_id}, {"version", version}, {"expires", expires}, {"keys", keys}};
    const auto msg = root_message(body);
    return {{"signed", body}, {"signature", sign_data(as_bytes(msg), secret)}};
}
json verify_root_policy(const json& doc, const std::string& app_id, const std::string& root, uint64_t minimum, bool require_current) {
    try {
        const auto body = doc.at("signed"); const auto message = root_message(body);
        if (!doc.is_object() || doc.size() != 2 || !body.is_object() || body.size() != 6 ||
            !body.at("expires").is_number_integer() || !ed_key(root) || !verify_signature(as_bytes(message), doc.at("signature").get<std::string>(), root) ||
            body.at("type") != "cyinstaller-root" || body.at("schema_version") != 1 || body.at("app_id") != app_id ||
            !body.at("version").is_number_unsigned() || body.at("version").get<uint64_t>() < std::max<uint64_t>(1, minimum) ||
            (require_current && body.at("expires").get<int64_t>() <= std::time(nullptr)) || !body.at("keys").is_array() ||
            body.at("keys").size() > 32) untrusted("invalid, expired or rolled-back root authorization");
        std::set<std::string> keys;
        for (const auto& key : body.at("keys")) if (!key.is_string() || !ed_key(key.get<std::string>()) || key == root || !keys.insert(key.get<std::string>()).second)
            untrusted("invalid authorized root-policy keys");
        return body;
    } catch (const json::exception&) { untrusted("malformed root authorization"); }
}
void sign_release_metadata(const fs::path& file, const Manifest& m, const SigningSession& session, const fs::path& engine) {
    validate_signing_policy(m.signing);
    const auto proof = file.parent_path() / "update.json.sig";
    if (m.signing.mode == "github") { std::error_code ec; fs::remove(proof, ec); return; }
    if (public_key_of(session.secret_key) != m.signing.publisher_key) policy_error("the private release key does not match publisher_key");
    if (m.signing.mode == "root") {
        const auto document = read_json_file(session.root_policy.empty() ? engine / "cyinstaller-trust.json" : session.root_policy);
        const auto body = verify_root_policy(document, m.app.id, m.signing.root_key);
        if (std::find(body.at("keys").begin(), body.at("keys").end(), m.signing.publisher_key) == body.at("keys").end())
            untrusted("this release key is not authorized by the root");
        write_json_atomic(file.parent_path() / "cyinstaller-trust.json", document);
    }
    write_text_atomic(proof, sign_data(read_file_bytes(file), session.secret_key) + "\n");
    (void)verify_release_metadata(file, m.signing, m.app.id, engine);
}
UpdateManifest verify_release_metadata(const fs::path& file, const SigningConfig& trusted, const std::string& app_id,
                                      const fs::path& engine, const std::vector<fs::path>& known_roots) {
    validate_signing_policy(trusted);
    if (fs::file_size(file) > 8 * 1024 * 1024) untrusted("update.json is too large");
    const auto bytes = read_file_bytes(file);
    json doc;
    try { doc = json::parse(bytes.begin(), bytes.end()); } catch (...) { untrusted("malformed update.json"); }
    // Only the installed policy chooses the verifier. Incoming metadata never selects a weaker one.
    auto next = doc.contains("signing") ? signing_policy_from_json(doc.at("signing")) : trusted;
    validate_signing_transition(trusted, next, trusted.mode == "ed25519" || trusted.mode == "root");
    // An installation that trusts its repository alone adopts the signed policy a release introduces:
    // this release is the first one verified with it, so it cannot announce a key it is not signed with.
    const bool           adopting = trusted.mode == "github" && next.mode != "github";
    const SigningConfig& policy   = adopting ? next : trusted;
    const auto proof = file.parent_path() / "update.json.sig";
    if (policy.mode != "github" && (!fs::is_regular_file(proof) || fs::file_size(proof) > 8 * 1024 * 1024)) untrusted("the release proof is missing or too large");
    if (policy.mode == "ed25519") {
        std::vector<KeyRotation> rotations;
        try { for (const auto& k : doc.value("key_rotations", json::array())) rotations.push_back({k.at("from"), k.at("to"), k.at("signature")}); }
        catch (...) { untrusted("malformed signing-key rotation chain"); }
        const auto signer = adopting ? policy.publisher_key : follow_key_rotations(rotations, app_id, policy.publisher_key);
        const auto signature = read_file_bytes(proof);
        if (!verify_signature(bytes, std::string(signature.begin(), signature.end()), signer) ||
            (doc.contains("signing") && next.publisher_key != signer)) untrusted("the Ed25519 signature is invalid");
    } else if (policy.mode == "root") {
        auto roots = known_roots; roots.push_back(engine / "cyinstaller-trust.json"); roots.push_back(file.parent_path() / "cyinstaller-trust.json");
        const auto root = newest_root(roots, policy, app_id);
        const auto& keys = root.at("signed").at("keys");
        if (!doc.contains("signing") || std::find(keys.begin(), keys.end(), next.publisher_key) == keys.end()) untrusted("the release signer was revoked or was not authorized by the root");
        const auto signature = read_file_bytes(proof);
        if (!verify_signature(bytes, std::string(signature.begin(), signature.end()), next.publisher_key)) untrusted("the delegated release signature is invalid");
    }
    auto update = UpdateManifest::parse(doc);
    if (update.app_id != app_id) untrusted("update.json belongs to another application");
    return update;
}
std::vector<std::string> release_proof_files(const SigningConfig& policy) {
    std::vector<std::string> files;
    if (policy.mode != "github") files.push_back("update.json.sig");
    if (policy.mode == "root") files.push_back("cyinstaller-trust.json");
    return files;
}
void fetch_release_proofs(ReleaseSource& source, const std::string& tag, const fs::path& dir,
                          const SigningConfig& installed, const DownloadOptions& options) {
    // The proofs of the policy the release is verified with: see release_policy.
    const auto policy = release_policy(dir / "update.json", installed);
    if (installed.mode != "github") {
        // A release that announces another authority is refused as such, before a proof it may not
        // even have is requested (a missing file would be reported as a network error).
        std::optional<SigningConfig> announced;
        try {
            const auto doc = read_json_file(dir / "update.json");
            if (doc.is_object() && doc.contains("signing")) announced = signing_policy_from_json(doc.at("signing"));
        } catch (const std::exception&) {
            // not readable as a policy: verify_release_metadata reports it
        }
        if (announced) validate_signing_transition(installed, *announced, true);
    }
    if (policy.mode != "github") source.fetch(tag, "update.json.sig", dir / "update.json.sig", options);
    // Root authorizations can revoke a signer without releasing a new application version.
    if (policy.mode == "root") source.fetch("cyinstaller-trust", "cyinstaller-trust.json", dir / "cyinstaller-trust.json", options);
}
UpdateManifest verify_installed_release(const fs::path& file, const Receipt& r) {
    const auto installed = installed_signing_policy(r);
    const auto policy    = release_policy(file, installed);
    const auto engine = r.install_dir.empty() ? current_executable().parent_path() : r.install_dir / kEngineFolder;
    std::vector<fs::path> roots;
    if (policy.mode == "root") {
        roots = {engine / "cyinstaller-trust.json"};
        // What was observed earlier counts only for the authority this installation already trusts.
        if (installed.mode == "root")
            for (const auto& state : {app_state_dir(r.scope, r.app_id), app_user_state_dir(r.scope, r.app_id)}) {
                std::error_code ec;
                for (const auto& entry : fs::directory_iterator(state / "trusted-root-policies", ec))
                    if (entry.is_regular_file(ec) && entry.path().extension() == ".json") roots.push_back(entry.path());
            }
        roots.push_back(file.parent_path() / "cyinstaller-trust.json");
    }
    if (installed.mode == "root") {
        const auto root = effective_root_policy(policy, r.app_id, roots);
        const auto name = std::to_string(root.at("signed").at("version").get<uint64_t>()) + ".json";
        // Versioned records retain the highest observation even when simultaneous checks finish out of order.
        write_json_atomic(app_user_state_dir(r.scope, r.app_id) / "trusted-root-policies" / name, root);
        if (r.scope == Scope::User || has_admin_rights_for_machine())
            write_json_atomic(app_state_dir(r.scope, r.app_id) / "trusted-root-policies" / name, root);
    }
    // Remember a valid revocation even when it correctly rejects the offered application release.
    return verify_release_metadata(file, installed, r.app_id, engine, roots);
}
} // namespace cyi
