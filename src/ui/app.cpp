#include "app.hpp"

#include <cyi/error.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/messages.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>

#include "cyui_include.hpp"

#include <algorithm>
#include <cstdio>

namespace cyi::ui {

App::App(LaunchConfig cfg, Host& host) : cfg_(std::move(cfg)), host_(host), mode_(cfg_.mode)
{
    arch_ = system_arch();
    if (!cfg_.capture_dir.empty()) runner_.prompt().set_auto_answer(true);
    try {
        switch (mode_) {
        case Mode::Install:     init_install(); break;
        case Mode::Maintenance: init_maintenance(); break;
        case Mode::Update:      init_update(); break;
        case Mode::Startup:     init_startup(); break;
        }
    } catch (const std::exception& e) {
        fatal_  = localize_message(e.what(), cfg_.lang);
        result_ = {{"code", 1}, {"status", "error"}, {"message", fatal_}};   // what the last page and the exit code read
    }
    if (flow_.empty()) flow_ = {Page::Finish};
}

App::~App() = default;

// --- Navigation -----------------------------------------------------------------------------------

void App::set_flow(std::vector<Page> flow, Page current)
{
    flow_  = std::move(flow);
    index_ = 0;
    for (size_t i = 0; i < flow_.size(); ++i)
        if (flow_[i] == current) index_ = i;
    frames_on_page_ = 0;
}

void App::go(Page p)
{
    for (size_t i = 0; i < flow_.size(); ++i) {
        if (flow_[i] == p) {
            index_          = i;
            frames_on_page_ = 0;
            return;
        }
    }
}

void App::back()
{
    if (index_ > 0 && page() != Page::Progress && page() != Page::Finish) {
        --index_;
        frames_on_page_ = 0;
    }
}

void App::finish(int code)
{
    exit_code_ = code;
    done_      = true;
}

void App::next()
{
    if (!can_next()) return;
    switch (page()) {
    case Page::Summary:
        if (mode_ == Mode::Install && needs_elevation()) relaunch_elevated_install();
        else start(mode_ == Mode::Install ? Action::Install : Action::Modify);
        return;
    case Page::Repair:
        start(Action::Repair);
        return;
    case Page::Uninstall:
        if (!cfg_.capture_dir.empty()) start(Action::Uninstall);
        else confirm_uninstall_ = true;   // a modal asks first
        return;
    case Page::Upgrade:
        start(Action::Upgrade);
        return;
    case Page::UpdateOffer:   // machine-wide: the same window again, elevated, installs this version
        if (machine_needs_rights())
            relaunch_elevated(L" --resume-update " + quote_argument(widen(check_.value("latest_version", ""))));
        else
            start(Action::Update);
        return;
    case Page::StartupCheck:
        if (machine_needs_rights()) relaunch_elevated(L" --resume-rollback");
        else start(Action::Rollback);
        return;
    case Page::Finish: {
        const int code = result_.is_object() ? result_.value("code", 1) : 1;
        if (launch_after_ && action_ == Action::Install && (code == 0 || code == 101) && cfg_.capture_dir.empty() &&
            result_.contains("main_executable")) {
            try {
                const fs::path exe = path_from_utf8(result_["main_executable"].get<std::string>());
                launch_as_desktop_user(exe, L"", exe.parent_path());   // never as administrator
            } catch (const std::exception&) {
            }
        }
        finish(code);
        return;
    }
    case Page::Maintenance:
        return;   // the choice itself navigates
    default:
        break;
    }
    if (index_ + 1 < flow_.size()) {
        ++index_;
        frames_on_page_ = 0;
    }
}

void App::start(Action action)
{
    action_ = action;
    result_ = json();
    go(Page::Progress);
    const std::string lang = cfg_.lang;
    switch (action) {
    case Action::Install:   runner_.start([this](OperationContext& c) { return run_install_task(c); }, lang); break;
    case Action::Modify:    runner_.start([this](OperationContext& c) { return run_modify_task(c); }, lang); break;
    case Action::Repair:    runner_.start([this](OperationContext& c) { return run_repair_task(c); }, lang); break;
    case Action::Uninstall: runner_.start([this](OperationContext& c) { return run_uninstall_task(c); }, lang); break;
    case Action::Upgrade:   runner_.start([this](OperationContext& c) { return run_upgrade_task(c); }, lang); break;
    case Action::Update:    runner_.start([this](OperationContext& c) { return run_update_task(c); }, lang); break;
    case Action::Rollback:  runner_.start([this](OperationContext& c) { return run_rollback_task(c); }, lang); break;
    case Action::None:      break;
    }
}

bool App::can_next()
{
    switch (page()) {
    case Page::License:     return license_accepted_;
    case Page::Prereqs:     return prereqs_ready_;
    case Page::Folder:      return folder_error().empty();
    case Page::Options:     return options_.errors.empty();
    case Page::Progress:    return false;
    case Page::UpdateCheck: return false;
    case Page::Maintenance: return false;   // the cards choose
    case Page::Upgrade:     return true;
    default:                return true;
    }
}

std::string App::next_label() const
{
    switch (flow_[index_]) {
    case Page::Summary:     return mode_ == Mode::Install ? T("Install") : T("Apply");
    case Page::Repair:      return T("Repair");
    case Page::Uninstall:   return T("Uninstall");
    case Page::Upgrade:     return T("Update");
    case Page::UpdateOffer: return T("Update now");
    case Page::StartupCheck: return T("Go back");
    case Page::Finish:      return T("Close");
    default:                return T("Next");
    }
}

const char* App::page_title(Page p) const
{
    switch (p) {
    case Page::Welcome:     return T("Welcome");
    case Page::License:     return T("License");
    case Page::Prereqs:     return T("Prerequisites");
    case Page::Folder:      return T("Location");
    case Page::Components:  return T("Components");
    case Page::Options:     return T("Settings");
    case Page::Summary:     return T("Summary");
    case Page::Progress:    return T("Progress");
    case Page::Finish:      return T("Done");
    case Page::Maintenance: return T("Maintenance");
    case Page::Repair:      return T("Repair");
    case Page::Uninstall:   return T("Uninstall");
    case Page::Upgrade:     return T("Update");
    case Page::UpdateCheck: return T("Checking");
    case Page::UpdateOffer: return T("Update");
    case Page::StartupCheck: return T("Startup");
    }
    return "";
}

// --- Layout ---------------------------------------------------------------------------------------

void App::draw_steps()
{
    const auto& p = cyui::palette();
    cyui::space(4);
    for (size_t i = 0; i < flow_.size(); ++i) {
        const bool current = i == index_;
        const bool past    = i < index_;
        const bool  drawn  = past && !cyui::iconsAvailable();
        const char* mark   = past ? (drawn ? "   " : cyui::icon::check) : current ? ">" : " ";
        if (drawn) {   // no icon font (Linux): a check mark of lines
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float  h  = ImGui::GetTextLineHeight();
            const float  x  = at.x + ImGui::CalcTextSize(" ").x;
            const float  s  = h * 0.55f;
            const float  y  = at.y + h * 0.55f;
            const float  t  = cyui::dp(1.6f);
            ImGui::GetWindowDrawList()->AddLine({x, y}, {x + s * 0.35f, y + s * 0.35f}, p.textDim, t);
            ImGui::GetWindowDrawList()->AddLine({x + s * 0.35f, y + s * 0.35f}, {x + s, y - s * 0.4f}, p.textDim, t);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(current ? p.accent : past ? p.textDim : p.textFaint));
        {
            cyui::ScopedFont f(current ? cyui::boldFont() : nullptr);
            ImGui::Text(" %s  %s", mark, page_title(flow_[i]));
        }
        ImGui::PopStyleColor();
        cyui::space(2);
    }
}

void App::draw_buttons()
{
    const bool  busy   = page() == Page::Progress || page() == Page::UpdateCheck;
    const bool  ending = page() == Page::Finish;
    const float w      = cyui::dp(110);
    const float total  = (ending ? 1 : 3) * w + (ending ? 0 : 2) * ImGui::GetStyle().ItemSpacing.x;
    cyui::alignRight(total);

    if (!ending) {
        {
            cyui::ScopedDisabled d(busy || index_ == 0 || flow_[index_ - 1] == Page::Progress ||
                                   flow_[index_ - 1] == Page::UpdateCheck);
            if (cyui::button(T("Back"), cyui::Variant::secondary, ImVec2(w, 0))) back();
        }
        ImGui::SameLine();
    }
    {
        const bool        enabled = can_next();
        const std::string label   = next_label() + "###next";
        cyui::ScopedDisabled d(!enabled);
        const bool danger = page() == Page::Uninstall;
        const bool clicked = danger ? cyui::dangerButton(label.c_str(), ImVec2(w, 0))
                                    : cyui::primaryButton(label.c_str(), ImVec2(w, 0));
        if (clicked) next();
    }
    if (!ending) {
        ImGui::SameLine();
        const bool offer   = page() == Page::UpdateOffer;
        const bool keep    = page() == Page::StartupCheck;
        const bool blocked = offer && cfg_.mandatory_blocks && check_.value("mandatory", false);
        const bool can_cancel = !blocked && (!busy || (runner_.running() && action_ != Action::Uninstall && action_ != Action::Rollback));
        cyui::ScopedDisabled d(!can_cancel);
        const std::string cancel = std::string(offer ? T("Later") : keep ? T("Keep it") : T("Cancel")) + "###cancel";
        if (cyui::button(cancel.c_str(), cyui::Variant::secondary, ImVec2(w, 0))) {
            // Looking for an update changes nothing: Cancel simply closes the window.
            if (runner_.running() && page() == Page::UpdateCheck) finish(static_cast<int>(ExitCode::Cancelled));
            else if (runner_.running()) runner_.cancel().cancel();
            else if (keep) keep_current_version();
            else finish(static_cast<int>(ExitCode::Cancelled));
        }
    }
}

void App::draw_question()
{
    static bool open = false;
    const auto  q    = runner_.prompt().pending();
    if (!q) {
        open = false;
        return;
    }
    open = true;
    if (cyui::beginModal(T("Question"), &open, 440)) {
        ImGui::TextWrapped("%s", localize_message(q->text, cfg_.lang).c_str());
        cyui::space(8);
        const int r = cyui::modalButtons(T("Yes"), T("No"));
        if (r == 1) runner_.prompt().answer(true);
        else if (r == 2 || !open) runner_.prompt().answer(false);
        cyui::endModal();
    }
}

void App::draw_shell()
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    cyui::ScopedVar pad(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##shell", nullptr, flags);

    const auto& p = cyui::palette();
    // Header: application name and what this window does.
    {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, p.bg2);
        cyui::ScopedVar   hpad(ImGuiStyleVar_WindowPadding, cyui::dp(20, 14));
        ImGui::BeginChild("##header", ImVec2(0, cyui::dp(64)), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar);
        std::string title = manifest_ ? manifest_->app.name : std::string("CyInstaller");
        cyui::heading(title.c_str(), 1);
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + cyui::dp(6));
        const char* what = mode_ == Mode::Install ? T("Installation") : mode_ == Mode::Update ? T("Update")
                         : mode_ == Mode::Startup ? T("Startup check") : T("Maintenance");
        std::string sub  = what;
        if (manifest_ && !manifest_->app.publisher.empty()) sub += "  -  " + manifest_->app.publisher;
        cyui::textDim("%s", sub.c_str());
        ImGui::EndChild();
    }

    const float footer = ImGui::GetFrameHeight() + cyui::dp(24);
    const float body_h = ImGui::GetContentRegionAvail().y - footer;
    {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, p.bg1);
        ImGui::BeginChild("##steps", ImVec2(cyui::dp(170), body_h), ImGuiChildFlags_AlwaysUseWindowPadding);
        draw_steps();
        ImGui::EndChild();
    }
    ImGui::SameLine(0, 0);
    {
        cyui::ScopedVar pad2(ImGuiStyleVar_WindowPadding, cyui::dp(20, 16));
        ImGui::BeginChild("##page", ImVec2(0, body_h), ImGuiChildFlags_AlwaysUseWindowPadding);
        if (!fatal_.empty() && page() != Page::Progress) {
            cyui::heading(T("Something went wrong"), 2);
            cyui::space(6);
            cyui::callout(cyui::Tone::error, fatal_.c_str());
        } else {
            switch (page()) {
            case Page::Welcome:     page_welcome(); break;
            case Page::License:     page_license(); break;
            case Page::Prereqs:     page_prereqs(); break;
            case Page::Folder:      page_folder(); break;
            case Page::Components:  page_components(); break;
            case Page::Options:     page_options(); break;
            case Page::Summary:     page_summary(); break;
            case Page::Progress:    page_progress(); break;
            case Page::Finish:      page_finish(); break;
            case Page::Maintenance: page_maintenance(); break;
            case Page::Repair:      page_repair(); break;
            case Page::Uninstall:   page_uninstall(); break;
            case Page::Upgrade:     page_upgrade(); break;
            case Page::UpdateCheck: page_update_check(); break;
            case Page::UpdateOffer: page_update_offer(); break;
            case Page::StartupCheck: page_startup_check(); break;
            }
        }
        ImGui::EndChild();
    }

    // Footer with the navigation buttons.
    {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, p.bg2);
        cyui::ScopedVar   pad3(ImGuiStyleVar_WindowPadding, cyui::dp(16, 12));
        ImGui::BeginChild("##footer", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
        cyui::textFaint("CyInstaller %s", CYI_ENGINE_VERSION);
        ImGui::SameLine();
        if (!fatal_.empty()) {
            const float w = cyui::dp(110);
            cyui::alignRight(w);
            if (cyui::primaryButton(T("Close"), ImVec2(w, 0))) finish(1);
        } else {
            draw_buttons();
        }
        ImGui::EndChild();
    }

    draw_question();
    if (confirm_uninstall_) {
        bool open = true;
        if (cyui::beginModal(T("Uninstall?"), &open, 460)) {
            ImGui::TextWrapped("%s", T("The application will be removed. Folders marked as deleted cannot be recovered."));
            cyui::space(8);
            const int r = cyui::modalButtons(T("Uninstall"), T("Cancel"), true);
            if (r == 1) {
                confirm_uninstall_ = false;
                start(Action::Uninstall);
            } else if (r == 2 || !open) {
                confirm_uninstall_ = false;
            }
            cyui::endModal();
        }
        if (!open) confirm_uninstall_ = false;
    }
    ImGui::End();
}

