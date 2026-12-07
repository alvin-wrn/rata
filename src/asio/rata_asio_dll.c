#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <avrt.h>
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

#define RATA_ASIO_MAX_CH 2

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
    int32_t*      in[RATA_ASIO_MAX_CH][2];
    int32_t*      out[RATA_ASIO_MAX_CH][2];
} AsioBufs;

typedef struct AsioShm {
    volatile LONG   refs;
    RataAsioBusShm* p;
    HANDLE          h;
} AsioShm;

/* Converters between the host's rate and RATA's, built by the service thread */
typedef struct AsioConv {
    uint32_t shm_sr;
    RataRs*  to;
    RataRs*  fr;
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
    int32_t       channels;
    LONG          token;                    /* in RataAsioBusShm.owner while this run has the bus */

    volatile LONG pos_seq;                  /* odd while pos / ns are being written */
    uint64_t      pos, ns;                  /* of the last buffer switch */
    volatile LONG late;                     /* blocks the host took too long for, stalls */
    RataShmReader rd;
    AsioConv*     volatile conv_next;       /* service -> clock */
    AsioConv*     volatile conv_old;        /* clock -> service */
    volatile LONG lat_in, lat_out;          /* what the host was told */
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
    int32_t          channels;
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
    for (int ch = 0; ch < RATA_ASIO_MAX_CH; ++ch) {
        for (int k = 0; k < 2; ++k) { free(b->in[ch][k]); free(b->out[ch][k]); }
    }
    free(b);
}

static void shm_release(AsioShm* s)
{
    if (!s || InterlockedDecrement(&s->refs) > 0) return;
    rata_shm_close(s->p, s->h);
    free(s);
}

static void conv_free(AsioConv* c)
{
    if (!c) return;
    rata_rs_destroy(c->to);
    rata_rs_destroy(c->fr);
    free(c);
}

static void run_release(AsioRun* r)
{
    if (!r || InterlockedDecrement(&r->refs) > 0) return;
    conv_free(r->conv_next);
    conv_free(r->conv_old);
    bufs_release(r->bufs);
    shm_release(r->shm);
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

/* ---- one program per bus --------------------------------------------------------------------- */

/* Process ids are multiples of 4: the two low bits tell apart drivers of the same program */
static bool owner_gone(RataAsioBusShm* p, LONG owner)
{
    if (rata_shm_age(&p->app_hb_tick) > RATA_SHM_OWNER_MS) return true;
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)owner & ~3u);
    if (!h) return GetLastError() == ERROR_INVALID_PARAMETER;    /* no such process */
    bool dead = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
    CloseHandle(h);
    return dead;
}

static void bus_sign(AsioRun* r)
{
    RataAsioBusShm* p = r->shm->p;
    InterlockedExchange(&p->app_hb_tick, (LONG)GetTickCount());
    InterlockedExchange(&p->host_block, (LONG)r->block);
    InterlockedExchange(&p->host_sample_rate, (LONG)(r->sr + 0.5));
}

static bool bus_claim(AsioRun* r)
{
    RataAsioBusShm* p = r->shm->p;
    LONG cur = rata_shm_get(&p->owner);
    if (cur == r->token) return true;
    if (cur != 0 && !owner_gone(p, cur)) return false;
    InterlockedExchange(&p->app_hb_tick, (LONG)GetTickCount());
    if (InterlockedCompareExchange(&p->owner, r->token, cur) != cur) return false;
    bus_sign(r);
    return true;
}

