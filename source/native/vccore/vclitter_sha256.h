#ifndef VCLITTER_SHA256_H
#define VCLITTER_SHA256_H
#include <stdint.h>
#include <stddef.h>
/* FIPS 180-4 SHA-256; local implementation, no additional DLL/runtime. */
typedef struct { uint32_t h[8]; uint64_t total; unsigned used; uint8_t block[64]; } VlSha;
void vl_sha_init(VlSha *);
void vl_sha_update(VlSha *,const void *,size_t);
void vl_sha_final(VlSha *,uint8_t out[32]);
#endif
