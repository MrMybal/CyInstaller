#include "project.hpp"

#include <cyi/error.hpp>
#include <cyi/fs_safety.hpp>
#include <cyi/fs_util.hpp>
#include <cyi/platform.hpp>
#include <cyi/sha256.hpp>
#include <cyi/signing.hpp>
#include <cyi/text.hpp>
#include <cyi/update.hpp>
#include <cyi/version.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace cyi::studio {
namespace {
std::string text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw Error(ExitCode::InvalidArgs, "cannot read " + path_to_utf8(file));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
fs::path from_setting(const json& j, const char* name, const fs::path& base, const fs::path& fallback = {}) {
    const auto value = j.value(name, std::string{});
    return value.empty() ? fallback : fs::absolute(base / path_from_utf8(value)).lexically_normal();
}
std::string setting(const fs::path& path, const fs::path& base) {
    if (path.empty()) return {};
    const auto absolute = fs::absolute(path).lexically_normal();
    const auto rel = absolute.lexically_relative(base);
    return path_to_utf8(rel.empty() ? absolute : rel);
}
bool inside(const fs::path& path, const fs::path& parent) {
    return !path.empty() && !parent.empty() && path_is_within(fs::weakly_canonical(path), fs::weakly_canonical(parent));
}
bool has_errors(const std::vector<Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return !i.warning; });
}
void reject_secret(const json& value) {
    if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        if (text.find("ed25519-secret:") != std::string::npos || text.find("PRIVATE KEY-----") != std::string::npos)
            throw Error(ExitCode::InvalidArgs, "private signing keys cannot be saved in a Studio project or manifest");
    }
    if (value.is_structured()) for (const auto& child : value) reject_secret(child);
}
} // namespace

Project Project::create(const fs::path& directory) {
    Project p;
    const auto base = fs::absolute(directory).lexically_normal();
    p.manifest_file = base / ".cyinstaller" / "cyinstaller.json";
    p.project_file = p.manifest_file.parent_path() / "studio.json";
    if (fs::exists(p.manifest_file) || fs::exists(p.project_file))
        throw Error(ExitCode::InvalidArgs, "a project already exists here; open it instead");
    p.platform = os_name() + "-" + system_arch();
    const bool win = os_name() == "win";
    p.manifest = {
        {"schema_version", 1},
        {"app", {{"id", "example.myapp"}, {"name", "MyApp"}, {"publisher", "Publisher"},
                 {"description", {{"en", "My application"}, {"fr", "Mon application"}}}}},
        {"source", {{"github", ""}}},
        {"platforms", {{win ? "windows" : "linux", {{"archs", {system_arch()}}, {"main_executable", win ? "MyApp.exe" : "MyApp"}}}}},
        {"install", {{"scopes", {"user"}}, {"default_scope", "user"}, {"allow_custom_dir", true}}},
        {"update", {{"channels", {"stable"}}, {"default_channel", "stable"}, {"check_interval_hours", 24}}},
        {"signing", {{"publisher_key", ""}}}
    };
    p.app_dir = base / "dist" / path_from_utf8(p.platform);
    p.output_dir = base / "out";
    p.changelog_file = base / "CHANGELOG.md";
    p.changelog = fs::exists(p.changelog_file) ? text(p.changelog_file) : "# Changelog\n\n## [1.0.0]\n\n- First release.\n";
    return p;
}

