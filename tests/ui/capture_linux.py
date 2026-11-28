"""Interface test on Linux, in a sandbox and a virtual display (xvfb-run): `cyinstall release` builds two
releases whose .run setups carry cyinstall-ui, then the interface goes through every page on its own
(--capture-dir), taking a PNG of each one. Same scenarios as capture.ps1 on Windows: install, modify,
repair, update window, update from a newer setup, uninstall, silent setup.

    xvfb-run -a python3 capture_linux.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir /tmp/ui
"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import platform as _platform
import sys
import zlib
from pathlib import Path

# Release files are named after the platform of the machine (linux-x64, linux-arm64).
PLAT = 'linux-arm64' if _platform.machine() in ('aarch64', 'arm64') else 'linux-x64'

failures = 0


def check(ok, message):
    global failures
    print(('  ok   ' if ok else '  FAIL ') + message, flush=True)
    if not ok:
        failures += 1


def png_ok(path):
    """A real picture: a PNG of the window's size whose pixels are not all the same."""
    data = path.read_bytes()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        return False
    width, height = struct.unpack('>II', data[16:24])
    idat, pos = b'', 8
    while pos < len(data):
        length, kind = struct.unpack('>I4s', data[pos:pos + 8])
        if kind == b'IDAT':
            idat += data[pos + 8:pos + 8 + length]
        pos += 12 + length
    pixels = zlib.decompress(idat)
    return width >= 600 and height >= 400 and len(set(pixels[1:4096 * 4])) > 8


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cli', required=True)
    ap.add_argument('--sample-app', required=True)
    ap.add_argument('--work-dir', required=True)
    ap.add_argument('--lang', default='fr')
    args = ap.parse_args()
    cli, work = Path(args.cli).resolve(), Path(args.work_dir).resolve()
    if not os.environ.get('DISPLAY') and not os.environ.get('WAYLAND_DISPLAY'):
        print('no display: run under xvfb-run')
        return 1
    if not (cli.parent / 'cyinstall-ui').exists():
        print('cyinstall-ui is not built')
        return 1
    if work.exists():
        shutil.rmtree(work)
    sandbox, releases, shots = work / 'sandbox', work / 'releases', work / 'shots'
    sandbox.mkdir(parents=True)
    shots.mkdir()
    env = dict(os.environ, CYI_SANDBOX=str(sandbox), CYI_RELEASES_DIR=str(releases), CYI_TEST_NO_ELEVATION='1',
               LANG='C.UTF-8')

    def run(exe, *a, timeout=300):
        p = subprocess.run([str(exe), *a], env=env, capture_output=True, text=True, timeout=timeout)
        result = {}
        for line in p.stdout.splitlines():
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if obj.get('type') == 'result':
                result = obj
        if os.environ.get('CYI_E2E_VERBOSE') and p.returncode != 0:
            print(p.stdout, p.stderr)
        return p.returncode, result

    def gui(exe, *a, timeout=180):
        return run(exe, '--lang', args.lang, *a, timeout=timeout)[0]

    def pictures(name):
        files = sorted((shots / name).glob('*.png'))
        return files, all(png_ok(f) for f in files)

    app_id = 'mrmybal.demo'
    home = sandbox / 'home'
    install_dir = home / '.local/opt/Demo App'
    receipt = home / f'.local/share/cyinstaller/apps/{app_id}/receipt.json'

    def version():
        return json.loads(receipt.read_text())['version'] if receipt.exists() else None

    # --- a demo application --------------------------------------------------------------------
    code, r = run(cli, '--json', 'keygen', '--out', str(work / 'keys'))
    repo = work / 'DemoApp'
    (repo / '.cyinstaller').mkdir(parents=True)
    (repo / '.cyinstaller/LICENSE.txt').write_text(
        'MIT License\n\nCopyright (c) 2026 CyberAlien\n\nPermission is hereby granted, free of charge, to any person '
        'obtaining a copy of this software.\n\nTHE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.\n')
    manifest = repo / '.cyinstaller/cyinstaller.json'
    manifest.write_text(json.dumps({
        'schema_version': 1,
        'app': {'id': app_id, 'name': 'Demo App', 'publisher': 'CyberAlien', 'file_name': 'DemoApp',
                'description': {'en': 'A demonstration application for CyInstaller.',
                                'fr': 'Une application de démonstration pour CyInstaller.'},
                'license': 'LICENSE.txt'},
        'source': {'github': 'MrMybal/DemoApp'},
        'platforms': {'linux': {'archs': ['x64', 'arm64'], 'main_executable': 'bin/demo'}},
        'install': {'launch_after_install': True},
        'paths': {'extra': [{'path': '{options.projects_dir}', 'category': 'user_files'}]},
        'components': [
            {'id': 'core', 'label': 'Demo App', 'required': True, 'files': ['**']},
            {'id': 'examples', 'label': {'en': 'Examples', 'fr': 'Exemples'},
             'description': {'en': 'Sample projects.', 'fr': "Projets d'exemple."}, 'files': ['examples/**']},
            {'id': 'plugins', 'label': 'Plugins', 'default': False, 'files': ['plugins/**']},
        ],
        'options': [
            {'id': 'projects_dir', 'type': 'path', 'label': {'en': 'Projects folder', 'fr': 'Dossier des projets'},
             'default': '{documents}/Demo App', 'create': True},
            {'id': 'theme', 'type': 'choice', 'label': {'en': 'Theme', 'fr': 'Thème'}, 'default': 'dark',
             'choices': [{'value': 'dark', 'label': {'en': 'Dark', 'fr': 'Sombre'}},
                         {'value': 'light', 'label': {'en': 'Light', 'fr': 'Clair'}}]},
            {'id': 'port', 'type': 'int', 'label': {'en': 'Local server port', 'fr': 'Port du serveur local'},
             'default': 8080, 'min': 1024, 'max': 65535, 'page': 'advanced'},
        ],
        'option_pages': [{'id': 'advanced', 'title': {'en': 'Advanced', 'fr': 'Avancé'}, 'collapsed': True}],
        'integration': {'shortcuts': [{'location': 'start_menu', 'name': '{app.name}', 'target': '{install_dir}/bin/demo'}]},
        'update': {'channels': ['stable', 'beta']},
        'signing': {'publisher_key': r['public_key']},
    }), encoding='utf-8')
    changelog = repo / 'CHANGELOG.md'
    changelog.write_text('# Changelog\n\n## [1.1.0] - 2026-11-25\n<!-- cyinstaller: severity=recommended security=true -->\n'
                         '### Added\n- **Export** to PDF and PNG.\n- New *dark* theme.\n\n### Fixed\n'
                         '- Crash when opening large projects.\n\n## [1.0.0] - 2026-11-24\n- First release.\n')

    def release(ver, *extra):
        d = work / f'build-{ver}'
        for sub in ('bin', 'examples', 'plugins'):
            (d / sub).mkdir(parents=True)
        shutil.copy(args.sample_app, d / 'bin/demo')
        (d / 'readme.txt').write_text(f'Demo App {ver}\n')
        (d / 'examples/hello.demo').write_text('hello\n')
        (d / 'plugins/extra.so').write_text('plugin\n')
        out = releases / 'MrMybal/DemoApp' / f'v{ver}'
        code, _ = run(cli, '--json', 'release', '--manifest', str(manifest), '--changelog', str(changelog), '--app-dir', str(d),
                      '--version', ver, '--out', str(out), '--key', str(work / 'keys/publisher.key'), '--no-websetup', *extra)
        return out, code

    print('release')
    v100, code = release('1.0.0')
    setup100 = v100 / f'DemoApp-1.0.0-{PLAT}-setup.run'
    check(code == 0 and setup100.exists(), f'release 1.0.0 with its setup (code {code})')

    # --- install (every page) ------------------------------------------------------------------
    print('install wizard')
    code = gui(setup100, '--capture-dir', str(shots / '1-install'))
    check(code == 0, f'the .run setup installs through the wizard (code {code})')
    check((install_dir / 'bin/demo').exists() and version() == '1.0.0', 'application installed')
    check((install_dir / '_cyinstall/cyinstall-ui').exists(), 'the interface is copied into _cyinstall')
    files, good = pictures('1-install')
    check(len(files) >= 7 and good, f'a screenshot of every page ({len(files)})')
    check((home / '.local/share/applications').exists() and any((home / '.local/share/applications').glob('*.desktop')),
          'the menu entry was created')

    # --- maintenance ---------------------------------------------------------------------------
    print('maintenance')
    code = gui(setup100, '--capture-dir', str(shots / '2-modify'), '--choice', 'modify')
    check(code == 0, f'modify from the setup (code {code})')
    (install_dir / 'readme.txt').unlink()
    code = gui(install_dir / '_cyinstall/cyinstall-ui', 'maintenance', '--app', app_id, '--capture-dir', str(shots / '3-repair'),
               '--choice', 'repair')
    check(code == 0 and (install_dir / 'readme.txt').exists(), f'repair from the installed interface restored the file (code {code})')
    if code != 0:   # the same repair on the command line tells why
        print('       cyinstall repair:', run(cli, '--json', 'repair', '--app', app_id)[1].get('message'))

    # --- update window -------------------------------------------------------------------------
    print('update window')
    v110, code = release('1.1.0', '--previous', str(v100 / 'update.json'))
    check(code == 0, f'release 1.1.0 (code {code})')
    code = gui(install_dir / '_cyinstall/cyinstall-ui', 'update', 'ui', '--app', app_id, '--capture-dir', str(shots / '4-update'))
    check(code == 0 and version() == '1.1.0', f'the update window installed 1.1.0 (code {code})')
    files, good = pictures('4-update')
    check(len(files) >= 2 and good, f'screenshots of the update window ({len(files)})')

    run(cli, '--json', 'rollback', '--app', app_id)
    check(version() == '1.0.0', 'rolled back to 1.0.0')
    code = gui(v110 / f'DemoApp-1.1.0-{PLAT}-setup.run', '--capture-dir', str(shots / '5-upgrade'), '--choice', 'upgrade')
    check(code == 0 and version() == '1.1.0', f'a newer setup updates without network (code {code})')

    # --- uninstall -----------------------------------------------------------------------------
    print('uninstall')
    code = gui(v110 / f'DemoApp-1.1.0-{PLAT}-setup.run', '--capture-dir', str(shots / '6-uninstall'), '--choice', 'clean')
    check(code == 0 and not install_dir.exists(), f'complete uninstallation from the setup (code {code})')

    print('silent setup')
    code, _ = run(setup100, '--silent', '--set', 'theme=light')
    check(code == 0 and (install_dir / 'bin/demo').exists(), f'--silent installs in the terminal, without a window (code {code})')
    run(cli, '--json', 'uninstall', '--app', app_id, '--clean', '--yes')

    print('no window')
    saved = dict(env)
    env['DISPLAY'] = ':9876'   # no server there: the window cannot open
    # Exercise an unavailable X11 display, not SDL's direct KMS/DRM console fallback.
    env['SDL_VIDEO_DRIVER'] = 'x11'
    env.pop('WAYLAND_DISPLAY', None)
    # Nor the default Wayland socket of the session (wayland-0 in XDG_RUNTIME_DIR, as under WSLg):
    # without this, a real window opens and waits for somebody to click.
    no_runtime = work / 'no-runtime'
    no_runtime.mkdir(mode=0o700, exist_ok=True)
    env['XDG_RUNTIME_DIR'] = str(no_runtime)
    code, _ = run(setup100)
    env.clear()
    env.update(saved)
    check(code == 0 and (install_dir / 'bin/demo').exists(), f'a window that cannot open: the setup goes on in the terminal (code {code})')
    run(cli, '--json', 'uninstall', '--app', app_id, '--clean', '--yes')
    leftovers = [p for p in Path('/tmp').glob('cyinstall-setup*') if p.is_dir()]
    check(not leftovers, 'no extraction folder left')

    every = sorted(shots.rglob('*.png'))
    check(all(png_ok(f) for f in every), f'{len(every)} screenshots, all real pictures')
    print(f'screenshots: {shots}')
    print(f'{failures} check(s) failed' if failures else 'all checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
