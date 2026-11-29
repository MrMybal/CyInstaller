#include "cyi/security.hpp"
#include "op_common.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/glob.hpp"
#include "cyi/http.hpp"
#include "cyi/integration.hpp"
#include "cyi/operations.hpp"
#include "cyi/options.hpp"
#include "cyi/releases.hpp"
#include "cyi/sha256.hpp"
#include "cyi/transaction.hpp"
#include "cyi/version.hpp"

#include <algorithm>
#include <set>

namespace cyi::detail {

using json = nlohmann::json;

Variables base_variables(const Manifest& m, Scope scope, const std::string& version, const std::string& arch)
{
    const KnownFolders k = known_folders(scope);
    Variables          v;
    v.set_path("programs", k.programs);
    v.set_path("programfiles", k.programfiles);
    v.set_path("appdata", k.appdata);
    v.set_path("localappdata", k.localappdata);
    v.set_path("programdata", k.programdata);
    v.set_path("documents", k.documents);
    v.set_path("desktop", k.desktop);
    v.set_path("startmenu", k.startmenu);
    v.set_path("startup", k.startup);
    v.set_path("home", k.home);
    v.set_path("temp", k.temp);
    v.set_path("cyi_state", k.cyi_state);
    v.set("app.id", m.app.id);
    v.set("app.name", m.app.name);
    v.set("app.publisher", m.app.publisher);
    v.set("app.file_name", m.app.file_name);
    v.set("app.main_executable", m.target().main_executable);
    v.set("version", version);
    v.set("os", os_name());
    v.set_path("cache_home", k.cache_home);
    v.set_path("state_home", k.state_home);
    v.set("arch", arch);
    return v;
}

Variables receipt_variables(const Manifest& m, const Receipt& r)
{
    Variables v = base_variables(m, r.scope, r.version, r.arch);
    add_option_variables(v, r.options);
    v.set_path("install_dir", r.install_dir);
    v.set_path("paths.config", r.paths.config);
    v.set_path("paths.data", r.paths.data);
    v.set_path("paths.cache", r.paths.cache);
    v.set_path("paths.logs", r.paths.logs);
    return v;
}

// --- Components ---------------------------------------------------------------------------------

std::string component_of(const Manifest& m, std::string_view path)
{
    std::string best;
    size_t      best_score = 0;
    bool        found      = false;
    for (const auto& c : m.components) {
        for (const auto& pattern : c.files) {
            if (!glob_match(pattern, path)) continue;
            const size_t score = glob_specificity(pattern);
            if (!found || score > best_score) {
                best       = c.id;
                best_score = score;
                found      = true;
            }
        }
    }
    return best;
}

std::vector<std::string> select_components(const Manifest& m, const std::optional<std::vector<std::string>>& requested,
                                           const std::vector<std::string>* current)
{
    std::set<std::string> chosen;
    if (requested) {
        for (const auto& id : *requested) {
            if (!m.find_component(id)) throw Error(ExitCode::InvalidArgs, "unknown component \"" + id + "\"");
            chosen.insert(id);
        }
    } else if (current) {
        for (const auto& id : *current)
            if (m.find_component(id)) chosen.insert(id);
    } else {
        for (const auto& c : m.components)
            if (c.default_selected) chosen.insert(c.id);
    }
    std::vector<std::string> out;
    for (const auto& c : m.components)   // manifest order, required ones always in
        if (c.required || chosen.count(c.id)) out.push_back(c.id);
    return out;
}

bool file_selected(const Manifest& m, std::string_view path, const std::vector<std::string>& components)
{
    if (glob_match_any(m.exclude_files, path)) return false;
    const std::string c = component_of(m, path);
    return c.empty() || std::find(components.begin(), components.end(), c) != components.end();
}

// --- Options ------------------------------------------------------------------------------------

json validated_options(const Manifest& m, const json& base, const json& values)
{
    std::vector<std::string> errors;
    json                     merged = merge_option_values(m, base, values, errors);
    if (!errors.empty()) {
        std::string msg = "invalid options:";
        for (const auto& e : errors) msg += "\n  " + e;
        throw Error(ExitCode::InvalidArgs, msg);
    }
    return merged;
}

// --- Payload ------------------------------------------------------------------------------------

std::string release_payload_url(const Manifest& m, const std::string& version, const std::string& arch)
{
    return "https://github.com/" + m.github + "/releases/download/v" + version + "/" + m.app.file_name + "-" + version +
           "-" + os_name() + "-" + arch + ".zip";   // win-x64, linux-x64...
}

fs::path obtain_payload(const PayloadSource& src, const Manifest& m, Scope scope, const std::string& version,
                        const std::string& arch, OperationContext& ctx, EventSink& ev)
{
    const std::string where  = src.source.empty() ? release_payload_url(m, version, arch) : src.source;
    const bool        remote = where.rfind("https://", 0) == 0 || where.rfind("http://", 0) == 0;
    fs::path          file;

    if (remote) {
        if (src.expected_sha256.empty())
            throw Error(ExitCode::InvalidArgs, "the package checksum is unknown: pass --sha256 or a local --payload");
        const std::string name = where.substr(where.find_last_of('/') + 1);
        file = app_state_dir(scope, m.app.id) / L"cache" / widen(name.empty() ? "payload.zip" : name);
        ev.step("download", StepStatus::Start, "Downloading " + m.app.name + " " + version);
        DownloadOptions opts;
        opts.allowed_hosts = github_hosts();
        opts.progress      = [&](uint64_t cur, uint64_t total) {
            ev.progress("download", cur, total);
            return !ctx.cancel.cancelled();
        };
        if (src.source.empty()) {
            // The release of the version, through the same source as the updates (GitHub, or the
            // test folder in the sandbox).
            make_release_source(m.github)->fetch("v" + version, name, file, opts);
        } else {
            make_http_client()->download(where, file, opts);
        }
        ev.step("download", StepStatus::Done);
    } else {
        file = fs::absolute(path_from_utf8(where));
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) throw Error(ExitCode::InvalidArgs, "package not found: " + where);
    }

