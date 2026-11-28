# 03 — Manifeste `cyinstaller.json`

Le manifeste décrit **tout** ce que le moteur doit savoir sur une app. Il se trouve dans
`.cyinstaller/cyinstaller.json` du repo, est publié avec chaque release et est copié dans
`<install_dir>\_cyinstall\cyinstaller.json` à l'installation.

Le schéma JSON formel est [`schema/cyinstaller.schema.json`](../schema/cyinstaller.schema.json) (complétion et erreurs dans
les éditeurs grâce à la clé `$schema`). Ce document en est la référence lisible ; le moteur reste l'arbitre
(`cyinstall manifest validate` vérifie aussi les références entre options, le catalogue et les expressions régulières).

## 1. Exemple complet

```json
{
  "$schema": "https://raw.githubusercontent.com/MrMybal/CyInstaller/main/schema/cyinstaller.schema.json",
  "schema_version": 1,

  "app": {
    "id": "mrmybal.monapp",
    "name": "MonApp",
    "file_name": "MonApp",
    "publisher": "CyberAlien",
    "description": { "en": "My application", "fr": "Mon application" },
    "homepage": "https://github.com/MrMybal/MonApp",
    "icon": "assets/icon.ico",
    "banner": "assets/banner.png",
    "license": "assets/LICENSE.txt"
  },

  "source": {
    "github": "MrMybal/MonApp"
  },

  "platforms": {
    "windows": {
      "archs": ["x64"],
      "min_os": "10.0.17763",
      "main_executable": "MonApp.exe"
    },
    "linux": {
      "archs": ["x64"],
      "main_executable": "bin/monapp"
    }
  },

  "install": {
    "scopes": ["user", "machine"],
    "default_scope": "user",
    "default_dir": { "user": "{programs}/{app.name}", "machine": "{programfiles}/{app.name}" },
    "allow_custom_dir": true,
    "launch_after_install": true
  },

  "paths": {
    "config": "{appdata}/{app.publisher}/{app.name}",
    "data":   "{localappdata}/{app.publisher}/{app.name}/data",
    "cache":  "{localappdata}/{app.publisher}/{app.name}/cache",
    "logs":   "{localappdata}/{app.publisher}/{app.name}/logs",
    "extra": [
      { "path": "{options.projects_dir}", "category": "user_files" }
    ]
  },

  "files": {
    "mutable": ["plugins/user/**"]
  },

  "components": [
    { "id": "core",     "label": "MonApp", "required": true,  "files": ["**"] },
    { "id": "examples", "label": { "en": "Examples", "fr": "Exemples" }, "default": true, "files": ["examples/**"] }
  ],

  "options": [
    {
      "id": "start_with_windows",
      "type": "bool",
      "label": { "en": "Start with Windows", "fr": "Lancer au démarrage de Windows" },
      "default": false,
      "page": "general"
    },
    {
      "id": "projects_dir",
      "type": "path",
      "path_kind": "directory",
      "label": { "en": "Projects folder", "fr": "Dossier des projets" },
      "default": "{documents}/MonApp",
      "create": true,
      "page": "general"
    },
    {
      "id": "server_port",
      "type": "int",
      "label": { "en": "Local server port", "fr": "Port du serveur local" },
      "default": 8080, "min": 1024, "max": 65535,
      "page": "advanced"
    },
    {
      "id": "theme",
      "type": "choice",
      "label": "Theme",
      "default": "dark",
      "choices": [
        { "value": "dark",  "label": { "en": "Dark",  "fr": "Sombre" } },
        { "value": "light", "label": { "en": "Light", "fr": "Clair" } }
      ],
      "page": "general"
    }
  ],

  "option_pages": [
    { "id": "general",  "title": { "en": "Settings", "fr": "Réglages" } },
    { "id": "advanced", "title": { "en": "Advanced", "fr": "Avancé" }, "collapsed": true }
  ],

  "prerequisites": [
    { "id": "vcredist-2015-2022", "arch": "x64", "min_version": "14.40" },
    { "id": "dotnet-desktop-runtime", "min_version": "8.0" },
    { "id": "git", "min_version": "2.40", "required": false,
      "reason": { "en": "Needed for project sync", "fr": "Nécessaire pour la synchronisation des projets" } }
  ],

  "integration": {
    "shortcuts": [
      { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/MonApp.exe" },
      { "location": "desktop",    "name": "{app.name}", "target": "{install_dir}/MonApp.exe", "option": "desktop_shortcut" },
      { "location": "startup",    "name": "{app.name}", "target": "{install_dir}/MonApp.exe", "args": "--minimized",
        "when": { "option": "start_with_windows", "equals": true } }
    ],
    "file_associations": [
      { "extension": ".monapp", "prog_id": "MrMybal.MonApp.Project",
        "description": "MonApp project", "icon": "{install_dir}/MonApp.exe,1",
        "command": "\"{install_dir}/MonApp.exe\" \"%1\"" }
    ],
    "url_protocols": [
      { "scheme": "monapp", "command": "\"{install_dir}/MonApp.exe\" --url \"%1\"" }
    ],
    "path_env": { "dirs": ["{install_dir}/bin"], "option": "add_to_path" },
    "registry": [
      { "key": "Software/{app.publisher}/{app.name}", "values": { "InstallDir": "{install_dir}" } }
    ]
  },

  "processes": {
    "close_strategy": "ask",
    "graceful_timeout_s": 10,
    "extra_names": ["MonAppHelper.exe"]
  },

  "hooks": {
    "post_install":  { "run": "{install_dir}/MonApp.exe", "args": ["--cy-hook", "post-install"], "timeout_s": 60, "on_failure": "rollback" },
    "post_update":   { "run": "{install_dir}/MonApp.exe", "args": ["--cy-hook", "post-update"],  "timeout_s": 120, "on_failure": "rollback" },
    "pre_uninstall": { "run": "{install_dir}/_hooks/pre-uninstall.ps1", "timeout_s": 30, "on_failure": "warn" }
  },

  "legacy": {
    "detect": [
      { "type": "registry_key", "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1" }
    ],
    "actions": [
      { "type": "run_uninstaller", "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1",
        "args": ["/VERYSILENT", "/NORESTART"], "timeout_s": 120 },
      { "type": "migrate", "from": "{appdata}/MonApp", "to": "{paths.config}", "mode": "move_if_target_empty" },
      { "type": "delete_path", "path": "{programs}/MonApp Old" },
      { "type": "delete_shortcut", "path": "{desktop}/MonApp (old).lnk" }
    ]
  },

  "update": {
    "channels": ["stable", "beta"],
    "default_channel": "stable",
    "check_interval_hours": 24,
    "auto_download": true
  },

  "signing": {
    "publisher_key": "ed25519:REMPLACER_PAR_LA_CLE_PUBLIQUE_BASE64"
  }
}
```

