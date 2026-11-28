---
id: security
title: Signature et sécurité de l’installation
description: Gérer les clés de l’éditeur, vérifier les mises à jour et comprendre la portée des protections.
section: Développeurs
parent: quickstart
order: 150
sourceRevision: 4
previous: publishing
next:
---

## Clés de l’éditeur {#keys}

Cette section décrit le mode Ed25519 d’origine. Commencez par [choisir le mode de vérification](#trust-modes) pour Sigstore, une autorité racine séparée, KMS ou les mises à jour GitHub sans clé. La politique choisie s’applique aux installations, aux copies portables autonomes et aux mises à jour `.deb` par CyInstaller.

`cyinstall keygen` crée une clé publique Ed25519 et une graine privée de 32 octets. Le format public est `ed25519:` suivi de base64 ; le fichier privé utilise le préfixe `ed25519-secret:`. Distribuez uniquement la clé publique dans `signing.publisher_key`. Gardez la clé privée dans un emplacement externe protégé et dans le secret de signature du workflow.

`update.json.sig` signe les octets exacts de `update.json`. Modifier les espaces après signature l’invalide. Les empreintes du document signé couvrent le manifeste, le payload et les fichiers du moteur. Un fichier d’empreintes seul ne permet pas d’identifier l’éditeur d’une mise à jour.

À la première installation, le manifeste embarqué ou fourni établit la clé publique de confiance. Distribuez le setup initial par un canal fiable. Les mises à jour suivantes sont vérifiées avec la clé déjà enregistrée dans l’installation, pas avec une clé de remplacement annoncée par un nouveau manifeste non vérifié.

## Effectuer une rotation volontaire {#rotation}

Créez la nouvelle paire, modifiez la clé publique du manifeste et construisez avec la nouvelle clé de signature et l’ancienne clé privée :

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --key ../new-keys/publisher.key --rotate-from ../old-keys/publisher.key --previous out/v1.0.0/update.json
```

La release contient des maillons signés `key_rotations`. Conservez la chaîne dans les releases suivantes pour permettre aux installations qui sautent une version de valider la nouvelle clé. Une nouvelle clé publique sans rotation autorisée est refusée. Perdre l’ancienne clé privée empêche de signer une rotation ordinaire depuis cette clé.

## Téléchargements et archives {#downloads}

Les téléchargements applicatifs exigent HTTPS et utilisent les hôtes GitHub autorisés, redirections comprises. Les installeurs de prérequis peuvent venir d’autres hôtes HTTPS, avec leur propre vérification. Une source locale `file:` est réservée aux essais en bac à sable.

Les payloads sont vérifiés avec leur empreinte et taille attendues avant extraction ; ceux du cache sont revérifiés avant utilisation. L’extraction ZIP refuse les chemins absolus/d’évasion et les liens symboliques. La préparation et les reçus encadrent les fichiers remplacés. Les fichiers applicatifs modifiables et les fichiers ajoutés par l’utilisateur reçoivent un traitement distinct.

## Droits, hooks et suppression {#rights}

Sur Windows, le dossier d’état machine doit être protégé contre les écritures des comptes ordinaires. Un dossier d’état préexistant non protégé est mis de côté au lieu d’être considéré comme fiable pour une opération élevée ; un dossier protégé est établi avant utilisation de cet état. Conservez les clés privées de signature séparément de ces dossiers d’exécution.

L’installation personnelle est le choix par défaut. Une installation partagée et certains prérequis nécessitent une élévation. Sur Windows, les écritures de l’état machine sont restreintes ; les préférences personnelles de mise à jour restent modifiables sans élévation. Linux utilise le mécanisme d’élévation pris en charge et préserve les dossiers personnels du compte appelant lorsqu’il agit pour ce compte.

Les hooks sont des programmes fournis par l’éditeur, pas un langage de script isolé. Examinez leurs arguments, droits et politiques d’échec. La désinstallation complète applique des règles de chemins et de catégories ; elle ne doit pas servir à s’attribuer de grands dossiers personnels.

La signature Ed25519 des mises à jour et Authenticode sur Windows sont distinctes. Le workflow peut signer les binaires Windows avec un certificat fourni par l’éditeur. Aucun des deux mécanismes ne prouve que le code ou les hooks sont inoffensifs.

## Choisir le mode de vérification {#trust-modes}

Dans **Mises à jour et signature** du Studio, sélectionnez le mode, puis **Local** ou **GitHub Actions** comme lieu de signature. Ce sont deux choix distincts : Actions peut conserver un secret Ed25519, utiliser l’identité OIDC Sigstore ou accéder à un KMS. La génération seule ne lance aucun travail distant. Un manifeste sans `signing.mode` conserve Ed25519.

| `signing.mode` | L’éditeur utilise | L’application installée/portable vérifie avec |
| --- | --- | --- |
| `sigstore` | cosign et une identité OIDC ; aucune clé de signature permanente | Identité exacte du certificat, émetteur, racines publiques embarquées et preuve de transparence |
| `ed25519` | La clé privée de release existante, propre à l’application | Clé publique fixée et éventuels liens de rotation autorisés |
| `root` | Une clé racine séparée autorise les clés Ed25519 de release | Clé publique racine fixée et autorisation racine signée encore valide |
| `cosign` | Clé cosign chiffrée ou référence KMS prise en charge | Clé publique PEM fixée ; aucun accès KMS pour l’utilisateur |
| `github` | Aucune clé de signature ni cosign | Dépôt GitHub configuré en HTTPS et empreintes des fichiers |

Le premier installateur de confiance établit cette politique. Une mise à jour ordinaire ne peut modifier son mode, sa racine, sa clé PEM, son identité de certificat ou son émetteur. Un nouvel installateur de confiance est nécessaire pour changer cette autorité. Une signature invalide ne déclenche jamais de repli sans signature. Protégez la distribution initiale dans tous les modes. Une empreinte GitHub vérifie la cohérence du fichier, pas une identité d’éditeur indépendante : qui contrôle le dépôt peut remplacer les fichiers et leurs empreintes ensemble.

## Sigstore / cosign sans clé permanente {#sigstore}

Utilisez le **binaire officiel cosign v3.1.4 approuvé par le moteur**, pour le système et l’architecture cibles. Un autre build ou une autre version nécessite une mise à jour revue du moteur avec de nouvelles empreintes approuvées. Téléchargez-le depuis les [releases officielles](https://github.com/sigstore/cosign/releases) et vérifiez son empreinte. CLI, Studio et installateurs utilisent cet exécutable externe ; CMake ne le télécharge ni ne l’embarque automatiquement. Sélectionnez son chemin dans le Studio ou avec `release --cosign`. Il est embarqué avec sa licence Apache-2.0 pour permettre la vérification autonome dans l’application. Sa taille augmente sensiblement celle des installateurs et archives portables.

Avant **chaque exécution de cosign**, y compris `--version`, export de clé publique, signature, récupération des racines et vérification des updates, CyInstaller compare la taille complète et le SHA-256 au catalogue intégré dans son exécutable. Un binaire modifié, tronqué, resigné ou non approuvé est refusé avec le code d’intégrité `4`, sans exécution ; un fichier de hash à côté de cosign ou une valeur du manifeste/de l’environnement ne peut pas l’autoriser. Ce contrôle couvre les installations classiques, les paquets Debian et les copies portables, y compris les updates préparées hors ligne. Sous Windows, le fichier vérifié et son chemin sont verrouillés pendant son exécution ; sous Linux, les octets vérifiés sont exécutés depuis un fichier mémoire anonyme scellé, nécessitant `/proc` et le support memfd/scellement du noyau. Tout échec de préparation de cette exécution protégée bloque l’opération. Les données applicatives restent inchangées lors du refus. Restaurez le binaire approuvé depuis un installateur/une archive de confiance. N’appliquez pas la signature Authenticode de l’éditeur applicatif à cosign : ses octets officiels doivent rester identiques. Ce contrôle suppose que le moteur CyInstaller lui-même reste fiable.

Le manifeste contient uniquement l’identité **exacte** attendue et l’émetteur HTTPS. Exemple pour un workflow GitHub sur `main` :

```json
"signing": {
  "mode": "sigstore",
  "certificate_identity": "https://github.com/OWNER/APP/.github/workflows/sign-release.yml@refs/heads/main",
  "certificate_oidc_issuer": "https://token.actions.githubusercontent.com"
}
```

Remplacez dépôt, workflow et référence par l’identité réelle du signataire. Une connexion OIDC personnelle locale a une autre identité/un autre émetteur qu’Actions : choisissez l’identité d’édition avant de distribuer le premier installateur. Elles ne sont pas interchangeables. Le Studio demande un consentement explicite pour la connexion locale et le journal public de transparence.

```sh
cyinstall trust sigstore-root --cosign /tools/cosign --out /tools/sigstore-trusted-root.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/linux-x64 --version 1.0.0 --out out/v1.0.0 --cosign /tools/cosign --trusted-root /tools/sigstore-trusted-root.json --allow-sigstore-login
```

La première commande récupère les racines publiques via les métadonnées TUF authentifiées de cosign. Conservez ce JSON avec le vérificateur ; ne le remplacez jamais par un fichier de secrets. La signature nécessite les services d’identité/transparence. La vérification utilise les racines embarquées et le bundle `update.json.sig`, en contrôlant identité, émetteur et transparence. Les mises à jour préparées peuvent être vérifiées/appliquées hors ligne ; l’utilisateur n’a besoin ni de connexion OIDC ni des secrets de l’éditeur. Préparez l’ensemble complet en ligne avant l’application hors ligne. Révisez les racines et le vérificateur lorsque les éléments publics de confiance évoluent. Voir [signature de fichiers](https://docs.sigstore.dev/cosign/signing/signing_with_blobs/) et [vérification](https://docs.sigstore.dev/cosign/verifying/verify/).

## Autorité racine et clés de release séparées {#root}

Ce mode facultatif utilise une clé racine distincte **par application**. Elle signe un document public liant l’identifiant applicatif, une version strictement croissante, une expiration et au maximum 32 clés publiques de release autorisées. La clé de release signe `update.json` ; la racine n’est pas nécessaire à chaque compilation. Conservez son secret séparément de la clé active et gardez une sauvegarde récupérable. Le stockage reste votre choix ; le Studio ne fournit pas de coffre de secrets.

```sh
cyinstall keygen --role root --out /protected/myapp-root
cyinstall keygen --out /protected/myapp-release
cyinstall trust authorize --app example.myapp --key /protected/myapp-root/root.key --allow-key PUBLIC_RELEASE_KEY --version 1 --days 30 --out .cyinstaller/cyinstaller-trust.json
```

Placez `root.pub` dans `signing.root_key` et `publisher.pub` dans `signing.publisher_key`, avec `mode: "root"`. Remplacez `PUBLIC_RELEASE_KEY` par cette clé publique complète. Utilisez `release --root-policy .cyinstaller/cyinstaller-trust.json --key /protected/myapp-release/publisher.key`. Le Studio propose les mêmes commandes de génération, renouvellement, liste autorisée et révocation. Le projet conserve les chemins/documents publics seulement ; chemins privés, mots de passe et références KMS restent des paramètres de session.

Publiez ou renouvelez le document public séparément :

```sh
cyinstall trust publish --manifest .cyinstaller/cyinstaller.json --policy .cyinstaller/cyinstaller-trust.json
```

La CLI GitHub authentifiée maintient une **prerelease** publiée `cyinstaller-trust`, fichier `cyinstaller-trust.json`, sans consommer de minutes Actions. Conservez-la modifiable et ne la marquez jamais Latest. Les releases applicatives peuvent rester immuables. Les vérifications en ligne récupèrent ce document indépendamment du tag applicatif. Pour remplacer une clé de release compromise, autorisez la nouvelle clé dans une version supérieure, retirez l’ancienne, publiez cette politique et signez les nouvelles releases avec la nouvelle clé. Conservez d’anciennes clés uniquement si leurs releases doivent rester fiables. `--revoke-all` crée explicitement une liste vide. Renouvelez avant expiration ; le Studio propose une validité de 1 à 365 jours.

Le client mémorise la plus haute version valide observée même lorsqu’elle refuse la release proposée. Une ancienne version ne peut annuler une révocation connue, y compris après déplacement du portable ou rollback applicatif. Un client hors ligne découvre la révocation à sa prochaine vérification en ligne ; l’expiration limite la durée d’une autorisation figée. Une clé révoquée empêche aussi la réparation depuis son ancienne release. Le changement de clé racine, les signatures à seuil et la délégation complète TUF ne sont pas implémentés ; remplacer la racine demande un nouvel installateur de confiance. Protégez cette clé contre la perte et la compromission.

```diagram
{"type": "flow", "title": "Autorisation et signature séparées", "nodes": [{"id": "root", "label": "Clé racine", "x": 0, "y": 0}, {"id": "policy", "label": "Autorisation publique", "x": 340, "y": 0}, {"id": "leaf", "label": "Clé de release", "x": 0, "y": 180}, {"id": "release", "label": "Release signée", "x": 340, "y": 180}, {"id": "client", "label": "Application installée / portable", "x": 680, "y": 90}], "edges": [{"from": "root", "to": "policy", "label": "Autorise / révoque"}, {"from": "leaf", "to": "release", "label": "Signe"}, {"from": "policy", "to": "client", "label": "Contrôle les clés"}, {"from": "release", "to": "client", "label": "Vérifie la signature"}], "description": "La racine autorise les clés de release ; les utilisateurs vérifient les documents publics et les signatures, sans recevoir les secrets."}
```

## Clés cosign chiffrées et KMS {#kms}

Choisissez `signing.mode: "cosign"` et placez le **PEM public**, avec ses retours à la ligne, dans `signing.cosign_public_key`. Dans le Studio, sélectionnez pour la session une clé privée cosign chiffrée ou une référence de fournisseur, ou utilisez `--cosign-key`. cosign prend notamment en charge `awskms://`, `gcpkms://`, `azurekms://`, `hashivault://`, `openbao://`, `ovhcloud://` et `k8s://` ; respectez la syntaxe complète et l’authentification documentées du fournisseur. Permissions, fédération et éventuels coûts restent une configuration d’éditeur. Voir la [gestion des clés cosign](https://docs.sigstore.dev/cosign/key_management/overview/).

Exportez la clé publique correspondante avec `cosign public-key --key PROVIDER_REFERENCE` (aussi disponible dans le Studio), puis copiez uniquement son PEM dans le manifeste. `COSIGN_PASSWORD` fournit le mot de passe d’une clé locale chiffrée ; le Studio propose aussi un remplacement masqué pour la session. Aucune clé privée, aucun mot de passe ni référence cloud n’est sérialisé dans le projet, le manifeste ou le reçu. Gardez les fichiers privés locaux hors du projet, des sources applicatives et des sorties.

CyInstaller signe un bundle de fichier au nouveau format et le vérifie directement avec la clé publique fixée. Ce mode ne revendique **aucune vérification de transparence** ; le mode Sigstore contrôle identité et transparence. L’authentification KMS intervient uniquement à la publication. Les utilisateurs disposent de la clé publique et du cosign embarqué, sans identifiants cloud. Remplacer la clé publique KMS demande un nouvel installateur de confiance ; la rotation déléguée du mode racine concerne les clés Ed25519 de release, pas des clés KMS arbitraires.

## Mises à jour GitHub sans clé de signature {#github}

Utilisez `"signing": {"mode": "github"}`. Aucune clé privée, aucun `.sig`, exécutable cosign ou connexion d’identité n’est nécessaire. Schéma du manifeste, identifiant applicatif, source HTTPS, tailles et SHA-256 restent vérifiés pour les installations, portables et `.deb`. Protégez l’accès au dépôt et les installateurs initiaux. Ce choix donne explicitement autorité au dépôt GitHub sur les mises à jour ; il ne peut être activé par affaiblissement d’une installation déjà signée. OpenPGP pour le dépôt APT facultatif et Authenticode Windows restent des options séparées.
