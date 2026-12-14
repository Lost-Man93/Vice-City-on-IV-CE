/* ds5rpf.h - controller sounds and maps from update\pc\audio\Sfx\controlleraudio.rpf (Claude, 2026-12-02), read with
 * common/rpf2.h. The archive is written by local/ds5native-2026-12-02/tools/build_controlleraudio.py (FourFury 0.13.3).
 * Samples are 48 kHz signed 16-bit PCM, 1 or 2 channels. Each is loaded on first use and kept for the session: a few MB
 * in use instead of the whole set, which matters in the 32-bit game process. */
#ifndef DS5RPF_H
#define DS5RPF_H
#include "../common/rpf2.h"

typedef struct { const short *pcm; unsigned frames, channels; } Ds5Sample;
static Rpf2 r_arc;
static Ds5Sample **r_sample;                       /* by file index; NULL until first use */

/* Returns the number of files indexed, 0 when the archive is missing or malformed (controller sounds off). */
static unsigned ds5_rpf_open(const char *path) {
    unsigned n = rpf2_open(&r_arc, path);
    if (n && !(r_sample = (Ds5Sample **)rpf2_alloc(n * sizeof *r_sample))) { rpf2_close(&r_arc); n = 0; }
    return n;
}
/* Whole member as bytes (caller frees with HeapFree); NULL if absent. */
static unsigned char *ds5_rpf_read(const char *path, unsigned *size) { return rpf2_load(&r_arc, rpf2_find(&r_arc, path), size); }
static Ds5Sample *r_parse_wav(unsigned char *b, unsigned n) {
    if (n < 44 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) return NULL;
    unsigned p = 12, ch = 0, rate = 0, bits = 0, fmt = 0; const unsigned char *data = NULL; unsigned dlen = 0;
    while (p + 8 <= n) {
        unsigned len = *(const unsigned *)(b + p + 4);
        if (len > n - p - 8) len = n - p - 8;
        if (!memcmp(b + p, "fmt ", 4) && len >= 16) {
            fmt = *(const unsigned short *)(b + p + 8); ch = *(const unsigned short *)(b + p + 10);
            rate = *(const unsigned *)(b + p + 12); bits = *(const unsigned short *)(b + p + 22);
        } else if (!memcmp(b + p, "data", 4)) { data = b + p + 8; dlen = len; }
        p += 8 + len + (len & 1);
    }
    if (!data || (fmt != 1 && fmt != 0xFFFE) || bits != 16 || rate != 48000 || (ch != 1 && ch != 2)) return NULL;
    Ds5Sample *s = (Ds5Sample *)HeapAlloc(GetProcessHeap(), 0, sizeof *s); if (!s) return NULL;
    s->pcm = (const short *)data; s->channels = ch; s->frames = dlen / (2u * ch);
    return s;
}
/* Sample by archive path ("RESIDENT/COLLISIONS/GLASS_SMASH_1.wav", "vehicles/RIG_1/x.wav"), loaded on first use. */
static Ds5Sample *ds5_sample(const char *path) {
    const Rpf2File *f = rpf2_find(&r_arc, path); if (!f) return NULL;
    PVOID volatile *slot = (PVOID volatile *)&r_sample[f - r_arc.files];
    Ds5Sample *s = (Ds5Sample *)InterlockedCompareExchangePointer(slot, NULL, NULL);
    if (s) return s;
    unsigned n; unsigned char *b = rpf2_load(&r_arc, f, &n); if (!b) return NULL;
    s = r_parse_wav(b, n);
    if (!s) { rpf2_free(b); return NULL; }
    Ds5Sample *won = (Ds5Sample *)InterlockedCompareExchangePointer(slot, s, NULL);
    if (won) { rpf2_free(b); rpf2_free(s); s = won; }                /* another thread loaded it first */
    return s;
}
/* Every archive path under a folder prefix, e.g. "vehicles/RIG_1/" (for bank role selection). */
static unsigned ds5_rpf_list(const char *prefix, const char **out, unsigned max) {
    size_t pl = strlen(prefix); unsigned k = 0;
    for (unsigned i = 0; i < r_arc.count && k < max; i++) {
        const char *a = r_arc.files[i].path;
        if (rpf2_same(a, prefix, pl) && !strchr(a + pl, '/')) out[k++] = a;
    }
    return k;
}
#endif
