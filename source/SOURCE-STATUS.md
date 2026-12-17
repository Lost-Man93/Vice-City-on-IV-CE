# Source status

As of **16 December 2026**. This is the source of **Advanced Vice City Next Gen, release build 2026.12.16** (64 bit and
32 bit).

| Part | State |
|---|---|
| Scripts | The 96 sources assemble to the shipped scripts byte for byte. Build 2026.12.16 adds the path, pickup, interior-room, office-income, food, studio-gate, Trojan Voodoo, Kaufman and new-game loading fixes. |
| `VCCore.asi` | Builds to the shipped file exactly (`f04bb01e…`); two builds are identical and both fixtures pass in Wine. Its litter module accepts only the shipped script archive and data files (see [native/README.md](native/README.md)). |
| `VCRender.asi`, `VCRenderHost.exe` | Rebuilt for this build; they equal the shipped files exactly. |
| Paired DLSS-IV (`dlssiv-client.dll`, `dlssiv-helper-bridge.exe`) | The shipped files are the ones this source built on 2026-12-08. Not rebuilt for this build (it needs the separately acquired Microsoft SDK); see [native/paired-dlssiv/REPRODUCIBILITY.json](native/paired-dlssiv/REPRODUCIBILITY.json). |
| `VCBudget.asi` | Version 3, builds to the shipped 32-bit file exactly. |
| `config/` | The text files build 2026.12.16 ships, and its model-order baseline. |

## Executables

The 64-bit download contains two `.exe` files, both built from this source: `plugins/VCRender/VCRenderHost.exe`
(`native/vcrender`) and `plugins/VCRender/dlssiv-helper-bridge.exe` (`native/paired-dlssiv`). Neither imports a network
library. The 32-bit download contains no `.exe` file at all: every file it runs is a 32-bit library loaded by the game.

## What was tested

Without the game, in an isolated Wine prefix:

- VCCore: the dispatcher fixture (23 cases) and the audio-heap fixture, including attaching to a relocated image.
- Renderer: two fresh builds equal the shipped binaries.
- VCBudget 3: budget and reserve decisions; the plugin code against a stand-in for the engine routine, the address-space
  measurement, the reserve, and the DXVK settings, which the bundled DXVK reports as its effective configuration.

In the game: the 64-bit edition was played on Linux (Proton) through 16 December. Not everything changed in this build has
been played, and neither edition was run on Windows or Steam Deck. VCBudget 3 has not been run in the game.

## Not in this source

- Binary assets and the pipelines that made them.
- FusionFix, DXVK, the DLSS, XeSS and FSR libraries, and the original Mjolnir and DualSense plugins. The project's patches
  for the last two are in `native/mjolnir-patch` and `native/dualsense-patches`.
- A script archive builder for the current release: `tools/build_scripts.py` takes its other resources from the build-287
  archive only. The current archive is maintained by replacing single members.
