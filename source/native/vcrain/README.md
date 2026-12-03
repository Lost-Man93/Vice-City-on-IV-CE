# VCRain: Fusion Rain Droplets inside VCCore

Added 2026-12-02 in the plugin consolidation (`local/integration-2026-12-02/PLAN.md`, step 3). It replaces
`plugins/GTAIV.FusionRainDroplets.asi` and its `.cfg`.

## Source

`../../dependencies/fusionraindroplets-1ae3ca8/`: the files the GTA IV build of
[ThirteenAG/FusionRainDroplets](https://github.com/ThirteenAG/FusionRainDroplets) needs at commit `1ae3ca8`. That is
the 28.11.2026.0857 build that was installed before this change. The files are byte-identical to upstream;
`PROVENANCE.json` lists each file's SHA-256 and the submodule commits.

The licence is **GPL-3.0** (the root `license`; the version resource's "MIT License" is out of date). The bundled
libraries keep their own licences: injector (zlib-style), safetyhook (BSL-1.0), Zydis (MIT) and Hooking.Patterns
(MIT-style). VCCore already carries GPL-3.0 code (`native/vcloading`), and this source tree is published with it.

## What VCCore does differently from the separate plugin

- **Settings are built in.** User, 2026-12-02: "Just the Stuff With whatever the settings are right now". The
  values are from the `GTAIV.FusionRainDroplets.cfg` used until then:
  - Enabled 1, MinSize 4, MaxSize 15, MaxDrops 3000, MaxMovingDrops 6000;
  - EnableGravity 1, Refractions 1, SpeedAdjuster 1.0, MoveStep 0.1, DropBlur 1.0, FixedPlacement 1;
  - BloodDrops 0, ForceRain 0, DebugLog 0;
  - snow off (GTA IV excludes it), Snow Size 1.0, Amount 1.0.

  `shim/asi_settings/asi_settings.hpp` replaces ASI Settings with an empty description. With no description,
  upstream keeps each value (`xrd.h` `SettingInt` and friends). No `.cfg` is read, written or watched, and other
  plugins' menus find no `AsiSettings_GetApi`.
- **The Vice City fountain fix.** Upstream's one spray point, Liberty City's Middle Park fountain, lies inside the
  Vice City map. It is removed after start-up. The installed plugin had the same effect with a 2-byte patch (fill
  rate 10.0 -> 0.0).
- **Start-up.** `vcrain_DllMain` runs upstream's `RegisterCallback(Init)` under its once-flag. It skips upstream's
  `RegisterOldPluginCheck`: that check would take `VCCore.asi` for the plugin's own old name and close the game.
  Instead, a separate `GTAIV.FusionRainDroplets.asi` or `GTAIV.XboxRainDroplets.asi` (loaded, or present in `plugins`
  or the game folder) keeps the built-in copy off. `Init` runs at the same moment as before: the ASI loader used to
  call the plugin's `InitializeASI` right after loading it.
- **No exports** of its own. `VCCore.asi` still exports the toolchain's static unwinder symbols (`_Unwind_*`,
  `unw_*`); zig 0.13 does not pass the linker options that would hide them. Nothing uses them.
- Logs to `VCCore.log` (`rain: ...`).

## Build (tools/build_native.py `build_rain`)

zig 0.13.0 `c++`, `-std=c++2b`, x86-windows-gnu. VCCore is now linked as C++, so libc++ is linked statically.
What the MSVC-written sources need:

- **`shim/`:** `<stacktrace>` (libc++ 18 has none; only the unused `IsUALPresent` uses it), `Windows.h` (case),
  `vc_prelude.h` (MSVC's `min`/`max` macros, force-included for `vcrain.cpp` only) and the ASI Settings stand-in.
- **`callbacks.h`:** built from a copy with one cast added (function pointer to `PVOID`, implicit in MSVC). The
  copy is written to the build folder; the dependency file is untouched.
- **`Hooking.Patterns.cpp`:** `-D__try=if (1) -D__except(x)=else`. MinGW x86 has no SEH. The guard only protects
  the scan of GTAIV.exe's code, which is fully readable when plugins load.
- **`-fno-autolink`:** upstream's `#pragma comment(lib, "d3dx9.lib")` and similar would pull libraries the GTA IV
  path never calls. The separate plugin imported none of them either. `gdiplus` (PNG decode of the drop mask),
  `user32`, `gdi32`, `advapi32` and `shell32` are linked by name.
- **`vcrain.rc`:** the three resources the Direct3D 9 path loads (drop mask 100, shaders 120 and 121), at
  upstream's ids.

## Tests

`local/integration-2026-12-02/fixtures/t_rain.cpp` runs under Wine and checks:

- the built-in values survive the plugin's settings read, and no `.cfg` appears;
- the separate-plugin guard;
- the mask decodes through GDI+ (256x256) and both shaders load from the resources;
- the fountain point is removed;
- outside GTAIV.exe nothing is hooked and the program keeps running.

The VCCore dispatcher fixture and the audio-heap fixture (a real `VCCore.asi` load) pass. Drawing the drops needs the
game: it has to rain in game.
