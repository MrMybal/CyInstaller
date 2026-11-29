"""Real setup/maintenance regressions: stale uninstall state and lost local manifests."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import select
import subprocess
import tempfile
import time

p = argparse.ArgumentParser()
p.add_argument('--cli', required=True, type=Path)
p.add_argument('--sample-app', required=True, type=Path)
p.add_argument('--work-dir', required=True, type=Path)
p.add_argument('--case', default='all')
p.add_argument('--previous-cli', type=Path, help='Optional older engine for the healthy same-version repair scenario')
a = p.parse_args()
cli = a.cli.resolve()
win = os.name == 'nt'
suffix = '.exe' if win else ''
platform = 'win-x64' if win else 'linux-x64'
app_id = 'example.setuprecovery.' + ('windows' if win else 'linux')
a.work_dir.mkdir(parents=True, exist_ok=True)
work = Path(tempfile.mkdtemp(prefix='setup-recovery-', dir=a.work_dir)).resolve()
manifest = {
    'schema_version': 1,
    'app': {'id': app_id, 'name': 'Recovery Demo', 'file_name': 'RecoveryDemo', 'publisher': 'Example'},
    'source': {'github': 'example/recovery-demo'},
    'platforms': {'windows': {'archs': ['x64'], 'main_executable': 'RecoveryDemo.exe'},
                  'linux': {'archs': ['x64'], 'main_executable': 'RecoveryDemo'}},
    'install': {'scopes': ['user', 'machine'], 'default_scope': 'user', 'allow_custom_dir': True},
    'options': [{'id': 'remember', 'type': 'bool', 'label': {'en': 'Remember', 'fr': 'Mémoriser'}, 'default': False}],
    'signing': {'mode': 'github'}
}
man = work / 'cyinstaller.json'
man.write_text(json.dumps(manifest), encoding='utf-8')
dist = work / 'dist'
dist.mkdir()
shutil.copy2(a.sample_app, dist / ('RecoveryDemo' + suffix))
changelog = work / 'CHANGELOG.md'
changelog.write_text('## [1.0.0]\n\n- Setup recovery fixture.\n', encoding='utf-8')
release = work / 'release'
environment = dict(os.environ, CYI_SANDBOX=str(work / 'package-sandbox'), CYI_TEST_NO_ELEVATION='1')

def run(program, *args, expected=0):
    result = subprocess.run([str(program), *map(str, args)], env=environment, capture_output=True, timeout=180)
    if expected is not None:
        assert result.returncode == expected, (result.returncode, expected, result.stdout.decode(errors='replace')[-3000:], result.stderr.decode(errors='replace')[-3000:])
    return result

def engine(*args, expected=0):
    return run(cli, '--json', '--non-interactive', *args, expected=expected)

engine('release', '--manifest', man, '--app-dir', dist, '--changelog', changelog, '--version', '1.0.0',
       '--platform', platform, '--out', release, '--no-websetup')
setup = release / ('RecoveryDemo-1.0.0-' + platform + ('-setup.exe' if win else '-setup.run'))
payload = release / ('RecoveryDemo-1.0.0-' + platform + '.zip')
published_manifest = release / 'cyinstaller.json'
# An older setup of the same application, for the person who only has that one at hand.
changelog.write_text('## [1.0.0]\n\n- Setup recovery fixture.\n\n## [0.9.0]\n\n- Older fixture.\n', encoding='utf-8')
engine('release', '--manifest', man, '--app-dir', dist, '--changelog', changelog, '--version', '0.9.0',
       '--platform', platform, '--out', work / 'release-older', '--no-websetup')
older_setup = work / 'release-older' / ('RecoveryDemo-0.9.0-' + platform + ('-setup.exe' if win else '-setup.run'))

def fresh(case, install_manifest=published_manifest):
    global environment
    folder = work / case
    environment = dict(os.environ, CYI_SANDBOX=str(folder / 'sandbox'), CYI_TEST_NO_ELEVATION='1')
    target = folder / 'Applications' / 'Recovery Demo-CyInstaller'  # reproduce an old incorrectly named package
    installer = a.previous_cli.resolve() if a.previous_cli and case == 'healthy-repair' else cli
    run(installer, '--json', '--non-interactive', 'install', '--manifest', install_manifest, '--payload', payload, '--version', '1.0.0', '--dir', target,
        '--set', 'remember=true', '--defaults')
    records = list((folder / 'sandbox').rglob('receipt.json'))
    assert len(records) == 1, records
    record = records[0]
    receipt = json.loads(record.read_bytes())
    for key in ['config', 'data']:
        data = Path(receipt['paths'][key]); data.mkdir(parents=True, exist_ok=True)
        (data / 'keep.txt').write_text('keep ' + key, encoding='utf-8')
    (record.parent / 'settings.json').write_text('{"channel":"beta"}', encoding='utf-8')
    return folder, target, record, receipt

def preserved(record, old):
    receipt = json.loads(record.read_bytes())
    assert receipt['app_id'] == old['app_id'] and receipt['options']['remember'] is True
    assert receipt['paths'] == old['paths'] and receipt['scope'] == old['scope']
    assert receipt['signing'] == old['signing'] and receipt['source'] == old['source']
    for key in ['config', 'data']:
        assert (Path(old['paths'][key]) / 'keep.txt').read_text() == 'keep ' + key
    return receipt

def remove_owned(target):
    assert target.resolve().is_relative_to(work) and not target.is_symlink()
    for attempt in range(5):   # simulate an incomplete uninstall; never touch a real installation
        try:
            shutil.rmtree(target); break
        except OSError:        # Windows: a file just written may still be held by a scanner
            if attempt == 4: raise
            time.sleep(0.5)

def uninstall(record, old):
    engine('uninstall', '--app', app_id, '--yes')
    assert not record.exists(), 'uninstall left an active installation receipt'
    assert (record.parent / 'settings.json').is_file()
    for key in ['config', 'data']:
        assert (Path(old['paths'][key]) / 'keep.txt').read_text() == 'keep ' + key
    if win:
        import winreg
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall' + chr(92) + app_id):
                raise AssertionError('uninstall left its Windows registration')
        except FileNotFoundError:
            pass

def missing_folder():
    folder, target, record, old = fresh('missing-folder')
    remove_owned(target)
    run(setup, '--capture-dir', folder / 'shots', '--lang', 'fr')
    receipt = preserved(record, old)
    installed = target.parent / 'Recovery Demo'
    assert Path(receipt['install_dir']) == installed
    assert (installed / ('RecoveryDemo' + suffix)).is_file()
    engine('verify', '--app', app_id)
    uninstall(record, old)

def custom_folder():
    folder, target, record, old = fresh('custom-folder')
    remove_owned(target)
    chosen = folder / 'Another parent' / 'Recovery Demo'
    chosen.mkdir(parents=True)
    document = chosen / 'keep-document.txt'; document.write_text('not owned by the installer')
    run(setup, '--silent', '--dir', chosen, expected=2)
    assert json.loads(record.read_bytes()) == old and document.read_text() == 'not owned by the installer'
    chosen = folder / 'Free parent' / 'Recovery Demo'
    run(setup, '--silent', '--dir', chosen)
    assert Path(preserved(record, old)['install_dir']) == chosen
    uninstall(record, old)

def missing_manifest(invalid=False):
    folder, target, record, old = fresh('invalid-manifest' if invalid else 'missing-manifest')
    local = target / '_cyinstall/cyinstaller.json'
    if invalid: local.write_text('{damaged', encoding='utf-8')
    else: local.unlink()
    run(setup, '--capture-dir', folder / 'shots', '--choice', 'repair', '--lang', 'fr')
    assert hashlib.sha256(local.read_bytes()).hexdigest() == old['manifest_sha256']
    preserved(record, old)
    engine('verify', '--app', app_id)
    uninstall(record, old)

def damaged_uninstall():
    folder, target, record, old = fresh('damaged-uninstall')
    (target / '_cyinstall/cyinstaller.json').unlink()
    run(target / '_cyinstall' / ('cyinstall-ui' + suffix), 'uninstall', '--app', app_id, '--capture-dir', folder / 'shots', '--lang', 'fr')
    # Windows hands over to a detached engine copy; wait for that real process's effects.
    deadline = time.monotonic() + 120
    while record.exists() and time.monotonic() < deadline: time.sleep(0.1)
    assert not record.exists(), 'the graphical uninstaller left its receipt'
    assert not (target / ('RecoveryDemo' + suffix)).exists()
    for key in ['config', 'data']: assert (Path(old['paths'][key]) / 'keep.txt').is_file()
    run(setup, '--silent', '--dir', folder / 'Reinstalled' / 'Recovery Demo')
    engine('verify', '--app', app_id)
    engine('uninstall', '--app', app_id, '--yes')
    assert not record.exists()

def trust():
    folder, target, record, old = fresh('trust')
    local = target / '_cyinstall/cyinstaller.json'; local.unlink()
    changed = json.loads(published_manifest.read_bytes()); changed['source']['github'] = 'other/repository'
    other = folder / 'other.json'; other.write_text(json.dumps(changed), encoding='utf-8')
    engine('repair', '--app', app_id, '--manifest', other, '--payload', payload, expected=4)
    assert not local.exists()
    remove_owned(target)
    engine('install', '--manifest', other, '--payload', payload, '--version', '1.0.0', '--defaults', expected=4)
    assert json.loads(record.read_bytes()) == old
    engine('install', '--manifest', published_manifest, '--payload', payload, '--version', '0.9.0', '--defaults', expected=2)
    engine('install', '--manifest', published_manifest, '--payload', payload, '--version', '1.0.0', '--defaults')
    preserved(record, old); uninstall(record, old)

def locked_receipt():
    if not win: return
    from ctypes import wintypes
    folder, target, record, old = fresh('locked-receipt')
    api = ctypes.WinDLL('kernel32', use_last_error=True)
    api.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    api.CreateFileW.restype = wintypes.HANDLE
    api.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = api.CreateFileW(str(record), 0x80000000, 1, None, 3, 0x80, None)
    assert handle != ctypes.c_void_p(-1).value
    try:
        result = engine('uninstall', '--app', app_id, '--yes', expected=None)
        assert result.returncode != 0, 'uninstall falsely reported success while its receipt was locked'
        assert record.exists()
    finally:
        api.CloseHandle(handle)
    run(setup, '--silent', '--dir', folder / 'Recovered' / 'Recovery Demo')
    preserved(record, old); uninstall(record, old)

def failed_reinstall():
    folder, target, record, old = fresh('failed-reinstall')
    remove_owned(target)
    changed = json.loads(published_manifest.read_bytes())
    changed['hooks'] = {'post_install': {'run': '{install_dir}/missing-recovery-hook', 'on_failure': 'abort'}}
    broken = folder / 'broken.json'; broken.write_text(json.dumps(changed), encoding='utf-8')
    engine('install', '--manifest', broken, '--payload', payload, '--version', '1.0.0', '--defaults', expected=15)
    assert json.loads(record.read_bytes()) == old, 'failed reinstall discarded the previous record'
    assert not (target.parent / 'Recovery Demo').exists()
    if win:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall' + chr(92) + app_id) as registry:
            assert Path(winreg.QueryValueEx(registry, 'InstallLocation')[0]) == target
    engine('install', '--manifest', published_manifest, '--payload', payload, '--version', '1.0.0', '--defaults')
    preserved(record, old); uninstall(record, old)

def healthy_repair():
    folder, target, record, old = fresh('healthy-repair')
    run(setup, '--capture-dir', folder / 'shots', '--choice', 'repair', '--lang', 'fr')
    receipt = preserved(record, old)
    bundled = target / '_cyinstall' / ('cyinstall' + suffix)
    assert hashlib.sha256(bundled.read_bytes()).digest() == hashlib.sha256(cli.read_bytes()).digest()
    if a.previous_cli:
        assert receipt['engine']['version'] != old['engine']['version'], 'repair did not record the upgraded engine'
    engine('verify', '--app', app_id); uninstall(record, old)

def signed_trust():
    private = work / 'private-fixture-key'
    result = engine('keygen', '--out', private)
    public = [json.loads(line) for line in result.stdout.decode().splitlines() if line.startswith('{')][-1]['public_key']
    signed = json.loads(published_manifest.read_bytes())
    signed['signing'] = {'mode': 'ed25519', 'publisher_key': public}
    file = work / 'signed.json'; file.write_text(json.dumps(signed), encoding='utf-8')
    folder, target, record, old = fresh('signed-trust', file)
    remove_owned(target)
    engine('install', '--manifest', published_manifest, '--payload', payload, '--version', '1.0.0', '--defaults', expected=4)
    assert json.loads(record.read_bytes()) == old, 'reinstall weakened the signing authority'
    uninstall(record, old)

def default_install(case, installer=None, *options):
    """The setup itself, with its default folder: what a person gets by running it."""
    global environment
    folder = work / case
    environment = dict(os.environ, CYI_SANDBOX=str(folder / 'sandbox'), CYI_TEST_NO_ELEVATION='1')
    run(installer or setup, '--silent', *options)
    records = list((folder / 'sandbox').rglob('receipt.json'))
    assert len(records) == 1, records
    receipt = json.loads(records[0].read_bytes())
    return folder, Path(receipt['install_dir']), records[0], receipt

def registered():
    if not win: return None
    import winreg
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\CyInstaller-Sandbox\HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall' + chr(92) + app_id):
            return True
    except FileNotFoundError:
        return False

def remove_application(record):
    engine('uninstall', '--app', app_id, '--yes')
    assert not record.exists() and not registered()

def leftover_folder():
    """An uninstallation keeps the files it did not install: its folder never blocks the next setup."""
    folder, target, record, old = default_install('leftover-folder')
    note = target / 'written by the application.log'; note.write_text('kept', encoding='utf-8')
    remove_application(record)
    assert note.read_text() == 'kept' and not (target / ('RecoveryDemo' + suffix)).exists()
    occupied = folder / 'Occupied' / 'Recovery Demo'; occupied.mkdir(parents=True)
    (occupied / 'document.txt').write_text('not ours', encoding='utf-8')
    run(setup, '--silent', '--dir', occupied, expected=2)     # a folder that is not this application's is still refused
    assert [p.name for p in occupied.iterdir()] == ['document.txt'] and not record.exists()
    run(setup, '--capture-dir', folder / 'shots', '--lang', 'fr')     # the window, default folder
    assert (target / ('RecoveryDemo' + suffix)).is_file() and note.read_text() == 'kept'
    engine('verify', '--app', app_id)
    remove_application(record)
    assert note.read_text() == 'kept'
    run(setup, '--silent')                                             # and silently, as often as wanted
    engine('verify', '--app', app_id)
    remove_application(record)

def window_takes_over():
    """The receipt is lost: the window installs over the installation, as the silent setup does."""
    folder, target, record, old = default_install('window-takes-over')
    record.unlink()
    run(setup, '--capture-dir', folder / 'shots', '--lang', 'fr')
    assert record.exists()
    engine('verify', '--app', app_id)
    remove_application(record)

def lost_records():
    """Neither the receipt nor the manifest copy is left: the setup still installs, then uninstalls."""
    for mode in ('silent', 'window'):
        folder, target, record, old = default_install('lost-records-' + mode)
        record.unlink(); (target / '_cyinstall/cyinstaller.json').unlink()
        (target / 'obsolete.dat').write_text('a file of an older version', encoding='utf-8')
        if mode == 'silent': run(setup, '--silent')
        else: run(setup, '--capture-dir', folder / 'shots', '--lang', 'fr')
        assert record.exists() and (target / 'obsolete.dat').is_file()
        engine('verify', '--app', app_id)
        remove_application(record)

def older_setup_only():
    """The folder is gone and only an older setup is at hand: its window removes the stale registration."""
    folder, target, record, old = default_install('older-setup')
    remove_owned(target)
    run(older_setup, '--silent', expected=2)       # silently it cannot ask: refused, nothing changed
    assert json.loads(record.read_bytes()) == old
    run(older_setup, '--capture-dir', folder / 'shots', '--choice', 'uninstall', '--lang', 'fr')
    deadline = time.monotonic() + 120
    while record.exists() and time.monotonic() < deadline: time.sleep(0.1)
    assert not record.exists() and not registered()
    run(older_setup, '--silent')
    engine('verify', '--app', app_id)
    assert json.loads(record.read_bytes())['version'] == '0.9.0'
    remove_application(record)

def newer_setup():
    """A setup of a newer version never answers that the manifest copy is missing."""
    # The folder is gone: the application is installed again, in the version of the setup.
    folder, target, record, old = default_install('newer-setup-folder-gone', older_setup)
    assert old['version'] == '0.9.0'
    remove_owned(target)
    run(setup, '--silent')
    assert json.loads(record.read_bytes())['version'] == '1.0.0'
    engine('verify', '--app', app_id)
    remove_application(record)
    # The folder is there but its manifest copy is lost: the setup updates with its own manifest.
    folder, target, record, old = default_install('newer-setup-manifest-lost', older_setup)
    (target / '_cyinstall/cyinstaller.json').unlink()
    if win: run(setup, '--capture-dir', folder / 'shots', '--choice', 'upgrade', '--lang', 'fr')
    else: run(setup, '--silent')
    assert json.loads(record.read_bytes())['version'] == '1.0.0'
    engine('verify', '--app', app_id)
    remove_application(record)

def wait_removed(target, record):
    # Windows hands over to a detached engine copy; wait for that real process's effects.
    deadline = time.monotonic() + 120
    while (target.exists() or record.exists()) and time.monotonic() < deadline: time.sleep(0.1)
    assert not target.exists() and not record.exists() and not registered()

def silent_again():
    """Run again without a window, the setup repairs what is damaged and updates an older version."""
    program = 'RecoveryDemo' + suffix
    folder, target, record, old = default_install('silent-again')
    run(setup, '--silent', expected=18)                 # nothing is wrong: already installed
    (target / program).unlink()
    run(setup, '--silent')                              # a file is missing: put back
    assert (target / program).is_file()
    engine('verify', '--app', app_id)
    (target / '_cyinstall/cyinstaller.json').unlink()
    run(setup, '--silent')                              # the manifest copy is lost: restored
    assert hashlib.sha256((target / '_cyinstall/cyinstaller.json').read_bytes()).hexdigest() == old['manifest_sha256']
    engine('verify', '--app', app_id)
    run(setup, '--silent', expected=18)
    remove_application(record)
    # Another version, the same on every system: a newer setup updates, an older one changes nothing
    # unless a downgrade is asked for.
    folder, target, record, old = default_install('silent-again-other-version', older_setup)
    (target / 'written by the application.log').write_text('kept', encoding='utf-8')
    run(setup, '--silent')
    assert json.loads(record.read_bytes())['version'] == '1.0.0'
    engine('verify', '--app', app_id)
    run(older_setup, '--silent')
    assert json.loads(record.read_bytes())['version'] == '1.0.0'
    run(older_setup, '--silent', '--allow-downgrade')
    assert json.loads(record.read_bytes())['version'] == '0.9.0'
    assert (target / 'written by the application.log').read_text() == 'kept'
    engine('verify', '--app', app_id)
    remove_application(record)

def lost_receipt_uninstall():
    """The receipt is lost: the application is still removed, from the system settings or the command line."""
    installed_engine = lambda target, name: target / '_cyinstall' / (name + suffix)
    folder, target, record, old = default_install('lost-receipt-uninstall')
    record.unlink()
    run(installed_engine(target, 'cyinstall-ui'), 'uninstall', '--app', app_id, '--capture-dir', folder / 'shots', '--lang', 'fr')
    wait_removed(target, record)
    run(setup, '--silent')                              # nor the manifest copy: command line
    record.unlink(); (target / '_cyinstall/cyinstaller.json').unlink()
    (target / 'written by the application.log').write_text('gone with the folder', encoding='utf-8')
    run(installed_engine(target, 'cyinstall'), '--json', '--non-interactive', 'uninstall', '--app', app_id, '--yes')
    wait_removed(target, record)
    if win:                                              # only the Apps & features entry is left
        run(setup, '--silent')
        remove_owned(target); remove_owned(record.parent)
        assert registered()
        engine('uninstall', '--app', app_id, '--yes')
        assert not registered()
        engine('uninstall', '--app', app_id, '--yes', expected=11)
    run(setup, '--silent')
    engine('verify', '--app', app_id)
    remove_application(record)

def machine_scope():
    """For all users (the sandbox stands for the elevation): the same ways out."""
    folder, target, record, old = default_install('machine-scope', None, '--scope', 'machine')
    assert old['scope'] == 'machine'
    note = target / 'written by the application.log'; note.write_text('kept', encoding='utf-8')
    engine('uninstall', '--app', app_id, '--yes')
    assert not record.exists() and note.read_text() == 'kept'
    run(setup, '--silent', '--scope', 'machine')        # the folder its uninstallation left
    assert json.loads(record.read_bytes())['scope'] == 'machine' and note.read_text() == 'kept'
    engine('verify', '--app', app_id)
    (target / ('RecoveryDemo' + suffix)).unlink()
    run(setup, '--silent', '--scope', 'machine')        # damaged: repaired
    engine('verify', '--app', app_id)
    record.unlink()
    run(target / '_cyinstall' / ('cyinstall' + suffix), '--json', '--non-interactive', 'uninstall', '--app', app_id, '--yes')
    deadline = time.monotonic() + 120
    while (target.exists() or record.exists()) and time.monotonic() < deadline: time.sleep(0.1)
    assert not target.exists() and not record.exists()

def running_application():
    """The application is open and does not close: nothing is half removed, and it works once closed."""
    folder, target, record, old = default_install('running-application')
    app = subprocess.Popen([str(target / ('RecoveryDemo' + suffix)), '--wait'], env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(1.0)
        engine('uninstall', '--app', app_id, '--yes', expected=7)
        assert json.loads(record.read_bytes()) == old and registered()
        engine('verify', '--app', app_id)
    finally:
        app.kill(); app.wait()
    remove_application(record)
    assert not target.exists()

cases = {'missing-folder': missing_folder, 'custom-folder': custom_folder, 'missing-manifest': missing_manifest,
         'invalid-manifest': lambda: missing_manifest(True), 'damaged-uninstall': damaged_uninstall,
         'trust': trust, 'locked-receipt': locked_receipt, 'failed-reinstall': failed_reinstall,
         'healthy-repair': healthy_repair, 'signed-trust': signed_trust,
         'leftover-folder': leftover_folder, 'window-takes-over': window_takes_over, 'lost-records': lost_records,
         'older-setup': older_setup_only, 'newer-setup': newer_setup, 'silent-again': silent_again,
         'lost-receipt-uninstall': lost_receipt_uninstall, 'machine-scope': machine_scope,
         'running-application': running_application}
assert a.case == 'all' or a.case in cases
xserver = None
try:
    if not win:
        read_fd, write_fd = os.pipe()
        xlog = (work / 'xvfb.log').open('wb')
        xserver = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-screen', '0', '1280x1024x24', '-nolisten', 'tcp', '-ac'],
                                   pass_fds=(write_fd,), stdout=xlog, stderr=xlog)
        os.close(write_fd)
        assert select.select([read_fd], [], [], 30)[0], 'private Xvfb display did not start'
        number = os.read(read_fd, 128).decode().strip(); os.close(read_fd)
        if number.isdigit():
            runtime = work / 'runtime'; runtime.mkdir(mode=0o700)
            os.environ.update(DISPLAY=':' + number, XDG_RUNTIME_DIR=str(runtime), SDL_VIDEODRIVER='x11')
            os.environ.pop('XAUTHORITY', None); os.environ.pop('WAYLAND_DISPLAY', None)
        else:
            # No private display: where the session owns the X socket folder (WSLg mounts its own,
            # which takes no other socket), its display is used. Captured windows stay hidden.
            xserver.kill(); xserver.wait(); xserver = None
            assert os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY'), 'Xvfb failed to allocate a display, and the session has none'
            print('Private Xvfb unavailable: using the display of the session.', flush=True)
    for name, test in cases.items():
        if a.case not in ['all', name]: continue
        if name == 'locked-receipt' and not win:
            print('Skipped locked-receipt: Windows sharing-lock behavior.', flush=True); continue
        if name == 'running-application' and not win:
            print('Skipped running-application: an open application does not block on Linux.', flush=True); continue
        print('Testing', name, flush=True); test(); print('Passed', name, flush=True)
    print('Setup recovery and uninstall checks passed.', flush=True)
finally:
    if xserver:
        xserver.terminate()
        try: xserver.wait(timeout=15)
        except subprocess.TimeoutExpired: xserver.kill(); xserver.wait()
        xlog.close()
