#include "cyi/security.hpp"
#include "cyi/debian.hpp"

#include "cyi/archive.hpp"
#include "cyi/error.hpp"
#include "cyi/fs_util.hpp"
#include "cyi/fs_safety.hpp"
#include "cyi/operations.hpp"
#include "cyi/options.hpp"
#include "cyi/platform.hpp"
#include "cyi/sha256.hpp"
#include "cyi/signing.hpp"
#include "cyi/text.hpp"
#include "cyi/update.hpp"
#include "cyi/version.hpp"
#include "op_common.hpp"

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <sstream>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace cyi {
namespace {

[[noreturn]] void unavailable() { throw Error(ExitCode::InvalidArgs, "Debian packages require Linux with dpkg-deb and APT"); }

std::string shell_quote(const std::string& value) {
    std::string out = "'";
    for (char c : value) out += c == '\'' ? "'\\''" : std::string(1, c);
    return out + "'";
}

std::wstring arguments(const std::vector<std::string>& values) {
    std::wstring out;
    for (const auto& value : values) {
        if (!out.empty()) out += L" ";
        out += quote_argument(widen(value));
    }
    return out;
}

std::string tool(const std::string& name, const std::vector<std::string>& args, EventSink* events = nullptr) {
    fs::path executable = find_in_path(name);
#ifndef _WIN32
    if (geteuid() == 0) executable = fs::path("/usr/bin") / name;
#endif
    if (executable.empty()) throw Error(ExitCode::InvalidArgs, name + " is required for Debian packages");
    std::string output;
    RunOptions opts;
    opts.timeout = std::chrono::minutes(20);
    opts.environment = {{L"LC_ALL", L"C"}, {L"DEBIAN_FRONTEND", L"noninteractive"}};
    opts.on_output = [&](const std::string& line) {
        output += line + "\n";
        if (events) events->log(LogLevel::Info, line);
    };
    const auto result = run_captured(executable, arguments(args), opts);
    if (result.timed_out || result.exit_code != 0)
        throw Error(ExitCode::Error, name + " failed (exit " + std::to_string(result.exit_code) + "): " + output);
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) output.pop_back();
    return output;
}

void executable(const fs::path& file) {
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                          fs::perms::others_read | fs::perms::others_exec, fs::perm_options::replace);
}

void control_line(const std::string& value) {
    if (value.find_first_of("\r\n\0", 0, 3) != std::string::npos)
        throw Error(ExitCode::InvalidManifest, "Debian control fields must not contain newlines or NUL");
}

void require_native(const Receipt& r) {
    if (const auto sandbox = std::getenv("CYI_SANDBOX"); sandbox && *sandbox)
        throw Error(ExitCode::InvalidArgs, "native Debian operations use the real package database; unset CYI_SANDBOX");
#ifdef _WIN32
    (void)r;
    unavailable();
#else
    if (r.portable || r.scope != Scope::Machine || !valid_debian_package_name(r.package_name) ||
        !is_valid_app_id(r.app_id) || r.install_dir != fs::path("/opt") / r.app_id ||
        fs::weakly_canonical(r.install_dir) != r.install_dir)
        throw Error(ExitCode::InvalidManifest, "invalid Debian installation location or package identity");
#endif
}

// Package operations never rely on a user-writable copy of a receipt/cache.
void protected_state(const Receipt& r) {
#ifndef _WIN32
    if (geteuid() != 0) throw ElevationRequired("Debian package changes need administrator rights");
    for (const auto& dir : {state_root(Scope::Machine), state_root(Scope::Machine) / "apps",
                            app_state_dir(Scope::Machine, r.app_id), app_state_dir(Scope::Machine, r.app_id) / "cache"}) {
        std::error_code ec;
        if (!fs::exists(dir, ec)) fs::create_directory(dir);
        struct stat st {};
        if (lstat(dir.c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != 0 || (st.st_mode & 0022))
            throw Error(ExitCode::IntegrityFailed, "Debian package state must be a root-owned directory without group/other write access");
    }
#else
    (void)r;
    unavailable();
#endif
}

std::string desktop_text(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\n' || c == '\r') out += ' ';
        else if (c == '\\') out += "\\\\";
        else out += c;
    }
    return out;
}

} // namespace

bool valid_debian_package_name(const std::string& name) {
    static const std::regex pattern("^[a-z0-9][a-z0-9+.-]+$");
    return std::regex_match(name, pattern);
}

std::string debian_arch(const std::string& arch) {
    if (arch == "x64") return "amd64";
    if (arch == "arm64") return "arm64";
    throw Error(ExitCode::InvalidArgs, "unsupported Debian package architecture: " + arch);
}

