#include "vclitter_logic.h"
#include <string.h>

static int vl_finite(float x) { return x==x && x>-100000.0f && x<100000.0f; }
static float vl_abs(float x) {return x<0?-x:x;}
static void vl_drop(VlSlot *p,const VlApi *a) {
    uint32_t h=p->handle;
    memset(p,0,sizeof *p);
    if(h)a->remove(h);
}
void vl_reset(VlState *s,const VlApi *a) {
    for(unsigned i=0;i<VL_SLOTS;i++)vl_drop(&s->slots[i],a);
    s->initialized=0;
}
void vl_update(VlState *s,const VlApi *a,const VlFrame *f) {
    if(!f->ready || !vl_finite(f->x)||!vl_finite(f->y)||!vl_finite(f->z)||
       !vl_finite(f->wind)||f->wind<0.08f||f->wind>1.001f) {
        vl_reset(s,a);return;
    }
    if(!s->initialized) {
        s->initialized=1;s->last_check=f->now-250u;s->last_spawn=f->now-2250u;
    }
    if((uint32_t)(f->now-s->last_check)<250u)return;
    /* No catch-up loop after a loading stall. At most one native create and
     * four owned removals per update, independently of elapsed time. */
    s->last_check=f->now;
    unsigned empty=VL_SLOTS;
    for(unsigned i=0;i<VL_SLOTS;i++) {
        VlSlot *p=&s->slots[i];
        if(p->handle) {
            float dx=p->x-f->x,dy=p->y-f->y,gz=0;
            if((uint32_t)(f->now-p->born)>=6000u ||dx*dx+dy*dy>1024.0f ||
               vl_abs(p->z-f->z)>6.0f ||
               !(a->query(p->x,p->y,p->z+1.0f,&gz)&p->kind) ||
               !vl_finite(gz)||vl_abs((p->z-0.12f)-gz)>0.35f)vl_drop(p,a);
            else a->evolve(p->handle,f->wind);
        }
        if(!p->handle&&empty==VL_SLOTS)empty=i;
    }
    /* Actual engine weather wind sets density through interval and motion.
     * At maximum wind the lower bound is 750ms; calm weather is quieter. */
    uint32_t interval=2250u-(uint32_t)(1500.0f*f->wind);
    if(empty==VL_SLOTS||(uint32_t)(f->now-s->last_spawn)<interval)return;
    s->last_spawn=f->now;
    static const float offsets[16][2]={
        {8,0},{5.657f,5.657f},{0,8},{-5.657f,5.657f},
        {-8,0},{-5.657f,-5.657f},{0,-8},{5.657f,-5.657f},
        {14,0},{9.899f,9.899f},{0,14},{-9.899f,9.899f},
        {-14,0},{-9.899f,-9.899f},{0,-14},{9.899f,-9.899f}};
    /* Four candidates per pulse is a strict collision-query budget, including
     * when no eligible terrain exists. Different pulses cover all directions. */
    for(unsigned attempt=0;attempt<4;attempt++) {
        unsigned j=s->cursor++&15u;
        float x=f->x+offsets[j][0],y=f->y+offsets[j][1],z=0;
        int crowded=0;
        for(unsigned i=0;i<VL_SLOTS;i++) {
            VlSlot *p=&s->slots[i];float dx=p->x-x,dy=p->y-y;
            if(p->handle&&dx*dx+dy*dy<36.0f)crowded=1;
        }
        if(crowded)continue;
        unsigned bits=a->query(x,y,f->z+2.0f,&z)&3u;
        if(!bits||!vl_finite(z)||vl_abs(z-f->z)>5.0f)continue;
        /* Tree-lined pavement can support both categories. Alternate there;
         * a leaf-only garden can never generate paper. */
        unsigned kind=(bits==3u)?((j&1u)?VL_LEAVES:VL_PAPER):bits;
        uint32_t handle=a->start(kind,x,y,z+0.12f,f->wind);
        if(handle) {
            VlSlot *p=&s->slots[empty];
            *p=(VlSlot){handle,f->now,x,y,z+0.12f,kind};
        }
        /* A failed native call is bounded too; retry only next interval. */
        return;
    }
}
