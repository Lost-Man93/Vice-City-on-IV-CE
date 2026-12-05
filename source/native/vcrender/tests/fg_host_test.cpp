// Frame generation in the 64-bit host (VCRender, 2026-12-05), isolated, 32-bit like the game:
// VCRender.asi -> host -> DXVK x64 -> dlssiv-helper-bridge.exe -> FSR 3.1 frame generation (dlssiv-fg.dll).
// Layout: phase3_test's (fg_host_test.exe, VCRender.asi, VCRender\ with the host, DXVK x64, dxvk.conf and the helper,
// DLSSIV\ with the FidelityFX DLLs and dlssiv-fg.dll) plus DLSS-IV.cfg beside the exe (fg=1, or fg=0 for "off" and
// "switchon").
//  1. After the first upscale the relay tells the game side that the renderer runs frame generation itself:
//     FEED_CAP_FG_RENDERER set, FEED_CAP_FG clear, so DLSS-IV's game side asks nothing and writes no warning. Since the
//     settings menu's switch (2026-12-05) the helper is always started ready for it, so this holds with fg=0 too.
//  2. A 1920x1200 A8R8G8B8 back buffer, as the game has. Every frame: a 1280x800 -> 1920x1200 upscale, then the picture (a colour ramp with a
//     moving white square) and a Present, as the game's loop does:
//     a. 150 frames at about 80 fps: above the ceiling (three fifths of the refresh), so no pairs are made;
//     b. 600 frames at about 30 fps: pairs are made, generated frames are read back and published; frame 400 is a cut,
//        whose pair is withheld;
//     c. the service shut down and the device Reset, as the game side does around a Reset; 200 more frames at 30 fps:
//        frame generation is built again on the new service.
//     "kill" instead: after 300 frames of b the helper is terminated in the middle of the pairs and 60 more frames are
//     sent; none may take more than 5 s (the watchdog releases the GPU's waits on the helper). Shutdown and release may
//     then report the quarantine, which is the expected outcome.
//     "switch" (fg=1) instead, the settings menu's switch as VCB_FgSwitch sends it: b is 200 frames, switched off, 200
//     frames, switched on, 200 frames with a cut; then switched off before c, which must build nothing on the new service;
//     then switched on, and 200 more frames must build it again there. Every switch must be answered LIVE.
//     "switchon" (fg=0) instead: b is 200 frames with nothing made, then switched on and 400 frames with a cut must make
//     pairs; c must make them again after the Reset (the switch, not DLSS-IV.cfg, holds across the service restart).
//  What the host and the presenter did is judged from their logs by the runner (run_fg_host_test.py in the work folder).
// usage: fg_host_test.exe [results.txt [on|off|kill|switch|switchon [period-ms]]]   (period: b's and c's frame time, 33.3 by default)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <d3d9.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "../src/upscale/vc_upscale_wire.h"

static FILE* out;
static int failures;
static bool Check(bool ok, const char* what, long long detail = 0) {
  std::fprintf(out, "RESULT %s %s (%lld)\n", ok ? "PASS" : "FAIL", what, detail); std::fflush(out);
  if (!ok) ++failures; return ok;
}
static bool Fill(IDirect3DDevice9* d, IDirect3DTexture9* t, D3DCOLOR color) {
  IDirect3DSurface9 *old = nullptr, *target = nullptr;
  d->GetRenderTarget(0, &old); t->GetSurfaceLevel(0, &target);
  const bool ok = target && SUCCEEDED(d->SetRenderTarget(0, target)) && SUCCEEDED(d->Clear(0, nullptr, D3DCLEAR_TARGET, color, 1.0f, 0));
  if (old) { d->SetRenderTarget(0, old); old->Release(); }
  if (target) target->Release(); return ok;
}
static bool Texture(IDirect3DDevice9* d, UINT w, UINT h, D3DFORMAT f, IDirect3DTexture9** t) {
  return SUCCEEDED(d->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, t, nullptr)) && *t;
}
static bool Utf8(const wchar_t* w, char* o, int cap) { return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, o, cap, nullptr, nullptr) > 0; }
using UpscaleFn = HRESULT (WINAPI*)(const VCBConfig*, const VCBInput*, VCBResult*);
using DeviceFn = HRESULT (WINAPI*)(void*, VCBResult*);
using FgQueryFn = HRESULT (WINAPI*)(uint64_t*, uint32_t*, uint32_t*, uint64_t*);
using FgSwitchFn = HRESULT (WINAPI*)(uint32_t, uint32_t*);
static const uint64_t kCapFg = 1024ull, kCapFgRenderer = 1ull << 32;   // feed_ipc.h: FEED_CAP_FG, FEED_CAP_FG_RENDERER

