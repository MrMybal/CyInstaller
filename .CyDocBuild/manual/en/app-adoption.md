---
id: app-adoption
title: Implement CyInstaller in an application
description: Establish one update provider, package the application and connect its update controls to CyInstaller.
section: Developers
parent: quickstart
order: 105
revision: 12
previous: quickstart
next: updater-migration
---

Start with GitHub-only mode, as new Studio projects do, or choose [Ed25519 or a root authority](doc:security#trust-modes). The release examples below need no key unless you choose signing. Installed, `.deb` and portable copies use the same update calls in all three modes. A GitHub-only application can [start signing later](doc:security#start-signing); [Actions signing](doc:publishing#signing-actions) remains optional.

## Target architecture {#architecture}

Use this guide for one application repository at a time. The resulting application delegates version discovery, downloads, integrity/signature verification, file replacement, engine delegation and rollback to CyInstaller. Its own code supplies the update button, notifications and a process adapter. For an application with an existing updater, also follow [the migration procedure](doc:updater-migration).

```diagram
{"type": "flow", "title": "One update provider", "nodes": [{"id": "app", "label": "Application", "x": 0, "y": 0}, {"id": "engine", "label": "CyInstaller engine", "x": 360, "y": 0}, {"id": "release", "label": "GitHub Releases", "x": 720, "y": 0}], "edges": [{"from": "app", "to": "engine", "label": "Calls"}, {"from": "engine", "to": "release", "label": "HTTPS"}], "description": "The application delegates update operations to its installed engine, which verifies distribution releases under the application’s configured policy."}
```

| Responsibility | Owner after integration |
| --- | --- |
| Compare versions, select stable/beta and interpret importance | CyInstaller `check`. |
| Download/cache payloads and verify hashes and required signatures | CyInstaller `update --download-only` or its update window. |
| Wait for application exit, replace files, elevate and relaunch | CyInstaller `update --apply` or its update window. |
| Restore the previous version and track startup health | CyInstaller `rollback`, `startup` and `confirm`. |
| Save open documents, close normally and display application-specific notifications | The application. |

Keep one adapter/service in the application and route every update entry point through it: startup, menus, settings, tray, command-line switches and scheduled checks. A custom application window can display engine results; application code must not independently select or apply a release.

## Establish the application contract {#contract}

Record the application's permanent ID, publisher, current SemVer, target platforms, executable path, installed layout, configuration/data paths, prerequisites and existing installer. Preserve a previously established CyInstaller `app.id` and trusted signing key. A new application gets its own permanent ID; an engine version is independent of the application's version.

**Keep the application's real name.** Adopting CyInstaller does not add `-CyInstaller`, `-Installer` or `-Setup` to `app.name`, the default installation folder, shortcuts or Windows uninstall display name. MonApp installs into `MonApp`. Normal defaults are `{programs}/{app.name}` and `{programfiles}/{app.name}`; omit `install.default_dir` unless the product actually needs another location. Preserve existing application IDs and user-data paths. The engine remains under `_cyinstall/` and keeps its technical executable names. See [directory migration](doc:updater-migration#directory) when the normal target is occupied or an earlier package used an incorrect suffix.

These locations are proposed defaults. Set `install.allow_custom_dir: true` to preserve directory choice in Windows and Linux `.run` installers, including another writable parent directory allowed by the selected scope. The native `.deb` retains its [package-controlled location](doc:install#debian).

Choose the repository named by `source.github` as the **application release repository**. It holds `update.json`, its signature when signing is enabled, payloads and platform engine assets. It can differ from the source-code repository when release files are published separately.

The current runtime makes unauthenticated GitHub release requests. Online application updates therefore require release assets readable without a GitHub login. It has no supported manifest field for a user's GitHub token. Keep private credentials out of the application and payload. A private source repository can produce an offline setup or publish to a separately accessible distribution repository through a publisher-controlled process. The supplied reusable workflow publishes to its caller repository; it does not automatically redirect publication to `source.github`.

## Prepare the manifest and build output {#manifest}

Copy `.cyinstaller/` and `CHANGELOG.md` from `templates/` into the application repository. Adapt `app`, `source.github`, platform executable names, supported scopes, options and required runtimes. Remove example hooks or prerequisite entries that the application does not use. See [manifest fields](doc:manifest-fields).

Preserve the application's actual data directories through `paths.config` and `paths.data`. Keep user documents outside the managed payload. Declare only real mutable application files in `files.mutable`; marking the whole program mutable would prevent expected repairs and replacements.

The built payload directory contains the complete runnable application, including the adapter code, dependencies, documentation and assets. It must not contain a manually fabricated `_cyinstall/` folder. `release` and the installer supply and register that folder.

```text
Application repository/           Installed application/
  .cyinstaller/                    MonApp.exe
    cyinstaller.json               resources/
  CHANGELOG.md                     _cyinstall/
  dist/win-x64/                      cyinstall.exe
    MonApp.exe                       cyinstall-ui.exe
    resources/                       cyinstaller.json
                                     app-install.json
```

This is a Windows layout example. Linux uses executable names without `.exe`. The engine folder belongs to the installation root. If the application executable is nested under `bin/`, resolve the configured installation root explicitly rather than assuming its executable directory is that root.

## Generate packages and optionally sign {#release}

Use a trusted built CyInstaller CLI and keep its matching UI beside it. For GitHub-only mode, replace the template's entire `signing` object with `{"mode":"github"}` and skip key generation. New Studio projects already use this mode; importing an existing manifest preserves its policy.

**Optional Ed25519 alternative:** generate the private key outside the repository:

```sh
cyinstall keygen --out ../monapp-signing-keys
```

For Ed25519, set `signing.mode` to `ed25519`, copy the public value from `publisher.pub` into `signing.publisher_key` and retain `publisher.key` privately. Add `--key ../monapp-signing-keys/publisher.key` to both release commands below. In either mode, validate the manifest:

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
```

Create the application version's changelog section, then generate an initial release:

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

For the next release, keep the application ID and signing trust and supply the previous update manifest:

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --previous out/v1.0.0/update.json
```

These are application versions. Use the matching Linux engine and application directory to generate Linux releases. Publish the complete generated asset set, including `.sig` when enabled, to the repository declared by the manifest. First try the offline setup; an online setup requires an accessible release compatible with its embedded verification policy.

A generated setup carries the engine used to build it. To include an engine fix, use a freshly built CLI and its matching UI for each target OS, then regenerate the affected setups and coherent update metadata/checksums. Reuse unchanged application binaries. Updating this repository or its guides does not replace engines already embedded in another application’s published installers; verify the published engine build, not only its version label.

## Connect the application lifecycle {#lifecycle}

Implement the adapter around an explicit installation root and argument arrays. Resolve `_cyinstall/cyinstall` and `_cyinstall/cyinstall-ui` there, with `.exe` on Windows. Use this installed engine instead of a global executable from `PATH`.

1. On a managed startup, call `startup` when startup confirmation is enabled. Code `103` requests the rollback window; close cleanly after starting that handoff.
2. After the application and its data have initialized successfully, call `confirm`.
3. Run `--json check --auto` on a worker for automatic checks. For an explicit **Check for updates** action, omit `--auto` so the configured interval does not suppress the user's request.
4. Interpret `0`, `100` and `102` in context. Parse the final `type: "result"` event and retain error details. Failed checks do not mean “up to date”.
5. Prefer the CyInstaller update window for the user's decision. Alternatively use `--download-only`, then delegate applying to a detached `--apply --wait-pid` process after the user agrees and work is saved.

Do not block the UI thread with a subprocess or run several checks/apply operations simultaneously. A production installation missing its engine or registration needs repair or the setup handoff described in [migration](doc:updater-migration#bootstrap). A development build can explicitly disable automatic updates.

## Use the CyInstaller update window {#window}

From the application, start the matching installed UI with its real process ID:

```text
cyinstall-ui update ui --wait-pid PID --relaunch
```

The window handles checking, notes, downloading and applying. The application can continue while the user chooses **Later**. Merely opening the window is not an instruction to exit. When an update is accepted, handle the engine's normal close request and save work; if the application cannot close, report that state rather than forcing data loss.

For the Windows C++17 helper, with the main executable at the installation root:

```cpp
#include "cyinstall_client.hpp"

bool open_update_window() {
    return cyinstall::installed() && cyinstall::show_update_window();
}
```

Handle a `false` return in the caller. The helper is Windows-specific and discovers `_cyinstall/` beside the main executable. For nested executable layouts or Linux, use an explicit process adapter. See [language integration examples](doc:integration).

A Python process handoff can use the same contract:

```python
import os
import subprocess
from pathlib import Path

def open_update_window(installation_root):
    name = "cyinstall-ui.exe" if os.name == "nt" else "cyinstall-ui"
    ui = Path(installation_root).resolve() / "_cyinstall" / name
    if not ui.is_file():
        raise FileNotFoundError("CyInstaller setup or repair is required")
    flags = (subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP) if os.name == "nt" else 0
    return subprocess.Popen(
        [str(ui), "update", "ui", "--wait-pid", str(os.getpid()), "--relaunch"],
        cwd=str(ui.parent), start_new_session=os.name != "nt", creationflags=flags,
    )
```

The returned process handle means the window was started, not that an update was installed. C#, Java, Electron and other hosts use their process API with the same executable path and arguments; use the packaged application's real root rather than its interpreter or working directory.

The window downloads and verifies the application payload, manifest and release engine before asking the application to close. Once preparation returns `102`, the same copy can apply that cached set offline, subject to any external prerequisites/hooks. With `--relaunch`, an apply that fails or becomes unnecessary also attempts to restart the version still installed; a reopened application does not turn the operation's error into success.

For cancellation from the application, use the [process cancellation contract](doc:integration#cancel): the Windows C++ client supports `cancel(pid)` and an optional PID output from `run`; Linux uses SIGINT/SIGTERM. Wait for the final result instead of forcibly deleting/killing the updater. Preserve the application's save/close prompts throughout the handoff.

## Integrate Linux .run and .deb installations {#linux-packages}

Use the same local-engine process adapter for both installed formats. A `.run` installation updates its CyInstaller payload; a generated `.deb` records its package identity and updates by installing the verified GitHub `.deb` through APT. The application still calls `check`, `update`, `startup` and `confirm` through its own `_cyinstall/` engine. The `.deb` needs administrator rights only for package changes; checks/downloads use the user's cache. No publisher APT repository is needed.

For `.deb`, retain the application's normal per-user XDG storage. Its package-owned `app-install.json` identifies the machine installation and package; its `paths`/`options` objects do not supply per-user data directories. The native package contains all components and does not run the CyInstaller installation wizard's hooks, migration actions or option pages. Configure native dependencies and optional APT integration in [Linux publishing](doc:publishing#linux-packages); keep the installed package format stable across updates.

## Support autonomous portable copies {#portable}

For a portable distribution, keep the same process adapter pointing to the engine in **that copy's** `_cyinstall/` folder. Local `check`, `startup`, `confirm` and `cyinstall-ui update ui --wait-pid <PID> --relaunch` calls autodetect the portable receipt. Do not resolve a global installation by application ID or start Studio to perform an update. A user can also launch the bundled `CyInstallerUpdate` directly (`.exe` on Windows).

If the application reads engine metadata, distinguish the two layouts: a managed portable copy has `_cyinstall/portable.json` with `portable_format: 1` and the matching `app_id`, plus `_cyinstall/app-install.json` with `portable: true` and `install_dir: "."`. Resolve that relative directory and its `paths` against the actual portable root, never the working directory. Ordinary installed copies retain their absolute installation path. Do not reject a valid managed portable copy merely because a framework identifies it as portable; validate the marker, application identity, local engine and path boundaries. These files are produced by CyInstaller; do not manufacture a receipt in the application.

Adapt your application's own storage to the directories declared under `portable` (defaults: `UserData/config`, `data`, `cache`, `logs`), relative to its actual application root. Store additional user directories in `portable.preserve`. CyInstaller protects these directories during update/rollback; it cannot redirect arbitrary application writes from AppData or the home directory. Config/data paths must stay stable. Ship any required runtime as portable files because portable operations do not install prerequisites or run hooks/system integrations.

Reuse the application's existing portable data directories when present. For Electron, set `userData`, `sessionData` and `logs` to the declared local configuration/cache/log directories **before** creating sessions or windows. Read the portable layout before constructing the update adapter. Other frameworks must likewise configure their storage before initialization. Reject paths escaping the portable root, including through symbolic links. Keep an explicit data-migration procedure if an old portable layout must change; do not silently move or erase existing user data.

Merge this fragment into the application manifest, enabling only its declared, supported platforms and replacing the directories with the application's actual portable layout:

```json
{
  "portable": {
    "windows": true,
    "linux": true,
    "config": "UserData/config",
    "data": "UserData/data",
    "cache": "UserData/cache",
    "logs": "UserData/logs",
    "preserve": ["profiles"]
  }
}
```

Enable each portable target in Studio or the manifest, optionally provide a separate portable-ready build, then publish the complete release set described in [portable publishing](doc:publishing#portable). Test two extracted copies alongside an installed version, move a copy, update it from its own engine, verify user data, and exercise rollback after a second move. None of these operations should modify the installed version or the other portable copy.

Use `release --portable-app-dir` when the portable-ready build differs from the installed build. Publish `*-portable.zip`, `*-portable-payload.zip`, the engine archive, application manifest, `update.json`, its signature when required, and the other generated release assets together. Portable copies select `portable_payload`; normal installations keep selecting `payload`. Preserve the existing application ID and signing trust chain for both modes.

For acceptance, invoke the application's actual update menu/button, choose **Later**, then reopen it and accept an update between two test versions using the chosen verification policy. Verify normal closure, a new application process/version, `--cy-updated-from`, healthy-startup confirmation when enabled, and the same document and settings after relaunch. A standalone updater test alone does not establish that the application invokes it correctly. The optional Linux driver `tests/e2e_linux/cymd_portable.py` exercises this route with a real portable-ready CyMD build; its requirements are documented in `tests/e2e_linux/REAL_APP.md`.

## Prepare CI and distribution {#ci}

Adapt the application workflow only after a usable engine release and reusable-workflow reference exist. `templates/.github/workflows/release.yml` contains an example `@v1` reference and an engine version; verify that both corresponding references/assets exist before enabling it. A source version in CMake does not create a GitHub release or a `v1` tag.

For a private engine repository, distinguish access to the reusable workflow from access to release downloads. GitHub's automatic token is scoped to the caller repository. The supplied `package.yml` currently downloads the engine using that token and exposes no separate engine-read secret. Use local packaging with an already obtained engine, or adapt the publisher's automation with a narrowly scoped engine-read credential before relying on cross-repository private downloads. Keep such a credential confined to the engine-download step; publishing the application should continue to use the application's own token.

The runtime still needs anonymously readable **application** release assets for online updates. Do not put a publisher's download credential in the installed application. Review [GitHub's token scope](https://docs.github.com/en/actions/concepts/security/github_token) and [private workflow sharing rules](https://docs.github.com/en/actions/how-tos/reuse-automations/share-across-private-repositories) when configuring the publisher's repositories.

## Completion criteria {#acceptance}

Deliver the application adapter, adapted manifest, release configuration, startup/close handling and user-facing update entry points together. Demonstrate an installation of application `1.0.0`, an engine-managed update to `1.1.0`, a restart with `--cy-updated-from`, and rollback where available. Test the application's actual data and packaging layout. Use [the migration checklist](doc:updater-migration#acceptance) before retiring an existing updater.
