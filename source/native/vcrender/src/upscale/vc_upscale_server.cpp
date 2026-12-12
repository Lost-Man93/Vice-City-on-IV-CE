// Native64 upscale: DXVK x64 -> shared images -> matched DLSS-IV x64 helper.
// Copyright 2026 Vice City project contributors. MIT.
// VCRender (2026-11-13): FAST mode. The two timeline semaphores are created here and opened by the helper as its fences
// (the "Linux sync path" of DLSS-IV's protocol, which this machine ran FAST in-process). Per frame: the copy-in submit
// signals in = n, the helper's queue waits in >= n, runs FSR and signals out = n, and the copy-out submit waits out >= n
// on the GPU. No CPU wait per frame; a ring of command buffers and a watchdog that releases a stuck GPU wait if the helper
// dies or hangs. The CPU-relayed BRIDGE mode stays as the fallback when the probe fails.
// Uses DLSS-IV's Apache-2.0 transport headers and the MIT Feeder protocol;
// retain their original notices when redistributing this source.
#include <windows.h>
#include <d3d9.h>
#include <psapi.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <mutex>
#include <stdlib.h>
#include <algorithm>
#include "vc_upscale_server.h"
#include "feed_vk.h"
#include "feed_ipc.h"
#include "feed_fg.h"
#include "dxvk_interop_min.h"

#ifndef VCB_HELPER_BUILD_ID
#define VCB_HELPER_BUILD_ID "60f29688-vcbridge1"
#endif

namespace {
constexpr unsigned kInputMask = (1u << FEED_COLOR) | (1u << FEED_DEPTH) | (1u << FEED_MV);
constexpr unsigned kOutputMask = 1u << FEED_OUTPUT;

struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
};
struct State {
  IDirect3DDevice9* device = nullptr; // held alive by interop's COM reference
  ID3D9VkInteropDevice* interop = nullptr;
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice vkDevice = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  FeedVk vk = {};
  PFN_vkGetInstanceProcAddr gipa = nullptr;
  PFN_vkQueueSubmit queueSubmit = nullptr;
  PFN_vkCreateCommandPool createPool = nullptr;
  PFN_vkDestroyCommandPool destroyPool = nullptr;
  PFN_vkAllocateCommandBuffers allocateBuffers = nullptr;
  PFN_vkBeginCommandBuffer begin = nullptr;
  PFN_vkEndCommandBuffer end = nullptr;
  PFN_vkResetCommandBuffer reset = nullptr;
  PFN_vkCmdClearColorImage clear = nullptr;
  PFN_vkGetPhysicalDeviceFormatProperties formatProperties = nullptr;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE;
  VkSemaphore retired = VK_NULL_HANDLE;
  uint64_t submitted = 0, sequence = 0, helperFrame = 0;
  VkImage shared[FEED_SLOTS] = {};
  VkDeviceMemory memory[FEED_SLOTS] = {};
  HANDLE imageHandles[FEED_SLOTS] = {};
  bool layoutInit = false, released[FEED_SLOTS] = {};
  HANDLE helper = nullptr, pipe = nullptr;
  bool poisoned = false;
  ULONGLONG deadline = 0;
  VCBConfig config = {};
  VCBFrame shape = {};
  VkFormat sceneFormat = VK_FORMAT_UNDEFINED, homeFormat = VK_FORMAT_UNDEFINED;
  VkFormat outputFormat = VK_FORMAT_UNDEFINED;
  int backend = -1;
  uint32_t detail = 0;
  uint64_t fgCaps = 0;
  uint32_t shareType = 0;
  // FAST mode (VCRender)
  static constexpr unsigned kRing = 4;
  VkSemaphore semIn = VK_NULL_HANDLE, semOut = VK_NULL_HANDLE;
  PFN_vkSignalSemaphore signal = nullptr;
  bool fast = false;
  VkCommandBuffer ring[kRing][2] = {};
  uint64_t ringValue[kRing] = {};
  volatile uint64_t lastFastN = 0;   // highest frame whose copy-out waits on semOut (read by the watchdog)
  volatile LONG unstuck = 0;
  // Frame generation in this process (VCRender, 2026-12-05): VCB_ServerFgPresent drives the helper's 'g', 'Q' and 'G' as
  // DLSS-IV's game side does on its own path (fg_xport.h), with this host's DXVK device in the game's place.
  struct Fg {
    bool wanted = false;               // the helper offers FEED_CAP_FG (it was started with --fg=1)
    bool tried = false, built = false, off = false;
    uint64_t epoch = 0;                // this state's number in the pair ids handed out (VCB_ServerFgAnswer)
    VkSemaphore in = VK_NULL_HANDLE, prep = VK_NULL_HANDLE, out = VK_NULL_HANDLE;   // fgIn, fgPrep, fgOut: made here
    VkImage img[3] = {}; VkDeviceMemory mem[3] = {}; HANDLE handle[3] = {};          // PRESENT, GEN, HUDLESS: the helper's
    bool released[3] = {};
    bool hudless = false;             // the set has HUDLESS; AMD keeps the real frame's pixel where it differs
    IDirect3DTexture9* srcTex = nullptr; IDirect3DTexture9* genTex = nullptr;      // the picture's copy; the generated frame
    IDirect3DSurface9* srcSurf = nullptr; IDirect3DSurface9* genSurf = nullptr;
    IDirect3DTexture9* hudTex = nullptr; IDirect3DSurface9* hudSurf = nullptr;     // the picture before the interface draw
    uint64_t hudN = 0;                 // the upscaled frame that copy belongs to
    UINT hudW = 0, hudH = 0; D3DFORMAT hudFmt = D3DFMT_UNKNOWN;
    unsigned hudFail = 0;
    bool hudSaid = false;
    UINT w = 0, h = 0; D3DFORMAT format = D3DFMT_UNKNOWN;
    VkCommandBuffer ring[kRing][2] = {}; uint64_t ringValue[kRing] = {}; uint64_t pairs = 0;
    uint64_t lastQ = 0, lastG = 0;     // the last pair given its 'Q' (the next copy-in waits for its prepare) and its 'G'
    volatile uint64_t outWait = 0;     // the fgOut value the last generated-frame copy waits for (the watchdog's)
    uint64_t frameN = 0, pairedN = 0;  // the upscaler's last evaluated frame; the last frame made a pair
    VCBFrame frame = {}; bool guides = false;
    bool gap = true, first = true;     // the next pair's reset reasons: frames went by with no pair; the first after 'g'
    // the rate rule (FgRate)
    LONGLONG lastPresent = 0; double ivl[15] = {}; unsigned nIvl = 0, iIvl = 0;
    bool engaged = false; int floorFps = 20, ceilFps = 36, refreshHz = 60, keyFps = 0; unsigned saidRate = 0, saidFail = 0;
    // counts: a line every 600 presents
    uint32_t cPresents = 0, cPairs = 0, cGen = 0, cNone = 0, cWithheld = 0, cBusy = 0, cRate = 0, cSwitch = 0, cHud = 0;
    uint64_t allGen = 0;               // generated frames this state made (pairs counts its pairs), for the switch's lines
  } fg;
  // timing
  uint64_t statFrames = 0; double statMs = 0, statMax = 0;
};
constexpr uint64_t kProbeN = 4;   // DLSS-IV's kIvtProbeN: frame numbers start above it
std::mutex serviceMutex;
State* active = nullptr;
// A wedged GPU may still read these resources. They remain pinned until process
// exit rather than being freed under GPU work. This is an explicit failure path.
std::vector<State*> quarantined;
// Frame generation's answers, for the host's copier thread (VCB_ServerFgAnswer): fgOut itself, and each pair's answer as
// read before the next pair's 'G' (after that, fgOut has moved past the pair's two values). A pair id carries its state's
// epoch above kFgPairBits, so a job of an older state is never answered from a newer one.
constexpr int kFgPairBits = 40;
constexpr int kFgFloorFps = 20;   // this path's floor when fg_min_fps is absent (the game runs 23 to 33 fps in the world here)
// The settings menu's switch (Settings > Graphics > Frame Generation, 2026-12-05): -1 until DLSS-IV.cfg's fg is read at the
// first helper start, then 0 or 1. The menu sets it at any time (VCB_ServerFgSwitch), also before the upscaler starts, and a
// later helper start (a Reset) keeps it. Under serviceMutex.
int fgSwitch = -1;
struct FgAnsReader { PFN_vkGetSemaphoreCounterValue get = nullptr; VkDevice dev = VK_NULL_HANDLE; VkSemaphore out = VK_NULL_HANDLE; uint64_t epoch = 0; };
struct FgAnsRow { uint64_t n = 0; int v = -1; };
SRWLOCK fgAnsLock = SRWLOCK_INIT;
FgAnsReader fgAns;
FgAnsRow fgAnsRows[16];
unsigned fgAnsNext = 0;
uint64_t fgEpochs = 0;

