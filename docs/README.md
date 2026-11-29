# CyInstaller — Documents techniques

> Manuel actuel : [Documentation.html en français](../Documentation/Documentation.html#/fr/overview) · [English](../Documentation/Documentation.html#/en/overview).
> Version des sources : **0.1.1, en développement**. Implémentations Windows x64 et Linux x64/arm64 ; macOS non implémenté.

Les [notes des sources](../VERSION.fr.md#évolutions-des-sources-sur-main) distinguent les derniers correctifs de `main` et les binaires 0.1.1 actuellement publiés.

Ces fichiers conservent les descriptions techniques et la feuille de route du projet. Le manuel HTML est le point d’entrée pour les parcours utilisateur et développeur ; la feuille de route contient aussi des notes historiques de développement.

Pour intégrer le moteur dans une application ou remplacer son ancien updater : [guide complet en français](../Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md) · [English](../Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md).

Parcours conseillés : [première installation hors ligne](../Documentation/Documentation.html#/fr/quickstart/first-install) · [mise à jour complète](../Documentation/Documentation.html#/fr/updates/walkthrough) · [dépannage par symptôme](../Documentation/Documentation.html#/fr/troubleshooting).

CyInstaller est la brique commune d'installation et de mise à jour de toutes les applications
publiées sur GitHub. Il remplace les installeurs actuels, différents d'une app à l'autre, par :

1. **une convention unique** : ce que chaque repo et chaque release GitHub doivent contenir ;
2. **un moteur unique** (C++), configuré par un manifeste propre à chaque app ;
3. **une CLI** (`cyinstall.exe`) et **une interface graphique** (`cyinstall-ui.exe`, basée sur CyUI) ;
4. **un pipeline CI réutilisable** qui produit automatiquement des releases conformes.

Le moteur sait : installer, désinstaller (standard ou *clean*, avec conservation optionnelle
de la config et des données), vérifier, réparer, modifier les options, gérer les prérequis,
nettoyer les anciennes installations, et mettre à jour l'app.

Les apps, quel que soit leur langage, pilotent les mises à jour **en appelant l'exécutable**
(ligne de commande + JSON). CyHub fera de même : il utilise les installeurs déjà présents
dans chaque app.

Parcours conseillés : [première installation hors ligne](../Documentation/Documentation.html#/fr/quickstart/first-install) · [mise à jour complète](../Documentation/Documentation.html#/fr/updates/walkthrough) · [dépannage par symptôme](../Documentation/Documentation.html#/fr/troubleshooting).

## Documents

| # | Document | Contenu |
|---|----------|---------|
| 01 | [Architecture](01-architecture.md) | Composants, structure du code C++, dépendances, build |
| 02 | [Convention des repos et releases](02-repository-convention.md) | Arborescence du repo, nommage des fichiers de release, versions, canaux |
| 03 | [Manifeste `cyinstaller.json`](03-manifest.md) | Format complet du manifeste d'une app |
| 04 | [Manifeste de mise à jour `update.json`](04-update-manifest.md) | Version, importance, changelog, hash |
| 05 | [Installeur](05-installer.md) | Déroulé install / uninstall / clean / repair / modify, reçu, état local |
| 06 | [Prérequis](06-prerequisites.md) | Détection, téléchargement et installation des dépendances |
| 07 | [CLI](07-cli.md) | Commandes, options, codes de retour, protocole d'événements JSON |
| 08 | [Updater et intégration dans les apps](08-updater.md) | Flux de mise à jour, appel depuis une app, exemples |
| 09 | [Sécurité et signature](09-security.md) | Hash, signature ed25519, signature de code (prévue), règles de suppression |
| 10 | [Pipeline CI](10-ci-pipeline.md) | Workflow GitHub réutilisable pour publier une release |
| 11 | [Feuille de route](11-roadmap.md) | Phases, Linux/macOS, questions ouvertes |

## Vocabulaire

| Terme | Sens |
|-------|------|
| **App** | Une application publiée sur GitHub et installée par CyInstaller. |
| **Moteur** | La bibliothèque C++ `libcyinstall`, qui contient toute la logique. |
| **Manifeste** | `cyinstaller.json` : la description d'une app (fichiers, dossiers, options, prérequis…). |
| **Payload** | L'archive `.zip` contenant les fichiers de l'app pour une plateforme. |
| **Setup** | L'exécutable d'installation distribué aux utilisateurs (`MonApp-1.4.0-win-x64-setup.exe`). |
| **Reçu** | `receipt.json` : ce que le moteur a réellement installé (fichiers, hash, intégrations, options). |
| **État local** | Le dossier où CyInstaller garde les reçus, caches et réglages (`%LOCALAPPDATA%\CyInstaller`). |
| **Scope** | `user` (par utilisateur, sans droits admin) ou `machine` (pour tous, avec droits admin). |
| **Mode clean** | Désinstallation qui supprime aussi config, données, cache et restes d'anciennes versions. |

## Principes

- **Une seule source de vérité par app** : le manifeste. Le code du moteur ne contient rien de spécifique à une app.
- **Le spécifique va dans l'app**, via les *hooks* (points d'accroche) : le moteur reste générique.
- **Par utilisateur par défaut** : pas d'UAC pour installer ou mettre à jour une app. L'élévation n'est demandée que lorsqu'elle est indispensable (prérequis, scope `machine`).
- **Vérification selon le mode choisi** : les fichiers téléchargés sont contrôlés par SHA-256 ; Ed25519 et le mode racine exigent aussi une signature de `update.json`. Le mode GitHub sans clé est le défaut des nouveaux projets Studio.
- **Tout est réversible** : une installation ou une mise à jour qui échoue revient à l'état précédent.
- **Compatibilité ascendante** : le contrat CLI et les formats JSON sont versionnés ; on ajoute, on ne casse pas.
- **Multiplateforme dès la conception** : les concepts (dossiers, intégrations) sont abstraits ; seule leur réalisation dépend de l'OS.
