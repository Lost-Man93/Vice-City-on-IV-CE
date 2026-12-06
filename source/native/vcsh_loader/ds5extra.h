/* ds5extra.h - what plays on the controller SPEAKER, plus the near-death heartbeat (Claude, 2026-12-02).
 * Replaces the step-187 version, which filtered the sounds of GTA_IV_DualSense.asi and hooked its report builder;
 * that plugin is gone (ds5game.h/ds5dev.h are its rebuild inside VCCore).
 *
 * User, 2026-12-02: "i want all the haptics, period, but only want [the] listed sounds coming out the controller":
 *   1. the wanted music when it activates    - VCMusic feeds its stream here (VCCore_PadSpeakerFeed, vcsh_loader.c);
 *   2. the police siren while wanted, "only loud when they are right next to you and it fades as they get further
 *      away"                                  - speaker voice 0, level (5 m / distance)^2, silent beyond SirenRange;
 *   3. the phone ringing                     - speaker voice 1, the game's own ringtone (phone/ring_<id>.wav);
 *   4. phone call conversations, "their lines only, not tommys" - speaker voice 2, phone/<context>.wav;
 *   5. the heartbeat near death (user, 2026-12-02: "i also want the heartbeat on the controller too, for audio")
 *                                            - speaker voice 3; it also plays on the PC/TV and is felt (haptics).
 *      One sound for all three, vc/heartbeat.wav: one beat of the user's own download (brvhrtz-heartbeat-02-225103.mp3,
 *      user, 2026-12-02: "replace the heatbeat sound with the one i just downloaded"), levelled in the archive to the
 *      old TV beat; the pad and haptic gains below put it at the old pad-speaker and haptic levels.
 * Everything else is haptics only. The only menu row is the speaker volume slider (menusync.h, step 171); user,
 * 2026-12-02: "remove all the settings you added except for ... DualSense Audio ... simpler and cleaner".
 *
 * Phone observation. GTA IV binds every script's native calls when the script loads: 0x86E4D0 walks the bytecode
 * and, for each CallNative (opcode 0x2D), looks the hash up with 0x86FCE0 (call at 0x86E508) and writes the handler
 * address into the code (VERIFIED disassembly, 2026-12-02). That one call is redirected (bytes checked first): for
 * seven phone/conversation natives the scripts get a wrapper that notes the arguments and calls the real handler;
 * every other native and every script is bound exactly as before. Nothing in any script or game file changes.
 * A line is the caller's when its speaker's voice is not NIKO (Tommy) and its speaker ped is the player: on a call
 * both voices are attached to the player (mob_phone L_0000ed, street_phone L_000062 return the player's char),
 * while people in the world have their own ped (street_phone's targets scream with the ROMAN voice). controlleraudio.rpf
 * holds exactly the lines that rule selects in the phone scripts (local/ds5native-2026-12-02/tools/build_controlleraudio.py). */
#ifndef DS5EXTRA_H
#define DS5EXTRA_H

