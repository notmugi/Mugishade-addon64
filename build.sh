#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
sys=$(realpath -- "${XWIN_ROOT:?Set XWIN_ROOT to an x86_64 xwin splat (crt/ and sdk/)}")
cd -- "$(dirname -- "$0")"
crt="$sys/crt"; sdk="$sys/sdk"
sha256sum --quiet -c third_party/SHA256SUMS
mkdir -p build dist
work=$(mktemp -d "$PWD/build/work.XXXXXXXX"); trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work" TMP="$work" TEMP="$work"
# This list and order are shared with the original resident shader-tag producer.
contract=$(cat src/{module_api.hpp,module_events.inc,shader_records.hpp,xiv_semantics.hpp,ui_semantics.hpp,mapping.inc,lighting.inc,ui.inc,ao_groups.inc,opaque_passes.inc,stage_trace.inc,spell_models.inc,spell_families.inc} third_party/reshade/{reshade_api_device,reshade_api_format,reshade_api,reshade_api_pipeline,reshade_api_resource,reshade_events,reshade,reshade_overlay}.hpp | sha256sum | cut -d' ' -f1)
build=$(cat src/provider.cpp src/*.hpp src/*.inc third_party/SHA256SUMS | sha256sum | cut -c1-12)
printf '#define MUGI_CONTRACT "%s"\n#define MUGI_BUILD "%s"\n' "$contract" "$build" > "$work/mugi_build.hpp"
cc=(clang-cl --target=x86_64-pc-windows-msvc /nologo /c /std:c++17 /EHsc /O2 /MT /DNOMINMAX /Brepro
    "/clang:-ffile-prefix-map=$sys=xwin" "/clang:-ffile-prefix-map=$PWD=." "/I$work" /Ithird_party/imgui /Ithird_party/reshade /Ithird_party/reshadefx
    "/imsvc$crt/include" "/imsvc$sdk/include/ucrt" "/imsvc$sdk/include/winrt" "/imsvc$sdk/include/um" "/imsvc$sdk/include/shared")
link=(lld-link /dll /Brepro /opt:ref /opt:icf "/libpath:$crt/lib/x86_64" "/libpath:$sdk/lib/um/x86_64" "/libpath:$sdk/lib/ucrt/x86_64")
for f in third_party/reshadefx/*.cpp; do
    obj="$work/$(basename "${f%.cpp}").obj"; "${cc[@]}" /DNDEBUG /FIshare.h "/Fo$obj" "$f"
done
for part in loader provider; do
    out=Mugishade.addon64; extra=(); if [[ $part == provider ]]; then out=Mugishade.impl.dll; extra=("$work"/effect_*.obj); fi
    "${cc[@]}" "/Fo$work/$part.obj" "src/$part.cpp"
    "${link[@]}" "/out:$work/$out" "/implib:$work/$part.lib" "$work/$part.obj" "${extra[@]}" kernel32.lib d3dcompiler.lib
done
python3 -B package.py "$work" "$contract"
mv -- "$work/Mugishade.addon64" "$work/Mugishade.impl.dll" "$work/Mugishade-addon64.zip" dist/
