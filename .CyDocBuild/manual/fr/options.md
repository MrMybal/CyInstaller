---
id: options
title: Options, composants et fichiers de réponses
description: Décrire les choix d’installation et les automatiser avec des réponses JSON validées.
section: Référence
parent: manifest
order: 220
sourceRevision: 1
previous: manifest-fields
next: answer-fields
---

## Déclarer une option {#declare}

Chaque option possède un `id` stable, un `type`, un `label` destiné à l’utilisateur et un `default`. Localisez les libellés et descriptions. Les valeurs par défaut permettent l’installation sans intervention et complètent les réponses omises.

| Type | Valeur et contraintes |
| --- | --- |
| `bool` | Interrupteur booléen. |
| `string`, `text` | Chaîne sur une ligne ou plusieurs ; contraintes de longueur et `pattern` pour une chaîne. |
| `int`, `number` | Valeur numérique avec `min`, `max` et `step` facultatifs. |
| `choice` | Une valeur parmi `choices` ; présentation en boutons radio ou liste. |
| `multi_choice` | Tableau de valeurs déclarées, avec nombres de sélections facultatifs. |
| `path` | Fichier ou dossier ; existence exigée et création du dossier facultatives. |

`required` refuse une valeur vide. `modifiable: false` empêche l’édition ultérieure. Regroupez les options avec `page` et déclarez les `option_pages` correspondantes ; une page avancée repliée est ignorée par les questions interactives ordinaires, sauf avec `--all-options`.

## Conditions et composants {#conditions}

`when` accepte `{"option":"server_enabled","equals":true}`, l’appartenance avec `in` et les compositions `all`, `any` ou `not`. Une option masquée prend sa valeur par défaut. Utilisez les conditions pour cacher les choix sans pertinence dans la configuration actuelle.

Chaque composant déclare `id`, `label` et ses motifs de fichiers. Un composant `required` ne peut pas être décoché ; `default` définit la sélection initiale des composants facultatifs. Le moteur peut fournir les options standard lorsqu’elles sont référencées : `desktop_shortcut`, `add_to_path` et `associate_files`.

## Créer un fichier de réponses {#answers}

```sh
cyinstall options --manifest .cyinstaller/cyinstaller.json --export-defaults --out answers.json
cyinstall options --app example.demo --show
```

```json
{
  "schema_version": 1,
  "app_id": "example.demo",
  "options": { "theme": "dark", "port": 8080 },
  "components": ["core", "examples"]
}
```

Cet exemple suppose que l’application déclare `theme`, `port`, `core` et `examples`. Adaptez-le aux valeurs par défaut générées. Les identifiants d’option inconnus et les champs de premier niveau inconnus sont refusés. Les options absentes prennent leur valeur par défaut. `--components` sur la ligne de commande l’emporte sur `components` dans le fichier. `--set id=value` remplace une option individuellement.

Utilisez `--options answers.json` avec `install`, `modify` ou un setup. Voir la [référence CLI](doc:cli) pour les paramètres propres aux commandes et le [schéma des réponses](doc:answer-fields) pour la structure.