static void bus_leave(AsioRun* r)
{
    RataAsioBusShm* p = r->shm->p;
    if (rata_shm_get(&p->owner) != r->token) return;
    InterlockedExchange(&p->host_sample_rate, 0);
    InterlockedCompareExchange(&p->owner, 0, r->token);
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
    RataAsioBusShm* p = r->shm->p;
    LONG     cfg_block = rata_shm_get(&p->buffer_samples), cfg_ch = rata_shm_get(&p->channels);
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
                    c->shm_sr = sr;
                    c->to = rata_rs_create((double)sr, r->sr, RATA_ASIO_TMP);
                    c->fr = rata_rs_create(r->sr, (double)sr, RATA_ASIO_MAX_BLOCK);
                    if (!c->to || !c->fr) { conv_free(c); c = NULL; }
                }
            }
            if (c) conv_free((AsioConv*)InterlockedExchangePointer((PVOID volatile*)&r->conv_next, c));
            made_sr = sr;
        }
        if (++tick % 20 == 0) {                                 /* once a second */
            LONG b = rata_shm_get(&p->buffer_samples), ch = rata_shm_get(&p->channels);
            if (b != cfg_block || ch != cfg_ch) {               /* another Buf or Mono / Stereo in RATA */
                cfg_block = b;
                cfg_ch    = ch;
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

static void process_block(AsioRun* r, AsioConv** conv, uint32_t idx, bool* was_owner)
{
    RataAsioBusShm* p = r->shm->p;
    AsioConv* nc = (AsioConv*)InterlockedExchangePointer((PVOID volatile*)&r->conv_next, NULL);
    if (nc) {
        InterlockedExchangePointer((PVOID volatile*)&r->conv_old, *conv);   /* empty: one is built at a time */
        *conv = nc;
    }
    const uint32_t n = r->block, sr = (uint32_t)(r->sr + 0.5), ssr = shm_rate(p);
    AsioConv* c = (sr != ssr && *conv && (*conv)->shm_sr == ssr) ? *conv : NULL;
    const bool ready = sr == ssr || c != NULL;

    /* Another program may have taken the bus while this one slept: silence until it is free */
    bool owner = rata_shm_get(&p->owner) == r->token;
    if (!owner && rata_shm_get(&p->owner) == 0) owner = bus_claim(r);
    if (owner) bus_sign(r);
    if (owner && !*was_owner) r->rd.armed = r->rd.primed = r->rd.gap = false;
    *was_owner = owner;

    bool live = owner && ready && rata_shm_age(&p->rata_hb_tick) < RATA_SHM_HB_MS;
    if (live && !c) {
        rata_shm_read(&r->rd, &p->to_wp, p->to_ring, r->host_lr, n, shm_block(p), ssr);
    } else if (live) {
        double   step = (double)ssr / r->sr;
        uint32_t need = rata_rs_need(c->to, n, step);
        if (need > RATA_ASIO_TMP) need = RATA_ASIO_TMP;
        if (need > 0u) {
            rata_shm_read(&r->rd, &p->to_wp, p->to_ring, r->shm_lr, need, shm_block(p), ssr);
            rata_rs_feed(c->to, r->shm_lr, need);
        }
        uint32_t got = rata_rs_run(c->to, r->host_lr, n, step);
        if (got < n) memset(r->host_lr + got * 2u, 0, (n - got) * 2u * sizeof(float));
    } else {
        memset(r->host_lr, 0, n * 2u * sizeof(float));
        r->rd.armed = r->rd.primed = r->rd.gap = false;
    }

    for (int ch = 0; ch < RATA_ASIO_MAX_CH; ++ch) {
        int32_t* dst = r->bufs->in[ch][idx];
        if (!dst) continue;
        for (uint32_t i = 0; i < n; ++i) {
            float v = r->host_lr[i * 2u + (uint32_t)ch];
            if (v >  1.0f) v =  1.0f;
            if (v < -1.0f) v = -1.0f;
            dst[i] = (int32_t)(v * 2147483647.0);
        }
    }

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

    if (!ready || rata_shm_get(&p->owner) != r->token) return;      /* also after a stop during the host's turn */
    const int32_t* ol = r->bufs->out[0][idx];
    const int32_t* or = r->channels > 1 ? r->bufs->out[1][idx] : NULL;
    for (uint32_t i = 0; i < n; ++i) {
        float a = ol ? (float)((double)ol[i] / 2147483648.0) : 0.0f;
        float b = or ? (float)((double)or[i] / 2147483648.0) : a;
        r->host_lr[i * 2u]      = a;
        r->host_lr[i * 2u + 1u] = b;
    }
    if (!c) {
        rata_shm_write(&p->fr_wp, p->fr_ring, r->host_lr, n);
    } else {
        rata_rs_feed(c->fr, r->host_lr, n);
        uint32_t m = rata_rs_run(c->fr, r->shm_lr, RATA_ASIO_TMP, r->sr / (double)ssr);
        if (m > 0u) rata_shm_write(&p->fr_wp, p->fr_ring, r->shm_lr, m);
    }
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
    bool     have_off = false, was_owner = true;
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

        process_block(r, &conv, (uint32_t)(blocks & 1u), &was_owner);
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
        s->p = rata_shm_open_or_create(d->bus_id, &s->h);
    }
    if (!s || !s->p) {
        free(s);
        snprintf(d->err_msg, sizeof(d->err_msg), "The RATA bus could not be opened");
        return ASIOFalse;
    }
    d->shm      = s;
    d->channels = (rata_shm_get(&s->p->channels) == 1) ? 1 : 2;
    d->sr       = (double)shm_rate(s->p);
    d->buf_size = (int32_t)shm_block(s->p);
    return ASIOTrue;
}

static void ASIO_METHOD drv_getDriverName(void* This, char* name)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!name) return;
    if (d->shm && d->shm->p->bus_name[0]) {
        snprintf(name, 32, "%.31s", d->shm->p->bus_name);
    } else if (d->bus_id == 0u) {
        snprintf(name, 32, "RATA Default");
    } else {
        snprintf(name, 32, "RATA Bus %u", (unsigned)d->bus_id);
    }
}

