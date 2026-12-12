/* vcaudio.c - VCCore's own audio player, replacing bass.dll (Claude, 2026-12-02; plugin consolidation step 3c).
 *
 * VCMusic (music, VC2002 mission sounds, the controller-speaker tap) and Project Thunder used the BASS 2.4 library
 * (Un4seen, proprietary, plugins/VCMusic/bass.dll). This file implements exactly the part of the BASS API they call,
 * with BASS's signatures and behaviour, so both keep their code and get their functions from vca_proc("BASS_...")
 * instead of GetProcAddress on bass.dll:
 *   BASS_Init, BASS_ErrorGetCode, BASS_GetConfig (BUFFER, FLOATDSP), BASS_StreamCreateFile (file or memory; MP3 and
 *   WAV; LOOP, AUTOFREE, DECODE), BASS_StreamFree, BASS_ChannelPlay, BASS_ChannelPause, BASS_ChannelIsActive,
 *   BASS_ChannelSet/Get/SlideAttribute (VOL, PAN), BASS_ChannelIsSliding, BASS_ChannelSetDSP, BASS_ChannelGetInfo,
 *   BASS_ChannelSetFX / BASS_FXSetParameters / BASS_ChannelRemoveFX (DX8 PARAMEQ, ECHO, I3DL2REVERB),
 *   BASS_ChannelGetData (decoding channels, for tests).
 *
 * Decoding: MP3 with minimp3 (CC0, dependencies/minimp3-48e3a08), frame by frame from a memory-mapped file (no
 * up-front scan or read: a 9 MB track opens instantly); WAV PCM 8/16/24/32-bit and float. Each channel is processed
 * at its own rate (FX and DSP see the channel's data, as in BASS), then resampled (4-point Hermite) to 48 kHz,
 * volume/pan applied (BASS's linear pan; a mono channel plays at full level on both sides at pan 0) and mixed.
 * Output: XAudio2 (as the TV heartbeat already uses), one 48 kHz stereo float voice, 20 ms blocks, 4 queued
 * (BASS_CONFIG_BUFFER reports these 80 ms, which the controller-speaker tap uses to line the pad up with the TV).
 *
 * Archive (2026-12-02, user: "can you put the files in vcmusic some place more native and delete the loose files"):
 * VCMusic's Death, Wanted and VC2002 files are in update\pc\audio\Sfx\vcmusic.rpf (RPF2, unconverted, not in rpf.xml).
 * vca_archive_open/list/stream/text read it; a member plays in place from a view of just that member (64 KB-aligned),
 * like a loose file's mapping, so the archive never occupies the 32-bit address space as a whole.
 *
 * Effects. The user chose (2026-12-02) "Add the effects": Project Thunder's muffling, echo and reverb, which BASS ran
 * through Windows' DirectX 8 effect DMOs - and which Wine/Proton's dsdmo leaves as no-ops (measured on GE-Proton 11-12
 * and Proton-CachyOS 11.0: output bit-identical with and without them). They are implemented here with DX8's
 * parameters, ranges and defaults: PARAMEQ = RBJ peaking biquad (bandwidth in semitones; a centre above a third of the
 * channel's rate is refused, as DX8 does); ECHO = per-side delay lines with feedback and wet/dry mix; I3DL2REVERB =
 * room-HF filter, pre-delay, early-reflection taps and a 4-line feedback delay network whose decay time and HF ratio
 * follow the parameters (an implementation of the I3DL2 model, not Microsoft's code). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "../common/startup_log.h"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#define MINIMP3_NO_STDIO
#include "minimp3_ex.h"       /* includes minimp3.h; used for mp3dec_check_vbrtag (gapless trim) */

#define VCA_RATE 48000
#define VCA_BLOCK 960                    /* 20 ms */
#define VCA_QUEUE 4                      /* blocks queued in XAudio2: 80 ms */
#define VCA_NBUF 8
#define VCA_CHANS 64
#define VCA_FXS 128
enum { VE_OK = 0, VE_MEM = 1, VE_FILEOPEN = 2, VE_DRIVER = 3, VE_HANDLE = 5, VE_FORMAT = 6, VE_INIT = 8, VE_START = 9,
       VE_ALREADY = 14, VE_ILLTYPE = 19, VE_ILLPARAM = 20, VE_NOTAVAIL = 37, VE_ENDED = 45, VE_FILEFORM = 41 };
enum { ACT_STOPPED = 0, ACT_PLAYING = 1, ACT_PAUSED = 3 };
enum { ATTRIB_VOL = 2, ATTRIB_PAN = 3 };
enum { FX_ECHO = 3, FX_I3DL2 = 6, FX_PARAMEQ = 7 };
#define F_LOOP 4u
#define F_FLOAT 0x100u
#define F_AUTOFREE 0x40000u
#define F_DECODE 0x200000u
#define F_UNICODE 0x80000000u

typedef void (CALLBACK *VcaDspProc)(DWORD, DWORD, void *, DWORD, void *);
typedef struct { DWORD freq, chans, flags, ctype, origres, plugin, sample; const char *filename; } VcaInfo;
typedef struct { float center, bw, gain; } VcaEqP;
typedef struct { float wet, fb, ld, rd; BOOL pan; } VcaEchoP;
typedef struct { int room, roomHF; float rolloff, decay, hfratio; int refl; float refldelay; int rev; float revdelay, diff, dens, hfref; } VcaRevP;

/* ---------------- effects ---------------- */
typedef struct {
    float *pre; unsigned pre_len, pre_pos;          /* input history: reflections and late pre-delay */
    unsigned er_tap[6]; float er_g[6];              /* early reflection taps (samples back), gains (sign = side) */
    unsigned late_off;                              /* late reverb input tap */
    float ap_buf[2][1024]; unsigned ap_len[2], ap_pos[2]; float ap_g;
    float *line[4]; unsigned len[4], pos[4]; float g[4], damp[4], lp[4];
    float hf_a, hf_z;                               /* room HF one-pole */
    float er_gain, late_gain, late_norm;
} VcaRev;
typedef struct {
    DWORD h; int used, type, prio, chan; unsigned rate, chans;
    union { VcaEqP eq; VcaEchoP echo; VcaRevP rev; } p;
    float b0, b1, b2, a1, a2, s1[8], s2[8];        /* PARAMEQ (transposed direct form II per channel) */
    float *dl[2]; unsigned dlen[2], dpos[2];        /* ECHO */
    VcaRev *rv;                                     /* I3DL2REVERB */
} VcaFx;

/* ---------------- channels ---------------- */
typedef struct {
    DWORD h; int used, state, ended, primed, drain;
    DWORD flags, ctype; unsigned rate, chans;
    HANDLE file, map; const unsigned char *base, *data; size_t size; int mapped;
    int is_mp3; mp3dec_t mp3; size_t mp3_pos, mp3_start;
    unsigned mp3_skip, mp3_skip_left; uint64_t mp3_total, mp3_out;   /* LAME/Xing gapless: delay to drop, length (0 = unknown) */
    size_t wav_off, wav_len, wav_pos; unsigned wav_bits, wav_float, wav_align;
    float blk[MINIMP3_MAX_SAMPLES_PER_FRAME]; unsigned blk_frames, blk_pos;
    float hist[4][2]; double frac, step;
    float vol, pan, vol_from, vol_to; double slide_t, slide_len; int sliding;
    float gl, gr;                                   /* gains used at the end of the last block (ramps) */
    struct { VcaDspProc proc; void *user; int prio; DWORD h; } dsp[4]; int ndsp;
    int fx[6]; int nfx;                             /* indexes into g_fx */
    char name[MAX_PATH];
} VcaChan;

