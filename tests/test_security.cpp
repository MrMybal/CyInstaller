#include <cyi/security.hpp>
#include <cyi/signing.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/state.hpp>
#include <cyi/error.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <doctest/doctest.h>
#include <chrono>
#include <ctime>
#include <thread>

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

TEST_CASE("Verification modes are explicit and an update cannot weaken its installed policy") {
    const auto release = generate_key_pair(), root = generate_key_pair();
    const auto legacy = signing_policy_from_json({{"publisher_key", release.public_key}});
    CHECK(legacy.mode == "ed25519");
    auto github = signing_policy_from_json({{"mode", "github"}});
    CHECK(github.publisher_key.empty());
    CHECK_THROWS(signing_policy_from_json({{"mode", "ed25519"}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "root"}, {"publisher_key", release.public_key}, {"root_key", release.public_key}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "invented"}}));
    CHECK_THROWS(validate_signing_transition(legacy, github));
    SigningConfig next = legacy; next.publisher_key = root.public_key;
    CHECK_THROWS(validate_signing_transition(legacy, next));
    CHECK_NOTHROW(validate_signing_transition(legacy, next, true));
    SigningConfig rooted; rooted.mode = "root"; rooted.root_key = root.public_key; rooted.publisher_key = release.public_key;
    CHECK_THROWS(validate_signing_transition(legacy, rooted, true));
    CHECK_THROWS(validate_signing_transition(rooted, legacy, true));
    CHECK_THROWS(validate_signing_transition(rooted, github, true));
}

TEST_CASE("A policy carries only the fields of its mode and nothing is bundled for unsigned or Ed25519 updates") {
    const auto key = generate_key_pair().public_key, root = generate_key_pair().public_key;
    CHECK_THROWS(signing_policy_from_json({{"mode", "github"}, {"publisher_key", key}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "ed25519"}, {"publisher_key", key}, {"root_key", root}}));
    CHECK_THROWS(signing_policy_from_json({{"mode", "github"}, {"unknown_field", "value"}}));
    SigningConfig github; github.mode = "github";
    CHECK(security_engine_files(github).empty());
    SigningConfig legacy; legacy.publisher_key = key;
    CHECK(security_engine_files(legacy).empty());
    SigningConfig rooted; rooted.mode = "root"; rooted.root_key = root; rooted.publisher_key = key;
    CHECK(security_engine_files(rooted) == std::vector<std::string>{"cyinstaller-trust.json"});
}

