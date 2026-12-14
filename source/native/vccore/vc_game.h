/* vc_game.h - GTAIV.exe (CE 1.2.0.59) as every VCCore module uses it: script natives, the per-frame call and the
 * player. One copy of each, with its byte checks; addresses are link-time (vc_image.h). */
#ifndef VC_GAME_H
#define VC_GAME_H
#include "vc_image.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ---- script natives ----
 * The game looks a handler up by hash with 0x86FCE0 (stdcall fn(hash) -> handler). Handlers are cdecl(ctx *). The
 * context is scrNativeCallContext: return, argument count, arguments, then a fix-up area that natives with vector
 * outputs write to, so it is always present here. */
#define VC_NATIVE_LOOKUP 0x86FCE0u
typedef struct { void *ret; uint32_t argc; void *args; uint32_t datacount; uint32_t fix[4]; uint8_t tmp[0x40]; } VcNativeCtx;
typedef void (__cdecl *VcNative)(VcNativeCtx *);
int vc_natives_ready(void);                  /* the engine has built its table (it does so while starting) */
VcNative vc_native(uint32_t hash);           /* the handler; NULL when unknown or before the table is built */
uint32_t vc_native_id(const char *name);     /* CE hash of a native's name (natives_table.h); 0 when unknown */
uint32_t vc_native_call(VcNative fn, unsigned argc, const uint32_t *argv);   /* at most 32 arguments; the first result word */

/* ---- the game loop ----
 * The call at 0x5C2A41 runs once per frame on the game thread. VC_FRAME_STUB defines `stub`, which saves the registers,
 * calls `tick` and goes on to `previous`; vc_frame_chain puts it in front of whatever the call reached before. */
#define VC_FRAME_CALL 0x5C2A41u
#define VC_FRAME_STUB(stub, tick, previous) \
    uintptr_t previous __asm__(#previous); \
    __attribute__((force_align_arg_pointer)) void tick(void) __asm__(#tick); \
    __attribute__((naked)) static void stub(void) { \
        __asm__ volatile("pushal\n\tpushfl\n\tcall " #tick "\n\tpopfl\n\tpopal\n\tjmp *" #previous "\n"); }
int vc_game_ok(void);                        /* CE 1.2.0.59 with the native lookup and the frame call as expected */
int vc_frame_chain(void (*stub)(void), uintptr_t *previous);

/* ---- code patches: the bytes at a live address, made writable for the moment; 0 when that is refused ---- */
int vc_patch(uintptr_t live, const void *bytes, size_t n);
int vc_patch_branch(uintptr_t live, uint8_t opcode, const void *to);   /* E8 call or E9 jmp, 5 bytes */

/* ---- the player: CPlayerInfo of slot 0-31, or 0 while it does not exist. Natives that take the player read these
 * without checking, so test first. ---- */
int vc_player_index(void);                   /* -1 before the world exists */
uintptr_t vc_player_info(int index);
uintptr_t vc_player_ped(uintptr_t info);

#ifdef __cplusplus
}
#endif
#endif
