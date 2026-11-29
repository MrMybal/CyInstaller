# 05 — Installeur

Ce document décrit le déroulé de chaque opération du moteur et l'état qu'il conserve sur la machine.
Les commandes correspondantes sont dans [07](07-cli.md).

## 1. Opérations

| Opération | Rôle |
|-----------|------|
| `install` | Première installation, ou passage d'une ancienne installation (legacy) à CyInstaller. |
| `update` | Passage à une version plus récente ([08](08-updater.md)). |
| `verify` | Compare le disque au reçu, sans rien modifier. |
| `repair` | Restaure fichiers, intégrations et prérequis à partir du reçu. |
| `modify` | Change les options et composants d'une installation existante. |
| `uninstall` | Désinstallation standard ou *clean*. |
| `rollback` | Revient à la version précédente conservée après une mise à jour. |

Lancé sur une app **déjà installée**, le setup (ou `cyinstall-ui`) ouvre l'**écran de maintenance** :

```
┌────────────────────────────────────────────┐
│  MonApp 1.4.0 est déjà installé            │
│                                            │
│  ( ) Modifier les réglages                 │
│  ( ) Réparer l'installation                │
│  ( ) Désinstaller                          │
│                                            │
│  Version du setup : 1.4.0 (identique)      │
└────────────────────────────────────────────┘
```

Si le setup contient une version plus récente, il propose de mettre à jour ; plus ancienne, il avertit et
exige une confirmation (rétrogradation).

## 2. État local

```
{cyi_state}\                              %LOCALAPPDATA%\CyInstaller  (scope user)
│                                         %ProgramData%\CyInstaller   (scope machine)
├─ apps\
│  └─ mrmybal.monapp\
│     ├─ receipt.json          reçu d'installation (source de vérité)
│     ├─ settings.json         réglages de mise à jour (canal, versions ignorées…)    ┐ scope user ;
│     ├─ startup.json          confirmation de démarrage attendue (08 §3)             │ en scope machine :
│     ├─ cache\                update.json, payloads téléchargés                      ┘ dossier par utilisateur
│     ├─ logs\                 un journal par opération : 2026-11-24T10-00-00_update.log
│     ├─ transaction.json      journal de l'opération en cours (présent seulement pendant une opération)
│     └─ lock                  verrou d'opération
└─ engine\                     (réservé) moteurs téléchargés pour remise à niveau
```

À côté du dossier d'installation (même volume, pour que les déplacements soient instantanés) :

```
<install_dir>.cy-previous\     version précédente après une mise à jour (rollback), avec _receipt.json
<install_dir>.cy-staging\      extraction en cours (temporaire)
<install_dir>.cy-backup\       fichiers remplacés pendant une transaction (temporaire)
<install_dir>.cy-rollback\     version écartée pendant un rollback (temporaire)
```

