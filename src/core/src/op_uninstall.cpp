#include "cyi/operations.hpp"
#include "cyi/debian.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/integration.hpp"
#include "cyi/state.hpp"
#include "cyi/transaction.hpp"
#include "op_common.hpp"

#include "sys.hpp"

#include <algorithm>
#include <set>

namespace cyi {

using json = nlohmann::json;

namespace {

struct CategoryTarget {
    PathCategory category;
    fs::path     path;
};

std::vector<CategoryTarget> category_targets(const Receipt& r)
{
    std::vector<CategoryTarget> out = {
        {PathCategory::Cache, r.paths.cache},
        {PathCategory::Logs, r.paths.logs},
        {PathCategory::Config, r.paths.config},
        {PathCategory::Data, r.paths.data},
    };
    for (const auto& [p, c] : r.paths.extra) out.push_back({c, p});
    return out;
}

// Decides what an uninstallation removes (docs/05-installer.md §5).
bool should_delete(PathCategory c, const UninstallRequest& req)
{
    switch (c) {
    case PathCategory::Install:
    case PathCategory::Cache:
    case PathCategory::Logs:      return true;
    case PathCategory::Config:
    case PathCategory::Data:      return req.clean && !req.keep.count(c);
    case PathCategory::UserFiles: return req.include.count(c) > 0;
    }
    return false;
}

// The deepest protected folder containing `p` (or its volume root): empty parents are removed up to it.
fs::path nearest_protected(const fs::path& p, const ProtectedFolders& pf)
{
    fs::path best = p.root_path();
    for (const auto* list : {&pf.known, &pf.roots, &pf.system})
        for (const auto& k : *list)
            if (path_is_within(p, k) && std::distance(k.begin(), k.end()) > std::distance(best.begin(), best.end()))
                best = k;
    return best;
}

void remove_integrations(const Receipt& r, EventSink& ev)
{
    ev.step("integrate", StepStatus::Start, "Removing shortcuts and registration");
    for (auto it = r.integrations.rbegin(); it != r.integrations.rend(); ++it) {
        try {
            remove_integration(*it, ev);
        } catch (const std::exception& e) {
            ev.log(LogLevel::Warn, describe_integration(*it) + ": " + e.what());
        }
    }
    ev.step("integrate", StepStatus::Done);
}

// Removes the files listed in the receipt, then the engine folder and the empty folders left behind.
// Files that cannot be deleted now (the running engine) are added to `deferred`.
size_t remove_installed_files(const Receipt& r, const UninstallRequest& req, const ProtectedFolders& pf,
                              std::vector<DelayedDelete>& deferred, EventSink& ev)
{
    ev.step("remove_files", StepStatus::Start, "Removing application files");
    std::set<fs::path> dirs;
    for (const auto& f : r.files) {
        const fs::path p = r.install_dir / path_from_utf8(f.path);
        if (!path_is_within(p, r.install_dir)) continue;   // never trust a receipt blindly
        std::string error;
        if (sys::delete_file(p, error)) {
            for (fs::path d = p.parent_path(); path_is_within(d, r.install_dir) && !path_equals(d, r.install_dir);
                 d = d.parent_path())
                dirs.insert(d);
        } else {
            ev.log(LogLevel::Warn, "cannot delete " + path_to_utf8(p) + " (in use?)");
        }
    }

    // Deepest folders first.
    std::vector<fs::path> ordered(dirs.begin(), dirs.end());
    std::sort(ordered.begin(), ordered.end(), [](const fs::path& a, const fs::path& b) {
        return std::distance(a.begin(), a.end()) > std::distance(b.begin(), b.end());
    });
    for (const auto& d : ordered) sys::remove_empty_directory(d);

    // Engine folder: the original engine executable may still be running (it waits for its relocated copy).
    const fs::path           engine = r.install_dir / kEngineFolder;
    std::vector<std::string> errors;
    if (!remove_tree(engine, errors)) deferred.push_back({engine, true});

    size_t          leftovers = 0;
    std::error_code ec;
    if (fs::exists(r.install_dir, ec)) {
        for (auto it = fs::recursive_directory_iterator(r.install_dir, ec); it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            if (path_is_within(it->path(), engine)) continue;
            if (!it->is_directory(ec)) ++leftovers;
        }
        if (leftovers > 0 && (req.clean || r.rebuilt)) {   // a rebuilt record lists no file: the folder is the application
            const DeleteDecision d = check_deletable(r.install_dir, pf, r.identity());
            if (d.allowed) {
                errors.clear();
                remove_tree(r.install_dir, errors);
                for (const auto& e : errors)
                    if (!path_is_within(path_from_utf8(e.substr(0, e.find(": "))), engine)) ev.log(LogLevel::Warn, e);
                leftovers = 0;
            } else {
                ev.log(LogLevel::Warn, "not deleting " + path_to_utf8(r.install_dir) + ": " + d.reason);
            }
        } else if (leftovers > 0) {
            ev.log(LogLevel::Info, std::to_string(leftovers) + " file(s) not installed by the setup were kept in " +
                                       narrow(r.install_dir.wstring()));
        }
        if (!sys::remove_empty_directory(r.install_dir) && fs::exists(r.install_dir, ec))
            deferred.push_back({r.install_dir, false});   // removed later if it becomes empty
    }
    ev.step("remove_files", StepStatus::Done);
    return leftovers;
}

// post_uninstall runs after the files are gone: its program is copied to a temporary folder first.
std::optional<HookDef> stage_post_uninstall_hook(const Manifest& m, const Variables& vars, const Receipt& r,
                                                 fs::path& temp_dir)
{
    const HookDef* hook = m.find_hook("post_uninstall");
    if (!hook) return std::nullopt;
    HookDef        staged = *hook;
    const fs::path file   = vars.resolve_path(hook->run);
    if (path_is_within(file, r.install_dir)) {
        temp_dir = create_unique_directory(fs::temp_directory_path(), L"cyinstall-hook-");
        std::error_code ec;
        fs::copy_file(file, temp_dir / file.filename(), ec);
        staged.run = path_to_utf8(temp_dir / file.filename());
    }
    return staged;
}

} // namespace

json run_uninstall(const UninstallRequest& req, OperationContext& ctx)
{
    if(portable_root())throw Error(ExitCode::InvalidArgs,"portable applications are removed by deleting their folder; back up user data first");
    // What an operation that died left is undone first, then the state is read.
    detail::recover_interrupted(req.app_id, req.scope, ctx.events);
    std::optional<Receipt> found = find_installed(req.app_id, req.scope);
    // The receipt is lost but the application is there (its folder, its Apps & features entry): it is
    // still uninstalled, from a record rebuilt for that purpose.
    if (!found) found = recover_lost_receipt(req.app_id, req.scope);
    if (!found) {
        // Nothing of the application is left but its Apps & features entry, pointing to a folder that
        // is gone: the entry is all there is to remove.
        bool cleared = false;
        for (Scope s : {Scope::User, Scope::Machine}) {
            if (req.scope && *req.scope != s) continue;
            const auto entry = registry_location(s, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + req.app_id);
            if (!registry_key_exists(entry)) continue;
            const auto      where = registry_get_string(entry, "InstallLocation");
            std::error_code gone;
            if (where && !where->empty() && fs::symlink_status(path_from_utf8(*where), gone).type() != fs::file_type::not_found) continue;
            if (s == Scope::Machine && !has_admin_rights_for_machine())
                throw ElevationRequired("removing a machine-wide installation needs administrator rights: run from an elevated prompt");
            delete_registry_key(entry);
            cleared = true;
        }
        if (!cleared) throw Error(ExitCode::NotInstalled, req.app_id + " is not installed");
        return {{"code", 0}, {"status", "ok"}, {"app_id", req.app_id}, {"leftover_registration", true},
                {"message", "the leftover registration of " + req.app_id + " has been removed"}};
    }
    Receipt& r = *found;

    if (r.scope == Scope::Machine && !has_admin_rights_for_machine())
        throw ElevationRequired("removing a machine-wide installation needs administrator rights: run from an elevated prompt");

    // Confirmation.
    if (!ctx.assume_yes) {
        if (ctx.prompt.interactive()) {
            std::string q = "Uninstall " + r.name + " " + r.version + (req.clean ? (r.package_name.empty() ? " and delete its data" : " and purge package configuration") : "") + "?";
            if (!ctx.prompt.confirm(q, false)) throw Error(ExitCode::Cancelled, "uninstallation cancelled");
        } else if (req.clean) {
            throw Error(ExitCode::InvalidArgs, "a clean uninstallation deletes user data: confirm it with --yes");
        }
    }

    if (!r.package_name.empty()) return uninstall_debian_package(r, req.clean, ctx, ctx.events);
    std::optional<OperationLock> lock;
    lock.emplace(r.scope, r.app_id, "uninstall");

    // The state folder is deleted at the end: keep the log in the temporary folder.
    detail::OperationLog oplog(ctx.events, known_folders(r.scope).temp /
                                               widen("CyInstaller_" + r.app_id + "_" + detail::log_file_stamp() +
                                                     "_uninstall.log"));
    EventSink& ev = oplog.events();
    ev.start("uninstall", r.app_id);
    Transaction::recover(r.scope, r.app_id, ev);
    ev.log(LogLevel::Info, r.name + " " + r.version + " (" + std::string(to_string(r.scope)) + ") in " +
                               narrow(r.install_dir.wstring()) + (req.clean ? " - clean" : ""));
    if (r.rebuilt)
        ev.log(LogLevel::Warn, "the installation record was rebuilt and lists no file: the whole folder " +
                                   path_to_utf8(r.install_dir) + " is removed");

    // The manifest copy gives the hooks, the process rules and the legacy leftovers.
    const std::optional<Manifest> m = detail::load_installed_manifest(r);
    if (!m) ev.log(LogLevel::Warn, "manifest copy not found in the installation: hooks are skipped");
    std::optional<Variables> vars;
    if (m) vars = detail::receipt_variables(*m, r);
    detail::HookContext hc = detail::hook_context(r, "uninstall", ctx);
    hc.clean               = req.clean;

    // A rebuilt record does not know the shortcuts and registrations either: they are those the
    // manifest creates (the missing ones are created just to be listed, then all are removed).
    if (r.rebuilt && m && r.integrations.empty()) {
        try {
            Transaction listing(r.scope, r.app_id, "uninstall");
            apply_integrations({*m, *vars, r.options, r.scope, ctx.lang}, r.integrations, listing, ev);
            listing.commit();
        } catch (const std::exception& e) {
            ev.log(LogLevel::Warn, std::string("the shortcuts and registrations of the lost record could not be listed: ") + e.what());
        }
    }

    if (m) detail::run_hook("pre_uninstall", *m, *vars, hc, r.install_dir, ev);
    detail::close_running_app(r, m ? m->processes : ProcessesConfig{}, ctx, ev);

    fs::path               hook_temp;
    std::optional<HookDef> post_hook;
    if (m) post_hook = stage_post_uninstall_hook(*m, *vars, r, hook_temp);

    const ProtectedFolders     pf = protected_folders(r.scope);
    std::vector<DelayedDelete> deferred;
    json                       removed = json::array();
    json                       kept    = json::array();

    remove_integrations(r, ev);
    const size_t leftovers = remove_installed_files(r, req, pf, deferred, ev);
    removed.push_back({{"category", "install"}, {"path", path_to_utf8(r.install_dir)}, {"complete", leftovers == 0}});

    // The previous version kept for rollback.
    if (const fs::path previous = previous_version_dir(r.install_dir); fs::exists(previous)) {
        const DeleteDecision d = check_deletable(previous, pf, r.identity());
        std::vector<std::string> errors;
        if (d.allowed && !remove_tree(previous, errors)) deferred.push_back({previous, true});
        if (!d.allowed) ev.log(LogLevel::Warn, "not deleting " + path_to_utf8(previous) + ": " + d.reason);
    }

    // Application folders.
    ev.step("remove_data", StepStatus::Start, "Removing application data");
    // What is kept wins over what is deleted: a cache or log folder that is, or contains, a folder to
    // keep (configuration and data in one folder, for instance) is left alone.
    std::vector<fs::path> kept_paths;
    for (const auto& t : category_targets(r))
        if (!t.path.empty() && !should_delete(t.category, req)) kept_paths.push_back(normalize_path(t.path));
    std::set<std::string> handled;   // the same folder may be declared twice
    for (const auto& t : category_targets(r)) {
        if (t.path.empty()) continue;
        const fs::path normalized = normalize_path(t.path);
        const bool     deletes    = should_delete(t.category, req);
        const auto     holds_kept = std::find_if(kept_paths.begin(), kept_paths.end(),
                                                 [&](const fs::path& k) { return path_is_within(k, normalized); });
        if (deletes && holds_kept != kept_paths.end()) {
            ev.log(LogLevel::Warn, "not deleting " + path_to_utf8(t.path) + ": it holds " + path_to_utf8(*holds_kept) + ", which is kept");
            continue;
        }
        if (!handled.insert(to_lower_ascii(path_to_utf8(normalized))).second) continue;
        std::error_code ec;
        if (!fs::exists(t.path, ec)) continue;
        const json item = {{"category", to_string(t.category)}, {"path", path_to_utf8(t.path)}};
        if (!deletes) {
            kept.push_back(item);
            continue;
        }
        const DeleteDecision d = check_deletable(t.path, pf, r.identity());
        if (!d.allowed) {
            ev.log(LogLevel::Warn, "not deleting " + path_to_utf8(t.path) + ": " + d.reason);
            kept.push_back(item);
            continue;
        }
        std::vector<std::string> errors;
        remove_tree(t.path, errors);
        for (const auto& e : errors) ev.log(LogLevel::Warn, e);
        remove_empty_dirs_upwards(t.path.parent_path(), nearest_protected(t.path, pf));   // e.g. empty publisher folder
        removed.push_back(item);
        ev.log(LogLevel::Debug, "deleted " + path_to_utf8(t.path));
    }
    for (const auto& d : r.created_dirs) {
        std::error_code ec;
        if (fs::exists(d, ec) && is_directory_empty(d)) sys::remove_empty_directory(d);
    }
    if (req.clean && m && !m->legacy.empty()) detail::clean_legacy_leftovers(*m, *vars, pf, r.identity(), ev);
    ev.step("remove_data", StepStatus::Done);

    if (post_hook) {
        try {
            detail::run_hook_def("post_uninstall", *post_hook, *vars, hc, fs::temp_directory_path(), ev);
        } catch (const Error& e) {
            ev.log(LogLevel::Warn, e.what());   // nothing left to roll back
        }
        if (!hook_temp.empty()) deferred.push_back({hook_temp, true});
    }

    // Local state: settings.json survives a standard uninstallation (docs/05-installer.md §5).
    // Removing program files is not a successful uninstall while its registration survives.
    // Keep the operation lock until the authoritative receipt has actually been removed.
    const auto registration = registry_location(r.scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + r.app_id);
    try {
        delete_registry_key(registration);   // its own entry, whether or not the record still listed it
    } catch (const std::exception& e) {
        ev.log(LogLevel::Warn, e.what());
    }
    if (registry_key_exists(registration))
        throw Error(ExitCode::Error, "application files were removed, but the uninstall registration could not be cleared");
    std::error_code receipt_error;
    const auto record = receipt_path(r.scope, r.app_id);
    fs::remove(record, receipt_error);
    if (receipt_error || fs::exists(record))
        throw Error(ExitCode::Error, "application files were removed, but the installation record could not be cleared");
    const bool      keep_settings = !req.clean || !req.keep.empty();
    std::error_code ec;
    // The folder is still there (files the setup did not install, or one it could not delete): it is
    // remembered as the former folder of this application, so that its setup installs there again
    // instead of refusing a folder that is not empty.
    const bool folder_left = fs::exists(r.install_dir, ec) && !is_directory_empty(r.install_dir);
    // The per-user part (machine-wide installations) is that of the user who uninstalls.
    std::vector<fs::path> states = {app_state_dir(r.scope, r.app_id)};
    if (app_user_state_dir(r.scope, r.app_id) != states.front()) states.push_back(app_user_state_dir(r.scope, r.app_id));
    for (const fs::path& state : states) {
        if (!fs::exists(state, ec)) continue;
        std::vector<std::string> errors;
        for (const auto& entry : fs::directory_iterator(state, ec)) {
            const auto name = entry.path().filename().wstring();
            if (iequals(name, L"lock") || (keep_settings && iequals(name, L"settings.json"))) continue;
            if (iequals(name, detail::kFormerInstallFile)) continue;   // rewritten or removed just below
            remove_tree(entry.path(), errors);
        }
        for (const auto& e : errors) ev.log(LogLevel::Warn, e);
    }
    try {
        if (folder_left) detail::remember_former_folder(r);
        else detail::forget_former_folder(r.scope, r.app_id);
    } catch (const std::exception& e) {
        ev.log(LogLevel::Warn, std::string("the folder left behind was not recorded: ") + e.what());
    }
    lock.reset();
    for (const auto& state : states) sys::remove_empty_directory(state);   // never remove a new install's files

    if (!req.relocation_dir.empty()) deferred.push_back({req.relocation_dir, true});
    schedule_delayed_delete(deferred);

    const std::string message = r.name + " has been uninstalled" +
                                (kept.empty() ? std::string() : " (" + std::to_string(kept.size()) + " folder(s) kept)");
    return {{"code", 0},
            {"status", "ok"},
            {"app_id", r.app_id},
            {"version", r.version},
            {"clean", req.clean},
            {"removed", removed},
            {"kept", kept},
            {"log", path_to_utf8(oplog.path())},
            {"message", message}};
}

} // namespace cyi
