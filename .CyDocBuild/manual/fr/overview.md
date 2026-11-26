---
id: overview
title: CyInstaller
description: Installer, maintenir et mettre à jour les applications avec un moteur commun.
section: Manuel
order: 0
sourceRevision: 1
---

## Un moteur pour vos applications {#start}

CyInstaller 0.1.0 est un moteur d’installation et de mise à jour destiné aux développeurs qui distribuent leurs applications par les releases GitHub. Un manifeste décrit les fichiers, réglages, composants, prérequis et intégrations système de chaque application. Le moteur applique ce manifeste en ligne de commande ou dans un assistant graphique.

L’implémentation cible Windows x64 et Linux x64/arm64. Windows utilise CyUI avec DirectX 11 ; Linux utilise CyUI avec SDL3. Le projet est en développement. macOS n’est pas implémenté. Voir les [plateformes et limites actuelles](doc:platforms).

## Choisir votre parcours {#tasks}

| Vous souhaitez… | Commencer ici |
| --- | --- |
| Installer une application depuis son setup | [Assistant d’installation](doc:install) |
| Réparer, modifier ou retirer une application installée | [Maintenance](doc:maintenance) |
| Accepter une mise à jour ou restaurer la version précédente | [Mises à jour](doc:updates) |
| Préparer la distribution de votre première application | [Démarrage développeur](doc:quickstart) |
| Générer une release signée et automatiser sa publication | [Publication des releases](doc:publishing) |
| Rechercher des mises à jour depuis votre application | [Intégration dans une application](doc:integration) |
| Retrouver une commande ou un champ du manifeste | [CLI](doc:cli), [manifeste](doc:manifest), [protocole JSON](doc:protocol) |

## Fonctionnement général {#flow}

```diagram
{"type":"flow","title":"De l’application compilée à l’application installée","nodes":[{"id":"build","label":"Application compilée + manifeste","x":0,"y":0},{"id":"release","label":"Release signée + setup","x":280,"y":0},{"id":"install","label":"Application installée","x":560,"y":0}],"edges":[{"from":"build","to":"release","label":"cyinstall release"},{"from":"release","to":"install","label":"Assistant ou CLI"}]}
```

Chaque application installée possède sa propre copie du moteur dans `_cyinstall/`. Elle peut l’appeler depuis n’importe quel langage, sans lier le moteur d’installation. Les manifestes de mise à jour sont signés en Ed25519 et les fichiers téléchargés sont vérifiés avec leur empreinte SHA-256.

## Vocabulaire du manuel {#terms}

| Terme | Sens |
| --- | --- |
| Manifeste | `cyinstaller.json`, la description d’une application. |
| Payload | Le ZIP contenant les fichiers de l’application pour une plateforme. |
| Setup | Un installeur hors ligne ou en ligne, `.exe` sur Windows ou `.run` sur Linux. |
| Reçu | `receipt.json`, l’enregistrement des fichiers, réglages et intégrations installés. |
| Scope | `user` pour un compte ou `machine` pour une installation partagée. |
| Désinstallation complète | Suppression pouvant inclure les réglages, données et restes déclarés de l’application. |

Le logiciel est distribué sous [licence MIT](doc:licenses). Les composants tiers conservent leurs propres notices.