**Installation `machine` : ce que chaque utilisateur fait sans droits d'administrateur** (`check`,
`update --download-only`, `config`, `skip`, `startup`, `confirm`) n'écrit que dans son profil :
`%LOCALAPPDATA%\CyInstaller\machine-apps\<id>\` (`cache\`, `settings.json`, `startup.json`). Les réglages de mise à
jour d'une app `machine` sont donc propres à chaque utilisateur. `%ProgramData%\CyInstaller` est réservé aux opérations
élevées : à sa première écriture élevée, le moteur le protège (SYSTEM et Administrateurs : contrôle total ;
Utilisateurs : lecture seule), pour que rien de ce qu'une opération élevée utilise ne puisse être déposé ou modifié par
un utilisateur. Un paquet téléchargé sans droits est **recopié dans le cache protégé et son SHA-256 recalculé** avant
d'être installé ; s'il ne correspond plus à `update.json`, il est téléchargé de nouveau.

**Lister les apps installées = lister `{cyi_state}\apps\*\receipt.json`.** C'est ce que fait
`cyinstall list`, et ce que CyHub peut lire.

### Reçu `receipt.json`

```json
{
  "schema_version": 1,
  "app_id": "mrmybal.monapp",
  "name": "MonApp",
  "version": "1.4.0",
  "channel": "stable",
  "scope": "user",
  "arch": "x64",
  "install_dir": "C:/Users/me/AppData/Local/Programs/MonApp",
  "source": { "github": "MrMybal/MonApp" },
  "installed_at": "2026-10-01T09:12:00Z",
  "updated_at": "2026-11-24T10:00:00Z",
  "engine": { "version": "1.0.0", "protocol": 1 },
  "manifest_sha256": "9f2c…",
  "publisher_key": "ed25519:…",
  "options": { "start_with_windows": true, "projects_dir": "D:/Projets/MonApp" },
  "components": ["core", "examples"],
  "paths": {
    "config": "C:/Users/me/AppData/Roaming/CyberAlien/MonApp",
    "data":   "C:/Users/me/AppData/Local/CyberAlien/MonApp/data",
    "cache":  "C:/Users/me/AppData/Local/CyberAlien/MonApp/cache",
    "logs":   "C:/Users/me/AppData/Local/CyberAlien/MonApp/logs",
    "extra":  [ { "path": "D:/Projets/MonApp", "category": "user_files" } ]
  },
  "files": [
    { "path": "MonApp.exe", "sha256": "…", "size": 1203344, "component": "core" }
  ],
  "integrations": [
    { "type": "shortcut",       "path": "C:/Users/me/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/MonApp.lnk" },
    { "type": "registry_key",   "hive": "HKCU", "key": "Software/Microsoft/Windows/CurrentVersion/Uninstall/mrmybal.monapp" },
    { "type": "file_assoc",     "extension": ".monapp", "prog_id": "MrMybal.MonApp.Project" },
    { "type": "path_env",       "dir": "C:/Users/me/AppData/Local/Programs/MonApp/bin" }
  ],
  "created_dirs": ["D:/Projets/MonApp"],
  "prerequisites": [
    { "id": "vcredist-2015-2022", "found_version": "14.42", "installed_by_cyinstaller": false }
  ],
  "previous_version": "1.3.2"
}
```

- Le reçu ne contient que ce que **le moteur a réellement fait**. La désinstallation défait exactement cette liste,
  même si le manifeste a changé entre-temps.
- `publisher_key` est fixée à la première installation (confiance au premier usage) : les mises à jour doivent être
  signées par cette clé ([09](09-security.md)).

### Verrou

Toute opération qui modifie une app prend `{cyi_state}\apps\<id>\lock` (fichier ouvert en exclusif, contenant pid,
opération et heure). Une seconde opération échoue immédiatement avec le code `10` (`LOCKED`).
Un verrou dont le processus n'existe plus est repris automatiquement.

## 3. Installation

```
 1. Charger le manifeste        (embarqué dans le setup, ou téléchargé) → valider le schéma
 2. Vérifier                    update.json signé, hash du manifeste et du payload
 3. Détecter l'existant         reçu présent ? → maintenance / update / rétrogradation
 4. Choisir                     scope, dossier, composants, options   (pages UI / console / fichier)
 5. Vérifier l'espace disque    installed_size + marge
 6. Prérequis                   détection → proposition → installation (élévation si besoin)   → 06
 7. Legacy                      si detect → afficher les actions → exécuter
 8. Télécharger le payload      (si setup en ligne) → cache → vérifier SHA-256
 9. Extraire                    vers <install_dir>.cy-staging\ (même volume) → filtrer composants
