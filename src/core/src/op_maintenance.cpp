#include "cyi/security.hpp"
// verify, repair and modify (docs/05-installer.md §6-8).

#include "cyi/operations.hpp"
#include "cyi/debian.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/glob.hpp"
#include "cyi/integration.hpp"
#include "cyi/options.hpp"
#include "cyi/platform.hpp"
#include "cyi/prereq.hpp"
#include "cyi/releases.hpp"
#include "cyi/signing.hpp"
#include "cyi/sha256.hpp"
#include "cyi/state.hpp"
#include "cyi/transaction.hpp"
#include "cyi/update.hpp"
#include "cyi/version.hpp"
#include "op_common.hpp"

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

// For what is looked at before any operation starts: nothing is reported.
struct QuietSink final : EventSink {
    void start(std::string_view, std::string_view) override {}
    void step(std::string_view, StepStatus, std::string_view) override {}
    void progress(std::string_view, uint64_t, uint64_t) override {}
    void log(LogLevel, std::string_view) override {}
    void result(const json&) override {}
};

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
    for (const fs::path& name : {fs::path(exe_name("cyinstall")), fs::path("cyinstaller.json"), fs::path("app-install.json")})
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
    const VerifyReport report = verify_installation(*r, r->package_name.empty() && m ? &*m : nullptr, ev);
    for (const auto& f : report.missing) ev.log(LogLevel::Warn, "missing: " + f);
    for (const auto& f : report.modified) ev.log(LogLevel::Warn, "modified: " + f);
    for (const auto& i : report.integrations_missing) ev.log(LogLevel::Warn, "missing: " + describe_integration(i));
    if (report.engine_missing) ev.log(LogLevel::Warn, "the engine copy (_cyinstall) is incomplete");
    for (const auto& p : report.prerequisites_missing) ev.log(LogLevel::Warn, "missing prerequisite: " + p);
    for (const auto& f : report.extra) ev.log(LogLevel::Debug, "not installed by the setup: " + f);

    // A receipt rebuilt after a loss lists no file yet: nothing was really checked.
    if (r->rebuilt) ev.log(LogLevel::Warn, "the installation record was rebuilt and lists no file yet: run repair to complete it");

    json result = report.to_json();
    result["app_id"]  = r->app_id;
    result["version"] = r->version;
    result["receipt_rebuilt"] = r->rebuilt;
    if (report.ok() && !r->rebuilt) {
        result["code"]    = 0;
        result["status"]  = "ok";
        result["message"] = r->name + " " + r->version + ": installation OK";
    } else {
        const size_t n    = report.missing.size() + report.modified.size() + report.integrations_missing.size() +
                         (report.engine_missing ? 1 : 0) + report.prerequisites_missing.size() + (r->rebuilt ? 1 : 0);
        result["code"]    = static_cast<int>(ExitCode::VerifyFailed);
        result["status"]  = "problems";
        result["error"]   = exit_code_name(ExitCode::VerifyFailed);
        result["message"] = r->name + " " + r->version + ": " + std::to_string(n) + " problem(s) found, run repair";
    }
    return result;
}

// --- repair -----------------------------------------------------------------------------------

namespace {

// The installation folder of an application whose receipt is lost: --dir, or the Apps & features entry.
std::optional<std::pair<fs::path, json>> find_orphan_installation(const RepairRequest& req)
{
    std::vector<fs::path> dirs;
    if (!req.install_dir.empty()) dirs.push_back(fs::absolute(req.install_dir));
    for (Scope s : {Scope::User, Scope::Machine}) {
        if (req.scope && *req.scope != s) continue;
        const auto loc = registry_location(s, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + req.app_id);
        if (auto p = registry_get_string(loc, "InstallLocation"); p && !p->empty()) dirs.push_back(path_from_utf8(*p));
    }
    for (const auto& dir : dirs) {
        const fs::path info = dir / kEngineFolder / L"app-install.json";
        std::error_code ec;
        if (!fs::exists(info, ec)) continue;
        try {
            json j = read_json_file(info);
            if (j.value("app_id", "") == req.app_id) return std::pair{dir, j};
        } catch (const std::exception&) {
        }
    }
    return std::nullopt;
}

// The package of the installed version as its release describes it (name, SHA-256, size), from the
// update.json of that release, verified with the publisher key of the receipt. For a receipt that
// does not know its package (rebuilt): what a repair downloads is then verified.
void release_payload_of(Receipt& r)
{
    const fs::path tmp = create_unique_directory(fs::temp_directory_path(), L"cyinstall-rebuild-");
    struct Cleanup {
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> e;
            remove_tree(dir, e);
        }
    } cleanup{tmp};
    auto src = make_release_source(r.github);
    src->fetch("v" + r.version, "update.json", tmp / L"update.json", {});
    fetch_release_proofs(*src, "v" + r.version, tmp, installed_signing_policy(r));
    const auto um = verify_installed_release(tmp / "update.json", r);
    if (um.version.to_string() != r.version) throw Error(ExitCode::IntegrityFailed, "the repair release has the wrong version");
    if (const AssetRef* a = um.asset(os_name() + "-" + r.arch, "payload")) r.payload = {a->file, a->sha256, a->size};
}