static CRITICAL_SECTION g_cs;
static volatile LONG g_csInit;
static VcaChan g_ch[VCA_CHANS];
static VcaFx g_fx[VCA_FXS];
static WORD g_gen = 1;
static volatile int g_err;
static int g_init, g_device;
static HANDLE g_thread, g_ready;
static volatile LONG g_stop;
static void *g_xa, *g_master, *g_voice;
static float g_out[VCA_NBUF][VCA_BLOCK * 2];
static char g_log[MAX_PATH];

static void vca_logf(const char *fmt, ...) {
    if (!g_log[0]) {
        HMODULE m = NULL; char p[MAX_PATH];
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&vca_logf, &m);
        DWORD n = GetModuleFileNameA(m, p, MAX_PATH); char *s = n && n < MAX_PATH ? strrchr(p, '\\') : NULL;
        if (!s) return;
        *s = 0; snprintf(g_log, sizeof g_log, "%s\\VCCore.log", p);
    }
    va_list a; va_start(a, fmt); vc_log_v(g_log, "audio: ", fmt, a); va_end(a);
}
static void lock(void) {
    if (InterlockedCompareExchange(&g_csInit, 1, 0) == 0) { InitializeCriticalSection(&g_cs); InterlockedExchange(&g_csInit, 2); }
    while (g_csInit != 2) Sleep(0);
    EnterCriticalSection(&g_cs);
}
static void unlock(void) { LeaveCriticalSection(&g_cs); }
static BOOL fail(int e) { g_err = e; return FALSE; }
static DWORD fail0(int e) { g_err = e; return 0; }
static VcaChan *chan_of(DWORD h) {
    unsigned i = (h & 0xFFFF) - 1;
    if (i >= VCA_CHANS || !g_ch[i].used || g_ch[i].h != h) return NULL;
    return &g_ch[i];
}
static VcaFx *fx_of(DWORD h) {
    unsigned i = (h & 0xFFFF) - 1;
    if (i >= VCA_FXS || !g_fx[i].used || g_fx[i].h != h) return NULL;
    return &g_fx[i];
}

