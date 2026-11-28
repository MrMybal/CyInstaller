#include "studio.hpp"
#include <cyi/events.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <CLI11.hpp>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#endif

using namespace cyi;

int studio_main(std::vector<std::string> args) {
    std::string project, lang="fr", capture, key;
    bool validate=false, build=false;
    CLI::App cli{"CyInstallerStudio — installer authoring for Windows and Linux"};
    cli.set_version_flag("--version","CyInstallerStudio 0.1.0");
    cli.add_option("--project",project,"studio.json, cyinstaller.json or project folder");
    cli.add_option("--lang",lang,"fr or en")->check(CLI::IsMember({"fr","en"}));
    cli.add_option("--capture-dir",capture,"Render page captures without desktop input");
    cli.add_flag("--validate",validate,"Validate the project, writing JSON diagnostics");
    cli.add_flag("--build",build,"Generate the project release without opening a window");
    cli.add_option("--key",key,"Private key file, kept outside the project");
    std::vector<const char*> argv;for(const auto& a:args)argv.push_back(a.c_str());
    try{cli.parse(static_cast<int>(argv.size()),argv.data());}catch(const CLI::ParseError& e){return cli.exit(e);}
    try {
        const auto engine=current_executable().parent_path();
        if(validate||build){
            if(project.empty())throw std::runtime_error("--project is required");
            auto p=studio::Project::open(path_from_utf8(project));
            const auto secret=path_from_utf8(key);
            const auto issues=p.validate(engine,secret,build);
            json result=json::array();bool bad=false;
            for(const auto& issue:issues){result.push_back({{"field",issue.field},{"message",lang=="fr"?issue.fr:issue.en},{"warning",issue.warning}});bad|=!issue.warning;}
            if(bad){std::cout<<json({{"code",2},{"diagnostics",result}}).dump()<<'\n';return 2;}
            if(!build){std::cout<<json({{"code",0},{"diagnostics",result}}).dump()<<'\n';return 0;}
            const auto req=p.release_request(engine,secret);p.save();JsonEventSink sink;std::cout<<build_release(req,sink).dump()<<'\n';return 0;
        }
#ifdef _WIN32
        const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#endif
        ui::Host host;ui::HostOptions options;options.title=L"CyInstallerStudio";options.width_dp=1200;options.height_dp=820;options.hidden=!capture.empty();options.resizable=true;
        if(!capture.empty())fs::create_directories(path_from_utf8(capture));
        if(!host.create(options))throw std::runtime_error("Cannot create the Studio window");
        {
            studio::Studio app(host,lang,engine,path_from_utf8(capture));
            if(!project.empty())app.open(path_from_utf8(project));
            while(!app.done()&&host.begin_frame()){app.frame();host.end_frame();}
        }
        host.destroy();
#ifdef _WIN32
        if(SUCCEEDED(com))CoUninitialize();
#endif
        return 0;
    }catch(const std::exception& e){
        if(validate||build||!capture.empty()){std::cout<<json({{"code",1},{"message",e.what()}}).dump()<<'\n';return 1;}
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
