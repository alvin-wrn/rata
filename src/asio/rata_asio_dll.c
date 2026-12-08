#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <avrt.h>
#include <shellapi.h>
#include <olectl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asio/rata_asio_sdk.h"
#include "audio/rata_resample.h"
#include "common/rata_asio_ipc.h"
#include "common/rata_asio_reg.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

#define RATA_ASIO_MAX_CH RATA_SHM_CH
#define RATA_ASIO_PAIRS  (RATA_SHM_CH / 2u)

static HMODULE g_hModule = NULL;
static volatile LONG g_obj_count = 0;

static const GUID kIID_IUnknown_Local = {
    0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};
static const GUID kIID_IClassFactory_Local = {
    0x00000001, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};
static const uint8_t kRataClsidTail[8] = {
    0xA6, 0xF0, 0x81, 0xC3, 0xE5, 0x09, 0x4B, 0x12
};

static bool match_rata_clsid(const GUID* g, uint32_t* out_bus_id)
{
    if (!g) return false;
    if (g->Data1 == 0x9F4C2100u &&
        g->Data3 == 0x4E92u &&
        memcmp(g->Data4, kRataClsidTail, 8) == 0) {
        if (out_bus_id) *out_bus_id = (uint32_t)g->Data2;
        return true;
    }
    return false;
}

#define RATA_ASIO_MAX_BLOCK 2048u
#define RATA_ASIO_TMP       (RATA_ASIO_MAX_BLOCK * 5u + 64u)   /* that block at RATA's rate (192k against 44.1k) */

/* Audio buffers the host was given. They outlive disposeBuffers while a clock thread that does
   not come back from the host still holds them. */
typedef struct AsioBufs {
    volatile LONG refs;
    int32_t       size;
    int32_t       format;                   /* RATA_SHM_INT32 ... */
    void*         in[RATA_ASIO_MAX_CH][2];
    void*         out[RATA_ASIO_MAX_CH][2];
    uint8_t       in_pair[RATA_ASIO_PAIRS], out_pair[RATA_ASIO_PAIRS];  /* the host uses a channel of it */
    int32_t       n_in, n_out;              /* the last channel it uses, + 1 */
} AsioBufs;

typedef struct AsioShm {
    volatile LONG   refs;
    RataShm         m;
} AsioShm;

/* Converters between the host's rate and RATA's, built by the service thread */
typedef struct AsioConv {
    uint32_t shm_sr;
    RataRs*  to[RATA_ASIO_PAIRS];           /* of the pairs the host uses */
    RataRs*  fr[RATA_ASIO_PAIRS];
} AsioConv;

/* Everything one start() .. stop() uses. Its threads keep it alive by themselves, so a stop that
   does not get an answer leaves nothing behind that anybody else touches. */
typedef struct AsioRun {
    volatile LONG refs;
    volatile LONG stop;
    HANDLE        stop_ev, clock;
    DWORD         clock_id;
    HANDLE        service;
    DWORD         service_id;
    AsioShm*      shm;
    AsioBufs*     bufs;
    ASIOCallbacks cb;
    bool          time_info;
    double        sr;
    uint32_t      block;
    RataShm       mine;                     /* the same memory once more, with the rings of this program */
    int           no;                       /* its place among the programs of the bus */
    LONG          token;                    /* in RataShmClient.token while this run has that place */
    HANDLE        ready_ev;                 /* the host has filled its block */
    volatile LONG ready_n, uses_ready;

    volatile LONG pos_seq;                  /* odd while pos / ns are being written */
    uint64_t      pos, ns;                  /* of the last buffer switch */
    volatile LONG late;                     /* blocks the host took too long for, stalls */
    RataShmReader rd;
    AsioConv*     volatile conv_next;       /* service -> clock */
    AsioConv*     volatile conv_old;        /* clock -> service */
    volatile LONG lat_in, lat_out;          /* what the host was told */
    int           unready;                  /* blocks in a row it did not say so */
    float         host_lr[RATA_ASIO_MAX_BLOCK * 2u];
    float         shm_lr[RATA_ASIO_TMP * 2u];
} AsioRun;

typedef struct RataAsioDriver {
    const IASIOVtbl* lpVtbl;
    volatile LONG    ref_count;
    GUID             clsid;
    uint32_t         bus_id;
    char             err_msg[124];
    AsioShm*         shm;
    ASIOSampleRate   sr;
    int32_t          buf_size;
    int32_t          ch_in, ch_out;          /* as the host sees them */
    int32_t          format;
    ASIOCallbacks    callbacks;
    bool             use_time_info;
    AsioBufs*        bufs;
    AsioRun*         run;
} RataAsioDriver;

typedef DWORD (WINAPI *PFN_timeGetTime)(void);
static PFN_timeGetTime g_time_get;           /* the clock ASIO time stamps are counted in on Windows */

static void bufs_release(AsioBufs* b)
{
    if (!b || InterlockedDecrement(&b->refs) > 0) return;
    for (uint32_t ch = 0; ch < RATA_ASIO_MAX_CH; ++ch) {
        for (int k = 0; k < 2; ++k) { free(b->in[ch][k]); free(b->out[ch][k]); }
    }
    free(b);
}

static void shm_release(AsioShm* s)
{
    if (!s || InterlockedDecrement(&s->refs) > 0) return;
    rata_shm_close(&s->m);
    free(s);
}

static void conv_free(AsioConv* c)
{
    if (!c) return;
    for (uint32_t q = 0; q < RATA_ASIO_PAIRS; ++q) {
        if (c->to[q]) rata_rs_destroy(c->to[q]);
        if (c->fr[q]) rata_rs_destroy(c->fr[q]);
    }
    free(c);
}

