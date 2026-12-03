/* VCScriptHook (inside VCCore.asi) - the per-frame game-loop tick (call slot 0x5C2A41) and the DualSense. Until
 * 2026-12-02 it also loaded plugins/ScriptHook.dll (step 161) for GTA_IV_DualSense.asi; both are gone. It owns the DualSense (2026-12-02, Claude): virtual XInput pad (vpad.h), the rebuilt controller model that replaced
 * GTA_IV_DualSense.asi (ds5game.h triggers/haptics/light bar, ds5dev.h reports and audio, ds5mix.h mixer, ds5rpf.h sounds
 * from update\pc\audio\Sfx\controlleraudio.rpf), the controller speaker (ds5extra.h) and the Settings > Audio slider
 * (menusync.h). History: step 169 controller audio, 171 slider, 187 speaker filter/light bar/siren/heartbeat.
 * DllMain (single-threaded ASI-loader context, same as VCMemory/VCMusic): verify CE 1.2.0.59 code, chain the
 * game-process call slot 0x5C2A41. Unsupported exe -> nothing patched. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

#include "startup_log.h"

static char g_dir[MAX_PATH], g_log[MAX_PATH], g_ini[MAX_PATH];
static void llog(const char *fmt, ...) {
    va_list a; va_start(a, fmt); vc_log_v(g_log, "loader: ", fmt, a); va_end(a);
}
static int readable(uintptr_t a, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return a + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static int bytes_eq(uintptr_t a, const char *hex) {
    size_t count = 0;
    for (const char *q = hex; *q;) { while (*q == ' ') q++; if (!*q) break; count++; q += 2; }
    if (!readable(a, count)) return 0;
    const unsigned char *p = (const unsigned char *)a;
    for (int i = 0; *hex; i++) {
        while (*hex == ' ') hex++;
        if (!*hex) break;
        if (hex[0] != '?') { unsigned v; sscanf(hex, "%2x", &v); if (p[i] != v) return 0; }
        hex += 2;
    }
    return 1;
}
#include "profile_snapshot.h"
#include "vpad.h"
#include <objbase.h>
#include <mmsystem.h>
#include <math.h>
#include <wchar.h>
#include <wctype.h>
#include "opus.h"
#include "ds5game.h"      /* + ds5dev.h, ds5mix.h, ds5rpf.h, ds5data.h */
#include "ds5extra.h"
#include "menusync.h"
uintptr_t vcsh_prev __asm__("vcsh_prev");
__attribute__((force_align_arg_pointer)) void vcsh_tick(void) __asm__("vcsh_tick");
static int g_vpad;
void vcsh_tick(void) { if (g_vpad) swap_ce_xinput(); ds5_frame(); }   /* ds5extra.h */
/* VCMusic (another module of VCCore.asi) finds these with GetProcAddress on its own module: the wanted-music stream and the
 * Cortez call's caller lines for the controller speaker. A standalone VCMusic.asi finds nothing and simply does not feed. */
__declspec(dllexport) void __cdecl VCCore_PadSpeakerFeed(const short *pcm, unsigned frames, unsigned rate, unsigned channels,
                                                         float gain, unsigned lead_ms) {
    x_pad_feed(pcm, frames, rate, channels, gain, lead_ms);
}
__declspec(dllexport) void __cdecl VCCore_PadSpeakerLine(const char *name) { x_pad_line(name); }
__attribute__((naked)) static void tick_stub(void) {
    __asm__ volatile("pushal\n\tpushfl\n\tcall vcsh_tick\n\tpopfl\n\tpopal\n\tjmp *vcsh_prev\n");
}
static void init(void) {
    const uintptr_t slot = 0x5C2A41;
    if ((uintptr_t)GetModuleHandleA(NULL) != 0x400000 ||
        !bytes_eq(0x86FCE0, "56 8B 35 ?? ?? ?? ?? 85 F6 75 06 33 C0 5E C2 04 00 53 57 8B 7C 24 10") ||
        !bytes_eq(0x5C29D8, "E8 ?? ?? ?? ??") ||
        !bytes_eq(slot - 5, "E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8") || !bytes_eq(slot + 15, "B9 ?? ?? ?? ?? E8")) {
        llog("unsupported GTAIV.exe (not CE 1.2.0.59 layout) - inactive, nothing patched"); return;
    }
    llog("DIAG before INI snapshot"); vc_profile_load(g_ini);
    llog("DIAG after INI snapshot status=%d bytes=%lu", vc_ini_status, vc_ini_len);
    if (vc_ini_status < 0) { llog("settings unreadable or larger than 1 MiB: plugin inactive, no game hooks changed"); return; }
    DWORD old; VirtualProtect((void *)slot, 5, PAGE_EXECUTE_READWRITE, &old);
    vcsh_prev = slot + 5 + *(int32_t *)(slot + 1);
    *(int32_t *)(slot + 1) = (int32_t)((uintptr_t)tick_stub - (slot + 5));
    VirtualProtect((void *)slot, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), (void *)slot, 5);
    llog("game-loop tick chained at %08X (previous target %08X)", (unsigned)slot, (unsigned)vcsh_prev);
    HANDLE h;
    llog("DIAG before profile VirtualPad");
    int vpad = vc_profile_int("VirtualPad", "Enabled", 1, g_ini);
    llog("DIAG after profile VirtualPad=%d", vpad);
    InitializeCriticalSection(&v_cs);                 /* the controller model reads the pad state even without the virtual pad */
    if (vpad) {
        g_vpad = 1;
        llog("DIAG before CreateThread(v_thread)");
        h = CreateThread(NULL, 0, v_thread, NULL, 0, NULL); if (h) CloseHandle(h);
        llog("DIAG after CreateThread(v_thread), before CreateThread(v_swap_thread)");
        h = CreateThread(NULL, 0, v_swap_thread, NULL, 0, NULL); if (h) CloseHandle(h);
        llog("DIAG after CreateThread(v_swap_thread)");
    } else llog("virtual pad disabled in VCCore.ini");
    llog("DIAG before controller init");
    d5_game_init(g_dir);                              /* settings + controlleraudio.rpf index */
    x_init();                                         /* speaker settings, phone observation, TV heartbeat */
    d5_start();                                       /* device thread: reports, haptics and speaker audio */
    h = CreateThread(NULL, 0, d5_game_load, NULL, 0, NULL); if (h) CloseHandle(h);   /* vehicles.ide, handling.dat, maps */
    llog("DIAG after controller init");
    llog("DIAG before ms_init"); ms_init(); llog("DIAG after ms_init");
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID r) {
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(inst, g_dir, MAX_PATH); char *s = strrchr(g_dir, '\\'); if (s) *s = 0;
        snprintf(g_log, sizeof g_log, "%s\\VCCore.log", g_dir); snprintf(g_ini, sizeof g_ini, "%s\\VCCore.ini", g_dir);   /* 2026-12-02 consolidation: one log (VCCore.log, appended, prefixed) and one settings file (VCCore.ini) */
        init();
    }
    return TRUE;
}
