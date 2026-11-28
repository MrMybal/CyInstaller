#!/bin/sh
# Builds the Linux engine (cyinstall, cyinstall-ui) for every distribution of the last years: in an
# AlmaLinux 8 container (glibc 2.28, GCC 13 of gcc-toolset), libstdc++ and libgcc linked statically,
# libcurl loaded at run time. The binaries then run on any distribution of their architecture with
# glibc 2.28 or later (RHEL/Alma/Rocky 8+, Debian 10+, Ubuntu 18.10+, Fedora 29+, openSUSE Leap 15.3+, Arch).
#
#   tools/build_linux_portable.sh [build-dir] [x64|arm64]   (default: build-portable, the machine's architecture)
#
# arm64 on an x86-64 machine runs the arm64 container under emulation (qemu-user-static and binfmt:
# `apt install qemu-user-static`), several times slower; an arm64 machine builds it natively.
# Needs podman or docker. The result is checked by tools/check_linux_binary.py --max-glibc 2.28.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-build-portable}
case "${2:-$(uname -m)}" in
  x64|x86_64|amd64) platform=linux/amd64 ;;
  arm64|aarch64)    platform=linux/arm64 ;;
  *) echo "unknown architecture ${2:-}: x64 or arm64" >&2; exit 2 ;;
esac
engine=$(command -v podman || command -v docker || true)
[ -n "$engine" ] || { echo "podman or docker is needed" >&2; exit 1; }
image=docker.io/library/almalinux:8

"$engine" run --rm --platform "$platform" -v "$root:/src:Z" -w /src "$image" /bin/sh -euc "
echo \"building for \$(uname -m)\"
dnf -y -q install dnf-plugins-core epel-release >/dev/null
dnf config-manager --set-enabled powertools
dnf -y -q install gcc-toolset-13-gcc-c++ gcc-toolset-13-binutils cmake ninja-build python3.11 tar gzip \
    libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXi-devel libXScrnSaver-devel libXfixes-devel \
    libXtst-devel libxkbcommon-devel wayland-devel wayland-protocols-devel mesa-libEGL-devel mesa-libGL-devel \
    libdrm-devel mesa-libgbm-devel >/dev/null
dnf -y -q install libdecor-devel >/dev/null 2>&1 || echo 'libdecor-devel not available: no window decorations on GNOME Wayland'
. /opt/rh/gcc-toolset-13/enable
cmake -S . -B '$out' -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYI_MAX_GLIBC=2.28 -DPython3_EXECUTABLE=/usr/bin/python3.11
# The engine, Studio bundle, and sample program of the tests (tests/distros/run.py).
cmake --build '$out' --target studio_bundle cyi_sample_app
python3.11 tools/check_linux_binary.py --max-glibc 2.28 '$out/bin/cyinstall' '$out/bin/cyinstall-ui' '$out/bin/CyInstallerStudio'
"
echo "built: $out/bin/cyinstall $out/bin/cyinstall-ui $out/bin/CyInstallerStudio; bundle: $out/studio-dist/"
