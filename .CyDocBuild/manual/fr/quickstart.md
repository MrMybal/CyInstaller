---
id: quickstart
title: Distribuer votre première application
description: Générer une première release locale sans clé, puis ajouter la signature si nécessaire.
section: Développeurs
order: 100
sourceRevision: 5
previous: overview
next: app-adoption
---

**Objectif :** transformer une application déjà compilée en setup hors ligne, l’installer dans un dossier isolé et vérifier que CyInstaller la gère. Ce tutoriel crée des fichiers locaux ; il ne nécessite pas de publier une release GitHub. Les versions applicatives `1.0.0` et `1.1.0` ci-dessous sont des exemples, indépendants de la version `0.1.0` du moteur.

**Avant de commencer :** disposez d’une paire CLI/interface correspondante, d’une application exécutable sur cette plateforme, d’une identité applicative permanente et d’une destination d’installation d’essai. Utilisez des données de démonstration.

Ce parcours utilise le **mode GitHub sans clé**, choisi par défaut pour les nouveaux projets Studio. Aucune clé de signature, aucun workflow ni aucune minute Actions ne sont nécessaires. Dans le Studio, créez un projet, sélectionnez le dossier compilé et la version, puis **Valider → Générer**. Les étapes CLI ci-dessous produisent la même release. La signature Ed25519 est facultative ; une application en mode GitHub peut [commencer à signer plus tard](doc:security#start-signing) sans changer ses appels de mise à jour.

## Préparer les fichiers {#prepare}

Compilez [CyInstaller](doc:build), puis gardez `cyinstall` et `cyinstall-ui` ensemble. Compilez votre application dans un dossier propre comme `dist/win-x64`. Son contenu devient la racine de l’installation ; n’ajoutez pas de dossier d’application englobant. `_cyinstall/` et `_hooks/` sont réservés au moteur.

Copiez le manifeste et le changelog du dossier `templates/` du dépôt dans celui de votre application. Adaptez tous les champs propres à l’application. Un workflow est facultatif ; la publication GitHub vient ensuite.

**Résultat attendu :** `.cyinstaller/cyinstaller.json`, `CHANGELOG.md` et le dossier complet `dist/win-x64/` (ou l’équivalent Linux) existent. Exécutez d’abord l’application depuis ce dossier ; le paquetage ne fournit pas les fichiers d’exécution manquants.

## Fixer l’identité et choisir la vérification {#identity}

Choisissez un `app.id` permanent en minuscules, comme `example.demo`. Conservez-le entre les versions et plateformes d’une même application. Renseignez `app.name`, `app.publisher`, `source.github` et l’exécutable principal de chaque plateforme. Une source telle que `example/DemoApp` est illustrative : utilisez le véritable dépôt de votre application lors de la publication.

Pour ce tutoriel, remplacez tout l’objet `signing` du modèle par `{"mode":"github"}`. Ne retirez pas seulement `publisher_key` : un manifeste sans `signing.mode` sélectionne toujours Ed25519. Le mode GitHub fait confiance au dépôt configuré via HTTPS et contrôle les empreintes des fichiers ; il ne fournit pas de signature indépendante de l’éditeur.

**Alternative Ed25519 facultative :** pour signer dès maintenant, générez une paire de clés dans un dossier privé hors du dépôt des sources :

```sh
cyinstall keygen --out ../demo-signing-keys
```

Pour cette alternative, réglez `signing.mode` sur `ed25519` et recopiez la clé publique de `publisher.pub` dans `signing.publisher_key`. Gardez `publisher.key` privé et sauvegardez-le. Ajoutez `--key ../demo-signing-keys/publisher.key` aux deux commandes de release ci-dessous. Voir la [gestion des clés](doc:security#keys) pour Ed25519 et l’[autorité racine](doc:security#root) pour les clés de release déléguées.

**Résultat attendu :** le mode GitHub n’a aucune clé à conserver et se valide sans clé. Avec Ed25519, le manifeste contient seulement la valeur publique `ed25519:` ; la valeur privée `ed25519-secret:` reste hors du dépôt.

## Valider et construire une release {#release}

Préparez une section de changelog telle que `## [1.0.0] - 2026-11-25`, avec les changements de cette version. Lancez ensuite :

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

Sur Linux, utilisez le moteur Linux et le dossier de votre compilation Linux, par exemple `dist/linux-x64`, avec `--platform linux-x64` si vous sélectionnez explicitement cette cible. Un moteur Windows ne peut pas fabriquer un setup Linux en changeant son extension.

La sortie contient le payload, le manifeste, `update.json`, l’archive du moteur, les setups hors ligne/en ligne et `SHA256SUMS.txt`. Les modes signés produisent aussi `update.json.sig` ; le mode GitHub sans clé ne le produit pas. Examinez la sortie pour votre plateforme et essayez le setup hors ligne avec des données de démonstration avant de le publier.

## Construire uniquement un setup {#pack}

Si le payload existe déjà :

```sh
cyinstall pack --manifest .cyinstaller/cyinstaller.json --payload DemoApp-1.0.0-win-x64.zip --version 1.0.0 --out DemoApp-1.0.0-win-x64-setup.exe
```

`pack --online` produit un setup en ligne. Il vérifie la release téléchargée avec la politique embarquée lors de sa génération. Pour une release complète, `release` est généralement plus simple : il calcule les empreintes et ajoute la signature lorsqu’elle est activée. Poursuivez avec la [publication des releases](doc:publishing) et l’[intégration dans une application](doc:integration).

## Essayer la première installation hors ligne {#first-install}

```steps
{"items": [{"title": "Ouvrir le setup hors ligne généré", "body": "Utilisez le setup de `out/v1.0.0` pour votre plateforme, selon la page [installation](doc:install#start). Choisissez le périmètre personnel et une **nouvelle destination vide** autorisée par le manifeste.", "result": "L’assistant atteint le récapitulatif pour l’application et la version attendues.", "troubleshooting": "Un dossier non vide est refusé avant le nettoyage ancien. Choisissez une destination vide ; pour les utilisateurs existants, suivez la [migration de l’updater](doc:updater-migration#directory)."}, {"title": "Installer et démarrer l’application", "body": "Terminez l’assistant et lancez l’application installée depuis la destination choisie. Séparez ses données des données de production.", "result": "L’application démarre et son installation contient `_cyinstall/`, le moteur et les métadonnées d’installation.", "troubleshooting": "Si le démarrage échoue, vérifiez la compilation applicative et les prérequis. Gardez le journal et consultez le [dépannage](doc:troubleshooting#diagnose)."}, {"title": "Vérifier l’installation gérée", "body": "Lancez le moteur installé `_cyinstall/cyinstall.exe` sur Windows, ou `_cyinstall/cyinstall` sur Linux, avec `verify --app example.demo`, en remplaçant l’identifiant par le vôtre.", "result": "Le résultat identifie l’application installée et indique l’état des fichiers gérés. Une installation neuve et inchangée réussit la vérification.", "troubleshooting": "Si l’application est inconnue, vérifiez `list`, l’identifiant, le compte/périmètre et le moteur lancé. Ne fabriquez pas de reçu."}]}
```

## Préparer la version suivante {#next-release}

Passez l’application à `1.1.0`, recompilez son dossier complet pour la plateforme et ajoutez la section de changelog correspondante. Gardez le même identifiant et la même politique de vérification ; si vous signez déjà, conservez la clé autorisée ou utilisez une rotation prise en charge :

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --previous out/v1.0.0/update.json
```

**Résultat attendu :** une seconde release cohérente est générée à partir du manifeste de mise à jour CyInstaller précédent. Elle n’est pas encore découvrable en ligne. Poursuivez en [raccordant l’application](doc:app-adoption), en préparant des [fichiers de release accessibles](doc:app-adoption#contract), puis en essayant le [téléchargement et l’application](doc:updates#walkthrough).
