/* vc_image.c - see vc_image.h. Win32 file calls only (no CRT streams: VCCore runs this under the loader lock).
 *
 * At 0x00400000 (Wine, Proton) nothing is read and every function is a plain memory access, exactly as the
 * modules did before. Elsewhere (Windows) the .reloc table of the GTAIV.exe file the process was started
 * from is read once, checked against the process's own header (stamp, SizeOfImage, preferred base) and
 * against memory (sampled .rdata pointers must equal the file's value + delta), and kept sorted. If any
 * of that fails, vc_img_ok() is 0 and every module stays off, as it did before this file existed.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vc_image.h"

static int g_state;                 /* 0 not tried, 1 usable, -1 not usable */
static uintptr_t g_base, g_delta;
static uint32_t *g_fix;             /* sorted RVAs of HIGHLOW fixups */
static size_t g_nfix;
static char g_status[200] = "GTAIV.exe image not checked yet";

#ifdef VC_IMAGE_HARNESS             /* relocation test build only (local/aslr-2026-12-06/): see harness.c */
typedef struct { uint8_t bytes[VC_CE_SIZE]; uint8_t mask[VC_CE_SIZE]; volatile LONG conflicts, records; } VcShadow;
static VcShadow *g_shadow;
#endif

int vc_img_readable(uintptr_t a, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!a || n > UINTPTR_MAX - a || !VirtualQuery((void *)a, &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
        return 0;
    uintptr_t end = (uintptr_t)mi.BaseAddress + mi.RegionSize;
    if (a + n <= end) return 1;
    return vc_img_readable(end, a + n - end);       /* the next region (another section) may continue it */
}

static const IMAGE_NT_HEADERS32 *ce_header(uintptr_t base) {
    if (!vc_img_readable(base, 0x400)) return NULL;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x400 - (LONG)sizeof(IMAGE_NT_HEADERS32))
        return NULL;
    const IMAGE_NT_HEADERS32 *pe = (const IMAGE_NT_HEADERS32 *)(base + (uintptr_t)dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        pe->FileHeader.TimeDateStamp != VC_CE_STAMP || pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        pe->OptionalHeader.SizeOfImage != VC_CE_SIZE || !(pe->FileHeader.Characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE))
        return NULL;
    return pe;
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static int file_read(HANDLE f, uint32_t at, void *out, DWORD n) {
    LARGE_INTEGER o; o.QuadPart = at; DWORD got = 0;
    return SetFilePointerEx(f, o, NULL, FILE_BEGIN) && ReadFile(f, out, n, &got, NULL) && got == n;
}

/* Reads the .reloc table of the executable at path; 0 and a reason in g_status on any doubt. */
static int load_fixups(const wchar_t *path) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) { snprintf(g_status, sizeof g_status, "cannot open GTAIV.exe to read its relocation table (error %lu)", GetLastError()); return 0; }
    int ok = 0; uint8_t *raw = NULL; uint32_t *fix = NULL; size_t nfix = 0;
    uint8_t head[0x1000];
    IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS32 nt;
    if (!file_read(f, 0, head, sizeof head)) { snprintf(g_status, sizeof g_status, "GTAIV.exe header unreadable"); goto done; }
    memcpy(&dos, head, sizeof dos);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || (size_t)dos.e_lfanew > sizeof head - sizeof nt) { snprintf(g_status, sizeof g_status, "GTAIV.exe file is not a PE image"); goto done; }
    memcpy(&nt, head + dos.e_lfanew, sizeof nt);
    IMAGE_DATA_DIRECTORY rd = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.TimeDateStamp != VC_CE_STAMP ||
        nt.OptionalHeader.SizeOfImage != VC_CE_SIZE || nt.OptionalHeader.ImageBase != VC_LINK_BASE ||
        !rd.VirtualAddress || rd.Size < 8 || rd.Size > (8u << 20)) {
        snprintf(g_status, sizeof g_status, "GTAIV.exe on disk is not the 1.2.0.59 file the game was started from"); goto done;
    }
    /* section holding the table, from the file's own section headers */
    size_t sec_at = (size_t)dos.e_lfanew + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    uint32_t file_at = 0;
    for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; i++) {
        IMAGE_SECTION_HEADER s;
        if (sec_at + (i + 1) * sizeof s > sizeof head) break;
        memcpy(&s, head + sec_at + i * sizeof s, sizeof s);
        if (rd.VirtualAddress >= s.VirtualAddress && rd.VirtualAddress + rd.Size <= s.VirtualAddress + s.SizeOfRawData) {
            file_at = s.PointerToRawData + (rd.VirtualAddress - s.VirtualAddress); break;
        }
    }
    if (!file_at) { snprintf(g_status, sizeof g_status, "GTAIV.exe relocation table not found in its sections"); goto done; }
    raw = VirtualAlloc(NULL, rd.Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!raw || !file_read(f, file_at, raw, rd.Size)) { snprintf(g_status, sizeof g_status, "GTAIV.exe relocation table unreadable"); goto done; }
    size_t cap = rd.Size / 2;                       /* at most one entry per two bytes */
    fix = VirtualAlloc(NULL, cap * sizeof *fix, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!fix) { snprintf(g_status, sizeof g_status, "no memory for the relocation table"); goto done; }
    for (uint32_t at = 0; at + 8 <= rd.Size;) {
        uint32_t page, size; memcpy(&page, raw + at, 4); memcpy(&size, raw + at + 4, 4);
        if (size < 8 || size > rd.Size - at || (size & 1)) { snprintf(g_status, sizeof g_status, "GTAIV.exe relocation block malformed at +%X", at); goto done; }
        for (uint32_t k = 8; k + 2 <= size; k += 2) {
            uint16_t e; memcpy(&e, raw + at + k, 2);
            unsigned type = e >> 12; uint32_t rva = page + (e & 0xfffu);
            if (type == IMAGE_REL_BASED_ABSOLUTE) continue;
            if (type != IMAGE_REL_BASED_HIGHLOW || rva > VC_CE_SIZE - 4) {
                snprintf(g_status, sizeof g_status, "GTAIV.exe relocation type %u at %08X not handled", type, rva); goto done;
            }
            fix[nfix++] = rva;
        }
        at += size;
    }
    qsort(fix, nfix, sizeof *fix, cmp_u32);
    g_fix = fix; g_nfix = nfix; fix = NULL; ok = 1;