static void run_release(AsioRun* r)
{
    if (!r || InterlockedDecrement(&r->refs) > 0) return;
    conv_free(r->conv_next);
    conv_free(r->conv_old);
    rata_shm_close(&r->mine);
    bufs_release(r->bufs);
    shm_release(r->shm);
    if (r->ready_ev) CloseHandle(r->ready_ev);
    if (r->clock)   CloseHandle(r->clock);
    if (r->service) CloseHandle(r->service);
    if (r->stop_ev) CloseHandle(r->stop_ev);
    free(r);
    InterlockedDecrement(&g_obj_count);
}

static uint32_t shm_rate(RataAsioBusShm* p)
{
    LONG sr = rata_shm_get(&p->sample_rate);
    return (sr >= 8000 && sr <= 384000) ? (uint32_t)sr : 48000u;
}

static uint32_t shm_block(RataAsioBusShm* p)
{
    LONG b = rata_shm_get(&p->buffer_samples);
    return (b >= 32 && b <= (LONG)RATA_ASIO_MAX_BLOCK) ? (uint32_t)b : 64u;
}

static int32_t format_of(RataAsioBusShm* p)
{
    LONG f = rata_shm_get(&p->format);
    return f > 0 && f < RATA_SHM_FORMATS ? (int32_t)f : RATA_SHM_INT32;
}

/* ---- the programs of a bus ------------------------------------------------------------------- */

/* Process ids are multiples of 4: the two low bits tell apart drivers of the same program */
static bool client_gone(RataShmClient* c, LONG token)
{
    if (rata_shm_age(&c->hb_tick) > RATA_SHM_OWNER_MS) return true;
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)token & ~3u);
    if (!h) return GetLastError() == ERROR_INVALID_PARAMETER;    /* no such process */
    bool dead = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
    CloseHandle(h);
    return dead;
}

static RataShmClient* client_of(AsioRun* r) { return &r->shm->m.p->client[r->no]; }

static void bus_sign(AsioRun* r)
{
    RataShmClient* c = client_of(r);
    InterlockedExchange(&c->hb_tick, (LONG)GetTickCount());
    InterlockedExchange(&c->block, (LONG)r->block);
    InterlockedExchange(&c->ch, (LONG)r->bufs->n_out);
    InterlockedExchange(&c->late, rata_shm_get(&r->late));
    InterlockedExchange(&c->rate, (LONG)(r->sr + 0.5));
}

static bool place_take(AsioRun* r, int no)
{
    RataShmClient* c = &r->shm->m.p->client[no];
    LONG cur = rata_shm_get(&c->token);
    if (cur != 0 && !client_gone(c, cur)) return false;
    InterlockedExchange(&c->hb_tick, (LONG)GetTickCount());
    if (InterlockedCompareExchange(&c->token, r->token, cur) != cur) return false;
    InterlockedExchange(&c->rate, 0);
    r->no = no;
    return true;
}

static void bus_leave(AsioRun* r)
{
    RataShmClient* c = client_of(r);
    if (rata_shm_get(&c->token) != r->token) return;
    InterlockedExchange(&c->rate, 0);
    InterlockedExchange(&c->ch, 0);
    InterlockedCompareExchange(&c->token, 0, r->token);
}

/* NULL, or why this run has no place on the bus */
static const char* bus_claim(AsioRun* r)
{
    RataAsioBusShm* p = r->shm->m.p;
    bool took = false;
    if (rata_shm_get(&p->exclusive)) {
        for (uint32_t i = 0; i < RATA_SHM_CLIENTS; ++i) {
            LONG t = rata_shm_get(&p->client[i].token);
            if (t != 0 && !client_gone(&p->client[i], t)) return "This RATA bus is in use by another program";
        }
        took = place_take(r, 0);                                /* two at once: one of them gets it */
        if (!took) return "This RATA bus is in use by another program";
    }
    for (uint32_t i = 0; i < RATA_SHM_CLIENTS && !took; ++i) took = place_take(r, (int)i);
    if (!took) return "Too many programs are using this RATA bus";

    const uint32_t n = (uint32_t)r->bufs->n_out;
    if (!rata_shm_open(p->bus_id, false, &r->mine) || !rata_shm_open_client(&r->mine, (uint32_t)r->no) || !rata_shm_commit(r->mine.fr, n) ||
        !rata_shm_commit(r->mine.to, (uint32_t)r->bufs->n_in)) {
        bus_leave(r);
        return "Not enough memory for the channels of this RATA bus";
    }
    memset(r->mine.fr, 0, (size_t)n * RATA_SHM_LINE);           /* what the program before it left */
    RataShmClient* c = client_of(r);
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, path, MAX_PATH - 1);
    const wchar_t* file = wcsrchr(path, L'\\');
    char name[sizeof(c->prog)] = "";
    if (WideCharToMultiByte(CP_UTF8, 0, file ? file + 1 : path, -1, name, (int)sizeof(name), NULL, NULL) <= 0) name[0] = '\0';
    memcpy(c->prog, name, sizeof(name));
    bus_sign(r);
    return NULL;
}

/* ---- latency --------------------------------------------------------------------------------- */