/* ---- settings ([ControllerAudio], the section these keys have always lived in) ----------------------------------- */
static volatile float ca_spk_vol = 1.0f;           /* Settings > Audio slider (menusync.h), from ca_spk_pct */
static int ca_spk_pct = 100;
static int sr_on = 1, hb_on = 1, hb_pct = 20, hb_haptic = 1, ph_ring_on = 1, ph_lines_on = 1, wm_on = 1;
static float sr_vol = 1.f, sr_range = 120.f, hb_tv_vol = 0.7f, wm_vol = 0.7f;
static int x_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void x_apply(void) { ca_spk_pct = x_clamp(ca_spk_pct, 0, 100); ca_spk_vol = ca_spk_pct / 100.f; }
static void ca_set_spk_vol(int pct) { ca_spk_pct = pct; x_apply(); }   /* the Settings > Audio slider (menusync.h) */
static void x_load_ini(void) {
#define XI(key, def) vc_profile_int("ControllerAudio", key, def, g_ini)
    ca_spk_pct = XI("SpeakerVolume", 100); x_apply();
    wm_on = XI("WantedMusic", 1) != 0;
    wm_vol = x_clamp(XI("WantedMusicVolume", 70), 0, 100) / 100.f;   /* headroom for the siren on the same speaker */
    sr_on = XI("Siren", 1) != 0;
    sr_vol = x_clamp(XI("SirenVolume", 100), 0, 100) / 100.f;
    sr_range = (float)x_clamp(XI("SirenRange", 120), 20, 400);
    ph_ring_on = XI("PhoneRing", 1) != 0;
    ph_lines_on = XI("CallerLines", 1) != 0;
    hb_on = XI("Heartbeat", 1) != 0;
    hb_pct = x_clamp(XI("HeartbeatBelowPercent", 20), 2, 60);
    hb_tv_vol = x_clamp(XI("HeartbeatTvVolume", 70), 0, 100) / 100.f;
    hb_haptic = XI("HeartbeatHaptics", 1) != 0;
    d5_hap_gain = x_clamp(XI("HapticGain", 100), 0, 400) / 100.f;         /* Bluetooth haptics (ds5dev.h), as before */
    d5_cutoff = (float)x_clamp(XI("HapticCutoff", 1000), 100, 2900);
#undef XI
}

/* ---- 1. wanted music (VCMusic's BASS DSP thread, through VCCore_PadSpeakerFeed) ------------------------------- *
 * BASS decodes ahead of what is heard by up to its playback buffer (lead_ms, BASS_CONFIG_BUFFER), so when the stream
 * starts the pad's copy is held back by that much; gain is the music's own fade (0-1), times WantedMusicVolume. */
static volatile ULONGLONG wm_last_feed;
static void x_pad_feed(const short *pcm, unsigned frames, unsigned rate, unsigned ch, float gain, unsigned lead_ms) {
    static volatile LONG logged;
    if (!wm_on || !mx_ready) return;
    ULONGLONG now = GetTickCount64();
    if (mx_feed_idle() && now - wm_last_feed > 300) mx_feed_gap((lead_ms > 1000 ? 1000 : lead_ms) * 48u);
    wm_last_feed = now;
    mx_spk_feed(pcm, frames, rate, ch, (gain < 0 ? 0 : gain > 1 ? 1 : gain) * wm_vol);
    if (!InterlockedExchange(&logged, 1)) llog("speaker: wanted music on the controller speaker (%u Hz, %u ch, held back %u ms)", rate, ch, lead_ms);
}
/* the restored Cortez call is played by VCMusic, not by the conversation natives: it names the caller's lines here
 * (VCCore_PadSpeakerLine, game thread); NULL ends the call. */
static void x_pad_line(const char *name) {
    if (!mx_ready) return;
    if (!name) { mx_spk_stop(2); return; }
    char p[64]; snprintf(p, sizeof p, "phone/%s.wav", name);
    if (ph_lines_on && ds5_sample(p)) { mx_spk_play(2, p, 1.f, 0); llog("speaker: caller line %s (VCMusic) -> controller speaker", name); }
}

/* ---- 2. siren: distance of the nearest police (cop vehicles and cops on foot) ----------------------------------- */
static float x_cop_dist(float x, float y, float z, int skip_cars) {
    /* nested boxes: the smallest half-size with a cop inside ~ distance to the nearest cop (box metric) */
    static const float R[] = { 4, 6, 9, 13, 18, 25, 35, 50, 70, 95, 130, 180, 250, 400 };
    for (unsigned k = 0; k < sizeof R / sizeof *R; k++) {
        float r = R[k], h = r < 15 ? 15 : r;
        UINT32 a[6] = { g_f2u(x - r), g_f2u(y - r), g_f2u(z - h), g_f2u(x + r), g_f2u(y + r), g_f2u(z + h) };
        if ((!skip_cars && dn("IS_COP_VEHICLE_IN_AREA_3D_NO_SAVE", 6, a[0], a[1], a[2], a[3], a[4], a[5])) ||
            dn("IS_COP_PED_IN_AREA_3D_NO_SAVE", 6, a[0], a[1], a[2], a[3], a[4], a[5]))
            return k ? (R[k - 1] + r) * 0.5f : r * 0.5f;
        if (r >= sr_range * 1.5f) break;
    }
    return 1e9f;
}
static float sr_dist = 1e9f;
static float x_siren_level(float d) {             /* full at <= 5 m, a quarter at 10 m, 1/16 at 20 m; 0 past SirenRange */
    if (d >= sr_range) return 0.f;
    float k = d <= 5.f ? 1.f : 5.f / d;
    return k * k * sr_vol;
}

