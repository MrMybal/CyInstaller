---
id: build
title: Build CyInstaller from source
description: Compile the engine and graphical interface on Windows or Linux.
section: Developers
parent: quickstart
order: 160
revision: 3
previous: quickstart
next: quickstart#prepare
---

## Requirements {#requirements}

Use CMake 3.24 or newer and a C++20 compiler. CMake downloads pinned dependencies and verifies their archive SHA-256 values. The first configure therefore needs network access unless those dependencies are already available.

Use `-DCYI_BUILD_UI=OFF -DCYI_BUILD_STUDIO=OFF` for a console-only build. `CYI_BUILD_TESTS=OFF` omits the project tests. The CLI, graphical updater and Studio share the same core, with native operating-system services selected at build time.

## Windows x64 {#windows}

Install Visual Studio 2022 with Desktop development with C++. From the source root:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The executables are `build/bin/Release/CyInstallerStudio.exe`, `cyinstall.exe` and `cyinstall-ui.exe`. Keep all three together to use Studio and generate setups. Run `cmake --build build --config Release --target studio_bundle` to create the Studio ZIP under `build/studio-dist/`. The C++ runtime is linked statically. The graphical host uses DirectX 11, with WARP available for rendering without a hardware GPU.

## Linux {#linux}

Use GCC 13+ or a compatible Clang toolchain, Ninja and Python 3 for test scripts. The UI needs SDL3's X11/Wayland development prerequisites. On Debian/Ubuntu, the relevant packages include:

```sh
sudo apt install build-essential cmake ninja-build python3 libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols libegl1-mesa-dev libgl1-mesa-dev libdrm-dev libgbm-dev libdecor-0-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

SDL3 is fetched and linked statically. `build/bin/CyInstallerStudio`, `cyinstall` and `cyinstall-ui` use the host architecture. Keep them together and run `cmake --build build --target studio_bundle` to create the Studio ZIP under `build/studio-dist/`. HTTPS requires the distribution's runtime libcurl. X11/Wayland/OpenGL are loaded through SDL3 as needed; static C++ runtime linking does not remove every operating-system dependency.

A native build inherits its host's glibc requirements. Generating a portable application archive does not lower those binary requirements; use the release build below when targeting glibc 2.28.

To generate `.deb` application installers, also install `dpkg-deb` (the `dpkg` package). The optional publisher APT repository configuration additionally needs `gpg` to validate its OpenPGP public key. Neither tool is needed to generate `.run` installers. Packaging does not lower the application or engine binary’s glibc requirements; see [Linux formats](doc:publishing#linux-packages).

## Portable Linux release builds {#portable}

```sh
tools/build_linux_portable.sh build-portable
tools/build_linux_portable.sh build-portable-arm64 arm64
```

These scripts use an AlmaLinux 8 container with GCC 13 to target glibc 2.28. Podman or Docker is required. Building arm64 on x64 also needs configured user-mode emulation and is slower. `tools/check_linux_binary.py` checks the resulting dependency and glibc requirements; actual deployment still needs testing on the intended distribution.

## Developer checks {#checks}

The focused `e2e_regressions` CTest scenario covers prepared offline updates, receipt recovery, component changes, retained custom registry integrations and cache revalidation. It uses a dedicated sandbox directory. The optional real CyMD portable scenario is described in `tests/e2e_linux/REAL_APP.md`; it requires a real application build and is not a substitute for the engine tests.

CTest contains unit, end-to-end and interface tests. Linux's real machine-scope test is opt-in and belongs in a disposable machine. `CYI_SANDBOX` redirects application test files and Windows integration state into test locations.

```sh
python -m pip install pyyaml jsonschema
python tools/check_schema.py --engine build/bin/Release/cyinstall.exe
```

Use the matching engine path on Linux. This validates workflow and schema contracts, including manifest examples and generated answer/update formats. Third-party component notices are listed in [licenses](doc:licenses).
