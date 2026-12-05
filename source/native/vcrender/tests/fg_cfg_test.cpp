// The settings-menu row saves fg in DLSS-IV.cfg and reads it back the way the host does (fg_cfg.h). Host process, no game.
#include "../src/client/fg_cfg.h"
#include <cstdio>
#include <cstring>
#include <string>

static int failures;

static void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

static void Round(const char* in, int on, const char* expect, const char* what) {
  const std::string out = fgCfgRewrite(in, std::strlen(in), on);
  Check(out == expect, what);
  if (out != expect) std::printf("  got [%s]\n  want [%s]\n", out.c_str(), expect);
  Check(fgCfgScan(out.data(), out.size()) == (on ? 1 : 0), what);
}

int main() {
  Check(fgCfgScan("", 0) == 0, "empty file is off");
  Check(fgCfgScan("fg=1\r\n", 5) == 1, "fg=1 is on");
  Check(fgCfgScan("fg=0\r\n", 5) == 0, "fg=0 is off");
  Check(fgCfgScan("fg = 1\n", 7) == 1, "spaces around = are on");
  Check(fgCfgScan("FG=1\n", 5) == 1, "the key is case-insensitive, as the host reads it");
  Check(fgCfgScan("fg=1 # kept by the reader\n", 24) == 1, "a trailing comment leaves the value on");
  Check(fgCfgScan("# fg=1\n; fg=1\n// fg=1\nfg=0\n", 28) == 0, "comment lines are not the key");
  Check(fgCfgScan("fg_min_fps=30\r\nfg=0\r\n", 20) == 0, "fg_min_fps is a different key");
  Check(fgCfgScan("fg=1\r\nfg=0\r\n", 12) == 0, "the last fg line stands");
  Check(fgCfgScan("fg=1x\n", 6) == 0, "a value that is not 1 is off");
  Check(fgCfgScan("fg=\n", 4) == 0, "an empty value is off");

  Round("fg=1\r\n", 0, "fg=0\r\n", "on to off keeps the line ending");
  Round("fg=0\n", 1, "fg=1\n", "off to on keeps a bare line feed");
  Round("  fg = 0\r\n", 1, "  fg=1\r\n", "indentation in front of the key is kept");
  Round("upscale=fsr3\r\nfg_min_fps=30\r\nfg=1\r\n", 0, "upscale=fsr3\r\nfg_min_fps=30\r\nfg=0\r\n",
        "every other line, including fg_min_fps, is kept");
  Round("upscale=fsr3\r\n", 1, "upscale=fsr3\r\nfg=1\r\n", "a missing fg line is added at the end");
  Round("", 1, "fg=1\r\n", "an empty file gains one fg line");
  Round("fg=1", 0, "fg=0", "a file with no newline stays one line");
  Round("fg=1\r\n# note\r\nfg = 0\r\n", 1, "fg=1\r\n# note\r\nfg=1\r\n", "every fg line is rewritten, so the last one agrees");
  Round("no newline", 0, "no newline\r\nfg=0\r\n", "a file with no trailing newline gets a line ending before the new key");

  const char* line = "fg=1\r\n";
  const std::string twice = fgCfgRewrite(line, std::strlen(line), 0);
  const std::string back = fgCfgRewrite(twice.data(), twice.size(), 1);
  Check(back == line && fgCfgScan(back.data(), back.size()) == 1, "off then on returns the same line");

  std::printf("SUMMARY %s (%d failed)\n", failures ? "FAIL" : "PASS", failures);
  return failures ? 1 : 0;
}
