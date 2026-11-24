#include "cyi/update.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/sha256.hpp"
#include "cyi/state.hpp"
#include "cyi/text.hpp"

#include <algorithm>
#include <fstream>
#include <regex>
#include <sstream>

namespace cyi {

using json = nlohmann::json;

int severity_rank(std::string_view s) noexcept
{
    if (s == "optional") return 0;
    if (s == "recommended") return 1;
    if (s == "critical") return 2;
    return -1;
}

bool is_valid_severity(std::string_view s) noexcept { return severity_rank(s) >= 0; }

namespace {

[[noreturn]] void invalid(const std::string& what) { throw Error(ExitCode::InvalidManifest, "update.json: " + what); }

bool is_sha256(const std::string& s)
{
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

AssetRef parse_asset(const json& j, const std::string& where)
{
    if (!j.is_object()) invalid(where + " must be an object");
    AssetRef a;
    a.file           = j.value("file", "");
    a.sha256         = to_lower_ascii(j.value("sha256", ""));
    a.size           = j.value("size", uint64_t{0});
    a.installed_size = j.value("installed_size", uint64_t{0});
    if (a.file.empty() || a.file.find_first_of("/\\") != std::string::npos) invalid(where + ".file is missing or invalid");
    if (!is_sha256(a.sha256)) invalid(where + ".sha256 must be 64 lowercase hexadecimal characters");
    return a;
}

ChangelogEntry parse_entry(const json& j)
{
    ChangelogEntry e;
    e.version         = j.value("version", "");
    e.date            = j.value("date", "");
    e.severity        = j.value("severity", "recommended");
    e.security        = j.value("security", false);
    e.minimum_version = j.value("minimum_version", "");
    e.notes           = j.value("notes", "");
    if (!SemVer::parse(e.version)) invalid("changelog entry with an invalid version \"" + e.version + "\"");
    if (!is_valid_severity(e.severity)) invalid("changelog " + e.version + ": invalid severity \"" + e.severity + "\"");
    return e;
}

json entry_json(const ChangelogEntry& e)
{
    json j = {{"version", e.version}, {"date", e.date}, {"severity", e.severity}, {"security", e.security}, {"notes", e.notes}};
    if (!e.minimum_version.empty()) j["minimum_version"] = e.minimum_version;
    return j;
}

std::string trim_blank_lines(const std::string& s)
{
    size_t b = s.find_first_not_of("\r\n");
    if (b == std::string::npos) return {};
    size_t e = s.find_last_not_of("\r\n \t");
    return s.substr(b, e - b + 1);
}

} // namespace

const AssetRef* UpdateManifest::asset(const std::string& platform, const std::string& kind) const noexcept
{
    auto p = assets.find(platform);
    if (p == assets.end()) return nullptr;
    auto k = p->second.find(kind);
    return k == p->second.end() ? nullptr : &k->second;
}

UpdateManifest UpdateManifest::parse(const json& j)
{
    if (!j.is_object()) invalid("must be a JSON object");
    UpdateManifest u;
    u.schema_version = j.value("schema_version", 0);
    if (u.schema_version < 1) invalid("missing schema_version");
    if (u.schema_version > kUpdateSchemaVersion)
        throw Error(ExitCode::ProtocolTooOld, "update.json uses schema " + std::to_string(u.schema_version) +
                                                  ", newer than this engine supports");
    u.app_id = j.value("app_id", "");
    if (!is_valid_app_id(u.app_id)) invalid("invalid app_id");
    const auto v = SemVer::parse(j.value("version", ""));
    if (!v) invalid("invalid version");
    u.version     = *v;
    u.channel     = j.value("channel", v->is_prerelease() ? "beta" : "stable");
    u.released_at = j.value("released_at", "");
    u.release_url = j.value("release_url", "");
    u.severity    = j.value("severity", "recommended");
    u.security    = j.value("security", false);
    if (!is_valid_severity(u.severity)) invalid("invalid severity \"" + u.severity + "\"");
    if (j.contains("minimum_version") && j["minimum_version"].is_string()) {
        const auto mv = SemVer::parse(j["minimum_version"].get<std::string>());
        if (!mv) invalid("invalid minimum_version");
        u.minimum_version = *mv;
    }
    if (j.contains("engine") && j["engine"].is_object()) {
        u.engine_min_protocol = j["engine"].value("min_protocol", 1);
        u.engine_version      = j["engine"].value("version", "");
    }
    if (!j.contains("manifest")) invalid("missing manifest");
    u.manifest = parse_asset(j["manifest"], "manifest");
    if (!j.contains("assets") || !j["assets"].is_object() || j["assets"].empty()) invalid("missing assets");
    for (const auto& [platform, kinds] : j["assets"].items()) {
        if (!kinds.is_object()) invalid("assets." + platform + " must be an object");
        for (const auto& [kind, a] : kinds.items()) u.assets[platform][kind] = parse_asset(a, "assets." + platform + "." + kind);
    }
    for (const auto& e : j.value("changelog", json::array())) u.changelog.push_back(parse_entry(e));
    std::sort(u.changelog.begin(), u.changelog.end(), [](const ChangelogEntry& a, const ChangelogEntry& b) {
        return *SemVer::parse(a.version) > *SemVer::parse(b.version);
    });
    return u;
}

UpdateEvaluation evaluate_update(const UpdateManifest& u, const SemVer& installed)
{
    UpdateEvaluation ev;
    int              rank = -1;
    for (const auto& e : u.changelog) {
        const SemVer v = *SemVer::parse(e.version);
        if (v <= installed || v > u.version) continue;
        ev.missed.push_back(e);
        rank        = std::max(rank, severity_rank(e.severity));
        ev.security = ev.security || e.security;
    }
    if (ev.missed.empty()) {   // changelog without this version: use the top-level values
        rank        = severity_rank(u.severity);
        ev.security = u.security;
    }
    static const char* names[] = {"optional", "recommended", "critical"};
    ev.severity  = names[std::clamp(rank, 0, 2)];
    ev.mandatory = (u.minimum_version && installed < *u.minimum_version) || ev.severity == "critical";
    // The history may not reach the installed version: some notes may be missing.
    if (!u.changelog.empty()) ev.truncated = *SemVer::parse(u.changelog.back().version) > installed;
    return ev;
}

namespace {

// "## [1.4.0] - 2026-11-24" -> version "1.4.0", date "2026-11-24" (brackets and date are optional).
bool parse_heading(const std::string& line, std::string& version, std::string& date)
{
    if (line.rfind("## ", 0) != 0) return false;
    std::string rest = line.substr(3);
    const auto  skip = [&] {
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.erase(rest.begin());
    };
    skip();
    if (!rest.empty() && rest.front() == '[') {
        const size_t close = rest.find(']');
        if (close == std::string::npos) return false;
        version = rest.substr(1, close - 1);
        rest    = rest.substr(close + 1);
    } else {
        const size_t end = rest.find_first_of(" \t");
        version          = rest.substr(0, end);
        rest             = end == std::string::npos ? "" : rest.substr(end);
    }
    skip();
    date.clear();
    if (!rest.empty() && rest.front() == '-') {
        rest.erase(rest.begin());
        skip();
        date = rest.substr(0, rest.find_first_of(" \t"));
    }
    return true;
}

} // namespace

std::vector<ChangelogEntry> parse_changelog(const std::string& markdown)
{
    static const std::regex meta(R"(<!--\s*cyinstaller:(.*?)-->)");
    static const std::regex pair(R"(([a-z_]+)=("[^"]*"|\S+))");

    std::vector<ChangelogEntry> out;
    ChangelogEntry*             current = nullptr;
    std::istringstream          in(markdown);
    std::string                 line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::smatch m;
        std::string version, date;
        if (parse_heading(line, version, date)) {
            if (!SemVer::parse(version)) {   // "Unreleased" and friends
                current = nullptr;
                continue;
            }
            out.push_back({});
            current          = &out.back();
            current->version = SemVer::parse(version)->to_string();
            current->date    = date;
            continue;
        }
        if (!current) continue;
        if (std::regex_search(line, m, meta)) {
            const std::string body = m[1].str();
            for (auto it = std::sregex_iterator(body.begin(), body.end(), pair); it != std::sregex_iterator(); ++it) {
                const std::string key = (*it)[1].str();
                std::string       val = (*it)[2].str();
                if (val.size() >= 2 && val.front() == '"') val = val.substr(1, val.size() - 2);
                if (key == "severity") current->severity = val;
                else if (key == "security") current->security = (val == "true");
                else if (key == "minimum_version") current->minimum_version = val;
            }
            continue;
        }
        current->notes += line + "\n";
    }
    for (auto& e : out) {
        e.notes = trim_blank_lines(e.notes);
        if (!is_valid_severity(e.severity))
            throw Error(ExitCode::InvalidManifest, "CHANGELOG " + e.version + ": invalid severity \"" + e.severity + "\"");
        if (!e.minimum_version.empty() && !SemVer::parse(e.minimum_version))
            throw Error(ExitCode::InvalidManifest, "CHANGELOG " + e.version + ": invalid minimum_version");
    }
    std::sort(out.begin(), out.end(), [](const ChangelogEntry& a, const ChangelogEntry& b) {
        return *SemVer::parse(a.version) > *SemVer::parse(b.version);
    });
    return out;
}

json build_update_json(const ReleaseManifestInput& in)
{
    const auto loaded = load_manifest_file(in.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
    const Manifest& m = *loaded.manifest;

    const auto version = SemVer::parse(in.version);
    if (!version) throw Error(ExitCode::InvalidArgs, "invalid version \"" + in.version + "\"");
    const std::string v = version->to_string();

    std::ifstream cl(in.changelog_file, std::ios::binary);
    if (!cl) throw Error(ExitCode::InvalidArgs, "cannot read " + path_to_utf8(in.changelog_file));
    const auto entries = parse_changelog({std::istreambuf_iterator<char>(cl), std::istreambuf_iterator<char>()});
    const auto self    = std::find_if(entries.begin(), entries.end(), [&](const ChangelogEntry& e) { return e.version == v; });
    if (self == entries.end()) throw Error(ExitCode::InvalidManifest, "CHANGELOG has no section for version " + v);

    json changelog = json::array();
    for (const auto& e : entries) {
        if (*SemVer::parse(e.version) > *version) continue;
        if (static_cast<int>(changelog.size()) >= in.history) break;
        changelog.push_back(entry_json(e));
    }

    // Release files, by naming convention (docs/02-repository-convention.md §6).
    json assets = json::object();
    const auto ref = [](const fs::path& file) {
        return json{{"file", narrow(file.filename().wstring())}, {"sha256", sha256_file(file)}, {"size", fs::file_size(file)}};
    };
    for (const auto& arch : m.windows.archs) {
        const std::string platform = "win-" + arch;
        const fs::path    payload  = in.assets_dir / widen(m.app.file_name + "-" + v + "-" + platform + ".zip");
        const fs::path    setup    = in.assets_dir / widen(m.app.file_name + "-" + v + "-" + platform + "-setup.exe");
        const fs::path    engine   = in.assets_dir / widen("cyinstall-" + platform + ".zip");
        std::error_code   ec;
        if (!fs::exists(payload, ec)) continue;
        json p = ref(payload);
        uint64_t installed = 0;
        for (const auto& e : list_archive(payload)) installed += e.size;
        p["installed_size"]          = installed;
        assets[platform]["payload"]  = p;
        if (fs::exists(setup, ec)) assets[platform]["setup"] = ref(setup);
        if (fs::exists(engine, ec)) assets[platform]["engine"] = ref(engine);
    }
    if (assets.empty())
        throw Error(ExitCode::InvalidManifest, "no package found in " + path_to_utf8(in.assets_dir) + " (expected " +
                                                   m.app.file_name + "-" + v + "-win-<arch>.zip)");

    const std::string manifest_sha = sha256_file(in.manifest_file);
    const fs::path    published    = in.assets_dir / L"cyinstaller.json";
    std::error_code   ec;
    if (fs::exists(published, ec) && !iequals(sha256_file(published), manifest_sha))
        throw Error(ExitCode::InvalidManifest, "cyinstaller.json in the release folder differs from " + path_to_utf8(in.manifest_file));

    json doc = {
        {"schema_version", kUpdateSchemaVersion},
        {"app_id", m.app.id},
        {"version", v},
        {"channel", version->is_prerelease() ? "beta" : "stable"},
        {"released_at", utc_now_iso8601()},
        {"release_url", "https://github.com/" + m.github + "/releases/tag/v" + v},
        {"severity", self->severity},
        {"security", self->security},
        {"engine", {{"min_protocol", kProtocol}, {"version", kEngineVersion}}},
        {"manifest", {{"file", "cyinstaller.json"}, {"sha256", manifest_sha}, {"size", fs::file_size(in.manifest_file)}}},
        {"assets", assets},
        {"changelog", changelog},
    };
    if (!self->minimum_version.empty()) doc["minimum_version"] = self->minimum_version;
    return doc;
}

json UpdateSettings::to_json() const
{
    json j = {{"schema_version", 1}, {"channel", channel}, {"auto_check", auto_check},
              {"skipped_versions", skipped_versions}, {"last_check", last_check}};
    if (auto_download) j["auto_download"] = *auto_download;
    return j;
}

UpdateSettings UpdateSettings::from_json(const json& j)
{
    UpdateSettings s;
    if (!j.is_object()) return s;
    s.channel          = j.value("channel", "");
    s.auto_check       = j.value("auto_check", true);
    if (j.contains("auto_download") && j["auto_download"].is_boolean()) s.auto_download = j["auto_download"].get<bool>();
    s.skipped_versions = j.value("skipped_versions", std::vector<std::string>{});
    s.last_check       = j.value("last_check", int64_t{0});
    return s;
}

UpdateSettings load_update_settings(Scope scope, std::string_view app_id)
{
    const fs::path file = app_state_dir(scope, app_id) / L"settings.json";
    std::error_code ec;
    if (!fs::exists(file, ec)) return {};
    try {
        return UpdateSettings::from_json(read_json_file(file));
    } catch (const std::exception&) {
        return {};
    }
}

void save_update_settings(Scope scope, std::string_view app_id, const UpdateSettings& s)
{
    write_json_atomic(app_state_dir(scope, app_id) / L"settings.json", s.to_json());
}

} // namespace cyi
