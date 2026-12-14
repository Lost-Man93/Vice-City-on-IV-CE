# VCRender

Runs the game's Direct3D 9 rendering in a separate 64-bit process, so the graphics driver does not use the game's 32-bit
address space. `VCRender.asi` is the 32-bit client inside the game; `VCRenderHost.exe` is the 64-bit host with DXVK. The
host also runs the upscaler and frame generation.

| Folder | |
|---|---|
| `src/client` | The Direct3D 9 objects the game sees, the window, the texture budget, the resource pool and the graphics menu rows |
| `src/server` | The host |
| `src/upscale` | The host's side of the upscaler |
| `src/shared` | The protocol between the two |
| `tests` | Fixtures; see [tests/REVIEW-TESTS.md](tests/REVIEW-TESTS.md) |

## Build

Python 3 and [Zig 0.15.2](https://ziglang.org/download/0.15.2/zig-x86_64-linux-0.15.2.tar.xz) (SHA256
`02aa270f183da276e5b5920b1dac44a63f1a49e55050ebde3aecc9eb82f93239`). Nothing else.

```sh
python3 build.py --zig /path/to/zig-0.15.2/zig --output ../../../build/vcrender --check-release --tests
```

| File | Bytes | SHA256 |
|---|---:|---|
| VCRender.asi | 452608 | `3c162580d2dba8197e1deeda2a20a17d68c473bff3d54d25f7f6c7539e711607` |
| VCRenderHost.exe | 411136 | `630bbb5867da72c710ccf6469b857f0ce60d5ec01907a9acc5787ae370231df6` |

`--check-release` fails if a file differs from these. `--tests` also builds two programs that run in Wine or Windows:
`physpool_test.exe` and `streamdiag_test.exe`, each with `VCRender.asi results.txt` as arguments.

## Runtime dependency set

Use the matching files together: `plugins/VCRender.asi`, `plugins/VCRender.ini`, `plugins/global.ini`, `plugins/VCRender/{VCRenderHost.exe,d3d9.dll,dxgi.dll,dxvk.conf,dlssiv-client.dll,dlssiv-helper-bridge.exe}`, and `plugins/VCRender/DLSSIV/` for the vendor libraries (`nvngx_dlss.dll`, `libxess.dll`, the FidelityFX loader and upscaler, `dlssiv-fg.dll`) and their licenses. There is no `DLSSIV` folder beside the game. The host DLLs are unmodified DXVK **v3.1.1-97-ga78a467cadb22be-pcos** from Proton-CachyOS **cachyos-11.0-20261015-slr**; `LICENSE-DXVK.txt` records their provenance. This source export does not build or redistribute those vendor binaries.

The paired client/helper source and its separate build requirements are in [`../paired-dlssiv`](../paired-dlssiv/README.md). The release also supplies the `DLSSIV` vendor runtime directory. DXVK, AMD/NVIDIA/Intel runtime DLLs and the game executable are dependencies, not outputs of this renderer build. Do not replace only one member of a client/host pair; a mixed pair is refused.

The public settings are `config/game/plugins/VCRender.ini`, `global.ini` and `VCRender/dxvk.conf` in this source.

## Notices and scope

The Vulkan headers are vendored at **Khronos Vulkan-Headers vulkan-sdk-1.4.357.0**, retaining their MIT/Apache notices in `src/third_party/vulkan`. The upscaler service retains DLSS-IV's Apache-2.0 notice and the MIT DLSS5-Feeder/derived protocol notices under `src/upscale`. Those notices are independent of the project's own renderer code; no blanket licence over unrelated third-party work is implied.
