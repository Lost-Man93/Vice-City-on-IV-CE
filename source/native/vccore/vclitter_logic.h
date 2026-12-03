#ifndef VCLITTER_LOGIC_H
#define VCLITTER_LOGIC_H
#include <stdint.h>
/* Standalone policy. The adapter obtains current game state and exact map
 * queries; this part never dereferences engine memory or owns an engine hook. */
enum { VL_PAPER=1, VL_LEAVES=2, VL_SLOTS=4 };
typedef struct { uint32_t handle, born; float x,y,z; unsigned kind; } VlSlot;
typedef struct {
    VlSlot slots[VL_SLOTS];
    uint32_t last_check,last_spawn;
    unsigned cursor, initialized;
} VlState;
typedef struct { uint32_t now; int ready; float x,y,z,wind; } VlFrame;
typedef struct {
    /* Returns common category bits across center and the 1.5m domain margin;
     * validates native ground, water, and source-derived map triangles. */
    unsigned (*query)(float,float,float,float *);
    uint32_t (*start)(unsigned,float,float,float,float);
    /* Adapter must STOP then REMOVE, including cleanup-manager ownership. */
    void (*remove)(uint32_t);
    void (*evolve)(uint32_t,float);
} VlApi;
void vl_reset(VlState *,const VlApi *);
void vl_update(VlState *,const VlApi *,const VlFrame *);
#endif
