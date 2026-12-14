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
#include "../common/startup_log.h"
#include "../common/rpf2.h"
#include "../vccore/vc_image.h"   /* 2026-12-06: identity of GTAIV.exe at any base */

namespace vct {
static char plugins[MAX_PATH];                       /* VCCore's folder */
static char game[MAX_PATH];                          /* the game folder */
static char logPath[MAX_PATH];

static void LogV(const char *fmt, va_list ap) { if (logPath[0]) vc_log_v(logPath, "thunder: ", fmt, ap); }
static void Logf(const char *fmt, ...) { va_list a; va_start(a, fmt); LogV(fmt, a); va_end(a); }

static const char *Setting(const char *sec, const char *key) {
    for (const auto &s : VCT_SETTINGS)
        if (!_stricmp(s.sec, sec) && !_stricmp(s.key, key)) return s.val;
    return nullptr;
}

/* ---- projectthunder.rpf (common/rpf2.h) ---- */
static Rpf2 archive;
static std::map<const Rpf2File *, std::vector<unsigned char>> cache;
static CRITICAL_SECTION cs;

static const char *Member(const char *p) {           /* "PT:\a\b" or "a\b" -> "a\b"; rpf2 ignores case and slash direction */
    if (!p) return "";
    if (!strncmp(p, "PT:", 3)) p += 3;
    while (*p == '\\' || *p == '/') p++;
    return p;
}
static const std::vector<unsigned char> *Read(const char *p) {
    const Rpf2File *f = rpf2_find(&archive, Member(p));
    if (!f) return nullptr;
    EnterCriticalSection(&cs);
    auto it = cache.find(f);
    if (it == cache.end()) {
        std::vector<unsigned char> b(f->size);
        if (rpf2_read_at(&archive, f->off, b.data(), f->size)) it = cache.emplace(f, std::move(b)).first;
    }
    const std::vector<unsigned char> *r = it == cache.end() ? nullptr : &it->second;
    LeaveCriticalSection(&cs);
    return r;
}
/* the names of the files directly in dir with extension ext, sorted as an NTFS folder lists them */
static std::vector<std::string> List(const char *dir, const char *ext) {
    const std::string d = std::string(Member(dir)) + "/", x = std::string(".") + ext;
    std::vector<std::string> out;
    for (unsigned i = 0; i < archive.count; i++) {
        const char *path = archive.files[i].path; const size_t n = strlen(path);
        if (n > d.size() + x.size() && rpf2_same(path, d.c_str(), d.size()) && !strchr(path + d.size(), '/') && !_stricmp(path + n - x.size(), x.c_str()))
            out.push_back(path + d.size());
    }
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
    InitializeCriticalSection(&cs);
    unsigned files = rpf2_open(&archive, rpf);
    if (files) Logf("projectthunder.rpf: %u files", files);
    else Logf("projectthunder.rpf missing or unreadable (%s) - no thunder sounds or data", rpf);
    snprintf(dataDir, dataCap, "PT:");
    return true;
}
}  // namespace vct
