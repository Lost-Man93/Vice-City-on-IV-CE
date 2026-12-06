/* ds5game.h - the DualSense gameplay model, rebuilt clean-room from the behaviour of GTA_IV_DualSense.asi 2.2 Pro
 * (Claude, 2026-12-02). Every rule and constant is documented in local/ds5native-2026-12-02/SPEC.md; this file only
 * expresses it. Runs on the game thread from vcsh_tick. Output goes to ds5dev.h (triggers, motors, light bar, LEDs)
 * and ds5mix.h (haptic one-shots and loops). Speaker sounds are not decided here (ds5extra.h, vcmusic).
 * User, 2026-12-02: all haptics on (including footsteps and the gear-shift kick); only the four listed sounds on
 * the speaker. */
#ifndef DS5GAME_H
#define DS5GAME_H
#include "ds5dev.h"
#include "ds5data.h"

/* ---- settings ([Controller] in VCCore.ini, was VCScriptHook.ini; the game's Settings menu writes the same values) -------------- */
static struct {
    int enabled, haptics, master, i_engine, i_impact, i_weapon, i_ambient;
    int veh_engine, idle_rumble, road, gear_shift, weapons, footsteps, nearby, nearby_range;
    int triggers, strength, veh_mode, wpn_mode, abs, redline, surface, gear_pulse;
    int lightbar, lb_mode, brightness, static_r, static_g, static_b, player_leds, rumble_fallback;
} C;
static int g_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
/* the mixer's view of the settings (also after a change in the Settings menu, menusync.h) */
static void d5_apply_settings(void) {
    mx_int[MX_ENGINE] = C.i_engine * 0.01f; mx_int[MX_IMPACT] = C.i_impact * 0.01f;
    mx_int[MX_WEAPON] = C.i_weapon * 0.01f; mx_int[MX_AMBIENT] = C.i_ambient * 0.01f;
    mx_master = C.haptics && C.enabled ? C.master * 0.01f : 0.f;
}
static void d5_load_settings(void) {
#define CI(key, def, lo, hi) g_clampi(vc_profile_int("Controller", key, def, g_ini), lo, hi)
    C.enabled = CI("Enabled", 1, 0, 1);            C.haptics = CI("Haptics", 1, 0, 1);
    C.master = CI("MasterIntensity", 54, 0, 150);  C.i_engine = CI("EngineIntensity", 52, 0, 150);
    C.i_impact = CI("ImpactIntensity", 50, 0, 150); C.i_weapon = CI("WeaponIntensity", 54, 0, 150);
    C.i_ambient = CI("AmbientIntensity", 41, 0, 150);
    C.veh_engine = CI("VehicleEngine", 1, 0, 1);   C.idle_rumble = CI("EngineIdleRumble", 1, 0, 1);
    C.road = CI("RoadSurface", 1, 0, 1);           C.gear_shift = CI("GearShift", 1, 0, 1);
    C.weapons = CI("WeaponHaptics", 1, 0, 1);      C.footsteps = CI("Footsteps", 1, 0, 1);
    C.nearby = CI("NearbyVehicles", 1, 0, 1);      C.nearby_range = CI("NearbyRange", 9, 2, 40);
    C.triggers = CI("Triggers", 1, 0, 1);          C.strength = CI("TriggerStrength", 40, 0, 100);
    C.veh_mode = CI("VehicleTriggerMode", 2, 0, 3); C.wpn_mode = CI("WeaponTriggerMode", 2, 0, 3);
    C.abs = CI("AbsStutter", 1, 0, 1);             C.redline = CI("RedlineBuzz", 1, 0, 1);
    C.surface = CI("SurfaceTexture", 1, 0, 1);     C.gear_pulse = CI("GearShiftPulse", 1, 0, 1);
    C.lightbar = CI("Lightbar", 1, 0, 1);          C.lb_mode = CI("LightbarMode", 0, 0, 3);
    C.brightness = CI("Brightness", 2, 0, 2);      C.static_r = CI("StaticR", 0, 0, 255);
    C.static_g = CI("StaticG", 80, 0, 255);        C.static_b = CI("StaticB", 255, 0, 255);
    C.player_leds = CI("PlayerLeds", 1, 0, 1);     C.rumble_fallback = CI("RumbleFallback", 1, 0, 1);
#undef CI
    d5_apply_settings();
}

/* ---- natives by name: the game's own native table ----------------------------------------------------------------
 * CE 1.2.0.59 looks a handler up by hash with 0x86FCE0 (stdcall fn(hash) -> handler; vcsh_loader.c init() checks its
 * bytes before anything here runs). Names -> CE hashes from the SC-CL table the project's ScriptHook.dll is built
 * from (native/scripthook/natives_table.h, 2,827 names, sorted). The table is filled while the engine starts; until
 * then (pointer at 0x86FCE0+3 still empty) nothing is looked up, so no name is cached as missing. */
