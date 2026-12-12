/* VCCpuFix (VCCore module, Claude 2026-12-02): the two CPU fixes of Mjolnir_IV v3.9 (llamacomma, MIT licence),
 * which replaced the separate Mjolnir_IV.asi in the plugin consolidation. Same patches, same addresses, same bytes;
 * Mjolnir's 10-second read-only "state dump" log is not carried over (it changed nothing). GTAIV.exe on disk is never
 * touched: both patches are made in memory when VCCore loads, like every other VCCore hook.
 *
 * Fix 1 - thread affinity. CE pins the calling thread to CPU 0:
 *     0x59D3A0  56                 push esi
 *     0x59D3A1  6A 01              push 1
 *     0x59D3A3  8B F1              mov esi, ecx
 *     0x59D3A5  FF 15 90 31 E7 00  call [GetCurrentThread]      (IAT 0xE73190)
 *     0x59D3AB  50                 push eax
 *     0x59D3AC  FF 15 D4 32 E7 00  call [SetThreadAffinityMask] (IAT 0xE732D4)
 *   The two pushes and two calls become NOPs (mov esi, ecx stays): the thread may run on any core.
 *
 * Fix 2 - busy-wait. A wait loop spins on a flag with no yield:
 *     0x D97360  8B CE / E8 ..      mov ecx, esi / call 0xD96830     (loop top)
 *     ...                           push 2000 / call 0x403EF0 / call 0x4C4450 / test al, al / je 0xD97386
 *     0x D9737D  80 BE 34 0C 00 00 00  cmp byte [esi+0xC34], 0
 *     0x D97384  74 DA              je 0xD97360                     (spin)
 *     0x D97386  8B CE ...          (exit)
 *   The cmp/je (9 bytes) become a jmp to vccpu_wait plus 4 NOPs; vccpu_wait repeats the compare and, before each
 *   spin, calls SwitchToThread through the game's own import (IAT 0xE731BC), exactly as Mjolnir's 25-byte cave did -
 *   here the cave is ordinary code in VCCore rather than a VirtualAlloc'd page.
 *
 * Every byte is checked first. Already patched (Mjolnir_IV.asi present, or loaded first) -> logged and left alone.
 * 2026-12-06: the addresses above are link-time; GTAIV.exe is found wherever Windows loaded it (vc_image.c). The
 * original bytes are compared with the loader's relocation fixups taken back out (both IAT operands are fixups);
 * patched bytes, ours or Mjolnir's, are compared as they are in memory. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../common/startup_log.h"
#include "vc_image.h"

static char cf_log[MAX_PATH];
static void cf_logf(const char *fmt, ...) { va_list a; va_start(a, fmt); vc_log_v(cf_log, "cpu: ", fmt, a); va_end(a); }
static int cf_readable(uintptr_t a, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return a + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
#ifdef CF1_SITE                 /* t_cpufix.c defines the sites: a test build */
#define CF_TEST 1
#endif
#ifndef CF_TEST                 /* the real game: link-time addresses through vc_image.c */
static int cf_eq(uintptr_t a, const unsigned char *b, size_t n) { return vc_img_eq(a, b, n); }        /* original code */
static int cf_raw_eq(uintptr_t a, const unsigned char *b, size_t n) { return vc_img_raw_eq(a, b, n); } /* patched code */
#define CF_LIVE(a) VC_VA(a)
#else                           /* t_cpufix.c lays the real bytes out in its own buffers */
static int cf_eq(uintptr_t a, const unsigned char *b, size_t n) { return cf_readable(a, n) && !memcmp((const void *)a, b, n); }
#define cf_raw_eq cf_eq
#define CF_LIVE(a) (a)
#endif
static int cf_write(uintptr_t a, const unsigned char *b, size_t n) {
    a = CF_LIVE(a);
    DWORD old;
    if (!VirtualProtect((void *)a, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy((void *)a, b, n);
    VirtualProtect((void *)a, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)a, n);
    return 1;
}

#ifndef CF1_SITE                /* t_cpufix.c lays the real bytes out in its own buffers */
#define CF1_SITE 0x59D3A0u
#define CF2_TOP  0xD97360u
#define CF2_IAT_SWITCH 0xE731BCu
#endif
#define CF2_SITE (CF2_TOP + 0x1Du)
#define CF2_EXIT (CF2_TOP + 0x26u)

/* ---- fix 1 ---- */
static const unsigned char cf1_orig[18] = { 0x56, 0x6A, 0x01, 0x8B, 0xF1, 0xFF, 0x15, 0x90, 0x31, 0xE7, 0x00,
                                            0x50, 0xFF, 0x15, 0xD4, 0x32, 0xE7, 0x00 };
static const unsigned char cf1_new[18]  = { 0x56, 0x90, 0x90, 0x8B, 0xF1, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
                                            0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
static void cf_fix1(void) {
    if (cf_raw_eq(CF1_SITE, cf1_new, sizeof cf1_new)) { cf_logf("fix 1 (no CPU-0 thread pin): already applied"); return; }
    if (!cf_eq(CF1_SITE, cf1_orig, sizeof cf1_orig)) { cf_logf("fix 1 (no CPU-0 thread pin): code at %08X not as expected - skipped", CF1_SITE); return; }
    cf_logf(cf_write(CF1_SITE, cf1_new, sizeof cf1_new) ? "fix 1 applied: the game no longer pins its thread to CPU 0"
                                                        : "fix 1: could not write at %08X", CF1_SITE);
}

/* ---- fix 2 ---- */
__attribute__((used)) uintptr_t vccpu_top __asm__("vccpu_top");      /* set by cf_fix2 before the jump is written */
__attribute__((used)) uintptr_t vccpu_exit __asm__("vccpu_exit");
__attribute__((used)) uintptr_t vccpu_switch __asm__("vccpu_switch");
__attribute__((naked)) void vccpu_wait(void) __asm__("vccpu_wait");
__attribute__((naked)) void vccpu_wait(void) {
    __asm__ volatile(
        "cmpb $0, 0xC34(%esi)\n\t"         /* the game's own test */
        "jne 1f\n\t"
        "movl vccpu_switch, %eax\n\t"
        "call *(%eax)\n\t"                 /* SwitchToThread() through the game's import, as Mjolnir */
        "jmp *vccpu_top\n"                 /* spin: back to the loop top */
        "1:\n\t"
        "jmp *vccpu_exit\n\t");
}
static const unsigned char cf2_orig[9] = { 0x80, 0xBE, 0x34, 0x0C, 0x00, 0x00, 0x00, 0x74, 0xDA };
static void cf_fix2(void) {
    const unsigned char ctx[] = { 0x8B, 0xCE, 0xE8, 0xC9, 0xF4, 0xFF, 0xFF };          /* loop top, for the jump targets */
    const unsigned char tail[] = { 0x8B, 0xCE, 0xE8, 0xA3, 0xF4, 0xFF, 0xFF };         /* exit */
    if (cf_readable(CF_LIVE(CF2_SITE), 9) && *(const unsigned char *)CF_LIVE(CF2_SITE) == 0xE9) { cf_logf("fix 2 (yielding wait loop): already patched (Mjolnir?) - left alone"); return; }
    if (!cf_eq(CF2_SITE, cf2_orig, sizeof cf2_orig) || !cf_eq(CF2_TOP, ctx, sizeof ctx) || !cf_eq(CF2_EXIT, tail, sizeof tail) ||
        !cf_readable(CF_LIVE(CF2_IAT_SWITCH), 4) ||
        *(void *const *)CF_LIVE(CF2_IAT_SWITCH) != (void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "SwitchToThread")) {
        cf_logf("fix 2 (yielding wait loop): code at %08X not as expected - skipped", CF2_SITE); return;
    }
    vccpu_top = CF_LIVE(CF2_TOP); vccpu_exit = CF_LIVE(CF2_EXIT); vccpu_switch = CF_LIVE(CF2_IAT_SWITCH);
    unsigned char jmp[9] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
    int32_t rel = (int32_t)((uintptr_t)vccpu_wait - (CF_LIVE(CF2_SITE) + 5)); memcpy(jmp + 1, &rel, 4);
    cf_logf(cf_write(CF2_SITE, jmp, sizeof jmp) ? "fix 2 applied: the wait loop at %08X yields (SwitchToThread)"
                                                : "fix 2: could not write at %08X", CF2_SITE);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    char dir[MAX_PATH]; DWORD n = GetModuleFileNameA(inst, dir, MAX_PATH);
    char *slash = (n && n < MAX_PATH) ? strrchr(dir, '\\') : NULL; if (!slash) return TRUE;
    *slash = 0; snprintf(cf_log, sizeof cf_log, "%s\\VCCore.log", dir);
#ifndef CF_TEST
    if (!vc_img_ok()) { cf_logf("not GTAIV.exe CE 1.2.0.59 - CPU fixes skipped (%s)", vc_img_status()); return TRUE; }
#endif
    if (GetModuleHandleA("Mjolnir_IV.asi")) cf_logf("Mjolnir_IV.asi is loaded too - each fix below is applied once only");
    cf_fix1();
    cf_fix2();
    return TRUE;
}
