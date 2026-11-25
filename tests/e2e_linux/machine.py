"""Machine-wide installation on Linux, for real: no sandbox, real pkexec, real package manager.
Run as a normal user who may use pkexec without a password (a throwaway virtual machine), for example
with /etc/polkit-1/rules.d/49-cyinstaller-tests.rules:

    polkit.addRule(function(action, subject) {
      if (action.id == "org.freedesktop.policykit.exec" && subject.user == "<user>") return polkit.Result.YES;
    });

It installs into /opt, /usr/local, /var/lib/cyinstaller and installs the package "hello" with apt,
then removes everything. Registered in CTest only with -DCYI_TEST_MACHINE=ON.

    python3 machine.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir /tmp/machine
"""
import argparse
import json
import os
import shutil
import signal
import subprocess
import platform as _platform
import sys
import time
from pathlib import Path

# Release files are named after the platform of the machine (linux-x64, linux-arm64).
PLAT = 'linux-arm64' if _platform.machine() in ('aarch64', 'arm64') else 'linux-x64'

failures = 0
APP = 'mrmybal.machinedemo'
OPT = Path('/opt/Machine Demo')
STATE = Path('/var/lib/cyinstaller/apps') / APP
MENU = Path('/usr/local/share/applications')
BIN = Path('/usr/local/bin/mdemo-tool')


def check(ok, message):
    global failures
    print(('  ok   ' if ok else '  FAIL ') + message, flush=True)
    if not ok:
        failures += 1


def root_run(*cmd):
    return subprocess.run(['pkexec', *cmd], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=600)


def package_installed(name):
    p = subprocess.run(['dpkg-query', '-W', '-f=${Status}', name], capture_output=True, text=True)
    return p.returncode == 0 and p.stdout.endswith(' installed')


