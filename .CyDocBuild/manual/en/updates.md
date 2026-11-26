---
id: updates
title: Update and restore an application
description: Check for signed updates, choose when to apply them and recover the previous version.
section: Manual
parent: overview
order: 30
revision: 1
---

## Check and choose {#check}

An application can offer CyInstaller's update window or display update information in its own interface. The update window shows the installed and available versions, release notes and available actions. Depending on the publisher's policy, you can update, postpone or skip a version. A mandatory update cannot be skipped; the host application can also suppress postponement.

```sh
cyinstall check --app example.demo
cyinstall config --app example.demo --channel beta
```

`stable` selects stable releases. `beta` can also select prereleases. Version comparison uses SemVer rather than the publication date, so a maintenance release for an older branch does not supersede a newer version. `check --auto` respects the configured check interval and automatic-check preference.

## Download now, apply later {#apply}

```sh
cyinstall update --app example.demo --download-only
cyinstall update --app example.demo --apply
```

Downloading verifies and caches the update; exit code `102` means it is ready. Applying changes the installation. Close the application when requested. Integrations can pass `--wait-pid` and `--relaunch` so the engine waits for the host process and restarts it afterward.

Options, component choices and mutable files are retained according to the new manifest. The engine stages replacements and keeps one previous version. A failed transaction attempts to restore the previous state. A shared installation can download updates without administrator rights; rights are requested when applying protected changes.

## Restore the previous version {#rollback}

```sh
cyinstall rollback --app example.demo
```

Rollback restores the version retained by the last successful update. Only one previous version is kept, and it is consumed by rollback. This is not an archive of every released version. An intentional downgrade through `update --version` requires `--allow-downgrade`.

## Confirm successful startup {#startup}

When the publisher enables `update.confirm_startup`, the application must call `startup` early and `confirm` once its interface and data are ready. Too many unconfirmed starts produce code `103`, allowing the application to open the rollback suggestion window. That window lets the user restore the previous version or keep the new one.

See [application integration](doc:integration#startup) for the host-side calls and [update manifest](doc:update-manifest) for release metadata.
