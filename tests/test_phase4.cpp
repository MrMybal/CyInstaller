// Phase 4: prerequisite catalog, definitions, detection, Authenticode, plan execution.

#include "test_helpers.hpp"

#include <cyi/error.hpp>
#include <cyi/manifest.hpp>
#include <cyi/platform.hpp>
#include <cyi/prereq.hpp>
#include <cyi/sha256.hpp>
#include <cyi/text.hpp>

#include <doctest/doctest.h>

#include <windows.h>

#include <cstdlib>

extern const unsigned char      cyi_catalog_prerequisites[];
extern const unsigned long long cyi_catalog_prerequisites_size;

using namespace cyi;
using json = nlohmann::json;

namespace {

class Sandbox {
public:
    Sandbox() { cyi::set_env_var("CYI_SANDBOX", cyi::path_to_utf8(dir_.path())); }
    ~Sandbox()
    {
        delete_registry_key({"HKCU", "Software/CyInstaller-Sandbox"});
        cyi::set_env_var("CYI_SANDBOX", std::nullopt);
    }
    const fs::path& path() const { return dir_.path(); }

private:
    test::TempDir dir_;
};

class SilentSink final : public EventSink {
public:
    void start(std::string_view, std::string_view) override {}
    void step(std::string_view, StepStatus, std::string_view) override {}
    void progress(std::string_view, uint64_t, uint64_t) override {}
    void log(LogLevel, std::string_view) override {}
    void result(const json&) override {}
};

Manifest manifest_with(const json& prerequisites)
{
    json doc = json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })");
    doc["prerequisites"] = prerequisites;
    auto r               = parse_manifest(doc);
    REQUIRE_MESSAGE(r.ok(), r.error_summary());
    return *r.manifest;
}

json test_definition(const char* key)
{
    json d = json::parse(R"({
        "name": "Test tool",
        "detect": [ { "type": "registry", "key": "", "value": "Version" } ],
        "source": { "type": "url", "url": "https://example.invalid/tool.exe" },
        "verify": { "sha256": "0000000000000000000000000000000000000000000000000000000000000000" },
        "install": { "requires_admin": false }
    })");
    d["detect"][0]["key"] = key;
    return d;
}

} // namespace

TEST_CASE("the embedded catalog is valid")
{
    const char* text = reinterpret_cast<const char*>(cyi_catalog_prerequisites);
    const json  doc  = json::parse(text, text + cyi_catalog_prerequisites_size);
    std::vector<std::string> errors;
    for (const auto& entry : doc.at("prerequisites")) parse_prereq_definition(entry, errors);
    CHECK_MESSAGE(errors.empty(), (errors.empty() ? std::string() : errors.front()));
    CHECK(prereq_catalog().size() == doc.at("prerequisites").size());
    for (const char* id : {"vcredist-2015-2022", "dotnet-runtime", "dotnet-desktop-runtime", "aspnetcore-runtime", "webview2",
                           "git", "python", "directx-june2010"})
        CHECK_MESSAGE(find_catalog_prereq(id), id);
}

TEST_CASE("loose versions")
{
    CHECK(is_loose_version("14.40.33810.00"));
    CHECK(is_loose_version("v14.51"));
    CHECK(is_loose_version("8"));
    CHECK_FALSE(is_loose_version("8.0-preview"));
    CHECK_FALSE(is_loose_version(""));
    CHECK(compare_loose_versions("14.40.33810", "14.40") > 0);
    CHECK(compare_loose_versions("14.40", "14.40.0.0") == 0);
    CHECK(compare_loose_versions("v14.51.36247.00", "14.40") > 0);
    CHECK(compare_loose_versions("2.9", "2.10") < 0);
}

TEST_CASE("prerequisite entries of the manifest are validated")
{
    json doc = json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" },
        "prerequisites": [
            { "id": "nope" },
            { "id": "custom", "definition": { "detect": [ { "type": "file", "path": "C:/x" } ],
                                              "source": { "type": "url", "url": "https://x/y.exe" } } },
            { "id": "git", "min_version": "two" },
            { "id": "webview2", "when": { "option": "missing", "equals": true } }
        ]
    })");
    const auto r = parse_manifest(doc);
    CHECK_FALSE(r.ok());
    const std::string errors = r.error_summary();
    CHECK(errors.find("/prerequisites/0/id") != std::string::npos);
    CHECK(errors.find("never run unverified") != std::string::npos);
    CHECK(errors.find("/prerequisites/2/min_version") != std::string::npos);
    CHECK(errors.find("/prerequisites/3") != std::string::npos);
}

