---
id: security
title: Signing and installation safety
description: Manage publisher keys, validate updates and understand the boundaries of the engine's safeguards.
section: Developers
parent: quickstart
order: 150
revision: 2
previous: publishing
next:
---

## Publisher keys {#keys}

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
