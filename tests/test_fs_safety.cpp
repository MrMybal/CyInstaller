#include "test_helpers.hpp"

#include <cyi/fs_safety.hpp>
#include <cyi/text.hpp>

#include <doctest/doctest.h>

#include <windows.h>

#include <cstdlib>

using namespace cyi;

namespace {

ProtectedFolders sample_folders()
{
    ProtectedFolders pf;
    pf.known  = {L"C:\\Users\\me", L"C:\\Users\\me\\AppData\\Roaming", L"C:\\Users\\me\\AppData\\Local",
                 L"C:\\Users\\me\\AppData\\Local\\Programs", L"C:\\Users\\me\\Documents"};
    pf.roots  = {L"C:\\Program Files", L"C:\\ProgramData"};
    pf.system = {L"C:\\Windows"};
    return pf;
}

const AppIdentity app{"mrmybal.monapp", "Mon App", "MonApp"};

bool allowed(const wchar_t* p) { return check_deletable(fs::path(p), sample_folders(), app).allowed; }

} // namespace

TEST_CASE("deletion rules protect known folders")
{
    CHECK_FALSE(allowed(L"C:\\"));
    CHECK_FALSE(allowed(L"C:\\Windows\\Temp\\MonApp"));
    CHECK_FALSE(allowed(L"C:\\Users\\me\\AppData\\Roaming"));
    CHECK_FALSE(allowed(L"C:\\Users\\me\\AppData"));          // parent of a known folder
    CHECK_FALSE(allowed(L"C:\\Users"));
    CHECK_FALSE(allowed(L"C:\\Program Files"));
    CHECK_FALSE(allowed(L"C:\\Users\\me\\AppData\\Roaming\\Foo"));   // too shallow, not named after the app
    CHECK_FALSE(allowed(L"D:\\Stuff"));
    CHECK_FALSE(allowed(L"relative\\MonApp"));
    CHECK_FALSE(allowed(L"C:\\Users\\me\\AppData\\Roaming\\{app.name}"));

    CHECK(allowed(L"C:\\Users\\me\\AppData\\Roaming\\CyberAlien\\Mon App"));
    CHECK(allowed(L"C:\\Users\\me\\AppData\\Local\\Programs\\MonApp"));
    CHECK(allowed(L"C:\\Users\\me\\AppData\\Local\\Programs\\mon app"));   // case-insensitive
    CHECK(allowed(L"C:\\Program Files\\Mon App"));
    CHECK(allowed(L"D:\\Projets\\MonApp"));
    CHECK(allowed(L"C:\\Users\\me\\Documents\\Projects\\Old"));            // two levels deep
}

TEST_CASE("remove_tree deletes junctions without following them")
{
    test::TempDir tmp;
    const fs::path outside = tmp.path() / L"outside";
    test::write_file(outside / L"precious.txt", "keep me");

    const fs::path target = tmp.path() / L"target";
    test::write_file(target / L"sub" / L"file.txt", "delete me");
    SetFileAttributesW((target / L"sub" / L"file.txt").c_str(), FILE_ATTRIBUTE_READONLY);

    const std::wstring cmd = L"cmd /c mklink /J \"" + (target / L"link").wstring() + L"\" \"" + outside.wstring() +
                             L"\" >nul";
    REQUIRE(_wsystem(cmd.c_str()) == 0);
    REQUIRE(fs::exists(target / L"link" / L"precious.txt"));

    std::vector<std::string> errors;
    CHECK(remove_tree(target, errors));
    CHECK(errors.empty());
    CHECK_FALSE(fs::exists(target));
    CHECK(test::read_file(outside / L"precious.txt") == "keep me");
}

TEST_CASE("path helpers")
{
    CHECK(path_is_within(L"C:\\A\\B\\c.txt", L"c:\\a"));
    CHECK(path_is_within(L"C:\\A", L"C:\\A\\"));
    CHECK_FALSE(path_is_within(L"C:\\AB", L"C:\\A"));
    CHECK(path_equals(L"C:\\A\\.\\B\\", L"c:\\a\\b"));
}
