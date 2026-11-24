// verify, repair and modify (docs/05-installer.md §6-8).

#include "cyi/operations.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/glob.hpp"
#include "cyi/integration.hpp"
#include "cyi/options.hpp"
#include "cyi/prereq.hpp"
#include "cyi/sha256.hpp"
#include "cyi/state.hpp"
#include "cyi/transaction.hpp"
#include "op_common.hpp"

#include <windows.h>

#include <algorithm>
#include <map>
#include <set>

namespace cyi {

using json = nlohmann::json;

namespace {

struct VerifyReport {
    std::vector<std::string> missing;
    std::vector<std::string> modified;
    std::vector<std::string> extra;
    std::vector<json>        integrations_missing;
    bool                     engine_missing = false;
    std::vector<std::string> prerequisites_missing;   // required ones only

    bool ok() const
    {
        return missing.empty() && modified.empty() && integrations_missing.empty() && !engine_missing &&
               prerequisites_missing.empty();
    }

    json to_json() const
    {
        json integ = json::array();
        for (const auto& i : integrations_missing) integ.push_back(describe_integration(i));
        return {{"missing", missing},           {"modified", modified},        {"extra", extra},
                {"integrations_missing", integ}, {"engine_missing", engine_missing},
                {"prerequisites_missing", prerequisites_missing}};
    }
};

bool is_mutable(const Manifest* m, std::string_view path) { return m && glob_match_any(m->mutable_files, path); }

VerifyReport verify_installation(const Receipt& r, const Manifest* m, EventSink& ev)
{
    VerifyReport          report;
    std::set<std::string> known;
    ev.step("verify", StepStatus::Start, "Checking installed files");
    size_t done = 0;
    for (const auto& f : r.files) {
        known.insert(to_lower_ascii(f.path));
        ev.progress("verify", ++done, r.files.size());
        if (is_mutable(m, f.path)) continue;
        const fs::path  p = r.install_dir / path_from_utf8(f.path);
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) {
            report.missing.push_back(f.path);
        } else if (fs::file_size(p, ec) != f.size || !iequals(sha256_file(p), f.sha256)) {
            report.modified.push_back(f.path);
        }
    }
    ev.step("verify", StepStatus::Done);

    const fs::path  engine = r.install_dir / kEngineFolder;
    std::error_code ec;
    if (fs::is_directory(r.install_dir, ec)) {
        for (auto it = fs::recursive_directory_iterator(r.install_dir, ec); it != fs::recursive_directory_iterator();
             it.increment(ec)) {
            if (path_is_within(it->path(), engine) || it->is_directory(ec)) continue;
            const std::string rel = path_to_utf8(fs::relative(it->path(), r.install_dir));
            if (!known.count(to_lower_ascii(rel)) && !is_mutable(m, rel)) report.extra.push_back(rel);
        }
    }
    for (const wchar_t* name : {L"cyinstall.exe", L"cyinstaller.json", L"app-install.json"})
        if (!fs::exists(engine / name, ec)) report.engine_missing = true;

    for (const auto& i : r.integrations)
        if (!integration_present(i)) report.integrations_missing.push_back(i);

    if (m) {
        try {
            for (const auto& p : evaluate_prerequisites(*m, r.options, r.arch))
                if (!p.satisfied() && p.requirement.required) report.prerequisites_missing.push_back(p.name);
        } catch (const Error& e) {
            ev.log(LogLevel::Warn, std::string("prerequisites not checked: ") + e.what());
        }
    }
    return report;
}

using detail::integration_key;
using detail::save_receipt_tx;
using detail::sibling;

// Extracts `wanted` (lowercase relative paths) and moves them into the installation.
std::vector<ExtractedFile> install_files_from(const fs::path& payload, const Receipt& r, const std::set<std::string>& wanted,
                                              Transaction& tx, OperationContext& ctx, EventSink& ev)
{
    const fs::path staging = sibling(r.install_dir, L".cy-staging");
    std::vector<std::string> errors;
    remove_tree(staging, errors);
    tx.undo_remove_tree(staging);

    ev.step("extract", StepStatus::Start, "Extracting files");
    auto files = extract_archive(
        payload, staging,
        [&](uint64_t cur, uint64_t tot) {
            ev.progress("extract", cur, tot);
            return !ctx.cancel.cancelled();
        },
        [&](const std::string& path) { return wanted.count(to_lower_ascii(path)) > 0; });
    ev.step("extract", StepStatus::Done);
    return files;
}

void place_files(const Receipt& r, const std::vector<ExtractedFile>& files, Transaction& tx)
{
    const fs::path staging = sibling(r.install_dir, L".cy-staging");
    const fs::path backup  = sibling(r.install_dir, L".cy-backup");
    for (const auto& f : files) {
        const fs::path target = r.install_dir / path_from_utf8(f.path);
        tx.backup_and_remove(target, backup);
        fs::create_directories(target.parent_path());
        move_path(staging / path_from_utf8(f.path), target);
        tx.undo_delete_file(target);
    }
    std::vector<std::string> errors;
    remove_tree(staging, errors);
}

using detail::current_options;
using detail::open_installation;
using detail::Opened;
using detail::schedule_leftover_backups;

} // namespace

