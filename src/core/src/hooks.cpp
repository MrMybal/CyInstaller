#include "hooks.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"

#include <fstream>

namespace cyi::detail {

using json = nlohmann::json;

namespace {

std::vector<std::pair<std::wstring, std::wstring>> hook_environment(const HookContext& hc, const fs::path& options_file)
{
    std::vector<std::pair<std::wstring, std::wstring>> env = {
        {L"CYI_OPERATION", widen(hc.operation)},
        {L"CYI_APP_ID", widen(hc.app_id)},
        {L"CYI_VERSION", widen(hc.version)},
        {L"CYI_PREVIOUS_VERSION", widen(hc.previous_version)},
        {L"CYI_INSTALL_DIR", hc.install_dir.wstring()},
        {L"CYI_CONFIG_DIR", hc.paths.config.wstring()},
        {L"CYI_DATA_DIR", hc.paths.data.wstring()},
        {L"CYI_CACHE_DIR", hc.paths.cache.wstring()},
        {L"CYI_LOGS_DIR", hc.paths.logs.wstring()},
        {L"CYI_OPTIONS_FILE", options_file.wstring()},
        {L"CYI_SCOPE", widen(to_string(hc.scope))},
        {L"CYI_UI", widen(hc.ui)},
        {L"CYI_CLEAN", hc.clean ? L"1" : L"0"},
    };
    return env;
}

// Program + arguments for a hook file, depending on its extension (platform: script_command).
std::pair<fs::path, std::wstring> hook_command(const fs::path& file, const std::vector<std::string>& args,
                                               const Variables& vars)
{
    // A .cmd/.bat script is run by cmd.exe, which cuts an unquoted argument at & | < > ^ ( ):
    // such an argument ("C:\R&D\Data") is always put between quotes.
    const std::string ext    = to_lower_ascii(path_to_utf8(file.extension()));
    const bool        by_cmd = ext == ".cmd" || ext == ".bat";
    std::wstring      extra;
    for (const auto& a : args) {
        const std::wstring value  = widen(vars.resolve(a));
        std::wstring       quoted = quote_argument(value);
        if (by_cmd && quoted == value && value.find_first_of(L"&|<>^()") != std::wstring::npos)
            quoted = L"\"" + value + (value.back() == L'\\' ? L"\\" : L"") + L"\"";
        extra += (extra.empty() ? L"" : L" ") + quoted;
    }
    return script_command(file, extra);
}

} // namespace

void run_hook_def(std::string_view label, const HookDef& hook, const Variables& vars, const HookContext& hc,
                  const fs::path& working_dir, EventSink& events)
{
    const auto fail = [&](const std::string& why) {
        const std::string msg = "hook " + std::string(label) + " failed: " + why;
        if (hook.on_failure == "rollback") throw Error(ExitCode::HookFailed, msg);
        events.log(hook.on_failure == "warn" ? LogLevel::Warn : LogLevel::Debug, msg);
    };

    const fs::path file = vars.resolve_path(hook.run);
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        // An uninstallation is never blocked by a hook whose file is gone (damaged installation).
        if (hc.operation == "uninstall") {
            events.log(LogLevel::Warn, "hook " + std::string(label) + " skipped: file not found: " + path_to_utf8(file));
            return;
        }
        return fail("file not found: " + path_to_utf8(file));
    }

    events.step("hooks", StepStatus::Start, "Running " + std::string(label));

    // Options and components, for the hook to read.
    const fs::path tmp = create_unique_directory(fs::temp_directory_path(), L"cyinstall-hook-");
    const fs::path options_file = tmp / L"options.json";
    write_json_atomic(options_file, {{"schema_version", 1}, {"app_id", hc.app_id}, {"options", hc.options},
                                     {"components", hc.components}});

    const auto env       = hook_environment(hc, options_file);
    const auto [exe, args] = hook_command(file, hook.args, vars);

    RunResult result;
    try {
        if (hook.elevated) {
            // An elevated process does not inherit our environment: a wrapper script sets it.
            const auto [wrapper, wrapper_args] = environment_wrapper(tmp, exe, args, working_dir, env);
            result = run_elevated(wrapper, wrapper_args, working_dir, std::chrono::seconds(hook.timeout_s), hook.hidden);
        } else {
            RunOptions opts;
            opts.working_dir = working_dir;
            opts.environment = env;
            opts.timeout     = std::chrono::seconds(hook.timeout_s);
            opts.hidden      = hook.hidden;
            opts.on_output   = [&](const std::string& line) { events.log(LogLevel::Info, "  [" + std::string(label) + "] " + line); };
            result           = run_captured(exe, args, opts);
        }
    } catch (const Error& e) {
        std::vector<std::string> errors;
        remove_tree(tmp, errors);
        return fail(e.what());
    }
    std::vector<std::string> errors;
    remove_tree(tmp, errors);

    if (result.timed_out) return fail("timed out after " + std::to_string(hook.timeout_s) + " s");
    if (result.exit_code != 0) return fail("exit code " + std::to_string(result.exit_code));
    events.step("hooks", StepStatus::Done);
}

void run_hook(std::string_view name, const Manifest& manifest, const Variables& vars, const HookContext& hc,
              const fs::path& working_dir, EventSink& events)
{
    if (const HookDef* hook = manifest.find_hook(name)) run_hook_def(name, *hook, vars, hc, working_dir, events);
}

} // namespace cyi::detail
