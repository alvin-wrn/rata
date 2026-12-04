#ifndef RATA_ASIO_IPC_H
#define RATA_ASIO_IPC_H

#include <windows.h>
#include <sddl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RATA_SHM_MAGIC      0x52415441u /* 'RATA' */
#define RATA_SHM_VERSION    2u
#define RATA_SHM_RING       16384u
#define RATA_SHM_MASK       (RATA_SHM_RING - 1u)

/* Lock-free dual-ring shared memory between RATA engine and RataAsio64.dll for a Bus ID.
 * - `to_*` carries audio FROM RATA (top App Bus pins) TO the ASIO app (ASIO Capture channels).
 * - `fr_*` carries audio FROM the ASIO app (ASIO Playback channels) BACK TO RATA (bottom App Bus pins).
 */
typedef struct RataAsioBusShm {
    uint32_t      magic;
    uint32_t      version;
    uint32_t      bus_id;
    char          bus_name[48];
    volatile LONG channels;         /* 1 = Mono, 2 = Stereo */
    volatile LONG sample_rate;      /* Active RATA engine sample rate, e.g. 48000, 96000 */
    volatile LONG host_sample_rate; /* Sample rate requested by active ASIO host (0 = none) */
    volatile LONG buffer_samples;   /* 32..1024 */
    volatile LONG app_active;     /* > 0 while external ASIO host has driver started */
    volatile LONG app_hb_tick;    /* GetTickCount() updated by external ASIO thread */
    volatile LONG rata_hb_tick;   /* GetTickCount() updated by RATA audio thread */

    volatile LONG to_wp;
    volatile LONG to_rp;
    float         to_ring[RATA_SHM_RING * 2u];

    volatile LONG fr_wp;
    volatile LONG fr_rp;
    float         fr_ring[RATA_SHM_RING * 2u];
} RataAsioBusShm;

static inline void rata_shm_name(uint32_t bus_id, wchar_t* out, size_t cap) {
    swprintf(out, cap, L"Local\\RATA_ASIO_BUS_%u", (unsigned)bus_id);
}

static inline RataAsioBusShm* rata_shm_open_or_create(uint32_t bus_id, HANDLE* out_map, bool create_if_missing) {
    if (out_map) *out_map = NULL;
    wchar_t name[64];
    rata_shm_name(bus_id, name, 64);

    SECURITY_ATTRIBUTES sa;
    SECURITY_ATTRIBUTES* psa = NULL;
    PSECURITY_DESCRIPTOR psd = NULL;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;WD)S:(ML;;NW;;;LW)", SDDL_REVISION_1, &psd, NULL)) {
        memset(&sa, 0, sizeof(sa));
        sa.nLength              = sizeof(sa);
        sa.lpSecurityDescriptor = psd;
        sa.bInheritHandle       = FALSE;
        psa = &sa;
    }

    HANDLE hm = NULL;
    bool created = false;
    if (create_if_missing) {
        hm = CreateFileMappingW(INVALID_HANDLE_VALUE, psa, PAGE_READWRITE,
                                0, (DWORD)sizeof(RataAsioBusShm), name);
        if (hm && GetLastError() != ERROR_ALREADY_EXISTS) created = true;
    } else {
        hm = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
        if (!hm) {
            hm = CreateFileMappingW(INVALID_HANDLE_VALUE, psa, PAGE_READWRITE,
                                    0, (DWORD)sizeof(RataAsioBusShm), name);
            if (hm && GetLastError() != ERROR_ALREADY_EXISTS) created = true;
        }
    }
    if (psd) LocalFree(psd);
    if (!hm) return NULL;

    RataAsioBusShm* p = (RataAsioBusShm*)MapViewOfFile(hm, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RataAsioBusShm));
    if (!p) {
        CloseHandle(hm);
        return NULL;
    }
    if (created || p->magic != RATA_SHM_MAGIC || p->version != RATA_SHM_VERSION) {
        memset(p, 0, sizeof(*p));
        p->magic          = RATA_SHM_MAGIC;
        p->version        = RATA_SHM_VERSION;
        p->bus_id         = bus_id;
        p->channels       = 2;
        p->sample_rate    = 48000;
        p->buffer_samples = 64;
    }
    if (out_map) *out_map = hm;
    return p;
}

static inline void rata_shm_close(RataAsioBusShm* p, HANDLE hm) {
    if (p)  UnmapViewOfFile(p);
    if (hm) CloseHandle(hm);
}

static inline void rata_shm_write_ring(volatile LONG* wp, volatile LONG* rp, float* ring,
                                       const float* in_lr, uint32_t frames) {
    uint32_t w = (uint32_t)InterlockedCompareExchange(wp, 0, 0);
    uint32_t r = (uint32_t)InterlockedCompareExchange(rp, 0, 0);
    int32_t used = (int32_t)(w - r);
    if (used < 0 || used > (int32_t)(RATA_SHM_RING - 256u)) {
        r = w - 512u;
        InterlockedExchange(rp, (LONG)r);
    }
    for (uint32_t i = 0; i < frames; ++i) {
        uint32_t idx = (w & RATA_SHM_MASK) * 2u;
        ring[idx]      = in_lr[i * 2u];
        ring[idx + 1u] = in_lr[i * 2u + 1u];
        w++;
    }
    MemoryBarrier();
    InterlockedExchange(wp, (LONG)w);
}

static inline void rata_shm_read_ring(volatile LONG* wp, volatile LONG* rp, const float* ring,
                                      float* out_lr, uint32_t frames) {
    uint32_t w = (uint32_t)InterlockedCompareExchange(wp, 0, 0);
    uint32_t r = (uint32_t)InterlockedCompareExchange(rp, 0, 0);
    int32_t avail = (int32_t)(w - r);
    if (avail <= 0) {
        memset(out_lr, 0, frames * 2u * sizeof(float));
        return;
    }
    if (avail > (int32_t)(frames * 6u + 512u)) {
        r = w - (frames * 2u);
        avail = (int32_t)(w - r);
    }
    uint32_t copy = ((uint32_t)avail < frames) ? (uint32_t)avail : frames;
    for (uint32_t i = 0; i < copy; ++i) {
        uint32_t idx = (r & RATA_SHM_MASK) * 2u;
        out_lr[i * 2u]      = ring[idx];
        out_lr[i * 2u + 1u] = ring[idx + 1u];
        r++;
    }
    if (copy < frames) {
        memset(out_lr + copy * 2u, 0, (frames - copy) * 2u * sizeof(float));
    }
    MemoryBarrier();
    InterlockedExchange(rp, (LONG)r);
}

#endif
