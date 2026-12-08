#ifndef RATA_ASIO_IPC_H
#define RATA_ASIO_IPC_H

#include <windows.h>
#include <sddl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define RATA_SHM_MAGIC      0x52415441u /* 'RATA' */
#define RATA_SHM_VERSION    4u          /* part of the mapping's name: another layout is another mapping */
#define RATA_SHM_CH         128u        /* channels of a bus each way */
#define RATA_SHM_CLIENTS    16u         /* programs on one bus at a time */
#define RATA_SHM_RING       32768u      /* samples of one channel */
#define RATA_SHM_MASK       (RATA_SHM_RING - 1u)
#define RATA_SHM_HB_MS      500u        /* a side that has not signed for this long is not running */
#define RATA_SHM_OWNER_MS   2000u       /* and after this long another program may take its place */

#define RATA_SHM_LINE       (RATA_SHM_RING * (uint32_t)sizeof(float))
#define RATA_SHM_HEAD       65536u                          /* Windows maps from multiples of this */
#define RATA_SHM_SIDE       (RATA_SHM_CH * RATA_SHM_LINE)   /* every channel one way */
#define RATA_SHM_BYTES      ((uint64_t)RATA_SHM_HEAD + (uint64_t)RATA_SHM_SIDE * (1u + RATA_SHM_CLIENTS))

#define RATA_SHM_PANEL_MSG  L"RATA_SHOW_BUS"                /* to the window of RATA, wParam: the bus */

enum { RATA_SHM_INT32 = 0, RATA_SHM_FLOAT32, RATA_SHM_INT24, RATA_SHM_FORMATS };

/* A program that runs the ASIO driver of a bus. It owns all of this, and its rings. */
typedef struct RataShmClient {
    volatile LONG token;            /* the run that has the place, 0 = free */
    volatile LONG hb_tick;          /* GetTickCount() of its clock thread */
    volatile LONG rate;             /* 0 = not playing yet */
    volatile LONG block;
    volatile LONG ch;               /* channels it sends: the first ones of its rings */
    volatile LONG wp;
    volatile LONG late;             /* blocks it took too long for */
    char          prog[68];         /* file of the program, UTF-8 */
} RataShmClient;

/* Shared memory between the engine of RATA and the ASIO driver, one for each bus:
     this header,
     the rings of what RATA sends, one per channel, that all programs read,
     and for each program its own rings with what it sends, that RATA mixes.
   Everything runs at RATA's rate. Who writes a ring only moves its own position, and who reads keeps its place
   to itself (RataShmReader). It is only reserved: each side commits the rings it is about to use. */
typedef struct RataAsioBusShm {
    volatile LONG magic;
    uint32_t      bus_id;
    char          bus_name[48];
    volatile LONG sample_rate;      /* Active RATA engine sample rate, e.g. 48000, 96000 */
    volatile LONG buffer_samples;   /* RATA's block, 32..1024 */
    volatile LONG rata_hb_tick;     /* GetTickCount() updated by RATA audio thread */
    volatile LONG rata_in_us;       /* From the converter of RATA's inputs to this bus */
    volatile LONG rata_out_us;      /* From this bus to the converter of RATA's outputs */

    /* The settings of the bus */
    volatile LONG ch_to, ch_from;   /* channels RATA sends (the inputs of the program) and takes (its outputs) */
    volatile LONG exclusive;        /* one program at a time */
    volatile LONG format;           /* RATA_SHM_INT32 ... */
    volatile LONG buffer;           /* the only block the programs may use, 0 = any, RATA's is proposed */
    volatile LONG rate_lock;        /* only RATA's rate, nothing is converted */
    volatile LONG names;            /* ch_name is to be used */
    volatile LONG rev;              /* another one: programs have to open it again */

    volatile LONG to_wp;
    RataShmClient client[RATA_SHM_CLIENTS];
    char          ch_name[2][RATA_SHM_CH][32];  /* [0] what RATA sends, [1] what it takes */
} RataAsioBusShm;

