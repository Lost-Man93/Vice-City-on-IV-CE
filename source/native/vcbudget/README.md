# VCBudget

32-bit edition only. `VCBudget.asi` runs inside the game process and adds 256 MiB to GTA IV's texture budget, because that edition does not load VCRender. It turns the extra off if unmapped space drops under 600 MiB or the largest free gap drops under 200 MiB, and turns it back on after that recovers. Those limits are `VCBudget.ini` beside the plugin.

If `plugins/VCRender.asi` is present and `[VCRender] Enabled` is not 0, this plugin leaves the engine calls alone.

The 64-bit edition does not ship `VCBudget.asi` or `VCBudget.ini`.

Build with Zig 0.15.2:

```sh
zig cc -target x86-windows-gnu -shared -O2 -s -o VCBudget.asi vcbudget.c
```

The 32-bit package ships `plugins/VCBudget.asi` at `930a27933fb8450b3d4e2ca58fce496bcdd67144b0b44f2b940985ae00db0896` (21504 bytes), built from `vcbudget.c` in this folder.
