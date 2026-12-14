/* VCAPC (VCCore module, step 252): APC/Rhino-only native invulnerability for
 * GTA IV CE1.2.0.59. In this build the Vice City Rhino is the GTA IV "apc"
 * model (joaat 0x2189d250; no "rhino" model exists).
 *
 * Every game frame, at the shared 0x5C2A41 game-loop call slot (chained like
 * VCMusic/VCCutscene/VCScriptHook), enumerate the native vehicle pool. For each
 * live APC: set all five proofs, can't-be-damaged, no visible damage, no tyre
 * bursts and strong, then restore body/engine/petrol-tank health below 1000.
 * Destroyed wrecks are never repaired. No persistent entity handles, save
 * data, script globals, model loads, spawning or deletion.
 *
 * Native hashes, handler addresses and argument widths are taken from the CE
 * registration calls and handler bytes (evidence/native-contract.json) and are
 * byte-guarded here. Draft by Codex 2026-11-11 (history/vcapc.codex-draft.c);
 * revised by Claude: VCCore module entry, cached pool/model validation instead
 * of two VirtualQuery calls per vehicle per frame, one-time runtime logging.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../common/startup_log.h"
#include "ce_contract.h"
#include "vc_game.h"

#define VA_MODEL_HASH 0x2189d250u      /* joaat("apc") */
#define VA_POOL_ADDRESS 0x012e22a4u    /* CPool<CVehicle>* (see GET_CAR_MODEL impl 0xbca830) */
#define VA_MODEL_TABLE 0x01295cd8u     /* CBaseModelInfo* [int16 index] in .data */
#define VA_MODEL_SLOTS 0x8000u         /* every non-negative int16 index */
static VcNative va_natives[VA_COUNT];
enum { VA_EXISTS, VA_MODEL, VA_DEAD, VA_PROOFS, VA_DAMAGE, VA_TYRES,
       VA_VISIBLE, VA_STRONG, VA_BODY_GET, VA_ENGINE_GET, VA_TANK_GET,
       VA_BODY_SET, VA_ENGINE_SET, VA_TANK_SET };
typedef struct { uint8_t *storage,*flags; int32_t count,stride; } VaPool;
static int va_enabled,va_ready,va_logged_first;
static char va_log[MAX_PATH];
/* Validated pool shape, and the model pointer last validated per model index
 * with whether it is the APC. Model infos persist for the session; a changed
 * pointer is simply validated again. */
static uintptr_t va_pool_address;
static VaPool va_pool;
static uintptr_t va_model_seen[VA_MODEL_SLOTS];
static uint8_t va_model_apc[VA_MODEL_SLOTS];

static void va_note(const char *format,...) {
    if(!va_log[0])return;
    va_list args;va_start(args,format);vc_log_v(va_log,"apc: ",format,args);va_end(args);
}
static uint32_t va_call(unsigned id,unsigned argc,const uint32_t *args) {return vc_native_call(va_natives[id],argc,args);}
static uint32_t va_float(float f) {uint32_t b;memcpy(&b,&f,4);return b;}
static float va_as_float(uint32_t b) {float f;memcpy(&f,&b,4);return f;}
static int va_resolve(void) {
    if(va_ready)return va_ready>0;
    if(!vc_natives_ready())return 0;
    /* The pool resolver documents the handle/pool layout used below. Its page is
     * encrypted in the EXE file, so compare it only now, while the game runs. */
    if(!vc_img_eq(0x499d20,va_pool_resolver,sizeof va_pool_resolver)) {
        va_note("INACTIVE: CE vehicle-pool resolver differs at runtime; nothing changed.");
        va_ready=-1;return 0;
    }
    for(unsigned i=0;i<VA_COUNT;i++) {
        VcNative native=vc_native(va_contracts[i].hash);
        if((uintptr_t)native!=VC_VA(va_contracts[i].handler)) {
            va_note("INACTIVE: native %08lX resolves to %08lX, expected %08lX; nothing changed.",
                    (unsigned long)va_contracts[i].hash,(unsigned long)(uintptr_t)native,
                    (unsigned long)VC_VA(va_contracts[i].handler));
            va_ready=-1;return 0;
        }
        va_natives[i]=native;
    }
    va_note("RUNNING: 14 vehicle natives resolved to their verified CE handlers.");
    va_ready=1;return 1;
}

/* Called only for validated current-generation handles belonging to APC. */
static void va_protect(uint32_t handle) {
    uint32_t one[1]={handle};
    if(!(va_call(VA_EXISTS,1,one)&0xffu)||(va_call(VA_DEAD,1,one)&0xffu))return;
    uint32_t model=0,model_args[2]={handle,(uint32_t)(uintptr_t)&model};
    va_call(VA_MODEL,2,model_args);
    if(model!=VA_MODEL_HASH)return;
    uint32_t proofs[6]={handle,1,1,1,1,1},off[2]={handle,0},on[2]={handle,1};
    va_call(VA_PROOFS,6,proofs);
    va_call(VA_DAMAGE,2,off);
    va_call(VA_TYRES,2,off);
    va_call(VA_VISIBLE,2,off);
    va_call(VA_STRONG,2,on);
    /* Restore still-live damaged tanks. IS_CAR_DEAD is checked before any write;
     * already destroyed wrecks are never repaired or resurrected. No FIX_CAR,
     * transforms, controls, ignition, tyre repair or passenger state is changed. */
    uint32_t body=1000,body_args[2]={handle,(uint32_t)(uintptr_t)&body};
    va_call(VA_BODY_GET,2,body_args);
    uint32_t health_args[2]={handle,1000};
    if((int32_t)body<1000)va_call(VA_BODY_SET,2,health_args);
    health_args[1]=va_float(1000.0f);
    if(va_as_float(va_call(VA_ENGINE_GET,1,one))<1000.0f)
        va_call(VA_ENGINE_SET,2,health_args);
    if(va_as_float(va_call(VA_TANK_GET,1,one))<1000.0f)
        va_call(VA_TANK_SET,2,health_args);
    if(!va_logged_first) {
        va_note("PROTECTED: first APC/Rhino this session, handle %08lX.",(unsigned long)handle);
        va_logged_first=1;
    }
}

