/* vcthunder_glue.h - what Project Thunder CE needs from VCCore instead of a plugin folder (Claude, 2026-12-02).
 * Included by the patched ProjectThunderCE.cpp right after its seh.inc (native/vcthunder/thunder_patches.py).
 *
 *  - Files: the sounds and data of plugins/ProjectThunderCE (Audio, Thunder\Close, Thunder\Far, Data) are in
 *    update\pc\audio\Sfx\projectthunder.rpf, a plain RPF2 like controlleraudio.rpf (not in rpf.xml, so the game's
 *    audio engine never mounts it). The mod's own paths keep their shape with "PT:" as the folder:
 *    "PT:\Thunder\Close\crack1.mp3" -> member "Thunder/Close/crack1.mp3". Members are read once and kept, because
 *    BASS plays them from memory (BASS_StreamCreateFile with mem = TRUE needs the bytes for the stream's life);
 *    the whole set is 2.3 MB.
 *  - Settings: thunder_settings.h (built in, no .ini).
 *  - Log: VCCore.log, lines prefixed "thunder: ".
 *  - BASS: the BASS API comes from VCCore's own player, native/vcaudio (vca_proc), shared with VCMusic as the mod
 *    already supports when another mod has initialised BASS; bass.dll is not used (2026-12-02, step 3c). */
extern "C" void *vca_proc(const char *name);
#pragma once
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include "thunder_settings.h"
#include "../vccore/vc_image.h"   /* 2026-12-06: identity of GTAIV.exe at any base */

