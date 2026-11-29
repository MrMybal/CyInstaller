---
id: troubleshooting
title: Dépannage
description: Résoudre les erreurs courantes d’installation, de mise à jour, de signature et de prérequis.
section: Manuel
parent: overview
order: 50
sourceRevision: 9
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

**Vérification :** s’agit-il d’une première installation dans un dossier contenant déjà des fichiers ? CyInstaller 0.1.1 le refuse avant les actions anciennes.

**Solution :** choisissez une destination vide distincte, ou appliquez la procédure vérifiée de désinstallation ancienne après sauvegarde. Ne supprimez pas le dossier aveuglément. Une installation déjà gérée passe par la maintenance/mise à jour. Voir les [destinations de migration](doc:updater-migration#directory).

**Réussite :** l’assistant atteint son récapitulatif pour une destination vide autorisée, avec les données d’origine conservées séparément.

S’il s’agit du dossier reconnu de cette application CyInstaller, relancez le setup de confiance vers cette destination : un marqueur valide de la même application ou le fichier `former-install.json` du moteur peut permettre la récupération sans supprimer les fichiers étrangers au paquet. Un reçu encore actif avec un dossier applicatif disparu relève de la [récupération par setup](doc:maintenance#recovery). Ne fabriquez pas de marqueur et n’ajoutez pas de suffixe d’installeur pour contourner le contrôle de destination.

## Une mise à jour ne se télécharge pas ou échoue à la vérification {#downloads}

Sur Windows, un proxy d’entreprise peut s’authentifier avec la session Windows courante. Cette authentification du proxy ne donne pas accès aux releases GitHub privées et ne remplace pas des fichiers applicatifs accessibles anonymement.

**Vérification :** contrôlez la connexion, la confiance TLS du système, l’espace disponible et l’accès aux fichiers de release **sans authentification GitHub**. Le moteur ne consomme pas le jeton GitHub de l’éditeur. Vérifiez le canal et comparez les SemVer si aucune mise à jour n’est proposée.

**Solution :** rétablissez l’accès à la release d’origine et au payload. Si une signature exigée ou une empreinte échoue, l’éditeur doit fournir un ensemble cohérent conforme à la politique de vérification installée. Ne désactivez pas les vérifications, ne passez pas en HTTP et n’intégrez pas d’identifiant de l’éditeur dans l’application.

**Réussite :** `check` sélectionne la release attendue (`100`) et `update --download-only` renvoie `102` pour les fichiers vérifiés. Testez une demande explicite sans `--auto`.

## Appliquer une mise à jour préparée sans réseau {#offline}

**Vérifier :** la préparation doit avoir terminé avec `102` pour la version souhaitée, dans la même copie applicative et le même périmètre. Son cache local doit encore contenir les métadonnées vérifiées et toute signature exigée, le manifeste applicatif, le payload et les fichiers du moteur nécessaires à cette release. Vérifiez si un prérequis externe ou un hook nécessite encore le réseau.

**Corriger :** si la préparation était incomplète ou si le cache a été supprimé/endommagé, rétablissez le réseau et préparez à nouveau. Ne remplacez pas les fichiers par des fichiers non vérifiés et ne désactivez pas les contrôles d’empreinte. Si l’ensemble préparé reste complet et valide, utilisez `update --apply` sur la même copie.

**Réussite :** le remplacement utilise les fichiers préparés, puis l’application démarre avec la version et les données attendues.

## Reçu endommagé ou vérification toujours incomplète {#receipt}

**Vérifier :** recherchez `receipt.damaged.json`, `receipt_rebuilt` dans le résultat JSON ou un message indiquant que le reçu ne liste pas encore les fichiers. Les métadonnées d’origine dans `_cyinstall/` doivent identifier l’installation gérée existante.

**Corriger :** pour une application installée, lancez `repair --dir` sur son véritable dossier ou relancez le setup hors ligne connu de même version ou plus récent. Terminez la réparation avant de modifier les composants. Pour une copie portable, restaurez une archive portable connue en préservant ses données locales. Si le retour arrière transactionnel échoue, conservez `transaction.failed.json`, les sauvegardes et les journaux pour le mainteneur ; n’effacez pas les éléments restants nécessaires à la récupération.

**Réussite :** la réparation a reconstruit l’inventaire et `verify` réussit. Un reçu reconstruit seul ne prouve pas que les fichiers ont été vérifiés.

Pour retirer une application dont le reçu est perdu, utilisez son entrée de désinstallation système ou `uninstall --app <id>` du moteur. Il reconstruit le reçu de suppression hors ligne si l’installation peut être identifiée. **Sans inventaire connu, tout le dossier applicatif reconnu est supprimé**, y compris les fichiers personnels placés dedans. Copiez ces fichiers ailleurs avant de confirmer ; les données externes déclarées suivent toujours le mode de conservation choisi. Voir la [désinstallation](doc:maintenance#uninstall).

## Protéger les données pendant la récupération {#data}

Copiez les données importantes avant d’expérimenter sur une installation endommagée. Une désinstallation complète est une opération de suppression, pas une réparation. Indiquez explicitement les catégories à conserver. Si la récupération ne retrouve pas automatiquement un reçu perdu, fournissez le dossier d’installation à `repair --dir`.

Lors d’une proposition de retour arrière au démarrage, choisissez de garder la nouvelle version ou de restaurer la précédente disponible. Une application avec confirmation du démarrage doit appeler `confirm` après une initialisation réussie ; sinon les démarrages non confirmés répétés peuvent déclencher cette proposition même si elle semble utilisable.

Ne partagez que l’extrait pertinent avec le mainteneur. Retirez les chemins privés, jetons et données applicatives des journaux avant toute publication publique.

## Refus de confiance ou signature {#trust-modes}

Vérifiez d’abord le mode enregistré dans le reçu. Les nouveaux projets Studio n’exigent aucune clé en mode GitHub ; les manifestes importés sans `signing.mode` exigent toujours Ed25519. Si une copie GitHub a appliqué une release signée, elle exige désormais cette politique : les releases non signées suivantes ou les clés étrangères sont refusées. En mode racine, vérifiez la version mémorisée, l’expiration de l’autorisation publiée et ses clés autorisées : une ancienne politique ne peut annuler une révocation. Une copie expirée dans un ancien setup ou une ancienne release ne bloque ni l’installation ni la mise à jour ; c’est l’autorisation publiée qui doit être en cours de validité. Un brouillon marqué `CYINSTALLER-SIGNING-PENDING.json` doit être finalisé avant publication. Le mode GitHub sans clé est un choix initial explicite, jamais une solution à une signature invalide. Voir [sécurité](doc:security#trust-modes) et [signature distante](doc:publishing#signing-actions).