    if (!src.expected_sha256.empty()) {
        ev.step("verify", StepStatus::Start, "Verifying package integrity");
        const std::string actual = sha256_file(file);
        if (!iequals(actual, src.expected_sha256))
            throw Error(ExitCode::IntegrityFailed, "checksum mismatch for " + path_to_utf8(file.filename()) + " (expected " +
                                                       src.expected_sha256 + ", got " + actual + ")");
        ev.step("verify", StepStatus::Done);
    }
    return file;
}

// --- Installation pieces ------------------------------------------------------------------------

void copy_engine(const fs::path& engine_src_dir, const fs::path& manifest_file, const fs::path& engine_dir,
                 Transaction& tx)
{
    std::error_code ec;
    const bool      existed = fs::exists(engine_dir, ec);
    fs::create_directories(engine_dir);
    if (!existed) tx.undo_remove_tree(engine_dir);
    const fs::path backup = sibling(engine_dir,L".cy-backup");

    bool copied = false;
    std::vector<fs::path> engine_names = {exe_name("cyinstall"), exe_name("cyinstall-ui")};
    const auto policy_manifest = load_manifest_file(manifest_file);
    if (!policy_manifest.ok()) throw Error(ExitCode::InvalidManifest, "the engine manifest is invalid");
    for (const auto& name : security_engine_files(policy_manifest.manifest->signing)) engine_names.push_back(name);
    // Authentic, not necessarily current: the copy packaged with a setup or a release dates from its
    // build, and the authorization in force is the newest one known or published.
    validate_security_resources(policy_manifest.manifest->signing, engine_src_dir, false);
    for (const fs::path& name : engine_names) {
        const fs::path src = engine_src_dir / name;
        if (!fs::exists(src, ec)) continue;
        const fs::path dst = engine_dir / name;
        if (fs::exists(dst, ec) && fs::equivalent(src, dst, ec)) {
            copied = true;   // running from the installed copy: nothing to do
            continue;
        }
        if (existed) tx.backup_and_remove(dst, backup);
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing);
        if (existed) tx.undo_delete_file(dst);
        copied = true;
    }
    if (!copied) throw Error(ExitCode::Error, "engine executable not found in " + path_to_utf8(engine_src_dir));

    const fs::path dst = engine_dir / L"cyinstaller.json";
    if (!fs::exists(dst, ec) || !fs::equivalent(manifest_file, dst, ec)) {
        if (existed) tx.backup_and_remove(dst, backup);
        fs::copy_file(manifest_file, dst, fs::copy_options::overwrite_existing);
        if (existed) tx.undo_delete_file(dst);
    }
}

