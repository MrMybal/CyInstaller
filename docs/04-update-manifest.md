# 04 — Manifeste de mise à jour `update.json`

`update.json` est **généré par le workflow CI** ([10](10-ci-pipeline.md)) à chaque release, puis signé
(`update.json.sig`). C'est le seul fichier que le moteur lit pour savoir s'il existe une mise à jour.
Il n'est jamais écrit à la main. Schéma : `schema/update.schema.json` (`tools/check_schema.py` y confronte l'exemple
ci-dessous et chaque `update.json` écrit par les tests).

## 1. Exemple

```json
{
  "schema_version": 1,
  "app_id": "mrmybal.monapp",
  "version": "1.4.0",
  "channel": "stable",
  "released_at": "2026-11-24T10:00:00Z",
  "release_url": "https://github.com/MrMybal/MonApp/releases/tag/v1.4.0",

  "severity": "recommended",
  "security": false,
  "minimum_version": "1.2.0",

  "engine": {
    "min_protocol": 1,
    "version": "1.0.0"
  },

  "manifest": {
    "file": "cyinstaller.json",
    "sha256": "9f2c…",
    "size": 4211
  },

  "assets": {
    "win-x64": {
      "payload":  { "file": "MonApp-1.4.0-win-x64.zip",       "sha256": "a1b2…", "size": 48211933, "installed_size": 131072000 },
      "setup":    { "file": "MonApp-1.4.0-win-x64-setup.exe", "sha256": "c3d4…", "size": 52004811 },
      "engine":   { "file": "cyinstall-win-x64.zip",          "sha256": "e5f6…", "size": 3120044 }
    }
  },

  "changelog": [
    {
      "version": "1.4.0",
      "date": "2026-11-24",
      "severity": "recommended",
      "security": false,
      "notes": "### Ajouté\n- Export PDF.\n\n### Corrigé\n- Plantage à l'ouverture des projets volumineux."
    },
    {
      "version": "1.3.2",
      "date": "2026-11-02",
      "severity": "critical",
      "security": true,
      "notes": "### Sécurité\n- Correction d'une faille dans le chargement des plugins."
    }
  ]
}
```

## 2. Champs

| Champ | Description |
|-------|-------------|
| `schema_version` | `1`. |
| `app_id` | Doit être égal à l'id de l'app installée, sinon le fichier est **rejeté** (empêche de substituer le `update.json` d'une autre app). |
| `version` | Version publiée. |
| `channel` | `stable` ou `beta` (déduit de la préversion SemVer). |
| `released_at` | Date ISO 8601 UTC. |
| `release_url` | Page de la release (lien « Voir sur GitHub »). |
| `severity` | Importance **de cette version** : `optional`, `recommended`, `critical`. |
| `security` | `true` si la version corrige une faille. |
| `minimum_version` | Toute installation strictement inférieure doit **obligatoirement** mettre à jour. |
| `engine.min_protocol` | Protocole minimal du moteur nécessaire pour appliquer cette version. Une copie locale plus ancienne télécharge d'abord `assets.<plateforme>.engine`. |
| `engine.version` | Version du moteur embarqué dans cette release. |
| `manifest` | Référence au `cyinstaller.json` de la version, avec son hash. |
| `assets.<os>-<arch>` | Fichiers par plateforme, chacun avec `file`, `sha256` (hex minuscule), `size` (octets). `installed_size` sert à vérifier l'espace disque. |
| `changelog[]` | Historique des **N dernières versions** (20 par défaut), de la plus récente à la plus ancienne. `notes` est du Markdown. |

### Rotation de clé

`key_rotations` (facultatif) : la chaîne des changements de clé de l'éditeur, du plus ancien au plus récent
(`from`, `to`, `signature`). Écrit par `cyinstall release --rotate-from` et recopié dans les releases suivantes ;
vérification décrite en [09 §3](09-security.md#rotation-de-clé).

## 3. Importance effective

Une installation en `1.3.0` qui voit `1.4.0` saute aussi `1.3.2`. L'importance à afficher
n'est donc pas seulement celle de la dernière version. Le moteur calcule :

```
versions_manquées = changelog[ v > version_installée ]

severity_effective = max(severity de versions_manquées)        optional < recommended < critical
security_effective = any(security de versions_manquées)
mandatory          = version_installée < minimum_version
                     OU severity_effective == critical
changelog_affiché  = versions_manquées (concaténées, plus récente en premier)
```

Si la version installée est plus ancienne que la plus ancienne entrée du changelog, le moteur indique
`changelog_truncated: true` et affiche un lien vers la page des releases.

### Sens des niveaux pour l'interface

| Niveau | Comportement recommandé |
|--------|-------------------------|
| `optional` | Indication discrète (badge). L'utilisateur peut ignorer cette version. |
| `recommended` | Notification au démarrage. L'utilisateur peut reporter ou ignorer cette version. |
| `critical` / `mandatory` | Fenêtre bloquante. « Ignorer cette version » est interdit. L'app peut refuser de continuer sans mise à jour (c'est son choix, le moteur fournit `mandatory`). |
| `security: true` | Mention « Mise à jour de sécurité » mise en avant, quel que soit le niveau. |

## 4. Obtention

| Canal | Requête |
|-------|---------|
| `stable` | `GET https://github.com/<owner>/<repo>/releases/latest/download/update.json` + `.sig` |
| `beta` | `GET https://api.github.com/repos/<owner>/<repo>/releases?per_page=20` (ETag en cache), sélection de la plus haute version SemVer, puis téléchargement de son `update.json` + `.sig` |
| version précise | `GET https://github.com/<owner>/<repo>/releases/download/v<version>/update.json` |

Le fichier est **toujours** vérifié avant usage, dans cet ordre :
1. signature `update.json.sig` avec `signing.publisher_key` enregistrée dans le reçu ;
2. `schema_version` connu ;
3. `app_id` identique ;
4. `version` ≥ version installée (sinon refus, sauf `--allow-downgrade` explicite) ;
5. puis chaque fichier téléchargé est vérifié avec son `sha256` et sa `size`.

## 5. Mise en cache

- `update.json` vérifié est conservé dans `{cyi_state}/apps/<id>/cache/update.json`, avec l'heure de récupération.
- `check --auto` ne refait pas de requête avant `update.check_interval_hours`.
- `check` sans `--auto` interroge toujours le réseau.
- Sans réseau, `check` renvoie le dernier résultat en cache avec `"offline": true`.

## Asset Debian natif

Une release peut ajouter `assets["linux-x64"].deb` ou `assets["linux-arm64"].deb`, avec le nom du `.deb`, sa taille et son SHA-256. Une installation gérée par dpkg sélectionne cet asset signé et demande à APT d’installer le fichier local vérifié ; elle ne sélectionne pas le payload ZIP. Les installations `.run` et portables conservent leurs assets respectifs. Voir les [mises à jour natives](../Documentation/Documentation.html#/fr/updates/linux-packages).
