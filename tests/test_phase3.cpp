// Phase 3: signatures, CHANGELOG parsing, update.json and update evaluation.

#include <cyi/error.hpp>
#include <cyi/signing.hpp>
#include <cyi/update.hpp>

#include <doctest/doctest.h>

#include <string>

using namespace cyi;
using json = nlohmann::json;

namespace {

std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

json sample_update(const char* version, const char* changelog)
{
    json j = json::parse(R"({
        "schema_version": 1,
        "app_id": "mrmybal.upd",
        "version": "1.3.0",
        "severity": "optional",
        "manifest": { "file": "cyinstaller.json", "sha256": "0000000000000000000000000000000000000000000000000000000000000000", "size": 1 },
        "assets": { "win-x64": { "payload": { "file": "Upd-1.3.0-win-x64.zip",
            "sha256": "1111111111111111111111111111111111111111111111111111111111111111", "size": 10 } } }
    })");
    j["version"]   = version;
    j["changelog"] = json::parse(changelog);
    return j;
}

} // namespace

TEST_CASE("base64 round trip")
{
    for (const std::string s : {"", "f", "fo", "foo", "foob", "fooba", "foobar"}) {
        const auto data = bytes(s);
        CHECK(base64_decode(base64_encode(data)) == data);
    }
    CHECK(base64_encode(bytes("foobar")) == "Zm9vYmFy");
    CHECK(base64_encode(bytes("fo")) == "Zm8=");
    CHECK_THROWS_AS(base64_decode("abc"), Error);
    CHECK_THROWS_AS(base64_decode("ab=c"), Error);
    CHECK_THROWS_AS(base64_decode("a!cd"), Error);
}

TEST_CASE("Ed25519 signatures")
{
    const KeyPair kp = generate_key_pair();
    CHECK(kp.public_key.rfind("ed25519:", 0) == 0);
    CHECK(kp.secret_key.rfind("ed25519-secret:", 0) == 0);
    CHECK(public_key_of(kp.secret_key) == kp.public_key);

    const auto        data = bytes(R"({"version":"1.1.0"})");
    const std::string sig  = sign_data(data, kp.secret_key);
    CHECK(verify_signature(data, sig, kp.public_key));

    // Tampered content, other key, garbage.
    CHECK_FALSE(verify_signature(bytes(R"({"version":"9.9.9"})"), sig, kp.public_key));
    CHECK_FALSE(verify_signature(data, sig, generate_key_pair().public_key));
    CHECK_FALSE(verify_signature(data, "not base64", kp.public_key));
    CHECK_FALSE(verify_signature(data, sig, "ed25519:AAAA"));
    CHECK_FALSE(verify_signature(data, sig, ""));
}

TEST_CASE("Ed25519 matches the RFC 8032 test vector")
{
    // RFC 8032 section 7.1, TEST 1 (empty message).
    const std::vector<uint8_t> seed = {0x9d, 0x61, 0xb1, 0x9d, 0xef, 0xfd, 0x5a, 0x60, 0xba, 0x84, 0x4a,
                                       0xf4, 0x92, 0xec, 0x2c, 0xc4, 0x44, 0x49, 0xc5, 0x69, 0x7b, 0x32,
                                       0x69, 0x19, 0x70, 0x3b, 0xac, 0x03, 0x1c, 0xae, 0x7f, 0x60};
    const std::string secret = "ed25519-secret:" + base64_encode(seed);
    const auto        pub    = base64_decode(public_key_of(secret).substr(8));
    CHECK(pub[0] == 0xd7);
    CHECK(pub[1] == 0x5a);
    CHECK(pub[31] == 0x1a);
    const auto sig = base64_decode(sign_data({}, secret));
    CHECK(sig[0] == 0xe5);
    CHECK(sig[1] == 0x56);
    CHECK(sig[63] == 0x0b);
}

TEST_CASE("CHANGELOG parsing")
{
    const auto entries = parse_changelog(R"(# Changelog

## [Unreleased]
- wip

## [1.2.0-beta.1] - 2026-12-01
<!-- cyinstaller: severity=optional -->
### Added
- Beta feature

## [1.1.0] - 2026-11-24
<!-- cyinstaller: severity=critical security=true minimum_version=1.0.5 -->

### Security
- Fixed a hole.

## [1.0.0] - 2026-10-01
- First release.
)");
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].version == "1.2.0-beta.1");
    CHECK(entries[0].severity == "optional");
    CHECK(entries[1].version == "1.1.0");
    CHECK(entries[1].date == "2026-11-24");
    CHECK(entries[1].severity == "critical");
    CHECK(entries[1].security);
    CHECK(entries[1].minimum_version == "1.0.5");
    CHECK(entries[1].notes == "### Security\n- Fixed a hole.");
    CHECK(entries[2].severity == "recommended");   // default
    CHECK_THROWS_AS(parse_changelog("## [1.0.0]\n<!-- cyinstaller: severity=urgent -->\n"), Error);
}

TEST_CASE("update.json validation")
{
    const auto ok = sample_update("1.3.0", "[]");
    CHECK(UpdateManifest::parse(ok).version.to_string() == "1.3.0");

    json bad = ok;
    bad["app_id"] = "Bad Id";
    CHECK_THROWS_AS(UpdateManifest::parse(bad), Error);
    bad = ok;
    bad["assets"]["win-x64"]["payload"]["sha256"] = "XYZ";
    CHECK_THROWS_AS(UpdateManifest::parse(bad), Error);
    bad = ok;
    bad["assets"]["win-x64"]["payload"]["file"] = "../evil.zip";
    CHECK_THROWS_AS(UpdateManifest::parse(bad), Error);
    bad = ok;
    bad["schema_version"] = 2;
    try {
        UpdateManifest::parse(bad);
        FAIL("newer schema accepted");
    } catch (const Error& e) {
        CHECK(e.code() == ExitCode::ProtocolTooOld);
    }
}

TEST_CASE("effective severity over skipped versions")
{
    const auto u = UpdateManifest::parse(sample_update("1.3.0", R"([
        { "version": "1.3.0", "severity": "optional" },
        { "version": "1.2.0", "severity": "critical", "security": true },
        { "version": "1.1.0", "severity": "recommended" }
    ])"));

    auto e = evaluate_update(u, *SemVer::parse("1.0.0"));
    CHECK(e.severity == "critical");
    CHECK(e.security);
    CHECK(e.mandatory);
    CHECK(e.missed.size() == 3);
    CHECK(e.truncated);   // 1.0.0 is older than the oldest entry

    e = evaluate_update(u, *SemVer::parse("1.2.0"));
    CHECK(e.severity == "optional");
    CHECK_FALSE(e.security);
    CHECK_FALSE(e.mandatory);
    CHECK(e.missed.size() == 1);
    CHECK_FALSE(e.truncated);

    json with_min               = sample_update("1.3.0", R"([{ "version": "1.3.0", "severity": "optional" }])");
    with_min["minimum_version"] = "1.2.5";
    const auto m                = UpdateManifest::parse(with_min);
    CHECK(evaluate_update(m, *SemVer::parse("1.2.0")).mandatory);
    CHECK_FALSE(evaluate_update(m, *SemVer::parse("1.2.5")).mandatory);
}
