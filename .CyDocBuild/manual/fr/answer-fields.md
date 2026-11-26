---
id: answer-fields
title: Champs des fichiers de réponses
description: Types des champs et contraintes de structure.
section: Référence
order: 230
sourceRevision: 1
parent: options
---

## Lire les tableaux de champs {#fields}

Cette référence suit `schema/options.schema.json` dans les sources distribuées. Un champ obligatoire l’est dans son objet parent, pas nécessairement à la racine. `$defs` désigne des structures réutilisables. Les mots-clés JSON des contraintes gardent leur orthographe de schéma. Les règles entre champs et le comportement à l’exécution sont expliqués dans le [guide associé](doc:options). La validation par le moteur reste nécessaire.

## `root` {#fields-0}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `$schema` | `string` | non | — |
| `schema_version` | `any` | non | `{"const":1}` |
| `app_id` | `string` | non | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$"}` |
| `options` | `object` | oui | — |
| `components` | `array` | non | `{"uniqueItems":true}` |