/* ---- 3/4. phone: wrappers bound into the scripts (see top) -------------------------------------------------------- */
#define PH_LINES 96
#define PH_SPK 10
static struct { char ctx[24]; int spk; } ph_line[PH_LINES];
static struct { char voice[24]; UINT32 ped; } ph_spk[PH_SPK];
static int ph_nlines, ph_started, ph_last = -2, ph_ring_req, ph_ring_id = 14, ph_abort, ph_ringing;
static ULONGLONG ph_start_t, ph_ring_t;
static volatile LONG ph_bound;
static void ph_copy(char *dst, size_t cap, UINT32 src) {
    dst[0] = 0; const char *s = (const char *)(uintptr_t)src; size_t i = 0;
    if (!s || !readable((uintptr_t)s, 1)) return;
    for (; i + 1 < cap && readable((uintptr_t)(s + i), 1) && s[i]; i++) dst[i] = s[i];
    dst[i] = 0;
}
enum { PW_RING, PW_RING_STOP, PW_NEW, PW_SPEAKER, PW_LINE, PW_START, PW_ABORT, PW_COUNT };
static DNatFn ph_real[PW_COUNT];
#define PH_ARGS(c) ((const UINT32 *)(c)->args)
static void __cdecl ph_w_ring(DNatCtx *c) { if (c->argc >= 1) ph_ring_id = (int)PH_ARGS(c)[0]; ph_ring_req = 1; ph_real[PW_RING](c); }
static void __cdecl ph_w_ring_stop(DNatCtx *c) { ph_ring_req = -1; ph_real[PW_RING_STOP](c); }
static void __cdecl ph_w_new(DNatCtx *c) {
    ph_nlines = 0; ph_started = 0; ph_last = -2; memset(ph_spk, 0, sizeof ph_spk); ph_real[PW_NEW](c);
}
static void __cdecl ph_w_speaker(DNatCtx *c) {
    if (c->argc >= 3) { UINT32 i = PH_ARGS(c)[0]; if (i < PH_SPK) { ph_spk[i].ped = PH_ARGS(c)[1]; ph_copy(ph_spk[i].voice, sizeof ph_spk[i].voice, PH_ARGS(c)[2]); } }
    ph_real[PW_SPEAKER](c);
}
static void __cdecl ph_w_line(DNatCtx *c) {
    if (c->argc >= 2 && ph_nlines < PH_LINES) { ph_line[ph_nlines].spk = (int)PH_ARGS(c)[0]; ph_copy(ph_line[ph_nlines].ctx, sizeof ph_line[0].ctx, PH_ARGS(c)[1]); ph_nlines++; }
    ph_real[PW_LINE](c);
}
static void __cdecl ph_w_start(DNatCtx *c) { ph_started = 1; ph_last = -2; ph_start_t = GetTickCount64(); ph_real[PW_START](c); }
static void __cdecl ph_w_abort(DNatCtx *c) { ph_abort = 1; ph_real[PW_ABORT](c); }
static const struct { const char *name; DNatFn mine; } ph_wrap[PW_COUNT] = {
    { "START_CUSTOM_MOBILE_PHONE_RINGING", ph_w_ring }, { "STOP_MOBILE_PHONE_RINGING", ph_w_ring_stop },
    { "NEW_SCRIPTED_CONVERSATION", ph_w_new }, { "ADD_NEW_CONVERSATION_SPEAKER", ph_w_speaker },
    { "ADD_LINE_TO_CONVERSATION", ph_w_line }, { "START_SCRIPT_CONVERSATION", ph_w_start },
    { "ABORT_SCRIPTED_CONVERSATION", ph_w_abort } };
