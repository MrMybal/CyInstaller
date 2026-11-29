# CyInstaller 0.1.1

[English](VERSION.md) · [README](README.fr.md) · [Manuel](Documentation/Documentation.html#/fr/overview)

## État actuel

**En développement.** Il s’agit de la version déclarée par le [projet source](https://github.com/MrMybal/CyInstaller). Les versions d’applications générées par CyInstaller sont indépendantes de celle du moteur. Le protocole CLI et les formats de schéma JSON sont en version `1`.

## Fonctions implémentées

- Installation par manifeste, désinstallation standard/complète, vérification, réparation et modification.
- Composants, options typées, libellés localisés, réponses JSON, hooks, nettoyage des anciennes versions et intégrations natives.
- Manifestes de mise à jour avec signature facultative, fichiers vérifiés, canaux, cache, retour arrière et confirmation du démarrage.
- Rotation de clé d’éditeur et élévation à la demande pour modifier une installation partagée.
- CLI et assistant CyUI Windows x64 ; moteur Linux x64/arm64, interface SDL3, setups `.run` et prérequis par gestionnaire de paquets.
- Génération de releases, workflows GitHub réutilisables, modèles applicatifs et client C++17 Windows.
- CyInstallerStudio natif français/anglais : édition de projet, validation, choix d’une clé de signature et génération locale des setups/releases.
- Format portable Windows/Linux avec updater autonome, état local isolé, payloads portables vérifiés, données préservées et retour arrière après déplacement du dossier.
- Manuel local anglais/français et licence applicative MIT.
- Guide complet d’implémentation applicative et de remplacement d’un updater existant, dans le manuel et en Markdown autonome anglais/français.
- Lecteur documentaire CyDoc 0.2.0, parcours utilisateur/développeur distincts, tutoriels guidés d’installation/mise à jour et dépannage par symptôme.

## Évolutions des sources sur main

Ces changements sont postérieurs à la compilation 0.1.1 publiée et nécessitent une compilation des sources actuelles.

- Réutilisation d’un dossier applicatif reconnu laissé par une désinstallation normale, avec conservation des fichiers extérieurs au paquet. Récupération du setup après perte du reçu et du manifeste local, sans accepter un dossier occupé quelconque.
- Désinstallation sans reçu depuis la CLI, l’interface ou les entrées système. Le reçu de suppression est reconstruit hors ligne ; si son inventaire est inconnu, tout le dossier applicatif reconnu est supprimé. Les données externes déclarées suivent les règles de conservation.
- Relance silencieuse d’un setup hors ligne sous Windows ou Linux : une version plus récente met à jour sur place, une même version répare les dommages ou retourne `18` si tout est en bon état, une version plus ancienne retourne `0` sans modification sauf demande `--allow-downgrade`. Le périmètre, l’emplacement et les options enregistrés sont conservés pendant la mise à jour.
- Une mise à jour depuis un paquet plus récent peut utiliser son manifeste si l’ancienne copie locale manque. Un dossier applicatif disparu relève de la réinstallation par setup plutôt que de la mise à jour depuis un paquet.

## Changements récents de la version 0.1.1

- Les setups récupèrent les enregistrements dont le dossier applicatif a disparu et restaurent les manifestes locaux perdus depuis une copie embarquée correspondante. La désinstallation signale un échec si son reçu actif ou son enregistrement ne peut être retiré.

## Changements précédents de la version 0.1.0

- Le Studio est distribué en setup Windows x64, `.run`/`.deb` Linux x64 et archives portables gérées pour les deux systèmes. Sa barre latérale ouvre son propre updater et préserve le parcours normal d’enregistrement/fermeture du projet. Les binaires Linux ciblent glibc 2.28+.
- Les releases du Studio utilisent la vérification GitHub sans clé depuis `MrMybal/CyInstaller`. Le dépôt est public et les recherches/téléchargements en ligne utilisent des requêtes anonymes. Linux arm64 reste une cible de compilation distincte depuis les sources.
- Les setups Windows et `.run` conservent le choix du dossier. Les guides embarqués préservent le vrai nom de l’application et expliquent la migration vers son dossier normal. Une correction du paquetage réutilise les binaires applicatifs validés.
- `{app.main_executable}` résout l’exécutable de la plateforme courante pour les manifestes d’installation et raccourcis partagés.

- Les mises à jour préparées mettent en cache le manifeste applicatif et le moteur fourni par la release avec le payload. Cet ensemble vérifié peut être appliqué hors ligne ; les prérequis externes ou hooks utilisant le réseau peuvent encore nécessiter une connexion.
- La fenêtre de mise à jour prépare les fichiers pendant que l’application reste ouverte, puis demande sa fermeture normale. Lorsqu’elle est demandée, la relance tente aussi de redémarrer la version installée après un échec d’application ou une mise à jour devenue inutile. Les moteurs délégués conservent leur véritable code de sortie.
- Les applications peuvent demander l’annulation par le client C++ Windows ou l’interface de processus du système, y compris lorsque le moteur se relocalise ou s’élève.
- Les transactions interrompues sont récupérées avant la lecture de l’état d’installation. Une récupération incomplète conserve sa sauvegarde et son journal de diagnostic. La réparation en mode installé ou un setup hors ligne compatible peut reconstruire un reçu endommagé ; la vérification signale le code `13` tant que l’inventaire complet des fichiers n’est pas rétabli.
- Les mises à jour gèrent les composants supprimés ou renommés tout en conservant la propriété des intégrations de registre personnalisées. Les payloads et moteurs en cache sont revérifiés avant utilisation, et le retour arrière ignore la version quittée sauf si une mise à jour est obligatoire.

Consultez les [mises à jour](Documentation/Documentation.html#/fr/updates), la [récupération](Documentation/Documentation.html#/fr/maintenance/recovery) et l’[annulation depuis l’application](Documentation/Documentation.html#/fr/integration/cancel) pour les procédures et les limites propres au portable.

## Formats d’installateurs Linux

- Sélection des `.run`, `.deb` ou des deux dans une même release Linux par le manifeste du moteur et le Studio ; la sortie portable reste indépendante.
- Mise à jour des paquets Debian natifs depuis les assets GitHub vérifiés par installation du fichier local avec APT, avec réparation, suppression et retour arrière adaptés au paquet. Les trois modes de vérification s’appliquent. Aucun dépôt APT éditeur n’est nécessaire.
- Configuration APT éditeur facultative par HTTPS et clé publique OpenPGP dédiée. La publication du dépôt APT signé reste une opération distincte de l’éditeur.
- Les paquets Debian ont des composants fixes et un dossier d’installation machine ; les données personnelles utilisent le stockage XDG normal de l’application. Leur cycle de vie nécessite APT/dpkg et la génération nécessite `dpkg-deb` (`gpg` si la source APT facultative est activée).

## Limites connues et déploiements restant à réaliser

- macOS n’est pas implémenté. La release du moteur Windows est configurée pour x64 ; les champs d’architecture ne promettent pas d’autres binaires du moteur.
- L’en-tête client C++ est propre à Windows ; les applications Linux utilisent l’interface exécutable/JSON.
- Le retour arrière conserve une seule version installée précédente.
- Les compilations Linux portables ciblent glibc 2.28 et nécessitent des bibliothèques système/de bureau compatibles ; musl et chaque configuration graphique ne sont pas couverts par cette cible.
- La migration d’une application réelle, le déploiement des workflows hébergés et la couverture élargie de machines vierges/bureaux restent des travaux de développement.
- Les binaires Studio publiés sont x64. Les releases Linux ciblent glibc 2.28+ avec les bibliothèques graphiques compatibles ; arm64 reste une cible distincte de compilation depuis les sources.

Les limites ci-dessus ne constituent pas une liste exhaustive des bugs. Consultez les [limites des plateformes](Documentation/Documentation.html#/fr/platforms) et le [dépannage](Documentation/Documentation.html#/fr/troubleshooting).

## Modes de signature et de confiance

Le moteur et le Studio proposent trois modes de vérification des mises à jour : GitHub sans clé, Ed25519 et autorité racine séparée. Une signature locale ou un workflow Actions explicitement demandé peut être choisi ; la génération locale ne lance aucun workflow. La racine autorise/révoque les clés Ed25519 par un document public versionné et expirant. Les clients refusent les changements implicites de politique et conservent les révocations observées ; une installation en mode GitHub adopte une politique signée par une mise à jour, dans ce sens uniquement. Un setup en ligne vérifie la release avec la politique avec laquelle il a été construit. Voir le [guide de sécurité](Documentation/Documentation.html#/fr/security/trust-modes) et les [prérequis Actions](Documentation/Documentation.html#/fr/publishing/signing-actions).

Les nouveaux projets Studio démarrent en mode GitHub et ne nécessitent aucune clé pour valider ou générer. Créer une clé de release sélectionne Ed25519 ; les manifestes importés sans mode explicite conservent Ed25519. La vérification est native dans le moteur. En mode racine, l’autorisation publiée doit être à jour ; une copie authentique embarquée dans un ancien setup ou une ancienne release peut avoir expiré, tandis que la génération exige toujours une autorisation valide.