def owned_by_root(path):
    return path.exists() and path.stat().st_uid == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cli', required=True)
    ap.add_argument('--sample-app', required=True)
    ap.add_argument('--work-dir', required=True)
    args = ap.parse_args()
    cli, work = Path(args.cli).resolve(), Path(args.work_dir).resolve()
    ui = cli.parent / 'cyinstall-ui'
    if os.geteuid() == 0:
        print('run as a normal user: the test checks that pkexec asks for the rights')
        return 1
    if not shutil.which('pkexec') or root_run('/bin/true').returncode != 0:
        print('pkexec is missing or asks for a password (see the header of this file)')
        return 1
    if not shutil.which('apt-get'):
        print('this test installs a package with apt')
        return 1
    home = Path.home()

    def cleanup():
        if package_installed('hello'):
            root_run('apt-get', 'remove', '-y', '-q', 'hello')
        for p in (OPT, STATE, Path('/var/lib/cyinstaller/apps') / APP):
            if p.exists():
                root_run('rm', '-rf', str(p))

    cleanup()
    if work.exists():
        shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    for p in (home / 'Desktop/Machine Demo.desktop', home / 'Documents/Machine Demo'):
        if p.is_dir():
            shutil.rmtree(p, ignore_errors=True)
        elif p.exists():
            p.unlink()
    env = dict(os.environ, LANG='C.UTF-8')
    for k in ('CYI_SANDBOX', 'CYI_TEST_NO_ELEVATION', 'CYI_RELEASES_DIR'):
        env.pop(k, None)

    def run(exe, *a, timeout=900):
        p = subprocess.run([str(exe), *a], env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=timeout)
        result = {}
        for line in p.stdout.splitlines():
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if obj.get('type') == 'result':
                result = obj
        if os.environ.get('CYI_E2E_VERBOSE') and p.returncode != 0:
            print(p.stdout[-3000:], p.stderr[-3000:])
        return p.returncode, result

    def receipt():
        f = STATE / 'receipt.json'
        return json.loads(f.read_text()) if f.exists() else None

    # --- an application with a real prerequisite --------------------------------------------------
    code, r = run(cli, '--json', 'keygen', '--out', str(work / 'keys'))
    repo = work / 'repo'
    (repo / '.cyinstaller').mkdir(parents=True)
    manifest = repo / '.cyinstaller/cyinstaller.json'
    manifest.write_text(json.dumps({
        'schema_version': 1,
        'app': {'id': APP, 'name': 'Machine Demo', 'publisher': 'CyberAlien', 'file_name': 'MachineDemo'},
        'source': {'github': 'MrMybal/MachineDemo'},
        'platforms': {'linux': {'archs': ['x64', 'arm64'], 'main_executable': 'bin/mdemo'}},
        'install': {'scopes': ['user', 'machine']},
        'options': [{'id': 'projects_dir', 'type': 'path', 'label': 'Projects', 'default': '{documents}/Machine Demo', 'create': True}],
        'prerequisites': [{'id': 'hello', 'definition': {'name': 'GNU Hello', 'detect': [{'type': 'package'}],
                                                         'source': {'type': 'system_package', 'packages': {'apt': 'hello'}}}}],
        'integration': {
            'shortcuts': [{'location': 'start_menu', 'name': '{app.name}', 'target': '{install_dir}/bin/mdemo'},
                          {'location': 'desktop', 'name': '{app.name}', 'target': '{install_dir}/bin/mdemo'}],
            'file_associations': [{'extension': '.mdemo', 'prog_id': 'MrMybal.MachineDemo', 'description': 'Machine demo file',
                                   'command': '"{install_dir}/bin/mdemo" "%1"'}],
            'path_env': {'dirs': ['{install_dir}/tools']},
        },
        'signing': {'publisher_key': r['public_key']},
    }), encoding='utf-8')
    changelog = repo / 'CHANGELOG.md'
    changelog.write_text('# Changelog\n\n## [1.1.0] - 2026-11-25\n- Better.\n\n## [1.0.0] - 2026-11-24\n- First.\n')

    def release(ver, *extra):
        d = work / f'build-{ver}'
        (d / 'bin').mkdir(parents=True)
        (d / 'tools').mkdir()
        shutil.copy(args.sample_app, d / 'bin/mdemo')
        (d / 'tools/mdemo-tool').write_text('#!/bin/sh\necho mdemo-tool\n')
        (d / 'tools/mdemo-tool').chmod(0o755)
        (d / 'readme.txt').write_text(f'Machine Demo {ver}\n')
        out = work / 'releases' / f'v{ver}'
        code, _ = run(cli, '--json', 'release', '--manifest', str(manifest), '--changelog', str(changelog), '--app-dir', str(d),
                      '--version', ver, '--out', str(out), '--key', str(work / 'keys/publisher.key'), '--no-websetup', *extra)
        return out, code

    v100, code = release('1.0.0')
    check(code == 0, f'release 1.0.0 (code {code})')
    v110, code = release('1.1.0', '--previous', str(v100 / 'update.json'))
    check(code == 0, f'release 1.1.0 (code {code})')

    # --- install for all users: pkexec, then apt-get ---------------------------------------------
    print('install --scope machine (pkexec)')
    code, r = run(cli, '--json', 'install', '--manifest', str(manifest), '--payload', str(v100 / f'MachineDemo-1.0.0-{PLAT}.zip'),
                  '--version', '1.0.0', '--scope', 'machine', '--install-prereqs', '--set', 'add_to_path=true')
    check(code == 0, f'installed through pkexec (code {code})')
    check(owned_by_root(OPT / 'bin/mdemo') and os.access(OPT / 'bin/mdemo', os.X_OK), '/opt/Machine Demo: owned by root, executable')
    out = subprocess.run([str(OPT / 'bin/mdemo')], capture_output=True, text=True).stdout
    check('sample application' in out, 'the program runs for the user')
    check(package_installed('hello'), 'the prerequisite was installed by apt-get (package hello)')
    rec = receipt()
    check(rec is not None and rec.get('scope') == 'machine', 'receipt in /var/lib/cyinstaller, readable by the user')
    check(rec and any(p['id'] == 'hello' and p.get('installed_by_cyinstaller') for p in rec.get('prerequisites', [])),
          'the receipt records the prerequisite installed by CyInstaller')
    entries = [p for p in MENU.glob('*.desktop') if 'Machine Demo' in p.read_text(errors='replace')]
    check(entries and all(owned_by_root(p) for p in entries), f'menu entries in {MENU} ({len(entries)})')
    check(BIN.is_symlink() and os.access(BIN, os.X_OK), f'{BIN} in the PATH of every user')
    mime = list(Path('/usr/local/share/mime/packages').glob('*.xml'))
    check(any('mdemo' in p.read_text(errors='replace') for p in mime), 'the .mdemo file type is declared for every user')
    desktop = home / 'Desktop/Machine Demo.desktop'
    check(desktop.exists() and desktop.stat().st_uid == os.getuid(), 'the desktop shortcut belongs to the user, not to root')
    projects = home / 'Documents/Machine Demo'
    check(projects.is_dir() and projects.stat().st_uid == os.getuid(), 'the projects folder ({documents}) belongs to the user')
    user_state = home / '.local/share/cyinstaller'
    root_files = [p for p in user_state.rglob('*') if p.lstat().st_uid == 0] if user_state.exists() else []
    check(not root_files, f'nothing of root left in {user_state} ({len(root_files)})')
    code, r = run(cli, '--json', 'list')
    check(any(a.get('app_id') == APP and a.get('scope') == 'machine' for a in r.get('apps', r.get('applications', []))),
          f'`cyinstall list` by the user shows it (code {code})')
    code, r = run(cli, '--json', 'verify', '--app', APP)
    check(code == 0, f'`cyinstall verify` by the user (code {code})')

    # --- update from a newer setup .run ------------------------------------------------------------
    print('update from the 1.1.0 setup (pkexec)')
    code, r = run(v110 / f'MachineDemo-1.1.0-{PLAT}-setup.run', '--json', '--silent')
    rec = receipt()
    check(code == 0 and rec and rec.get('version') == '1.1.0' and (OPT / 'readme.txt').read_text() == 'Machine Demo 1.1.0\n',
          f'the setup updates the installation for all users (code {code})')

    # --- repair from the interface: the elevated window opens on the same screen -----------------
    print('repair from the 1.1.0 setup window (pkexec, window on the same display)')
    xvfb = shutil.which('Xvfb')
    if xvfb and ui.exists():
        display = ':87'
        server = subprocess.Popen([xvfb, display, '-screen', '0', '1280x1024x24', '-nolisten', 'tcp'],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
        try:
            root_run('rm', '-f', str(OPT / 'readme.txt'))
            shots = work / 'shots'
            shots.mkdir()
            env['DISPLAY'] = display
            env.pop('WAYLAND_DISPLAY', None)
            env.pop('XAUTHORITY', None)
            # The setup opens its window (a display is there), sees the installation for all users and
            # starts again through pkexec, its window hidden, until the elevated copy is done.
            code, _ = run(v110 / f'MachineDemo-1.1.0-{PLAT}-setup.run', '--lang', 'fr', '--capture-dir', str(shots),
                          '--choice', 'repair', timeout=600)
            check(code == 0 and (OPT / 'readme.txt').exists(), f'the elevated window of the setup repaired the installation (code {code})')
            pictures = sorted(p.name for p in shots.glob('*.png'))
            check(len(pictures) >= 3, f'it showed its pages on the display of the user: {", ".join(pictures)}')
            leftovers = [p for p in Path('/tmp').glob('cyinstall-setup-*') if p.is_dir()]
            check(not leftovers, 'the setup files were deleted after the elevated copy ended')
        finally:
            env.pop('DISPLAY', None)
            server.send_signal(signal.SIGTERM)
            server.wait(10)
    else:
        print('  (skipped: Xvfb or cyinstall-ui missing)')

    # --- uninstall for all users ------------------------------------------------------------------
    print('uninstall --scope machine (pkexec)')
    code, r = run(cli, '--json', 'uninstall', '--app', APP, '--yes')
    check(code == 0 and not OPT.exists() and receipt() is None, f'uninstalled through pkexec (code {code})')
    left = [p for p in MENU.glob('*.desktop') if 'Machine Demo' in p.read_text(errors='replace')]
    check(not left and not BIN.exists() and not BIN.is_symlink() and not desktop.exists(),
          'menu entries, PATH link and desktop shortcut removed')
    check(package_installed('hello'), 'the prerequisite stays (other software may use it)')

    cleanup()
    print(f'{failures} check(s) failed' if failures else 'all checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
