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

static uint64_t qpc_now_ns(void)
{
    static uint64_t s_freq = 0;
    if (s_freq == 0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        s_freq = (f.QuadPart > 0) ? (uint64_t)f.QuadPart : 10000000ULL;
    }
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    uint64_t t = (uint64_t)q.QuadPart;
    return (t / s_freq) * 1000000000ULL + ((t % s_freq) * 1000000000ULL) / s_freq;
}

typedef struct RataAsioDriver {
    const IASIOVtbl* lpVtbl;
    volatile LONG    ref_count;
    GUID             clsid;
    uint32_t         bus_id;
    HWND             sys_hwnd;
    char             err_msg[124];

    RataAsioBusShm*  shm;
    HANDLE           shm_h;

    ASIOSampleRate   sr;
    int32_t          buf_size;
    int32_t          channels;
    int32_t          in_active[RATA_ASIO_MAX_CH];
    int32_t          out_active[RATA_ASIO_MAX_CH];
    int32_t*         in_bufs[RATA_ASIO_MAX_CH][2];
    int32_t*         out_bufs[RATA_ASIO_MAX_CH][2];
    ASIOCallbacks    callbacks;
    bool             use_time_info;
    bool             buffers_created;
    bool             started;

    HANDLE           thread;
    volatile LONG    stop_req;
    volatile LONG    alive_refs;
    uint64_t         sample_pos;
    uint32_t         dbl_idx;

    double           rs_to_phase;
    float            rs_to_hist[(2048 * 5 + 32) * 2];
    uint32_t         rs_to_hist_len;

    double           rs_fr_phase;
    float            rs_fr_hist[(2048 + 32) * 2];
    uint32_t         rs_fr_hist_len;
    float            rs_out_tmp[(2048 * 5 + 32) * 2];

    uint32_t         rs_last_sr;
    uint32_t         rs_last_shm_sr;
} RataAsioDriver;

static void rs_reset_state(RataAsioDriver* d, uint32_t sr, uint32_t shm_sr)
{
    d->rs_to_phase    = 0.0;
    d->rs_to_hist[0]  = 0.0f;
    d->rs_to_hist[1]  = 0.0f;
    d->rs_to_hist_len = 1u;

    d->rs_fr_phase    = 0.0;
    d->rs_fr_hist[0]  = 0.0f;
    d->rs_fr_hist[1]  = 0.0f;
    d->rs_fr_hist_len = 1u;

    d->rs_last_sr     = sr;
    d->rs_last_shm_sr = shm_sr;
}

static void driver_free_buffers(RataAsioDriver* d)
{
    for (int ch = 0; ch < RATA_ASIO_MAX_CH; ++ch) {
        for (int b = 0; b < 2; ++b) {
            free(d->in_bufs[ch][b]);  d->in_bufs[ch][b]  = NULL;
            free(d->out_bufs[ch][b]); d->out_bufs[ch][b] = NULL;
        }
        d->in_active[ch]  = ASIOFalse;
        d->out_active[ch] = ASIOFalse;
    }
    d->buffers_created = false;
}

static void driver_destroy(RataAsioDriver* d)
{
    driver_free_buffers(d);
    if (d->shm) {
        if (InterlockedDecrement(&d->shm->app_active) <= 0) {
            InterlockedExchange(&d->shm->host_sample_rate, 0);
        }
        rata_shm_close(d->shm, d->shm_h);
        d->shm = NULL;
    }
    free(d);
    InterlockedDecrement(&g_obj_count);
}

