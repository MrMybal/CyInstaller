---
id: answer-fields
title: Answer-file fields
description: Field types and structural constraints.
section: Reference
order: 230
revision: 1
parent: options
---

## Reading the field tables {#fields}

This reference follows `schema/options.schema.json` in the source distribution. A required field is required within its containing object, not necessarily at the root. `$defs` names reusable shapes. JSON keywords in constraints retain their schema spelling. Cross-field rules and runtime semantics are described in the [parent guide](doc:options). Validation with the engine remains necessary.

## `root` {#fields-0}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `$schema` | `string` | no | — |
| `schema_version` | `any` | no | `{"const":1}` |
| `app_id` | `string` | no | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$"}` |
| `options` | `object` | yes | — |
| `components` | `array` | no | `{"uniqueItems":true}` |
