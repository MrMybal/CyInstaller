---
id: quickstart
title: Package your first application
description: Prepare a manifest, create signing keys and generate a complete local release.
section: Developers
order: 100
revision: 4
previous: overview
next: app-adoption
---

**Goal:** turn an already built application into an offline setup, install it in an isolated folder and verify that CyInstaller manages it. This tutorial creates local files; it does not require publishing a GitHub release. Application versions `1.0.0` and `1.1.0` below are examples, independent of engine version `0.1.0`.

**Before starting:** have a matching CLI/UI pair, an application build you can run on this platform, a permanent application identity, a backup location for the signing key and a disposable installation destination. Work with demonstration data.

The walkthrough below uses Ed25519. You can choose [a root authority or GitHub-only mode](doc:security#trust-modes) instead before the first distribution; installed and portable update calls stay the same. A GitHub-only application can [start signing later](doc:security#start-signing). [Actions signing](doc:publishing#signing-actions) is optional and explicitly initiated.

## Prepare the files {#prepare}

Build [CyInstaller](doc:build), then keep `cyinstall` and `cyinstall-ui` together. Build your application into a clean folder such as `dist/win-x64`. Its contents become the installation root; do not add another enclosing application folder. `_cyinstall/` and `_hooks/` are reserved engine paths.

Copy the manifest, workflow and changelog from the repository's `templates/` folder into your application repository. Adapt every application-specific field before using them. For a first local release, the manifest and changelog are sufficient; GitHub publication comes later.

**Expected result:** `.cyinstaller/cyinstaller.json`, `CHANGELOG.md` and the complete `dist/win-x64/` (or Linux equivalent) are present. Run the application from that build folder first; packaging will not supply missing runtime files.

## Establish identity and signing {#identity}

Choose a permanent lowercase `app.id`, such as `example.demo`. Keep it unchanged across versions and platforms of the same application. Set `app.name`, `app.publisher`, `source.github` and each platform's main executable. A source value such as `example/DemoApp` is illustrative: use your actual application's repository when publishing.

Generate a key pair in a private folder outside your source repository:

```sh
cyinstall keygen --out ../demo-signing-keys
```

Copy the generated public key from `publisher.pub` into `signing.publisher_key`. Keep `publisher.key` private and back it up. Do not paste a placeholder key into a release manifest. See [key management](doc:security#keys).

**Expected result:** the manifest contains the public `ed25519:` key, while the private `ed25519-secret:` value stays outside the repository. If validation rejects the key, copy the public file contents, not its filename or the private key.

## Validate and build a release {#release}

Set up a changelog section such as `## [1.0.0] - 2026-11-25`, with release notes for that version. Then run:

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0 --key ../demo-signing-keys/publisher.key
```

On Linux, run the Linux engine and use your Linux build folder, for example `dist/linux-x64`, with `--platform linux-x64` when selecting that target explicitly. A Windows engine cannot build a Linux setup by changing its file extension.

The output contains the payload, manifest, signed `update.json`, engine archive, offline/online setups and `SHA256SUMS.txt`. Inspect the output for your target platform and try the offline setup with demonstration data before publishing it.

## Build only a setup {#pack}

If the payload already exists:

```sh
cyinstall pack --manifest .cyinstaller/cyinstaller.json --payload DemoApp-1.0.0-win-x64.zip --version 1.0.0 --out DemoApp-1.0.0-win-x64-setup.exe
```

`pack --online` produces an online setup instead. A full release is usually easier to generate with `release`, which calculates asset hashes and signs the update manifest together. Continue with [release publication](doc:publishing) and [application integration](doc:integration).

## Try the first offline installation {#first-install}

```steps
{"items": [{"title": "Open the generated offline setup", "body": "Use the setup in `out/v1.0.0` for your platform, as described in [installation](doc:install#start). Choose personal scope and a **new empty** test destination permitted by the manifest.", "result": "The wizard reaches its summary for the expected application and version.", "troubleshooting": "A nonempty directory is refused before legacy cleanup. Choose an empty destination; for existing users, follow [updater migration](doc:updater-migration#directory)."}, {"title": "Install and start the application", "body": "Complete the wizard and launch the installed application from the selected destination. Keep its data separate from production data.", "result": "The application starts and its installation contains `_cyinstall/` with the engine and installation metadata.", "troubleshooting": "If startup fails, check the application build and prerequisites. Keep the log and use [troubleshooting](doc:troubleshooting#diagnose)."}, {"title": "Verify the managed installation", "body": "Run the installed `_cyinstall/cyinstall.exe` on Windows, or `_cyinstall/cyinstall` on Linux, with `verify --app example.demo`, replacing the ID with yours.", "result": "The result identifies your installed application and reports its managed-file state. A clean, unchanged installation passes verification.", "troubleshooting": "For an unknown application, check `list`, the ID, the account/scope and that you launched the installed engine. Do not create a receipt by hand."}]}
```

## Prepare the next version {#next-release}

Change the application to `1.1.0`, rebuild its full platform folder, and add the matching changelog section. Keep the same application ID and signing key:

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --key ../demo-signing-keys/publisher.key --previous out/v1.0.0/update.json
```

**Expected result:** a second coherent release is generated using the previous CyInstaller update manifest. This does not make it discoverable online. Next, [connect the application](doc:app-adoption), arrange [accessible signed release assets](doc:app-adoption#contract), then exercise [download and apply](doc:updates#walkthrough).
