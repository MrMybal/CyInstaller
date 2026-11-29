---
id: troubleshooting
title: Troubleshooting
description: Resolve common installation, update, signature and prerequisite errors.
section: Manual
parent: overview
order: 50
revision: 9
previous: updates
next:
---

## Start with the result {#diagnose}

Record `cyinstall --version`, the command or setup action, operating system, architecture and exit code. Add `--log operation.log` to keep a dedicated log. An update check returning `100` or a download returning `102` is not an ordinary failure. See the [complete exit-code reference](doc:protocol#codes).

| Symptom | Check and remedy | Recognize success |
| --- | --- | --- |
| Manifest rejected | Run `manifest validate` and correct the named field, public key or executable path. | Validation succeeds before generating a setup. |
| Application not found | Use the installed engine, check `list`, `--app`, account and scope. Use `repair --dir` only for an already managed installation. | The expected ID and installed version are found. |
| Application still running / operation locked | Save work, close the application or wait for the existing operation. An integration supplies the real `--wait-pid`. | Only one operation runs and applies after the app closes. |
| Administrator request refused | Retry supported elevation or select a permitted user scope. `--no-elevate` deliberately suppresses elevation. | The intended operation completes in the selected scope. |
| Missing prerequisite | Check `prereq check`, requested major version/architecture and the detected installation. | Required prerequisites are detected before continuing. |
| Missing Linux package | Check distribution repositories and the manifest’s package mapping; use the supported package equivalent. | The package manager installs the requested prerequisite. |
| Missing or changed installed files | Run `verify`, then `repair` with access to the matching payload. | A second verification reports the repaired file state. |
| No rollback available | Check whether a previous version was retained or already consumed by rollback. | Use a supported recovery setup when no retained version exists. |
| Linux setup opens a console | Check that a usable graphical display is available; otherwise continue in the console. | The setup completes through the available interface. |

## A first setup refuses the destination {#directory}

**Check:** is this a fresh installation into a folder that already contains files? CyInstaller 0.1.1 rejects it before running legacy actions.

**Remedy:** choose a distinct empty destination, or carry out the verified old-uninstall procedure after backing up the data. Do not delete the folder blindly. An already managed installation should use its maintenance/update path. See [migration destinations](doc:updater-migration#directory).

**Success:** the setup reaches its summary for an allowed empty destination, with the original application data preserved separately.

If this is the application’s own recognized CyInstaller folder, rerun the trusted setup at that destination: a valid same-application marker or the engine’s `former-install.json` can allow recovery without deleting unrelated files. A remaining active receipt with a missing application directory follows [setup recovery](doc:maintenance#recovery). Never manufacture a marker or append an installer suffix to bypass the destination check.

## An update cannot be downloaded or verified {#downloads}

On Windows, a corporate proxy may authenticate using the current Windows session. This proxy authentication does not provide access to private GitHub releases and does not replace anonymously readable application assets.

**Check:** confirm connectivity, system TLS trust, available space and access to the configured release assets **without GitHub authentication**. The runtime does not consume the publisher’s GitHub token. Check the selected channel and compare SemVer values when no update is offered.

**Remedy:** restore access to the original release and payload. If a required signature or digest fails, the publisher must provide a coherent set of assets matching the installed verification policy. Do not turn off verification, switch to HTTP or put a publisher credential in the application.

**Success:** `check` selects the expected release (`100`) and `update --download-only` returns `102` for verified assets. Run a manual check without `--auto` when testing an explicit request.

## A prepared update must apply without the network {#offline}

**Check:** preparation must have completed with `102` for the intended version in the same application copy and scope. Its local cache must still contain the verified update metadata and any required signature, application manifest, payload and engine files required by that release. Check whether an external prerequisite or hook still needs the network.

**Remedy:** if preparation was incomplete or the cache was removed/damaged, restore connectivity and prepare again. Do not substitute unverified files or disable digest checks. If the complete prepared set remains valid, use `update --apply` on the same copy.

**Success:** replacement completes from the prepared files, then the application starts with the expected version and data.

## The installation receipt is damaged or verification stays incomplete {#receipt}

**Check:** look for `receipt.damaged.json`, `receipt_rebuilt` in the JSON result or a message that the record lists no files yet. The original metadata in `_cyinstall/` must identify the existing managed installation.

**Remedy:** for an installed application, run `repair --dir` against its real directory or rerun the known same/newer offline setup. Complete the repair before modifying components. For a portable copy, restore a known portable archive and preserve its local data. If transaction rollback failed, retain `transaction.failed.json`, backups and logs for the maintainer; do not erase the remaining recovery evidence.

**Success:** repair has rebuilt the file inventory and `verify` succeeds. A rebuilt receipt by itself is not proof that files were checked.

To remove an application with a lost receipt, use its system uninstall entry or the engine’s `uninstall --app <id>`. It reconstructs the removal record offline when the installation can be identified. **Without a known inventory, the entire recognized program folder is removed**, including personal files placed there. Copy those files elsewhere before confirming; declared external data still follows the selected retention mode. See [uninstall behavior](doc:maintenance#uninstall).

## Protect data while recovering {#data}

Copy important application data before experimenting with a broken installation. A clean uninstall is a removal operation, not a repair step. Keep requested retention categories explicit. If recovery cannot locate a lost receipt automatically, provide the installation directory to `repair --dir`.

For a startup rollback suggestion, choose whether to keep the new version or restore the available previous one. An application with startup confirmation must call `confirm` after successful initialization; otherwise repeated unconfirmed launches can trigger this suggestion even when the program appears usable.

Share only the relevant diagnostic excerpt with the maintainer. Remove private paths, tokens or application data from logs before posting them publicly.

## Trust or signing refusal {#trust-modes}

Check the mode recorded in the receipt first. New Studio projects need no key in GitHub-only mode; imported manifests without `signing.mode` still require Ed25519. If a GitHub-only copy has applied a signed release, it now requires that signed policy: later unsigned releases or unrelated keys are refused. For root mode check the retained version, the expiry of the published authorization and its authorized keys: an old policy cannot undo a revocation. An expired copy inside an older setup or release does not block installation or update; the published authorization must be current. A `CYINSTALLER-SIGNING-PENDING.json` draft must be finalized before publication. GitHub-only mode is an explicit initial choice, never a fix for an invalid signature. See [security](doc:security#trust-modes) and [remote signing](doc:publishing#signing-actions).
