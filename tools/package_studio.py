"""Build native Studio installers/portable assets locally, or assemble their shared release."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / 'packaging/studio'


def run(executable, *args):
    subprocess.run([str(executable), *map(str, args)], check=True)


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def sums(folder):
    files = sorted(p for p in folder.iterdir() if p.is_file() and p.name != 'SHA256SUMS.txt')
    (folder / 'SHA256SUMS.txt').write_text(''.join(f'{digest(p)}  {p.name}\n' for p in files), encoding='utf-8', newline='\n')


def build(args):
    binaries = args.bin_dir.resolve()
    windows = os.name == 'nt'
    suffix = '.exe' if windows else ''
    engine = binaries / ('cyinstall' + suffix)
    version = re.search(r'\bVERSION\s+(\d+\.\d+\.\d+)', (ROOT / 'CMakeLists.txt').read_text())[1]
    info = subprocess.check_output([str(engine), '--json', 'info'], encoding='utf-8')
    architecture = next(json.loads(line)['arch'] for line in info.splitlines()
                        if json.loads(line).get('type') == 'result')
    native_platform = ('win-' if windows else 'linux-') + architecture
    platform = args.platform or native_platform
    if platform != native_platform:
        raise ValueError('Use the matching native engine and application binaries for each platform.')
    output = args.out.resolve()
    if output.exists() and any(output.iterdir()):
        raise ValueError('Release output must be empty; existing assets are never overwritten.')
    if output == binaries or binaries in output.parents:
        raise ValueError('Keep release output outside the binary input directory.')
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='studio-package-', dir=output.parent) as temporary:
        stage = Path(temporary)
        payload = stage / 'application'
        payload.mkdir()
        for name in ('CyInstallerStudio', 'cyinstall', 'cyinstall-ui'):
            source = binaries / (name + suffix)
            if not source.is_file():
                raise FileNotFoundError(source)
            shutil.copy2(source, payload / source.name)
        shutil.copy2(ROOT / 'LICENSE', payload / 'LICENSE')
        shutil.copy2(ROOT / 'src/studio/BUNDLE-README.txt', payload / 'README.txt')
        shutil.copytree(ROOT / 'licenses', payload / 'licenses')
        shutil.copytree(ROOT / 'Documentation', payload / 'Documentation')
        (payload / 'templates').mkdir()
        shutil.copy2(ROOT / 'templates/.github/workflows/sign-release.yml', payload / 'templates/sign-release.yml')
        manifest = json.loads((CONFIG / 'cyinstaller.json').read_text(encoding='utf-8'))
        manifest['source']['github'] = args.repo
        manifest_file = stage / 'cyinstaller.json'
        manifest_file.write_text(json.dumps(manifest, indent=2, ensure_ascii=False)+'\n', encoding='utf-8', newline='\n')
        assets = stage / 'assets'
        assets.mkdir()
        shutil.copy2(ROOT / 'assets/cyinstaller.ico', assets / 'cyinstaller.ico')
        shutil.copy2(ROOT / 'LICENSE', assets / 'LICENSE.txt')
        run(engine, 'manifest', 'validate', manifest_file)
        command = ['release', '--manifest', manifest_file, '--changelog', CONFIG / 'CHANGELOG.md',
                   '--app-dir', payload, '--version', version, '--platform', platform, '--out', output,
                   '--no-websetup']
        if args.previous:
            command.extend(['--previous', args.previous.resolve()])
        run(engine, *command)
    print(f'Studio {version}: {platform} assets in {output}')


def merge(args):
    output = args.out.resolve()
    if output.exists() and any(output.iterdir()):
        raise ValueError('Combined output must be empty.')
    output.mkdir(parents=True, exist_ok=True)
    manifests, versions, platforms = set(), set(), set()
    for directory in args.inputs:
        metadata = json.loads((directory / 'update.json').read_text(encoding='utf-8'))
        if metadata['app_id'] != 'cyberalien.cyinstallerstudio' or metadata['signing'] != {'mode': 'github'}:
            raise ValueError('Inputs must be GitHub-only Studio releases.')
        versions.add(metadata['version'])
        manifests.add((directory / 'cyinstaller.json').read_bytes())
        incoming = set(metadata['assets'])
        if platforms & incoming:
            raise ValueError('Duplicate platform input.')
        platforms |= incoming
    if len(versions) != 1 or len(manifests) != 1 or not {'win-x64', 'linux-x64'} <= platforms:
        raise ValueError('Both native platforms must share the exact version and manifest.')
    for directory in args.inputs:
        for source in directory.iterdir():
            if source.name in ('update.json', 'SHA256SUMS.txt'):
                continue
            if not source.is_file() or source.suffix == '.sig':
                raise ValueError(f'Unexpected asset: {source.name}')
            target = output / source.name
            if target.exists():
                if digest(source) != digest(target):
                    raise ValueError(f'Asset collision: {source.name}')
            else:
                shutil.copy2(source, target)
    engine = args.engine.resolve()
    run(engine, 'release-manifest', '--manifest', output / 'cyinstaller.json', '--changelog', CONFIG / 'CHANGELOG.md',
        '--version', next(iter(versions)), '--assets', output)
    metadata = json.loads((output / 'update.json').read_text(encoding='utf-8'))
    if set(metadata['assets']) != platforms:
        raise ValueError('Combined metadata lost a platform.')
    # Keep and verify the existing engine download names used by application packaging.
    for platform in sorted(platforms):
        if metadata['assets'][platform]['engine']['file'] != f'cyinstall-{platform}.zip':
            raise ValueError('Unexpected engine archive name.')
        for asset in metadata['assets'][platform].values():
            if isinstance(asset, dict) and 'file' in asset:
                file = output / asset['file']
                if file.stat().st_size != asset['size'] or digest(file) != asset['sha256']:
                    raise ValueError(f'Invalid combined asset: {file.name}')
    shutil.copy2(ROOT / 'schema/cyinstaller.schema.json', output / 'cyinstaller.schema.json')
    shutil.copy2(ROOT / 'client/cyinstall_client.hpp', output / 'cyinstall_client.hpp')
    sums(output)
    print(f'Combined Studio release: {", ".join(sorted(platforms))}; {len(list(output.iterdir()))} assets.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    native = commands.add_parser('build', help='Package the current native platform using freshly built executables.')
    native.add_argument('--bin-dir', required=True, type=Path)
    native.add_argument('--out', required=True, type=Path)
    native.add_argument('--platform', choices=['win-x64', 'linux-x64', 'linux-arm64'])
    native.add_argument('--repo', default='MrMybal/CyInstaller')
    native.add_argument('--previous', type=Path)
    native.set_defaults(handler=build)
    combined = commands.add_parser('merge', help='Assemble matching Windows/Linux assets and regenerate update.json.')
    combined.add_argument('inputs', nargs='+', type=Path)
    combined.add_argument('--engine', required=True, type=Path)
    combined.add_argument('--out', required=True, type=Path)
    combined.set_defaults(handler=merge)
    args = parser.parse_args()
    args.handler(args)


if __name__ == '__main__':
    main()
