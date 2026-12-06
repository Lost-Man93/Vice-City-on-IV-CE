// Settings > Graphics rows (2026-12-05). Frame Generation: "an on off switch in the settings menu for frame generation
// that changes that value from 1 to 0 and 0 to 1 and then either stops or starts frame generation", and "make sure the
// setting is saved and survives restarting the game". Upscaling: the same kind of switch for [Upscaler] Enabled. That
// value is read once, before the device exists, so a change is saved and a restart notice is shown when this session
// started with the other value. Turning it back to the value this session started with needs no restart.
//
// Copied from VCCore's speaker-slider link (vcsh_loader/menusync.h), the menu link already used in this game: the same
// GTAIV.exe 1.2.0.59 (08759a55...) tables are checked before anything is touched; the preference is polled every 50 ms; a
// change made while the row's screen is open is the player's, and a change anywhere else (the game zeroing or loading its
// settings) is put back; the setting is written 0.4 s after the last change by rewriting its line through a temporary file
// and a rename, every other line kept.
//
// Both rows are on SCR_ADVANCED and SCR_TGRAPHICS (0xF8DA10 id 49, 0xF8DA78 id 62), after Graphics API. Frame Generation
// shows PREF_AUTOSAVE_SLOT_UNUSED (id 3, name table 0xF8DD60, prefs[3] at 0x1160C54). Upscaling shows
// PREF_NETWORK_GAME_PARAM_6 (id 42, name table 0xF8DE98, prefs[42] at 0x1160CF0). No instruction of GTAIV.exe addresses
// either preference: the game only zeroes, loads and saves them with the others.
//
// Frame Generation's value is fg in DLSS-IV.cfg beside GTAIV.exe. A change goes to the host at once (OP_FG_SWITCH). Where
// the host answers that it cannot run in this session, the presenter says it starts after a restart.
//
// Upscaling's value is [Upscaler] Enabled in plugins\VCRender.ini, the key companionStart reads. The row cannot load or
// unload dlssiv-client.dll in this session. It saves the line, and the presenter says a restart is required when the new
// value is not the one this process started with.
#include "vcr_client.h"
#include "fg_cfg.h"
#include "up_cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "../../../vccore/vc_image.h"

namespace vcr {

namespace {

#ifndef FGM_PREFS                // the game's preference array and current screen (menusync.h's MS_PREFS, MS_SCREEN)
#define FGM_PREFS   0x1160C48u
#define FGM_SCREEN  0x1160C40u
#endif
constexpr uint32_t kFgPref = 3;                  // PREF_AUTOSAVE_SLOT_UNUSED
constexpr uint32_t kUpPref = 42;                 // PREF_NETWORK_GAME_PARAM_6
constexpr int32_t kScrAdvanced = 49, kScrTGraphics = 62;
constexpr DWORD kNoticeMs = 6000;

bool readable(uintptr_t a, size_t n, bool write = false) {
  const DWORD ok = write ? (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)
                         : (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY);
  while (n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void*) a, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mbi.Protect & ok))
      return false;
    const uintptr_t end = (uintptr_t) mbi.BaseAddress + mbi.RegionSize;
    if (end - a >= n) return true;
    n -= end - a; a = end;
  }
  return true;
}
// Addresses below are GTAIV.exe's link-time ones; VC_VA() is where they are now (Windows relocates the exe), and the code
// contracts are compared with Windows' relocation fixups taken back out (vc_img_match), as in VCCore (2026-12-06).
bool bytesEq(uintptr_t a, const char* hex) { return vc_img_match(a, hex) != 0; }
bool entryOk(uintptr_t link, uint32_t id, const char* name) {
  const uintptr_t entry = VC_VA(link);   // e[1] is a live pointer (relocated by the loader)
  if (!readable(entry, 8)) return false;
  const uint32_t* e = (const uint32_t*) entry; const size_t n = strlen(name) + 1;
  return e[0] == id && readable(e[1], n) && !memcmp((const char*) (uintptr_t) e[1], name, n);
}
bool tablesOk() {
  return entryOk(0xF8DA10, kScrAdvanced, "SCR_ADVANCED") && entryOk(0xF8DA78, kScrTGraphics, "SCR_TGRAPHICS") &&
         bytesEq(0x8B5966, "B9 A5 00 00 00 BF 48 0C 16 01 F3 AB") &&                    // zero all prefs
         bytesEq(0x8B97DB, "B9 A5 00 00 00 8D 74 24 14 BF 48 0C 16 01 F3 A5") &&          // load all prefs
         bytesEq(0x8BB33F, "A1 40 0C 16 01 83 C4 04 8D 04 40 8B 04 C5 A0 33 9D 01") &&     // screens[current]
         readable(VC_VA(FGM_PREFS), 4, true) && readable(VC_VA(FGM_SCREEN), 4);
}
bool prefOk(uint32_t id, const char* name) {
  return entryOk(0xF8DD48 + id * 8, id, name) && readable(VC_VA(FGM_PREFS + 4 * id), 4, true);
}