// A lost receipt (state folder deleted, profile reset...) is rebuilt from what the installation folder
// still holds: _cyinstall/app-install.json (version, scope, options, folders) and the manifest copy.
// Its file list stays empty: the repair then restores every file of the package of that version.
// What is left to describe an installation that has neither its receipt nor a usable manifest copy:
// enough to remove it (its folder, its scope, the name Windows shows), nothing to repair it with.
Receipt removal_receipt(const std::string& app_id, const fs::path& dir, const json& info)
{
    Receipt r;
    r.app_id  = app_id;
    r.scope   = scope_from_string(info.value("scope", "user")).value_or(Scope::User);
    r.version = SemVer::parse(info.value("version", "")) ? info.value("version", "") : "0.0.0";
    const auto shown = registry_get_string(registry_location(r.scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + app_id),
                                           "DisplayName");
    r.name         = shown && !shown->empty() ? *shown : path_to_utf8(dir.filename());
    r.channel      = info.value("channel", "stable");
    r.arch         = system_arch();
    r.install_dir  = dir;
    r.installed_at = r.updated_at = utc_now_iso8601();
    r.signing.mode = "github";   // no key is known anymore; this record is only used to remove
    if (const json p = info.value("paths", json::object()); p.is_object())
        for (const auto& [key, target] : {std::pair{"config", &r.paths.config}, std::pair{"data", &r.paths.data},
                                          std::pair{"cache", &r.paths.cache}, std::pair{"logs", &r.paths.logs}})
            if (p.contains(key) && p[key].is_string()) *target = path_from_utf8(p[key].get<std::string>());
    r.rebuilt = true;
    return r;
}

