// Maintenance: modify, repair, uninstall, and update from a newer setup.

#include "app.hpp"

#include <cyi/error.hpp>
#include <cyi/operations.hpp>
#include <cyi/options.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <cyi/version.hpp>

#include "op_common.hpp"

#include "cyui_include.hpp"

namespace cyi::ui {

void App::init_maintenance()
{
    receipt_ = recover_lost_receipt(cfg_.app_id, cfg_.scope);   // the receipt, rebuilt when it is lost
    if (!receipt_) throw Error(ExitCode::NotInstalled, cfg_.app_id + " is not installed");
    manifest_ = detail::load_installed_manifest(*receipt_);
    manifest_missing_ = !manifest_;
    if (!manifest_ && cfg_.setup) {
        manifest_ = detail::load_repair_manifest(*receipt_, cfg_.manifest_file);
        manifest_recovery_ = manifest_.has_value();
    }
    if (!manifest_) {
        Manifest fallback;
        fallback.app.id = receipt_->app_id;
        fallback.app.name = receipt_->name;
        fallback.app.file_name = receipt_->file_name;
        fallback.app.publisher = receipt_->publisher;
        manifest_ = std::move(fallback);   // display/uninstall only; never invent hooks or a trust policy
    }
    scope_      = receipt_->scope;
    arch_       = receipt_->arch;
    components_ = receipt_->components;
    Variables vars    = detail::base_variables(*manifest_, scope_, receipt_->version, arch_);
    options_.defaults = default_option_values(*manifest_, vars);
    options_.values   = detail::current_options(*manifest_, *receipt_);
    host_.set_title(widen(std::string(T("Maintenance")) + " - " + manifest_->app.name));
    flow_ = {Page::Maintenance};
    if (cfg_.preselect != Action::None) choose_action(cfg_.preselect);
}

void App::choose_action(Action a)
{
    action_ = a;
    std::vector<Page> f = {Page::Maintenance};
    switch (a) {
    case Action::Modify:
        if (!manifest_->components.empty()) f.push_back(Page::Components);
        f.push_back(Page::Options);
        f.push_back(Page::Summary);
        break;
    case Action::Repair:    f.push_back(Page::Repair); break;
    case Action::Uninstall: f.push_back(Page::Uninstall); break;
    case Action::Upgrade:   f.push_back(Page::Upgrade); break;
    default: return;
    }
    f.insert(f.end(), {Page::Progress, Page::Finish});
    set_flow(f, f[1]);
}

void App::page_maintenance()
{
    const auto& r = *receipt_;
    cyui::heading((manifest_->app.name + " " + r.version).c_str(), 2);
    ImGui::PushTextWrapPos(0.0f);
    cyui::textDim("%s %s", T("is installed in"), narrow(r.install_dir.wstring()).c_str());
    ImGui::PopTextWrapPos();
    cyui::space(10);
    if (manifest_missing_)
        cyui::callout(cyui::Tone::warning, manifest_recovery_
            ? T("This setup contains the recorded installation manifest. Choose Repair to restore the missing metadata.")
            : T("Installation metadata is missing or damaged. Standard uninstall remains available and keeps your settings and data; then run the setup again."));

    struct Choice {
        Action      action;
        const char* title;
        const char* text;
    };
    std::vector<Choice> choices;
    const bool newer_setup = cfg_.setup && SemVer::parse(cfg_.version) && *SemVer::parse(cfg_.version) > *SemVer::parse(r.version);
    const bool older_setup = cfg_.setup && !cfg_.payload.empty() && SemVer::parse(cfg_.version) &&
                             *SemVer::parse(cfg_.version) < *SemVer::parse(r.version);
    // Without the manifest copy, a setup that carries its package still updates (its manifest stands in).
    if (newer_setup && r.package_name.empty() && (!manifest_missing_ || !cfg_.payload.empty())) choices.push_back({Action::Upgrade, T("Update"), T("Install the version contained in this setup.")});
    if (!manifest_missing_ && r.package_name.empty()) choices.push_back({Action::Modify, T("Modify"), T("Change the settings or the installed components.")});
    if (!manifest_missing_ || manifest_recovery_) choices.push_back({Action::Repair, T("Repair"), T("Restore missing or damaged files, shortcuts and registrations.")});
    choices.push_back({Action::Uninstall, T("Uninstall"), T("Remove the application from this computer.")});
    if (!manifest_missing_ && older_setup && r.package_name.empty())
        choices.push_back({Action::Upgrade, T("Install this older version"),
                           T("Replace the installed version by the older one contained in this setup.")});

    for (const auto& c : choices) {
        cyui::ScopedID id(static_cast<int>(c.action));
        const cyui::Tone tone = c.action != Action::Upgrade ? cyui::Tone::neutral : newer_setup ? cyui::Tone::accent : cyui::Tone::warning;
        if (cyui::beginCard("##choice", nullptr, 0, tone)) {
            cyui::ScopedFont f(cyui::boldFont());
            ImGui::TextUnformatted(c.title);
        }
        cyui::textDim("%s", c.text);
        const float w = cyui::dp(110);
        cyui::alignRight(w);
        const bool go = c.action == Action::Upgrade && newer_setup ? cyui::primaryButton(T("Choose"), ImVec2(w, 0))
                                                    : cyui::button(T("Choose"), cyui::Variant::secondary, ImVec2(w, 0));
        cyui::endCard();
        if (go) choose_action(c.action);
        cyui::space(4);
    }
    if (cfg_.setup && SemVer::parse(cfg_.version) && *SemVer::parse(cfg_.version) < *SemVer::parse(r.version)) {
        cyui::space(4);
        cyui::callout(cyui::Tone::info, T("The installed version is newer than this setup."));
    }
}

void App::page_repair()
{
    cyui::heading(T("Repair"), 2);
    if (!receipt_->package_name.empty()) {
        repair_full_ = true; repair_reset_config_ = false;
        cyui::callout(cyui::Tone::info, T("The signed GitHub .deb is reinstalled through APT. Personal application data is retained."));
        return;
    }
    cyui::textDim("%s", T("Missing or modified files, shortcuts, registrations and prerequisites are restored."));
    cyui::space(10);
    if (cyui::beginProperties("##repair", 260)) {
        cyui::property(T("Reinstall every file"), T("Not only the damaged ones."));
        cyui::toggleSwitch("##full", &repair_full_);
        cyui::property(T("Reset the settings"), T("Deletes the configuration folder: the application starts like the first time."));
        cyui::toggleSwitch("##reset", &repair_reset_config_);
        cyui::endProperties();
    }
    cyui::space(8);
    const bool local = cfg_.setup && !cfg_.payload.empty() && cfg_.version == receipt_->version;
    cyui::callout(cyui::Tone::info, local ? T("The files come from this setup.")
                                          : T("Damaged files are downloaded again from the publisher's release."));
}

void App::page_uninstall()
{
    const auto& r = *receipt_;
    cyui::heading(T("Uninstall"), 2);
    cyui::space(6);
    if (!r.package_name.empty()) {
        bool purge = uninstall_mode_ == 1;
        cyui::toggleSwitch(T("Also remove package configuration (APT purge)"), &purge);
        uninstall_mode_ = purge ? 1 : 0;
        cyui::callout(cyui::Tone::info, T("APT removes the package. Personal application data is retained."));
        return;
    }
    const char* modes[] = {T("Standard"), T("Complete"), T("Custom")};
    cyui::segmented("##mode", modes, 3, &uninstall_mode_);
    cyui::space(4);
    cyui::textFaint("%s", uninstall_mode_ == 0 ? T("Removes the application and keeps your settings and data.")
                          : uninstall_mode_ == 1 ? T("Removes the application, its settings and its data. Your own files are kept.")
                                                 : T("Choose what to keep."));
    if (uninstall_mode_ == 2) {
        cyui::space(4);
        cyui::toggleSwitch(T("Keep the settings"), &keep_config_);
        cyui::toggleSwitch(T("Keep the data"), &keep_data_);
        cyui::toggleSwitch(T("Also delete my files (projects...)"), &delete_user_files_);
    }
    const bool del_config = uninstall_mode_ == 1 || (uninstall_mode_ == 2 && !keep_config_);
    const bool del_data   = uninstall_mode_ == 1 || (uninstall_mode_ == 2 && !keep_data_);
    const bool del_user   = uninstall_mode_ == 2 && delete_user_files_;

    if (folder_sizes_.empty()) {
        folder_sizes_.push_back({"install", folder_size(r.install_dir)});
        folder_sizes_.push_back({"config", folder_size(r.paths.config)});
        folder_sizes_.push_back({"data", folder_size(r.paths.data)});
        folder_sizes_.push_back({"cache", folder_size(r.paths.cache) + folder_size(r.paths.logs)});
        uint64_t user = 0;
        for (const auto& [p, c] : r.paths.extra)
            if (c == PathCategory::UserFiles) user += folder_size(p);
        folder_sizes_.push_back({"user_files", user});
    }
    cyui::space(10);
    if (ImGui::BeginTable("##folders", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(T("Folder"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(T("Size"), ImGuiTableColumnFlags_WidthFixed, cyui::dp(90));
        ImGui::TableSetupColumn(T("Result"), ImGuiTableColumnFlags_WidthFixed, cyui::dp(100));
        ImGui::TableHeadersRow();
        const auto row = [&](const char* label, const fs::path& path, uint64_t size, bool deleted) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            if (!path.empty()) cyui::textFaint("%s", narrow(path.wstring()).c_str());
            ImGui::TableNextColumn();
            cyui::textDim("%s", human_size(size).c_str());
            ImGui::TableNextColumn();
            cyui::badge(deleted ? T("deleted") : T("kept"), deleted ? cyui::Tone::error : cyui::Tone::success);
        };
        row(T("Program"), r.install_dir, folder_sizes_[0].second, true);
        row(T("Settings"), r.paths.config, folder_sizes_[1].second, del_config);
        row(T("Data"), r.paths.data, folder_sizes_[2].second, del_data);
        row(T("Cache and logs"), r.paths.cache, folder_sizes_[3].second, true);
        bool has_user = false;
        for (const auto& [p, c] : r.paths.extra) has_user |= c == PathCategory::UserFiles;
        if (has_user) row(T("Your files"), {}, folder_sizes_[4].second, del_user);
        ImGui::EndTable();
    }
    cyui::space(6);
    ImGui::PushTextWrapPos(0.0f);
    cyui::textFaint("%s", T("Prerequisites (runtimes...) are never removed: other software may use them."));
    ImGui::PopTextWrapPos();
}

void App::page_upgrade()
{
    cyui::heading(T("Update"), 2);
    cyui::space(6);
    ImGui::TextWrapped("%s %s -> %s", manifest_->app.name.c_str(), receipt_->version.c_str(), cfg_.version.c_str());
    cyui::space(6);
    cyui::textDim("%s", T("Your settings and data are kept. The current version is kept until the next update, to go back if needed."));
    if (SemVer::parse(cfg_.version) && *SemVer::parse(cfg_.version) < *SemVer::parse(receipt_->version)) {
        cyui::space(8);
        cyui::callout(cyui::Tone::warning, T("This setup contains an older version. Settings written by the newer version may not be understood by the older one."));
    }
}

json App::run_modify_task(OperationContext& ctx)
{
    ModifyRequest r;
    r.app_id          = receipt_->app_id;
    r.scope           = receipt_->scope;
    r.options         = options_.values;
    r.components      = components_;
    if (cfg_.setup && !cfg_.payload.empty() && cfg_.version == receipt_->version) {
        r.payload        = cfg_.payload;
        r.payload_sha256 = cfg_.payload_sha256;
    }
    r.install_prereqs = true;
    r.prereqs_decided = true;
    return run_modify(r, ctx);
}

json App::run_repair_task(OperationContext& ctx)
{
    RepairRequest r;
    r.app_id       = receipt_->app_id;
    r.scope        = receipt_->scope;
    r.full         = repair_full_;
    r.reset_config = repair_reset_config_;
    if (cfg_.setup && !cfg_.payload.empty() && cfg_.version == receipt_->version) {
        r.payload = cfg_.payload;
        r.payload_sha256 = cfg_.payload_sha256;
    }
    if (manifest_recovery_) r.manifest_file = cfg_.manifest_file;
    r.engine_dir      = cfg_.engine_dir;
    r.relocation_dir  = cfg_.relocation_dir;
    r.install_prereqs = true;
    r.prereqs_decided = true;
    return run_repair(r, ctx);
}

json App::run_uninstall_task(OperationContext& ctx)
{
    UninstallRequest r;
    r.app_id = receipt_->app_id;
    r.scope  = receipt_->scope;
    if (uninstall_mode_ == 1) {
        r.clean = true;
    } else if (uninstall_mode_ == 2) {
        r.clean = !keep_config_ || !keep_data_;
        if (r.clean && keep_config_) r.keep.insert(PathCategory::Config);
        if (r.clean && keep_data_) r.keep.insert(PathCategory::Data);
        if (delete_user_files_) r.include.insert(PathCategory::UserFiles);
    }
    r.relocation_dir = cfg_.relocation_dir;
    ctx.assume_yes   = true;   // confirmed in the interface
    return run_uninstall(r, ctx);
}

json App::run_upgrade_task(OperationContext& ctx)
{
    // An online setup holds no package: the version it announces comes from the releases, like any update.
    if (cfg_.payload.empty()) {
        UpdateRequest u;
        u.app_id          = receipt_->app_id;
        u.scope           = receipt_->scope;
        u.version         = cfg_.version;
        u.engine_dir      = cfg_.engine_dir;
        u.install_prereqs = true;
        u.prereqs_decided = true;
        return run_update(u, ctx);
    }
    PackageUpdateRequest r;
    r.app_id          = receipt_->app_id;
    r.scope           = receipt_->scope;
    r.manifest_file   = cfg_.manifest_file;
    r.payload_file    = path_from_utf8(cfg_.payload);
    r.version         = cfg_.version;
    r.engine_dir      = cfg_.engine_dir;
    r.install_prereqs = true;
    r.prereqs_decided = true;
    r.allow_downgrade = true;   // only offered as an explicit choice (older setup)
    return run_update_from_package(r, ctx);
}

} // namespace cyi::ui
