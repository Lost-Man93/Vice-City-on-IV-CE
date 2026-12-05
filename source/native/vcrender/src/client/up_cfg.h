// The [Upscaler] Enabled line of VCRender.ini, shared by the settings-menu row and its test.
// companionStart reads it once with GetPrivateProfileIntW("Upscaler", "Enabled", 1): the first Enabled key in that
// section wins, the match is case-insensitive, a line whose first character is ';' or '#' is a comment, and only a
// positive integer is on. A missing key or a missing section is on, which is that call's default. A negative value is
// off, which is GetPrivateProfileInt's own rule for a value below zero. A rewrite changes only Enabled lines inside
// [Upscaler], keeps every other line (including [VCRender] Enabled), and adds the key or the section when it is absent.
#pragma once
#include <cstring>
#include <string>

inline char upCfgLower(char c) { return (c >= 'A' && c <= 'Z') ? (char) (c - 'A' + 'a') : c; }
inline bool upCfgEq(const char* p, const char* end, const char* lit) {
  for (; *lit; ++lit, ++p) {
    if (p >= end || upCfgLower(*p) != upCfgLower(*lit)) return false;
  }
  return true;
}
inline bool upCfgSectionIs(const char* q, const char* end, const char* name) {
  if (q >= end || *q != '[') return false;
  ++q;
  const size_t n = std::strlen(name);
  if (!upCfgEq(q, end, name)) return false;
  q += n;
  return q < end && *q == ']';
}
// The value pointer is the first character after '='. A positive integer is on; zero, a sign of '-', or no digits is off.
inline int upCfgOn(const char* v, const char* e) {
  while (v < e && (*v == ' ' || *v == '\t')) ++v;
  bool neg = false;
  if (v < e && (*v == '+' || *v == '-')) { neg = *v == '-'; ++v; }
  if (!(v < e && *v >= '0' && *v <= '9')) return 0;
  int any = 0;
  while (v < e && *v >= '0' && *v <= '9') { if (*v != '0') any = 1; ++v; }
  return neg ? 0 : any;
}
inline bool upCfgKey(const char* q, const char* end, const char** value) {
  if (!upCfgEq(q, end, "enabled")) return false;
  q += 7;
  if (q < end && upCfgLower(*q) != '=' && *q != ' ' && *q != '\t') return false;
  while (q < end && (*q == ' ' || *q == '\t')) ++q;
  if (q >= end || *q != '=') return false;
  ++q;
  while (q < end && (*q == ' ' || *q == '\t')) ++q;
  *value = q;
  return true;
}
// 1 on, 0 off. An empty buffer is on: companionStart's default when the file or the key is missing.
inline int upCfgScan(const char* data, size_t n) {
  if (!data || !n) return 1;
  const char* p = data;
  const char* end = data + n;
  bool inUp = false, found = false;
  int on = 1;
  while (p < end) {
    const char* nl = (const char*) std::memchr(p, '\n', (size_t) (end - p));
    const char* lineEnd = nl ? nl : end;
    const char* content = lineEnd;
    if (content > p && content[-1] == '\r') --content;
    const char* q = p;
    while (q < content && (*q == ' ' || *q == '\t')) ++q;
    if (q < content && (*q == ';' || *q == '#')) {
    } else if (q < content && *q == '[') inUp = upCfgSectionIs(q, content, "Upscaler");
    else if (inUp && !found) {
      const char* v = nullptr;
      if (upCfgKey(q, content, &v)) { on = upCfgOn(v, content); found = true; }
    }
    p = nl ? nl + 1 : end;
  }
  return on;
}
inline std::string upCfgRewrite(const char* data, size_t n, int on) {
  if (!data) { data = ""; n = 0; }
  const char* end = data + n;
  const char* eol = (!n || std::memchr(data, '\r', n)) ? "\r\n" : "\n";
  std::string out;
  out.reserve(n + 32);
  bool inUp = false, done = false, seen = false;
  const char* p = data;
  auto insert = [&]() {
    out += on ? "Enabled=1" : "Enabled=0";
    out += eol;
    done = true;
  };
  while (p < end) {
    const char* nl = (const char*) std::memchr(p, '\n', (size_t) (end - p));
    const char* lineEnd = nl ? nl : end;
    const char* content = lineEnd;
    if (content > p && content[-1] == '\r') --content;
    const char* q = p;
    while (q < content && (*q == ' ' || *q == '\t')) ++q;
    const bool comment = q < content && (*q == ';' || *q == '#');
    if (!comment && q < content && *q == '[') {
      if (inUp && !done) insert();
      inUp = upCfgSectionIs(q, content, "Upscaler");
      seen = seen || inUp;
    } else if (inUp && !comment) {
      const char* v = nullptr;
      if (upCfgKey(q, content, &v)) {
        out.append(p, (size_t) (q - p));
        out += on ? "Enabled=1" : "Enabled=0";
        if (content < lineEnd && *content == '\r') out += '\r';
        if (nl) out += '\n';
        done = true;
        p = nl ? nl + 1 : end;
        continue;
      }
    }
    out.append(p, (size_t) (lineEnd - p));
    if (nl) out += '\n';
    p = nl ? nl + 1 : end;
  }
  if (!done) {
    if (!out.empty() && out.back() != '\n') out += eol;
    if (!seen) { out += "[Upscaler]"; out += eol; }
    insert();
  }
  return out;
}
