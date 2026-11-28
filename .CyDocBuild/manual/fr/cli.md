---
id: cli
title: Référence de la ligne de commande
description: Commandes et paramètres publics de cyinstall 0.1.0.
section: Référence
order: 300
sourceRevision: 4
---

## Utiliser cette référence {#usage}

Les blocs ci-dessous reproduisent littéralement l’aide anglaise de l’exécutable. `cyinstall.exe` est le nom Windows ; Linux utilise `cyinstall`. Les paramètres globaux peuvent précéder la commande. L’exécutable graphique possède ses propres entrées (`install`, `maintenance`, `uninstall`, `update ui`, `startup`) ; il ne propose pas tous les outils de la CLI.

Utilisez `--json` pour l’intégration par processus, `--lang en` ou `--lang fr` pour les messages humains et `--no-elevate` pour empêcher les demandes administrateur. Lisez le [protocole JSON](doc:protocol) avant d’interpréter les codes de sortie non nuls.

## Paramètres globaux {#global}

```text
CyInstaller - install, repair and update applications published on GitHub
Usage: cyinstall [OPTIONS] SUBCOMMAND

Options:
  -h,--help                   Print this help message and exit
  -v,--version                Display program version information and exit
  --json                      Machine output: one JSON object per line
  --quiet                     No output except errors
  --verbose                   More details
  --non-interactive           Never ask questions
  -y,--yes                    Answer yes to confirmations
  --log TEXT                  Also write a detailed log to this file
  --lang TEXT                 Language for texts (fr, en)
  --scope TEXT                user or machine
  --portable-dir TEXT         Portable application folder (normally inferred by its bundled updater)
  --no-elevate                Never ask for administrator rights (fail instead)


Subcommands:
  info                        Engine version, protocol and application state
  list                        Applications installed by CyInstaller
  manifest                    Manifest tools
  install                     Install an application from its GitHub releases or from local files
  uninstall                   Uninstall an application
  verify                      Check an installation without changing anything
  repair                      Restore missing or modified files and integrations
  modify                      Change the options or components of an installation
  options                     Option tools: defaults, schema, current values
  check                       Look for an update (exit code 100: available, 102: ready)
  update                      Download and install an update
  prereq                      Prerequisites: check or install (VC++ runtime, .NET, Git...)
  rollback                    Go back to the version kept by the last update
  startup                     Called by the application when it starts (exit code 103: rollback suggested)
  confirm                     Called by the application once it started correctly after an update
  skip                        Do not offer this version anymore (refused if mandatory)
  config                      Update settings: channel, auto_check, auto_download, skipped_versions
  keygen                      Create an Ed25519 key pair to sign releases
  sign                        Sign a file (writes <file>.sig)
  pack                        Build a setup executable (offline, or --online)
  deb                         Debian package lifecycle (called by generated maintainer scripts)
  release                     Build a complete signed release from the built application (CI)
  release-sign                Verify and sign a locally prepared release directory
  trust                       Manage a separate root authority and its authorized release keys
  release-sign-github         Explicitly upload a draft and request signing through a configured GitHub Actions workflow
  release-manifest            Generate update.json for a release
```

## cyinstall info {#info}

```text
Engine version, protocol and application state
Usage: cyinstall info [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id
```

## cyinstall list {#list}

```text
Applications installed by CyInstaller
Usage: cyinstall list [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
```

## cyinstall manifest {#manifest}

```text
Manifest tools
Usage: cyinstall manifest [OPTIONS] SUBCOMMAND

Options:
  -h,--help                   Print this help message and exit

Subcommands:
  validate                    Check a cyinstaller.json file
```

## cyinstall install {#install}

```text
Install an application from its GitHub releases or from local files
Usage: cyinstall install [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --repo TEXT                 GitHub repository (owner/repo): install from its releases
  --manifest TEXT             cyinstaller.json of the application (with --payload)
  --payload TEXT              Package: local .zip or https:// URL (with --manifest)
  --version TEXT              Version to install (x.y.z; with --repo: default latest)
  --sha256 TEXT               Expected SHA-256 of the package
  --dir TEXT                  Installation folder
  --channel TEXT              Update channel (stable, beta)
  --options TEXT              JSON file with option values
  --set TEXT ...              Option value: key=value (repeatable)
  --components TEXT ...       Components to install (comma separated)
  --interactive               Ask the options in the console
  --all-options               Also ask the advanced options
  --defaults                  Accept every default value
  --install-prereqs           Install missing required prerequisites
  --install-optional-prereqs  Also install optional prerequisites
```

