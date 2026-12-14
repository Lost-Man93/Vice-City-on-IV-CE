/* vc_profile.h - VCCore.ini as it was when VCCore loaded: read once, shared by every module, read-only afterwards. */
#ifndef VC_PROFILE_H
#define VC_PROFILE_H
int vc_profile_load(const char *path);       /* the first call reads: 1 loaded, 0 absent, -1 unreadable or over 1 MiB */
int vc_profile_int(const char *section, const char *key, int fallback);
#endif