static uint32_t ph_hash[PW_COUNT];
static void *__stdcall ph_lookup(uint32_t hash) {          /* replaces the binder's call to 0x86FCE0 */
    void *f = dn_lookup(hash);
    if (f) for (int i = 0; i < PW_COUNT; i++) if (ph_hash[i] == hash) {
        if (!ph_real[i]) ph_real[i] = (DNatFn)f;
        if (ph_real[i] == (DNatFn)f) { InterlockedIncrement(&ph_bound); return (void *)ph_wrap[i].mine; }
    }
    return f;
}
#ifndef DN_TEST
static void ph_hook(void) {
    const uintptr_t site = VC_VA(0x86E508);
    if (!bytes_eq(0x86E508 - 1, "57 E8 ?? ?? ?? ?? 8B D8 85 DB 75 17") || site + 5 + *(int32_t *)(site + 1) != VC_VA(DN_LOOKUP)) {
        llog("speaker: script native binder not as expected - phone ring and caller lines stay off the controller"); return;
    }
    for (int i = 0; i < PW_COUNT; i++) if (!(ph_hash[i] = dn_hash_of(ph_wrap[i].name))) { llog("speaker: no hash for %s - phone off", ph_wrap[i].name); return; }
    DWORD old; VirtualProtect((void *)(site + 1), 4, PAGE_EXECUTE_READWRITE, &old);
    *(int32_t *)(site + 1) = (int32_t)((uintptr_t)ph_lookup - (site + 5));
    VirtualProtect((void *)(site + 1), 4, old, &old); FlushInstructionCache(GetCurrentProcess(), (void *)site, 5);
    llog("speaker: script native binder hooked at %08X (phone ring + conversation lines observed)", (unsigned)site);
}
#endif
static int ph_is_caller(int line) {
    if (line < 0 || line >= ph_nlines) return 0;
    int s = ph_line[line].spk; if (s < 0 || s >= PH_SPK || !ph_spk[s].voice[0]) return 0;
    return _stricmp(ph_spk[s].voice, "NIKO") != 0 && ph_spk[s].ped != 0 && ph_spk[s].ped == G.ped;
}
static void ph_frame(void) {
    static int logged_lines;
    ULONGLONG now = G.now;
    /* ring */
    if (ph_ring_req == 1) {
        ph_ring_req = 0; char p[48]; snprintf(p, sizeof p, "phone/ring_%d.wav", ph_ring_id);
        if (ph_ring_on && (ds5_sample(p) || ds5_sample(strcpy(p, "phone/ring_14.wav")))) {
            mx_spk_play(1, p, 1.f, 1); ph_ringing = 1; ph_ring_t = now; llog("speaker: phone ringing (%s)", p);
        }
    } else if (ph_ring_req == -1) { ph_ring_req = 0; if (ph_ringing) { mx_spk_stop(1); ph_ringing = 0; } }
    if (ph_ringing && (now - ph_ring_t > 60000 || ph_started)) { mx_spk_stop(1); ph_ringing = 0; }   /* answered / never stopped */
    /* conversation lines */
    if (ph_abort) { ph_abort = 0; ph_started = 0; mx_spk_stop(2); }
    if (!ph_started) return;
    if (!N0("IS_SCRIPTED_CONVERSATION_ONGOING")) { if (now - ph_start_t > 3000) ph_started = 0; return; }
    int line = (int)N0("GET_CURRENT_SCRIPTED_CONVERSATION_LINE");
    if (line == ph_last) return;
    ph_last = line;
    int caller = ph_is_caller(line);
    if (logged_lines < 40) {
        logged_lines++;
        llog("speaker: conversation line %d of %d: %s, speaker %d %s%s", line, ph_nlines, line >= 0 && line < ph_nlines ? ph_line[line].ctx : "-",
             line >= 0 && line < ph_nlines ? ph_line[line].spk : -1, line >= 0 && line < ph_nlines && ph_line[line].spk >= 0 && ph_line[line].spk < PH_SPK ? ph_spk[ph_line[line].spk].voice : "",
             caller ? " -> controller speaker" : "");
    }
    if (caller && ph_lines_on) {
        char p[48]; snprintf(p, sizeof p, "phone/%s.wav", ph_line[line].ctx);
        if (ds5_sample(p)) mx_spk_play(2, p, 1.f, 0);
        else llog("speaker: caller line %s has no audio in controlleraudio.rpf", ph_line[line].ctx);
    }
}