/* ---------- effect maths ---------- */
static const float k_pi = 3.14159265358979f;
static float mb_gain(float mb) { return powf(10.f, mb / 2000.f); }
static void eq_coeffs(VcaFx *f) {
    float w0 = 2.f * k_pi * f->p.eq.center / (float)f->rate, A = powf(10.f, f->p.eq.gain / 40.f);
    float bw = f->p.eq.bw / 12.f, sw = sinf(w0), alpha = sw * sinhf(logf(2.f) / 2.f * bw * w0 / sw);
    float a0 = 1.f + alpha / A;
    f->b0 = (1.f + alpha * A) / a0; f->b1 = -2.f * cosf(w0) / a0; f->b2 = (1.f - alpha * A) / a0;
    f->a1 = -2.f * cosf(w0) / a0; f->a2 = (1.f - alpha / A) / a0;
}
static int fx_params_ok(int type, const void *par, unsigned rate) {
    if (type == FX_PARAMEQ) {
        const VcaEqP *p = (const VcaEqP *)par;
        return p->center >= 80.f && p->center <= 16000.f && p->center <= rate / 3.f && p->bw >= 1.f && p->bw <= 36.f &&
               p->gain >= -15.f && p->gain <= 15.f;
    }
    if (type == FX_ECHO) {
        const VcaEchoP *p = (const VcaEchoP *)par;
        return p->wet >= 0 && p->wet <= 100 && p->fb >= 0 && p->fb <= 100 && p->ld >= 1 && p->ld <= 2000 && p->rd >= 1 && p->rd <= 2000;
    }
    const VcaRevP *p = (const VcaRevP *)par;
    return p->room >= -10000 && p->room <= 0 && p->roomHF >= -10000 && p->roomHF <= 0 && p->rolloff >= 0 && p->rolloff <= 10 &&
           p->decay >= 0.1f && p->decay <= 20.f && p->hfratio >= 0.1f && p->hfratio <= 2.f && p->refl >= -10000 && p->refl <= 1000 &&
           p->refldelay >= 0 && p->refldelay <= 0.3f && p->rev >= -10000 && p->rev <= 2000 && p->revdelay >= 0 && p->revdelay <= 0.1f &&
           p->diff >= 0 && p->diff <= 100 && p->dens >= 0 && p->dens <= 100 && p->hfref >= 20 && p->hfref <= 20000;
}
/* one-pole low-pass y = (1-a)x + a y whose gain at w (rad/sample) is r (0<r<=1); DC gain 1 */
static float onepole_for(float r, float w) {
    if (r >= 0.9999f) return 0.f;
    float c = cosf(w), r2 = r * r;
    /* (1-a)^2 = r2 (1 - 2a c + a^2)  ->  (1-r2) a^2 - 2(1 - r2 c) a + (1 - r2) = 0 */
    float A = 1.f - r2, B = -2.f * (1.f - r2 * c), C = 1.f - r2, d = B * B - 4.f * A * C;
    if (d < 0) d = 0;
    float a = (-B - sqrtf(d)) / (2.f * A);
    return a < 0 ? 0 : a > 0.999f ? 0.999f : a;
}
static void rev_setup(VcaFx *f) {
    VcaRev *r = f->rv; const VcaRevP *p = &f->p.rev; float fs = (float)f->rate;
    float room = mb_gain((float)p->room);
    r->er_gain = room * mb_gain((float)p->refl);
    r->late_gain = room * mb_gain((float)p->rev);
    float w = 2.f * k_pi * (p->hfref < fs / 2.f ? p->hfref : fs * 0.45f) / fs;
    r->hf_a = onepole_for(mb_gain((float)p->roomHF), w);
    unsigned pre = (unsigned)(p->refldelay * fs);
    static const float tap_ms[6] = { 0.f, 3.1f, 5.3f, 7.9f, 10.7f, 14.3f };
    static const float tap_g[6] = { 0.62f, -0.55f, 0.47f, -0.41f, 0.34f, -0.29f };
    for (int i = 0; i < 6; i++) { r->er_tap[i] = pre + (unsigned)(tap_ms[i] * fs / 1000.f); r->er_g[i] = tap_g[i]; }
    r->late_off = pre + (unsigned)(p->revdelay * fs);
    r->ap_g = 0.7f * p->diff / 100.f;
    float dens = 0.6f + 0.4f * p->dens / 100.f;
    static const unsigned base[4] = { 1559, 1877, 2209, 2531 };            /* at 44.1 kHz, mutually prime */
    float gavg = 0;
    for (int i = 0; i < 4; i++) {
        unsigned n = (unsigned)(base[i] * dens * fs / 44100.f); if (n < 64) n = 64; if (n > r->len[i]) n = r->len[i];
        r->len[i] = n;
        r->g[i] = powf(10.f, -3.f * n / (fs * p->decay));
        float ghf = powf(10.f, -3.f * n / (fs * p->decay * p->hfratio));
        r->damp[i] = onepole_for(ghf >= r->g[i] ? 1.f : ghf / r->g[i], w);
        gavg += r->g[i] / 4.f;
    }
    r->late_norm = sqrtf(1.f - gavg * gavg) * 0.5f;
}
static void fx_reset(VcaFx *f) {
    memset(f->s1, 0, sizeof f->s1); memset(f->s2, 0, sizeof f->s2);
    for (int c = 0; c < 2; c++) if (f->dl[c]) { memset(f->dl[c], 0, f->dlen[c] * sizeof(float)); f->dpos[c] = 0; }
    if (f->rv) {
        VcaRev *r = f->rv; memset(r->pre, 0, r->pre_len * sizeof(float)); r->pre_pos = 0; r->hf_z = 0;
        memset(r->ap_buf, 0, sizeof r->ap_buf); r->ap_pos[0] = r->ap_pos[1] = 0;
        for (int i = 0; i < 4; i++) { memset(r->line[i], 0, r->len[i] * sizeof(float)); r->pos[i] = 0; r->lp[i] = 0; }
    }
}
static void fx_free(VcaFx *f) {
    for (int c = 0; c < 2; c++) if (f->dl[c]) HeapFree(GetProcessHeap(), 0, f->dl[c]);
    if (f->rv) { HeapFree(GetProcessHeap(), 0, f->rv->pre); for (int i = 0; i < 4; i++) HeapFree(GetProcessHeap(), 0, f->rv->line[i]); HeapFree(GetProcessHeap(), 0, f->rv); }
    memset(f, 0, sizeof *f);
}
static void fx_process(VcaFx *f, float *x, unsigned frames, unsigned ch) {
    if (f->type == FX_PARAMEQ) {
        for (unsigned c = 0; c < ch && c < 8; c++)
            for (unsigned i = 0; i < frames; i++) {
                float in = x[i * ch + c], y = f->b0 * in + f->s1[c];
                f->s1[c] = f->b1 * in - f->a1 * y + f->s2[c]; f->s2[c] = f->b2 * in - f->a2 * y; x[i * ch + c] = y;
            }
    } else if (f->type == FX_ECHO) {
        float wet = f->p.echo.wet / 100.f, fb = f->p.echo.fb / 100.f;
        unsigned dl = (unsigned)(f->p.echo.ld * f->rate / 1000.f), dr = (unsigned)(f->p.echo.rd * f->rate / 1000.f);
        if (dl >= f->dlen[0]) dl = f->dlen[0] - 1; if (dr >= f->dlen[1]) dr = f->dlen[1] - 1;
        for (unsigned i = 0; i < frames; i++)
            for (unsigned c = 0; c < ch && c < 2; c++) {
                unsigned d = c ? dr : dl, n = f->dlen[c];
                float *b = f->dl[c]; float delayed = b[(f->dpos[c] + n - d) % n], in = x[i * ch + c];
                b[f->dpos[c]] = in + delayed * fb; f->dpos[c] = (f->dpos[c] + 1) % n;
                x[i * ch + c] = in * (1.f - wet) + delayed * wet;
            }
    } else if (f->type == FX_I3DL2) {
        VcaRev *r = f->rv;
        for (unsigned i = 0; i < frames; i++) {
            float m = 0; for (unsigned c = 0; c < ch; c++) m += x[i * ch + c]; m /= (float)ch;
            r->hf_z = (1.f - r->hf_a) * m + r->hf_a * r->hf_z;
            r->pre[r->pre_pos] = r->hf_z;
            float el = 0, er = 0;
            for (int t = 0; t < 6; t++) {
                float v = r->pre[(r->pre_pos + r->pre_len - r->er_tap[t]) % r->pre_len] * r->er_g[t];
                if (t & 1) er -= v; else el += v;
            }
            float li = r->pre[(r->pre_pos + r->pre_len - r->late_off) % r->pre_len];
            r->pre_pos = (r->pre_pos + 1) % r->pre_len;
            for (int a = 0; a < 2; a++) {                       /* diffusion: two all-passes */
                float *buf = r->ap_buf[a]; unsigned n = r->ap_len[a]; float d = buf[r->ap_pos[a]];
                float y = -r->ap_g * li + d; buf[r->ap_pos[a]] = li + r->ap_g * y; r->ap_pos[a] = (r->ap_pos[a] + 1) % n; li = y;
            }
            float o[4], sum = 0;
            for (int k = 0; k < 4; k++) { o[k] = r->line[k][r->pos[k]]; sum += o[k]; }
            for (int k = 0; k < 4; k++) {                       /* Householder feedback, damping, decay */
                float v = o[k] - 0.5f * sum;
                r->lp[k] = (1.f - r->damp[k]) * v + r->damp[k] * r->lp[k];
                r->line[k][r->pos[k]] = li + r->lp[k] * r->g[k];
                r->pos[k] = (r->pos[k] + 1) % r->len[k];
            }
            float wl = el * r->er_gain + (o[0] + o[2]) * r->late_gain * r->late_norm;
            float wr = er * r->er_gain + (o[1] + o[3]) * r->late_gain * r->late_norm;
            if (ch == 1) x[i] += 0.5f * (wl + wr);
            else { x[i * ch] += wl; x[i * ch + 1] += wr; }
        }
    }
}