10. Hook pre_install
11. Basculer                    staging → install_dir (renommage atomique)
12. Copier le moteur            → <install_dir>\_cyinstall\
13. Intégrations                raccourcis, registre, associations, PATH, entrée Ajout/Suppression
14. Écrire                      app-install.json, receipt.json
15. Hook post_install
16. Terminer                    proposer de lancer l'app (launch_after_install)
```

### Transaction et retour arrière

Chaque étape qui modifie le système inscrit son **inverse** dans un journal de transaction en mémoire
(et sur disque, `{cyi_state}\apps\<id>\transaction.json`, pour reprendre après un plantage).
Si une étape échoue ou si l'utilisateur annule, les inverses sont exécutés dans l'ordre inverse.
Au lancement suivant, un `transaction.json` orphelin déclenche ce retour arrière **avant toute lecture de l'état**
(reçu, manifeste, dossier d'installation) : une installation tuée en cours ne bloque pas la suivante.

- Le journal est un fichier **une ligne JSON par enregistrement**, ajouté et écrit sur le disque à chaque inverse : son
  coût ne dépend pas du nombre de fichiers. Une dernière ligne coupée par une coupure de courant est ignorée.
- La validation est la ligne `{"committed":true}` : les sauvegardes ne sont supprimées qu'**après** elle. Un arrêt pendant
  ce nettoyage laisse des sauvegardes à effacer, jamais une opération réussie à défaire.
- Chaque transaction range ses sauvegardes dans un sous-dossier à son nom (`<…>.cy-backup/<id>/`) : ce qu'une opération
  précédente a pu laisser ne gêne jamais la suivante.
- Un retour arrière incomplet garde les sauvegardes et met le journal de côté (`transaction.failed.json`) ; il n'est jamais
  rejoué automatiquement.

### Reçu perdu ou endommagé

Les fichiers d'état sont écrits sur le disque avant d'être renommés (pas de fichier vide après une coupure de courant).
Si `receipt.json` est malgré tout illisible, il est mis de côté (`receipt.damaged.json`) et traité comme un reçu **perdu** :

- `repair` (avec `--dir`, ou l'entrée Applications et fonctionnalités) reconstruit le reçu depuis
  `_cyinstall/app-install.json`, puis restaure tous les fichiers du paquet ;
- un **setup relancé** sur le même dossier reprend l'installation au lieu de refuser un dossier non vide : même version →
  réparation complète ; version plus récente → mise à jour ; version plus ancienne → `ALREADY_INSTALLED` ;
- si la copie du manifeste (`_cyinstall/cyinstaller.json`) est elle aussi perdue, il n'y a plus rien pour reconstruire un reçu :
  le setup **installe par-dessus** ce dossier avec son propre manifeste, fichier par fichier (un fichier du même nom est
  remis en place si l'installation échoue, les autres ne sont pas touchés) ;
- une **désinstallation qui laisse le dossier** (fichiers qu'elle n'a pas installés, fichier impossible à supprimer)
  l'enregistre dans `{cyi_state}/apps/<id>/former-install.json` : le setup suivant s'y réinstalle de la même façon
  au lieu de refuser un dossier non vide. Tout autre dossier occupé reste refusé ;
- `uninstall` fonctionne aussi **sans reçu** : il le reconstruit depuis le dossier (ou l'entrée Applications et
  fonctionnalités), sans réseau, même si la copie du manifeste est perdue. Un reçu reconstruit ne listant aucun
  fichier, c'est tout le dossier de l'application qui est supprimé, y compris les fichiers personnels placés dedans :
  les sauvegarder avant confirmation. Les dossiers externes déclarés suivent le mode de conservation choisi.
  S'il ne reste que l'entrée Applications et
  fonctionnalités, pointant vers un dossier disparu, elle est retirée ;
- un **setup relancé en silencieux** (`--silent`) sur la même version répare l'installation si elle est abîmée
  (fichier manquant ou modifié, copie du manifeste perdue, reçu reconstruit) ; sinon `ALREADY_INSTALLED`.
  D'une autre version, il se comporte de la même façon sous Windows et sous Linux : plus récent, il met à jour ;
  plus ancien, il ne change rien (`up_to_date`, code 0) sauf avec `--allow-downgrade` ;
- un reçu reconstruit porte `"rebuilt": true` tant qu'une réparation ou une mise à jour n'a pas listé ses fichiers :
  `verify` signale alors un problème, et une réparation interrompue reste une réparation complète la fois suivante.

### Dossier d'installation

- Il doit être vide ou inexistant pour une nouvelle installation, sauf s'il contient une installation de la même app.
- Interdit : racine d'un disque, `C:\Windows`, `{programfiles}` lui-même, dossier profil, et tout dossier protégé
  par les règles de [09 §5](09-security.md#5-règles-de-suppression-sûres).
- En scope `user`, un dossier choisi sous `C:\Program Files` impose le scope `machine`.

## 4. Fermeture des processus

Avant de remplacer ou supprimer des fichiers :

1. Lister les processus dont l'exécutable est dans `install_dir`, plus `processes.extra_names`,
   plus ceux que le **Restart Manager** signale comme bloquant un fichier concerné.
2. Selon `close_strategy` :
   - `ask` : afficher la liste ; l'utilisateur ferme lui-même ou clique « Fermer pour moi » ;
   - `graceful` : envoyer `WM_CLOSE` aux fenêtres, attendre `graceful_timeout_s` ;
   - `force` : comme `graceful`, puis terminer les processus restants.
3. En mode silencieux, `ask` se comporte comme `graceful`. Échec → code `7` (`APP_RUNNING`).

Pour une mise à jour lancée par l'app elle-même, l'app passe `--wait-pid <pid>` et se ferme : le moteur attend
sa sortie avant l'étape 1 ([08](08-updater.md)).

## 5. Désinstallation

### Ce qui est supprimé selon le mode

| Catégorie | Standard | Clean | Clean + garder préférences | Clean + garder préférences et données |
|-----------|----------|-------|----------------------------|---------------------------------------|
| `install` (binaires, `_cyinstall`) | supprimé | supprimé | supprimé | supprimé |
| intégrations (raccourcis, registre, associations, PATH, Ajout/Suppression) | supprimé | supprimé | supprimé | supprimé |
| `cache` | supprimé | supprimé | supprimé | supprimé |
| `logs` | supprimé | supprimé | supprimé | supprimé |
| `config` | **conservé** | supprimé | **conservé** | **conservé** |
| `data` | **conservé** | supprimé | supprimé | **conservé** |
| `user_files` | **conservé** | **conservé**, sauf case cochée explicitement | **conservé** | **conservé** |
| restes legacy (`legacy.actions` de type `delete_*`) | **conservé** | supprimé | supprimé | supprimé |
| état local `{cyi_state}\apps\<id>\` | supprimé, sauf `settings.json` | supprimé | supprimé, sauf `settings.json` | supprimé, sauf `settings.json` |

`settings.json` conservé permet de retrouver le canal et les préférences de mise à jour en cas de réinstallation.

Ligne de commande :

```powershell
cyinstall uninstall --app mrmybal.monapp                          # standard
cyinstall uninstall --app mrmybal.monapp --clean                  # tout
cyinstall uninstall --app mrmybal.monapp --clean --keep config    # clean, garde les préférences
cyinstall uninstall --app mrmybal.monapp --clean --keep config,data
cyinstall uninstall --app mrmybal.monapp --clean --include user_files   # supprime aussi les fichiers utilisateur
```

Interface : un écran avec trois choix (« Standard », « Nettoyage complet », « Personnalisé » avec une case par catégorie)
et la **liste des dossiers concernés avec leur taille**, avant confirmation.

### Déroulé

```
1. Hook pre_uninstall
2. Fermer les processus
3. Se relocaliser              copie du moteur dans {temp}\cyinstall-<aléa>\, relance depuis là
4. Retirer les intégrations    d'après receipt.integrations, dans l'ordre inverse
5. Supprimer install_dir       d'après receipt.files, puis dossiers vides ; fichiers inconnus → voir ci-dessous
6. Supprimer les catégories    selon le mode (règles de suppression sûres)
7. Supprimer l'état local
8. Hook post_uninstall
9. Auto-suppression            le moteur relocalisé lance un processus détaché qui supprime son dossier temporaire après sa sortie
```

**Fichiers inconnus dans `install_dir`** (créés par l'app ou l'utilisateur, absents du reçu) : en mode standard,
ils sont conservés et le dossier n'est pas supprimé (message d'information) ; en mode clean, ils sont supprimés.

Les **prérequis ne sont jamais désinstallés** : d'autres logiciels peuvent en dépendre.

## 6. Vérification (`verify`)

Compare `install_dir` au reçu, sans rien modifier :

| Constat | Signification |
|---------|---------------|
| `missing` | Fichier du reçu absent. |
| `modified` | Hash différent (hors `files.mutable`). |
| `extra` | Fichier présent mais absent du reçu (information seulement). |
| `integration_missing` | Raccourci, clé de registre ou association disparue. |
| `prerequisite_missing` | Prérequis requis absent ou trop ancien. |

Résultat : `ok`, ou la liste des constats (JSON avec `--json`). Code de retour `0` si tout est bon, `13` (`VERIFY_FAILED`) sinon.

## 7. Réparation (`repair`)

```
1. verify
2. Récupérer le payload de la version EXACTE installée   --payload <zip|URL>, sinon releases/download/v<version>/
                                                         (une URL est vérifiée avec le SHA-256 enregistré dans le reçu)
