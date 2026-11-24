#include "hooks.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"
#include "sys.hpp"

#include <algorithm>

namespace cyi::detail {

using json = nlohmann::json;

namespace {

// Refuses registry keys that are too generic to be deleted (docs/09-security.md §5, registry flavour).
void check_registry_deletable(const RegistryLocation& loc)
{
    std::vector<std::string> parts;
    size_t                   start = 0;
    while (start <= loc.key.size()) {
        size_t end = loc.key.find('/', start);
        if (end == std::string::npos) end = loc.key.size();
        if (end > start) parts.push_back(to_lower_ascii(loc.key.substr(start, end - start)));
        start = end + 1;
    }
    // In sandbox mode the key is prefixed by "Software/CyInstaller-Sandbox/<hive>".
    size_t skip = 0;
    if (parts.size() >= 3 && parts[0] == "software" && parts[1] == "cyinstaller-sandbox") skip = 3;
    const size_t depth = parts.size() - skip;
    const bool   microsoft = depth >= 2 && parts[skip] == "software" && parts[skip + 1] == "microsoft";
    if (depth < 3 || (microsoft && depth < 6))
        throw Error(ExitCode::InvalidManifest, "refusing to delete the generic registry key " + loc.hive + "/" + loc.key);
}

void copy_tree(const fs::path& from, const fs::path& to, bool overwrite)
{
    fs::create_directories(to);
    for (const auto& entry : fs::recursive_directory_iterator(from)) {
        const fs::path target = to / fs::relative(entry.path(), from);
        if (entry.is_directory()) {
            fs::create_directories(target);
        } else if (overwrite || !fs::exists(target)) {
            fs::create_directories(target.parent_path());
            fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing);
        }
    }
}

void migrate(const LegacyAction& a, const Variables& vars, const ProtectedFolders& pf, const AppIdentity& app,
             EventSink& events)
{
    const fs::path from = vars.resolve_path(a.from);
    const fs::path to   = vars.resolve_path(a.to);
    std::error_code ec;
    if (!fs::exists(from, ec)) return;

    if (a.mode == "move_if_target_empty") {
        if (fs::exists(to, ec) && !is_directory_empty(to)) {
            events.log(LogLevel::Info, "migration skipped: " + path_to_utf8(to) + " is not empty");
            return;
        }
        if (fs::exists(to, ec)) fs::remove(to);
        fs::create_directories(to.parent_path());
        bool moved = false;
        try {
            moved = sys::rename_path(from, to, false);
        } catch (const Error&) {   // anything else: copy below
        }
        if (moved) {
            events.log(LogLevel::Info, "migrated " + path_to_utf8(from) + " -> " + path_to_utf8(to));
            return;
        }
        copy_tree(from, to, true);   // different volume
    } else {
        copy_tree(from, to, a.mode == "merge_overwrite");
    }

    const DeleteDecision d = check_deletable(from, pf, app);
    if (!d.allowed) {
        events.log(LogLevel::Warn, "migrated, but the old folder is kept: " + d.reason);
        return;
    }
    std::vector<std::string> errors;
    remove_tree(from, errors);
    for (const auto& e : errors) events.log(LogLevel::Warn, e);
    events.log(LogLevel::Info, "migrated " + path_to_utf8(from) + " -> " + path_to_utf8(to));
}

void run_uninstaller(const LegacyAction& a, const Variables& vars, EventSink& events)
{
    fs::path     exe;
    std::wstring args;
    if (!a.from_registry.empty()) {
        const RegistryLocation loc = registry_location_absolute(vars.resolve(a.from_registry));
        auto command = registry_get_string(loc, "QuietUninstallString");
        if (!command || command->empty()) command = registry_get_string(loc, "UninstallString");
        if (!command || command->empty()) {
            events.log(LogLevel::Info, "old uninstaller not registered anymore: skipped");
            return;
        }
        std::tie(exe, args) = split_command_line(widen(*command));
    } else {
        exe = vars.resolve_path(a.path);
    }
    for (const auto& arg : a.args) args += (args.empty() ? L"" : L" ") + quote_argument(widen(vars.resolve(arg)));

    std::error_code ec;
    if (!fs::exists(exe, ec)) {
        events.log(LogLevel::Info, "old uninstaller not found (" + path_to_utf8(exe) + "): skipped");
        return;
    }
    events.log(LogLevel::Info, "running the previous uninstaller: " + path_to_utf8(exe));
    RunOptions opts;
    opts.timeout   = std::chrono::seconds(a.timeout_s);
    opts.on_output = [&](const std::string& line) { events.log(LogLevel::Debug, "  " + line); };
    const RunResult r = run_captured(exe, args, opts);
    if (r.timed_out) throw Error(ExitCode::Error, "the previous uninstaller timed out");
    if (r.exit_code != 0) throw Error(ExitCode::Error, "the previous uninstaller returned " + std::to_string(r.exit_code));
}

void delete_path(const LegacyAction& a, const Variables& vars, const ProtectedFolders& pf, const AppIdentity& app,
                 EventSink& events)
{
    const fs::path p = vars.resolve_path(a.path);
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    const DeleteDecision d = check_deletable(p, pf, app);
    if (!d.allowed) throw Error(ExitCode::Error, "not deleting " + path_to_utf8(p) + ": " + d.reason);
    std::vector<std::string> errors;
    remove_tree(p, errors);
    if (!errors.empty()) throw Error(ExitCode::Error, errors.front());
    events.log(LogLevel::Info, "deleted " + path_to_utf8(p));
}

void delete_shortcut(const LegacyAction& a, const Variables& vars, EventSink& events)
{
    const fs::path    p   = vars.resolve_path(a.path);
    const std::string ext = to_lower_ascii(narrow(p.extension().wstring()));
    if (ext != ".lnk" && ext != ".url" && ext != ".desktop") throw Error(ExitCode::InvalidManifest, "not a shortcut: " + path_to_utf8(p));
    std::error_code ec;
    std::string     error;
    if (fs::exists(p, ec) && sys::delete_file(p, error)) events.log(LogLevel::Info, "deleted " + path_to_utf8(p));
}

void delete_registry(const LegacyAction& a, const Variables& vars, EventSink& events)
{
    const RegistryLocation loc = registry_location_absolute(vars.resolve(a.key));
    check_registry_deletable(loc);
    if (!registry_key_exists(loc)) return;
    delete_registry_key(loc);
    events.log(LogLevel::Info, "deleted registry key " + a.key);
}

std::string describe(const LegacyAction& a)
{
    if (a.type == "run_uninstaller") return "run the previous uninstaller";
    if (a.type == "migrate") return "move " + a.from + " to " + a.to;
    if (a.type == "delete_path") return "delete " + a.path;
    if (a.type == "delete_shortcut") return "delete shortcut " + a.path;
    if (a.type == "delete_registry") return "delete registry key " + a.key;
    return "run " + a.run;
}

} // namespace

