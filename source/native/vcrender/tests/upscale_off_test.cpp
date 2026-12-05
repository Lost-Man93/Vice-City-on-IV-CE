// 64-bit VCRender with upscaling off (2026-12-05). The settings row saves [Upscaler] Enabled=0 and the next launch
// runs companionStart, which then does not load dlssiv-client.dll. The 64-bit host is started on its own and still
// presents. This fixture writes nothing: the runner places VCRender.ini (Enabled=0) beside VCRender.asi first.
// No VCB_UpscaleFrame call, so the helper is never started. usage: upscale_off_test.exe [results.txt]
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <d3d9.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include "../src/shared/vcr_maps.h"

static FILE* out;
static int failures;
static bool Check(bool ok, const char* what, long long detail = 0) {
  std::fprintf(out, "RESULT %s %s (%lld)\n", ok ? "PASS" : "FAIL", what, detail); std::fflush(out);
  if (!ok) ++failures; return ok;
}
static int CountHelper() {
  int n = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  PROCESSENTRY32W e = {}; e.dwSize = sizeof e;
  for (BOOL more = snap != INVALID_HANDLE_VALUE && Process32FirstW(snap, &e); more; more = Process32NextW(snap, &e))
    if (_wcsicmp(e.szExeFile, L"dlssiv-helper-bridge.exe") == 0) n++;
  if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
  return n;
}
static bool LogHas(const wchar_t* path, const char* needle) {
  FILE* f = _wfopen(path, L"rb");
  if (!f) return false;
  std::string text;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
  std::fclose(f);
  return text.find(needle) != std::string::npos;
}

int main(int argc, char** argv) {
  wchar_t dir[MAX_PATH], path[MAX_PATH];
  GetModuleFileNameW(nullptr, dir, MAX_PATH); *wcsrchr(dir, L'\\') = 0;
  out = fopen(argc > 1 ? argv[1] : "upscale-off-results.txt", "w");
  if (!out) return 3;
  const int helpersBefore = CountHelper();
  Check(helpersBefore == 0, "no upscaler helper is already running in this prefix", helpersBefore);
  swprintf(path, MAX_PATH, L"%ls\\VCRender.asi", dir);
  HMODULE vcr = LoadLibraryW(path);
  auto init = vcr ? (void (__cdecl*)()) GetProcAddress(vcr, "VCR_InitStandalone") : nullptr;
  if (!Check(init != nullptr, "VCRender.asi loaded")) return 1;
  init();
  auto gate = (int (__cdecl*)()) GetProcAddress(vcr, "VCR_TestUpscaleOff");
  if (!Check(gate != nullptr, "VCR_TestUpscaleOff export")) return 1;
  const int loaded = gate();
  Check(loaded == 0, "[Upscaler] Enabled=0 does not load dlssiv-client.dll", loaded);
  Check(GetModuleHandleW(L"dlssiv-client.dll") == nullptr, "dlssiv-client.dll is not in this process");
  swprintf(path, MAX_PATH, L"%ls\\VCRender.log", dir);
  Check(LogHas(path, "[upscaler] off in VCRender.ini"), "the gate logged that the upscaler is off");
  Check(!LogHas(path, "paired DLSS-IV loaded"), "the gate did not log that the upscaler loaded");

  auto create = (IDirect3D9* (WINAPI*)(UINT)) GetProcAddress(vcr, "Direct3DCreate9");
  IDirect3D9* d3d = create ? create(D3D_SDK_VERSION) : nullptr;
  if (!Check(d3d != nullptr, "Direct3DCreate9 through VCRender")) return 1;
  WNDCLASSW wc = {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"VCRUpOff";
  RegisterClassW(&wc);
  HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"VCRender upscaling off", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             40, 40, 976, 639, nullptr, nullptr, wc.hInstance, nullptr);
  D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.hDeviceWindow = wnd;
  pp.BackBufferWidth = 1920; pp.BackBufferHeight = 1200; pp.BackBufferFormat = D3DFMT_A8R8G8B8;
  pp.BackBufferCount = 1; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
  pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8;
  IDirect3DDevice9* d = nullptr;
  HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &d);
  if (!Check(SUCCEEDED(hr) && d, "CreateDevice through VCRender (1920x1200 back buffer)", hr)) return 1;

  int presented = 0;
  for (int i = 0; i < 120; ++i) {
    const unsigned ramp = (unsigned) ((i * 2) & 255);
    d->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(ramp, 64, 255 - ramp), 1.0f, 0);
    if (SUCCEEDED(d->Present(nullptr, nullptr, nullptr, nullptr))) presented++;
    MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    Sleep(33);
  }
  Check(presented == 120, "every full-resolution Present succeeded", presented);
  for (int i = 0; i < 12; ++i) {
    MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    Sleep(1000);
  }
  Check(LogHas(path, "game Present to GDI"), "the presenter drew the host's picture");
  Check(CountHelper() == 0, "the upscaler helper was not started", CountHelper());

  bool vk = GetModuleHandleW(L"winevulkan.dll") || GetModuleHandleW(L"vulkan-1.dll");
  VcrMaps m; bool maps = vcrReadMaps(m);
  std::fprintf(out, "INFO Linux maps below 4 GiB: %s mapped %llu MiB, graphics %llu MiB (LLVM %llu, GPU buffers %llu)\n",
               maps ? "" : "(unavailable)", (unsigned long long) (m.mapped >> 20), (unsigned long long) (m.graphics >> 20),
               (unsigned long long) (m.llvm >> 20), (unsigned long long) (m.gpuBuffers >> 20));
  Check(!vk, "no Vulkan loader in this 32-bit process");
  Check(maps && m.graphics == 0, "no graphics driver or LLVM mapped in this process", (long long) (m.graphics >> 20));
  ULONG left = d->Release();
  Check(left == 0, "device released", (long long) left);
  left = d3d->Release();
  Check(left == 0, "IDirect3D9 released", (long long) left);
  DestroyWindow(wnd);
  std::fprintf(out, "SUMMARY %s (%d failed)\n", failures ? "FAIL" : "PASS", failures);
  std::fclose(out);
  return failures ? 2 : 0;
}