struct Set { IDirect3DTexture9 *scene = nullptr, *home = nullptr, *depth = nullptr, *mv = nullptr; };
static bool Make(IDirect3DDevice9* d, Set& s) {
  const bool ok = Texture(d, 1280, 800, D3DFMT_A16B16G16R16F, &s.scene) && Texture(d, 1920, 1200, D3DFMT_A16B16G16R16F, &s.home) &&
                  Texture(d, 1280, 800, D3DFMT_R32F, &s.depth) && Texture(d, 1280, 800, D3DFMT_G16R16F, &s.mv);
  if (ok) { Fill(d, s.depth, D3DCOLOR_ARGB(255, 128, 128, 128)); Fill(d, s.mv, 0); }
  return ok;
}
static void Free(Set& s) { IDirect3DTexture9** all[4] = { &s.scene, &s.home, &s.depth, &s.mv }; for (auto t : all) if (*t) { (*t)->Release(); *t = nullptr; } }

struct Loop {
  IDirect3DDevice9* d; UpscaleFn up; FgQueryFn fgQuery; const VCBConfig* c; Set* s;
  uint64_t seq = 0; unsigned n = 0; int upscaled = 0, presented = 0; double worstMs = 0;
};
// count frames at periodMs each; cutAt (an index into this run, or -1) is a camera cut; ask: the relay after the first
static void Run(Loop& L, unsigned count, double periodMs, int cutAt, bool ask, bool expectOff) {
  LARGE_INTEGER qf, next, now, t0, t1; QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&next);
  for (unsigned i = 0; i < count; ++i, ++L.n) {
    QueryPerformanceCounter(&t0);
    const unsigned ramp = (L.n * 2) & 255;
    Fill(L.d, L.s->scene, D3DCOLOR_ARGB(255, ramp, 64, 255 - ramp));
    VCBInput in = {}; in.size = sizeof(in); in.version = VCB_ABI_VERSION;
    in.device = L.d; in.scene = L.s->scene; in.home = L.s->home; in.depth = L.s->depth; in.mv = L.s->mv;
    in.frame.sequence = ++L.seq; in.frame.render_width = 1280; in.frame.render_height = 800; in.frame.output_width = 1920; in.frame.output_height = 1200;
    in.frame.flags = VCB_FRAME_VALID | VCB_FRAME_GUIDES_VALID | (i == 0 || (int) i == cutAt ? VCB_FRAME_RESET : VCB_FRAME_PREVIOUS_VALID);
    in.frame.camera_near = 0.1f; in.frame.fov_y_rad = 1.0f; in.frame.frame_time_ms = (float) periodMs; in.frame.mv_scale_x = 1.0f; in.frame.mv_scale_y = 1.0f;
    VCBResult r = {}; r.size = sizeof(r); r.version = VCB_ABI_VERSION;
    if (SUCCEEDED(L.up(L.c, &in, &r)) && SUCCEEDED((HRESULT) r.hr)) L.upscaled++;
    if (ask && i == 0) {
      uint64_t caps = 0, helper = 0; uint32_t fast = 0, type = 0;
      const HRESULT qh = L.fgQuery(&caps, &fast, &type, &helper);
      std::fprintf(out, "INFO relay caps 0x%llx fast %u helper %llu\n", (unsigned long long) caps, fast, (unsigned long long) helper);
      Check(SUCCEEDED(qh) && (caps & kCapFgRenderer) && !(caps & kCapFg) && !helper,
            expectOff ? "fg=0: the relay still says the renderer holds frame generation (renderer flag, no FEED_CAP_FG, no helper handle)"
                      : "the relay says the renderer runs frame generation (renderer flag, no FEED_CAP_FG, no helper handle)", (long long) caps);
    }
    // the picture: the scene's colour ramp over the whole frame and a white square moving 16 pixels a frame
    L.d->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(ramp, 64, 255 - ramp), 1.0f, 0);
    const LONG x = (LONG) ((L.n * 16) % 1600);
    D3DRECT sq = { x, 100, x + 200, 300 };
    L.d->Clear(1, &sq, D3DCLEAR_TARGET, D3DCOLOR_XRGB(255, 255, 255), 1.0f, 0);
    if (SUCCEEDED(L.d->Present(nullptr, nullptr, nullptr, nullptr))) L.presented++;
    MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    QueryPerformanceCounter(&t1);
    const double ms = (double) (t1.QuadPart - t0.QuadPart) * 1000.0 / (double) qf.QuadPart;
    if (ms > L.worstMs) L.worstMs = ms;
    next.QuadPart += (LONGLONG) (periodMs * (double) qf.QuadPart / 1000.0);
    for (;;) {
      QueryPerformanceCounter(&now);
      if (now.QuadPart >= next.QuadPart) break;
      const double left = (double) (next.QuadPart - now.QuadPart) * 1000.0 / (double) qf.QuadPart;
      Sleep(left > 2.0 ? (DWORD) (left - 1.0) : 0);
    }
    if (now.QuadPart - next.QuadPart > qf.QuadPart / 5) next = now;   // a long stall does not make the next frames rush
  }
}
static int KillHelper() {   // this fixture's prefix runs nothing else of the kind
  int killed = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  PROCESSENTRY32W e = {}; e.dwSize = sizeof e;
  for (BOOL more = snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e)) {
    if (_wcsicmp(e.szExeFile, L"dlssiv-helper-bridge.exe") != 0) continue;
    HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, e.th32ProcessID);
    if (p && TerminateProcess(p, 9) && WaitForSingleObject(p, 5000) == WAIT_OBJECT_0) killed++;
    if (p) CloseHandle(p);
  }
  if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
  return killed;
}
static void Switch(FgSwitchFn fn, bool on, const char* when) {   // as the settings menu's row sends it
  uint32_t status = 0; const HRESULT hr = fn(on ? 1u : 0u, &status);
  std::fprintf(out, "INFO switched %s %s: hr %08lx, status %u\n", on ? "on" : "off", when, (unsigned long) hr, status);
  Check(SUCCEEDED(hr) && status == 1, on ? "switched on: the renderer answers LIVE (it starts in this session)"
                                         : "switched off: the renderer answers LIVE (it stops at once)", status);
}
static void Pump(int seconds) { for (int i = 0; i < seconds; ++i) { MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); Sleep(1000); } }

