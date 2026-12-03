/* ds5mix.h - controller mixer (Claude, 2026-12-02). Replaces the XAudio2 engine of the old GTA_IV_DualSense.asi.
 *
 * Everything runs at 48 kHz (controlleraudio.rpf is normalised to it). Two buses:
 *   haptics - every gameplay sound, never audible from the pad (user, 2026-12-02: "i want all the haptics,
 *             period, but only want [the] listed sounds coming out the controller");
 *   speaker - only the sounds the user listed: wanted music, siren, phone ring, the caller's lines.
 * Haptic levels follow the old plugin (local/ds5native-2026-12-02/SPEC.md, "Mixer"):
 *   categories 0 engine, 1 impact, 2 weapon, 3 ambient; factor = intensity[category] x Master
 *   one-shot: vol = factor x level, 120 ms burst limiter above 0.8, dropped below 0.0005, <= 2.5, 24 voices
 *   loop slots 0 engine, 1 road/water, 2 ambient, 3 nearby engine: vol -> min(2, factor x level) and
 *   pitch -> target smoothed over ~60 ms, pitch 0.15-3, a stopped slot is released below 0.002.
 * The game thread calls the mx_* commands; the output thread pulls frames with mx_render. */
#ifndef DS5MIX_H
#define DS5MIX_H
#include "ds5rpf.h"

enum { MX_ENGINE, MX_IMPACT, MX_WEAPON, MX_AMBIENT, MX_CATS };
enum { MX_ONES = 24, MX_LOOPS = 4, MX_SPK = 4 };
typedef struct { Ds5Sample *s; double pos; float vol, pitch; } MxOne;
typedef struct { Ds5Sample *s; double pos; float level, ptarget, vol, pitch; int cat, stopping; } MxLoop;
typedef struct { Ds5Sample *s; double pos; float vol, target; int loop, active; } MxSpk;

static CRITICAL_SECTION mx_cs; static int mx_ready;
static MxOne mx_one[MX_ONES]; static MxLoop mx_loop[MX_LOOPS]; static MxSpk mx_spk[MX_SPK];
static volatile float mx_int[MX_CATS] = { 1, 1, 1, 1 }, mx_master = 1.f, mx_spkvol = 1.f;
static volatile LONG mx_hd = 1;                 /* haptics engine available (pad connected) */
static float mx_burst; static ULONGLONG mx_burst_t;

/* external speaker stream (wanted music): mono 48 kHz ring (2.7 s), filled by mx_spk_feed / mx_feed_gap */
#define MX_FEED 131072u
static float mx_feed[MX_FEED]; static volatile LONG mx_fw, mx_fr; static double mx_feed_phase; static float mx_feed_last;

