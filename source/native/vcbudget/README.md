# VCBudget 2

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

Free space is what `VirtualQuery` calls free, less what Linux has mapped there. Wine does not see the host graphics
driver's mappings, and Wine 11 holds its free space as no-access reservations, so neither view is enough alone.

Build with Zig 0.15.2, from this folder:

```sh
zig cc -target x86-windows-gnu -shared -O2 -s -o VCBudget.asi vcbudget.c ../vccore/vc_image.c
```

The linker writes the time in two places. With both set to 0, two builds are identical:
`852de66fb3031915aaf191783ca33992259f6b1027d5761a1a0e7beae195d5ba`, 27,648 bytes.

Tests: `tests/policy_test.c` is a normal program (build with `-UNDEBUG`). `tests/plugin_test.c` runs the plugin code
against a stand-in for the engine routine; build it with `-DVC_IMAGE_TESTING` and `../../vccore/vc_image.c`, set the
large-address-aware flag, and start it under Wine with `tests/run.py`.