## cyinstall uninstall {#uninstall}

```text
Uninstall an application
Usage: cyinstall uninstall [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --clean                     Also delete configuration and data
  --keep TEXT ...             With --clean: categories to keep (config, data)
  --include TEXT ...          Also delete these categories (user_files)
```

## cyinstall verify {#verify}

```text
Check an installation without changing anything
Usage: cyinstall verify [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
```

## cyinstall repair {#repair}

```text
Restore missing or modified files and integrations
Usage: cyinstall repair [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --payload TEXT              Package of the installed version (default: GitHub release)
  --sha256 TEXT               Expected SHA-256 of the package
  --full                      Reinstall every file
  --dir TEXT                  Lost receipt: the installation folder (default: the Apps & features entry)
  --reset-options             Go back to the default option values
  --reset-config              Delete the configuration folder
  --interactive               Ask the options in the console
  --install-prereqs           Install missing required prerequisites
  --install-optional-prereqs  Also install optional prerequisites
```

## cyinstall modify {#modify}

```text
Change the options or components of an installation
Usage: cyinstall modify [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --options TEXT              JSON file with option values
  --set TEXT ...              Option value: key=value (repeatable)
  --components TEXT ...       New component selection (comma separated)
  --payload TEXT              Package, needed to add components (default: GitHub release)
  --sha256 TEXT               Expected SHA-256 of the package
  --interactive               Ask the options in the console
  --all-options               Also ask the advanced options
  --install-prereqs           Install missing required prerequisites
  --install-optional-prereqs  Also install optional prerequisites
```

## cyinstall options {#options}

```text
Option tools: defaults, schema, current values
Usage: cyinstall options [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --manifest TEXT             cyinstaller.json of the application
  --app TEXT                  Installed application id
  --show                      Current values of an installation
  --export-defaults           Answer file filled with the default values
  --schema                    Description of the options (types, choices, conditions)
  --out TEXT                  Write to this file instead of the output
```

## cyinstall check {#check}

```text
Look for an update (exit code 100: available, 102: ready)
Usage: cyinstall check [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --channel TEXT              stable or beta (default: the configured channel)
  --auto                      Respect auto_check and the check interval (use the cache otherwise)
```

## cyinstall update {#update}

```text
Download and install an update
Usage: cyinstall update [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --version TEXT              Version to install (default: newest of the channel)
  --channel TEXT              stable or beta
  --download-only             Only download and verify (exit code 102)
  --apply                     Install what --download-only prepared (downloads it if needed)
  --wait-pid UINT             Wait for this process (the application) to exit first
  --relaunch                  Start the application again after the update
  --relaunch-args TEXT        Extra arguments for the restarted application
  --allow-downgrade           With --version: accept a version older than the installed one
  --from-package TEXT         Update from this package (a setup) instead of the releases
  --package-manifest TEXT     With --from-package: the manifest of the package
  --package-version TEXT      With --from-package: the version of the package
  --install-prereqs           Install prerequisites the new version needs
  --install-optional-prereqs  Also install optional prerequisites
```

## cyinstall prereq {#prereq}

```text
Prerequisites: check or install (VC++ runtime, .NET, Git...)
Usage: cyinstall prereq [OPTIONS] SUBCOMMAND

Options:
  -h,--help                   Print this help message and exit

Subcommands:
  check                       Show the prerequisites and their state (exit code 8 if one is missing)
  install                     Install the missing prerequisites
  download                    Download and verify the installers without running them
```

## cyinstall rollback {#rollback}

```text
Go back to the version kept by the last update
Usage: cyinstall rollback [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
```

## cyinstall startup {#startup}

```text
Called by the application when it starts (exit code 103: rollback suggested)
Usage: cyinstall startup [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
```

## cyinstall confirm {#confirm}

```text
Called by the application once it started correctly after an update
Usage: cyinstall confirm [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
```

## cyinstall skip {#skip}

```text
Do not offer this version anymore (refused if mandatory)
Usage: cyinstall skip [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
  --version TEXT REQUIRED     Version to skip
```

## cyinstall config {#config}

```text
Update settings: channel, auto_check, auto_download, skipped_versions
Usage: cyinstall config [OPTIONS] action key [value]

Positionals:
  action TEXT:{get,set} REQUIRED
                              get or set
  key TEXT REQUIRED           Setting name
  value TEXT                  New value (set)

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Application id (default: the application of this _cyinstall folder)
```

## cyinstall keygen {#keygen}