/* ---------- decoding ---------- */
static unsigned wav_parse(VcaChan *c) {
    const unsigned char *d = c->data; size_t n = c->size;
    if (n < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return 0;
    size_t p = 12; unsigned fmt = 0, got_fmt = 0;
    while (p + 8 <= n) {
        uint32_t len; memcpy(&len, d + p + 4, 4);
        if (!memcmp(d + p, "fmt ", 4) && len >= 16 && p + 8 + len <= n) {
            uint16_t tag, ch, align, bits; uint32_t rate;
            memcpy(&tag, d + p + 8, 2); memcpy(&ch, d + p + 10, 2); memcpy(&rate, d + p + 12, 4);
            memcpy(&align, d + p + 20, 2); memcpy(&bits, d + p + 22, 2);
            if (tag == 0xFFFE && len >= 40) memcpy(&tag, d + p + 32, 2);
            fmt = tag; c->chans = ch; c->rate = rate; c->wav_align = align; c->wav_bits = bits; got_fmt = 1;
        } else if (!memcmp(d + p, "data", 4) && got_fmt) {
            c->wav_off = p + 8; c->wav_len = len <= n - (p + 8) ? len : n - (p + 8); break;
        }
        p += 8 + len + (len & 1);
    }
    if (!got_fmt || !c->wav_len || !c->chans || c->chans > 2 || !c->rate || !c->wav_align) return 0;
    if (fmt == 1 && (c->wav_bits == 8 || c->wav_bits == 16 || c->wav_bits == 24 || c->wav_bits == 32)) c->wav_float = 0;
    else if (fmt == 3 && c->wav_bits == 32) c->wav_float = 1;
    else return 0;
    c->ctype = c->wav_float ? 0x50003 : 0x50001;
    return 1;
}
static unsigned mp3_probe(VcaChan *c) {
    mp3dec_init(&c->mp3);
    size_t p = 0;
    if (c->size > 10 && !memcmp(c->data, "ID3", 3))             /* skip an ID3v2 tag */
        p = 10 + (((size_t)(c->data[6] & 0x7F) << 21) | ((size_t)(c->data[7] & 0x7F) << 14) | ((size_t)(c->data[8] & 0x7F) << 7) | (c->data[9] & 0x7F));
    mp3dec_frame_info_t fi; float tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
    for (int tries = 0; tries < 64 && p < c->size; tries++) {
        size_t left = c->size - p; int avail = left > 16384 ? 16384 : (int)left;
        int s = mp3dec_decode_frame(&c->mp3, c->data + p, avail, tmp, &fi);
        if (!fi.frame_bytes) break;
        if (s > 0) {
            c->rate = (unsigned)fi.hz; c->chans = (unsigned)fi.channels; c->mp3_start = p + (size_t)fi.frame_offset;
            /* a LAME/Xing/Info first frame carries no audio and gives the encoder delay and padding, which BASS (like
               any gapless decoder) removes: the frame is skipped, delay+529 samples dropped, the length capped */
            uint32_t frames = 0; int delay = 0, padding = 0;
            int tag = mp3dec_check_vbrtag(c->data + c->mp3_start, fi.frame_bytes - fi.frame_offset, &frames, &delay, &padding);
            if (tag) {
                c->mp3_start = p + (size_t)fi.frame_bytes;
                if (tag > 0 && delay > 0) {
                    c->mp3_skip = (unsigned)delay;
                    uint64_t total = (uint64_t)frames * (uint64_t)s;
                    total = total > (uint64_t)delay ? total - (uint64_t)delay : 0;
                    if (padding > 0) total = total > (uint64_t)padding ? total - (uint64_t)padding : 0;
                    c->mp3_total = total;
                }
            }
            if (!c->mp3_skip) c->mp3_skip = 529;   /* no LAME delay given: BASS still drops the decoder's 529-sample delay */
            c->mp3_skip_left = c->mp3_skip; c->mp3_out = 0;
            mp3dec_init(&c->mp3); c->mp3_pos = c->mp3_start; c->ctype = 0x10005; return 1;
        }
        p += (size_t)fi.frame_bytes;
    }
    return 0;
}
static void src_rewind(VcaChan *c) {
    if (c->is_mp3) { mp3dec_init(&c->mp3); c->mp3_pos = c->mp3_start; c->mp3_skip_left = c->mp3_skip; c->mp3_out = 0; } else c->wav_pos = 0;
    c->blk_frames = c->blk_pos = 0;
}
/* next block of source frames into c->blk (float, interleaved, c->chans); 0 at the end */
static unsigned src_decode(VcaChan *c) {
    for (int loops = 0; loops < 2; loops++) {
        if (c->is_mp3) {
            mp3dec_frame_info_t fi; float tmp[MINIMP3_MAX_SAMPLES_PER_FRAME];
            while (c->mp3_pos < c->size) {
                size_t left = c->size - c->mp3_pos; int avail = left > 16384 ? 16384 : (int)left;
                int s = mp3dec_decode_frame(&c->mp3, c->data + c->mp3_pos, avail, tmp, &fi);
                if (!fi.frame_bytes) { c->mp3_pos = c->size; break; }
                c->mp3_pos += (size_t)fi.frame_bytes;
                if (s <= 0) continue;
                unsigned fc = (unsigned)fi.channels, first = 0;
                if (c->mp3_skip_left) { first = c->mp3_skip_left < (unsigned)s ? c->mp3_skip_left : (unsigned)s; c->mp3_skip_left -= first; }
                if (c->mp3_total) {
                    if (c->mp3_out >= c->mp3_total) { c->mp3_pos = c->size; break; }
                    if (c->mp3_out + (unsigned)s - first > c->mp3_total) s = (int)(first + (unsigned)(c->mp3_total - c->mp3_out));
                }
                if ((unsigned)s <= first) continue;
                for (int i = (int)first; i < s; i++) {
                    unsigned j = (unsigned)i - first;
                    if (c->chans == fc) for (unsigned k = 0; k < fc; k++) c->blk[j * c->chans + k] = tmp[i * fc + k];
                    else if (c->chans == 2) c->blk[j * 2] = c->blk[j * 2 + 1] = tmp[i * fc];
                    else c->blk[j] = 0.5f * (tmp[i * fc] + tmp[i * fc + 1]);
                }
                c->mp3_out += (unsigned)s - first;
                return (unsigned)s - first;
            }
        } else if (c->wav_pos < c->wav_len) {
            unsigned frames = (unsigned)((c->wav_len - c->wav_pos) / c->wav_align); if (frames > 1024) frames = 1024;
            const unsigned char *b = c->data + c->wav_off + c->wav_pos; unsigned bps = c->wav_bits / 8;
            for (unsigned i = 0; i < frames * c->chans; i++, b += bps) {
                float v;
                if (c->wav_float) memcpy(&v, b, 4);
                else if (bps == 1) v = ((int)b[0] - 128) / 128.f;
                else if (bps == 2) { int16_t s; memcpy(&s, b, 2); v = s / 32768.f; }
                else if (bps == 3) v = (float)(int32_t)(((uint32_t)b[0] << 8) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 24)) / 2147483648.f;
                else { int32_t s; memcpy(&s, b, 4); v = s / 2147483648.f; }
                c->blk[i] = v;
            }
            c->wav_pos += (size_t)frames * c->wav_align;
            if (frames) return frames;
        }
        if (!(c->flags & F_LOOP)) return 0;
        src_rewind(c);
    }
    return 0;
}
/* decode the next block and run it through the channel's FX/DSP chain (higher priority first, as BASS) */
static unsigned chan_block(VcaChan *c) {
    unsigned n = src_decode(c); if (!n) return 0;
    int order[10], k = 0;
    for (int i = 0; i < c->nfx; i++) order[k++] = i;
    for (int i = 0; i < c->ndsp; i++) order[k++] = 100 + i;
    for (int a = 1; a < k; a++) {                     /* stable sort by priority, descending */
        int v = order[a], pv = v < 100 ? g_fx[c->fx[v]].prio : c->dsp[v - 100].prio, b = a - 1;
        while (b >= 0) { int u = order[b], pu = u < 100 ? g_fx[c->fx[u]].prio : c->dsp[u - 100].prio; if (pu >= pv) break; order[b + 1] = u; b--; }
        order[b + 1] = v;
    }
    for (int i = 0; i < k; i++) {
        if (order[i] < 100) fx_process(&g_fx[c->fx[order[i]]], c->blk, n, c->chans);
        else c->dsp[order[i] - 100].proc(c->dsp[order[i] - 100].h, c->h, c->blk, n * c->chans * 4u, c->dsp[order[i] - 100].user);
    }
    c->blk_frames = n; c->blk_pos = 0;
    return n;
}
static int chan_pull(VcaChan *c, float out[2]) {   /* one source frame; 0 at the end */
    if (c->blk_pos >= c->blk_frames && !chan_block(c)) return 0;
    const float *f = c->blk + c->blk_pos * c->chans; c->blk_pos++;
    out[0] = f[0]; out[1] = c->chans > 1 ? f[1] : f[0];
    return 1;
}
static void chan_shift(VcaChan *c) {
    float nx[2];
    memmove(c->hist[0], c->hist[1], sizeof c->hist[0] * 3);
    if (chan_pull(c, nx)) { c->hist[3][0] = nx[0]; c->hist[3][1] = nx[1]; }
    else { c->hist[3][0] = c->hist[3][1] = 0; c->drain++; }
}
static float hermite(float xm1, float x0, float x1, float x2, float t) {
    float c0 = x0, c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}
