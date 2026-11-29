---
id: maintenance
title: Réparer, modifier et désinstaller
description: Maintenir une application installée et choisir les données à conserver.
section: Manuel
parent: overview
order: 20
sourceRevision: 6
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

Relancer un setup hors ligne connu sur ce dossier géré permet également la récupération : même version pour réparer, version supérieure pour mettre à jour, version inférieure refusée. Ce mécanisme n’importe pas un ancien dossier non vide quelconque. Le dossier de l’application elle-même ne bloque jamais son setup : une désinstallation conserve les fichiers qu’elle n’a pas installés (et ceux qu’elle n’a pas pu supprimer) et mémorise ce dossier, si bien que le setup suivant s’y réinstalle en conservant ces fichiers ; une installation dont le reçu et la copie du manifeste sont tous deux perdus est réinstallée de la même façon. Si tout le dossier a disparu et que seul un setup plus ancien est disponible, sa fenêtre s’ouvre sur la maintenance pour désinstaller d’abord l’enregistrement resté en place. Une application dont le reçu est perdu reste désinstallable, depuis les paramètres du système ou avec `cyinstall uninstall` : un enregistrement est reconstruit pour cela et, comme il ne liste aucun fichier, tout le dossier de l’application est supprimé (les dossiers de données suivent les règles habituelles) ; une entrée restée seule dans les paramètres du système, pointant vers un dossier disparu, est simplement retirée. Relancé sans fenêtre, le setup de la version installée répare une installation abîmée et ne répond `ALREADY_INSTALLED` que si rien n’est à corriger. Le réseau peut rester nécessaire pour obtenir les fichiers de réparation si aucun paquet local n’est fourni.

Les copies portables suivent un autre parcours : réextrayez une archive portable connue en préservant les dossiers locaux de données utilisateur déclarés. Les commandes de réparation, modification et désinstallation d’une installation classique ne constituent pas l’interface de maintenance portable ; voir les [mises à jour portables](doc:updates#portable).

Si une désinstallation incomplète a laissé un reçu actif alors que **tout le dossier de l’application a disparu**, un setup de confiance de même version ou plus récent rouvre l’assistant d’installation. Il conserve le périmètre enregistré, les options compatibles, la confiance et les emplacements des données, propose le vrai nom de l’application sous le parent précédent et permet toujours une autre destination. Il n’écrase pas un dossier occupé et ne déplace pas une installation encore présente. C’est aussi le cas sous Linux sans fenêtre : un setup `.run` d’une autre version réinstalle l’application au lieu de tenter de mettre à jour un dossier disparu. Lorsque le dossier est présent mais que sa copie du manifeste est perdue, un setup plus récent qui embarque son paquet met tout de même à jour, son propre manifeste tenant lieu de la copie perdue.

Si le dossier existe mais que son manifeste local est absent ou invalide, un setup contenant le manifeste exact enregistré dans le reçu propose **Réparer**. Le moteur vérifie son SHA-256 enregistré avant de le restaurer dans une transaction. En CLI, fournissez ce fichier exact avec `repair --manifest <fichier>`. Un autre manifeste ne peut pas remplacer la politique de confiance installée par ce parcours de réparation.

Si ce manifeste exact n’est pas disponible, la désinstallation standard reste accessible depuis le setup et conserve les réglages/données avant une installation neuve. La désinstallation signale un échec si elle ne peut retirer son reçu actif ou son enregistrement de désinstallation ; supprimer seulement les fichiers du programme n’est pas annoncé comme une réussite.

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
