#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "video/rata_screen.h"
#include "audio/rata_eq.h"

#include <windows.h>
#include <shlobj.h>
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <dwmapi.h>
#include <emmintrin.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Camera diagnostics, compiled out of normal builds. RATA_CAM_DEBUG prints to stdout
 * (test harnesses); RATA_CAM_DEBUG_LOG appends to the file named by %RATA_CAM_LOG%. */
#if defined(RATA_CAM_DEBUG_LOG)
static void cam_dbg_log(const char* fmt, ...) {
    const char* path = getenv("RATA_CAM_LOG");
    FILE* f = path ? fopen(path, "a") : NULL;
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%02u:%02u:%02u.%03u [%lu] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentThreadId());
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fclose(f);
}
#ifndef RATA_CAM_DEBUG
#define RATA_CAM_DEBUG 1
#endif
#define CAM_DBG(...) cam_dbg_log(__VA_ARGS__)
#elif defined(RATA_CAM_DEBUG)
#define CAM_DBG(...) printf(__VA_ARGS__)
#else
#define CAM_DBG(...) ((void)0)
#endif

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002u
#endif

#define SCR_RING_FRAMES 131072u
#define SCR_AUDIO_PKT   1024u
#define SCR_PV_MAX_W    320u
#define SCR_PV_MAX_H    180u

static const GUID kMF_VidH264  = { 0x34363248, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidNV12  = { 0x3231564E, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidYUY2  = { 0x32595559, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidRGB24 = { 0x00000014, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidARGB32= { 0x00000015, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidRGB32 = { 0x00000016, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_AudAAC   = { 0x00001610, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_AudPCM   = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_TypeVid  = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_TypeAud  = { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_MtMajor  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
static const GUID kMF_MtSub    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
static const GUID kMF_MtAvgBr  = { 0x20332624, 0xfb0d, 0x4d9e, { 0xbd, 0x0d, 0xcb, 0xf6, 0x78, 0x6c, 0x10, 0x2e } };
static const GUID kMF_MtIlace  = { 0xe2724bb8, 0xe676, 0x4806, { 0xb4, 0xb2, 0xa8, 0xd6, 0xef, 0xb4, 0x4f, 0xdc } };
static const GUID kMF_MtFSize  = { 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d } };
static const GUID kMF_MtFRate  = { 0xc459a2e8, 0x3d2c, 0x4e44, { 0xb1, 0x32, 0xfe, 0xe5, 0x15, 0x6c, 0x7b, 0xb0 } };
static const GUID kMF_MtPAR    = { 0xc6376a1e, 0x8d0a, 0x4027, { 0xbe, 0x45, 0x6d, 0x9a, 0x0a, 0xd3, 0x9b, 0xb6 } };
static const GUID kMF_MtYuvMat = { 0x3e23d450, 0x2c75, 0x4d25, { 0xa0, 0x0e, 0xb9, 0x16, 0x70, 0xd1, 0x23, 0x27 } };
static const GUID kMF_MtNomRng = { 0xc21b8ee5, 0xb956, 0x4071, { 0x8d, 0xaf, 0x32, 0x5e, 0xdf, 0x5c, 0xab, 0x11 } };
static const GUID kMF_MtPrim   = { 0xdbfbe4d7, 0x0740, 0x4ee0, { 0x81, 0x92, 0x85, 0x0a, 0xb0, 0xe2, 0x19, 0x35 } };
static const GUID kMF_MtXfer   = { 0x5fb0fce9, 0xbe5c, 0x4935, { 0xa8, 0x11, 0xec, 0x83, 0x8f, 0x8e, 0xed, 0x93 } };
static const GUID kMF_MtDefStride = { 0x644b4e48, 0x1e02, 0x4516, { 0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6 } };
static const GUID kMF_MtAudCh  = { 0x37e48bf5, 0x645e, 0x4c5b, { 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a } };
static const GUID kMF_MtAudSr  = { 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba } };
static const GUID kMF_MtAudBps = { 0xf2deb57f, 0x40fa, 0x4764, { 0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69 } };
static const GUID kMF_MtAudBps2= { 0x1aab75c8, 0xcfef, 0x451c, { 0xab, 0x95, 0xac, 0x03, 0x4b, 0x8e, 0x17, 0x31 } };
static const GUID kMF_MtAudBlk = { 0x322de230, 0x9eeb, 0x43bd, { 0xab, 0x7a, 0xff, 0x41, 0x22, 0x51, 0x54, 0x1d } };
static const GUID kMF_MtIndep         = { 0xc9173739, 0x5e56, 0x461c, { 0xb7, 0x13, 0x46, 0xfb, 0x99, 0x5c, 0xb9, 0x5f } };
static const GUID kMF_RwHw            = { 0xa634a91c, 0x822b, 0x41b9, { 0xa4, 0x94, 0x4d, 0xe4, 0x64, 0x36, 0x12, 0xb0 } };
static const GUID kMF_SwDisableThrot  = { 0x08b845d8, 0x2b74, 0x4afe, { 0x9d, 0x53, 0xbe, 0x16, 0xd2, 0xd5, 0xae, 0x4f } };
static const GUID kMF_SrVidProc       = { 0xfb394f3d, 0xccf1, 0x42ee, { 0xbb, 0xb3, 0xf9, 0xb8, 0x45, 0xd5, 0x68, 0x1d } };
static const GUID kMF_DevSrcType      = { 0xc60ac5fe, 0x252a, 0x478f, { 0xa0, 0xef, 0xbc, 0x8f, 0xa5, 0xf7, 0xca, 0xd3 } };
static const GUID kMF_VidCapGuid      = { 0x8ac3587a, 0x4ae7, 0x42d8, { 0x99, 0xe0, 0x0a, 0x60, 0x13, 0xee, 0xf9, 0x0f } };
static const GUID kMF_VidCapFriendly  = { 0x60d0e559, 0x52f8, 0x4fa2, { 0xbb, 0xce, 0xac, 0xdb, 0x34, 0xa8, 0xec, 0x01 } };
static const GUID kMF_VidCapSymLink   = { 0x58f0aad8, 0x22bf, 0x4f8a, { 0xbb, 0x3d, 0xd2, 0xc4, 0x97, 0x8c, 0x6e, 0x2f } };
static const GUID kIID_IMF2DBuffer    = { 0x7dc9d5f9, 0x9ed9, 0x44ec, { 0x9b, 0xbf, 0x06, 0x00, 0xbb, 0x58, 0x9f, 0xbb } };

static void enable_thread_per_monitor_dpi(void) {
    typedef HANDLE (WINAPI *PFN_SetThreadDpiCtx)(HANDLE);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    PFN_SetThreadDpiCtx fn = (PFN_SetThreadDpiCtx)(void*)GetProcAddress(u32, "SetThreadDpiAwarenessContext");
    if (fn) {
        fn((HANDLE)(intptr_t)-4); /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
    }
}

typedef struct DibSurf {
    HDC      dc;
    HBITMAP  bmp;
    HBITMAP  old;
    uint8_t* px;
    int      w;
    int      h;
} DibSurf;

/* State shared between a compositor and one of its capture worker threads (camera or
 * window). Reference counted: the compositor and the worker each hold one reference and
 * whoever lets go last frees it. A worker stuck inside a driver call (a stalled Wi-Fi
 * camera in ReadSample, a hung app in PrintWindow) can therefore be abandoned safely
 * instead of having its lock and buffers freed underneath it. */
typedef struct AsyncSrc {
    volatile LONG    refs;
    volatile LONG    stop;
    CRITICAL_SECTION lock;
    HANDLE           wake;          /* window worker: compositor asks for a capture */
    wchar_t          dev_id[256];   /* camera worker: device to open */
    HWND volatile    target;        /* window worker: window to capture */
    DibSurf          ready;         /* latest delivered frame (under lock) */
    bool             ready_valid;
    int              cx, cy, cw, ch, ox, oy; /* window worker: client area + origin */
    volatile LONG    frames;        /* new frames delivered */
    volatile LONG64  last_qpc;      /* QPC time of the newest frame */
} AsyncSrc;

typedef struct RataScreenCap {
    wchar_t                 cur_dev_id[256];
    DibSurf                 dib;
    ID3D11Device*           d3d_dev;
    ID3D11DeviceContext*    d3d_ctx;
    IDXGIOutputDuplication* dxgi_dup;
    /* Two staging textures: each grab maps the copy queued on the previous one (already
     * finished by the GPU) instead of waiting for the copy it just queued. */
    ID3D11Texture2D*        staging_tex[2];
    bool                    stag_pending[2];
    int                     stag_cur;
    uint32_t                stag_w;
    uint32_t                stag_h;
    wchar_t                 dxgi_dev_name[64];
    bool                    dxgi_disabled;
    int                     dxgi_retry_cd;
    bool                    have_last_frame;
    bool                    use_async_win;

    /* Async window capture worker (PrintWindow) */
    AsyncSrc*               win;
    HANDLE                  win_thread;

    /* Async camera capture worker (non-blocking 60fps pipeline) */
    AsyncSrc*               cam;
    HANDLE                  cam_thread;

    /* Source frame accounting: how many genuinely new frames this source delivered.
     * Feeds the per-view FPS counters and the unlocked (variable) recording rate. */
    LONG                    frames_async;   /* frames of workers already let go */
    LONG                    frames_sync;    /* bumped on the compositor thread (DXGI / GDI) */
    LONG64                  last_frame_qpc; /* QPC time of the newest compositor-thread frame */
    uint32_t                sync_hash;      /* sparse hash of the last GDI / PrintWindow grab */
    uint32_t                view_hash;      /* sparse hash of the view's area in the last monitor grab */
    LONG                    img_new;        /* new desktop frames in the last monitor grab */
    LONG64                  last_acq_qpc;   /* when the last monitor grab was attempted */
    bool                    dirty_all;      /* ...and the whole monitor counts as changed */
    int                     dirty_n;        /* ...or only these monitor-relative rects */
    RECT                    dirty[32];
    bool                    drawn;          /* source was captured in the last composite */
    const AsyncSrc*         copied_src;     /* worker whose frame c->dib holds... */
    LONG                    copied_seq;     /* ...and which of its frames (a->frames) */
} RataScreenCap;

typedef struct RataScreenRec {
    CRITICAL_SECTION lock;
    volatile LONG    active;
    volatile LONG    stop_req;
    HANDLE           ready_ev;
    HANDLE           thread;

    uint32_t         out_w;
    uint32_t         out_h;
    uint32_t         fps;
    volatile LONG    fps_lock;      /* 1 = constant fps; 0 = follow the fastest view, capped at fps */
    uint32_t         bitrate_kbps;
    uint32_t         aac_sr;

    RataLayoutLayer  layers[RATA_MAX_LAYOUT_LAYERS];
    int              num_layers;

    float*           ring_lr;
    volatile LONG    ring_w;
    volatile LONG    ring_r;
    volatile LONG    push_sr;

    double           resamp_pos;
    float            prev_l;
    float            prev_r;
    bool             have_prev;
    int16_t          aud_pkt[SCR_AUDIO_PKT * 2];
    uint32_t         aud_pkt_fill;
    uint64_t         aud_frames_written;

    /* Audio the producer could not store (ring full). It becomes silence of the same
     * length at the point it was lost, so the audio timeline keeps its duration. The
     * producer publishes ring_w before gap_frames; the consumer reads them the other way. */
    volatile LONG    gap_frames;    /* source-rate frames lost, not yet turned into silence */
    volatile LONG    gap_pos;       /* ring write index where the loss happened */
    volatile LONG64  dropped_total; /* source-rate frames lost in this recording */

    /* A/V drift: video pts come from QPC, audio pts from the sample count of the audio
     * device clock. The resample ratio is trimmed so audio follows QPC time. */
    LONGLONG         drift_t0_qpc;
    LONGLONG         drift_last_qpc;
    uint64_t         drift_t0_out;
    double           drift_ema;     /* smoothed (audio time - real time), seconds */
    double           drift_e0;      /* that offset once settled: the start alignment */
    bool             drift_armed;
    double           drift_corr;    /* fractional ratio trim, clamped to +-0.1% */
    double           drift_integ;   /* integral part of drift_corr */

    bool             has_error;
    uint32_t         actual_fps;
    uint64_t         elapsed_ms;
    uint64_t         frames_written;
    wchar_t          out_file[260];
    char             status_text[96];
} RataScreenRec;

typedef struct RataScreenPreview {
    CRITICAL_SECTION lock;
    volatile LONG    target_node;
    volatile LONG    stop_req;
    volatile LONG    release_req;
    volatile LONG    seq;
    HANDLE           wake_ev;
    HANDLE           released_ev;
    HANDLE           thread;

    RataLayoutLayer  layers[RATA_MAX_LAYOUT_LAYERS];
    int              num_layers;
    uint32_t         out_w;
    uint32_t         out_h;

    uint32_t*        px;
    uint32_t         pw;
    uint32_t         ph;
    bool             valid;
} RataScreenPreview;

static RataScreenRec     g_recs[RATA_MAX_NODES];
static RataScreenPreview g_pv;
static bool              g_scr_inited = false;
static volatile LONG     g_cam_err_hr = 0;  /* last camera open failure, 0 once frames flow */

/* ---- Per-view source FPS ------------------------------------------------------------ */

/* Live source rate of every view of a node, published by whichever thread is compositing
 * that node (the preview thread, or the recorder while recording). */
typedef struct ViewFpsPub {
    volatile LONG cur[RATA_MAX_LAYOUT_LAYERS];
    volatile LONG peak[RATA_MAX_LAYOUT_LAYERS];
    volatile LONG count;
    volatile LONG stamp_ms;
} ViewFpsPub;
static ViewFpsPub g_view_fps[RATA_MAX_NODES];

/* Per-compositor measuring state (one per layer slot). */
typedef struct ViewFpsMeter {
    wchar_t  dev_id[256];
    LONG     last_total;
    uint64_t win_start_ms;
    uint32_t cur;
    uint32_t peak;
    bool     primed;
} ViewFpsMeter;

static uint32_t dib_sparse_hash(const DibSurf* d) {
    if (!d || !d->px || d->w <= 0 || d->h <= 0) return 0u;
    size_t total = (size_t)d->w * (size_t)d->h;
    size_t step  = (total > 2048u) ? (total / 2048u) : 1u;
    const uint32_t* p = (const uint32_t*)d->px;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < total; i += step) {
        h ^= (p[i] & 0x00FFFFFFu);
        h *= 16777619u;
    }
    return h;
}

static inline LONG64 qpc_now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (LONG64)t.QuadPart;
}

/* A worker thread (camera / window) delivered a new frame. */
static void async_note_frame(AsyncSrc* a) {
    InterlockedExchange64(&a->last_qpc, qpc_now());
    InterlockedIncrement(&a->frames);
}

/* The compositor thread grabbed `n` new frames itself (DXGI / GDI). */
static void cap_note_frames_sync(RataScreenCap* c, LONG n) {
    if (n <= 0) return;
    c->last_frame_qpc = qpc_now();
    c->frames_sync += n;
}

/* Frames delivered by this cap's workers (current ones plus those already let go). */
static LONG cap_async_frames(RataScreenCap* c) {
    LONG n = c->frames_async;
    if (c->cam) n += InterlockedCompareExchange(&c->cam->frames, 0, 0);
    if (c->win) n += InterlockedCompareExchange(&c->win->frames, 0, 0);
    return n;
}

/* QPC time of the newest frame from any of this cap's sources. */
static LONG64 cap_last_frame_qpc(RataScreenCap* c) {
    LONG64 q = c->last_frame_qpc;
    if (c->cam) { LONG64 v = InterlockedCompareExchange64(&c->cam->last_qpc, 0, 0); if (v > q) q = v; }
    if (c->win) { LONG64 v = InterlockedCompareExchange64(&c->win->last_qpc, 0, 0); if (v > q) q = v; }
    return q;
}

/* Count a synchronous grab only when its content actually changed. */
static void cap_note_sync_if_changed(RataScreenCap* c, const DibSurf* d) {
    uint32_t h = dib_sparse_hash(d);
    if (h != c->sync_hash) {
        c->sync_hash = h;
        cap_note_frames_sync(c, 1);
    }
}

static LONG cap_frame_total(RataScreenCap* c) {
    return cap_async_frames(c) + c->frames_sync;
}

/* Update the per-layer meters after a composite and publish them for `node_idx`. */
static void view_fps_update(ViewFpsMeter* m, const RataLayoutLayer* layers, int n,
                            RataScreenCap* caps, int node_idx) {
    uint64_t now_ms = GetTickCount64();
    bool publish = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
        ViewFpsMeter* v = &m[k];
        LONG total = cap_frame_total(&caps[k]);
        if (!v->primed || wcscmp(v->dev_id, layers[k].dev_id) != 0) {
            wcsncpy(v->dev_id, layers[k].dev_id, 255);
            v->dev_id[255]  = L'\0';
            v->last_total   = total;
            v->win_start_ms = now_ms;
            v->cur = v->peak = 0u;
            v->primed = true;
            publish = true;
            continue;
        }
        uint64_t dt = now_ms - v->win_start_ms;
        if (dt >= 1000u) {
            uint32_t frames = (uint32_t)(total - v->last_total);
            bool live = caps[k].drawn && !layers[k].hidden && !layers[k].black;
            v->cur = live ? (uint32_t)((frames * 1000ull + dt / 2u) / dt) : 0u;
            if (v->cur > v->peak) v->peak = v->cur;
            v->last_total   = total;
            v->win_start_ms = now_ms;
            publish = true;
        }
    }
    if (node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    ViewFpsPub* pub = &g_view_fps[node_idx];
    if (publish || InterlockedCompareExchange(&pub->count, 0, 0) != n) {
        for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
            InterlockedExchange(&pub->cur[k],  (LONG)m[k].cur);
            InterlockedExchange(&pub->peak[k], (LONG)m[k].peak);
        }
        InterlockedExchange(&pub->count, n);
    }
    InterlockedExchange(&pub->stamp_ms, (LONG)(DWORD)now_ms);
}

static HRESULT mt_set_u64_pair(IMFMediaType* mt, REFGUID k, UINT32 hi, UINT32 lo) {
    return IMFMediaType_SetUINT64(mt, k, ((UINT64)hi << 32) | (UINT64)lo);
}

static uint32_t make_even_u32(uint32_t v, uint32_t lo, uint32_t hi) {
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    v &= ~1u;
    if (v < lo) v = (lo + 1u) & ~1u;
    return v;
}

typedef struct MonFindCtx {
    const wchar_t* target_dev;
    RECT           rc;
    wchar_t        szDevice[64];
    bool           found;
    RECT           prim_rc;
    wchar_t        prim_dev[64];
    bool           have_prim;
} MonFindCtx;

static BOOL CALLBACK find_mon_cb(HMONITOR hm, HDC hdc, LPRECT prc, LPARAM lp) {
    (void)hdc; (void)prc;
    MonFindCtx* c = (MonFindCtx*)lp;
    MONITORINFOEXW mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hm, (LPMONITORINFO)&mi)) return TRUE;

    if (!c->have_prim || (mi.dwFlags & MONITORINFOF_PRIMARY)) {
        c->prim_rc = mi.rcMonitor;
        wcsncpy(c->prim_dev, mi.szDevice, 63);
        c->prim_dev[63] = L'\0';
        c->have_prim = true;
    }
    if (c->target_dev && c->target_dev[0] && _wcsicmp(mi.szDevice, c->target_dev) == 0) {
        c->rc = mi.rcMonitor;
        wcsncpy(c->szDevice, mi.szDevice, 63);
        c->szDevice[63] = L'\0';
        c->found = true;
        return FALSE;
    }
    return TRUE;
}

typedef struct WinFindCtx {
    const wchar_t* exe;
    const wchar_t* title_hint;
    HWND           best_exact;
    HWND           best_fallback;
    int64_t        best_area;
} WinFindCtx;

static const wchar_t* wbasename(const wchar_t* p) {
    if (!p) return L"";
    const wchar_t* s = wcsrchr(p, L'\\');
    return s ? (s + 1) : p;
}

static BOOL CALLBACK find_win_cb(HWND hw, LPARAM lp) {
    WinFindCtx* c = (WinFindCtx*)lp;
    if (!IsWindowVisible(hw)) return TRUE;
    LONG ex = GetWindowLongW(hw, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hw, 14, &cloaked, sizeof(cloaked))) && cloaked != 0) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hw, &pid);
    if (!pid) return TRUE;
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return TRUE;
    wchar_t full[MAX_PATH] = L"";
    DWORD sz = MAX_PATH;
    BOOL got = QueryFullProcessImageNameW(hp, 0, full, &sz);
    CloseHandle(hp);
    if (!got || !full[0]) return TRUE;
    if (_wcsicmp(wbasename(full), c->exe) != 0) return TRUE;

    wchar_t title[128] = L"";
    GetWindowTextW(hw, title, 128);
    if (!title[0]) return TRUE;

    if (c->title_hint && c->title_hint[0]) {
        if (_wcsnicmp(title, c->title_hint, wcslen(c->title_hint)) == 0) {
            c->best_exact = hw;
            return FALSE;
        }
    }
    RECT rc = {0};
    GetWindowRect(hw, &rc);
    int64_t area = (int64_t)(rc.right - rc.left) * (int64_t)(rc.bottom - rc.top);
    if (!c->best_fallback || area > c->best_area) {
        c->best_fallback = hw;
        c->best_area = area;
    }
    return TRUE;
}

static void parse_win_dev_id(const wchar_t* dev_id, wchar_t* out_exe, size_t exe_cap,
                             wchar_t* out_title, size_t title_cap) {
    out_exe[0] = L'\0';
    out_title[0] = L'\0';
    if (!dev_id || wcsncmp(dev_id, L"WIN:", 4) != 0) return;
    const wchar_t* p = dev_id + 4;
    const wchar_t* sep = wcschr(p, L'|');
    if (sep) {
        size_t len = (size_t)(sep - p);
        if (len >= exe_cap) len = exe_cap - 1;
        wcsncpy(out_exe, p, len);
        out_exe[len] = L'\0';
        wcsncpy(out_title, sep + 1, title_cap - 1);
        out_title[title_cap - 1] = L'\0';
    } else {
        wcsncpy(out_exe, p, exe_cap - 1);
        out_exe[exe_cap - 1] = L'\0';
    }
}

