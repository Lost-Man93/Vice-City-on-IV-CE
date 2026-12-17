# Advanced Vice City Next Gen: source

Developer sources for the Vice City mod for **GTA IV Complete Edition 1.2.0.59**. The mod loads through the ASI loader
(`dinput8.dll`) and overlays `update/` and `plugins/`; it never replaces `GTAIV.exe`. Players want the release download,
not this folder.

This is the source of **release build 2026.12.16**. [SOURCE-STATUS.md](SOURCE-STATUS.md) says which shipped files it builds.

| Part | Output | Built with |
|---|---|---|
| [scripts/](scripts/README.md) | 96 gameplay scripts inside `script.img` | Python, `tools/scoasm` |
| [native/](native/README.md) | `VCCore.asi`: controller, music, thunder, rain, litter, loading and cutscene modules | Zig 0.13.0 |
| [native/vcrender/](native/vcrender/README.md) | `VCRender.asi` and `VCRenderHost.exe`: the 64-bit renderer (64-bit edition) | Zig 0.15.2 |
| [native/paired-dlssiv/](native/paired-dlssiv/README.md) | the upscaler's client and helper (64-bit edition) | Zig 0.15.2 and separate SDKs |
| [native/vcbudget/](native/vcbudget/README.md) | `VCBudget.asi` 3: texture budget, address-space reserve and DXVK settings (32-bit edition) | Zig 0.15.2 |
| [config/](config/README.md) | the text configuration the release ships, and its model-order baseline | none |
| [assets/](assets) | recipes for the litter particles and the two repaged cutscene archives | Python |

- [BUILDING.md](BUILDING.md): commands.
- [SOURCE-STATUS.md](SOURCE-STATUS.md): what this source matches, what was tested, what is missing.
- [CONTRIBUTING.md](CONTRIBUTING.md): the rules that keep saves and scripts working.
- [VALIDATION.json](VALIDATION.json), [PROVENANCE.json](PROVENANCE.json): build identities and file origins.
- [CREDITS.md](CREDITS.md), [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md): authors and licences.

`python3 tools/verify_source.py` checks every file against `SHA256SUMS.txt`.

Not included: the game, compiled plugins, models, textures, audio, maps, and the vendor DXVK, DLSS, XeSS and FSR
libraries. Some scripts were reconstructed from bytecode; no higher-level source exists for them here.