json app_install_json(const Receipt& r)
{
    if(r.portable) {
        const auto state=r.to_json();
        return {{"schema_version",1},{"app_id",r.app_id},{"version",r.version},{"portable",true},{"scope","user"},
                {"install_dir","."},{"paths",state["paths"]},{"options",r.options},{"components",r.components},
                {"updater","_cyinstall/"+exe_name("cyinstall")}};
    }
    if (!r.package_name.empty()) {
        return {{"schema_version", 1}, {"app_id", r.app_id}, {"version", r.version}, {"channel", r.channel},
                {"scope", "machine"}, {"install_dir", path_to_utf8(r.install_dir)},
                {"package", {{"type", "deb"}, {"name", r.package_name}}},
                {"paths", json::object()}, {"options", json::object()}, {"components", r.components},
                {"updater", path_to_utf8(r.install_dir / kEngineFolder / exe_name("cyinstall"))}};
    }
    return {
        {"schema_version", 1},
        {"app_id", r.app_id},
        {"version", r.version},
        {"channel", r.channel},
        {"scope", to_string(r.scope)},
        {"install_dir", path_to_utf8(r.install_dir)},
        {"paths",
         {{"config", path_to_utf8(r.paths.config)},
          {"data", path_to_utf8(r.paths.data)},
          {"cache", path_to_utf8(r.paths.cache)},
          {"logs", path_to_utf8(r.paths.logs)}}},
        {"options", r.options},
        {"components", r.components},
        {"updater", path_to_utf8(r.install_dir / kEngineFolder / exe_name("cyinstall"))},
    };
}

void write_app_install_json(const Receipt& r, Transaction& tx)
{
    const fs::path file = r.install_dir / kEngineFolder / L"app-install.json";
    std::error_code ec;
    if (fs::exists(file, ec)) {
        fs::path backup = sibling(r.install_dir/kEngineFolder,L".cy-backup");
        tx.backup_and_remove(file, backup);
    }
    write_json_atomic(file, app_install_json(r));
    tx.undo_delete_file(file);
}

