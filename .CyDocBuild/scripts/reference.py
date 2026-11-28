"""Refresh public CLI/schema/exit-code reference sources; never publish C++ bodies."""
import argparse
import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MANUAL = ROOT / '.CyDocBuild/manual'


def write(locale, page_id, title, description, body, order, parent=None):
    section = 'Reference' if locale == 'en' else 'Référence'
    revision = 'revision' if locale == 'en' else 'sourceRevision'
    destination = MANUAL/locale/f'{page_id}.md'
    previous = destination.read_text(encoding='utf-8') if destination.exists() else ''
    match = re.search(rf'^{revision}: (\d+)$', previous, re.M)
    number = int(match[1]) if match else 1
    content = body.strip()+'\n'
    if previous and previous.split('---\n\n', 1)[-1] != content:
        number += 1
    header = f'---\nid: {page_id}\ntitle: {title}\ndescription: {description}\nsection: {section}\norder: {order}\n{revision}: {number}\n'
    if parent:
        header += f'parent: {parent}\n'
    destination.write_text(header+'---\n\n'+content, encoding='utf-8')


def cli(engine):
    previous = (MANUAL/'en/cli.md').read_text(encoding='utf-8')
    command_order = {name: i for i, name in enumerate(re.findall(r'^## cyinstall (.+?) \{#', previous, re.M))}
    def help_for(parts):
        result = subprocess.run([str(engine), *parts, '--help'], cwd=ROOT, capture_output=True, encoding='utf-8', check=True)
        return result.stdout.strip()
    top = help_for([])
    names = [line.split()[0] for line in top.split('Subcommands:', 1)[1].splitlines() if line.strip()]
    topics = [(name, help_for([name])) for name in names]
    for name in ('manifest', 'prereq', 'deb', 'trust'):
        help_text = dict(topics)[name]
        if 'Subcommands:' in help_text:
            for line in help_text.split('Subcommands:',1)[1].splitlines():
                if line.strip():
                    child = line.split()[0]
                    topics.append((name+' '+child, help_for([name, child])))
    topics.sort(key=lambda topic: command_order.get(topic[0], len(command_order)))
    for locale in ('en','fr'):
        title = 'Command-line reference' if locale=='en' else 'Référence de la ligne de commande'
        description = 'Public commands and options of cyinstall 0.1.0.' if locale=='en' else 'Commandes et paramètres publics de cyinstall 0.1.0.'
        body = ('## Using this reference {#usage}\n\nThe blocks below are the executable’s literal English help output. `cyinstall.exe` is the Windows name; Linux uses `cyinstall`. Global options can be supplied before the command. The graphical executable has its own entry points (`install`, `maintenance`, `uninstall`, `update ui`, `startup`); it does not expose every CLI tool.\n\nUse `--json` for process integration, `--lang en` or `--lang fr` for human messages, and `--no-elevate` to prevent administrator prompts. Read the [JSON protocol](doc:protocol) before interpreting nonzero exit codes.\n\n' if locale=='en' else '## Utiliser cette référence {#usage}\n\nLes blocs ci-dessous reproduisent littéralement l’aide anglaise de l’exécutable. `cyinstall.exe` est le nom Windows ; Linux utilise `cyinstall`. Les paramètres globaux peuvent précéder la commande. L’exécutable graphique possède ses propres entrées (`install`, `maintenance`, `uninstall`, `update ui`, `startup`) ; il ne propose pas tous les outils de la CLI.\n\nUtilisez `--json` pour l’intégration par processus, `--lang en` ou `--lang fr` pour les messages humains et `--no-elevate` pour empêcher les demandes administrateur. Lisez le [protocole JSON](doc:protocol) avant d’interpréter les codes de sortie non nuls.\n\n')
        body += ('## Global options {#global}\n\n' if locale=='en' else '## Paramètres globaux {#global}\n\n')+'```text\n'+top+'\n```\n\n'
        for command, text in topics:
            body += f'## cyinstall {command} {{#{command.replace(" ","-")}}}\n\n```text\n{text}\n```\n\n'
        write(locale,'cli',title,description,body,300)
    print(f'CLI: {len(topics)} command help sections.')