void (*gLog)(const char*) = nullptr;
void Trace(const char* message) {
  char line[512];
  _snprintf_s(line, sizeof(line), _TRUNCATE, "[VCB native64] %s\n", message);
  OutputDebugStringA(line);
  if (gLog) gLog(message);
}
// The watchdog: if the helper exits or stops answering while copy-outs wait on its out-semaphore, the GPU would wait
// forever (and DXVK's frame throttle with it). A CPU signal of the out-semaphore to the last frame lets the GPU go on.
SRWLOCK watchLock = SRWLOCK_INIT;
State* watched = nullptr;
bool watchStarted = false;
void Unstick(State& s, const char* why) {
  if (InterlockedExchange(&s.unstuck, 1)) return;
  uint64_t top = s.lastFastN, now = 0;
  if (s.semOut && s.vk.GetSemaphoreCounterValue) s.vk.GetSemaphoreCounterValue(s.vkDevice, s.semOut, &now);
  if (s.signal && s.semOut && top > now) {
    VkSemaphoreSignalInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO }; si.semaphore = s.semOut; si.value = top;
    s.signal(s.vkDevice, &si);
  }
  // Frame generation's two waits on the helper: a generated-frame copy waits on fgOut, the next copy-in on fgPrep. Each is
  // released to its top, fgOut with "no frame" (FEED_FG_OUT_NONE), which the copier reads as nothing to show.
  const uint64_t fgTop[2] = { s.fg.outWait ? s.fg.outWait + 1 : 0, s.fg.lastQ };
  const VkSemaphore fgSem[2] = { s.fg.out, s.fg.prep };
  for (int i = 0; i < 2; ++i) {
    uint64_t v = 0;
    if (!s.signal || !fgSem[i] || !fgTop[i] || !s.vk.GetSemaphoreCounterValue) continue;
    s.vk.GetSemaphoreCounterValue(s.vkDevice, fgSem[i], &v);
    if (fgTop[i] <= v) continue;
    VkSemaphoreSignalInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO }; si.semaphore = fgSem[i]; si.value = fgTop[i];
    s.signal(s.vkDevice, &si);
  }
  s.poisoned = true;
  char m[256]; _snprintf_s(m, sizeof m, _TRUNCATE, "FAST sync released by the watchdog (%s): out-semaphore %llu -> %llu; upscaling stops", why,
                           (unsigned long long) now, (unsigned long long) top);
  Trace(m);
}
DWORD WINAPI Watchdog(void*) {
  uint64_t seen = 0, fgSeen = 0; ULONGLONG since = GetTickCount64(), fgSince = since; State* last = nullptr;
  for (;;) {
    Sleep(250);
    AcquireSRWLockShared(&watchLock);
    State* s = watched;
    if (s && s->fast && !s->unstuck) {
      if (s != last) { last = s; seen = 0; since = GetTickCount64(); fgSeen = 0; fgSince = since; }
      uint64_t now = 0;
      if (s->vk.GetSemaphoreCounterValue) s->vk.GetSemaphoreCounterValue(s->vkDevice, s->semOut, &now);
      const bool behind = now < s->lastFastN;
      if (now != seen || !behind) { seen = now; since = GetTickCount64(); }
      const uint64_t fgWant = s->fg.outWait; uint64_t fgNow = 0;
      if (fgWant && s->fg.out && s->vk.GetSemaphoreCounterValue) s->vk.GetSemaphoreCounterValue(s->vkDevice, s->fg.out, &fgNow);
      const bool fgBehind = fgWant && fgNow < fgWant;
      if (fgNow != fgSeen || !fgBehind) { fgSeen = fgNow; fgSince = GetTickCount64(); }
      if (s->helper && WaitForSingleObject(s->helper, 0) == WAIT_OBJECT_0) Unstick(*s, "the helper exited");
      else if (behind && GetTickCount64() - since > 3000) Unstick(*s, "no FSR frame finished for 3 s");
      else if (fgBehind && GetTickCount64() - fgSince > 3000) Unstick(*s, "no generated frame finished for 3 s");
    }
    ReleaseSRWLockShared(&watchLock);
  }
  return 0;
}
HRESULT Fail(VCBResult& r, HRESULT hr, const char* message) {
  const uint64_t sequence = r.sequence;
  VCB_InitResult(r, hr, message); r.sequence = sequence; Trace(message); return hr;
}
bool Wide(const char* s, std::wstring& out) {
  if (!s || !*s) return false;
  const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
  if (n < 2 || n > 32000) return false;
  std::vector<wchar_t> b(n);
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, b.data(), n)) return false;
  out.assign(b.data());
  return (out.size() > 2 && out[1] == L':' && (out[2] == L'\\' || out[2] == L'/')) ||
         (out.size() > 2 && out[0] == L'\\' && out[1] == L'\\');
}
// Full Windows argv quoting, including trailing slashes and literal quotes.
std::wstring Quote(const std::wstring& s) {
  std::wstring r = L"\""; size_t slashes = 0;
  for (wchar_t c : s) {
    if (c == L'\\') { ++slashes; continue; }
    if (c == L'\"') r.append(slashes * 2 + 1, L'\\');
    else r.append(slashes, L'\\');
    r += c; slashes = 0;
  }
  r.append(slashes * 2, L'\\'); r += L'\"'; return r;
}
// Both directions are overlapped and bounded. On the exceptional cancellation
// path the request storage is retained if Windows has not acknowledged cancel,
// so the kernel can never write into a returned stack frame.
struct PipeRequest { OVERLAPPED ov = {}; std::vector<unsigned char> bytes; };
bool Transfer(HANDLE pipe, bool writing, void* data, DWORD length, DWORD timeout) {
  if (!pipe || !length || length > FEED_PIPE_BYTES) return false;
  PipeRequest* p = new PipeRequest;
  p->bytes.resize(length);
  if (writing) memcpy(p->bytes.data(), data, length);
  p->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!p->ov.hEvent) { delete p; return false; }
  const ULONGLONG deadline = GetTickCount64() + timeout;
  DWORD offset = 0; bool ok = true;
  while (offset < length) {
    ResetEvent(p->ov.hEvent);
    DWORD got = 0;
    BOOL immediate = writing
      ? WriteFile(pipe, p->bytes.data() + offset, length - offset, &got, &p->ov)
      : ReadFile(pipe, p->bytes.data() + offset, length - offset, &got, &p->ov);
    if (!immediate && GetLastError() == ERROR_IO_PENDING) {
      const ULONGLONG now = GetTickCount64();
      DWORD remaining = now < deadline ? (DWORD)(deadline - now) : 0;
      if (WaitForSingleObject(p->ov.hEvent, remaining) != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &p->ov);
        if (WaitForSingleObject(p->ov.hEvent, 2000) != WAIT_OBJECT_0) {
          // Intentional tiny leak: an outstanding kernel request owns p.
          Trace("pipe cancellation did not retire; request storage pinned");
          return false;
        }
        ok = false; break;
      }
      if (!GetOverlappedResult(pipe, &p->ov, &got, FALSE)) { ok = false; break; }
    } else if (!immediate) { ok = false; break; }
    if (!got) { ok = false; break; }
    offset += got;
  }
  if (ok && !writing) memcpy(data, p->bytes.data(), length);
  CloseHandle(p->ov.hEvent); delete p; return ok;
}
bool Send(State& s, const void* p, DWORD n, DWORD ms) {
  return Transfer(s.pipe, true, const_cast<void*>(p), n, ms);
}
bool Receive(State& s, void* p, DWORD n, DWORD ms) { return Transfer(s.pipe, false, p, n, ms); }

