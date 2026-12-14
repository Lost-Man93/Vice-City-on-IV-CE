/* vc_game.c - see vc_game.h */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "vc_game.h"
#include "natives_table.h"

static int built;

int vc_natives_ready(void) {
    /* the lookup's MOV ESI,[table] operand; Windows has already relocated it in memory */
    if (!built && vc_img_readable(VC_VA(VC_NATIVE_LOOKUP + 3), 4))
        built = **(uint32_t *const *)VC_VA(VC_NATIVE_LOOKUP + 3) != 0;
    return built;
}
VcNative vc_native(uint32_t hash) {
    return hash && vc_natives_ready() ? ((VcNative (__stdcall *)(uint32_t))VC_VA(VC_NATIVE_LOOKUP))(hash) : NULL;
}
static int by_name(const void *key, const void *entry) { return strcmp((const char *)key, ((const NativeName *)entry)->n); }
uint32_t vc_native_id(const char *name) {
    const NativeName *e = (const NativeName *)bsearch(name, k_natives, sizeof k_natives / sizeof *k_natives, sizeof *k_natives, by_name);
    return e ? e->id : 0;
}
uint32_t vc_native_call(VcNative fn, unsigned argc, const uint32_t *argv) {
    uint32_t ret[4] = {0}, args[32] = {0};
    if (!fn || argc > sizeof args / sizeof *args) return 0;
    if (argc) memcpy(args, argv, argc * sizeof *args);
    VcNativeCtx c; memset(&c, 0, sizeof c);
    c.ret = ret; c.args = args; c.argc = argc;
    fn(&c);
    return ret[0];
}

int vc_game_ok(void) {
    static int state;
    if (!state)
        state = vc_img_ok() &&
                vc_img_match(VC_NATIVE_LOOKUP, "56 8B 35 ?? ?? ?? ?? 85 F6 75 06 33 C0 5E C2 04 00 53 57 8B 7C 24 10") &&
                vc_img_match(VC_FRAME_CALL - 5, "E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? B9 ?? ?? ?? ?? E8") ? 1 : -1;
    return state > 0;
}
int vc_patch(uintptr_t live, const void *bytes, size_t n) {
    DWORD old;
    if (!VirtualProtect((void *)live, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy((void *)live, bytes, n);
    VirtualProtect((void *)live, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)live, n);
    return 1;
}
int vc_patch_branch(uintptr_t live, uint8_t opcode, const void *to) {
    uint8_t code[5] = { opcode };
    int32_t rel = (int32_t)((uintptr_t)to - (live + sizeof code));
    memcpy(code + 1, &rel, sizeof rel);
    return vc_patch(live, code, sizeof code);
}
int vc_frame_chain(void (*stub)(void), uintptr_t *previous) {
    if (!vc_game_ok()) return 0;
    const uintptr_t call = VC_VA(VC_FRAME_CALL);
    *previous = call + 5 + *(int32_t *)(call + 1);
    return vc_patch_branch(call, 0xE8, (const void *)stub);
}

int vc_player_index(void) {
    if (!vc_img_readable(VC_VA(0x1036F14), 4) || !vc_img_readable(VC_VA(0x18B6F1C), 4)) return -1;
    uintptr_t pool = *(uintptr_t *)VC_VA(0x18B6F1C);       /* the ped pool */
    return vc_img_readable(pool, 0x1c) ? *(int32_t *)VC_VA(0x1036F14) : -1;
}
uintptr_t vc_player_info(int index) {
    if (index < 0 || index > 31 || !vc_img_readable(VC_VA(0x11A8808 + 4u * (unsigned)index), 4)) return 0;
    uintptr_t info = *(uintptr_t *)VC_VA(0x11A8808 + 4u * (unsigned)index);
    return vc_img_readable(info, 0x59c) ? info : 0;
}
uintptr_t vc_player_ped(uintptr_t info) {
    uintptr_t ped = info ? *(uintptr_t *)(info + 0x598) : 0;
    return vc_img_readable(ped, 0x220) ? ped : 0;
}
