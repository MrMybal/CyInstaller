"""Checks that the portable sources of the engine call no operating system API directly.

    python tools/check_portable.py      (exit code 1 if a portable file uses Windows)

The portable list is CYI_CORE_PORTABLE in src/core/CMakeLists.txt; the system layer (sys.hpp,
cyi/platform.hpp, cyi/http.hpp, setup packaging) has one implementation per system
(*_windows.cpp, *_linux.cpp). Small `#ifdef _WIN32` blocks are allowed for trivial differences
(text.cpp): code inside them is not checked.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CMAKE = (ROOT / 'src/core/CMakeLists.txt').read_text(encoding='utf-8')
PORTABLE = re.search(r'set\(CYI_CORE_PORTABLE\s+(.*?)\)', CMAKE, re.S).group(1).split()

WINDOWS = re.compile(
    r'#include\s*[<"](windows\.h|win_util\.hpp|shellapi\.h|shlobj\.h|aclapi\.h|sddl\.h|bcrypt\.h|winhttp\.h|objbase\.h)[>"]'
    r'|\b(HANDLE|DWORD|BOOL|HWND|HKEY|LPWSTR|MAX_PATH|GetLastError|CreateFileW|MoveFileExW|DeleteFileW|RemoveDirectoryW|'
    r'CreateDirectoryW|GetFileAttributesW|SetFileAttributesW|FindFirstFileExW|CloseHandle|LocalFree|_wdupenv_s|'
    r'SetEnvironmentVariableW|GetCurrentProcessId|GetSystemDirectoryW|GetModuleFileNameW|CreateProcessW|ShellExecuteExW|'
    r'_wfopen(_s)?|_wcs\w+|Reg\w+W|BCrypt\w+|WinHttp\w+|MultiByteToWideChar|WideCharToMultiByte|CompareStringOrdinal|gmtime_s|win::)\b')


def strip_ifdef_win32(text):
    """Removes the inside of #ifdef _WIN32 ... (#else|#endif) blocks."""
    out, depth, skipping = [], 0, False
    for line in text.splitlines():
        s = line.strip()
        if s.startswith('#ifdef _WIN32') and not skipping:
            skipping, depth = True, 1
            continue
        if skipping:
            if s.startswith('#if'):
                depth += 1
            elif s.startswith('#endif'):
                depth -= 1
                if depth == 0:
                    skipping = False
            elif s.startswith('#else') and depth == 1:
                skipping = False
            continue
        out.append(line)
    return '\n'.join(out)


def main():
    problems = 0
    for rel in PORTABLE:
        path = ROOT / 'src/core' / rel
        text = strip_ifdef_win32(path.read_text(encoding='utf-8'))
        for n, line in enumerate(text.splitlines(), 1):
            code = line.split('//', 1)[0]
            m = WINDOWS.search(code)
            if m:
                print(f'{rel}: {m.group(0)}  |  {line.strip()}')
                problems += 1
    print(f'{len(PORTABLE)} portable files, {problems} Windows call(s)')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
