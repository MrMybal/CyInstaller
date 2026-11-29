---
id: updater-migration
title: Replace an existing updater with CyInstaller
description: Move existing installations and update entry points to one engine while preserving application data.
section: Developers
parent: app-adoption
order: 106
revision: 8
previous: app-adoption
next: integration
---

## Define the changeover {#scope}

The migration is complete when all supported update paths of the new application go through CyInstaller: automatic checks, the update menu, notifications, downloads, applying, relaunch and rollback. Keep application-specific UI as needed, backed by the installed engine. Perform the [application implementation steps](doc:app-adoption) alongside this procedure.

Start with the real existing updater and installer. Find their startup hooks, timers, tray/menu actions, background processes, services, scheduled tasks, downloads, extraction/replacement scripts, relaunch code, dependencies, settings and release workflow. Record which configuration/data directories belong to the application and which contain user-created work. The old updater's name alone does not tell you how it is deployed.

| Existing behavior | CyInstaller replacement | Application change |
| --- | --- | --- |
| Query GitHub/latest or another version feed | `check` / `check --auto` | Route manual and automatic checks through one adapter. |
| Download an application ZIP or delta | `update --download-only` or the update window | Remove application-payload downloads from the application code. |
| Extract, copy, patch, rename or run a replacement script | `update --apply` or the update window | Delegate managed-file changes to the engine. |
| Run updater with elevated rights | Engine elevation for the selected scope | Keep the normal application unelevated. |
| Restart and show “what's new” | `--relaunch` and `--cy-updated-from` | Preserve existing document-saving and startup argument handling. |
| Maintain a rollback copy | CyInstaller's retained previous version | Remove the old rollback mechanism from the new update path. |
| Store channel/check interval preferences | Manifest defaults, then `config` | Convert only matching user preferences after installation. |

## Distinguish the first handoff from normal updates {#bootstrap}

| Current installation | Next action |
| --- | --- |
| Valid CyInstaller installation with the same `app.id` | Use its installed engine to update; do not run a second fresh installation. |
| Valid CyInstaller portable copy with the same `app.id` | Update through that copy's local engine, preserving its portable state and data. |
| Existing application installed by another system | Perform a first CyInstaller setup installation and preserve the relevant data. |
| Existing portable application using another updater or no updater | Distribute the first trusted CyInstaller portable archive, extract into a separate folder and transfer the relevant portable data explicitly. Keep the distribution portable. |
| Expected CyInstaller installation with missing engine/registration | Offer repair or the known setup; do not synthesize a receipt or resume an old updater. |
| Expected CyInstaller portable copy with missing engine/state | Restore a known portable archive while preserving its local user data; do not use installed-mode repair or fabricate portable state. |
| Explicit developer build | Disable automatic updating or use an isolated test installation. |

Copying `cyinstall` into a folder does not create a managed installation. The installer establishes the receipt, trusted key, `_cyinstall/app-install.json` and system registrations. `repair --dir` can recover an already managed installation with missing receipt data; it is not an importer for arbitrary legacy installations. Let the engine manage its metadata.

