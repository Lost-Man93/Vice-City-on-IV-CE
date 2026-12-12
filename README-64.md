# Advanced Vice City Next Gen 64 bit

**A Vice City mod for GTA IV: The Complete Edition.** It adds Vice City — its city, story and street life — on GTA IV's lighting, physics and Euphoria, with HD art, native activities, a classic HUD, native DualSense support, and a wearable parachute. The mod loads through the ASI loader that ships with FusionFix (`dinput8.dll`) and overlays the game. It never replaces `GTAIV.exe`.

**Build 2026-12-12** (12 December 2026).

No downgrade. No Games for Windows Live. No .NET. The download does not contain `GTAIV.exe` or the retail game. You keep the executable from your own install.

This package is **359 files**. Every file is named in `SHA256SUMS.txt`.

Nexus: https://www.nexusmods.com/gta4/mods/1887

GitHub: https://github.com/Lost-Man93/Vice-City-on-IV-CE

The Nexus download is one archive, `AVCNG64BIT-2026-12-12.zip`, 8,615,815,906 bytes, SHA-256 `477a749a8c1c7c03faf0579f58f1868684a10884b465a71c80f8b71c0baa025e`. GitHub's automatic Source code buttons are not the mod. This archive does not contain a source tree. The source is the `source/` folder in that repository, **Build 2026-12-12**.

## This edition

Windows and Linux use this same download. Steam and the Rockstar Launcher ship the same `GTAIV.exe`. On Windows that program is loaded at a different address each time, and these plugins follow it. There is no separate Windows patch and no separate Linux patch.

A separate 64-bit process draws the game through DXVK 3.2.1 and Vulkan. That release turns descriptor heaps off on RTX 50 series cards. Upscaling is in the download: **DLSS** on RTX cards that can run it, **XeSS** on Intel, and **FSR** on AMD and other cards. `DLSS-IV.cfg` ships with `upscaler=-1` (the automatic choice) and `quality=1` (Quality).

**Settings > Graphics > Upscaling** turns that upscaler on or off. Off is the game's own resolution. **Frame Generation** is on the same page and ships off (`fg=0`). Turning either one on saves the choice. Frame generation starts in that session when it can, and asks for a restart when it cannot. Upscaling asks for a restart when the saved value is not the one this session started with.

World textures sample one mip coarser (`plugins/VCRender.ini`, `WorldMipBias=1`). Ped sheets at 2048×2048, 2048×1024 and 1024×2048 stay on the sharp mip. Set `WorldMipBias=0` to turn that off. `ExtraTextureMiB=1024` is the texture budget this build ships with.

VCCore is included. It lets the game's main thread run on more than one core, instead of staying pinned to the first core. VCCore and VCRender follow `GTAIV.exe` whether Windows relocates it or Proton loads it at `00400000`.

## What you need

- Your own **GTA IV: The Complete Edition 1.2.0.59**, installed, updated, and run once to the main menu. A Steam copy and a Rockstar Launcher copy are the same program.
- A 64-bit operating system and a Vulkan 1.3 GPU whose driver meets [DXVK 3.2](https://github.com/doitsujin/dxvk/wiki/Driver-support). The game itself is a 32-bit program, so the 32-bit Vulkan driver has to be present.
- Windows: the Microsoft Visual C++ Redistributable, both x86 and x64. `VCRenderHost.exe` is 64-bit. The game itself is 32-bit, so the x86 package is still required.
- Linux or Steam Deck: a current Proton. If you set Wine up yourself, use a 64-bit WoW64 prefix so the 32-bit game can use its full 4 GB.
- About 30 GB free while installing, besides the download and your backups.

Back up your saves (`Documents\Rockstar Games\GTA IV\Profiles`) first.

> **Adult content.** Pole Position's dancers, and the stripper in that club's purchase cutscene, are nude.

## Install

1. On Nexus, download `AVCNG64BIT-2026-12-12.zip`. If the GitHub copy is split into numbered parts, open the `.001` file with 7-Zip.
2. Copy everything inside `release/` into the folder that contains `GTAIV.exe`. Overwrite when asked. Do not replace `GTAIV.exe`.
3. On Proton or Wine, set the launch option `WINEDLLOVERRIDES="dinput8=n,b" %command%`
4. In the game, leave Graphics API on Vulkan and Anti-aliasing off.

If a 32-bit copy was installed before, remove `plugins/VCBudget.asi` and `plugins/VCBudget.ini`. They are not part of this edition.

From an install older than December 2026, also remove anything still left behind by plugins that are now inside VCCore: `plugins/ScriptHook.dll`, `plugins/Mjolnir_IV.asi`, `plugins/GTA_IV_DualSense.asi`, `plugins/ProjectThunderCE.asi`, `plugins/GTAIV.FusionRainDroplets.asi`, and the folders `plugins/VCMusic`, `plugins/ProjectThunderCE`, `plugins/audio`, and `plugins/VCScriptHook`.

## Play

F7 opens the script menu. The first save of a story should be a new game. A save made on an older build of this mod loads, and the population counts in this build apply to it.

## Uninstall

Delete the files this archive added and put your backed-up folder back. Saves live outside the game folder and are left alone.

## Credits

`CREDITS.md` names the people whose work is in this project. Unofficial fan project. Not affiliated with Rockstar or Take-Two.