// DXVK's interop calls take no device lock, and VCRender's host also uses the device from its frame-copier thread
// (GetData flush, LockRect). Every interop call here runs inside the interop's LockDevice/UnlockDevice (VCRender, 2026-11-13:
// without it a TransitionTextureLayout raced the copier and crashed DXVK). Never nested; never held across a GPU wait.
struct DeviceLock {
  ID3D9VkInteropDevice* i = nullptr;
  explicit DeviceLock(IDirect3DDevice9* d) { if (d && SUCCEEDED(d->QueryInterface(__uuidof(ID3D9VkInteropDevice), (void**)&i)) && i) i->LockDevice(); else i = nullptr; }
  ~DeviceLock() { if (i) { i->UnlockDevice(); i->Release(); } }
  DeviceLock(const DeviceLock&) = delete; DeviceLock& operator=(const DeviceLock&) = delete;
};
bool GetImage(IDirect3DTexture9* texture, Image& i) {
  if (!texture) return false;
  ID3D9VkInteropTexture* it = nullptr;
  if (FAILED(texture->QueryInterface(__uuidof(ID3D9VkInteropTexture), (void**)&it)) || !it) return false;
  const HRESULT hr = it->GetVulkanImageInfo(&i.image, &i.layout, &i.info);
  it->Release();
  return SUCCEEDED(hr) && i.image && i.info.imageType == VK_IMAGE_TYPE_2D &&
    i.info.samples == VK_SAMPLE_COUNT_1_BIT && i.info.arrayLayers == 1;
}
DXGI_FORMAT ColorFormat(VkFormat f) {
  switch (f) {
  case VK_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
  case VK_FORMAT_B8G8R8A8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM;
  case VK_FORMAT_R16G16B16A16_SFLOAT: return DXGI_FORMAT_R16G16B16A16_FLOAT;
  case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return DXGI_FORMAT_R10G10B10A2_UNORM;
  case VK_FORMAT_B10G11R11_UFLOAT_PACK32: return DXGI_FORMAT_R11G11B10_FLOAT;
  default: return DXGI_FORMAT_UNKNOWN;
  }
}
DWORD Budget(const State& s) {
  const ULONGLONG now = GetTickCount64();
  return now < s.deadline ? (DWORD)(s.deadline - now) : 0;
}
bool Retired(State& s, DWORD ms) {
  return !s.submitted || FeedVkWaitTimeline(&s.vk, s.retired, s.submitted, ms);
}
// No queue/submission lock may be held on entry. A forced child termination or
// unfinished local work keeps all shared GPU objects alive in quarantine.
bool Destroy(State* s, bool bounded = false) {
  if (!s) return true;
  AcquireSRWLockExclusive(&watchLock); if (watched == s) watched = nullptr; ReleaseSRWLockExclusive(&watchLock);
  AcquireSRWLockExclusive(&fgAnsLock);
  if (s->fg.epoch && fgAns.epoch == s->fg.epoch) { fgAns = FgAnsReader(); for (FgAnsRow& r : fgAnsRows) r = FgAnsRow(); }
  ReleaseSRWLockExclusive(&fgAnsLock);
  if (s->fast && s->helper && WaitForSingleObject(s->helper, 0) == WAIT_OBJECT_0) Unstick(*s, "the helper exited before teardown");
  const DWORD drain = bounded ? (Budget(*s) < 2000 ? Budget(*s) : 2000) : 2000;
  bool retiredOk = Retired(*s, drain);
  if (!retiredOk && s->fast) { Unstick(*s, "teardown found frames still waiting for the helper"); retiredOk = Retired(*s, 1000); }
  bool safe = !s->poisoned && retiredOk;
  if (s->pipe) { CancelIoEx(s->pipe, nullptr); CloseHandle(s->pipe); s->pipe = nullptr; }
  if (s->helper) {
    const DWORD grace = bounded ? (Budget(*s) < 5000 ? Budget(*s) : 5000) : 5000;
    if (WaitForSingleObject(s->helper, grace) != WAIT_OBJECT_0) {
      TerminateProcess(s->helper, 3);
      WaitForSingleObject(s->helper, bounded ? (Budget(*s) < 1000 ? Budget(*s) : 1000) : 1000); safe = false;
    }
    CloseHandle(s->helper); s->helper = nullptr;
  }
  if (!safe) {
    s->poisoned = true; quarantined.push_back(s);
    Trace("teardown could not prove GPU retirement; state pinned until process exit"); return false;
  }
  for (unsigned i = 0; i < FEED_SLOTS; ++i) {
    if (s->shared[i]) s->vk.DestroyImage(s->vkDevice, s->shared[i], nullptr);
    if (s->memory[i]) s->vk.FreeMemory(s->vkDevice, s->memory[i], nullptr);
    if (s->imageHandles[i]) CloseHandle(s->imageHandles[i]);
  }
  for (unsigned i = 0; i < 3; ++i) {
    if (s->fg.img[i]) s->vk.DestroyImage(s->vkDevice, s->fg.img[i], nullptr);
    if (s->fg.mem[i]) s->vk.FreeMemory(s->vkDevice, s->fg.mem[i], nullptr);
    if (s->fg.handle[i]) CloseHandle(s->fg.handle[i]);
  }
  for (VkSemaphore fs : { s->fg.in, s->fg.prep, s->fg.out }) if (fs) s->vk.DestroySemaphore(s->vkDevice, fs, nullptr);
  if (s->fg.srcSurf) s->fg.srcSurf->Release();
  if (s->fg.genSurf) s->fg.genSurf->Release();
  if (s->fg.hudSurf) s->fg.hudSurf->Release();
  if (s->fg.srcTex) s->fg.srcTex->Release();
  if (s->fg.genTex) s->fg.genTex->Release();
  if (s->fg.hudTex) s->fg.hudTex->Release();
  if (s->pool) s->destroyPool(s->vkDevice, s->pool, nullptr);
  if (s->retired) s->vk.DestroySemaphore(s->vkDevice, s->retired, nullptr);
  if (s->semIn) s->vk.DestroySemaphore(s->vkDevice, s->semIn, nullptr);
  if (s->semOut) s->vk.DestroySemaphore(s->vkDevice, s->semOut, nullptr);
  if (s->interop) s->interop->Release();
  // FeedVkLoad's server has no remote module and owns this LoadLibrary reference.
  if (s->vk.lib) FreeLibrary(s->vk.lib);
  delete s; return true;
}
bool InitVulkan(State& s, IDirect3DDevice9* device) {
  if (FAILED(device->QueryInterface(__uuidof(ID3D9VkInteropDevice), (void**)&s.interop)) || !s.interop) return false;
  s.device = device;
  s.interop->GetVulkanHandles(&s.instance, &s.physical, &s.vkDevice);
  uint32_t index = 0; s.interop->GetSubmissionQueue(&s.queue, &index, &s.family);
  if (!s.vkDevice || !s.queue) return false;
  const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  const char* missing = nullptr;
  if (!FeedVkLoad(&s.vk, s.vkDevice, &missing, wine) || !FeedVkHasTimelineQueries(&s.vk)) return false;
  s.gipa = (PFN_vkGetInstanceProcAddr)GetProcAddress(s.vk.lib, "vkGetInstanceProcAddr");
  if (!s.gipa) return false;
#define VCB_DEV(member, name) s.member = (PFN_vk##name)s.vk.GetDeviceProcAddr(s.vkDevice, "vk" #name)
  VCB_DEV(queueSubmit, QueueSubmit); VCB_DEV(createPool, CreateCommandPool);
  VCB_DEV(destroyPool, DestroyCommandPool); VCB_DEV(allocateBuffers, AllocateCommandBuffers);
  VCB_DEV(begin, BeginCommandBuffer); VCB_DEV(end, EndCommandBuffer);
  VCB_DEV(reset, ResetCommandBuffer); VCB_DEV(clear, CmdClearColorImage);
#undef VCB_DEV
  s.formatProperties = (PFN_vkGetPhysicalDeviceFormatProperties)s.gipa(s.instance, "vkGetPhysicalDeviceFormatProperties");
  if (!s.queueSubmit || !s.createPool || !s.destroyPool || !s.allocateBuffers || !s.begin || !s.end ||
      !s.reset || !s.clear || !s.formatProperties) return false;
  VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
  pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pci.queueFamilyIndex = s.family;
  if (s.createPool(s.vkDevice, &pci, nullptr, &s.pool) != VK_SUCCESS) return false;
  VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
  ai.commandPool = s.pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
  if (s.allocateBuffers(s.vkDevice, &ai, &s.cb) != VK_SUCCESS) return false;
  ai.commandBufferCount = State::kRing * 2;
  if (s.allocateBuffers(s.vkDevice, &ai, &s.ring[0][0]) != VK_SUCCESS) return false;
  s.signal = (PFN_vkSignalSemaphore)s.vk.GetDeviceProcAddr(s.vkDevice, "vkSignalSemaphore");
  if (!s.signal) s.signal = (PFN_vkSignalSemaphore)s.vk.GetDeviceProcAddr(s.vkDevice, "vkSignalSemaphoreKHR");
  HANDLE unused = nullptr;
  return FeedVkCreateTimeline(&s.vk, false, &s.retired, &unused) >= 0;
}
// A non-comment fg=1 in DLSS-IV.cfg beside the game. The vendor folder is
// plugins\VCRender\DLSSIV, so the cfg is a few parents up. The old <game>\DLSSIV
// layout is still found on the first parent. The helper folder is the fallback.
FILE* CfgOpen(const std::wstring& vendor, const std::wstring& helperDir) {
  std::wstring base = vendor.empty() ? helperDir : vendor;
  while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) base.pop_back();
  FILE* f = nullptr;
  for (int up = 0; up < 4 && !f; ++up) {
    const size_t slash = base.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return nullptr;
    const std::wstring path = base.substr(0, slash) + L"\\DLSS-IV.cfg";
    f = _wfopen(path.c_str(), L"rb");
    base = base.substr(0, slash);
  }
  return f;
}
// fg_min_fps, read as the game side reads it (fg_client.h): 0, or 30 to 240; anything else is the default (0), and the game
// side's own warning names it. The last valid line stands.
int CfgMinFps(const std::wstring& vendor, const std::wstring& helperDir) {
  FILE* f = CfgOpen(vendor, helperDir);
  if (!f) return 0;
  int value = 0; char buf[512];
  while (fgets(buf, sizeof buf, f)) {
    char* p = buf;
    while (*p == ' ' || *p == '\t') ++p;
    if (_strnicmp(p, "fg_min_fps", 10) != 0) continue;
    char* q = p + 10;
    while (*q == ' ' || *q == '\t') ++q;
    if (*q != '=') continue;
    char* end = nullptr; const long v = strtol(q + 1, &end, 10);
    if (end == q + 1) continue;
    while (*end == ' ' || *end == '\t') ++end;
    if (*end && *end != '\r' && *end != '\n' && *end != '#' && *end != ';') continue;
    if (v == 0 || (v >= 30 && v <= 240)) value = (int)v;
  }
  fclose(f);
  return value;
}
bool CfgAsksFg(const std::wstring& vendor, const std::wstring& helperDir) {
  FILE* f = CfgOpen(vendor, helperDir);
  if (!f) return false;
  bool on = false;
  char buf[512];
  while (fgets(buf, sizeof buf, f)) {
    char* p = buf;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p == 0 || *p == '\r' || *p == '\n' || *p == '#' || *p == ';') continue;
    if (p[0] == '/' && p[1] == '/') continue;
    if (_strnicmp(p, "fg", 2) != 0) continue;
    char* q = p + 2;
    while (*q == ' ' || *q == '\t') ++q;
    if (*q != '=') continue;
    ++q;
    while (*q == ' ' || *q == '\t') ++q;
    const bool one = *q == '1' && (q[1] == 0 || q[1] == '\r' || q[1] == '\n' || q[1] == ' ' || q[1] == '\t' || q[1] == '#' || q[1] == ';');
    on = one;
  }
  fclose(f);
  return on;
}
bool StartHelper(State& s, const VCBConfig& c) {
  std::wstring exe, vendor;
  if (!Wide(c.helper_path, exe) || (c.vendor_dir[0] && !Wide(c.vendor_dir, vendor))) return false;
  const size_t slash = exe.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return false;
  const std::wstring directory = exe.substr(0, slash);
  const std::wstring log = directory + L"\\VCBridge-upscale-helper.log";
  wchar_t options[256];
  _snwprintf_s(options, 256, _TRUNCATE,
    L" %lu --backend=%d --preset=%d --fsr_version=%d --sync=1 --log=1 --logpath=",
    (unsigned long)GetCurrentProcessId(), c.backend, c.preset, c.fsr_version);
  std::wstring cmd = Quote(exe) + options + Quote(log);
  if (!vendor.empty()) cmd += L" --vendor-dir=" + Quote(vendor);
  // The helper is always started ready for frame generation (--fg=1: it loads and checks dlssiv-fg.dll and makes nothing on
  // the GPU until this host's first 'g'), so the settings menu's switch can start it in a session that began with it off.
  // DLSS-IV.cfg's fg is the switch's position at launch, read once; a menu change made before this is kept.
  cmd += L" --fg=1";
  if (fgSwitch < 0) fgSwitch = CfgAsksFg(vendor, directory) ? 1 : 0;
  s.fg.keyFps = CfgMinFps(vendor, directory);
  std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end()); mutableCmd.push_back(0);
  STARTUPINFOW si = {}; si.cb = sizeof(si); PROCESS_INFORMATION pi = {};
  if (!CreateProcessW(exe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                      nullptr, directory.c_str(), &si, &pi)) return false;
  CloseHandle(pi.hThread); s.helper = pi.hProcess;
  char pipeName[128]; _snprintf_s(pipeName, sizeof(pipeName), _TRUNCATE,
    FEED_PIPE_FMT, (unsigned long)GetCurrentProcessId());
  const ULONGLONG deadline = s.deadline;
  do {
    HANDLE pipe = CreateFileA(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
      OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) { s.pipe = pipe; break; }
    if (WaitForSingleObject(s.helper, 1) == WAIT_OBJECT_0) return false;
    Sleep(2);
  } while (GetTickCount64() < deadline);
  if (!s.pipe) return false;
  HANDLE selfInHost = nullptr;
  if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), s.helper, &selfInHost,
      PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0)) return false;
  FeedHello hello = { FEED_IPC_MAGIC, FEED_IPC_VERSION, GetCurrentProcessId(), FEED_CLIENT_VULKAN,
    (uint64_t)(uintptr_t)selfInHost };
  strcpy_s(hello.build, VCB_HELPER_BUILD_ID);
  auto props = (PFN_vkGetPhysicalDeviceProperties2)s.gipa(s.instance, "vkGetPhysicalDeviceProperties2");
  if (!props) props = (PFN_vkGetPhysicalDeviceProperties2)s.gipa(s.instance, "vkGetPhysicalDeviceProperties2KHR");
  if (props) {
    VkPhysicalDeviceIDProperties id = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
    VkPhysicalDeviceProperties2 p = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; p.pNext = &id;
    props(s.physical, &p); if (id.deviceLUIDValid) memcpy(hello.luid, id.deviceLUID, sizeof(hello.luid));
  }
  FeedHelloAck ack = {};
  if (!Send(s, &hello, sizeof(hello), Budget(s)) || !Receive(s, &ack, sizeof(ack), Budget(s)) ||
      ack.magic != FEED_IPC_MAGIC || ack.version != FEED_IPC_VERSION ||
      (ack.caps & (FEED_CAP_REFUSED | FEED_CAP_BUILD_MISMATCH))) return false;
  s.fgCaps = ack.caps;
  return true;
}
bool Build(State& s, const VCBConfig& c, const VCBFrame& f, const Image& scene) {
  FeedBuild b = {};
  b.width = f.render_width; b.height = f.render_height;
  b.target_width = f.output_width; b.target_height = f.output_height;
  b.color_fmt = ColorFormat(scene.info.format); b.output_fmt = b.color_fmt;
  b.hdr = scene.info.format == VK_FORMAT_R16G16B16A16_SFLOAT || c.hdr;
  b.depth_inverted = c.depth_inverted; b.flags_override = c.flags_override;
  b.transport = c.transport; b.mv_scale_x = f.mv_scale_x; b.mv_scale_y = f.mv_scale_y;
  // the two semaphores the helper opens as its fences (FAST mode); without them the CPU bridge carries the frames
  HANDLE hin = nullptr, hout = nullptr;
  if (s.signal && FeedVkCreateTimeline(&s.vk, true, &s.semIn, &hin) > 0 && FeedVkCreateTimeline(&s.vk, true, &s.semOut, &hout) > 0 && hin && hout) {
    HANDLE di = nullptr, dO = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), hin, s.helper, &di, 0, FALSE, DUPLICATE_SAME_ACCESS) &&
        DuplicateHandle(GetCurrentProcess(), hout, s.helper, &dO, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
      b.sem_in = (uint64_t)(uintptr_t)di; b.sem_out = (uint64_t)(uintptr_t)dO;
    } else if (di) DuplicateHandle(s.helper, di, nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
  }
  if (hin) CloseHandle(hin);
  if (hout) CloseHandle(hout);
  // The wire is one tag then the packed body, without compiler wrapper padding.
  BYTE tag = 'B'; FeedBuildAck ack = {};
  if (!Send(s, &tag, 1, Budget(s)) || !Send(s, &b, sizeof(b), Budget(s)) ||
      !Receive(s, &ack, sizeof(ack), Budget(s))) return false;
  for (unsigned i = 0; i < FEED_SLOTS; ++i) s.imageHandles[i] = (HANDLE)(uintptr_t)ack.tex[i];
  s.detail = ack.flags;
  if (!ack.ok) return false;
  s.backend = (ack.flags & FEED_ACK_BACKEND_XESS) ? 2 : (ack.flags & FEED_ACK_BACKEND_FSR) ? 1 : 0;
  s.outputFormat = FeedVkFormat((DXGI_FORMAT)(ack.output_fmt ? ack.output_fmt : b.output_fmt));
  const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  VkExternalMemoryHandleTypeFlagBits type = wine ? VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT :
    VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT;
  for (unsigned i = 0; i < FEED_SLOTS; ++i) {
    const VkFormat format = i == FEED_COLOR ? scene.info.format : i == FEED_OUTPUT ? s.outputFormat :
      i == FEED_DEPTH ? VK_FORMAT_R32_SFLOAT : VK_FORMAT_R16G16_SFLOAT;
    const UINT w = i == FEED_OUTPUT ? f.output_width : f.render_width;
    const UINT h = i == FEED_OUTPUT ? f.output_height : f.render_height;
    if (!s.imageHandles[i] || format == VK_FORMAT_UNDEFINED) return false;
    bool ok = FeedVkImportImage(&s.vk, s.imageHandles[i], w, h, format, i == FEED_OUTPUT,
      type, !wine && type == VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, &s.shared[i], &s.memory[i]);
    if (!ok) {
      const auto other = type == VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT ?
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT : VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
      ok = FeedVkImportImage(&s.vk, s.imageHandles[i], w, h, format, i == FEED_OUTPUT,
        other, !wine && other == VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, &s.shared[i], &s.memory[i]);
      if (ok) type = other;
    }
    if (!ok) return false;
  }
  s.shareType = (uint32_t)type;
  // The probe (DLSS-IV's IvtSyncProbe): a CPU signal of in = 4, 'P', the helper's 'R' says it opened both and saw it; the
  // helper signals out = 4, which must arrive here. Then 'M': FAST (1) or BRIDGE (2, the CPU relays each frame).
  bool fast = false;
  if (b.sem_in && b.sem_out) {
    VkSemaphoreSignalInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO }; si.semaphore = s.semIn; si.value = kProbeN;
    const VkResult sr = s.signal(s.vkDevice, &si);
    FeedProbeIvt probe = { 'P', kProbeN }; FeedAnswerIvt a = {};
    if (!Send(s, &probe, sizeof(probe), Budget(s)) || !Receive(s, &a, sizeof(a), Budget(s)) || a.tag != 'R' || a.n != kProbeN) return false;
    fast = sr == VK_SUCCESS && (a.status & FEED_ANS_OPENED) && (a.status & FEED_ANS_IN_OK) &&
           FeedVkWaitTimeline(&s.vk, s.semOut, kProbeN, 1500);
  }
  const char* force = getenv("VCR_UPSCALE_SYNC");
  if (force && !strcmp(force, "bridge")) fast = false;
  FeedModeIvt mode = { 'M', fast ? 1u : 2u };
  if (!Send(s, &mode, sizeof(mode), Budget(s))) return false;
  s.fast = fast;
  if (s.helperFrame < kProbeN) s.helperFrame = kProbeN;
  return true;
}
void Barrier(State& s, VkCommandBuffer cb, const Image& image, VkImageLayout from, VkImageLayout to) {
  VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
  b.srcAccessMask = from == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  b.oldLayout = from; b.newLayout = to; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image.image; b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
  s.vk.CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
    0, 0, nullptr, 0, nullptr, 1, &b);
}
void Acquire(State& s, VkCommandBuffer cb, unsigned mask) {
  if (!s.layoutInit) {
    FeedVkBarrierN(&s.vk, cb, s.shared, FEED_SLOTS, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    VkImage release[FEED_SLOTS]; unsigned n = 0;
    for (unsigned i = 0; i < FEED_SLOTS; ++i) if (!(mask & (1u << i))) {
      release[n++] = s.shared[i]; s.released[i] = true;
    }
    FeedVkExternalTransferN(&s.vk, cb, release, n, s.family, true);
    s.layoutInit = true;
  }
  VkImage fromExternal[FEED_SLOTS], same[FEED_SLOTS]; unsigned a = 0, b = 0;
  for (unsigned i = 0; i < FEED_SLOTS; ++i) if (mask & (1u << i)) {
    if (s.released[i]) { fromExternal[a++] = s.shared[i]; s.released[i] = false; }
    else same[b++] = s.shared[i];
  }
  FeedVkExternalTransferN(&s.vk, cb, fromExternal, a, s.family, false);
  FeedVkBarrierN(&s.vk, cb, same, b, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
}
void Release(State& s, VkCommandBuffer cb, unsigned mask) {
  VkImage images[FEED_SLOTS]; unsigned n = 0;
  for (unsigned i = 0; i < FEED_SLOTS; ++i) if ((mask & (1u << i)) && !s.released[i]) {
    images[n++] = s.shared[i]; s.released[i] = true;
  }
  FeedVkExternalTransferN(&s.vk, cb, images, n, s.family, true);
}
bool Begin(State& s) {
  if (!Retired(s, Budget(s))) { s.poisoned = true; return false; }
  if (s.reset(s.cb, 0) != VK_SUCCESS) return false;
  VkCommandBufferBeginInfo b = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
  b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  return s.begin(s.cb, &b) == VK_SUCCESS;
}
bool SubmitAndWait(State& s) {
  if (s.end(s.cb) != VK_SUCCESS) return false;
  const uint64_t value = s.submitted + 1;
  VkTimelineSemaphoreSubmitInfo timeline = { VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO };
  timeline.signalSemaphoreValueCount = 1; timeline.pSignalSemaphoreValues = &value;
  VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO }; submit.pNext = &timeline;
  submit.commandBufferCount = 1; submit.pCommandBuffers = &s.cb;
  submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &s.retired;
  // Only the immediate queue submit is locked. No IPC, GPU wait or D3D9 call
  // occurs while holding DXVK's submission queue lock.
  s.interop->LockSubmissionQueue();
  const VkResult result = s.queueSubmit(s.queue, 1, &submit, VK_NULL_HANDLE);
  s.interop->ReleaseSubmissionQueue();
  if (result != VK_SUCCESS) { s.poisoned = true; return false; }
  s.submitted = value;
  if (!Retired(s, Budget(s))) { s.poisoned = true; return false; }
  return true;
}
void CopyIn(State& s, VkCommandBuffer cb, const Image& src, unsigned slot, UINT w, UINT h) {
  const VkImageLayout transfer = src.layout == VK_IMAGE_LAYOUT_GENERAL ? src.layout : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  Barrier(s, cb, src, src.layout, transfer);
  FeedVkCopyImage(&s.vk, cb, src.image, transfer, s.shared[slot], VK_IMAGE_LAYOUT_GENERAL, w, h);
  Barrier(s, cb, src, transfer, src.layout);
}
// The copy-out, recorded into cb (both modes).
void CopyOut(State& s, VkCommandBuffer cb, const Image& home, const VCBFrame& f) {
  Acquire(s, cb, kOutputMask);
  const VkImageLayout target = home.layout == VK_IMAGE_LAYOUT_GENERAL ? home.layout : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  Barrier(s, cb, home, home.layout, target);
  if (s.outputFormat == home.info.format)
    FeedVkCopyImage(&s.vk, cb, s.shared[FEED_OUTPUT], VK_IMAGE_LAYOUT_GENERAL, home.image, target, f.output_width, f.output_height);
  else FeedVkBlitImage(&s.vk, cb, s.shared[FEED_OUTPUT], VK_IMAGE_LAYOUT_GENERAL, home.image, target, f.output_width, f.output_height);
  Barrier(s, cb, home, target, home.layout);   // dst ALL_COMMANDS: DXVK's later work on the queue waits for this copy
  Release(s, cb, kOutputMask);
}
void CopyInAll(State& s, VkCommandBuffer cb, const Image& scene, const Image& depth, const Image& mv, bool guides, const VCBFrame& f) {
  Acquire(s, cb, kInputMask);
  CopyIn(s, cb, scene, FEED_COLOR, f.render_width, f.render_height);
  if (guides) {
    CopyIn(s, cb, depth, FEED_DEPTH, f.render_width, f.render_height);
    CopyIn(s, cb, mv, FEED_MV, f.render_width, f.render_height);
  } else {
    VkClearColorValue zero = {}; VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    s.clear(cb, s.shared[FEED_DEPTH], VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
    s.clear(cb, s.shared[FEED_MV], VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
  }
  Release(s, cb, kInputMask);
}
// One submit with optional timeline wait and signals; only the vkQueueSubmit holds DXVK's queue lock.
bool SubmitTimeline(State& s, VkCommandBuffer cb, VkSemaphore waitSem, uint64_t waitValue, VkSemaphore sig0, uint64_t v0, VkSemaphore sig1, uint64_t v1) {
  VkSemaphore sigs[2]; uint64_t vals[2]; uint32_t ns = 0;
  if (sig0) { sigs[ns] = sig0; vals[ns++] = v0; }
  if (sig1) { sigs[ns] = sig1; vals[ns++] = v1; }
  const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  VkTimelineSemaphoreSubmitInfo tl = { VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO };
  tl.waitSemaphoreValueCount = waitSem ? 1 : 0; tl.pWaitSemaphoreValues = &waitValue;
  tl.signalSemaphoreValueCount = ns; tl.pSignalSemaphoreValues = vals;
  VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO }; si.pNext = &tl;
  si.waitSemaphoreCount = waitSem ? 1 : 0; si.pWaitSemaphores = &waitSem; si.pWaitDstStageMask = &stage;
  si.commandBufferCount = 1; si.pCommandBuffers = &cb; si.signalSemaphoreCount = ns; si.pSignalSemaphores = sigs;
  s.interop->LockSubmissionQueue();
  const VkResult r = s.queueSubmit(s.queue, 1, &si, VK_NULL_HANDLE);
  s.interop->ReleaseSubmissionQueue();
  return r == VK_SUCCESS;
}
bool BeginCb(State& s, VkCommandBuffer cb) {
  if (s.reset(cb, 0) != VK_SUCCESS) return false;
  VkCommandBufferBeginInfo b = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
  b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  return s.begin(cb, &b) == VK_SUCCESS;
}
// DXVK can hold a D3D9 Clear of an image as a deferred clear and run it only when DXVK next
// uses that image, which is after (and over) this service's out-of-band Vulkan copies. A
// same-layout transition makes DXVK's context end its render pass and run pending clears
// first. It is queued on DXVK's CS thread, so it must precede FlushRenderingCommands.
void Settle(State& s, IDirect3DTexture9* texture, const Image& i) {
  ID3D9VkInteropTexture* it = nullptr;
  if (!texture || FAILED(texture->QueryInterface(__uuidof(ID3D9VkInteropTexture), (void**)&it)) || !it) return;
  const VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, i.info.mipLevels, 0, i.info.arrayLayers };
  s.interop->TransitionTextureLayout(it, &range, i.layout, i.layout);
  it->Release();
}
bool CanBlit(State& s, VkFormat source, VkFormat target) {
  VkFormatProperties a = {}, b = {};
  s.formatProperties(s.physical, source, &a); s.formatProperties(s.physical, target, &b);
  return (a.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
    (b.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT);
}
bool SameBuild(const State& s, const VCBConfig& c, const VCBFrame& f, const Image& scene, const Image& home) {
  return memcmp(&s.config, &c, sizeof(c)) == 0 && s.shape.render_width == f.render_width &&
    s.shape.render_height == f.render_height && s.shape.output_width == f.output_width &&
    s.shape.output_height == f.output_height && s.shape.mv_scale_x == f.mv_scale_x &&
    s.shape.mv_scale_y == f.mv_scale_y && s.sceneFormat == scene.info.format && s.homeFormat == home.info.format;
}

// ---- Frame generation in this process (VCRender, 2026-12-05) ----
// DLSS-IV's game side runs frame generation where DXVK is, and on this path DXVK is here: the game side's refusal said
// "the latency instrument or its pacer is off", because its timelines are this service's. So this host speaks the
// helper's frame-generation wire itself (feed_ipc.h, feed_fg.h), with the game side's own message layouts and values:
// 'g' at the first pair (wire 2, with a HUD-less image, the three fences made here), then per present 'Q'(n) and 'G'(n) for
// the frame the upscaler last evaluated (its 'F'(n)). The picture goes into PRESENT behind a submit that signals fgIn = n;
// the generated frame comes back from GEN behind fgOut >= 2n and is read back before the real frame. The client's
// presenter shows it first and holds the real frame to the middle of the interval (vcr_present.cpp).
const char* FgStatusName(int st) {   // the game side's words (fg_client.h, FgxStatusName)
  switch (st) {
  case FEED_FG_ST_PLATFORM:    return "not on this sync path";
  case FEED_FG_ST_NO_SET:      return "no shared set to prepare from";
  case FEED_FG_ST_NO_PROVIDER: return "no provider";
  case FEED_FG_ST_RAISED:      return "AMD's library raised earlier";
  case FEED_FG_ST_FORMAT:      return "a presented format it does not know";
  case FEED_FG_ST_SIZE:        return "a size out of range or not the set's";
  case FEED_FG_ST_VRAM:        return "the video memory rule";
  case FEED_FG_ST_BUSY:        return "its queue did not drain";
  case FEED_FG_ST_CREATE:      return "AMD's create failed";
  case FEED_FG_ST_WARMUP:      return "the warm-up failed or was late";
  case FEED_FG_ST_RUNTIME:     return "an Agility runtime beside the host";
  case FEED_FG_ST_OBJECTS:     return "a fence, an image or its command ring could not be made";
  case FEED_FG_ST_FENCES:      return "under Wine its shared fences did not connect, off for the session";
  default:                     return "a status this build does not know";
  }
}
bool FgOff(State& s, const char* why) {
  s.fg.off = true;
  char m[400]; _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: off for this session: %s. The upscaler is not affected", why);
  Trace(m); return false;
}
// The game's rate: the median of the last 15 present intervals (a pause of a second or more starts the count again). 0
// until 8 are known.
double FgRate(const State::Fg& g) {
  if (g.nIvl < 8) return 0;
  double v[15]; std::copy(g.ivl, g.ivl + g.nIvl, v);
  std::nth_element(v, v + g.nIvl / 2, v + g.nIvl);
  return v[g.nIvl / 2] > 0 ? 1000.0 / v[g.nIvl / 2] : 0;
}
// Engaged from the floor to the ceiling; once engaged, out only 2 fps past either. The floor is fg_min_fps when it is set
// (30 to 240, the game side's key), else kFgFloorFps. The ceiling is three fifths of the display's refresh (36 at 60 Hz):
// above it the two frames a pair would pass the display's own rate.
bool FgRule(bool engaged, double fps, int floorFps, int ceilFps) {
  if (fps <= 0) return false;
  return engaged ? fps >= floorFps - 2 && fps <= ceilFps + 2 : fps >= floorFps && fps <= ceilFps;
}
// RefreshRate 0 means the adapter default, not a measured rate:
// https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3ddisplaymode
// DXVK's GetDisplayMode reads the swap chain's monitor, on Windows and on Wine:
// https://github.com/doitsujin/dxvk/blob/master/src/d3d9/d3d9_swapchain.cpp
static int fgRefreshHz(IDirect3DDevice9* device, const char** from) {
  D3DDISPLAYMODE mode = {};
  if (device && SUCCEEDED(device->GetDisplayMode(0, &mode)) && mode.RefreshRate > 1) {
    *from = "the swap chain";
    return (int)mode.RefreshRate;
  }
  DEVMODEW dm = {}; dm.dmSize = sizeof dm;
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
    *from = "EnumDisplaySettings";
    return (int)dm.dmDisplayFrequency;
  }
  *from = "an assumption of 60";
  return 60;
}
void FgArm(State& s) {
  State::Fg& g = s.fg;
  g.wanted = true; g.epoch = ++fgEpochs;
  const char* refreshFrom = "";
  g.refreshHz = fgRefreshHz(s.device, &refreshFrom);
  g.floorFps = g.keyFps ? g.keyFps : kFgFloorFps;
  g.ceilFps = g.refreshHz * 3 / 5;
  char m[512];
  _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: run by this host (the game side cannot on this path). It runs while the game makes %d to %d fps "
              "(%s; the display runs at %d Hz, from %s), one generated frame between each two real ones. The settings menu's switch is %s "
              "(Settings > Graphics > Frame Generation, saved as fg in DLSS-IV.cfg)", g.floorFps, g.ceilFps,
              g.keyFps ? "fg_min_fps in DLSS-IV.cfg" : "the floor of this path; fg_min_fps=30 in DLSS-IV.cfg would raise it", g.refreshHz, refreshFrom,
              fgSwitch == 1 ? "on" : "off");
  Trace(m);
  if (!s.fast) FgOff(s, "the helper's sync is BRIDGE (the CPU relays each frame), and frame generation needs FAST");
  else if (g.floorFps > g.ceilFps) {
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: fg_min_fps=%d is above what this display allows on this path (%d at %d Hz): it never switches on",
                g.floorFps, g.ceilFps, g.refreshHz);
    Trace(m);
  }
}
void FgRecord(uint64_t epoch, uint64_t n, int v) {
  AcquireSRWLockExclusive(&fgAnsLock);
  if (fgAns.epoch == epoch) { FgAnsRow& r = fgAnsRows[fgAnsNext++ % 16]; r.n = n; r.v = v; }
  ReleaseSRWLockExclusive(&fgAnsLock);
}
// PRESENT (0) or GEN (1) taken from the helper's queue family, or given back, as Acquire and Release do for the upscaler's set.
void FgOwn(State& s, VkCommandBuffer cb, unsigned i, bool take) {
  VkImage im = s.fg.img[i];
  if (take) {
    if (s.fg.released[i]) { FeedVkExternalTransferN(&s.vk, cb, &im, 1, s.family, false); s.fg.released[i] = false; }
    else FeedVkBarrierN(&s.vk, cb, &im, 1, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
  } else if (!s.fg.released[i]) { FeedVkExternalTransferN(&s.vk, cb, &im, 1, s.family, true); s.fg.released[i] = true; }
}
// A set the helper made and this side cannot use is given back ('g' with FEED_FG_BUILD_RELEASE; the helper takes it on the
// fences it opened). Its ack is read so the pipe stays in step.
void FgReleaseSet(State& s) {
  FeedFgBuildIvt b = {}; b.tag = 'g'; b.flags = FEED_FG_BUILD_RELEASE; FeedFgAck2Ivt a = {};
  if (!Send(s, &b, sizeof b, 2000) || !Receive(s, &a, sizeof a, 10000)) Unstick(s, "frame generation's release broke the helper's pipe");
}
bool FgBuild(State& s, IDirect3DDevice9* device, const D3DSURFACE_DESC& d) {
  State::Fg& g = s.fg;
  g.tried = true;
  if (d.Format != D3DFMT_A8R8G8B8 && d.Format != D3DFMT_X8R8G8B8 && d.Format != D3DFMT_A8B8G8R8 && d.Format != D3DFMT_X8B8G8R8)
    return FgOff(s, "the game's picture is not 8-bit colour");
  // 1. the two render targets: the picture's copy (a Vulkan image to copy from) and the generated frame (one to read back)
  if (FAILED(device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g.srcTex, nullptr)) ||
      FAILED(device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g.genTex, nullptr)) ||
      FAILED(g.srcTex->GetSurfaceLevel(0, &g.srcSurf)) || FAILED(g.genTex->GetSurfaceLevel(0, &g.genSurf)))
    return FgOff(s, "its two render targets could not be made");
  Image src, gen; bool images;
  { DeviceLock lock(device); images = GetImage(g.srcTex, src) && GetImage(g.genTex, gen); }
  if (!images || !(src.info.usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || !(gen.info.usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
    return FgOff(s, "its render targets have no Vulkan image this service can copy with");
  if (!CanBlit(s, src.info.format, VK_FORMAT_R8G8B8A8_UNORM) || !CanBlit(s, VK_FORMAT_R8G8B8A8_UNORM, gen.info.format))
    return FgOff(s, "the GPU cannot convert between the picture's format and the helper's");
  g.w = d.Width; g.h = d.Height; g.format = d.Format;
  // 2. the three fences, made here and opened by the helper as the game's (FEED_FG_BUILD_GAMEFENCES: the helper runs
  //    --sync=1, where it never makes its own). Handles valid in the helper; it closes them.
  VkSemaphore* sems[3] = { &g.in, &g.prep, &g.out };
  FeedFgFencesIvt fx = {}; uint64_t* remote[3] = { &fx.in, &fx.prep, &fx.out };
  HANDLE local[3] = {}; bool made = true;
  for (int i = 0; i < 3 && made; ++i) {
    HANDLE dup = nullptr;
    made = FeedVkCreateTimeline(&s.vk, true, sems[i], &local[i]) > 0 && local[i] &&
           DuplicateHandle(GetCurrentProcess(), local[i], s.helper, &dup, 0, FALSE, DUPLICATE_SAME_ACCESS);
    *remote[i] = (uint64_t)(uintptr_t)dup;
  }
  for (HANDLE hh : local) if (hh) CloseHandle(hh);
  if (!made) {
    for (uint64_t* r : remote) if (*r) DuplicateHandle(s.helper, (HANDLE)(uintptr_t)*r, nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
    return FgOff(s, "its three fences could not be made or shared with the helper");
  }
  // the probe (feed_fg.h): fgIn at FEED_FG_WINE_PROBE_N before the 'g'; the helper looks for it, then signals fgPrep and fgOut
  VkSemaphoreSignalInfo probe = { VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO }; probe.semaphore = g.in; probe.value = FEED_FG_WINE_PROBE_N;
  if (!s.signal || s.signal(s.vkDevice, &probe) != VK_SUCCESS) return FgOff(s, "its in-fence could not be signalled");
  // 3. 'g' and the fences in one write. No FEED_FG_BUILD_WIRE3, so the ack is wire 2's (one generated frame a pair).
  // HUDLESS is asked for. AMD keeps the real frame's pixel wherever it differs from the presented picture, so the
  // interface, and a 3D overlay the client copied ahead of (the phone), are not interpolated. A video-memory refusal is asked
  // again without that image (the old behaviour).
  // https://gpuopen.com/manuals/fsr_sdk/techniques/frame-interpolation-swap-chain/
  FeedFgBuildIvt b = {}; b.tag = 'g'; b.disp_w = d.Width; b.disp_h = d.Height; b.present_fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
  b.render_w = s.shape.render_width; b.render_h = s.shape.render_height; b.shape = 0;
  bool wantHud = true;
  FeedFgAck2Ivt a = {};
  LARGE_INTEGER t0, t1, qf; QueryPerformanceCounter(&t0);
  for (int attempt = 0; attempt < 2; ++attempt) {
    b.flags = FEED_FG_BUILD_GAMEFENCES | (wantHud ? 0u : FEED_FG_BUILD_NO_HUDLESS);
    unsigned char msg[sizeof b + sizeof fx]; memcpy(msg, &b, sizeof b); memcpy(msg + sizeof b, &fx, sizeof fx);
    a = {};
    if (!Send(s, msg, sizeof msg, 5000) || !Receive(s, &a, sizeof a, FEED_FG_BUILD_DEADLINE_MS)) {
      Unstick(s, "frame generation's build exchange broke the helper's pipe");
      return FgOff(s, "the helper did not answer its build");
    }
    if (a.status == FEED_FG_ST_CREATED) break;
    if (attempt == 0 && wantHud && a.status == FEED_FG_ST_VRAM) {
      wantHud = false;
      Trace("frame generation: HUD-less picture refused by the video memory rule; the interface will be interpolated with the scene");
      continue;
    }
    char why[300];
    _snprintf_s(why, sizeof why, _TRUNCATE, "the helper refused its set: %s (status %d, AMD's code %d; the helper's log says more)",
                FgStatusName(a.status), a.status, a.ffx_rc);
    return FgOff(s, why);
  }
  QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&qf);
  if (a.status != FEED_FG_ST_CREATED) return FgOff(s, "the helper refused its set");
  // 4. the fences connected both ways
  if (!FeedVkWaitTimeline(&s.vk, g.prep, FEED_FG_WINE_PROBE_N, FEED_FG_WINE_PROBE_MS) ||
      !FeedVkWaitTimeline(&s.vk, g.out, FEED_FG_WINE_PROBE_N, FEED_FG_WINE_PROBE_MS)) {
    FgReleaseSet(s); return FgOff(s, "the helper's test signal on its fences did not arrive");
  }
  // 5. PRESENT, GEN and, when the set has one, HUDLESS, imported as the upscaler's set is
  const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
  const VkExternalMemoryHandleTypeFlagBits type = (VkExternalMemoryHandleTypeFlagBits)s.shareType;
  g.hudless = false;
  for (int i = 0; i < 3; ++i) {
    if (i == FEED_FG_HUDLESS && !wantHud) continue;
    const FeedFgImageIvt& im = a.img[i];
    if (i == FEED_FG_HUDLESS && !im.handle) continue;
    g.handle[i] = (HANDLE)(uintptr_t)im.handle;
    if (!g.handle[i] || im.format != (uint32_t)DXGI_FORMAT_R8G8B8A8_UNORM ||
        !FeedVkImportImage(&s.vk, g.handle[i], d.Width, d.Height, VK_FORMAT_R8G8B8A8_UNORM, (im.flags & FEED_FG_IMG_UAV) != 0, type,
                           !wine && type == VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE_BIT, &g.img[i], &g.mem[i])) {
      FgReleaseSet(s); return FgOff(s, "the helper's images could not be imported");
    }
    if (i == FEED_FG_HUDLESS) g.hudless = true;
  }
  // 6. to GENERAL and over to the helper, once (the upscaler's set is set up the same way at its first frame)
  s.deadline = GetTickCount64() + 5000;
  if (!Begin(s)) { FgReleaseSet(s); return FgOff(s, "a command buffer could not begin"); }
  VkImage laid[3]; uint32_t nLaid = 0;
  for (int i = 0; i < 3; ++i) if (g.img[i]) laid[nLaid++] = g.img[i];
  FeedVkBarrierN(&s.vk, s.cb, laid, nLaid, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
  FeedVkExternalTransferN(&s.vk, s.cb, laid, nLaid, s.family, true);
  if (!SubmitAndWait(s)) return FgOff(s, "the first layout of its images did not retire");
  for (int i = 0; i < 3; ++i) if (g.img[i]) g.released[i] = true;
  VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
  ai.commandPool = s.pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = State::kRing * 2;
  if (s.allocateBuffers(s.vkDevice, &ai, &g.ring[0][0]) != VK_SUCCESS) { FgReleaseSet(s); return FgOff(s, "its command buffers could not be made"); }
  AcquireSRWLockExclusive(&fgAnsLock);
  fgAns.get = s.vk.GetSemaphoreCounterValue; fgAns.dev = s.vkDevice; fgAns.out = g.out; fgAns.epoch = g.epoch;
  for (FgAnsRow& r : fgAnsRows) r = FgAnsRow();
  ReleaseSRWLockExclusive(&fgAnsLock);
  g.built = true; g.first = true;
  char m[400];
  _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: created at %ux%u (guides %ux%u), provider 0x%llX, the context %.1f MiB, %.0f ms with its warm-up%s",
              d.Width, d.Height, b.render_w, b.render_h, (unsigned long long)a.provider, a.ctx_bytes / 1048576.0,
              (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)qf.QuadPart,
              g.hudless ? "; the interface is kept from the real frame" : "; no HUD-less picture");
  Trace(m);
  return true;
}
void FgStats(State& s, double fps) {
  State::Fg& g = s.fg;
  if (++g.cPresents < 600) return;
  char m[400];
  if (g.built)
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: 600 presents: %u pairs, %u generated, %u not (%u of them withheld at a cut or "
                "without guides), %u skipped with the helper busy, %u outside the rate, %u with the settings menu's switch off, "
                "%u kept the interface; the game at %.1f fps",
                g.cPairs, g.cGen, g.cNone, g.cWithheld, g.cBusy, g.cRate, g.cSwitch, g.cHud, fps);
  else
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: %s; the game at %.1f fps, it runs from %d to %d",
                g.off ? "off" : fgSwitch != 1 ? "switched off in the settings menu" : "not started yet", fps, g.floorFps, g.ceilFps);
  if (g.built || !g.off) Trace(m);
  g.cPresents = g.cPairs = g.cGen = g.cNone = g.cWithheld = g.cBusy = g.cRate = g.cSwitch = g.cHud = 0;
}
} // namespace