Project Project::open(const fs::path& input) {
    Project p;
    fs::path file = fs::absolute(input).lexically_normal();
    if (fs::is_directory(file)) {
        if (fs::exists(file / ".cyinstaller" / "studio.json")) file /= ".cyinstaller/studio.json";
        else if (fs::exists(file / ".cyinstaller" / "cyinstaller.json")) file /= ".cyinstaller/cyinstaller.json";
        else if (fs::exists(file / "studio.json")) file /= "studio.json";
        else file /= "cyinstaller.json";
    }
    json settings = json::object();
    const auto document = read_json_file(file);
    if (document.contains("studio_format")) {
        if (document.at("studio_format") != 1) throw Error(ExitCode::InvalidArgs, "unsupported Studio project format");
        settings = document;
        p.project_file = file;
        p.manifest_file = from_setting(settings, "manifest", file.parent_path());
        if (p.manifest_file.empty()) throw Error(ExitCode::InvalidArgs, "missing project manifest path");
        p.manifest = read_json_file(p.manifest_file);
    } else {
        p.manifest_file = file;
        p.project_file = file.parent_path() / "studio.json";
        p.manifest = document;
        if (fs::exists(p.project_file)) {
            const auto candidate = read_json_file(p.project_file);
            if (candidate.value("studio_format", 0) != 1 ||
                from_setting(candidate, "manifest", p.project_file.parent_path()) != p.manifest_file)
                throw Error(ExitCode::InvalidArgs, "studio.json belongs to another manifest");
            settings = candidate;
        }
    }
    if (!p.manifest.is_object()) throw Error(ExitCode::InvalidManifest, "the manifest must be a JSON object");
    for (const char* name : {"app", "source", "platforms", "signing", "install", "paths", "update", "integration", "portable"})
        if (p.manifest.contains(name) && !p.manifest[name].is_object())
            throw Error(ExitCode::InvalidManifest, std::string("/") + name + " must be a JSON object");
    for (const char* name : {"components", "options", "prerequisites"})
        if (p.manifest.contains(name) && !p.manifest[name].is_array())
            throw Error(ExitCode::InvalidManifest, std::string("/") + name + " must be an array");
    reject_secret(p.manifest);
    const auto base = p.project_file.parent_path();
    p.version = settings.value("version", "1.0.0");
    p.platform = settings.value("platform", os_name() + "-" + system_arch());
    p.websetup = settings.value("websetup", false);
    p.signing_provider = settings.value("signing_provider", "local");
    p.root_policy = from_setting(settings, "root_policy", base);
    p.sigstore_root = from_setting(settings, "sigstore_root", base);
    p.signing_workflow = settings.value("signing_workflow", "sign-release.yml");
    p.signing_ref = settings.value("signing_ref", "main");
    p.app_dir = from_setting(settings, "app_dir", base, p.root() / "dist" / path_from_utf8(p.platform));
    p.portable_app_dir=from_setting(settings,"portable_app_dir",base);
    p.output_dir = from_setting(settings, "output_dir", base, p.root() / "out");
    p.changelog_file = from_setting(settings, "changelog", base, p.root() / "CHANGELOG.md");
    p.previous_update = from_setting(settings, "previous_update", base);
    p.changelog = fs::exists(p.changelog_file) ? text(p.changelog_file) : "# Changelog\n\n## [" + p.version + "]\n\n- Release notes.\n";
    return p;
}

fs::path Project::root() const {
    const auto dir = manifest_file.parent_path();
    return dir.filename() == ".cyinstaller" ? dir.parent_path() : dir;
}

fs::path Project::release_dir() const {
    // Never interpret an unvalidated version/platform as a filesystem suffix.
    if (!SemVer::parse(version) || (platform != "win-x64" && platform != "linux-x64" && platform != "linux-arm64"))
        throw Error(ExitCode::InvalidArgs, "invalid release version or platform");
    return output_dir / path_from_utf8("v" + version + "-" + platform);
}

void Project::save() const {
    if (manifest_file.empty() || project_file.empty()) throw Error(ExitCode::InvalidArgs, "choose a project folder first");
    reject_secret(manifest);
    if (!manifest.is_object()) throw Error(ExitCode::InvalidManifest, "the manifest must be a JSON object");
    const auto base = project_file.parent_path();
    json settings = {{"studio_format", 1}, {"manifest", setting(manifest_file, base)}, {"version", version}, {"platform", platform},
                     {"websetup", websetup}, {"app_dir", setting(app_dir, base)}, {"output_dir", setting(output_dir, base)},
                     {"portable_app_dir",setting(portable_app_dir,base)},
                     {"changelog", setting(changelog_file, base)}, {"previous_update", setting(previous_update, base)}};
    settings["signing_provider"] = signing_provider;
    if (!root_policy.empty()) settings["root_policy"] = setting(root_policy, base);
    if (!sigstore_root.empty()) settings["sigstore_root"] = setting(sigstore_root, base);
    settings["signing_workflow"] = signing_workflow; settings["signing_ref"] = signing_ref;
    if (!changelog_file.empty()) write_text_atomic(changelog_file, changelog);
    write_json_atomic(manifest_file, manifest);
    write_json_atomic(project_file, settings);
}

