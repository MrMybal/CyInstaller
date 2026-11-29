// cyinstall-ui.exe — the graphical interface, and the program inside every setup.
//
//   <setup>.exe [--silent [--dir D] [--options F] [--set k=v]... [--install-prereqs] [--log F]]
//   cyinstall-ui.exe install --manifest M --payload P --version V [--sha256 H] | --repo owner/repo
//   cyinstall-ui.exe maintenance --app ID          (Modify / Repair / Uninstall)
//   cyinstall-ui.exe uninstall --app ID
//   cyinstall-ui.exe update [ui] --app ID [--wait-pid N] [--relaunch] [--relaunch-args A] [--mandatory-blocks]
//   Common: --lang fr|en, --scope user|machine, --capture-dir D [--choice C] (screenshots for tests)

#include "app.hpp"
#include "op_common.hpp"

#include <cyi/error.hpp>
#include <cyi/fs_safety.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/messages.hpp>
#include <cyi/operations.hpp>
#include <cyi/platform.hpp>
#include <cyi/setup_package.hpp>
#include <cyi/state.hpp>
#include <cyi/portable.hpp>
#include <cyi/text.hpp>
#include <cyi/version.hpp>

#include <CLI11.hpp>
#include "cyui_include.hpp"

#include <cstdio>

#ifdef _WIN32
#include <objbase.h>
#include <shellapi.h>
#endif

using namespace cyi;
using namespace cyi::ui;
using json = nlohmann::json;

namespace {
std::wstring portable_relaunch;

json collect_options(const std::string& file, const std::vector<std::string>& sets)
{
    json values = json::object();
    if (!file.empty()) {
        const json doc = read_json_file(path_from_utf8(file));
        values         = doc.contains("options") ? doc["options"] : doc;
    }
    for (const auto& s : sets) {
        const size_t eq = s.find('=');
        if (eq == std::string::npos) throw Error(ExitCode::InvalidArgs, "--set expects key=value");
        const std::string k = s.substr(0, eq), t = s.substr(eq + 1);
        if (t == "true" || t == "false") values[k] = t == "true";
        else {
            try {
                size_t used = 0;
                long long n = std::stoll(t, &used);
                values[k] = used == t.size() ? json(n) : json(t);
            } catch (...) {
                values[k] = t;
            }
        }
    }
    return values.empty() ? json() : values;
}

// Maintenance and update replace or delete the engine copy this program may run from.
// (Windows only: on Linux a running program can be replaced or deleted.)
bool relocate_if_inside(const fs::path& install_dir, const std::wstring& extra_args)
{
#ifndef _WIN32
    (void)install_dir;
    (void)extra_args;
    return false;
#else
    const fs::path self = current_executable();
    if (!path_is_within(self, install_dir)) return false;
    const fs::path dir = create_unique_directory(fs::temp_directory_path(), L"cyinstall-");
    for (const wchar_t* name : {L"cyinstall-ui.exe", L"cyinstall.exe"}) {
        std::error_code ec;
        const auto source=portable_root()?*portable_root()/kEngineFolder:self.parent_path();
        if (fs::exists(source / name, ec)) fs::copy_file(source / name, dir / name, ec);
    }
    launch_detached(dir / L"cyinstall-ui.exe", current_arguments() + portable_relaunch + extra_args + L" --relocated " + quote_argument(dir.wstring()), dir);
    return true;
#endif
}

// --silent: nothing is ever shown. An unattended deployment has nobody to click on a message box
// (which would block it forever): the text goes to the error output, the exit code tells the rest.
bool g_no_dialog = false;

int message(const std::wstring& text, MessageIcon icon, int code = 2)
{
    if (g_no_dialog) std::fprintf(stderr, "%s\n", narrow(text).c_str());
    else show_message(text, icon);
    return code;
}

// A machine-wide installation is maintained with administrator rights: this program starts again
// elevated with the same arguments (one UAC prompt) and this copy ends, at once or, with `wait`
// (Linux setups, whose files must outlive the elevated copy), with its exit code. Nothing if no
// rights are needed. Throws if refused.
std::optional<int> elevate_for(const std::optional<Receipt>& r, bool wait)
{
    if (!r || r->scope != Scope::Machine || has_admin_rights_for_machine()) return std::nullopt;
    return start_elevated(current_executable(), current_arguments(), current_executable().parent_path(), wait, false);
}

} // namespace

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    int     argc  = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(narrow(wargv[i]));
    LocalFree(wargv);
