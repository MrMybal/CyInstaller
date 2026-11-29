#include "cyi/security.hpp"
// check, update, rollback, skip, config and installation from a release (docs/08-updater.md).

#include "cyi/operations.hpp"
#include "cyi/debian.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/glob.hpp"
#include "cyi/integration.hpp"
#include "cyi/options.hpp"
#include "cyi/prereq.hpp"
#include "cyi/releases.hpp"
#include "cyi/sha256.hpp"
#include "cyi/signing.hpp"
#include "cyi/state.hpp"
#include "cyi/transaction.hpp"
#include "cyi/update.hpp"
#include "op_common.hpp"

#include "sys.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <set>

namespace cyi {

using json = nlohmann::json;
using detail::sibling;

fs::path previous_version_dir(const fs::path& install_dir) {
    if(const auto root=portable_root();root&&path_equals(*root,fs::weakly_canonical(install_dir)))return *root/kEngineFolder/L"previous";
    return sibling(install_dir, L".cy-previous");
}

namespace {

int64_t now_unix() { return static_cast<int64_t>(std::time(nullptr)); }

std::string platform_of(const Receipt& r) { return os_name() + "-" + r.arch; }

// Downloads go to the per-user cache, except for an elevated operation on a machine-wide
// installation: it uses the protected cache of %ProgramData% and never trusts a file a user could
// have changed (see adopt_user_download).
fs::path user_cache_dir(const Receipt& r) { return app_user_state_dir(r.scope, r.app_id) / L"cache"; }

bool uses_protected_cache(const Receipt& r) { return r.scope == Scope::Machine && has_admin_rights_for_machine(); }

fs::path cache_dir(const Receipt& r)
{
    if (!uses_protected_cache(r)) return user_cache_dir(r);
    secure_machine_state_root();
    return app_state_dir(r.scope, r.app_id) / L"cache";
}

DownloadOptions progress_options(std::string_view step, OperationContext& ctx, EventSink& ev)
{
    DownloadOptions o;
    o.progress = [&ev, &ctx, s = std::string(step)](uint64_t cur, uint64_t total) {
        ev.progress(s, cur, total);
        return !ctx.cancel.cancelled();
    };
    return o;
}

// Verifies the signature and the content of a downloaded update.json. The trusted key is the one
// of the receipt, or the key it leads to through the rotation chain of update.json (each link is
// signed by the previous key, so the unverified chain cannot introduce a key by itself).
UpdateManifest verify_update_file(const fs::path& json_file, const fs::path&, const Receipt& receipt)
{
    return verify_installed_release(json_file, receipt);
}

// The manifest of a release whose update.json was verified with `trusted`: it keeps that authority.
// A rotated Ed25519 key is accepted when update.json names it or leads to it; a signed policy adopted
// by a "github" installation must be the one update.json was verified with.
void check_release_manifest_policy(const SigningConfig& trusted, const Manifest& next, const UpdateManifest& um, const std::string& app_id)
{
    const bool authorized_key = um.has_signing_policy ||
                                (trusted.mode == "ed25519" &&
                                 next.signing.publisher_key == follow_key_rotations(um.key_rotations, app_id, trusted.publisher_key));
    validate_signing_transition(trusted, next.signing, authorized_key);
    const bool adopting = trusted.mode == "github" && next.signing.mode != "github";
    if ((adopting && !um.has_signing_policy) ||
        (um.has_signing_policy && signing_policy_json(um.signing) != signing_policy_json(next.signing)))
        throw Error(ExitCode::IntegrityFailed, "the application manifest differs from the verified signing policy");
}

struct Fetched {
    UpdateManifest um;
    bool           cached  = false;
    bool           offline = false;
};

// Downloads and verifies update.json (newest of the channel, or an exact version).
Fetched fetch_update(ReleaseSource& src, const Receipt& r, const std::string& channel, const std::string& exact_version,
                     EventSink& ev, const CancellationToken* cancel = nullptr)
{
    const fs::path cache    = cache_dir(r);
    const std::string tag   = exact_version.empty() ? channel_tag(src, channel, cache) : "v" + exact_version;
    ev.log(LogLevel::Debug, "checking " + src.describe() + (tag.empty() ? " (latest)" : " " + tag));

    // A folder of its own: two engines checking at the same time (two windows of the application
    // starting together) never write into each other's download.
    const fs::path incoming = create_unique_directory(cache / L"incoming", L"");
    struct Cleanup {
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> errors;
            remove_tree(dir, errors);
            sys::remove_empty_directory(dir.parent_path());
        }
    } cleanup{incoming};

    DownloadOptions quiet;
    if (cancel) quiet.progress = [cancel](uint64_t, uint64_t) { return !cancel->cancelled(); };
    src.fetch(tag, "update.json", incoming / L"update.json", quiet);
    fetch_release_proofs(src, tag, incoming, installed_signing_policy(r), quiet);
    Fetched f{verify_update_file(incoming / L"update.json", incoming / L"update.json.sig", r)};
    // The proofs kept with it are those of the policy it was verified with (a "github" installation
    // adopting signatures keeps the signature too: the cached copy is verified the same way).
    const auto proofs = release_proof_files(release_policy(incoming / L"update.json", installed_signing_policy(r)));
    if (!exact_version.empty())
        if (const auto wanted = SemVer::parse(exact_version); wanted && f.um.version != *wanted)
            throw Error(ExitCode::IntegrityFailed, "the release v" + exact_version + " holds the update.json of version " +
                                                       f.um.version.to_string());

    if (!r.package_name.empty()) {
        const auto version_cache = cache / "debian-releases" / path_from_utf8(f.um.version.to_string());
        auto names = proofs; names.push_back("update.json");
        for (const auto& name : names) {
            const auto bytes = read_file_bytes(incoming / name);
            write_text_atomic(version_cache / name, std::string(bytes.begin(), bytes.end()));
        }
    }
    // Verified: becomes the cached copy. Another engine doing the same at this moment is not an
    // error: its copy is as good as this one.
    auto proof_names = proofs; proof_names.push_back("update.json");
    for (const auto& name : proof_names) {
        try {
            if (!sys::rename_path(incoming / name, cache / name, true))
                throw Error(ExitCode::Error, "cannot update the cache in " + path_to_utf8(cache));
        } catch (const Error& e) {
            ev.log(LogLevel::Debug, std::string("update cache not refreshed: ") + e.what());
        }
    }
    return f;
}

std::optional<Fetched> cached_update(const Receipt& r, const std::string& channel = "", const std::string& exact_version = "")
{
    // The per-user cache is fine too: update.json is checked with its signature on every read.
    // An elevated apply must also consider the newer release prepared by the invoking user.
    std::optional<Fetched> newest;
    for (const fs::path& cache : {cache_dir(r), user_cache_dir(r)}) {
        std::error_code ec;
        if (!fs::exists(cache / L"update.json", ec)) continue;
        try {
            Fetched f{verify_update_file(cache / L"update.json", cache / L"update.json.sig", r), true};
            if (!exact_version.empty()) {
                const auto wanted = SemVer::parse(exact_version);
                if (!wanted || f.um.version != *wanted) continue;
            } else if (channel == "stable" && f.um.channel != "stable") continue;   // beta also takes the stable releases
            if (!newest || f.um.version > newest->um.version) newest = std::move(f);
        } catch (const std::exception&) {
            // a damaged cache is ignored
        }
    }
    return newest;
}

std::string effective_channel(const Receipt& r, const UpdateSettings& s, const std::string& requested)
{
    if (!requested.empty()) return requested;
    if (!s.channel.empty()) return s.channel;
    return r.channel.empty() ? "stable" : r.channel;
}

// A downloaded package is marked with "<file>.verified" (its SHA-256) once checked.
fs::path cached_payload(const Receipt& r, const AssetRef& a) { return cache_dir(r) / widen(a.file); }

bool payload_ready(const Receipt& r, const AssetRef& a)
{
    const fs::path file   = cached_payload(r, a);
    const fs::path marker = sibling(file, L".verified");
    std::error_code ec;
    if (!fs::exists(file, ec) || !fs::exists(marker, ec) || fs::file_size(file, ec) != a.size) return false;
    const auto bytes = read_file_bytes(marker);
    return iequals(std::string(bytes.begin(), bytes.end()), a.sha256);
}

// Elevated, machine-wide: a package a user downloaded beforehand (update --download-only without
// rights) is copied into the protected cache and its SHA-256 computed again on that copy.
bool adopt_user_download(const Receipt& r, const AssetRef& a, EventSink& ev)
{
    if (!uses_protected_cache(r)) return false;
    const fs::path from = user_cache_dir(r) / widen(a.file);
    const fs::path to   = cached_payload(r, a);
    std::error_code ec;
    if (!fs::exists(from, ec) || fs::file_size(from, ec) != a.size) return false;
    fs::create_directories(to.parent_path());
    fs::remove(sibling(to, L".verified"), ec);
    if (!fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec)) return false;
    if (!iequals(sha256_file(to), a.sha256) || fs::file_size(to) != a.size) {
        fs::remove(to, ec);
        ev.log(LogLevel::Warn, "the package downloaded beforehand does not match update.json: downloading it again");
        return false;
    }
    write_text_atomic(sibling(to, L".verified"), a.sha256);
    return true;
}

