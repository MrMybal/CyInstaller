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
Les nouveaux projets utilisent GitHub sans cle : aucune cle n'est necessaire
pour valider ou generer. Pour signer, choisir Ed25519 ou une racine separee
et conserver les cles privees hors du projet et des fichiers publies.
Valider puis generer : le Studio produit localement les fichiers de release et
les setups. Chaque systeme genere ses propres binaires. La signature facultative
sur GitHub Actions se lance par une commande explicite separee ; elle envoie
un brouillon et verifie la preuve retournee avant toute publication demandee.

Pour une application compatible avec un fonctionnement portable, activer
la release portable Windows et/ou Linux dans Paquet. Un dossier applicatif
portable distinct peut etre fourni. Publier l'ensemble des fichiers generes
dans la meme release GitHub. Le depot et les assets de l'application doivent
etre accessibles anonymement pour les mises a jour en ligne.

La copie portable contient CyInstallerUpdate.exe (Windows) ou CyInstallerUpdate
(Linux). Cet updater verifie, telecharge et applique les mises a jour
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
and release notes. New projects use GitHub-only verification: no key is needed
to validate or generate. For signing, select Ed25519 or a separate root and
keep private keys outside the project and published files.
Validate and generate release files and setups locally. Studio
only starts GitHub Actions signing through its separate explicit command,
which uploads a draft and verifies the returned proof before any requested
publication. Build Windows releases on Windows and Linux
releases on Linux using the matching application and engine architecture.

For portable-ready applications, enable the Windows and/or Linux portable
release on the Package page. You can supply a separate portable-ready build.
Publish all generated files together in the same GitHub release. Application
release assets must be anonymously readable for online updates.

The portable copy includes CyInstallerUpdate.exe (Windows) or CyInstallerUpdate
(Linux). It checks, downloads and applies verified updates directly from that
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
et un mainteneur de paquet. Les mises a jour verifiees viennent de GitHub ; APT
installe le fichier .deb local verifie, sans depot APT editeur obligatoire.
Le depot APT facultatif demande une URL HTTPS, une suite, des composants et
une cle publique OpenPGP (gpg requis pour la valider). Son hebergement et sa
publication restent separes. Les archives portables gardent leur propre mode.

EN: On Package, choose .run, .deb or both. Debian output needs dpkg-deb and
a package maintainer. Verified updates come from GitHub; APT installs the verified
local .deb without requiring a publisher APT repository. Optional repository
configuration needs an HTTPS URL, suite, components and an OpenPGP public key
(gpg validates it). Repository hosting/publication remain separate. Portable
archives keep their independent update mode.

Signing choices / Choix de signature
-----------------------------------
FR : Choisir GitHub sans cle, Ed25519 ou racine separee. La verification est
integree au moteur : rien d'autre n'est embarque avec l'application. Une
application en mode GitHub peut passer plus tard a un mode signe (les copies
installees adoptent la cle a leur prochaine mise a jour), jamais l'inverse.
Choisir separement signature locale ou Actions. Actions peut consommer des
minutes ; la generation locale ne lance aucun job. Le projet ne sauvegarde ni
cle privee ni chemin prive. Lire le manuel de securite avant de distribuer le
premier installateur.

EN: Choose GitHub-only, Ed25519 or a separate root authority. Verification is
built into the engine: nothing else is bundled with the application. A
GitHub-only application can move to a signed mode later (installed copies
adopt the key at their next update), never the reverse. Choose local or
Actions signing separately. Actions can consume minutes; local generation
starts no job. Projects save no private key or private path. Read the security
manual before distributing the first installer.

Studio's own updates / Mises a jour du Studio
-------------------------------------------
FR : Installer le setup Windows, le .run/.deb Linux, ou extraire l'archive
*-portable.zip. Windows et .run permettent de choisir le dossier : Program Files
n'est pas obligatoire. Le .deb garde son emplacement fixe controle par le paquet. Dans le Studio, choisir "Mettre a jour le Studio" dans la barre
laterale. Les projets non enregistres utilisent la fermeture normale et sa
demande d'enregistrement. La version portable peut aussi lancer son
CyInstallerUpdate local. Conserver les projets portables dans Projects/ ou
hors du dossier du programme ; Projects/ est preserve pendant les mises a jour.
Les distributions Studio utilisent le mode GitHub sans cle de signature.
Le depot MrMybal/CyInstaller est public. Les recherches et telechargements en
ligne utilisent GitHub sans identifiant embarque et sans cle de signature.

EN: Install the Windows setup or Linux .run/.deb, or extract *-portable.zip.
Windows and .run let you choose the directory; Program Files is not required.
The .deb keeps its fixed package-owned location.
Choose "Update Studio" in its sidebar. Unsaved projects use the normal close
and save prompt. Portable Studio can also launch its local CyInstallerUpdate.
Keep portable projects in Projects/ or outside the program folder; Projects/
is preserved during updates. Studio distributions use GitHub-only verification
from the public MrMybal/CyInstaller repository. Online checks and downloads
use GitHub without an embedded credential or signing key.

Setup recovery / Recuperation du setup
------------------------------------
EN: A repeated offline silent setup updates a newer version in place, repairs
a damaged identical version, and returns 18 when that version is healthy.
An older setup leaves the newer installation unchanged unless --allow-downgrade
is explicit. Known application folders left by uninstall can be reused.
With a lost receipt, uninstall can remove the whole recognized program folder:
back up files stored there first. Declared external data follows retention rules.

FR : Un setup hors ligne silencieux relance met a jour une version plus recente,
repare une meme version endommagee et retourne 18 si celle-ci est en bon etat.
Un setup plus ancien conserve l'installation plus recente sauf demande explicite
--allow-downgrade. Un dossier applicatif reconnu laisse par desinstallation peut
etre reutilise. Sans recu, la desinstallation peut supprimer tout le dossier du
programme reconnu : sauvegarder d'abord les fichiers places dedans. Les donnees
externes declarees suivent les regles de conservation.
