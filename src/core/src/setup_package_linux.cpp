#include "cyi/security.hpp"
// Setups for Linux: a copy of cyinstall followed by a zip of the setup files and a 16-byte trailer
// (the size of the zip, then "CYISETUP"). Run without a command, cyinstall sees it is a setup
// (embedded_setup_info) and installs its application (src/cli/main.cpp).
//
//   setup.json         what the setup installs (same fields as the CYI_SETUP resource on Windows)
//   cyinstaller.json   the manifest
//   <package>.zip      the package (offline setups)
//   engine/cyinstall   a clean copy of the engine, copied into _cyinstall (with engine/cyinstall-ui when built)
//   license.txt        the license to accept, if the manifest has one

#include "cyi/setup_package.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/manifest.hpp"
#include "cyi/platform.hpp"
#include "cyi/sha256.hpp"
#include "cyi/text.hpp"
#include "cyi/version.hpp"
#include "sys.hpp"

#include <sys/stat.h>

#include <cstring>
#include <fstream>

namespace cyi {

using json = nlohmann::json;

namespace {

constexpr char     kMagic[8]   = {'C', 'Y', 'I', 'S', 'E', 'T', 'U', 'P'};
constexpr uint64_t kTrailerSize = 16;

// Offset and size of the zip appended to `exe`, if it has one.
std::optional<std::pair<uint64_t, uint64_t>> appended_zip(const fs::path& exe)
{
    std::ifstream in(exe, std::ios::binary);
    if (!in) return std::nullopt;
    in.seekg(0, std::ios::end);
    const uint64_t size = static_cast<uint64_t>(in.tellg());
    if (size < kTrailerSize) return std::nullopt;
    unsigned char trailer[kTrailerSize];
    in.seekg(static_cast<std::streamoff>(size - kTrailerSize));
    in.read(reinterpret_cast<char*>(trailer), kTrailerSize);
    if (!in || std::memcmp(trailer + 8, kMagic, 8) != 0) return std::nullopt;
    uint64_t zip_size = 0;
    for (int i = 7; i >= 0; --i) zip_size = (zip_size << 8) | trailer[i];
    if (zip_size == 0 || zip_size > size - kTrailerSize) return std::nullopt;
    return std::pair{size - kTrailerSize - zip_size, zip_size};
}

// Copies the appended zip of the running program to `file`.
void copy_appended_zip(const fs::path& file)
{
    const fs::path self = current_executable();
    const auto     zip  = appended_zip(self);
    if (!zip) throw Error(ExitCode::InvalidArgs, "this program is not a setup");
    std::ifstream in(self, std::ios::binary);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    in.seekg(static_cast<std::streamoff>(zip->first));
    std::vector<char> buf(1 << 16);
    for (uint64_t left = zip->second; left > 0;) {
        const auto n = static_cast<std::streamsize>(std::min<uint64_t>(left, buf.size()));
        in.read(buf.data(), n);
        out.write(buf.data(), n);
        if (!in || !out) throw Error(ExitCode::IntegrityFailed, "the setup is incomplete (setup files missing)");
        left -= static_cast<uint64_t>(n);
    }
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
    if (!fs::is_regular_file(req.cli_exe, ec)) throw Error(ExitCode::InvalidArgs, "engine not found: " + path_to_utf8(req.cli_exe));
    if (!req.online) {
        if (!fs::is_regular_file(req.payload_file, ec)) throw Error(ExitCode::InvalidArgs, "package not found: " + path_to_utf8(req.payload_file));
        list_archive(req.payload_file);   // validated now rather than on the user's machine
    }

    json info = {{"schema_version", 1},  {"app_id", m.app.id},       {"name", m.app.name},
                 {"version", v->to_string()}, {"online", req.online}, {"repo", m.github},
                 {"channel", req.channel}, {"engine_version", kEngineVersion}};
    if (!req.online) {
        info["payload_file"]   = path_to_utf8(req.payload_file.filename());
        info["payload_sha256"] = sha256_file(req.payload_file);
    }

    const fs::path work = create_unique_directory(fs::temp_directory_path(), L"cyinstall-pack-");
    struct Cleanup {
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> e;
            remove_tree(dir, e);
        }
    } cleanup{work};
    write_json_atomic(work / "setup.json", info);
    std::vector<std::pair<std::string, fs::path>> entries = {
        {"setup.json", work / "setup.json"}, {"cyinstaller.json", req.manifest_file}, {"engine/cyinstall", req.cli_exe}};
    if (!req.ui_exe.empty() && fs::is_regular_file(req.ui_exe, ec)) entries.emplace_back("engine/cyinstall-ui", req.ui_exe);
    for (const auto& name : security_engine_files(m.signing))
        entries.emplace_back("engine/" + name, (req.security_dir.empty() ? req.cli_exe.parent_path() : req.security_dir) / name);
    if (!req.online) entries.emplace_back(path_to_utf8(req.payload_file.filename()), req.payload_file);
    const fs::path assets = req.assets_dir.empty() ? req.manifest_file.parent_path() : req.assets_dir;
    if (!m.app.license.empty()) {
        const fs::path lic = assets / path_from_utf8(m.app.license);
        if (!fs::is_regular_file(lic, ec)) throw Error(ExitCode::InvalidArgs, "license file not found: " + path_to_utf8(lic));
        entries.emplace_back("license.txt", lic);
    }
    const fs::path zip = work / "setup.zip";
    create_archive(zip, entries, {"engine/cyinstall", "engine/cyinstall-ui", "engine/cosign"});

