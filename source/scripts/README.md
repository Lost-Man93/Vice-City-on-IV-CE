# Scripts

96 `.scasm` files: the assembly source of every gameplay script the mod changes. `tools/scoasm/scoasm.py` assembles each to
the installed `.sco` byte for byte; the command is in [BUILDING.md](../BUILDING.md).

- `members.txt`: archive order and resource types.
- `manifest.json`: source hashes and the hash of every assembled script (`canonical_projection`). Its `image` and
  `build_dependency` records describe the older build-287 archive that `tools/build_scripts.py` needs.

## Editing

Jumps, calls and switches use labels, so code can move. If a label appears twice, the last one wins. Keep explicit short
opcodes, float bit patterns, string padding and the `.data` section as they are. Native names come from
`tools/scoasm/natives32.h`; unknown ones stay numeric. Delete code that nothing can reach instead of jumping over it.

The existing parachute uses `vc8_parachute`, `parachutelauncher`,
`parachute_player` and `parachute_ai`. Full-size aircraft equip a wearable
pack in any seat while ordinary gun use remains available; `rcbaron` and
`tourmav` (this build's RC helicopter) are excluded. Mission/player guards
and temporary weapon blocking during actual parachute flight remain. The
adapter removes a leftover weapon-41 token; the launcher/player do not grant
it. The four parachute scripts use full-width `Push` for 443 positive global
loads fixed at checkpoint 224, preserving seven intentional negative short
constants. `vc_euphoria` protects all 30 installed parachute state names.

Pole Position's `ambstreams` now owns the added dancers, floor dances, lap
dance sessions, billing, statistics and asset progression. It reuses the two
floor dancers rather than spawning a second private-session dancer. The
previous `STRIP` private-session implementation was removed. The two bunny
accessory models depend on corrected private skeleton graphs in the release
assets; rebuilding scripts does not regenerate those assets.

Three CE constraints matter when editing these scripts:

- Script startup requires an exact supported stack class. The launcher uses
  1,024 words; a 2,048-word request is unsupported in CE 1.2.0.59.
- Opcode zero is named `Nop` by this lossless assembler, but the CE VM treats
  it as invalid when executed. Do not write one.
- `PushS` sign-extends its 16-bit operand, range -32768 to 32767. Use full-width
  `Push` for positive globals above 32767. `PushS 60000` executes as -5536 and
  can address memory before global storage. The assembler rejects overflow.
  Preserve real negative constants because changing them changes logic.
