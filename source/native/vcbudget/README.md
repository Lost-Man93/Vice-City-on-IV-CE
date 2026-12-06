# VCBudget

32-bit edition only. `VCBudget.asi` runs inside the game process and adds 256 MiB to GTA IV's texture budget, because that edition does not load VCRender. It turns the extra off if unmapped space drops under 600 MiB or the largest free gap drops under 200 MiB, and turns it back on after that recovers. Those limits are `VCBudget.ini` beside the plugin.

If `plugins/VCRender.asi` is present and `[VCRender] Enabled` is not 0, this plugin leaves the engine calls alone.

The 64-bit edition does not ship `VCBudget.asi` or `VCBudget.ini`.

Build with Zig 0.15.2:

```sh
zig cc -target x86-windows-gnu -shared -O2 -s -o VCBudget.asi vcbudget.c ../vccore/vc_image.c
```

The link writes the clock into the COFF timestamp and again in `.buildid`. Set both to 0 afterwards, which is what `tools/build_native.py` does for VCCore, and the file no longer depends on the clock. Two builds then match.

It finds `GTAIV.exe` through `../vccore/vc_image.c`, the same check VCCore uses, so it works wherever Windows loads the game (see that file). Until 2026-12-06 it required the game at `0x00400000`, which only Wine and Proton give, and so it did nothing on Windows.

These sources build `ab853883d8f19524b38d11d615f1a85191f572eea8711a396dd773f0271ee325` (26624 bytes, 2026-12-06, timestamps cleared; repeat build identical). That build also keeps the maps buffer when `realloc` fails, and then uses VirtualQuery. The December 5 32-bit package ships the earlier `930a27933fb8450b3d4e2ca58fce496bcdd67144b0b44f2b940985ae00db0896` (21504 bytes), which accepts only `0x00400000`; its source is `local/aslr-2026-12-06/before/src/native/vcbudget/vcbudget.c`. The any-base build before this allocation fix was `257036aa45daba141e9ec4e91b1f62fe78f1760318ef5dfcac1844089435d047`.
