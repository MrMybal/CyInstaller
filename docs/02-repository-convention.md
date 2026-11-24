# 02 — Convention des repos et des releases

Cette convention s'applique à **toutes** les apps. Une app qui la respecte peut être installée,
réparée et mise à jour par CyInstaller et listée par CyHub, sans code spécifique.

## 1. Contenu du repo

```
MonApp/
├─ .cyinstaller/
│  ├─ cyinstaller.json        manifeste de l'app (obligatoire)        → voir 03
│  ├─ assets/
│  │  ├─ icon.ico             icône (setup, raccourcis, Ajout/Suppression de programmes)
│  │  ├─ banner.png           bannière de l'assistant (optionnelle, 800×120)
│  │  └─ LICENSE.txt          licence affichée à l'installation (optionnelle)
│  └─ hooks/                  scripts de hooks éventuels (copiés dans le payload)
├─ CHANGELOG.md               historique des versions (obligatoire)   → voir §5
└─ .github/workflows/
   └─ release.yml             build de l'app + appel du workflow CyInstaller → voir 10
```

Seul le manifeste et le `CHANGELOG.md` sont obligatoires. Le reste du repo est libre.

## 2. Identifiant d'app

- Format : `<publisher>.<nom>`, en minuscules, caractères `[a-z0-9.-]`, 3 à 64 caractères.
- Exemple : `mrmybal.monapp`.
- **Il ne change jamais**, même si l'app est renommée : c'est la clé du reçu, du dossier d'état,
  de l'entrée Ajout/Suppression de programmes et du catalogue CyHub.

## 3. Versions et tags

- **SemVer 2.0** : `MAJEUR.MINEUR.CORRECTIF[-préversion]`.
- Tag Git : `v` + version. Exemples : `v1.4.0`, `v1.5.0-beta.1`.
- Une **release GitHub par version**, créée à partir du tag.
- Une version avec préversion (`-beta.N`, `-rc.N`) est publiée comme *pre-release* GitHub.

## 4. Canaux

| Canal | Contenu | Source de `update.json` |
|-------|---------|-------------------------|
| `stable` | Releases non *pre-release* | `https://github.com/<owner>/<repo>/releases/latest/download/update.json` |
| `beta` | Toutes les releases, *pre-release* comprises | API GitHub `GET /repos/<owner>/<repo>/releases?per_page=20`, puis la plus récente |

- Le canal `stable` **n'utilise pas l'API GitHub** : l'URL `releases/latest/download/...` est une simple redirection,
  non soumise à la limite de 60 requêtes/heure.
- Le canal `beta` utilise l'API avec requêtes conditionnelles (`If-None-Match` + ETag mis en cache).
  Une réponse `304 Not Modified` ne compte pas dans la limite.
- Un utilisateur en `beta` reçoit aussi les versions stables plus récentes.

## 5. CHANGELOG.md

Format [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/), avec des **métadonnées en commentaire HTML**
juste sous le titre de chaque version :

```markdown
# Changelog

## [1.4.0] - 2026-11-24
<!-- cyinstaller: severity=recommended -->

### Ajouté
- Export PDF.

### Corrigé
- Plantage à l'ouverture des projets volumineux.

## [1.3.2] - 2026-11-02
<!-- cyinstaller: severity=critical security=true -->

### Sécurité
- Correction d'une faille dans le chargement des plugins.
```

| Métadonnée | Valeurs | Défaut |
|------------|---------|--------|
| `severity` | `optional`, `recommended`, `critical` | `recommended` |
| `security` | `true`, `false` | `false` |
| `minimum_version` | une version : toute version inférieure doit obligatoirement mettre à jour | aucune |

Le workflow CI lit ce fichier pour produire la section `changelog` de `update.json` ([04](04-update-manifest.md)).
Une version absente du CHANGELOG fait **échouer** la publication.

## 6. Fichiers d'une release

Pour la version `1.4.0` de `MonApp` :

| Fichier | Obligatoire | Rôle |
|---------|:-----------:|------|
| `MonApp-1.4.0-win-x64.zip` | ✓ | **Payload** : fichiers de l'app pour Windows x64. Utilisé par install en ligne, update, repair. |
| `MonApp-1.4.0-win-x64-setup.exe` | ✓ | **Setup hors ligne** : moteur + manifeste + payload embarqués. |
| `MonApp-win-x64-websetup.exe` | | **Setup en ligne** : moteur + manifeste, télécharge le payload de la dernière version. Nom sans version, pour un lien stable. |
| `MonApp-1.4.0-linux-x64.zip`, `MonApp-1.4.0-linux-x64-setup.run`, `MonApp-linux-x64-websetup.run`, `cyinstall-linux-x64.zip` | | Les mêmes fichiers pour Linux (`platforms.linux`), construits sous Linux. Le zip garde les permissions Unix (programmes exécutables). |
| `cyinstaller.json` | ✓ | Manifeste de cette version (copie exacte de `.cyinstaller/cyinstaller.json`, variables non résolues). |
| `update.json` | ✓ | Manifeste de mise à jour ([04](04-update-manifest.md)). |
| `update.json.sig` | ✓ | Signature ed25519 de `update.json` ([09](09-security.md)). |
| `cyinstall-win-x64.zip` | ✓ | Le moteur seul (`cyinstall.exe`, `cyinstall-ui.exe`), utilisé pour remettre à niveau une copie trop ancienne. |
| `SHA256SUMS.txt` | ✓ | Somme SHA-256 de chaque fichier, pour vérification manuelle. |

Plus tard (même schéma de nommage) :

```
MonApp-1.4.0-win-arm64.zip
MonApp-1.4.0-linux-x64.tar.gz       MonApp-1.4.0-linux-x64.AppImage (option)
MonApp-1.4.0-macos-universal.zip    MonApp-1.4.0-macos-universal.dmg
```

### Règle de nommage

```
<NomApp>-<version>-<os>-<arch>[-<variante>].<ext>
os      : win | linux | macos
arch    : x64 | arm64 | universal
variante: setup | websetup | portable | ...
```

`<NomApp>` est le champ `app.file_name` du manifeste (par défaut `app.name` sans espaces).

### URLs résolues

```
Dernière version stable : https://github.com/<owner>/<repo>/releases/latest/download/<fichier>
Version précise         : https://github.com/<owner>/<repo>/releases/download/v<version>/<fichier>
```

GitHub redirige ces URLs vers son stockage (`objects.githubusercontent.com`,
`release-assets.githubusercontent.com`). Le moteur suit les redirections mais **n'accepte que les hôtes GitHub**
pour les fichiers d'app ([09](09-security.md)).

## 7. Contenu du payload

Le zip contient **exactement** l'arborescence à placer dans le dossier d'installation, à la racine du zip
(pas de dossier parent intermédiaire) :

```
MonApp-1.4.0-win-x64.zip
├─ MonApp.exe
├─ MonApp.dll
├─ resources/...
└─ _hooks/                  (optionnel) copie de .cyinstaller/hooks/
```

- Le dossier `_cyinstall/` est **réservé** : le moteur le crée lui-même, il ne doit pas être dans le payload.
- Les fichiers que l'app modifie elle-même dans son dossier d'installation (déconseillé) doivent être déclarés
  dans `files.mutable` du manifeste, sinon *verify* les signalera comme modifiés.

## 8. Catalogue des apps (pour CyHub)

Hors du périmètre de ce document. Il suffit que le catalogue référence le repo (`owner/repo`) :
le reste (manifeste, versions, fichiers) se déduit de cette convention.
