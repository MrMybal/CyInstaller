"""Checks the publication files: the workflows are valid YAML with the expected structure, and
schema/cyinstaller.schema.json accepts every known valid manifest and rejects known mistakes.

    pip install pyyaml jsonschema
    python tools/check_schema.py [--engine build/bin/Release/cyinstall.exe] [--extra <manifest.json>...]

With --engine, every manifest the schema accepts is also given to `cyinstall manifest validate`, so
the schema and the engine cannot drift apart silently.
"""
import argparse
import copy
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import jsonschema
import yaml

ROOT = Path(__file__).resolve().parent.parent
KEY = "ed25519:" + "A" * 43 + "="
failures = 0


def check(ok, message):
    global failures
    print(("  ok   " if ok else "  FAIL ") + message)
    if not ok:
        failures += 1


def json_blocks(markdown_file):
    text = markdown_file.read_text(encoding="utf-8")
    out = []
    for block in re.findall(r"```json\n(.*?)```", text, re.S):
        try:
            doc = json.loads(block)
        except json.JSONDecodeError:
            continue  # fragments (conditions...)
        if isinstance(doc, dict) and "app" in doc and "schema_version" in doc:
            out.append(doc)
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", help="cyinstall.exe, to cross-check with `manifest validate`")
    parser.add_argument("--extra", nargs="*", default=[], help="more manifests that must be valid")
    args = parser.parse_args()

    print("workflows")
    workflows = {p: yaml.safe_load(p.read_text(encoding="utf-8"))
                 for p in [*ROOT.glob(".github/workflows/*.yml"), *ROOT.glob("templates/.github/workflows/*.yml")]}
    check(len(workflows) == 4, f"4 workflow files ({len(workflows)})")
    for path, doc in workflows.items():
        name = path.relative_to(ROOT).as_posix()
        on = doc.get(True, doc.get("on"))  # YAML 1.1 reads "on" as true
        check(isinstance(doc.get("jobs"), dict) and on is not None, f"{name}: has 'on' and 'jobs'")
        for job_id, job in doc["jobs"].items():
            if "uses" in job:
                check("steps" not in job, f"{name}: job {job_id} calls a reusable workflow")
                continue
            steps = job.get("steps", [])
            check(bool(steps) and all(("run" in s) != ("uses" in s) for s in steps),
                  f"{name}: job {job_id} steps have exactly one of run/uses")
    package = yaml.safe_load((ROOT / ".github/workflows/package.yml").read_text(encoding="utf-8"))
    call = package[True]["workflow_call"]
    check({"artifact", "cyinstaller_version", "platform", "manifest", "changelog", "websetup", "sign_app_binaries", "draft",
           "changelog_history"} <= set(call["inputs"]), "package.yml declares the documented inputs")
    check(call["secrets"]["CYINSTALLER_SIGNING_KEY"]["required"] is True, "package.yml requires CYINSTALLER_SIGNING_KEY")
    template = yaml.safe_load((ROOT / "templates/.github/workflows/release.yml").read_text(encoding="utf-8"))
    used = template["jobs"]["package"]
    check(used["uses"].endswith("/.github/workflows/package.yml@v1"), "the template calls package.yml@v1")
    check(set(used["with"]) <= set(call["inputs"]) and set(used["secrets"]) <= set(call["secrets"]),
          "the template only passes inputs and secrets package.yml knows")
    for key, spec in call["inputs"].items():
        if spec.get("required"):
            check(key in used["with"], f"the template passes the required input {key}")

    print("schema")
    schema = json.loads((ROOT / "schema/cyinstaller.schema.json").read_text(encoding="utf-8"))
    jsonschema.Draft202012Validator.check_schema(schema)
    check(True, "the schema is a valid JSON Schema 2020-12")
    validator = jsonschema.Draft202012Validator(schema, format_checker=jsonschema.FormatChecker())

    def errors(doc):
        return sorted(validator.iter_errors(doc), key=lambda e: list(e.path))

    valid = {}
    blocks = json_blocks(ROOT / "docs/03-manifest.md")
    full, minimal = blocks[0], blocks[-1]
    for name, doc in [("docs/03 full example", full), ("docs/03 minimal manifest", minimal)]:
        doc = copy.deepcopy(doc)
        doc["signing"]["publisher_key"] = KEY
        valid[name] = doc
    tpl = json.loads((ROOT / "templates/.cyinstaller/cyinstaller.json").read_text(encoding="utf-8"))
    check(bool(errors(tpl)), "the template's placeholder key is rejected until it is replaced")
    tpl["signing"]["publisher_key"] = KEY
    valid["templates/.cyinstaller/cyinstaller.json"] = tpl
    for extra in [*args.extra, *map(str, (ROOT / "build/tests").glob("*/**/cyinstaller.json"))]:
        doc = json.loads(Path(extra).read_text(encoding="utf-8-sig"))
        if doc.get("app", {}).get("id") in ("mrmybal.renamed",):
            continue
        valid[Path(extra).relative_to(ROOT).as_posix() if ROOT in Path(extra).parents else extra] = doc
    for name, doc in valid.items():
        errs = errors(doc)
        check(not errs, f"accepted: {name}" + "".join(f"\n         {list(e.path)}: {e.message}" for e in errs[:3]))

    print("schema rejects mistakes")
    base = valid["docs/03 full example"]
    mistakes = {
        "unknown root key": lambda d: d.update(updates={}),
        "app.id with capitals": lambda d: d["app"].update(id="MrMybal.App"),
        "missing main_executable": lambda d: d["platforms"]["windows"].pop("main_executable"),
        "bad publisher_key": lambda d: d["signing"].update(publisher_key="ed25519:short"),
        "bool option with a string default": lambda d: d["options"][0].update(default="yes"),
        "option without default": lambda d: d["options"][0].pop("default"),
        "choice option without choices": lambda d: d["options"][3].pop("choices"),
        "unknown hook": lambda d: d["hooks"].update(post_reboot={"run": "x.exe"}),
        "hook on_failure typo": lambda d: d["hooks"]["post_install"].update(on_failure="rolback"),
        "registry key outside Software/": lambda d: d["integration"]["registry"][0].update(key="System/X"),
        "reserved URL scheme": lambda d: d["integration"]["url_protocols"][0].update(scheme="https"),
        "condition without equals/in": lambda d: d["integration"]["shortcuts"][2].update(when={"option": "x"}),
        "absolute glob": lambda d: d["files"].update(mutable=["/abs/**"]),
        "migrate without to": lambda d: d["legacy"]["actions"][1].pop("to"),
        "unknown shortcut location": lambda d: d["integration"]["shortcuts"][0].update(location="taskbar"),
    }
    for name, mutate in mistakes.items():
        doc = copy.deepcopy(base)
        mutate(doc)
        check(bool(errors(doc)), f"rejected: {name}")

    if args.engine:
        print("engine agrees")
        with tempfile.TemporaryDirectory() as tmp:
            for name, doc in valid.items():
                f = Path(tmp) / "cyinstaller.json"
                f.write_text(json.dumps(doc), encoding="utf-8")
                r = subprocess.run([str(Path(args.engine).resolve()), "manifest", "validate", str(f)], capture_output=True, text=True)
                check(r.returncode == 0, f"cyinstall manifest validate: {name}" + ("" if r.returncode == 0 else "\n" + r.stdout + r.stderr))

    print("all checks passed" if not failures else f"{failures} check(s) failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
