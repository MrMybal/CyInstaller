#include "studio.hpp"
#include <ctime>
#include "dialogs.hpp"
#include "cyui_include.hpp"

#include <cyi/fs_util.hpp>
#include <cyi/messages.hpp>
#include <cyi/platform.hpp>
#include <cyi/signing.hpp>
#include <cyi/text.hpp>
#include <cyi/version.hpp>

#include <algorithm>
#include <cstring>
#include <sstream>
#include <fstream>

namespace cyi::studio {
namespace {
int resize_text(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto& value = *static_cast<std::string*>(data->UserData);
        value.resize(static_cast<size_t>(data->BufTextLen));
        data->Buf = value.data();
    }
    return 0;
}
bool input(const char* label, std::string& value, bool multi = false, float height = 120, ImGuiInputTextFlags extra = 0) {
    const auto flags = ImGuiInputTextFlags_CallbackResize | extra;
    const bool visible = label[0] != '#';
    if(visible) { ImGui::TextUnformatted(label); ImGui::PushID(label); }
    const char* id = visible ? "##value" : label;
    const bool changed = multi ? ImGui::InputTextMultiline(id, value.data(), value.capacity() + 1, ImVec2(-1, height), flags, resize_text, &value)
                               : ImGui::InputText(id, value.data(), value.capacity() + 1, flags, resize_text, &value);
    if(visible) ImGui::PopID();
    return changed;
}
std::string string_value(const json& object, const char* key, const char* fallback = "") {
    return object.contains(key) && object[key].is_string() ? object[key].get<std::string>() : fallback;
}
bool edit_text(const char* label, json& object, const char* key, const char* fallback = "") {
    auto value = string_value(object, key, fallback);
    if (!input(label, value)) return false;
    object[key] = value; return true;
}
bool edit_bool(const char* label, json& object, const char* key, bool fallback = false) {
    bool value = object.contains(key) && object[key].is_boolean() ? object[key].get<bool>() : fallback;
    if (!ImGui::Checkbox(label, &value)) return false;
    object[key] = value; return true;
}
std::string lines(const json& values) {
    std::string out;
    if (values.is_array()) for (const auto& value : values) if (value.is_string()) out += value.get<std::string>() + "\n";
    return out;
}
json split_lines(const std::string& value) {
    json out = json::array(); std::istringstream stream(value); std::string line;
    while (std::getline(stream, line)) { if (!line.empty() && line.back() == '\r') line.pop_back(); if (!line.empty()) out.push_back(line); }
    return out;
}
bool errors(const std::vector<Issue>& list) {
    return std::any_of(list.begin(), list.end(), [](const Issue& i) { return !i.warning; });
}
}

Studio::Studio(ui::Host& host, std::string lang, fs::path engine, fs::path capture)
    : host_(host), lang_(std::move(lang)), engine_(std::move(engine)), capture_(std::move(capture)) {}
