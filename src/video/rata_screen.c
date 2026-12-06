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
#include "video/rata_gpu.h"
#include "video/rata_vfx.h"
#include "audio/rata_eq.h"
#include "common/rata_graph.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"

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

#define SCR_PV_MAX_W    320u
#define SCR_PV_MAX_H    180u
#define SCR_ANA_MAX_W   1920u   /* analysis frame, long side x short side */
#define SCR_ANA_MAX_H   1080u
#define SCR_ANA_LEASE   600u    /* ms an analysis request keeps the full-size render on */

static const GUID kMF_VidNV12  = { 0x3231564E, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidYUY2  = { 0x32595559, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidRGB24 = { 0x00000014, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidARGB32= { 0x00000015, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_VidRGB32 = { 0x00000016, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_TypeVid  = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
static const GUID kMF_MtMajor  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
static const GUID kMF_MtSub    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
static const GUID kMF_MtFSize  = { 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d } };
static const GUID kMF_MtDefStride = { 0x644b4e48, 0x1e02, 0x4516, { 0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6 } };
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

typedef struct RataScreenPreview {
    CRITICAL_SECTION lock;
    volatile LONG    target_node;
    volatile LONG    stop_req;
    volatile LONG    release_req;
    volatile LONG    seq;
    HANDLE           wake_ev;
    HANDLE           released_ev;
    HANDLE           thread;

    RataVideoJob     job;
    uint32_t         out_w;
    uint32_t         out_h;

    uint32_t*        px;
    uint32_t         pw;
    uint32_t         ph;
    bool             valid;

    /* Analysis frame: the same picture at output resolution (capped at SCR_ANA_MAX), drawn
       only while a video analyzer asks for it (rata_screen_analysis_request) */
    volatile LONG    ana_req_ms;    /* GetTickCount of the last request, 0 = never */
    volatile LONG    ana_seq;
    uint32_t*        ana_px;        /* rows packed at ana_w; allocated on first use */
    uint32_t         ana_w;
    uint32_t         ana_h;
    bool             ana_valid;
} RataScreenPreview;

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

/* Splits a Screen's rotation (clockwise degrees) into quarter turns (done exactly, by
   moving pixels) and a residual of -45..45 degrees (done by a Transform that also zooms in
   just enough to keep the frame covered). */
static int orient_quarters(float rot, float* residual) {
    float r = fmodf(rot, 360.0f);
    if (r > 180.0f)   r -= 360.0f;
    if (r <= -180.0f) r += 360.0f;
    int q = (int)lroundf(r / 90.0f);
    float res = r - (float)q * 90.0f;
    if (fabsf(res) < 0.005f) res = 0.0f;
    if (residual) *residual = res;
    return ((q % 4) + 4) % 4;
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
        if (orient_quarters(nd->scr_rotate, NULL) & 1) { uint32_t t = sw; sw = sh; sh = t; }
    }

    uint32_t an = sw, ad = sh;
    if (nd) get_aspect_pair(nd->scr_aspect, sw, sh, &an, &ad);

    uint32_t ow = sw, oh = sh;
    RataScreenResPreset res = nd ? nd->scr_res : RATA_SCR_RES_1080P;
    if (nd && nd->kind != RATA_NODE_SCREEN && res == RATA_SCR_RES_NATIVE) {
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

void rata_screen_default_save_dir(wchar_t* out, size_t cap) {
    if (!out || cap == 0) return;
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
    float ar = (den > 1.0f) ? (num / den) : (16.0f / 9.0f);
    if (screen_nd && (orient_quarters(screen_nd->scr_rotate, NULL) & 1) && ar > 0.01f) ar = 1.0f / ar;
    return ar;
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
    l->orient_q = (uint8_t)orient_quarters(src->scr_rotate, &l->level);
    l->flip_h   = src->scr_flip_h;
    l->flip_v   = src->scr_flip_v;
}

/* Puts the levelling Transform (the residual rotation) first in the layer's chain. Its zoom
   depends on the drawn box and is set when drawing. */
static void layer_add_level(RataLayoutLayer* l) {
    if (fabsf(l->level) < 0.005f) return;
    const RataFxDef* def = rata_fx_def_video(RATA_VPROC_TRANSFORM);
    if (!def) { l->level = 0.0f; return; }
    int n = (l->n_fx < RATA_MAX_VFX) ? l->n_fx : RATA_MAX_VFX - 1;
    memmove(&l->fx[1], &l->fx[0], (size_t)n * sizeof(RataVideoFx));
    RataVideoFx* fx = &l->fx[0];
    memset(fx, 0, sizeof(*fx));
    fx->type = RATA_VPROC_TRANSFORM;
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; i++) fx->v[i] = def->params[i].def;
    fx->v[RATA_VTR_ROTATE] = l->level;
    fx->v[RATA_VTR_EDGE]   = (float)RATA_VTR_EDGE_CLAMP;
    l->n_fx = n + 1;
}

/* Active Video Processors of a chain, in processing order. Bypassed or muted ones are skipped. */
static int resolve_fx_chain(const RataAppState* st, const int* procs, int nprocs, RataVideoFx* out, int max) {
    int n = 0;
    for (int i = 0; i < nprocs && n < max; i++) {
        const RataNode* p = &st->nodes[procs[i]];
        if (!p->used || p->muted || p->bypass || p->kind != RATA_NODE_VIDEO_PROC) continue;
        if (rata_vproc_is_analyzer(p->proc_type)) continue;   /* looks only: the picture passes */
        RataVideoFx* fx = &out[n];
        memset(fx, 0, sizeof(*fx));
        fx->type = (RataVideoProcType)p->proc_type;
        if (rata_vfx_is_table(p->proc_type)) {
            if (!rata_vfx_prepare(fx, p)) continue;
        } else if (p->proc_type == RATA_VPROC_HSL) {
            if (!p->vp_hsl_on) continue;
            if (fabsf(p->vp_hue) <= 0.2f && fabsf(p->vp_sat) <= 0.2f && fabsf(p->vp_light) <= 0.2f) continue;
            fx->hue   = p->vp_hue;
            fx->sat   = p->vp_sat;
            fx->light = p->vp_light;
        } else {
            if (!p->vp_curve.enabled || p->vp_curve.num_pts < 2) continue;
            rata_screen_eval_light_curve_lut(&p->vp_curve, fx->lut);
            bool ident = true;
            for (int k = 0; k < 256; k++) if (fx->lut[k] != (uint8_t)k) { ident = false; break; }
            if (ident) continue;
        }
        n++;
    }
    return n;
}

int rata_screen_collect_layout_layers(const RataAppState* st, int layout_node_idx,
                                      int* out_wire_idxs, RataLayoutLayer* out_layers, int max_layers) {
    if (!st || layout_node_idx < 0 || layout_node_idx >= RATA_MAX_NODES ||
        !st->nodes[layout_node_idx].used || max_layers <= 0) {
        return 0;
    }
    int widxs[RATA_MAX_WIRES];
    int roots[RATA_MAX_WIRES];
    int cnt = 0;
    for (int w = 0; w < RATA_MAX_WIRES; w++) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->dst_node != layout_node_idx || wr->dst_pin != 0) continue;
        int root = rata_graph_video_upstream(st, wr->src_node, NULL, 0, NULL);
        if (root < 0 || st->nodes[root].kind != RATA_NODE_SCREEN) continue;
        widxs[cnt] = w;
        roots[cnt] = root;
        cnt++;
    }
    for (int i = 1; i < cnt; i++) {
        int kw = widxs[i], kr = roots[i];
        int kz = st->wires[kw].vid_z;
        int j = i - 1;
        while (j >= 0 && st->wires[widxs[j]].vid_z > kz) {
            widxs[j + 1] = widxs[j];
            roots[j + 1] = roots[j];
            j--;
        }
        widxs[j + 1] = kw;
        roots[j + 1] = kr;
    }

    int out_n = (cnt < max_layers) ? cnt : max_layers;
    for (int i = 0; i < out_n; i++) {
        int wi = widxs[i];
        const RataWire* wr  = &st->wires[wi];
        const RataNode* src = &st->nodes[roots[i]];
        if (out_wire_idxs) out_wire_idxs[i] = wi;
        if (out_layers) {
            RataLayoutLayer* l = &out_layers[i];
            memset(l, 0, sizeof(*l));
            fill_layer_source_props(l, src);
            int procs[RATA_GRAPH_MAX_CHAIN], np = 0;
            rata_graph_video_upstream(st, wr->src_node, procs, RATA_GRAPH_MAX_CHAIN, &np);
            l->n_fx   = resolve_fx_chain(st, procs, np, l->fx, RATA_MAX_VFX);
            layer_add_level(l);
            l->aspect = wr->vid_aspect;
            l->fit    = wr->vid_fit;
            l->x      = wr->vid_x;
            l->y      = wr->vid_y;
            l->w      = (wr->vid_w >= 0.05f) ? wr->vid_w : 1.0f;
            l->h      = (wr->vid_h >= 0.05f) ? wr->vid_h : 1.0f;
            l->black  = wr->vid_black || src->muted;
            l->hidden = wr->vid_hidden || wr->muted;
            l->transp = (wr->vid_transp > 0.0f && wr->vid_transp <= 1.0f) ? wr->vid_transp : 0.0f;
        }
    }
    return out_n;
}

/* Where a root of aspect `root_ar` lands inside an out_w x out_h frame */
static void place_root(float root_ar, uint32_t out_w, uint32_t out_h, RataScreenFit fit,
                       float* x, float* y, float* w, float* h) {
    float frame_ar = (float)out_w / (float)(out_h ? out_h : 1u);
    *x = 0.0f; *y = 0.0f; *w = 1.0f; *h = 1.0f;
    if (fit == RATA_SCR_STRETCH || root_ar <= 0.01f || fabsf(root_ar - frame_ar) < 0.002f) return;
    bool wider = root_ar > frame_ar;
    if ((fit == RATA_SCR_FIT) == wider) {
        *h = frame_ar / root_ar;          /* Full width: bars top/bottom (Fit) or overflow (Crop) */
        *y = 0.5f * (1.0f - *h);
    } else {
        *w = root_ar / frame_ar;
        *x = 0.5f * (1.0f - *w);
    }
}

bool rata_screen_build_job(const RataAppState* st, int node_idx, uint32_t out_w, uint32_t out_h,
                           RataScreenFit fit, RataVideoJob* job) {
    if (!job) return false;
    memset(job, 0, sizeof(*job));
    job->post_w = job->post_h = 1.0f;
    if (!st || node_idx < 0 || node_idx >= RATA_MAX_NODES || !st->nodes[node_idx].used) return false;

    int src = node_idx;
    if (st->nodes[node_idx].kind == RATA_NODE_VIDEO_ENC) src = rata_graph_video_input(st, node_idx);
    if (src < 0) return false;
    int procs[RATA_GRAPH_MAX_CHAIN], np = 0;
    int root = rata_graph_video_upstream(st, src, procs, RATA_GRAPH_MAX_CHAIN, &np);
    if (root < 0) return false;
    const RataNode* rn = &st->nodes[root];
    job->n_post = resolve_fx_chain(st, procs, np, job->post, RATA_MAX_VFX);

    float root_ar;
    if (rn->kind == RATA_NODE_SCREEN) {
        root_ar = rata_screen_get_aspect_float(rn, RATA_ASP_SOURCE);
        RataLayoutLayer* l = &job->layers[0];
        fill_layer_source_props(l, rn);
        l->aspect = RATA_ASP_FREE;
        l->fit    = RATA_SCR_FIT; /* Canvas already has the source aspect; Fit absorbs any estimate error */
        l->x = 0.0f; l->y = 0.0f; l->w = 1.0f; l->h = 1.0f;
        l->black  = rn->muted;
        layer_add_level(l);
        job->num_layers = 1;
    } else {
        uint32_t lw = 1920u, lh = 1080u;
        rata_screen_resolve_dims(rn, &lw, &lh);
        root_ar = (float)lw / (float)lh;
        int wids[RATA_MAX_LAYOUT_LAYERS];
        job->num_layers = rata_screen_collect_layout_layers(st, root, wids, job->layers, RATA_MAX_LAYOUT_LAYERS);
        /* A view brought to the front by its hotkey covers the whole canvas alone: the whole
           picture, on black where it does not reach */
        int solo = rn->lay_solo_wire;
        bool solo_in = false;
        for (int k = 0; solo >= 0 && k < job->num_layers; k++) solo_in |= (wids[k] == solo);
        /* The other views only hide: every layer keeps its capture slot, so switching opens
           nothing (a camera or window capture stays warm) */
        for (int k = 0; solo_in && k < job->num_layers; k++) {
            RataLayoutLayer* l = &job->layers[k];
            if (wids[k] != solo) { l->hidden = true; continue; }
            l->x = 0.0f; l->y = 0.0f; l->w = 1.0f; l->h = 1.0f;
            l->fit    = RATA_SCR_FIT;
            l->hidden = false;
            l->transp = 0.0f;
        }
        job->solo_sig = solo_in ? (uint32_t)solo + 1u : 0u;
        job->fade_ms  = (float)rn->lay_fade_ms;
        if (rn->muted) {
            for (int k = 0; k < job->num_layers; k++) job->layers[k].black = true;
        }
    }

    float cx, cy, cw, ch;
    place_root(root_ar, out_w, out_h, fit, &cx, &cy, &cw, &ch);
    for (int k = 0; k < job->num_layers; k++) {
        RataLayoutLayer* l = &job->layers[k];
        l->x = cx + l->x * cw;
        l->y = cy + l->y * ch;
        l->w *= cw;
        l->h *= ch;
    }
    job->post_x = cx; job->post_y = cy; job->post_w = cw; job->post_h = ch;
    return true;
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

/* Black area of the frame being built: on the GPU when the frame lives there */
static void frame_fill_black(DibSurf* dst, RataGpu* gpu, int x0, int y0, int x1, int y1) {
    if (gpu) rata_gpu_fill_black(gpu, x0, y0, x1, y1);
    else     fill_rect_black_bgra(dst, x0, y0, x1, y1);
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

static bool overlay_cursor_mapped(DibSurf* dst, RataGpu* gpu, int fx, int fy, int fw, int fh,
                                  int cap_ox, int cap_oy, int sx, int sy, int sw, int sh) {
    if ((!gpu && !dst->dc) || sw < 2 || sh < 2 || fw < 2 || fh < 2) return false;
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

    if (gpu) {
        rata_gpu_draw_cursor(gpu, ci.hCursor, dcx, dcy, cw, ch, clip_rc);
        return false; /* nothing for GdiFlush to do */
    }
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

/* Applies one Video Processor to a frame area (HSL or Light Curve; fx->lut is precomputed). */
static void apply_fx_bgra(DibSurf* dst, int fx, int fy, int fw, int fh, const RataVideoFx* vf) {
    bool has_curve = (vf->type == RATA_VPROC_CURVE);
    bool has_hs    = (vf->type == RATA_VPROC_HSL && (fabsf(vf->hue) > 0.2f || fabsf(vf->sat) > 0.2f));
    bool has_lt    = (vf->type == RATA_VPROC_HSL && fabsf(vf->light) > 0.2f);
    if (!has_curve && !has_hs && !has_lt) return;

    int x0 = (fx < 0) ? 0 : fx;
    int y0 = (fy < 0) ? 0 : fy;
    int x1 = (fx + fw > dst->w) ? dst->w : (fx + fw);
    int y1 = (fy + fh > dst->h) ? dst->h : (fy + fh);
    if (x1 <= x0 || y1 <= y0) return;

    const uint8_t* lut = vf->lut;
    float h_shift = vf->hue / 60.0f;
    float s_k     = vf->sat * 0.01f;
    float lt_k    = vf->light * 0.01f;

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

/* ---- Table-driven processors on the CPU ------------------------------------------------
   A chain with any of them runs on a private copy of the area (they read neighbours and may
   write alpha), which is then blended back with its alpha. */
static __thread uint8_t* t_fxbuf;
static __thread size_t   t_fxcap;

static uint8_t* fx_temp(size_t n) {
    if (t_fxcap < n) {
        free(t_fxbuf);
        t_fxbuf = (uint8_t*)malloc(n);
        t_fxcap = t_fxbuf ? n : 0;
    }
    return t_fxbuf;
}

/* Quarter turns and mirrors of a source area, into a private buffer */
static __thread uint8_t* t_orbuf;
static __thread size_t   t_orcap;

static bool orient_area(const DibSurf* src, int sx, int sy, int sw, int sh, int q, bool fh, bool fv, DibSurf* out) {
    int nw = (q & 1) ? sh : sw, nh = (q & 1) ? sw : sh;
    size_t need = (size_t)nw * (size_t)nh * 4u;
    if (t_orcap < need) {
        free(t_orbuf);
        t_orbuf = (uint8_t*)malloc(need);
        t_orcap = t_orbuf ? need : 0;
        if (!t_orbuf) return false;
    }
    const uint32_t* sp = (const uint32_t*)src->px;
    size_t ss = (size_t)src->w;
    uint32_t* op = (uint32_t*)t_orbuf;
    for (int v = 0; v < nh; v++) {
        int vv = fv ? nh - 1 - v : v;
        uint32_t* row = op + (size_t)v * (size_t)nw;
        for (int u = 0; u < nw; u++) {
            int uu = fh ? nw - 1 - u : u, x, y;
            switch (q) {   /* output (uu, vv) of the source turned clockwise q quarters */
            case 1:  x = vv;          y = sh - 1 - uu; break;
            case 2:  x = sw - 1 - uu; y = sh - 1 - vv; break;
            case 3:  x = sw - 1 - vv; y = uu;          break;
            default: x = uu;          y = vv;          break;
            }
            row[u] = sp[(size_t)(sy + y) * ss + (size_t)(sx + x)];
        }
    }
    memset(out, 0, sizeof(*out));
    out->px = t_orbuf;
    out->w  = nw;
    out->h  = nh;
    return true;
}

static void fx_thread_cleanup(void) {
    free(t_fxbuf);
    t_fxbuf = NULL;
    t_fxcap = 0;
    free(t_orbuf);
    t_orbuf = NULL;
    t_orcap = 0;
    rata_vfx_thread_cleanup();
}

static void fx_opaque(uint8_t* px, size_t n_px) {
    for (size_t i = 0; i < n_px; i++) px[i * 4u + 3u] = 255;
}

static void run_chain_cpu(uint8_t* px, int w, int h, const RataVideoFx* fx, int n) {
    DibSurf s;
    memset(&s, 0, sizeof(s));
    s.px = px;
    s.w  = w;
    s.h  = h;
    uint32_t frame = rata_vfx_frame_now();
    for (int k = 0; k < n && k < RATA_MAX_VFX; k++) {
        if (rata_vfx_is_table((int)fx[k].type)) rata_vfx_cpu(&fx[k], px, w, h, w, frame);
        else                                    apply_fx_bgra(&s, 0, 0, w, h, &fx[k]);
    }
}

/* Straight-alpha "over" of a w x h buffer at (x0, y0) of dst (already inside it); with
   over_black the area underneath counts as black */
static void composite_over(DibSurf* dst, int x0, int y0, const uint8_t* src, int w, int h, bool over_black) {
    for (int y = 0; y < h; y++) {
        uint8_t* d = dst->px + ((size_t)(y0 + y) * (size_t)dst->w + (size_t)x0) * 4u;
        const uint8_t* s = src + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++, d += 4, s += 4) {
            int a = s[3];
            if (a == 255) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; continue; }
            if (over_black) { d[0] = d[1] = d[2] = 0; }
            if (a == 0) continue;
            for (int c = 0; c < 3; c++) d[c] = (uint8_t)(d[c] + (((int)s[c] - (int)d[c]) * a + 127) / 255);
        }
    }
}

static void draw_layer_into_dst(DibSurf* dst, RataGpu* gpu, int slot, const RataLayoutLayer* l,
                                RataScreenCap* cap, FrameMonCache* fmc, bool* io_did_cursor) {
    if (l->hidden || l->transp >= 0.999f) return;
    int ow = dst->w, oh = dst->h;
    int dx = (int)llround((double)l->x * (double)ow);
    int dy = (int)llround((double)l->y * (double)oh);
    int dw = (int)llround((double)l->w * (double)ow);
    int dh = (int)llround((double)l->h * (double)oh);
    if (dw < 2 || dh < 2) return;
    if (dx + dw <= 0 || dy + dh <= 0 || dx >= ow || dy >= oh) return;

    if (l->black) {
        frame_fill_black(dst, gpu, dx, dy, dx + dw, dy + dh);
        return;
    }

    const DibSurf* src_surf = &cap->dib;
    int sx = 0, sy = 0, sw = 0, sh = 0, ox = 0, oy = 0;
    if (!capture_layer_source(cap, l, fmc, &src_surf, &sx, &sy, &sw, &sh, &ox, &oy) ||
        !src_surf || sw <= 0 || sh <= 0) {
        frame_fill_black(dst, gpu, dx, dy, dx + dw, dy + dh);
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

    /* Screen orientation: quarter turns and mirrors move pixels (exact); the residual angle is
     * the levelling Transform at fx[0] */
    bool oriented = l->orient_q != 0 || l->flip_h || l->flip_v;
    DibSurf osurf;
    if (oriented && sw >= 2 && sh >= 2 &&
        orient_area(src_surf, sx, sy, sw, sh, l->orient_q & 3, l->flip_h, l->flip_v, &osurf)) {
        src_surf = &osurf;
        sx = 0;
        sy = 0;
        sw = osurf.w;
        sh = osurf.h;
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
        if (fx > dx)           frame_fill_black(dst, gpu, dx, dy, fx, dy + dh);
        if (fx + fw < dx + dw) frame_fill_black(dst, gpu, fx + fw, dy, dx + dw, dy + dh);
        if (fy > dy)           frame_fill_black(dst, gpu, fx, dy, fx + fw, fy);
        if (fy + fh < dy + dh) frame_fill_black(dst, gpu, fx, fy + fh, fx + fw, dy + dh);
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
    /* The levelling Transform zooms in until the turned picture covers its box again */
    const RataVideoFx* lfx = l->fx;
    RataVideoFx lvl[RATA_MAX_VFX];
    if (fabsf(l->level) >= 0.005f && l->n_fx > 0 && l->fx[0].type == RATA_VPROC_TRANSFORM) {
        memcpy(lvl, l->fx, (size_t)l->n_fx * sizeof(RataVideoFx));
        double a  = fabs((double)l->level) * 3.14159265358979 / 180.0;
        double ar = (double)fw / (double)fh;
        if (ar < 1.0) ar = 1.0 / ar;
        lvl[0].v[RATA_VTR_ZOOM] = (float)(100.0 * (cos(a) + sin(a) * ar));
        lfx = lvl;
    }
    if (gpu) {
        rata_gpu_draw(gpu, slot, src_surf->px, src_surf->w, src_surf->h, sx, sy, sw, sh,
                      fx, fy, fw, fh, lfx, l->n_fx, l->transp);
    } else if (rata_vfx_chain_has_table(lfx, l->n_fx) || l->transp > 0.001f) {
        int x0 = fx < 0 ? 0 : fx, y0 = fy < 0 ? 0 : fy;
        int x1 = fx + fw > ow ? ow : fx + fw, y1 = fy + fh > oh ? oh : fy + fh;
        if (x1 - x0 >= 2 && y1 - y0 >= 2) {
            int cw = x1 - x0, ch = y1 - y0;
            uint8_t* buf = fx_temp((size_t)cw * (size_t)ch * 4u);
            if (buf) {
                DibSurf t;
                memset(&t, 0, sizeof(t));
                t.px = buf;
                t.w  = cw;
                t.h  = ch;
                blit_bgra_fast(&t, fx - x0, fy - y0, fw, fh, src_surf, sx, sy, sw, sh);
                fx_opaque(buf, (size_t)cw * (size_t)ch);
                run_chain_cpu(buf, cw, ch, lfx, l->n_fx);
                if (l->transp > 0.001f) {
                    int k = (int)lroundf((1.0f - l->transp) * 256.0f);
                    for (size_t i = 0, n = (size_t)cw * (size_t)ch; i < n; i++) buf[i * 4u + 3u] = (uint8_t)((buf[i * 4u + 3u] * k) >> 8);
                }
                composite_over(dst, x0, y0, buf, cw, ch, false);
            }
        }
    } else {
        blit_bgra_fast(dst, fx, fy, fw, fh, src_surf, sx, sy, sw, sh);
        for (int k = 0; k < l->n_fx && k < RATA_MAX_VFX; k++) {
            apply_fx_bgra(dst, fx, fy, fw, fh, &lfx[k]);
        }
    }
    /* The pointer is mapped onto the unturned picture only */
    if (l->cursor && !oriented && fabsf(l->level) < 0.005f && wcsncmp(l->dev_id, L"CAM:", 4) != 0) {
        if (overlay_cursor_mapped(dst, gpu, fx, fy, fw, fh, ox, oy, sx, sy, sw, sh) && io_did_cursor) {
            *io_did_cursor = true;
        }
    }
}

static void render_composite_layers(DibSurf* dst, RataGpu* gpu, const RataLayoutLayer* layers, int n,
                                    RataScreenCap* caps) {
    /* A base view whose box is the whole frame repaints every pixel of it (a Fit view
     * clears its own letterbox bars, a failed capture fills its box black), so the 8 MB
     * clear is only needed when the base leaves part of the frame uncovered. */
    bool full_opaque_base = false;
    if (n > 0 && !layers[0].hidden) {
        int bx = (int)llround((double)layers[0].x * (double)dst->w);
        int by = (int)llround((double)layers[0].y * (double)dst->h);
        int bw = (int)llround((double)layers[0].w * (double)dst->w);
        int bh = (int)llround((double)layers[0].h * (double)dst->h);
        /* A keyer or a transparent Transform edge lets the cleared frame show through */
        full_opaque_base = (bx <= 0 && by <= 0 && bx + bw >= dst->w && by + bh >= dst->h) &&
                           !rata_vfx_chain_has_table(layers[0].fx, layers[0].n_fx) && layers[0].transp < 0.001f;
    }
    if (gpu) {
        rata_gpu_clear(gpu); /* also binds the frame; a clear is free on the GPU */
    } else if (!full_opaque_base) {
        memset(dst->px, 0, (size_t)dst->w * (size_t)dst->h * 4u);
    }
    FrameMonCache fmc;
    fmc.count = 0;
    bool did_cursor = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) caps[k].drawn = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
        draw_layer_into_dst(dst, gpu, k, &layers[k], &caps[k], &fmc, &did_cursor);
    }
    if (did_cursor) GdiFlush();
}

/* Renders a whole job: views, then the processors after the root over the root's area.
   With gpu the frame is built on the GPU (dst only gives the size) and read back by the
   caller; without it, into dst on the CPU. */
static void render_job(DibSurf* dst, RataGpu* gpu, const RataVideoJob* job, RataScreenCap* caps) {
    render_composite_layers(dst, gpu, job->layers, job->num_layers, caps);
    if (job->n_post > 0) {
        int px = (int)llround((double)job->post_x * (double)dst->w);
        int py = (int)llround((double)job->post_y * (double)dst->h);
        int pw = (int)llround((double)job->post_w * (double)dst->w);
        int ph = (int)llround((double)job->post_h * (double)dst->h);
        if (gpu) {
            rata_gpu_apply_fx(gpu, px, py, pw, ph, job->post, job->n_post);
        } else if (rata_vfx_chain_has_table(job->post, job->n_post)) {
            int x0 = px < 0 ? 0 : px, y0 = py < 0 ? 0 : py;
            int x1 = px + pw > dst->w ? dst->w : px + pw, y1 = py + ph > dst->h ? dst->h : py + ph;
            if (x1 - x0 >= 2 && y1 - y0 >= 2) {
                int cw = x1 - x0, ch = y1 - y0;
                uint8_t* buf = fx_temp((size_t)cw * (size_t)ch * 4u);
                if (buf) {
                    for (int y = 0; y < ch; y++) {
                        memcpy(buf + (size_t)y * (size_t)cw * 4u,
                               dst->px + ((size_t)(y0 + y) * (size_t)dst->w + (size_t)x0) * 4u, (size_t)cw * 4u);
                    }
                    fx_opaque(buf, (size_t)cw * (size_t)ch);
                    run_chain_cpu(buf, cw, ch, job->post, job->n_post);
                    composite_over(dst, x0, y0, buf, cw, ch, true);
                }
            }
        } else {
            for (int k = 0; k < job->n_post && k < RATA_MAX_VFX; k++) {
                apply_fx_bgra(dst, px, py, pw, ph, &job->post[k]);
            }
        }
    }
}

/* Crossfade of a Layout's fullscreen switch: the outgoing frame is kept when the job's
   solo_sig changes and blended over the new frames for fade_ms */
typedef struct FadeState {
    uint32_t  sig;
    bool      have_sig;
    bool      active;
    bool      on_gpu;
    ULONGLONG start_ms;
    float     len_ms;
    uint8_t*  px;          /* CPU copy */
    int       w, h;
} FadeState;

static void fade_begin(FadeState* f, const RataVideoJob* job, const DibSurf* frame, RataGpu* gpu, bool frame_valid) {
    if (f->have_sig && job->solo_sig != f->sig && job->fade_ms >= 1.0f && frame_valid && frame->px) {
        bool ok = false;
        if (gpu) {
            ok = rata_gpu_snapshot(gpu);
        } else {
            size_t n = (size_t)frame->w * (size_t)frame->h * 4u;
            if (!f->px || f->w != frame->w || f->h != frame->h) {
                free(f->px);
                f->px = (uint8_t*)malloc(n);
            }
            if (f->px) {
                memcpy(f->px, frame->px, n);
                f->w = frame->w;
                f->h = frame->h;
                ok = true;
            }
        }
        if (ok) {
            f->active   = true;
            f->on_gpu   = gpu != NULL;
            f->start_ms = GetTickCount64();
            f->len_ms   = job->fade_ms;
        }
    }
    f->sig = job->solo_sig;
    f->have_sig = true;
}

/* After the new frame is drawn; true while the fade runs */
static bool fade_apply(FadeState* f, DibSurf* frame, RataGpu* gpu) {
    if (!f->active) return false;
    float t = (float)(GetTickCount64() - f->start_ms) / f->len_ms;
    if (t >= 1.0f || f->on_gpu != (gpu != NULL) || (!gpu && (f->w != frame->w || f->h != frame->h || !f->px))) {
        f->active = false;
        return false;
    }
    float keep = 1.0f - t * t * (3.0f - 2.0f * t);
    if (gpu) {
        rata_gpu_blend_snapshot(gpu, keep);
    } else {
        int k = (int)lroundf(keep * 256.0f);
        size_t n = (size_t)frame->w * (size_t)frame->h * 4u;
        uint8_t* d = frame->px;
        const uint8_t* o = f->px;
        for (size_t i = 0; i < n; i++) d[i] = (uint8_t)((d[i] * (256 - k) + o[i] * k + 128) >> 8);
    }
    return true;
}

static void fade_free(FadeState* f) {
    free(f->px);
    memset(f, 0, sizeof(*f));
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

static void publish_analysis_from_bgra(const uint8_t* src_px, int sw, int sh) {
    if (!src_px || sw < 2 || sh < 2 || (uint32_t)sw * (uint32_t)sh > SCR_ANA_MAX_W * SCR_ANA_MAX_H) return;
    EnterCriticalSection(&g_pv.lock);
    if (!g_pv.ana_px) g_pv.ana_px = (uint32_t*)malloc((size_t)SCR_ANA_MAX_W * SCR_ANA_MAX_H * sizeof(uint32_t));
    if (g_pv.ana_px) {
        memcpy(g_pv.ana_px, src_px, (size_t)sw * (size_t)sh * 4u);
        g_pv.ana_w     = (uint32_t)sw;
        g_pv.ana_h     = (uint32_t)sh;
        g_pv.ana_valid = true;
        InterlockedIncrement(&g_pv.ana_seq);
    }
    LeaveCriticalSection(&g_pv.lock);
}

static bool analysis_wanted(void) {
    DWORD rq = (DWORD)InterlockedCompareExchange(&g_pv.ana_req_ms, 0, 0);
    return rq != 0u && (DWORD)(GetTickCount() - rq) < SCR_ANA_LEASE;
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

/* ---- Video Encoder frame producer -----------------------------------------------------
 * One thread per running Video Encoder: paces itself at the encoder's fps, renders the
 * encoder's upstream chain into a frame of the encoder's size, converts it to NV12 and
 * hands it to the export. With FPS Lock frames sit on the exact 1/fps grid; without it a
 * frame is only produced when a visible view delivered something new (keep-alive 250 ms). */

#define VENC_MAX_SUBS 8

typedef struct VencCore VencCore;

/* Subscription handle returned by rata_venc_start */
struct RataVencRun {
    VencCore*       core;
    RataVencFrameFn fn;
    void*           user;
    LONGLONG        t0_qpc;     /* the subscriber's own start time */
};

struct VencCore {
    CRITICAL_SECTION lock;
    RataVideoJob     job;          /* under lock */
    int              enc_node;
    uint32_t         w, h, fps;
    volatile LONG    fps_lock;
    volatile LONG    stop;
    volatile LONG    actual_fps;
    volatile LONG    gpu;          /* 1 while frames are composed on the GPU */
    HANDLE           thread;
    LONGLONG         t0_qpc;
    LONGLONG         freq;
    SRWLOCK          subs_lock;    /* subscribers: one capture feeds every export using it */
    RataVencRun*     subs[VENC_MAX_SUBS];
    int              nsubs;
};

/* Running encoders, so the preview thread leaves their cameras alone */
static VencCore* volatile g_vencs[RATA_MAX_NODES];
static SRWLOCK            g_vencs_lock = SRWLOCK_INIT;   /* start / stop of subscriptions */

/* Hands a frame to every subscriber, with times relative to each one's own start */
static void core_dispatch(VencCore* r, IMFMediaBuffer* buf, LONGLONG pts, LONGLONG now) {
    AcquireSRWLockShared(&r->subs_lock);
    for (int i = 0; i < r->nsubs; i++) {
        RataVencRun* s = r->subs[i];
        LONGLONG d = ((r->t0_qpc - s->t0_qpc) * 10000000LL) / r->freq;
        s->fn(s->user, buf, pts + d, now + d);
    }
    ReleaseSRWLockShared(&r->subs_lock);
}

static bool job_uses_camera(const RataVideoJob* job) {
    for (int k = 0; k < job->num_layers; k++) {
        if (wcsncmp(job->layers[k].dev_id, L"CAM:", 4) == 0) return true;
    }
    return false;
}

/* The GPU failed mid-recording: release it and render this frame on the CPU */
static RataGpu* venc_drop_gpu(VencCore* r, RataGpu* gpu, DibSurf* frame, const RataVideoJob* job,
                              RataScreenCap* caps, bool* io_on_cpu) {
    rata_gpu_destroy(gpu);
    InterlockedExchange(&r->gpu, 0);
    render_job(frame, NULL, job, caps);
    *io_on_cpu = true;
    return NULL;
}

/* Hands the oldest frame queued on the GPU to the writer; false when the GPU failed */
static bool venc_emit_queued(VencCore* r, RataGpu* gpu, DWORD nv12_sz, LONGLONG pts, LONGLONG now) {
    IMFMediaBuffer* buf = NULL;
    BYTE* ptr = NULL;
    if (FAILED(MFCreateMemoryBuffer(nv12_sz, &buf)) || !buf) return rata_gpu_fetch_nv12(gpu, NULL);
    if (FAILED(IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL))) {
        IMFMediaBuffer_Release(buf);
        return rata_gpu_fetch_nv12(gpu, NULL);
    }
    bool ok = rata_gpu_fetch_nv12(gpu, ptr);
    IMFMediaBuffer_Unlock(buf);
    if (ok) {
        IMFMediaBuffer_SetCurrentLength(buf, nv12_sz);
        core_dispatch(r, buf, pts, now);
    }
    IMFMediaBuffer_Release(buf);
    return ok;
}

static DWORD WINAPI venc_thread(LPVOID param) {
    VencCore* r = (VencCore*)param;
    enable_thread_per_monitor_dpi();
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);

    bool period_set = (timeBeginPeriod(1) == TIMERR_NOERROR);
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    RataScreenCap* caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) caps[k].use_async_win = true;
    }
    RataVideoJob* job = (RataVideoJob*)calloc(1, sizeof(RataVideoJob));
    ViewFpsMeter* meters = (ViewFpsMeter*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(ViewFpsMeter));
    DibSurf frame = {0};
    dib_ensure(&frame, (int)r->w, (int)r->h);
    DWORD nv12_sz = r->w * r->h * 3u / 2u;
    /* GPU composition when a D3D11 device is available, the CPU path otherwise or as soon
       as the GPU fails (device removed, driver update) */
    RataGpu* gpu = rata_gpu_create((int)r->w, (int)r->h);
    InterlockedExchange(&r->gpu, gpu ? 1 : 0);
    bool frame_on_cpu = false; /* frame.px holds this frame (CPU render or BGRA readback) */

    const LONGLONG fps = (LONGLONG)r->fps;
    const LONGLONG frame_dur_hns = 10000000LL / fps;
    static const LONGLONG kKeepAliveHns = 2500000LL;
    uint64_t frame_idx     = 0;
    DWORD    last_pv_ms    = 0;
    LONG     prev_async[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_async[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_sync[RATA_MAX_LAYOUT_LAYERS];
    LONGLONG last_emit_hns = -1;
    LONGLONG last_emit_pts = -1;
    POINT    last_cursor   = { -1000000, -1000000 };
    LONGLONG queued_pts    = 0;   /* frame waiting in a GPU readback slot */
    LONGLONG queued_now    = 0;
    uint64_t win_frames    = 0;
    LONGLONG win_start_hns = 0;
    memset(prev_async, 0, sizeof(prev_async));
    FadeState fade;
    memset(&fade, 0, sizeof(fade));

#define VENC_NOW_HNS() ((qpc_now() - r->t0_qpc) * 10000000LL / r->freq)

    while (caps && job && frame.px && !InterlockedCompareExchange(&r->stop, 0, 0)) {
        LONGLONG elapsed_hns = VENC_NOW_HNS();
        LONGLONG next_hns    = ((LONGLONG)frame_idx * 10000000LL) / fps;
        if (elapsed_hns < next_hns) {
            LONGLONG wait_hns = next_hns - elapsed_hns;
            if (wait_hns > 5000LL && timer) {
                LARGE_INTEGER due;
                due.QuadPart = -(wait_hns > 100000LL ? 100000LL : wait_hns);
                SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
                WaitForSingleObject(timer, 12);
                continue;
            }
            if (wait_hns > 10000LL) { Sleep(1); continue; }
        }

        /* The frame queued on the last pass: the GPU had a whole frame interval for it, so
           reading it now does not stall this thread */
        if (gpu && rata_gpu_nv12_pending(gpu) && !venc_emit_queued(r, gpu, nv12_sz, queued_pts, queued_now)) {
            rata_gpu_destroy(gpu);
            gpu = NULL;
            InterlockedExchange(&r->gpu, 0);
        }

        EnterCriticalSection(&r->lock);
        memcpy(job, &r->job, sizeof(*job));
        LeaveCriticalSection(&r->lock);
        int n_layers = job->num_layers;

        for (int k = 0; k < n_layers; k++) {
            snap_async[k] = cap_async_frames(&caps[k]);
            snap_sync[k]  = caps[k].frames_sync;
        }
        fade_begin(&fade, job, &frame, gpu, frame_idx > 0);
        render_job(&frame, gpu, job, caps);
        bool fading = fade_apply(&fade, &frame, gpu);
        frame_on_cpu = (gpu == NULL);
        if (gpu && !rata_gpu_ok(gpu)) gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
        if (meters) view_fps_update(meters, job->layers, n_layers, caps, r->enc_node);

        DWORD now_ms = GetTickCount();
        if (InterlockedCompareExchange(&g_pv.target_node, 0, 0) == r->enc_node &&
            (uint32_t)(now_ms - last_pv_ms) >= 50u) {
            last_pv_ms = now_ms;
            if (!frame_on_cpu && gpu) {
                if (rata_gpu_read_bgra(gpu, frame.px)) frame_on_cpu = true;
                else gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
            }
            publish_preview_from_bgra(frame.px, (int)r->w, (int)r->h);
        }

        LONGLONG now_hns = VENC_NOW_HNS();
        LONGLONG pts     = now_hns;
        bool     emit    = true;
        if (InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0) {
            LONGLONG slot = (now_hns + frame_dur_hns / 2) / frame_dur_hns;
            pts = (LONGLONG)(((long double)slot * 10000000.0L) / (long double)fps);
            if (last_emit_pts >= 0 && pts <= last_emit_pts) {
                LONGLONG prev_slot = (LONGLONG)(((long double)last_emit_pts * (long double)fps) / 10000000.0L + 0.5L);
                pts = (LONGLONG)(((long double)(prev_slot + 1) * 10000000.0L) / (long double)fps);
            }
        } else {
            bool   changed    = fading;   /* a crossfade changes every frame */
            bool   want_cur   = false;
            LONG64 newest_qpc = 0;
            for (int k = 0; k < n_layers; k++) {
                if (caps[k].drawn) {
                    if (snap_async[k] != prev_async[k] || caps[k].frames_sync != snap_sync[k]) {
                        changed = true;
                        LONG64 q = cap_last_frame_qpc(&caps[k]);
                        if (q > newest_qpc) newest_qpc = q;
                    }
                    if (job->layers[k].cursor && wcsncmp(job->layers[k].dev_id, L"CAM:", 4) != 0) want_cur = true;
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
                LONGLONG src_hns = ((newest_qpc - r->t0_qpc) * 10000000LL) / r->freq;
                if (src_hns <= now_hns && src_hns > now_hns - 2 * frame_dur_hns) pts = src_hns;
            }
            if (emit && last_emit_pts >= 0 && pts < last_emit_pts + frame_dur_hns / 2) {
                pts = last_emit_pts + frame_dur_hns / 2;
                if (pts > now_hns) pts = now_hns;
            }
        }

        if (emit && SUCCEEDED(hr_mf)) {
            if (gpu) {
                /* Queued now, handed over on the next pass (see venc_emit_queued) */
                if (rata_gpu_submit_nv12(gpu)) {
                    queued_pts = pts;
                    queued_now = now_hns;
                } else {
                    gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
                }
            }
            IMFMediaBuffer* buf = NULL;
            if (!gpu && SUCCEEDED(MFCreateMemoryBuffer(nv12_sz, &buf)) && buf) {
                BYTE* ptr = NULL;
                if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &ptr, NULL, NULL))) {
                    bgra_to_nv12_bt709(frame.px, (int)r->w, (int)r->h, ptr);
                    IMFMediaBuffer_Unlock(buf);
                    IMFMediaBuffer_SetCurrentLength(buf, nv12_sz);
                    core_dispatch(r, buf, pts, now_hns);
                }
                IMFMediaBuffer_Release(buf);
            }
            last_emit_hns = now_hns;
            last_emit_pts = pts;
            win_frames++;
            if (win_start_hns == 0) {
                win_start_hns = now_hns;
            } else if (now_hns - win_start_hns >= 5000000LL) {
                double dt_s = (double)(now_hns - win_start_hns) / 10000000.0;
                InterlockedExchange(&r->actual_fps, (LONG)llround((double)win_frames / dt_s));
                win_frames    = 0;
                win_start_hns = now_hns;
            }
        }

        frame_idx++;
        LONGLONG after_hns   = VENC_NOW_HNS();
        LONGLONG target_next = ((LONGLONG)frame_idx * 10000000LL) / fps;
        if (after_hns > target_next + frame_dur_hns * 2LL) {
            frame_idx = (uint64_t)((after_hns * fps) / 10000000LL) + 1ULL;
        }
    }
#undef VENC_NOW_HNS

    /* The last frame is still queued: deliver it before the writer is told to stop */
    if (gpu && rata_gpu_nv12_pending(gpu) && SUCCEEDED(hr_mf)) venc_emit_queued(r, gpu, nv12_sz, queued_pts, queued_now);

    if (timer) CloseHandle(timer);
    if (period_set) timeEndPeriod(1);
    rata_gpu_destroy(gpu);
    fx_thread_cleanup();
    fade_free(&fade);
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&caps[k]);
        free(caps);
    }
    dib_free(&frame);
    free(job);
    free(meters);
    if (SUCCEEDED(hr_mf)) MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

static void venc_build_job(VencCore* r, const RataAppState* st, RataVideoJob* job) {
    const RataNode* nd = &st->nodes[r->enc_node];
    if (!rata_screen_build_job(st, r->enc_node, r->w, r->h, nd->scr_fit, job)) {
        memset(job, 0, sizeof(*job)); /* No source connected: black frames */
    }
}

static void preview_release_devices(void);

static VencCore* core_start(int enc_node, const RataAppState* st, int64_t t0_qpc) {
    const RataNode* nd = &st->nodes[enc_node];
    VencCore* r = (VencCore*)calloc(1, sizeof(VencCore));
    if (!r) return NULL;
    InitializeCriticalSection(&r->lock);
    InitializeSRWLock(&r->subs_lock);
    r->enc_node = enc_node;
    rata_screen_resolve_dims(nd, &r->w, &r->h);
    r->fps = nd->scr_fps;
    if (r->fps < 5u) r->fps = 5u;
    if (r->fps > 120u) r->fps = 120u;
    r->fps_lock   = nd->scr_fps_lock ? 1 : 0;
    r->actual_fps = (LONG)r->fps;
    r->t0_qpc     = t0_qpc;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    r->freq = f.QuadPart;
    venc_build_job(r, st, &r->job);

    /* A camera opens only once: the preview gives its devices up while encoding */
    if (job_uses_camera(&r->job)) preview_release_devices();

    InterlockedExchangePointer((PVOID*)&g_vencs[enc_node], r);
    r->thread = CreateThread(NULL, 0, venc_thread, r, 0, NULL);
    if (!r->thread) {
        InterlockedExchangePointer((PVOID*)&g_vencs[enc_node], NULL);
        DeleteCriticalSection(&r->lock);
        free(r);
        return NULL;
    }
    return r;
}

static void core_stop(VencCore* r) {
    InterlockedExchange(&r->stop, 1);
    if (r->thread) {
        WaitForSingleObject(r->thread, INFINITE);
        CloseHandle(r->thread);
    }
    InterlockedCompareExchangePointer((PVOID*)&g_vencs[r->enc_node], NULL, r);
    DeleteCriticalSection(&r->lock);
    free(r);
}

/* Subscribes to the encoder: the first subscriber starts its capture thread, later ones
   (another export using the same encoder) share it */
RataVencRun* rata_venc_start(int enc_node, const RataAppState* st, int64_t t0_qpc,
                             RataVencFrameFn fn, void* user) {
    if (!g_scr_inited) rata_screen_init_all();
    if (!st || !fn || enc_node < 0 || enc_node >= RATA_MAX_NODES) return NULL;
    const RataNode* nd = &st->nodes[enc_node];
    if (!nd->used || nd->kind != RATA_NODE_VIDEO_ENC) return NULL;

    RataVencRun* s = (RataVencRun*)calloc(1, sizeof(RataVencRun));
    if (!s) return NULL;
    s->fn     = fn;
    s->user   = user;
    s->t0_qpc = t0_qpc;
    AcquireSRWLockExclusive(&g_vencs_lock);
    VencCore* r = (VencCore*)InterlockedCompareExchangePointer((PVOID*)&g_vencs[enc_node], NULL, NULL);
    if (r && r->nsubs >= VENC_MAX_SUBS) r = NULL, s->core = NULL;
    else if (!r) r = core_start(enc_node, st, t0_qpc);
    if (r) {
        AcquireSRWLockExclusive(&r->subs_lock);
        r->subs[r->nsubs++] = s;
        ReleaseSRWLockExclusive(&r->subs_lock);
        s->core = r;
    }
    ReleaseSRWLockExclusive(&g_vencs_lock);
    if (!s->core) { free(s); return NULL; }
    return s;
}

/* Ends a subscription: no callback reaches it once this returns; the last one stops the
   capture thread */
void rata_venc_stop(RataVencRun* s) {
    if (!s) return;
    AcquireSRWLockExclusive(&g_vencs_lock);
    VencCore* r = s->core;
    int left = 0;
    if (r) {
        AcquireSRWLockExclusive(&r->subs_lock);
        for (int i = 0; i < r->nsubs; i++) {
            if (r->subs[i] == s) {
                memmove(&r->subs[i], &r->subs[i + 1], (size_t)(r->nsubs - i - 1) * sizeof(r->subs[0]));
                r->nsubs--;
                break;
            }
        }
        left = r->nsubs;
        ReleaseSRWLockExclusive(&r->subs_lock);
        if (left == 0) core_stop(r);
    }
    ReleaseSRWLockExclusive(&g_vencs_lock);
    free(s);
}

void rata_venc_update_live(RataVencRun* s, const RataAppState* st) {
    if (!s || !s->core || !st) return;
    VencCore* r = s->core;
    RataVideoJob* job = (RataVideoJob*)malloc(sizeof(RataVideoJob));
    if (!job) return;
    venc_build_job(r, st, job);
    InterlockedExchange(&r->fps_lock, st->nodes[r->enc_node].scr_fps_lock ? 1 : 0);
    EnterCriticalSection(&r->lock);
    memcpy(&r->job, job, sizeof(*job));
    LeaveCriticalSection(&r->lock);
    free(job);
}

void rata_venc_get_info(RataVencRun* s, uint32_t* out_w, uint32_t* out_h, uint32_t* out_fps,
                        bool* out_lock, uint32_t* out_actual_fps) {
    if (!s || !s->core) return;
    VencCore* r = s->core;
    if (out_w)   *out_w   = r->w;
    if (out_h)   *out_h   = r->h;
    if (out_fps) *out_fps = r->fps;
    if (out_lock) *out_lock = InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0;
    if (out_actual_fps) *out_actual_fps = (uint32_t)InterlockedCompareExchange(&r->actual_fps, 0, 0);
}

bool rata_venc_uses_gpu(RataVencRun* s) {
    return s && s->core && InterlockedCompareExchange(&s->core->gpu, 0, 0) != 0;
}
/* True when a running encoder captures a camera this job also needs */
static bool camera_busy_for(const RataVideoJob* job) {
    if (!job_uses_camera(job)) return false;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        if (InterlockedCompareExchangePointer((PVOID*)&g_vencs[i], NULL, NULL) != NULL) return true;
    }
    return false;
}
static DWORD WINAPI screen_preview_thread(LPVOID param) {
    (void)param;
    enable_thread_per_monitor_dpi();
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    RataScreenCap* caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
    DibSurf pv_surf = {0};
    RataVideoJob* job = (RataVideoJob*)calloc(1, sizeof(RataVideoJob));
    DWORD idle_since_ms = 0;
    bool  idle_armed    = false;
    ViewFpsMeter* meters = (ViewFpsMeter*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(ViewFpsMeter));
    LONG  meters_node   = -1;
    FadeState pv_fade;
    memset(&pv_fade, 0, sizeof(pv_fade));

    while (!InterlockedCompareExchange(&g_pv.stop_req, 0, 0)) {
        LONG tidx = InterlockedCompareExchange(&g_pv.target_node, 0, 0);
        bool rel  = (InterlockedCompareExchange(&g_pv.release_req, 0, 0) != 0);
        bool rec  = false;
        if (job && tidx >= 0 && tidx < RATA_MAX_NODES) {
            EnterCriticalSection(&g_pv.lock);
            memcpy(job, &g_pv.job, sizeof(*job));
            LeaveCriticalSection(&g_pv.lock);
            /* A running encoder owns the camera; an encoder previews itself */
            rec = camera_busy_for(job) ||
                  InterlockedCompareExchangePointer((PVOID*)&g_vencs[tidx], NULL, NULL) != NULL;
        }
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

        uint32_t ow = 1920u, oh = 1080u;
        EnterCriticalSection(&g_pv.lock);
        memcpy(job, &g_pv.job, sizeof(*job));
        ow = g_pv.out_w;
        oh = g_pv.out_h;
        LeaveCriticalSection(&g_pv.lock);
        int n_layers = job->num_layers;
        RataLayoutLayer* local_layers = job->layers;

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

        /* A video analyzer on screen wants the picture at output resolution (up to
           1920x1080): render that and derive the preview from it; otherwise 320x180 */
        bool ana = analysis_wanted();
        uint32_t pw = 0, ph = 0;
        if (ana) {
            uint32_t bw = ow >= oh ? SCR_ANA_MAX_W : SCR_ANA_MAX_H;
            uint32_t bh = ow >= oh ? SCR_ANA_MAX_H : SCR_ANA_MAX_W;
            if (ow >= 2u && ow < bw) bw = ow;
            if (oh >= 2u && oh < bh) bh = oh;
            compute_pv_fit_size(ow, oh, bw, bh, &pw, &ph);
        } else {
            compute_pv_fit_size(ow, oh, SCR_PV_MAX_W, SCR_PV_MAX_H, &pw, &ph);
            if (g_pv.ana_valid) {
                EnterCriticalSection(&g_pv.lock);
                g_pv.ana_valid = false;
                LeaveCriticalSection(&g_pv.lock);
            }
        }
        dib_ensure(&pv_surf, (int)pw, (int)ph);

        if (pv_surf.px && caps) {
            fade_begin(&pv_fade, job, &pv_surf, NULL, true);
            render_job(&pv_surf, NULL, job, caps); /* on the CPU: cheaper than a GPU round trip at these sizes */
            fade_apply(&pv_fade, &pv_surf, NULL);
            publish_preview_from_bgra(pv_surf.px, (int)pw, (int)ph);
            if (ana) publish_analysis_from_bgra(pv_surf.px, (int)pw, (int)ph);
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
    fx_thread_cleanup();
    fade_free(&pv_fade);
    free(meters);
    free(job);
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&caps[k]);
        free(caps);
    }
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

void rata_screen_init_all(void) {
    if (g_scr_inited) return;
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
        if (g_pv.ana_px)      { free(g_pv.ana_px); g_pv.ana_px = NULL; }
        DeleteCriticalSection(&g_pv.lock);
    }

    g_scr_inited = false;
}