static HWND find_target_window(const wchar_t* dev_id) {
    wchar_t exe[128], title[128];
    parse_win_dev_id(dev_id, exe, 128, title, 128);
    if (!exe[0]) return NULL;
    WinFindCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.exe = exe;
    ctx.title_hint = title;
    EnumWindows(find_win_cb, (LPARAM)&ctx);
    return ctx.best_exact ? ctx.best_exact : ctx.best_fallback;
}

static void find_target_monitor(const wchar_t* dev_id, RECT* out_rc, wchar_t* out_dev, size_t dev_cap) {
    MonFindCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    if (dev_id && wcsncmp(dev_id, L"MON:", 4) == 0) {
        ctx.target_dev = dev_id + 4;
    }
    EnumDisplayMonitors(NULL, NULL, find_mon_cb, (LPARAM)&ctx);
    if (ctx.found) {
        if (out_rc) *out_rc = ctx.rc;
        if (out_dev) { wcsncpy(out_dev, ctx.szDevice, dev_cap - 1); out_dev[dev_cap - 1] = L'\0'; }
    } else if (ctx.have_prim) {
        if (out_rc) *out_rc = ctx.prim_rc;
        if (out_dev) { wcsncpy(out_dev, ctx.prim_dev, dev_cap - 1); out_dev[dev_cap - 1] = L'\0'; }
    } else {
        if (out_rc) *out_rc = (RECT){ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        if (out_dev && dev_cap > 0) out_dev[0] = L'\0';
    }
}

static void get_aspect_pair(RataScreenAspect asp, uint32_t sw, uint32_t sh, uint32_t* an, uint32_t* ad) {
    switch (asp) {
        case RATA_ASP_16_9:  *an = 16u; *ad = 9u;  break;
        case RATA_ASP_16_10: *an = 16u; *ad = 10u; break;
        case RATA_ASP_4_3:   *an = 4u;  *ad = 3u;  break;
        case RATA_ASP_21_9:  *an = 21u; *ad = 9u;  break;
        case RATA_ASP_9_16:  *an = 9u;  *ad = 16u; break;
        case RATA_ASP_1_1:   *an = 1u;  *ad = 1u;  break;
        default:             *an = sw;  *ad = sh;  break;
    }
}

typedef struct CamDimEntry {
    wchar_t  dev_id[256];
    uint32_t w;
    uint32_t h;
} CamDimEntry;

static CamDimEntry g_cam_dims[16];
static int         g_cam_dim_cnt = 0;

static void cam_cache_set_dims(const wchar_t* dev_id, uint32_t w, uint32_t h) {
    if (!dev_id || !dev_id[0] || w < 16u || h < 16u) return;
    if (g_scr_inited) EnterCriticalSection(&g_pv.lock);
    for (int i = 0; i < g_cam_dim_cnt; i++) {
        if (_wcsicmp(g_cam_dims[i].dev_id, dev_id) == 0) {
            g_cam_dims[i].w = w; g_cam_dims[i].h = h;
            if (g_scr_inited) LeaveCriticalSection(&g_pv.lock);
            return;
        }
    }
    if (g_cam_dim_cnt < 16) {
        wcsncpy(g_cam_dims[g_cam_dim_cnt].dev_id, dev_id, 255);
        g_cam_dims[g_cam_dim_cnt].dev_id[255] = L'\0';
        g_cam_dims[g_cam_dim_cnt].w = w;
        g_cam_dims[g_cam_dim_cnt].h = h;
        g_cam_dim_cnt++;
    }
    if (g_scr_inited) LeaveCriticalSection(&g_pv.lock);
}

static bool cam_cache_get_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h) {
    if (!dev_id || !dev_id[0]) return false;
    bool ok = false;
    if (g_scr_inited) EnterCriticalSection(&g_pv.lock);
    for (int i = 0; i < g_cam_dim_cnt; i++) {
        if (_wcsicmp(g_cam_dims[i].dev_id, dev_id) == 0 && g_cam_dims[i].w >= 16u && g_cam_dims[i].h >= 16u) {
            *out_w = g_cam_dims[i].w;
            *out_h = g_cam_dims[i].h;
            ok = true;
            break;
        }
    }
    if (g_scr_inited) LeaveCriticalSection(&g_pv.lock);
    return ok;
}

bool rata_screen_get_cached_cam_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h) {
    return cam_cache_get_dims(dev_id, out_w, out_h);
}

void rata_screen_set_cached_cam_dims(const wchar_t* dev_id, uint32_t w, uint32_t h) {
    cam_cache_set_dims(dev_id, w, h);
}

/* Cameras already probed once for their size, and number of capture workers that
 * currently hold each camera open (so the device list never opens it concurrently). */
typedef struct CamUseEntry {
    wchar_t dev_id[256];
    bool    probed;
    LONG    open_cnt;
} CamUseEntry;

static CamUseEntry      g_cam_use[16];
static int              g_cam_use_cnt = 0;
static CRITICAL_SECTION g_cam_use_lock;
static LONG             g_cam_use_lock_state = 0; /* 0 = uninit, 1 = initializing, 2 = ready */

static void cam_use_lock(void) {
    if (InterlockedCompareExchange(&g_cam_use_lock_state, 0, 0) != 2) {
        if (InterlockedCompareExchange(&g_cam_use_lock_state, 1, 0) == 0) {
            InitializeCriticalSection(&g_cam_use_lock);
            InterlockedExchange(&g_cam_use_lock_state, 2);
        } else {
            while (InterlockedCompareExchange(&g_cam_use_lock_state, 0, 0) != 2) Sleep(0);
        }
    }
    EnterCriticalSection(&g_cam_use_lock);
}

static CamUseEntry* cam_use_find(const wchar_t* dev_id, bool create) {
    for (int i = 0; i < g_cam_use_cnt; i++) {
        if (_wcsicmp(g_cam_use[i].dev_id, dev_id) == 0) return &g_cam_use[i];
    }
    if (!create || g_cam_use_cnt >= 16) return NULL;
    CamUseEntry* e = &g_cam_use[g_cam_use_cnt++];
    memset(e, 0, sizeof(*e));
    wcsncpy(e->dev_id, dev_id, 255);
    e->dev_id[255] = L'\0';
    return e;
}

static void cam_use_mark_open(const wchar_t* dev_id, bool open) {
    if (!dev_id || !dev_id[0]) return;
    cam_use_lock();
    CamUseEntry* e = cam_use_find(dev_id, true);
    if (e) {
        if (open) { e->open_cnt++; e->probed = true; }
        else if (e->open_cnt > 0) e->open_cnt--;
    }
    LeaveCriticalSection(&g_cam_use_lock);
}

bool rata_screen_cam_probe_claim(const wchar_t* dev_id) {
    if (!dev_id || !dev_id[0]) return false;
    bool ok = false;
    cam_use_lock();
    CamUseEntry* e = cam_use_find(dev_id, true);
    if (e && !e->probed && e->open_cnt == 0) {
        e->probed = true;
        ok = true;
    }
    LeaveCriticalSection(&g_cam_use_lock);
    return ok;
}

static void get_source_native_size(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h) {
    uint32_t sw = 1920u, sh = 1080u;
    if (dev_id && wcsncmp(dev_id, L"CAM:", 4) == 0) {
        sw = 1280u; sh = 720u;
        cam_cache_get_dims(dev_id, &sw, &sh);
    } else if (dev_id && wcsncmp(dev_id, L"WIN:", 4) == 0) {
        HWND hw = find_target_window(dev_id);
        if (hw && !IsIconic(hw)) {
            RECT rc = {0};
            if (FAILED(DwmGetWindowAttribute(hw, 9, &rc, sizeof(rc)))) {
                GetWindowRect(hw, &rc);
            }
            if (rc.right - rc.left >= 64 && rc.bottom - rc.top >= 48) {
                sw = (uint32_t)(rc.right - rc.left);
                sh = (uint32_t)(rc.bottom - rc.top);
            }
        }
    } else if (dev_id && wcsncmp(dev_id, L"MON:", 4) == 0) {
        RECT rc = {0};
        find_target_monitor(dev_id, &rc, NULL, 0);
        if (rc.right - rc.left >= 64 && rc.bottom - rc.top >= 48) {
            sw = (uint32_t)(rc.right - rc.left);
            sh = (uint32_t)(rc.bottom - rc.top);
        }
    }
    *out_w = sw;
    *out_h = sh;
}

void rata_screen_resolve_dims(const RataNode* nd, uint32_t* out_w, uint32_t* out_h) {
    uint32_t sw = 1920u, sh = 1080u;
    if (nd && nd->kind == RATA_NODE_SCREEN) {
        get_source_native_size(nd->dev_id, &sw, &sh);
    }

    uint32_t an = sw, ad = sh;
    if (nd) get_aspect_pair(nd->scr_aspect, sw, sh, &an, &ad);

    uint32_t ow = sw, oh = sh;
    RataScreenResPreset res = nd ? nd->scr_res : RATA_SCR_RES_1080P;
    if (nd && nd->kind == RATA_NODE_LAYOUT && res == RATA_SCR_RES_NATIVE) {
        res = RATA_SCR_RES_1080P;
    }

    if (res == RATA_SCR_RES_CUSTOM && nd && nd->scr_w >= 160u && nd->scr_h >= 120u) {
        ow = nd->scr_w;
        oh = nd->scr_h;
        if (nd->scr_aspect != RATA_ASP_SOURCE) {
            oh = (uint32_t)(((uint64_t)ow * ad + an / 2u) / an);
        }
    } else if (res == RATA_SCR_RES_NATIVE) {
        if (!nd || nd->scr_aspect == RATA_ASP_SOURCE) {
            ow = sw;
            oh = sh;
        } else if (an < ad) {
            ow = (sh < sw) ? sh : sw;
            oh = (uint32_t)(((uint64_t)ow * ad + an / 2u) / an);
        } else {
            oh = sh;
            ow = (uint32_t)(((uint64_t)oh * an + ad / 2u) / ad);
        }
    } else {
        uint32_t base = 1080u;
        if (res == RATA_SCR_RES_480P)       base = 480u;
        else if (res == RATA_SCR_RES_720P)  base = 720u;
        else if (res == RATA_SCR_RES_1080P) base = 1080u;
        else if (res == RATA_SCR_RES_1440P) base = 1440u;
        else if (res == RATA_SCR_RES_2160P) base = 2160u;

        if (an < ad) {
            ow = base;
            oh = (uint32_t)(((uint64_t)ow * ad + an / 2u) / an);
        } else {
            oh = base;
            ow = (uint32_t)(((uint64_t)oh * an + ad / 2u) / ad);
        }
    }

    if (ow > 3840u || oh > 3840u) {
        double s = (ow >= oh) ? (3840.0 / (double)ow) : (3840.0 / (double)oh);
        ow = (uint32_t)round((double)ow * s);
        oh = (uint32_t)round((double)oh * s);
    }
    ow = make_even_u32(ow, 160u, 3840u);
    oh = make_even_u32(oh, 120u, 3840u);

    if (out_w) *out_w = ow;
    if (out_h) *out_h = oh;
}

void rata_screen_get_save_dir(const RataNode* nd, wchar_t* out, size_t cap) {
    if (!out || cap == 0) return;
    if (nd && nd->scr_out_dir[0]) {
        wcsncpy(out, nd->scr_out_dir, cap - 1);
        out[cap - 1] = L'\0';
        return;
    }
    wchar_t base[MAX_PATH] = L"";
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_MYVIDEO, NULL, SHGFP_TYPE_CURRENT, base)) && base[0]) {
        _snwprintf(out, cap - 1, L"%ls\\RATA", base);
        out[cap - 1] = L'\0';
        return;
    }
    wchar_t prof[MAX_PATH] = L"";
    if (GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH) > 0) {
        _snwprintf(out, cap - 1, L"%ls\\Videos\\RATA", prof);
        out[cap - 1] = L'\0';
        return;
    }
    wcsncpy(out, L".", cap - 1);
    out[cap - 1] = L'\0';
}

void rata_screen_eval_light_curve_lut(const RataEqCurve* curve, uint8_t out_lut[256]) {
    if (!out_lut) return;
    if (!curve || !curve->enabled || curve->num_pts < 2) {
        for (int i = 0; i < 256; i++) out_lut[i] = (uint8_t)i;
        return;
    }
    for (int i = 0; i < 256; i++) {
        float y = rata_eq_eval(curve, (float)i / 255.0f);
        int iv = (int)lrintf(y);
        if (iv < 0) iv = 0;
        if (iv > 255) iv = 255;
        out_lut[i] = (uint8_t)iv;
    }
}

float rata_screen_get_aspect_float(const RataNode* screen_nd, RataScreenAspect asp) {
    if (asp == RATA_ASP_FREE) return 0.0f;
    if (asp != RATA_ASP_SOURCE) {
        uint32_t an = 16u, ad = 9u;
        get_aspect_pair(asp, 16u, 9u, &an, &ad);
        return (ad > 0u) ? ((float)an / (float)ad) : (16.0f / 9.0f);
    }
    uint32_t sw = 1920u, sh = 1080u;
    if (screen_nd) get_source_native_size(screen_nd->dev_id, &sw, &sh);
    float cw = (screen_nd && screen_nd->scr_crop_w >= 0.05f && screen_nd->scr_crop_w <= 1.0f) ? screen_nd->scr_crop_w : 1.0f;
    float ch = (screen_nd && screen_nd->scr_crop_h >= 0.05f && screen_nd->scr_crop_h <= 1.0f) ? screen_nd->scr_crop_h : 1.0f;
    float num = (float)(sw ? sw : 1920u) * cw;
    float den = (float)(sh ? sh : 1080u) * ch;
    return (den > 1.0f) ? (num / den) : (16.0f / 9.0f);
}

static void fill_layer_source_props(RataLayoutLayer* l, const RataNode* src) {
    wcsncpy(l->dev_id, src->dev_id, 255);
    l->dev_id[255] = L'\0';
    l->cursor = src->scr_cursor;
    l->crop_w = (src->scr_crop_w >= 0.05f && src->scr_crop_w <= 1.0f) ? src->scr_crop_w : 1.0f;
    l->crop_h = (src->scr_crop_h >= 0.05f && src->scr_crop_h <= 1.0f) ? src->scr_crop_h : 1.0f;
    l->crop_x = (src->scr_crop_x >= 0.0f && src->scr_crop_x <= 1.0f - l->crop_w) ? src->scr_crop_x : (1.0f - l->crop_w);
    l->crop_y = (src->scr_crop_y >= 0.0f && src->scr_crop_y <= 1.0f - l->crop_h) ? src->scr_crop_y : (1.0f - l->crop_h);
    if (l->crop_x < 0.0f) l->crop_x = 0.0f;
    if (l->crop_y < 0.0f) l->crop_y = 0.0f;
    l->outline_on  = src->scr_outline_on;
    l->outline_px  = (src->scr_outline_px >= 1u && src->scr_outline_px <= 24u) ? src->scr_outline_px : 3u;
    l->outline_rgb = src->scr_outline_rgb & 0x00FFFFFFu;
    l->hsl_on      = src->scr_hsl_on;
    l->hue    = src->scr_hue;
    l->sat    = src->scr_sat;
    l->light  = src->scr_light;
    if (src->scr_curve.num_pts >= 2) {
        l->curve = src->scr_curve;
    } else {
        rata_light_curve_init_default(&l->curve);
        l->curve.enabled = src->scr_curve.enabled;
    }
}

int rata_screen_collect_layout_layers(const RataAppState* st, int layout_node_idx,
                                      int* out_wire_idxs, RataLayoutLayer* out_layers, int max_layers) {
    if (!st || layout_node_idx < 0 || layout_node_idx >= RATA_MAX_NODES ||
        !st->nodes[layout_node_idx].used || max_layers <= 0) {
        return 0;
    }
    int widxs[RATA_MAX_WIRES];
    int cnt = 0;
    for (int w = 0; w < RATA_MAX_WIRES; w++) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->dst_node != layout_node_idx || wr->dst_pin != 0) continue;
        if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES) continue;
        const RataNode* src = &st->nodes[wr->src_node];
        if (!src->used || src->kind != RATA_NODE_SCREEN) continue;
        widxs[cnt++] = w;
    }
    for (int i = 1; i < cnt; i++) {
        int kw = widxs[i];
        int kz = st->wires[kw].vid_z;
        int j = i - 1;
        while (j >= 0 && st->wires[widxs[j]].vid_z > kz) {
            widxs[j + 1] = widxs[j];
            j--;
        }
        widxs[j + 1] = kw;
    }

    int out_n = (cnt < max_layers) ? cnt : max_layers;
    for (int i = 0; i < out_n; i++) {
        int wi = widxs[i];
        const RataWire* wr  = &st->wires[wi];
        const RataNode* src = &st->nodes[wr->src_node];
        if (out_wire_idxs) out_wire_idxs[i] = wi;
        if (out_layers) {
            RataLayoutLayer* l = &out_layers[i];
            memset(l, 0, sizeof(*l));
            fill_layer_source_props(l, src);
            l->aspect = wr->vid_aspect;
            l->fit    = wr->vid_fit;
            l->x      = wr->vid_x;
            l->y      = wr->vid_y;
            l->w      = (wr->vid_w >= 0.05f) ? wr->vid_w : 1.0f;
            l->h      = (wr->vid_h >= 0.05f) ? wr->vid_h : 1.0f;
            l->black  = wr->vid_black || src->muted;
            l->hidden = wr->vid_hidden || wr->muted;
        }
    }
    return out_n;
}

static void dib_free(DibSurf* d) {
    if (d->dc) {
        if (d->old) SelectObject(d->dc, d->old);
        DeleteDC(d->dc);
    }
    if (d->bmp) DeleteObject(d->bmp);
    memset(d, 0, sizeof(*d));
}

static bool dib_ensure(DibSurf* d, int w, int h) {
    if (w < 2) w = 2;
    if (h < 2) h = 2;
    if (d->dc && d->w == w && d->h == h && d->px) return true;
    dib_free(d);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC sdc = GetDC(NULL);
    d->dc = CreateCompatibleDC(sdc);
    void* bits = NULL;
    d->bmp = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, sdc);
    if (!d->dc || !d->bmp || !bits) {
        dib_free(d);
        return false;
    }
    d->old = (HBITMAP)SelectObject(d->dc, d->bmp);
    d->px  = (uint8_t*)bits;
    d->w   = w;
    d->h   = h;
    return true;
}

static void release_cap_dxgi(RataScreenCap* c) {
    for (int i = 0; i < 2; i++) {
        if (c->staging_tex[i]) { ID3D11Texture2D_Release(c->staging_tex[i]); c->staging_tex[i] = NULL; }
        c->stag_pending[i] = false;
    }
    if (c->dxgi_dup)   { IDXGIOutputDuplication_Release(c->dxgi_dup); c->dxgi_dup = NULL; }
    if (c->d3d_ctx)     { ID3D11DeviceContext_Release(c->d3d_ctx); c->d3d_ctx = NULL; }
    if (c->d3d_dev)     { ID3D11Device_Release(c->d3d_dev); c->d3d_dev = NULL; }
    c->stag_w = c->stag_h = 0;
}

static AsyncSrc* async_src_create(void) {
    AsyncSrc* a = (AsyncSrc*)calloc(1, sizeof(AsyncSrc));
    if (!a) return NULL;
    a->refs = 1;
    InitializeCriticalSection(&a->lock);
    return a;
}

static void async_src_release(AsyncSrc* a) {
    if (!a || InterlockedDecrement(&a->refs) != 0) return;
    DeleteCriticalSection(&a->lock);
    dib_free(&a->ready);
    if (a->wake) CloseHandle(a->wake);
    free(a);
}

/* Start `proc` on a new reference to `a`; returns the thread handle or NULL. */
static HANDLE async_src_spawn(AsyncSrc* a, LPTHREAD_START_ROUTINE proc) {
    InterlockedIncrement(&a->refs);
    HANDLE th = CreateThread(NULL, 0, proc, a, 0, NULL);
    if (!th) async_src_release(a);
    return th;
}

/* Ask a worker to stop and let go of it. A worker that does not exit in time keeps its
 * own reference and frees the shared state when it finally returns. */
static void async_src_stop(RataScreenCap* c, AsyncSrc** slot, HANDLE* th, DWORD wait_ms) {
    AsyncSrc* a = *slot;
    if (!a) return;
    InterlockedExchange(&a->stop, 1);
    if (a->wake) SetEvent(a->wake);
    if (*th) {
        DWORD wr = WaitForSingleObject(*th, wait_ms);
        CAM_DBG("[async] stop worker -> %s\n", wr == WAIT_OBJECT_0 ? "exited" : "TIMEOUT (left running, detached)");
        (void)wr;
        CloseHandle(*th);
        *th = NULL;
    }
    c->frames_async += InterlockedCompareExchange(&a->frames, 0, 0);
    LONG64 q = InterlockedCompareExchange64(&a->last_qpc, 0, 0);
    if (q > c->last_frame_qpc) c->last_frame_qpc = q;
    if (c->copied_src == a) c->copied_src = NULL; /* its address may be reused */
    *slot = NULL;
    async_src_release(a);
}

static void stop_win_async(RataScreenCap* c) {
    async_src_stop(c, &c->win, &c->win_thread, 2000);
}

static void stop_cam_async(RataScreenCap* c) {
    async_src_stop(c, &c->cam, &c->cam_thread, 2500);
    InterlockedExchange(&g_cam_err_hr, 0);
}

static void cap_free(RataScreenCap* c) {
    stop_win_async(c);
    stop_cam_async(c);
    dib_free(&c->dib);
    release_cap_dxgi(c);
    memset(c, 0, sizeof(*c));
}

