# CyInstaller

Moteur commun d'installation et de mise à jour des applications publiées sur GitHub.
La spécification complète est dans [docs/](docs/README.md).

**État : phases 1 à 5 terminées** (moteur, maintenance, mises à jour signées, prérequis, CLI et interface CyUI Windows) — voir [docs/11-roadmap.md](docs/11-roadmap.md).

## Build (Windows)

Prérequis : Visual Studio 2022 (charge de travail C++), CMake ≥ 3.24 (celui de Visual Studio convient).
Les dépendances (nlohmann/json, miniz, Monocypher, CLI11, doctest, CyUI) sont téléchargées par CMake, versions et SHA-256 épinglés.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Résultat : `build\bin\Release\cyinstall.exe` (ligne de commande) et `cyinstall-ui.exe` (interface CyUI), exe
autonomes, runtime C++ lié statiquement. `-DCYI_BUILD_UI=OFF` construit sans l'interface.

## Build (Linux)

Prérequis : g++ ≥ 13 ou Clang, CMake ≥ 3.24, Ninja, Python 3 pour les tests ; pour
l'interface, les paquets de développement X11/Wayland que demande SDL3 (`libx11-dev libxext-dev libxrandr-dev
libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols
libegl1-mesa-dev libgl1-mesa-dev libdrm-dev libgbm-dev libdecor-0-dev`), et `xvfb` pour
son test. SDL3 est téléchargé et lié statiquement par CMake.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Résultat : `build/bin/cyinstall` (ligne de commande) et `build/bin/cyinstall-ui` (interface). `cyinstall release` y
construit les releases Linux, avec un setup `.run` : `./MonApp-1.0.0-linux-x64-setup.run` ouvre l'assistant graphique
quand un affichage est disponible, sinon pose ses questions dans le terminal ; `--silent` installe sans question.

Les binaires ne dépendent que de la glibc : libstdc++ et libgcc sont liées statiquement, libcurl est chargée à
l'exécution (celle de la distribution), X11, Wayland et OpenGL sont chargés par SDL3. Ils tournent sur les
distributions dont la glibc est au moins celle de la machine de build. Pour les livrer, construire sur la glibc 2.28
(AlmaLinux 8, dans un conteneur podman ou docker) :

```sh
tools/build_linux_portable.sh build-portable        # vérifié par tools/check_linux_binary.py --max-glibc 2.28
python3 tests/distros/run.py --bin build-portable/bin   # essai sur AlmaLinux 8, Debian 12, Ubuntu 22.04, Fedora, openSUSE Leap, Arch