typedef struct RataShm {
    RataAsioBusShm* p;
    HANDLE          h;
    float*          to;             /* channel c starts at to + c * RATA_SHM_RING */
    float*          fr;             /* the rings of every program (RATA), or of one */
    bool            fr_apart;       /* a view of its own */
} RataShm;

static inline LONG rata_shm_get(volatile LONG* v) { return InterlockedCompareExchange(v, 0, 0); }

static inline uint32_t rata_shm_age(volatile LONG* tick) {
    return (uint32_t)GetTickCount() - (uint32_t)rata_shm_get(tick);
}

static inline bool rata_shm_client_on(RataShmClient* c) {
    return rata_shm_get(&c->token) != 0 && rata_shm_get(&c->rate) >= 8000 && rata_shm_age(&c->hb_tick) < RATA_SHM_HB_MS;
}

static inline LONG rata_shm_channels(volatile LONG* v) {
    LONG n = rata_shm_get(v);
    return n < 1 ? 2 : n > (LONG)RATA_SHM_CH ? (LONG)RATA_SHM_CH : n;
}

/* Memory for the first n channels from `ring` on. Again for what already has it is fine, and changes nothing. */
static inline bool rata_shm_commit(float* ring, uint32_t n) {
    return n == 0u || VirtualAlloc(ring, (size_t)n * RATA_SHM_LINE, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

static inline void rata_shm_close(RataShm* m) {
    if (m->fr && m->fr_apart) UnmapViewOfFile(m->fr);
    if (m->p) UnmapViewOfFile(m->p);
    if (m->h) CloseHandle(m->h);
    memset(m, 0, sizeof(*m));
}

/* What the programs see of a bus, kept for the ones that open it while RATA is not running */
#define RATA_SHM_CARDS L"Software\\RATA\\Buses"

typedef struct RataShmCard {
    uint32_t version;
    int32_t  sample_rate, buffer_samples, ch_to, ch_from, exclusive, format, buffer, rate_lock, names;
    char     bus_name[48];
    char     ch_name[2][RATA_SHM_CH][32];
} RataShmCard;

static inline void rata_shm_card_value(uint32_t bus_id, wchar_t* out) { swprintf(out, 16, L"%u", (unsigned)bus_id); }

static inline void rata_shm_card_of(RataAsioBusShm* p, RataShmCard* c) {
    memset(c, 0, sizeof(*c));
    c->version        = RATA_SHM_VERSION;
    c->sample_rate    = (int32_t)rata_shm_get(&p->sample_rate);
    c->buffer_samples = (int32_t)rata_shm_get(&p->buffer_samples);
    c->ch_to          = (int32_t)rata_shm_get(&p->ch_to);
    c->ch_from        = (int32_t)rata_shm_get(&p->ch_from);
    c->exclusive      = (int32_t)rata_shm_get(&p->exclusive);
    c->format         = (int32_t)rata_shm_get(&p->format);
    c->buffer         = (int32_t)rata_shm_get(&p->buffer);
    c->rate_lock      = (int32_t)rata_shm_get(&p->rate_lock);
    c->names          = (int32_t)rata_shm_get(&p->names);
    snprintf(c->bus_name, sizeof(c->bus_name), "%.47s", p->bus_name);
    if (c->names) memcpy(c->ch_name, p->ch_name, sizeof(c->ch_name));
}

static inline void rata_shm_card_save(uint32_t bus_id, const RataShmCard* c) {
    HKEY    k = NULL;
    wchar_t v[16];
    rata_shm_card_value(bus_id, v);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RATA_SHM_CARDS, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegSetValueExW(k, v, 0, REG_BINARY, (const BYTE*)c, (DWORD)sizeof(*c));
    RegCloseKey(k);
}

static inline void rata_shm_card_drop(uint32_t bus_id) {
    HKEY    k = NULL;
    wchar_t v[16];
    rata_shm_card_value(bus_id, v);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RATA_SHM_CARDS, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    RegDeleteValueW(k, v);
    RegCloseKey(k);
}

static inline void rata_shm_card_use(uint32_t bus_id, RataAsioBusShm* p) {
    RataShmCard c;
    HKEY        k = NULL;
    wchar_t     v[16];
    DWORD       n = sizeof(c), type = 0;
    rata_shm_card_value(bus_id, v);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RATA_SHM_CARDS, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return;
    LSTATUS e = RegQueryValueExW(k, v, NULL, &type, (BYTE*)&c, &n);
    RegCloseKey(k);
    if (e != ERROR_SUCCESS || type != REG_BINARY || n != sizeof(c) || c.version != RATA_SHM_VERSION) return;
    if (c.ch_to < 1 || c.ch_to > (int32_t)RATA_SHM_CH || c.ch_from < 1 || c.ch_from > (int32_t)RATA_SHM_CH) return;
    if (InterlockedCompareExchange(&p->ch_to, c.ch_to, 0) != 0) return;         /* the other side was first */
    InterlockedCompareExchange(&p->ch_from, c.ch_from, 0);
    InterlockedCompareExchange(&p->sample_rate, c.sample_rate, 0);
    InterlockedCompareExchange(&p->buffer_samples, c.buffer_samples, 0);
    InterlockedCompareExchange(&p->exclusive, c.exclusive != 0, 0);
    InterlockedCompareExchange(&p->format, c.format, 0);
    InterlockedCompareExchange(&p->buffer, c.buffer, 0);
    InterlockedCompareExchange(&p->rate_lock, c.rate_lock != 0, 0);
    for (int s = 0; s < 2; ++s) {
        for (uint32_t i = 0; i < RATA_SHM_CH; ++i) c.ch_name[s][i][31] = '\0';
    }
    c.bus_name[47] = '\0';
    memcpy(p->bus_name, c.bus_name, sizeof(p->bus_name));
    memcpy(p->ch_name, c.ch_name, sizeof(p->ch_name));
    InterlockedCompareExchange(&p->names, c.names != 0, 0);
}

/* all: the rings of every program too (RATA). A program looks at its own with rata_shm_open_client. */
static inline bool rata_shm_open(uint32_t bus_id, bool all, RataShm* m) {
    memset(m, 0, sizeof(*m));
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
    m->h = CreateFileMappingW(INVALID_HANDLE_VALUE, psa, PAGE_READWRITE | SEC_RESERVE,
                              (DWORD)(RATA_SHM_BYTES >> 32), (DWORD)(RATA_SHM_BYTES & 0xFFFFFFFFu), name);
    if (!m->h) m->h = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (psd) LocalFree(psd);
    if (!m->h) return false;

    RataAsioBusShm* p = (RataAsioBusShm*)MapViewOfFile(m->h, FILE_MAP_ALL_ACCESS, 0, 0, all ? 0 : (SIZE_T)RATA_SHM_HEAD + RATA_SHM_SIDE);
    m->p = p;
    if (!p || !VirtualAlloc(p, RATA_SHM_HEAD, MEM_COMMIT, PAGE_READWRITE)) {
        rata_shm_close(m);
        return false;
    }
    m->to = (float*)(void*)((char*)p + RATA_SHM_HEAD);
    if (all) m->fr = m->to + (size_t)RATA_SHM_CH * RATA_SHM_RING;
    /* Windows hands it out zeroed. Both sides may be here at once: they write the same values,
       and never over one that is already set. */
    if (rata_shm_get(&p->magic) != (LONG)RATA_SHM_MAGIC) {
        p->bus_id = bus_id;
        rata_shm_card_use(bus_id, p);
        InterlockedCompareExchange(&p->ch_to, 2, 0);
        InterlockedCompareExchange(&p->ch_from, 2, 0);
        InterlockedCompareExchange(&p->sample_rate, 48000, 0);
        InterlockedCompareExchange(&p->buffer_samples, 64, 0);
        InterlockedExchange(&p->magic, (LONG)RATA_SHM_MAGIC);
    }
    return true;
}

static inline bool rata_shm_open_client(RataShm* m, uint32_t no) {
    uint64_t at = (uint64_t)RATA_SHM_HEAD + (uint64_t)RATA_SHM_SIDE * (1u + no);
    if (m->fr && m->fr_apart) UnmapViewOfFile(m->fr);
    m->fr = (float*)MapViewOfFile(m->h, FILE_MAP_ALL_ACCESS, (DWORD)(at >> 32), (DWORD)(at & 0xFFFFFFFFu), RATA_SHM_SIDE);
    m->fr_apart = m->fr != NULL;
    return m->fr != NULL;
}

/* n samples of one channel (in NULL: silence) from position w. The caller moves the position after the last one. */
static inline void rata_shm_put(float* ring, uint32_t w, const float* in, uint32_t stride, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) ring[(w + i) & RATA_SHM_MASK] = in ? in[i * stride] : 0.0f;
}

/* Reading side of a set of rings with one position. The two sides run by the same clock but with blocks of
   any size, so the reader keeps a small amount waiting: enough for one block of each side and for late
   wake-ups. It starts there, returns there with a crossfade when more than needed is waiting
   (the delay would stay forever), and asks for more margin after every gap.
   rata_shm_plan decides it once per block, rata_shm_take does it with each channel. */
#define RATA_SHM_FADE 64u

typedef struct RataShmReader {
    bool          armed, primed;
    uint32_t      r;
    uint32_t      margin_us;        /* 0: not set yet */
    uint32_t      win, win_min;     /* frames since the last look, least margin seen in them */
    uint32_t      dry;              /* frames without audio since the last gap */
    bool          gap;
    uint32_t      fade_in;
    float         last[RATA_SHM_CH];
    volatile LONG gaps;             /* gaps followed by more audio */
    volatile LONG level;            /* least frames waiting after a read, last second */
} RataShmReader;

typedef struct RataShmPlan {
    uint32_t n, k;                  /* frames to give, and how many of them there are */
    uint32_t r, skip, fade_in;
} RataShmPlan;

static inline void rata_shm_restart(RataShmReader* s) { s->armed = s->primed = s->gap = false; }

/* wblock: the writer's block and sr: the rate, both of the ring */
static inline RataShmPlan rata_shm_plan(RataShmReader* s, volatile LONG* wp, uint32_t n, uint32_t wblock, uint32_t sr) {
    RataShmPlan p = { n, 0u, 0u, 0u, RATA_SHM_FADE };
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
            if (s->dry < sr) s->dry += n;
            return p;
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

    p.k       = avail < n ? avail : n;
    p.r       = s->r;
    p.skip    = skip;
    p.fade_in = s->fade_in;
    s->r       += p.k + skip;
    s->fade_in  = s->fade_in + p.k < RATA_SHM_FADE ? s->fade_in + p.k : RATA_SHM_FADE;
    if (p.k < n) {
        s->primed = false;
        s->gap    = true;
        s->dry    = 0u;
    }
    return p;
}

/* Channel ch of that block, every `stride` samples of out; add: onto what is there. False: nothing but silence. */
static inline bool rata_shm_take(RataShmReader* s, const RataShmPlan* p, uint32_t ch, const float* ring, float* out, uint32_t stride, bool add) {
    const uint32_t k = p->k, n = p->n, f = k < RATA_SHM_FADE ? k : RATA_SHM_FADE;
    float last = s->last[ch];
    bool  any  = false;
    if (k == 0u && last == 0.0f) {
        for (uint32_t i = 0; i < n && !add; ++i) out[i * stride] = 0.0f;
        return false;
    }
    for (uint32_t i = 0; i < n; ++i) {
        float v = 0.0f;
        if (i < k) {
            v = ring[(p->r + i) & RATA_SHM_MASK];
            if (p->skip) v += (float)(i + 1u) / (float)k * (ring[(p->r + p->skip + i) & RATA_SHM_MASK] - v);
            if (p->fade_in + i < RATA_SHM_FADE) v *= (float)(p->fade_in + i + 1u) / (float)RATA_SHM_FADE;
            if (k < n && i + f >= k) v *= (float)(k - 1u - i) / (float)f;
        } else if (k == 0u && i < RATA_SHM_FADE) {
            v = last * (float)(RATA_SHM_FADE - 1u - i) / (float)RATA_SHM_FADE;
        }
        any |= v != 0.0f;
        out[i * stride] = add ? out[i * stride] + v : v;
        if (i + 1u == n) s->last[ch] = k < n ? 0.0f : v;
    }
    return any;
}

#endif
