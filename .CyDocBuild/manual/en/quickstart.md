---
id: quickstart
title: Package your first application
description: Generate a first local release without a key, then add signing if needed.
section: Developers
order: 100
revision: 6
previous: overview
next: app-adoption
---

**Goal:** turn an already built application into an offline setup, install it in an isolated folder and verify that CyInstaller manages it. This tutorial creates local files; it does not require publishing a GitHub release. Application versions `1.0.0` and `1.1.0` below are examples, independent of engine version `0.1.1`.

**Before starting:** have a matching CLI/UI pair, an application build you can run on this platform, a permanent application identity and a disposable installation destination. Work with demonstration data.

This walkthrough uses **GitHub-only mode**, the default for new Studio projects. No signing key, Actions workflow or Actions minutes are needed. In Studio, create a project, select the compiled folder and version, then **Validate → Generate**. The CLI steps below produce the same release. Ed25519 signing is optional; a GitHub-only application can [start signing later](doc:security#start-signing) without changing its update calls.

## Prepare the files {#prepare}

Build [CyInstaller](doc:build), then keep `cyinstall` and `cyinstall-ui` together. Build your application into a clean folder such as `dist/win-x64`. Its contents become the installation root; do not add another enclosing application folder. `_cyinstall/` and `_hooks/` are reserved engine paths.

Copy the manifest and changelog from the repository's `templates/` folder into your application repository. Adapt every application-specific field before using them. A workflow is optional; GitHub publication comes later.

**Expected result:** `.cyinstaller/cyinstaller.json`, `CHANGELOG.md` and the complete `dist/win-x64/` (or Linux equivalent) are present. Run the application from that build folder first; packaging will not supply missing runtime files.

## Establish identity and choose verification {#identity}

Choose a permanent lowercase `app.id`, such as `example.demo`. Keep it unchanged across versions and platforms of the same application. Set `app.name`, `app.publisher`, `source.github` and each platform's main executable. A source value such as `example/DemoApp` is illustrative: use your actual application's repository when publishing.

For this tutorial, replace the template's entire `signing` object with `{"mode":"github"}`. Do not merely remove `publisher_key`: a manifest without `signing.mode` still selects Ed25519. GitHub-only mode trusts the configured repository over HTTPS and checks asset hashes; it provides no independent publisher signature.

**Optional Ed25519 alternative:** if you want signing now, generate a key pair in a private folder outside your source repository:

```sh
cyinstall keygen --out ../demo-signing-keys
```

For that alternative, set `signing.mode` to `ed25519` and copy the generated public key from `publisher.pub` into `signing.publisher_key`. Keep `publisher.key` private and back it up. Add `--key ../demo-signing-keys/publisher.key` to both release commands below. See [key management](doc:security#keys) for Ed25519 and [root authority](doc:security#root) for delegated release keys.

**Expected result:** GitHub-only mode has no key to store and validates without one. If you chose Ed25519, the manifest contains only the public `ed25519:` value; the private `ed25519-secret:` value stays outside the repository.

## Validate and build a release {#release}

Set up a changelog section such as `## [1.0.0] - 2026-11-25`, with release notes for that version. Then run:

```sh
cyinstall manifest validate .cyinstaller/cyinstaller.json
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.0.0 --out out/v1.0.0
```

On Linux, run the Linux engine and use your Linux build folder, for example `dist/linux-x64`, with `--platform linux-x64` when selecting that target explicitly. A Windows engine cannot build a Linux setup by changing its file extension.

The output contains the payload, manifest, `update.json`, engine archive, offline/online setups and `SHA256SUMS.txt`. Signed modes also produce `update.json.sig`; GitHub-only mode does not. Inspect the output for your target platform and try the offline setup with demonstration data before publishing it.

## Build only a setup {#pack}

If the payload already exists:

```sh
cyinstall pack --manifest .cyinstaller/cyinstaller.json --payload DemoApp-1.0.0-win-x64.zip --version 1.0.0 --out DemoApp-1.0.0-win-x64-setup.exe
```

`pack --online` produces an online setup instead. It verifies the downloaded release against the policy embedded when the setup was built. A full release is usually easier to generate with `release`, which calculates asset hashes and adds the signature when enabled. Continue with [release publication](doc:publishing) and [application integration](doc:integration).

## Try the first offline installation {#first-install}

```steps
{"items": [{"title": "Open the generated offline setup", "body": "Use the setup in `out/v1.0.0` for your platform, as described in [installation](doc:install#start). Choose personal scope and a **new empty** test destination permitted by the manifest.", "result": "The wizard reaches its summary for the expected application and version.", "troubleshooting": "A nonempty directory is refused before legacy cleanup. Choose an empty destination; for existing users, follow [updater migration](doc:updater-migration#directory)."}, {"title": "Install and start the application", "body": "Complete the wizard and launch the installed application from the selected destination. Keep its data separate from production data.", "result": "The application starts and its installation contains `_cyinstall/` with the engine and installation metadata.", "troubleshooting": "If startup fails, check the application build and prerequisites. Keep the log and use [troubleshooting](doc:troubleshooting#diagnose)."}, {"title": "Verify the managed installation", "body": "Run the installed `_cyinstall/cyinstall.exe` on Windows, or `_cyinstall/cyinstall` on Linux, with `verify --app example.demo`, replacing the ID with yours.", "result": "The result identifies your installed application and reports its managed-file state. A clean, unchanged installation passes verification.", "troubleshooting": "For an unknown application, check `list`, the ID, the account/scope and that you launched the installed engine. Do not create a receipt by hand."}]}
```

## Prepare the next version {#next-release}

Change the application to `1.1.0`, rebuild its full platform folder, and add the matching changelog section. Keep the same application ID and verification policy; if already signing, keep its authorized key or use a supported rotation:

```sh
cyinstall release --manifest .cyinstaller/cyinstaller.json --changelog CHANGELOG.md --app-dir dist/win-x64 --version 1.1.0 --out out/v1.1.0 --previous out/v1.0.0/update.json
```

**Expected result:** a second coherent release is generated using the previous CyInstaller update manifest. This does not make it discoverable online. Next, [connect the application](doc:app-adoption), arrange [accessible release assets](doc:app-adoption#contract), then exercise [download and apply](doc:updates#walkthrough).
