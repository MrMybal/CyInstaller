---
id: integration
title: Intégrer les mises à jour dans votre application
description: Appeler le moteur depuis C++, Python ou un autre langage et confirmer le démarrage.
section: Développeurs
parent: quickstart
order: 140
sourceRevision: 3
previous: updater-migration
next: publishing
---

## Appeler le moteur installé {#process}

Pour la procédure complète de paquetage et d’implémentation, commencez par [implémenter CyInstaller](doc:app-adoption). Si un système de mise à jour existe déjà, suivez aussi le [guide de migration](doc:updater-migration). Cette page décrit l’adaptateur de processus pour une installation gérée ou une [copie portable générée](doc:app-adoption#portable).

Utilisez l’exécutable du dossier `_cyinstall/` de votre installation. Un moteur installé lit `app-install.json` pour identifier son application ; une copie externe nécessite `--app`. Utilisez des tableaux d’arguments plutôt qu’une commande shell assemblée sans citation correcte.

| Plateforme | CLI | Interface graphique |
| --- | --- | --- |
| Windows | `_cyinstall/cyinstall.exe` | `_cyinstall/cyinstall-ui.exe` |
| Linux | `_cyinstall/cyinstall` | `_cyinstall/cyinstall-ui` |

Lancez les recherches et téléchargements hors du thread d’interface. Lisez stdout comme une suite d’objets JSON séparés par des retours à la ligne et retrouvez l’événement final `type: "result"`. Examinez le code de sortie : `0` indique un succès ou une version à jour, `100` une mise à jour disponible et `102` une mise à jour téléchargée/prête. Les autres codes sont détaillés dans la [référence du protocole](doc:protocol).

## Exemple Python {#python}

```python
import json
import os
import subprocess
from pathlib import Path

def check_update(application_folder):
    name = "cyinstall.exe" if os.name == "nt" else "cyinstall"
    engine = Path(application_folder) / "_cyinstall" / name
    process = subprocess.run(
        [str(engine), "--json", "check", "--auto"],
        capture_output=True, text=True, encoding="utf-8", check=False,
    )
    events = [json.loads(line) for line in process.stdout.splitlines() if line.strip()]
    result = next((e for e in reversed(events) if e.get("type") == "result"), None)
    return process.returncode, result
```

Fournissez le véritable dossier de l’application installée, pas le dossier de travail courant. Le chemin de l’exécutable d’une application empaquetée peut servir à le retrouver ; celui de l’interpréteur d’un script ne convient généralement pas.

## En-tête C++ sur Windows {#cpp}

`client/cyinstall_client.hpp` est un adaptateur de processus C++17 **Windows**, sans dépendance. Il utilise les API Windows et n’est pas un en-tête Linux portable. Il recherche `_cyinstall/` à côté de l’exécutable applicatif ; une disposition imbriquée sous `bin/` nécessite un adaptateur explicite vers la racine d’installation. Une application Linux peut appeler les exécutables avec son API de processus selon le contrat ci-dessus.

```cpp
#include "cyinstall_client.hpp"

void check_in_background() {
    auto result = cyinstall::check();
    if (result.update_available()) {
        cyinstall::show_update_window();
    }
}
```

| Fonction publique | Utilisation |
| --- | --- |
| `installed()` | Détecter le moteur local d’une installation gérée ou d’une copie portable. |
| `run(args, on_event, process_id)` | Attendre un appel CLI ; recevoir un `Result` avec code de sortie, JSON final et événements. |
| `check(automatic)` | Vérifier immédiatement ou respecter les préférences automatiques. |
| `cancel(pid)` | Demander l’annulation d’une opération CLI en cours sur Windows. |
| `download(on_event)` | Télécharger et vérifier sans appliquer. |
| `apply_on_exit(relaunch, relaunch_args)` | Lancer un moteur attendant ce processus ; quitter après son lancement réussi. |
| `show_update_window(relaunch, mandatory_blocks)` | Confier l’interaction de mise à jour à CyInstaller. |
| `updated_from()` | Lire la version antérieure transmise à la relance. |
| `startup_check(...)`, `confirm()` | Gérer l’état du démarrage et sa confirmation. |
| `json_string`, `json_bool`, `json_number` | Lire des valeurs simples de premier niveau dans le résultat. |

## Appliquer et relancer {#apply}

Lancez `cyinstall update --apply --wait-pid PID --relaunch` dans un processus détaché, puis fermez proprement l’application. Remplacez `PID` par son véritable identifiant de processus. Omettez `--relaunch` pour appliquer à la fermeture et démarrer normalement la fois suivante. Pour la fenêtre complète, utilisez `cyinstall-ui update ui --wait-pid PID --relaunch`.

Après la relance, l’application reçoit `--cy-updated-from` avec l’ancienne version. Traitez ces arguments sans les transmettre à un gestionnaire d’ouverture de document sans rapport. Un moteur élevé relance l’application avec les droits de l’utilisateur du bureau sur Windows.

Avec le parcours graphique, la préparation et la vérification précèdent la demande de fermeture de l’application. Si l’application de la mise à jour échoue ou devient inutile, `--relaunch` permet également au moteur de tenter de relancer la version encore installée. Traitez l’erreur finale indépendamment de la réussite de la relance. Si le moteur délègue à celui d’une release plus récente, son véritable code de sortie reste la référence.

## Annuler une opération d’arrière-plan {#cancel}

Sur Windows, signalez l’événement `Local\CyInstaller-Cancel-<pid>`, avec le PID du processus CLI lancé par l’application. Le moteur transmet ce canal d’annulation à ses copies relocalisées/élevées. L’en-tête C++ expose `cancel(pid)` ; le paramètre de sortie facultatif `process_id` de `run(args, on_event, process_id)` fournit le PID. Synchronisez son accès s’il est partagé entre threads et laissez le processus terminer avec le code `6`.

Sur Linux, envoyez SIGINT ou SIGTERM au moteur en cours d’exécution. Ctrl+C est disponible dans la console. La CLI n’interprète pas stdin comme un canal de commandes JSON d’annulation. Préférez ces mécanismes pris en charge à l’arrêt brutal pendant le remplacement de fichiers ; conservez les erreurs si la récupération reste incomplète.

## Confirmer le démarrage {#startup}

Activez `update.confirm_startup` et réglez `confirm_attempts` dans le manifeste. Au démarrage, appelez la commande `startup` du moteur. Si elle renvoie `103`, lancez `cyinstall-ui startup --wait-pid PID --relaunch` et quittez pour permettre le retour arrière proposé. N’appelez `confirm` qu’après l’initialisation réussie.

Avec l’en-tête Windows :

```cpp
if (cyinstall::startup_check()) return 0;
// Initialiser l’application, ses données et sa fenêtre principale.
cyinstall::confirm();
```

Il s’agit d’un signal explicite de bon fonctionnement fourni par l’application, pas d’un diagnostic automatique des plantages.
