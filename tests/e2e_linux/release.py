"""End-to-end test of publication on Linux, in a sandbox: `cyinstall release` builds two complete
releases (package, engine, setup .run, online setup), the 1.0.0 setup installs silently, the 1.1.0
setup updates it, and the online setup installs from the releases folder (CYI_RELEASES_DIR).

    python3 release.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir /tmp/e2e
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import platform as _platform
import sys
import zipfile
from pathlib import Path

# Release files are named after the platform of the machine (linux-x64, linux-arm64).
PLAT = 'linux-arm64' if _platform.machine() in ('aarch64', 'arm64') else 'linux-x64'

failures = 0


def check(ok, message):
    global failures
    print(('  ok   ' if ok else '  FAIL ') + message, flush=True)
    if not ok:
        failures += 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cli', required=True)
    ap.add_argument('--sample-app', required=True)
    ap.add_argument('--work-dir', required=True)
    args = ap.parse_args()
    cli, work = Path(args.cli).resolve(), Path(args.work_dir).resolve()
    if work.exists():
        shutil.rmtree(work)
    sandbox, releases = work / 'sandbox', work / 'releases'
    sandbox.mkdir(parents=True)
    env = dict(os.environ, CYI_SANDBOX=str(sandbox), CYI_RELEASES_DIR=str(releases), LANG='C.UTF-8')

    def run(exe, *a):
        p = subprocess.run([str(exe), *a], env=env, capture_output=True, text=True, timeout=300)
        result = {}
        for line in p.stdout.splitlines():
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if obj.get('type') == 'result':
                result = obj
        if os.environ.get('CYI_E2E_VERBOSE') and p.returncode not in (0, 100):
            print(p.stdout, p.stderr)
        return p.returncode, result, p.stdout + p.stderr

    home = sandbox / 'home'
    install_dir = home / '.local/opt/Tool App'
    receipt = home / '.local/share/cyinstaller/apps/mrmybal.tool/receipt.json'

    code, r, _ = run(cli, '--json', 'keygen', '--out', str(work / 'keys'))
    repo = work / 'repo'
    (repo / '.cyinstaller/hooks').mkdir(parents=True)
    manifest = repo / '.cyinstaller/cyinstaller.json'
    manifest.write_text(json.dumps({
        'schema_version': 1,
        'app': {'id': 'mrmybal.tool', 'name': 'Tool App', 'publisher': 'CyberAlien', 'file_name': 'ToolApp'},
        'source': {'github': 'MrMybal/Tool'},
        'platforms': {'linux': {'archs': ['x64', 'arm64'], 'main_executable': 'bin/tool'}},
        'hooks': {'post_install': {'run': '{install_dir}/_hooks/post-install.sh', 'args': ['{home}/hook-marker.txt']}},
        'signing': {'publisher_key': r['public_key']},
    }), encoding='utf-8')
    (repo / '.cyinstaller/hooks/post-install.sh').write_text('#!/bin/sh\necho "$CYI_OPERATION;$CYI_VERSION" >> "$1"\n')
    changelog = repo / 'CHANGELOG.md'
    changelog.write_text('# Changelog\n\n## [1.1.0] - 2026-11-25\n- Better.\n\n## [1.0.0] - 2026-11-24\n- First.\n')

    def build(version):
        d = work / f'build-{version}'
        (d / 'bin').mkdir(parents=True)
        shutil.copy(args.sample_app, d / 'bin/tool')   # keeps the executable bit
        (d / 'readme.txt').write_text(f'v{version}\n')
        return d

    def release(version, *extra):
        out = releases / 'MrMybal/Tool' / f'v{version}'
        return out, run(cli, '--json', 'release', '--manifest', str(manifest), '--changelog', str(changelog), '--app-dir',
                        str(build(version)), '--version', version, '--out', str(out), '--key', str(work / 'keys/publisher.key'),
                        *extra)

    print('release')
    v100, (code, r, out) = release('1.0.0')
    check(code == 0, f'release 1.0.0 on Linux (code {code})')
    names = sorted(p.name for p in v100.iterdir())
    expected = sorted([f'ToolApp-1.0.0-{PLAT}.zip', f'ToolApp-1.0.0-{PLAT}-setup.run', f'ToolApp-{PLAT}-websetup.run',
                       f'cyinstall-{PLAT}.zip', 'cyinstaller.json', 'update.json', 'update.json.sig', 'SHA256SUMS.txt'])
    check(names == expected, 'every asset: ' + ', '.join(names))
    with zipfile.ZipFile(v100 / f'ToolApp-1.0.0-{PLAT}.zip') as z:
        modes = {i.filename: (i.external_attr >> 16) & 0o777 for i in z.infolist()}
        made_by = {i.filename: i.create_system for i in z.infolist()}
    check(modes.get('bin/tool') == 0o755 and modes.get('readme.txt') == 0o644 and made_by.get('bin/tool') == 3,
          f'the package keeps the Unix permissions {oct(modes.get("bin/tool", 0))}')
    check('_hooks/post-install.sh' in modes, 'hooks in _hooks/')
    with zipfile.ZipFile(v100 / f'cyinstall-{PLAT}.zip') as z:
        files = [i.filename for i in z.infolist()]
        ui_built = (cli.parent / 'cyinstall-ui').exists()
        check(files == (['cyinstall', 'cyinstall-ui'] if ui_built else ['cyinstall'])
              and all((i.external_attr >> 16) & 0o111 for i in z.infolist()),
              'engine archive: ' + ', '.join(files) + ', executable')
    u = json.loads((v100 / 'update.json').read_text())
    check(u['assets'][f'{PLAT}']['setup']['file'] == f'ToolApp-1.0.0-{PLAT}-setup.run', 'update.json lists the Linux setup')
    sums = dict(line.split('  ')[::-1] for line in (v100 / 'SHA256SUMS.txt').read_text().splitlines())
    check(all(hashlib.sha256((v100 / n).read_bytes()).hexdigest() == h for n, h in sums.items()), 'SHA256SUMS.txt matches')
    code, r, _ = run(cli, '--json', 'release', '--manifest', str(manifest), '--changelog', str(changelog), '--app-dir',
                     str(work / 'build-1.0.0'), '--version', '1.0.0', '--out', str(work / 'win'), '--platform', 'win-x64',
                     '--key', str(work / 'keys/publisher.key'))
    check(code == 2, f'a Windows release is refused on Linux (code {code})')

    print('setup')
    setup = v100 / f'ToolApp-1.0.0-{PLAT}-setup.run'
    check(os.access(setup, os.X_OK), 'the setup is executable')
    code, r, out = run(setup, '--json', '--silent')
    check(code == 0 and json.loads(receipt.read_text())['version'] == '1.0.0', f'the setup installs silently (code {code})')
    check(os.access(install_dir / 'bin/tool', os.X_OK), 'the program is executable')
    check((home / 'hook-marker.txt').read_text().strip() == 'install;1.0.0', 'the shipped hook ran')
    engine = install_dir / '_cyinstall/cyinstall'
    check(engine.stat().st_size == cli.stat().st_size, 'the engine copied is the clean one, not the setup with its package')
    code, r, _ = run(setup, '--json', '--silent')
    check(code == 18, f'the same setup again: already installed (code {code})')
    leftovers = [p for p in Path('/tmp').glob('cyinstall-setup*') if p.is_dir()]
    check(not leftovers, 'no extraction folder left')

    print('newer setup')
    v110, (code, r, _) = release('1.1.0', '--previous', str(v100 / 'update.json'), '--no-websetup')
    check(code == 0, f'release 1.1.0 (code {code})')
    code, r, _ = run(v110 / f'ToolApp-1.1.0-{PLAT}-setup.run', '--json', '--silent')
    check(code == 0 and json.loads(receipt.read_text())['version'] == '1.1.0' and (install_dir / 'readme.txt').read_text() == 'v1.1.0\n',
          f'the 1.1.0 setup updates the installation (code {code})')
    code, r, _ = run(setup, '--json', '--silent')
    check(code == 0 and r.get('status') == 'up_to_date' and json.loads(receipt.read_text())['version'] == '1.1.0',
          f'the older setup does not downgrade by itself (code {code})')
    code, r, _ = run(setup, '--json', '--silent', '--allow-downgrade')
    check(code == 0 and json.loads(receipt.read_text())['version'] == '1.0.0', f'... unless --allow-downgrade (code {code})')
    code, r, _ = run(cli, '--json', 'uninstall', '--app', 'mrmybal.tool', '--clean', '--yes')
    check(code == 0 and not install_dir.exists(), f'uninstalled (code {code})')

    print('online setup')
    code, r, _ = run(v100 / f'ToolApp-{PLAT}-websetup.run', '--json', '--silent')
    check(code == 0 and json.loads(receipt.read_text())['version'] == '1.1.0', f'the online setup installs the latest release (code {code})')
    code, r, _ = run(engine, '--json', 'check')
    check(code == 0 and r.get('status') == 'up_to_date', f'the installed engine: up to date (code {code})')
    code, r, _ = run(cli, '--json', 'uninstall', '--app', 'mrmybal.tool', '--clean', '--yes')

    print(f'{failures} check(s) failed' if failures else 'all checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