// Downloads (or reuses) a verified asset of the release.
fs::path obtain_asset(ReleaseSource& src, const Receipt& r, const UpdateManifest& um, const AssetRef& a,
                      std::string_view step, OperationContext& ctx, EventSink& ev)
{
    const fs::path file = cached_payload(r, a);
    if (payload_ready(r, a) || adopt_user_download(r, a, ev)) return file;
    ev.step(step, StepStatus::Start, "Downloading " + a.file);
    src.fetch("v" + um.version.to_string(), a.file, file, progress_options(step, ctx, ev));
    ev.step(step, StepStatus::Done);
    const std::string actual = sha256_file(file);
    if (!iequals(actual, a.sha256) || fs::file_size(file) != a.size) {
        std::error_code ec;
        fs::remove(file, ec);
        throw Error(ExitCode::IntegrityFailed, "checksum mismatch for " + a.file);
    }
    write_text_atomic(sibling(file, L".verified"), a.sha256);
    return file;
}

// The manifest of a version, verified with update.json: the copy a download prepared, or a new one.
fs::path obtain_manifest(ReleaseSource& src, const Receipt& r, const UpdateManifest& um)
{
    const std::wstring name    = widen("cyinstaller-" + um.version.to_string() + ".json");
    const fs::path     file    = cache_dir(r) / name;
    const auto         matches = [&](const fs::path& p) {
        std::error_code ec;
        return fs::is_regular_file(p, ec) && iequals(sha256_file(p), um.manifest.sha256);
    };
    if (matches(file)) return file;
    if (uses_protected_cache(r)) {   // elevated, machine-wide: what a user prepared is copied, then checked on the copy
        std::error_code ec;
        const fs::path  from = user_cache_dir(r) / name;
        if (fs::is_regular_file(from, ec)) {
            fs::create_directories(file.parent_path());
            fs::copy_file(from, file, fs::copy_options::overwrite_existing, ec);
            if (!ec && matches(file)) return file;
        }
    }
    src.fetch("v" + um.version.to_string(), um.manifest.file, file, {});
    if (!matches(file)) {
        std::error_code ec;
        fs::remove(file, ec);
        throw Error(ExitCode::IntegrityFailed, "the manifest of version " + um.version.to_string() + " does not match update.json");
    }
    return file;
}

std::optional<Fetched> cached_debian_version(const Receipt& r, const std::string& version)
{
    for (const auto& cache : {cache_dir(r), user_cache_dir(r)}) {
        const auto dir = cache / "debian-releases" / path_from_utf8(version);
        try {
            auto um = verify_update_file(dir / "update.json", dir / "update.json.sig", r);
            if (um.version.to_string() == version) return Fetched{std::move(um)};
        } catch (const std::exception&) {}
    }
    return std::nullopt;
}