static bool ensure_cap_dxgi(RataScreenCap* c, const wchar_t* dev_name) {
    if (c->dxgi_disabled) {
        if (c->dxgi_retry_cd > 0) {
            c->dxgi_retry_cd--;
            return false;
        }
        c->dxgi_disabled = false;
    }
    if (c->dxgi_dup && _wcsicmp(c->dxgi_dev_name, dev_name) == 0) return true;
    release_cap_dxgi(c);

    IDXGIFactory1* fac = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&fac)) || !fac) {
        c->dxgi_disabled = true;
        c->dxgi_retry_cd = 120;
        return false;
    }

    bool ok = false;
    bool access_err = false;
    IDXGIAdapter1* adap = NULL;
    for (UINT ai = 0; IDXGIFactory1_EnumAdapters1(fac, ai, &adap) != DXGI_ERROR_NOT_FOUND; ai++) {
        IDXGIOutput* out = NULL;
        for (UINT oi = 0; IDXGIAdapter1_EnumOutputs(adap, oi, &out) != DXGI_ERROR_NOT_FOUND; oi++) {
            DXGI_OUTPUT_DESC od;
            if (SUCCEEDED(IDXGIOutput_GetDesc(out, &od)) && _wcsicmp(od.DeviceName, dev_name) == 0) {
                ID3D11Device* dev = NULL;
                ID3D11DeviceContext* ctx = NULL;
                if (SUCCEEDED(D3D11CreateDevice((IDXGIAdapter*)adap, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0,
                                                NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx)) && dev) {
                    IDXGIOutput1* out1 = NULL;
                    IDXGIOutputDuplication* dup = NULL;
                    if (SUCCEEDED(IDXGIOutput_QueryInterface(out, &IID_IDXGIOutput1, (void**)&out1)) && out1) {
                        HRESULT hr = IDXGIOutput1_DuplicateOutput(out1, (IUnknown*)dev, &dup);
                        IDXGIOutput1_Release(out1);
                        if (SUCCEEDED(hr) && dup) {
                            c->d3d_dev  = dev;
                            c->d3d_ctx  = ctx;
                            c->dxgi_dup = dup;
                            wcsncpy(c->dxgi_dev_name, dev_name, 63);
                            c->dxgi_dev_name[63] = L'\0';
                            ok = true;
                        } else {
                            if (ctx) ID3D11DeviceContext_Release(ctx);
                            ID3D11Device_Release(dev);
                            access_err = true;
                        }
                    } else {
                        if (ctx) ID3D11DeviceContext_Release(ctx);
                        ID3D11Device_Release(dev);
                    }
                }
            }
            IDXGIOutput_Release(out);
            if (ok || access_err) break;
        }
        IDXGIAdapter1_Release(adap);
        if (ok || access_err) break;
    }
    if (!ok && access_err) {
        c->dxgi_disabled = true;
        c->dxgi_retry_cd = 60;
    }
    IDXGIFactory1_Release(fac);
    return ok;
}

/* Record which parts of the monitor changed in the frame just acquired, so a window view
 * only counts frames in which its own area changed. */
static void collect_dxgi_dirty(RataScreenCap* c, const DXGI_OUTDUPL_FRAME_INFO* fi) {
    c->dirty_all = false;
    c->dirty_n   = 0;
    if (fi->TotalMetadataBufferSize == 0u) { c->dirty_all = true; return; }
    const int cap_n = (int)(sizeof(c->dirty) / sizeof(c->dirty[0]));

    DXGI_OUTDUPL_MOVE_RECT mv[16];
    UINT need = 0;
    HRESULT hr = IDXGIOutputDuplication_GetFrameMoveRects(c->dxgi_dup, (UINT)sizeof(mv), mv, &need);
    if (FAILED(hr)) { c->dirty_all = true; return; }
    for (UINT i = 0; i < need / (UINT)sizeof(mv[0]) && c->dirty_n < cap_n; i++) {
        c->dirty[c->dirty_n++] = mv[i].DestinationRect;
    }

    RECT dr[32];
    need = 0;
    hr = IDXGIOutputDuplication_GetFrameDirtyRects(c->dxgi_dup, (UINT)sizeof(dr), dr, &need);
    if (FAILED(hr)) { c->dirty_all = true; return; }
    for (UINT i = 0; i < need / (UINT)sizeof(dr[0]); i++) {
        if (c->dirty_n >= cap_n) { c->dirty_all = true; return; }
        c->dirty[c->dirty_n++] = dr[i];
    }
}

/* Did the last monitor grab of `c` change anything inside `clip` (monitor-relative)? */
static bool cap_dirty_hits(const RataScreenCap* c, const RECT* clip) {
    if (c->img_new <= 0) return false;
    if (c->dirty_all) return true;
    RECT tmp;
    for (int i = 0; i < c->dirty_n; i++) {
        if (IntersectRect(&tmp, &c->dirty[i], clip)) return true;
    }
    return false;
}

/* Sparse (48 x 48 grid) hash of a region of a DIB. */
static uint32_t dib_region_hash(const DibSurf* d, RECT r) {
    if (!d || !d->px) return 0u;
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    if (r.right > d->w) r.right = d->w;
    if (r.bottom > d->h) r.bottom = d->h;
    int rw = (int)(r.right - r.left), rh = (int)(r.bottom - r.top);
    if (rw <= 0 || rh <= 0) return 0u;
    uint32_t h = 2166136261u;
    for (int gy = 0; gy < 48; gy++) {
        int y = (int)r.top + (int)(((int64_t)(2 * gy + 1) * rh) / 96);
        const uint32_t* row = (const uint32_t*)(d->px + (size_t)y * (size_t)d->w * 4u);
        for (int gx = 0; gx < 48; gx++) {
            int x = (int)r.left + (int)(((int64_t)(2 * gx + 1) * rw) / 96);
            h ^= (row[x] & 0x00FFFFFFu);
            h *= 16777619u;
        }
    }
    return h;
}

/* Count a new frame for view `c` if monitor grab `src` (may be c itself) changed the
 * pixels the view shows. Dirty rects narrow it down where the driver reports them; many
 * drivers flag the whole screen, so the visible pixels are compared as well. */
static void cap_count_view_region(RataScreenCap* c, const RataScreenCap* src, RECT rel) {
    if (!cap_dirty_hits(src, &rel)) return;
    uint32_t h = dib_region_hash(&src->dib, rel);
    if (h != c->view_hash) {
        c->view_hash = h;
        cap_note_frames_sync(c, src->img_new);
    }
}

/* Copies staging texture k (a finished desktop copy) into c->dib. */
static void stag_map_into_dib(RataScreenCap* c, int k) {
    c->stag_pending[k] = false;
    int pw = (int)c->stag_w, ph = (int)c->stag_h;
    if (!c->staging_tex[k] || pw < 64 || ph < 48 || !dib_ensure(&c->dib, pw, ph)) return;
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ID3D11DeviceContext_Map(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[k], 0, D3D11_MAP_READ, 0, &map))) return;
    int row_bytes = pw * 4;
    if ((int)map.RowPitch == row_bytes) {
        memcpy(c->dib.px, map.pData, (size_t)row_bytes * (size_t)ph);
    } else {
        for (int y = 0; y < ph; y++) {
            memcpy(c->dib.px + (size_t)y * (size_t)row_bytes,
                   (const uint8_t*)map.pData + (size_t)y * (size_t)map.RowPitch, (size_t)row_bytes);
        }
    }
    ID3D11DeviceContext_Unmap(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[k], 0);
    c->have_last_frame = true;
}

static bool acquire_monitor_dxgi_into_dib(RataScreenCap* c, const wchar_t* dev_name, RECT rc) {
    int mw = (int)(rc.right - rc.left);
    int mh = (int)(rc.bottom - rc.top);
    c->img_new    = 0;
    c->copied_src = NULL; /* c->dib may be overwritten below: no longer a worker's frame */
    if (mw < 64 || mh < 48) return false;

    bool got_px = false;
    if (ensure_cap_dxgi(c, dev_name)) {
        /* 1) Land the copy queued on the previous grab: the GPU has had a whole tick to
         *    finish it, so this Map does not stall. */
        for (int i = 0; i < 2; i++) {
            int k = c->stag_cur ^ 1 ^ i; /* older first */
            if (c->stag_pending[k]) {
                stag_map_into_dib(c, k);
            }
        }

        IDXGIResource* res = NULL;
        DXGI_OUTDUPL_FRAME_INFO fi;
        memset(&fi, 0, sizeof(fi));
        HRESULT hr = IDXGIOutputDuplication_AcquireNextFrame(c->dxgi_dup, 0, &fi, &res);
        LONG64 prev_acq_qpc = c->last_acq_qpc;
        c->last_acq_qpc = qpc_now();
        if (hr == DXGI_ERROR_WAIT_TIMEOUT && c->have_last_frame && c->dib.px) {
            got_px = true;
        } else if (SUCCEEDED(hr) && res) {
            bool has_new_img = (fi.AccumulatedFrames > 0u || fi.LastPresentTime.QuadPart != 0 || !c->have_last_frame);
            if (!has_new_img && c->have_last_frame && c->dib.px) {
                got_px = true;
            } else {
                ID3D11Texture2D* tex = NULL;
                if (SUCCEEDED(IDXGIResource_QueryInterface(res, &IID_ID3D11Texture2D, (void**)&tex)) && tex) {
                    D3D11_TEXTURE2D_DESC td;
                    ID3D11Texture2D_GetDesc(tex, &td);
                    if (!c->staging_tex[0] || !c->staging_tex[1] || c->stag_w != td.Width || c->stag_h != td.Height) {
                        D3D11_TEXTURE2D_DESC sd = td;
                        sd.Usage          = D3D11_USAGE_STAGING;
                        sd.BindFlags      = 0;
                        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                        sd.MiscFlags      = 0;
                        bool ok = true;
                        for (int i = 0; i < 2; i++) {
                            if (c->staging_tex[i]) ID3D11Texture2D_Release(c->staging_tex[i]);
                            c->staging_tex[i]  = NULL;
                            c->stag_pending[i] = false;
                            if (FAILED(ID3D11Device_CreateTexture2D(c->d3d_dev, &sd, NULL, &c->staging_tex[i]))) ok = false;
                        }
                        c->stag_w = ok ? td.Width : 0;
                        c->stag_h = ok ? td.Height : 0;
                    }
                    int pw = (int)c->stag_w, ph = (int)c->stag_h;
                    int cur = c->stag_cur;
                    if (c->staging_tex[cur] && pw >= 64 && ph >= 48 && dib_ensure(&c->dib, pw, ph)) {
                        ID3D11DeviceContext_CopyResource(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[cur], (ID3D11Resource*)tex);
                        c->stag_pending[cur] = true;
                        c->stag_cur = cur ^ 1;
                        /* Very first frame: nothing older to show, so wait for this one. */
                        if (!c->have_last_frame) stag_map_into_dib(c, cur);
                        got_px = c->have_last_frame;
                        /* LastPresentTime is zero when only the pointer moved. */
                        if (fi.LastPresentTime.QuadPart != 0 || prev_acq_qpc == 0) {
                            /* AccumulatedFrames counts updates anywhere on the desktop, so
                             * it is only trusted up to what the time since our previous
                             * grab allows (~60 Hz): a view polled every frame counts 1. */
                            LONG n = 1;
                            if (prev_acq_qpc > 0 && fi.AccumulatedFrames > 1u) {
                                LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
                                double dt_ms = (double)(c->last_acq_qpc - prev_acq_qpc) * 1000.0 / (double)fq.QuadPart;
                                LONG lim = (LONG)ceil(dt_ms / 16.7 - 0.25);
                                if (lim < 1) lim = 1;
                                n = ((LONG)fi.AccumulatedFrames < lim) ? (LONG)fi.AccumulatedFrames : lim;
                            }
                            c->img_new = n;
                            collect_dxgi_dirty(c, &fi);
                        }
                    }
                    ID3D11Texture2D_Release(tex);
                }
            }
            IDXGIResource_Release(res);
            IDXGIOutputDuplication_ReleaseFrame(c->dxgi_dup);
        } else if (hr == DXGI_ERROR_ACCESS_LOST || hr == E_ACCESSDENIED || hr == DXGI_ERROR_INVALID_CALL) {
            release_cap_dxgi(c);
        } else if (c->have_last_frame && c->dib.px && c->dxgi_dup) {
            got_px = true;
        }
    }

    if (!got_px) {
        if (!dib_ensure(&c->dib, mw, mh)) return false;
        HDC sdc = GetDC(NULL);
        BitBlt(c->dib.dc, 0, 0, mw, mh, sdc, rc.left, rc.top, SRCCOPY);
        ReleaseDC(NULL, sdc);
        GdiFlush();
        uint32_t h = dib_sparse_hash(&c->dib);
        if (h != c->sync_hash || !c->have_last_frame) {
            c->sync_hash = h;
            c->img_new   = 1;
            c->dirty_all = true;
        }
        c->have_last_frame = true;
    }
    return true;
}

static bool window_is_unoccluded(HWND hw, const RECT* er) {
    RECT inter;
    for (HWND p = GetWindow(hw, GW_HWNDPREV); p; p = GetWindow(p, GW_HWNDPREV)) {
        if (!IsWindowVisible(p) || IsIconic(p)) continue;
        LONG_PTR ex = GetWindowLongPtrW(p, GWL_EXSTYLE);
        if (ex & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) continue;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(p, 14, &cloaked, sizeof(cloaked))) && cloaked) continue;
        RECT pr = {0};
        if (FAILED(DwmGetWindowAttribute(p, 9, &pr, sizeof(pr)))) {
            if (!GetWindowRect(p, &pr)) continue;
        }
        if (pr.right <= pr.left + 2 || pr.bottom <= pr.top + 2) continue;
        if (IntersectRect(&inter, er, &pr)) {
            if ((inter.right - inter.left) > 2 && (inter.bottom - inter.top) > 2) {
                return false;
            }
        }
    }
    return true;
}

static void capture_window_printwindow(HWND hw, DibSurf* dst, int* out_cx, int* out_cy, int* out_cw, int* out_ch, int* out_ox, int* out_oy) {
    RECT wr = {0}, er = {0};
    if (!GetWindowRect(hw, &wr)) return;
    int ww = (int)(wr.right - wr.left);
    int wh = (int)(wr.bottom - wr.top);
    if (ww < 16 || wh < 16 || !dib_ensure(dst, ww, wh)) return;

    if (!PrintWindow(hw, dst->dc, PW_RENDERFULLCONTENT)) {
        HDC wdc = GetWindowDC(hw);
        if (wdc) {
            BitBlt(dst->dc, 0, 0, ww, wh, wdc, 0, 0, SRCCOPY);
            ReleaseDC(hw, wdc);
        }
    }
    GdiFlush();

    int cx = 0, cy = 0, cw = ww, ch = wh;
    if (SUCCEEDED(DwmGetWindowAttribute(hw, 9, &er, sizeof(er)))) {
        int lx = (int)(er.left - wr.left), ty = (int)(er.top - wr.top);
        int rw = (int)(er.right - er.left), rh = (int)(er.bottom - er.top);
        if (lx >= 0 && ty >= 0 && lx + rw <= ww && ty + rh <= wh && rw >= 16 && rh >= 16) {
            cx = lx; cy = ty; cw = rw; ch = rh;
        }
    }
    *out_cx = cx; *out_cy = cy; *out_cw = cw; *out_ch = ch;
    *out_ox = (int)wr.left; *out_oy = (int)wr.top;
}

static DWORD WINAPI win_cap_worker_proc(LPVOID param) {
    AsyncSrc* a = (AsyncSrc*)param;
    enable_thread_per_monitor_dpi();
    DibSurf local = {0};
    DWORD last_cap_ms  = 0;
    DWORD last_wake_ms = 0;
    bool  woken_once   = false;
    bool  delivered    = false;
    uint32_t last_hash = 0u;
    while (!InterlockedCompareExchange(&a->stop, 0, 0)) {
        /* Keep sampling on our own (~33 fps) while a compositor is using us, so the
         * window's real frame rate is measured even when the preview polls slowly. */
        DWORD wait_ms = (woken_once && (uint32_t)(GetTickCount() - last_wake_ms) < 1000u) ? 30u : INFINITE;
        if (WaitForSingleObject(a->wake, wait_ms) == WAIT_OBJECT_0) {
            last_wake_ms = GetTickCount();
            woken_once   = true;
        }
        if (InterlockedCompareExchange(&a->stop, 0, 0)) break;

        DWORD now_ms = GetTickCount();
        if (last_cap_ms != 0 && (uint32_t)(now_ms - last_cap_ms) < 28u) {
            Sleep(28u - (uint32_t)(now_ms - last_cap_ms));
            if (InterlockedCompareExchange(&a->stop, 0, 0)) break;
        }
        last_cap_ms = GetTickCount();

        HWND hw = (HWND)InterlockedCompareExchangePointer((PVOID*)&a->target, NULL, NULL);
        if (!hw || !IsWindow(hw) || IsIconic(hw)) continue;

        int cx = 0, cy = 0, cw = 0, ch = 0, ox = 0, oy = 0;
        capture_window_printwindow(hw, &local, &cx, &cy, &cw, &ch, &ox, &oy);
        if (cw >= 16 && ch >= 16 && local.px) {
            uint32_t h = dib_sparse_hash(&local) ^ ((uint32_t)cw * 73856093u) ^ ((uint32_t)ch * 19349663u) ^
                         ((uint32_t)(cx + ox) * 83492791u) ^ ((uint32_t)(cy + oy) * 2654435761u);
            bool changed = (h != last_hash) || !delivered;
            last_hash = h;
            if (!changed) continue;
            EnterCriticalSection(&a->lock);
            if (dib_ensure(&a->ready, local.w, local.h)) {
                memcpy(a->ready.px, local.px, (size_t)local.w * (size_t)local.h * 4u);
                a->cx = cx; a->cy = cy; a->cw = cw; a->ch = ch; a->ox = ox; a->oy = oy;
                a->ready_valid = true;
                delivered = true;
            }
            LeaveCriticalSection(&a->lock);
            async_note_frame(a);
        }
    }
    dib_free(&local);
    async_src_release(a);
    return 0;
}

static void ensure_win_async(RataScreenCap* c, HWND hw) {
    if (c->win && c->win_thread && WaitForSingleObject(c->win_thread, 0) == WAIT_OBJECT_0) {
        stop_win_async(c);
    }
    if (!c->win) {
        AsyncSrc* a = async_src_create();
        if (!a) return;
        a->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        a->target = hw;
        c->win = a;
        c->win_thread = async_src_spawn(a, win_cap_worker_proc);
    }
    InterlockedExchangePointer((PVOID*)&c->win->target, hw);
}

static void cam_read_media_info(IMFSourceReader* reader, UINT32* out_w, UINT32* out_h, INT32* out_stride, GUID* out_sub) {
    IMFMediaType* cur = NULL;
    if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) && cur) {
        GUID loc_sub = kMF_VidRGB32;
        IMFMediaType_GetGUID(cur, &kMF_MtSub, &loc_sub);
        if (out_sub) *out_sub = loc_sub;
        UINT64 fs = 0;
        if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &kMF_MtFSize, &fs))) {
            UINT32 w = (UINT32)(fs >> 32);
            UINT32 h = (UINT32)(fs & 0xFFFFFFFFu);
            if (w >= 16u && h >= 16u) { *out_w = w; *out_h = h; }
        }
        UINT32 st_u = 0;
        if (SUCCEEDED(IMFMediaType_GetUINT32(cur, &kMF_MtDefStride, &st_u)) && st_u != 0u) {
            *out_stride = (INT32)st_u;
        } else if (memcmp(&loc_sub, &kMF_VidYUY2, sizeof(GUID)) == 0) {
            *out_stride = (INT32)((*out_w) * 2u);
        } else if (memcmp(&loc_sub, &kMF_VidNV12, sizeof(GUID)) == 0) {
            *out_stride = (INT32)(*out_w);
        } else if (memcmp(&loc_sub, &kMF_VidRGB24, sizeof(GUID)) == 0) {
            *out_stride = (INT32)((*out_w) * 3u);
        } else {
            *out_stride = (INT32)((*out_w) * 4u);
        }
        IMFMediaType_Release(cur);
    }
}

