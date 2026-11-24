// Update window: `cyinstall-ui update ui --app <id> [--wait-pid] [--relaunch] [--mandatory-blocks]`.

#include "app.hpp"

#include <cyi/error.hpp>
#include <cyi/operations.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#include "op_common.hpp"

#include "cyui_include.hpp"

namespace cyi::ui {

void App::init_update()
{
    receipt_ = find_installed(cfg_.app_id, cfg_.scope);
    if (!receipt_) throw Error(ExitCode::NotInstalled, cfg_.app_id + " is not installed");
    manifest_ = detail::load_installed_manifest(*receipt_);
    if (!manifest_) throw Error(ExitCode::InvalidManifest, "the manifest copy of the installation is missing");
    host_.set_title(widen(std::string(T("Update")) + " - " + manifest_->app.name));
    flow_ = {Page::UpdateCheck, Page::UpdateOffer, Page::Progress, Page::Finish};

    CheckRequest req;
    req.app_id = receipt_->app_id;
    req.scope  = receipt_->scope;
    runner_.start([req](OperationContext& c) { return run_check(req, c); }, cfg_.lang);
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
    const float notes_h = ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.2f;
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
        cyui::alignRight(cyui::dp(150));
        if (cyui::ghostButton(T("Skip this version"), cyui::dp(150, 0))) {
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
}

json App::run_update_task(OperationContext& ctx)
{
    // Ask the application to close (it gave its process id), then update.
    if (cfg_.wait_pid) {
        ctx.events.step("close", StepStatus::Start, T("Closing the application"));
        close_processes({{cfg_.wait_pid, {}}}, std::chrono::seconds(15));
        ctx.events.step("close", StepStatus::Done);
    }
    UpdateRequest r;
    r.app_id          = receipt_->app_id;
    r.scope           = receipt_->scope;
    r.version         = check_.value("latest_version", "");
    r.apply_only      = check_.value("downloaded", false);
    r.wait_pid        = cfg_.wait_pid;
    r.relaunch        = cfg_.relaunch;
    r.relaunch_args   = cfg_.relaunch_args;
    r.engine_dir      = cfg_.engine_dir;
    r.install_prereqs = true;
    r.prereqs_decided = true;
    return run_update(r, ctx);
}

} // namespace cyi::ui
