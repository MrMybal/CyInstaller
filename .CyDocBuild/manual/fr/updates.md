---
id: updates
title: Mettre à jour et restaurer une application
description: Rechercher des mises à jour signées, choisir leur application et retrouver la version précédente.
section: Manuel
parent: overview
order: 30
sourceRevision: 1
---

## Rechercher et choisir {#check}

Une application peut proposer la fenêtre de mise à jour CyInstaller ou afficher les informations dans sa propre interface. La fenêtre présente les versions installée et disponible, les notes de version et les actions proposées. Selon la politique de l’éditeur, vous pouvez mettre à jour, reporter ou ignorer une version. Une mise à jour obligatoire ne peut pas être ignorée ; l’application appelante peut aussi retirer la possibilité de reporter.

```sh
cyinstall check --app example.demo
cyinstall config --app example.demo --channel beta
```

`stable` sélectionne les releases stables. `beta` peut aussi sélectionner des préversions. Les versions sont comparées en SemVer plutôt que selon leur date de publication : une correction pour une ancienne branche ne remplace pas une version plus récente. `check --auto` respecte l’intervalle configuré et la préférence de recherche automatique.

## Télécharger maintenant, appliquer ensuite {#apply}

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Le téléchargement vérifie et met en cache la mise à jour ; le code `102` signifie qu’elle est prête. L’application de la mise à jour modifie l’installation. Fermez l’application lorsque cela est demandé. Les intégrations peuvent fournir `--wait-pid` et `--relaunch` pour que le moteur attende le processus appelant puis le relance.

Les options, choix de composants et fichiers modifiables sont conservés selon le nouveau manifeste. Le moteur prépare les remplacements et conserve une seule version précédente. Une transaction en échec tente de restaurer l’état antérieur. Une installation partagée peut télécharger sans droits administrateur ; les droits sont demandés pour appliquer les changements protégés.

## Restaurer la version précédente {#rollback}

```sh
cyinstall rollback --app example.demo
```

Le retour arrière restaure la version conservée par la dernière mise à jour réussie. Une seule version précédente est gardée et elle est consommée par le retour arrière. Ce mécanisme ne constitue pas une archive de toutes les versions publiées. Une rétrogradation volontaire par `update --version` nécessite `--allow-downgrade`.

## Confirmer un démarrage réussi {#startup}

Lorsque l’éditeur active `update.confirm_startup`, l’application doit appeler `startup` au début du démarrage et `confirm` lorsque son interface et ses données sont prêtes. Trop de démarrages sans confirmation produisent le code `103`, permettant d’ouvrir la fenêtre de proposition de retour arrière. Cette fenêtre laisse restaurer la version précédente ou conserver la nouvelle.

Voir l’[intégration dans une application](doc:integration#startup) pour les appels et le [manifeste de mise à jour](doc:update-manifest) pour les métadonnées de release.
