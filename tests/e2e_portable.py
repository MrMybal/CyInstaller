"""Autonomous portable updates coexist with an installed copy and survive folder moves."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import zipfile
import hashlib

parser=argparse.ArgumentParser()
for name in ('studio','engine','sample','work'):
    parser.add_argument('--'+name,required=True,type=Path)
parser.add_argument('--updater-ui',action='store_true')
parser.add_argument('--verification-mode',choices=('ed25519','github','root','cosign'),default='ed25519')
parser.add_argument('--cosign',type=Path)
args=parser.parse_args()
args.work.mkdir(parents=True,exist_ok=True)
work=Path(tempfile.mkdtemp(prefix='portable-',dir=args.work)).resolve()
assert work.is_relative_to(args.work.resolve())
project=work/'Portable project épreuve'
manifest_dir=project/'.cyinstaller';manifest_dir.mkdir(parents=True)
normal=project/'dist';normal.mkdir()
portable_input=project/'dist-portable';portable_input.mkdir()
win=os.name=='nt';exe='Demo.exe' if win else 'Demo'
for directory in (normal,portable_input):shutil.copy2(args.sample,directory/exe)
(portable_input/'portable-only.txt').write_text('Portable build',encoding='utf-8')
(portable_input/'UserData'/'data').mkdir(parents=True)
(portable_input/'UserData'/'data'/'defaults.txt').write_text('original defaults',encoding='utf-8')
environment=dict(os.environ,CYI_SANDBOX=str(work/'sandbox'),CYI_RELEASES_DIR=str(work/'releases'))

def run(program,*parts,expected=0,timeout=90):
    result=subprocess.run([str(program),*map(str,parts)],env=environment,capture_output=True,timeout=timeout)
    assert result.returncode==expected,(program.name,parts,result.returncode,result.stdout.decode('utf-8',errors='replace'),result.stderr.decode('utf-8',errors='replace'))
    return result.stdout

def write(path,value):path.write_text(json.dumps(value,indent=2,ensure_ascii=False),encoding='utf-8')
def extract(file,destination):
    destination.mkdir(parents=True)
    with zipfile.ZipFile(file) as archive:
        for member in archive.infolist():
            target=(destination/member.filename).resolve()
            assert target.is_relative_to(destination.resolve())
            archive.extract(member,destination)
            if not win and not member.is_dir():target.chmod((member.external_attr>>16)&0o777 or 0o644)

run(args.engine,'keygen','--out',work/'private')
engine_info=[json.loads(line) for line in run(args.engine,'--json','info').decode('utf-8').splitlines()]
arch=next(event['arch'] for event in engine_info if event.get('type')=='result')
key=work/'private'/'publisher.key'
mode=args.verification_mode
signing={'publisher_key':(key.parent/'publisher.pub').read_text().strip()}
extra=[]
root_policy=manifest_dir/'cyinstaller-trust.json'
def authorize(version,keys):
    parts=['trust','authorize','--app','example.portableacceptance','--key',work/'root-private'/'root.key','--version',version,'--out',root_policy]
    for public in keys:parts+=['--allow-key',public]
    if not keys:parts+=['--revoke-all']
    run(args.engine,*parts)
    remote=work/'releases'/'example'/'PortableDemo'/'cyinstaller-trust'
    remote.mkdir(parents=True,exist_ok=True);shutil.copy2(root_policy,remote/root_policy.name)
if mode=='github':signing={'mode':'github'}
elif mode=='root':
    run(args.engine,'keygen','--role','root','--out',work/'root-private')
    signing.update(mode='root',root_key=(work/'root-private'/'root.pub').read_text().strip())
    authorize(1,[signing['publisher_key']]);extra=['--root-policy',root_policy]
elif mode=='cosign':
    assert args.cosign and args.cosign.is_file()
    environment['COSIGN_PASSWORD']='disposable-fixture-password'
    private=work/'cosign-private';private.mkdir()
    run(args.cosign,'generate-key-pair','--output-key-prefix',private/'publisher')
    signing={'mode':'cosign','cosign_public_key':(private/'publisher.pub').read_text()}
    extra=['--cosign',args.cosign,'--cosign-key',private/'publisher.key']
manifest={'schema_version':1,'app':{'id':'example.portableacceptance','name':'Portable Demo','publisher':'Example'},
    'source':{'github':'example/PortableDemo'},'platforms':{'windows' if win else 'linux':{'archs':[arch],'main_executable':exe}},
    'signing':signing,
    'portable':{'windows':win,'linux':not win,'preserve':['profiles']},
    'update':{'confirm_startup':True},
    'integration':{'shortcuts':[{'location':'desktop','name':'{app.name}','target':'{install_dir}/'+exe}]}}
write(manifest_dir/'cyinstaller.json',manifest)
settings={'studio_format':1,'manifest':'cyinstaller.json','version':'1.0.0','platform':('win-' if win else 'linux-')+arch,
    'app_dir':'../dist','portable_app_dir':'../dist-portable','output_dir':'../out','changelog':'../CHANGELOG.md','websetup':False}
project_file=manifest_dir/'studio.json'

def release(version):
    settings['version']=version;write(project_file,settings)
    (project/'CHANGELOG.md').write_text('## ['+version+']\n\n- Portable release.\n\n## [1.0.0]\n\n- Initial release.\n' if version!='1.0.0' else '## [1.0.0]\n\n- Initial release.\n',encoding='utf-8')
    for directory in (normal,portable_input):(directory/'version.txt').write_text(version,encoding='utf-8')
    out=project/'out'/('v'+version+'-'+settings['platform'])
    if mode=='cosign' and win and version=='1.0.0':
        # A publisher's Authenticode command must not alter the independently pinned cosign.
        signer=work/'signer';signer.mkdir();environment['CYI_FAKE_GH_ROOT']=str(signer)
        sign_command='call "'+str((args.engine.parent/'cyi_fake_gh.exe').resolve())+'" record-sign {file}'
        try:
            run(args.engine,'release','--manifest',manifest_dir/'cyinstaller.json','--changelog',project/'CHANGELOG.md',
                '--app-dir',normal,'--portable-app-dir',portable_input,'--platform',settings['platform'],'--version',version,
                '--out',out,'--no-websetup','--sign-command',sign_command,*extra,timeout=240)
        finally:environment.pop('CYI_FAKE_GH_ROOT',None)
        signed=[Path(json.loads(line)[1]).name for line in (signer/'calls.jsonl').read_text().splitlines()]
        assert len(signed)==3 and 'cosign.exe' not in signed
    else:run(args.studio,'--project',project_file,'--build','--key',key,'--lang','en',*extra,timeout=240)
    archive=next(out.glob('*-portable.zip'))
    with zipfile.ZipFile(archive) as z:
        names=z.namelist()
        assert 'CyInstallerUpdate'+('.exe' if win else '') in names
        assert '_cyinstall/state/receipt.json' in names
        receipt=json.loads(z.read('_cyinstall/state/receipt.json'))
        assert receipt['portable'] is True and receipt['install_dir']=='.'
        assert not receipt['integrations']
        if mode!='ed25519':assert receipt['signing']==signing
        if mode=='cosign':assert '_cyinstall/'+('cosign.exe' if win else 'cosign') in names
    update=json.loads((out/'update.json').read_text(encoding='utf-8'))
    assert {'portable','portable_payload','payload','engine'}<=update['assets'][settings['platform']].keys()
    shutil.copytree(out,work/'releases'/'example'/'PortableDemo'/('v'+version))
    return out,archive

out1,archive1=release('1.0.0')
installed=work/'installed'
run(next(out1.glob('*-setup.exe' if win else '*-setup.run')),'--silent','--dir',installed)
assert not (installed/'portable-only.txt').exists()
before={str(p.relative_to(work/'sandbox')):p.read_bytes() for p in (work/'sandbox').rglob('receipt.json')}
copy_a=work/'portable-A';extract(archive1,copy_a)
copy_b=work/'portable-B';extract(archive1,copy_b)
assert (copy_a/'portable-only.txt').is_file()
for directory in (copy_a,copy_b):
    (directory/'UserData'/'config').mkdir(parents=True)
    (directory/'UserData'/'data'/'defaults.txt').write_text('user defaults',encoding='utf-8')
    (directory/'UserData'/'config'/'settings.ini').write_text(directory.name,encoding='utf-8')
    (directory/'profiles').mkdir();(directory/'profiles'/'profile.txt').write_text('keep',encoding='utf-8')
moved=work/'Portable déplacée'
assert copy_a.resolve().is_relative_to(work) and moved.resolve().is_relative_to(work)
shutil.move(copy_a,moved);copy_a=moved
engine_a=copy_a/'_cyinstall'/('cyinstall.exe' if win else 'cyinstall')
run(engine_a,'verify')
run(engine_a,'check')
run(engine_a,'--scope','machine','check',expected=2)
run(engine_a,'config','set','auto_check','false')
assert (copy_a/'_cyinstall'/'state'/'settings.json').is_file()
settings['previous_update']=str(out1/'update.json')
if mode=='root':
    run(args.engine,'keygen','--out',work/'replacement-private')
    key=work/'replacement-private'/'publisher.key'
    signing['publisher_key']=(key.parent/'publisher.pub').read_text().strip()
    authorize(2,[signing['publisher_key']]);write(manifest_dir/'cyinstaller.json',manifest)
(portable_input/'UserData'/'data'/'defaults.txt').write_text('new publisher defaults',encoding='utf-8')
out2,archive2=release('1.1.0')
def refuse_modified_cosign(directory,engine,prepared=False):
    binary=directory/'_cyinstall'/('cosign.exe' if win else 'cosign')
    before=json.loads((directory/'_cyinstall/state/receipt.json').read_text()) if directory!=installed else None
    if before:assert before['version']=='1.0.0'
    saved=work/('official-cosign-'+directory.name);shutil.copy2(binary,saved)
    marker=work/('untrusted-cosign-'+directory.name);marker.mkdir(exist_ok=True)
    environment['CYI_FAKE_GH_ROOT']=str(marker)
    checksum=binary.with_suffix(binary.suffix+'.sha256')
    offline=work/'releases-offline'
    if prepared:(work/'releases').rename(offline)
    try:
        for variant in ('changed-byte','replaced-executable') if not prepared else ('changed-byte',):
            if variant=='changed-byte':
                shutil.copy2(saved,binary)
                with binary.open('r+b') as f:f.seek(64);byte=f.read(1);f.seek(64);f.write(bytes([byte[0]^1]))
                assert binary.stat().st_size==saved.stat().st_size
            else:shutil.copy2(args.engine.parent/('cyi_fake_gh.exe' if win else 'cyi_fake_gh'),binary)
            checksum.write_text(hashlib.sha256(binary.read_bytes()).hexdigest()+'  '+binary.name+'\n')
            if prepared:run(engine,'update','--apply',expected=4)
            else:
                run(engine,'check',expected=4)
                run(engine,'update','--download-only',expected=4)
            assert not (marker/'calls.jsonl').exists(),'The substituted executable was launched before integrity rejection'
            assert (directory/'version.txt').read_text()=='1.0.0','An update was applied with modified cosign'
        print('Modified cosign blocked before execution: '+directory.name+(' (prepared apply)' if prepared else ' (check/prepare)'),flush=True)
    finally:
        shutil.copy2(saved,binary);saved.unlink();checksum.unlink(missing_ok=True)
        if prepared:offline.rename(work/'releases')
        environment.pop('CYI_FAKE_GH_ROOT',None)
if mode=='cosign':
    refuse_modified_cosign(copy_a,engine_a)
    refuse_modified_cosign(installed,installed/'_cyinstall'/('cyinstall.exe' if win else 'cyinstall'))
remote_payload=next((work/'releases'/'example'/'PortableDemo'/'v1.1.0').glob('*-portable-payload.zip'))
original=remote_payload.read_bytes();remote_payload.write_bytes(original+b'corruption')
run(engine_a,'update','--download-only',expected=4)
assert json.loads((copy_a/'_cyinstall'/'state'/'receipt.json').read_text())['version']=='1.0.0'
remote_payload.write_bytes(original)
run(engine_a,'check',expected=100)
run(engine_a,'update','--download-only',expected=102)
if mode=='cosign':refuse_modified_cosign(copy_a,engine_a,prepared=True)
run(engine_a,'check',expected=102)
run(engine_a,'update','--apply')
run(engine_a,'startup');run(engine_a,'confirm');run(engine_a,'verify')
assert (copy_a/'version.txt').read_text()=='1.1.0'
assert (copy_a/'UserData'/'data'/'defaults.txt').read_text()=='user defaults'
assert (copy_a/'profiles'/'profile.txt').read_text()=='keep'
assert (installed/'version.txt').read_text()=='1.0.0'
assert (copy_b/'version.txt').read_text()=='1.0.0'
after={str(p.relative_to(work/'sandbox')):p.read_bytes() for p in (work/'sandbox').rglob('receipt.json')}
assert before==after,'Portable updates changed installed application receipts'
assert (copy_a/'_cyinstall'/'previous'/'_receipt.json').is_file()
moved_again=work/'Portable moved again'
assert copy_a.resolve().is_relative_to(work) and moved_again.resolve().is_relative_to(work)
shutil.move(copy_a,moved_again);copy_a=moved_again
engine_a=copy_a/'_cyinstall'/('cyinstall.exe' if win else 'cyinstall')
run(engine_a,'rollback');run(engine_a,'verify')
assert (copy_a/'version.txt').read_text()=='1.0.0'
assert (copy_a/'UserData'/'config'/'settings.ini').read_text()=='portable-A'
assert (copy_a/'UserData'/'data'/'defaults.txt').read_text()=='user defaults'
run(engine_a,'uninstall',expected=2)
assert (copy_a/exe).is_file()
if args.updater_ui:
    captures=work/'autonomous-updater'
    updater=copy_b/('CyInstallerUpdate.exe' if win else 'CyInstallerUpdate')
    run(updater,'--lang','en','--capture-dir',captures)
    deadline=time.monotonic()+90
    while time.monotonic()<deadline:
        state=json.loads((copy_b/'_cyinstall'/'state'/'receipt.json').read_text())
        if state['version']=='1.1.0' and len(list(captures.glob('*.png')))>=2:break
        time.sleep(.1)
    else:raise AssertionError('The standalone portable updater did not complete its update')
    assert (copy_b/'version.txt').read_text()=='1.1.0'
    assert (copy_b/'UserData'/'config'/'settings.ini').read_text()=='portable-B'
normal_engine=installed/'_cyinstall'/('cyinstall.exe' if win else 'cyinstall')
run(normal_engine,'update','--app','example.portableacceptance','--download-only',expected=102)
if mode=='cosign':refuse_modified_cosign(installed,normal_engine,prepared=True)
run(normal_engine,'update','--app','example.portableacceptance','--apply')
run(normal_engine,'repair','--app','example.portableacceptance')
if mode=='root':
    authorize(3,[])
    run(engine_a,'check',expected=4)
    assert any(p.name=='3.json' for p in (copy_a/'_cyinstall'/'state').rglob('*.json')),'Revocation was not retained after rejecting the release'
    # Even a server serving an older, correctly signed authorization cannot undo an observed revocation.
    shutil.copy2(out2/'cyinstaller-trust.json',work/'releases'/'example'/'PortableDemo'/'cyinstaller-trust'/'cyinstaller-trust.json')
    run(engine_a,'check',expected=4)
run(normal_engine,'--yes','uninstall','--app','example.portableacceptance')
write(args.work/'latest-portable.json',{'work':str(work),'project':str(project_file),'portable_a':str(copy_a),'portable_b':str(copy_b),'archive':str(archive2)})
print('Portable acceptance passed: standalone archive, separate payload, two copies plus installed app, moved folder, integrity refusal, download/apply, local settings, preserved data, startup/confirm and rollback after a second move.')
print(work)