// --- verify -----------------------------------------------------------------------------------

json run_verify(const VerifyRequest& req, OperationContext& ctx)
{
    auto r = find_installed(req.app_id, req.scope);
    if (!r) throw Error(ExitCode::NotInstalled, req.app_id + " is not installed");
    EventSink& ev = ctx.events;
    ev.start("verify", r->app_id);

    const auto         m      = detail::load_installed_manifest(*r);
    const VerifyReport report = verify_installation(*r, m ? &*m : nullptr, ev);
    for (const auto& f : report.missing) ev.log(LogLevel::Warn, "missing: " + f);
    for (const auto& f : report.modified) ev.log(LogLevel::Warn, "modified: " + f);
    for (const auto& i : report.integrations_missing) ev.log(LogLevel::Warn, "missing: " + describe_integration(i));
    if (report.engine_missing) ev.log(LogLevel::Warn, "the engine copy (_cyinstall) is incomplete");
    for (const auto& p : report.prerequisites_missing) ev.log(LogLevel::Warn, "missing prerequisite: " + p);
    for (const auto& f : report.extra) ev.log(LogLevel::Debug, "not installed by the setup: " + f);

    json result = report.to_json();
    result["app_id"]  = r->app_id;
    result["version"] = r->version;
    if (report.ok()) {
        result["code"]    = 0;
        result["status"]  = "ok";
        result["message"] = r->name + " " + r->version + ": installation OK";
    } else {
        const size_t n    = report.missing.size() + report.modified.size() + report.integrations_missing.size() +
                         (report.engine_missing ? 1 : 0) + report.prerequisites_missing.size();
        result["code"]    = static_cast<int>(ExitCode::VerifyFailed);
        result["status"]  = "problems";
        result["error"]   = exit_code_name(ExitCode::VerifyFailed);
        result["message"] = r->name + " " + r->version + ": " + std::to_string(n) + " problem(s) found, run repair";
    }
    return result;
}

// --- repair -----------------------------------------------------------------------------------

