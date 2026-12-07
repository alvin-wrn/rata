#ifndef RATA_ASIO_IPC_H
#define RATA_ASIO_IPC_H

#include <windows.h>
#include <sddl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RATA_SHM_MAGIC      0x52415441u /* 'RATA' */
#define RATA_SHM_VERSION    3u          /* part of the mapping's name: another layout is another mapping */
#define RATA_SHM_RING       16384u
#define RATA_SHM_MASK       (RATA_SHM_RING - 1u)
#define RATA_SHM_HB_MS      500u        /* a side that has not signed for this long is not running */
#define RATA_SHM_OWNER_MS   2000u       /* and after this long another program may take the bus */

/* Lock-free dual-ring shared memory between RATA engine and RataAsio64.dll for a Bus ID.
 * - `to_*` carries audio FROM RATA (top App Bus pins) TO the ASIO app (ASIO Capture channels).
 * - `fr_*` carries audio FROM the ASIO app (ASIO Playback channels) BACK TO RATA (bottom App Bus pins).
 * Both run at RATA's rate. Each writer only moves its own position; each reader keeps its place
 * to itself (RataShmReader).
 */
typedef struct RataAsioBusShm {
    volatile LONG magic;
    uint32_t      bus_id;
    char          bus_name[48];
    volatile LONG channels;         /* 1 = Mono, 2 = Stereo */
    volatile LONG sample_rate;      /* Active RATA engine sample rate, e.g. 48000, 96000 */
    volatile LONG buffer_samples;   /* RATA's block, 32..1024 */
    volatile LONG rata_hb_tick;     /* GetTickCount() updated by RATA audio thread */
    volatile LONG rata_in_us;       /* From the converter of RATA's inputs to this bus */
    volatile LONG rata_out_us;      /* From this bus to the converter of RATA's outputs */

    volatile LONG owner;            /* The ASIO driver instance running on this bus, 0 = none */
    volatile LONG app_hb_tick;      /* GetTickCount() updated by the owner's clock thread */
    volatile LONG host_sample_rate; /* The owner's rate (0 = none) and block */
    volatile LONG host_block;

    volatile LONG to_wp;
    volatile LONG fr_wp;
    float         to_ring[RATA_SHM_RING * 2u];
    float         fr_ring[RATA_SHM_RING * 2u];
} RataAsioBusShm;

static inline LONG rata_shm_get(volatile LONG* v) { return InterlockedCompareExchange(v, 0, 0); }

static inline uint32_t rata_shm_age(volatile LONG* tick) {
    return (uint32_t)GetTickCount() - (uint32_t)rata_shm_get(tick);
}

static inline bool rata_shm_app_running(RataAsioBusShm* p) {
    return rata_shm_get(&p->owner) != 0 && rata_shm_age(&p->app_hb_tick) < RATA_SHM_HB_MS;
}

static inline RataAsioBusShm* rata_shm_open_or_create(uint32_t bus_id, HANDLE* out_map) {
    *out_map = NULL;
    wchar_t name[64];
    swprintf(name, 64, L"Local\\RATA_ASIO_BUS%u_%u", (unsigned)RATA_SHM_VERSION, (unsigned)bus_id);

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
    HANDLE hm = CreateFileMappingW(INVALID_HANDLE_VALUE, psa, PAGE_READWRITE, 0, (DWORD)sizeof(RataAsioBusShm), name);
    if (!hm) hm = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (psd) LocalFree(psd);
    if (!hm) return NULL;

    RataAsioBusShm* p = (RataAsioBusShm*)MapViewOfFile(hm, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RataAsioBusShm));
    if (!p) {
        CloseHandle(hm);
        return NULL;
    }
    /* Windows hands it out zeroed. Both sides may be here at once: they write the same values,
       and never over one that is already set. */
    if (rata_shm_get(&p->magic) != (LONG)RATA_SHM_MAGIC) {
        p->bus_id = bus_id;
        InterlockedCompareExchange(&p->channels, 2, 0);
        InterlockedCompareExchange(&p->sample_rate, 48000, 0);
        InterlockedCompareExchange(&p->buffer_samples, 64, 0);
        InterlockedExchange(&p->magic, (LONG)RATA_SHM_MAGIC);
    }
    *out_map = hm;
    return p;
}

static inline void rata_shm_close(RataAsioBusShm* p, HANDLE hm) {
    if (p)  UnmapViewOfFile(p);
    if (hm) CloseHandle(hm);
}

static inline void rata_shm_write(volatile LONG* wp, float* ring, const float* in_lr, uint32_t frames) {
    uint32_t w = (uint32_t)rata_shm_get(wp);
    for (uint32_t i = 0; i < frames; ++i) {
        uint32_t idx = ((w + i) & RATA_SHM_MASK) * 2u;
        ring[idx]      = in_lr[i * 2u];
        ring[idx + 1u] = in_lr[i * 2u + 1u];
    }
    InterlockedExchange(wp, (LONG)(w + frames));
}

