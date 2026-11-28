---
id: updates
title: Update and restore an application
description: Check for updates, choose when to apply them and recover the previous version.
section: Manual
parent: overview
order: 30
revision: 6
previous: maintenance
next: troubleshooting
---

## Check and choose {#check}

An application can offer CyInstaller's update window or display update information in its own interface. The update window shows the installed and available versions, release notes and available actions. Depending on the publisher's policy, you can update, postpone or skip a version. A mandatory update cannot be skipped; the host application can also suppress postponement.

```sh
cyinstall check --app example.demo
cyinstall config --app example.demo set channel beta
```

`stable` selects stable releases. `beta` can also select prereleases. Version comparison uses SemVer rather than the publication date, so a maintenance release for an older branch does not supersede a newer version. `check --auto` respects the configured check interval and automatic-check preference.

## Update a portable copy directly {#portable}

Open `CyInstallerUpdate.exe` beside the portable application on Windows, or `CyInstallerUpdate` on Linux. The window checks for releases, displays the portable folder being updated and verifies the download and replaces the files. Accept the update and let the application close when requested. Studio and an installer are not required.

The publisher must provide portable update assets for your platform. The updater keeps your declared local data folders and stores its settings, receipt, cache and previous version in `_cyinstall/`. Keep this folder with the application when moving or copying it. Each copy has independent state, including when a normally installed version of the same application also exists. The portable folder must be writable; the updater does not request administrator rights.

For command-line use, run `_cyinstall/cyinstall check`, `_cyinstall/cyinstall update` or `_cyinstall/cyinstall rollback` from the portable folder (add `.exe` on Windows). These commands automatically target that copy. `--download-only`, `--apply`, `startup` and `confirm` use the same local state. Repair requires re-extracting a known portable archive while preserving your data; to remove a portable copy, back up its data and delete its folder.

## Download now, apply later {#apply}

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Downloading verifies and caches the update; exit code `102` means it is ready. Applying changes the installation. Close the application when requested. Integrations can pass `--wait-pid` and `--relaunch` so the engine waits for the host process and restarts it afterward.

Options, component choices and mutable files are retained according to the new manifest. The engine stages replacements and keeps one previous version. A failed transaction attempts to restore the previous state. A shared installation can download updates without administrator rights; rights are requested when applying protected changes.

Preparing an update downloads the application payload, its manifest and the matching engine archive when supplied. Once preparation returns `102`, `--apply` can use that verified local set without contacting the release server. Any newly required prerequisite or publisher hook that needs the network remains a separate requirement. Keep the cache until applying; a missing or altered asset is refused or must be downloaded again.

