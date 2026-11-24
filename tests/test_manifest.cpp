#include <cyi/manifest.hpp>

#include <doctest/doctest.h>

#include <algorithm>

using namespace cyi;

namespace {

json minimal()
{
    return json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample App", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })");
}

bool has_error(const ManifestLoadResult& r, const std::string& pointer)
{
    return std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [&](const Diagnostic& d) {
        return d.severity == Diagnostic::Severity::Error && d.pointer == pointer;
    });
}

bool has_warning(const ManifestLoadResult& r, const std::string& pointer)
{
    return std::any_of(r.diagnostics.begin(), r.diagnostics.end(), [&](const Diagnostic& d) {
        return d.severity == Diagnostic::Severity::Warning && d.pointer == pointer;
    });
}

} // namespace

TEST_CASE("minimal manifest gets the documented defaults")
{
    const auto r = parse_manifest(minimal());
    REQUIRE(r.ok());
    const Manifest& m = *r.manifest;
    CHECK(m.app.file_name == "SampleApp");
    CHECK(m.app.homepage == "https://github.com/MrMybal/Sample");
    CHECK(m.install.default_scope == Scope::User);
    CHECK(m.install.default_dir.at(Scope::User) == "{programs}/{app.name}");
    CHECK(m.paths.config == "{appdata}/{app.publisher}/{app.name}");
#ifdef _WIN32
    CHECK(m.paths.cache == "{localappdata}/{app.publisher}/{app.name}/cache");
#else
    CHECK(m.paths.cache == "{cache_home}/{app.publisher}/{app.name}");
#endif
    CHECK(m.update.default_channel == "stable");
}

TEST_CASE("required fields are reported")
{
    json doc = minimal();
    doc["app"].erase("id");
    doc.erase("signing");
    doc["platforms"]["windows"].erase("main_executable");
    const auto r = parse_manifest(doc);
    CHECK_FALSE(r.ok());
    CHECK(has_error(r, "/app/id"));
    CHECK(has_error(r, "/signing"));
    CHECK(has_error(r, "/platforms/windows/main_executable"));
}

TEST_CASE("app id format")
{
    CHECK(is_valid_app_id("mrmybal.monapp"));
    CHECK(is_valid_app_id("mrmybal.cy-ui.demo"));
    CHECK_FALSE(is_valid_app_id("MonApp"));
    CHECK_FALSE(is_valid_app_id("mrmybal.MonApp"));
    CHECK_FALSE(is_valid_app_id("mrmybal..app"));
    CHECK_FALSE(is_valid_app_id(".mrmybal.app"));
    CHECK_FALSE(is_valid_app_id("a.b/c"));
}

TEST_CASE("a newer schema version is refused")
{
    json doc              = minimal();
    doc["schema_version"] = 2;
    CHECK(has_error(parse_manifest(doc), "/schema_version"));
}

TEST_CASE("unknown fields are warnings, not errors")
{
    json doc             = minimal();
    doc["something"]     = 1;
    doc["prerequisites"] = json::array({{{"id", "git"}}});
    const auto r         = parse_manifest(doc);
    REQUIRE(r.ok());
    CHECK(has_warning(r, "/something"));
    CHECK(r.manifest->prerequisites.size() == 1);   // catalog entry
}

TEST_CASE("options are validated")
{
    json doc       = minimal();
    doc["options"] = json::parse(R"([
        { "id": "port", "type": "int", "default": "8080" },
        { "id": "theme", "type": "choice", "default": "dark" },
        { "id": "Bad-Id", "type": "bool", "default": true },
        { "id": "port", "type": "bool", "default": false }
    ])");
    const auto r   = parse_manifest(doc);
    CHECK_FALSE(r.ok());
    CHECK(has_error(r, "/options/0/default"));
    CHECK(has_error(r, "/options/1/choices"));
    CHECK(has_error(r, "/options/2/id"));
    CHECK(has_error(r, "/options/3/id"));
}

TEST_CASE("shortcut option shorthand adds the built-in option")
{
    json doc                        = minimal();
    doc["integration"]["shortcuts"] = json::parse(R"([
        { "location": "desktop", "name": "{app.name}", "target": "{install_dir}/Sample.exe", "option": "desktop_shortcut" }
    ])");
    const auto r                    = parse_manifest(doc);
    REQUIRE(r.ok());
    const OptionDef* o = r.manifest->find_option("desktop_shortcut");
    REQUIRE(o);
    CHECK(o->builtin);
    CHECK(o->default_value == true);
    CHECK(r.manifest->shortcuts[0].when == json::parse(R"({ "option": "desktop_shortcut", "equals": true })"));
}

TEST_CASE("conditions must reference declared options")
{
    json doc                        = minimal();
    doc["integration"]["shortcuts"] = json::parse(R"([
        { "location": "startup", "name": "x", "target": "{install_dir}/Sample.exe",
          "when": { "option": "missing", "equals": true } }
    ])");
    CHECK(has_error(parse_manifest(doc), "/integration/shortcuts/0"));
}

TEST_CASE("localized texts")
{
    const auto t = LocalizedText::from_json(json::parse(R"({ "en": "Settings", "fr": "Réglages" })"));
    CHECK(t.get("fr") == "Réglages");
    CHECK(t.get("de") == "Settings");
    CHECK(LocalizedText::from_json("Plain").get("fr") == "Plain");
}
