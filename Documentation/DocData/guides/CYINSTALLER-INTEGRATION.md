# Implement CyInstaller and replace an existing update system

[English](CYINSTALLER-INTEGRATION.md) · [Français](CYINSTALLER-INTEGRATION.fr.md) · [HTML manual](../../Documentation.html#/en/app-adoption)

Developer guide for CyInstaller 0.1.1. Apply to one application at a time, from its manifest and integration to the first handoff and subsequent updates.

- [Application implementation](#app-adoption)
- [Replace an existing updater](#updater-migration)

<a id="app-adoption"></a>

## Implement CyInstaller in an application

Start with GitHub-only mode, as new Studio projects do, or choose [Ed25519 or a root authority](../../Documentation.html#/en/security/trust-modes). The release examples below need no key unless you choose signing. Installed, `.deb` and portable copies use the same update calls in all three modes. A GitHub-only application can [start signing later](../../Documentation.html#/en/security/start-signing); [Actions signing](../../Documentation.html#/en/publishing/signing-actions) remains optional.

<a id="app-adoption--architecture"></a>

### Target architecture

Use this guide for one application repository at a time. The resulting application delegates version discovery, downloads, integrity/signature verification, file replacement, engine delegation and rollback to CyInstaller. Its own code supplies the update button, notifications and a process adapter. For an application with an existing updater, also follow [the migration procedure](#updater-migration).

```mermaid
flowchart LR
  app["Application"]
  engine["CyInstaller engine"]
  release["GitHub Releases"]
  app -->|"Calls"| engine
  engine -->|"HTTPS"| release
```

| Responsibility | Owner after integration |
| --- | --- |
| Compare versions, select stable/beta and interpret importance | CyInstaller `check`. |
| Download/cache payloads and verify hashes and required signatures | CyInstaller `update --download-only` or its update window. |
| Wait for application exit, replace files, elevate and relaunch | CyInstaller `update --apply` or its update window. |
| Restore the previous version and track startup health | CyInstaller `rollback`, `startup` and `confirm`. |
| Save open documents, close normally and display application-specific notifications | The application. |

Keep one adapter/service in the application and route every update entry point through it: startup, menus, settings, tray, command-line switches and scheduled checks. A custom application window can display engine results; application code must not independently select or apply a release.

<a id="app-adoption--contract"></a>

### Establish the application contract

Record the application's permanent ID, publisher, current SemVer, target platforms, executable path, installed layout, configuration/data paths, prerequisites and existing installer. Preserve a previously established CyInstaller `app.id` and trusted signing key. A new application gets its own permanent ID; an engine version is independent of the application's version.

**Keep the application's real name.** Adopting CyInstaller does not add `-CyInstaller`, `-Installer` or `-Setup` to `app.name`, the default installation folder, shortcuts or Windows uninstall display name. MonApp installs into `MonApp`. Normal defaults are `{programs}/{app.name}` and `{programfiles}/{app.name}`; omit `install.default_dir` unless the product actually needs another location. Preserve existing application IDs and user-data paths. The engine remains under `_cyinstall/` and keeps its technical executable names. See [directory migration](#updater-migration--directory) when the normal target is occupied or an earlier package used an incorrect suffix.

These locations are proposed defaults. Set `install.allow_custom_dir: true` to preserve directory choice in Windows and Linux `.run` installers, including another writable parent directory allowed by the selected scope. The native `.deb` retains its [package-controlled location](../../Documentation.html#/en/install/debian).

Choose the repository named by `source.github` as the **application release repository**. It holds `update.json`, its signature when signing is enabled, payloads and platform engine assets. It can differ from the source-code repository when release files are published separately.

The current runtime makes unauthenticated GitHub release requests. Online application updates therefore require release assets readable without a GitHub login. It has no supported manifest field for a user's GitHub token. Keep private credentials out of the application and payload. A private source repository can produce an offline setup or publish to a separately accessible distribution repository through a publisher-controlled process. The supplied reusable workflow publishes to its caller repository; it does not automatically redirect publication to `source.github`.

<a id="app-adoption--manifest"></a>

### Prepare the manifest and build output

Copy `.cyinstaller/` and `CHANGELOG.md` from `templates/` into the application repository. Adapt `app`, `source.github`, platform executable names, supported scopes, options and required runtimes. Remove example hooks or prerequisite entries that the application does not use. See [manifest fields](../../Documentation.html#/en/manifest-fields).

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

<a id="app-adoption--release"></a>

### Generate packages and optionally sign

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

<a id="app-adoption--lifecycle"></a>

### Connect the application lifecycle

Implement the adapter around an explicit installation root and argument arrays. Resolve `_cyinstall/cyinstall` and `_cyinstall/cyinstall-ui` there, with `.exe` on Windows. Use this installed engine instead of a global executable from `PATH`.

1. On a managed startup, call `startup` when startup confirmation is enabled. Code `103` requests the rollback window; close cleanly after starting that handoff.
2. After the application and its data have initialized successfully, call `confirm`.
3. Run `--json check --auto` on a worker for automatic checks. For an explicit **Check for updates** action, omit `--auto` so the configured interval does not suppress the user's request.
4. Interpret `0`, `100` and `102` in context. Parse the final `type: "result"` event and retain error details. Failed checks do not mean “up to date”.
5. Prefer the CyInstaller update window for the user's decision. Alternatively use `--download-only`, then delegate applying to a detached `--apply --wait-pid` process after the user agrees and work is saved.

Do not block the UI thread with a subprocess or run several checks/apply operations simultaneously. A production installation missing its engine or registration needs repair or the setup handoff described in [migration](#updater-migration--bootstrap). A development build can explicitly disable automatic updates.

<a id="app-adoption--window"></a>

### Use the CyInstaller update window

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

Handle a `false` return in the caller. The helper is Windows-specific and discovers `_cyinstall/` beside the main executable. For nested executable layouts or Linux, use an explicit process adapter. See [language integration examples](../../Documentation.html#/en/integration).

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

For cancellation from the application, use the [process cancellation contract](../../Documentation.html#/en/integration/cancel): the Windows C++ client supports `cancel(pid)` and an optional PID output from `run`; Linux uses SIGINT/SIGTERM. Wait for the final result instead of forcibly deleting/killing the updater. Preserve the application's save/close prompts throughout the handoff.

<a id="app-adoption--linux-packages"></a>

### Integrate Linux .run and .deb installations

Use the same local-engine process adapter for both installed formats. A `.run` installation updates its CyInstaller payload; a generated `.deb` records its package identity and updates by installing the verified GitHub `.deb` through APT. The application still calls `check`, `update`, `startup` and `confirm` through its own `_cyinstall/` engine. The `.deb` needs administrator rights only for package changes; checks/downloads use the user's cache. No publisher APT repository is needed.

For `.deb`, retain the application's normal per-user XDG storage. Its package-owned `app-install.json` identifies the machine installation and package; its `paths`/`options` objects do not supply per-user data directories. The native package contains all components and does not run the CyInstaller installation wizard's hooks, migration actions or option pages. Configure native dependencies and optional APT integration in [Linux publishing](../../Documentation.html#/en/publishing/linux-packages); keep the installed package format stable across updates.

<a id="app-adoption--portable"></a>

### Support autonomous portable copies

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

Enable each portable target in Studio or the manifest, optionally provide a separate portable-ready build, then publish the complete release set described in [portable publishing](../../Documentation.html#/en/publishing/portable). Test two extracted copies alongside an installed version, move a copy, update it from its own engine, verify user data, and exercise rollback after a second move. None of these operations should modify the installed version or the other portable copy.

Use `release --portable-app-dir` when the portable-ready build differs from the installed build. Publish `*-portable.zip`, `*-portable-payload.zip`, the engine archive, application manifest, `update.json`, its signature when required, and the other generated release assets together. Portable copies select `portable_payload`; normal installations keep selecting `payload`. Preserve the existing application ID and signing trust chain for both modes.

For acceptance, invoke the application's actual update menu/button, choose **Later**, then reopen it and accept an update between two test versions using the chosen verification policy. Verify normal closure, a new application process/version, `--cy-updated-from`, healthy-startup confirmation when enabled, and the same document and settings after relaunch. A standalone updater test alone does not establish that the application invokes it correctly. The optional Linux driver `tests/e2e_linux/cymd_portable.py` exercises this route with a real portable-ready CyMD build; its requirements are documented in `tests/e2e_linux/REAL_APP.md`.

<a id="app-adoption--ci"></a>

### Prepare CI and distribution

Adapt the application workflow only after a usable engine release and reusable-workflow reference exist. `templates/.github/workflows/release.yml` contains an example `@v1` reference and an engine version; verify that both corresponding references/assets exist before enabling it. A source version in CMake does not create a GitHub release or a `v1` tag.

For a private engine repository, distinguish access to the reusable workflow from access to release downloads. GitHub's automatic token is scoped to the caller repository. The supplied `package.yml` currently downloads the engine using that token and exposes no separate engine-read secret. Use local packaging with an already obtained engine, or adapt the publisher's automation with a narrowly scoped engine-read credential before relying on cross-repository private downloads. Keep such a credential confined to the engine-download step; publishing the application should continue to use the application's own token.

The runtime still needs anonymously readable **application** release assets for online updates. Do not put a publisher's download credential in the installed application. Review [GitHub's token scope](https://docs.github.com/en/actions/concepts/security/github_token) and [private workflow sharing rules](https://docs.github.com/en/actions/how-tos/reuse-automations/share-across-private-repositories) when configuring the publisher's repositories.

<a id="app-adoption--acceptance"></a>

### Completion criteria

Deliver the application adapter, adapted manifest, release configuration, startup/close handling and user-facing update entry points together. Demonstrate an installation of application `1.0.0`, an engine-managed update to `1.1.0`, a restart with `--cy-updated-from`, and rollback where available. Test the application's actual data and packaging layout. Use [the migration checklist](#updater-migration--acceptance) before retiring an existing updater.

---

<a id="updater-migration"></a>

## Replace an existing updater with CyInstaller

<a id="updater-migration--scope"></a>

### Define the changeover

The migration is complete when all supported update paths of the new application go through CyInstaller: automatic checks, the update menu, notifications, downloads, applying, relaunch and rollback. Keep application-specific UI as needed, backed by the installed engine. Perform the [application implementation steps](#app-adoption) alongside this procedure.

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

<a id="updater-migration--bootstrap"></a>

### Distinguish the first handoff from normal updates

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

For portable distributions, `cyinstall release` creates the initial `*-portable.zip` with its engine, marker, verification policy and relative receipt already present, without system registration. Use that generated archive as the first handoff for an old portable application. Preserve the existing application ID/signing trust where applicable, map its old data directories explicitly, then connect the application to the local engine as described in [portable integration](#app-adoption--portable). Subsequent updates use the verified portable payload. The setup/destination/legacy-cleanup procedures below concern installed applications; portable updates do not run those system-integration actions.

The old installed application cannot read the new update protocol before it has been upgraded. There are two practical handoffs:

1. Distribute the first CyInstaller offline setup through the application's established trusted download/support channel and ask existing users to run it.
2. If maintaining the old update channel, publish one final transition release that offers or launches that CyInstaller setup. Its only migration role is handing over to the verified setup after the user saves work and closes the old application. It must not independently apply the new application payload.

For an automatic transition, verify the setup through the established trusted publisher mechanism before running it. A hash downloaded alongside an untrusted binary is not publisher authentication. If the old system cannot establish that trust, use the manual setup handoff. The new application has one CyInstaller adapter and no automatic fallback to the previous updater. Retain the old feed only as needed to reach old clients during the announced transition period.

<a id="updater-migration--directory"></a>

### Choose a valid installation directory

If a previous uninstall left a receipt but the whole registered application folder is absent, the setup supports [reinstallation from its own package](../../Documentation.html#/en/maintenance/recovery), preserving scope, trust, options and data locations. The proposed folder uses the real application name under the previous parent. This recovery does not rename a surviving installation or require manually deleting its receipt/registry.

An already managed installation whose receipt was lost/damaged has a recovery path: a known same-version setup repairs it, and a newer one updates it using its `_cyinstall/` metadata. This exception does not make an arbitrary occupied legacy directory a valid first-install destination. See [receipt recovery](../../Documentation.html#/en/maintenance/recovery).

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

For scripted rollouts over an existing application, a newer offline setup may be rerun with `--silent`: it updates in the recorded folder and retains scope/options. The first-installation `--dir`, `--options` and `--set` switches do not relocate or reconfigure that installation. See the [silent setup matrix](../../Documentation.html#/en/install/silent). If choosing removal with a lost receipt, back up files kept inside the program folder: reconstructed-inventory uninstall can remove that whole folder.

<a id="updater-migration--data"></a>

### Preserve configuration and data

First close the old application, updater and any background writer. The fresh install path does not automatically discover and stop arbitrary legacy services. Take a backup outside both old and new installation roots and verify how it can be restored.

Prefer keeping the existing configuration/data locations by declaring their exact paths in the new manifest when the format remains compatible. This avoids moving personal data unnecessarily. Preserve user projects in their own locations; they are not application program files.

If paths must change, use a controlled migration with a documented conflict policy. Convert old settings explicitly; do not import arbitrary old updater state, cached executables, download URLs or signing credentials as trusted CyInstaller metadata. After a managed installation exists, transfer appropriate user choices with `config`, using the command's documented options. Keep `app.id` and the new installation's publisher key intact.

<a id="updater-migration--legacy"></a>

### Configure legacy actions carefully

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

<a id="updater-migration--replace"></a>

### Replace the code and packaging

Introduce the CyInstaller adapter, then connect the existing update controls to it. Remove the old automatic scheduler from the new application's initialization. Remove updater-only packages, helpers, service/task registrations and payload-application scripts after checking that they serve no unrelated feature. Stop/unregister installed legacy background components through the appropriate application-specific migration step.

Keep unrelated networking, download tools, application health checks and document-recovery features. Translate old user preferences only where their meaning matches the new settings. A failed CyInstaller check should produce a recoverable error, with retry/manual setup options; it must not trigger the former updater.

Update the release pipeline so **every** future application release contains the complete CyInstaller asset set, signed when required by its policy. Remove the old updater's packaging step when it is no longer needed for remaining transition clients. Align the program's displayed version, changelog, tag and `update.json` application version.

Publish a first managed application release and a second higher version to prove the complete path. Do not set an old, pre-CyInstaller update document as `--previous` unless it is a valid compatible CyInstaller update manifest for the same ID/trust chain. Read [release production](#app-adoption--release) and [distribution prerequisites](#app-adoption--ci).

<a id="updater-migration--acceptance"></a>

### Verify before switching users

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
