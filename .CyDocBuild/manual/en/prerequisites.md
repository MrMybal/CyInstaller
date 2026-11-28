---
id: prerequisites
title: Prerequisites and runtimes
description: Detect required software, select trusted sources and handle elevated installation.
section: Developers
parent: quickstart
order: 120
revision: 2
previous: quickstart
next: manifest
---

## Use the catalog {#catalog}

Windows .NET runtime, desktop-runtime and ASP.NET runtime definitions inspect both registry views while retaining the requested architecture and major-version checks. Interactive prerequisite installers remain visible when the chosen installation mode requires user interaction.

Reference an embedded catalog entry from `prerequisites`, for example `{"id":"vcredist-2015-2022","arch":"x64","min_version":"14.40"}`. Give a localized `reason` when readers need to understand why it is required. Catalog definitions are selected for the current operating system.

| Platform | Catalog IDs |
| --- | --- |
| Windows | `vcredist-2015-2022`, `dotnet-runtime`, `dotnet-desktop-runtime`, `aspnetcore-runtime`, `webview2`, `git`, `python`, `directx-june2010` |
| Linux | `git`, `python`, `dotnet-runtime`, `aspnetcore-runtime`, `gtk3`, `webkit2gtk-4.1`, `fuse2`, `vulkan-loader` |

The catalog ships with the engine version. Availability of a particular Linux package depends on the configured distribution repositories. A newer .NET major version does not necessarily satisfy an application requiring an older major version.

```sh
cyinstall prereq check --manifest .cyinstaller/cyinstaller.json
cyinstall prereq install --manifest .cyinstaller/cyinstaller.json
```

## Supply a local definition {#definition}

An entry's `definition` can supply detection, download and installation rules without adding it to the global catalog. Detection rules are tried in order; supported types include `registry`, `registry_names`, `file`, `command`, `uninstall_entry` and Linux `package` detection. Status is `present`, `missing` or `too_old`.

Download sources include a fixed `url`, `url_by_arch`, `github_release` and `dotnet_release_metadata`. Before executing a downloaded installer, provide verification: a pinned `sha256`, source-provided SHA-256/SHA-512 or an accepted Authenticode publisher on Windows. A publisher can be a list of accepted names. Declared methods that are applicable must pass; a missing source digest needs another successful method.

`install` supplies silent arguments, timeout, administrator requirements and success/restart codes. An explicit fallback can offer winget or a manual download page. External prerequisite programs are not uninstalled when the application is removed.

## Linux packages {#linux}

Use `source.type: "system_package"` with package mappings for `apt`, `dnf`, `zypper` or `pacman`. A package string such as `libgtk-3-0t64|libgtk-3-0` declares alternatives. The package manager validates its signed repositories; this source does not use the downloaded-installer verification block. The engine detects the available manager and runs installation with the required rights. apt can refresh its indexes and retry once.

## Approval and restart {#restart}

The wizard lists missing prerequisites before installation. Console automation can permit them with `--install-prereqs`, and optional prerequisites with `--install-optional-prereqs`. A required restart can stop the operation with code `101`. With `reboot_before_continue`, the engine records a one-time continuation for the next sign-in, keeping the selected answers.

Keep installers, arguments and fallback sources under publisher control. See [security](doc:security) and the full [manifest fields](doc:manifest-fields).
