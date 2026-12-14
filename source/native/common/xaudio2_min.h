/* xaudio2_min.h - the few XAudio2 calls VCCore makes, by vtable slot, because MinGW's headers have no XAudio2. Used by
 * vcaudio.c (music and thunder), ds5extra.h (heartbeat on the TV) and ds5dev.h (the pad's USB audio device). */
#ifndef VC_XAUDIO2_MIN_H
#define VC_XAUDIO2_MIN_H
#include <windows.h>
#include <mmsystem.h>
#include <string.h>

/* method `slot` of a COM object, as function type T */
#define VC_COM(o, slot, T) ((T)((*(void ***)(o))[slot]))

typedef struct {
    UINT32 Flags, AudioBytes; const BYTE *pAudioData;
    UINT32 PlayBegin, PlayLength, LoopBegin, LoopLength, LoopCount; void *pContext;
} VcXaBuffer;
typedef struct { void *pCurrentBufferContext; UINT32 BuffersQueued; UINT64 SamplesPlayed; } VcXaState;
enum { VC_XA_END_OF_STREAM = 0x40, VC_XA_GAME_EFFECTS = 6 };

static void vc_com_release(void *o) { if (o) VC_COM(o, 2, ULONG (__stdcall *)(void *))(o); }
/* A new engine (System32's XAudio2 2.9, else 2.8), or NULL. */
static void *vc_xa_engine(void) {
    HMODULE m = LoadLibraryExW(L"xaudio2_9.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) m = LoadLibraryExW(L"xaudio2_8.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef HRESULT (__stdcall *Create)(void **, UINT32, UINT32);
    Create create = m ? (Create)(void *)GetProcAddress(m, "XAudio2Create") : NULL;
    void *x = NULL;
    return create && SUCCEEDED(create(&x, 0, 1)) ? x : NULL;
}
/* A started source voice playing format f on a mastering voice (channels and rate 0: the device's own; device NULL: the
 * default one). Releasing the engine releases both voices. */
static HRESULT vc_xa_voice(void *x, UINT32 channels, UINT32 rate, LPCWSTR device, const WAVEFORMATEX *f, void **voice) {
    void *master = NULL; *voice = NULL;
    HRESULT hr = VC_COM(x, 7, HRESULT (__stdcall *)(void *, void **, UINT32, UINT32, UINT32, LPCWSTR, const void *, int))
                       (x, &master, channels, rate, 0, device, NULL, VC_XA_GAME_EFFECTS);
    if (SUCCEEDED(hr))
        hr = VC_COM(x, 5, HRESULT (__stdcall *)(void *, void **, const WAVEFORMATEX *, UINT32, float, void *, const void *, const void *))
                   (x, voice, f, 0, 2.0f, NULL, NULL, NULL);
    if (SUCCEEDED(hr)) VC_COM(*voice, 19, HRESULT (__stdcall *)(void *, UINT32, UINT32))(*voice, 0, 0);
    return hr;
}
static unsigned vc_xa_queued(void *voice) {
    VcXaState s; memset(&s, 0, sizeof s);
    VC_COM(voice, 25, void (__stdcall *)(void *, VcXaState *, UINT32))(voice, &s, 0);
    return s.BuffersQueued;
}
static void vc_xa_submit(void *voice, const void *data, UINT32 bytes, UINT32 flags) {
    VcXaBuffer b; memset(&b, 0, sizeof b); b.Flags = flags; b.AudioBytes = bytes; b.pAudioData = (const BYTE *)data;
    VC_COM(voice, 21, HRESULT (__stdcall *)(void *, const VcXaBuffer *, const void *))(voice, &b, NULL);
}
#endif