std::string debian_version(const std::string& value) {
    const auto parsed = SemVer::parse(value);
    if (!parsed) throw Error(ExitCode::InvalidArgs, "invalid application version for Debian package: " + value);
    auto version = parsed->to_string();
    if (const auto dash = version.find('-'); dash != std::string::npos && dash < version.find('+')) version[dash] = '~';
    return version;
}

std::string debian_asset_name(const Manifest& m, const std::string& version, const std::string& platform) {
    return m.app.file_name + "-" + version + "-" + platform + ".deb";
}

void build_debian_package(const Manifest& m, const fs::path& manifest_file, const fs::path& payload,
                         const fs::path& engine_dir, const std::string& version, const std::string& arch,
                         const fs::path& work, const fs::path& output, EventSink& events) {
#ifdef _WIN32
    (void)m; (void)manifest_file; (void)payload; (void)engine_dir; (void)version; (void)arch; (void)work; (void)output; (void)events;
    unavailable();
#else
    const auto& config = m.linux_packages.deb;
    const std::string package = config.package.empty() ? m.app.id : config.package;
    if (!valid_debian_package_name(package) || config.maintainer.empty())
        throw Error(ExitCode::InvalidManifest, "provide a valid Debian package name and maintainer");
    if (!m.linux_platform.declared || m.linux_platform.main_executable.empty() ||
        std::find(m.linux_platform.archs.begin(), m.linux_platform.archs.end(), arch) == m.linux_platform.archs.end())
        throw Error(ExitCode::InvalidArgs, "declare the matching Linux executable and architecture for Debian output");
    if (!fs::is_regular_file(engine_dir / "cyinstall")) throw Error(ExitCode::InvalidArgs, "the Debian package requires its local cyinstall engine");
    validate_security_resources(m.signing, engine_dir);
    if (find_in_path("dpkg-deb").empty()) unavailable();
    events.step("deb", StepStatus::Start, "Building the Debian package");
    const fs::path stage = work / "deb-stage";
    const fs::path root = fs::path("/opt") / m.app.id;
    const fs::path app = stage / root.relative_path();
    fs::create_directories(stage / "DEBIAN");
    std::vector<std::string> components;
    for (const auto& component : m.components) components.push_back(component.id);
    const auto files = extract_archive(payload, app, {}, [&](const auto& path) { return detail::file_selected(m, path, components); });
    const auto engine = app / kEngineFolder;
    fs::create_directories(engine);
    std::vector<std::string> binaries = {"cyinstall", "cyinstall-ui"};
    for (const auto& name : security_engine_files(m.signing)) binaries.push_back(name);
    for (const auto& name : binaries) {
        if (!fs::is_regular_file(engine_dir / name)) continue;
        fs::copy_file(engine_dir / name, engine / name);
        if (name == "cyinstall" || name == "cyinstall-ui" || name == "cosign") executable(engine / name);
    }
    fs::copy_file(manifest_file, engine / "cyinstaller.json");
    executable(app / m.linux_platform.main_executable);

    Receipt receipt;
    receipt.app_id = m.app.id; receipt.name = m.app.name; receipt.file_name = m.app.file_name; receipt.publisher = m.app.publisher;
    receipt.version = version; receipt.arch = arch; receipt.scope = Scope::Machine; receipt.install_dir = root;
    receipt.github = m.github; receipt.channel = m.update.default_channel; receipt.publisher_key = m.signing.publisher_key;
    receipt.signing = m.signing;
    receipt.package_name = package; receipt.package_version = debian_version(version);
    receipt.engine_version = kEngineVersion; receipt.engine_protocol = kProtocol; receipt.manifest_sha256 = sha256_file(manifest_file);
    // The package contains all components. Per-user application data belongs outside /opt.
    for (const auto& component : m.components) receipt.components.push_back(component.id);
    // Never resolve build-host home/user paths into a public package.
    receipt.paths.config = fs::path("/etc") / m.app.id; receipt.paths.data = fs::path("/var/lib") / m.app.id;
    receipt.paths.cache = fs::path("/var/cache") / m.app.id; receipt.paths.logs = fs::path("/var/log") / m.app.id;
    for (const auto& file : files) receipt.files.push_back({file.path, file.sha256, file.size, detail::component_of(m, file.path)});
    write_json_atomic(engine / "deb-install.json", receipt.to_json());
    write_json_atomic(engine / "app-install.json", detail::app_install_json(receipt));

    for (const auto& field : {config.maintainer, config.depends, config.section, m.app.name, m.app.homepage}) control_line(field);
    uint64_t size = 0;
    for (const auto& entry : directory_entries(app)) size += fs::file_size(entry.second);
    std::string control = "Package: " + package + "\nVersion: " + receipt.package_version + "\nArchitecture: " + debian_arch(arch) +
        "\nMaintainer: " + config.maintainer + "\nSection: " + config.section + "\nPriority: optional\nInstalled-Size: " +
        std::to_string((size + 1023) / 1024) + "\n";
    if (!config.depends.empty()) control += "Depends: " + config.depends + "\n";
    if (!m.app.homepage.empty()) control += "Homepage: " + m.app.homepage + "\n";
    control += "Description: " + m.app.name + "\n";
    if (const auto description = desktop_text(m.app.description.get("en")); !description.empty()) control += " " + description + "\n";
    write_text_atomic(stage / "DEBIAN/control", control);

    const std::string cli = shell_quote(path_to_utf8(root / kEngineFolder / "cyinstall"));
    const std::string dir = shell_quote(path_to_utf8(root));
    const auto script = [&](const char* name, const std::string& content) {
        write_text_atomic(stage / "DEBIAN" / name, "#!/bin/sh\nset -e\n" + content + "\nexit 0\n");
        executable(stage / "DEBIAN" / name);
    };
    // Refuse to overwrite a pre-existing .run/legacy installation at the package's fixed root.
    script("preinst", "if [ -e " + dir + " ]; then\n  dpkg-query -S " + shell_quote(path_to_utf8(root / kEngineFolder / "deb-install.json")) +
        " 2>/dev/null | grep -Fqx " + shell_quote(package + ": " + path_to_utf8(root / kEngineFolder / "deb-install.json")) +
        " || { echo 'This directory is not owned by this Debian package; migrate it first.' >&2; exit 1; }\nfi");
    script("postinst", "case \"$1\" in configure) " + cli + " --json deb register --dir " + dir + ";; esac");
    script("prerm", "case \"$1\" in remove|deconfigure) if [ -x " + cli + " ]; then " + cli + " --json deb forget --dir " + dir + " || true; fi;; esac");

    const auto desktop = stage / "usr/share/applications" / (package + ".desktop");
    std::string command = path_to_utf8(root / m.linux_platform.main_executable);
    std::string escaped;
    for (char c : command) { if (c == '"' || c == '\\' || c == '`' || c == '$') escaped += '\\'; escaped += c; }
    write_text_atomic(desktop, "[Desktop Entry]\nType=Application\nName=" + desktop_text(m.app.name) +
        "\nExec=\"" + escaped + "\"\nTerminal=false\nCategories=Utility;\n");

    if (config.apt.enabled) {
        const fs::path key = manifest_file.parent_path() / path_from_utf8(config.apt.key_file);
        if (!is_safe_archive_path(config.apt.key_file) || !fs::is_regular_file(key))
            throw Error(ExitCode::InvalidManifest, "the optional APT OpenPGP public key file is missing");
        const auto bytes = read_file_bytes(key);
        const std::string text(bytes.begin(), bytes.end());
        if (!text.starts_with("-----BEGIN PGP PUBLIC KEY BLOCK-----") || text.find("PRIVATE KEY") != std::string::npos ||
            text.find("-----END PGP PUBLIC KEY BLOCK-----") == std::string::npos)
            throw Error(ExitCode::InvalidManifest, "APT requires an ASCII-armored OpenPGP public key, not the Ed25519 update key");
        const auto key_check = work / "apt-key-check";
        fs::create_directories(key_check);
        fs::permissions(key_check, fs::perms::owner_all, fs::perm_options::replace);
        tool("gpg", {"--batch", "--no-options", "--no-autostart", "--homedir", path_to_utf8(key_check), "--import-options", "show-only", "--dry-run", "--import", path_to_utf8(key)});
        const std::string key_path = "/usr/share/keyrings/" + package + "-archive-keyring.asc";
        write_text_atomic(stage / fs::path(key_path).relative_path(), text);
        std::string components;
        for (const auto& component : config.apt.components) { if (!components.empty()) components += ' '; components += component; }
        const std::string source_path = "/etc/apt/sources.list.d/" + package + ".sources";
        write_text_atomic(stage / fs::path(source_path).relative_path(), "Types: deb\nURIs: " + config.apt.uri +
            "\nSuites: " + config.apt.suite + "\nComponents: " + components + "\nSigned-By: " + key_path + "\n");
        write_text_atomic(stage / "DEBIAN/conffiles", source_path + "\n");
    }
    // Package readability must not depend on the publisher's umask. Strip special/write bits.
    for (const auto& entry : fs::recursive_directory_iterator(stage)) {
        const auto mode = entry.status().permissions();
        const bool runnable = entry.is_directory() || (mode & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) != fs::perms::none;
        fs::permissions(entry.path(), fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read |
            (runnable ? fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec : fs::perms::none), fs::perm_options::replace);
    }
    executable(stage);
    // dpkg-deb can build root-owned archives without sudo/fakeroot.
    tool("dpkg-deb", {"--root-owner-group", "--build", path_to_utf8(stage), path_to_utf8(output)}, &events);
    events.step("deb", StepStatus::Done);
#endif
}

