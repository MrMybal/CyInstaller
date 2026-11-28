#include <cyi/portable.hpp>
#include <cyi/state.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/fs_safety.hpp>
#include <cyi/operations.hpp>
#include <cyi/text.hpp>
#include <doctest/doctest.h>
#include <algorithm>

using namespace cyi;
namespace {
struct PortableFixture {
    fs::path directory=create_unique_directory(fs::temp_directory_path(),L"cyi-portable-state-test-");
    fs::path root=directory/L"portable";
    PortableFixture(){write_json_atomic(root/kEngineFolder/L"portable.json",{{"portable_format",1},{"app_id","example.portable"}});root=fs::weakly_canonical(root);configure_portable(root);}
    ~PortableFixture(){configure_portable();std::error_code ec;fs::remove_all(directory,ec);}
    Receipt receipt()const{Receipt r;r.portable=true;r.app_id="example.portable";r.version="1.0.0";r.install_dir=root;
        r.paths.config=root/L"UserData/config";r.paths.data=root/L"UserData/data";r.paths.cache=root/L"UserData/cache";r.paths.logs=root/L"UserData/logs";return r;}
};
json base(){return {{"schema_version",1},{"app",{{"id","example.portable"},{"name","Portable"},{"publisher","Example"}}},
    {"source",{{"github","example/Portable"}}},{"platforms",{{"windows",{{"main_executable","App.exe"}}},{"linux",{{"main_executable","bin/app"}}}}},
    {"signing",{{"publisher_key","ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="}}}};}
}
TEST_CASE("Portable state is local and its serialized paths survive a folder move"){
    PortableFixture f;const auto r=f.receipt();save_receipt(r);
    CHECK(path_is_within(receipt_path(Scope::User,r.app_id),f.root));
    const auto serialized=read_json_file(receipt_path(Scope::User,r.app_id));
    CHECK(serialized["install_dir"]==".");CHECK(serialized["paths"]["data"]=="UserData/data");
    CHECK(load_receipt(Scope::User,r.app_id)->install_dir==f.root);
    const auto moved=fs::weakly_canonical(f.directory)/L"moved";fs::rename(f.root,moved);configure_portable(moved);
    CHECK(load_receipt(Scope::User,r.app_id)->paths.data==moved/L"UserData/data");
    CHECK(previous_version_dir(moved)==moved/kEngineFolder/L"previous");
    CHECK_FALSE(load_receipt(Scope::Machine,r.app_id).has_value());
    CHECK_THROWS(app_state_dir(Scope::User,"another.application"));
}
TEST_CASE("Portable state refuses external paths and installed receipts"){
    PortableFixture f;auto r=f.receipt();auto serialized=r.to_json();
    serialized["paths"]["data"]="../outside";CHECK_THROWS(Receipt::from_json(serialized));
    r.paths.data=f.directory/L"outside";CHECK_THROWS(r.to_json());
    r=f.receipt();r.portable=false;CHECK_THROWS(save_receipt(r));
    CHECK_THROWS(resolve_portable_path(fs::path("../outside")));
}
TEST_CASE("Portable manifest paths are explicit and cannot preserve the main executable"){
    auto j=base();j["portable"]={{"windows",true},{"linux",true},{"data","UserData/data"}};CHECK(parse_manifest(j).ok());
    for(const char* path:{"../outside","/outside","_cyinstall/state","UserData/../outside","UserData/","UserData.",".","CyInstallerUpdate.exe/data","cyinstallerupdate"}){
        j["portable"]["data"]=path;CHECK_FALSE(parse_manifest(j).ok());
    }
    j=base();j["portable"]={{"linux",true},{"data","bin"}};CHECK_FALSE(parse_manifest(j).ok());
    j=base();j["platforms"].erase("linux");j["portable"]={{"linux",true}};CHECK_FALSE(parse_manifest(j).ok());
}
TEST_CASE("Portable policy disables machine changes and preserves portable data"){
    auto parsed=parse_manifest(base());REQUIRE(parsed.ok());auto m=*parsed.manifest;
    m.prerequisites.push_back({});m.shortcuts.push_back({});m.registry.push_back({});m.hooks["post_update"]={};
    m.legacy.actions.push_back({});m.options.push_back({});m.options.back().create=true;m.portable.preserve={"profiles"};
    apply_portable_policy(m);
    CHECK(m.prerequisites.empty());CHECK(m.shortcuts.empty());CHECK(m.registry.empty());CHECK(m.hooks.empty());CHECK(m.legacy.empty());
    CHECK_FALSE(m.options.back().create);CHECK(m.paths.config=="{install_dir}/UserData/config");
    CHECK(std::find(m.mutable_files.begin(),m.mutable_files.end(),"profiles/**")!=m.mutable_files.end());
}
