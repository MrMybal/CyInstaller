---
id: maintenance
title: Repair, modify and uninstall
description: Maintain an installed application and control which data is retained.
section: Manual
parent: overview
order: 20
revision: 7
previous: install
next: updates
---

## Open maintenance {#open}

Reopen the application's setup or start its installed interface:

```powershell
.\_cyinstall\cyinstall-ui.exe maintenance
```

```sh
./_cyinstall/cyinstall-ui maintenance
```

When an engine is called from the application's `_cyinstall/` folder, it identifies that installation automatically. From a separate engine copy, supply `--app` with the application's permanent ID. Windows also exposes the uninstaller through the system's installed-applications list.

## Verify and repair {#repair}

`verify` compares the recorded files with their expected hashes without repairing them. `repair` restores missing or altered managed files and integrations from the relevant payload. It preserves files declared mutable and files outside its managed inventory.

```sh
cyinstall verify --app example.demo
cyinstall repair --app example.demo
```

The graphical maintenance window offers repair as well. A missing receipt can be reconstructed from the installed `_cyinstall/` metadata; if automatic discovery is insufficient, use `repair --dir` with the installation folder. Network access may be needed to obtain the payload.

## Recover an interrupted operation or damaged receipt {#recovery}

On the next relevant operation, CyInstaller recovers interrupted transactions before reading installation state. Keep its state directory, journal and backups together. If rollback fails, keep the backups and `transaction.failed.json` for diagnosis.

Choose the recovery path that matches what remains:

| What remains | Action | Result |
| --- | --- | --- |
| Receipt lost or unreadable; `_cyinstall/` metadata still usable | Run the trusted same-version setup or `repair --dir <installation-folder>`. | The engine rebuilds the receipt, restores the package and inventories its files. |
| Receipt and manifest copy lost; the folder still has the same application's `_cyinstall/app-install.json` | Run the trusted setup and select that recognized folder. | Setup applies its own manifest file by file, retaining files outside its package. |
| A normal CyInstaller uninstall left the application folder | Select that same folder in setup. | The engine recognizes its `former-install.json` record and preserves unrelated files. |
| Entire application folder gone, but a receipt remains | Run a same-version or newer setup. | Reinstallation retains the recorded scope, compatible options, trust and data locations; it proposes the real application name under the previous parent. |
| Local manifest lost, but the application and its receipt remain | Use a matching setup to repair, or a newer offline setup to update. | The package provides the missing manifest; the installed verification policy still applies. |

An unreadable receipt is retained as `receipt.damaged.json`. A rebuilt receipt is marked `rebuilt` until a complete repair or update restores its file inventory. Until then, `verify` reports incomplete state (`13`, with `receipt_rebuilt` in JSON). Complete recovery before changing components.

For `repair --manifest <file>`, the supplied manifest must match the SHA-256 recorded in the receipt. That repair restores an exact copy; it does not accept a replacement verification policy. Network access may be needed to obtain the installed version's payload when no matching local package is supplied.

An older setup cannot reinstall a missing newer application. Its graphical maintenance window lets you remove the stale registration first. To keep the application, prefer a trusted same-version or newer setup. An unrelated occupied folder remains invalid; recovery neither renames a surviving installation nor makes arbitrary folders safe to overwrite.

Portable copies use a separate path: re-extract a trusted portable archive while preserving its declared local data folders. Installed-mode `repair`, `modify` and uninstall do not manage portable copies; see [portable updates](doc:updates#portable).

## Maintain a native Debian package {#debian}

For a `.deb` installation, **Repair** reinstalls the signed current GitHub package through APT and retains personal application data. If only the global CyInstaller receipt was lost, `repair --dir /opt/<app.id>` can restore it from the package-owned template. If that template is missing too, reinstall the known `.deb` with APT; do not rebuild it as a `.run` installation or extract a ZIP into `/opt`.

Component modification is unavailable because the native package has a fixed file inventory. **Uninstall** uses APT removal; its optional purge removes package conffiles, including a package-supplied APT source. Personal XDG application data is retained. This native purge does not perform CyInstaller's per-user data cleanup. Locally edited or obsolete conffiles follow dpkg's retention rules.

Keep the package name and installation directory stable. An external APT upgrade of a generated package refreshes the CyInstaller registration as well. Do not run independent package operations concurrently; an APT/dpkg lock error should be resolved by waiting for the current operation, not by deleting its lock files.

## Change components and settings {#modify}

Choose **Modify** to change optional components, shortcuts or manifest-defined settings. The engine recalculates the selected files and records the new values. In the console:

```sh
cyinstall modify --app example.demo --interactive
cyinstall options --app example.demo --export-defaults
```

Settings available for modification depend on the application manifest. See [options and answer files](doc:options).

## Remove an application {#uninstall}

A standard uninstall removes managed program files and integrations while retaining application data by default. A clean uninstall also processes the declared configuration, data, caches, logs and legacy leftovers. Read the displayed deletion summary before confirming.

**If the receipt was lost and rebuilt for removal, the file inventory is unknown: uninstall removes the whole recognized application folder, including files stored next to its executable. Back up any projects or other files there before confirming.** Declared external configuration/data folders still follow the chosen retention mode. Recovering this removal record needs no network and works when the local manifest is also missing. A lone system uninstall entry pointing to a vanished directory can be cleared as well.

```sh
cyinstall uninstall --app example.demo
cyinstall uninstall --app example.demo --clean --keep config,data
```

The second command requests a clean uninstall while retaining the `config` and `data` categories. Do not assume that arbitrary personal folders become safe deletion targets: the engine applies path guards and checks declared extra folders. Close running application processes when requested.

With a complete receipt, standard uninstall keeps files that setup did not install. If a folder remains, CyInstaller remembers it in `former-install.json` so a later trusted setup can reuse that recognized destination.

Uninstall reports failure if it cannot remove its active receipt or uninstall registration. Keep the reported error and log instead of assuming program-file removal completed the operation.

Shared installations request administrator rights when a maintenance operation needs to change protected files. `--no-elevate` makes such a command fail instead of opening an elevation prompt.
