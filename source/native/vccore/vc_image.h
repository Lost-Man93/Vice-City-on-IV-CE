/* vc_image.h - where GTAIV.exe (CE 1.2.0.59) is in memory, for every VCCore module and VCBudget.
 *
 * GTAIV.exe 1.2.0.59 is linked at 0x00400000 and marked DYNAMIC_BASE, with 291,922 HIGHLOW relocation
 * fixups (2026-12-06, read from the file). Windows therefore loads it at a random base on every boot,
 * whichever store sold it (Steam, Rockstar Games Launcher, Epic); Wine and Proton map it at 0x00400000.
 * Until 2026-12-06 every module refused any base but 0x00400000, so the mod's plugins never ran on Windows.
 *
 * Every address written in the modules' sources is a link-time address (the address the game has at
 * 0x00400000). VC_VA(a) is where that address is now. vc_img_read()/vc_img_eq()/vc_img_match() give
 * the bytes at a link-time address with Windows' relocation fixups taken back out, so the existing
 * link-time byte contracts compare unchanged at any base. The fixup list is GTAIV.exe's own .reloc
 * table, read from the executable file only when the image is not at its link address.
 */
#ifndef VC_IMAGE_H
#define VC_IMAGE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define VC_LINK_BASE 0x00400000u
#define VC_CE_STAMP  0x63d3e735u    /* GTAIV.exe 1.2.0.59 TimeDateStamp (2023-01-27 15:01:09 UTC) */
#define VC_CE_SIZE   0x01be6400u    /* its SizeOfImage */

/* 1 when the running process is GTAIV.exe 1.2.0.59 and, if Windows moved it, its relocation table was
 * read and agrees with memory. Safe to call repeatedly; the first call does the work (VCCore calls it
 * from DllMain before any module, VCBudget from its install thread). */
int vc_img_ok(void);
uintptr_t vc_img_base(void);        /* where GTAIV.exe is, or 0 */
uintptr_t vc_img_delta(void);       /* base - 0x00400000 (mod 2^32); 0 until vc_img_ok() */
const char *vc_img_status(void);    /* one line for the logs */
#define VC_VA(a) ((uintptr_t)(a) + vc_img_delta())

/* Live address -> link-time address (for a call target read out of the game's code, for example). */
#define VC_LINK(a) ((uintptr_t)(a) - vc_img_delta())

/* Copy n bytes from link-time address va with every fixup inside them un-applied. 0 if unreadable. */
int vc_img_read(uintptr_t va, void *out, size_t n);
/* vc_img_read() == want */
int vc_img_eq(uintptr_t va, const void *want, size_t n);
/* "56 8B 35 ?? ?? ?? ?? 85 F6" against the link-time bytes at va ("??" = any byte). */
int vc_img_match(uintptr_t va, const char *hex);
/* The live bytes at VC_VA(va), no fixups un-applied: for code a hook (ours, or Mjolnir's) wrote. */
int vc_img_raw_eq(uintptr_t va, const void *want, size_t n);
/* Committed, accessible memory at a live address. */
int vc_img_readable(uintptr_t live, size_t n);

#ifdef VC_IMAGE_TESTING
/* Tests only: use this base and fixup list (sorted RVAs) instead of the process's own GTAIV.exe. */
void vc_img_test_attach(uintptr_t base, const uint32_t *fixups, size_t count);
#endif

#ifdef __cplusplus
}
#endif
#endif
