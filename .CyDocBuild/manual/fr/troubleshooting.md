---
id: troubleshooting
title: Dépannage
description: Résoudre les erreurs courantes d’installation, de mise à jour, de signature et de prérequis.
section: Manuel
parent: overview
order: 50
sourceRevision: 1
---

## Partir du résultat {#diagnose}

Relevez `cyinstall --version`, la commande ou l’action du setup, le système, l’architecture et le code de sortie. Ajoutez `--log operation.log` pour conserver un journal dédié. Une recherche renvoyant `100` ou un téléchargement renvoyant `102` ne constitue pas un échec ordinaire. Voir la [référence complète des codes](doc:protocol#codes).

| Symptôme | Action suivante |
| --- | --- |
| Manifeste refusé | Lancez `manifest validate` ; corrigez le champ indiqué et utilisez une vraie clé publique générée. |
| Application introuvable | Utilisez le moteur de son dossier `_cyinstall/` ou le bon `--app` ; consultez `cyinstall list`. |
| Application encore ouverte | Fermez ses fenêtres/processus ; une intégration doit fournir le véritable `--wait-pid`. |
| Opération verrouillée | Laissez finir l’autre installation/mise à jour ; ne lancez pas plusieurs opérations simultanées pour la même application. |
| Demande administrateur refusée | Reprenez le parcours d’élévation ou choisissez un périmètre personnel autorisé. `--no-elevate` empêche volontairement la demande. |
| Prérequis absent | Examinez `prereq check`, la version détectée et la version majeure/architecture de runtime demandée. |
| Paquet Linux introuvable | Vérifiez les dépôts et le nom du paquet ; installez l’équivalent pris en charge ou adaptez les correspondances du manifeste. |
| Erreur réseau/téléchargement | Vérifiez la connexion, la confiance TLS et l’hôte de release autorisé ; ne remplacez pas HTTPS par HTTP. |
| Signature ou empreinte incorrecte | Récupérez les fichiers signés d’origine ; vérifiez qu’ils n’ont pas changé après signature. Ne contournez pas la vérification. |
| Fichiers installés manquants/modifiés | Lancez `verify`, puis `repair` avec accès au payload correspondant. |
| Aucun retour arrière disponible | Aucune version précédente n’est conservée, ou elle a été consommée par un retour arrière antérieur. |
| Le setup Linux ouvre une console | Aucun affichage graphique exploitable n’est disponible ; le setup peut continuer en console. |

## Protéger les données pendant la récupération {#data}

Copiez les données importantes avant d’expérimenter sur une installation endommagée. Une désinstallation complète est une opération de suppression, pas une réparation. Indiquez explicitement les catégories à conserver. Si la récupération ne retrouve pas automatiquement un reçu perdu, fournissez le dossier d’installation à `repair --dir`.

Lors d’une proposition de retour arrière au démarrage, choisissez de garder la nouvelle version ou de restaurer la précédente disponible. Une application avec confirmation du démarrage doit appeler `confirm` après une initialisation réussie ; sinon les démarrages non confirmés répétés peuvent déclencher cette proposition même si elle semble utilisable.

Ne partagez que l’extrait pertinent avec le mainteneur. Retirez les chemins privés, jetons et données applicatives des journaux avant toute publication publique.
