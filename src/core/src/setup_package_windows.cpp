#include "cyi/security.hpp"
#include "cyi/setup_package.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/manifest.hpp"
#include "cyi/sha256.hpp"
#include "cyi/signing.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "win_util.hpp"

#include <cstring>
#include <fstream>

namespace cyi {

using json = nlohmann::json;

namespace {

constexpr WORD kLanguage = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);

struct Updater {
    HANDLE h = nullptr;
    explicit Updater(const fs::path& exe)
    {
        h = BeginUpdateResourceW(exe.c_str(), FALSE);
        if (!h) win::throw_error("cannot open " + path_to_utf8(exe) + " for resources");
    }
    ~Updater()
    {
        if (h) EndUpdateResourceW(h, TRUE);   // discard on failure
    }
    void add(LPCWSTR type, LPCWSTR name, const void* data, size_t size)
    {
        if (size > 0xFFFFFFFFull) throw Error(ExitCode::Error, "resource too large");
        if (!UpdateResourceW(h, type, name, kLanguage, const_cast<void*>(data), static_cast<DWORD>(size)))
            win::throw_error("cannot add a resource");
    }
    void add_file(LPCWSTR name, const fs::path& file)
    {
        const auto bytes = read_file_bytes(file);
        add(RT_RCDATA, name, bytes.data(), bytes.size());
    }
    void commit()
    {
        if (!EndUpdateResourceW(h, FALSE)) win::throw_error("cannot write the resources");
        h = nullptr;
    }
};

#pragma pack(push, 2)
struct IconDirEntry {
    BYTE  width, height, colors, reserved;
    WORD  planes, bit_count;
    DWORD bytes;
    DWORD offset;
};
struct GroupIconEntry {
    BYTE  width, height, colors, reserved;
    WORD  planes, bit_count;
    DWORD bytes;
    WORD  id;
};
#pragma pack(pop)

// Replaces icon group 1 (and its images) with the images of an .ico file.
void set_icon(Updater& u, const fs::path& ico)
{
    const auto data = read_file_bytes(ico);
    if (data.size() < 6 || data[2] != 1 || data[3] != 0) throw Error(ExitCode::InvalidArgs, path_to_utf8(ico) + " is not an .ico file");
    const WORD count = static_cast<WORD>(data[4] | (data[5] << 8));
    if (count == 0 || data.size() < 6 + count * sizeof(IconDirEntry)) throw Error(ExitCode::InvalidArgs, "invalid .ico file");

    std::vector<uint8_t> group(6 + count * sizeof(GroupIconEntry));
    group[2] = 1;
    group[4] = static_cast<uint8_t>(count & 0xFF);
    group[5] = static_cast<uint8_t>(count >> 8);
    for (WORD i = 0; i < count; ++i) {
        IconDirEntry e;
        std::memcpy(&e, data.data() + 6 + i * sizeof(IconDirEntry), sizeof(e));
        if (static_cast<uint64_t>(e.offset) + e.bytes > data.size()) throw Error(ExitCode::InvalidArgs, "invalid .ico file");
        u.add(RT_ICON, MAKEINTRESOURCEW(i + 1), data.data() + e.offset, e.bytes);
        GroupIconEntry g{e.width, e.height, e.colors, 0, e.planes, e.bit_count, e.bytes, static_cast<WORD>(i + 1)};
        std::memcpy(group.data() + 6 + i * sizeof(GroupIconEntry), &g, sizeof(g));
    }
    u.add(RT_GROUP_ICON, MAKEINTRESOURCEW(1), group.data(), group.size());
}

std::optional<std::pair<const void*, size_t>> find_resource(LPCWSTR name)
{
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC   res    = FindResourceExW(module, RT_RCDATA, name, kLanguage);
    if (!res) res = FindResourceW(module, name, RT_RCDATA);
    if (!res) return std::nullopt;
    HGLOBAL h = LoadResource(module, res);
    if (!h) return std::nullopt;
    return std::make_pair(LockResource(h), static_cast<size_t>(SizeofResource(module, res)));
}

void write_resource(LPCWSTR name, const fs::path& file)
{
    const auto r = find_resource(name);
    if (!r) throw Error(ExitCode::IntegrityFailed, "the setup is incomplete (" + narrow(name) + " missing)");
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(r->first), static_cast<std::streamsize>(r->second));
    if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(file));
}

} // namespace

