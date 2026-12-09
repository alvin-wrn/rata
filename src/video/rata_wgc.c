#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "video/rata_wgc.h"

#include <d3d11.h>
#include <dxgi.h>
#include <stdlib.h>
#include <string.h>

/* ---- WinRT by hand ---------------------------------------------------------------------- */

static const GUID kIID_ItemInterop  = { 0x3628E81B, 0x3CAC, 0x4C60, { 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56 } };
static const GUID kIID_Item         = { 0x79C3F95B, 0x31F7, 0x4EC2, { 0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60 } };
static const GUID kIID_PoolStatics2 = { 0x589B103F, 0x6BBC, 0x5DF5, { 0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5 } };
static const GUID kIID_SesStatics   = { 0x2224A540, 0x5974, 0x49AA, { 0xB2, 0x32, 0x08, 0x82, 0x53, 0x6F, 0x4C, 0xB5 } };
static const GUID kIID_Session2     = { 0x2C39AE40, 0x7D2E, 0x5044, { 0x80, 0x4E, 0x8B, 0x67, 0x99, 0xD4, 0xCF, 0x9E } };
static const GUID kIID_Session3     = { 0xF2CDD966, 0x22AE, 0x5EA1, { 0x95, 0x96, 0x3A, 0x28, 0x93, 0x44, 0xC3, 0xBE } };
static const GUID kIID_Session5     = { 0x67C0EA62, 0x1F85, 0x5061, { 0x92, 0x5A, 0x23, 0x9B, 0xE0, 0xAC, 0x09, 0xCB } };
static const GUID kIID_Frame2       = { 0x37869CFA, 0x2B48, 0x5EBF, { 0x9A, 0xFB, 0xDF, 0xFD, 0x80, 0x5D, 0xEF, 0xDB } };
static const GUID kIID_RtDevice     = { 0xA37624AB, 0x8D5F, 0x4650, { 0x9D, 0x3E, 0x9E, 0xAE, 0x3D, 0x9B, 0xC6, 0x70 } };
static const GUID kIID_Closable     = { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } };
static const GUID kIID_DxgiAccess   = { 0xA9B3D012, 0x3DF2, 0x4EE3, { 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1 } };
static const GUID kIID_OnFrame      = { 0x51A947F7, 0x79CF, 0x5A3E, { 0xA3, 0xA5, 0x12, 0x89, 0xCF, 0xA6, 0xDF, 0xE8 } };
static const GUID kIID_Agile        = { 0x94EA2B94, 0xE9CC, 0x49E0, { 0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90 } };
static const GUID kIID_Unknown      = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const GUID kIID_Dxgi         = { 0x54EC77FA, 0x1377, 0x44E6, { 0x8C, 0x32, 0x88, 0xFD, 0x5F, 0x44, 0xC8, 0x4C } };
static const GUID kIID_Multithread  = { 0x9B7E4E00, 0x342C, 0x4106, { 0xA1, 0x9F, 0x4F, 0x27, 0x04, 0xF6, 0x89, 0xF0 } };

typedef void* HStr;
typedef struct { INT32 w, h; } RtSize;
typedef struct { INT32 x, y, w, h; } RtRect;
typedef struct { INT64 v; } RtToken;
#define RT_BGRA 87   /* DirectXPixelFormat.B8G8R8A8UIntNormalized */
#define RT_F16  10   /* R16G16B16A16Float */

/* Every interface starts with the methods of IUnknown; those of WinRT add three of IInspectable */
#define UNK(T) HRESULT (STDMETHODCALLTYPE *QueryInterface)(T*, REFIID, void**); \
               ULONG   (STDMETHODCALLTYPE *AddRef)(T*); \
               ULONG   (STDMETHODCALLTYPE *Release)(T*);
#define INSP(T) UNK(T) void* iids; void* name; void* trust;
#define IFACE(T, BASE, ...) typedef struct T T; struct T { const struct T##Vt { BASE(T) __VA_ARGS__ }* v; }
#define M(name) HRESULT (STDMETHODCALLTYPE *name)

