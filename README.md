# Advanced Vice City Next Gen

**Vice City, its city and its story, inside GTA IV: The Complete Edition.** No downgrade, no Games for Windows Live, no .NET, and your `GTAIV.exe` is never replaced.

**Release build 2026.12.16.** Download it from [Releases](https://github.com/Lost-Man93/Vice-City-on-IV-CE/releases) or from [Nexus Mods](https://www.nexusmods.com/gta4/mods/1887).

> [!IMPORTANT]
> **Start a new game.** Saves from builds before 2026.12.16 do not work with this release.

## Which edition?

Both have the same city, missions, vehicles, audio and scripts, and share saves. Only the way the picture is drawn differs.

| | **64 bit** | **32 bit** |
|---|---|---|
| Best for | Most players | Anyone who wants a single process and no `.exe` files |
| Picture | Drawn by a separate 64-bit program (DXVK 3.2.1, Vulkan) | Drawn by the game itself (DXVK 3.2.1, Vulkan) |
| Upscaling | DLSS, XeSS or FSR, chosen for your card | None |
| Frame generation | Included, off by default | None |
| Extra texture memory | 512 MiB | 256 to 512 MiB, adjusted as you play by VCBudget 3, plus a 256 MiB reserve |
| Files | 359 | 333 |
| Download | `Advanced-Vice-City-Next-Gen-64bit-2026.12.16.zip`, 8.6 GB | `Advanced-Vice-City-Next-Gen-32bit-2026.12.16.zip`, 8.4 GB |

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

- Traffic now uses the airport roads, the boat channels join up, and a dead-end road stub is connected. Two road points that floated above Ocean Beach and the stadium are back on the ground.
- Traffic stays off the InterGlobal Studios lot until its gates open, traffic comes back after Trojan Voodoo, and a leftover map blip after a Kaufman Cabs mission is gone.
- Pickups inside the police station, bank, mall and strip club appear in their rooms again, and two health pickups no longer sit inside a wall and a step.
- Hospital and bank interiors have their own lighting.
- A new game loads the city around the starting point before you take control, and the intro now ends on the Vice City logo instead of an empty frame.
- Businesses pay only through the cash pickup at each property; they no longer pay twice. Food counters heal by the amount you pay.
- 17 pedestrian models no longer show a placeholder checker texture.
- Weapon, vehicle and hotel textures compressed: less video memory for the same look. Distant palms and trees end at 600 m, also to save memory.
- Handling data fixed for seven vehicles, and a duplicate car-colour row removed.
- Fixed the wanted-level police: Vice Squad Cheetahs and the other police units now get out and fight, and no longer vanish when shot.
- Fixed the crash when the wanted level rose.
- All 96 game scripts cleaned: code that could never run is gone.
- VCCore 1.9 and DXVK 3.2.1 in both editions.
- 64 bit: the extra texture memory is now 512 MiB, which keeps the game's memory steady on long drives.
- 32 bit: VCBudget 3. Besides moving texture memory up and down, it keeps a large block of the game's memory in reserve for the moment it runs low, and tells DXVK to use less memory while compiling shaders. No .exe files.

## Source

[`source/`](source/) holds the code for both editions; [`source/BUILDING.md`](source/BUILDING.md) explains how to build it. Check a clone with:

```sh
python3 -I source/tools/verify_source.py
```

## Checksums

| File | Bytes | SHA-256 |
|---|---|---|
| `Advanced-Vice-City-Next-Gen-64bit-2026.12.16.zip` | 8,615,697,448 | `8591519fcfb39e3f2222c8c9f92549fe3fe719117580995060d6ef818ab1d0e5` |
| `Advanced-Vice-City-Next-Gen-32bit-2026.12.16.zip` | 8,404,729,489 | `ff90146ad9d09ed17ea4d27c292d609a8eb5a2540ebbcb192e0bce404739481c` |

## Credits

This mod builds on Revolution Team's Vice City NextGen Edition, Kn4ckers' Complete Edition version, and the work of many modders and artists, with FusionFix, DXVK and DLSS-IV. `CREDITS.md` in each download names everyone. AI tools were used for part of the programming and the texture work.

Unofficial fan project, not affiliated with Rockstar Games or Take-Two.
