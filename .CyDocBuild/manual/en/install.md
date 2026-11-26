---
id: install
title: Install an application
description: Follow the setup wizard and choose the installation scope, files and settings.
section: Manual
parent: overview
order: 10
revision: 1
---

## Start the setup {#start}

Use the setup supplied by the application's publisher for your operating system and architecture. An offline setup contains its payload. An online setup downloads the signed release and needs a network connection.

On Windows, open the `-setup.exe` or `-websetup.exe` file. On Linux, give the `.run` file execute permission and start it:

```sh
chmod +x ./DemoApp-1.0.0-linux-x64-setup.run
./DemoApp-1.0.0-linux-x64-setup.run
```

A Linux setup uses the graphical wizard when a desktop is available and the console otherwise. Run a per-user installation as your normal account. Choose the shared scope in the wizard when the publisher supports it; elevation is requested when needed.

## Follow the pages {#wizard}

1. Read the welcome page and the application license, when supplied.
2. Review prerequisites. Some are optional; a required missing prerequisite must be installed before continuing.
3. Select the installation folder and scope. The publisher can restrict these choices.
4. Choose optional components and application settings. Required components remain selected.
5. Review the summary, then start the installation. Administrator approval may be needed for a shared installation or a prerequisite.
6. On the finish page, open the application if that choice is offered.

```image
{"id":"wizard-options","src":"assets/wizard-options-en.png","alt":"The real CyInstaller wizard displaying settings for Demo App","controls":"minimal"}
```

These images show a demonstration application. The available pages and settings come from the publisher's manifest, so another application can have a shorter wizard.

## Restart requests {#restart}

If a prerequisite requires a restart before installation can continue, the setup saves the answers and registers a continuation at the next sign-in. Restart, sign in with the same account and let that setup continue. A successful operation that requires a restart returns code `101` in the command-line interface; this is a success status with an additional action.

## Silent installation {#silent}

For managed deployment, use the publisher's setup with explicit answers:

```powershell
.\DemoApp-1.0.0-win-x64-setup.exe --silent --install-prereqs --options answers.json
```

```sh
./DemoApp-1.0.0-linux-x64-setup.run --silent --install-prereqs --options answers.json
```

Prepare `answers.json` with the fields described in [options and components](doc:options#answers). Silent mode does not make an unsupported folder, invalid answer or denied elevation valid. For diagnosis, retain the exit code and use `--log`.

After installation, see [maintenance](doc:maintenance) and [updates](doc:updates).
