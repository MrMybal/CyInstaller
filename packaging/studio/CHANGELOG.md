## [Unreleased]

- Reuse recognized application folders left by uninstall while keeping files outside the package.
- Recover setup or offline uninstall when the receipt and local manifest are missing; explain full-folder removal when inventory is unknown.
- Align Windows/Linux repeated silent setups: update newer, repair identical when damaged, keep newer installs unless downgrade is explicit.

## [0.1.1]

- Recover setup after an incomplete uninstall or missing local manifest; validate removal of installation registration before reporting uninstall success.

## [0.1.0]

- Native English/French editor for CyInstaller application manifests and release settings.
- Generate Windows setups, Linux .run/.deb installers and autonomous portable distributions locally.
- New projects start in GitHub-only verification mode; Ed25519 and separate root signing remain optional.
- Installed and portable Studio distributions include their own CyInstaller updater.
- Open Studio's update window from its sidebar; unsaved project changes use the normal save/close flow.
- Include the complete English/French offline manual and integration guides.
- Keep directory choice in Windows and .run installers; migration examples use the application’s real name and normal directory.