// `for_removal`: the receipt is only needed to uninstall or to show the installation. Nothing is asked
// from the network, and an installation without a usable manifest copy still gets a record.
Receipt rebuild_receipt(const RepairRequest& req, EventSink& ev, bool for_removal = false)
{
    const auto found = find_orphan_installation(req);
    if (!found)
        throw Error(ExitCode::NotInstalled, req.app_id + " is not installed (no receipt, and no installation folder found: "
                                                         "give it with --dir)");
    const fs::path dir  = found->first;
    const json     info = found->second;
    if (info.contains("package"))
        throw Error(ExitCode::InvalidArgs, "the Debian registration template is missing; reinstall the trusted .deb with APT before using maintenance");
    auto loaded = load_manifest_file(dir / kEngineFolder / L"cyinstaller.json");
    if ((!loaded.ok() || loaded.manifest->app.id != req.app_id) && for_removal) {
        Receipt r = removal_receipt(req.app_id, dir, info);
        if (r.scope == Scope::Machine && !has_admin_rights_for_machine())
            throw ElevationRequired("this machine-wide installation needs administrator rights: run from an elevated prompt");
        ev.log(LogLevel::Warn, "the receipt and the manifest copy of " + r.name + " are lost: it can only be uninstalled");
        save_receipt(r);
        return r;
    }
    if (!loaded.ok() || loaded.manifest->app.id != req.app_id)
        throw Error(ExitCode::InvalidManifest, "the manifest copy in " + path_to_utf8(dir / kEngineFolder) + " is missing or invalid");
    const Manifest& m       = *loaded.manifest;
    const auto      version = SemVer::parse(info.value("version", ""));
    if (!version) throw Error(ExitCode::InvalidManifest, "app-install.json has no valid version");

    Receipt r;
    r.app_id          = m.app.id;
    r.name            = m.app.name;
    r.file_name       = m.app.file_name;
    r.publisher       = m.app.publisher;
    r.version         = version->to_string();
    r.channel         = info.value("channel", "stable");
    r.scope           = scope_from_string(info.value("scope", "user")).value_or(Scope::User);
    r.arch            = system_arch();
    if (std::find(m.target().archs.begin(), m.target().archs.end(), r.arch) == m.target().archs.end()) r.arch = "x64";
    r.install_dir     = dir;
    r.github          = m.github;
    r.installed_at    = utc_now_iso8601();
    r.updated_at      = r.installed_at;
    r.engine_version  = kEngineVersion;
    r.engine_protocol = kProtocol;
    r.manifest_sha256 = sha256_file(dir / kEngineFolder / L"cyinstaller.json");
    r.publisher_key   = m.signing.publisher_key;
    r.signing = m.signing;
    r.options         = info.value("options", json::object());
    r.components      = info.value("components", std::vector<std::string>{});
    r.options         = detail::current_options(m, r);
    {
        Variables v = detail::base_variables(m, r.scope, r.version, r.arch);
        add_option_variables(v, r.options);
        v.set_path("install_dir", r.install_dir);
        const json p   = info.value("paths", json::object());
        r.paths.config = p.contains("config") ? path_from_utf8(p["config"].get<std::string>()) : v.resolve_path(m.paths.config);
        r.paths.data   = p.contains("data") ? path_from_utf8(p["data"].get<std::string>()) : v.resolve_path(m.paths.data);
        r.paths.cache  = p.contains("cache") ? path_from_utf8(p["cache"].get<std::string>()) : v.resolve_path(m.paths.cache);
        r.paths.logs   = p.contains("logs") ? path_from_utf8(p["logs"].get<std::string>()) : v.resolve_path(m.paths.logs);
        v.set_path("paths.config", r.paths.config);
        v.set_path("paths.data", r.paths.data);
        v.set_path("paths.cache", r.paths.cache);
        v.set_path("paths.logs", r.paths.logs);
        for (const auto& e : m.paths.extra) r.paths.extra.emplace_back(v.resolve_path(e.path), e.category);
    }
    if (r.scope == Scope::Machine && !has_admin_rights_for_machine())
        throw ElevationRequired("this machine-wide installation needs administrator rights: run from an elevated prompt");

    // Without a local package, the checksum of the release package comes from its signed update.json.
    if (req.payload.empty() && !for_removal) release_payload_of(r);
    ev.log(LogLevel::Warn, "the receipt of " + r.name + " was lost: rebuilt from " + path_to_utf8(dir / kEngineFolder));
    // Marked until a repair (or an update) has put the files back and listed them: a repair that
    // fails after this point is still a full one the next time.
    r.rebuilt = true;
    save_receipt(r);
    return r;
}

} // namespace

Receipt detail::rebuild_lost_receipt(const RepairRequest& req, EventSink& ev) { return rebuild_receipt(req, ev); }

std::optional<Receipt> recover_lost_receipt(const std::string& app_id, std::optional<Scope> scope)
{
    if (portable_root()) return find_installed(app_id, scope);
    if (auto found = find_installed(app_id, scope)) return found;
    RepairRequest lost;
    lost.app_id = app_id;
    lost.scope  = scope;
    // This engine may be the one of the installation (the Apps & features entry starts it there).
    const fs::path exe = current_executable();
    if (exe.parent_path().filename() == kEngineFolder) lost.install_dir = exe.parent_path().parent_path();
    QuietSink quiet;
    try {
        return rebuild_receipt(lost, quiet, true);
    } catch (const ElevationRequired&) {
        throw;
    } catch (const std::exception&) {
        return std::nullopt;   // nothing of this application is found
    }
}

bool installation_damaged(const Receipt& r)
{
    if (r.rebuilt) return true;
    const auto m = detail::load_installed_manifest(r);
    if (!m) return true;
    QuietSink quiet;
    return !verify_installation(r, r.package_name.empty() ? &*m : nullptr, quiet).ok();
}

