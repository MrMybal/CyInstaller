"""Lists the messages of the engine that have no French version in src/core/src/messages.cpp.

    python tools/check_messages.py        (exit code 1 if a user-facing message is missing)

The engine writes its messages in English (JSON protocol); people read them translated through the
catalog of messages.cpp. Templates are extracted from the code: Error(...), ElevationRequired(...),
step labels, info/warn/error logs, result messages and questions; variable parts become {}.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

STARTERS = [
    re.compile(r'Error\(ExitCode::\w+,\s*'),
    re.compile(r'ElevationRequired\(\s*'),
    re.compile(r'StepStatus::Start,\s*'),
    re.compile(r'\.log\(LogLevel::(?:Info|Warn|Error),\s*'),
    re.compile(r'\{"message",\s*'),
    re.compile(r'\["message"\]\s*=\s*'),
    re.compile(r'prompt\.confirm\(\s*'),
]

# Messages for developers and publishers (programming errors, internal failures): not translated.
INTERNAL = re.compile(
    r'SHA-(256|512)|BCrypt|random bytes|base64|zip entry #|unknown undo action|unknown variable|'
    r'unterminated variable|resolves to an empty|is not absolute|invalid \.ico|is not an \.ico|icon not found|'
    r'resource too large|response too large|registry hive|registry path|generic registry key|receipt has no|'
    r'invalid receipt|invalid JSON|invalid answer from the GitHub|GitHub API answered|redirect without location|'
    r'file:// sources|unique directory|not a shortcut|duplicate entry|symbolic links|encrypted zip|'
    r'engine executable not found|\.NET (installer|release)|no download for this architecture|update\.json: \{\}|'
    r'CHANGELOG \{\}: invalid|invalid \{\} \(|in the release folder differs|has no cyinstall|the local package has no|'
    r'^\{\}$|^\{\} = \{\}$|^manifest OK')


def read_expr(src, i):
    depth, j, out = 0, i, []
    while j < len(src):
        c = src[j]
        if c in '"\'':
            k = j + 1
            while src[k] != c:
                k += 2 if src[k] == '\\' else 1
            out.append(src[j:k + 1])
            j = k + 1
            continue
        if c in '([{':
            depth += 1
        elif c in ')]}':
            if depth == 0:
                break
            depth -= 1
        elif c in ',;' and depth == 0:
            break
        out.append(c)
        j += 1
    return ''.join(out)


def templates(expr):
    """All the templates an expression can produce (both sides of a ?: are explored)."""
    expr = expr.strip()
    # cond ? "a" : "b" at the top level of a parenthesized group -> both alternatives
    parts, depth, cur, i = [], 0, '', 0
    while i < len(expr):
        c = expr[i]
        if c == '"':
            k = i + 1
            while expr[k] != '"':
                k += 2 if expr[k] == '\\' else 1
            cur += expr[i:k + 1]
            i = k + 1
            continue
        if c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
        if c == '+' and depth == 0:
            parts.append(cur.strip())
            cur = ''
        else:
            cur += c
        i += 1
    parts.append(cur.strip())
    results = ['']
    for p in parts:
        m = re.fullmatch(r'(?:std::string\()?"((?:[^"\\]|\\.)*)"\)?', p)
        if m:
            results = [r + m.group(1) for r in results]
            continue
        t = re.fullmatch(r'\((.*)\)', p, re.S)
        alt = None
        if t:
            inner = t.group(1)
            q = re.match(r'([^?"]*)\?\s*(.*?)\s*:\s*(.*)$', inner, re.S)
            if q:
                alt = [q.group(2), q.group(3)]
        if alt:
            new = []
            for a in alt:
                for sub in templates(a):
                    for r in results:
                        new.append(r + sub)
            results = new
        else:
            results = [r if r.endswith('{}') else r + '{}' for r in results]
    return [re.sub(r'(\{\})+', '{}', r) for r in results]


def main():
    found = {}
    for f in sorted((ROOT / 'src/core/src').glob('*.cpp')):
        if f.name == 'messages.cpp':
            continue
        src = f.read_text(encoding='utf-8')
        for rx in STARTERS:
            for m in rx.finditer(src):
                expr = read_expr(src, m.end())
                if '"' not in expr:
                    continue
                for t in templates(expr):
                    if re.search(r'[A-Za-z]{3}', t) and not INTERNAL.search(t):
                        found.setdefault(t, f.name)
    catalog = set(re.findall(r'^\s*\{"((?:[^"\\]|\\.)*)",', (ROOT / 'src/core/src/messages.cpp').read_text(encoding='utf-8'), re.M))
    missing = sorted((t, f) for t, f in found.items() if t not in catalog)
    for t, f in missing:
        print(f'missing  {f:24} {t}')
    print(f'{len(found)} messages, {len(found) - len(missing)} translated, {len(missing)} missing')
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main())