Seuls `schema_version`, `app.id`, `app.name`, `app.publisher`, `source.github`, une section de `platforms`
(`windows` et/ou `linux`) avec son `main_executable`, et `signing.publisher_key` sont **obligatoires**.

**Plateformes.** Chaque section décrit ce que l'app fournit pour un système : `archs` (`x64`, `arm64`, et `x86` sous
Windows), `main_executable` (chemin dans le paquet), `min_os`. Le moteur lit la section du système où il tourne ; une
app sans section pour ce système est refusée à l'installation. Les paquets d'une release sont nommés par plateforme :
`<file_name>-<version>-win-x64.zip`, `<file_name>-<version>-linux-x64.zip` ; sous Linux, les permissions Unix
stockées dans le zip sont conservées (programmes exécutables).
Tout le reste a une valeur par défaut. Un manifeste minimal fait une vingtaine de lignes ([§14](#14-manifeste-minimal)).

## 2. Variables

Toutes les chaînes acceptent des variables `{nom}`, résolues au moment de l'installation.
Les chemins s'écrivent avec `/`, convertis selon l'OS.

| Variable | Windows (scope `user`) | Windows (scope `machine`) |
|----------|------------------------|---------------------------|
| `{programs}` | `%LOCALAPPDATA%\Programs` | `%ProgramFiles%` |
| `{programfiles}` | `%ProgramFiles%` | `%ProgramFiles%` |
| `{appdata}` | `%APPDATA%` (Roaming) | `%APPDATA%` de l'utilisateur courant |
| `{localappdata}` | `%LOCALAPPDATA%` | `%LOCALAPPDATA%` de l'utilisateur courant |
| `{programdata}` | `%ProgramData%` | `%ProgramData%` |
| `{documents}` | Documents de l'utilisateur | idem |
| `{desktop}` | Bureau de l'utilisateur | Bureau public |
| `{startmenu}` | Menu Démarrer de l'utilisateur | Menu Démarrer commun |
| `{startup}` | Démarrage de l'utilisateur | Démarrage commun |
| `{home}` | `%USERPROFILE%` | idem |
| `{temp}` | `%TEMP%` | idem |
| `{install_dir}` | dossier d'installation choisi | |
| `{cyi_state}` | `%LOCALAPPDATA%\CyInstaller` | `%ProgramData%\CyInstaller` |
| `{app.id}`, `{app.name}`, `{app.publisher}`, `{app.file_name}` | champs du manifeste | |
| `{version}` | version en cours d'installation | |
| `{os}`, `{arch}` | `win`, `x64` | |
| `{paths.config}`, `{paths.data}`, `{paths.cache}`, `{paths.logs}` | chemins résolus de §5 | |
| `{options.<id>}` | valeur de l'option | |

Les équivalents Linux (XDG) et macOS sont définis dans [11](11-roadmap.md).

## 3. `app`

| Champ | Type | Défaut | Description |
|-------|------|--------|-------------|
| `id` | string | — | Identifiant immuable ([02 §2](02-repository-convention.md)). |
| `name` | string | — | Nom affiché. |
| `file_name` | string | `name` sans espaces | Préfixe des fichiers de release. |
| `publisher` | string | — | Éditeur (affiché et utilisé dans les chemins). |
| `description` | texte localisé | `""` | Description courte. |
| `homepage` | URL | page du repo | |
| `icon` | chemin relatif à `.cyinstaller/` | icône générique | `.ico` multi-tailles recommandé. |
| `banner` | idem | aucune | Bannière de l'assistant. |
| `license` | idem | aucune | Si présent, l'assistant demande d'accepter la licence. |

**Texte localisé** : soit une chaîne, soit un objet `{ "en": "...", "fr": "..." }`.
Langue choisie : langue de l'interface Windows, puis `en`, puis la première disponible.

## 4. `install`

| Champ | Type | Défaut | Description |
|-------|------|--------|-------------|
| `scopes` | `["user"]`, `["machine"]` ou les deux | `["user"]` | Scopes autorisés. |
| `default_scope` | `user` / `machine` | premier de `scopes` | |
| `default_dir` | chemin ou objet par scope | `{programs}/{app.name}` | |
| `allow_custom_dir` | bool | `true` | L'utilisateur peut choisir le dossier. |
| `launch_after_install` | bool | `true` | Propose de lancer l'app à la fin. |

## 5. `paths` — dossiers de l'app

C'est la base du **mode clean**. Chaque dossier a une **catégorie**, et la désinstallation décide
selon la catégorie ([05](05-installer.md#5-désinstallation)).

| Catégorie | Champ | Défaut | Contenu attendu |
|-----------|-------|--------|-----------------|
| `install` | (implicite) | `{install_dir}` | Binaires. Toujours remplaçables. |
| `config` | `paths.config` | `{appdata}/{app.publisher}/{app.name}` | Préférences, réglages. |
| `data` | `paths.data` | `{localappdata}/{app.publisher}/{app.name}/data` | Données propres à l'app (bases, profils…). |
| `cache` | `paths.cache` | `{localappdata}/{app.publisher}/{app.name}/cache` | Recréable sans perte. |
| `logs` | `paths.logs` | `{localappdata}/{app.publisher}/{app.name}/logs` | Journaux. |
| `user_files` | `paths.extra[]` | aucun | Fichiers créés par l'utilisateur (projets…). **Jamais supprimés sans case cochée explicitement.** |

`paths.extra` accepte aussi les catégories `config`, `data`, `cache` et `logs`, pour une app qui
utilise plusieurs dossiers d'une même catégorie.

Les chemins résolus sont transmis à l'app dans `_cyinstall/app-install.json` ([05 §10](05-installer.md#10-fichier-destiné-à-lapp)) :
l'app **doit** utiliser ces chemins plutôt que de les recalculer.

## 6. `files`

| Champ | Type | Description |
|-------|------|-------------|
| `mutable` | globs | Fichiers du dossier d'installation que l'app modifie : ignorés par *verify* et conservés par *repair* et *update*. |
| `exclude` | globs | Fichiers du payload à ne pas installer (rare). |

## 7. `components` (optionnel)

Parties de l'app que l'utilisateur peut choisir d'installer ou non. Un composant sélectionne des fichiers du payload par globs.
Un fichier appartient au composant **le plus spécifique** qui le désigne.

| Champ | Type | Défaut | Description |
|-------|------|--------|-------------|
| `id` | string | — | |
| `label`, `description` | texte localisé | | |
| `required` | bool | `false` | Toujours installé, non décochable. |
| `default` | bool | `true` | Coché par défaut. |
| `files` | globs | — | Fichiers du payload concernés. |

Sans `components`, tout le payload est installé. Avec des composants, un fichier qu'aucun motif ne désigne est
toujours installé.

Syntaxe des motifs (`files`, `files.mutable`, `files.exclude`) : chemins relatifs avec `/`, insensibles à la casse ;
`*` = n'importe quels caractères sauf `/`, `**` = n'importe quels caractères y compris `/` (`**/*.dll` désigne aussi
`a.dll` à la racine), `?` = un caractère.

## 8. `options` — réglages d'installation

Chaque app déclare ses propres options. Le moteur les présente :
- en **pages** dans l'interface CyUI (regroupées par `page`) ;
- en **questions** dans la console avec `cyinstall install --interactive` ;
- ou les lit depuis un **fichier JSON** (`--options fichier.json`), complété par les valeurs par défaut.

Les valeurs choisies sont validées, enregistrées dans le reçu, réutilisées par *repair* et *update*
(aucune question n'est reposée), modifiables via *modify*, et transmises à l'app.

### Champs communs

| Champ | Type | Défaut | Description |
|-------|------|--------|-------------|
| `id` | string `[a-z0-9_]` | — | Clé dans le JSON des réponses. |
| `type` | voir ci-dessous | — | |
| `label`, `description` | texte localisé | | `description` : aide affichée sous le champ. |
| `default` | selon le type | — | **Obligatoire** : garantit le mode silencieux. Accepte les variables. |
| `page` | id de page | `general` | |
| `required` | bool | `false` | Valeur non vide exigée. |
| `when` | condition | toujours | N'affiche l'option que si la condition est vraie. |
| `modifiable` | bool | `true` | Peut être changée après installation via *modify*. |

### Types

| `type` | Valeur JSON | Champs spécifiques |
|--------|-------------|--------------------|
| `bool` | `true` / `false` | |
| `string` | string | `pattern` (regex), `min_length`, `max_length`, `placeholder` |
| `int` | entier | `min`, `max`, `step` |
| `number` | nombre | `min`, `max`, `step` |
| `choice` | string | `choices: [{ value, label }]`, `display: "radio" \| "dropdown"` |
| `multi_choice` | tableau de strings | `choices`, `min_selected`, `max_selected` |
| `path` | string | `path_kind: "directory" \| "file"`, `must_exist`, `create` (crée le dossier à l'installation) |
| `text` | string | Texte multiligne. `max_length` |

### Conditions (`when`)

```json
{ "option": "server_enabled", "equals": true }
{ "option": "mode", "in": ["server", "hybrid"] }
{ "all": [ {...}, {...} ] }
{ "any": [ {...}, {...} ] }
{ "not": {...} }
```

Une option masquée par sa condition prend sa valeur par défaut.

### Pages (`option_pages`)

| Champ | Description |
|-------|-------------|
| `id` | Référencé par `options[].page`. |
| `title`, `description` | Texte localisé. |
| `collapsed` | Page « avancée » repliée par défaut (et ignorée par `--interactive` sauf `--all-options`). |

L'ordre des pages et des options est celui du manifeste.

### Fichier de réponses

```json
{
  "schema_version": 1,
  "app_id": "mrmybal.monapp",
  "options": {
    "start_with_windows": true,
    "projects_dir": "D:/Projets/MonApp",
    "server_port": 9000,
    "theme": "dark"
  },
  "components": ["core", "examples"]
}
```

`cyinstall options --export-defaults` produit ce fichier rempli avec les valeurs par défaut, `--show` celui d'une
installation. Une option inconnue est une erreur (faute de frappe probable), une option absente prend sa valeur par
défaut. Une clé de premier niveau inconnue est refusée aussi. `components`, s'il est présent, est la sélection de
composants (`--components` sur la ligne de commande l'emporte). Schéma : `schema/options.schema.json`
(`"$schema"` est accepté pour les éditeurs).

### Options standard

Certaines options sont **fournies par le moteur** et n'ont pas besoin d'être déclarées : elles apparaissent
dès qu'un élément du manifeste y fait référence (`"option": "desktop_shortcut"`).

| id | Type | Défaut | Utilisée par |
|----|------|--------|--------------|
| `desktop_shortcut` | bool | `true` | raccourci `desktop` |
| `add_to_path` | bool | `false` | `integration.path_env` |
| `associate_files` | bool | `true` | `integration.file_associations` |

Une app peut les redéclarer pour changer libellé ou valeur par défaut.

## 9. `prerequisites`

Référence des entrées du catalogue ou en définit de nouvelles. Format complet dans [06](06-prerequisites.md).

| Champ | Description |
|-------|-------------|
| `id` | Entrée du catalogue (`vcredist-2015-2022`, `dotnet-desktop-runtime`, `git`, …) ou id d'une définition locale. |
| `min_version` | Version minimale acceptée. |
| `arch` | `x64`, `x86`, `arm64` (pour les runtimes). |
| `required` | `true` par défaut. `false` : l'utilisateur peut l'ignorer. |
| `reason` | Texte localisé affiché pour expliquer le besoin. |
| `when` | Condition sur les options (ex. Git seulement si l'option « synchronisation » est cochée). |
| `definition` | Définition complète inline, si l'id n'est pas dans le catalogue. |

## 10. `integration`

Tout ce qui est créé ici est **enregistré dans le reçu** et retiré à la désinstallation.

| Élément | Champs | Windows |
|---------|--------|---------|
| `shortcuts[]` | `location` (`start_menu`, `desktop`, `startup`), `name`, `target`, `args`, `icon`, `working_dir`, `option`, `when` | `.lnk` dans le dossier correspondant au scope |
| `file_associations[]` | `extension`, `prog_id`, `description`, `icon`, `command`, `option` (défaut `associate_files`) | `HKCU\Software\Classes` (ou HKLM en `machine`) |
| `url_protocols[]` | `scheme`, `command`, `when` | `HKCU\Software\Classes\<scheme>` |
| `path_env` | `dirs[]`, `option` (défaut `add_to_path`) — un objet ou un tableau d'objets | variable `Path` de l'utilisateur (ou système) |
| `registry[]` | `key` (relatif à HKCU/HKLM selon le scope, doit commencer par `Software/`), `values` (string/int), `when` | Clé supprimée à la désinstallation si CyInstaller l'a créée, sinon seulement ses valeurs |

Précisions :
- **Associations** : le moteur crée la ProgID, l'ajoute à `OpenWithProgids` de l'extension, et ne devient
  l'application par défaut que si l'extension n'en a pas déjà une.
- **Protocoles URL** : un schéma déjà enregistré par une autre application n'est jamais repris (avertissement) ;
  `http`, `https`, `file`, `ftp`, `mailto` et `ms-settings` sont refusés.

`option` est un raccourci pour `"when": { "option": "<id>", "equals": true }`.

L'entrée **Ajout/Suppression de programmes** est toujours créée par le moteur ([05 §9](05-installer.md#9-intégration-windows)) :
elle n'a pas à être déclarée.

## 11. `processes`

| Champ | Défaut | Description |
|-------|--------|-------------|
| `close_strategy` | `ask` | `ask` : demande à l'utilisateur ; `graceful` : demande la fermeture puis échoue ; `force` : ferme puis termine. |
| `graceful_timeout_s` | `10` | Délai après la demande de fermeture. |
| `extra_names` | `[]` | Processus hors du dossier d'installation à fermer aussi. |

Par défaut, le moteur détecte **tous les processus dont l'exécutable est dans le dossier d'installation**,
plus ceux qui verrouillent un fichier à remplacer (Restart Manager).

## 12. `hooks` et `legacy`

### `hooks`

Points d'accroche où le moteur exécute un programme fourni par l'app.

| Hook | Moment | Dossier de travail |
|------|--------|--------------------|
| `pre_install` | avant la copie des fichiers (nouvelle installation) | dossier temporaire d'extraction (pour ce hook, `{install_dir}` désigne ce dossier : `{install_dir}/_hooks/…` y trouve les scripts du paquet) |
| `post_install` | après installation et intégrations | `{install_dir}` |
| `pre_update` | avant le remplacement des fichiers | `{install_dir}` (ancienne version) |
| `post_update` | après mise à jour | `{install_dir}` (nouvelle version) |
| `post_repair` | après réparation | `{install_dir}` |
| `post_modify` | après changement d'options | `{install_dir}` |
| `pre_uninstall` | avant suppression | `{install_dir}` |
| `post_uninstall` | après suppression (copie du hook en dossier temporaire) | `{temp}` |

| Champ | Défaut | Description |
|-------|--------|-------------|
| `run` | — | `.exe`, `.cmd`/`.bat` ou `.ps1` (lancé avec `powershell -NoProfile -ExecutionPolicy Bypass -File`). |
| `args` | `[]` | Arguments (variables acceptées). |
| `timeout_s` | `60` | Au-delà, le hook est tué et considéré en échec. |
| `on_failure` | `rollback` | `rollback` : annule l'opération ; `warn` : continue avec un avertissement ; `ignore`. |
| `elevated` | `false` | Demande l'élévation pour ce hook seulement. |
| `hidden` | `true` | Pas de fenêtre console. |

Variables d'environnement passées au hook :

| Variable | Exemple |
|----------|---------|
| `CYI_OPERATION` | `install`, `update`, `repair`, `modify`, `uninstall` |
| `CYI_APP_ID`, `CYI_VERSION`, `CYI_PREVIOUS_VERSION` | `mrmybal.monapp`, `1.4.0`, `1.3.2` |
| `CYI_INSTALL_DIR`, `CYI_CONFIG_DIR`, `CYI_DATA_DIR`, `CYI_CACHE_DIR`, `CYI_LOGS_DIR` | chemins résolus |
| `CYI_OPTIONS_FILE` | chemin d'un JSON contenant les options et composants choisis |
| `CYI_SCOPE` | `user` / `machine` |
| `CYI_UI` | `gui`, `console`, `silent` (un hook ne doit jamais attendre de saisie en `silent`) |
| `CYI_CLEAN` | `1` si désinstallation clean |

La sortie standard et d'erreur du hook est écrite dans le journal de l'opération.

### `legacy` — nettoyage des anciennes installations

Le moteur fournit le **mécanisme** ; **chaque app le remplit** pour ses propres anciens installeurs.
Exécuté lors d'une installation (ou d'une mise à jour) si l'un des critères de `detect` est vrai,
**avant** la copie des fichiers. En mode interactif, l'utilisateur voit la liste des actions et confirme.

`detect[]` (un seul suffit) :

| `type` | Champs |
|--------|--------|
| `registry_key` | `key` |
| `registry_value` | `key`, `name`, `equals` (optionnel) |
| `path` | `path` (fichier ou dossier existant) |

`actions[]` (exécutées dans l'ordre) :

| `type` | Champs | Description |
|--------|--------|-------------|
| `run_uninstaller` | `from_registry` (clé Uninstall) ou `path`, `args`, `timeout_s` | Lance l'ancien désinstalleur (`QuietUninstallString` ou `UninstallString`). |
| `migrate` | `from`, `to`, `mode` (`move_if_target_empty`, `merge_keep_target`, `merge_overwrite`) | Récupère l'ancienne config/données. |
| `delete_path` | `path` | Soumis aux règles de suppression sûres ([09 §5](09-security.md#5-règles-de-suppression-sûres)). |
| `delete_registry` | `key` | |
| `delete_shortcut` | `path` | |
| `hook` | `run`, `args`, `timeout_s`, `elevated` | Script fourni par l'app pour tout le reste. |

Chaque action a `on_failure` (`warn` par défaut, ou `abort`).

## 13. `update` et `signing`

| Champ | Défaut | Description |
|-------|--------|-------------|
| `update.channels` | `["stable"]` | Canaux proposés. |
| `update.default_channel` | `stable` | |
| `update.check_interval_hours` | `24` | Intervalle minimal entre deux vérifications automatiques (`check --auto`). |
| `update.auto_download` | `true` | Télécharger en arrière-plan quand une mise à jour est disponible. |
| `update.confirm_startup` | `false` | Après une mise à jour, l'app doit appeler `confirm` ; sinon un retour arrière est proposé ([08 §3](08-updater.md#retour-arrière)). |
| `update.confirm_attempts` | `3` | Lancements sans confirmation avant de proposer le retour arrière (1 à 20). |
| `signing.publisher_key` | — | Clé publique ed25519 qui doit avoir signé chaque `update.json` ([09](09-security.md)). |
| `signing.authenticode_publisher` | absent | *(prévu)* Nom du signataire Authenticode attendu sur le moteur et les exe de l'app. Absent tant qu'il n'y a pas de certificat ([09 §4](09-security.md#4-signature-de-code-authenticode--prévue-pas-encore-disponible)). |

## 14. Manifeste minimal

```json
{
  "schema_version": 1,
  "app": { "id": "mrmybal.petitoutil", "name": "PetitOutil", "publisher": "CyberAlien" },
  "source": { "github": "MrMybal/PetitOutil" },
  "platforms": { "windows": { "main_executable": "PetitOutil.exe" } },
  "integration": {
    "shortcuts": [ { "location": "start_menu", "name": "{app.name}", "target": "{install_dir}/PetitOutil.exe" } ]
  },
  "signing": { "publisher_key": "ed25519:..." }
}
```

Résultat : installation par utilisateur dans `%LOCALAPPDATA%\Programs\PetitOutil`, raccourci menu Démarrer,
entrée Ajout/Suppression de programmes, dossiers config/data/cache/logs par défaut, mises à jour sur le canal stable.

## Formats Linux .run et .deb

La section facultative `linux_packages` choisit les sorties natives Linux. Le défaut reste `.run` ; `deb.enabled` ajoute un paquet Debian qui conserve la gestion des fichiers par dpkg. Les mises à jour CyInstaller utilisent les assets GitHub signés, sans dépôt APT obligatoire. `deb.apt` permet de configurer facultativement une source APT et sa clé publique OpenPGP. Voir le [guide complet](../Documentation/Documentation.html#/fr/publishing/linux-packages) et le [schéma actuel](../schema/cyinstaller.schema.json).