json run_setup_again(const SetupAgainRequest& req, OperationContext& ctx)
{
    detail::recover_interrupted(req.app_id, req.scope, ctx.events);
    const auto found = find_installed(req.app_id, req.scope);
    if (!found) throw Error(ExitCode::NotInstalled, req.app_id + " is not installed");
    const Receipt& r        = *found;
    const auto     offered  = SemVer::parse(req.version);
    const auto     recorded = SemVer::parse(r.version);
    if (!offered) throw Error(ExitCode::InvalidArgs, "invalid version \"" + req.version + "\"");
    const auto already = [&] {
        return Error(ExitCode::AlreadyInstalled, r.name + " " + r.version + " is already installed in " + narrow(r.install_dir.wstring()));
    };
    if (!r.package_name.empty() || r.portable || !recorded) throw already();
    if (*offered != *recorded) {
        // Another version: updated by a newer setup; an older one changes nothing unless asked to.
        PackageUpdateRequest update;
        update.app_id                   = r.app_id;
        update.scope                    = r.scope;
        update.manifest_file            = req.manifest_file;
        update.payload_file             = fs::absolute(path_from_utf8(req.payload));
        update.version                  = offered->to_string();
        update.engine_dir               = req.engine_dir;
        update.install_prereqs          = req.install_prereqs;
        update.install_optional_prereqs = req.install_optional_prereqs;
        update.prereqs_decided          = true;
        update.allow_downgrade          = req.allow_downgrade;
        return run_update_from_package(update, ctx);
    }
    if (!installation_damaged(r)) throw already();
    RepairRequest repair;
    repair.app_id                   = r.app_id;
    repair.scope                    = r.scope;
    repair.payload                  = req.payload;
    repair.payload_sha256           = req.payload_sha256;
    repair.engine_dir               = req.engine_dir;
    repair.install_prereqs          = req.install_prereqs;
    repair.install_optional_prereqs = req.install_optional_prereqs;
    repair.prereqs_decided          = true;
    // The manifest of the setup restores a lost copy only when it is the one the installation recorded.
    std::error_code ec;
    if (!r.manifest_sha256.empty() && fs::is_regular_file(req.manifest_file, ec) && iequals(sha256_file(req.manifest_file), r.manifest_sha256))
        repair.manifest_file = req.manifest_file;
    return run_repair(repair, ctx);
}

