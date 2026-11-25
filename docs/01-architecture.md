# 01 — Architecture

## 1. Vue d'ensemble

```
                    ┌───────────────────────────────────────────┐
                    │              GitHub (repo public)         │
                    │  .cyinstaller/cyinstaller.json            │
                    │  Releases : payload.zip, setup.exe,       │
                    │             update.json (+ .sig)          │
                    └───────────────▲───────────────┬───────────┘
                         publication│               │téléchargement
                     (workflow CI)  │               │(HTTPS)
                                    │               ▼
┌──────────────┐  appelle   ┌───────────────────────────────────────────┐
│  App (tout   │──────────▶│  cyinstall.exe       (CLI, console)       │
│  langage)    │  JSON      │  cyinstall-ui.exe    (interface CyUI)     │
└──────────────┘◀──────────│        └── libcyinstall (moteur C++)      │
┌──────────────┐            └───────────────────────┬───────────────────┘
│   CyHub      │──────────▶   (même contrat CLI)    │ lit / écrit
└──────────────┘                                    ▼
                    ┌───────────────────────────────────────────┐
                    │ Système : dossier d'install, raccourcis,  │
                    │ registre, état local CyInstaller          │
                    └───────────────────────────────────────────┘
```

## 2. Composants

| Composant | Type | Rôle |
|-----------|------|------|
| `libcyinstall` | bibliothèque statique C++ | Toute la logique : manifeste, téléchargement, vérification, archive, opérations, prérequis, mises à jour, intégration système. **Aucune dépendance à l'interface.** |
| `cyinstall.exe` | exécutable console | CLI complète, mode interactif dans la console, mode silencieux, sortie JSON. |
| `cyinstall-ui.exe` | exécutable graphique (sous-système Windows) | Assistant d'installation, écran de maintenance (modifier / réparer / désinstaller), fenêtre de mise à jour. Accepte les mêmes commandes que la CLI. |
| `*-setup.exe` | `cyinstall-ui.exe` + ressources embarquées | Setup distribué : contient le manifeste, et soit le payload (setup hors ligne), soit seulement la référence au repo (setup en ligne). Produit par `cyinstall pack`. |

### Contenu d'un setup

**Linux** : un setup (`.run`) est une copie de `cyinstall` suivie d'un zip (`setup.json`, `cyinstaller.json`, paquet,
`engine/cyinstall` propre, `license.txt`) et de 16 octets de fin (taille du zip, puis `CYISETUP`). Lancé sans commande,
`cyinstall` voit qu'il est un setup : il installe l'application (questions dans le terminal, ou `--silent` pour les
valeurs par défaut), met à jour une autre version installée (une version plus ancienne seulement avec
`--allow-downgrade`), ou répond `ALREADY_INSTALLED` (18) pour la même version. Le setup en ligne installe depuis les
releases. Les autres options (`--dir`, `--set`, `--scope`, `--json`…) sont transmises à la commande exécutée.

**Windows** :
Un setup est une copie de `cyinstall-ui.exe` à laquelle `cyinstall pack` ajoute des ressources Windows (`RCDATA`),
avant toute signature Authenticode :

