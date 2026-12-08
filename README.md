# Mugishade addon64

**Requires:** FFXIV (Direct3D 11), 64-bit ReShade 6.7.3 with full add-on support, and a writable per-user `%LOCALAPPDATA%` directory. For effects that need game data, install [mugishade bridge](https://github.com/notmugi/mugishade-bridge).

**Install:** Close FFXIV. Remove the old `MugiBuffers.addon64` if installed. Download the [release ZIP](https://github.com/notmugi/Mugishade-addon64/releases/latest/download/Mugishade-addon64.zip) and place **both** `Mugishade.addon64` and `Mugishade.impl.dll` beside `ffxiv_dx11.exe` (or in your configured ReShade add-on directory).

**Hot reload:** Working DLLs use two reusable slots per running client under `%LOCALAPPDATA%\Mugishade-ShaderCache`, not the game directory. Old `Mugishade.live-*.dll` or `MugiBuffers.live-*.dll` leftovers from older loaders can be deleted with the game closed.

**Ground mist (optional):** Copy the included `reshade_shaders/Shaders/MugiGroundMist.fx` into your ReShade shader search path, replacing the older copy. It requires the standard `ReShade.fxh` and the bridge. Toggle **Mugi Ground Mist** on ReShade Home; bank density, height, drift and wake lifetime now save per preset. There is no separate mist menu. Update the bridge to **0.1.1** or later for the hidden-HUD routing fix.

**Build:** On Linux, install Bash, GNU coreutils, `clang-cl`, `lld-link`, and Python 3 with `pefile`. Point `XWIN_ROOT` at an x64 xwin splat with MSVC CRT 14.44 and Windows SDK 10.0.26100:

```sh
XWIN_ROOT=/path/to/splat ./build.sh
```