#else
int main(int argc, char** cargv)
{
    std::vector<std::string> args(cargv, cargv + argc);
#endif
    prepare_process();
    g_no_dialog = std::find(args.begin(), args.end(), "--silent") != args.end();
    // Linux, as root for someone (pkexec, sudo): their CyInstaller folders stay theirs.
    struct GiveBack {
        ~GiveBack() { give_back_user_folders(); }
    } give_back;
    bool portable_launcher=false;
    const bool launcher_command=std::any_of(args.begin()+1,args.end(),[](const auto& a){return a=="update"||a=="startup"||a=="maintenance"||a=="install"||a=="uninstall";});
    if(!launcher_command&&current_executable().filename()==path_from_utf8(exe_name("CyInstallerUpdate"))&&fs::exists(current_executable().parent_path()/kEngineFolder/L"portable.json")) {
        portable_launcher=true;
        const bool capture=std::find(args.begin(),args.end(),"--capture-dir")!=args.end();
        args.insert(args.begin()+1,{"update","ui","--portable-dir",path_to_utf8(current_executable().parent_path())});
        if(!capture)args.push_back("--relaunch");
    }
    std::vector<const char*> argv;
    for (const auto& a : args) argv.push_back(a.c_str());

    LaunchConfig cfg;
    std::string  scope, relocated, capture_dir, log_file, dir, options_file, sha, portable_dir;
    std::vector<std::string> sets;
    bool silent = false, install_prereqs = false, install_optional = false;

    CLI::App app{"CyInstaller", "cyinstall-ui"};
    app.allow_windows_style_options(false);
    app.fallthrough();
    app.add_option("--lang", cfg.lang);
    app.add_option("--scope", scope);
    app.add_option("--portable-dir",portable_dir);
    app.add_option("--relocated", relocated);
    app.add_option("--capture-dir", capture_dir);
    std::string setup_files;
    app.add_option("--setup-dir", setup_files);   // Linux: the files of a .run setup, extracted by it
    app.add_option("--choice", cfg.choice);
    app.add_flag("--silent", silent);
    bool allow_downgrade = false;
    app.add_flag("--allow-downgrade", allow_downgrade);   // --silent, older setup: replace the newer version installed
    app.add_option("--log", log_file);
    app.add_option("--dir", dir);
    app.add_option("--options", options_file);
    app.add_option("--set", sets);
    app.add_flag("--install-prereqs", install_prereqs);
    app.add_flag("--install-optional-prereqs", install_optional);
    std::string resume_install;
    app.add_option("--resume-install", resume_install);   // internal: answers of the window that asked for rights
    std::string resume_update;
    bool        resume_rollback = false;
    app.add_option("--resume-update", resume_update);     // internal: the update window, elevated, installs this version
    app.add_flag("--resume-rollback", resume_rollback);   // internal: the startup window, elevated, goes back
    app.add_flag("--after-restart", cfg.after_restart);   // internal: started again at sign-in after a restart

    auto* install = app.add_subcommand("install");
    install->add_option("--manifest", cfg.manifest_file);
    install->add_option("--payload", cfg.payload);
    install->add_option("--version", cfg.version);
    install->add_option("--sha256", sha);
    install->add_option("--repo", cfg.repo);
    install->add_option("--channel", cfg.channel);
    auto* maintenance = app.add_subcommand("maintenance");
    maintenance->add_option("--app", cfg.app_id);
    auto* uninstall = app.add_subcommand("uninstall");
    uninstall->add_option("--app", cfg.app_id);
    // The elevated prerequisite plan (docs/06 §4) is run by the program that wrote it: in a
    // setup, that is this one.
    std::string plan_file, plan_result;
    auto*       elevated = app.add_subcommand("prereq-elevated");
    elevated->add_option("--plan", plan_file)->required();
    elevated->add_option("--result", plan_result)->required();
    auto* update = app.add_subcommand("update");
    std::string ui_word;
    update->add_option("mode", ui_word);   // "update ui": the window (the only mode here)
    update->add_option("--app", cfg.app_id);
    update->add_option("--wait-pid", cfg.wait_pid);
    update->add_flag("--relaunch", cfg.relaunch);
    update->add_option("--relaunch-args", cfg.relaunch_args);
    update->add_flag("--mandatory-blocks", cfg.mandatory_blocks);
    // Opened by the application after `cyinstall startup` answered 103: a window only if a rollback is still suggested.
    auto* startup = app.add_subcommand("startup");
    startup->add_option("--app", cfg.app_id);
    startup->add_option("--wait-pid", cfg.wait_pid);
    startup->add_flag("--relaunch", cfg.relaunch);
    startup->add_option("--relaunch-args", cfg.relaunch_args);

    try {
        app.parse(static_cast<int>(argv.size()), argv.data());
    } catch (const CLI::ParseError& e) {
        return message(widen(std::string("Invalid arguments: ") + e.what()), MessageIcon::error);
    }

    try {
        configure_portable(portable_dir.empty()?fs::path{}:path_from_utf8(portable_dir));
        if(portable_root()&&scope=="machine")throw Error(ExitCode::InvalidArgs,"portable updates do not use machine scope");
        if(portable_root()&&current_arguments().find(L"--portable-dir")==std::wstring::npos)portable_relaunch=portable_argument();
        if(portable_launcher)portable_relaunch+=capture_dir.empty()?L" update ui --relaunch":L" update ui";
    }catch(const std::exception& e){return message(widen(localize_message(e.what(),cfg.lang.empty()?ui_language():cfg.lang)),MessageIcon::error);}
    if (!scope.empty()) cfg.scope = scope_from_string(scope);
    if (cfg.lang.empty()) cfg.lang = ui_language();
    cfg.capture_dir    = capture_dir.empty() ? fs::path() : fs::absolute(path_from_utf8(capture_dir));
    // The temporary copy to delete at the end is the folder this program runs from, never another one.
    if (!relocated.empty()) {
        std::error_code ec;
        if (fs::equivalent(path_from_utf8(relocated), current_executable().parent_path(), ec) && !ec)
            cfg.relocation_dir = path_from_utf8(relocated);
    }
    cfg.payload_sha256 = sha;
    cfg.engine_dir     = portable_root()?*portable_root()/kEngineFolder:current_executable().parent_path();
    cfg.resume_install  = resume_install.empty() ? fs::path() : path_from_utf8(resume_install);
    cfg.resume_update   = resume_update;
    cfg.resume_rollback = resume_rollback;
    cfg.launch_args     = launch_arguments();

    fs::path setup_dir;   // extracted setup files, deleted at the end
    struct SetupFiles {   // whatever the way out (an error, a refusal, the end of the window)
        fs::path& dir;
        ~SetupFiles()
        {
            std::vector<std::string> errors;
            if (!dir.empty()) remove_tree(dir, errors);
        }
    } setup_files_guard{setup_dir};
    int      code = 0;
    try {
        if (*elevated) {
            TeeEventSink         none;
            NonInteractivePrompt prompt(true);
            CancellationToken    cancel;
            OperationContext     ctx{none, prompt, cancel, true, cfg.lang};
            return run_prereq_elevated(path_from_utf8(plan_file), path_from_utf8(plan_result), ctx).value("code", 0);
        }
        if (*install) {
            cfg.mode = Mode::Install;
            if (cfg.repo.empty() && (cfg.manifest_file.empty() || cfg.payload.empty() || cfg.version.empty()))
                return message(L"install needs --manifest, --payload and --version, or --repo", MessageIcon::error);
            if (!cfg.repo.empty() && cfg.manifest_file.empty())
                return message(L"install --repo needs --manifest (the window shows the application before downloading)", MessageIcon::error);
            cfg.manifest_file = fs::absolute(cfg.manifest_file);
        } else if (*startup) {
            bool inferred = false;
            if (cfg.app_id.empty()) {
                const auto id = app_id_of_engine(current_executable());
                if (!id) return message(L"--app <id> is required", MessageIcon::error);
                cfg.app_id = *id;
                inferred   = true;
            }
            cfg.startup = run_startup(cfg.app_id, cfg.scope, false);   // the application counted its launch
            const int c = cfg.startup.value("code", 0);
            if (c != static_cast<int>(ExitCode::RollbackSuggested)) return c;   // nothing to show
            cfg.mode     = Mode::Startup;
            const auto r = find_installed(cfg.app_id, cfg.scope);
            if (r && relocated.empty() && relocate_if_inside(r->install_dir, inferred ? L" --app " + quote_argument(widen(cfg.app_id)) : L""))
                return 0;   // the relocated copy takes over (the rollback replaces this folder)
        } else if (*maintenance || *uninstall || *update) {
            cfg.mode      = *update ? Mode::Update : Mode::Maintenance;
            cfg.preselect = *uninstall ? Action::Uninstall : Action::None;
            bool inferred = false;
            if (cfg.app_id.empty()) {   // run from an application's _cyinstall folder
                const auto id = app_id_of_engine(current_executable());
                if (!id) return message(L"--app <id> is required", MessageIcon::error);
                cfg.app_id = *id;
                inferred   = true;
            }
            auto r = find_installed(cfg.app_id, cfg.scope);
            if (!r && !*update) {   // a lost receipt does not make the application impossible to remove
                try {
                    r = recover_lost_receipt(cfg.app_id, cfg.scope);
                } catch (const ElevationRequired&) {
                    if (const auto c = elevate_for(Receipt{.app_id = cfg.app_id, .scope = Scope::Machine}, false)) return *c;
                }
            }
            if (!*update)
                if (const auto c = elevate_for(r, false)) return *c;
            if (r && relocated.empty() && relocate_if_inside(r->install_dir, inferred ? L" --app " + quote_argument(widen(cfg.app_id)) : L""))
                return 0;   // the relocated copy takes over
        } else if (auto info = !setup_files.empty() ? std::optional<json>(read_json_file(path_from_utf8(setup_files) / "setup.json"))
                                                    : embedded_setup_info()) {
            // This program is a setup (Windows), or was started by one (Linux: --setup-dir).
            EmbeddedSetup setup;
            if (!setup_files.empty()) {
                setup = open_extracted_setup(path_from_utf8(setup_files));
            } else {
                setup_dir = create_unique_directory(fs::temp_directory_path(), L"cyinstall-setup-");
                setup     = extract_embedded_setup(setup_dir);
            }
            cfg.manifest_file   = setup.manifest;
            cfg.version         = info->value("version", "");
            cfg.engine_dir      = setup.engine_dir;
            cfg.license_text    = setup.license;
            if (info->value("online", false)) {
                cfg.repo    = info->value("repo", "");
                cfg.channel = info->value("channel", "stable");
            } else {
                cfg.payload        = path_to_utf8(setup.payload);
                cfg.payload_sha256 = info->value("payload_sha256", "");
            }
            cfg.app_id = info->value("app_id", "");
            cfg.setup  = std::move(setup);
            const auto installed = find_installed(cfg.app_id, cfg.scope);
            bool missing = installed && installed->package_name.empty() && detail::installation_folder_missing(*installed);
            if (missing) {
                const auto recorded = SemVer::parse(installed->version), offered = SemVer::parse(cfg.version);
                if (!silent && recorded && offered && *offered < *recorded) missing = false;
            }
            cfg.mode             = installed && !missing ? Mode::Maintenance : Mode::Install;
            if (missing) cfg.scope = installed->scope;
            cfg.wait_for_elevated = !setup_files.empty();
            // The elevated setup extracts itself again (Windows) or uses the same files (Linux, waited for).
            if (const auto c = silent ? std::optional<int>() : elevate_for(installed, cfg.wait_for_elevated)) {
                std::vector<std::string> errors;
                remove_tree(setup_dir, errors);
                return *c;
            }

            if (silent) {   // no window at all
                // Installed already: a setup that carries its package updates an older version, repairs
                // a damaged installation of its own version, and otherwise changes nothing. The options
                // of a first installation (--dir, --options, --set) do not apply.
                const bool again = cfg.mode != Mode::Install && installed && !cfg.payload.empty();
                if (cfg.mode != Mode::Install && !again) {
                    code = static_cast<int>(ExitCode::AlreadyInstalled);
                } else {
                    InstallRequest r;
                    if (!cfg.repo.empty()) {
                        r.repo    = cfg.repo;
                        r.channel = cfg.channel;
                        r.trusted_manifest = cfg.manifest_file;   // the policy this online setup was built with
                    } else {
                        r.manifest_file  = cfg.manifest_file;
                        r.payload        = cfg.payload;
                        r.payload_sha256 = cfg.payload_sha256;
                        r.version        = cfg.version;
                    }
                    r.scope                    = cfg.scope;
                    if (!dir.empty()) r.install_dir = path_from_utf8(dir);
                    r.options                  = collect_options(options_file, sets);
                    r.engine_dir               = cfg.engine_dir;
                    r.install_prereqs          = install_prereqs;
                    r.install_optional_prereqs = install_optional;
                    if (!cfg.after_restart)
                        r.resume_after_restart = [args = cfg.launch_args]() -> std::optional<std::pair<fs::path, std::wstring>> {
                            if (!restartable_executable()) return std::nullopt;
                            return std::pair{current_executable(), args + (args.empty() ? L"" : L" ") + L"--after-restart"};
                        };
                    TeeEventSink                   tee;
                    std::unique_ptr<FileEventSink> file;
                    if (!log_file.empty()) {
                        file = std::make_unique<FileEventSink>(path_from_utf8(log_file).wstring());
                        tee.add(file.get());
                    }
                    NonInteractivePrompt prompt(true);
                    CancellationToken    cancel;
                    OperationContext     ctx{tee, prompt, cancel, true, cfg.lang};
                    try {
                        if (again) {
                            SetupAgainRequest s;
                            s.app_id                   = cfg.app_id;
                            s.scope                    = installed->scope;
                            s.manifest_file            = cfg.manifest_file;
                            s.payload                  = cfg.payload;
                            s.payload_sha256           = cfg.payload_sha256;
                            s.version                  = cfg.version;
                            s.engine_dir               = cfg.engine_dir;
                            s.install_prereqs          = install_prereqs;
                            s.install_optional_prereqs = install_optional;
                            s.allow_downgrade          = allow_downgrade;
                            code = run_setup_again(s, ctx).value("code", 0);
                        } else {
                            code = run_install(r, ctx).value("code", 0);
                        }
                    } catch (const ElevationRequired&) {   // --scope machine: the same setup, elevated
                        try {
                            code = start_elevated(current_executable(), current_arguments(), current_executable().parent_path(), true, true);
                        } catch (const Error& denied) {   // rights refused: its code (9), no message box
                            tee.log(LogLevel::Error, denied.what());
                            code = static_cast<int>(denied.code());
                        }
                    } catch (const Error& e) {
                        tee.log(LogLevel::Error, e.what());
                        code = static_cast<int>(e.code());
                    } catch (const std::exception& e) {
                        tee.log(LogLevel::Error, e.what());
                        code = static_cast<int>(ExitCode::Error);
                    }
                }
                std::vector<std::string> errors;
                remove_tree(setup_dir, errors);
                return code;
            }
        } else {
            return message(L"CyInstaller " + widen(kEngineVersion) +
                               L"\n\nThis is the installation interface. Run a setup, or use cyinstall.exe on the command line.",
                           MessageIcon::info);
        }
    } catch (const Error& e) {   // the documented exit code (docs/07-cli.md §4), not a generic one
        return message(widen(localize_message(e.what(), cfg.lang)), MessageIcon::error, static_cast<int>(e.code()));
    } catch (const std::exception& e) {
        return message(widen(e.what()), MessageIcon::error, static_cast<int>(ExitCode::Error));
    }

    register_translations();
    Host        host;
    HostOptions ho;
    ho.title  = L"CyInstaller";
    ho.hidden = !cfg.capture_dir.empty();
    if (!host.create(ho)) {
        if (!setup_files.empty()) return kSetupWindowUnavailable;   // the .run setup goes on in the terminal
        return message(L"Cannot create the window.", MessageIcon::error);
    }
    cyui::setLocale(cfg.lang.c_str());
    if (!cfg.capture_dir.empty()) fs::create_directories(cfg.capture_dir);

    {
        App ui(cfg, host);
        while (!ui.done() && host.begin_frame()) {
            ui.frame();
            host.end_frame();
        }
        code = ui.exit_code();
    }
    host.destroy();

    if (!setup_dir.empty()) {
        std::vector<std::string> errors;
        remove_tree(setup_dir, errors);
    }
    if (!cfg.relocation_dir.empty()) schedule_delayed_delete({{cfg.relocation_dir, true}});
#ifdef _WIN32
    CoUninitialize();
#endif
    return code;
}
