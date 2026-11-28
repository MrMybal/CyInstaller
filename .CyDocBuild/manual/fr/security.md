---
id: security
title: Signature et sécurité de l’installation
description: Gérer les clés de l’éditeur, vérifier les mises à jour et comprendre la portée des protections.
section: Développeurs
parent: quickstart
order: 150
sourceRevision: 7
previous: publishing
next:
---

## Clés de l’éditeur {#keys}

Cette section décrit le mode Ed25519 facultatif. Les nouveaux projets Studio utilisent le mode GitHub et n’exigent aucune clé ; commencez par [choisir le mode de vérification](#trust-modes) pour comparer les trois choix. La politique choisie s’applique aux installations, aux copies portables autonomes et aux mises à jour `.deb` par CyInstaller.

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

Dans **Mises à jour et signature** du Studio, sélectionnez le mode, puis **Local** ou **GitHub Actions** comme lieu de signature. Ce sont deux choix distincts : dans les modes signés, Actions peut conserver la clé de release Ed25519 comme secret du dépôt. La vérification est intégrée au moteur ; rien d’autre n’est embarqué avec l’application. La génération seule ne lance aucun travail distant. Un nouveau projet Studio démarre en mode GitHub sans clé : il se valide et se génère sans aucune clé, et créer une clé de release plus tard le fait passer en Ed25519. Un manifeste sans `signing.mode` conserve Ed25519.

| `signing.mode` | L’éditeur utilise | L’application installée/portable vérifie avec |
| --- | --- | --- |
| `ed25519` | Une clé privée de release propre à l’application, que vous conservez | Clé publique fixée et éventuels liens de rotation autorisés |
| `root` | Une clé racine séparée autorise les clés Ed25519 de release | Clé publique racine fixée et autorisation racine signée encore valide |
| `github` | Aucune clé de signature | Dépôt GitHub configuré en HTTPS et empreintes des fichiers |

Le premier installateur de confiance établit cette politique ; un setup en ligne vérifie la release qu’il télécharge avec la politique avec laquelle il a été construit, quoi que cette release annonce. Une mise à jour ordinaire ne peut modifier ni le mode, ni la racine, ni la clé, à une exception près, qui ne fait que renforcer la vérification : une installation en mode GitHub [adopte une politique signée](doc:security#start-signing). Tout autre changement d’autorité demande un nouvel installateur de confiance. Une signature invalide ne déclenche jamais de repli sans signature. Protégez la distribution initiale dans tous les modes. Une empreinte GitHub vérifie la cohérence du fichier, pas une identité d’éditeur indépendante : qui contrôle le dépôt peut remplacer les fichiers et leurs empreintes ensemble.

## Autorité racine et clés de release séparées {#root}

Ce mode facultatif utilise une clé racine distincte **par application**. Elle signe un document public liant l’identifiant applicatif, une version strictement croissante, une expiration et au maximum 32 clés publiques de release autorisées. La clé de release signe `update.json` ; la racine n’est pas nécessaire à chaque compilation. Conservez son secret séparément de la clé active et gardez une sauvegarde récupérable. Le stockage reste votre choix ; le Studio ne fournit pas de coffre de secrets.

```sh
cyinstall keygen --role root --out /protected/myapp-root
cyinstall keygen --out /protected/myapp-release
cyinstall trust authorize --app example.myapp --key /protected/myapp-root/root.key --allow-key PUBLIC_RELEASE_KEY --version 1 --days 30 --out .cyinstaller/cyinstaller-trust.json
```

Placez `root.pub` dans `signing.root_key` et `publisher.pub` dans `signing.publisher_key`, avec `mode: "root"`. Remplacez `PUBLIC_RELEASE_KEY` par cette clé publique complète. Utilisez `release --root-policy .cyinstaller/cyinstaller-trust.json --key /protected/myapp-release/publisher.key`. Le Studio propose les mêmes commandes de génération, renouvellement, liste autorisée et révocation. Le projet conserve les chemins/documents publics seulement ; les chemins des clés privées restent des paramètres de session.

Publiez ou renouvelez le document public séparément :

```sh
cyinstall trust publish --manifest .cyinstaller/cyinstaller.json --policy .cyinstaller/cyinstaller-trust.json
```

La CLI GitHub authentifiée maintient une **prerelease** publiée `cyinstaller-trust`, fichier `cyinstaller-trust.json`, sans consommer de minutes Actions. Conservez-la modifiable et ne la marquez jamais Latest. Les releases applicatives peuvent rester immuables. Les vérifications en ligne récupèrent ce document indépendamment du tag applicatif. Pour remplacer une clé de release compromise, autorisez la nouvelle clé dans une version supérieure, retirez l’ancienne, publiez cette politique et signez les nouvelles releases avec la nouvelle clé. Conservez d’anciennes clés uniquement si leurs releases doivent rester fiables. `--revoke-all` crée explicitement une liste vide. Renouvelez avant expiration ; le Studio propose une validité de 1 à 365 jours. C’est cette autorisation publiée qui doit rester en cours de validité : une fois expirée, les mises à jour sont refusées jusqu’à son renouvellement. La copie embarquée dans un setup ou une release date de sa construction et peut expirer sans conséquence : l’installation et la mise à jour exigent seulement qu’elle soit authentique.

Le client mémorise la plus haute version valide observée même lorsqu’elle refuse la release proposée. Une ancienne version ne peut annuler une révocation connue, y compris après déplacement du portable ou rollback applicatif. Un client hors ligne découvre la révocation à sa prochaine vérification en ligne ; l’expiration limite la durée d’une autorisation figée. Une clé révoquée empêche aussi la réparation depuis son ancienne release. Le changement de clé racine, les signatures à seuil et la délégation complète TUF ne sont pas implémentés ; remplacer la racine demande un nouvel installateur de confiance. Protégez cette clé contre la perte et la compromission.

```diagram
{"type": "flow", "title": "Autorisation et signature séparées", "nodes": [{"id": "root", "label": "Clé racine", "x": 0, "y": 0}, {"id": "policy", "label": "Autorisation publique", "x": 340, "y": 0}, {"id": "leaf", "label": "Clé de release", "x": 0, "y": 180}, {"id": "release", "label": "Release signée", "x": 340, "y": 180}, {"id": "client", "label": "Application installée / portable", "x": 680, "y": 90}], "edges": [{"from": "root", "to": "policy", "label": "Autorise / révoque"}, {"from": "leaf", "to": "release", "label": "Signe"}, {"from": "policy", "to": "client", "label": "Contrôle les clés"}, {"from": "release", "to": "client", "label": "Vérifie la signature"}], "description": "La racine autorise les clés de release ; les utilisateurs vérifient les documents publics et les signatures, sans recevoir les secrets."}
```

## Mises à jour GitHub sans clé de signature {#github}

Utilisez `"signing": {"mode": "github"}`. Aucune clé privée ni aucun `.sig` ne sont nécessaires. Schéma du manifeste, identifiant applicatif, source HTTPS, tailles et SHA-256 restent vérifiés pour les installations, portables et `.deb` : une copie installée n’accepte que ce que sert le dépôt configuré. Protégez l’accès au dépôt et les installateurs initiaux, avec la double authentification sur le compte et, si elles sont disponibles, les releases immuables. Ce choix donne explicitement autorité au dépôt GitHub sur les mises à jour ; il ne peut être activé par affaiblissement d’une installation déjà signée. OpenPGP pour le dépôt APT facultatif et Authenticode Windows restent des options séparées.

## Commencer à signer plus tard {#start-signing}

Une application en mode GitHub peut passer à `ed25519` ou `root` sans réinstallation. Créez la paire de clés, gardez la clé privée hors du dépôt, placez la politique publique dans le manifeste et publiez une release signée comme d’habitude. Une copie installée en mode GitHub qui rencontre une release annonçant une politique signée vérifie cette release avec la clé annoncée (et, en mode racine, avec l’autorisation publiée), adopte la politique lorsque la mise à jour est appliquée, puis exige la signature pour toutes les mises à jour suivantes. Les copies qui sautent des versions l’adoptent à la première release signée qu’elles installent.

Le passage se fait dans un seul sens : une mise à jour ne peut jamais ramener une installation signée au mode GitHub, et les releases non signées sont refusées à partir de là. Tant qu’une copie ne s’est pas mise à jour, elle ne fait confiance qu’au dépôt : ce changement ne protège donc pas contre quelqu’un qui contrôle déjà le dépôt. Sauvegardez la clé privée avant de publier la première release signée : avec `ed25519`, la perdre empêche de mettre à jour les copies installées ; le mode `root` permet à une clé racine conservée séparément d’autoriser une clé de release de remplacement. Un retour arrière local vers une version antérieure au changement rétablit la politique GitHub de cette version jusqu’à la mise à jour suivante.

La recherche ou le téléchargement seuls n’adoptent pas la nouvelle politique : l’adoption intervient lorsque l’application de la mise à jour réussit. Joignez les métadonnées signées et leur preuve dans la même release complète ; gardez-les intactes après préparation d’une mise à jour hors ligne. En mode racine, fournissez une autorisation valide lors de la génération de la release ou du setup et maintenez le document de contrôle publié à jour pour les clients.
