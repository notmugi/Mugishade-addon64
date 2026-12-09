# Mugishade addon64

**Requires:** FFXIV (Direct3D 11), 64-bit ReShade 6.7.3 with full add-on support. For effects that need game data, install [mugishade bridge](https://github.com/notmugi/mugishade-bridge).

**Install:** Close FFXIV. Remove the old `MugiBuffers.addon64` if installed. Download the [release ZIP](https://github.com/notmugi/Mugishade-addon64/releases/latest/download/Mugishade-addon64.zip) and place **both** `Mugishade.addon64` and `Mugishade.impl.dll` beside `ffxiv_dx11.exe` (or in your configured ReShade add-on directory).

**Native hot reload is off by default.** The loader opens the installed `Mugishade.impl.dll` directly: no copies, cache folder or reload button. ReShade’s ordinary shader reload still works. For hot reload on one install, create an empty `Mugishade.addon64.hotreload` beside the loader before starting XIV. Alternatively `MUGISHADE_HOT_RELOAD=1` enables it (`0` overrides the file and disables it). In ReShade → Add-ons → Mugishade addon64, use **Reload Mugishade addon64** after replacing a compatible implementation. Changes to the resident loader or shader-tag contract still require a game restart. Old `Mugishade.live-*.dll` or `MugiBuffers.live-*.dll` leftovers from older loaders can be deleted with the game closed.

**Ground mist (optional):** Copy the included `reshade_shaders/Shaders/MugiGroundMist.fx` into your ReShade shader search path, replacing the older copy. It requires the standard `ReShade.fxh` and the bridge. Toggle **Mugi Ground Mist** on ReShade Home; bank density, height, drift and wake lifetime now save per preset. There is no separate mist menu. Update the bridge to **0.1.5** or later in `/xlplugins` for optional roof coverage and environment lighting. When upgrading from add-on 0.1.2, replace both native files with the game closed: the resident shader tags changed.

**Build:** On Linux, install Bash, GNU coreutils, `clang-cl`, `lld-link`, and Python 3 with `pefile`. Point `XWIN_ROOT` at an x64 xwin splat with MSVC CRT 14.44 and Windows SDK 10.0.26100:

```sh
XWIN_ROOT=/path/to/splat ./build.sh
```

**Ground mist and transparent draws.** On joined frames, keep the world camera, depth and ability feed, but blend mist RGB once on the completed back buffer after game world rendering, before the preset’s post-processing and the game HUD. No per-material coverage gate. The missing-character fallback remains scoped to the projected world draw. Mist tapers at the boundary of measured ground. Missing cells do not inherit the height of the nearest deck, and distinct deck elevations crossfade rather than forming an artificial slope.

**Ability VFX → fog velocity.** On the matched world target, a reviewed Apricot vertex/pixel shader pair runs the original draw once, retaining its game outputs and adding a private brightness/depth output. Depth testing, discard and source blending still apply. The GPU reduces the visible fragments to at most eight nearby sources, rejecting mixed depths and bridge-reported scenery. Inside overlapping map-effect bounds, tagged light within six metres of a recent action path may contribute for 1.8 seconds. The bridge supplies endpoints, not a synthetic impulse; ambient pixels near a simultaneous action cannot be distinguished perfectly. The next mist step uses their world positions, strengths and ages for a short outward burst, sustained push and swirl. `MistSpellHeat` is optional thinning, not the force. Raw fragment radiance is normalized by the matched world composite’s common exposure squared before brightness selection. Both banks and fine wisps follow that velocity. Selection stays on the GPU; there is no statistics buffer or CPU readback.

Duty actions use the same visible-effect rule. This identifies a rendering path, not a cast or owner: other paths can be missed and indistinguishable non-ability effects can qualify. An unsupported shader pair, unmatched world target, zone change or missing bridge inputs give no spell impulse. They do not disable ordinary body wakes.

**No spell-cache setup.** The add-on uses the effect bytecode FFXIV supplies to D3D11 during normal play. Its own capture helper is built in; capture variants live in memory. No SqPack extraction, Python, game shaders, or cache file are needed from users. If upgrading from a cache-based release, replace both native files while the game is closed and restart. Existing `.spell-cache` files are not read. A game patch that changes shader identities can still require an add-on update.
