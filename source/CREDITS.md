# Credits — Advanced Vice City Next Gen

Advanced Vice City Next Gen brings together the work of many creators. The original games, the Vice City mod and the community assets belong to their respective authors. This project contributes the Complete Edition integration, the native adaptations, the 64-bit renderer, and the fixes and additions described in the README.

### The original games

- **Rockstar Games and the original development teams** — Grand Theft Auto: Vice City, Grand Theft Auto IV and The Ballad of Gay Tony; the original city, characters, missions, voices, music, animations and game technology, and the 2002 map placements, zones and parked-car spots that this package's added props, gang territories and parked vehicles follow.

### The Vice City mod and the modpack it builds on

- **Revolution Team** — GTA Vice City NextGen Edition, the foundation that brings Vice City's city, missions and characters to GTA IV's RAGE engine.
- **Kn4ckers** — [Vice City for GTA IV: The Complete Edition](https://github.com/knackers4/vce), the Complete Edition base mod used by this project.
- **GTATrilogyGames and the VCNE / DayL modding communities** — [GTA Vice City Actual NextGen Edition](https://github.com/GTATrilogyGames/ViceCityActualNextGenEditionModpack), including Vice City Actual Next Gen 8.0. This package uses that project's 7.0.1 foundation and selected 8.0 material: collected map, vehicle, weapon, sound and presentation work, and the parachute and blue Soiree suit source assets. Their later 8.0 rework is their own project.

### Engine fixes, mod loader and graphics

- **ThirteenAG and FusionFix contributors** — [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix) and the [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader). The loading-screen improvement from FusionFix's development version ([commit ed3ace4](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/commit/ed3ace47581c171f20d4557caaedfd7c89750ff7), GPL-3.0) is adapted into `VCCore.asi`. The shipped FusionFix build is the 5.1.2 pair. Its distant-lamp exclusion radius is set to 0 so Vice City street lamps are not dropped for being far from a Liberty City point.
- **ThirteenAG** — [Fusion Rain Droplets](https://github.com/ThirteenAG/FusionRainDroplets) (GPL-3.0), built into `VCCore.asi` from its source with water droplets on and screen blood off (`BloodDrops = 0`). It brings [safetyhook](https://github.com/cursey/safetyhook) (BSL-1.0), [Zydis](https://github.com/zyantific/zydis) (MIT), [injector](https://github.com/ThirteenAG/injector) and [Hooking.Patterns](https://github.com/ThirteenAG/Hooking.Patterns).
- **ChunkLeChuck** — [DLSS-IV](https://github.com/ChunkLeChuck/DLSSIV). Its bundled components retain their own notices, including AMD FidelityFX, NVIDIA DLSS, Intel XeSS, DXVK and Khronos/Vulkan components. See `plugins/VCRender/DLSSIV/licenses` and `plugins/VCRender/DLSSIV/LICENSE-XeSS.txt`.
- **Intel Corporation** — the XeSS SDK redistributed as `plugins/VCRender/DLSSIV/libxess.dll` under the Intel Simplified Software License in `plugins/VCRender/DLSSIV/LICENSE-XeSS.txt`.
- **llamacomma** — [Mjolnir IV](https://github.com/llamacomma/Mjolnir_IV) (MIT). Its two CPU fixes are built into `VCCore.asi`.

### Weather, music and sound

- **ItsClonkAndre** — [Project Thunder](https://github.com/ClonkAndre/ProjectThunderIV) (GPL-3.0); VWantedMusic, DeathMusicIV, VFlyingMusic, and the IV-SDK .NET native reference used during development. The shipped weather and music code is native. The .NET reference was a development aid and is not installed.
- **matiaselebi** — [Project Thunder CE](https://github.com/matiaselebi/ProjectThunderCE) (GPL-3.0), the native Complete Edition port, built into `VCCore.asi` from its published source; its sounds and data are in `update/pc/audio/Sfx/projectthunder.rpf`.
- **mmtsrn1** — [New Tire Skid Sound / BeamNG Sound Mod V2](https://www.beamng.com/threads/new-tire-skid-sound-updated.9056/), adapted into the road-skid sounds and matching controller audio.
- **lieff** — [minimp3](https://github.com/lieff/minimp3) (CC0), the MP3 decoder in `VCCore.asi`'s own audio player, which plays the music, the VC2002 sounds and the thunder. No BASS library ships any more.

### Controller support

- **NodixTech** — [GTA IV DualSense](https://www.nexusmods.com/gta4/mods/1136), whose controller behaviour is rebuilt natively inside `VCCore.asi` for Vice City; no file of the original plugin ships.
- **GeorgLegato** — [LinuxAudio4Dualsense5](https://github.com/GeorgLegato/LinuxAudio4Dualsense5), the Bluetooth speaker/haptics protocol (AGPL-3.0).
- **Xiph.Org Foundation and Opus contributors** — [Opus](https://opus-codec.org/) audio codec (BSD).

### Map, buildings and interiors

- **DrAnusTart / Dr-AnusTart** — [Vercetti Estate Overhaul](https://www.nexusmods.com/gta4/mods/644), [Ocean View Hotel Overhaul](https://www.nexusmods.com/gta4/mods/585), [V-Rock Interior](https://www.nexusmods.com/gta4/mods/599), and Access Rosenberg's Office and HD Overhaul.
- **Fizzora** — Interiors and Cutscenes Fixes (IaCF_VC), as credited by the upstream package; **Ivan992** — Gator Keys.
- The creators of the inherited **Various Map Edits, Starfish Mansion Overhaul Project, Realistic Handling & Physics (Shturmovik2), VCNE HD map pack, RestoredWeapons, Cutscene Recognition, Mint Ocean Waters and TreesMod**. Some author identities were not recoverable from the preserved packages. Their work is still acknowledged by its published mod name.

### Vehicles

- **MrOort** — [Proper HD Vehicles for GTA Vice City NextGen / Proper HD Era Vehicles – Lore Friendly](https://www.nexusmods.com/gta4/mods/1012). The pack credits **Myst, BigDudeManzo, Mr.Lorenzo, MeehmetEmin07, Excelsior, Budilov_Play, Saharov Channel, Svetlakov, Spartan112, AIGE, R&E, Peerless, RE, Vsoreny, YSS323, Dr_CHANI, Claude_Lib, DK22Pac, Thundersmacker, MGgames100, cromchen, Nitroflasche, K.E.Y (shaxtar), Milcin, Tonebee / twattyballs2011, Algonquin Hood, Ixl_Vanquish_MK, ThatOneHick, SimpleUnknown, KevinDV, deepcover0000, M4k3, G.C.T., direct_UA, Alex_SS, Ross [BloggerRoss], _CP_, dirprof, Diporrison's Lair, AXL163, Carface / Bigfoot2003, RoadRunner71, Intensified / Compeast, universetwisters, AlexandreRR, Milcin7, Rockstar Games and Ubisoft Reflections**. This carries forward the source pack's contributor credits. Individual upstream variants may have been superseded in this CE package.
- **Driver [GCU Modding Team]**, **DMN [GTA-Unlimited Team]**, **BubLik [GCU Modding Team]** and **deepcover0000** — the 1978 Ford Fairmont VCPD model, adaptation, updates and police livery.

### Characters, clothing and cutscenes

- **R0NALDMCDONLD / RONALDMCDONLD** — [Vice City Next Gen Edition HD Pedestrians](https://www.nexusmods.com/gta4/mods/539). Its page also credits **Riot-MH** for the US Army pedestrian.
- **Diya / _BasicallyDiya** and **XCLSIOR** — [Cutscene Retexture Project](https://libertycity.net/files/gta-4/222231-cutscene-retexture-project-vice-city.html), including character, prop, clothing and environment textures and the Ken Rosenberg/Mercedes retextures.
- **Lukakion** — Improved Tommy’s Clothes, credited by the upstream 8.0 package. The blue Soiree suit and its clean and wounded cutscene forms are adapted from that package’s player and Cutscene Retexture Project assets.
- **A.R Scorpion / A.R.Scorpion** — VCNG Cutscene Patch outfit models; **xdd5110** — the original cutscene-outfit model-loading concept and upstream script work.
- **metalwars** and **Kevin1230san** — the Pole Position nude dancer models, including the source models used for the added dancer variations.
- **BrynnaDaRosa** — **Playboy Bunny Niko Bellic**, the source of the black bunny ears, bow-tie collar and cuffs adapted for two Pole Position dancers. The original author’s page is [Brynna on Patreon](https://www.patreon.com/Brynna).

### Gameplay systems, HUD and menus

- **CyanFire** — [Vice City Nextgen Edition – Classic HUD](https://www.nexusmods.com/gta4/mods/667), reimplemented here as a native game script.
- **Rockstar Games / The Ballad of Gay Tony** — the original parachute scripts, models, animations and sounds used by the native parachute integration. The 8.0 package supplied those assets, and this project adapted them for the Complete Edition.
- **LotsofEds / ServalEd** — [MoveImprove](https://github.com/LotsofEds/MoveImproveIV-SDK), whose parachute animation and ragdoll compatibility predicate is translated into the existing native movement script.
- **CGP** — Enhanced Fighting And Euphoria, with features rebuilt natively here.
- **catsmackaroo, ItsClonkAndre and LibertyTweaks contributors** — [LibertyTweaks](https://github.com/catsmackaroo/LibertyTweaks), with selected features reimplemented natively; **Zolika1351** — ZMenu, a reference for the F7 menu.
- **Sergeanur** — [SCFIX-Miami](https://github.com/Sergeanur/SCFIX-Miami), an original Vice City script reference for activities, population, parked cars and restored dialogue.

### Languages

- **Arcenciel1991** — [GTA VC Actual NextGen Japanese Translation](https://www.nexusmods.com/grandtheftautovicecity/mods/695), including its Japanese font.
- **AIO All Classic Language Patch v2.0 creators**, shared by **Contremaitre** — French, German, Italian and Spanish text, fonts and translated images. Contremaitre is credited as the known source and distributor, rather than assigned sole translation authorship.

### Technical references and development tools

- **gutbash** — [revd](https://github.com/gutbash/revd), technical reference for the physical audio heap location and 192 MiB capacity precedent. The included audio-heap plugin is independent project code. revd’s engine-slot relocation and config writer are not included.
- **Alexander Blade / scocl** and **SC-CL contributors** — compiler, header and native-reference work used for native script development; **FourFury** — RAGE-format tooling used during inspection and authoring. These development credits do not mean the tools are player requirements.
- **Xintao Wang and the Real-ESRGAN contributors** — [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) (ncnn Vulkan build, realesr-animevideov3 model, BSD-3-Clause), used for the photoreal colour pass over the Vice City textures. It is a development tool, not a player requirement.
- **GTABase, GTAMods Wiki and the wider GTA modding community** — vehicle and format references, documentation and shared research.

### Parachute development

Development of the wearable parachute also drew on **Nixolas1**’s 2009 GTA IV parachute behavior reference, **Quechus13**’s canopy models, and **gongel**’s [GTA V backpack port](https://www.nexusmods.com/gta4/mods/888). The package uses the native integration of *The Ballad of Gay Tony* parachute assets supplied through the 8.0 modpack.

### VCRender, 64-bit rendering and paired upscaling

- **Advanced Vice City Next Gen** — VCRender's 32-bit client and 64-bit renderer, the paired DLSS-IV integration, Vulkan interop, GPU-side synchronization, texture-budget safety, streaming diagnostics and physical-resource allocation. This is the project's renderer. GTA IV itself remains a 32-bit game.
- **Philip Rebohle, Joshua Ashton and DXVK contributors** — [DXVK](https://github.com/doitsujin/dxvk), the Direct3D-to-Vulkan implementation used by the 64-bit host. The bundled x64 Direct3D 9 and DXGI libraries are unmodified DXVK 3.2.1 from the official release, recorded in `plugins/VCRender/LICENSE-DXVK.txt`.
- **Chunk / ChunkLeChuck** — the paired [DLSS-IV](https://github.com/ChunkLeChuck/DLSSIV) client and helper used by VCRender's upscaling path (Apache-2.0), with project integration changes. Its original notice is preserved at `plugins/VCRender/NOTICE-DLSS-IV.txt` and its licence at `plugins/VCRender/LICENSE-DLSS-IV.txt`. The shipped 32-bit client accepts a successful XeSS result from the helper. The 64-bit helper already contained XeSS.
- **Advanced Micro Devices, Inc. and GPUOpen contributors** — [AMD FidelityFX Super Resolution](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), including the FSR 3.1 upscaler and RCAS sharpening, and FSR 4.1 where the official loader supports the card. AMD notices remain in `plugins/VCRender/DLSSIV/licenses`.
- **Jean-Laurent ROUZIES** — [DLSS5-Feeder](https://github.com/jlrouzies-fr/DLSS5-Feeder) transport and protocol headers (MIT), with portions derived from **NIGos**' dlss5-dx11-bridge (MIT). The original notices are retained. These protocol names describe technical dependencies. This package does not include DLSS 5.
- **The Khronos Group, LunarG and Valve** — Vulkan headers and related interfaces. The original header notices are retained. **Tatsuyuki Ishi** — [LatencyFleX](https://github.com/ishitatsuyuki/LatencyFleX), acknowledged in the paired DLSS-IV notice (Apache-2.0).
- **gutbash** — [b-bridge](https://github.com/gutbash/b-bridge), an earlier out-of-process rendering research reference used during this project's development. VCRender's core is project code. Its Vulkan and upscaler integration carries the project's bridge work and the separately credited transport dependencies above.

### Corrections

If a name or contribution is missing or incorrect, please open a GitHub issue with the original mod link or readme so the credit can be corrected. This is an unofficial fan project. These credits do not imply endorsement by the original authors.
