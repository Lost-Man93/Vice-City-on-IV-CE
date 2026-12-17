/* The address-space reserve of VCBudget 3, kept free of Windows calls so it can be tested on its own.
 * All sizes are MiB. At start the plugin reserves one contiguous block (no memory is committed, so it costs
 * no RAM). Small allocations then cannot split that block. When the 32-bit space runs low it is released,
 * which hands the game and the graphics driver one large contiguous gap at the moment they need it. When
 * space recovers well past the growth limit, it is taken again, at most GUARD_MAX_REARMS times. */
#ifndef GUARD_POLICY_H
#define GUARD_POLICY_H

typedef struct {
  int size;                   /* MiB reserved; 0 turns the reserve off */
  int releaseFree, releaseGap; /* release when free or largest gap falls below these */
  int rearmFree, rearmGap;    /* take it again only when this much is free with the block released */
} GuardPolicy;

typedef struct { int held; int rearms; } GuardState;

enum { GUARD_KEEP = 0, GUARD_RELEASE = -1, GUARD_TAKE = 1, GUARD_MAX_REARMS = 3 };

/* freeMiB and gapMiB are measured with the block counted as used while it is held. */
static int guard_next(const GuardPolicy *p, const GuardState *s, int freeMiB, int gapMiB) {
  if (p->size <= 0) return GUARD_KEEP;
  if (s->held) return (freeMiB < p->releaseFree || gapMiB < p->releaseGap) ? GUARD_RELEASE : GUARD_KEEP;
  if (s->rearms < GUARD_MAX_REARMS && freeMiB >= p->rearmFree && gapMiB >= p->rearmGap) return GUARD_TAKE;
  return GUARD_KEEP;
}

/* Thresholds from the budget limits: release before the budget would give everything back, and take the
 * block again only if afterwards there is still room to grow, so the two never chase each other. */
static GuardPolicy guard_policy(int size, int lowFree, int lowGap, int growFree, int growGap) {
  GuardPolicy g = {size, lowFree, lowGap, growFree + size, (growGap > size ? growGap : size) + size};
  return g;
}
#endif