    // The engine, the zip, then the trailer.
    fs::create_directories(fs::absolute(req.out_file).parent_path());
    fs::copy_file(req.cli_exe, req.out_file, fs::copy_options::overwrite_existing);
    const uint64_t zip_size = fs::file_size(zip);
    {
        std::ofstream out(req.out_file, std::ios::binary | std::ios::app);
        std::ifstream in(zip, std::ios::binary);
        out << in.rdbuf();
        unsigned char trailer[kTrailerSize];
        for (int i = 0; i < 8; ++i) trailer[i] = static_cast<unsigned char>(zip_size >> (8 * i));
        std::memcpy(trailer + 8, kMagic, 8);
        out.write(reinterpret_cast<const char*>(trailer), kTrailerSize);
        if (!out) throw Error(ExitCode::Error, "cannot write " + path_to_utf8(req.out_file));
    }
    sys::set_executable(req.out_file, true);
    return {{"file", path_to_utf8(req.out_file)},
            {"size", fs::file_size(req.out_file)},
            {"sha256", sha256_file(req.out_file)},
            {"online", req.online},
            {"version", v->to_string()}};
}

std::optional<json> embedded_setup_info()
{
    if (!appended_zip(current_executable())) return std::nullopt;   // the usual case: one small read
    try {
        const fs::path dir = create_unique_directory(fs::temp_directory_path(), L"cyinstall-setupinfo-");
        struct Cleanup {
            fs::path dir;
            ~Cleanup()
            {
                std::vector<std::string> e;
                remove_tree(dir, e);
            }
        } cleanup{dir};
        copy_appended_zip(dir / "setup.zip");
        extract_archive(dir / "setup.zip", dir / "x", {}, [](const std::string& p) { return p == "setup.json"; });
        return read_json_file(dir / "x" / "setup.json");
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

EmbeddedSetup extract_embedded_setup(const fs::path& dir)
{
    fs::create_directories(dir);
    copy_appended_zip(dir / "setup.zip");
    extract_archive(dir / "setup.zip", dir / "files");
    std::error_code ec;
    fs::remove(dir / "setup.zip", ec);
    return open_extracted_setup(dir / "files");
}

EmbeddedSetup open_extracted_setup(const fs::path& files)
{
    EmbeddedSetup s;
    s.dir = files;
    std::error_code ec;
    s.info       = read_json_file(files / "setup.json");
    s.manifest   = files / "cyinstaller.json";
    s.engine_dir = files / "engine";
    if (!s.info.value("online", false)) {
        s.payload = files / path_from_utf8(s.info.value("payload_file", "payload.zip"));
        if (!iequals(sha256_file(s.payload), s.info.value("payload_sha256", "")))
            throw Error(ExitCode::IntegrityFailed, "the package inside the setup is damaged");
    }
    if (fs::exists(files / "license.txt", ec)) {
        std::ifstream in(files / "license.txt", std::ios::binary);
        s.license.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    return s;
}

} // namespace cyi
