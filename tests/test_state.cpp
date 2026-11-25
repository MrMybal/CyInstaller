#include "test_helpers.hpp"

#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#include <cyi/error.hpp>
#include <cyi/prompt_relay.hpp>
#include <cyi/state.hpp>
#include <cyi/text.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <thread>

using namespace cyi;

namespace {

// Redirects every known folder to a temporary sandbox for the duration of a test.
class Sandbox {
public:
    Sandbox() { cyi::set_env_var("CYI_SANDBOX", cyi::path_to_utf8(dir_.path())); }
    ~Sandbox() { cyi::set_env_var("CYI_SANDBOX", std::nullopt); }
    const fs::path& path() const { return dir_.path(); }

private:
    test::TempDir dir_;
};

} // namespace

TEST_CASE("receipt round trip")
{
    Receipt r;
    r.app_id      = "mrmybal.sample";
    r.name        = "Sample App";
    r.file_name   = "SampleApp";
    r.version     = "1.2.3";
    r.scope       = Scope::User;
    r.install_dir = L"C:\\Users\\me\\AppData\\Local\\Programs\\Sample App";
    r.options     = {{"port", 8080}};
    r.paths.config = L"C:\\Users\\me\\AppData\\Roaming\\CyberAlien\\Sample App";
    r.paths.extra.emplace_back(L"D:\\Projects\\Sample", PathCategory::UserFiles);
    r.files.push_back({"Sample.exe", "abc", 12, ""});
    r.integrations.push_back({{"type", "shortcut"}, {"path", "C:/x.lnk"}});

    const json    j    = r.to_json();
    const Receipt back = Receipt::from_json(j);
    CHECK(back.app_id == r.app_id);
    CHECK(back.install_dir == r.install_dir);
#ifdef _WIN32
    CHECK(j["install_dir"] == "C:/Users/me/AppData/Local/Programs/Sample App");
#endif
    CHECK(back.paths.extra.size() == 1);
    CHECK(back.paths.extra[0].second == PathCategory::UserFiles);
    CHECK(back.files[0].size == 12);
    CHECK(back.options["port"] == 8080);
    CHECK(back.identity().file_name == "SampleApp");

    json newer              = j;
    newer["schema_version"] = 99;
    CHECK_THROWS_AS(Receipt::from_json(newer), Error);
}

TEST_CASE("sandbox redirects known folders")
{
    Sandbox sb;
    const KnownFolders k = known_folders(Scope::User);
    CHECK(path_is_within(k.appdata, sb.path()));
    CHECK(path_is_within(k.cyi_state, sb.path()));
    CHECK(path_is_within(known_folders(Scope::Machine).programs, sb.path()));
}

TEST_CASE("operation lock is exclusive and released on destruction")
{
    Sandbox sb;
    {
        OperationLock first(Scope::User, "mrmybal.sample", "install");
        try {
            OperationLock second(Scope::User, "mrmybal.sample", "uninstall");
            FAIL("second lock should fail");
        } catch (const Error& e) {
            CHECK(e.code() == ExitCode::Locked);
        }
    }
    OperationLock again(Scope::User, "mrmybal.sample", "install");
    again.release();
#ifdef _WIN32   // deleted on close; on Linux the file stays (an flock on a deleted file would race)
    CHECK_FALSE(fs::exists(app_state_dir(Scope::User, "mrmybal.sample") / L"lock"));
#endif
    OperationLock third(Scope::User, "mrmybal.sample", "install");   // free again
}

TEST_CASE("receipts are listed per scope")
{
    Sandbox sb;
    Receipt r;
    r.app_id      = "mrmybal.listed";
    r.name        = "Listed";
    r.version     = "1.0.0";
    r.install_dir = sb.path() / L"x";
    save_receipt(r);
    CHECK(list_receipts(Scope::User).size() == 1);
    CHECK(list_receipts(Scope::Machine).empty());
    CHECK(find_installed("mrmybal.listed").has_value());
    CHECK_FALSE(find_installed("mrmybal.listed", Scope::Machine).has_value());
}

