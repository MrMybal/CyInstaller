---
id: publishing
title: Produce and publish releases
description: Generate signed release assets and connect an application to the reusable GitHub workflow.
section: Developers
parent: quickstart
order: 130
revision: 1
---

## Release contents {#assets}

`cyinstall release` builds a coherent set of files from the manifest, built application, changelog and signing key. Asset names include the application filename, version and platform where applicable. A platform is `win-x64`, `linux-x64` or `linux-arm64` for the engine distributions configured by this project.

| Asset | Purpose |
| --- | --- |
| Application ZIP | Files installed at the application root. |
| `cyinstaller.json` | Manifest used for this release. |
| `update.json` and `.sig` | Update metadata and detached Ed25519 signature. |
| Engine ZIP | Matching CLI and UI for the release platform. |
| Offline setup | Contains the payload; `.exe` on Windows, `.run` on Linux. |
| Online setup | Resolves and downloads the signed release. |
| `SHA256SUMS.txt` | Checksums of the generated assets. |

Supply `--previous` with the previous signed update manifest when preparing later versions. Keep `app.id` stable and preserve the signing trust chain. `release-manifest` is available when you already produce the individual assets yourself; consult its [CLI options](doc:cli#release-manifest).

## Changelog and importance {#changelog}

Use one `## [version] - YYYY-MM-DD` section per application version. Write changes that are useful to users. Release metadata can distinguish `optional`, `recommended` and `critical`, identify security updates and impose a `minimum_version`. These values influence whether an installed version can skip the update. Refer to [update.json](doc:update-manifest) for the contract.

## Reusable GitHub workflow {#workflow}

The source tree supplies `.github/workflows/package.yml` and an application example at `templates/.github/workflows/release.yml`. Copy and adapt the example:

1. Replace the sample application's build with your real build, producing the requested platform folder.
2. Set the manifest and changelog paths and pin `cyinstaller_version` to the intended engine release.
3. Point the reusable-workflow reference at the location where you publish the engine workflow. Do not leave an example owner/repository or a moving unreviewed reference.
4. Store the private signing key in the application's `CYINSTALLER_SIGNING_KEY` GitHub Actions secret.
5. For Windows Authenticode, optionally supply `WINDOWS_SIGNING_CERT` and `WINDOWS_SIGNING_CERT_PASSWORD` as documented by the workflow inputs.
6. Review the generated artifacts, then publish an application version tag through your normal release process.

Prerelease versions such as `1.1.0-beta.1` are published as prereleases. For a maintenance branch, the workflow finds the highest previous SemVer below the new version; publishing an older branch does not mark it as the latest main release.

These workflow files are supplied by the project; the presence of a workflow is not proof that a hosted release exists. Source builds and local generation work without publishing anything.

## Separate engine and application releases {#engine}

The engine's own `release.yml` produces its Windows/Linux binaries, schema and C++ client header. An application's workflow consumes that engine release and publishes the application's signed files. Changing your application version does not change CyInstaller's version or protocol.