# arm64 : nativement sur une machine arm64, ou en émulation sur x86-64 (paquet qemu-user-static, bien plus lent)
tools/build_linux_portable.sh build-portable-arm64 arm64
python3 tests/distros/run.py --arch arm64 --bin build-portable-arm64/bin   # mêmes distributions, sauf Arch (pas d'image arm64 officielle)
```

## Construire un setup

```powershell
cyinstall pack --manifest .cyinstaller\cyinstaller.json --payload MonApp-1.0.0-win-x64.zip --version 1.0.0 --out MonApp-1.0.0-win-x64-setup.exe
cyinstall pack --manifest .cyinstaller\cyinstaller.json --online --version 1.0.0 --out MonApp-win-x64-websetup.exe
```

## Publier une app

Une seule commande produit une release complète (paquet, moteur, setups, `update.json` signé, `SHA256SUMS.txt`) ;
le workflow réutilisable `.github/workflows/package.yml` la lance sur chaque tag de l'app :

```powershell
cyinstall release --manifest .cyinstaller\cyinstaller.json --changelog CHANGELOG.md --app-dir dist\win-x64 --version 1.0.0 --out out1.0.0 --key publisher.key
```

Pour passer une app à CyInstaller : [`templates/README.md`](templates/README.md). Pour les mises à jour depuis une
app C++ : [`client/cyinstall_client.hpp`](client/cyinstall_client.hpp) (autres langages : `docs/08-updater.md`).

## Tests

- `unit` : tests unitaires (versions, manifeste, options, archive, règles de suppression, état local, signatures, prérequis).
- `ui` : construit de vrais setups avec `pack` et parcourt chaque page de l'interface en enregistrant une capture
  PNG (`build\tests\ui\shots\`).
- `e2e_phase6` : construit deux releases avec `cyinstall release`, installe la première avec son setup, puis une
  app C++ (`tests/client_app`) se met à jour par `cyinstall_client.hpp` et redémarre.
- `tools/check_schema.py` (hors ctest, `pip install pyyaml jsonschema`) : workflows et schéma du manifeste.
- `e2e_phase7` : confirmation du démarrage et retour arrière, rétrogradations, rotation de clé, élévation pour
  « tous les utilisateurs » (simulée), reçu perdu reconstruit par `repair`.
- `e2e_linux` (Linux) : installation, vérification, réparation, application en cours d'exécution, désinstallation
  standard et complète, releases signées (install --repo, check, update, rollback), en bac à sable.
- `e2e_linux_release` (Linux) : `cyinstall release`, setup `.run` silencieux, mise à jour par un setup plus récent,
  setup en ligne.
- `e2e_linux_packages` (Linux) : prérequis installés par le gestionnaire de paquets, avec un faux apt et un faux dnf.
- `e2e_linux_machine` (Linux, seulement avec `-DCYI_TEST_MACHINE=ON`, dans une machine jetable) : installation pour
  tous les utilisateurs pour de vrai, avec pkexec et apt (voir l'en-tête de `tests/e2e_linux/machine.py`).
- `ui_linux` (Linux, si `xvfb-run` est installé) : l'interface dans un affichage virtuel, chaque page capturée en PNG
  (installation par le setup `.run`, modification, réparation, fenêtre de mise à jour, setup plus récent,
  désinstallation, mode silencieux).
- `portable` : aucun fichier portable du moteur n'appelle Windows directement (`tools/check_portable.py`).
- `messages` : chaque message du moteur a sa version française (`tools/check_messages.py`, si Python est présent).
- `e2e` à `e2e_phase4` : installent (avec prérequis), vérifient, réparent, modifient, mettent à jour (releases signées lues dans un dossier local) et désinstallent une application d'exemple avec `cyinstall.exe`, dans un **bac à sable** :
  la variable `CYI_SANDBOX` redirige tous les dossiers connus vers un dossier de test et toutes les écritures de
  registre vers `HKCU\Software\CyInstaller-Sandbox\<HKCU|HKLM>\…`. Rien n'est écrit dans le vrai profil.

## Essai rapide

```powershell
$env:CYI_SANDBOX = "$PWD\build\sandbox"     # facultatif : tout reste dans ce dossier
cyinstall manifest validate .\cyinstaller.json
cyinstall install --manifest .\cyinstaller.json --payload .\MonApp-1.0.0-win-x64.zip --version 1.0.0 --sha256 <hash>
cyinstall list
cyinstall uninstall --app mrmybal.monapp --clean --keep config
```

## Structure

```
src/core/   libcyinstall : manifeste, variables, options, SHA-256, zip, HTTP, plateforme Windows, état, opérations
src/cli/    cyinstall.exe
src/ui/     cyinstall-ui.exe (CyUI)
client/     cyinstall_client.hpp, pour les apps C++
schema/     schéma JSON du manifeste
templates/  fichiers à copier dans le repo d'une app (manifeste, workflow, CHANGELOG, hook)
.github/    build.yml, release.yml (moteur) et package.yml (workflow réutilisable des apps)
tests/      tests unitaires, applications d'exemple, tests de bout en bout et d'interface
tools/      icône, contrôle des workflows et du schéma
docs/       spécification
```
