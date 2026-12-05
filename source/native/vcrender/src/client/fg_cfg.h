// The fg line of DLSS-IV.cfg, shared by the settings-menu row and its test.
// The host's CfgAsksFg is the rule: the last non-comment line whose key is fg (not fg_min_fps or any longer key) wins,
// spaces are allowed around '=', and only a value of 1 is on. A rewrite keeps every other line, its own line ending, and
// the indentation in front of fg. Without an fg line, one is added at the end.
#pragma once
#include <cstring>
#include <string>

inline bool fgCfgKeyIsFg(const char* p) {
  const char a = p[0], b = p[1];
  const bool f = a == 'f' || a == 'F', g = b == 'g' || b == 'G';
  return f && g;
}
inline bool fgCfgIsLine(const char* p, const char* end, const char** value) {
  while (p < end && (*p == ' ' || *p == '\t')) ++p;
  if (end - p < 2 || !fgCfgKeyIsFg(p)) return false;
  p += 2;
  while (p < end && (*p == ' ' || *p == '\t')) ++p;
  if (p >= end || *p != '=') return false;
  ++p;
  while (p < end && (*p == ' ' || *p == '\t')) ++p;
  *value = p;
  return true;
}
inline bool fgCfgValueOn(const char* v, const char* e) {
  if (!(v < e && *v == '1')) return false;
  if (v + 1 == e) return true;
  const char n = v[1];
  return n == ' ' || n == '\t' || n == '\r' || n == '#' || n == ';';
}
// 1 on, 0 off. An empty buffer is off, which is also what a missing file means.
inline int fgCfgScan(const char* data, size_t n) {
  int on = 0;
  const char* p = data;
  const char* end = data + n;
  while (p < end) {
    const char* nl = (const char*) memchr(p, '\n', (size_t) (end - p));
    const char* e = nl ? nl : end;
    const char* v = nullptr;
    if (fgCfgIsLine(p, e, &v)) on = fgCfgValueOn(v, e) ? 1 : 0;
    p = nl ? nl + 1 : end;
  }
  return on;
}
inline std::string fgCfgRewrite(const char* data, size_t n, int on) {
  std::string out;
  out.reserve(n + 16);
  bool done = false;
  const char* p = data;
  const char* end = data + n;
  while (p < end) {
    const char* nl = (const char*) memchr(p, '\n', (size_t) (end - p));
    const char* e = nl ? nl : end;
    const char* v = nullptr;
    if (fgCfgIsLine(p, e, &v)) {
      const char* q = p;
      while (q < e && (*q == ' ' || *q == '\t')) ++q;
      out.append(p, q);
      out += on ? "fg=1" : "fg=0";
      if (e > p && e[-1] == '\r') out += '\r';
      if (nl) out += '\n';
      done = true;
    } else {
      out.append(p, nl ? (size_t) (nl + 1 - p) : (size_t) (end - p));
    }
    p = nl ? nl + 1 : end;
  }
  if (!done) {
    if (!out.empty() && out.back() != '\n') out += "\r\n";
    out += on ? "fg=1\r\n" : "fg=0\r\n";
  }
  return out;
}
