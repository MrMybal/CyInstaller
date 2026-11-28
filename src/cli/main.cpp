// cyinstall.exe — CyInstaller command line (docs/07-cli.md).

#include "console_prompt.hpp"
#include "relocation.hpp"

#include <cyi/context.hpp>
#include <cyi/error.hpp>
#include <cyi/events.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/manifest.hpp>
#include <cyi/operations.hpp>
#include <cyi/security.hpp>
#include <cyi/github_publish.hpp>
#include <ctime>
#include <cyi/platform.hpp>
#include <cyi/prompt_relay.hpp>
#include <cyi/release.hpp>
#include <cyi/setup_package.hpp>
#include <cyi/signing.hpp>
#include <cyi/state.hpp>
#include <cyi/portable.hpp>
#include <cyi/debian.hpp>
#include <cyi/update.hpp>
#include <cyi/text.hpp>
#include <cyi/version.hpp>

#include <CLI11.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#endif

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <memory>
#include <set>
#include <thread>

using namespace cyi;
using json = nlohmann::json;

namespace {

CancellationToken g_cancel;

#ifdef _WIN32
BOOL WINAPI on_console_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        g_cancel.cancel();
        return TRUE;
    }
    return FALSE;
}

// The named event `Local\CyInstaller-Cancel-<pid>` of the first cyinstall process cancels the
// operation: for a program that started cyinstall without a console (no Ctrl+C to send). The copies
// that process starts wait on the same event (--cancel-event).
std::wstring g_cancel_event_argument;

void watch_cancel_event(const std::wstring& name)
{
    const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    if (!event) return;
    std::thread([event] {
        if (WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0) g_cancel.cancel();
    }).detach();
}
#else
extern "C" void on_signal(int) { g_cancel.cancel(); }
#endif

struct GlobalOptions {
    bool        json_output     = false;
    bool        quiet           = false;
    bool        verbose         = false;
    bool        non_interactive = false;
    bool        yes             = false;
    std::string log_file;
    std::string lang;
    std::string scope;
    std::string portable_dir;
    std::string relocated;   // internal
    std::string cancel_event;        // internal: name of the event that cancels the operation (Windows)
    bool        delegated = false;   // internal
    bool        elevated_child = false;   // internal: started elevated by another cyinstall.exe
    std::string event_file;               // internal: JSON events go to this file (elevated child)
    std::string prompt_dir;               // internal: questions go to the console that started it (elevated child)
    bool        no_elevate = false;
};

std::optional<Scope> parse_scope(const std::string& s)
{
    if (s.empty()) return std::nullopt;
    if (auto sc = scope_from_string(s)) return sc;
    throw Error(ExitCode::InvalidArgs, "invalid scope \"" + s + "\" (expected user or machine)");
}

std::set<PathCategory> parse_categories(const std::vector<std::string>& items, const char* option)
{
    std::set<PathCategory> out;
    for (const auto& item : items) {
        auto c = path_category_from_string(item);
        if (!c || *c == PathCategory::Install || *c == PathCategory::Cache || *c == PathCategory::Logs)
            throw Error(ExitCode::InvalidArgs, std::string("invalid value for ") + option + ": " + item +
                                                   " (expected config, data or user_files)");
        out.insert(*c);
    }
    return out;
}

// Option values from --options <file> and --set key=value (the latter wins).
json collect_options(const std::string& file, const std::vector<std::string>& sets)
{
    json values = json::object();
    if (!file.empty()) {
        const json doc = read_json_file(path_from_utf8(file));
        if (doc.is_object() && doc.contains("options")) {   // answer file (schema/options.schema.json)
            for (const auto& [key, _] : doc.items())
                if (key != "$schema" && key != "schema_version" && key != "app_id" && key != "options" && key != "components")
                    throw Error(ExitCode::InvalidArgs, file + ": unknown key \"" + key + "\"");
            if (doc.value("schema_version", 1) != 1)
                throw Error(ExitCode::InvalidArgs, file + ": unknown schema_version " + doc["schema_version"].dump());
        }
        values = doc.is_object() && doc.contains("options") ? doc["options"] : doc;   // answer file or plain object
        if (!values.is_object()) throw Error(ExitCode::InvalidArgs, file + ": options must be a JSON object");
    }
    for (const auto& s : sets) {
        const size_t eq = s.find('=');
        if (eq == std::string::npos || eq == 0) throw Error(ExitCode::InvalidArgs, "--set expects key=value, got \"" + s + "\"");
        const std::string key = s.substr(0, eq), text = s.substr(eq + 1);
        json              v;
        if (text == "true" || text == "false") v = text == "true";
        else {
            try {
                size_t          used = 0;
                const long long n    = std::stoll(text, &used);
                v = used == text.size() ? json(n) : json(text);
            } catch (...) {
                v = text;
            }
        }
        values[key] = v;
    }
    return values.empty() ? json() : values;
}

// --components wins; otherwise the "components" of an answer file (--options), if it has some.
std::optional<std::vector<std::string>> component_list(const std::vector<std::string>& items, bool given,
                                                       const std::string& options_file = {})
{
    if (given) return items;
    if (options_file.empty()) return std::nullopt;
    const json doc = read_json_file(path_from_utf8(options_file));
    if (!doc.is_object() || !doc.contains("options") || !doc.contains("components")) return std::nullopt;
    const json& list = doc["components"];
    if (!list.is_array() || !std::all_of(list.begin(), list.end(), [](const json& c) { return c.is_string(); }))
        throw Error(ExitCode::InvalidArgs, options_file + ": components must be a list of component ids");
    return list.get<std::vector<std::string>>();
}

// Everything a command needs to report its progress and ask questions.
class Session {
public:
    Session(const GlobalOptions& g, bool force_interactive)
    {
        if (!g.event_file.empty()) {
            events_out_ = std::make_unique<std::ofstream>(path_from_utf8(g.event_file), std::ios::binary | std::ios::app);
            sink_       = std::make_unique<JsonEventSink>(events_out_.get());
        } else if (g.json_output) {
            sink_ = std::make_unique<JsonEventSink>();
        } else {
            sink_ = std::make_unique<TextEventSink>(g.quiet, g.verbose, g.lang.empty() ? ui_language() : g.lang);
        }
        tee_.add(sink_.get());
        if (!g.log_file.empty()) {
            file_ = std::make_unique<FileEventSink>(path_from_utf8(g.log_file).wstring());
            tee_.add(file_.get());
        }

        // An elevated copy asks its questions through the console that started it (--prompt-dir).
        interactive_ = !g.prompt_dir.empty() ||
                       (g.event_file.empty() &&
                        (force_interactive || (!g.json_output && !g.non_interactive && !g.quiet && cli::stdin_is_console())));
        if (!g.prompt_dir.empty()) prompt_ = std::make_unique<RelayPrompt>(path_from_utf8(g.prompt_dir));
        else if (interactive_) prompt_ = std::make_unique<cli::ConsolePrompt>(g.lang.empty() ? ui_language() : g.lang);
        else prompt_ = std::make_unique<NonInteractivePrompt>(g.yes);

        ctx_ = std::make_unique<OperationContext>(OperationContext{tee_, *prompt_, g_cancel, g.yes,
                                                                   g.lang.empty() ? ui_language() : g.lang});
    }

    EventSink&        events() { return tee_; }
    OperationContext& ctx() { return *ctx_; }
    bool              interactive() const { return interactive_; }

private:
    std::unique_ptr<std::ofstream>    events_out_;
    std::unique_ptr<EventSink>        sink_;
    std::unique_ptr<FileEventSink>    file_;
    TeeEventSink                      tee_;
    std::unique_ptr<Prompt>           prompt_;
    std::unique_ptr<OperationContext> ctx_;
    bool                              interactive_ = false;
};

json receipt_summary(const Receipt& r)
{
    return {{"app_id", r.app_id},     {"name", r.name},       {"version", r.version},
            {"scope", to_string(r.scope)}, {"portable", r.portable}, {"channel", r.channel}, {"install_dir", path_to_utf8(r.install_dir)},
            {"components", r.components}, {"installed_at", r.installed_at}, {"updated_at", r.updated_at},
            {"source", {{"github", r.github}}}};
}

int report_error(EventSink& events, ExitCode code, const std::string& message);