void validate_debian_installation(const Receipt& r) {
    require_native(r);
#ifndef _WIN32
    if (geteuid() == 0) protected_state(r);
#endif
    const std::string actual = tool("dpkg-query", {"-W", "-f=${Version}", r.package_name});
    if (actual != r.package_version)
        throw Error(ExitCode::IntegrityFailed, "the Debian package database and CyInstaller receipt disagree; reconfigure the package with dpkg");
}

json register_debian_package(const fs::path& install_dir, bool remove, EventSink& events) {
    Receipt r = Receipt::from_json(read_json_file(install_dir / kEngineFolder / "deb-install.json"));
    require_native(r);
    if (install_dir != r.install_dir) throw Error(ExitCode::InvalidArgs, "Debian registration must use the package's fixed installation directory");
    protected_state(r);
    validate_debian_installation(r);
    const auto file = receipt_path(Scope::Machine, r.app_id);
    if (remove) {
        // The package leaves (apt remove/purge, with or without CyInstaller): its registration, its
        // rollback point and the packages kept for them go with it, dpkg does not know these files.
        if (const auto old = load_receipt(Scope::Machine, r.app_id); !old || old->package_name == r.package_name) {
            std::error_code ec;
            fs::remove(file, ec);
            std::vector<std::string> errors;
            remove_tree(app_state_dir(Scope::Machine, r.app_id), errors);
            remove_tree(app_user_state_dir(Scope::Machine, r.app_id) / "cache", errors);
            for (const auto& error : errors) events.log(LogLevel::Warn, error);
        }
    } else {
        if (const auto old = load_receipt(Scope::Machine, r.app_id)) {
            if (old->package_name != r.package_name || old->install_dir != r.install_dir)
                throw Error(ExitCode::InvalidArgs, "this application ID already belongs to another machine installation");
            r.installed_at = old->installed_at;
            r.previous_version = old->previous_version;
            if (old->version != r.version) {
                r.previous_version = old->version;
                write_json_atomic(app_state_dir(r.scope, r.app_id) / "previous-deb.json", old->to_json());
            }
        }
        if (r.installed_at.empty()) r.installed_at = utc_now_iso8601();
        auto manifest = load_manifest_file(install_dir / kEngineFolder / "cyinstaller.json");
        if (!manifest.ok() || manifest.manifest->app.id != r.app_id) throw Error(ExitCode::InvalidManifest, "the Debian manifest does not match its installation record");
        const auto variables = detail::receipt_variables(*manifest.manifest, r);
        r.options = default_option_values(*manifest.manifest, variables);
        r.updated_at = utc_now_iso8601();
        save_receipt(r);
    }
    events.log(LogLevel::Info, remove ? "Debian package registration removed" : "Debian package registration refreshed");
    return {{"code", 0}, {"status", "ok"}, {"app_id", r.app_id}, {"package", r.package_name}, {"version", r.version}};
}