// A native package keeps what a rollback and a repair need (the installed version and the one before
// it) and what is being installed. The packages, manifests and signed descriptions of every other
// version leave the cache: nothing else ever removes them, dpkg does not know these copies.
void prune_debian_cache(const fs::path& cache, const Receipt& r, const std::vector<std::string>& keep)
{
    const auto kept = [&](const std::string& version) {
        return !version.empty() && std::find(keep.begin(), keep.end(), version) != keep.end();
    };
    const std::string       package = "-" + platform_of(r) + ".deb";
    std::error_code         ec;
    std::vector<fs::path>   unused;
    for (const auto& entry : fs::directory_iterator(cache, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string name = path_to_utf8(entry.path().filename());
        if (name.ends_with(".verified")) name.erase(name.size() - 9);
        if (name.ends_with(package)) {   // <file name>-<version>-<platform>.deb
            const std::string stem = name.substr(0, name.size() - package.size());
            if (std::none_of(keep.begin(), keep.end(), [&](const std::string& v) { return !v.empty() && stem.ends_with("-" + v); }))
                unused.push_back(entry.path());
        } else if (name.starts_with("cyinstaller-") && name.ends_with(".json")) {
            if (!kept(name.substr(12, name.size() - 17))) unused.push_back(entry.path());
        }
    }
    for (const auto& entry : fs::directory_iterator(cache / "debian-releases", ec))
        if (!kept(path_to_utf8(entry.path().filename()))) unused.push_back(entry.path());
    std::vector<std::string> errors;
    for (const auto& path : unused) remove_tree(path, errors);
}

void prepare_debian_previous(ReleaseSource& src, const Receipt& r, OperationContext& ctx, EventSink& events)
{
    auto previous = cached_debian_version(r, r.version);
    if (!previous) {
        const auto dir = cache_dir(r) / "debian-releases" / path_from_utf8(r.version);
        src.fetch("v" + r.version, "update.json", dir / "update.json", {});
        fetch_release_proofs(src, "v" + r.version, dir, installed_signing_policy(r));
        previous = Fetched{verify_update_file(dir / "update.json", dir / "update.json.sig", r)};
        if (previous->um.version.to_string() != r.version) throw Error(ExitCode::IntegrityFailed, "the previous Debian release has the wrong version");
    }
    const auto asset = previous->um.asset(platform_of(r), "deb");
    if (!asset) throw Error(ExitCode::InvalidManifest, "the previous release has no Debian package");
    obtain_asset(src, r, previous->um, *asset, "download_previous_deb", ctx, events);
    obtain_manifest(src, r, previous->um);
}

// Where the engine of a release is extracted before it is copied or run: the protected cache for
// an elevated operation (nobody without rights can swap the executable in between), the temporary
// folder otherwise.
fs::path engine_extraction_dir(const Receipt& r)
{
    return create_unique_directory(uses_protected_cache(r) ? cache_dir(r) : fs::temp_directory_path(), L"cyinstall-engine-");
}

json check_result(const Receipt& r, const UpdateManifest& um, const UpdateSettings& s, const std::string& channel,
                  bool cached, bool offline)
{
    const SemVer installed = *SemVer::parse(r.version);
    json         base      = {{"app_id", r.app_id},
                              {"current_version", r.version},
                              {"latest_version", um.version.to_string()},
                              {"channel", channel},
                              {"offline", offline},
                              {"cached", cached}};
    if (um.version <= installed) {
        base["code"]    = 0;
        base["status"]  = "up_to_date";
        base["message"] = r.name + " " + r.version + " is up to date";
        return base;
    }
    const UpdateEvaluation e       = evaluate_update(um, installed);
    const AssetRef*        payload = um.asset(platform_of(r), !r.package_name.empty() ? "deb" : r.portable ? "portable_payload" : "payload");
    const bool             ready   = payload && payload_ready(r, *payload);
    const bool skipped = !e.mandatory && std::find(s.skipped_versions.begin(), s.skipped_versions.end(),
                                                   um.version.to_string()) != s.skipped_versions.end();
    json changelog = json::array();
    for (const auto& c : e.missed)
        changelog.push_back({{"version", c.version}, {"date", c.date}, {"severity", c.severity},
                             {"security", c.security}, {"notes", c.notes}});

    base["severity"]            = e.severity;
    base["security"]            = e.security;
    base["mandatory"]           = e.mandatory;
    base["skipped"]             = skipped;
    base["download_size"]       = payload ? payload->size : 0;
    base["downloaded"]          = ready;
    base["released_at"]         = um.released_at;
    base["release_url"]         = um.release_url;
    base["changelog_truncated"] = e.truncated;
    base["changelog"]           = changelog;
    if (!payload) base["warning"] = "this release has no package for " + platform_of(r);

    if (skipped) {
        base["code"]    = 0;
        base["status"]  = "skipped";
        base["message"] = r.name + " " + um.version.to_string() + " is available (skipped)";
    } else if (ready) {
        base["code"]    = static_cast<int>(ExitCode::UpdateReady);
        base["status"]  = "update_ready";
        base["message"] = r.name + " " + um.version.to_string() + " is downloaded and ready to install";
    } else {
        base["code"]    = static_cast<int>(ExitCode::UpdateAvailable);
        base["status"]  = "update_available";
        base["message"] = r.name + " " + um.version.to_string() + " is available (" + e.severity +
                          (e.mandatory ? ", mandatory" : "") + ")";
    }
    return base;
}

// Components for the new version: the current selection, plus the default components that did
// not exist before.
std::vector<std::string> components_for_update(const Manifest& old_m, const Manifest& new_m, const Receipt& r)
{
    // A component the new version removed or renamed is simply not there anymore: the update goes on
    // with the others (select_components refuses unknown ids, which is right for a request, not here).
    std::vector<std::string> wanted;
    for (const auto& id : r.components)
        if (new_m.find_component(id)) wanted.push_back(id);
    for (const auto& c : new_m.components)
        if (c.default_selected && !old_m.find_component(c.id)) wanted.push_back(c.id);
    return detail::select_components(new_m, wanted, nullptr);
}

bool is_mutable(const Manifest& a, const Manifest& b, std::string_view path)
{
    return glob_match_any(a.mutable_files, path) || glob_match_any(b.mutable_files, path);
}

// Moves the files of `from_receipt` (and its engine folder) out of `from_dir` into `to_dir`, recording each move.
void move_installation_files(const Receipt& from_receipt, const fs::path& from_dir, const fs::path& to_dir,
                             const Manifest& m1, const Manifest& m2, Transaction& tx, std::set<fs::path>& emptied)
{
    for (const auto& f : from_receipt.files) {
        if (is_mutable(m1, m2, f.path)) continue;   // user-modified files stay in place
        const fs::path src = from_receipt.portable ? resolve_portable_path((from_dir/path_from_utf8(f.path)).lexically_relative(*portable_root())) : from_dir / path_from_utf8(f.path);
        std::error_code ec;
        if (!fs::exists(src, ec)) continue;
        const fs::path dst = to_dir / path_from_utf8(f.path);
        fs::create_directories(dst.parent_path());
        move_path(src, dst);   // works for a running executable, unlike a deletion
        tx.undo_move(dst, src);
        emptied.insert(src.parent_path());
    }
    const fs::path engine = from_dir / kEngineFolder;
    std::error_code ec;
    if (fs::is_directory(engine, ec)) {
        for (const auto& e : fs::directory_iterator(engine, ec)) {
            if (!e.is_regular_file()) continue;
            if(from_receipt.portable&&e.path().filename()==L"portable.json")continue;
            const fs::path dst = to_dir / kEngineFolder / e.path().filename();
            fs::create_directories(dst.parent_path());
            move_path(e.path(), dst);
            tx.undo_move(dst, e.path());
        }
    }
}

void remove_emptied_dirs(const std::set<fs::path>& dirs, const fs::path& root)
{
    std::vector<fs::path> ordered(dirs.begin(), dirs.end());
    std::sort(ordered.begin(), ordered.end(), [](const fs::path& a, const fs::path& b) {
        return std::distance(a.begin(), a.end()) > std::distance(b.begin(), b.end());
    });
    for (const auto& d : ordered) remove_empty_dirs_upwards(d, root);
}

// Re-applies integrations for `r` with manifest `m`, keeping the uninstall entry restorable.
void reintegrate(const Manifest& m, Receipt& r, const std::vector<json>& old_records, Transaction& tx, OperationContext& ctx,
                 EventSink& ev)
{
    if(r.portable){r.integrations.clear();return;}
    const Variables vars = detail::receipt_variables(m, r);
    ev.step("integrate", StepStatus::Start, "Updating shortcuts and registration");
    const RegistryLocation uninstall =
        registry_location(r.scope, "Software/Microsoft/Windows/CurrentVersion/Uninstall/" + r.app_id);
    if (auto snap = registry_snapshot(uninstall)) tx.undo_restore_registry_key(uninstall.hive, uninstall.key, *snap);

    std::vector<json> records;
    apply_integrations({m, vars, r.options, r.scope, ctx.lang, &old_records}, records, tx, ev);
    records.push_back(detail::register_uninstall_entry(m, r, tx));
    detail::remove_obsolete_integrations(r, old_records, records, tx, ev);
    r.integrations = std::move(records);
    ev.step("integrate", StepStatus::Done);
}

// Starts the application again. `from_version` empty: the update did not happen, the version that
// was installed is simply started again (no --cy-updated-from).
bool relaunch_app(const Manifest& m, const Receipt& r, const std::string& from_version, const std::string& extra_args,
                  EventSink& ev)
{
    const fs::path exe = r.install_dir / path_from_utf8(m.target().main_executable);
    std::wstring   args;
    if (!from_version.empty()) args = L"--cy-updated-from " + quote_argument(widen(from_version));
    if (!extra_args.empty()) args += (args.empty() ? L"" : L" ") + widen(extra_args);
    try {
        launch_as_desktop_user(exe, args, r.install_dir);   // never as administrator
        ev.log(LogLevel::Info, "restarted " + narrow(exe.filename().wstring()));
        return true;
    } catch (const std::exception& e) {
        ev.log(LogLevel::Warn, std::string("cannot restart the application: ") + e.what());
        return false;
    }
}

// An update asked with --relaunch that failed after the application was told to quit: the version
// that is still installed is started again, instead of leaving the person without their application.
void relaunch_after_failure(const UpdateRequest& req, EventSink& ev) noexcept
{
    try {
        const auto r = find_installed(req.app_id, req.scope);
        if (!r) return;
        const auto m = detail::load_installed_manifest(*r);
        if (!m) return;
        if (req.wait_pid) wait_for_process_exit(req.wait_pid, std::chrono::seconds(60));
        // Still running (it refused to close, or the update never asked it to): nothing to start.
        if (!find_processes(r->install_dir, m->processes.extra_names, r->install_dir / kEngineFolder).empty()) return;
        ev.log(LogLevel::Info, "the update did not happen: starting " + r->name + " " + r->version + " again");
        relaunch_app(*m, *r, "", req.relaunch_args, ev);
    } catch (const std::exception& e) {
        try {
            ev.log(LogLevel::Warn, std::string("cannot restart the application: ") + e.what());
        } catch (...) {
        }
    }
}

// Runs the same command with the engine of the release when this one is too old (docs/08 §4).
json delegate_to_release_engine(ReleaseSource& src, const Receipt& r, const UpdateManifest& um, const UpdateRequest& req,
                                OperationContext& ctx, EventSink& ev)
{
    if (req.delegated)
        throw Error(ExitCode::ProtocolTooOld, "the release needs engine protocol " + std::to_string(um.engine_min_protocol) +
                                                  " and the downloaded engine is still too old");
    const AssetRef* engine = um.asset(platform_of(r), "engine");
    if (!engine)
        throw Error(ExitCode::ProtocolTooOld, "the release needs engine protocol " + std::to_string(um.engine_min_protocol) +
                                                  " but provides no engine");
    const fs::path zip = obtain_asset(src, r, um, *engine, "download_engine", ctx, ev);
    const fs::path dir = engine_extraction_dir(r);
    struct Cleanup {   // the delegated engine has exited (or never started): nothing is locked anymore
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> errors;
            if (!remove_tree(dir, errors)) schedule_delayed_delete({{dir, true}});
        }
    } cleanup{dir};
    extract_archive(zip, dir, {}, [](const std::string& p) { return iequals(p, exe_name("cyinstall")) || iequals(p, exe_name("cyinstall-ui")) || is_engine_security_file(p); });
    std::error_code ec;
    if (!fs::exists(dir / exe_name("cyinstall"), ec)) throw Error(ExitCode::IntegrityFailed, "the engine package has no " + exe_name("cyinstall"));

    ev.log(LogLevel::Info, "running the operation with the engine of the release");
    // The command line of this process is the right one only when this process is cyinstall: the
    // interface (cyinstall-ui, the portable updater) has other commands and options. The request is
    // then written again as a cyinstall command.
    std::wstring args;
    if (iequals(path_to_utf8(current_executable().filename()), exe_name("cyinstall"))) {
        args = current_arguments();
        if (args.find(L"--portable-dir") == std::wstring::npos) args += portable_argument();
    } else {
        args = L"--json --non-interactive --yes update --app " + quote_argument(widen(r.app_id));
        if (!portable_root()) args += L" --scope " + widen(std::string(to_string(r.scope)));
        if (!req.version.empty()) args += L" --version " + quote_argument(widen(req.version));
        if (!req.channel.empty()) args += L" --channel " + quote_argument(widen(req.channel));
        if (req.apply_only) args += L" --apply";
        if (req.download_only) args += L" --download-only";
        if (req.allow_downgrade) args += L" --allow-downgrade";
        if (req.install_prereqs) args += L" --install-prereqs";
        if (req.install_optional_prereqs) args += L" --install-optional-prereqs";
        if (req.wait_pid) args += L" --wait-pid " + std::to_wstring(req.wait_pid);
        if (req.relaunch) args += L" --relaunch";
        if (req.relaunch && !req.relaunch_args.empty()) args += L" --relaunch-args " + quote_argument(widen(req.relaunch_args));
        args += portable_argument();
    }
    const int code = run_and_wait(dir / exe_name("cyinstall"), args + L" --delegated", dir);
    // A result of its own for a caller that only reads this one (the interface); cyinstall forwards
    // the exit code, the delegated engine has already written its own result.
    const ExitCode exit = static_cast<ExitCode>(code);
    if (req.download_only && exit == ExitCode::UpdateReady)
        return {{"delegated_exit_code", code}, {"delegated", true}, {"code", code}, {"app_id", r.app_id},
                {"status", "update_ready"}, {"version", um.version.to_string()},
                {"message", r.name + " " + um.version.to_string() + " is downloaded and ready to install"}};
    const bool     done = exit == ExitCode::Ok || exit == ExitCode::SuccessRebootRequired;
    std::string    message;
    if (done) message = r.name + " updated from " + r.version + " to " + um.version.to_string();
    else message = "the update by the engine of the release failed (" + std::string(exit_code_name(exit)) + ")";
    json result = {{"delegated_exit_code", code},
                   {"delegated", true},
                   {"code", code},
                   {"app_id", r.app_id},
                   {"status", done ? "ok" : "error"},
                   {"relaunched", done && req.relaunch},
                   {"reboot_required", exit == ExitCode::SuccessRebootRequired},
                   {"message", message}};
    if (done) {
        result["version"]          = um.version.to_string();
        result["previous_version"] = r.version;
    } else {
        result["error"] = exit_code_name(exit);
    }
    return result;
}

