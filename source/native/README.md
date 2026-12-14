# Native code

`tools/build_native.py` builds **`VCCore.asi`** from the folders below with Zig 0.13.0. `vcrender`, `paired-dlssiv` and
`vcbudget` are separate programs with their own builds.

| Folder | What it does |
|---|---|
| `vccore` | Entry point: starts the modules in order, and stops if an old standalone plugin is still installed |
| `vccore/vclitter*` | Wind-blown litter by place and weather |
| `vcaudioheap` | Enlarges the game's physical audio heap |
| `vccutscene` | Tommy's cutscene outfits and the language menu entry |
| `vcmusic` | Wanted, death and flying music, and the 2002 mission sounds |
| `vcsh_loader` | DualSense: virtual pad, triggers, haptics, light bar, speaker |
| `vcloading` | Loading-screen fix from FusionFix (GPL-3.0, upstream copy in `upstream/`) |
| `vcapc` | Indestructible APC and Rhino |
| `vccpufix` | Mjolnir's CPU fixes |
| `vcrain` | Rain droplets ([README](vcrain/README.md)) |
| `vcthunder` | Project Thunder ([README](vcthunder/README.md)) |
| `vcfusion` | Camera centring ([README](vcfusion/README.md)); steps aside when FusionFix is installed |
| `vcaudio` | The audio player the music and thunder modules use ([README](vcaudio/README.md)) |

Shared code, one copy of each:

| File | What it holds |
|---|---|
| `vccore/vc_image.*` | Where `GTAIV.exe` is in memory, and byte checks |
| `vccore/vc_game.*` | Native calls, the frame hook, patching, the player |
| `vccore/vc_profile.*` | `VCCore.ini`, read once |
| `common/startup_log.h` | `VCCore.log` |
| `common/rpf2.h` | RPF2 archives |
| `common/xaudio2_min.h` | XAudio2 |

Rules:

- All modules read `VCCore.ini` and write `VCCore.log`.
- Every patch checks the exact bytes first and does nothing if they differ.
- Do not call the Windows profile functions or open C runtime files while a DLL is loading. That deadlocked the game's
  start.
- Keep the start order in `vccore.c`.
- `vccore/vclitter_map.h` and `vccore/natives_table.h` are generated. Do not edit them by hand.
- The litter module runs only while every file in `vccore/vclitter_inputs.h` matches, the script archive's directory
  included.

`--fixtures` builds two tests: `vccore-fixture.exe` (start order and old-plugin checks) and `vcaudioheap-fixture.exe`.

## Licences

`vccore/natives_table.h` comes from the SC-CL / IV-SDK native declarations; the project claims no ownership of those names.

The controller source cites LinuxAudio4Dualsense5 0.6 (GeorgLegato, AGPL-3.0) for
Bluetooth speaker and haptics protocol work. Its preserved upstream license is
`vcsh_loader/AGPL-3.0-reference.txt`. Opus keeps its BSD and patent notices in
`../dependencies/opus-1.6/`. These notices preserve provenance and do not assign
a new blanket license to every project file.

## Binary patches

`dualsense-patches/` holds the two original hash-guarded binary patch scripts,
not NodixTech's full vendor source or binary. After installing
`tools/requirements-patches.txt`, supply the original GTA IV DualSense 1.4 ASI:

```sh
python3 -I tools/patch_dualsense.py --input /path/to/original/GTA_IV_DualSense.asi --output ../VCANGCE-build/GTA_IV_DualSense.asi
```

The wrapper refuses an existing output, preserves the input, applies patches
165 then 166, and verifies the release hash. It does not install a host audio
service or alter game settings.

`mjolnir-patch/patch_mjolnir.py` reproduces the shipped `Mjolnir_IV.asi` from
llamacomma's official RELEASE_1.3 binary (MIT), which is not included. It
requires the exact original SHA256 and changes five bytes: it skips the block
that switches off GTA IV's native graphics-quality budget check, and keeps both
CPU fixes. Standard-library Python only:

```sh
python3 -I native/mjolnir-patch/patch_mjolnir.py /path/to/original/Mjolnir_IV.asi ../VCANGCE-build/Mjolnir_IV.asi
```