std::vector<Issue> Project::validate(const fs::path& engine_dir, const fs::path& secret_file, bool build) const {
    std::vector<Issue> out;
    const auto add = [&](const std::string& f, const std::string& en, const std::string& fr, bool warning = false) {
        out.push_back({f, en, fr, warning});
    };
    try { reject_secret(manifest); }
    catch (const std::exception&) { add("/signing", "Keep private keys outside the project.", "Conservez les clés privées hors du projet."); }
    const auto parsed = parse_manifest(manifest);
    for (const auto& d : parsed.diagnostics) out.push_back({d.pointer, d.message, d.message, d.severity == Diagnostic::Severity::Warning});
    if (parsed.manifest && parsed.manifest->github.empty())
        add("/source/github", "Enter the distribution repository as owner/repo.", "Renseignez le dépôt de distribution sous la forme propriétaire/dépôt.");
    if (signing_provider != "local" && signing_provider != "github_actions")
        add("signing_provider", "Choose local signing or GitHub Actions.", "Choisissez la signature locale ou GitHub Actions.");
    if (!SemVer::parse(version)) add("version", "Use a SemVer such as 1.0.0.", "Utilisez une SemVer telle que 1.0.0.");
    if (platform != "win-x64" && platform != "linux-x64" && platform != "linux-arm64")
        add("platform", "Choose a supported release platform.", "Choisissez une plateforme de release prise en charge.");
    if (!build) return out;
    if (platform != os_name() + "-" + system_arch())
        add("platform", "Generate with the Studio and engine matching this target OS and architecture.", "Générez avec le Studio et le moteur correspondant au système et à l’architecture cibles.");
    if (parsed.manifest && platform.starts_with("linux-")) {
        const auto& config = parsed.manifest->linux_packages;
        if (!config.run && !config.deb.enabled && !parsed.manifest->portable.linux_enabled)
            add("/linux_packages", "Select .run, .deb or portable Linux output.", "Sélectionnez une sortie Linux .run, .deb ou portable.");
        if (config.deb.enabled && os_name() == "linux" && find_in_path("dpkg-deb").empty())
            add("dpkg-deb", "Install dpkg-deb to generate Debian packages.", "Installez dpkg-deb pour générer les paquets Debian.");
        if (config.deb.apt.enabled && os_name() == "linux" && find_in_path("gpg").empty())
            add("gpg", "Install gpg to validate the optional APT public key.", "Installez gpg pour valider la clé publique APT facultative.");
        if (config.deb.apt.enabled && !fs::is_regular_file(manifest_file.parent_path() / path_from_utf8(config.deb.apt.key_file)))
            add("/linux_packages/deb/apt/key_file", "Choose the APT repository's OpenPGP public key.", "Choisissez la clé publique OpenPGP du dépôt APT.");
    }
    if (!fs::is_directory(app_dir)) add("app_dir", "Choose the complete compiled application folder.", "Choisissez le dossier complet de l’application compilée.");
    if(parsed.manifest) {
        const bool enabled=platform.starts_with("win-")?parsed.manifest->portable.windows:parsed.manifest->portable.linux_enabled;
        const auto source=portable_app_dir.empty()?app_dir:portable_app_dir;
        if(enabled) {
            if(!fs::is_directory(source))add("portable_app_dir","Choose a portable-ready application folder.","Choisissez un dossier applicatif prêt pour le mode portable.");
            if(inside(output_dir,source)||inside(source,output_dir))add("portable_app_dir","Portable input and output folders must not overlap.","Les dossiers d’entrée portable et de sortie ne doivent pas se recouvrir.");
            const auto* section=parsed.manifest->section(platform.starts_with("win-")?"win":"linux");
            if(section&&!fs::is_regular_file(source/path_from_utf8(section->main_executable)))add("portable_app_dir","The portable build has no main executable.","La compilation portable ne contient pas l’exécutable principal.");
        }
    }
    if (output_dir.empty() || inside(output_dir, app_dir) || inside(app_dir, output_dir))
        add("output_dir", "Application and output folders must not overlap.", "Les dossiers applicatif et de sortie ne doivent pas se recouvrir.");
    if (SemVer::parse(version) && (platform == "win-x64" || platform == "linux-x64" || platform == "linux-arm64")) {
        const auto target = release_dir();
        if (fs::exists(target) && !is_directory_empty(target))
            add("output_dir", "This release folder already contains files. Choose another output or version.", "Ce dossier de release contient déjà des fichiers. Choisissez une autre sortie ou version.");
    }
    for (const char* name : {"cyinstall", "cyinstall-ui"})
        if (!fs::is_regular_file(engine_dir / exe_name(name))) add("engine", "Missing matching engine: " + exe_name(name), "Moteur correspondant absent : " + exe_name(name));
    if (parsed.manifest) {
        const auto* section = parsed.manifest->section(platform.starts_with("win-") ? "win" : "linux");
        if (!section) add("/platforms", "Declare the selected target in the manifest.", "Déclarez la cible sélectionnée dans le manifeste.");
        else if (!fs::is_regular_file(app_dir / path_from_utf8(section->main_executable)))
            add("/platforms/main_executable", "The main executable is missing from the application folder.", "L’exécutable principal est absent du dossier applicatif.");
        for (const auto& name : {parsed.manifest->app.icon, parsed.manifest->app.license, parsed.manifest->app.banner})
            if (!name.empty() && !fs::is_regular_file(manifest_file.parent_path() / path_from_utf8(name)))
                add("/app", "Missing branding/license asset: " + name, "Ressource de présentation/licence absente : " + name);
    }
    if (changelog.find("## [" + version + "]") == std::string::npos)
        add("changelog", "Add a ## [" + version + "] changelog section.", "Ajoutez une section de changelog ## [" + version + "].");
    if (!previous_update.empty() && !fs::is_regular_file(previous_update))
        add("previous_update", "The previous update.json does not exist.", "Le fichier update.json précédent n’existe pas.");
    if (parsed.manifest) {
        const auto& policy = parsed.manifest->signing;
        const bool local = signing_provider == "local";
        if (local && (policy.mode == "ed25519" || policy.mode == "root")) try {
            if (secret_file.empty()) throw std::runtime_error("missing");
            if (inside(secret_file, root()) || inside(secret_file, app_dir) || inside(secret_file, output_dir) || inside(secret_file,portable_app_dir))
                add("key", "Choose a private key outside the project, payload and output folders.", "Choisissez une clé privée hors du projet, du payload et des sorties.");
            if (public_key_of(read_secret(secret_file)) != policy.publisher_key)
                add("key", "The private key does not match the manifest public key.", "La clé privée ne correspond pas à la clé publique du manifeste.");
        } catch (const std::exception&) { add("key", "Choose a readable matching Ed25519 private key.", "Choisissez une clé privée Ed25519 lisible correspondante."); }
        if (needs_cosign(policy)) try {
            validate_cosign(signing_session.cosign_exe.empty() ? engine_dir / exe_name("cosign") : signing_session.cosign_exe);
            if (policy.mode == "sigstore") {
                const auto trust = !sigstore_root.empty() ? sigstore_root : signing_session.trusted_root.empty() ?
                    (signing_session.cosign_exe.empty() ? engine_dir : signing_session.cosign_exe.parent_path()) / "sigstore-trusted-root.json" : signing_session.trusted_root;
                validate_sigstore_trusted_root(trust);
                if (local && !signing_session.allow_identity_login) add("sigstore", "Allow identity login and public transparency logging before signing.", "Autorisez la connexion et le journal de transparence public avant de signer.");
            } else if (local && signing_session.cosign_key.empty()) add("cosign_key", "Select an encrypted cosign key or KMS URI for this session.", "Choisissez une clé cosign chiffrée ou une URI KMS pour cette session.");
            else if (local && signing_session.cosign_key.find("://") == std::string::npos && fs::is_regular_file(path_from_utf8(signing_session.cosign_key))) {
                const auto key = path_from_utf8(signing_session.cosign_key);
                if (inside(key, root()) || inside(key, app_dir) || inside(key, output_dir) || inside(key, portable_app_dir))
                    add("cosign_key", "Choose a private cosign key outside the project, payload and output folders.", "Choisissez une clé cosign privée hors du projet, du payload et des sorties.");
            }
        } catch (const std::exception& e) { add("cosign", e.what(), e.what()); }
        if (policy.mode == "root") try {
            auto body = verify_root_policy(read_json_file(root_policy), parsed.manifest->app.id, policy.root_key);
            if (std::find(body["keys"].begin(), body["keys"].end(), policy.publisher_key) == body["keys"].end()) throw std::runtime_error("release key not authorized");
        } catch (const std::exception& e) { add("root_policy", e.what(), e.what()); }
    }
    return out;
}