static bool cam_open_source(const wchar_t* dev_id, bool use_vp, bool prefer_devsrc,
                            IMFMediaSource** out_src, IMFSourceReader** out_reader,
                            UINT32* out_w, UINT32* out_h, INT32* out_stride, GUID* out_sub,
                            HRESULT* out_hr) {
    *out_src = NULL; *out_reader = NULL;
    *out_hr = E_FAIL;
    const wchar_t* key = (dev_id && wcsncmp(dev_id, L"CAM:", 4) == 0) ? (dev_id + 4) : L"";
    size_t key_len = wcslen(key);

    IMFAttributes* enum_attr = NULL;
    if (FAILED(MFCreateAttributes(&enum_attr, 1)) || !enum_attr) return false;
    IMFAttributes_SetGUID(enum_attr, &kMF_DevSrcType, &kMF_VidCapGuid);

    IMFActivate** acts = NULL;
    UINT32 cnt = 0;
    HRESULT hr = MFEnumDeviceSources(enum_attr, &acts, &cnt);
    IMFAttributes_Release(enum_attr);
    CAM_DBG("[cam] enum hr=%08lx count=%u key=%ls\n", (unsigned long)hr, cnt, key);
    if (FAILED(hr) || !acts || cnt == 0u) {
        if (acts) CoTaskMemFree(acts);
        *out_hr = FAILED(hr) ? hr : MF_E_NOT_FOUND;
        return false;
    }

    int match_idx = -1;
    wchar_t match_sym[512] = L"";
    for (UINT32 i = 0; i < cnt; i++) {
        LPWSTR fname = NULL, slink = NULL;
        UINT32 fl = 0, sl = 0;
        IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapFriendly, &fname, &fl);
        IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapSymLink,  &slink, &sl);
        bool hit = false;
        if (key_len == 0u && i == 0u) {
            hit = true;
        } else if (key_len > 0u) {
            if (slink && _wcsnicmp(slink, key, key_len) == 0) hit = true;
            else if (fname && _wcsicmp(fname, key) == 0)     hit = true;
        }
        if (hit && match_idx < 0) {
            match_idx = (int)i;
            if (slink && slink[0]) {
                wcsncpy(match_sym, slink, 511);
                match_sym[511] = L'\0';
            }
        }
        if (fname) CoTaskMemFree(fname);
        if (slink) CoTaskMemFree(slink);
    }

    IMFMediaSource* src = NULL;
    if (match_idx >= 0) {
        if (prefer_devsrc && match_sym[0]) {
            IMFAttributes* d_attr = NULL;
            if (SUCCEEDED(MFCreateAttributes(&d_attr, 2)) && d_attr) {
                IMFAttributes_SetGUID(d_attr, &kMF_DevSrcType, &kMF_VidCapGuid);
                IMFAttributes_SetString(d_attr, &kMF_VidCapSymLink, match_sym);
                MFCreateDeviceSource(d_attr, &src);
                IMFAttributes_Release(d_attr);
            }
        }
        if (!src) {
            hr = IMFActivate_ActivateObject(acts[match_idx], &IID_IMFMediaSource, (void**)&src);
            if ((FAILED(hr) || !src) && match_sym[0]) {
                IMFAttributes* d_attr = NULL;
                if (SUCCEEDED(MFCreateAttributes(&d_attr, 2)) && d_attr) {
                    IMFAttributes_SetGUID(d_attr, &kMF_DevSrcType, &kMF_VidCapGuid);
                    IMFAttributes_SetString(d_attr, &kMF_VidCapSymLink, match_sym);
                    MFCreateDeviceSource(d_attr, &src);
                    IMFAttributes_Release(d_attr);
                }
            }
        }
    }
    for (UINT32 i = 0; i < cnt; i++) IMFActivate_Release(acts[i]);
    CoTaskMemFree(acts);
    CAM_DBG("[cam] match=%d activate hr=%08lx src=%p\n", match_idx, (unsigned long)hr, (void*)src);
    if (!src) {
        *out_hr = (match_idx < 0) ? MF_E_NOT_FOUND : (FAILED(hr) ? hr : E_FAIL);
        return false;
    }

    IMFAttributes* sr_attr = NULL;
    MFCreateAttributes(&sr_attr, 1);
    if (sr_attr) IMFAttributes_SetUINT32(sr_attr, &kMF_SrVidProc, use_vp ? 1u : 0u);
    IMFSourceReader* reader = NULL;
    hr = MFCreateSourceReaderFromMediaSource(src, sr_attr, &reader);
    if (sr_attr) IMFAttributes_Release(sr_attr);
    CAM_DBG("[cam] reader hr=%08lx\n", (unsigned long)hr);
    *out_hr = hr;
    if (FAILED(hr) || !reader) {
        IMFMediaSource_Shutdown(src);
        IMFMediaSource_Release(src);
        return false;
    }

    const GUID* fmts_vp[4]   = { &kMF_VidRGB32, &kMF_VidARGB32, &kMF_VidYUY2, &kMF_VidNV12 };
    const GUID* fmts_novp[4] = { &kMF_VidARGB32, &kMF_VidYUY2, &kMF_VidNV12, &kMF_VidRGB32 };
    const GUID* const* fmts  = use_vp ? fmts_vp : fmts_novp;
    for (int k = 0; k < 4; k++) {
        IMFMediaType* mt_try = NULL;
        if (SUCCEEDED(MFCreateMediaType(&mt_try)) && mt_try) {
            IMFMediaType_SetGUID(mt_try, &kMF_MtMajor, &kMF_TypeVid);
            IMFMediaType_SetGUID(mt_try, &kMF_MtSub,   fmts[k]);
            HRESULT hr_mt = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, mt_try);
            IMFMediaType_Release(mt_try);
            if (SUCCEEDED(hr_mt)) break;
        }
    }

    *out_w = 1280u; *out_h = 720u; *out_stride = 1280 * 4;
    cam_read_media_info(reader, out_w, out_h, out_stride, out_sub);
    *out_src    = src;
    *out_reader = reader;
    return true;
}

static inline uint8_t cam_clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void cam_yuy2_to_bgra(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h) {
    for (int y = 0; y < h; y++) {
        const uint8_t* sp = src + (size_t)y * (size_t)src_stride;
        uint8_t*       dp = dst + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x + 1 < w; x += 2, sp += 4, dp += 8) {
            int y0 = sp[0] - 16, u = sp[1] - 128, y1 = sp[2] - 16, v = sp[3] - 128;
            int c0 = 298 * y0 + 128, c1 = 298 * y1 + 128;
            int d_u = 100 * u + 208 * v;
            dp[0] = cam_clamp_u8((c0 + 516 * u) >> 8);
            dp[1] = cam_clamp_u8((c0 - d_u) >> 8);
            dp[2] = cam_clamp_u8((c0 + 409 * v) >> 8);
            dp[3] = 255;
            dp[4] = cam_clamp_u8((c1 + 516 * u) >> 8);
            dp[5] = cam_clamp_u8((c1 - d_u) >> 8);
            dp[6] = cam_clamp_u8((c1 + 409 * v) >> 8);
            dp[7] = 255;
        }
    }
}

static void cam_nv12_to_bgra(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h) {
    const uint8_t* yp = src;
    const uint8_t* uvp = src + (size_t)src_stride * (size_t)h;
    for (int y = 0; y < h; y++) {
        const uint8_t* yr  = yp  + (size_t)y * (size_t)src_stride;
        const uint8_t* uvr = uvp + (size_t)(y >> 1) * (size_t)src_stride;
        uint8_t*       dp  = dst + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++, dp += 4) {
            int yv = yr[x] - 16;
            int ux = (x & ~1);
            int u = uvr[ux] - 128;
            int v = uvr[ux + 1] - 128;
            int c = 298 * yv + 128;
            dp[0] = cam_clamp_u8((c + 516 * u) >> 8);
            dp[1] = cam_clamp_u8((c - 100 * u - 208 * v) >> 8);
            dp[2] = cam_clamp_u8((c + 409 * v) >> 8);
            dp[3] = 255;
        }
    }
}

static void cam_rgb24_to_bgra(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h, bool bottom_up) {
    for (int y = 0; y < h; y++) {
        const uint8_t* sp = bottom_up ? (src + (size_t)(h - 1 - y) * (size_t)src_stride)
                                      : (src + (size_t)y * (size_t)src_stride);
        uint8_t* dp = dst + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++, sp += 3, dp += 4) {
            dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
        }
    }
}

static void cam_copy_bgra_opaque(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h, bool bottom_up) {
    for (int y = 0; y < h; y++) {
        const uint32_t* sp = (const uint32_t*)(bottom_up ? (src + (size_t)(h - 1 - y) * (size_t)src_stride)
                                                         : (src + (size_t)y * (size_t)src_stride));
        uint32_t* dp = (uint32_t*)(dst + (size_t)y * (size_t)w * 4u);
        for (int x = 0; x < w; x++) dp[x] = sp[x] | 0xFF000000u;
    }
}

static DWORD WINAPI cam_worker_proc(LPVOID param) {
    AsyncSrc* c = (AsyncSrc*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    DibSurf local = {0};

    if (SUCCEEDED(hr_mf)) {
        wchar_t target_id[256];
        wcsncpy(target_id, c->dev_id, 255);
        target_id[255] = L'\0';
        int   attempt    = 0;
        DWORD backoff_ms = 250u;
        int   open_fails = 0;

        while (!InterlockedCompareExchange(&c->stop, 0, 0)) {
            /* After a camera drops out (e.g. iVCam losing Wi-Fi) the process can keep a
             * stale Frame Server session: the device still enumerates but activation
             * fails with HRESULT_FROM_WIN32(ERROR_NOT_FOUND) forever, while a fresh
             * process opens it fine. Every few failures, fully restart Media Foundation
             * on this thread (this worker is the only long-lived MFStartup holder). */
            if (open_fails > 0 && (open_fails % 3) == 0) {
                MFShutdown();
                hr_mf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
                if (FAILED(hr_mf)) break;
            }
            IMFMediaSource*  src    = NULL;
            IMFSourceReader* reader = NULL;
            UINT32 cam_w = 1280u, cam_h = 720u;
            INT32  stride = 1280 * 4;
            GUID   sub = kMF_VidRGB32;
            bool   use_vp = ((attempt & 1) == 0);
            bool   prefer_devsrc = ((attempt & 2) != 0);
            attempt++;

            HRESULT open_hr = S_OK;
            if (!cam_open_source(target_id, use_vp, prefer_devsrc, &src, &reader, &cam_w, &cam_h, &stride, &sub, &open_hr)) {
                CAM_DBG("[cam] open failed (attempt %d) hr=%08lx\n", attempt, (unsigned long)open_hr);
                InterlockedExchange(&g_cam_err_hr, (LONG)open_hr);
                /* Back off exponentially (250 ms .. 4 s): re-enumerating and activating a
                 * busy or disconnected camera every 150 ms kept Wi-Fi cameras (iVCam)
                 * renegotiating and starved the device. Wake early on stop. */
                for (DWORD waited = 0; waited < backoff_ms && !InterlockedCompareExchange(&c->stop, 0, 0); waited += 50u) {
                    Sleep(50);
                }
                if (backoff_ms < 4000u) backoff_ms *= 2u;
                open_fails++;
                continue;
            }
            open_fails = 0;
            CAM_DBG("[cam] opened vp=%d devsrc=%d %ux%u stride=%d sub=%08lx\n", use_vp, prefer_devsrc,
                    cam_w, cam_h, stride, (unsigned long)sub.Data1);
            cam_use_mark_open(target_id, true);
            cam_cache_set_dims(target_id, cam_w, cam_h);
            DWORD last_smp_ms = GetTickCount();
            bool  saw_nonzero = false;
            bool  got_frame   = false;
            int   zero_frames = 0;

            while (!InterlockedCompareExchange(&c->stop, 0, 0)) {
                IMFSample* smp = NULL;
                DWORD fl = 0; LONGLONG ts = 0;
                HRESULT hr = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                                        0, NULL, &fl, &ts, &smp);
                if (FAILED(hr) || (fl & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    CAM_DBG("[cam] read end hr=%08lx fl=%lx\n", (unsigned long)hr, (unsigned long)fl);
                    if (smp) IMFSample_Release(smp);
                    break;
                }
                if (fl & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    cam_read_media_info(reader, &cam_w, &cam_h, &stride, &sub);
                    cam_cache_set_dims(target_id, cam_w, cam_h);
                }
                if (!smp) {
                    /* Stream ticks / gaps: Wi-Fi cameras routinely stall for a second or two.
                     * Tearing the device down after ~1 s (as before) forced iVCam to reconnect
                     * to the phone again and again; only give up after a long silence. */
                    if ((DWORD)(GetTickCount() - last_smp_ms) > 8000u) break;
                    Sleep(15);
                    continue;
                }
                last_smp_ms = GetTickCount();
                if (!got_frame) { got_frame = true; backoff_ms = 250u; InterlockedExchange(&g_cam_err_hr, 0); }

                IMFMediaBuffer* buf = NULL;
                if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(smp, &buf)) && buf) {
                    int iw = (int)cam_w, ih = (int)cam_h;
                    bool decoded = false;
                    if (iw >= 16 && ih >= 16 && dib_ensure(&local, iw, ih)) {
                        IMF2DBuffer* b2d = NULL;
                        BYTE* sptr = NULL;
                        LONG  spitch = 0;
                        bool is_rgb32 = (memcmp(&sub, &kMF_VidRGB32,  sizeof(GUID)) == 0 ||
                                         memcmp(&sub, &kMF_VidARGB32, sizeof(GUID)) == 0);
                        bool is_yuy2  = (memcmp(&sub, &kMF_VidYUY2,   sizeof(GUID)) == 0);
                        bool is_nv12  = (memcmp(&sub, &kMF_VidNV12,   sizeof(GUID)) == 0);
                        bool is_rgb24 = (memcmp(&sub, &kMF_VidRGB24,  sizeof(GUID)) == 0);
                        if (SUCCEEDED(IMFMediaBuffer_QueryInterface(buf, &kIID_IMF2DBuffer, (void**)&b2d)) && b2d) {
                            if (SUCCEEDED(IMF2DBuffer_Lock2D(b2d, &sptr, &spitch)) && sptr) {
                                int abs_sp = (spitch < 0) ? (int)(-spitch) : (int)spitch;
                                /* Lock2D returns the TOP row; with a negative pitch (bottom-up)
                                 * the other rows live at lower addresses. The RGB helpers expect
                                 * the lowest-address row plus a positive stride and flip
                                 * themselves, so rebase instead of reading past the buffer. */
                                const BYTE* low_ptr = (spitch < 0) ? (sptr + (ptrdiff_t)(ih - 1) * (ptrdiff_t)spitch) : sptr;
                                if (is_rgb32 && abs_sp >= iw * 4) {
                                    cam_copy_bgra_opaque(low_ptr, abs_sp, local.px, iw, ih, spitch < 0);
                                    decoded = true;
                                } else if (is_yuy2 && abs_sp >= iw * 2 && spitch > 0) {
                                    cam_yuy2_to_bgra(sptr, abs_sp, local.px, iw, ih);
                                    decoded = true;
                                } else if (is_nv12 && abs_sp >= iw && spitch > 0) {
                                    cam_nv12_to_bgra(sptr, abs_sp, local.px, iw, ih);
                                    decoded = true;
                                } else if (is_rgb24 && abs_sp >= iw * 3) {
                                    cam_rgb24_to_bgra(low_ptr, abs_sp, local.px, iw, ih, spitch < 0);
                                    decoded = true;
                                }
                                IMF2DBuffer_Unlock2D(b2d);
                            }
                            IMF2DBuffer_Release(b2d);
                        }
                        if (!decoded) {
                            DWORD cur_len = 0;
                            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &sptr, NULL, &cur_len)) && sptr) {
                                int abs_st = (stride < 0) ? -stride : stride;
                                if (is_yuy2) {
                                    if (abs_st < iw * 2) abs_st = iw * 2;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_yuy2_to_bgra(sptr, abs_st, local.px, iw, ih);
                                        decoded = true;
                                    }
                                } else if (is_nv12) {
                                    if (abs_st < iw) abs_st = iw;
                                    if ((size_t)abs_st * (size_t)(ih * 3 / 2) <= (size_t)cur_len) {
                                        cam_nv12_to_bgra(sptr, abs_st, local.px, iw, ih);
                                        decoded = true;
                                    }
                                } else if (is_rgb24) {
                                    if (abs_st < iw * 3) abs_st = iw * 3;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_rgb24_to_bgra(sptr, abs_st, local.px, iw, ih, stride < 0);
                                        decoded = true;
                                    }
                                } else {
                                    if (abs_st < iw * 4) abs_st = iw * 4;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_copy_bgra_opaque(sptr, abs_st, local.px, iw, ih, stride < 0);
                                        decoded = true;
                                    }
                                }
                                IMFMediaBuffer_Unlock(buf);
                            }
                        }
                        bool retry_mode = false;
                        if (decoded) {
                            EnterCriticalSection(&c->lock);
                            if (dib_ensure(&c->ready, iw, ih)) {
                                memcpy(c->ready.px, local.px, (size_t)iw * (size_t)ih * 4u);
                                c->ready_valid = true;
                            }
                            LeaveCriticalSection(&c->lock);
                            async_note_frame(c);
                            if (!saw_nonzero) {
                                size_t total_px = (size_t)iw * (size_t)ih;
                                size_t step_px  = (total_px > 1024u) ? (total_px / 1024u) : 1u;
                                const uint32_t* p32 = (const uint32_t*)local.px;
                                for (size_t pi = 0; pi < total_px; pi += step_px) {
                                    if ((p32[pi] & 0x00FFFFFFu) > 0x060606u) { saw_nonzero = true; break; }
                                }
                                /* Virtual/Wi-Fi cameras send black frames while they connect.
                                 * Try the alternate pipeline only once, after ~3 s of black. */
                                if (!saw_nonzero && ++zero_frames >= 90 && attempt < 2) {
                                    retry_mode = true;
                                }
                            }
                        }
                        if (retry_mode) {
                            IMFMediaBuffer_Release(buf);
                            IMFSample_Release(smp);
                            break;
                        }
                    }
                    IMFMediaBuffer_Release(buf);
                }
                IMFSample_Release(smp);
            }
            IMFSourceReader_Release(reader);
            IMFMediaSource_Shutdown(src);
            IMFMediaSource_Release(src);
            cam_use_mark_open(target_id, false);
            if (!InterlockedCompareExchange(&c->stop, 0, 0)) {
                DWORD pause_ms = got_frame ? 300u : backoff_ms;
                for (DWORD waited = 0; waited < pause_ms && !InterlockedCompareExchange(&c->stop, 0, 0); waited += 50u) {
                    Sleep(50);
                }
                if (!got_frame && backoff_ms < 4000u) backoff_ms *= 2u;
            }
        }
        if (SUCCEEDED(hr_mf)) MFShutdown();
    }

    dib_free(&local);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    async_src_release(c);
    return 0;
}

static void ensure_cam_async(RataScreenCap* c, const wchar_t* dev_id) {
    if (c->cam && c->cam_thread && WaitForSingleObject(c->cam_thread, 0) == WAIT_OBJECT_0) {
        stop_cam_async(c);
    }
    if (!c->cam) {
        AsyncSrc* a = async_src_create();
        if (!a) return;
        wcsncpy(a->dev_id, dev_id, 255);
        a->dev_id[255] = L'\0';
        c->cam = a;
        c->cam_thread = async_src_spawn(a, cam_worker_proc);
        CAM_DBG("[cam] start worker for %ls\n", dev_id);
    }
}

typedef struct FrameMonEntry {
    wchar_t        dev_name[64];
    RECT           rc;
    const DibSurf* dib;
    RataScreenCap* owner;
} FrameMonEntry;

typedef struct FrameMonCache {
    FrameMonEntry entries[RATA_MAX_LAYOUT_LAYERS];
    int           count;
} FrameMonCache;

static const DibSurf* fmc_find(const FrameMonCache* fmc, const wchar_t* dev_name, RECT* out_rc,
                               RataScreenCap** out_owner) {
    if (!fmc || !dev_name || !dev_name[0]) return NULL;
    for (int i = 0; i < fmc->count; i++) {
        if (_wcsicmp(fmc->entries[i].dev_name, dev_name) == 0 && fmc->entries[i].dib && fmc->entries[i].dib->px) {
            if (out_rc) *out_rc = fmc->entries[i].rc;
            if (out_owner) *out_owner = fmc->entries[i].owner;
            return fmc->entries[i].dib;
        }
    }
    return NULL;
}

static void fmc_add(FrameMonCache* fmc, const wchar_t* dev_name, RECT rc, RataScreenCap* owner) {
    if (!fmc || !dev_name || !dev_name[0] || !owner || !owner->dib.px) return;
    if (fmc->count >= RATA_MAX_LAYOUT_LAYERS) return;
    wcsncpy(fmc->entries[fmc->count].dev_name, dev_name, 63);
    fmc->entries[fmc->count].dev_name[63] = L'\0';
    fmc->entries[fmc->count].rc    = rc;
    fmc->entries[fmc->count].dib   = &owner->dib;
    fmc->entries[fmc->count].owner = owner;
    fmc->count++;
}

/* The part of a w x h monitor image a layer actually shows (its Screen Focus Area). */
static RECT layer_focus_rect(const RataLayoutLayer* l, int w, int h) {
    RECT r = { 0, 0, w, h };
    if (l->crop_w > 0.04f && l->crop_h > 0.04f) {
        r.left   = (LONG)floor((double)l->crop_x * w);
        r.top    = (LONG)floor((double)l->crop_y * h);
        r.right  = (LONG)ceil((double)(l->crop_x + l->crop_w) * w);
        r.bottom = (LONG)ceil((double)(l->crop_y + l->crop_h) * h);
    }
    return r;
}

/* Copies the worker's latest frame into c->dib only when it is one c->dib does not hold
 * yet (a 1080p frame is 8 MB; a 30 fps camera polled at 60 Hz would copy each twice).
 * Call with a->lock held. */
static bool async_take_frame(RataScreenCap* c, AsyncSrc* a) {
    if (!a->ready_valid || !a->ready.px) return false;
    LONG seq = a->frames;
    if (c->copied_src == a && c->copied_seq == seq && c->have_last_frame &&
        c->dib.px && c->dib.w == a->ready.w && c->dib.h == a->ready.h) {
        return true;
    }
    if (!dib_ensure(&c->dib, a->ready.w, a->ready.h)) return false;
    memcpy(c->dib.px, a->ready.px, (size_t)a->ready.w * (size_t)a->ready.h * 4u);
    c->copied_src      = a;
    c->copied_seq      = seq;
    c->have_last_frame = true;
    return true;
}

