/* Contextual litter: an ordinary call from the retained VCAPC frame callback.
 * No hook, startup thread, script, model entity, save/global or gameplay edit.
 * Only our four native particle handles are created/evolved/stopped/removed. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "vclitter_logic.h"
#include "vclitter_contract.h"
#include "vclitter_map.h"
#include "vc_image.h"   /* 2026-12-06: GTAIV.exe at any base (Windows ASLR); addresses below are link-time */
#ifndef VCLITTER_ADDRESS
#define VCLITTER_ADDRESS(a) VC_VA(a)
#endif
#define LN_WORD(a) (*(uint32_t *)(uintptr_t)VCLITTER_ADDRESS(a))
#define LN_FLOAT(a) (*(float *)(uintptr_t)VCLITTER_ADDRESS(a))

typedef struct {void *ret;uint32_t argc;void *args;uint32_t datacount;
    uint32_t fix[4];uint8_t tmp[0x40];uint32_t buf[32];} LnCtx;
typedef void (__cdecl *LnNative)(LnCtx *);
typedef LnNative (__stdcall *LnLookup)(uint32_t);
static LnNative ln_natives[LN_COUNT];
static int ln_ready,ln_noted;
static VlState ln_state;
static uint32_t ln_last_sample;
static uint32_t ln_counter_last;
static int ln_counter_seen;
int vclitter_dependencies(void);

