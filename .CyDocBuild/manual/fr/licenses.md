---
id: licenses
title: Licence et composants tiers
description: Conditions MIT de CyInstaller et notices des composants.
section: Référence
order: 400
sourceRevision: 3
previous: overview
next: license-notices
---

## Licence de l’application {#application}

CyInstaller est sous licence MIT. Copyright (c) 2026 Cyberalien. Conservez le copyright et l’autorisation avec les copies redistribuées. Le texte intégral se trouve dans le fichier `LICENSE` distribué et ci-dessous.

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

## Composants {#components}

| Bibliothèque · sources | Licence · texte | Utilisation / périmètre |
| --- | --- | --- |
| [nlohmann/json 3.11.3](https://github.com/nlohmann/json) | [MIT](doc:license-notices#notice-nlohmann-json) | Lecture JSON du moteur. |
| [miniz 3.0.2](https://github.com/richgel999/miniz) | [MIT](doc:license-notices#notice-miniz) | Création et extraction des payloads ZIP. |
| [Monocypher 4.0.2](https://monocypher.org) | [BSD-2-Clause OR CC0-1.0](doc:license-notices#notice-monocypher) | Signature et vérification Ed25519 ; choix entre les deux licences. |
| [CLI11 2.4.2](https://github.com/CLIUtils/CLI11) | [BSD-3-Clause](doc:license-notices#notice-cli11) | Analyse des arguments dans la CLI et l’interface. |
| [CyUI 1.2.0 · révision épinglée 14e1c6f](https://github.com/MrMybal/CyUI) | [MIT](doc:license-notices#notice-cyui) | Interface graphique et vues de documents facultatives. |
| [Dear ImGui · fourni avec CyUI](https://github.com/ocornut/imgui) | [MIT](doc:license-notices#notice-dear-imgui) | Interface graphique avec la copie épinglée de CyUI. |
| [md4c · fourni avec CyUI](https://github.com/mity/md4c) | [MIT](doc:license-notices#notice-md4c) | Rendu Markdown des notes de version dans l’interface. |
| [stb · fourni avec CyUI](https://github.com/nothings/stb) | [MIT OR public domain](doc:license-notices#notice-stb) | Gestion des images et captures Linux ; notices propres aux composants. |
| [SDL3 · révision épinglée fa2c02b](https://github.com/libsdl-org/SDL) | [zlib](doc:license-notices#notice-sdl) | Hôte graphique Linux uniquement. |
| [cosign 3.1.4](https://github.com/sigstore/cosign) | [Apache-2.0](doc:license-notices#notice-cosign) | Vérificateur externe facultatif embarqué seulement pour les modes Sigstore/cosign et KMS. |
| [doctest 2.4.11](https://github.com/doctest/doctest) | [MIT](doc:license-notices#notice-doctest) | Tests de développement ; absent des exécutables du moteur installés. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](doc:license-notices#notice-cydoc) | Lecteur local et outillage de génération documentaire. |
| [marked 17.0.6](https://github.com/markedjs/marked) | [MIT](doc:license-notices#notice-marked) | Compilation Markdown du manuel lors de sa génération. |
| [PrismJS 1.30.0](https://github.com/PrismJS/prism) | [MIT](doc:license-notices#notice-prismjs) | Coloration du code lors de la génération du manuel. |
| [esbuild 0.25.12](https://github.com/evanw/esbuild) | [MIT](doc:license-notices#notice-esbuild) | Regroupement des scripts lors de la génération du manuel. |

Les bibliothèques système telles que les API Windows, libcurl Linux, X11/Wayland et les pilotes graphiques sont fournies par le système cible et conservent leurs conditions respectives. Les versions sont épinglées dans la configuration de compilation ou le fichier de verrouillage documentaire. Le tableau indexe les composants principaux ; conservez les notices distribuées complètes et celles des sous-composants embarqués. [Lire les notices intégrales](doc:license-notices).
