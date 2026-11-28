CyInstallerStudio 0.1.0 - IN DEVELOPMENT / EN DEVELOPPEMENT
https://github.com/MrMybal/CyInstaller
MIT - Copyright (c) 2026 Cyberalien

FRANCAIS
Extraire toute l'archive dans un dossier accessible en ecriture. Lancer
CyInstallerStudio.exe sous Windows, ou ./CyInstallerStudio sous Linux.
Conserver cyinstall et cyinstall-ui a cote du Studio.

Creer un projet dans un dossier ou ouvrir son studio.json/cyinstaller.json.
Choisir le dossier contenant l'application deja compilee, son executable,
la version, le depot GitHub des releases et les notes de version.
Generer ou choisir une cle de signature conservee hors du projet, des sources
applicatives et des fichiers publies. Sauvegarder cette cle separement.
Valider puis generer : le Studio produit localement les fichiers signes et
les setups. Chaque systeme genere ses propres binaires. La signature facultative
sur GitHub Actions se lance par une commande explicite separee ; elle envoie
un brouillon et verifie la preuve retournee avant toute publication demandee.

Pour une application compatible avec un fonctionnement portable, activer
la release portable Windows et/ou Linux dans Paquet. Un dossier applicatif
portable distinct peut etre fourni. Publier l'ensemble des fichiers generes
dans la meme release GitHub. Le depot et les assets de l'application doivent
etre accessibles anonymement pour les mises a jour en ligne.

La copie portable contient CyInstallerUpdate.exe (Windows) ou CyInstallerUpdate
(Linux). Cet updater verifie, telecharge et applique les mises a jour signees
directement depuis la copie portable, sans Studio, setup ou elevation.
L'application peut aussi lancer _cyinstall/cyinstall-ui update ui --wait-pid
<PID> --relaunch, avec .exe sous Windows. Ses appels a _cyinstall/cyinstall
pour check/startup/confirm ciblent automatiquement cette copie portable.
Adapter l'application pour stocker ses donnees dans les dossiers portables
declares (par defaut UserData/config, data, cache, logs) : le Studio ne change
pas la logique de stockage du logiciel. Declarer les autres dossiers locaux
a conserver dans portable.preserve. Le dossier doit etre accessible en ecriture.
Garder _cyinstall avec l'application lorsque le dossier est deplace.

Aucune dependance Node.js/Python ni generation de documentation n'est requise
pour utiliser le Studio. Windows : runtime C++ lie statiquement. Linux : glibc
et bibliotheques graphiques du systeme, libcurl pour HTTPS. Les sources et
instructions de compilation se trouvent dans le depot.

ENGLISH
Extract the whole archive into a writable directory. Run CyInstallerStudio.exe
on Windows or ./CyInstallerStudio on Linux. Keep cyinstall and cyinstall-ui
beside Studio.

Create a project or open its studio.json/cyinstaller.json. Select an already
built application folder, main executable, version, GitHub release repository
and release notes. Generate or select a signing key outside the project,
application inputs and published files. Back up that private key separately.
Validate and generate the signed release files and setups locally. Studio
only starts GitHub Actions signing through its separate explicit command,
which uploads a draft and verifies the returned proof before any requested
publication. Build Windows releases on Windows and Linux
releases on Linux using the matching application and engine architecture.

For portable-ready applications, enable the Windows and/or Linux portable
release on the Package page. You can supply a separate portable-ready build.
Publish all generated files together in the same GitHub release. Application
release assets must be anonymously readable for online updates.

The portable copy includes CyInstallerUpdate.exe (Windows) or CyInstallerUpdate
(Linux). It checks, downloads and applies signed updates directly from that
copy, without Studio, setup or elevation. Your app can also launch the local
_cyinstall/cyinstall-ui update ui --wait-pid <PID> --relaunch (add .exe on Windows).
Local _cyinstall/cyinstall check/startup/confirm calls automatically use this
portable copy's state. The app must use the declared local data directories
(default UserData/config, data, cache, logs); Studio cannot change the app's
storage logic. List other local directories in portable.preserve. The folder
must be writable. Keep _cyinstall with the app when moving it.

Studio does not require Node.js, Python or documentation generation at runtime.
Windows uses the static C++ runtime. Linux needs glibc, system desktop libraries
and libcurl for HTTPS. See the repository for source and build instructions.

Third-party license notices are included in licenses/. Some components are
development or documentation tools rather than linked runtime dependencies.

Linux .run / .deb
----------------
FR : Dans Paquet, choisir .run, .deb ou les deux. Le .deb requiert dpkg-deb
et un mainteneur de paquet. Les mises a jour signées viennent de GitHub ; APT
installe le fichier .deb local verifie, sans depot APT editeur obligatoire.
Le depot APT facultatif demande une URL HTTPS, une suite, des composants et
une cle publique OpenPGP (gpg requis pour la valider). Son hebergement et sa
publication restent separes. Les archives portables gardent leur propre mode.

EN: On Package, choose .run, .deb or both. Debian output needs dpkg-deb and
a package maintainer. Signed updates come from GitHub; APT installs the verified
local .deb without requiring a publisher APT repository. Optional repository
configuration needs an HTTPS URL, suite, components and an OpenPGP public key
(gpg validates it). Repository hosting/publication remain separate. Portable
archives keep their independent update mode.

Signing choices / Choix de signature
-----------------------------------
FR : Choisir Ed25519, racine separee, Sigstore/cosign, cosign avec cle chiffree
ou KMS, ou GitHub sans cle. Choisir separement signature locale ou Actions.
Actions peut consommer des minutes ; la generation locale ne lance aucun job.
Les modes cosign necessitent cosign v3.1.4 officiel approuve pour la cible ; le
verificateur et ses elements publics sont embarques pour l'update autonome.
Le projet ne sauvegarde ni secret, ni mot de passe, ni reference KMS privee.
Lire le manuel de securite avant de distribuer le premier installateur.

EN: Choose Ed25519, separate root authority, Sigstore/cosign, cosign with an
encrypted key or KMS, or GitHub-only mode without a signing key. Choose local
or Actions signing separately. Actions can consume minutes; local generation
starts no job. Cosign modes require matching official cosign v3.1.4 approved by the engine;
the verifier and public trust resources are bundled for autonomous updates.
Projects save no secret, password or private KMS reference. Read the security
manual before distributing the first installer.
