#!/usr/bin/env python3
"""The changes VCCore makes to Project Thunder CE's published source (Claude, 2026-12-02).

dependencies/projectthundercE-1.7/source/ProjectThunderCE.cpp stays byte-identical to upstream; tools/build_native.py
writes the patched copy into its build folder with apply(). Every replacement must match exactly once, so a different
upstream file stops the build instead of compiling something unchecked.

Why each change: native/vcthunder/README.md. In short - files come from projectthunder.rpf, settings are built in
(thunder_settings.h), the log is VCCore.log, the BASS API comes from VCCore's own player (native/vcaudio), and
the entry point is a VCCore module.
"""
import sys

PATCHES = [
    ("glue",
     '#include "seh.inc"\n',
     '#include "seh.inc"\n#include "vcthunder_glue.h"\n'),
    ("version in the log",
     '#define PTCE_VERSION "1.7"',
     '#define PTCE_VERSION "1.7 source, built into VCCore with the 1.9 settings"'),
    ("log to VCCore.log (Win32 file calls: some lines are written while the loader lock is held)",
     '''    if (!g_logPath[0]) return;
    FILE* f = fopen(g_logPath, "a");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fprintf(f, "\\n"); fclose(f);
''',
     '''    va_list ap; va_start(ap, fmt); vct::LogV(fmt, ap); va_end(ap);
'''),
    ("float settings built in",
     '''    char b[64], d[64]; snprintf(d, sizeof d, "%g", def);
    GetPrivateProfileStringA(sec, key, d, b, sizeof b, g_iniPath);
    return (float)atof(b);''',
     '''    const char* v = vct::Setting(sec, key);
    return v ? (float)atof(v) : def;'''),
    ("int settings built in",
     '''    return (int)GetPrivateProfileIntA(sec, key, def, g_iniPath);''',
     '''    const char* v = vct::Setting(sec, key);
    return v ? (int)strtol(v, nullptr, 10) : def;'''),
    ("colour setting built in",
     '''char b[64]; GetPrivateProfileStringA("LightningBolt", "ColorRGB", "0.766,0.9,1.0", b, sizeof b, g_iniPath);''',
     '''char b[64]; { const char* v = vct::Setting("LightningBolt", "ColorRGB"); snprintf(b, sizeof b, "%s", v ? v : "0.766,0.9,1.0"); }'''),
    ("BASS API from VCCore's own player (native/vcaudio) instead of bass.dll",
     '''    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\\\bass.dll", g_dataDir);
    B.dll = LoadLibraryExA(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!B.dll) { Log("bass.dll not found at %s (error %lu) -- no thunder sound", p, GetLastError()); return; }
#define GP(field, name) B.field = (decltype(B.field))GetProcAddress(B.dll, name)''',
     '''    B.dll = nullptr;
#define GP(field, name) B.field = (decltype(B.field))vca_proc(name)'''),
    ("thunder and dog sounds listed from projectthunder.rpf",
     '''            char q[MAX_PATH]; snprintf(q, sizeof q, "%s\\\\%s\\\\*.%s", g_dataDir, sub, e);
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(q, &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do { char f[MAX_PATH]; snprintf(f, sizeof f, "%s\\\\%s\\\\%s", g_dataDir, sub, fd.cFileName); out.push_back(f); }
            while (FindNextFileA(h, &fd));
            FindClose(h);''',
     '''            for (const std::string& name : vct::List(sub, e))
            { char f[MAX_PATH]; snprintf(f, sizeof f, "%s\\\\%s\\\\%s", g_dataDir, sub, name.c_str()); out.push_back(f); }'''),
    ("thunder streams from memory",
     '''    DWORD h = B.Create(0, f.c_str(), 0, 0, 0);''',
     '''    DWORD h = vct::Stream(B.Create, f.c_str(), 0);'''),
    ("UI sounds from memory",
     '''    DWORD h = B.Create(0, p, 0, 0, 0); if (!h) return;''',
     '''    DWORD h = vct::Stream(B.Create, p, 0); if (!h) return;'''),
    ("world sounds from memory",
     '''    DWORD h = B.Create(0, p, 0, 0, loop ? BASS_SAMPLE_LOOP : 0);''',
     '''    DWORD h = vct::Stream(B.Create, p, loop ? BASS_SAMPLE_LOOP : 0);'''),
    ("data files from projectthunder.rpf",
     '''    std::string r; FILE* f = fopen(path, "rb"); if (!f) return r;
    char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0) r.append(buf, n); fclose(f); return r;''',
     '''    const std::vector<unsigned char>* d = vct::Read(path);
    return d ? std::string((const char*)d->data(), d->size()) : std::string();'''),
    ("entry point: a VCCore module (paths, archive, separate-plugin guard; VCCore.log is not deleted)",
     '''BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_selfInst = h;
        DisableThreadLibraryCalls(h);
        char p[MAX_PATH] = { 0 };
        GetModuleFileNameA(h, p, MAX_PATH);
        char* dot = strrchr(p, '.'); if (dot) *dot = 0;
        snprintf(g_logPath, MAX_PATH, "%s.log", p);
        snprintf(g_iniPath, MAX_PATH, "%s.ini", p);
        char* sl = strrchr(p, '\\\\');
        if (sl) { *sl = 0; snprintf(g_dataDir, MAX_PATH, "%s\\\\ProjectThunderCE", p); }
        DeleteFileA(g_logPath);
''',
     '''extern "C" BOOL WINAPI vcthunder_DllMain(HINSTANCE h, DWORD reason, LPVOID)
{
    static bool started = false;
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_selfInst = h;
        snprintf(g_logPath, MAX_PATH, "VCCore.log");   /* non-empty: Log() goes to vct::LogV */
        if (!vct::Begin(h, g_dataDir, MAX_PATH)) return TRUE;
        started = true;
'''),
    ("detach only after a start",
     '''    else if (reason == DLL_PROCESS_DETACH)
    {''',
     '''    else if (reason == DLL_PROCESS_DETACH && started)
    {'''),
]


def apply(text):
    for why, old, new in PATCHES:
        if text.count(old) != 1:
            raise ValueError(f"ProjectThunderCE.cpp: '{why}' matches {text.count(old)} times, expected 1")
        text = text.replace(old, new)
    return text


if __name__ == "__main__":
    src, dst = sys.argv[1:3]
    open(dst, "w", newline="\n").write(apply(open(src, newline="").read()))
    print(f"{len(PATCHES)} changes applied")
