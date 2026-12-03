/* ds5dev.h - the pad's output side (Claude, 2026-12-02): adaptive triggers, rumble, light bar, player LEDs and the
 * haptics/speaker audio, replacing GTA_IV_DualSense.asi's report builder and XAudio2 engine.
 *
 * Report bytes reproduce what that plugin sent (its builder 0x100193d0, local_ds5native-2026-12-02/SPEC.md):
 *   USB 0x02, 48 bytes: [1] valid flags 0x1F (motors) / 0x1C (HD haptics: no motor rumble), [2] 0xF7,
 *   [3] weak motor, [4] strong motor, [11..17] R2 effect, [22..28] L2 effect, [39] 2, [42] 2,
 *   [43] brightness, [44] player LED mask, [45..47] R G B.
 *   Bluetooth 0x31, 78 bytes: [1] sequence << 4, [2] 0x10, then USB bytes 1..47 at 3..49, CRC-32 of 0xA2 + bytes
 *   0..73 at 74..77.
 * Trigger effects are kept compact as { mode, start, end, force, frequency } (SPEC.md) and expanded like the plugin:
 *   0 -> 05 (off); 1 -> 01 start force; 2 -> 02 start end' force (end' = end, or start + 40 when end <= start);
 *   3 -> 06 freq' force start (freq' = freq, or 25 when 0).
 * Pacing: at most one state report per 12 ms; an unchanged state is re-sent every 400 ms.
 * Audio: Bluetooth -> report 0x36 every 512 frames from the mixer (haptics 64 x int8 at 6 kHz, speaker Opus 200 bytes;
 * protocol as step 169, LinuxAudio4Dualsense5 0.6, AGPL-3.0). USB -> a 4-channel XAudio2 stream on the pad's own audio
 * device (FL/FR speaker, RL/RR haptics). Without either, haptics are off and the motors carry the game's rumble. */
#ifndef DS5DEV_H
#define DS5DEV_H
#include "ds5mix.h"

typedef struct { BYTE r2[5], l2[5]; BYTE motor_weak, motor_strong; BYTE R, G, B; BYTE leds, bright, lb_on, leds_on; } D5State;
static CRITICAL_SECTION d5_cs; static D5State d5_state; static volatile LONG d5_dirty, d5_conn, d5_bt;
static volatile LONG d5_writes, d5_fail;