```text
Create an Ed25519 key pair to sign releases
Usage: cyinstall keygen [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --out TEXT REQUIRED         Folder for the private .key and public .pub files
  --role TEXT:{publisher,root}
                              publisher (default) or root: distinct key filenames
```

## cyinstall sign {#sign}

```text
Sign a file (writes <file>.sig)
Usage: cyinstall sign [OPTIONS] file

Positionals:
  file TEXT REQUIRED          File to sign (update.json)

Options:
  -h,--help                   Print this help message and exit
  --key TEXT                  Secret key file (default: environment variable CYINSTALLER_SIGNING_KEY)
```

## cyinstall pack {#pack}

```text
Build a setup executable (offline, or --online)
Usage: cyinstall pack [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --manifest TEXT REQUIRED    cyinstaller.json
  --payload TEXT              Package to embed (offline setup)
  --version TEXT REQUIRED     Version of the package
  --out TEXT REQUIRED         Setup file to write
  --online                    Online setup: downloads the package from the GitHub release
  --channel TEXT              Channel of an online setup (default stable)
  --ui TEXT                   cyinstall-ui.exe to use (default: next to cyinstall.exe)
  --assets TEXT               Folder of the icon and license (default: the manifest's folder)
  --security-dir TEXT         Public verifier resources (default: next to cyinstall)
  --format TEXT:{native,exe,run,deb}
                              Output format: native (default), exe (Windows), run or deb (Linux)
```

## cyinstall release {#release}

```text
Build a complete signed release from the built application (CI)
Usage: cyinstall release [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --manifest TEXT REQUIRED    cyinstaller.json
  --changelog TEXT REQUIRED   CHANGELOG.md
  --app-dir TEXT REQUIRED     Folder of the built application
  --portable-app-dir TEXT     Optional portable-ready application folder (when portable output is enabled in the manifest)
  --version TEXT REQUIRED     Version (the tag without its v)
  --out TEXT REQUIRED         Release folder to create
  --platform TEXT             Platform: win-x64, linux-x64... (default: this system)
  --key TEXT                  Secret key file (default: variable CYINSTALLER_SIGNING_KEY)
  --hooks TEXT                Hooks folder (default: hooks next to the manifest)
  --no-websetup               Do not build the online setup
  --sign-command TEXT         Authenticode command run on every exe, {file} = the exe
  --previous TEXT             update.json of the previous release (checks the id and the version)
  --notes-file TEXT           Write the release notes (Markdown) to this file
  --history INT               Versions kept in the changelog of update.json
  --rotate-from TEXT          Previous secret key file: the new signing.publisher_key is trusted by installed copies (default: variable CYINSTALLER_ROTATE_FROM_KEY)
  --cosign TEXT               Approved official cosign 3.1.4 executable to package
  --trusted-root TEXT         Public Sigstore trusted_root.json to package
  --cosign-key TEXT           Encrypted cosign key path or KMS URI; session input only
  --root-policy TEXT          Public root-signed cyinstaller-trust.json
  --allow-sigstore-login      Allow OIDC login and public Sigstore transparency logging
  --defer-signing             Prepare an unsigned draft for a separate release-sign step (not ready to publish)
```

## cyinstall release-manifest {#release-manifest}

```text
Generate update.json for a release
Usage: cyinstall release-manifest [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --manifest TEXT REQUIRED    cyinstaller.json
  --changelog TEXT REQUIRED   CHANGELOG.md
  --version TEXT REQUIRED     Version of the release
  --assets TEXT REQUIRED      Folder with the release files
  --out TEXT                  Output file (default: <assets>/update.json)
  --history INT               Number of versions in the changelog (default 20)
  --previous TEXT             update.json of the previous release (keeps its key rotation chain)
  --rotate-from TEXT          Previous secret key file (key rotation)
```

## cyinstall manifest validate {#manifest-validate}

```text
Check a cyinstaller.json file
Usage: cyinstall manifest validate [OPTIONS] file

Positionals:
  file TEXT REQUIRED          Path of cyinstaller.json

Options:
  -h,--help                   Print this help message and exit
```

## cyinstall prereq check {#prereq-check}

```text
Show the prerequisites and their state (exit code 8 if one is missing)
Usage: cyinstall prereq check [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Installed application id
  --manifest TEXT             cyinstaller.json (application not installed yet)
  --options TEXT              With --manifest: JSON file with option values
  --set TEXT ...              With --manifest: option value key=value
```

## cyinstall prereq install {#prereq-install}

