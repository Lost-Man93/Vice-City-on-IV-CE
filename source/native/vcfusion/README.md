# vcfusion - FusionFix camera centering inside VCCore

Adapted 2026-12-12 from `ThirteenAG/GTAIV.EFLC.FusionFix` master:

- `source/fixes.ixx`, namespace `CameraAutoCenter` and the
  `CCamFollowPed` / `CCamFollowVehicle` hooks.
- PR #1638, <https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/pull/1638>
- defaults from `settings/GTAIV.EFLC.FusionFix.json`.

FusionFix is GPL-3.0-or-later; this file keeps that licence for the adapted
logic. The hook libraries are already vendored for VCrain:
`dependencies/fusionraindroplets-1ae3ca8/external/injector/safetyhook`
(MIT), `.../injector/zydis` (MIT), and `.../hooking` (Hooking.Patterns).
`safetyhook.cpp`/`Zydis.c` are linked once for VCrain; `vcfusion.cpp` only
includes their headers.

## What it does

- Bakes `AutoCenterCamera=1` and the FusionFix master defaults: keyboard/
  mouse on-foot centering delay 4 (2000 ms), vehicle delay 0, vehicle turn
  speed 3; pad delays 0, pad turn speed 0. These are the 2002 Vice City
  feel and are constants, not an INI or menu.
- Hooks the CE 1.2.0.59 camera sites with the same signatures as
  FusionFix. With `AutoCenterCamera=1`, the task-manager
  `HoldPedPitch`/`HoldVehicle` path is not needed.
- Uses `VC_VA` and `vc_img_ok` from `native/vccore/vc_image.h`, so the
  link-time addresses follow Windows ASLR.
- Calls `IS_USING_CONTROLLER`, `GET_PAD_STATE`, and `GET_MOUSE_INPUT`
  through CE's own native lookup at `0x86FCE0`, with ids from
  `native/scripthook/natives_table.h`.

## Load order

The released FusionFix ASI v5.1.2 already hooks the same camera sites. If
it loads first, it NOPs the sites and `vcfusion` logs
`signature missing ... foot=0 vx=0 vy=0`. Load VCCore before that ASI, or
remove the old ASI once its image resources are added, for `vcfusion` to
own the camera. With the old ASI disabled the module installs at
`00A200DC`, `00A161BA`, `00A15ED9` and the game runs.

## Build

Part of `tools/build_native.py` `build_core`; `build_vcfusion` compiles
only `vcfusion.cpp`. Zig 0.13.0, target `x86-windows-gnu`, C++2b.
