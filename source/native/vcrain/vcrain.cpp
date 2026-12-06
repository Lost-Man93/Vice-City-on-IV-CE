/* VCRain (VCCore module, Claude 2026-12-02): Fusion Rain Droplets for GTA IV (ThirteenAG, GPL-3.0), built into VCCore
 * in the plugin consolidation; it replaces plugins/GTAIV.FusionRainDroplets.asi + .cfg. The upstream GTA IV source
 * (dependencies/fusionraindroplets-1ae3ca8, commit 1ae3ca8 = the 28.11.2026.0857 build that was installed) is compiled
 * here unchanged except for what the build notes in README.md. What differs from the separate plugin:
 *
 * 1. Settings are built in (user, 2026-12-02: "Just the Stuff With whatever the settings are right now"). The values
 *    are those of the plugins/GTAIV.FusionRainDroplets.cfg in use on 2026-12-02; no .cfg is read or written and no
 *    other plugin's menu can show them (shim/asi_settings). Enabled 1, MinSize 4, MaxSize 15, MaxDrops 3000,
 *    MaxMovingDrops 6000, EnableGravity 1, Refractions 1, SpeedAdjuster 1.0, MoveStep 0.1, DropBlur 1.0,
 *    FixedPlacement 1, BloodDrops 0, ForceRain 0, DebugLog 0, snow off (GTA IV excludes it), Snow Size 1.0, Amount 1.0.
 * 2. The Vice City fountain fix: upstream registers one spray point, Liberty City's Middle Park fountain
 *    (-234.365, 769.001, 6.83), which lies inside the Vice City map and would wet the lens there. The installed plugin
 *    had its fill rate patched from 10.0 to 0.0; here the point is removed after start-up - the same effect.
 * 3. Start-up: upstream's InitializeASI is RegisterOldPluginCheck() + RegisterCallback(Init). The old-plugin check
 *    looks for a module named after its own file with "FusionRainDroplets" replaced by "XboxRainDroplets"; inside
 *    VCCore that name is VCCore.asi itself, already loaded, so it would show "please delete VCCore.asi" and close the
 *    game. vcrain_DllMain runs RegisterCallback(Init) under the same once-flag and makes its own check instead: if a
 *    separate GTAIV.FusionRainDroplets.asi or GTAIV.XboxRainDroplets.asi is present, the built-in copy stays off
 *    (two copies would draw the drops twice). Init runs at the same moment as before: the ASI loader called the
 *    plugin's InitializeASI right after loading it; VCCore's DllMain runs when the same loader loads VCCore.
 * 4. No exports: InitializeASI is not exported (nothing calls it), and there is no AsiSettings_GetApi. */
#define DllMain vcrain_upstream_DllMain
#define InitializeASI vcrain_upstream_InitializeASI
#define dllexport                          /* upstream's one export, InitializeASI: not exported from VCCore */
#include "GTAIV.XboxRainDroplets.cpp"
#undef dllexport
#undef InitializeASI
#undef DllMain
#include "../vccore/vc_image.h"   /* 2026-12-06: identity of GTAIV.exe at any base */

#include <cstdarg>
#include <cstdio>
#include <cstring>

static char vcrain_log_path[MAX_PATH];
static void vcrain_log(const char *fmt, ...) {
    char text[512]; SYSTEMTIME t; GetLocalTime(&t);
    int n = snprintf(text, sizeof text, "[%02d:%02d:%02d] rain: ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, fmt); n += vsnprintf(text + n, sizeof text - (size_t)n - 2, fmt, a); va_end(a);
    if (n < 0 || n > (int)sizeof text - 2) n = (int)sizeof text - 2;
    text[n++] = '\r'; text[n++] = '\n';
    HANDLE h = CreateFileA(vcrain_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, text, (DWORD)n, &w, NULL); CloseHandle(h);
}
static bool vcrain_separate_plugin(const char *plugins_dir, char *which, size_t cap) {
    static const char *const names[] = { "GTAIV.FusionRainDroplets.asi", "GTAIV.XboxRainDroplets.asi" };
    char game[MAX_PATH]; snprintf(game, sizeof game, "%s", plugins_dir);
    if (char *s = strrchr(game, '\\')) *s = 0;                       /* the ASI loader also loads from the game folder */
    for (const char *name : names) {
        char path[MAX_PATH];
        if (GetModuleHandleA(name)) { snprintf(which, cap, "%s (loaded)", name); return true; }
        for (const char *dir : { plugins_dir, (const char *)game }) {
            snprintf(path, sizeof path, "%s\\%s", dir, name);
            DWORD attr = GetFileAttributesA(path);
            if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) { snprintf(which, cap, "%s", path); return true; }
        }
    }
    return false;
}
static void vcrain_settings(void) {                        /* plugins/GTAIV.FusionRainDroplets.cfg, 2026-12-02 */
    WaterDrops::bEnabled = true;
    WaterDrops::MinSize = 4;
    WaterDrops::MaxSize = 15;
    WaterDrops::MaxDrops = 3000;
    WaterDrops::MaxDropsMoving = 6000;
    WaterDrops::bGravity = true;
    WaterDrops::bRefractions = true;
    WaterDrops::fSpeedAdjuster = 1.0f;
    WaterDrops::fMoveStep = 0.1f;
    WaterDrops::fDropBlur = 1.0f;
    WaterDrops::bFixedPlacement = true;
    WaterDrops::bBloodDrops = false;
    WaterDrops::bForceRain = false;
    WaterDrops::bDebugLog = false;
    WaterDrops::bEnableSnow = false;
    WaterDrops::fSnowSize = 1.0f;
    WaterDrops::fSnowAmount = 1.0f;
}

extern "C" BOOL WINAPI vcrain_DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    char dir[MAX_PATH]; DWORD n = GetModuleFileNameA(inst, dir, MAX_PATH);
    char *slash = (n && n < MAX_PATH) ? strrchr(dir, '\\') : NULL;
    if (!slash) return TRUE;
    *slash = 0; snprintf(vcrain_log_path, sizeof vcrain_log_path, "%s\\VCCore.log", dir);
    /* 2026-12-06: upstream finds its code by pattern at any base; only the identity check stays (vc_image.c) */
    if (!vc_img_ok()) { vcrain_log("not GTAIV.exe 1.2.0.59 - rain droplets off (%s)", vc_img_status()); return TRUE; }
    char which[MAX_PATH + 16];
    if (vcrain_separate_plugin(dir, which, sizeof which)) {
        vcrain_log("a separate rain droplets plugin is installed (%s) - the built-in copy stays off", which);
        return TRUE;
    }
    vcrain_settings();
    try {
        std::call_once(CallbackHandler::flag, []() { CallbackHandler::RegisterCallback(Init); });
    } catch (...) {
        vcrain_log("start-up failed (game code not as expected) - rain droplets off");
        return TRUE;
    }
    WaterDrops::ms_sprayLocations.clear();                /* the Liberty City fountain point, see the top */
    vcrain_log("Fusion Rain Droplets 1ae3ca8 built in: MaxSize 15, MaxDrops 3000/6000, BloodDrops 0, snow off, "
               "LC fountain point removed");
    return TRUE;
}