static void d5_set(const D5State *s) {
    EnterCriticalSection(&d5_cs);
    if (memcmp(&d5_state, s, sizeof *s)) { d5_state = *s; d5_dirty = 1; }
    LeaveCriticalSection(&d5_cs);
}
static void d5_effect(const BYTE in[5], BYTE out[7]) {
    memset(out, 0, 7);
    switch (in[0]) {
    case 1: out[0] = 1; out[1] = in[1]; out[2] = in[3]; break;
    case 2: { unsigned e = in[1] < in[2] ? in[2] : in[1] + 40u; if (e > 255) e = 255;
              out[0] = 2; out[1] = in[1]; out[2] = (BYTE)e; out[3] = in[3]; break; }
    case 3: out[0] = 6; out[1] = in[4] ? in[4] : 25; out[2] = in[3]; out[3] = in[1]; break;
    default: out[0] = 5; break;
    }
}
static const BYTE d5_led_mask[6] = { 0x00, 0x04, 0x0A, 0x0E, 0x1B, 0x1F };
/* USB report 0x02 (48 bytes); the Bluetooth report reuses bytes 1..47. */
static void d5_usb_report(const D5State *s, int hd, BYTE c[48]) {
    memset(c, 0, 48);
    c[0] = 0x02; c[1] = hd ? 0x1C : 0x1F; c[2] = 0xF7;
    c[3] = hd ? 0 : s->motor_weak; c[4] = hd ? 0 : s->motor_strong;
    d5_effect(s->r2, c + 11); d5_effect(s->l2, c + 22);
    c[39] = 2; c[42] = 2; c[43] = (BYTE)(s->bright & 3);
    c[44] = s->leds_on ? d5_led_mask[s->leds > 5 ? 5 : s->leds] : 0;
    if (s->lb_on) { c[45] = s->R; c[46] = s->G; c[47] = s->B; }
}
static uint32_t d5_crc_tab[256];
static uint32_t d5_crc(const BYTE *d, size_t n) {   /* CRC-32 seeded with 0xA2 (zlib.crc32(b"\xa2" + data)) */
    if (!d5_crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; d5_crc_tab[i] = c; }
    uint32_t c = 0xFFFFFFFFu; c = d5_crc_tab[(c ^ 0xA2) & 0xFF] ^ (c >> 8);
    for (size_t i = 0; i < n; i++) c = d5_crc_tab[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static void d5_bt_report(const D5State *s, int hd, BYTE seq, BYTE r[78]) {
    BYTE u[48]; d5_usb_report(s, hd, u);
    memset(r, 0, 78); r[0] = 0x31; r[1] = (BYTE)((seq & 0x0F) << 4); r[2] = 0x10;
    memcpy(r + 3, u + 1, 47);
    uint32_t c = d5_crc(r, 74); memcpy(r + 74, &c, 4);
}
static int d5_write(HANDLE h, const BYTE *r, DWORD n, DWORD outlen) {
    BYTE buf[1024]; DWORD len = outlen > n && outlen <= sizeof buf ? outlen : n, w = 0;
    memset(buf, 0, len); memcpy(buf, r, n);
    int ok = WriteFile(h, buf, len, &w, NULL) ? 1 : 0;
    InterlockedIncrement(ok ? &d5_writes : &d5_fail);
    return ok;
}
/* state report if due; returns 0 on a failed write */
static int d5_state_tick(HANDLE h, DWORD outlen, int bt, int hd, BYTE *seq, DWORD *last) {
    DWORD now = GetTickCount();
    if (now - *last < 12 || (!d5_dirty && now - *last < 400)) return 1;
    D5State s; EnterCriticalSection(&d5_cs); s = d5_state; d5_dirty = 0; LeaveCriticalSection(&d5_cs);
    BYTE r[78]; int ok;
    if (bt) { d5_bt_report(&s, hd, *seq, r); ok = d5_write(h, r, 78, outlen); *seq = (BYTE)((*seq + 1) & 0x0F); }
    else { d5_usb_report(&s, hd, r); ok = d5_write(h, r, 48, outlen); }
    *last = now; return ok;
}

/* ---- Bluetooth audio packet 0x36 (step 169 protocol) ----------------------------------------------------------- */
static const BYTE d5_snap[63] = {
    0xf0, 0xa3, 0x00, 0x00, 0x7f, 0x64, 0x00, 0x09, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00,
    0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0x0a, 0x04,0,0,0,0x01, 0x00, 0x00,0x00,0xff };
static int d5_bt_setup(HANDLE h, DWORD outlen) {
    BYTE r[78]; memset(r, 0, sizeof r);
    r[0] = 0x31; r[1] = 0x10; r[3] = 0xA0; r[4] = 0x80; r[8] = 0x64; r[10] = 0x30; r[40] = 0x02;
    uint32_t c = d5_crc(r, 74); memcpy(r + 74, &c, 4);
    return d5_write(h, r, 78, outlen);
}
typedef struct { double b0, b1, b2, a1, a2, x1, x2, y1, y2, dx, dy; } D5Lp;
static void d5_lp_init(D5Lp *f, double cutoff) {
    double w0 = 2.0 * 3.14159265358979 * cutoff / 48000.0, cw = cos(w0), sw = sin(w0), al = sw / (2.0 * 0.7071), a0 = 1 + al;
    memset(f, 0, sizeof *f);
    f->b0 = (1 - cw) / 2 / a0; f->b1 = (1 - cw) / a0; f->b2 = (1 - cw) / 2 / a0; f->a1 = -2 * cw / a0; f->a2 = (1 - al) / a0;
}
/* 512 mixer frames -> one 0x36 packet (398 bytes). Returns 0 when the block is silent (nothing to send). */
static int d5_bt_audio_packet(OpusEncoder *enc, D5Lp *lp, float hap_gain, BYTE seq, BYTE ctr, int *fade, BYTE pkt[398]) {
    static float spk[512], hl[512], hr[512];
    mx_render(spk, hl, hr, 512);
    float peak = 0; for (int i = 0; i < 512; i++) { float a = fabsf(spk[i]) + fabsf(hl[i]) + fabsf(hr[i]); if (a > peak) peak = a; }
    if (peak < 1e-4f) { *fade = 0; return 0; }
    memset(pkt, 0, 398);
    pkt[0] = 0x36; pkt[1] = (BYTE)((seq & 0x0F) << 4);
    pkt[2] = 0x11 | 0x80; pkt[3] = 7; pkt[4] = 0xFE; pkt[5] = pkt[6] = pkt[7] = pkt[8] = pkt[9] = 64; pkt[10] = ctr;
    pkt[11] = 0x10 | 0x80; pkt[12] = 63; memcpy(pkt + 13, d5_snap, 63);
    pkt[76] = 0x12 | 0x80; pkt[77] = 64;
    for (int i = 0; i < 64; i++) {                     /* 48 kHz -> 6 kHz haptics: low-pass, DC block, int8 */
        double last = 0;
        for (int j = 0; j < 8; j++) {
            double x = 0.5 * (hl[i * 8 + j] + hr[i * 8 + j]), y = lp->b0 * x + lp->b1 * lp->x1 + lp->b2 * lp->x2 - lp->a1 * lp->y1 - lp->a2 * lp->y2;
            lp->x2 = lp->x1; lp->x1 = x; lp->y2 = lp->y1; lp->y1 = y; last = y;
        }
        double d = last - lp->dx + 0.995 * lp->dy; lp->dx = last; lp->dy = d;
        int v = (int)lrint(d * hap_gain * 127.0); if (v > 127) v = 127; if (v < -127) v = -127;
        pkt[78 + i] = (BYTE)(v & 0xFF);
    }
    float pcm[480 * 2];                                 /* 512 -> 480 frames, mono speaker -> both channels */
    for (int i = 0; i < 480; i++) {
        double src = i * (511.0 / 479.0); int a = (int)src, b = a < 511 ? a + 1 : a; float fr = (float)(src - a);
        float v = spk[a] + (spk[b] - spk[a]) * fr;
        if (*fade < 1920) v *= (float)(*fade + i < 1920 ? *fade + i : 1920) / 1920.f;
        if (v > 1.f) v = 1.f; if (v < -1.f) v = -1.f;
        pcm[i * 2] = pcm[i * 2 + 1] = v;
    }
    if (*fade < 1920) *fade += 480;
    unsigned char op[200]; int n = opus_encode_float(enc, pcm, 480, op, 200); if (n < 0) n = 0;
    pkt[142] = 0x13 | 0x80; pkt[143] = 200; memcpy(pkt + 144, op, (size_t)n);
    uint32_t c = d5_crc(pkt, 394); memcpy(pkt + 394, &c, 4);
    return 1;
}

/* ---- USB: the pad's own 4-channel audio device ------------------------------------------------------------------ */
typedef struct { void **vt; } D5Com;
#define D5V(o, slot, T) ((T)((*(void ***)(o))[slot]))
static const GUID D5_CLSID_MMDE = {0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}};
static const GUID D5_IID_IMMDE  = {0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}};
typedef struct { GUID fmtid; DWORD pid; } D5PropKey;
static const D5PropKey D5_PKEY_FriendlyName = {{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}}, 14};
typedef struct { WORD vt, r1, r2, r3; union { LPWSTR pwszVal; ULONGLONG pad[2]; }; } D5PropVar;
/* endpoint id of the pad's speaker/haptics device ("DualSense" / "Wireless Controller"), CoTaskMemFree it */
static LPWSTR d5_find_endpoint(void) {
    D5Com *en = NULL, *col = NULL; LPWSTR found = NULL;
    if (FAILED(CoCreateInstance(&D5_CLSID_MMDE, NULL, CLSCTX_ALL, &D5_IID_IMMDE, (void **)&en)) || !en) return NULL;
    if (SUCCEEDED(D5V(en, 3, HRESULT (__stdcall *)(void *, int, DWORD, void **))(en, 0 /* eRender */, 1 /* ACTIVE */, (void **)&col)) && col) {
        UINT n = 0; D5V(col, 3, HRESULT (__stdcall *)(void *, UINT *))(col, &n);
        for (UINT i = 0; i < n && !found; i++) {
            D5Com *dev = NULL, *ps = NULL;
            if (FAILED(D5V(col, 4, HRESULT (__stdcall *)(void *, UINT, void **))(col, i, (void **)&dev)) || !dev) continue;
            if (SUCCEEDED(D5V(dev, 4, HRESULT (__stdcall *)(void *, DWORD, void **))(dev, 0 /* STGM_READ */, (void **)&ps)) && ps) {
                D5PropVar pv; memset(&pv, 0, sizeof pv);
                if (SUCCEEDED(D5V(ps, 5, HRESULT (__stdcall *)(void *, const D5PropKey *, D5PropVar *))(ps, &D5_PKEY_FriendlyName, &pv)) && pv.vt == 31 && pv.pwszVal) {
                    WCHAR low[256]; int k = 0; for (; pv.pwszVal[k] && k < 255; k++) low[k] = towlower(pv.pwszVal[k]); low[k] = 0;
                    if (wcsstr(low, L"dualsense") || wcsstr(low, L"wireless controller")) D5V(dev, 5, HRESULT (__stdcall *)(void *, LPWSTR *))(dev, &found);
                    CoTaskMemFree(pv.pwszVal);
                }
                D5V(ps, 2, ULONG (__stdcall *)(void *))(ps);
            }
            D5V(dev, 2, ULONG (__stdcall *)(void *))(dev);
        }
        D5V(col, 2, ULONG (__stdcall *)(void *))(col);
    }
    D5V(en, 2, ULONG (__stdcall *)(void *))(en);
    return found;
}
typedef struct { UINT32 Flags, AudioBytes; const BYTE *pAudioData; UINT32 PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount; void *pContext; } D5XBuf;
typedef struct { void *pCurrentBufferContext; UINT32 BuffersQueued; UINT64 SamplesPlayed; } D5XState;
typedef struct { WAVEFORMATEX f; WORD bits; DWORD mask; GUID sub; } D5Wfx;
static volatile LONG d5_usb_audio;
static DWORD WINAPI d5_usb_audio_thread(LPVOID _) {
    (void)_; CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HMODULE xa = LoadLibraryExW(L"xaudio2_9.dll", NULL, 0x800); if (!xa) xa = LoadLibraryExW(L"xaudio2_8.dll", NULL, 0x800);
    HRESULT (__stdcall *cr)(void **, UINT32, UINT32) = xa ? (void *)GetProcAddress(xa, "XAudio2Create") : NULL;
    for (;;) {
        LPWSTR id = d5_find_endpoint();
        if (!id) { Sleep(3000); continue; }
        void *x = NULL, *mv = NULL, *v = NULL;
        static const GUID KSFLOAT = {0x00000003,0x0000,0x0010,{0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71}};
        D5Wfx f; memset(&f, 0, sizeof f);
        f.f.wFormatTag = 0xFFFE; f.f.nChannels = 4; f.f.nSamplesPerSec = 48000; f.f.wBitsPerSample = 32; f.f.nBlockAlign = 16;
        f.f.nAvgBytesPerSec = 48000 * 16; f.f.cbSize = 22; f.bits = 32; f.mask = 0x33 /* FL FR BL BR */; f.sub = KSFLOAT;
        if (!cr || FAILED(cr(&x, 0, 1)) || !x ||
            FAILED(D5V(x, 7, HRESULT (__stdcall *)(void *, void **, UINT32, UINT32, UINT32, LPCWSTR, const void *, int))(x, &mv, 4, 48000, 0, id, NULL, 6)) ||
            FAILED(D5V(x, 5, HRESULT (__stdcall *)(void *, void **, const WAVEFORMATEX *, UINT32, float, void *, const void *, const void *))(x, &v, &f.f, 0, 2.0f, NULL, NULL, NULL))) {
            llog("controller: USB audio device found but XAudio2 refused it - haptics stay on the motors");
            CoTaskMemFree(id); if (x) D5V(x, 2, ULONG (__stdcall *)(void *))(x); Sleep(10000); continue;
        }
        CoTaskMemFree(id);
        D5V(v, 19, HRESULT (__stdcall *)(void *, UINT32, UINT32))(v, 0, 0);
        InterlockedExchange(&d5_usb_audio, 1); llog("controller: USB audio device open (4 channels: speaker FL/FR, haptics RL/RR)");
        static float buf[3][480 * 4]; static float spk[480], hl[480], hr[480]; int k = 0;
        while (d5_conn && !d5_bt) {
            D5XState st; memset(&st, 0, sizeof st); D5V(v, 25, void (__stdcall *)(void *, D5XState *, UINT32))(v, &st, 0);
            if (st.BuffersQueued >= 3) { Sleep(2); continue; }
            mx_render(spk, hl, hr, 480);
            for (int i = 0; i < 480; i++) { buf[k][i * 4] = buf[k][i * 4 + 1] = spk[i]; buf[k][i * 4 + 2] = hl[i]; buf[k][i * 4 + 3] = hr[i]; }
            D5XBuf b; memset(&b, 0, sizeof b); b.AudioBytes = sizeof buf[k]; b.pAudioData = (const BYTE *)buf[k];
            D5V(v, 21, HRESULT (__stdcall *)(void *, const D5XBuf *, const void *))(v, &b, NULL);
            k = (k + 1) % 3;
        }
        InterlockedExchange(&d5_usb_audio, 0);
        D5V(x, 2, ULONG (__stdcall *)(void *))(x);   /* releases the voices with the engine */
        Sleep(1000);
    }
    return 0;
}

