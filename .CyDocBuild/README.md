# Documentation toolchain

Author English and French Markdown under `manual/`, with matching page IDs, explicit anchors and revision metadata. This workspace is separate from the human manual. The published reader is `../Documentation/Documentation.html`.

Node.js 22+ and npm are required to generate the manual. They are not needed to read it.

```sh
cd .CyDocBuild
npm ci
npm run build
npm run check
```

Both commands write the generated export. Edit sources, not `Documentation/DocData/data.js` or bundles. Ship the complete `Documentation/` folder. Keep this workspace, `node_modules/`, private fixtures and preview evidence out of release archives.

The pinned `vendor/cydoc-0.1.0.tgz` was packed from the official CyDoc checkout with `npm pack --ignore-scripts` after verifying its existing build. Do not replace it with the unrelated npm registry name. The lockfile records all generation dependencies.

`scripts/reference.py` refreshes the CLI and schema reference from this project's executable and JSON schemas. Run it from the project root with `python .CyDocBuild/scripts/reference.py --engine build/bin/Release/cyinstall.exe` after changing the CLI or schemas, then review both languages and rebuild.

`internal/` is ignored by Git and must contain only local previews, fixtures and validation evidence. Public images live in `assets/`; README images live in `../assets/screenshots/`.
