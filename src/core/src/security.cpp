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
#include <regex>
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
bool pem_key(const std::string& value) {
    return value.starts_with("-----BEGIN PUBLIC KEY-----") && value.find("-----END PUBLIC KEY-----") != std::string::npos &&
           value.find("PRIVATE") == std::string::npos && value.size() < 32768;
}
bool single_line(const std::string& value) { return value.find_first_of("\r\n\0", 0, 3) == std::string::npos; }
std::string run_cosign(const fs::path& exe, const std::vector<std::string>& values,
                       const std::map<std::wstring, std::wstring>& environment = {}) {
    std::wstring args;
    for (const auto& value : values) { if (!args.empty()) args += L" "; args += quote_argument(widen(value)); }
    RunOptions opts;
    opts.timeout = std::chrono::minutes(10);
    opts.environment.assign(environment.begin(), environment.end());
    std::string output;
    opts.on_output = [&](const std::string& line) { output += line + "\n"; };
    auto result = run_captured(exe, args, opts);
    if (result.timed_out || result.exit_code != 0)
        throw Error(ExitCode::IntegrityFailed, "cosign did not complete successfully (exit " + std::to_string(result.exit_code) + ")");
    return output;
}
std::string root_message(const json& body) { return "CyInstaller root policy v1\n" + body.dump(); }
std::span<const uint8_t> as_bytes(const std::string& text) {
    return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}