json apply_update(ReleaseSource& src, detail::Opened& o, const UpdateManifest& um, const AssetRef& asset, const fs::path& payload,
                  const UpdateRequest& req, OperationContext& ctx, EventSink& ev)
{
    Receipt&           r       = o.receipt;
    const Manifest&    old_m   = o.manifest;
    const Receipt      old_r   = r;
    const std::string  old_ver = r.version;
    const std::string  new_ver = um.version.to_string();

    // The package is verified again right before it is used (docs/09 §2): the mark left by the
    // download says it was right then, not that nothing changed it in the cache since.
    const std::string payload_sha = sha256_file(payload);
    if (!iequals(payload_sha, asset.sha256) || fs::file_size(payload) != asset.size) {
        std::error_code ec;
        fs::remove(payload, ec);
        fs::remove(sibling(payload, L".verified"), ec);
        throw Error(ExitCode::IntegrityFailed, "the downloaded package of version " + new_ver +
                                                   " changed after its verification: it was deleted, download it again");
    }

    // Manifest of the new version, verified with update.json (already there after a download).
    const fs::path manifest_file = obtain_manifest(src, r, um);
    auto loaded = load_manifest_file(manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest in version " + new_ver + ":\n" + loaded.error_summary());
    Manifest new_m = std::move(*loaded.manifest);
    if(r.portable) {
        if(new_m.portable.config!=old_m.portable.config||new_m.portable.data!=old_m.portable.data)
            throw Error(ExitCode::InvalidManifest,"portable configuration/data paths must remain stable across updates");
        apply_portable_policy(new_m);
    }
    if (new_m.app.id != r.app_id) throw Error(ExitCode::IntegrityFailed, "the new version declares another application id");
    check_release_manifest_policy(installed_signing_policy(r), new_m, um, r.app_id);

    // Engine shipped with the release, if any.
    fs::path engine_src = req.engine_dir.empty() ? current_executable().parent_path() : req.engine_dir;
    fs::path engine_tmp;
    struct TempGuard {   // the extracted engine is only copied from: delete it whatever happens
        fs::path& dir;
        ~TempGuard()
        {
            std::vector<std::string> errors;
            if (!dir.empty() && !remove_tree(dir, errors)) schedule_delayed_delete({{dir, true}});
        }
    } engine_guard{engine_tmp};
    fs::path engine_zip;
    if (const AssetRef* engine = um.asset(platform_of(r), "engine")) {
        const fs::path zip = obtain_asset(src, r, um, *engine, "download_engine", ctx, ev);
        if (!iequals(sha256_file(zip), engine->sha256)) {   // same rule as the package: verified when it is used
            std::error_code ec;
            fs::remove(zip, ec);
            fs::remove(sibling(zip, L".verified"), ec);
            throw Error(ExitCode::IntegrityFailed, "the downloaded engine of version " + new_ver +
                                                       " changed after its verification: it was deleted, download it again");
        }
        engine_zip = zip;
        engine_tmp = engine_extraction_dir(r);
        extract_archive(zip, engine_tmp, {}, [](const std::string& p) {
            return iequals(p, exe_name("cyinstall")) || iequals(p, exe_name("cyinstall-ui")) || is_engine_security_file(p);
        });
        std::error_code ec;
        if (fs::exists(engine_tmp / exe_name("cyinstall"), ec)) engine_src = engine_tmp;
    }

    // New receipt (files filled below).
    Receipt nr          = r;
    nr.version          = new_ver;
    nr.previous_version = old_ver;
    nr.components       = components_for_update(old_m, new_m, r);
    nr.name             = new_m.app.name;
    nr.file_name        = new_m.app.file_name;
    nr.publisher        = new_m.app.publisher;
    {
        Receipt tmp  = nr;
        nr.options   = detail::current_options(new_m, tmp);
        Variables v  = detail::base_variables(new_m, nr.scope, new_ver, nr.arch);
        add_option_variables(v, nr.options);
        v.set_path("install_dir", nr.install_dir);
        nr.paths.config = v.resolve_path(new_m.paths.config);
        nr.paths.data   = v.resolve_path(new_m.paths.data);
        nr.paths.cache  = v.resolve_path(new_m.paths.cache);
        nr.paths.logs   = v.resolve_path(new_m.paths.logs);
        nr.paths.extra.clear();
        v.set_path("paths.config", nr.paths.config);
        v.set_path("paths.data", nr.paths.data);
        v.set_path("paths.cache", nr.paths.cache);
        v.set_path("paths.logs", nr.paths.logs);
        for (const auto& e : new_m.paths.extra) nr.paths.extra.emplace_back(v.resolve_path(e.path), e.category);
        if (!path_equals(nr.paths.config, r.paths.config) || !path_equals(nr.paths.data, r.paths.data))
            ev.log(LogLevel::Warn, "the new version uses other configuration/data folders: existing data is not moved");
    }
    nr.files.clear();
    nr.rebuilt         = false;   // the file list of this version is complete
    nr.payload         = {narrow(payload.filename().wstring()), payload_sha, fs::file_size(payload)};
    nr.manifest_sha256 = um.manifest.sha256;
    nr.engine_version  = um.engine_version.empty() ? std::string(kEngineVersion) : um.engine_version;
    nr.engine_protocol = std::max(um.engine_min_protocol, kProtocol);
    nr.signing = new_m.signing;
    nr.publisher_key = r.signing.mode == "ed25519" && new_m.signing.mode == "ed25519"
                           ? follow_key_rotations(um.key_rotations, r.app_id, r.publisher_key) : new_m.signing.publisher_key;
    if (r.signing.mode == "github" && nr.signing.mode != "github")
        ev.log(LogLevel::Info, "the updates of this installation are now verified with the publisher's signature");
    else if (nr.publisher_key != r.publisher_key) ev.log(LogLevel::Info, "the publisher's signing key changed (rotation): new key trusted");
    nr.updated_at      = utc_now_iso8601();

    const Variables     old_vars = detail::receipt_variables(old_m, r);
    const Variables     new_vars = detail::receipt_variables(new_m, nr);
    detail::HookContext hc       = detail::hook_context(nr, "update", ctx);

    // Prerequisites of the new version (a new runtime, a higher minimum version...).
    const PrereqOutcome prereqs =
        ensure_prerequisites(new_m, nr.options, nr.arch, {req.install_prereqs, req.install_optional_prereqs, req.prereqs_decided}, ctx, ev);
    nr.prerequisites = prereqs.records;

    detail::run_legacy(new_m, new_vars, hc, ctx, ev);
    detail::close_running_app(r, new_m.processes, ctx, ev);
    detail::run_hook("pre_update", old_m, old_vars, detail::hook_context(r, "update", ctx), r.install_dir, ev);

    Transaction tx(r.scope, r.app_id, "update");
    try {
        const fs::path previous = previous_version_dir(r.install_dir);
        const fs::path backup   = sibling(r.install_dir, L".cy-backup");
        tx.backup_and_remove(previous, backup);   // the older rollback point is replaced (restored on failure)

        // Extract the new version.
        const fs::path staging = sibling(r.install_dir, L".cy-staging");
        std::vector<std::string> errors;
        remove_tree(staging, errors);
        tx.undo_remove_tree(staging);
        ev.step("extract", StepStatus::Start, "Extracting " + new_m.app.name + " " + new_ver);
        const auto extracted = extract_archive(
            payload, staging,
            [&](uint64_t cur, uint64_t tot) {
                ev.progress("extract", cur, tot);
                return !ctx.cancel.cancelled();
            },
            [&](const std::string& p) { return detail::file_selected(new_m, p, nr.components); });
        ev.step("extract", StepStatus::Done);
        ctx.cancel.throw_if_cancelled();

        // Swap, file by file: the old version goes to <install_dir>.cy-previous.
        ev.step("apply", StepStatus::Start, "Installing " + new_m.app.name + " " + new_ver);
        std::set<fs::path> emptied;
        fs::create_directories(previous);
        tx.undo_remove_tree(previous);
        move_installation_files(r, r.install_dir, previous, old_m, new_m, tx, emptied);
        write_json_atomic(previous / L"_receipt.json", r.to_json());

        for (const auto& f : extracted) {
            const fs::path target = r.portable ? resolve_portable_path(path_from_utf8(f.path)) : r.install_dir / path_from_utf8(f.path);
            std::error_code ec;
            if (fs::exists(target, ec)) {
                if (is_mutable(old_m, new_m, f.path)) {   // keep the user's version
                    nr.files.push_back({f.path, f.sha256, f.size, detail::component_of(new_m, f.path)});
                    continue;
                }
                tx.backup_and_remove(target, backup);   // a file the user put there with the same name
            }
            fs::create_directories(target.parent_path());
            move_path(staging / path_from_utf8(f.path), target);
            tx.undo_delete_file(target);
            nr.files.push_back({f.path, f.sha256, f.size, detail::component_of(new_m, f.path)});
        }
        remove_tree(staging, errors);
        remove_emptied_dirs(emptied, r.install_dir);

        detail::copy_engine(engine_src, manifest_file, r.install_dir / kEngineFolder, tx);
        detail::create_option_folders(new_m, nr.options, nr, tx);
        ev.step("apply", StepStatus::Done);

        reintegrate(new_m, nr, old_r.integrations, tx, ctx, ev);
        detail::write_app_install_json(nr, tx);
        detail::save_receipt_tx(nr, tx);

        hc = detail::hook_context(nr, "update", ctx);
        detail::run_hook("post_update", new_m, new_vars, hc, nr.install_dir, ev);
        tx.commit();
    } catch (const Error& e) {
        ev.log(LogLevel::Error, e.what());
        ev.log(LogLevel::Info, "rolling back to " + old_ver);
        if (!tx.rollback(ev)) throw Error(ExitCode::RollbackFailed, std::string(e.what()) + " (rollback incomplete, run repair)");
        throw;
    } catch (const std::exception& e) {
        ev.log(LogLevel::Error, e.what());
        tx.rollback(ev);
        throw Error(ExitCode::Error, e.what());
    }

    // Cleanup: what was downloaded is not needed anymore, the old engine copy is deleted after exit.
    std::error_code ec;
    fs::remove(payload, ec);
    fs::remove(sibling(payload, L".verified"), ec);
    fs::remove(manifest_file, ec);
    if (!engine_zip.empty()) {
        fs::remove(engine_zip, ec);
        fs::remove(sibling(engine_zip, L".verified"), ec);
    }
    detail::schedule_leftover_backups(nr);

    // Startup confirmation: the new version must call `confirm`, or a rollback is offered.
    if (new_m.update.confirm_startup) {
        PendingConfirmation p;
        p.version          = new_ver;
        p.previous_version = old_ver;
        p.max_launches     = new_m.update.confirm_attempts;
        p.since            = nr.updated_at;
        save_pending_confirmation(nr.scope, nr.app_id, p);
    } else {
        clear_pending_confirmation(nr.scope, nr.app_id);
    }
    const bool relaunched = req.relaunch && relaunch_app(new_m, nr, old_ver, req.relaunch_args, ev);

    return {{"code", 0},
            {"status", "ok"},
            {"app_id", nr.app_id},
            {"version", new_ver},
            {"previous_version", old_ver},
            {"relaunched", relaunched},
            {"reboot_required", prereqs.reboot_required},
            {"message", nr.name + " updated from " + old_ver + " to " + new_ver}};
}

// Everything needed to install `repo` from its releases into an InstallRequest.
struct ReleaseDownload {
    fs::path    dir;
    fs::path    manifest;
    fs::path    payload;
    std::string sha256;
    std::string version;
};

ReleaseDownload download_release(const std::string& repo, const std::string& version, const std::string& channel,
                                 OperationContext& ctx, const fs::path& trusted_manifest, const fs::path& engine_dir)
{
    EventSink&      ev  = ctx.events;
    auto            src = make_release_source(repo);
    ReleaseDownload d;
    d.dir                 = create_unique_directory(fs::temp_directory_path(), L"cyinstall-release-");
    struct Guard {   // nothing is left in the temporary folder when the release cannot be used
        fs::path dir;
        bool     keep = false;
        ~Guard()
        {
            std::vector<std::string> errors;
            if (!keep) remove_tree(dir, errors);
        }
    } guard{d.dir};
    const std::string tag = version.empty() ? channel_tag(*src, channel, d.dir) : "v" + version;

    ev.step("resolve", StepStatus::Start, "Reading the release from " + src->describe());
    src->fetch(tag, "update.json", d.dir / L"update.json", {});

    src->fetch(tag, "cyinstaller.json", d.dir / L"cyinstaller.json", {});
    d.manifest  = d.dir / L"cyinstaller.json";
    auto loaded = load_manifest_file(d.manifest);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest in the release:\n" + loaded.error_summary());
    if (loaded.manifest->github != repo) throw Error(ExitCode::IntegrityFailed, "the release manifest does not belong to the requested repository");

    // The policy the release is verified with. An online setup carries the manifest it was built
    // with: its policy is the trusted one, as the receipt is for an update, and what is published
    // cannot replace it. Without it (install --repo), the manifest of the release is trusted on
    // first use.
    SigningConfig trusted = loaded.manifest->signing;
    if (!trusted_manifest.empty()) {
        const auto expected = load_manifest_file(trusted_manifest);
        if (!expected.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + expected.error_summary());
        if (expected.manifest->app.id != loaded.manifest->app.id || expected.manifest->github != repo)
            throw Error(ExitCode::IntegrityFailed, "the release is not the application this setup was built for");
        trusted = expected.manifest->signing;
    }
    fetch_release_proofs(*src, tag, d.dir, trusted);
    const UpdateManifest um = verify_release_metadata(d.dir / "update.json", trusted, loaded.manifest->app.id,
                                                      engine_dir.empty() ? current_executable().parent_path() : engine_dir);
    if (!iequals(sha256_file(d.manifest), um.manifest.sha256))
        throw Error(ExitCode::IntegrityFailed, "cyinstaller.json does not match update.json");
    if (!trusted_manifest.empty()) check_release_manifest_policy(trusted, *loaded.manifest, um, loaded.manifest->app.id);
    ev.step("resolve", StepStatus::Done);

    const std::string platform = os_name() + "-" + system_arch();
    const AssetRef*   payload  = um.asset(platform, "payload");
    if (!payload && system_arch() == "arm64") payload = um.asset(os_name() + "-x64", "payload");
    if (!payload) throw Error(ExitCode::InvalidArgs, "this release has no package for " + platform);
    d.payload = d.dir / widen(payload->file);
    ev.step("download", StepStatus::Start, "Downloading " + payload->file);
    src->fetch("v" + um.version.to_string(), payload->file, d.payload, progress_options("download", ctx, ev));
    ev.step("download", StepStatus::Done);
    d.sha256  = payload->sha256;
    d.version = um.version.to_string();
    guard.keep = true;   // the caller deletes it after the installation
    return d;
}

} // namespace

