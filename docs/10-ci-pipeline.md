# 10 — Pipeline CI

> Note technique du parcours Ed25519 initial. Pour les modes actuels (Sigstore/cosign, racine, KMS, GitHub sans clé) et la signature Actions facultative : [manuel français](../Documentation/Documentation.html#/fr/security/trust-modes) · [English manual](../Documentation/Documentation.html#/en/security/trust-modes).

Le dépôt CyInstaller fournit un **workflow GitHub réutilisable** : chaque application construit ses fichiers
(dans son langage), puis l’appelle. `cyinstall release` peut également produire les mêmes fichiers localement ;
voir le [manuel de publication](../Documentation/Documentation.html#/fr/publishing).

## 1. Répartition

```
Repo de l'app  (.github/workflows/release.yml, sur un tag vX.Y.Z)
  ├─ job "build"   : propre à l'app (Python, C#, C++, …) → artefact "app-win-x64" = dossier prêt à installer
  └─ job "package" : uses: MrMybal/CyInstaller/.github/workflows/package.yml@v1
                       ├─ vérifie que le tag est un SemVer vX.Y.Z
                       ├─ télécharge l'artefact de l'app
                       ├─ télécharge le moteur CyInstaller (version épinglée) et vérifie son SHA256SUMS
                       ├─ cyinstall manifest validate
                       ├─ récupère update.json de la release juste en dessous (SemVer, → --previous)
                       ├─ (si certificat) prépare signtool ; (si sign_app_binaries) signe les .exe/.dll de l'app
                       ├─ cyinstall release   ← tout le reste, en une commande (07 §3)
                       │     contrôles, moteur signé + cyinstall-win-x64.zip, paquet (+ hooks dans _hooks/),
                       │     setup et websetup signés, update.json + .sig, SHA256SUMS.txt, notes de version
                       └─ gh release create (pre-release si la version en a une, brouillon si draft)
```

Toute la logique de publication est dans `cyinstall release` : elle se lance aussi en local, à l'identique, pour
vérifier une release avant de pousser le tag (`templates/README.md` §3).

## 2. Workflow de l'app

Modèle prêt à copier : [`templates/.github/workflows/release.yml`](../templates/.github/workflows/release.yml).

```yaml
name: Release
on:
  push:
    tags: ["v*"]

permissions:
  contents: read

jobs:
  build:
    runs-on: windows-latest
    steps:
      - uses: actions/checkout@v4
      # --- étapes propres à l'app ---
      - run: ./build.ps1 -Configuration Release -Output dist/win-x64
      # -------------------------------
      - uses: actions/upload-artifact@v4
        with:
          name: app-win-x64
          path: dist/win-x64

  package:
    needs: build
    permissions:
      contents: write                    # gh release create
    uses: MrMybal/CyInstaller/.github/workflows/package.yml@v1
    with:
      artifact: app-win-x64
      cyinstaller_version: "0.1.0"
      websetup: true
    secrets:
      CYINSTALLER_SIGNING_KEY: ${{ secrets.CYINSTALLER_SIGNING_KEY }}
      WINDOWS_SIGNING_CERT: ${{ secrets.WINDOWS_SIGNING_CERT }}          # optionnel, plus tard
      WINDOWS_SIGNING_CERT_PASSWORD: ${{ secrets.WINDOWS_SIGNING_CERT_PASSWORD }}
```

## 3. Entrées du workflow réutilisable

| Entrée | Défaut | Description |
|--------|--------|-------------|
| `artifact` | — (obligatoire) | Nom de l'artefact contenant les fichiers de l'app. |
| `cyinstaller_version` | — (obligatoire) | Version du moteur à embarquer (`0.1.0` ou `v0.1.0`), épinglée pour des releases reproductibles. |
| `platform` | `win-x64` | Plateforme cible (une par appel) : `win-x64` sur un runner Windows, `linux-x64` sur un runner Ubuntu, `linux-arm64` sur un runner Ubuntu arm64 (`ubuntu-24.04-arm`), choisis automatiquement. Pour publier les deux, deux jobs `package` sont nécessaires (§5). |
| `manifest` | `.cyinstaller/cyinstaller.json` | |
| `changelog` | `CHANGELOG.md` | |
| `hooks` | `hooks/` à côté du manifeste | Dossier copié dans `_hooks/` du paquet. |
| `websetup` | `false` | Produire aussi le setup en ligne. |
| `sign_app_binaries` | `false` | Signer aussi les `.exe`/`.dll` de l'app (si certificat). |
| `draft` | `false` | Créer la release en brouillon pour relecture. |
| `changelog_history` | `20` | Nombre de versions incluses dans `update.json`. |
| `cyinstaller_repository` | `MrMybal/CyInstaller` | Repo d'où télécharger le moteur. |

| Secret | Obligatoire | Usage |
|--------|:-----------:|-------|
| `CYINSTALLER_SIGNING_KEY` | ✓ | Contenu de `publisher.key` (`cyinstall keygen`) : signe `update.json`. |
| `CYINSTALLER_ROTATE_FROM_KEY` | | Ancienne clé secrète, seulement pour changer de clé ([09 §3](09-security.md#rotation-de-clé)). Peut rester en place : le maillon n'est ajouté qu'une fois. |
| `WINDOWS_SIGNING_CERT` (+ `_PASSWORD`) | | Certificat PFX en base64. Absent → aucune signature Authenticode, la release est faite quand même. |
| `AZURE_TRUSTED_SIGNING_*` | | Alternative au PFX (prévue). |

Sorties : `tag` et `version` de la release publiée.

**Signature de code.** Avec un certificat, le workflow trouve le `signtool.exe` le plus récent du Windows SDK et
passe à `cyinstall release` : `signtool sign /fd SHA256 /f <pfx> /p %CYI_CERT_PASSWORD% /tr http://timestamp.digicert.com /td SHA256 {file}`.
Le mot de passe reste dans l'environnement et n'apparaît pas dans la commande ; il ne doit pas contenir de
caractère spécial pour `cmd.exe` (`& | < > ^ %`). Le PFX est supprimé en fin de job.

## 4. Contrôles qui font échouer la publication

Tous faits par `cyinstall release` **avant** d'écrire le moindre fichier, sauf le premier :

- Le tag n'est pas un SemVer `vX.Y.Z` (workflow).
- Manifeste invalide (`cyinstall manifest validate`).
- Le CHANGELOG n'a pas de section pour la version.
- La version n'est pas supérieure à celle de la release précédente. La précédente est la plus haute version
  **inférieure** à celle publiée (SemVer, pas la plus récente par date) : un correctif d'une ancienne branche
  (1.2.5 après 1.3.0) suit 1.2.4. Il n'est alors pas marqué *Latest* (`--latest=false`), pour que le canal
  stable des installations en 1.3.0 ne pointe pas sur lui. Vérifié par `tools/check_schema.py` (étape exécutée
  avec un faux `gh` sur plusieurs historiques).
- `app.id` différent de celui de la release précédente (l'id ne change jamais).
- `signing.publisher_key` ne correspond pas à la clé privée fournie.
- La plateforme n'est pas dans `platforms.windows.archs`.
- L'artefact contient un dossier `_cyinstall/` ou `_hooks/` (réservés).
- `main_executable` absent de l'artefact.
- La commande de signature échoue sur un exécutable.
- Le moteur téléchargé ne correspond pas à son `SHA256SUMS.txt`.

## 5. Releases multiplateformes (plus tard)

Chaque plateforme est un appel au workflow avec son propre `platform`. Un dernier job `finalize` fusionnera les
sections `assets` de chaque plateforme dans un seul `update.json`, le signera, puis publiera la release.
En v1 (Windows seul), `package` publie directement.

## 6. Repo CyInstaller lui-même

- `build.yml` : à chaque push et pull request, compile, lance `ctest` (unitaires et bout en bout en bac à sable),
  vérifie les workflows et le schéma (`tools/check_schema.py`), puis le test d'interface (informatif sur les
  runners hébergés, captures gardées 7 jours).
- `release.yml` : sur tag `vX.Y.Z` (qui doit correspondre à `VERSION` du `CMakeLists.txt`), compile et teste sous
  Windows et sous Linux (dans un conteneur AlmaLinux 8, glibc 2.28, `tools/build_linux_portable.sh`, puis essai sur
  Debian 12, Fedora et Arch avec `tests/distros/run.py`), puis publie dans une seule release
  `cyinstall-win-x64.zip` (`cyinstall.exe` + `cyinstall-ui.exe`), `cyinstall-linux-x64.zip` et
  `cyinstall-linux-arm64.zip` (`cyinstall` + `cyinstall-ui`, l'arm64 construit sur un runner arm64),
  `cyinstaller.schema.json`, `cyinstall_client.hpp` et `SHA256SUMS.txt`.
- `package.yml` : le workflow réutilisable décrit ici. Les apps l'appellent par tag majeur (`@v1`) : le tag `v1`
  doit être déplacé sur chaque release compatible de CyInstaller.

`tools/check_schema.py` (`pip install pyyaml jsonschema`) vérifie la structure des workflows, que le modèle d'app
n'utilise que des entrées connues de `package.yml`, que le schéma accepte tous les manifestes connus (exemples de la
doc, modèle, manifestes des tests) et refuse 15 erreurs typiques ; avec `--engine`, chaque manifeste accepté est
aussi validé par `cyinstall manifest validate`.