/* ---- 5. heartbeat near death: controller speaker + PC/TV (own XAudio2 engine on the default device) + haptics ---- */
#define HB_WAV "vc/heartbeat.wav"
#define HB_PAD_GAIN 1.68f       /* +4.5 dB: the old pad beat's loudness (-15.2 LUFS; the file is -19.7) */
#define HB_HAPTIC_GAIN 0.55f    /* the old beat's energy below 1 kHz at the old 0.8 (this beat is bass-heavier) */
typedef struct { UINT32 Flags, AudioBytes; const BYTE *pAudioData; UINT32 PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount; void *pContext; } XBuf;
typedef struct { void *pCurrentBufferContext; UINT32 BuffersQueued; UINT64 SamplesPlayed; } XState;
#define VCALL(o, slot, T) ((T)(*(void ***)(o))[slot])
static void *hb_tv_voice; static volatile LONG x_tv_ready; static Ds5Sample *hb_wav;
static DWORD WINAPI x_tv_thread(LPVOID _) {
    (void)_; CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HMODULE xa = LoadLibraryExW(L"xaudio2_9.dll", NULL, 0x800); if (!xa) xa = LoadLibraryExW(L"xaudio2_8.dll", NULL, 0x800);
    HRESULT (__stdcall *cr)(void **, UINT32, UINT32) = xa ? (void *)GetProcAddress(xa, "XAudio2Create") : NULL;
    void *x = NULL, *mv = NULL, *v = NULL; Sleep(4000);
    if (!hb_wav || !cr || FAILED(cr(&x, 0, 1)) || !x) { llog("heartbeat: no XAudio2 or no sound for the PC/TV output"); return 0; }
    WAVEFORMATEX f = { 1 /* PCM */, (WORD)hb_wav->channels, 48000, 48000u * 2u * hb_wav->channels, (WORD)(2 * hb_wav->channels), 16, 0 };
    HRESULT hr = VCALL(x, 7, HRESULT (__stdcall *)(void *, void **, UINT32, UINT32, UINT32, LPCWSTR, const void *, int))(x, &mv, 0, 48000, 0, NULL, NULL, 6 /* GameEffects */);
    if (FAILED(hr) || FAILED(VCALL(x, 5, HRESULT (__stdcall *)(void *, void **, const WAVEFORMATEX *, UINT32, float, void *, const void *, const void *))(x, &v, &f, 0, 2.0f, NULL, NULL, NULL))) {
        llog("heartbeat: PC/TV voice failed (0x%08lX)", hr); return 0;
    }
    VCALL(v, 19, HRESULT (__stdcall *)(void *, UINT32, UINT32))(v, 0, 0);
    hb_tv_voice = v; InterlockedExchange(&x_tv_ready, 1);
    llog("heartbeat: PC/TV output ready (default device)");
    return 0;
}
static void hb_beat(void) {
    float sfx = readable(VC_VA(0x1160CAC), 4) ? (float)x_clamp(*(int32_t *)VC_VA(0x1160CAC), 0, 10) / 10.f : 1.f;   /* PREF_SFX_VOLUME 0-10 */
    void *v = hb_tv_voice;
    if (v && x_tv_ready && hb_wav) {
        XState s; memset(&s, 0, sizeof s); VCALL(v, 25, void (__stdcall *)(void *, XState *, UINT32))(v, &s, 0);
        if (!s.BuffersQueued) {
            XBuf b = { 0x40, hb_wav->frames * 2u * hb_wav->channels, (const BYTE *)hb_wav->pcm, 0, 0, 0, 0, 0, NULL };
            VCALL(v, 12, HRESULT (__stdcall *)(void *, float, UINT32))(v, hb_tv_vol * sfx, 0);
            VCALL(v, 21, HRESULT (__stdcall *)(void *, const XBuf *, const void *))(v, &b, NULL);
        }
    }
    if (hb_haptic) mx_play(HB_WAV, MX_IMPACT, HB_HAPTIC_GAIN, 1.f);
    mx_spk_stop(3); mx_spk_play(3, HB_WAV, HB_PAD_GAIN, 0);          /* restart: beats never overlap (floor below) */
}