// --- install --repo -------------------------------------------------------------------------------

json run_install_from_release(const InstallRequest& req, OperationContext& ctx);   // used by run_install

json run_install_from_release(const InstallRequest& req, OperationContext& ctx)
{
    const std::string channel = req.channel.empty() ? "stable" : req.channel;
    ReleaseDownload   d       = download_release(req.repo, req.version, channel, ctx, req.trusted_manifest, req.engine_dir);
    InstallRequest    r       = req;
    r.repo                    = {};
    r.manifest_file           = d.manifest;
    r.payload                 = path_to_utf8(d.payload);
    r.payload_sha256          = d.sha256;
    r.version                 = d.version;
    r.channel                 = channel;
    struct Cleanup {
        fs::path dir;
        ~Cleanup()
        {
            std::vector<std::string> e;
            remove_tree(dir, e);
        }
    } cleanup{d.dir};
    return run_install(r, ctx);
}

// --- check ----------------------------------------------------------------------------------------

json run_check(const CheckRequest& req, OperationContext& ctx)
{
    auto found = find_installed(req.app_id, req.scope);
    if (!found) throw Error(ExitCode::NotInstalled, req.app_id + " is not installed");
    const Receipt& r  = *found;
    EventSink&     ev = ctx.events;
    ev.start("check", r.app_id);

    UpdateSettings    s       = load_update_settings(r.scope, r.app_id);
    const std::string channel = effective_channel(r, s, req.channel);
    const auto        m       = detail::load_installed_manifest(r);
    const int         hours   = m ? m->update.check_interval_hours : 24;

    if (req.auto_mode) {
        const bool too_soon = now_unix() - s.last_check < static_cast<int64_t>(hours) * 3600;
        if (!s.auto_check || too_soon) {
            if (auto c = cached_update(r, channel)) return check_result(r, c->um, s, channel, true, false);
            if (!s.auto_check)
                return {{"code", 0}, {"status", "disabled"}, {"app_id", r.app_id}, {"message", "automatic checks are disabled"}};
        }
    }

    auto src = make_release_source(r.github);
    try {
        Fetched f    = fetch_update(*src, r, channel, "", ev, &ctx.cancel);
        s.last_check = now_unix();
        save_update_settings(r.scope, r.app_id, s);
        return check_result(r, f.um, s, channel, false, false);
    } catch (const Error& e) {
        if (e.code() != ExitCode::NetworkError) throw;
        if (auto c = cached_update(r, channel)) {
            ev.log(LogLevel::Warn, std::string("offline: ") + e.what());
            return check_result(r, c->um, s, channel, true, true);
        }
        throw;
    }
}

