---
id: platforms
title: Plateformes et limites actuelles
description: Choisir le moteur adapté au système et comprendre les limites d’intégration actuelles.
section: Manuel
parent: overview
order: 40
sourceRevision: 3
previous: overview
next: install
---

## Couverture des plateformes {#coverage}

| Cible | Implémentation actuelle |
| --- | --- |
| Windows x64 | CLI, assistant CyUI/DirectX 11, setups exécutables et intégrations système natives. |
| Linux x64 | CLI, assistant CyUI/SDL3, installateurs `.run`/`.deb` sélectionnables, intégrations XDG et prérequis par gestionnaire de paquets. Le cycle de vie `.deb` natif utilise APT/dpkg. |
| Linux arm64 | Compilations et workflow propres à l’architecture, avec les mêmes fonctions Linux. |
| Windows arm64 / x86 | Une architecture déclarée dans un manifeste ou prérequis ne prouve pas la disponibilité d’un moteur ; le workflow du moteur construit actuellement Windows x64. |
| macOS | Aucune implémentation native ni workflow de release. |

Les releases Linux portables ciblent glibc 2.28 ou plus récente et nécessitent toujours les bibliothèques système adaptées, dont libcurl pour HTTPS et les bibliothèques de bureau pour l’interface. Cela ne garantit pas la compatibilité avec un système exclusivement musl ou chaque configuration de bureau.

## Chemins par défaut {#paths}

| Usage | Windows, périmètre personnel | Linux, périmètre personnel |
| --- | --- | --- |
| Programmes | `%LOCALAPPDATA%/Programs` | `~/.local/opt` |
| Réglages | `%APPDATA%` | `$XDG_CONFIG_HOME` ou `~/.config` |
| Données | `%LOCALAPPDATA%` | `$XDG_DATA_HOME` ou `~/.local/share` |
| Cache | Chemin applicatif dans les données locales | `$XDG_CACHE_HOME` ou `~/.cache` |
| Journaux/état | Chemin applicatif dans les données locales | `$XDG_STATE_HOME` ou `~/.local/state` |

Le manifeste ajoute l’éditeur et le nom de l’application aux chemins de données qu’elle possède. Sur Linux, les installations partagées utilisent `/opt` par défaut et l’état partagé `/var/lib/cyinstaller`. Sur Windows, elles utilisent Program Files et ProgramData. Les préférences personnelles des installations partagées restent propres à chaque utilisateur.

## Limites à prévoir {#limits}

- L’en-tête client C++ fourni utilise les API Windows. Sous Linux, appelez la CLI/interface par des processus.
- Une seule version installée précédente est conservée pour le retour arrière.
- Les noms de paquets Linux dépendent des dépôts de la distribution ; le catalogue ne crée pas un dépôt absent sur l’hôte.
- Il n’existe pas de mise à jour indépendante du moteur : les releases applicatives l’embarquent et peuvent déléguer si un protocole plus récent est nécessaire.
- Les workflows GitHub fournis nécessitent un workflow/une release du moteur publiés et un dépôt d’application adapté avant de publier une application.
- La couverture de bureaux supplémentaires, de machines vierges pour les runtimes et de déploiements d’applications réelles fait encore partie du développement ; la présence du code ne promet pas une validation de chaque environnement.

Consultez les notes de version et le [dépôt des sources](https://github.com/MrMybal/CyInstaller). Lors d’une demande au mainteneur, indiquez l’opération, la plateforme, la version du moteur, le code de sortie et le journal pertinent.