// Runs this command again in an elevated, hidden copy that writes its events to a file, then shows
// them here as they come, as if they were ours (docs/05-installer.md §12). From an interactive console,
// its questions are asked here (--prompt-dir, RelayPrompt); otherwise it is non-interactive (--yes is
// passed along only if given).
int run_elevated_copy(Session& session, const ElevationRequired& e)
{
    EventSink& ev = session.events();
    ev.log(LogLevel::Info, std::string(e.what()) + ": asking for administrator rights");
    const fs::path dir    = create_unique_directory(fs::temp_directory_path(), L"cyinstall-elevated-");
    const fs::path events = dir / L"events.jsonl";
    struct Cleanup {
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> errors;
            remove_tree(dir, errors);
        }
    } cleanup{dir};
    const bool         relay     = session.interactive();
    const fs::path     questions = dir / L"questions";
    if (relay) prepare_prompt_relay(questions);
    std::wstring args = current_arguments() + L" --elevated-child " +
                        (relay ? L"--prompt-dir " + quote_argument(questions.wstring()) : std::wstring(L"--non-interactive")) +
                        L" --event-file " + quote_argument(events.wstring());
#ifdef _WIN32
    if (args.find(L"--cancel-event") == std::wstring::npos) args += g_cancel_event_argument;
#endif
    // Its events are shown as they come (complete lines only), and its questions answered here.
    bool        has_result = false;
    std::string pending;
    uint64_t    offset = 0;
    const auto  show_events = [&] {
        std::ifstream in(events, std::ios::binary);
        if (!in) return;
        in.seekg(static_cast<std::streamoff>(offset));
        std::string more((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        offset += more.size();
        pending += more;
        const size_t end = pending.rfind('\n');
        if (end == std::string::npos) return;
        const std::string complete = pending.substr(0, end + 1);
        pending.erase(0, end + 1);
        has_result = has_result || complete.find("\"type\":\"result\"") != std::string::npos;
        std::istringstream lines(complete);
        replay_json_events(lines, ev);
    };
    int next_question = 0;
    int code          = 0;
    try {
        code = start_elevated(current_executable(), args, fs::current_path(), true, true, [&] {
            show_events();
            if (relay) answer_relayed_questions(questions, session.ctx().prompt, next_question);
        });
    } catch (const Error& denied) {
        return report_error(ev, denied.code(), denied.what());
    }
    show_events();
    if (!has_result) return report_error(ev, ExitCode::Error, "the elevated copy ended without a result (exit code " + std::to_string(code) + ")");
    return code;
}

// A secret key from a file, else from an environment variable (both optional), without the line end.
std::string read_secret_key(const std::string& file, const char* env_name)
{
    std::string key;
    if (!file.empty()) {
        const auto bytes = read_file_bytes(path_from_utf8(file));
        key.assign(bytes.begin(), bytes.end());
    } else if (env_name) {
        key = env_var(env_name).value_or("");
    }
    while (!key.empty() && (key.back() == '\n' || key.back() == '\r' || key.back() == ' ')) key.pop_back();
    return key;
}

int finish(Session& s, const json& result)
{
    s.events().result(result);
    return result.value("code", 0);
}

// --- Commands -----------------------------------------------------------------------------------

int cmd_info(Session& s, const GlobalOptions& g, const std::string& app_id)
{
    json r = {{"code", 0},
              {"status", "ok"},
              {"engine_version", kEngineVersion},
              {"protocol", kProtocol},
              {"executable", path_to_utf8(current_executable())},
              {"elevated", is_elevated()},
              {"arch", system_arch()}};
    r["security_modes"] = {"ed25519", "root", "sigstore", "cosign", "github"};
    if (auto sb = sandbox_root()) r["sandbox"] = path_to_utf8(*sb);

    std::string text = "CyInstaller " + std::string(kEngineVersion) + " (protocol " + std::to_string(kProtocol) + ")";
    if (r.contains("sandbox")) text += "\nsandbox: " + r["sandbox"].get<std::string>();
    if (!app_id.empty()) {
        auto receipt = find_installed(app_id, parse_scope(g.scope));
        if (!receipt) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
        r["app"] = receipt_summary(*receipt);
        text += "\n" + receipt->name + " " + receipt->version + " (" + std::string(to_string(receipt->scope)) +
                ") in " + narrow(receipt->install_dir.wstring());
    }
    r["message"] = text;
    return finish(s, r);
}

int cmd_list(Session& s, const GlobalOptions& g)
{
    json        apps = json::array();
    std::string text;
    for (Scope scope : {Scope::User, Scope::Machine}) {
        if (auto only = parse_scope(g.scope); only && *only != scope) continue;
        for (const auto& r : list_receipts(scope)) {
            apps.push_back(receipt_summary(r));
            text += r.app_id + "  " + r.version + "  (" + std::string(to_string(r.scope)) + ")  " +
                    narrow(r.install_dir.wstring()) + "\n";
        }
    }
    if (apps.empty()) text = "No application installed by CyInstaller.";
    else text.pop_back();
    return finish(s, {{"code", 0}, {"status", "ok"}, {"apps", apps}, {"message", text}});
}

int cmd_manifest_validate(Session& s, const std::string& file)
{
    const auto result = load_manifest_file(path_from_utf8(file));
    json       diags  = json::array();
    for (const auto& d : result.diagnostics) {
        const bool err = d.severity == Diagnostic::Severity::Error;
        diags.push_back({{"severity", err ? "error" : "warning"}, {"pointer", d.pointer}, {"message", d.message}});
        s.events().log(err ? LogLevel::Error : LogLevel::Warn, (d.pointer.empty() ? "/" : d.pointer) + ": " + d.message);
    }
    if (!result.ok())
        return finish(s, {{"code", static_cast<int>(ExitCode::InvalidManifest)},
                          {"status", "error"},
                          {"error", exit_code_name(ExitCode::InvalidManifest)},
                          {"diagnostics", diags},
                          {"message", "the manifest is invalid"}});
    return finish(s, {{"code", 0},
                      {"status", "ok"},
                      {"app_id", result.manifest->app.id},
                      {"diagnostics", diags},
                      {"message", "manifest OK: " + result.manifest->app.id}});
}

Manifest manifest_for_options(const std::string& manifest_file, const std::string& app_id, const GlobalOptions& g,
                              Scope& scope)
{
    if (!manifest_file.empty()) {
        auto loaded = load_manifest_file(path_from_utf8(manifest_file));
        if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
        scope = parse_scope(g.scope).value_or(loaded.manifest->install.default_scope);
        return std::move(*loaded.manifest);
    }
    auto r = find_installed(app_id, parse_scope(g.scope));
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    scope       = r->scope;
    auto loaded = load_manifest_file(r->install_dir / kEngineFolder / L"cyinstaller.json");
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "the manifest copy of the installation is invalid");
    return std::move(*loaded.manifest);
}

int cmd_options(Session& s, const GlobalOptions& g, const std::string& manifest_file, const std::string& app_id,
                bool show, bool defaults, bool schema, const std::string& out_file)
{
    if (manifest_file.empty() == app_id.empty())
        throw Error(ExitCode::InvalidArgs, "options needs either --manifest <file> or --app <id>");
    if (int(show) + int(defaults) + int(schema) != 1)
        throw Error(ExitCode::InvalidArgs, "choose one of --show, --export-defaults or --schema");

    json document;
    if (show) {
        if (app_id.empty()) throw Error(ExitCode::InvalidArgs, "--show needs --app <id>");
        auto r = find_installed(app_id, parse_scope(g.scope));
        if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
        document = {{"schema_version", 1}, {"app_id", r->app_id}, {"options", r->options}, {"components", r->components}};
    } else {
        Scope          scope = Scope::User;
        const Manifest m     = manifest_for_options(manifest_file, app_id, g, scope);
        document = defaults ? option_defaults_document(m, scope)
                            : option_schema_document(m, g.lang.empty() ? ui_language() : g.lang);
    }

    if (!out_file.empty()) {
        write_json_atomic(path_from_utf8(out_file), document);
        return finish(s, {{"code", 0}, {"status", "ok"}, {"file", out_file}, {"message", "written to " + out_file}});
    }
    if (g.json_output) {
        json r       = {{"code", 0}, {"status", "ok"}, {"document", document}};
        return finish(s, r);
    }
    std::cout << document.dump(2) << "\n";
    return 0;
}

int report_error(EventSink& events, ExitCode code, const std::string& message)
{
    events.result({{"code", static_cast<int>(code)},
                   {"status", "error"},
                   {"error", exit_code_name(code)},
                   {"message", message}});
    return static_cast<int>(code);
}

// uninstall and repair replace or delete the engine copy: they run from a temporary copy.
fs::path g_setup_engine_dir;   // running as a setup: the clean engine copy extracted from it