HRESULT VCB_ServerUpscaleFrame(const VCBConfig& c, const VCBFrame& f,
    IDirect3DDevice9* device, IDirect3DTexture9* sceneTexture, IDirect3DTexture9* homeTexture,
    IDirect3DTexture9* depthTexture, IDirect3DTexture9* mvTexture, VCBResult& result) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  VCB_InitResult(result, E_FAIL); result.sequence = f.sequence;
  const ULONGLONG deadline = GetTickCount64() + c.timeout_ms;
  if (active) active->deadline = deadline;
  if (!VCB_ValidConfig(c) || !VCB_ValidFrame(f) || !device || !sceneTexture || !homeTexture)
    return Fail(result, E_INVALIDARG, "invalid upscale ABI, device or scene/home input");
  // sharpness is handled by the retained game-side RCAS pass after this copy.
  // The native path deliberately does not use the old remote interop/presenter
  // cache. Query the REAL device identity on every call, including reused COM
  // addresses. A quarantined device remains disabled for this server process.
  ID3D9VkInteropDevice* probe = nullptr;
  if (FAILED(device->QueryInterface(__uuidof(ID3D9VkInteropDevice), (void**)&probe)) || !probe)
    return Fail(result, E_NOINTERFACE, "server DXVK device has no Vulkan interop");
  VkDevice current = VK_NULL_HANDLE; VkInstance instance = VK_NULL_HANDLE; VkPhysicalDevice physical = VK_NULL_HANDLE;
  probe->GetVulkanHandles(&instance, &physical, &current); probe->Release();
  for (State* old : quarantined) if (old->vkDevice == current)
    return Fail(result, D3DERR_DEVICELOST, "prior unfinished GPU work quarantined this Vulkan device");
  Image scene, home, depth, mv;
  bool guides;
  {
  DeviceLock lock(device);
  if (!GetImage(sceneTexture, scene) || !GetImage(homeTexture, home) ||
      ColorFormat(scene.info.format) == DXGI_FORMAT_UNKNOWN ||
      scene.info.extent.width < f.render_width || scene.info.extent.height < f.render_height ||
      home.info.extent.width < f.output_width || home.info.extent.height < f.output_height ||
      !(scene.info.usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || !(home.info.usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) ||
      scene.layout == VK_IMAGE_LAYOUT_UNDEFINED || home.layout == VK_IMAGE_LAYOUT_UNDEFINED)
    return Fail(result, D3DERR_INVALIDCALL, "scene/home Vulkan image, format, size or transfer usage is invalid");
  guides = (f.flags & VCB_FRAME_GUIDES_VALID) && GetImage(depthTexture, depth) && GetImage(mvTexture, mv) &&
    depth.info.format == VK_FORMAT_R32_SFLOAT && mv.info.format == VK_FORMAT_R16G16_SFLOAT &&
    depth.info.extent.width >= f.render_width && depth.info.extent.height >= f.render_height &&
    mv.info.extent.width >= f.render_width && mv.info.extent.height >= f.render_height &&
    (depth.info.usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) && (mv.info.usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) &&
    depth.layout != VK_IMAGE_LAYOUT_UNDEFINED && mv.layout != VK_IMAGE_LAYOUT_UNDEFINED;
  }
  if (active && (active->device != device || active->vkDevice != current || !SameBuild(*active, c, f, scene, home))) {
    State* old = active; active = nullptr;
    if (!Destroy(old, true)) return Fail(result, D3DERR_DEVICELOST, "old upscale state did not retire; device quarantined");
  }
  if (!active) {
    State* s = new State; s->config = c; s->shape = f; s->deadline = deadline;
    s->sceneFormat = scene.info.format; s->homeFormat = home.info.format;
    if (!InitVulkan(*s, device) || !StartHelper(*s, c) || !Build(*s, c, f, scene)) {
      result.detail = s->detail; Destroy(s, true);
      return Fail(result, E_FAIL, "native64 helper start/build/import failed; inspect private helper log");
    }
    if (s->outputFormat != home.info.format && !CanBlit(*s, s->outputFormat, home.info.format)) {
      Destroy(s, true); return Fail(result, D3DERR_NOTAVAILABLE, "GPU cannot convert helper output to the destination format");
    }
    active = s;
    Trace(s->fast ? "native64 helper and shared set ready: FAST (GPU-side fences, no CPU wait per frame)"
                  : "native64 helper and shared set ready: BRIDGE (the CPU waits for each step)");
    if (s->fgCaps & FEED_CAP_FG) FgArm(*s);
    if (s->fast) {
      AcquireSRWLockExclusive(&watchLock); watched = s; ReleaseSRWLockExclusive(&watchLock);
      if (!watchStarted) { watchStarted = true; HANDLE t = CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr); if (t) CloseHandle(t); }
    }
  }
  State& s = *active;
  if (f.sequence <= s.sequence) return Fail(result, E_INVALIDARG, "frame sequence did not increase; refusing stale frame");
  // Settle every image this frame copies, flush, then refresh the layouts and record without a submit lock.
  bool refreshed;
  {
    DeviceLock lock(device);
    Settle(s, sceneTexture, scene); Settle(s, homeTexture, home);
    if (guides) { Settle(s, depthTexture, depth); Settle(s, mvTexture, mv); }
    s.interop->FlushRenderingCommands();
    refreshed = GetImage(sceneTexture, scene) && GetImage(homeTexture, home) &&
                (!guides || (GetImage(depthTexture, depth) && GetImage(mvTexture, mv)));
  }
  if (!refreshed) return Fail(result, D3DERR_DEVICELOST, "image refresh failed");
  LARGE_INTEGER t0, t1, qf; QueryPerformanceCounter(&t0);
  FeedTaggedFrameIvt frame = {}; frame.tag = 'F';
  frame.fm.reset = !s.sequence || (f.flags & VCB_FRAME_RESET) || !(f.flags & VCB_FRAME_VALID) || !guides;
  frame.fm.jitter_x = f.jitter_x; frame.fm.jitter_y = f.jitter_y;
  frame.fm.frame_time_ms = f.frame_time_ms < 1000.0f ? f.frame_time_ms : 0.0f;
  frame.fm.camera_near = f.camera_near; frame.fm.fov_y_rad = f.fov_y_rad;
  if (s.fast) {
    // FAST: copy-in signals in = n; the helper's queue waits for it, runs FSR, signals out = n; the copy-out waits for out >= n.
    if (s.unstuck) return Fail(result, D3DERR_DEVICELOST, "FAST sync was released by the watchdog; upscaling stopped");
    if (s.helper && WaitForSingleObject(s.helper, 0) == WAIT_OBJECT_0) {
      Unstick(s, "the helper exited"); return Fail(result, D3DERR_DEVICELOST, "the FSR helper exited");
    }
    const uint64_t n = s.helperFrame + 1;
    const unsigned k = (unsigned)(n % State::kRing);
    const DWORD slotWait = Budget(s) < 3000 ? Budget(s) : 3000;
    if (s.ringValue[k] && !FeedVkWaitTimeline(&s.vk, s.retired, s.ringValue[k], slotWait)) {
      Unstick(s, "a command buffer from four frames ago did not retire");
      return Fail(result, D3DERR_DEVICELOST, "the FSR helper fell four frames behind; upscaling stopped");
    }
    VkCommandBuffer in = s.ring[k][0], out = s.ring[k][1];
    if (!BeginCb(s, in)) return Fail(result, D3DERR_DEVICELOST, "input command buffer could not begin");
    CopyInAll(s, in, scene, depth, mv, guides, f);
    // (frame generation: this copy writes the guides the last pair's prepare reads, so it waits for fgPrep to reach that pair)
    if (s.end(in) != VK_SUCCESS || !SubmitTimeline(s, in, s.fg.lastQ ? s.fg.prep : VK_NULL_HANDLE, s.fg.lastQ, s.semIn, n, VK_NULL_HANDLE, 0)) {
      s.poisoned = true; return Fail(result, D3DERR_DEVICELOST, "input copy submit failed");
    }
    s.helperFrame = n;
    frame.fm.n = n;
    if (!Send(s, &frame, sizeof(frame), Budget(s))) {
      s.lastFastN = n; Unstick(s, "the frame message could not be sent");
      return Fail(result, HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE), "helper pipe broken; upscaling stopped");
    }
    if (!BeginCb(s, out)) { s.lastFastN = n; Unstick(s, "output command buffer could not begin"); return Fail(result, D3DERR_DEVICELOST, "output command buffer could not begin"); }
    CopyOut(s, out, home, f);
    const uint64_t retire = s.submitted + 1;
    s.lastFastN = n;   // before the submit that waits on it: the watchdog may release it
    if (s.end(out) != VK_SUCCESS || !SubmitTimeline(s, out, s.semOut, n, s.retired, retire, VK_NULL_HANDLE, 0)) {
      Unstick(s, "output copy submit failed"); return Fail(result, D3DERR_DEVICELOST, "output copy submit failed");
    }
    s.submitted = retire; s.ringValue[k] = retire;
    s.fg.frameN = n; s.fg.frame = f; s.fg.guides = guides;   // frame generation's next pair, if the present comes
  } else {
    // BRIDGE: as before, every step waits on the CPU.
    if (!Begin(s)) return Fail(result, D3DERR_DEVICELOST, "command-buffer retirement failed");
    CopyInAll(s, s.cb, scene, depth, mv, guides, f);
    if (!SubmitAndWait(s)) return Fail(result, D3DERR_DEVICELOST, "input GPU copy did not retire; no helper frame sent");
    frame.fm.n = ++s.helperFrame;
    FeedAnswerIvt answer = {};
    if (!Send(s, &frame, sizeof(frame), Budget(s)) || !Receive(s, &answer, sizeof(answer), Budget(s)) ||
        answer.tag != 'R' || answer.n != frame.fm.n || !(answer.status & 8u)) {
      s.poisoned = true; // helper may still own shared memory after a timeout
      return Fail(result, HRESULT_FROM_WIN32(ERROR_TIMEOUT), "helper did not confirm this frame evaluated and retired; output was not copied");
    }
    if (!Begin(s)) return Fail(result, D3DERR_DEVICELOST, "output command buffer could not begin");
    CopyOut(s, s.cb, home, f);
    if (!SubmitAndWait(s)) return Fail(result, D3DERR_DEVICELOST, "output GPU copy did not retire; device quarantined");
  }
  QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&qf);
  const double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)qf.QuadPart;
  s.statFrames++; s.statMs += ms; if (ms > s.statMax) s.statMax = ms;
  if (s.statFrames == 600) {
    char m[200]; _snprintf_s(m, sizeof m, _TRUNCATE, "%s: 600 frames, %.2f ms per upscale call on the host (max %.2f)",
                             s.fast ? "FAST" : "BRIDGE", s.statMs / 600.0, s.statMax);
    Trace(m); s.statFrames = 0; s.statMs = 0; s.statMax = 0;
  }
  s.sequence = f.sequence;
  VCB_InitResult(result, S_OK, s.fast ? "native64 upscale queued on the GPU (FAST)" : "native64 same-frame upscale copied home");
  result.sequence = f.sequence; result.backend = s.backend; result.detail = s.detail;
  result.flags = VCB_RESULT_READY | VCB_RESULT_COPIED_HOME; return S_OK;
}

