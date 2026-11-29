<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/fr/overview">Manuel</a><br>
      <a href="Documentation/Documentation.html#/fr/quickstart">Démarrage développeur</a><br>
      <a href="Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md">Guide d’intégration (.md)</a><br>
      <a href="Documentation/Documentation.html#/fr/troubleshooting">Dépannage</a><br>
      <a href="https://github.com/MrMybal/CyInstaller">GitHub</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <img src="assets/branding/cyinstaller.png" alt="CyInstaller" width="128">
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Licence de l’application</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.fr.md"><strong>0.1.1</strong></a><br><strong>EN DÉVELOPPEMENT</strong></p>
      <p><sub>Windows x64<br>Linux x64 · arm64</sub></p>
      <p><a href="https://github.com/MrMybal/CyInstaller/releases/tag/v0.1.1">Télécharger Studio 0.1.1</a></p>
    </td>
  </tr>
</table>

<h1 align="center">CyInstaller</h1>

Un moteur commun d’installation et de mise à jour pour les développeurs qui distribuent leurs applications par les releases GitHub. Décrivez votre application une fois, puis créez des setups natifs, des métadonnées de mise à jour avec signature facultative et une maintenance cohérente.

> **EN DÉVELOPPEMENT · 0.1.1**
>
> Les implémentations Windows et Linux sont disponibles dans les sources. Consultez les [notes de version et limites actuelles](VERSION.fr.md) avant de déployer une application.

