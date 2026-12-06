/* 32-bit texture-budget raise for Vice City on GTA IV CE 1.2.0.59.

VCRender's budgetStart() is what used to add ExtraTextureMiB. The public 32-bit
build does not load VCRender, so the engine stays on the quality-table cap
(about 1,070 MiB at High) and the world unloads into the void. This ASI does
only that raise, inside the game process, and turns it off if the 32-bit
address space runs low. It does not start a renderer, an upscaler, or snow.

If the 13 call sites already point somewhere else (VCRender got there first),
this leaves them alone so the extra is not added twice.

2026-12-06: the addresses below are link-time. Windows loads GTAIV.exe 1.2.0.59 at
a random base (ASLR), from Steam or the Rockstar launcher alike, and this plugin
used to refuse any base but 0x400000 (and any file name but GTAIV.exe), so it only
ran under Wine/Proton. vc_image.c (shared with VCCore) now finds the game wherever
it is; the identity check is the executable's header, not its name or address.
*/
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../vccore/vc_image.h"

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
static int g_extraMiB = 256;
static int g_lowMiB = 600;
static int g_lowGapMiB = 200;
static volatile LONG g_open;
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

/* Linux view of this Wine process. VirtualQuery misses the driver mappings. */
static int addressRoom(uint64_t *unmapped, uint64_t *gap) {
  *unmapped = 0;
  *gap = 0;
  char exe[MAX_PATH];
  GetModuleFileNameA(NULL, exe, MAX_PATH);
  const char *name = strrchr(exe, '\\');
  name = name ? name + 1 : exe;
  WIN32_FIND_DATAA fd;
  HANDLE find = FindFirstFileA("Z:\\proc\\*", &fd);
  unsigned long pid = 0;
  if (find != INVALID_HANDLE_VALUE) {
    do {
      if (fd.cFileName[0] < '0' || fd.cFileName[0] > '9') continue;
      char path[80];
      snprintf(path, sizeof path, "Z:\\proc\\%s\\cmdline", fd.cFileName);
      HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
      if (f == INVALID_HANDLE_VALUE) continue;
      char buf[1024]; DWORD n = 0;
      if (!ReadFile(f, buf, sizeof buf - 1, &n, NULL)) n = 0;
      CloseHandle(f);
      buf[n] = 0;
      for (DWORD i = 0; i < n; i++) if (!buf[i]) buf[i] = ' ';
      if (strstr(buf, name) && !strstr(buf, "wineserver")) {
        unsigned long got = strtoul(fd.cFileName, NULL, 10);
        if (got > pid) pid = got;
      }
    } while (FindNextFileA(find, &fd));
    FindClose(find);
  }
  if (pid) {
    char mp[80];
    snprintf(mp, sizeof mp, "Z:\\proc\\%lu\\maps", pid);
    HANDLE f = CreateFileA(mp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) {
      size_t cap = 1 << 20, len = 0;
      char *buf = (char *) malloc(cap);
      /* A failed grow must keep the old block. A truncated maps file would
         under-count free space, so that path falls through to VirtualQuery. */
      int complete = buf != NULL;
      while (complete) {
        DWORD n = 0;
        if (len + 65536 > cap) {
          char *grown = (char *) realloc(buf, cap * 2);
          if (!grown) { complete = 0; break; }
          buf = grown;
          cap *= 2;
        }
        if (!ReadFile(f, buf + len, 65536, &n, NULL) || n == 0) break;
        len += n;
      }
      CloseHandle(f);
      if (!complete) free(buf);
      else {
        buf[len < cap ? len : cap - 1] = 0;
        const uint64_t top = 0x100000000ull;
        uint64_t prev = 0x10000;
        for (char *line = buf; line && *line; ) {
          char *next = strchr(line, '\n');
          if (next) *next++ = 0;
          char *dash = strchr(line, '-');
          if (dash) {
            uint64_t a = strtoull(line, NULL, 16), b = strtoull(dash + 1, NULL, 16);
            if (a < top) {
              if (b > top) b = top;
              if (a > prev) {
                uint64_t g = a - prev;
                *unmapped += g;
                if (g > *gap) *gap = g;
              }
              if (b > prev) prev = b;
            }
          }
          line = next;
        }
        free(buf);
        return 1;
      }
    }
  }
  MEMORY_BASIC_INFORMATION mi;
  uintptr_t p = 0x10000;
  while (p < 0xFFFF0000u && VirtualQuery((void *) p, &mi, sizeof mi)) {
    if (mi.State == MEM_FREE) {
      *unmapped += mi.RegionSize;
      if (mi.RegionSize > *gap) *gap = mi.RegionSize;
    }
    uintptr_t next = (uintptr_t) mi.BaseAddress + mi.RegionSize;
    if (next <= p) break;
    p = next;
  }
  return 0;
}