static bool capture_layer_source(RataScreenCap* c, const RataLayoutLayer* l, FrameMonCache* fmc,
                                 const DibSurf** out_surf,
                                 int* out_sx, int* out_sy, int* out_sw, int* out_sh,
                                 int* out_ox, int* out_oy) {
    *out_surf = &c->dib;
    if (_wcsicmp(c->cur_dev_id, l->dev_id) != 0) {
        stop_win_async(c);
        stop_cam_async(c);
        wcsncpy(c->cur_dev_id, l->dev_id, 255);
        c->cur_dev_id[255] = L'\0';
        c->have_last_frame = false;
        c->dxgi_disabled   = false;
        release_cap_dxgi(c);
    }

    if (wcsncmp(l->dev_id, L"CAM:", 4) == 0) {
        ensure_cam_async(c, l->dev_id);
        bool copied = false;
        AsyncSrc* a = c->cam;
        if (a) {
            EnterCriticalSection(&a->lock);
            copied = async_take_frame(c, a);
            LeaveCriticalSection(&a->lock);
        }
        if ((copied || c->have_last_frame) && c->dib.px && c->dib.w >= 16 && c->dib.h >= 16) {
            *out_surf = &c->dib;
            *out_sx = 0; *out_sy = 0;
            *out_sw = c->dib.w; *out_sh = c->dib.h;
            *out_ox = 0; *out_oy = 0;
            return true;
        }
        return false;
    }

    if (wcsncmp(l->dev_id, L"WIN:", 4) == 0) {
        HWND hw = find_target_window(l->dev_id);
        if (!hw || IsIconic(hw)) {
            if (c->have_last_frame && c->dib.px) {
                *out_surf = &c->dib;
                *out_sx = 0; *out_sy = 0; *out_sw = c->dib.w; *out_sh = c->dib.h;
                *out_ox = 0; *out_oy = 0;
                return true;
            }
            return false;
        }

        RECT wr = {0}, er = {0};
        if (!GetWindowRect(hw, &wr)) return false;
        if (FAILED(DwmGetWindowAttribute(hw, 9, &er, sizeof(er)))) er = wr;

        /* Fast 60fps DXGI path whenever target window is visible & unoccluded on its monitor */
        HMONITOR hm = MonitorFromWindow(hw, MONITOR_DEFAULTTONULL);
        if (hm && window_is_unoccluded(hw, &er)) {
            MONITORINFOEXW mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, (LPMONITORINFO)&mi)) {
                RECT clip;
                if (IntersectRect(&clip, &er, &mi.rcMonitor) &&
                    (clip.right - clip.left) >= 16 && (clip.bottom - clip.top) >= 16) {
                    /* First check if another layer already captured this monitor this frame (0 ms!) */
                    RECT cached_rc = {0};
                    RataScreenCap* owner = NULL;
                    const DibSurf* cached_dib = fmc_find(fmc, mi.szDevice, &cached_rc, &owner);
                    if (cached_dib) {
                        int csx = (int)(clip.left - mi.rcMonitor.left);
                        int csy = (int)(clip.top  - mi.rcMonitor.top);
                        int csw = (int)(clip.right  - clip.left);
                        int csh = (int)(clip.bottom - clip.top);
                        if (csx >= 0 && csy >= 0 && csx + csw <= cached_dib->w && csy + csh <= cached_dib->h) {
                            *out_surf = cached_dib;
                            *out_sx = csx; *out_sy = csy; *out_sw = csw; *out_sh = csh;
                            *out_ox = (int)mi.rcMonitor.left;
                            *out_oy = (int)mi.rcMonitor.top;
                            RECT rel = { csx, csy, csx + csw, csy + csh };
                            if (owner) cap_count_view_region(c, owner, rel);
                            return true;
                        }
                    }
                    if (!c->dxgi_disabled && acquire_monitor_dxgi_into_dib(c, mi.szDevice, mi.rcMonitor) &&
                        !c->dxgi_disabled && c->dxgi_dup) {
                        RECT rel = { clip.left - mi.rcMonitor.left, clip.top - mi.rcMonitor.top,
                                     clip.right - mi.rcMonitor.left, clip.bottom - mi.rcMonitor.top };
                        cap_count_view_region(c, c, rel);
                        fmc_add(fmc, mi.szDevice, mi.rcMonitor, c);
                        *out_surf = &c->dib;
                        *out_sx = (int)(clip.left - mi.rcMonitor.left);
                        *out_sy = (int)(clip.top  - mi.rcMonitor.top);
                        *out_sw = (int)(clip.right  - clip.left);
                        *out_sh = (int)(clip.bottom - clip.top);
                        *out_ox = (int)mi.rcMonitor.left;
                        *out_oy = (int)mi.rcMonitor.top;
                        return true;
                    }
                }
            }
        }

        if (c->use_async_win) {
            ensure_win_async(c, hw);
            AsyncSrc* a = c->win;
            if (a) {
                bool copied = false;
                EnterCriticalSection(&a->lock);
                if (async_take_frame(c, a)) {
                    *out_surf = &c->dib;
                    *out_sx = a->cx; *out_sy = a->cy; *out_sw = a->cw; *out_sh = a->ch;
                    *out_ox = a->ox; *out_oy = a->oy;
                    copied = true;
                }
                LeaveCriticalSection(&a->lock);
                if (a->wake) SetEvent(a->wake);
                /* Never fall back to a synchronous PrintWindow here: a hung target app
                 * would block the compositor (and the recording) with it. */
                return copied;
            }
        }

        int cx = 0, cy = 0, cw = 0, ch = 0, ox = 0, oy = 0;
        c->copied_src = NULL;
        capture_window_printwindow(hw, &c->dib, &cx, &cy, &cw, &ch, &ox, &oy);
        if (cw < 16 || ch < 16 || !c->dib.px) return false;
        cap_note_sync_if_changed(c, &c->dib);
        c->have_last_frame = true;
        *out_surf = &c->dib;
        *out_sx = cx; *out_sy = cy; *out_sw = cw; *out_sh = ch;
        *out_ox = ox; *out_oy = oy;
        return true;
    }

    RECT rc = {0};
    wchar_t dev_name[64] = L"";
    find_target_monitor(l->dev_id, &rc, dev_name, 64);
    RECT cached_rc = {0};
    RataScreenCap* owner = NULL;
    const DibSurf* cached_dib = fmc_find(fmc, dev_name, &cached_rc, &owner);
    if (cached_dib) {
        *out_surf = cached_dib;
        *out_sx = 0; *out_sy = 0;
        *out_sw = cached_dib->w;
        *out_sh = cached_dib->h;
        *out_ox = (int)cached_rc.left;
        *out_oy = (int)cached_rc.top;
        if (owner) cap_count_view_region(c, owner, layer_focus_rect(l, cached_dib->w, cached_dib->h));
        return true;
    }
    if (!acquire_monitor_dxgi_into_dib(c, dev_name, rc) || c->dib.w < 2 || c->dib.h < 2) return false;
    cap_count_view_region(c, c, layer_focus_rect(l, c->dib.w, c->dib.h));
    fmc_add(fmc, dev_name, rc, c);
    *out_surf = &c->dib;
    *out_sx = 0; *out_sy = 0;
    *out_sw = c->dib.w;
    *out_sh = c->dib.h;
    *out_ox = (int)rc.left;
    *out_oy = (int)rc.top;
    return true;
}

static void fill_rect_black_bgra(DibSurf* dst, int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dst->w) x1 = dst->w;
    if (y1 > dst->h) y1 = dst->h;
    if (x1 <= x0 || y1 <= y0) return;
    size_t bw = (size_t)(x1 - x0) * 4u;
    for (int y = y0; y < y1; y++) {
        memset(dst->px + ((size_t)y * (size_t)dst->w + (size_t)x0) * 4u, 0, bw);
    }
}

static void blit_bgra_fast(DibSurf* dst, int fx, int fy, int fw, int fh,
                           const DibSurf* src, int sx, int sy, int sw, int sh) {
    if (!dst->px || !src->px || fw < 2 || fh < 2 || sw < 2 || sh < 2) return;
    int dx0 = (fx < 0) ? 0 : fx;
    int dy0 = (fy < 0) ? 0 : fy;
    int dx1 = (fx + fw > dst->w) ? dst->w : (fx + fw);
    int dy1 = (fy + fh > dst->h) ? dst->h : (fy + fh);
    if (dx1 <= dx0 || dy1 <= dy0) return;

    if (fw == sw && fh == sh) {
        int off_x = dx0 - fx;
        int off_y = dy0 - fy;
        if (sx + off_x < 0) { int cut = -(sx + off_x); dx0 += cut; off_x += cut; }
        if (sx + off_x + (dx1 - dx0) > src->w) dx1 = dx0 + (src->w - (sx + off_x));
        if (dx1 <= dx0) return;
        size_t copy_b = (size_t)(dx1 - dx0) * 4u;
        for (int dy = dy0; dy < dy1; dy++) {
            int rsy = sy + off_y + (dy - dy0);
            if (rsy < 0 || rsy >= src->h) continue;
            uint8_t* dp = dst->px + ((size_t)dy  * (size_t)dst->w + (size_t)dx0) * 4u;
            const uint8_t* sp = src->px + ((size_t)rsy * (size_t)src->w + (size_t)(sx + off_x)) * 4u;
            memcpy(dp, sp, copy_b);
        }
        return;
    }

    uint32_t step_x = (uint32_t)(((uint64_t)(sw - 1) << 16) / (uint32_t)(fw - 1));
    uint32_t step_y = (uint32_t)(((uint64_t)(sh - 1) << 16) / (uint32_t)(fh - 1));
    uint32_t max_sx = (uint32_t)(src->w - 1);
    uint32_t max_sy = (uint32_t)(src->h - 1);
    const __m128i zero = _mm_setzero_si128();

    for (int dy = dy0; dy < dy1; dy++) {
        uint32_t uvy = (uint32_t)(dy - fy) * step_y;
        uint32_t y_loc = uvy >> 16;
        uint32_t wy = (uvy >> 8) & 0xFFu;
        uint32_t iwy = 256u - wy;
        uint32_t sy0 = (uint32_t)sy + y_loc;
        if (sy0 > max_sy) sy0 = max_sy;
        uint32_t sy1 = (sy0 + 1u <= max_sy && wy > 0u) ? (sy0 + 1u) : sy0;

        const uint32_t* r0 = (const uint32_t*)(src->px + (size_t)sy0 * (size_t)src->w * 4u);
        const uint32_t* r1 = (const uint32_t*)(src->px + (size_t)sy1 * (size_t)src->w * 4u);
        uint32_t* out_row  = (uint32_t*)(dst->px + (size_t)dy * (size_t)dst->w * 4u);
        __m128i v_wy  = _mm_set1_epi16((short)wy);
        __m128i v_iwy = _mm_set1_epi16((short)iwy);

        uint32_t uvx = (uint32_t)(dx0 - fx) * step_x;
        for (int dx = dx0; dx < dx1; dx++, uvx += step_x) {
            uint32_t x_loc = uvx >> 16;
            uint32_t wx = (uvx >> 8) & 0xFFu;
            uint32_t iwx = 256u - wx;
            uint32_t sx0 = (uint32_t)sx + x_loc;
            if (sx0 > max_sx) sx0 = max_sx;
            uint32_t sx1 = (sx0 + 1u <= max_sx && wx > 0u) ? (sx0 + 1u) : sx0;

            __m128i c00 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)r0[sx0]), zero);
            __m128i c01 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)r0[sx1]), zero);
            __m128i c10 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)r1[sx0]), zero);
            __m128i c11 = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)r1[sx1]), zero);

            __m128i v_wx  = _mm_set1_epi16((short)wx);
            __m128i v_iwx = _mm_set1_epi16((short)iwx);
            __m128i top = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(c00, v_iwx), _mm_mullo_epi16(c01, v_wx)), 8);
            __m128i bot = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(c10, v_iwx), _mm_mullo_epi16(c11, v_wx)), 8);
            __m128i res = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(top, v_iwy), _mm_mullo_epi16(bot, v_wy)), 8);
            out_row[dx] = (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(res, zero)) | 0xFF000000u;
        }
    }
}

static bool overlay_cursor_mapped(DibSurf* dst, int fx, int fy, int fw, int fh,
                                  int cap_ox, int cap_oy, int sx, int sy, int sw, int sh) {
    if (!dst->dc || sw < 2 || sh < 2 || fw < 2 || fh < 2) return false;
    CURSORINFO ci;
    memset(&ci, 0, sizeof(ci));
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || ci.flags != CURSOR_SHOWING || !ci.hCursor) return false;

    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    int hx = 0, hy = 0;
    if (GetIconInfo(ci.hCursor, &ii)) {
        hx = (int)ii.xHotspot;
        hy = (int)ii.yHotspot;
        if (ii.hbmMask)  DeleteObject(ii.hbmMask);
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
    }

    int rx = ci.ptScreenPos.x - cap_ox - hx;
    int ry = ci.ptScreenPos.y - cap_oy - hy;
    if (rx + 64 < sx || ry + 64 < sy || rx >= sx + sw || ry >= sy + sh) return false;

    int dcx = fx + (int)llround((double)(rx - sx) * (double)fw / (double)sw);
    int dcy = fy + (int)llround((double)(ry - sy) * (double)fh / (double)sh);
    int cw  = (int)llround(32.0 * (double)fw / (double)sw);
    int ch  = (int)llround(32.0 * (double)fh / (double)sh);
    if (cw < 8) cw = 8;
    if (ch < 8) ch = 8;

    RECT clip_rc = { (fx < 0) ? 0 : fx, (fy < 0) ? 0 : fy,
                     (fx + fw > dst->w) ? dst->w : (fx + fw),
                     (fy + fh > dst->h) ? dst->h : (fy + fh) };
    if (clip_rc.right <= clip_rc.left || clip_rc.bottom <= clip_rc.top) return false;

    HRGN hrgn = CreateRectRgnIndirect(&clip_rc);
    if (hrgn) SelectClipRgn(dst->dc, hrgn);
    DrawIconEx(dst->dc, dcx, dcy, ci.hCursor, cw, ch, 0, NULL, DI_NORMAL);
    SelectClipRgn(dst->dc, NULL);
    if (hrgn) DeleteObject(hrgn);
    return true;
}

static inline uint8_t clamp_u8_i(int v);

static inline float hsl_hue2rgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f)        return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

static void apply_color_and_curve_bgra(DibSurf* dst, int fx, int fy, int fw, int fh,
                                       const RataLayoutLayer* l) {
    bool has_curve = (l->curve.enabled && l->curve.num_pts >= 2);
    bool has_hs    = (l->hsl_on && (fabsf(l->hue) > 0.2f || fabsf(l->sat) > 0.2f));
    bool has_lt    = (l->hsl_on && fabsf(l->light) > 0.2f);
    if (!has_curve && !has_hs && !has_lt) return;

    int x0 = (fx < 0) ? 0 : fx;
    int y0 = (fy < 0) ? 0 : fy;
    int x1 = (fx + fw > dst->w) ? dst->w : (fx + fw);
    int y1 = (fy + fh > dst->h) ? dst->h : (fy + fh);
    if (x1 <= x0 || y1 <= y0) return;

    uint8_t lut[256];
    rata_screen_eval_light_curve_lut(&l->curve, lut);
    if (has_curve) {
        bool is_id = true;
        for (int i = 0; i < 256; i++) {
            if (lut[i] != (uint8_t)i) { is_id = false; break; }
        }
        if (is_id) has_curve = false;
    }
    if (!has_curve && !has_hs && !has_lt) return;

    float h_shift = l->hue / 60.0f;
    float s_k     = l->sat * 0.01f;
    float lt_k    = l->light * 0.01f;

    for (int y = y0; y < y1; y++) {
        uint8_t* p = dst->px + ((size_t)y * (size_t)dst->w + (size_t)x0) * 4u;
        int cnt = x1 - x0;
        if (!has_hs && !has_lt) {
            for (int x = 0; x < cnt; x++, p += 4) {
                p[0] = lut[p[0]];
                p[1] = lut[p[1]];
                p[2] = lut[p[2]];
            }
            continue;
        }
        for (int x = 0; x < cnt; x++, p += 4) {
            uint8_t ub = has_curve ? lut[p[0]] : p[0];
            uint8_t ug = has_curve ? lut[p[1]] : p[1];
            uint8_t ur = has_curve ? lut[p[2]] : p[2];

            float rf = (float)ur * (1.0f / 255.0f);
            float gf = (float)ug * (1.0f / 255.0f);
            float bf = (float)ub * (1.0f / 255.0f);

            if (has_hs) {
                float mx = rf > gf ? (rf > bf ? rf : bf) : (gf > bf ? gf : bf);
                float mn = rf < gf ? (rf < bf ? rf : bf) : (gf < bf ? gf : bf);
                float d  = mx - mn;
                if (d > 1e-5f) {
                    float lum = 0.5f * (mx + mn);
                    float s   = (lum > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
                    float h6;
                    if (mx == rf)      h6 = (gf - bf) / d + (gf < bf ? 6.0f : 0.0f);
                    else if (mx == gf) h6 = (bf - rf) / d + 2.0f;
                    else               h6 = (rf - gf) / d + 4.0f;

                    h6 += h_shift;
                    h6 = fmodf(h6, 6.0f);
                    if (h6 < 0.0f) h6 += 6.0f;

                    if (s_k < 0.0f) {
                        s *= (1.0f + s_k);
                    } else if (s_k > 0.0f) {
                        s = s + (1.0f - s) * s_k;
                    }
                    if (s < 0.0f) s = 0.0f;
                    else if (s > 1.0f) s = 1.0f;

                    float q  = (lum < 0.5f) ? (lum * (1.0f + s)) : (lum + s - lum * s);
                    float pp = 2.0f * lum - q;
                    float hn = h6 * (1.0f / 6.0f);
                    rf = hsl_hue2rgb(pp, q, hn + 1.0f / 3.0f);
                    gf = hsl_hue2rgb(pp, q, hn);
                    bf = hsl_hue2rgb(pp, q, hn - 1.0f / 3.0f);
                }
            }

            if (has_lt) {
                if (lt_k > 0.0f) {
                    rf += (1.0f - rf) * lt_k;
                    gf += (1.0f - gf) * lt_k;
                    bf += (1.0f - bf) * lt_k;
                } else {
                    float f = 1.0f + lt_k;
                    if (f < 0.0f) f = 0.0f;
                    rf *= f; gf *= f; bf *= f;
                }
            }

            p[0] = clamp_u8_i((int)(bf * 255.0f + 0.5f));
            p[1] = clamp_u8_i((int)(gf * 255.0f + 0.5f));
            p[2] = clamp_u8_i((int)(rf * 255.0f + 0.5f));
        }
    }
}

static void draw_layer_into_dst(DibSurf* dst, const RataLayoutLayer* l, RataScreenCap* cap,
                                FrameMonCache* fmc, bool* io_did_cursor) {
    if (l->hidden) return;
    int ow = dst->w, oh = dst->h;
    int dx = (int)llround((double)l->x * (double)ow);
    int dy = (int)llround((double)l->y * (double)oh);
    int dw = (int)llround((double)l->w * (double)ow);
    int dh = (int)llround((double)l->h * (double)oh);
    if (dw < 2 || dh < 2) return;
    if (dx + dw <= 0 || dy + dh <= 0 || dx >= ow || dy >= oh) return;

    if (l->black) {
        fill_rect_black_bgra(dst, dx, dy, dx + dw, dy + dh);
        return;
    }

    const DibSurf* src_surf = &cap->dib;
    int sx = 0, sy = 0, sw = 0, sh = 0, ox = 0, oy = 0;
    if (!capture_layer_source(cap, l, fmc, &src_surf, &sx, &sy, &sw, &sh, &ox, &oy) ||
        !src_surf || sw <= 0 || sh <= 0) {
        fill_rect_black_bgra(dst, dx, dy, dx + dw, dy + dh);
        return;
    }
    cap->drawn = true;

    /* Screen Focus Area placement crop within delivered source (never alters Layout box size) */
    if ((l->crop_w > 0.04f && l->crop_h > 0.04f) &&
        (l->crop_w < 0.999f || l->crop_h < 0.999f || l->crop_x > 0.001f || l->crop_y > 0.001f) &&
        sw >= 16 && sh >= 16) {
        double cx = (double)l->crop_x;
        double cy = (double)l->crop_y;
        double cw = (double)l->crop_w;
        double ch = (double)l->crop_h;
        if (cx < 0.0) cx = 0.0;
        if (cy < 0.0) cy = 0.0;
        if (cw > 1.0 - cx) cw = 1.0 - cx;
        if (ch > 1.0 - cy) ch = 1.0 - cy;
        int nsx = sx + (int)llround(cx * (double)sw);
        int nsy = sy + (int)llround(cy * (double)sh);
        int nsw = (int)llround(cw * (double)sw);
        int nsh = (int)llround(ch * (double)sh);
        if (nsw < 2) nsw = 2;
        if (nsh < 2) nsh = 2;
        if (nsx + nsw > sx + sw) nsw = (sx + sw) - nsx;
        if (nsy + nsh > sy + sh) nsh = (sy + sh) - nsy;
        if (nsw >= 2 && nsh >= 2) {
            sx = nsx;
            sy = nsy;
            sw = nsw;
            sh = nsh;
        }
    }

    /* Container box (dx, dy, dw, dh) already reflects layer Ratio in the Layout;
     * Scale (Fit / Crop / Stretch) controls how the delivered image fits inside that container. */
    int fx = dx, fy = dy, fw = dw, fh = dh;
    if (l->fit == RATA_SCR_FIT) {
        double eff_ar = (double)sw / (double)sh;
        double d_ar   = (double)dw / (double)dh;
        if (eff_ar > d_ar) { fw = dw; fh = (int)round((double)dw / eff_ar); fy = dy + (dh - fh) / 2; }
        else               { fh = dh; fw = (int)round((double)dh * eff_ar); fx = dx + (dw - fw) / 2; }
        /* Clear only exposed letterbox bars if needed */
        if (fx > dx)           fill_rect_black_bgra(dst, dx, dy, fx, dy + dh);
        if (fx + fw < dx + dw) fill_rect_black_bgra(dst, fx + fw, dy, dx + dw, dy + dh);
        if (fy > dy)           fill_rect_black_bgra(dst, fx, dy, fx + fw, fy);
        if (fy + fh < dy + dh) fill_rect_black_bgra(dst, fx, fy + fh, fx + fw, dy + dh);
    } else if (l->fit == RATA_SCR_CROP) {
        double sar = (double)sw / (double)sh;
        double dar = (double)dw / (double)dh;
        if (sar > dar) {
            int nsw = (int)round((double)sh * dar);
            if (nsw >= 2 && nsw <= sw) { sx += (sw - nsw) / 2; sw = nsw; }
        } else {
            int nsh = (int)round((double)sw / dar);
            if (nsh >= 2 && nsh <= sh) { sy += (sh - nsh) / 2; sh = nsh; }
        }
    }

    if (fw < 2 || fh < 2) return;
    blit_bgra_fast(dst, fx, fy, fw, fh, src_surf, sx, sy, sw, sh);
    apply_color_and_curve_bgra(dst, fx, fy, fw, fh, l);
    if (l->outline_on) {
        int opx = (int)(l->outline_px ? l->outline_px : 3u);
        if (opx < 1) opx = 1;
        if (opx > fw / 2) opx = fw / 2;
        if (opx > fh / 2) opx = fh / 2;
        if (opx >= 1) {
            uint32_t oc = 0xFF000000u | (l->outline_rgb & 0x00FFFFFFu);
            int x0 = (fx < 0) ? 0 : fx;
            int y0 = (fy < 0) ? 0 : fy;
            int x1 = (fx + fw > dst->w) ? dst->w : (fx + fw);
            int y1 = (fy + fh > dst->h) ? dst->h : (fy + fh);
            int in_x0 = fx + opx, in_y0 = fy + opx, in_x1 = fx + fw - opx, in_y1 = fy + fh - opx;
            for (int yy = y0; yy < y1; yy++) {
                uint32_t* row = (uint32_t*)(dst->px + (size_t)yy * (size_t)dst->w * 4u);
                if (yy < in_y0 || yy >= in_y1) {
                    for (int xx = x0; xx < x1; xx++) row[xx] = oc;
                } else {
                    int lx1 = (in_x0 < x1) ? in_x0 : x1;
                    int rx0 = (in_x1 > x0) ? in_x1 : x0;
                    for (int xx = x0; xx < lx1; xx++) row[xx] = oc;
                    for (int xx = rx0; xx < x1; xx++) row[xx] = oc;
                }
            }
        }
    }
    if (l->cursor && wcsncmp(l->dev_id, L"CAM:", 4) != 0) {
        if (overlay_cursor_mapped(dst, fx, fy, fw, fh, ox, oy, sx, sy, sw, sh) && io_did_cursor) {
            *io_did_cursor = true;
        }
    }
}

static void render_composite_layers(DibSurf* dst, const RataLayoutLayer* layers, int n, RataScreenCap* caps) {
    /* A base view whose box is the whole frame repaints every pixel of it (a Fit view
     * clears its own letterbox bars, a failed capture fills its box black), so the 8 MB
     * clear is only needed when the base leaves part of the frame uncovered. */
    bool full_opaque_base = false;
    if (n > 0 && !layers[0].hidden) {
        int bx = (int)llround((double)layers[0].x * (double)dst->w);
        int by = (int)llround((double)layers[0].y * (double)dst->h);
        int bw = (int)llround((double)layers[0].w * (double)dst->w);
        int bh = (int)llround((double)layers[0].h * (double)dst->h);
        full_opaque_base = (bx <= 0 && by <= 0 && bx + bw >= dst->w && by + bh >= dst->h);
    }
    if (!full_opaque_base) {
        memset(dst->px, 0, (size_t)dst->w * (size_t)dst->h * 4u);
    }
    FrameMonCache fmc;
    fmc.count = 0;
    bool did_cursor = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) caps[k].drawn = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
        draw_layer_into_dst(dst, &layers[k], &caps[k], &fmc, &did_cursor);
    }
    if (did_cursor) GdiFlush();
}

