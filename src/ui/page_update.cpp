// Update window: `cyinstall-ui update ui --app <id> [--wait-pid] [--relaunch] [--mandatory-blocks]`.

#include "app.hpp"

#include <cyi/error.hpp>
#include <cyi/messages.hpp>
#include <cyi/operations.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#include "op_common.hpp"

#include "cyui_include.hpp"

#include <algorithm>
#include <cstdio>

namespace cyi::ui {

void App::init_update()
{
    receipt_ = find_installed(cfg_.app_id, cfg_.scope);
    if (!receipt_) throw Error(ExitCode::NotInstalled, cfg_.app_id + " is not installed");
    manifest_ = detail::load_installed_manifest(*receipt_);
    if (!manifest_) throw Error(ExitCode::InvalidManifest, "the manifest copy of the installation is missing");
    host_.set_title(widen(std::string(T("Update")) + " - " + manifest_->app.name));
    flow_ = {Page::UpdateCheck, Page::UpdateOffer, Page::Progress, Page::Finish};

    if (!cfg_.resume_update.empty()) {   // elevated copy: the user already chose "Update now"
        check_ = {{"latest_version", cfg_.resume_update}, {"downloaded", true}};
        start(Action::Update);
        return;
    }
    CheckRequest req;
    req.app_id = receipt_->app_id;
    req.scope  = receipt_->scope;
    runner_.start([req](OperationContext& c) { return run_check(req, c); }, cfg_.lang);
}

// A machine-wide installation without rights: checking, reading the notes and keeping a version
// need none; installing or going back does. One UAC prompt, at that moment (docs/05 §12).
bool App::machine_needs_rights() const { return receipt_ && receipt_->scope == Scope::Machine && !has_admin_rights_for_machine(); }

void App::relaunch_elevated(const std::wstring& extra_args)
{
    const bool wait = cfg_.wait_for_elevated;
    try {
        if (wait) host_.hide();
        finish(start_elevated(current_executable(), current_arguments() + extra_args, current_executable().parent_path(), wait, false));
    } catch (const std::exception& e) {
        if (wait) host_.show();
        update_message_ = localize_message(e.what(), cfg_.lang);
    }
}

void App::page_update_check()
{
    if (!runner_.finished()) {
        cyui::heading(T("Checking for updates"), 2);
        cyui::space(10);
        cyui::spinner("##check");
        ImGui::SameLine();
        cyui::textDim("%s", T("Contacting the publisher..."));
        return;
    }
    if (check_.is_null()) {
        check_         = runner_.result();
        const int code = check_.value("code", 1);
        if (code == 100 || code == 102) {
            // The changelog of every missed version, newest first.
            std::string md;
            for (const auto& e : check_.value("changelog", json::array())) {
                md += "## " + e.value("version", "") + (e.value("date", "").empty() ? "" : "  -  " + e.value("date", "")) + "\n\n";
                if (e.value("security", false)) md += "**" + std::string(T("Security update")) + "**\n\n";
                md += e.value("notes", "") + "\n\n";
            }
            changelog_doc_.setMarkdown(md.empty() ? std::string(T("No release notes.")) : md);
            go(Page::UpdateOffer);
            return;
        }
    }
    const int code = check_.value("code", 1);
    if (code == 0) {
        cyui::heading(T("You are up to date"), 2);
        cyui::space(6);
        ImGui::TextWrapped("%s", check_.value("message", "").c_str());
    } else {
        cyui::heading(T("The check failed"), 2);
        cyui::space(6);
        cyui::callout(cyui::Tone::error, check_.value("message", "").c_str());
    }
    cyui::space(12);
    if (cyui::primaryButton(T("Close"), cyui::dp(110, 0))) finish(code == 0 ? 0 : code);
}

void App::page_update_offer()
{
    const auto& c         = check_;
    const bool  mandatory = c.value("mandatory", false);
    const std::string sev = c.value("severity", "recommended");
    cyui::heading((manifest_->app.name + "  " + c.value("current_version", "") + "  ->  " + c.value("latest_version", "")).c_str(), 2);
    if (receipt_->portable) {
        cyui::textDim("%s", T("Portable copy"));
        ImGui::TextWrapped("%s", path_to_utf8(receipt_->install_dir).c_str());
        cyui::space(4);
    }
    cyui::badge(sev == "critical" ? T("critical") : sev == "optional" ? T("optional") : T("recommended"),
                sev == "critical" ? cyui::Tone::error : sev == "optional" ? cyui::Tone::neutral : cyui::Tone::accent);
    if (c.value("security", false)) {
        ImGui::SameLine();
        cyui::badge(T("security"), cyui::Tone::warning);
    }
    if (mandatory) {
        ImGui::SameLine();
        cyui::badge(T("required"), cyui::Tone::error);
    }
    cyui::space(8);
    // Room below the notes: the information line, plus each message shown under it.
    const int   callouts = (mandatory && cfg_.mandatory_blocks ? 1 : 0) + (machine_needs_rights() ? 1 : 0) + (update_message_.empty() ? 0 : 1);
    const float notes_h  = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.2f - callouts * cyui::dp(58);
    {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, cyui::palette().bg0);
        ImGui::BeginChild("##notes", ImVec2(0, notes_h), ImGuiChildFlags_Borders);
        cyui::documentView("##changelog", changelog_state_, changelog_doc_, ImVec2(-1, -1));
        ImGui::EndChild();
    }
    cyui::space(4);
    std::string info = human_size(c.value("download_size", uint64_t{0})) + "  -  " + T("channel") + " " + c.value("channel", "");
    if (c.value("downloaded", false)) info += "  -  " + std::string(T("already downloaded"));
    cyui::textDim("%s", info.c_str());
    if (!c.value("release_url", "").empty()) {
        ImGui::SameLine();
        if (cyui::linkText(T("View on GitHub"))) open_path(c.value("release_url", ""));
    }
    if (!mandatory) {
        ImGui::SameLine();
        // Wide enough for its text in every font (DejaVu Sans on Linux is wider than Segoe UI).
        const char* skip  = T("Skip this version");
        const float width = std::max(cyui::dp(150), ImGui::CalcTextSize(skip).x + ImGui::GetStyle().FramePadding.x * 2 + cyui::dp(8));
        cyui::alignRight(width);
        if (cyui::ghostButton(skip, ImVec2(width, 0))) {
            try {
                run_skip(receipt_->app_id, receipt_->scope, c.value("latest_version", ""));
            } catch (const std::exception&) {
            }
            finish(0);
        }
    }
    if (mandatory && cfg_.mandatory_blocks) {
        cyui::space(4);
        cyui::callout(cyui::Tone::warning, T("This update is required to keep using the application."));
    }
    if (machine_needs_rights()) {
        cyui::space(4);
        cyui::callout(cyui::Tone::info, T(CYI_OS_TEXT("This application is installed for all users: Windows will ask for administrator rights to update it.",
                                       "This application is installed for all users: the system will ask for administrator rights to update it.")));
    }
    if (!update_message_.empty()) {
        cyui::space(4);
        cyui::callout(cyui::Tone::error, update_message_.c_str());
    }
}

