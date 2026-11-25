# 11 — Feuille de route

## 1. Phases

| Phase | Contenu | Résultat vérifiable |
|-------|---------|---------------------|
| **0. Spécification** | Ces documents, validés. Schémas JSON. | Spec relue et figée en v1.0. |
| **1. Moteur de base (CLI)** ✅ | Projet CMake, manifeste (lecture, variables, validation), WinHTTP, SHA-256, zip sécurisé, `install` / `uninstall` (standard et clean) depuis un payload local, reçu, état local, verrou, raccourcis, entrée Ajout/Suppression. | Installer et désinstaller une app de test en ligne de commande, sans aucun reste. **Fait** : test `e2e` (bac à sable `CYI_SANDBOX`). |
| **2. Maintenance** ✅ | `verify`, `repair`, `modify`, options (`--interactive`, `--options`, `--export-defaults`), composants, hooks, legacy, intégrations complètes (associations, protocoles, PATH, registre), transaction et reprise après plantage. | Casser une installation à la main puis la réparer. **Fait** : test `e2e_phase2`. |
| **3. Mises à jour** ✅ | Téléchargement depuis GitHub, `update.json`, signature ed25519 (`keygen`, `sign`), `check` / `update` / `rollback`, relocalisation, `--wait-pid`, `--relaunch`, protocole JSON complet. | Une app de test se met à jour seule de 1.0.0 à 1.1.0 puis revient en arrière. **Fait** : test `e2e_phase3` (releases signées dans un dossier local). `release-manifest` a été avancé depuis la phase 6. |
| **4. Prérequis** ✅ | Catalogue, détection, résolveurs, vérification Authenticode, élévation groupée, redémarrage. | Installer une app qui exige le VC++ Redist et .NET sur une VM vierge. **Fait en partie** : test `e2e_phase4` (prérequis de test, plan élevé sans UAC), détection réelle sur cette machine, téléchargement et vérification réels des 8 entrées du catalogue. **Pas fait** : installation réelle d'un runtime Microsoft sur une VM vierge. |
| **5. Interface CyUI** ✅ | `cyinstall-ui.exe` : assistant (bienvenue, licence, prérequis, dossier, composants, options, résumé, progression, fin), maintenance, désinstallation, fenêtre de mise à jour. `cyinstall pack` (setup hors ligne et en ligne). | Setup double-cliquable de bout en bout. **Fait** : test `ui` (setups construits par `pack`, chaque page parcourue automatiquement et capturée en PNG ; installation, modification, réparation, fenêtre de mise à jour, mise à jour par un setup plus récent, désinstallation, mode silencieux). |
| **6. Publication** ✅ (sauf la vraie app) | `cyinstall release` (release complète en une commande), workflows `build.yml`, `release.yml` et `package.yml` (réutilisable), modèles dans `templates/`, `schema/cyinstaller.schema.json`, `client/cyinstall_client.hpp`, `--app` déduit du dossier `_cyinstall`. **Migration d'une première app réelle.** | Un tag sur l'app produit une release conforme ; l'app installée se met à jour. **Fait en local** : test `e2e_phase6` (deux releases construites par `cyinstall release`, setup publié installé en silencieux, app C++ qui se met à jour par l'en-tête client et redémarre), `tools/check_schema.py` (workflows et schéma). **Pas fait** : exécution des workflows sur GitHub et migration d'une vraie app (demandent un repo publié). |
| **6b. Consolidation Windows** ✅ | Confirmation du démarrage (`startup` / `confirm`, code `103`, fenêtre « Revenir / Garder »), `--allow-downgrade` et installation d'un setup plus ancien, rotation de la clé de signature (`--rotate-from`, `key_rotations`), élévation à la demande pour le scope `machine` (CLI, interface, setup silencieux), `repair` qui reconstruit un reçu perdu, messages du moteur affichés en français. | **Fait** : test `e2e_phase7` (confirmation et retour arrière par la fenêtre, rétrogradations, rotation avec une installation qui saute la release de rotation et un maillon falsifié refusé, élévation simulée en bac à sable, reçu reconstruit depuis l'entrée Ajout/Suppression et depuis `--dir`), test `messages` (chaque message du moteur traduit), tests unitaires. |
| **7. Linux** ✅ | Plateforme Linux (voir §2), backend UI SDL3/OpenGL, libcurl. Étapes : 1) séparer le code portable du code système ; 2) moteur CLI Linux ; 3) tests e2e en Python ; 4) interface SDL3/OpenGL ; 5) prérequis par gestionnaire de paquets et scope machine ; 6) binaire compatible entre distributions. | **Étape 6 faite** : binaires qui ne dépendent que de la glibc (libstdc++ et libgcc statiques, libcurl de la distribution chargée à l'exécution, ce qui évite la version de symboles `CURL_OPENSSL_4` propre à Debian et Ubuntu, liaison à libpthread nécessaire avant la glibc 2.34) ; build sur la glibc 2.28 dans un conteneur AlmaLinux 8 (`tools/build_linux_portable.sh`, GCC 13 de gcc-toolset), `posix_spawn_file_actions_addchdir_np` (glibc 2.29) cherchée à l'exécution ; test `linux_binary` (`tools/check_linux_binary.py`) ; le setup `.run` continue dans le terminal si sa fenêtre ne peut pas s'ouvrir ; essai réel sur six distributions en conteneurs (`tests/distros/run.py`) : AlmaLinux 8 (glibc 2.28), Debian 12, Ubuntu 22.04, Fedora 45, openSUSE Leap 15.6 et Arch (glibc 2.44), chacune avec un vrai prérequis installé par son gestionnaire (dnf, apt, zypper, pacman), HTTPS avec sa libcurl (message clair quand elle manque), les tests `e2e_linux`, `e2e_linux_release`, `e2e_linux_packages` et l'interface sur écran virtuel. Debian 11 n'est plus testable (fin du support LTS en août 2026, dépôt de sécurité retiré). Restent : essai à la main sur un vrai bureau (GNOME, KDE : fenêtre polkit, sélecteur de dossier, décorations sous Wayland). **Binaires arm64 faits** : même construction pour arm64 (`tools/build_linux_portable.sh build-portable-arm64 arm64`, conteneur AlmaLinux 8 arm64, sous émulation qemu-user sur une machine x86-64), mêmes garanties (glibc 2.28, `ld-linux-aarch64.so.1`), essai sur AlmaLinux 8, Debian 12, Ubuntu 22.04, Fedora 45 et openSUSE Leap 15.6 en arm64 (`tests/distros/run.py --arch arm64`, 7/7 chacune ; pas d'image Arch officielle pour arm64), workflows sur le runner `ubuntu-24.04-arm` et archive `cyinstall-linux-arm64.zip`. Les programmes lancés par un émulateur en mode utilisateur (qemu-user, FEX, box64) sont reconnus par les fichiers qu'ils chargent, pour être fermés avant une mise à jour. **Étape 5 faite** : prérequis par le gestionnaire de paquets de la distribution (source `system_package`, détection `package`, apt / dnf / zypper / pacman, alternatives `a\|b`, `apt-get update` puis nouvel essai, noms qui ressemblent à des options refusés) et huit entrées Linux au catalogue (`git`, `python`, `dotnet-runtime`, `aspnetcore-runtime`, `gtk3`, `webkit2gtk-4.1`, `fuse2`, `vulkan-loader`) ; scope `machine` Linux essayé pour de vrai : pkexec (affichage et langue transmis), dossiers de la personne qui demande les droits et fichiers qu'on lui rend, `umask 022`, installation `user` refusée en root, setup `.run` qui attend sa copie élevée ; tests `e2e_linux_packages` (faux apt et dnf, bac à sable) et `e2e_linux_machine` (24 vérifications sans bac à sable : vrai pkexec, vrai `apt-get install hello`, `/opt`, menu, MIME et PATH système, mise à jour et réparation par le setup `.run` dont la fenêtre élevée s'ouvre sur l'écran, désinstallation). Restent : binaire testé sur plusieurs distributions (étape 6), essai à la main sur un vrai bureau (fenêtre polkit, sélecteur de dossier), dnf / zypper / pacman essayés pour de vrai. **Étape 4 faite** : `cyinstall-ui` sous Linux, hôte SDL3 et son moteur de rendu (OpenGL, ou logiciel sans carte graphique), SDL3 lié statiquement ; même code de pages que sous Windows (`host.hpp` portable : `host_win32.cpp` / `host_sdl3.cpp`, sélecteur de dossier par le portail ou zenity, liens par `xdg-open`) ; le setup `.run` embarque l'interface et ouvre l'assistant quand un affichage est là (`--silent`, `--json` ou `--console` le gardent dans le terminal) ; textes adaptés (« le système demandera… », pas « Windows ») ; la réparation sans setup télécharge le paquet `linux-x64` (elle cherchait `win-x64`) ; test `ui_linux` sous Xvfb (installation, modification, réparation, fenêtre de mise à jour, setup plus récent, désinstallation, mode silencieux ; 23 captures vérifiées). Restent : scope machine Linux essayé pour de vrai (pkexec), prérequis par gestionnaire de paquets, binaire testé sur plusieurs distributions, essai à la main sur un vrai bureau (GNOME, KDE). **Étape 3 faite** : intégrations Linux natives (association de fichiers par type MIME et `.desktop`, protocoles d'URL par `x-scheme-handler` et `mimeapps.list`, PATH par liens dans `~/.local/bin`), cache et journaux dans `~/.cache` et `~/.local/state`, `cyinstall release` sous Linux (permissions Unix écrites dans les zips), setup Linux `.run` (installation, mise à jour par un setup plus récent, setup en ligne), workflows pour les deux systèmes ; test `e2e_linux_release`. Restent : scope machine Linux essayé pour de vrai (pkexec), prérequis par gestionnaire de paquets, interface, binaire testé sur plusieurs distributions. **Étape 2 faite** : `cyinstall` Linux (scope utilisateur) avec sys_linux, platform_linux (XDG, .desktop, registre émulé dans `registry.json`, /proc, posix_spawn, pkexec) et http_curl ; manifeste `platforms.linux` ; permissions Unix des paquets conservées ; test `e2e_linux` (32 vérifications : installation, réparation, désinstallation, mise à jour signée, retour arrière) et tests unitaires au vert sous Linux, client HTTPS essayé sur un vrai téléchargement GitHub. Pas encore : intégrations Linux natives (MIME, ~/.local/bin pour le PATH), chemins XDG par défaut pour cache et journaux, `cyinstall release` et setups Linux, interface. **Étape 1 faite** : 31 fichiers portables sans appel direct à Windows (test `portable`), couche `sys.hpp`, SHA-256 interne et SHA-512 de Monocypher à la place de BCrypt, UTF-8 portable ; tous les tests Windows inchangés et au vert. Environnement Linux de test : VM VirtualBox `cyinstaller-linux` (Ubuntu 24.04.5, g++ 13.3, CMake 3.28, libcurl 8.5), SSH par clé sur `127.0.0.1:2222`. Sous Linux, CMake compile pour l'instant les seules sources portables : 0 erreur, 0 avertissement avec `-Wall -Wextra`. |
| **8. macOS** | Plateforme macOS (voir §2). | |
| **9. CyHub** | CyHub s'appuie sur le contrat CLI et les reçus. | |

### Limites connues

- **Les releases d'une app sur le vrai GitHub n'ont pas encore été testées** : les tests lisent les releases dans un
  dossier local (`CYI_RELEASES_DIR`). Le client HTTP lui-même est validé (téléchargements réels des prérequis depuis
  GitHub et Microsoft, avec redirections) ; le chemin complet sera validé avec la première vraie release.
- **Les workflows n'ont jamais tourné sur GitHub** : leur YAML et leur cohérence sont vérifiés par
  `tools/check_schema.py`, et `cyinstall release` (qui fait tout le travail) est testé en local, mais les étapes
  propres à GitHub (`gh release download/create`, artefacts, permissions, `signtool`) ne le seront qu'au premier tag.
- Signature Authenticode : seul le mécanisme (`--sign-command`) est testé, avec une commande factice.
- `package.yml` prend la release la plus récente comme « précédente » : publier un correctif d'une ancienne branche
  (1.2.5 après 1.3.0) est refusé. Les schémas `update.schema.json` et `options.schema.json` ne sont pas encore écrits.
- Prérequis : la demande UAC réelle, l'exécution des vrais installeurs Microsoft (à faire sur une VM vierge), le repli
  `winget` (absent de cette machine) et la reprise après redémarrage (`RunOnce`, non implémentée) ne sont pas testés.
- Élévation : la vraie fenêtre UAC n'est pas testée automatiquement (simulée en bac à sable). Les questions ne
  peuvent pas être posées par la copie élevée de la console (passer `--yes`).
- Installations `machine` : la protection de `%ProgramData%\CyInstaller` (droits NTFS) n'est appliquée que hors bac à
  sable, donc pas couverte par les tests automatiques. La relance de l'application avec les droits de l'utilisateur du
  bureau (depuis une copie élevée) n'est pas couverte non plus : les tests ne tournent jamais réellement élevés.
- Rotation de clé : une clé perdue ne peut pas être remplacée (réinstallation), et un setup hors ligne signé par une
  nouvelle clé ne met pas à jour une installation de l'ancienne clé (la mise à jour par `update` le fait).
- Reçu reconstruit : les dossiers créés par les options et les intégrations d'avant la perte ne sont plus suivis
  individuellement (les intégrations sont recréées et de nouveau suivies).
- Interface : les tests la pilotent en mode capture (fenêtre cachée, navigation automatique). Les clics réels, le
  sélecteur de dossier Windows, la fenêtre UAC et le setup en ligne (`websetup`) n'ont pas été essayés à la main.
- Messages : seuls le français et l'anglais existent ; un message absent du catalogue s'affiche en anglais.
- Les hooks élevés (`"elevated": true`) ne sont pas couverts par les tests automatiques (ils demandent l'UAC).

## 2. Correspondances prévues pour Linux et macOS

Les concepts du manifeste restent les mêmes ; seule leur réalisation change.

| Concept | Windows | Linux (scope user) | macOS (scope user) |
|---------|---------|--------------------|--------------------|
| `{programs}` | `%LOCALAPPDATA%\Programs` | `~/.local/opt` | `~/Applications` |
| `{appdata}` (config) | `%APPDATA%` | `$XDG_CONFIG_HOME` (`~/.config`) | `~/Library/Application Support` |
| `{localappdata}` (data) | `%LOCALAPPDATA%` | `$XDG_DATA_HOME` (`~/.local/share`) | `~/Library/Application Support` |
| cache | `%LOCALAPPDATA%\…\cache` | `$XDG_CACHE_HOME` (`~/.cache`) | `~/Library/Caches` |
| logs | `%LOCALAPPDATA%\…\logs` | `$XDG_STATE_HOME` (`~/.local/state`) | `~/Library/Logs` |
| `{cyi_state}` | `%LOCALAPPDATA%\CyInstaller` | `~/.local/share/cyinstaller` | `~/Library/Application Support/CyInstaller` |
| Raccourci menu | `.lnk` menu Démarrer | fichier `.desktop` dans `~/.local/share/applications` | bundle `.app` dans `~/Applications` |
| Démarrage auto | dossier Démarrage / clé Run | `~/.config/autostart/*.desktop` | LaunchAgent |
| Ajout/Suppression | clé Uninstall | (aucun équivalent) — `cyinstall list` / CyHub | (aucun équivalent) |
| Associations | `HKCU\Software\Classes` | MIME + `.desktop` (`xdg-mime`) | `Info.plist` du bundle |
| PATH | variable `Path` | lien dans `~/.local/bin` | lien dans `~/.local/bin` |
| Prérequis | catalogue + winget | `apt` / `dnf` / `pacman` / `zypper` (définitions par gestionnaire) | Homebrew |
| Élévation | UAC | `pkexec` / `sudo` | `osascript` (administrator privileges) |
| Signature de code | Authenticode (prévu) | (facultatif : GPG) | Developer ID + notarisation (compte Apple payant requis) |
| Payload | `.zip` | `.tar.gz` (permissions Unix conservées) | `.zip` de bundle `.app` |

Le manifeste accueillera une section `platforms.linux` et `platforms.macos` (exécutable principal, dépendances par
gestionnaire de paquets, identifiant de bundle…), définie à la phase concernée.

## 3. Questions ouvertes

À trancher avant ou pendant la phase indiquée.

| # | Question | Proposition | Phase |
|---|----------|-------------|-------|
| 1 | Nom des exécutables : `cyinstall.exe` / `cyinstall-ui.exe` ? | Garder ces noms. | 0 |
| 2 | Langue de la documentation et des messages par défaut. | Documentation en français ; messages du moteur en anglais + français dès la v1 (CyUI gère les deux). | 0 |
| 3 | Mises à jour **delta** (ne télécharger que les fichiers changés). | Hors v1. Le reçu (hash par fichier) le permet : un `files.json` par release suffira à ne télécharger que la différence. | après 6 |
| 4 | Rollback automatique si la nouvelle version ne démarre pas (`confirm`). | **Fait** (phase 6b) : retour arrière proposé, jamais imposé, après `confirm_attempts` lancements sans confirmation. | 6b |
| 5 | Plusieurs installations côte à côte de la même app (ex. stable + beta). | Non en v1 : une installation par `app.id` et par scope. | — |
| 6 | Options de type secret (mot de passe, jeton). | Non en v1 : à gérer par l'app à son premier lancement. | — |
| 7 | Taille maximale du setup hors ligne (ressource PE). | À mesurer ; au-delà de ~1 Go, ne proposer que le setup en ligne. | 5 |
| 8 | Format du catalogue CyHub. | Hors périmètre : un JSON listant des `owner/repo` suffit. | 9 |
| 9 | Télémétrie (nombre d'installations, échecs). | Aucune en v1. Les compteurs de téléchargement des releases GitHub donnent déjà une idée. | — |