static void compute_pv_fit_size(uint32_t ow, uint32_t oh, uint32_t box_w, uint32_t box_h,
                                uint32_t* out_pw, uint32_t* out_ph) {
    if (ow < 2u) ow = 1920u;
    if (oh < 2u) oh = 1080u;
    double sar = (double)ow / (double)oh;
    double bar = (double)box_w / (double)box_h;
    uint32_t pw = box_w, ph = box_h;
    if (sar > bar) {
        pw = box_w;
        ph = (uint32_t)llround((double)box_w / sar);
    } else {
        ph = box_h;
        pw = (uint32_t)llround((double)box_h * sar);
    }
    if (pw < 2u) pw = 2u;
    if (ph < 2u) ph = 2u;
    if (pw > box_w) pw = box_w;
    if (ph > box_h) ph = box_h;
    *out_pw = pw;
    *out_ph = ph;
}

static void publish_preview_from_bgra(const uint8_t* src_px, int sw, int sh) {
    if (!src_px || sw < 2 || sh < 2 || !g_pv.px) return;
    uint32_t pw = 0, ph = 0;
    compute_pv_fit_size((uint32_t)sw, (uint32_t)sh, SCR_PV_MAX_W, SCR_PV_MAX_H, &pw, &ph);

    uint32_t tmp_pv[SCR_PV_MAX_W * SCR_PV_MAX_H];
    for (uint32_t y = 0; y < ph; y++) {
        int sy = (int)(((uint64_t)y * (uint64_t)sh) / ph);
        if (sy >= sh) sy = sh - 1;
        const uint32_t* srow = (const uint32_t*)(src_px + (size_t)sy * (size_t)sw * 4u);
        uint32_t* drow = tmp_pv + (size_t)y * SCR_PV_MAX_W;
        for (uint32_t x = 0; x < pw; x++) {
            int sx = (int)(((uint64_t)x * (uint64_t)sw) / pw);
            if (sx >= sw) sx = sw - 1;
            drow[x] = srow[sx] | 0xFF000000u;
        }
    }

    EnterCriticalSection(&g_pv.lock);
    if (g_pv.px) {
        size_t row_b = (size_t)pw * sizeof(uint32_t);
        for (uint32_t y = 0; y < ph; y++) {
            memcpy(g_pv.px + (size_t)y * SCR_PV_MAX_W, tmp_pv + (size_t)y * SCR_PV_MAX_W, row_b);
        }
        g_pv.pw    = pw;
        g_pv.ph    = ph;
        g_pv.valid = true;
        InterlockedIncrement(&g_pv.seq);
    }
    LeaveCriticalSection(&g_pv.lock);
}

static inline uint8_t clamp_u8_i(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static inline void unpack_8px_bgr_sse2(__m128i p0, __m128i p1, __m128i* ob, __m128i* og, __m128i* or_) {
    const __m128i m8 = _mm_set1_epi32(0x000000FF);
    *ob  = _mm_packs_epi32(_mm_and_si128(p0, m8),                 _mm_and_si128(p1, m8));
    *og  = _mm_packs_epi32(_mm_and_si128(_mm_srli_epi32(p0, 8), m8),  _mm_and_si128(_mm_srli_epi32(p1, 8), m8));
    *or_ = _mm_packs_epi32(_mm_and_si128(_mm_srli_epi32(p0, 16), m8), _mm_and_si128(_mm_srli_epi32(p1, 16), m8));
}

static void bgra_to_nv12_bt709(const uint8_t* bgra, int w, int h, uint8_t* nv12) {
    uint8_t* y_plane  = nv12;
    uint8_t* uv_plane = nv12 + (size_t)w * (size_t)h;
    int stride = w * 4;

    const __m128i kb   = _mm_set1_epi16(16);
    const __m128i kg   = _mm_set1_epi16(157);
    const __m128i kr   = _mm_set1_epi16(47);
    const __m128i c128 = _mm_set1_epi16(128);
    const __m128i c16  = _mm_set1_epi16(16);
    const __m128i kub  = _mm_set1_epi16(112);
    const __m128i kug  = _mm_set1_epi16(-86);
    const __m128i kur  = _mm_set1_epi16(-26);
    const __m128i kvb  = _mm_set1_epi16(-10);
    const __m128i kvg  = _mm_set1_epi16(-102);
    const __m128i kvr  = _mm_set1_epi16(112);
    const __m128i m16  = _mm_set1_epi32(0x0000FFFF);
    const __m128i c2   = _mm_set1_epi32(2);

    for (int y = 0; y < h; y += 2) {
        const uint8_t* r0 = bgra + (size_t)y * (size_t)stride;
        const uint8_t* r1 = r0 + stride;
        uint8_t* y0 = y_plane + (size_t)y * (size_t)w;
        uint8_t* y1 = y0 + w;
        uint8_t* uv = uv_plane + (size_t)(y >> 1) * (size_t)w;

        int x = 0;
        for (; x + 8 <= w; x += 8) {
            __m128i a0 = _mm_loadu_si128((const __m128i*)(r0 + x * 4));
            __m128i a1 = _mm_loadu_si128((const __m128i*)(r0 + x * 4 + 16));
            __m128i b0 = _mm_loadu_si128((const __m128i*)(r1 + x * 4));
            __m128i b1 = _mm_loadu_si128((const __m128i*)(r1 + x * 4 + 16));
            __m128i ba, ga, ra, bb, gb, rb;
            unpack_8px_bgr_sse2(a0, a1, &ba, &ga, &ra);
            unpack_8px_bgr_sse2(b0, b1, &bb, &gb, &rb);

            __m128i ya = _mm_add_epi16(_mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(
                _mm_mullo_epi16(ra, kr), _mm_mullo_epi16(ga, kg)),
                _mm_add_epi16(_mm_mullo_epi16(ba, kb), c128)), 8), c16);
            __m128i yb = _mm_add_epi16(_mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(
                _mm_mullo_epi16(rb, kr), _mm_mullo_epi16(gb, kg)),
                _mm_add_epi16(_mm_mullo_epi16(bb, kb), c128)), 8), c16);
            _mm_storel_epi64((__m128i*)(y0 + x), _mm_packus_epi16(ya, ya));
            _mm_storel_epi64((__m128i*)(y1 + x), _mm_packus_epi16(yb, yb));

            __m128i bs = _mm_add_epi16(ba, bb), gs = _mm_add_epi16(ga, gb), rs = _mm_add_epi16(ra, rb);
            __m128i b16 = _mm_packs_epi32(_mm_srli_epi32(_mm_add_epi32(_mm_add_epi32(_mm_and_si128(bs, m16), _mm_srli_epi32(bs, 16)), c2), 2), c2);
            __m128i g16 = _mm_packs_epi32(_mm_srli_epi32(_mm_add_epi32(_mm_add_epi32(_mm_and_si128(gs, m16), _mm_srli_epi32(gs, 16)), c2), 2), c2);
            __m128i r16 = _mm_packs_epi32(_mm_srli_epi32(_mm_add_epi32(_mm_add_epi32(_mm_and_si128(rs, m16), _mm_srli_epi32(rs, 16)), c2), 2), c2);

            __m128i u16 = _mm_add_epi16(_mm_srai_epi16(_mm_add_epi16(_mm_add_epi16(
                _mm_mullo_epi16(r16, kur), _mm_mullo_epi16(g16, kug)),
                _mm_add_epi16(_mm_mullo_epi16(b16, kub), c128)), 8), c128);
            __m128i v16 = _mm_add_epi16(_mm_srai_epi16(_mm_add_epi16(_mm_add_epi16(
                _mm_mullo_epi16(r16, kvr), _mm_mullo_epi16(g16, kvg)),
                _mm_add_epi16(_mm_mullo_epi16(b16, kvb), c128)), 8), c128);
            _mm_storel_epi64((__m128i*)(uv + x), _mm_packus_epi16(_mm_unpacklo_epi16(u16, v16), c16));
        }

        for (; x < w; x += 2) {
            const uint8_t* p00 = r0 + x * 4;
            const uint8_t* p01 = p00 + 4;
            const uint8_t* p10 = r1 + x * 4;
            const uint8_t* p11 = p10 + 4;

            y0[x]     = clamp_u8_i(((47 * p00[2] + 157 * p00[1] + 16 * p00[0] + 128) >> 8) + 16);
            y0[x + 1] = clamp_u8_i(((47 * p01[2] + 157 * p01[1] + 16 * p01[0] + 128) >> 8) + 16);
            y1[x]     = clamp_u8_i(((47 * p10[2] + 157 * p10[1] + 16 * p10[0] + 128) >> 8) + 16);
            y1[x + 1] = clamp_u8_i(((47 * p11[2] + 157 * p11[1] + 16 * p11[0] + 128) >> 8) + 16);

            int b = (p00[0] + p01[0] + p10[0] + p11[0] + 2) >> 2;
            int g = (p00[1] + p01[1] + p10[1] + p11[1] + 2) >> 2;
            int r = (p00[2] + p01[2] + p10[2] + p11[2] + 2) >> 2;

            uv[x]     = clamp_u8_i(((-26 * r - 86 * g + 112 * b + 128) >> 8) + 128);
            uv[x + 1] = clamp_u8_i(((112 * r - 102 * g - 10 * b + 128) >> 8) + 128);
        }
    }
}

static inline int16_t float_to_s16(float v) {
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return (int16_t)lrintf(v * 32767.0f);
}

static HRESULT flush_audio_packet(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream) {
    if (r->aud_pkt_fill == 0) return S_OK;
    DWORD bytes = r->aud_pkt_fill * 4u;
    IMFMediaBuffer* buf = NULL;
    HRESULT hr = MFCreateMemoryBuffer(bytes, &buf);
    if (FAILED(hr) || !buf) return hr;
    BYTE* ptr = NULL;
    if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL))) {
        memcpy(ptr, r->aud_pkt, bytes);
        IMFMediaBuffer_Unlock(buf);
        IMFMediaBuffer_SetCurrentLength(buf, bytes);
        IMFSample* smp = NULL;
        if (SUCCEEDED(MFCreateSample(&smp)) && smp) {
            LONGLONG pts = (LONGLONG)((r->aud_frames_written * 10000000ULL) / r->aac_sr);
            LONGLONG dur = (LONGLONG)(((uint64_t)r->aud_pkt_fill * 10000000ULL) / r->aac_sr);
            IMFSample_AddBuffer(smp, buf);
            IMFSample_SetSampleTime(smp, pts);
            IMFSample_SetSampleDuration(smp, dur);
            hr = IMFSinkWriter_WriteSample(sw, astream, smp);
            IMFSample_Release(smp);
        }
    }
    IMFMediaBuffer_Release(buf);
    r->aud_frames_written += r->aud_pkt_fill;
    r->aud_pkt_fill = 0;
    return hr;
}

static inline void emit_audio_frame(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream, float l, float rd) {
    r->aud_pkt[r->aud_pkt_fill * 2u]      = float_to_s16(l);
    r->aud_pkt[r->aud_pkt_fill * 2u + 1u] = float_to_s16(rd);
    r->aud_pkt_fill++;
    if (r->aud_pkt_fill >= SCR_AUDIO_PKT) flush_audio_packet(r, sw, astream);
}

/* Output frames of silence. The interpolator restarts from zero so the gap has no click
 * at its end. */
static void emit_audio_silence(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream, uint64_t n) {
    for (uint64_t i = 0; i < n; i++) emit_audio_frame(r, sw, astream, 0.0f, 0.0f);
    r->prev_l = 0.0f;
    r->prev_r = 0.0f;
    r->have_prev = true;
}

/* Linear-interpolating resampler: consumes `n` ring frames from *ri. With ratio 1.0 it
 * outputs the input samples unchanged. */
static void resample_ring(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream,
                          uint32_t* ri_io, uint32_t n, double ratio) {
    uint32_t ri = *ri_io;
    while (n > 0) {
        uint32_t idx = ri & (SCR_RING_FRAMES - 1u);
        float cur_l = r->ring_lr[idx * 2u];
        float cur_r = r->ring_lr[idx * 2u + 1u];
        ri = (ri + 1u) & (SCR_RING_FRAMES - 1u);
        n--;
        if (!r->have_prev) {
            r->prev_l = cur_l;
            r->prev_r = cur_r;
            r->have_prev = true;
            continue;
        }
        while (r->resamp_pos < 1.0) {
            float t = (float)r->resamp_pos;
            emit_audio_frame(r, sw, astream,
                             r->prev_l + t * (cur_l - r->prev_l),
                             r->prev_r + t * (cur_r - r->prev_r));
            r->resamp_pos += ratio;
        }
        r->resamp_pos -= 1.0;
        r->prev_l = cur_l;
        r->prev_r = cur_r;
    }
    *ri_io = ri;
}

/* Keeps the audio timeline on the QPC clock the video pts use. `e` = audio written minus
 * real time since the first drain; its settled value e0 is the start alignment (device
 * latency) and is kept. Slow drift between the clocks is removed by trimming the
 * resample ratio (at most 0.1%, ~1.7 cents); a large deficit (audio stopped arriving,
 * e.g. the engine restarted) is filled with silence so later audio stays in sync. */
static void drift_update(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream) {
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    uint64_t out_pos = r->aud_frames_written + r->aud_pkt_fill;
    if (r->drift_t0_qpc == 0) {
        r->drift_t0_qpc   = now.QuadPart;
        r->drift_last_qpc = now.QuadPart;
        r->drift_t0_out   = out_pos;
        return;
    }
    double real_s = (double)(now.QuadPart - r->drift_t0_qpc) / (double)freq.QuadPart;
    double dt_s   = (double)(now.QuadPart - r->drift_last_qpc) / (double)freq.QuadPart;
    r->drift_last_qpc = now.QuadPart;
    double e = (double)(out_pos - r->drift_t0_out) / (double)r->aac_sr - real_s;

    if (real_s < 0.5) { r->drift_ema = e; return; }
    double k = dt_s / 2.0;
    if (k > 1.0) k = 1.0;
    r->drift_ema += (e - r->drift_ema) * k;
    if (!r->drift_armed) {
        if (real_s < 2.0) return;
        r->drift_e0    = r->drift_ema;
        r->drift_armed = true;
    }

    double err = e - r->drift_e0;
    if (err < -0.25) {
        emit_audio_silence(r, sw, astream, (uint64_t)llround(-err * (double)r->aac_sr));
        r->drift_ema = r->drift_e0;
        r->drift_corr = 0.0;
        return;
    }
    if (err > 0.25) {
        /* Audio ahead by a step (burst after a stall): cannot be undone, re-anchor. */
        r->drift_e0 = e;
        r->drift_ema = e;
        r->drift_corr = 0.0;
        return;
    }
    /* PI loop (critically damped, ~1 min): P alone would leave a steady error of
     * drift x 30 s; the integral learns the clocks' constant rate difference. */
    double perr = r->drift_ema - r->drift_e0;
    r->drift_integ += perr * dt_s / 3600.0;
    if (r->drift_integ >  0.001) r->drift_integ =  0.001;
    if (r->drift_integ < -0.001) r->drift_integ = -0.001;
    double corr = perr / 30.0 + r->drift_integ;
    if (corr >  0.001) corr =  0.001;
    if (corr < -0.001) corr = -0.001;
    r->drift_corr = corr;
}

static void drain_audio_ring(RataScreenRec* r, IMFSinkWriter* sw, DWORD astream) {
    uint32_t src_sr = (uint32_t)InterlockedCompareExchange(&r->push_sr, 0, 0);
    if (src_sr < 8000u) src_sr = r->aac_sr;
    /* Audio ahead of real time (corr > 0) consumes source faster, writing fewer frames. */
    double ratio = (double)src_sr / (double)r->aac_sr * (1.0 + r->drift_corr);

    LONG     gap = InterlockedCompareExchange(&r->gap_frames, 0, 0); /* before ring_w */
    uint32_t ri  = (uint32_t)InterlockedCompareExchange(&r->ring_r, 0, 0);
    uint32_t wi  = (uint32_t)InterlockedCompareExchange(&r->ring_w, 0, 0);
    uint32_t avail = (wi - ri) & (SCR_RING_FRAMES - 1u);
    if (avail == 0 && gap <= 0) return;

    if (gap > 0) {
        uint32_t gp = (uint32_t)InterlockedCompareExchange(&r->gap_pos, 0, 0);
        uint32_t before = (gp - ri) & (SCR_RING_FRAMES - 1u);
        if (before > avail) before = avail; /* stale position: place the gap here */
        resample_ring(r, sw, astream, &ri, before, ratio);
        avail -= before;
        emit_audio_silence(r, sw, astream, (uint64_t)llround((double)gap / ratio));
        InterlockedExchangeAdd(&r->gap_frames, -gap);
    }
    resample_ring(r, sw, astream, &ri, avail, ratio);
    MemoryBarrier();
    InterlockedExchange(&r->ring_r, (LONG)ri);
    drift_update(r, sw, astream);
}

static bool init_sink_writer(RataScreenRec* r, IMFSinkWriter** out_sw, DWORD* out_vs, DWORD* out_as) {
    IMFAttributes* sattr = NULL;
    MFCreateAttributes(&sattr, 2);
    if (sattr) {
        IMFAttributes_SetUINT32(sattr, &kMF_RwHw, 1);
        IMFAttributes_SetUINT32(sattr, &kMF_SwDisableThrot, 1);
    }

    IMFSinkWriter* sw = NULL;
    HRESULT hr = MFCreateSinkWriterFromURL(r->out_file, NULL, sattr, &sw);
    if (sattr) IMFAttributes_Release(sattr);
    if (FAILED(hr) || !sw) return false;

    uint32_t br_kbps = r->bitrate_kbps;
    if (br_kbps == 0u) {
        double px_scale = ((double)r->out_w * (double)r->out_h) / (1920.0 * 1080.0);
        double fps_scale = (double)r->fps / 30.0;
        double est = 8000.0 * px_scale * (0.65 + 0.35 * fps_scale);
        if (est < 1800.0) est = 1800.0;
        if (est > 35000.0) est = 35000.0;
        br_kbps = (uint32_t)est;
    }

    DWORD vs = 0, as = 0;
    IMFMediaType* vout = NULL; MFCreateMediaType(&vout);
    IMFMediaType_SetGUID(vout, &kMF_MtMajor, &kMF_TypeVid);
    IMFMediaType_SetGUID(vout, &kMF_MtSub,   &kMF_VidH264);
    IMFMediaType_SetUINT32(vout, &kMF_MtAvgBr,  br_kbps * 1000u);
    IMFMediaType_SetUINT32(vout, &kMF_MtIlace,  MFVideoInterlace_Progressive);
    mt_set_u64_pair(vout, &kMF_MtFSize, r->out_w, r->out_h);
    mt_set_u64_pair(vout, &kMF_MtFRate, r->fps, 1u);
    mt_set_u64_pair(vout, &kMF_MtPAR,   1u, 1u);
    IMFMediaType_SetUINT32(vout, &kMF_MtYuvMat, 2u); /* BT.709 */
    IMFMediaType_SetUINT32(vout, &kMF_MtNomRng, 2u); /* 16..235 studio range */
    IMFMediaType_SetUINT32(vout, &kMF_MtPrim,   2u); /* BT.709 primaries */
    IMFMediaType_SetUINT32(vout, &kMF_MtXfer,   5u); /* BT.709 transfer */
    hr = IMFSinkWriter_AddStream(sw, vout, &vs);
    IMFMediaType_Release(vout);
    if (FAILED(hr)) { IMFSinkWriter_Release(sw); return false; }

    IMFMediaType* vin = NULL; MFCreateMediaType(&vin);
    IMFMediaType_SetGUID(vin, &kMF_MtMajor, &kMF_TypeVid);
    IMFMediaType_SetGUID(vin, &kMF_MtSub,   &kMF_VidNV12);
    IMFMediaType_SetUINT32(vin, &kMF_MtIlace, MFVideoInterlace_Progressive);
    mt_set_u64_pair(vin, &kMF_MtFSize, r->out_w, r->out_h);
    mt_set_u64_pair(vin, &kMF_MtFRate, r->fps, 1u);
    mt_set_u64_pair(vin, &kMF_MtPAR,   1u, 1u);
    IMFMediaType_SetUINT32(vin, &kMF_MtYuvMat, 2u);
    IMFMediaType_SetUINT32(vin, &kMF_MtNomRng, 2u);
    IMFMediaType_SetUINT32(vin, &kMF_MtPrim,   2u);
    IMFMediaType_SetUINT32(vin, &kMF_MtXfer,   5u);
    hr = IMFSinkWriter_SetInputMediaType(sw, vs, vin, NULL);
    IMFMediaType_Release(vin);
    if (FAILED(hr)) { IMFSinkWriter_Release(sw); return false; }

    IMFMediaType* aout = NULL; MFCreateMediaType(&aout);
    IMFMediaType_SetGUID(aout, &kMF_MtMajor,  &kMF_TypeAud);
    IMFMediaType_SetGUID(aout, &kMF_MtSub,    &kMF_AudAAC);
    IMFMediaType_SetUINT32(aout, &kMF_MtAudBps,  16u);
    IMFMediaType_SetUINT32(aout, &kMF_MtAudSr,   r->aac_sr);
    IMFMediaType_SetUINT32(aout, &kMF_MtAudCh,   2u);
    IMFMediaType_SetUINT32(aout, &kMF_MtAudBps2, 24000u);
    hr = IMFSinkWriter_AddStream(sw, aout, &as);
    IMFMediaType_Release(aout);
    if (FAILED(hr)) { IMFSinkWriter_Release(sw); return false; }

    IMFMediaType* ain = NULL; MFCreateMediaType(&ain);
    IMFMediaType_SetGUID(ain, &kMF_MtMajor,  &kMF_TypeAud);
    IMFMediaType_SetGUID(ain, &kMF_MtSub,    &kMF_AudPCM);
    IMFMediaType_SetUINT32(ain, &kMF_MtAudBps,  16u);
    IMFMediaType_SetUINT32(ain, &kMF_MtAudSr,   r->aac_sr);
    IMFMediaType_SetUINT32(ain, &kMF_MtAudCh,   2u);
    IMFMediaType_SetUINT32(ain, &kMF_MtAudBlk,  4u);
    IMFMediaType_SetUINT32(ain, &kMF_MtAudBps2, r->aac_sr * 4u);
    IMFMediaType_SetUINT32(ain, &kMF_MtIndep,   1u);
    hr = IMFSinkWriter_SetInputMediaType(sw, as, ain, NULL);
    IMFMediaType_Release(ain);
    if (FAILED(hr)) { IMFSinkWriter_Release(sw); return false; }

    /* Note: Do NOT enable CODECAPI_AVLowLatencyMode on AMD/hardware MFTs; it causes
     * frame drops (~30fps) and broken green chroma reference frames in AMDh264Encoder. */
    hr = IMFSinkWriter_BeginWriting(sw);
    if (FAILED(hr)) { IMFSinkWriter_Release(sw); return false; }

    *out_sw = sw;
    *out_vs = vs;
    *out_as = as;
    return true;
}