ReleaseRequest Project::release_request(const fs::path& engine, const fs::path& key) const {
    const auto issues = validate(engine, key, true);
    if (has_errors(issues)) {
        std::string message;
        for (const auto& issue : issues) if (!issue.warning) message += issue.field + ": " + issue.en + "\n";
        throw Error(ExitCode::InvalidArgs, message);
    }
    ReleaseRequest r;
    r.manifest_file = manifest_file; r.changelog_file = changelog_file; r.app_dir = app_dir;
    r.portable_app_dir=portable_app_dir;
    r.out_dir = release_dir(); r.version = version; r.platform = platform; r.engine_dir = engine;
    r.signing_session = signing_session;
    r.signing_session.root_policy = root_policy;
    if (!sigstore_root.empty()) r.signing_session.trusted_root = sigstore_root;
    const auto policy = signing_policy_from_json(manifest.at("signing"));
    r.defer_signing = signing_provider == "github_actions" && policy.mode != "github";
    if (!r.defer_signing && (policy.mode == "ed25519" || policy.mode == "root")) r.secret_key = read_secret(key);
    r.previous_update = previous_update; r.websetup = websetup;
    return r;
}

GitHubSigningRequest Project::github_signing_request(const fs::path& engine) const {
    const auto directory = release_dir();
    (void)inspect_prepared_release(directory);
    if (read_json_file(manifest_file) != read_json_file(directory / "cyinstaller.json"))
        throw Error(ExitCode::InvalidArgs, "the project changed; generate the prepared release again before remote signing");
    GitHubSigningRequest request;
    request.directory = directory; request.verifier_dir = engine; request.gh_executable = github_cli;
    request.workflow = signing_workflow; request.ref = signing_ref; request.publish = publish_after_signing;
    request.verification_session = signing_session; request.verification_session.root_policy = root_policy;
    if (!sigstore_root.empty()) request.verification_session.trusted_root = sigstore_root;
    request.verification_session.secret_key.clear(); request.verification_session.cosign_key.clear(); request.verification_session.cosign_password.reset();
    return request;
}