namespace vct {
static char plugins[MAX_PATH];                       /* VCCore's folder */
static char game[MAX_PATH];                          /* the game folder */
static char logPath[MAX_PATH];

static void LogV(const char *fmt, va_list ap) {
    if (!logPath[0]) return;
    char text[1024]; SYSTEMTIME t; GetLocalTime(&t);
    int n = snprintf(text, sizeof text, "[%02d:%02d:%02d] thunder: ", t.wHour, t.wMinute, t.wSecond);
    int m = vsnprintf(text + n, sizeof text - (size_t)n - 2, fmt, ap);
    n = m < 0 ? n : (n + m > (int)sizeof text - 3 ? (int)sizeof text - 3 : n + m);
    text[n++] = '\r'; text[n++] = '\n';
    HANDLE h = CreateFileA(logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, text, (DWORD)n, &w, NULL); CloseHandle(h);
}
static void Logf(const char *fmt, ...) { va_list a; va_start(a, fmt); LogV(fmt, a); va_end(a); }

static const char *Setting(const char *sec, const char *key) {
    for (const auto &s : VCT_SETTINGS)
        if (!_stricmp(s.sec, sec) && !_stricmp(s.key, key)) return s.val;
    return nullptr;
}

/* ---- projectthunder.rpf (RPF2, same layout as ds5rpf.h reads) ---- */
struct Entry { unsigned off, size; std::string path, low; };
static HANDLE file = INVALID_HANDLE_VALUE;
static std::vector<Entry> entries;
static std::map<std::string, std::vector<unsigned char>> cache;
static CRITICAL_SECTION cs; static bool csReady;

static std::string Lower(std::string s) {
    for (auto &c : s) { if (c >= 'A' && c <= 'Z') c = (char)(c + 32); if (c == '\\') c = '/'; }
    return s;
}
static std::string Member(const char *p) {           /* "PT:\a\b" or "a\b" -> "a/b" (lower case) */
    std::string s = p ? p : "";
    if (s.compare(0, 3, "PT:") == 0) s = s.substr(3);
    while (!s.empty() && (s[0] == '\\' || s[0] == '/')) s.erase(0, 1);
    return Lower(s);
}
static bool Rd(unsigned off, void *b, unsigned n) {
    OVERLAPPED ov; memset(&ov, 0, sizeof ov); ov.Offset = off; DWORD got = 0;
    return ReadFile(file, b, n, &got, &ov) && got == n;
}
static unsigned Open(const char *path) {
    if (!csReady) { InitializeCriticalSection(&cs); csReady = true; }
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    unsigned h[5];
    if (!Rd(0, h, sizeof h) || memcmp(h, "RPF2", 4) || h[4] != 0 || h[2] == 0 || h[2] > 100000 || h[1] > (64u << 20)) {
        CloseHandle(file); file = INVALID_HANDLE_VALUE; return 0;
    }
    unsigned n = h[2], toc = h[1];
    std::vector<unsigned char> t(toc);
    if (!Rd(2048, t.data(), toc) || n * 16u > toc) { CloseHandle(file); file = INVALID_HANDLE_VALUE; return 0; }
    const char *names = (const char *)t.data() + n * 16u; unsigned nlen = toc - n * 16u;
    std::vector<std::string> dpath(n); std::vector<bool> reach(n); reach[0] = true;
    for (unsigned i = 0; i < n; i++) {
        const unsigned *e = (const unsigned *)(t.data() + i * 16u);
        if (!(e[2] & 0x80000000u) || !reach[i]) continue;
        unsigned first = e[2] & 0x7FFFFFFFu, cnt = e[3];
        if (first > n || cnt > n - first) { entries.clear(); CloseHandle(file); file = INVALID_HANDLE_VALUE; return 0; }
        for (unsigned c = first; c < first + cnt; c++) {
            const unsigned *ce = (const unsigned *)(t.data() + c * 16u);
            if (ce[0] >= nlen) { entries.clear(); CloseHandle(file); file = INVALID_HANDLE_VALUE; return 0; }
            std::string p = dpath[i].empty() ? std::string(names + ce[0]) : dpath[i] + "/" + (names + ce[0]);
            if (ce[2] & 0x80000000u) { dpath[c] = p; reach[c] = true; }
            else entries.push_back({ ce[2] & 0xFFFFFF00u, ce[1], p, Lower(p) });
        }
    }
    return (unsigned)entries.size();
}
static const std::vector<unsigned char> *Read(const char *p) {
    std::string m = Member(p);
    EnterCriticalSection(&cs);
    auto it = cache.find(m);
    const std::vector<unsigned char> *r = it != cache.end() ? &it->second : nullptr;
    if (!r)
        for (const auto &e : entries)
            if (e.low == m) {
                std::vector<unsigned char> b(e.size);
                if (Rd(e.off, b.data(), e.size)) r = &(cache[m] = std::move(b));
                break;
            }
    LeaveCriticalSection(&cs);
    return r;
}
/* the names of the files directly in dir with extension ext, sorted as an NTFS folder lists them */
static std::vector<std::string> List(const char *dir, const char *ext) {
    std::string d = Member(dir) + "/", x = std::string(".") + Lower(ext);
    std::vector<std::string> out;
    for (const auto &e : entries)
        if (e.low.compare(0, d.size(), d) == 0 && e.low.find('/', d.size()) == std::string::npos &&
            e.low.size() > x.size() && e.low.compare(e.low.size() - x.size(), x.size(), x) == 0)
            out.push_back(e.path.substr(d.size()));
    std::sort(out.begin(), out.end(), [](const std::string &a, const std::string &b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    return out;
}
template <class Create> static DWORD Stream(Create create, const char *path, DWORD flags) {
    const std::vector<unsigned char> *d = Read(path);
    return d ? create(1, d->data(), 0, (uint64_t)d->size(), flags) : 0;
}

/* VCCore's folder, the log and the archive; false = stay off (logged) */
static bool Begin(HINSTANCE inst, char *dataDir, size_t dataCap) {
    DWORD n = GetModuleFileNameA(inst, plugins, MAX_PATH);
    char *s = (n && n < MAX_PATH) ? strrchr(plugins, '\\') : nullptr;
    if (!s) return false;
    *s = 0; snprintf(logPath, sizeof logPath, "%s\\VCCore.log", plugins);
    snprintf(game, sizeof game, "%s", plugins); if (char *g = strrchr(game, '\\')) *g = 0;
    /* 2026-12-06: Project Thunder finds its code by pattern at any base; only the identity check stays (vc_image.c) */
    if (!vc_img_ok()) { Logf("not GTAIV.exe 1.2.0.59 - Project Thunder off (%s)", vc_img_status()); return false; }
    const char *name = "ProjectThunderCE.asi";
    if (GetModuleHandleA(name)) { Logf("a separate %s is loaded - the built-in copy stays off", name); return false; }
    for (const char *dir : { (const char *)plugins, (const char *)game }) {
        char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\%s", dir, name);
        DWORD a = GetFileAttributesA(p);
        if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) { Logf("a separate %s is installed - the built-in copy stays off", p); return false; }
    }
    char rpf[MAX_PATH]; snprintf(rpf, sizeof rpf, "%s\\update\\pc\\audio\\Sfx\\projectthunder.rpf", game);
    unsigned files = Open(rpf);
    if (files) Logf("projectthunder.rpf: %u files", files);
    else Logf("projectthunder.rpf missing or unreadable (%s) - no thunder sounds or data", rpf);
    snprintf(dataDir, dataCap, "PT:");
    return true;
}
}  // namespace vct