/* Samples of the host between the sound and its buffers, RATA and its devices included */
static void calc_latency(RataAsioBusShm* p, AsioRun* r, double sr, uint32_t block, int32_t* in, int32_t* out)
{
    double shm_sr = p ? (double)shm_rate(p) : sr;
    double wait   = 0.0015 * shm_sr + (p ? (double)shm_block(p) : 0.0);       /* frames of RATA in the bridge */
    LONG   lv     = r ? rata_shm_get(&r->rd.level) : 0;
    if (lv > 0 && p) wait = (double)lv + 0.5 * (double)shm_block(p);
    double conv   = fabs(shm_sr - sr) > 0.5 ? 32.0 / (shm_sr < sr ? shm_sr : sr) : 0.0;
    double in_us  = p ? (double)rata_shm_get(&p->rata_in_us)  : 0.0;
    double out_us = p ? (double)rata_shm_get(&p->rata_out_us) : 0.0;
    *in  = (int32_t)(block + sr * (wait / shm_sr + conv + in_us * 1e-6) + 0.5);
    *out = (int32_t)(sr * (conv + out_us * 1e-6) + 0.5);         /* RATA has the block as soon as it is written */
}

/* ---- service thread: builds converters and talks to the host outside its audio --------------- */

static bool host_takes(AsioRun* r, int32_t selector)
{
    return r->cb.asioMessage && !rata_shm_get(&r->stop) &&
           r->cb.asioMessage(kAsioSelectorSupported, selector, NULL, NULL) == 1;
}

static void host_tell(AsioRun* r, int32_t selector)
{
    if (host_takes(r, selector) && !rata_shm_get(&r->stop)) r->cb.asioMessage(selector, 0, NULL, NULL);
}

static void service_loop(AsioRun* r)
{
    RataAsioBusShm* p = r->shm->m.p;
    LONG     rev = rata_shm_get(&p->rev);
    uint32_t made_sr = (uint32_t)(r->sr + 0.5);                 /* equal rates need no converter */
    LONG     told_late = 0;
    int32_t  prev_in = 0, prev_out = 0;
    int      tick = 0;

    do {
        conv_free((AsioConv*)InterlockedExchangePointer((PVOID volatile*)&r->conv_old, NULL));
        uint32_t sr = shm_rate(p);
        if (sr != made_sr) {
            AsioConv* c = NULL;
            if (fabs((double)sr - r->sr) > 0.5) {
                c = (AsioConv*)calloc(1, sizeof(*c));
                if (c) {
                    bool ok = true;
                    c->shm_sr = sr;
                    for (uint32_t q = 0; q < RATA_ASIO_PAIRS; ++q) {
                        if (r->bufs->in_pair[q])  ok = (c->to[q] = rata_rs_create((double)sr, r->sr, RATA_ASIO_TMP)) != NULL && ok;
                        if (r->bufs->out_pair[q]) ok = (c->fr[q] = rata_rs_create(r->sr, (double)sr, RATA_ASIO_MAX_BLOCK)) != NULL && ok;
                    }
                    if (!ok) { conv_free(c); c = NULL; }
                }
            }
            if (c) conv_free((AsioConv*)InterlockedExchangePointer((PVOID volatile*)&r->conv_next, c));
            made_sr = sr;
        }
        if (++tick % 20 == 0) {                                 /* once a second */
            LONG now = rata_shm_get(&p->rev);
            if (now != rev) {                                   /* other channels, block or format in RATA */
                rev = now;
                host_tell(r, kAsioResetRequest);
            }
            int32_t in, out;
            calc_latency(p, r, r->sr, r->block, &in, &out);
            LONG ti = rata_shm_get(&r->lat_in), to = rata_shm_get(&r->lat_out);
            int32_t tol = (int32_t)(0.002 * r->sr);
            bool moved  = labs((long)in - ti) > tol || labs((long)out - to) > tol;
            bool steady = labs((long)in - prev_in) < tol && labs((long)out - prev_out) < tol;
            if (moved && steady) {
                InterlockedExchange(&r->lat_in, in);
                InterlockedExchange(&r->lat_out, out);
                host_tell(r, kAsioLatenciesChanged);
            }
            prev_in  = in;
            prev_out = out;
            LONG late = rata_shm_get(&r->late);
            if (late != told_late) {
                told_late = late;
                host_tell(r, kAsioOverload);
            }
        }
    } while (WaitForSingleObject(r->stop_ev, 50) == WAIT_TIMEOUT);
}

static DWORD WINAPI service_proc(LPVOID param)
{
    AsioRun* r = (AsioRun*)param;
    service_loop(r);
    run_release(r);
    FreeLibraryAndExitThread(g_hModule, 0);
}

/* ---- clock thread ---------------------------------------------------------------------------- */

/* One channel of the host's block, every second sample of lr */
static void host_put(void* buf, int32_t format, const float* lr, uint32_t n)
{
    if (format == RATA_SHM_FLOAT32) {
        float* d = (float*)buf;
        for (uint32_t i = 0; i < n; ++i) d[i] = lr[i * 2u];
        return;
    }
    for (uint32_t i = 0; i < n; ++i) {
        double v = lr[i * 2u];
        if (v >  1.0) v =  1.0;
        if (v < -1.0) v = -1.0;
        if (format == RATA_SHM_INT24) {
            int32_t  x = (int32_t)lrint(v * 8388607.0);
            uint8_t* d = (uint8_t*)buf + i * 3u;
            d[0] = (uint8_t)x; d[1] = (uint8_t)(x >> 8); d[2] = (uint8_t)(x >> 16);
        } else {
            ((int32_t*)buf)[i] = (int32_t)(v * 2147483647.0);
        }
    }
}

static void host_get(const void* buf, int32_t format, float* lr, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) {
        float v = 0.0f;
        if (!buf) v = 0.0f;
        else if (format == RATA_SHM_FLOAT32) v = ((const float*)buf)[i];
        else if (format == RATA_SHM_INT24) {
            const uint8_t* d = (const uint8_t*)buf + i * 3u;
            v = (float)((double)(int32_t)((uint32_t)d[0] << 8 | (uint32_t)d[1] << 16 | (uint32_t)d[2] << 24) / 2147483648.0);
        } else v = (float)((double)((const int32_t*)buf)[i] / 2147483648.0);
        lr[i * 2u] = v;
    }
}

