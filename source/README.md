# VCANGCE source — Build 279

Current snapshot: **Build 287**, matching **VCANGCE-287.zip**. The current
96-script tree includes the grouped alphabetical F7 selections. VCCore now
includes the contextual litter controller and exact paired asset/input pins.
Public defaults retain water droplets with BloodDrops=0; original lighting
and surface-blood assets match Build279. Earlier dated sections below retain
their historical scope. See VALIDATION.json for current build evidence.


Current snapshot: **Build 279**, matching **VCANGCE-279.zip**. The gameplay
sources, native plugins, renderer and public defaults are unchanged from Build 277.
The new [destruction-animation repacker](assets/cutscene-pages/README.md)
rebuilds the two smaller-page WADs and exact mixed IMG from the supported 277
container. It preserves animation data and does not install files.
The owner reports the Demolition Man fix is consistent in play tests;
Trojan Voodoo receives the same preventative resource treatment.
Earlier build sections below retain their historical scope.


Developer sources for **Vice City Actual Next Gen CE** (**VCANGCE**), targeting
GTA IV Complete Edition **1.2.0.59**. Players can find the playable package through
the repository's main README and release downloads.

| Component in Build 279 | Current source and verification |
|---|---|
| 96 gameplay scripts | Build 277 sources; rebuild the complete current mixed IMG with the matching Build 279 resource baseline |
| VCCore and ScriptHook | Unchanged from Build 277; CI rebuilds both binaries and checks their recorded release hashes |
| VCRender client and host | Build 269 implementation; CI rebuilds both binaries with Zig 0.15.2 and checks their recorded release hashes |
| Paired DLSS-IV client and helper | Build 264 implementation, retained through 279; separate SDK-dependent build and recorded local verification |
| Public text configuration | Build 277 defaults, including the Admiral handling; retained in 279 |
| Destruction-animation repacker | New in Build 279; recreates the two smaller-page WADs and current IMG from the supported Build 277 input |

See [BUILDING.md](BUILDING.md) for commands and CI scope, and
[SOURCE-STATUS.md](SOURCE-STATUS.md) for the distinction between exact-build
checks, isolated fixtures and gameplay observations.

This folder contains all **96 current game-script assembly sources**, the
maintained native module sources and the dispatcher that combines six of them
into **VCCore.asi**, the Mjolnir quality-check patch, the two project DualSense
binary patches, portable build
tools and the Opus source subset used by the controller loader. The existing Zig 0.13.0 native builder produces **VCCore.asi** and **ScriptHook.dll**.
The separate renderer builders produce **VCRender.asi**, **VCRenderHost.exe**,
and the paired **dlssiv-client.dll** and **dlssiv-helper-bridge.exe**, using Zig 0.15.2. Game executables, compiled
plugins and binary game assets are supplied separately. Some scripts were
reconstructed from current bytecode; the export does not contain every original
author's high-level source.

The [configuration snapshot](config/README.md) includes the current text loaders,
model definitions and station-limit setting, with a read-only model-order
checker. The current build keeps the original 5,740 model definitions in order and
appends the eight new dancer peds after every existing model. Pedestrians and
objects share this numbering. The attempted checkpoint-241 radio-list change
was undone after it broke existing saves; the current station limit remains 10.

The scripts include the native parachute controllers, automatic wearable-aircraft
adapter, movement compatibility changes and the expanded Pole Position routines.
The club uses eleven occupied pole/table dancer positions and two floor dancers offering
GTA IV-style lap dances, while retaining Vice City's payment and business
progression. The pizza mission throws each box from the scooter with a native
animation and checks physical delivery. The native dispatcher keeps the
audio-heap, music and controller functionality and their configuration
filenames. Checkpoint 252 replaces the old memory module with outfit/language-only
VCCutscene, which no longer clears the world around cutscenes, and adds two
modules: a guarded backport of FusionFix's ed3ace loading-screen fix and VCAPC,
which makes every APC/Rhino indestructible. Earlier signed-global,
ragdoll-recovery and startup-lock repairs remain included. Checkpoints 253-254 change only release map
data (sidewalk trees removed, Vice City distant-lights index rebuilt); see the source status.

