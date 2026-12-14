#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "vclitter_sha256.h"
typedef struct {const char *path;uint64_t bytes;} VlInputFile;
typedef struct {uint16_t file;uint64_t offset;uint32_t bytes;uint8_t sha256[32];} VlInputSpan;
#ifndef VCLITTER_INPUTS_HEADER
#define VCLITTER_INPUTS_HEADER "vclitter_inputs.h"
#endif
#include VCLITTER_INPUTS_HEADER
typedef struct {FILETIME write;uint64_t bytes;int seen;} VlStamp;
static VlStamp vl_stamps[VL_INPUT_FILE_COUNT];
static unsigned vl_span,vl_recheck;
static uint32_t vl_done;
static int vl_integrity_state;
static char vl_game[MAX_PATH];
static HANDLE vl_file=INVALID_HANDLE_VALUE;
static VlSha vl_digest;
static uint8_t vl_buffer[128*1024];
void vclitter_note(const char *format,...);
static uint64_t vl_size(DWORD high,DWORD low){return (uint64_t)high<<32|low;}
static int vl_path(unsigned f,char path[MAX_PATH]) {
    int n=snprintf(path,MAX_PATH,"%s\\%s",vl_game,vl_input_files[f].path);
    return n>0&&n<MAX_PATH;
}
static int vl_same(unsigned f,FILETIME write,uint64_t bytes) {
    VlStamp *p=&vl_stamps[f];
    if(bytes!=vl_input_files[f].bytes)return 0;
    if(!p->seen){p->seen=1;p->write=write;p->bytes=bytes;return 1;}
    return p->bytes==bytes&&CompareFileTime(&p->write,&write)==0;
}
static int vl_file_stamp(unsigned f) {
    BY_HANDLE_FILE_INFORMATION i;
    return GetFileInformationByHandle(vl_file,&i)&&vl_same(f,i.ftLastWriteTime,vl_size(i.nFileSizeHigh,i.nFileSizeLow));
}
static int vl_integrity_fail(void) {
    if(vl_file!=INVALID_HANDLE_VALUE){CloseHandle(vl_file);vl_file=INVALID_HANDLE_VALUE;}
    vl_integrity_state=-1;
    vclitter_note("INACTIVE: litter/map source verification differs or cannot be read.");return -1;
}
/* Return pending=0, ready=1, failed=-1. Strictly <=128KiB read per call.
 * All handles close after their span; after success at most one cheap metadata
 * path check occurs per sample (vclitter.c, four per second). No worker, wait, multi-GB archive hash or startup
 * DLL load. Timestamp baselines come from successful content verification, so
 * ZIP extraction timestamp precision does not affect first activation. */
int vclitter_dependencies(void) {
    if(vl_integrity_state<0)return -1;
    if(!vl_game[0]) {
        DWORD n=GetModuleFileNameA(NULL,vl_game,MAX_PATH);
        char *slash=n&&n<MAX_PATH?strrchr(vl_game,'\\'):NULL;
        if(!slash)return vl_integrity_fail();*slash=0;
    }
    if(vl_integrity_state>0) {
        unsigned f=vl_recheck++%VL_INPUT_FILE_COUNT;char path[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA i;
        if(!vl_path(f,path)||!GetFileAttributesExA(path,GetFileExInfoStandard,&i)||
           !vl_same(f,i.ftLastWriteTime,vl_size(i.nFileSizeHigh,i.nFileSizeLow)))return vl_integrity_fail();
        return 1;
    }
    unsigned budget=sizeof vl_buffer,spans=0;
    while(vl_span<VL_INPUT_SPAN_COUNT&&budget&&spans<4) {
        const VlInputSpan *s=&vl_input_spans[vl_span];
        if(s->file>=VL_INPUT_FILE_COUNT||s->offset>vl_input_files[s->file].bytes||
           s->bytes>vl_input_files[s->file].bytes-s->offset)return vl_integrity_fail();
        if(vl_file==INVALID_HANDLE_VALUE) {
            char path[MAX_PATH];if(!vl_path(s->file,path))return vl_integrity_fail();
            vl_file=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
                OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,NULL);
            if(vl_file==INVALID_HANDLE_VALUE||!vl_file_stamp(s->file))return vl_integrity_fail();
            LARGE_INTEGER off;off.QuadPart=(LONGLONG)s->offset;
            if(!SetFilePointerEx(vl_file,off,NULL,FILE_BEGIN))return vl_integrity_fail();
            vl_sha_init(&vl_digest);vl_done=0;
        }
        DWORD n=s->bytes-vl_done;if(n>budget)n=budget;
        DWORD got=0;
        if(n&&(!ReadFile(vl_file,vl_buffer,n,&got,NULL)||got!=n))return vl_integrity_fail();
        vl_sha_update(&vl_digest,vl_buffer,n);vl_done+=n;budget-=n;
        if(vl_done==s->bytes) {
            uint8_t hash[32];vl_sha_final(&vl_digest,hash);
            if(memcmp(hash,s->sha256,32)||!vl_file_stamp(s->file))return vl_integrity_fail();
            CloseHandle(vl_file);vl_file=INVALID_HANDLE_VALUE;vl_span++;spans++;
        }
    }
    if(vl_span==VL_INPUT_SPAN_COUNT) {
        for(unsigned f=0;f<VL_INPUT_FILE_COUNT;f++)if(!vl_stamps[f].seen)return vl_integrity_fail();
        vl_integrity_state=1;vclitter_note("READY: particle pair and collision/vegetation source spans verified.");
        return 1;
    }
    return 0;
}
