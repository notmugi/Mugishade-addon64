#!/usr/bin/env bash
# Reuse the installed native graph test harness. No downloads, game or desktop.
set -euo pipefail
cd -- "$(dirname -- "$0")"
test=${1:-world_mist}
case $test in world_mist|transparency);; *) exit 2;; esac
c=../../mugi-material-ssr/.compiler
p=$(realpath "${DXVK_HARNESS:-$c/tmp/source-port}")
sys=$(realpath "${XWIN_ROOT:-$c/msvc}")
[[ -d $p/prefix/drive_c && -f $p/d3d11.dll && -f $p/dxgi.dll ]]
work=$(mktemp -d "$PWD/.world-mist.XXXXXXXX"); trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work" TMP="$work" TEMP="$work"
clang-cl --target=x86_64-pc-windows-msvc /nologo /std:c++17 /EHsc /MT /DNOMINMAX /I../src \
    "/imsvc$sys/crt/include" "/imsvc$sys/sdk/include/ucrt" "/imsvc$sys/sdk/include/winrt" "/imsvc$sys/sdk/include/um" "/imsvc$sys/sdk/include/shared" /c "$test.cpp" "/Fo$work/test.obj"
lld-link "/out:$work/test.exe" "/libpath:$sys/crt/lib/x86_64" "/libpath:$sys/sdk/lib/um/x86_64" "/libpath:$sys/sdk/lib/ucrt/x86_64" "$work/test.obj" d3d11.lib d3dcompiler.lib kernel32.lib
cd "$work"; ln -s "$p/d3d11.dll" "$p/dxgi.dll" .
env -u DISPLAY -u WAYLAND_DISPLAY HOME="$p/home" XDG_RUNTIME_DIR="$p/runtime" XDG_CACHE_HOME="$p/cache" WINEPREFIX="$p/prefix" WINEDLLOVERRIDES='dxgi,d3d11=n;winemenubuilder.exe=d' WINEDEBUG=-all DXVK_LOG_LEVEL=warn DXVK_LOG_PATH=none wine ./test.exe