json run_repair(const RepairRequest& req, OperationContext& ctx)
{
    if(portable_root())throw Error(ExitCode::InvalidArgs,"repair of portable applications requires re-extracting the portable archive while preserving user data");
    // What an operation that died left is undone first, then the state is read.
    detail::recover_interrupted(req.app_id, req.scope, ctx.events);
    const auto found   = find_installed(req.app_id, req.scope);
    if (found && !found->package_name.empty()) {
        if (req.reset_config || !req.payload.empty())
            throw Error(ExitCode::InvalidArgs, "Debian repair reinstalls the signed GitHub package and retains user data; do not supply a ZIP payload or reset configuration");
        UpdateRequest update;
        update.app_id = found->app_id; update.scope = found->scope; update.version = found->version; update.reinstall = true; update.apply_only = true;
        return run_update(update, ctx);
    }
    const bool rebuilt = !found || found->rebuilt;   // lost or damaged receipt: every file is restored
    if (!found) {
        if (!req.install_dir.empty() && fs::is_regular_file(req.install_dir / kEngineFolder / "deb-install.json")) {
            const auto registration = register_debian_package(req.install_dir, false, ctx.events);
            UpdateRequest update; update.app_id = registration.at("app_id").get<std::string>(); update.scope = Scope::Machine;
            update.version = registration.at("version").get<std::string>(); update.reinstall = true; update.apply_only = true;
            return run_update(update, ctx);
        }
        rebuild_receipt(req, ctx.events);
    }
    Opened           o = open_installation(req.app_id, req.scope, ctx.events, true, req.manifest_file);
    Receipt&         r = o.receipt;
    const Manifest&  m = o.manifest;
    // A receipt rebuilt beside a local package does not know the package of its release: learnt now,
    // when this repair has to download it.
    if (rebuilt && req.payload.empty() && r.payload.sha256.empty()) release_payload_of(r);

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
    // A rebuilt receipt lists no file: every file of the package (selected components) is restored.
    ReceiptFile placeholder;
    if (rebuilt) to_restore.push_back(&placeholder);   // so that the package is obtained below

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
            if (rebuilt) {
                wanted.clear();
                for (const auto& e : list_archive(payload))
                    if (detail::file_selected(m, e.path, r.components)) wanted.insert(to_lower_ascii(e.path));
            }
            const auto extracted = install_files_from(payload, r, wanted, tx, ctx, ev);
            if (rebuilt) {   // the package is the reference: it becomes the file list
                r.files.clear();
                for (const auto& e : extracted) r.files.push_back({e.path, e.sha256, e.size, detail::component_of(m, e.path)});
                to_restore.clear();
                for (const auto& f : r.files) to_restore.push_back(&f);
                r.payload.file   = narrow(payload.filename().wstring());
                r.payload.sha256 = sha256_file(payload);
                r.payload.size   = fs::file_size(payload);
            }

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
                // Same rules as an uninstallation (docs/09 §5): a folder shared with other
                // applications, or a known folder, is never deleted.
                const DeleteDecision d = check_deletable(r.paths.config, protected_folders(r.scope), r.identity());
                if (d.allowed) {
                    tx.backup_and_remove(r.paths.config, sibling(r.paths.config, L".cy-backup"));
                    ev.log(LogLevel::Info, "configuration reset: " + path_to_utf8(r.paths.config));
                } else {
                    ev.log(LogLevel::Warn, "the configuration folder " + path_to_utf8(r.paths.config) + " is not reset: " + d.reason);
                }
            }
        }

        const auto recorded_engine = SemVer::parse(r.engine_version);
        const auto running_engine = SemVer::parse(kEngineVersion);
        const bool newer_engine = !recorded_engine || (running_engine && *recorded_engine < *running_engine);
        if (report.engine_missing || req.full || rebuilt || !req.manifest_file.empty() || newer_engine) {
            const fs::path manifest_copy = req.manifest_file.empty() ? r.install_dir / kEngineFolder / L"cyinstaller.json" : req.manifest_file;
            detail::copy_engine(req.engine_dir.empty() ? current_executable().parent_path() : req.engine_dir,
                                manifest_copy, r.install_dir / kEngineFolder, tx);
            r.engine_version = std::string(kEngineVersion);
            r.engine_protocol = kProtocol;
        }

        // Integrations are re-applied as a whole: existing ones are left untouched.
        const Variables vars = detail::receipt_variables(m, r);
        detail::create_option_folders(m, r.options, r, tx);
        ev.step("integrate", StepStatus::Start, "Restoring shortcuts and registration");
        std::vector<json> records;
        apply_integrations({m, vars, r.options, r.scope, ctx.lang, &r.integrations}, records, tx, ev);
        records.push_back(detail::register_uninstall_entry(m, r, tx));
        r.integrations = std::move(records);
        ev.step("integrate", StepStatus::Done);

        r.updated_at = utc_now_iso8601();
        r.rebuilt    = false;   // the files are back and listed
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
            {"receipt_rebuilt", rebuilt},
            {"integrations_restored", report.integrations_missing.size()},
            {"config_reset", req.reset_config},
            {"log", path_to_utf8(oplog.path())},
            {"message", message}};
}

// --- modify -----------------------------------------------------------------------------------

json run_modify(const ModifyRequest& req, OperationContext& ctx)
{
    if(portable_root())throw Error(ExitCode::InvalidArgs,"portable applications use the components packaged by their publisher");
    Opened          o = open_installation(req.app_id, req.scope, ctx.events);
    const Receipt&  r = o.receipt;
    const Manifest& m = o.manifest;
    if (!r.package_name.empty()) throw Error(ExitCode::InvalidArgs, "Debian packages have a fixed component selection; change the package and rebuild it");
    if (r.rebuilt)
        throw Error(ExitCode::VerifyFailed, "the installation record of " + r.name + " was rebuilt and is incomplete: run repair first");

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
        apply_integrations({m, vars, nr.options, nr.scope, ctx.lang, &r.integrations}, records, tx, ev);
        records.push_back(detail::register_uninstall_entry(m, nr, tx));
        detail::remove_obsolete_integrations(r, r.integrations, records, tx, ev);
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
    const Variables vars = detail::base_variables(m, scope, "0.0.0", system_arch());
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
