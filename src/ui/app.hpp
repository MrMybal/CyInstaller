#pragma once

#include "bridge.hpp"
#include "host.hpp"

#include <cyi/manifest.hpp>
#include <cyi/prereq.hpp>
#include <cyi/setup_package.hpp>
#include <cyi/state.hpp>

#include "cyui_include.hpp"

#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

// A text naming the system: Windows, or the other systems (Linux).
#ifdef _WIN32
#define CYI_OS_TEXT(windows, other) windows
#else
#define CYI_OS_TEXT(windows, other) other
#endif

namespace cyi::ui {

namespace fs = std::filesystem;
using json   = nlohmann::json;

enum class Mode { Install, Maintenance, Update, Startup };

enum class Page {
    Welcome, License, Prereqs, Folder, Components, Options, Summary, Progress, Finish,
    Maintenance, Repair, Uninstall, Upgrade, UpdateCheck, UpdateOffer, StartupCheck
};

enum class Action { None, Install, Modify, Repair, Uninstall, Upgrade, Update, Rollback };

// The arguments of this run without the internal ones a resumed run gets (they always come last).
std::wstring launch_arguments();
// This program is still there after a restart: not a temporary copy (the files of a Linux .run setup).
bool restartable_executable();

// What the command line asked for.
struct LaunchConfig {
    Mode mode = Mode::Install;

    // Installation: an embedded setup, or explicit files (development).
    std::optional<EmbeddedSetup> setup;
    fs::path                     manifest_file;
    std::string                  payload;
    std::string                  payload_sha256;
    std::string                  version;
    std::string                  repo;      // online installation
    std::string                  channel = "stable";
    fs::path                     engine_dir;
    std::string                  license_text;

    // Maintenance and update.
    std::string          app_id;
    std::optional<Scope> scope;
    uint32_t             wait_pid         = 0;
    bool                 relaunch         = false;
    std::string          relaunch_args;
    bool                 mandatory_blocks = false;
    Action               preselect        = Action::None;
    nlohmann::json       startup;   // result of `startup` (code 103) for the startup check window
    fs::path             resume_install;   // answers of the window that asked for administrator rights
    std::string          resume_update;     // elevated copy of the update window: install this version at once
    bool                 resume_rollback = false;   // elevated copy of the startup window: go back at once
    fs::path             relocation_dir;
    // Linux: the files of the .run setup live as long as this process (the setup deletes them when
    // it ends), so an elevated copy is waited for, this window hidden, instead of left running.
    bool                 wait_for_elevated = false;
    // A prerequisite that needs a restart before the installation: this program starts again at the next
    // sign-in with `launch_args` (the arguments of this run) and the answers. after_restart: this is that
    // run, never a second one.
    std::wstring         launch_args;
    bool                 after_restart = false;

    std::string lang;
    fs::path    capture_dir;   // screenshots of every page, automatic navigation (tests)
    std::string choice;        // capture mode: maintenance choice / uninstall mode
};

// Option values being edited, with the text buffers of string options.
struct OptionEditor {
    json                               defaults = json::object();
    json                               values   = json::object();
    std::map<std::string, std::string> text;
    std::vector<std::string>           errors;
};

class App {
public:
    App(LaunchConfig cfg, Host& host);
    ~App();

    void frame();
    bool done() const { return done_; }
    int  exit_code() const { return exit_code_; }

private:
    // --- navigation (app.cpp)
    Page  page() const { return flow_[index_]; }
    void  go(Page p);
    void  next();
    void  back();
    bool  can_next();
    std::string next_label() const;
    const char* page_title(Page p) const;
    void  set_flow(std::vector<Page> flow, Page current);
    void  finish(int code);
    void  start(Action action);
    void  draw_shell();
    void  draw_steps();
    void  draw_buttons();
    void  draw_question();
    void  autopilot();

