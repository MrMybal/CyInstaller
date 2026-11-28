#include "cyi/security.hpp"
#include "cyi/state.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "cyi/portable.hpp"
#include "cyi/operations.hpp"
#include "cyi/fs_safety.hpp"
#include "sys.hpp"

#include <algorithm>
#include <atomic>

namespace cyi {

using json = nlohmann::json;

namespace {

json path_json(const fs::path& p) { return p.empty() ? json() : json(path_to_utf8(p)); }

fs::path json_path(const json& j, const char* key)
{
    if (!j.contains(key) || !j[key].is_string()) return {};
    return path_from_utf8(j[key].get<std::string>());
}

} // namespace

json Receipt::to_json() const
{
    json files_j = json::array();
    for (const auto& f : files) {
        json fj = {{"path", f.path}, {"sha256", f.sha256}, {"size", f.size}};
        if (!f.component.empty()) fj["component"] = f.component;
        files_j.push_back(std::move(fj));
    }
    json extra_j = json::array();
    for (const auto& [p, c] : paths.extra) extra_j.push_back({{"path", path_to_utf8(p)}, {"category", to_string(c)}});
    json created_j = json::array();
    for (const auto& d : created_dirs) created_j.push_back(path_to_utf8(d));

    json result = {
        {"schema_version", schema_version},
        {"app_id", app_id},
        {"name", name},
        {"file_name", file_name},
        {"publisher", publisher},
        {"version", version},
        {"channel", channel},
        {"scope", to_string(scope)},
        {"portable", portable},
        {"arch", arch},
        {"install_dir", path_to_utf8(install_dir)},
        {"source", {{"github", github}}},
        {"installed_at", installed_at},
        {"updated_at", updated_at},
        {"engine", {{"version", engine_version}, {"protocol", engine_protocol}}},
        {"manifest_sha256", manifest_sha256},
        {"publisher_key", publisher_key},
        {"options", options},
        {"components", components},
        {"paths",
         {{"config", path_json(paths.config)},
          {"data", path_json(paths.data)},
          {"cache", path_json(paths.cache)},
          {"logs", path_json(paths.logs)},
          {"extra", extra_j}}},
        {"files", files_j},
        {"integrations", integrations},
        {"created_dirs", created_j},
        {"prerequisites", prerequisites},
        {"previous_version", previous_version.empty() ? json() : json(previous_version)},
        {"payload", {{"file", payload.file}, {"sha256", payload.sha256}, {"size", payload.size}}},
    };
    if (signing.mode != "ed25519") result["signing"] = signing_policy_json(installed_signing_policy(*this));
    if (!package_name.empty()) result["package"] = {{"type", "deb"}, {"name", package_name}, {"version", package_version}};
    if (rebuilt) result["rebuilt"] = true;
    if(portable) {
        const auto relative=[&](const fs::path& path)->std::string {
            if(path.empty())return {};
            if(!path_is_within(fs::weakly_canonical(path),fs::weakly_canonical(install_dir)))
                throw Error(ExitCode::InvalidManifest,"portable state cannot refer outside its application folder");
            return path_to_utf8(path.lexically_relative(install_dir));
        };
        result["install_dir"]=".";
        result["paths"]["config"]=relative(paths.config);result["paths"]["data"]=relative(paths.data);
        result["paths"]["cache"]=relative(paths.cache);result["paths"]["logs"]=relative(paths.logs);
        result["paths"]["extra"]=json::array();result["created_dirs"]=json::array();
        for(const auto& path:created_dirs)result["created_dirs"].push_back(relative(path));
    }
    return result;
}

Receipt Receipt::from_json(const json& j)
{
    try {
        Receipt r;
        r.schema_version = j.at("schema_version").get<int>();
        if (r.schema_version > kReceiptSchemaVersion)
            throw Error(ExitCode::ProtocolTooOld, "receipt was written by a newer engine (schema " +
                                                      std::to_string(r.schema_version) + ")");
        r.app_id    = j.at("app_id").get<std::string>();
        r.name      = j.value("name", r.app_id);
        r.file_name = j.value("file_name", "");
        r.publisher = j.value("publisher", "");
        r.version   = j.at("version").get<std::string>();
        if (!SemVer::parse(r.version)) throw Error(ExitCode::InvalidManifest, "receipt has an invalid version \"" + r.version + "\"");
        r.channel   = j.value("channel", "stable");
        r.scope     = scope_from_string(j.value("scope", "user")).value_or(Scope::User);
        r.portable  = j.value("portable",false);
        if (j.contains("package")) {
            const auto& package = j.at("package");
            if (package.value("type", "") != "deb" || r.portable || r.scope != Scope::Machine)
                throw Error(ExitCode::InvalidManifest, "invalid native Debian installation receipt");
            r.package_name = package.at("name").get<std::string>();
            r.package_version = package.at("version").get<std::string>();
            if (r.package_name.empty() || r.package_version.empty())
                throw Error(ExitCode::InvalidManifest, "incomplete native Debian installation receipt");
        }
        r.arch      = j.value("arch", "x64");
        r.install_dir = json_path(j, "install_dir");
        if (j.contains("source")) r.github = j["source"].value("github", "");
        r.installed_at = j.value("installed_at", "");
        r.updated_at   = j.value("updated_at", "");
        if (j.contains("engine")) {
            r.engine_version  = j["engine"].value("version", "");
            r.engine_protocol = j["engine"].value("protocol", 0);
        }
        r.manifest_sha256 = j.value("manifest_sha256", "");
        r.publisher_key   = j.value("publisher_key", "");
        if (j.contains("signing")) r.signing = signing_policy_from_json(j.at("signing"));
        else r.signing.publisher_key = r.publisher_key;
        r.options         = j.value("options", json::object());
        r.components      = j.value("components", std::vector<std::string>{});
        if (j.contains("paths") && j["paths"].is_object()) {
            const json& p   = j["paths"];
            r.paths.config  = json_path(p, "config");
            r.paths.data    = json_path(p, "data");
            r.paths.cache   = json_path(p, "cache");
            r.paths.logs    = json_path(p, "logs");
            for (const auto& e : p.value("extra", json::array())) {
                auto cat = path_category_from_string(e.value("category", ""));
                if (cat) r.paths.extra.emplace_back(path_from_utf8(e.at("path").get<std::string>()), *cat);
            }
        }
        for (const auto& f : j.value("files", json::array()))
            r.files.push_back({f.at("path").get<std::string>(), f.value("sha256", ""), f.value("size", uint64_t{0}),
                               f.value("component", "")});
        for (const auto& i : j.value("integrations", json::array())) r.integrations.push_back(i);
        for (const auto& d : j.value("created_dirs", json::array()))
            if (d.is_string()) r.created_dirs.push_back(path_from_utf8(d.get<std::string>()));
        for (const auto& p : j.value("prerequisites", json::array())) r.prerequisites.push_back(p);
        if (j.contains("previous_version") && j["previous_version"].is_string())
            r.previous_version = j["previous_version"].get<std::string>();
        r.rebuilt = j.contains("rebuilt") && j["rebuilt"].is_boolean() && j["rebuilt"].get<bool>();
        if (j.contains("payload") && j["payload"].is_object()) {
            r.payload.file   = j["payload"].value("file", "");
            r.payload.sha256 = j["payload"].value("sha256", "");
            r.payload.size   = j["payload"].value("size", uint64_t{0});
        }
        if(r.portable) {
            if(!portable_root()||r.app_id!=portable_app_id()||r.scope!=Scope::User||!r.integrations.empty()||!r.paths.extra.empty())
                throw Error(ExitCode::InvalidManifest,"portable receipt does not match this portable folder");
            if(r.install_dir!=fs::path("."))throw Error(ExitCode::InvalidManifest,"portable install_dir must be relative to its own folder");
            r.install_dir=*portable_root();
            r.paths.config=resolve_portable_path(r.paths.config);r.paths.data=resolve_portable_path(r.paths.data);
            r.paths.cache=resolve_portable_path(r.paths.cache);r.paths.logs=resolve_portable_path(r.paths.logs);
            for(auto& path:r.created_dirs)path=resolve_portable_path(path);
        }
        if (r.install_dir.empty()) throw Error(ExitCode::InvalidManifest, "receipt has no install_dir");
        return r;
    } catch (const json::exception& e) {
        throw Error(ExitCode::InvalidManifest, std::string("invalid receipt: ") + e.what());
    }
}

AppIdentity Receipt::identity() const
{
    std::string fallback = name;
    fallback.erase(std::remove(fallback.begin(), fallback.end(), ' '), fallback.end());
    return {app_id, name, file_name.empty() ? fallback : file_name};
}

fs::path state_root(Scope scope)
{
    if (const auto root = portable_root()) return *root / kEngineFolder / L"state";
    // With administrator rights, nothing is read from or written to the machine state before it is
    // known to belong to the administrators.
    if (scope == Scope::Machine) secure_machine_state_root();
    return known_folders(scope).cyi_state;
}

fs::path app_state_dir(Scope scope, std::string_view app_id) {
    if(portable_root()) {
        if(scope!=Scope::User||app_id!=portable_app_id())throw Error(ExitCode::InvalidArgs,"this engine belongs to another portable application");
        return resolve_portable_path(fs::path(kEngineFolder)/L"state");
    }
    return state_root(scope) / L"apps" / widen(app_id);
}

fs::path app_user_state_dir(Scope scope, std::string_view app_id)
{
    if (scope == Scope::User) return app_state_dir(scope, app_id);
    return state_root(Scope::User) / L"machine-apps" / widen(app_id);
}

void secure_machine_state_root()
{
    if(portable_root())return;
    static std::atomic<bool> done{false};
    if (done || sandbox_root() || !is_elevated()) return;
    const fs::path root = known_folders(Scope::Machine).cyi_state;
    std::error_code ec;
    fs::create_directories(root.parent_path(), ec);
    sys::restrict_to_administrators(root);   // throws when the folder cannot be trusted
    done = true;
}

fs::path receipt_path(Scope scope, std::string_view app_id) { return app_state_dir(scope, app_id) / L"receipt.json"; }

std::optional<Receipt> load_receipt(Scope scope, std::string_view app_id)
{
    if(portable_root()&&scope==Scope::Machine)return std::nullopt;
    const fs::path file = receipt_path(scope, app_id);
    std::error_code ec;
    if (!fs::exists(file, ec)) return std::nullopt;
    try {
        auto receipt = Receipt::from_json(read_json_file(file));
        if (portable_root() && !receipt.portable) throw Error(ExitCode::InvalidManifest, "this is not a portable receipt");
        return receipt;
    } catch (const Error& e) {
        // Written by a newer engine, not readable right now, or a portable copy (whose state is never
        // rebuilt): reported as it is.
        if (e.code() != ExitCode::InvalidManifest || portable_root()) throw;
    }
    // Damaged (a disk problem, a file edited by hand): the same as lost. It is kept aside, and repair
    // or the setup rebuild the receipt from the installation folder.
    fs::path aside = file;
    aside.replace_filename(L"receipt.damaged.json");
    fs::remove(aside, ec);
    fs::rename(file, aside, ec);
    return std::nullopt;
}

void save_receipt(const Receipt& receipt)
{
    if(receipt.portable!=portable_root().has_value())throw Error(ExitCode::InvalidArgs,"portable state cannot be mixed with installed application state");
    if (receipt.scope == Scope::Machine) secure_machine_state_root();
    write_json_atomic(receipt_path(receipt.scope, receipt.app_id), receipt.to_json());
}

std::vector<Receipt> list_receipts(Scope scope)
{
    if(portable_root()) { if(scope==Scope::User) {if(auto r=load_receipt(scope,portable_app_id()))return {*r};} return {}; }
    std::vector<Receipt> out;
    const fs::path       apps = state_root(scope) / L"apps";
    std::error_code      ec;
    if (!fs::is_directory(apps, ec)) return out;
    for (const auto& entry : fs::directory_iterator(apps, ec)) {
        const fs::path file = entry.path() / L"receipt.json";
        if (!fs::exists(file, ec)) continue;
        try {
            out.push_back(Receipt::from_json(read_json_file(file)));
        } catch (const std::exception&) {
            // A damaged receipt is reported by `repair`, not by `list`.
        }
    }
    return out;
}

std::optional<Receipt> find_installed(std::string_view app_id, std::optional<Scope> scope)
{
    if (scope) return load_receipt(*scope, app_id);
    // A bundled engine belongs to its own copy even if a user-scope installation has the same ID.
    const auto exe = current_executable();
    if (!portable_root() && app_id_of_engine(exe) == app_id) {
        const auto info = read_json_file(exe.parent_path() / "app-install.json");
        if (const auto own_scope = scope_from_string(info.value("scope", ""))) return load_receipt(*own_scope, app_id);
    }
    if (auto r = load_receipt(Scope::User, app_id)) return r;
    return load_receipt(Scope::Machine, app_id);
}

std::optional<std::string> app_id_of_engine(const fs::path& exe)
{
    if(portable_root())return portable_app_id();
    const fs::path dir = exe.parent_path();
    if (!iequals(dir.filename().wstring(), L"_cyinstall")) return std::nullopt;
    std::error_code ec;
    if (!fs::exists(dir / L"app-install.json", ec)) return std::nullopt;
    try {
        const std::string id = read_json_file(dir / L"app-install.json").value("app_id", "");
        if (is_valid_app_id(id)) return id;
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

OperationLock::OperationLock(Scope scope, std::string_view app_id, std::string_view operation)
{
    if (scope == Scope::Machine) secure_machine_state_root();
    const fs::path dir = app_state_dir(scope, app_id);
    fs::create_directories(dir);
    const fs::path file = dir / L"lock";

    const std::string info = json{{"pid", static_cast<int>(current_process_id())},
                                  {"operation", operation},
                                  {"started_at", utc_now_iso8601()}}
                                 .dump();
    handle_ = sys::lock_file(file, info);
    if (!handle_) throw Error(ExitCode::Locked, "another operation is already running on " + std::string(app_id));
}

OperationLock::~OperationLock() { release(); }

void OperationLock::release() noexcept
{
    sys::unlock_file(handle_);
    handle_ = nullptr;
}

} // namespace cyi
