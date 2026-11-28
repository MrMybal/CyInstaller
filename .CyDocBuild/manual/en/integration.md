---
id: integration
title: Integrate updates in your application
description: Call the installed engine from C++, Python or another language and manage startup confirmation.
section: Developers
parent: quickstart
order: 140
revision: 3
previous: updater-migration
next: publishing
---

## Call the installed engine {#process}

For the complete application packaging and implementation procedure, start with [implement CyInstaller](doc:app-adoption). For an existing update system, follow [the migration guide](doc:updater-migration) as well. This page describes the process adapter for a managed installation or a [generated portable copy](doc:app-adoption#portable).

Use the executable inside your installation's `_cyinstall/` folder. An installed engine reads `app-install.json` to find its application; an external copy needs `--app`. Use argument arrays instead of composing an unquoted shell command.

| Platform | CLI | Graphical interface |
| --- | --- | --- |
| Windows | `_cyinstall/cyinstall.exe` | `_cyinstall/cyinstall-ui.exe` |
| Linux | `_cyinstall/cyinstall` | `_cyinstall/cyinstall-ui` |

Run checks and downloads away from the UI thread. Parse stdout as newline-delimited JSON and find the final `type: "result"` event. Inspect the process exit code: `0` is up to date/success, `100` is update available and `102` is downloaded/ready. Other codes have distinct meanings in the [protocol reference](doc:protocol).

## Python example {#python}

```python
import json
import os
import subprocess
from pathlib import Path

def check_update(application_folder):
    name = "cyinstall.exe" if os.name == "nt" else "cyinstall"
    engine = Path(application_folder) / "_cyinstall" / name
    process = subprocess.run(
        [str(engine), "--json", "check", "--auto"],
        capture_output=True, text=True, encoding="utf-8", check=False,
    )
    events = [json.loads(line) for line in process.stdout.splitlines() if line.strip()]
    result = next((e for e in reversed(events) if e.get("type") == "result"), None)
    return process.returncode, result
```

Pass the actual installed application directory, not the current working directory. A frozen application's executable path can locate that directory; a script's interpreter path generally cannot.

## C++ helper on Windows {#cpp}

`client/cyinstall_client.hpp` is a dependency-free C++17 **Windows** process wrapper. It includes Windows APIs and is not a portable Linux header. It resolves `_cyinstall/` beside the application's executable; a nested `bin/` layout needs an explicit adapter pointing at the installation root. Linux applications can use the executable contract above with their process API.

```cpp
#include "cyinstall_client.hpp"

void check_in_background() {
    auto result = cyinstall::check();
    if (result.update_available()) {
        cyinstall::show_update_window();
    }
}
```

| Public helper | Use |
| --- | --- |
| `installed()` | Detect the local engine of a managed installation or portable copy. |
| `run(args, on_event, process_id)` | Wait for a CLI call; return `Result` with exit code, final JSON and events. |
| `check(automatic)` | Check now or respect automatic-check preferences. |
| `cancel(pid)` | Request cancellation of a running CLI operation on Windows. |
| `download(on_event)` | Download and verify without applying. |
| `apply_on_exit(relaunch, relaunch_args)` | Start an updater waiting for this process; quit after it succeeds in starting. |
| `show_update_window(relaunch, mandatory_blocks)` | Delegate the update interaction to CyInstaller. |
| `updated_from()` | Read the previous version supplied on relaunch. |
| `startup_check(...)`, `confirm()` | Handle startup health and confirmation. |
| `json_string`, `json_bool`, `json_number` | Read simple top-level result values. |

## Apply and relaunch {#apply}

Start `cyinstall update --apply --wait-pid PID --relaunch` in a detached process, then shut down cleanly. Replace `PID` with your actual process ID. Omit `--relaunch` to apply at exit and start normally next time. For the complete window, use `cyinstall-ui update ui --wait-pid PID --relaunch`.

After a relaunch, the application receives `--cy-updated-from` with the old version. Process those arguments without passing them to an unrelated document-opening handler. An elevated updater relaunches the application with desktop-user rights on Windows.

With the graphical route, preparation and verification happen before the application is asked to close. With `--relaunch`, a failed or unnecessary apply also attempts to restart the version still installed. Handle the final error independently of restart success. When the engine delegates to a newer release engine, its real exit code remains authoritative.

## Cancel a background operation {#cancel}

On Windows, signal the event `Local\CyInstaller-Cancel-<pid>`, using the PID of the CLI process your application started. The engine passes that cancellation channel to its relocated/elevated copies. The C++ helper exposes `cancel(pid)`; the optional `process_id` output of `run(args, on_event, process_id)` supplies the PID. Synchronize access when sharing it between threads, and allow the child to finish with code `6`.

On Linux, send SIGINT or SIGTERM to the running engine. Ctrl+C is available for console use. The CLI does not treat stdin as a JSON cancellation-command channel. Prefer these supported mechanisms to killing the process while it is replacing files; retain errors when recovery is incomplete.

## Startup confirmation {#startup}

Enable `update.confirm_startup` and set `confirm_attempts` in the manifest. At startup call the engine's `startup` command. If it returns `103`, launch `cyinstall-ui startup --wait-pid PID --relaunch` and exit so the suggested rollback can run. Call `confirm` only after successful initialization.

With the Windows helper:

```cpp
if (cyinstall::startup_check()) return 0;
// Initialize the application, its data and its main window.
cyinstall::confirm();
```

This is an explicit application health signal, not automatic crash diagnosis.
