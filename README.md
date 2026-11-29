<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="Documentation/Documentation.html#/en/overview">Manual</a><br>
      <a href="Documentation/Documentation.html#/en/quickstart">Developer quickstart</a><br>
      <a href="Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md">Integration guide (.md)</a><br>
      <a href="Documentation/Documentation.html#/en/troubleshooting">Troubleshooting</a><br>
      <a href="https://github.com/MrMybal/CyInstaller">GitHub</a><br><br>
      <sub>README</sub><br>
      <a href="README.md">English</a> · <a href="README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <img src="assets/branding/cyinstaller.png" alt="CyInstaller" width="128">
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Application license</sub><br><a href="LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="VERSION.md"><strong>0.1.1</strong></a><br><strong>IN DEVELOPMENT</strong></p>
      <p><sub>Windows x64<br>Linux x64 · arm64</sub></p>
      <p><a href="https://github.com/MrMybal/CyInstaller/releases/tag/v0.1.1">Download Studio 0.1.1</a></p>
    </td>
  </tr>
</table>

<h1 align="center">CyInstaller</h1>

A shared installer and updater engine for developers distributing applications through GitHub releases. Describe your application once, then create native setups, update metadata with optional signing and a consistent maintenance experience.

> **IN DEVELOPMENT · 0.1.1**
>
> Windows and Linux implementations are available in the source tree. Read the [version notes and current limits](VERSION.md) before deploying an application.

