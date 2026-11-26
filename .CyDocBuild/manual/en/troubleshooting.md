---
id: troubleshooting
title: Troubleshooting
description: Resolve common installation, update, signature and prerequisite errors.
section: Manual
parent: overview
order: 50
revision: 1
---

## Start with the result {#diagnose}

Record `cyinstall --version`, the command or setup action, operating system, architecture and exit code. Add `--log operation.log` to keep a dedicated log. An update check returning `100` or a download returning `102` is not an ordinary failure. See the [complete exit-code reference](doc:protocol#codes).

| Symptom | Next action |
| --- | --- |
| Manifest rejected | Run `manifest validate`; correct the reported field and use a real generated public key. |
| Application not found | Use the engine inside the installation's `_cyinstall/`, or pass the correct `--app`; inspect `cyinstall list`. |
| Application still running | Close its windows/processes; an integration should supply the actual `--wait-pid`. |
| Operation locked | Let the other installation/update finish; do not run concurrent operations for the same application. |
| Administrator request refused | Retry through the supported elevation flow or choose a permitted personal scope. `--no-elevate` deliberately prevents the request. |
| Missing prerequisite | Review `prereq check`, the detected version and the application's requested runtime major/architecture. |
| Missing Linux package | Verify the host repositories and package name; install the supported equivalent or adapt the manifest's distribution mapping. |
| Download/network error | Check the connection, TLS trust and allowed release host; do not replace HTTPS with HTTP. |
| Invalid signature or digest | Obtain the original signed assets; verify the release was not changed after signing. Do not bypass the check. |
| Missing/changed installed files | Run `verify`, then `repair` with access to the matching payload. |
| No rollback available | The installation has no retained previous version, or that version was consumed by an earlier rollback. |
| Linux setup opens a console | No usable graphical display is available; the setup can continue in console mode. |

## Protect data while recovering {#data}

Copy important application data before experimenting with a broken installation. A clean uninstall is a removal operation, not a repair step. Keep requested retention categories explicit. If recovery cannot locate a lost receipt automatically, provide the installation directory to `repair --dir`.

For a startup rollback suggestion, choose whether to keep the new version or restore the available previous one. An application with startup confirmation must call `confirm` after successful initialization; otherwise repeated unconfirmed launches can trigger this suggestion even when the program appears usable.

Share only the relevant diagnostic excerpt with the maintainer. Remove private paths, tokens or application data from logs before posting them publicly.
