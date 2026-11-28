#include "studio.hpp"
#include "self_update.hpp"
#include <cyi/events.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <CLI11.hpp>
#include <iostream>
#include <csignal>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#endif

using namespace cyi;

#ifndef _WIN32
namespace {
volatile std::sig_atomic_t studio_close_requested = 0;
void request_studio_close(int) { studio_close_requested = 1; }
}
#endif

int studio_main(std::vector<std::string> args) {
    std::string project, lang="fr", capture, key;
    bool validate=false, build=false, update_studio=false;
    std::string updated_from;
    CLI::App cli{"CyInstallerStudio — installer authoring for Windows and Linux"};
    cli.set_version_flag("--version","CyInstallerStudio 0.1.0");
    cli.add_option("--project",project,"studio.json, cyinstaller.json or project folder");
    cli.add_option("--lang",lang,"fr or en")->check(CLI::IsMember({"fr","en"}));
    cli.add_option("--capture-dir",capture,"Render page captures without desktop input");
    cli.add_flag("--validate",validate,"Validate the project, writing JSON diagnostics");
    cli.add_flag("--build",build,"Generate the project release without opening a window");
    cli.add_flag("--update-studio",update_studio,"Open this Studio copy's update window");
    cli.add_option("--cy-updated-from",updated_from,"Previous Studio version after an update");
    cli.add_option("--key",key,"Private key file, kept outside the project");
    std::string root_policy, provider, gh, workflow, workflow_ref;
    bool github_sign = false, publish = false;
    cli.add_option("--root-policy", root_policy, "Public root-signed authorization document");
    cli.add_option("--signing-provider", provider, "local or github_actions")->check(CLI::IsMember({"local", "github_actions"}));
    cli.add_flag("--sign-github", github_sign, "Explicitly start the configured GitHub signing workflow");
    cli.add_flag("--publish", publish, "Publish after remote signature verification (requires --sign-github)");
    cli.add_option("--gh", gh, "GitHub CLI executable, otherwise PATH");
    cli.add_option("--workflow", workflow, "Signing workflow filename");
    cli.add_option("--workflow-ref", workflow_ref, "Workflow ref, otherwise project setting");
    std::vector<const char*> argv;for(const auto& a:args)argv.push_back(a.c_str());
    try{cli.parse(static_cast<int>(argv.size()),argv.data());}catch(const CLI::ParseError& e){return cli.exit(e);}
    try {
        const auto engine=current_executable().parent_path();
        if (update_studio) {
            studio::open_self_update(engine, lang);
            return 0;
        }
        if (publish && !github_sign) throw std::runtime_error("--publish requires an explicit --sign-github request");
        const auto configure = [&](studio::Project& p) {
            if (!provider.empty()) p.signing_provider = provider;
            if (github_sign) p.signing_provider = "github_actions";
            if (!root_policy.empty()) p.root_policy = fs::absolute(path_from_utf8(root_policy));
            if (!gh.empty()) p.github_cli = fs::absolute(path_from_utf8(gh));
            if (!workflow.empty()) p.signing_workflow = workflow;
            if (!workflow_ref.empty()) p.signing_ref = workflow_ref;
            p.publish_after_signing = publish;
        };
        if(validate||build||github_sign){
            if(project.empty())throw std::runtime_error("--project is required");
            auto p=studio::Project::open(path_from_utf8(project));
            const auto secret=path_from_utf8(key);
            configure(p);
            const auto issues=p.validate(engine,secret,build);
            json result=json::array();bool bad=false;
            for(const auto& issue:issues){result.push_back({{"field",issue.field},{"message",lang=="fr"?issue.fr:issue.en},{"warning",issue.warning}});bad|=!issue.warning;}
            if(bad){std::cout<<json({{"code",2},{"diagnostics",result}}).dump()<<'\n';return 2;}
            if(!build&&!github_sign){std::cout<<json({{"code",0},{"diagnostics",result}}).dump()<<'\n';return 0;}
            p.save();JsonEventSink sink;
            if (build) result = build_release(p.release_request(engine,secret),sink);
            if (github_sign) { NonInteractivePrompt prompt(false); CancellationToken cancel; OperationContext context{sink,prompt,cancel,false,lang}; result = sign_release_on_github(p.github_signing_request(engine),context); }
            std::cout<<result.dump()<<'\n';return 0;
        }
#ifdef _WIN32
        const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#endif
        ui::Host host;ui::HostOptions options;options.title=L"CyInstallerStudio";options.width_dp=1200;options.height_dp=820;options.hidden=!capture.empty();options.resizable=true;
        if(!capture.empty())fs::create_directories(path_from_utf8(capture));
        if(!host.create(options))throw std::runtime_error("Cannot create the Studio window");
        {
            studio::Studio app(host,lang,engine,path_from_utf8(capture));
            if(!project.empty())app.open(path_from_utf8(project), configure, path_from_utf8(key));
#ifndef _WIN32
            std::signal(SIGTERM, request_studio_close);
            std::signal(SIGINT, request_studio_close);
#endif
            while(!app.done()&&host.begin_frame()){
#ifndef _WIN32
                if (studio_close_requested) { studio_close_requested = 0; host.request_close(); }
#endif
                app.frame();host.end_frame();
            }
        }
        host.destroy();
#ifdef _WIN32
        if(SUCCEEDED(com))CoUninitialize();
#endif
        return 0;
    }catch(const std::exception& e){
        if(validate||build||update_studio||!capture.empty()){std::cout<<json({{"code",1},{"message",e.what()}}).dump()<<'\n';return 1;}
        ui::show_message(widen(e.what()),ui::MessageIcon::error);return 1;
    }
}
#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    int argc=0;auto** argv=CommandLineToArgvW(GetCommandLineW(),&argc);std::vector<std::string> args;
    for(int i=0;i<argc;++i)args.push_back(narrow(argv[i]));LocalFree(argv);return studio_main(std::move(args));
}
#else
int main(int argc,char** argv){std::vector<std::string> args;for(int i=0;i<argc;++i)args.emplace_back(argv[i]);return studio_main(std::move(args));}
#endif
