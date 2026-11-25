"""End-to-end test of cyinstall on Linux, in a sandbox (CYI_SANDBOX): install, verify, repair,
running application, uninstall (standard and clean), then signed releases from a local folder
(CYI_RELEASES_DIR): install --repo, check, update, rollback.

    python3 basic.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir /tmp/e2e
"""
import argparse
import json
import os
import shutil
import stat
import subprocess
import platform as _platform
import sys
import time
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
    env.pop('CYI_TEST_REQUIRE_ELEVATION', None)

    def run(*cli_args):
        p = subprocess.run([str(cli), '--json', *cli_args], env=env, capture_output=True, text=True, timeout=300)
        result = None
        for line in p.stdout.splitlines():
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if obj.get('type') == 'result':
                result = obj
        if os.environ.get('CYI_E2E_VERBOSE') and p.returncode != 0:
            print(p.stdout, p.stderr)
        return p.returncode, result or {}, p.stdout

    home = sandbox / 'home'
    install_dir = home / '.local/opt/Demo App'
    state = home / '.local/share/cyinstaller/apps/mrmybal.demo'
    applications = home / '.local/share/applications'
    registry = home / '.local/share/cyinstaller/registry.json'

    def manifest_doc(key='ed25519:' + 'A' * 43 + '='):
        return {
            'schema_version': 1,
            'app': {'id': 'mrmybal.demo', 'name': 'Demo App', 'publisher': 'CyberAlien'},
            'source': {'github': 'MrMybal/Demo'},
            'platforms': {'linux': {'archs': ['x64', 'arm64'], 'main_executable': 'demo-app'}},
            'files': {'mutable': ['settings.ini']},
            'integration': {
                'shortcuts': [
                    {'location': 'start_menu', 'name': '{app.name}', 'target': '{install_dir}/demo-app'},
                    {'location': 'desktop', 'name': '{app.name}', 'target': '{install_dir}/demo-app', 'option': 'desktop_shortcut'},
                ],
                'file_associations': [{'extension': '.demo', 'prog_id': 'MrMybal.Demo.Project', 'description': 'Demo project',
                                       'command': '"{install_dir}/demo-app" "%1"'}],
                'url_protocols': [{'scheme': 'demoapp', 'command': '"{install_dir}/demo-app" --url "%1"'}],
                'path_env': {'dirs': ['{install_dir}/bin'], 'option': 'add_to_path'},
            },
            'signing': {'publisher_key': key},
        }

    manifest = work / 'cyinstaller.json'
    manifest.write_text(json.dumps(manifest_doc()), encoding='utf-8')

    def make_payload(path, version):
        with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
            for name, data, mode in [('demo-app', Path(args.sample_app).read_bytes(), 0o755),
                                     ('readme.txt', f'v{version}\n'.encode(), 0o644),
                                     ('data/sub/file.txt', b'data\n', 0o644),
                                     ('settings.ini', b'default=1\n', 0o644),
                                     ('bin/demo-tool', b'#!/bin/sh\necho demo-tool\n', 0o755)]:
                info = zipfile.ZipInfo(name)
                info.create_system = 3   # Unix: the permissions are in external_attr
                info.external_attr = (stat.S_IFREG | mode) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, data)

    payload = work / f'DemoApp-1.0.0-{PLAT}.zip'
    make_payload(payload, '1.0.0')
    install = ['install', '--manifest', str(manifest), '--payload', str(payload), '--version', '1.0.0', '--set', 'add_to_path=true']

    # --- install --------------------------------------------------------------------------------
    print('install')
    code, r, _ = run(*install)
    check(code == 0, f'install (code {code})')
    exe = install_dir / 'demo-app'
    check(exe.is_file() and os.access(exe, os.X_OK), 'the program is installed and executable')
    out = subprocess.run([str(exe)], capture_output=True, text=True).stdout
    check('sample application' in out, 'the installed program runs')
    check((state / 'receipt.json').is_file(), 'receipt written in ~/.local/share/cyinstaller')
    desktop = applications / 'Demo App.desktop'
    check(desktop.is_file() and f'Exec="{exe}"' in desktop.read_text(), 'menu shortcut (.desktop) points to the program')
    check((home / 'Desktop/Demo App.desktop').is_file(), 'desktop shortcut (desktop_shortcut option)')
    reg = json.loads(registry.read_text())
    entry = reg['keys']['Software']['keys']['Microsoft']['keys']['Windows']['keys']['CurrentVersion']['keys']['Uninstall']['keys']['mrmybal.demo']
    check(entry['values']['InstallLocation']['data'] == str(install_dir), 'application entry recorded (emulated registry)')
    code, r, _ = run('list')
    check(code == 0 and any(a['app_id'] == 'mrmybal.demo' for a in r.get('apps', [])), 'list shows the application')

    print('desktop integrations')
    mime_xml = home / '.local/share/mime/packages/mrmybal.demo-mrmybal-demo-project.xml'
    opener = applications / 'mrmybal.demo-open-mrmybal-demo-project.desktop'
    url_handler = applications / 'mrmybal.demo-url-demoapp.desktop'
    mimeapps = home / '.config/mimeapps.list'
    tool_link = home / '.local/bin/demo-tool'
    check(mime_xml.is_file() and '*.demo' in mime_xml.read_text() and 'application/x-mrmybal-demo-project' in mime_xml.read_text(),
          'MIME type defined for *.demo')
    check(opener.is_file() and 'MimeType=application/x-mrmybal-demo-project;' in opener.read_text() and ' %f' in opener.read_text(),
          'file handler (.desktop with MimeType and %f)')
    check(url_handler.is_file() and 'x-scheme-handler/demoapp' in url_handler.read_text() and '--url %u' in url_handler.read_text(),
          'URL handler (.desktop with %u)')
    check(mimeapps.is_file() and 'x-scheme-handler/demoapp=mrmybal.demo-url-demoapp.desktop;' in mimeapps.read_text(),
          'default handler of demoapp: in mimeapps.list')
    check(tool_link.is_symlink() and os.readlink(tool_link) == str(install_dir / 'bin/demo-tool'),
          'PATH: ~/.local/bin/demo-tool links to the tool')
    out = subprocess.run([str(tool_link)], capture_output=True, text=True).stdout
    check('demo-tool' in out, 'the linked tool runs')
    info = json.loads((install_dir / '_cyinstall/app-install.json').read_text())
    check(info['paths']['cache'] == str(home / '.cache/CyberAlien/Demo App') and
          info['paths']['logs'] == str(home / '.local/state/CyberAlien/Demo App/logs'), 'cache and logs in the XDG folders')
    code, r, _ = run(*install)
    check(code == 18, f'a second install is refused (code {code})')

    # --- verify / repair ------------------------------------------------------------------------
    print('verify and repair')
    code, r, _ = run('verify', '--app', 'mrmybal.demo')
    check(code == 0, f'verify OK (code {code})')
    (install_dir / 'readme.txt').unlink()
    (install_dir / 'data/sub/file.txt').write_text('changed')
    (install_dir / 'settings.ini').write_text('user=1')
    desktop.unlink()
    code, r, _ = run('verify', '--app', 'mrmybal.demo')
    check(code == 13 and len(r.get('missing', [])) == 1 and len(r.get('modified', [])) == 1,
          f'verify finds the missing and the modified file, not the mutable one (code {code})')
    code, r, _ = run('repair', '--app', 'mrmybal.demo', '--payload', str(payload))
    check(code == 0, f'repair (code {code})')
    check((install_dir / 'readme.txt').read_text() == 'v1.0.0\n' and (install_dir / 'data/sub/file.txt').read_text() == 'data\n',
          'files restored')
    check((install_dir / 'settings.ini').read_text() == 'user=1', 'mutable file kept')
    check(desktop.is_file(), 'shortcut restored')
    code, r, _ = run('verify', '--app', 'mrmybal.demo')
    check(code == 0, f'verify OK after repair (code {code})')

    # --- running application, uninstall ---------------------------------------------------------
    print('uninstall')
    proc = subprocess.Popen([str(exe), '--wait'])
    time.sleep(0.5)
    config = home / '.config/CyberAlien/Demo App'
    config.mkdir(parents=True)
    (config / 'prefs.json').write_text('{}')
    code, r, _ = run('uninstall', '--app', 'mrmybal.demo', '--yes')
    try:
        proc.wait(timeout=10)
        closed = True
    except subprocess.TimeoutExpired:
        proc.kill()
        closed = False
    check(code == 0 and closed, f'uninstall closes the running program (code {code})')
    check(not install_dir.exists() and not desktop.exists() and not (state / 'receipt.json').exists(),
          'files, shortcuts and receipt removed')
    check((config / 'prefs.json').is_file(), 'a standard uninstall keeps the configuration')
    reg = json.loads(registry.read_text())
    check('mrmybal.demo' not in json.dumps(reg), 'application entry removed')
    check(not mime_xml.exists() and not opener.exists() and not url_handler.exists() and not tool_link.is_symlink(),
          'MIME type, handlers and PATH link removed')
    check('demoapp' not in mimeapps.read_text(), 'default handler removed from mimeapps.list')

    code, r, _ = run(*install)
    code2, r, _ = run('uninstall', '--app', 'mrmybal.demo', '--clean', '--yes')
    check(code == 0 and code2 == 0 and not config.exists(), f'clean uninstall removes the configuration (codes {code}, {code2})')

    # --- signed releases, update, rollback ------------------------------------------------------
    print('updates')
    code, r, _ = run('keygen', '--out', str(work / 'keys'))
    key = r.get('public_key', '')
    manifest.write_text(json.dumps(manifest_doc(key)), encoding='utf-8')
    changelog = work / 'CHANGELOG.md'
    changelog.write_text('# Changelog\n\n## [1.1.0] - 2026-11-25\n- Better.\n\n## [1.0.0] - 2026-11-24\n- First.\n')
    for version in ('1.0.0', '1.1.0'):
        d = releases / 'MrMybal/Demo' / f'v{version}'
        d.mkdir(parents=True)
        make_payload(d / f'DemoApp-{version}-{PLAT}.zip', version)
        shutil.copy(manifest, d / 'cyinstaller.json')
        code, r, _ = run('release-manifest', '--manifest', str(manifest), '--changelog', str(changelog), '--version', version,
                         '--assets', str(d))
        code2, r2, _ = run('sign', str(d / 'update.json'), '--key', str(work / 'keys/publisher.key'))
        check(code == 0 and code2 == 0 and f'{PLAT}' in r['update']['assets'], f'release {version} built (codes {code}, {code2})')
    code, r, _ = run('install', '--repo', 'MrMybal/Demo', '--version', '1.0.0')
    check(code == 0, f'install --repo 1.0.0 from the signed release (code {code})')
    code, r, _ = run('check', '--app', 'mrmybal.demo')
    check(code == 100 and r.get('latest_version') == '1.1.0', f'check: 1.1.0 available (code {code})')
    code, r, _ = run('update', '--app', 'mrmybal.demo')
    check(code == 0 and (install_dir / 'readme.txt').read_text() == 'v1.1.0\n', f'update to 1.1.0 (code {code})')
    check(os.access(install_dir / 'demo-app', os.X_OK), 'still executable after the update')
    engine = install_dir / '_cyinstall/cyinstall'
    check(engine.is_file() and os.access(engine, os.X_OK), 'engine copied into _cyinstall')
    p = subprocess.run([str(engine), '--json', 'check'], env=env, capture_output=True, text=True)
    check(p.returncode == 0 and '"up_to_date"' in p.stdout, 'the installed engine finds its application without --app')
    code, r, _ = run('rollback', '--app', 'mrmybal.demo')
    check(code == 0 and (install_dir / 'readme.txt').read_text() == 'v1.0.0\n', f'rollback to 1.0.0 (code {code})')
    bad = releases / 'MrMybal/Demo/v1.1.0/update.json'
    bad.write_text(bad.read_text().replace('"recommended"', '"optional"'))
    code, r, _ = run('check', '--app', 'mrmybal.demo')
    check(code == 4, f'a modified update.json is rejected (code {code})')
    code, r, _ = run('uninstall', '--app', 'mrmybal.demo', '--clean', '--yes')
    check(code == 0 and not install_dir.exists(), f'uninstalled (code {code})')

    print(f'{failures} check(s) failed' if failures else 'all checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