static DWORD WINAPI driver_clock_proc(LPVOID param)
{
    RataAsioDriver* d = (RataAsioDriver*)param;
    DWORD tidx = 0;
    HANDLE avrt = AvSetMmThreadCharacteristicsW(L"Pro Audio", &tidx);
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    float to_lr[2048 * 2];
    float fr_lr[2048 * 2];
    float* rs_out = d->rs_out_tmp;

    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    double accum = 0.0;

    while (!InterlockedCompareExchange(&d->stop_req, 0, 0)) {
        uint32_t sr = (d->sr > 1000.0) ? (uint32_t)(d->sr + 0.5) : 48000u;
        uint32_t bsz = (d->buf_size >= 32 && d->buf_size <= 2048) ? (uint32_t)d->buf_size : 64u;
        uint32_t shm_sr = 48000u;
        if (d->shm) {
            LONG s_sr = InterlockedCompareExchange(&d->shm->sample_rate, 0, 0);
            if (s_sr >= 8000) shm_sr = (uint32_t)s_sr;
        }
        if (sr != d->rs_last_sr || shm_sr != d->rs_last_shm_sr) {
            rs_reset_state(d, sr, shm_sr);
        }

        QueryPerformanceCounter(&now);
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        prev = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.04) dt = 0.04;
        accum += dt * (double)sr;

        while (accum >= (double)bsz && !InterlockedCompareExchange(&d->stop_req, 0, 0)) {
            uint32_t idx = d->dbl_idx & 1u;

            if (d->shm) {
                InterlockedExchange(&d->shm->app_hb_tick, (LONG)GetTickCount());
                if (sr == shm_sr) {
                    rata_shm_read_ring(&d->shm->to_wp, &d->shm->to_rp, d->shm->to_ring, to_lr, bsz);
                } else {
                    /* Fractional-phase-preserving resampling: shm_sr -> sr */
                    double step_in   = (double)shm_sr / (double)sr;
                    double end_phase = d->rs_to_phase + (double)bsz * step_in;
                    uint32_t adv     = (uint32_t)floor(end_phase);
                    uint32_t max_k0  = (uint32_t)floor(d->rs_to_phase + (double)(bsz - 1u) * step_in);
                    uint32_t need    = max_k0 + 2u;
                    if (adv + 1u > need) need = adv + 1u;
                    uint32_t hist_cap = 2048u * 5u + 32u;
                    if (need > hist_cap) need = hist_cap;

                    if (d->rs_to_hist_len < need) {
                        uint32_t fetch = need - d->rs_to_hist_len;
                        rata_shm_read_ring(&d->shm->to_wp, &d->shm->to_rp, d->shm->to_ring,
                                           d->rs_to_hist + d->rs_to_hist_len * 2u, fetch);
                        d->rs_to_hist_len += fetch;
                    }

                    for (uint32_t i = 0; i < bsz; ++i) {
                        double p = d->rs_to_phase + (double)i * step_in;
                        uint32_t k0 = (uint32_t)p;
                        if (k0 + 1u >= d->rs_to_hist_len) {
                            k0 = (d->rs_to_hist_len >= 2u) ? (d->rs_to_hist_len - 2u) : 0u;
                        }
                        uint32_t k1 = (k0 + 1u < d->rs_to_hist_len) ? (k0 + 1u) : k0;
                        float tf = (float)(p - (double)k0);
                        to_lr[i * 2u]      = d->rs_to_hist[k0 * 2u]      + (d->rs_to_hist[k1 * 2u]      - d->rs_to_hist[k0 * 2u])      * tf;
                        to_lr[i * 2u + 1u] = d->rs_to_hist[k0 * 2u + 1u] + (d->rs_to_hist[k1 * 2u + 1u] - d->rs_to_hist[k0 * 2u + 1u]) * tf;
                    }

                    if (adv > d->rs_to_hist_len) adv = d->rs_to_hist_len;
                    d->rs_to_phase = end_phase - (double)adv;
                    if (d->rs_to_phase < 0.0) d->rs_to_phase = 0.0;
                    d->rs_to_hist_len -= adv;
                    if (d->rs_to_hist_len > 0u) {
                        memmove(d->rs_to_hist, d->rs_to_hist + adv * 2u, d->rs_to_hist_len * 2u * sizeof(float));
                    }
                }
            } else {
                memset(to_lr, 0, bsz * 2u * sizeof(float));
            }

            for (int ch = 0; ch < RATA_ASIO_MAX_CH; ++ch) {
                int32_t* dst = d->in_bufs[ch][idx];
                if (dst && d->in_active[ch]) {
                    for (uint32_t i = 0; i < bsz; ++i) {
                        float v = to_lr[i * 2u + (uint32_t)ch];
                        if (v >  1.0f) v =  1.0f;
                        if (v < -1.0f) v = -1.0f;
                        dst[i] = (int32_t)(v * 2147483647.0);
                    }
                }
            }

            if (d->use_time_info && d->callbacks.bufferSwitchTimeInfo) {
                ASIOTime tm;
                memset(&tm, 0, sizeof(tm));
                uint64_t ns = qpc_now_ns();
                tm.timeInfo.speed             = 1.0;
                tm.timeInfo.systemTime.hi     = (uint32_t)(ns >> 32);
                tm.timeInfo.systemTime.lo     = (uint32_t)(ns & 0xFFFFFFFFu);
                tm.timeInfo.samplePosition.hi = (uint32_t)(d->sample_pos >> 32);
                tm.timeInfo.samplePosition.lo = (uint32_t)(d->sample_pos & 0xFFFFFFFFu);
                tm.timeInfo.sampleRate        = d->sr;
                tm.timeInfo.flags             = kSystemTimeValid | kSamplePositionValid | kSampleRateValid | kSpeedValid;
                d->callbacks.bufferSwitchTimeInfo(&tm, (int32_t)idx, ASIOTrue);
            } else if (d->callbacks.bufferSwitch) {
                d->callbacks.bufferSwitch((int32_t)idx, ASIOTrue);
            }

            for (uint32_t i = 0; i < bsz; ++i) {
                float l = (d->out_active[0] && d->out_bufs[0][idx])
                        ? (float)((double)d->out_bufs[0][idx][i] / 2147483648.0) : 0.0f;
                float r = (d->channels > 1 && d->out_active[1] && d->out_bufs[1][idx])
                        ? (float)((double)d->out_bufs[1][idx][i] / 2147483648.0) : l;
                fr_lr[i * 2u]      = l;
                fr_lr[i * 2u + 1u] = r;
            }
            if (d->shm) {
                if (sr == shm_sr) {
                    rata_shm_write_ring(&d->shm->fr_wp, &d->shm->fr_rp, d->shm->fr_ring, fr_lr, bsz);
                } else {
                    /* Fractional-phase-preserving resampling: sr -> shm_sr */
                    uint32_t fr_cap = 2048u + 32u;
                    uint32_t take = bsz;
                    if (d->rs_fr_hist_len + take > fr_cap) {
                        d->rs_fr_hist_len = (fr_cap > take) ? (fr_cap - take) : 0u;
                        if (d->rs_fr_phase >= (double)d->rs_fr_hist_len) d->rs_fr_phase = 0.0;
                    }
                    memcpy(d->rs_fr_hist + d->rs_fr_hist_len * 2u, fr_lr, take * 2u * sizeof(float));
                    d->rs_fr_hist_len += take;

                    double step_in = (double)sr / (double)shm_sr;
                    uint32_t dst_n = 0u;
                    uint32_t out_cap = 2048u * 5u + 32u;
                    while (d->rs_fr_hist_len >= 2u &&
                           d->rs_fr_phase < (double)(d->rs_fr_hist_len - 1u) &&
                           dst_n < out_cap) {
                        uint32_t k0 = (uint32_t)d->rs_fr_phase;
                        float tf = (float)(d->rs_fr_phase - (double)k0);
                        rs_out[dst_n * 2u]      = d->rs_fr_hist[k0 * 2u]      + (d->rs_fr_hist[(k0 + 1u) * 2u]      - d->rs_fr_hist[k0 * 2u])      * tf;
                        rs_out[dst_n * 2u + 1u] = d->rs_fr_hist[k0 * 2u + 1u] + (d->rs_fr_hist[(k0 + 1u) * 2u + 1u] - d->rs_fr_hist[k0 * 2u + 1u]) * tf;
                        dst_n++;
                        d->rs_fr_phase += step_in;
                    }
                    if (dst_n > 0u) {
                        rata_shm_write_ring(&d->shm->fr_wp, &d->shm->fr_rp, d->shm->fr_ring, rs_out, dst_n);
                    }

                    uint32_t drop = (uint32_t)floor(d->rs_fr_phase);
                    if (drop > d->rs_fr_hist_len) drop = d->rs_fr_hist_len;
                    d->rs_fr_phase -= (double)drop;
                    if (d->rs_fr_phase < 0.0) d->rs_fr_phase = 0.0;
                    d->rs_fr_hist_len -= drop;
                    if (d->rs_fr_hist_len > 0u) {
                        memmove(d->rs_fr_hist, d->rs_fr_hist + drop * 2u, d->rs_fr_hist_len * 2u * sizeof(float));
                    }
                }
                InterlockedExchange(&d->shm->app_hb_tick, (LONG)GetTickCount());
            }

            d->sample_pos += bsz;
            d->dbl_idx = idx ^ 1u;
            accum -= (double)bsz;
        }

        if (timer) {
            int64_t wait_us = (int64_t)(((double)bsz * 1000000.0) / (double)sr);
            if (wait_us < 500) wait_us = 500;
            if (wait_us > 15000) wait_us = 15000;
            LARGE_INTEGER due;
            due.QuadPart = -(wait_us * 10LL);
            SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
            WaitForSingleObject(timer, 20);
        } else {
            Sleep(1);
        }
    }

    if (timer) CloseHandle(timer);
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    if (InterlockedDecrement(&d->alive_refs) == 0) {
        driver_destroy(d);
    }
    return 0;
}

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
static ASIOError ASIO_METHOD drv_disposeBuffers(void* This);