// Asks the application that opened this window to close: the process it named (--wait-pid), and only
// if that process really is this application (a program of its installation folder). A number that
// another program got in the meantime is never sent a close request. Worker thread: no T() here, the
// step label is translated by the engine messages.
void App::close_waiting_application(EventSink& events)
{
    if (!cfg_.wait_pid || !receipt_) return;
    const auto names   = manifest_ ? manifest_->processes.extra_names : std::vector<std::string>{};
    const auto running = find_processes(receipt_->install_dir, names, receipt_->install_dir / kEngineFolder);
    const auto it = std::find_if(running.begin(), running.end(), [&](const ProcessInfo& p) { return p.pid == cfg_.wait_pid; });
    if (it == running.end()) return;   // already gone
    events.step("close", StepStatus::Start, "Closing the application");
    close_processes({*it}, std::chrono::seconds(15));
    events.step("close", StepStatus::Done);
}

json App::run_update_task(OperationContext& ctx)
{
    UpdateRequest r;
    r.app_id          = receipt_->app_id;
    r.scope           = receipt_->scope;
    r.version         = check_.value("latest_version", "");
    r.engine_dir      = cfg_.engine_dir;
    r.install_prereqs = true;
    r.prereqs_decided = true;

    // Everything is downloaded and verified first, while the application is still open: a network
    // problem or a cancellation at this point costs nothing, the application was not touched.
    {
        UpdateRequest prepare = r;
        prepare.download_only = true;
        const json prepared   = run_update(prepare, ctx);
        const int  code       = prepared.value("code", 1);
        if (code != static_cast<int>(ExitCode::UpdateReady)) return prepared;   // up to date, or what went wrong
    }
    ctx.cancel.throw_if_cancelled();

    // Then the application is asked to close, and what was prepared is installed. If that fails, the
    // engine starts the version still installed again (relaunch).
    close_waiting_application(ctx.events);
    r.apply_only    = true;
    r.wait_pid      = cfg_.wait_pid;
    r.relaunch      = cfg_.relaunch;
    r.relaunch_args = cfg_.relaunch_args;
    return run_update(r, ctx);
}

