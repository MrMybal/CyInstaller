#include "cyi/state.hpp"

#include "cyi/fs_util.hpp"
#include "cyi/platform.hpp"
#include "cyi/text.hpp"
#include "win_util.hpp"

#include <aclapi.h>
#include <sddl.h>

#include <algorithm>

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

    return {
        {"schema_version", schema_version},
        {"app_id", app_id},
        {"name", name},
        {"file_name", file_name},
        {"publisher", publisher},
        {"version", version},
        {"channel", channel},
        {"scope", to_string(scope)},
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
        r.channel   = j.value("channel", "stable");
        r.scope     = scope_from_string(j.value("scope", "user")).value_or(Scope::User);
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
        if (j.contains("payload") && j["payload"].is_object()) {
            r.payload.file   = j["payload"].value("file", "");
            r.payload.sha256 = j["payload"].value("sha256", "");
            r.payload.size   = j["payload"].value("size", uint64_t{0});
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

fs::path state_root(Scope scope) { return known_folders(scope).cyi_state; }

fs::path app_state_dir(Scope scope, std::string_view app_id) { return state_root(scope) / L"apps" / widen(app_id); }

fs::path app_user_state_dir(Scope scope, std::string_view app_id)
{
    if (scope == Scope::User) return app_state_dir(scope, app_id);
    return state_root(Scope::User) / L"machine-apps" / widen(app_id);
}

void secure_machine_state_root()
{
    static bool done = false;
    if (done || sandbox_root() || !is_elevated()) return;
    done = true;
    const fs::path root = state_root(Scope::Machine);
    std::error_code ec;
    fs::create_directories(root, ec);
    // SYSTEM and Administrators: full control; Users: read and execute. Inherited by everything below.
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)",
                                                              SDDL_REVISION_1, &sd, nullptr))
        return;
    BOOL present = FALSE, defaulted = FALSE;
    PACL dacl    = nullptr;
    if (GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted) && present) {
        std::wstring path = root.wstring();
        SetNamedSecurityInfoW(path.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, dacl, nullptr);
    }
    LocalFree(sd);
}

fs::path receipt_path(Scope scope, std::string_view app_id) { return app_state_dir(scope, app_id) / L"receipt.json"; }

std::optional<Receipt> load_receipt(Scope scope, std::string_view app_id)
{
    const fs::path file = receipt_path(scope, app_id);
    std::error_code ec;
    if (!fs::exists(file, ec)) return std::nullopt;
    return Receipt::from_json(read_json_file(file));
}

void save_receipt(const Receipt& receipt)
{
    if (receipt.scope == Scope::Machine) secure_machine_state_root();
    write_json_atomic(receipt_path(receipt.scope, receipt.app_id), receipt.to_json());
}

std::vector<Receipt> list_receipts(Scope scope)
{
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
    if (auto r = load_receipt(Scope::User, app_id)) return r;
    return load_receipt(Scope::Machine, app_id);
}

std::optional<std::string> app_id_of_engine(const fs::path& exe)
{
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

    HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, 0 /* exclusive */, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED)
            throw Error(ExitCode::Locked, "another operation is already running on " + std::string(app_id));
        win::throw_error("cannot create lock file " + path_to_utf8(file), err);
    }
    const std::string info = json{{"pid", static_cast<int>(GetCurrentProcessId())},
                                  {"operation", operation},
                                  {"started_at", utc_now_iso8601()}}
                                 .dump();
    DWORD written = 0;
    WriteFile(h, info.data(), static_cast<DWORD>(info.size()), &written, nullptr);
    handle_ = h;
}

OperationLock::~OperationLock() { release(); }

void OperationLock::release() noexcept
{
    if (handle_) {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
}

} // namespace cyi