bool VCB_ServerUpscaleShutdown(IDirect3DDevice9* device) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (active && (!device || active->device == device)) {
    State* s = active; active = nullptr;
    if (!Destroy(s)) return false;
  }
  for (State* s : quarantined) if (!device || s->device == device) return false;
  return true;
}

bool VCB_ServerUpscaleDeviceQuarantined(IDirect3DDevice9* device) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (active && (!device || active->device == device) && active->poisoned) return true;
  for (State* s : quarantined) if (!device || s->device == device) return true;
  return false;
}

void VCB_ServerUpscaleSetLog(void (*log)(const char*)) { gLog = log; }

static HANDLE FgClientProcess() {
  extern HANDLE vcrClientProcess();
  return vcrClientProcess();
}

bool VCB_ServerFgQuery(uint64_t* caps, uint32_t* fast, uint32_t* handleType, uint64_t* helperInClient) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (caps) *caps = 0;
  if (fast) *fast = 0;
  if (handleType) *handleType = 0;
  if (helperInClient) *helperInClient = 0;
  if (!active || !active->helper) return true;
  // This host runs frame generation itself (VCB_ServerFgPresent): the game side is told so, and gets no relay to drive.
  if (active->fg.wanted) {
    if (caps) *caps = (active->fgCaps & ~(FEED_CAP_FG | FEED_CAP_FG_WIRE3 | FEED_CAP_FG_TWIN)) | FEED_CAP_FG_RENDERER;
    if (fast) *fast = active->fast ? 1u : 0u;
    return true;
  }
  if (caps) *caps = active->fgCaps;
  if (fast) *fast = active->fast ? 1u : 0u;
  if (handleType) *handleType = active->shareType;
  HANDLE client = FgClientProcess();
  HANDLE dup = nullptr;
  if (client && helperInClient &&
      DuplicateHandle(GetCurrentProcess(), active->helper, client, &dup,
                      PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0) && dup)
    *helperInClient = (uint64_t)(uintptr_t)dup;
  return true;
}