static void chan_free_locked(VcaChan *c) {
    for (int i = 0; i < c->nfx; i++) fx_free(&g_fx[c->fx[i]]);
    if (c->mapped) { UnmapViewOfFile(c->base); if (c->mapped == 1) { CloseHandle(c->map); CloseHandle(c->file); } }
    memset(c, 0, sizeof *c);
}
static float slide_vol(VcaChan *c, double ms) {
    if (!c->sliding) return c->vol;
    c->slide_t += ms;
    if (c->slide_t >= c->slide_len) { c->sliding = 0; c->vol = c->vol_to; return c->vol; }
    c->vol = c->vol_from + (c->vol_to - c->vol_from) * (float)(c->slide_t / c->slide_len);
    return c->vol;
}
static void mix_chan(VcaChan *c, float *out) {
    if (!c->primed) { c->hist[0][0] = c->hist[0][1] = 0; for (int i = 1; i < 4; i++) { float f[2] = { 0, 0 }; if (!chan_pull(c, f)) c->drain++; c->hist[i][0] = f[0]; c->hist[i][1] = f[1]; } c->primed = 1; }
    float v0 = c->vol;
    float v1 = slide_vol(c, 1000.0 * VCA_BLOCK / VCA_RATE);
    float pan = c->pan < -1 ? -1 : c->pan > 1 ? 1 : c->pan;
    float pl = pan > 0 ? 1.f - pan : 1.f, pr = pan < 0 ? 1.f + pan : 1.f, gl1 = v1 * pl, gr1 = v1 * pr;
    float gl0 = c->gl < 0 ? v0 * pl : c->gl, gr0 = c->gr < 0 ? v0 * pr : c->gr;   /* ramp from the last block's gains */
    for (unsigned i = 0; i < VCA_BLOCK; i++) {
        if (c->drain >= 3) { c->ended = 1; break; }
        float t = (float)c->frac, gl = gl0 + (gl1 - gl0) * i / VCA_BLOCK, gr = gr0 + (gr1 - gr0) * i / VCA_BLOCK;
        float l = hermite(c->hist[0][0], c->hist[1][0], c->hist[2][0], c->hist[3][0], t);
        float r = hermite(c->hist[0][1], c->hist[1][1], c->hist[2][1], c->hist[3][1], t);
        out[i * 2] += l * gl; out[i * 2 + 1] += r * gr;
        c->frac += c->step;
        while (c->frac >= 1.0) { c->frac -= 1.0; chan_shift(c); }
    }
    c->gl = gl1; c->gr = gr1;
    if (c->ended) {
        c->state = ACT_STOPPED;
        if (c->flags & F_AUTOFREE) chan_free_locked(c);
    }
}
static void render(float *out) {
    memset(out, 0, sizeof(float) * VCA_BLOCK * 2);
    lock();
    for (int i = 0; i < VCA_CHANS; i++) {
        VcaChan *c = &g_ch[i];
        if (c->used && c->state == ACT_PLAYING && !(c->flags & F_DECODE)) mix_chan(c, out);
        else if (c->used && c->sliding) slide_vol(c, 1000.0 * VCA_BLOCK / VCA_RATE);   /* slides run while paused */
    }
    unlock();
    for (unsigned i = 0; i < VCA_BLOCK * 2; i++) out[i] = out[i] > 1.f ? 1.f : out[i] < -1.f ? -1.f : out[i];
}

/* ---------- output: XAudio2 ---------- */
typedef struct { UINT32 Flags, AudioBytes; const BYTE *pAudioData; UINT32 PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount; void *pContext; } VcaXBuf;
typedef struct { void *pCurrentBufferContext; UINT32 BuffersQueued; UINT64 SamplesPlayed; } VcaXState;
#define VCALL(o, slot, T) ((T)(*(void ***)(o))[slot])
static int xa_open(void) {
    HMODULE xa = LoadLibraryExW(L"xaudio2_9.dll", NULL, 0x800); if (!xa) xa = LoadLibraryExW(L"xaudio2_8.dll", NULL, 0x800);
    HRESULT (__stdcall *create)(void **, UINT32, UINT32) = xa ? (HRESULT (__stdcall *)(void **, UINT32, UINT32))GetProcAddress(xa, "XAudio2Create") : NULL;
    if (!create || FAILED(create(&g_xa, 0, 1)) || !g_xa) { vca_logf("no XAudio2 - VCCore's music and thunder sounds are off"); return 0; }
    WAVEFORMATEX f = { 3 /* IEEE float */, 2, VCA_RATE, VCA_RATE * 8, 8, 32, 0 };
    HRESULT hr = VCALL(g_xa, 7, HRESULT (__stdcall *)(void *, void **, UINT32, UINT32, UINT32, LPCWSTR, const void *, int))(g_xa, &g_master, 0, 0, 0, NULL, NULL, 6);
    if (FAILED(hr) || FAILED(VCALL(g_xa, 5, HRESULT (__stdcall *)(void *, void **, const WAVEFORMATEX *, UINT32, float, void *, const void *, const void *))(g_xa, &g_voice, &f, 0, 2.0f, NULL, NULL, NULL))) {
        vca_logf("XAudio2 voice failed (0x%08lX) - VCCore's music and thunder sounds are off", hr); return 0;
    }
    VCALL(g_voice, 19, HRESULT (__stdcall *)(void *, UINT32, UINT32))(g_voice, 0, 0);
    return 1;
}
static DWORD WINAPI mixer(LPVOID arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int out = g_device != 0 ? xa_open() : 1;
    g_init = out ? 1 : -1; SetEvent(g_ready);
    if (!out) return 0;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    unsigned next = 0; DWORD t0 = GetTickCount(); unsigned long long blocks = 0;
    while (!g_stop) {
        if (g_voice) {
            VcaXState s; memset(&s, 0, sizeof s);
            VCALL(g_voice, 25, void (__stdcall *)(void *, VcaXState *, UINT32))(g_voice, &s, 0);
            unsigned queued = s.BuffersQueued;
            while (queued < VCA_QUEUE) {
                render(g_out[next]);
                VcaXBuf b = { 0, sizeof g_out[next], (const BYTE *)g_out[next], 0, 0, 0, 0, 0, NULL };
                VCALL(g_voice, 21, HRESULT (__stdcall *)(void *, const VcaXBuf *, const void *))(g_voice, &b, NULL);
                next = (next + 1) % VCA_NBUF; queued++;
            }
            Sleep(4);
        } else {                                     /* "no sound" device: keep time, as BASS device 0 does */
            render(g_out[0]); blocks++;
            DWORD due = t0 + (DWORD)(blocks * 1000ull * VCA_BLOCK / VCA_RATE), now = GetTickCount();
            if ((LONG)(due - now) > 0) Sleep(due - now);
        }
    }
    return 0;
}

