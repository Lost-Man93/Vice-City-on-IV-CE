/* VCCore.asi: every gameplay module of the mod in one plugin.
 *
 * Each module is its own translation unit with DllMain renamed. They share vc_image (where GTAIV.exe is), vc_game
 * (natives, the per-frame call, the player) and vc_profile (VCCore.ini), and write to one VCCore.log.
 *
 * Attach order, which is also the order of the hooks on the per-frame call 0x5C2A41 (the last one runs first):
 *   VCThunder      Project Thunder CE (GPL-3.0); innermost, as when it was a separate plugin loaded before VCCore
 *   VCAudioHeap    physical audio heap size, before the game's audio starts
 *   VCCutscene     Tommy's outfits in cutscenes, the seventh menu language
 *   VCMusic        death, wanted and flying music, VC 2002 sounds
 *   VCScriptHook   the DualSense: virtual pad, triggers, haptics, controller speaker
 *   VCLoading      two guarded render-thread calls (FusionFix loading handoff); no frame hook
 *   VCFusion       FusionFix camera centring, only while FusionFix's own ASI is absent; no frame hook
 *   VCAPC          APC/Rhino invulnerability; its frame hook also runs the contextual litter
 *   VCCpuFix       Mjolnir_IV's two CPU fixes (MIT), patched once
 *   VCRain         Fusion Rain Droplets (GPL-3.0), its own render and weather hooks
 *
 * Never mix embedded and standalone hooks: releases before VCCore installed four separate ASIs. If any of their files
 * or modules is present (extraction over an old release), no embedded module runs and VCCore.log says why.
 * No LoadLibrary, CRT file streams or thread waits occur here. */
#include <windows.h>
#include <string.h>
#include "../common/startup_log.h"
#include "vc_image.h"

BOOL WINAPI vcaudioheap_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vccutscene_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcmusic_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcsh_loader_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcloading_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcfusion_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcapc_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vccpufix_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcrain_DllMain(HINSTANCE, DWORD, LPVOID);
BOOL WINAPI vcthunder_DllMain(HINSTANCE, DWORD, LPVOID);
/* the four old ASIs by file name; VCCutscene replaced VCMemory.asi */
static const struct { const char *file; BOOL (WINAPI *main)(HINSTANCE, DWORD, LPVOID); } modules[] = {
    { "VCAudioHeap.asi", vcaudioheap_DllMain }, { "VCMemory.asi", vccutscene_DllMain },
    { "VCMusic.asi", vcmusic_DllMain }, { "VCScriptHook.asi", vcsh_loader_DllMain } };
enum { COUNT = sizeof modules / sizeof *modules };
static int active;

static void note(const char *log, const char *text) { vc_write_log(log, text, (DWORD)strlen(text), 1); }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        char dir[MAX_PATH], log[MAX_PATH], path[MAX_PATH], line[MAX_PATH + 96];
        DWORD n = GetModuleFileNameA(inst, dir, MAX_PATH);
        char *slash = (n && n < MAX_PATH) ? strrchr(dir, '\\') : NULL;
        if (!slash || (size_t)(slash - dir) + sizeof "\\VCScriptHook.asi" > sizeof dir)
            return TRUE;  /* Fail closed if the folder cannot be represented safely. */
        *slash = 0;
        snprintf(log, sizeof log, "%s\\VCCore.log", dir);
        DeleteFileA(log);
        note(log, "VCCore 1.8 (2026-12-12): Project Thunder + VCAudioHeap + VCCutscene + VCMusic + VCScriptHook + native loading handoff + VCAPC + CPU fixes + rain droplets + FusionFix camera centering\n");
        snprintf(line, sizeof line, "image: %s\n", vc_img_status());
        note(log, line);
        unsigned standalone_count = 0;
        for (unsigned i = 0; i < COUNT; i++) {
            snprintf(path, sizeof path, "%s\\%s", dir, modules[i].file);
            DWORD attr = GetFileAttributesA(path);
            int standalone = (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
                             || GetModuleHandleA(modules[i].file) != NULL;
            if (standalone) {
                standalone_count++;
                snprintf(line, sizeof line, "%s: legacy standalone file or loaded module detected\n", modules[i].file);
                note(log, line);
            }
        }
        active = standalone_count == 0;
        if (!active) {
            note(log, standalone_count == COUNT
                 ? "INACTIVE: complete legacy ASI set retained; no embedded hooks installed. Remove all four old ASIs to use VCCore.\n"
                 : "INACTIVE: partial legacy ASI conflict; no embedded hooks installed. Remove all four old ASIs to use VCCore.\n");
        } else {
            note(log, "ACTIVE: Project Thunder, four retained modules plus guarded native loading handoff, VCAPC, the CPU fixes and the rain droplets run from VCCore.\n");
        }
    }
    if (active) {
        /* All four pinned handlers return TRUE; they handle PROCESS_ATTACH only.
         * Their existing DisableThreadLibraryCalls calls now apply to this one DLL.
         * Reverse detach mirrors normal DLL unload order; current handlers ignore it. */
        if (reason == DLL_PROCESS_DETACH) {
            vcrain_DllMain(inst, reason, reserved);
            vccpufix_DllMain(inst, reason, reserved);
            vcapc_DllMain(inst, reason, reserved);
            vcfusion_DllMain(inst, reason, reserved);
            vcloading_DllMain(inst, reason, reserved);
            for (unsigned i = COUNT; i > 0; i--) modules[i - 1].main(inst, reason, reserved);
            vcthunder_DllMain(inst, reason, reserved);
        } else {
            vcthunder_DllMain(inst, reason, reserved);
            for (unsigned i = 0; i < COUNT; i++) modules[i].main(inst, reason, reserved);
            vcloading_DllMain(inst, reason, reserved);
            vcfusion_DllMain(inst, reason, reserved);
            vcapc_DllMain(inst, reason, reserved);
            vccpufix_DllMain(inst, reason, reserved);
            vcrain_DllMain(inst, reason, reserved);
        }
    }
    return TRUE;
}
