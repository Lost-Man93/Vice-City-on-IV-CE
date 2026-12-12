# Advanced Vice City Next Gen 32 bit

**A Vice City mod for GTA IV: The Complete Edition.** It adds Vice City — its city, story and street life — on GTA IV's lighting, physics and Euphoria, with HD art, native activities, a classic HUD, native DualSense support, and a wearable parachute. The mod loads through the ASI loader that ships with FusionFix (`dinput8.dll`) and overlays the game. It never replaces `GTAIV.exe`.

**Build 2026-12-12** (12 December 2026).

No downgrade. No Games for Windows Live. No .NET. The download does not contain `GTAIV.exe` or the retail game. You keep the executable from your own install.

This package is **333 files**. Every file is named in `SHA256SUMS.txt`.

Nexus: https://www.nexusmods.com/gta4/mods/1887

GitHub: https://github.com/Lost-Man93/Vice-City-on-IV-CE

The Nexus download is one archive, `AVCNG32BIT-2026-12-12.zip`, 8,404,841,094 bytes, SHA-256 `3087dbdb85d04cbd51e4837a7cc547260eb9fb262cc56ce99ce2238dfd5a9653`. GitHub's automatic Source code buttons are not the mod. This archive does not contain a source tree. The source is the `source/` folder in that repository, **Build 2026-12-12**.

## This edition

Windows and Linux use this same download. Steam and the Rockstar Launcher ship the same `GTAIV.exe`. On Windows that program is loaded at a different address each time, and these plugins follow it. There is no separate Windows patch and no separate Linux patch.

The game draws its own picture, in its own process, through DXVK 3.2. The file is `vulkan.dll`. That is DXVK's 32-bit `d3d9.dll` under the name FusionFix loads. There is no DLSS, no XeSS, no FSR, and no frame generation. The graphics menu does not offer those rows.

VCCore lets the game's main thread run on more than one core, instead of staying pinned to the first core. VCBudget adds 256 MiB to the texture budget so the city does not unload in a 32-bit address space, and turns that extra off if unmapped space drops under 600 MiB or the largest free gap under 200 MiB. VCCore and VCBudget follow `GTAIV.exe` whether Windows relocates it or Proton loads it at `00400000`.

## What you need

- Your own **GTA IV: The Complete Edition 1.2.0.59**, installed, updated, and run once to the main menu. A Steam copy and a Rockstar Launcher copy are the same program.
- A 64-bit operating system and a Vulkan 1.3 GPU whose driver meets [DXVK 3.2](https://github.com/doitsujin/dxvk/wiki/Driver-support). The game itself is a 32-bit program, so the 32-bit Vulkan driver has to be present.
- Windows: the Microsoft Visual C++ Redistributable, x86. This edition has no 64-bit program of its own, so the x64 package is not required.
- Linux or Steam Deck: a current Proton. If you set Wine up yourself, use a 64-bit WoW64 prefix so the 32-bit game can use its full 4 GB.
- About 30 GB free while installing, besides the download and your backups.

Back up your saves (`Documents\Rockstar Games\GTA IV\Profiles`) first.

> **Adult content.** Pole Position's dancers, and the stripper in that club's purchase cutscene, are nude.

## Install

1. On Nexus, download `AVCNG32BIT-2026-12-12.zip`. If the GitHub copy is split into numbered parts, open the `.001` file with 7-Zip.
2. Copy everything inside `release/` into the folder that contains `GTAIV.exe`. Overwrite when asked. Do not replace `GTAIV.exe`.
3. On Proton or Wine, set the launch option `WINEDLLOVERRIDES="dinput8=n,b" %command%`
4. In the game, leave Graphics API on Vulkan and Anti-aliasing off.

If a 64-bit copy was installed before, remove `plugins/VCRender.asi`, `plugins/VCRender.ini`, the whole `plugins/VCRender` folder, `plugins/global.ini`, and `DLSS-IV.cfg`. This edition does not use them.

From an install older than December 2026, also remove anything still left behind by plugins that are now inside VCCore: `plugins/ScriptHook.dll`, `plugins/Mjolnir_IV.asi`, `plugins/GTA_IV_DualSense.asi`, `plugins/ProjectThunderCE.asi`, `plugins/GTAIV.FusionRainDroplets.asi`, and the folders `plugins/VCMusic`, `plugins/ProjectThunderCE`, `plugins/audio`, and `plugins/VCScriptHook`.

## Play

F7 opens the script menu. The first save of a story should be a new game. A save made on an older build of this mod loads, and the population counts in this build apply to it.

## Uninstall

Delete the files this archive added and put your backed-up folder back. Saves live outside the game folder and are left alone.

## Credits

`CREDITS.md` names the people whose work is in this project. Unofficial fan project. Not affiliated with Rockstar or Take-Two.
