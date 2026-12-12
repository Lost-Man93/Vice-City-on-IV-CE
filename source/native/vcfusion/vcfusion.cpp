/* vcfusion - the FusionFix camera-centering port inside VCCore.asi.
 *
 * Adapted from GTAIV.EFLC.FusionFix master, source/fixes.ixx namespace
 * CameraAutoCenter and the camera hooks (Fusion Team, GPL-3.0-or-later).
 * The hooks and the delay/turn-speed arithmetic are FusionFix's; the
 * settings are baked for the Vice City 2002 feel and the CE 1.2.0.59
 * branch only. No Liberty City data and no INI/menu are added.
 *
 * 2026-12-12: first port. Camera centering delay on foot (keyboard/mouse
 * 2000 ms, pad immediate) and the vehicle camera turn speed (keyboard/
 * mouse 3, pad 0). The FusionFix default AutoCenterCamera=1 is baked, so
 * the task-manager HoldPedPitch/HoldVehicle path is not needed yet.
 *
 * Hook library: the safetyhook and Zydis already vendored for VCrain
 * (MIT), under dependencies/fusionraindroplets. The pattern scanner is
 * local. Native calls use the CE scrNativeCallContext the other VCCore
 * modules use. Every address goes through vc_image.h, so the port works
 * on Windows ASLR as well as Wine.
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

#include "safetyhook.hpp"
#include "vc_image.h"
#include "../common/startup_log.h"
#include "natives_table.h"

namespace {

char g_log[MAX_PATH];

void logf(const char* format, ...) {
    if (!g_log[0]) return;
    va_list args;
    va_start(args, format);
    vc_log_v(g_log, "fusion: ", format, args);
    va_end(args);
}

/* ---------------- wildcard signature scan in the live .text ---------------- */

struct Signature {
    uint8_t bytes[48];
    uint8_t mask[48];
    size_t length;
};

bool parse_signature(const char* text, Signature& out) {
    out.length = 0;
    while (*text) {
        while (*text == ' ') text++;
        if (!*text) break;
        if (out.length >= sizeof out.bytes) return false;
        if (text[0] == '?') {
            out.mask[out.length] = 0;
            out.bytes[out.length] = 0;
            text++;
            if (*text == '?') text++;
        } else {
            char pair[3] = { text[0], text[1], 0 };
            char* end = nullptr;
            unsigned long value = strtoul(pair, &end, 16);
            if (end != pair + 2) return false;
            out.mask[out.length] = 1;
            out.bytes[out.length] = (uint8_t)value;
            text += 2;
        }
        out.length++;
    }
    return out.length != 0;
}

uint8_t* find_signature(const char* text) {
    Signature sig;
    if (!parse_signature(text, sig)) return nullptr;
    uint8_t* base = (uint8_t*)vc_img_base();
    if (!base) return nullptr;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* start = base + section->VirtualAddress;
        size_t length = section->Misc.VirtualSize;
        if (length < sig.length) continue;
        for (size_t at = 0; at + sig.length <= length; ++at) {
            size_t k = 0;
            for (; k < sig.length; ++k)
                if (sig.mask[k] && start[at + k] != sig.bytes[k]) break;
            if (k == sig.length) return start + at;
        }
    }
    return nullptr;
}

/* ---------------- CE native invocation (same table vcsh.c uses) ----------------
 *
 * Layout matches vendor/.../ScriptHook/GameTypes.h scrNativeCallContext and
 * FusionFix source/natives.ixx: return, argc, args, data count, four vector
 * fixup pointers, four Vector4 temporaries, then the argument stack. The
 * fixup area is inside this object. ret and args share buf, which FusionFix
 * documents as safe.
 */

typedef void (__cdecl *NativeFn)(struct NativeCtx*);

struct NativeCtx {
    void* ret;
    uint32_t argc;
    void* args;
    uint32_t datacount;
    uint32_t fix[4];
    uint8_t tmp[0x40];
    uint32_t buf[32];
};

uint32_t native_id(const char* name) {
    NativeName key = { name, 0 };
    NativeName* found = (NativeName*)bsearch(&key, k_natives,
        sizeof k_natives / sizeof *k_natives, sizeof *k_natives,
        [](const void* a, const void* b) {
            return strcmp(((const NativeName*)a)->n, ((const NativeName*)b)->n);
        });
    return found ? found->id : 0;
}