IFACE(RtClosable, INSP, M(Close)(RtClosable*););
IFACE(RtDxgi,     UNK,  M(GetInterface)(RtDxgi*, REFIID, void**););
IFACE(RtItem,     INSP, void* display_name; M(get_Size)(RtItem*, RtSize*););
IFACE(RtInterop,  UNK,  M(CreateForWindow)(RtInterop*, HWND, REFIID, void**); M(CreateForMonitor)(RtInterop*, HMONITOR, REFIID, void**););
IFACE(RtFrame,    INSP, M(get_Surface)(RtFrame*, IUnknown**); M(get_Time)(RtFrame*, INT64*); M(get_ContentSize)(RtFrame*, RtSize*););
IFACE(RtRects,    INSP, M(GetAt)(RtRects*, UINT32, RtRect*); M(get_Size)(RtRects*, UINT32*););
IFACE(RtFrame2,   INSP, M(get_DirtyRegions)(RtFrame2*, RtRects**););                           /* Windows 11 24H2 */
IFACE(RtSession,  INSP, M(StartCapture)(RtSession*););
IFACE(RtSessionB, INSP, M(get_Flag)(RtSessionB*, BYTE*); M(put_Flag)(RtSessionB*, BYTE););   /* Session2: the pointer; Session3: the border */
IFACE(RtSessionT, INSP, M(get_Min)(RtSessionT*, INT64*); M(put_Min)(RtSessionT*, INT64););      /* Session5 (Windows 11 24H2): shortest time between pictures */
IFACE(RtSesStat,  INSP, M(IsSupported)(RtSesStat*, BYTE*););
IFACE(RtPool,     INSP, M(Recreate)(RtPool*, IUnknown*, INT32, INT32, RtSize); M(TryGetNextFrame)(RtPool*, RtFrame**);
                        M(add_FrameArrived)(RtPool*, void*, RtToken*); M(remove_FrameArrived)(RtPool*, RtToken);
                        M(CreateCaptureSession)(RtPool*, RtItem*, RtSession**););
IFACE(RtPoolStat, INSP, M(CreateFreeThreaded)(RtPoolStat*, IUnknown*, INT32, INT32, RtSize, RtPool**););
IFACE(RtMulti,    UNK,  void (STDMETHODCALLTYPE *Enter)(RtMulti*); void (STDMETHODCALLTYPE *Leave)(RtMulti*);
                        BOOL (STDMETHODCALLTYPE *SetProtected)(RtMulti*, BOOL););
#define RELEASE(p) do { if (p) { (p)->v->Release(p); (p) = NULL; } } while (0)

static struct {
    INIT_ONCE once;
    HRESULT (WINAPI *init)(int);
    void    (WINAPI *uninit)(void);
    HRESULT (WINAPI *factory)(HStr, REFIID, void**);
    HRESULT (WINAPI *str_new)(const wchar_t*, UINT32, HStr*);
    HRESULT (WINAPI *str_free)(HStr);
    HRESULT (WINAPI *rt_device)(IDXGIDevice*, IUnknown**);
    bool    ok, has_cursor, no_border;
} g_rt = { .once = INIT_ONCE_STATIC_INIT };

static bool rt_factory(const wchar_t* cls, REFIID iid, void** out) {
    HStr s = NULL;
    *out = NULL;
    if (FAILED(g_rt.str_new(cls, (UINT32)wcslen(cls), &s))) return false;
    HRESULT hr = g_rt.factory(s, iid, out);
    g_rt.str_free(s);
    return SUCCEEDED(hr) && *out;
}

static bool rt_query(void* obj, REFIID iid, void** out) {
    *out = NULL;
    return SUCCEEDED(IUnknown_QueryInterface((IUnknown*)obj, iid, out)) && *out;
}