json register_uninstall_entry(const Manifest& m, const Receipt& r, Transaction& tx)
{
    uint64_t bytes = 0;
    for (const auto& f : r.files) bytes += f.size;

    const fs::path    engine_exe = r.install_dir / kEngineFolder / exe_name("cyinstall");
    const std::string exe        = narrow(quote_argument(engine_exe.wstring()));
    const std::string scope_arg  = r.scope == Scope::Machine ? " --scope machine" : "";

    UninstallEntry e;
    e.app_id                 = m.app.id;
    e.display_name           = m.app.name;
    e.display_version        = r.version;
    e.publisher              = m.app.publisher;
    e.display_icon           = narrow((r.install_dir / path_from_utf8(m.target().main_executable)).wstring()) + ",0";
    e.install_location       = narrow(r.install_dir.wstring());
    e.url_info_about         = m.app.homepage;
    e.quiet_uninstall_string = exe + " uninstall --app " + m.app.id + scope_arg + " --yes --quiet";

    // "Uninstall" and "Modify" in Apps & features open the interface when it is installed.
    const fs::path  ui_exe = r.install_dir / kEngineFolder / exe_name("cyinstall-ui");
    std::error_code ec;
    if (fs::exists(ui_exe, ec)) {
        const std::string ui = narrow(quote_argument(ui_exe.wstring()));
        e.uninstall_string   = ui + " uninstall --app " + m.app.id + scope_arg;
        e.modify_path        = ui + " maintenance --app " + m.app.id + scope_arg;
    } else {
        e.uninstall_string = exe + " uninstall --app " + m.app.id + scope_arg;
        e.modify_path      = exe + " modify --app " + m.app.id + scope_arg + " --interactive";
    }
    e.estimated_size_kb      = static_cast<uint32_t>(std::min<uint64_t>(bytes / 1024, UINT32_MAX));

    const RegistryLocation where =
        registry_location(r.scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + m.app.id);
    const bool             existed = registry_key_exists(where);
    if (auto snapshot = registry_snapshot(where)) tx.undo_restore_registry_key(where.hive, where.key, *snapshot);
    const RegistryLocation loc     = write_uninstall_entry(r.scope, e);
    json                   record  = {{"type", "registry_key"}, {"hive", loc.hive}, {"key", loc.key}};
    if (!existed) tx.undo_remove_integration(record);
    return record;
}

std::optional<Manifest> load_installed_manifest(const Receipt& r)
{
    const fs::path file = r.install_dir / kEngineFolder / L"cyinstaller.json";
    std::error_code ec;
    if (!fs::exists(file, ec)) return std::nullopt;
    auto loaded = load_manifest_file(file);
    if (!loaded.ok()) return std::nullopt;
    if(r.portable)apply_portable_policy(*loaded.manifest);
    return std::move(loaded.manifest);
}

bool installation_folder_missing(const Receipt& r)
{
    std::error_code ec;
    const auto status = fs::symlink_status(r.install_dir, ec);
    return (!ec || ec == std::errc::no_such_file_or_directory) && status.type() == fs::file_type::not_found;
}

bool is_own_install_dir(const Manifest& m, Scope scope, const fs::path& dir)
{
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || fs::is_symlink(dir, ec)) return false;
    try {
        const fs::path record = dir / kEngineFolder / L"app-install.json";
        if (fs::is_regular_file(record, ec)) {
            const json info = read_json_file(record);
            if (info.is_object() && info.value("app_id", json()) == json(m.app.id)) return true;
        }
    } catch (const std::exception&) {
        // unreadable: not a proof
    }
    try {
        const fs::path former = app_state_dir(scope, m.app.id) / kFormerInstallFile;
        if (fs::is_regular_file(former, ec)) {
            const json info = read_json_file(former);
            if (info.is_object() && info.value("app_id", json()) == json(m.app.id) && info.contains("install_dir") &&
                info["install_dir"].is_string())
                return path_equals(normalize_path(path_from_utf8(info["install_dir"].get<std::string>())), normalize_path(dir));
        }
    } catch (const std::exception&) {
        // unreadable, or a state folder that cannot be opened: not a proof
    }
    return false;
}

void remember_former_folder(const Receipt& r)
{
    write_json_atomic(app_state_dir(r.scope, r.app_id) / kFormerInstallFile,
                      {{"app_id", r.app_id}, {"install_dir", path_to_utf8(r.install_dir)}, {"version", r.version},
                       {"removed_at", utc_now_iso8601()}});
}

void forget_former_folder(Scope scope, std::string_view app_id)
{
    std::error_code ec;
    fs::remove(app_state_dir(scope, app_id) / kFormerInstallFile, ec);
}