bool VCB_ServerFgIo(const void* write, uint32_t writeBytes, void* read, uint32_t readBytes, uint32_t timeoutMs, uint32_t* late) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (late) *late = 2;
  if (writeBytes > 512 || readBytes > 512) return false;
  if (!active || !active->pipe || active->poisoned) return true;
  if (active->fg.wanted) return true;   // the pipe's frame-generation messages are this host's own (VCB_ServerFgPresent)
  const DWORD ms = timeoutMs ? timeoutMs : 60000;
  if (writeBytes) {
    if (!write || !Send(*active, write, writeBytes, ms)) return true;
  }
  if (readBytes) {
    if (!read || !Receive(*active, read, readBytes, ms)) {
      if (late) *late = 1;
      return true;
    }
  }
  if (late) *late = 0;
  return true;
}

void VCB_ServerFgClose(uint64_t hostHandle) {
  if (!hostHandle) return;
  CloseHandle((HANDLE)(uintptr_t)hostHandle);
}

// ---- Frame generation in this process: the host's calls (vc_upscale_server.h) ----
// 1 copied, 0 ask again next frame, 2 do not ask again this session.
uint32_t VCB_ServerFgHudless() {
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (!active || !active->fg.wanted || !active->device) return 0;
  State& s = *active; State::Fg& g = s.fg;
  if (g.off || s.poisoned || s.unstuck) return 2;
  if (!g.frameN) return 0;
  IDirect3DSurface9* rt = nullptr;
  if (FAILED(s.device->GetRenderTarget(0, &rt)) || !rt) return 0;
  D3DSURFACE_DESC d = {};
  if (FAILED(rt->GetDesc(&d)) || !d.Width || !d.Height) { rt->Release(); return 0; }
  if (!g.hudTex || (g.w && (d.Width != g.w || d.Height != g.h || d.Format != g.format)) ||
      (!g.w && (d.Width != g.hudW || d.Height != g.hudH || d.Format != g.hudFmt))) {
    if (g.hudSurf) { g.hudSurf->Release(); g.hudSurf = nullptr; }
    if (g.hudTex) { g.hudTex->Release(); g.hudTex = nullptr; }
    g.hudN = 0;
    if (FAILED(s.device->CreateTexture(d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g.hudTex, nullptr)) ||
        !g.hudTex || FAILED(g.hudTex->GetSurfaceLevel(0, &g.hudSurf)) || !g.hudSurf) {
      if (g.hudTex) { g.hudTex->Release(); g.hudTex = nullptr; }
      rt->Release();
      if (g.hudFail++ >= 8) return 2;
      if (g.hudFail <= 3) Trace("frame generation: the pre-interface copy could not be made; this frame keeps the interface in the interpolation");
      return 0;
    }
    g.hudW = d.Width; g.hudH = d.Height; g.hudFmt = d.Format;
  }
  const HRESULT hr = s.device->StretchRect(rt, nullptr, g.hudSurf, nullptr, D3DTEXF_NONE);
  rt->Release();
  if (FAILED(hr)) {
    g.hudN = 0;
    if (g.hudFail++ <= 3) Trace("frame generation: the pre-interface copy failed; this frame keeps the interface in the interpolation");
    return g.hudFail >= 8 ? 2u : 0u;
  }
  g.hudN = g.frameN; g.hudFail = 0;
  if (!g.hudSaid) { g.hudSaid = true; Trace("frame generation: the picture is copied before the interface or a 3D overlay; generated frames keep those pixels from the real frame"); }
  return 1;
}