/* Reading side of a ring. The two sides run by the same clock but with blocks of any size, so
   the reader keeps a small amount waiting: enough for one block of each side and for late
   wake-ups. It starts there, returns there with a crossfade when more than needed is waiting
   (the delay would stay forever), and asks for more margin after every gap. */
#define RATA_SHM_FADE 64u

typedef struct RataShmReader {
    bool          armed, primed;
    uint32_t      r;
    uint32_t      margin_us;        /* 0: not set yet */
    uint32_t      win, win_min;     /* frames since the last look, least margin seen in them */
    uint32_t      dry;              /* frames without audio since the last gap */
    bool          gap;
    uint32_t      fade_in;
    float         last[2];
    volatile LONG gaps;             /* gaps followed by more audio */
    volatile LONG level;            /* least frames waiting after a read, last second */
} RataShmReader;

/* wblock: the writer's block and sr: the rate, both of the ring. Always gives n frames. */
static inline void rata_shm_read(RataShmReader* s, volatile LONG* wp, const float* ring, float* out,
                                 uint32_t n, uint32_t wblock, uint32_t sr) {
    uint32_t w = (uint32_t)rata_shm_get(wp);
    if (!s->armed) {
        s->armed = true;
        s->r     = w;
    }
    if (s->margin_us == 0u) s->margin_us = 1500u;
    uint32_t margin = (uint32_t)((uint64_t)s->margin_us * sr / 1000000u);
    uint32_t start  = n + wblock + margin;
    if (start > RATA_SHM_RING / 2u) start = RATA_SHM_RING / 2u;
    uint32_t avail  = w - s->r;

    if (!s->primed) {
        if (avail < start) {
            for (uint32_t i = 0; i < n; ++i) {
                float g = i < RATA_SHM_FADE ? (float)(RATA_SHM_FADE - 1u - i) / (float)RATA_SHM_FADE : 0.0f;
                out[i * 2u]      = s->last[0] * g;
                out[i * 2u + 1u] = s->last[1] * g;
            }
            s->last[0] = s->last[1] = 0.0f;
            if (s->dry < sr) s->dry += n;
            return;
        }
        if (s->gap && s->dry < sr / 2u) {       /* a real gap, not a program that had stopped */
            InterlockedIncrement(&s->gaps);
            s->margin_us += s->margin_us / 2u;
            if (s->margin_us > 20000u) s->margin_us = 20000u;
        }
        s->r       = w - start;
        s->primed  = true;
        s->gap     = false;
        s->win     = 0u;
        s->win_min = start;
        s->fade_in = 0u;
        avail      = start;
    }

    uint32_t skip = 0u;
    if (avail > start + sr / 20u) {
        skip = avail - start;                   /* this side slept */
        s->win = 0u;
        s->win_min = start;
    } else {
        uint32_t spare = avail > n ? avail - n : 0u;
        if (spare < s->win_min) s->win_min = spare;
        s->win += n;
        if (s->win >= sr) {
            InterlockedExchange(&s->level, (LONG)s->win_min);
            if (s->win_min > margin + sr / 500u) skip = s->win_min - margin;
            s->win     = 0u;
            s->win_min = start;
        }
    }
    if (avail > RATA_SHM_RING - 4096u) {        /* the writer may be over what comes next */
        s->r      += skip;
        avail     -= skip;
        skip       = 0u;
        s->fade_in = 0u;
    }

    uint32_t k = avail < n ? avail : n;
    for (uint32_t i = 0; i < k; ++i) {
        uint32_t a = ((s->r + i) & RATA_SHM_MASK) * 2u;
        float l = ring[a], r = ring[a + 1u];
        if (skip) {
            uint32_t b = ((s->r + skip + i) & RATA_SHM_MASK) * 2u;
            float t = (float)(i + 1u) / (float)k;
            l += t * (ring[b] - l);
            r += t * (ring[b + 1u] - r);
        }
        if (s->fade_in < RATA_SHM_FADE) {
            float g = (float)(++s->fade_in) / (float)RATA_SHM_FADE;
            l *= g;
            r *= g;
        }
        out[i * 2u]      = l;
        out[i * 2u + 1u] = r;
    }
    s->r += k + skip;
    if (k < n) {
        uint32_t f = k < RATA_SHM_FADE ? k : RATA_SHM_FADE;
        for (uint32_t i = 0; i < f; ++i) {
            float g = (float)(f - 1u - i) / (float)f;
            out[(k - f + i) * 2u]      *= g;
            out[(k - f + i) * 2u + 1u] *= g;
        }
        for (uint32_t i = k; i < n; ++i) {
            float g = (k == 0u && i < RATA_SHM_FADE) ? (float)(RATA_SHM_FADE - 1u - i) / (float)RATA_SHM_FADE : 0.0f;
            out[i * 2u]      = s->last[0] * g;
            out[i * 2u + 1u] = s->last[1] * g;
        }
        s->primed  = false;
        s->gap     = true;
        s->dry     = 0u;
        s->last[0] = s->last[1] = 0.0f;
    } else {
        s->last[0] = out[(n - 1u) * 2u];
        s->last[1] = out[(n - 1u) * 2u + 1u];
    }
}

#endif
