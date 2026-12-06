# Advanced Vice City Next Gen

**Tommy Vercetti's 1986 Vice City, played inside GTA IV: The Complete Edition.** The whole city and
the whole story, running on GTA IV's lighting, physics and Euphoria — with HD community art, the
activities and dialogue restored as native scripts, a native Vice City HUD, native PlayStation 5
DualSense support, and a wearable parachute.

**Build 2026-12-06** (6 December 2026).

No downgrade. No Games for Windows Live. No .NET runtime. It installs onto a clean, current
**GTA IV: The Complete Edition 1.2.0.59** and leaves your `GTAIV.exe` alone.

> **You need your own copy of GTA IV: The Complete Edition 1.2.0.59.** The game is not in this
> download, and no part of the retail game is redistributed here.

Windows and Linux use this same download. Steam and the Rockstar Launcher ship the same `GTAIV.exe`. On Windows that program is loaded at a different address each time, and these plugins follow it. There is no separate Windows patch and no separate Linux patch.

**Both editions are on Nexus:** <https://www.nexusmods.com/gta4/mods/1887>

The same two archives are attached to this repository's releases as numbered parts, because one
GitHub file has to stay under 2 GB. Open the `.001` file with 7-Zip. Each joined archive is the
same bytes as the single zip on Nexus.

This repository is the authored source of both of those files. The download has no source archive.

---

## Which edition?

Both editions contain the same city, missions, vehicles, characters, audio and scripts. They differ
only in how the picture is drawn.

| | **64 bit** | **32 bit** |
|---|---|---|
| Graphics | A separate 64-bit process draws the game through DXVK 3.2 and Vulkan | The game draws its own picture through DXVK 3.2, in its own process |
| Upscaling | Automatic **DLSS** on RTX cards, **XeSS** on Intel, **FSR** on everything else | None |
| Frame generation | Included. The switch ships off | None |
| Texture headroom | Larger streaming budget and a separate pool for big texture sets | VCBudget adds 256 MiB and turns that extra off if memory gets tight |
| CPU | The game thread can use more than one core | The same |
| 64-bit files | 9 | none. Every file is 32-bit, like GTA IV itself |
| Files | 359 | 333 |
| Download | `AVCNG64BIT-2026-12-06.zip`, about 8.6 GB | `AVCNG32BIT-2026-12-06.zip`, about 8.4 GB |

**Take the 64 bit edition if your system can run it.** It is the full build: DLSS, XeSS, FSR,
optional frame generation, and more texture headroom. The graphics driver stays out of the game's
32-bit address space.

**Take the 32 bit edition** to run a single process with no 64-bit files in the folder. It has no
DLSS, XeSS, FSR, or frame generation. VCCore still lets the game thread use more than one core, and
VCBudget adds texture memory so the city does not unload.

GTA IV itself is a 32-bit program in **both** editions. Neither replaces `GTAIV.exe`.

---

## Download and extract

Each edition is one zip on the Nexus page.

1. Download the edition you want.
2. Extract it. You get a folder named **`release`**.
3. Copy everything *inside* it next to `GTAIV.exe`. Do not replace `GTAIV.exe`. A 5 December 2026 install is replaced by this copy.

The authored source of both editions is the [`source/`](source/) folder.
[`source/SHA256SUMS.txt`](source/SHA256SUMS.txt) names every file in that export. From a clone:

```sh
python3 -I source/tools/verify_source.py
```

GitHub's automatic *Source code (zip/tar.gz)* buttons are a snapshot of this repository. They are
not the mod, and the Nexus files do not contain a source archive.

### Checksums

| File | SHA-256 | Bytes |
|---|---|---|
| `AVCNG64BIT-2026-12-06.zip` | `4cfedaa5a76d8271299a00cf697c1ba3ca75cabc6eb8d1e4d56b10bac8253f8c` | 8,615,643,635 |
| `AVCNG32BIT-2026-12-06.zip` | `2c9f4216924dc1b386af4b15ec81041649bffa429ca0b03a8db4b079d6c4cb1e` | 8,404,697,856 |

`SHA256SUMS.txt` inside the extracted `release` folder checksums every installed file. On Linux,
run `sha256sum -c SHA256SUMS.txt` in that folder.

---

## What you need

- **GTA IV: The Complete Edition 1.2.0.59**, installed, updated, and run once to the main menu. A Steam copy and a Rockstar Launcher copy are the same program.
- A **64-bit operating system** and a **Vulkan 1.3** GPU with a driver that meets
  [DXVK 3.2's requirements](https://github.com/doitsujin/dxvk/wiki/Driver-support). The game is a
  32-bit program, so it needs your driver's 32-bit Vulkan support.
- About **30 GB free** while installing, besides the download and your backups.
- **Windows:** the Microsoft Visual C++ Redistributable — **x86** for both editions, and **x64** as
  well for the 64 bit edition.
- **Linux and Steam Deck:** a current Proton. Use a 64-bit/WoW64 prefix if you configure Wine
  yourself — that is what lets the 32-bit game use its full 4 GB.

**Back up your saves** (`Documents\Rockstar Games\GTA IV\Profiles`) before installing.

---

## After installing

- In **Settings → Display**, leave **Graphics API** on **Vulkan** and set **Anti-aliasing** to **Off**.
- **F7** opens the Vice City menu.
- Everything else — the full option list, every settings file, upscaler settings, and
  troubleshooting — is in **`README.md`** inside the release you downloaded.

---

## What's in it

- **Vice City's city and story**, plus the Everglades and Gator Keys, HD vehicles, characters and
  interiors, and a photoreal texture pass.
- **Native activities:** 35 rampages, hidden packages, business income, pizza throws, shop hold-ups,
  food counters, the shooting range, stunt bonuses, 154-item completion, and the Vice City stats page.
- **2002 street life:** district pedestrians, traffic and parked cars, gang territories that follow
  the story, wanted levels that drop once the police lose sight of you, Vice Squad chases, real-size
  vehicles, Ken Rosenberg's office, and Pole Position.
- **62 restored mission lines across 13 missions**, activity voices, chase and death music, and
  seven text languages.
- **Driving and gear:** per-vehicle handling tuned toward the real vehicle each model represents,
  rollover tuning for the Sentinel XS, Mesa Grande and Hotring Racer, an indestructible Rhino,
  Skimmer water takeoff, motorcycle helmets, tuned weapons, and a wearable parachute.
- **A native Vice City HUD and F7 menu** in pink and black. No ScriptHook .NET, no .NET runtime.
- **Native DualSense** over USB and Bluetooth: adaptive triggers, haptics, speaker siren and
  heartbeat, and a health and police light bar.
- **Water droplets without screen blood.** World blood decals stay. Distant street lamps are no
  longer cut off at 300 metres.

---

## Credits

This package builds on Revolution Team's Vice City conversion, Kn4ckers' Complete Edition
adaptation, and a large body of community art, alongside FusionFix, DXVK, DLSS-IV and the other
projects named in **`CREDITS.md`**, which ships inside both editions and lists every author, project
and licence. Vice City, GTA IV and their assets belong to Rockstar Games; nothing of theirs is
redistributed here.

`source/` is the authored source for both editions. The 32-bit plugin VCBudget is
[`source/native/vcbudget`](source/native/vcbudget). The 64-bit renderer is
[`source/native/vcrender`](source/native/vcrender) and
[`source/native/paired-dlssiv`](source/native/paired-dlssiv).
