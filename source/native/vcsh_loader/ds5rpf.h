/* ds5rpf.h - controller sounds and maps from update\pc\audio\Sfx\controlleraudio.rpf (Claude, 2026-12-02).
 *
 * The archive is a plain GTA IV RPF2 (unencrypted, written by FourFury 0.13.3 from
 * local/ds5native-2026-12-02/tools/build_controlleraudio.py). It is not listed in rpf.xml, so the
 * game's own audio engine never mounts it; only this reader opens it.
 *   header (20 bytes): "RPF2", toc_size, entry_count, reserved, encryption (must be 0)
 *   TOC at 2048: entry_count x 16 bytes, then the name table
 *     directory: name_offset, flags, 0x80000000 | first_child, child_count
 *     file:      name_offset, size, offset | resource_byte (offset is 256-aligned), uncompressed size
 * Entry 0 is the root directory ("/"). Samples are 48 kHz signed 16-bit PCM, 1 or 2 channels.
 * Loading is lazy (first use) and cached for the session: a few MB in use instead of the whole set,
 * which matters in the 32-bit game process. */
#ifndef DS5RPF_H
#define DS5RPF_H

typedef struct { const short *pcm; unsigned frames, channels; } Ds5Sample;
typedef struct { unsigned off, size; char *path; Ds5Sample *s; } Ds5Entry;

static CRITICAL_SECTION r_cs; static int r_ready;
static HANDLE r_file = INVALID_HANDLE_VALUE;
static Ds5Entry *r_ent; static unsigned r_count;
static unsigned *r_hash; static unsigned r_hmask;      /* open addressing: index+1, 0 = empty */

