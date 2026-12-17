# VCBudget 3

32-bit edition only. GTA IV's own limit on texture memory is too low for this city. The 64-bit edition raises it from
VCRender; here the graphics driver shares the game's 32-bit address space, so `VCBudget.asi` measures that space and moves
the extra in 64 MiB steps. It redirects 13 calls to one engine routine and changes nothing else. If another plugin,
such as VCRender, already owns those calls, it leaves them alone.

| Free address space | What it does |
|---|---|
| 1,100 MiB or more, largest gap 400 | adds a step after five good samples, up to 512 MiB |
| between | holds |
| under 700 MiB, or gap under 250 | gives one step back per sample |
| under 450 MiB, or gap under 128 | gives everything back |

It starts at +256 MiB. All limits are in `VCBudget.ini`. The decisions are in `budget_policy.h`, which has no Windows calls.

## Version 3 (release build 2026.12.16): two more kinds of help

The 32-bit edition has no separate 64-bit program, so DXVK and the graphics driver use the game's own 4 GiB. In
the 2026-12-14 play test free space fell to 491 MiB while a district loaded, and the extra texture memory went to 0.
Version 3 spends less of that space and keeps a large piece of it whole:

- **DXVK settings.** Before DXVK starts, the plugin adds to DXVK's `DXVK_CONFIG` variable
  ([DXVK README](https://github.com/doitsujin/dxvk#configuration)):
  `dxvk.numCompilerThreads` (a third of the processor threads, 2 to 4, instead of all of them) and
  `dxvk.enableGraphicsPipelineLibrary = True` (no second, optimised copy of each pipeline compiled in the
  background). Option meanings: [dxvk.conf](https://github.com/doitsujin/dxvk/blob/master/dxvk.conf). A key the
  player already set in `DXVK_CONFIG` is kept. The bundled DXVK 3.2.1 logs both as its effective configuration
  when they are set this way (checked under Wine with `DXVK_LOG_LEVEL=info`).
- **Address-space reserve.** At start it reserves one block (`ReserveMiB`, 256) from the top of the space. Nothing is
  committed, so it uses no memory, but small allocations cannot split it. When free space or the largest gap falls
  under `LowAddressMiB`/`LowGapMiB`, the block is released, so the game and the driver get one large unbroken gap
  just then. It is taken again only when free space is at least `GrowAddressMiB` plus its size, at most three times.
  The decisions are in `guard_policy.h`.

`[Memory]` and `[DXVK]` in `VCBudget.ini` turn each part off. VCBudget does nothing if VCRender (the 64-bit edition)
is enabled.

Free space is what `VirtualQuery` calls free, less what Linux has mapped there. Wine does not see the host graphics
driver's mappings, and Wine 11 holds its free space as no-access reservations, so neither view is enough alone.

Build with Zig 0.15.2, from this folder:

```sh
zig cc -target x86-windows-gnu -shared -O2 -s -o VCBudget.asi vcbudget.c ../vccore/vc_image.c
```

The linker writes the time in two places. With both set to 0, two builds are identical:
`bd104e86a90deddd9883dab58db8e953d084327b4e2b8b02c75001218e6e7cfb`, 30,208 bytes (version 3; version 2 was
`852de66f…`, 27,648 bytes).

Tests: `tests/policy_test.c` (budget and reserve decisions) is a normal program (build with `-UNDEBUG`). `tests/plugin_test.c` runs the plugin code
against a stand-in for the engine routine; build it with `-DVC_IMAGE_TESTING` and `../../vccore/vc_image.c`, set the
large-address-aware flag, and start it under Wine with `tests/run.py`.