**Source updates on `main`:** the current guides include later recovery and silent-setup fixes. The downloadable 0.1.1 files still correspond to [the published build](https://github.com/MrMybal/CyInstaller/commit/b2149473c697264626901beb02ce7b2764ddf949). Build the current sources to include these later fixes; see the [source changes](VERSION.md#source-updates-on-main).

[![CyInstaller's real Windows wizard showing the settings of a demonstration application](assets/screenshots/wizard-options-en.png)](assets/screenshots/wizard-options-en.png)

## What CyInstaller does

Your application manifest defines files, components, settings, prerequisites and system integration. `cyinstall` provides the console and JSON interface; `cyinstall-ui` presents the same installation engine through a configurable wizard and maintenance/update windows. Each installed application keeps its own engine in `_cyinstall/`.

Use `cyinstall release` to turn a built application folder into a payload, `update.json`, engine archive and offline/online setups. Build locally without Actions; an optional reusable GitHub workflow can automate packaging and publication after adaptation to your application.

[![The welcome page for Demo App in CyInstaller's actual installation wizard](assets/screenshots/wizard-welcome-en.png)](assets/screenshots/wizard-welcome-en.png)

The screenshots use a demonstration application. Available pages and options come from the application's manifest.

## Features

- **Installation and maintenance:** install, verify, repair, modify, standard/clean uninstall and controlled data retention.
- **Update trust choices:** GitHub-only updates without any signing key, your own Ed25519 key, or a separate root authority with revocable release keys. A GitHub-only application can start signing later: installed copies adopt the key at their next update. SHA-256 verification, channels, prepared updates, rollback and startup confirmation remain available.
- **Prepared updates and recovery:** cache the payload, manifest and matching engine before closing the app, apply prepared files offline, recover interrupted operations and repair damaged installation records. External prerequisites can still need the network.
- **Application lifecycle:** normal close/save handling, relaunch after an apply failure or a no-op when requested, and cancellation through the process interface or Windows C++ client.
- **Autonomous portable apps:** separate Windows/Linux archives with a bundled updater, local state and preserved data; update directly from the portable copy, including after moving its folder.
- **CyInstallerStudio:** native English/French project editor, preflight validation, external signing-key management and local setup/portable-release generation.
- **Application choices:** required/optional components, typed settings, conditional pages and JSON answer files.
- **Native integration:** shortcuts, associations, URL protocols and PATH integration; Windows registry and Linux XDG/package-manager support where applicable.
- **Release tooling:** setup generation, signing-key rotation, reusable workflows and a Windows C++17 update client. Other languages and Linux applications use the executable/JSON contract.

---

## Installation

Download [Studio 0.1.1](https://github.com/MrMybal/CyInstaller/releases/tag/v0.1.1) for your platform:

| Platform | Install | Portable |
| --- | --- | --- |
| Windows x64 | [Setup .exe](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-win-x64-setup.exe) | [Portable .zip](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-win-x64-portable.zip) |
| Linux x64 | [Installer .run](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64-setup.run) · [Debian/Ubuntu .deb](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64.deb) | [Portable .zip](https://github.com/MrMybal/CyInstaller/releases/download/v0.1.1/CyInstallerStudio-0.1.1-linux-x64-portable.zip) |

Run the installer, or extract the complete portable archive and start `CyInstallerStudio`. Choose **Update Studio…** in its sidebar for this copy's updater; portable copies can also launch `CyInstallerUpdate`. Keep portable projects in the preserved `Projects/` folder or outside the program directory. The Windows and `.run` installers let you select another installation directory; Program Files is not required. Native `.deb` installations keep their package-owned location. Studio uses GitHub-only verification without a signing key and reads the public release repository without credentials.

After an incomplete uninstall, the setup can reinstall a missing application directory while retaining its settings and data locations. A lost local manifest can be restored from its verified setup copy. See [installation recovery](Documentation/Documentation.html#/en/maintenance/recovery).

The downloadable Studio builds are x64. Linux builds target glibc 2.28+; arm64 remains a separate source build target. To use the engine directly, keep `cyinstall` and `cyinstall-ui` together, or follow the source instructions below. Reading the [complete manual](Documentation/Documentation.html#/en/overview) requires only a browser: open the local HTML file and keep its entire `DocData/` folder beside it.

| Target | Runtime |
| --- | --- |
| Windows x64 | CLI and DirectX 11 graphical wizard; statically linked C++ runtime. |
| Linux x64 / arm64 | CLI and SDL3 graphical wizard; libcurl for HTTPS and the appropriate desktop libraries for graphics. Portable release builds target glibc 2.28+. |

macOS is not implemented. See the [current platform limits](Documentation/Documentation.html#/en/platforms).

## Source, build and required libraries

Use CMake 3.24+ and a C++20 compiler. CMake downloads dependency archives pinned by version/revision and SHA-256. Use `-DCYI_BUILD_UI=OFF -DCYI_BUILD_STUDIO=OFF` for a console-only build.

```sh
git clone https://github.com/MrMybal/CyInstaller.git
cd CyInstaller
```

<details>
<summary><strong>Windows x64 · Visual Studio 2022</strong></summary>

Install the Desktop development with C++ workload, then run from the source root:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Output: `build/bin/Release/CyInstallerStudio.exe`, `cyinstall.exe` and `cyinstall-ui.exe`. Keep the three executables together. Build the distributable Studio ZIP with `cmake --build build --config Release --target studio_bundle`; it is written under `build/studio-dist/`.

</details>

<details>
<summary><strong>Linux · GCC 13+ or compatible Clang, Ninja</strong></summary>

Install SDL3's X11/Wayland development prerequisites for the UI; see the [build guide](Documentation/Documentation.html#/en/build/linux). Python 3 is used by test scripts.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Output: `build/bin/CyInstallerStudio`, `cyinstall` and `cyinstall-ui`. Use `cmake --build build --target studio_bundle` to create the Studio ZIP under `build/studio-dist/`. For a glibc 2.28 release build with Podman/Docker:

```sh
tools/build_linux_portable.sh build-portable
tools/build_linux_portable.sh build-portable-arm64 arm64
```

</details>

### Package an application

Open CyInstallerStudio, create a project or import `cyinstaller.json`, select your compiled application folder and configure the release. **New projects start in GitHub-only mode: no signing key is needed to validate or generate.** The Studio saves its settings in `.cyinstaller/studio.json` and generates the same assets as the CLI. It requires no Node.js or Python at runtime. Generate each platform on its matching OS and architecture.

Choose the [trust mode](Documentation/Documentation.html#/en/security/trust-modes) before the first distribution. Verification is built into the engine: nothing else is bundled with your application, and users receive no secrets. A GitHub-only application can move to a signed mode later, never the reverse. [Optional Actions signing](Documentation/Documentation.html#/en/publishing/signing-actions) can consume minutes; local signing and GitHub-only mode need none.

For a CLI release without signing, adapt the files in [templates/](templates/README.md) and replace the manifest's entire `signing` object with `{"mode":"github"}`. With the built application in `dist/win-x64` and a matching changelog section:

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

The application's version `1.0.0` in this example is independent of CyInstaller's `0.1.1`. On Linux, use a Linux engine and application folder. Follow the [complete quickstart](Documentation/Documentation.html#/en/quickstart) for target selection, optional signing and publication. To sign with Ed25519, create a key outside the repository, configure its public key in the manifest and add `--key` to the release command. Creating a release key in Studio selects Ed25519. Imported manifests without `signing.mode` retain Ed25519 behavior.

### Linux .run and .deb installers

Choose **.run**, **.deb** or both in Studio's **Package → Linux installer formats**. The engine reads `linux_packages.run` (default `true`) and `linux_packages.deb.enabled` (default `false`) from the manifest. Debian output also requires a package maintainer and `dpkg-deb` on the Linux build machine; configure the package name and native `Depends` field for your application.

Both formats use **GitHub Releases** for CyInstaller updates, with the selected verification mode. An installed `.deb` downloads the Debian asset, verifies its hash and any required signature, then installs the local file through APT, keeping dpkg's file ownership and package database consistent. No publisher APT repository is required. The `.run` keeps CyInstaller's normal installation/update path; portable archives remain a separate choice.

An **optional APT repository** setting accepts an HTTPS URL, suite, components and OpenPGP public key, adding a `Signed-By` source to the `.deb`. It also requires `gpg` for generation. Repository hosting/signing stays under your control; enabling the option does not publish a repository. See [Linux formats and optional APT configuration](Documentation/Documentation.html#/en/publishing/linux-packages).

### Portable releases that update themselves

For a portable-ready application, enable **Windows portable release** and/or **Linux portable release** on Studio's Package page, or set `"portable": { "windows": true, "linux": true }` in a manifest declaring both targets. A separate portable application folder can be selected in Studio or passed as `release --portable-app-dir`. Publish all generated release assets together, including `*-portable.zip` and `*-portable-payload.zip`, to the application's anonymously readable GitHub release repository.

Users extract `*-portable.zip` and launch `CyInstallerUpdate.exe` on Windows or `CyInstallerUpdate` on Linux to check and apply verified updates **from that copy**, without Studio or a setup. Applications can call their local `_cyinstall/cyinstall-ui update ui --wait-pid <PID> --relaunch` (add `.exe` on Windows), and use local CLI `check`, `startup` and `confirm` calls. No portable directory argument is needed when calling the bundled engine.

The app must store portable data locally: defaults are `UserData/config`, `UserData/data`, `UserData/cache` and `UserData/logs`. Configure these directories and `portable.preserve` for additional data folders. CyInstaller preserves them during update/rollback and keeps its receipt, settings and rollback point under `_cyinstall/`. Keep that folder with the app when moving it; the portable directory must be writable. See [portable publishing](Documentation/Documentation.html#/en/publishing/portable) and [portable updates](Documentation/Documentation.html#/en/updates/portable).

The [complete integration and migration guide](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md) explains how to connect the application's real menu, automatic checks, portable data paths, normal close and restart. A legacy portable application starts with a trusted generated portable archive; an already managed copy uses its own engine. Installed-mode repair and system registration are separate from portable recovery.

### Apply a prepared update offline

From the engine bundled with the application, prepare while online, then apply the same verified set later:

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Replace `example.demo` with the installed application's ID. For a portable copy, run that copy's `_cyinstall/cyinstall` (`.exe` on Windows) with the same update flags and omit `--app` to keep the operation local.

Code `102` means the application files, manifest and supplied release engine are ready locally. Keep their cache; any missing prerequisite or network-dependent publisher hook remains a separate requirement. The graphical update window downloads before asking the application to close. If a managed installation record is damaged, use [receipt recovery](Documentation/Documentation.html#/en/maintenance/recovery); do not delete the application's data to repair it. See [cancellation and recovery](Documentation/Documentation.html#/en/updates/cancel).

---

## License

CyInstaller uses the [MIT license](LICENSE). Copyright (c) 2026 Cyberalien. Third-party components retain their own terms.

### Third-party components

| Library · source | License · terms | Use / scope |
| --- | --- | --- |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | [MIT](licenses/nlohmann-json-LICENSE.txt) | JSON parsing in the engine. |
| [miniz 3.0.2](https://github.com/richgel999/miniz) | [MIT](licenses/miniz-LICENSE.txt) | ZIP payload creation and extraction. |
| [Monocypher 4.0.2](https://monocypher.org) | [BSD-2-Clause OR CC0-1.0](licenses/Monocypher-LICENSE.txt) | Ed25519 signing and verification; dual-license choice. |
| [CLI11 2.4.2](https://github.com/CLIUtils/CLI11) | [BSD-3-Clause](licenses/CLI11-LICENSE.txt) | Command-line parsing in CLI and UI. |
| [CyUI 1.2.0 · pinned revision 14e1c6f](https://github.com/MrMybal/CyUI) | [MIT](licenses/CyUI-LICENSE.txt) | Optional graphical interface and document views. |
| [Dear ImGui · bundled with CyUI](https://github.com/ocornut/imgui) | [MIT](licenses/Dear-ImGui-LICENSE.txt) | Graphical interface, using the pinned CyUI copy. |
| [md4c · bundled with CyUI](https://github.com/mity/md4c) | [MIT](licenses/md4c-LICENSE.txt) | Markdown release-note rendering in the UI. |
| [stb · bundled with CyUI](https://github.com/nothings/stb) | [MIT OR public domain](licenses/stb-LICENSE.txt) | Image handling and Linux capture support; component notices apply. |
| [SDL3 · pinned revision fa2c02b](https://github.com/libsdl-org/SDL) | [zlib](licenses/SDL-LICENSE.txt) | Linux graphical host only. |
| [doctest 2.4.11](https://github.com/doctest/doctest) | [MIT](licenses/doctest-LICENSE.txt) | Development tests; not linked into installed engine executables. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](licenses/CyDoc-LICENSE.txt) | Local documentation reader and generation toolchain. |
| [marked 17.0.6](https://github.com/markedjs/marked) | [MIT](licenses/marked-LICENSE.txt) | Documentation Markdown compilation at build time. |
| [PrismJS 1.30.0](https://github.com/PrismJS/prism) | [MIT](licenses/PrismJS-LICENSE.txt) | Documentation syntax highlighting at build time. |
| [esbuild 0.25.12](https://github.com/evanw/esbuild) | [MIT](licenses/esbuild-LICENSE.txt) | Documentation bundling at build time. |

Retain the complete notices under [licenses/](licenses/). This table is an index, not a replacement for component and transitive notices. Documentation generation tools are not engine runtime dependencies.

## References and links

- [Complete application implementation and updater migration guide](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md) · [HTML implementation guide](Documentation/Documentation.html#/en/app-adoption) · [HTML migration guide](Documentation/Documentation.html#/en/updater-migration).
- [Source repository](https://github.com/MrMybal/CyInstaller).
- [English manual](Documentation/Documentation.html#/en/overview) · [French manual](Documentation/Documentation.html#/fr/overview).
- [First offline installation tutorial](Documentation/Documentation.html#/en/quickstart/first-install) · [Complete update walkthrough](Documentation/Documentation.html#/en/updates/walkthrough) · [Find your way around the manual](Documentation/Documentation.html#/en/overview/reading).
- [CLI reference](Documentation/Documentation.html#/en/cli) · [Manifest reference](Documentation/Documentation.html#/en/manifest).
- [Windows C++ client](client/cyinstall_client.hpp) · [Application templates](templates/README.md).
- [Version notes and limitations](VERSION.md) · [Technical source documents](docs/README.md).

<details>
<summary>AI Usage</summary>

Read the [integration instructions for agents](AGENTS.md) before adapting an application's installer. Preserve the real product name and normal installation directory, including during migration. Continue with the [complete integration and migration guide](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md).

</details>
