---
id: updater-migration
title: Remplacer un updater existant par CyInstaller
description: Basculer les installations et les commandes de mise à jour vers un moteur unique en conservant les données.
section: Développeurs
parent: app-adoption
order: 106
sourceRevision: 8
previous: app-adoption
next: integration
---

## Définir le basculement {#scope}

La migration est terminée lorsque toutes les mises à jour prises en charge par la nouvelle application passent par CyInstaller : recherches automatiques, menu, notifications, téléchargements, application, relance et retour arrière. Conservez au besoin l’interface propre au produit, raccordée au moteur installé. Réalisez les [étapes d’implémentation applicative](doc:app-adoption) avec cette procédure.

Partez de l’updater et de l’installeur réellement présents. Retrouvez leurs appels au démarrage, minuteries, actions de menus/notification, processus d’arrière-plan, services, tâches planifiées, téléchargements, scripts d’extraction/remplacement, relance, dépendances, réglages et workflow de release. Relevez les dossiers de configuration/données de l’application et ceux contenant le travail créé par l’utilisateur. Le nom de l’ancien updater ne suffit pas à décrire son déploiement.

| Comportement existant | Remplacement CyInstaller | Changement dans l’application |
| --- | --- | --- |
| Interroger GitHub/latest ou un autre flux de versions | `check` / `check --auto` | Faire passer les recherches manuelles et automatiques par un adaptateur unique. |
| Télécharger un ZIP applicatif ou un delta | `update --download-only` ou la fenêtre | Retirer les téléchargements de payload applicatif du code de l’application. |
| Extraire, copier, patcher, renommer ou lancer un script de remplacement | `update --apply` ou la fenêtre | Confier au moteur les changements de fichiers gérés. |
| Élever les droits de l’updater | Élévation du moteur selon le périmètre | Garder l’application normale sans élévation. |
| Relancer et afficher les nouveautés | `--relaunch` et `--cy-updated-from` | Conserver l’enregistrement des documents et la gestion des arguments de démarrage. |
| Entretenir une copie de retour arrière | Version précédente conservée par CyInstaller | Retirer l’ancien mécanisme du nouveau parcours de mise à jour. |
| Stocker le canal et l’intervalle de recherche | Valeurs du manifeste, puis `config` | Convertir seulement les préférences correspondantes après installation. |

## Distinguer le premier relais des mises à jour normales {#bootstrap}

| Installation actuelle | Action suivante |
| --- | --- |
| Installation CyInstaller valide avec le même `app.id` | Mettre à jour par son moteur installé ; ne pas lancer une seconde installation initiale. |
| Copie portable CyInstaller valide avec le même `app.id` | Mettre à jour par le moteur local de cette copie, en conservant son état et ses données portables. |
| Application installée par un autre système | Réaliser une première installation par setup CyInstaller en préservant les données utiles. |
| Ancienne application portable avec un autre updater ou sans updater | Distribuer la première archive portable CyInstaller de confiance, l’extraire dans un dossier distinct et transférer explicitement les données portables utiles. Conserver une distribution portable. |
| Installation censée être gérée mais sans moteur/enregistrement | Proposer réparation ou setup connu ; ne pas fabriquer de reçu ni reprendre l’ancien updater. |
| Copie portable censée être gérée mais sans moteur/état | Restaurer une archive portable connue en préservant ses données utilisateur locales ; ne pas utiliser la réparation d’une installation classique ni fabriquer d’état portable. |
| Compilation explicitement destinée au développement | Désactiver la mise à jour automatique ou utiliser une installation d’essai isolée. |

Copier `cyinstall` dans un dossier ne crée pas une installation gérée. L’installeur établit le reçu, la clé de confiance, `_cyinstall/app-install.json` et les enregistrements système. `repair --dir` peut récupérer une installation déjà gérée dont le reçu manque ; il n’importe pas une installation ancienne quelconque. Laissez le moteur gérer ses métadonnées.