std::optional<Manifest> load_repair_manifest(const Receipt& r, const fs::path& file)
{
    std::error_code ec;
    if (r.manifest_sha256.empty() || !fs::is_regular_file(file, ec) || !iequals(sha256_file(file), r.manifest_sha256))
        return std::nullopt;
    auto loaded = load_manifest_file(file);
    if (!loaded.ok() || loaded.manifest->app.id != r.app_id) return std::nullopt;
    return std::move(loaded.manifest);
}

HookContext hook_context(const Receipt& r, std::string_view operation, const OperationContext& ctx)
{
    HookContext hc;
    hc.operation        = std::string(operation);
    hc.app_id           = r.app_id;
    hc.version          = r.version;
    hc.previous_version = r.previous_version;
    hc.scope            = r.scope;
    hc.install_dir      = r.install_dir;
    hc.paths            = r.paths;
    hc.options          = r.options;
    hc.components       = r.components;
    hc.ui               = ctx.prompt.interactive() ? "console" : "silent";
    return hc;
}

void close_running_app(const Receipt& r, const ProcessesConfig& cfg, OperationContext& ctx, EventSink& ev)
{
    auto list = find_processes(r.install_dir, cfg.extra_names, r.install_dir / kEngineFolder);
    if (list.empty()) return;

    ev.step("close_processes", StepStatus::Start, r.name + " is running");
    for (const auto& p : list)
        ev.log(LogLevel::Info, "running: " + path_to_utf8(p.image) + " (pid " + std::to_string(p.pid) + ")");

    if (cfg.close_strategy == "ask" && ctx.prompt.interactive() && !ctx.assume_yes &&
        !ctx.prompt.confirm("Close " + r.name + " now?", true))
        throw Error(ExitCode::AppRunning, r.name + " is running: close it and try again");

    list = close_processes(list, std::chrono::seconds(std::max(1, cfg.graceful_timeout_s)));
    if (!list.empty() && cfg.close_strategy == "force") list = terminate_processes(list);
    if (!list.empty()) {
        ev.step("close_processes", StepStatus::Failed);
        throw Error(ExitCode::AppRunning, r.name + " is still running: close it and try again");
    }
    ev.step("close_processes", StepStatus::Done);
}

std::string integration_key(const json& r)
{
    return r.value("type", "") + "|" + to_lower_ascii(r.value("path", "")) + "|" + r.value("hive", "") + "|" +
           to_lower_ascii(r.value("key", "")) + "|" + r.value("name", "") + "|" + to_lower_ascii(r.value("dir", ""));
}

void save_receipt_tx(const Receipt& r, Transaction& tx)
{
    const fs::path file = receipt_path(r.scope, r.app_id);
    tx.backup_and_remove(file, app_state_dir(r.scope, r.app_id) / L"receipt.cy-backup");
    save_receipt(r);
    tx.undo_delete_file(file);
}

json current_options(const Manifest& m, const Receipt& r)
{
    const Variables          vars     = base_variables(m, r.scope, r.version, r.arch);
    const json               defaults = default_option_values(m, vars);
    std::vector<std::string> ignored;
    json                     known = json::object();
    for (const auto& [k, v] : r.options.items())
        if (m.find_option(k)) known[k] = v;
    return merge_option_values(m, defaults, known, ignored);
}

void recover_interrupted(const std::string& app_id, std::optional<Scope> scope, EventSink& events)
{
    for (const Scope s : {Scope::User, Scope::Machine}) {
        if (scope && *scope != s) continue;
        if (portable_root() && (s != Scope::User || app_id != portable_app_id())) continue;
        if (s == Scope::Machine && !has_admin_rights_for_machine()) continue;   // nothing may be written there
        std::error_code ec;
        if (!fs::exists(transaction_file(s, app_id), ec)) continue;
        OperationLock lock(s, app_id, "recover");   // a journal that belongs to a running operation is not touched
        Transaction::recover(s, app_id, events);
    }
}

