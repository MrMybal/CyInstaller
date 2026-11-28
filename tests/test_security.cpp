#include <cyi/security.hpp>
#include <cyi/signing.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/state.hpp>
#include <cyi/error.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include "cosign_runner.hpp"
#include <doctest/doctest.h>
#include <ctime>
#include <cstdlib>
#include <fstream>

using namespace cyi;
namespace {
struct Workspace {
    fs::path dir = create_unique_directory(fs::temp_directory_path(), L"cyi-security-test-");
    ~Workspace() { std::vector<std::string> errors; remove_tree(dir, errors); }
};
json metadata(const SigningConfig& p) {
    json asset = {{"file", "application.zip"}, {"size", 1}, {"sha256", std::string(64, 'a')}};
    return {{"schema_version", 1}, {"app_id", "example.security"}, {"version", "1.0.0"}, {"channel", "stable"},
            {"manifest", {{"file", "cyinstaller.json"}, {"size", 1}, {"sha256", std::string(64, 'b')}}},
            {"assets", {{"win-x64", {{"payload", asset}}}}}, {"signing", signing_policy_json(p)}};
}
void write_signed(const fs::path& file, const json& doc, const std::string& secret) {
    write_json_atomic(file, doc);
    write_text_atomic(file.parent_path() / "update.json.sig", sign_data(read_file_bytes(file), secret));
}
}

TEST_CASE("Verification modes are explicit and an update cannot downgrade its installed policy") {
    const auto release = generate_key_pair(), root = generate_key_pair();
    const auto legacy = signing_policy_from_json({{"publisher_key", release.public_key}});
    CHECK(legacy.mode == "ed25519");
    auto github = signing_policy_from_json({{"mode", "github"}});
    CHECK(github.publisher_key.empty());
    CHECK_THROWS(signing_policy_from_json({{"mode", "ed25519"}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "root"}, {"publisher_key", release.public_key}, {"root_key", release.public_key}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "invented"}}));
    CHECK_THROWS(validate_signing_transition(legacy, github));
    CHECK_THROWS(validate_signing_transition(github, legacy));
    SigningConfig next = legacy; next.publisher_key = root.public_key;
    CHECK_THROWS(validate_signing_transition(legacy, next));
    CHECK_NOTHROW(validate_signing_transition(legacy, next, true));
}

TEST_CASE("Sigstore pins exact identity and issuer and never falls back to another verifier") {
    auto p = signing_policy_from_json({{"mode", "sigstore"}, {"certificate_identity", "publisher@example.invalid"},
                                      {"certificate_oidc_issuer", "https://oauth2.sigstore.dev/auth"}});
    CHECK(needs_cosign(p));
    CHECK_THROWS(signing_policy_from_json({{"mode", "sigstore"}, {"certificate_identity", ".*"}, {"certificate_oidc_issuer", p.certificate_oidc_issuer}}));
    auto next = p; next.certificate_identity = "someone@example.invalid";
    CHECK_THROWS(validate_signing_transition(p, next));
    next = p; next.certificate_oidc_issuer = "https://issuer.example.invalid";
    CHECK_THROWS(validate_signing_transition(p, next));
    auto json_policy = signing_policy_json(p); json_policy["certificate_oidc_issuer"] = "http://issuer.example.invalid";
    CHECK_THROWS(signing_policy_from_json(json_policy));
    Workspace w;
    write_json_atomic(w.dir / "update.json", metadata(p));
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir));
}

TEST_CASE("Root authority binds the app, expiration, version and distinct authorized release keys") {
    const auto root = generate_key_pair(), release = generate_key_pair();
    const auto expiration = static_cast<int64_t>(std::time(nullptr)) + 3600;
    auto doc = create_root_policy("example.security", root.secret_key, {release.public_key}, 7, expiration);
    CHECK(verify_root_policy(doc, "example.security", root.public_key, 7)["version"] == 7);
    CHECK_THROWS(verify_root_policy(doc, "example.other", root.public_key));
    CHECK_THROWS(verify_root_policy(doc, "example.security", release.public_key));
    CHECK_THROWS(verify_root_policy(doc, "example.security", root.public_key, 8));
    doc["signed"]["keys"] = json::array({root.public_key});
    CHECK_THROWS(verify_root_policy(doc, "example.security", root.public_key));
    CHECK_THROWS(create_root_policy("example.security", root.secret_key, {root.public_key}, 1, expiration));
    CHECK_THROWS(create_root_policy("example.security", root.secret_key, {release.public_key, release.public_key}, 1, expiration));
    CHECK_THROWS(create_root_policy("example.security", root.secret_key, {release.public_key}, 1, 1));
    CHECK(verify_root_policy(create_root_policy("example.security", root.secret_key, {}, 8, expiration), "example.security", root.public_key)["keys"].empty());
}

TEST_CASE("A newer root revocation rejects a formerly valid cached release and cannot be rolled back") {
    Workspace w;
    const auto root = generate_key_pair(), release = generate_key_pair(), replacement = generate_key_pair();
    SigningConfig p; p.mode = "root"; p.root_key = root.public_key; p.publisher_key = release.public_key;
    const auto future = static_cast<int64_t>(std::time(nullptr)) + 3600;
    write_json_atomic(w.dir / "cyinstaller-trust.json", create_root_policy("example.security", root.secret_key, {release.public_key}, 1, future));
    write_signed(w.dir / "update.json", metadata(p), release.secret_key);
    CHECK_NOTHROW(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir));
    const auto revocation = w.dir / "revocation.json";
    write_json_atomic(revocation, create_root_policy("example.security", root.secret_key, {replacement.public_key}, 2, future));
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir, {revocation}));
    auto next = p; next.publisher_key = replacement.public_key;
    write_signed(w.dir / "update.json", metadata(next), replacement.secret_key);
    CHECK_NOTHROW(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir, {revocation}));
    auto other_root = p; other_root.root_key = replacement.public_key;
    CHECK_THROWS(validate_signing_transition(p, other_root, true));
}