TEST_CASE("A GitHub-only installation adopts a signed policy, one way, and only from a release signed with it") {
    Workspace w;
    const auto release = generate_key_pair(), other = generate_key_pair(), root = generate_key_pair();
    SigningConfig github; github.mode = "github";
    SigningConfig signed_policy; signed_policy.publisher_key = release.public_key;
    CHECK_NOTHROW(validate_signing_transition(github, signed_policy));
    CHECK_THROWS(validate_signing_transition(signed_policy, github));

    // Ed25519: the release that introduces the key is the first one verified with it.
    const auto file = w.dir / "update.json";
    write_signed(file, metadata(signed_policy), release.secret_key);
    CHECK(release_policy(file, github).mode == "ed25519");
    CHECK(release_policy(file, github).publisher_key == release.public_key);
    CHECK_NOTHROW(verify_release_metadata(file, github, "example.security", w.dir));
    write_signed(file, metadata(signed_policy), other.secret_key);   // announces a key it is not signed with
    CHECK_THROWS(verify_release_metadata(file, github, "example.security", w.dir));
    fs::remove(w.dir / "update.json.sig");
    CHECK_THROWS(verify_release_metadata(file, github, "example.security", w.dir));

    // An installation that already has a key keeps it: what a release announces changes nothing.
    SigningConfig installed; installed.publisher_key = other.public_key;
    write_signed(file, metadata(signed_policy), release.secret_key);
    CHECK(release_policy(file, installed).publisher_key == other.public_key);
    CHECK_THROWS(verify_release_metadata(file, installed, "example.security", w.dir));

    // Root: the authorization published with the release must be signed by the announced root.
    SigningConfig rooted; rooted.mode = "root"; rooted.root_key = root.public_key; rooted.publisher_key = release.public_key;
    write_signed(file, metadata(rooted), release.secret_key);
    CHECK_THROWS(verify_release_metadata(file, github, "example.security", w.dir));   // no authorization
    const auto future = static_cast<int64_t>(std::time(nullptr)) + 3600;
    write_json_atomic(w.dir / "cyinstaller-trust.json", create_root_policy("example.security", root.secret_key, {release.public_key}, 1, future));
    CHECK_NOTHROW(verify_release_metadata(file, github, "example.security", w.dir));
    CHECK(release_proof_files(release_policy(file, github)).size() == 2);
    write_json_atomic(w.dir / "cyinstaller-trust.json", create_root_policy("example.security", root.secret_key, {other.public_key}, 2, future));
    CHECK_THROWS(verify_release_metadata(file, github, "example.security", w.dir));   // signer not authorized

    // Unsigned releases keep working for it, and nothing is fetched or kept for them.
    write_json_atomic(file, metadata(github));
    CHECK(release_policy(file, github).mode == "github");
    CHECK(release_proof_files(release_policy(file, github)).empty());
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

TEST_CASE("The root document packaged with an engine must be current at build time, only authentic afterwards") {
    Workspace w;
    const auto root = generate_key_pair(), release = generate_key_pair();
    SigningConfig p; p.mode = "root"; p.root_key = root.public_key; p.publisher_key = release.public_key;
    const auto file = w.dir / "cyinstaller-trust.json";
    const auto expires = static_cast<int64_t>(std::time(nullptr)) + 4;   // wide enough for a loaded machine
    write_json_atomic(file, create_root_policy("example.security", root.secret_key, {release.public_key}, 1, expires));
    CHECK_NOTHROW(validate_security_resources(p, w.dir));
    // The clock the engine reads, not a fixed pause: a virtual machine may set its clock back meanwhile.
    for (int i = 0; i < 600 && static_cast<int64_t>(std::time(nullptr)) <= expires; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    REQUIRE(static_cast<int64_t>(std::time(nullptr)) > expires);
    // What a setup or a release carries dates from its build: expired, it still installs...
    CHECK_THROWS(validate_security_resources(p, w.dir));
    CHECK_NOTHROW(validate_security_resources(p, w.dir, false));
    // ...but it authorizes no release by itself,
    write_signed(w.dir / "update.json", metadata(p), release.secret_key);
    CHECK_THROWS(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir));
    // while the authorization in force, published since, does.
    const auto current = w.dir / "published.json";
    write_json_atomic(current, create_root_policy("example.security", root.secret_key, {release.public_key}, 2,
                                                  static_cast<int64_t>(std::time(nullptr)) + 3600));
    CHECK_NOTHROW(verify_release_metadata(w.dir / "update.json", p, "example.security", w.dir, {current}));
    // A document that is not the authority's is refused whatever its dates.
    auto forged = read_json_file(file); forged["signed"]["version"] = 9;
    write_json_atomic(file, forged);
    CHECK_THROWS(validate_security_resources(p, w.dir, false));
    fs::remove(file);
    CHECK_THROWS(validate_security_resources(p, w.dir, false));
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
    r.signing.mode = "root"; r.signing.root_key = generate_key_pair().public_key;
    r.publisher_key = r.signing.publisher_key = generate_key_pair().public_key;
    auto copied = Receipt::from_json(r.to_json());
    CHECK(signing_policy_json(installed_signing_policy(copied)) == signing_policy_json(r.signing));
    r.signing = {}; r.signing.mode = "github"; r.publisher_key.clear();
    copied = Receipt::from_json(r.to_json());
    CHECK(installed_signing_policy(copied).mode == "github");
    r.signing = {}; r.publisher_key = generate_key_pair().public_key;
    copied = Receipt::from_json(r.to_json());
    CHECK(installed_signing_policy(copied).mode == "ed25519");
    CHECK(installed_signing_policy(copied).publisher_key == r.publisher_key);
}