Pour les distributions portables, `cyinstall release` crée le premier `*-portable.zip` avec moteur, marqueur, politique de vérification et reçu relatif déjà présents, sans enregistrement système. Utilisez cette archive générée pour le premier relais d’une ancienne application portable. Conservez l’identifiant applicatif et la confiance de signature existants lorsqu’ils s’appliquent, faites correspondre explicitement ses anciens dossiers de données, puis raccordez l’application à son moteur local selon l’[intégration portable](doc:app-adoption#portable). Les mises à jour suivantes utilisent le payload portable vérifié. Les procédures ci-dessous de setup/destination/nettoyage ancien concernent les applications installées ; les mises à jour portables n’exécutent pas ces intégrations système.

L’ancienne application installée ne peut pas lire le nouveau protocole avant d’avoir été mise à niveau. Deux relais sont possibles :

1. Distribuer le premier setup CyInstaller hors ligne par le canal de téléchargement/support de confiance déjà établi et demander aux utilisateurs existants de l’exécuter.
2. Si l’ancien canal est maintenu, y publier une dernière version de transition qui propose ou lance ce setup. Son rôle de migration se limite au relais vers le setup vérifié après enregistrement du travail et fermeture de l’ancienne application. Elle ne doit pas appliquer elle-même le nouveau payload applicatif.

Pour une transition automatique, vérifiez le setup par le mécanisme de confiance de l’éditeur déjà établi avant de l’exécuter. Une empreinte téléchargée avec un binaire non vérifié n’authentifie pas son éditeur. Si l’ancien système ne peut établir cette confiance, utilisez le relais manuel par setup. La nouvelle application possède un adaptateur CyInstaller unique et aucun repli automatique sur l’ancien updater. Conservez l’ancien flux seulement pour joindre les anciens clients pendant la période de transition annoncée.

## Choisir un dossier d’installation valide {#directory}

Si une désinstallation précédente a laissé un reçu alors que tout le dossier applicatif enregistré est absent, le setup permet une [réinstallation depuis son propre paquet](doc:maintenance#recovery) en conservant le périmètre, la confiance, les options et les emplacements des données. Le dossier proposé utilise le vrai nom de l’application sous le parent précédent. Cette récupération ne renomme pas une installation encore présente et ne nécessite pas de supprimer manuellement son reçu/registre.

Une installation déjà gérée dont le reçu a été perdu/endommagé possède un parcours de récupération : un setup connu de même version la répare, et un plus récent la met à jour grâce aux métadonnées `_cyinstall/`. Cette exception ne transforme pas un ancien dossier occupé quelconque en destination valide pour une première installation. Voir la [récupération du reçu](doc:maintenance#recovery).

Dans CyInstaller 0.1.1, une première installation refuse un dossier cible **non vide**. Ce contrôle précède `legacy.actions` : déclarer l’ancien désinstalleur dans `legacy` ne permet donc pas d’installer dans son dossier encore occupé. Les seuls dossiers occupés qu’un setup accepte sont les dossiers CyInstaller de l’application elle-même : une installation de la même application dont les enregistrements sont perdus, ou le dossier laissé par sa désinstallation CyInstaller. Les fichiers qui ne font pas partie du paquet y sont conservés.

**Conservez le nom et le dossier normaux de l’application.** N’ajoutez jamais `-CyInstaller`, `-Installer` ou `-Setup` pour contourner le contrôle du dossier non vide. Pour MonApp, le dossier par défaut est `MonApp`. Gardez les valeurs par défaut du moteur ou déclarez explicitement ces mêmes chemins fondés sur le nom de l’application :

```json
{
  "install": {
    "scopes": ["user", "machine"],
    "default_scope": "user",
    "default_dir": {
      "user": "{programs}/{app.name}",
      "machine": "{programfiles}/{app.name}"
    },
    "allow_custom_dir": true
  }
}
```

Si la cible normale contient une installation gérée par un autre système, fermez ses processus, sauvegardez et préservez sa configuration/ses données hors du dossier du programme, puis exécutez la procédure vérifiée de désinstallation/migration ancienne **avant de lancer le setup CyInstaller**. Vérifiez que la cible est disponible sans supprimer de fichiers utilisateur non identifiés, puis installez dans le dossier normal de l’application. Si l’ancien programme occupe déjà un autre emplacement, la destination normale convient lorsqu’elle est vide ; vérifiez que son désinstalleur ne peut retirer la nouvelle destination ni supprimer les données partagées. Gardez l’identité, les emplacements de données et le périmètre personnel/machine stables. Un numéro de version ou une technologie d’installation n’a pas sa place dans le dossier d’installation par défaut.

Pour les installations CyInstaller utilisant déjà un dossier avec un suffixe incorrect, corrigez les valeurs par défaut des nouvelles installations et préparez un déplacement pris en charge ou une désinstallation/réinstallation contrôlée avec conservation des données. Changer `install.default_dir` ne déplace pas une application installée. Ne renommez pas son dossier dans l’Explorateur et ne fabriquez pas de reçus/chemins de registre. Les copies portables conservent leur mécanisme distinct de déplacement de dossier pris en charge.

Pour un déploiement scripté sur une application existante, un setup hors ligne plus récent peut être relancé avec `--silent` : il met à jour dans le dossier enregistré et conserve le périmètre et les options. Les paramètres de première installation `--dir`, `--options` et `--set` ne déplacent ni ne reconfigurent cette installation. Voir le [tableau du setup silencieux](doc:install#silent). Si vous choisissez une suppression avec un reçu perdu, sauvegardez les fichiers placés dans le dossier du programme : une désinstallation avec inventaire reconstruit peut supprimer tout ce dossier.

## Conserver la configuration et les données {#data}

Fermez d’abord l’ancienne application, son updater et tout processus écrivant en arrière-plan. Une première installation ne découvre pas et n’arrête pas automatiquement n’importe quel ancien service. Réalisez une sauvegarde hors des racines d’installation ancienne et nouvelle, et vérifiez sa restauration.

Privilégiez la conservation des emplacements existants de configuration/données en déclarant leurs chemins exacts dans le nouveau manifeste si les formats restent compatibles. Cela évite de déplacer inutilement les données personnelles. Gardez les projets utilisateur à leurs propres emplacements ; ils ne sont pas des fichiers du programme.

Si les chemins doivent changer, prévoyez une migration contrôlée avec une politique de conflits documentée. Convertissez explicitement les anciens réglages ; n’importez pas l’état arbitraire d’un updater, ses exécutables en cache, URL de téléchargement ou identifiants de signature comme métadonnées CyInstaller de confiance. Une fois l’installation gérée créée, transférez les choix adaptés avec `config` et ses paramètres documentés. Gardez `app.id` et la clé d’éditeur de la nouvelle installation intacts.

## Configurer les actions anciennes avec précision {#legacy}

`legacy.detect` est une liste OU : un seul critère correspondant déclenche la liste ordonnée des actions. Utilisez des chemins ou clés de désinstallation propres à l’application. Les actions précèdent l’application des nouveaux fichiers. Réglez `on_failure: "abort"` si un échec rend la poursuite dangereuse.

Le traitement ancien peut aussi s’exécuter lors des mises à jour suivantes. Utilisez un marqueur d’ancienne installation qui ne correspond plus après une migration réussie, et rendez les actions sûres à réessayer. Un dossier de configuration conservé ou la nouvelle installation ne convient pas comme marqueur d’ancienne version.

Ce **fragment Windows** illustre la récupération d’un dossier précis de données, suivie de l’ancien désinstalleur enregistré. Il convient lorsque l’ancien programme occupe un autre emplacement et que la destination normale est déjà vide. Si l’ancien programme occupe cette destination, migrez les données nécessaires et désinstallez-le avant le setup comme expliqué ci-dessus ; ces actions ne contournent pas le contrôle de la cible :

```json
{
  "legacy": {
    "detect": [
      {
        "type": "registry_key",
        "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1"
      }
    ],
    "actions": [
      {
        "type": "migrate",
        "from": "{appdata}/Cyberalien/MonApp Legacy",
        "to": "{paths.config}",
        "mode": "merge_keep_target",
        "on_failure": "abort"
      },
      {
        "type": "run_uninstaller",
        "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1",
        "timeout_s": 120,
        "on_failure": "abort"
      }
    ]
  }
}
```

Examinez `QuietUninstallString`/`UninstallString` et les effets de l’ancien désinstalleur ; les paramètres varient selon l’outil. N’inventez pas d’arguments silencieux universels. Une migration Linux emploie les véritables chemins et actions disponibles plutôt qu’une détection de registre Windows.

L’action `migrate` **déplace les données** ; elle ne promet pas une sauvegarde conservée. Avec `merge_keep_target`, les fichiers déjà présents à destination gagnent ; le dossier source peut ensuite être supprimé si les protections de chemins l’autorisent, y compris les versions sources de fichiers en conflit qui n’ont pas été copiées. `merge_overwrite` remplace les fichiers correspondants. `move_if_target_empty` ignore une destination non vide. Les sources absentes sont ignorées. Utilisez des dossiers source et destination distincts, sans imbrication, et gardez la sauvegarde indépendante jusqu’à validation de la migration et de sa récupération.

Les désinstalleurs externes, l’installation des prérequis et les déplacements anciens ne sont pas tous annulés par la transaction des nouveaux fichiers. Si l’installation échoue après le nettoyage ancien, la restauration peut nécessiter l’installeur précédent de confiance et la sauvegarde. Prévoyez cette récupération. Reportez le nettoyage destructif s’il ne peut précéder sans risque une nouvelle installation confirmée.

## Remplacer le code et le paquetage {#replace}

Introduisez l’adaptateur CyInstaller, puis raccordez-y les commandes de mise à jour existantes. Retirez la planification automatique de l’ancien updater à l’initialisation de la nouvelle application. Retirez ses seuls paquets, helpers, enregistrements de services/tâches et scripts d’application de payload après vérification de leur absence d’autre usage. Arrêtez/désenregistrez les composants anciens installés par l’étape de migration propre à l’application.

Conservez le réseau sans rapport, les outils de téléchargement applicatifs, les contrôles de fonctionnement et la récupération de documents. Traduisez les préférences anciennes seulement lorsque leur sens correspond aux nouveaux réglages. Un échec de CyInstaller doit produire une erreur récupérable avec possibilité de réessai/setup manuel ; il ne doit pas déclencher l’ancien updater.

Adaptez le pipeline pour que **chaque** future release applicative comporte l’ensemble complet des fichiers CyInstaller, signé lorsque sa politique l’exige. Retirez l’étape de paquetage de l’ancien updater lorsqu’elle ne sert plus aux clients de transition restants. Alignez la version affichée par le logiciel, le changelog, le tag et la version applicative de `update.json`.

Publiez une première release gérée et une seconde version supérieure pour démontrer le parcours complet. Ne donnez pas à `--previous` un document d’updater antérieur à CyInstaller, sauf s’il s’agit déjà d’un manifeste CyInstaller compatible avec le même identifiant et la même chaîne de confiance. Voir la [production des releases](doc:app-adoption#release) et les [conditions de distribution](doc:app-adoption#ci).

## Vérifier avant de basculer les utilisateurs {#acceptance}

| Scénario | Résultat attendu |
| --- | --- |
| Setup neuf en périmètre personnel | Application, moteur et reçu existent ; la commande applicative de mise à jour ouvre CyInstaller. |
| Ancienne installation avec réglages/projets représentatifs | Destination valide, données conservées et ancienne activité de mise à jour arrêtée. |
| Destination volontairement occupée | Refus avant nettoyage ancien ; fichiers existants intacts. |
| Version gérée `1.0.0` vers `1.1.0` | Recherche, vérification, téléchargement, application et relance par le moteur. |
| Choix Plus tard ou élévation annulée | Application utilisable ; aucun updater concurrent n’est lancé. |
| Hors ligne, signature/empreinte invalide ou application encore ouverte | Erreur claire, vérifications conservées et données préservées. |
| Confirmation du démarrage et retour arrière disponible | Confirmer le démarrage sain et essayer le relais `103` dans un cas contrôlé séparé. |
| Désinstallation complète avec conservation de configuration | Respect des catégories déclarées et projets personnels intacts. |
| Nouvelle tentative de setup/migration | Installation gérée reconnue ; actions destructives initiales non rejouées aveuglément. |

Le basculement est prêt lorsque l’adaptateur, le manifeste, le premier relais, la conservation des données, la production de release et une vraie mise à jour par le moteur fonctionnent ensemble. Inscrivez les instructions de récupération et limites de plateforme propres au produit dans sa documentation. Ne présentez pas une autre application comme migrée parce que ce guide ou un modèle de setup existe.
