/* rpf2.h - the one reader of the mod's own audio archives in update\pc\audio\Sfx (C and C++):
 *   controlleraudio.rpf (vcsh_loader/ds5rpf.h), vcmusic.rpf (vcaudio/vcaudio.c), projectthunder.rpf (vcthunder).
 * They are plain, unencrypted GTA IV RPF2 files that rpf.xml does not list, so the game never mounts them.
 *   header (20 bytes): "RPF2", toc_size, entry_count, reserved, encryption (must be 0)
 *   TOC at 2048: entry_count x 16 bytes, then the name table; entry 0 is the root directory
 *     directory: name_offset, flags, 0x80000000 | first_child, child_count
 *     file:      name_offset, size, offset | resource_byte (offset is 256-aligned), uncompressed size
 * Paths use '/', and are compared without case and with '\' equal to '/'. After rpf2_open the index is read-only and
 * every read carries its own offset, so any thread may read. */
#ifndef VC_RPF2_H
#define VC_RPF2_H
#include <windows.h>
#include <string.h>

typedef struct { unsigned off, size; char *path; } Rpf2File;
typedef struct {
    HANDLE file;
    Rpf2File *files; unsigned count;
    unsigned *hash, mask;                  /* open addressing: index + 1, 0 = empty */
} Rpf2;

static void *rpf2_alloc(size_t n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n); }
static void rpf2_free(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
static unsigned char rpf2_fold(char c) { return (unsigned char)(c >= 'A' && c <= 'Z' ? c + 32 : c == '\\' ? '/' : c); }
static unsigned rpf2_key(const char *s) {
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ rpf2_fold(*s)) * 16777619u;
    return h;
}
/* 1 when the first n characters of a and b are the same path text (both must be that long) */
static int rpf2_same(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++) if (rpf2_fold(*a) != rpf2_fold(*b) || !*a) return 0;
    return 1;
}
static int rpf2_read_at(const Rpf2 *r, unsigned off, void *buf, unsigned n) {
    OVERLAPPED ov; DWORD got = 0;
    memset(&ov, 0, sizeof ov); ov.Offset = off;
    return ReadFile(r->file, buf, n, &got, &ov) && got == n;
}
static char *rpf2_join(const char *dir, const char *name) {
    size_t a = strlen(dir), b = strlen(name);
    char *p = (char *)rpf2_alloc(a + b + 2);
    if (!p) return NULL;
    if (a) { memcpy(p, dir, a); p[a++] = '/'; }
    memcpy(p + a, name, b);
    return p;
}
static void rpf2_close(Rpf2 *r) {
    for (unsigned i = 0; i < r->count; i++) rpf2_free(r->files[i].path);
    rpf2_free(r->files); rpf2_free(r->hash);
    if (r->file && r->file != INVALID_HANDLE_VALUE) CloseHandle(r->file);
    memset(r, 0, sizeof *r); r->file = INVALID_HANDLE_VALUE;
}
/* Directories come before their children, so one pass over the entries reaches every path. */
static int rpf2_index(Rpf2 *r, const unsigned char *toc, unsigned size, unsigned n, char **dir) {
    const char *names = (const char *)toc + n * 16u; unsigned nlen = size - n * 16u;
    if (!nlen || names[nlen - 1]) return 0;
    for (unsigned i = 0; i < n; i++) {
        const unsigned *e = (const unsigned *)(toc + i * 16u);
        const char *parent = i ? dir[i] : "";
        if (!(e[2] & 0x80000000u) || !parent) continue;          /* a file, or an unreachable directory */
        unsigned first = e[2] & 0x7FFFFFFFu, cnt = e[3];
        if (first > n || cnt > n - first) return 0;
        for (unsigned c = first; c < first + cnt; c++) {
            const unsigned *ce = (const unsigned *)(toc + c * 16u);
            if (!c || ce[0] >= nlen) return 0;
            char *path = rpf2_join(parent, names + ce[0]);
            if (!path) return 0;
            if (ce[2] & 0x80000000u) { rpf2_free(dir[c]); dir[c] = path; }
            else if (r->count < n) {
                Rpf2File *f = &r->files[r->count++];
                f->off = ce[2] & 0xFFFFFF00u; f->size = ce[1]; f->path = path;
            } else { rpf2_free(path); return 0; }
        }
    }
    for (r->mask = 1; r->mask < r->count * 2; r->mask <<= 1) {}
    r->hash = (unsigned *)rpf2_alloc(r->mask * sizeof *r->hash); r->mask--;
    if (!r->hash) return 0;
    for (unsigned i = 0; i < r->count; i++) {
        unsigned k = rpf2_key(r->files[i].path) & r->mask;
        while (r->hash[k]) k = (k + 1) & r->mask;
        r->hash[k] = i + 1;
    }
    return 1;
}
/* The number of files, or 0 with everything released when the archive is missing or malformed. */
static unsigned rpf2_open(Rpf2 *r, const char *path) {
    unsigned h[5], n = 0; unsigned char *toc = NULL; char **dir = NULL; int ok = 0;
    memset(r, 0, sizeof *r);
    r->file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (r->file == INVALID_HANDLE_VALUE) return 0;
    if (rpf2_read_at(r, 0, h, sizeof h) && !memcmp(h, "RPF2", 4) && !h[4] && h[2] && h[2] <= 100000 &&
        h[1] <= (64u << 20) && h[2] * 16u <= h[1]) {
        n = h[2];
        toc = (unsigned char *)rpf2_alloc(h[1]); dir = (char **)rpf2_alloc(n * sizeof *dir);
        r->files = (Rpf2File *)rpf2_alloc(n * sizeof *r->files);
        ok = toc && dir && r->files && rpf2_read_at(r, 2048, toc, h[1]) && rpf2_index(r, toc, h[1], n, dir);
    }
    if (dir) for (unsigned i = 0; i < n; i++) rpf2_free(dir[i]);
    rpf2_free(dir); rpf2_free(toc);
    if (!ok) rpf2_close(r);
    return r->count;
}
static const Rpf2File *rpf2_find(const Rpf2 *r, const char *path) {
    if (!r->hash || !path || !*path) return NULL;
    size_t n = strlen(path) + 1;
    for (unsigned k = rpf2_key(path) & r->mask; r->hash[k]; k = (k + 1) & r->mask) {
        const Rpf2File *f = &r->files[r->hash[k] - 1];
        if (strlen(f->path) + 1 == n && rpf2_same(f->path, path, n - 1)) return f;
    }
    return NULL;
}
/* A whole member with a NUL after it; release it with rpf2_free (HeapFree on the process heap). */
static unsigned char *rpf2_load(const Rpf2 *r, const Rpf2File *f, unsigned *size) {
    unsigned char *b = f ? (unsigned char *)HeapAlloc(GetProcessHeap(), 0, (size_t)f->size + 1) : NULL;
    if (!b) return NULL;
    if (!rpf2_read_at(r, f->off, b, f->size)) { rpf2_free(b); return NULL; }
    b[f->size] = 0; if (size) *size = f->size;
    return b;
}
#endif
