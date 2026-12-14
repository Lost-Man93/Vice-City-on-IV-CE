# Building

Run everything from this folder. Keep outputs outside it, for example in `../build/`. The tools write new files only; none
of them installs anything or starts the game. Python 3.11 or newer.

## VCCore.asi

Zig **0.13.0**. Nothing else is needed; Opus, minimp3 and the rain and thunder sources are included.

```sh
python3 tools/build_native.py --zig /path/to/zig-0.13.0/zig --out ../build/native --fixtures
```

`--fixtures` also builds two test programs for Wine or Windows. `--show-warnings` prints compiler warnings. Two builds of
the same source are identical; [VALIDATION.json](VALIDATION.json) has the expected hashes.

`native/vccore/vclitter_inputs.h` pins the game files the litter module relies on, including the directory of
`script.img`. After changing any script or a pinned file, update that header and install both together. Otherwise the
module switches itself off.

## Renderer

Zig **0.15.2**. See [native/vcrender/README.md](native/vcrender/README.md).

```sh
python3 native/vcrender/build.py --zig /path/to/zig-0.15.2/zig --output ../build/vcrender --check-release --tests
```

The paired upscaler needs SDKs that are fetched separately: [native/paired-dlssiv/README.md](native/paired-dlssiv/README.md).

## VCBudget.asi (32-bit edition)

Zig **0.15.2**, from `native/vcbudget/`:

```sh
zig cc -target x86-windows-gnu -shared -O2 -s -o ../../../build/VCBudget.asi vcbudget.c ../vccore/vc_image.c
```

Set the two link timestamps to 0 to get the published file; [native/vcbudget/README.md](native/vcbudget/README.md) has
the hash and the tests.

## Scripts

`openssl` in PATH and `pip install -r requirements.txt` (FourFury 0.13.3). The encryption key is read from your own
`GTAIV.exe`.

```sh
python tools/scoasm/scoasm.py asm scripts/pizza.scasm --exe /path/to/GTAIV.exe
```

Put the result into a copy of the installed `script.img` in place of that one member. Do not rebuild the whole archive for
the current release: `tools/build_scripts.py` accepts only the build-287 archive as its resource source.

Rules of the assembler and the game's script machine are in [scripts/README.md](scripts/README.md).

## Configuration

```sh
python3 -I tools/check_model_order.py
python3 -I tools/check_model_order.py --root "/path/to/game"
```

## Binary patches

```sh
pip install -r tools/requirements-patches.txt
python3 -I tools/patch_dualsense.py --input GTA_IV_DualSense.asi --output ../build/GTA_IV_DualSense.asi
python3 -I native/mjolnir-patch/patch_mjolnir.py Mjolnir_IV.asi ../build/Mjolnir_IV.asi
```

Both accept only the exact original file.

## After an edit

Refresh the changed rows of `PROVENANCE.json` and `SHA256SUMS.txt`, the hashes in `VALIDATION.json`, and for the renderer
`EXPECTED` in its `build.py`.
