// Phase 2: globs, components, new manifest sections, transaction journal and crash recovery.

#include "test_helpers.hpp"

#include <cyi/error.hpp>
#include <cyi/glob.hpp>
#include <cyi/manifest.hpp>
#include <cyi/platform.hpp>
#include <cyi/state.hpp>
#include <cyi/transaction.hpp>

#include "op_common.hpp"   // internal helpers (tests have access to src/core/src)

#include <doctest/doctest.h>

#include <cstdlib>
#include <memory>

using namespace cyi;

namespace {

class Sandbox {
public:
    Sandbox() { cyi::set_env_var("CYI_SANDBOX", cyi::path_to_utf8(dir_.path())); }
    ~Sandbox() { cyi::set_env_var("CYI_SANDBOX", std::nullopt); }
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

json base_doc()
{
    return json::parse(R"({
        "schema_version": 1,
        "app": { "id": "mrmybal.sample", "name": "Sample", "publisher": "CyberAlien" },
        "source": { "github": "MrMybal/Sample" },
        "platforms": { "windows": { "main_executable": "Sample.exe" } },
        "signing": { "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }
    })");
}

bool has_error(const ManifestLoadResult& r, const std::string& pointer)
{
    for (const auto& d : r.diagnostics)
        if (d.severity == Diagnostic::Severity::Error && d.pointer == pointer) return true;
    return false;
}

} // namespace

TEST_CASE("glob matching")
{
    CHECK(glob_match("**", "a/b/c.txt"));
    CHECK(glob_match("examples/**", "examples/x/y.txt"));
    CHECK_FALSE(glob_match("examples/**", "other/x.txt"));
    CHECK(glob_match("**/*.dll", "plugins/a/b.dll"));
    CHECK(glob_match("**/*.dll", "b.dll"));   // zero folders
    CHECK(glob_match("*.exe", "App.EXE"));     // case-insensitive
    CHECK_FALSE(glob_match("*.exe", "bin/App.exe"));
    CHECK(glob_match("data/?.bin", "data/a.bin"));
    CHECK_FALSE(glob_match("data/?.bin", "data/ab.bin"));
    CHECK(glob_specificity("examples/**") > glob_specificity("**"));
}

TEST_CASE("components: most specific pattern wins, required always selected")
{
    json doc          = base_doc();
    doc["components"] = json::parse(R"([
        { "id": "core", "required": true, "files": ["**"] },
        { "id": "examples", "files": ["examples/**"] },
        { "id": "plugins", "default": false, "files": ["plugins/**"] }
    ])");
    doc["files"]      = {{"exclude", {"**/*.pdb"}}};
    const auto r      = parse_manifest(doc);
    REQUIRE_MESSAGE(r.ok(), r.error_summary());
    const Manifest& m = *r.manifest;

    CHECK(detail::component_of(m, "Sample.exe") == "core");
    CHECK(detail::component_of(m, "examples/a.txt") == "examples");
    CHECK(detail::component_of(m, "plugins/p.dll") == "plugins");

    const auto defaults = detail::select_components(m, std::nullopt, nullptr);
    CHECK(defaults == std::vector<std::string>{"core", "examples"});
    const auto chosen = detail::select_components(m, std::vector<std::string>{"plugins"}, nullptr);
    CHECK(chosen == std::vector<std::string>{"core", "plugins"});
    CHECK_THROWS_AS(detail::select_components(m, std::vector<std::string>{"nope"}, nullptr), Error);

    CHECK(detail::file_selected(m, "examples/a.txt", defaults));
    CHECK_FALSE(detail::file_selected(m, "plugins/p.dll", defaults));
    CHECK_FALSE(detail::file_selected(m, "Sample.pdb", defaults));   // excluded
}

TEST_CASE("hooks, legacy and integrations are parsed and validated")
{
    json doc           = base_doc();
    doc["hooks"]       = json::parse(R"({
        "post_install": { "run": "{install_dir}/hooks/post.cmd", "args": ["x"], "timeout_s": 5 },
        "pre_uninstall": { "run": "{install_dir}/hooks/pre.ps1", "on_failure": "warn" }
    })");
    doc["legacy"]      = json::parse(R"({
        "detect": [ { "type": "registry_key", "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/Old" } ],
        "actions": [
            { "type": "run_uninstaller", "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/Old" },
            { "type": "migrate", "from": "{appdata}/Old", "to": "{paths.config}" },
            { "type": "delete_path", "path": "{programs}/Sample Old" }
        ]
    })");
    doc["integration"] = json::parse(R"({
        "file_associations": [ { "extension": ".smp", "prog_id": "MrMybal.Sample.Doc", "command": "\"{install_dir}/Sample.exe\" \"%1\"" } ],
        "url_protocols": [ { "scheme": "sample", "command": "\"{install_dir}/Sample.exe\" \"%1\"" } ],
        "path_env": { "dirs": ["{install_dir}/bin"] },
        "registry": [ { "key": "Software/{app.publisher}/{app.name}", "values": { "Dir": "{install_dir}", "Port": 8080 } } ]
    })");
    const auto r = parse_manifest(doc);
    REQUIRE_MESSAGE(r.ok(), r.error_summary());
    const Manifest& m = *r.manifest;
    REQUIRE(m.find_hook("post_install"));
    CHECK(m.find_hook("post_install")->timeout_s == 5);
    CHECK(m.find_hook("pre_uninstall")->on_failure == "warn");
    CHECK(m.legacy.actions.size() == 3);
    REQUIRE(m.file_associations.size() == 1);
    // Default options: associations follow associate_files, PATH follows add_to_path.
    CHECK(m.file_associations[0].when == json::parse(R"({ "option": "associate_files", "equals": true })"));
    CHECK(m.path_env[0].when == json::parse(R"({ "option": "add_to_path", "equals": true })"));
    CHECK(m.find_option("associate_files"));
    CHECK(m.find_option("add_to_path"));

    json bad                                 = doc;
    bad["hooks"]["post_launch"]              = {{"run", "x.exe"}};
    bad["integration"]["url_protocols"][0]["scheme"] = "https";
    bad["integration"]["registry"][0]["key"] = "System/Foo";
    bad["legacy"]["actions"][1].erase("to");
    const auto b = parse_manifest(bad);
    CHECK(has_error(b, "/hooks/post_launch"));
    CHECK(has_error(b, "/integration/url_protocols/0/scheme"));
    CHECK(has_error(b, "/integration/registry/0/key"));
    CHECK(has_error(b, "/legacy/actions/1/to"));
}