json run_repair(const RepairRequest& req, OperationContext& ctx)
{
    Opened           o = open_installation(req.app_id, req.scope);
    Receipt&         r = o.receipt;
    const Manifest&  m = o.manifest;

    OperationLock        lock(r.scope, r.app_id, "repair");
    detail::OperationLog oplog(ctx.events, detail::operation_log_path(r.scope, r.app_id, "repair"));
    EventSink&           ev = oplog.events();
    ev.start("repair", r.app_id);
    Transaction::recover(r.scope, r.app_id, ev);

    const VerifyReport report = verify_installation(r, &m, ev);

    // Options.
    const Variables base     = detail::base_variables(m, r.scope, r.version, r.arch);
    const json      defaults = default_option_values(m, base);
    json            options  = req.reset_options ? defaults : current_options(m, r);
    if (req.ask && ctx.prompt.interactive())
        options = detail::validated_options(m, defaults, ctx.prompt.ask_options(m, options, true, ctx.lang));
    r.options = options;

    // Files to restore.
    std::vector<const ReceiptFile*> to_restore;
    for (const auto& f : r.files) {
        if (is_mutable(&m, f.path)) continue;
        const bool broken = std::find(report.missing.begin(), report.missing.end(), f.path) != report.missing.end() ||
                            std::find(report.modified.begin(), report.modified.end(), f.path) != report.modified.end();
        if (req.full || broken) to_restore.push_back(&f);
    }

    // Missing prerequisites are installed again (outside the transaction: never rolled back).
    bool reboot_required = false;
    if (!report.prerequisites_missing.empty() || req.install_prereqs) {
        const PrereqOutcome out =
            ensure_prerequisites(m, r.options, r.arch, {req.install_prereqs, req.install_optional_prereqs, req.prereqs_decided}, ctx, ev);
        r.prerequisites = out.records;
        reboot_required = out.reboot_required;
    }

    Transaction tx(r.scope, r.app_id, "repair");
    try {
        detail::HookContext hc = detail::hook_context(r, "repair", ctx);
        if (!to_restore.empty() || req.reset_config) detail::close_running_app(r, m.processes, ctx, ev);

        if (!to_restore.empty()) {
            // The package of the installed version; every restored file must match the receipt.
            const bool        remote   = req.payload.empty() || req.payload.rfind("http", 0) == 0;
            const std::string expected = !req.payload_sha256.empty() ? req.payload_sha256 : remote ? r.payload.sha256 : "";
            const fs::path    payload  = detail::obtain_payload({req.payload, expected}, m, r.scope, r.version, r.arch, ctx, ev);

            std::set<std::string> wanted;
            for (const auto* f : to_restore) wanted.insert(to_lower_ascii(f->path));
            const auto extracted = install_files_from(payload, r, wanted, tx, ctx, ev);

            std::map<std::string, const ExtractedFile*> by_path;
            for (const auto& e : extracted) by_path[to_lower_ascii(e.path)] = &e;
            for (const auto* f : to_restore) {
                const auto it = by_path.find(to_lower_ascii(f->path));
                if (it == by_path.end())
                    throw Error(ExitCode::IntegrityFailed, "the package does not contain " + f->path + ": wrong version?");
                if (!iequals(it->second->sha256, f->sha256))
                    throw Error(ExitCode::IntegrityFailed, f->path + " in the package does not match the installed version " + r.version);
            }
            ev.step("apply", StepStatus::Start, "Restoring " + std::to_string(to_restore.size()) + " file(s)");
            place_files(r, extracted, tx);
            ev.step("apply", StepStatus::Done);
        }

        if (req.reset_config) {
            std::error_code ec;
            if (fs::exists(r.paths.config, ec)) {
                tx.backup_and_remove(r.paths.config, sibling(r.paths.config, L".cy-backup"));
                ev.log(LogLevel::Info, "configuration reset: " + path_to_utf8(r.paths.config));
            }
        }

        if (report.engine_missing || req.full) {
            const fs::path manifest_copy = r.install_dir / kEngineFolder / L"cyinstaller.json";
            detail::copy_engine(req.engine_dir.empty() ? current_executable().parent_path() : req.engine_dir,
                                manifest_copy, r.install_dir / kEngineFolder, tx);
        }

        // Integrations are re-applied as a whole: existing ones are left untouched.
        const Variables vars = detail::receipt_variables(m, r);
        detail::create_option_folders(m, r.options, r, tx);
        ev.step("integrate", StepStatus::Start, "Restoring shortcuts and registration");
        std::vector<json> records;
        apply_integrations({m, vars, r.options, r.scope, ctx.lang}, records, tx, ev);
        records.push_back(detail::register_uninstall_entry(m, r, tx));
        r.integrations = std::move(records);
        ev.step("integrate", StepStatus::Done);

        r.updated_at = utc_now_iso8601();
        detail::write_app_install_json(r, tx);
        save_receipt_tx(r, tx);

        hc = detail::hook_context(r, "repair", ctx);
        detail::run_hook("post_repair", m, vars, hc, r.install_dir, ev);
        tx.commit();
    } catch (const Error& e) {
        ev.log(LogLevel::Error, e.what());
        ev.log(LogLevel::Info, "rolling back changes");
        if (!tx.rollback(ev)) throw Error(ExitCode::RollbackFailed, std::string(e.what()) + " (rollback incomplete)");
        throw;
    } catch (const std::exception& e) {
        ev.log(LogLevel::Error, e.what());
        tx.rollback(ev);
        throw Error(ExitCode::Error, e.what());
    }
    schedule_leftover_backups(r);

    json restored = json::array();
    for (const auto* f : to_restore) restored.push_back(f->path);
    const std::string message =
        r.name + " " + r.version + " repaired" +
        (to_restore.empty() ? std::string(" (no file needed restoring)") : " (" + std::to_string(to_restore.size()) + " file(s) restored)");
    return {{"code", reboot_required ? static_cast<int>(ExitCode::SuccessRebootRequired) : 0},
            {"status", "ok"},
            {"reboot_required", reboot_required},
            {"app_id", r.app_id},
            {"version", r.version},
            {"restored", restored},
            {"integrations_restored", report.integrations_missing.size()},
            {"config_reset", req.reset_config},
            {"log", path_to_utf8(oplog.path())},
            {"message", message}};
}

