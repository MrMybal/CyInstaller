#include <cyi/error.hpp>
#include <cyi/options.hpp>

#include <doctest/doctest.h>

using namespace cyi;

namespace {

Manifest manifest_with_options(const char* options)
{
    json doc = json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })");
    doc["options"] = json::parse(options);
    auto r         = parse_manifest(doc);
    REQUIRE_MESSAGE(r.ok(), r.error_summary());
    return *r.manifest;
}

} // namespace

TEST_CASE("variables")
{
    Variables v;
    v.set("app.name", "MonApp");
#ifdef _WIN32
    v.set_path("programs", fs::path(L"C:\\Users\\me\\AppData\\Local\\Programs"));
    CHECK(v.resolve("{programs}/{app.name}") == "C:/Users/me/AppData/Local/Programs/MonApp");
    CHECK(v.resolve("{{literal}}") == "{literal}");
    CHECK(v.resolve_path("{programs}/{app.name}") == fs::path(L"C:\\Users\\me\\AppData\\Local\\Programs\\MonApp"));
#else
    v.set_path("programs", fs::path("/home/me/.local/opt"));
    CHECK(v.resolve("{programs}/{app.name}") == "/home/me/.local/opt/MonApp");
    CHECK(v.resolve("{{literal}}") == "{literal}");
    CHECK(v.resolve_path("{programs}/{app.name}") == fs::path("/home/me/.local/opt/MonApp"));
#endif
    CHECK_THROWS_AS(v.resolve("{unknown}"), Error);
    CHECK_THROWS_AS(v.resolve("{app.name"), Error);
    CHECK_THROWS_AS(v.resolve_path("relative/{app.name}"), Error);
}

TEST_CASE("conditions")
{
    const json values = {{"a", true}, {"mode", "server"}, {"n", 3}};
    CHECK(evaluate_condition(json(), values));
    CHECK(evaluate_condition({{"option", "a"}, {"equals", true}}, values));
    CHECK_FALSE(evaluate_condition({{"option", "a"}, {"equals", false}}, values));
    CHECK(evaluate_condition({{"option", "mode"}, {"in", {"server", "hybrid"}}}, values));
    CHECK(evaluate_condition({{"not", {{"option", "mode"}, {"equals", "client"}}}}, values));
    CHECK(evaluate_condition({{"all", {{{"option", "a"}, {"equals", true}}, {{"option", "n"}, {"equals", 3}}}}}, values));
    CHECK_FALSE(evaluate_condition({{"any", {{{"option", "a"}, {"equals", false}}, {{"option", "x"}, {"equals", 1}}}}}, values));
}

TEST_CASE("option defaults, merge and validation")
{
    const Manifest m = manifest_with_options(R"([
        { "id": "projects", "type": "path", "default": "{documents}/Sample" },
        { "id": "port", "type": "int", "default": 8080, "min": 1024, "max": 65535 },
        { "id": "theme", "type": "choice", "default": "dark", "choices": ["dark", "light"] },
        { "id": "server", "type": "bool", "default": false },
        { "id": "token_name", "type": "string", "default": "x", "pattern": "^[a-z]+$",
          "when": { "option": "server", "equals": true } }
    ])");

    Variables vars;
    vars.set("documents", "C:/Users/me/Documents");
    const json defaults = default_option_values(m, vars);
    CHECK(defaults["projects"] == "C:/Users/me/Documents/Sample");
    CHECK(defaults["port"] == 8080);

    std::vector<std::string> errors;
    json merged = merge_option_values(m, defaults, {{"port", 9000}, {"theme", "light"}}, errors);
    CHECK(errors.empty());
    CHECK(merged["port"] == 9000);
    CHECK(merged["theme"] == "light");

    merge_option_values(m, defaults, {{"port", 80}, {"theme", "blue"}, {"typo", 1}}, errors);
    CHECK(errors.size() == 3);

    // Hidden options keep their default and are not validated.
    errors.clear();
    merged = merge_option_values(m, defaults, {{"token_name", "BAD"}}, errors);
    CHECK(errors.empty());
    CHECK(merged["token_name"] == "x");

    errors.clear();
    merge_option_values(m, defaults, {{"server", true}, {"token_name", "BAD"}}, errors);
    CHECK(errors.size() == 1);

    Variables out;
    add_option_variables(out, merged);
    CHECK(*out.find("options.port") == "8080");
    CHECK(*out.find("options.server") == "false");
}
