---
id: update-fields
title: update.json fields
description: Field types and structural constraints.
section: Reference
order: 260
revision: 3
parent: update-manifest
---

## Reading the field tables {#fields}

This reference follows `schema/update.schema.json` in the source distribution. A required field is required within its containing object, not necessarily at the root. `$defs` names reusable shapes. JSON keywords in constraints retain their schema spelling. Cross-field rules and runtime semantics are described in the [parent guide](doc:update-manifest). Validation with the engine remains necessary.

## `root` {#fields-0}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `signing` | `object` | no | `{"additionalProperties":false}` |
| `$schema` | `string` | no | — |
| `schema_version` | `any` | yes | `{"const":1}` |
| `app_id` | `string` | yes | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$"}` |
| `version` | `#/$defs/semver` | yes | — |
| `channel` | `any` | no | `{"enum":["stable","beta"]}` |
| `released_at` | `string` | no | — |
| `release_url` | `string` | no | — |
| `severity` | `#/$defs/severity` | no | — |
| `security` | `boolean` | no | — |
| `minimum_version` | `#/$defs/semver` | no | — |
| `engine` | `object` | no | `{"additionalProperties":false}` |
| `manifest` | `#/$defs/asset` | yes | — |
| `assets` | `object` | yes | — |
| `changelog` | `array` | no | — |
| `key_rotations` | `array` | no | — |

## `root.signing` {#fields-9}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `mode` | `any` | no | `{"enum":["ed25519","root","sigstore","cosign","github"],"default":"ed25519"}` |
| `publisher_key` | `string` | no | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `root_key` | `string` | no | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `cosign_public_key` | `string` | no | `{"maxLength":32768,"pattern":"^-----BEGIN PUBLIC KEY-----[\\s\\S]*-----END PUBLIC KEY-----\\s*$"}` |
| `certificate_identity` | `string` | no | `{"minLength":1,"pattern":"^[^\\r\\n\\u0000*]+$"}` |
| `certificate_oidc_issuer` | `string` | no | `{"pattern":"^https://[^/@?#\\s]+(?:/[^?#\\s]*)?$"}` |
| `authenticode_publisher` | `string` | no | — |

## `root.engine` {#fields-1}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `min_protocol` | `integer` | no | `{"minimum":1}` |
| `version` | `string` | no | — |

## `root.assets.*` {#fields-2}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `payload` | `any` | yes | `{"required":["installed_size"]}` |
| `deb` | `#/$defs/asset` | no | — |
| `setup` | `#/$defs/asset` | no | — |
| `engine` | `#/$defs/asset` | no | — |
| `portable` | `#/$defs/asset` | no | — |
| `portable_payload` | `any` | no | `{"required":["installed_size"]}` |

## `root.changelog[]` {#fields-3}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `version` | `#/$defs/semver` | yes | — |
| `date` | `string` | no | — |
| `severity` | `#/$defs/severity` | no | — |
| `security` | `boolean` | no | — |
| `minimum_version` | `#/$defs/semver` | no | — |
| `notes` | `string` | no | — |

## `root.key_rotations[]` {#fields-4}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `from` | `#/$defs/publicKey` | yes | — |
| `to` | `#/$defs/publicKey` | yes | — |
| `signature` | `string` | yes | `{"minLength":1}` |

## `$defs.semver` {#fields-5}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `string` | no | `{"type":"string","pattern":"^(0\|[1-9]\\d*)\\.(0\|[1-9]\\d*)\\.(0\|[1-9]\\d*)(-[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*)?(\\+[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*)?$"}` |

## `$defs.severity` {#fields-6}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `any` | no | `{"enum":["optional","recommended","critical"]}` |

## `$defs.publicKey` {#fields-7}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `value` | `string` | no | `{"type":"string","pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |

## `$defs.asset` {#fields-8}

| Field | Type or definition | Required | Constraints / default |
| --- | --- | --- | --- |
| `file` | `string` | yes | `{"minLength":1,"pattern":"^[^/\\\\]+$"}` |
| `sha256` | `string` | yes | `{"pattern":"^[0-9a-f]{64}$"}` |
| `size` | `integer` | yes | `{"minimum":0}` |
| `installed_size` | `integer` | no | `{"minimum":0}` |