void App::frame()
{
    // Window closed with the title bar button.
    if (host_.close_requested()) {
        host_.clear_close_request();
        // Not while an operation changes the system; the check for an update may be left at any time.
        if (!runner_.running() || page() == Page::UpdateCheck)
            finish(page() == Page::Finish ? (result_.is_object() ? result_.value("code", 0) : 1) : static_cast<int>(ExitCode::Cancelled));
    }
    // An operation that finished moves to the last page.
    if (runner_.finished() && page() == Page::Progress) {
        result_ = runner_.result();
        go(Page::Finish);
    }
    draw_shell();
    if (!cfg_.capture_dir.empty()) autopilot();
}

// --- Capture mode: screenshots of every page with automatic navigation ---------------------------

void App::autopilot()
{
    ++total_frames_;
    ++frames_on_page_;
    if (total_frames_ > 60 * 120) finish(1);   // something is stuck: give up after ~2 minutes
    if (frames_on_page_ == 1) return;

    const Page p = page();
    if (p == Page::Progress || p == Page::UpdateCheck) {
        if (frames_on_page_ == 20) {   // one picture while it works
            char name[64];
            std::snprintf(name, sizeof(name), "%02d-%s-running.png", ++capture_count_, page_title(p));
            host_.capture_png(cfg_.capture_dir / name);
        }
        return;   // the operation moves on by itself
    }
    if (p == Page::Prereqs && !prereqs_ready_) return;
    if (frames_on_page_ < 15) return;   // let the layout settle

    char name[64];
    std::snprintf(name, sizeof(name), "%02d-%s.png", ++capture_count_, page_title(p));
    std::string file = name;
    std::replace(file.begin(), file.end(), ' ', '-');
    host_.capture_png(cfg_.capture_dir / file);

    switch (p) {
    case Page::License: license_accepted_ = true; break;
    case Page::Maintenance:
        choose_action(cfg_.choice == "repair" ? Action::Repair : cfg_.choice == "modify" ? Action::Modify
                      : cfg_.choice == "upgrade" ? Action::Upgrade : Action::Uninstall);
        return;
    case Page::Uninstall:
        if (cfg_.choice == "clean") uninstall_mode_ = 1;
        break;
    case Page::StartupCheck:
        if (cfg_.choice == "keep") {
            keep_current_version();
            return;
        }
        break;
    case Page::Finish:
        launch_after_ = false;
        finish(result_.is_object() ? result_.value("code", 0) : 1);
        return;
    default: break;
    }
    if (can_next()) next();
    else if (frames_on_page_ > 120) finish(1);
}

} // namespace cyi::ui
