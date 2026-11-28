---
id: update-fields
title: Champs de update.json
description: Types des champs et contraintes de structure.
section: Référence
order: 260
sourceRevision: 3
parent: update-manifest
---

## Lire les tableaux de champs {#fields}

Cette référence suit `schema/update.schema.json` dans les sources distribuées. Un champ obligatoire l’est dans son objet parent, pas nécessairement à la racine. `$defs` désigne des structures réutilisables. Les mots-clés JSON des contraintes gardent leur orthographe de schéma. Les règles entre champs et le comportement à l’exécution sont expliqués dans le [guide associé](doc:update-manifest). La validation par le moteur reste nécessaire.

## `root` {#fields-0}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `signing` | `object` | non | `{"additionalProperties":false}` |
| `$schema` | `string` | non | — |
| `schema_version` | `any` | oui | `{"const":1}` |
| `app_id` | `string` | oui | `{"pattern":"^[a-z0-9][a-z0-9.-]{1,62}[a-z0-9]$"}` |
| `version` | `#/$defs/semver` | oui | — |
| `channel` | `any` | non | `{"enum":["stable","beta"]}` |
| `released_at` | `string` | non | — |
| `release_url` | `string` | non | — |
| `severity` | `#/$defs/severity` | non | — |
| `security` | `boolean` | non | — |
| `minimum_version` | `#/$defs/semver` | non | — |
| `engine` | `object` | non | `{"additionalProperties":false}` |
| `manifest` | `#/$defs/asset` | oui | — |
| `assets` | `object` | oui | — |
| `changelog` | `array` | non | — |
| `key_rotations` | `array` | non | — |

## `root.signing` {#fields-9}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `mode` | `any` | non | `{"enum":["ed25519","root","sigstore","cosign","github"],"default":"ed25519"}` |
| `publisher_key` | `string` | non | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `root_key` | `string` | non | `{"pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |
| `cosign_public_key` | `string` | non | `{"maxLength":32768,"pattern":"^-----BEGIN PUBLIC KEY-----[\\s\\S]*-----END PUBLIC KEY-----\\s*$"}` |
| `certificate_identity` | `string` | non | `{"minLength":1,"pattern":"^[^\\r\\n\\u0000*]+$"}` |
| `certificate_oidc_issuer` | `string` | non | `{"pattern":"^https://[^/@?#\\s]+(?:/[^?#\\s]*)?$"}` |
| `authenticode_publisher` | `string` | non | — |

## `root.engine` {#fields-1}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `min_protocol` | `integer` | non | `{"minimum":1}` |
| `version` | `string` | non | — |

## `root.assets.*` {#fields-2}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `payload` | `any` | oui | `{"required":["installed_size"]}` |
| `deb` | `#/$defs/asset` | non | — |
| `setup` | `#/$defs/asset` | non | — |
| `engine` | `#/$defs/asset` | non | — |
| `portable` | `#/$defs/asset` | non | — |
| `portable_payload` | `any` | non | `{"required":["installed_size"]}` |

## `root.changelog[]` {#fields-3}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `version` | `#/$defs/semver` | oui | — |
| `date` | `string` | non | — |
| `severity` | `#/$defs/severity` | non | — |
| `security` | `boolean` | non | — |
| `minimum_version` | `#/$defs/semver` | non | — |
| `notes` | `string` | non | — |

## `root.key_rotations[]` {#fields-4}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `from` | `#/$defs/publicKey` | oui | — |
| `to` | `#/$defs/publicKey` | oui | — |
| `signature` | `string` | oui | `{"minLength":1}` |

## `$defs.semver` {#fields-5}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `string` | non | `{"type":"string","pattern":"^(0\|[1-9]\\d*)\\.(0\|[1-9]\\d*)\\.(0\|[1-9]\\d*)(-[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*)?(\\+[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*)?$"}` |

## `$defs.severity` {#fields-6}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `any` | non | `{"enum":["optional","recommended","critical"]}` |

## `$defs.publicKey` {#fields-7}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `value` | `string` | non | `{"type":"string","pattern":"^ed25519:[A-Za-z0-9+/]{43}=$"}` |

## `$defs.asset` {#fields-8}

| Champ | Type ou définition | Obligatoire | Contraintes / défaut |
| --- | --- | --- | --- |
| `file` | `string` | oui | `{"minLength":1,"pattern":"^[^/\\\\]+$"}` |
| `sha256` | `string` | oui | `{"pattern":"^[0-9a-f]{64}$"}` |
| `size` | `integer` | oui | `{"minimum":0}` |
| `installed_size` | `integer` | non | `{"minimum":0}` |
