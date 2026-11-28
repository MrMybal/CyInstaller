"""Exercise Studio generation and the produced offline setups inside CYI_SANDBOX."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--studio', required=True, type=Path)
parser.add_argument('--engine', required=True, type=Path)
parser.add_argument('--sample', required=True, type=Path)
parser.add_argument('--work', required=True, type=Path)
parser.add_argument('--captures', action='store_true')
args = parser.parse_args()
args.work.mkdir(parents=True, exist_ok=True)
work = Path(tempfile.mkdtemp(prefix='acceptance-', dir=args.work)).resolve()
assert work.is_relative_to(args.work.resolve())
project = work / 'Projet épreuve'
manifest_dir = project / '.cyinstaller'
manifest_dir.mkdir(parents=True)
payload = project / 'dist'
payload.mkdir()
win = os.name == 'nt'
exe = 'Demo.exe' if win else 'Demo'
shutil.copy2(args.sample, payload / exe)
environment = dict(os.environ, CYI_SANDBOX=str(work / 'sandbox'))
environment['CYI_RELEASES_DIR'] = str(work / 'releases')

def run(program, *parts, expected=0, timeout=90):
    completed = subprocess.run([str(program), *map(str, parts)], env=environment, capture_output=True, timeout=timeout)
    if completed.returncode != expected:
        raise AssertionError(f'{program.name}: expected {expected}, got {completed.returncode}\n{completed.stdout.decode("utf-8",errors="replace")}\n{completed.stderr.decode("utf-8",errors="replace")}')
    return completed.stdout

def write(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False), encoding='utf-8')

run(args.engine, 'keygen', '--out', work / 'private-keys')
engine_info = [json.loads(line) for line in run(args.engine, '--json', 'info').decode('utf-8').splitlines()]
arch = next(event['arch'] for event in engine_info if event.get('type') == 'result')
key = work / 'private-keys' / 'publisher.key'
manifest = {
    'schema_version': 1,
    'app': {'id': 'example.studioacceptance', 'name': 'Studio Demo', 'publisher': 'Example', 'description': {'en': 'Acceptance sample', 'fr': 'Exemple de validation'}},
    'source': {'github': 'example/StudioDemo'},
    'platforms': {'windows' if win else 'linux': {'archs': [arch], 'main_executable': exe}},
    'install': {'scopes': ['user'], 'default_scope': 'user', 'allow_custom_dir': True},
    'signing': {'publisher_key': (key.parent / 'publisher.pub').read_text().strip()},
    'files': {'mutable': ['preferences.ini']},
}
write(manifest_dir / 'cyinstaller.json', manifest)
settings = {'studio_format': 1, 'manifest': 'cyinstaller.json', 'version': '1.0.0', 'platform': ('win-' if win else 'linux-') + arch, 'app_dir': '../dist', 'output_dir': '../out', 'changelog': '../CHANGELOG.md', 'previous_update': '', 'websetup': False}
project_file = manifest_dir / 'studio.json'
write(project_file, settings)
(project / 'CHANGELOG.md').write_text('## [1.0.0]\n\n- First version.\n', encoding='utf-8')
(payload / 'version.txt').write_text('1.0.0', encoding='utf-8')
assert json.loads(run(args.studio, '--project', project_file, '--validate', '--lang', 'en'))['code'] == 0
run(args.studio, '--project', project_file, '--build', '--lang', 'en', expected=2)
assert not (project / 'out').exists(), 'Failed preflight must not generate output'
run(args.studio, '--project', project_file, '--build', '--key', key, '--lang', 'en')
release1 = project / 'out' / ('v1.0.0-' + settings['platform'])
setups = list(release1.glob('*-setup.exe' if win else '*-setup.run'))
assert len(setups) == 1, list(release1.iterdir())
assert (release1 / 'update.json.sig').is_file()
update = json.loads((release1 / 'update.json').read_text(encoding='utf-8'))
for file in release1.glob('*.zip'):
    assert file.stat().st_size > 0
original_signature = (release1 / 'update.json.sig').read_bytes()
run(args.engine, 'sign', release1 / 'update.json', '--key', key)
assert (release1 / 'update.json.sig').read_bytes() == original_signature
assert json.loads((manifest_dir / 'cyinstaller.json').read_text(encoding='utf-8')) == manifest
assert key.read_text().strip() not in project_file.read_text(encoding='utf-8')
shutil.copytree(release1, work / 'releases' / 'example' / 'StudioDemo' / 'v1.0.0')
# Running the setup here is sandboxed: there are no hooks, prerequisites or app integrations.
install = work / 'installed'
run(setups[0], '--silent', '--dir', install)
installed_engine = install / '_cyinstall' / ('cyinstall.exe' if win else 'cyinstall')
run(installed_engine, 'verify', '--app', 'example.studioacceptance')
assert (install / 'version.txt').read_text() == '1.0.0'
(install / 'preferences.ini').write_text('user setting', encoding='utf-8')
settings['version'] = '1.1.0'
settings['previous_update'] = str(release1 / 'update.json')
write(project_file, settings)
(project / 'CHANGELOG.md').write_text('## [1.1.0]\n\n- Second version.\n\n## [1.0.0]\n\n- First version.\n', encoding='utf-8')
(payload / 'version.txt').write_text('1.1.0', encoding='utf-8')
run(args.studio, '--project', project_file, '--build', '--key', key)
release2 = project / 'out' / ('v1.1.0-' + settings['platform'])
setup2 = next(release2.glob('*-setup.exe' if win else '*-setup.run'))
if win:
    run(setup2, '--silent', '--dir', install, expected=18)
else:
    # Linux setups update an existing version; --dir is an installation-only option.
    # Repeating the original version tests the already-installed refusal without
    # consuming the signed update scenario exercised below.
    run(setups[0], '--silent', expected=18)
shutil.copytree(release2, work / 'releases' / 'example' / 'StudioDemo' / 'v1.1.0')
run(installed_engine, 'check', '--app', 'example.studioacceptance', expected=100)
run(installed_engine, 'update', '--app', 'example.studioacceptance', '--download-only', expected=102)
run(installed_engine, 'update', '--app', 'example.studioacceptance', '--apply')
assert (install / 'version.txt').read_text() == '1.1.0'
assert (install / 'preferences.ini').read_text() == 'user setting'
run(installed_engine, 'verify', '--app', 'example.studioacceptance')
run(args.studio, '--project', project_file, '--build', '--key', key, expected=2)
if args.captures:
    for lang in ('en', 'fr'):
        run(args.studio, '--project', project_file, '--lang', lang, '--capture-dir', work / ('screens-' + lang))
        assert len(list((work / ('screens-' + lang)).glob('*.png'))) == 10
run(installed_engine, '--yes', 'uninstall', '--app', 'example.studioacceptance')
assert not (install / exe).exists()
(args.work / 'latest.json').write_text(json.dumps({'work': str(work), 'setup1': str(setups[0]), 'setup2': str(setup2), 'project': str(project_file)}, indent=2), encoding='utf-8')
print('Studio acceptance passed: validate, key preflight, signed release, install, verify, second release, signed local update, mutable files, occupied output refusal, uninstall.')
print(work)
