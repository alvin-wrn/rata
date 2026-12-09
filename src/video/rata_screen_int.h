#ifndef RATA_SCREEN_INT_H
#define RATA_SCREEN_INT_H

/* The video engine's own state and what its files share (rata_screen.c and rata_screen_*.c). Nothing outside
   the engine includes it. */

#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <stddef.h>
#include "video/rata_screen.h"
#include "video/rata_media.h"
#include "video/rata_gpu.h"
#include "net/rata_remote.h"
#include "net/rata_share.h"
#include "net/rata_files.h"
#include "video/rata_netvid.h"
#include "video/rata_wgc.h"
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
#include <strmif.h>
#include <wincodec.h>
#include <avrt.h>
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

/* A window stays put and uncovered this long before duplication is used: Windows animates a window
 * that opens or is restored, and one that closes on top of it, with the desktop showing through */
#define WIN_STILL_GRABS 3
#define WIN_STILL_MS    500u
#define WGC_WAIT_MS     1500u   /* a visible window without a picture after this long is captured the old way... */
#define WGC_RETRY_MS    30000u  /* ...for this long */
#define VENC_LAG_MAX    3000000LL   /* 100 ns: no camera holds a recording back longer */
#define SCR_PV_MAX_W    320u
#define SCR_PV_MAX_H    180u
#define SCR_ANA_MAX_W   1920u   /* analysis frame, long side x short side */
#define SCR_ANA_MAX_H   1080u
#define SCR_ANA_LEASE   600u    /* ms the analysis pictures are drawn after the last request */

typedef struct DibSurf {
    HDC      dc;
    HBITMAP  bmp;
    HBITMAP  old;
    uint8_t* px;
    int      w;
    int      h;
} DibSurf;

