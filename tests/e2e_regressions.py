"""Regression tests of defects found by the audit of 2026-11-28, in a sandbox (CYI_SANDBOX), on
Windows and Linux:

  1. a custom registry group survives every update (it used to disappear at the first one);
  2. an update whose manifest removed a component succeeds (it used to fail for everyone who had it);
  3. an update prepared with --download-only is applied without the network;
  4. a damaged receipt is repaired, and the same or a newer setup package takes the installation over;
  5. a repair after a lost receipt that fails once restores every file the next time;
  6. several `check` at the same time all succeed;
  7. an update of many files is not quadratic (the journal is appended to, not rewritten);
  8. the cached package is verified again right before it is installed.

    python e2e_regressions.py --cli build/bin/cyinstall --sample-app build/bin/cyi_sample_app --work-dir <folder>
"""
import argparse
import json
import os
import platform as _platform
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path

WIN = os.name == 'nt'
ARCH = 'arm64' if _platform.machine().lower() in ('aarch64', 'arm64') else 'x64'
PLAT = ('win-' if WIN else 'linux-') + ARCH
EXE = 'Demo.exe' if WIN else 'demo'
ENGINE = 'cyinstall.exe' if WIN else 'cyinstall'
KEY = 'ed25519:' + 'A' * 43 + '='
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
    cli, sample, work = Path(args.cli).resolve(), Path(args.sample_app).resolve(), Path(args.work_dir).resolve()
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)

    def environment(name):
        env = dict(os.environ, CYI_SANDBOX=str(work / name / 'sandbox'), CYI_RELEASES_DIR=str(work / name / 'releases'), LANG='C.UTF-8')
        env.pop('CYI_TEST_REQUIRE_ELEVATION', None)
        return env

    def run(env, *parts, program=None):
        p = subprocess.run([str(program or cli), '--json', '--non-interactive', *map(str, parts)], env=env, capture_output=True, timeout=600)
        result = {}
        for line in p.stdout.decode('utf-8', 'replace').splitlines():
            try:
                obj = json.loads(line)
            except ValueError:
                continue
            if isinstance(obj, dict) and obj.get('type') == 'result':
                result = obj
        return p.returncode, result

    def manifest(folder, app_id, extra=None, key=KEY):
        doc = {'schema_version': 1, 'app': {'id': app_id, 'name': 'Demo ' + app_id.split('.')[-1], 'publisher': 'Example'},
               'source': {'github': 'example/' + app_id.split('.')[-1]},
               'platforms': {'windows' if WIN else 'linux': {'archs': [ARCH], 'main_executable': EXE}},
               'processes': {'close_strategy': 'graceful', 'graceful_timeout_s': 1},
               'signing': {'publisher_key': key}}
        doc.update(extra or {})
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / ('cyinstaller-%d.json' % len(list(folder.glob('cyinstaller-*.json'))))
        path.write_text(json.dumps(doc), encoding='utf-8')
        return path

    def package(folder, version, files=3):
        folder.mkdir(parents=True, exist_ok=True)
        target = folder / ('pkg-%s.zip' % version)
        with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED) as z:
            info = zipfile.ZipInfo(EXE)
            info.external_attr = 0o755 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, sample.read_bytes())
            z.writestr('version.txt', version)
            z.writestr('plugins/p.txt', version)
            for i in range(files):
                z.writestr('data/d%02d/f%05d.txt' % (i % 40, i), '%s %d' % (version, i))
        return target

    def install_dir(env, name):
        root = Path(env['CYI_SANDBOX'])
        return root / 'LocalAppData' / 'Programs' / name if WIN else root / 'home' / '.local' / 'opt' / name

    def state_dir(env, app_id):
        root = Path(env['CYI_SANDBOX'])
        base = root / 'LocalAppData' / 'CyInstaller' if WIN else root / 'home' / '.local' / 'share' / 'cyinstaller'
        return base / 'apps' / app_id

    def update_from(env, app_id, pkg, man, version):
        return run(env, 'update', '--app', app_id, '--from-package', pkg, '--package-manifest', man, '--package-version', version)

    # --- 1. custom registry group across updates -------------------------------------------------
    print('custom registry values survive updates and modify')
    env = environment('registry')
    folder = work / 'registry'
    man = manifest(folder, 'example.regress1', {
        'options': [{'id': 'port', 'type': 'int', 'default': 8080, 'min': 1024, 'max': 65535}],
        'integration': {'registry': [{'key': 'Software/ExampleRegress/One', 'values': {'InstallDir': '{install_dir}', 'Answer': 42}}]}})
    check(run(env, 'install', '--manifest', man, '--payload', package(folder, '1.0.0'), '--version', '1.0.0', '--defaults')[0] == 0, 'install')
    for version in ('1.1.0', '1.2.0', '1.3.0'):
        code, _ = update_from(env, 'example.regress1', package(folder, version), man, version)
        verify, result = run(env, 'verify', '--app', 'example.regress1')
        check(code == 0 and verify == 0, 'update to %s keeps the registry values (update %d, verify %d %s)' %
              (version, code, verify, result.get('integrations_missing', '')))
    check(run(env, 'modify', '--app', 'example.regress1', '--set', 'port=9090')[0] == 0 and
          run(env, 'verify', '--app', 'example.regress1')[0] == 0, 'modify keeps them too')
    check(run(env, 'rollback', '--app', 'example.regress1')[0] == 0 and run(env, 'verify', '--app', 'example.regress1')[0] == 0,
          'rollback keeps them too')
    check(run(env, 'uninstall', '--app', 'example.regress1', '--yes')[0] == 0, 'uninstall')

    # --- 2. a component removed by the new version -----------------------------------------------
    print('a new version that removes a component still updates')
    env = environment('components')
    folder = work / 'components'
    core = {'id': 'core', 'label': 'Core', 'required': True, 'files': ['**']}
    plugins = {'id': 'plugins', 'label': 'Plugins', 'files': ['plugins/**']}
    old = manifest(folder, 'example.regress2', {'components': [core, plugins]})
    new = manifest(folder, 'example.regress2', {'components': [core]})
    check(run(env, 'install', '--manifest', old, '--payload', package(folder, '1.0.0'), '--version', '1.0.0', '--defaults')[0] == 0, 'install with both components')
    code, result = update_from(env, 'example.regress2', package(folder, '2.0.0'), new, '2.0.0')
    check(code == 0, 'update to the version without "plugins" (code %d %s)' % (code, result.get('message', '')))
    check(run(env, 'verify', '--app', 'example.regress2')[0] == 0, 'verify after it')

    # --- 7. many files: linear time ----------------------------------------------------------------
    print('an update of many files does not rewrite its journal for each of them')
    env = environment('many')
    folder = work / 'many'
    man = manifest(folder, 'example.regress7')
    small, big = 300, 1500
    durations = {}
    for count in (small, big):
        app = 'example.regress7'
        run(env, 'uninstall', '--app', app, '--yes')
        check(run(env, 'install', '--manifest', man, '--payload', package(folder, '1.0.0', count), '--version', '1.0.0', '--defaults')[0] == 0,
              'install %d files' % count)
        start = time.monotonic()
        code, _ = update_from(env, app, package(folder, '1.1.0', count), man, '1.1.0')
        durations[count] = time.monotonic() - start
        check(code == 0, 'update %d files in %.1f s' % (count, durations[count]))
    # 5 times the files: about 5 times the time when linear, 25 times when quadratic.
    ratio = durations[big] / max(durations[small], 0.05)
    check(ratio < 14, 'time grows like the number of files (x%.1f for x%d files)' % (ratio, big // small))
    run(env, 'uninstall', '--app', 'example.regress7', '--yes')

    # --- releases: 3, 4, 5, 6, 8 ---------------------------------------------------------------------
    print('signed releases 1.0.0 and 1.1.0')
    env = environment('release')
    folder = work / 'release'
    check(run(env, 'keygen', '--out', folder / 'private')[0] == 0, 'keygen')
    key = folder / 'private' / 'publisher.key'
    app_id = 'example.regress3'
    man = folder / 'repo' / '.cyinstaller' / 'cyinstaller.json'
    man.parent.mkdir(parents=True)
    shutil.copy2(manifest(folder / 'tmp', app_id, {'update': {'channels': ['stable', 'beta']}},
                          key=(folder / 'private' / 'publisher.pub').read_text().strip()), man)
    dist = folder / 'dist'
    (dist / 'data').mkdir(parents=True)
    shutil.copy2(sample, dist / EXE)
    previous = None
    for version in ('1.0.0', '1.1.0'):
        (dist / 'version.txt').write_text(version, encoding='utf-8')
        for i in range(20):
            (dist / 'data' / ('f%02d.txt' % i)).write_text('%s %d' % (version, i), encoding='utf-8')
        (folder / 'CHANGELOG.md').write_text('## [%s]\n\n- Release.\n' % version, encoding='utf-8')
        out = folder / 'out' / version
        parts = ['release', '--manifest', man, '--changelog', folder / 'CHANGELOG.md', '--app-dir', dist, '--version', version,
                 '--out', out, '--no-websetup', '--key', key]
        if previous:
            parts += ['--previous', previous]
        code, result = run(env, *parts)
        check(code == 0, 'release %s (%s)' % (version, result.get('message', '')))
        previous = out / 'update.json'
        shutil.copytree(out, folder / 'releases' / 'example' / 'regress3' / ('v' + version))
    payload = lambda v: next((folder / 'out' / v).glob('*-%s-%s.zip' % (v, PLAT)))

    def fresh(name):
        e = dict(env, CYI_SANDBOX=str(folder / name))
        code, result = run(e, 'install', '--manifest', man, '--payload', payload('1.0.0'), '--version', '1.0.0', '--defaults')
        check(code == 0, '[%s] install 1.0.0 (%s)' % (name, result.get('message', '')))
        return e, install_dir(e, 'Demo regress3'), state_dir(e, app_id)

    print('a prepared update is applied without the network')
    e, where, state = fresh('offline')
    check(run(e, 'update', '--app', app_id, '--download-only')[0] == 102, 'download only: ready (102)')
    os.rename(folder / 'releases', folder / 'releases-away')
    code, result = run(e, 'update', '--app', app_id, '--apply')
    os.rename(folder / 'releases-away', folder / 'releases')
    check(code == 0 and (where / 'version.txt').read_text() == '1.1.0', 'applied with the releases unreachable (code %d %s)' % (code, result.get('message', '')))
    check(not any(p.suffix in ('.zip', '.verified') or p.name.startswith('cyinstaller-') for p in (state / 'cache').iterdir()),
          'nothing downloaded is left in the cache')

    print('the beta channel keeps what it prepared when the newest release is a stable one')
    e, where, state = fresh('offline-beta')
    check(run(e, 'config', 'set', 'channel', 'beta', '--app', app_id)[0] == 0, 'channel = beta')
    check(run(e, 'update', '--app', app_id, '--download-only')[0] == 102, 'download only: ready (102)')
    os.rename(folder / 'releases', folder / 'releases-away')
    checked = run(e, 'check', '--app', app_id)[0]
    code, result = run(e, 'update', '--app', app_id, '--apply')
    os.rename(folder / 'releases-away', folder / 'releases')
    check(checked == 102, 'check without the network answers from the cache (code %d)' % checked)
    check(code == 0 and (where / 'version.txt').read_text() == '1.1.0', 'applied with the releases unreachable (code %d %s)' % (code, result.get('message', '')))

    print('the cached package is verified again before it is installed')
    e, where, state = fresh('tampered')
    check(run(e, 'update', '--app', app_id, '--download-only')[0] == 102, 'download only: ready (102)')
    cached = next(p for p in (state / 'cache').iterdir() if p.name.endswith(PLAT + '.zip') and not p.name.startswith('cyinstall-'))
    data = bytearray(cached.read_bytes())
    data[len(data) // 2] ^= 0xFF          # same size, another content
    cached.write_bytes(bytes(data))
    code, result = run(e, 'update', '--app', app_id, '--apply')
    check(code == 4 and (where / 'version.txt').read_text() == '1.0.0', 'a package changed in the cache is refused (code %d)' % code)
    code, _ = run(e, 'update', '--app', app_id)
    check(code == 0 and (where / 'version.txt').read_text() == '1.1.0', 'and the next update downloads it again (code %d)' % code)

    print('a damaged receipt')
    for case in ('repair', 'same package', 'newer package'):
        e, where, state = fresh('damaged-' + case.replace(' ', '-'))
        (state / 'receipt.json').write_bytes(b'\0' * 300)   # what a power loss may leave
        if case == 'repair':
            code, result = run(e, 'repair', '--app', app_id, '--dir', where)
            wanted = '1.0.0'
        elif case == 'same package':
            code, result = run(e, 'install', '--manifest', man, '--payload', payload('1.0.0'), '--version', '1.0.0', '--defaults')
            wanted = '1.0.0'
        else:
            code, result = run(e, 'install', '--manifest', man, '--payload', payload('1.1.0'), '--version', '1.1.0', '--defaults')
            wanted = '1.1.0'
        receipt = json.loads((state / 'receipt.json').read_text(encoding='utf-8')) if (state / 'receipt.json').exists() else {}
        check(code == 0 and receipt.get('version') == wanted and len(receipt.get('files', [])) > 20 and not receipt.get('rebuilt', False),
              '%s rebuilds a complete receipt (code %d, %s)' % (case, code, result.get('message', '')))
        check(run(e, 'verify', '--app', app_id)[0] == 0 and (state / 'receipt.damaged.json').exists(), '%s: verify OK, damaged copy kept aside' % case)
        check(run(e, 'uninstall', '--app', app_id, '--yes')[0] == 0, '%s: uninstall' % case)

    print('a repair after a lost receipt that fails once')
    e, where, state = fresh('lost')
    os.remove(state / 'receipt.json')
    os.remove(where / 'version.txt')
    # A first attempt that fails after the receipt was rebuilt: the application is running (Windows:
    # the sample does not close on request), or the package given does not exist.
    if WIN:
        app = subprocess.Popen([str(where / EXE), '--wait'], env=e, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(0.8)
        code, _ = run(e, 'repair', '--app', app_id, '--dir', where)
        app.kill()
        app.wait()
        check(code == 7, 'first repair refused while the application runs (code %d)' % code)
    else:
        code, _ = run(e, 'repair', '--app', app_id, '--dir', where, '--payload', folder / 'no-such-package.zip')
        check(code != 0, 'first repair fails: the package given does not exist (code %d)' % code)
    check(run(e, 'verify', '--app', app_id)[0] != 0, 'the rebuilt, incomplete receipt does not verify as OK')
    code, result = run(e, 'repair', '--app', app_id, '--dir', where)
    receipt = json.loads((state / 'receipt.json').read_text(encoding='utf-8'))
    check(code == 0 and (where / 'version.txt').exists() and len(receipt['files']) > 20,
          'second repair restores every file (code %d, %d files listed)' % (code, len(receipt['files'])))
    check(run(e, 'verify', '--app', app_id)[0] == 0, 'verify OK after it')

    print('several checks at the same time')
    codes = []
    for _ in range(8):
        batch = [subprocess.Popen([str(cli), '--json', 'check', '--app', app_id], env=e, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                 for _ in range(4)]
        codes += [p.wait() for p in batch]
    check(all(c == 100 for c in codes), '32 checks, 4 at a time, all answer "update available" (%s)' % sorted(set(codes)))

    # --- trust: what is published cannot replace the policy of a setup or of an installation -------
    env = environment('trust')
    folder = work / 'trust'
    app_id = 'example.regress4'
    name = 'Demo regress4'
    keys = {}
    for who in ('publisher', 'stranger'):
        check(run(env, 'keygen', '--out', folder / who)[0] == 0, 'keygen (%s)' % who)
        keys[who] = ((folder / who / 'publisher.pub').read_text().strip(), folder / who / 'publisher.key')
    manifests = {}
    for policy, signing in (('unsigned', {'mode': 'github'}), ('publisher', {'publisher_key': keys['publisher'][0]}),
                            ('stranger', {'publisher_key': keys['stranger'][0]})):
        manifests[policy] = folder / policy / '.cyinstaller' / 'cyinstaller.json'
        manifests[policy].parent.mkdir(parents=True)
        shutil.copy2(manifest(folder / 'tmp', app_id, {'signing': signing}), manifests[policy])
    dist = folder / 'dist'
    dist.mkdir()
    shutil.copy2(sample, dist / EXE)

    def publish(policy, version):
        """Builds the release of `version` under `policy` and makes it the one the repository serves."""
        (dist / 'version.txt').write_text(version, encoding='utf-8')
        (dist / 'origin.txt').write_text(policy, encoding='utf-8')
        (folder / 'CHANGELOG.md').write_text('## [%s]\n\n- Release.\n' % version, encoding='utf-8')
        out = folder / 'out' / ('%s-%s' % (policy, version))
        if not out.exists():
            parts = ['release', '--manifest', manifests[policy], '--changelog', folder / 'CHANGELOG.md', '--app-dir', dist,
                     '--version', version, '--out', out, '--no-websetup']
            if policy != 'unsigned':
                parts += ['--key', keys[policy][1]]
            code, result = run(env, *parts)
            check(code == 0, 'release %s, %s (%s)' % (version, policy, result.get('message', '')))
        served = folder / 'releases' / 'example' / 'regress4' / ('v' + version)
        if served.exists():
            shutil.rmtree(served)
        shutil.copytree(out, served)

    def online_setup(sandbox, trusted):
        e = dict(env, CYI_SANDBOX=str(folder / sandbox))
        code, _ = run(e, 'install', '--repo', 'example/regress4', '--trusted-manifest', manifests[trusted], '--defaults')
        where = install_dir(e, name)
        origin = (where / 'origin.txt').read_text() if (where / 'origin.txt').exists() else None
        receipt = state_dir(e, app_id) / 'receipt.json'
        return e, code, origin, json.loads(receipt.read_text(encoding='utf-8')) if receipt.exists() else {}

    print('an online setup installs only what its own policy verifies')
    publish('unsigned', '1.0.0')     # the release of a signed application, replaced by an unsigned one
    _, code, origin, _ = online_setup('online-replaced', 'publisher')
    check(code == 4 and origin is None, 'a release replaced by an unsigned one is not installed (code %d)' % code)
    publish('stranger', '1.0.0')     # ...or by one signed with another key
    _, code, origin, _ = online_setup('online-other-key', 'publisher')
    check(code == 4 and origin is None, 'nor one signed with another key (code %d)' % code)
    publish('publisher', '1.0.0')
    _, code, origin, receipt = online_setup('online-genuine', 'publisher')
    check(code == 0 and origin == 'publisher' and receipt.get('publisher_key') == keys['publisher'][0] and 'signing' not in receipt,
          'the release of the publisher is installed and its key kept (code %d)' % code)

    print('an installation that trusts its repository adopts signatures, one way')
    publish('unsigned', '1.0.0')
    e, code, origin, receipt = online_setup('adopt', 'unsigned')
    where, state = install_dir(e, name), state_dir(e, app_id)
    check(code == 0 and receipt.get('signing') == {'mode': 'github'}, 'installed without signature (code %d)' % code)
    publish('unsigned', '1.0.1')
    code, _ = run(e, 'update', '--app', app_id)
    check(code == 0 and (where / 'version.txt').read_text() == '1.0.1', 'unsigned updates keep working (code %d)' % code)
    publish('publisher', '1.1.0')    # the publisher starts signing
    check(run(e, 'update', '--app', app_id, '--download-only')[0] == 102, 'the first signed release is prepared (102)')
    os.rename(folder / 'releases', folder / 'releases-away')
    code, result = run(e, 'update', '--app', app_id, '--apply')
    os.rename(folder / 'releases-away', folder / 'releases')
    receipt = json.loads((state / 'receipt.json').read_text(encoding='utf-8'))
    check(code == 0 and (where / 'version.txt').read_text() == '1.1.0' and receipt.get('publisher_key') == keys['publisher'][0] and
          'signing' not in receipt, 'and applied without the network: the key is adopted (code %d %s)' % (code, result.get('message', '')))
    for policy, why in (('unsigned', 'an unsigned release'), ('stranger', 'a release signed with another key')):
        publish(policy, '1.2.0')
        code, _ = run(e, 'update', '--app', app_id)
        check(code == 4 and (where / 'version.txt').read_text() == '1.1.0', '%s is now refused (code %d)' % (why, code))
    publish('publisher', '1.2.0')
    code, _ = run(e, 'update', '--app', app_id)
    check(code == 0 and (where / 'origin.txt').read_text() == 'publisher' and (where / 'version.txt').read_text() == '1.2.0',
          'the release signed by the publisher is installed (code %d)' % code)

    # --- a folder of the application itself never blocks its installation -----------------------------
    print('the folder an uninstallation leaves behind is installed again')
    env = environment('occupied')
    folder = work / 'occupied'
    app_id = 'example.regress5'
    man = manifest(folder, app_id)
    pkg = package(folder, '1.0.0')
    where, state = install_dir(env, 'Demo regress5'), state_dir(env, app_id)
    fresh_install = lambda *extra: run(env, 'install', '--manifest', man, '--payload', pkg, '--version', '1.0.0', '--defaults', *extra)
    check(fresh_install()[0] == 0, 'install')
    (where / 'written by the application.log').write_text('kept', encoding='utf-8')
    (where / 'version.txt').write_text('changed since', encoding='utf-8')     # a file of the package, modified
    check(run(env, 'uninstall', '--app', app_id, '--yes')[0] == 0 and not (state / 'receipt.json').exists(), 'uninstall')
    left = sorted(p.name for p in where.iterdir()) if where.exists() else []
    check(left == ['written by the application.log'], 'only the file the setup did not install is left (%s)' % left)
    stranger = folder / 'elsewhere' / 'Demo regress5'
    stranger.mkdir(parents=True)
    (stranger / 'document.txt').write_text('not ours', encoding='utf-8')
    code, _ = fresh_install('--dir', stranger)
    check(code == 2 and [p.name for p in stranger.iterdir()] == ['document.txt'] and not (state / 'receipt.json').exists(),
          'another occupied folder is still refused, untouched (code %d)' % code)
    code, result = fresh_install()
    check(code == 0 and (where / 'written by the application.log').read_text() == 'kept' and (where / 'version.txt').read_text() == '1.0.0',
          'the former folder is installed again and keeps its other files (code %d %s)' % (code, result.get('message', '')))
    check(run(env, 'verify', '--app', app_id)[0] == 0, 'verify OK')
    check(run(env, 'uninstall', '--app', app_id, '--yes')[0] == 0 and fresh_install()[0] == 0, 'and again after another uninstallation')

    print('an installation whose records are all lost is installed over')
    os.remove(state / 'receipt.json')
    os.remove(where / '_cyinstall' / 'cyinstaller.json')
    (where / 'obsolete.dat').write_text('from an older version', encoding='utf-8')
    code, result = fresh_install()
    check(code == 0 and run(env, 'verify', '--app', app_id)[0] == 0 and (where / 'obsolete.dat').exists(),
          'installed over it, verify OK (code %d %s)' % (code, result.get('message', '')))
    check(run(env, 'uninstall', '--app', app_id, '--yes', '--clean')[0] == 0 and not where.exists(),
          'a complete uninstallation removes the folder')
    check(fresh_install()[0] == 0 and run(env, 'uninstall', '--app', app_id, '--yes')[0] == 0 and not where.exists(),
          'and a standard one leaves nothing when nothing was added')

    print()
    print('%d check(s) failed' % failures if failures else 'all regression checks passed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
