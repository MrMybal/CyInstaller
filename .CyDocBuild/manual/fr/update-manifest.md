---
id: update-manifest
title: Manifeste de mise à jour signé
description: Comprendre update.json, les fichiers par plateforme, l’importance et la délégation de protocole.
section: Référence
order: 250
sourceRevision: 2
previous: publishing
next: update-fields
---

## Générer plutôt que modifier {#generate}

`update.json` décrit une release et sa politique publique `signing`. `release` produit sa preuve `update.json.sig` (signature Ed25519 ou bundle Sigstore/cosign) selon le [mode choisi](doc:security#trust-modes) ; le mode GitHub sans clé omet cette preuve. `release-manifest` génère seulement le JSON, à signer séparément. Modifier le JSON après signature change les octets signés. La [référence des champs](doc:update-fields) présente la structure complète du schéma.

| Champ | Sens |
| --- | --- |
| `schema_version` | Version du format, actuellement `1`. |
| `app_id`, `version`, `channel` | Identité de l’application, SemVer publiée et canal de mise à jour. |
| `released_at`, `release_url` | Date UTC et page de la release. |
| `severity` | `optional`, `recommended` ou `critical`. |
| `security` | Signale une mise à jour de sécurité indépendamment de l’importance. |
| `minimum_version` | Les installations antérieures doivent se mettre à jour. |
| `manifest` | Fichier du manifeste applicatif, SHA-256 et taille. |
| `assets` | Payload, moteur et setups regroupés par plateforme. |
| `engine` | Version du moteur embarqué et protocole minimal requis. |
| `changelog` | Notes des versions récentes et métadonnées d’importance. |
| `key_rotations` | Transitions autorisées entre les clés publiques de l’éditeur. |

Chaque fichier comporte son nom, son SHA-256 hexadécimal en minuscules et sa taille en octets. `installed_size` aide le moteur à vérifier l’espace disponible. L’identité de l’application et les versions de format connues sont vérifiées avant d’appliquer une release.

## Importance effective {#importance}

La décision porte sur toutes les versions manquées par l’installation, pas seulement sur la dernière entrée du changelog. Le moteur retient la plus forte importance et vérifie si une entrée manquée est une mise à jour de sécurité. Une entrée `critical` manquée ou une version installée antérieure à `minimum_version` rend la mise à jour obligatoire. `mandatory` est la décision obtenue, pas une quatrième valeur de `severity`.

Si la version installée précède l’historique conservé, le résultat peut indiquer `changelog_truncated` et proposer la page des releases pour les notes plus anciennes.

## Découverte et délégation au moteur {#discovery}

La découverte stable utilise les métadonnées de la dernière release du dépôt. La découverte beta peut examiner les préversions et sélectionne la plus haute SemVer admissible. Une demande de version précise cible la release correspondante. Le moteur vérifie la signature détachée avec la clé de confiance installée, puis l’identité, le schéma, la version et chaque fichier téléchargé.

Si `engine.min_protocol` dépasse le protocole local, le moteur correspondant de la release signée peut prendre en charge l’opération par délégation. Le moteur est distribué avec l’application ; il n’a pas de service indépendant de mise à jour automatique. Voir la [rotation de la clé de l’éditeur](doc:security#rotation).