/* Validate the pool header and its flag/storage spans only when the pool
 * pointer or shape changes. Pools are created once at startup. */
static int va_pool_current(VaPool *out) {
    uintptr_t address=*(uintptr_t *)VC_VA(VA_POOL_ADDRESS);
    if(!address)return 0;
    if(address==va_pool_address&&!memcmp((void *)address,&va_pool,sizeof va_pool)) {*out=va_pool;return 1;}
    va_pool_address=0;
    if(!vc_img_readable(address,sizeof(VaPool)))return 0;
    VaPool pool;memcpy(&pool,(void *)address,sizeof pool);
    if(pool.count<=0||pool.count>4096||pool.stride<0x10dc||pool.stride>0x10000||
       !vc_img_readable((uintptr_t)pool.flags,(size_t)pool.count)||
       (size_t)pool.count>SIZE_MAX/(size_t)pool.stride||
       !vc_img_readable((uintptr_t)pool.storage,(size_t)pool.count*(size_t)pool.stride))return 0;
    va_pool=pool;va_pool_address=address;*out=pool;return 1;
}
static int va_is_apc(int16_t model_index) {
    if(model_index<0)return 0;
    uintptr_t model=*(uintptr_t *)VC_VA(VA_MODEL_TABLE+4u*(unsigned)model_index);
    if(!model)return 0;
    if(va_model_seen[model_index]!=model) {
        if(!vc_img_readable(model+0x3c,4))return 0;  /* not cached; retried next frame */
        va_model_apc[model_index]=*(uint32_t *)(model+0x3c)==VA_MODEL_HASH;
        va_model_seen[model_index]=model;
    }
    return va_model_apc[model_index];
}

VC_FRAME_STUB(va_tick_stub,vcapc_tick,vcapc_previous)
extern void vclitter_tick(void);
void vcapc_tick(void) {
    vclitter_tick();
    VaPool pool;
    if(!va_enabled||!va_resolve()||!va_pool_current(&pool))return;
    for(int32_t i=0;i<pool.count;i++) {
        uint8_t generation=pool.flags[i];
        if(generation&0x80u)continue;  /* free slot */
        uint8_t *vehicle=pool.storage+(size_t)i*(size_t)pool.stride;
        int16_t model_index;memcpy(&model_index,vehicle+0x2e,2);
        if(!va_is_apc(model_index))continue;
        va_protect(((uint32_t)i<<8)|generation);
        /* The natives above never create or delete vehicles; stop if the pool
         * changed anyway and take a fresh snapshot next frame. */
        if(*(uintptr_t *)VC_VA(VA_POOL_ADDRESS)!=va_pool_address)return;
    }
}
enum va_result {VA_ACTIVE,VA_WRONG_IMAGE,VA_WRONG_CODE,VA_PROTECT_FAILED};
static enum va_result va_apply(void) {
    if(!vc_img_ok())return VA_WRONG_IMAGE;
    /* Attach-time guards use only code that is plain in the EXE file. */
    if(!vc_game_ok()||!vc_img_eq(0xbca830,va_model_lookup,sizeof va_model_lookup))return VA_WRONG_CODE;
    for(unsigned i=0;i<VA_COUNT;i++)if(!vc_img_eq(va_contracts[i].handler,va_contracts[i].code,va_contracts[i].bytes))return VA_WRONG_CODE;
    /* Pool pointer and the whole int16-indexed model table are static .data. */
    if(!vc_img_readable(VC_VA(VA_POOL_ADDRESS),4)||!vc_img_readable(VC_VA(VA_MODEL_TABLE),4u*VA_MODEL_SLOTS))return VA_WRONG_CODE;
    if(!vc_frame_chain(va_tick_stub,&vcapc_previous))return VA_PROTECT_FAILED;
    va_enabled=1;return VA_ACTIVE;
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID reserved) {
    (void)reserved;
    if(reason==DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        char path[MAX_PATH];DWORD n=GetModuleFileNameA(instance,path,MAX_PATH);
        char *slash=n&&n<MAX_PATH?strrchr(path,'\\'):NULL;
        if(slash&&(size_t)(slash-path)+sizeof "\\VCCore.log"<=sizeof path) {
            strcpy(slash,"\\VCCore.log");memcpy(va_log,path,strlen(path)+1);
        }
        static const char *const messages[]={"ACTIVE: APC/Rhino native invulnerability; fresh vehicle-pool generations each frame; existing wrecks excluded.",
            "INACTIVE: unsupported executable layout.","INACTIVE: CE pool/native/frame contract differs; no hook installed.",
            "INACTIVE: frame call is not writable."};
        enum va_result result=va_apply();
        va_note("%s",messages[result]);
        if(result==VA_ACTIVE)va_note("game-loop call chained (previous target %08lX)",(unsigned long)vcapc_previous);
    }
    return TRUE;
}
