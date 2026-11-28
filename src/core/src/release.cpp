#include "cyi/security.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/release.hpp"
#include "cyi/debian.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/manifest.hpp"
#include "cyi/platform.hpp"
#include "cyi/setup_package.hpp"
#include "cyi/sha256.hpp"
#include "cyi/signing.hpp"
#include "cyi/text.hpp"
#include "cyi/update.hpp"
#include "cyi/version.hpp"
#include "cyi/portable.hpp"
#include "cyi/options.hpp"
#include "cyi/state.hpp"
#include "cyi/operations.hpp"
#include "op_common.hpp"

#include <algorithm>
#include <fstream>

namespace cyi {

using json = nlohmann::json;

namespace {

// Runs the Authenticode command on an executable ("{file}" is replaced by its quoted path).
void sign_exe(const std::string& command, const fs::path& exe, EventSink& ev)
{
    if (command.empty()) return;
    std::string cmd = command;
    const std::string quoted = "\"" + narrow(exe.wstring()) + "\"";
    for (size_t pos; (pos = cmd.find("{file}")) != std::string::npos;) cmd.replace(pos, 6, quoted);
    RunOptions opts;
    opts.timeout   = std::chrono::seconds(300);
    opts.on_output = [&](const std::string& l) { ev.log(LogLevel::Debug, "  [sign] " + l); };
    const auto [shell, args] = shell_command(widen(cmd));
    const RunResult r        = run_captured(shell, args, opts);
    if (r.timed_out || r.exit_code != 0)
        throw Error(ExitCode::Error, "the signing command failed for " + path_to_utf8(exe.filename()) + " (exit code " +
                                         std::to_string(r.exit_code) + ")");
    ev.log(LogLevel::Info, "signed " + path_to_utf8(exe.filename()));
}

void build_portable(const ReleaseRequest& req, const Manifest& original, const fs::path& work, EventSink& ev) {
    const bool enabled=req.platform.starts_with("win-")?original.portable.windows:original.portable.linux_enabled;
    if(!enabled)return;
    Manifest m=original;apply_portable_policy(m);
    const auto* section=m.section(req.platform.starts_with("win-")?"win":"linux");
    const auto source=req.portable_app_dir.empty()?req.app_dir:req.portable_app_dir;
    if(!section||!fs::is_regular_file(source/path_from_utf8(section->main_executable)))
        throw Error(ExitCode::InvalidArgs,"the portable-ready application folder has no main executable");
    const auto launcher=exe_name("CyInstallerUpdate");
    if(fs::exists(source/kEngineFolder)||fs::exists(source/L"_hooks")||fs::exists(source/path_from_utf8(launcher)))
        throw Error(ExitCode::InvalidArgs,"portable input contains reserved engine/updater paths");
    ev.step("portable",StepStatus::Start,"Building the autonomous portable application");
    Receipt receipt;
    receipt.portable=true;receipt.app_id=m.app.id;receipt.name=m.app.name;receipt.file_name=m.app.file_name;receipt.publisher=m.app.publisher;
    receipt.version=req.version;receipt.github=m.github;receipt.arch=req.platform.substr(req.platform.find('-')+1);
    receipt.install_dir=fs::absolute(work/L"portable");receipt.scope=Scope::User;receipt.channel=m.update.default_channel;
    receipt.engine_version=kEngineVersion;receipt.engine_protocol=kProtocol;receipt.publisher_key=m.signing.publisher_key;receipt.signing=m.signing;
    receipt.installed_at=utc_now_iso8601();receipt.manifest_sha256=sha256_file(req.manifest_file);
    receipt.paths.config=receipt.install_dir/path_from_utf8(m.portable.config);receipt.paths.data=receipt.install_dir/path_from_utf8(m.portable.data);
    receipt.paths.cache=receipt.install_dir/path_from_utf8(m.portable.cache);receipt.paths.logs=receipt.install_dir/path_from_utf8(m.portable.logs);
    for(const auto& component:m.components)receipt.components.push_back(component.id);
    auto variables=detail::receipt_variables(m,receipt);receipt.options=default_option_values(m,variables);
    const auto portable_payload=req.out_dir/path_from_utf8(m.app.file_name+"-"+req.version+"-"+req.platform+"-portable-payload.zip");
    auto entries=directory_entries(source);
    entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const auto& e){return !detail::file_selected(m,e.first,receipt.components);}),entries.end());
    entries.emplace_back(launcher,work/L"engine"/exe_name("cyinstall-ui"));
    std::set<std::string> executable={section->main_executable,launcher};
    create_archive(portable_payload,entries,executable);
    for(const auto& [name,file]:entries) {
        const auto destination=receipt.install_dir/path_from_utf8(name);fs::create_directories(destination.parent_path());fs::copy_file(file,destination);
        receipt.files.push_back({name,sha256_file(file),fs::file_size(file),detail::component_of(m,name)});
    }
    receipt.payload={path_to_utf8(portable_payload.filename()),sha256_file(portable_payload),fs::file_size(portable_payload)};
    const auto engine=receipt.install_dir/kEngineFolder;fs::create_directories(engine/L"state");
    for(const auto& [name,file]:directory_entries(work/L"engine")) {
        fs::copy_file(file,engine/path_from_utf8(name));
        if (name == exe_name("cosign")) executable.insert("_cyinstall/"+name);
    }
    fs::copy_file(req.manifest_file,engine/L"cyinstaller.json");
    write_json_atomic(engine/L"portable.json",{{"portable_format",1},{"app_id",m.app.id}});
    write_json_atomic(engine/L"state"/L"receipt.json",receipt.to_json());
    write_json_atomic(engine/L"app-install.json",detail::app_install_json(receipt));
    executable.insert("_cyinstall/"+exe_name("cyinstall"));executable.insert("_cyinstall/"+exe_name("cyinstall-ui"));
    create_archive(req.out_dir/path_from_utf8(m.app.file_name+"-"+req.version+"-"+req.platform+"-portable.zip"),directory_entries(receipt.install_dir),executable);
    ev.step("portable",StepStatus::Done);
}

} // namespace