The graphical update window prepares these files while the application remains open, then asks it to close before replacement. With `--relaunch`, the engine also attempts to restart the version still installed if applying fails or there is nothing to update; retain the error even if the application reopens. See [process integration](doc:integration#apply).

## Update a Linux .deb installation from GitHub {#linux-packages}

A generated Debian/Ubuntu package includes its local CyInstaller updater. Use the application's normal update command or call the `_cyinstall/cyinstall` inside that installation. Checks and downloads read the GitHub release under the application’s verification policy; no publisher APT repository is required. The native package selects `deb`, while `.run` installations select `payload` and portable copies select `portable_payload`.

Preparing downloads/verifies the `.deb` and manifest without changing installed files. Applying requests administrator rights, verifies package name/version/architecture and invokes APT on the verified local file. APT updates its own database and keeps ownership of the installed files; CyInstaller never unpacks a ZIP over them. An already prepared application update can apply without GitHub access, but any missing system dependency may still require the distribution's repositories. Do not interrupt dpkg while it is committing a package operation.

CyInstaller also attempts to cache the previous verified Debian package for rollback. A retained complete set supports native rollback offline; otherwise the original GitHub release must remain accessible. Repair reinstalls the verified current `.deb`. If a package operation fails, retain APT/dpkg's error and restore a consistent package state before retrying. The optional publisher APT source is an additional system integration; it does not change the source used by CyInstaller's update menu.

## Cancel an operation {#cancel}

Use the window's cancellation action or Ctrl+C in the console and wait for the final result. The engine checks cancellation between steps and attempts to undo changes already made; code `6` means cancellation. Cancelling a download does not replace the application. Avoid forcibly terminating the updater or deleting its journal/backups during recovery. Application developers can use the [supported process cancellation interface](doc:integration#cancel).

## Restore the previous version {#rollback}

```sh
cyinstall rollback --app example.demo
```

Rollback restores the version retained by the last successful update. Only one previous version is kept, and it is consumed by rollback. This is not an archive of every released version. An intentional downgrade through `update --version` requires `--allow-downgrade`.

After a successful rollback, the version you left is added to the skipped-version preference, so an optional update does not immediately reinstall it. A mandatory release overrides that skip. Review the selected version with `check`; clear the skipped list with `cyinstall config --app example.demo set skipped_versions ""` when you deliberately want to consider skipped versions again.

## Confirm successful startup {#startup}

When the publisher enables `update.confirm_startup`, the application must call `startup` early and `confirm` once its interface and data are ready. Too many unconfirmed starts produce code `103`, allowing the application to open the rollback suggestion window. That window lets the user restore the previous version or keep the new one.

See [application integration](doc:integration#startup) for the host-side calls and [update manifest](doc:update-manifest) for release metadata.

## Walk through one complete update {#walkthrough}

Use an isolated managed installation such as `1.0.0` and a higher release matching its verification policy such as `1.1.0` available from its configured distribution repository. Local release generation alone does not publish it. Application users normally use their application’s update command; these engine calls are also useful to developers validating the integration. Replace `example.demo` with the actual ID and use the installed engine.

```steps
{"items": [{"title": "Check manually", "body": "Run `cyinstall check --app example.demo` without `--auto` for an explicit user request.", "result": "Code `100` identifies an available update, and `102` means it is already downloaded and ready; `0` means no update is selected. Other results need diagnosis, not an “up to date” message.", "troubleshooting": "Check the configured channel, release version, anonymous asset access and [network/signature symptoms](doc:troubleshooting#downloads)."}, {"title": "Download without changing the application", "body": "Run `cyinstall update --app example.demo --download-only`.", "result": "Code `102` indicates that the verified update is ready. The installed application has not yet been replaced.", "troubleshooting": "Keep the error and check connectivity, available space and original release assets. Never bypass hash checks or required signature verification."}, {"title": "Save work and apply", "body": "Save documents and close the application, then run `cyinstall update --app example.demo --apply`. An application integration instead hands off with its real `--wait-pid` and handles normal close requests.", "result": "The engine applies the update, requesting elevation if protected changes require it. Starting the application shows the new version.", "troubleshooting": "If the application is still open or elevation is cancelled, resolve that condition and retry; do not start a second updater."}, {"title": "Confirm a healthy start", "body": "Exercise the application’s normal startup. When confirmation is enabled, its integration calls `confirm` only after initialization succeeds.", "result": "The new version runs with the intended settings and data. A previous version is available for [rollback](doc:updates#rollback) when retained.", "troubleshooting": "If startup is unhealthy, preserve user data and follow the startup/rollback guidance above."}]}
```

```diagram
{"type": "flow", "title": "Update checkpoints", "description": "Downloading verifies the release before managed files change; confirmation follows a healthy application start.", "nodes": [{"id": "check", "label": "Check", "x": 0, "y": 0}, {"id": "download", "label": "Download", "x": 300, "y": 0}, {"id": "apply", "label": "Apply", "x": 0, "y": 150}, {"id": "confirm", "label": "Confirm", "x": 300, "y": 150}], "edges": [{"from": "check", "to": "download", "label": "100"}, {"from": "download", "to": "apply", "label": "102"}, {"from": "apply", "to": "confirm", "label": "Startup"}]}
```