const char* Studio::tr(const char* en, const char* fr) const { return lang_ == "fr" ? fr : en; }
void Studio::error(const std::exception& e) { status_ = localize_message(e.what(), lang_); }
void Studio::attempt(const std::function<void()>& action) { try { action(); } catch(const std::exception& e) { error(e); } }
void Studio::open(const fs::path& file, const std::function<void(Project&)>& configure, const fs::path& secret) {
    project_ = Project::open(file);
    if (configure) configure(*project_);
    dirty_ = raw_dirty_ = false; secret_ = secret; root_secret_.clear(); root_keys_initialized_ = false; issues_.clear(); path_buffers_.clear();
    status_ = tr("Project opened. Review its update trust settings before generation.", "Projet ouvert. Vérifiez sa politique de confiance avant génération.");
}
bool Studio::save() {
    if (!project_ || raw_dirty_) return false;
    try { project_->save(); dirty_ = false;
        status_ = tr("Project, manifest and changelog saved.", "Projet, manifeste et changelog enregistrés."); return true;
    } catch(const std::exception& e) { error(e); return false; }
}
void Studio::validate(bool build) {
    if (!project_) return;
    try { issues_ = project_->validate(engine_, secret_, build); }
    catch(const std::exception& e) { issues_ = {{"project", e.what(), e.what(), false}}; }
    status_ = errors(issues_) ? tr("Correct the reported fields before generation.", "Corrigez les champs signalés avant génération.")
                             : tr("Validation passed.", "Validation réussie.");
}
void Studio::generate() {
    validate(true);
    if (!project_ || errors(issues_)) return;
    if(!save()) return;
    attempt([&] {
        const auto req = project_->release_request(engine_, secret_);
        runner_.start([req](OperationContext& ctx) { return build_release(req, ctx.events); }, lang_);
        result_seen_ = false;
        status_ = tr("Generating the release…", "Génération de la release…");
    });
}
void Studio::request(Action action) {
    if (runner_.running()) { status_ = tr("Wait for generation to finish.", "Attendez la fin de la génération."); return; }
    if (dirty_ || raw_dirty_) pending_ = action;
    else attempt([&] { do_action(action); });
}
void Studio::do_action(Action action) {
    pending_ = Action::None;
    if (action == Action::Close) { done_ = true; return; }
    if (action == Action::New) {
        if (const auto folder = ui::pick_folder(project_ ? project_->root() : fs::current_path())) {
            project_ = Project::create(*folder); secret_.clear(); root_secret_.clear(); root_keys_initialized_ = false; dirty_ = true; raw_dirty_ = false; issues_.clear(); path_buffers_.clear(); page_ = 1;
            status_ = tr("New project. Set its identity and distribution repository.", "Nouveau projet. Renseignez son identité et son dépôt de distribution.");
        }
    } else if (action == Action::Open) {
        if (const auto file = pick_file(project_ ? project_->manifest_file : fs::current_path())) { open(*file); page_ = 0; }
    }
}
void Studio::field(const char* pointer, const char* en, const char* fr) {
    auto& m = project_->manifest;
    const json::json_pointer key(pointer);
    const bool description = std::string(pointer).starts_with("/app/description/") && m["app"].contains("description") && m["app"]["description"].is_string();
    const bool directory = std::string(pointer).starts_with("/install/default_dir/") && m.contains("install") && m["install"].contains("default_dir") && m["install"]["default_dir"].is_string();
    std::string value = m.contains(key) && m[key].is_string() ? m[key].get<std::string>() :
        description ? m["app"]["description"].get<std::string>() : directory ? m["install"]["default_dir"].get<std::string>() :
        std::string(pointer)=="/update/default_channel"?"stable":std::string(pointer)=="/portable/config"?"UserData/config":
        std::string(pointer)=="/portable/data"?"UserData/data":std::string(pointer)=="/portable/cache"?"UserData/cache":
        std::string(pointer)=="/portable/logs"?"UserData/logs":
          std::string(pointer)=="/linux_packages/deb/package"?m["app"].value("id", ""):
          std::string(pointer)=="/linux_packages/deb/section"?"utils":std::string(pointer)=="/linux_packages/deb/apt/suite"?"stable":"";
    if (input(tr(en, fr), value)) {
        if(description){const auto old=m["app"]["description"];m["app"]["description"]={{"en",old},{"fr",old}};}
        if(directory){const auto old=m["install"]["default_dir"];m["install"]["default_dir"]={{"user",old},{"machine",old}};}
        const auto name = std::string(pointer);
        const bool optional = name.starts_with("/paths/") || name.starts_with("/install/default_dir/") ||
            name=="/app/file_name" || name=="/app/icon" || name=="/app/banner" || name=="/app/license" ||
            name=="/portable/config" || name=="/portable/data" || name=="/portable/cache" || name=="/portable/logs";
        if(optional && value.empty()) { if(m.contains(key.parent_pointer())) m[key.parent_pointer()].erase(key.back()); }
        else m[key] = value;
        dirty_ = true;
    }
}
void Studio::flag(const char* pointer, const char* en, const char* fr, bool fallback) {
    auto& m = project_->manifest;
    const json::json_pointer key(pointer);
    bool value = m.contains(key) && m[key].is_boolean() ? m[key].get<bool>() : fallback;
    if (ImGui::Checkbox(tr(en, fr), &value)) { m[key] = value; dirty_ = true; }
}
void Studio::path_field(const char* id, const char* en, const char* fr, fs::path& path, bool folder, bool persistent) {
    ImGui::PushID(id);
    ImGui::TextUnformatted(tr(en, fr));
    auto [buffer,inserted]=path_buffers_.try_emplace(id,path_to_utf8(path));
    (void)inserted;auto& value=buffer->second;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 105);
    if (input("##path", value)) { path = path_from_utf8(value); if(!path.empty()&&path.is_relative())path=fs::absolute(project_->root()/path).lexically_normal(); dirty_ |= persistent; }
    ImGui::SameLine();
    if (ImGui::Button(tr("Browse…", "Parcourir…"), ImVec2(95, 0))) {
        const auto selected = folder ? ui::pick_folder(path) : pick_file(path);
        if (selected) { path = *selected; value=path_to_utf8(path); dirty_ |= persistent; }
    }
    ImGui::PopID();
}
void Studio::localized(json& object, const char* name) {
    auto value = object.contains(name) ? object[name] : json::object();
    if (value.is_string()) value = {{"en", value.get<std::string>()}, {"fr", value.get<std::string>()}};
    if (!value.is_object()) value = json::object();
    ImGui::PushID(name);
    bool changed = edit_text(tr("Label — English", "Libellé — anglais"), value, "en");
    changed |= edit_text(tr("Label — French", "Libellé — français"), value, "fr");
    if (changed) { object[name] = value; dirty_ = true; }
    ImGui::PopID();
}
void Studio::asset(const char* key, const char* en, const char* fr) {
    ImGui::PushID(key);
    const std::string pointer = std::string("/app/") + key;
    field(pointer.c_str(), en, fr);
    if (ImGui::Button(tr("Import asset…", "Importer une ressource…"))) {
        attempt([&] { if (const auto file = pick_file(project_->manifest_file.parent_path())) {
            project_->manifest["app"][key] = project_->import_asset(*file); dirty_ = true;
        } });
    }
    ImGui::PopID();
}
void Studio::draw_project() {
    ImGui::TextWrapped("%s", tr("Create a project folder or open studio.json / cyinstaller.json. Existing manifest fields remain intact when edited through the forms.",
                              "Créez un dossier de projet ou ouvrez studio.json / cyinstaller.json. Les champs importés restent conservés lors de l’édition avec les formulaires."));
    if (!project_) return;
    ImGui::Separator();
    ImGui::TextWrapped("%s\n%s", tr("Manifest", "Manifeste"), path_to_utf8(project_->manifest_file).c_str());
    ImGui::TextWrapped("%s\n%s", tr("Studio project", "Projet Studio"), path_to_utf8(project_->project_file).c_str());
    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("1. Application: identity, executables and branding.\n2. Package: compiled files, version and release notes.\n3. Installation: choices, components and prerequisites.\n4. Signing: select a private key or generate a new pair.\n5. Generate: validate and build the signed release locally.",
                              "1. Application : identité, exécutables et présentation.\n2. Paquet : fichiers compilés, version et notes de release.\n3. Installation : choix, composants et prérequis.\n4. Signature : sélectionner une clé privée ou créer une paire.\n5. Générer : valider et construire la release signée localement."));
    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr("The Studio packages an already built application. Its generated manifest also works with cyinstall release. No GitHub publication is performed.",
                              "Le Studio empaquette une application déjà compilée. Son manifeste fonctionne aussi avec cyinstall release. Aucune publication GitHub n’est effectuée."));
}
void Studio::draw_application() {
    field("/app/id", "Permanent application ID", "Identifiant applicatif permanent");
    field("/app/name", "Application name", "Nom de l’application");
    field("/app/publisher", "Publisher", "Éditeur");
    field("/app/file_name", "Release filename prefix (optional)", "Préfixe des fichiers de release (facultatif)");
    field("/app/description/en", "Description — English", "Description — anglais");
    field("/app/description/fr", "Description — French", "Description — français");
    field("/source/github", "Distribution repository (owner/repo)", "Dépôt de distribution (propriétaire/dépôt)");
    ImGui::TextWrapped("%s", tr("Online updates require anonymously readable release assets. Keep the application ID and signing trust stable after the first release.",
                              "Les mises à jour en ligne nécessitent des fichiers de release lisibles sans authentification. Conservez l’identifiant et la confiance de signature après la première release."));
    ImGui::Separator();
    for (const auto* system : {"windows", "linux"}) {
        ImGui::PushID(system);
        ImGui::TextUnformatted(system);
        auto& platforms = project_->manifest["platforms"];
        bool enabled = platforms.contains(system);
        if (ImGui::Checkbox(tr("Provide this platform", "Fournir cette plateforme"), &enabled)) {
            if (enabled) platforms[system] = {{"main_executable", std::string(system) == "windows" ? "MyApp.exe" : "MyApp"}, {"archs", {"x64"}}};
            else platforms.erase(system);
            dirty_ = true;
        }
        if (enabled) {
            const auto pointer = std::string("/platforms/") + system + "/main_executable";
            field(pointer.c_str(), "Executable relative to payload root", "Exécutable relatif à la racine du payload");
            auto& platform = platforms[system];
            bool x64 = platform.contains("archs") && platform["archs"].is_array() && std::find(platform["archs"].begin(),platform["archs"].end(),json("x64")) != platform["archs"].end();
            bool arm = platform.contains("archs") && platform["archs"].is_array() && std::find(platform["archs"].begin(),platform["archs"].end(),json("arm64")) != platform["archs"].end();
            bool changed = ImGui::Checkbox("x64", &x64); ImGui::SameLine(); changed |= ImGui::Checkbox("arm64", &arm);
            if (changed) { platform["archs"] = json::array(); if(x64) platform["archs"].push_back("x64"); if(arm) platform["archs"].push_back("arm64"); dirty_ = true; }
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    asset("icon", "Windows icon (.ico)", "Icône Windows (.ico)");
    asset("license", "Application license (UTF-8 text)", "Licence applicative (texte UTF-8)");
}
void Studio::draw_package() {
    auto& p = *project_;
    path_field("app", "Compiled application folder", "Dossier de l’application compilée", p.app_dir, true);
    path_field("output", "Release output parent folder", "Dossier parent des releases", p.output_dir, true);
    dirty_ |= input(tr("Application version (SemVer)", "Version applicative (SemVer)"), p.version);
    const char* platforms[] = {"win-x64", "linux-x64", "linux-arm64"};
    if (ImGui::BeginCombo(tr("Release target", "Cible de la release"), p.platform.c_str())) {
        for (auto* target : platforms) if (ImGui::Selectable(target, p.platform == target)) { p.platform = target; dirty_ = true; }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", tr("Generate on the matching target system/architecture. Windows produces .exe; Linux can produce .run and .deb. The application folder must contain all runtime files.",
                              "Générez sur le système/architecture cible correspondant. Windows produit un .exe ; Linux peut produire un .run et un .deb. Le dossier applicatif doit contenir tous les fichiers d’exécution."));
    dirty_ |= ImGui::Checkbox(tr("Also create an online setup", "Créer aussi un setup en ligne"), &p.websetup);
    if (ImGui::CollapsingHeader(tr("Linux installer formats", "Formats d’installation Linux"), ImGuiTreeNodeFlags_DefaultOpen)) {
        flag("/linux_packages/run", "Create a .run installer", "Créer un installateur .run", true);
        flag("/linux_packages/deb/enabled", "Create a Debian/Ubuntu .deb package", "Créer un paquet Debian/Ubuntu .deb", false);
        const auto linux_config = p.manifest.value("linux_packages", json::object());
        const auto deb = linux_config.value("deb", json::object());
        if (deb.value("enabled", false)) {
            field("/linux_packages/deb/package", "Debian package name (default: application ID)", "Nom du paquet Debian (défaut : identifiant applicatif)");
            field("/linux_packages/deb/maintainer", "Package maintainer (Name <email>)", "Mainteneur du paquet (Nom <email>)");
            field("/linux_packages/deb/depends", "Debian dependencies (Depends field)", "Dépendances Debian (champ Depends)");
            field("/linux_packages/deb/section", "Debian section (default: utils)", "Section Debian (défaut : utils)");
            ImGui::TextWrapped("%s", tr("Updates come from signed GitHub Releases. CyInstaller installs the verified .deb through APT; no publisher APT repository is required. The package installs all components under /opt/<application-id>. Keep user data in the application's normal XDG folders.",
                "Les mises à jour viennent des GitHub Releases signées. CyInstaller fait installer le .deb vérifié par APT ; aucun dépôt APT éditeur n’est nécessaire. Le paquet installe tous les composants sous /opt/<identifiant>. Gardez les données utilisateur dans les dossiers XDG normaux de l’application."));
            flag("/linux_packages/deb/apt/enabled", "Also configure a publisher APT repository (optional)", "Configurer aussi un dépôt APT éditeur (facultatif)", false);
            const auto apt = deb.value("apt", json::object());
            if (apt.value("enabled", false)) {
                field("/linux_packages/deb/apt/uri", "APT repository URL (HTTPS)", "URL du dépôt APT (HTTPS)");
                field("/linux_packages/deb/apt/suite", "APT suite (default: stable)", "Suite APT (défaut : stable)");
                auto components = lines(apt.value("components", json::array({"main"})));
                if (input(tr("APT components (one per line)", "Composants APT (un par ligne)"), components, true, 60)) {
                    p.manifest["linux_packages"]["deb"]["apt"]["components"] = split_lines(components); dirty_ = true;
                }
                field("/linux_packages/deb/apt/key_file", "OpenPGP public key relative to the manifest", "Clé publique OpenPGP relative au manifeste");
                if (ImGui::Button(tr("Import APT public key (.asc)", "Importer la clé publique APT (.asc)"))) attempt([&] {
                    if (const auto file = pick_file(p.manifest_file.parent_path())) {
                        p.manifest["linux_packages"]["deb"]["apt"]["key_file"] = p.import_apt_key(*file); dirty_ = true;
                    }
                });
                ImGui::TextWrapped("%s", tr("The package adds a .sources file with Signed-By and the supplied OpenPGP public key. Host and sign the APT repository separately; this option does not publish a repository or run apt update. The OpenPGP key is separate from the Ed25519 GitHub update key.",
                    "Le paquet ajoute un fichier .sources avec Signed-By et la clé publique OpenPGP fournie. Hébergez et signez le dépôt APT séparément ; ce choix ne publie pas de dépôt et ne lance pas apt update. La clé OpenPGP est distincte de la clé Ed25519 des mises à jour GitHub."));
            }
        }
    }
    ImGui::Separator();
    flag("/portable/windows","Create an autonomous portable Windows release","Créer une release portable Windows autonome",false);
    flag("/portable/linux","Create an autonomous portable Linux release","Créer une release portable Linux autonome",false);
    path_field("portable-build","Portable-ready build folder (optional; otherwise the application folder)","Dossier de compilation portable (facultatif ; sinon le dossier applicatif)",p.portable_app_dir,true);
    ImGui::TextWrapped("%s",tr("Portable releases include their own CyInstallerUpdate updater. Users update directly from the portable copy, without Studio or installation. Enable only for an application that supports local portable data.",
        "Les releases portables embarquent leur updater CyInstallerUpdate. Les utilisateurs mettent à jour directement leur copie portable, sans Studio ni installation. Activez ce choix pour une application prenant en charge ses données locales portables."));
    field("/portable/config","Portable configuration folder (default UserData/config)","Dossier de configuration portable (défaut UserData/config)");
    field("/portable/data","Portable data folder (default UserData/data)","Dossier de données portable (défaut UserData/data)");
    if (ImGui::CollapsingHeader(tr("Other portable data folders", "Autres dossiers de données portables"))) {
        field("/portable/cache", "Portable cache folder (default UserData/cache)", "Dossier de cache portable (défaut UserData/cache)");
        field("/portable/logs", "Portable logs folder (default UserData/logs)", "Dossier de journaux portable (défaut UserData/logs)");
        const auto portable=p.manifest.value("portable",json::object());
        auto preserved=lines(portable.value("preserve",json::array()));
        if(input(tr("Additional folders to preserve (one relative folder per line)", "Autres dossiers à préserver (un dossier relatif par ligne)"),preserved,true,100)) {
            p.manifest["portable"]["preserve"]=split_lines(preserved);dirty_=true;
        }
    }
    ImGui::Separator();
    path_field("previous", "Previous CyInstaller update.json (optional)", "update.json CyInstaller précédent (facultatif)", p.previous_update, false);
    const auto previous_changelog=p.changelog_file;
    path_field("changelog", "Changelog file", "Fichier de changelog", p.changelog_file, false);
    if(previous_changelog!=p.changelog_file&&fs::is_regular_file(p.changelog_file))attempt([&]{std::ifstream stream(p.changelog_file,std::ios::binary);if(!stream)throw std::runtime_error("Cannot read changelog");p.changelog.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());});
    ImGui::TextWrapped("%s", tr("Release notes must contain a ## [version] section matching the version above.", "Les notes doivent contenir une section ## [version] correspondant à la version ci-dessus."));
    dirty_ |= input("##changelog", p.changelog, true, 250);
}
void Studio::draw_install() {
    auto& m = project_->manifest;
    const auto install = m.value("install", json::object());
    const auto scopes = install.value("scopes", json::array({"user"}));
    bool user = std::find(scopes.begin(), scopes.end(), json("user")) != scopes.end();
    bool machine = std::find(scopes.begin(), scopes.end(), json("machine")) != scopes.end();
    bool changed = ImGui::Checkbox(tr("Allow personal installation", "Autoriser l’installation personnelle"), &user);
    changed |= ImGui::Checkbox(tr("Allow shared installation", "Autoriser l’installation partagée"), &machine);
    if (changed) { m["install"]["scopes"] = json::array(); if(user) m["install"]["scopes"].push_back("user"); if(machine) m["install"]["scopes"].push_back("machine"); dirty_ = true; }
    std::string scope = string_value(install, "default_scope", "user");
    if (ImGui::BeginCombo(tr("Default scope", "Périmètre par défaut"), scope.c_str())) {
        for(auto* name : {"user", "machine"}) if(ImGui::Selectable(name, scope == name)) {m["install"]["default_scope"] = name; dirty_ = true;}
        ImGui::EndCombo();
    }
    field("/install/default_dir/user", "Personal installation folder", "Dossier d’installation personnelle");
    field("/install/default_dir/machine", "Shared installation folder", "Dossier d’installation partagée");
    ImGui::TextWrapped("%s", tr("Leave custom default folders unset to use engine defaults. First installations require an empty destination. Use the advanced manifest for migration actions.",
                              "Laissez les dossiers personnalisés non définis pour utiliser les valeurs du moteur. Une première installation exige une destination vide. Les actions de migration sont accessibles dans le manifeste avancé."));
    flag("/install/allow_custom_dir", "Allow choosing another folder", "Autoriser le choix d’un autre dossier", true);
    flag("/install/launch_after_install", "Offer to start the application", "Proposer de lancer l’application", true);
    ImGui::Separator();
    field("/paths/config", "Configuration path (optional)", "Chemin de configuration (facultatif)");
    field("/paths/data", "Data path (optional)", "Chemin des données (facultatif)");
    field("/paths/cache", "Cache path (optional)", "Chemin du cache (facultatif)");
    ImGui::TextWrapped("%s", tr("Keep user documents outside managed program files. Existing paths and settings can be retained during migration.",
                              "Conservez les documents utilisateur hors des fichiers du programme gérés. Les chemins et réglages existants peuvent être conservés lors d’une migration."));
}
void Studio::draw_components() {
    auto& m = project_->manifest;
    ImGui::TextWrapped("%s", tr("Components select optional file groups. Options supply application settings. Complex types and conditions remain editable in the advanced manifest.",
                              "Les composants sélectionnent des groupes de fichiers facultatifs. Les options fournissent les réglages applicatifs. Les types complexes et conditions restent modifiables dans le manifeste avancé."));
    if (ImGui::Button(tr("Add component", "Ajouter un composant"))) {
        if(!m.contains("components")) m["components"] = json::array();
        m["components"].push_back({{"id", "component" + std::to_string(m["components"].size()+1)}, {"label", {{"en","Component"},{"fr","Composant"}}}, {"required",false}, {"default_selected",true}, {"files",json::array()}}); dirty_ = true;
    }
    if(m.contains("components") && m["components"].is_array()) {
        auto& list=m["components"];
        for(size_t i=0;i<list.size();++i){
            auto& c=list[i]; if(!c.is_object()) continue;
            ImGui::PushID(static_cast<int>(i));
            if(ImGui::CollapsingHeader((string_value(c,"id")+"##component").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                dirty_ |= edit_text("ID",c,"id"); localized(c,"label");
                dirty_ |= edit_bool(tr("Required", "Obligatoire"),c,"required");
                dirty_ |= edit_bool(tr("Selected by default", "Sélectionné par défaut"),c,"default_selected",true);
                auto files=lines(c.value("files",json::array())); ImGui::TextUnformatted(tr("File globs, one per line", "Motifs de fichiers, un par ligne"));
                if(input("##globs",files,true,85)){c["files"]=split_lines(files);dirty_=true;}
                if(ImGui::Button(tr("Remove component", "Retirer le composant"))){list.erase(list.begin()+static_cast<json::difference_type>(i));dirty_=true;ImGui::PopID();break;}
            } ImGui::PopID();
        }
    }
    ImGui::Separator();
    if(ImGui::Button(tr("Add Boolean option", "Ajouter une option booléenne"))) {
        if(!m.contains("options"))m["options"]=json::array();
        m["options"].push_back({{"id","option"+std::to_string(m["options"].size()+1)}, {"type","bool"}, {"label",{{"en","Option"},{"fr","Option"}}}, {"default",false}});dirty_=true;
    }
    if(m.contains("options") && m["options"].is_array()) {
        auto& list=m["options"];
        for(size_t i=0;i<list.size();++i){
            auto& o=list[i];if(!o.is_object())continue;ImGui::PushID(static_cast<int>(i)+10000);
            if(ImGui::CollapsingHeader((string_value(o,"id")+"##option").c_str())){
                dirty_|=edit_text("ID",o,"id");localized(o,"label");
                if(string_value(o,"type")=="bool")dirty_|=edit_bool(tr("Enabled by default", "Activée par défaut"),o,"default");
                else ImGui::TextWrapped("%s",tr("Edit this option’s type/default/choices in the advanced manifest.","Modifiez le type, la valeur et les choix de cette option dans le manifeste avancé."));
                if(ImGui::Button(tr("Remove option","Retirer l’option"))){list.erase(list.begin()+static_cast<json::difference_type>(i));dirty_=true;ImGui::PopID();break;}
            }ImGui::PopID();
        }
    }
}
void Studio::draw_prerequisites() {
    auto& m=project_->manifest;
    ImGui::TextWrapped("%s", tr("Use an engine catalog ID, such as vcredist-2015-2022, dotnet-desktop-runtime, git or python. The engine validates IDs and definitions. Custom definitions remain available in the advanced manifest.",
                              "Utilisez un identifiant du catalogue moteur, tel que vcredist-2015-2022, dotnet-desktop-runtime, git ou python. Le moteur valide les identifiants et définitions. Les définitions personnalisées restent accessibles dans le manifeste avancé."));
    if(ImGui::Button(tr("Add prerequisite","Ajouter un prérequis"))){
        if(!m.contains("prerequisites"))m["prerequisites"]=json::array();
        m["prerequisites"].push_back({{"id",os_name()=="win"?"vcredist-2015-2022":"git"},{"arch",system_arch()},{"required",true}});dirty_=true;
    }
    if(!m.contains("prerequisites")||!m["prerequisites"].is_array())return;
    auto& list=m["prerequisites"];
    for(size_t i=0;i<list.size();++i){auto& r=list[i];if(!r.is_object())continue;ImGui::PushID(static_cast<int>(i));
        ImGui::Separator();dirty_|=edit_text(tr("Catalog ID","Identifiant du catalogue"),r,"id");
        dirty_|=edit_text(tr("Minimum version (optional)","Version minimale (facultative)"),r,"min_version");
        dirty_|=edit_text(tr("Architecture","Architecture"),r,"arch");dirty_|=edit_bool(tr("Required","Obligatoire"),r,"required",true);
        if(ImGui::Button(tr("Remove","Retirer"))){list.erase(list.begin()+static_cast<json::difference_type>(i));dirty_=true;ImGui::PopID();break;}ImGui::PopID();}
}
void Studio::draw_shortcuts() {
    auto& m=project_->manifest;
    if(ImGui::Button(tr("Add shortcut","Ajouter un raccourci"))){
        if(!m.contains("integration"))m["integration"]=json::object();
        if(!m["integration"].contains("shortcuts"))m["integration"]["shortcuts"]=json::array();
        const auto exe=project_->platform.starts_with("win-")?"windows":"linux";
        const auto main=m.value("platforms",json::object()).value(exe,json::object()).value("main_executable",std::string{});
        m["integration"]["shortcuts"].push_back({{"location","start_menu"},{"name","{app.name}"},{"target","{install_dir}/"+main}});dirty_=true;
    }
    const json::json_pointer ptr("/integration/shortcuts");
    if(m.contains(ptr)&&m[ptr].is_array()){
        auto& list=m[ptr];
        for(size_t i=0;i<list.size();++i){auto& s=list[i];if(!s.is_object())continue;ImGui::PushID(static_cast<int>(i));
            ImGui::Separator();auto where=string_value(s,"location","start_menu");
            if(ImGui::BeginCombo(tr("Location","Emplacement"),where.c_str())){for(auto* name:{"start_menu","desktop","startup"})if(ImGui::Selectable(name,where==name)){s["location"]=name;dirty_=true;}ImGui::EndCombo();}
            dirty_|=edit_text(tr("Name","Nom"),s,"name");dirty_|=edit_text(tr("Target","Cible"),s,"target");
            dirty_|=edit_text(tr("Arguments","Arguments"),s,"args");dirty_|=edit_text(tr("Option ID (optional)","Identifiant d’option (facultatif)"),s,"option");
            if(ImGui::Button(tr("Remove shortcut","Retirer le raccourci"))){list.erase(list.begin()+static_cast<json::difference_type>(i));dirty_=true;ImGui::PopID();break;}ImGui::PopID();}
    }
    ImGui::Spacing();ImGui::TextWrapped("%s",tr("File associations, URL protocols, PATH, registry and hooks can be configured in the advanced manifest. Imported entries are preserved.",
        "Les associations, protocoles URL, PATH, registre et hooks se configurent dans le manifeste avancé. Les entrées importées sont conservées."));
}
void Studio::draw_signing() {
    auto& project = *project_;
    auto& signing = project.manifest["signing"];
    const std::vector<std::string> modes = {"sigstore", "ed25519", "root", "cosign", "github"};
    const char* labels_en[] = {"Sigstore / cosign — identity, no persistent signing key", "Ed25519 — existing key pair", "Root authority + authorized Ed25519 release keys", "Cosign public key — local encrypted key or KMS", "GitHub only — no publisher signature"};
    const char* labels_fr[] = {"Sigstore / cosign — identité, sans clé de signature persistante", "Ed25519 — paire de clés actuelle", "Autorité racine + clés de release Ed25519 autorisées", "Clé publique cosign — clé chiffrée locale ou KMS", "GitHub seul — sans signature éditeur"};
    auto mode = signing.value("mode", "ed25519");
    int selected = static_cast<int>(std::find(modes.begin(), modes.end(), mode) - modes.begin());
    if (selected >= static_cast<int>(modes.size())) selected = 1;
    ImGui::TextUnformatted(tr("Update verification policy", "Politique de vérification des mises à jour"));
    if (ImGui::Combo("##trust-mode", &selected, lang_ == "fr" ? labels_fr : labels_en, 5)) {
        const auto previous_key = signing.value("publisher_key", "");
        const auto previous_root = signing.value("root_key", "");
        mode = modes[selected]; signing = {{"mode", mode}};
        if (mode == "ed25519" || mode == "root") signing["publisher_key"] = previous_key;
        if (mode == "root") signing["root_key"] = previous_root;
        if (mode == "github") project.signing_provider = "local";
        root_keys_initialized_ = false; dirty_ = true;
    }
    ImGui::TextWrapped("%s", tr("An installed application pins this choice. A release cannot silently change its authority, identity or switch to unsigned updates. Windows, Linux and portable editions of one application should share the same public policy.",
        "Une application installée conserve ce choix. Une release ne peut pas changer silencieusement son autorité, son identité ou passer sans signature. Les éditions Windows, Linux et portables d’une même application utilisent la même politique publique."));
    if (mode != "github") {
        const char* provider_en[] = {"Sign on this computer", "Prepare locally; sign with GitHub Actions"};
        const char* provider_fr[] = {"Signer sur cet ordinateur", "Préparer localement ; signer avec GitHub Actions"};
        int provider = project.signing_provider == "github_actions" ? 1 : 0;
        if (ImGui::Combo(tr("Signing execution", "Exécution de la signature"), &provider, lang_ == "fr" ? provider_fr : provider_en, 2)) {
            project.signing_provider = provider ? "github_actions" : "local"; dirty_ = true;
        }
        if (provider) ImGui::TextWrapped("%s", tr("Generation prepares a draft on this computer. Starting the signing workflow is a separate explicit action and consumes GitHub Actions minutes. Existing Ed25519 keys belong in CYINSTALLER_SIGNING_KEY; Sigstore uses GitHub OIDC; KMS credentials remain in the workflow environment.",
            "La génération prépare un brouillon sur cet ordinateur. Le lancement du workflow de signature est une action explicite séparée et consomme des minutes GitHub Actions. Les clés Ed25519 existantes vont dans CYINSTALLER_SIGNING_KEY ; Sigstore utilise OIDC GitHub ; les accès KMS restent dans l’environnement du workflow."));
        if (provider) {
            if (input(tr("Signing workflow filename", "Nom du fichier de workflow de signature"), project.signing_workflow)) dirty_ = true;
            if (input(tr("Workflow ref", "Référence du workflow"), project.signing_ref)) dirty_ = true;
            path_field("github-cli", "GitHub CLI executable (optional, otherwise PATH)", "Exécutable GitHub CLI (facultatif, sinon PATH)", project.github_cli, false, false);
            ImGui::Checkbox(tr("Publish after the returned signature is verified", "Publier après vérification de la signature reçue"), &project.publish_after_signing);
            if (ImGui::Button(tr("Export the manual signing workflow template", "Exporter le modèle de workflow de signature manuelle"))) attempt([&] {
                if ((!project.signing_workflow.ends_with(".yml") && !project.signing_workflow.ends_with(".yaml")) ||
                    project.signing_workflow.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-") != std::string::npos)
                    throw std::runtime_error(tr("Use a workflow filename, not a path.", "Utilisez un nom de fichier de workflow, pas un chemin."));
                const auto source = engine_ / "templates/sign-release.yml";
                const auto destination = project.root() / ".github/workflows" / path_from_utf8(project.signing_workflow);
                if (fs::exists(destination)) throw std::runtime_error(tr("A workflow already exists; review it without overwriting it.", "Un workflow existe déjà ; examinez-le sans l’écraser."));
                fs::create_directories(destination.parent_path()); fs::copy_file(source, destination);
                status_ = tr("Workflow template exported. Configure its pinned engine URL/checksum and secrets before use.", "Modèle exporté. Configurez son URL/empreinte moteur épinglées et ses secrets avant utilisation.");
            });
        }
    }
    if (mode == "ed25519" || mode == "root") {
        field("/signing/publisher_key", "Release public key", "Clé publique de release");
        if (project.signing_provider == "local") {
            path_field("secret", "Release private key — this session only", "Clé privée de release — cette session uniquement", secret_, false, false);
            if (ImGui::Button(tr("Use this key’s public key", "Utiliser la clé publique correspondante"))) attempt([&] {
                signing["publisher_key"] = public_key_of(read_secret(secret_)); dirty_ = true;
            });
        }
        if (ImGui::Button(tr("Create a new release key pair…", "Créer une paire de clés de release…"))) key_dialog_ = true;
        ImGui::TextWrapped("%s", tr("A new key is for a new application or an authorized rotation. Private files and their locations are not saved in studio.json.",
            "Une nouvelle clé sert à une nouvelle application ou à une rotation autorisée. Les fichiers privés et leurs emplacements ne sont pas enregistrés dans studio.json."));
    }
    if (mode == "root") {
        ImGui::Separator();
        field("/signing/root_key", "Root authority public key", "Clé publique de l’autorité racine");
        path_field("root-policy", "Public authorization document", "Document public d’autorisation", project.root_policy, false);
        if (ImGui::CollapsingHeader(tr("Manage root authorizations and revocations", "Gérer les autorisations et révocations racine"))) {
            ImGui::TextWrapped("%s", tr("Keep the root private key separate from daily release keys. Publish the signed authorization as cyinstaller-trust.json in the cyinstaller-trust prerelease, independently of application releases. Revocation takes effect when clients receive the newer policy; expiration bounds offline reuse.",
                "Gardez la clé privée racine séparée des clés de release courantes. Publiez l’autorisation signée sous cyinstaller-trust.json dans la prérelease cyinstaller-trust, indépendamment des releases applicatives. La révocation prend effet lorsque les clients reçoivent la nouvelle politique ; l’expiration limite sa réutilisation hors ligne."));
            path_field("root-secret", "Root private key — this session only", "Clé privée racine — cette session uniquement", root_secret_, false, false);
            if (ImGui::Button(tr("Create a separate root key pair…", "Créer une paire de clés racine séparée…"))) attempt([&] {
                if (const auto folder = ui::pick_folder({})) { root_secret_ = path_from_utf8(create_signing_key(project, *folder, true)); dirty_ = true; root_keys_initialized_ = false; }
            });
            if (!root_keys_initialized_) {
                root_keys_text_ = signing.value("publisher_key", ""); root_version_ = 1;
                if (!project.root_policy.empty() && fs::is_regular_file(project.root_policy)) {
                    const auto doc = read_json_file(project.root_policy).at("signed"); root_keys_text_ = lines(doc.at("keys")); root_version_ = doc.at("version").get<uint64_t>() + 1;
                }
                root_keys_initialized_ = true;
            }
            ImGui::TextUnformatted(tr("Authorized public release keys, one per line", "Clés publiques de release autorisées, une par ligne"));
            input("##root-authorized", root_keys_text_, true, 75);
            if (ImGui::Button(tr("Add the current release public key", "Ajouter la clé publique de release courante"))) {
                auto keys = split_lines(root_keys_text_); const auto key = signing.value("publisher_key", "");
                if (!key.empty() && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
                root_keys_text_ = lines(keys);
            }
            ImGui::InputScalar(tr("Root policy version", "Version de la politique racine"), ImGuiDataType_U64, &root_version_);
            ImGui::InputInt(tr("Validity in days (1–365)", "Validité en jours (1–365)"), &root_days_);
            ImGui::Checkbox(tr("Revoke all release keys", "Révoquer toutes les clés de release"), &root_revoke_all_);
            if (ImGui::Button(tr("Sign the public authorization document", "Signer le document public d’autorisation"))) attempt([&] {
                const auto secret = read_secret(root_secret_);
                if (public_key_of(secret) != signing.value("root_key", "")) throw std::runtime_error(tr("Root private and public keys do not match.", "Les clés privée et publique racine ne correspondent pas."));
                auto keys = root_revoke_all_ ? std::vector<std::string>{} : split_lines(root_keys_text_).get<std::vector<std::string>>();
                if ((!root_revoke_all_ && keys.empty()) || root_days_ < 1 || root_days_ > 365) throw std::runtime_error(tr("Set authorized keys and a validity of 1–365 days.", "Renseignez les clés autorisées et une validité de 1 à 365 jours."));
                if (project.root_policy.empty()) project.root_policy = project.manifest_file.parent_path() / "assets/cyinstaller-trust.json";
                if (fs::is_regular_file(project.root_policy)) {
                    const auto old = verify_root_policy(read_json_file(project.root_policy), project.manifest["app"].value("id", ""), signing.value("root_key", ""), 0, false);
                    if (root_version_ <= old.at("version").get<uint64_t>()) throw std::runtime_error(tr("The root policy version must increase.", "La version de la politique racine doit augmenter."));
                }
                write_json_atomic(project.root_policy, create_root_policy(project.manifest["app"].value("id", ""), secret, keys, root_version_, static_cast<int64_t>(std::time(nullptr)) + int64_t(root_days_) * 86400));
                dirty_ = true; status_ = tr("Public root document signed; publish it to the trust prerelease.", "Document racine public signé ; publiez-le dans la prérelease de confiance.");
            });
            if (ImGui::Button(tr("Publish this public root authorization on GitHub", "Publier cette autorisation racine publique sur GitHub"))) attempt([&] {
                if (!save()) return;
                const auto loaded = load_manifest_file(project.manifest_file);
                if (!loaded.ok()) throw std::runtime_error(tr("Save a valid project first.", "Enregistrez d’abord un projet valide."));
                const auto manifest = *loaded.manifest; const auto document = project.root_policy; const auto gh = project.github_cli;
                runner_.start([manifest, document, gh](OperationContext& context) { context.cancel.throw_if_cancelled(); auto result = publish_root_authorization(document, manifest, gh); result["operation"] = "publish_root"; return result; }, lang_);
                result_seen_ = false;
            });
        }
    }
    if (mode == "sigstore" || mode == "cosign") {
        path_field("cosign-exe", "Approved cosign 3.1.4 executable — session only", "Exécutable cosign 3.1.4 approuvé — session uniquement", project.signing_session.cosign_exe, false, false);
        if (mode == "sigstore") {
            field("/signing/certificate_identity", "Expected certificate identity (exact)", "Identité de certificat attendue (exacte)");
            field("/signing/certificate_oidc_issuer", "Expected OIDC issuer (HTTPS, exact)", "Émetteur OIDC attendu (HTTPS, exact)");
            path_field("sigstore-root", "Public Sigstore trusted_root.json", "trusted_root.json public Sigstore", project.sigstore_root, false);
            if (ImGui::Button(tr("Retrieve authenticated public Sigstore roots", "Récupérer les racines publiques Sigstore authentifiées"))) attempt([&] {
                const auto tool = project.signing_session.cosign_exe.empty() ? engine_ / exe_name("cosign") : project.signing_session.cosign_exe;
                if (project.sigstore_root.empty()) project.sigstore_root = project.manifest_file.parent_path() / "assets/sigstore-trusted-root.json";
                fetch_sigstore_trusted_root(tool, project.sigstore_root); dirty_ = true;
                status_ = tr("Public trust root retrieved through Sigstore TUF.", "Racine publique récupérée via TUF Sigstore.");
            });
            ImGui::TextWrapped("%s", tr("Sigstore creates an ephemeral signing key after identity login. No persistent publisher private key is needed. The bundle, identity and timestamps are public in transparency services; verification pins the exact identity and issuer, and checks the log and trust roots. Package cosign and the public trust root with each target engine.",
                "Sigstore crée une clé de signature éphémère après connexion à votre identité. Aucune clé privée éditeur persistante n’est nécessaire. Le bundle, l’identité et les horodatages sont publics dans les services de transparence ; la vérification contrôle l’identité exacte, l’émetteur, le journal et les racines de confiance. Embarquez cosign et la racine publique avec chaque moteur cible."));
            if (project.signing_provider == "local") ImGui::Checkbox(tr("Allow identity login and public Sigstore logging", "Autoriser la connexion et le journal public Sigstore"), &project.signing_session.allow_identity_login);
        } else {
            ImGui::TextUnformatted(tr("Pinned public key (PEM)", "Clé publique épinglée (PEM)"));
            auto public_key = signing.value("cosign_public_key", "");
            if (input("##cosign-public", public_key, true, 90)) { signing["cosign_public_key"] = public_key; dirty_ = true; }
            if (project.signing_provider == "local") {
                ImGui::TextUnformatted(tr("Encrypted key path or KMS URI — this session only", "Chemin de clé chiffrée ou URI KMS — cette session uniquement"));
                input("##cosign-reference", project.signing_session.cosign_key);
                bool password_override = project.signing_session.cosign_password.has_value();
                if (ImGui::Checkbox(tr("Enter an encrypted-key password for this session", "Saisir le mot de passe de clé chiffrée pour cette session"), &password_override)) {
                    if (password_override) project.signing_session.cosign_password = ""; else project.signing_session.cosign_password.reset();
                }
                if (project.signing_session.cosign_password) input(tr("Key password — never saved", "Mot de passe de clé — jamais enregistré"), *project.signing_session.cosign_password, false, 0, ImGuiInputTextFlags_Password);
                if (ImGui::Button(tr("Read public key through cosign", "Lire la clé publique via cosign"))) attempt([&] {
                    const auto tool = project.signing_session.cosign_exe.empty() ? engine_ / exe_name("cosign") : project.signing_session.cosign_exe;
                    signing["cosign_public_key"] = cosign_public_key(tool, project.signing_session.cosign_key, project.signing_session.cosign_password); dirty_ = true;
                });
            }
            ImGui::TextWrapped("%s", tr("Cosign supports provider-specific references such as awskms://, gcpkms://, azurekms://, hashivault://, openbao:// and ovhcloud://. Configure provider credentials in the authoring environment. End users verify with the embedded public key and need no KMS credentials or KMS access. This mode verifies that public key directly; it does not require a transparency log.",
                "Cosign prend en charge les références propres aux fournisseurs : awskms://, gcpkms://, azurekms://, hashivault://, openbao:// et ovhcloud://. Configurez les accès du fournisseur dans l’environnement de publication. Les utilisateurs vérifient avec la clé publique embarquée, sans identifiant ni accès au KMS. Ce mode vérifie directement cette clé publique ; il ne nécessite pas de journal de transparence."));
        }
    }
    if (mode == "github") ImGui::TextWrapped("%s", tr("No publisher signing key or cosign is required. Updates trust the configured GitHub repository over HTTPS and verify downloaded files against its checksums. Someone controlling the repository can replace both files and checksums. Existing signed installations cannot be switched to this mode by an update.",
        "Aucune clé de signature éditeur ni cosign n’est nécessaire. Les mises à jour font confiance au dépôt GitHub configuré en HTTPS et comparent les fichiers aux empreintes qu’il fournit. Une personne contrôlant le dépôt peut remplacer à la fois les fichiers et leurs empreintes. Une mise à jour ne peut pas basculer une installation signée existante vers ce mode."));
    ImGui::Separator();
    field("/update/default_channel","Default update channel","Canal de mise à jour par défaut");
    auto& m=project_->manifest;const json::json_pointer ptr("/update/channels");
    auto channels=lines(m.contains(ptr)?m[ptr]:json::array({"stable"}));ImGui::TextUnformatted(tr("Allowed channels, one per line","Canaux autorisés, un par ligne"));
    if(input("##channels",channels,true,65)){m[ptr]=split_lines(channels);dirty_=true;}
    flag("/update/auto_download","Automatically download updates","Télécharger automatiquement les mises à jour",true);
    flag("/update/confirm_startup","Require startup confirmation from the application","Exiger la confirmation du démarrage par l’application",false);
    ImGui::TextWrapped("%s",tr("Ed25519 signs update metadata. Windows Authenticode is a separate publisher signing operation; it is not enabled by creating these keys.",
        "Ed25519 signe les métadonnées de mise à jour. Authenticode Windows est une opération distincte de signature par l’éditeur ; créer ces clés ne l’active pas."));
}
void Studio::draw_json() {
    ImGui::TextWrapped("%s",tr("Edit the full manifest, including conditional options, custom prerequisites, hooks and legacy migration. Apply or discard this draft before leaving this page. Saving preserves all imported fields.",
        "Modifiez le manifeste complet : options conditionnelles, prérequis personnalisés, hooks et migration ancienne. Appliquez ou abandonnez ce brouillon avant de quitter la page. L’enregistrement conserve les champs importés."));
    if(input("##manifest",raw_,true,std::max(200.0f,ImGui::GetContentRegionAvail().y-90))) raw_dirty_=true;
    if(ImGui::Button(tr("Apply JSON draft","Appliquer le brouillon JSON"))){
        attempt([&] {
        const auto value=json::parse(raw_);
        if(!value.is_object())throw std::runtime_error(tr("The manifest must be an object.","Le manifeste doit être un objet."));
        const auto candidate=parse_manifest(value);
        if(!candidate.ok())throw std::runtime_error(candidate.error_summary());
        project_->manifest=value;dirty_=true;raw_dirty_=false;status_=tr("Draft applied.","Brouillon appliqué.");
        });
    }
    ImGui::SameLine();
    if(ImGui::Button(tr("Discard draft","Abandonner le brouillon"))){raw_=project_->manifest.dump(2);raw_dirty_=false;}
}
void Studio::draw_generate() {
    ImGui::TextWrapped("%s",tr("Generate a complete signed release: application ZIP, manifest, update.json + signature, engine archive, selected installers (.exe/.run/.deb), and optional online setup and autonomous portable archive.",
        "Générez une release signée complète : ZIP applicatif, manifeste, update.json et signature, archive moteur, installateurs sélectionnés (.exe/.run/.deb), et selon vos choix setup en ligne et archive portable autonome."));
    ImGui::TextWrapped("%s: %s",tr("Engine folder","Dossier du moteur"),path_to_utf8(engine_).c_str());
    ImGui::TextWrapped("%s: %s",tr("Target","Cible"),project_->platform.c_str());
    if(SemVer::parse(project_->version) && (project_->platform=="win-x64"||project_->platform=="linux-x64"||project_->platform=="linux-arm64")) ImGui::TextWrapped("%s: %s",tr("Output","Sortie"),path_to_utf8(project_->release_dir()).c_str());
    ImGui::BeginDisabled(runner_.running());
    if(ImGui::Button(tr("Validate generation","Valider la génération")))validate(true);
    ImGui::SameLine();
    if(ImGui::Button(tr("Generate release","Générer la release")))generate();
    if (project_->signing_provider == "github_actions") {
        if (ImGui::Button(tr("Send draft and start GitHub Actions signing", "Envoyer le brouillon et lancer la signature GitHub Actions"))) attempt([&] {
            if (!save()) return;
            const auto request = project_->github_signing_request(engine_);
            runner_.start([request](OperationContext& context) { return sign_release_on_github(request, context); }, lang_);
            result_seen_ = false;
            status_ = tr("Explicit GitHub signing requested; the workflow consumes Actions minutes.", "Signature GitHub explicitement demandée ; le workflow consomme des minutes Actions.");
        });
    }
    if(ImGui::Button(tr("Open output folder","Ouvrir le dossier de sortie")))ui::open_path(path_to_utf8(project_->output_dir));
    ImGui::EndDisabled();
    if(runner_.started()){
        const auto snapshot=runner_.sink().snapshot();
        ImGui::Separator();ImGui::TextWrapped("%s",snapshot.current_label.c_str());
        if(snapshot.progress_total)ImGui::ProgressBar(static_cast<float>(snapshot.progress_current)/static_cast<float>(snapshot.progress_total),ImVec2(-1,0));
        for(const auto& step:snapshot.steps)ImGui::BulletText("%s — %s",step.label.c_str(),std::string(to_string(step.status)).c_str());
        if(ImGui::BeginChild("log",ImVec2(0,180),ImGuiChildFlags_Borders)){for(const auto& line:snapshot.log)ImGui::TextWrapped("%s",line.c_str());}ImGui::EndChild();
    }
    for(const auto& issue:issues_){
        ImGui::PushStyleColor(ImGuiCol_Text,issue.warning?ImVec4(1,.8f,.35f,1):ImVec4(1,.48f,.4f,1));
        ImGui::TextWrapped("%s: %s",issue.field.c_str(),(lang_=="fr"?localize_message(issue.fr,lang_):issue.en).c_str());ImGui::PopStyleColor();
    }
}

void Studio::draw() {
    const auto* vp=ImGui::GetMainViewport();ImGui::SetNextWindowPos(vp->WorkPos);ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("CyInstallerStudio",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
    const float width=std::clamp(ImGui::GetContentRegionAvail().x*.22f,190.0f,260.0f);
    ImGui::BeginChild("sidebar",ImVec2(width,0),ImGuiChildFlags_Borders);
    ImGui::TextUnformatted("CyInstallerStudio");ImGui::TextDisabled("0.1.0");ImGui::Spacing();
    const char* titles_en[]={"Project","Application","Package & release notes","Installation","Components & options","Prerequisites","Shortcuts & integrations","Updates & signing","Advanced manifest","Generate"};
    const char* titles_fr[]={"Projet","Application","Paquet et notes de release","Installation","Composants et options","Prérequis","Raccourcis et intégrations","Mises à jour et signature","Manifeste avancé","Générer"};
    ImGui::BeginDisabled(runner_.running()||raw_dirty_);
    if(ImGui::Button(tr("New project…","Nouveau projet…"),ImVec2(-1,0)))request(Action::New);
    if(ImGui::Button(tr("Open project…","Ouvrir un projet…"),ImVec2(-1,0)))request(Action::Open);
    ImGui::BeginDisabled(!project_);
    if(ImGui::Button(tr("Save","Enregistrer"),ImVec2(-1,0)))save();
    ImGui::EndDisabled();ImGui::Separator();
    for(int i=0;i<10;++i){ImGui::BeginDisabled(i!=0&&!project_);if(ImGui::Selectable(lang_=="fr"?titles_fr[i]:titles_en[i],page_==i)){page_=i;if(i==8)raw_=project_->manifest.dump(2);}ImGui::EndDisabled();}
    ImGui::EndDisabled();ImGui::Spacing();
    if(ImGui::Button(lang_=="fr"?"English":"Français")){lang_=lang_=="fr"?"en":"fr";}
    ImGui::EndChild();ImGui::SameLine();ImGui::BeginGroup();
    ImGui::TextUnformatted(lang_=="fr"?titles_fr[page_]:titles_en[page_]);
    if(project_)ImGui::TextDisabled("%s%s",string_value(project_->manifest.value("app",json::object()),"name").c_str(),dirty_?" *":"");
    ImGui::Separator();
    ImGui::BeginChild("content",ImVec2(0,-70));
    ImGui::PushItemWidth(-1);ImGui::BeginDisabled(runner_.running()&&page_!=9);
    if(!project_)draw_project();
    else switch(page_){case 0:draw_project();break;case 1:draw_application();break;case 2:draw_package();break;case 3:draw_install();break;case 4:draw_components();break;case 5:draw_prerequisites();break;case 6:draw_shortcuts();break;case 7:draw_signing();break;case 8:draw_json();break;case 9:draw_generate();break;}
    ImGui::EndDisabled();ImGui::PopItemWidth();ImGui::EndChild();
    ImGui::Separator();ImGui::TextWrapped("%s",status_.c_str());ImGui::EndGroup();
    if(pending_!=Action::None){ImGui::OpenPopup("unsaved");if(ImGui::BeginPopupModal("unsaved",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextUnformatted(tr("Unsaved changes","Modifications non enregistrées"));
        ImGui::TextWrapped("%s",tr("Save the project before continuing? Unapplied JSON must be applied or discarded first.","Enregistrer le projet avant de continuer ? Un brouillon JSON doit d’abord être appliqué ou abandonné."));
        ImGui::BeginDisabled(raw_dirty_);if(ImGui::Button(tr("Save and continue","Enregistrer et continuer"))){if(save()){const auto a=pending_;ImGui::CloseCurrentPopup();attempt([&]{do_action(a);});}}ImGui::EndDisabled();ImGui::SameLine();
        if(ImGui::Button(tr("Discard changes","Abandonner les changements"))){const auto a=pending_;ImGui::CloseCurrentPopup();attempt([&]{do_action(a);});}ImGui::SameLine();
        if(ImGui::Button(tr("Cancel","Annuler"))){pending_=Action::None;ImGui::CloseCurrentPopup();}ImGui::EndPopup();}}
    if(key_dialog_){ImGui::OpenPopup("new-key");if(ImGui::BeginPopupModal("new-key",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextWrapped("%s",tr("Create a new publisher key only for a new application or a planned key rotation. Existing installed copies trust the old key.","Créez une nouvelle clé pour une nouvelle application ou une rotation préparée. Les copies déjà installées font confiance à l’ancienne clé."));
        if(ImGui::Button(tr("Choose private folder and create","Choisir un dossier privé et créer"))){
            attempt([&] {
            if(const auto folder=ui::pick_folder(fs::path{})){secret_=path_from_utf8(create_signing_key(*project_,*folder));path_buffers_.erase("secret");dirty_=true;status_=tr("Key pair created. Back up publisher.key securely.","Paire créée. Sauvegardez publisher.key dans un emplacement sûr.");}
            });
            key_dialog_=false;ImGui::CloseCurrentPopup();
        }ImGui::SameLine();if(ImGui::Button(tr("Cancel","Annuler"))){key_dialog_=false;ImGui::CloseCurrentPopup();}ImGui::EndPopup();}}
    ImGui::End();
}
void Studio::frame() {
    if(host_.close_requested()){host_.clear_close_request();request(Action::Close);}
    if(runner_.finished()&&!result_seen_){result_seen_=true;const auto result=runner_.result();
        if (result.value("code", 1) != 0) status_ = result.value("message", tr("Operation failed.", "Échec de l’opération."));
        else if (result.value("operation", "") == "publish_root") status_ = tr("Public root authorization published.", "Autorisation racine publique publiée.");
        else if (result.contains("draft")) status_ = result.value("draft", true) ? tr("Signed release verified; draft retained on GitHub.", "Release signée vérifiée ; brouillon conservé sur GitHub.") : tr("Signed release verified and published.", "Release signée vérifiée et publiée.");
        else if (result.value("signing_pending", false)) status_ = tr("Local draft prepared; complete the signing step before publication.", "Brouillon local préparé ; terminez la signature avant publication.");
        else status_ = tr("Installer and release generated successfully.", "Installeur et release générés avec succès.");}
    try{draw();}catch(const std::exception& e){error(e);}
    if(!capture_.empty()){
        ++frames_;
        if(frames_%12==0){host_.capture_png(capture_/path_from_utf8(std::to_string(page_)+"-studio.png"));}
        if(frames_%12==1&&frames_>12){++page_;if(page_>9){done_=true;page_=9;}if(page_==8&&project_)raw_=project_->manifest.dump(2);}
        if(frames_>150)done_=true;
    }
}
} // namespace cyi::studio