UpdateManifest inspect_prepared_release(const fs::path& directory)
{
    const auto dir = fs::absolute(directory);
    const auto loaded = load_manifest_file(dir / "cyinstaller.json");
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "the prepared application manifest is invalid");
    const auto& m = *loaded.manifest;
    const auto update = UpdateManifest::parse(read_json_file(dir / "update.json"));
    if (update.app_id != m.app.id || !update.has_signing_policy ||
        signing_policy_json(update.signing) != signing_policy_json(m.signing))
        throw Error(ExitCode::IntegrityFailed, "prepared metadata and application trust policy disagree");
    if (update.manifest.file != "cyinstaller.json") throw Error(ExitCode::IntegrityFailed, "the prepared manifest must be cyinstaller.json");
    if (m.signing.mode == "root") {
        const auto root = verify_root_policy(read_json_file(dir / "cyinstaller-trust.json"), m.app.id, m.signing.root_key);
        if (std::find(root["keys"].begin(), root["keys"].end(), m.signing.publisher_key) == root["keys"].end())
            throw Error(ExitCode::IntegrityFailed, "the prepared release key is not authorized by the root");
    }
    const auto check = [&](const AssetRef& asset) {
        const auto file = dir / path_from_utf8(asset.file);
        if (!path_is_within(fs::weakly_canonical(file), fs::weakly_canonical(dir)) || !fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) != asset.size || !iequals(sha256_file(file), asset.sha256))
            throw Error(ExitCode::IntegrityFailed, "prepared release asset changed: " + asset.file);
    };
    check(update.manifest);
    for (const auto& [platform, kinds] : update.assets) for (const auto& [kind, asset] : kinds) check(asset);
    return update;
}

json finalize_release(const fs::path& directory, const SigningSession& session, const fs::path& verifier_dir)
{
    const auto dir = fs::absolute(directory);
    const auto update = inspect_prepared_release(dir);
    const auto loaded = load_manifest_file(dir / "cyinstaller.json");
    const auto& m = *loaded.manifest;
    const auto staged = create_unique_directory(fs::temp_directory_path(), L"cyinstall-sign-");
    struct Cleanup { fs::path path; ~Cleanup() { std::vector<std::string> errors; remove_tree(path, errors); } } cleanup{staged};
    auto signer = session;
    if (m.signing.mode == "root" && signer.root_policy.empty()) signer.root_policy = dir / "cyinstaller-trust.json";
    stage_security_resources(m.signing, verifier_dir, signer, staged);
    sign_release_metadata(dir / "update.json", m, signer, staged);
    std::error_code ec;
    fs::remove(dir / "CYINSTALLER-SIGNING-PENDING.json", ec);
    std::string sums;
    for (const auto& [name, file] : directory_entries(dir)) if (name != "SHA256SUMS.txt") sums += sha256_file(file) + "  " + name + "\n";
    write_text_atomic(dir / "SHA256SUMS.txt", sums);
    return {{"code", 0}, {"status", "ok"}, {"app_id", m.app.id}, {"mode", m.signing.mode}, {"version", update.version.to_string()},
            {"out_dir", path_to_utf8(dir)}, {"message", "prepared release signing completed"}};
}

