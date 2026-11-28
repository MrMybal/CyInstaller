#include "project.hpp"
#include "self_update.hpp"
#include <cyi/fs_util.hpp>
#include <cyi/platform.hpp>
#include <cyi/signing.hpp>
#include <cyi/text.hpp>
#include <doctest/doctest.h>
#include <fstream>

using namespace cyi;
using namespace cyi::studio;
namespace {
struct Workspace {
    fs::path dir = create_unique_directory(fs::temp_directory_path(), L"cyinstaller-studio-test-");
    ~Workspace() { std::error_code ec; fs::remove_all(dir, ec); }
    Project project() { return Project::create(dir / path_from_utf8("Mon application épreuve")); }
};
void identity(Project& p) {
    p.manifest["source"]["github"] = "example/MyApp";
    p.manifest["signing"] = {{"publisher_key", generate_key_pair().public_key}};
}
bool field(const std::vector<Issue>& list, const char* name) {
    for(const auto& i:list) if(i.field==name&&!i.warning)return true; return false;
}
}
TEST_CASE("Studio round trip preserves the manifest and relative project paths") {
    Workspace w; auto p=w.project();identity(p);
    p.manifest["hooks"]={{"post_install",{{"run","{install_dir}/_hooks/finish.sh"},{"on_failure","warn"}}}};
    p.manifest["files"]={{"mutable",{"user.ini"}},{"exclude",{"*.pdb"}}};
    p.manifest["app"]["description"]="Neutral imported description";
    p.changelog="## [1.0.0]\n\n- Custom notes.\n";
    p.previous_update=p.root()/"history"/"update.json";
    p.save();auto opened=Project::open(p.project_file);
    CHECK(opened.manifest==p.manifest);CHECK(opened.app_dir==p.app_dir);CHECK(opened.previous_update==p.previous_update);
    CHECK(opened.changelog==p.changelog);CHECK(opened.version==p.version);
    const auto settings=read_json_file(p.project_file);
    CHECK_FALSE(settings.contains("key"));CHECK_FALSE(settings.contains("secret_key"));
    CHECK_FALSE(fs::path(settings["app_dir"].get<std::string>()).is_absolute());
    CHECK(Project::open(p.root()).manifest==p.manifest);
    CHECK(Project::open(p.manifest_file).manifest==p.manifest);
    CHECK_THROWS(Project::create(p.root()));
}
TEST_CASE("Studio unfinished projects can be saved and reopened for further editing") {
    Workspace w;auto p=w.project();p.save();const auto reopened=Project::open(p.project_file);
    CHECK_FALSE(reopened.validate({}, {}, false).empty());CHECK(reopened.manifest==p.manifest);
}
TEST_CASE("Studio self update resolves its own installed or moved portable engine") {
    Workspace w;
    const auto root = w.dir / "Studio";
    const auto engine = root / "_cyinstall";
    fs::create_directories(engine);
    const auto updater = engine / exe_name("cyinstall-ui");
    write_text_atomic(updater, "test updater");
    CHECK(self_update_engine(root).empty());
    write_json_atomic(engine / "app-install.json", {{"app_id", "example.other"}});
    CHECK(self_update_engine(root).empty());
    write_json_atomic(engine / "app-install.json", {{"app_id", kStudioAppId}});
    CHECK(self_update_engine(root) == updater);
    write_json_atomic(engine / "app-install.json", {{"app_id", kStudioAppId}, {"portable", true}, {"install_dir", "."}});
    const auto moved = w.dir / "Moved Studio";
    fs::rename(root, moved);
    CHECK(self_update_engine(moved) == moved / "_cyinstall" / exe_name("cyinstall-ui"));
    fs::remove(moved / "_cyinstall" / exe_name("cyinstall-ui"));
    CHECK(self_update_engine(moved).empty());
}
TEST_CASE("Studio does not serialize a private key even through the advanced manifest") {
    Workspace w;auto p=w.project();p.manifest["app"]["description"]=generate_key_pair().secret_key;
    CHECK_THROWS(p.save());CHECK_FALSE(fs::exists(p.project_file));CHECK_FALSE(fs::exists(p.manifest_file));
}
TEST_CASE("Studio generated keys are external and never overwrite an existing pair") {
    Workspace w;auto p=w.project();
    CHECK_THROWS(create_signing_key(p,p.root()/"keys"));
    const auto location=create_signing_key(p,w.dir/"private-keys");
    const auto secret=read_secret(path_from_utf8(location));
    CHECK(public_key_of(secret)==p.manifest["signing"]["publisher_key"].get<std::string>());
    CHECK(p.manifest["signing"]["mode"]=="ed25519");
    CHECK_THROWS(create_signing_key(p,w.dir/"private-keys"));
    p.save();CHECK(read_json_file(p.project_file).dump().find(secret)==std::string::npos);
    CHECK(read_json_file(p.project_file).dump().find(location)==std::string::npos);
}
TEST_CASE("Studio asset imports retain colliding files instead of overwriting") {
    Workspace w;auto p=w.project();
    write_text_atomic(w.dir/"source-a"/"LICENSE.txt","A");write_text_atomic(w.dir/"source-b"/"LICENSE.txt","B");
    const auto a=p.import_asset(w.dir/"source-a"/"LICENSE.txt");const auto b=p.import_asset(w.dir/"source-b"/"LICENSE.txt");
    CHECK(a!=b);CHECK(p.import_asset(w.dir/"source-a"/"LICENSE.txt")==a);
    CHECK(fs::is_regular_file(p.manifest_file.parent_path()/path_from_utf8(a)));
}
TEST_CASE("Studio release preflight rejects overlapping payload and output and invalid suffixes") {
    Workspace w;auto p=w.project();identity(p);fs::create_directories(p.app_dir);
    p.output_dir=p.app_dir/"out";CHECK(field(p.validate(w.dir,{},true),"output_dir"));
    p.output_dir=p.app_dir.parent_path();CHECK(field(p.validate(w.dir,{},true),"output_dir"));
    p.version="../../elsewhere";CHECK_THROWS(p.release_dir());
    CHECK_THROWS(p.release_request(w.dir,{}));
    p.version="1.0.0";p.platform="../other";CHECK_THROWS(p.release_dir());
}
TEST_CASE("A new Studio project trusts its repository and needs no signing key to be generated") {
    Workspace w;auto p=w.project();
    CHECK(p.manifest["signing"]==json({{"mode","github"}}));
    p.manifest["source"]["github"]="example/MyApp";p.changelog="Other notes";fs::create_directories(p.app_dir);
    const auto issues=p.validate(w.dir,{},true);
    CHECK_FALSE(field(issues,"key"));CHECK_FALSE(field(issues,"/signing"));CHECK(field(issues,"engine"));
}
TEST_CASE("Studio preflight reports missing main executable, engine, key, and release notes") {
    Workspace w;auto p=w.project();identity(p);p.changelog="Other notes";fs::create_directories(p.app_dir);
    const auto issues=p.validate(w.dir,{},true);
    CHECK(field(issues,"/platforms/main_executable"));CHECK(field(issues,"engine"));CHECK(field(issues,"key"));CHECK(field(issues,"changelog"));
}
TEST_CASE("Studio import refuses a sidecar for a different manifest") {
    Workspace w;auto p=w.project();identity(p);p.save();
    auto metadata=read_json_file(p.project_file);metadata["manifest"]="another.json";write_json_atomic(p.project_file,metadata);
    CHECK_THROWS(Project::open(p.manifest_file));
}
TEST_CASE("Studio paths on a different Windows drive survive save and reload") {
#ifdef _WIN32
    Workspace w;auto p=w.project();p.app_dir=fs::path(w.dir.root_name()==L"C:"?L"D:/external/app":L"C:/external/app");p.save();
    CHECK(Project::open(p.project_file).app_dir==p.app_dir);
#endif
}

