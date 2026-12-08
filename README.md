# Mugishade addon64

**Requires:** FFXIV (Direct3D 11), 64-bit ReShade 6.7.3 with full add-on support, and a writable add-on directory. For effects that need game data, install [mugishade bridge](https://github.com/notmugi/mugishade-bridge).

**Install:** Close FFXIV. Remove the old `MugiBuffers.addon64` if installed. Download the [release ZIP](https://github.com/notmugi/Mugishade-addon64/releases/latest/download/Mugishade-addon64.zip) and place **both** `Mugishade.addon64` and `Mugishade.impl.dll` beside `ffxiv_dx11.exe` (or in your configured ReShade add-on directory).

**Build:** On Linux, install Bash, GNU coreutils, `clang-cl`, `lld-link`, and Python 3 with `pefile`. Point `XWIN_ROOT` at an x64 xwin splat with MSVC CRT 14.44 and Windows SDK 10.0.26100:

```sh
XWIN_ROOT=/path/to/splat ./build.sh
```