def schemas():
    targets = [
        ('cyinstaller','manifest-fields','cyinstaller.json fields','Champs de cyinstaller.json','manifest',210),
        ('options','answer-fields','Answer-file fields','Champs des fichiers de réponses','options',230),
        ('update','update-fields','update.json fields','Champs de update.json','update-manifest',260),
    ]
    def compact(value):
        return json.dumps(value, ensure_ascii=False, separators=(',',':')).replace('|','\\|').replace('`','&#96;')
    for source,page_id,en,fr,parent,order in targets:
        schema=json.loads((ROOT/f'schema/{source}.schema.json').read_text())
        groups=[]
        def walk(node,path,seen=()):
            if not isinstance(node,dict): return
            props=node.get('properties',{})
            if props:
                rows=[]
                required=node.get('required',[])
                for key,entry in props.items():
                    kind=entry.get('type', '')
                    if isinstance(kind,list): kind=' / '.join(kind)
                    if '$ref' in entry: kind=entry['$ref']
                    if not kind: kind=' / '.join(x.get('type',x.get('$ref','variant')) for x in entry.get('oneOf', entry.get('anyOf',[]))) or 'any'
                    constraints={k:v for k,v in entry.items() if k in ('default','enum','const','pattern','minimum','maximum','minLength','maxLength','minItems','maxItems','additionalProperties','uniqueItems')}
                    if isinstance(constraints.get('additionalProperties'), dict): del constraints['additionalProperties']
                    if 'required' in entry: constraints['required']=entry['required']
                    rows.append((key,str(kind),key in required,compact(constraints) if constraints else '—'))
                groups.append((path,rows))
                for key,entry in props.items(): walk(entry,path+'.'+key,seen)
            if isinstance(node.get('items'),dict): walk(node['items'],path+'[]',seen)
            for variant in ('oneOf','anyOf','allOf'):
                for i,entry in enumerate(node.get(variant,[])): walk(entry,path+f'/{variant}/{i+1}',seen)
            for key,entry in node.get('patternProperties',{}).items(): walk(entry,path+'.<'+key+'>',seen)
            if isinstance(node.get('additionalProperties'),dict): walk(node['additionalProperties'],path+'.*',seen)
        walk(schema,'root')
        for name,node in schema.get('$defs',{}).items():
            walk(node,'$defs.'+name)
            if not node.get('properties') and any(k in node for k in ('type','enum','pattern','const')):
                groups.append(('$defs.'+name,[('value',node.get('type','any'),False,compact({k:v for k,v in node.items() if k not in ('description','title')}))]))
        for locale in ('en','fr'):
            previous = (MANUAL/locale/f'{page_id}.md').read_text(encoding='utf-8')
            anchors = dict(re.findall(r'^## `([^`]+)` \{#(fields-\d+)\}', previous, re.M))
            next_anchor = max((int(value.split('-')[1]) for value in anchors.values()), default=-1) + 1
            body=(f'## Reading the field tables {{#fields}}\n\nThis reference follows `schema/{source}.schema.json` in the source distribution. A required field is required within its containing object, not necessarily at the root. `$defs` names reusable shapes. JSON keywords in constraints retain their schema spelling. Cross-field rules and runtime semantics are described in the [parent guide](doc:{parent}). Validation with the engine remains necessary.\n\n' if locale=='en' else f'## Lire les tableaux de champs {{#fields}}\n\nCette référence suit `schema/{source}.schema.json` dans les sources distribuées. Un champ obligatoire l’est dans son objet parent, pas nécessairement à la racine. `$defs` désigne des structures réutilisables. Les mots-clés JSON des contraintes gardent leur orthographe de schéma. Les règles entre champs et le comportement à l’exécution sont expliqués dans le [guide associé](doc:{parent}). La validation par le moteur reste nécessaire.\n\n')
            for i,(path,rows) in enumerate(groups):
                if path not in anchors:
                    anchors[path] = f'fields-{next_anchor}'
                    next_anchor += 1
                body+=f'## `{path}` {{#{anchors[path]}}}\n\n'
                body+=('| Field | Type or definition | Required | Constraints / default |\n' if locale=='en' else '| Champ | Type ou définition | Obligatoire | Contraintes / défaut |\n')+'| --- | --- | --- | --- |\n'
                for field,kind,required,constraints in rows:
                    req=('yes' if required else 'no') if locale=='en' else ('oui' if required else 'non')
                    constraint_cell=f'`{constraints}`' if constraints!='—' else '—'
                    body+=f'| `{field}` | `{kind}` | {req} | {constraint_cell} |\n'
                body+='\n'
            write(locale,page_id,en if locale=='en' else fr,'Field types and structural constraints.' if locale=='en' else 'Types des champs et contraintes de structure.',body,order,parent)
        print(f'{source}: {len(groups)} schema sections.')


