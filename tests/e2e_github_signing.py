"""The native signing broker talks to a local fake gh, never GitHub or Actions."""
import argparse,json,os,shutil,subprocess,tempfile
from pathlib import Path
p=argparse.ArgumentParser()
for name in ('cli','gh','sample','work'):p.add_argument('--'+name,type=Path,required=True)
a=p.parse_args();a.work.mkdir(parents=True,exist_ok=True)
work=Path(tempfile.mkdtemp(prefix='github-signing-',dir=a.work)).resolve()
env=dict(os.environ,CYI_SANDBOX=str(work/'sandbox'))
def run(*parts,expected=0):
    r=subprocess.run([str(a.cli),*map(str,parts)],env=env,capture_output=True,timeout=90)
    assert r.returncode==expected,(parts,r.returncode,r.stdout.decode(errors='replace'),r.stderr.decode(errors='replace'))
    return r.stdout
def write(path,doc):path.write_text(json.dumps(doc,indent=2),encoding='utf8')
run('keygen','--out',work/'private')
project=work/'project';project.mkdir();app=project/'dist';app.mkdir()
exe='Demo.exe' if os.name=='nt' else 'Demo';shutil.copy2(a.sample,app/exe)
info=[json.loads(line) for line in run('--json','info').decode().splitlines()]
arch=next(e['arch'] for e in info if e.get('type')=='result');platform=('win-' if os.name=='nt' else 'linux-')+arch
manifest={'schema_version':1,'app':{'id':'example.githubsigning','name':'Signing Demo','publisher':'Example'},'source':{'github':'example/SigningDemo'},
          'platforms':{'windows' if os.name=='nt' else 'linux':{'archs':[arch],'main_executable':exe}},
          'signing':{'publisher_key':(work/'private/publisher.pub').read_text().strip()}}
write(project/'cyinstaller.json',manifest);(project/'CHANGELOG.md').write_text('## [1.0.0]\n\n- Signing fixture.\n')
out=work/'prepared'
run('release','--manifest',project/'cyinstaller.json','--changelog',project/'CHANGELOG.md','--app-dir',app,'--version','1.0.0','--out',out,'--platform',platform,'--defer-signing','--no-websetup')
assert (out/'CYINSTALLER-SIGNING-PENDING.json').exists() and not (out/'update.json.sig').exists()
(out/'unrelated-private-notes.txt').write_text('Must never be uploaded.')
env['CYI_FAKE_GH_KEY']=str(work/'private/publisher.key')
original=(out/'update.json').read_bytes()
def scenario(name,options,expected=0,publish=False):
    remote=work/name;remote.mkdir();write(remote/'options.json',options)
    env['CYI_FAKE_GH_ROOT']=str(remote)
    (out/'update.json').write_bytes(original)
    args=['release-sign-github','--dir',out,'--gh',a.gh]
    if publish:args+=['--publish']
    run(*args,expected=expected)
    calls=[json.loads(line) for line in (remote/'calls.jsonl').read_text().splitlines()]
    assert all('unrelated-private-notes.txt' not in ' '.join(c) for c in calls)
    assert (work/'private/publisher.key').read_text().strip() not in (remote/'calls.jsonl').read_text()
    return remote,calls
remote,calls=scenario('draft',{})
assert (out/'update.json.sig').is_file() and not (out/'CYINSTALLER-SIGNING-PENDING.json').exists()
assert not (remote/'published').exists()
remote,calls=scenario('publish',{},publish=True)
assert (remote/'published').exists()
for name,options in [('invalid-proof',{'bad_signature':True}),('different-metadata',{'change_metadata':True})]:
    remote,calls=scenario(name,options,expected=4,publish=True)
    assert not (remote/'published').exists()
remote=work/'already-published';remote.mkdir();(remote/'v1.0.0').mkdir();write(remote/'options.json',{'published':True})
env['CYI_FAKE_GH_ROOT']=str(remote);(out/'update.json').write_bytes(original)
run('release-sign-github','--dir',out,'--gh',a.gh,'--publish',expected=2)
calls=[json.loads(line) for line in (remote/'calls.jsonl').read_text().splitlines()]
assert len(calls)==1 and calls[0][:2]==['release','view']
run('release-sign','--dir',out,'--key',work/'private/publisher.key')
assert not (out/'CYINSTALLER-SIGNING-PENDING.json').exists()
def reject_before_generation(policy,name,extra,expected):
    manifest['signing']=policy;write(project/'cyinstaller.json',manifest);target=work/('rejected-'+name)
    run('release','--manifest',project/'cyinstaller.json','--changelog',project/'CHANGELOG.md','--app-dir',app,'--version','1.0.0','--out',target,'--platform',platform,*extra,expected=expected)
    assert not target.exists(),'Rejected signing configuration created release output'
reject_before_generation({'mode':'sigstore','certificate_identity':'publisher@example.invalid','certificate_oidc_issuer':'https://accounts.google.com'},'login-consent',[],2)
reject_before_generation({'mode':'cosign','cosign_public_key':'-----BEGIN PUBLIC KEY-----\nfixture\n-----END PUBLIC KEY-----\n'},'missing-key',[],2)
run('keygen','--role','root','--out',work/'root-private')
root_policy=project/'cyinstaller-trust.json'
run('trust','authorize','--app','example.githubsigning','--key',work/'root-private/root.key','--revoke-all','--version','1','--out',root_policy)
reject_before_generation({'mode':'root','root_key':(work/'root-private/root.pub').read_text().strip(),'publisher_key':(work/'private/publisher.pub').read_text().strip()},'revoked-key',['--key',work/'private/publisher.key','--root-policy',root_policy,'--defer-signing'],4)
print('GitHub signing broker passed: draft, explicit publish, upload allowlist, invalid proof, changed metadata, published-release protection, local finalization and preflight refusals before generation.')
