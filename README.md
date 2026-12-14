# Advanced Vice City Next Gen

**Vice City, its city and its story, inside GTA IV: The Complete Edition.** No downgrade, no Games for Windows Live, no .NET, and your `GTAIV.exe` is never replaced.

**Final release, build 2026-12-14.** Download it from [Releases](https://github.com/Lost-Man93/Vice-City-on-IV-CE/releases) or from [Nexus Mods](https://www.nexusmods.com/gta4/mods/1887).

> [!IMPORTANT]
> **Start a new game.** Saves from earlier builds do not work with this release.

> [!NOTE]
> The Pole Position dancers are nude. This mod is for adults.

## Which edition?

Both have the same city, missions, vehicles, audio and scripts, and share saves. Only the way the picture is drawn differs.

| | **64 bit** | **32 bit** |
|---|---|---|
| Best for | Most players | Anyone who wants a single process and no `.exe` files |
| Picture | Drawn by a separate 64-bit program (DXVK 3.2.1, Vulkan) | Drawn by the game itself (DXVK 3.2.1, Vulkan) |
| Upscaling | DLSS, XeSS or FSR, chosen for your card | None |
| Frame generation | Included, off by default | None |
| Extra texture memory | 1,024 MiB | 256 to 512 MiB, adjusted as you play by VCBudget 2 |
| Files | 359 | 333 |
| Download | `AVCNG64BIT-FINAL-2026-12-14.zip`, 8.6 GB | `AVCNG32BIT-FINAL-2026-12-14.zip`, 8.4 GB |

**If you are not sure, take 64 bit.** GTA IV itself stays a 32-bit program in both.

## What you need

- Your own **GTA IV: The Complete Edition 1.2.0.59**, run once to the main menu. The game is not included.
- A 64-bit system and a Vulkan 1.3 graphics card that meets [DXVK's driver requirements](https://github.com/doitsujin/dxvk/wiki/Driver-support).
- Windows: Visual C++ Redistributable **x86**, and also **x64** for the 64 bit edition.
- Linux and Steam Deck: a current Proton, and the launch option `WINEDLLOVERRIDES="dinput8=n,b" %command%`
- About 30 GB free while installing.

## Install

1. Back up your game folder and your saves (`Documents\Rockstar Games\GTA IV\Profiles`).
2. Download **every part** of one edition from [Releases](https://github.com/Lost-Man93/Vice-City-on-IV-CE/releases) into one folder, then open the `.001` file with [7-Zip](https://www.7-zip.org/). Windows' own unzip cannot open split files. Nexus has each edition as one zip.
3. Copy everything inside `release` next to `GTAIV.exe`.
4. In the display settings, leave **Graphics API** on **Vulkan** and **Anti-aliasing** **Off**.
5. Start a new game. **F7** opens the Vice City menu.

GitHub's automatic *Source code* downloads are not the mod.

## What's in it

- **Vice City, whole.** The city and its story on GTA IV's lighting, physics and Euphoria, plus the Everglades and Gator Keys, with HD vehicles, characters and interiors.
- **Things to do.** 35 rampages, hidden packages, business income, pizza throws, shop hold-ups, food counters, the shooting range, stunt bonuses, 154-item completion and the Vice City stats page.
- **Street life.** District pedestrians and traffic, parked cars, gang territories that follow the story, Ken Rosenberg's office and the Pole Position club.
- **A new wanted response.** Vice Squad Cheetahs from 3 stars, Enforcers from 4, FBI Ranchers from 5, and the army with the Rhino and the Hunter at 6. Levels drop once the police lose sight of you.
- **Sound.** 62 restored mission lines across 13 missions, activity voices, chase and death music, thunder, and seven text languages.
- **Driving and gear.** Handling tuned per vehicle, an indestructible Rhino, Skimmer water take-off, motorcycle helmets, tuned weapons and a wearable parachute.
- **HUD and menu.** A native Vice City HUD and an F7 menu in pink and black. No ScriptHook, no .NET.
- **DualSense.** Over USB and Bluetooth: adaptive triggers, haptics, a speaker siren and heartbeat, and a health and police light bar.
- **Small touches.** Paper and leaves that blow through the streets, water droplets on the camera without screen blood, and street lamps that stay lit in the distance.

## New in this release

- All 96 game scripts cleaned: 255 KB of code that could never run is gone.
- Fixed the crash when the wanted level rose.
- Tidied VCCore and the renderer. VCCore is 120 KB smaller.
- DXVK 3.2.1 in both editions.
- 32 bit: VCBudget 2. It now raises and lowers texture memory in steps, measures free memory correctly on current Wine, and no longer drops a large part of the city at once when memory gets tight.

## Source

[`source/`](source/) holds the code for both editions; [`source/BUILDING.md`](source/BUILDING.md) explains how to build it. Check a clone with:

```sh
python3 -I source/tools/verify_source.py
```

## Checksums

| File | Bytes | SHA-256 |
|---|---|---|
| `AVCNG64BIT-FINAL-2026-12-14.zip` | 8,615,696,965 | `34175ad56eadfac8ee9c76ceb2266f184a1a1f001dbb9f9ee43205ed74ded091` |
| `AVCNG32BIT-FINAL-2026-12-14.zip` | 8,404,725,394 | `2eb4dfd61d7c52889e5630497c073056de406cfae22d70afbf2c144a5180c033` |

## Credits

This mod builds on Revolution Team's Vice City NextGen Edition, Kn4ckers' Complete Edition version, and the work of many modders and artists, with FusionFix, DXVK and DLSS-IV. `CREDITS.md` in each download names everyone. AI tools were used for part of the programming and the texture work.

Unofficial fan project, not affiliated with Rockstar Games or Take-Two.