typedef struct LayoutPipe {
    RataScreenRec* r;
    DibSurf        slots[3];
    LONGLONG       pts[3];
    LONGLONG       elapsed_hns[3];
    volatile LONG  state[3]; /* 0 = free for capture, 1 = ready for encode */
    volatile LONG  stop_cap;
    HANDLE         ev_ready;
    HANDLE         ev_free;
    LARGE_INTEGER  freq;
    LARGE_INTEGER  t0;
} LayoutPipe;

static DWORD WINAPI layout_cap_thread(LPVOID param) {
    LayoutPipe* p = (LayoutPipe*)param;
    RataScreenRec* r = p->r;
    enable_thread_per_monitor_dpi();
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    bool period_set = (timeBeginPeriod(1) == TIMERR_NOERROR);
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    RataScreenCap* caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) caps[k].use_async_win = true;
    }

    LONGLONG frame_dur_hns = 10000000LL / (LONGLONG)r->fps;
    uint64_t frame_idx     = 0;
    int      wi            = 0;
    DWORD    last_pv_ms    = 0;
    RataLayoutLayer local_layers[RATA_MAX_LAYOUT_LAYERS];
    int      r_idx         = (int)(r - g_recs);

    /* Unlocked FPS: a frame is only emitted when some visible view delivered a new one
     * (so the file runs at the fastest view's rate, capped at r->fps by the tick pacing).
     * A keep-alive frame every 250 ms covers views that are completely static. */
    static const LONGLONG kKeepAliveHns = 2500000LL;
    LONG     prev_async[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_async[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_sync[RATA_MAX_LAYOUT_LAYERS];
    LONGLONG last_emit_hns = -1;
    LONGLONG last_emit_pts = -1;
    POINT    last_cursor   = { -1000000, -1000000 };
    ViewFpsMeter* meters   = (ViewFpsMeter*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(ViewFpsMeter));
    memset(prev_async, 0, sizeof(prev_async));

    while (!InterlockedCompareExchange(&p->stop_cap, 0, 0) &&
           !InterlockedCompareExchange(&r->stop_req, 0, 0)) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        LONGLONG elapsed_hns = ((now.QuadPart - p->t0.QuadPart) * 10000000LL) / p->freq.QuadPart;
        LONGLONG next_hns    = ((LONGLONG)frame_idx * 10000000LL) / (LONGLONG)r->fps;

        if (elapsed_hns < next_hns) {
            LONGLONG wait_hns = next_hns - elapsed_hns;
            if (wait_hns > 5000LL && timer) {
                LARGE_INTEGER due;
                due.QuadPart = -(wait_hns > 100000LL ? 100000LL : wait_hns);
                SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
                WaitForSingleObject(timer, 12);
                continue;
            }
            if (wait_hns > 10000LL) {
                Sleep(1);
                continue;
            }
        }

        if (InterlockedCompareExchange(&p->state[wi], 0, 0) != 0) {
            WaitForSingleObject(p->ev_free, 6);
            if (InterlockedCompareExchange(&p->state[wi], 0, 0) != 0) {
                /* Encoder busy on this slot: advance clock smoothly without stalling audio/capture */
                QueryPerformanceCounter(&now);
                LONGLONG e2 = ((now.QuadPart - p->t0.QuadPart) * 10000000LL) / p->freq.QuadPart;
                frame_idx = (uint64_t)(e2 / frame_dur_hns) + 1ULL;
                continue;
            }
        }

        EnterCriticalSection(&r->lock);
        int n_layers = r->num_layers;
        if (n_layers > RATA_MAX_LAYOUT_LAYERS) n_layers = RATA_MAX_LAYOUT_LAYERS;
        if (n_layers > 0) memcpy(local_layers, r->layers, (size_t)n_layers * sizeof(RataLayoutLayer));
        LeaveCriticalSection(&r->lock);

        DibSurf* dst = &p->slots[wi];
        if (dst->px && caps) {
            for (int k = 0; k < n_layers; k++) {
                snap_async[k] = cap_async_frames(&caps[k]);
                snap_sync[k]  = caps[k].frames_sync;
            }

            render_composite_layers(dst, local_layers, n_layers, caps);
            if (meters) view_fps_update(meters, local_layers, n_layers, caps, r_idx);

            DWORD now_ms = GetTickCount();
            if (InterlockedCompareExchange(&g_pv.target_node, 0, 0) == r_idx &&
                (uint32_t)(now_ms - last_pv_ms) >= 50u) {
                last_pv_ms = now_ms;
                publish_preview_from_bgra(dst->px, (int)r->out_w, (int)r->out_h);
            }

            QueryPerformanceCounter(&now);
            LONGLONG now_hns = ((now.QuadPart - p->t0.QuadPart) * 10000000LL) / p->freq.QuadPart;
            LONGLONG pts     = now_hns;
            bool     emit    = true;
            bool     locked  = InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0;

            if (locked) {
                /* FPS Lock: stamp frames on the exact 1/fps grid. Grid slots this loop
                 * could not fill are repeated by the writer, so the file is constant fps. */
                LONGLONG slot = (now_hns + frame_dur_hns / 2) / frame_dur_hns;
                pts = (LONGLONG)(((long double)slot * 10000000.0L) / (long double)r->fps);
                if (last_emit_pts >= 0 && pts <= last_emit_pts) {
                    LONGLONG prev_slot = (LONGLONG)(((long double)last_emit_pts * (long double)r->fps) / 10000000.0L + 0.5L);
                    pts = (LONGLONG)(((long double)(prev_slot + 1) * 10000000.0L) / (long double)r->fps);
                }
            } else {
                /* Which visible views delivered something new since the last tick?
                 * Worker counters are compared as snapshotted before the composite, so a
                 * frame landing mid-composite is picked up (again) on the next tick
                 * instead of being lost. */
                bool     changed    = false;
                bool     want_cur   = false;
                LONG64   newest_qpc = 0;
                for (int k = 0; k < n_layers; k++) {
                    if (caps[k].drawn) {
                        if (snap_async[k] != prev_async[k] || caps[k].frames_sync != snap_sync[k]) {
                            changed = true;
                            LONG64 q = cap_last_frame_qpc(&caps[k]);
                            if (q > newest_qpc) newest_qpc = q;
                        }
                        if (local_layers[k].cursor && wcsncmp(local_layers[k].dev_id, L"CAM:", 4) != 0) want_cur = true;
                    }
                    prev_async[k] = snap_async[k];
                }
                if (want_cur) {
                    POINT cp;
                    if (GetCursorPos(&cp) && (cp.x != last_cursor.x || cp.y != last_cursor.y)) {
                        last_cursor = cp;
                        changed     = true;
                        newest_qpc  = 0;
                    }
                }
                if (!changed && last_emit_hns >= 0 && now_hns - last_emit_hns < kKeepAliveHns) {
                    emit = false;
                } else if (changed && newest_qpc > 0) {
                    /* Stamp the frame when the source produced it, not when we polled it:
                     * keeps a 30 fps camera evenly spaced even with 60 Hz polling. */
                    LONGLONG src_hns = ((newest_qpc - p->t0.QuadPart) * 10000000LL) / p->freq.QuadPart;
                    if (src_hns <= now_hns && src_hns > now_hns - 2 * frame_dur_hns) pts = src_hns;
                }
                if (emit && last_emit_pts >= 0 && pts < last_emit_pts + frame_dur_hns / 2) {
                    pts = last_emit_pts + frame_dur_hns / 2;
                    if (pts > now_hns) pts = now_hns;
                }
            }

            if (emit) {
                last_emit_hns      = now_hns;
                last_emit_pts      = pts;
                p->pts[wi]         = pts;
                p->elapsed_hns[wi] = now_hns;
                MemoryBarrier();
                InterlockedExchange(&p->state[wi], 1);
                if (p->ev_ready) SetEvent(p->ev_ready);
                wi = (wi + 1) % 3;
            }
        }

        frame_idx++;
        QueryPerformanceCounter(&now);
        LONGLONG after_hns = ((now.QuadPart - p->t0.QuadPart) * 10000000LL) / p->freq.QuadPart;
        LONGLONG target_next = ((LONGLONG)frame_idx * 10000000LL) / (LONGLONG)r->fps;
        if (after_hns > target_next + frame_dur_hns * 2LL) {
            frame_idx = (uint64_t)((after_hns * (LONGLONG)r->fps) / 10000000LL) + 1ULL;
        }
    }

    if (timer) CloseHandle(timer);
    if (period_set) timeEndPeriod(1);
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&caps[k]);
        free(caps);
    }
    free(meters);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

static DWORD WINAPI layout_rec_thread(LPVOID param) {
    RataScreenRec* r = (RataScreenRec*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);

    IMFSinkWriter* sw = NULL;
    DWORD vstream = 0, astream = 0;
    if (FAILED(hr_mf) || !init_sink_writer(r, &sw, &vstream, &astream)) {
        EnterCriticalSection(&r->lock);
        r->has_error = true;
        snprintf(r->status_text, sizeof(r->status_text), "Encoder init failed");
        LeaveCriticalSection(&r->lock);
        InterlockedExchange(&r->active, 0);
        if (r->ready_ev) SetEvent(r->ready_ev);
        if (SUCCEEDED(hr_mf)) MFShutdown();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return 1;
    }

    LayoutPipe pipe;
    memset(&pipe, 0, sizeof(pipe));
    pipe.r        = r;
    pipe.ev_ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    pipe.ev_free  = CreateEventW(NULL, FALSE, FALSE, NULL);
    dib_ensure(&pipe.slots[0], (int)r->out_w, (int)r->out_h);
    dib_ensure(&pipe.slots[1], (int)r->out_w, (int)r->out_h);
    dib_ensure(&pipe.slots[2], (int)r->out_w, (int)r->out_h);
    QueryPerformanceFrequency(&pipe.freq);
    QueryPerformanceCounter(&pipe.t0);

    InterlockedExchange(&r->ring_r, 0);
    InterlockedExchange(&r->ring_w, 0);
    MemoryBarrier();
    InterlockedExchange(&r->active, 1);

    HANDLE cap_th = CreateThread(NULL, 0, layout_cap_thread, &pipe, 0, NULL);
    if (r->ready_ev) SetEvent(r->ready_ev);

    DWORD    nv12_sz       = r->out_w * r->out_h * 3u / 2u;
    LONGLONG frame_dur_hns = 10000000LL / (LONGLONG)r->fps;
    LONGLONG last_vid_pts  = -1;
    uint64_t written_cnt   = 0;
    uint64_t win_frames    = 0;
    LONGLONG win_start_hns = 0;
    uint32_t cur_act_fps   = r->fps;
    int      ri            = 0;
    IMFSample* pend_smp    = NULL;
    LONGLONG   pend_pts    = 0;

    for (;;) {
        bool stopping = (InterlockedCompareExchange(&r->stop_req, 0, 0) != 0);
        if (InterlockedCompareExchange(&pipe.state[ri], 0, 0) == 0) {
            int n1 = (ri + 1) % 3;
            int n2 = (ri + 2) % 3;
            if (InterlockedCompareExchange(&pipe.state[n1], 0, 0) == 1) ri = n1;
            else if (InterlockedCompareExchange(&pipe.state[n2], 0, 0) == 1) ri = n2;
        }
        if (InterlockedCompareExchange(&pipe.state[ri], 0, 0) == 0) {
            if (stopping && (!cap_th || WaitForSingleObject(cap_th, 0) == WAIT_OBJECT_0) &&
                InterlockedCompareExchange(&pipe.state[0], 0, 0) == 0 &&
                InterlockedCompareExchange(&pipe.state[1], 0, 0) == 0 &&
                InterlockedCompareExchange(&pipe.state[2], 0, 0) == 0) {
                break;
            }
            drain_audio_ring(r, sw, astream);
            WaitForSingleObject(pipe.ev_ready, 8);
            continue;
        }

        drain_audio_ring(r, sw, astream);

        IMFMediaBuffer* buf = NULL;
        if (SUCCEEDED(MFCreateMemoryBuffer(nv12_sz, &buf)) && buf) {
            BYTE* ptr = NULL;
            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL))) {
                bgra_to_nv12_bt709(pipe.slots[ri].px, (int)r->out_w, (int)r->out_h, ptr);
                IMFMediaBuffer_Unlock(buf);
                IMFMediaBuffer_SetCurrentLength(buf, nv12_sz);

                LONGLONG pts = pipe.pts[ri];
                if (pts <= last_vid_pts) pts = last_vid_pts + 1000LL;
                last_vid_pts = pts;

                /* Each sample is held until the next one arrives so it can carry its real
                 * duration: with FPS Lock off the frame spacing is variable. */
                IMFSample* smp = NULL;
                if (SUCCEEDED(MFCreateSample(&smp)) && smp) {
                    IMFSample_AddBuffer(smp, buf);
                    IMFSample_SetSampleTime(smp, pts);
                    if (pend_smp) {
                        LONGLONG gap = pts - pend_pts;
                        bool lock = InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0;
                        if (lock && gap > frame_dur_hns + frame_dur_hns / 2) {
                            /* FPS Lock: the capture missed grid slots. Repeat this frame in
                             * each of them (same buffer, no copy) to keep the file at fps. */
                            IMFSample_SetSampleDuration(pend_smp, frame_dur_hns);
                            if (SUCCEEDED(IMFSinkWriter_WriteSample(sw, vstream, pend_smp))) written_cnt++;
                            IMFMediaBuffer* pb = NULL;
                            if (SUCCEEDED(IMFSample_GetBufferByIndex(pend_smp, 0, &pb)) && pb) {
                                uint64_t k = 1;
                                for (;;) {
                                    LONGLONG t0 = pend_pts + (LONGLONG)((k * 10000000ULL) / r->fps);
                                    if (t0 + frame_dur_hns / 2 > pts) break;
                                    LONGLONG t1 = pend_pts + (LONGLONG)(((k + 1) * 10000000ULL) / r->fps);
                                    if (t1 > pts) t1 = pts;
                                    IMFSample* dup = NULL;
                                    if (SUCCEEDED(MFCreateSample(&dup)) && dup) {
                                        IMFSample_AddBuffer(dup, pb);
                                        IMFSample_SetSampleTime(dup, t0);
                                        IMFSample_SetSampleDuration(dup, t1 - t0);
                                        if (SUCCEEDED(IMFSinkWriter_WriteSample(sw, vstream, dup))) written_cnt++;
                                        IMFSample_Release(dup);
                                    }
                                    k++;
                                }
                                IMFMediaBuffer_Release(pb);
                            }
                        } else {
                            IMFSample_SetSampleDuration(pend_smp, gap);
                            if (SUCCEEDED(IMFSinkWriter_WriteSample(sw, vstream, pend_smp))) written_cnt++;
                        }
                        IMFSample_Release(pend_smp);
                    }
                    pend_smp = smp;
                    pend_pts = pts;
                }
            }
            IMFMediaBuffer_Release(buf);
        }

        LONGLONG el_hns = pipe.elapsed_hns[ri];
        MemoryBarrier();
        InterlockedExchange(&pipe.state[ri], 0);
        if (pipe.ev_free) SetEvent(pipe.ev_free);
        ri = (ri + 1) % 3;

        win_frames++;
        if (win_start_hns == 0) {
            win_start_hns = el_hns;
        } else if (el_hns - win_start_hns >= 5000000LL) {
            double dt_s = (double)(el_hns - win_start_hns) / 10000000.0;
            uint32_t fps_now = (dt_s > 0.05) ? (uint32_t)round((double)win_frames / dt_s) : r->fps;
            cur_act_fps   = fps_now;
            win_frames    = 0;
            win_start_hns = el_hns;
        }

        EnterCriticalSection(&r->lock);
        r->frames_written = written_cnt;
        r->elapsed_ms     = (uint64_t)(el_hns / 10000LL);
        r->actual_fps     = cur_act_fps;
        LeaveCriticalSection(&r->lock);
    }

    if (cap_th) {
        /* The loop above only exits once the capture thread has finished, so this wait
         * returns at once; it must never time out because `pipe` (slots, events) lives on
         * this stack and is freed below. */
        InterlockedExchange(&pipe.stop_cap, 1);
        WaitForSingleObject(cap_th, INFINITE);
        CloseHandle(cap_th);
    }
    InterlockedExchange(&r->active, 0);
    MemoryBarrier();
    if (pend_smp) {
        IMFSample_SetSampleDuration(pend_smp, frame_dur_hns);
        if (SUCCEEDED(IMFSinkWriter_WriteSample(sw, vstream, pend_smp))) written_cnt++;
        IMFSample_Release(pend_smp);
        pend_smp = NULL;
        EnterCriticalSection(&r->lock);
        r->frames_written = written_cnt;
        LeaveCriticalSection(&r->lock);
    }
    drain_audio_ring(r, sw, astream);
    flush_audio_packet(r, sw, astream);
    IMFSinkWriter_Finalize(sw);
    IMFSinkWriter_Release(sw);

    if (pipe.ev_ready) CloseHandle(pipe.ev_ready);
    if (pipe.ev_free)  CloseHandle(pipe.ev_free);
    dib_free(&pipe.slots[0]);
    dib_free(&pipe.slots[1]);
    dib_free(&pipe.slots[2]);
    if (SUCCEEDED(hr_mf)) MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

static DWORD WINAPI screen_preview_thread(LPVOID param) {
    (void)param;
    enable_thread_per_monitor_dpi();
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    RataScreenCap* caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
    DibSurf pv_surf = {0};
    RataLayoutLayer local_layers[RATA_MAX_LAYOUT_LAYERS];
    DWORD idle_since_ms = 0;
    bool  idle_armed    = false;
    ViewFpsMeter* meters = (ViewFpsMeter*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(ViewFpsMeter));
    LONG  meters_node   = -1;

    while (!InterlockedCompareExchange(&g_pv.stop_req, 0, 0)) {
        LONG tidx = InterlockedCompareExchange(&g_pv.target_node, 0, 0);
        bool rel  = (InterlockedCompareExchange(&g_pv.release_req, 0, 0) != 0);
        bool rec  = (tidx >= 0 && tidx < RATA_MAX_NODES && rata_screen_is_recording((int)tidx));
        if (!rel && !rec && (tidx < 0 || tidx >= RATA_MAX_NODES)) {
            /* Preview merely deselected (another node clicked): keep cameras open for a
             * few seconds so quickly switching back does not close and reopen the device,
             * which is slow and makes Wi-Fi cameras reconnect. Recording and explicit
             * release requests still free the device immediately. */
            DWORD now_ms = GetTickCount();
            if (!idle_armed) { idle_armed = true; idle_since_ms = now_ms; }
            if ((DWORD)(now_ms - idle_since_ms) < 6000u) {
                WaitForSingleObject(g_pv.wake_ev, 140);
                continue;
            }
        } else if (!rel && !rec) {
            idle_armed = false;
        }
        if (rel || rec || tidx < 0 || tidx >= RATA_MAX_NODES) {
            if (caps) {
                for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) {
                    release_cap_dxgi(&caps[k]);
                    stop_cam_async(&caps[k]);
                }
            }
            meters_node = -1;
            if (InterlockedExchange(&g_pv.release_req, 0) != 0 && g_pv.released_ev) {
                SetEvent(g_pv.released_ev);
            }
            WaitForSingleObject(g_pv.wake_ev, 140);
            continue;
        }

        int n_layers = 0;
        uint32_t ow = 1920u, oh = 1080u;
        EnterCriticalSection(&g_pv.lock);
        n_layers = g_pv.num_layers;
        if (n_layers > RATA_MAX_LAYOUT_LAYERS) n_layers = RATA_MAX_LAYOUT_LAYERS;
        if (n_layers > 0) memcpy(local_layers, g_pv.layers, (size_t)n_layers * sizeof(RataLayoutLayer));
        ow = g_pv.out_w;
        oh = g_pv.out_h;
        LeaveCriticalSection(&g_pv.lock);

        bool has_cam = false;
        for (int k = 0; k < n_layers; k++) {
            if (wcsncmp(local_layers[k].dev_id, L"CAM:", 4) == 0) { has_cam = true; break; }
        }
        if (n_layers == 1 && local_layers[0].x <= 0.001f && local_layers[0].w >= 0.999f &&
            wcsncmp(local_layers[0].dev_id, L"CAM:", 4) == 0) {
            uint32_t cw = 0, ch = 0;
            if (cam_cache_get_dims(local_layers[0].dev_id, &cw, &ch) && (cw != ow || ch != oh)) {
                ow = cw; oh = ch;
                EnterCriticalSection(&g_pv.lock);
                g_pv.out_w = cw; g_pv.out_h = ch;
                LeaveCriticalSection(&g_pv.lock);
            }
        }

        uint32_t pw = 0, ph = 0;
        compute_pv_fit_size(ow, oh, SCR_PV_MAX_W, SCR_PV_MAX_H, &pw, &ph);
        dib_ensure(&pv_surf, (int)pw, (int)ph);

        if (pv_surf.px && caps) {
            render_composite_layers(&pv_surf, local_layers, n_layers, caps);
            publish_preview_from_bgra(pv_surf.px, (int)pw, (int)ph);
            if (meters) {
                if (tidx != meters_node) {
                    memset(meters, 0, RATA_MAX_LAYOUT_LAYERS * sizeof(ViewFpsMeter));
                    meters_node = tidx;
                }
                view_fps_update(meters, local_layers, n_layers, caps, (int)tidx);
            }
        }

        WaitForSingleObject(g_pv.wake_ev, has_cam ? 33u : 90u);
    }

    dib_free(&pv_surf);
    free(meters);
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&caps[k]);
        free(caps);
    }
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

