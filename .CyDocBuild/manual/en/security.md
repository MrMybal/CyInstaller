---
id: security
title: Signing and installation safety
description: Manage publisher keys, validate updates and understand the boundaries of the engine's safeguards.
section: Developers
parent: quickstart
order: 150
revision: 4
previous: publishing
next:
---

## Publisher keys {#keys}

This section describes the original Ed25519 mode. Start with [choose a verification mode](#trust-modes) for Sigstore, a separate root authority, KMS or GitHub-only updates. The selected policy applies equally to installed and autonomous portable copies, including Linux `.deb` updates through CyInstaller.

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

In Studio, open **Updates & signing** and select the verification mode, then choose **Local** or **GitHub Actions** as the signing location. These are separate choices: Actions can hold an Ed25519 secret, use Sigstore OIDC or access a KMS. Generation alone never starts a remote job. Existing manifests without `signing.mode` keep using Ed25519.

| `signing.mode` | Publisher uses | Installed/portable user verifies with |
| --- | --- | --- |
| `sigstore` | cosign and an OIDC identity; no persistent publisher signing key | Exact certificate identity, issuer, bundled public Sigstore roots and transparency proof |
| `ed25519` | The existing per-application private release key | Pinned public key, including authorized rotation links |
| `root` | Separate root key authorizes disposable Ed25519 release keys | Pinned root public key and a current root-signed authorization |
| `cosign` | Encrypted cosign key or supported KMS reference | Pinned PEM public key; no end-user KMS access |
| `github` | No signing key or cosign | Configured GitHub repository over HTTPS and asset checksums |

The first trusted installer establishes this policy. An ordinary update cannot change its mode, root, PEM key, certificate identity or issuer. Use a trusted new installer when changing that authority. A failed signature never falls back to GitHub-only mode. Protect the original distribution channel in every mode. A GitHub-only checksum establishes file consistency, not an independent publisher identity: an account controlling the repository can replace files and checksums together.

## Sigstore / cosign without a persistent key {#sigstore}

Use the **official cosign v3.1.4 binary approved by the engine**, matching the target OS/architecture. Other builds or versions require a reviewed engine update with new approved hashes. Obtain it from [official cosign releases](https://github.com/sigstore/cosign/releases) and verify the release checksum. The CLI, Studio and generated installers use this external executable; CMake does not download or bundle it automatically. Select its path in Studio or pass `release --cosign`. It is packaged with its Apache-2.0 notice, so the installed app can verify updates autonomously. It adds substantially to installer/portable size.

Before **every cosign execution**, including `--version`, public-key export, signing, trust-root retrieval and update verification, CyInstaller checks the full binary size and SHA-256 against its compiled trust catalog. A modified, truncated, re-signed or unapproved binary is refused with integrity error `4`, before execution; a checksum file beside cosign or a manifest/environment value cannot authorize it. This applies to installed applications, Debian packages and portable copies, including prepared offline updates. Under Windows the verified file and its path are locked during execution; under Linux the verified bytes execute from a sealed anonymous memory file, requiring `/proc` and kernel memfd/sealing support. Failure to prepare that protected execution blocks the operation. Application data stays unchanged when verification is refused. Restore the approved binary from a trusted installer/archive. Do not apply the application publisher’s Authenticode command to cosign: it must keep its official bytes. This check assumes the CyInstaller engine itself remains trusted.

The manifest contains only the expected **exact** identity and HTTPS issuer. For a GitHub workflow on `main`, an example policy is:

```json
"signing": {
  "mode": "sigstore",
  "certificate_identity": "https://github.com/OWNER/APP/.github/workflows/sign-release.yml@refs/heads/main",
  "certificate_oidc_issuer": "https://token.actions.githubusercontent.com"
}
```

Replace the repository, workflow and ref with the actual signing identity. A personal local OIDC login has a different identity/issuer from GitHub Actions: select the intended publisher identity before distributing the first installer. They are not interchangeable. Studio requires explicit consent for local identity login and public transparency logging.

```sh
cyinstall trust sigstore-root --cosign /tools/cosign --out /tools/sigstore-trusted-root.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/linux-x64 --version 1.0.0 --out out/v1.0.0 --cosign /tools/cosign --trusted-root /tools/sigstore-trusted-root.json --allow-sigstore-login
```

The first command retrieves public roots through cosign's authenticated TUF metadata. Keep the root JSON with the verifier; never substitute a private credential file. Signing needs access to the identity/transparency services. Verification uses the packaged public roots and `update.json.sig` bundle, with exact issuer/identity and transparency checks. Prepared updates can be verified/applied offline; application users need neither an OIDC login nor publisher secrets. Fetch the complete release while online before an offline apply. Review root and verifier updates as public trust material changes over time. See [blob signing](https://docs.sigstore.dev/cosign/signing/signing_with_blobs/) and [verification](https://docs.sigstore.dev/cosign/verifying/verify/).

## Separate root authority and release keys {#root}

This optional mode uses a distinct root key **per application**. The root signs a public authorization file binding the application ID, monotonically increasing version, expiration and up to 32 authorized release public keys. The release key signs `update.json`; the root is not needed for each application build. Keep the root secret separately from the active release key and retain a recoverable backup. Storage is your choice; Studio does not provide a secret vault.

```sh
cyinstall keygen --role root --out /protected/myapp-root
cyinstall keygen --out /protected/myapp-release
cyinstall trust authorize --app example.myapp --key /protected/myapp-root/root.key --allow-key PUBLIC_RELEASE_KEY --version 1 --days 30 --out .cyinstaller/cyinstaller-trust.json
```

Copy the public `root.pub` into `signing.root_key` and `publisher.pub` into `signing.publisher_key`, with `mode: "root"`. Replace `PUBLIC_RELEASE_KEY` with that entire public key. Pass `release --root-policy .cyinstaller/cyinstaller-trust.json --key /protected/myapp-release/publisher.key`. Studio exposes the same generation, renewal, authorized-key list and revocation controls. Its project saves public paths/documents only; private paths/passwords/KMS references are session inputs.

Publish or renew the public policy separately:

```sh
cyinstall trust publish --manifest .cyinstaller/cyinstaller.json --policy .cyinstaller/cyinstaller-trust.json
```

This uses authenticated GitHub CLI to maintain a published **prerelease** named `cyinstaller-trust`, asset `cyinstaller-trust.json`; no Actions minutes are needed. Keep it mutable and never mark it Latest. Application version releases may remain immutable. Online checks fetch this control document independently of the application tag. To replace a compromised release key, authorize the new public key at a higher policy version, remove the old one, publish that policy and sign future releases with the new key. Retain old keys in the list only when their releases should remain trusted. `--revoke-all` explicitly publishes an empty authorization list. Renew before expiration; Studio offers validity from 1 to 365 days.

Clients remember the highest valid observed version even when it rejects the offered release. A lower version cannot undo a known revocation, including after portable folder moves or application rollback. Offline clients learn revocations at their next online check; expiration limits how long a frozen authorization remains usable. A revoked old key also prevents repair from its old release. Root-key replacement, threshold signing and full TUF role delegation are not implemented; changing the root requires a trusted new installer. Protect the root against loss or compromise.

```diagram
{"type": "flow", "title": "Separate authorization and release signing", "nodes": [{"id": "root", "label": "Root key", "x": 0, "y": 0}, {"id": "policy", "label": "Public authorization", "x": 340, "y": 0}, {"id": "leaf", "label": "Release key", "x": 0, "y": 180}, {"id": "release", "label": "Signed release", "x": 340, "y": 180}, {"id": "client", "label": "Installed / portable app", "x": 680, "y": 90}], "edges": [{"from": "root", "to": "policy", "label": "Authorize / revoke"}, {"from": "leaf", "to": "release", "label": "Sign"}, {"from": "policy", "to": "client", "label": "Check authorized keys"}, {"from": "release", "to": "client", "label": "Verify signature"}], "description": "The root authorizes release keys; users verify public documents and signatures without receiving secrets."}
```

## Encrypted cosign keys and KMS {#kms}

Set `signing.mode` to `cosign` and `signing.cosign_public_key` to the **public PEM**, including its line breaks. Select an encrypted private cosign key or a provider reference in Studio for the current session, or use `--cosign-key`. Examples supported by cosign include `awskms://`, `gcpkms://`, `azurekms://`, `hashivault://`, `openbao://`, `ovhcloud://` and `k8s://`; use the provider's documented full URI syntax and credentials. Provider permissions, federation and possible charges remain publisher configuration. See [cosign key management](https://docs.sigstore.dev/cosign/key_management/overview/).

Export the corresponding public key with `cosign public-key --key PROVIDER_REFERENCE` (also available in Studio), then copy only its PEM into the manifest. `COSIGN_PASSWORD` can supply an encrypted local key's password; Studio also offers a masked session override. No private key, password or cloud reference is serialized in the project, manifest or receipt. Keep any local private key outside project, application input and output folders.

CyInstaller signs a new-format blob bundle and verifies it directly against the pinned public key. This mode makes **no transparency-log claim**; Sigstore mode performs identity and transparency verification. KMS authentication is used only during publication. Application users carry the public key and bundled cosign executable, and never receive cloud credentials. Replacing the pinned KMS public key requires a trusted new installer; root-mode leaf rotation applies to Ed25519 release keys, not arbitrary KMS keys.

## GitHub-only updates without signing keys {#github}

Use `"signing": {"mode": "github"}`. No private key, `.sig`, cosign binary or identity login is required. Manifest schema, application ID, HTTPS source, asset size and SHA-256 checks still apply to installed, portable and `.deb` updates. Keep repository access and initial installers trusted. This choice deliberately gives the GitHub repository authority over updates and cannot be enabled by downgrading an existing signed installation. Optional APT repository OpenPGP signing and Windows Authenticode remain separate choices.
