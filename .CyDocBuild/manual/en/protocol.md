---
id: protocol
title: JSON protocol and exit codes
description: Machine-readable events and process outcomes.
section: Reference
order: 310
revision: 2
---

## Event stream {#events}

`cyinstall --json` emits one UTF-8 JSON object per line on stdout and selects noninteractive behavior. Do not parse the localized console text. Every event has `v: 1` and a `type`; retain unknown fields for forward compatibility. A command may emit progress/log events before its final result.

| Type | Main fields |
| --- | --- |
| `start` | `operation`, `app_id`, `pid` |
| `step` | `step`, `status` (`start`, `done`, `skipped`, `failed`), optional `label` |
| `progress` | `step`, `current`, `total`, optional `percent` |
| `log` | `level`, `message` |
| `result` | `code`, `status`, optional `error` and `message`, operation-specific values |

```json
{"v":1,"type":"step","step":"download","status":"start"}
{"v":1,"type":"progress","step":"download","current":50,"total":100,"percent":50.0}
{"v":1,"type":"result","code":102,"status":"update_ready"}
```

## Exit codes {#codes}

Interpret the code in the context of the command; `100`–`103` convey update/restart/startup states.

| Code | Name | Meaning |
| --- | --- | --- |
| `0` | `OK` | Success or no update. |
| `1` | `ERROR` | General failure. |
| `2` | `INVALID_ARGS` | Invalid command arguments. |
| `3` | `INVALID_MANIFEST` | Invalid application manifest. |
| `4` | `INTEGRITY_FAILED` | Digest or signature verification failed. |
| `5` | `NETWORK_ERROR` | Network failure. |
| `6` | `CANCELLED` | Operation cancelled or postponed. |
| `7` | `APP_RUNNING` | Application still running. |
| `8` | `PREREQ_MISSING` | Required prerequisite missing. |
| `9` | `ELEVATION_DENIED` | Elevation denied or required. |
| `10` | `LOCKED` | Another operation holds the application lock. |
| `11` | `NOT_INSTALLED` | Application is not installed. |
| `12` | `DISK_SPACE` | Insufficient disk space. |
| `13` | `VERIFY_FAILED` | Installed files did not pass verification. |
| `14` | `PROTOCOL_TOO_OLD` | Engine protocol too old. |
| `15` | `HOOK_FAILED` | Lifecycle hook failed. |
| `16` | `ROLLED_BACK` | Operation rolled back. |
| `17` | `ROLLBACK_FAILED` | Rollback failed. |
| `18` | `ALREADY_INSTALLED` | Application already installed; a repeated same-version offline setup uses this when no repair is needed. |
| `100` | `UPDATE_AVAILABLE` | Update available. |
| `101` | `SUCCESS_REBOOT_REQUIRED` | Success, restart required. |
| `102` | `UPDATE_READY` | Update downloaded and ready. |
| `103` | `ROLLBACK_SUGGESTED` | Startup health suggests rollback. |

For a repeated offline setup, `0` can also mean an older offered version was left unapplied (`up_to_date`). `18` can mean the installed same version is healthy. Interpret these statuses with the [silent setup rules](doc:install#silent); a damaged same-version installation follows repair rather than returning `18` immediately.

## Robust process integration {#process}

Read the complete stream, select the last result event and wait for process termination. If no result arrives, report the exit code and captured diagnostic output rather than inventing success. JSON mode does not display interactive approval questions. Pass explicit permitted answers and handle cancellation, denied elevation and missing prerequisites. See [application integration](doc:integration).