#include "../scripthook/natives_table.h"
typedef struct { void *ret; UINT32 argc; void *args; UINT32 zero; } DNatCtx;
typedef void (__cdecl *DNatFn)(DNatCtx *);
#define DN_SLOTS 256
static struct { const char *name; DNatFn fn; } dn_tab[DN_SLOTS];
static uint32_t dn_hash_of(const char *name) {
    int lo = 0, hi = (int)(sizeof k_natives / sizeof *k_natives) - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2, c = strcmp(k_natives[mid].n, name); if (!c) return k_natives[mid].id; if (c < 0) lo = mid + 1; else hi = mid - 1; }
    return 0;
}
#ifndef DN_TEST                                  /* fixtures (local/ds5native-2026-12-02/fixtures) supply these three */
#define DN_LOOKUP 0x86FCE0u
static void *dn_lookup(uint32_t id) { return ((void *(__stdcall *)(uint32_t))VC_VA(DN_LOOKUP))(id); }
static int dn_bind(void) { return readable(VC_VA(DN_LOOKUP + 3), 4) && **(uint32_t *const *)VC_VA(DN_LOOKUP + 3) != 0; }
#endif
static DNatFn dn_find(const char *name) {
    unsigned h = 2166136261u; for (const char *p = name; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    for (unsigned i = h & (DN_SLOTS - 1), n = 0; n < DN_SLOTS; i = (i + 1) & (DN_SLOTS - 1), n++) {
        if (dn_tab[i].name && !strcmp(dn_tab[i].name, name)) return dn_tab[i].fn;
        if (!dn_tab[i].name) {
            uint32_t id = dn_hash_of(name);
            DNatFn f = id ? (DNatFn)dn_lookup(id) : NULL;
            if (!f) llog("controller: native %s %s", name, id ? "not in the game's table" : "unknown name");
            dn_tab[i].name = name; dn_tab[i].fn = f; return f;
        }
    }
    return NULL;
}
#ifndef DN_TEST
/* the player exists (same validated chain as VCCutscene / ScriptHook.dll): natives that take the player are safe */
static int x_player_ready(void) {
    if (!readable(VC_VA(0x1036F14), 4) || !readable(VC_VA(0x18B6F1C), 4)) return 0;
    uintptr_t pool = *(uintptr_t *)VC_VA(0x18B6F1C);
    if (!pool || !readable(pool, 0x1c)) return 0;
    int index = *(int32_t *)VC_VA(0x1036F14);
    if (index < 0 || index > 31 || !readable(VC_VA(0x11A8808 + 4u * (unsigned)index), 4)) return 0;
    uintptr_t info = *(uintptr_t *)VC_VA(0x11A8808 + 4u * (unsigned)index);
    if (!info || !readable(info, 0x59c)) return 0;
    uintptr_t ped = *(uintptr_t *)(info + 0x598);
    return ped && readable(ped, 0x220);
}
#endif
static int dn_has(const char *name) { return dn_find(name) != NULL; }
static UINT32 dn(const char *name, int argc, UINT32 a0, UINT32 a1, UINT32 a2, UINT32 a3, UINT32 a4, UINT32 a5) {
    DNatFn f = dn_find(name); if (!f) return 0;
    UINT32 r = 0, args[8] = { a0, a1, a2, a3, a4, a5, 0, 0 };
    DNatCtx c = { &r, (UINT32)argc, args, 0 }; f(&c); return r;
}
#define P(x) ((UINT32)(uintptr_t)(x))
#define N0(n) dn(n, 0, 0, 0, 0, 0, 0, 0)
#define N1(n, a) dn(n, 1, (UINT32)(a), 0, 0, 0, 0, 0)
#define N2(n, a, b) dn(n, 2, (UINT32)(a), (UINT32)(b), 0, 0, 0, 0)
#define N3(n, a, b, c) dn(n, 3, (UINT32)(a), (UINT32)(b), (UINT32)(c), 0, 0, 0)
#define N4(n, a, b, c, d) dn(n, 4, (UINT32)(a), (UINT32)(b), (UINT32)(c), (UINT32)(d), 0, 0)
static UINT32 g_f2u(float f) { UINT32 u; memcpy(&u, &f, 4); return u; }

/* ---- vehicle database: vehicles.ide types + handling.dat + map/vehicles.txt banks -------------------------------- */
typedef struct { unsigned hash; char name[24], handling[24], bank[32]; int bike, boat, heli, plane, train; float mass, force, top; int gears; } DVeh;
static DVeh *g_veh; static unsigned g_nveh;
static unsigned g_joaat(const char *s) {
    unsigned h = 0; for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; h += c; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15; return h;
}
static char *g_slurp(const char *path, unsigned *n) {
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(f, NULL), got = 0; char *b = (char *)HeapAlloc(GetProcessHeap(), 0, sz + 1);
    if (!b || !ReadFile(f, b, sz, &got, NULL)) { CloseHandle(f); if (b) HeapFree(GetProcessHeap(), 0, b); return NULL; }
    CloseHandle(f); b[got] = 0; if (n) *n = got; return b;
}
static char *g_line(char **cur) {                 /* next non-empty line, cut in place */
    char *s = *cur; while (*s == '\r' || *s == '\n') s++;
    if (!*s) { *cur = s; return NULL; }
    char *e = s; while (*e && *e != '\r' && *e != '\n') e++;
    if (*e) *e++ = 0;
    *cur = e; return s;
}
static DVeh *g_veh_find(unsigned hash) { for (unsigned i = 0; i < g_nveh; i++) if (g_veh[i].hash == hash) return &g_veh[i]; return NULL; }
static void g_load_vehicles(const char *root) {
    char p[MAX_PATH]; char *ide, *hd, *line, *ctx; int in_cars = 0;
    snprintf(p, sizeof p, "%s\\update\\common\\data\\vehicles.ide", root);
    if (!(ide = g_slurp(p, NULL))) { snprintf(p, sizeof p, "%s\\common\\data\\vehicles.ide", root); ide = g_slurp(p, NULL); }
    if (!ide) { llog("controller: vehicles.ide not found - vehicles use the default class"); return; }
    g_veh = (DVeh *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 1024 * sizeof(DVeh));
    for (ctx = ide; g_veh && g_nveh < 1024 && (line = g_line(&ctx)) != NULL;) {
        while (*line == ' ' || *line == '\t') line++;
        if (*line == '#' || !*line) continue;
        if (!strncmp(line, "cars", 4)) { in_cars = 1; continue; }
        if (!strncmp(line, "end", 3)) { in_cars = 0; continue; }
        if (!in_cars) continue;
        char name[64] = "", txd[64], type[32] = "", hid[64] = "";
        if (sscanf(line, " %63[^, \t] , %63[^, \t] , %31[^, \t] , %63[^, \t]", name, txd, type, hid) < 4) continue;
        DVeh *v = &g_veh[g_nveh++];
        strncpy(v->name, name, sizeof v->name - 1); strncpy(v->handling, hid, sizeof v->handling - 1); v->hash = g_joaat(name);
        v->bike = !_stricmp(type, "bike"); v->boat = !_stricmp(type, "boat"); v->heli = !_stricmp(type, "heli");
        v->plane = !_stricmp(type, "plane"); v->train = !_stricmp(type, "train");
        v->mass = 1500.f; v->gears = 5; v->force = 0.15f; v->top = 150.f;
    }
    HeapFree(GetProcessHeap(), 0, ide);
    snprintf(p, sizeof p, "%s\\update\\common\\data\\handling.dat", root);
    if (!(hd = g_slurp(p, NULL))) { snprintf(p, sizeof p, "%s\\common\\data\\handling.dat", root); hd = g_slurp(p, NULL); }
    unsigned matched = 0;
    if (hd) {
        for (ctx = hd; (line = g_line(&ctx)) != NULL;) {
            if (*line < 'A' || *line > 'Z') continue;          /* data rows start with the upper-case id */
            char id[64]; float mass, drag, sub, cx, cy, cz, bias, force, inertia, top; int gears;
            if (sscanf(line, "%63s %f %f %f %f %f %f %f %d %f %f %f", id, &mass, &drag, &sub, &cx, &cy, &cz, &bias, &gears, &force, &inertia, &top) != 12) continue;
            for (unsigned i = 0; i < g_nveh; i++) if (!_stricmp(g_veh[i].handling, id)) {
                g_veh[i].mass = mass; g_veh[i].gears = gears; g_veh[i].force = force; g_veh[i].top = top; matched++;
            }
        }
        HeapFree(GetProcessHeap(), 0, hd);
    }
    unsigned n; char *map = (char *)ds5_rpf_read("map/vehicles.txt", &n), *m;
    unsigned banks = 0;
    if (map) {
        for (m = map; (line = g_line(&m)) != NULL;) {
            char model[64], bank[64]; if (sscanf(line, "%63s %63s", model, bank) != 2) continue;
            DVeh *v = g_veh_find(g_joaat(model)); if (v) { strncpy(v->bank, bank, sizeof v->bank - 1); banks++; }
        }
        HeapFree(GetProcessHeap(), 0, map);
    }
    llog("controller: %u vehicles (%u with handling, %u with a mapped engine bank)", g_nveh, matched, banks);
}

/* ---- engine banks: idle / main / high / start from the archive (roles by file name, SPEC.md) ------------------- */
typedef struct { char name[32]; char idle[96], low[96], high[96], start[96]; } DBank;
static DBank g_banks[48]; static unsigned g_nbanks;
static int g_has(const char *s, const char *k) {
    for (; *s; s++) { const char *a = s, *b = k; while (*a && *b && (*a == *b || (*a ^ 32) == *b)) { a++; b++; } if (!*b) return 1; }
    return 0;
}
static const DBank *g_bank(const char *name) {
    if (!name || !*name) return NULL;
    for (unsigned i = 0; i < g_nbanks; i++) if (!_stricmp(g_banks[i].name, name)) return &g_banks[i];
    if (g_nbanks >= sizeof g_banks / sizeof *g_banks) return NULL;
    DBank *b = &g_banks[g_nbanks]; memset(b, 0, sizeof *b); strncpy(b->name, name, sizeof b->name - 1);
    if (name[0] == '@') {   /* fixed game banks (0x100030c0): idle, main, high, start */
        static const struct { const char *n, *idle, *low, *high, *start; } F[] = {
            { "@HELI_LIGHT", "RESIDENT/HELICOPTER/INTERNAL_CABIN_TONE.wav", "RESIDENT/HELICOPTER/MAVERICK_ROTOR_LOOP.wav",
              "RESIDENT/HELICOPTER/MAIN_ROTORS_1.wav", "RESIDENT/ENGINE_RESIDENT/CHOPPER_IGNITION.wav" },
            { "@HELI_HEAVY", "RESIDENT/HELICOPTER/INTERNAL_CABIN_TONE.wav", "RESIDENT/HELICOPTER/MILITARY_ROTOR_LOOP.wav",
              "RESIDENT/HELICOPTER/MILITARY_ROTOR_1.wav", "RESIDENT/HELICOPTER/MILITARY_START_2.wav" },
            { "@PLANE", "RESIDENT/AMB_RESIDENT/JET_WHINE.wav", "RESIDENT/AMB_RESIDENT/JET_ENGINE.wav", "RESIDENT/AMB_RESIDENT/AFTERBURNER.wav", "" },
            { "@TRAIN", "RESIDENT/TRAIN/SUBWAY_IDLE_DRY.wav", "RESIDENT/TRAIN/SUBWAY_RUMBLE.wav", "RESIDENT/TRAIN/CARRIAGE_LOOP_A.wav", "" } };
        for (unsigned i = 0; i < sizeof F / sizeof *F; i++) if (!_stricmp(F[i].n, name)) {
            strcpy(b->idle, F[i].idle); strcpy(b->low, F[i].low); strcpy(b->high, F[i].high); strcpy(b->start, F[i].start);
            g_nbanks++; return b;
        }
        return NULL;
    }
    char prefix[64]; snprintf(prefix, sizeof prefix, "vehicles/%s/", name);
    const char *files[64]; unsigned n = ds5_rpf_list(prefix, files, 64);
    if (!n) return NULL;
    for (unsigned i = 0; i < n; i++) {
        const char *f = strrchr(files[i], '/'); f = f ? f + 1 : files[i];
        char *slot = NULL;
        if (g_has(f, "NULL") || g_has(f, "EXHAUST") || g_has(f, "_EX_") || g_has(f, "REVS")) continue;
        if (g_has(f, "IDLE")) slot = b->idle;
        else if (g_has(f, "START") || g_has(f, "IGNITION")) slot = b->start;
        else if (g_has(f, "HIGH")) slot = b->high;
        else if (g_has(f, "ENGINE") || g_has(f, "MAIN_LOOP") || g_has(f, "DRIVE") || g_has(f, "LOOP")) slot = b->low;
        if (slot && !*slot) strncpy(slot, files[i], 95);
    }
    if (!*b->low) strcpy(b->low, *b->high ? b->high : b->idle);
    if (!*b->high) strcpy(b->high, b->low);
    if (!*b->low) return NULL;
    g_nbanks++; return b;
}

/* ---- per-session state ----------------------------------------------------------------------------------------- */
#define CLAMP01(x) ((x) < 0.f ? 0.f : (x) > 1.f ? 1.f : (x))
static struct {
    ULONGLONG now; float dt;                  /* ms */
    UINT32 player, ped, car; int weapon, in_car, firing, wet; unsigned tick;
    int clip_prev, ammo_prev, weapon_prev; ULONGLONG last_shot;
    /* vehicle */
    UINT32 car_prev; const DVeh *veh; const D5Class *cls; int cls_idx; const DBank *bank;
    int wheeled, aircraft, bike, boat, train; float top_ms; int gears;
    float speed, rpm, rough; int gear, gear_prev; int revs_ok, revs_bad; int air, air_prev, water, on_wheels; ULONGLONG air_since;
    int engine_on; ULONGLONG entered; float health_prev, speed_prev; int health_init;
    ULONGLONG t_crash, t_jolt, t_scrape, t_ped, t_shift, t_thump, t_slap; float crash_s; int idle_state, high_state; int win[4];
    /* on foot */
    float px, py, pz, ph, pw, h_prev; int foot_init; ULONGLONG t_step, t_fire, t_melee, t_hit, t_land, t_expl, t_splash, t_bail;
    int foot_air; ULONGLONG air_start; float air_top; float hp_prev; float hit_acc;
    /* light bar */
    int wanted, dead, health_pct; int paused;
    /* nearby */
    UINT32 near_car; const DBank *near_bank; float near_vol; int near_miss;
} G;

/* pad inputs (vpad.h): throttle R2, brake L2, handbrake R1 */
static void g_inputs(float *t, float *b, int *hb) {
    EnterCriticalSection(&v_cs); VPad p = v_state.g; LONG live = v_live; LeaveCriticalSection(&v_cs);
    if (!live) { *t = *b = 0; *hb = 0; return; }
    *t = p.rt / 255.f; *b = p.lt / 255.f; *hb = (p.b & 0x0200) != 0;
}
static float g_wmode(int mode) { return mode == 1 ? 0.55f : mode == 2 ? 0.80f : 1.05f; }
static BYTE g_force(float f) { int v = (int)f; return (BYTE)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void g_eff(BYTE e[5], int mode, int start, int end, float force, int freq) {
    e[0] = (BYTE)mode; e[1] = (BYTE)start; e[2] = (BYTE)end; e[3] = g_force(force); e[4] = (BYTE)freq;
}

/* ---- weapons (0x10021990, 0x100215b0) --------------------------------------------------------------------------- */
static void g_weapon_triggers(int cls, int firing, BYTE r2[5]) {
    memset(r2, 0, 5);
    if (!C.triggers || !C.wpn_mode) return;
    float s = g_wmode(C.wpn_mode);
    switch (cls) {
    case 1: g_eff(r2, 1, 20, 0, 60 * s, 0); break;
    case 2: g_eff(r2, 2, 45, 105, 105 * s, 0); break;
    case 3: g_eff(r2, 2, 55, 135, 150 * s, 0); break;
    case 4: if (firing) g_eff(r2, 3, 35, 0, 95 * s, 30); else g_eff(r2, 2, 40, 95, 80 * s, 0); break;
    case 5: if (firing) g_eff(r2, 3, 40, 0, 115 * s, 24); else g_eff(r2, 2, 45, 110, 100 * s, 0); break;
    case 6: g_eff(r2, 2, 85, 165, 175 * s, 0); break;
    case 7: if (firing) g_eff(r2, 3, 30, 0, 140 * s, 18); else g_eff(r2, 2, 60, 150, 160 * s, 0); break;
    case 8: g_eff(r2, 1, 25, 0, 115 * s, 0); break;
    }
}
static char g_wfire[128][96], g_wreload[128][96];
static void g_load_weapons(void) {
    unsigned n; char *map = (char *)ds5_rpf_read("map/weapons.txt", &n), *line, *ctx; int k = 0;
    if (!map) return;
    for (ctx = map; (line = g_line(&ctx)) != NULL;) {
        int id; char f[96], r[96];
        if (sscanf(line, "%d %95s %95s", &id, f, r) != 3 || id < 0 || id >= 128) continue;
        if (strcmp(f, "-")) strcpy(g_wfire[id], f);
        if (strcmp(r, "-")) strcpy(g_wreload[id], r);
        k++;
    }
    HeapFree(GetProcessHeap(), 0, map); llog("controller: weapon sounds for %d weapons", k);
}
static void g_weapon_haptics(int cls) {
    int w = G.weapon;
    if (!w || cls == 1) { G.weapon_prev = w; G.clip_prev = G.ammo_prev = -1; return; }
    int clip = 0, ammo = 0;
    N3("GET_AMMO_IN_CLIP", G.ped, w, P(&clip)); N3("GET_AMMO_IN_CHAR_WEAPON", G.ped, w, P(&ammo));
    if (w != G.weapon_prev) { G.weapon_prev = w; G.clip_prev = clip; G.ammo_prev = ammo; return; }
    int shot = (clip < G.clip_prev && clip >= 0) || (ammo < G.ammo_prev && ammo >= 0);
    int reload = clip > G.clip_prev && G.clip_prev >= 0;
    if (G.in_car && G.firing && G.now - G.last_shot >= d5_fire_interval(w)) { shot = 1; }
    if (shot) G.last_shot = G.now;
    if (C.weapons && w < 128) {
        if (shot && g_wfire[w][0]) mx_play(g_wfire[w], MX_WEAPON, 1.f, 1.f);
        if (reload && g_wreload[w][0]) mx_play(g_wreload[w], MX_WEAPON, 1.f, 1.f);
    }
    G.clip_prev = clip; G.ammo_prev = ammo;
}

/* ---- vehicle (0x1001ec50, 0x1001e700, 0x1001e1f0) --------------------------------------------------------------- */
static void g_vehicle_enter(void) {
    UINT32 model = 0; N2("GET_CAR_MODEL", G.car, P(&model));
    int boat = N1("IS_THIS_MODEL_A_BOAT", model) != 0, heli = N1("IS_THIS_MODEL_A_HELI", model) != 0,
        plane = N1("IS_THIS_MODEL_A_PLANE", model) != 0, bike = N1("IS_THIS_MODEL_A_BIKE", model) != 0,
        train = N1("IS_THIS_MODEL_A_TRAIN", model) != 0;
    const DVeh *v = g_veh_find(model);
    float mass = v ? v->mass : 1500.f, force = v ? v->force : 0.15f, topkmh = v ? v->top : 150.f; int gears = v ? v->gears : 5;
    int idx = -1;
    if (v && v->bank[0]) for (int i = 0; i < D5_CLASSES - 1; i++) if (!_stricmp(d5_classes[i].bank, v->bank)) { idx = i; break; }
    if (idx < 0) idx = d5_classify(bike, boat, heli, plane, train, mass, topkmh, gears, force);
    G.cls_idx = idx; G.cls = &d5_classes[idx]; G.veh = v;
    G.bank = g_bank(v && v->bank[0] ? v->bank : G.cls->bank); if (!G.bank) G.bank = g_bank(G.cls->bank);
    G.bike = bike; G.boat = boat; G.train = train; G.wheeled = !(boat || heli || plane || train); G.aircraft = heli || plane;
    G.top_ms = topkmh / 3.6f; if (G.top_ms < 10.f) G.top_ms = 40.f;
    G.gears = gears < 1 ? 5 : gears; if (G.cls->gears >= 2 && G.gears < 2) G.gears = G.cls->gears;
    G.gear = G.gear_prev = 1; G.rough = 0; G.air = G.air_prev = 0; G.on_wheels = 1; G.health_init = 0; G.speed_prev = 0;
    G.entered = G.now; G.idle_state = 0; G.high_state = 0; for (int i = 0; i < 4; i++) G.win[i] = 1;
    G.t_crash = G.t_jolt = G.t_scrape = G.t_ped = G.t_shift = G.t_thump = 0;
    UINT32 driver = 0; float spd = 0; N2("GET_DRIVER_OF_CAR", G.car, P(&driver)); N2("GET_CAR_SPEED", G.car, P(&spd));
    G.engine_on = (driver && driver != G.ped) || spd > 0.05f;
    llog("controller: vehicle %s -> class %s, bank %s (mass %.0f kg, %.0f km/h, %d gears)",
         v ? v->name : "?", G.cls->name, G.bank ? G.bank->name : "none", mass, topkmh, G.gears);
}
static void g_crashes(void) {
    float h = 0; int hp = 0;
    N2("GET_CAR_HEALTH", G.car, P(&hp)); h = (float)hp;
    if (!G.health_init) { G.health_prev = h; G.speed_prev = G.speed; G.health_init = 1; return; }
    float dh = G.health_prev - h, dv = G.speed_prev - G.speed, dts = G.dt * 0.001f;
    if (dts < 0.005f) dts = 0.005f; if (dts > 0.1f) dts = 0.1f;
    float decel = dv / dts;
    if (N1("HAS_PLAYER_DAMAGED_AT_LEAST_ONE_PED", G.player)) {
        N1("CLEAR_PLAYER_HAS_DAMAGED_AT_LEAST_ONE_PED", G.player);
        if (G.wheeled && !G.air && G.speed > 2.5f && G.now - G.t_ped >= 350) {
            G.t_ped = G.now;
            mx_play(G.speed > 13.f ? "RESIDENT/COLLISIONS/PED_CAR_CRUNCH_COLLISION_1.wav" : "RESIDENT/COLLISIONS/PED_CAR_BODY_COLLISION_1.wav", MX_IMPACT,
                    (CLAMP01((G.speed - 2.5f) * 0.0625f) * 0.5f + 0.14f) * G.cls->crash, 1.f);
            G.health_prev = h; G.speed_prev = G.speed; return;
        }
    }
    if (decel > 25.f && dv > 0.6f && G.speed_prev > 3.f) {
        float s = CLAMP01((dv - 0.6f) / 8.4f); if (dh < 1.f) s *= 0.3f;
        if (!(G.now - G.t_crash < 220 && s <= G.crash_s * 1.5f)) {
            G.t_crash = G.now; G.crash_s = s; if (s > 0.18f) G.t_jolt = G.now;
            mx_play(s > 0.55f ? "RESIDENT/COLLISIONS/MAIN_METAL_VEHICLE_COLLISION_4.wav" :
                    s > 0.25f ? "RESIDENT/COLLISIONS/MAIN_METAL_VEHICLE_COLLISION_SM_03.wav" :
                                "RESIDENT/COLLISIONS/MAIN_METAL_VEHICLE_COLLISION_SM_01.wav", MX_IMPACT, (s * 1.45f + 0.05f) * G.cls->crash, 1.f);
        }
    } else if (dh > 0 && G.speed > 2.f && G.now - G.t_scrape >= 221) {
        G.t_scrape = G.now;
        float lv = G.speed / 40.f * 0.22f + 0.09f; if (lv > 0.3f) lv = 0.3f;
        mx_play(G.speed > 12.f ? "RESIDENT/COLLISIONS/CAR_SCRAPE_SQUEAL_A.wav" : "RESIDENT/COLLISIONS/CAR_METAL_SCRAPE_1.wav", MX_IMPACT, lv * G.cls->crash, 1.f);
    }
    G.health_prev = h; G.speed_prev = G.speed;
}
static void g_pedals(float t, float b, BYTE l2[5], BYTE r2[5]) {
    memset(l2, 0, 5); memset(r2, 0, 5);
    if (!C.triggers || !C.veh_mode || !G.cls) return;
    if (G.air && G.wheeled) return;
    const D5Class *c = G.cls; float m = g_wmode(C.veh_mode), u = G.top_ms > 1.f ? G.speed / G.top_ms : 0.f;
    if (G.t_jolt && G.now - G.t_jolt < 260) {
        float f = c->bump_force * 1.15f * m; int q = g_clampi(c->bump_freq + 8, 1, 60);
        g_eff(r2, 3, 0, 0, f, q); g_eff(l2, 3, 0, 0, f, q); return;
    }
    if (G.t_scrape && G.now - G.t_scrape < 200) {
        float f = c->bump_force * 0.7f * m; int q = g_clampi(c->bump_freq + 14, 1, 60);
        g_eff(r2, 3, c->r2_start, 0, f, q); g_eff(l2, 3, c->l2_start, 0, f / 2, q); return;
    }
    float bf = (u * 0.65f + 0.35f) * b; if (bf > 1.f) bf = 1.f;
    if (C.abs && b > 0.75f && G.speed > 9.f && G.wheeled && !G.air) g_eff(l2, 3, c->l2_start, 0, c->l2_force * 0.55f * m, 22);
    else if (bf > 0.03f) g_eff(l2, 1, c->l2_start, 0, c->l2_force * bf * m, 0);
    if (C.redline && G.rpm > 0.93f && t > 0.5f && !G.air) { g_eff(r2, 3, c->r2_start, 0, c->r2_force * 0.62f * m, 34); return; }
    if (C.surface && G.rough > 2.6f && G.speed > 5.f && G.wheeled) {
        float k = (G.rough - 2.6f) / 7.f; if (k > 1.f) k = 1.f;
        g_eff(r2, 3, c->r2_start, 0, (k * 0.5f + 0.4f) * c->bump_force * m, g_clampi(c->bump_freq + (int)(12.f * k), 1, 60)); return;
    }
    if (C.gear_pulse && G.t_shift && G.now - G.t_shift < 90 && C.gear_shift && c->gear_thump) { g_eff(r2, 1, c->r2_start, 0, c->r2_force * 0.25f * m, 0); return; }
    float g = G.aircraft ? 0.75f * t : (G.rpm * 0.45f + 0.3f + u * 0.25f) * t; if (g > 1.f) g = 1.f;
    if (g > 0.03f) g_eff(r2, 1, c->r2_start, 0, c->r2_force * g * m, 0);
}
static void g_vehicle(BYTE l2[5], BYTE r2[5]) {
    if (G.car != G.car_prev) { G.car_prev = G.car; g_vehicle_enter(); }
    if (!G.cls) return;
    float t, b; int hb; g_inputs(&t, &b, &hb);
    float spd = 0; N2("GET_CAR_SPEED", G.car, P(&spd)); G.speed = spd;
    /* RPM and gear */
    float revs = 0; int gear = 0;
    if (G.revs_ok >= 0 && dn_has("GET_VEHICLE_ENGINE_REVS")) { N2("GET_VEHICLE_ENGINE_REVS", G.car, P(&revs)); N2("GET_VEHICLE_GEAR", G.car, P(&gear)); }
    if (G.revs_ok >= 0 && G.speed > 8.f && (revs <= 0.0001f || revs >= 1.5f) && ++G.revs_bad > 120) { G.revs_ok = -1; llog("controller: engine revs native unusable; simulating RPM"); }
    if (G.revs_ok >= 0 && revs > 0.0001f && revs < 1.5f) { G.rpm = revs > 1.f ? 1.f : revs; G.gear = gear >= 1 && gear <= 10 ? gear : 1; }
    else {
        float span = G.top_ms / (float)G.gears; if (span < 1.f) span = 1.f;
        G.gear = (int)(G.speed / span) + 1; if (G.gear > G.gears) G.gear = G.gears;
        G.rpm = G.speed >= G.top_ms ? 0.98f : fmodf(G.speed, span) / span;
        if (t > 0.1f && G.speed < 8.f) { G.rpm += 0.7f * t; if (G.rpm > 0.98f) G.rpm = 0.98f; }
    }
    G.air = G.wheeled && N1("IS_CAR_IN_AIR_PROPER", G.car) != 0;
    G.water = G.boat && N1("IS_CAR_IN_WATER", G.car) != 0;
    if (G.wheeled && (G.tick & 7) == 0) G.on_wheels = N1("IS_VEHICLE_ON_ALL_WHEELS", G.car) != 0;
    /* surface roughness */
    if (G.wheeled) {
        float tg = 0;
        if (hb && G.speed > 4.f) tg = 0.16f * G.speed + 3.f;
        if (t > 0.8f && G.speed < 9.f && G.rpm > 0.55f) { float x = (0.9f - G.speed / 10.f) * 3.f + 3.2f; if (x > tg) tg = x; }
        if (b > 0.88f && G.speed > 14.f) { float x = 0.09f * G.speed + 2.8f; if (x > tg) tg = x; }
        if (!G.on_wheels && !G.air && G.speed > 6.f && tg < 2.6f) tg = 2.6f;
        if (tg > 10.f) tg = 10.f;
        G.rough += (tg - G.rough) * 0.25f; if (G.rough < 0.02f) G.rough = 0;
    } else G.rough = 0;
    /* engine running */
    if ((G.tick & 7) == 0 && N1("IS_CAR_DEAD", G.car)) G.engine_on = 0;
    else if (!G.engine_on && (t > 0.1f || G.speed > 3.f || G.now - G.entered > 2000)) {
        G.engine_on = 1;
        const char *s = G.bank && G.bank->start[0] ? G.bank->start : G.bike ? "RESIDENT/ENGINE_RESIDENT/MOPED_600_CC_IGNITION.wav" :
                        (G.cls_idx == 8 || G.cls_idx == 9) ? "RESIDENT/ENGINE_RESIDENT/TRUCK_IGNITION_1.wav" : "RESIDENT/ENGINE_RESIDENT/START_1.wav";
        mx_play(s, MX_ENGINE, 0.45f, 1.f);
    }
    /* gear change */
    if (G.gear != G.gear_prev) {
        if (G.gear > G.gear_prev && G.gear_prev > 0) {
            G.t_shift = G.now;
            if (C.gear_shift && G.cls->gear_thump) { G.t_thump = G.now; mx_play("RESIDENT/ENGINE_RESIDENT/GEAR_TRANSMISSION.wav", MX_ENGINE, G.cls->thump * 0.2f, 1.f); }
        }
        G.gear_prev = G.gear;
    }
    if (G.engine_on) g_crashes(); else { G.speed_prev = G.speed; }
    /* windows */
    if ((G.tick & 3) == 0 && dn_has("IS_VEH_WINDOW_INTACT"))
        for (int i = 0; i < 4; i++) {
            int intact = N2("IS_VEH_WINDOW_INTACT", G.car, i) != 0;
            if (G.win[i] && !intact) mx_play("RESIDENT/COLLISIONS/GLASS_SMASH_1.wav", MX_IMPACT, 0.38f, 1.f);
            G.win[i] = intact;
        }
    /* landing */
    if (G.wheeled) {
        if (G.air && !G.air_prev) G.air_since = G.now;
        if (!G.air && G.air_prev && G.now - G.air_since > 150) {
            float lvl = (G.now - G.air_since - 150) / 1000.f * 0.3f + 0.22f; if (lvl > 0.75f) lvl = 0.75f;
            mx_play("Custom/fall-light.wav", MX_IMPACT, lvl * G.cls->land, 1.f);
        }
        G.air_prev = G.air;
    }
    /* boat slaps */
    if (G.boat && G.speed > 6.f) {
        int iv = 900 - (int)(G.speed * 22.f); if (iv < 120) iv = 120;
        if (G.now - G.t_slap > (ULONGLONG)iv) { G.t_slap = G.now; float lv = G.speed / 25.f * 0.3f + 0.15f; mx_play("RESIDENT/WATER/BOAT_SLAP_1.wav", MX_AMBIENT, lv > 0.5f ? 0.5f : lv, 1.f); }
    }
    /* engine loop (slot 0) */
    if (C.veh_engine && G.bank && G.engine_on) {
        if (!G.idle_state) { if (G.rpm < 0.16f && G.speed < 1.2f) G.idle_state = 1; }
        else if (G.rpm > 0.22f || G.speed > 2.f) G.idle_state = 0;
        if (!G.high_state) { if (G.rpm > 0.6f) G.high_state = 1; } else if (G.rpm < 0.5f) G.high_state = 0;
        const char *s = G.idle_state && C.idle_rumble && G.bank->idle[0] ? G.bank->idle : G.high_state && G.bank->high[0] ? G.bank->high : G.bank->low;
        float u = G.top_ms > 1.f ? G.speed / G.top_ms : 0.f; if (u > 1.f) u = 1.f;
        float lvl = G.cls->engine_gain * (s == G.bank->idle ? G.cls->idle_gain : u * 0.3f + G.rpm * 0.45f + 0.3f);
        if (G.air) lvl *= 0.35f;
        if ((G.t_shift && G.now - G.t_shift < 350) || (G.t_thump && G.now - G.t_thump < 250)) lvl = 0;
        mx_loop_set(0, s, lvl > 0 ? lvl : 0.0001f, MX_ENGINE, G.cls->pitch_base + G.rpm * G.cls->pitch_range);
    } else mx_loop_stop(0);
    /* road layer (slot 1) */
    if (C.road && G.engine_on) {
        if (G.boat) { float u = G.speed / 22.f > 1.f ? 1.f : G.speed / 22.f; mx_loop_set(1, "RESIDENT/WATER/PROP_TURBULANCE_LOOP_A.wav", u * 0.45f + 0.18f, MX_AMBIENT, 0.85f + 0.35f * u); }
        else if (G.wheeled && !G.air && G.speed >= 1.f) {
            if (G.rough <= 2.2f || G.speed <= 4.f) {
                float u = G.speed / 35.f > 1.f ? 1.f : G.speed / 35.f;
                mx_loop_set(1, G.wet ? "RESIDENT/WHEEL_LOOPS/WET_ROAD_LOOP_A.wav" : "RESIDENT/WHEEL_LOOPS/DETAILED_TYRE_CLOSE.wav", u * 0.26f + 0.06f, MX_AMBIENT, 0.85f + 0.4f * u);
            } else {
                float k = (G.rough - 2.2f) * 0.125f; if (k > 1.f) k = 1.f;
                mx_loop_set(1, G.wet ? "RESIDENT/WHEEL_LOOPS/WET_SKID_A.wav" : "RESIDENT/WHEEL_LOOPS/MAIN_TARMAC_SKID_A.wav", k * 0.55f + 0.2f, MX_AMBIENT, 0.85f + 0.4f * k);
            }
        } else mx_loop_stop(1);
    } else mx_loop_stop(1);
    /* rain on the roof (slot 2) */
    if (G.wet && G.wheeled) mx_loop_set(2, "RESIDENT/RAIN/CAR_RAIN_LOOP_1_A.wav", 0.035f, MX_AMBIENT, 1.f); else mx_loop_stop(2);
    mx_loop_stop(3);
    g_pedals(t, b, l2, r2);
}

/* ---- on foot (0x1001aa60, 0x1001a7c0, 0x10005b90) ---------------------------------------------------------------- */
static void g_nearby(void) {
    if (!C.nearby || !dn_has("GET_CLOSEST_CAR")) { mx_loop_stop(3); return; }
    if (G.tick % 6 == 0) {
        UINT32 car = dn("GET_CLOSEST_CAR", 6, g_f2u(G.px), g_f2u(G.py), g_f2u(G.pz), g_f2u((float)C.nearby_range), 0, 70);
        float d = 1e9f;
        if (car) { float x = 0, y = 0, z = 0; N4("GET_CAR_COORDINATES", car, P(&x), P(&y), P(&z)); d = sqrtf((x - G.px) * (x - G.px) + (y - G.py) * (y - G.py) + (z - G.pz) * (z - G.pz)); }
        if (!car || d <= 0.05f || d >= C.nearby_range * 1.6f) { if (++G.near_miss >= 21) { G.near_car = 0; G.near_vol = 0; } }
        else {
            G.near_miss = 0;
            float spd = 0; UINT32 drv = 0; N2("GET_CAR_SPEED", car, P(&spd)); N2("GET_DRIVER_OF_CAR", car, P(&drv));
            if (drv || spd > 0.1f) {
                if (car != G.near_car) {
                    G.near_car = car; UINT32 model = 0; N2("GET_CAR_MODEL", car, P(&model));
                    const DVeh *v = g_veh_find(model); int idx = -1;
                    if (v && v->bank[0]) G.near_bank = g_bank(v->bank);
                    else { idx = d5_classify(v && v->bike, v && v->boat, v && v->heli, v && v->plane, v && v->train,
                                             v ? v->mass : 1500.f, v ? v->top : 150.f, v ? v->gears : 5, v ? v->force : 0.15f);
                           G.near_bank = g_bank(d5_classes[idx].bank); }
                }
                float k = 1.f - d / (float)C.nearby_range; G.near_vol = k > 0 ? k * 0.6f : 0;
            } else G.near_vol = 0;
        }
    }
    if (G.near_vol > 0.001f && G.near_bank) mx_loop_set(3, G.near_bank->idle[0] ? G.near_bank->idle : G.near_bank->low, G.near_vol, MX_AMBIENT, 1.f);
    else mx_loop_stop(3);
}
static void g_foot(void) {
    mx_loop_stop(0); mx_loop_stop(1);
    float x = 0, y = 0, z = 0; N4("GET_CHAR_COORDINATES", G.ped, P(&x), P(&y), P(&z));
    float dts = G.dt * 0.001f; if (dts < 0.005f) dts = 0.005f; if (dts > 0.1f) dts = 0.1f;
    if (!G.foot_init) { G.px = x; G.py = y; G.pz = z; G.ph = 0; G.foot_init = 1; return; }
    float h = sqrtf((x - G.px) * (x - G.px) + (y - G.py) * (y - G.py)) / dts, w = (z - G.pz) / dts;
    G.px = x; G.py = y; G.pz = z;
    int swim = N1("IS_CHAR_SWIMMING", G.ped) != 0;
    if (swim) { float lvl = h * 0.1f + 0.18f; mx_loop_set(2, "RESIDENT/WATER/SPLASH_LOOP_A.wav", lvl > 0.7f ? 0.7f : lvl, MX_AMBIENT, 1.f); }
    else if (G.wet) mx_loop_set(2, "RESIDENT/RAIN/TARMAC_RAIN_LOOP_1_A.wav", 0.11f, MX_AMBIENT, 1.f);
    else mx_loop_stop(2);
    if (C.footsteps && !swim && h > 2.f && G.now - G.t_step > 260) { G.t_step = G.now; mx_play("RESIDENT/FEET_RESIDENT/HEAVY_BOOT_HEAL_1.wav", MX_AMBIENT, 1.f, 1.f); }
    if (N1("IS_CHAR_ON_FIRE", G.ped) && G.now - G.t_fire > 400) { G.t_fire = G.now; mx_play("Custom/on-fire.wav", MX_IMPACT, 1.f, 1.f); }
    if (N1("HAS_PLAYER_DAMAGED_AT_LEAST_ONE_PED", G.player)) {
        N1("CLEAR_PLAYER_HAS_DAMAGED_AT_LEAST_ONE_PED", G.player);
        if (!G.firing && G.now - G.t_melee > 220) { G.t_melee = G.now; mx_play("RESIDENT/MELEE/BODY_BLOW_1.wav", MX_IMPACT, 1.f, 1.f); }
    }
    /* falls */
    int air = dn_has("IS_CHAR_IN_AIR") ? N1("IS_CHAR_IN_AIR", G.ped) != 0 : w < -2.f;
    if (air) { if (!G.foot_air) { G.air_start = G.now; G.air_top = z; } if (z > G.air_top) G.air_top = z; }
    else if (G.foot_air && G.now - G.air_start > 350 && G.air_top - z > 1.2f && G.now - G.t_land > 400) {
        G.t_land = G.now;
        int heavy = !(G.now - G.air_start < 1100 || G.air_top - z <= 6.f);
        mx_play(heavy ? "Custom/fall-heavy.wav" : "Custom/fall-light.wav", MX_IMPACT, 1.f, 1.f);
    }
    G.foot_air = air;
    /* damage */
    int hpi = 0; N2("GET_CHAR_HEALTH", G.ped, P(&hpi)); float hp = (float)hpi;
    float dmg = G.hp_prev > 0 ? G.hp_prev - hp : 0, stop = h > 14.f ? 0 : G.h_prev - h;
    if (G.t_bail && G.now - G.t_bail < 3000 && (dmg > 0 || stop > 3.f)) { mx_play("Custom/fall-heavy.wav", MX_IMPACT, 1.f, 1.f); G.t_bail = 0; }
    else if (dmg > 0 && dmg < 100) {
        G.hit_acc += dmg;
        if (G.now - G.t_hit > 260 && G.now - G.t_land > 900) { G.t_hit = G.now; mx_play("Custom/fall-light.wav", MX_IMPACT, CLAMP01(0.3f + G.hit_acc / 40.f), 1.f); G.hit_acc = 0; }
    } else if (dmg <= 0 && stop > 3.f && h < 1.f && w > -1.f && w < 1.f && G.now - G.t_hit > 500) {
        G.t_hit = G.now; mx_play("Custom/fall-light.wav", MX_IMPACT, 1.f, 1.f);
    }
    G.hp_prev = hp; G.h_prev = h;
    /* explosions within 60 m */
    if (dn("IS_EXPLOSION_IN_SPHERE", 5, (UINT32)-1, g_f2u(x), g_f2u(y), g_f2u(z), g_f2u(60.f), 0)) {
        int type = 99;
        for (int k = 0; k < 13; k++) if (dn("IS_EXPLOSION_IN_SPHERE", 5, (UINT32)k, g_f2u(x), g_f2u(y), g_f2u(z), g_f2u(60.f), 0)) { type = k; break; }
        if (type >= 9 && type <= 12) { if (G.now - G.t_splash > 500) { G.t_splash = G.now; mx_play("RESIDENT/WATER/CAR_SPLASH.wav", MX_IMPACT, 1.f, 1.f); } }
        else if (G.now - G.t_expl > 500) {
            G.t_expl = G.now;
            mx_play(type == 0 || type == 8 ? "RESIDENT/EXPLOSIONS/LOWS_GRENADE_EXPLOSION.wav" : type == 1 ? "RESIDENT/EXPLOSIONS/MOLOTOV_LOW.wav" : "Custom/explosion.wav", MX_IMPACT, 1.f, 1.f);
        }
    }
    g_nearby();
}

/* ---- light bar: 0 = VCCore's scheme since step 187 (health colours, police double flash while wanted - in cars too, as
 * played), 1 = health only, 2 = engine RPM in a vehicle, 3 = the static colour (StaticR/G/B) ----------------------- */
static void g_lightbar(BYTE *r, BYTE *g, BYTE *b) {
    *r = *g = *b = 0;
    if (C.lb_mode == 3) { *r = (BYTE)C.static_r; *g = (BYTE)C.static_g; *b = (BYTE)C.static_b; return; }
    if (C.lb_mode == 2) { if (G.in_car && G.cls) { *r = (BYTE)(255 * G.rpm); *g = (BYTE)(255 * (1 - G.rpm)); } return; }   /* RPM; dark on foot */
    if (C.lb_mode == 0 && G.wanted > 0 && !G.dead) {
        static const struct { DWORD until; BYTE r, g, b; } P6[] = {
            { 90, 255, 0, 0 }, { 140, 0, 0, 0 }, { 230, 255, 0, 0 }, { 300, 0, 0, 0 },
            { 390, 0, 0, 255 }, { 440, 0, 0, 0 }, { 530, 0, 0, 255 }, { 600, 0, 0, 0 } };
        DWORD t = GetTickCount() % 600; unsigned k = 0; while (k < 7 && t >= P6[k].until) k++;
        *r = P6[k].r; *g = P6[k].g; *b = P6[k].b; return;
    }
    int p = G.dead ? 0 : G.health_pct;                 /* 100 green, 50 yellow, 1 (and 0) red */
    if (p >= 50) { *r = (BYTE)((100 - p) * 255 / 50); *g = 255; }
    else { *r = 255; *g = (BYTE)(p <= 1 ? 0 : (p - 1) * 255 / 49); }
}

/* ---- per frame -------------------------------------------------------------------------------------------------- */
static volatile LONG g_ready; static ULONGLONG g_last; static int g_logged_live; static char g_root[MAX_PATH];
/* DllMain: settings and the archive index (its TOC only, ~30 KB); the data files load on a worker (d5_game_load) */
static void d5_game_init(const char *plugins_dir) {
    char p[MAX_PATH]; strncpy(g_root, plugins_dir, sizeof g_root - 1); g_root[sizeof g_root - 1] = 0;
    char *s = strrchr(g_root, '\\'); if (s) *s = 0;
    snprintf(p, sizeof p, "%s\\update\\pc\\audio\\Sfx\\controlleraudio.rpf", g_root);
    unsigned n = ds5_rpf_open(p);
    if (!n) llog("controller: %s missing or unreadable - controller sounds off (triggers, light bar and LEDs still work)", p);
    else llog("controller: controlleraudio.rpf: %u files", n);
    d5_load_settings();
    G.revs_ok = 0; G.weapon_prev = -1; G.health_pct = 100;
}
static DWORD WINAPI d5_game_load(LPVOID _) {
    (void)_; g_load_vehicles(g_root); g_load_weapons();
    InterlockedExchange(&g_ready, 1); return 0;
}
static void d5_game_frame(void) {
    if (!g_ready) return;
    ULONGLONG now = GetTickCount64();
    if (now - g_last < 8) return;                         /* ~120 Hz cap; the plugin ran every game frame */
    G.dt = g_last ? (float)(now - g_last) : 16.f; if (G.dt > 250.f) G.dt = 250.f; g_last = now; G.now = now; G.tick++;
    D5State st; memset(&st, 0, sizeof st);
    st.lb_on = (BYTE)C.lightbar; st.leds_on = (BYTE)C.player_leds; st.bright = (BYTE)C.brightness;
    if (!C.enabled || !dn_bind() || !x_player_ready()) {
        G.ped = 0; G.car_prev = 0; G.cls = NULL; mx_loop_stop(0); mx_loop_stop(1); mx_loop_stop(2); mx_loop_stop(3); d5_set(&st); return;
    }
    if (!g_logged_live) { g_logged_live = 1; llog("controller: gameplay model live (all haptics on; speaker: wanted music, siren, phone ring, caller lines, heartbeat)"); }
    G.player = N0("GET_PLAYER_ID"); G.ped = 0; N2("GET_PLAYER_CHAR", G.player, P(&G.ped));
    G.paused = N0("IS_PAUSE_MENU_ACTIVE") != 0;
    if (!G.ped) { d5_set(&st); return; }
    int w = 0; N2("GET_CURRENT_CHAR_WEAPON", G.ped, P(&w)); G.weapon = w;
    int was_in_car = G.in_car; float speed_at_exit = G.speed;
    G.in_car = N1("IS_CHAR_IN_ANY_CAR", G.ped) != 0;
    G.car = 0; if (G.in_car) N2("GET_CAR_CHAR_IS_USING", G.ped, P(&G.car));
    if (was_in_car && !G.in_car) { G.foot_init = 0; G.car_prev = 0; G.cls = NULL; if (speed_at_exit > 4.f) G.t_bail = now; mx_loop_stop(2); }
    if (!was_in_car && G.in_car) { G.foot_init = 0; mx_loop_stop(3); G.near_car = 0; }
    if ((G.tick & 31) == 1) { UINT32 wt = 0; N1("GET_CURRENT_WEATHER", P(&wt)); G.wet = wt == 7 || wt == 8 || wt == 9; }
    G.firing = N1("IS_CHAR_SHOOTING", G.ped) != 0;
    if ((G.tick & 3) == 0) {
        UINT32 wl = 0; int hp = 0, mxh = 200; N2("STORE_WANTED_LEVEL", G.player, P(&wl)); G.wanted = (int)(wl > 5 ? 5 : wl);
        N2("GET_CHAR_HEALTH", G.ped, P(&hp)); N2("GET_PLAYER_MAX_HEALTH", G.player, P(&mxh)); if (mxh < 101) mxh = 200;
        G.dead = N1("IS_CHAR_DEAD", G.ped) != 0;
        float pct = ((float)hp - 100.f) * 100.f / (float)(mxh - 100); G.health_pct = pct < 0 ? 0 : pct > 100 ? 100 : (int)(pct + 0.5f);
    }
    int cls = d5_weapon_class(w);
    g_weapon_haptics(cls);
    BYTE l2[5] = {0}, r2[5] = {0};
    if (G.in_car && G.car) g_vehicle(l2, r2);
    else { g_foot(); g_weapon_triggers(cls, G.firing, r2); }
    /* final stage (0x10013790): paused -> no triggers; Trigger Strength; rumble fallback */
    if (G.paused || !C.triggers) { memset(l2, 0, 5); memset(r2, 0, 5); }
    else {
        float s = C.strength * 0.01f; BYTE *e[2] = { l2, r2 };
        for (int i = 0; i < 2; i++) if (e[i][0]) { int f = (int)(e[i][3] * s + 0.5f); if (f > 255) f = 255; if (f <= 0) memset(e[i], 0, 5); else e[i][3] = (BYTE)f; }
    }
    if (G.paused) { mx_loop_stop(0); mx_loop_stop(1); mx_loop_stop(2); mx_loop_stop(3); }
    memcpy(st.l2, l2, 5); memcpy(st.r2, r2, 5);
    if (C.rumble_fallback) { st.motor_strong = (BYTE)(v_motor_strong >> 8); st.motor_weak = (BYTE)(v_motor_weak >> 8); }   /* vpad.h */
    g_lightbar(&st.R, &st.G, &st.B);
    st.leds = (BYTE)G.wanted;
    d5_set(&st);
}
#endif