NativeFn resolve_native(uint32_t id) {
    if (!id) return nullptr;
    typedef void* (__stdcall* Lookup)(uint32_t);
    Lookup lookup = (Lookup)VC_VA(0x86FCE0u);
    return (NativeFn)lookup(id);
}

uint32_t ncall(NativeFn fn, int argc, const uint32_t* argv) {
    NativeCtx ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.ret = ctx.args = ctx.buf;
    ctx.argc = (uint32_t)argc;
    for (int i = 0; i < argc; i++) ctx.buf[i] = argv[i];
    fn(&ctx);
    return ctx.buf[0];
}

NativeFn g_is_controller;
NativeFn g_pad_state;
NativeFn g_mouse_input;

bool is_using_controller() {
    if (!g_is_controller) g_is_controller = resolve_native(native_id("IS_USING_CONTROLLER"));
    if (!g_is_controller) return false;
    return ncall(g_is_controller, 0, nullptr) != 0;
}

void pad_state(int pad, int button, int32_t* out) {
    if (!g_pad_state) g_pad_state = resolve_native(native_id("GET_PAD_STATE"));
    *out = 0;
    if (!g_pad_state) return;
    uint32_t args[3] = { (uint32_t)pad, (uint32_t)button, (uint32_t)(uintptr_t)out };
    ncall(g_pad_state, 3, args);
}

void mouse_input(int32_t* x, int32_t* y) {
    if (!g_mouse_input) g_mouse_input = resolve_native(native_id("GET_MOUSE_INPUT"));
    *x = 0; *y = 0;
    if (!g_mouse_input) return;
    uint32_t args[2] = { (uint32_t)(uintptr_t)x, (uint32_t)(uintptr_t)y };
    ncall(g_mouse_input, 2, args);
}

/* ---------------- baked Vice City 2002 camera settings ---------------- */

/* FusionFix master defaults: AutoCenterCamera=1, KB foot delay 4 (2 s),
 * KB in-car delay 0, KB in-car turn speed 3, pad foot/car delay 0, pad
 * in-car turn speed 0. Kept as constants, per the consolidation rule. */
constexpr uint32_t kDelayKbFootMs = 2000;
constexpr uint32_t kDelayPadFootMs = 0;
constexpr uint32_t kDelayKbVehicleMs = 0;
constexpr uint32_t kDelayPadVehicleMs = 0;
constexpr int kTurnKbVehicle = 3;
constexpr int kTurnPadVehicle = 0;

uint32_t* g_time_ms;
uint32_t g_foot_delay_end;
uint32_t g_vehicle_delay_end;

bool should_center(uint32_t& delay_end, uint32_t delay_ms, bool pad) {
    uint32_t now = g_time_ms ? *g_time_ms : 0;
    static uint32_t last = 0;
    if (now < last) delay_end = 0;   /* game clock wrapped */
    last = now;

    int32_t x = 0, y = 0;
    if (pad) {
        pad_state(0, 2, &x);
        pad_state(0, 3, &y);
    } else {
        mouse_input(&x, &y);
    }
    if (x || y) delay_end = now + delay_ms;
    if (pad && delay_ms == 0) delay_end = 0;
    return delay_end < now;
}

/* ---------------- the three CE camera hooks ---------------- */

uint8_t g_foot_stack_offset;
uint8_t g_vehicle_stack_offset;
float* g_vehicle_y_table;

void foot_hook(safetyhook::Context32& regs) {
    bool pad = is_using_controller();
    uint32_t delay = pad ? kDelayPadFootMs : kDelayKbFootMs;
    float value = (g_foot_stack_offset != 0x48) ? regs.xmm1.f32[0] : regs.xmm0.f32[0];
    float& auto_center = *(float*)(regs.esp + g_foot_stack_offset);
    auto_center = should_center(g_foot_delay_end, delay, pad) ? value : 0.0f;
}

void vehicle_x_hook(safetyhook::Context32& regs) {
    bool pad = is_using_controller();
    uint32_t delay = pad ? kDelayPadVehicleMs : kDelayKbVehicleMs;
    int turn = pad ? kTurnPadVehicle : kTurnKbVehicle;
    float value = regs.xmm0.f32[0] / (regs.xmm1.f32[0] * (1.0f - turn * 0.1f));
    float& auto_center = *(float*)(regs.esp + g_vehicle_stack_offset);
    auto_center = should_center(g_vehicle_delay_end, delay, pad) ? value : 0.0f;
}

