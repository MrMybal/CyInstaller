# Implémenter CyInstaller et remplacer le système de mise à jour existant

[English](CYINSTALLER-INTEGRATION.md) · [Français](CYINSTALLER-INTEGRATION.fr.md) · [Manuel HTML](../../Documentation.html#/fr/app-adoption)

Guide développeur pour CyInstaller 0.1.1. Appliquer à une application à la fois, depuis son manifeste et son intégration jusqu’au premier basculement et aux mises à jour suivantes.

- [Implémentation dans une application](#app-adoption)
- [Remplacement d’un updater existant](#updater-migration)

<a id="app-adoption"></a>

## Implémenter CyInstaller dans une application

Commencez en mode GitHub sans clé, comme les nouveaux projets Studio, ou choisissez [Ed25519 ou une autorité racine](../../Documentation.html#/fr/security/trust-modes). Les exemples de release ci-dessous ne nécessitent aucune clé sauf si vous choisissez la signature. Installations, `.deb` et copies portables utilisent les mêmes appels de mise à jour dans les trois modes. Une application en mode GitHub peut [commencer à signer plus tard](../../Documentation.html#/fr/security/start-signing) ; la [signature via Actions](../../Documentation.html#/fr/publishing/signing-actions) reste facultative.

<a id="app-adoption--architecture"></a>

### Architecture cible

Appliquez ce guide à un dépôt d’application à la fois. L’application obtenue délègue la découverte des versions, les téléchargements, les vérifications de signature/intégrité, le remplacement des fichiers, la délégation au moteur et le retour arrière à CyInstaller. Son propre code fournit le bouton de mise à jour, les notifications et un adaptateur de processus. Si elle possède déjà un updater, suivez aussi la [procédure de migration](#updater-migration).

```mermaid
flowchart LR
  app["Application"]
  engine["Moteur CyInstaller"]
  release["GitHub Releases"]
  app -->|"Appels"| engine
  engine -->|"HTTPS"| release
```

| Responsabilité | Responsable après intégration |
| --- | --- |
| Comparer les versions, choisir stable/beta et interpréter l’importance | `check` de CyInstaller. |
| Télécharger/mettre en cache les payloads et vérifier les empreintes et les signatures exigées | `update --download-only` de CyInstaller ou sa fenêtre de mise à jour. |
| Attendre la fermeture, remplacer les fichiers, élever les droits et relancer | `update --apply` de CyInstaller ou sa fenêtre. |
| Restaurer la version précédente et suivre le bon démarrage | `rollback`, `startup` et `confirm` de CyInstaller. |
| Enregistrer les documents ouverts, fermer normalement et afficher les notifications propres au produit | L’application. |

Gardez un seul adaptateur/service dans l’application et faites-y passer toutes les entrées : démarrage, menus, paramètres, zone de notification, arguments de lancement et recherches programmées. Une fenêtre propre à l’application peut afficher les résultats du moteur ; le code applicatif ne doit pas sélectionner ou appliquer une release de son côté.

<a id="app-adoption--contract"></a>

### Fixer le contrat de l’application

Relevez l’identifiant permanent, l’éditeur, la SemVer actuelle, les plateformes, le chemin de l’exécutable, la disposition installée, les dossiers de configuration/données, les prérequis et l’installeur existant. Conservez un `app.id` CyInstaller déjà établi et sa clé de confiance. Une nouvelle application reçoit son propre identifiant permanent ; la version du moteur reste indépendante de celle de l’application.

**Conservez le vrai nom de l’application.** Adopter CyInstaller n’ajoute pas `-CyInstaller`, `-Installer` ou `-Setup` à `app.name`, au dossier d’installation par défaut, aux raccourcis ou au nom affiché dans la désinstallation Windows. MonApp s’installe dans `MonApp`. Les valeurs normales sont `{programs}/{app.name}` et `{programfiles}/{app.name}` ; omettez `install.default_dir` sauf besoin réel d’un autre emplacement propre au produit. Préservez les identifiants existants et les chemins des données utilisateur. Le moteur reste sous `_cyinstall/` et ses exécutables techniques gardent leurs noms. Consultez la [migration du dossier](#updater-migration--directory) si la cible normale est occupée ou si un ancien paquet utilisait un suffixe incorrect.

Ces emplacements sont des valeurs proposées. Réglez `install.allow_custom_dir: true` pour conserver le choix du dossier dans les setups Windows et Linux `.run`, y compris un autre dossier parent accessible en écriture dans le périmètre choisi. Le `.deb` natif conserve son [emplacement contrôlé par le paquet](../../Documentation.html#/fr/install/debian).

Choisissez le dépôt désigné par `source.github` comme **dépôt de distribution de l’application**. Il contient `update.json`, sa signature lorsqu’elle est activée, les payloads et les moteurs par plateforme. Il peut différer du dépôt des sources si la publication des fichiers est organisée séparément.

Le moteur actuel effectue ses requêtes de releases GitHub sans authentification. Les mises à jour applicatives en ligne nécessitent donc des fichiers lisibles sans connexion GitHub. Aucun champ de manifeste ne permet de fournir un jeton GitHub utilisateur. Gardez les identifiants privés hors de l’application et du payload. Un dépôt de sources privé peut produire un setup hors ligne ou publier dans un dépôt de distribution accessible par un processus maîtrisé par l’éditeur. Le workflow réutilisable fourni publie dans le dépôt appelant ; il ne redirige pas automatiquement la publication vers `source.github`.

<a id="app-adoption--manifest"></a>

### Préparer le manifeste et la sortie de compilation

Copiez `.cyinstaller/` et `CHANGELOG.md` depuis `templates/` dans le dépôt de l’application. Adaptez `app`, `source.github`, les exécutables par plateforme, les périmètres autorisés, les options et les runtimes requis. Retirez les hooks ou prérequis d’exemple inutiles. Voir la [référence des champs](../../Documentation.html#/fr/manifest-fields).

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

<a id="app-adoption--release"></a>

### Créer les paquets et signer si souhaité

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

<a id="app-adoption--lifecycle"></a>

### Raccorder le cycle de vie de l’application

Construisez l’adaptateur autour d’une racine d’installation explicite et de tableaux d’arguments. Retrouvez-y `_cyinstall/cyinstall` et `_cyinstall/cyinstall-ui`, avec `.exe` sur Windows. Utilisez ce moteur installé plutôt qu’un exécutable global trouvé dans `PATH`.

1. Au démarrage géré, appelez `startup` si la confirmation est activée. Le code `103` demande la fenêtre de retour arrière ; fermez proprement après avoir lancé ce relais.
2. Une fois l’application et ses données initialisées avec succès, appelez `confirm`.
3. Exécutez `--json check --auto` dans un thread de travail pour les recherches automatiques. Pour l’action explicite **Rechercher des mises à jour**, omettez `--auto` afin que l’intervalle configuré ne masque pas la demande.
4. Interprétez `0`, `100` et `102` selon le contexte. Analysez le dernier événement `type: "result"` et conservez les détails d’erreur. Un contrôle en échec ne signifie pas « à jour ».
5. Privilégiez la fenêtre CyInstaller pour le choix utilisateur. Vous pouvez aussi employer `--download-only`, puis confier l’application à un processus détaché `--apply --wait-pid` après accord et enregistrement du travail.

Ne bloquez pas le thread d’interface sur un processus et ne lancez pas plusieurs recherches/applications simultanément. Une installation de production sans moteur ou sans enregistrement nécessite une réparation ou le relais par setup décrit dans la [migration](#updater-migration--bootstrap). Une compilation de développement peut désactiver explicitement les recherches automatiques.

<a id="app-adoption--window"></a>

### Utiliser la fenêtre de mise à jour CyInstaller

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

Traitez un retour `false` côté appelant. L’en-tête est propre à Windows et recherche `_cyinstall/` à côté de l’exécutable principal. Pour un exécutable imbriqué ou Linux, utilisez un adaptateur avec chemins explicites. Voir les [exemples d’intégration par langage](../../Documentation.html#/fr/integration).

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

Pour annuler depuis l’application, utilisez le [contrat d’annulation par processus](../../Documentation.html#/fr/integration/cancel) : le client C++ Windows propose `cancel(pid)` et une sortie PID facultative de `run` ; Linux utilise SIGINT/SIGTERM. Attendez le résultat final au lieu de supprimer/arrêter brutalement l’updater. Préservez les demandes d’enregistrement et de fermeture de l’application pendant ce relais.

<a id="app-adoption--linux-packages"></a>

### Intégrer les installations Linux .run et .deb

Utilisez le même adaptateur de processus vers le moteur local pour les deux formats installés. Une installation `.run` met à jour son payload CyInstaller ; un `.deb` généré enregistre son identité de paquet et se met à jour en faisant installer le `.deb` GitHub vérifié par APT. L’application appelle toujours `check`, `update`, `startup` et `confirm` par son propre moteur `_cyinstall/`. Le `.deb` nécessite les droits administrateur seulement pour modifier le paquet ; recherches et téléchargements utilisent le cache utilisateur. Aucun dépôt APT éditeur n’est nécessaire.

Pour le `.deb`, conservez le stockage XDG normal par utilisateur de l’application. Son `app-install.json`, qui appartient au paquet, identifie l’installation machine et le paquet ; ses objets `paths`/`options` ne fournissent pas de dossiers de données par utilisateur. Le paquet natif contient tous les composants et n’exécute pas les hooks, actions de migration ou pages d’options de l’assistant d’installation CyInstaller. Configurez les dépendances natives et l’intégration APT facultative dans la [publication Linux](../../Documentation.html#/fr/publishing/linux-packages) ; conservez le format installé entre les mises à jour.

<a id="app-adoption--portable"></a>

### Prendre en charge les copies portables autonomes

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

Activez chaque cible portable dans le Studio ou le manifeste, fournissez éventuellement une compilation portable distincte, puis publiez tous les fichiers de release décrits dans la [publication portable](../../Documentation.html#/fr/publishing/portable). Testez deux copies extraites à côté d’une version installée, déplacez une copie, mettez-la à jour avec son propre moteur, vérifiez ses données puis exercez le retour arrière après un second déplacement. Aucune de ces opérations ne doit modifier la version installée ni l’autre copie portable.

Utilisez `release --portable-app-dir` si la compilation portable diffère de la compilation installée. Publiez ensemble `*-portable.zip`, `*-portable-payload.zip`, l’archive du moteur, le manifeste applicatif, `update.json` et sa signature lorsqu’elle est requise et les autres fichiers générés. Les copies portables sélectionnent `portable_payload` ; les installations classiques continuent de sélectionner `payload`. Conservez l’identifiant applicatif et la chaîne de confiance de signature existants dans les deux modes.

Pour la validation, appelez le véritable menu/bouton de mise à jour de l’application, choisissez **Plus tard**, puis rouvrez-le et acceptez une mise à jour entre deux versions de test utilisant la politique de vérification choisie. Vérifiez la fermeture normale, un nouveau processus/version de l’application, `--cy-updated-from`, la confirmation du bon démarrage si elle est activée, puis le même document et les mêmes réglages après relance. Un test de l’updater autonome seul ne démontre pas que l’application l’appelle correctement. Le pilote Linux facultatif `tests/e2e_linux/cymd_portable.py` exerce ce parcours avec une vraie compilation CyMD compatible portable ; ses prérequis figurent dans `tests/e2e_linux/REAL_APP.md`.

<a id="app-adoption--ci"></a>

### Préparer la CI et la distribution

N’adaptez le workflow applicatif qu’une fois disponibles une release exploitable du moteur et une référence du workflow réutilisable. `templates/.github/workflows/release.yml` contient un exemple `@v1` et une version du moteur ; vérifiez l’existence des références/fichiers correspondants avant activation. Une version dans CMake ne crée ni release GitHub ni tag `v1`.

Avec un dépôt du moteur privé, distinguez l’accès au workflow réutilisable et l’accès aux téléchargements de release. Le jeton automatique GitHub est limité au dépôt appelant. Le `package.yml` fourni télécharge actuellement le moteur avec ce jeton et n’expose pas de secret de lecture séparé pour celui-ci. Utilisez la génération locale avec un moteur déjà obtenu, ou adaptez l’automatisation de l’éditeur avec un accès de lecture restreint au moteur avant de compter sur ces téléchargements privés entre dépôts. Limitez cet accès à l’étape de téléchargement ; la publication applicative doit continuer à employer le jeton propre au dépôt de l’application.

À l’exécution, les fichiers de release de **l’application** doivent toujours être lisibles sans authentification pour les mises à jour en ligne. Ne mettez pas un identifiant de téléchargement de l’éditeur dans le logiciel installé. Consultez la [portée du jeton GitHub](https://docs.github.com/en/actions/concepts/security/github_token) et les [règles de partage des workflows privés](https://docs.github.com/en/actions/how-tos/reuse-automations/share-across-private-repositories) pour configurer les dépôts de publication.

<a id="app-adoption--acceptance"></a>

### Critères de fin d’intégration

Livrez ensemble l’adaptateur applicatif, le manifeste adapté, la configuration de release, la gestion du démarrage/fermeture et les commandes utilisateur de mise à jour. Démontrez une installation applicative `1.0.0`, une mise à jour vers `1.1.0` réalisée par le moteur, une relance avec `--cy-updated-from` et un retour arrière lorsque disponible. Essayez les véritables données et la disposition de paquet de l’application. Appliquez la [liste de migration](#updater-migration--acceptance) avant de retirer un updater existant.

---

<a id="updater-migration"></a>

## Remplacer un updater existant par CyInstaller

<a id="updater-migration--scope"></a>

### Définir le basculement

La migration est terminée lorsque toutes les mises à jour prises en charge par la nouvelle application passent par CyInstaller : recherches automatiques, menu, notifications, téléchargements, application, relance et retour arrière. Conservez au besoin l’interface propre au produit, raccordée au moteur installé. Réalisez les [étapes d’implémentation applicative](#app-adoption) avec cette procédure.

Partez de l’updater et de l’installeur réellement présents. Retrouvez leurs appels au démarrage, minuteries, actions de menus/notification, processus d’arrière-plan, services, tâches planifiées, téléchargements, scripts d’extraction/remplacement, relance, dépendances, réglages et workflow de release. Relevez les dossiers de configuration/données de l’application et ceux contenant le travail créé par l’utilisateur. Le nom de l’ancien updater ne suffit pas à décrire son déploiement.

| Comportement existant | Remplacement CyInstaller | Changement dans l’application |
| --- | --- | --- |
| Interroger GitHub/latest ou un autre flux de versions | `check` / `check --auto` | Faire passer les recherches manuelles et automatiques par un adaptateur unique. |
| Télécharger un ZIP applicatif ou un delta | `update --download-only` ou la fenêtre | Retirer les téléchargements de payload applicatif du code de l’application. |
| Extraire, copier, patcher, renommer ou lancer un script de remplacement | `update --apply` ou la fenêtre | Confier au moteur les changements de fichiers gérés. |
| Élever les droits de l’updater | Élévation du moteur selon le périmètre | Garder l’application normale sans élévation. |
| Relancer et afficher les nouveautés | `--relaunch` et `--cy-updated-from` | Conserver l’enregistrement des documents et la gestion des arguments de démarrage. |
| Entretenir une copie de retour arrière | Version précédente conservée par CyInstaller | Retirer l’ancien mécanisme du nouveau parcours de mise à jour. |
| Stocker le canal et l’intervalle de recherche | Valeurs du manifeste, puis `config` | Convertir seulement les préférences correspondantes après installation. |

<a id="updater-migration--bootstrap"></a>

### Distinguer le premier relais des mises à jour normales

| Installation actuelle | Action suivante |
| --- | --- |
| Installation CyInstaller valide avec le même `app.id` | Mettre à jour par son moteur installé ; ne pas lancer une seconde installation initiale. |
| Copie portable CyInstaller valide avec le même `app.id` | Mettre à jour par le moteur local de cette copie, en conservant son état et ses données portables. |
| Application installée par un autre système | Réaliser une première installation par setup CyInstaller en préservant les données utiles. |
| Ancienne application portable avec un autre updater ou sans updater | Distribuer la première archive portable CyInstaller de confiance, l’extraire dans un dossier distinct et transférer explicitement les données portables utiles. Conserver une distribution portable. |
| Installation censée être gérée mais sans moteur/enregistrement | Proposer réparation ou setup connu ; ne pas fabriquer de reçu ni reprendre l’ancien updater. |
| Copie portable censée être gérée mais sans moteur/état | Restaurer une archive portable connue en préservant ses données utilisateur locales ; ne pas utiliser la réparation d’une installation classique ni fabriquer d’état portable. |
| Compilation explicitement destinée au développement | Désactiver la mise à jour automatique ou utiliser une installation d’essai isolée. |

Copier `cyinstall` dans un dossier ne crée pas une installation gérée. L’installeur établit le reçu, la clé de confiance, `_cyinstall/app-install.json` et les enregistrements système. `repair --dir` peut récupérer une installation déjà gérée dont le reçu manque ; il n’importe pas une installation ancienne quelconque. Laissez le moteur gérer ses métadonnées.

Pour les distributions portables, `cyinstall release` crée le premier `*-portable.zip` avec moteur, marqueur, politique de vérification et reçu relatif déjà présents, sans enregistrement système. Utilisez cette archive générée pour le premier relais d’une ancienne application portable. Conservez l’identifiant applicatif et la confiance de signature existants lorsqu’ils s’appliquent, faites correspondre explicitement ses anciens dossiers de données, puis raccordez l’application à son moteur local selon l’[intégration portable](#app-adoption--portable). Les mises à jour suivantes utilisent le payload portable vérifié. Les procédures ci-dessous de setup/destination/nettoyage ancien concernent les applications installées ; les mises à jour portables n’exécutent pas ces intégrations système.

L’ancienne application installée ne peut pas lire le nouveau protocole avant d’avoir été mise à niveau. Deux relais sont possibles :

1. Distribuer le premier setup CyInstaller hors ligne par le canal de téléchargement/support de confiance déjà établi et demander aux utilisateurs existants de l’exécuter.
2. Si l’ancien canal est maintenu, y publier une dernière version de transition qui propose ou lance ce setup. Son rôle de migration se limite au relais vers le setup vérifié après enregistrement du travail et fermeture de l’ancienne application. Elle ne doit pas appliquer elle-même le nouveau payload applicatif.

Pour une transition automatique, vérifiez le setup par le mécanisme de confiance de l’éditeur déjà établi avant de l’exécuter. Une empreinte téléchargée avec un binaire non vérifié n’authentifie pas son éditeur. Si l’ancien système ne peut établir cette confiance, utilisez le relais manuel par setup. La nouvelle application possède un adaptateur CyInstaller unique et aucun repli automatique sur l’ancien updater. Conservez l’ancien flux seulement pour joindre les anciens clients pendant la période de transition annoncée.

<a id="updater-migration--directory"></a>

### Choisir un dossier d’installation valide

Si une désinstallation précédente a laissé un reçu alors que tout le dossier applicatif enregistré est absent, le setup permet une [réinstallation depuis son propre paquet](../../Documentation.html#/fr/maintenance/recovery) en conservant le périmètre, la confiance, les options et les emplacements des données. Le dossier proposé utilise le vrai nom de l’application sous le parent précédent. Cette récupération ne renomme pas une installation encore présente et ne nécessite pas de supprimer manuellement son reçu/registre.

Une installation déjà gérée dont le reçu a été perdu/endommagé possède un parcours de récupération : un setup connu de même version la répare, et un plus récent la met à jour grâce aux métadonnées `_cyinstall/`. Cette exception ne transforme pas un ancien dossier occupé quelconque en destination valide pour une première installation. Voir la [récupération du reçu](../../Documentation.html#/fr/maintenance/recovery).

Dans CyInstaller 0.1.1, une première installation refuse un dossier cible **non vide**. Ce contrôle précède `legacy.actions` : déclarer l’ancien désinstalleur dans `legacy` ne permet donc pas d’installer dans son dossier encore occupé. Les seuls dossiers occupés qu’un setup accepte sont les dossiers CyInstaller de l’application elle-même : une installation de la même application dont les enregistrements sont perdus, ou le dossier laissé par sa désinstallation CyInstaller. Les fichiers qui ne font pas partie du paquet y sont conservés.

**Conservez le nom et le dossier normaux de l’application.** N’ajoutez jamais `-CyInstaller`, `-Installer` ou `-Setup` pour contourner le contrôle du dossier non vide. Pour MonApp, le dossier par défaut est `MonApp`. Gardez les valeurs par défaut du moteur ou déclarez explicitement ces mêmes chemins fondés sur le nom de l’application :

```json
{
  "install": {
    "scopes": ["user", "machine"],
    "default_scope": "user",
    "default_dir": {
      "user": "{programs}/{app.name}",
      "machine": "{programfiles}/{app.name}"
    },
    "allow_custom_dir": true
  }
}
```

Si la cible normale contient une installation gérée par un autre système, fermez ses processus, sauvegardez et préservez sa configuration/ses données hors du dossier du programme, puis exécutez la procédure vérifiée de désinstallation/migration ancienne **avant de lancer le setup CyInstaller**. Vérifiez que la cible est disponible sans supprimer de fichiers utilisateur non identifiés, puis installez dans le dossier normal de l’application. Si l’ancien programme occupe déjà un autre emplacement, la destination normale convient lorsqu’elle est vide ; vérifiez que son désinstalleur ne peut retirer la nouvelle destination ni supprimer les données partagées. Gardez l’identité, les emplacements de données et le périmètre personnel/machine stables. Un numéro de version ou une technologie d’installation n’a pas sa place dans le dossier d’installation par défaut.

Pour les installations CyInstaller utilisant déjà un dossier avec un suffixe incorrect, corrigez les valeurs par défaut des nouvelles installations et préparez un déplacement pris en charge ou une désinstallation/réinstallation contrôlée avec conservation des données. Changer `install.default_dir` ne déplace pas une application installée. Ne renommez pas son dossier dans l’Explorateur et ne fabriquez pas de reçus/chemins de registre. Les copies portables conservent leur mécanisme distinct de déplacement de dossier pris en charge.

Pour un déploiement scripté sur une application existante, un setup hors ligne plus récent peut être relancé avec `--silent` : il met à jour dans le dossier enregistré et conserve le périmètre et les options. Les paramètres de première installation `--dir`, `--options` et `--set` ne déplacent ni ne reconfigurent cette installation. Voir le [tableau du setup silencieux](../../Documentation.html#/fr/install/silent). Si vous choisissez une suppression avec un reçu perdu, sauvegardez les fichiers placés dans le dossier du programme : une désinstallation avec inventaire reconstruit peut supprimer tout ce dossier.

<a id="updater-migration--data"></a>

### Conserver la configuration et les données

Fermez d’abord l’ancienne application, son updater et tout processus écrivant en arrière-plan. Une première installation ne découvre pas et n’arrête pas automatiquement n’importe quel ancien service. Réalisez une sauvegarde hors des racines d’installation ancienne et nouvelle, et vérifiez sa restauration.

Privilégiez la conservation des emplacements existants de configuration/données en déclarant leurs chemins exacts dans le nouveau manifeste si les formats restent compatibles. Cela évite de déplacer inutilement les données personnelles. Gardez les projets utilisateur à leurs propres emplacements ; ils ne sont pas des fichiers du programme.

Si les chemins doivent changer, prévoyez une migration contrôlée avec une politique de conflits documentée. Convertissez explicitement les anciens réglages ; n’importez pas l’état arbitraire d’un updater, ses exécutables en cache, URL de téléchargement ou identifiants de signature comme métadonnées CyInstaller de confiance. Une fois l’installation gérée créée, transférez les choix adaptés avec `config` et ses paramètres documentés. Gardez `app.id` et la clé d’éditeur de la nouvelle installation intacts.

<a id="updater-migration--legacy"></a>

### Configurer les actions anciennes avec précision

`legacy.detect` est une liste OU : un seul critère correspondant déclenche la liste ordonnée des actions. Utilisez des chemins ou clés de désinstallation propres à l’application. Les actions précèdent l’application des nouveaux fichiers. Réglez `on_failure: "abort"` si un échec rend la poursuite dangereuse.

Le traitement ancien peut aussi s’exécuter lors des mises à jour suivantes. Utilisez un marqueur d’ancienne installation qui ne correspond plus après une migration réussie, et rendez les actions sûres à réessayer. Un dossier de configuration conservé ou la nouvelle installation ne convient pas comme marqueur d’ancienne version.

Ce **fragment Windows** illustre la récupération d’un dossier précis de données, suivie de l’ancien désinstalleur enregistré. Il convient lorsque l’ancien programme occupe un autre emplacement et que la destination normale est déjà vide. Si l’ancien programme occupe cette destination, migrez les données nécessaires et désinstallez-le avant le setup comme expliqué ci-dessus ; ces actions ne contournent pas le contrôle de la cible :

```json
{
  "legacy": {
    "detect": [
      {
        "type": "registry_key",
        "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1"
      }
    ],
    "actions": [
      {
        "type": "migrate",
        "from": "{appdata}/Cyberalien/MonApp Legacy",
        "to": "{paths.config}",
        "mode": "merge_keep_target",
        "on_failure": "abort"
      },
      {
        "type": "run_uninstaller",
        "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1",
        "timeout_s": 120,
        "on_failure": "abort"
      }
    ]
  }
}
```

Examinez `QuietUninstallString`/`UninstallString` et les effets de l’ancien désinstalleur ; les paramètres varient selon l’outil. N’inventez pas d’arguments silencieux universels. Une migration Linux emploie les véritables chemins et actions disponibles plutôt qu’une détection de registre Windows.

L’action `migrate` **déplace les données** ; elle ne promet pas une sauvegarde conservée. Avec `merge_keep_target`, les fichiers déjà présents à destination gagnent ; le dossier source peut ensuite être supprimé si les protections de chemins l’autorisent, y compris les versions sources de fichiers en conflit qui n’ont pas été copiées. `merge_overwrite` remplace les fichiers correspondants. `move_if_target_empty` ignore une destination non vide. Les sources absentes sont ignorées. Utilisez des dossiers source et destination distincts, sans imbrication, et gardez la sauvegarde indépendante jusqu’à validation de la migration et de sa récupération.

Les désinstalleurs externes, l’installation des prérequis et les déplacements anciens ne sont pas tous annulés par la transaction des nouveaux fichiers. Si l’installation échoue après le nettoyage ancien, la restauration peut nécessiter l’installeur précédent de confiance et la sauvegarde. Prévoyez cette récupération. Reportez le nettoyage destructif s’il ne peut précéder sans risque une nouvelle installation confirmée.

<a id="updater-migration--replace"></a>

### Remplacer le code et le paquetage

Introduisez l’adaptateur CyInstaller, puis raccordez-y les commandes de mise à jour existantes. Retirez la planification automatique de l’ancien updater à l’initialisation de la nouvelle application. Retirez ses seuls paquets, helpers, enregistrements de services/tâches et scripts d’application de payload après vérification de leur absence d’autre usage. Arrêtez/désenregistrez les composants anciens installés par l’étape de migration propre à l’application.

Conservez le réseau sans rapport, les outils de téléchargement applicatifs, les contrôles de fonctionnement et la récupération de documents. Traduisez les préférences anciennes seulement lorsque leur sens correspond aux nouveaux réglages. Un échec de CyInstaller doit produire une erreur récupérable avec possibilité de réessai/setup manuel ; il ne doit pas déclencher l’ancien updater.

Adaptez le pipeline pour que **chaque** future release applicative comporte l’ensemble complet des fichiers CyInstaller, signé lorsque sa politique l’exige. Retirez l’étape de paquetage de l’ancien updater lorsqu’elle ne sert plus aux clients de transition restants. Alignez la version affichée par le logiciel, le changelog, le tag et la version applicative de `update.json`.

Publiez une première release gérée et une seconde version supérieure pour démontrer le parcours complet. Ne donnez pas à `--previous` un document d’updater antérieur à CyInstaller, sauf s’il s’agit déjà d’un manifeste CyInstaller compatible avec le même identifiant et la même chaîne de confiance. Voir la [production des releases](#app-adoption--release) et les [conditions de distribution](#app-adoption--ci).

<a id="updater-migration--acceptance"></a>

### Vérifier avant de basculer les utilisateurs

| Scénario | Résultat attendu |
| --- | --- |
| Setup neuf en périmètre personnel | Application, moteur et reçu existent ; la commande applicative de mise à jour ouvre CyInstaller. |
| Ancienne installation avec réglages/projets représentatifs | Destination valide, données conservées et ancienne activité de mise à jour arrêtée. |
| Destination volontairement occupée | Refus avant nettoyage ancien ; fichiers existants intacts. |
| Version gérée `1.0.0` vers `1.1.0` | Recherche, vérification, téléchargement, application et relance par le moteur. |
| Choix Plus tard ou élévation annulée | Application utilisable ; aucun updater concurrent n’est lancé. |
| Hors ligne, signature/empreinte invalide ou application encore ouverte | Erreur claire, vérifications conservées et données préservées. |
| Confirmation du démarrage et retour arrière disponible | Confirmer le démarrage sain et essayer le relais `103` dans un cas contrôlé séparé. |
| Désinstallation complète avec conservation de configuration | Respect des catégories déclarées et projets personnels intacts. |
| Nouvelle tentative de setup/migration | Installation gérée reconnue ; actions destructives initiales non rejouées aveuglément. |

Le basculement est prêt lorsque l’adaptateur, le manifeste, le premier relais, la conservation des données, la production de release et une vraie mise à jour par le moteur fonctionnent ensemble. Inscrivez les instructions de récupération et limites de plateforme propres au produit dans sa documentation. Ne présentez pas une autre application comme migrée parce que ce guide ou un modèle de setup existe.