std::string Project::import_apt_key(const fs::path& source) const {
    const auto bytes = read_file_bytes(source);
    const std::string text(bytes.begin(), bytes.end());
    if (!text.starts_with("-----BEGIN PGP PUBLIC KEY BLOCK-----") || text.find("PRIVATE KEY") != std::string::npos ||
        text.find("-----END PGP PUBLIC KEY BLOCK-----") == std::string::npos)
        throw Error(ExitCode::InvalidArgs, "select an ASCII-armored OpenPGP public key; private keys are never imported");
    return import_asset(source);
}

std::string Project::import_asset(const fs::path& source) const {
    if (!fs::is_regular_file(source)) throw Error(ExitCode::InvalidArgs, "asset file not found");
    const auto folder = manifest_file.parent_path() / "assets";
    fs::create_directories(folder);
    fs::path name = source.filename();
    fs::path dest = folder / name;
    for (int i = 1; fs::exists(dest) && sha256_file(dest) != sha256_file(source); ++i)
        dest = folder / (name.stem().wstring() + L"-" + std::to_wstring(i) + name.extension().wstring());
    if (!fs::exists(dest)) fs::copy_file(source, dest);
    return path_to_utf8(dest.lexically_relative(manifest_file.parent_path()));
}

std::string read_secret(const fs::path& file) {
    auto value = text(file);
    while (!value.empty() && (value.back() == '\n' || value.back() == '\r' || value.back() == ' ')) value.pop_back();
    (void)public_key_of(value);
    return value;
}

std::string create_signing_key(Project& project, const fs::path& folder, bool root_authority) {
    if (folder.empty()) throw Error(ExitCode::InvalidArgs, "choose a private key folder first");
    if (inside(folder, project.root()) || inside(folder, project.app_dir) || inside(folder, project.output_dir) || inside(folder,project.portable_app_dir))
        throw Error(ExitCode::InvalidArgs, "choose a private folder outside the project, application and output");
    const auto secret = folder / (root_authority ? "root.key" : "publisher.key"), pub = folder / (root_authority ? "root.pub" : "publisher.pub");
    if (fs::exists(secret) || fs::exists(pub)) throw Error(ExitCode::InvalidArgs, "key files already exist; no existing key was replaced");
    const auto keys = generate_key_pair();
    write_text_atomic(secret, keys.secret_key + "\n");
#ifndef _WIN32
    fs::permissions(secret, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
#endif
    write_text_atomic(pub, keys.public_key + "\n");
    project.manifest["signing"][root_authority ? "root_key" : "publisher_key"] = keys.public_key;
    return path_to_utf8(secret);
}
} // namespace cyi::studio
