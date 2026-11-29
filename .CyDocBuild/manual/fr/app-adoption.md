---
id: app-adoption
title: Implémenter CyInstaller dans une application
description: Définir un fournisseur unique de mises à jour, préparer l’application et raccorder ses commandes à CyInstaller.
section: Développeurs
parent: quickstart
order: 105
sourceRevision: 12
previous: quickstart
next: updater-migration
---

Commencez en mode GitHub sans clé, comme les nouveaux projets Studio, ou choisissez [Ed25519 ou une autorité racine](doc:security#trust-modes). Les exemples de release ci-dessous ne nécessitent aucune clé sauf si vous choisissez la signature. Installations, `.deb` et copies portables utilisent les mêmes appels de mise à jour dans les trois modes. Une application en mode GitHub peut [commencer à signer plus tard](doc:security#start-signing) ; la [signature via Actions](doc:publishing#signing-actions) reste facultative.

## Architecture cible {#architecture}

Appliquez ce guide à un dépôt d’application à la fois. L’application obtenue délègue la découverte des versions, les téléchargements, les vérifications de signature/intégrité, le remplacement des fichiers, la délégation au moteur et le retour arrière à CyInstaller. Son propre code fournit le bouton de mise à jour, les notifications et un adaptateur de processus. Si elle possède déjà un updater, suivez aussi la [procédure de migration](doc:updater-migration).

```diagram
{"type": "flow", "title": "Un seul fournisseur de mises à jour", "nodes": [{"id": "app", "label": "Application", "x": 0, "y": 0}, {"id": "engine", "label": "Moteur CyInstaller", "x": 360, "y": 0}, {"id": "release", "label": "GitHub Releases", "x": 720, "y": 0}], "edges": [{"from": "app", "to": "engine", "label": "Appels"}, {"from": "engine", "to": "release", "label": "HTTPS"}], "description": "L’application délègue les mises à jour à son moteur installé, qui vérifie les releases de distribution selon la politique configurée de l’application."}
```

| Responsabilité | Responsable après intégration |
| --- | --- |
| Comparer les versions, choisir stable/beta et interpréter l’importance | `check` de CyInstaller. |
| Télécharger/mettre en cache les payloads et vérifier les empreintes et les signatures exigées | `update --download-only` de CyInstaller ou sa fenêtre de mise à jour. |
| Attendre la fermeture, remplacer les fichiers, élever les droits et relancer | `update --apply` de CyInstaller ou sa fenêtre. |
| Restaurer la version précédente et suivre le bon démarrage | `rollback`, `startup` et `confirm` de CyInstaller. |
| Enregistrer les documents ouverts, fermer normalement et afficher les notifications propres au produit | L’application. |

Gardez un seul adaptateur/service dans l’application et faites-y passer toutes les entrées : démarrage, menus, paramètres, zone de notification, arguments de lancement et recherches programmées. Une fenêtre propre à l’application peut afficher les résultats du moteur ; le code applicatif ne doit pas sélectionner ou appliquer une release de son côté.

## Fixer le contrat de l’application {#contract}

Relevez l’identifiant permanent, l’éditeur, la SemVer actuelle, les plateformes, le chemin de l’exécutable, la disposition installée, les dossiers de configuration/données, les prérequis et l’installeur existant. Conservez un `app.id` CyInstaller déjà établi et sa clé de confiance. Une nouvelle application reçoit son propre identifiant permanent ; la version du moteur reste indépendante de celle de l’application.

**Conservez le vrai nom de l’application.** Adopter CyInstaller n’ajoute pas `-CyInstaller`, `-Installer` ou `-Setup` à `app.name`, au dossier d’installation par défaut, aux raccourcis ou au nom affiché dans la désinstallation Windows. MonApp s’installe dans `MonApp`. Les valeurs normales sont `{programs}/{app.name}` et `{programfiles}/{app.name}` ; omettez `install.default_dir` sauf besoin réel d’un autre emplacement propre au produit. Préservez les identifiants existants et les chemins des données utilisateur. Le moteur reste sous `_cyinstall/` et ses exécutables techniques gardent leurs noms. Consultez la [migration du dossier](doc:updater-migration#directory) si la cible normale est occupée ou si un ancien paquet utilisait un suffixe incorrect.

Ces emplacements sont des valeurs proposées. Réglez `install.allow_custom_dir: true` pour conserver le choix du dossier dans les setups Windows et Linux `.run`, y compris un autre dossier parent accessible en écriture dans le périmètre choisi. Le `.deb` natif conserve son [emplacement contrôlé par le paquet](doc:install#debian).

Choisissez le dépôt désigné par `source.github` comme **dépôt de distribution de l’application**. Il contient `update.json`, sa signature lorsqu’elle est activée, les payloads et les moteurs par plateforme. Il peut différer du dépôt des sources si la publication des fichiers est organisée séparément.

Le moteur actuel effectue ses requêtes de releases GitHub sans authentification. Les mises à jour applicatives en ligne nécessitent donc des fichiers lisibles sans connexion GitHub. Aucun champ de manifeste ne permet de fournir un jeton GitHub utilisateur. Gardez les identifiants privés hors de l’application et du payload. Un dépôt de sources privé peut produire un setup hors ligne ou publier dans un dépôt de distribution accessible par un processus maîtrisé par l’éditeur. Le workflow réutilisable fourni publie dans le dépôt appelant ; il ne redirige pas automatiquement la publication vers `source.github`.

## Préparer le manifeste et la sortie de compilation {#manifest}

Copiez `.cyinstaller/` et `CHANGELOG.md` depuis `templates/` dans le dépôt de l’application. Adaptez `app`, `source.github`, les exécutables par plateforme, les périmètres autorisés, les options et les runtimes requis. Retirez les hooks ou prérequis d’exemple inutiles. Voir la [référence des champs](doc:manifest-fields).

Préservez les vrais dossiers de données par `paths.config` et `paths.data`. Gardez les documents utilisateur hors du payload géré. Ne déclarez dans `files.mutable` que de vrais fichiers applicatifs modifiables ; rendre tout le programme mutable empêcherait les réparations et remplacements attendus.

Le dossier du payload compilé contient l’application complète exécutable, dont le code adaptateur, les dépendances, la documentation et les ressources. Il ne doit pas contenir un dossier `_cyinstall/` fabriqué à la main. `release` et l’installeur fournissent et enregistrent ce dossier.

```text
Dépôt de l’application/          Application installée/
  .cyinstaller/                   MonApp.exe
    cyinstaller.json              resources/
  CHANGELOG.md                    _cyinstall/
  dist/win-x64/                     cyinstall.exe
    MonApp.exe                      cyinstall-ui.exe
    resources/                      cyinstaller.json
                                    app-install.json
```

Il s’agit d’un exemple Windows. Linux utilise des noms sans `.exe`. Le dossier du moteur appartient à la racine d’installation. Si l’exécutable est sous `bin/`, retrouvez explicitement la racine prévue plutôt que de considérer son dossier comme cette racine.

## Créer les paquets et signer si souhaité {#release}

Utilisez une CLI CyInstaller compilée de confiance, avec son interface correspondante à côté. Pour le mode GitHub sans clé, remplacez tout l’objet `signing` du modèle par `{"mode":"github"}` et passez la création des clés. Les nouveaux projets Studio utilisent déjà ce mode ; importer un manifeste existant préserve sa politique.

**Alternative Ed25519 facultative :** générez la clé privée hors du dépôt :

```sh
cyinstall keygen --out ../monapp-signing-keys
```

Pour Ed25519, réglez `signing.mode` sur `ed25519`, recopiez la valeur publique de `publisher.pub` dans `signing.publisher_key` et gardez `publisher.key` privé. Ajoutez `--key ../monapp-signing-keys/publisher.key` aux deux commandes de release ci-dessous. Dans les deux modes, validez le manifeste :

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
```

Créez la section du changelog pour la version de l’application, puis générez une première release :

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

Pour la release suivante, gardez l’identifiant et la confiance de signature et fournissez le manifeste de mise à jour précédent :

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --previous out/v1.0.0/update.json
```

Ces numéros sont ceux de l’application. Utilisez le moteur et le dossier applicatif Linux correspondants pour produire les releases Linux. Publiez l’ensemble complet des fichiers générés, dont `.sig` lorsqu’il est activé, dans le dépôt déclaré par le manifeste. Essayez d’abord le setup hors ligne ; le setup en ligne exige une release accessible compatible avec sa politique de vérification embarquée.

Un setup généré embarque le moteur utilisé pour le construire. Pour intégrer une correction du moteur, utilisez une CLI fraîchement compilée et son interface correspondante pour chaque OS cible, puis régénérez les setups concernés et les métadonnées/empreintes de mise à jour cohérentes. Réutilisez les binaires applicatifs inchangés. Mettre à jour ce dépôt ou ses guides ne remplace pas les moteurs déjà embarqués dans les installateurs publiés d’une autre application ; vérifiez la compilation du moteur distribuée, pas seulement son numéro de version.

## Raccorder le cycle de vie de l’application {#lifecycle}

Construisez l’adaptateur autour d’une racine d’installation explicite et de tableaux d’arguments. Retrouvez-y `_cyinstall/cyinstall` et `_cyinstall/cyinstall-ui`, avec `.exe` sur Windows. Utilisez ce moteur installé plutôt qu’un exécutable global trouvé dans `PATH`.

1. Au démarrage géré, appelez `startup` si la confirmation est activée. Le code `103` demande la fenêtre de retour arrière ; fermez proprement après avoir lancé ce relais.
2. Une fois l’application et ses données initialisées avec succès, appelez `confirm`.
3. Exécutez `--json check --auto` dans un thread de travail pour les recherches automatiques. Pour l’action explicite **Rechercher des mises à jour**, omettez `--auto` afin que l’intervalle configuré ne masque pas la demande.
4. Interprétez `0`, `100` et `102` selon le contexte. Analysez le dernier événement `type: "result"` et conservez les détails d’erreur. Un contrôle en échec ne signifie pas « à jour ».
5. Privilégiez la fenêtre CyInstaller pour le choix utilisateur. Vous pouvez aussi employer `--download-only`, puis confier l’application à un processus détaché `--apply --wait-pid` après accord et enregistrement du travail.

Ne bloquez pas le thread d’interface sur un processus et ne lancez pas plusieurs recherches/applications simultanément. Une installation de production sans moteur ou sans enregistrement nécessite une réparation ou le relais par setup décrit dans la [migration](doc:updater-migration#bootstrap). Une compilation de développement peut désactiver explicitement les recherches automatiques.

## Utiliser la fenêtre de mise à jour CyInstaller {#window}

Depuis l’application, lancez l’interface installée correspondante avec son véritable identifiant de processus :

```text
cyinstall-ui update ui --wait-pid PID --relaunch
```

La fenêtre prend en charge la recherche, les notes, le téléchargement et l’application. Le logiciel appelant peut continuer si l’utilisateur choisit **Plus tard**. Ouvrir la fenêtre ne demande pas à lui seul de quitter. Lorsqu’une mise à jour est acceptée, traitez la demande de fermeture normale du moteur et enregistrez le travail ; si l’application ne peut pas fermer, signalez cet état plutôt que de forcer une perte de données.

Avec l’en-tête C++17 Windows, si l’exécutable principal se trouve à la racine installée :

```cpp
#include "cyinstall_client.hpp"

bool open_update_window() {
    return cyinstall::installed() && cyinstall::show_update_window();
}
```

Traitez un retour `false` côté appelant. L’en-tête est propre à Windows et recherche `_cyinstall/` à côté de l’exécutable principal. Pour un exécutable imbriqué ou Linux, utilisez un adaptateur avec chemins explicites. Voir les [exemples d’intégration par langage](doc:integration).

Un relais Python utilise le même contrat :

```python
import os
import subprocess
from pathlib import Path

def open_update_window(installation_root):
    name = "cyinstall-ui.exe" if os.name == "nt" else "cyinstall-ui"
    ui = Path(installation_root).resolve() / "_cyinstall" / name
    if not ui.is_file():
        raise FileNotFoundError("Une installation ou réparation CyInstaller est nécessaire")
    flags = (subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP) if os.name == "nt" else 0
    return subprocess.Popen(
        [str(ui), "update", "ui", "--wait-pid", str(os.getpid()), "--relaunch"],
        cwd=str(ui.parent), start_new_session=os.name != "nt", creationflags=flags,
    )
```

Le processus retourné signifie que la fenêtre a été lancée, pas qu’une mise à jour a été installée. Les applications C#, Java, Electron ou autres utilisent leur API de processus avec les mêmes chemins et arguments ; partez de la vraie racine du produit empaqueté, pas de son interpréteur ou du dossier courant.

La fenêtre télécharge et vérifie le payload applicatif, le manifeste et le moteur de release avant de demander la fermeture. Après le code `102`, la même copie peut appliquer cet ensemble en cache hors ligne, sous réserve des prérequis/hooks externes. Si l’application de la mise à jour échoue ou devient inutile, le moteur tente aussi de relancer la version encore installée lorsque `--relaunch` est demandé ; la réouverture du logiciel ne transforme pas l’erreur en succès.

Pour annuler depuis l’application, utilisez le [contrat d’annulation par processus](doc:integration#cancel) : le client C++ Windows propose `cancel(pid)` et une sortie PID facultative de `run` ; Linux utilise SIGINT/SIGTERM. Attendez le résultat final au lieu de supprimer/arrêter brutalement l’updater. Préservez les demandes d’enregistrement et de fermeture de l’application pendant ce relais.

## Intégrer les installations Linux .run et .deb {#linux-packages}

Utilisez le même adaptateur de processus vers le moteur local pour les deux formats installés. Une installation `.run` met à jour son payload CyInstaller ; un `.deb` généré enregistre son identité de paquet et se met à jour en faisant installer le `.deb` GitHub vérifié par APT. L’application appelle toujours `check`, `update`, `startup` et `confirm` par son propre moteur `_cyinstall/`. Le `.deb` nécessite les droits administrateur seulement pour modifier le paquet ; recherches et téléchargements utilisent le cache utilisateur. Aucun dépôt APT éditeur n’est nécessaire.

Pour le `.deb`, conservez le stockage XDG normal par utilisateur de l’application. Son `app-install.json`, qui appartient au paquet, identifie l’installation machine et le paquet ; ses objets `paths`/`options` ne fournissent pas de dossiers de données par utilisateur. Le paquet natif contient tous les composants et n’exécute pas les hooks, actions de migration ou pages d’options de l’assistant d’installation CyInstaller. Configurez les dépendances natives et l’intégration APT facultative dans la [publication Linux](doc:publishing#linux-packages) ; conservez le format installé entre les mises à jour.

## Prendre en charge les copies portables autonomes {#portable}

Pour une distribution portable, gardez le même adaptateur de processus pointant vers le moteur du dossier `_cyinstall/` de **cette copie**. Les appels locaux `check`, `startup`, `confirm` et `cyinstall-ui update ui --wait-pid <PID> --relaunch` détectent automatiquement le reçu portable. Ne recherchez pas une installation globale par identifiant et ne lancez pas le Studio pour effectuer une mise à jour. L’utilisateur peut aussi lancer directement `CyInstallerUpdate` embarqué (`.exe` sous Windows).

Si l’application lit les métadonnées du moteur, distinguez les deux organisations : une copie portable gérée possède `_cyinstall/portable.json` avec `portable_format: 1` et le bon `app_id`, ainsi que `_cyinstall/app-install.json` avec `portable: true` et `install_dir: "."`. Résolvez ce dossier relatif et ses `paths` depuis la véritable racine portable, jamais depuis le dossier courant. Les copies installées classiques conservent leur chemin absolu. Ne rejetez pas une copie portable gérée valide simplement parce que le framework la détecte comme portable ; vérifiez le marqueur, l’identité applicative, le moteur local et les limites des chemins. Ces fichiers sont produits par CyInstaller ; ne fabriquez pas de reçu dans l’application.

Adaptez le stockage de votre application aux dossiers déclarés dans `portable` (défauts : `UserData/config`, `data`, `cache`, `logs`), relatifs à sa véritable racine applicative. Déclarez les autres dossiers utilisateur dans `portable.preserve`. CyInstaller protège ces dossiers pendant les mises à jour et retours arrière ; il ne redirige pas les écritures arbitraires de l’application depuis AppData ou le dossier personnel. Les chemins config/data doivent rester stables. Fournissez les runtimes requis comme fichiers portables, car les opérations portables n’installent pas de prérequis et n’exécutent pas de hooks/intégrations système.

Réutilisez les dossiers de données portables déjà employés par l’application. Pour Electron, configurez `userData`, `sessionData` et `logs` vers les dossiers locaux déclarés de configuration/cache/journaux **avant** la création des sessions ou fenêtres. Lisez l’organisation portable avant de construire l’adaptateur de mise à jour. Les autres frameworks doivent également configurer leur stockage avant initialisation. Refusez les chemins sortant de la racine portable, y compris par lien symbolique. Si un ancien format portable doit changer, prévoyez une migration explicite des données ; ne les déplacez ou effacez pas silencieusement.

Fusionnez ce fragment dans le manifeste de l’application, en activant seulement les plateformes déclarées et prises en charge et en adaptant les dossiers à son véritable mode portable :

```json
{
  "portable": {
    "windows": true,
    "linux": true,
    "config": "UserData/config",
    "data": "UserData/data",
    "cache": "UserData/cache",
    "logs": "UserData/logs",
    "preserve": ["profiles"]
  }
}
```

Activez chaque cible portable dans le Studio ou le manifeste, fournissez éventuellement une compilation portable distincte, puis publiez tous les fichiers de release décrits dans la [publication portable](doc:publishing#portable). Testez deux copies extraites à côté d’une version installée, déplacez une copie, mettez-la à jour avec son propre moteur, vérifiez ses données puis exercez le retour arrière après un second déplacement. Aucune de ces opérations ne doit modifier la version installée ni l’autre copie portable.

Utilisez `release --portable-app-dir` si la compilation portable diffère de la compilation installée. Publiez ensemble `*-portable.zip`, `*-portable-payload.zip`, l’archive du moteur, le manifeste applicatif, `update.json` et sa signature lorsqu’elle est requise et les autres fichiers générés. Les copies portables sélectionnent `portable_payload` ; les installations classiques continuent de sélectionner `payload`. Conservez l’identifiant applicatif et la chaîne de confiance de signature existants dans les deux modes.

Pour la validation, appelez le véritable menu/bouton de mise à jour de l’application, choisissez **Plus tard**, puis rouvrez-le et acceptez une mise à jour entre deux versions de test utilisant la politique de vérification choisie. Vérifiez la fermeture normale, un nouveau processus/version de l’application, `--cy-updated-from`, la confirmation du bon démarrage si elle est activée, puis le même document et les mêmes réglages après relance. Un test de l’updater autonome seul ne démontre pas que l’application l’appelle correctement. Le pilote Linux facultatif `tests/e2e_linux/cymd_portable.py` exerce ce parcours avec une vraie compilation CyMD compatible portable ; ses prérequis figurent dans `tests/e2e_linux/REAL_APP.md`.

## Préparer la CI et la distribution {#ci}

N’adaptez le workflow applicatif qu’une fois disponibles une release exploitable du moteur et une référence du workflow réutilisable. `templates/.github/workflows/release.yml` contient un exemple `@v1` et une version du moteur ; vérifiez l’existence des références/fichiers correspondants avant activation. Une version dans CMake ne crée ni release GitHub ni tag `v1`.

Avec un dépôt du moteur privé, distinguez l’accès au workflow réutilisable et l’accès aux téléchargements de release. Le jeton automatique GitHub est limité au dépôt appelant. Le `package.yml` fourni télécharge actuellement le moteur avec ce jeton et n’expose pas de secret de lecture séparé pour celui-ci. Utilisez la génération locale avec un moteur déjà obtenu, ou adaptez l’automatisation de l’éditeur avec un accès de lecture restreint au moteur avant de compter sur ces téléchargements privés entre dépôts. Limitez cet accès à l’étape de téléchargement ; la publication applicative doit continuer à employer le jeton propre au dépôt de l’application.

À l’exécution, les fichiers de release de **l’application** doivent toujours être lisibles sans authentification pour les mises à jour en ligne. Ne mettez pas un identifiant de téléchargement de l’éditeur dans le logiciel installé. Consultez la [portée du jeton GitHub](https://docs.github.com/en/actions/concepts/security/github_token) et les [règles de partage des workflows privés](https://docs.github.com/en/actions/how-tos/reuse-automations/share-across-private-repositories) pour configurer les dépôts de publication.

## Critères de fin d’intégration {#acceptance}

Livrez ensemble l’adaptateur applicatif, le manifeste adapté, la configuration de release, la gestion du démarrage/fermeture et les commandes utilisateur de mise à jour. Démontrez une installation applicative `1.0.0`, une mise à jour vers `1.1.0` réalisée par le moteur, une relance avec `--cy-updated-from` et un retour arrière lorsque disponible. Essayez les véritables données et la disposition de paquet de l’application. Appliquez la [liste de migration](doc:updater-migration#acceptance) avant de retirer un updater existant.
