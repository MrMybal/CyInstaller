# Local Studio releases

Studio's own manifest uses GitHub-only verification and a permanent application ID,
`cyberalien.cyinstallerstudio`. Keep that ID and repository stable across releases.
Its bundled `_cyinstall/` engine manages Studio; the sibling `cyinstall` and
`cyinstall-ui` executables are the tools used to package other applications.

Build fresh executables on each target OS. From the repository root, using Python 3.11+:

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
remote job or publication operation. Portable projects belong in the preserved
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

The default destination is `MrMybal/CyInstaller`. While it is private, users with
access can download installers and portable archives manually. Runtime checks and
updates use anonymous requests and become available when the repository is public.
Publishing to a different repository with `--repo` is an initial distribution choice;
it is not a way to redirect an already installed copy.
