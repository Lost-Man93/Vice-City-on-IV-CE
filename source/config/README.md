# Configuration sources

**Build 2026-12-12.** The current
96-script tree includes the grouped alphabetical F7 selections. VCCore now
includes the contextual litter controller and exact paired asset/input pins.
Public defaults retain water droplets with BloodDrops=0; original lighting
and surface-blood assets match Build279. Earlier dated sections below retain
their historical scope. See VALIDATION.json for current build evidence.


This authoring snapshot contains **nine text files**: the eight model/radio
configuration files retained from the save-safe checkpoint 245 baseline, plus
the current Build 277 `handling.dat`. Every byte matches the packaged release.
The eight model/radio files keep their original order and station limit. The
Admiral handling follows the replacement W123-style model. This is developer
configuration rather than a complete game overlay; models, audio, textures,
placement data and your owned GTA IV CE come from the playable release and game.

The shared model list is expanded from `default.dat`, then `gta.dat`, with
`update/` precedence for `common:/` and `platform:/` paths. Peds count in that
same list. `hier` records do not count; an MLO contributes its header, not its
entity placements, rooms or portals. Repeated model definitions retain their
positions. Consolidating files must preserve the resulting ordered definitions.

The posted checkpoint-224 build defines the first **5,740** entries. Checkpoint
245 preserves that complete prefix and appends **F_Y_VCDANCER_07–14** as entries
5,740–5,747 (zero based), in a `peds` block at the end of the last loaded IDE,
`vc_models.ide`. Their earlier placement in `peds.ide` shifted old-save pickup
models. Future model definitions must be appended after the existing list;
inserting, deleting or reordering earlier definitions can change saved model
references even when every model remains present. The owner tested checkpoint
245 with an existing save: the Ocean View hotel shirt pickup is correct and all
Pole Position dancers are present. This is a specific gameplay confirmation,
not every-save or full-playthrough coverage.

The checkpoint-241 radio change broke existing saves and was undone. The
current `stationslimit.txt` is **10**, byte-identical to the posted 224 version.
The current `GAME.DAT16` retains the original radio object numbering and the
two appended vehicle-sound clones from step 233. Its expected raw identity is
recorded in [manifest.json](manifest.json); the binary belongs to the playable
release and is deliberately absent here. Do not reapply checkpoint 241's
nine-station GAME data or station limit.

From the Source folder, run the read-only, standard-library checker:

```sh
python3 -I tools/check_model_order.py
python3 -I tools/check_model_order.py --root "/path/to/release" --report ../avcng-build/model-order.json
```

The default checks this snapshot. `--root` checks an extracted playable release
or installed game, including the expected `GAME.DAT16` hash. Both modes compare
the full ordered model list, all nine authoring text identities, the five IDE loads and
selected pickup model positions against the frozen checkpoint-224 prefix plus
the eight new peds. JSON is printed to standard output; `--report` additionally
writes a new file outside Source and the input root. No game or save is written.

[model-order-224.json](model-order-224.json) records every `(section, name)`
entry in that frozen prefix, plus the identities of the eight unchanged CE base
text files used beneath the old release overlay. The listed indices are
zero-based model-list positions. The checker does not parse saves or assert a
single universal conversion between those positions and all save-record fields.
After intentional authoring changes, retain the old prefix and review any
updated checkpoint manifest separately; the supplied checker verifies this
published snapshot exactly.

## Packaged runtime defaults

[runtime-defaults.json](runtime-defaults.json) separately indexes all **12**
packaged `.ini`, `.cfg` and `.conf` files, including `VCRender.ini`, the ASI
loader's `global.ini`, private DXVK settings and the paired upscaler configuration.
These bytes match the frozen Build 287 release and retain Build 269's clean
controller speaker defaults. The model-order checker validates the nine
authoring text files; runtime defaults are
covered by the overall source checksum manifest and the separate defaults index.
With VCRender active, the in-game DirectX/Vulkan selector chooses only the
fallback; the package keeps `API = 1`.


Build 277 adds the exact current `handling.dat`: the ADMIRAL entry follows the
replacement W123-style model (1460kg, model-based center and suspension tuning).
Build 287 updates `VCRender.ini` (3576 bytes, `ExtraTextureMiB=512`) and keeps
the other runtime defaults from the earlier release. These files are inputs
for developers, not a standalone playable mod.