static void mx_init(void) { if (!mx_ready) { InitializeCriticalSection(&mx_cs); mx_ready = 1; } }
static float mx_factor(int cat) {
    float f = (cat >= 0 && cat < MX_CATS ? mx_int[cat] : 1.f) * mx_master;
    return f < 0 ? 0 : f;
}
/* One-shot haptic sample by archive path. Returns 1 when it starts. */
static int mx_play(const char *path, int cat, float level, float pitch) {
    if (!mx_ready || !mx_hd) return 0;
    Ds5Sample *s = ds5_sample(path); if (!s) return 0;
    float v = mx_factor(cat) * (level > 0 ? level : 1.f);
    ULONGLONG now = GetTickCount64();
    EnterCriticalSection(&mx_cs);
    if (now - mx_burst_t > 120) { mx_burst = 0; mx_burst_t = now; }
    if (mx_burst > 0.8f) v *= 0.8f / ((mx_burst - 0.8f) + 0.8f);
    mx_burst += v;
    int ok = 0;
    if (v > 0.0005f) {
        if (v > 2.5f) v = 2.5f;
        for (int i = 0; i < MX_ONES; i++) if (!mx_one[i].s) {
            mx_one[i].s = s; mx_one[i].pos = 0; mx_one[i].vol = v; mx_one[i].pitch = pitch > 0.05f ? pitch : 1.f; ok = 1; break;
        }
    }
    LeaveCriticalSection(&mx_cs);
    return ok;
}
/* Loop slot: same path keeps playing with the new level/pitch; a new path restarts the slot. NULL or level <= 0 stops. */
static void mx_loop_set(int slot, const char *path, float level, int cat, float pitch) {
    if (!mx_ready || slot < 0 || slot >= MX_LOOPS) return;
    Ds5Sample *s = path ? ds5_sample(path) : NULL;
    EnterCriticalSection(&mx_cs);
    MxLoop *l = &mx_loop[slot];
    if (!s || level <= 0) { if (l->s) { l->stopping = 1; l->level = 0; } }
    else {
        if (l->s != s) { l->s = s; l->pos = 0; l->vol = 0; l->pitch = pitch > 0 ? pitch : 1.f; }
        l->level = level; l->cat = cat; l->ptarget = pitch > 0 ? pitch : 1.f; l->stopping = 0;
    }
    LeaveCriticalSection(&mx_cs);
}
static void mx_loop_stop(int slot) { mx_loop_set(slot, NULL, 0, 0, 1.f); }
/* Speaker voices (only the user's listed sounds): id 0 siren, 1 ringtone, 2 caller line, 3 heartbeat. */
static void mx_spk_play(int id, const char *path, float vol, int loop) {
    if (!mx_ready || id < 0 || id >= MX_SPK) return;
    Ds5Sample *s = path ? ds5_sample(path) : NULL;
    EnterCriticalSection(&mx_cs);
    MxSpk *v = &mx_spk[id];
    if (!s) v->active = 0;
    else {
        if (v->s != s || !v->active) { v->s = s; v->pos = 0; v->vol = loop ? 0 : vol; }
        v->target = vol; v->loop = loop; v->active = 1;
    }
    LeaveCriticalSection(&mx_cs);
}
static void mx_spk_stop(int id) { if (mx_ready && id >= 0 && id < MX_SPK) mx_spk[id].active = 0; }
static int mx_spk_busy(int id) { return mx_ready && id >= 0 && id < MX_SPK && mx_spk[id].active; }
/* External stream for the pad speaker (wanted music), any rate, 16-bit, 1-2 channels: resampled to 48 kHz mono. */
static void mx_spk_feed(const short *pcm, unsigned frames, unsigned rate, unsigned ch, float gain) {
    if (!rate || !ch) return;
    double step = (double)rate / 48000.0;
    for (unsigned i = 0; i < frames; i++) {
        float x = 0; for (unsigned c = 0; c < ch; c++) x += pcm[i * ch + c]; x = x / (32768.f * ch) * gain;
        while (mx_feed_phase < 1.0) {
            LONG w = mx_fw; if ((ULONG)(w - mx_fr) >= MX_FEED) return;
            mx_feed[(ULONG)w & (MX_FEED - 1)] = mx_feed_last + (x - mx_feed_last) * (float)mx_feed_phase;
            InterlockedExchange(&mx_fw, w + 1);
            mx_feed_phase += step;
        }
        mx_feed_phase -= 1.0; mx_feed_last = x;
    }
}
/* silence into the stream ring: delays what follows by frames / 48000 s (aligns a stream decoded ahead of playback) */
static void mx_feed_gap(unsigned frames) {
    for (unsigned i = 0; i < frames; i++) {
        LONG w = mx_fw; if ((ULONG)(w - mx_fr) >= MX_FEED) return;
        mx_feed[(ULONG)w & (MX_FEED - 1)] = 0.f; InterlockedExchange(&mx_fw, w + 1);
    }
    mx_feed_last = 0.f;
}
static int mx_feed_idle(void) { return mx_fw == mx_fr; }
static inline float mx_frame(const Ds5Sample *s, double pos, float *right) {
    unsigned a = (unsigned)pos; float fr = (float)(pos - a); unsigned b = a + 1 < s->frames ? a + 1 : a;
    if (s->channels == 2) {
        float l = s->pcm[a * 2] + (s->pcm[b * 2] - s->pcm[a * 2]) * fr, r = s->pcm[a * 2 + 1] + (s->pcm[b * 2 + 1] - s->pcm[a * 2 + 1]) * fr;
        *right = r / 32768.f; return l / 32768.f;
    }
    float m = (s->pcm[a] + (s->pcm[b] - s->pcm[a]) * fr) / 32768.f; *right = m; return m;
}
/* Pull n frames: speaker (mono), haptic left, haptic right. */
static void mx_render(float *spk, float *hl, float *hr, unsigned n) {
    memset(spk, 0, n * sizeof(float)); memset(hl, 0, n * sizeof(float)); memset(hr, 0, n * sizeof(float));
    if (!mx_ready) return;
    const float a = n / 48.f / 60.f > 1.f ? 1.f : n / 48.f / 60.f;   /* smoothing per block, ~60 ms */
    EnterCriticalSection(&mx_cs);
    const int hd = mx_hd != 0;
    for (int i = 0; i < MX_ONES; i++) {
        MxOne *o = &mx_one[i]; if (!o->s) continue;
        for (unsigned k = 0; k < n; k++) {
            if (o->pos >= o->s->frames - 1) { o->s = NULL; break; }
            float r, l = mx_frame(o->s, o->pos, &r);
            if (hd) { hl[k] += l * o->vol; hr[k] += r * o->vol; }
            o->pos += o->pitch;
        }
    }
    for (int i = 0; i < MX_LOOPS; i++) {
        MxLoop *l = &mx_loop[i]; if (!l->s) continue;
        float target = hd && !l->stopping ? mx_factor(l->cat) * l->level : 0.f; if (target > 2.f) target = 2.f;
        float v0 = l->vol, v1 = v0 + (target - v0) * a, p = l->pitch + (l->ptarget - l->pitch) * a;
        if (p < 0.15f) p = 0.15f; if (p > 3.f) p = 3.f;
        for (unsigned k = 0; k < n; k++) {
            float v = v0 + (v1 - v0) * (float)k / (float)n, r, x = mx_frame(l->s, l->pos, &r);
            hl[k] += x * v; hr[k] += r * v;
            l->pos += p; if (l->pos >= l->s->frames - 1) l->pos -= l->s->frames - 1;
        }
        l->vol = v1; l->pitch = p;
        if (l->stopping && l->vol < 0.002f) { l->s = NULL; l->stopping = 0; l->vol = 0; }
    }
    const float sv = mx_spkvol;
    for (int i = 0; i < MX_SPK; i++) {
        MxSpk *v = &mx_spk[i]; if (!v->s) continue;
        float t = v->active ? v->target : 0.f, v0 = v->vol, v1 = v0 + (t - v0) * a;
        for (unsigned k = 0; k < n; k++) {
            if (v->pos >= v->s->frames - 1) { if (v->loop && v->active) v->pos = 0; else { v->s = NULL; v->active = 0; break; } }
            float r, x = mx_frame(v->s, v->pos, &r);
            spk[k] += 0.5f * (x + r) * (v0 + (v1 - v0) * (float)k / (float)n) * sv;
            v->pos += 1.0;
        }
        v->vol = v1;
        if (!v->active && v->vol < 0.002f) v->s = NULL;
    }
    LeaveCriticalSection(&mx_cs);
    LONG r = mx_fr, avail = mx_fw - r; unsigned m = avail < 0 ? 0 : (unsigned)avail; if (m > n) m = n;
    for (unsigned k = 0; k < m; k++) spk[k] += mx_feed[(ULONG)(r + (LONG)k) & (MX_FEED - 1)] * sv;
    InterlockedExchange(&mx_fr, r + (LONG)m);
}
#endif
