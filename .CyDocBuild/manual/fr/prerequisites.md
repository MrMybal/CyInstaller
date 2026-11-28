---
id: prerequisites
title: Prérequis et runtimes
description: Détecter les logiciels requis, choisir des sources vérifiées et gérer l’installation élevée.
section: Développeurs
parent: quickstart
order: 120
sourceRevision: 2
previous: quickstart
next: manifest
---

## Utiliser le catalogue {#catalog}

Les définitions Windows des runtimes .NET, desktop et ASP.NET examinent les deux vues du registre en conservant les contrôles d’architecture et de version majeure demandés. Les installeurs interactifs de prérequis restent visibles lorsque le mode choisi nécessite une interaction.

Référencez une entrée du catalogue embarqué dans `prerequisites`, par exemple `{"id":"vcredist-2015-2022","arch":"x64","min_version":"14.40"}`. Ajoutez un `reason` localisé si le lecteur doit comprendre son utilité. Les définitions du catalogue sont choisies pour le système d’exploitation courant.

| Plateforme | Identifiants du catalogue |
| --- | --- |
| Windows | `vcredist-2015-2022`, `dotnet-runtime`, `dotnet-desktop-runtime`, `aspnetcore-runtime`, `webview2`, `git`, `python`, `directx-june2010` |
| Linux | `git`, `python`, `dotnet-runtime`, `aspnetcore-runtime`, `gtk3`, `webkit2gtk-4.1`, `fuse2`, `vulkan-loader` |

Le catalogue est livré avec la version du moteur. La disponibilité d’un paquet Linux dépend des dépôts configurés dans la distribution. Une version majeure plus récente de .NET ne satisfait pas nécessairement une application qui requiert une version majeure antérieure.

```sh
cyinstall prereq check --manifest .cyinstaller/cyinstaller.json
cyinstall prereq install --manifest .cyinstaller/cyinstaller.json
```

## Fournir une définition locale {#definition}

Le champ `definition` d’une entrée peut décrire la détection, le téléchargement et l’installation sans ajout au catalogue global. Les règles de détection sont essayées dans l’ordre ; elles comprennent `registry`, `registry_names`, `file`, `command`, `uninstall_entry` et `package` sur Linux. L’état est `present`, `missing` ou `too_old`.

Les sources comprennent une `url` fixe, `url_by_arch`, `github_release` et `dotnet_release_metadata`. Avant d’exécuter un installeur téléchargé, prévoyez une vérification : `sha256` épinglé, SHA-256/SHA-512 fourni par la source ou éditeur Authenticode accepté sur Windows. L’éditeur peut être une liste de noms acceptés. Les méthodes déclarées applicables doivent réussir ; une empreinte manquante à la source nécessite une autre méthode réussie.

`install` fournit les arguments silencieux, le délai, les exigences administrateur et les codes de succès/redémarrage. Un repli explicite peut proposer winget ou une page de téléchargement manuel. Les logiciels prérequis externes ne sont pas désinstallés avec l’application.

## Paquets Linux {#linux}

Utilisez `source.type: "system_package"` avec des correspondances pour `apt`, `dnf`, `zypper` ou `pacman`. Une chaîne comme `libgtk-3-0t64|libgtk-3-0` déclare des alternatives. Le gestionnaire vérifie ses dépôts signés ; cette source n’utilise pas le bloc de vérification des installeurs téléchargés. Le moteur détecte le gestionnaire disponible et l’exécute avec les droits nécessaires. apt peut actualiser ses index et réessayer une fois.

## Autorisation et redémarrage {#restart}

L’assistant énumère les prérequis manquants avant l’installation. En console, l’automatisation peut les autoriser avec `--install-prereqs`, et les prérequis facultatifs avec `--install-optional-prereqs`. Un redémarrage nécessaire peut arrêter l’opération avec le code `101`. Avec `reboot_before_continue`, le moteur enregistre une reprise unique à la prochaine ouverture de session en conservant les réponses choisies.

Gardez les installeurs, arguments et sources de repli sous le contrôle de l’éditeur. Voir la [sécurité](doc:security) et la [référence complète du manifeste](doc:manifest-fields).
