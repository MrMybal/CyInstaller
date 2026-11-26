---
id: overview
title: CyInstaller
description: Install, maintain and update applications with one shared engine.
section: Manual
order: 0
revision: 1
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
| Generate signed release files and automate publication | [Release workflow](doc:publishing) |
| Check for updates from your own application | [Application integration](doc:integration) |
| Look up a command or manifest field | [CLI](doc:cli), [manifest](doc:manifest), [JSON protocol](doc:protocol) |

## How it fits together {#flow}

```diagram
{"type":"flow","title":"From application build to installed application","nodes":[{"id":"build","label":"Built application + manifest","x":0,"y":0},{"id":"release","label":"Signed release + setup","x":280,"y":0},{"id":"install","label":"Installed application","x":560,"y":0}],"edges":[{"from":"build","to":"release","label":"cyinstall release"},{"from":"release","to":"install","label":"Wizard or CLI"}]}
```

Every installed application has its own `_cyinstall/` engine copy. The application can call that copy from any language; it does not need to link the installation engine. Update manifests are signed with Ed25519 and downloaded assets are checked against their SHA-256 digests.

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