void rata_screen_init_all(void) {
    if (g_scr_inited) return;
    memset(g_recs, 0, sizeof(g_recs));
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        InitializeCriticalSection(&g_recs[i].lock);
    }
    memset(&g_pv, 0, sizeof(g_pv));
    InitializeCriticalSection(&g_pv.lock);
    g_pv.target_node = -1;
    g_pv.px          = (uint32_t*)calloc((size_t)SCR_PV_MAX_W * (size_t)SCR_PV_MAX_H, sizeof(uint32_t));
    g_pv.wake_ev     = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_pv.released_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_pv.thread      = CreateThread(NULL, 0, screen_preview_thread, NULL, 0, NULL);
    g_scr_inited = true;
}

void rata_screen_shutdown_all(void) {
    if (!g_scr_inited) return;
    InterlockedExchange(&g_pv.target_node, -1);
    InterlockedExchange(&g_pv.stop_req, 1);
    if (g_pv.wake_ev) SetEvent(g_pv.wake_ev);
    bool pv_done = true;
    if (g_pv.thread) {
        pv_done = (WaitForSingleObject(g_pv.thread, 5000) == WAIT_OBJECT_0);
        CloseHandle(g_pv.thread);
        g_pv.thread = NULL;
    }
    /* A preview thread that did not exit in time may still touch these: leave them
     * allocated (the process is shutting down) rather than free memory in use. */
    if (pv_done) {
        if (g_pv.wake_ev)     { CloseHandle(g_pv.wake_ev); g_pv.wake_ev = NULL; }
        if (g_pv.released_ev) { CloseHandle(g_pv.released_ev); g_pv.released_ev = NULL; }
        if (g_pv.px)          { free(g_pv.px); g_pv.px = NULL; }
        DeleteCriticalSection(&g_pv.lock);
    }

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        rata_screen_stop(i);
        if (g_recs[i].thread) continue; /* still finalizing: same reasoning as above */
        if (g_recs[i].ring_lr) {
            free(g_recs[i].ring_lr);
            g_recs[i].ring_lr = NULL;
        }
        if (g_recs[i].ready_ev) {
            CloseHandle(g_recs[i].ready_ev);
            g_recs[i].ready_ev = NULL;
        }
        DeleteCriticalSection(&g_recs[i].lock);
    }
    g_scr_inited = false;
}

static void create_dir_tree_w(const wchar_t* path) {
    wchar_t tmp[260];
    wcsncpy(tmp, path, 259);
    tmp[259] = L'\0';
    for (wchar_t* p = tmp + 3; *p; p++) {
        if (*p == L'\\' || *p == L'/') {
            wchar_t ch = *p;
            *p = L'\0';
            CreateDirectoryW(tmp, NULL);
            *p = ch;
        }
    }
    CreateDirectoryW(tmp, NULL);
}

bool rata_screen_start(int node_idx, const RataAppState* st, uint32_t engine_sr) {
    if (!g_scr_inited) rata_screen_init_all();
    if (node_idx < 0 || node_idx >= RATA_MAX_NODES || !st ||
        !st->nodes[node_idx].used || st->nodes[node_idx].kind != RATA_NODE_LAYOUT) {
        return false;
    }
    const RataNode* nd = &st->nodes[node_idx];
    RataScreenRec* r = &g_recs[node_idx];
    if (r->thread) {
        if (WaitForSingleObject(r->thread, 0) != WAIT_OBJECT_0) return false;
        CloseHandle(r->thread);
        r->thread = NULL;
    }

    uint32_t ow = 1920u, oh = 1080u;
    rata_screen_resolve_dims(nd, &ow, &oh);
    uint32_t fps = nd->scr_fps;
    if (fps < 5u) fps = 5u;
    if (fps > 120u) fps = 120u;

    wchar_t dir[260];
    rata_screen_get_save_dir(nd, dir, 260);
    create_dir_tree_w(dir);

    SYSTEMTIME systm;
    GetLocalTime(&systm);
    wchar_t fname[260];
    _snwprintf(fname, 259, L"%ls\\RATA_%04u-%02u-%02u_%02u-%02u-%02u_L%d.mp4",
               dir, systm.wYear, systm.wMonth, systm.wDay,
               systm.wHour, systm.wMinute, systm.wSecond, node_idx + 1);
    fname[259] = L'\0';

    if (!r->ring_lr) {
        r->ring_lr = (float*)calloc((size_t)SCR_RING_FRAMES * 2u, sizeof(float));
        if (!r->ring_lr) return false;
    }
    memset(r->ring_lr, 0, (size_t)SCR_RING_FRAMES * 2u * sizeof(float));

    RataLayoutLayer layers[RATA_MAX_LAYOUT_LAYERS];
    int n_layers = rata_screen_collect_layout_layers(st, node_idx, NULL, layers, RATA_MAX_LAYOUT_LAYERS);

    EnterCriticalSection(&r->lock);
    r->active             = 0;
    r->stop_req           = 0;
    r->out_w              = ow;
    r->out_h              = oh;
    r->fps                = fps;
    r->fps_lock           = nd->scr_fps_lock ? 1 : 0;
    r->bitrate_kbps       = nd->scr_bitrate_kbps;
    r->aac_sr             = (engine_sr == 44100u || engine_sr == 88200u) ? 44100u : 48000u;
    r->num_layers         = n_layers;
    if (n_layers > 0) memcpy(r->layers, layers, (size_t)n_layers * sizeof(RataLayoutLayer));
    r->ring_w             = 0;
    r->ring_r             = 0;
    r->push_sr            = (LONG)(engine_sr ? engine_sr : 48000u);
    r->resamp_pos         = 0.0;
    r->prev_l             = 0.0f;
    r->prev_r             = 0.0f;
    r->have_prev          = false;
    r->aud_pkt_fill       = 0;
    r->aud_frames_written = 0;
    r->gap_frames         = 0;
    r->gap_pos            = 0;
    r->dropped_total      = 0;
    r->drift_t0_qpc       = 0;
    r->drift_last_qpc     = 0;
    r->drift_t0_out       = 0;
    r->drift_ema          = 0.0;
    r->drift_e0           = 0.0;
    r->drift_armed        = false;
    r->drift_corr         = 0.0;
    r->drift_integ        = 0.0;
    r->has_error          = false;
    r->elapsed_ms         = 0;
    r->frames_written     = 0;
    r->actual_fps         = fps;
    wcsncpy(r->out_file, fname, 259);
    r->out_file[259]      = L'\0';
    snprintf(r->status_text, sizeof(r->status_text), "Recording %ux%u @ %u fps",
             (unsigned)ow, (unsigned)oh, (unsigned)fps);
    LeaveCriticalSection(&r->lock);

    if (g_pv.released_ev) ResetEvent(g_pv.released_ev);
    InterlockedExchange(&g_pv.release_req, 1);
    if (g_pv.wake_ev) SetEvent(g_pv.wake_ev);
    if (g_pv.released_ev) WaitForSingleObject(g_pv.released_ev, 1800);

    if (!r->ready_ev) r->ready_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    else ResetEvent(r->ready_ev);

    r->thread = CreateThread(NULL, 0, layout_rec_thread, r, 0, NULL);
    if (!r->thread) {
        EnterCriticalSection(&r->lock);
        r->has_error = true;
        snprintf(r->status_text, sizeof(r->status_text), "Thread creation failed");
        LeaveCriticalSection(&r->lock);
        return false;
    }
    if (r->ready_ev) WaitForSingleObject(r->ready_ev, 5000);
    if (r->has_error) {
        /* Keep the handle if the thread is somehow still alive: rata_screen_start and
         * rata_screen_is_recording reap it once it really ends. */
        if (WaitForSingleObject(r->thread, 2000) == WAIT_OBJECT_0) {
            CloseHandle(r->thread);
            r->thread = NULL;
        }
        return false;
    }
    return true;
}

void rata_screen_stop(int node_idx) {
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    RataScreenRec* r = &g_recs[node_idx];
    if (!r->thread) return;
    InterlockedExchange(&r->stop_req, 1);
    if (WaitForSingleObject(r->thread, 15000) != WAIT_OBJECT_0) {
        /* Still writing the file. Keep the handle so the slot is not reused (start refuses
         * while it runs) and is_recording reaps it when it finishes. */
        EnterCriticalSection(&r->lock);
        snprintf(r->status_text, sizeof(r->status_text), "Finishing file...");
        LeaveCriticalSection(&r->lock);
        return;
    }
    CloseHandle(r->thread);
    r->thread = NULL;
    InterlockedExchange(&r->active, 0);

    EnterCriticalSection(&r->lock);
    if (!r->has_error) {
        LONG64 lost = InterlockedCompareExchange64(&r->dropped_total, 0, 0);
        if (lost > 0) {
            uint32_t sr = (uint32_t)r->push_sr ? (uint32_t)r->push_sr : 48000u;
            snprintf(r->status_text, sizeof(r->status_text),
                     "Saved (%ux%u, %llu frames, %.1fs audio lost -> silence)",
                     (unsigned)r->out_w, (unsigned)r->out_h, (unsigned long long)r->frames_written,
                     (double)lost / (double)sr);
        } else {
            snprintf(r->status_text, sizeof(r->status_text), "Saved (%ux%u, %llu frames)",
                     (unsigned)r->out_w, (unsigned)r->out_h, (unsigned long long)r->frames_written);
        }
    }
    LeaveCriticalSection(&r->lock);
}

bool rata_screen_is_recording(int node_idx) {
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES) return false;
    RataScreenRec* r = &g_recs[node_idx];
    if (!r->thread) return false;
    if (WaitForSingleObject(r->thread, 0) == WAIT_OBJECT_0) {
        CloseHandle(r->thread);
        r->thread = NULL;
        InterlockedExchange(&r->active, 0);
        return false;
    }
    return true;
}

void rata_screen_get_status(int node_idx, RataScreenStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    bool rec = rata_screen_is_recording(node_idx);
    RataScreenRec* r = &g_recs[node_idx];
    EnterCriticalSection(&r->lock);
    out->recording      = rec;
    out->has_error      = r->has_error;
    out->out_w          = r->out_w;
    out->out_h          = r->out_h;
    out->fps            = r->fps;
    out->actual_fps     = r->actual_fps;
    out->elapsed_ms     = r->elapsed_ms;
    out->frames_written = r->frames_written;
    wcsncpy(out->last_file, r->out_file, 259);
    out->last_file[259] = L'\0';
    snprintf(out->status_text, sizeof(out->status_text), "%s", r->status_text);
    LeaveCriticalSection(&r->lock);
}

long rata_screen_get_cam_error(void) {
    return (long)InterlockedCompareExchange(&g_cam_err_hr, 0, 0);
}

bool rata_screen_running_from_virtual_drive(void) {
    /* Windows' camera service refuses to open cameras for executables started from
     * virtual / network drives such as Google Drive for desktop (measured: identical exe
     * gets HRESULT_FROM_WIN32(ERROR_NOT_FOUND) from H:\My Drive and works from C:). */
    wchar_t exe[MAX_PATH] = L"";
    if (!GetModuleFileNameW(NULL, exe, MAX_PATH) || exe[1] != L':') return exe[0] == L'\\';
    wchar_t root[4] = { exe[0], L':', L'\\', 0 };
    UINT dt = GetDriveTypeW(root);
    if (dt == DRIVE_REMOTE || dt == DRIVE_CDROM || dt == DRIVE_RAMDISK) return true;
    /* Google Drive for desktop mounts as a "fixed" FAT32 volume whose label is
     * "<account> - Google Drive", so the label is the only reliable tell. */
    wchar_t label[MAX_PATH + 1] = L"";
    if (GetVolumeInformationW(root, label, MAX_PATH + 1, NULL, NULL, NULL, NULL, 0) &&
        wcsstr(label, L"Google")) {
        return true;
    }
    return false;
}

int rata_screen_get_view_fps(int node_idx, uint32_t* out_cur, uint32_t* out_peak, int max_views) {
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES || max_views <= 0) return 0;
    ViewFpsPub* pub = &g_view_fps[node_idx];
    DWORD stamp = (DWORD)InterlockedCompareExchange(&pub->stamp_ms, 0, 0);
    if (stamp == 0u || (uint32_t)((DWORD)GetTickCount64() - stamp) > 2500u) return 0;
    int n = (int)InterlockedCompareExchange(&pub->count, 0, 0);
    if (n > max_views) n = max_views;
    if (n > RATA_MAX_LAYOUT_LAYERS) n = RATA_MAX_LAYOUT_LAYERS;
    for (int k = 0; k < n; k++) {
        if (out_cur)  out_cur[k]  = (uint32_t)InterlockedCompareExchange(&pub->cur[k], 0, 0);
        if (out_peak) out_peak[k] = (uint32_t)InterlockedCompareExchange(&pub->peak[k], 0, 0);
    }
    return n;
}

void rata_screen_update_layout_live(int node_idx, const RataAppState* st) {
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES || !st) return;
    RataLayoutLayer layers[RATA_MAX_LAYOUT_LAYERS];
    int n_layers = rata_screen_collect_layout_layers(st, node_idx, NULL, layers, RATA_MAX_LAYOUT_LAYERS);

    if (rata_screen_is_recording(node_idx)) {
        RataScreenRec* r = &g_recs[node_idx];
        InterlockedExchange(&r->fps_lock, st->nodes[node_idx].scr_fps_lock ? 1 : 0);
        EnterCriticalSection(&r->lock);
        r->num_layers = n_layers;
        if (n_layers > 0) memcpy(r->layers, layers, (size_t)n_layers * sizeof(RataLayoutLayer));
        LeaveCriticalSection(&r->lock);
    }
    if (InterlockedCompareExchange(&g_pv.target_node, 0, 0) == node_idx) {
        rata_screen_preview_sync(node_idx, st);
    }
}

void rata_screen_push_audio(int node_idx, const float* interleaved_lr, uint32_t frames,
                            uint32_t sr, bool muted) {
    if (!g_scr_inited || node_idx < 0 || node_idx >= RATA_MAX_NODES || frames == 0u) return;
    RataScreenRec* r = &g_recs[node_idx];
    if (!InterlockedCompareExchange(&r->active, 0, 0) || !r->ring_lr) return;

    if (sr >= 8000u) InterlockedExchange(&r->push_sr, (LONG)sr);

    uint32_t wi = (uint32_t)InterlockedCompareExchange(&r->ring_w, 0, 0);
    uint32_t ri = (uint32_t)InterlockedCompareExchange(&r->ring_r, 0, 0);
    uint32_t used = (wi - ri) & (SCR_RING_FRAMES - 1u);
    uint32_t free_sp = (SCR_RING_FRAMES - 1u) - used;
    uint32_t n = (frames < free_sp) ? frames : free_sp;

    if (muted || !interleaved_lr) {
        for (uint32_t f = 0; f < n; f++) {
            uint32_t idx = wi & (SCR_RING_FRAMES - 1u);
            r->ring_lr[idx * 2u]      = 0.0f;
            r->ring_lr[idx * 2u + 1u] = 0.0f;
            wi = (wi + 1u) & (SCR_RING_FRAMES - 1u);
        }
    } else {
        for (uint32_t f = 0; f < n; f++) {
            uint32_t idx = wi & (SCR_RING_FRAMES - 1u);
            r->ring_lr[idx * 2u]      = interleaved_lr[f * 2u];
            r->ring_lr[idx * 2u + 1u] = interleaved_lr[f * 2u + 1u];
            wi = (wi + 1u) & (SCR_RING_FRAMES - 1u);
        }
    }
    MemoryBarrier();
    InterlockedExchange(&r->ring_w, (LONG)wi);

    /* Ring full (encoder stalled for seconds): remember how much was lost and where, after
     * publishing ring_w, so the writer inserts the same duration of silence there. */
    if (n < frames) {
        LONG lost = (LONG)(frames - n);
        if (InterlockedCompareExchange(&r->gap_frames, 0, 0) == 0) {
            InterlockedExchange(&r->gap_pos, (LONG)wi);
        }
        InterlockedExchangeAdd(&r->gap_frames, lost);
        InterlockedExchangeAdd64(&r->dropped_total, lost);
    }
}

void rata_screen_preview_sync(int node_idx, const RataAppState* st) {
    if (!g_scr_inited) return;
    if (node_idx < 0 || node_idx >= RATA_MAX_NODES || !st || !st->nodes[node_idx].used ||
        (st->nodes[node_idx].kind != RATA_NODE_SCREEN && st->nodes[node_idx].kind != RATA_NODE_LAYOUT)) {
        if (InterlockedCompareExchange(&g_pv.target_node, 0, 0) != -1) {
            InterlockedExchange(&g_pv.target_node, -1);
            EnterCriticalSection(&g_pv.lock);
            g_pv.num_layers = 0;
            g_pv.valid      = false;
            LeaveCriticalSection(&g_pv.lock);
        }
        return;
    }

    const RataNode* nd = &st->nodes[node_idx];
    uint32_t ow = 1920u, oh = 1080u;
    rata_screen_resolve_dims(nd, &ow, &oh);

    RataLayoutLayer layers[RATA_MAX_LAYOUT_LAYERS];
    int n_layers = 0;
    if (nd->kind == RATA_NODE_SCREEN) {
        n_layers = 1;
        memset(&layers[0], 0, sizeof(RataLayoutLayer));
        fill_layer_source_props(&layers[0], nd);
        layers[0].aspect = RATA_ASP_FREE;
        layers[0].fit    = RATA_SCR_FIT;
        layers[0].x      = 0.0f;
        layers[0].y      = 0.0f;
        layers[0].w      = 1.0f;
        layers[0].h      = 1.0f;
        layers[0].black  = nd->muted;
    } else {
        n_layers = rata_screen_collect_layout_layers(st, node_idx, NULL, layers, RATA_MAX_LAYOUT_LAYERS);
    }

    bool wake = false;
    EnterCriticalSection(&g_pv.lock);
    if (g_pv.target_node != node_idx || g_pv.num_layers != n_layers ||
        g_pv.out_w != ow || g_pv.out_h != oh ||
        (n_layers > 0 && memcmp(g_pv.layers, layers, (size_t)n_layers * sizeof(RataLayoutLayer)) != 0)) {
        if (g_pv.target_node != node_idx) g_pv.valid = false;
        g_pv.num_layers = n_layers;
        if (n_layers > 0) memcpy(g_pv.layers, layers, (size_t)n_layers * sizeof(RataLayoutLayer));
        g_pv.out_w = ow;
        g_pv.out_h = oh;
        wake = true;
    }
    LeaveCriticalSection(&g_pv.lock);
    InterlockedExchange(&g_pv.target_node, (LONG)node_idx);
    if (wake && g_pv.wake_ev) SetEvent(g_pv.wake_ev);
}

bool rata_screen_preview_blit(uint32_t* dst_px, int dst_w, int dst_h, RECT box,
                              uint32_t bg_rgb, uint32_t* out_pw, uint32_t* out_ph) {
    if (!g_scr_inited || !dst_px || dst_w <= 0 || dst_h <= 0 || !g_pv.px) return false;
    int bw = box.right - box.left;
    int bh = box.bottom - box.top;
    if (bw < 16 || bh < 16) return false;

    EnterCriticalSection(&g_pv.lock);
    if (!g_pv.valid || g_pv.pw < 2u || g_pv.ph < 2u) {
        LeaveCriticalSection(&g_pv.lock);
        return false;
    }

    uint32_t pw = g_pv.pw, ph = g_pv.ph;
    uint32_t fit_w = 0, fit_h = 0;
    compute_pv_fit_size(pw, ph, (uint32_t)bw, (uint32_t)bh, &fit_w, &fit_h);
    int ox = box.left + (bw - (int)fit_w) / 2;
    int oy = box.top  + (bh - (int)fit_h) / 2;
    uint32_t bg_px = 0xFF000000u | ((bg_rgb & 0xFFu) << 16) | (bg_rgb & 0xFF00u) | ((bg_rgb >> 16) & 0xFFu);

    for (int y = box.top; y < box.bottom; y++) {
        if (y < 0 || y >= dst_h) continue;
        uint32_t* drow = dst_px + (size_t)y * (size_t)dst_w;
        int py = y - oy;
        if (py < 0 || py >= (int)fit_h) {
            for (int x = box.left; x < box.right; x++) {
                if (x >= 0 && x < dst_w) drow[x] = bg_px;
            }
            continue;
        }
        int sy = (int)(((uint64_t)py * ph) / fit_h);
        if (sy >= (int)ph) sy = (int)ph - 1;
        const uint32_t* srow = g_pv.px + (size_t)sy * SCR_PV_MAX_W;
        for (int x = box.left; x < box.right; x++) {
            if (x < 0 || x >= dst_w) continue;
            int px = x - ox;
            if (px < 0 || px >= (int)fit_w) {
                drow[x] = bg_px;
            } else {
                int sx = (int)(((uint64_t)px * pw) / fit_w);
                if (sx >= (int)pw) sx = (int)pw - 1;
                drow[x] = srow[sx];
            }
        }
    }
    if (out_pw) *out_pw = fit_w;
    if (out_ph) *out_ph = fit_h;
    LeaveCriticalSection(&g_pv.lock);
    return true;
}

uint32_t rata_screen_preview_seq(void) {
    return g_scr_inited ? (uint32_t)InterlockedCompareExchange(&g_pv.seq, 0, 0) : 0u;
}