/* until: seconds it may take. Hosts that fill the block in a thread of their own say when it is ready. */
static void host_wait(AsioRun* r, LONG was, double until)
{
    if (!rata_shm_get(&r->uses_ready) || rata_shm_get(&r->ready_n) != was) { r->unready = 0; return; }
    WaitForSingleObject(r->ready_ev, (DWORD)(until * 1000.0) + 1u);
    if (rata_shm_get(&r->ready_n) != was) { r->unready = 0; return; }
    if (++r->unready >= 20) { r->unready = 0; InterlockedExchange(&r->uses_ready, 0); }      /* it only asked once */
}

static void process_block(AsioRun* r, AsioConv** conv, uint32_t idx, bool* was_in)
{
    RataAsioBusShm* p  = r->shm->m.p;
    RataShmClient*  me = client_of(r);
    const AsioBufs* bf = r->bufs;
    AsioConv* nc = (AsioConv*)InterlockedExchangePointer((PVOID volatile*)&r->conv_next, NULL);
    if (nc) {
        InterlockedExchangePointer((PVOID volatile*)&r->conv_old, *conv);   /* empty: one is built at a time */
        *conv = nc;
    }
    const uint32_t n = r->block, sr = (uint32_t)(r->sr + 0.5), ssr = shm_rate(p);
    AsioConv* c = (sr != ssr && *conv && (*conv)->shm_sr == ssr) ? *conv : NULL;
    const bool ready = sr == ssr || c != NULL;

    /* Another program may have taken its place while this one slept: silence until it is free */
    bool in = rata_shm_get(&me->token) == r->token;
    if (!in && rata_shm_get(&me->token) == 0) in = place_take(r, r->no);
    if (in) bus_sign(r);
    if (in && !*was_in) rata_shm_restart(&r->rd);
    *was_in = in;

    const bool     live = in && ready && rata_shm_age(&p->rata_hb_tick) < RATA_SHM_HB_MS;
    const double   step = (double)ssr / r->sr;
    uint32_t       need = n;
    RataShmPlan    plan;
    if (!live) {
        rata_shm_restart(&r->rd);
    } else {
        for (uint32_t q = 0; c && q < RATA_ASIO_PAIRS; ++q) if (c->to[q]) { need = rata_rs_need(c->to[q], n, step); break; }   /* all of them the same */
        if (need > RATA_ASIO_TMP) need = RATA_ASIO_TMP;
        if (need > 0u) plan = rata_shm_plan(&r->rd, &p->to_wp, need, shm_block(p), ssr);
    }
    for (uint32_t q = 0; q < RATA_ASIO_PAIRS; ++q) {
        if (!bf->in_pair[q]) continue;
        float* lr = c ? r->shm_lr : r->host_lr;
        for (uint32_t k = 0; k < 2u && live && need > 0u; ++k) {
            const uint32_t ch = 2u * q + k;
            if (ch < (uint32_t)bf->n_in) rata_shm_take(&r->rd, &plan, ch, r->mine.to + (size_t)ch * RATA_SHM_RING, lr + k, 2u, false);
            else for (uint32_t i = 0; i < need; ++i) lr[i * 2u + k] = 0.0f;
        }
        if (!live) {
            memset(r->host_lr, 0, n * 2u * sizeof(float));
        } else if (c) {
            if (need > 0u) rata_rs_feed(c->to[q], r->shm_lr, need);
            uint32_t got = rata_rs_run(c->to[q], r->host_lr, n, step);
            if (got < n) memset(r->host_lr + got * 2u, 0, (n - got) * 2u * sizeof(float));
        }
        for (uint32_t k = 0; k < 2u; ++k) if (bf->in[2u * q + k][idx]) host_put(bf->in[2u * q + k][idx], bf->format, r->host_lr + k, n);
    }

    const LONG was = rata_shm_get(&r->ready_n);
    ResetEvent(r->ready_ev);
    if (r->time_info && r->cb.bufferSwitchTimeInfo) {
        ASIOTime tm;
        memset(&tm, 0, sizeof(tm));
        tm.timeInfo.speed             = 1.0;
        tm.timeInfo.systemTime.hi     = (uint32_t)(r->ns >> 32);
        tm.timeInfo.systemTime.lo     = (uint32_t)(r->ns & 0xFFFFFFFFu);
        tm.timeInfo.samplePosition.hi = (uint32_t)(r->pos >> 32);
        tm.timeInfo.samplePosition.lo = (uint32_t)(r->pos & 0xFFFFFFFFu);
        tm.timeInfo.sampleRate        = r->sr;
        tm.timeInfo.flags             = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
        r->cb.bufferSwitchTimeInfo(&tm, (int32_t)idx, ASIOTrue);
    } else if (r->cb.bufferSwitch) {
        r->cb.bufferSwitch((int32_t)idx, ASIOTrue);
    }
    if (bf->n_out == 0 || rata_shm_get(&r->stop)) return;
    host_wait(r, was, 0.8 * (double)n / r->sr);

    if (!ready || rata_shm_get(&me->token) != r->token) return;      /* also after a stop during the host's turn */
    const uint32_t w = (uint32_t)rata_shm_get(&me->wp);
    uint32_t       m = n;
    for (uint32_t q = 0; q < RATA_ASIO_PAIRS; ++q) {
        if (!bf->out_pair[q]) continue;
        const float* lr = r->host_lr;
        for (uint32_t k = 0; k < 2u; ++k) host_get(bf->out[2u * q + k][idx], bf->format, r->host_lr + k, n);
        if (c) {
            rata_rs_feed(c->fr[q], r->host_lr, n);
            m  = rata_rs_run(c->fr[q], r->shm_lr, RATA_ASIO_TMP, r->sr / (double)ssr);
            lr = r->shm_lr;
        }
        for (uint32_t k = 0; k < 2u; ++k) if (bf->out[2u * q + k][idx]) rata_shm_put(r->mine.fr + (size_t)(2u * q + k) * RATA_SHM_RING, w, lr + k, 2u, m);
    }
    InterlockedExchange(&me->wp, (LONG)(w + m));
}