TEST_CASE("run once at the next sign-in: registered, replaced, cancelled")
{
    Sandbox        sb;
    const fs::path exe = sb.path() / "My Setup" / "setup";
    run_once_at_next_login(Scope::User, "CyInstaller mrmybal.resume", exe, L"--lang fr --after-restart");
    CHECK(run_once_registered(Scope::User, "CyInstaller mrmybal.resume"));
    CHECK_FALSE(run_once_registered(Scope::User, "CyInstaller mrmybal.other"));
#ifndef _WIN32
    // An autostart entry that runs a script: it deletes both, then starts the program.
    const fs::path desktop = known_folders(Scope::User).startup / "cyinstaller-resume-CyInstaller-mrmybal.resume.desktop";
    const fs::path script  = known_folders(Scope::User).cyi_state / "resume" / "CyInstaller-mrmybal.resume.sh";
    REQUIRE(fs::exists(desktop));
    REQUIRE(fs::exists(script));
    const std::string s = test::read_file(script);
    CHECK(s.find("rm -f '" + desktop.string() + "' \"$0\"") != std::string::npos);
    CHECK(s.find("exec '" + exe.string() + "' '--lang' 'fr' '--after-restart'") != std::string::npos);
    CHECK(test::read_file(desktop).find("Exec=/bin/sh \"" + script.string() + "\"") != std::string::npos);
#endif
    // A long command (Windows keeps at most 259 characters in RunOnce) is still kept.
    run_once_at_next_login(Scope::User, "CyInstaller mrmybal.resume", exe, L"--options " + std::wstring(300, L'x'));
    CHECK(run_once_registered(Scope::User, "CyInstaller mrmybal.resume"));
    cancel_run_once(Scope::User, "CyInstaller mrmybal.resume");
    CHECK_FALSE(run_once_registered(Scope::User, "CyInstaller mrmybal.resume"));
    cancel_run_once(Scope::User, "CyInstaller mrmybal.resume");   // nothing left: not an error
}

namespace {

// Answers given by "the person at the first console".
class ScriptedPrompt final : public Prompt {
public:
    bool interactive() const override { return true; }
    bool confirm(std::string_view question, bool) override
    {
        asked.emplace_back(question);
        if (cancel) throw Error(ExitCode::Cancelled, "cancelled");
        return question.find("Close") != std::string_view::npos;
    }
    std::vector<std::string> asked;
    bool                     cancel = false;
};

} // namespace

TEST_CASE("prompt relay: an elevated copy asks through the console that started it")
{
    test::TempDir dir;
    const fs::path questions = dir.path() / "questions";
    prepare_prompt_relay(questions);
    RelayPrompt    copy(questions);
    ScriptedPrompt person;
    std::vector<bool> answers;
    std::thread child([&] {
        answers.push_back(copy.confirm("Close Steady now?", false));
        answers.push_back(copy.confirm("Uninstall Steady 1.0.0?", true));
    });
    int next = 0;
    for (int i = 0; i < 400 && next < 2; ++i) {
        answer_relayed_questions(questions, person, next);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    child.join();
    CHECK(person.asked == std::vector<std::string>{"Close Steady now?", "Uninstall Steady 1.0.0?"});
    CHECK(answers == std::vector<bool>{true, false});

    // Ctrl+C at the first console: the question ends the copy's operation as cancelled.
    person.cancel = true;
    ExitCode code = ExitCode::Ok;
    std::thread cancelled([&] {
        try {
            copy.confirm("Clean up the previous installation?", true);
        } catch (const Error& e) {
            code = e.code();
        }
    });
    for (int i = 0; i < 400 && next < 3; ++i) {
        answer_relayed_questions(questions, person, next);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    cancelled.join();
    CHECK(code == ExitCode::Cancelled);
}
