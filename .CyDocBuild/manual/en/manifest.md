---
id: manifest
title: Application manifest
description: Understand the sections of cyinstaller.json and how paths and variables are resolved.
section: Reference
order: 200
revision: 3
previous: quickstart
next: manifest-fields
---

## Identity, source and platforms {#identity}

`cyinstaller.json` is UTF-8 JSON with `schema_version: 1`. Validate it with `cyinstall manifest validate`. The [schema field reference](doc:manifest-fields) lists the fields, required values and structural constraints. The engine also checks semantic constraints that a JSON schema alone cannot establish.

`app` contains identity and presentation. `source.github` selects `owner/repository`. `platforms.windows` and `platforms.linux` describe supported architectures and each platform's `main_executable`, relative to the installed root. Keep `app.id` permanent. `app.file_name` determines release filename prefixes; avoid names that are unsafe as filenames.

Presentation text may be a string or an object such as `{"en":"Examples","fr":"Exemples"}`. Resources including `app.icon`, `app.license` and hook source files are resolved relative to the manifest directory. Include the referenced resources when packaging.

## Files and folders {#paths}

`install` defines scopes, default directories and allowed user choices. `paths` categorizes configuration, data, caches, logs and extra directories. Categories control clean-uninstall retention. Declare actual application paths; never declare a user's whole home or documents folder as application-owned.

`files.mutable` contains glob patterns for managed files that updates and repairs must preserve. `components` partitions payload paths into required and optional groups. Files added by the user and absent from the receipt are not an instruction to delete them. Use [options and components](doc:options) for selection behavior.

## Variables {#variables}

Paths use `/` in the manifest. The engine normalizes them for the platform. Expand a variable as `{name}`; use `{{` and `}}` for literal braces. Unknown variables are errors.

| Variables | Meaning |
| --- | --- |
| `{app.id}`, `{app.name}`, `{app.publisher}`, `{app.file_name}` | Application identity and display values. |
| `{app.main_executable}` | Main executable path for the current platform; combine with `{install_dir}/` for a native shortcut. |
| `{version}`, `{os}`, `{arch}` | Selected application version and platform. |
| `{install_dir}` | Resolved installation root. |
| `{options.<id>}` | The resolved value of an option. |
| `{paths.config}`, `{paths.data}`, `{paths.cache}`, `{paths.logs}` | Resolved application data folders. |
| `{home}`, `{documents}`, `{desktop}`, `{temp}` | Platform-specific user/system folders. |
| `{programs}`, `{programfiles}`, `{programdata}` | Installation and shared-data locations for the selected scope. |
| `{appdata}`, `{localappdata}`, `{cache_home}`, `{state_home}` | Settings/data locations; Linux follows XDG conventions. |
| `{startmenu}`, `{startup}`, `{cyi_state}` | Integration folders and CyInstaller state. |

Do not hardcode a development-machine path in a distributable manifest. See [platform paths](doc:platforms#paths).

## Integrations, processes and hooks {#advanced}

`integration` declares shortcuts, file associations, URL protocols, PATH entries and Windows registry entries. Gate optional integrations with their `option` field. Linux uses desktop files, MIME declarations and symlinks where appropriate; Windows registry-specific behavior is not portable.

`processes` describes the application processes that must stop before changing files. `hooks` defines commands at supported lifecycle points, with timeouts and failure policies. Hooks execute code with the current operation's rights: use controlled executables and quote arguments correctly.

`legacy` describes older installers, migrations and known leftovers. Test a migration with a representative previous installation; a matching name does not make every folder safe to erase. `prerequisites` references the embedded catalog or local definitions. `update` controls update policy and `signing` defines the [verification mode and public trust material](doc:security#trust-modes).

Continue with the [field reference](doc:manifest-fields), [prerequisites](doc:prerequisites) and [security model](doc:security).