def protocol():
    enum_text=(ROOT/'src/core/include/cyi/error.hpp').read_text()
    enums=re.findall(r'^\s*(\w+)\s*=\s*(\d+),',enum_text,re.M)
    names=dict(re.findall(r'case ExitCode::(\w+):\s*return "([A-Z_]+)"', (ROOT/'src/core/src/error.cpp').read_text()))
    explanations=[
        ('Success or no update.','Succès ou aucune mise à jour.'),('General failure.','Échec général.'),('Invalid command arguments.','Arguments incorrects.'),('Invalid application manifest.','Manifeste applicatif invalide.'),('Digest or signature verification failed.','Échec de vérification d’empreinte ou de signature.'),('Network failure.','Échec réseau.'),('Operation cancelled or postponed.','Opération annulée ou reportée.'),('Application still running.','Application encore ouverte.'),('Required prerequisite missing.','Prérequis obligatoire manquant.'),('Elevation denied or required.','Élévation refusée ou requise.'),('Another operation holds the application lock.','Une autre opération détient le verrou.'),('Application is not installed.','Application non installée.'),('Insufficient disk space.','Espace disque insuffisant.'),('Installed files did not pass verification.','Échec de vérification des fichiers installés.'),('Engine protocol too old.','Protocole du moteur trop ancien.'),('Lifecycle hook failed.','Échec d’un hook.'),('Operation rolled back.','Opération annulée par retour arrière.'),('Rollback failed.','Échec du retour arrière.'),('Application already installed.','Application déjà installée.'),('Update available.','Mise à jour disponible.'),('Success, restart required.','Succès, redémarrage nécessaire.'),('Update downloaded and ready.','Mise à jour téléchargée et prête.'),('Startup health suggests rollback.','Le suivi du démarrage propose un retour arrière.')]
    for locale in ('en','fr'):
        body=('## Event stream {#events}\n\n`cyinstall --json` emits one UTF-8 JSON object per line on stdout and selects noninteractive behavior. Do not parse the localized console text. Every event has `v: 1` and a `type`; retain unknown fields for forward compatibility. A command may emit progress/log events before its final result.\n\n| Type | Main fields |\n| --- | --- |\n| `start` | `operation`, `app_id`, `pid` |\n| `step` | `step`, `status` (`start`, `done`, `skipped`, `failed`), optional `label` |\n| `progress` | `step`, `current`, `total`, optional `percent` |\n| `log` | `level`, `message` |\n| `result` | `code`, `status`, optional `error` and `message`, operation-specific values |\n\n' if locale=='en' else '## Flux d’événements {#events}\n\n`cyinstall --json` écrit sur stdout un objet JSON UTF-8 par ligne et sélectionne le comportement non interactif. N’analysez pas le texte localisé de la console. Chaque événement possède `v: 1` et un `type` ; préservez les champs inconnus pour la compatibilité future. Une commande peut produire des événements de progression/journal avant son résultat final.\n\n| Type | Champs principaux |\n| --- | --- |\n| `start` | `operation`, `app_id`, `pid` |\n| `step` | `step`, `status` (`start`, `done`, `skipped`, `failed`), `label` facultatif |\n| `progress` | `step`, `current`, `total`, `percent` facultatif |\n| `log` | `level`, `message` |\n| `result` | `code`, `status`, `error` et `message` facultatifs, valeurs propres à l’opération |\n\n')
        body+='```json\n{"v":1,"type":"step","step":"download","status":"start"}\n{"v":1,"type":"progress","step":"download","current":50,"total":100,"percent":50.0}\n{"v":1,"type":"result","code":102,"status":"update_ready"}\n```\n\n'
        body+=('## Exit codes {#codes}\n\nInterpret the code in the context of the command; `100`–`103` convey update/restart/startup states.\n\n| Code | Name | Meaning |\n| --- | --- | --- |\n' if locale=='en' else '## Codes de sortie {#codes}\n\nInterprétez le code dans le contexte de la commande ; `100`–`103` indiquent des états de mise à jour/redémarrage/démarrage.\n\n| Code | Nom | Sens |\n| --- | --- | --- |\n')
        for i,(name,value) in enumerate(enums):body+=f'| `{value}` | `{names[name]}` | {explanations[i][0 if locale=="en" else 1]} |\n'
        body+=('\n## Robust process integration {#process}\n\nRead the complete stream, select the last result event and wait for process termination. If no result arrives, report the exit code and captured diagnostic output rather than inventing success. JSON mode does not display interactive approval questions. Pass explicit permitted answers and handle cancellation, denied elevation and missing prerequisites. See [application integration](doc:integration).\n' if locale=='en' else '\n## Intégration robuste par processus {#process}\n\nLisez le flux complet, sélectionnez le dernier résultat et attendez la fin du processus. En l’absence de résultat, signalez le code de sortie et les diagnostics capturés sans inventer un succès. Le mode JSON n’affiche pas de questions interactives. Fournissez des réponses explicites autorisées et traitez l’annulation, l’élévation refusée et les prérequis manquants. Voir l’[intégration dans une application](doc:integration).\n')
        write(locale,'protocol','JSON protocol and exit codes' if locale=='en' else 'Protocole JSON et codes de sortie','Machine-readable events and process outcomes.' if locale=='en' else 'Événements pour les programmes et résultats des processus.',body,310)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--engine',type=Path,required=True)
    args=parser.parse_args()
    cli(args.engine.resolve())
    schemas()
    protocol()
