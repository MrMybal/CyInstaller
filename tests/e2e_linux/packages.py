"""End-to-end test of the prerequisites installed by the package manager of the distribution, in a
sandbox, with a fake apt (apt-get, apt-cache, dpkg-query) and a fake dnf (dnf, rpm) first in the PATH:
detection and versions, alternatives (libgtk-3-0t64|libgtk-3-0), installation through the elevated
plan, out-of-date package lists (apt-get update, then again), names that look like options refused.

    python3 packages.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir /tmp/pkg
"""
import argparse
import json
import os
import shutil
import stat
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


# Fake package managers: "available" and "installed" hold "name version" lines.
FAKES = {
    'apt-get': r'''#!/bin/sh
echo "apt-get $* DEBIAN_FRONTEND=$DEBIAN_FRONTEND" >> "$FAKE_PM/log"
case "$1" in
  update) rm -f "$FAKE_PM/stale"; exit 0 ;;
  install)
    [ -f "$FAKE_PM/stale" ] && { echo "E: Unable to fetch some archives" >&2; exit 100; }
    shift
    for a in "$@"; do
      case "$a" in -*) continue ;; esac
      v=$(grep "^$a " "$FAKE_PM/available" | cut -d' ' -f2)
      [ -z "$v" ] && { echo "E: Unable to locate package $a" >&2; exit 100; }
      echo "$a $v" >> "$FAKE_PM/installed"
    done
    exit 0 ;;
esac
exit 1
''',
    'apt-cache': r'''#!/bin/sh
v=$(grep "^$2 " "$FAKE_PM/available" | cut -d' ' -f2)
echo "$2:"
echo "  Installed: (none)"
echo "  Candidate: ${v:-(none)}"
''',
    'dpkg-query': r'''#!/bin/sh
for last; do :; done
v=$(grep "^$last " "$FAKE_PM/installed" | tail -1 | cut -d' ' -f2)
[ -z "$v" ] && { echo "dpkg-query: no packages found matching $last" >&2; exit 1; }
printf 'install ok installed|%s\n' "$v"
''',
    'dnf': r'''#!/bin/sh
echo "dnf $*" >> "$FAKE_PM/log"
[ "$1" = install ] || exit 1
shift
for a in "$@"; do
  case "$a" in -*) continue ;; esac
  v=$(grep "^$a " "$FAKE_PM/available" | cut -d' ' -f2)
  [ -z "$v" ] && exit 1
  echo "$a $v" >> "$FAKE_PM/installed"
done
''',
    'rpm': r'''#!/bin/sh
for last; do :; done
v=$(grep "^$last " "$FAKE_PM/installed" | tail -1 | cut -d' ' -f2)
[ -z "$v" ] && { echo "package $last is not installed"; exit 1; }
echo "$v"
''',
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--cli', required=True)
    ap.add_argument('--sample-app', required=True)
    ap.add_argument('--work-dir', required=True)
    args = ap.parse_args()
    cli, work = Path(args.cli).resolve(), Path(args.work_dir).resolve()
    if work.exists():
        shutil.rmtree(work)
    sandbox, fake_bin, pm = work / 'sandbox', work / 'fake-bin', work / 'pm'
    for d in (sandbox, fake_bin, pm):
        d.mkdir(parents=True)
    for name, text in FAKES.items():
        (fake_bin / name).write_text(text)
        (fake_bin / name).chmod(0o755)
    env = dict(os.environ, CYI_SANDBOX=str(sandbox), CYI_TEST_NO_ELEVATION='1', LANG='C.UTF-8', FAKE_PM=str(pm),
               PATH=f'{fake_bin}:{os.environ.get("PATH", "/usr/bin:/bin")}')

    def reset(available, installed=()):
        (pm / 'available').write_text(''.join(f'{n} {v}\n' for n, v in available))
        (pm / 'installed').write_text(''.join(f'{n} {v}\n' for n, v in installed))
        (pm / 'log').write_text('')

    def log():
        return (pm / 'log').read_text()

    def run(*a, extra_env=None):
        p = subprocess.run([str(cli), '--json', *a], env=dict(env, **(extra_env or {})), capture_output=True, text=True,
                           timeout=300)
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

    def manifest_with(prereqs):
        m = work / 'cyinstaller.json'
        m.write_text(json.dumps({
            'schema_version': 1,
            'app': {'id': 'mrmybal.pkg', 'name': 'Pkg App', 'publisher': 'CyberAlien'},
            'source': {'github': 'MrMybal/Pkg'},
            'platforms': {'linux': {'archs': ['x64', 'arm64'], 'main_executable': 'pkg-app'}},
            'prerequisites': prereqs,
            'signing': {'publisher_key': 'ed25519:' + 'A' * 43 + '='},
        }), encoding='utf-8')
        return m

    demo_tool = {'id': 'demo-tool', 'min_version': '2.0', 'reason': {'en': 'Renders the previews', 'fr': 'Rendu des aperçus'},
                 'definition': {'name': 'Demo Tool', 'detect': [{'type': 'package'}],
                                'source': {'type': 'system_package', 'packages': {'apt': 'demo-tool', 'dnf': 'demo-tool'}}}}
    manifest = manifest_with([{'id': 'gtk3'}, demo_tool])

    payload = work / f'PkgApp-1.0.0-{PLAT}.zip'
    with zipfile.ZipFile(payload, 'w') as z:
        info = zipfile.ZipInfo('pkg-app')
        info.create_system, info.external_attr = 3, (stat.S_IFREG | 0o755) << 16
        z.writestr(info, Path(args.sample_app).read_bytes())

    # --- detection -----------------------------------------------------------------------------
    print('detection')
    reset([('libgtk-3-0t64', '3.24.41-4ubuntu1.3'), ('demo-tool', '2:2.5.0-1')], [('demo-tool', '1.0-1')])
    code, r = run('prereq', 'check', '--manifest', str(manifest))
    states = {p['id']: p for p in r.get('prerequisites', [])}
    check(code == 8, f'missing prerequisites: exit code 8 (code {code})')
    check(states.get('gtk3', {}).get('state') == 'missing', 'gtk3 missing')
    check(states.get('demo-tool', {}).get('state') == 'too_old' and states['demo-tool'].get('found_version') == '1.0',
          f'demo-tool 1.0 too old for >= 2.0 ({states.get("demo-tool", {}).get("found_version")})')
    check(states.get('gtk3', {}).get('package_manager') == 'apt' and states['gtk3'].get('requires_admin') is True,
          'installed by apt, with administrator rights')
    code, r = run('install', '--manifest', str(manifest), '--payload', str(payload), '--version', '1.0.0')
    check(code == 8 and 'apt-get' not in log(), f'without --install-prereqs nothing is installed (code {code})')

    # --- installation --------------------------------------------------------------------------
    print('installation')
    (pm / 'stale').write_text('')
    code, r = run('install', '--manifest', str(manifest), '--payload', str(payload), '--version', '1.0.0', '--install-prereqs')
    check(code == 0, f'install with --install-prereqs (code {code})')
    lines = log().splitlines()
    check('apt-get install -y -q libgtk-3-0t64 demo-tool DEBIAN_FRONTEND=noninteractive' in lines
          or ('apt-get install -y -q libgtk-3-0t64 DEBIAN_FRONTEND=noninteractive' in lines
              and 'apt-get install -y -q demo-tool DEBIAN_FRONTEND=noninteractive' in lines),
          'apt-get installs the available alternative (libgtk-3-0t64) and demo-tool, non-interactively')
    check(any(l.startswith('apt-get update') for l in lines), 'out-of-date lists: apt-get update, then again')
    receipt = json.loads((sandbox / 'home/.local/share/cyinstaller/apps/mrmybal.pkg/receipt.json').read_text())
    recs = {p['id']: p for p in receipt.get('prerequisites', [])}
    check(recs.get('gtk3', {}).get('installed_by_cyinstaller') and recs.get('demo-tool', {}).get('found_version') == '2.5.0',
          'the receipt records them (demo-tool 2.5.0, installed by CyInstaller)')
    code, r = run('prereq', 'check', '--app', 'mrmybal.pkg')
    check(code == 0, f'everything present afterwards (code {code})')
    run('uninstall', '--app', 'mrmybal.pkg', '--yes')

    # --- names that look like options ----------------------------------------------------------
    print('refusals')
    evil = dict(demo_tool, definition=dict(demo_tool['definition'], source={'type': 'system_package',
                                                                                'packages': {'apt': '-oAPT::Get::Evil=1'}}))
    reset([('demo-tool', '2.5.0-1')])
    code, r = run('prereq', 'install', '--manifest', str(manifest_with([evil])))
    check(code == 8 and 'Evil' not in log(), f'a package name starting with "-" never reaches apt-get (code {code})')
    reset([])
    code, r = run('prereq', 'install', '--manifest', str(manifest_with([{'id': 'vulkan-loader'}])))
    check(code == 8, f'a package the distribution does not have: still missing, exit code 8 (code {code})')

    # --- dnf -----------------------------------------------------------------------------------
    print('dnf')
    reset([('demo-tool', '2.6.1')])
    code, r = run('prereq', 'install', '--manifest', str(manifest_with([demo_tool])), extra_env={'CYI_TEST_PACKAGE_MANAGER': 'dnf'})
    check(code == 0 and 'dnf install -y demo-tool' in log(), f'dnf installs it, rpm finds it (code {code})')

    print(f'{failures} check(s) failed' if failures else 'all checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
