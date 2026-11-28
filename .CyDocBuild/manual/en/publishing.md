---
id: publishing
title: Produce and publish releases
description: Generate signed release assets and connect an application to the reusable GitHub workflow.
section: Developers
parent: quickstart
order: 130
revision: 2
previous: integration
next: security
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

## Create releases in Studio {#studio}

Run `CyInstallerStudio` with `cyinstall` and `cyinstall-ui` beside it (`.exe` on Windows). Create a project folder or import an existing `cyinstaller.json`. The editor covers application details, platform executables, file sources, release notes, components/options, prerequisites, integration and signing. The advanced manifest preserves settings not exposed by the forms.

Choose the compiled application folder, output, platform and version. Keep the private key outside the project, application folders and outputs; the sidecar `.cyinstaller/studio.json` never stores the private key or its location. **Validate**, resolve errors, then **Generate**. Each platform requires a matching native engine and application build. Review the generated files before publishing; Studio performs local generation only. Node.js, Python and documentation generation are not runtime requirements.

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
4. Store the private signing key in the application's `CYINSTALLER_SIGNING_KEY` GitHub Actions secret.
5. For Windows Authenticode, optionally supply `WINDOWS_SIGNING_CERT` and `WINDOWS_SIGNING_CERT_PASSWORD` as documented by the workflow inputs.
6. Review the generated artifacts, then publish an application version tag through your normal release process.

Prerelease versions such as `1.1.0-beta.1` are published as prereleases. For a maintenance branch, the workflow finds the highest previous SemVer below the new version; publishing an older branch does not mark it as the latest main release.

These workflow files are supplied by the project; the presence of a workflow is not proof that a hosted release exists. Source builds and local generation work without publishing anything.

## Separate engine and application releases {#engine}

The engine's own `release.yml` produces its Windows/Linux binaries, schema and C++ client header. An application's workflow consumes that engine release and publishes the application's signed files. Changing your application version does not change CyInstaller's version or protocol.