3. Fermer les processus
4. Restaurer les fichiers missing et modified             chaque fichier extrait doit avoir le hash du reçu,
                                                         sinon refus (INTEGRITY_FAILED) : mauvaise version de paquet
5. Recréer les intégrations manquantes                    avec les options du reçu (les autres ne sont pas touchées)
6. Réinstaller les prérequis manquants                    (phase 4)
7. Recopier _cyinstall\ (si incomplet ou --full) et app-install.json
8. Hook post_repair
```

Tout se fait dans une transaction : un fichier remplacé est d'abord déplacé dans `<install_dir>.cy-backup\`, remis en
place en cas d'échec, supprimé à la fin.

Options :
- `--reset-options` : remet les valeurs par défaut (avec `--interactive`, repose les questions) ;
- `--reset-config` : supprime le dossier `config` (l'app repart de sa configuration par défaut) ;
- `--full` : réinstalle tous les fichiers, pas seulement ceux en défaut.

**Reçu perdu** (dossier d'état supprimé, profil réinitialisé…) : `repair` le reconstruit.
1. Le dossier d'installation vient de `--dir`, sinon de l'entrée Ajout/Suppression de programmes (`InstallLocation`).
   Lancé depuis `_cyinstall\` sans `--app`, le moteur trouve l'app dans `app-install.json` et se relocalise.
2. Le nouveau reçu reprend `app-install.json` (version, scope, canal, options, composants, dossiers) et la copie du
   manifeste (`_cyinstall\cyinstaller.json`, dont la clé d'éditeur).
3. Le paquet est celui de la version indiquée : `--payload`, sinon celui de la release, dont la somme de contrôle est lue
   dans son `update.json` **signé** (vérifié avec la clé du manifeste, rotations comprises).
4. Tous les fichiers du paquet (composants choisis) sont réinstallés et deviennent la liste du reçu ; le moteur, les
   intégrations et l'entrée Ajout/Suppression de programmes sont recréés. Le résultat porte `"receipt_rebuilt": true`.

## 8. Modification (`modify`)

Rejoue les pages d'options et de composants avec les valeurs actuelles, puis applique seulement la différence :
composants ajoutés ou retirés, intégrations dépendant d'options (raccourci bureau, démarrage, PATH…),
nouveau `app-install.json`, hook `post_modify`. Les options `"modifiable": false` sont affichées en lecture seule
(et un changement par `--set`/`--options` est refusé).

- Ajouter un composant demande le paquet de la version installée (`--payload`, ou la release GitHub), vérifié avec le
  SHA-256 du reçu.
- Les intégrations sont recalculées avec les nouvelles options : celles qui n'ont plus lieu d'être sont retirées.
- Tout est réversible : un échec (y compris d'un hook `post_modify` en `on_failure: rollback`) remet les fichiers,
  raccourcis, clés et valeurs de registre et entrées `PATH` dans leur état précédent (instantanés du registre dans le
  journal de transaction).

## 9. Intégration Windows

### Entrée Ajout/Suppression de programmes

Clé `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\<app.id>` (HKLM en scope `machine`) :

| Valeur | Contenu |
|--------|---------|
| `DisplayName` | `{app.name}` |
| `DisplayVersion` | `{version}` |
| `Publisher` | `{app.publisher}` |
| `DisplayIcon` | `{install_dir}\{main_executable},0` |
| `InstallLocation` | `{install_dir}` |
| `InstallDate` | `AAAAMMJJ` |
| `EstimatedSize` | Taille installée en Kio |
| `URLInfoAbout` | `{app.homepage}` |
| `UninstallString` | `"{install_dir}\_cyinstall\cyinstall-ui.exe" uninstall --app {app.id}` (fenêtre de désinstallation) |
| `QuietUninstallString` | `"{install_dir}\_cyinstall\cyinstall.exe" uninstall --app {app.id} --yes --quiet` |
| `ModifyPath` | `"{install_dir}\_cyinstall\cyinstall-ui.exe" maintenance --app {app.id}` (Modifier / Réparer / Désinstaller) |

Sans `cyinstall-ui.exe` dans `_cyinstall\` (installation faite avec le seul `cyinstall.exe`), `UninstallString` et
`ModifyPath` utilisent `cyinstall.exe uninstall` et `cyinstall.exe modify --interactive`.
| `NoModify` | `0` |
| `NoRepair` | `1` — Windows ne propose « Réparer » que pour les paquets MSI ; la réparation passe par *modify*/`cyinstall repair` |
| `CyInstaller` | `1` — marqueur : cette entrée est gérée par CyInstaller |

### Notifications au shell

Après un changement d'associations de fichiers : `SHChangeNotify(SHCNE_ASSOCCHANGED)`.
Après un changement de `PATH` : diffusion de `WM_SETTINGCHANGE` (`"Environment"`).

## 10. Fichier destiné à l'app

`<install_dir>\_cyinstall\app-install.json` : ce que l'app a besoin de savoir, à un emplacement qu'elle trouve
toujours (à côté de son exe), quel que soit son langage.

```json
{
  "schema_version": 1,
  "app_id": "mrmybal.monapp",
  "version": "1.4.0",
  "channel": "stable",
  "scope": "user",
  "install_dir": "C:/Users/me/AppData/Local/Programs/MonApp",
  "paths": { "config": "…", "data": "…", "cache": "…", "logs": "…" },
  "options": { "start_with_windows": true, "projects_dir": "D:/Projets/MonApp", "server_port": 8080, "theme": "dark" },
  "components": ["core", "examples"],
  "updater": "C:/Users/me/AppData/Local/Programs/MonApp/_cyinstall/cyinstall.exe"
}
```

L'app lit ce fichier en lecture seule. Elle ne doit jamais le modifier : *modify* et *update* le réécrivent.
Si l'app permet de changer une option dans ses propres réglages, elle stocke cette valeur dans son dossier `config`
(qui prime alors sur la valeur d'installation).

## 11. Relocalisation du moteur

Le moteur dans `_cyinstall\` est remplacé par une mise à jour et supprimé par une désinstallation : il ne peut pas
s'exécuter depuis cet endroit pendant ces opérations. Pour `update`, `repair`, `rollback` et `uninstall` :

1. le moteur se copie dans `{temp}\cyinstall-<aléa>\` ;
2. il se relance depuis cette copie avec les mêmes arguments plus `--relocated <ancien chemin>` ;
3. le processus d'origine attend la fin de la copie et transmet son code de retour (et sa sortie JSON) à l'appelant ;
4. la copie temporaire se supprime à la fin (processus détaché).

Pour l'appelant (app, CyHub, script), c'est transparent : il lance `_cyinstall\cyinstall.exe` et lit sa sortie.

## 12. Scope `machine`

- Dossier par défaut `{programfiles}\{app.name}`, clés HKLM, raccourcis communs, état dans `%ProgramData%\CyInstaller`.
- Le moteur n'exige pas l'élévation au lancement (pas de `requireAdministrator`) : il la demande **seulement quand une
  opération en a besoin** (installation, réparation, modification, mise à jour, retour arrière ou désinstallation d'une
  installation `machine`), avec une seule fenêtre UAC :
  - **console** : la commande est relancée élevée, cachée, avec `--elevated-child --event-file <f>` ; ses événements
    JSON sont réaffichés au fur et à mesure par la copie de départ (texte ou `--json`), qui rend son code de retour.
    `--no-elevate` désactive ce comportement (code `9`). Depuis une console interactive, les questions de la copie
    élevée (options, composants, confirmations) sont posées par la console de départ : la copie reçoit
    `--prompt-dir <d>`, écrit chaque question dans `d/question-<n>.json` et attend `d/answer-<n>.json` ; elle
    s'arrête (annulée) si la console de départ disparaît. Sans console interactive, elle reçoit `--non-interactive`
    (passer `--yes` si une confirmation est nécessaire) ;
  - **interface** : l'assistant d'installation garde les réponses de l'utilisateur ; au clic sur *Installer*, il se
    relance élevé avec `--resume-install <réponses.json>` et la nouvelle fenêtre passe directement à la progression.
    La maintenance se relance élevée dès l'ouverture (toutes ses actions en ont besoin). La fenêtre de mise à jour et
    la fenêtre de démarrage s'ouvrent **sans** droits (vérification, notes de version, « Plus tard », « Ignorer cette
    version », « Garder ») et ne se relancent élevées qu'au clic sur *Mettre à jour* (`--resume-update <version>`) ou
    *Revenir* (`--resume-rollback`) ; un message l'annonce avant la fenêtre UAC ;
  - **setup silencieux** `--silent --scope machine` : relancé élevé (fenêtre UAC), il rend le code de la copie élevée.
  Un refus de l'UAC donne le code `9` (`ELEVATION_DENIED`).
- Une copie élevée qui relance l'application (après une installation, une mise à jour ou un retour arrière) la démarre
  avec les droits de l'utilisateur du bureau (jeton de l'explorateur Windows), **jamais en administrateur**.
- En bac à sable (tests), aucune élévation n'est nécessaire ; `CYI_TEST_REQUIRE_ELEVATION=1` simule le besoin et
  `CYI_TEST_NO_ELEVATION=1` remplace la fenêtre UAC par un lancement normal.
- Les dossiers `config`, `data`, `cache`, `logs` restent **par utilisateur** par défaut. La désinstallation clean ne nettoie
  que ceux de l'utilisateur qui lance la désinstallation ; les autres profils ne sont pas touchés (limite documentée).
- Les mises à jour d'une app `machine` demandent l'élévation. À éviter pour les apps qui se mettent à jour souvent.

**Linux** : dossier `/opt/{app.name}`, état dans `/var/lib/cyinstaller` (lisible par tous), entrées de menu dans
`/usr/local/share/applications`, types MIME dans `/usr/local/share/mime`, liens du PATH dans `/usr/local/bin`,
démarrage automatique dans `/etc/xdg/autostart`. L'élévation passe par **pkexec** (fenêtre d'authentification de
polkit, ou question dans le terminal) :

- pkexec vide l'environnement : le moteur transmet l'affichage et la langue (`DISPLAY`, `WAYLAND_DISPLAY`,
  `XAUTHORITY`, `XDG_RUNTIME_DIR`, `LANG`…), pour que la fenêtre élevée s'ouvre sur l'écran de la personne ;
- en root **pour quelqu'un** (`PKEXEC_UID`, ou `SUDO_UID` avec sudo), les dossiers « de l'utilisateur » restent ceux
  de cette personne (`{documents}`, bureau, état par utilisateur des apps `machine`) et ce que le moteur y crée lui est
  rendu (propriétaire changé) : raccourci sur le bureau, dossier d'une option `create`, dossiers CyInstaller ;
- en root, les fichiers sont créés lisibles par tous (`umask 022`) ;
- une installation `user` lancée avec sudo ou pkexec est refusée (elle laisserait à la personne des fichiers de root) ;
- le setup `.run` garde ses fichiers extraits tant que la copie élevée travaille : sa fenêtre se masque et attend la
  copie élevée, puis rend son code (un refus redonne la fenêtre avec le message) ;
- l'application relancée après une opération l'est avec les droits de la personne (`runuser`), jamais en root.

Test réel (pas de bac à sable) : `tests/e2e_linux/machine.py`, enregistré avec `-DCYI_TEST_MACHINE=ON`, dans une machine
jetable où l'utilisateur peut utiliser pkexec sans mot de passe (règle polkit dans l'en-tête du script).
