# Building

Source snapshot: **Build 2026-12-12** (12 December 2026). The current
96-script tree includes the grouped alphabetical F7 selections. VCCore now
includes the contextual litter controller and exact paired asset/input pins.
Public defaults retain water droplets with BloodDrops=0; original lighting
and surface-blood assets match Build279. Earlier dated sections below retain
their historical scope. See VALIDATION.json for current build evidence.


Run these commands from the **source folder root**, the directory containing
this file. This also applies when the folder is nested under `source/` in a
larger repository. Keep outputs in a separate directory such as
`../avcng-build/`.

Before editing, run `python3 tools/verify_source.py` to verify the published
source snapshot. [PROVENANCE.json](PROVENANCE.json) records origins and export
adjustments; [VALIDATION.json](VALIDATION.json) records publication checks and
release comparisons.

The repository's **Source checks** GitHub Actions workflow runs on pushes and
pull requests to `main`, and can also be started manually. It has two jobs:

- **Source integrity and native builds** verifies source checksums and model
  order, then builds VCCore, ScriptHook and both native fixture executables with
  Zig 0.13.0. Module sizes and SHA256 hashes, and fixture hashes, must match
  `VALIDATION.json`.
- **VCRender build and release hashes** verifies source checksums, rebuilds the
  renderer client and host with Zig 0.15.2, and checks both hashes using the
  existing builder's `--check-release` option. It also compiles the allocator
  and diagnostic stand-ins with `--tests`.

Both jobs use checksum-verified Zig downloads and need no game files. They
compile Windows fixtures without executing them; graphics tests, the paired
upscaler build and gameplay remain separate checks. After deliberate source or
documentation edits, refresh the affected `PROVENANCE.json` entries and
`SHA256SUMS.txt`. If native outputs intentionally change, review and update the
expected identities in `VALIDATION.json` from a fresh build as well. An
intentional renderer change also needs reviewed release hashes in its builder.