TEST_CASE("Studio imports only public APT keys before copying them into a project") {
    Workspace w; auto p = w.project();
    const auto private_key = w.dir / "private.asc";
    write_text_atomic(private_key, std::string("-----BEGIN PGP ") + "PRIVATE KEY BLOCK-----\nfixture\n-----END PGP " + "PRIVATE KEY BLOCK-----\n");
    CHECK_THROWS(p.import_apt_key(private_key));
    CHECK_FALSE(fs::exists(p.manifest_file.parent_path() / "assets" / "private.asc"));
    const auto public_key = w.dir / "archive.asc";
    write_text_atomic(public_key, "-----BEGIN PGP PUBLIC KEY BLOCK-----\nfixture\n-----END PGP PUBLIC KEY BLOCK-----\n");
    const auto imported = p.import_apt_key(public_key);
    CHECK(fs::is_regular_file(p.manifest_file.parent_path() / path_from_utf8(imported)));
}

TEST_CASE("Studio saves public signing configuration without private keys or private paths") {
    Workspace w; auto p=w.project(); identity(p);
    p.signing_provider="github_actions";p.signing_workflow="sign-release.yml";p.signing_ref="main";
    p.signing_session.secret_key="session-only-seed";
    p.root_policy=w.dir/"public-root.json";p.save();
    const auto saved=read_json_file(p.project_file).dump();
    CHECK(saved.find("session-only")==std::string::npos);
    const auto restored=Project::open(p.project_file);
    CHECK(restored.signing_provider=="github_actions");CHECK(restored.signing_session.secret_key.empty());
    CHECK(restored.root_policy==p.root_policy);
    p.manifest["app"]["description"]=std::string("-----BEGIN ")+"ENCRYPTED PRIVATE KEY-----\nfixture";
    CHECK_THROWS(p.save());
}