json build_release(const ReleaseRequest& request, EventSink& ev)
{
    ReleaseRequest req = request;
    if (req.platform.empty()) req.platform = os_name() + "-" + system_arch();
    // --- Checks first: nothing is written if the release would be wrong --------------------------
    const auto loaded = load_manifest_file(req.manifest_file);
    if (!loaded.ok()) throw Error(ExitCode::InvalidManifest, "invalid manifest:\n" + loaded.error_summary());
    const Manifest& m = *loaded.manifest;

    const auto version = SemVer::parse(req.version);
    if (!version) throw Error(ExitCode::InvalidArgs, "invalid version \"" + req.version + "\" (expected x.y.z)");
    const std::string v = version->to_string();
    // "win-x64" -> platforms.windows, "linux-x64" -> platforms.linux.
    const size_t           dash    = req.platform.find('-');
    const std::string      os      = req.platform.substr(0, dash);
    const PlatformSection* section = dash == std::string::npos ? nullptr : m.section(os);
    if (!section || std::find(section->archs.begin(), section->archs.end(), req.platform.substr(dash + 1)) == section->archs.end())
        throw Error(ExitCode::InvalidArgs, "platform " + req.platform + " is not declared in the platforms of the manifest");

    if (req.signing_session.secret_key.empty()) req.signing_session.secret_key = req.secret_key;
    if (!req.defer_signing && (m.signing.mode == "ed25519" || m.signing.mode == "root")) {
        if (req.signing_session.secret_key.empty()) throw Error(ExitCode::InvalidArgs, "no signing key (CYINSTALLER_SIGNING_KEY)");
        if (public_key_of(req.signing_session.secret_key) != m.signing.publisher_key)
            throw Error(ExitCode::IntegrityFailed, "the signing key does not match signing.publisher_key of the manifest");
    }
    if (!req.defer_signing && m.signing.mode == "sigstore" && !req.signing_session.allow_identity_login)
        throw Error(ExitCode::InvalidArgs, "explicitly allow Sigstore identity login and public transparency logging");
    if (!req.defer_signing && m.signing.mode == "cosign" && req.signing_session.cosign_key.empty())
        throw Error(ExitCode::InvalidArgs, "select an encrypted cosign private key or a KMS key reference for this session");
    const auto security_source = [&](const std::string& name) -> fs::path {
        if (name == exe_name("cosign") && !req.signing_session.cosign_exe.empty()) return req.signing_session.cosign_exe;
        if (name == "cyinstaller-trust.json" && !req.signing_session.root_policy.empty()) return req.signing_session.root_policy;
        if (name == "sigstore-trusted-root.json" && !req.signing_session.trusted_root.empty()) return req.signing_session.trusted_root;
        if (name == "cosign-LICENSE.txt" && !fs::is_regular_file(req.engine_dir / name)) return req.engine_dir / "licenses" / name;
        if (name == "sigstore-trusted-root.json" && !req.signing_session.cosign_exe.empty())
            return req.signing_session.cosign_exe.parent_path() / name;
        return req.engine_dir / name;
    };

    std::error_code ec;
    if (!fs::is_directory(req.app_dir, ec)) throw Error(ExitCode::InvalidArgs, "application folder not found: " + path_to_utf8(req.app_dir));
    if (!fs::is_regular_file(req.app_dir / path_from_utf8(section->main_executable), ec))
        throw Error(ExitCode::InvalidArgs, section->main_executable + " is not in " + path_to_utf8(req.app_dir));
    for (const char* reserved : {"_cyinstall", "_hooks"})
        if (fs::exists(req.app_dir / reserved, ec))
            throw Error(ExitCode::InvalidArgs, "the application folder must not contain " + std::string(reserved) + "/ (reserved)");
    // The engine shipped is the one running this command: it must be built for the target system.
    if (os != os_name())
        throw Error(ExitCode::InvalidArgs, "a " + req.platform + " release must be built on " + (os == "win" ? "Windows" : "Linux"));
    std::vector<std::string> engine_files = {exe_name("cyinstall")};
    if (fs::is_regular_file(req.engine_dir / exe_name("cyinstall-ui"), ec) || os_name() == "win")
        engine_files.push_back(exe_name("cyinstall-ui"));   // no interface on Linux yet
    for (const auto& name : security_engine_files(m.signing)) engine_files.push_back(name);
    for (const auto& name : engine_files)
        if (!fs::is_regular_file(security_source(name), ec))
            throw Error(ExitCode::InvalidArgs, "engine not found: " + path_to_utf8(req.engine_dir / name));
    if (needs_cosign(m.signing)) validate_cosign(security_source(exe_name("cosign")));
    if (m.signing.mode == "sigstore") validate_sigstore_trusted_root(security_source("sigstore-trusted-root.json"));
    if (m.signing.mode == "root") {
        const auto body = verify_root_policy(read_json_file(security_source("cyinstaller-trust.json")), m.app.id, m.signing.root_key);
        if (std::find(body["keys"].begin(), body["keys"].end(), m.signing.publisher_key) == body["keys"].end())
            throw Error(ExitCode::IntegrityFailed, "the prepared release key is not authorized by the root");
    }
    if (m.signing.mode == "cosign" && !req.signing_session.cosign_key.empty()) {
        const auto key = path_from_utf8(req.signing_session.cosign_key);
        std::error_code key_error;
        if (fs::is_regular_file(key, key_error)) for (const auto& input : {req.app_dir, req.portable_app_dir, req.out_dir, req.manifest_file.parent_path()})
            if (!input.empty() && path_is_within(fs::weakly_canonical(key), fs::weakly_canonical(input)))
                throw Error(ExitCode::InvalidArgs, "a cosign private key must be outside the application, manifest and output folders");
    }
    const std::string setup_ext = os_name() == "win" ? ".exe" : ".run";
    if (os == "linux" && !m.linux_packages.run && !m.linux_packages.deb.enabled && !m.portable.linux_enabled)
        throw Error(ExitCode::InvalidArgs, "select a Linux .run, .deb or portable output");
    if (os == "linux" && m.linux_packages.deb.enabled && find_in_path("dpkg-deb").empty())
        throw Error(ExitCode::InvalidArgs, "Debian output requires dpkg-deb (the dpkg package)");

    if (!req.previous_update.empty() && fs::exists(req.previous_update, ec)) {
        const UpdateManifest prev = UpdateManifest::parse(read_json_file(req.previous_update));
        if (prev.app_id != m.app.id)
            throw Error(ExitCode::InvalidManifest, "app.id changed (" + prev.app_id + " -> " + m.app.id + "): it must never change");
        if (!(*version > prev.version))
            throw Error(ExitCode::InvalidArgs, "version " + v + " is not greater than the published " + prev.version.to_string());
    }
    const std::vector<KeyRotation> key_rotations = release_key_rotations(m, req.previous_update, req.rotate_from_secret);

    // The CHANGELOG must describe this version (checked again by update.json).
    std::string notes;
    {
        std::ifstream cl(req.changelog_file, std::ios::binary);
        if (!cl) throw Error(ExitCode::InvalidArgs, "cannot read " + path_to_utf8(req.changelog_file));
        const auto entries = parse_changelog({std::istreambuf_iterator<char>(cl), std::istreambuf_iterator<char>()});
        const auto it = std::find_if(entries.begin(), entries.end(), [&](const ChangelogEntry& e) { return e.version == v; });
        if (it == entries.end()) throw Error(ExitCode::InvalidManifest, "CHANGELOG has no section for version " + v);
        notes = it->notes;
    }

    if (fs::exists(req.out_dir, ec) && !is_directory_empty(req.out_dir))
        throw Error(ExitCode::InvalidArgs, "the output folder is not empty: " + path_to_utf8(req.out_dir));
    fs::create_directories(req.out_dir);
    const fs::path work = req.out_dir.parent_path() / (req.out_dir.filename().wstring() + L".work");
    std::vector<std::string> errors;
    remove_tree(work, errors);
    fs::create_directories(work / L"engine");

    try {
        // --- Engine: the copies shipped in this release (signed if a certificate is available) -----
        ev.step("engine", StepStatus::Start, "Preparing the engine");
        for (const auto& name : engine_files) {
            fs::copy_file(security_source(name), work / L"engine" / name, fs::copy_options::overwrite_existing);
            if (fs::path(name).extension() == ".exe" && name != exe_name("cosign")) sign_exe(req.sign_command, work / L"engine" / name, ev);
        }
        const fs::path engine_zip = req.out_dir / widen("cyinstall-" + req.platform + ".zip");
        validate_security_resources(m.signing, work / "engine");
        if (m.signing.mode == "root") {
            const auto policy = read_json_file(work / "engine/cyinstaller-trust.json");
            (void)verify_root_policy(policy, m.app.id, m.signing.root_key);
            write_json_atomic(req.out_dir / "cyinstaller-trust.json", policy);
        }
        create_archive(engine_zip, directory_entries(work / L"engine"), {exe_name("cyinstall"), exe_name("cyinstall-ui"), exe_name("cosign")});
        ev.step("engine", StepStatus::Done);

        // --- Payload ----------------------------------------------------------------------------
        ev.step("payload", StepStatus::Start, "Building the package");
        auto entries = directory_entries(req.app_dir);
        const fs::path hooks = req.hooks_dir.empty() ? req.manifest_file.parent_path() / L"hooks" : req.hooks_dir;
        if (fs::is_directory(hooks, ec))
            for (auto& [name, src] : directory_entries(hooks)) entries.emplace_back("_hooks/" + name, src);
        const fs::path payload = req.out_dir / widen(m.app.file_name + "-" + v + "-" + req.platform + ".zip");
        create_archive(payload, entries, {section->main_executable});
        ev.step("payload", StepStatus::Done);

        fs::copy_file(req.manifest_file, req.out_dir / L"cyinstaller.json", fs::copy_options::overwrite_existing);

        // --- Setups -----------------------------------------------------------------------------
        if (os != "linux" || m.linux_packages.run) {
        ev.step("setup", StepStatus::Start, "Building the setups");
        PackRequest pack;
        pack.manifest_file = req.manifest_file;
        pack.payload_file  = payload;
        pack.version       = v;
        pack.ui_exe        = std::find(engine_files.begin(), engine_files.end(), exe_name("cyinstall-ui")) != engine_files.end()
                                 ? work / L"engine" / exe_name("cyinstall-ui") : fs::path();
        pack.cli_exe       = work / L"engine" / exe_name("cyinstall");
        pack.out_file      = req.out_dir / widen(m.app.file_name + "-" + v + "-" + req.platform + "-setup" + setup_ext);
        pack_setup(pack);
        sign_exe(req.sign_command, pack.out_file, ev);
        if (req.websetup) {
            pack.online       = true;
            pack.payload_file = fs::path();
            pack.out_file     = req.out_dir / widen(m.app.file_name + "-" + req.platform + "-websetup" + setup_ext);
            pack_setup(pack);
            sign_exe(req.sign_command, pack.out_file, ev);
        }
        ev.step("setup", StepStatus::Done);
        }
        if (os == "linux" && m.linux_packages.deb.enabled)
            build_debian_package(m, req.manifest_file, payload, work / "engine", v, req.platform.substr(dash + 1),
                                 work, req.out_dir / path_from_utf8(debian_asset_name(m, v, req.platform)), ev);

        build_portable(req,m,work,ev);

        // --- update.json, its signature, the sums ----------------------------------------------
        ev.step("update_json", StepStatus::Start, "Writing and signing update.json");
        ReleaseManifestInput in;
        in.manifest_file  = req.manifest_file;
        in.changelog_file = req.changelog_file;
        in.assets_dir     = req.out_dir;
        in.version        = v;
        in.history        = req.history;
        in.key_rotations  = key_rotations;
        write_json_atomic(req.out_dir / L"update.json", build_update_json(in));
        if (req.defer_signing) write_json_atomic(req.out_dir / "CYINSTALLER-SIGNING-PENDING.json", {{"mode", m.signing.mode}, {"app_id", m.app.id}});
        else sign_release_metadata(req.out_dir / "update.json", m, req.signing_session, work / "engine");
        ev.step("update_json", StepStatus::Done);
    } catch (...) {
        remove_tree(work, errors);
        throw;
    }
    remove_tree(work, errors);

    std::string sums;
    json        files = json::array();
    for (const auto& [name, file] : directory_entries(req.out_dir)) {
        const std::string sha = sha256_file(file);
        sums += sha + "  " + name + "\n";
        files.push_back({{"file", name}, {"size", fs::file_size(file)}, {"sha256", sha}});
    }
    write_text_atomic(req.out_dir / L"SHA256SUMS.txt", sums);
    if (!req.notes_file.empty()) write_text_atomic(req.notes_file, notes + "\n");

    return {{"app_id", m.app.id},
            {"version", v},
            {"tag", "v" + v},
            {"prerelease", version->is_prerelease()},
            {"out_dir", path_to_utf8(req.out_dir)},
            {"files", files},
            {"signed_executables", !req.sign_command.empty()},
            {"key_rotations", key_rotations.size()}, {"signing_mode", m.signing.mode}, {"signing_pending", req.defer_signing}};
}

} // namespace cyi