// --- Startup check: `cyinstall-ui startup [--app <id>] [--wait-pid] [--relaunch]` --------------------
// Shown only when `startup` answered 103: the updated version was started several times without
// ever calling `confirm`. The user goes back to the previous version or keeps this one.

void App::init_startup()
{
    receipt_ = find_installed(cfg_.app_id, cfg_.scope);
    if (!receipt_) throw Error(ExitCode::NotInstalled, cfg_.app_id + " is not installed");
    manifest_ = detail::load_installed_manifest(*receipt_);
    if (!manifest_) throw Error(ExitCode::InvalidManifest, "the manifest copy of the installation is missing");
    host_.set_title(widen(std::string(T("Startup check")) + " - " + manifest_->app.name));
    flow_ = {Page::StartupCheck, Page::Progress, Page::Finish};
    if (cfg_.resume_rollback) start(Action::Rollback);   // elevated copy: the user already chose "Go back"
}

void App::page_startup_check()
{
    const auto&       s       = cfg_.startup;
    const std::string current = s.value("version", receipt_->version);
    const std::string prev    = s.value("previous_version", "");
    const std::string title   = manifest_->app.name + " " + current + " " + T("does not seem to start correctly");
    cyui::heading(title.c_str(), 2);
    cyui::space(8);
    char text[512];
    std::snprintf(text, sizeof(text), T("Since its update, the application was started %d times without confirming that it works."),
                  std::max(1, s.value("launches", 1) - 1));
    ImGui::TextWrapped("%s", text);
    cyui::space(6);
    std::snprintf(text, sizeof(text), T("You can go back to version %s, kept by the last update. Your settings and data are not touched."),
                  prev.c_str());
    ImGui::TextWrapped("%s", text);
    cyui::space(10);
    std::snprintf(text, sizeof(text), T("Keep it: version %s stays installed and this question will not be asked again for it."),
                  current.c_str());
    cyui::callout(cyui::Tone::info, text);
    if (machine_needs_rights()) {
        cyui::space(4);
        cyui::callout(cyui::Tone::info, T(CYI_OS_TEXT("This application is installed for all users: Windows will ask for administrator rights to go back.",
                                       "This application is installed for all users: the system will ask for administrator rights to go back.")));
    }
    if (!update_message_.empty()) {
        cyui::space(4);
        cyui::callout(cyui::Tone::error, update_message_.c_str());
    }
}

void App::relaunch_installed_app()
{
    if (!cfg_.relaunch || !cfg_.capture_dir.empty()) return;
    try {
        const auto r = find_installed(receipt_->app_id, receipt_->scope);
        const auto m = r ? detail::load_installed_manifest(*r) : std::nullopt;
        if (!m) return;
        const fs::path exe = r->install_dir / path_from_utf8(m->target().main_executable);
        launch_as_desktop_user(exe, widen(cfg_.relaunch_args), r->install_dir);   // never as administrator
    } catch (const std::exception&) {
    }
}

void App::keep_current_version()
{
    try {
        run_confirm(receipt_->app_id, receipt_->scope);
    } catch (const std::exception&) {
    }
    // The application quit when it opened this window (startup check): nothing to close, it is started again.
    relaunch_installed_app();
    finish(0);
}

json App::run_rollback_task(OperationContext& ctx)
{
    close_waiting_application(ctx.events);
    RollbackRequest r;
    r.app_id    = receipt_->app_id;
    r.scope     = receipt_->scope;
    json result = run_rollback(r, ctx);
    relaunch_installed_app();
    return result;
}

} // namespace cyi::ui
