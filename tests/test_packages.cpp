// Prerequisites installed by the package manager of a Linux distribution (system_package), and the
// catalog read on every system.
#include "test_helpers.hpp"

#include <cyi/platform.hpp>
#include <cyi/prereq.hpp>

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

using namespace cyi;
using json = nlohmann::json;

extern const unsigned char      cyi_catalog_prerequisites[];
extern const unsigned long long cyi_catalog_prerequisites_size;

TEST_CASE("catalog: every definition is valid, one per system for shared ids")
{
    const char* text = reinterpret_cast<const char*>(cyi_catalog_prerequisites);
    const json  doc  = json::parse(text, text + cyi_catalog_prerequisites_size);
    std::vector<std::string> errors;
    for (const auto& entry : doc.at("prerequisites")) parse_prereq_definition(entry, errors);
    CHECK_MESSAGE(errors.empty(), (errors.empty() ? std::string() : errors.front()));
    CHECK(prereq_catalog().size() == doc.at("prerequisites").size());
    // "git" exists for Windows (installer) and for Linux (package): the one of this system is chosen.
    const PrereqDefinition* git = find_catalog_prereq("git");
    REQUIRE(git);
    CHECK(git->source.type == (os_name() == "linux" ? "system_package" : "github_release"));
    for (const char* id : {"gtk3", "webkit2gtk-4.1", "fuse2", "vulkan-loader"}) {
        const PrereqDefinition* d = find_catalog_prereq(id);
        REQUIRE_MESSAGE(d, id);
        CHECK(d->source.type == "system_package");
        CHECK(d->install.requires_admin);
        REQUIRE(d->detect.size() == 1);
        CHECK(d->detect[0].packages == d->source.packages);   // "package" without names: those of the source
    }
}

TEST_CASE("system_package: definition rules")
{
    std::vector<std::string> errors;
    auto d = parse_prereq_definition(json::parse(R"({ "id": "tool", "detect": [ { "type": "package" } ],
        "source": { "type": "system_package", "packages": { "apt": ["tool", "tool-data"], "pacman": "tool" } } })"), errors);
    CHECK(errors.empty());   // no "verify": the package manager checks the signed repositories
    CHECK(d.source.packages.at("apt") == std::vector<std::string>{"tool", "tool-data"});
    CHECK(d.source.packages.at("pacman") == std::vector<std::string>{"tool"});
    CHECK(d.install.requires_admin);
    CHECK(d.install.timeout_s == 1800);

    errors.clear();
    parse_prereq_definition(json::parse(R"({ "id": "x", "detect": [ { "type": "package" } ],
        "source": { "type": "system_package", "packages": { "brew": "x" } } })"), errors);
    CHECK_FALSE(errors.empty());   // unknown package manager

    errors.clear();
    parse_prereq_definition(json::parse(R"({ "id": "x", "detect": [ { "type": "package" } ],
        "source": { "type": "url", "url": "https://example.com/x.run" }, "verify": { "sha256_from_source": true } })"), errors);
    CHECK_FALSE(errors.empty());   // "package" with nothing to look for

    errors.clear();
    parse_prereq_definition(json::parse(R"({ "id": "x", "detect": [ { "type": "file", "path": "/x" } ],
        "source": { "type": "url", "url": "https://example.com/x.run" } })"), errors);
    CHECK_FALSE(errors.empty());   // a downloaded installer is never run unverified
}

TEST_CASE("system_package: versions and names of distributions")
{
    CHECK(upstream_version("1:2.43.0-1ubuntu7.4") == "2.43.0");
    CHECK(upstream_version("3.24.41-4ubuntu1.3") == "3.24.41");
    CHECK(upstream_version("8.0.34-0ubuntu1~24.04.1") == "8.0.34");
    CHECK(upstream_version("2.9.9+dfsg-1") == "2.9.9");
    CHECK(upstream_version("2.43.0") == "2.43.0");
    CHECK(upstream_version("1.3.275.0-1build1") == "1.3.275.0");
    CHECK(upstream_version("git-r3") == "");

    CHECK(valid_package_name("libgtk-3-0t64"));
    CHECK(valid_package_name("dotnet-runtime-8.0"));
    CHECK(valid_package_name("libstdc++6"));
    CHECK(valid_package_name("python3:amd64"));
    CHECK_FALSE(valid_package_name("-oAPT::Get::AllowUnauthenticated=true"));
    CHECK_FALSE(valid_package_name("tool; rm -rf /"));
    CHECK_FALSE(valid_package_name("tool name"));
    CHECK_FALSE(valid_package_name(""));
}

TEST_CASE("system_package: no package manager outside Linux")
{
    if (os_name() != "linux") CHECK(system_package_manager().empty());
}
