---
id: updates
title: Mettre à jour et restaurer une application
description: Rechercher des mises à jour, choisir leur application et retrouver la version précédente.
section: Manuel
parent: overview
order: 30
sourceRevision: 6
previous: maintenance
next: troubleshooting
---

## Rechercher et choisir {#check}

Une application peut proposer la fenêtre de mise à jour CyInstaller ou afficher les informations dans sa propre interface. La fenêtre présente les versions installée et disponible, les notes de version et les actions proposées. Selon la politique de l’éditeur, vous pouvez mettre à jour, reporter ou ignorer une version. Une mise à jour obligatoire ne peut pas être ignorée ; l’application appelante peut aussi retirer la possibilité de reporter.

```sh
cyinstall check --app example.demo
cyinstall config --app example.demo set channel beta
```

`stable` sélectionne les releases stables. `beta` peut aussi sélectionner des préversions. Les versions sont comparées en SemVer plutôt que selon leur date de publication : une correction pour une ancienne branche ne remplace pas une version plus récente. `check --auto` respecte l’intervalle configuré et la préférence de recherche automatique.

## Mettre à jour directement une copie portable {#portable}

Ouvrez `CyInstallerUpdate.exe` à côté de l’application portable sous Windows, ou `CyInstallerUpdate` sous Linux. La fenêtre recherche les releases, affiche le dossier portable ciblé et vérifie le téléchargement puis remplace les fichiers. Acceptez la mise à jour et laissez l’application se fermer lorsqu’elle le demande. Le Studio et un installeur ne sont pas nécessaires.

L’éditeur doit fournir des fichiers de mise à jour portables pour votre plateforme. L’updater conserve vos dossiers de données locaux déclarés et stocke ses réglages, son reçu, son cache et sa version précédente dans `_cyinstall/`. Gardez ce dossier avec l’application lorsque vous la déplacez ou copiez. Chaque copie possède un état indépendant, même si une version installée de la même application existe aussi. Le dossier portable doit être accessible en écriture ; l’updater ne demande pas les droits administrateur.

En ligne de commande, lancez `_cyinstall/cyinstall check`, `_cyinstall/cyinstall update` ou `_cyinstall/cyinstall rollback` depuis le dossier portable (ajoutez `.exe` sous Windows). Ces commandes ciblent automatiquement cette copie. `--download-only`, `--apply`, `startup` et `confirm` utilisent le même état local. Pour réparer, réextrayez une archive portable connue en préservant vos données ; pour retirer une copie portable, sauvegardez ses données et supprimez son dossier.

## Télécharger maintenant, appliquer ensuite {#apply}

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Le téléchargement vérifie et met en cache la mise à jour ; le code `102` signifie qu’elle est prête. L’application de la mise à jour modifie l’installation. Fermez l’application lorsque cela est demandé. Les intégrations peuvent fournir `--wait-pid` et `--relaunch` pour que le moteur attende le processus appelant puis le relance.

Les options, choix de composants et fichiers modifiables sont conservés selon le nouveau manifeste. Le moteur prépare les remplacements et conserve une seule version précédente. Une transaction en échec tente de restaurer l’état antérieur. Une installation partagée peut télécharger sans droits administrateur ; les droits sont demandés pour appliquer les changements protégés.

La préparation télécharge le payload applicatif, son manifeste et l’archive du moteur correspondant lorsqu’elle est fournie. Après le code `102`, `--apply` peut utiliser cet ensemble local vérifié sans contacter le serveur de releases. Un nouveau prérequis ou un hook éditeur nécessitant le réseau reste une exigence distincte. Gardez le cache jusqu’à l’application ; un fichier absent ou altéré est refusé ou doit être téléchargé à nouveau.