static int32_t ASIO_METHOD drv_getDriverVersion(void* This)
{
    (void)This;
    return 3;
}

static void ASIO_METHOD drv_getErrorMessage(void* This, char* str)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (str) snprintf(str, 124, "%s", d->err_msg[0] ? d->err_msg : "No error");
}

static ASIOError ASIO_METHOD drv_getChannels(void* This, int32_t* numIn, int32_t* numOut)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (d->shm && !d->run) d->channels = (rata_shm_get(&d->shm->p->channels) == 1) ? 1 : 2;
    if (numIn)  *numIn  = d->channels;
    if (numOut) *numOut = d->channels;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getLatencies(void* This, int32_t* inLat, int32_t* outLat)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t in, out;
    calc_latency(d->shm ? d->shm->p : NULL, d->run, d->sr, (uint32_t)d->buf_size, &in, &out);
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
    if (minSz)  *minSz  = 32;
    if (maxSz)  *maxSz  = 1024;
    if (prefSz) *prefSz = d->shm ? (int32_t)shm_block(d->shm->p) : d->buf_size;
    if (gran)   *gran   = 32;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_canSampleRate(void* This, ASIOSampleRate sr)
{
    (void)This;
    static const double kRates[6] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
    for (int i = 0; i < 6; ++i) {
        if (fabs(sr - kRates[i]) < 1.0) return ASE_OK;
    }
    return ASE_NoClock;
}

static ASIOError ASIO_METHOD drv_getSampleRate(void* This, ASIOSampleRate* sr)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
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
    if (!info || info->channel < 0 || info->channel >= d->channels) return ASE_InvalidParameter;
    info->channelGroup = 0;
    info->type = ASIOSTInt32LSB;
    const char* cn = (info->channel == 0) ? "L" : "R";
    const char* io = info->isInput ? "In" : "Out";
    int32_t* buf = !d->bufs ? NULL : info->isInput ? d->bufs->in[info->channel][0] : d->bufs->out[info->channel][0];
    info->isActive = buf ? ASIOTrue : ASIOFalse;
    if (d->channels == 1) snprintf(info->name, 32, "RATA %s Mono", io);
    else                  snprintf(info->name, 32, "RATA %s %s", io, cn);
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
    for (int32_t i = 0; i < numChannels; ++i) {
        if (infos[i].channelNum < 0 || infos[i].channelNum >= d->channels) return ASE_InvalidParameter;
    }
    if (d->bufs) drv_disposeBuffers(This);

    AsioBufs* b = (AsioBufs*)calloc(1, sizeof(*b));
    if (!b) return ASE_NoMemory;
    b->refs = 1;
    b->size = bufferSize;
    for (int32_t i = 0; i < numChannels; ++i) {
        int32_t** dst = infos[i].isInput ? b->in[infos[i].channelNum] : b->out[infos[i].channelNum];
        for (int k = 0; k < 2; ++k) {
            if (!dst[k]) dst[k] = (int32_t*)calloc((size_t)bufferSize, sizeof(int32_t));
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
    r->shm       = d->shm;
    r->bufs      = d->bufs;
    InterlockedIncrement(&r->shm->refs);
    InterlockedIncrement(&r->bufs->refs);
    r->cb        = d->callbacks;
    r->time_info = d->use_time_info;
    r->sr        = floor(d->sr + 0.5);
    r->block     = (uint32_t)d->bufs->size;
    r->channels  = d->channels;
    r->token     = (LONG)((GetCurrentProcessId() & ~3u) | ((DWORD)InterlockedIncrement(&s_count) & 3u));
    int32_t in, out;
    calc_latency(r->shm->p, NULL, r->sr, r->block, &in, &out);
    r->lat_in    = in;
    r->lat_out   = out;

    if (!bus_claim(r)) {
        snprintf(d->err_msg, sizeof(d->err_msg), "This RATA bus is in use by another program");
        run_release(r);
        return ASE_HWMalfunction;
    }
    if (r->stop_ev) r->clock = run_thread(r, clock_proc, &r->clock_id);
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

static ASIOError ASIO_METHOD drv_controlPanel(void* This)
{
    (void)This;
    HWND w = FindWindowW(L"RataMainWndClass", NULL);
    if (w) {
        ShowWindow(w, SW_SHOW);
        SetForegroundWindow(w);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_future(void* This, int32_t selector, void* opt)
{
    (void)This; (void)opt;
    if (selector == kAsioCanTimeInfo || selector == kAsioCanReportOverload) return ASE_SUCCESS;
    return ASE_InvalidParameter;
}

static ASIOError ASIO_METHOD drv_outputReady(void* This)
{
    (void)This;
    return ASE_NotPresent;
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
    d->channels   = 2;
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