// --- update ---------------------------------------------------------------------------------------

namespace {
json update_installation(const UpdateRequest& req, OperationContext& ctx);
}

void restart_after_failed_update(const UpdateRequest& request, EventSink& events) noexcept { relaunch_after_failure(request, events); }

json run_update(const UpdateRequest& req, OperationContext& ctx)
{
    try {
        json result = update_installation(req, ctx);
        // Nothing to install after all (already up to date): the application that quit for it starts again.
        if (req.relaunch && !req.download_only && result.value("status", "") == "up_to_date") {
            relaunch_after_failure(req, ctx.events);
            result["relaunched"] = true;
        }
        return result;
    } catch (const ElevationRequired&) {
        throw;   // the front end runs the same command again with administrator rights: nothing failed yet
    } catch (...) {
        // The application was told to quit for this update: it is not left closed because the update
        // failed (no network, a locked file, a refusal...). The version still installed starts again.
        if (req.relaunch && !req.download_only) relaunch_after_failure(req, ctx.events);
        throw;
    }
}

namespace {

json update_installation(const UpdateRequest& req, OperationContext& ctx)
{
    // Downloading only reads the installation: no administrator rights for a machine-wide one.
    detail::Opened o = detail::open_installation(req.app_id, req.scope, ctx.events, !req.download_only);
    Receipt&       r = o.receipt;
    if (!r.package_name.empty()) {
        validate_debian_installation(r);
        if (!req.debian_previous_key.empty()) r.publisher_key = req.debian_previous_key;
        // The release a native rollback goes back to is verified as it was when it was installed: one
        // from before this installation adopted signatures has none.
        if (req.debian_previous_mode == "github" && r.signing.mode != "github") {
            r.signing = SigningConfig{};
            r.signing.mode = "github";
            r.publisher_key.clear();
        }
    }

    // Without rights (machine-wide, download only), nothing is written into %ProgramData%: no lock,
    // no operation log, no recovery; the download goes to the per-user cache.
    const bool                          download_without_rights = r.scope == Scope::Machine && !has_admin_rights_for_machine();
    std::optional<OperationLock>        lock;
    std::optional<detail::OperationLog> oplog;
    if (!download_without_rights) {
        lock.emplace(r.scope, r.app_id, "update");
        oplog.emplace(ctx.events, detail::operation_log_path(r.scope, r.app_id, "update"));
    }
    EventSink& ev = oplog ? oplog->events() : ctx.events;
    ev.start("update", r.app_id);
    if (!download_without_rights) Transaction::recover(r.scope, r.app_id, ev);

    UpdateSettings    s       = load_update_settings(r.scope, r.app_id);
    const std::string channel = effective_channel(r, s, req.channel);
    auto              src     = make_release_source(r.github);

    // update.json: what --download-only prepared, or a fresh one.
    std::optional<Fetched> f;
    if (req.apply_only) f = cached_update(r, channel, req.version);
    if (f && !req.version.empty())
        if (const auto wanted = SemVer::parse(req.version); !wanted || f->um.version != *wanted) f.reset();
    if (f && f->um.version <= *SemVer::parse(r.version) && !req.reinstall && !req.allow_downgrade) f.reset();
    if (!f && !r.package_name.empty() && !req.version.empty() && req.apply_only)
        f = cached_debian_version(r, req.version);
    if (!f) f = fetch_update(*src, r, channel, req.version, ev, &ctx.cancel);
    const UpdateManifest& um = f->um;

    // An older version only on explicit request: --version <older> --allow-downgrade (docs/09 §3).
    const SemVer installed = *SemVer::parse(r.version);
    const bool   downgrade = req.allow_downgrade && !req.version.empty() && um.version < installed;
    if (um.version <= installed && !downgrade && !req.reinstall) {
        if (!req.version.empty() && um.version < installed)
            throw Error(ExitCode::InvalidArgs, "version " + um.version.to_string() + " is older than the installed " + r.version +
                                                   " (add --allow-downgrade to install it anyway)");
        return {{"code", 0}, {"status", "up_to_date"}, {"app_id", r.app_id}, {"version", r.version},
                {"message", r.name + " " + r.version + " is up to date"}};
    }
    if (downgrade) ev.log(LogLevel::Warn, "downgrading " + r.name + " from " + r.version + " to " + um.version.to_string());

    if (um.engine_min_protocol > kProtocol) {
        if (lock) lock->release();
        return delegate_to_release_engine(*src, r, um, req, ctx, ev);
    }

    const AssetRef* asset = um.asset(platform_of(r), !r.package_name.empty() ? "deb" : r.portable ? "portable_payload" : "payload");
    if (!asset) throw Error(ExitCode::InvalidArgs, "version " + um.version.to_string() + " has no package for " + platform_of(r));
    if (!r.package_name.empty()) {
        validate_debian_installation(r);
        prune_debian_cache(cache_dir(r), r, {r.version, r.previous_version, um.version.to_string()});
    }
    const fs::path payload = obtain_asset(*src, r, um, *asset, "download", ctx, ev);
    // Everything the installation needs is here before the application is asked to quit: a prepared
    // update ("ready") is applied without the network.
    obtain_manifest(*src, r, um);
    if (r.package_name.empty())
        if (const AssetRef* engine = um.asset(platform_of(r), "engine")) obtain_asset(*src, r, um, *engine, "download_engine", ctx, ev);

    if (!r.package_name.empty() && um.version.to_string() != r.version) {
        try { prepare_debian_previous(*src, r, ctx, ev); }
        catch (const Error& error) {
            if (error.code() == ExitCode::Cancelled) throw;
            ev.log(LogLevel::Warn, std::string("the previous Debian package is not cached; rollback may need GitHub: ") + error.what());
        }
    }

    if (req.download_only)
        return {{"code", static_cast<int>(ExitCode::UpdateReady)},
                {"status", "update_ready"},
                {"app_id", r.app_id},
                {"version", um.version.to_string()},
                {"message", r.name + " " + um.version.to_string() + " is downloaded and ready to install"}};

    if (req.wait_pid) {
        ev.step("wait", StepStatus::Start, "Waiting for the application to exit");
        if (!wait_for_process_exit(req.wait_pid, std::chrono::seconds(60)))
            ev.log(LogLevel::Warn, "the application did not exit within 60 s");
        ev.step("wait", StepStatus::Done);
    }

    json result;
    if (!r.package_name.empty()) {
        auto next = load_manifest_file(obtain_manifest(*src, r, um));
        if (!next.ok()) throw Error(ExitCode::InvalidManifest, next.error_summary());
        check_release_manifest_policy(installed_signing_policy(r), *next.manifest, um, r.app_id);
        if (r.signing.mode == "ed25519" && next.manifest->signing.publisher_key != follow_key_rotations(um.key_rotations, r.app_id, r.publisher_key))
            throw Error(ExitCode::IntegrityFailed, "the Debian manifest publisher key is not authorized by the signed rotation chain");
        result = apply_debian_package(r, *next.manifest, payload, asset->sha256, asset->size, um.version.to_string(),
                                      req.reinstall, req.relaunch, req.relaunch_args, ctx, ev);
        // Installed: only this version and the one a rollback goes back to stay cached, in the
        // protected cache and in the cache of the person who prepared the update.
        const std::string before = um.version.to_string() == r.version ? r.previous_version : r.version;
        for (const fs::path& cache : {cache_dir(r), user_cache_dir(r)}) prune_debian_cache(cache, r, {um.version.to_string(), before});
    } else result = apply_update(*src, o, um, *asset, payload, req, ctx, ev);
    if (oplog) result["log"] = path_to_utf8(oplog->path());
    return result;
}

} // namespace

