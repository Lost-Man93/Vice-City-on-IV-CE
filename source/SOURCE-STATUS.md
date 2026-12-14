# Source status

As of **14 December 2026**.

| Part | State |
|---|---|
| Scripts | The 96 sources assemble to the installed scripts byte for byte. Code that nothing could reach (255,122 bytes) was removed on 14 December; all 1,750,501 remaining instructions correspond one to one with the scripts before it. `wanted_progression` also carries the 14 December crash fix. |
| `VCCore.asi` | Builds to the installed file exactly. Its litter module accepts only the installed script archive (see [native/README.md](native/README.md)). |
| `VCRender.asi`, `VCRenderHost.exe` | Build to the installed files exactly. |
| `config/` | The text files of the 6 December 2026 release. |
| `VCBudget.asi` | Version 2, builds to the released file exactly. |
| Paired DLSS-IV | Unchanged since the 6 December release; not rebuilt on 14 December. |

This is the source of the final release, build 2026-12-14 (64 bit and 32 bit).

## What was tested

Without the game, in an isolated Wine prefix:

- VCCore: the dispatcher fixture (23 cases), the audio-heap fixture, and attaching the C modules to the real
  `GTAIV.exe` image at a relocated address. The rain, thunder and camera modules are built but not exercised there.
- Renderer, old build against new build: five Direct3D 9 fixtures give identical results, and the upscaler fixture passes
  42 of 42 checks on both.

- VCBudget: its step decisions, and the plugin code against a stand-in for the engine routine.

In the game: the 64-bit edition was played on Linux (Proton) on 14 December, with new games, saving, loading after a restart,
and wanted levels up to four stars. It was not run on Windows or Steam Deck, and the 32-bit package was not run in the game.

## Not in this source

- Binary assets and the pipelines that made them.
- FusionFix, DXVK, the DLSS, XeSS and FSR libraries, and the original Mjolnir and DualSense plugins. The project's patches
  for the last two are in `native/mjolnir-patch` and `native/dualsense-patches`.
- A script archive builder for the current release: `tools/build_scripts.py` takes its other resources from the build-287
  archive only. The current archive is maintained by replacing single members.
