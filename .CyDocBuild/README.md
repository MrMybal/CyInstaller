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

`scripts/finalize-export.mjs` supplies the host application's HTML title, description, initial locale and icon from the existing logo, then copies the complete notices and standalone guides. Keep this customization in the build inputs rather than editing the generated HTML.

The build also exports a complete standalone English/French application implementation and updater migration guide under `Documentation/DocData/guides/`. Its canonical sources are `manual/en/app-adoption.md`, `manual/en/updater-migration.md` and their French translations. `scripts/export-guides.mjs` preserves explicit links and converts their flow diagrams to Mermaid for Markdown readers; edit the canonical pages and rebuild both formats together.

The pinned `vendor/cydoc-0.2.0.tgz` was built locally from official CyDoc commit `9837f815cdaa67e3206f68e15d04f4700f040dbf` with `npm ci` and `npm run build`, then packed with `npm pack --ignore-scripts`. Do not replace this archive with the unrelated npm registry name. The lockfile records its integrity and generation dependencies. CyInstaller's own version remains `0.1.0`.

Before future updates, read the installed `ai/README.md`, `ai/UPDATE.md`, `ai/INTEGRATION.md` and `ai/AUTHORING.md`. English/French pages share IDs, anchors, parents and reading-path destinations. `previous`/`next` define separate user and developer journeys without changing routes. References use `kind: api`; illustrated task pages remain guides. Static diagrams need no graph module; only the image reader is enabled for the real screenshots.

Assistant guidance belongs in the generated `Documentation/DocAI.md`, outside human navigation/search. Keep tooling and verification records here or in ignored `internal/`, never in `manual/`. Update English `revision` and French `sourceRevision` together after reviewing both editions.

Open `Documentation.html` directly as a local file with the complete `DocData/` beside it. No web server is needed. Check both languages, tree, reading paths, search/filters, deep links, screenshots and diagram enlargement. Verify a fresh export for distribution: a rebuild does not automatically remove all old copied assets. There is no existing application F1/manual launcher to redirect; README and technical-document links provide help entry points. Release packaging already includes the complete `Documentation/` tree.

`scripts/reference.py` refreshes the CLI and schema reference from this project's executable and JSON schemas. Run it from the project root with `python .CyDocBuild/scripts/reference.py --engine build/bin/Release/cyinstall.exe` after changing the CLI or schemas, then review both languages and rebuild.

`internal/` is ignored by Git and must contain only local previews, fixtures and validation evidence. Public images live in `assets/`; README images live in `../assets/screenshots/`.