    // --- installation (page_install.cpp)
    void init_install();
    void refresh_install_defaults();
    void page_welcome();
    void page_license();
    void page_prereqs();
    void page_folder();
    void page_components();
    void page_options();
    void page_summary();
    void page_progress();
    void page_finish();
    std::vector<Page> install_flow() const;
    json run_install_task(OperationContext& ctx);
    std::string folder_error() const;
    bool needs_elevation() const;
    void relaunch_elevated_install();
    void resume_install(const fs::path& answers);

    // --- maintenance (page_maintenance.cpp)
    void init_maintenance();
    void page_maintenance();
    void page_repair();
    void page_uninstall();
    void page_upgrade();
    void choose_action(Action a);
    json run_modify_task(OperationContext& ctx);
    json run_repair_task(OperationContext& ctx);
    json run_uninstall_task(OperationContext& ctx);
    json run_upgrade_task(OperationContext& ctx);

    // --- update (page_update.cpp)
    void init_update();
    void page_update_check();
    void page_update_offer();
    json run_update_task(OperationContext& ctx);
    bool machine_needs_rights() const;
    void relaunch_elevated(const std::wstring& extra_args);

    // --- startup check after an update that never confirmed (page_update.cpp)
    void init_startup();
    void page_startup_check();
    void keep_current_version();
    void relaunch_installed_app();
    void close_waiting_application(EventSink& events);
    json run_rollback_task(OperationContext& ctx);

    LaunchConfig cfg_;
    Host&        host_;
    Mode         mode_;
    std::vector<Page> flow_;
    size_t       index_ = 0;
    Action       action_ = Action::None;
    bool         done_ = false;
    int          exit_code_ = 0;
    std::string  fatal_;   // a problem before anything could start

    Runner       runner_;
    json         result_;

    // Installation and modification.
    std::optional<Manifest> manifest_;
    std::string             arch_;
    Scope                   scope_ = Scope::User;
    std::string             dir_;
    OptionEditor            options_;
    std::vector<std::string> components_;
    std::future<std::vector<PrereqItem>> prereq_future_;
    std::vector<PrereqItem> prereqs_;
    bool                    prereqs_ready_ = false;
    bool                    install_optional_ = true;
    bool                    license_accepted_ = false;
    bool                    launch_after_ = true;
    uint64_t                install_size_ = 0;
    std::string             elevation_error_;

    // Maintenance.
    std::optional<Receipt>  receipt_;
    bool                    manifest_missing_ = false;
    bool                    reuses_own_folder() const;
    mutable std::string     own_folder_dir_;
    mutable Scope           own_folder_scope_ = Scope::User;
    mutable bool            own_folder_ = false;
    bool                    manifest_recovery_ = false;
    bool                    repair_full_ = false;
    bool                    repair_reset_config_ = false;
    int                     uninstall_mode_ = 0;   // 0 standard, 1 complete, 2 custom
    bool                    keep_config_ = true, keep_data_ = true, delete_user_files_ = false;
    bool                    confirm_uninstall_ = false;
    std::vector<std::pair<std::string, uint64_t>> folder_sizes_;   // computed once

    // Update.
    json                    check_;
    cyui::Document          changelog_doc_;
    cyui::DocumentState     changelog_state_;
    std::string             update_message_;

    // Capture mode.
    int frames_on_page_ = 0;
    int capture_count_  = 0;
    int total_frames_   = 0;
};

// Helpers (widgets.cpp).
std::string human_size(uint64_t bytes);
bool        input_text(const char* id, std::string& value, bool multiline = false, float width = -1.0f);
bool        option_widget(const OptionDef& o, OptionEditor& ed, const std::string& lang);
void        native_path_options(const Manifest& m, json& values);   // "C:/x" -> "C:\x" for display
uint64_t    folder_size(const fs::path& dir);
const char* T(const char* english);   // translated text (CyUI catalog)

// Registers the French strings of the interface (strings.cpp).
void register_translations();

} // namespace cyi::ui
