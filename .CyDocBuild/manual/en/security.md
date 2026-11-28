---
id: security
title: Signing and installation safety
description: Manage publisher keys, validate updates and understand the boundaries of the engine's safeguards.
section: Developers
parent: quickstart
order: 150
revision: 7
previous: publishing
next:
---

## Publisher keys {#keys}

This section describes the optional Ed25519 mode. New Studio projects use GitHub-only mode and need no key; start with [choose a verification mode](#trust-modes) to compare all three choices. The selected policy applies equally to installed and autonomous portable copies, including Linux `.deb` updates through CyInstaller.

`cyinstall keygen` creates an Ed25519 public key and a private 32-byte seed. The public format is `ed25519:` followed by base64; the private file uses the `ed25519-secret:` prefix. Distribute only the public key in `signing.publisher_key`. Keep the private key in a protected external location and in the release workflow's signing secret.

`update.json.sig` signs the exact bytes of `update.json`. Editing whitespace after signing invalidates the signature. Hashes in that signed document cover the manifest, payload and engine assets. A checksum file alone does not establish who published an update.

On first installation, the embedded or supplied manifest establishes the trusted public key. Distribute the initial setup through a trusted channel. Subsequent updates are checked against the key already recorded in the installation, not a replacement key asserted by an untrusted new manifest.

## Rotate a key deliberately {#rotation}

Create the new key pair, update the manifest's public key and build with both the new signing key and the previous private key:

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --key ../new-keys/publisher.key --rotate-from ../old-keys/publisher.key --previous out/v1.0.0/update.json
```

The release carries signed `key_rotations` links. Preserve the chain in subsequent releases so installations that skip a version can still validate the new key. An unrelated new public key without an authorized rotation is refused. Losing the old private key prevents signing an ordinary trusted rotation from it.

## Downloads and archives {#downloads}

Application downloads require HTTPS and use the allowed GitHub asset hosts, including redirects. Prerequisite installers may use other HTTPS hosts but require their own verification. A local `file:` source is reserved for sandbox testing.

Downloaded payloads are verified against their expected digest and size before extraction; cached payloads are checked again before use. ZIP extraction rejects unsafe absolute/traversal paths and symlinks. Staging and receipts constrain which files are replaced. Mutable application files and unknown user-added files have distinct treatment.

## Rights, hooks and deletion {#rights}

On Windows, the machine-state directory must be protected against writes by ordinary accounts. A pre-existing unprotected state directory is set aside rather than trusted for an elevated operation; a protected directory is established before machine state is used. Keep private signing material separate from these runtime directories.

Per-user installation is the default. Shared installations and some prerequisites need elevation. On Windows, machine state has restricted write permissions; per-user update preferences remain writable without elevation. Linux uses the supported elevation mechanism and preserves the invoking user's own folders when operating for that account.

Hooks are publisher-provided programs, not a sandboxed scripting language. Review their arguments, rights and failure policies. Clean uninstall applies guarded path rules and categories; it must not be used to claim ownership of broad personal folders.

Ed25519 update signing and Windows Authenticode are separate. The reusable workflow can optionally sign Windows binaries with a publisher-provided certificate. Neither mechanism proves that application code or hooks are harmless.

## Choose a verification mode {#trust-modes}

In Studio, open **Updates & signing** and select the verification mode, then choose **Local** or **GitHub Actions** as the signing location. These are separate choices: in the signed modes, Actions can hold the Ed25519 release key as a repository secret. Verification is built into the engine; nothing else is bundled with the application. Generation alone never starts a remote job. A new Studio project starts in GitHub-only mode: it validates and generates without any key, and creating a release key later switches it to Ed25519. Existing manifests without `signing.mode` keep using Ed25519.

| `signing.mode` | Publisher uses | Installed/portable user verifies with |
| --- | --- | --- |
| `ed25519` | A per-application private release key that you keep | Pinned public key, including authorized rotation links |
| `root` | Separate root key authorizes disposable Ed25519 release keys | Pinned root public key and a current root-signed authorization |
| `github` | No signing key | Configured GitHub repository over HTTPS and asset checksums |

The first trusted installer establishes this policy; an online setup verifies the release it downloads with the policy it was built with, whatever that release announces. An ordinary update cannot change the mode, the root or the key, with one exception that only strengthens it: a GitHub-only installation [adopts a signed policy](doc:security#start-signing). Use a trusted new installer for any other change of authority. A failed signature never falls back to GitHub-only mode. Protect the original distribution channel in every mode. A GitHub-only checksum establishes file consistency, not an independent publisher identity: an account controlling the repository can replace files and checksums together.

## Separate root authority and release keys {#root}

This optional mode uses a distinct root key **per application**. The root signs a public authorization file binding the application ID, monotonically increasing version, expiration and up to 32 authorized release public keys. The release key signs `update.json`; the root is not needed for each application build. Keep the root secret separately from the active release key and retain a recoverable backup. Storage is your choice; Studio does not provide a secret vault.

```sh
cyinstall keygen --role root --out /protected/myapp-root
cyinstall keygen --out /protected/myapp-release
cyinstall trust authorize --app example.myapp --key /protected/myapp-root/root.key --allow-key PUBLIC_RELEASE_KEY --version 1 --days 30 --out .cyinstaller/cyinstaller-trust.json
```

Copy the public `root.pub` into `signing.root_key` and `publisher.pub` into `signing.publisher_key`, with `mode: "root"`. Replace `PUBLIC_RELEASE_KEY` with that entire public key. Pass `release --root-policy .cyinstaller/cyinstaller-trust.json --key /protected/myapp-release/publisher.key`. Studio exposes the same generation, renewal, authorized-key list and revocation controls. Its project saves public paths/documents only; private key paths are session inputs.

Publish or renew the public policy separately:

```sh
cyinstall trust publish --manifest .cyinstaller/cyinstaller.json --policy .cyinstaller/cyinstaller-trust.json
```

This uses authenticated GitHub CLI to maintain a published **prerelease** named `cyinstaller-trust`, asset `cyinstaller-trust.json`; no Actions minutes are needed. Keep it mutable and never mark it Latest. Application version releases may remain immutable. Online checks fetch this control document independently of the application tag. To replace a compromised release key, authorize the new public key at a higher policy version, remove the old one, publish that policy and sign future releases with the new key. Retain old keys in the list only when their releases should remain trusted. `--revoke-all` explicitly publishes an empty authorization list. Renew before expiration; Studio offers validity from 1 to 365 days. What must stay current is this published authorization: once it has expired, updates are refused until you renew it. The copy packaged with a setup or a release dates from its build and may expire without consequence: installation and update only require it to be authentic.

Clients remember the highest valid observed version even when it rejects the offered release. A lower version cannot undo a known revocation, including after portable folder moves or application rollback. Offline clients learn revocations at their next online check; expiration limits how long a frozen authorization remains usable. A revoked old key also prevents repair from its old release. Root-key replacement, threshold signing and full TUF role delegation are not implemented; changing the root requires a trusted new installer. Protect the root against loss or compromise.

```diagram
{"type": "flow", "title": "Separate authorization and release signing", "nodes": [{"id": "root", "label": "Root key", "x": 0, "y": 0}, {"id": "policy", "label": "Public authorization", "x": 340, "y": 0}, {"id": "leaf", "label": "Release key", "x": 0, "y": 180}, {"id": "release", "label": "Signed release", "x": 340, "y": 180}, {"id": "client", "label": "Installed / portable app", "x": 680, "y": 90}], "edges": [{"from": "root", "to": "policy", "label": "Authorize / revoke"}, {"from": "leaf", "to": "release", "label": "Sign"}, {"from": "policy", "to": "client", "label": "Check authorized keys"}, {"from": "release", "to": "client", "label": "Verify signature"}], "description": "The root authorizes release keys; users verify public documents and signatures without receiving secrets."}
```

## GitHub-only updates without signing keys {#github}

Use `"signing": {"mode": "github"}`. No private key and no `.sig` are required. Manifest schema, application ID, HTTPS source, asset size and SHA-256 checks still apply to installed, portable and `.deb` updates: an installed copy only accepts what the configured repository serves. Keep repository access and initial installers trusted, with two-factor authentication on the account and, where available, immutable releases. This choice deliberately gives the GitHub repository authority over updates and cannot be enabled by downgrading an existing signed installation. Optional APT repository OpenPGP signing and Windows Authenticode remain separate choices.

## Start signing later {#start-signing}

A GitHub-only application can move to `ed25519` or `root` without reinstalling. Create the key pair, keep the private key outside the repository, put the public policy in the manifest and publish a signed release as usual. An installed GitHub-only copy that meets a release announcing a signed policy verifies that release with the announced key (and, in root mode, with the published authorization), adopts the policy when the update is applied, and requires the signature for every later update. Copies that skip versions adopt it at whichever signed release they update to.

This goes one way only: an update can never bring a signed installation back to GitHub-only mode, and unsigned releases are refused from then on. Until a copy has updated, it still trusts the repository alone, so the change protects nothing against someone who already controls the repository. Back up the private key before publishing the first signed release: with `ed25519`, losing it means installed copies can no longer be updated; `root` mode lets a separately kept root key authorize a replacement release key. A local rollback to a version from before the change restores that version's GitHub-only policy until the next update.

Checking or downloading alone does not adopt the new policy: adoption happens when applying succeeds. Include the signed manifest and proof in the same complete release; keep them unchanged after preparing an offline update. For root mode, provide a current authorization when generating the release or setup and keep the published control document current for clients.
