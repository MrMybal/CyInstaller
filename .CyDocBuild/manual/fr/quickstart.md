---
id: quickstart
title: Distribuer votre première application
description: Préparer un manifeste, créer les clés de signature et générer une release locale complète.
section: Développeurs
order: 100
sourceRevision: 1
---

## Préparer les fichiers {#prepare}

Compilez [CyInstaller](doc:build), puis gardez `cyinstall` et `cyinstall-ui` ensemble. Compilez votre application dans un dossier propre comme `dist/win-x64`. Son contenu devient la racine de l’installation ; n’ajoutez pas de dossier d’application englobant. `_cyinstall/` et `_hooks/` sont réservés au moteur.

Copiez le manifeste, le workflow et le changelog du dossier `templates/` du dépôt dans celui de votre application. Adaptez tous les champs propres à l’application. Pour une première release locale, le manifeste et le changelog suffisent ; la publication GitHub vient ensuite.

## Fixer l’identité et la signature {#identity}

Choisissez un `app.id` permanent en minuscules, comme `example.demo`. Conservez-le entre les versions et plateformes d’une même application. Renseignez `app.name`, `app.publisher`, `source.github` et l’exécutable principal de chaque plateforme. Une source telle que `example/DemoApp` est illustrative : utilisez le véritable dépôt de votre application lors de la publication.

Générez une paire de clés dans un dossier privé hors du dépôt des sources :

```sh
cyinstall keygen --out ../demo-signing-keys
```

Recopiez la clé publique de `publisher.pub` dans `signing.publisher_key`. Gardez `publisher.key` privé et sauvegardez-le. Ne placez pas de clé fictive dans un manifeste destiné à une release. Voir la [gestion des clés](doc:security#keys).

## Valider et construire une release {#release}

Préparez une section de changelog telle que `## [1.0.0] - 2026-11-25`, avec les changements de cette version. Lancez ensuite :

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0 --key ../demo-signing-keys/publisher.key
```

Sur Linux, utilisez le moteur Linux et le dossier de votre compilation Linux, par exemple `dist/linux-x64`, avec `--platform linux-x64` si vous sélectionnez explicitement cette cible. Un moteur Windows ne peut pas fabriquer un setup Linux en changeant son extension.

La sortie contient le payload, le manifeste, `update.json` signé, l’archive du moteur, les setups hors ligne/en ligne et `SHA256SUMS.txt`. Examinez la sortie pour votre plateforme et essayez le setup hors ligne avec des données de démonstration avant de le publier.

## Construire uniquement un setup {#pack}

Si le payload existe déjà :

```sh
cyinstall pack --manifest .cyinstaller/cyinstaller.json --payload DemoApp-1.0.0-win-x64.zip --version 1.0.0 --out DemoApp-1.0.0-win-x64-setup.exe
```

`pack --online` produit un setup en ligne. Pour une release complète, `release` est généralement plus simple : il calcule les empreintes des fichiers et signe le manifeste de mise à jour en une opération. Poursuivez avec la [publication des releases](doc:publishing) et l’[intégration dans une application](doc:integration).
