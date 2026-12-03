# VCThunder: Project Thunder CE inside VCCore

Added 2026-12-02 in the plugin consolidation (`local/integration-2026-12-02/PLAN.md`, step 3b). It replaces
`plugins/ProjectThunderCE.asi`, `.ini`, `.log` and the `plugins/ProjectThunderCE/` folder.

## Source and what it is

Project Thunder CE is matiaselebi's native port of ItsClonkAndre's Project Thunder IV, licensed GPL-3.0. Its
repository is <https://github.com/matiaselebi/ProjectThunderCE>. The installed build was the official **1.9**
release (`ProjectThunderCE.asi` sha256 `42dfcee5…`), but the repository holds only one commit. Tags v1.8 and v1.9
point to it, and its CHANGELOG ends at 1.7. 1.8 and 1.9 were released as binaries only.

`../../dependencies/projectthunderce-1.7/` therefore holds that published source unchanged:
`source/ProjectThunderCE.cpp` plus LICENSE, README, CHANGELOG and LEEME. The release notes list what 1.8 and 1.9
added:

- the Ctrl+F7 settings menu (English/Spanish), which replaced the Ctrl+F8–F11 test keys;
- a `PTCE_GetLastStrike` export for Project Birds CE, which is not installed here;
- two menu options for flash length. The setting behind them, `StayOnScreenMinMs`/`MaxMs`, is already read by 1.7.

Every log message of 1.9 outside the menu is also in 1.7. The 1.7 source reads 105 of the 106 keys in the installed
INI; the one it doesn't read is `MenuSpanish`. VCCore runs this source with the 1.9 settings and without the menu.
That matches the user's request for built-in settings and no settings UI.

## Changes (applied at build time by `thunder_patches.py`; 14 exact replacements)

- **Settings built in** (`thunder_settings.h`, generated from the INI as installed on 2026-12-02). The values are
  the official 1.9 defaults plus the project's `ScriptedSpawnChance=0`: the scripted spots are Liberty City
  coordinates. `TestKeys=0` is added because 1.7's Ctrl+F8–F11 test keys default to on and 1.8 removed them.
  `MenuSpanish` is dropped.
- **Files.** The sounds and data are in `update/pc/audio/Sfx/projectthunder.rpf`: 28 files, the 1.9 release's
  `Audio`, `Thunder` and `Data` folders, unconverted. They are read through `vcthunder_glue.h`; BASS plays them from
  memory. The mod's own paths keep their shape, with `PT:` as the folder.
- **BASS**: since step 3c the BASS API comes from VCCore's own player (`native/vcaudio`), shared with VCMusic,
  which the mod already supports when another mod has initialised BASS. No `bass.dll` is used. Its DX8 effects
  (muffling, echo, reverb) now run, as on Windows; under Proton they never did (see `native/vcaudio/README.md`).
- **Log.** `VCCore.log`, with lines prefixed `thunder: `. It is written with Win32 file calls, because some lines are
  written while the loader lock is held. The log is no longer deleted at start; VCCore does that.
- **Entry point.** `vcthunder_DllMain` is a VCCore module, dispatched **first**. As a separate ASI, Thunder loaded
  before VCCore, so its hook on the 0x5C2A41 game-process call was the innermost; it still is. If a separate
  `ProjectThunderCE.asi` is loaded or present (in `plugins` or the game folder), the built-in copy stays off.

## seh.inc

The published source includes `seh.inc`, but the repository does not have it. `seh.inc` here rebuilds the design the
1.7 binary shows (its handler, disassembled):

- `FP_TRY`/`FP_EXCEPT` use a first-in-line vectored exception handler, a per-thread guard stack (TLS) and
  `__builtin_setjmp`.
- They catch the same seven hardware fault codes, and restore `fs:[0]` on recovery.
- One difference from 1.7: the handler redirects the faulting thread to `fp_recover()` and returns
  `EXCEPTION_CONTINUE_EXECUTION`, instead of jumping out of the handler.

As with any setjmp guard, locals changed inside a guard are unreliable in its `FP_EXCEPT`. None of the 23
except-branches uses one: they reset globals, clear containers, log or return constants.

## Build

The build compiles the patched copy with zig 0.13 `c++`, `-std=c++17 -fms-extensions -fasm-blocks` (the hook stubs
are MSVC-style `__asm` blocks, checked instruction by instruction) and `-fno-autolink`.

## Tests

`local/integration-2026-12-02/fixtures/t_thunder.cpp` runs under Wine and checks:

- **Guards:** a single fault, 50 in a row, nested guards and divide by zero are all recovered; the SEH chain and the
  guard stack are restored; C++ exceptions pass through.
- **Settings:** the built-in values.
- **Archive and data:** listing and reading from the archive, and both data files (2 substations, 6 spots).
- **BASS:** it loads from `plugins\VCMusic` and decodes an archived MP3 from memory.
- **Outside the game:** the module stays off outside GTAIV.exe.

Storms themselves need the game.
