# 09 — Sécurité et signature

> Note technique du parcours Ed25519 initial. Pour les modes actuels (Sigstore/cosign, racine, KMS, GitHub sans clé) et la signature Actions facultative : [manuel français](../Documentation/Documentation.html#/fr/security/trust-modes) · [English manual](../Documentation/Documentation.html#/en/security/trust-modes).

Un installeur s'exécute avec les droits de l'utilisateur, parfois de l'administrateur, et remplace des exécutables :
c'est une cible. Les règles ci-dessous sont **non négociables** dans le moteur.

## 1. Transport

- **HTTPS uniquement.** Aucune URL `http://` n'est suivie, même par redirection.
- Fichiers d'app (manifeste, `update.json`, payload, moteur) : hôtes autorisés
  `github.com`, `api.github.com`, `objects.githubusercontent.com`, `release-assets.githubusercontent.com`
  (liste maintenue dans le moteur). Toute redirection vers un autre hôte est refusée.
- Prérequis : hôtes libres, mais vérification obligatoire ([06 §2](06-prerequisites.md#verify--vérification-avant-exécution)).
- Proxy système respecté (WinHTTP).

## 2. Intégrité

- Chaque fichier téléchargé est vérifié (**SHA-256 et taille**) avant toute utilisation, contre `update.json`.
- Les téléchargements vont dans le cache de l'état local, sous un nom temporaire ; ils ne sont renommés qu'après vérification.
- Le payload et le moteur de la release sont revérifiés (SHA-256) juste avant utilisation : la marque `.verified` posée
  au téléchargement ne suffit pas. Un fichier modifié dans le cache est supprimé et l'opération échoue (code `4`).
- Installation machine : `%ProgramData%\CyInstaller` est créé avec un descripteur réservé aux administrateurs (propriétaire
  `Administrators`). S'il a été **créé à l'avance par un compte sans droits** (tout utilisateur peut créer un dossier dans
  `%ProgramData%`), il est mis de côté (`CyInstaller.untrusted-…`) et jamais lu : un journal ou un reçu qu'il contient ne
  peut pas être rejoué avec des droits élevés. Le moteur d'une release utilisé par une opération élevée est extrait dans
  ce cache protégé, pas dans `%TEMP%`.
- Extraction zip : refus des chemins absolus, des `..`, des liens symboliques, des noms réservés Windows (`CON`, `NUL`…)
  et de tout chemin qui sortirait du dossier de staging (*zip slip*).

## 3. Signature des mises à jour (ed25519) — **dès la v1**

Le hash protège contre un téléchargement corrompu, pas contre un `update.json` remplacé. La signature, si.

- **Une paire de clés par éditeur** (une seule pour toutes tes apps), générée avec `cyinstall keygen`.
- **Clé privée** : uniquement dans un secret GitHub de l'organisation/compte (`CYINSTALLER_SIGNING_KEY`), plus une copie
  de sauvegarde hors ligne. Jamais dans un repo.
- **Clé publique** : dans `signing.publisher_key` de chaque manifeste.
- Le CI signe les octets exacts de `update.json` → `update.json.sig` (signature en base64, une ligne).
- `update.json` contient les hash de tous les autres fichiers : signer ce seul fichier protège toute la release.
- Algorithme : **Ed25519 standard** (RFC 8032, SHA-512), via Monocypher ; vérifié contre le vecteur de test de la RFC.
  Une signature produite par un autre outil Ed25519 (OpenSSL, libsodium, Python) est donc acceptée.

Formats :

| Élément | Format |
|---------|--------|
| Clé publique | `ed25519:` + base64 des 32 octets |
| Clé secrète | `ed25519-secret:` + base64 de la graine de 32 octets (fichier `publisher.key` ou variable `CYINSTALLER_SIGNING_KEY`) |
| Signature | base64 des 64 octets, une ligne (`update.json.sig`) |

### Confiance

- À la **première installation**, la clé vient du manifeste embarqué dans le setup (ou téléchargé) ; elle est
  enregistrée dans le reçu (`publisher_key`).
- Ensuite, **chaque** `update.json` doit être signé par la clé du reçu. Un manifeste de nouvelle version qui
  annonce une autre clé est ignoré pour la vérification.
- **Rotation de clé** : voir ci-dessous.
- **Mode test** : la variable `CYI_RELEASES_DIR` (releases lues dans un dossier local au lieu de GitHub) n'est prise
  en compte qu'en bac à sable (`CYI_SANDBOX`). Hors bac à sable, la source est toujours GitHub en HTTPS.
- **Clé compromise ou perdue** : les utilisateurs devront réinstaller avec un nouveau setup (limite assumée).
  D'où l'importance de la sauvegarde hors ligne.

### Rotation de clé

Pour changer de clé (clé exposée, changement de poste de publication), l'éditeur publie une release signée par la
**nouvelle** clé avec `cyinstall release --rotate-from <ancienne clé secrète>`. `update.json` contient alors la chaîne :

```json
"key_rotations": [
  { "from": "ed25519:<ancienne>", "to": "ed25519:<nouvelle>", "signature": "<base64>" }
]
```

- `signature` est la signature, par la clé `from`, du texte
  `cyinstaller-key-rotation/v1\n<app_id>\n<from>\n<to>` : un maillon est lié à l'application.
- Le moteur part de la clé du reçu et suit les maillons **correctement signés** (`from` = clé de confiance courante) ;
  `update.json` doit être signé par la clé atteinte. Un maillon falsifié est ignoré, donc la signature échoue (code `4`).
- La chaîne est recopiée dans toutes les releases suivantes : une installation qui a sauté la release de rotation la
  suit quand même. Après une mise à jour réussie, le reçu garde la nouvelle clé.
- `release` refuse un changement de `signing.publisher_key` sans `--rotate-from` quand le `update.json.sig` précédent
  est disponible.
- Limites : une clé **perdue** ne peut pas signer de maillon (réinstallation avec un nouveau setup) ; un setup hors ligne
  plus récent signé par une nouvelle clé ne met pas à jour une installation de l'ancienne clé (passer par `update`).

### Rétrogradation

Un `update.json` de version inférieure ou égale à la version installée n'est jamais appliqué automatiquement (attaque
par rejeu d'une ancienne version vulnérable) : `update` répond « à jour ». Une version plus ancienne s'installe
seulement sur demande explicite : `update --version <x.y.z> --allow-downgrade` (le `update.json` de cette version reste
vérifié avec la clé de l'éditeur), le choix « Installer cette version plus ancienne » d'un setup, ou le `rollback`
local.

## 4. Signature de code Authenticode — **prévue, pas encore disponible**

Sans certificat, SmartScreen affiche « Windows a protégé votre ordinateur » au **premier** lancement d'un setup
téléchargé par un navigateur, et certains antivirus peuvent se montrer méfiants. Les fichiers téléchargés par le moteur
lui-même (mises à jour) ne portent pas la marque « provenant d'Internet » et ne déclenchent pas SmartScreen.

Ce qui est prévu dès maintenant pour l'ajouter sans rien changer d'autre :

| Élément | Emplacement prévu |
|---------|-------------------|
| Étape CI `sign-windows` | Dans le workflow réutilisable ([10](10-ci-pipeline.md)), exécutée **uniquement si** le secret `WINDOWS_SIGNING_CERT` (ou la configuration Azure Trusted Signing) existe. Sinon : ignorée avec un avertissement dans le résumé. |
| Fichiers signés | `cyinstall.exe`, `cyinstall-ui.exe`, `*-setup.exe`, `*-websetup.exe` ; optionnellement les exe de l'app (`sign_app_binaries: true`). |
| Ordre | Signer les exe de l'app → construire le payload → signer le moteur → `pack` → signer le setup → calculer les hash → `update.json` → signature ed25519. |
| Payload du setup | Embarqué comme **ressource PE** (`RCDATA`), pas ajouté en fin de fichier : compatible avec la signature Authenticode. |
| Vérification à l'exécution | Champ prévu `signing.authenticode_publisher` dans le manifeste. Quand il est renseigné, le moteur vérifie aussi la signature Authenticode du nouveau moteur et des exe de l'app avant de les lancer. Absent = non vérifié. |

Options possibles le moment venu : certificat OV classique, ou **Azure Trusted Signing** (abonnement mensuel, sans
clé matérielle, intégration GitHub Actions simple).

## 5. Règles de suppression sûres

Tout chemin à supprimer (catégories de `paths`, `legacy.delete_path`, `install_dir`) passe par ce contrôle.
Un chemin refusé n'est **jamais** supprimé ; l'opération continue avec un avertissement.

Refusé si le chemin résolu (après résolution des liens et jonctions) :
- est la racine d'un volume, ou un dossier système (`%WINDIR%`, `%ProgramFiles%`, `%ProgramFiles(x86)%`, `%ProgramData%`) ;
- est **exactement** un dossier connu : profil utilisateur, `%APPDATA%`, `%LOCALAPPDATA%`, `%LOCALAPPDATA%\Programs`,
  Documents, Bureau, Téléchargements, Menu Démarrer… (on supprime un sous-dossier, jamais le dossier connu lui-même) ;
- est un parent de l'un de ces dossiers ;
- se trouve **moins de deux niveaux** sous un dossier connu sans qu'un de ses éléments contienne `{app.name}`, `{app.file_name}`
  ou `{app.id}` (comparaison insensible à la casse, sous-chaîne : `MonApp Old` contient `MonApp`)
  (ex. `{appdata}/Foo` refusé ; `{appdata}/MonApp Old` et `{appdata}/CyberAlien/Foo` acceptés) ;
- contient une variable non résolue ou vide.

Les liens symboliques et jonctions rencontrés pendant une suppression récursive sont **supprimés en tant que liens**,
jamais suivis.

**Registre** (`legacy.delete_registry`) : une clé est refusée si elle a moins de trois niveaux (`HKCU/Software/X` est le
minimum), ou moins de six sous `Software/Microsoft` (`.../CurrentVersion/Uninstall/<x>` est accepté, pas `.../CurrentVersion`).

## 6. Exécution

- Les hooks et installeurs de prérequis sont lancés avec un chemin absolu, jamais via le `PATH` (sauf détection `command`).
- Le moteur charge ses DLL système depuis `System32` uniquement (`SetDefaultDllDirectories`), pour éviter le
  détournement de DLL depuis le dossier de téléchargement.
- Le processus élevé (prérequis, scope `machine`) n'exécute qu'un plan de fichiers déjà vérifiés, qu'il revérifie.
- Les journaux ne contiennent ni jetons ni contenu de fichiers d'options de type secret (aucun type secret en v1).