// The commands of cyinstall: a setup run without one installs its application.
bool has_command(const std::vector<std::string>& args)
{
    static const std::set<std::string> commands = {
        "info", "list", "manifest", "install", "uninstall", "verify", "repair", "modify", "options", "check", "update",
        "prereq", "prereq-elevated", "rollback", "skip", "config", "keygen", "sign", "pack", "release", "release-manifest",
        "startup", "confirm", "release-sign", "release-sign-github", "trust"};
    // Options followed by a value: global ones, and those a setup accepts (`--choice modify` is no command).
    static const std::set<std::string> with_value = {"--log",     "--lang", "--scope",  "--relocated", "--event-file", "--dir", "--cancel-event",
                                                     "--options", "--set",  "--choice", "--capture-dir", "--setup-dir", "--prompt-dir"};
    for (size_t i = 1; i < args.size(); ++i)
        if (args[i] == "--help" || args[i] == "-h" || args[i] == "--version" || args[i] == "-v") return true;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.rfind("-", 0) == 0) {
            if (with_value.count(a)) ++i;   // its value
            continue;
        }
        return commands.count(a) > 0;   // the first positional argument is the command
    }
    return false;
}

// A setup (Linux: cyinstall with its package appended, setup_package_linux.cpp). Without a command
// it installs its application, or updates it when another version is installed; the same version
// answers ALREADY_INSTALLED (18). --silent: default options, no question.
struct SetupRun {
    fs::path dir;
    ~SetupRun()
    {
        std::vector<std::string> errors;
        if (!dir.empty()) remove_tree(dir, errors);
    }

    std::vector<std::string> arguments(const json& info, const std::vector<std::string>& args)
    {
        if (dir.empty()) dir = create_unique_directory(fs::temp_directory_path(), L"cyinstall-setup-");
        std::error_code     ec;   // already extracted for a window that could not open: used as is
        const EmbeddedSetup s = fs::exists(dir / L"files" / L"setup.json", ec) ? open_extracted_setup(dir / L"files")
                                                                              : extract_embedded_setup(dir);
        g_setup_engine_dir   = s.engine_dir;

        bool                     silent = false;
        std::vector<std::string> user;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--silent") silent = true;
            else if (args[i] != "--console") user.push_back(args[i]);
        }
        const std::string id = info.value("app_id", ""), version = info.value("version", "");
        const bool        online    = info.value("online", false);
        const auto        installed = find_installed(id);
        const auto        iv = installed ? SemVer::parse(installed->version) : std::nullopt, sv = SemVer::parse(version);

        std::vector<std::string> out = {args[0]};
        if (installed && !online && iv && sv && *iv != *sv) {
            out.insert(out.end(), {"update", "--app", id, "--from-package", path_to_utf8(s.payload), "--package-manifest",
                                   path_to_utf8(s.manifest), "--package-version", version});
        } else if (online) {
            out.insert(out.end(), {"install", "--repo", info.value("repo", ""), "--channel", info.value("channel", "stable")});
            if (silent) out.push_back("--defaults");
        } else {
            out.insert(out.end(), {"install", "--manifest", path_to_utf8(s.manifest), "--payload", path_to_utf8(s.payload), "--version", version});
            if (silent) out.push_back("--defaults");
        }
        if (silent) out.push_back("--non-interactive");
        out.insert(out.end(), user.begin(), user.end());
        return out;
    }
};

bool g_app_inferred = false;   // --app was deduced from the _cyinstall folder: give it to the relocated copy