static void clock_loop(AsioRun* r)
{
    DWORD  tidx = 0;
    HANDLE avrt  = AvSetMmThreadCharacteristicsW(L"Pro Audio", &tidx);
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    const double hz = (double)q.QuadPart, dur = (double)r->block / r->sr;       /* seconds per block */
    QueryPerformanceCounter(&q);
    const int64_t q0 = q.QuadPart;
    double   t0 = 0.0, off = 0.0;                               /* start of block 0; system time minus ours, s */
    uint64_t blocks = 0;
    bool     have_off = false, was_in = true;
    AsioConv* conv = NULL;

    while (!rata_shm_get(&r->stop)) {
        QueryPerformanceCounter(&q);
        double now = (double)(q.QuadPart - q0) / hz;
        double due = t0 + (double)(blocks + 1u) * dur;
        if (now < due) {
            HANDLE waits[2] = { r->stop_ev, timer };
            LARGE_INTEGER rel;
            rel.QuadPart = -(LONGLONG)((due - now) * 1e7) - 1;
            if (timer && SetWaitableTimer(timer, &rel, 0, NULL, NULL, FALSE)) WaitForMultipleObjects(2, waits, FALSE, 200);
            else WaitForSingleObject(r->stop_ev, 1);
            continue;
        }
        if (now - due > 0.04) {                                 /* too late to catch up: go on from here */
            t0 += now - due;
            due = now;
            InterlockedIncrement(&r->late);
        }
        /* Time stamps: when the block was due, evenly, in the clock hosts compare them with */
        if (g_time_get) {
            double o = (double)g_time_get() * 1e-3 - now;
            if (!have_off || fabs(o - off) > 0.1) off = o;
            else                                  off += 0.002 * (o - off);
            have_off = true;
        }
        InterlockedIncrement(&r->pos_seq);
        r->pos = blocks * r->block;
        r->ns  = (uint64_t)((due + off) * 1e9);
        InterlockedIncrement(&r->pos_seq);

        process_block(r, &conv, (uint32_t)(blocks & 1u), &was_in);
        blocks++;
        QueryPerformanceCounter(&q);
        if ((double)(q.QuadPart - q0) / hz - now > dur) InterlockedIncrement(&r->late);
    }
    conv_free(conv);
    if (timer) CloseHandle(timer);
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
}

static DWORD WINAPI clock_proc(LPVOID param)
{
    AsioRun* r = (AsioRun*)param;
    clock_loop(r);
    run_release(r);
    FreeLibraryAndExitThread(g_hModule, 0);
}

/* The thread keeps the run and this DLL loaded until it is out of both */
static HANDLE run_thread(AsioRun* r, LPTHREAD_START_ROUTINE fn, DWORD* id)
{
    HMODULE self = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void*)&g_hModule, &self)) return NULL;
    InterlockedIncrement(&r->refs);
    HANDLE h = CreateThread(NULL, 0, fn, r, 0, id);
    if (!h) {
        InterlockedDecrement(&r->refs);
        FreeLibrary(self);
    }
    return h;
}

/* ---- IASIO ----------------------------------------------------------------------------------- */

static HRESULT STDMETHODCALLTYPE drv_QueryInterface(void* This, REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (memcmp(riid, &kIID_IUnknown_Local, sizeof(GUID)) == 0 ||
        memcmp(riid, &d->clsid, sizeof(GUID)) == 0) {
        *ppv = This;
        ((IASIO*)This)->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE drv_AddRef(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    return (ULONG)InterlockedIncrement(&d->ref_count);
}

static ASIOError ASIO_METHOD drv_stop(void* This);

static ULONG STDMETHODCALLTYPE drv_Release(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    ULONG n = (ULONG)InterlockedDecrement(&d->ref_count);
    if (n == 0) {
        drv_stop(This);
        bufs_release(d->bufs);
        shm_release(d->shm);
        free(d);
        InterlockedDecrement(&g_obj_count);
    }
    return n;
}

/* What the host is told about the bus: stays while it has buffers */
static void look_at_bus(RataAsioDriver* d)
{
    if (!d->shm || d->bufs) return;
    d->ch_in  = (int32_t)rata_shm_channels(&d->shm->m.p->ch_to);
    d->ch_out = (int32_t)rata_shm_channels(&d->shm->m.p->ch_from);
    d->format = format_of(d->shm->m.p);
}

/* The block to propose, and the only one when the bus has its own */
static int32_t host_block(RataAsioBusShm* p)
{
    LONG b = rata_shm_get(&p->buffer);
    return b >= 32 && b <= (LONG)RATA_ASIO_MAX_BLOCK ? (int32_t)b : (int32_t)shm_block(p);
}

static ASIOBool ASIO_METHOD drv_init(void* This, void* sysHandle)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    (void)sysHandle;
    if (d->shm) return ASIOTrue;
    if (!g_time_get) {
        HMODULE wm = LoadLibraryW(L"winmm.dll");                /* stays loaded */
        if (wm) g_time_get = (PFN_timeGetTime)(void*)GetProcAddress(wm, "timeGetTime");
    }
    AsioShm* s = (AsioShm*)calloc(1, sizeof(*s));
    if (s) {
        s->refs = 1;
        rata_shm_open(d->bus_id, false, &s->m);
    }
    if (!s || !s->m.p) {
        free(s);
        snprintf(d->err_msg, sizeof(d->err_msg), "The RATA bus could not be opened");
        return ASIOFalse;
    }
    d->shm      = s;
    look_at_bus(d);
    d->sr       = (double)shm_rate(s->m.p);
    d->buf_size = host_block(s->m.p);
    return ASIOTrue;
}

static void ASIO_METHOD drv_getDriverName(void* This, char* name)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!name) return;
    if (d->shm && d->shm->m.p->bus_name[0]) {
        snprintf(name, 32, "%.31s", d->shm->m.p->bus_name);
    } else if (d->bus_id == 0u) {
        snprintf(name, 32, "RATA Default");
    } else {
        snprintf(name, 32, "RATA Bus %u", (unsigned)d->bus_id);
    }
}

