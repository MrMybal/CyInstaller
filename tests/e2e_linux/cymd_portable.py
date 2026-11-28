"""Opt-in real-application acceptance: CyMD Help menu -> signed portable update -> relaunch.

Requires an already built, portable-ready CyMD Linux directory and an Xvfb display.
The application must expose its Node inspector on the loopback port supplied here.
No application/update result is mocked; only its actual menu is driven by the inspector.
"""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import signal
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import urllib.request
import urllib.parse
import zipfile

EDITOR = "process.mainModule.require('electron').BrowserWindow.getAllWindows().find(w=>w.webContents.getURL().includes('/dist/index.html'))"


class Inspector:
    def __init__(self, port):
        with urllib.request.urlopen(f'http://127.0.0.1:{port}/json/list', timeout=2) as reply:
            endpoint = json.load(reply)[0]['webSocketDebuggerUrl']
        url = urllib.parse.urlsplit(endpoint)
        self.socket = socket.create_connection((url.hostname, url.port), timeout=5)
        self.pending = b''
        self.sequence = 0
        key = base64.b64encode(os.urandom(16)).decode()
        self.socket.sendall((f'GET {url.path} HTTP/1.1\r\nHost: {url.netloc}\r\nUpgrade: websocket\r\n'
                             f'Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
        header = b''
        while b'\r\n\r\n' not in header:
            header += self.socket.recv(4096)
        header, self.pending = header.split(b'\r\n\r\n', 1)
        assert header.startswith(b'HTTP/1.1 101'), header
        expected = base64.b64encode(hashlib.sha1((key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest())
        assert expected in header

    def read(self, count):
        while len(self.pending) < count:
            chunk = self.socket.recv(max(4096, count - len(self.pending)))
            if not chunk:
                raise EOFError('Inspector closed')
            self.pending += chunk
        value, self.pending = self.pending[:count], self.pending[count:]
        return value

    def send(self, payload, opcode=1):
        mask = os.urandom(4)
        size = len(payload)
        header = bytes([0x80 | opcode])
        header += bytes([0x80 | size]) if size < 126 else bytes([0xfe]) + struct.pack('!H', size) if size < 65536 else bytes([0xff]) + struct.pack('!Q', size)
        self.socket.sendall(header + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(payload)))

    def receive(self):
        parts = b''
        while True:
            first, second = self.read(2)
            opcode, size = first & 15, second & 127
            if size == 126:
                size = struct.unpack('!H', self.read(2))[0]
            elif size == 127:
                size = struct.unpack('!Q', self.read(8))[0]
            assert size < 16 * 1024 * 1024
            mask = self.read(4) if second & 128 else None
            value = self.read(size)
            if mask:
                value = bytes(c ^ mask[i % 4] for i, c in enumerate(value))
            if opcode == 8:
                raise EOFError('Inspector closed')
            if opcode == 9:
                self.send(value, 10)
                continue
            if opcode in (0, 1):
                parts += value
                if first & 128:
                    return json.loads(parts)

    def evaluate(self, expression):
        self.sequence += 1
        self.send(json.dumps({'id': self.sequence, 'method': 'Runtime.evaluate', 'params': {
            'expression': expression, 'awaitPromise': True, 'returnByValue': True}}).encode())
        while True:
            message = self.receive()
            if message.get('id') == self.sequence:
                assert 'error' not in message, message
                result = message['result']
                assert 'exceptionDetails' not in result, result
                return result['result'].get('value')

    def close(self):
        self.socket.close()


def eventually(action, timeout=60):
    deadline = time.monotonic() + timeout
    last_error = None
    while time.monotonic() < deadline:
        try:
            result = action()
            if result:
                return result
        except (OSError, EOFError, ValueError, AssertionError) as error:
            last_error = error
        time.sleep(.2)
    raise AssertionError(f'Timed out: {last_error}')


def extract(archive, destination):
    destination.mkdir(parents=True)
    with zipfile.ZipFile(archive) as package:
        for entry in package.infolist():
            target = (destination / entry.filename).resolve()
            assert target.is_relative_to(destination.resolve())
            package.extract(entry, destination)
            if not entry.is_dir():
                target.chmod((entry.external_attr >> 16) & 0o777 or 0o644)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('engine', 'app-dir', 'work'):
        parser.add_argument('--' + argument, type=Path, required=True)
    parser.add_argument('--version', default='0.1.7')
    parser.add_argument('--next-version', default='0.1.8')
    parser.add_argument('--inspector-port', type=int, default=9237)
    parser.add_argument('--prepared-releases', type=Path,
                        help='Reuse immutable acceptance releases instead of recompressing Electron')
    args = parser.parse_args()
    assert os.name == 'posix' and os.environ.get('DISPLAY'), 'Run inside xvfb-run on Linux'
    args.work.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='cymd-', dir=args.work)).resolve()
    assert work.is_relative_to(args.work.resolve())
    engine, app_input = args.engine.resolve(), args.app_dir.resolve()
    if not args.prepared_releases:
        publisher_input = work / 'publisher-input'
        shutil.copytree(app_input, publisher_input)
        app_input = publisher_input
    reports = work / 'reports'
    reports.mkdir()
    env = dict(os.environ, CYI_SANDBOX=str(work / 'sandbox'), CYI_RELEASES_DIR=str(work / 'releases'),
               XDG_CONFIG_HOME=str(work / 'outside-config'), XDG_CACHE_HOME=str(work / 'outside-cache'),
               XDG_DATA_HOME=str(work / 'outside-data'))

    def run(program, *arguments, name=None, expected=0, timeout=240):
        result = subprocess.run([str(program), *map(str, arguments)], env=env, capture_output=True, timeout=timeout)
        if name:
            (reports / name).write_bytes(result.stdout + result.stderr)
        assert result.returncode == expected, (program, arguments, result.returncode, result.stdout[-4000:], result.stderr[-4000:])
        return result.stdout.decode('utf-8')

    def write(path, value):
        path.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding='utf-8')

    if not args.prepared_releases:
        run(engine, 'keygen', '--out', work / 'keys', name='keygen.log')
    manifest = {'schema_version': 1, 'app': {'id': 'fr.cyberalien.cymd', 'name': 'CyMD', 'publisher': 'Cyberalien'},
                'source': {'github': 'example/CyMDPortableAcceptance'},
                'platforms': {'linux': {'archs': ['x64'], 'main_executable': 'CyMD'}},
                'portable': {'linux': True}, 'update': {'confirm_startup': True},
                'processes': {'close_strategy': 'graceful', 'graceful_timeout_s': 5},
                'signing': {'publisher_key': (work / 'keys/publisher.pub').read_text().strip() if not args.prepared_releases else
                            json.loads((args.prepared_releases / 'cyinstaller.json').read_text())['signing']['publisher_key']}}
    manifest_file = work / 'cyinstaller.json'
    write(manifest_file, manifest)
    package_file = app_input / 'resources/app/package.json'
    package = json.loads(package_file.read_text(encoding='utf-8'))
    assert package['name'] == 'cymd' and (app_input / 'resources/app/dist/index.html').is_file()
    previous = None
    archives = []
    for version in (args.version, args.next_version):
        if args.prepared_releases:
            output = args.prepared_releases.resolve() / ('release-' + version)
            assert json.loads((output / 'update.json').read_text())['app_id'] == 'fr.cyberalien.cymd'
            archives.append(next(output.glob('*-portable.zip')))
            feed = work / 'releases/example/CyMDPortableAcceptance' / ('v' + version)
            feed.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(output, feed, copy_function=os.link)
            continue
        package['version'] = version
        write(package_file, package)
        changelog = work / 'CHANGELOG.md'
        changelog.write_text('## [' + version + ']\n\n- Isolated real CyMD portable update acceptance.\n', encoding='utf-8')
        output = work / ('release-' + version)
        command = ['release', '--manifest', manifest_file, '--changelog', changelog, '--app-dir', app_input,
                   '--platform', 'linux-x64', '--version', version, '--out', output, '--key', work / 'keys/publisher.key']
        if previous:
            command += ['--previous', previous]
        run(engine, *command, name='release-' + version + '.log')
        previous = output / 'update.json'
        archives.append(next(output.glob('*-portable.zip')))
        feed = work / 'releases/example/CyMDPortableAcceptance' / ('v' + version)
        feed.parent.mkdir(parents=True, exist_ok=True)
        shutil.copytree(output, feed, copy_function=os.link)
    portable = work / 'CyMD portable initial'
    extract(archives[0], portable)
    second = work / 'CyMD second copy'
    extract(archives[0], second)
    second_receipt = (second / '_cyinstall/state/receipt.json').read_bytes()
    moved = work / 'CyMD portable déplacé'
    shutil.move(portable, moved)
    portable = moved
    data = portable / 'UserData/data'
    config = portable / 'UserData/config'
    data.mkdir(parents=True)
    config.mkdir(parents=True)
    note = data / 'portable-note.md'
    note.write_text('# Real portable CyMD update\n\nDocument utilisateur préservé — Windows et Linux.\n', encoding='utf-8')
    original_note = note.read_bytes()
    write(config / 'language.json', {'language': 'en'})
    original_language = (config / 'language.json').read_bytes()
    application = None
    inspectors = []
    application_pids = set()
    updater_pids = set()
    app_log = (reports / 'application.log').open('wb')

    def connect_version(version):
        inspector = Inspector(args.inspector_port)
        try:
            state = inspector.evaluate("(() => { const {app,BrowserWindow}=process.mainModule.require('electron'); return {version:app.getVersion(),packaged:app.isPackaged,pid:process.pid,userData:app.getPath('userData'),windows:BrowserWindow.getAllWindows().length,argv:process.argv}; })()")
            assert state['version'] == version and state['windows'] > 0, state
            assert state['packaged'] and Path(state['userData']).resolve() == config.resolve(), state
        except Exception:
            inspector.close()
            raise
        inspectors.append(inspector)
        application_pids.add(state['pid'])
        return inspector, state

    def window():
        result = subprocess.run(['xdotool', 'search', '--onlyvisible', '--name', '^Update - CyMD$'], capture_output=True, env=env)
        if result.returncode == 0:
            identifier = result.stdout.decode().splitlines()[-1]
            updater_pids.add(int(run('xdotool', 'getwindowpid', identifier).strip()))
            return identifier

    def click(identifier, button):
        geometry = dict(line.split('=', 1) for line in run('xdotool', 'getwindowgeometry', '--shell', identifier).splitlines())
        width, height = int(geometry['WIDTH']), int(geometry['HEIGHT'])
        x = width - 70 if button in ('later', 'close') else width - 188
        run('xdotool', 'mousemove', '--window', identifier, x, height - 20, 'click', '1')

    menu_command = "(() => { const {Menu}=process.mainModule.require('electron'); const find=menu=>{ for(const item of menu.items){ if(/updates|mises.*jour/i.test(item.label) && typeof item.click==='function')return item; const nested=item.submenu&&find(item.submenu);if(nested)return nested; } }; const item=find(Menu.getApplicationMenu());if(!item)throw Error('Real update menu not found');item.click();return item.label; })()"
    try:
        application = subprocess.Popen([str(portable / 'CyMD'), str(note)], env=env, stdout=app_log, stderr=app_log, start_new_session=True)
        inspector, before = eventually(lambda: connect_version(args.version))
        def document_text():
            return inspector.evaluate(EDITOR + ".webContents.executeJavaScript('document.body.innerText')") or ''
        eventually(lambda: 'Real portable CyMD update' in document_text())
        print('Real CyMD editor loaded its portable document.', flush=True)
        png = inspector.evaluate(EDITOR + ".webContents.capturePage().then(image=>image.toPNG().toString('base64'))")
        (reports / 'cymd-before.png').write_bytes(base64.b64decode(png))
        menu_label = inspector.evaluate(menu_command)
        print('Invoked actual application menu: ' + menu_label, flush=True)
        updater = eventually(window)
        print('CyInstaller update window opened from CyMD.', flush=True)
        click(updater, 'later')
        eventually(lambda: not window())
        assert application.poll() is None, 'Later closed the application'
        assert json.loads((portable / '_cyinstall/state/receipt.json').read_text())['version'] == args.version
        time.sleep(.5)
        inspector.evaluate(menu_command)
        updater = eventually(window)
        # An attached Node debugger can hold Electron's shutdown open. Disconnect
        # before requesting replacement so normal application close is exercised.
        inspector.close()
        click(updater, 'update')
        print('Accepted the signed update; waiting for replacement and relaunch.', flush=True)
        eventually(lambda: json.loads((portable / '_cyinstall/state/receipt.json').read_text())['version'] == args.next_version, timeout=180)
        after_inspector, after = eventually(lambda: connect_version(args.next_version))
        assert after['pid'] != before['pid']
        assert '--cy-updated-from' in after['argv'] and args.version in after['argv'], after
        assert note.read_bytes() == original_note
        assert (config / 'language.json').read_bytes() == original_language
        assert (second / '_cyinstall/state/receipt.json').read_bytes() == second_receipt
        assert not (work / 'outside-config/cymd').exists()
        after_inspector.evaluate("process.mainModule.require('electron').app.emit('second-instance',null,[process.execPath," + json.dumps(str(note)) + "],process.cwd());true")
        eventually(lambda: 'Real portable CyMD update' in (after_inspector.evaluate(EDITOR + ".webContents.executeJavaScript('document.body.innerText')") or ''))
        png = after_inspector.evaluate(EDITOR + ".webContents.capturePage().then(image=>image.toPNG().toString('base64'))")
        (reports / 'cymd-after.png').write_bytes(base64.b64decode(png))
        run(portable / '_cyinstall/cyinstall', 'verify', name='verify-after.log')
        result = {'application': 'CyMD', 'menu': menu_label, 'before': before, 'after': after,
                  'signed_portable_update': True, 'later_keeps_app_running': True, 'real_editor_document_loaded': True,
                  'moved_before_update': True, 'relaunch_metadata': True, 'documents_preserved': True,
                  'real_language_setting_preserved': True, 'other_copy_unchanged': True, 'global_profile_untouched': True,
                  'portable': str(portable), 'reports': str(reports)}
        write(reports / 'result.json', result)
        write(args.work / 'latest-real-app.json', result)
        print(json.dumps(result, ensure_ascii=False), flush=True)
    finally:
        for inspector in inspectors:
            try:
                inspector.evaluate("process.mainModule.require('electron').app.quit();true")
            except Exception:
                pass
            inspector.close()
        time.sleep(1)
        for pid in application_pids | updater_pids:
            try:
                image = Path(f'/proc/{pid}/exe').resolve()
                if image.is_relative_to(portable):
                    os.kill(pid, signal.SIGTERM)
            except (FileNotFoundError, ProcessLookupError, PermissionError):
                pass
        if application and application.poll() is None:
            application.terminate()
            application.wait(timeout=8)
        app_log.close()


if __name__ == '__main__':
    main()