std::optional<int> relocate_if_needed(const GlobalOptions& g, const std::string& app_id, std::optional<Scope> scope)
{
    if (!g.relocated.empty()) return std::nullopt;
    std::wstring passed_on;   // the cancellation event of this process is the one of its copy too
#ifdef _WIN32
    if (current_arguments().find(L"--cancel-event") == std::wstring::npos) passed_on = g_cancel_event_argument;
#endif
    if (auto receipt = find_installed(app_id, scope))
        return cli::run_relocated_if_needed(receipt->install_dir, (g_app_inferred ? L" --app " + quote_argument(widen(app_id)) : L"") +
                                            (g.portable_dir.empty() ? portable_argument() : L"") + passed_on);
    // No receipt (repair rebuilds it): this engine may still run from the installation folder.
    const fs::path engine_dir = current_executable().parent_path();
    if (engine_dir.filename() == kEngineFolder && app_id_of_engine(current_executable()) == app_id)
        return cli::run_relocated_if_needed(engine_dir.parent_path(), (g_app_inferred ? L" --app " + quote_argument(widen(app_id)) : L"") + passed_on);
    return std::nullopt;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** wargv)
{
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(on_console_ctrl, TRUE);

    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(narrow(wargv[i]));
#else
int main(int argc, char** cargv)
{
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::vector<std::string> args(cargv, cargv + argc);
#endif
    prepare_process();
    // Linux, as root for someone (pkexec, sudo): their CyInstaller folders stay theirs.
    struct GiveBack {
        ~GiveBack() { give_back_user_folders(); }
    } give_back;
    SetupRun setup_run;
    if (!has_command(args)) {
        try {
            if (auto info = embedded_setup_info()) {
                // With a display and the interface inside, the setup opens the wizard (like on Windows);
                // --silent, --json and --console keep it in the terminal.
                const bool console = std::any_of(args.begin() + 1, args.end(), [](const std::string& a) {
                    return a == "--silent" || a == "--json" || a == "--console";
                });
                const bool display = !env_var("DISPLAY").value_or("").empty() || !env_var("WAYLAND_DISPLAY").value_or("").empty();
                if (!console && display) {
                    setup_run.dir         = create_unique_directory(fs::temp_directory_path(), L"cyinstall-setup-");
                    const EmbeddedSetup s = extract_embedded_setup(setup_run.dir);
                    const fs::path      ui = s.engine_dir / exe_name("cyinstall-ui");
                    std::error_code     ec;
                    if (fs::exists(ui, ec)) {
                        std::wstring line = L"--setup-dir " + quote_argument(s.dir.wstring());
                        for (size_t i = 1; i < args.size(); ++i) line += L" " + quote_argument(widen(args[i]));
                        const int code = run_and_wait(ui, line, s.dir);
                        if (code != kSetupWindowUnavailable) return code;
                        // No window (display libraries missing, display unreachable): the terminal then.
                        std::cerr << "no window could be opened: the setup continues in the terminal\n";
                    }
                }
                args = setup_run.arguments(*info, args);
            }
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return static_cast<int>(ExitCode::IntegrityFailed);
        }
    }
    std::vector<const char*> argv;
    for (const auto& a : args) argv.push_back(a.c_str());

    GlobalOptions g;
    CLI::App      app{"CyInstaller - install, repair and update applications published on GitHub", "cyinstall"};
    app.set_version_flag("--version,-v", std::string(kEngineVersion));
    app.require_subcommand(1);
    app.fallthrough();
    app.add_flag("--json", g.json_output, "Machine output: one JSON object per line");
    app.add_flag("--quiet", g.quiet, "No output except errors");
    app.add_flag("--verbose", g.verbose, "More details");
    app.add_flag("--non-interactive", g.non_interactive, "Never ask questions");
    app.add_flag("--yes,-y", g.yes, "Answer yes to confirmations");
    app.add_option("--log", g.log_file, "Also write a detailed log to this file");
    app.add_option("--lang", g.lang, "Language for texts (fr, en)");
    app.add_option("--scope", g.scope, "user or machine");
    app.add_option("--portable-dir",g.portable_dir,"Portable application folder (normally inferred by its bundled updater)");
    app.add_option("--relocated", g.relocated)->group("");   // internal, docs/05-installer.md §11
    app.add_flag("--delegated", g.delegated)->group("");      // internal, docs/08-updater.md §4
    app.add_option("--cancel-event", g.cancel_event)->group("");   // internal: the cancellation event of the first process
    app.add_flag("--elevated-child", g.elevated_child)->group("");   // internal, docs/05-installer.md §12
    app.add_option("--event-file", g.event_file)->group("");         // internal
    app.add_option("--prompt-dir", g.prompt_dir)->group("");         // internal
    app.add_flag("--no-elevate", g.no_elevate, "Never ask for administrator rights (fail instead)");

    // info / list / manifest validate
    std::string info_app;
    auto*       info = app.add_subcommand("info", "Engine version, protocol and application state");
    info->add_option("--app", info_app, "Application id");
    auto*       list = app.add_subcommand("list", "Applications installed by CyInstaller");
    std::string manifest_file;
    auto*       manifest = app.add_subcommand("manifest", "Manifest tools");
    manifest->require_subcommand(1);
    auto* validate = manifest->add_subcommand("validate", "Check a cyinstaller.json file");
    validate->add_option("file", manifest_file, "Path of cyinstaller.json")->required();

    // install
    InstallRequest           install_req;
    std::string              install_manifest, install_dir, install_options_file;
    std::vector<std::string> install_sets, install_components;
    bool                     install_interactive = false, install_defaults = false;
    auto* install = app.add_subcommand("install", "Install an application from its GitHub releases or from local files");
    install->add_option("--repo", install_req.repo, "GitHub repository (owner/repo): install from its releases");
    install->add_option("--manifest", install_manifest, "cyinstaller.json of the application (with --payload)");
    install->add_option("--payload", install_req.payload, "Package: local .zip or https:// URL (with --manifest)");
    install->add_option("--version", install_req.version, "Version to install (x.y.z; with --repo: default latest)");
    install->add_option("--sha256", install_req.payload_sha256, "Expected SHA-256 of the package");
    install->add_option("--dir", install_dir, "Installation folder");
    install->add_option("--channel", install_req.channel, "Update channel (stable, beta)");
    install->add_option("--options", install_options_file, "JSON file with option values");
    install->add_option("--set", install_sets, "Option value: key=value (repeatable)");
    auto* install_comp_opt =
        install->add_option("--components", install_components, "Components to install (comma separated)")->delimiter(',');
    install->add_flag("--interactive", install_interactive, "Ask the options in the console");
    install->add_flag("--all-options", install_req.ask_all, "Also ask the advanced options");
    install->add_flag("--defaults", install_defaults, "Accept every default value");
    install->add_flag("--install-prereqs", install_req.install_prereqs, "Install missing required prerequisites");
    install->add_flag("--install-optional-prereqs", install_req.install_optional_prereqs, "Also install optional prerequisites");
    bool install_after_restart = false;   // internal: started again at sign-in after a restart (no second time)
    install->add_flag("--after-restart", install_after_restart)->group("");

    // uninstall
    UninstallRequest         uninstall_req;
    std::vector<std::string> keep, include;
    auto*                    uninstall = app.add_subcommand("uninstall", "Uninstall an application");
    uninstall->add_option("--app", uninstall_req.app_id, "Application id (default: the application of this _cyinstall folder)");
    uninstall->add_flag("--clean", uninstall_req.clean, "Also delete configuration and data");
    uninstall->add_option("--keep", keep, "With --clean: categories to keep (config, data)")->delimiter(',');
    uninstall->add_option("--include", include, "Also delete these categories (user_files)")->delimiter(',');

    // verify
    VerifyRequest verify_req;
    auto*         verify = app.add_subcommand("verify", "Check an installation without changing anything");
    verify->add_option("--app", verify_req.app_id, "Application id (default: the application of this _cyinstall folder)");

    // repair
    RepairRequest repair_req;
    bool          repair_interactive = false;
    auto*         repair = app.add_subcommand("repair", "Restore missing or modified files and integrations");
    repair->add_option("--app", repair_req.app_id, "Application id (default: the application of this _cyinstall folder)");
    repair->add_option("--payload", repair_req.payload, "Package of the installed version (default: GitHub release)");
    repair->add_option("--sha256", repair_req.payload_sha256, "Expected SHA-256 of the package");
    repair->add_flag("--full", repair_req.full, "Reinstall every file");
    std::string repair_dir;
    repair->add_option("--dir", repair_dir, "Lost receipt: the installation folder (default: the Apps & features entry)");
    repair->add_flag("--reset-options", repair_req.reset_options, "Go back to the default option values");
    repair->add_flag("--reset-config", repair_req.reset_config, "Delete the configuration folder");
    repair->add_flag("--interactive", repair_interactive, "Ask the options in the console");
    repair->add_flag("--install-prereqs", repair_req.install_prereqs, "Install missing required prerequisites");
    repair->add_flag("--install-optional-prereqs", repair_req.install_optional_prereqs, "Also install optional prerequisites");

    // modify
    ModifyRequest            modify_req;
    std::string              modify_options_file;
    std::vector<std::string> modify_sets, modify_components;
    bool                     modify_interactive = false;
    auto*                    modify = app.add_subcommand("modify", "Change the options or components of an installation");
    modify->add_option("--app", modify_req.app_id, "Application id (default: the application of this _cyinstall folder)");
    modify->add_option("--options", modify_options_file, "JSON file with option values");
    modify->add_option("--set", modify_sets, "Option value: key=value (repeatable)");
    auto* modify_comp_opt =
        modify->add_option("--components", modify_components, "New component selection (comma separated)")->delimiter(',');
    modify->add_option("--payload", modify_req.payload, "Package, needed to add components (default: GitHub release)");
    modify->add_option("--sha256", modify_req.payload_sha256, "Expected SHA-256 of the package");
    modify->add_flag("--interactive", modify_interactive, "Ask the options in the console");
    modify->add_flag("--all-options", modify_req.ask_all, "Also ask the advanced options");
    modify->add_flag("--install-prereqs", modify_req.install_prereqs, "Install missing required prerequisites");
    modify->add_flag("--install-optional-prereqs", modify_req.install_optional_prereqs, "Also install optional prerequisites");

    // options
    std::string options_manifest, options_app, options_out;
    bool        options_show = false, options_defaults = false, options_schema = false;
    auto*       options = app.add_subcommand("options", "Option tools: defaults, schema, current values");
    options->add_option("--manifest", options_manifest, "cyinstaller.json of the application");
    options->add_option("--app", options_app, "Installed application id");
    options->add_flag("--show", options_show, "Current values of an installation");
    options->add_flag("--export-defaults", options_defaults, "Answer file filled with the default values");
    options->add_flag("--schema", options_schema, "Description of the options (types, choices, conditions)");
    options->add_option("--out", options_out, "Write to this file instead of the output");

    // check / update / rollback / skip / config
    CheckRequest check_req;
    auto*        check = app.add_subcommand("check", "Look for an update (exit code 100: available, 102: ready)");
    check->add_option("--app", check_req.app_id, "Application id (default: the application of this _cyinstall folder)");
    check->add_option("--channel", check_req.channel, "stable or beta (default: the configured channel)");
    check->add_flag("--auto", check_req.auto_mode, "Respect auto_check and the check interval (use the cache otherwise)");

    UpdateRequest update_req;
    bool          update_apply = false;
    auto*         update = app.add_subcommand("update", "Download and install an update");
    update->add_option("--app", update_req.app_id, "Application id (default: the application of this _cyinstall folder)");
    update->add_option("--version", update_req.version, "Version to install (default: newest of the channel)");
    update->add_option("--channel", update_req.channel, "stable or beta");
    update->add_flag("--download-only", update_req.download_only, "Only download and verify (exit code 102)");
    update->add_flag("--apply", update_apply, "Install what --download-only prepared (downloads it if needed)");
    update->add_option("--wait-pid", update_req.wait_pid, "Wait for this process (the application) to exit first");
    update->add_flag("--relaunch", update_req.relaunch, "Start the application again after the update");
    update->add_option("--relaunch-args", update_req.relaunch_args, "Extra arguments for the restarted application");
    update->add_flag("--allow-downgrade", update_req.allow_downgrade, "With --version: accept a version older than the installed one");
    std::string from_package, package_manifest, package_version;
    update->add_option("--from-package", from_package, "Update from this package (a setup) instead of the releases");
    update->add_option("--package-manifest", package_manifest, "With --from-package: the manifest of the package");
    update->add_option("--package-version", package_version, "With --from-package: the version of the package");
    update->add_flag("--install-prereqs", update_req.install_prereqs, "Install prerequisites the new version needs");
    update->add_flag("--install-optional-prereqs", update_req.install_optional_prereqs, "Also install optional prerequisites");

    // prerequisites
    PrereqRequest            prereq_req;
    std::string              prereq_manifest, prereq_options_file;
    std::vector<std::string> prereq_sets;
    auto* prereq = app.add_subcommand("prereq", "Prerequisites: check or install (VC++ runtime, .NET, Git...)");
    prereq->require_subcommand(1);
    auto* prereq_check   = prereq->add_subcommand("check", "Show the prerequisites and their state (exit code 8 if one is missing)");
    auto* prereq_install = prereq->add_subcommand("install", "Install the missing prerequisites");
    auto* prereq_download = prereq->add_subcommand("download", "Download and verify the installers without running them");
    prereq_download->add_flag("--all", prereq_req.include_optional, "Also present and optional ones");
    for (auto* sub : {prereq_check, prereq_install, prereq_download}) {
        sub->add_option("--app", prereq_req.app_id, "Installed application id");
        sub->add_option("--manifest", prereq_manifest, "cyinstaller.json (application not installed yet)");
        sub->add_option("--options", prereq_options_file, "With --manifest: JSON file with option values");
        sub->add_option("--set", prereq_sets, "With --manifest: option value key=value");
    }
    prereq_install->add_flag("--optional", prereq_req.include_optional, "Also install optional prerequisites");

    std::string plan_file, plan_result;
    auto*       prereq_elevated = app.add_subcommand("prereq-elevated", "(internal) run a verified prerequisite plan");
    prereq_elevated->group("");
    prereq_elevated->add_option("--plan", plan_file)->required();
    prereq_elevated->add_option("--result", plan_result)->required();

    RollbackRequest rollback_req;
    auto*           rollback = app.add_subcommand("rollback", "Go back to the version kept by the last update");
    rollback->add_option("--app", rollback_req.app_id, "Application id (default: the application of this _cyinstall folder)");

    std::string startup_app, confirm_app;
    auto*       startup = app.add_subcommand("startup", "Called by the application when it starts (exit code 103: rollback suggested)");
    startup->add_option("--app", startup_app, "Application id (default: the application of this _cyinstall folder)");
    auto* confirm = app.add_subcommand("confirm", "Called by the application once it started correctly after an update");
    confirm->add_option("--app", confirm_app, "Application id (default: the application of this _cyinstall folder)");

    std::string skip_app, skip_version;
    auto*       skip = app.add_subcommand("skip", "Do not offer this version anymore (refused if mandatory)");
    skip->add_option("--app", skip_app, "Application id (default: the application of this _cyinstall folder)");
    skip->add_option("--version", skip_version, "Version to skip")->required();

    std::string config_app, config_action, config_key, config_value;
    auto*       config = app.add_subcommand("config", "Update settings: channel, auto_check, auto_download, skipped_versions");
    config->add_option("--app", config_app, "Application id (default: the application of this _cyinstall folder)");
    config->add_option("action", config_action, "get or set")->required()->check(CLI::IsMember({"get", "set"}));
    config->add_option("key", config_key, "Setting name")->required();
    config->add_option("value", config_value, "New value (set)");

    // publication tools (CI)
    std::string keygen_out, keygen_role = "publisher";
    auto*       keygen = app.add_subcommand("keygen", "Create an Ed25519 key pair to sign releases");
    keygen->add_option("--out", keygen_out, "Folder for the private .key and public .pub files")->required();
    keygen->add_option("--role", keygen_role, "publisher (default) or root: distinct key filenames")->check(CLI::IsMember({"publisher", "root"}));

    std::string sign_file, sign_key;
    auto*       sign = app.add_subcommand("sign", "Sign a file (writes <file>.sig)");
    sign->add_option("file", sign_file, "File to sign (update.json)")->required();
    sign->add_option("--key", sign_key, "Secret key file (default: environment variable CYINSTALLER_SIGNING_KEY)");

    PackRequest pack_req;
    std::string pack_manifest, pack_payload, pack_out, pack_ui, pack_assets, pack_security;
    auto*       pack = app.add_subcommand("pack", "Build a setup executable (offline, or --online)");
    pack->add_option("--manifest", pack_manifest, "cyinstaller.json")->required();
    pack->add_option("--payload", pack_payload, "Package to embed (offline setup)");
    pack->add_option("--version", pack_req.version, "Version of the package")->required();
    pack->add_option("--out", pack_out, "Setup file to write")->required();
    pack->add_flag("--online", pack_req.online, "Online setup: downloads the package from the GitHub release");
    pack->add_option("--channel", pack_req.channel, "Channel of an online setup (default stable)");
    pack->add_option("--ui", pack_ui, "cyinstall-ui.exe to use (default: next to cyinstall.exe)");
    pack->add_option("--assets", pack_assets, "Folder of the icon and license (default: the manifest's folder)");
    pack->add_option("--security-dir", pack_security, "Public verifier resources (default: next to cyinstall)");

    std::string pack_format = "native", deb_directory;
    pack->add_option("--format", pack_format, "Output format: native (default), exe (Windows), run or deb (Linux)")->check(CLI::IsMember({"native", "exe", "run", "deb"}));
    auto* deb = app.add_subcommand("deb", "Debian package lifecycle (called by generated maintainer scripts)");
    deb->require_subcommand(1);
    auto* deb_register = deb->add_subcommand("register", "Register or refresh a dpkg-owned application");
    auto* deb_forget = deb->add_subcommand("forget", "Remove a dpkg-owned application's registration");
    deb_register->add_option("--dir", deb_directory, "Fixed /opt application directory")->required();
    deb_forget->add_option("--dir", deb_directory, "Fixed /opt application directory")->required();

    ReleaseRequest rel_req;
    std::string    rel_manifest, rel_changelog, rel_app_dir, rel_portable_dir, rel_out, rel_key, rel_hooks, rel_previous, rel_notes;
    bool           rel_no_websetup = false;
    auto* release = app.add_subcommand("release", "Build a complete signed release from the built application (CI)");
    release->add_option("--manifest", rel_manifest, "cyinstaller.json")->required();
    release->add_option("--changelog", rel_changelog, "CHANGELOG.md")->required();
    release->add_option("--app-dir", rel_app_dir, "Folder of the built application")->required();
    release->add_option("--portable-app-dir",rel_portable_dir,"Optional portable-ready application folder (when portable output is enabled in the manifest)");
    release->add_option("--version", rel_req.version, "Version (the tag without its v)")->required();
    release->add_option("--out", rel_out, "Release folder to create")->required();
    release->add_option("--platform", rel_req.platform, "Platform: win-x64, linux-x64... (default: this system)");
    release->add_option("--key", rel_key, "Secret key file (default: variable CYINSTALLER_SIGNING_KEY)");
    release->add_option("--hooks", rel_hooks, "Hooks folder (default: hooks next to the manifest)");
    release->add_flag("--no-websetup", rel_no_websetup, "Do not build the online setup");
    release->add_option("--sign-command", rel_req.sign_command, "Authenticode command run on every exe, {file} = the exe");
    release->add_option("--previous", rel_previous, "update.json of the previous release (checks the id and the version)");
    release->add_option("--notes-file", rel_notes, "Write the release notes (Markdown) to this file");
    release->add_option("--history", rel_req.history, "Versions kept in the changelog of update.json");
    std::string rel_rotate_from;
    release->add_option("--rotate-from", rel_rotate_from,
                        "Previous secret key file: the new signing.publisher_key is trusted by installed copies "
                        "(default: variable CYINSTALLER_ROTATE_FROM_KEY)");
    std::string rel_cosign, rel_trusted_root, rel_root_policy;
    release->add_option("--cosign", rel_cosign, "Approved official cosign 3.1.4 executable to package");
    release->add_option("--trusted-root", rel_trusted_root, "Public Sigstore trusted_root.json to package");
    release->add_option("--cosign-key", rel_req.signing_session.cosign_key, "Encrypted cosign key path or KMS URI; session input only");
    release->add_option("--root-policy", rel_root_policy, "Public root-signed cyinstaller-trust.json");
    release->add_flag("--allow-sigstore-login", rel_req.signing_session.allow_identity_login, "Allow OIDC login and public Sigstore transparency logging");
    release->add_flag("--defer-signing", rel_req.defer_signing, "Prepare an unsigned draft for a separate release-sign step (not ready to publish)");

    std::string sign_release_dir, finalize_key, finalize_cosign, finalize_trusted, finalize_root;
    SigningSession finalize_session;
    auto* release_sign = app.add_subcommand("release-sign", "Verify and sign a locally prepared release directory");
    release_sign->add_option("--dir", sign_release_dir, "Prepared release directory")->required();
    release_sign->add_option("--key", finalize_key, "Ed25519 release key file (or CYINSTALLER_SIGNING_KEY)");
    release_sign->add_option("--cosign", finalize_cosign, "Approved official cosign 3.1.4 executable");
    release_sign->add_option("--trusted-root", finalize_trusted, "Public Sigstore trusted root file");
    release_sign->add_option("--cosign-key", finalize_session.cosign_key, "Encrypted cosign key path or KMS URI");
    release_sign->add_option("--root-policy", finalize_root, "Public root authorization document");
    release_sign->add_flag("--allow-sigstore-login", finalize_session.allow_identity_login, "Allow OIDC login and public transparency logging");

    auto* trust = app.add_subcommand("trust", "Manage a separate root authority and its authorized release keys");
    trust->require_subcommand(1);
    auto* authorize = trust->add_subcommand("authorize", "Create or renew a root-signed authorization/revocation document");
    std::string trust_app, trust_key, trust_out;
    std::vector<std::string> trust_keys;
    uint64_t trust_version = 0;
    int trust_days = 30;
    bool trust_revoke_all = false;
    authorize->add_option("--app", trust_app, "Application ID bound to this authority document")->required();
    authorize->add_option("--key", trust_key, "Root private key file (or CYINSTALLER_ROOT_KEY)");
    authorize->add_option("--allow-key", trust_keys, "Authorized Ed25519 public release key; repeat to retain multiple keys");
    authorize->add_flag("--revoke-all", trust_revoke_all, "Explicitly authorize no release keys until the next root document");
    authorize->add_option("--version", trust_version, "Strictly increasing root document version")->required();
    authorize->add_option("--days", trust_days, "Validity in days, default 30")->check(CLI::Range(1, 365));
    authorize->add_option("--out", trust_out, "Public cyinstaller-trust.json output file")->required();
    auto* sigstore_root = trust->add_subcommand("sigstore-root", "Retrieve public trust roots through authenticated Sigstore TUF metadata");
    std::string fetch_cosign, fetch_trusted_out;
    sigstore_root->add_option("--cosign", fetch_cosign, "Approved official cosign 3.1.4 executable")->required();
    sigstore_root->add_option("--out", fetch_trusted_out, "Public trusted root output JSON")->required();
    auto* trust_publish = trust->add_subcommand("publish", "Publish public root authorizations independently of application releases");
    std::string trust_publish_manifest, trust_publish_policy, trust_publish_gh;
    trust_publish->add_option("--manifest", trust_publish_manifest, "Application manifest with its root authority")->required();
    trust_publish->add_option("--policy", trust_publish_policy, "Public root-signed document")->required();
    trust_publish->add_option("--gh", trust_publish_gh, "GitHub CLI executable (default PATH)");
    auto* github_sign = app.add_subcommand("release-sign-github", "Explicitly upload a draft and request signing through a configured GitHub Actions workflow");
    GitHubSigningRequest github_request;
    std::string github_dir, github_gh, github_cosign, github_trusted, github_root;
    github_sign->add_option("--dir", github_dir, "Complete prepared release directory")->required();
    github_sign->add_option("--workflow", github_request.workflow, "Signing workflow filename");
    github_sign->add_option("--ref", github_request.ref, "Explicit workflow ref (default main)");
    github_sign->add_option("--gh", github_gh, "GitHub CLI executable (default PATH)");
    github_sign->add_option("--cosign", github_cosign, "Local cosign used to verify the returned bundle");
    github_sign->add_option("--trusted-root", github_trusted, "Local public Sigstore trusted root");
    github_sign->add_option("--root-policy", github_root, "Current local public root authorization");
    github_sign->add_flag("--publish", github_request.publish, "Publish only after verifying the signature; default retains a draft");


    ReleaseManifestInput rm_in;
    std::string          rm_manifest, rm_changelog, rm_assets, rm_out;
    auto* release_manifest = app.add_subcommand("release-manifest", "Generate update.json for a release");
    release_manifest->add_option("--manifest", rm_manifest, "cyinstaller.json")->required();
    release_manifest->add_option("--changelog", rm_changelog, "CHANGELOG.md")->required();
    release_manifest->add_option("--version", rm_in.version, "Version of the release")->required();
    release_manifest->add_option("--assets", rm_assets, "Folder with the release files")->required();
    release_manifest->add_option("--out", rm_out, "Output file (default: <assets>/update.json)");
    release_manifest->add_option("--history", rm_in.history, "Number of versions in the changelog (default 20)");
    std::string rm_previous, rm_rotate_from;
    release_manifest->add_option("--previous", rm_previous, "update.json of the previous release (keeps its key rotation chain)");
    release_manifest->add_option("--rotate-from", rm_rotate_from, "Previous secret key file (key rotation)");

    try {
        app.parse(static_cast<int>(argv.size()), argv.data());
    } catch (const CLI::CallForHelp& e) {
        return app.exit(e);
    } catch (const CLI::CallForAllHelp& e) {
        return app.exit(e);
    } catch (const CLI::CallForVersion& e) {
        return app.exit(e);
    } catch (const CLI::ParseError& e) {
        app.exit(e);
        // A program reading the JSON output gets its result line for a wrong command line too.
        if (std::find(args.begin(), args.end(), "--json") != args.end()) {
            JsonEventSink sink;
            report_error(sink, ExitCode::InvalidArgs, e.what());
        }
        return static_cast<int>(ExitCode::InvalidArgs);
    }

    // Cancellation by the program that started this one (docs/07-cli.md §5), passed on to the copies
    // this process starts (relocated, elevated).
#ifdef _WIN32
    if (g.cancel_event.empty()) g.cancel_event = "Local\\CyInstaller-Cancel-" + std::to_string(GetCurrentProcessId());
    watch_cancel_event(widen(g.cancel_event));
    g_cancel_event_argument = L" --cancel-event " + quote_argument(widen(g.cancel_event));
#endif

    // Running from a temporary copy of the engine (--relocated): the copy is deleted when this process
    // ends, whatever the outcome (success, refusal, error), never before the work is over. Only the
    // folder this executable really runs from is ever deleted.
    struct RelocatedCopy {
        fs::path dir;
        ~RelocatedCopy()
        {
            try {
                if (!dir.empty()) schedule_delayed_delete({{dir, true}});
            } catch (...) {
            }
        }
    } relocated_copy;
    if (!g.relocated.empty()) {
        std::error_code ec;
        const fs::path  dir = path_from_utf8(g.relocated);
        if (fs::equivalent(dir, current_executable().parent_path(), ec) && !ec) relocated_copy.dir = dir;
    }

    const bool force_interactive = install_interactive || repair_interactive || modify_interactive;
    Session    session(g, force_interactive);
    try {
        configure_portable(g.portable_dir.empty()?fs::path{}:path_from_utf8(g.portable_dir));
        if(portable_root()&&g.scope=="machine")throw Error(ExitCode::InvalidArgs,"portable updates do not use machine scope");
        // Without --app, the application of the _cyinstall folder this engine runs from.
        const auto default_app = app_id_of_engine(current_executable());
        for (auto [sub, id] : {std::pair{uninstall, &uninstall_req.app_id}, std::pair{verify, &verify_req.app_id},
                               std::pair{repair, &repair_req.app_id}, std::pair{modify, &modify_req.app_id},
                               std::pair{check, &check_req.app_id}, std::pair{update, &update_req.app_id},
                               std::pair{rollback, &rollback_req.app_id}, std::pair{skip, &skip_app},
                               std::pair{startup, &startup_app}, std::pair{confirm, &confirm_app},
                               std::pair{config, &config_app}}) {
            if (!sub->parsed() || !id->empty()) continue;
            if (!default_app) throw Error(ExitCode::InvalidArgs, "--app <id> is required (not running from an installation)");
            *id            = *default_app;
            g_app_inferred = true;
        }
        if (*info && info_app.empty() && default_app) info_app = *default_app;

        if (*info) return cmd_info(session, g, info_app);
        if (*list) return cmd_list(session, g);
        if (*validate) return cmd_manifest_validate(session, manifest_file);
        if (*options)
            return cmd_options(session, g, options_manifest, options_app, options_show, options_defaults, options_schema,
                               options_out);

        if (*install) {
            if (install_req.repo.empty() == (install_manifest.empty() || install_req.payload.empty()) ||
                (!install_req.repo.empty() && (!install_manifest.empty() || !install_req.payload.empty())))
                throw Error(ExitCode::InvalidArgs, "use either --repo <owner/repo>, or --manifest <file> --payload <zip> --version <x.y.z>");
            if (install_req.repo.empty() && install_req.version.empty())
                throw Error(ExitCode::InvalidArgs, "--version is required with --manifest and --payload");
            if (!install_manifest.empty()) install_req.manifest_file = fs::absolute(path_from_utf8(install_manifest));
            if (!g_setup_engine_dir.empty()) install_req.engine_dir = g_setup_engine_dir;   // not the setup itself
            install_req.scope         = parse_scope(g.scope);
            if (!install_dir.empty()) install_req.install_dir = path_from_utf8(install_dir);
            install_req.options    = collect_options(install_options_file, install_sets);
            install_req.components = component_list(install_components, install_comp_opt->count() > 0, install_options_file);
            // Without --options/--set/--defaults, an interactive console gets the questions.
            install_req.ask = install_interactive ||
                              (session.interactive() && !install_defaults && install_req.options.is_null());
            // A prerequisite that needs a restart first: the same command again at the next sign-in. A
            // temporary copy of the engine would be gone by then.
            if (!install_after_restart)
                install_req.resume_after_restart = []() -> std::optional<std::pair<fs::path, std::wstring>> {
                    const fs::path exe = current_executable();
                    std::error_code ec;
                    if (exe.empty() || path_is_within(normalize_path(exe), normalize_path(fs::temp_directory_path(ec))))
                        return std::nullopt;
                    const std::wstring args = current_arguments();
                    return std::pair{exe, args + (args.empty() ? L"" : L" ") + L"--after-restart"};
                };
            return finish(session, run_install(install_req, session.ctx()));
        }

        if (*uninstall) {
            uninstall_req.scope   = parse_scope(g.scope);
            uninstall_req.keep    = parse_categories(keep, "--keep");
            uninstall_req.include = parse_categories(include, "--include");
            if (!uninstall_req.keep.empty() && !uninstall_req.clean)
                throw Error(ExitCode::InvalidArgs, "--keep only makes sense with --clean");
            if (auto code = relocate_if_needed(g, uninstall_req.app_id, uninstall_req.scope)) return *code;
            return finish(session, run_uninstall(uninstall_req, session.ctx()));   // the temporary copy: relocated_copy
        }

        if (*verify) {
            verify_req.scope = parse_scope(g.scope);
            return finish(session, run_verify(verify_req, session.ctx()));
        }

        if (*repair) {
            repair_req.scope = parse_scope(g.scope);
            repair_req.ask   = repair_interactive;
            if (!repair_dir.empty()) repair_req.install_dir = path_from_utf8(repair_dir);
            if (auto code = relocate_if_needed(g, repair_req.app_id, repair_req.scope)) return *code;
            return finish(session, run_repair(repair_req, session.ctx()));
        }

        if (*modify) {
            modify_req.scope      = parse_scope(g.scope);
            modify_req.options    = collect_options(modify_options_file, modify_sets);
            modify_req.components = component_list(modify_components, modify_comp_opt->count() > 0, modify_options_file);
            modify_req.ask        = modify_interactive || (session.interactive() && modify_req.options.is_null() &&
                                                    !modify_req.components);
            return finish(session, run_modify(modify_req, session.ctx()));
        }

        if (*check) {
            check_req.scope = parse_scope(g.scope);
            return finish(session, run_check(check_req, session.ctx()));
        }

        if (*update && !from_package.empty()) {   // a newer (or, with --allow-downgrade, older) setup
            if (package_manifest.empty() || package_version.empty())
                throw Error(ExitCode::InvalidArgs, "--from-package needs --package-manifest and --package-version");
            PackageUpdateRequest p;
            p.app_id                   = update_req.app_id;
            p.scope                    = parse_scope(g.scope);
            p.manifest_file            = fs::absolute(path_from_utf8(package_manifest));
            p.payload_file             = fs::absolute(path_from_utf8(from_package));
            p.version                  = package_version;
            p.engine_dir               = g_setup_engine_dir;
            p.install_prereqs          = update_req.install_prereqs;
            p.install_optional_prereqs = update_req.install_optional_prereqs;
            p.allow_downgrade          = update_req.allow_downgrade;
            if (auto code = relocate_if_needed(g, p.app_id, p.scope)) return *code;
            return finish(session, run_update_from_package(p, session.ctx()));
        }

        if (*update) {
            update_req.scope      = parse_scope(g.scope);
            update_req.apply_only = update_apply;
            update_req.delegated  = g.delegated;
            if (update_req.download_only && update_apply)
                throw Error(ExitCode::InvalidArgs, "--download-only and --apply cannot be combined");
            // Installing replaces the engine copy: run from a temporary copy.
            if (!update_req.download_only)
                if (auto code = relocate_if_needed(g, update_req.app_id, update_req.scope)) return *code;
            const json result = run_update(update_req, session.ctx());
            // The engine of the release did the work and wrote its own result: only its exit code is ours.
            if (result.contains("delegated_exit_code")) return result["delegated_exit_code"].get<int>();
            return finish(session, result);
        }

        if (*rollback) {
            rollback_req.scope = parse_scope(g.scope);
            if (auto code = relocate_if_needed(g, rollback_req.app_id, rollback_req.scope)) return *code;
            return finish(session, run_rollback(rollback_req, session.ctx()));
        }

        if (*skip) return finish(session, run_skip(skip_app, parse_scope(g.scope), skip_version));
        if (*startup) return finish(session, run_startup(startup_app, parse_scope(g.scope)));
        if (*confirm) return finish(session, run_confirm(confirm_app, parse_scope(g.scope)));

        if (*prereq_check || *prereq_install || *prereq_download) {
            prereq_req.download_only = prereq_download->parsed();
            if (prereq_req.app_id.empty() == prereq_manifest.empty())
                throw Error(ExitCode::InvalidArgs, "prereq needs either --app <id> or --manifest <file>");
            if (!prereq_manifest.empty()) prereq_req.manifest_file = fs::absolute(path_from_utf8(prereq_manifest));
            prereq_req.scope   = parse_scope(g.scope);
            prereq_req.options = collect_options(prereq_options_file, prereq_sets);
            prereq_req.install = prereq_install->parsed();
            return finish(session, run_prereq(prereq_req, session.ctx()));
        }

        if (*prereq_elevated)
            return finish(session, run_prereq_elevated(path_from_utf8(plan_file), path_from_utf8(plan_result), session.ctx()));

        if (*config) {
            if (config_action == "set" && config->count("value") == 0 && config_key != "skipped_versions")
                throw Error(ExitCode::InvalidArgs, "config set needs a value");
            std::optional<std::string> value;
            if (config_action == "set") value = config_value;
            return finish(session, run_config(config_app, parse_scope(g.scope), config_key, value));
        }

        if (*keygen) {
            const fs::path dir = path_from_utf8(keygen_out);
            const auto private_name = keygen_role + ".key", public_name = keygen_role + ".pub";
            for (const auto& name : {private_name, public_name}) if (fs::exists(dir / name))
                throw Error(ExitCode::InvalidArgs, path_to_utf8(dir / name) + " already exists: not overwritten");
            const KeyPair keys = generate_key_pair(); fs::create_directories(dir);
            write_text_atomic(dir / private_name, keys.secret_key + "\n");
#ifndef _WIN32
            fs::permissions(dir / private_name, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
#endif
            write_text_atomic(dir / public_name, keys.public_key + "\n");
            return finish(session, {{"code", 0}, {"status", "ok"}, {"public_key", keys.public_key},
                {"secret_key_file", path_to_utf8(dir / private_name)}, {"public_key_file", path_to_utf8(dir / public_name)},
                {"message", "public key for signing." + std::string(keygen_role == "root" ? "root_key" : "publisher_key") + ": " + keys.public_key +
                    "\nprivate key written to " + path_to_utf8(dir / private_name)}});
        }

        if (*sign) {
            std::string secret;
            if (!sign_key.empty()) {
                const auto bytes = read_file_bytes(path_from_utf8(sign_key));
                secret           = std::string(bytes.begin(), bytes.end());
            } else {
                secret = env_var("CYINSTALLER_SIGNING_KEY").value_or("");
            }
            if (secret.empty()) throw Error(ExitCode::InvalidArgs, "no secret key: use --key <file> or CYINSTALLER_SIGNING_KEY");
            const fs::path file = path_from_utf8(sign_file);
            const auto     data = read_file_bytes(file);
            fs::path       sig  = file;
            sig += L".sig";
            write_text_atomic(sig, sign_data(data, secret) + "\n");
            return finish(session, {{"code", 0}, {"status", "ok"}, {"signature_file", path_to_utf8(sig)},
                                    {"public_key", public_key_of(secret)}, {"message", "signed: " + path_to_utf8(sig)}});
        }

        if (*deb_register || *deb_forget)
            return finish(session, register_debian_package(fs::absolute(path_from_utf8(deb_directory)), static_cast<bool>(*deb_forget), session.events()));

        if (*release) {
            rel_req.manifest_file  = fs::absolute(path_from_utf8(rel_manifest));
            rel_req.changelog_file = fs::absolute(path_from_utf8(rel_changelog));
            rel_req.app_dir        = fs::absolute(path_from_utf8(rel_app_dir));
            if(!rel_portable_dir.empty())rel_req.portable_app_dir=fs::absolute(path_from_utf8(rel_portable_dir));
            rel_req.out_dir        = fs::absolute(path_from_utf8(rel_out));
            rel_req.engine_dir     = current_executable().parent_path();
            rel_req.websetup       = !rel_no_websetup;
            if (!rel_hooks.empty()) rel_req.hooks_dir = fs::absolute(path_from_utf8(rel_hooks));
            if (!rel_previous.empty()) rel_req.previous_update = fs::absolute(path_from_utf8(rel_previous));
            if (!rel_notes.empty()) rel_req.notes_file = fs::absolute(path_from_utf8(rel_notes));
            rel_req.secret_key         = read_secret_key(rel_key, "CYINSTALLER_SIGNING_KEY");
            if (!rel_cosign.empty()) rel_req.signing_session.cosign_exe = fs::absolute(path_from_utf8(rel_cosign));
            if (!rel_trusted_root.empty()) rel_req.signing_session.trusted_root = fs::absolute(path_from_utf8(rel_trusted_root));
            if (!rel_root_policy.empty()) rel_req.signing_session.root_policy = fs::absolute(path_from_utf8(rel_root_policy));
            rel_req.rotate_from_secret = read_secret_key(rel_rotate_from, "CYINSTALLER_ROTATE_FROM_KEY");
            json r       = build_release(rel_req, session.events());
            r["code"]    = 0;
            r["status"]  = rel_req.defer_signing ? "signing_required" : "ok";
            r["message"] = "release " + r["tag"].get<std::string>() + " written to " + r["out_dir"].get<std::string>();
            return finish(session, r);
        }

        if (*release_sign) {
            finalize_session.secret_key = read_secret_key(finalize_key, "CYINSTALLER_SIGNING_KEY");
            if (!finalize_cosign.empty()) finalize_session.cosign_exe = fs::absolute(path_from_utf8(finalize_cosign));
            if (!finalize_trusted.empty()) finalize_session.trusted_root = fs::absolute(path_from_utf8(finalize_trusted));
            if (!finalize_root.empty()) finalize_session.root_policy = fs::absolute(path_from_utf8(finalize_root));
            return finish(session, finalize_release(path_from_utf8(sign_release_dir), finalize_session, current_executable().parent_path()));
        }
        if (*authorize) {
            if (trust_keys.empty() != trust_revoke_all)
                throw Error(ExitCode::InvalidArgs, "supply --allow-key or explicitly choose --revoke-all");
            const auto secret = read_secret_key(trust_key, "CYINSTALLER_ROOT_KEY");
            const auto file = fs::absolute(path_from_utf8(trust_out));
            if (fs::is_regular_file(file)) {
                const auto previous = verify_root_policy(read_json_file(file), trust_app, public_key_of(secret), 0, false);
                if (trust_version <= previous.at("version").get<uint64_t>())
                    throw Error(ExitCode::InvalidArgs, "the root policy version must increase");
            }
            const auto doc = create_root_policy(trust_app, secret, trust_keys, trust_version,
                static_cast<int64_t>(std::time(nullptr)) + static_cast<int64_t>(trust_days) * 86400);
            write_json_atomic(file, doc);
            return finish(session, {{"code", 0}, {"status", "ok"}, {"file", path_to_utf8(file)}, {"version", trust_version},
                                    {"root_key", public_key_of(secret)}, {"message", "public root authorization written"}});
        }
        if (*sigstore_root) {
            fetch_sigstore_trusted_root(fs::absolute(path_from_utf8(fetch_cosign)), fs::absolute(path_from_utf8(fetch_trusted_out)));
            return finish(session, {{"code", 0}, {"status", "ok"}, {"file", fetch_trusted_out}, {"message", "authenticated public Sigstore trust root retrieved"}});
        }

        if (*trust_publish) {
            const auto root_manifest = load_manifest_file(path_from_utf8(trust_publish_manifest));
            if (!root_manifest.ok()) throw Error(ExitCode::InvalidManifest, root_manifest.error_summary());
            return finish(session, publish_root_authorization(path_from_utf8(trust_publish_policy), *root_manifest.manifest, path_from_utf8(trust_publish_gh)));
        }
        if (*github_sign) {
            github_request.directory = fs::absolute(path_from_utf8(github_dir));
            github_request.verifier_dir = current_executable().parent_path();
            if (!github_gh.empty()) github_request.gh_executable = fs::absolute(path_from_utf8(github_gh));
            if (!github_cosign.empty()) github_request.verification_session.cosign_exe = fs::absolute(path_from_utf8(github_cosign));
            if (!github_trusted.empty()) github_request.verification_session.trusted_root = fs::absolute(path_from_utf8(github_trusted));
            if (!github_root.empty()) github_request.verification_session.root_policy = fs::absolute(path_from_utf8(github_root));
            return finish(session, sign_release_on_github(github_request, session.ctx()));
        }

        if (*pack) {
            if ((pack_format == "exe" && os_name() != "win") ||
                ((pack_format == "run" || pack_format == "deb") && os_name() != "linux"))
                throw Error(ExitCode::InvalidArgs, "the selected installer format must be generated on its matching operating system");
            if (pack_req.online == !pack_payload.empty())
                throw Error(ExitCode::InvalidArgs, "use --payload <zip> for an offline setup, or --online without --payload");
            pack_req.manifest_file = fs::absolute(path_from_utf8(pack_manifest));
            if (!pack_payload.empty()) pack_req.payload_file = fs::absolute(path_from_utf8(pack_payload));
            pack_req.out_file   = fs::absolute(path_from_utf8(pack_out));
            pack_req.cli_exe    = current_executable();
            pack_req.ui_exe     = pack_ui.empty() ? current_executable().parent_path() / exe_name("cyinstall-ui")
                                                  : fs::absolute(path_from_utf8(pack_ui));
            if (!pack_assets.empty()) pack_req.assets_dir = fs::absolute(path_from_utf8(pack_assets));
            if (!pack_security.empty()) pack_req.security_dir = fs::absolute(path_from_utf8(pack_security));
            json r;
            if (pack_format == "deb") {
                if (pack_req.online) throw Error(ExitCode::InvalidArgs, "Debian packages are offline installers; publish them in the signed GitHub release");
                auto loaded_deb = load_manifest_file(pack_req.manifest_file);
                if (!loaded_deb.ok()) throw Error(ExitCode::InvalidManifest, loaded_deb.error_summary());
                const auto work = create_unique_directory(fs::temp_directory_path(), L"cyinstall-deb-");
                try {
                    build_debian_package(*loaded_deb.manifest, pack_req.manifest_file, pack_req.payload_file,
                        pack_req.security_dir.empty() ? pack_req.cli_exe.parent_path() : pack_req.security_dir, pack_req.version, system_arch(), work, pack_req.out_file, session.events());
                } catch (...) { std::vector<std::string> errors; remove_tree(work, errors); throw; }
                std::vector<std::string> errors; remove_tree(work, errors);
                r = {{"file", path_to_utf8(pack_req.out_file)}, {"format", "deb"}};
            } else r = pack_setup(pack_req);
            r["code"]    = 0;
            r["status"]  = "ok";
            r["message"] = "setup written: " + r["file"].get<std::string>();
            return finish(session, r);
        }

        if (*release_manifest) {
            rm_in.manifest_file  = path_from_utf8(rm_manifest);
            rm_in.changelog_file = path_from_utf8(rm_changelog);
            rm_in.assets_dir     = path_from_utf8(rm_assets);
            const fs::path out   = rm_out.empty() ? rm_in.assets_dir / L"update.json" : path_from_utf8(rm_out);
            {
                const auto loaded = load_manifest_file(rm_in.manifest_file);
                if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
                rm_in.key_rotations = release_key_rotations(*loaded.manifest, rm_previous.empty() ? fs::path() : path_from_utf8(rm_previous),
                                                            read_secret_key(rm_rotate_from, nullptr));
            }
            const json     doc   = build_update_json(rm_in);
            write_json_atomic(out, doc);
            return finish(session, {{"code", 0}, {"status", "ok"}, {"file", path_to_utf8(out)}, {"update", doc},
                                    {"message", "written " + path_to_utf8(out)}});
        }
    } catch (const ElevationRequired& e) {
        // A machine-wide installation: the same command again, elevated, its events and questions here.
        if (g.elevated_child || g.no_elevate) return report_error(session.events(), e.code(), e.what());
        int code = static_cast<int>(ExitCode::Error);
        try {
            code = run_elevated_copy(session, e);
        } catch (const Error& failure) {
            code = report_error(session.events(), failure.code(), failure.what());
        } catch (const std::exception& failure) {
            code = report_error(session.events(), ExitCode::Error, failure.what());
        }
        // Rights refused for an update the application quit for: it is not left closed.
        if (code == static_cast<int>(ExitCode::ElevationDenied) && update->parsed() && update_req.relaunch && !update_req.download_only)
            restart_after_failed_update(update_req, session.events());
        return code;
    } catch (const Error& e) {
        return report_error(session.events(), e.code(), e.what());
    } catch (const std::exception& e) {
        return report_error(session.events(), ExitCode::Error, e.what());
    }
    return static_cast<int>(ExitCode::InvalidArgs);
}
