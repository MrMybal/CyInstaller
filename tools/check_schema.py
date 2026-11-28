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
import os
import re
import shutil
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


FAKE_GH = r"""
function gh {
  $global:LASTEXITCODE = 0
  if ($args[0] -eq 'release' -and $args[1] -eq 'list') { return @($env:FAKE_TAGS -split ',' | Where-Object { $_ }) }
  if ($args[0] -eq 'release' -and $args[1] -eq 'download') { Add-Content $env:FAKE_LOG "download $($args[2])"; return }
  throw "unexpected gh $args"
}
"""


def read_text_any(path):
    """Text written by PowerShell: UTF-16 for `>>` in Windows PowerShell 5.1, UTF-8 in PowerShell 7."""
    data = path.read_bytes()
    return data.decode("utf-16") if data[:2] in (b"\xff\xfe", b"\xfe\xff") else data.decode("utf-8-sig")


def check_previous_release(package):
    """Runs the step of package.yml that picks the previous release, with a fake `gh`, on version histories."""
    shell = shutil.which("pwsh") or shutil.which("powershell")
    if not shell:
        print("  skip package.yml previous release: no PowerShell")
        return
    print("package.yml previous release")
    step = next(s for s in package["jobs"]["package"]["steps"] if s.get("id") == "previous")
    cases = [  # tags already published (any order), new version -> previous tag downloaded, marked Latest
        ("", "1.0.0", None, "true"),
        ("v1.0.0,v1.1.0", "1.2.0", "v1.1.0", "true"),
        ("v1.2.4,v1.3.0,v1.2.3", "1.2.5", "v1.2.4", "false"),
        ("v1.3.0,v1.2.4", "1.3.1", "v1.3.0", "true"),
        ("v1.2.0,v1.3.0-beta.2,v1.3.0-beta.10", "1.3.0", "v1.3.0-beta.10", "true"),
        ("v1.2.0,v1.3.0-beta.1", "1.2.1", "v1.2.0", "true"),
        ("v1.2.0,v1.3.0", "1.3.0-beta.1", "v1.2.0", "false"),
        ("v1.2.0,nightly,v1.10.0", "1.9.0", "v1.2.0", "false"),
    ]
    with tempfile.TemporaryDirectory() as tmp:
        for tags, version, expected_prev, expected_latest in cases:
            work, out, log = Path(tmp) / "work", Path(tmp) / "out.txt", Path(tmp) / "log.txt"
            for f in (out, log):
                f.write_text("", encoding="utf-8")
            script = step["run"].replace("${{ github.repository }}", "owner/app").replace(
                "${{ steps.version.outputs.version }}", version)
            ps1 = Path(tmp) / "step.ps1"
            ps1.write_text(FAKE_GH + script, encoding="utf-8-sig")
            env = dict(os.environ, FAKE_TAGS=tags, FAKE_LOG=str(log), GITHUB_OUTPUT=str(out), WORK=str(work))
            r = subprocess.run([shell, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(ps1)], env=env, capture_output=True,
                               text=True)
            downloads = [line.split()[1] for line in read_text_any(log).splitlines() if line.strip()]
            latest = dict(line.split("=", 1) for line in read_text_any(out).splitlines() if "=" in line).get("latest")
            ok = r.returncode == 0 and downloads == ([expected_prev] if expected_prev else []) and latest == expected_latest
            check(ok, f"[{tags}] then {version}: previous {expected_prev or 'none'}, latest={expected_latest}"
                  + ("" if ok else f"\n         got previous {downloads}, latest={latest}, code {r.returncode} {r.stderr.strip()[:300]}"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", help="cyinstall.exe, to cross-check with `manifest validate`")
    parser.add_argument("--extra", nargs="*", default=[], help="more manifests that must be valid")
    args = parser.parse_args()

    print("workflows")
    workflows = {p: yaml.safe_load(p.read_text(encoding="utf-8"))
                 for p in [*ROOT.glob(".github/workflows/*.yml"), *ROOT.glob("templates/.github/workflows/*.yml")]}
    check(len(workflows) == 5, f"5 workflow files ({len(workflows)})")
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
    check(call["secrets"]["CYINSTALLER_SIGNING_KEY"]["required"] is False, "Ed25519 secrets are optional for other signing modes")
    signing = yaml.safe_load((ROOT / "templates/.github/workflows/sign-release.yml").read_text(encoding="utf-8"))
    check(set(signing[True]) == {"workflow_dispatch"}, "remote signing requires an explicit manual dispatch")
    check(signing["permissions"]["id-token"] == "write", "keyless signing can request an OIDC identity")
    check("release edit" not in str(signing), "the signing workflow retains the draft for client verification")
    template = yaml.safe_load((ROOT / "templates/.github/workflows/release.yml").read_text(encoding="utf-8"))
    used = template["jobs"]["package"]
    check(used["uses"].endswith("/.github/workflows/package.yml@v1"), "the template calls package.yml@v1")
    check(set(used["with"]) <= set(call["inputs"]) and set(used["secrets"]) <= set(call["secrets"]),
          "the template only passes inputs and secrets package.yml knows")
    for key, spec in call["inputs"].items():
        if spec.get("required"):
            check(key in used["with"], f"the template passes the required input {key}")
    check_previous_release(package)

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
    policies = {
        "github": {"mode": "github"},
        "root": {"mode": "root", "publisher_key": KEY, "root_key": "ed25519:" + "B" * 43 + "="},
        "sigstore": {"mode": "sigstore", "certificate_identity": "publisher@example.invalid", "certificate_oidc_issuer": "https://accounts.google.com"},
        "cosign": {"mode": "cosign", "cosign_public_key": "-----BEGIN PUBLIC KEY-----\nfixture\n-----END PUBLIC KEY-----\n"},
    }
    for mode, policy in policies.items():
        doc = copy.deepcopy(tpl); doc["signing"] = policy; valid["verification mode " + mode] = doc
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

    print("update.json schema")
    update_schema = json.loads((ROOT / "schema/update.schema.json").read_text(encoding="utf-8"))
    jsonschema.Draft202012Validator.check_schema(update_schema)
    update_validator = jsonschema.Draft202012Validator(update_schema, format_checker=jsonschema.FormatChecker())
    example = json.loads(re.findall(r"```json\n(.*?)```", (ROOT / "docs/04-update-manifest.md").read_text(encoding="utf-8"), re.S)[0])
    example["manifest"]["sha256"] = "0" * 64   # the documentation shortens the hashes
    for asset in example["assets"]["win-x64"].values():
        asset["sha256"] = "0" * 64
    updates = {"docs/04 example": example}
    for f in sorted({*ROOT.glob("build/tests/**/update.json"), *ROOT.glob("build-*/tests/**/update.json")}):
        updates[f.relative_to(ROOT).as_posix()] = json.loads(f.read_text(encoding="utf-8-sig"))
    check(len(updates) > 1 or not (ROOT / "build/tests").exists(), f"update.json files written by the engine ({len(updates) - 1})")
    for name, doc in updates.items():
        errs = list(update_validator.iter_errors(doc))
        check(not errs, f"accepted: {name}" + "".join(f"\n         {list(e.path)}: {e.message}" for e in errs[:3]))
    update_mistakes = {
        "uppercase sha256": lambda d: d["manifest"].update(sha256="A" * 64),
        "file with a folder": lambda d: d["assets"]["win-x64"]["payload"].update(file="dir/App.zip"),
        "payload without installed_size": lambda d: d["assets"]["win-x64"]["payload"].pop("installed_size"),
        "unknown severity": lambda d: d.update(severity="urgent"),
        "invalid version": lambda d: d.update(version="1.4"),
        "unknown platform": lambda d: d["assets"].update({"win-ppc": d["assets"]["win-x64"]}),
        "no assets": lambda d: d.update(assets={}),
        "unknown key": lambda d: d.update(signature="x"),
    }
    for name, mutate in update_mistakes.items():
        doc = copy.deepcopy(example)
        mutate(doc)
        check(bool(list(update_validator.iter_errors(doc))), f"rejected: {name}")

    print("answer file schema")
    options_schema = json.loads((ROOT / "schema/options.schema.json").read_text(encoding="utf-8"))
    jsonschema.Draft202012Validator.check_schema(options_schema)
    options_validator = jsonschema.Draft202012Validator(options_schema)
    manifest_doc = (ROOT / "docs/03-manifest.md").read_text(encoding="utf-8")
    answer = next(json.loads(b) for b in re.findall(r"```json\n(.*?)```", manifest_doc, re.S)
                  if b.lstrip().startswith('{\n  "schema_version": 1,\n  "app_id"'))
    answers = {"docs/03 answer file": answer}
    for name, doc in answers.items():
        errs = list(options_validator.iter_errors(doc))
        check(not errs, f"accepted: {name}" + "".join(f"\n         {list(e.path)}: {e.message}" for e in errs[:3]))
    answer_mistakes = {
        "unknown key": lambda d: d.update(componets=["core"]),
        "object value": lambda d: d["options"].update(theme={"value": "dark"}),
        "components not a list": lambda d: d.update(components="core"),
        "no options": lambda d: d.pop("options"),
    }
    for name, mutate in answer_mistakes.items():
        doc = copy.deepcopy(answer)
        mutate(doc)
        check(bool(list(options_validator.iter_errors(doc))), f"rejected: {name}")

    if args.engine:
        print("engine agrees")
        with tempfile.TemporaryDirectory() as tmp:
            for name, doc in valid.items():
                f = Path(tmp) / "cyinstaller.json"
                f.write_text(json.dumps(doc), encoding="utf-8")
                r = subprocess.run([str(Path(args.engine).resolve()), "--json", "options", "--manifest", str(f), "--export-defaults"],
                                   capture_output=True, text=True)
                result = next((json.loads(line) for line in r.stdout.splitlines() if '"type":"result"' in line), {})
                errs = list(options_validator.iter_errors(result.get("document", {})))
                check(r.returncode == 0 and not errs, f"options --export-defaults matches the answer file schema: {name}"
                      + "".join(f"\n         {list(e.path)}: {e.message}" for e in errs[:3]))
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