static int32_t ASIO_METHOD drv_getDriverVersion(void* This)
{
    (void)This;
    return 4;
}

static void ASIO_METHOD drv_getErrorMessage(void* This, char* str)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (str) snprintf(str, 124, "%s", d->err_msg[0] ? d->err_msg : "No error");
}

static ASIOError ASIO_METHOD drv_getChannels(void* This, int32_t* numIn, int32_t* numOut)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    look_at_bus(d);
    if (numIn)  *numIn  = d->ch_in;
    if (numOut) *numOut = d->ch_out;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getLatencies(void* This, int32_t* inLat, int32_t* outLat)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t in, out;
    calc_latency(d->shm ? d->shm->m.p : NULL, d->run, d->sr, (uint32_t)d->buf_size, &in, &out);
    if (d->run) {
        InterlockedExchange(&d->run->lat_in, in);
        InterlockedExchange(&d->run->lat_out, out);
    }
    if (inLat)  *inLat  = in;
    if (outLat) *outLat = out;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getBufferSize(void* This, int32_t* minSz, int32_t* maxSz, int32_t* prefSz, int32_t* gran)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    const int32_t pref = d->shm ? host_block(d->shm->m.p) : d->buf_size;
    const bool    only = d->shm && rata_shm_get(&d->shm->m.p->buffer) >= 32;
    if (minSz)  *minSz  = only ? pref : 32;
    if (maxSz)  *maxSz  = only ? pref : (int32_t)RATA_ASIO_MAX_BLOCK;
    if (prefSz) *prefSz = pref;
    if (gran)   *gran   = only ? 0 : 32;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_canSampleRate(void* This, ASIOSampleRate sr)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (d->shm && rata_shm_get(&d->shm->m.p->rate_lock)) return fabs(sr - (double)shm_rate(d->shm->m.p)) < 1.0 ? ASE_OK : ASE_NoClock;
    static const double kRates[6] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
    for (int i = 0; i < 6; ++i) {
        if (fabs(sr - kRates[i]) < 1.0) return ASE_OK;
    }
    return ASE_NoClock;
}

static ASIOError ASIO_METHOD drv_getSampleRate(void* This, ASIOSampleRate* sr)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (d->shm && !d->run && rata_shm_get(&d->shm->m.p->rate_lock)) d->sr = (double)shm_rate(d->shm->m.p);
    if (sr) *sr = d->sr;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_start(void* This);

static ASIOError ASIO_METHOD drv_setSampleRate(void* This, ASIOSampleRate sr)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (drv_canSampleRate(This, sr) != ASE_OK) return ASE_NoClock;
    if (fabs(d->sr - sr) < 0.5) return ASE_OK;
    bool running = d->run != NULL;
    if (running) drv_stop(This);
    d->sr = sr;
    return running ? drv_start(This) : ASE_OK;
}

