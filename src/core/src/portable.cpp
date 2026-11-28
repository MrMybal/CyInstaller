#include <cyi/portable.hpp>
#include <cyi/state.hpp>
#include <cyi/operations.hpp>
#include <cyi/error.hpp>
#include <cyi/fs_safety.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/platform.hpp>
#include <cyi/text.hpp>
#include <algorithm>

namespace cyi {
namespace { std::optional<fs::path> root; std::string identity; }
std::optional<fs::path> portable_root() { return root; }
std::string portable_app_id() { return identity; }
void configure_portable(const fs::path& requested) {
    root.reset(); identity.clear();
    fs::path candidate=requested;
    if(candidate.empty()) {
        const auto engine=current_executable().parent_path();
        if(engine.filename()!=kEngineFolder)return;
        candidate=engine.parent_path();
        if(!fs::exists(candidate/kEngineFolder/L"portable.json"))return;
    }
    candidate=fs::weakly_canonical(fs::absolute(candidate));
    if(candidate==candidate.root_path())throw Error(ExitCode::InvalidArgs,"a portable folder cannot be a filesystem root");
    if(!path_is_within(fs::weakly_canonical(candidate/kEngineFolder),candidate))throw Error(ExitCode::InvalidArgs,"the portable engine folder escapes its application folder");
    if(!path_is_within(fs::weakly_canonical(candidate/kEngineFolder/L"state"),candidate))throw Error(ExitCode::InvalidArgs,"the portable state folder escapes its application folder");
    const auto marker=read_json_file(candidate/kEngineFolder/L"portable.json");
    const auto id=marker.value("app_id",std::string{});
    if(marker.value("portable_format",0)!=1||!is_valid_app_id(id))throw Error(ExitCode::InvalidManifest,"invalid portable application marker");
    root=candidate;identity=id;
}
std::wstring portable_argument() { return root?L" --portable-dir "+quote_argument(root->wstring()):L""; }
bool valid_portable_path(const std::string& path) {
    if(path.empty()||path=="."||path.find_first_of("\\:{}*?\"<>|")!=std::string::npos||path.front()=='/'||path.back()=='/')return false;
    if(std::any_of(path.begin(),path.end(),[](unsigned char c){return c<32;}))return false;
    const auto p=path_from_utf8(path);
    if(p.is_absolute())return false;
    for(const auto& part:p){const auto name=path_to_utf8(part);if(part==L".."||part==L"."||name.empty()||name.back()=='.'||name.back()==' ')return false;}
    const auto first=path_to_utf8(*p.begin());
    return !iequals(first,"_cyinstall")&&!iequals(first,"_hooks")&&
        !iequals(first,"CyInstallerUpdate")&&!iequals(first,"CyInstallerUpdate.exe");
}
fs::path resolve_portable_path(const fs::path& relative) {
    if(!root)throw Error(ExitCode::InvalidArgs,"a portable receipt requires its portable folder");
    if(relative.empty())return {};
    if(relative.is_absolute())throw Error(ExitCode::InvalidManifest,"portable state must use relative paths");
    const auto resolved=fs::weakly_canonical(*root/relative);
    if(!path_is_within(resolved,*root))throw Error(ExitCode::InvalidManifest,"portable state escapes its application folder");
    return resolved;
}
fs::path portable_work_path(const fs::path& path,const wchar_t* suffix) {
    if(root&&path_equals(fs::weakly_canonical(path),*root))return resolve_portable_path(fs::path(kEngineFolder)/L"work"/fs::path(suffix));
    if(root&&path_equals(fs::weakly_canonical(path),*root/kEngineFolder))return resolve_portable_path(fs::path(kEngineFolder)/L"work"/(std::wstring(L"engine")+suffix));
    return fs::path(path).concat(suffix);
}
void apply_portable_policy(Manifest& m) {
    const auto local=[](const std::string& dir){return "{install_dir}/"+dir;};
    m.paths.config=local(m.portable.config);m.paths.data=local(m.portable.data);
    m.paths.cache=local(m.portable.cache);m.paths.logs=local(m.portable.logs);m.paths.extra.clear();
    for(const auto& dir:{m.portable.config,m.portable.data,m.portable.cache,m.portable.logs}) {m.mutable_files.push_back(dir);m.mutable_files.push_back(dir+"/**");}
    for(const auto& dir:m.portable.preserve){m.mutable_files.push_back(dir);m.mutable_files.push_back(dir+"/**");}
    m.shortcuts.clear();m.file_associations.clear();m.url_protocols.clear();m.path_env.clear();m.registry.clear();
    m.hooks.clear();m.legacy={};m.prerequisites.clear();m.processes.extra_names.clear();
    for(auto& option:m.options)option.create=false;
    m.install.scopes={Scope::User};m.install.default_scope=Scope::User;
}
}