// --- modify -----------------------------------------------------------------------------------

json run_modify(const ModifyRequest& req, OperationContext& ctx)
{
    Opened          o = open_installation(req.app_id, req.scope);
    const Receipt&  r = o.receipt;
    const Manifest& m = o.manifest;

    // New option values and component selection.
    const json current  = current_options(m, r);
    json       options  = detail::validated_options(m, current, req.options);
    if (req.ask && ctx.prompt.interactive())
        options = detail::validated_options(m, current, ctx.prompt.ask_options(m, options, req.ask_all, ctx.lang));
    for (const auto& o2 : m.options)
        if (!o2.modifiable && options.value(o2.id, json()) != current.value(o2.id, json()))
            throw Error(ExitCode::InvalidArgs, "option \"" + o2.id + "\" cannot be changed after installation");

    std::vector<std::string> components = detail::select_components(m, req.components, &r.components);
    if (req.ask && ctx.prompt.interactive() && !m.components.empty())
        components = detail::select_components(m, ctx.prompt.ask_components(m, components, ctx.lang), &r.components);

    std::vector<std::string> added, removed;
    for (const auto& c : components)
        if (std::find(r.components.begin(), r.components.end(), c) == r.components.end()) added.push_back(c);
    for (const auto& c : r.components)
        if (std::find(components.begin(), components.end(), c) == components.end()) removed.push_back(c);

    json changed = json::array();
    for (const auto& [k, v] : options.items())
        if (current.value(k, json()) != v || !r.options.contains(k)) changed.push_back(k);
    if (added.empty() && removed.empty() && changed.empty())
        return {{"code", 0}, {"status", "ok"}, {"app_id", r.app_id}, {"changed", json::array()},
                {"message", "nothing to change"}};

    OperationLock        lock(r.scope, r.app_id, "modify");
    detail::OperationLog oplog(ctx.events, detail::operation_log_path(r.scope, r.app_id, "modify"));
    EventSink&           ev = oplog.events();
    ev.start("modify", r.app_id);
    Transaction::recover(r.scope, r.app_id, ev);

    Receipt nr    = r;
    nr.options    = options;
    nr.components = components;

    // New options may enable prerequisites ("when").
    const PrereqOutcome prereqs =
        ensure_prerequisites(m, nr.options, nr.arch, {req.install_prereqs, req.install_optional_prereqs, req.prereqs_decided}, ctx, ev);
    if (!m.prerequisites.empty()) nr.prerequisites = prereqs.records;

    Transaction tx(r.scope, r.app_id, "modify");
    try {
        if (!added.empty() || !removed.empty()) detail::close_running_app(r, m.processes, ctx, ev);

        // Components removed: their files are moved to the backup, then forgotten.
        if (!removed.empty()) {
            ev.step("remove_files", StepStatus::Start, "Removing components");
            const fs::path           backup = sibling(r.install_dir, L".cy-backup");
            std::vector<ReceiptFile> kept;
            std::set<fs::path>       dirs;
            for (const auto& f : nr.files) {
                if (std::find(removed.begin(), removed.end(), f.component) == removed.end()) {
                    kept.push_back(f);
                    continue;
                }
                const fs::path target = r.install_dir / path_from_utf8(f.path);
                tx.backup_and_remove(target, backup);
                dirs.insert(target.parent_path());
            }
            nr.files = std::move(kept);
            for (const auto& d : dirs) remove_empty_dirs_upwards(d, r.install_dir);
            ev.step("remove_files", StepStatus::Done);
        }

        // Components added: extracted from the package of the installed version.
        if (!added.empty()) {
            std::string expected = req.payload_sha256.empty() ? r.payload.sha256 : req.payload_sha256;
            const fs::path payload = detail::obtain_payload({req.payload, expected}, m, r.scope, r.version, r.arch, ctx, ev);
            std::set<std::string> wanted;
            for (const auto& e : list_archive(payload)) {
                if (e.is_dir || !detail::file_selected(m, e.path, components)) continue;
                const std::string c = detail::component_of(m, e.path);
                if (std::find(added.begin(), added.end(), c) != added.end()) wanted.insert(to_lower_ascii(e.path));
            }
            const auto extracted = install_files_from(payload, nr, wanted, tx, ctx, ev);
            ev.step("apply", StepStatus::Start, "Installing components");
            place_files(nr, extracted, tx);
            for (const auto& f : extracted) nr.files.push_back({f.path, f.sha256, f.size, detail::component_of(m, f.path)});
            ev.step("apply", StepStatus::Done);
        }

        // Integrations for the new options; those that no longer apply are removed.
        const Variables vars = detail::receipt_variables(m, nr);
        detail::create_option_folders(m, nr.options, nr, tx);
        ev.step("integrate", StepStatus::Start, "Updating shortcuts and registration");
        std::vector<json> records;
        apply_integrations({m, vars, nr.options, nr.scope, ctx.lang}, records, tx, ev);
        records.push_back(detail::register_uninstall_entry(m, nr, tx));
        std::set<std::string> keep;
        for (const auto& rec : records) keep.insert(integration_key(rec));
        for (auto it = r.integrations.rbegin(); it != r.integrations.rend(); ++it) {
            if (keep.count(integration_key(*it))) continue;
            remove_integration_undoable(*it, tx, app_state_dir(r.scope, r.app_id) / L"integrations.cy-backup", ev);
            ev.log(LogLevel::Info, "removed " + describe_integration(*it));
        }
        nr.integrations = std::move(records);
        ev.step("integrate", StepStatus::Done);

        nr.updated_at = utc_now_iso8601();
        detail::write_app_install_json(nr, tx);
        save_receipt_tx(nr, tx);

        const detail::HookContext hc = detail::hook_context(nr, "modify", ctx);
        detail::run_hook("post_modify", m, vars, hc, nr.install_dir, ev);
        tx.commit();
    } catch (const Error& e) {
        ev.log(LogLevel::Error, e.what());
        ev.log(LogLevel::Info, "rolling back changes");
        if (!tx.rollback(ev)) throw Error(ExitCode::RollbackFailed, std::string(e.what()) + " (rollback incomplete)");
        throw;
    } catch (const std::exception& e) {
        ev.log(LogLevel::Error, e.what());
        tx.rollback(ev);
        throw Error(ExitCode::Error, e.what());
    }
    schedule_leftover_backups(nr);

    return {{"code", 0},
            {"status", "ok"},
            {"app_id", r.app_id},
            {"changed", changed},
            {"components_added", added},
            {"components_removed", removed},
            {"options", nr.options},
            {"log", path_to_utf8(oplog.path())},
            {"message", r.name + " has been modified"}};
}

