/* The decision part of VCBudget, kept free of Windows calls so it can be tested on its own.
 * All sizes are MiB. Call once per sample; the return value is the extra to apply now. */
#ifndef BUDGET_POLICY_H
#define BUDGET_POLICY_H

typedef struct {
  int start, max, step;      /* first value, ceiling, and one move */
  int growFree, growGap;     /* grow only while at least this much is free */
  int lowFree, lowGap;       /* below this, give one step back per sample */
  int stopFree, stopGap;     /* below this, give everything back at once */
  int growRam;               /* grow only with this much physical memory available */
} BudgetPolicy;

typedef struct { int extra; int calm; } BudgetState;

enum { BUDGET_CALM_SAMPLES = 5 };   /* good samples in a row before one step up */

static int budget_next(const BudgetPolicy *p, BudgetState *s, int freeMiB, int gapMiB, int ramMiB) {
  if (freeMiB < p->stopFree || gapMiB < p->stopGap) {
    s->extra = 0;
    s->calm = 0;
  } else if (freeMiB < p->lowFree || gapMiB < p->lowGap) {
    s->extra = s->extra > p->step ? s->extra - p->step : 0;
    s->calm = 0;
  } else if (s->extra < p->max && freeMiB >= p->growFree && gapMiB >= p->growGap && ramMiB >= p->growRam) {
    if (++s->calm >= BUDGET_CALM_SAMPLES) {
      s->extra = s->extra + p->step < p->max ? s->extra + p->step : p->max;
      s->calm = 0;
    }
  } else {
    s->calm = 0;
  }
  return s->extra;
}
#endif