bool readFile(const wchar_t* path, std::vector<char>& out) {
  out.clear();
  HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  const DWORD size = GetFileSize(h, nullptr); DWORD got = 0; bool ok = false;
  if (size != INVALID_FILE_SIZE && size < (1u << 20)) { out.resize(size); ok = !size || (ReadFile(h, out.data(), size, &got, nullptr) && got == size); }
  CloseHandle(h);
  if (!ok) out.clear();
  return ok;
}
// 1 on, 0 off. Absent file or line: off. The scan is fg_cfg.h, the same rule as the host's CfgAsksFg.
int readFg(const wchar_t* path) {
  std::vector<char> b;
  if (!readFile(path, b)) return 0;
  return fgCfgScan(b.data(), b.size());
}
// Every fg line becomes "fg=<on>" (fg_cfg.h). Through a temporary file and a rename, so a crash leaves the old file or
// the new one. The row calls this 0.4 s after the last change, which is what is read on the next launch.
bool saveFg(const wchar_t* path, int on) {
  std::vector<char> b; readFile(path, b);
  const std::string out = fgCfgRewrite(b.data(), b.size(), on);
  wchar_t tmp[MAX_PATH + 8]; swprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
  HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD w = 0;
  bool ok = WriteFile(h, out.data(), (DWORD) out.size(), &w, nullptr) && w == (DWORD) out.size() && FlushFileBuffers(h);
  CloseHandle(h);
  ok = ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  if (!ok) DeleteFileW(tmp);
  return ok;
}

// 1 on, 0 off. A missing file is on, matching companionStart's default of 1.
int readUp(const wchar_t* path) {
  std::vector<char> b;
  if (!path || !path[0] || !readFile(path, b)) return 1;
  return upCfgScan(b.data(), b.size());
}
bool saveUp(const wchar_t* path, int on) {
  if (!path || !path[0]) return false;
  std::vector<char> b; readFile(path, b);
  const std::string out = upCfgRewrite(b.data(), b.size(), on);
  wchar_t tmp[MAX_PATH + 8]; swprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
  HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD w = 0;
  bool ok = WriteFile(h, out.data(), (DWORD) out.size(), &w, nullptr) && w == (DWORD) out.size() && FlushFileBuffers(h);
  CloseHandle(h);
  ok = ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  if (!ok) DeleteFileW(tmp);
  return ok;
}

wchar_t g_cfg[MAX_PATH];
wchar_t g_ini[MAX_PATH];