/* ---------------- the BASS API ---------------- */
static BOOL WINAPI vca_Init(int device, DWORD freq, DWORD flags, HWND win, const void *clsid) {
    (void)freq; (void)flags; (void)win; (void)clsid;
    lock();
    if (g_init == 2) { unlock(); WaitForSingleObject(g_ready, 5000); return fail(g_init > 0 ? VE_ALREADY : VE_DRIVER); }
    if (g_init) { int ok = g_init > 0; unlock(); return fail(ok ? VE_ALREADY : VE_DRIVER); }
    g_init = 2;                                            /* starting: a second caller waits for the result */
    g_device = device; g_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_thread = CreateThread(NULL, 0, mixer, NULL, 0, NULL);
    unlock();
    if (!g_thread || WaitForSingleObject(g_ready, 5000) != WAIT_OBJECT_0 || g_init != 1) { g_init = -1; SetEvent(g_ready); return fail(VE_DRIVER); }
    vca_logf("VCCore player ready (%s, %d Hz stereo float, %d ms buffer; MP3 by minimp3) - bass.dll is not used",
             g_voice ? "XAudio2" : "no output device", VCA_RATE, VCA_QUEUE * 1000 * VCA_BLOCK / VCA_RATE);
    g_err = VE_OK; return TRUE;
}
static int WINAPI vca_ErrorGetCode(void) { return g_err; }
static DWORD WINAPI vca_GetConfig(DWORD option) {
    if (option == 0) { g_err = VE_OK; return VCA_QUEUE * 1000 * VCA_BLOCK / VCA_RATE; }   /* BASS_CONFIG_BUFFER, ms */
    if (option == 25) { g_err = VE_OK; return 1; }                                       /* BASS_CONFIG_FLOATDSP */
    g_err = VE_ILLTYPE; return (DWORD)-1;
}
static DWORD chan_register(VcaChan *src, DWORD flags);
static DWORD WINAPI vca_StreamCreateFile(BOOL mem, const void *file, uint64_t offset, uint64_t length, DWORD flags) {
    if (g_init != 1) return fail0(VE_INIT);
    if (!file) return fail0(VE_FILEOPEN);
    VcaChan tmp; memset(&tmp, 0, sizeof tmp);
    if (mem) { tmp.data = (const unsigned char *)file + offset; tmp.size = (size_t)length; }
    else {
        tmp.file = (flags & F_UNICODE) ? CreateFileW((LPCWSTR)file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL)
                                       : CreateFileA((LPCSTR)file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (tmp.file == INVALID_HANDLE_VALUE) return fail0(VE_FILEOPEN);
        LARGE_INTEGER sz; GetFileSizeEx(tmp.file, &sz);
        tmp.map = sz.QuadPart ? CreateFileMappingA(tmp.file, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
        tmp.base = tmp.data = tmp.map ? (const unsigned char *)MapViewOfFile(tmp.map, FILE_MAP_READ, 0, 0, 0) : NULL;
        if (!tmp.data) { if (tmp.map) CloseHandle(tmp.map); CloseHandle(tmp.file); return fail0(VE_FILEOPEN); }
        tmp.mapped = 1; tmp.size = (size_t)sz.QuadPart;
        if (offset < tmp.size) { tmp.data += offset; tmp.size -= (size_t)offset; }
        if (length && length < tmp.size) tmp.size = (size_t)length;
        if (!(flags & F_UNICODE)) snprintf(tmp.name, sizeof tmp.name, "%s", (const char *)file);
    }
    return chan_register(&tmp, flags);
}
static void tmp_release(VcaChan *t) {
    if (t->mapped) { UnmapViewOfFile(t->base); if (t->mapped == 1) { CloseHandle(t->map); CloseHandle(t->file); } }
}
static DWORD chan_register(VcaChan *src, DWORD flags) {
    VcaChan tmp = *src;
    if (wav_parse(&tmp)) tmp.is_mp3 = 0;
    else if (mp3_probe(&tmp)) tmp.is_mp3 = 1;
    else { tmp_release(&tmp); return fail0(VE_FILEFORM); }
    tmp.flags = flags | F_FLOAT; tmp.vol = 1.f; tmp.gl = tmp.gr = -1.f;
    tmp.step = (double)tmp.rate / VCA_RATE; tmp.state = ACT_STOPPED; tmp.used = 1;
    lock();
    int i = 0; while (i < VCA_CHANS && g_ch[i].used) i++;
    if (i == VCA_CHANS) { unlock(); tmp_release(&tmp); return fail0(VE_MEM); }
    if (++g_gen == 0) g_gen = 1;
    tmp.h = ((DWORD)g_gen << 16) | (DWORD)(i + 1);
    g_ch[i] = tmp;
    DWORD h = tmp.h;
    unlock();
    g_err = VE_OK; return h;
}
static BOOL WINAPI vca_StreamFree(DWORD h) {
    lock(); VcaChan *c = chan_of(h); if (!c) { unlock(); return fail(VE_HANDLE); }
    chan_free_locked(c); unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelPlay(DWORD h, BOOL restart) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail(VE_HANDLE); }
    if (c->flags & F_DECODE) { unlock(); return fail(VE_NOTAVAIL); }
    if (restart || c->ended) { src_rewind(c); c->primed = 0; c->drain = 0; c->ended = 0; c->frac = 0; c->gl = c->gr = -1.f; }
    c->state = ACT_PLAYING; unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelPause(DWORD h) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail(VE_HANDLE); }
    if (c->state != ACT_PLAYING) { unlock(); return fail(c->flags & F_DECODE ? VE_NOTAVAIL : 24 /* BASS_ERROR_NOPLAY */); }
    c->state = ACT_PAUSED; unlock(); g_err = VE_OK; return TRUE;
}
static DWORD WINAPI vca_ChannelIsActive(DWORD h) {
    lock(); VcaChan *c = chan_of(h); DWORD s = c ? (DWORD)c->state : ACT_STOPPED;
    if (c && (c->flags & F_DECODE)) s = c->ended ? ACT_STOPPED : ACT_PLAYING;
    unlock(); g_err = c ? VE_OK : VE_HANDLE; return s;
}
static BOOL WINAPI vca_ChannelSetAttribute(DWORD h, DWORD a, float v) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail(VE_HANDLE); }
    if (a == ATTRIB_VOL) { c->vol = v < 0 ? 0 : v; c->sliding = 0; }
    else if (a == ATTRIB_PAN) c->pan = v < -1 ? -1 : v > 1 ? 1 : v;
    else { unlock(); return fail(VE_ILLTYPE); }
    unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelGetAttribute(DWORD h, DWORD a, float *v) {
    lock(); VcaChan *c = chan_of(h);
    if (!c || !v) { unlock(); return fail(c ? VE_ILLPARAM : VE_HANDLE); }
    if (a == ATTRIB_VOL) *v = c->vol; else if (a == ATTRIB_PAN) *v = c->pan; else { unlock(); return fail(VE_ILLTYPE); }
    unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelSlideAttribute(DWORD h, DWORD a, float v, DWORD ms) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail(VE_HANDLE); }
    if (a != ATTRIB_VOL) { unlock(); return fail(VE_ILLTYPE); }
    if (!ms) { c->vol = v < 0 ? 0 : v; c->sliding = 0; }
    else { c->vol_from = c->vol; c->vol_to = v < 0 ? 0 : v; c->slide_t = 0; c->slide_len = ms; c->sliding = 1; }
    unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelIsSliding(DWORD h, DWORD a) {
    lock(); VcaChan *c = chan_of(h); BOOL s = c && c->sliding && (a == 0 || a == ATTRIB_VOL);
    unlock(); g_err = c ? VE_OK : VE_HANDLE; return s;
}
static DWORD WINAPI vca_ChannelSetDSP(DWORD h, VcaDspProc proc, void *user, int prio) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail0(VE_HANDLE); }
    if (!proc || c->ndsp >= 4) { unlock(); return fail0(proc ? VE_MEM : VE_ILLPARAM); }
    DWORD d = (h & 0xFFFF0000u) | (DWORD)(0x100 * (c->ndsp + 1)) | (h & 0xFF);
    c->dsp[c->ndsp].proc = proc; c->dsp[c->ndsp].user = user; c->dsp[c->ndsp].prio = prio; c->dsp[c->ndsp].h = d; c->ndsp++;
    unlock(); g_err = VE_OK; return d;
}
static BOOL WINAPI vca_ChannelGetInfo(DWORD h, VcaInfo *info) {
    lock(); VcaChan *c = chan_of(h);
    if (!c || !info) { unlock(); return fail(c ? VE_ILLPARAM : VE_HANDLE); }
    memset(info, 0, sizeof *info);
    info->freq = c->rate; info->chans = c->chans; info->flags = c->flags; info->ctype = c->ctype; info->origres = c->is_mp3 ? 0 : c->wav_bits;
    info->filename = c->name[0] ? c->name : NULL;
    unlock(); g_err = VE_OK; return TRUE;
}
static DWORD WINAPI vca_ChannelSetFX(DWORD h, DWORD type, int prio) {
    if (type != FX_PARAMEQ && type != FX_ECHO && type != FX_I3DL2) return fail0(VE_ILLTYPE);
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); return fail0(VE_HANDLE); }
    int i = 0; while (i < VCA_FXS && g_fx[i].used) i++;
    if (i == VCA_FXS || c->nfx >= 6) { unlock(); return fail0(VE_MEM); }
    VcaFx *f = &g_fx[i]; memset(f, 0, sizeof *f);
    f->type = (int)type; f->prio = prio; f->chan = (int)(c - g_ch); f->rate = c->rate; f->chans = c->chans;
    int ok = 1;
    if (type == FX_PARAMEQ) { VcaEqP d = { 8000.f, 12.f, 0.f }; f->p.eq = d; if (f->p.eq.center > f->rate / 3.f) f->p.eq.center = f->rate / 3.f; eq_coeffs(f); }
    else if (type == FX_ECHO) {
        VcaEchoP d = { 50.f, 50.f, 500.f, 500.f, FALSE }; f->p.echo = d;
        for (int k = 0; k < 2; k++) { f->dlen[k] = f->rate * 2u + 2u; f->dl[k] = (float *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, f->dlen[k] * sizeof(float)); ok &= f->dl[k] != NULL; }
    } else {
        VcaRevP d = { -1000, -100, 0.f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.f, 100.f, 5000.f }; f->p.rev = d;
        f->rv = (VcaRev *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(VcaRev));
        if (f->rv) {
            VcaRev *r = f->rv; r->pre_len = (unsigned)(0.42f * f->rate) + 64; r->pre = (float *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, r->pre_len * sizeof(float));
            ok &= r->pre != NULL;
            for (int k = 0; k < 4; k++) { r->len[k] = (unsigned)(2531 * (float)f->rate / 44100.f) + 8; r->line[k] = (float *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, r->len[k] * sizeof(float)); ok &= r->line[k] != NULL; }
            r->ap_len[0] = (unsigned)(0.0047f * f->rate) + 1; r->ap_len[1] = (unsigned)(0.0113f * f->rate) + 1;
            if (r->ap_len[0] > 1024) r->ap_len[0] = 1024; if (r->ap_len[1] > 1024) r->ap_len[1] = 1024;
            if (ok) rev_setup(f);
        } else ok = 0;
    }
    if (!ok) { fx_free(f); unlock(); return fail0(VE_MEM); }
    if (++g_gen == 0) g_gen = 1;
    f->h = 0x80000000u | ((DWORD)g_gen << 16) | (DWORD)(i + 1); f->used = 1;
    c->fx[c->nfx++] = i;
    DWORD r = f->h; unlock(); g_err = VE_OK; return r;
}
static BOOL WINAPI vca_FXSetParameters(DWORD fxh, const void *par) {
    lock(); VcaFx *f = fx_of(fxh);
    if (!f) { unlock(); return fail(VE_HANDLE); }
    if (!par || !fx_params_ok(f->type, par, f->rate)) { unlock(); return fail(VE_ILLPARAM); }
    if (f->type == FX_PARAMEQ) { memcpy(&f->p.eq, par, sizeof f->p.eq); eq_coeffs(f); }
    else if (f->type == FX_ECHO) memcpy(&f->p.echo, par, sizeof f->p.echo);
    else {
        memcpy(&f->p.rev, par, sizeof f->p.rev);
        VcaRev *r = f->rv; for (int k = 0; k < 4; k++) r->len[k] = (unsigned)(2531 * (float)f->rate / 44100.f) + 8;
        rev_setup(f); fx_reset(f);
    }
    unlock(); g_err = VE_OK; return TRUE;
}
static BOOL WINAPI vca_ChannelRemoveFX(DWORD h, DWORD fxh) {
    lock(); VcaChan *c = chan_of(h); VcaFx *f = fx_of(fxh);
    if (!c || !f || f->chan != (int)(c - g_ch)) { unlock(); return fail(VE_HANDLE); }
    int idx = (int)(f - g_fx);
    for (int i = 0; i < c->nfx; i++) if (c->fx[i] == idx) { memmove(&c->fx[i], &c->fx[i + 1], sizeof(int) * (size_t)(c->nfx - i - 1)); c->nfx--; break; }
    fx_free(f); unlock(); g_err = VE_OK; return TRUE;
}
/* decoding channels only (tests): float samples at the channel's rate, FX and DSP applied */
static DWORD WINAPI vca_ChannelGetData(DWORD h, void *buf, DWORD len) {
    lock(); VcaChan *c = chan_of(h);
    if (!c) { unlock(); g_err = VE_HANDLE; return (DWORD)-1; }
    if (!(c->flags & F_DECODE)) { unlock(); g_err = VE_NOTAVAIL; return (DWORD)-1; }
    DWORD want = (len & 0x0FFFFFFF) / 4, got = 0; float *o = (float *)buf;
    while (got < want) {
        if (c->blk_pos >= c->blk_frames && !chan_block(c)) { c->ended = 1; break; }
        unsigned avail = (c->blk_frames - c->blk_pos) * c->chans, take = want - got < avail ? want - got : avail;
        memcpy(o + got, c->blk + c->blk_pos * c->chans, take * 4); got += take; c->blk_pos += take / c->chans;
    }
    int ended = c->ended;
    unlock();
    if (!got && ended) { g_err = VE_ENDED; return (DWORD)-1; }
    g_err = VE_OK; return got * 4;
}