static ULONG STDMETHODCALLTYPE drv_Release(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    ULONG r = (ULONG)InterlockedDecrement(&d->ref_count);
    if (r == 0) {
        if (d->started || d->thread) drv_stop(This);
        if (InterlockedDecrement(&d->alive_refs) == 0) {
            driver_destroy(d);
        }
    }
    return r;
}

static ASIOBool ASIO_METHOD drv_init(void* This, void* sysHandle)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    d->sys_hwnd = (HWND)sysHandle;
    if (!d->shm) {
        d->shm = rata_shm_open_or_create(d->bus_id, &d->shm_h, false);
        if (d->shm) {
            LONG ch = InterlockedCompareExchange(&d->shm->channels, 0, 0);
            LONG sr = InterlockedCompareExchange(&d->shm->sample_rate, 0, 0);
            LONG bsz = InterlockedCompareExchange(&d->shm->buffer_samples, 0, 0);
            d->channels = (ch == 1) ? 1 : 2;
            d->sr       = (sr >= 8000) ? (double)sr : 48000.0;
            d->buf_size = (bsz >= 32 && bsz <= 2048) ? (int32_t)bsz : 64;
            InterlockedIncrement(&d->shm->app_active);
            InterlockedExchange(&d->shm->app_hb_tick, (LONG)GetTickCount());
        }
    }
    return ASIOTrue;
}