json apply_debian_package(const Receipt& r, const Manifest& next, const fs::path& file, const std::string& sha256,
                         uint64_t size, const std::string& version, bool reinstall, bool relaunch,
                         const std::string& relaunch_args, OperationContext& ctx, EventSink& events) {
    validate_debian_installation(r);
    protected_state(r);
    ctx.cancel.throw_if_cancelled();
    if (next.app.id != r.app_id || next.github != r.github || !next.linux_packages.deb.enabled ||
        next.linux_packages.deb.package != r.package_name)
        throw Error(ExitCode::IntegrityFailed, "a Debian update must retain the application, repository and package identity");
    // This is the protected cache copy. Recheck immediately before APT reads it.
    const auto protected_cache = app_state_dir(r.scope, r.app_id) / "cache";
    if (!file.is_absolute() || fs::is_symlink(file) || !path_is_within(fs::weakly_canonical(file), fs::weakly_canonical(protected_cache)) ||
        fs::file_size(file) != size || !iequals(sha256_file(file), sha256))
        throw Error(ExitCode::IntegrityFailed, "the prepared Debian package changed after verification");
    if (tool("dpkg-deb", {"-f", path_to_utf8(file), "Package"}) != r.package_name ||
        tool("dpkg-deb", {"-f", path_to_utf8(file), "Version"}) != debian_version(version) ||
        tool("dpkg-deb", {"-f", path_to_utf8(file), "Architecture"}) != debian_arch(r.arch))
        throw Error(ExitCode::IntegrityFailed, "the Debian package identity, version or architecture does not match the signed release");
    detail::close_running_app(r, next.processes, ctx, events);
    ctx.cancel.throw_if_cancelled();
    events.step("deb_install", StepStatus::Start, "Installing the verified GitHub package with APT");
    std::vector<std::string> args = {"-y", "--no-remove", "--allow-downgrades", "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold"};
    if (reinstall) args.push_back("--reinstall");
    args.insert(args.end(), {"install", path_to_utf8(file)});
    // Do not interrupt dpkg in the middle of a transaction. Cancellation is checked around it.
    tool("apt-get", args, &events);
    auto installed = load_receipt(Scope::Machine, r.app_id);
    if (!installed || installed->version != version || installed->package_name != r.package_name)
        throw Error(ExitCode::VerifyFailed, "APT finished without registering the expected application version");
    validate_debian_installation(*installed);
    const auto actual_manifest = load_manifest_file(installed->install_dir / kEngineFolder / "cyinstaller.json");
    if (!actual_manifest.ok() || actual_manifest.manifest->raw != next.raw)
        throw Error(ExitCode::IntegrityFailed, "the installed Debian manifest differs from the signed GitHub release");
    installed->publisher_key = next.signing.publisher_key;
    installed->signing = next.signing;
    save_receipt(*installed);
    if (next.update.confirm_startup && version != r.version) {
        PendingConfirmation confirmation;
        confirmation.version = version; confirmation.previous_version = r.version;
        confirmation.max_launches = next.update.confirm_attempts; confirmation.since = utc_now_iso8601();
        save_pending_confirmation(r.scope, r.app_id, confirmation);
    } else clear_pending_confirmation(r.scope, r.app_id);
    events.step("deb_install", StepStatus::Done);
    bool relaunched = false;
    if (relaunch) {
        const auto executable = installed->install_dir / path_from_utf8(next.linux_platform.main_executable);
        auto args_text = L"--cy-updated-from " + quote_argument(widen(r.version));
        if (!relaunch_args.empty()) args_text += L" " + widen(relaunch_args);
        try {
            launch_as_desktop_user(executable, args_text, installed->install_dir);
            relaunched = true;
        } catch (const std::exception& error) {
            events.log(LogLevel::Warn, std::string("cannot restart the application: ") + error.what());
        }
    }
    return {{"code", 0}, {"status", "ok"}, {"app_id", r.app_id}, {"version", version},
            {"previous_version", r.version}, {"package", r.package_name}, {"package_manager", "apt"}, {"source", "github"}, {"relaunched", relaunched}};
}

