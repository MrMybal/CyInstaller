#include "cyi/prereq.hpp"

#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/http.hpp"
#include "cyi/options.hpp"
#include "cyi/platform.hpp"
#include "cyi/sha256.hpp"
#include "cyi/text.hpp"
#include "win_util.hpp"

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <regex>
#include <set>

extern const unsigned char      cyi_catalog_prerequisites[];
extern const unsigned long long cyi_catalog_prerequisites_size;

namespace cyi {

using json = nlohmann::json;

// --- Versions -------------------------------------------------------------------------------------

namespace {

std::vector<unsigned long> version_parts(std::string_view v, bool& ok)
{
    ok = false;
    if (!v.empty() && (v.front() == 'v' || v.front() == 'V')) v.remove_prefix(1);
    std::vector<unsigned long> parts;
    if (v.empty()) return parts;
    size_t start = 0;
    while (start <= v.size()) {
        size_t end = v.find('.', start);
        if (end == std::string_view::npos) end = v.size();
        const std::string_view p = v.substr(start, end - start);
        if (p.empty() || p.size() > 9 || !std::all_of(p.begin(), p.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return {};
        parts.push_back(std::stoul(std::string(p)));
        start = end + 1;
    }
    ok = true;
    return parts;
}

std::string clean_version(std::string v)
{
    while (!v.empty() && (v.back() == ' ' || v.back() == '\0')) v.pop_back();
    if (!v.empty() && (v.front() == 'v' || v.front() == 'V')) v.erase(v.begin());
    return v;
}

} // namespace

bool is_loose_version(std::string_view v) noexcept
{
    bool ok = false;
    try {
        version_parts(v, ok);
    } catch (...) {
        return false;
    }
    return ok;
}

int compare_loose_versions(std::string_view a, std::string_view b) noexcept
{
    bool       oka = false, okb = false;
    const auto pa  = version_parts(a, oka);
    const auto pb  = version_parts(b, okb);
    const size_t n = std::max(pa.size(), pb.size());
    for (size_t i = 0; i < n; ++i) {
        const unsigned long x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

// --- Definitions ----------------------------------------------------------------------------------

namespace {

std::vector<std::string> strings_of(const json& j, const char* key)
{
    std::vector<std::string> out;
    if (j.contains(key) && j[key].is_array())
        for (const auto& v : j[key])
            if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

std::vector<int> ints_of(const json& j, const char* key, std::vector<int> fallback)
{
    if (!j.contains(key)) return fallback;
    std::vector<int> out;
    for (const auto& v : j[key])
        if (v.is_number_integer()) out.push_back(v.get<int>());
    return out;
}

} // namespace

PrereqDefinition parse_prereq_definition(const json& j, std::vector<std::string>& errors)
{
    PrereqDefinition d;
    if (!j.is_object()) {
        errors.push_back("definition must be an object");
        return d;
    }
    const auto err = [&](const std::string& e) { errors.push_back((d.id.empty() ? "" : d.id + ": ") + e); };
    d.id         = j.value("id", "");
    d.name       = j.value("name", d.id);
    d.homepage   = j.value("homepage", "");
    d.platforms  = strings_of(j, "platforms");
    if (d.id.empty()) err("missing id");

    for (const auto& r : j.value("detect", json::array())) {
        PrereqDetectRule rule;
        rule.type               = r.value("type", "");
        rule.key                = r.value("key", "");
        rule.value              = r.value("value", "");
        rule.view               = r.value("view", "64");
        rule.path               = r.value("path", "");
        rule.command            = r.value("command", "");
        rule.args               = strings_of(r, "args");
        rule.version_regex      = r.value("version_regex", "");
        rule.display_name_regex = r.value("display_name_regex", "");
        rule.ignore_versions    = strings_of(r, "ignore_versions");
        rule.same_major         = r.value("same_major", false);
        if (rule.type == "registry" || rule.type == "registry_names") {
            if (rule.key.empty()) err("detect " + rule.type + " needs \"key\"");
        } else if (rule.type == "file") {
            if (rule.path.empty()) err("detect file needs \"path\"");
        } else if (rule.type == "command") {
            if (rule.command.empty() || rule.version_regex.empty()) err("detect command needs \"command\" and \"version_regex\"");
        } else if (rule.type == "uninstall_entry") {
            if (rule.display_name_regex.empty()) err("detect uninstall_entry needs \"display_name_regex\"");
        } else {
            err("unknown detection type \"" + rule.type + "\"");
        }
        if (rule.view != "64" && rule.view != "32" && rule.view != "both") err("detect view must be 64, 32 or both");
        for (const auto* re : {&rule.version_regex, &rule.display_name_regex}) {
            if (re->empty()) continue;
            try {
                std::regex test(*re);
            } catch (const std::regex_error&) {
                err("invalid regular expression \"" + *re + "\"");
            }
        }
        d.detect.push_back(std::move(rule));
    }
    if (d.detect.empty()) err("at least one detection rule is required");

    const json src     = j.value("source", json::object());
    d.source.type      = src.value("type", "");
    d.source.url       = src.value("url", "");
    d.source.file_name = src.value("file_name", "");
    d.source.repo      = src.value("repo", "");
    d.source.asset_regex = src.value("asset_regex", "");
    d.source.tag       = src.value("tag", "");
    d.source.product   = src.value("product", "");
    d.source.channel   = src.value("channel", "");
    if (src.contains("urls") && src["urls"].is_object())
        for (const auto& [k, v] : src["urls"].items())
            if (v.is_string()) d.source.urls[k] = v.get<std::string>();
    if (d.source.type == "url") {
        if (d.source.url.empty()) err("source url needs \"url\"");
    } else if (d.source.type == "url_by_arch") {
        if (d.source.urls.empty()) err("source url_by_arch needs \"urls\"");
    } else if (d.source.type == "github_release") {
        if (d.source.repo.empty() || d.source.asset_regex.empty()) err("source github_release needs \"repo\" and \"asset_regex\"");
    } else if (d.source.type == "dotnet_release_metadata") {
        if (d.source.product.empty() || d.source.channel.empty()) err("source dotnet_release_metadata needs \"product\" and \"channel\"");
    } else {
        err("unknown or missing source type \"" + d.source.type + "\"");
    }

    const json ver                 = j.value("verify", json::object());
    d.verify.sha256                = to_lower_ascii(ver.value("sha256", ""));
    d.verify.sha256_from_source    = ver.value("sha256_from_source", false);
    d.verify.sha512_from_source    = ver.value("sha512_from_source", false);
    if (ver.contains("authenticode_publisher")) {
        const json& p = ver["authenticode_publisher"];
        if (p.is_string()) d.verify.authenticode_publishers.push_back(p.get<std::string>());
        else if (p.is_array())
            for (const auto& n : p)
                if (n.is_string()) d.verify.authenticode_publishers.push_back(n.get<std::string>());
        if (d.verify.authenticode_publishers.empty()) err("verify.authenticode_publisher must be a name or a list of names");
    }
    if (d.verify.sha256.empty() && !d.verify.sha256_from_source && !d.verify.sha512_from_source &&
        d.verify.authenticode_publishers.empty())
        err("\"verify\" needs sha256, sha256_from_source, sha512_from_source or authenticode_publisher: an installer is never run unverified");
    if (!d.verify.sha256.empty() && d.verify.sha256.size() != 64) err("verify.sha256 must be 64 hexadecimal characters");

    const json ins                    = j.value("install", json::object());
    d.install.args_silent             = strings_of(ins, "args_silent");
    d.install.args_interactive        = strings_of(ins, "args_interactive");
    d.install.requires_admin          = ins.value("requires_admin", true);
    d.install.success_codes           = ints_of(ins, "success_codes", {0});
    d.install.already_installed_codes = ints_of(ins, "already_installed_codes", {});
    d.install.reboot_codes            = ints_of(ins, "reboot_codes", {3010, 1641});
    d.install.timeout_s               = ins.value("timeout_s", 600);
    d.install.msi                     = ins.value("msi", false);
    d.install.reboot_before_continue  = ins.value("reboot_before_continue", false);
    if (d.install.timeout_s <= 0) err("install.timeout_s must be > 0");

    const json fb = j.value("fallback", json::object());
    d.winget_id   = fb.value("winget_id", "");
    d.manual_url  = fb.value("manual_url", "");
    return d;
}

const std::vector<PrereqDefinition>& prereq_catalog()
{
    static std::vector<PrereqDefinition> catalog;
    static std::once_flag                once;
    std::call_once(once, [] {
        const char* text = reinterpret_cast<const char*>(cyi_catalog_prerequisites);
        const json  doc  = json::parse(text, text + cyi_catalog_prerequisites_size);
        for (const auto& entry : doc.at("prerequisites")) {
            std::vector<std::string> errors;
            PrereqDefinition         d = parse_prereq_definition(entry, errors);
            if (errors.empty()) catalog.push_back(std::move(d));   // the unit tests check that there are none
        }
    });
    return catalog;
}

const PrereqDefinition* find_catalog_prereq(std::string_view id)
{
    for (const auto& d : prereq_catalog())
        if (d.id == id) return &d;
    return nullptr;
}

// --- Detection ------------------------------------------------------------------------------------

namespace {

fs::path system_dir()
{
    wchar_t buf[MAX_PATH];
    GetSystemDirectoryW(buf, MAX_PATH);
    return fs::path(buf);
}

std::vector<RegistryView> views_of(const std::string& v)
{
    if (v == "32") return {RegistryView::Wow32};
    if (v == "both") return {RegistryView::Native64, RegistryView::Wow32};
    return {RegistryView::Native64};
}

bool ignored(const PrereqDetectRule& rule, const std::string& version)
{
    return std::find(rule.ignore_versions.begin(), rule.ignore_versions.end(), version) != rule.ignore_versions.end();
}

std::string major_of(const std::string& v) { return v.substr(0, v.find('.')); }

// Returns the version found ("" = present, version unknown), or nothing.
std::optional<std::string> run_rule(const PrereqDetectRule& rule, const Variables& vars, const std::string& min_version)
{
    if (rule.type == "registry") {
        const RegistryLocation loc = registry_location_absolute(vars.resolve(rule.key));
        for (auto view : views_of(rule.view)) {
            if (rule.value.empty()) {
                if (!registry_value_names(loc, view).empty() || !registry_subkey_names(loc, view).empty()) return std::string();
                continue;
            }
            if (auto v = registry_read_value(loc, rule.value, view)) {
                const std::string version = clean_version(*v);
                if (!ignored(rule, version)) return version;
            }
        }
        return std::nullopt;
    }
    if (rule.type == "registry_names") {
        const RegistryLocation loc = registry_location_absolute(vars.resolve(rule.key));
        std::optional<std::string> best;
        for (auto view : views_of(rule.view)) {
            auto names = registry_value_names(loc, view);
            auto keys  = registry_subkey_names(loc, view);
            names.insert(names.end(), keys.begin(), keys.end());
            for (const auto& n : names) {
                const std::string v = clean_version(n);
                if (!is_loose_version(v) || ignored(rule, v)) continue;
                if (rule.same_major && !min_version.empty() && major_of(v) != major_of(min_version)) continue;
                if (!best || compare_loose_versions(v, *best) > 0) best = v;
            }
        }
        return best;
    }
    if (rule.type == "file") {
        const fs::path p = vars.resolve_path(rule.path);
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) return std::nullopt;
        return file_version(p);
    }
    if (rule.type == "command") {
        const fs::path exe = find_in_path(vars.resolve(rule.command));
        if (exe.empty()) return std::nullopt;
        std::wstring args;
        for (const auto& a : rule.args) args += (args.empty() ? L"" : L" ") + quote_argument(widen(vars.resolve(a)));
        std::string output;
        RunOptions  opts;
        opts.timeout   = std::chrono::seconds(10);
        opts.on_output = [&](const std::string& line) { output += line + "\n"; };
        const RunResult res = run_captured(exe, args, opts);
        if (res.timed_out) return std::nullopt;
        std::smatch m;
        if (std::regex_search(output, m, std::regex(rule.version_regex)) && m.size() > 1) {
            const std::string version = clean_version(m[1].str());
            if (!ignored(rule, version)) return version;
        }
        return std::nullopt;
    }
    if (rule.type == "uninstall_entry") {
        const std::regex re(rule.display_name_regex, std::regex::icase);
        for (Scope scope : {Scope::Machine, Scope::User}) {
            const RegistryLocation root = registry_location(scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall");
            for (auto view : {RegistryView::Native64, RegistryView::Wow32}) {
                for (const auto& sub : registry_subkey_names(root, view)) {
                    const RegistryLocation key{root.hive, root.key + "/" + sub};
                    const auto             name = registry_read_value(key, "DisplayName", view);
                    if (name && std::regex_search(*name, re)) {
                        const std::string version = clean_version(registry_read_value(key, "DisplayVersion", view).value_or(""));
                        if (!ignored(rule, version)) return version;
                    }
                }
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

Variables prereq_variables(const PrereqRequirement& req, const std::string& arch)
{
    Variables v;
    v.set("arch", arch);
    v.set("version", req.min_version);
    if (!req.min_version.empty()) {
        // "8.0.11" -> channel "8.0"; "8" -> "8.0"
        bool       ok    = false;
        const auto parts = version_parts(req.min_version, ok);
        if (ok && !parts.empty())
            v.set("channel", std::to_string(parts[0]) + "." + std::to_string(parts.size() > 1 ? parts[1] : 0));
    }
    const KnownFolders k = known_folders(Scope::User);
    v.set_path("system", system_dir());
    v.set_path("windows", k.windows);
    v.set_path("programfiles", known_folders(Scope::Machine).programfiles);
    v.set_path("localappdata", k.localappdata);
    v.set_path("temp", k.temp);
    return v;
}

} // namespace

void detect_prerequisite(PrereqItem& item)
{
    std::optional<std::string> found;
    for (const auto& rule : item.definition.detect) {
        try {
            found = run_rule(rule, item.vars, item.requirement.min_version);
        } catch (const std::exception&) {
            found.reset();   // an unusable rule simply does not match
        }
        if (found) break;
    }
    item.found_version = found.value_or("");
    if (!found) item.state = "missing";
    else if (!item.requirement.min_version.empty() && !found->empty() &&
             compare_loose_versions(*found, item.requirement.min_version) < 0)
        item.state = "too_old";
    else item.state = "present";
}

json PrereqItem::to_json(const std::string& lang) const
{
    json j = {{"id", requirement.id},
              {"name", name},
              {"required", requirement.required},
              {"state", state},
              {"found_version", found_version},
              {"min_version", requirement.min_version},
              {"requires_admin", definition.install.requires_admin}};
    if (!requirement.reason.empty()) j["reason"] = requirement.reason.get(lang);
    return j;
}

std::vector<PrereqItem> evaluate_prerequisites(const Manifest& m, const json& options, const std::string& arch)
{
    std::vector<PrereqItem> items;
    for (const auto& req : m.prerequisites) {
        if (!evaluate_condition(req.when, options)) continue;
        PrereqDefinition def;
        if (!req.definition.is_null()) {
            std::vector<std::string> errors;
            json                     d = req.definition;
            if (!d.contains("id")) d["id"] = req.id;
            def = parse_prereq_definition(d, errors);
            if (!errors.empty()) throw Error(ExitCode::InvalidManifest, "prerequisite " + req.id + ": " + errors.front());
        } else if (const auto* c = find_catalog_prereq(req.id)) {
            def = *c;
        } else {
            throw Error(ExitCode::InvalidManifest, "unknown prerequisite \"" + req.id + "\"");
        }
        const std::string a = req.arch.empty() ? arch : req.arch;
        if (!def.platforms.empty() &&
            std::find(def.platforms.begin(), def.platforms.end(), "win-" + a) == def.platforms.end())
            continue;   // not applicable to this platform

        PrereqItem item{req, std::move(def), prereq_variables(req, a), "", "", ""};
        try {
            item.name = item.vars.resolve(item.definition.name);
        } catch (const Error&) {
            item.name = item.definition.name;
        }
        if (!req.min_version.empty()) item.name += " >= " + req.min_version;
        detect_prerequisite(item);
        items.push_back(std::move(item));
    }
    return items;
}

// --- Download and verification -----------------------------------------------------------------

namespace {

struct Downloaded {
    fs::path    file;
    std::string source_sha256;
    std::string source_sha512;
};

std::string file_name_of(const std::string& url)
{
    std::string path = url.substr(0, url.find('?'));
    path             = path.substr(path.find_last_of('/') + 1);
    return path.empty() ? "installer.exe" : path;
}

void fetch_url(const std::string& url, const fs::path& dest, const DownloadOptions& opts)
{
    if (url.rfind("file:///", 0) == 0) {   // tests only
        if (!sandbox_root()) throw Error(ExitCode::NetworkError, "file:// sources are only allowed in the sandbox");
        const fs::path src = path_from_utf8(url.substr(8));
        fs::create_directories(dest.parent_path());
        fs::copy_file(src, dest, fs::copy_options::overwrite_existing);
        return;
    }
    make_http_client()->download(url, dest, opts);   // any HTTPS host: the file is verified afterwards
}

json get_json(const std::string& url, const std::vector<std::string>& hosts)
{
    DownloadOptions opts;
    opts.allowed_hosts = hosts;
    const auto resp    = make_http_client()->get_text(url, {{"Accept", "application/json"}}, opts);
    if (resp.status != 200) throw Error(ExitCode::NetworkError, "HTTP " + std::to_string(resp.status) + " for " + url);
    try {
        return json::parse(resp.body);
    } catch (const json::exception&) {
        throw Error(ExitCode::NetworkError, "invalid JSON from " + url);
    }
}

Downloaded download_installer(const PrereqItem& item, OperationContext& ctx, EventSink& ev)
{
    const auto&    s   = item.definition.source;
    const auto&    v   = item.vars;
    const fs::path dir = known_folders(Scope::User).cyi_state / L"cache" / L"prereqs" / widen(item.requirement.id);
    Downloaded     d;
    std::string    url;

    if (s.type == "url") {
        url = v.resolve(s.url);
    } else if (s.type == "url_by_arch") {
        const auto it = s.urls.find(*v.find("arch"));
        if (it == s.urls.end()) throw Error(ExitCode::PrereqMissing, "no download for this architecture");
        url = v.resolve(it->second);
    } else if (s.type == "github_release") {
        const std::string api = "https://api.github.com/repos/" + s.repo + "/releases/" +
                                (s.tag.empty() ? std::string("latest") : "tags/" + v.resolve(s.tag));
        const json       rel = get_json(api, github_hosts());
        const std::regex re(s.asset_regex);
        for (const auto& a : rel.value("assets", json::array())) {
            if (!std::regex_match(a.value("name", ""), re)) continue;
            url                      = a.value("browser_download_url", "");
            const std::string digest = a.value("digest", "");
            if (digest.rfind("sha256:", 0) == 0) d.source_sha256 = to_lower_ascii(digest.substr(7));
            break;
        }
        if (url.empty()) throw Error(ExitCode::PrereqMissing, "no matching file in the latest release of " + s.repo);
    } else if (s.type == "dotnet_release_metadata") {
        const std::string channel = v.resolve(s.channel);
        const json        meta    = get_json("https://builds.dotnet.microsoft.com/dotnet/release-metadata/" + channel +
                                                 "/releases.json", {});
        const auto& releases = meta.at("releases");
        if (releases.empty()) throw Error(ExitCode::PrereqMissing, "no .NET release in channel " + channel);
        const std::string rid = "win-" + *v.find("arch");
        for (const auto& f : releases[0].at(s.product).value("files", json::array())) {
            const std::string name = f.value("name", "");
            if (f.value("rid", "") != rid || name.size() < 4 || name.substr(name.size() - 4) != ".exe") continue;
            url             = f.value("url", "");
            d.source_sha512 = to_lower_ascii(f.value("hash", ""));
            break;
        }
        if (url.empty()) throw Error(ExitCode::PrereqMissing, "no .NET installer for " + rid + " in channel " + channel);
    }

    const std::string name = s.file_name.empty() ? file_name_of(url) : v.resolve(s.file_name);
    d.file                 = dir / widen(name);
    ev.log(LogLevel::Info, "downloading " + item.name + " from " + url);
    DownloadOptions opts;
    opts.progress = [&](uint64_t cur, uint64_t total) {
        ev.progress("prereq_download", cur, total);
        return !ctx.cancel.cancelled();
    };
    fetch_url(url, d.file, opts);
    return d;
}

void verify_installer(const PrereqItem& item, const Downloaded& d, EventSink& ev)
{
    const auto& vf      = item.definition.verify;
    int         checked = 0;
    std::string unavailable;
    if (!vf.sha256.empty()) {
        if (!iequals(sha256_file(d.file), vf.sha256)) throw Error(ExitCode::IntegrityFailed, item.name + ": SHA-256 mismatch");
        ++checked;
    }
    if (vf.sha256_from_source) {
        if (d.source_sha256.empty()) unavailable = "SHA-256 from the source";
        else if (!iequals(sha256_file(d.file), d.source_sha256))
            throw Error(ExitCode::IntegrityFailed, item.name + ": SHA-256 does not match the source");
        else ++checked;
    }
    if (vf.sha512_from_source) {
        if (d.source_sha512.empty()) unavailable = "SHA-512 from the source";
        else if (!iequals(sha512_file(d.file), d.source_sha512))
            throw Error(ExitCode::IntegrityFailed, item.name + ": SHA-512 does not match the source");
        else ++checked;
    }
    if (!vf.authenticode_publishers.empty()) {
        const auto signer = authenticode_signer(d.file);
        if (!signer) throw Error(ExitCode::IntegrityFailed, item.name + ": the installer has no valid digital signature");
        const bool accepted = std::any_of(vf.authenticode_publishers.begin(), vf.authenticode_publishers.end(),
                                          [&](const std::string& p) { return iequals(*signer, p); });
        if (!accepted) {
            std::string expected;
            for (const auto& p : vf.authenticode_publishers) expected += (expected.empty() ? "\"" : ", \"") + p + "\"";
            throw Error(ExitCode::IntegrityFailed, item.name + ": signed by \"" + *signer + "\", expected " + expected);
        }
        ++checked;
    }
    if (checked == 0) throw Error(ExitCode::IntegrityFailed, item.name + ": the installer could not be verified");
    if (!unavailable.empty()) ev.log(LogLevel::Warn, item.name + ": " + unavailable + " not available, other checks passed");
}

// --- Execution ----------------------------------------------------------------------------------

struct Execution {
    int  exit_code = -1;
    bool timed_out = false;
};

Execution execute_installer(const fs::path& file, const std::vector<std::string>& args, bool msi, int timeout_s,
                            EventSink& ev)
{
    std::wstring extra;
    for (const auto& a : args) extra += L" " + quote_argument(widen(a));
    fs::path     exe  = file;
    std::wstring line = extra.empty() ? L"" : extra.substr(1);
    const std::string ext = to_lower_ascii(narrow(file.extension().wstring()));
    if (msi || ext == ".msi") {
        exe  = system_dir() / L"msiexec.exe";
        line = L"/i " + quote_argument(file.wstring()) + extra;
    } else if (ext == ".cmd" || ext == ".bat") {
        exe  = system_dir() / L"cmd.exe";
        line = L"/d /s /c \"" + quote_argument(file.wstring()) + extra + L"\"";
    }
    RunOptions opts;
    opts.working_dir = file.parent_path();
    opts.timeout     = std::chrono::seconds(timeout_s);
    opts.on_output   = [&](const std::string& l) { ev.log(LogLevel::Debug, "  " + l); };
    const RunResult r = run_captured(exe, line, opts);
    return {r.exit_code, r.timed_out};
}

std::string classify(const Execution& e, const json& codes)
{
    if (e.timed_out) return "timeout";
    const auto in = [&](const char* key) {
        for (const auto& c : codes.value(key, json::array()))
            if (c.get<int>() == e.exit_code) return true;
        return false;
    };
    if (in("success_codes")) return "ok";
    if (in("already_installed_codes")) return "already";
    if (in("reboot_codes")) return "reboot";
    return "failed";
}

json plan_item(const PrereqItem& item, const fs::path& file, bool interactive)
{
    const auto& in = item.definition.install;
    return {{"id", item.requirement.id},
            {"name", item.name},
            {"file", path_to_utf8(file)},
            {"sha256", sha256_file(file)},
            {"args", interactive && !in.args_interactive.empty() ? in.args_interactive : in.args_silent},
            {"msi", in.msi},
            {"timeout_s", in.timeout_s},
            {"success_codes", in.success_codes},
            {"already_installed_codes", in.already_installed_codes},
            {"reboot_codes", in.reboot_codes}};
}

bool test_mode_without_elevation()
{
    if (!sandbox_root()) return false;
    wchar_t* value = nullptr;
    size_t   len   = 0;
    if (_wdupenv_s(&value, &len, L"CYI_TEST_NO_ELEVATION") != 0 || !value) return false;
    const bool on = std::wstring(value) == L"1";
    std::free(value);
    return on;
}

// Runs the plan elevated (one UAC prompt for all the installers that need it).
json run_plan_elevated(const json& plan, EventSink& ev)
{
    const fs::path dir = create_unique_directory(known_folders(Scope::User).cyi_state / L"cache" / L"prereqs", L"plan-");
    const fs::path plan_file = dir / L"plan.json", result_file = dir / L"result.json";
    write_json_atomic(plan_file, plan);
    const std::wstring args = L"prereq-elevated --plan " + quote_argument(plan_file.wstring()) + L" --result " +
                              quote_argument(result_file.wstring());

    int longest = 60;
    for (const auto& i : plan.at("items")) longest += i.value("timeout_s", 600);
    if (test_mode_without_elevation()) {
        RunOptions opts;
        opts.timeout   = std::chrono::seconds(longest);
        opts.on_output = [&](const std::string& l) { ev.log(LogLevel::Debug, "  [elevated] " + l); };
        run_captured(current_executable(), args, opts);
    } else {
        ev.log(LogLevel::Info, "administrator rights are needed to install the prerequisites");
        run_elevated(current_executable(), args, dir, std::chrono::seconds(longest), true);
    }
    json result = json::object();
    std::error_code ec;
    if (fs::exists(result_file, ec)) result = read_json_file(result_file);
    std::vector<std::string> errors;
    remove_tree(dir, errors);
    return result;
}

fs::path winget_path()
{
    const fs::path p = known_folders(Scope::User).localappdata / L"Microsoft" / L"WindowsApps" / L"winget.exe";
    std::error_code ec;
    if (fs::exists(p, ec)) return p;
    return find_in_path("winget");
}

bool try_winget(const PrereqItem& item, EventSink& ev)
{
    const fs::path winget = winget_path();
    if (item.definition.winget_id.empty() || winget.empty() || sandbox_root()) return false;
    ev.log(LogLevel::Info, "installing " + item.name + " with winget (" + item.definition.winget_id + ")");
    RunOptions opts;
    opts.timeout   = std::chrono::seconds(item.definition.install.timeout_s);
    opts.on_output = [&](const std::string& l) { ev.log(LogLevel::Debug, "  " + l); };
    const RunResult r = run_captured(winget,
                                     L"install --id " + quote_argument(widen(item.definition.winget_id)) +
                                         L" --exact --silent --accept-package-agreements --accept-source-agreements "
                                         L"--disable-interactivity",
                                     opts);
    return !r.timed_out && r.exit_code == 0;
}

} // namespace

fs::path download_prerequisite(const PrereqItem& item, OperationContext& ctx, EventSink& ev)
{
    const Downloaded d = download_installer(item, ctx, ev);
    verify_installer(item, d, ev);
    return d.file;
}

json run_prereq_plan(const json& plan, EventSink& ev)
{
    json results = json::array();
    for (const auto& item : plan.at("items")) {
        const fs::path    file = path_from_utf8(item.at("file").get<std::string>());
        const std::string id   = item.value("id", "");
        json              r    = {{"id", id}};
        std::error_code   ec;
        if (!fs::is_regular_file(file, ec) || !iequals(sha256_file(file), item.value("sha256", ""))) {
            r["status"] = "integrity_failed";   // changed since the unprivileged process verified it
            results.push_back(r);
            continue;
        }
        const Execution e = execute_installer(file, item.value("args", std::vector<std::string>{}), item.value("msi", false),
                                              item.value("timeout_s", 600), ev);
        r["exit_code"] = e.exit_code;
        r["status"]    = classify(e, item);
        results.push_back(r);
    }
    return {{"results", results}};
}

PrereqOutcome ensure_prerequisites(const Manifest& m, const json& options, const std::string& arch,
                                   const PrereqPolicy& policy, OperationContext& ctx, EventSink& ev)
{
    PrereqOutcome outcome;
    if (m.prerequisites.empty()) return outcome;

    ev.step("prereq_check", StepStatus::Start, "Checking prerequisites");
    std::vector<PrereqItem> items = evaluate_prerequisites(m, options, arch);
    for (const auto& i : items) {
        if (i.state == "present") ev.log(LogLevel::Info, "  ok       " + i.name + (i.found_version.empty() ? "" : "  (" + i.found_version + ")"));
        else if (i.state == "too_old") ev.log(LogLevel::Info, "  too old  " + i.name + "  (found " + i.found_version + ")");
        else ev.log(LogLevel::Info, "  missing  " + i.name + (i.requirement.required ? "" : "  (optional)"));
    }
    ev.step("prereq_check", StepStatus::Done);

    // What to install.
    const bool        interactive = ctx.prompt.interactive();
    std::vector<size_t> chosen;
    std::string       required_missing;
    for (size_t k = 0; k < items.size(); ++k)
        if (!items[k].satisfied() && items[k].requirement.required)
            required_missing += (required_missing.empty() ? "" : ", ") + items[k].name;

    if (!required_missing.empty()) {
        bool go = policy.install_required || ctx.assume_yes;
        if (!go && interactive && !policy.decided)
            go = ctx.prompt.confirm("Install the missing prerequisites (" + required_missing + ")?", true);
        if (!go)
            throw Error(ExitCode::PrereqMissing, "missing prerequisites: " + required_missing +
                                                     " (install them, or run again with --install-prereqs)");
        for (size_t k = 0; k < items.size(); ++k)
            if (!items[k].satisfied() && items[k].requirement.required) chosen.push_back(k);
    }
    for (size_t k = 0; k < items.size(); ++k) {
        const auto& i = items[k];
        if (i.satisfied() || i.requirement.required) continue;
        bool go = policy.install_optional;
        if (!go && interactive && !policy.decided) {
            const std::string reason = i.requirement.reason.get(ctx.lang);
            go = ctx.prompt.confirm("Install the optional prerequisite " + i.name + (reason.empty() ? "" : " (" + reason + ")") + "?", true);
        }
        if (go) chosen.push_back(k);
        else ev.log(LogLevel::Warn, "optional prerequisite not installed: " + i.name);
    }

    // Download and verify, then install: unprivileged ones directly, the others in one elevated plan.
    std::set<size_t> installed;
    json             elevated_items = json::array();
    for (size_t k : chosen) {
        PrereqItem& i = items[k];
        ev.step("prereq_download", StepStatus::Start, "Downloading " + i.name);
        std::optional<fs::path> file;
        try {
            const Downloaded d = download_installer(i, ctx, ev);
            verify_installer(i, d, ev);
            file = d.file;
            ev.step("prereq_download", StepStatus::Done);
        } catch (const Error& e) {
            ev.step("prereq_download", StepStatus::Failed);
            ev.log(LogLevel::Warn, e.what());
            const bool may_use_winget = policy.install_required || ctx.assume_yes ||
                                        (interactive && !i.definition.winget_id.empty() && !winget_path().empty() &&
                                         ctx.prompt.confirm("Install " + i.name + " with winget instead?", true));
            if (may_use_winget && try_winget(i, ev)) installed.insert(k);
            else if (!i.definition.manual_url.empty()) ev.log(LogLevel::Info, "manual download: " + i.definition.manual_url);
            continue;
        }

        const json p = plan_item(i, *file, interactive);
        if (i.definition.install.requires_admin && !is_elevated()) {
            elevated_items.push_back(p);
            continue;
        }
        ev.step("prereq_install", StepStatus::Start, "Installing " + i.name);
        const json r = run_prereq_plan({{"items", json::array({p})}}, ev).at("results").at(0);
        const std::string status = r.value("status", "failed");
        if (status == "reboot") outcome.reboot_required = true;
        if (status == "ok" || status == "already" || status == "reboot") installed.insert(k);
        else ev.log(LogLevel::Warn, i.name + ": installer returned " + std::to_string(r.value("exit_code", -1)) + " (" + status + ")");
        ev.step("prereq_install", status == "failed" ? StepStatus::Failed : StepStatus::Done);
    }

    if (!elevated_items.empty()) {
        ev.step("prereq_install", StepStatus::Start, "Installing prerequisites (administrator)");
        json result;
        try {
            result = run_plan_elevated({{"items", elevated_items}}, ev);
        } catch (const Error& e) {
            if (e.code() != ExitCode::ElevationDenied) throw;
            for (const auto& p : elevated_items) {
                const std::string id = p.value("id", "");
                const auto it = std::find_if(items.begin(), items.end(), [&](const PrereqItem& i) { return i.requirement.id == id; });
                if (it != items.end() && it->requirement.required) throw;
            }
            ev.log(LogLevel::Warn, "administrator rights refused: optional prerequisites skipped");
        }
        for (const auto& r : result.value("results", json::array())) {
            const std::string status = r.value("status", "failed");
            for (size_t k = 0; k < items.size(); ++k) {
                if (items[k].requirement.id != r.value("id", "")) continue;
                if (status == "reboot") outcome.reboot_required = true;
                if (status == "ok" || status == "already" || status == "reboot") installed.insert(k);
                else ev.log(LogLevel::Warn, items[k].name + ": installer returned " + std::to_string(r.value("exit_code", -1)) + " (" + status + ")");
            }
        }
        ev.step("prereq_install", StepStatus::Done);
    }

    // Detection again: the only proof that it worked.
    std::string still_missing;
    for (size_t k : chosen) {
        PrereqItem& i = items[k];
        detect_prerequisite(i);
        if (i.satisfied()) {
            if (i.definition.install.reboot_before_continue && installed.count(k)) outcome.reboot_before_continue = true;
            continue;
        }
        if (outcome.reboot_required && installed.count(k)) continue;   // some installers only register after a restart
        if (i.requirement.required) still_missing += (still_missing.empty() ? "" : ", ") + i.name;
        else ev.log(LogLevel::Warn, "optional prerequisite still missing: " + i.name);
    }
    if (!still_missing.empty()) throw Error(ExitCode::PrereqMissing, "prerequisites could not be installed: " + still_missing);

    for (size_t k = 0; k < items.size(); ++k)
        outcome.records.push_back({{"id", items[k].requirement.id},
                                   {"found_version", items[k].found_version},
                                   {"state", items[k].state},
                                   {"installed_by_cyinstaller", installed.count(k) > 0}});
    if (outcome.reboot_required) ev.log(LogLevel::Warn, "a restart of Windows is needed to finish installing the prerequisites");
    return outcome;
}

} // namespace cyi
