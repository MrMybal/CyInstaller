#include "cyi/security.hpp"
#include "cyi/operations.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/integration.hpp"
#include "cyi/options.hpp"
#include "cyi/prereq.hpp"
#include "cyi/sha256.hpp"
#include "cyi/state.hpp"
#include "cyi/transaction.hpp"
#include "cyi/version.hpp"
#include "op_common.hpp"

#include <algorithm>

namespace cyi {

using json = nlohmann::json;

namespace {

std::string pick_arch(const Manifest& m)
{
    if (!m.target().declared)
        throw Error(ExitCode::InvalidArgs, m.app.name + " is not available for " + (os_name() == "win" ? "Windows" : "Linux"));
    const std::string native = system_arch();
    const auto&       archs  = m.target().archs;
    if (std::find(archs.begin(), archs.end(), native) != archs.end()) return native;
    if (native == "arm64" && std::find(archs.begin(), archs.end(), "x64") != archs.end()) return "x64";   // emulation
    throw Error(ExitCode::InvalidArgs, m.app.name + " is not available for this architecture (" + native + ")");
}

// `own`: the folder is not empty but is this application's own (detail::is_own_install_dir).
void check_install_dir(const Manifest& m, Scope scope, const fs::path& dir, bool own = false)
{
    const AppIdentity    id{m.app.id, m.app.name, m.app.file_name};
    const DeleteDecision d = check_deletable(dir, protected_folders(scope), id);
    if (!d.allowed) throw Error(ExitCode::InvalidArgs, "cannot install into " + path_to_utf8(dir) + ": " + d.reason);

    std::error_code ec;
    if (fs::exists(dir, ec)) {
        if (!fs::is_directory(dir, ec)) throw Error(ExitCode::InvalidArgs, path_to_utf8(dir) + " exists and is not a folder");
        if (!own && !is_directory_empty(dir)) throw Error(ExitCode::InvalidArgs, "the folder " + path_to_utf8(dir) + " is not empty");
    }
}

// Total size of the selected files; checks the reserved folder and the main executable.
uint64_t check_archive(const fs::path& payload, const Manifest& m, const std::vector<std::string>& components)
{
    uint64_t          total    = 0;
    bool              has_main = false;
    const std::string reserved = narrow(kEngineFolder);
    for (const auto& e : list_archive(payload)) {
        const std::string first = e.path.substr(0, e.path.find('/'));
        if (iequals(first, reserved))
            throw Error(ExitCode::IntegrityFailed, "the package must not contain the reserved folder " + reserved + "/");
        if (e.is_dir || !detail::file_selected(m, e.path, components)) continue;
        if (iequals(e.path, m.target().main_executable)) has_main = true;
        total += e.size;
    }
    if (!has_main) throw Error(ExitCode::IntegrityFailed, "the package does not contain " + m.target().main_executable);
    return total;
}

// The folder already holds this application, but its receipt is gone (lost or damaged state folder):
// the setup takes the installation over instead of refusing a folder that is not empty. The receipt
// is rebuilt from the folder, then the package of the setup repairs it (same version) or updates it
// (newer package). Nothing when the folder is not an installation of this application.
std::optional<json> take_over_existing(const Manifest& m, const Receipt& wanted, const SemVer& version, const InstallRequest& req,
                                       OperationContext& ctx)
{
    std::error_code ec;
    const fs::path  marker = wanted.install_dir / kEngineFolder / L"app-install.json";
    if (!fs::exists(marker, ec)) return std::nullopt;
    std::optional<SemVer> left;
    try {
        const json info = read_json_file(marker);
        if (!info.is_object() || info.value("app_id", json()) != json(m.app.id)) return std::nullopt;
        if (info.contains("version") && info["version"].is_string()) left = SemVer::parse(info["version"].get<std::string>());
    } catch (const std::exception&) {
        return std::nullopt;
    }
    const bool local_package = !req.payload.empty() && req.payload.rfind("http", 0) != 0;
    if (!left || !local_package) return std::nullopt;
    // Taking over reads what the folder says about itself. Without a usable manifest copy there is
    // nothing to rebuild a receipt from: the setup installs over this folder with its own manifest.
    const auto copy = load_manifest_file(wanted.install_dir / kEngineFolder / L"cyinstaller.json");
    if (!copy.ok() || copy.manifest->app.id != m.app.id) return std::nullopt;

    ctx.events.log(LogLevel::Warn, m.app.name + " is already in " + path_to_utf8(wanted.install_dir) +
                                       " without its installation record: taking this installation over");
    RepairRequest repair;
    repair.app_id                   = m.app.id;
    repair.scope                    = wanted.scope;
    repair.payload                  = req.payload;
    repair.payload_sha256           = req.payload_sha256;
    repair.install_dir              = wanted.install_dir;
    repair.full                     = true;
    repair.engine_dir               = req.engine_dir;
    repair.install_prereqs          = req.install_prereqs;
    repair.install_optional_prereqs = req.install_optional_prereqs;
    repair.prereqs_decided          = req.prereqs_decided;

    json result;
    if (*left == version) {
        result = run_repair(repair, ctx);   // rebuilds the receipt, then restores every file of the package
    } else if (*left < version) {
        const Receipt rebuilt = detail::rebuild_lost_receipt(repair, ctx.events);
        PackageUpdateRequest update;
        update.app_id                   = m.app.id;
        update.scope                    = rebuilt.scope;
        update.manifest_file            = req.manifest_file;
        update.payload_file             = fs::absolute(path_from_utf8(req.payload));
        update.version                  = version.to_string();
        update.engine_dir               = req.engine_dir;
        update.install_prereqs          = req.install_prereqs;
        update.install_optional_prereqs = req.install_optional_prereqs;
        update.prereqs_decided          = req.prereqs_decided;
        result = run_update_from_package(update, ctx);
    } else {
        const Receipt rebuilt = detail::rebuild_lost_receipt(repair, ctx.events);
        throw Error(ExitCode::AlreadyInstalled, m.app.name + " " + rebuilt.version + " is already installed in " +
                                                    narrow(rebuilt.install_dir.wstring()));
    }
    result["taken_over"]      = true;
    result["scope"]           = to_string(wanted.scope);
    result["install_dir"]     = path_to_utf8(wanted.install_dir);
    result["main_executable"] = path_to_utf8(wanted.install_dir / path_from_utf8(m.target().main_executable));
    return result;
}

} // namespace

json run_install_from_release(const InstallRequest& req, OperationContext& ctx);   // op_update.cpp

std::string resume_entry_name(std::string_view app_id) { return "CyInstaller " + std::string(app_id); }

json run_install(const InstallRequest& req, OperationContext& ctx)
{
    if(portable_root())throw Error(ExitCode::InvalidArgs,"this engine belongs to a portable application; use its update command");
    if (!req.repo.empty()) return run_install_from_release(req, ctx);

    // --- Manifest and request -----------------------------------------------------------------
    const ManifestLoadResult loaded = load_manifest_file(req.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
    const Manifest& m = *loaded.manifest;

    const auto version = SemVer::parse(req.version);
    if (!version) throw Error(ExitCode::InvalidArgs, "invalid version \"" + req.version + "\" (expected x.y.z)");

    // An installation that died half-way (power loss, process killed) is undone first: its files
    // without a receipt would otherwise make this one fail with "the folder is not empty".
    detail::recover_interrupted(m.app.id, std::nullopt, ctx.events);

    const auto existing = find_installed(m.app.id);
    if (existing) {
        if (existing->portable || !existing->package_name.empty() || !detail::installation_folder_missing(*existing))
            throw Error(ExitCode::AlreadyInstalled, m.app.name + " " + existing->version + " is already installed in " +
                                                        narrow(existing->install_dir.wstring()));
        validate_signing_transition(installed_signing_policy(*existing), m.signing);
        if (m.github != existing->github || m.app.publisher != existing->publisher)
            throw Error(ExitCode::IntegrityFailed, "reinstallation must preserve the recorded publisher and release repository");
        const auto installed = SemVer::parse(existing->version);
        if (!installed || *version < *installed)
            throw Error(ExitCode::InvalidArgs, "use the same or a newer setup to reinstall a missing application");
        if (req.scope && *req.scope != existing->scope)
            throw Error(ExitCode::InvalidArgs, "reinstallation must preserve the recorded installation scope");
    }

    Receipt r;
    r.app_id    = m.app.id;
    r.name      = m.app.name;
    r.file_name = m.app.file_name;
    r.publisher = m.app.publisher;
    r.version   = version->to_string();
    r.arch      = pick_arch(m);
    r.scope     = existing ? existing->scope : req.scope.value_or(m.install.default_scope);
    r.channel   = req.channel.empty() ? (existing ? existing->channel : m.update.default_channel) : req.channel;
    r.github    = m.github;
    if (std::find(m.install.scopes.begin(), m.install.scopes.end(), r.scope) == m.install.scopes.end())
        throw Error(ExitCode::InvalidArgs,
                    m.app.name + " cannot be installed with scope \"" + std::string(to_string(r.scope)) + "\"");
    if (r.scope == Scope::Machine && !has_admin_rights_for_machine())
        throw ElevationRequired("a machine-wide installation needs administrator rights: run from an elevated prompt");
    // Linux: root installing in someone's home would leave them files they cannot change or remove.
    if (r.scope == Scope::User && invoking_user())
        throw Error(ExitCode::InvalidArgs, "an installation for one user runs without sudo or pkexec (or use --scope machine)");

    // Options: defaults (base variables only), then the provided values, then the questions.
    Variables  vars     = detail::base_variables(m, r.scope, r.version, r.arch);
    const json defaults = default_option_values(m, vars);
    r.options           = detail::validated_options(m, existing ? detail::current_options(m, *existing) : defaults, req.options);
    if (req.ask && ctx.prompt.interactive())
        r.options = detail::validated_options(m, defaults, ctx.prompt.ask_options(m, r.options, req.ask_all, ctx.lang));
    add_option_variables(vars, r.options);

    r.components = detail::select_components(m, req.components, existing ? &existing->components : nullptr);
    if (req.ask && ctx.prompt.interactive() && !m.components.empty())
        r.components = detail::select_components(m, ctx.prompt.ask_components(m, r.components, ctx.lang), nullptr);

    // Folders.
    if (req.install_dir) {
        if (!m.install.allow_custom_dir) throw Error(ExitCode::InvalidArgs, m.app.name + " does not allow a custom folder");
        r.install_dir = normalize_path(fs::absolute(*req.install_dir));
    } else {
        r.install_dir = existing ? existing->install_dir.parent_path() / path_from_utf8(m.app.name)
                                : vars.resolve_path(m.install.default_dir.at(r.scope));
    }
    vars.set_path("install_dir", r.install_dir);
    r.paths.config = vars.resolve_path(m.paths.config);
    r.paths.data   = vars.resolve_path(m.paths.data);
    r.paths.cache  = vars.resolve_path(m.paths.cache);
    r.paths.logs   = vars.resolve_path(m.paths.logs);
    if (existing) r.paths = existing->paths;
    vars.set_path("paths.config", r.paths.config);
    vars.set_path("paths.data", r.paths.data);
    vars.set_path("paths.cache", r.paths.cache);
    vars.set_path("paths.logs", r.paths.logs);
    if (!existing)
        for (const auto& e : m.paths.extra) r.paths.extra.emplace_back(vars.resolve_path(e.path), e.category);
    if (!existing)
        if (auto taken_over = take_over_existing(m, r, *version, req, ctx)) return *taken_over;
    // An occupied folder is refused, unless it is this application's own: what its uninstallation
    // left behind, or an installation whose records are all lost. The package is then installed over
    // it file by file; what it does not replace stays where it is.
    std::error_code   occupied_error;
    const bool        reuse = !existing && fs::is_directory(r.install_dir, occupied_error) && !is_directory_empty(r.install_dir) &&
                              detail::is_own_install_dir(m, r.scope, r.install_dir);
    check_install_dir(m, r.scope, r.install_dir, reuse);

    // --- Operation ----------------------------------------------------------------------------
    OperationLock        lock(r.scope, m.app.id, "install");
    if (existing) {
        const auto current = find_installed(m.app.id);
        if (!current || current->to_json() != existing->to_json() || !detail::installation_folder_missing(*current))
            throw Error(ExitCode::AlreadyInstalled, "the installation changed while the setup was open; restart the setup");
    }
    detail::OperationLog oplog(ctx.events, detail::operation_log_path(r.scope, m.app.id, "install"));
    EventSink&           ev = oplog.events();
    ev.start("install", m.app.id);
    Transaction::recover(r.scope, m.app.id, ev);
    for (const auto& d : loaded.diagnostics)
        if (d.severity == Diagnostic::Severity::Warning) ev.log(LogLevel::Warn, "manifest " + d.pointer + ": " + d.message);
    ev.log(LogLevel::Info, m.app.name + " " + r.version + " (" + std::string(to_string(r.scope)) + ", " + r.arch + ") -> " +
                               narrow(r.install_dir.wstring()));

    // Prerequisites are installed for good: they are not part of the transaction (docs/05 §5).
    const PrereqOutcome prereqs =
        ensure_prerequisites(m, r.options, r.arch, {req.install_prereqs, req.install_optional_prereqs, req.prereqs_decided}, ctx, ev);
    r.prerequisites = prereqs.records;
    if (prereqs.reboot_before_continue) {
        bool resumes = false;
        if (req.resume_after_restart) {
            try {
                if (const auto command = req.resume_after_restart()) {
                    run_once_at_next_login(r.scope, resume_entry_name(m.app.id), command->first, command->second);
                    resumes = true;
                    const std::string line = narrow(quote_argument(command->first.wstring()) + L" " + command->second);
                    ev.log(LogLevel::Info, "after the restart, at the next sign-in: " + line);
                }
            } catch (const std::exception& e) {
                ev.log(LogLevel::Warn, std::string("the installation cannot go on by itself after the restart: ") + e.what());
            }
        }
        std::string message = "prerequisites installed: restart Windows, then run the installation of " + m.app.name + " again";
        if (resumes)
            message = "prerequisites installed: restart Windows, the installation of " + m.app.name + " goes on by itself when you sign in again";
        return {{"code", static_cast<int>(ExitCode::SuccessRebootRequired)},
                {"status", "reboot_required"},
                {"app_id", m.app.id},
                {"installed", false},
                {"resumes_after_restart", resumes},
                {"message", message}};
    }
    // Installed now (by hand, or this is the resumed run): the entry of an earlier restart has no use.
    try {
        cancel_run_once(r.scope, resume_entry_name(m.app.id));
    } catch (const std::exception&) {
    }

    detail::HookContext hc = detail::hook_context(r, "install", ctx);
    Transaction         tx(r.scope, m.app.id, "install");
    try {
        // Package.
        const fs::path payload =
            detail::obtain_payload({req.payload, req.payload_sha256}, m, r.scope, r.version, r.arch, ctx, ev);
        r.payload = {narrow(payload.filename().wstring()), sha256_file(payload), fs::file_size(payload)};
        const uint64_t total  = check_archive(payload, m, r.components);
        const uint64_t needed = total + total / 10 + (10ull << 20);
        if (free_disk_space(r.install_dir) < needed)
            throw Error(ExitCode::DiskSpace, "not enough disk space (" + std::to_string(needed >> 20) + " MB needed)");
        ctx.cancel.throw_if_cancelled();

        // A previous installation made by another installer.
        if (!existing) detail::run_legacy(m, vars, hc, ctx, ev);

        // Extract next to the destination, then move into place.
        fs::path staging = r.install_dir;
        staging += L".cy-staging";
        std::vector<std::string> errors;
        remove_tree(staging, errors);
        tx.undo_remove_tree(staging);

        ev.step("extract", StepStatus::Start, "Extracting files");
        const auto files = extract_archive(
            payload, staging,
            [&](uint64_t cur, uint64_t tot) {
                ev.progress("extract", cur, tot);
                return !ctx.cancel.cancelled();
            },
            [&](const std::string& path) { return detail::file_selected(m, path, r.components); });
        ev.step("extract", StepStatus::Done);
        for (const auto& f : files) r.files.push_back({f.path, f.sha256, f.size, detail::component_of(m, f.path)});
        ctx.cancel.throw_if_cancelled();

        // The files are still in the extraction folder: {install_dir} designates it for this hook, so
        // that a script of the package ("{install_dir}/_hooks/...") is found.
        {
            Variables staged = vars;
            staged.set_path("install_dir", staging);
            detail::run_hook("pre_install", m, staged, hc, staging, ev);
        }

        ev.step("apply", StepStatus::Start, "Installing files");
        fs::create_directories(r.install_dir.parent_path());
        std::error_code ec;
        if (reuse) {
            // The folder holds files that are not the setup's to delete: each file of the package takes
            // its place (one with the same name is put back if the installation fails), the rest
            // is not touched, and a rollback removes only what was added.
            ev.log(LogLevel::Warn, path_to_utf8(r.install_dir) + " already holds files of " + m.app.name + ": installing over them");
            const fs::path backup = detail::sibling(r.install_dir, L".cy-backup");
            for (const auto& f : files) {
                const fs::path target = r.install_dir / path_from_utf8(f.path);
                tx.backup_and_remove(target, backup);
                for (fs::path d = target.parent_path(); path_is_within(d, r.install_dir) && !path_equals(d, r.install_dir) && !fs::exists(d, ec);
                     d = d.parent_path())
                    tx.undo_remove_dir_if_empty(d);
                fs::create_directories(target.parent_path());
                move_path(staging / path_from_utf8(f.path), target);
                tx.undo_delete_file(target);
            }
            std::vector<std::string> leftovers;
            remove_tree(staging, leftovers);
        } else {
            if (fs::exists(r.install_dir, ec)) fs::remove(r.install_dir);   // empty (checked above)
            move_path(staging, r.install_dir);
            tx.undo_remove_tree(r.install_dir);
        }

        detail::copy_engine(req.engine_dir.empty() ? current_executable().parent_path() : req.engine_dir,
                            req.manifest_file, r.install_dir / kEngineFolder, tx);
        detail::create_option_folders(m, r.options, r, tx);
        ev.step("apply", StepStatus::Done);

        // Integration.
        ev.step("integrate", StepStatus::Start, "Creating shortcuts and registering the application");
        apply_integrations({m, vars, r.options, r.scope, ctx.lang}, r.integrations, tx, ev);
        r.integrations.push_back(detail::register_uninstall_entry(m, r, tx));
        if (existing) detail::remove_obsolete_integrations(r, existing->integrations, r.integrations, tx, ev);
        ev.step("integrate", StepStatus::Done);

        // State.
        ev.step("finalize", StepStatus::Start, "Saving installation state");
        r.updated_at = utc_now_iso8601();
        r.installed_at = existing ? existing->installed_at : r.updated_at;
        r.engine_version              = std::string(kEngineVersion);
        r.engine_protocol             = kProtocol;
        r.manifest_sha256             = sha256_file(req.manifest_file);
        r.publisher_key               = m.signing.publisher_key;
    r.signing = m.signing;
        detail::write_app_install_json(r, tx);

        hc = detail::hook_context(r, "install", ctx);
        detail::run_hook("post_install", m, vars, hc, r.install_dir, ev);

        if (existing) detail::save_receipt_tx(r, tx);
        else {
            save_receipt(r);
            tx.undo_delete_file(receipt_path(r.scope, r.app_id));
        }
        tx.commit();
        detail::forget_former_folder(r.scope, r.app_id);
        ev.step("finalize", StepStatus::Done);

        const std::string message = m.app.name + " " + r.version + " installed in " + narrow(r.install_dir.wstring()) +
                                    (prereqs.reboot_required ? " (restart Windows to finish installing the prerequisites)" : "");
        return {{"code", prereqs.reboot_required ? static_cast<int>(ExitCode::SuccessRebootRequired) : 0},
                {"reboot_required", prereqs.reboot_required},
                {"prerequisites", r.prerequisites},
                {"status", "ok"},
                {"app_id", m.app.id},
                {"version", r.version},
                {"scope", to_string(r.scope)},
                {"install_dir", path_to_utf8(r.install_dir)},
                {"components", r.components},
                {"main_executable", path_to_utf8(r.install_dir / path_from_utf8(m.target().main_executable))},
                {"log", path_to_utf8(oplog.path())},
                {"message", message}};
    } catch (const Error& e) {
        ev.log(LogLevel::Error, e.what());
        ev.log(LogLevel::Info, "rolling back changes");
        if (!tx.rollback(ev))
            throw Error(ExitCode::RollbackFailed,
                        std::string(e.what()) + " (rollback incomplete, see " + path_to_utf8(oplog.path()) + ")");
        throw;
    } catch (const std::exception& e) {
        ev.log(LogLevel::Error, e.what());
        tx.rollback(ev);
        throw Error(ExitCode::Error, e.what());
    }
}

} // namespace cyi
