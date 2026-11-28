---
id: platforms
title: Platforms and current limits
description: Match the engine to its operating system and understand current integration boundaries.
section: Manual
parent: overview
order: 40
revision: 3
previous: overview
next: install
---

## Platform coverage {#coverage}

| Target | Current implementation |
| --- | --- |
| Windows x64 | CLI, CyUI/DirectX 11 wizard, executable setups, native system integrations. |
| Linux x64 | CLI, CyUI/SDL3 wizard, selectable `.run`/`.deb` installers, XDG integrations and package-manager prerequisites. Native `.deb` lifecycle uses APT/dpkg. |
| Linux arm64 | Architecture-specific engine builds and release workflow, using the same Linux features. |
| Windows arm64 / x86 | A manifest or prerequisite architecture does not establish a supplied engine build; the engine release workflow currently builds Windows x64. |
| macOS | No native platform implementation or release workflow. |

Linux portable release builds target glibc 2.28 or newer and still need the appropriate system libraries, including libcurl for HTTPS and desktop libraries when using the UI. This does not imply compatibility with musl-only systems or every desktop configuration.

## Default paths {#paths}

| Use | Windows user scope | Linux user scope |
| --- | --- | --- |
| Programs | `%LOCALAPPDATA%/Programs` | `~/.local/opt` |
| Settings | `%APPDATA%` | `$XDG_CONFIG_HOME` or `~/.config` |
| Data | `%LOCALAPPDATA%` | `$XDG_DATA_HOME` or `~/.local/share` |
| Cache | Application path under local data | `$XDG_CACHE_HOME` or `~/.cache` |
| Logs/state | Application path under local data | `$XDG_STATE_HOME` or `~/.local/state` |

The manifest appends the application's publisher/name to application-owned data paths. On Linux, shared application installations use `/opt` by default and shared state uses `/var/lib/cyinstaller`. Windows machine installations use Program Files and ProgramData. Personal preferences for shared installations remain per-user.

## Boundaries to plan for {#limits}

- The supplied C++ client header uses Windows APIs. Linux hosts should call the CLI/UI as processes.
- Only one previous installed version is kept for rollback.
- Linux package names depend on the distribution repositories; the catalog cannot add a repository that does not exist on the host.
- There is no independent engine auto-updater: application releases carry their engine and can delegate when a newer protocol is required.
- The supplied GitHub workflows require a published engine workflow/release and an adapted application repository before they can publish an application.
- Broader desktop, clean-machine runtime and real-application deployment coverage remains part of development; source support is not a promise that every environment has been validated.

Consult the project's current version notes and [source repository](https://github.com/MrMybal/CyInstaller). When asking the maintainer for help, report the operation, platform, engine version, exit code and relevant log.