bool VCB_ServerFgPresent(IDirect3DDevice9* device, IDirect3DSurface9* picture, IDirect3DSurface9** generated, uint64_t* pair) {
  if (generated) *generated = nullptr;
  if (pair) *pair = 0;
  if (!device || !picture || !generated || !pair) return false;
  std::lock_guard<std::mutex> guard(serviceMutex);
  if (!active || active->device != device || !active->fg.wanted) return false;
  State& s = *active; State::Fg& g = s.fg;
  LARGE_INTEGER now, qf; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&qf);
  if (g.lastPresent) {
    const double ms = (double)(now.QuadPart - g.lastPresent) * 1000.0 / (double)qf.QuadPart;
    if (ms > 0 && ms < 1000) { g.ivl[g.iIvl] = ms; g.iIvl = (g.iIvl + 1) % 15; if (g.nIvl < 15) g.nIvl++; }
    else { g.nIvl = 0; g.iIvl = 0; }
  }
  g.lastPresent = now.QuadPart;
  const double fps = FgRate(g);
  FgStats(s, fps);
  if (g.off || s.poisoned || s.unstuck) return false;
  // The settings menu's switch: off stands the pairs down at once, as the rate rule does; a set already built stays for the
  // switch back (the helper keeps it until the session ends or the device resets).
  if (fgSwitch != 1) {
    if (g.engaged) { g.engaged = false; Trace("frame generation: off (the settings menu's switch)"); }
    g.cSwitch++; g.gap = true; return false;
  }
  const bool was = g.engaged;
  g.engaged = FgRule(g.engaged, fps, g.floorFps, g.ceilFps);
  if (g.engaged != was && g.saidRate < 40) {
    char m[200]; ++g.saidRate;
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: %s at %.1f fps (it runs from %d to %d)%s", g.engaged ? "on" : "off",
                fps, g.floorFps, g.ceilFps, g.saidRate == 40 ? "; no more of these lines this session" : "");
    Trace(m);
  }
  if (!g.engaged) { g.cRate++; g.gap = true; return false; }
  // No frame evaluated since the last pair (a menu, a loading screen, a second present): nothing to pair it with.
  if (g.frameN <= g.pairedN) { g.gap = true; return false; }
  D3DSURFACE_DESC d = {};
  if (FAILED(picture->GetDesc(&d))) return false;
  if (!g.tried && !FgBuild(s, device, d)) return false;
  if (!g.built || d.Width != g.w || d.Height != g.h || d.Format != g.format) { g.gap = true; return false; }
  // The pair before must have its answer: until then the helper may still read PRESENT. The answer is kept for the copier,
  // because fgOut moves past it with this pair's.
  if (g.lastG) {
    const uint64_t v = FeedVkTimelineValue(&s.vk, g.out);
    if (v < FEED_FG_OUT_GEN(g.lastG)) { g.cBusy++; g.gap = true; return false; }
    const int answer = v == FEED_FG_OUT_GEN(g.lastG) ? 1 : v == FEED_FG_OUT_NONE(g.lastG) ? 0 : -1;
    if (g.outWait == FEED_FG_OUT_GEN(g.lastG)) { if (answer == 1) { g.cGen++; g.allGen++; } else g.cNone++; }
    FgRecord(g.epoch, g.lastG, answer);
  }
  const uint64_t n = g.frameN;
  const unsigned k = (unsigned)(g.pairs % State::kRing);
  if (g.ringValue[k] && !FeedVkWaitTimeline(&s.vk, s.retired, g.ringValue[k], 1000)) {
    Unstick(s, "a frame-generation copy from four pairs ago did not retire"); return false;
  }
  // The picture into this service's render target, then both Vulkan images as they stand after DXVK's flush.
  if (FAILED(device->StretchRect(picture, nullptr, g.srcSurf, nullptr, D3DTEXF_NONE))) {
    if (g.saidFail++ < 3) Trace("frame generation: the picture could not be copied (StretchRect); this present has no pair");
    g.gap = true; return false;
  }
  Image src, gen, hud; bool ok, haveHud = false;
  {
    DeviceLock lock(device);
    ok = GetImage(g.srcTex, src) && GetImage(g.genTex, gen);
    if (ok) { Settle(s, g.srcTex, src); Settle(s, g.genTex, gen); }
    haveHud = ok && g.hudless && g.hudTex && g.hudN == n && GetImage(g.hudTex, hud) &&
              hud.info.extent.width == g.w && hud.info.extent.height == g.h;
    if (haveHud) Settle(s, g.hudTex, hud);
    s.interop->FlushRenderingCommands();
    ok = ok && GetImage(g.srcTex, src) && GetImage(g.genTex, gen);
    if (haveHud) haveHud = GetImage(g.hudTex, hud);
  }
  if (!ok) return FgOff(s, "its render targets' Vulkan images could not be read");
  // A cut, or a frame without depth and vectors, is withheld: its inputs go, no dispatch is asked (the game side's
  // FEED_FG_G_WITHHELD). The pair after resets (the helper's own rule after a pair with no frame).
  const bool cut = (g.frame.flags & VCB_FRAME_RESET) != 0;
  const bool withheld = cut || !g.guides;
  const uint32_t why = (g.gap ? FEED_FG_Q_RESET_GAP : 0u) | (g.first ? FEED_FG_Q_RESET_BUILD : 0u) | (cut ? FEED_FG_Q_RESET_CUT : 0u);
  // 1. the picture into PRESENT, and the pre-overlay copy into HUDLESS, behind the pair before's answer.
  //    The same picture goes into both when this frame has no copy: AMD then interpolates all of it.
  //    The submit signals fgIn = n.
  VkCommandBuffer c1 = g.ring[k][0], c2 = g.ring[k][1];
  if (!BeginCb(s, c1)) return FgOff(s, "a command buffer could not begin");
  FgOwn(s, c1, FEED_FG_PRESENT, true);
  if (g.img[FEED_FG_HUDLESS]) FgOwn(s, c1, FEED_FG_HUDLESS, true);
  const VkImageLayout srcL = src.layout == VK_IMAGE_LAYOUT_GENERAL ? src.layout : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  Barrier(s, c1, src, src.layout, srcL);
  FeedVkBlitImage(&s.vk, c1, src.image, srcL, g.img[FEED_FG_PRESENT], VK_IMAGE_LAYOUT_GENERAL, g.w, g.h);
  if (g.img[FEED_FG_HUDLESS]) {
    if (haveHud) {
      const VkImageLayout hudL = hud.layout == VK_IMAGE_LAYOUT_GENERAL ? hud.layout : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      Barrier(s, c1, hud, hud.layout, hudL);
      FeedVkBlitImage(&s.vk, c1, hud.image, hudL, g.img[FEED_FG_HUDLESS], VK_IMAGE_LAYOUT_GENERAL, g.w, g.h);
      Barrier(s, c1, hud, hudL, hud.layout);
      g.cHud++;
    } else {
      FeedVkBlitImage(&s.vk, c1, src.image, srcL, g.img[FEED_FG_HUDLESS], VK_IMAGE_LAYOUT_GENERAL, g.w, g.h);
    }
  }
  Barrier(s, c1, src, srcL, src.layout);
  FgOwn(s, c1, FEED_FG_PRESENT, false);
  if (g.img[FEED_FG_HUDLESS]) FgOwn(s, c1, FEED_FG_HUDLESS, false);
  const uint64_t r1 = s.submitted + 1;
  if (s.end(c1) != VK_SUCCESS || !SubmitTimeline(s, c1, g.lastG ? g.out : VK_NULL_HANDLE, g.lastG ? FEED_FG_OUT_GEN(g.lastG) : 0,
                                                 g.in, n, s.retired, r1)) {
    Unstick(s, "frame generation's picture copy was refused by the queue"); return false;
  }
  s.submitted = r1; g.ringValue[k] = r1;
  // 2. 'Q'(n) and 'G'(n) in one write, as the game side writes them (fg_xport.h, FgxWriteQ and FgxWriteG): the identity
  //    camera, the frame message's three values again, the jitter; one generated frame. DISPATCH only behind the submit
  //    above, which signals fgIn = n.
  FeedFgQIvt q = {}; q.tag = 'Q'; q.n = n; q.flags = why;
  const float ident[12] = { 0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f };   // position; up y; right x; forward z
  memcpy(q.cam, ident, sizeof ident);
  q.frame_time_ms = g.frame.frame_time_ms < 1000.0f ? g.frame.frame_time_ms : 0.0f;
  q.camera_near = g.frame.camera_near; q.fov_y_rad = g.frame.fov_y_rad; q.jitter_x = g.frame.jitter_x; q.jitter_y = g.frame.jitter_y;
  FeedFgGIvt gm = {}; gm.tag = 'G'; gm.n = n; gm.peak = 0.0f;
  gm.flags = (withheld ? FEED_FG_G_WITHHELD : FEED_FG_G_DISPATCH) | ((FEED_FG_G_GEN_ONE << FEED_FG_G_GEN_SHIFT) & FEED_FG_G_GEN_MASK);
  unsigned char msg[sizeof q + sizeof gm]; memcpy(msg, &q, sizeof q); memcpy(msg + sizeof q, &gm, sizeof gm);
  g.lastQ = n;   // the next copy-in waits for this prepare (the watchdog releases it if the helper never answers)
  if (!Send(s, msg, sizeof msg, 1000)) { Unstick(s, "frame generation's messages could not be sent"); return false; }
  g.lastG = n; g.pairedN = n; g.gap = false; g.first = false; g.pairs++; g.cPairs++;
  if (withheld) { g.cWithheld++; return false; }
  // 3. GEN into this service's render target behind fgOut >= 2n. Either answer lets it through; the copier asks which.
  if (!BeginCb(s, c2)) return FgOff(s, "a command buffer could not begin");
  FgOwn(s, c2, 1, true);
  const VkImageLayout genL = gen.layout == VK_IMAGE_LAYOUT_GENERAL ? gen.layout : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  Barrier(s, c2, gen, gen.layout, genL);
  FeedVkBlitImage(&s.vk, c2, g.img[1], VK_IMAGE_LAYOUT_GENERAL, gen.image, genL, g.w, g.h);
  Barrier(s, c2, gen, genL, gen.layout);   // dst ALL_COMMANDS: the host's readback, queued after this, waits for the copy
  FgOwn(s, c2, 1, false);
  const uint64_t r2 = s.submitted + 1;
  g.outWait = FEED_FG_OUT_GEN(n);   // before the submit that waits on it: the watchdog may release it
  if (s.end(c2) != VK_SUCCESS || !SubmitTimeline(s, c2, g.out, FEED_FG_OUT_GEN(n), s.retired, r2, VK_NULL_HANDLE, 0)) {
    Unstick(s, "frame generation's copy of the generated frame was refused by the queue"); return false;
  }
  s.submitted = r2; g.ringValue[k] = r2;
  *generated = g.genSurf; *pair = (g.epoch << kFgPairBits) | n;
  return true;
}

