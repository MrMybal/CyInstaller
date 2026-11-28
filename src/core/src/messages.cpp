// French versions of the engine's messages, matched by template (see cyi/messages.hpp).
//
// Each entry is an English template as written in the code, with {} for every variable part, and
// its French version. The French side may reorder the parts with {0}, {1}... A variable part that
// is itself a known message (the cause of an error...) is translated too.
// Keep the templates in sync with the code: tools/check_messages.py lists the ones missing here.

#include "cyi/messages.hpp"

#include <algorithm>
#include <mutex>
#include <regex>
#include <vector>

namespace cyi {

namespace {

struct Template {
    const char* en;
    const char* fr;
};

// clang-format off
const Template kFrench[] = {
    {"APT finished without registering the expected application version", "APT a terminé sans enregistrer la version applicative attendue"},
    {"APT requires an ASCII-armored OpenPGP public key, not the Ed25519 update key", "APT nécessite une clé publique OpenPGP au format ASCII armé, distincte de la clé Ed25519 des mises à jour"},
    {"Debian repair reinstalls the signed GitHub package and retains user data; do not supply a ZIP payload or reset configuration", "La réparation Debian réinstalle le paquet GitHub signé et conserve les données ; ne fournissez pas de payload ZIP et ne réinitialisez pas la configuration"},
    {"this directory is owned by a Debian package; restore its native registration before maintenance", "Ce dossier appartient à un paquet Debian ; rétablissez son enregistrement natif avant la maintenance"},
    {"the installed Debian manifest differs from the signed GitHub release", "Le manifeste Debian installé diffère de la release GitHub signée"},
    {"declare the matching Linux executable and architecture for Debian output", "Déclarez l’exécutable Linux et l’architecture correspondants pour la génération Debian"},
    {"the Debian package requires its local cyinstall engine", "Le paquet Debian nécessite son moteur cyinstall local"},
    {"the Debian registration template is missing; reinstall the trusted .deb with APT before using maintenance", "Le modèle d’enregistrement Debian est absent ; réinstallez le .deb de confiance avec APT avant la maintenance"},
    {"select an ASCII-armored OpenPGP public key; private keys are never imported", "Sélectionnez une clé publique OpenPGP au format ASCII armé ; les clés privées ne sont jamais importées"},
    {"the selected installer format must be generated on its matching operating system", "Le format d’installateur sélectionné doit être généré sur le système d’exploitation correspondant"},
    {"native Debian operations use the real package database; unset CYI_SANDBOX", "Les opérations Debian natives utilisent la véritable base des paquets ; retirez CYI_SANDBOX"},
    {"Building the Debian package", "Construction du paquet Debian"},
    {"Debian control fields must not contain newlines or NUL", "Les champs de contrôle Debian ne doivent contenir ni retour à la ligne ni caractère NUL"},
    {"Debian output requires dpkg-deb (the dpkg package)", "La génération Debian nécessite dpkg-deb (paquet dpkg)"},
    {"Debian package changes need administrator rights", "Les modifications du paquet Debian nécessitent les droits administrateur"},
    {"Debian package removed; per-user application data was retained", "Paquet Debian supprimé ; données applicatives des utilisateurs conservées"},
    {"Debian package state must be a root-owned directory without group/other write access", "L’état du paquet Debian doit appartenir à root sans droit d’écriture pour le groupe ou les autres utilisateurs"},
    {"Debian packages have a fixed component selection; change the package and rebuild it", "Les paquets Debian ont une sélection fixe de composants ; modifiez puis reconstruisez le paquet"},
    {"Debian packages require Linux with dpkg-deb and APT", "Les paquets Debian nécessitent Linux avec dpkg-deb et APT"},
    {"Debian registration must use the package's fixed installation directory", "L’enregistrement Debian doit utiliser le dossier d’installation fixe du paquet"},
    {"Installing the verified GitHub package with APT", "Installation du paquet GitHub vérifié avec APT"},
    {"Removing the Debian package with APT", "Suppression du paquet Debian avec APT"},
    {"a Debian update must retain the application, repository and package identity", "Une mise à jour Debian doit conserver l’identité de l’application, du dépôt et du paquet"},
    {"incomplete native Debian installation receipt", "Reçu d’installation Debian natif incomplet"},
    {"invalid Debian installation location or package identity", "Emplacement d’installation ou identité du paquet Debian invalide"},
    {"invalid application version for Debian package: {}", "Version applicative invalide pour le paquet Debian : {}"},
    {"invalid native Debian installation receipt", "Reçu d’installation Debian natif invalide"},
    {"no previous Debian package version is recorded", "Aucune version précédente du paquet Debian n’est enregistrée"},
    {"provide a valid Debian package name and maintainer", "Renseignez un nom de paquet Debian et un mainteneur valides"},
    {"select a Linux .run, .deb or portable output", "Sélectionnez une sortie Linux .run, .deb ou portable"},
    {"the Debian manifest does not match its installation record", "Le manifeste Debian ne correspond pas à son reçu d’installation"},
    {"the Debian manifest publisher key is not authorized by the signed rotation chain", "La clé éditeur du manifeste Debian n’est pas autorisée par la chaîne de rotation signée"},
    {"the Debian package database and CyInstaller receipt disagree; reconfigure the package with dpkg", "La base des paquets Debian et le reçu CyInstaller ne correspondent pas ; reconfigurez le paquet avec dpkg"},
    {"the Debian package identity, version or architecture does not match the signed release", "L’identité, la version ou l’architecture du paquet Debian ne correspond pas à la release signée"},
    {"the native rollback point does not match this installation", "Le point de retour arrière natif ne correspond pas à cette installation"},
    {"the optional APT OpenPGP public key file is missing", "Le fichier de clé publique OpenPGP du dépôt APT facultatif est absent"},
    {"the prepared Debian package changed after verification", "Le paquet Debian préparé a changé après sa vérification"},
    {"the previous Debian package is not cached; rollback may need GitHub: {}", "Le paquet Debian précédent n’est pas en cache ; le retour arrière peut nécessiter GitHub : {}"},
    {"the previous Debian release has the wrong version", "La release Debian précédente porte une mauvaise version"},
    {"the previous release has no Debian package", "La release précédente ne contient pas de paquet Debian"},
    {"this application ID already belongs to another machine installation", "Cet identifiant applicatif appartient déjà à une autre installation machine"},
    {"this installation belongs to a Debian package; use its signed GitHub .deb update or APT", "Cette installation appartient à un paquet Debian ; utilisez sa mise à jour .deb GitHub signée ou APT"},
    {"unsupported Debian package architecture: {}", "Architecture de paquet Debian non prise en charge : {}"},
    {"{} failed (exit {}): {}", "Échec de {} (code {}) : {}"},
    {"{} is required for Debian packages", "{} est nécessaire pour les paquets Debian"},
    {"Building the autonomous portable application", "Construction de l’application portable autonome"},
    {"a portable folder cannot be a filesystem root", "un dossier portable ne peut pas être la racine d’un système de fichiers"},
    {"a portable receipt requires its portable folder", "un reçu portable nécessite son dossier portable"},
    {"invalid portable application marker", "marqueur d’application portable invalide"},
    {"portable applications are removed by deleting their folder; back up user data first", "les applications portables se retirent en supprimant leur dossier ; sauvegardez d’abord les données utilisateur"},
    {"portable applications use the components packaged by their publisher", "les applications portables utilisent les composants empaquetés par leur éditeur"},
    {"portable configuration/data paths must remain stable across updates", "les chemins de configuration et de données portables doivent rester stables entre les mises à jour"},
    {"portable input contains reserved engine/updater paths", "l’entrée portable contient des chemins réservés au moteur ou à l’updater"},
    {"portable install_dir must be relative to its own folder", "le dossier install_dir portable doit être relatif à son propre dossier"},
    {"portable receipt does not match this portable folder", "le reçu portable ne correspond pas à ce dossier portable"},
    {"portable state cannot be mixed with installed application state", "l’état portable ne peut pas être mélangé à celui d’une application installée"},
    {"portable state cannot refer outside its application folder", "l’état portable ne peut pas référencer l’extérieur du dossier applicatif"},
    {"portable state escapes its application folder", "l’état portable sort de son dossier applicatif"},
    {"portable state must use relative paths", "l’état portable doit utiliser des chemins relatifs"},
    {"repair of portable applications requires re-extracting the portable archive while preserving user data", "la réparation d’une application portable nécessite de réextraire son archive en conservant les données utilisateur"},
    {"the portable engine folder escapes its application folder", "le dossier du moteur portable sort du dossier applicatif"},
    {"the portable state folder escapes its application folder", "le dossier d’état portable sort du dossier applicatif"},
    {"the portable-ready application folder has no main executable", "le dossier applicatif portable ne contient pas d’exécutable principal"},
    {"this engine belongs to a portable application; use its update command", "ce moteur appartient à une application portable ; utilisez sa commande de mise à jour"},
    {"this engine belongs to another portable application", "ce moteur appartient à une autre application portable"},
    {"this is not a portable receipt", "ce reçu n’est pas portable"},
    {"use the portable updater and its signed portable release assets", "utilisez l’updater portable et ses fichiers de release portable signés"},
    {"portable updates do not use machine scope", "les mises à jour portables n’utilisent pas le périmètre machine"},
    // --- steps ------------------------------------------------------------------------------------
    {"Building the package", "Construction du paquet"},
    {"Building the setups", "Construction des setups"},
    {"Checking installed files", "Vérification des fichiers installés"},
    {"Checking prerequisites", "Vérification des prérequis"},
    {"Cleaning up a previous installation", "Nettoyage d'une installation précédente"},
    {"Creating shortcuts and registering the application", "Création des raccourcis et enregistrement de l'application"},
    {"Downloading {}", "Téléchargement de {}"},
    {"Downloading {} {}", "Téléchargement de {} {}"},
    {"Extracting files", "Extraction des fichiers"},
    {"Extracting {} {}", "Extraction de {} {}"},
    {"Installing components", "Installation des composants"},
    {"Installing files", "Installation des fichiers"},
    {"Installing prerequisites (administrator)", "Installation des prérequis (administrateur)"},
    {"Installing {}", "Installation de {}"},
    {"Installing {} {}", "Installation de {} {}"},
    {"Preparing the engine", "Préparation du moteur"},
    {"Reading the release from {}", "Lecture de la version publiée depuis {}"},
    {"Removing application data", "Suppression des données de l'application"},
    {"Removing application files", "Suppression des fichiers de l'application"},
    {"Removing components", "Suppression des composants"},
    {"Removing shortcuts and registration", "Suppression des raccourcis et de l'enregistrement"},
    {"Restoring shortcuts and registration", "Restauration des raccourcis et de l'enregistrement"},
    {"Restoring {} file(s)", "Restauration de {} fichier(s)"},
    {"Restoring {} {}", "Restauration de {} {}"},
    {"Running {}", "Exécution de {}"},
    {"Saving installation state", "Enregistrement de l'état de l'installation"},
    {"Updating shortcuts and registration", "Mise à jour des raccourcis et de l'enregistrement"},
    {"Verifying package integrity", "Vérification de l'intégrité du paquet"},
    {"Waiting for the application to exit", "Attente de la fermeture de l'application"},
    {"Writing and signing update.json", "Écriture et signature de update.json"},
    {"{} is running", "{} est en cours d'exécution"},
    {"Closing the application", "Fermeture de l'application"},

    // --- results ----------------------------------------------------------------------------------
    {"{} {} installed in {}", "{} {} installé dans {}"},
    {"{} {} installed in {} (restart Windows to finish installing the prerequisites)",
     "{} {} installé dans {} (redémarrez Windows pour terminer l'installation des prérequis)"},
    {"{} has been uninstalled", "{} a été désinstallé"},
    {"{} has been uninstalled ({} folder(s) kept)", "{} a été désinstallé ({} dossier(s) conservé(s))"},
    {"{} {} repaired (no file needed restoring)", "{} {} réparé (aucun fichier à restaurer)"},
    {"{} {} repaired ({} file(s) restored)", "{} {} réparé ({} fichier(s) restauré(s))"},
    {"{} {}: installation OK", "{} {} : installation correcte"},
    {"{} {}: {} problem(s) found, run repair", "{} {} : {} problème(s) trouvé(s), lancez une réparation"},
    {"{} has been modified", "{} a été modifié"},
    {"nothing to change", "rien à changer"},
    {"{} {} is up to date", "{} {} est à jour"},
    {"{} {} is already up to date", "{} {} est déjà à jour"},
    {"{} {} is available (skipped)", "{} {} est disponible (version ignorée)"},
    {"{} {} is available (recommended)", "{} {} est disponible (recommandée)"},
    {"{} {} is available (optional)", "{} {} est disponible (facultative)"},
    {"{} {} is available (critical, mandatory)", "{} {} est disponible (critique, obligatoire)"},
    {"{} {} is available (recommended, mandatory)", "{} {} est disponible (recommandée, obligatoire)"},
    {"{} {} is available (optional, mandatory)", "{} {} est disponible (facultative, obligatoire)"},
    {"{} {} is downloaded and ready to install", "{} {} est téléchargée et prête à être installée"},
    {"{} updated from {} to {}", "{} mis à jour de {} vers {}"},
    {"{} rolled back from {} to {}", "{} revenu de {} à {}"},
    {"{} {} confirmed", "{} {} confirmé"},
    {"{} {}: nothing to confirm", "{} {} : rien à confirmer"},
    {"{} {} has not confirmed its startup yet (launch {} of {})",
     "{} {} n'a pas encore confirmé son démarrage (lancement {} sur {})"},
    {"{} {} was started {} times without confirming it works: going back to {} is suggested",
     "{} {} a été lancé {} fois sans confirmer qu'il fonctionne : il est conseillé de revenir à {}"},
    {"automatic checks are disabled", "les vérifications automatiques sont désactivées"},
    {"version {} will not be offered anymore", "la version {} ne sera plus proposée"},
    {"{} installer(s) downloaded and verified", "{} installeur(s) téléchargé(s) et vérifié(s)"},
    {"all required prerequisites are present", "tous les prérequis obligatoires sont présents"},
    {"prerequisites installed: restart Windows to finish", "prérequis installés : redémarrez Windows pour terminer"},
    {"prerequisites installed: restart Windows, then run the installation of {} again",
     "prérequis installés : redémarrez Windows, puis relancez l'installation de {}"},
    {"prerequisites installed: restart Windows, the installation of {} goes on by itself when you sign in again",
     "prérequis installés : redémarrez Windows, l'installation de {} reprendra d'elle-même à votre prochaine connexion"},
    {"the installation cannot go on by itself after the restart: {}",
     "l'installation ne pourra pas reprendre d'elle-même après le redémarrage : {}"},
    {"after the restart, at the next sign-in: {}", "après le redémarrage, à la prochaine connexion : {}"},
    {"cancelled", "annulé"},
    {"invalid manifest in a relayed question", "manifeste invalide dans une question transmise"},
    {"the console that started this copy is gone", "la console qui a lancé cette copie est fermée"},
    {"the command to run after the restart is longer than 259 characters",
     "la commande à lancer après le redémarrage dépasse 259 caractères"},
    {"release {} written to {}", "version {} écrite dans {}"},
    {"setup written: {}", "setup écrit : {}"},

    // --- logs -------------------------------------------------------------------------------------
    {"  missing  {}", "  absent  {}"},
    {"  too old  {}  (found {})", "  trop ancien  {}  (trouvé {})"},
    {"  missing  {}  (optional)", "  absent  {}  (facultatif)"},
    {"{} {} ({}) in {}", "{} {} ({}) dans {}"},
    {"{} {} ({}) in {} - clean", "{} {} ({}) dans {} - désinstallation complète"},
    {"{} {} is available ({})", "{} {} est disponible ({})"},
    {"{} {} is available ({}, mandatory)", "{} {} est disponible ({}, obligatoire)"},
    {"a previous \"{}\" did not finish: undoing its changes", "une opération « {} » précédente n'a pas abouti : annulation de ses changements"},
    {"a restart of Windows is needed to finish installing the prerequisites",
     "un redémarrage de Windows est nécessaire pour terminer l'installation des prérequis"},
    {"a restart of the computer is needed to finish installing the prerequisites",
     "un redémarrage de l'ordinateur est nécessaire pour terminer l'installation des prérequis"},
    {"prerequisites installed: restart the computer to finish", "prérequis installés : redémarrez l'ordinateur pour terminer"},
    {"installing {} with {}", "installation de {} avec {}"},
    {"libcurl is not installed: install the curl package of the distribution (libcurl4, libcurl)",
     "libcurl n'est pas installée : installez le paquet curl de la distribution (libcurl4, libcurl)"},
    {"reading the package lists again (apt-get update)", "nouvelle lecture des listes de paquets (apt-get update)"},
    {"{}: installed by the package manager of the system, nothing to download",
     "{} : installé par le gestionnaire de paquets du système, rien à télécharger"},
    {"{}: invalid package name \"{}\"", "{} : nom de paquet invalide « {} »"},
    {"{}: no package for {}", "{} : aucun paquet pour {}"},
    {"{}: no supported package manager (apt, dnf, zypper, pacman)",
     "{} : aucun gestionnaire de paquets pris en charge (apt, dnf, zypper, pacman)"},
    {"{}: the package manager returned {}", "{} : le gestionnaire de paquets a renvoyé {}"},
    {"administrator rights are needed to install the prerequisites", "les droits d'administrateur sont nécessaires pour installer les prérequis"},
    {"administrator rights refused: optional prerequisites skipped", "droits d'administrateur refusés : prérequis facultatifs ignorés"},
    {"cannot delete shortcut {}", "impossible de supprimer le raccourci {}"},
    {"cannot delete {} (in use?)", "impossible de supprimer {} (fichier utilisé ?)"},
    {"cannot restart the application: {}", "impossible de relancer l'application : {}"},
    {"configuration reset: {}", "configuration réinitialisée : {}"},
    {"deleted registry key {}", "clé de registre supprimée : {}"},
    {"deleted {}", "supprimé : {}"},
    {"downgrading {} from {} to {}", "retour de {} de la version {} à la version {}"},
    {"downloading {} from {}", "téléchargement de {} depuis {}"},
    {"installing {} with winget ({})", "installation de {} avec winget ({})"},
    {"manifest copy not found in the installation: hooks are skipped", "copie du manifeste introuvable dans l'installation : hooks ignorés"},
    {"manifest {}: {}", "manifeste {} : {}"},
    {"manual download: {}", "téléchargement manuel : {}"},
    {"migrated {} -> {}", "migré : {} -> {}"},
    {"migrated, but the old folder is kept: {}", "migré, mais l'ancien dossier est conservé : {}"},
    {"migration skipped: {} is not empty", "migration ignorée : {} n'est pas vide"},
    {"missing prerequisite: {}", "prérequis manquant : {}"},
    {"missing: {}", "manquant : {}"},
    {"modified: {}", "modifié : {}"},
    {"offline: {}", "hors ligne : {}"},
    {"old uninstaller not found ({}): skipped", "ancien désinstalleur introuvable ({}) : ignoré"},
    {"old uninstaller not registered anymore: skipped", "ancien désinstalleur plus enregistré : ignoré"},
    {"optional prerequisite not installed: {}", "prérequis facultatif non installé : {}"},
    {"optional prerequisite still missing: {}", "prérequis facultatif toujours absent : {}"},
    {"prerequisites not checked: {}", "prérequis non vérifiés : {}"},
    {"removed {}", "supprimé : {}"},
    {"restarted {}", "relancé : {}"},
    {"rollback: {}", "annulation : {}"},
    {"rolling back changes", "annulation des changements"},
    {"rolling back to {}", "retour à la version {}"},
    {"running the operation with the engine of the release", "exécution de l'opération avec le moteur de la nouvelle version"},
    {"running the previous uninstaller: {}", "exécution de l'ancien désinstalleur : {}"},
    {"running: {} (pid {})", "en cours d'exécution : {} (pid {})"},
    {"signed {}", "signé : {}"},
    {"the application did not exit within 60 s", "l'application ne s'est pas fermée en 60 s"},
    {"the engine copy (_cyinstall) is incomplete", "la copie du moteur (_cyinstall) est incomplète"},
    {"the new version uses other configuration/data folders: existing data is not moved",
     "la nouvelle version utilise d'autres dossiers de configuration ou de données : les données existantes ne sont pas déplacées"},
    {"the previous operation could not be fully undone: run repair", "l'opération précédente n'a pas pu être entièrement annulée : lancez une réparation"},
    {"the publisher's signing key changed (rotation): new key trusted", "la clé de signature de l'éditeur a changé (rotation) : nouvelle clé acceptée"},
    {"the receipt of {} was lost: rebuilt from {}", "le reçu de {} était perdu : reconstruit depuis {}"},
    {"the package downloaded beforehand does not match update.json: downloading it again",
     "le paquet téléchargé auparavant ne correspond pas à update.json : nouveau téléchargement"},
    {"unknown integration type \"{}\" left in place", "type d'intégration inconnu « {} » laissé en place"},
    {"unreadable transaction journal: {}", "journal de transaction illisible : {}"},
    {"URL scheme \"{}:\" is already registered by another application: skipped", "le protocole « {}: » est déjà utilisé par une autre application : ignoré"},
    {"verified {}: {}", "vérifié {} : {}"},
    {"{} file(s) not installed by the setup were kept in {}", "{} fichier(s) non installé(s) par le setup ont été conservés dans {}"},
    {"{} is already opened by {}: {} is added to \"Open with\"", "{} est déjà ouvert par {} : {} est ajouté à « Ouvrir avec »"},
    {"{}: installer returned {} ({})", "{} : l'installeur a renvoyé {} ({})"},
    {"{}: {} not available, other checks passed", "{} : {} indisponible, les autres contrôles sont passés"},
    {"{}: asking for administrator rights", "{} : demande des droits d'administrateur"},
    {"an installation for one user runs without sudo or pkexec (or use --scope machine)",
     "une installation pour un seul utilisateur se lance sans sudo ni pkexec (ou utilisez --scope machine)"},

    // --- errors -----------------------------------------------------------------------------------
    {"a clean uninstallation deletes user data: confirm it with --yes", "une désinstallation complète supprime des données de l'utilisateur : confirmez avec --yes"},
    {"a machine-wide installation needs administrator rights: run from an elevated prompt",
     "une installation pour tous les utilisateurs demande les droits d'administrateur : lancez-la depuis une invite administrateur"},
    {"this machine-wide installation needs administrator rights: run from an elevated prompt",
     "cette installation pour tous les utilisateurs demande les droits d'administrateur : lancez la commande depuis une invite administrateur"},
    {"removing a machine-wide installation needs administrator rights: run from an elevated prompt",
     "désinstaller une installation pour tous les utilisateurs demande les droits d'administrateur : lancez la commande depuis une invite administrateur"},
    {"administrator rights were refused", "les droits d'administrateur ont été refusés"},
    {"another operation is already running on {}", "une autre opération est déjà en cours sur {}"},
    {"app-install.json has no valid version", "app-install.json ne contient pas de version valide"},
    {"app.id changed ({} -> {}): it must never change", "app.id a changé ({} -> {}) : il ne doit jamais changer"},
    {"application folder not found: {}", "dossier de l'application introuvable : {}"},
    {"archive entry escapes destination: {}", "une entrée de l'archive sort du dossier de destination : {}"},
    {"cannot create {}", "impossible de créer {}"},
    {"cannot extract {} (corrupted archive?)", "impossible d'extraire {} (archive endommagée ?)"},
    {"cannot install into {}: {}", "impossible d'installer dans {} : {}"},
    {"cannot open archive {}", "impossible d'ouvrir l'archive {}"},
    {"cannot reach {}", "impossible de joindre {}"},
    {"cannot read {}", "impossible de lire {}"},
    {"cannot update the cache in {}", "impossible de mettre à jour le cache dans {}"},
    {"cannot write {}", "impossible d'écrire {}"},
    {"cannot replace {}", "impossible de remplacer {}"},
    {"cannot move {} to {} (different volumes)", "impossible de déplacer {} vers {} (volumes différents)"},
    {"CHANGELOG has no section for version {}", "le CHANGELOG n'a pas de section pour la version {}"},
    {"channel \"{}\" is not offered by this application", "le canal « {} » n'est pas proposé par cette application"},
    {"checksum mismatch for {}", "somme de contrôle incorrecte pour {}"},
    {"checksum mismatch for {} (expected {}, got {})", "somme de contrôle incorrecte pour {} (attendu {}, obtenu {})"},
    {"cyinstaller.json does not match update.json", "cyinstaller.json ne correspond pas à update.json"},
    {"download cancelled", "téléchargement annulé"},
    {"engine not found: {}", "moteur introuvable : {}"},
    {"extraction cancelled", "extraction annulée"},
    {"GitHub API rate limit reached, try again later", "limite de requêtes de l'API GitHub atteinte, réessayez plus tard"},
    {"HTTP 404 for {}/{}", "HTTP 404 pour {}/{}"},
    {"HTTP {} for {}", "HTTP {} pour {}"},
    {"incomplete download ({} of {} bytes)", "téléchargement incomplet ({} octets sur {})"},
    {"invalid manifest in the release:\n{}", "manifeste invalide dans la version publiée :\n{}"},
    {"invalid manifest in version {}:\n{}", "manifeste invalide dans la version {} :\n{}"},
    {"invalid manifest:\n{}", "manifeste invalide :\n{}"},
    {"invalid version \"{}\"", "version « {} » invalide"},
    {"invalid version \"{}\" (expected x.y.z)", "version « {} » invalide (attendu : x.y.z)"},
    {"invalid zip archive {}", "archive zip invalide : {}"},
    {"license file not found: {}", "fichier de licence introuvable : {}"},
    {"missing prerequisites: {} (install them, or run again with --install-prereqs)",
     "prérequis manquants : {} (installez-les, ou relancez avec --install-prereqs)"},
    {"no matching file in the latest release of {}", "aucun fichier correspondant dans la dernière version de {}"},
    {"no package found in {} (expected {}-{}-<win|linux>-<arch>.zip)", "aucun paquet trouvé dans {} (attendu : {}-{}-<win|linux>-<arch>.zip)"},
    {"no previous version of {} is kept: nothing to roll back to", "aucune version précédente de {} n'est conservée : retour arrière impossible"},
    {"no publisher key: updates cannot be verified", "pas de clé d'éditeur : les mises à jour ne peuvent pas être vérifiées"},
    {"no release published for {}", "aucune version publiée pour {}"},
    {"no release published on {}", "aucune version publiée sur {}"},
    {"no signing key (CYINSTALLER_SIGNING_KEY)", "aucune clé de signature (CYINSTALLER_SIGNING_KEY)"},
    {"not deleting {}: {}", "{} n'est pas supprimé : {}"},
    {"not enough disk space ({} MB needed)", "espace disque insuffisant ({} Mo nécessaires)"},
    {"operation cancelled", "opération annulée"},
    {"option \"{}\" cannot be changed after installation", "l'option « {} » ne peut pas être changée après l'installation"},
    {"package not found: {}", "paquet introuvable : {}"},
    {"platform {} is not declared in the platforms of the manifest", "la plateforme {} n'est pas déclarée dans les plateformes du manifeste"},
    {"{} is not available for {}", "{} n'est pas disponible pour {}"},
    {"this release has no package for {}", "cette version n'a pas de paquet pour {}"},
    {"a {} release must be built on {}", "une version {} doit être construite sous {}"},
    {"the setup is incomplete (setup files missing)", "le setup est incomplet (fichiers du setup manquants)"},
    {"--from-package needs --package-manifest and --package-version", "--from-package demande --package-manifest et --package-version"},
    {"cannot move downloaded file to {}", "impossible de déplacer le fichier téléchargé vers {}"},
    {"pkexec is not available: run the command with sudo", "pkexec n'est pas disponible : lancez la commande avec sudo"},
    {"request failed for {}: {}", "la requête a échoué pour {} : {}"},
    {"{} already exists: not replaced", "{} existe déjà : non remplacé"},
    {"prerequisite {}: {}", "prérequis {} : {}"},
    {"prerequisites could not be installed: {}", "les prérequis n'ont pas pu être installés : {}"},
    {"previous installation cleanup failed: {}", "le nettoyage de l'installation précédente a échoué : {}"},
    {"receipt was written by a newer engine (schema {})", "le reçu a été écrit par un moteur plus récent (schéma {})"},
    {"refusing download from untrusted host: {}", "téléchargement refusé depuis un hôte non approuvé : {}"},
    {"refusing non-HTTPS URL: {}", "adresse non HTTPS refusée : {}"},
    {"skipped_versions can only be cleared (empty value)", "skipped_versions ne peut qu'être vidé (valeur vide)"},
    {"the application folder must not contain {}/ (reserved)", "le dossier de l'application ne doit pas contenir {}/ (réservé)"},
    {"the engine package has no {}", "le paquet du moteur ne contient pas {}"},
    {"the folder {} is not empty", "le dossier {} n'est pas vide"},
    {"the key to rotate from is the current signing.publisher_key", "la clé à remplacer est déjà signing.publisher_key"},
    {"the manifest copy in {} is missing or invalid", "la copie du manifeste dans {} est absente ou invalide"},
    {"the manifest copy of the installation is missing or invalid ({}): reinstall the application",
     "la copie du manifeste de l'installation est absente ou invalide ({}) : réinstallez l'application"},
    {"the manifest of the previous version is missing", "le manifeste de la version précédente est absent"},
    {"the manifest of version {} does not match update.json", "le manifeste de la version {} ne correspond pas à update.json"},
    {"the new version declares another application id", "la nouvelle version déclare un autre identifiant d'application"},
    {"the output folder is not empty: {}", "le dossier de sortie n'est pas vide : {}"},
    {"the package checksum is unknown: pass --sha256 or a local --payload", "la somme de contrôle du paquet est inconnue : passez --sha256 ou un --payload local"},
    {"the package does not contain {}", "le paquet ne contient pas {}"},
    {"the package does not contain {}: wrong version?", "le paquet ne contient pas {} : mauvaise version ?"},
    {"the package inside the setup is damaged", "le paquet contenu dans le setup est endommagé"},
    {"the package is for another application", "le paquet est destiné à une autre application"},
    {"the package must not contain the reserved folder {}/", "le paquet ne doit pas contenir le dossier réservé {}/"},
    {"the package was not published with the key of the installed application",
     "le paquet n'a pas été publié avec la clé de l'application installée"},
    {"the previous uninstaller returned {}", "l'ancien désinstalleur a renvoyé {}"},
    {"the previous uninstaller timed out", "l'ancien désinstalleur a dépassé son délai"},
    {"the release needs engine protocol {} and the downloaded engine is still too old",
     "la version publiée demande le protocole {} et le moteur téléchargé est encore trop ancien"},
    {"the release needs engine protocol {} but provides no engine", "la version publiée demande le protocole {} mais ne fournit pas de moteur"},
    {"the setup is incomplete ({} missing)", "le setup est incomplet ({} manquant)"},
    {"the signing command failed for {} (exit code {})", "la commande de signature a échoué pour {} (code {})"},
    {"the signing key does not match signing.publisher_key of the manifest", "la clé de signature ne correspond pas à signing.publisher_key du manifeste"},
    {"the update.json of version {} is not signed by the publisher", "le update.json de la version {} n'est pas signé par l'éditeur"},
    {"this program is not a setup", "ce programme n'est pas un setup"},
    {"this release has no package for win-{}", "cette version n'a pas de paquet pour win-{}"},
    {"too many redirects for {}", "trop de redirections pour {}"},
    {"uninstallation cancelled", "désinstallation annulée"},
    {"unknown component \"{}\"", "composant « {} » inconnu"},
    {"unknown prerequisite \"{}\"", "prérequis « {} » inconnu"},
    {"unknown setting \"{}\"", "réglage « {} » inconnu"},
    {"unknown setting \"{}\" (channel, auto_check, auto_download, skipped_versions)",
     "réglage « {} » inconnu (channel, auto_check, auto_download, skipped_versions)"},
    {"unsafe path in archive: \"{}\"", "chemin dangereux dans l'archive : « {} »"},
    {"update.json belongs to another application ({})", "update.json appartient à une autre application ({})"},
    {"update.json signature is invalid: the release was not published by the expected key",
     "la signature de update.json est invalide : la version n'a pas été publiée avec la clé attendue"},
    {"update.json uses schema {}, newer than this engine supports", "update.json utilise le schéma {}, plus récent que ce moteur"},
    {"version {} has no package for {}", "la version {} n'a pas de paquet pour {}"},
    {"version {} is mandatory and cannot be skipped", "la version {} est obligatoire et ne peut pas être ignorée"},
    {"version {} is not greater than the published {}", "la version {} n'est pas supérieure à la version publiée {}"},
    {"version {} is older than the installed {} (add --allow-downgrade to install it anyway)",
     "la version {} est plus ancienne que la version installée {} (ajoutez --allow-downgrade pour l'installer quand même)"},
    {"cannot write the downloaded file (is the disk full?)", "impossible d'écrire le fichier téléchargé (le disque est-il plein ?)"},
    {"cannot write the journal {}", "impossible d'écrire le journal {}"},
    {"damaged record in {}", "enregistrement endommagé dans {}"},
    {"unreadable journal {}", "journal illisible : {}"},
    {"hook {} skipped: file not found: {}", "hook {} ignoré : fichier introuvable : {}"},
    {"not deleting {}: it holds {}, which is kept", "{} n'est pas supprimé : il contient {}, qui est conservé"},
    {"receipt has an invalid version \"{}\"", "le reçu contient une version invalide « {} »"},
    {"the PATH variable cannot be read: it is left untouched", "la variable PATH est illisible : elle n'est pas modifiée"},
    {"the configuration folder {} is not reset: {}", "le dossier de configuration {} n'est pas réinitialisé : {}"},
    {"the downloaded engine of version {} changed after its verification: it was deleted, download it again",
     "le moteur téléchargé de la version {} a changé après sa vérification : il a été supprimé, téléchargez-le à nouveau"},
    {"the downloaded package of version {} changed after its verification: it was deleted, download it again",
     "le paquet téléchargé de la version {} a changé après sa vérification : il a été supprimé, téléchargez-le à nouveau"},
    {"the installation record of {} was rebuilt and is incomplete: run repair first",
     "l'enregistrement d'installation de {} a été reconstruit et est incomplet : lancez d'abord une réparation"},
    {"the installation record was rebuilt and lists no file yet: run repair to complete it",
     "l'enregistrement d'installation a été reconstruit et ne liste encore aucun fichier : lancez une réparation pour le compléter"},
    {"the installation record was rebuilt and lists no file: the files of the application stay in {} (run repair first, or uninstall with --clean)",
     "l'enregistrement d'installation a été reconstruit et ne liste aucun fichier : les fichiers de l'application restent dans {} "
     "(lancez d'abord une réparation, ou désinstallez avec --clean)"},
    {"the proxy of this network asks for a sign-in that could not be done automatically (HTTP 407)",
     "le proxy de ce réseau demande une authentification qui n'a pas pu se faire automatiquement (HTTP 407)"},
    {"the release v{} holds the update.json of version {}", "la version publiée v{} contient le update.json de la version {}"},
    {"the update did not happen: starting {} {} again", "la mise à jour n'a pas eu lieu : redémarrage de {} {}"},
    {"the update by the engine of the release failed ({})", "la mise à jour par le moteur de la version publiée a échoué ({})"},
    {"update.json: unexpected content ({})", "update.json : contenu inattendu ({})"},
    {"{} cannot be protected: it does not belong to the administrators",
     "{} ne peut pas être protégé : il n'appartient pas aux administrateurs"},
    {"{} is already in {} without its installation record: taking this installation over",
     "{} se trouve déjà dans {} sans son enregistrement d'installation : reprise de cette installation"},
    {"{}: unexpected answer from the download source ({})", "{} : réponse inattendue de la source de téléchargement ({})"},
    {"{} (rollback incomplete)", "{} (annulation incomplète)"},
    {"{} (rollback incomplete, run repair)", "{} (annulation incomplète, lancez une réparation)"},
    {"{} (rollback incomplete, see {})", "{} (annulation incomplète, voir {})"},
    {"{} cannot be installed with scope \"{}\"", "{} ne peut pas être installé avec la portée « {} »"},
    {"{} does not allow a custom folder", "{} n'autorise pas le choix du dossier"},
    {"{} exists and is not a folder", "{} existe et n'est pas un dossier"},
    {"{} expects true or false", "{} attend true ou false"},
    {"{} in the package does not match the installed version {}", "{} dans le paquet ne correspond pas à la version installée {}"},
    {"{} is not available for this architecture ({})", "{} n'est pas disponible pour cette architecture ({})"},
    {"{} is not in {}", "{} n'est pas dans {}"},
    {"{} is not installed", "{} n'est pas installé"},
    {"{} is not installed (no receipt, and no installation folder found: give it with --dir)",
     "{} n'est pas installé (pas de reçu, et aucun dossier d'installation trouvé : indiquez-le avec --dir)"},
    {"{} is running: close it and try again", "{} est en cours d'exécution : fermez-le et réessayez"},
    {"{} is still running: close it and try again", "{} est toujours en cours d'exécution : fermez-le et réessayez"},
    {"{} {} is already installed in {}", "{} {} est déjà installé dans {}"},
    {"{}: SHA-256 does not match the source", "{} : le SHA-256 ne correspond pas à la source"},
    {"{}: SHA-256 mismatch", "{} : SHA-256 incorrect"},
    {"{}: SHA-512 does not match the source", "{} : le SHA-512 ne correspond pas à la source"},
    {"{}: signed by \"{}\", expected {}", "{} : signé par « {} », attendu {}"},
    {"{}: the installer could not be verified", "{} : l'installeur n'a pas pu être vérifié"},
    {"{}: the installer has no valid digital signature", "{} : l'installeur n'a pas de signature numérique valide"},
    {"the previous update.json is not signed by signing.publisher_key nor by a key of the rotation chain: use --rotate-from <previous secret key>",
     "le update.json précédent n'est signé ni par signing.publisher_key ni par une clé de la chaîne de rotation : utilisez --rotate-from <ancienne clé secrète>"},
    {"signing.publisher_key changed since the previous release: installed copies would refuse the update. Use --rotate-from <previous secret key>",
     "signing.publisher_key a changé depuis la version précédente : les installations existantes refuseraient la mise à jour. Utilisez --rotate-from <ancienne clé secrète>"},
    {"the elevated copy ended without a result (exit code {})", "la copie élevée s'est arrêtée sans résultat (code {})"},
    {"cannot start {} for the desktop user (no desktop shell)", "impossible de lancer {} pour l'utilisateur du bureau (pas de bureau Windows)"},

    // --- questions --------------------------------------------------------------------------------
    {"A previous installation was found. Clean it up?", "Une installation précédente a été trouvée. La nettoyer ?"},
    {"Close {} now?", "Fermer {} maintenant ?"},
    {"Uninstall {} {}?", "Désinstaller {} {} ?"},
    {"Uninstall {} {} and delete its data?", "Désinstaller {} {} et supprimer ses données ?"},
    {"Install the missing prerequisites ({})?", "Installer les prérequis manquants ({}) ?"},
    {"Install the optional prerequisite {}?", "Installer le prérequis facultatif {} ?"},
    {"Install the optional prerequisite {} ({})?", "Installer le prérequis facultatif {} ({}) ?"},
    {"Install {} with winget instead?", "Installer {} avec winget à la place ?"},
};
// clang-format on

struct Compiled {
    std::regex  re;
    std::string fr;
    size_t      literal = 0;   // characters outside {}: the most specific template wins
};

const std::vector<Compiled>& french()
{
    static std::vector<Compiled> list;
    static std::once_flag        once;
    std::call_once(once, [] {
        for (const auto& t : kFrench) {
            const std::string en = t.en;
            std::string       pattern = "^";
            size_t            literal = 0;
            for (size_t i = 0; i < en.size(); ++i) {
                if (en.compare(i, 2, "{}") == 0) {
                    pattern += "([\\s\\S]*?)";
                    ++i;
                    continue;
                }
                const char c = en[i];
                if (std::string_view("\\^$.|?*+()[]{}").find(c) != std::string_view::npos) pattern += '\\';
                pattern += c;
                ++literal;
            }
            pattern += "$";
            list.push_back({std::regex(pattern), t.fr, literal});
        }
        std::stable_sort(list.begin(), list.end(), [](const Compiled& a, const Compiled& b) { return a.literal > b.literal; });
    });
    return list;
}

std::string translate(std::string_view message, int depth)
{
    const std::string text(message);
    if (depth > 3 || text.empty()) return text;
    for (const auto& t : french()) {
        std::smatch m;
        if (!std::regex_match(text, m, t.re)) continue;
        std::vector<std::string> parts;
        for (size_t i = 1; i < m.size(); ++i) parts.push_back(translate(m[i].str(), depth + 1));
        std::string out;
        size_t      next = 0;
        for (size_t i = 0; i < t.fr.size(); ++i) {
            const size_t close = t.fr[i] == '{' ? t.fr.find('}', i) : std::string::npos;
            const std::string inside = close == std::string::npos ? std::string() : t.fr.substr(i + 1, close - i - 1);
            const bool digits = !inside.empty() && std::all_of(inside.begin(), inside.end(), [](char c) { return c >= '0' && c <= '9'; });
            if (close != std::string::npos && (inside.empty() || digits)) {
                const size_t index = digits ? std::stoul(inside) : next++;   // {} in order, {n} by position
                if (index < parts.size()) out += parts[index];
                i = close;
                continue;
            }
            out += t.fr[i];
        }
        return out;
    }
    return text;
}

} // namespace

std::string localize_message(std::string_view message, std::string_view lang)
{
    if (lang.size() < 2 || (lang.substr(0, 2) != "fr" && lang.substr(0, 2) != "FR")) return std::string(message);
    try {
        return translate(message, 0);
    } catch (const std::exception&) {   // never let a translation break the output
        return std::string(message);
    }
}

} // namespace cyi
