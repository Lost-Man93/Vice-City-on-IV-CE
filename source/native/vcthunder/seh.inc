/* seh.inc - FP_TRY { ... } FP_EXCEPT { ... } for Project Thunder CE in VCCore (Claude, 2026-12-02).
 *
 * The published ProjectThunderCE.cpp (1.7) includes "seh.inc" but the repository does not contain it. This is a
 * reconstruction of the design the 1.7 binary shows (its handler at 0x6C155180, disassembled): MinGW has no __try on
 * x86, so a first-in-line vectored exception handler watches a per-thread stack of guards (TLS); a hardware fault
 * inside a guard - access violation, in-page error, illegal or privileged instruction, array bounds, integer divide
 * by zero, misalignment, the same seven codes - ends that guard and continues at its FP_EXCEPT branch, with the
 * thread's SEH chain (fs:[0]) put back as it was when the guard began (game code the guard called may have pushed
 * frames). Any other exception, or one outside a guard, is left to the normal handlers.
 *
 * One difference from 1.7: 1.7 jumped out of the exception handler itself; here the handler only points the faulting
 * thread at fp_recover() and returns EXCEPTION_CONTINUE_EXECUTION, so Windows (or Wine/Proton) finishes dispatching
 * the exception normally, and the jump back to the guard happens in ordinary code. */
#pragma once
#include <windows.h>

struct FpGuard {
    void *jb[5];                 /* __builtin_setjmp buffer */
    FpGuard *prev;               /* enclosing guard on this thread */
    void *fs0;                   /* SEH chain head when the guard began */
    DWORD code; void *addr;      /* the fault, for an FP_EXCEPT that wants it */
    volatile int active;
};
static DWORD fp_tls = TLS_OUT_OF_INDEXES;
static inline FpGuard *fp_top() { return fp_tls == TLS_OUT_OF_INDEXES ? nullptr : (FpGuard *)TlsGetValue(fp_tls); }
static inline void *fp_fs0() { void *v; __asm__ volatile("movl %%fs:0, %0" : "=r"(v)); return v; }

extern "C" __attribute__((noreturn, used)) void fp_recover() {
    FpGuard *g = fp_top();                       /* the guard the fault happened in (still on top) */
    TlsSetValue(fp_tls, g->prev);
    __asm__ volatile("movl %0, %%fs:0" : : "r"(g->fs0) : "memory");
    __builtin_longjmp(g->jb, 1);
}
static bool fp_catches(DWORD c) {
    switch (c) {
    case 0xC0000005: case 0xC0000006: case 0xC000001D: case 0xC000008C: case 0xC0000094: case 0xC0000096: case 0x80000002:
        return true;
    }
    return false;
}
static LONG CALLBACK fp_veh(EXCEPTION_POINTERS *e) {
    FpGuard *g = fp_top();
    if (!g || !g->active || !fp_catches(e->ExceptionRecord->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
    g->active = 0;
    g->code = e->ExceptionRecord->ExceptionCode; g->addr = e->ExceptionRecord->ExceptionAddress;
    e->ContextRecord->Eip = (DWORD)(uintptr_t)&fp_recover;   /* esp stays: a valid stack for fp_recover */
    e->ContextRecord->Esp &= ~(DWORD)15;                     /* 16-byte aligned, as a call site would be */
    e->ContextRecord->Esp -= 4;                              /* room for a (never used) return address */
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void FpSehInit() {
    if (fp_tls != TLS_OUT_OF_INDEXES) return;
    fp_tls = TlsAlloc();
    if (fp_tls != TLS_OUT_OF_INDEXES) AddVectoredExceptionHandler(1, fp_veh);
}
struct FpScope {
    FpGuard g;
    FpScope() {
        g.prev = fp_top(); g.fs0 = fp_fs0(); g.code = 0; g.addr = nullptr; g.active = 1;
        if (fp_tls != TLS_OUT_OF_INDEXES) TlsSetValue(fp_tls, &g);
    }
    ~FpScope() { if (fp_tls != TLS_OUT_OF_INDEXES && fp_top() == &g) TlsSetValue(fp_tls, g.prev); }
};
#define FP_TRY if (FpScope fp_scope_; __builtin_setjmp(fp_scope_.g.jb) == 0)
#define FP_EXCEPT else
