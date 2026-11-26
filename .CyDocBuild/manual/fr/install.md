---
id: install
title: Installer une application
description: Parcourir le setup et choisir le périmètre, les fichiers et les réglages d’installation.
section: Manuel
parent: overview
order: 10
sourceRevision: 1
---

## Lancer le setup {#start}

Utilisez le setup fourni par l’éditeur de l’application pour votre système et votre architecture. Un setup hors ligne contient son payload. Un setup en ligne télécharge la release signée et nécessite une connexion réseau.

Sur Windows, ouvrez le fichier `-setup.exe` ou `-websetup.exe`. Sur Linux, donnez au fichier `.run` le droit d’exécution, puis lancez-le :

```sh
chmod +x ./DemoApp-1.0.0-linux-x64-setup.run
./DemoApp-1.0.0-linux-x64-setup.run
```

Un setup Linux ouvre l’assistant graphique lorsqu’un bureau est disponible et utilise la console sinon. Lancez une installation personnelle avec votre compte habituel. Choisissez le périmètre partagé dans l’assistant lorsque l’éditeur le propose ; les droits seront demandés au moment nécessaire.

## Parcourir les pages {#wizard}

1. Lisez l’accueil et la licence de l’application, lorsqu’elle est fournie.
2. Vérifiez les prérequis. Certains sont facultatifs ; un prérequis obligatoire manquant doit être installé avant de poursuivre.
3. Choisissez le dossier et le périmètre d’installation. L’éditeur peut restreindre ces choix.
4. Sélectionnez les composants facultatifs et les réglages de l’application. Les composants obligatoires restent cochés.
5. Relisez le récapitulatif, puis lancez l’installation. Une autorisation administrateur peut être nécessaire pour une installation partagée ou un prérequis.
6. Sur la page de fin, ouvrez l’application si cette possibilité est proposée.

```image
{"id":"wizard-options","src":"assets/wizard-options-fr.png","alt":"Le véritable assistant CyInstaller affichant les réglages de Demo App","controls":"minimal"}
```

Les images présentent une application de démonstration. Les pages et réglages disponibles proviennent du manifeste de l’éditeur ; une autre application peut proposer un assistant plus court.

## Demandes de redémarrage {#restart}

Si un prérequis impose de redémarrer avant de poursuivre, le setup enregistre les réponses et programme une reprise à la prochaine ouverture de session. Redémarrez, reconnectez-vous avec le même compte et laissez ce setup continuer. Une opération réussie qui nécessite un redémarrage renvoie le code `101` dans la CLI : il s’agit d’un succès accompagné d’une action supplémentaire.

## Installation silencieuse {#silent}

Pour un déploiement administré, utilisez le setup de l’éditeur avec des réponses explicites :

```powershell
.\DemoApp-1.0.0-win-x64-setup.exe --silent --install-prereqs --options answers.json
```

```sh
./DemoApp-1.0.0-linux-x64-setup.run --silent --install-prereqs --options answers.json
```

Préparez `answers.json` avec les champs décrits dans [options et composants](doc:options#answers). Le mode silencieux ne rend pas valides un dossier interdit, une réponse incorrecte ou une élévation refusée. Pour diagnostiquer un problème, conservez le code de sortie et utilisez `--log`.

Après l’installation, consultez la [maintenance](doc:maintenance) et les [mises à jour](doc:updates).
