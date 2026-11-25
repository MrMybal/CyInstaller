# 06 — Prérequis

Un prérequis est un logiciel externe dont l'app a besoin : runtime C++, .NET, Git, Python, WebView2…
Le moteur sait **détecter** s'il est présent, **télécharger** son installeur officiel, le **vérifier**
et l'**installer**, en le proposant à l'utilisateur. Il ne **désinstalle jamais** un prérequis.

## 1. Catalogue intégré

Le moteur embarque `catalog/prerequisites.json` (compilé dans l'exe). Une app y fait simplement référence par son `id`
([03 §9](03-manifest.md#9-prerequisites)). Toutes les sources ci-dessous ont été téléchargées et vérifiées
pour de vrai le 2026-11-24 (`cyinstall prereq download`).

| id | Logiciel | Détection | Source | Vérification |
|----|----------|-----------|--------|--------------|
| `vcredist-2015-2022` | Visual C++ Redistributable 2015-2022 (`arch` x64, x86, arm64) | registre `HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\<arch>` → `Version` (vues 64 et 32 bits) | `https://aka.ms/vs/17/release/vc_redist.<arch>.exe` | signataire « Microsoft Corporation » |
| `dotnet-runtime` | .NET Runtime (`min_version` 8.0, 9.0…) | noms sous `HKLM\SOFTWARE\dotnet\Setup\InstalledVersions\<arch>\sharedfx\Microsoft.NETCore.App`, **même version majeure** | `releases.json` officiel du canal | SHA-512 publié + signataire « .NET » ou « Microsoft Corporation » |
| `dotnet-desktop-runtime` | .NET Desktop Runtime (WinForms/WPF) | idem, `Microsoft.WindowsDesktop.App` | idem | idem |
| `aspnetcore-runtime` | ASP.NET Core Runtime | idem, `Microsoft.AspNetCore.App` | idem | idem |
| `webview2` | Edge WebView2 Runtime | `EdgeUpdate\Clients\{F3017226-…}` → `pv` (HKLM, vues 64/32, puis HKCU) ; `0.0.0.0` = absent | bootstrapper Evergreen (`go.microsoft.com/fwlink/p/?LinkId=2124703`) | « Microsoft Corporation » |
| `git` | Git for Windows | registre `HKLM\SOFTWARE\GitForWindows` → `CurrentVersion`, puis `git --version` | dernière release GitHub `git-for-windows/git` | SHA-256 publié par GitHub (`digest`) + « Johannes Schindelin » |
| `python` | Python 3.12 (installation par utilisateur) | `py -3 --version`, puis `python --version` | python.org, version épinglée (3.12.8) | « Python Software Foundation » |
| `directx-june2010` | DirectX End-User Runtime (DLL d3dx) | fichier `{system}/d3dx9_43.dll` | `dxwebsetup.exe` Microsoft | « Microsoft Corporation » |

**Linux** : les prérequis viennent du gestionnaire de paquets de la distribution (source `system_package`, §2). Un même
`id` peut avoir une définition par système (`git`, `python`, `dotnet-runtime`, `aspnetcore-runtime`) : le moteur prend
celle de son système. Noms vérifiés sur Ubuntu 24.04 (`apt-cache policy`) ; ceux de dnf, zypper et pacman suivent les
noms usuels de Fedora, openSUSE et Arch.

| id | Logiciel | apt | dnf | zypper | pacman |
|----|----------|-----|-----|--------|--------|
| `git` | Git (détection `git --version`, puis paquet) | `git` | `git` | `git` | `git` |
| `python` | Python 3 (détection `python3 --version`) | `python3` | `python3` | `python3` | `python` |
| `dotnet-runtime` | .NET Runtime (`min_version` 8.0…) | `dotnet-runtime-<canal>` | `dotnet-runtime-<canal>` | — | `dotnet-runtime` |
| `aspnetcore-runtime` | ASP.NET Core Runtime | `aspnetcore-runtime-<canal>` | `aspnetcore-runtime-<canal>` | — | `aspnet-runtime` |
| `gtk3` | GTK 3 | `libgtk-3-0t64` ou `libgtk-3-0` | `gtk3` | `libgtk-3-0` | `gtk3` |
| `webkit2gtk-4.1` | WebKitGTK 4.1 (applications Tauri…) | `libwebkit2gtk-4.1-0` | `webkit2gtk4.1` | `libwebkit2gtk-4_1-0` | `webkit2gtk-4.1` |
| `fuse2` | FUSE 2 (AppImage) | `libfuse2t64` ou `libfuse2` | `fuse-libs` | `libfuse2` | `fuse2` |
| `vulkan-loader` | Chargeur Vulkan | `libvulkan1` | `vulkan-loader` | `libvulkan1` | `vulkan-icd-loader` |

Le catalogue est **versionné avec le moteur** : une nouvelle entrée ou une URL corrigée arrive avec une nouvelle version
du moteur. Un test unitaire vérifie que toutes les entrées sont valides.

> Constat lors de la vérification réelle : les installeurs .NET récents sont signés par « .NET » et non plus par
> « Microsoft Corporation ». D'où la possibilité de donner **plusieurs signataires acceptés**.

## 2. Format d'une définition

Une définition locale (dans le manifeste de l'app, champ `definition`) a le même format qu'une entrée du catalogue.

```json
{
  "id": "git",
  "name": "Git for Windows",
  "homepage": "https://gitforwindows.org",
  "platforms": ["win-x64", "win-arm64"],
  "detect": [
    { "type": "registry", "key": "HKLM/SOFTWARE/GitForWindows", "value": "CurrentVersion" },
    { "type": "command", "command": "git", "args": ["--version"], "version_regex": "git version (\\d+\\.\\d+\\.\\d+)" }
  ],
  "source": { "type": "github_release", "repo": "git-for-windows/git", "asset_regex": "^Git-[\\d.]+-64-bit\\.exe$" },
  "verify": { "sha256_from_source": true, "authenticode_publisher": "Johannes Schindelin" },
  "install": {
    "args_silent": ["/VERYSILENT", "/NORESTART", "/NOCANCEL", "/SP-", "/SUPPRESSMSGBOXES"],
    "requires_admin": true,
    "timeout_s": 900
  },
  "fallback": { "winget_id": "Git.Git", "manual_url": "https://gitforwindows.org" }
}
```

Variables utilisables : `{arch}`, `{channel}` (« 8.0 » pour `min_version` 8.0.11), `{version}` (`min_version`),
`{system}` (System32), `{windows}`, `{programfiles}`, `{localappdata}`, `{temp}`. Une accolade littérale s'écrit
`{{` ou `}}` (ex. GUID de WebView2).

### `detect[]` — détection

Les règles sont essayées dans l'ordre ; la première qui trouve le logiciel donne la version.

| `type` | Champs | Résultat |
|--------|--------|----------|
| `registry` | `key`, `value` (optionnel), `view` (`64`, `32`, `both`), `ignore_versions` | Sans `value` : présent si la clé a du contenu. Avec `value` : version = valeur (chaîne ou DWORD, `v` initial retiré). |
| `registry_names` | `key`, `view`, `same_major` | Version = plus haut nom de **valeur ou de sous-clé** sous la clé. Avec `same_major`, seuls les noms de la version majeure de `min_version` comptent (un .NET 9 ne fait pas tourner une app .NET 8). |
| `file` | `path` | Présent si le fichier existe ; version = ressource de version de l'exe/dll. |
| `command` | `command`, `args`, `version_regex` | Lance la commande trouvée via le `PATH` (délai 10 s) et extrait la version (1er groupe). |
| `uninstall_entry` | `display_name_regex` | Cherche dans les entrées Ajout/Suppression (HKLM puis HKCU, vues 64/32) ; version = `DisplayVersion`. |
| `package` | `packages` (optionnel) : `{ "apt": "nom" \| ["nom", …], "dnf": …, "zypper": …, "pacman": … }` | Linux : paquet installé selon le gestionnaire du système (`dpkg-query`, `rpm`, `pacman -Q`) ; le premier trouvé compte, `a\|b` donne des alternatives. Version = partie amont (`1:2.43.0-1ubuntu7` → `2.43.0`). Sans `packages` : ceux de la source `system_package`. |

État : `present`, `missing` ou `too_old` (version trouvée < `min_version`). Comparaison numérique segment par segment,
les segments manquants valant 0 (`14.40.33810` ≥ `14.40`). Une version inconnue (`""`) est considérée suffisante.

### `source` — téléchargement

| `type` | Champs | Description |
|--------|--------|-------------|
| `url` | `url`, `file_name` (optionnel) | URL fixe ; les redirections sont suivies. |
| `url_by_arch` | `urls: { "x64": "...", "arm64": "..." }` | Idem par architecture. |
| `github_release` | `repo`, `asset_regex`, `tag` (optionnel, sinon latest) | Asset de la release ; fournit le SHA-256 publié par GitHub (`digest`). |
| `dotnet_release_metadata` | `product` (`runtime`, `windowsdesktop`, `aspnetcore-runtime`), `channel` | Lit `builds.dotnet.microsoft.com/dotnet/release-metadata/<canal>/releases.json` : URL et SHA-512 de la dernière version du canal. |
| `system_package` | `packages: { "apt": ["…"], "dnf": …, "zypper": …, "pacman": … }` (variables admises : `{channel}`) | Linux : rien à télécharger, le gestionnaire de paquets du système installe (`apt-get install -y`, `dnf install -y`, `zypper --non-interactive install`, `pacman -S --noconfirm --needed`), en root. `"a\|b"` : la première alternative que la distribution propose (`libgtk-3-0t64\|libgtk-3-0`). Pas de `verify` : les dépôts signés de la distribution sont vérifiés par le gestionnaire. apt relit ses listes (`apt-get update`) et réessaie une fois si l'installation échoue. Gestionnaire détecté dans cet ordre : apt, dnf, zypper, pacman. |

Les installeurs vont dans `{cyi_state}\cache\prereqs\<id>\`. Tout hôte HTTPS est accepté (la vérification qui suit est
obligatoire). Une URL `file:///` n'est acceptée qu'en bac à sable (tests).

### `verify` — vérification avant exécution

Au moins une méthode est **obligatoire** (validation du manifeste) : le moteur n'exécute jamais un installeur non vérifié.
Seule exception : `system_package`, où le gestionnaire de paquets vérifie lui-même les paquets de dépôts signés.
Toutes les méthodes déclarées et disponibles doivent réussir.

| Champ | Description |
|-------|-------------|
| `sha256` | Hash attendu. Adapté aux URLs épinglées sur une version précise. |
| `sha256_from_source` | Le SHA-256 fourni par la source (`github_release`). |
| `sha512_from_source` | Le SHA-512 fourni par la source (`dotnet_release_metadata`). |
| `authenticode_publisher` | Nom ou **liste de noms** acceptés. Signature Authenticode intégrée valide (`WinVerifyTrust`, chaîne vérifiée, sans contrôle de révocation en ligne) **et** signataire parmi ces noms. Adapté aux URLs « toujours la dernière version » comme `aka.ms/vs/17/release/vc_redist.x64.exe`. |

Si un hash « de la source » est déclaré mais que la source n'en fournit pas, l'installeur n'est accepté que si une
autre méthode a réussi (avertissement dans le journal).

### `install` — exécution

| Champ | Défaut | Description |
|-------|--------|-------------|
| `args_silent` | `[]` | Arguments en mode silencieux. |
| `args_interactive` | `[]` | Arguments en mode interactif (console), si différents. |
| `requires_admin` | `true` | Installé par le processus élevé (§4). |
| `success_codes` | `[0]` | Codes considérés comme réussis. |
| `already_installed_codes` | `[]` | Codes « déjà présent » (ex. `1638` pour les redistribuables). Réussis. |
| `reboot_codes` | `[3010, 1641]` | Réussi, mais redémarrage nécessaire. |
| `timeout_s` | `600` | Au-delà, l'installeur et ses processus enfants sont arrêtés. |
| `msi` | `false` | `msiexec /i <fichier>` (automatique pour un `.msi`). Les `.cmd`/`.bat` passent par `cmd.exe`. |
| `reboot_before_continue` | `false` | Voir §5. |

### `fallback`

| Champ | Description |
|-------|-------------|
| `winget_id` | Si le téléchargement ou la vérification échoue et que `winget` est présent : `winget install --id <id> --exact --silent --accept-package-agreements --accept-source-agreements`. Seulement avec l'accord de l'utilisateur (question en console) ou `--install-prereqs` / `--yes`. |
| `manual_url` | Page indiquée dans le journal en dernier recours. |

## 3. Déroulé

```
1. Évaluer          pour chaque prérequis (filtré par `when` et par plateforme) : détecter → état
2. Afficher         ok / missing / too old (version trouvée)
3. Choisir          obligatoires : --install-prereqs, --yes ou question → sinon échec PREREQ_MISSING (code 8)
                    facultatifs : --install-optional-prereqs ou question (« reason » affichée) → sinon ignorés
4. Télécharger      → vérifier (verify) ; échec → winget (si autorisé) → sinon prérequis non installé
5. Installer        sans droits admin : directement ; avec : un seul plan élevé pour tous (§4)
6. Re-détecter      seule preuve que l'installation a marché ; un obligatoire encore absent → code 8
7. Redémarrage      si un code « reboot » est apparu : §5
```

Les prérequis sont évalués par `install` (avant la copie des fichiers), `update` (manifeste de la nouvelle version),
`modify` (les nouvelles options peuvent en activer), `repair` (réinstalle ceux qui manquent) et `verify`
(un obligatoire absent est un problème, code 13). Ils sont installés **hors transaction** : un échec plus tard dans
l'installation de l'app ne les désinstalle pas.

Le reçu garde `prerequisites[]` : `{ id, found_version, state, installed_by_cyinstaller }`.

Commandes dédiées :

```powershell
cyinstall prereq check    --app <id> | --manifest <f> [--set k=v]   # code 8 si un obligatoire manque
cyinstall prereq install  --app <id> | --manifest <f> [--optional]
cyinstall prereq download --app <id> | --manifest <f> [--all]       # télécharge et vérifie, n'exécute rien
```

## 4. Élévation

L'app est installée **sans droits admin** (scope `user`), mais la plupart des runtimes exigent l'élévation.

- Les prérequis `requires_admin` sont regroupés en **une seule** demande UAC.
- Le moteur écrit un plan (fichiers **déjà téléchargés et vérifiés**, leur SHA-256, arguments, codes) et lance une copie
  de lui-même élevée : `cyinstall.exe prereq-elevated --plan <plan.json> --result <result.json>`.
- Le processus élevé **revérifie le SHA-256** de chaque fichier juste avant de l'exécuter, n'exécute rien d'autre, écrit
  le résultat et se termine.
- UAC refusé : prérequis obligatoires → code `9` (`ELEVATION_DENIED`) ; facultatifs → avertissement et poursuite.
- **Linux** : la demande passe par `pkexec`. Le plan ne contient que des **noms de paquets** et le gestionnaire du
  système ; le processus root refuse un gestionnaire qui n'est pas celui du système et tout nom qui pourrait passer pour
  une option (lettres, chiffres et `. + _ : @ -`, sans `-` au début), puis appelle le gestionnaire, qui vérifie les
  paquets. Un processus déjà root (setup lancé avec `sudo`, copie élevée) installe directement.
- Tests : en bac à sable, `CYI_TEST_NO_ELEVATION=1` exécute le même plan **sans** UAC, pour tester ce chemin
  automatiquement. La variable est ignorée hors bac à sable.

## 5. Redémarrage

- Un code « reboot » (3010, 1641) : l'installation de l'app continue ; le résultat a `"reboot_required": true` et le code
  de retour est `101` (`SUCCESS_REBOOT_REQUIRED`).
- `"reboot_before_continue": true` : l'installation de l'app s'arrête après les prérequis avec le code `101`, et elle
  **reprend d'elle-même à la prochaine connexion** (`"resumes_after_restart": true`) :
  - le programme lancé s'inscrit dans `RunOnce` (HKCU, ou HKLM pour une installation `machine`, valeur
    `CyInstaller <app.id>`) ; Windows efface la valeur avant de la lancer. Une commande de plus de 259 caractères
    (limite de `RunOnce`) passe par un script `{cyi_state}/resume/<nom>.cmd` qui s'efface lui-même ;
  - console : la même commande, avec `--after-restart` ; setup (assistant) : le même setup avec
    `--resume-install <réponses.json>` (dossier, options, composants donnés), qui passe directement à la
    progression ; setup silencieux : les mêmes arguments avec `--after-restart` ;
  - Linux : une entrée `~/.config/autostart` (ou `/etc/xdg/autostart`) qui lance un script et s'efface ;
  - la reprise ne s'inscrit qu'une fois : si la copie relancée demande encore un redémarrage, le message demande de
    relancer l'installation à la main (pas de boucle). Une installation faite à la main entre-temps retire
    l'entrée. Un programme lancé depuis le dossier temporaire (qui peut disparaître) ne s'inscrit pas.

## 6. Mises à jour et prérequis

À chaque `update`, le manifeste de la nouvelle version est évalué : un prérequis nouveau ou une `min_version`
plus élevée est traité avant le remplacement des fichiers. Une mise à jour silencieuse lancée par l'app échoue avec le
code `8` si un prérequis obligatoire manque, sauf avec `--install-prereqs`. Les prérequis présents dans l'ancienne
version et retirés de la nouvelle ne sont pas désinstallés.
