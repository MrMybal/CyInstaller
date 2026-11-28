---
id: options
title: Options, components and answer files
description: Describe installation choices and automate them with validated JSON answers.
section: Reference
parent: manifest
order: 220
revision: 1
previous: manifest-fields
next: answer-fields
---

## Declare an option {#declare}

Every option has a stable `id`, a `type`, a user-facing `label` and a `default`. Use localized labels and descriptions. Defaults allow unattended installation and fill omitted answers.

| Type | Value and constraints |
| --- | --- |
| `bool` | Boolean switch. |
| `string`, `text` | Single-line or multiline string; length constraints, and `pattern` for a string. |
| `int`, `number` | Numeric value with optional `min`, `max` and `step`. |
| `choice` | One value from `choices`; radio buttons or dropdown presentation. |
| `multi_choice` | Array of declared values, with optional selection counts. |
| `path` | File or directory; optional existence requirement and directory creation. |

`required` rejects an empty value. `modifiable: false` prevents later editing. Group options with `page` and declare the matching `option_pages`; a collapsed advanced page is skipped by ordinary interactive prompts unless `--all-options` is requested.

## Conditions and components {#conditions}

`when` supports `{"option":"server_enabled","equals":true}`, membership with `in`, and compositions with `all`, `any` or `not`. Hidden options take their defaults. Use conditions to hide choices that are irrelevant to the current configuration.

Each component declares `id`, `label` and file globs. `required` components cannot be deselected; `default` determines initial optional selections. The engine can supply standard options when referenced: `desktop_shortcut`, `add_to_path` and `associate_files`.

## Create an answer file {#answers}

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

This example assumes that the application declares `theme`, `port`, `core` and `examples`. Adapt it to the generated defaults. Unknown option IDs and unknown top-level fields are rejected. Missing options use defaults. A command-line `--components` selection takes priority over `components` in the answer file. `--set id=value` overrides an individual option.

Use `--options answers.json` on `install`, `modify` or a setup. See the [CLI reference](doc:cli) for command-specific flags and the [answer-file schema](doc:answer-fields) for structure.