La fenêtre de mise à jour prépare ces fichiers pendant que l’application reste ouverte, puis demande sa fermeture avant remplacement. Avec `--relaunch`, le moteur tente également de relancer la version encore installée si l’application de la mise à jour échoue ou s’il n’y a rien à mettre à jour ; conservez le diagnostic même si le logiciel se rouvre. Voir l’[intégration par processus](doc:integration#apply).

## Mettre à jour une installation Linux .deb depuis GitHub {#linux-packages}

Un paquet Debian/Ubuntu généré embarque son updater CyInstaller local. Utilisez la commande de mise à jour habituelle de l’application ou appelez le `_cyinstall/cyinstall` de cette installation. Recherches et téléchargements lisent la release GitHub selon la politique de vérification de l’application ; aucun dépôt APT éditeur n’est nécessaire. Le paquet natif sélectionne `deb`, tandis que les installations `.run` sélectionnent `payload` et les copies portables `portable_payload`.

La préparation télécharge/vérifie le `.deb` et le manifeste sans modifier les fichiers installés. L’application demande les droits administrateur, vérifie le nom, la version et l’architecture du paquet, puis appelle APT sur le fichier local vérifié. APT actualise sa propre base et conserve la propriété des fichiers installés ; CyInstaller n’extrait jamais de ZIP par-dessus. Une mise à jour applicative déjà préparée peut s’appliquer sans accès à GitHub, mais une dépendance système manquante peut encore nécessiter les dépôts de la distribution. N’interrompez pas dpkg pendant la validation de son opération.

CyInstaller tente aussi de mettre en cache le paquet Debian précédent vérifié pour le retour arrière. Un ensemble complet conservé permet un retour arrière natif hors ligne ; sinon, la release GitHub d’origine doit rester accessible. La réparation réinstalle le `.deb` courant vérifié. Si une opération de paquet échoue, conservez l’erreur APT/dpkg et rétablissez un état de paquets cohérent avant de réessayer. La source APT éditeur facultative est une intégration système supplémentaire ; elle ne change pas la source utilisée par le menu de mise à jour CyInstaller.

## Annuler une opération {#cancel}

Utilisez l’action d’annulation de la fenêtre ou Ctrl+C dans la console, puis attendez le résultat final. Le moteur contrôle l’annulation entre les étapes et tente d’annuler les changements déjà effectués ; le code `6` indique une annulation. Annuler un téléchargement ne remplace pas l’application. Évitez d’arrêter brutalement l’updater ou de supprimer son journal/ses sauvegardes pendant une récupération. Les développeurs peuvent utiliser l’[interface d’annulation par processus prise en charge](doc:integration#cancel).

## Restaurer la version précédente {#rollback}

```sh
cyinstall rollback --app example.demo
```

Le retour arrière restaure la version conservée par la dernière mise à jour réussie. Une seule version précédente est gardée et elle est consommée par le retour arrière. Ce mécanisme ne constitue pas une archive de toutes les versions publiées. Une rétrogradation volontaire par `update --version` nécessite `--allow-downgrade`.

Après un retour arrière réussi, la version quittée est ajoutée aux versions ignorées, afin qu’une mise à jour facultative ne la réinstalle pas immédiatement. Une release obligatoire prend le pas sur ce choix. Contrôlez la version sélectionnée avec `check` ; videz la liste avec `cyinstall config --app example.demo set skipped_versions ""` pour réexaminer volontairement les versions ignorées.

## Confirmer un démarrage réussi {#startup}

Lorsque l’éditeur active `update.confirm_startup`, l’application doit appeler `startup` au début du démarrage et `confirm` lorsque son interface et ses données sont prêtes. Trop de démarrages sans confirmation produisent le code `103`, permettant d’ouvrir la fenêtre de proposition de retour arrière. Cette fenêtre laisse restaurer la version précédente ou conserver la nouvelle.

Voir l’[intégration dans une application](doc:integration#startup) pour les appels et le [manifeste de mise à jour](doc:update-manifest) pour les métadonnées de release.

## Parcourir une mise à jour complète {#walkthrough}

Utilisez une installation gérée isolée, par exemple `1.0.0`, et une release supérieure conforme à sa politique de vérification, par exemple `1.1.0`, accessible depuis son dépôt de distribution configuré. La génération locale ne la publie pas. Les utilisateurs passent normalement par la commande de mise à jour de leur application ; ces appels moteur servent aussi aux développeurs qui valident l’intégration. Remplacez `example.demo` par le véritable identifiant et utilisez le moteur installé.

```steps
{"items": [{"title": "Rechercher manuellement", "body": "Lancez `cyinstall check --app example.demo` sans `--auto` pour une demande explicite.", "result": "Le code `100` indique une mise à jour disponible, et `102` signifie qu’elle est déjà téléchargée et prête ; `0` signifie qu’aucune mise à jour n’est sélectionnée. Les autres résultats demandent un diagnostic, pas un message « à jour ».", "troubleshooting": "Vérifiez le canal, la version de release, l’accès anonyme aux fichiers et les [symptômes réseau/signature](doc:troubleshooting#downloads)."}, {"title": "Télécharger sans modifier l’application", "body": "Lancez `cyinstall update --app example.demo --download-only`.", "result": "Le code `102` indique que la mise à jour vérifiée est prête. L’application installée n’a pas encore été remplacée.", "troubleshooting": "Gardez l’erreur et vérifiez la connexion, l’espace disponible et les fichiers de release d’origine. Ne contournez jamais les contrôles d’empreinte ni les signatures exigées."}, {"title": "Enregistrer le travail et appliquer", "body": "Enregistrez les documents et fermez l’application, puis lancez `cyinstall update --app example.demo --apply`. Une intégration applicative transmet plutôt le véritable `--wait-pid` et traite les demandes de fermeture normale.", "result": "Le moteur applique la mise à jour et demande une élévation si les changements protégés l’exigent. L’application affiche la nouvelle version au démarrage.", "troubleshooting": "Si l’application reste ouverte ou si l’élévation est annulée, résolvez ce point puis réessayez ; ne lancez pas un second updater."}, {"title": "Confirmer un démarrage sain", "body": "Essayez le démarrage normal de l’application. Lorsque la confirmation est activée, l’intégration appelle `confirm` seulement après une initialisation réussie.", "result": "La nouvelle version fonctionne avec les réglages et données attendus. Une version précédente permet un [retour arrière](doc:updates#rollback) lorsqu’elle est conservée.", "troubleshooting": "Si le démarrage échoue, préservez les données et suivez les indications de démarrage/retour arrière ci-dessus."}]}
```

```diagram
{"type": "flow", "title": "Étapes de la mise à jour", "description": "Le téléchargement vérifie la release avant de modifier les fichiers gérés ; la confirmation suit un démarrage applicatif sain.", "nodes": [{"id": "check", "label": "Rechercher", "x": 0, "y": 0}, {"id": "download", "label": "Télécharger", "x": 300, "y": 0}, {"id": "apply", "label": "Appliquer", "x": 0, "y": 150}, {"id": "confirm", "label": "Confirmer", "x": 300, "y": 150}], "edges": [{"from": "check", "to": "download", "label": "100"}, {"from": "download", "to": "apply", "label": "102"}, {"from": "apply", "to": "confirm", "label": "Démarrage"}]}
```
