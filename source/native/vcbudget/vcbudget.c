/* VCBudget 3 - memory helper for the 32-bit edition of Advanced Vice City Next Gen (build 2026.12.16).

Version 3 adds two kinds of help next to the texture budget below, both aimed at the 32-bit address space,
which is what runs out first in this edition (the 2026-12-14 play test fell to 491 MiB free while loading):
- DXVK settings, set before DXVK starts, through DXVK's own DXVK_CONFIG variable: fewer shader-compiler
  threads, and no second, optimised copy of every pipeline compiled in the background. Both cut the address
  space DXVK and the driver use while a district loads. A DXVK_CONFIG the player set keeps its own keys.
- An address-space reserve (guard_policy.h): one contiguous block reserved at start, released when space
  runs low, so the game and driver get a large unbroken gap exactly then.


GTA IV's quality table holds streaming near 1,070 MiB at High, which is too little for this city: parts
of it unload in view. The 64-bit edition raises that limit from VCRender, because its graphics driver
lives in another process. Here the driver, DXVK and the game share one 32-bit address space, so a fixed
raise is either too small or too much. This plugin measures the space and moves the raise in steps
(budget_policy.h): up while there is room, down one step at a time when it gets tight, and to nothing in
an emergency. Stepping down matters: dropping the whole raise at once makes the engine throw out that
much of the visible city in one go, which version 1 did.

It redirects the 13 calls to the engine's "video memory available" routine (0x427E40) and nothing else.
If another plugin already redirected them, it leaves them alone. Addresses are link-time; vc_image.c
finds GTAIV.exe 1.2.0.59 wherever Windows put it.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../vccore/vc_image.h"
#include "budget_policy.h"
#include "guard_policy.h"

float vcrBudgetExtra = 0.0f;
uintptr_t vcrAvailTarget = 0x427E40;
void vcrAvailWrap(void);

__asm__(
  ".text\n"
  ".globl _vcrAvailWrap\n"
  ".p2align 4\n"
  "_vcrAvailWrap:\n"
  "  cmpl $0, 4(%esp)\n"
  "  jne 1f\n"
  "  subl $8, %esp\n"
  "  movss %xmm2, (%esp)\n"
  "  pushl $0\n"
  "  calll *_vcrAvailTarget\n"
  "  movss (%esp), %xmm0\n"
  "  mulss _vcrBudgetExtra, %xmm0\n"
  "  xorps %xmm1, %xmm1\n"
  "  maxss %xmm1, %xmm0\n"
  "  cvttss2si %xmm0, %ecx\n"
  "  addl %ecx, %eax\n"
  "  adcl $0, %edx\n"
  "  addl $8, %esp\n"
  "  retl $4\n"
  "1:\n"
  "  jmpl *_vcrAvailTarget\n"
);

static const uintptr_t kAvail = 0x427E40;
static const uint8_t kAvailHead[12] = {0x83, 0xEC, 0x60, 0x83, 0x7C, 0x24, 0x64, 0x00, 0x53, 0x55, 0x56, 0x57};
static const uintptr_t kSites[13] = {
  0x4276C5, 0x427762, 0x428B63, 0x429153, 0x4291AF, 0x4294B1, 0x429536,
  0x429750, 0x429797, 0x42984E, 0x42989A, 0x429D6A, 0x429DB9
};

static HMODULE g_module;
static BudgetPolicy g_policy;
static GuardPolicy g_guardPolicy;
static GuardState g_guard;
static void *g_reserve;      /* the reserved block, or NULL */
static int g_reserveMiB;     /* its size from VCBudget.ini (Memory/ReserveMiB) */
static char g_startNote[300]; /* what DllMain did, logged once the log exists */
static wchar_t g_logPath[MAX_PATH];
static wchar_t g_iniPath[MAX_PATH];

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void logline(const char *text) {
  FILE *f = _wfopen(g_logPath, L"ab");
  if (!f) return;
  SYSTEMTIME st; GetLocalTime(&st);
  fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u %s\r\n",
          st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, text);
  fclose(f);
}

