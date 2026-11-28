# 08 — Updater et intégration dans les apps

Les apps sont écrites dans des langages différents. Elles ne lient **aucune bibliothèque** : elles appellent
`<dossier de l'exe>\_cyinstall\cyinstall.exe` (ou `cyinstall-ui.exe`) et lisent sa sortie JSON.
CyHub utilise exactement le même contrat.

## 1. Deux façons d'intégrer

| Mode | L'app fait | CyInstaller fait |
|------|-----------|------------------|
| **Clé en main** | Lance `cyinstall-ui.exe update ui --app <id> --wait-pid <pid> --relaunch` puis se ferme (ou attend que l'utilisateur ait choisi) | Fenêtre CyUI : versions, importance, changelog Markdown, boutons ; téléchargement, application, relance. |
| **Intégré** | Appelle `cyinstall.exe check --json`, affiche l'info dans **sa propre** interface, puis demande le téléchargement et l'application | Tout le travail, sans aucune fenêtre. |

Les deux modes sont combinables : badge discret dans l'app (mode intégré), puis fenêtre CyInstaller quand
l'utilisateur clique (mode clé en main).

## 2. Flux recommandé (mode intégré)

```
Démarrage de l'app
  │
  ├─ (thread en arrière-plan)  cyinstall check --auto --json
  │       code 0   → rien
  │       code 100 → mise à jour disponible
  │                    ├─ mandatory      → fenêtre bloquante dans l'app
  │                    ├─ recommended    → notification « Mise à jour disponible »
  │                    └─ optional       → badge discret
  │
  ├─ si auto_download : cyinstall update --download-only --json      → code 102 (prête)
  │
Utilisateur clique « Mettre à jour » (ou ferme l'app avec une mise à jour prête)
  │
  └─ lancer, détaché :  cyinstall update --apply --wait-pid <pid> --relaunch
     puis quitter l'app proprement
          │
          ▼
     le moteur attend la fin du processus <pid>
     → applique la mise à jour (transaction, rollback si échec)
     → relance l'app avec --cy-updated-from <ancienne version>
```

`check --auto` respecte `check_interval_hours` et `auto_check` : l'app peut l'appeler à chaque démarrage sans
surcharger GitHub.

### Appliquer à la fermeture

Une app peut proposer « Installer à la fermeture » : quand l'utilisateur quitte, elle lance
`cyinstall update --apply --wait-pid <pid>` **sans** `--relaunch`. La mise à jour s'applique en silence ; l'app
démarrera directement en nouvelle version la fois suivante.

## 3. Déroulé de `update --apply`

```
 1. Prendre le verrou de l'app
 2. Se relocaliser dans {temp} (05 §11)
 3. Attendre --wait-pid (délai max 60 s, puis traitement normal des processus)
 4. Lire update.json vérifié (cache) → payload en cache vérifié, sinon téléchargement
 5. Si engine.min_protocol > protocole local → télécharger le moteur de la release, vérifier, lui déléguer la commande
    (avec --delegated : un moteur délégué encore trop ancien s'arrête avec PROTOCOL_TOO_OLD)
 6. Télécharger le cyinstaller.json de la version, vérifié avec le SHA-256 de update.json
 7. Évaluer les prérequis du nouveau manifeste (06 §6, phase 4)
 8. Legacy (si le nouveau manifeste en déclare)
 9. Fermer les processus restants
10. Hook pre_update (ancienne version)
11. Extraire dans <install_dir>.cy-staging\
12. Basculer fichier par fichier (transaction) :
      fichiers de l'ancienne version (reçu) et _cyinstall\  → <install_dir>.cy-previous\  (+ _receipt.json)
      fichiers de la nouvelle version                        → <install_dir>
    Les fichiers files.mutable et les fichiers ajoutés par l'utilisateur (absents du reçu) restent en place.
    Le déplacement fonctionne même sur l'exe du moteur en cours d'exécution, contrairement à une suppression.
13. Copier le moteur de la release (asset "engine") dans _cyinstall\, ou le moteur courant s'il n'y en a pas
14. Mettre à jour intégrations, entrée Ajout/Suppression, app-install.json, reçu
15. Hook post_update (nouvelle version) — échec + on_failure=rollback → retour à l'ancienne version
16. Relancer l'app si --relaunch : <exe> --cy-updated-from <ancienne version> [--relaunch-args]
```

Les **options et composants** de l'installation sont conservés. Une option nouvelle dans le manifeste prend sa valeur
par défaut (et l'utilisateur peut la changer ensuite via *modify*). Une option disparue est retirée du reçu. Un
composant nouveau, coché par défaut, est ajouté ; un composant supprimé ou renommé par la nouvelle version est
simplement retiré de la sélection (ses fichiers partent avec l'ancienne version).

### Retour arrière

- Pendant l'opération : tout échec avant la fin de l'étape 15 restaure l'ancienne version ; le code de retour indique
  la cause (`15` pour un hook, `4` pour un fichier corrompu…).
- Après coup : `cyinstall rollback --app <id>` restaure la version de `<install_dir>.cy-previous\`. Une seule version
  précédente est conservée ; après un rollback, il n'y en a plus (un second rollback est refusé).
- **Démarrage confirmé** (optionnel, `"update": { "confirm_startup": true, "confirm_attempts": 3 }`) : après une
  mise à jour, le moteur attend une confirmation (`{cyi_state}\apps\<id>\startup.json`).
  1. Au tout début de son démarrage, l'app appelle `cyinstall startup` : chaque appel compte un lancement.
  2. Une fois qu'elle fonctionne vraiment (fenêtre affichée, données chargées…), elle appelle `cyinstall confirm`.
  3. Si elle a été lancée `confirm_attempts` fois sans confirmer, le lancement suivant reçoit le code `103`
     (`ROLLBACK_SUGGESTED`). L'app quitte et ouvre `cyinstall-ui startup --wait-pid <pid> --relaunch` : la fenêtre
     propose de **revenir** à la version précédente (rollback) ou de **garder** la nouvelle (vaut confirmation), puis
     relance l'app.

  Un retour arrière, une nouvelle mise à jour ou une version précédente qui n'existe plus mettent fin à l'attente.
  Avec `cyinstall_client.hpp` : `if (cyinstall::startup_check()) return 0;` en première ligne, puis
  `cyinstall::confirm();`.

## 4. Mises à jour du moteur lui-même

Le moteur fait partie de chaque release de l'app (`_cyinstall\` est recopié à chaque mise à jour) :
**mettre à jour l'app met à jour son moteur**. Il n'y a pas d'auto-mise à jour séparée.

Si une release exige un protocole plus récent que la copie locale (`engine.min_protocol`), la copie locale télécharge
`cyinstall-<os>-<arch>.zip` de cette release, le vérifie, et lui délègue l'opération (étape 5). La délégation fonctionne
aussi depuis la fenêtre (`cyinstall-ui`, updater portable) : la demande est alors réécrite en commande `cyinstall update …`,
et le résultat affiché est celui du moteur délégué (son code de sortie), jamais un succès par défaut.

### Garanties autour de l'application

- **Préparée = applicable hors ligne.** `update --download-only` (code `102`) télécharge et vérifie le paquet, le
  manifeste de la version et le moteur de la release : `update --apply` n'a alors plus besoin du réseau.
- **L'application n'est fermée qu'au dernier moment.** La fenêtre de mise à jour télécharge et vérifie d'abord, pendant
  que l'application tourne encore ; elle ne lui demande de se fermer qu'avant l'application des fichiers.
- **Jamais d'application laissée fermée.** Avec `--relaunch`, si la mise à jour échoue (réseau, fichier verrouillé,
  droits refusés, paquet corrompu…) ou s'il n'y avait rien à installer, la version toujours installée est relancée, sans
  `--cy-updated-from`. L'application retrouve alors la mise à jour « disponible » à sa prochaine vérification.
- **Après un retour arrière**, la version quittée est ajoutée aux versions ignorées (sauf si elle est obligatoire) : elle
  n'est plus reproposée automatiquement, mais reste installable à la demande (`update`, ou `config set skipped_versions`
  vide).
- Deux vérifications lancées en même temps (deux fenêtres de l'application) ne se gênent pas : chacune télécharge dans
  son propre dossier temporaire.

## 5. Exemples d'appel

### Python

```python
import json, os, subprocess, sys

UPDATER = os.path.join(os.path.dirname(sys.executable), "_cyinstall", "cyinstall.exe")

def check_update():
    p = subprocess.run([UPDATER, "check", "--auto", "--json"],
                       capture_output=True, text=True, encoding="utf-8",
                       creationflags=subprocess.CREATE_NO_WINDOW)
    lines = [json.loads(l) for l in p.stdout.splitlines() if l.strip()]
    result = next(l for l in reversed(lines) if l["type"] == "result")
    return result if p.returncode in (100, 102) else None

def apply_update_and_quit():
    subprocess.Popen([UPDATER, "update", "--apply", "--wait-pid", str(os.getpid()), "--relaunch"],
                     creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NO_WINDOW)
    sys.exit(0)
```

### C#

```csharp
var updater = Path.Combine(AppContext.BaseDirectory, "_cyinstall", "cyinstall.exe");

var psi = new ProcessStartInfo(updater, "check --auto --json") {
    RedirectStandardOutput = true, UseShellExecute = false, CreateNoWindow = true,
    StandardOutputEncoding = Encoding.UTF8
};
using var p = Process.Start(psi)!;
string? last = null;
while (p.StandardOutput.ReadLine() is { } line) last = line;   // la dernière ligne est le résultat
p.WaitForExit();
if (p.ExitCode is 100 or 102) {
    using var doc = JsonDocument.Parse(last!);
    var latest = doc.RootElement.GetProperty("latest_version").GetString();
    var mandatory = doc.RootElement.GetProperty("mandatory").GetBoolean();
    // afficher dans l'interface de l'app…
}

// Appliquer :
Process.Start(new ProcessStartInfo(updater,
    $"update --apply --wait-pid {Environment.ProcessId} --relaunch") { UseShellExecute = false, CreateNoWindow = true });
Application.Exit();
```

### C++

`client/cyinstall_client.hpp` (publié aussi avec chaque release de CyInstaller) : un seul en-tête, C++17, sans
dépendance. Il ne contient aucune logique d'installation : il lance `_cyinstall\cyinstall.exe --json …`, lit les
lignes JSON et rend le code de retour. L'`app.id` n'est pas nécessaire : le moteur le déduit de son dossier.

```cpp
#include "cyinstall_client.hpp"

// Au démarrage, dans un thread (respecte check_interval_hours, ne coûte presque rien) :
cyinstall::Result r = cyinstall::check();          // check --auto ; check(false) force la vérification
if (r.update_available()) {
    std::string v   = cyinstall::json_string(r.json, "latest_version");
    bool mandatory  = cyinstall::json_bool(r.json, "mandatory");

    // Soit la fenêtre de CyInstaller fait tout (notes, Mettre à jour / Plus tard / Ignorer) :
    cyinstall::show_update_window();               // update ui --wait-pid <pid> --relaunch

    // Soit l'app a sa propre interface :
    cyinstall::download([](const std::string& line) { /* progression (JSON) */ });   // code 102 = prête
    cyinstall::apply_on_exit();                    // update --apply --wait-pid <pid> --relaunch, puis quitter
}

// Après une relance par l'updater :
if (auto from = cyinstall::updated_from()) { /* afficher les nouveautés depuis *from */ }
```

| Fonction | Rôle |
|----------|------|
| `installed()` | `false` si l'exe ne vient pas d'une installation CyInstaller (build de développement) : tout le reste ne fait alors rien. |
| `run(args, on_event)` | Lance `cyinstall.exe --json <args>` et attend ; `Result{exit_code, json, events}`. |
| `check(automatic)`, `download(on_event)` | `check [--auto]`, `update --download-only`. |
| `apply_on_exit(relaunch, relaunch_args)` | Lance l'updater détaché, qui attend la fin du processus courant. |
| `show_update_window(relaunch, mandatory_blocks)` | Lance `cyinstall-ui.exe update ui` détaché. |
| `updated_from()` | Valeur de `--cy-updated-from`, si présente. |
| `startup_check(relaunch, relaunch_args)` | `startup` ; sur le code `103`, ouvre la fenêtre de retour arrière et rend `true` : l'app doit quitter. |
| `confirm()` | `confirm` : la nouvelle version fonctionne. |
| `json_string`, `json_bool`, `json_number` | Lecture des clés de premier niveau du résultat, sans bibliothèque JSON. |

Testé de bout en bout par `e2e_phase6` (`tests/client_app`) : vérification, téléchargement, application à la
fermeture et relance avec `--cy-updated-from`.

### Mode clé en main (tous langages)

```text
"<dossier de l'exe>\_cyinstall\cyinstall-ui.exe" update ui --wait-pid <pid> --relaunch
```

La fenêtre s'affiche ; si l'utilisateur choisit « Plus tard », le moteur se termine avec le code `6` et l'app
continue normalement. S'il choisit « Mettre à jour », le moteur demande à l'app de se fermer
(`WM_CLOSE` sur ses fenêtres), attend `--wait-pid`, applique, relance.

## 6. Fenêtre de mise à jour (CyUI)

```
┌──────────────────────────────────────────────────────────┐
│ [icône]  MonApp — mise à jour disponible                 │
│          1.3.0  →  1.4.0          [ CRITIQUE ] [SÉCURITÉ]│
├──────────────────────────────────────────────────────────┤
│ Nouveautés                                               │
│ ┌──────────────────────────────────────────────────────┐ │
│ │ 1.4.0 — 24/11/2026                                   │ │
│ │  Ajouté                                              │ │
│ │   • Export PDF                                       │ │
│ │ 1.3.2 — 02/11/2026                  [SÉCURITÉ]       │ │
│ │   • Correction d'une faille…                         │ │
│ └──────────────────────────────────────────────────────┘ │
│ Taille : 46 Mo · Canal : stable · Voir sur GitHub        │
├──────────────────────────────────────────────────────────┤
│ [ Ignorer cette version ]  [ Plus tard ]  [ Mettre à jour ]
└──────────────────────────────────────────────────────────┘
```

- Le changelog est rendu en Markdown (module de documents de CyUI).
- « Ignorer cette version » est masqué si `mandatory` ; « Plus tard » aussi si l'app a passé `--mandatory-blocks`.
- Pendant l'application : barre de progression par étape, puis relance.
