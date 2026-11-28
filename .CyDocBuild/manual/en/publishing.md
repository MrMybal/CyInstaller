---
id: publishing
title: Produce and publish releases
description: Generate signed release assets and connect an application to the reusable GitHub workflow.
section: Developers
parent: quickstart
order: 130
revision: 5
previous: integration
next: security
---

## Release contents {#assets}

`cyinstall release` builds a coherent set of files from the manifest, built application, changelog and signing key. Asset names include the application filename, version and platform where applicable. A platform is `win-x64`, `linux-x64` or `linux-arm64` for the engine distributions configured by this project.

| Asset | Purpose |
| --- | --- |
| Application ZIP | Files installed at the application root. |
| `cyinstaller.json` | Manifest used for this release. |
| `update.json` and optional `.sig` | Metadata plus Ed25519 proof or Sigstore/cosign bundle. GitHub-only mode omits `.sig`. |
| Engine ZIP | Matching CLI and UI for the release platform. |
| Offline setup | Contains the payload; `.exe` on Windows, `.run` on Linux. |
| Online setup | Resolves and downloads the signed release. |
| `SHA256SUMS.txt` | Checksums of the generated assets. |

Supply `--previous` with the previous signed update manifest when preparing later versions. Keep `app.id` stable and preserve the signing trust chain. `release-manifest` is available when you already produce the individual assets yourself; consult its [CLI options](doc:cli#release-manifest).

## Create releases in Studio {#studio}

Run `CyInstallerStudio` with `cyinstall` and `cyinstall-ui` beside it (`.exe` on Windows). Create a project folder or import an existing `cyinstaller.json`. The editor covers application details, platform executables, file sources, release notes, components/options, prerequisites, integration and signing. The advanced manifest preserves settings not exposed by the forms.

Choose the compiled application folder, output, platform and version, then the [verification mode](doc:security#trust-modes) and signing location. Keep private keys outside project, application and output folders; `.cyinstaller/studio.json` saves public settings only. **Validate**, resolve errors, then **Generate**. Each platform requires a matching native engine and application. Generation is local; the separate **Send draft and start GitHub Actions signing** command explicitly invokes the optional workflow. Node.js, Python and documentation generation are not runtime requirements.

## Choose Linux .run and .deb formats {#linux-packages}

In Studio's **Package → Linux installer formats**, select **.run**, **.deb**, or both. The existing `.run` format stays enabled when the section is absent. The same release can contain both installers and an independent portable archive. Configure the engine with this optional manifest section:

```json
"linux_packages": {
  "run": true,
  "deb": {
    "enabled": true,
    "package": "example-myapp",
    "maintainer": "Example Publisher <packages@example.invalid>",
    "depends": "libc6 (>= 2.28)",
    "section": "utils"
  }
}
```

Replace the example package identity, maintainer and dependencies with your own values. `package` defaults to `app.id`; Debian names must use lowercase letters, digits, `+`, `.` or `-` and have at least two characters. The Debian architecture is `amd64` for `x64`, or `arm64`; a SemVer prerelease such as `1.2.0-beta.1` becomes `1.2.0~beta.1` in the package database. The release and application still report the original SemVer.

Build on the matching Linux architecture with `dpkg-deb` available; package generation does not require root or fakeroot. `release` adds `App-1.2.0-linux-x64.deb` and its signed `assets.linux-x64.deb` entry. Setting `run` to `false` omits `.run` and the online setup; regular payload/engine assets remain. For individual installers, `pack --format run` and `pack --format deb` use the existing manifest/payload/version/output arguments. Windows uses `--format exe` or the default `native`.

The `.run` installer keeps CyInstaller's user/machine scope, component and hook behavior. The `.deb` is a fixed machine-wide package under `/opt/<app.id>` with all components, its local updater and a desktop launcher. Debian `Depends` handles system dependencies; CyInstaller's install hooks, legacy actions and interactive component/options pages are not run by the native package. Keep personal application data in the application's normal XDG locations, outside the package's `/opt` tree. Do not overwrite a `.run` installation with a `.deb`; migrate first.

**GitHub is the default and sufficient release source.** Publish the complete signed release assets together. An installed `.deb` selects the signed `deb` asset; CyInstaller verifies it and invokes APT on that local file. It does not use the ZIP update path for dpkg-owned files and does not add a publisher repository. Dependencies may still come from the distribution's existing repositories. See [native updates](doc:updates#linux-packages).

## Optionally configure a publisher APT repository {#apt}

Leave **Also configure a publisher APT repository** disabled for GitHub-only distribution. Enable it only when you already host a signed APT repository, then provide its HTTPS URL, suite, components and ASCII-armored **OpenPGP public key** in Studio. The key is imported into the manifest assets; private keys are refused. This is a different key format from CyInstaller's Ed25519 update-signing key. Add `apt` inside `linux_packages.deb` when using the manifest directly:

```json
"apt": {
  "enabled": true,
  "uri": "https://packages.example.invalid/myapp",
  "suite": "stable",
  "components": ["main"],
  "key_file": "assets/archive-public.asc"
}
```

This option additionally needs `gpg` at build time to validate the public key. The `.deb` includes `/etc/apt/sources.list.d/<package>.sources` and `/usr/share/keyrings/<package>-archive-keyring.asc`, linked by `Signed-By`. The source is a dpkg conffile, so local edits follow its retention rules. Package installation does not run `apt update`; repository hosting, package indexes, OpenPGP signing and publication remain publisher operations. CyInstaller's update menu continues to use the signed GitHub release even when the optional repository is configured.

See Debian's [package builder](https://manpages.debian.org/bookworm/dpkg/dpkg-deb.1.en.html) and [APT source configuration](https://manpages.debian.org/bookworm/apt/sources.list.5.en.html) for the native contracts.

## Publish autonomous portable copies {#portable}

Enable the appropriate portable target in Studio's Package page, or add this optional manifest section when both platforms are declared:

```json
"portable": {
  "windows": true,
  "linux": true,
  "config": "UserData/config",
  "data": "UserData/data",
  "cache": "UserData/cache",
  "logs": "UserData/logs",
  "preserve": ["profiles"]
}
```

The application must already support these local directories. Studio does not convert its storage behavior. Supply a separate portable-ready application folder in Studio or with `release --portable-app-dir` when it differs from the installed build. Paths are nonempty relative directories inside the portable copy; `_cyinstall`, `_hooks`, the standalone updater and the main executable cannot be preserved data directories. Keep config/data paths stable across releases.

The release adds `*-portable.zip` (ready to extract and run) and `*-portable-payload.zip` (application/updater update files). Signed `update.json` describes both alongside the regular assets. Publish the complete set in the same anonymously readable application release. The portable runtime selects `portable_payload`; it never substitutes the installed build's payload. Ordinary installations keep selecting the regular payload.

Each extracted copy contains `CyInstallerUpdate.exe` on Windows or `CyInstallerUpdate` on Linux, plus its engine and relative receipt under `_cyinstall/`. It can update itself without Studio, a setup or system registration. Data, settings and the previous version remain local; hooks, prerequisites and system integrations are disabled for portable operations. Package required portable runtimes with the application. See [application integration](doc:app-adoption#portable) and [user instructions](doc:updates#portable).

## Changelog and importance {#changelog}

Use one `## [version] - YYYY-MM-DD` section per application version. Write changes that are useful to users. Release metadata can distinguish `optional`, `recommended` and `critical`, identify security updates and impose a `minimum_version`. These values influence whether an installed version can skip the update. Refer to [update.json](doc:update-manifest) for the contract.

## Reusable GitHub workflow {#workflow}

The source tree supplies `.github/workflows/package.yml` and an application example at `templates/.github/workflows/release.yml`. Copy and adapt the example:

1. Replace the sample application's build with your real build, producing the requested platform folder.
2. Set the manifest and changelog paths and pin `cyinstaller_version` to the intended engine release.
3. Point the reusable-workflow reference at the location where you publish the engine workflow. Do not leave an example owner/repository or a moving unreviewed reference.
4. Ed25519/root: store the release private key in `CYINSTALLER_SIGNING_KEY`, never the root secret. Sigstore uses `id-token: write`; cosign uses configured KMS authentication or encrypted-key secrets. GitHub-only mode needs no signing secret.
5. For Windows Authenticode, optionally supply `WINDOWS_SIGNING_CERT` and `WINDOWS_SIGNING_CERT_PASSWORD` as documented by the workflow inputs.
6. Review the generated artifacts, then publish an application version tag through your normal release process.

Prerelease versions such as `1.1.0-beta.1` are published as prereleases. For a maintenance branch, the workflow finds the highest previous SemVer below the new version; publishing an older branch does not mark it as the latest main release.

These workflow files are supplied by the project; the presence of a workflow is not proof that a hosted release exists. Source builds and local generation work without publishing anything.

## Separate engine and application releases {#engine}

The engine's own `release.yml` produces its Windows/Linux binaries, schema and C++ client header. An application's workflow consumes that engine release and publishes the application's signed files. Changing your application version does not change CyInstaller's version or protocol.

## Build locally, optionally sign through GitHub Actions {#signing-actions}

Actions is optional and can consume account minutes. Local signing and GitHub-only mode need no remote jobs. A GitHub Secret cannot be downloaded back into Studio. To build locally and sign only prepared metadata remotely:

1. Select GitHub Actions in Studio, or use `release --defer-signing`. Output has `CYINSTALLER-SIGNING-PENDING.json` and is not ready for users. Cosign modes still need target-platform public verifier resources locally to construct installers.
2. Copy `templates/.github/workflows/sign-release.yml` into the application repository. Studio can export it without overwriting an existing workflow. It runs only on explicit dispatch, never on push. Review it before enabling it.
3. Set repository variables `CYINSTALLER_ENGINE_URL` and `CYINSTALLER_ENGINE_SHA256` for a trusted **Linux x64 engine ZIP containing `cyinstall`** with the new signing commands. Pin a real reviewed build; old engines may lack these commands. For private engine downloads, optionally set `CYINSTALLER_ENGINE_TOKEN` with read access. The workflow checks this independent hash and never executes the unsigned application's engine or hooks.
4. Ed25519/root: secret `CYINSTALLER_SIGNING_KEY` holds the release key; include the public root authorization in root mode. Sigstore: pin the exact workflow identity/issuer; the template grants `id-token: write`. Cosign: set `CYINSTALLER_COSIGN_KEY` to a KMS reference and add the provider authentication/federation step at the marked location. Alternatively set encrypted `COSIGN_PRIVATE_KEY` and `COSIGN_PASSWORD`; the template uses `env://COSIGN_PRIVATE_KEY`. Cloud authentication is not configured automatically.
5. Install GitHub CLI locally and run `gh auth login`. Explicitly send/start signing in Studio or use the CLI below. The broker uploads only described public assets, waits for its own request, checks returned metadata is byte-for-byte unchanged, then verifies the proof locally. Failure leaves the draft unpublished.

```sh
cyinstall release-sign-github --dir out/v1.0.0 --workflow sign-release.yml --ref main
```

For cosign/Sigstore add `--cosign` and, for Sigstore, `--trusted-root` for local verification. The default retains a signed draft. Studio's explicit publication checkbox or CLI `--publish` publishes **after** verification. Already published releases are never overwritten. Root mode publishes the independent public trust prerelease first. Assemble all platforms into one coherent local release directory before sending it; unrelated local files are not uploaded, and drafts with unknown extra assets are refused.

Alternatively, finalize locally with `cyinstall release-sign --dir out/v1.0.0 --key /protected/publisher.key`, or its cosign/Sigstore options. This checks all declared assets, removes the pending marker and rebuilds checksums. Manual publication after review remains possible.
