"""Checks that Linux binaries of the engine run on other distributions than the one that built them:
they may only need glibc (libc, libm, libdl, libpthread, librt, the loader), never libstdc++, libgcc
or libcurl (loaded at run time), and with --max-glibc no symbol newer than that glibc version.

    python3 tools/check_linux_binary.py [--max-glibc 2.28] build/bin/cyinstall build/bin/cyinstall-ui
"""
import argparse
import re
import subprocess
import sys

ALLOWED = {'libc.so.6', 'libm.so.6', 'libdl.so.2', 'libpthread.so.0', 'librt.so.1',
           'ld-linux-x86-64.so.2', 'ld-linux-aarch64.so.1'}


def version_key(v):
    return tuple(int(p) for p in v.split('.'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--max-glibc')
    ap.add_argument('files', nargs='+')
    args = ap.parse_args()
    failures = 0
    for f in args.files:
        dyn = subprocess.run(['readelf', '-d', '-W', f], capture_output=True, text=True, check=True).stdout
        needed = re.findall(r'\(NEEDED\)\s+Shared library: \[([^\]]+)\]', dyn)
        syms = subprocess.run(['readelf', '--dyn-syms', '-W', f], capture_output=True, text=True, check=True).stdout
        versions = set(re.findall(r'@{1,2}(GLIBC_[0-9.]+|GLIBCXX_[0-9.]+|CXXABI_[0-9.]+|CURL_\w+)', syms))
        glibc = sorted((v[6:] for v in versions if v.startswith('GLIBC_')), key=version_key)
        others = sorted(v for v in versions if not v.startswith('GLIBC_'))
        extra = [n for n in needed if n not in ALLOWED]
        newest = glibc[-1] if glibc else '-'
        print(f'{f}: needs {", ".join(needed)}; newest glibc symbol {newest}')
        if extra:
            print(f'  FAIL needs libraries other than glibc: {", ".join(extra)}')
            failures += 1
        if others:
            print(f'  FAIL versioned symbols outside glibc: {", ".join(others)}')
            failures += 1
        # Before glibc 2.34 threads live in libpthread: a static libstdc++ without it fails at run time
        # (std::call_once and std::thread throw "Unknown error -1").
        if glibc and version_key(newest) < (2, 34) and 'libpthread.so.0' not in needed:
            print('  FAIL built on a glibc before 2.34 without libpthread: std::thread and std::call_once would fail')
            failures += 1
        if args.max_glibc and glibc and version_key(newest) > version_key(args.max_glibc):
            late = [v for v in glibc if version_key(v) > version_key(args.max_glibc)]
            print(f'  FAIL glibc symbols newer than {args.max_glibc}: {", ".join(late)}')
            failures += 1
    print(f'{failures} problem(s)' if failures else 'all binaries portable')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
