---
id: build
title: Compiler CyInstaller depuis les sources
description: Compiler le moteur et l’interface graphique sur Windows ou Linux.
section: Développeurs
parent: quickstart
order: 160
sourceRevision: 3
previous: quickstart
next: quickstart#prepare
---

## Prérequis {#requirements}

Utilisez CMake 3.24 ou plus récent et un compilateur C++20. CMake télécharge les dépendances épinglées et vérifie les SHA-256 de leurs archives. La première configuration nécessite donc le réseau, sauf si ces dépendances sont déjà disponibles.

Utilisez `-DCYI_BUILD_UI=OFF -DCYI_BUILD_STUDIO=OFF` pour compiler uniquement la console. `CYI_BUILD_TESTS=OFF` omet les tests du projet. La CLI, l’updater graphique et le Studio partagent le même moteur, avec les services natifs du système sélectionnés lors de la compilation.

## Windows x64 {#windows}

Installez Visual Studio 2022 avec Développement Desktop en C++. À la racine des sources :

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Les exécutables sont `build/bin/Release/CyInstallerStudio.exe`, `cyinstall.exe` et `cyinstall-ui.exe`. Gardez les trois ensemble pour utiliser le Studio et générer les setups. Lancez `cmake --build build --config Release --target studio_bundle` pour créer le ZIP du Studio dans `build/studio-dist/`. Le runtime C++ est lié statiquement. L’hôte graphique utilise DirectX 11, avec WARP pour le rendu sans GPU matériel.

## Linux {#linux}

Utilisez GCC 13+ ou un Clang compatible, Ninja et Python 3 pour les scripts de test. L’interface nécessite les prérequis de développement X11/Wayland de SDL3. Sur Debian/Ubuntu, les paquets concernés comprennent :

```sh
sudo apt install build-essential cmake ninja-build python3 libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libegl1-mesa-dev libgl1-mesa-dev libdrm-dev libgbm-dev libdecor-0-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

SDL3 est téléchargé et lié statiquement. `build/bin/CyInstallerStudio`, `cyinstall` et `cyinstall-ui` utilisent l’architecture de l’hôte. Gardez-les ensemble et lancez `cmake --build build --target studio_bundle` pour créer le ZIP du Studio dans `build/studio-dist/`. HTTPS nécessite la libcurl d’exécution de la distribution. X11/Wayland/OpenGL sont chargés par SDL3 selon le besoin ; lier le runtime C++ statiquement ne supprime pas toutes les dépendances système.

Une compilation native hérite des exigences glibc de son hôte. Générer une archive applicative portable ne diminue pas ces exigences binaires ; utilisez la compilation de release ci-dessous pour cibler glibc 2.28.

Pour générer des installateurs applicatifs `.deb`, installez aussi `dpkg-deb` (paquet `dpkg`). La configuration facultative d’un dépôt APT éditeur nécessite en plus `gpg` pour valider sa clé publique OpenPGP. Aucun de ces outils n’est nécessaire pour générer les `.run`. L’empaquetage ne diminue pas les exigences glibc des binaires applicatifs ou du moteur ; voir les [formats Linux](doc:publishing#linux-packages).

## Releases Linux portables {#portable}

```sh
tools/build_linux_portable.sh build-portable
tools/build_linux_portable.sh build-portable-arm64 arm64
```

Ces scripts utilisent un conteneur AlmaLinux 8 avec GCC 13 pour cibler glibc 2.28. Podman ou Docker est nécessaire. Construire arm64 depuis x64 demande aussi une émulation utilisateur configurée et prend plus de temps. `tools/check_linux_binary.py` vérifie les dépendances et exigences glibc obtenues ; le déploiement réel nécessite toujours un essai sur la distribution visée.

## Vérifications développeur {#checks}

Le scénario CTest ciblé `e2e_regressions` couvre les mises à jour préparées hors ligne, la récupération des reçus, les changements de composants, la conservation des intégrations de registre personnalisées et la revérification du cache. Il utilise un dossier de test dédié. Le scénario facultatif de véritable application portable CyMD est décrit dans `tests/e2e_linux/REAL_APP.md` ; il nécessite une vraie compilation applicative et ne remplace pas les tests du moteur.

CTest contient des tests unitaires, de bout en bout et d’interface. Le test Linux du périmètre machine réel est volontairement optionnel et doit s’exécuter dans une machine jetable. `CYI_SANDBOX` redirige les fichiers des applications de test et les intégrations Windows vers des emplacements d’essai.

```sh
python -m pip install pyyaml jsonschema
python tools/check_schema.py --engine build/bin/Release/cyinstall.exe
```

Adaptez le chemin du moteur sur Linux. Cette commande valide les contrats des workflows et schémas, dont les exemples de manifestes et les formats de réponses/mises à jour générés. Les notices tierces sont répertoriées dans les [licences](doc:licenses).