uint32_t VCB_ServerFgSwitch(bool on) {
  std::lock_guard<std::mutex> guard(serviceMutex);
  const int was = fgSwitch;
  fgSwitch = on ? 1 : 0;
  char m[400], made[120] = "";
  if (active)
    _snprintf_s(made, sizeof made, _TRUNCATE, " (this service has made %llu pairs, %llu generated frames)",
                (unsigned long long) active->fg.pairs, (unsigned long long) active->fg.allGen);
  if (!on) {
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: switched off in the settings menu%s%s; the upscaler is not affected",
                active && active->fg.engaged ? ", it stops at the next present" : "", made);
    Trace(m); return VCB_FG_SWITCH_LIVE;
  }
  // On: whatever keeps it from running for the rest of this session. A device Reset starts the service again, so the next
  // helper may offer it; the saved setting is what the next launch reads.
  const char* why = nullptr;
  if (active) {
    const State& s = *active;
    if (s.poisoned || s.unstuck) why = "the upscaler stopped in this session";
    else if (!s.fg.wanted) why = "the helper offers no frame generation in this session (its log says why)";
    else if (s.fg.off) why = "it was turned off for this session (a line above says why)";
  }
  if (why) {
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: switched on in the settings menu, but %s: it starts after a restart%s", why, made);
    Trace(m); return VCB_FG_SWITCH_NEXT;
  }
  if (!active)
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: switched on in the settings menu%s; it starts with the upscaler",
                was == 1 ? " (it was on)" : "");
  else
    _snprintf_s(m, sizeof m, _TRUNCATE, "frame generation: switched on in the settings menu; it runs while the game makes %d to %d fps%s",
                active->fg.floorFps, active->fg.ceilFps, made);
  Trace(m); return VCB_FG_SWITCH_LIVE;
}
int VCB_ServerFgAnswer(uint64_t pair) {
  const uint64_t epoch = pair >> kFgPairBits, n = pair & ((1ull << kFgPairBits) - 1);
  int r = -1;
  AcquireSRWLockShared(&fgAnsLock);
  if (epoch && epoch == fgAns.epoch) {
    for (const FgAnsRow& row : fgAnsRows) if (row.n == n) { r = row.v; break; }
    uint64_t v = 0;
    if (r < 0 && fgAns.get && fgAns.out && fgAns.get(fgAns.dev, fgAns.out, &v) == VK_SUCCESS)
      r = v == FEED_FG_OUT_GEN(n) ? 1 : v == FEED_FG_OUT_NONE(n) ? 0 : -1;
  }
  ReleaseSRWLockShared(&fgAnsLock);
  return r;
}