/* ---- per frame (game thread, after the gameplay model) ----------------------------------------------------------- */
static void x_frame(void) {
    static ULONGLONG last_cop, hb_next; static int sr_logged, hb_logged;
    ULONGLONG now = GetTickCount64();
    int live = g_ready && C.enabled && G.ped && dn_bind();
    mx_spkvol = live && G.paused ? 0.f : ca_spk_vol;                 /* the pause menu silences the pad speaker */
    if (!live) { if (mx_spk_busy(0)) mx_spk_stop(0); return; }
    ph_frame();
    /* siren */
    if (sr_on && G.wanted > 0 && !G.dead) {
        if (now - last_cop >= 150) {
            last_cop = now; float x = 0, y = 0, z = 0; N4("GET_CHAR_COORDINATES", G.ped, P(&x), P(&y), P(&z));
            sr_dist = x_cop_dist(x, y, z, N1("IS_CHAR_IN_ANY_POLICE_VEHICLE", G.ped) != 0);
        }
    } else sr_dist = 1e9f;
    float lvl = G.paused ? 0.f : x_siren_level(sr_dist);
    if (lvl > 0.001f) {
        mx_spk_play(0, "vc/siren_wail_loop.wav", lvl, 1);
        if (!sr_logged) { sr_logged = 1; llog("speaker: siren (police %.0f m, level %.2f)", sr_dist, lvl); }
    } else if (mx_spk_busy(0)) mx_spk_stop(0);
    /* heartbeat */
    if (hb_on && !G.dead && !G.paused && G.health_pct <= hb_pct) {
        float p = (float)(G.health_pct < 1 ? 1 : G.health_pct);
        ULONGLONG interval = (ULONGLONG)(430.f + (857.f - 430.f) * (p - 1.f) / ((float)hb_pct - 1.f));   /* 140 bpm at 1 % .. 70 bpm */
        ULONGLONG len = hb_wav ? (ULONGLONG)hb_wav->frames * 1000u / 48000u + 40u : 0;                    /* never faster than one */
        if (interval < len) interval = len;                                                               /* whole beat (~100 bpm) */
        if (now >= hb_next) { hb_beat(); hb_next = now + interval; if (!hb_logged) { hb_logged = 1; llog("heartbeat: near death (%d %%) - controller speaker, PC/TV and haptics", G.health_pct); } }
    } else hb_next = now;
}
static void ds5_frame(void) { d5_game_frame(); x_frame(); }   /* vcsh_tick, game thread */
static void x_init(void) {
    x_load_ini();
    mx_spkvol = ca_spk_vol;
    hb_wav = hb_on ? ds5_sample(HB_WAV) : NULL;
    if (hb_on) { HANDLE h = CreateThread(NULL, 0, x_tv_thread, NULL, 0, NULL); if (h) CloseHandle(h); }
#ifndef DN_TEST
    ph_hook();
#endif
    llog("speaker: wanted music %d, siren %d (full <= 5 m, gone at %.0f m), phone ring %d, caller lines %d, heartbeat %d (<= %d %%), volume %d%%",
         wm_on, sr_on, sr_range, ph_ring_on, ph_lines_on, hb_on, hb_pct, (int)(ca_spk_vol * 100));
}
#endif
