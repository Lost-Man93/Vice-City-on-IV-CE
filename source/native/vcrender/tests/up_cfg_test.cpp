// The settings-menu row saves [Upscaler] Enabled in VCRender.ini and reads it the way companionStart does (up_cfg.h).
// Host process, no game. When the live plugins/VCRender.ini is on this machine, the rewrite is also checked against it.
#include "../src/client/up_cfg.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

static int failures;

static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

static void Round(const char* in, int on, const char* expect, const char* what) {
  const std::string out = upCfgRewrite(in, std::strlen(in), on);
  Check(out == expect, what);
  if (out != expect) std::printf("  got [%s]\n  want [%s]\n", out.c_str(), expect);
  Check(upCfgScan(out.data(), out.size()) == (on ? 1 : 0), what);
}

static const char* kLive =
    "/home/Lost_Man93/Games/gta-vice-city/drive_c/Program Files/Rockstar Games/Grand Theft Auto IV/plugins/VCRender.ini";

int main(int argc, char** argv) {
  if (argc == 3 && std::strcmp(argv[1], "--rewrite") == 0) {
    std::ifstream in(kLive, std::ios::binary);
    if (!in) return 2;
    std::string live((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const int on = argv[2][0] == '1';
    const std::string out = upCfgRewrite(live.data(), live.size(), on);
    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
  }
  Check(upCfgScan("", 0) == 1, "a missing file is on, which is companionStart's default");
  Check(upCfgScan("[Upscaler]\r\nEnabled=0\r\n", 24) == 0, "Enabled=0 is off");
  Check(upCfgScan("[Upscaler]\nEnabled=1\n", 22) == 1, "Enabled=1 is on");
  Check(upCfgScan("[Upscaler]\nEnabled = 2\n", 24) == 1, "any positive integer is on, spaces around = allowed");
  Check(upCfgScan("[upscaler]\nenabled=0\n", 22) == 0, "the section and the key are case-insensitive");
  Check(upCfgScan("[Upscaler]\nEnabled=-3\n", 23) == 0, "a negative value is off, as GetPrivateProfileInt defines it");
  Check(upCfgScan("[Upscaler]\nEnabled=\n", 21) == 0, "an empty value is off");
  Check(upCfgScan("[Upscaler]\nEnabled=0 ; kept\n", 29) == 0, "a trailing comment leaves the value");
  Check(upCfgScan("[Upscaler]\n; Enabled=0\n# Enabled=0\nEnabled=1\n", 46) == 1, "comment lines are not the key");
  Check(upCfgScan("[VCRender]\nEnabled=0\n[Upscaler]\nEnabled=1\n", 42) == 1, "[VCRender] Enabled is a different section");
  Check(upCfgScan("[Upscaler]\nEnabled=0\nEnabled=1\n", 32) == 0, "the first Enabled line in the section stands");
  Check(upCfgScan("[Streaming]\nEnabled=0\n", 24) == 1, "another section's Enabled is not this key, so the default stays on");
  Check(upCfgScan("[Upscaler]\nEnabledExtra=0\n", 28) == 1, "a longer key is not Enabled");

  const char* two =
      "[VCRender]\r\nEnabled=1\r\nFullscreenMode=0\r\n\r\n[Upscaler]\r\n; 1 = on, 0 = off\r\nEnabled=1\r\n";
  const char* twoOff =
      "[VCRender]\r\nEnabled=1\r\nFullscreenMode=0\r\n\r\n[Upscaler]\r\n; 1 = on, 0 = off\r\nEnabled=0\r\n";
  Round(two, 0, twoOff, "off rewrites only [Upscaler] Enabled and keeps [VCRender] Enabled");
  Round(twoOff, 1, two, "on puts [Upscaler] Enabled back");
  Check(std::string(two).substr(0, std::string(two).find("[Upscaler]")) ==
            upCfgRewrite(two, std::strlen(two), 0).substr(0, std::string(two).find("[Upscaler]")),
        "the bytes before [Upscaler] are unchanged");

  Round("[VCRender]\nEnabled=1\n", 0, "[VCRender]\nEnabled=1\n[Upscaler]\nEnabled=0\n",
        "a file with no [Upscaler] section gains one at the end");
  Round("[Upscaler]\r\n; note\r\n[Streaming]\r\nEnabled=1\r\n", 0,
        "[Upscaler]\r\n; note\r\nEnabled=0\r\n[Streaming]\r\nEnabled=1\r\n",
        "a missing key is added at the end of [Upscaler], and the next section's Enabled stays");
  Round("", 0, "[Upscaler]\r\nEnabled=0\r\n", "an empty file gains the section and the key");
  Round("[Upscaler]\n  Enabled = 1\n", 0, "[Upscaler]\n  Enabled=0\n", "indentation in front of the key is kept");

  const std::string off = upCfgRewrite(two, std::strlen(two), 0);
  const std::string back = upCfgRewrite(off.data(), off.size(), 1);
  Check(back == two && upCfgScan(back.data(), back.size()) == 1, "off then on returns the same two-section file");

  std::ifstream in(kLive, std::ios::binary);
  if (!in) {
    std::printf("SKIP live VCRender.ini is not on this machine\n");
  } else {
    std::string live((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const size_t at = live.find("[Upscaler]");
    Check(at != std::string::npos && upCfgScan(live.data(), live.size()) == 1, "the live file's upscaler is on");
    const std::string rewritten = upCfgRewrite(live.data(), live.size(), 0);
    Check(at != std::string::npos && rewritten.size() >= at && live.compare(0, at, rewritten, 0, at) == 0,
          "rewriting the live file to off leaves every byte before [Upscaler]");
    Check(upCfgScan(rewritten.data(), rewritten.size()) == 0, "the rewritten live file is off");
    const std::string restored = upCfgRewrite(rewritten.data(), rewritten.size(), 1);
    Check(restored == live, "rewriting the live file off and back on restores it");
  }

  std::printf("SUMMARY %s (%d failed)\n", failures ? "FAIL" : "PASS", failures);
  return failures ? 1 : 0;
}