```text
Install the missing prerequisites
Usage: cyinstall prereq install [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT                  Installed application id
  --manifest TEXT             cyinstaller.json (application not installed yet)
  --options TEXT              With --manifest: JSON file with option values
  --set TEXT ...              With --manifest: option value key=value
  --optional                  Also install optional prerequisites
```

## cyinstall prereq download {#prereq-download}

```text
Download and verify the installers without running them
Usage: cyinstall prereq download [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --all                       Also present and optional ones
  --app TEXT                  Installed application id
  --manifest TEXT             cyinstaller.json (application not installed yet)
  --options TEXT              With --manifest: JSON file with option values
  --set TEXT ...              With --manifest: option value key=value
```

## cyinstall deb {#deb}

```text
Debian package lifecycle (called by generated maintainer scripts)
Usage: cyinstall deb [OPTIONS] SUBCOMMAND

Options:
  -h,--help                   Print this help message and exit

Subcommands:
  register                    Register or refresh a dpkg-owned application
  forget                      Remove a dpkg-owned application's registration
```

## cyinstall deb register {#deb-register}

```text
Register or refresh a dpkg-owned application
Usage: cyinstall deb register [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --dir TEXT REQUIRED         Fixed /opt application directory
```

## cyinstall deb forget {#deb-forget}

```text
Remove a dpkg-owned application's registration
Usage: cyinstall deb forget [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --dir TEXT REQUIRED         Fixed /opt application directory
```

## cyinstall release-sign {#release-sign}

```text
Verify and sign a locally prepared release directory
Usage: cyinstall release-sign [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --dir TEXT REQUIRED         Prepared release directory
  --key TEXT                  Ed25519 release key file (or CYINSTALLER_SIGNING_KEY)
  --cosign TEXT               Approved official cosign 3.1.4 executable
  --trusted-root TEXT         Public Sigstore trusted root file
  --cosign-key TEXT           Encrypted cosign key path or KMS URI
  --root-policy TEXT          Public root authorization document
  --allow-sigstore-login      Allow OIDC login and public transparency logging
```

## cyinstall trust {#trust}

```text
Manage a separate root authority and its authorized release keys
Usage: cyinstall trust [OPTIONS] SUBCOMMAND

Options:
  -h,--help                   Print this help message and exit

Subcommands:
  authorize                   Create or renew a root-signed authorization/revocation document
  sigstore-root               Retrieve public trust roots through authenticated Sigstore TUF metadata
  publish                     Publish public root authorizations independently of application releases
```

## cyinstall release-sign-github {#release-sign-github}

```text
Explicitly upload a draft and request signing through a configured GitHub Actions workflow
Usage: cyinstall release-sign-github [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --dir TEXT REQUIRED         Complete prepared release directory
  --workflow TEXT             Signing workflow filename
  --ref TEXT                  Explicit workflow ref (default main)
  --gh TEXT                   GitHub CLI executable (default PATH)
  --cosign TEXT               Local cosign used to verify the returned bundle
  --trusted-root TEXT         Local public Sigstore trusted root
  --root-policy TEXT          Current local public root authorization
  --publish                   Publish only after verifying the signature; default retains a draft
```

## cyinstall trust authorize {#trust-authorize}

```text
Create or renew a root-signed authorization/revocation document
Usage: cyinstall trust authorize [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --app TEXT REQUIRED         Application ID bound to this authority document
  --key TEXT                  Root private key file (or CYINSTALLER_ROOT_KEY)
  --allow-key TEXT ...        Authorized Ed25519 public release key; repeat to retain multiple keys
  --revoke-all                Explicitly authorize no release keys until the next root document
  --version UINT REQUIRED     Strictly increasing root document version
  --days INT:INT in [1 - 365] Validity in days, default 30
  --out TEXT REQUIRED         Public cyinstaller-trust.json output file
```

## cyinstall trust sigstore-root {#trust-sigstore-root}

```text
Retrieve public trust roots through authenticated Sigstore TUF metadata
Usage: cyinstall trust sigstore-root [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --cosign TEXT REQUIRED      Approved official cosign 3.1.4 executable
  --out TEXT REQUIRED         Public trusted root output JSON
```

## cyinstall trust publish {#trust-publish}

```text
Publish public root authorizations independently of application releases
Usage: cyinstall trust publish [OPTIONS]

Options:
  -h,--help                   Print this help message and exit
  --manifest TEXT REQUIRED    Application manifest with its root authority
  --policy TEXT REQUIRED      Public root-signed document
  --gh TEXT                   GitHub CLI executable (default PATH)
```
