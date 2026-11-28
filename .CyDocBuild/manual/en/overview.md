---
id: overview
title: CyInstaller
description: Install, maintain and update applications with one shared engine.
section: Manual
order: 0
revision: 6
previous:
next: install
---

## One engine for your applications {#start}

CyInstaller 0.1.0 is an installation and update engine for developers distributing applications through GitHub releases. An application manifest describes files, settings, components, prerequisites and system integration. The engine applies that manifest through a command line or a graphical wizard.

The implementation targets Windows x64 and Linux x64/arm64. Windows uses CyUI with DirectX 11; Linux uses CyUI with SDL3. The project is in development. macOS is not implemented. See [platforms and current limits](doc:platforms).

## Choose your task {#tasks}

| You want to… | Start here |
| --- | --- |
| Install an application from its setup | [Installation wizard](doc:install) |
| Repair, change or remove an installed application | [Maintenance](doc:maintenance) |
| Accept an update or restore the previous version | [Updates](doc:updates) |
| Package your application for the first time | [Developer quickstart](doc:quickstart) |
| Integrate CyInstaller into an application | [Complete implementation guide](doc:app-adoption) |
| Replace an application's existing updater | [Migration and first setup handoff](doc:updater-migration) |
| Generate release files with optional signing and automate publication | [Release workflow](doc:publishing) |
| Check for updates from your own application | [Application integration](doc:integration) |
| Look up a command or manifest field | [CLI](doc:cli), [manifest](doc:manifest), [JSON protocol](doc:protocol) |


**First steps for application users:** [install](doc:install) → [maintain](doc:maintenance) → [update](doc:updates).

**First steps for developers:** [build a first local release](doc:quickstart) → [connect the application](doc:app-adoption) → [replace its old updater if needed](doc:updater-migration) → [prepare distribution](doc:publishing). The reference pages answer individual field and command questions; they are not prerequisites for the first tutorial.

## How it fits together {#flow}

```diagram
{"type": "flow", "title": "From application build to installed application", "nodes": [{"id": "build", "label": "Built application + manifest", "x": 0, "y": 0}, {"id": "release", "label": "Release + setup", "x": 360, "y": 0}, {"id": "install", "label": "Installed application", "x": 720, "y": 0}], "edges": [{"from": "build", "to": "release", "label": "Package"}, {"from": "release", "to": "install", "label": "Install"}], "description": "The publisher prepares a release with the chosen verification policy; the setup installs the application and its own maintenance engine."}
```

Every installed application has its own `_cyinstall/` engine copy. The application can call that copy from any language; it does not need to link the installation engine. The [trust policy](doc:security#trust-modes) selects GitHub-only mode, Ed25519 or a root authority; verification is built into the engine. Downloaded assets remain SHA-256 checked.

## Terms used in this manual {#terms}

| Term | Meaning |
| --- | --- |
| Manifest | `cyinstaller.json`, the description of an application. |
| Payload | The ZIP containing the application's files for one platform. |
| Setup | An offline or online installer, `.exe` on Windows or `.run` on Linux. |
| Receipt | `receipt.json`, the record of installed files, settings and integrations. |
| Scope | `user` for one account, or `machine` for a shared installation. |
| Clean uninstall | Removal that can also include application settings, data and declared leftovers. |

The software is distributed under the [MIT license](doc:licenses). Third-party components retain their own notices.

## Find your way around the manual {#reading}

Use the topic tree for a task and its subpages, the page contents for an exact section, and Previous/Next for the suggested reading path. The user and developer paths have separate endpoints.

Search from the header, or press **Ctrl+K** to open search. Filter by code language or content type when useful; clear filters to broaden the results. A result can lead directly to the matching section. Commands keep their literal spelling in both editions. Switch English/Français to read the same page and section in the other edition.

Use **Enlarge diagram** to inspect a diagram in the reader window; its text alternative lists the elements and connections. Close it or press Escape to return. The screenshot viewer also enlarges images without leaving the manual. **My space** holds your bookmarks and notes on this browser/device; it is not an account synchronization service.