static unsigned r_fnv(const char *s) {
    unsigned h = 2166136261u;
    for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; if (c == '\\') c = '/'; h = (h ^ c) * 16777619u; }
    return h;
}
static int r_eq(const char *a, const char *b) {
    for (;; a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
        if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32;
        if (x == '\\') x = '/'; if (y == '\\') y = '/';
        if (x != y) return 0;
        if (!x) return 1;
    }
}
static int r_read(unsigned off, void *buf, unsigned n) {
    OVERLAPPED ov; memset(&ov, 0, sizeof ov); ov.Offset = off; DWORD got = 0;
    return ReadFile(r_file, buf, n, &got, &ov) && got == n;
}
static char *r_strdup_join(const char *dir, const char *name) {
    size_t a = strlen(dir), b = strlen(name);
    char *p = (char *)HeapAlloc(GetProcessHeap(), 0, a + b + 2); if (!p) return NULL;
    if (a) { memcpy(p, dir, a); p[a] = '/'; memcpy(p + a + 1, name, b + 1); } else memcpy(p, name, b + 1);
    return p;
}
/* Returns the number of files indexed, 0 when the archive is missing or malformed (controller sounds off). */
static unsigned ds5_rpf_open(const char *path) {
    if (!r_ready) { InitializeCriticalSection(&r_cs); r_ready = 1; }
    r_file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (r_file == INVALID_HANDLE_VALUE) return 0;
    unsigned h[5];
    if (!r_read(0, h, sizeof h) || memcmp(h, "RPF2", 4) || h[4] != 0 || h[2] == 0 || h[2] > 100000 || h[1] > (64u << 20)) goto bad;
    unsigned n = h[2], toc = h[1];
    unsigned char *t = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, toc);
    if (!t || !r_read(2048, t, toc) || n * 16u > toc) { if (t) HeapFree(GetProcessHeap(), 0, t); goto bad; }
    const char *names = (const char *)t + n * 16u; unsigned nlen = toc - n * 16u;
    /* directory paths by entry index; walk breadth-first from the root */
    char **dpath = (char **)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof(char *));
    r_ent = (Ds5Entry *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n * sizeof(Ds5Entry));
    if (!dpath || !r_ent) goto bad;
    dpath[0] = (char *)"";
    for (unsigned i = 0; i < n; i++) {
        const unsigned *e = (const unsigned *)(t + i * 16u);
        if (!(e[2] & 0x80000000u)) continue;                     /* not a directory */
        if (!dpath[i]) continue;                                 /* unreachable directory */
        unsigned first = e[2] & 0x7FFFFFFFu, cnt = e[3];
        if (first > n || cnt > n - first) goto bad;
        for (unsigned c = first; c < first + cnt; c++) {
            const unsigned *ce = (const unsigned *)(t + c * 16u);
            if (ce[0] >= nlen) goto bad;
            const char *nm = names + ce[0];
            if (ce[2] & 0x80000000u) dpath[c] = r_strdup_join(dpath[i], nm);
            else {
                Ds5Entry *d = &r_ent[r_count++];
                d->off = ce[2] & 0xFFFFFF00u; d->size = ce[1]; d->path = r_strdup_join(dpath[i], nm);
                if (!d->path) goto bad;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, t);
    for (r_hmask = 1; r_hmask < r_count * 2; r_hmask <<= 1) {}
    r_hash = (unsigned *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, r_hmask * sizeof(unsigned)); r_hmask--;
    if (!r_hash) goto bad;
    for (unsigned i = 0; i < r_count; i++) { unsigned k = r_fnv(r_ent[i].path) & r_hmask; while (r_hash[k]) k = (k + 1) & r_hmask; r_hash[k] = i + 1; }
    return r_count;
bad:
    CloseHandle(r_file); r_file = INVALID_HANDLE_VALUE; r_count = 0; return 0;
}
static Ds5Entry *r_find(const char *path) {
    if (!r_hash || !path || !*path) return NULL;
    unsigned k = r_fnv(path) & r_hmask;
    while (r_hash[k]) { Ds5Entry *e = &r_ent[r_hash[k] - 1]; if (r_eq(e->path, path)) return e; k = (k + 1) & r_hmask; }
    return NULL;
}
/* Whole member as bytes (caller frees with HeapFree); NULL if absent. */
static unsigned char *ds5_rpf_read(const char *path, unsigned *size) {
    Ds5Entry *e = r_find(path); if (!e) return NULL;
    unsigned char *b = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, e->size + 1); if (!b) return NULL;
    EnterCriticalSection(&r_cs); int ok = r_read(e->off, b, e->size); LeaveCriticalSection(&r_cs);
    if (!ok) { HeapFree(GetProcessHeap(), 0, b); return NULL; }
    b[e->size] = 0; if (size) *size = e->size; return b;
}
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
    Ds5Entry *e = r_find(path); if (!e) return NULL;
    Ds5Sample *s = (Ds5Sample *)InterlockedCompareExchangePointer((PVOID volatile *)&e->s, NULL, NULL);
    if (s) return s;
    unsigned n; unsigned char *b = ds5_rpf_read(path, &n); if (!b) return NULL;
    s = r_parse_wav(b, n);
    if (!s) { HeapFree(GetProcessHeap(), 0, b); return NULL; }
    if (InterlockedCompareExchangePointer((PVOID volatile *)&e->s, s, NULL) != NULL) {   /* another thread won */
        HeapFree(GetProcessHeap(), 0, b); HeapFree(GetProcessHeap(), 0, s); s = e->s;
    }
    return s;
}
/* Every archive path under a folder prefix, e.g. "vehicles/RIG_1/" (for bank role selection). */
static unsigned ds5_rpf_list(const char *prefix, const char **out, unsigned max) {
    size_t pl = strlen(prefix); unsigned k = 0;
    for (unsigned i = 0; i < r_count && k < max; i++) {
        const char *a = r_ent[i].path, *b = prefix; size_t j = 0;
        for (; j < pl; j++) { char x = a[j], y = b[j]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) break; }
        if (j == pl && !strchr(a + pl, '/')) out[k++] = a;
    }
    return k;
}
#endif