/* On a thread of its own: the caller's may belong to another kind of COM apartment */
static DWORD WINAPI rt_probe(LPVOID p) {
    (void)p;
    HMODULE rt = LoadLibraryExW(L"combase.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE d3 = LoadLibraryExW(L"d3d11.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!rt || !d3) return 0;
    *(void**)&g_rt.init      = (void*)GetProcAddress(rt, "RoInitialize");
    *(void**)&g_rt.uninit    = (void*)GetProcAddress(rt, "RoUninitialize");
    *(void**)&g_rt.factory   = (void*)GetProcAddress(rt, "RoGetActivationFactory");
    *(void**)&g_rt.str_new   = (void*)GetProcAddress(rt, "WindowsCreateString");
    *(void**)&g_rt.str_free  = (void*)GetProcAddress(rt, "WindowsDeleteString");
    *(void**)&g_rt.rt_device = (void*)GetProcAddress(d3, "CreateDirect3D11DeviceFromDXGIDevice");
    if (!g_rt.init || !g_rt.uninit || !g_rt.factory || !g_rt.str_new || !g_rt.str_free || !g_rt.rt_device) return 0;
    if (FAILED(g_rt.init(1))) return 0;   /* multithreaded */
    RtSesStat*  ss = NULL;
    RtPoolStat* ps = NULL;
    RtInterop*  ii = NULL;
    BYTE yes = 0;
    g_rt.ok = rt_factory(L"Windows.Graphics.Capture.GraphicsCaptureSession", &kIID_SesStatics, (void**)&ss) &&
              SUCCEEDED(ss->v->IsSupported(ss, &yes)) && yes &&
              rt_factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", &kIID_PoolStatics2, (void**)&ps) &&
              rt_factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", &kIID_ItemInterop, (void**)&ii);
    RELEASE(ss);
    RELEASE(ps);
    RELEASE(ii);
    /* Leaving the pointer out came with contract 10 (Windows 10 2004) */
    OSVERSIONINFOW vi;
    memset(&vi, 0, sizeof(vi));
    vi.dwOSVersionInfoSize = sizeof(vi);
    LONG (WINAPI *ver)(OSVERSIONINFOW*) = NULL;
    *(void**)&ver = (void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    g_rt.has_cursor = ver && ver(&vi) == 0 && vi.dwBuildNumber >= 19041u;
    g_rt.no_border  = g_rt.has_cursor && vi.dwBuildNumber >= 20348u;
    g_rt.uninit();
    return 0;
}

static BOOL CALLBACK rt_probe_once(PINIT_ONCE o, PVOID p, PVOID* c) {
    (void)o; (void)p; (void)c;
    char env[8] = "";
    if (GetEnvironmentVariableA("RATA_WGC", env, sizeof(env)) == 1 && env[0] == '0') return TRUE;   /* switched off: PrintWindow */
    HANDLE th = CreateThread(NULL, 0, rt_probe, NULL, 0, NULL);
    if (th) {
        WaitForSingleObject(th, INFINITE);
        CloseHandle(th);
    }
    return TRUE;
}

bool rata_wgc_supported(bool cursor) {
    InitOnceExecuteOnce(&g_rt.once, rt_probe_once, NULL, NULL);
    return g_rt.ok && (cursor || g_rt.has_cursor);
}

bool rata_wgc_borderless(void) { return rata_wgc_supported(false) && g_rt.no_border; }

/* ---- Capture ---------------------------------------------------------------------------- */

#define WGC_HOLD 4   /* pictures waiting for their time, besides the one being shown */
#define WGC_BUFS (WGC_HOLD + 3)

typedef struct Pic {
    RtFrame*         f;       /* keeps the texture from being written again */
    ID3D11Texture2D* tex;
    RtSize           size;
    int64_t          qpc;
    uint32_t         seq;
    bool             whole;   /* what changed since the picture before: everything, */
    int              n_dirty; /* or these */
    RECT             dirty[8];
} Pic;

struct RataWgc {
    const struct OnFrameVt* v;      /* this object is also the handler of the pool's event */
    volatile LONG    refs;
    HWND             hw;
    HMONITOR         hm;
    bool             cursor, own_dev;
    volatile LONG    failed, count;
    HANDLE           stop;
    int64_t          qpf, min_hns;
    ID3D11Device*    dev;
    IUnknown*        rt_dev;
    RtPool*          pool;          /* until the capture thread closes it */
    RtSize           pool_size;
    INT32            fmt;
    CRITICAL_SECTION lock;          /* the pictures */
    bool             closed;
    Pic              cur, held[WGC_HOLD];
    int              n;
    int64_t          want, step;    /* time of the next take, distance between takes */
    int64_t          last, gap;     /* time of the newest picture, usual distance between pictures */
    /* rata_wgc_read */
    ID3D11Texture2D* stage;
    int              stage_w, stage_h;
};

static void pic_free(Pic* p) {
    if (p->tex) ID3D11Texture2D_Release(p->tex);
    RELEASE(p->f);
    memset(p, 0, sizeof(*p));
}

/* Adds an area to what changed */
static void dirty_add(Pic* p, RECT r) {
    if (p->whole || IsRectEmpty(&r)) return;
    if (p->n_dirty == 8) {
        for (int i = 1; i < 8; i++) UnionRect(&p->dirty[0], &p->dirty[0], &p->dirty[i]);
        p->n_dirty = 1;
    }
    p->dirty[p->n_dirty++] = r;
}

static void dirty_read(Pic* p) {
    RtFrame2* f2 = NULL;
    RtRects*  rs = NULL;
    UINT32    n  = 0;
    p->whole = true;
    if (!rt_query(p->f, &kIID_Frame2, (void**)&f2)) return;
    if (SUCCEEDED(f2->v->get_DirtyRegions(f2, &rs)) && rs && SUCCEEDED(rs->v->get_Size(rs, &n)) && n > 0 && n <= 64) {
        p->whole = false;
        for (UINT32 i = 0; i < n; i++) {
            RtRect r;
            if (FAILED(rs->v->GetAt(rs, i, &r))) { p->whole = true; break; }
            RECT q = { r.x, r.y, r.x + r.w, r.y + r.h };
            dirty_add(p, q);
        }
    }
    RELEASE(rs);
    RELEASE(f2);
}

/* `gone` is not going to be shown: what it changed counts for the one after it */
static void dirty_merge(Pic* next, const Pic* gone) {
    if (gone->whole) next->whole = true;
    for (int i = 0; i < gone->n_dirty; i++) dirty_add(next, gone->dirty[i]);
}

static ULONG STDMETHODCALLTYPE wgc_addref(RataWgc* w) { return (ULONG)InterlockedIncrement(&w->refs); }

static ULONG STDMETHODCALLTYPE wgc_release(RataWgc* w) {
    LONG n = InterlockedDecrement(&w->refs);
    if (n > 0) return (ULONG)n;
    if (w->stage) ID3D11Texture2D_Release(w->stage);
    if (w->dev) ID3D11Device_Release(w->dev);
    if (w->stop) CloseHandle(w->stop);
    DeleteCriticalSection(&w->lock);
    free(w);
    return 0;
}

static HRESULT STDMETHODCALLTYPE wgc_query(RataWgc* w, REFIID iid, void** out) {
    if (memcmp(iid, &kIID_Unknown, sizeof(GUID)) && memcmp(iid, &kIID_OnFrame, sizeof(GUID)) && memcmp(iid, &kIID_Agile, sizeof(GUID))) {
        *out = NULL;
        return E_NOINTERFACE;
    }
    *out = w;
    wgc_addref(w);
    return S_OK;
}

/* The window draws about as often as pictures are taken. The screen then shows each of its pictures a little early or
   late, whenever it refreshes; taking them strictly by time would repeat one and skip the next */
static bool in_step(const RataWgc* w) { return w->step > 0 && w->gap * 20 > w->step * 17 && w->gap * 20 < w->step * 28; }

/* Which of the coming takes will show a picture of time t: the first one at or after it */
static int64_t take_of(const RataWgc* w, int64_t t) {
    if (t <= w->want || w->step <= 0) return 0;
    return (t - w->want + w->step - 1) / w->step;
}

/* The caption bar a minimised window shrinks to, still delivered while it comes back */
static bool is_stub(HWND hw, RtSize s) {
    RECT r;
    return IsIconic(hw) || (GetWindowRect(hw, &r) && (int64_t)s.w * s.h * 4 < (int64_t)(r.right - r.left) * (r.bottom - r.top));
}

/* A picture has arrived (thread of the system) */
static HRESULT STDMETHODCALLTYPE wgc_on_frame(RataWgc* w, RtPool* pool, IUnknown* args) {
    (void)args;
    RtFrame* f = NULL;
    while (SUCCEEDED(pool->v->TryGetNextFrame(pool, &f)) && f) {
        Pic p, old;
        memset(&p, 0, sizeof(p));
        memset(&old, 0, sizeof(old));
        p.f = f;
        f = NULL;
        IUnknown* sf = NULL;
        RtDxgi*   ac = NULL;
        INT64     t  = 0;
        bool ok = SUCCEEDED(p.f->v->get_Surface(p.f, &sf)) && sf && rt_query(sf, &kIID_DxgiAccess, (void**)&ac) &&
                  SUCCEEDED(ac->v->GetInterface(ac, &IID_ID3D11Texture2D, (void**)&p.tex)) && p.tex &&
                  SUCCEEDED(p.f->v->get_Time(p.f, &t)) && SUCCEEDED(p.f->v->get_ContentSize(p.f, &p.size));
        RELEASE(ac);
        if (sf) IUnknown_Release(sf);
        if (!ok || (w->hw && is_stub(w->hw, p.size))) { pic_free(&p); continue; }
        dirty_read(&p);
        p.qpc = w->qpf == 10000000 ? t : (int64_t)((double)t * ((double)w->qpf / 1e7));
        RtSize size = p.size;
        D3D11_TEXTURE2D_DESC d;
        ID3D11Texture2D_GetDesc(p.tex, &d);
        if (p.size.w > (INT32)d.Width)  p.size.w = (INT32)d.Width;    /* the window has just grown: the next picture is whole */
        if (p.size.h > (INT32)d.Height) p.size.h = (INT32)d.Height;

        EnterCriticalSection(&w->lock);
        if (w->closed || p.size.w < 1 || p.size.h < 1) {
            old = p;
        } else {
            p.seq = (uint32_t)InterlockedIncrement(&w->count);
            if (w->last) {
                int64_t dt = p.qpc - w->last, most = w->qpf / 10;
                w->gap += ((dt < most ? dt : most) - w->gap) / 16;
            }
            w->last = p.qpc;
            if (w->n > 0 && !in_step(w) && take_of(w, p.qpc) == take_of(w, w->held[w->n - 1].qpc)) {
                old = w->held[--w->n];                                /* nobody will ask for that one any more */
                dirty_merge(&p, &old);
            } else if (w->n == WGC_HOLD) {
                old = w->held[0];
                dirty_merge(&w->held[1], &old);
                memmove(w->held, w->held + 1, (size_t)(--w->n) * sizeof(Pic));
            }
            w->held[w->n++] = p;
        }
        LeaveCriticalSection(&w->lock);
        pic_free(&old);

        if (size.w > 0 && size.h > 0 && (size.w != w->pool_size.w || size.h != w->pool_size.h)) {
            w->pool_size = size;
            if (FAILED(pool->v->Recreate(pool, w->rt_dev, w->fmt, WGC_BUFS, size))) InterlockedExchange(&w->failed, 1);
        }
    }
    return S_OK;
}

static const struct OnFrameVt {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(RataWgc*, REFIID, void**);
    ULONG   (STDMETHODCALLTYPE *AddRef)(RataWgc*);
    ULONG   (STDMETHODCALLTYPE *Release)(RataWgc*);
    HRESULT (STDMETHODCALLTYPE *Invoke)(RataWgc*, RtPool*, IUnknown*);
} kOnFrame = { wgc_query, wgc_addref, wgc_release, wgc_on_frame };

/* One device serves every capture that is read on the CPU */
static ID3D11Device* g_read_dev;
static SRWLOCK       g_read_lock = SRWLOCK_INIT;

static ID3D11Device* read_device(void) {
    AcquireSRWLockExclusive(&g_read_lock);
    if (g_read_dev && FAILED(ID3D11Device_GetDeviceRemovedReason(g_read_dev))) {
        ID3D11Device_Release(g_read_dev);
        g_read_dev = NULL;
    }
    if (!g_read_dev) {
        static const D3D_DRIVER_TYPE kind[2] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
        for (int i = 0; i < 2 && !g_read_dev; i++) {
            if (FAILED(D3D11CreateDevice(NULL, kind[i], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &g_read_dev, NULL, NULL))) g_read_dev = NULL;
        }
    }
    ID3D11Device* d = g_read_dev;
    if (d) ID3D11Device_AddRef(d);
    ReleaseSRWLockExclusive(&g_read_lock);
    return d;
}

static void set_flag(RtSession* s, REFIID iid, BYTE on) {
    RtSessionB* b = NULL;
    if (rt_query(s, iid, (void**)&b)) {
        b->v->put_Flag(b, on);
        b->v->Release(b);
    }
}

static void rt_close(void* obj) {
    RtClosable* c = NULL;
    if (obj && rt_query(obj, &kIID_Closable, (void**)&c)) {
        c->v->Close(c);
        c->v->Release(c);
    }
}

static DWORD WINAPI wgc_thread(LPVOID param) {
    RataWgc*     w  = (RataWgc*)param;
    bool         rt = SUCCEEDED(g_rt.init(1));
    RtInterop*   ii = NULL;
    RtPoolStat*  ps = NULL;
    RtItem*      it = NULL;
    RtSession*   se = NULL;
    IDXGIDevice* dx = NULL;
    IUnknown*    di = NULL;
    RtMulti*     mt = NULL;
    RtToken      tk = { 0 };
    if (!w->dev) w->dev = read_device();
    if (w->dev && rt_query(w->dev, &kIID_Multithread, (void**)&mt)) {   /* the system uses the device from its own threads */
        mt->v->SetProtected(mt, TRUE);
        mt->v->Release(mt);
    }
    bool ok = rt && w->dev && rt_query(w->dev, &kIID_Dxgi, (void**)&dx) && SUCCEEDED(g_rt.rt_device(dx, &di)) && di &&
              rt_query(di, &kIID_RtDevice, (void**)&w->rt_dev) &&
              rt_factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", &kIID_ItemInterop, (void**)&ii) &&
              SUCCEEDED(w->hw ? ii->v->CreateForWindow(ii, w->hw, &kIID_Item, (void**)&it) : ii->v->CreateForMonitor(ii, w->hm, &kIID_Item, (void**)&it)) && it &&
              SUCCEEDED(it->v->get_Size(it, &w->pool_size)) &&
              rt_factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", &kIID_PoolStatics2, (void**)&ps);
    if (ok) {
        if (w->pool_size.w < 1) w->pool_size.w = 1;
        if (w->pool_size.h < 1) w->pool_size.h = 1;
        ok = SUCCEEDED(ps->v->CreateFreeThreaded(ps, w->rt_dev, w->fmt, WGC_BUFS, w->pool_size, &w->pool)) && w->pool &&
             SUCCEEDED(w->pool->v->add_FrameArrived(w->pool, w, &tk)) &&
             SUCCEEDED(w->pool->v->CreateCaptureSession(w->pool, it, &se)) && se;
    }
    if (ok) {
        if (!w->cursor) set_flag(se, &kIID_Session2, 0);
        set_flag(se, &kIID_Session3, 0);                 /* the yellow border; Windows 10 insists on it */
        /* Without this a 144 Hz screen gives 48 pictures a second: the first multiple of its period over 1/60 s */
        RtSessionT* st = NULL;
        if (rt_query(se, &kIID_Session5, (void**)&st)) {
            st->v->put_Min(st, w->min_hns);
            RELEASE(st);
        }
        ok = SUCCEEDED(se->v->StartCapture(se));
    }
    if (ok) WaitForSingleObject(w->stop, INFINITE);
    else    InterlockedExchange(&w->failed, 1);

    if (w->pool && tk.v) w->pool->v->remove_FrameArrived(w->pool, tk);
    rt_close(se);
    rt_close(w->pool);
    RELEASE(se);
    RELEASE(w->pool);
    RELEASE(it);
    RELEASE(ps);
    RELEASE(ii);
    if (di) IUnknown_Release(di);
    if (dx) IDXGIDevice_Release(dx);
    if (w->rt_dev) { IUnknown_Release(w->rt_dev); w->rt_dev = NULL; }
    wgc_release(w);
    if (rt) g_rt.uninit();
    return 0;
}

RataWgc* rata_wgc_open(HWND hw, HMONITOR hm, void* dev, bool cursor, bool hdr, uint32_t fps) {
    if (!rata_wgc_supported(cursor)) return NULL;
    RataWgc* w = (RataWgc*)calloc(1, sizeof(RataWgc));
    if (!w) return NULL;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    w->v       = &kOnFrame;
    w->refs    = 2;
    w->hw      = hw;
    w->hm      = hm;
    w->cursor  = cursor;
    w->fmt     = hdr && dev ? RT_F16 : RT_BGRA;
    w->own_dev = dev == NULL;
    w->qpf     = f.QuadPart;
    w->min_hns = 2500000 / (int64_t)(fps ? fps : 60u);   /* waiting longer loses pictures that come close together */
    w->dev     = (ID3D11Device*)dev;
    if (w->dev) ID3D11Device_AddRef(w->dev);
    InitializeCriticalSection(&w->lock);
    w->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE th = w->stop ? CreateThread(NULL, 0, wgc_thread, w, 0, NULL) : NULL;
    if (!th) {
        w->refs = 1;
        wgc_release(w);
        return NULL;
    }
    CloseHandle(th);
    return w;
}

void rata_wgc_close(RataWgc* w) {
    if (!w) return;
    EnterCriticalSection(&w->lock);
    w->closed = true;
    LeaveCriticalSection(&w->lock);      /* no more pictures after this */
    pic_free(&w->cur);
    while (w->n > 0) pic_free(&w->held[--w->n]);
    SetEvent(w->stop);
    wgc_release(w);
}

bool rata_wgc_failed(RataWgc* w) { return InterlockedCompareExchange(&w->failed, 0, 0) != 0; }

uint32_t rata_wgc_count(RataWgc* w) { return (uint32_t)InterlockedCompareExchange(&w->count, 0, 0); }

bool rata_wgc_take(RataWgc* w, int64_t want, int64_t step, RataWgcPic* out) {
    Pic old[WGC_HOLD + 1];
    int n_old = 0;
    EnterCriticalSection(&w->lock);
    int go = 0;
    while (go < w->n && (want == 0 || w->held[go].qpc <= want)) go++;
    if (want != 0 && w->cur.f && in_step(w)) {
        int64_t tol = step * 3 / 4;
        if (go == 0 && w->n > 0 && w->held[0].qpc <= want + tol) go = 1;
        while (go > 1 && w->held[go - 2].qpc >= want - tol) go--;
    }
    if (go == 0 && !w->cur.f && w->n > 0) go = 1;
    for (int i = 0; i < go; i++) {
        if (w->cur.f) old[n_old++] = w->cur;
        if (i > 0) dirty_merge(&w->held[0], &w->cur);
        w->cur = w->held[0];
        memmove(w->held, w->held + 1, (size_t)(--w->n) * sizeof(Pic));
    }
    w->want = want ? want + step : 0;
    w->step = want ? step : 0;
    LeaveCriticalSection(&w->lock);
    while (n_old > 0) pic_free(&old[--n_old]);
    if (!w->cur.f) return false;
    out->tex = w->cur.tex;
    out->w   = (int)w->cur.size.w;
    out->h   = (int)w->cur.size.h;
    out->qpc = w->cur.qpc;
    out->seq = w->cur.seq;
    out->whole   = w->cur.whole;
    out->n_dirty = w->cur.n_dirty;
    memcpy(out->dirty, w->cur.dirty, sizeof(out->dirty));
    return true;
}

bool rata_wgc_read(RataWgc* w, uint8_t* px) {
    if (!w->own_dev || !w->cur.tex) return false;
    int W = (int)w->cur.size.w, H = (int)w->cur.size.h;
    if (!w->stage || w->stage_w != W || w->stage_h != H) {
        if (w->stage) ID3D11Texture2D_Release(w->stage);
        w->stage = NULL;
        D3D11_TEXTURE2D_DESC d;
        ID3D11Texture2D_GetDesc(w->cur.tex, &d);
        d.Width          = (UINT)W;
        d.Height         = (UINT)H;
        d.Usage          = D3D11_USAGE_STAGING;
        d.BindFlags      = 0;
        d.MiscFlags      = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(w->dev, &d, NULL, &w->stage))) { w->stage = NULL; InterlockedExchange(&w->failed, 1); return false; }
        w->stage_w = W;
        w->stage_h = H;
    }
    ID3D11DeviceContext* ctx = NULL;
    ID3D11Device_GetImmediateContext(w->dev, &ctx);
    D3D11_BOX b = { 0, 0, 0, (UINT)W, (UINT)H, 1 };
    ID3D11DeviceContext_CopySubresourceRegion(ctx, (ID3D11Resource*)w->stage, 0, 0, 0, 0, (ID3D11Resource*)w->cur.tex, 0, &b);
    D3D11_MAPPED_SUBRESOURCE m;
    bool ok = SUCCEEDED(ID3D11DeviceContext_Map(ctx, (ID3D11Resource*)w->stage, 0, D3D11_MAP_READ, 0, &m));
    if (ok) {
        for (int y = 0; y < H; y++) memcpy(px + (size_t)y * (size_t)W * 4u, (const uint8_t*)m.pData + (size_t)y * m.RowPitch, (size_t)W * 4u);
        ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource*)w->stage, 0);
    } else {
        InterlockedExchange(&w->failed, 1);
    }
    ID3D11DeviceContext_Release(ctx);
    return ok;
}
