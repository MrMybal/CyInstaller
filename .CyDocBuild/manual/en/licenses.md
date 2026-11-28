---
id: licenses
title: License and third-party components
description: MIT terms for CyInstaller and component license notices.
section: Reference
order: 400
revision: 3
previous: overview
next: license-notices
---

## Application license {#application}

CyInstaller is licensed under the MIT license. Copyright (c) 2026 Cyberalien. Retain the copyright and permission notice with redistributed copies. The full text is in the distributed `LICENSE` file and below.

```text
MIT License

Copyright (c) 2026 Cyberalien

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Components {#components}

| Library · source | License · terms | Use / scope |
| --- | --- | --- |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | [MIT](doc:license-notices#notice-nlohmann-json) | JSON parsing in the engine. |
| [miniz 3.0.2](https://github.com/richgel999/miniz) | [MIT](doc:license-notices#notice-miniz) | ZIP payload creation and extraction. |
| [Monocypher 4.0.2](https://monocypher.org) | [BSD-2-Clause OR CC0-1.0](doc:license-notices#notice-monocypher) | Ed25519 signing and verification; dual-license choice. |
| [CLI11 2.4.2](https://github.com/CLIUtils/CLI11) | [BSD-3-Clause](doc:license-notices#notice-cli11) | Command-line parsing in CLI and UI. |
| [CyUI 1.2.0 · pinned revision 14e1c6f](https://github.com/MrMybal/CyUI) | [MIT](doc:license-notices#notice-cyui) | Optional graphical interface and document views. |
| [Dear ImGui · bundled with CyUI](https://github.com/ocornut/imgui) | [MIT](doc:license-notices#notice-dear-imgui) | Graphical interface, using the pinned CyUI copy. |
| [md4c · bundled with CyUI](https://github.com/mity/md4c) | [MIT](doc:license-notices#notice-md4c) | Markdown release-note rendering in the UI. |
| [stb · bundled with CyUI](https://github.com/nothings/stb) | [MIT OR public domain](doc:license-notices#notice-stb) | Image handling and Linux capture support; component notices apply. |
| [SDL3 · pinned revision fa2c02b](https://github.com/libsdl-org/SDL) | [zlib](doc:license-notices#notice-sdl) | Linux graphical host only. |
| [cosign 3.1.4](https://github.com/sigstore/cosign) | [Apache-2.0](doc:license-notices#notice-cosign) | Optional external verifier, bundled only for Sigstore/cosign and KMS modes. |
| [doctest 2.4.11](https://github.com/doctest/doctest) | [MIT](doc:license-notices#notice-doctest) | Development tests; not linked into installed engine executables. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](doc:license-notices#notice-cydoc) | Local documentation reader and generation toolchain. |
| [marked 17.0.6](https://github.com/markedjs/marked) | [MIT](doc:license-notices#notice-marked) | Documentation Markdown compilation at build time. |
| [PrismJS 1.30.0](https://github.com/PrismJS/prism) | [MIT](doc:license-notices#notice-prismjs) | Documentation syntax highlighting at build time. |
| [esbuild 0.25.12](https://github.com/evanw/esbuild) | [MIT](doc:license-notices#notice-esbuild) | Documentation bundling at build time. |

System libraries such as Windows APIs, Linux libcurl, X11/Wayland and graphics drivers are provided by the target operating system and retain their respective terms. Dependency versions are pinned in the source build configuration or documentation lockfile. The table indexes the principal components; preserve the complete distributed notices and any notices within bundled components. [Read the full notices](doc:license-notices).