static int readable(uintptr_t a, size_t n) {
  MEMORY_BASIC_INFORMATION mi;
  if (!VirtualQuery((void *) a, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
  if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return 0;
  if (!(mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return 0;
  return a + n <= (uintptr_t) mi.BaseAddress + mi.RegionSize;
}

static uintptr_t callTarget(uintptr_t site) {
  int32_t rel;
  memcpy(&rel, (const void *) (site + 1), 4);
  return site + 5 + (uintptr_t) rel;
}

/* A growing view of one /proc file. The buffer is kept between samples, so measuring memory does not
   itself churn the address space it measures. */
static const char *g_proc = "Z:\\proc";   /* the test points this at a prepared copy */
static char *g_buf;
static size_t g_cap;

static size_t readFile(const char *path) {
  HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
  if (f == INVALID_HANDLE_VALUE) return 0;
  size_t len = 0;
  for (;;) {
    DWORD n = 0;
    if (g_cap - len < 65537) {
      size_t cap = g_cap ? g_cap * 2 : 1u << 19;
      char *grown = cap <= (8u << 20) ? (char *) realloc(g_buf, cap) : NULL;
      if (!grown) { len = 0; break; }   /* a cut-off list would report space that is not free */
      g_buf = grown;
      g_cap = cap;
    }
    if (!ReadFile(f, g_buf + len, 65536, &n, NULL) || n == 0) break;
    len += n;
  }
  CloseHandle(f);
  if (g_buf && g_cap) g_buf[len] = 0;
  return len;
}

static const char *baseName(const char *path) {
  const char *name = path;
  for (; *path; path++) if (*path == '\\' || *path == '/') name = path + 1;
  return name;
}

typedef struct { uint64_t from, to; } Span;

/* What Linux has in use below 4 GiB, from /proc/PID/maps, sorted by address. Written over g_buf (a line is
   always longer than a Span). Memory with no access and no file is left out: Wine 11 holds all of its own
   free space that way, and VirtualQuery already knows about it. Returns the count, or -1 if the file is
   unreadable or lacks this plugin's own address: another program's list must never be taken for ours. */
static int readMaps(unsigned long pid) {
  const uint64_t top = 0x100000000ull, self = (uintptr_t) &g_buf;
  char path[64];
  snprintf(path, sizeof path, "%s\\%lu\\maps", g_proc, pid);
  if (!readFile(path)) return -1;
  int count = 0, ours = 0;
  for (char *line = g_buf; line && *line; ) {
    char *next = strchr(line, '\n'), *end;
    if (next) *next++ = 0;
    uint64_t a = strtoull(line, &end, 16), b = *end == '-' ? strtoull(end + 1, &end, 16) : 0;
    if (b > a && a < top) {
      if (self >= a && self < b) ours = 1;
      if (strncmp(end, " ---", 4) != 0 || strchr(end, '/')) {
        Span span = {a, b < top ? b : top};
        memcpy(g_buf + count++ * sizeof span, &span, sizeof span);
      }
    }
    line = next;
  }
  return ours ? count : -1;
}

/* This process's Linux id, or 0. /proc/self would be the Wine server, so the list is searched for a
   process whose program (its first argument, not any argument) is this executable. */
static unsigned long findPid(void) {
  char exe[MAX_PATH];
  if (!GetModuleFileNameA(NULL, exe, MAX_PATH)) return 0;
  const char *name = baseName(exe);
  WIN32_FIND_DATAA fd;
  HANDLE find = FindFirstFileA("Z:\\proc\\*", &fd);
  if (find == INVALID_HANDLE_VALUE) return 0;
  unsigned long found = 0;
  do {
    if (fd.cFileName[0] < '0' || fd.cFileName[0] > '9') continue;
    char path[64];
    snprintf(path, sizeof path, "Z:\\proc\\%.20s\\cmdline", fd.cFileName);
    if (!readFile(path) || _stricmp(baseName(g_buf), name) != 0) continue;
    unsigned long pid = strtoul(fd.cFileName, NULL, 10);
    if (readMaps(pid) >= 0) found = pid;
  } while (!found && FindNextFileA(find, &fd));
  FindClose(find);
  return found;
}

/* Free 32-bit address space: what VirtualQuery calls free, less what Linux has there. Wine does not know
   about the memory its host's graphics driver maps, and Linux does not know which of Wine's reservations
   are free, so under Wine and Proton both are needed. Returns 1 when the Linux side was read. */
static int addressRoom(uint64_t *unmapped, uint64_t *gap) {
  static unsigned long pid;
  static int tries;
  int count = -1, at = 0;
  *unmapped = *gap = 0;
  if (GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version")) {
    if (!pid && tries < 5) {
      tries++;
      pid = findPid();
    }
    if (pid && (count = readMaps(pid)) < 0) pid = 0;
  }
  MEMORY_BASIC_INFORMATION mi;
  uintptr_t p = 0x10000;
  while (p < 0xFFFF0000u && VirtualQuery((void *) p, &mi, sizeof mi)) {
    uint64_t from = (uintptr_t) mi.BaseAddress, to = from + mi.RegionSize;
    if (to <= p) break;
    if (mi.State == MEM_FREE) {
      for (uint64_t pos = from; pos < to; ) {
        Span used = {to, to};
        while (at < count) {
          memcpy(&used, g_buf + at * sizeof used, sizeof used);
          if (used.to > pos) break;
          at++;
          used.from = used.to = to;
        }
        uint64_t end = used.from < to ? used.from : to;
        if (end > pos) {
          *unmapped += end - pos;
          if (end - pos > *gap) *gap = end - pos;
        }
        pos = used.to > pos && used.from < to ? used.to : to;
      }
    }
    if (to > 0xFFFF0000u) break;
    p = (uintptr_t) to;
  }
  return count >= 0;
}

static int freeRamMiB(void) {
  MEMORYSTATUSEX ms;
  ms.dwLength = sizeof ms;
  if (!GlobalMemoryStatusEx(&ms)) return 0;
  uint64_t mib = ms.ullAvailPhys >> 20;
  return mib > 0x7FFFFFFF ? 0x7FFFFFFF : (int) mib;
}

/* Reserve the block from the top of the space, away from where the heaps grow. Nothing is committed. */
static int takeReserve(int mib) {
  if (g_reserve || mib <= 0) return g_reserve != NULL;
  g_reserve = VirtualAlloc(NULL, (SIZE_T) mib << 20, MEM_RESERVE | MEM_TOP_DOWN, PAGE_NOACCESS);
  return g_reserve != NULL;
}

static void dropReserve(void) {
  if (g_reserve) VirtualFree(g_reserve, 0, MEM_RELEASE);
  g_reserve = NULL;
}

/* "key = value" pairs for DXVK, added to DXVK_CONFIG only where the player has not set the key. */
static int dxvkSettings(char *note, size_t noteLen) {
  int threads = (int) GetPrivateProfileIntW(L"DXVK", L"CompilerThreads", 0, g_iniPath);
  int optimised = (int) GetPrivateProfileIntW(L"DXVK", L"OptimizedPipelines", 0, g_iniPath);
  if (threads < 0 && optimised) { snprintf(note, noteLen, "DXVK settings off in VCBudget.ini"); return 0; }
  if (threads == 0) {   /* a third of the processor threads, 2 to 4 */
    SYSTEM_INFO si; GetSystemInfo(&si);
    threads = clampi((int) si.dwNumberOfProcessors / 3, 2, 4);
  }
  char have[1024] = "", add[256] = "";
  DWORD n = GetEnvironmentVariableA("DXVK_CONFIG", have, sizeof have);
  if (n >= sizeof have) { snprintf(note, noteLen, "DXVK_CONFIG is set and too long to extend; left alone"); return 0; }
  if (threads > 0 && !strstr(have, "dxvk.numCompilerThreads"))
    snprintf(add + strlen(add), sizeof add - strlen(add), "dxvk.numCompilerThreads = %d; ", threads);
  if (!optimised && !strstr(have, "dxvk.enableGraphicsPipelineLibrary"))
    snprintf(add + strlen(add), sizeof add - strlen(add), "dxvk.enableGraphicsPipelineLibrary = True; ");
  if (!add[0]) { snprintf(note, noteLen, "DXVK_CONFIG already sets these keys; left alone"); return 0; }
  char all[1400];
  snprintf(all, sizeof all, "%s%s%s", have, (n && have[n - 1] != ';') ? "; " : "", add);
  if (!SetEnvironmentVariableA("DXVK_CONFIG", all)) { snprintf(note, noteLen, "could not set DXVK_CONFIG"); return 0; }
  snprintf(note, noteLen, "DXVK_CONFIG: %s", all);
  return 1;
}

static void setExtra(int mib) { vcrBudgetExtra = (float) mib * 1048576.0f; }

static DWORD WINAPI watchThread(void *unused) {
  (void) unused;
  BudgetState state = {g_policy.start, 0};
  int logged = state.extra, low = 0x7FFFFFFF;
  DWORD loggedAt = GetTickCount();
  for (;;) {
    /* Look more often when space is short, because loading a district takes about a second. */
    Sleep(low < g_policy.growFree ? 1000 : 2000);
    uint64_t un = 0, gap = 0;
    addressRoom(&un, &gap);
    int act = guard_next(&g_guardPolicy, &g_guard, (int) (un >> 20), (int) (gap >> 20));
    if (act != GUARD_KEEP) {
      int before = (int) (un >> 20), beforeGap = (int) (gap >> 20);
      if (act == GUARD_RELEASE) { dropReserve(); g_guard.held = 0; }
      else if (takeReserve(g_reserveMiB)) { g_guard.held = 1; g_guard.rearms++; }
      addressRoom(&un, &gap);
      char line[200];
      snprintf(line, sizeof line, "[reserve] %s %d MiB: free %d -> %d MiB, largest gap %d -> %d MiB",
               act == GUARD_RELEASE ? "released" : (g_guard.held ? "taken again" : "could not take"),
               g_reserveMiB, before, (int) (un >> 20), beforeGap, (int) (gap >> 20));
      logline(line);
    }
    low = (int) (un >> 20);
    int extra = budget_next(&g_policy, &state, low, (int) (gap >> 20), freeRamMiB());
    setExtra(extra);
    /* Log reaching either end, and other moves at most once a minute, so a long session keeps a small log. */
    if (extra != logged && (extra == 0 || extra == g_policy.max || GetTickCount() - loggedAt > 60000)) {
      char line[180];
      snprintf(line, sizeof line, "[budget] extra %d -> %d MiB (free %d MiB, largest gap %d MiB)",
               logged, extra, low, (int) (gap >> 20));
      logline(line);
      logged = extra;
      loggedAt = GetTickCount();
    }
  }
  return 0;
}

static int patchSites(char *why, size_t whyLen) {
  if (!vc_img_eq(kAvail, kAvailHead, sizeof kAvailHead)) {
    snprintf(why, whyLen, "routine at 0x427E40 is not GTA IV 1.2.0.59 yet");
    return 0;
  }
  const uintptr_t wrap = (uintptr_t) &vcrAvailWrap, avail = VC_VA(kAvail);
  for (int i = 0; i < 13; i++) {
    /* stock: CALL 0x427E40 (a relative call: the same bytes at any base) */
    uint8_t stock[5] = {0xE8};
    int32_t rel = (int32_t) (kAvail - (kSites[i] + 5));
    memcpy(stock + 1, &rel, 4);
    if (vc_img_eq(kSites[i], stock, sizeof stock)) continue;
    uintptr_t s = VC_VA(kSites[i]);
    if (!readable(s, 5) || *(const uint8_t *) s != 0xE8) {
      snprintf(why, whyLen, "0x%X is not a call", (unsigned) kSites[i]);
      return -1;
    }
    uintptr_t t = callTarget(s);
    if (t != wrap) {   /* ours already (a second patchSites) is fine; anything else is another plugin's */
      snprintf(why, whyLen, "call at 0x%X already goes to 0x%X", (unsigned) kSites[i], (unsigned) VC_LINK(t));
      return -2;
    }
  }
  vcrAvailTarget = avail;
  for (int i = 0; i < 13; i++) {
    uintptr_t s = VC_VA(kSites[i]);
    DWORD old = 0;
    if (!VirtualProtect((void *) (s + 1), 4, PAGE_EXECUTE_READWRITE, &old)) {
      snprintf(why, whyLen, "VirtualProtect 0x%X failed %lu", (unsigned) s, GetLastError());
      return -4;
    }
    InterlockedExchange((volatile LONG *) (s + 1), (LONG) (wrap - (s + 5)));
    DWORD ignored = 0;
    VirtualProtect((void *) (s + 1), 4, old, &ignored);
  }
  FlushInstructionCache(GetCurrentProcess(), (void *) VC_VA(kSites[0]), kSites[12] + 5 - kSites[0]);
  return 1;
}

/* VCRender applies this same raise from its own ini when it is the renderer.
   Alphabetical load would let this ASI win and leave the 64-bit build at +256. */
static int vcrenderOwnsBudget(void) {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(g_module, path, MAX_PATH);
  wchar_t *slash = wcsrchr(path, L'\\');
  if (slash) *(slash + 1) = 0;
  wchar_t asi[MAX_PATH], ini[MAX_PATH];
  _snwprintf(asi, MAX_PATH, L"%lsVCRender.asi", path);
  _snwprintf(ini, MAX_PATH, L"%lsVCRender.ini", path);
  if (GetFileAttributesW(asi) == INVALID_FILE_ATTRIBUTES) return 0;
  return GetPrivateProfileIntW(L"VCRender", L"Enabled", 0, ini) != 0;
}

static int setting(const wchar_t *key, int standard, int lo, int hi) {
  return clampi((int) GetPrivateProfileIntW(L"Streaming", key, standard, g_iniPath), lo, hi);
}

/* The texture budget stays at the game's value; only the reserve (if held) keeps being watched. */
static DWORD reserveOnly(const char *why) {
  logline(why);
  g_policy.max = g_policy.start = 0;
  if (g_reserve) CloseHandle(CreateThread(NULL, 0, watchThread, NULL, 0, NULL));
  return 0;
}

static DWORD WINAPI installThread(void *unused) {
  (void) unused;
  if (g_startNote[0]) logline(g_startNote);
  if (vcrenderOwnsBudget()) {
    dropReserve();
    logline("[budget] VCRender is enabled; it owns the texture budget");
    return 0;
  }
  g_policy.step = 64;
  g_policy.growRam = 1024;
  g_policy.max = setting(L"MaxTextureMiB", 512, 0, 1024);
  g_policy.start = setting(L"StartTextureMiB", 256, 0, g_policy.max);
  g_policy.stopFree = setting(L"StopAddressMiB", 450, 256, 2048);
  g_policy.stopGap = setting(L"StopGapMiB", 128, 64, 1024);
  g_policy.lowFree = setting(L"LowAddressMiB", 700, g_policy.stopFree, 2048);
  g_policy.lowGap = setting(L"LowGapMiB", 250, g_policy.stopGap, 1024);
  /* At least two steps between giving back and growing, or the two would chase each other. */
  g_policy.growFree = setting(L"GrowAddressMiB", 1100, g_policy.lowFree + 2 * g_policy.step, 4096);
  g_policy.growGap = setting(L"GrowGapMiB", 400, g_policy.lowGap + 2 * g_policy.step, 4096);
  g_guardPolicy = guard_policy(g_reserve ? g_reserveMiB : 0, g_policy.lowFree, g_policy.lowGap,
                               g_policy.growFree, g_policy.growGap);
  g_guard.held = g_reserve != NULL;
  char line[260];
  if (!vc_img_ok()) {
    snprintf(line, sizeof line, "[budget] not GTAIV.exe 1.2.0.59 (%s); texture budget unchanged", vc_img_status());
    return reserveOnly(line);
  }
  snprintf(line, sizeof line, "[budget] %s", vc_img_status());
  logline(line);
  if (g_policy.max == 0) return reserveOnly("[budget] MaxTextureMiB=0; the game's own texture budget applies");
  char why[160] = "";
  int r = 0;
  for (int try = 0; try < 120; try++) {
    r = patchSites(why, sizeof why);
    if (r != 0) break;
    Sleep(500);
  }
  if (r != 1) {
    snprintf(line, sizeof line, "[budget] texture budget left at the game's own value: %s", why);
    return reserveOnly(line);
  }
  uint64_t un = 0, gap = 0;
  int linuxView = addressRoom(&un, &gap);
  if ((int) (un >> 20) < g_policy.lowFree || (int) (gap >> 20) < g_policy.lowGap) g_policy.start = 0;
  setExtra(g_policy.start);
  snprintf(line, sizeof line,
           "[budget] VCBudget 3: extra %d MiB, up to %d (13 calls). Free %d MiB, largest gap %d MiB (%s); reserve %d MiB %s",
           g_policy.start, g_policy.max, (int) (un >> 20), (int) (gap >> 20),
           linuxView ? "Windows and Linux view" : "Windows view", g_reserveMiB, g_reserve ? "held" : "off");
  logline(line);
  CloseHandle(CreateThread(NULL, 0, watchThread, NULL, 0, NULL));
  return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
  (void) reserved;
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  DisableThreadLibraryCalls(inst);
  g_module = inst;
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(inst, path, MAX_PATH);
  wchar_t *slash = wcsrchr(path, L'\\');
  if (slash) *(slash + 1) = 0;
  _snwprintf(g_iniPath, MAX_PATH, L"%lsVCBudget.ini", path);
  _snwprintf(g_logPath, MAX_PATH, L"%lsVCBudget.log", path);
  DeleteFileW(g_logPath);
  /* Both run here, before the game creates its Direct3D device: DXVK reads DXVK_CONFIG when it starts, and the
     reserve has to be taken while the space is still in one piece. Neither commits memory. */
  char dx[220] = "";
  dxvkSettings(dx, sizeof dx);
  g_reserveMiB = clampi((int) GetPrivateProfileIntW(L"Memory", L"ReserveMiB", 256, g_iniPath), 0, 512);
  int held = takeReserve(g_reserveMiB);
  snprintf(g_startNote, sizeof g_startNote, "[start] %s; reserve %d MiB %s", dx, g_reserveMiB,
           g_reserveMiB ? (held ? "taken" : "could not be taken") : "off");
  if (!held) g_reserveMiB = 0;
  CloseHandle(CreateThread(NULL, 0, installThread, NULL, 0, NULL));
  return TRUE;
}