| Start here | Purpose |
|---|---|
| [BUILDING.md](BUILDING.md) | Dependencies and commands |
| [SOURCE-STATUS.md](SOURCE-STATUS.md) | Reproduction results and source gaps |
| [PROVENANCE.json](PROVENANCE.json) / [VALIDATION.json](VALIDATION.json) | Source origins and verification evidence |
| [scripts/](scripts/) | Current SCO assembly and mixed-archive manifest |
| [native/](native/) | Native modules, VCCore dispatcher and DualSense patches |
| [config/](config/) | Current text configuration, original model-order baseline and save-safety checks |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Changes and useful verification |
| [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) | Component notices and licensing scope |
| [CREDITS.md](CREDITS.md) | Creator and component credits retained for the current release |

The current `script.img` also holds preserved network scripts and game resources.
To rebuild it, supply the checkpoint-279 archive with `--resources-from`; the
builder replaces the 96 covered scripts and preserves all other allocations.
See [BUILDING.md](BUILDING.md) for the complete command.

The build tools create separate outputs and do not install the mod or run the
game. This curated export rebuilds the covered code. It does not assemble the
full playable release or regenerate its binary radio, language, map, model,
texture, collision and audio integrations. The included text configuration is
an exact authoring snapshot, rather than a complete asset build pipeline.
Read the source status for vendor-source gaps and current gameplay evidence.

Run `python3 tools/verify_source.py` to check the published source checksums
before editing it.

## Build 269 renderer sources

[Native VCRender](native/vcrender/README.md) contains the current 32-bit client
and 64-bit host, including backend allocation errors (262), failed-load diagnostics
(263) and the physical resource pool (264). [Paired DLSS-IV](native/paired-dlssiv/README.md)
contains the matching adapted upscaler client/helper and their build instructions.
GTAIV.exe remains 32-bit; rendering and upscaling execute in external 64-bit processes.
The export does not convert the game executable or remove every engine memory limit.

The current 96 scripts match Build 277. VCCore, ScriptHook, the renderer/upscaler,
model numbering and radio baseline retain their preceding exact-build evidence.
[VALIDATION.json](VALIDATION.json) separates them from new renderer export checks.
The exact packaged text settings are in [config/runtime-defaults.json](config/runtime-defaults.json).
No game executable, compiled plugin, release asset or generated gameplay log is included.

Build 269 also contains retained-swapchain identity after Reset (266), borderless
activation handling (267), a bounded one-time startup-window handoff (268), and
review repairs to implicit surfaces, mapping retry, capture ownership and FSR
failure quarantine (269). Client and host now require renderer protocol 4.
Actual nested Gamescope startup/menu/gameplay was confirmed on 268; 269 has
isolated regression coverage, with actual-game and full Steam Gaming Mode
confirmation still pending. See SOURCE-STATUS.md for the evidence boundary.

## Build 277 updates

The five changed assembly sources since 269 are ambstreams (table dancer and
empty rear curtain pole), loader_script (saved-PC-preserving startup shim),
range_bootstrap (parachute priority), vc8_parachute (hide restored clothing
before streaming waits) and parachutelauncher (hide before its outfit-change
yield). All 96 sources freshly rebuild the exact 277 script.img when supplied
the matching release container. Flight/AI scripts remain unchanged.

`config/game/update/common/data/handling.dat` includes the current Admiral
mass, center of gravity and suspension tune. The other 277 differences are
binary asset integrations: the 2048 texture/frontend cap, corrected compressed
strides and replacement Admiral model/textures. Their payload identities are
recorded in VALIDATION.json. Binary models/textures and their proprietary
source assets are not embedded here. Native code and renderer outputs are
byte-identical to the preceding 269 release.