void vclitter_note(const char *s) {
    char p[MAX_PATH];DWORD n=GetModuleFileNameA(NULL,p,MAX_PATH);
    char *slash=n&&n<MAX_PATH?strrchr(p,'\\'):NULL;
    if(!slash||slash-p+sizeof "\\plugins\\VCCore.log">sizeof p)return;
    strcpy(slash,"\\plugins\\VCCore.log");                 /* 2026-12-02 consolidation: one log (VCCore.log, appended, prefixed) and one settings file (VCCore.ini) */
    char line[600];int len=snprintf(line,sizeof line,"litter: %s",s);if(len<=0||len>=(int)sizeof line)return;
    HANDLE h=CreateFileA(p,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h!=INVALID_HANDLE_VALUE) {DWORD done;WriteFile(h,line,(DWORD)len,&done,NULL);CloseHandle(h);}
}
static int ln_readable(uintptr_t p,size_t n) {
    MEMORY_BASIC_INFORMATION m;
    if(!p||n>UINTPTR_MAX-p||!VirtualQuery((void *)p,&m,sizeof m)||m.State!=MEM_COMMIT||
       (m.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return 0;
    uintptr_t end=(uintptr_t)m.BaseAddress+m.RegionSize;
    return end>=p&&n<=end-p;
}
/* p = link-time address; Windows' relocation fixups are taken back out before comparing (vc_image.h) */
static int ln_bytes(uintptr_t p,const void *b,size_t n){return vc_img_eq(p,b,n);}
static int ln_resolve(void) {
    if(ln_ready)return ln_ready>0;
    if(!vc_img_ok()||
       !ln_bytes(0x86fce0,ln_lookup,sizeof ln_lookup)||
       !ln_bytes(0x86d060,ln_thread,sizeof ln_thread)||
       !ln_bytes(0x9c37d0,ln_cutscene,sizeof ln_cutscene)||
       !ln_bytes(0xa2eec6,ln_wind,sizeof ln_wind)||
       !ln_bytes(0xbd5f50,ln_create,sizeof ln_create)||
       !ln_bytes(0xbd6430,ln_cleanup,sizeof ln_cleanup)||
       !ln_bytes(0xbd5b90,ln_remove,sizeof ln_remove)||
       !ln_bytes(0xa9f4d0,ln_allocator,sizeof ln_allocator)||!ln_readable(VC_VA(0x1398610),4)||
       !ln_bytes(0x5c0c16,ln_manager_create,sizeof ln_manager_create)||
       !ln_readable(VC_VA(0x1bb54dc),4)||!ln_readable(VC_VA(0x129475c),4)||
       !ln_readable(VC_VA(0x12ddeb4),4)||!ln_readable(VC_VA(0x12bd0c4),4)||!ln_readable(VC_VA(0x1b4af20),4)) {
        ln_ready=-1;vclitter_note("INACTIVE: unsupported CE litter/native ABI; no effects changed.\n");return 0;
    }
    if(!LN_WORD(0x1b4af20))return 0; /* Native table not built yet. */
    LnLookup lookup=(LnLookup)VC_VA(0x86fce0u);
    for(unsigned i=0;i<LN_COUNT;i++) {
        LnNative f=lookup(ln_contracts[i].hash);
        if((uintptr_t)f!=VC_VA(ln_contracts[i].handler)||
           !ln_bytes(ln_contracts[i].handler,ln_contracts[i].code,ln_contracts[i].bytes)) {
            ln_ready=-1;vclitter_note("INACTIVE: required litter native differs; no effects changed.\n");return 0;
        }
        ln_natives[i]=f;
    }
    ln_ready=1;vclitter_note("GUARDED: CE particle, weather and ground ABI accepted; checking map/particle inputs.\n");
    return 1;
}
static uint32_t ln_call(unsigned n,unsigned argc,const uint32_t *args) {
    LnCtx c;memset(&c,0,sizeof c);c.ret=c.args=c.buf;c.argc=argc;
    for(unsigned i=0;i<argc;i++)c.buf[i]=args[i];
    ln_natives[n](&c);return c.buf[0];
}
static uint32_t ln_float(float f){uint32_t n;memcpy(&n,&f,4);return n;}
static int ln_finite(float f){return f==f&&f>-100000.0f&&f<100000.0f;}
static unsigned ln_query(float x,float y,float probe,float *ground) {
    float z=0,water=0;
    uint32_t g[4]={ln_float(x),ln_float(y),ln_float(probe),(uint32_t)(uintptr_t)&z};
    if(!(ln_call(LN_GET_GROUND_Z_FOR_3D_COORD,4,g)&0xffu)||!ln_finite(z))return 0;
    unsigned bits=vclitter_classify(x,y,z)&3u;
    if(!bits)return 0;
    /* Small emitter domain must remain within the same eligible environment.
     * This rejects hard/soft edges, beach edges, holes and most narrow ledges. */
    const float margin=1.5f;
    bits&=vclitter_classify(x+margin,y,z);bits&=vclitter_classify(x-margin,y,z);
    bits&=vclitter_classify(x,y+margin,z);bits&=vclitter_classify(x,y-margin,z);
    if(!bits)return 0;
    const float room_points[5][2]={{0,0},{1.5f,0},{-1.5f,0},{0,1.5f},{0,-1.5f}};
    for(unsigned i=0;i<5;i++) {
        uint32_t interior=0,r[4]={ln_float(x+room_points[i][0]),ln_float(y+room_points[i][1]),
            ln_float(z+0.2f),(uint32_t)(uintptr_t)&interior};
        ln_call(LN_GET_INTERIOR_AT_COORDS,4,r);if(interior)return 0;
    }
    uint32_t w[4]={ln_float(x),ln_float(y),ln_float(z+2.0f),(uint32_t)(uintptr_t)&water};
    if((ln_call(LN_GET_WATER_HEIGHT,4,w)&0xffu)&&(!ln_finite(water)||water>=z-0.5f))return 0;
    *ground=z;return bits;
}
static void ln_evolve(uint32_t h,float wind) {
    /* Same normalized square used by CE's automatic wind_debris caller.
     * The prepared effects retain wind motion but use fixed bounded rate. */
    uint32_t a[3]={h,(uint32_t)(uintptr_t)"wind",ln_float(wind*wind)};
    ln_call(LN_EVOLVE_PTFX,3,a);
}
static uint32_t ln_start(unsigned kind,float x,float y,float z,float wind) {
    const char *name=kind==VL_LEAVES?"vc_litter_leaves":"vc_litter_paper";
    uint32_t a[8]={(uint32_t)(uintptr_t)name,ln_float(x),ln_float(y),ln_float(z),0,0,0,ln_float(1.0f)};
    uint32_t h=ln_call(LN_START_PTFX,8,a);
    if(h)ln_evolve(h,wind);
    return h;
}
static void ln_remove_owned(uint32_t h) {
    /* STOP removes the type-5 cleanup-manager registration; REMOVE immediately
     * clears the particle effect. REMOVE alone would leave manager bookkeeping. */
    uint32_t a[1]={h};ln_call(LN_STOP_PTFX,1,a);ln_call(LN_REMOVE_PTFX,1,a);
}
static const VlApi ln_api={ln_query,ln_start,ln_remove_owned,ln_evolve};

__attribute__((force_align_arg_pointer)) void vclitter_tick(void) {
    if(!ln_resolve())return;
    /* START/STOP must share owner zero, rather than borrowing a mission's
     * script cleanup owner. The existing frame chain normally runs outside
     * scripts; defer this call intact if another extension invokes it inside one. */
    if(LN_WORD(0x1bb54dc))return;
    uint32_t counter=LN_WORD(0x1398610);
    /* Native IDs use a monotonic counter, not a recycled slot index. A world
     * reset that resets that counter discards old IDs before any STOP/REMOVE. */
    if(ln_counter_seen&&counter<ln_counter_last)memset(&ln_state,0,sizeof ln_state);
    ln_counter_seen=1;ln_counter_last=counter;
    uintptr_t manager=LN_WORD(0x12bd0c4);
    if(!ln_readable(manager,0x4e64)) {memset(&ln_state,0,sizeof ln_state);return;}
    int deps=vclitter_dependencies();
    uint32_t now=GetTickCount();
    if(deps!=1) {vl_reset(&ln_state,&ln_api);return;}
    if((uint32_t)(now-ln_last_sample)<250u)return;
    ln_last_sample=now;
    VlFrame f={0};f.now=now;
    if(!ln_noted){ln_noted=1;vclitter_note("RUNNING: bounded contextual paper/leaves; at most four owned effects.\n");}
    if((ln_call(LN_IS_PAUSE_MENU_ACTIVE,0,NULL)&0xffu)||(ln_call(LN_IS_SCREEN_FADED_OUT,0,NULL)&0xffu)||
       (ln_call(LN_IS_SCREEN_FADING_OUT,0,NULL)&0xffu)||LN_WORD(0x129475c))goto update;
    uint32_t player=ln_call(LN_GET_PLAYER_ID,0,NULL),ped=0,a1[1]={player};
    if(!(ln_call(LN_IS_PLAYER_PLAYING,1,a1)&0xffu))goto update;
    uint32_t a2[2]={player,(uint32_t)(uintptr_t)&ped};ln_call(LN_GET_PLAYER_CHAR,2,a2);a1[0]=ped;
    if(!ped||!(ln_call(LN_DOES_CHAR_EXIST,1,a1)&0xffu)||(ln_call(LN_IS_CHAR_DEAD,1,a1)&0xffu)||
       (ln_call(LN_IS_CHAR_IN_WATER,1,a1)&0xffu)||(ln_call(LN_IS_CHAR_IN_ANY_BOAT,1,a1)&0xffu)||
       (ln_call(LN_IS_CHAR_IN_ANY_HELI,1,a1)&0xffu)||(ln_call(LN_IS_CHAR_IN_ANY_PLANE,1,a1)&0xffu)||
       (ln_call(LN_IS_CHAR_WAITING_FOR_WORLD_COLLISION,1,a1)&0xffu))goto update;
    uint32_t interior=0,room=0;float height=0;
    a2[0]=ped;a2[1]=(uint32_t)(uintptr_t)&interior;ln_call(LN_GET_INTERIOR_FROM_CHAR,2,a2);
    a2[1]=(uint32_t)(uintptr_t)&room;ln_call(LN_GET_KEY_FOR_CHAR_IN_ROOM,2,a2);
    a2[1]=(uint32_t)(uintptr_t)&height;ln_call(LN_GET_CHAR_HEIGHT_ABOVE_GROUND,2,a2);
    if(interior||room||!ln_finite(height)||height>5.0f||height<0)goto update;
    uint32_t p[4]={ped,(uint32_t)(uintptr_t)&f.x,(uint32_t)(uintptr_t)&f.y,(uint32_t)(uintptr_t)&f.z};
    ln_call(LN_GET_CHAR_COORDINATES,4,p);
    f.wind=LN_FLOAT(0x12ddeb4);f.ready=1;
update:
    vl_update(&ln_state,&ln_api,&f);
}
