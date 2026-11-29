---
id: maintenance
title: Repair, modify and uninstall
description: Maintain an installed application and control which data is retained.
section: Manual
parent: overview
order: 20
revision: 6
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

On the next relevant operation, CyInstaller attempts recovery of an interrupted transaction before reading installation state. Keep its state directory, journal and backups together. A failed rollback preserves its backups and `transaction.failed.json` for diagnosis instead of repeatedly replaying the failed recovery.

An unreadable `receipt.json` is set aside as `receipt.damaged.json`. For an already managed installed application, `repair --dir` can rebuild the receipt from `_cyinstall/app-install.json` and the saved manifest, then restore and inventory the payload. Until this finishes, `verify` reports incomplete state (`13`, with `receipt_rebuilt` in JSON), and modification requires repair first.

Reopening a known offline setup against that managed directory can also recover it: the same version repairs, a newer version updates, and an older version is refused. This does not import an arbitrary nonempty legacy folder. The folder of the application itself never blocks its setup: an uninstallation keeps the files it did not install (and any it could not delete) and remembers that folder, so the next setup installs there again and keeps those files; an installation whose receipt and manifest copy are both lost is installed over in the same way. When the whole folder is gone and only an older setup is at hand, its window opens on maintenance so that the stale registration can be uninstalled first. An application whose receipt is lost can still be uninstalled, from the system settings or with `cyinstall uninstall`: a record is rebuilt for that purpose and, because it lists no file, the whole application folder is removed (data folders follow the usual rules); an entry left alone in the system settings, pointing to a folder that is gone, is simply cleared. Run again without a window, the setup of the installed version repairs a damaged installation and answers `ALREADY_INSTALLED` only when nothing is wrong. Network access may still be needed to obtain repair files when no local package is supplied.

Portable copies use a different recovery procedure: re-extract a known portable archive while preserving the declared local user-data folders. Installed-mode `repair`, `modify` and uninstall are not the portable maintenance interface; see [portable updates](doc:updates#portable).

If an incomplete uninstall left an active receipt but the **entire application directory is gone**, a trusted same-version or newer setup opens the installation wizard again. It retains the recorded scope, compatible options, trust and data locations, proposes the real application name under the previous parent, and still allows another destination. It does not overwrite an occupied folder or relocate a surviving installation. This holds on Linux without a window too: a `.run` setup of another version installs the application again instead of trying to update a folder that is gone. When the folder is there but its manifest copy is lost, a newer setup that carries its package still updates, with its own manifest standing in for the lost copy.

If the directory survives but its local manifest is missing or invalid, a setup containing the exact manifest recorded by the receipt offers **Repair**. The engine verifies its recorded SHA-256 before restoring it transactionally. From the CLI, supply that exact file with `repair --manifest <file>`. A different manifest cannot replace the installed trust policy through this repair path.

When that exact manifest is unavailable, standard uninstall remains available from the setup and retains settings/data before a fresh installation. Uninstall reports a failure if it cannot clear its active receipt or uninstall registration; removing the program files alone is not reported as success.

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

```sh
cyinstall uninstall --app example.demo
cyinstall uninstall --app example.demo --clean --keep config,data
```

The second command requests a clean uninstall while retaining the `config` and `data` categories. Do not assume that arbitrary personal folders become safe deletion targets: the engine applies path guards and checks declared extra folders. Close running application processes when requested.

Shared installations request administrator rights when a maintenance operation needs to change protected files. `--no-elevate` makes such a command fail instead of opening an elevation prompt.
