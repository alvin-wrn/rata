/* The video engine: sources and their capture (screens, windows, files, other computers), the layers and effects
   of each frame, fades and previews. Cameras, drawn sources, the Video Encoder frame producer and analysis
   pictures are in rata_screen_*.c, which share video/rata_screen_int.h. */
#include "video/rata_screen_int.h"

const GUID kMF_VidNV12  = { 0x3231564E, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_VidYUY2  = { 0x32595559, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_VidRGB24 = { 0x00000014, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_VidARGB32= { 0x00000015, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_VidRGB32 = { 0x00000016, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_TypeVid  = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
const GUID kMF_MtMajor  = { 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
const GUID kMF_MtSub    = { 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
const GUID kMF_MtFSize  = { 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d } };
const GUID kMF_MtDefStride = { 0x644b4e48, 0x1e02, 0x4516, { 0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6 } };
const GUID kMF_SrVidProc       = { 0xfb394f3d, 0xccf1, 0x42ee, { 0xbb, 0xb3, 0xf9, 0xb8, 0x45, 0xd5, 0x68, 0x1d } };
const GUID kMF_DevSrcType      = { 0xc60ac5fe, 0x252a, 0x478f, { 0xa0, 0xef, 0xbc, 0x8f, 0xa5, 0xf7, 0xca, 0xd3 } };
const GUID kMF_VidCapGuid      = { 0x8ac3587a, 0x4ae7, 0x42d8, { 0x99, 0xe0, 0x0a, 0x60, 0x13, 0xee, 0xf9, 0x0f } };
const GUID kMF_VidCapFriendly  = { 0x60d0e559, 0x52f8, 0x4fa2, { 0xbb, 0xce, 0xac, 0xdb, 0x34, 0xa8, 0xec, 0x01 } };
const GUID kMF_VidCapSymLink   = { 0x58f0aad8, 0x22bf, 0x4f8a, { 0xbb, 0x3d, 0xd2, 0xc4, 0x97, 0x8c, 0x6e, 0x2f } };
const GUID kIID_IMF2DBuffer    = { 0x7dc9d5f9, 0x9ed9, 0x44ec, { 0x9b, 0xbf, 0x06, 0x00, 0xbb, 0x58, 0x9f, 0xbb } };

void enable_thread_per_monitor_dpi(void) {
    typedef HANDLE (WINAPI *PFN_SetThreadDpiCtx)(HANDLE);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    PFN_SetThreadDpiCtx fn = (PFN_SetThreadDpiCtx)(void*)GetProcAddress(u32, "SetThreadDpiAwarenessContext");
    if (fn) {
        fn((HANDLE)(intptr_t)-4); /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
    }
}

bool raw_ensure(RawPic* r, size_t n) {
    if (r->cap >= n) return true;
    free(r->px);
    r->px  = (uint8_t*)malloc(n);
    r->cap = r->px ? n : 0u;
    return r->px != NULL;
}
size_t raw_size(const RawPic* r) {
    return r->src == RATA_GPU_SRC_P010 ? (size_t)r->w * (size_t)(r->h + (r->h + 1) / 2) * 2u : (size_t)r->w * (size_t)r->h * 8u;
}
void raw_free(RawPic* r) { free(r->px); memset(r, 0, sizeof(*r)); }

#define CAP_TILE_PX 64

RataScreenPreview g_pv;
bool              g_scr_inited = false;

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

/* Number for new picture content, unique in the process (the GPU compositor uploads a picture
 * only when its number changed) */
static uint64_t new_content(void) {
    static volatile LONG64 n;
    return (uint64_t)InterlockedIncrement64(&n);
}

/* A worker thread (camera / window) delivered a new frame, taken at time qpc. */
void async_note_frame(AsyncSrc* a, LONG64 qpc) {
    InterlockedExchange64(&a->last_qpc, qpc);
    InterlockedIncrement(&a->frames);
}

/* The compositor thread grabbed `n` new frames itself (DXGI / GDI), the newest from time qpc. */
static void cap_note_frames_sync(RataScreenCap* c, LONG n, LONG64 qpc) {
    if (n <= 0) return;
    c->last_frame_qpc = qpc;
    c->frames_sync += n;
}

/* Frames delivered by this cap's workers (current ones plus those already let go). */
LONG cap_async_frames(RataScreenCap* c) {
    LONG n = c->frames_async;
    if (c->cam) n += InterlockedCompareExchange(&c->cam->frames, 0, 0);
    if (c->win) n += InterlockedCompareExchange(&c->win->frames, 0, 0);
    return n;
}

/* QPC time of the newest frame from any of this cap's sources. */
LONG64 cap_last_frame_qpc(RataScreenCap* c) {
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
        cap_note_frames_sync(c, 1, qpc_now());
    }
}

static LONG cap_frame_total(RataScreenCap* c) {
    return cap_async_frames(c) + c->frames_sync + c->frames_wgc + (c->wgc[0] && !c->wgc_mon ? (LONG)rata_wgc_count(c->wgc[0]) : 0);
}

/* Update the per-layer meters after a composite and publish them for `node_idx`. */
void view_fps_update(ViewFpsMeter* m, const RataLayoutLayer* layers, int n,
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

static HWND find_target_window(const wchar_t* dev_id, bool* out_exact) {
    wchar_t exe[128], title[128];
    *out_exact = false;
    parse_win_dev_id(dev_id, exe, 128, title, 128);
    if (!exe[0]) return NULL;
    WinFindCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.exe = exe;
    ctx.title_hint = title;
    EnumWindows(find_win_cb, (LPARAM)&ctx);
    *out_exact = ctx.best_exact != NULL || !title[0];
    return ctx.best_exact ? ctx.best_exact : ctx.best_fallback;
}

/* Window each "WIN:" source stands for. Listing every window and opening their processes costs
 * milliseconds, so it happens only when the window is gone or hidden, or when it was only the
 * nearest match (another title of the same program). A window that changes its title stays. */
typedef struct WinTarget {
    wchar_t   dev_id[256];
    HWND      hw;
    DWORD     pid;
    bool      exact;
    ULONGLONG next_ms;   /* no new search before */
} WinTarget;

#define WIN_TGTS 512
static WinTarget g_win_tgt[WIN_TGTS];
static int       g_win_tgt_next;
static SRWLOCK   g_win_tgt_lock = SRWLOCK_INIT;   /* never held while listing windows: reading the
                                                     title of one of our own needs the UI thread */

static HWND window_target(const wchar_t* dev_id) {
    WinTarget e;
    memset(&e, 0, sizeof(e));
    AcquireSRWLockShared(&g_win_tgt_lock);
    for (int i = 0; i < WIN_TGTS; i++) {
        if (g_win_tgt[i].dev_id[0] && _wcsicmp(g_win_tgt[i].dev_id, dev_id) == 0) { e = g_win_tgt[i]; break; }
    }
    ReleaseSRWLockShared(&g_win_tgt_lock);

    DWORD pid = 0;
    if (e.hw) GetWindowThreadProcessId(e.hw, &pid);
    bool alive = e.hw && pid != 0 && pid == e.pid, shown = alive && IsWindowVisible(e.hw);
    ULONGLONG now = GetTickCount64();
    if ((shown && e.exact) || now < e.next_ms) return alive ? e.hw : NULL;

    bool exact = false;
    HWND hw = find_target_window(dev_id, &exact);
    if (alive && !exact && (shown || e.exact)) hw = e.hw;   /* keep it: the other one is no better */
    else e.exact = exact;
    pid = 0;
    if (hw) GetWindowThreadProcessId(hw, &pid);
    wcsncpy(e.dev_id, dev_id, 255);
    e.dev_id[255] = L'\0';
    e.hw      = hw;
    e.pid     = pid;
    e.next_ms = now + ((shown || hw) ? 1000u : 500u);

    AcquireSRWLockExclusive(&g_win_tgt_lock);
    int k = -1;
    for (int i = 0; i < WIN_TGTS && k < 0; i++) if (g_win_tgt[i].dev_id[0] && _wcsicmp(g_win_tgt[i].dev_id, dev_id) == 0) k = i;
    if (k < 0) { k = g_win_tgt_next; g_win_tgt_next = (g_win_tgt_next + 1) % WIN_TGTS; }
    g_win_tgt[k] = e;
    ReleaseSRWLockExclusive(&g_win_tgt_lock);
    return hw;
}

static bool window_is_cloaked(HWND hw) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hw, 14, &cloaked, sizeof(cloaked))) && cloaked != 0;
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

#define CAMS_MAX RATA_MAX_DEVICES      /* cameras known at once */
typedef struct CamDimEntry {
    wchar_t  dev_id[256];
    uint32_t w;
    uint32_t h;
} CamDimEntry;

static CamDimEntry g_cam_dims[CAMS_MAX];
static int         g_cam_dim_cnt = 0;

void cam_cache_set_dims(const wchar_t* dev_id, uint32_t w, uint32_t h) {
    if (!dev_id || !dev_id[0] || w < 16u || h < 16u) return;
    if (g_scr_inited) EnterCriticalSection(&g_pv.lock);
    for (int i = 0; i < g_cam_dim_cnt; i++) {
        if (_wcsicmp(g_cam_dims[i].dev_id, dev_id) == 0) {
            g_cam_dims[i].w = w; g_cam_dims[i].h = h;
            if (g_scr_inited) LeaveCriticalSection(&g_pv.lock);
            return;
        }
    }
    if (g_cam_dim_cnt < CAMS_MAX) {
        wcsncpy(g_cam_dims[g_cam_dim_cnt].dev_id, dev_id, 255);
        g_cam_dims[g_cam_dim_cnt].dev_id[255] = L'\0';
        g_cam_dims[g_cam_dim_cnt].w = w;
        g_cam_dims[g_cam_dim_cnt].h = h;
        g_cam_dim_cnt++;
    }
    if (g_scr_inited) LeaveCriticalSection(&g_pv.lock);
}

/* Sources with a worker of their own, whose size is the one of what arrives */
bool comes_in(const wchar_t* id) { return wcsncmp(id, L"CAM:", 4) == 0 || wcsncmp(id, L"NET:", 4) == 0 || wcsncmp(id, L"MED:", 4) == 0; }

bool cam_cache_get_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h) {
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

static CamUseEntry      g_cam_use[CAMS_MAX];
static int              g_cam_use_cnt = 0;
CRITICAL_SECTION g_cam_use_lock;
static LONG             g_cam_use_lock_state = 0; /* 0 = uninit, 1 = initializing, 2 = ready */

void cam_use_lock(void) {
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

CamUseEntry* cam_use_find(const wchar_t* dev_id, bool create) {
    for (int i = 0; i < g_cam_use_cnt; i++) {
        if (_wcsicmp(g_cam_use[i].dev_id, dev_id) == 0) return &g_cam_use[i];
    }
    if (!create || g_cam_use_cnt >= CAMS_MAX) return NULL;
    CamUseEntry* e = &g_cam_use[g_cam_use_cnt++];
    memset(e, 0, sizeof(*e));
    wcsncpy(e->dev_id, dev_id, 255);
    e->dev_id[255] = L'\0';
    return e;
}

void cam_use_mark_open(const wchar_t* dev_id, bool open) {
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

/* What is captured for a Screen node. One of another computer of a shared workspace: what it sends ("NET:person:stream",
   "NET:" when it is not there) */
const wchar_t* source_id(const RataNode* nd, wchar_t buf[256]) {
    if (wcsncmp(nd->dev_id, L"IMG:", 4) == 0 && !rata_share_mine(nd->owner)) {      /* a copy of it, transparency and all */
        wchar_t f[260];
        swprintf(buf, 256, L"IMG:%.250ls", rata_files_here(nd->dev_id + 4, nd->owner, f));
        return buf;
    }
    if (rata_share_mine(nd->owner) || wcsncmp(nd->dev_id, L"COL:", 4) == 0 || wcsncmp(nd->dev_id, L"TXT:", 4) == 0) return nd->dev_id;
    const RataShare* sh = rata_share_now();
    const int who = sh ? rata_share_owner(sh, nd->owner) : -1, at = rata_share_node_at(sh, nd);
    if (who < 0 || at < 0) wcscpy(buf, L"NET:");
    else swprintf(buf, 32, L"NET:%x:%x", (unsigned)who, (unsigned)RATA_REMOTE_ID(at, 0, true));
    return buf;
}

static void get_source_native_size(const RataNode* nd, uint32_t* out_w, uint32_t* out_h) {
    wchar_t net[256];
    const wchar_t* dev_id = source_id(nd, net);
    uint32_t sw = 1920u, sh = 1080u;
    if (rata_screen_is_drawn(dev_id)) {
        drawn_size(dev_id, nd->fx.val, out_w, out_h);
        return;
    }
    if (wcsncmp(dev_id, L"NET:", 4) == 0) cam_cache_get_dims(dev_id, &sw, &sh);
    if (rata_is_media(dev_id)) {
        RataMediaInfo mi;
        if (rata_media_peek(dev_id + 4, &mi) && mi.video) { sw = mi.w; sh = mi.h; }
        cam_cache_get_dims(dev_id, &sw, &sh);
    }
    if (dev_id && wcsncmp(dev_id, L"CAM:", 4) == 0) {
        sw = 1280u; sh = 720u;
        cam_cache_get_dims(dev_id, &sw, &sh);
    } else if (dev_id && wcsncmp(dev_id, L"WIN:", 4) == 0) {
        HWND hw = window_target(dev_id);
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

void rata_screen_source_size(const RataNode* nd, uint32_t* out_w, uint32_t* out_h) {
    uint32_t w = 1920u, h = 1080u;
    get_source_native_size(nd, &w, &h);
    const double s = w > 3840u || h > 3840u ? 3840.0 / (double)(w > h ? w : h) : 1.0;
    *out_w = make_even_u32((uint32_t)lround((double)w * s), 64u, 3840u);
    *out_h = make_even_u32((uint32_t)lround((double)h * s), 64u, 3840u);
}

/* The size the settings of a node give for a source of sw x sh; native: it can have the size of the source */
void frame_dims(const RataNode* nd, uint32_t sw, uint32_t sh, bool native, bool any, uint32_t* out_w, uint32_t* out_h) {
    uint32_t an = sw, ad = sh;
    if (nd) get_aspect_pair(nd->scr_aspect, sw, sh, &an, &ad);

    uint32_t ow = sw, oh = sh;
    RataScreenResPreset res = nd ? nd->scr_res : RATA_SCR_RES_1080P;
    if (nd && !native && res == RATA_SCR_RES_NATIVE) {
        res = RATA_SCR_RES_1080P;
    }

    if (res == RATA_SCR_RES_CUSTOM && nd && nd->scr_w >= (any ? 16u : 160u) && nd->scr_h >= (any ? 16u : 120u)) {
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
    ow = make_even_u32(ow, any ? 16u : 160u, 3840u);
    oh = make_even_u32(oh, any ? 16u : 120u, 3840u);

    if (out_w) *out_w = ow;
    if (out_h) *out_h = oh;
}

void rata_screen_resolve_dims(const RataNode* nd, uint32_t* out_w, uint32_t* out_h) {
    uint32_t   sw = 1920u, sh = 1080u;
    const bool scr = nd && nd->kind == RATA_NODE_SCREEN;
    if (scr) {
        get_source_native_size(nd, &sw, &sh);
        if (orient_quarters(nd->scr_rotate, NULL) & 1) { uint32_t s = sw; sw = sh; sh = s; }
    }
    frame_dims(nd, sw, sh, scr, scr && rata_screen_is_drawn(nd->dev_id), out_w, out_h);      /* a line of text is as low as it is */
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
    if (screen_nd) get_source_native_size(screen_nd, &sw, &sh);
    float cw = (screen_nd && screen_nd->scr_crop_w >= 0.05f && screen_nd->scr_crop_w <= 1.0f) ? screen_nd->scr_crop_w : 1.0f;
    float ch = (screen_nd && screen_nd->scr_crop_h >= 0.05f && screen_nd->scr_crop_h <= 1.0f) ? screen_nd->scr_crop_h : 1.0f;
    float num = (float)(sw ? sw : 1920u) * cw;
    float den = (float)(sh ? sh : 1080u) * ch;
    float ar = (den > 1.0f) ? (num / den) : (16.0f / 9.0f);
    if (screen_nd && (orient_quarters(screen_nd->scr_rotate, NULL) & 1) && ar > 0.01f) ar = 1.0f / ar;
    return ar;
}

/* A job has room for many views and processors and uses few: only what is in use is cleared, copied
   and compared */
void job_clear(RataVideoJob* j) {
    memset(&j->num_layers, 0, sizeof(*j) - offsetof(RataVideoJob, num_layers));
}

void job_copy(RataVideoJob* d, const RataVideoJob* s) {
    for (int k = 0; k < s->num_layers; k++)
        memcpy(&d->layers[k], &s->layers[k], offsetof(RataLayoutLayer, fx) + (size_t)s->layers[k].n_fx * sizeof(RataVideoFx));
    memcpy(&d->num_layers, &s->num_layers, sizeof(*d) - offsetof(RataVideoJob, num_layers));
}

bool job_same(const RataVideoJob* a, const RataVideoJob* b) {
    if (a->num_layers != b->num_layers || a->n_post != b->n_post) return false;
    for (int k = 0; k < a->num_layers; k++) {
        if (a->layers[k].n_fx != b->layers[k].n_fx ||
            memcmp(&a->layers[k], &b->layers[k], offsetof(RataLayoutLayer, fx) + (size_t)a->layers[k].n_fx * sizeof(RataVideoFx)) != 0) return false;
    }
    if (memcmp(a->post, b->post, (size_t)a->n_post * sizeof(RataVideoFx)) != 0) return false;
    return memcmp(&a->post_x, &b->post_x, sizeof(*a) - offsetof(RataVideoJob, post_x)) == 0;
}

void fill_layer_source_props(RataLayoutLayer* l, const RataNode* src) {
    wchar_t net[256];
    const wchar_t* id = source_id(src, net);
    wcsncpy(l->dev_id, id, 255);
    l->dev_id[255] = L'\0';
    l->cursor = src->scr_cursor && id != net;
    l->crop_w = (src->scr_crop_w >= 0.05f && src->scr_crop_w <= 1.0f) ? src->scr_crop_w : 1.0f;
    l->crop_h = (src->scr_crop_h >= 0.05f && src->scr_crop_h <= 1.0f) ? src->scr_crop_h : 1.0f;
    l->crop_x = (src->scr_crop_x >= 0.0f && src->scr_crop_x <= 1.0f - l->crop_w) ? src->scr_crop_x : (1.0f - l->crop_w);
    l->crop_y = (src->scr_crop_y >= 0.0f && src->scr_crop_y <= 1.0f - l->crop_h) ? src->scr_crop_y : (1.0f - l->crop_h);
    if (l->crop_x < 0.0f) l->crop_x = 0.0f;
    if (l->crop_y < 0.0f) l->crop_y = 0.0f;
    l->orient_q = (uint8_t)orient_quarters(src->scr_rotate, &l->level);
    l->flip_h   = src->scr_flip_h;
    l->flip_v   = src->scr_flip_v;
    memset(l->src_v, 0, sizeof(l->src_v));
    const RataFxDef* def = rata_fx_def_source(src->dev_id);
    for (int i = 0; id != net && def && i < def->n_params && i < RATA_SRC_V; i++) l->src_v[i] = src->fx.val[i];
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
        if (!rata_vfx_prepare(&out[n], p)) continue;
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
    for (int w = 0; w < rata_top.wires; w++) {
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
            memset(l, 0, offsetof(RataLayoutLayer, fx));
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
            l->filter = wr->vid_filter < RATA_SCALER_COUNT ? wr->vid_filter : 0u;
            l->blend  = wr->vid_blend < RATA_BLEND_COUNT ? wr->vid_blend : 0u;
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
    job_clear(job);
    job->post_w = job->post_h = 1.0f;
    job->skip_covered = st && (st->cfg.perf & RATA_PERF_COVERED) != 0u;
    if (!st || node_idx < 0 || node_idx >= RATA_MAX_NODES || !st->nodes[node_idx].used) return false;

    int src = node_idx;
    if (rata_node_is_venc(st->nodes[node_idx].kind)) src = rata_graph_video_input(st, node_idx);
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
        memset(l, 0, offsetof(RataLayoutLayer, fx));
        fill_layer_source_props(l, rn);
        l->aspect = RATA_ASP_FREE;
        l->fit    = RATA_SCR_FIT; /* Canvas already has the source aspect; Fit absorbs any estimate error */
        l->x = 0.0f; l->y = 0.0f; l->w = 1.0f; l->h = 1.0f;
        l->black  = rn->muted;
        if (rata_node_is_venc(st->nodes[node_idx].kind) && st->nodes[node_idx].scr_filter < RATA_SCALER_COUNT) {
            l->filter = st->nodes[node_idx].scr_filter;
        }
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
            l->blend  = RATA_BLEND_NORMAL;
        }
        job->solo_sig = solo_in ? (uint32_t)solo + 1u : 0u;
        if (rn->lay_trans_variant) {   /* a Variant change also starts the transition */
            for (int v = 0; v < rata_top.variants; v++) {
                if (st->variants[v].used) job->solo_sig = job->solo_sig * 31u + (uint32_t)st->variants[v].active + 7u;
            }
        }
        job->fade_ms  = (float)rn->lay_fade_ms;
        job->trans    = rn->lay_trans < RATA_TRANS_COUNT ? rn->lay_trans : (uint8_t)RATA_TRANS_FADE;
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
void dib_free(DibSurf* d) {
    if (d->dc) {
        if (d->old) SelectObject(d->dc, d->old);
        DeleteDC(d->dc);
    }
    if (d->bmp) DeleteObject(d->bmp);
    memset(d, 0, sizeof(*d));
}

bool dib_ensure(DibSurf* d, int w, int h) {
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
    c->rot    = DXGI_MODE_ROTATION_IDENTITY;
}

AsyncSrc* async_src_create(void) {
    AsyncSrc* a = (AsyncSrc*)calloc(1, sizeof(AsyncSrc));
    if (!a) return NULL;
    a->refs = 1;
    InitializeCriticalSection(&a->lock);
    return a;
}

void async_src_release(AsyncSrc* a) {
    if (!a || InterlockedDecrement(&a->refs) != 0) return;
    DeleteCriticalSection(&a->lock);
    dib_free(&a->ready);
    raw_free(&a->raw);
    if (a->wake) CloseHandle(a->wake);
    free(a);
}

/* Start `proc` on a new reference to `a`; returns the thread handle or NULL. */
HANDLE async_src_spawn(AsyncSrc* a, LPTHREAD_START_ROUTINE proc) {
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
    async_src_stop(c, &c->win, &c->win_thread, c->win_drawn ? 0 : 2000);   /* a large image may still be decoding: not waited for */
    c->win_drawn = false;
}

/* ---- Cameras --------------------------------------------------------------------------------
 * A camera opens once, whoever shows it: the preview, several views, several encoders. When the
 * last one leaves it stays open a little longer, so switching views does not reopen it. */
#define CAM_LINGER_MS 2500u
#define CAM_HUB       64

static struct { AsyncSrc* a; HANDLE th; } g_hub[CAM_HUB];   /* under cam_use_lock */
static DWORD WINAPI net_worker_proc(LPVOID param);
static DWORD WINAPI med_worker_proc(LPVOID param);

AsyncSrc* cam_attach(const wchar_t* dev_id, bool* fresh) {
    AsyncSrc* a = NULL;
    HANDLE prev = NULL;
    int slot = -1;
    *fresh = false;
    cam_use_lock();
    for (int i = 0; i < CAM_HUB; i++) {
        if (g_hub[i].a && _wcsicmp(g_hub[i].a->dev_id, dev_id) == 0) {
            if (!InterlockedCompareExchange(&g_hub[i].a->stop, 0, 0)) {
                a = g_hub[i].a;
                a->users++;
                InterlockedIncrement(&a->refs);
                LeaveCriticalSection(&g_cam_use_lock);
                return a;
            }
            prev = g_hub[i].th;            /* on its way out: the new worker waits for it */
            async_src_release(g_hub[i].a);
            g_hub[i].a  = NULL;
            g_hub[i].th = NULL;
        } else if (g_hub[i].a && WaitForSingleObject(g_hub[i].th, 0) == WAIT_OBJECT_0) {
            CloseHandle(g_hub[i].th);
            async_src_release(g_hub[i].a);
            g_hub[i].a  = NULL;
            g_hub[i].th = NULL;
        }
        if (!g_hub[i].a && slot < 0) slot = i;
    }
    if (slot >= 0) a = async_src_create();
    if (a) {
        wcsncpy(a->dev_id, dev_id, 255);
        a->users = 1;
        a->prev  = prev;
        HANDLE th = async_src_spawn(a, wcsncmp(dev_id, L"NET:", 4) == 0 ? net_worker_proc : rata_is_media(dev_id) ? med_worker_proc : cam_worker_proc);
        if (th) {
            InterlockedIncrement(&a->refs);          /* the list holds one, the caller the other */
            g_hub[slot].a  = a;
            g_hub[slot].th = th;
            *fresh = true;
            prev = NULL;
        } else {
            async_src_release(a);
            a = NULL;
        }
    }
    LeaveCriticalSection(&g_cam_use_lock);
    if (prev) CloseHandle(prev);
    return a;
}

static void cam_detach(AsyncSrc* a) {
    cam_use_lock();
    if (--a->users == 0) InterlockedExchange(&a->idle_ms, (LONG)GetTickCount());
    LeaveCriticalSection(&g_cam_use_lock);
    async_src_release(a);
}

/* The worker asks whether it is done: told to stop, or nobody shows the camera any more */
bool cam_over(AsyncSrc* a) {
    if (InterlockedCompareExchange(&a->stop, 0, 0)) return true;
    if (InterlockedCompareExchange(&a->users, 0, 0) > 0) return false;
    cam_use_lock();
    bool over = a->users == 0 && (DWORD)(GetTickCount() - (DWORD)a->idle_ms) > CAM_LINGER_MS;
    if (over) InterlockedExchange(&a->stop, 1);
    LeaveCriticalSection(&g_cam_use_lock);
    return over;
}

static void cam_shutdown_all(void) {
    cam_use_lock();
    for (int i = 0; i < CAM_HUB; i++) if (g_hub[i].a) InterlockedExchange(&g_hub[i].a->stop, 1);
    LeaveCriticalSection(&g_cam_use_lock);
    ULONGLONG until = GetTickCount64() + 2500u;
    for (int i = 0; i < CAM_HUB; i++) {
        cam_use_lock();
        AsyncSrc* a = g_hub[i].a;
        HANDLE   th = g_hub[i].th;
        g_hub[i].a  = NULL;
        g_hub[i].th = NULL;
        LeaveCriticalSection(&g_cam_use_lock);
        if (!a) continue;
        ULONGLONG now = GetTickCount64();
        WaitForSingleObject(th, now < until ? (DWORD)(until - now) : 0u);
        CloseHandle(th);
        async_src_release(a);              /* a worker stuck in a driver keeps its own reference */
    }
}

void stop_cam_async(RataScreenCap* c) {
    AsyncSrc* a = c->cam;
    if (!a) return;
    c->frames_async += InterlockedCompareExchange(&a->frames, 0, 0);
    LONG64 q = InterlockedCompareExchange64(&a->last_qpc, 0, 0);
    if (q > c->last_frame_qpc) c->last_frame_qpc = q;
    if (c->copied_src == a) c->copied_src = NULL;
    c->cam = NULL;
    cam_detach(a);
}

static void stop_wgc(RataScreenCap* c) {
    if (c->wgc[0] && !c->wgc_mon) c->frames_wgc += (LONG)rata_wgc_count(c->wgc[0]);
    for (int i = 0; i < 2; i++) {
        rata_wgc_close(c->wgc[i]);
        c->wgc[i] = NULL;
    }
    c->wgc_seq = 0;
    c->tex     = NULL;
}

void cap_free(RataScreenCap* c) {
    stop_wgc(c);
    stop_win_async(c);
    stop_cam_async(c);
    dib_free(&c->dib);
    raw_free(&c->raw);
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
                            DXGI_OUTDUPL_DESC dd;
                            memset(&dd, 0, sizeof(dd));
                            IDXGIOutputDuplication_GetDesc(dup, &dd);
                            c->rot = dd.Rotation;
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
    if (!ok) {
        c->dxgi_disabled = true;
        c->dxgi_retry_cd = 60;
    }
    IDXGIFactory1_Release(fac);
    return ok;
}

/* Did the picture that landed in the last monitor grab of `c` change inside `clip` (monitor-relative)? */
static bool cap_changed_in(const RataScreenCap* c, RECT r) {
    if (c->img_new <= 0) return false;
    if (c->tiles_all) return true;
    int x0 = (int)r.left / CAP_TILE_PX, y0 = (int)r.top / CAP_TILE_PX;
    int x1 = ((int)r.right - 1) / CAP_TILE_PX, y1 = ((int)r.bottom - 1) / CAP_TILE_PX;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= CAP_TILES) x1 = CAP_TILES - 1;
    if (y1 >= CAP_TILES) y1 = CAP_TILES - 1;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) if (c->tiles[y * CAP_TILES + x]) return true;
    return false;
}

/* Marks the tiles an area touches */
static void tiles_mark(uint8_t* tiles, RECT r) {
    for (int y = r.top < 0 ? 0 : (int)r.top / CAP_TILE_PX; y < CAP_TILES && y * CAP_TILE_PX < r.bottom; y++)
        for (int x = r.left < 0 ? 0 : (int)r.left / CAP_TILE_PX; x < CAP_TILES && x * CAP_TILE_PX < r.right; x++) tiles[y * CAP_TILES + x] = 1;
}

/* Count new frames for view `c` if monitor grab `src` (may be c itself) changed the pixels the
 * view shows. */
static void cap_count_view_region(RataScreenCap* c, const RataScreenCap* src, RECT rel) {
    if (cap_changed_in(src, rel)) cap_note_frames_sync(c, src->img_new, src->img_qpc);
}

/* Puts a finished desktop row into dst and marks the tiles it changes; true when it differs */
static bool land_row(const uint8_t* s, uint8_t* d, int w, uint8_t* tiles) {
    size_t n = (size_t)w * 4u;
    if (memcmp(s, d, n) == 0) return false;
    if (tiles) {
        for (size_t x = 0, k = 0; x < n; x += CAP_TILE_PX * 4u, k++) {
            size_t m = n - x < CAP_TILE_PX * 4u ? n - x : CAP_TILE_PX * 4u;
            if (!tiles[k] && memcmp(s + x, d + x, m) != 0) tiles[k] = 1;
        }
    }
    memcpy(d, s, n);
    return true;
}

/* Desktop rows y0 .. y0 + n of a turned monitor from its surface (pw x ph texels, pitch bytes per
 * row), into out (w pixels per row). The surface holds the picture as the panel scans it. */
static void turned_rows(const uint8_t* s, size_t pitch, int pw, int ph, DXGI_MODE_ROTATION rot, int w, int y0, int n, uint32_t* out) {
    for (int x = 0; x < w; x++) {
        for (int i = 0; i < n; i++) {
            int y = y0 + i, tx, ty;
            switch (rot) {
            case DXGI_MODE_ROTATION_ROTATE90:  tx = y;          ty = ph - 1 - x; break;
            case DXGI_MODE_ROTATION_ROTATE180: tx = pw - 1 - x; ty = ph - 1 - y; break;
            default:                           tx = pw - 1 - y; ty = x;          break;
            }
            out[(size_t)i * (size_t)w + (size_t)x] = ((const uint32_t*)(const void*)(s + (size_t)ty * pitch))[tx];
        }
    }
}

/* Copies staging texture k (a finished desktop copy) into c->dib, turned the way the desktop
 * lies, and notes which tiles changed. False when the GPU failed. */
static bool stag_map_into_dib(RataScreenCap* c, int k) {
    c->stag_pending[k] = false;
    int pw = (int)c->stag_w, ph = (int)c->stag_h;
    bool swap = c->rot == DXGI_MODE_ROTATION_ROTATE90 || c->rot == DXGI_MODE_ROTATION_ROTATE270;
    bool turned = swap || c->rot == DXGI_MODE_ROTATION_ROTATE180;
    int w = swap ? ph : pw, h = swap ? pw : ph;
    if (!c->staging_tex[k] || pw < 64 || ph < 48) return false;
    bool fresh = !c->dib_mon || !c->dib.px || c->dib.w != w || c->dib.h != h;
    if (!dib_ensure(&c->dib, w, h)) return false;
    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ID3D11DeviceContext_Map(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[k], 0, D3D11_MAP_READ, 0, &map))) return false;
    bool use_tiles = w <= CAP_TILES * CAP_TILE_PX && h <= CAP_TILES * CAP_TILE_PX;
    bool changed = fresh;
    size_t rb = (size_t)w * 4u;
    uint32_t* band = turned ? (uint32_t*)malloc(rb * 16u) : NULL;
    if (!turned || band) {
        for (int y = 0; y < h; y += 16) {
            int n = h - y < 16 ? h - y : 16;
            if (turned) turned_rows((const uint8_t*)map.pData, map.RowPitch, pw, ph, c->rot, w, y, n, band);
            for (int i = 0; i < n; i++) {
                const uint8_t* s = turned ? (const uint8_t*)band + (size_t)i * rb : (const uint8_t*)map.pData + (size_t)(y + i) * map.RowPitch;
                uint8_t* tl = use_tiles && !fresh ? c->tiles + (size_t)(y / CAP_TILE_PX) * CAP_TILES : NULL;
                if (land_row(s, c->dib.px + (size_t)(y + i) * rb, w, tl)) changed = true;
            }
        }
    }
    free(band);
    ID3D11DeviceContext_Unmap(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[k], 0);
    if (fresh || !use_tiles) c->tiles_all = true;
    if (changed) {
        c->content  = new_content();
        c->img_new += c->stag_new[k];
        c->img_qpc  = c->stag_qpc[k];
    }
    c->stag_new[k]     = 0;
    c->dib_mon         = true;
    c->have_last_frame = true;
    return true;
}

static bool acquire_monitor_dxgi_into_dib(RataScreenCap* c, const wchar_t* dev_name, RECT rc) {
    int mw = (int)(rc.right - rc.left);
    int mh = (int)(rc.bottom - rc.top);
    c->img_new    = 0;
    c->tiles_all  = false;
    memset(c->tiles, 0, sizeof(c->tiles));
    c->copied_src = NULL; /* c->dib may be overwritten below: no longer a worker's frame */
    if (mw < 64 || mh < 48) return false;
    if (!c->dib_mon) c->have_last_frame = false;

    bool got_px = false;
    if (ensure_cap_dxgi(c, dev_name)) {
        bool lost = false;
        /* 1) Land the copy queued on the previous grab: the GPU has had a whole tick to
         *    finish it, so this Map does not stall. */
        for (int i = 0; i < 2 && !lost; i++) {
            int k = c->stag_cur ^ 1 ^ i; /* older first */
            if (c->stag_pending[k] && !stag_map_into_dib(c, k)) lost = true;
        }

        IDXGIResource* res = NULL;
        DXGI_OUTDUPL_FRAME_INFO fi;
        memset(&fi, 0, sizeof(fi));
        HRESULT hr = lost ? E_FAIL : IDXGIOutputDuplication_AcquireNextFrame(c->dxgi_dup, 0, &fi, &res);
        LONG64 prev_acq_qpc = c->last_acq_qpc;
        c->last_acq_qpc = qpc_now();
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            got_px = c->have_last_frame && c->dib.px;
        } else if (SUCCEEDED(hr) && res) {
            bool has_new_img = (fi.AccumulatedFrames > 0u || fi.LastPresentTime.QuadPart != 0 || !c->have_last_frame);
            if (!has_new_img && c->dib.px) {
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
                            c->stag_new[i]     = 0;
                            if (FAILED(ID3D11Device_CreateTexture2D(c->d3d_dev, &sd, NULL, &c->staging_tex[i]))) ok = false;
                        }
                        c->stag_w = ok ? td.Width : 0;
                        c->stag_h = ok ? td.Height : 0;
                        c->have_last_frame = false;   /* the size changed: show no older picture */
                        if (!ok) lost = true;
                    }
                    int pw = (int)c->stag_w, ph = (int)c->stag_h;
                    int cur = c->stag_cur;
                    if (c->staging_tex[cur] && pw >= 64 && ph >= 48) {
                        ID3D11DeviceContext_CopyResource(c->d3d_ctx, (ID3D11Resource*)c->staging_tex[cur], (ID3D11Resource*)tex);
                        c->stag_pending[cur] = true;
                        c->stag_cur = cur ^ 1;
                        /* LastPresentTime is zero when only the pointer moved. */
                        LONG n = 0;
                        if (fi.LastPresentTime.QuadPart != 0 || prev_acq_qpc == 0) {
                            /* AccumulatedFrames counts updates anywhere on the desktop, so
                             * it is only trusted up to what the time since our previous
                             * grab allows (~60 Hz): a view polled every frame counts 1. */
                            n = 1;
                            if (prev_acq_qpc > 0 && fi.AccumulatedFrames > 1u) {
                                LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
                                double dt_ms = (double)(c->last_acq_qpc - prev_acq_qpc) * 1000.0 / (double)fq.QuadPart;
                                LONG lim = (LONG)ceil(dt_ms / 16.7 - 0.25);
                                if (lim < 1) lim = 1;
                                n = ((LONG)fi.AccumulatedFrames < lim) ? (LONG)fi.AccumulatedFrames : lim;
                            }
                        }
                        c->stag_qpc[cur] = fi.LastPresentTime.QuadPart ? fi.LastPresentTime.QuadPart : c->last_acq_qpc;
                        c->stag_new[cur] = n > 0 ? n : 1;   /* counted when its pixels land, if they differ */
                        /* Very first frame: nothing older to show, so wait for this one. */
                        if (!c->have_last_frame && !stag_map_into_dib(c, cur)) lost = true;
                        got_px = c->have_last_frame && !lost;
                    }
                    ID3D11Texture2D_Release(tex);
                }
            }
            IDXGIResource_Release(res);
            if (FAILED(IDXGIOutputDuplication_ReleaseFrame(c->dxgi_dup))) lost = true;
        } else {
            lost = true;   /* access lost, mode change, device removed: start again on the next grab */
        }
        if (lost) release_cap_dxgi(c);
    }

    if (!got_px) {
        c->dib_mon = false;
        if (!dib_ensure(&c->dib, mw, mh)) return false;
        HDC sdc = GetDC(NULL);
        BOOL ok = BitBlt(c->dib.dc, 0, 0, mw, mh, sdc, rc.left, rc.top, SRCCOPY);
        ReleaseDC(NULL, sdc);
        GdiFlush();
        if (!ok) { c->have_last_frame = false; return false; }   /* locked desktop, for one */
        uint32_t h = dib_sparse_hash(&c->dib);
        if (h != c->sync_hash || !c->have_last_frame) {
            c->sync_hash = h;
            c->img_new   = 1;
            c->img_qpc   = qpc_now();
            c->tiles_all = true;
        }
        c->content         = new_content();
        c->dib_mon         = true;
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
        if (!hw || !IsWindow(hw) || IsIconic(hw) || !IsWindowVisible(hw)) continue;

        int cx = 0, cy = 0, cw = 0, ch = 0, ox = 0, oy = 0;
        LONG64 at = qpc_now();
        capture_window_printwindow(hw, &local, &cx, &cy, &cw, &ch, &ox, &oy);
        if (cw >= 16 && ch >= 16 && local.px) {
            /* Only this thread writes a->ready, so comparing with it needs no lock */
            if (delivered && a->ready.w == local.w && a->ready.h == local.h &&
                a->cx == cx && a->cy == cy && a->cw == cw && a->ch == ch && a->ox == ox && a->oy == oy &&
                memcmp(a->ready.px, local.px, (size_t)local.w * (size_t)local.h * 4u) == 0) continue;
            EnterCriticalSection(&a->lock);
            if (dib_ensure(&a->ready, local.w, local.h)) {
                memcpy(a->ready.px, local.px, (size_t)local.w * (size_t)local.h * 4u);
                a->cx = cx; a->cy = cy; a->cw = cw; a->ch = ch; a->ox = ox; a->oy = oy;
                a->ready_valid = true;
                delivered = true;
            }
            LeaveCriticalSection(&a->lock);
            async_note_frame(a, at);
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

static void net_pic(void* user, const RataH264Pic* p) {
    NetPic* n = (NetPic*)user;
    AsyncSrc* a = n->a;
    if (!dib_ensure(&n->local, p->w, p->h)) return;
    const YuvK k = cam_yuv_k((UINT32)p->h, 1u, 2u);
    cam_nv12_planes(&k, p->y, p->uv, p->stride, n->local.px, p->w, p->h);
    cam_cache_set_dims(a->dev_id, (uint32_t)p->w, (uint32_t)p->h);
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    const LONG64 now = qpc_now();
    LONG64 taken = (p->t / 10000000) * f.QuadPart + (p->t % 10000000) * f.QuadPart / 10000000;
    if (taken > now || now - taken > f.QuadPart) taken = now;
    EnterCriticalSection(&a->lock);
    DibSurf t = a->ready;
    a->ready       = n->local;
    n->local       = t;
    a->ready_valid = true;
    LeaveCriticalSection(&a->lock);
    async_note_frame(a, taken);
    const LONG lag = (LONG)((qpc_now() - taken) * 1000000 / f.QuadPart), cnt = a->lag_n;
    InterlockedExchange(&a->lag_us, a->lag_us + (lag - a->lag_us) / (cnt < 60 ? cnt + 1 : 60));
    if (cnt < 1000) InterlockedIncrement(&a->lag_n);
}

static DWORD WINAPI net_worker_proc(LPVOID param) {
    AsyncSrc* a = (AsyncSrc*)param;
    if (a->prev) {
        WaitForSingleObject(a->prev, 4000);
        CloseHandle(a->prev);
        a->prev = NULL;
    }
    const HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED), mf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    unsigned who = 0u, id = 0u;
    NetPic np;
    RataRemoteVid* v = NULL;
    RataH264*      d = NULL;
    uint32_t       w = 0u, h = 0u;
    memset(&np, 0, sizeof(np));
    np.a = a;
    const bool ok = swscanf(a->dev_id, L"NET:%x:%x", &who, &id) == 2 && SUCCEEDED(mf);
    while (ok && !cam_over(a)) {
        if (!v) v = rata_remote_video_open((int)who, id);
        if (!v) { Sleep(100); continue; }
        RataRemotePic p;
        if (!rata_remote_video_next(v, &p, 100)) continue;
        if (!d || p.w != w || p.h != h) {
            rata_h264_close(d);
            d = p.key ? rata_h264_open(p.w, p.h) : NULL;
            w = p.w; h = p.h;
        }
        if (!d || !rata_h264_decode(d, p.data, p.size, p.t, net_pic, &np)) {
            rata_h264_close(d);
            d = NULL;
            rata_remote_video_restart(v);
        }
        free(p.data);
    }
    rata_h264_close(d);
    rata_remote_video_close(v);
    dib_free(&np.local);
    if (SUCCEEDED(mf)) MFShutdown();
    if (SUCCEEDED(co)) CoUninitialize();
    InterlockedExchange(&a->stop, 1);
    async_src_release(a);
    return 0;
}

/* ---- A video file: its pictures, each at its time ---- */
static void med_p010(const RataMediaPic* p, uint8_t* y8, int stride) {       /* to 8 bits, rounded */
    for (int part = 0; part < 2; part++) {
        const uint8_t* s = part ? p->uv : p->y;
        uint8_t*       d = y8 + (part ? (size_t)stride * (size_t)p->h : 0u);
        const int rows = part ? (p->h + 1) / 2 : p->h, n = part ? (p->w + 1) / 2 * 2 : p->w;
        for (int y = 0; y < rows; y++) {
            const uint16_t* a = (const uint16_t*)(const void*)(s + (size_t)y * (size_t)p->stride);
            uint8_t*        b = d + (size_t)y * (size_t)stride;
            for (int x = 0; x < n; x++) { int v = (a[x] + 128) >> 8; b[x] = (uint8_t)(v > 255 ? 255 : v); }
        }
    }
}

/* The picture as BGRA. quick: only to look at, the worker has others to bring in time */
static bool med_bgra(const RawPic* r, DibSurf* d, RataHdrTab* tab, RawPic* y8, bool quick) {
    const uint16_t* y = (const uint16_t*)(const void*)r->px;
    if (r->trans) {
        const int small = quick ? (r->w + 1919) / 1920 : r->w > 1920 ? 1 : 0;
        if (!rata_hdr_tab(tab, r->trans == 2u ? RATA_HDR_MAP_HLG : RATA_HDR_MAP_PQ) ||
            !dib_ensure(d, small ? r->w / (2 * small) : r->w, small ? r->h / (2 * small) : r->h)) return false;
        rata_hdr_p010_bgra(tab, y, r->w, r->h, r->range == 1u, small, d->px);
        return true;
    }
    if (!raw_ensure(y8, (size_t)r->w * (size_t)(r->h + (r->h + 1) / 2)) || !dib_ensure(d, r->w, r->h)) return false;
    RataMediaPic p;
    memset(&p, 0, sizeof(p));
    p.y = r->px;
    p.uv = r->px + (size_t)r->w * (size_t)r->h * 2u;
    p.stride = r->w * 2;
    p.w = r->w;
    p.h = r->h;
    med_p010(&p, y8->px, r->w);
    const YuvK k = cam_yuv_k((UINT32)r->h, r->matrix, r->range);
    cam_nv12_planes(&k, y8->px, y8->px + (size_t)r->w * (size_t)r->h, r->w, d->px, r->w, r->h);
    return true;
}

static bool asked_for(const volatile LONG* ms) {
    return *ms && (DWORD)(GetTickCount() - (DWORD)*ms) < 1000u;
}

static DWORD WINAPI med_worker_proc(LPVOID param) {
    AsyncSrc* a = (AsyncSrc*)param;
    if (a->prev) {
        WaitForSingleObject(a->prev, 4000);
        CloseHandle(a->prev);
        a->prev = NULL;
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    RataMediaVid* v = NULL;
    DibSurf    local = {0};
    RawPic     raw, y8;
    RataHdrTab tab;
    memset(&raw, 0, sizeof(raw));
    memset(&y8, 0, sizeof(y8));
    memset(&tab, 0, sizeof(tab));
    while (!cam_over(a)) {
        if (!v) v = rata_media_vid_open(a->dev_id + 4);
        if (!v) { Sleep(100); continue; }
        RataMediaPic p;
        const bool got = rata_media_vid_next(v, &p, 100);
        const LONG64 due = got ? (p.t / 10000000) * f.QuadPart + (p.t % 10000000) * f.QuadPart / 10000000 : 0;
        if (got) cam_cache_set_dims(a->dev_id, (uint32_t)p.w, (uint32_t)p.h);
        if (got && p.bits > 8u) {
            raw.w = p.w & ~1;
            raw.h = p.h;
            raw.src = RATA_GPU_SRC_P010;
            raw.trans = p.trans; raw.matrix = p.matrix; raw.range = p.range; raw.prim = p.prim;
            if (!raw_ensure(&raw, raw_size(&raw))) continue;
            uint8_t* d = raw.px;
            for (int part = 0; part < 2; part++) {
                const uint8_t* s = part ? p.uv : p.y;
                for (int y = 0; y < (part ? (p.h + 1) / 2 : p.h); y++, s += p.stride, d += (size_t)raw.w * 2u) memcpy(d, s, (size_t)raw.w * 2u);
            }
            EnterCriticalSection(&a->lock);
            RawPic t = a->raw;
            a->raw   = raw;
            raw      = t;
            LeaveCriticalSection(&a->lock);
            async_note_frame(a, due);
        }
        if (a->raw.src) {
            if (!asked_for(&a->px_ms)) {                          /* an old one is not what it shows now */
                EnterCriticalSection(&a->lock);
                a->px_seq      = 0;
                a->ready_valid = false;
                LeaveCriticalSection(&a->lock);
                continue;
            }
            if (!got && a->px_seq == a->frames) continue;
            const bool quick = asked_for(&a->raw_ms);
            if (!med_bgra(&a->raw, &local, &tab, &y8, quick)) continue;
            EnterCriticalSection(&a->lock);
            DibSurf t = a->ready;
            a->ready       = local;
            local          = t;
            a->ready_valid = true;
            a->px_seq      = a->frames;
            LeaveCriticalSection(&a->lock);
            continue;
        }
        if (!got || !dib_ensure(&local, p.w, p.h)) continue;
        const YuvK k = cam_yuv_k((UINT32)p.h, p.matrix, p.range);
        cam_nv12_planes(&k, p.y, p.uv, p.stride, local.px, p.w, p.h);
        EnterCriticalSection(&a->lock);
        DibSurf t = a->ready;
        a->ready       = local;
        local          = t;
        a->ready_valid = true;
        LeaveCriticalSection(&a->lock);
        async_note_frame(a, due);
    }
    rata_media_vid_close(v);
    dib_free(&local);
    raw_free(&raw);
    raw_free(&y8);
    rata_hdr_tab_free(&tab);
    InterlockedExchange(&a->stop, 1);
    async_src_release(a);
    return 0;
}

/* A monitor in HDR: the nits of the white of normal programs on it, 0 when it is not. For a frame of 8 bits it keeps
 * the desktop duplication: how the two turn its colours into 8 bits has not been compared */
static float monitor_hdr_white(const wchar_t* dev_name) {
    static SRWLOCK   lock = SRWLOCK_INIT;
    static struct { wchar_t name[32]; float white; } list[64];
    static int       n;
    static ULONGLONG next_ms;
    AcquireSRWLockExclusive(&lock);
    ULONGLONG now = GetTickCount64();
    if (now >= next_ms) {
        next_ms = now + 5000u;
        n = 0;
        UINT32 np = 0, nm = 0;
        DISPLAYCONFIG_PATH_INFO* pi = NULL;
        DISPLAYCONFIG_MODE_INFO* mi = NULL;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) == ERROR_SUCCESS && np > 0 && nm > 0 &&
            (pi = (DISPLAYCONFIG_PATH_INFO*)calloc(np, sizeof(*pi))) != NULL && (mi = (DISPLAYCONFIG_MODE_INFO*)calloc(nm, sizeof(*mi))) != NULL &&
            QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, pi, &nm, mi, NULL) == ERROR_SUCCESS) {
            for (UINT32 i = 0; i < np && n < 64; i++) {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME s;
                struct { DISPLAYCONFIG_DEVICE_INFO_HEADER header; UINT32 value; UINT32 encoding; UINT32 bits; } c;   /* advanced color info */
                memset(&s, 0, sizeof(s));
                memset(&c, 0, sizeof(c));
                s.header.type      = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                s.header.size      = sizeof(s);
                s.header.adapterId = pi[i].sourceInfo.adapterId;
                s.header.id        = pi[i].sourceInfo.id;
                c.header.type      = (DISPLAYCONFIG_DEVICE_INFO_TYPE)9;
                c.header.size      = sizeof(c);
                c.header.adapterId = pi[i].targetInfo.adapterId;
                c.header.id        = pi[i].targetInfo.id;
                if (DisplayConfigGetDeviceInfo(&s.header) != ERROR_SUCCESS) continue;
                list[n].white = 0.0f;
                if (DisplayConfigGetDeviceInfo(&c.header) == ERROR_SUCCESS && (c.value & 2u) != 0) {                 /* switched on */
                    struct { DISPLAYCONFIG_DEVICE_INFO_HEADER header; ULONG level; } wl;                             /* SDR white level, 1000 = 80 nits */
                    wl.header      = c.header;
                    wl.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)11;
                    wl.header.size = sizeof(wl);
                    wl.level       = 0;
                    list[n].white  = DisplayConfigGetDeviceInfo(&wl.header) == ERROR_SUCCESS && wl.level >= 1000u ? (float)wl.level * 0.08f : 200.0f;
                }
                wcsncpy(list[n].name, s.viewGdiDeviceName, 31);
                list[n++].name[31] = L'\0';
            }
        }
        free(pi);
        free(mi);
    }
    float white = 0.0f;
    for (int i = 0; i < n; i++) if (_wcsicmp(list[i].name, dev_name) == 0) white = list[i].white;
    ReleaseSRWLockExclusive(&lock);
    return white;
}

/* cursor: with the pointer in the picture or not, for those that bring it along (Windows.Graphics.Capture) */
static RataScreenCap* fmc_find(const FrameMonCache* fmc, const wchar_t* dev_name, bool cursor, RECT* out_rc) {
    if (!dev_name[0]) return NULL;
    for (int i = 0; i < fmc->count; i++) {
        const RataScreenCap* o = fmc->entries[i].owner;
        if (_wcsicmp(fmc->entries[i].dev_name, dev_name) == 0 && (o->wgc_seq ? o->wgc_key[0].cursor == cursor : o->dib.px != NULL)) {
            *out_rc = fmc->entries[i].rc;
            return fmc->entries[i].owner;
        }
    }
    return NULL;
}

static void fmc_add(FrameMonCache* fmc, const wchar_t* dev_name, RECT rc, RataScreenCap* owner) {
    if (!dev_name[0] || (!owner->dib.px && !owner->tex) || fmc->count >= RATA_MAX_LAYOUT_LAYERS) return;
    FrameMonEntry* e = &fmc->entries[fmc->count++];
    wcsncpy(e->dev_name, dev_name, 63);
    e->dev_name[63] = L'\0';
    e->rc    = rc;
    e->owner = owner;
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
 * gpu: into c->raw when it has more than 8 bits. Call with a->lock held. */
static bool async_take_frame(RataScreenCap* c, AsyncSrc* a, bool gpu) {
    const bool raw = gpu && a->raw.src;
    InterlockedExchange(gpu ? &a->raw_ms : &a->px_ms, (LONG)(GetTickCount() | 1u));
    if (!raw && (!a->ready_valid || !a->ready.px)) return false;
    LONG seq = a->raw.src && !raw && a->px_seq ? a->px_seq : a->frames;
    if (c->copied_src == a && c->copied_seq == seq && c->have_last_frame && (c->raw.src != 0) == raw &&
        (raw || (c->dib.px && c->dib.w == a->ready.w && c->dib.h == a->ready.h))) {
        return true;
    }
    if (raw) {
        const size_t n = raw_size(&a->raw);
        if (!raw_ensure(&c->raw, n)) return false;
        RawPic t = a->raw;
        t.px  = c->raw.px;
        t.cap = c->raw.cap;
        c->raw = t;
        memcpy(c->raw.px, a->raw.px, n);
        c->copied_src      = a;
        c->copied_seq      = seq;
        c->content         = new_content();
        c->dib_mon         = false;
        c->have_last_frame = true;
        return true;
    }
    c->raw.src = 0u;
    if (!dib_ensure(&c->dib, a->ready.w, a->ready.h)) return false;
    memcpy(c->dib.px, a->ready.px, (size_t)a->ready.w * (size_t)a->ready.h * 4u);
    c->copied_src      = a;
    c->copied_seq      = seq;
    c->content         = new_content();
    c->dib_mon         = false;
    c->have_last_frame = true;
    return true;
}

/* The window's place in c->dib, which holds its picture */
static bool window_view(RataScreenCap* c, int sx, int sy, int sw, int sh, int ox, int oy,
                        int* out_sx, int* out_sy, int* out_sw, int* out_sh, int* out_ox, int* out_oy) {
    int v[6] = { sx, sy, sw, sh, ox, oy };
    memcpy(c->win_rc, v, sizeof(v));
    c->win_ok = true;
    *out_sx = sx; *out_sy = sy; *out_sw = sw; *out_sh = sh; *out_ox = ox; *out_oy = oy;
    return true;
}

/* Keeps the capture of window or monitor `of` open, with its pictures on device dev (NULL = read on the CPU), and
 * brings the one for c->want. 1: there is one, 0: not yet, -1: it has to be captured another way.
 * of NULL: the window is gone or not shown: its last picture. white: of the HDR monitor it is (on), to have it as it is there; 0 for 8 bits */
static int wgc_update(RataScreenCap* c, void* of, bool mon, void* dev, bool cursor, float white) {
    ULONGLONG now = GetTickCount64();
    RataWgcPic p;
    bool fresh = false;
    if (c->wgc[0] && c->wgc_key[0].dev != dev) {           /* the compositor changed: those textures are no use to it */
        stop_wgc(c);
    }
    c->img_new = 0;
    if (of) {
        if (!rata_wgc_supported(cursor) || (c->wgc_bad == of && now - c->wgc_bad_ms < WGC_RETRY_MS)) {
            stop_wgc(c);
            return -1;
        }
        for (int i = 0; i < 2; i++) {
            if (!c->wgc[i] || c->wgc_key[i].of != of) continue;
            bool late = now - c->wgc_key[i].ms > WGC_WAIT_MS && rata_wgc_count(c->wgc[i]) == 0;
            if (!rata_wgc_failed(c->wgc[i]) && !late) continue;
            bool shown = i == 0 && c->wgc_seq != 0;          /* it worked: worth opening again */
            if (shown && c->wgc_key[1].of == of && c->wgc[1]) continue;
            stop_wgc(c);
            if (shown) break;
            c->wgc_bad    = of;
            c->wgc_bad_ms = now;
            return -1;
        }
        int last = c->wgc[1] ? 1 : 0;
        const struct WgcKey* k = &c->wgc_key[last];
        if (!c->wgc[last] || k->of != of || k->cursor != cursor || k->hdr != (white > 0.0f)) {
            int at = c->wgc[0] && c->wgc_seq ? 1 : 0;
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            rata_wgc_close(c->wgc[at]);
            c->wgc[at] = rata_wgc_open(mon ? NULL : (HWND)of, mon ? (HMONITOR)of : NULL, dev, cursor, white > 0.0f, c->step > 0 ? (uint32_t)(f.QuadPart / c->step) : 60u);
            if (!c->wgc[at]) return -1;
            struct WgcKey nk = { of, dev, cursor, white > 0.0f, now };
            c->wgc_key[at] = nk;
            c->wgc_mon     = mon;
        }
        if (c->wgc[1] && rata_wgc_take(c->wgc[1], c->want, c->step, &p)) {
            if (!mon) c->frames_wgc += (LONG)rata_wgc_count(c->wgc[0]);
            rata_wgc_close(c->wgc[0]);
            c->wgc[0]     = c->wgc[1];
            c->wgc_key[0] = c->wgc_key[1];
            c->wgc[1]     = NULL;
            c->wgc_seq    = 0;
        }
        if (c->wgc[0] && rata_wgc_take(c->wgc[0], c->want, c->step, &p) && p.seq != c->wgc_seq) fresh = true;
    }
    if (of && white > 0.0f && c->wgc_key[0].hdr) c->white = white;
    else if (!c->wgc_key[0].hdr) c->white = 0.0f;
    if (fresh) {
        if (!dev && (!dib_ensure(&c->dib, p.w, p.h) || c->dib.w != p.w || c->dib.h != p.h || !rata_wgc_read(c->wgc[0], c->dib.px))) return c->tex_w > 0 && c->wgc_seq ? 1 : 0;
        c->tex            = dev ? p.tex : NULL;
        c->tex_w          = p.w;
        c->tex_h          = p.h;
        c->content        = new_content();
        c->dib_mon        = false;
        c->copied_src     = NULL;
        c->img_new        = c->wgc_seq && p.seq > c->wgc_seq ? (LONG)(p.seq - c->wgc_seq) : 1;
        c->img_qpc        = p.qpc;
        c->tiles_all      = p.whole || c->wgc_seq == 0;
        c->wgc_seq        = p.seq;
        if (!mon) {
            c->last_frame_qpc = p.qpc;
            c->shown++;
        } else if (!c->tiles_all) {                           /* a view may show only a part of it */
            memset(c->tiles, 0, sizeof(c->tiles));
            for (int i = 0; i < p.n_dirty; i++) tiles_mark(c->tiles, p.dirty[i]);
        }
    }
    return c->wgc_seq != 0 ? 1 : 0;
}

/* Brings the source of layer l up to date. *out_owner is the cap whose dib holds the picture
 * (another layer's, when both show the same monitor), or whose tex does. */
static bool capture_layer_source(RataScreenCap* c, const RataLayoutLayer* l, FrameMonCache* fmc, void* dev,
                                 RataScreenCap** out_owner,
                                 int* out_sx, int* out_sy, int* out_sw, int* out_sh,
                                 int* out_ox, int* out_oy) {
    *out_owner = c;
    if (rata_screen_is_drawn(l->dev_id) && c->win_drawn && wcsncmp(c->cur_dev_id, l->dev_id, 4) == 0) {
        if (wcscmp(c->cur_dev_id, l->dev_id) != 0) {   /* another text or file: the old picture stays until the new one is there */
            wcscpy(c->cur_dev_id, l->dev_id);
            c->cam_set = false;
        }
    } else if (_wcsicmp(c->cur_dev_id, l->dev_id) != 0) {
        stop_wgc(c);
        stop_win_async(c);
        stop_cam_async(c);
        wcsncpy(c->cur_dev_id, l->dev_id, 255);
        c->cur_dev_id[255] = L'\0';
        c->have_last_frame = false;
        c->dxgi_disabled   = false;
        c->win_ok          = false;
        c->raw.src         = 0u;
        c->still_n         = 0;
        release_cap_dxgi(c);
    }

    if (wcscmp(l->dev_id, L"NET:") == 0) return false;       /* its computer is not here */
    if (comes_in(l->dev_id)) {
        ensure_cam_async(c, l);
        bool copied = false;
        AsyncSrc* a = c->cam;
        if (a) {
            EnterCriticalSection(&a->lock);
            copied = async_take_frame(c, a, dev != NULL);
            LeaveCriticalSection(&a->lock);
        }
        const int pw = c->raw.src && dev ? c->raw.w : c->dib.w, ph = c->raw.src && dev ? c->raw.h : c->dib.h;
        if ((copied || (c->have_last_frame && (dev || !c->raw.src))) && (c->dib.px || c->raw.src) && pw >= 16 && ph >= 16) {
            *out_sx = 0; *out_sy = 0;
            *out_sw = pw; *out_sh = ph;
            *out_ox = 0; *out_oy = 0;
            return true;
        }
        return false;
    }

    if (rata_screen_is_drawn(l->dev_id)) {
        ensure_drawn_async(c, l);
        AsyncSrc* a = c->win;
        if (!a) return false;
        EnterCriticalSection(&a->lock);
        bool ok = async_take_frame(c, a, dev != NULL);
        c->opaque = a->opaque;
        LeaveCriticalSection(&a->lock);
        if (!ok) return false;
        *out_sx = *out_sy = *out_ox = *out_oy = 0;
        *out_sw = c->raw.src ? c->raw.w : c->dib.w;
        *out_sh = c->raw.src ? c->raw.h : c->dib.h;
        return true;
    }

    if (wcsncmp(l->dev_id, L"WIN:", 4) == 0) {
        HWND hw = window_target(l->dev_id);
        bool seen = hw && !IsIconic(hw) && IsWindowVisible(hw) && !window_is_cloaked(hw);
        RECT fr;
        float white = 0.0f;
        if (seen && dev && c->hdr) {
            MONITORINFOEXW mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST), (LPMONITORINFO)&mi)) white = monitor_hdr_white(mi.szDevice);
        }
        if (wgc_update(c, seen ? (void*)hw : NULL, false, dev, l->cursor, white) > 0) {
            if (seen && SUCCEEDED(DwmGetWindowAttribute(hw, 9, &fr, sizeof(fr)))) { c->win_rc[4] = (int)fr.left; c->win_rc[5] = (int)fr.top; }
            if (c->win) stop_win_async(c);
            c->win_ok = false;
            *out_sx = *out_sy = 0;
            *out_sw = c->tex_w; *out_sh = c->tex_h;
            *out_ox = c->win_rc[4]; *out_oy = c->win_rc[5];
            return true;
        }
        if (c->wgc[0] && seen) return false;   /* its first picture is on the way */
        if (!seen) {
            /* Its last own picture, never what the desktop shows in its place */
            c->still_n = 0;
            if (!c->win_ok || !c->dib.px) return false;
            *out_sx = c->win_rc[0]; *out_sy = c->win_rc[1]; *out_sw = c->win_rc[2]; *out_sh = c->win_rc[3];
            *out_ox = c->win_rc[4]; *out_oy = c->win_rc[5];
            return true;
        }

        RECT wr = {0}, er = {0};
        if (!GetWindowRect(hw, &wr)) return false;
        if (FAILED(DwmGetWindowAttribute(hw, 9, &er, sizeof(er)))) er = wr;

        /* Fast 60fps DXGI path while the window stays visible, uncovered and in place */
        HMONITOR hm = MonitorFromWindow(hw, MONITOR_DEFAULTTONULL);
        if (hm && window_is_unoccluded(hw, &er)) {
            if (c->still_hw != hw || !EqualRect(&c->still_rc, &er)) c->still_n = 0;
            if (c->still_n == 0) c->still_ms = GetTickCount64();
            c->still_hw = hw;
            c->still_rc = er;
            if (c->still_n < 1000) c->still_n++;
        } else {
            c->still_n = 0;
        }
        if (c->still_n > WIN_STILL_GRABS && GetTickCount64() - c->still_ms >= WIN_STILL_MS) {
            MONITORINFOEXW mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            RECT clip;
            if (GetMonitorInfoW(hm, (LPMONITORINFO)&mi) && IntersectRect(&clip, &er, &mi.rcMonitor) &&
                (clip.right - clip.left) >= 16 && (clip.bottom - clip.top) >= 16) {
                RECT rel = { clip.left - mi.rcMonitor.left, clip.top - mi.rcMonitor.top,
                             clip.right - mi.rcMonitor.left, clip.bottom - mi.rcMonitor.top };
                RECT cached_rc = {0};
                RataScreenCap* owner = fmc_find(fmc, mi.szDevice, l->cursor, &cached_rc);
                if (owner && !owner->wgc_seq && rel.right <= owner->dib.w && rel.bottom <= owner->dib.h) {
                    /* Another layer already captured this monitor this frame (0 ms!) */
                    *out_owner = owner;
                    *out_sx = (int)rel.left; *out_sy = (int)rel.top;
                    *out_sw = (int)(rel.right - rel.left); *out_sh = (int)(rel.bottom - rel.top);
                    *out_ox = (int)mi.rcMonitor.left; *out_oy = (int)mi.rcMonitor.top;
                    cap_count_view_region(c, owner, rel);
                    return true;
                }
                if (ensure_cap_dxgi(c, mi.szDevice)) {
                    c->win_ok = false;   /* dib is about to hold the whole monitor */
                    if (acquire_monitor_dxgi_into_dib(c, mi.szDevice, mi.rcMonitor) && c->dxgi_dup &&
                        rel.right <= c->dib.w && rel.bottom <= c->dib.h) {
                        cap_count_view_region(c, c, rel);
                        fmc_add(fmc, mi.szDevice, mi.rcMonitor, c);
                        return window_view(c, (int)rel.left, (int)rel.top, (int)(rel.right - rel.left), (int)(rel.bottom - rel.top),
                                           (int)mi.rcMonitor.left, (int)mi.rcMonitor.top,
                                           out_sx, out_sy, out_sw, out_sh, out_ox, out_oy);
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
                c->win_ok = false;
                if (async_take_frame(c, a, false)) {
                    copied = window_view(c, a->cx, a->cy, a->cw, a->ch, a->ox, a->oy,
                                         out_sx, out_sy, out_sw, out_sh, out_ox, out_oy);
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
        c->win_ok     = false;
        c->dib_mon    = false;
        capture_window_printwindow(hw, &c->dib, &cx, &cy, &cw, &ch, &ox, &oy);
        c->content = new_content();
        if (cw < 16 || ch < 16 || !c->dib.px) return false;
        cap_note_sync_if_changed(c, &c->dib);
        c->have_last_frame = true;
        return window_view(c, cx, cy, cw, ch, ox, oy, out_sx, out_sy, out_sw, out_sh, out_ox, out_oy);
    }

    RECT rc = {0};
    wchar_t dev_name[64] = L"";
    find_target_monitor(l->dev_id, &rc, dev_name, 64);
    RECT cached_rc = {0};
    RataScreenCap* owner = fmc_find(fmc, dev_name, l->cursor, &cached_rc);
    /* Where the frame is built on the GPU a capture costs a quarter of a duplication; read back to the CPU it is slower */
    const float white = !owner && dev ? monitor_hdr_white(dev_name) : 0.0f;
    if (!owner && dev && (white > 0.0f ? c->hdr && rata_wgc_supported(l->cursor) : rata_wgc_borderless())) {
        int r = wgc_update(c, MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST), true, dev, l->cursor, white);
        if (r == 0) return false;        /* its first picture is on the way */
        if (r > 0) {
            if (c->dxgi_dup) release_cap_dxgi(c);
            fmc_add(fmc, dev_name, rc, c);
            owner = c;
            cached_rc = rc;
        }
    } else if (c->wgc[0]) {
        stop_wgc(c);
    }
    if (owner) {
        *out_owner = owner;
        *out_sx = 0; *out_sy = 0;
        *out_sw = owner->wgc_seq ? owner->tex_w : owner->dib.w;
        *out_sh = owner->wgc_seq ? owner->tex_h : owner->dib.h;
        *out_ox = (int)cached_rc.left;
        *out_oy = (int)cached_rc.top;
        cap_count_view_region(c, owner, layer_focus_rect(l, *out_sw, *out_sh));
        return true;
    }
    if (!acquire_monitor_dxgi_into_dib(c, dev_name, rc) || c->dib.w < 2 || c->dib.h < 2) return false;
    cap_count_view_region(c, c, layer_focus_rect(l, c->dib.w, c->dib.h));
    fmc_add(fmc, dev_name, rc, c);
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

#define BLIT_BLK 64
/* Bilinear mix of BLIT_BLK pixels: across first, then down (8-bit fractions, truncating) */
static void blit_mix(const uint8_t* restrict a0, const uint8_t* restrict a1, const uint8_t* restrict b0, const uint8_t* restrict b1,
                     const uint16_t* restrict wx, uint16_t wy, uint8_t* restrict out) {
    uint16_t iy = (uint16_t)(256u - wy);
    for (int i = 0; i < BLIT_BLK * 4; i++) {
        uint16_t w = wx[i], iw = (uint16_t)(256u - w);
        uint16_t t = (uint16_t)((uint16_t)(a0[i] * iw) + (uint16_t)(a1[i] * w));
        uint16_t b = (uint16_t)((uint16_t)(b0[i] * iw) + (uint16_t)(b1[i] * w));
        uint16_t r = (uint16_t)((uint16_t)((t >> 8) * iy) + (uint16_t)((b >> 8) * wy));
        out[i] = (uint8_t)(r >> 8);
    }
}

/* Buffers of the render threads (preview and every encoder) */
enum { FB_FLOAT = 0, FB_PRE, FB_BGRA, FB_TURN, FB_AXIS, FB_CURSOR, FB_COUNT };
static __thread void*  t_fb[FB_COUNT];
static __thread size_t t_fb_cap[FB_COUNT];

static void* frame_buf(int i, size_t n) {
    if (t_fb_cap[i] < n) {
        free(t_fb[i]);
        t_fb[i] = malloc(n);
        t_fb_cap[i] = t_fb[i] ? n : 0;
    }
    return t_fb[i];
}

void fx_thread_cleanup(void) {
    for (int i = 0; i < FB_COUNT; i++) { free(t_fb[i]); t_fb[i] = NULL; t_fb_cap[i] = 0; }
    rata_vfx_thread_cleanup();
}

/* Quick bilinear copy of a source area into a box of dst (parts outside dst are skipped) */
static void blit_bgra_fast(DibSurf* dst, int fx, int fy, int fw, int fh,
                           const DibSurf* src, int sx, int sy, int sw, int sh) {
    if (!dst->px || !src->px || fw < 2 || fh < 2 || sw < 2 || sh < 2) return;
    int dx0 = (fx < 0) ? 0 : fx;
    int dy0 = (fy < 0) ? 0 : fy;
    int dx1 = (fx + fw > dst->w) ? dst->w : (fx + fw);
    int dy1 = (fy + fh > dst->h) ? dst->h : (fy + fh);
    if (dx1 <= dx0 || dy1 <= dy0) return;

    if (fw == sw && fh == sh) {
        size_t copy_b = (size_t)(dx1 - dx0) * 4u;
        for (int dy = dy0; dy < dy1; dy++) {
            memcpy(dst->px + ((size_t)dy * (size_t)dst->w + (size_t)dx0) * 4u,
                   src->px + ((size_t)(sy + dy - fy) * (size_t)src->w + (size_t)(sx + dx0 - fx)) * 4u, copy_b);
        }
        return;
    }

    uint32_t step_x = (uint32_t)(((uint64_t)(sw - 1) << 16) / (uint32_t)(fw - 1));
    uint32_t step_y = (uint32_t)(((uint64_t)(sh - 1) << 16) / (uint32_t)(fh - 1));
    uint32_t max_sx = (uint32_t)(src->w - 1), max_sy = (uint32_t)(src->h - 1);
    int n = dx1 - dx0, nb = (n + BLIT_BLK - 1) / BLIT_BLK * BLIT_BLK;
    uint32_t* ix = (uint32_t*)frame_buf(FB_AXIS, (size_t)nb * (2u * sizeof(uint32_t) + 4u * sizeof(uint16_t)));
    if (!ix) return;
    uint32_t* ix1 = ix + nb;
    uint16_t* wx  = (uint16_t*)(void*)(ix1 + nb);
    for (int x = 0; x < nb; x++) {
        uint32_t q = (uint32_t)(dx0 - fx + (x < n ? x : n - 1)) * step_x, w = (q >> 8) & 0xFFu, a = (uint32_t)sx + (q >> 16);
        if (a > max_sx) a = max_sx;
        ix[x]  = a;
        ix1[x] = (a + 1u <= max_sx && w > 0u) ? a + 1u : a;
        for (int c = 0; c < 4; c++) wx[x * 4 + c] = (uint16_t)w;
    }
    uint32_t p[4][BLIT_BLK], q[BLIT_BLK];
    for (int dy = dy0; dy < dy1; dy++) {
        uint32_t uvy = (uint32_t)(dy - fy) * step_y, wy = (uvy >> 8) & 0xFFu, sy0 = (uint32_t)sy + (uvy >> 16);
        if (sy0 > max_sy) sy0 = max_sy;
        uint32_t sy1 = (sy0 + 1u <= max_sy && wy > 0u) ? (sy0 + 1u) : sy0;
        const uint32_t* r0 = (const uint32_t*)(const void*)(src->px + (size_t)sy0 * (size_t)src->w * 4u);
        const uint32_t* r1 = (const uint32_t*)(const void*)(src->px + (size_t)sy1 * (size_t)src->w * 4u);
        uint32_t* d = (uint32_t*)(void*)(dst->px + ((size_t)dy * (size_t)dst->w + (size_t)dx0) * 4u);
        for (int x = 0; x < n; x += BLIT_BLK) {
            for (int i = 0; i < BLIT_BLK; i++) {
                uint32_t a = ix[x + i], b = ix1[x + i];
                p[0][i] = r0[a]; p[1][i] = r0[b]; p[2][i] = r1[a]; p[3][i] = r1[b];
            }
            blit_mix((const uint8_t*)p[0], (const uint8_t*)p[1], (const uint8_t*)p[2], (const uint8_t*)p[3],
                     wx + (size_t)x * 4u, (uint16_t)wy, (uint8_t*)q);
            int m = n - x < BLIT_BLK ? n - x : BLIT_BLK;
            for (int i = 0; i < m; i++) d[x + i] = q[i] | 0xFF000000u;
        }
    }
}

/* ---- Pointer --------------------------------------------------------------------------------
   Drawn into the captured picture at its real size before anything else, so it is scaled, turned
   and processed with it; the pixels underneath go back afterwards. */
typedef struct CursorPatch {
    RECT rc;        /* changed pixels of the picture; empty = none */
} CursorPatch;

static void cursor_put(DibSurf* s, int cap_ox, int cap_oy, const RECT* area, CursorPatch* cp) {
    SetRectEmpty(&cp->rc);
    CURSORINFO ci;
    memset(&ci, 0, sizeof(ci));
    ci.cbSize = sizeof(ci);
    if (!s->dc || !GetCursorInfo(&ci) || !(ci.flags & CURSOR_SHOWING) || !ci.hCursor) return;
    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    if (!GetIconInfo(ci.hCursor, &ii)) return;
    BITMAP bm;
    memset(&bm, 0, sizeof(bm));
    if (ii.hbmColor)     GetObjectW(ii.hbmColor, sizeof(bm), &bm);
    else if (ii.hbmMask) { GetObjectW(ii.hbmMask, sizeof(bm), &bm); bm.bmHeight /= 2; }   /* both masks in one bitmap */
    if (ii.hbmMask)  DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    int w = (int)bm.bmWidth, h = (int)bm.bmHeight;
    if (w < 1 || h < 1 || w > 512 || h > 512) return;
    int x = (int)ci.ptScreenPos.x - cap_ox - (int)ii.xHotspot, y = (int)ci.ptScreenPos.y - cap_oy - (int)ii.yHotspot;
    RECT full = { 0, 0, s->w, s->h }, box = { x, y, x + w, y + h }, hit;
    if (!IntersectRect(&cp->rc, &box, &full) || !IntersectRect(&hit, &box, area)) { SetRectEmpty(&cp->rc); return; }
    size_t rb = (size_t)(cp->rc.right - cp->rc.left) * 4u, rows = (size_t)(cp->rc.bottom - cp->rc.top);
    uint8_t* save = (uint8_t*)frame_buf(FB_CURSOR, rb * rows);
    if (!save) { SetRectEmpty(&cp->rc); return; }
    for (size_t r = 0; r < rows; r++) memcpy(save + r * rb, s->px + (((size_t)cp->rc.top + r) * (size_t)s->w + (size_t)cp->rc.left) * 4u, rb);
    DrawIconEx(s->dc, x, y, ci.hCursor, w, h, 0, NULL, DI_NORMAL);
    GdiFlush();
}

static void cursor_take(DibSurf* s, const CursorPatch* cp) {
    if (IsRectEmpty(&cp->rc)) return;
    size_t rb = (size_t)(cp->rc.right - cp->rc.left) * 4u, rows = (size_t)(cp->rc.bottom - cp->rc.top);
    const uint8_t* save = (const uint8_t*)t_fb[FB_CURSOR];
    for (size_t r = 0; r < rows; r++) memcpy(s->px + (((size_t)cp->rc.top + r) * (size_t)s->w + (size_t)cp->rc.left) * 4u, save + r * rb, rb);
}

/* ---- Drawing on the CPU ----------------------------------------------------------------------- */

/* Quarter turns and mirrors of a source area, into a private buffer */
static bool orient_area(const DibSurf* src, int sx, int sy, int sw, int sh, int q, bool fh, bool fv, DibSurf* out) {
    int nw = (q & 1) ? sh : sw, nh = (q & 1) ? sw : sh;
    uint32_t* op = (uint32_t*)frame_buf(FB_TURN, (size_t)nw * (size_t)nh * 4u);
    if (!op) return false;
    const uint32_t* sp = (const uint32_t*)(const void*)src->px;
    size_t ss = (size_t)src->w;
    for (int v = 0; v < nh; v++) {
        int vv = fv ? nh - 1 - v : v;
        uint32_t* row = op + (size_t)v * (size_t)nw;
        for (int i = 0; i < nw; i++) {
            int uu = fh ? nw - 1 - i : i, x, y;
            switch (q) {   /* output (uu, vv) of the source turned clockwise q quarters */
            case 1:  x = vv;          y = sh - 1 - uu; break;
            case 2:  x = sw - 1 - uu; y = sh - 1 - vv; break;
            case 3:  x = sw - 1 - vv; y = uu;          break;
            default: x = uu;          y = vv;          break;
            }
            row[i] = sp[(size_t)(sy + y) * ss + (size_t)(sx + x)];
        }
    }
    memset(out, 0, sizeof(*out));
    out->px = (uint8_t*)op;
    out->w  = nw;
    out->h  = nh;
    return true;
}

/* A view resampled to a fw x fh box, the part x0, y0, w, h of it, as float RGBA. Without a filter
   of its own a view is scaled the quick way: the CPU path stands in for a missing GPU and has to
   keep the frame rate. */
static bool cpu_fetch(const RataGpuDraw* d, bool quick, int fw, int fh, int x0, int y0, int w, int h, float* out) {
    if (!quick || d->alpha) {
        RataVfxScale s = { d->px, d->src_w, d->sx, d->sy, d->sw, d->sh, d->q, d->flip_h, d->flip_v, d->filter, d->alpha };
        return rata_vfx_scale(&s, fw, fh, x0, y0, w, h, out);
    }
    DibSurf src, t;
    memset(&src, 0, sizeof(src));
    memset(&t, 0, sizeof(t));
    src.px = (uint8_t*)(uintptr_t)d->px;
    src.w  = d->src_w;
    src.h  = d->src_h;
    int sx = d->sx, sy = d->sy, sw = d->sw, sh = d->sh;
    if ((d->q & 3) || d->flip_h || d->flip_v) {
        DibSurf o;
        if (!orient_area(&src, sx, sy, sw, sh, d->q & 3, d->flip_h, d->flip_v, &o)) return false;
        src = o;
        sx = sy = 0;
        sw = o.w;
        sh = o.h;
    }
    t.px = (uint8_t*)frame_buf(FB_BGRA, (size_t)w * (size_t)h * 4u);
    t.w  = w;
    t.h  = h;
    if (!t.px) return false;
    blit_bgra_fast(&t, -x0, -y0, fw, fh, &src, sx, sy, sw, sh);
    rata_vfx_load(t.px, w, w, h, out);
    return true;
}

/* The same as rata_gpu_draw, into dst */
static void cpu_draw(DibSurf* dst, const RataGpuDraw* d) {
    int x0 = d->fx < 0 ? 0 : d->fx, y0 = d->fy < 0 ? 0 : d->fy;
    int x1 = d->fx + d->fw > dst->w ? dst->w : d->fx + d->fw, y1 = d->fy + d->fh > dst->h ? dst->h : d->fy + d->fh;
    int w = x1 - x0, h = y1 - y0;
    if (w < 1 || h < 1) return;
    bool turned = (d->q & 3) || d->flip_h || d->flip_v;
    bool small  = dst->w <= (int)SCR_PV_MAX_W && dst->h <= (int)SCR_PV_MAX_H;   /* the inspector preview */
    bool quick  = small || d->filter == RATA_SCALER_AUTO || d->filter == RATA_SCALER_BILINEAR;
    if (d->n_fx <= 0 && d->transp < 0.001f && !d->alpha && d->blend == RATA_BLEND_NORMAL &&
        (quick || (!turned && d->sw == d->fw && d->sh == d->fh))) {
        DibSurf src;
        memset(&src, 0, sizeof(src));
        src.px = (uint8_t*)(uintptr_t)d->px;
        src.w  = d->src_w;
        src.h  = d->src_h;
        if (!turned) {
            blit_bgra_fast(dst, d->fx, d->fy, d->fw, d->fh, &src, d->sx, d->sy, d->sw, d->sh);
        } else {
            DibSurf o;
            if (orient_area(&src, d->sx, d->sy, d->sw, d->sh, d->q & 3, d->flip_h, d->flip_v, &o)) {
                blit_bgra_fast(dst, d->fx, d->fy, d->fw, d->fh, &o, 0, 0, o.w, o.h);
            }
        }
        return;
    }
    float* px = (float*)frame_buf(FB_FLOAT, (size_t)w * (size_t)h * 4u * sizeof(float));
    if (!px) return;
    RataVfxArea a = { w, h, x0 - d->fx, y0 - d->fy, d->fw, d->fh };
    bool alpha = d->alpha;
    int  k = 0;
    if (d->n_fx > 0 && d->vfx[0].type == RATA_VPROC_TRANSFORM) {
        int nw = (d->q & 1) ? d->sh : d->sw, nh = (d->q & 1) ? d->sw : d->sh, pw = 0, ph = 0;
        rata_vfx_transform_presize(&d->vfx[0], d->fw, d->fh, nw, nh, &pw, &ph);
        float* pre = (float*)frame_buf(FB_PRE, (size_t)pw * (size_t)ph * 4u * sizeof(float));
        if (!pre || !cpu_fetch(d, quick, pw, ph, 0, 0, pw, ph, pre)) return;
        rata_vfx_transform_from(&d->vfx[0], &a, pre, pw, ph, alpha, px);
        alpha = alpha || rata_vfx_writes_alpha(&d->vfx[0]);
        k = 1;
    } else if (!cpu_fetch(d, quick, d->fw, d->fh, a.ox, a.oy, w, h, px)) {
        return;
    }
    uint32_t frame = rata_vfx_frame_now();
    for (; k < d->n_fx && k < RATA_MAX_VFX; k++) {
        rata_vfx_cpu(&d->vfx[k], &a, px, alpha, frame);
        alpha = alpha || rata_vfx_writes_alpha(&d->vfx[k]);
    }
    rata_vfx_put(dst->px, dst->w, x0, y0, px, w, h, 1.0f - d->transp, d->blend, false);
}

/* The same as rata_gpu_apply_fx */
static void cpu_apply_fx(DibSurf* dst, int x, int y, int w, int h, const RataVideoFx* fx, int n_fx) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > dst->w ? dst->w : x + w, y1 = y + h > dst->h ? dst->h : y + h;
    int cw = x1 - x0, ch = y1 - y0;
    if (cw < 1 || ch < 1) return;
    float* px = (float*)frame_buf(FB_FLOAT, (size_t)cw * (size_t)ch * 4u * sizeof(float));
    if (!px) return;
    RataVfxArea a = { cw, ch, x0 - x, y0 - y, w, h };
    rata_vfx_load(dst->px + ((size_t)y0 * (size_t)dst->w + (size_t)x0) * 4u, dst->w, cw, ch, px);
    uint32_t frame = rata_vfx_frame_now();
    bool alpha = false;
    for (int k = 0; k < n_fx && k < RATA_MAX_VFX; k++) {
        rata_vfx_cpu(&fx[k], &a, px, alpha, frame);
        alpha = alpha || rata_vfx_writes_alpha(&fx[k]);
    }
    rata_vfx_put(dst->px, dst->w, x0, y0, px, cw, ch, 1.0f, RATA_BLEND_NORMAL, true);
}

static void draw_layer_into_dst(DibSurf* dst, RataGpu* gpu, int slot, const RataLayoutLayer* l,
                                RataScreenCap* cap, FrameMonCache* fmc) {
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

    RataScreenCap* owner = cap;
    int sx = 0, sy = 0, sw = 0, sh = 0, ox = 0, oy = 0;
    bool got;
    if (cap->pass && cap->pass_got == cap->pass) {
        got   = cap->pass_ok;
        owner = cap->pass_owner;
        sx = cap->pass_v[0]; sy = cap->pass_v[1]; sw = cap->pass_v[2]; sh = cap->pass_v[3]; ox = cap->pass_v[4]; oy = cap->pass_v[5];
    } else {
        got = capture_layer_source(cap, l, fmc, rata_gpu_device(gpu), &owner, &sx, &sy, &sw, &sh, &ox, &oy);
        int v[6] = { sx, sy, sw, sh, ox, oy };
        memcpy(cap->pass_v, v, sizeof(v));
        cap->pass_ok    = got;
        cap->pass_owner = owner;
        cap->pass_got   = cap->pass;
    }
    DibSurf* src = &owner->dib;
    void* tex = owner->tex;                              /* the picture is on the GPU already */
    bool  wgc = owner->wgc_seq != 0;
    const RawPic* raw = gpu && !tex && owner->raw.src ? &owner->raw : NULL;
    int   src_w = tex ? owner->tex_w : raw ? raw->w : src->w, src_h = tex ? owner->tex_h : raw ? raw->h : src->h;
    /* Never past the picture: a monitor or window can change size between two grabs */
    if (sx < 0) { sw += sx; sx = 0; }
    if (sy < 0) { sh += sy; sy = 0; }
    if (sx + sw > src_w) sw = src_w - sx;
    if (sy + sh > src_h) sh = src_h - sy;
    bool drawn = rata_screen_is_drawn(l->dev_id);   /* what is under it shows through and around it */
    if (!got || (!src->px && !tex && !raw) || sw < 2 || sh < 2) {
        if (!drawn) frame_fill_black(dst, gpu, dx, dy, dx + dw, dy + dh);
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
     * Scale (Fit / Crop / Stretch) controls how the delivered image fits inside that container.
     * tw x th is the picture after its quarter turns. */
    int  fx = dx, fy = dy, fw = dw, fh = dh;
    bool side = (l->orient_q & 1) != 0;
    int  tw = side ? sh : sw, th = side ? sw : sh;
    if (l->fit == RATA_SCR_FIT) {
        double eff_ar = (double)tw / (double)th;
        double d_ar   = (double)dw / (double)dh;
        if (eff_ar > d_ar) { fw = dw; fh = (int)round((double)dw / eff_ar); fy = dy + (dh - fh) / 2; }
        else               { fh = dh; fw = (int)round((double)dh * eff_ar); fx = dx + (dw - fw) / 2; }
        /* Clear only exposed letterbox bars if needed */
        if (!drawn && fx > dx)           frame_fill_black(dst, gpu, dx, dy, fx, dy + dh);
        if (!drawn && fx + fw < dx + dw) frame_fill_black(dst, gpu, fx + fw, dy, dx + dw, dy + dh);
        if (!drawn && fy > dy)           frame_fill_black(dst, gpu, fx, dy, fx + fw, fy);
        if (!drawn && fy + fh < dy + dh) frame_fill_black(dst, gpu, fx, fy + fh, fx + fw, dy + dh);
    } else if (l->fit == RATA_SCR_CROP) {
        double tar = (double)tw / (double)th;
        double dar = (double)dw / (double)dh;
        int nw = tw, nh = th;
        if (tar > dar) nw = (int)round((double)th * dar);
        else           nh = (int)round((double)tw / dar);
        if (nw >= 2 && nh >= 2 && nw <= tw && nh <= th) {
            int cw = side ? nh : nw, ch = side ? nw : nh;
            sx += (sw - cw) / 2;
            sy += (sh - ch) / 2;
            sw = cw;
            sh = ch;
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

    CursorPatch cp;
    SetRectEmpty(&cp.rc);
    if (l->cursor && !drawn && !wgc && !comes_in(l->dev_id)) {
        RECT area = { sx, sy, sx + sw, sy + sh };
        cursor_put(src, ox, oy, &area, &cp);
    }
    RataGpuDraw d;
    memset(&d, 0, sizeof(d));
    d.slot    = slot;
    d.px      = tex ? NULL : src->px;
    d.tex     = tex;
    if (raw) {
        d.px     = raw->px;
        d.src    = raw->src;
        d.trans  = raw->trans;
        d.matrix = raw->matrix;
        d.range  = raw->range;
        d.prim   = raw->prim;
    } else if (tex && owner->white > 0.0f) {
        d.src    = RATA_GPU_SRC_SCRGB;
        d.white  = owner->white;
    }
    d.src_w   = src_w;
    d.src_h   = src_h;
    d.content = owner->content;
    d.patch   = cp.rc;
    d.sx = sx; d.sy = sy; d.sw = sw; d.sh = sh;
    d.q       = l->orient_q & 3;
    d.flip_h  = l->flip_h;
    d.flip_v  = l->flip_v;
    d.fx = fx; d.fy = fy; d.fw = fw; d.fh = fh;
    d.filter  = l->filter;
    d.vfx     = lfx;
    d.n_fx    = l->n_fx;
    d.transp  = l->transp;
    d.blend   = l->blend;
    d.alpha   = drawn && !owner->opaque;
    if (gpu) rata_gpu_draw(gpu, &d);
    else     cpu_draw(dst, &d);
    cursor_take(src, &cp);
}

bool cap_shows(const RataScreenCap* c, const RataLayoutLayer* l) {
    if (rata_screen_is_drawn(l->dev_id)) {   /* two colors differ only in their settings */
        return wcscmp(c->cur_dev_id, l->dev_id) == 0 && memcmp(c->cam_v, l->src_v, sizeof(c->cam_v)) == 0;
    }
    return _wcsicmp(c->cur_dev_id, l->dev_id) == 0;
}

/* A view keeps its capture (an open camera, a window worker) when the list of views changes */
void caps_follow(RataScreenCap* caps, const RataLayoutLayer* layers, int n) {
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
        if (cap_shows(&caps[k], &layers[k])) continue;
        for (int j = 0; j < RATA_MAX_LAYOUT_LAYERS; j++) {
            if (j == k || !cap_shows(&caps[j], &layers[k])) continue;
            if (j < n && cap_shows(&caps[j], &layers[j])) continue;   /* in use there */
            RataScreenCap t = caps[k];
            caps[k] = caps[j];
            caps[j] = t;
            break;
        }
    }
}

/* Pixels of the frame a view fills; false: none */
static bool layer_box(const RataLayoutLayer* l, const DibSurf* dst, RECT* r) {
    if (l->hidden || l->transp >= 0.999f) return false;
    int x = (int)llround((double)l->x * (double)dst->w), y = (int)llround((double)l->y * (double)dst->h);
    int w = (int)llround((double)l->w * (double)dst->w), h = (int)llround((double)l->h * (double)dst->h);
    *r = (RECT){ x > 0 ? x : 0, y > 0 ? y : 0, x + w < dst->w ? x + w : dst->w, y + h < dst->h ? y + h : dst->h };
    return w >= 2 && h >= 2 && r->right > r->left && r->bottom > r->top;
}

/* Nothing under the view is seen. It repaints every pixel of its box: a Fit view clears its own
   bars, a failed capture fills it black. A keyer or a transparent Transform edge does not. */
static bool layer_opaque(const RataLayoutLayer* l) {
    if (l->transp >= 0.001f && !l->black) return false;
    if (l->black) return true;
    if (l->blend != RATA_BLEND_NORMAL || rata_screen_is_drawn(l->dev_id)) return false;
    for (int k = 0; k < l->n_fx; k++) if (rata_vfx_writes_alpha(&l->fx[k])) return false;
    return true;
}

/* Layer k is captured with cap_at[k], which has the upload texture slot[k] of gpu to itself */
static void render_composite_layers(DibSurf* dst, RataGpu* gpu, const RataLayoutLayer* layers, int n,
                                    RataScreenCap* const* cap_at, const int* slot, FrameMonCache* fmc, bool deep, bool skip_covered) {
    /* From the top: a view inside the box of an opaque one above it is not seen, and the clear (8 MB on
       the CPU) is only needed when no view fills the whole frame */
    bool skip[RATA_MAX_LAYOUT_LAYERS] = { false };
    RECT over[8];
    int  n_over = 0;
    bool full_opaque_base = false;
    for (int k = (n < RATA_MAX_LAYOUT_LAYERS ? n : RATA_MAX_LAYOUT_LAYERS) - 1; k >= 0 && (skip_covered || k == 0); k--) {
        RECT r;
        if (!layer_box(&layers[k], dst, &r)) continue;
        for (int c = 0; c < n_over && !skip[k]; c++)
            skip[k] = r.left >= over[c].left && r.top >= over[c].top && r.right <= over[c].right && r.bottom <= over[c].bottom;
        if (skip[k] || !layer_opaque(&layers[k])) continue;
        if (r.left == 0 && r.top == 0 && r.right == dst->w && r.bottom == dst->h) full_opaque_base = true;
        if (n_over < 8) over[n_over++] = r;
    }
    if (gpu) {
        rata_gpu_clear(gpu, deep); /* also binds the frame; a clear is free on the GPU */
    } else if (!full_opaque_base) {
        memset(dst->px, 0, (size_t)dst->w * (size_t)dst->h * 4u);
    }
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) cap_at[k]->drawn = false;
    for (int k = 0; k < n && k < RATA_MAX_LAYOUT_LAYERS; k++) {
        if (!skip[k]) draw_layer_into_dst(dst, gpu, slot[k], &layers[k], cap_at[k], fmc);
    }
}

/* Renders a whole job: views, then the processors after the root over the root's area.
   With gpu the frame is built on the GPU (dst only gives the size) and read back by the
   caller; without it, into dst on the CPU. */
void render_job_from(DibSurf* dst, RataGpu* gpu, const RataVideoJob* job, RataScreenCap* const* cap_at, const int* slot,
                            FrameMonCache* fmc) {
    render_composite_layers(dst, gpu, job->layers, job->num_layers, cap_at, slot, fmc, job->n_post > 0, job->skip_covered);
    if (job->n_post > 0) {
        int px = (int)llround((double)job->post_x * (double)dst->w);
        int py = (int)llround((double)job->post_y * (double)dst->h);
        int pw = (int)llround((double)job->post_w * (double)dst->w);
        int ph = (int)llround((double)job->post_h * (double)dst->h);
        if (gpu) rata_gpu_apply_fx(gpu, px, py, pw, ph, job->post, job->n_post);
        else     cpu_apply_fx(dst, px, py, pw, ph, job->post, job->n_post);
    }
}

/* The same with one capture per view, which follows its source when the list of views changes */
void render_job(DibSurf* dst, RataGpu* gpu, const RataVideoJob* job, RataScreenCap* caps) {
    RataScreenCap* at[RATA_MAX_LAYOUT_LAYERS];
    int            slot[RATA_MAX_LAYOUT_LAYERS];
    FrameMonCache  fmc;
    fmc.count = 0;
    caps_follow(caps, job->layers, job->num_layers);
    for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) { at[k] = &caps[k]; slot[k] = k; }
    render_job_from(dst, gpu, job, at, slot, &fmc);
}

void fade_begin(FadeState* f, const RataVideoJob* job, const DibSurf* frame, RataGpu* gpu, bool frame_valid) {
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
            f->type     = job->trans;
            f->start_ms = GetTickCount64();
            f->len_ms   = job->fade_ms;
        }
    }
    f->sig = job->solo_sig;
    f->have_sig = true;
}

/* After the new frame is drawn; true while the transition runs */
bool fade_apply(FadeState* f, DibSurf* frame, RataGpu* gpu) {
    if (!f->active) return false;
    float t = (float)(GetTickCount64() - f->start_ms) / f->len_ms;
    if (t >= 1.0f || f->on_gpu != (gpu != NULL) || (!gpu && (f->w != frame->w || f->h != frame->h || !f->px))) {
        f->active = false;
        return false;
    }
    t = t * t * (3.0f - 2.0f * t);
    if (gpu) {
        rata_gpu_blend_snapshot(gpu, f->type, t);
        return true;
    }
    /* Shares of the old and the new picture, in 1/256 */
    int w = frame->w, h = frame->h;
    uint16_t* ks = (uint16_t*)frame_buf(FB_AXIS, (size_t)w * 8u * sizeof(uint16_t));
    if (!ks) return true;
    uint16_t* kn = ks + (size_t)w * 4u;
    for (int y = 0; y < h; y++) {
        if (y == 0 || f->type == RATA_TRANS_WIPE_V) {
            for (int x = 0; x < w; x++) {
                float o, n;
                rata_vfx_transition(f->type, t, ((float)x + 0.5f) / (float)w, ((float)y + 0.5f) / (float)h, &o, &n);
                for (int c = 0; c < 4; c++) { ks[x * 4 + c] = (uint16_t)lroundf(o * 256.0f); kn[x * 4 + c] = (uint16_t)lroundf(n * 256.0f); }
            }
        }
        uint8_t* d = frame->px + (size_t)y * (size_t)w * 4u;
        const uint8_t* s = f->px + (size_t)y * (size_t)w * 4u;
        for (int i = 0; i < w * 4; i++) {
            uint32_t v = ((uint32_t)d[i] * kn[i] + (uint32_t)s[i] * ks[i] + 128u) >> 8;
            d[i] = (uint8_t)(v > 255u ? 255u : v);
        }
    }
    return true;
}

void fade_free(FadeState* f) {
    free(f->px);
    memset(f, 0, sizeof(*f));
}

void compute_pv_fit_size(uint32_t ow, uint32_t oh, uint32_t box_w, uint32_t box_h,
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

void publish_preview_from_bgra(const uint8_t* src_px, int sw, int sh) {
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

void bgra_to_nv12_bt709(const uint8_t* bgra, int w, int h, uint8_t* nv12) {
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

/* Running encoders, so the preview thread leaves their cameras alone */
VencCore* volatile g_vencs[RATA_MAX_NODES];
SRWLOCK            g_vencs_lock = SRWLOCK_INIT;   /* start / stop of subscriptions */

volatile LONG      g_venc_lead[RATA_MAX_NODES];   /* enc_node of its core + 1 */
VencCore*          g_vencs_dead;                  /* stopped by another core's thread, which cannot wait for it */

void venc_point(int enc_node, VencCore* r) {      /* under g_vencs_lock */
    InterlockedExchangePointer((PVOID*)&g_vencs[enc_node], r);
    InterlockedExchange(&g_venc_lead[enc_node], r ? r->enc_node + 1 : 0);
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
        bool rec  = false;
        if (job && tidx >= 0 && tidx < RATA_MAX_NODES) {
            /* An encoder previews itself */
            rec = InterlockedCompareExchangePointer((PVOID*)&g_vencs[tidx], NULL, NULL) != NULL;
        }
        if (!rec && (tidx < 0 || tidx >= RATA_MAX_NODES)) {
            /* Preview merely deselected (another node clicked): keep cameras open for a
             * few seconds so quickly switching back does not close and reopen the device,
             * which is slow and makes Wi-Fi cameras reconnect. */
            DWORD now_ms = GetTickCount();
            if (!idle_armed) { idle_armed = true; idle_since_ms = now_ms; }
            if ((DWORD)(now_ms - idle_since_ms) < 6000u) {
                WaitForSingleObject(g_pv.wake_ev, 140);
                continue;
            }
        } else if (!rec) {
            idle_armed = false;
        }
        if (rec || tidx < 0 || tidx >= RATA_MAX_NODES) {
            if (caps) {
                for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) {
                    release_cap_dxgi(&caps[k]);
                    stop_wgc(&caps[k]);
                    stop_cam_async(&caps[k]);
                }
            }
            meters_node = -1;
            WaitForSingleObject(g_pv.wake_ev, 140);
            continue;
        }

        uint32_t ow = 1920u, oh = 1080u;
        EnterCriticalSection(&g_pv.lock);
        job_copy(job, &g_pv.job);
        ow = g_pv.out_w;
        oh = g_pv.out_h;
        LeaveCriticalSection(&g_pv.lock);
        int n_layers = job->num_layers;
        RataLayoutLayer* local_layers = job->layers;

        bool has_cam = false;
        for (int k = 0; k < n_layers; k++) {
            if (comes_in(local_layers[k].dev_id)) { has_cam = true; break; }
        }
        if (n_layers == 1 && local_layers[0].x <= 0.001f && local_layers[0].w >= 0.999f && comes_in(local_layers[0].dev_id)) {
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
            fade_begin(&pv_fade, job, &pv_surf, NULL, true);
            render_job(&pv_surf, NULL, job, caps);
            fade_apply(&pv_fade, &pv_surf, NULL);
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
    memset(&g_ana, 0, sizeof(g_ana));
    InitializeCriticalSection(&g_ana.lock);
    g_ana.wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    memset(&g_pv, 0, sizeof(g_pv));
    InitializeCriticalSection(&g_pv.lock);
    g_pv.target_node = -1;
    g_pv.px          = (uint32_t*)calloc((size_t)SCR_PV_MAX_W * (size_t)SCR_PV_MAX_H, sizeof(uint32_t));
    g_pv.wake_ev     = CreateEventW(NULL, FALSE, FALSE, NULL);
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
    ana_shutdown();
    cam_shutdown_all();
    /* A preview thread that did not exit in time may still touch these: leave them
     * allocated (the process is shutting down) rather than free memory in use. The lock
     * stays: a camera or a file that is slow to stop may still tell its size under it. */
    if (pv_done) {
        if (g_pv.wake_ev)     { CloseHandle(g_pv.wake_ev); g_pv.wake_ev = NULL; }
        if (g_pv.px)          { free(g_pv.px); g_pv.px = NULL; }
    }

    g_scr_inited = false;
}

long rata_screen_get_cam_error(void) {
    long hr = 0;
    cam_use_lock();
    for (int i = 0; i < CAM_HUB && !hr; i++) {
        if (g_hub[i].a && g_hub[i].a->users > 0) hr = (long)InterlockedCompareExchange(&g_hub[i].a->err, 0, 0);
    }
    LeaveCriticalSection(&g_cam_use_lock);
    return hr;
}

bool rata_screen_cam_info(const wchar_t* dev_id, wchar_t out[3][160]) {
    static const wchar_t* const kFmt[RATA_CAMF_COUNT] = { L"", L"NV12", L"YUY2", L"MJPEG", L"RGB", L"H.264" };
    static const wchar_t* const kCtl[RATA_CAMC_COUNT] = { L"exposure", L"iris", L"gain", L"backlight", L"focus", L"white balance", L"brightness",
        L"contrast", L"saturation", L"hue", L"gamma", L"sharpness", L"zoom", L"pan", L"tilt" };
    out[0][0] = out[1][0] = out[2][0] = 0;
    cam_use_lock();
    CamUseEntry* e = cam_use_find(dev_id, false);
    bool ok = e && e->now.w > 0;
    if (ok) {
        if (e->now.mfps) swprintf(out[0], 160, L"Now %u\u00D7%u  \u00B7  %.4g fps", e->now.w, e->now.h, e->now.mfps / 1000.0);
        else             swprintf(out[0], 160, L"Now %u\u00D7%u", e->now.w, e->now.h);
        /* each size once, with its highest rate and the format that reaches it, the largest first */
        size_t at = 0;
        uint32_t below = 0xFFFFFFFFu;
        for (;;) {
            const CamMode* b = NULL;
            for (int i = 0; i < e->n_modes; i++) {
                const CamMode* m = &e->modes[i];
                uint32_t a = (uint32_t)m->w * m->h;
                if (a < below && (!b || a > (uint32_t)b->w * b->h || (a == (uint32_t)b->w * b->h && m->mfps > b->mfps))) b = m;
            }
            if (!b) break;
            below = (uint32_t)b->w * b->h;
            wchar_t t[64];
            int n = swprintf(t, 64, L"%ls%u\u00D7%u %.4g %ls", at ? L"  \u00B7  " : L"Offers ", b->w, b->h, b->mfps / 1000.0, kFmt[b->fmt]);
            if (n < 0 || at + (size_t)n >= 156u) break;
            wcscpy(out[1] + at, t);
            at += (size_t)n;
        }
        at = 0;
        for (int k = 0; k < RATA_CAMC_COUNT; k++) {
            if (e->ctls >> k & 1u) continue;
            wchar_t t[40];
            int n = swprintf(t, 40, L"%ls%ls", at ? L", " : L"This camera has no ", kCtl[k]);
            if (n < 0 || at + (size_t)n >= 156u) break;
            wcscpy(out[2] + at, t);
            at += (size_t)n;
        }
    }
    LeaveCriticalSection(&g_cam_use_lock);
    return ok;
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
    ViewFpsPub* pub = &g_view_fps[venc_lead(node_idx)];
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

/* Size a node is looked at: the encoder's output, else the root's own (Layout canvas or Screen native size) */
void node_frame_size(const RataAppState* st, int node_idx, uint32_t* ow, uint32_t* oh, RataScreenFit* fit) {
    const RataNode* nd = &st->nodes[node_idx];
    *ow  = 1920u;
    *oh  = 1080u;
    *fit = RATA_SCR_FIT;
    if (rata_node_is_venc(nd->kind)) {
        rata_venc_size(st, node_idx, ow, oh);
        *fit = nd->scr_fit;
    } else {
        int root = rata_graph_video_upstream(st, node_idx, NULL, 0, NULL);
        if (root >= 0) rata_screen_resolve_dims(&st->nodes[root], ow, oh);
    }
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
            LeaveCriticalSection(&g_pv.lock);
        }
        return;
    }

    uint32_t      ow, oh;
    RataScreenFit fit;
    node_frame_size(st, node_idx, &ow, &oh, &fit);

    RataVideoJob* job = (RataVideoJob*)malloc(sizeof(RataVideoJob));
    if (!job) return;
    rata_screen_build_job(st, node_idx, ow, oh, fit, job);

    bool wake = false;
    EnterCriticalSection(&g_pv.lock);
    if (g_pv.target_node != node_idx || g_pv.out_w != ow || g_pv.out_h != oh ||
        !job_same(&g_pv.job, job)) {
        if (g_pv.target_node != node_idx) g_pv.valid = false;
        job_copy(&g_pv.job, job);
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