static void ASIO_METHOD drv_getDriverName(void* This, char* name)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!name) return;
    if (d->shm && d->shm->bus_name[0]) {
        snprintf(name, 32, "%.31s", d->shm->bus_name);
    } else if (d->bus_id == 0u) {
        snprintf(name, 32, "RATA Default");
    } else {
        snprintf(name, 32, "RATA Bus %u", (unsigned)d->bus_id);
    }
}

static int32_t ASIO_METHOD drv_getDriverVersion(void* This)
{
    (void)This;
    return 2;
}

static void ASIO_METHOD drv_getErrorMessage(void* This, char* str)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (str) snprintf(str, 124, "%s", d->err_msg[0] ? d->err_msg : "No error");
}

static ASIOError ASIO_METHOD drv_getChannels(void* This, int32_t* numIn, int32_t* numOut)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t ch = d->channels > 0 ? d->channels : 2;
    if (d->shm) {
        LONG shm_ch = InterlockedCompareExchange(&d->shm->channels, 0, 0);
        if (shm_ch == 1 || shm_ch == 2) ch = (int32_t)shm_ch;
    }
    d->channels = ch;
    if (numIn)  *numIn  = ch;
    if (numOut) *numOut = ch;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getLatencies(void* This, int32_t* inLat, int32_t* outLat)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t b = d->buf_size > 0 ? d->buf_size : 64;
    if (inLat)  *inLat  = b;
    if (outLat) *outLat = b;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getBufferSize(void* This, int32_t* minSz, int32_t* maxSz, int32_t* prefSz, int32_t* gran)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t pref = d->buf_size >= 32 ? d->buf_size : 64;
    if (d->shm) {
        LONG b = InterlockedCompareExchange(&d->shm->buffer_samples, 0, 0);
        if (b >= 32 && b <= 2048) pref = (int32_t)b;
    }
    if (minSz)  *minSz  = 32;
    if (maxSz)  *maxSz  = 1024;
    if (prefSz) *prefSz = pref;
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

static ASIOError ASIO_METHOD drv_setSampleRate(void* This, ASIOSampleRate sr)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (drv_canSampleRate(This, sr) != ASE_OK) return ASE_NoClock;
    d->sr = sr;
    if (d->shm) {
        InterlockedExchange(&d->shm->host_sample_rate, (LONG)(sr + 0.5));
    }
    return ASE_OK;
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