**Évolutions des sources sur `main` :** les guides actuels intègrent des correctifs ultérieurs de récupération et de setup silencieux. Les fichiers 0.1.1 téléchargeables correspondent encore à [la compilation publiée](https://github.com/MrMybal/CyInstaller/commit/b2149473c697264626901beb02ce7b2764ddf949). Compilez les sources actuelles pour inclure ces correctifs ultérieurs ; voir les [changements des sources](VERSION.fr.md#évolutions-des-sources-sur-main).

[![Le véritable assistant Windows de CyInstaller présentant les réglages d’une application de démonstration](assets/screenshots/wizard-options-fr.png)](assets/screenshots/wizard-options-fr.png)

## Le rôle de CyInstaller

Le manifeste définit les fichiers, composants, réglages, prérequis et intégrations système de votre application. `cyinstall` fournit la console et l’interface JSON ; `cyinstall-ui` présente le même moteur dans un assistant configurable et des fenêtres de maintenance/mise à jour. Chaque application installée conserve son moteur dans `_cyinstall/`.

Utilisez `cyinstall release` pour transformer un dossier d’application compilée en payload, `update.json`, archive du moteur et setups hors ligne/en ligne. Compilez localement sans Actions ; un workflow GitHub réutilisable facultatif peut automatiser le paquetage et la publication après adaptation à votre application.

[![La page d’accueil de Demo App dans le véritable assistant d’installation CyInstaller](assets/screenshots/wizard-welcome-fr.png)](assets/screenshots/wizard-welcome-fr.png)

Les captures utilisent une application de démonstration. Les pages et options disponibles proviennent du manifeste de l’application.

## Fonctionnalités

- **Installation et maintenance** : installer, vérifier, réparer, modifier, désinstaller en mode standard/complet et contrôler les données conservées.
- **Choix de confiance** : mode GitHub sans aucune clé de signature, votre propre clé Ed25519, ou autorité racine séparée avec clés de release révocables. Une application en mode GitHub peut commencer à signer plus tard : les copies installées adoptent la clé à leur prochaine mise à jour. Vérification SHA-256, canaux, préparation, rollback et confirmation restent disponibles.
- **Préparation et récupération** : payload, manifeste et moteur correspondant mis en cache avant fermeture du logiciel, application des fichiers préparés hors ligne, reprise après interruption et réparation d’un reçu endommagé. Les prérequis externes peuvent encore nécessiter le réseau.
- **Cycle de vie applicatif** : demandes normales d’enregistrement/fermeture, relance après échec ou mise à jour devenue inutile lorsqu’elle est demandée, et annulation par processus ou client C++ Windows.
- **Applications portables autonomes** : archives distinctes Windows/Linux avec updater embarqué, état local et données préservées ; mise à jour depuis la copie portable, même après déplacement du dossier.
- **CyInstallerStudio** : éditeur natif français/anglais, validation, gestion de clés de signature externes et génération locale des setups et releases portables.
- **Choix de l’application** : composants obligatoires/facultatifs, réglages typés, pages conditionnelles et réponses JSON.
- **Intégration native** : raccourcis, associations, protocoles URL et PATH ; registre Windows et prise en charge XDG/gestionnaires de paquets Linux selon les cas.
- **Distribution** : création des setups, rotation des clés, workflows réutilisables et client de mise à jour C++17 Windows. Les autres langages et applications Linux utilisent le contrat exécutable/JSON.

---

## Installation

Téléchargez [Studio 0.1.1](https://github.com/MrMybal/CyInstaller/releases/tag/v0.1.1) pour votre plateforme :

| Plateforme | Installation | Portable |
| --- | --- | --- |
| Windows x64 | [Setup .exe](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-win-x64-setup.exe) | [Portable .zip](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-win-x64-portable.zip) |
| Linux x64 | [Installateur .run](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64-setup.run) · [Debian/Ubuntu .deb](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64.deb) | [Portable .zip](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64-portable.zip) |

Lancez l’installeur, ou extrayez toute l’archive portable et démarrez `CyInstallerStudio`. Choisissez **Mettre à jour le Studio…** dans sa barre latérale pour ouvrir l’updater de cette copie ; les copies portables peuvent aussi lancer `CyInstallerUpdate`. Gardez les projets portables dans le dossier préservé `Projects/` ou hors du dossier du programme. Les setups Windows et `.run` permettent de choisir un autre dossier d’installation ; Program Files n’est pas obligatoire. Les installations `.deb` conservent leur emplacement contrôlé par le paquet. Le Studio utilise la vérification GitHub sans clé de signature et consulte le dépôt public de releases sans identifiant.

Après une désinstallation incomplète, le setup peut réinstaller un dossier applicatif disparu en conservant les réglages et les emplacements des données. Un manifeste local perdu peut être restauré depuis sa copie vérifiée dans le setup. Voir la [récupération d’installation](Documentation/Documentation.html#/fr/maintenance/recovery).

Les binaires Studio proposés sont x64. Linux cible glibc 2.28+ ; arm64 reste une cible de compilation distincte depuis les sources. Pour utiliser directement le moteur, gardez `cyinstall` et `cyinstall-ui` ensemble, ou suivez les instructions de compilation ci-dessous. Le [manuel complet](Documentation/Documentation.html#/fr/overview) se lit dans un navigateur : ouvrez le HTML local et conservez tout son dossier `DocData/` à côté.

| Cible | Exécution |
| --- | --- |
| Windows x64 | CLI et assistant DirectX 11 ; runtime C++ lié statiquement. |
| Linux x64 / arm64 | CLI et assistant SDL3 ; libcurl pour HTTPS et bibliothèques de bureau adaptées pour le graphisme. Les releases portables ciblent glibc 2.28+. |

macOS n’est pas implémenté. Consultez les [limites actuelles des plateformes](Documentation/Documentation.html#/fr/platforms).

## Sources, compilation et bibliothèques nécessaires

Utilisez CMake 3.24+ et un compilateur C++20. CMake télécharge les dépendances épinglées par version/révision et SHA-256. Utilisez `-DCYI_BUILD_UI=OFF -DCYI_BUILD_STUDIO=OFF` pour compiler uniquement la console.

```sh
git clone https://github.com/MrMybal/CyInstaller.git
cd CyInstaller
```

<details>
<summary><strong>Windows x64 · Visual Studio 2022</strong></summary>

Installez Développement Desktop en C++, puis lancez à la racine des sources :

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Sortie : `build/bin/Release/CyInstallerStudio.exe`, `cyinstall.exe` et `cyinstall-ui.exe`. Conservez les trois exécutables ensemble. Créez le ZIP distribuable du Studio avec `cmake --build build --config Release --target studio_bundle` ; il est placé dans `build/studio-dist/`.

</details>

<details>
<summary><strong>Linux · GCC 13+ ou Clang compatible, Ninja</strong></summary>

Installez les prérequis de développement X11/Wayland de SDL3 pour l’interface ; voir le [guide de compilation](Documentation/Documentation.html#/fr/build/linux). Python 3 sert aux scripts de test.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Sortie : `build/bin/CyInstallerStudio`, `cyinstall` et `cyinstall-ui`. Utilisez `cmake --build build --target studio_bundle` pour créer le ZIP du Studio dans `build/studio-dist/`. Pour une release glibc 2.28 avec Podman/Docker :

```sh
tools/build_linux_portable.sh build-portable
tools/build_linux_portable.sh build-portable-arm64 arm64
```

</details>

### Distribuer une application

Ouvrez CyInstallerStudio, créez un projet ou importez `cyinstaller.json`, sélectionnez le dossier de votre application compilée et configurez la release. **Les nouveaux projets démarrent en mode GitHub sans clé : aucune clé de signature n’est nécessaire pour valider ou générer.** Le Studio enregistre ses réglages dans `.cyinstaller/studio.json` et génère les mêmes fichiers que la CLI. Son utilisation ne nécessite ni Node.js ni Python. Générez chaque plateforme sur le système et l’architecture correspondants.

Choisissez le [mode de confiance](Documentation/Documentation.html#/fr/security/trust-modes) avant la première distribution. La vérification est intégrée au moteur : rien d’autre n’est embarqué avec votre application, et les utilisateurs ne reçoivent aucun secret. Une application en mode GitHub peut passer plus tard à un mode signé, jamais l’inverse. La [signature Actions facultative](Documentation/Documentation.html#/fr/publishing/signing-actions) peut consommer des minutes ; le mode local et le mode GitHub sans clé n’en ont pas besoin.

Pour une release CLI sans signature, adaptez les fichiers de [templates/](templates/README.md) et remplacez tout l’objet `signing` du manifeste par `{"mode":"github"}`. Avec l’application compilée dans `dist/win-x64` et une section de changelog correspondante :

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

La version applicative `1.0.0` de cet exemple est indépendante de la version `0.1.1` de CyInstaller. Sur Linux, utilisez un moteur et un dossier d’application Linux. Suivez le [démarrage complet](Documentation/Documentation.html#/fr/quickstart) pour sélectionner la cible, signer si souhaité et publier. Pour Ed25519, créez une clé hors du dépôt, renseignez sa clé publique dans le manifeste et ajoutez `--key` à la commande de release. Créer une clé de release dans le Studio sélectionne Ed25519. Les manifestes importés sans `signing.mode` conservent le comportement Ed25519.

### Installateurs Linux .run et .deb

Choisissez **.run**, **.deb** ou les deux dans **Paquet → Formats d’installation Linux** du Studio. Le moteur lit `linux_packages.run` (`true` par défaut) et `linux_packages.deb.enabled` (`false` par défaut) dans le manifeste. La génération Debian nécessite aussi un mainteneur de paquet et `dpkg-deb` sur le Linux de compilation ; configurez le nom du paquet et son champ natif `Depends` selon votre application.

Les deux formats utilisent les **GitHub Releases** pour les mises à jour CyInstaller, avec le mode de vérification choisi. Une installation `.deb` télécharge l’asset Debian, vérifie son empreinte et toute signature exigée, puis fait installer le fichier local par APT, qui conserve la propriété des fichiers et une base de paquets cohérente. Aucun dépôt APT éditeur n’est nécessaire. Le `.run` conserve le parcours habituel d’installation/mise à jour CyInstaller ; les archives portables restent un choix distinct.

Un réglage de **dépôt APT facultatif** accepte une URL HTTPS, une suite, des composants et une clé publique OpenPGP, puis ajoute une source `Signed-By` dans le `.deb`. Il nécessite aussi `gpg` lors de la génération. L’hébergement et la signature du dépôt restent sous votre contrôle ; activer ce choix ne publie pas de dépôt. Voir les [formats Linux et la configuration APT facultative](Documentation/Documentation.html#/fr/publishing/linux-packages).

### Releases portables avec leur propre updater

Pour une application compatible avec un fonctionnement portable, activez **Release portable Windows** et/ou **Release portable Linux** sur la page Paquet du Studio, ou ajoutez `"portable": { "windows": true, "linux": true }` dans un manifeste déclarant les deux cibles. Un dossier applicatif portable distinct peut être sélectionné dans le Studio ou fourni à `release --portable-app-dir`. Publiez ensemble tous les fichiers générés, dont `*-portable.zip` et `*-portable-payload.zip`, dans le dépôt de releases de l’application accessible anonymement.

L’utilisateur extrait `*-portable.zip` et lance `CyInstallerUpdate.exe` sous Windows ou `CyInstallerUpdate` sous Linux pour rechercher et appliquer les mises à jour vérifiées **depuis cette copie**, sans Studio ni setup. L’application peut appeler son moteur local `_cyinstall/cyinstall-ui update ui --wait-pid <PID> --relaunch` (ajoutez `.exe` sous Windows), ainsi que les commandes CLI locales `check`, `startup` et `confirm`. Aucun argument de dossier portable n’est nécessaire avec le moteur embarqué.

L’application doit stocker ses données portables localement : les valeurs par défaut sont `UserData/config`, `UserData/data`, `UserData/cache` et `UserData/logs`. Configurez ces dossiers et `portable.preserve` pour les autres dossiers à conserver. CyInstaller les préserve pendant les mises à jour et retours arrière, et garde son reçu, ses réglages et sa version précédente dans `_cyinstall/`. Gardez ce dossier avec l’application en cas de déplacement ; le dossier portable doit être accessible en écriture. Voir la [publication portable](Documentation/Documentation.html#/fr/publishing/portable) et les [mises à jour portables](Documentation/Documentation.html#/fr/updates/portable).

Le [guide complet d’intégration et de migration](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md) explique comment raccorder le véritable menu de l’application, les recherches automatiques, les chemins des données portables, la fermeture normale et la relance. Une ancienne application portable commence par une archive portable générée de confiance ; une copie déjà gérée utilise son propre moteur. La réparation en mode installé et l’enregistrement système sont distincts de la récupération portable.

### Appliquer une mise à jour préparée hors ligne

Depuis le moteur embarqué avec l’application, préparez les fichiers en ligne, puis appliquez le même ensemble vérifié ultérieurement :

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Remplacez `example.demo` par l’identifiant de l’application installée. Pour une copie portable, lancez son propre `_cyinstall/cyinstall` (`.exe` sur Windows) avec les mêmes options de mise à jour et omettez `--app` pour que l’opération reste locale.

Le code `102` indique que les fichiers applicatifs, le manifeste et le moteur fourni par la release sont prêts localement. Conservez leur cache ; un prérequis manquant ou un hook de l’éditeur utilisant le réseau reste une exigence distincte. La fenêtre graphique télécharge avant de demander la fermeture de l’application. Si le reçu d’une installation gérée est endommagé, suivez la [récupération du reçu](Documentation/Documentation.html#/fr/maintenance/recovery) ; ne supprimez pas les données applicatives pour le réparer. Voir aussi l’[annulation et la récupération](Documentation/Documentation.html#/fr/updates/cancel).

---

## Licence

CyInstaller utilise la [licence MIT](LICENSE). Copyright (c) 2026 Cyberalien. Les composants tiers conservent leurs conditions respectives.

### Composants tiers

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | [MIT](licenses/nlohmann-json-LICENSE.txt) | Lecture JSON du moteur. |
| [miniz 3.0.2](https://github.com/richgel999/miniz) | [MIT](licenses/miniz-LICENSE.txt) | Création et extraction des payloads ZIP. |
| [Monocypher 4.0.2](https://monocypher.org) | [BSD-2-Clause OR CC0-1.0](licenses/Monocypher-LICENSE.txt) | Signature et vérification Ed25519 ; choix entre les deux licences. |
| [CLI11 2.4.2](https://github.com/CLIUtils/CLI11) | [BSD-3-Clause](licenses/CLI11-LICENSE.txt) | Analyse des arguments dans la CLI et l’interface. |
| [CyUI 1.2.0 · révision épinglée 14e1c6f](https://github.com/MrMybal/CyUI) | [MIT](licenses/CyUI-LICENSE.txt) | Interface graphique et vues de documents facultatives. |
| [Dear ImGui · fourni avec CyUI](https://github.com/ocornut/imgui) | [MIT](licenses/Dear-ImGui-LICENSE.txt) | Interface graphique avec la copie épinglée de CyUI. |
| [md4c · fourni avec CyUI](https://github.com/mity/md4c) | [MIT](licenses/md4c-LICENSE.txt) | Rendu Markdown des notes de version dans l’interface. |
| [stb · fourni avec CyUI](https://github.com/nothings/stb) | [MIT OR public domain](licenses/stb-LICENSE.txt) | Gestion des images et captures Linux ; notices propres aux composants. |
| [SDL3 · révision épinglée fa2c02b](https://github.com/libsdl-org/SDL) | [zlib](licenses/SDL-LICENSE.txt) | Hôte graphique Linux uniquement. |
| [doctest 2.4.11](https://github.com/doctest/doctest) | [MIT](licenses/doctest-LICENSE.txt) | Tests de développement ; absent des exécutables du moteur installés. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](licenses/CyDoc-LICENSE.txt) | Lecteur local et outillage de génération documentaire. |
| [marked 17.0.6](https://github.com/markedjs/marked) | [MIT](licenses/marked-LICENSE.txt) | Compilation Markdown du manuel lors de sa génération. |
| [PrismJS 1.30.0](https://github.com/PrismJS/prism) | [MIT](licenses/PrismJS-LICENSE.txt) | Coloration du code lors de la génération du manuel. |
| [esbuild 0.25.12](https://github.com/evanw/esbuild) | [MIT](licenses/esbuild-LICENSE.txt) | Regroupement des scripts lors de la génération du manuel. |

Conservez les notices intégrales de [licenses/](licenses/). Ce tableau est un index, pas un remplacement des notices des composants et de leurs dépendances. Les outils de génération documentaire ne sont pas des dépendances d’exécution du moteur.

## Références et liens

- [Guide complet d’implémentation et de remplacement de l’updater](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md) · [Implémentation en HTML](Documentation/Documentation.html#/fr/app-adoption) · [Migration en HTML](Documentation/Documentation.html#/fr/updater-migration).
- [Dépôt des sources](https://github.com/MrMybal/CyInstaller).
- [Manuel anglais](Documentation/Documentation.html#/en/overview) · [Manuel français](Documentation/Documentation.html#/fr/overview).
- [Tutoriel de première installation hors ligne](Documentation/Documentation.html#/fr/quickstart/first-install) · [Parcours de mise à jour complet](Documentation/Documentation.html#/fr/updates/walkthrough) · [Se repérer dans le manuel](Documentation/Documentation.html#/fr/overview/reading).
- [Référence CLI](Documentation/Documentation.html#/fr/cli) · [Référence du manifeste](Documentation/Documentation.html#/fr/manifest).
- [Client C++ Windows](client/cyinstall_client.hpp) · [Modèles d’application](templates/README.md).
- [Notes de version et limites](VERSION.fr.md) · [Documents techniques des sources](docs/README.md).

<details>
<summary>AI Usage</summary>

Lisez les [instructions d’intégration pour agents](AGENTS.md) avant d’adapter l’installeur d’une application. Conservez le vrai nom du produit et son dossier d’installation normal, y compris lors d’une migration. Poursuivez avec le [guide complet d’intégration et de migration](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md).

</details>
