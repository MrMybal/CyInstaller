---
id: protocol
title: Protocole JSON et codes de sortie
description: Événements pour les programmes et résultats des processus.
section: Référence
order: 310
sourceRevision: 2
---

## Flux d’événements {#events}

`cyinstall --json` écrit sur stdout un objet JSON UTF-8 par ligne et sélectionne le comportement non interactif. N’analysez pas le texte localisé de la console. Chaque événement possède `v: 1` et un `type` ; préservez les champs inconnus pour la compatibilité future. Une commande peut produire des événements de progression/journal avant son résultat final.

| Type | Champs principaux |
| --- | --- |
| `start` | `operation`, `app_id`, `pid` |
| `step` | `step`, `status` (`start`, `done`, `skipped`, `failed`), `label` facultatif |
| `progress` | `step`, `current`, `total`, `percent` facultatif |
| `log` | `level`, `message` |
| `result` | `code`, `status`, `error` et `message` facultatifs, valeurs propres à l’opération |

```json
{"v":1,"type":"step","step":"download","status":"start"}
{"v":1,"type":"progress","step":"download","current":50,"total":100,"percent":50.0}
{"v":1,"type":"result","code":102,"status":"update_ready"}
```

## Codes de sortie {#codes}

Interprétez le code dans le contexte de la commande ; `100`–`103` indiquent des états de mise à jour/redémarrage/démarrage.

| Code | Nom | Sens |
| --- | --- | --- |
| `0` | `OK` | Succès ou aucune mise à jour. |
| `1` | `ERROR` | Échec général. |
| `2` | `INVALID_ARGS` | Arguments incorrects. |
| `3` | `INVALID_MANIFEST` | Manifeste applicatif invalide. |
| `4` | `INTEGRITY_FAILED` | Échec de vérification d’empreinte ou de signature. |
| `5` | `NETWORK_ERROR` | Échec réseau. |
| `6` | `CANCELLED` | Opération annulée ou reportée. |
| `7` | `APP_RUNNING` | Application encore ouverte. |
| `8` | `PREREQ_MISSING` | Prérequis obligatoire manquant. |
| `9` | `ELEVATION_DENIED` | Élévation refusée ou requise. |
| `10` | `LOCKED` | Une autre opération détient le verrou. |
| `11` | `NOT_INSTALLED` | Application non installée. |
| `12` | `DISK_SPACE` | Espace disque insuffisant. |
| `13` | `VERIFY_FAILED` | Échec de vérification des fichiers installés. |
| `14` | `PROTOCOL_TOO_OLD` | Protocole du moteur trop ancien. |
| `15` | `HOOK_FAILED` | Échec d’un hook. |
| `16` | `ROLLED_BACK` | Opération annulée par retour arrière. |
| `17` | `ROLLBACK_FAILED` | Échec du retour arrière. |
| `18` | `ALREADY_INSTALLED` | Application déjà installée ; un setup hors ligne de même version utilise ce code si aucune réparation n’est nécessaire. |
| `100` | `UPDATE_AVAILABLE` | Mise à jour disponible. |
| `101` | `SUCCESS_REBOOT_REQUIRED` | Succès, redémarrage nécessaire. |
| `102` | `UPDATE_READY` | Mise à jour téléchargée et prête. |
| `103` | `ROLLBACK_SUGGESTED` | Le suivi du démarrage propose un retour arrière. |

Pour un setup hors ligne relancé, `0` peut aussi indiquer qu’une version proposée plus ancienne n’a pas été appliquée (`up_to_date`). `18` peut signifier que la même version installée est en bon état. Interprétez ces résultats avec les [règles du setup silencieux](doc:install#silent) ; une même version endommagée suit la réparation au lieu de renvoyer immédiatement `18`.

## Intégration robuste par processus {#process}

Lisez le flux complet, sélectionnez le dernier résultat et attendez la fin du processus. En l’absence de résultat, signalez le code de sortie et les diagnostics capturés sans inventer un succès. Le mode JSON n’affiche pas de questions interactives. Fournissez des réponses explicites autorisées et traitez l’annulation, l’élévation refusée et les prérequis manquants. Voir l’[intégration dans une application](doc:integration).