void vehicle_y_hook(safetyhook::Context32& regs) {
    bool pad = is_using_controller();
    uint32_t delay = pad ? kDelayPadVehicleMs : kDelayKbVehicleMs;
    int turn = pad ? kTurnPadVehicle : kTurnKbVehicle;
    float value = regs.xmm1.f32[0] / (regs.xmm0.f32[0] * (1.0f - turn * 0.1f));
    regs.xmm0.f32[0] = g_vehicle_y_table[regs.eax];
    float& auto_center = *(float*)(regs.esp + 0x110 - 0x90);
    auto_center = should_center(g_vehicle_delay_end, delay, pad) ? value : 0.0f;
}

safetyhook::MidHook g_foot;
safetyhook::MidHook g_vehicle_x;
safetyhook::MidHook g_vehicle_y;

void nop_bytes(uint8_t* site, size_t count) {
    DWORD old = 0;
    if (!VirtualProtect(site, count, PAGE_EXECUTE_READWRITE, &old)) return;
    memset(site, 0x90, count);
    VirtualProtect(site, count, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, count);
}

void init() {
    if (!vc_img_ok()) {
        logf("camera centering inactive: %s", vc_img_status());
        return;
    }

    DWORD scan_start = GetTickCount();
    uint8_t* time_site = find_signature("A1 ? ? ? ? A3 ? ? ? ? EB 3A");
    if (!time_site) time_site = find_signature("A1 ? ? ? ? 39 05 ? ? ? ? 76 1F");
    if (time_site) g_time_ms = (uint32_t*)(uintptr_t)*(uint32_t*)(time_site + 1);

    uint8_t* foot_site = find_signature("F3 0F 11 4C 24 ? 85 DB 74");
    if (!foot_site) foot_site = find_signature("F3 0F 11 44 24 ? 74 ? F6 86 ? ? ? ? ? 74");
    uint8_t* vehicle_x_site = find_signature("F3 0F 5E C1 F3 0F 11 44 24 ? 0F 84");
    uint8_t* vehicle_y_site = find_signature("F3 0F 5E C8 F3 0F 10 04 85");

    DWORD scan_ms = GetTickCount() - scan_start;
    if (!g_time_ms || !foot_site || !vehicle_x_site || !vehicle_y_site) {
        logf("camera centering inactive: signature missing (time=%d foot=%d vx=%d vy=%d) scan %u ms site=%p clock=%p",
             g_time_ms != nullptr, foot_site != nullptr, vehicle_x_site != nullptr,
             vehicle_y_site != nullptr, scan_ms, (void*)time_site, (void*)g_time_ms);
        return;
    }

    g_foot_stack_offset = foot_site[5];
    g_vehicle_stack_offset = vehicle_x_site[9];
    g_vehicle_y_table = (float*)(uintptr_t)*(uint32_t*)(vehicle_y_site + 9);

    /* FusionFix NOPs the replaced instructions first, then hooks the site;
     * the callback reimplements the NOPed arithmetic. Sizes are its own. */
    nop_bytes(foot_site, 6);
    g_foot = safetyhook::create_mid(foot_site, foot_hook);

    nop_bytes(vehicle_x_site, 10);
    g_vehicle_x = safetyhook::create_mid(vehicle_x_site, vehicle_x_hook);

    nop_bytes(vehicle_y_site, 22);
    g_vehicle_y = safetyhook::create_mid(vehicle_y_site, vehicle_y_hook);

    logf("camera centering installed: foot %d ms (pad %d), vehicle delay %d ms (pad %d), "
         "vehicle turn %d (pad %d); sites %p %p %p; scan %u ms",
         kDelayKbFootMs, kDelayPadFootMs, kDelayKbVehicleMs, kDelayPadVehicleMs,
         kTurnKbVehicle, kTurnPadVehicle, (void*)foot_site, (void*)vehicle_x_site,
         (void*)vehicle_y_site, scan_ms);
}

} // namespace

extern "C" BOOL WINAPI vcfusion_DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        char path[MAX_PATH];
        DWORD length = GetModuleFileNameA(instance, path, MAX_PATH);
        if (length && length < MAX_PATH) {
            char* slash = strrchr(path, '\\');
            if (slash) {
                *slash = 0;
                snprintf(g_log, sizeof g_log, "%s\\VCCore.log", path);
            }
        }
        init();
    }
    return TRUE;
}
