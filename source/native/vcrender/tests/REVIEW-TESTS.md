# Renderer review fixtures through 269

These retained source fixtures cover actual D3D9/DXVK resources and isolated
Windows presentation. Compile for x86-windows-gnu with Zig 0.15.2; add
`-I ../src/third_party/vulkan` for quarantine/capture and link `-luser32 -lgdi32
-luuid` as required. Run on a suitable Windows system or isolated Wine/Proton
prefix with real DXVK/Vulkan presentation and the matching complete runtime
dependency set. No test should use a personal game prefix. The public source
export contains no compiled test or vendor runtime DLLs.

- startup_handoff.cpp: native CE-style activation-loss minimize and bounded
  handoff, including ineligible, one-shot and already-presented controls. Its
  optional external-foreground case retains two known Gamescope selection
  differences and is not part of the 38 passing primary assertions.
- borderless_regression.cpp: minimize, activation and z-order behavior.
- retained_swapchain.cpp: retained implicit interface over Reset.
- retained_backbuffer.cpp / reset_surface.cpp / ex_surface.cpp: ordinary/Ex
  surface ownership, Reset rejection/persistence and balanced device references.
- mapping_retry.cpp: exactly one in-memory IAT mapping failure, then recovery.
- quarantine.cpp: FAST/BRIDGE helper death after retired work, truthful shutdown
  failure, rejected Reset and bounded client release. It terminates only the
  fixture's exact helper descendant. It does not certify arbitrary GPU-hang recovery.
- capture_slot.cpp: includes the actual presenter and pauses a shared read with
  a guarded page to verify pinning against two forced host slot selections.
  Since protocol 5 (2026-12-05) a generated frame waits in slot 1 and must be
  spared too; the old rule fails the test.
- fg_host_test.cpp (2026-12-05): frame generation run by the host. Same layout
  as phase3_test plus DLSS-IV.cfg; modes on, off, kill, switch and switchon, and
  an optional frame time. switch and switchon call VCB_FgSwitch the way the
  Settings > Graphics > Frame Generation row does. It checks the relay's
  FEED_CAP_FG_RENDERER answer and drives game-size upscales and Presents. The
  host, helper and presenter logs are judged by
  local/fg-host-2026-12-05/run_fg_host_test.py in the maintained project.
- fg_cfg_test.cpp (2026-12-05): the menu row's read and rewrite of the fg line
  in DLSS-IV.cfg. It runs on the host; it does not start the game or Proton.
- up_cfg_test.cpp (2026-12-05): the Upscaling row's read and rewrite of
  [Upscaler] Enabled in VCRender.ini. It runs on the host. When the live ini is
  present it also checks that rewriting that file to off and back leaves
  [VCRender] Enabled untouched.
- upscale_off_test.cpp (2026-12-05): [Upscaler] Enabled=0, then the 64-bit host
  presents 1920x1200 with no dlssiv-client.dll and no helper. Judged by
  local/fg-host-2026-12-05/run_fg_host_test.py --noupscale.

The ordinary D3D9 fixtures accept a DLL path and a result path; see each main
function for additional arguments. quarantine follows phase3_test's package
layout and mode selection. The capture fixture accepts an optional result path.
Retained installed269 results are reported separately in SOURCE-STATUS.md.
