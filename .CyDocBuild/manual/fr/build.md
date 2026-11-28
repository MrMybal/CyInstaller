---
id: build
title: Compiler CyInstaller depuis les sources
description: Compiler le moteur et l’interface graphique sur Windows ou Linux.
section: Développeurs
parent: quickstart
order: 160
sourceRevision: 1
previous: quickstart
next: quickstart#prepare
---

## Prérequis {#requirements}

Utilisez CMake 3.24 ou plus récent et un compilateur C++20. CMake télécharge les dépendances épinglées et vérifie les SHA-256 de leurs archives. La première configuration nécessite donc le réseau, sauf si ces dépendances sont déjà disponibles.

`CYI_BUILD_UI=OFF` omet l’interface graphique. `CYI_BUILD_TESTS=OFF` omet les tests du projet. La CLI et l’interface partagent le même moteur, avec les services natifs du système sélectionnés lors de la compilation.

## Windows x64 {#windows}

Installez Visual Studio 2022 avec Développement Desktop en C++. À la racine des sources :

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Les exécutables sont `build/bin/Release/cyinstall.exe` et `cyinstall-ui.exe`. Gardez-les ensemble pour générer les setups. Le runtime C++ est lié statiquement. L’hôte graphique utilise DirectX 11, avec WARP pour le rendu sans GPU matériel.

## Linux {#linux}

Utilisez GCC 13+ ou un Clang compatible, Ninja et Python 3 pour les scripts de test. L’interface nécessite les prérequis de développement X11/Wayland de SDL3. Sur Debian/Ubuntu, les paquets concernés comprennent :

```sh
sudo apt install build-essential cmake ninja-build python3 libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libegl1-mesa-dev libgl1-mesa-dev libdrm-dev libgbm-dev libdecor-0-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

SDL3 est téléchargé et lié statiquement. `build/bin/cyinstall` et `cyinstall-ui` utilisent l’architecture de l’hôte. HTTPS nécessite la libcurl d’exécution de la distribution. X11/Wayland/OpenGL sont chargés par SDL3 selon le besoin ; lier le runtime C++ statiquement ne supprime pas toutes les dépendances système.

## Releases Linux portables {#portable}

```sh
tools/build_linux_portable.sh build-portable
tools/build_linux_portable.sh build-portable-arm64 arm64
```

Ces scripts utilisent un conteneur AlmaLinux 8 avec GCC 13 pour cibler glibc 2.28. Podman ou Docker est nécessaire. Construire arm64 depuis x64 demande aussi une émulation utilisateur configurée et prend plus de temps. `tools/check_linux_binary.py` vérifie les dépendances et exigences glibc obtenues ; le déploiement réel nécessite toujours un essai sur la distribution visée.

## Vérifications développeur {#checks}

CTest contient des tests unitaires, de bout en bout et d’interface. Le test Linux du périmètre machine réel est volontairement optionnel et doit s’exécuter dans une machine jetable. `CYI_SANDBOX` redirige les fichiers des applications de test et les intégrations Windows vers des emplacements d’essai.

```sh
python -m pip install pyyaml jsonschema
python tools/check_schema.py --engine build/bin/Release/cyinstall.exe
```

Adaptez le chemin du moteur sur Linux. Cette commande valide les contrats des workflows et schémas, dont les exemples de manifestes et les formats de réponses/mises à jour générés. Les notices tierces sont répertoriées dans les [licences](doc:licenses).