/* A picture of more than 8 bits, as rata_gpu takes it */
typedef struct RawPic {
    uint8_t* px;
    size_t   cap;
    int      w, h;
    uint8_t  src;                           /* RataGpuSrc; 0: there is none */
    uint8_t  trans, matrix, range, prim;
} RawPic;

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
    volatile LONG    lag_us;        /* camera: from the moment a picture was taken until it is here, on average */
    volatile LONG    lag_n;         /* ...over this many pictures */
    /* Camera: one worker for every view and encoder that shows it */
    volatile LONG    users;
    volatile LONG    idle_ms;       /* GetTickCount when the last one left */
    volatile LONG    err;           /* why it could not be opened, 0 once frames flow */
    HANDLE           prev;          /* worker that is still closing the same camera */
    float            want[RATA_SRC_V];   /* settings asked for (under lock) */
    volatile LONG    want_gen;
    bool             opaque;        /* drawn source: nothing of it is transparent (under lock) */
    /* More than 8 bits: raw for who draws on the GPU. ready then holds the same for the others, made while one asks (px_ms) */
    RawPic           raw;           /* under lock; only the worker changes it */
    LONG             px_seq;        /* which picture ready is (under lock) */
    volatile LONG    px_ms, raw_ms; /* GetTickCount of the last time each was asked for, 0 = never */
} AsyncSrc;
#define CAP_TILES   128        /* per side: monitors up to 8192 pixels, larger ones count whole */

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
    DXGI_MODE_ROTATION      rot;            /* how the duplicated surface lies on the desktop */
    wchar_t                 dxgi_dev_name[64];
    bool                    dxgi_disabled;
    int                     dxgi_retry_cd;
    bool                    have_last_frame;
    bool                    use_async_win;

    /* Time on screen the next picture is for (QPC, 0 = the newest there is) and the distance to the one after it */
    LONG64                  want, step;

    /* Window or monitor through Windows.Graphics.Capture: with a GPU compositor its pictures stay on the GPU
     * (tex), else they are read into dib. A capture that has to be opened again (another window,
     * pointer on or off) is shown once it has a picture */
    RataWgc*                wgc[2];         /* shown, and the one to follow it */
    struct WgcKey { void* of; void* dev; bool cursor, hdr; ULONGLONG ms; } wgc_key[2];   /* of: HWND or HMONITOR */
    void*                   wgc_bad;        /* this window or monitor cannot be captured that way... */
    ULONGLONG               wgc_bad_ms;     /* ...as of then */
    bool                    wgc_mon;
    uint32_t                wgc_seq;        /* picture of wgc[0] that is shown, 0 = none */
    LONG                    frames_wgc;     /* pictures of captures already closed */
    LONG                    shown;          /* bumped when another picture is shown */
    void*                   tex;            /* the picture, when it is a texture: tex_w x tex_h at its top left */
    int                     tex_w, tex_h;
    bool                    hdr;            /* the frame is HDR: what an HDR monitor shows is wanted as it is */
    float                   white;          /* ...and the nits of white there, when tex is that (else 0) */
    RawPic                  raw;            /* the picture instead of dib, when raw.src is set */

    /* Async window capture worker (PrintWindow) */
    AsyncSrc*               win;
    HANDLE                  win_thread;
    bool                    win_drawn;      /* it is the worker of a drawn source (image, color, text), */
    bool                    opaque;         /* whose picture is not transparent anywhere */

    /* Camera worker, shared (g_hub) */
    AsyncSrc*               cam;
    bool                    cam_set;        /* cam_v was handed to it (also to the worker of a drawn source) */
    float                   cam_v[RATA_SRC_V];

    /* Source frame accounting: how many genuinely new frames this source delivered.
     * Feeds the per-view FPS counters and the unlocked (variable) recording rate. */
    LONG                    frames_async;   /* frames of workers already let go */
    LONG                    frames_sync;    /* bumped on the compositor thread (DXGI / GDI) */
    LONG64                  last_frame_qpc; /* when the newest compositor-thread frame was on screen (QPC) */
    uint32_t                sync_hash;      /* sparse hash of the last GDI / PrintWindow grab */
    LONG                    img_new;        /* new desktop frames that landed in dib in the last monitor grab */
    LONG64                  last_acq_qpc;   /* when the last monitor grab was attempted */
    LONG                    stag_new[2];    /* new desktop frames each queued copy stands for */
    LONG64                  stag_qpc[2];    /* when its picture was on screen */
    LONG64                  img_qpc;        /* the same for the picture in dib */
    bool                    tiles_all;      /* the whole monitor counts as changed... */
    uint8_t                 tiles[CAP_TILES * CAP_TILES]; /* ...or the tiles set here (CAP_TILE_PX squares) */
    bool                    dib_mon;        /* dib holds a monitor picture */
    uint64_t                content;        /* names the pixels of dib: a new number whenever they change */
    LONG                    seen_async;     /* worker frames already accounted for by the encoder */

    /* Window view: where the window is in dib, true only while dib holds that window's own
     * picture. A minimised, hidden or closed window keeps showing it. */
    bool                    win_ok;
    int                     win_rc[6];      /* sx, sy, sw, sh, ox, oy */
    /* The window sits uncovered at the same place since this many grabs: duplication frames
     * arrive a grab late, so before that they could show what was there before it */
    HWND                    still_hw;
    RECT                    still_rc;
    int                     still_n;
    ULONGLONG               still_ms;
    bool                    drawn;          /* source was captured in the last composite */
    const AsyncSrc*         copied_src;     /* worker whose frame c->dib holds... */
    LONG                    copied_seq;     /* ...and which of its frames (a->frames) */

    /* Several pictures built from this capture in one round (pass, 0 = not used) show the same one of it */
    uint32_t                pass, pass_got;
    bool                    pass_ok;
    struct RataScreenCap*   pass_owner;
    int                     pass_v[6];
} RataScreenCap;

typedef struct RataScreenPreview {
    CRITICAL_SECTION lock;
    volatile LONG    target_node;
    volatile LONG    stop_req;
    volatile LONG    seq;
    HANDLE           wake_ev;
    HANDLE           thread;

    RataVideoJob     job;
    uint32_t         out_w;
    uint32_t         out_h;

    uint32_t*        px;
    uint32_t         pw;
    uint32_t         ph;
    bool             valid;
} RataScreenPreview;

/* Per-compositor measuring state (one per layer slot). */
typedef struct ViewFpsMeter {
    wchar_t  dev_id[256];
    LONG     last_total;
    uint64_t win_start_ms;
    uint32_t cur;
    uint32_t peak;
    bool     primed;
} ViewFpsMeter;

/* Cameras already probed once for their size, and number of capture workers that
 * currently hold each camera open (so the device list never opens it concurrently). */
#define CAM_MODES 160
typedef struct CamMode { uint16_t w, h; uint32_t mfps; uint8_t fmt; } CamMode;   /* mfps: frames per 1000 s; fmt: RATA_CAMF_*, 0 = other */

typedef struct CamUseEntry {
    wchar_t  dev_id[256];
    bool     probed;
    LONG     open_cnt;
    CamMode  modes[CAM_MODES];
    int      n_modes;
    CamMode  now;                   /* what it delivers */
    uint32_t ctls;                  /* controls it has: bit RATA_CAMC_* */
} CamUseEntry;

/* YUV to RGB, 14-bit fixed point; chroma comes multiplied by 8 */
typedef struct YuvK { int y0, ky, rv, gu, gv, bu; } YuvK;

