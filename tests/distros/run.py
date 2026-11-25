"""The portable Linux engine (tools/build_linux_portable.sh) on several distributions, in containers
(podman or docker). In each one:

  1. a real prerequisite (the package "tree") installed by the package manager of the distribution
     (apt, dnf, zypper, pacman), as root, before anything else (apt: empty package lists, so
     `apt-get update` then a second try);
  2. HTTPS without libcurl (a clear message), then with the libcurl of the distribution;
  3. the end-to-end tests as a normal user: e2e_linux (basic.py), e2e_linux_release (release.py),
     e2e_linux_packages (packages.py), and the interface on a virtual display (capture_linux.py).

    python3 tests/distros/run.py --bin build-portable/bin [--only fedora,arch]

Needs network access (images and packages). Takes a few minutes per distribution.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# name: (image, package manager, packages for the tests: python, libcurl, X server, Mesa, X libraries)
DISTROS = {
    'almalinux8': ('docker.io/library/almalinux:8', 'dnf',
                   'python3.11 xorg-x11-server-Xvfb mesa-libGL mesa-libEGL libXcursor libXi libXrandr libXScrnSaver libxkbcommon shadow-utils util-linux'),
    'debian12': ('docker.io/library/debian:12', 'apt',
                 'python3 libcurl4 ca-certificates xvfb libgl1 libegl1 libxcursor1 libxi6 libxrandr2 libxss1 libxkbcommon0'),
    'ubuntu2204': ('docker.io/library/ubuntu:22.04', 'apt',
                   'python3 libcurl4 ca-certificates xvfb libgl1 libegl1 libxcursor1 libxi6 libxrandr2 libxss1 libxkbcommon0'),
    'fedora': ('registry.fedoraproject.org/fedora:latest', 'dnf',
               'python3 xorg-x11-server-Xvfb mesa-libGL mesa-libEGL libXcursor libXi libXrandr libXScrnSaver libxkbcommon shadow-utils util-linux'),
    'opensuse-leap': ('registry.opensuse.org/opensuse/leap:15.6', 'zypper',
                      'python311 libcurl4 xorg-x11-server-Xvfb Mesa-libGL1 Mesa-libEGL1 libXcursor1 libXi6 libXrandr2 libXss1 libxkbcommon0 shadow util-linux'),
    'arch': ('docker.io/library/archlinux:latest', 'pacman',
             'python curl xorg-server-xvfb mesa libxcursor libxi libxrandr libxss libxkbcommon'),
}

INSTALL = {
    'apt': 'apt-get update -q && DEBIAN_FRONTEND=noninteractive apt-get install -y -q {}',
    'dnf': 'dnf -y -q install {}',
    'zypper': 'zypper -n -q install --no-recommends {}',
    'pacman': 'pacman -S --noconfirm --needed {}',
}

SCRIPT = r'''
set -u
pm={pm}
py={py}
cyi=/cyi/cyinstall
mkdir -p /out /work
. /etc/os-release
echo "== $PRETTY_NAME, glibc $(ldd --version 2>&1 | head -1 | grep -o '[0-9.]*$')"
[ "$pm" = pacman ] && pacman -Sy --noconfirm >/dev/null 2>&1   # the image has no package databases

# 1. A real prerequisite through the package manager of the distribution.
cat > /work/tree.json <<'EOF'
{{ "schema_version": 1,
  "app": {{ "id": "mrmybal.distro", "name": "Distro", "publisher": "CyberAlien" }},
  "source": {{ "github": "MrMybal/Distro" }},
  "platforms": {{ "linux": {{ "archs": ["x64", "arm64"], "main_executable": "distro" }} }},
  "prerequisites": [ {{ "id": "tree", "definition": {{ "name": "tree", "detect": [ {{ "type": "package" }} ],
      "source": {{ "type": "system_package", "packages": {{ "apt": "tree", "dnf": "tree", "zypper": "tree", "pacman": "tree" }} }} }} }} ],
  "signing": {{ "publisher_key": "ed25519:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=" }} }}
EOF
$cyi --json prereq check --manifest /work/tree.json > /out/check1.json; c1=$?
$cyi --json prereq install --manifest /work/tree.json > /out/install.json; c2=$?
$cyi --json prereq check --manifest /work/tree.json > /out/check2.json; c3=$?
if [ $c1 = 8 ] && [ $c2 = 0 ] && [ $c3 = 0 ] && command -v tree >/dev/null; then
  echo "RESULT ok   prerequisite 'tree' installed with $pm (missing, installed, then present)"
else
  echo "RESULT FAIL prerequisite with $pm: check $c1, install $c2, check $c3"; tail -c 600 /out/install.json
fi

# 2. HTTPS: without libcurl, a clear message; with the libcurl of the distribution, a real answer.
$cyi --json install --repo cli/cli --version 2.0.0 --non-interactive > /out/https1.json 2>&1
if grep -q '"type":"result"' /out/https1.json && grep -q 'libcurl is not installed\|HTTP 404' /out/https1.json; then
  echo "RESULT ok   HTTPS before installing anything: $(grep -o 'libcurl is not installed\|HTTP 404' /out/https1.json | head -1)"
else
  echo "RESULT FAIL HTTPS before installing anything"; tail -c 400 /out/https1.json
fi
{install} > /out/packages.log 2>&1 || {{ echo "RESULT FAIL cannot install the test packages"; tail -20 /out/packages.log; }}
$cyi --json install --repo cli/cli --version 2.0.0 --non-interactive > /out/https2.json 2>&1
if grep -q 'HTTP 404 for https://github.com/cli/cli/releases/download/v2.0.0/update.json' /out/https2.json; then
  echo "RESULT ok   HTTPS with the libcurl of the distribution (GitHub answered)"
else
  echo "RESULT FAIL HTTPS with libcurl"; tail -c 400 /out/https2.json
fi

# 3. The end-to-end tests, as a normal user.
useradd -m tester
Xvfb :55 -screen 0 1280x1024x24 -nolisten tcp >/dev/null 2>&1 &
sleep 2
for t in e2e_linux/basic.py e2e_linux/release.py e2e_linux/packages.py ui/capture_linux.py; do
  name=$(basename $t .py)
  extra=""
  [ $name = capture_linux ] && extra="DISPLAY=:55"
  if runuser -u tester -- env $extra LANG=C.UTF-8 $py -I /tests/$t --cli /cyi/cyinstall --sample-app /cyi/cyi_sample_app \
       --work-dir /home/tester/$name > /out/$name.log 2>&1; then
    echo "RESULT ok   $name ($(grep -c '^  ok' /out/$name.log) checks)"
  else
    echo "RESULT FAIL $name"; grep -E 'FAIL|Error|error' /out/$name.log | head -8
  fi
done
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', required=True, help='folder with cyinstall, cyinstall-ui and cyi_sample_app')
    ap.add_argument('--only', help='comma separated names: ' + ', '.join(DISTROS))
    ap.add_argument('--arch', choices=['x64', 'arm64'], default='x64',
                    help='architecture of the binaries and of the images (arm64 on x86-64: qemu-user-static)')
    args = ap.parse_args()
    bin_dir = Path(args.bin).resolve()
    engine = shutil.which('podman') or shutil.which('docker')
    if not engine:
        print('podman or docker is needed')
        return 1
    names = args.only.split(',') if args.only else list(DISTROS)
    if args.arch == 'arm64':   # the official Arch Linux image exists for x86-64 only
        names = [n for n in names if n != 'arch']
    platform = 'linux/arm64' if args.arch == 'arm64' else 'linux/amd64'
    summary, failed = [], False
    for name in names:
        image, pm, packages = DISTROS[name]
        py = 'python3.11' if name in ('almalinux8', 'opensuse-leap') else 'python3'   # their python3 is 3.6
        script = SCRIPT.format(pm=pm, py=py, install=INSTALL[pm].format(packages))
        print(f'--- {name} ({image})', flush=True)
        p = subprocess.run([engine, 'run', '--rm', '--platform', platform, '-v', f'{bin_dir}:/cyi:ro,Z', '-v', f'{ROOT / "tests"}:/tests:ro,Z',
                            image, '/bin/sh', '-c', script], capture_output=True, text=True, timeout=3 * 3600 if args.arch == 'arm64' else 3600)
        out = p.stdout + p.stderr
        print(out, flush=True)
        results = [l for l in out.splitlines() if l.startswith('RESULT ')]
        bad = [l for l in results if l.startswith('RESULT FAIL')]
        ok = len(results) >= 7 and not bad
        failed |= not ok
        summary.append(f'{"ok  " if ok else "FAIL"} {name}: {len(results) - len(bad)}/{len(results)}')
    print('\n'.join(summary))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