DWORD WINAPI menuThread(void*) {
  if (!tablesOk()) { log("[menu] frame generation row: GTAIV.exe's menu tables are not the expected 1.2.0.59 ones; the row does nothing"); return 0; }
  bool fgOk = prefOk(kFgPref, "PREF_AUTOSAVE_SLOT_UNUSED");
  bool upOk = prefOk(kUpPref, "PREF_NETWORK_GAME_PARAM_6");
  if (!fgOk) log("[menu] frame generation row: PREF_AUTOSAVE_SLOT_UNUSED is not where 1.2.0.59 keeps it; that row does nothing");
  if (!upOk) log("[menu] upscaling row: PREF_NETWORK_GAME_PARAM_6 is not where 1.2.0.59 keeps it; that row does nothing");
  if (upOk && !g_ini[0]) { log("[menu] upscaling row: VCRender.ini path is not known; that row does nothing"); upOk = false; }
  if (!fgOk && !upOk) return 0;
  volatile int32_t* pref = (volatile int32_t*) VC_VA(FGM_PREFS + 4 * kFgPref);
  volatile int32_t* up = (volatile int32_t*) VC_VA(FGM_PREFS + 4 * kUpPref);
  volatile int32_t* scr = (volatile int32_t*) VC_VA(FGM_SCREEN);
  int last = 0, dirty = 0, restores = 0; DWORD at = 0;
  int upLast = 1, upBoot = 1, upDirty = 0, upRestores = 0; DWORD upAt = 0;
  if (fgOk) {
    last = readFg(g_cfg); *pref = last;
    log("[menu] Settings > Graphics > Frame Generation linked to fg in %ls (%s)", g_cfg, last ? "On" : "Off");
  }
  if (upOk) {
    upLast = upBoot = readUp(g_ini); *up = upLast;
    log("[menu] Settings > Graphics > Upscaling linked to [Upscaler] Enabled in %ls (%s). A change is saved and applies when the game is started again",
        g_ini, upLast ? "On" : "Off");
  }
  for (;;) {
    Sleep(50);
    const int s = *scr;
    if (fgOk) {
      const int cur = *pref;
      if (cur != last) {
        if ((s == kScrAdvanced || s == kScrTGraphics) && (cur == 0 || cur == 1)) {
          last = cur; dirty = 1; at = GetTickCount();
          const uint32_t st = fgSwitchSend(last != 0);
          log("[menu] Frame Generation %s: %s", last ? "On" : "Off",
              st == VCR_FG_SWITCH_LIVE ? (last ? "the renderer starts it" : "the renderer stops it")
              : st == VCR_FG_SWITCH_NEXT ? "it cannot run in this session; saved for the next launch"
              : "the renderer did not answer; saved for the next launch");
          if (st != VCR_FG_SWITCH_LIVE)
            presenterNotice(last ? L"Frame Generation is saved as On and starts after the game is restarted"
                                 : L"Frame Generation is saved as Off and stops after the game is restarted", kNoticeMs);
        } else {
          *pref = last;
          if (restores++ < 8) log("[menu] Frame Generation kept at %s (the game wrote %d on screen %d)", last ? "On" : "Off", cur, s);
        }
      }
      if (dirty && GetTickCount() - at >= 400) {
        dirty = 0;
        log("[menu] fg=%d %s in %ls", last, saveFg(g_cfg, last) ? "saved" : "NOT saved (the write failed)", g_cfg);
      }
    }
    if (upOk) {
      const int cur = *up;
      if (cur != upLast) {
        if ((s == kScrAdvanced || s == kScrTGraphics) && (cur == 0 || cur == 1)) {
          upLast = cur; upDirty = 1; upAt = GetTickCount();
          const bool restart = upLast != upBoot;
          log("[menu] Upscaling %s: %s", upLast ? "On" : "Off",
              restart ? "saved for the next launch; this session keeps the value it started with, so restart the game"
                      : "saved; this session already has that value");
          presenterNotice(restart ? (upLast ? L"Upscaling turns On after a restart." : L"Upscaling turns Off after a restart.")
                                  : (upLast ? L"Upscaling is saved as On." : L"Upscaling is saved as Off."), kNoticeMs);
        } else {
          *up = upLast;
          if (upRestores++ < 8) log("[menu] Upscaling kept at %s (the game wrote %d on screen %d)", upLast ? "On" : "Off", cur, s);
        }
      }
      if (upDirty && GetTickCount() - upAt >= 400) {
        upDirty = 0;
        log("[menu] [Upscaler] Enabled=%d %s in %ls", upLast, saveUp(g_ini, upLast) ? "saved" : "NOT saved (the write failed)", g_ini);
      }
    }
  }
  return 0;
}

}  // namespace

uint32_t fgSwitchSend(bool on) {
  uint32_t v = on ? 1u : 0u, st = 0, got = 0; HRESULT hr = E_FAIL;
  { Guard g; if (ready()) hr = call(OP_FG_SWITCH, &v, sizeof v, &st, sizeof st, &got); }
  return SUCCEEDED(hr) && got == sizeof st ? st : 0;
}

// Once, when the renderer takes the game's device (or a test asks): DLSS-IV.cfg is the one beside the process's .exe,
// and VCRender.ini is the one beside this plugin.
void fgMenuStart() {
  static LONG once; if (InterlockedExchange(&once, 1)) return;
  wchar_t exe[MAX_PATH] = L"";
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
  wchar_t* s = wcsrchr(exe, L'\\'); if (!s) return;
  *s = 0; swprintf(g_cfg, MAX_PATH, L"%ls\\DLSS-IV.cfg", exe);
  if (pluginDir()[0]) swprintf(g_ini, MAX_PATH, L"%ls\\VCRender.ini", pluginDir());
  if (HANDLE h = CreateThread(nullptr, 0, menuThread, nullptr, 0, nullptr)) CloseHandle(h);
}

}  // namespace vcr
