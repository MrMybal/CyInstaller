---
id: maintenance
title: Réparer, modifier et désinstaller
description: Maintenir une application installée et choisir les données à conserver.
section: Manuel
parent: overview
order: 20
sourceRevision: 3
previous: install
next: updates
---

## Ouvrir la maintenance {#open}

Rouvrez le setup de l’application ou lancez son interface installée :

```powershell
.\_cyinstall\cyinstall-ui.exe maintenance
```

```sh
./_cyinstall/cyinstall-ui maintenance
```

Un moteur appelé depuis le dossier `_cyinstall/` de l’application identifie automatiquement cette installation. Depuis une autre copie du moteur, fournissez `--app` avec l’identifiant permanent de l’application. Windows propose également le désinstalleur dans la liste des applications installées du système.

## Vérifier et réparer {#repair}

`verify` compare les fichiers enregistrés à leurs empreintes attendues sans les réparer. `repair` restaure les fichiers gérés manquants ou modifiés et les intégrations à partir du payload correspondant. Il préserve les fichiers déclarés modifiables et les fichiers extérieurs à son inventaire géré.

```sh
cyinstall verify --app example.demo
cyinstall repair --app example.demo
```

La fenêtre de maintenance propose aussi la réparation. Un reçu manquant peut être reconstruit à partir des métadonnées installées dans `_cyinstall/` ; si la découverte automatique ne suffit pas, utilisez `repair --dir` avec le dossier d’installation. Le téléchargement du payload peut nécessiter un accès réseau.

## Récupérer une opération interrompue ou un reçu endommagé {#recovery}

Lors de l’opération suivante concernée, CyInstaller tente de récupérer une transaction interrompue avant de lire l’état de l’installation. Gardez ensemble son dossier d’état, son journal et ses sauvegardes. Un retour arrière en échec préserve les sauvegardes et `transaction.failed.json` pour le diagnostic, sans rejouer continuellement la récupération échouée.

Un `receipt.json` illisible est mis de côté sous `receipt.damaged.json`. Pour une application installée déjà gérée, `repair --dir` peut reconstruire le reçu depuis `_cyinstall/app-install.json` et le manifeste conservé, puis restaurer et inventorier le payload. Tant que cela n’est pas terminé, `verify` signale un état incomplet (`13`, avec `receipt_rebuilt` en JSON), et la modification nécessite d’abord une réparation.

Relancer un setup hors ligne connu sur ce dossier géré permet également la récupération : même version pour réparer, version supérieure pour mettre à jour, version inférieure refusée. Ce mécanisme n’importe pas un ancien dossier non vide quelconque. Le réseau peut rester nécessaire pour obtenir les fichiers de réparation si aucun paquet local n’est fourni.

Les copies portables suivent un autre parcours : réextrayez une archive portable connue en préservant les dossiers locaux de données utilisateur déclarés. Les commandes de réparation, modification et désinstallation d’une installation classique ne constituent pas l’interface de maintenance portable ; voir les [mises à jour portables](doc:updates#portable).

## Maintenir un paquet Debian natif {#debian}

Pour une installation `.deb`, **Réparer** réinstalle le paquet GitHub courant signé par APT et conserve les données personnelles de l’application. Si seul le reçu global CyInstaller a été perdu, `repair --dir /opt/<app.id>` peut le rétablir depuis le modèle appartenant au paquet. Si ce modèle est lui aussi absent, réinstallez le `.deb` connu avec APT ; ne reconstruisez pas une installation `.run` et n’extrayez pas un ZIP dans `/opt`.

La modification des composants est indisponible : le paquet natif possède un inventaire de fichiers fixe. **Désinstaller** utilise la suppression APT ; la purge facultative supprime les conffiles du paquet, dont une éventuelle source APT fournie par celui-ci. Les données applicatives XDG personnelles sont conservées. Cette purge native n’effectue pas le nettoyage des données utilisateur de CyInstaller. Les conffiles modifiés localement ou devenus obsolètes suivent les règles de conservation de dpkg.

Gardez le nom du paquet et le dossier d’installation stables. Une mise à niveau APT externe d’un paquet généré actualise aussi son enregistrement CyInstaller. Ne lancez pas d’opérations de paquets indépendantes simultanément ; une erreur de verrou APT/dpkg se résout en attendant l’opération en cours, sans supprimer ses fichiers de verrou.

## Modifier les composants et réglages {#modify}

Choisissez **Modifier** pour changer les composants facultatifs, raccourcis ou réglages définis par le manifeste. Le moteur recalcule les fichiers sélectionnés et enregistre les nouvelles valeurs. Dans la console :

```sh
cyinstall modify --app example.demo --interactive
cyinstall options --app example.demo --export-defaults
```

Les réglages modifiables dépendent du manifeste de l’application. Voir les [options et fichiers de réponses](doc:options).

## Retirer une application {#uninstall}

Une désinstallation standard retire les fichiers du programme et les intégrations gérés, tout en conservant les données de l’application par défaut. Une désinstallation complète traite aussi la configuration, les données, caches, journaux et restes d’anciennes versions déclarés. Lisez le récapitulatif des suppressions avant de confirmer.

```sh
cyinstall uninstall --app example.demo
cyinstall uninstall --app example.demo --clean --keep config,data
```

La seconde commande demande une désinstallation complète en conservant les catégories `config` et `data`. Un dossier personnel quelconque ne devient pas automatiquement une cible de suppression autorisée : le moteur applique ses protections de chemins et vérifie les dossiers supplémentaires déclarés. Fermez les processus de l’application lorsque cela est demandé.

Une maintenance sur une installation partagée demande les droits administrateur lorsqu’elle doit modifier des fichiers protégés. `--no-elevate` fait échouer cette commande au lieu d’ouvrir une demande d’élévation.
