---
id: troubleshooting
title: Dépannage
description: Résoudre les erreurs courantes d’installation, de mise à jour, de signature et de prérequis.
section: Manuel
parent: overview
order: 50
sourceRevision: 2
previous: updates
next:
---

## Partir du résultat {#diagnose}

Relevez `cyinstall --version`, la commande ou l’action du setup, le système, l’architecture et le code de sortie. Ajoutez `--log operation.log` pour conserver un journal dédié. Une recherche renvoyant `100` ou un téléchargement renvoyant `102` ne constitue pas un échec ordinaire. Voir la [référence complète des codes](doc:protocol#codes).

| Symptôme | Vérification et solution | Reconnaître la réussite |
| --- | --- | --- |
| Manifeste refusé | Lancez `manifest validate` et corrigez le champ, la clé publique ou le chemin d’exécutable indiqué. | La validation réussit avant de générer le setup. |
| Application introuvable | Utilisez le moteur installé et vérifiez `list`, `--app`, le compte et le périmètre. Réservez `repair --dir` à une installation déjà gérée. | L’identifiant et la version installée attendus sont retrouvés. |
| Application encore ouverte / opération verrouillée | Enregistrez le travail, fermez l’application ou attendez l’opération en cours. Une intégration fournit le vrai `--wait-pid`. | Une seule opération s’exécute et applique après fermeture. |
| Demande administrateur refusée | Reprenez l’élévation ou choisissez un périmètre personnel autorisé. `--no-elevate` empêche volontairement l’élévation. | L’opération se termine dans le périmètre choisi. |
| Prérequis absent | Vérifiez `prereq check`, la version majeure/architecture demandée et l’installation détectée. | Les prérequis obligatoires sont détectés avant de continuer. |
| Paquet Linux introuvable | Vérifiez les dépôts de la distribution et les correspondances du manifeste ; utilisez l’équivalent pris en charge. | Le gestionnaire de paquets installe le prérequis demandé. |
| Fichiers installés manquants ou modifiés | Lancez `verify`, puis `repair` avec accès au payload correspondant. | Une seconde vérification indique l’état réparé des fichiers. |
| Aucun retour arrière disponible | Vérifiez si une version précédente a été conservée ou déjà consommée par un retour arrière. | Utilisez un setup de récupération pris en charge si aucune version n’est conservée. |
| Le setup Linux ouvre une console | Vérifiez la disponibilité d’un affichage graphique ; sinon poursuivez dans la console. | Le setup se termine avec l’interface disponible. |

## Un premier setup refuse la destination {#directory}

**Vérification :** s’agit-il d’une première installation dans un dossier contenant déjà des fichiers ? CyInstaller 0.1.0 le refuse avant les actions anciennes.

**Solution :** choisissez une destination vide distincte, ou appliquez la procédure vérifiée de désinstallation ancienne après sauvegarde. Ne supprimez pas le dossier aveuglément. Une installation déjà gérée passe par la maintenance/mise à jour. Voir les [destinations de migration](doc:updater-migration#directory).

**Réussite :** l’assistant atteint son récapitulatif pour une destination vide autorisée, avec les données d’origine conservées séparément.

## Une mise à jour ne se télécharge pas ou échoue à la vérification {#downloads}

**Vérification :** contrôlez la connexion, la confiance TLS du système, l’espace disponible et l’accès aux fichiers de release **sans authentification GitHub**. Le moteur ne consomme pas le jeton GitHub de l’éditeur. Vérifiez le canal et comparez les SemVer si aucune mise à jour n’est proposée.

**Solution :** rétablissez l’accès à la release signée et au payload d’origine. Si une signature ou une empreinte échoue, l’éditeur doit fournir un ensemble signé cohérent. Ne désactivez pas les vérifications, ne passez pas en HTTP et n’intégrez pas d’identifiant de l’éditeur dans l’application.

**Réussite :** `check` sélectionne la release attendue (`100`) et `update --download-only` renvoie `102` pour les fichiers vérifiés. Testez une demande explicite sans `--auto`.

## Protéger les données pendant la récupération {#data}

Copiez les données importantes avant d’expérimenter sur une installation endommagée. Une désinstallation complète est une opération de suppression, pas une réparation. Indiquez explicitement les catégories à conserver. Si la récupération ne retrouve pas automatiquement un reçu perdu, fournissez le dossier d’installation à `repair --dir`.

Lors d’une proposition de retour arrière au démarrage, choisissez de garder la nouvelle version ou de restaurer la précédente disponible. Une application avec confirmation du démarrage doit appeler `confirm` après une initialisation réussie ; sinon les démarrages non confirmés répétés peuvent déclencher cette proposition même si elle semble utilisable.

Ne partagez que l’extrait pertinent avec le mainteneur. Retirez les chemins privés, jetons et données applicatives des journaux avant toute publication publique.
