---
id: install
title: Installer une application
description: Parcourir le setup et choisir le périmètre, les fichiers et les réglages d’installation.
section: Manuel
parent: overview
order: 10
sourceRevision: 7
previous: overview
next: maintenance
---

## Lancer le setup {#start}

Utilisez le setup fourni par l’éditeur de l’application pour votre système et votre architecture. Un setup hors ligne contient son payload. Un setup en ligne télécharge et vérifie la release selon le mode de confiance configuré et nécessite une connexion réseau.

Sur Windows, ouvrez le fichier `-setup.exe` ou `-websetup.exe`. Sur Linux, donnez au fichier `.run` le droit d’exécution, puis lancez-le :

```sh
chmod +x ./DemoApp-1.0.0-linux-x64-setup.run
./DemoApp-1.0.0-linux-x64-setup.run
```

Un setup Linux ouvre l’assistant graphique lorsqu’un bureau est disponible et utilise la console sinon. Lancez une installation personnelle avec votre compte habituel. Choisissez le périmètre partagé dans l’assistant lorsque l’éditeur le propose ; les droits seront demandés au moment nécessaire.

Si l’éditeur fournit un `.deb`, suivez plutôt les [instructions Debian](doc:install#debian) ; les pages de l’assistant ci-dessous concernent le `.run`.

## Parcourir les pages {#wizard}

```steps
{"items": [{"title": "Examiner l’application et les prérequis", "body": "Lisez l’accueil et la licence applicative lorsqu’elle est fournie. Installez les prérequis obligatoires absents et examinez les facultatifs.", "result": "Les prérequis obligatoires sont disponibles, ou l’assistant identifie clairement celui qui bloque la suite.", "troubleshooting": "Si la détection d’un runtime échoue, vérifiez la version et l’architecture demandées dans les [prérequis](doc:prerequisites)."}, {"title": "Choisir le périmètre, le dossier, les composants et les réglages", "body": "Sélectionnez un périmètre autorisé et un dossier d’installation vide, puis les composants facultatifs et les réglages. Les composants obligatoires restent sélectionnés. L’éditeur peut restreindre les choix.", "result": "Le récapitulatif indique la destination, le périmètre et les options souhaités.", "troubleshooting": "Pour une installation existante, utilisez la [maintenance](doc:maintenance) ; pour un autre ancien installeur, consultez la [migration](doc:updater-migration)."}, {"title": "Installer et lancer", "body": "Démarrez depuis le récapitulatif et autorisez l’élévation si elle est nécessaire pour une installation partagée ou un prérequis. Ouvrez l’application depuis la fin si ce choix est proposé.", "result": "L’installation se termine et l’application est disponible à l’emplacement choisi.", "troubleshooting": "Si un redémarrage est demandé, suivez la reprise ci-dessous. Sinon, conservez l’erreur et consultez le [dépannage](doc:troubleshooting)."}]}
```

```image
{"id":"wizard-options","src":"assets/wizard-options-fr.png","alt":"Le véritable assistant CyInstaller affichant les réglages de Demo App","controls":"minimal"}
```

Les images présentent une application de démonstration. Les pages et réglages disponibles proviennent du manifeste de l’éditeur ; une autre application peut proposer un assistant plus court.

## Demandes de redémarrage {#restart}

Si un prérequis impose de redémarrer avant de poursuivre, le setup enregistre les réponses et programme une reprise à la prochaine ouverture de session. Redémarrez, reconnectez-vous avec le même compte et laissez ce setup continuer. Une opération réussie qui nécessite un redémarrage renvoie le code `101` dans la CLI : il s’agit d’un succès accompagné d’une action supplémentaire.

## Installation silencieuse {#silent}

Un setup silencieux signale les erreurs par le code de sortie du processus, sans boîte de dialogue graphique. Attendez sa fin et distinguez l’annulation (`6`), la réussite nécessitant un redémarrage (`101`) et une même version déjà installée en bon état (`18`).

Pour une première installation, fournissez le dossier autorisé et les réponses :

```powershell
.\DemoApp-1.0.0-win-x64-setup.exe --silent --install-prereqs --options answers.json
```

```sh
./DemoApp-1.0.0-linux-x64-setup.run --silent --install-prereqs --options answers.json
```

Préparez `answers.json` selon les [options et composants](doc:options#answers). Le mode silencieux vérifie toujours la destination, les réponses et les droits requis. Utilisez `--log` pour diagnostiquer un échec.

Lorsqu’un **setup hors ligne contenant son paquet** est relancé sur une application enregistrée dont le dossier existe encore, Windows et Linux appliquent les mêmes règles :

| Version du setup | Comportement | Code de sortie |
| --- | --- | --- |
| Plus récente que la version installée | Mise à jour dans le dossier enregistré, avec conservation du périmètre et des options. | `0` en cas de réussite, ou `101` si un redémarrage est nécessaire. |
| Identique à la version installée | Réparation des fichiers manquants/modifiés, du manifeste perdu ou d’un reçu reconstruit. Une installation en bon état reste inchangée. | `0` après réparation ; `18` si aucune réparation n’est nécessaire. |
| Plus ancienne que la version installée | Conservation de l’installation plus récente. | `0`, avec `up_to_date`. |

Pour demander explicitement un retour à une version antérieure, ajoutez `--allow-downgrade` à son setup hors ligne. Les paramètres de première installation `--dir`, `--options` et `--set` ne déplacent ni ne reconfigurent une installation pendant une mise à jour silencieuse. Utilisez la [maintenance](doc:maintenance#modify) pour les réglages et une migration prise en charge pour le déplacement.

Si tout le dossier applicatif a disparu, suivez la [récupération d’installation](doc:maintenance#recovery). Pour les mises à jour habituelles de l’application, consultez les [mises à jour](doc:updates).

## Installer le paquet Debian/Ubuntu {#debian}

Lorsque l’éditeur propose un `.deb` pour votre architecture, téléchargez-le depuis la release GitHub de l’application et installez ce fichier local :

```sh
sudo apt install ./DemoApp-1.0.0-linux-x64.deb
```

APT enregistre une installation partagée sous `/opt/<identifiant-applicatif>` et peut récupérer les dépendances manquantes depuis les dépôts configurés de votre distribution. Aucun dépôt APT éditeur n’est nécessaire. Ce format installe un ensemble fixe de composants et un lanceur dans le menu des applications ; les choix de périmètre, de destination et de composants de l’assistant `.run` ne s’appliquent pas. Ouvrez ensuite l’application normalement et utilisez sa [commande de mise à jour GitHub](doc:updates#linux-packages) pour les prochaines releases. Pour la suppression et la réparation, voir la [maintenance Debian](doc:maintenance#debian).

Une source APT éditeur facultative est installée uniquement si le paquet a été construit avec cette option activée. L’installation du paquet local ne lance pas automatiquement `apt update`. Si APT signale des dépendances absentes ou une opération interrompue, résolvez cette erreur avant de réessayer ; ne décompressez pas manuellement l’application sur les fichiers installés.
