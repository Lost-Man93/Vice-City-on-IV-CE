# Advanced Vice City Next Gen

**Tommy Vercetti's 1986 Vice City, played inside GTA IV: The Complete Edition.** The whole city and
the whole story, running on GTA IV's lighting, physics and Euphoria — with HD community art, the
activities and dialogue restored as native scripts, a native Vice City HUD, native PlayStation 5
DualSense support, and a wearable parachute.

No downgrade. No Games for Windows Live. No .NET runtime. It installs onto a clean, current
**GTA IV: The Complete Edition 1.2.0.59** and leaves your `GTAIV.exe` alone.

> **You need your own copy of GTA IV: The Complete Edition 1.2.0.59.** The game is not in this
> download, and no part of the retail game is redistributed here.

[**Download the latest release**](https://github.com/dillonherring9/gta-iv-modern-ryzen-apu-config/releases/latest)

---

## Which edition?

Both editions contain the same city, missions, vehicles, characters, audio and scripts. They differ
only in how the picture is drawn.

| | **64 bit** | **32 bit** |
|---|---|---|
| Graphics | A separate 64-bit process draws the game through DXVK 3.2 and Vulkan | The game draws its own picture through DXVK 3.2, in its own process |
| Upscaling | Automatic **DLSS** on RTX cards, **XeSS** on Intel, **FSR** on everything else | None in-game; use your platform's or driver's scaling |
| Texture headroom | Larger streaming budget and a separate pool for big texture sets | The engine's own budget |
| 64-bit files | 8 | none — every file is 32-bit, like GTA IV itself |
| Files | 3,823 | 3,797 |
| Download | about 8.6 GB | about 8.4 GB |

**Take the 64 bit edition if your system can run it.** It is the full build: upscaling, more texture
headroom, and the graphics driver kept out of the game's 32-bit address space.

**Take the 32 bit edition** if you would rather run a single process with no 64-bit files in the
folder, or if a 64-bit helper process is a problem on your setup.

GTA IV itself is a 32-bit program in **both** editions. Neither replaces `GTAIV.exe`.

---

## Download and extract

Each edition ships as **5 numbered parts**, because GitHub limits the size of a single file.

1. Download **every** part of the edition you want — `.001` through `.005`. All of them are required.
2. Extract with [7-Zip](https://www.7-zip.org/). **Open only the `.001` part**; 7-Zip finds the rest
   itself. Windows' built-in unzip cannot open a split set.
3. You get a folder named **`release`**. Copy everything *inside* it next to `GTAIV.exe`.

Ignore GitHub's automatic *Source code (zip/tar.gz)* buttons — those are not the game.
`source.zip` is the authored source of this project.

### Checksums

| File | SHA-256 | Bytes |
|---|---|---|
| `AVCNG64BIT.zip` | `40a6f0900f455de075835dea406213cdc2b619a6c3ee44a5763ea85b683c0944` | 8,612,081,440 |
| `AVCNG32BIT.zip` | `4dca85d0a79e81388309e78c7a1655628d274a97cff5d694435831c275b386eb` | 8,401,990,330 |

`PARTS-SHA256SUMS.txt` checksums each part, and `release/SHA256SUMS.txt` inside the extracted folder
checksums every installed file. On Linux, run `sha256sum -c SHA256SUMS.txt` in that folder.

---

## What you need

- **GTA IV: The Complete Edition 1.2.0.59**, installed, updated, and run once to the main menu.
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
  the story, 2002-style wanted levels with Vice Squad chases, real-size vehicles, Ken Rosenberg's
  office, and Pole Position.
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

`source.zip` carries the authored source for the build you downloaded
(64 bit `2d4879a0ca5deede…`, 32 bit `7cfdfa93be9b9f8f…`).