struct Temporary {
    fs::path path = create_unique_directory(fs::temp_directory_path(), L"cyinstall-trust-");
    ~Temporary() { std::vector<std::string> errors; remove_tree(path, errors); }
};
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
    if (!p.cosign_public_key.empty()) j["cosign_public_key"] = p.cosign_public_key;
    if (!p.certificate_identity.empty()) j["certificate_identity"] = p.certificate_identity;
    if (!p.certificate_oidc_issuer.empty()) j["certificate_oidc_issuer"] = p.certificate_oidc_issuer;
    return j;
}
SigningConfig signing_policy_from_json(const json& j) {
    if (!j.is_object()) policy_error("must be an object");
    static const std::set<std::string> fields = {"mode", "publisher_key", "root_key", "cosign_public_key", "certificate_identity", "certificate_oidc_issuer", "authenticode_publisher"};
    for (auto it = j.begin(); it != j.end(); ++it) if (!fields.contains(it.key()) || !it.value().is_string())
        policy_error("unknown field or non-string value: " + it.key());
    SigningConfig p;
    p.mode = j.value("mode", "ed25519"); p.publisher_key = j.value("publisher_key", "");
    p.root_key = j.value("root_key", ""); p.cosign_public_key = j.value("cosign_public_key", "");
    p.certificate_identity = j.value("certificate_identity", ""); p.certificate_oidc_issuer = j.value("certificate_oidc_issuer", "");
    p.authenticode_publisher = j.value("authenticode_publisher", "");
    validate_signing_policy(p);
    const std::set<std::string> public_fields = [&] {
        std::set<std::string> allowed = {"mode", "authenticode_publisher"};
        if (p.mode == "ed25519" || p.mode == "root") allowed.insert("publisher_key");
        if (p.mode == "root") allowed.insert("root_key");
        if (p.mode == "cosign") allowed.insert("cosign_public_key");
        if (p.mode == "sigstore") { allowed.insert("certificate_identity"); allowed.insert("certificate_oidc_issuer"); }
        return allowed;
    }();
    for (auto it = j.begin(); it != j.end(); ++it) if (!public_fields.contains(it.key())) policy_error("remove fields belonging to another verification mode: " + it.key());
    return p;
}
void validate_signing_policy(const SigningConfig& p) {
    if (p.mode != "ed25519" && p.mode != "root" && p.mode != "sigstore" && p.mode != "cosign" && p.mode != "github")
        policy_error("mode must be ed25519, root, sigstore, cosign or github");
    if ((p.mode == "ed25519" || p.mode == "root") && !ed_key(p.publisher_key)) policy_error("provide a valid Ed25519 publisher_key");
    if (p.mode == "root" && (!ed_key(p.root_key) || p.root_key == p.publisher_key)) policy_error("root_key must be a separate Ed25519 public key");
    if (p.mode != "root" && !p.root_key.empty()) policy_error("root_key is only valid in root mode");
    if (p.mode != "ed25519" && p.mode != "root" && !p.publisher_key.empty()) policy_error("clear publisher_key when selecting another verification mode");
    if (p.mode == "cosign" && !pem_key(p.cosign_public_key)) policy_error("cosign requires a PEM public key");
    if (p.mode != "cosign" && !p.cosign_public_key.empty()) policy_error("cosign_public_key is only valid in cosign mode");
    if (p.mode == "sigstore") {
        if (p.certificate_identity.empty() || !single_line(p.certificate_identity) || p.certificate_identity.find('*') != std::string::npos)
            policy_error("Sigstore requires an exact certificate_identity, not a wildcard");
        static const std::regex issuer("^https://[^/@?#\\s]+(?:/[^?#\\s]*)?$");
        if (!std::regex_match(p.certificate_oidc_issuer, issuer)) policy_error("Sigstore requires an exact HTTPS certificate_oidc_issuer");
    } else if (!p.certificate_identity.empty() || !p.certificate_oidc_issuer.empty()) policy_error("certificate identity fields are only valid in sigstore mode");
}
SigningConfig installed_signing_policy(const Receipt& r) {
    auto p = r.signing;
    if (p.mode == "ed25519" || p.mode == "root") p.publisher_key = r.publisher_key;
    return p;
}
bool needs_cosign(const SigningConfig& p) { return p.mode == "sigstore" || p.mode == "cosign"; }
bool is_engine_security_file(const std::string& name) {
    return name == exe_name("cosign") || name == "sigstore-trusted-root.json" || name == "cyinstaller-trust.json" || name == "cosign-LICENSE.txt";
}
std::vector<std::string> security_engine_files(const SigningConfig& p) {
    std::vector<std::string> names;
    if (needs_cosign(p)) { names.push_back(exe_name("cosign")); names.push_back("cosign-LICENSE.txt"); }
    if (p.mode == "sigstore") names.push_back("sigstore-trusted-root.json");
    if (p.mode == "root") names.push_back("cyinstaller-trust.json");
    return names;
}
json effective_root_policy(const SigningConfig& p, const std::string& id, const std::vector<fs::path>& documents) {
    return newest_root(documents, p, id);
}
void validate_signing_transition(const SigningConfig& previous, const SigningConfig& next, bool authorized_key) {
    validate_signing_policy(previous); validate_signing_policy(next);
    if (previous.mode != next.mode) untrusted("an update cannot change the installed verification mode; use a trusted new installer");
    auto a = signing_policy_json(previous), b = signing_policy_json(next);
    if (authorized_key && (previous.mode == "ed25519" || previous.mode == "root")) { a.erase("publisher_key"); b.erase("publisher_key"); }
    if (a != b) untrusted("an update cannot replace its trusted authority, identity or public key");
}
void validate_cosign(const fs::path& executable) {
    if (executable.empty() || !fs::is_regular_file(executable)) policy_error("provide the matching cosign executable beside the engine");
    auto j = json::parse(run_cosign(fs::absolute(executable), {"version", "--json"}));
    auto v = SemVer::parse(j.value("gitVersion", ""));
    if (!v || v->major != 3 || *v < *SemVer::parse("3.1.4")) policy_error("use a patched cosign v3, version 3.1.4 or newer (v4 requires a reviewed adapter)");
}
std::string cosign_public_key(const fs::path& exe, const std::string& key, const std::optional<std::string>& password) {
    validate_cosign(exe);
    std::map<std::wstring, std::wstring> environment;
    if (password) environment[L"COSIGN_PASSWORD"] = widen(*password);
    auto out = run_cosign(fs::absolute(exe), {"public-key", "--key", key}, environment);
    auto start = out.find("-----BEGIN PUBLIC KEY-----"), end = out.find("-----END PUBLIC KEY-----");
    if (start == std::string::npos || end == std::string::npos) policy_error("cosign did not return a public key");
    return out.substr(start, end + 24 - start) + "\n";
}
void fetch_sigstore_trusted_root(const fs::path& executable, const fs::path& destination) {
    validate_cosign(executable);
    Temporary cache;
    run_cosign(fs::absolute(executable), {"initialize"}, {{L"TUF_ROOT", cache.path.wstring()}, {L"TUF_ROOT_JSON", L""}, {L"TUF_MIRROR", L""}});
    for (const auto& entry : fs::recursive_directory_iterator(cache.path)) {
        if (!entry.is_regular_file() || entry.path().filename() != "trusted_root.json") continue;
        const auto doc = read_json_file(entry.path());
        if (!doc.contains("certificateAuthorities") || !doc.contains("tlogs")) continue;
        write_json_atomic(destination, doc);
        return;
    }
    policy_error("cosign did not retrieve an authenticated Sigstore trusted root");
}
void validate_sigstore_trusted_root(const fs::path& file) {
    if (!fs::is_regular_file(file) || fs::file_size(file) > 1024 * 1024) policy_error("provide a bounded public Sigstore trusted root JSON");
    const auto root = read_json_file(file);
    if (!root.is_object() || !root.value("mediaType", "").starts_with("application/vnd.dev.sigstore.trustedroot+json;") ||
        !root.contains("tlogs") || !root["tlogs"].is_array() || root["tlogs"].empty() ||
        !root.contains("certificateAuthorities") || !root["certificateAuthorities"].is_array() || root["certificateAuthorities"].empty())
        policy_error("the file is not public Sigstore trust material");
    const std::set<std::string> allowed = {"mediaType", "tlogs", "ctlogs", "certificateAuthorities", "timestampAuthorities"};
    for (auto it = root.begin(); it != root.end(); ++it) if (!allowed.contains(it.key())) policy_error("unexpected field in public Sigstore trust material");
    const auto text = root.dump();
    for (const char* forbidden : {"PRIVATE KEY", "ed25519-secret:", "\"private_key\"", "\"privateKey\"", "\"client_secret\""})
        if (text.find(forbidden) != std::string::npos) policy_error("private credentials cannot be packaged as public trust material");
}
void validate_security_resources(const SigningConfig& p, const fs::path& engine) {
    validate_signing_policy(p);
    if (needs_cosign(p)) validate_cosign(engine / exe_name("cosign"));
    if (p.mode == "sigstore") {
        const auto root = engine / "sigstore-trusted-root.json";
        validate_sigstore_trusted_root(root);
    }
    if (p.mode == "root") {
        const auto file = engine / "cyinstaller-trust.json";
        if (!fs::is_regular_file(file) || fs::file_size(file) > 65536) policy_error("package a bounded public root authorization document with the engine");
        const auto doc = read_json_file(file);
        (void)verify_root_policy(doc, doc.at("signed").at("app_id").get<std::string>(), p.root_key);
    }
}
void stage_security_resources(const SigningConfig& p, const fs::path& source, const SigningSession& session, const fs::path& destination) {
    fs::create_directories(destination);
    for (const auto& name : security_engine_files(p)) {
        fs::path from = source / name;
        if (name == exe_name("cosign") && !session.cosign_exe.empty()) from = session.cosign_exe;
        if (name == "sigstore-trusted-root.json") {
            if (!session.trusted_root.empty()) from = session.trusted_root;
            else if (!session.cosign_exe.empty()) from = session.cosign_exe.parent_path() / name;
        }
        if (name == "cyinstaller-trust.json" && !session.root_policy.empty()) from = session.root_policy;
        if (name == "cosign-LICENSE.txt" && !fs::is_regular_file(from)) from = source / "licenses" / name;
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
    if (m.signing.mode == "ed25519" || m.signing.mode == "root") {
        if (public_key_of(session.secret_key) != m.signing.publisher_key) policy_error("the private release key does not match publisher_key");
        if (m.signing.mode == "root") {
            const auto document = read_json_file(session.root_policy.empty() ? engine / "cyinstaller-trust.json" : session.root_policy);
            const auto body = verify_root_policy(document, m.app.id, m.signing.root_key);
            if (std::find(body.at("keys").begin(), body.at("keys").end(), m.signing.publisher_key) == body.at("keys").end())
                untrusted("this release key is not authorized by the root");
            write_json_atomic(file.parent_path() / "cyinstaller-trust.json", document);
        }
        write_text_atomic(proof, sign_data(read_file_bytes(file), session.secret_key) + "\n");
    } else {
        validate_security_resources(m.signing, engine);
        std::vector<std::string> args = {"sign-blob", "--bundle", path_to_utf8(proof), "--yes"};
        if (m.signing.mode == "sigstore") {
            if (!session.allow_identity_login) policy_error("explicitly allow Sigstore identity login and public transparency logging");
        } else {
            if (session.cosign_key.empty()) policy_error("select an encrypted cosign private key or a KMS key reference for this session");
            args.insert(args.end(), {"--key", session.cosign_key, "--use-signing-config=false", "--tlog-upload=false", "--new-bundle-format=true"});
        }
        args.push_back(path_to_utf8(file));
        std::map<std::wstring, std::wstring> environment;
        if (session.cosign_password) environment[L"COSIGN_PASSWORD"] = widen(*session.cosign_password);
        run_cosign(engine / exe_name("cosign"), args, environment);
    }
    (void)verify_release_metadata(file, m.signing, m.app.id, engine);
}
void verify_cosign_bundle(const fs::path& blob, const fs::path& proof, const SigningConfig& trusted, const fs::path& engine) {
    validate_signing_policy(trusted);
    if (!needs_cosign(trusted)) policy_error("a cosign or Sigstore verification policy is required");
    validate_security_resources(trusted, engine);
    if (!fs::is_regular_file(proof) || fs::file_size(proof) > 8 * 1024 * 1024) untrusted("the Sigstore/cosign bundle is missing or too large");
    const auto bundle = read_json_file(proof);
    if (!bundle.is_object() || !bundle.value("mediaType", "").starts_with("application/vnd.dev.sigstore.bundle.") ||
        !bundle.contains("messageSignature") || !bundle.contains("verificationMaterial"))
        untrusted("a new-format Sigstore blob bundle is required");
    Temporary temporary;
    std::vector<std::string> args = {"verify-blob", "--bundle", path_to_utf8(proof)};
    if (trusted.mode == "sigstore") args.insert(args.end(), {"--trusted-root", path_to_utf8(engine / "sigstore-trusted-root.json"),
        "--certificate-identity", trusted.certificate_identity, "--certificate-oidc-issuer", trusted.certificate_oidc_issuer});
    else {
        const auto key = temporary.path / "verification.pub"; write_text_atomic(key, trusted.cosign_public_key);
        // Public-key mode authenticates the pinned key directly; it does not claim transparency verification.
        args.insert(args.end(), {"--key", path_to_utf8(key), "--insecure-ignore-tlog=true"});
    }
    args.push_back(path_to_utf8(blob));
    run_cosign(engine / exe_name("cosign"), args, {{L"TUF_ROOT_JSON", L""}, {L"TUF_MIRROR", L""},
        {L"SIGSTORE_ROOT_FILE", L""}, {L"SIGSTORE_REKOR_PUBLIC_KEY", L""}, {L"SIGSTORE_CT_LOG_PUBLIC_KEY_FILE", L""}, {L"SIGSTORE_TSA_CERTIFICATE_FILE", L""}});
}
UpdateManifest verify_release_metadata(const fs::path& file, const SigningConfig& trusted, const std::string& app_id,
                                      const fs::path& engine, const std::vector<fs::path>& known_roots) {
    validate_signing_policy(trusted);
    if (fs::file_size(file) > 8 * 1024 * 1024) untrusted("update.json is too large");
    const auto bytes = read_file_bytes(file);
    const auto proof = file.parent_path() / "update.json.sig";
    if (trusted.mode != "github" && (!fs::is_regular_file(proof) || fs::file_size(proof) > 8 * 1024 * 1024)) untrusted("the release proof is missing or too large");
    json doc;
    try { doc = json::parse(bytes.begin(), bytes.end()); } catch (...) { untrusted("malformed update.json"); }
    // Only the installed policy chooses the verifier. Incoming metadata never selects a weaker one.
    auto next = doc.contains("signing") ? signing_policy_from_json(doc.at("signing")) : trusted;
    validate_signing_transition(trusted, next, trusted.mode == "ed25519" || trusted.mode == "root");
    std::vector<KeyRotation> rotations;
    if (trusted.mode == "ed25519") {
        try { for (const auto& k : doc.value("key_rotations", json::array())) rotations.push_back({k.at("from"), k.at("to"), k.at("signature")}); }
        catch (...) { untrusted("malformed signing-key rotation chain"); }
        const auto signer = follow_key_rotations(rotations, app_id, trusted.publisher_key);
        const auto signature = read_file_bytes(proof);
        if (!verify_signature(bytes, std::string(signature.begin(), signature.end()), signer) ||
            (doc.contains("signing") && next.publisher_key != signer)) untrusted("the Ed25519 signature is invalid");
    } else if (trusted.mode == "root") {
        auto roots = known_roots; roots.push_back(engine / "cyinstaller-trust.json"); roots.push_back(file.parent_path() / "cyinstaller-trust.json");
        const auto root = newest_root(roots, trusted, app_id);
        const auto& keys = root.at("signed").at("keys");
        if (!doc.contains("signing") || std::find(keys.begin(), keys.end(), next.publisher_key) == keys.end()) untrusted("the release signer was revoked or was not authorized by the root");
        const auto signature = read_file_bytes(proof);
        if (!verify_signature(bytes, std::string(signature.begin(), signature.end()), next.publisher_key)) untrusted("the delegated release signature is invalid");
    } else if (needs_cosign(trusted)) {
        verify_cosign_bundle(file, proof, trusted, engine);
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
                          const SigningConfig& policy, const DownloadOptions& options) {
    if (policy.mode != "github") source.fetch(tag, "update.json.sig", dir / "update.json.sig", options);
    // Root authorizations can revoke a signer without releasing a new application version.
    if (policy.mode == "root") source.fetch("cyinstaller-trust", "cyinstaller-trust.json", dir / "cyinstaller-trust.json", options);
}
UpdateManifest verify_installed_release(const fs::path& file, const Receipt& r) {
    const auto policy = installed_signing_policy(r);
    const auto engine = r.install_dir.empty() ? current_executable().parent_path() : r.install_dir / kEngineFolder;
    std::vector<fs::path> roots;
    if (policy.mode == "root") {
        roots = {engine / "cyinstaller-trust.json"};
        for (const auto& state : {app_state_dir(r.scope, r.app_id), app_user_state_dir(r.scope, r.app_id)}) {
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(state / "trusted-root-policies", ec))
                if (entry.is_regular_file(ec) && entry.path().extension() == ".json") roots.push_back(entry.path());
        }
    }
    if (policy.mode == "root") {
        roots.push_back(file.parent_path() / "cyinstaller-trust.json");
        const auto root = effective_root_policy(policy, r.app_id, roots);
        const auto name = std::to_string(root.at("signed").at("version").get<uint64_t>()) + ".json";
        // Versioned records retain the highest observation even when simultaneous checks finish out of order.
        write_json_atomic(app_user_state_dir(r.scope, r.app_id) / "trusted-root-policies" / name, root);
        if (r.scope == Scope::User || has_admin_rights_for_machine())
            write_json_atomic(app_state_dir(r.scope, r.app_id) / "trusted-root-policies" / name, root);
    }
    // Remember a valid revocation even when it correctly rejects the offered application release.
    return verify_release_metadata(file, policy, r.app_id, engine, roots);
}
} // namespace cyi