int main(int argc, char** argv) {
  wchar_t dir[MAX_PATH], path[MAX_PATH];
  GetModuleFileNameW(nullptr, dir, MAX_PATH); *wcsrchr(dir, L'\\') = 0;
  out = fopen(argc > 1 ? argv[1] : "fg-host-results.txt", "w");
  if (!out) return 3;
  const bool expectOff = argc > 2 && !std::strcmp(argv[2], "off");
  const bool kill = argc > 2 && !std::strcmp(argv[2], "kill");
  const bool switching = argc > 2 && !std::strcmp(argv[2], "switch");
  const bool switchOn = argc > 2 && !std::strcmp(argv[2], "switchon");
  const double slowMs = argc > 3 && std::atof(argv[3]) >= 5.0 ? std::atof(argv[3]) : 33.3;
  std::fprintf(out, "INFO frames of b and c every %.1f ms (%.1f fps)\n", slowMs, 1000.0 / slowMs);
  swprintf(path, MAX_PATH, L"%ls\\VCRender.asi", dir);
  HMODULE vcr = LoadLibraryW(path);
  auto init = vcr ? (void (__cdecl*)()) GetProcAddress(vcr, "VCR_InitStandalone") : nullptr;
  if (!Check(init != nullptr, "VCRender.asi loaded")) return 1;
  init();
  auto up = (UpscaleFn) GetProcAddress(vcr, "VCB_UpscaleFrame");
  auto shutdown = (DeviceFn) GetProcAddress(vcr, "VCB_UpscaleShutdown");
  auto fgQuery = (FgQueryFn) GetProcAddress(vcr, "VCB_FgQuery");
  auto fgSwitch = (FgSwitchFn) GetProcAddress(vcr, "VCB_FgSwitch");
  if (!Check(up && shutdown && fgQuery && fgSwitch, "VCB upscale, relay and switch exports")) return 1;
  auto create = (IDirect3D9* (WINAPI*)(UINT)) GetProcAddress(vcr, "Direct3DCreate9");
  IDirect3D9* d3d = create(D3D_SDK_VERSION);
  if (!Check(d3d != nullptr, "Direct3DCreate9 through VCRender")) return 1;
  WNDCLASSW wc = {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"VCRFgHost";
  RegisterClassW(&wc);
  HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"VCRender frame generation isolated test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             40, 40, 976, 639, nullptr, nullptr, wc.hInstance, nullptr);
  D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.hDeviceWindow = wnd;
  pp.BackBufferWidth = 1920; pp.BackBufferHeight = 1200; pp.BackBufferFormat = D3DFMT_A8R8G8B8;   // the game's (format 21)
  pp.BackBufferCount = 1; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  IDirect3DDevice9* d = nullptr;
  HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &d);
  if (!Check(SUCCEEDED(hr) && d, "CreateDevice through VCRender (1920x1200 back buffer)", hr)) return 1;

  VCBConfig c = {}; c.size = sizeof(c); c.version = VCB_ABI_VERSION; c.backend = 1; c.fsr_version = 3; c.preset = 11;
  c.timeout_ms = 30000; c.depth_inverted = 1; c.flags_override = -1;
  swprintf(path, MAX_PATH, L"%ls\\VCRender\\dlssiv-helper-bridge.exe", dir); Utf8(path, c.helper_path, sizeof c.helper_path);
  swprintf(path, MAX_PATH, L"%ls\\DLSSIV", dir); Utf8(path, c.vendor_dir, sizeof c.vendor_dir);
  Set s;
  if (!Check(Make(d, s), "game-size textures")) return 1;
  Loop L{ d, up, fgQuery, &c, &s };
  Run(L, 150, 12.5, -1, true, expectOff || switchOn);         // a: above the ceiling
  if (switching || switchOn) {
    if (switching) {
      Run(L, 200, slowMs, -1, false, false);                    // b1: pairs
      Switch(fgSwitch, false, "after 200 frames of b");
      Run(L, 200, slowMs, -1, false, false);                    // b2: none
      Switch(fgSwitch, true, "after 400 frames of b");
      Run(L, 200, slowMs, 100, false, false);                   // b3: pairs again, one cut
    } else {
      Run(L, 200, slowMs, -1, false, false);                    // b1: fg=0, nothing made
      Switch(fgSwitch, true, "after 200 frames of b");
      Run(L, 400, slowMs, 200, false, false);                   // b2: pairs, one cut
    }
    Check(L.upscaled == 750 && L.presented == 750, "a and b: every frame upscaled and presented", L.upscaled);
    Pump(11);
    if (switching) Switch(fgSwitch, false, "before the Reset");
    Free(s);
    VCBResult sd = {}; sd.size = sizeof(sd); sd.version = VCB_ABI_VERSION;
    hr = shutdown(d, &sd);
    Check(SUCCEEDED(hr) && (sd.flags & VCB_RESULT_SHUTDOWN), "service shut down before Reset", hr);
    hr = d->Reset(&pp);
    Check(SUCCEEDED(hr), "device Reset", hr);
    Check(Make(d, s), "textures recreated after Reset");
    Run(L, 200, slowMs, -1, false, false);                      // c: switch: nothing on the new service; switchon: pairs
    unsigned total = 950;
    if (switching) {
      Pump(2);
      Switch(fgSwitch, true, "after 200 frames of c");
      Run(L, 200, slowMs, -1, false, false);                    // d: built again on the new service
      total = 1150;
    }
    Check(L.upscaled == (int) total && L.presented == (int) total, "every frame upscaled and presented after the Reset", L.upscaled);
    Pump(11);
    Free(s);
    sd = {}; sd.size = sizeof(sd); sd.version = VCB_ABI_VERSION;
    hr = shutdown(d, &sd);
    Check(SUCCEEDED(hr) && (sd.flags & VCB_RESULT_SHUTDOWN), "service shutdown", hr);
    ULONG left = d->Release();
    Check(left == 0, "device released", (long long) left);
    left = d3d->Release();
    Check(left == 0, "IDirect3D9 released", (long long) left);
  } else if (!kill) {
    Run(L, 600, slowMs, 400, false, expectOff);                 // b: pairs, one cut
    Check(L.upscaled == 750 && L.presented == 750, "a and b: every frame upscaled and presented", L.upscaled);
    Pump(11);                                                 // the presenter's ten-second line, with the generated frames in it
    Free(s);
    VCBResult sd = {}; sd.size = sizeof(sd); sd.version = VCB_ABI_VERSION;
    hr = shutdown(d, &sd);
    Check(SUCCEEDED(hr) && (sd.flags & VCB_RESULT_SHUTDOWN), "service shut down before Reset (frame generation's targets released)", hr);
    hr = d->Reset(&pp);
    Check(SUCCEEDED(hr), "device Reset", hr);
    Check(Make(d, s), "textures recreated after Reset");
    Run(L, 200, slowMs, -1, false, expectOff);                  // c: built again on the new service
    Check(L.upscaled == 950 && L.presented == 950, "c: every frame upscaled and presented after the Reset", L.upscaled);
    Pump(11);
    Free(s);
    sd = {}; sd.size = sizeof(sd); sd.version = VCB_ABI_VERSION;
    hr = shutdown(d, &sd);
    Check(SUCCEEDED(hr) && (sd.flags & VCB_RESULT_SHUTDOWN), "service shutdown (frame generation's set and fences freed with it)", hr);
    ULONG left = d->Release();
    Check(left == 0, "device released", (long long) left);
    left = d3d->Release();
    Check(left == 0, "IDirect3D9 released", (long long) left);
  } else {
    Run(L, 300, 33.3, -1, false, false);
    Check(L.upscaled == 450 && L.presented == 450, "before the kill: every frame upscaled and presented", L.upscaled);
    const int killed = KillHelper();
    Check(killed == 1, "the helper terminated in the middle of the pairs", killed);
    L.worstMs = 0;
    Run(L, 60, 33.3, -1, false, false);
    std::fprintf(out, "INFO after the kill: %d of 510 frames upscaled, worst frame %.0f ms\n", L.upscaled, L.worstMs);
    Check(L.presented == 510, "after the kill: every frame still presented", L.presented);
    Check(L.worstMs < 5000.0, "after the kill: no frame waited 5 s or more (the GPU's waits on the helper were released)", (long long) L.worstMs);
    Pump(2);
    Free(s);
    VCBResult sd = {}; sd.size = sizeof(sd); sd.version = VCB_ABI_VERSION;
    hr = shutdown(d, &sd);
    std::fprintf(out, "INFO shutdown after the kill: hr %08lx flags %u (a quarantine is the expected answer)\n", (unsigned long) hr, sd.flags);
    const ULONG left = d->Release();
    std::fprintf(out, "INFO device release after the kill left %lu references\n", left);
    d3d->Release();
  }
  DestroyWindow(wnd);
  std::fprintf(out, "SUMMARY %s (%d failed)\n", failures ? "FAIL" : "PASS", failures);
  std::fclose(out);
  return failures ? 2 : 0;
}