json pack_setup(const PackRequest& req)
{
    const auto loaded = load_manifest_file(req.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
    const Manifest& m = *loaded.manifest;
    const auto security = req.security_dir.empty() ? req.cli_exe.parent_path() : req.security_dir;
    validate_security_resources(m.signing, security);
    if (m.signing.mode == "root") (void)verify_root_policy(read_json_file(security / "cyinstaller-trust.json"), m.app.id, m.signing.root_key);
    const auto      v = SemVer::parse(req.version);
    if (!v) throw Error(ExitCode::InvalidArgs, "invalid version \"" + req.version + "\"");

    std::error_code ec;
    for (const auto* f : {&req.ui_exe, &req.cli_exe})
        if (!fs::is_regular_file(*f, ec)) throw Error(ExitCode::InvalidArgs, "engine not found: " + path_to_utf8(*f));
    if (!req.online) {
        if (!fs::is_regular_file(req.payload_file, ec)) throw Error(ExitCode::InvalidArgs, "package not found: " + path_to_utf8(req.payload_file));
        list_archive(req.payload_file);   // validated now rather than on the user's machine
    }

    json info = {{"schema_version", 1},  {"app_id", m.app.id},       {"name", m.app.name},
                 {"version", v->to_string()}, {"online", req.online}, {"repo", m.github},
                 {"channel", req.channel}, {"engine_version", kEngineVersion}};
    if (!req.online) {
        info["payload_file"]   = narrow(req.payload_file.filename().wstring());
        info["payload_sha256"] = sha256_file(req.payload_file);
    }

    fs::create_directories(fs::absolute(req.out_file).parent_path());
    fs::copy_file(req.ui_exe, req.out_file, fs::copy_options::overwrite_existing);
    const fs::path assets = req.assets_dir.empty() ? req.manifest_file.parent_path() : req.assets_dir;
    {
        Updater           u(req.out_file);
        const std::string info_text = info.dump();
        u.add(RT_RCDATA, L"CYI_SETUP", info_text.data(), info_text.size());
        u.add_file(L"CYI_MANIFEST", req.manifest_file);
        if (!req.online) u.add_file(L"CYI_PAYLOAD", req.payload_file);
        u.add_file(L"CYI_ENGINE_CLI", req.cli_exe);
        u.add_file(L"CYI_ENGINE_UI", req.ui_exe);
        for (const auto& name : security_engine_files(m.signing)) {
            const auto resource = widen("CYI_SECURITY_" + name);
            u.add_file(resource.c_str(), (req.security_dir.empty() ? req.cli_exe.parent_path() : req.security_dir) / name);
        }
        if (!m.app.license.empty()) {
            const fs::path lic = assets / path_from_utf8(m.app.license);
            if (!fs::is_regular_file(lic, ec)) throw Error(ExitCode::InvalidArgs, "license file not found: " + path_to_utf8(lic));
            u.add_file(L"CYI_LICENSE", lic);
        }
        if (!m.app.icon.empty()) {
            const fs::path ico = assets / path_from_utf8(m.app.icon);
            if (!fs::is_regular_file(ico, ec)) throw Error(ExitCode::InvalidArgs, "icon not found: " + path_to_utf8(ico));
            set_icon(u, ico);
        }
        u.commit();
    }
    return {{"file", path_to_utf8(req.out_file)},
            {"size", fs::file_size(req.out_file)},
            {"sha256", sha256_file(req.out_file)},
            {"online", req.online},
            {"version", v->to_string()}};
}

std::optional<json> embedded_setup_info()
{
    const auto r = find_resource(L"CYI_SETUP");
    if (!r) return std::nullopt;
    try {
        const char* p = static_cast<const char*>(r->first);
        return json::parse(p, p + r->second);
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

EmbeddedSetup extract_embedded_setup(const fs::path& dir)
{
    const auto info = embedded_setup_info();
    if (!info) throw Error(ExitCode::Error, "this program is not a setup");
    EmbeddedSetup s;
    s.info       = *info;
    s.dir        = dir;
    s.engine_dir = dir / L"engine";
    fs::create_directories(s.engine_dir);
    s.manifest = dir / L"cyinstaller.json";
    write_resource(L"CYI_MANIFEST", s.manifest);
    write_resource(L"CYI_ENGINE_CLI", s.engine_dir / L"cyinstall.exe");
    write_resource(L"CYI_ENGINE_UI", s.engine_dir / L"cyinstall-ui.exe");
    const auto manifest = load_manifest_file(s.manifest);
    if (!manifest.ok()) throw Error(ExitCode::InvalidManifest, "invalid embedded signing policy");
    for (const auto& name : security_engine_files(manifest.manifest->signing)) {
        const auto resource = widen("CYI_SECURITY_" + name);
        write_resource(resource.c_str(), s.engine_dir / name);
    }
    if (!info->value("online", false)) {
        s.payload = dir / widen(info->value("payload_file", "payload.zip"));
        write_resource(L"CYI_PAYLOAD", s.payload);
        if (!iequals(sha256_file(s.payload), info->value("payload_sha256", "")))
            throw Error(ExitCode::IntegrityFailed, "the package inside the setup is damaged");
    }
    if (const auto lic = find_resource(L"CYI_LICENSE")) {
        s.license.assign(static_cast<const char*>(lic->first), lic->second);
        if (s.license.rfind("\xEF\xBB\xBF", 0) == 0) s.license.erase(0, 3);   // UTF-8 byte order mark
    }
    return s;
}

EmbeddedSetup open_extracted_setup(const fs::path&)
{
    throw Error(ExitCode::InvalidArgs, "this program is not a setup");   // Windows setups carry resources
}

} // namespace cyi