TEST_CASE("GitHub-only metadata still validates app identity and schema without requiring a signature") {
    Workspace w;
    SigningConfig p; p.mode = "github";
    auto doc = metadata(p); write_json_atomic(w.dir / "update.json", doc);
    CHECK_NOTHROW(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir));
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", p, "example.other", w.dir));
    doc["schema_version"] = 999; write_json_atomic(w.dir / "update.json", doc);
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir));
    auto secret = generate_key_pair(); SigningConfig legacy; legacy.publisher_key = secret.public_key;
    write_json_atomic(w.dir / "update.json", metadata(p));
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", legacy, "example.security", w.dir));
}

TEST_CASE("Receipts retain the chosen public policy while legacy receipts retain their publisher key") {
    Receipt r; r.app_id = "example.security"; r.version = "1.0.0"; r.install_dir = fs::temp_directory_path() / "cyi-security-receipt";
    r.signing.mode = "sigstore"; r.signing.certificate_identity = "publisher@example.invalid";
    r.signing.certificate_oidc_issuer = "https://oauth2.sigstore.dev/auth";
    auto copied = Receipt::from_json(r.to_json());
    CHECK(signing_policy_json(installed_signing_policy(copied)) == signing_policy_json(r.signing));
    r.signing = {}; r.publisher_key = generate_key_pair().public_key;
    copied = Receipt::from_json(r.to_json());
    CHECK(installed_signing_policy(copied).mode == "ed25519");
    CHECK(installed_signing_policy(copied).publisher_key == r.publisher_key);
}

// Optional upstream public fixture: no OIDC login, KMS credentials or transparency submission.
TEST_CASE("Unapproved cosign files are refused before every command even with a writable checksum override") {
    Workspace w;
    const auto executable = w.dir / exe_name("cosign");
    write_text_atomic(executable, "{\"gitVersion\":\"v3.1.4\"}");
    write_text_atomic(w.dir / (exe_name("cosign") + ".sha256"), "a locally supplied hash is not a trust anchor");
    for (const auto* command : {"version", "initialize", "public-key", "sign-blob", "verify-blob"}) {
        try {
            detail::run_pinned_cosign(executable, {command}, {{L"CYINSTALLER_COSIGN_SHA256", L"local-override"}});
            FAIL("an unapproved cosign executable was accepted");
        } catch (const Error& error) {
            CHECK(error.code() == ExitCode::IntegrityFailed);
        }
    }
    const auto& catalog = detail::approved_cosign_binaries();
    CHECK(catalog.at("version") == "3.1.4");
    for (const auto* platform : {"win-x64", "linux-x64", "linux-arm64"}) {
        CHECK(catalog.at("binaries").at(platform).at("sha256").get<std::string>().size() == 64);
        CHECK(catalog.at("binaries").at(platform).at("size").get<uint64_t>() > 0);
    }
}

TEST_CASE("A previously accepted real cosign is rehashed when its content changes without changing size") {
    const auto* fixture = std::getenv("CYI_COSIGN_FIXTURES");
    if (!fixture) return;
    Workspace w;
    const auto executable = w.dir / exe_name("cosign");
    fs::copy_file(path_from_utf8(fixture) / exe_name("cosign"), executable);
    REQUIRE_NOTHROW(validate_cosign(executable));
    const auto size = fs::file_size(executable);
    { std::fstream edit(executable, std::ios::in | std::ios::out | std::ios::binary);
      edit.seekg(64); char byte = 0; edit.read(&byte, 1); REQUIRE(edit.good());
      byte ^= 1; edit.seekp(64); edit.write(&byte, 1); }
    REQUIRE(fs::file_size(executable) == size);
    try {
        detail::run_pinned_cosign(executable, {"version", "--json"});
        FAIL("modified cosign was accepted after a successful earlier validation");
    } catch (const Error& error) {
        CHECK(error.code() == ExitCode::IntegrityFailed);
    }
}

TEST_CASE("Real cosign verifies a public Sigstore bundle and rejects wrong identity, issuer and content") {
    const auto* fixture = std::getenv("CYI_COSIGN_FIXTURES");
    if (!fixture) return;
    const auto dir = path_from_utf8(fixture);
    SigningConfig policy; policy.mode = "sigstore";
    policy.certificate_identity = "keyless@projectsigstore.iam.gserviceaccount.com";
    policy.certificate_oidc_issuer = "https://accounts.google.com";
    const auto blob = dir / "cosign-windows-amd64.exe", bundle = dir / "cosign-windows-amd64.exe.sigstore.json";
    REQUIRE_NOTHROW(verify_cosign_bundle(blob, bundle, policy, dir));
    auto wrong = policy; wrong.certificate_identity = "another@example.invalid";
    CHECK_THROWS(verify_cosign_bundle(blob, bundle, wrong, dir));
    wrong = policy; wrong.certificate_oidc_issuer = "https://token.actions.githubusercontent.com";
    CHECK_THROWS(verify_cosign_bundle(blob, bundle, wrong, dir));
    Workspace work; write_text_atomic(work.dir / "tampered", "changed release contents");
    CHECK_THROWS(verify_cosign_bundle(work.dir / "tampered", bundle, policy, dir));
    auto doc = read_json_file(bundle); doc["verificationMaterial"]["tlogEntries"] = json::array();
    write_json_atomic(work.dir / "without-transparency.json", doc);
    CHECK_THROWS(verify_cosign_bundle(blob, work.dir / "without-transparency.json", policy, dir));
}