static ASIOError ASIO_METHOD drv_getClockSources(void* This, ASIOClockSource* clocks, int32_t* numSources)
{
    (void)This;
    if (clocks && numSources && *numSources > 0) {
        clocks[0].index = 0;
        clocks[0].associatedChannel = -1;
        clocks[0].associatedGroup = -1;
        clocks[0].isCurrentSource = ASIOTrue;
        snprintf(clocks[0].name, 32, "RATA Shared Clock");
        *numSources = 1;
    } else if (numSources) {
        *numSources = 1;
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_setClockSource(void* This, int32_t ref)
{
    (void)This;
    return (ref == 0) ? ASE_OK : ASE_InvalidParameter;
}

/* Position and time of the last buffer switch, as a pair */
static ASIOError ASIO_METHOD drv_getSamplePosition(void* This, ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    AsioRun* r = d->run;
    if (!r) return ASE_SPNotAdvancing;
    uint64_t pos, ns;
    LONG a, b;
    do {
        a   = rata_shm_get(&r->pos_seq);
        pos = r->pos;
        ns  = r->ns;
        b   = rata_shm_get(&r->pos_seq);
    } while (a != b || (a & 1));
    if (sPos) {
        sPos->hi = (uint32_t)(pos >> 32);
        sPos->lo = (uint32_t)(pos & 0xFFFFFFFFu);
    }
    if (tStamp) {
        tStamp->hi = (uint32_t)(ns >> 32);
        tStamp->lo = (uint32_t)(ns & 0xFFFFFFFFu);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getChannelInfo(void* This, ASIOChannelInfo* info)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    look_at_bus(d);
    if (!info) return ASE_InvalidParameter;
    const int32_t n = info->isInput ? d->ch_in : d->ch_out, c = info->channel;
    if (c < 0 || c >= n) return ASE_InvalidParameter;
    static const int32_t kType[RATA_SHM_FORMATS] = { ASIOSTInt32LSB, ASIOSTFloat32LSB, ASIOSTInt24LSB };
    const char* io  = info->isInput ? "In" : "Out";
    const char* own = d->shm && rata_shm_get(&d->shm->m.p->names) ? d->shm->m.p->ch_name[info->isInput ? 0 : 1][c] : "";
    info->channelGroup = 0;
    info->type     = kType[d->format];
    info->isActive = d->bufs && (info->isInput ? d->bufs->in[c][0] : d->bufs->out[c][0]) ? ASIOTrue : ASIOFalse;
    if (own[0])      snprintf(info->name, 32, "%.31s", own);
    else if (n == 1) snprintf(info->name, 32, "RATA %s Mono", io);
    else if (n == 2) snprintf(info->name, 32, "RATA %s %s", io, c == 0 ? "L" : "R");
    else             snprintf(info->name, 32, "RATA %s %d", io, (int)c + 1);
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_disposeBuffers(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!d->bufs) return ASE_InvalidMode;
    drv_stop(This);
    bufs_release(d->bufs);
    d->bufs = NULL;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_createBuffers(void* This, ASIOBufferInfo* infos, int32_t numChannels,
                                               int32_t bufferSize, ASIOCallbacks* callbacks)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!d->shm) return ASE_NotPresent;
    if (!infos || !callbacks || numChannels < 1 || bufferSize < 32 || bufferSize > (int32_t)RATA_ASIO_MAX_BLOCK) return ASE_InvalidParameter;
    LONG only = rata_shm_get(&d->shm->m.p->buffer);
    if (only >= 32 && bufferSize != (int32_t)only) return ASE_InvalidMode;
    for (int32_t i = 0; i < numChannels; ++i) {
        if (infos[i].channelNum < 0 || infos[i].channelNum >= (infos[i].isInput ? d->ch_in : d->ch_out)) return ASE_InvalidParameter;
    }
    if (d->bufs) drv_disposeBuffers(This);

    AsioBufs* b = (AsioBufs*)calloc(1, sizeof(*b));
    if (!b) return ASE_NoMemory;
    b->refs = 1;
    b->size   = bufferSize;
    b->format = d->format;
    for (int32_t i = 0; i < numChannels; ++i) {
        const int32_t ch  = infos[i].channelNum;
        void**        dst = infos[i].isInput ? b->in[ch] : b->out[ch];
        int32_t*      top = infos[i].isInput ? &b->n_in : &b->n_out;
        (infos[i].isInput ? b->in_pair : b->out_pair)[ch / 2] = 1u;
        if (ch >= *top) *top = ch + 1;
        for (int k = 0; k < 2; ++k) {
            if (!dst[k]) dst[k] = calloc((size_t)bufferSize, sizeof(int32_t));
            if (!dst[k]) { bufs_release(b); return ASE_NoMemory; }
            infos[i].buffers[k] = dst[k];
        }
    }
    d->bufs          = b;
    d->buf_size      = bufferSize;
    d->callbacks     = *callbacks;
    d->use_time_info = callbacks->asioMessage && callbacks->asioMessage(kAsioSupportsTimeInfo, 0, NULL, NULL) == 1;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_start(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!d->bufs || !d->shm) return ASE_InvalidMode;
    if (d->run) return ASE_OK;

    static volatile LONG s_count;
    AsioRun* r = (AsioRun*)calloc(1, sizeof(*r));
    if (!r) return ASE_NoMemory;
    InterlockedIncrement(&g_obj_count);
    r->refs      = 1;
    r->stop_ev   = CreateEventW(NULL, TRUE, FALSE, NULL);
    r->ready_ev  = CreateEventW(NULL, TRUE, FALSE, NULL);
    r->shm       = d->shm;
    r->bufs      = d->bufs;
    InterlockedIncrement(&r->shm->refs);
    InterlockedIncrement(&r->bufs->refs);
    r->cb        = d->callbacks;
    r->time_info = d->use_time_info;
    r->sr        = floor(d->sr + 0.5);
    r->block     = (uint32_t)d->bufs->size;
    r->token     = (LONG)((GetCurrentProcessId() & ~3u) | ((DWORD)InterlockedIncrement(&s_count) & 3u));
    int32_t in, out;
    calc_latency(r->shm->m.p, NULL, r->sr, r->block, &in, &out);
    r->lat_in    = in;
    r->lat_out   = out;

    const char* why = bus_claim(r);
    if (why) {
        snprintf(d->err_msg, sizeof(d->err_msg), "%s", why);
        run_release(r);
        return ASE_HWMalfunction;
    }
    if (r->stop_ev && r->ready_ev) r->clock = run_thread(r, clock_proc, &r->clock_id);
    if (!r->clock) {
        bus_leave(r);
        run_release(r);
        snprintf(d->err_msg, sizeof(d->err_msg), "Failed to start ASIO clock thread");
        return ASE_HWMalfunction;
    }
    r->service = run_thread(r, service_proc, &r->service_id);
    d->run = r;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_stop(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    AsioRun* r = d->run;
    if (!r) return ASE_OK;
    d->run = NULL;
    InterlockedExchange(&r->stop, 1);
    SetEvent(r->stop_ev);
    SetEvent(r->ready_ev);
    DWORD me = GetCurrentThreadId();
    /* Called from the host's own buffer switch or message: that thread leaves when it returns */
    if (me != r->clock_id) {
        WaitForSingleObject(r->clock, 3000);
        if (r->service && me != r->service_id) WaitForSingleObject(r->service, 300);
    }
    bus_leave(r);
    run_release(r);
    return ASE_OK;
}

/* RATA is the control panel: it shows this bus */
static ASIOError ASIO_METHOD drv_controlPanel(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    HWND w = FindWindowW(L"RataMainWndClass", NULL);
    if (w) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(w, RegisterWindowMessageW(RATA_SHM_PANEL_MSG), (WPARAM)d->bus_id, 0);
        return ASE_OK;
    }
    wchar_t path[MAX_PATH] = L"";
    DWORD   len   = GetModuleFileNameW(g_hModule, path, MAX_PATH);
    wchar_t* file = len > 0 && len < MAX_PATH ? wcsrchr(path, L'\\') : NULL;
    if (!file || (size_t)(file + 1 - path) + 9u > MAX_PATH) return ASE_NotPresent;
    wcscpy(file + 1, L"rata.exe");
    return (INT_PTR)ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL) > 32 ? ASE_OK : ASE_NotPresent;
}

static ASIOError ASIO_METHOD drv_future(void* This, int32_t selector, void* opt)
{
    (void)This; (void)opt;
    if (selector == kAsioCanTimeInfo || selector == kAsioCanReportOverload) return ASE_SUCCESS;
    return ASE_InvalidParameter;
}

static ASIOError ASIO_METHOD drv_outputReady(void* This)
{
    AsioRun* r = ((RataAsioDriver*)This)->run;
    if (r) {
        InterlockedIncrement(&r->ready_n);
        InterlockedExchange(&r->uses_ready, 1);
        SetEvent(r->ready_ev);
    }
    return ASE_OK;
}

static const IASIOVtbl kRataAsioVtbl = {
    drv_QueryInterface,
    drv_AddRef,
    drv_Release,
    drv_init,
    drv_getDriverName,
    drv_getDriverVersion,
    drv_getErrorMessage,
    drv_start,
    drv_stop,
    drv_getChannels,
    drv_getLatencies,
    drv_getBufferSize,
    drv_canSampleRate,
    drv_getSampleRate,
    drv_setSampleRate,
    drv_getClockSources,
    drv_setClockSource,
    drv_getSamplePosition,
    drv_getChannelInfo,
    drv_createBuffers,
    drv_disposeBuffers,
    drv_controlPanel,
    drv_future,
    drv_outputReady
};

typedef struct RataAsioFactory {
    const IClassFactoryVtbl* lpVtbl;
    volatile LONG            ref_count;
    GUID                     clsid;
    uint32_t                 bus_id;
} RataAsioFactory;

static HRESULT STDMETHODCALLTYPE cf_QueryInterface(IClassFactory* This, REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    if (memcmp(riid, &kIID_IUnknown_Local, sizeof(GUID)) == 0 ||
        memcmp(riid, &kIID_IClassFactory_Local, sizeof(GUID)) == 0) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE cf_AddRef(IClassFactory* This)
{
    RataAsioFactory* f = (RataAsioFactory*)This;
    return (ULONG)InterlockedIncrement(&f->ref_count);
}

static ULONG STDMETHODCALLTYPE cf_Release(IClassFactory* This)
{
    RataAsioFactory* f = (RataAsioFactory*)This;
    ULONG r = (ULONG)InterlockedDecrement(&f->ref_count);
    if (r == 0) {
        free(f);
        InterlockedDecrement(&g_obj_count);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE cf_CreateInstance(IClassFactory* This, IUnknown* pUnkOuter, REFIID riid, void** ppv)
{
    RataAsioFactory* f = (RataAsioFactory*)This;
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    RataAsioDriver* d = (RataAsioDriver*)calloc(1, sizeof(RataAsioDriver));
    if (!d) return E_OUTOFMEMORY;
    d->lpVtbl     = &kRataAsioVtbl;
    d->ref_count  = 1;
    d->clsid      = f->clsid;
    d->bus_id     = f->bus_id;
    d->sr         = 48000.0;
    d->buf_size   = 64;
    d->ch_in      = 2;
    d->ch_out     = 2;
    InterlockedIncrement(&g_obj_count);
    HRESULT hr = d->lpVtbl->QueryInterface(d, riid, ppv);
    d->lpVtbl->Release(d);
    return hr;
}

static HRESULT STDMETHODCALLTYPE cf_LockServer(IClassFactory* This, BOOL fLock)
{
    (void)This;
    if (fLock) InterlockedIncrement(&g_obj_count);
    else       InterlockedDecrement(&g_obj_count);
    return S_OK;
}

static const IClassFactoryVtbl kRataFactoryVtbl = {
    cf_QueryInterface,
    cf_AddRef,
    cf_Release,
    cf_CreateInstance,
    cf_LockServer
};

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv)
{
    if (!ppv) return E_POINTER;
    uint32_t bus_id = 0;
    if (!match_rata_clsid(rclsid, &bus_id)) {
        *ppv = NULL;
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    RataAsioFactory* f = (RataAsioFactory*)calloc(1, sizeof(RataAsioFactory));
    if (!f) return E_OUTOFMEMORY;
    f->lpVtbl    = &kRataFactoryVtbl;
    f->ref_count = 1;
    f->clsid     = *rclsid;
    f->bus_id    = bus_id;
    InterlockedIncrement(&g_obj_count);
    HRESULT hr = f->lpVtbl->QueryInterface((IClassFactory*)f, riid, ppv);
    f->lpVtbl->Release((IClassFactory*)f);
    return hr;
}

STDAPI DllCanUnloadNow(void)
{
    return (g_obj_count == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer(void)
{
    return rata_asio_reg_direct(0u, "RATA Default") ? S_OK : SELFREG_E_CLASS;
}

STDAPI DllUnregisterServer(void)
{
    return rata_asio_unreg_direct(0u, "RATA Default") ? S_OK : SELFREG_E_CLASS;
}