// --- update from a local package ------------------------------------------------------------------

namespace {

// Serves the files of an extracted setup as if they were the assets of a release.
class PackageSource final : public ReleaseSource {
public:
    PackageSource(fs::path manifest, fs::path payload) : manifest_(std::move(manifest)), payload_(std::move(payload)) {}
    std::string describe() const override { return "local package " + path_to_utf8(payload_.parent_path()); }
    void fetch(const std::string&, const std::string& asset, const fs::path& destination, const DownloadOptions& opts) override
    {
        const fs::path& src = iequals(asset, "cyinstaller.json") ? manifest_ : payload_;
        if (!iequals(asset, "cyinstaller.json") && !iequals(widen(asset), payload_.filename().wstring()))
            throw Error(ExitCode::NetworkError, "the local package has no " + asset);
        std::error_code ec;
        if (!fs::equivalent(src, destination, ec)) {
            fs::create_directories(destination.parent_path());
            fs::copy_file(src, destination, fs::copy_options::overwrite_existing);
        }
        if (opts.progress) opts.progress(fs::file_size(destination), fs::file_size(destination));
    }
    std::vector<ReleaseInfo> list(const fs::path&) override { return {}; }

private:
    fs::path manifest_, payload_;
};

} // namespace

json run_update_from_package(const PackageUpdateRequest& req, OperationContext& ctx)
{
    if(portable_root())throw Error(ExitCode::InvalidArgs,"use the portable updater and its signed portable release assets");
    // The manifest of the package is read first: it stands in for the copy of the installation when
    // that one is lost, so that a setup can still update an installation it cannot describe.
    auto loaded = load_manifest_file(req.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
    if (loaded.manifest->app.id != req.app_id) throw Error(ExitCode::IntegrityFailed, "the package is for another application");
    detail::Opened o = detail::open_installation(req.app_id, req.scope, ctx.events, true, {}, &*loaded.manifest);
    Receipt&       r = o.receipt;
    if (!r.package_name.empty()) throw Error(ExitCode::InvalidArgs, "this installation belongs to a Debian package; use its signed GitHub .deb update or APT");
    if (detail::installation_folder_missing(r))
        throw Error(ExitCode::InvalidArgs, "the folder of " + r.name + " is gone: run its setup to install it again");

    const auto version = SemVer::parse(req.version);
    if (!version) throw Error(ExitCode::InvalidArgs, "invalid version \"" + req.version + "\"");
    const SemVer installed = *SemVer::parse(r.version);
    if (*version == installed || (*version < installed && !req.allow_downgrade))
        return {{"code", 0}, {"status", "up_to_date"}, {"app_id", r.app_id}, {"version", r.version},
                {"message", r.name + " " + r.version + " is already up to date"}};

    validate_signing_transition(installed_signing_policy(r), loaded.manifest->signing);

    UpdateManifest um;
    um.app_id   = r.app_id;
    um.version  = *version;
    um.manifest = {"cyinstaller.json", sha256_file(req.manifest_file), fs::file_size(req.manifest_file), 0};
    um.assets[platform_of(r)]["payload"] = {narrow(req.payload_file.filename().wstring()), sha256_file(req.payload_file),
                                            fs::file_size(req.payload_file), 0};

    OperationLock        lock(r.scope, r.app_id, "update");
    detail::OperationLog oplog(ctx.events, detail::operation_log_path(r.scope, r.app_id, "update"));
    EventSink&           ev = oplog.events();
    ev.start("update", r.app_id);
    Transaction::recover(r.scope, r.app_id, ev);

    // apply_update deletes the package it used from the cache: give it a copy.
    const fs::path payload = cache_dir(r) / req.payload_file.filename();
    fs::create_directories(payload.parent_path());
    fs::copy_file(req.payload_file, payload, fs::copy_options::overwrite_existing);

    PackageSource src(req.manifest_file, req.payload_file);
    UpdateRequest ureq;
    ureq.app_id                   = r.app_id;
    ureq.engine_dir               = req.engine_dir;
    ureq.install_prereqs          = req.install_prereqs;
    ureq.install_optional_prereqs = req.install_optional_prereqs;
    ureq.prereqs_decided          = req.prereqs_decided;
    json result                   = apply_update(src, o, um, um.assets[platform_of(r)]["payload"], payload, ureq, ctx, ev);
    result["log"]                 = path_to_utf8(oplog.path());
    return result;
}

// --- rollback -------------------------------------------------------------------------------------

json run_rollback(const RollbackRequest& req, OperationContext& ctx)
{
    detail::Opened o        = detail::open_installation(req.app_id, req.scope, ctx.events);
    Receipt&       r        = o.receipt;
    if (!r.package_name.empty()) {
        if (r.previous_version.empty()) throw Error(ExitCode::InvalidArgs, "no previous Debian package version is recorded");
        UpdateRequest update;
        const auto previous_receipt = app_state_dir(r.scope, r.app_id) / "previous-deb.json";
        if (fs::is_regular_file(previous_receipt)) {
            const auto previous = Receipt::from_json(read_json_file(previous_receipt));
            if (previous.version != r.previous_version || previous.package_name != r.package_name || previous.app_id != r.app_id)
                throw Error(ExitCode::IntegrityFailed, "the native rollback point does not match this installation");
            update.debian_previous_key = previous.publisher_key;
            update.debian_previous_mode = previous.signing.mode;
        }
        update.app_id = r.app_id; update.scope = r.scope; update.version = r.previous_version;
        update.allow_downgrade = true; update.apply_only = true;
        auto result = run_update(update, ctx);
        auto restored = find_installed(r.app_id, r.scope);
        if (restored) { restored->previous_version.clear(); save_receipt(*restored); }
        clear_pending_confirmation(r.scope, r.app_id);
        // The version left is not offered again at the next check, unless it is mandatory: the
        // rollback is done either way, a refused "skip" must not turn it into an error.
        try {
            run_skip(r.app_id, r.scope, r.version);
        } catch (const std::exception& e) {
            ctx.events.log(LogLevel::Debug, std::string("version not marked as skipped: ") + e.what());
        }
        result["status"] = "rolled_back";
        return result;
    }
    const fs::path previous = previous_version_dir(r.install_dir);
    std::error_code ec;
    if (!fs::exists(previous / L"_receipt.json", ec))
        throw Error(ExitCode::InvalidArgs, "no previous version of " + r.name + " is kept: nothing to roll back to");

    Receipt prev = Receipt::from_json(read_json_file(previous / L"_receipt.json"));
    auto    pm   = load_manifest_file(previous / kEngineFolder / L"cyinstaller.json");
    if (!pm.ok()) throw Error(ExitCode::InvalidManifest, "the manifest of the previous version is missing");
    if(prev.portable)apply_portable_policy(*pm.manifest);
    const Manifest& prev_m = *pm.manifest;

    OperationLock        lock(r.scope, r.app_id, "rollback");
    detail::OperationLog oplog(ctx.events, detail::operation_log_path(r.scope, r.app_id, "rollback"));
    EventSink&           ev = oplog.events();
    ev.start("rollback", r.app_id);
    Transaction::recover(r.scope, r.app_id, ev);
    detail::close_running_app(r, o.manifest.processes, ctx, ev);

    const std::string current = r.version;
    Transaction       tx(r.scope, r.app_id, "rollback");
    try {
        ev.step("apply", StepStatus::Start, "Restoring " + prev.name + " " + prev.version);
        const fs::path     discarded = sibling(r.install_dir, L".cy-rollback");
        std::vector<std::string> errors;
        remove_tree(discarded, errors);
        std::set<fs::path> emptied;
        move_installation_files(r, r.install_dir, discarded, o.manifest, prev_m, tx, emptied);
        std::set<fs::path> unused;
        move_installation_files(prev, previous, r.install_dir, o.manifest, prev_m, tx, unused);
        remove_emptied_dirs(emptied, r.install_dir);
        ev.step("apply", StepStatus::Done);

        prev.updated_at       = utc_now_iso8601();
        prev.previous_version = {};
        reintegrate(prev_m, prev, r.integrations, tx, ctx, ev);
        detail::write_app_install_json(prev, tx);
        detail::save_receipt_tx(prev, tx);
        tx.commit();
    } catch (const Error& e) {
        ev.log(LogLevel::Error, e.what());
        if (!tx.rollback(ev)) throw Error(ExitCode::RollbackFailed, std::string(e.what()) + " (rollback incomplete, run repair)");
        throw;
    }

    // The previous version is now the installed one: its folder and the discarded files go away.
    std::vector<std::string> errors;
    remove_tree(previous, errors);
    remove_tree(sibling(r.install_dir, L".cy-rollback"), errors);
    std::vector<DelayedDelete> later;
    for (const fs::path& p : {previous, sibling(r.install_dir, L".cy-rollback")})
        if (fs::exists(p, ec)) later.push_back({p, true});
    schedule_delayed_delete(later);
    detail::schedule_leftover_backups(prev);
    clear_pending_confirmation(prev.scope, prev.app_id);

    // The version the person went back from is not offered again at the next check (it stays
    // available on request: `update`, or the "skipped versions" setting cleared), unless it is mandatory.
    bool skipped = false;
    try {
        bool mandatory = false;
        if (const auto c = cached_update(prev); c && c->um.version.to_string() == current)
            mandatory = evaluate_update(c->um, *SemVer::parse(prev.version)).mandatory;
        if (!mandatory) {
            UpdateSettings s = load_update_settings(prev.scope, prev.app_id);
            if (std::find(s.skipped_versions.begin(), s.skipped_versions.end(), current) == s.skipped_versions.end())
                s.skipped_versions.push_back(current);
            save_update_settings(prev.scope, prev.app_id, s);
            skipped = true;
        }
    } catch (const std::exception& e) {
        ev.log(LogLevel::Debug, std::string("version not marked as skipped: ") + e.what());
    }

    return {{"code", 0},
            {"status", "ok"},
            {"app_id", r.app_id},
            {"version", prev.version},
            {"previous_version", current},
            {"skipped_version", skipped ? json(current) : json()},
            {"log", path_to_utf8(oplog.path())},
            {"message", r.name + " rolled back from " + current + " to " + prev.version}};
}

// --- startup / confirm ----------------------------------------------------------------------------

json run_startup(const std::string& app_id, std::optional<Scope> scope, bool count)
{
    auto r = find_installed(app_id, scope);
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    json base = {{"app_id", r->app_id}, {"version", r->version}};

    auto p = load_pending_confirmation(r->scope, r->app_id);
    std::error_code ec;
    const bool can_roll_back = !r->package_name.empty() ? !r->previous_version.empty() : fs::exists(previous_version_dir(r->install_dir) / L"_receipt.json", ec);
    if (!p || p->version != r->version || !can_roll_back) {
        if (p) clear_pending_confirmation(r->scope, r->app_id);   // stale: another version, or nothing to go back to
        base.update({{"code", 0}, {"status", "ok"}, {"message", r->name + " " + r->version + ": nothing to confirm"}});
        return base;
    }
    if (count) {
        ++p->launches;
        save_pending_confirmation(r->scope, r->app_id, *p);
    }
    base.update({{"previous_version", p->previous_version}, {"launches", p->launches}, {"max_launches", p->max_launches}});
    if (p->launches > p->max_launches) {
        base.update({{"code", static_cast<int>(ExitCode::RollbackSuggested)},
                     {"status", "rollback_suggested"},
                     {"message", r->name + " " + r->version + " was started " + std::to_string(p->launches - 1) +
                                     " times without confirming it works: going back to " + p->previous_version +
                                     " is suggested"}});
        return base;
    }
    base.update({{"code", 0},
                 {"status", "pending"},
                 {"message", r->name + " " + r->version + " has not confirmed its startup yet (launch " +
                                 std::to_string(p->launches) + " of " + std::to_string(p->max_launches) + ")"}});
    return base;
}

json run_confirm(const std::string& app_id, std::optional<Scope> scope)
{
    auto r = find_installed(app_id, scope);
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    const auto p = load_pending_confirmation(r->scope, r->app_id);
    clear_pending_confirmation(r->scope, r->app_id);
    const bool was_pending = p && p->version == r->version;
    return {{"code", 0},
            {"status", was_pending ? "confirmed" : "ok"},
            {"app_id", r->app_id},
            {"version", r->version},
            {"message", r->name + " " + r->version + (was_pending ? " confirmed" : ": nothing to confirm")}};
}

// --- skip / config --------------------------------------------------------------------------------

json run_skip(const std::string& app_id, std::optional<Scope> scope, const std::string& version)
{
    auto r = find_installed(app_id, scope);
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    const auto v = SemVer::parse(version);
    if (!v) throw Error(ExitCode::InvalidArgs, "invalid version \"" + version + "\"");
    if (auto c = cached_update(*r); c && c->um.version == *v && evaluate_update(c->um, *SemVer::parse(r->version)).mandatory)
        throw Error(ExitCode::InvalidArgs, "version " + version + " is mandatory and cannot be skipped");

    UpdateSettings s = load_update_settings(r->scope, r->app_id);
    if (std::find(s.skipped_versions.begin(), s.skipped_versions.end(), v->to_string()) == s.skipped_versions.end())
        s.skipped_versions.push_back(v->to_string());
    save_update_settings(r->scope, r->app_id, s);
    return {{"code", 0}, {"status", "ok"}, {"app_id", r->app_id}, {"skipped_versions", s.skipped_versions},
            {"message", "version " + v->to_string() + " will not be offered anymore"}};
}

json run_config(const std::string& app_id, std::optional<Scope> scope, const std::string& key,
                const std::optional<std::string>& value)
{
    auto r = find_installed(app_id, scope);
    if (!r) throw Error(ExitCode::NotInstalled, app_id + " is not installed");
    UpdateSettings s = load_update_settings(r->scope, r->app_id);
    const auto     m = detail::load_installed_manifest(*r);

    const auto as_bool = [&](const std::string& v) {
        if (v == "true") return true;
        if (v == "false") return false;
        throw Error(ExitCode::InvalidArgs, key + " expects true or false");
    };
    if (value) {
        if (key == "channel") {
            const auto& allowed = m ? m->update.channels : std::vector<std::string>{"stable"};
            if (std::find(allowed.begin(), allowed.end(), *value) == allowed.end())
                throw Error(ExitCode::InvalidArgs, "channel \"" + *value + "\" is not offered by this application");
            s.channel = *value;
        } else if (key == "auto_check") {
            s.auto_check = as_bool(*value);
        } else if (key == "auto_download") {
            s.auto_download = as_bool(*value);
        } else if (key == "skipped_versions") {
            if (!value->empty()) throw Error(ExitCode::InvalidArgs, "skipped_versions can only be cleared (empty value)");
            s.skipped_versions.clear();
        } else {
            throw Error(ExitCode::InvalidArgs, "unknown setting \"" + key + "\" (channel, auto_check, auto_download, skipped_versions)");
        }
        save_update_settings(r->scope, r->app_id, s);
    }

    json all = {{"channel", s.channel.empty() ? r->channel : s.channel},
                {"auto_check", s.auto_check},
                {"auto_download", s.auto_download.value_or(m ? m->update.auto_download : true)},
                {"skipped_versions", s.skipped_versions}};
    if (!all.contains(key)) throw Error(ExitCode::InvalidArgs, "unknown setting \"" + key + "\"");
    return {{"code", 0}, {"status", "ok"}, {"app_id", r->app_id}, {"key", key}, {"value", all[key]},
            {"message", key + " = " + (all[key].is_string() ? all[key].get<std::string>() : all[key].dump())}};
}

} // namespace cyi
