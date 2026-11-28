---
id: security
title: Signature et sécurité de l’installation
description: Gérer les clés de l’éditeur, vérifier les mises à jour et comprendre la portée des protections.
section: Développeurs
parent: quickstart
order: 150
sourceRevision: 2
previous: publishing
next:
---

## Clés de l’éditeur {#keys}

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