Use Python **3.11+**. Native builds require **Zig 0.13.0** and target 32-bit
Windows. The included Opus subset is built automatically for `VCCore.asi`.
No downloaded Windows SDK or original game files are needed for native builds.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python -I tools/build_native.py --zig /path/to/zig --out ../avcng-build/native
```

On Windows, activate `.venv\Scripts\activate` instead. The default output is
**VCCore.asi**. `--module scripthook` builds the legacy **ScriptHook.dll** ABI,
and `--module vccore` builds only VCCore. Optional legacy module IDs are
`vcaudioheap`, `vcmemory`, `vcmusic` and `vcsh_loader`; they build historical
standalone ASIs from the retained module sources and are not release outputs.
The consolidated release uses VCCore. Its dispatcher refuses to initialize if
any legacy ASI is present, so never ship a legacy ASI beside VCCore; remove
those standalone outputs when using the consolidated layout. The consolidated
modules read one settings file, `VCCore.ini`, and write one log,
`VCCore.log`; the historical standalone `VCMemory.asi` still reads
`VCMemory.ini`. Logs also keep module prefixes inside `VCCore.log`.

`--fixtures` additionally compiles the isolated audio-heap guard and VCCore
dispatcher fixtures; running them under Windows or Wine is a separate action. See [native/README.md](native/README.md)
for module dependencies, initialization behavior and notices. The retained
startup helpers and deferred ScriptHook startup logger remain part of the build.

## Configuration and model order

The [configuration snapshot](config/README.md) contains the current text
loaders, IDE definitions and `stationslimit.txt`. Check it with the standard
library only; no game installation or save files are needed:

```sh
python3 -I tools/check_model_order.py
```

To check an extracted checkpoint-287 release or an installed game instead:

```sh
python3 -I tools/check_model_order.py --root "/path/to/release" --report ../avcng-build/model-order.json
```

The second command also checks that release's `GAME.DAT16` identity. This binary
radio file is supplied by the playable release, rather than embedded here. The
report must be new and outside both the source folder and the checked root.

The checker expands the actual IDE load order and checks the original 5,740
definitions followed by the eight new dancer peds. Peds share the model list
with objects; `hier` records are excluded and an MLO contributes its header.
Inserting, deleting or reordering definitions ahead of an existing model can
make saved pickups display another model. Append new definitions after the
entire existing load order. The checkpoint-241 radio-list retry was undone
after it broke saves; preserve the current station list and limit of 10.
These checks establish configuration identities and order, not gameplay.

## Scripts

The maintained live tree is `project/sources/scripts-live/` in the project
folder; the `scripts/` tree in this export is the checksummed Build 287
snapshot. For a one-member change to an installed release, patch that member in
a copy of the release image rather than rebuilding the whole archive. In
particular, do not run `tools/scoasm/build_img.py`: it loads the whole archive
and once replaced the release `vc_army.sco`.

Script builds need `openssl` in PATH and the pinned **FourFury 0.13.3** from
`requirements.txt`. Supply your own GTA IV CE executable to read its encryption
key and the **checkpoint-287** release archive as a read-only resource baseline:

```sh
python tools/build_scripts.py --exe "/path/to/GTAIV.exe" --resources-from "/path/to/release/update/common/data/cdimages/script.img" --out ../avcng-build/scripts --compare "/path/to/release/update/common/data/cdimages/script.img"
```

The baseline is hash-guarded to the current release; an older script-only IMG
cannot supply its resources. It contains **4,296 members**: the **96** covered
gameplay scripts, **21** preserved network scripts and **4,179** other game
resources. The builder assembles all 96 sources and retains the other **4,200**
complete allocations, including their metadata and padding. It writes
`script.img` and `build-report.json` outside this export and the game directory.
With a reference built from the same sources, `--compare` checks the complete
archive byte for byte. The packaged 287 baseline differs only where the
exported canonical scripts were refreshed. For edited scripts, omit
`--compare` and review the report; the resource baseline
is still required. See [scripts/README.md](scripts/README.md) for details.

The assembler models `PushS` as signed 16-bit and rejects out-of-range operands.
Use full-width `Push` for positive global addresses above 32767. For example,
`PushS 60000` is invalid source; encoding those bits would execute as -5536 in CE
and could corrupt memory through `GetGlobalPs`. See [scripts/README.md](scripts/README.md)
for the other CE constraints.

Check the built archive's signed operands and direct global addresses with:

```sh
python tools/check_script_contracts.py --exe "/path/to/GTAIV.exe" --image ../avcng-build/scripts/script.img --report ../avcng-build/script-contracts.json
```

The checker selects the 96 covered scripts from either a mixed archive or their
96-member projection. It does not audit the preserved network scripts or game
resources. The report must be a new file outside the export and game. An optional
`--negative-control "/path/to/old/script.img"` verifies that an older broken
archive is detected and intentional negative short constants are preserved.
The check covers adjacent integer-immediate `GetGlobalPs` operands against the
declared global storage; computed indices, control flow and gameplay require
separate review. Retained checkpoint-224 verification detected all 443 invalid
addresses in the checkpoint-221 negative control.

The optional DualSense patch path needs **pefile 2024.8.26** and the supported
original NodixTech DualSense 1.4 ASI, which is not included:

```sh
python -m pip install -r tools/requirements-patches.txt
python -I tools/patch_dualsense.py --input "/path/to/original/GTA_IV_DualSense.asi" --output ../avcng-build/GTA_IV_DualSense.asi
```

The wrapper applies the two hash-guarded patches in order and verifies the
final release hash. It preserves the input and refuses an existing output.
Builds do not copy runtime libraries, settings or content into a game. The
release supplies the models, textures, collision, language tables and audio
needed by the current scripts; these builders do not regenerate that content.

## Renderer and paired upscaler in Build 279

The renderer uses **Zig 0.15.2**, separately from the unchanged Zig 0.13.0
VCCore/ScriptHook builder above. Follow [VCRender's build instructions](native/vcrender/README.md)
and [the paired DLSS-IV instructions](native/paired-dlssiv/README.md). Those
portable builders resolve source inputs within this export and write separate
outputs; they do not install files into the game. Vendor SDK binaries are not
embedded in the source export; use the documented fetch path and applicable licences.

Build 279 retains the Build 269 renderer and the Build 264 paired upscaler.
The VCRender CI job runs the same renderer build and hash check documented
above. The paired upscaler needs the separately acquired SDK/CRT inputs in its
own README and is not built by CI. Its local export verification remains in
`renderer_verification` in [VALIDATION.json](VALIDATION.json), separate from the
renderer CI result and from gameplay observations.


## Build 279 destruction-animation pages

Use [assets/cutscene-pages/README.md](assets/cutscene-pages/README.md) to
reproduce 279 from the original 277 mixed IMG. The pinned FourFury dependency
above is shared. The tool writes a new output folder and never installs.
The normal 96-script builder above accepts the matching 279 container.


## Current287 builds

The script builder requires the matching287 script.img; it preserves the complete
mixed container, including unused previous allocations. Build VCCore and
ScriptHook with tools/build_native.py and Zig0.13.0 as documented above. The
litter map and exact287 integrity pins are supplied in native/vccore. Changing
runtime assets or the script directory requires regenerating those pins before
using a new native binary. The current recipe enforces the exact shipped pair.
For the litter particle and image conversion recipes see assets/contextual-litter.
These tools produce new outputs and do not install them.
