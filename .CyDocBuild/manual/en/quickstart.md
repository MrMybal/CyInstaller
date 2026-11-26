---
id: quickstart
title: Package your first application
description: Prepare a manifest, create signing keys and generate a complete local release.
section: Developers
order: 100
revision: 1
---

## Prepare the files {#prepare}

Build [CyInstaller](doc:build), then keep `cyinstall` and `cyinstall-ui` together. Build your application into a clean folder such as `dist/win-x64`. Its contents become the installation root; do not add another enclosing application folder. `_cyinstall/` and `_hooks/` are reserved engine paths.

Copy the manifest, workflow and changelog from the repository's `templates/` folder into your application repository. Adapt every application-specific field before using them. For a first local release, the manifest and changelog are sufficient; GitHub publication comes later.

## Establish identity and signing {#identity}

Choose a permanent lowercase `app.id`, such as `example.demo`. Keep it unchanged across versions and platforms of the same application. Set `app.name`, `app.publisher`, `source.github` and each platform's main executable. A source value such as `example/DemoApp` is illustrative: use your actual application's repository when publishing.

Generate a key pair in a private folder outside your source repository:

```sh
cyinstall keygen --out ../demo-signing-keys
```

Copy the generated public key from `publisher.pub` into `signing.publisher_key`. Keep `publisher.key` private and back it up. Do not paste a placeholder key into a release manifest. See [key management](doc:security#keys).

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