done:
    if (raw) VirtualFree(raw, 0, MEM_RELEASE);
    if (fix) VirtualFree(fix, 0, MEM_RELEASE);
    CloseHandle(f);
    return ok;
}

static size_t first_fixup_from(uint32_t rva) {      /* first fixup >= rva */
    size_t lo = 0, hi = g_nfix;
    while (lo < hi) { size_t mid = lo + (hi - lo) / 2; if (g_fix[mid] < rva) lo = mid + 1; else hi = mid; }
    return lo;
}

/* The loader added delta at every fixup. In the read-only .rdata section (vtables, jump tables; plain in the
 * file) memory must therefore be the file's value + delta. A wrong table or a wrong delta fails almost every
 * sample; a few may differ where another plugin replaced a pointer. */
static int fixups_match_memory(const wchar_t *path) {
    const IMAGE_NT_HEADERS32 *pe = ce_header(g_base);
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(pe);
    const IMAGE_SECTION_HEADER *rdata = NULL;
    for (unsigned i = 0; i < pe->FileHeader.NumberOfSections; i++)
        if (!memcmp(s[i].Name, ".rdata\0", 8)) { rdata = &s[i]; break; }
    if (!rdata) { snprintf(g_status, sizeof g_status, "GTAIV.exe has no .rdata section to check the table against"); return 0; }
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    size_t lo = first_fixup_from(rdata->VirtualAddress), hi = first_fixup_from(rdata->VirtualAddress + rdata->SizeOfRawData);
    unsigned tried = 0, same = 0;
    if (hi > lo) {
        size_t step = (hi - lo) / 256 + 1;
        for (size_t i = lo; i < hi && tried < 256; i += step) {
            uint32_t rva = g_fix[i], disk, live;
            if (rva + 4 > rdata->VirtualAddress + rdata->SizeOfRawData) continue;
            if (!file_read(f, rdata->PointerToRawData + (rva - rdata->VirtualAddress), &disk, 4)) break;
            if (!vc_img_readable(g_base + rva, 4)) continue;
            memcpy(&live, (const void *)(g_base + rva), 4);
            tried++; same += live == disk + (uint32_t)g_delta;
        }
    }
    CloseHandle(f);
    if (tried < 64 || same * 10 < tried * 9) {
        snprintf(g_status, sizeof g_status, "relocation check failed: %u of %u .rdata pointers moved by %08lX",
                 same, tried, (unsigned long)g_delta);
        return 0;
    }
    return 1;
}

int vc_img_ok(void) {
    if (g_state) return g_state > 0;
    g_state = -1;
    uintptr_t base = (uintptr_t)GetModuleHandleA(NULL);
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
#ifdef VC_IMAGE_HARNESS
    char v[MAX_PATH];
    if (GetEnvironmentVariableA("VC_IMAGE_HARNESS_BASE", v, sizeof v)) base = (uintptr_t)strtoul(v, NULL, 16);
    if (GetEnvironmentVariableW(L"VC_IMAGE_HARNESS_EXE", path, MAX_PATH)) n = 1;
    if (GetEnvironmentVariableA("VC_IMAGE_HARNESS_SHADOW", v, sizeof v)) g_shadow = (VcShadow *)(uintptr_t)strtoul(v, NULL, 16);
#endif
    if (!ce_header(base)) { snprintf(g_status, sizeof g_status, "not GTAIV.exe 1.2.0.59"); return 0; }
    g_base = base;
    uintptr_t delta = base - VC_LINK_BASE;
    if (!delta) { snprintf(g_status, sizeof g_status, "GTAIV.exe 1.2.0.59 at its link address 00400000"); g_state = 1; return 1; }
    if (!n || n >= MAX_PATH) { snprintf(g_status, sizeof g_status, "GTAIV.exe path unavailable"); g_base = 0; return 0; }
    if (!load_fixups(path)) { g_base = 0; return 0; }
    g_delta = delta;
    if (!fixups_match_memory(path)) { g_delta = 0; g_base = 0; return 0; }
    snprintf(g_status, sizeof g_status, "GTAIV.exe 1.2.0.59 loaded at %08lX by Windows (ASLR); %lu relocation fixups read from GTAIV.exe and checked",
             (unsigned long)base, (unsigned long)g_nfix);
    g_state = 1;
    return 1;
}

