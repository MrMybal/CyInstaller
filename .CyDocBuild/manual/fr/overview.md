---
id: overview
title: CyInstaller
description: Installer, maintenir et mettre à jour les applications avec un moteur commun.
section: Manuel
order: 0
sourceRevision: 7
previous:
next: install
---

## Un moteur pour vos applications {#start}

CyInstaller 0.1.1 est un moteur d’installation et de mise à jour destiné aux développeurs qui distribuent leurs applications par les releases GitHub. Un manifeste décrit les fichiers, réglages, composants, prérequis et intégrations système de chaque application. Le moteur applique ce manifeste en ligne de commande ou dans un assistant graphique.

L’implémentation cible Windows x64 et Linux x64/arm64. Windows utilise CyUI avec DirectX 11 ; Linux utilise CyUI avec SDL3. Le projet est en développement. macOS n’est pas implémenté. Voir les [plateformes et limites actuelles](doc:platforms).

## Choisir votre parcours {#tasks}

| Vous souhaitez… | Commencer ici |
| --- | --- |
| Installer une application depuis son setup | [Assistant d’installation](doc:install) |
| Réparer, modifier ou retirer une application installée | [Maintenance](doc:maintenance) |
| Accepter une mise à jour ou restaurer la version précédente | [Mises à jour](doc:updates) |
| Préparer la distribution de votre première application | [Démarrage développeur](doc:quickstart) |
| Implémenter CyInstaller dans une application | [Guide d’implémentation complet](doc:app-adoption) |
| Remplacer l’updater actuel d’une application | [Migration et premier relais par setup](doc:updater-migration) |
| Générer une release avec signature facultative et automatiser sa publication | [Publication des releases](doc:publishing) |
| Rechercher des mises à jour depuis votre application | [Intégration dans une application](doc:integration) |
| Retrouver une commande ou un champ du manifeste | [CLI](doc:cli), [manifeste](doc:manifest), [protocole JSON](doc:protocol) |


**Parcours utilisateur :** [installer](doc:install) → [maintenir](doc:maintenance) → [mettre à jour](doc:updates).

**Parcours développeur :** [créer une première release locale](doc:quickstart) → [raccorder l’application](doc:app-adoption) → [remplacer son ancien updater si nécessaire](doc:updater-migration) → [préparer la distribution](doc:publishing). Les références répondent aux questions sur un champ ou une commande ; leur lecture intégrale n’est pas nécessaire pour commencer le tutoriel.

## Fonctionnement général {#flow}

```diagram
{"type": "flow", "title": "De l’application compilée à l’application installée", "nodes": [{"id": "build", "label": "Application compilée + manifeste", "x": 0, "y": 0}, {"id": "release", "label": "Release + setup", "x": 360, "y": 0}, {"id": "install", "label": "Application installée", "x": 720, "y": 0}], "edges": [{"from": "build", "to": "release", "label": "Générer"}, {"from": "release", "to": "install", "label": "Installer"}], "description": "L’éditeur prépare une release avec la politique de vérification choisie ; le setup installe l’application et son propre moteur de maintenance."}
```

Chaque application installée possède sa propre copie du moteur dans `_cyinstall/`. Elle peut l’appeler depuis n’importe quel langage, sans lier le moteur d’installation. La [politique de confiance](doc:security#trust-modes) choisit le mode GitHub sans clé, Ed25519 ou une autorité racine ; la vérification est intégrée au moteur. Les fichiers téléchargés restent vérifiés par SHA-256.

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

## Se repérer dans le manuel {#reading}

Utilisez l’arbre pour choisir une tâche et ses sous-pages, le sommaire pour une section précise, et Précédent/Suivant pour le parcours conseillé. Les parcours utilisateur et développeur possèdent leurs propres points de fin.

Cherchez dans l’en-tête ou ouvrez la recherche avec **Ctrl+K**. Filtrez par langage du code ou type de contenu si nécessaire ; effacez les filtres pour élargir les résultats. Un résultat peut mener directement à la section correspondante. Les commandes conservent leur orthographe dans les deux éditions. Basculez English/Français pour lire la même page et section dans l’autre langue.

Utilisez **Agrandir le schéma** pour examiner un schéma dans la fenêtre du manuel ; son alternative textuelle énumère les éléments et les connexions. Fermez-le ou appuyez sur Échap pour revenir. Le lecteur de captures agrandit aussi les images sans quitter le manuel. **Mon espace** conserve vos favoris et notes dans ce navigateur/appareil ; il ne s’agit pas d’un service de synchronisation de compte.
