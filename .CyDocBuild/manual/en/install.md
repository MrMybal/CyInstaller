---
id: install
title: Install an application
description: Follow the setup wizard and choose the installation scope, files and settings.
section: Manual
parent: overview
order: 10
revision: 7
previous: overview
next: maintenance
---

## Start the setup {#start}

Use the setup supplied by the application's publisher for your operating system and architecture. An offline setup contains its payload. An online setup downloads and verifies the release using the configured trust mode and needs a network connection.

On Windows, open the `-setup.exe` or `-websetup.exe` file. On Linux, give the `.run` file execute permission and start it:

```sh
chmod +x ./DemoApp-1.0.0-linux-x64-setup.run
./DemoApp-1.0.0-linux-x64-setup.run
```

A Linux `.run` setup uses the graphical wizard when a desktop is available and the console otherwise. Run a per-user installation as your normal account. Choose the shared scope in the wizard when the publisher supports it; elevation is requested when needed. If the publisher supplies a `.deb`, use the [Debian installation instructions](doc:install#debian) instead.

## Follow the pages {#wizard}

```steps
{"items": [{"title": "Review the application and prerequisites", "body": "Read the welcome page and application license when supplied. Install required missing prerequisites; review optional ones.", "result": "Required prerequisites are available, or the wizard clearly identifies the one preventing progress.", "troubleshooting": "For failed runtime detection, check the requested version and architecture in [prerequisites](doc:prerequisites)."}, {"title": "Choose scope, folder, components and settings", "body": "Select a permitted scope and empty installation folder, then optional components and application settings. Required components remain selected. The publisher can restrict choices.", "result": "The summary shows the intended destination, scope and selected options.", "troubleshooting": "For an existing installation use [maintenance](doc:maintenance); for a different old installer see [migration](doc:updater-migration)."}, {"title": "Install and launch", "body": "Start from the summary and approve elevation when required for shared installation or a prerequisite. Open the application from the finish page if offered.", "result": "Installation completes and the application is available at the chosen location.", "troubleshooting": "If a restart is requested, follow the continuation below. Otherwise retain the error and consult [troubleshooting](doc:troubleshooting)."}]}
```

```image
{"id":"wizard-options","src":"assets/wizard-options-en.png","alt":"The real CyInstaller wizard displaying settings for Demo App","controls":"minimal"}
```

These images show a demonstration application. The available pages and settings come from the publisher's manifest, so another application can have a shorter wizard.

## Restart requests {#restart}

If a prerequisite requires a restart before installation can continue, the setup saves the answers and registers a continuation at the next sign-in. Restart, sign in with the same account and let that setup continue. A successful operation that requires a restart returns code `101` in the command-line interface; this is a success status with an additional action.

## Silent installation {#silent}

Silent setup reports errors through the process exit code without a graphical message box. Wait for completion and distinguish cancellation (`6`), restart-required success (`101`) and a healthy already-installed version (`18`).

For a first installation, provide the permitted folder and answers:

```powershell
.\DemoApp-1.0.0-win-x64-setup.exe --silent --install-prereqs --options answers.json
```

```sh
./DemoApp-1.0.0-linux-x64-setup.run --silent --install-prereqs --options answers.json
```

Prepare `answers.json` as described in [options and components](doc:options#answers). Silent mode still checks the destination, answers and required permissions. Use `--log` when diagnosing a failure.

When an **offline setup carrying its package** is rerun against a registered application whose directory still exists, Windows and Linux use the same rules:

| Setup version | Behavior | Exit status |
| --- | --- | --- |
| Newer than installed | Update in the recorded directory, retaining scope and options. | `0` on success, or `101` when a restart is required. |
| Same as installed | Repair missing/altered files, lost manifest metadata or a rebuilt receipt. Leave a healthy installation unchanged. | `0` after repair; `18` when no repair is needed. |
| Older than installed | Leave the newer installation unchanged. | `0`, with `up_to_date`. |

To request a downgrade explicitly, add `--allow-downgrade` to the older offline setup. The first-installation switches `--dir`, `--options` and `--set` do not relocate or reconfigure an installation during a silent update. Use [maintenance](doc:maintenance#modify) for settings changes and the supported migration path for relocation.

If the entire application directory is missing, follow [installation recovery](doc:maintenance#recovery). For regular application updates use [updates](doc:updates).

## Install the Debian/Ubuntu package {#debian}

When the publisher offers a `.deb` for your architecture, download it from the application's GitHub release and install that local file:

```sh
sudo apt install ./DemoApp-1.0.0-linux-x64.deb
```

APT registers a machine-wide installation under `/opt/<application-id>` and may obtain missing dependencies from your distribution's configured repositories. No publisher APT repository is required. This format installs a fixed set of components and a desktop application launcher; the `.run` wizard's scope, destination and component choices do not apply. Open the application normally after installation and use its [GitHub update command](doc:updates#linux-packages) for future releases. For removal and repair, see [Debian maintenance](doc:maintenance#debian).

An optional publisher APT source is installed only when that package was built with it enabled. Installing the local package does not run `apt update` automatically. If APT reports missing dependencies or an interrupted package operation, resolve that error before retrying; do not unpack the application manually over the installed files.