/* ---------------- vcmusic.rpf ---------------- */
typedef struct { unsigned off, size; char path[120]; } VcaMember;
static HANDLE g_arcFile = INVALID_HANDLE_VALUE, g_arcMap;
static VcaMember *g_arc; static unsigned g_arcCount;
static int arc_read(unsigned off, void *b, unsigned n) {
    OVERLAPPED ov; memset(&ov, 0, sizeof ov); ov.Offset = off; DWORD got = 0;
    return ReadFile(g_arcFile, b, n, &got, &ov) && got == n;
}
static int arc_eq(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = *a == '\\' ? '/' : *a, y = *b == '\\' ? '/' : *b;
        if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0; if (!x) return 1;
    }
}
/* the number of files in the archive (0: missing or malformed); entries are directories or files as in ds5rpf.h */
unsigned vca_archive_open(const char *path) {
    if (g_arcCount) return g_arcCount;
    g_arcFile = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_arcFile == INVALID_HANDLE_VALUE) return 0;
    unsigned h[5], n, toc; unsigned char *t = NULL; char (*dpath)[120] = NULL; unsigned char *reach = NULL;
    if (!arc_read(0, h, sizeof h) || memcmp(h, "RPF2", 4) || h[4] != 0 || h[2] == 0 || h[2] > 100000 || h[1] > (64u << 20)) goto bad;
    n = h[2]; toc = h[1];
    t = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, toc);
    dpath = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof *dpath);
    reach = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
    g_arc = (VcaMember *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof(VcaMember));
    if (!t || !dpath || !reach || !g_arc || !arc_read(2048, t, toc) || n * 16u > toc) goto bad;
    const char *names = (const char *)t + n * 16u; unsigned nlen = toc - n * 16u;
    reach[0] = 1;
    for (unsigned i = 0; i < n; i++) {
        const unsigned *e = (const unsigned *)(t + i * 16u);
        if (!(e[2] & 0x80000000u) || !reach[i]) continue;
        unsigned first = e[2] & 0x7FFFFFFFu, cnt = e[3];
        if (first > n || cnt > n - first) goto bad;
        for (unsigned c = first; c < first + cnt; c++) {
            const unsigned *ce = (const unsigned *)(t + c * 16u);
            if (ce[0] >= nlen) goto bad;
            char p[120]; snprintf(p, sizeof p, "%s%s%s", dpath[i], dpath[i][0] ? "/" : "", names + ce[0]);
            if (ce[2] & 0x80000000u) { snprintf(dpath[c], sizeof dpath[c], "%s", p); reach[c] = 1; }
            else { VcaMember *m = &g_arc[g_arcCount++]; m->off = ce[2] & 0xFFFFFF00u; m->size = ce[1]; snprintf(m->path, sizeof m->path, "%s", p); }
        }
    }
    HeapFree(GetProcessHeap(), 0, t); HeapFree(GetProcessHeap(), 0, dpath); HeapFree(GetProcessHeap(), 0, reach);
    g_arcMap = CreateFileMappingA(g_arcFile, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!g_arcMap) { g_arcCount = 0; return 0; }
    return g_arcCount;