static void preview_release_devices(void) {
    if (!g_pv.thread) return;
    if (g_pv.released_ev) ResetEvent(g_pv.released_ev);
    InterlockedExchange(&g_pv.release_req, 1);
    if (g_pv.wake_ev) SetEvent(g_pv.wake_ev);
    if (g_pv.released_ev) WaitForSingleObject(g_pv.released_ev, 1800);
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

static bool is_video_node(RataNodeKind k) {
    return k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT || k == RATA_NODE_VIDEO_PROC || k == RATA_NODE_VIDEO_ENC;
}

void rata_screen_preview_sync(int node_idx, const RataAppState* st) {
    if (!g_scr_inited) return;
    if (node_idx < 0 || node_idx >= RATA_MAX_NODES || !st || !st->nodes[node_idx].used ||
        !is_video_node(st->nodes[node_idx].kind)) {
        if (InterlockedCompareExchange(&g_pv.target_node, 0, 0) != -1) {
            InterlockedExchange(&g_pv.target_node, -1);
            EnterCriticalSection(&g_pv.lock);
            g_pv.job.num_layers = 0;
            g_pv.valid = false;
            g_pv.ana_valid = false;
            LeaveCriticalSection(&g_pv.lock);
        }
        return;
    }

    /* Preview frame size: the encoder's output, else the root's own size
       (Layout canvas or Screen native size) */
    const RataNode* nd = &st->nodes[node_idx];
    uint32_t ow = 1920u, oh = 1080u;
    RataScreenFit fit = RATA_SCR_FIT;
    if (nd->kind == RATA_NODE_VIDEO_ENC) {
        rata_screen_resolve_dims(nd, &ow, &oh);
        fit = nd->scr_fit;
    } else {
        int root = rata_graph_video_upstream(st, node_idx, NULL, 0, NULL);
        if (root >= 0) rata_screen_resolve_dims(&st->nodes[root], &ow, &oh);
    }

    RataVideoJob* job = (RataVideoJob*)malloc(sizeof(RataVideoJob));
    if (!job) return;
    rata_screen_build_job(st, node_idx, ow, oh, fit, job);

    bool wake = false;
    EnterCriticalSection(&g_pv.lock);
    if (g_pv.target_node != node_idx || g_pv.out_w != ow || g_pv.out_h != oh ||
        memcmp(&g_pv.job, job, sizeof(*job)) != 0) {
        if (g_pv.target_node != node_idx) g_pv.valid = g_pv.ana_valid = false;
        memcpy(&g_pv.job, job, sizeof(*job));
        g_pv.out_w = ow;
        g_pv.out_h = oh;
        wake = true;
    }
    LeaveCriticalSection(&g_pv.lock);
    free(job);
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

bool rata_screen_preview_copy(uint32_t* dst, uint32_t cap_w, uint32_t cap_h, uint32_t* out_w, uint32_t* out_h) {
    if (!g_scr_inited || !dst || !g_pv.px) return false;
    EnterCriticalSection(&g_pv.lock);
    bool ok = g_pv.valid && g_pv.pw >= 2u && g_pv.ph >= 2u;
    if (ok) {
        uint32_t w = g_pv.pw < cap_w ? g_pv.pw : cap_w, h = g_pv.ph < cap_h ? g_pv.ph : cap_h;
        for (uint32_t y = 0; y < h; ++y) memcpy(dst + (size_t)y * w, g_pv.px + (size_t)y * SCR_PV_MAX_W, w * sizeof(uint32_t));
        if (out_w) *out_w = w;
        if (out_h) *out_h = h;
    }
    LeaveCriticalSection(&g_pv.lock);
    return ok;
}

uint32_t rata_screen_preview_seq(void) {
    return g_scr_inited ? (uint32_t)InterlockedCompareExchange(&g_pv.seq, 0, 0) : 0u;
}

void rata_screen_analysis_request(void) {
    if (!g_scr_inited) return;
    DWORD now = GetTickCount();
    if (now == 0u) now = 1u;
    bool was = analysis_wanted();
    InterlockedExchange(&g_pv.ana_req_ms, (LONG)now);
    if (!was && g_pv.wake_ev) SetEvent(g_pv.wake_ev);   /* switch to full size right away */
}

bool rata_screen_analysis_copy(uint32_t* dst, size_t cap_px, uint32_t* io_seq, uint32_t* out_w, uint32_t* out_h) {
    if (!g_scr_inited || !dst || !io_seq) return false;
    EnterCriticalSection(&g_pv.lock);
    bool ok = g_pv.ana_valid && g_pv.ana_px && g_pv.valid &&
              (size_t)g_pv.ana_w * (size_t)g_pv.ana_h <= cap_px;
    if (ok) {
        uint32_t seq = (uint32_t)g_pv.ana_seq;
        if (seq != *io_seq) memcpy(dst, g_pv.ana_px, (size_t)g_pv.ana_w * (size_t)g_pv.ana_h * sizeof(uint32_t));
        *io_seq = seq;
        if (out_w) *out_w = g_pv.ana_w;
        if (out_h) *out_h = g_pv.ana_h;
    }
    LeaveCriticalSection(&g_pv.lock);
    return ok;
}