Opened open_installation(const std::string& app_id, std::optional<Scope> scope, EventSink& events, bool require_admin,
                         const fs::path& repair_manifest, const Manifest* stand_in)
{
    recover_interrupted(app_id, scope, events);
    auto r = find_installed(app_id, scope);
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    if (require_admin && r->scope == Scope::Machine && !has_admin_rights_for_machine())
        throw ElevationRequired("this machine-wide installation needs administrator rights: run from an elevated prompt");
    if (r->package_name.empty() && fs::is_regular_file(r->install_dir / kEngineFolder / "deb-install.json"))
        throw Error(ExitCode::IntegrityFailed, "this directory is owned by a Debian package; restore its native registration before maintenance");
    auto m = load_installed_manifest(*r);
    if (!repair_manifest.empty()) {
        auto candidate = load_repair_manifest(*r, repair_manifest);
        if (!candidate) throw Error(ExitCode::IntegrityFailed, "the repair manifest does not match the recorded installation");
        if (!m) m = std::move(candidate);
    }
    if (!m && stand_in && stand_in->app.id == r->app_id) {
        events.log(LogLevel::Warn, "the manifest copy of the installation is lost: the manifest of the package is used in its place");
        m = *stand_in;
    }
    if (!m && !r->package_name.empty()) {
        Manifest native;
        native.app.id = r->app_id; native.app.name = r->name; native.github = r->github;
        native.signing = installed_signing_policy(*r);
        m = std::move(native);
    }
    if (!m)
        throw Error(ExitCode::InvalidManifest, "the manifest copy of the installation is missing or invalid (" +
                                                   path_to_utf8(r->install_dir / kEngineFolder / L"cyinstaller.json") +
                                                   "): reinstall the application");
    return {std::move(*r), std::move(*m)};
}

void schedule_leftover_backups(const Receipt& r)
{
    std::vector<DelayedDelete> items;
    for (const fs::path& p : {sibling(r.install_dir, L".cy-backup"), sibling(r.install_dir / kEngineFolder, L".cy-backup"),
                              sibling(r.install_dir, L".cy-rollback")}) {
        std::error_code ec;
        if (fs::exists(p, ec)) items.push_back({p, true});
    }
    schedule_delayed_delete(items);
}

void remove_obsolete_integrations(const Receipt& r, const std::vector<json>& old_records,
                                  const std::vector<json>& new_records, Transaction& tx, EventSink& ev)
{
    const auto registry_key_of = [](const json& rec) { return rec.value("hive", "") + "|" + to_lower_ascii(rec.value("key", "")); };
    std::set<std::string> keep, owned_keys;
    for (const auto& rec : new_records) {
        keep.insert(integration_key(rec));
        if (rec.value("type", "") == "registry_key") owned_keys.insert(registry_key_of(rec));
    }
    for (auto it = old_records.rbegin(); it != old_records.rend(); ++it) {
        if (keep.count(integration_key(*it))) continue;
        // A value of a key the new records hold as a whole was just written again: it is not obsolete.
        if (it->value("type", "") == "registry_value" && owned_keys.count(registry_key_of(*it))) continue;
        remove_integration_undoable(*it, tx, app_state_dir(r.scope, r.app_id) / L"integrations.cy-backup", ev);
        ev.log(LogLevel::Info, "removed " + describe_integration(*it));
    }
}

void create_option_folders(const Manifest& m, const json& options, Receipt& r, Transaction& tx)
{
    for (const auto& o : m.options) {
        if (o.type != OptionType::Path || !o.create || o.path_kind != "directory") continue;
        if (!evaluate_condition(o.when, options)) continue;
        const std::string value = options.value(o.id, "");
        if (value.empty()) continue;
        const fs::path dir = normalize_path(fs::absolute(path_from_utf8(value)));
        std::error_code ec;
        if (fs::exists(dir, ec)) continue;
        fs::create_directories(dir);
        give_back_to_user(dir);   // Linux, as root: the folder belongs to the person who installed
        r.created_dirs.push_back(dir);
        tx.undo_remove_dir_if_empty(dir);
    }
}

} // namespace cyi::detail
