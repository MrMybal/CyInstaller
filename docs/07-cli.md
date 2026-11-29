# 07 — Ligne de commande

`cyinstall` fournit les outils en console et le protocole JSON. `cyinstall-ui` possède les entrées graphiques
`install`, `maintenance`, `uninstall`, `update ui` et `startup` ; il n’expose pas tous les outils CLI.
La [référence actuelle](../Documentation/Documentation.html#/fr/cli) reprend l’aide réelle de la CLI. Les paramètres `--silent` et `--silent --allow-downgrade` appartiennent aux exécutables de setup : voir le [tableau des relances silencieuses](../Documentation/Documentation.html#/fr/install/silent).
Les noms portent le suffixe `.exe` sur Windows.

## 1. Sélection de l'app

| Cas | App ciblée |
|-----|-----------|
| `--app <id>` | L'app installée avec cet id (lue dans `{cyi_state}\apps\<id>\receipt.json`). |
| exécuté depuis `<install_dir>\_cyinstall\` sans `--app` | L'app à laquelle appartient ce dossier (lue dans `_cyinstall/app-install.json`). Vaut pour `uninstall`, `verify`, `repair`, `modify`, `check`, `update`, `rollback`, `skip`, `config` et `info`, dans les deux exécutables. Ailleurs, `--app` est obligatoire. |
| setup (`*-setup.exe`) | L'app dont le manifeste est embarqué. |
| `--manifest <fichier> --payload <zip ou URL>` | Un manifeste (`cyinstaller.json`) et son paquet, pour `install`. |
| `--repo <owner/repo>` | Une app pas encore installée : manifeste et `update.json` lus depuis ses releases. |

## 2. Options globales

| Option | Effet |
|--------|-------|
| `--json` | Sortie machine : une ligne JSON par événement sur stdout ([§5](#5-protocole-dévénements-json)). Implique `--non-interactive`. |
| `--quiet` | Aucune sortie hors erreurs. |
| `--non-interactive` | Ne pose aucune question : valeurs par défaut ou échec si une décision est nécessaire. |
| `--yes` | Répond « oui » aux confirmations. |
| `--log <fichier>` | Journal détaillé dans ce fichier (en plus du journal de l'état local). |
| `--lang <code>` | Langue des messages affichés (`fr`, `en` ; par défaut celle de Windows). La sortie `--json` reste en anglais. |
| `--no-elevate` | Ne demande jamais les droits d'administrateur : une opération sur une installation « pour tous les utilisateurs » échoue (code `9`) au lieu de se relancer élevée ([05 §12](05-installer.md#12-scope-machine)). |
| `--scope user\|machine` | Force le scope. |
| `--version`, `-v` | Version du moteur. |
| `--help`, `-h` | Aide. |

## 3. Commandes

### Informations

```powershell
cyinstall info [--app <id>] [--json]        # moteur (version, protocole) + état de l'app si ciblée
cyinstall list [--json]                     # apps installées (lecture des reçus)
cyinstall manifest validate <cyinstaller.json>
```

### Installation et maintenance

```powershell
cyinstall install   [--repo <o/r> | --manifest <cyinstaller.json> --payload <zip|URL> [--sha256 <hash>]]
                    [--version <x.y.z>] [--channel stable|beta]
                    [--dir <dossier>] [--components a,b] [--options <fichier.json>] [--set clé=valeur]...
                    [--interactive] [--all-options] [--defaults]
                    [--install-prereqs] [--install-optional-prereqs]

cyinstall maintenance --app <id>            # (UI) écran Modifier / Réparer / Désinstaller
cyinstall modify    --app <id> [--options <fichier.json>] [--set clé=valeur]... [--components a,b]
                    [--payload <zip|URL>] [--sha256 <hash>] [--interactive] [--all-options]
cyinstall verify    --app <id> [--json]
cyinstall repair    --app <id> [--payload <zip|URL>] [--sha256 <hash>] [--full] [--reset-options] [--reset-config]
                    [--manifest <copie exacte du manifeste>] [--interactive] [--dir <dossier d'installation>]   # --dir : reçu perdu (05 §7)
cyinstall uninstall --app <id> [--clean] [--keep config,data] [--include user_files]
cyinstall rollback  --app <id>
```

`--manifest` + `--payload` installe à partir de fichiers explicites (développement, tests, CI) : `--version` est
alors obligatoire, et `--sha256` aussi si le payload est une URL. C'est la seule forme disponible en phase 1 ;
`--repo` et `--source` arrivent avec la phase 3.

Options d'installation :
- `--interactive` : pose les questions dans la console (pages repliées ignorées, sauf `--all-options`) ;
- `--options <fichier>` : lit les réponses (`schema/options.schema.json`) ; les options absentes prennent leur valeur
  par défaut, et ses `components` servent si `--components` n'est pas donné ;
- `--set clé=valeur` : fixe une option (répétable, prioritaire sur `--options`) ; `true`/`false` et les entiers sont
  convertis, le reste est une chaîne ;
- `--defaults` : accepte toutes les valeurs par défaut sans question.
- Sans aucune de ces options : `cyinstall.exe` utilise `--interactive` si la console est interactive,
  sinon `--defaults` ; `cyinstall-ui.exe` affiche l'assistant. `--interactive` explicite lit aussi les réponses
  depuis un tube (scripts, tests).

`modify` sans `--options`, `--set` ni `--components`, dans une console interactive, repose les questions avec les
valeurs actuelles.

### Options

```powershell
cyinstall options --app <id> --show                          # valeurs actuelles
cyinstall options --manifest <f> --export-defaults [--out f] # fichier de réponses rempli avec les défauts
cyinstall options --manifest <f> --schema                    # description des options (types, choix, conditions) en JSON
cyinstall options --app <id> --export-defaults | --schema    # idem, d'après le manifeste de l'installation
```

`--repo <o/r>` remplacera `--manifest` avec la phase 3.

### Mises à jour

```powershell
cyinstall check     --app <id> [--channel <c>] [--auto] [--json]
cyinstall update    --app <id> --from-package <zip> --package-manifest <cyinstaller.json> --package-version <x.y.z>
                    [--allow-downgrade]       # depuis un paquet local (ce que fait un setup plus récent)
cyinstall update    --app <id> [--version <x.y.z> [--allow-downgrade]] [--download-only] [--apply]
                    [--wait-pid <pid>] [--relaunch [--relaunch-args "..."]] [--json]
cyinstall update ui --app <id> [--wait-pid <pid>] [--relaunch] [--mandatory-blocks]
                                            # (UI) fenêtre de mise à jour complète ;
                                            # --mandatory-blocks : masque « Plus tard » si la mise à jour est obligatoire
cyinstall skip      --app <id> --version <x.y.z>    # ignorer cette version (refusé si mandatory)
cyinstall startup   --app <id>    # appelé par l'app au démarrage : code 103 si un retour arrière est conseillé
cyinstall confirm   --app <id>    # appelé par l'app quand elle fonctionne après une mise à jour
cyinstall-ui startup [--app <id>] [--wait-pid <pid>] [--relaunch]   # (UI) fenêtre « Revenir / Garder » après un code 103
cyinstall config    --app <id> get|set <clé> [valeur]
```

Clés de `config` (stockées dans `settings.json` ; pour une installation `machine`, dans le profil de l'utilisateur,
[05 §2](05-installer.md#2-état-local)) :

| Clé | Valeurs | Défaut |
|-----|---------|--------|
| `channel` | `stable`, `beta` | `update.default_channel` |
| `auto_check` | `true`, `false` | `true` |
| `auto_download` | `true`, `false` | `update.auto_download` |
| `skipped_versions` | liste ; `set skipped_versions ""` la vide | `[]` |

Précisions sur le comportement :
- `check` sans `--auto` interroge toujours la source ; s'il n'y a pas de réseau, il répond depuis le cache avec
  `"offline": true` (code `5` seulement si aucun cache n'existe).
- `check --auto` ne fait aucune requête si `auto_check` vaut `false` ou si la dernière vérification date de moins de
  `update.check_interval_hours` : il répond depuis le cache avec `"cached": true`.
- `update` sans option télécharge puis installe. `--download-only` s'arrête avec le code `102` ; `--apply` réutilise
  ce qui a été préparé (et télécharge ce qui manque).
- `update` (sauf `--download-only`), `rollback`, `repair` et `uninstall` se relocalisent dans `%TEMP%` quand ils sont
  lancés depuis `_cyinstall\`.
- `update --version <x.y.z>` plus ancienne que la version installée est refusée (code `2`) ; avec `--allow-downgrade`,
  elle est installée comme une mise à jour (la version courante devient la version précédente, `rollback` possible).
  Un setup plus ancien que l'installation propose aussi, comme choix explicite, d'installer sa version.
- `startup` et `confirm` : voir [08 §3](08-updater.md#retour-arrière). Sans confirmation attendue, `startup` répond
  `0` (`"status": "ok"`) sans rien faire : l'app peut l'appeler à chaque démarrage.
- `install --repo <owner/repo> [--version x.y.z] [--channel beta]` lit `update.json`, `update.json.sig`,
  `cyinstaller.json` et le payload de la release. La clé publique est celle du manifeste de la release (confiance au
  premier usage), puis elle est figée dans le reçu.

### Prérequis

```powershell
cyinstall prereq check    --app <id> | --manifest <f> [--options f.json] [--set k=v]   # code 8 si un obligatoire manque
cyinstall prereq install  --app <id> | --manifest <f> [--optional]
cyinstall prereq download --app <id> | --manifest <f> [--all]    # télécharge et vérifie sans rien exécuter
```

`install`, `repair`, `modify` et `update` acceptent `--install-prereqs` (installer sans demander les prérequis
obligatoires manquants) et `--install-optional-prereqs`. Sans ces options et sans console interactive, un prérequis
obligatoire manquant arrête l'opération avec le code `8`. Détails : [06](06-prerequisites.md).

### Outils de publication (utilisés par le CI)

```powershell
cyinstall keygen --out <dossier>                           # publisher.key (secret) + publisher.pub ; n'écrase jamais
cyinstall sign   <fichier> [--key <fichier de clé>]        # produit <fichier>.sig ; sans --key : variable CYINSTALLER_SIGNING_KEY
cyinstall pack   --manifest <cyinstaller.json> (--payload <zip> | --online) --version <x.y.z> --out <setup.exe>
                 [--channel stable] [--ui <cyinstall-ui.exe>] [--assets <dossier icône/licence>]
cyinstall release-manifest --manifest <…> --changelog CHANGELOG.md --version <x.y.z> --assets <dossier>
                           [--out update.json] [--history 20] [--previous <update.json>] [--rotate-from <clé>]
cyinstall release --manifest <cyinstaller.json> --changelog CHANGELOG.md --app-dir <dossier construit>
                  --version <x.y.z> --out <dossier de release> [--key <fichier>] [--platform <win-x64|linux-x64…>]
                  [--hooks <dossier>] [--no-websetup] [--sign-command "<commande> {file}"]
                  [--previous <update.json précédent>] [--notes-file <notes.md>] [--history 20]
                  [--rotate-from <ancienne clé secrète>]
```

`release` fait **toute** la release en une commande (c'est ce que lance `package.yml`, [10](10-ci-pipeline.md)) :

1. Contrôles, avant d'écrire quoi que ce soit : manifeste valide, version SemVer, plateforme déclarée dans
   `platforms.windows.archs`, clé (`--key`, sinon variable `CYINSTALLER_SIGNING_KEY`) correspondant à
   `signing.publisher_key`, `main_executable` présent, pas de dossier `_cyinstall/` ni `_hooks/` dans l'app,
   section du CHANGELOG pour la version, dossier de sortie vide. Avec `--previous` : même `app.id` et version
   strictement supérieure.
2. Copie du moteur (le `cyinstall.exe` qui exécute la commande et le `cyinstall-ui.exe` voisin), signée par
   `--sign-command`, puis `cyinstall-<plateforme>.zip`.
3. Paquet `<file_name>-<v>-<plateforme>.zip` : le dossier de l'app, plus les hooks (`--hooks`, par défaut
   `hooks/` à côté du manifeste) dans `_hooks/`.
4. `cyinstaller.json`, setup hors ligne et (sauf `--no-websetup`) setup en ligne, chacun signé par `--sign-command`.
5. `update.json`, `update.json.sig`, puis `SHA256SUMS.txt` sur tous les fichiers. `--notes-file` écrit la section
   du CHANGELOG pour le texte de la release GitHub.

`--platform` vaut par défaut celle du système qui lance la commande : une release Linux se construit sous Linux et une
release Windows sous Windows, car le moteur livré est celui qui exécute `release` (`cyinstall-<plateforme>.zip`). Les
setups sont `-setup.exe` / `-websetup.exe` sous Windows, `-setup.run` / `-websetup.run` sous Linux.

`--rotate-from` (ou la variable `CYINSTALLER_ROTATE_FROM_KEY`) change la clé de signature : l'ancienne clé secrète
signe la nouvelle clé publique (`signing.publisher_key` du manifeste), et ce maillon est ajouté à `key_rotations` de
`update.json` ([09 §3](09-security.md#rotation-de-clé)). La chaîne de la release précédente (`--previous`) est toujours
recopiée. Si le `update.json.sig` précédent est présent à côté de `--previous`, `release` vérifie que la clé du manifeste
est atteignable depuis la clé qui l'a signé : un changement de clé sans `--rotate-from` est refusé (code `4`), car les
installations existantes refuseraient la mise à jour.

`--sign-command` est lancée par `cmd.exe` pour chaque exe, `{file}` remplacé par son chemin entre guillemets ;
un code de retour non nul fait échouer la release. Sans elle, rien n'est signé (Authenticode, [09 §4](09-security.md)).

`pack` valide le manifeste et le paquet, puis écrit le setup (contenu : [01 §2](01-architecture.md#contenu-dun-setup)).
L'icône et la licence sont cherchées dans `--assets`, par défaut le dossier du manifeste (`.cyinstaller/`).

`release-manifest` cherche dans `--assets` les fichiers nommés selon la convention
(`<file_name>-<version>-win-<arch>.zip`, `-setup.exe`, `cyinstall-win-<arch>.zip`) et échoue si le CHANGELOG n'a pas de
section pour la version, si aucun payload n'est trouvé, ou si un `cyinstaller.json` présent dans le dossier diffère
du manifeste donné.

### Commandes internes

Utilisées par le moteur lui-même ; documentées pour le diagnostic, non destinées aux apps.

| Commande / option | Rôle |
|-------------------|------|
| `prereq-elevated --plan <f> --result <f>` | Processus élevé qui installe les prérequis déjà vérifiés ([06 §4](06-prerequisites.md#4-élévation)). |
| `--relocated <chemin>` | Ajoutée par la relocalisation du moteur ([05 §11](05-installer.md#11-relocalisation-du-moteur)). |
| `--delegated` | Ajoutée quand un moteur trop ancien délègue `update` au moteur de la release ([08 §4](08-updater.md#4-mises-à-jour-du-moteur-lui-même)). |
| `--elevated-child --event-file <f>` | Copie élevée d'une commande sur une installation « pour tous les utilisateurs » : ses événements JSON sont écrits dans `<f>` et réaffichés par la copie non élevée ([05 §12](05-installer.md#12-scope-machine)). |
| `--resume-install <f>` | (UI) L'assistant relancé avec les droits d'administrateur reprend les réponses de `<f>` et installe directement. |
| `--resume-update <x.y.z>`, `--resume-rollback` | (UI) La fenêtre de mise à jour ou de démarrage relancée avec les droits d'administrateur installe cette version, ou revient à la précédente, sans reposer la question. |

## 4. Codes de retour

| Code | Nom | Sens |
|------|-----|------|
| `0` | `OK` | Succès (pour `check` : aucune mise à jour). |
| `1` | `ERROR` | Erreur non classée (détail dans le journal). |
| `2` | `INVALID_ARGS` | Arguments invalides. |
| `3` | `INVALID_MANIFEST` | Manifeste, `update.json` ou fichier de réponses invalide. |
| `4` | `INTEGRITY_FAILED` | Hash, taille ou signature incorrects. |
| `5` | `NETWORK_ERROR` | Réseau indisponible ou erreur HTTP. |
| `6` | `CANCELLED` | Annulé par l'utilisateur. |
| `7` | `APP_RUNNING` | L'app n'a pas pu être fermée. |
| `8` | `PREREQ_MISSING` | Prérequis obligatoire absent ou en échec. |
| `9` | `ELEVATION_DENIED` | Droits administrateur requis et refusés. |
| `10` | `LOCKED` | Une autre opération est en cours sur cette app. |
| `11` | `NOT_INSTALLED` | L'app n'est pas installée. |
| `12` | `DISK_SPACE` | Espace disque insuffisant. |
| `13` | `VERIFY_FAILED` | `verify` a trouvé des problèmes. |
| `14` | `PROTOCOL_TOO_OLD` | Le moteur local est trop ancien pour cette opération. |
| `15` | `HOOK_FAILED` | Un hook a échoué et l'opération a été annulée. |
| `16` | `ROLLED_BACK` | Réservé. En cas d'échec, le code indique la **cause** (`4`, `12`…) et le système est revenu à son état initial ; seul `17` signale un retour arrière incomplet. |
| `17` | `ROLLBACK_FAILED` | Échec **et** retour arrière incomplet : `repair` conseillé. |
| `18` | `ALREADY_INSTALLED` | (`install`) L’app est déjà installée ; pour un setup hors ligne silencieux de même version, aucune réparation n’est nécessaire. Une version plus récente du setup met à jour ; une plus ancienne conserve la version installée (`0`) sauf `--allow-downgrade`. |
| `100` | `UPDATE_AVAILABLE` | (`check`) Une mise à jour est disponible. |
| `101` | `SUCCESS_REBOOT_REQUIRED` | Succès, redémarrage nécessaire. |
| `102` | `UPDATE_READY` | (`update --download-only`) Mise à jour téléchargée et prête à appliquer. |
| `103` | `ROLLBACK_SUGGESTED` | (`startup`) La version mise à jour a été lancée trop de fois sans confirmer son démarrage : un retour à la version précédente est conseillé. |

Les codes ne changent jamais de sens. De nouveaux codes peuvent être ajoutés.

## 5. Protocole d'événements JSON

Avec `--json`, chaque ligne de stdout est un objet JSON complet (format *JSON Lines*). Tous portent
`"v": 1` (protocole) et `"type"`. stderr ne contient que des erreurs fatales en texte.

```json
{"v":1,"type":"start","operation":"update","app_id":"mrmybal.monapp","pid":4120}
{"v":1,"type":"step","step":"download","status":"start","label":"Téléchargement de MonApp 1.4.0"}
{"v":1,"type":"progress","step":"download","current":12058624,"total":48211933,"percent":25.0,"speed_bps":5242880}
{"v":1,"type":"step","step":"download","status":"done"}
{"v":1,"type":"log","level":"warn","message":"Le fichier plugins/old.dll n'existe plus dans la nouvelle version"}
{"v":1,"type":"step","step":"apply","status":"start","label":"Installation des fichiers"}
{"v":1,"type":"progress","step":"apply","current":412,"total":1033,"percent":39.9}
{"v":1,"type":"step","step":"apply","status":"done"}
{"v":1,"type":"result","code":0,"status":"ok","version":"1.4.0","previous_version":"1.3.2"}
```

| `type` | Champs |
|--------|--------|
| `start` | `operation`, `app_id`, `pid` |
| `step` | `step`, `status` (`start`, `done`, `skipped`, `failed`), `label` (texte localisé) |
| `progress` | `step`, `current`, `total`, `percent`, `speed_bps` (téléchargements) |
| `log` | `level` (`debug`, `info`, `warn`, `error`), `message` |
| `result` | `code`, `status`, plus les données propres à la commande |

Identifiants d'étapes : `resolve`, `verify_manifest`, `prereq_check`, `prereq_download`, `prereq_install`,
`legacy`, `close_processes`, `download`, `extract`, `hooks`, `apply`, `integrate`, `finalize`, `rollback`.

Une ligne `result` est **toujours** la dernière ligne, y compris en cas d'erreur.

**Langue.** Les textes du protocole (`label`, `message`) sont en **anglais**, stables d'une version à l'autre : une app
peut les journaliser ou les afficher tels quels. Ce qu'une personne lit (sortie console sans `--json`, interface) est
traduit à l'affichage par un catalogue de modèles (`src/core/src/messages.cpp`, `cyi::localize_message`) ; un message
inconnu du catalogue s'affiche en anglais. `tools/check_messages.py` (test `messages`) vérifie que chaque message du
moteur a sa version française.

### Résultat de `check`

```json
{
  "v": 1, "type": "result", "code": 100, "status": "update_available",
  "app_id": "mrmybal.monapp",
  "current_version": "1.3.0",
  "latest_version": "1.4.0",
  "channel": "stable",
  "severity": "critical",
  "security": true,
  "mandatory": true,
  "skipped": false,
  "download_size": 48211933,
  "downloaded": false,
  "released_at": "2026-11-24T10:00:00Z",
  "release_url": "https://github.com/MrMybal/MonApp/releases/tag/v1.4.0",
  "offline": false,
  "changelog_truncated": false,
  "changelog": [
    { "version": "1.4.0", "date": "2026-11-24", "severity": "recommended", "security": false, "notes": "…markdown…" },
    { "version": "1.3.2", "date": "2026-11-02", "severity": "critical",    "security": true,  "notes": "…markdown…" }
  ]
}
```

`status` : `up_to_date`, `update_available`, `update_ready` (déjà téléchargée), `skipped` (version ignorée par l'utilisateur).

### Annulation

- **Windows** : signaler l'événement nommé `Local\CyInstaller-Cancel-<pid>` (`<pid>` = le processus `cyinstall.exe`
  que l'appelant a lancé). C'est le moyen prévu pour une application qui lance l'updater sans console
  (`CREATE_NO_WINDOW`) : `OpenEventW(EVENT_MODIFY_STATE, FALSE, nom)` puis `SetEvent`. L'événement est créé par le
  moteur à son démarrage et transmis à ses copies (copie relocalisée, copie élevée, `--cancel-event` interne) : un seul
  nom suffit quel que soit le processus qui travaille réellement.
- **Linux** : `SIGINT` ou `SIGTERM` au processus.
- Ctrl+C dans une console.

Le moteur n'écoute pas stdin (il peut être celui de l'application appelante).

Le moteur termine l'étape atomique en cours, effectue le retour arrière et renvoie `6` (`CANCELLED`).
Une fois l'étape `apply` commencée, l'annulation est refusée (`log` d'avertissement) jusqu'à la fin de l'étape.

## 6. Mode console interactif

Exemple de `cyinstall install --repo MrMybal/MonApp --interactive` :

```
MonApp 1.4.0 — CyberAlien
Installation pour : l'utilisateur courant
Dossier : C:\Users\me\AppData\Local\Programs\MonApp
  Modifier ? [o/N] n

Prérequis
  ✓ Visual C++ Redistributable 2015-2022 x64   14.42
  ✗ .NET Desktop Runtime 8.0                    manquant (55 Mo, droits admin)
  Installer les prérequis manquants ? [O/n] o

Réglages
  Lancer au démarrage de Windows [o/N] : o
  Dossier des projets [C:\Users\me\Documents\MonApp] :
  Thème (dark/light) [dark] : light

[1/5] Prérequis .............. ✓
[2/5] Téléchargement ......... 46 Mo ████████████░░░░  74 %
```