TEST_CASE("transaction rollback restores backups and removes created files")
{
    Sandbox sb;
    SilentSink sink;
    const fs::path dir = sb.path() / L"app";
    test::write_file(dir / L"keep.txt", "original");

    {
        Transaction tx(Scope::User, "mrmybal.sample", "test");
        tx.backup_and_remove(dir / L"keep.txt", sb.path() / L"app.cy-backup");
        CHECK_FALSE(fs::exists(dir / L"keep.txt"));
        test::write_file(dir / L"keep.txt", "replaced");
        tx.undo_delete_file(dir / L"keep.txt");
        test::write_file(dir / L"new.txt", "new");
        tx.undo_delete_file(dir / L"new.txt");
        CHECK(fs::exists(transaction_file(Scope::User, "mrmybal.sample")));
        CHECK(tx.rollback(sink));
    }
    CHECK(test::read_file(dir / L"keep.txt") == "original");
    CHECK_FALSE(fs::exists(dir / L"new.txt"));
    CHECK_FALSE(fs::exists(sb.path() / L"app.cy-backup"));
    CHECK_FALSE(fs::exists(transaction_file(Scope::User, "mrmybal.sample")));
}

TEST_CASE("commit keeps the changes and deletes the journal and backups")
{
    Sandbox    sb;
    const fs::path dir = sb.path() / L"app";
    test::write_file(dir / L"a.txt", "old");
    Transaction tx(Scope::User, "mrmybal.sample", "test");
    tx.backup_and_remove(dir / L"a.txt", sb.path() / L"app.cy-backup");
    test::write_file(dir / L"a.txt", "new");
    tx.undo_delete_file(dir / L"a.txt");
    tx.commit();
    CHECK(test::read_file(dir / L"a.txt") == "new");
    CHECK_FALSE(fs::exists(sb.path() / L"app.cy-backup"));
    CHECK_FALSE(fs::exists(transaction_file(Scope::User, "mrmybal.sample")));
}

TEST_CASE("an interrupted operation is undone by the next one")
{
    Sandbox    sb;
    SilentSink sink;
    const fs::path dir = sb.path() / L"app";
    test::write_file(dir / L"config.ini", "v1");

    // Simulates a crash: the transaction object is never destroyed, its journal stays on disk.
    auto* crashed = new Transaction(Scope::User, "mrmybal.sample", "repair");
    crashed->backup_and_remove(dir / L"config.ini", sb.path() / L"app.cy-backup");
    test::write_file(dir / L"config.ini", "half-written");
    crashed->undo_delete_file(dir / L"config.ini");
    test::write_file(dir / L"created", "x");
    crashed->undo_remove_tree(dir / L"created");
    // (leaked on purpose)

    CHECK(Transaction::recover(Scope::User, "mrmybal.sample", sink));
    CHECK(test::read_file(dir / L"config.ini") == "v1");
    CHECK_FALSE(fs::exists(dir / L"created"));
    CHECK_FALSE(fs::exists(transaction_file(Scope::User, "mrmybal.sample")));
    CHECK_FALSE(Transaction::recover(Scope::User, "mrmybal.sample", sink));   // nothing left
}

#ifdef _WIN32
TEST_CASE("sandbox registry mapping")
{
    Sandbox sb;
    const auto user = registry_location(Scope::User, "Software/Classes/.smp");
    CHECK(user.hive == "HKCU");
    CHECK(user.key == "Software/CyInstaller-Sandbox/HKCU/Software/Classes/.smp");
    const auto abs = registry_location_absolute("HKLM\\Software\\Old");
    CHECK(abs.key == "Software/CyInstaller-Sandbox/HKLM/Software/Old");
    CHECK_THROWS_AS(registry_location_absolute("HKCR/x"), Error);

    registry_set_string(user, "", "MrMybal.Sample.Doc");
    CHECK(registry_get_string(user, "") == std::optional<std::string>("MrMybal.Sample.Doc"));
    registry_set_dword(user, "N", 7);
    CHECK(registry_value_exists(user, "N"));
    registry_delete_value(user, "N");
    registry_delete_value(user, "");
    CHECK(registry_key_is_empty(user));
    delete_registry_key({"HKCU", "Software/CyInstaller-Sandbox"});
    CHECK_FALSE(registry_key_exists(user));
}
#endif