/* ---- device thread ----------------------------------------------------------------------------------------------- */
static float d5_hap_gain = 1.f, d5_cutoff = 1000.f;
static DWORD WINAPI d5_thread(LPVOID _) {
    (void)_; timeBeginPeriod(1);
    LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
    int err = 0; OpusEncoder *enc = opus_encoder_create(48000, 2, OPUS_APPLICATION_AUDIO, &err);
    if (enc) { opus_encoder_ctl(enc, OPUS_SET_BITRATE(160000)); opus_encoder_ctl(enc, OPUS_SET_VBR(0)); opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(0)); }
    else llog("controller: Opus encoder failed (%d) - Bluetooth speaker off", err);
    HANDLE usb_audio = NULL;
    for (int logged = 0, old_plugin = 0;;) {
        if (GetModuleHandleA("GTA_IV_DualSense.asi")) {   /* the plugin this replaces: two writers would fight over the pad */
            if (!old_plugin++) llog("controller: GTA_IV_DualSense.asi is loaded - VCCore leaves the pad to it (remove the plugin)");
            InterlockedExchange(&mx_hd, 0); Sleep(5000); continue;
        }
        char path[1024]; HANDLE h = v_open_ex(path, sizeof path, GENERIC_READ | GENERIC_WRITE);
        if (h == INVALID_HANDLE_VALUE) { InterlockedExchange(&d5_conn, 0); InterlockedExchange(&mx_hd, 0); Sleep(2000); continue; }
        PHIDP_PREPARSED_DATA pp; HIDP_CAPS caps; DWORD outlen = 0;
        if (HidD_GetPreparsedData(h, &pp)) { if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) outlen = caps.OutputReportByteLength; HidD_FreePreparsedData(pp); }
        int bt = outlen >= 78;
        InterlockedExchange(&d5_bt, bt); InterlockedExchange(&d5_conn, 1); d5_dirty = 1;
        BYTE seq = 0, aseq = 0, ctr = 0; DWORD last = 0; int errors = 0, fade = 0;
        if (bt) {
            if (!d5_bt_setup(h, outlen)) { if (!logged++) llog("controller: Bluetooth write failed (%lu)", GetLastError()); CloseHandle(h); InterlockedExchange(&d5_conn, 0); Sleep(3000); continue; }
            InterlockedExchange(&mx_hd, enc != NULL);
            llog("controller: Bluetooth DualSense ready (output report %lu bytes): triggers, light bar, LEDs, HD haptics%s",
                 outlen, enc ? ", speaker" : ""); logged = 0;
            D5Lp lp; d5_lp_init(&lp, d5_cutoff);
            LARGE_INTEGER next; QueryPerformanceCounter(&next);
            const LONGLONG step = fq.QuadPart * 512 / 48000;
            for (;;) {
                next.QuadPart += step; LARGE_INTEGER now;
                for (;;) { QueryPerformanceCounter(&now); LONGLONG left = next.QuadPart - now.QuadPart; if (left <= 0) break; if (left * 1000 / fq.QuadPart > 1) Sleep(1); }
                if (now.QuadPart - next.QuadPart > step * 8) next = now;
                int ok = 1;
                if (enc) {
                    BYTE pkt[398];
                    if (d5_bt_audio_packet(enc, &lp, d5_hap_gain, aseq, ctr, &fade, pkt)) { ok = d5_write(h, pkt, sizeof pkt, outlen); aseq = (BYTE)((aseq + 1) & 0x0F); ctr++; }
                }
                if (!d5_state_tick(h, outlen, 1, mx_hd != 0, &seq, &last)) ok = 0;
                if (ok) errors = 0; else if (++errors > 50) break;
            }
        } else {
            if (!usb_audio) { usb_audio = CreateThread(NULL, 0, d5_usb_audio_thread, NULL, 0, NULL); }
            llog("controller: USB DualSense (output report %lu bytes): triggers, light bar, LEDs; haptics via its audio device", outlen); logged = 0;
            for (;;) {
                InterlockedExchange(&mx_hd, d5_usb_audio != 0);
                if (!d5_state_tick(h, outlen, 0, mx_hd != 0, &seq, &last)) { if (++errors > 50) break; } else errors = 0;
                Sleep(4);
            }
        }
        llog("controller: writes failing - pad gone; waiting"); InterlockedExchange(&d5_conn, 0); InterlockedExchange(&mx_hd, 0);
        CloseHandle(h); Sleep(1000);
    }
    return 0;
}
static void d5_start(void) {
    InitializeCriticalSection(&d5_cs); mx_init();
    HANDLE h = CreateThread(NULL, 0, d5_thread, NULL, 0, NULL);
    if (h) { SetThreadPriority(h, THREAD_PRIORITY_TIME_CRITICAL); CloseHandle(h); }
}
#endif