For portable distributions, `cyinstall release` creates the initial `*-portable.zip` with its engine, marker, verification policy and relative receipt already present, without system registration. Use that generated archive as the first handoff for an old portable application. Preserve the existing application ID/signing trust where applicable, map its old data directories explicitly, then connect the application to the local engine as described in [portable integration](doc:app-adoption#portable). Subsequent updates use the verified portable payload. The setup/destination/legacy-cleanup procedures below concern installed applications; portable updates do not run those system-integration actions.

The old installed application cannot read the new update protocol before it has been upgraded. There are two practical handoffs:

1. Distribute the first CyInstaller offline setup through the application's established trusted download/support channel and ask existing users to run it.
2. If maintaining the old update channel, publish one final transition release that offers or launches that CyInstaller setup. Its only migration role is handing over to the verified setup after the user saves work and closes the old application. It must not independently apply the new application payload.

For an automatic transition, verify the setup through the established trusted publisher mechanism before running it. A hash downloaded alongside an untrusted binary is not publisher authentication. If the old system cannot establish that trust, use the manual setup handoff. The new application has one CyInstaller adapter and no automatic fallback to the previous updater. Retain the old feed only as needed to reach old clients during the announced transition period.

## Choose a valid installation directory {#directory}

If a previous uninstall left a receipt but the whole registered application folder is absent, the setup supports [reinstallation from its own package](doc:maintenance#recovery), preserving scope, trust, options and data locations. The proposed folder uses the real application name under the previous parent. This recovery does not rename a surviving installation or require manually deleting its receipt/registry.

An already managed installation whose receipt was lost/damaged has a recovery path: a known same-version setup repairs it, and a newer one updates it using its `_cyinstall/` metadata. This exception does not make an arbitrary occupied legacy directory a valid first-install destination. See [receipt recovery](doc:maintenance#recovery).

In CyInstaller 0.1.1, fresh installation rejects a **nonempty** target directory. This check happens before `legacy.actions`, so putting an old uninstaller in `legacy` does not make installation into its occupied folder possible. The only occupied folders a setup accepts are the application’s own CyInstaller folders: an installation of the same application whose records were lost, or the folder its CyInstaller uninstallation left behind. Files there that are not part of the package are kept.

**Keep the normal application name and installation directory.** Never append `-CyInstaller`, `-Installer` or `-Setup` to bypass the nonempty-directory check. MonApp's default folder is `MonApp`. Leave the engine defaults in place, or declare the same application-based paths explicitly:

```json
{
  "install": {
    "scopes": ["user", "machine"],
    "default_scope": "user",
    "default_dir": {
      "user": "{programs}/{app.name}",
      "machine": "{programfiles}/{app.name}"
    },
    "allow_custom_dir": true
  }
}
```

If the canonical target contains an installation managed by another system, first close its processes, back up and preserve its configuration/data outside the program folder, and run the verified legacy uninstall/migration procedure **before starting CyInstaller setup**. Confirm the target is available without deleting unclassified user files, then install into the normal application directory. If the old program already uses another location, the canonical destination can be used when empty; ensure its uninstaller cannot remove the new destination or shared data. Keep application identity, data locations and user/machine scope stable. A version number or installer technology does not belong in the default installation folder.

For existing CyInstaller installations already using an incorrect suffixed folder, fix the defaults for new installations and prepare supported relocation or controlled uninstall/reinstall with data preservation. Changing `install.default_dir` does not relocate an installed application. Do not rename its folder in Explorer or fabricate receipts/registry paths. Portable copies retain their separate supported folder-move behavior.

For scripted rollouts over an existing application, a newer offline setup may be rerun with `--silent`: it updates in the recorded folder and retains scope/options. The first-installation `--dir`, `--options` and `--set` switches do not relocate or reconfigure that installation. See the [silent setup matrix](doc:install#silent). If choosing removal with a lost receipt, back up files kept inside the program folder: reconstructed-inventory uninstall can remove that whole folder.

## Preserve configuration and data {#data}

First close the old application, updater and any background writer. The fresh install path does not automatically discover and stop arbitrary legacy services. Take a backup outside both old and new installation roots and verify how it can be restored.

Prefer keeping the existing configuration/data locations by declaring their exact paths in the new manifest when the format remains compatible. This avoids moving personal data unnecessarily. Preserve user projects in their own locations; they are not application program files.

If paths must change, use a controlled migration with a documented conflict policy. Convert old settings explicitly; do not import arbitrary old updater state, cached executables, download URLs or signing credentials as trusted CyInstaller metadata. After a managed installation exists, transfer appropriate user choices with `config`, using the command's documented options. Keep `app.id` and the new installation's publisher key intact.

## Configure legacy actions carefully {#legacy}

`legacy.detect` is an OR list: one matching condition triggers the ordered action list. Use exact application-specific paths or uninstall registry keys. The actions run before new files are applied. Set `on_failure: "abort"` for a migration whose failure makes continuation unsafe.

Legacy handling can also run during later updates. Use an old-installation marker that stops matching after a successful migration, and make the actions safe to retry. A preserved configuration directory or the new installation directory is not a suitable legacy marker.

This **Windows fragment** shows migration from a specific old data directory followed by the registered old uninstaller. It applies when the old program uses a different location and the canonical destination is already empty. If the old program occupies that destination, migrate the required data and uninstall before setup as explained above; these actions cannot bypass the target check:

```json
{
  "legacy": {
    "detect": [
      {
        "type": "registry_key",
        "key": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1"
      }
    ],
    "actions": [
      {
        "type": "migrate",
        "from": "{appdata}/Cyberalien/MonApp Legacy",
        "to": "{paths.config}",
        "mode": "merge_keep_target",
        "on_failure": "abort"
      },
      {
        "type": "run_uninstaller",
        "from_registry": "HKCU/Software/Microsoft/Windows/CurrentVersion/Uninstall/MonApp_is1",
        "timeout_s": 120,
        "on_failure": "abort"
      }
    ]
  }
}
```

Review the old `QuietUninstallString`/`UninstallString` and its effects; command-line switches differ by installer. Do not add guessed universal silent arguments. A Linux migration uses the real old paths and supported actions instead of Windows registry detection.

The `migrate` action **moves data**, rather than promising a retained backup. With `merge_keep_target`, existing destination files win; the source directory can then be removed when path guards allow it, including source versions of conflicting files that were not copied. `merge_overwrite` replaces matching destination files. `move_if_target_empty` skips a nonempty destination. Missing source paths are skipped. Use distinct, non-overlapping source and destination directories, and retain the independent backup until migration and recovery have been proven.

External uninstallers, prerequisite installation and legacy moves are not all reversed by the new file transaction. If new installation fails after old cleanup, restoration can require the previous trusted installer and the data backup. Plan that recovery explicitly. Defer destructive legacy cleanup if it cannot safely precede a confirmed new installation.

## Replace the code and packaging {#replace}

Introduce the CyInstaller adapter, then connect the existing update controls to it. Remove the old automatic scheduler from the new application's initialization. Remove updater-only packages, helpers, service/task registrations and payload-application scripts after checking that they serve no unrelated feature. Stop/unregister installed legacy background components through the appropriate application-specific migration step.

Keep unrelated networking, download tools, application health checks and document-recovery features. Translate old user preferences only where their meaning matches the new settings. A failed CyInstaller check should produce a recoverable error, with retry/manual setup options; it must not trigger the former updater.

Update the release pipeline so **every** future application release contains the complete CyInstaller asset set, signed when required by its policy. Remove the old updater's packaging step when it is no longer needed for remaining transition clients. Align the program's displayed version, changelog, tag and `update.json` application version.

Publish a first managed application release and a second higher version to prove the complete path. Do not set an old, pre-CyInstaller update document as `--previous` unless it is a valid compatible CyInstaller update manifest for the same ID/trust chain. Read [release production](doc:app-adoption#release) and [distribution prerequisites](doc:app-adoption#ci).

## Verify before switching users {#acceptance}

| Scenario | Expected outcome |
| --- | --- |
| Fresh user-scope setup | Application, engine and receipt exist; the application's update command opens CyInstaller. |
| Old installation with representative settings/projects | The chosen destination is valid, user data survives and old updater background activity stops. |
| Deliberately occupied target | Setup refuses before legacy cleanup; existing files remain intact. |
| Managed `1.0.0` to `1.1.0` | Engine checks, verifies, downloads, applies and relaunches the new application. |
| User selects Later or cancels elevation | The application remains usable; no competing updater runs. |
| Offline, invalid signature/digest or application still running | A clear error is returned; verification is preserved and data is retained. |
| Startup confirmation and available rollback | Confirm healthy startup, and exercise the `103` rollback handoff in a separate controlled case. |
| Clean uninstall with configuration retention | The declared retention policy is honored and personal projects remain untouched. |
| Repeated setup/migration attempt | A managed installation is recognized; a destructive first-migration action is not blindly replayed. |

A changeover is ready when the application adapter, manifest, first-install handoff, data preservation, release production and a real engine-managed update work together. Record application-specific recovery instructions and remaining platform limits in that application's own documentation. Do not claim that another application has been migrated merely because this guide or an installer template exists.