/* ---- What another computer of a shared workspace sends: like a camera, with its own decoder ---- */
typedef struct NetPic { AsyncSrc* a; DibSurf local; } NetPic;

/* Monitors already captured for the frame being built */
typedef struct FrameMonEntry {
    wchar_t        dev_name[64];
    RECT           rc;
    RataScreenCap* owner;
} FrameMonEntry;

typedef struct FrameMonCache {
    FrameMonEntry entries[RATA_MAX_LAYOUT_LAYERS];
    int           count;
} FrameMonCache;

/* Transition of a Layout (fullscreen switch, Variant change): the outgoing frame is kept when
   the job's solo_sig changes and mixed with the new frames for fade_ms */
typedef struct FadeState {
    uint32_t  sig;
    bool      have_sig;
    bool      active;
    bool      on_gpu;
    int       type;        /* RataTransition */
    ULONGLONG start_ms;
    float     len_ms;
    uint8_t*  px;          /* CPU copy */
    int       w, h;
} FadeState;

/* ---- Video Encoder frame producer -----------------------------------------------------
 * One thread per running Video Encoder: paces itself at the encoder's fps, renders the
 * encoder's upstream chain into a frame of the encoder's size, converts it to NV12 and
 * hands it to the export. With FPS Lock frames sit on the exact 1/fps grid; without it a
 * frame is only produced when a visible view delivered something new (keep-alive 250 ms). */

#define VENC_MAX_SUBS 64

typedef struct VencCore VencCore;

/* Subscription handle returned by rata_venc_start */
struct RataVencRun {
    VencCore*       core;
    RataVencFrameFn fn;
    void*           user;
    RataVencPix     pix;
    LONGLONG        t0_qpc;     /* the subscriber's own start time */
    int             enc_node;
    VencCore*       from;       /* it still gets its frames from there, until `core` has one */
    LONGLONG        last_pts;
};

