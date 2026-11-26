# CyInstaller 0.1.0

[English](VERSION.md) · [README](README.fr.md) · [Manuel](Documentation/Documentation.html#/fr/overview)

## État actuel

**En développement.** Il s’agit de la version déclarée par le [projet source](https://github.com/MrMybal/CyInstaller). Les versions d’applications générées par CyInstaller sont indépendantes de celle du moteur. Le protocole CLI et les formats de schéma JSON sont en version `1`.

## Fonctions implémentées

- Installation par manifeste, désinstallation standard/complète, vérification, réparation et modification.
- Composants, options typées, libellés localisés, réponses JSON, hooks, nettoyage des anciennes versions et intégrations natives.
- Manifestes de mise à jour signés, fichiers vérifiés, canaux, cache, retour arrière et confirmation du démarrage.
- Rotation de clé d’éditeur et élévation à la demande pour modifier une installation partagée.
- CLI et assistant CyUI Windows x64 ; moteur Linux x64/arm64, interface SDL3, setups `.run` et prérequis par gestionnaire de paquets.
- Génération de releases, workflows GitHub réutilisables, modèles applicatifs et client C++17 Windows.
- Manuel local anglais/français et licence applicative MIT.

## Limites connues et déploiements restant à réaliser

- macOS n’est pas implémenté. La release du moteur Windows est configurée pour x64 ; les champs d’architecture ne promettent pas d’autres binaires du moteur.
- L’en-tête client C++ est propre à Windows ; les applications Linux utilisent l’interface exécutable/JSON.
- Le retour arrière conserve une seule version installée précédente.
- Les compilations Linux portables ciblent glibc 2.28 et nécessitent des bibliothèques système/de bureau compatibles ; musl et chaque configuration graphique ne sont pas couverts par cette cible.
- La migration d’une application réelle, le déploiement des workflows hébergés et la couverture élargie de machines vierges/bureaux restent des travaux de développement.

Les limites ci-dessus ne constituent pas une liste exhaustive des bugs. Consultez les [limites des plateformes](Documentation/Documentation.html#/fr/platforms) et le [dépannage](Documentation/Documentation.html#/fr/troubleshooting).
