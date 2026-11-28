#include <cyi/debian.hpp>
#include <cyi/manifest.hpp>
#include <doctest/doctest.h>

using namespace cyi;
namespace {
json linux_manifest() {
    return {{"schema_version", 1}, {"app", {{"id", "example.application"}, {"name", "Application"}, {"publisher", "Example"}}},
            {"source", {{"github", "example/Application"}}},
            {"platforms", {{"linux", {{"main_executable", "application"}, {"archs", {"x64", "arm64"}}}}}},
            {"signing", {{"publisher_key", "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="}}}};
}
}

TEST_CASE("Linux installer formats retain .run defaults and allow Debian output independently") {
    auto document = linux_manifest();
    auto parsed = parse_manifest(document);
    REQUIRE(parsed.ok());
    CHECK(parsed.manifest->linux_packages.run);
    CHECK_FALSE(parsed.manifest->linux_packages.deb.enabled);
    document["linux_packages"] = {{"run", false}, {"deb", {{"enabled", true}, {"maintainer", "Example <packages@example.invalid>"}}}};
    parsed = parse_manifest(document);
    REQUIRE(parsed.ok());
    CHECK_FALSE(parsed.manifest->linux_packages.run);
    CHECK(parsed.manifest->linux_packages.deb.enabled);
    CHECK(parsed.manifest->linux_packages.deb.package == "example.application");
    CHECK_FALSE(parsed.manifest->linux_packages.deb.apt.enabled);
    document["linux_packages"]["run"] = true;
    REQUIRE(parse_manifest(document).ok());
}

TEST_CASE("Debian configuration rejects injected fields and unsafe optional APT sources") {
    auto base = linux_manifest();
    base["linux_packages"]["deb"] = {{"enabled", true}, {"package", "example-application"}, {"maintainer", "Example <packages@example.invalid>"}};
    REQUIRE(parse_manifest(base).ok());
    for (const auto& invalid : {"Bad_Name", "a", "app;touch x", "app\nother"}) {
        auto doc = base; doc["linux_packages"]["deb"]["package"] = invalid;
        CHECK_FALSE(parse_manifest(doc).ok());
    }
    auto doc = base; doc["linux_packages"]["deb"].erase("maintainer");
    CHECK_FALSE(parse_manifest(doc).ok());
    for (const auto& field : {"maintainer", "depends", "section"}) {
        doc = base; doc["linux_packages"]["deb"][field] = "value\nInjected: data";
        CHECK_FALSE(parse_manifest(doc).ok());
    }
    const json apt = {{"enabled", true}, {"uri", "https://packages.example.invalid/app"}, {"suite", "stable"}, {"components", {"main"}}, {"key_file", "assets/archive.asc"}};
    base["linux_packages"]["deb"]["apt"] = apt;
    REQUIRE(parse_manifest(base).ok());
    for (const auto& uri : {"http://packages.example.invalid", "https://user:password@example.invalid", "https://example.invalid\nTrusted: yes"}) {
        doc = base; doc["linux_packages"]["deb"]["apt"]["uri"] = uri;
        CHECK_FALSE(parse_manifest(doc).ok());
    }
    for (const auto& file : {"../archive.asc", "/etc/trusted.gpg", "C:/archive.asc"}) {
        doc = base; doc["linux_packages"]["deb"]["apt"]["key_file"] = file;
        CHECK_FALSE(parse_manifest(doc).ok());
    }
    doc = base; doc["linux_packages"]["deb"]["apt"]["components"] = {"main\nTrusted: yes"};
    CHECK_FALSE(parse_manifest(doc).ok());
    doc = base; doc["linux_packages"]["deb"]["enabled"] = false;
    CHECK_FALSE(parse_manifest(doc).ok());
}

TEST_CASE("Debian version conversion retains correct prerelease ordering and target architecture") {
    CHECK(debian_version("1.2.3") == "1.2.3");
    CHECK(debian_version("1.2.3-beta.1") == "1.2.3~beta.1");
    CHECK(debian_version("1.2.3+build-with-hyphens") == "1.2.3+build-with-hyphens");
    CHECK(debian_version("1.2.3-beta.1+build-id") == "1.2.3~beta.1+build-id");
    CHECK_THROWS(debian_version("../1.2.3"));
    CHECK(debian_arch("x64") == "amd64");
    CHECK(debian_arch("arm64") == "arm64");
    CHECK_THROWS(debian_arch("x86"));
}

TEST_CASE("Native package ownership survives receipt serialization and cannot mix with portable state") {
    Receipt r;
    r.app_id = "example.application"; r.version = "1.2.3"; r.scope = Scope::Machine;
    r.install_dir = "/opt/example.application"; r.package_name = "example-application"; r.package_version = "1.2.3";
    const auto round_trip = Receipt::from_json(r.to_json());
    CHECK(round_trip.package_name == r.package_name);
    CHECK(round_trip.package_version == r.package_version);
    auto invalid = r.to_json(); invalid["portable"] = true;
    CHECK_THROWS(Receipt::from_json(invalid));
    invalid = r.to_json(); invalid["scope"] = "user";
    CHECK_THROWS(Receipt::from_json(invalid));
}