static ASIOError ASIO_METHOD drv_getSamplePosition(void* This, ASIOSamples* sPos, ASIOTimeStamp* tStamp)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (sPos) {
        sPos->hi = (uint32_t)(d->sample_pos >> 32);
        sPos->lo = (uint32_t)(d->sample_pos & 0xFFFFFFFFu);
    }
    if (tStamp) {
        uint64_t ns = qpc_now_ns();
        tStamp->hi = (uint32_t)(ns >> 32);
        tStamp->lo = (uint32_t)(ns & 0xFFFFFFFFu);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_getChannelInfo(void* This, ASIOChannelInfo* info)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    int32_t ch_cnt = d->channels > 0 ? d->channels : 2;
    if (!info || info->channel < 0 || info->channel >= ch_cnt) return ASE_InvalidParameter;
    info->channelGroup = 0;
    info->type = ASIOSTInt32LSB;
    const char* cn = (info->channel == 0) ? "L" : "R";
    if (info->isInput) {
        info->isActive = d->in_active[info->channel];
        snprintf(info->name, 32, (ch_cnt == 1) ? "RATA In Mono" : "RATA In %s", cn);
    } else {
        info->isActive = d->out_active[info->channel];
        snprintf(info->name, 32, (ch_cnt == 1) ? "RATA Out Mono" : "RATA Out %s", cn);
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_disposeBuffers(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (d->started) {
        if (drv_stop(This) != ASE_OK) return ASE_InvalidMode;
    }
    driver_free_buffers(d);
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_createBuffers(void* This, ASIOBufferInfo* infos, int32_t numChannels,
                                               int32_t bufferSize, ASIOCallbacks* callbacks)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!infos || !callbacks || bufferSize < 32 || bufferSize > 2048) return ASE_InvalidParameter;
    if (d->buffers_created) drv_disposeBuffers(This);

    d->buf_size  = bufferSize;
    d->callbacks = *callbacks;
    d->use_time_info = (callbacks->asioMessage &&
                        callbacks->asioMessage(kAsioSupportsTimeInfo, 0, NULL, NULL) == 1);

    for (int32_t i = 0; i < numChannels; ++i) {
        int ch = infos[i].channelNum;
        if (ch < 0 || ch >= RATA_ASIO_MAX_CH) return ASE_InvalidParameter;
        int32_t* b0 = (int32_t*)calloc((size_t)bufferSize, sizeof(int32_t));
        int32_t* b1 = (int32_t*)calloc((size_t)bufferSize, sizeof(int32_t));
        if (!b0 || !b1) {
            free(b0); free(b1);
            drv_disposeBuffers(This);
            return ASE_NoMemory;
        }
        infos[i].buffers[0] = b0;
        infos[i].buffers[1] = b1;
        if (infos[i].isInput) {
            d->in_bufs[ch][0] = b0;
            d->in_bufs[ch][1] = b1;
            d->in_active[ch]  = ASIOTrue;
        } else {
            d->out_bufs[ch][0] = b0;
            d->out_bufs[ch][1] = b1;
            d->out_active[ch]  = ASIOTrue;
        }
    }
    d->buffers_created = true;
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_start(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    if (!d->buffers_created) return ASE_InvalidMode;
    if (d->started) return ASE_OK;

    d->sample_pos = 0;
    d->dbl_idx    = 0;
    d->started    = true;
    rs_reset_state(d, (d->sr > 1000.0) ? (uint32_t)(d->sr + 0.5) : 48000u,
                   (d->shm && d->shm->sample_rate >= 8000) ? (uint32_t)d->shm->sample_rate : 48000u);
    InterlockedExchange(&d->stop_req, 0);
    if (d->shm) {
        InterlockedExchange(&d->shm->app_hb_tick, (LONG)GetTickCount());
        InterlockedExchange(&d->shm->host_sample_rate, (LONG)(d->sr + 0.5));
    }
    InterlockedIncrement(&d->alive_refs);
    d->thread = CreateThread(NULL, 0, driver_clock_proc, d, 0, NULL);
    if (!d->thread) {
        InterlockedDecrement(&d->alive_refs);
        d->started = false;
        snprintf(d->err_msg, sizeof(d->err_msg), "Failed to start ASIO clock thread");
        return ASE_HWMalfunction;
    }
    return ASE_OK;
}

static ASIOError ASIO_METHOD drv_stop(void* This)
{
    RataAsioDriver* d = (RataAsioDriver*)This;
    d->started = false;
    InterlockedExchange(&d->stop_req, 1);
    if (d->thread) {
        DWORD wr = WaitForSingleObject(d->thread, 3000);
        CloseHandle(d->thread);
        d->thread = NULL;
        if (wr != WAIT_OBJECT_0) {
            return ASE_HWMalfunction;
        }
    }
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
    d->alive_refs = 1;
    d->clsid      = f->clsid;
    d->bus_id    = f->bus_id;
    d->sr        = 48000.0;
    d->buf_size  = 64;
    d->channels  = 2;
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
