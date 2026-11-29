# Local Studio releases

Studio's own manifest uses GitHub-only verification and a permanent application ID,
`cyberalien.cyinstallerstudio`. Keep that ID and repository stable across releases.
Its bundled `_cyinstall/` engine manages Studio; the sibling `cyinstall` and
`cyinstall-ui` executables are the tools used to package other applications.

For a packaging-only repair, reuse the validated executables from the same release after comparing their hashes with the published payload. `package_studio.py build` packages those inputs without compiling them. Preserve the application version and regenerate all affected assets and checksums.

The published 0.1.1 artifacts were built from commit `b214947`. Later setup/recovery fixes on `main` require rebuilding the engine and Studio from the current sources; a source or documentation push does not replace those published artifacts.

When application code changes, build fresh executables on each target OS. From the repository root, using Python 3.11+:

```powershell
cmake --build build --config Release --parallel
python tools/package_studio.py build --bin-dir build/bin/Release --out out/studio-win-x64
```

```sh
tools/build_linux_portable.sh build-portable
python3.11 tools/package_studio.py build --bin-dir build-portable/bin --out out/studio-linux-x64
```

The Linux packaging machine also needs `dpkg-deb` for Debian output. Match the
compiler build's architecture. The packaging command refuses nonempty output,
copies explicit inputs and includes the complete offline manual and notices.
It creates offline installers and portable/update assets without a signing key,
remote job or publication operation. Windows and `.run` installers allow a custom directory; native `.deb` packages keep
their fixed package-owned location. Portable projects belong in the preserved
`Projects/` directory or outside the application folder.

Copy the two native output directories to one machine, then assemble their metadata:

```powershell
python tools/package_studio.py merge out/studio-win-x64 out/studio-linux-x64 --engine build/bin/Release/cyinstall.exe --out out/studio-release
```

The assembler regenerates `update.json` for both platforms, retains the existing
`cyinstall-<platform>.zip` engine download names, includes the public schema/client
header and writes SHA-256 checksums. Publish **all** files in the resulting folder
together under `v<version>`. Studio is in development; that status is independent
of the release's GitHub prerelease flag.

The default destination is the public `MrMybal/CyInstaller` repository. Runtime
checks and downloads use anonymous requests without an embedded credential.
Publishing to a different repository with `--repo` is an initial distribution choice;
it is not a way to redirect an already installed copy.
