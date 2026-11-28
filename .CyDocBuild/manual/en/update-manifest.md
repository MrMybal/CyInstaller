---
id: update-manifest
title: Signed update manifest
description: Understand update.json, platform assets, release importance and protocol delegation.
section: Reference
order: 250
revision: 2
previous: publishing
next: update-fields
---

## Generate rather than edit {#generate}

`update.json` describes a release and its public `signing` policy. `release` produces `update.json.sig` (Ed25519 signature or Sigstore/cosign bundle) according to the [chosen mode](doc:security#trust-modes); GitHub-only mode omits this proof. `release-manifest` generates JSON only and needs a separate signing step. Editing the JSON after signing changes the signed bytes. The [field reference](doc:update-fields) lists the schema's complete structure.

| Field | Meaning |
| --- | --- |
| `schema_version` | Format version, currently `1`. |
| `app_id`, `version`, `channel` | Application identity, published SemVer and update channel. |
| `released_at`, `release_url` | UTC release time and release page. |
| `severity` | `optional`, `recommended` or `critical`. |
| `security` | Identifies a security update independently of severity. |
| `minimum_version` | Installations below this version must update. |
| `manifest` | Application manifest asset, SHA-256 and size. |
| `assets` | Payload, engine and setup assets keyed by platform. |
| `engine` | Bundled engine version and minimum required protocol. |
| `changelog` | Recent version notes and their importance metadata. |
| `key_rotations` | Authorized transitions between publisher public keys. |

Each asset contains its filename, lowercase hexadecimal SHA-256 and byte size. `installed_size` helps the engine check space requirements. Application identity and known format versions are verified before applying a release.

## Effective importance {#importance}

The update decision covers all versions missed by the installation, not only the newest changelog entry. The engine takes the highest missed severity and whether any missed entry is marked as a security update. A missed `critical` entry or an installed version below `minimum_version` makes the update mandatory. `mandatory` is the resulting decision, not a fourth `severity` value.

If the installed version predates the retained changelog history, the result can indicate `changelog_truncated` and offer the release page for older notes.

## Discovery and engine delegation {#discovery}

Stable discovery uses the repository's latest release metadata. Beta discovery can inspect prereleases and selects the highest eligible SemVer. A version-specific request targets that version's release. The engine verifies the detached signature with the installation's trusted key, then validates identity, schema, version and each downloaded asset.

If `engine.min_protocol` exceeds the local engine protocol, the signed release's matching engine asset can handle the operation through delegation. The engine is distributed with the application; it does not have a separate automatic update service. See [publisher key rotation](doc:security#rotation).
