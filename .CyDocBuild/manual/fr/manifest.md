---
id: manifest
title: Manifeste d’application
description: Comprendre les sections de cyinstaller.json et la résolution des chemins et variables.
section: Référence
order: 200
sourceRevision: 3
previous: quickstart
next: manifest-fields
---

## Identité, source et plateformes {#identity}

`cyinstaller.json` est un fichier JSON UTF-8 avec `schema_version: 1`. Validez-le avec `cyinstall manifest validate`. La [référence des champs](doc:manifest-fields) précise les champs, valeurs obligatoires et contraintes de structure. Le moteur vérifie aussi des contraintes sémantiques qu’un schéma JSON seul ne peut pas établir.

`app` contient l’identité et la présentation. `source.github` désigne `propriétaire/dépôt`. `platforms.windows` et `platforms.linux` décrivent les architectures proposées et leur `main_executable`, relatif à la racine installée. Gardez `app.id` permanent. `app.file_name` détermine le préfixe des fichiers de release ; évitez les caractères interdits dans un nom de fichier.

Un texte de présentation peut être une chaîne ou un objet tel que `{"en":"Examples","fr":"Exemples"}`. Les ressources comme `app.icon`, `app.license` et les sources des hooks sont résolues depuis le dossier du manifeste. Incluez les ressources référencées lors de la préparation du paquet.

## Fichiers et dossiers {#paths}

`install` définit les périmètres, dossiers par défaut et choix autorisés. `paths` classe la configuration, les données, caches, journaux et dossiers supplémentaires. Ces catégories contrôlent ce qui peut être conservé lors d’une désinstallation complète. Déclarez les vrais dossiers de l’application ; ne considérez jamais la totalité du dossier personnel ou des documents comme appartenant à l’application.

`files.mutable` contient les motifs glob des fichiers gérés à préserver lors des mises à jour et réparations. `components` répartit les chemins du payload entre groupes obligatoires et facultatifs. Les fichiers ajoutés par l’utilisateur, absents du reçu, ne constituent pas une instruction de suppression. Voir les [options et composants](doc:options) pour la sélection.

## Variables {#variables}

Les chemins du manifeste utilisent `/`. Le moteur les normalise selon la plateforme. Une variable s’écrit `{nom}` ; `{{` et `}}` produisent des accolades littérales. Une variable inconnue est une erreur.

| Variables | Sens |
| --- | --- |
| `{app.id}`, `{app.name}`, `{app.publisher}`, `{app.file_name}` | Identité et présentation de l’application. |
| `{app.main_executable}` | Chemin de l’exécutable principal pour la plateforme courante ; à combiner avec `{install_dir}/` pour un raccourci natif. |
| `{version}`, `{os}`, `{arch}` | Version de l’application et plateforme sélectionnées. |
| `{install_dir}` | Racine d’installation résolue. |
| `{options.<id>}` | Valeur résolue d’une option. |
| `{paths.config}`, `{paths.data}`, `{paths.cache}`, `{paths.logs}` | Dossiers de données de l’application résolus. |
| `{home}`, `{documents}`, `{desktop}`, `{temp}` | Dossiers utilisateur/système propres à la plateforme. |
| `{programs}`, `{programfiles}`, `{programdata}` | Emplacements d’installation et de données partagées selon le périmètre. |
| `{appdata}`, `{localappdata}`, `{cache_home}`, `{state_home}` | Emplacements de réglages/données ; Linux suit les conventions XDG. |
| `{startmenu}`, `{startup}`, `{cyi_state}` | Dossiers d’intégration et état de CyInstaller. |

Ne codez pas en dur un chemin de machine de développement dans un manifeste distribué. Voir les [chemins par plateforme](doc:platforms#paths).

## Intégrations, processus et hooks {#advanced}

`integration` déclare les raccourcis, associations de fichiers, protocoles URL, entrées PATH et entrées de registre Windows. Reliez les intégrations facultatives à leur champ `option`. Linux utilise selon le cas des fichiers desktop, déclarations MIME et liens symboliques ; les opérations propres au registre Windows ne sont pas portables.

`processes` décrit les processus à fermer avant de modifier les fichiers. `hooks` définit les commandes des étapes du cycle de vie prises en charge, avec délais et politiques d’échec. Les hooks exécutent du code avec les droits de l’opération : utilisez des exécutables maîtrisés et citez correctement les arguments.

`legacy` décrit les anciens installeurs, migrations et restes connus. Essayez une migration avec une installation antérieure représentative ; un nom correspondant ne rend pas chaque dossier supprimable. `prerequisites` référence le catalogue embarqué ou des définitions locales. `update` définit la politique de mise à jour et `signing` définit le [mode et les éléments publics de confiance](doc:security#trust-modes).

Poursuivez avec la [référence des champs](doc:manifest-fields), les [prérequis](doc:prerequisites) et le [modèle de sécurité](doc:security).
