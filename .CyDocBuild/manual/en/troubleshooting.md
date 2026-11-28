---
id: troubleshooting
title: Troubleshooting
description: Resolve common installation, update, signature and prerequisite errors.
section: Manual
parent: overview
order: 50
revision: 2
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

**Check:** is this a fresh installation into a folder that already contains files? CyInstaller 0.1.0 rejects it before running legacy actions.

**Remedy:** choose a distinct empty destination, or carry out the verified old-uninstall procedure after backing up the data. Do not delete the folder blindly. An already managed installation should use its maintenance/update path. See [migration destinations](doc:updater-migration#directory).

**Success:** the setup reaches its summary for an allowed empty destination, with the original application data preserved separately.

## An update cannot be downloaded or verified {#downloads}

**Check:** confirm connectivity, system TLS trust, available space and access to the configured release assets **without GitHub authentication**. The runtime does not consume the publisher’s GitHub token. Check the selected channel and compare SemVer values when no update is offered.

**Remedy:** restore access to the original signed release and payload. If a signature or digest fails, the publisher must provide a coherent signed set of assets. Do not turn off verification, switch to HTTP or put a publisher credential in the application.

**Success:** `check` selects the expected release (`100`) and `update --download-only` returns `102` for verified assets. Run a manual check without `--auto` when testing an explicit request.

## Protect data while recovering {#data}

Copy important application data before experimenting with a broken installation. A clean uninstall is a removal operation, not a repair step. Keep requested retention categories explicit. If recovery cannot locate a lost receipt automatically, provide the installation directory to `repair --dir`.

For a startup rollback suggestion, choose whether to keep the new version or restore the available previous one. An application with startup confirmation must call `confirm` after successful initialization; otherwise repeated unconfirmed launches can trigger this suggestion even when the program appears usable.

Share only the relevant diagnostic excerpt with the maintainer. Remove private paths, tokens or application data from logs before posting them publicly.