struct VencCore {
    CRITICAL_SECTION lock;
    RataVideoJob     job;          /* under lock */
    volatile LONG    job_gen;      /* new number with every new job */
    volatile LONG    enc_node;     /* one of the encoders it works for: equal pictures are made once */
    volatile LONG    takes;        /* subscribers wait for its first frame to leave another */
    VencCore*        next_dead;
    bool             raw;          /* a Screen as it is, for other computers: not in g_vencs */
    uint32_t         w, h, fps;
    uint32_t         fps_num, fps_den;   /* exact rate */
    RataVencColor    color;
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

/* ---- Analysis pictures -------------------------------------------------------------------- */

/* What a node shows, at the size it is measured. Three pictures go round: the thread draws one, one is the newest
 * finished, one belongs to the UI until its next rata_screen_analysis_latch */
typedef struct AnaJob {
    bool         dead;             /* nobody asks for it: the thread frees it */
    uint32_t     gen;              /* bumped when job changes */
    RataVideoJob job;
    uint32_t     ow, oh;
    uint32_t*    px[3];
    uint32_t     w[3], h[3];
    uint32_t     seq[3];
    int          back, ready, ui;
    bool         fresh;            /* ready is newer than ui */
    /* Only the thread touches these */
    uint32_t     my_gen;
    RataVideoJob my;
    FadeState    fade;
    bool         done;             /* back was drawn in this round */
} AnaJob;

/* ---- Shared between the files of the window ---- */

typedef struct {
    CRITICAL_SECTION lock;
    HANDLE           wake, thread;
    volatile LONG    stop, asked_ms, asked;              /* asked: how many nodes want theirs */
    AnaJob*          jobs[RATA_MAX_NODES];
    AnaJob*          of[RATA_MAX_NODES];                 /* which one a node shows */
    uint32_t         seq;
} AnaState;

extern const GUID kMF_VidNV12;
extern const GUID kMF_VidYUY2;
extern const GUID kMF_VidRGB24;
extern const GUID kMF_VidARGB32;
extern const GUID kMF_VidRGB32;
extern const GUID kMF_TypeVid;
extern const GUID kMF_MtMajor;
extern const GUID kMF_MtSub;
extern const GUID kMF_MtFSize;
extern const GUID kMF_MtDefStride;
extern const GUID kMF_SrVidProc;
extern const GUID kMF_DevSrcType;
extern const GUID kMF_VidCapGuid;
extern const GUID kMF_VidCapFriendly;
extern const GUID kMF_VidCapSymLink;
extern const GUID kIID_IMF2DBuffer;
extern RataScreenPreview g_pv;
extern bool              g_scr_inited;
extern CRITICAL_SECTION g_cam_use_lock;
extern VencCore* volatile g_vencs[RATA_MAX_NODES];
extern SRWLOCK            g_vencs_lock;
extern volatile LONG      g_venc_lead[RATA_MAX_NODES];
extern VencCore*          g_vencs_dead;
extern AnaState g_ana;

void enable_thread_per_monitor_dpi(void);
bool raw_ensure(RawPic* r, size_t n);
size_t raw_size(const RawPic* r);
void raw_free(RawPic* r);
void async_note_frame(AsyncSrc* a, LONG64 qpc);
LONG cap_async_frames(RataScreenCap* c);
LONG64 cap_last_frame_qpc(RataScreenCap* c);
void view_fps_update(ViewFpsMeter* m, const RataLayoutLayer* layers, int n, RataScreenCap* caps, int node_idx);
void cam_cache_set_dims(const wchar_t* dev_id, uint32_t w, uint32_t h);
bool comes_in(const wchar_t* id);
bool cam_cache_get_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h);
void cam_use_lock(void);
CamUseEntry* cam_use_find(const wchar_t* dev_id, bool create);
void cam_use_mark_open(const wchar_t* dev_id, bool open);
const wchar_t* source_id(const RataNode* nd, wchar_t buf[256]);
void frame_dims(const RataNode* nd, uint32_t sw, uint32_t sh, bool native, bool any, uint32_t* out_w, uint32_t* out_h);
void rata_screen_resolve_dims(const RataNode* nd, uint32_t* out_w, uint32_t* out_h);
void job_clear(RataVideoJob* j);
void job_copy(RataVideoJob* d, const RataVideoJob* s);
bool job_same(const RataVideoJob* a, const RataVideoJob* b);
void fill_layer_source_props(RataLayoutLayer* l, const RataNode* src);
bool rata_screen_build_job(const RataAppState* st, int node_idx, uint32_t out_w, uint32_t out_h, RataScreenFit fit, RataVideoJob* job);
void dib_free(DibSurf* d);
bool dib_ensure(DibSurf* d, int w, int h);
AsyncSrc* async_src_create(void);
void async_src_release(AsyncSrc* a);
HANDLE async_src_spawn(AsyncSrc* a, LPTHREAD_START_ROUTINE proc);
AsyncSrc* cam_attach(const wchar_t* dev_id, bool* fresh);
bool cam_over(AsyncSrc* a);
void stop_cam_async(RataScreenCap* c);
void cap_free(RataScreenCap* c);
YuvK cam_yuv_k(UINT32 h, UINT32 matrix, UINT32 range);
void cam_nv12_planes(const YuvK* k, const uint8_t* src, const uint8_t* uvp, int src_stride, uint8_t* dst, int w, int h);
DWORD WINAPI cam_worker_proc(LPVOID param);
void ensure_cam_async(RataScreenCap* c, const RataLayoutLayer* l);
bool rata_screen_is_drawn(const wchar_t* d);
bool drawn_size(const wchar_t* id, const float* v, uint32_t* out_w, uint32_t* out_h);
void ensure_drawn_async(RataScreenCap* c, const RataLayoutLayer* l);
void fx_thread_cleanup(void);
bool cap_shows(const RataScreenCap* c, const RataLayoutLayer* l);
void caps_follow(RataScreenCap* caps, const RataLayoutLayer* layers, int n);
void render_job_from(DibSurf* dst, RataGpu* gpu, const RataVideoJob* job, RataScreenCap* const* cap_at, const int* slot, FrameMonCache* fmc);
void render_job(DibSurf* dst, RataGpu* gpu, const RataVideoJob* job, RataScreenCap* caps);
void fade_begin(FadeState* f, const RataVideoJob* job, const DibSurf* frame, RataGpu* gpu, bool frame_valid);
bool fade_apply(FadeState* f, DibSurf* frame, RataGpu* gpu);
void fade_free(FadeState* f);
void compute_pv_fit_size(uint32_t ow, uint32_t oh, uint32_t box_w, uint32_t box_h, uint32_t* out_pw, uint32_t* out_ph);
void publish_preview_from_bgra(const uint8_t* src_px, int sw, int sh);
void bgra_to_nv12_bt709(const uint8_t* bgra, int w, int h, uint8_t* nv12);
void venc_point(int enc_node, VencCore* r);
int venc_lead(int enc_node);
void rata_venc_size(const RataAppState* st, int enc_node, uint32_t* out_w, uint32_t* out_h);
bool is_video_node(RataNodeKind k);
void ana_shutdown(void);
void rata_screen_init_all(void);
void node_frame_size(const RataAppState* st, int node_idx, uint32_t* ow, uint32_t* oh, RataScreenFit* fit);

static inline LONG64 qpc_now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (LONG64)t.QuadPart;
}

#endif