static void setOpen(int on) {
  InterlockedExchange(&g_open, on ? 1 : 0);
  vcrBudgetExtra = on ? (float) ((double) g_extraMiB * 1048576.0) : 0.0f;
}

static DWORD WINAPI watchThread(void *unused) {
  (void) unused;
  const uint64_t lowB = (uint64_t) g_lowMiB << 20;
  const uint64_t gapB = (uint64_t) g_lowGapMiB << 20;
  const uint64_t reopenB = lowB + (256ull << 20);
  const uint64_t reopenGapB = gapB + (128ull << 20);
  for (;;) {
    Sleep(2000);
    uint64_t un = 0, gap = 0;
    addressRoom(&un, &gap);
    if (g_open && (un < lowB || gap < gapB)) {
      setOpen(0);
      char line[180];
      snprintf(line, sizeof line, "[budget] address space low: %llu MiB unmapped, gap %llu MiB; extra OFF",
               (unsigned long long) (un >> 20), (unsigned long long) (gap >> 20));
      logline(line);
    } else if (!g_open && un >= reopenB && gap >= reopenGapB) {
      setOpen(1);
      char line[180];
      snprintf(line, sizeof line, "[budget] address space recovered: %llu MiB unmapped, gap %llu; extra ON +%d MiB",
               (unsigned long long) (un >> 20), (unsigned long long) (gap >> 20), g_extraMiB);
      logline(line);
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

static DWORD WINAPI installThread(void *unused) {
  (void) unused;
  if (vcrenderOwnsBudget()) {
    logline("[budget] VCRender is enabled; it owns the texture budget");
    return 0;
  }
  if (!vc_img_ok()) {
    char line[260];
    snprintf(line, sizeof line, "[budget] not GTAIV.exe 1.2.0.59 (%s); texture budget unchanged", vc_img_status());
    logline(line);
    return 0;
  }
  {
    char line[260];
    snprintf(line, sizeof line, "[budget] %s", vc_img_status());
    logline(line);
  }
  g_extraMiB = clampi((int) GetPrivateProfileIntW(L"Streaming", L"ExtraTextureMiB", 256, g_iniPath), 0, 1024);
  g_lowMiB = clampi((int) GetPrivateProfileIntW(L"Streaming", L"LowAddressMiB", 600, g_iniPath), 256, 2048);
  g_lowGapMiB = clampi((int) GetPrivateProfileIntW(L"Streaming", L"LowGapMiB", 200, g_iniPath), 64, 1024);
  if (g_extraMiB <= 0) {
    logline("[budget] ExtraTextureMiB=0; the game's own texture budget applies");
    return 0;
  }
  char why[160] = "";
  int r = 0;
  for (int try = 0; try < 120; try++) {
    r = patchSites(why, sizeof why);
    if (r != 0) break;
    Sleep(500);
  }
  if (r != 1) {
    char line[220];
    snprintf(line, sizeof line, "[budget] texture budget left at the game's own value: %s", why);
    logline(line);
    return 0;
  }
  setOpen(1);
  uint64_t un = 0, gap = 0;
  int linuxView = addressRoom(&un, &gap);
  char line[280];
  snprintf(line, sizeof line,
           "[budget] texture budget raised by %d MiB (13 calls). Off below %d MiB unmapped or a %d MiB gap. Now %llu / gap %llu (%s)",
           g_extraMiB, g_lowMiB, g_lowGapMiB,
           (unsigned long long) (un >> 20), (unsigned long long) (gap >> 20),
           linuxView ? "linux" : "virtualquery");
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
  CloseHandle(CreateThread(NULL, 0, installThread, NULL, 0, NULL));
  return TRUE;
}