bad:
    if (t) HeapFree(GetProcessHeap(), 0, t); if (dpath) HeapFree(GetProcessHeap(), 0, dpath); if (reach) HeapFree(GetProcessHeap(), 0, reach);
    CloseHandle(g_arcFile); g_arcFile = INVALID_HANDLE_VALUE; g_arcCount = 0; return 0;
}
/* the i-th file's path ("Wanted/1. WantedMusic.mp3"), NULL past the end */
const char *vca_archive_name(unsigned i) { return i < g_arcCount ? g_arc[i].path : NULL; }
static const VcaMember *arc_find(const char *member) {
    for (unsigned i = 0; i < g_arcCount; i++) if (arc_eq(g_arc[i].path, member)) return &g_arc[i];
    return NULL;
}
/* BASS_StreamCreateFile for an archive member: played in place from a view of that member */
DWORD vca_archive_stream(const char *member, DWORD flags) {
    if (g_init != 1) return fail0(VE_INIT);
    const VcaMember *m = arc_find(member); if (!m || !m->size) return fail0(VE_FILEOPEN);
    VcaChan tmp; memset(&tmp, 0, sizeof tmp);
    unsigned base = m->off & ~0xFFFFu, delta = m->off - base;
    tmp.base = (const unsigned char *)MapViewOfFile(g_arcMap, FILE_MAP_READ, 0, base, (SIZE_T)delta + m->size);
    if (!tmp.base) return fail0(VE_MEM);
    tmp.data = tmp.base + delta; tmp.size = m->size; tmp.mapped = 2;      /* view only: the archive keeps its handles */
    snprintf(tmp.name, sizeof tmp.name, "%s", m->path);
    return chan_register(&tmp, flags);
}
/* a member as NUL-terminated text (HeapFree it); NULL if absent */
char *vca_archive_text(const char *member, unsigned *size) {
    const VcaMember *m = arc_find(member); if (!m) return NULL;
    char *b = (char *)HeapAlloc(GetProcessHeap(), 0, m->size + 1); if (!b) return NULL;
    if (!arc_read(m->off, b, m->size)) { HeapFree(GetProcessHeap(), 0, b); return NULL; }
    b[m->size] = 0; if (size) *size = m->size; return b;
}

/* the functions by their BASS names (VCMusic's bass_load and Project Thunder's InitAudio) */
void *vca_proc(const char *name) {
    static const struct { const char *n; void *f; } t[] = {
        { "BASS_Init", (void *)vca_Init }, { "BASS_ErrorGetCode", (void *)vca_ErrorGetCode }, { "BASS_GetConfig", (void *)vca_GetConfig },
        { "BASS_StreamCreateFile", (void *)vca_StreamCreateFile }, { "BASS_StreamFree", (void *)vca_StreamFree },
        { "BASS_ChannelPlay", (void *)vca_ChannelPlay }, { "BASS_ChannelPause", (void *)vca_ChannelPause },
        { "BASS_ChannelIsActive", (void *)vca_ChannelIsActive }, { "BASS_ChannelSetAttribute", (void *)vca_ChannelSetAttribute },
        { "BASS_ChannelGetAttribute", (void *)vca_ChannelGetAttribute }, { "BASS_ChannelSlideAttribute", (void *)vca_ChannelSlideAttribute },
        { "BASS_ChannelIsSliding", (void *)vca_ChannelIsSliding }, { "BASS_ChannelSetDSP", (void *)vca_ChannelSetDSP },
        { "BASS_ChannelGetInfo", (void *)vca_ChannelGetInfo }, { "BASS_ChannelSetFX", (void *)vca_ChannelSetFX },
        { "BASS_FXSetParameters", (void *)vca_FXSetParameters }, { "BASS_ChannelRemoveFX", (void *)vca_ChannelRemoveFX },
        { "BASS_ChannelGetData", (void *)vca_ChannelGetData } };
    for (unsigned i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(t[i].n, name)) return t[i].f;
    return NULL;
}
