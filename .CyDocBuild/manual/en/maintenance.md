---
id: maintenance
title: Repair, modify and uninstall
description: Maintain an installed application and control which data is retained.
section: Manual
parent: overview
order: 20
revision: 1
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