bool legacy_detected(const Manifest& m, const Variables& vars)
{
    for (const auto& d : m.legacy.detect) {
        try {
            if (d.type == "registry_key") {
                if (registry_key_exists(registry_location_absolute(vars.resolve(d.key)))) return true;
            } else if (d.type == "registry_value") {
                const RegistryLocation loc = registry_location_absolute(vars.resolve(d.key));
                if (!registry_value_exists(loc, d.name)) continue;
                if (d.equals.is_null()) return true;
                const auto value = registry_get_string(loc, d.name);
                if (value && d.equals.is_string() && *value == d.equals.get<std::string>()) return true;
            } else if (d.type == "path") {
                std::error_code ec;
                if (fs::exists(vars.resolve_path(d.path), ec)) return true;
            }
        } catch (const Error&) {
            // An unresolvable rule simply does not match.
        }
    }
    return false;
}

void run_legacy(const Manifest& m, const Variables& vars, const HookContext& hc, OperationContext& ctx,
                EventSink& events)
{
    if (m.legacy.empty() || !legacy_detected(m, vars)) return;

    events.step("legacy", StepStatus::Start, "Cleaning up a previous installation");
    for (const auto& a : m.legacy.actions) events.log(LogLevel::Info, "  - " + describe(a));
    if (ctx.prompt.interactive() && !ctx.assume_yes &&
        !ctx.prompt.confirm("A previous installation was found. Clean it up?", true)) {
        events.step("legacy", StepStatus::Skipped);
        return;
    }

    const ProtectedFolders pf = protected_folders(hc.scope);
    const AppIdentity      app{m.app.id, m.app.name, m.app.file_name};
    for (const auto& a : m.legacy.actions) {
        try {
            if (a.type == "run_uninstaller") run_uninstaller(a, vars, events);
            else if (a.type == "migrate") migrate(a, vars, pf, app, events);
            else if (a.type == "delete_path") delete_path(a, vars, pf, app, events);
            else if (a.type == "delete_shortcut") delete_shortcut(a, vars, events);
            else if (a.type == "delete_registry") delete_registry(a, vars, events);
            else if (a.type == "hook") {
                HookDef h;
                h.run        = a.run;
                h.args       = a.args;
                h.timeout_s  = a.timeout_s;
                h.elevated   = a.elevated;
                h.on_failure = "rollback";   // failures are handled below
                run_hook_def("legacy", h, vars, hc, fs::temp_directory_path(), events);
            }
        } catch (const std::exception& e) {
            if (a.on_failure == "abort") throw Error(ExitCode::Error, "previous installation cleanup failed: " + std::string(e.what()));
            events.log(LogLevel::Warn, describe(a) + ": " + e.what());
        }
    }
    events.step("legacy", StepStatus::Done);
}

void clean_legacy_leftovers(const Manifest& m, const Variables& vars, const ProtectedFolders& pf,
                            const AppIdentity& app, EventSink& events)
{
    for (const auto& a : m.legacy.actions) {
        try {
            if (a.type == "delete_path") delete_path(a, vars, pf, app, events);
            else if (a.type == "delete_shortcut") delete_shortcut(a, vars, events);
            else if (a.type == "delete_registry") delete_registry(a, vars, events);
        } catch (const std::exception& e) {
            events.log(LogLevel::Warn, describe(a) + ": " + e.what());
        }
    }
}

} // namespace cyi::detail
