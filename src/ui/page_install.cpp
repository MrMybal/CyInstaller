// Installation wizard pages.

#include "app.hpp"

#include <cyi/archive.hpp>
#include <cyi/error.hpp>
#include <cyi/fs_safety.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/messages.hpp>
#include <cyi/operations.hpp>
#include <cyi/options.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <cyi/version.hpp>

#include "op_common.hpp"   // engine helpers: default variables, components

#include "cyui_include.hpp"

#include <algorithm>

namespace cyi::ui {

std::vector<Page> App::install_flow() const
{
    std::vector<Page> f = {Page::Welcome};
    if (!cfg_.license_text.empty()) f.push_back(Page::License);
    if (manifest_ && !manifest_->prerequisites.empty()) f.push_back(Page::Prereqs);
    f.push_back(Page::Folder);
    if (manifest_ && !manifest_->components.empty()) f.push_back(Page::Components);
    if (manifest_ && !manifest_->options.empty()) f.push_back(Page::Options);
    f.insert(f.end(), {Page::Summary, Page::Progress, Page::Finish});
    return f;
}

void App::init_install()
{
    const auto loaded = load_manifest_file(cfg_.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, loaded.error_summary());
    manifest_ = *loaded.manifest;
    const auto registered = find_installed(manifest_->app.id, cfg_.scope);
    if (registered && registered->package_name.empty() && detail::installation_folder_missing(*registered)) receipt_ = registered;
    scope_    = receipt_ ? receipt_->scope : cfg_.scope.value_or(manifest_->install.default_scope);
    if (std::find(manifest_->windows.archs.begin(), manifest_->windows.archs.end(), arch_) == manifest_->windows.archs.end() &&
        arch_ == "arm64")
        arch_ = "x64";
    components_ = detail::select_components(*manifest_, std::nullopt, receipt_ ? &receipt_->components : nullptr);
    refresh_install_defaults();
    options_.values = receipt_ ? detail::current_options(*manifest_, *receipt_) : options_.defaults;
    if (receipt_) dir_ = path_to_utf8(receipt_->install_dir.parent_path() / path_from_utf8(manifest_->app.name));

    if (!cfg_.payload.empty() && cfg_.repo.empty()) {
        try {
            for (const auto& e : list_archive(path_from_utf8(cfg_.payload))) install_size_ += e.size;
        } catch (const std::exception&) {
        }
    }
    host_.set_title(widen(std::string(T("Installation")) + " - " + manifest_->app.name));
    flow_ = install_flow();
    if (!cfg_.resume_install.empty()) resume_install(cfg_.resume_install);
}

// Default folder and default option values for the selected scope.
void App::refresh_install_defaults()
{
    const std::string version = cfg_.version.empty() ? "0.0.0" : cfg_.version;
    Variables         vars    = detail::base_variables(*manifest_, scope_, version, arch_);
    options_.defaults         = default_option_values(*manifest_, vars);
    native_path_options(*manifest_, options_.defaults);
    dir_                      = narrow(vars.resolve_path(manifest_->install.default_dir.at(scope_)).wstring());
}

std::string App::folder_error() const
{
    if (dir_.empty()) return T("Choose a folder.");
    const fs::path p = path_from_utf8(dir_);
    if (!p.is_absolute()) return T("The folder must be a full path, like C:\\Programs\\MyApp.");
    const AppIdentity id{manifest_->app.id, manifest_->app.name, manifest_->app.file_name};
    if (!check_deletable(p, protected_folders(scope_), id).allowed)
        return T("This folder cannot be used: choose a folder named after the application, for example inside Programs.");
    std::error_code ec;
    if (fs::exists(p, ec) && (!fs::is_directory(p, ec) || !is_directory_empty(p)) && !reuses_own_folder())
        return T("This folder is not empty.");
    return {};
}

// The folder is occupied but is this application's own (what its uninstallation left behind, or an
// installation whose records are lost): the setup installs over it. Asked for every frame, answered
// once per folder and scope.
bool App::reuses_own_folder() const
{
    if (dir_ != own_folder_dir_ || scope_ != own_folder_scope_) {
        own_folder_dir_   = dir_;
        own_folder_scope_ = scope_;
        own_folder_       = false;
        try {
            const fs::path  p = path_from_utf8(dir_);
            std::error_code ec;
            own_folder_ = !receipt_ && fs::is_directory(p, ec) && !is_directory_empty(p) && detail::is_own_install_dir(*manifest_, scope_, p);
        } catch (const std::exception&) {
            own_folder_ = false;
        }
    }
    return own_folder_;
}

bool App::needs_elevation() const { return scope_ == Scope::Machine && !has_admin_rights_for_machine(); }

// For all users: the same program again, elevated, with the answers given here. This window closes;
// the elevated one goes straight to the installation (docs/05-installer.md §12).
void App::relaunch_elevated_install()
{
    const fs::path answers = create_unique_directory(fs::temp_directory_path(), L"cyinstall-answers-") / L"answers.json";
    write_json_atomic(answers, {{"scope", to_string(scope_)},
                                {"dir", dir_},
                                {"options", options_.values},
                                {"components", components_},
                                {"install_optional", install_optional_},
                                {"launch_after", launch_after_}});
    const bool wait = cfg_.wait_for_elevated;
    try {
        if (wait) host_.hide();
        const int code = start_elevated(current_executable(),
                                        current_arguments() + L" --resume-install " + quote_argument(answers.wstring()),
                                        current_executable().parent_path(), wait, false);
        if (wait) {
            std::vector<std::string> errors;
            remove_tree(answers.parent_path(), errors);
        }
        finish(code);
    } catch (const std::exception& e) {
        if (wait) host_.show();
        std::vector<std::string> errors;
        remove_tree(answers.parent_path(), errors);
        elevation_error_ = localize_message(e.what(), cfg_.lang);
    }
}

void App::resume_install(const fs::path& answers)
{
    const json a = read_json_file(answers);
    // The folder made for these answers is deleted, and only that one: never the folder of a file
    // this option was merely pointed at.
    const fs::path folder = answers.parent_path();
    bool           ours   = path_to_utf8(folder.filename()).rfind("cyinstall-answers-", 0) == 0;   // the window that asked for rights
    for (const Scope s : {Scope::User, Scope::Machine})   // or the run after a restart: {cyi_state}/resume/<app id>
        ours = ours || path_equals(folder.parent_path(), known_folders(s).cyi_state / L"resume");
    if (ours) {
        std::vector<std::string> errors;
        remove_tree(folder, errors);
    }
    if (auto s = scope_from_string(a.value("scope", ""))) scope_ = *s;
    refresh_install_defaults();
    dir_              = a.value("dir", dir_);
    options_.values   = a.value("options", options_.defaults);
    components_       = a.value("components", components_);
    install_optional_ = a.value("install_optional", true);
    launch_after_     = a.value("launch_after", true);
    cfg_.after_restart = cfg_.after_restart || a.value("after_restart", false);
    license_accepted_ = true;   // accepted in the first window
    start(Action::Install);
}

void App::page_welcome()
{
    const auto& m = *manifest_;
    cyui::heading((std::string(T("Welcome to the installation of")) + " " + m.app.name).c_str(), 2);
    cyui::space(6);
    if (receipt_) {
        cyui::callout(cyui::Tone::warning, T("The registered application folder is missing. This setup can reinstall the application while retaining its settings and data locations."));
        ImGui::TextWrapped("%s", path_to_utf8(receipt_->install_dir).c_str());
        cyui::space(8);
    }
    const std::string desc = m.app.description.get(cfg_.lang);
    if (!desc.empty()) {
        ImGui::TextWrapped("%s", desc.c_str());
        cyui::space(8);
    }
    if (cyui::beginProperties("##welcome", 130)) {
        cyui::property(T("Version"));
        ImGui::TextUnformatted(cfg_.repo.empty() ? cfg_.version.c_str() : T("latest version (downloaded)"));
        cyui::property(T("Publisher"));
        ImGui::TextUnformatted(m.app.publisher.c_str());
        if (install_size_ > 0) {
            cyui::property(T("Size"));
            ImGui::TextUnformatted(human_size(install_size_).c_str());
        }
        if (!m.app.homepage.empty()) {
            cyui::property(T("Website"));
            if (cyui::linkText(m.app.homepage.c_str())) open_path(m.app.homepage);
        }
        cyui::endProperties();
    }
    cyui::space(12);
    cyui::textDim("%s", T("Click Next to continue, or Cancel to quit without installing anything."));
}

void App::page_license()
{
    cyui::heading(T("License agreement"), 2);
    cyui::textDim("%s", T("Read the license before installing."));
    cyui::space(6);
    {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, cyui::palette().bg0);
        ImGui::BeginChild("##license", ImVec2(0, -ImGui::GetFrameHeightWithSpacing() * 1.6f), ImGuiChildFlags_Borders);
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(cfg_.license_text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }
    cyui::space(4);
    ImGui::Checkbox(T("I accept the terms of the license"), &license_accepted_);
}

void App::page_prereqs()
{
    cyui::heading(T("Prerequisites"), 2);
    cyui::textDim("%s", T("Software the application needs. Missing ones are downloaded from their publisher and verified."));
    cyui::space(8);
    if (!prereqs_ready_) {
        if (!prereq_future_.valid()) {
            const json opts = options_.values;
            const Manifest m = *manifest_;
            const std::string arch = arch_;
            prereq_future_ = std::async(std::launch::async, [m, opts, arch] { return evaluate_prerequisites(m, opts, arch); });
        }
        if (prereq_future_.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            try {
                prereqs_ = prereq_future_.get();
            } catch (const std::exception& e) {
                fatal_ = localize_message(e.what(), cfg_.lang);
            }
            prereqs_ready_ = true;
        } else {
            cyui::spinner("##prq");
            ImGui::SameLine();
            cyui::textDim("%s", T("Checking what is installed..."));
            return;
        }
    }
    bool any_optional_missing = false, any_admin = false;
    if (ImGui::BeginTable("##prereqs", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(T("Software"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(T("State"), ImGuiTableColumnFlags_WidthFixed, cyui::dp(150));
        ImGui::TableSetupColumn(T("Found"), ImGuiTableColumnFlags_WidthFixed, cyui::dp(110));
        ImGui::TableHeadersRow();
        for (const auto& i : prereqs_) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(i.name.c_str());
            if (!i.requirement.required) {
                ImGui::SameLine();
                cyui::textFaint("(%s)", T("optional"));
            }
            const std::string reason = i.requirement.reason.get(cfg_.lang);
            if (!reason.empty()) cyui::textFaint("%s", reason.c_str());
            ImGui::TableNextColumn();
            if (i.state == "present") cyui::badge(T("installed"), cyui::Tone::success);
            else if (i.state == "too_old") cyui::badge(T("to update"), cyui::Tone::warning);
            else cyui::badge(T("to install"), i.requirement.required ? cyui::Tone::accent : cyui::Tone::neutral);
            ImGui::TableNextColumn();
            cyui::textDim("%s", i.found_version.empty() ? "-" : i.found_version.c_str());
            if (!i.satisfied() && !i.requirement.required) any_optional_missing = true;
            if (!i.satisfied() && i.definition.install.requires_admin) any_admin = true;
        }
        ImGui::EndTable();
    }
    cyui::space(8);
    if (any_optional_missing) cyui::toggleSwitch(T("Also install the optional software"), &install_optional_);
    if (any_admin) {
        cyui::space(4);
        cyui::callout(cyui::Tone::info, T(CYI_OS_TEXT("Windows will ask for administrator rights once, to install them.",
                                       "The system will ask for administrator rights once, to install them.")));
    }
}

void App::page_folder()
{
    cyui::heading(T("Installation folder"), 2);
    cyui::space(6);
    if (!receipt_ && manifest_->install.scopes.size() > 1) {
        const char* labels[] = {T("Just for me"), T("For all users")};
        int         current  = scope_ == Scope::User ? 0 : 1;
        if (cyui::segmented("##scope", labels, 2, &current)) {
            scope_ = current == 0 ? Scope::User : Scope::Machine;
            refresh_install_defaults();
        }
        cyui::space(8);
    }
    {
        cyui::ScopedDisabled d(!manifest_->install.allow_custom_dir);
        const float browse = ImGui::CalcTextSize(T("Browse...")).x + ImGui::GetStyle().FramePadding.x * 4;
        input_text("##dir", dir_, false, -browse);
        ImGui::SameLine();
        if (cyui::button(T("Browse..."))) {
            if (auto p = pick_folder(path_from_utf8(dir_))) {
                fs::path chosen = *p;
                // Picking a parent folder (e.g. "D:\Apps") installs into a subfolder named after the app.
                const std::string leaf = to_lower_ascii(narrow(chosen.filename().wstring()));
                if (leaf.find(to_lower_ascii(manifest_->app.file_name)) == std::string::npos &&
                    leaf.find(to_lower_ascii(manifest_->app.name)) == std::string::npos)
                    chosen /= widen(manifest_->app.name);
                dir_ = narrow(chosen.wstring());
            }
        }
    }
    cyui::space(10);
    if (cyui::beginProperties("##space", 170)) {
        if (install_size_ > 0) {
            cyui::property(T("Space required"));
            ImGui::TextUnformatted(human_size(install_size_).c_str());
        }
        cyui::property(T("Space available"));
        ImGui::TextUnformatted(human_size(free_disk_space(path_from_utf8(dir_.empty() ? "C:\\" : dir_))).c_str());
        cyui::endProperties();
    }
    const std::string err = folder_error();
    if (!err.empty()) {
        cyui::space(6);
        cyui::callout(cyui::Tone::warning, err.c_str());
    } else if (reuses_own_folder()) {
        cyui::space(6);
        cyui::callout(cyui::Tone::info, T("This folder already holds files of this application. It is installed there again; files that are not part of it are kept."));
    } else if (needs_elevation()) {
        cyui::space(6);
        cyui::callout(cyui::Tone::info, T(CYI_OS_TEXT("Installing for all users needs administrator rights: Windows will ask for them when the installation starts.",
                                       "Installing for all users needs administrator rights: the system will ask for them when the installation starts.")));
    }
}

void App::page_components()
{
    cyui::heading(T("Components"), 2);
    cyui::textDim("%s", T("Choose the parts of the application to install."));
    cyui::space(8);
    for (const auto& c : manifest_->components) {
        bool on = std::find(components_.begin(), components_.end(), c.id) != components_.end();
        const std::string label = c.label.get(cfg_.lang).empty() ? c.id : c.label.get(cfg_.lang);
        {
            cyui::ScopedDisabled d(c.required);
            if (ImGui::Checkbox((label + "##" + c.id).c_str(), &on)) {
                std::vector<std::string> next;
                for (const auto& other : manifest_->components) {
                    const bool keep = other.id == c.id ? on
                                                       : std::find(components_.begin(), components_.end(), other.id) != components_.end();
                    if (keep || other.required) next.push_back(other.id);
                }
                components_ = next;
            }
        }
        const std::string desc = c.description.get(cfg_.lang);
        if (!desc.empty()) {
            ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
            cyui::textFaint("%s", desc.c_str());
            ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
        }
        cyui::space(4);
    }
}

void App::page_options()
{
    const auto& m = *manifest_;
    cyui::heading(T("Settings"), 2);
    cyui::textDim("%s", T(CYI_OS_TEXT("You can change them later from Apps & features (Modify).",
                                       "You can change them later by running the setup again (Modify).")));
    cyui::space(8);

    // Pages in manifest order; the undeclared ones ("general", engine options) first.
    std::vector<std::string> pages;
    for (const auto& o : m.options)
        if (!m.find_page(o.page) && std::find(pages.begin(), pages.end(), o.page) == pages.end()) pages.push_back(o.page);
    for (const auto& p : m.option_pages) pages.push_back(p.id);

    const bool modifying = mode_ == Mode::Maintenance;
    for (const auto& page_id : pages) {
        std::vector<const OptionDef*> shown;
        for (const auto& o : m.options)
            if (o.page == page_id && evaluate_condition(o.when, options_.values)) shown.push_back(&o);
        if (shown.empty()) continue;
        const OptionPage* pg    = m.find_page(page_id);
        const std::string title = pg && !pg->title.get(cfg_.lang).empty() ? pg->title.get(cfg_.lang) : T("General");
        if (!cyui::beginSection((title + "###sec_" + page_id).c_str(), !(pg && pg->collapsed))) continue;
        if (pg && !pg->description.get(cfg_.lang).empty()) cyui::textFaint("%s", pg->description.get(cfg_.lang).c_str());
        if (cyui::beginProperties(("##props_" + page_id).c_str(), 210)) {
            for (const auto* o : shown) {
                cyui::ScopedDisabled d(modifying && !o->modifiable);
                option_widget(*o, options_, cfg_.lang);
            }
            cyui::endProperties();
        }
        cyui::endSection();
    }
    options_.errors.clear();
    merge_option_values(m, options_.defaults, options_.values, options_.errors);
    for (const auto& e : options_.errors) cyui::callout(cyui::Tone::warning, e.c_str());
}

void App::page_summary()
{
    const auto& m = *manifest_;
    cyui::heading(mode_ == Mode::Install ? T("Ready to install") : T("Ready to apply the changes"), 2);
    cyui::space(8);
    if (cyui::beginProperties("##summary", 230)) {
        if (mode_ == Mode::Install) {
            cyui::property(T("Version"));
            ImGui::TextUnformatted(cfg_.repo.empty() ? cfg_.version.c_str() : T("latest version (downloaded)"));
            cyui::property(T("Folder"));
            ImGui::TextWrapped("%s", dir_.c_str());
            cyui::property(T("For"));
            ImGui::TextUnformatted(scope_ == Scope::User ? T("Just for me") : T("For all users"));
        }
        if (!m.components.empty()) {
            std::string list;
            for (const auto& id : components_) {
                const auto* c = m.find_component(id);
                list += (list.empty() ? "" : ", ") + (c && !c->label.get(cfg_.lang).empty() ? c->label.get(cfg_.lang) : id);
            }
            cyui::property(T("Components"));
            ImGui::TextWrapped("%s", list.c_str());
        }
        for (const auto& o : m.options) {
            if (!evaluate_condition(o.when, options_.values)) continue;
            const json& v = options_.values[o.id];
            std::string text = v.is_boolean() ? (v.get<bool>() ? T("Yes") : T("No")) : v.is_string() ? v.get<std::string>() : v.dump();
            for (const auto& c : o.choices)
                if (v.is_string() && c.value == v.get<std::string>() && !c.label.get(cfg_.lang).empty()) text = c.label.get(cfg_.lang);
            const std::string label = o.label.get(cfg_.lang).empty() ? o.id : o.label.get(cfg_.lang);
            cyui::property(label.c_str());
            ImGui::TextWrapped("%s", text.c_str());
        }
        std::string missing;
        for (const auto& i : prereqs_)
            if (!i.satisfied() && (i.requirement.required || install_optional_)) missing += (missing.empty() ? "" : ", ") + i.name;
        if (!missing.empty()) {
            cyui::property(T("Also installed"));
            ImGui::TextWrapped("%s", missing.c_str());
        }
        cyui::endProperties();
    }
    if (mode_ == Mode::Install && needs_elevation()) {
        cyui::space(8);
        cyui::callout(cyui::Tone::info, T(CYI_OS_TEXT("Windows will ask for administrator rights, then the installation continues in a new window.",
                                       "The system will ask for administrator rights, then the installation continues in a new window.")));
    }
    if (!elevation_error_.empty()) {
        cyui::space(6);
        cyui::callout(cyui::Tone::error, elevation_error_.c_str());
    }
}

void App::page_progress()
{
    const Snapshot s = runner_.sink().snapshot();
    const auto&    p = cyui::palette();
    const char* what = action_ == Action::Uninstall ? T("Uninstalling") : action_ == Action::Repair ? T("Repairing")
                     : action_ == Action::Update || action_ == Action::Upgrade ? T("Updating")
                     : action_ == Action::Modify ? T("Applying the changes") : T("Installing");
    cyui::heading(what, 2);
    cyui::space(6);
    cyui::textDim("%s", s.current_label.empty() ? T("Starting...") : T(s.current_label.c_str()));
    const float fraction = s.progress_total > 0 ? static_cast<float>(static_cast<double>(s.progress_current) / s.progress_total) : -1.0f;
    std::string overlay;
    if (s.progress_total > 0) overlay = human_size(s.progress_current) + " / " + human_size(s.progress_total);
    cyui::progressBar(fraction, ImVec2(-1, 0), overlay.empty() ? nullptr : overlay.c_str());
    cyui::space(10);

    for (const auto& st : s.steps) {
        if (st.label.empty()) continue;
        ImU32       colour = p.textDim;
        const char* mark   = "-";
        if (st.status == StepStatus::Done) {
            colour = p.success;
            mark   = cyui::iconsAvailable() ? cyui::icon::check : "v";
        } else if (st.status == StepStatus::Failed) {
            colour = p.error;
            mark   = cyui::iconsAvailable() ? cyui::icon::error : "x";
        } else if (st.status == StepStatus::Skipped) {
            colour = p.textFaint;
        } else {
            colour = p.accent;
            mark   = ">";
        }
        cyui::textColoured(colour, "%s", mark);
        ImGui::SameLine();
        ImGui::TextUnformatted(T(st.label.c_str()));
    }
    cyui::space(8);
    if (cyui::beginSection(T("Details"), false)) {
        cyui::ScopedColor bg(ImGuiCol_ChildBg, p.bg0);
        ImGui::BeginChild("##log", ImVec2(0, cyui::dp(120)), ImGuiChildFlags_Borders);
        for (const auto& line : s.log) cyui::textFaint("%s", line.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
        cyui::endSection();
    }
}

void App::page_finish()
{
    const int         code    = result_.value("code", fatal_.empty() ? 0 : 1);
    const std::string message = result_.value("message", fatal_);
    const std::string name    = manifest_ ? manifest_->app.name : "";
    const bool        ok      = code == 0 || code == 101;

    if (code == static_cast<int>(ExitCode::Cancelled)) {
        cyui::heading(T("Cancelled"), 2);
        cyui::space(6);
        cyui::textDim("%s", T("Nothing was changed."));
        return;
    }
    if (!ok) {
        cyui::heading(T("The operation failed"), 2);
        cyui::space(6);
        cyui::callout(cyui::Tone::error, message.c_str());
        cyui::space(6);
        cyui::textDim("%s", T("Everything that was changed has been undone."));
        if (result_.contains("log") && cyui::linkText(T("Open the log"))) open_path(result_["log"].get<std::string>());
        return;
    }
    const char* title = action_ == Action::Uninstall ? T("Uninstalled") : action_ == Action::Repair ? T("Repaired")
                      : action_ == Action::Update || action_ == Action::Upgrade ? T("Updated")
                      : action_ == Action::Modify ? T("Changes applied") : T("Installation complete");
    cyui::heading(title, 2);
    cyui::space(6);
    if (action_ == Action::Install) {
        ImGui::TextWrapped("%s %s", name.c_str(), T("is installed and ready to use."));
        cyui::space(8);
        if (manifest_ && manifest_->install.launch_after_install)
            cyui::toggleSwitch((std::string(T("Start")) + " " + name).c_str(), &launch_after_);
    } else {
        ImGui::TextWrapped("%s", message.c_str());
    }
    if (code == 101 || result_.value("reboot_required", false)) {
        cyui::space(8);
        cyui::callout(cyui::Tone::warning, T(CYI_OS_TEXT("Restart Windows to finish installing the prerequisites.",
                                       "Restart the computer to finish installing the prerequisites.")));
    }
    const auto snap = runner_.sink().snapshot();
    if (!snap.warnings.empty()) {
        cyui::space(8);
        if (cyui::beginSection(T("Warnings"), false)) {
            for (const auto& w : snap.warnings) cyui::textDim("%s", w.c_str());
            cyui::endSection();
        }
    }
}

std::wstring launch_arguments()
{
    std::wstring a = current_arguments();
    for (const wchar_t* internal : {L"--resume-install", L"--after-restart"}) {
        const size_t at = a.find(internal);
        if (at != std::wstring::npos && (at == 0 || a[at - 1] == L' ')) a.resize(at);
    }
    while (!a.empty() && a.back() == L' ') a.pop_back();
    return a;
}

bool restartable_executable()
{
    const fs::path  exe = current_executable();
    std::error_code ec;
    return !exe.empty() && !path_is_within(normalize_path(exe), normalize_path(fs::temp_directory_path(ec)));
}

json App::run_install_task(OperationContext& ctx)
{
    InstallRequest r;
    if (!cfg_.repo.empty()) {
        r.repo    = cfg_.repo;
        r.channel = cfg_.channel;
        r.trusted_manifest = cfg_.manifest_file;   // the policy this online setup was built with
    } else {
        r.manifest_file  = cfg_.manifest_file;
        r.payload        = cfg_.payload;
        r.payload_sha256 = cfg_.payload_sha256;
        r.version        = cfg_.version;
    }
    r.scope                    = scope_;
    r.install_dir              = path_from_utf8(dir_);
    r.options                  = options_.values;
    r.components               = components_;
    r.engine_dir               = cfg_.engine_dir;
    r.install_prereqs          = true;   // the Prerequisites page showed them; Next is the consent
    r.install_optional_prereqs = install_optional_;
    r.prereqs_decided          = true;
    // After a restart the wizard is not shown again: this program starts at the next sign-in with the
    // answers given here and goes straight to the installation (like the elevated copy, --resume-install).
    if (!cfg_.after_restart) {
        const json answers = {{"scope", to_string(scope_)}, {"dir", dir_}, {"options", options_.values}, {"components", components_},
                              {"install_optional", install_optional_}, {"launch_after", launch_after_}, {"after_restart", true}};
        r.resume_after_restart = [answers, scope = scope_, id = manifest_->app.id,
                                  args = cfg_.launch_args]() -> std::optional<std::pair<fs::path, std::wstring>> {
            if (!restartable_executable()) return std::nullopt;
            const fs::path file = state_root(scope) / L"resume" / widen(id) / L"answers.json";
            write_json_atomic(file, answers);
            return std::pair{current_executable(),
                             args + (args.empty() ? L"" : L" ") + L"--resume-install " + quote_argument(file.wstring())};
        };
    }
    return run_install(r, ctx);
}

} // namespace cyi::ui