TEST_CASE("registry detection, minimum version and conditions")
{
    Sandbox sb;
    json reqs = json::array();
    reqs.push_back({{"id", "tool"}, {"min_version", "2.0"}, {"definition", test_definition("HKCU/Software/CyiTestTool")}});
    reqs.push_back({{"id", "other"}, {"required", false}, {"when", {{"option", "feature"}, {"equals", true}}},
                    {"definition", test_definition("HKCU/Software/CyiOther")}});
    json doc_opts = json::array({{{"id", "feature"}, {"type", "bool"}, {"default", false}}});
    json manifest = json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })");
    manifest["prerequisites"] = reqs;
    manifest["options"]       = doc_opts;
    const auto parsed         = parse_manifest(manifest);
    REQUIRE_MESSAGE(parsed.ok(), parsed.error_summary());
    const Manifest& m = *parsed.manifest;

    auto items = evaluate_prerequisites(m, {{"feature", false}}, "x64");
    REQUIRE(items.size() == 1);   // "other" is filtered by its condition
    CHECK(items[0].state == "missing");

    const RegistryLocation key = registry_location_absolute("HKCU/Software/CyiTestTool");
    registry_set_string(key, "Version", "1.9.3");
    items = evaluate_prerequisites(m, {{"feature", false}}, "x64");
    CHECK(items[0].state == "too_old");
    CHECK(items[0].found_version == "1.9.3");

    registry_set_string(key, "Version", "v2.1.0");
    items = evaluate_prerequisites(m, {{"feature", false}}, "x64");
    CHECK(items[0].state == "present");
    CHECK(items[0].found_version == "2.1.0");
    CHECK(evaluate_prerequisites(m, {{"feature", true}}, "x64").size() == 2);
}

TEST_CASE("registry_names keeps the highest version of the same major")
{
    Sandbox sb;
    json def = test_definition("");
    def["detect"] = json::parse(R"([ { "type": "registry_names", "key": "HKCU/Software/CyiFx", "same_major": true } ])");
    const Manifest m = manifest_with(json::array({{{"id", "fx"}, {"min_version", "8.0"}, {"definition", def}}}));

    const RegistryLocation key = registry_location_absolute("HKCU/Software/CyiFx");
    registry_set_dword(key, "6.0.36", 1);
    registry_set_dword(key, "9.0.1", 1);
    auto items = evaluate_prerequisites(m, json::object(), "x64");
    CHECK(items[0].state == "missing");   // 9.x does not run an 8.0 application

    registry_set_dword(key, "8.0.11", 1);
    registry_set_dword(key, "8.0.2", 1);
    items = evaluate_prerequisites(m, json::object(), "x64");
    CHECK(items[0].state == "present");
    CHECK(items[0].found_version == "8.0.11");
}

TEST_CASE("file detection reads the version resource")
{
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::string v = file_version(fs::path(sys) / L"kernel32.dll");
    CHECK(is_loose_version(v));
    CHECK(file_version(fs::path(sys) / L"does-not-exist.dll").empty());
}

TEST_CASE("Authenticode signer")
{
    // Unsigned file.
    test::TempDir tmp;
    test::write_file(tmp.path() / L"unsigned.exe", "MZ not really");
    CHECK_FALSE(authenticode_signer(tmp.path() / L"unsigned.exe"));

    // A file signed by a known publisher, when present on this machine.
    const fs::path git = L"C:\\Program Files\\Git\\cmd\\git.exe";
    if (fs::exists(git)) {
        const auto signer = authenticode_signer(git);
        REQUIRE(signer);
        CHECK(*signer == "Johannes Schindelin");
    }
}

TEST_CASE("installed runtimes of this machine are detected like the registry says")
{
    const Manifest m = manifest_with(json::parse(R"([ { "id": "vcredist-2015-2022", "min_version": "14.0" } ])"));
    const auto     v = registry_read_value({"HKLM", "SOFTWARE/Microsoft/VisualStudio/14.0/VC/Runtimes/x64"}, "Version",
                                           RegistryView::Native64);
    const auto items = evaluate_prerequisites(m, json::object(), "x64");
    REQUIRE(items.size() == 1);
    CHECK(items[0].state == (v ? "present" : "missing"));
}

TEST_CASE("plan execution verifies each installer again")
{
    test::TempDir tmp;
    SilentSink    sink;
    const fs::path ok = tmp.path() / L"ok.cmd", reboot = tmp.path() / L"reboot.cmd";
    test::write_file(ok, "@exit /b 0\r\n");
    test::write_file(reboot, "@exit /b 3010\r\n");
    const auto item = [](const fs::path& f, const std::string& sha) {
        return json{{"id", narrow(f.stem().wstring())}, {"file", path_to_utf8(f)}, {"sha256", sha}, {"args", json::array()},
                    {"timeout_s", 30}, {"success_codes", {0}}, {"already_installed_codes", {1638}}, {"reboot_codes", {3010}}};
    };
    const json plan = {{"items", {item(ok, sha256_file(ok)), item(reboot, sha256_file(reboot)),
                                  item(ok, std::string(64, '0'))}}};
    const json res  = run_prereq_plan(plan, sink).at("results");
    REQUIRE(res.size() == 3);
    CHECK(res[0]["status"] == "ok");
    CHECK(res[1]["status"] == "reboot");
    CHECK(res[2]["status"] == "integrity_failed");
}