| Ressource | Contenu |
|-----------|---------|
| `CYI_SETUP` | JSON : id, nom, version, `online`, repo, canal, nom et SHA-256 du payload |
| `CYI_MANIFEST` | `cyinstaller.json` |
| `CYI_PAYLOAD` | le paquet (setup hors ligne seulement ; son SHA-256 est revérifié à l'extraction) |
| `CYI_ENGINE_CLI`, `CYI_ENGINE_UI` | `cyinstall.exe` et un `cyinstall-ui.exe` **sans** ressources : ce sont eux qui sont copiés dans `_cyinstall\`, pas le setup avec son paquet |
| `CYI_LICENSE` | texte de la licence (`app.license`) |
| icône 1 | l'icône de l'app (`app.icon`, fichier `.ico`) remplace celle de CyInstaller |

Au lancement, le setup extrait ces fichiers dans `%TEMP%\cyinstall-setup-<aléa>\` (supprimé en sortie), puis :
- l'app n'est pas installée → assistant d'installation ;
- elle est installée → écran de maintenance, avec « Mise à jour » si le setup contient une version plus récente
  (mise à jour **sans réseau** depuis le paquet du setup, même mécanisme que `update`, avec retour arrière possible) ;
- `--silent` → installation sans fenêtre (`--dir`, `--options`, `--set`, `--install-prereqs`, `--log`).

### `cyinstall-ui.exe`

Interface Win32 + DirectX 11 (repli logiciel WARP sans carte graphique) sous Windows (`host_win32.cpp`), SDL3 et son
moteur de rendu (OpenGL, ou logiciel) sous Linux (`host_sdl3.cpp`), + Dear ImGui + **CyUI** (thème `mid-grey`,
densité `comfortable`, français/anglais selon la langue de Windows, `--lang` pour forcer). Les opérations du moteur
tournent dans un thread ; leurs questions (`Prompt`) s'affichent en fenêtre modale. Commandes :

```powershell
cyinstall-ui.exe install --manifest <f> --payload <zip> --version <x.y.z> | --repo <o/r> --manifest <f>
cyinstall-ui.exe maintenance --app <id>        # Modifier / Réparer / Désinstaller
cyinstall-ui.exe uninstall --app <id>
cyinstall-ui.exe update ui --app <id> [--wait-pid <pid>] [--relaunch] [--relaunch-args "..."] [--mandatory-blocks]
```

Lancé depuis `_cyinstall\` pour une maintenance ou une mise à jour, il se relocalise dans `%TEMP%` (05 §11).
`--capture-dir <dossier>` parcourt seul toutes les pages en enregistrant une capture PNG de chacune (tests).

### Pourquoi deux exécutables ?

Sous Windows, un exe est soit *console*, soit *graphique* :
- un exe console lancé par double-clic ouvre une fenêtre noire ;
- un exe graphique lancé depuis un terminal rend la main immédiatement et n'écrit pas proprement dans la console.

On a donc `cyinstall.exe` pour les scripts, la console et les appels depuis les apps, et `cyinstall-ui.exe` pour
l'utilisateur. Les deux sont de minces façades sur `libcyinstall` et partagent exactement les mêmes commandes.

### La copie embarquée dans chaque app

Chaque app installée contient sa propre copie du moteur :

```
<install_dir>\
  MonApp.exe
  ...
  _cyinstall\
    cyinstall.exe
    cyinstall-ui.exe
    cyinstaller.json      ← manifeste de la version installée
    app-install.json      ← informations destinées à l'app (options, chemins, canal)
```

L'app trouve toujours son updater au même endroit : `<dossier de l'exe>\_cyinstall\cyinstall.exe`.

## 3. Structure du code

```
CyInstaller/
├─ CMakeLists.txt
├─ cmake/                      modules CMake (options, dépendances, flags)
├─ src/
│  ├─ core/                    libcyinstall
│  │  ├─ include/cyi/          en-têtes publics (manifeste, opérations, événements, platform.hpp…)
│  │  └─ src/
│  │     ├─ *.cpp              code portable (liste CYI_CORE_PORTABLE du CMakeLists) : manifeste,
│  │     │                     options, update.json, SHA-256, ed25519, zip, transactions, reçus,
│  │     │                     prérequis, opérations… Aucun appel direct au système.
│  │     ├─ sys.hpp            primitives système privées : déplacement atomique, suppression sans
│  │     │                     suivre les liens, verrou, espace disque, aléa, droits d'un dossier
│  │     ├─ *_windows.cpp      implémentation Windows de sys.hpp, cyi/platform.hpp (dossiers, registre,
│  │     │                     raccourcis, processus, élévation, scripts, environnement),
│  │     │                     cyi/http.hpp (WinHTTP) et de l'empaquetage des setups (ressources PE)
│  │     └─ *_linux.cpp        dossiers XDG, raccourcis .desktop, registre émulé (registry.json), /proc et
│  │                           signaux, posix_spawn, pkexec, libcurl, setup .run
│  ├─ cli/                     cyinstall.exe
│  └─ ui/                      cyinstall-ui(.exe) : pages CyUI communes, host_win32.cpp (DirectX 11),
│                              host_sdl3.cpp (Linux)
├─ catalog/
│  └─ prerequisites.json       catalogue des prérequis courants
├─ schema/
│  ├─ cyinstaller.schema.json  schéma JSON du manifeste
│  ├─ update.schema.json       schéma de update.json (04)
│  └─ options.schema.json      schéma du fichier de réponses (03 §options)
├─ templates/                  modèles pour les repos d'apps (manifeste, workflow, CHANGELOG)
├─ .github/workflows/          build de CyInstaller + workflow réutilisable pour les apps
├─ tests/
└─ docs/
```

**Séparation portable / système.** Le code portable ne parle au système qu'à travers `sys.hpp`
(primitives privées) et `cyi/platform.hpp` / `cyi/http.hpp` (services publics). CMake compile une
implémentation par système (`CYI_CORE_SYSTEM`). Seules de petites différences triviales restent dans le
code portable sous `#ifdef _WIN32` (encodage des chemins, casse des noms de fichiers dans `text.cpp`).
`tools/check_portable.py` (test `portable`) vérifie qu'aucun fichier portable n'appelle Windows
directement. SHA-256 est implémenté dans le moteur, SHA-512 vient de Monocypher : plus de BCrypt.

### Interfaces principales du moteur

```cpp
namespace cyi {

// Tout ce qui dépend de l'OS passe par ici.
struct IPlatform {
    virtual KnownPaths      known_paths(Scope) = 0;           // {programs}, {appdata}, ...
    virtual void            create_shortcut(const Shortcut&) = 0;
    virtual void            register_uninstall_entry(const UninstallEntry&) = 0;
    virtual void            register_file_association(const FileAssoc&) = 0;
    virtual ProcessList     processes_using(const fs::path& dir) = 0;
    virtual CloseResult     close_processes(const ProcessList&, CloseStrategy) = 0;
    virtual ElevatedResult  run_elevated(const Command&) = 0;
    // ...
};

// Progression et journal : la CLI affiche du texte ou du JSON, l'UI met à jour ses widgets.
struct IEventSink {
    virtual void step(StepId, StepStatus) = 0;
    virtual void progress(StepId, uint64_t current, uint64_t total) = 0;
    virtual void log(LogLevel, std::string_view) = 0;
    virtual void result(const OperationResult&) = 0;
};

// Questions à l'utilisateur : console interactive, pages CyUI, ou réponses par défaut (silencieux).
struct IPrompt {
    virtual OptionValues ask_options(const OptionSchema&, const OptionValues& defaults) = 0;
    virtual bool         confirm(std::string_view question, bool default_answer) = 0;
    virtual Choice       choose(std::string_view question, std::span<const Choice>) = 0;
};

// Chaque opération (install, repair, update...) est une transaction annulable.
class Operation {
public:
    OperationResult run(Context&, CancellationToken);
};

}
```

La même opération tourne donc dans trois contextes : CLI interactive, CLI silencieuse (`--json`) et
interface CyUI. Seuls `IEventSink` et `IPrompt` changent.

## 4. Choix techniques

| Sujet | Choix | Raison |
|-------|-------|--------|
| Langage | **C++20** | CyUI est en C++ ; exe autonome ; même code pour les 3 OS. |
| Build | **CMake ≥ 3.24** + `FetchContent` | Intégration de CyUI et des dépendances sans gestionnaire de paquets. |
| Runtime C++ | **lié statiquement (`/MT`)** | L'installeur ne doit dépendre d'aucun runtime installé (pas de VC++ Redist requis pour lui-même). |
| HTTP | **WinHTTP** (Windows) ; libcurl de la distribution, chargée à l'exécution (Linux) | Fourni par l'OS, gère proxy système et HTTPS. Caché derrière `IHttpClient`. |
| JSON | **nlohmann/json** | Simple, en-tête unique. |
| Zip | **miniz** | Déjà utilisé par CyUI. |
| SHA-256 | **BCrypt** (Windows) ; implémentation portable plus tard | Fourni par l'OS. |
| Signature | **Monocypher** (ed25519) | Un seul fichier, portable, sans dépendance. |
| Arguments CLI | **CLI11** | Sous-commandes, aide générée. |
| Interface | **CyUI** (Dear ImGui) + DirectX 11 sous Windows, SDL3 (statique) sous Linux | Bibliothèque maison multiplateforme. Rendu Markdown du changelog déjà disponible (MD4C). |
| Tests | **doctest** | Léger. Tests d'intégration dans des dossiers temporaires. |
| Architecture | x64 en premier ; arm64 prévu dans les noms de fichiers | |

Tailles mesurées (Release, x64) : `cyinstall.exe` 2,2 Mo ; `cyinstall-ui.exe` 5,1 Mo. Un setup hors ligne pèse
environ 7,5 Mo + la taille du paquet.

## 5. Contrat de compatibilité

- `cyinstall info --json` renvoie `engine_version` (SemVer) et `protocol` (entier, commence à **1**).
- Le **protocole** couvre : commandes et options CLI, codes de retour, événements JSON, format des reçus.
- Une évolution compatible (nouvelle commande, nouveau champ) ne change pas le protocole.
- Une évolution incompatible incrémente le protocole. Un appelant (app, CyHub) qui exige un protocole
  plus récent que la copie locale télécharge le moteur récent depuis la release de l'app (voir [08](08-updater.md)).
- Les fichiers JSON portent tous un `schema_version`. Le moteur refuse un `schema_version` supérieur à celui qu'il connaît.
