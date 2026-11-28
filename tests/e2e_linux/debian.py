"""Linux .run/.deb release and optional APT configuration tests.

Default: generate and inspect packages without installing anything.
--install: opt-in real APT lifecycle on a uniquely named disposable test application;
requires root and always removes that package. Uses a private network/mount namespace and HTTPS fixture to exercise the production
GitHub transport without changing host names or certificate trust outside the test.
"""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
import sys
import uuid
import runpy
import pwd
import hashlib
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cli', required=True)
    parser.add_argument('--sample-app', required=True)
    parser.add_argument('--work-dir', required=True)
    parser.add_argument('--install', action='store_true')
    parser.add_argument('--verification-mode', choices=('ed25519','github'), default='ed25519')
    parser.add_argument('--legacy-key-rotation', action='store_true', help='Exercise Ed25519 rotation using update metadata predating signing.mode')
    parser.add_argument('--private-network-fixture', action='store_true', help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.install:
        assert os.geteuid() == 0, '--install requires root'
        if not args.private_network_fixture:
            os.environ['CYI_DEB_TEST_PARENT_MOUNT_NS'] = os.readlink('/proc/self/ns/mnt')
            os.execv('/usr/bin/unshare', ['unshare', '--mount', '--net', '--pid', '--fork', '--mount-proc', '--propagation', 'private',
                     sys.executable, '-I', str(Path(__file__).resolve()), *sys.argv[1:], '--private-network-fixture'])
        assert os.environ.get('CYI_DEB_TEST_PARENT_MOUNT_NS') and os.readlink('/proc/self/ns/mnt') != os.environ['CYI_DEB_TEST_PARENT_MOUNT_NS'], 'native HTTPS fixtures require a private mount namespace'
    cli = Path(args.cli).resolve()
    base = Path(args.work_dir).resolve()
    base.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='debian-', dir=base))
    suffix = str(os.getpid()) + '-' + uuid.uuid4().hex[:8]
    app_id = 'example.cyinstaller-deb-' + suffix
    package = 'cyinstaller-deb-test-' + suffix
    root = Path('/opt') / app_id
    repo = 'example/CyInstallerDebTest'
    releases = work / 'releases'
    env = dict(os.environ, CYI_RELEASES_DIR=str(releases), LC_ALL='C.UTF-8')
    env.pop('CYI_SANDBOX', None)
    checks = []

    def execute(command, expected=0, timeout=240, environment=env):
        p = subprocess.run([str(s) for s in command], env=environment, capture_output=True, text=True, timeout=timeout)
        assert p.returncode == expected, f'{command}\nexit {p.returncode}, expected {expected}\n{p.stdout}\n{p.stderr}'
        result = {}
        for line in p.stdout.splitlines():
            try:
                event = json.loads(line)
            except ValueError:
                continue
            if event.get('type') == 'result':
                result = event
        return result, p.stdout

    def engine(*command, expected=0):
        return execute([cli, '--json', *command], expected)[0]

    def check(condition, message):
        assert condition, message
        checks.append(message)
        print('ok  ' + message, flush=True)

    keys = engine('keygen', '--out', work / 'keys')
    if args.legacy_key_rotation:
        assert args.verification_mode=='ed25519'
        replacement_keys=engine('keygen','--out',work/'replacement-keys')
    manifest_file = work / 'project' / '.cyinstaller' / 'cyinstaller.json'
    manifest_file.parent.mkdir(parents=True)
    application = work / 'application'
    application.mkdir()
    shutil.copy2(args.sample_app, application / 'application')
    (application / 'version.txt').write_text('1.0.0\n')
    (application / 'omit.pdb').write_text('not shipped')
    manifest = {
        'schema_version': 1,
        'app': {'id': app_id, 'name': 'CyInstaller Debian Test', 'publisher': 'Example', 'file_name': 'DebTest'},
        'source': {'github': repo},
        'platforms': {'linux': {'main_executable': 'application', 'archs': ['x64']}},
        'files': {'exclude': ['*.pdb']},
        'update': {'confirm_startup': True, 'confirm_attempts': 3},
        'signing': {'publisher_key': keys['public_key']} if args.verification_mode=='ed25519' else {'mode':'github'},
        'linux_packages': {'run': True, 'deb': {'enabled': True, 'package': package, 'maintainer': 'Example <packages@example.invalid>'}},
    }
    changelog = work / 'project' / 'CHANGELOG.md'
    changelog.write_text('## [1.2.0]\n\n<!-- cyinstaller: severity=critical -->\n- Mandatory.\n\n'
                         '## [1.1.0]\n\n- Update.\n\n## [1.0.0]\n\n- Initial.\n')

    def release(version, destination=None):
        private=work/'keys/publisher.key';extra=[]
        if args.legacy_key_rotation:
            rotated=version!='1.0.0'
            manifest['signing']={'publisher_key':replacement_keys['public_key'] if rotated else keys['public_key']}
            if rotated:private=work/'replacement-keys/publisher.key';extra=['--rotate-from',work/'keys/publisher.key']
        manifest_file.write_text(json.dumps(manifest))
        (application / 'version.txt').write_text(version + '\n')
        destination = destination or releases / repo / ('v' + version)
        engine('release', '--manifest', manifest_file, '--app-dir', application, '--changelog', changelog,
               '--version', version, '--out', destination, '--key', private,*extra)
        if args.legacy_key_rotation:
            metadata=destination/'update.json';document=json.loads(metadata.read_text());document.pop('signing')
            metadata.write_text(json.dumps(document,indent=2));engine('sign',metadata,'--key',private)
            (destination/'SHA256SUMS.txt').write_text(''.join(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.name+'\n' for p in sorted(destination.iterdir()) if p.is_file() and p.name!='SHA256SUMS.txt'))
        return destination

    v1 = release('1.0.0')
    v2 = release('1.1.0')
    later = release('1.2.0', work / 'later')   # mandatory, published during the installed lifecycle only
    if args.legacy_key_rotation:
        check('signing' not in json.loads((v2/'update.json').read_text()) and bool(json.loads((v2/'update.json').read_text())['key_rotations']), 'legacy Ed25519 metadata carries an authorized key rotation without signing.mode')
    deb1, deb2 = [directory / f'DebTest-{version}-linux-x64.deb' for directory, version in [(v1, '1.0.0'), (v2, '1.1.0')]]
    check(deb1.is_file() and (v1 / 'DebTest-1.0.0-linux-x64-setup.run').is_file(), 'same release contains selected .deb and .run formats')
    update = json.loads((v2 / 'update.json').read_text())
    check('deb' in update['assets']['linux-x64'] and 'setup' in update['assets']['linux-x64'], 'signed update metadata includes both format assets')
    extracted = work / 'extracted'
    execute(['dpkg-deb', '-x', deb1, extracted])
    package_root = extracted / root.relative_to('/')
    check((package_root / '_cyinstall/cyinstall').stat().st_mode & 0o111, 'Debian package includes an executable local updater')
    check(not (package_root / 'omit.pdb').exists(), 'Debian output respects excluded files')
    check(not (extracted / 'etc/apt').exists() and not (extracted / 'usr/share/keyrings').exists(), 'default GitHub mode adds no publisher APT source or key')
    template = (package_root / '_cyinstall/deb-install.json').read_text()
    check(str(work) not in template and '/home/' not in template and 'ed25519-secret:' not in template, 'public package metadata contains no build-host home, workspace or signing secret')
    control = work / 'control'
    execute(['dpkg-deb', '-e', deb1, control])
    check(all((control / name).stat().st_mode & 0o111 for name in ['preinst', 'postinst', 'prerm']), 'native package lifecycle scripts are executable')
    check((extracted / f'usr/share/applications/{package}.desktop').is_file(), 'native desktop launcher is part of the package')
    packed = work / 'packed.deb'
    result = engine('pack', '--manifest', manifest_file, '--payload', v1 / 'DebTest-1.0.0-linux-x64.zip', '--version', '1.0.0',
                    '--out', packed, '--format', 'deb')
    check(packed.is_file() and result.get('file') == str(packed) and result.get('format') == 'deb',
          'pack --format deb writes a single package and reports it')

    manifest['linux_packages']['run'] = False
    only_deb = release('1.1.0', work / 'deb-only')
    check(not any(only_deb.glob('*.run')) and any(only_deb.glob('*.deb')), '.deb-only selection omits .run and websetup')
    manifest['linux_packages']['run'] = True
    manifest['linux_packages']['deb']['enabled'] = False
    only_run = release('1.1.0', work / 'run-only')
    check(not any(only_run.glob('*.deb')) and any(only_run.glob('*.run')), '.run-only selection retains the existing installer path')

    if shutil.which('gpg'):
        # gpg-agent uses a Unix-domain socket: keep GNUPGHOME below its path limit.
        with tempfile.TemporaryDirectory(prefix='cyi-gpg-') as short_home:
            home = Path(short_home)
            try:
                execute(['gpg', '--batch', '--homedir', home, '--pinentry-mode', 'loopback', '--passphrase', '', '--quick-generate-key',
                         'CyInstaller Test <packages@example.invalid>', 'ed25519', 'sign', '1d'])
                _, public_key = execute(['gpg', '--batch', '--homedir', home, '--armor', '--export'])
            finally:
                subprocess.run(['gpgconf', '--homedir', str(home), '--kill', 'gpg-agent'], capture_output=True)
        (manifest_file.parent / 'archive.asc').write_text(public_key)
        manifest['linux_packages']['deb']['enabled'] = True
        manifest['linux_packages']['deb']['apt'] = {'enabled': True, 'uri': 'https://packages.example.invalid/app', 'suite': 'stable', 'components': ['main'], 'key_file': 'archive.asc'}
        apt_release = release('1.1.0', work / 'optional-apt')
        apt_extract = work / 'apt-extracted'
        execute(['dpkg-deb', '-x', next(apt_release.glob('*.deb')), apt_extract])
        source = (apt_extract / f'etc/apt/sources.list.d/{package}.sources').read_text()
        check('Signed-By: /usr/share/keyrings/' + package + '-archive-keyring.asc' in source and 'Trusted:' not in source,
              'optional APT source is scoped to its supplied OpenPGP public key')
        check((apt_extract / f'usr/share/keyrings/{package}-archive-keyring.asc').read_text() == public_key,
              'optional APT package embeds the chosen public key')

    if args.install:
        assert os.geteuid() == 0, '--install requires root'
        assert not root.exists(), 'refuse to touch a pre-existing installation'
        probe = subprocess.run(['dpkg-query', '-W', package], capture_output=True)
        assert probe.returncode != 0, 'refuse to touch a pre-existing Debian package'
        installed_cli = root / '_cyinstall/cyinstall'
        env.pop('CYI_RELEASES_DIR', None)
        for name in ('http_proxy','https_proxy','all_proxy','HTTP_PROXY','HTTPS_PROXY','ALL_PROXY'):
            env.pop(name, None)
        fixture_class = runpy.run_path(str(Path(__file__).with_name('github_fixture.py')))['GitHubFixture']
        fixture = fixture_class(work, releases, repo)
        try:
            execute(['apt-get', '-y', 'install', deb1])
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'real APT installation registers version 1.0.0')
            invoking_user = pwd.getpwuid(int(env.get('SUDO_UID', env.get('PKEXEC_UID', '0'))))
            assert invoking_user.pw_uid != 0, '--install must be invoked through sudo by a normal user'
            user_command = ['runuser', '-u', invoking_user.pw_name, '--', installed_cli, '--json']
            result, _ = execute([*user_command, 'check'], expected=100)
            check(result['latest_version'] == '1.1.0', 'bundled updater selects the next signed GitHub release')
            # A stale administrator cache must not hide the newer user-prepared release.
            execute([installed_cli, '--json', 'update', '--version', '1.0.0', '--download-only'])
            execute([*user_command, 'update', '--download-only'], expected=102)
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'preparation leaves installed package files untouched')
            # Applying must not fetch anything from the release server once preparation completed.
            fixture.offline = True
            before = len(fixture.requests)
            try:
                execute([installed_cli, '--json', 'update', '--apply'])
            finally:
                fixture.offline = False
            check(len(fixture.requests) == before, 'prepared native apply makes no GitHub HTTP request')
            _, version = execute(['dpkg-query', '-W', '-f=${Version}', package])
            check(version.strip() == '1.1.0' and (root / 'version.txt').read_text().strip() == '1.1.0', 'prepared offline update replaces the package through real APT/dpkg')
            startup, _ = execute([*user_command, 'startup'])
            check(startup.get('previous_version') == '1.0.0', 'native startup confirmation keeps the previous package version')
            execute([*user_command, 'confirm'])
            execute([*user_command, 'verify'])
            execute([installed_cli, '--json', 'rollback'])
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'native rollback reinstalls the previous signed GitHub .deb')
            (root / 'version.txt').write_text('damaged')
            execute([installed_cli, '--json', 'verify'], expected=13)
            fixture.offline = True
            before = len(fixture.requests)
            try:
                execute([installed_cli, '--json', 'repair'])
            finally:
                fixture.offline = False
            check(len(fixture.requests) == before, 'native repair reuses the signed prepared package without a GitHub request')
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'repair reinstalls the signed current .deb through APT')
            execute([installed_cli, '--json', 'modify'], expected=2)
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'component modification cannot replace dpkg-owned files')
            execute(['apt-get', '-y', 'install', deb2])
            result, _ = execute([installed_cli, '--json', 'check'])
            check(result['current_version'] == '1.1.0', 'external APT upgrade refreshes CyInstaller registration')
            execute([installed_cli, '--json', 'rollback'])
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'native rollback remains valid after an external APT upgrade')
            # A third, mandatory release: the caches keep two versions, and leaving it is not an error.
            shutil.copytree(later, releases / repo / 'v1.2.0')
            execute([*user_command, 'update', '--download-only'], expected=102)
            execute([installed_cli, '--json', 'update', '--apply'])
            state = Path('/var/lib/cyinstaller/apps') / app_id
            user_cache = Path(invoking_user.pw_dir) / '.local/share/cyinstaller/machine-apps' / app_id / 'cache'
            cached = sorted(p.name for cache in (state / 'cache', user_cache) if cache.is_dir() for p in cache.iterdir())
            check((root / 'version.txt').read_text().strip() == '1.2.0' and any(n == 'DebTest-1.2.0-linux-x64.deb' for n in cached)
                  and not any('-1.1.0-' in n or n == 'cyinstaller-1.1.0.json' for n in cached),
                  'only the installed and the previous package stay cached')
            execute([installed_cli, '--json', 'rollback'])
            check((root / 'version.txt').read_text().strip() == '1.0.0', 'leaving a mandatory version is a successful rollback')
            installed_cli.unlink()
            execute([cli, '--json', '--scope', 'machine', 'uninstall', '--app', app_id, '--yes'])
            check(not installed_cli.exists(), 'uninstall removes the package through real APT/dpkg even if the bundled engine was deleted')
            check(not state.exists() and not user_cache.exists(), 'uninstall leaves no cached package behind')
            if 'apt_release' in locals():
                execute(['apt-get', '-y', 'install', next(apt_release.glob('*.deb'))])
                source = Path(f'/etc/apt/sources.list.d/{package}.sources')
                check(source.is_file() and 'Signed-By:' in source.read_text(), 'opt-in APT configuration is installed by the real package')
                execute(['apt-get', '-y', 'purge', package])
                check(not source.exists(), 'APT purge removes the package-supplied repository source')
                check(not state.exists(), 'a removal through APT alone leaves no CyInstaller state')
        finally:
            fixture.close()
            subprocess.run(['apt-get', '-y', 'purge', package], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
    (work / 'results.json').write_text(json.dumps({'checks': checks, 'installed': args.install}, indent=2) + '\n')
    print(f'{len(checks)} Debian checks passed; evidence: {work}', flush=True)


if __name__ == '__main__':
    main()
