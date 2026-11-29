# CyInstaller integration instructions

Read the [application integration and migration guide](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.md) ([French](Documentation/DocData/guides/CYINSTALLER-INTEGRATION.fr.md)) before adapting an application's installer or updater. Editable guide sources are under `.CyDocBuild/manual/en/` and `.CyDocBuild/manual/fr/`; regenerate the exported Markdown and offline reader after changing them.

## Preserve the application's name

- Integrating CyInstaller does **not** rename the application or its default installation folder.
- Never append `-CyInstaller`, `-Installer`, `-Setup`, or an installer migration label to the application's display name or default installation folder. MonApp installs into `MonApp`, not `MonApp-CyInstaller`.
- Keep `app.name` equal to the real product name. Preserve existing `app.id`, publisher, signing authority and user-data locations. This rule does not remove CyInstaller from the real name of a product such as CyInstallerStudio.
- Omit `install.default_dir` when the engine defaults suffice: `{programs}/{app.name}` for user installs and `{programfiles}/{app.name}` for machine installs. Preserve product-specific locations with real deployment requirements; do not invent a suffix to bypass validation.
- Preserve directory choice with `install.allow_custom_dir: true` for Windows and Linux `.run` installers. Program Files is a proposed default, not a required parent; validate the chosen directory against permissions and scope. Native `.deb` packages keep their package-controlled location.
- Shortcuts, Windows uninstall `DisplayName` and user-facing labels use the real application name. Keep internal registration IDs stable. Release filenames may contain the version, architecture and package format.
- `_cyinstall/`, `cyinstall`, `cyinstall-ui` and `CyInstallerUpdate` are engine interfaces. Preserve their technical names and update references.

## Migrate occupied or incorrectly named directories explicitly

A fresh installation refuses a nonempty target **before** `legacy.actions`. The only occupied folders it accepts are the application's own CyInstaller folders: an installation of the same application whose records were lost, or the folder its CyInstaller uninstallation left behind (unrelated files there are kept). Do not work around this by creating `<App>-CyInstaller` or overwriting the occupied folder.

If the canonical destination contains a legacy installation, back up and preserve its data outside the program folder, close its processes, run the verified legacy uninstall/migration procedure, and confirm the canonical target is available before starting setup. Legacy actions inside setup cannot clear its own occupied target before validation.

For a managed installation already using a suffixed path, correct the defaults for new installs and prepare supported relocation or controlled uninstall/reinstall for existing users, preserving data, scope, identity and trust. Changing `install.default_dir` does not move an installed application. Never rename its folder in Explorer or fabricate receipts/registry paths to pretend migration occurred.

When the entire registered application folder is absent after an incomplete uninstall, use the engine’s supported setup reinstallation flow. It preserves the recorded scope, trust, options and data locations, while proposing the real application name under the previous parent. A surviving installation with a lost manifest can be repaired from an exact setup copy verified against its receipt hash. Never delete receipts/registry manually to force this recovery.

Repeated offline silent setup updates a newer version in place, repairs a damaged same version, and returns `18` only when that same version is healthy. An older setup leaves the newer installation unchanged unless `--allow-downgrade` is explicit. Do not use first-installation `--dir`, `--options` or `--set` as a relocation/reconfiguration mechanism.

When uninstall reconstructs a lost receipt, it has no file inventory and can remove the entire recognized application folder. Preserve user-created files there before removal; external declared data follows the retention mode. Do not present ordinary unknown-file retention as applying to this case.

Portable copies use their supported move behavior with the complete `_cyinstall/` folder and local user data. Installed-mode relocation rules do not replace that behavior.

Maintain complete English/French human guides with stable IDs/anchors. Keep agent instructions separate from the human manual.

Do not add `Co-authored-by:` trailers to commits in this repository.