uintptr_t vc_img_base(void) { return vc_img_ok() ? g_base : 0; }
uintptr_t vc_img_delta(void) { return g_state > 0 ? g_delta : 0; }
const char *vc_img_status(void) { vc_img_ok(); return g_status; }

#ifdef VC_IMAGE_TESTING
void vc_img_test_attach(uintptr_t base, const uint32_t *fixups, size_t count) {
    g_base = base; g_delta = base - VC_LINK_BASE; g_fix = (uint32_t *)fixups; g_nfix = count; g_state = 1;
    snprintf(g_status, sizeof g_status, "test image at %08lX", (unsigned long)base);
}
#endif

int vc_img_read(uintptr_t va, void *out, size_t n) {
    if (!vc_img_ok() || va < VC_LINK_BASE || va - VC_LINK_BASE > VC_CE_SIZE || n > VC_CE_SIZE - (va - VC_LINK_BASE))
        return 0;
    uintptr_t live = va + g_delta;
    if (!vc_img_readable(live, n)) return 0;
    memcpy(out, (const void *)live, n);
    if (!g_delta) return 1;
    uint32_t rva = (uint32_t)(va - VC_LINK_BASE);
    for (size_t i = first_fixup_from(rva >= 3 ? rva - 3 : 0); i < g_nfix && g_fix[i] < rva + n; i++) {
        uint32_t at = g_fix[i], value;
        if (!vc_img_readable(g_base + at, 4)) return 0;
        memcpy(&value, (const void *)(g_base + at), 4);
        value -= (uint32_t)g_delta;                 /* undo what the loader added */
        for (unsigned k = 0; k < 4; k++) {
            int64_t pos = (int64_t)at + k - rva;
            if (pos >= 0 && (uint64_t)pos < n) ((uint8_t *)out)[pos] = (uint8_t)(value >> (8 * k));
        }
    }
    return 1;
}

#ifdef VC_IMAGE_HARNESS
static int shadow_record(uintptr_t va, const uint8_t *want, const uint8_t *care, size_t n) {
    uint32_t rva = (uint32_t)(va - VC_LINK_BASE);
    if (va < VC_LINK_BASE || rva > VC_CE_SIZE || n > VC_CE_SIZE - rva) return 0;
    for (size_t i = 0; i < n; i++) {
        if (care && !care[i]) continue;
        if (g_shadow->mask[rva + i] && g_shadow->bytes[rva + i] != want[i]) InterlockedIncrement(&g_shadow->conflicts);
        g_shadow->bytes[rva + i] = want[i]; g_shadow->mask[rva + i] = 1;
    }
    InterlockedIncrement(&g_shadow->records);
    return 1;
}
#endif

int vc_img_eq(uintptr_t va, const void *want, size_t n) {
#ifdef VC_IMAGE_HARNESS
    if (g_shadow && vc_img_ok()) return shadow_record(va, want, NULL, n);
#endif
    uint8_t chunk[256];
    for (size_t done = 0; done < n;) {
        size_t k = n - done < sizeof chunk ? n - done : sizeof chunk;
        if (!vc_img_read(va + done, chunk, k) || memcmp(chunk, (const uint8_t *)want + done, k)) return 0;
        done += k;
    }
    return 1;
}

int vc_img_match(uintptr_t va, const char *hex) {
    uint8_t want[512], care[512], have[512];
    size_t n = 0;
    for (const char *q = hex; *q;) {
        while (*q == ' ') q++;
        if (!*q) break;
        if (n == sizeof want || !q[1]) return 0;
        if (q[0] == '?') { want[n] = 0; care[n] = 0; }
        else {
            unsigned v;
            if (sscanf(q, "%2x", &v) != 1) return 0;
            want[n] = (uint8_t)v; care[n] = 1;
        }
        n++; q += 2;
    }
#ifdef VC_IMAGE_HARNESS
    if (g_shadow && vc_img_ok()) return shadow_record(va, want, care, n);
#endif
    if (!vc_img_read(va, have, n)) return 0;
    for (size_t i = 0; i < n; i++) if (care[i] && have[i] != want[i]) return 0;
    return 1;
}

int vc_img_raw_eq(uintptr_t va, const void *want, size_t n) {
    if (!vc_img_ok()) return 0;
    uintptr_t live = va + g_delta;
    return vc_img_readable(live, n) && !memcmp((const void *)live, want, n);
}
