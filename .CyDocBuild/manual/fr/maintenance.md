---
id: maintenance
title: Réparer, modifier et désinstaller
description: Maintenir une application installée et choisir les données à conserver.
section: Manuel
parent: overview
order: 20
sourceRevision: 7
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

Lors de l’opération suivante concernée, CyInstaller récupère les transactions interrompues avant de lire l’état de l’installation. Gardez ensemble son dossier d’état, son journal et ses sauvegardes. Si le retour arrière échoue, conservez les sauvegardes et `transaction.failed.json` pour le diagnostic.

Choisissez le parcours selon les éléments encore présents :

| État constaté | Action | Résultat |
| --- | --- | --- |
| Reçu perdu ou illisible ; métadonnées `_cyinstall/` encore utilisables | Lancez le setup de confiance de même version ou `repair --dir <dossier-installation>`. | Le moteur reconstruit le reçu, restaure le paquet et inventorie ses fichiers. |
| Reçu et manifeste perdus ; le dossier contient encore `_cyinstall/app-install.json` pour la même application | Lancez le setup de confiance et sélectionnez ce dossier reconnu. | Le setup applique son propre manifeste fichier par fichier et conserve les fichiers extérieurs à son paquet. |
| Une désinstallation normale de CyInstaller a laissé le dossier de l’application | Sélectionnez ce même dossier dans le setup. | Le moteur le reconnaît grâce à son enregistrement `former-install.json` et conserve les fichiers étrangers au paquet. |
| Tout le dossier applicatif a disparu, mais un reçu reste présent | Lancez un setup de même version ou plus récent. | La réinstallation conserve le périmètre enregistré, les options compatibles, la confiance et les emplacements des données ; elle propose le vrai nom de l’application sous le parent précédent. |
| Manifeste local perdu, mais application et reçu encore présents | Réparez avec un setup correspondant ou mettez à jour avec un setup hors ligne plus récent. | Le paquet fournit le manifeste manquant ; la politique de vérification installée reste applicable. |

Un reçu illisible est conservé sous `receipt.damaged.json`. Un reçu reconstruit porte `rebuilt` jusqu’à ce qu’une réparation complète ou une mise à jour rétablisse l’inventaire de ses fichiers. Jusque-là, `verify` signale un état incomplet (`13`, avec `receipt_rebuilt` en JSON). Terminez la récupération avant de modifier les composants.

Avec `repair --manifest <fichier>`, le manifeste fourni doit correspondre au SHA-256 enregistré dans le reçu. Cette réparation restaure une copie exacte ; elle n’accepte pas une politique de vérification de remplacement. Un accès réseau peut être nécessaire pour obtenir le payload de la version installée si aucun paquet local correspondant n’est fourni.

Un setup plus ancien ne peut pas réinstaller une application plus récente dont le dossier a disparu. Sa fenêtre de maintenance permet d’abord de retirer l’enregistrement résiduel. Pour conserver l’application, privilégiez un setup de confiance de même version ou plus récent. Un autre dossier occupé reste refusé ; la récupération ne renomme pas une installation encore présente et n’autorise pas l’écrasement de dossiers quelconques.

Les copies portables suivent un parcours distinct : réextrayez une archive portable de confiance en préservant ses dossiers locaux de données déclarés. Les commandes `repair`, `modify` et de désinstallation d’une installation classique ne gèrent pas les copies portables ; voir les [mises à jour portables](doc:updates#portable).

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

**Si le reçu a été perdu puis reconstruit pour désinstaller, l’inventaire des fichiers est inconnu : la désinstallation supprime tout le dossier applicatif reconnu, y compris les fichiers placés à côté de son exécutable. Sauvegardez les projets ou autres fichiers présents avant de confirmer.** Les dossiers externes déclarés de configuration/données suivent toujours le mode de conservation choisi. La récupération de ce reçu de suppression ne nécessite aucun réseau et fonctionne même si le manifeste local manque aussi. Une entrée système isolée pointant vers un dossier disparu peut également être retirée.

```sh
cyinstall uninstall --app example.demo
cyinstall uninstall --app example.demo --clean --keep config,data
```

La seconde commande demande une désinstallation complète en conservant les catégories `config` et `data`. Un dossier personnel quelconque ne devient pas automatiquement une cible de suppression autorisée : le moteur applique ses protections de chemins et vérifie les dossiers supplémentaires déclarés. Fermez les processus de l’application lorsque cela est demandé.

Avec un reçu complet, la désinstallation standard conserve les fichiers que le setup n’a pas installés. Si un dossier reste présent, CyInstaller le mémorise dans `former-install.json` pour qu’un setup de confiance puisse ensuite réutiliser cette destination reconnue.

La désinstallation signale un échec si elle ne peut supprimer son reçu actif ou son enregistrement de désinstallation. Conservez l’erreur et le journal plutôt que de supposer que la suppression des fichiers du programme a terminé l’opération.

Une maintenance sur une installation partagée demande les droits administrateur lorsqu’elle doit modifier des fichiers protégés. `--no-elevate` fait échouer cette commande au lieu d’ouvrir une demande d’élévation.
