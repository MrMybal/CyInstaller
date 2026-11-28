// Local-only GitHub CLI fixture: no network and no workflow execution.
#include <cyi/fs_util.hpp>
#include <cyi/signing.hpp>
#include <cyi/text.hpp>
#include <cstdlib>
#include <iostream>
#include <fstream>
using namespace cyi;
using json = nlohmann::json;
int run_fixture(const std::vector<std::string>& a) {
    try {
        const auto* value = std::getenv("CYI_FAKE_GH_ROOT"); if (!value) return 1;
        const auto dir = path_from_utf8(value); fs::create_directories(dir);
        { std::ofstream log(dir / "calls.jsonl", std::ios::app); log << json(a).dump() << '\n'; }
        auto option = [&](const std::string& name) { for (size_t i=0;i+1<a.size();++i) if(a[i]==name)return a[i+1]; return std::string{}; };
        const auto options = fs::is_regular_file(dir / "options.json") ? read_json_file(dir / "options.json") : json::object();
        if (a.size()<2) return 1;
        if (a[0]=="record-sign" && a.size()==2) return 0;
        if (a[0]=="release") {
            if(a.size()<3)return 1;
            const auto release=dir/path_from_utf8(a[2]);
            if(a[1]=="view") {
                if(!fs::is_directory(release))return 1;
                json assets=json::array();for(const auto& f:fs::directory_iterator(release))if(f.is_regular_file())assets.push_back({{"name",path_to_utf8(f.path().filename())}});
                std::cout<<json({{"isDraft",!options.value("published",false) && a[2]!="cyinstaller-trust"},{"isPrerelease",a[2]=="cyinstaller-trust"},{"assets",assets}}).dump();return 0;
            }
            if(a[1]=="create") {fs::create_directories(release);return 0;}
            if(a[1]=="upload") {fs::copy_file(path_from_utf8(a[3]),release/path_from_utf8(a[3]).filename(),fs::copy_options::overwrite_existing);return 0;}
            if(a[1]=="download") {const auto to=path_from_utf8(option("--dir"));fs::create_directories(to);fs::copy_file(release/path_from_utf8(option("--pattern")),to/path_from_utf8(option("--pattern")),fs::copy_options::overwrite_existing);return 0;}
            if(a[1]=="edit") {write_text_atomic(dir/"published",a[2]);return 0;}
        }
        if(a[0]=="workflow" && a[1]=="run") {
            std::string tag,id;for(const auto& arg:a){if(arg.starts_with("release_tag="))tag=arg.substr(12);if(arg.starts_with("request_id="))id=arg.substr(11);}
            write_json_atomic(dir/"run.json",{{"request",id},{"tag",tag}});
            const auto file=dir/path_from_utf8(tag)/"update.json";
            if(options.value("change_metadata",false)){auto doc=read_json_file(file);doc["channel"]="beta";write_json_atomic(file,doc);}
            const auto* key=std::getenv("CYI_FAKE_GH_KEY");if(!key)return 1;
            const auto raw=read_file_bytes(path_from_utf8(key));
            std::string secret(raw.begin(),raw.end());while(!secret.empty() && (secret.back()=='\n'||secret.back()=='\r'))secret.pop_back();
            const auto signature=options.value("bad_signature",false)?"invalid":sign_data(read_file_bytes(file),secret);
            write_text_atomic(file.parent_path()/"update.json.sig",signature);
            return 0;
        }
        if(a[0]=="run" && a[1]=="list") {
            const auto run=read_json_file(dir/"run.json");
            std::cout<<json::array({{{"databaseId",1},{"displayTitle","CyInstaller signing "+run.at("request").get<std::string>()},{"status","completed"},{"conclusion","success"},{"url","https://example.invalid/local-fixture"}}}).dump();return 0;
        }
        return 1;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    for (int i=1;i<argc;++i) arguments.push_back(narrow(argv[i]));
    return run_fixture(arguments);
}
#else
int main(int argc, char** argv) { return run_fixture({argv+1,argv+argc}); }
#endif