json uninstall_debian_package(const Receipt& r, bool purge, OperationContext& ctx, EventSink& events) {
    validate_debian_installation(r);
    protected_state(r);
    ctx.cancel.throw_if_cancelled();
    if (const auto manifest = detail::load_installed_manifest(r)) detail::close_running_app(r, manifest->processes, ctx, events);
    events.start("uninstall", r.app_id);
    events.step("deb_remove", StepStatus::Start, "Removing the Debian package with APT");
    tool("apt-get", {"-y", purge ? "purge" : "remove", r.package_name}, &events);
    fs::remove(receipt_path(r.scope, r.app_id));
    std::vector<std::string> cleanup_errors;
    remove_tree(app_state_dir(r.scope, r.app_id), cleanup_errors);
    // The per-user part is that of the person who uninstalls: the packages they downloaded, and with
    // a purge their update settings too.
    const fs::path user_state = app_user_state_dir(r.scope, r.app_id);
    remove_tree(purge ? user_state : user_state / "cache", cleanup_errors);
    std::error_code ignored;
    if (!purge) fs::remove(user_state / "startup.json", ignored);
    for (const auto& error : cleanup_errors) events.log(LogLevel::Warn, error);
    events.step("deb_remove", StepStatus::Done);
    return {{"code", 0}, {"status", "ok"}, {"app_id", r.app_id}, {"package", r.package_name}, {"package_manager", "apt"},
            {"message", "Debian package removed; per-user application data was retained"}};
}

} // namespace cyi