// --- option documents -------------------------------------------------------------------------

json option_defaults_document(const Manifest& m, Scope scope)
{
    const Variables vars = detail::base_variables(m, scope, "0.0.0", windows_arch());
    return {{"schema_version", 1},
            {"app_id", m.app.id},
            {"options", default_option_values(m, vars)},
            {"components", detail::select_components(m, std::nullopt, nullptr)}};
}

json option_schema_document(const Manifest& m, const std::string& lang)
{
    json pages = json::array();
    for (const auto& p : m.option_pages)
        pages.push_back({{"id", p.id}, {"title", p.title.get(lang)}, {"description", p.description.get(lang)},
                         {"collapsed", p.collapsed}});
    json options = json::array();
    for (const auto& o : m.options) {
        json j = {{"id", o.id},           {"type", to_string(o.type)},   {"label", o.label.get(lang)},
                  {"description", o.description.get(lang)},              {"default", o.default_value},
                  {"page", o.page},       {"required", o.required},      {"modifiable", o.modifiable},
                  {"builtin", o.builtin}, {"when", o.when}};
        if (!o.choices.empty()) {
            json choices = json::array();
            for (const auto& c : o.choices) choices.push_back({{"value", c.value}, {"label", c.label.get(lang)}});
            j["choices"] = choices;
        }
        if (o.min) j["min"] = *o.min;
        if (o.max) j["max"] = *o.max;
        if (o.min_length) j["min_length"] = *o.min_length;
        if (o.max_length) j["max_length"] = *o.max_length;
        if (!o.pattern.empty()) j["pattern"] = o.pattern;
        if (o.type == OptionType::Path) {
            j["path_kind"] = o.path_kind;
            j["create"]    = o.create;
        }
        options.push_back(std::move(j));
    }
    json components = json::array();
    for (const auto& c : m.components)
        components.push_back({{"id", c.id}, {"label", c.label.get(lang)}, {"description", c.description.get(lang)},
                              {"required", c.required}, {"default", c.default_selected}});
    return {{"schema_version", 1}, {"app_id", m.app.id}, {"pages", pages}, {"options", options}, {"components", components}};
}

} // namespace cyi
