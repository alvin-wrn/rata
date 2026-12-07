/* RATA Camera: Media Foundation custom media source for the Windows 11 virtual camera.
 *
 * RATA registers a session virtual camera (MFCreateVirtualCamera) whose source is this DLL.
 * The Windows Camera Frame Server loads it (LocalService, session 0) and shares the stream
 * with every app that opens "RATA Camera". Frames come from RATA through the shared section
 * described in rata_vcam_shared.h.
 *
 * COM objects:
 *   class factory -> RcActivate (IMFActivate; attributes forwarded to an inner store)
 *   RcActivate::ActivateObject -> RcSource (IMFMediaSourceEx, IMFGetService, IKsControl)
 *   RcSource::Start -> RcStream (IMFMediaStream2)
 * A worker thread answers pending sample requests whenever RATA publishes a frame (or
 * repeats the last one if RATA stalls, so apps never freeze waiting). */

#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>

#include "vcam/rata_vcam_shared.h"

/* ---- GUIDs not in the toolchain headers (values checked against a camera and the
        Frame Server binaries) -------------------------------------------------------- */
/* RATA_VCAM_CLSID_FMT with Data2 = camera id */
static uint32_t cam_id_from_clsid(REFCLSID c) {
    static const BYTE d4[8] = RATA_VCAM_CLSID_D4;
    if (c->Data1 != RATA_VCAM_CLSID_D1 || c->Data3 != RATA_VCAM_CLSID_D3 || memcmp(c->Data4, d4, 8) != 0) return 0;
    return c->Data2;   /* 0 is never a camera id */
}
static const GUID kAttrStreamCat    = { 0x2939E7B8, 0xA62E, 0x4579, { 0xB6, 0x74, 0xD4, 0x07, 0x3D, 0xFA, 0xBB, 0xBA } }; /* MF_DEVICESTREAM_STREAM_CATEGORY */
static const GUID kAttrStreamId     = { 0x11BD5120, 0xD124, 0x446B, { 0x88, 0xE6, 0x17, 0x06, 0x02, 0x57, 0xFF, 0xF9 } }; /* MF_DEVICESTREAM_STREAM_ID */
static const GUID kAttrFsShared     = { 0x1CB378E9, 0xB279, 0x41D4, { 0xAF, 0x97, 0x34, 0xA2, 0x43, 0xE6, 0x83, 0x20 } }; /* MF_DEVICESTREAM_FRAMESERVER_SHARED */
static const GUID kAttrSourceTypes  = { 0x17145FD1, 0x1B2B, 0x423C, { 0x80, 0x01, 0x2B, 0x68, 0x33, 0xED, 0x35, 0x88 } }; /* MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES */
static const GUID kPinVideoCapture  = { 0xFB6C4281, 0x0353, 0x11D1, { 0x90, 0x5F, 0x00, 0x00, 0xC0, 0xCC, 0x16, 0xBA } }; /* PINNAME_VIDEO_CAPTURE */
static const GUID kIidMediaStream2  = { 0xC5BC37D6, 0x75C7, 0x46A1, { 0xA1, 0x32, 0x81, 0xB5, 0xF7, 0x23, 0xC2, 0x0F } };
static const GUID kGuidNull        = { 0, 0, 0, { 0, 0, 0, 0, 0, 0, 0, 0 } };
static const GUID kIidKsControl     = { 0x28F54685, 0x06FD, 0x11D2, { 0xB2, 0x7A, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } };

static HINSTANCE     g_hinst;
static volatile LONG g_objects;   /* live COM objects */
static volatile LONG g_locks;     /* IClassFactory::LockServer */

static bool guid_eq(REFGUID a, REFGUID b) { return memcmp(a, b, sizeof(GUID)) == 0; }

/* ---- Interfaces declared here (not in the toolchain headers) ----------------------- */
typedef struct RcKsControl RcKsControl;
typedef struct RcKsControlVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(RcKsControl*, REFIID, void**);
    ULONG   (STDMETHODCALLTYPE *AddRef)(RcKsControl*);
    ULONG   (STDMETHODCALLTYPE *Release)(RcKsControl*);
    HRESULT (STDMETHODCALLTYPE *KsProperty)(RcKsControl*, void*, ULONG, void*, ULONG, ULONG*);
    HRESULT (STDMETHODCALLTYPE *KsMethod)(RcKsControl*, void*, ULONG, void*, ULONG, ULONG*);
    HRESULT (STDMETHODCALLTYPE *KsEvent)(RcKsControl*, void*, ULONG, void*, ULONG, ULONG*);
} RcKsControlVtbl;

typedef struct RcStream RcStream;
typedef struct RcStreamVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(RcStream*, REFIID, void**);
    ULONG   (STDMETHODCALLTYPE *AddRef)(RcStream*);
    ULONG   (STDMETHODCALLTYPE *Release)(RcStream*);
    HRESULT (STDMETHODCALLTYPE *GetEvent)(RcStream*, DWORD, IMFMediaEvent**);
    HRESULT (STDMETHODCALLTYPE *BeginGetEvent)(RcStream*, IMFAsyncCallback*, IUnknown*);
    HRESULT (STDMETHODCALLTYPE *EndGetEvent)(RcStream*, IMFAsyncResult*, IMFMediaEvent**);
    HRESULT (STDMETHODCALLTYPE *QueueEvent)(RcStream*, MediaEventType, REFGUID, HRESULT, const PROPVARIANT*);
    HRESULT (STDMETHODCALLTYPE *GetMediaSource)(RcStream*, IMFMediaSource**);
    HRESULT (STDMETHODCALLTYPE *GetStreamDescriptor)(RcStream*, IMFStreamDescriptor**);
    HRESULT (STDMETHODCALLTYPE *RequestSample)(RcStream*, IUnknown*);
    HRESULT (STDMETHODCALLTYPE *SetStreamState)(RcStream*, MF_STREAM_STATE);
    HRESULT (STDMETHODCALLTYPE *GetStreamState)(RcStream*, MF_STREAM_STATE*);
} RcStreamVtbl;

/* ---- Objects ----------------------------------------------------------------------- */
#define MAX_TOKENS 16

typedef struct RcSource {
    const IMFMediaSourceExVtbl* lpVtbl;
    const IMFGetServiceVtbl*    svcVtbl;
    const RcKsControlVtbl*      ksVtbl;
    volatile LONG               ref;
    CRITICAL_SECTION            cs;
    bool                        shut;
    IMFMediaEventQueue*         queue;
    IMFPresentationDescriptor*  pd;
    IMFStreamDescriptor*        sd;
    IMFAttributes*              attrs;
    RcStream*                   stream;
    uint32_t                    w, h, fps_n, fps_d, frame_bytes;
    uint32_t                    cam_id;          /* which Stream node's section to read */
    /* Frames from RATA */
    HANDLE                      map;
    RataVcamHeader*             hdr;
    size_t                      view_bytes;      /* size of the mapped view */
    ULONGLONG                   last_open_try;
    int64_t                     last_seq;
    ULONGLONG                   last_deliver_ms;
    BYTE*                       last_frame;      /* copy of the newest frame (repeats, black) */
    HANDLE                      thread;
    HANDLE                      stop_evt;
} RcSource;

struct RcStream {
    const RcStreamVtbl*  lpVtbl;
    volatile LONG        ref;
    RcSource*            src;       /* strong; released when the source shuts down */
    IMFMediaEventQueue*  queue;
    IMFStreamDescriptor* sd;
    MF_STREAM_STATE      state;
    bool                 shut;
    IUnknown*            tokens[MAX_TOKENS];
    int                  tok_n;     /* pending requests (tokens may be NULL) */
};

typedef struct RcActivate {
    const IMFActivateVtbl* lpVtbl;
    volatile LONG          ref;
    IMFAttributes*         attrs;
    IMFMediaSource*        src;
    uint32_t               cam_id;
} RcActivate;

#define SRC_FROM_SVC(p) ((RcSource*)((char*)(p) - offsetof(RcSource, svcVtbl)))
#define SRC_FROM_KS(p)  ((RcSource*)((char*)(p) - offsetof(RcSource, ksVtbl)))

static void src_report_hr(RcSource* s, HRESULT hr) {
    if (s->hdr && FAILED(hr)) InterlockedExchange((volatile LONG*)&s->hdr->src_last_hr, (LONG)hr);
}

/* ---- Shared section ---------------------------------------------------------------- */

/* Opens RATA's section: the console session first, then the others */
static void src_try_open(RcSource* s) {
    ULONGLONG now = GetTickCount64();
    if (s->hdr && s->hdr->active) return;
    if (now - s->last_open_try < 1000ULL && s->last_open_try != 0) return;
    s->last_open_try = now;
    if (s->hdr) { UnmapViewOfFile(s->hdr); s->hdr = NULL; }
    if (s->map) { CloseHandle(s->map); s->map = NULL; }

    DWORD first = WTSGetActiveConsoleSessionId();
    for (int pass = -1; pass < 64; ++pass) {
        DWORD sid = (pass < 0) ? first : (DWORD)pass;
        if (pass >= 0 && sid == first) continue;
        if (sid == 0xFFFFFFFFu) continue;
        wchar_t name[96];
        wchar_t sec[40];
        swprintf(sec, 40, RATA_VCAM_SECTION_FMT, (unsigned)s->cam_id);
        swprintf(name, 96, L"Session\\%lu\\%ls", (unsigned long)sid, sec);
        HANDLE m = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name);
        if (!m) m = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        if (!m) continue;
        RataVcamHeader* h = (RataVcamHeader*)MapViewOfFile(m, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
        if (!h) h = (RataVcamHeader*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
        MEMORY_BASIC_INFORMATION mbi;
        size_t bytes = (h && VirtualQuery(h, &mbi, sizeof(mbi))) ? mbi.RegionSize : 0;
        if (bytes >= RATA_VCAM_HEADER_SIZE && h->magic == RATA_VCAM_MAGIC && h->version == RATA_VCAM_VERSION && h->active) {
            s->map = m;
            s->hdr = h;
            s->view_bytes = bytes;
            s->last_seq = 0;
            return;
        }
        if (h) UnmapViewOfFile(h);
        CloseHandle(m);
    }
}

/* Header fields the source writes need a writable view; a read-only view skips them */
static bool src_hdr_writable(RcSource* s) {
    MEMORY_BASIC_INFORMATION mbi;
    return s->hdr && VirtualQuery(s->hdr, &mbi, sizeof(mbi)) && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY));
}

static void src_set_streaming(RcSource* s, bool on) {
    if (!src_hdr_writable(s)) return;
    InterlockedExchange((volatile LONG*)&s->hdr->streaming, on ? 1 : 0);
    InterlockedExchange((volatile LONG*)&s->hdr->src_pid, (LONG)GetCurrentProcessId());
}

/* Copies the newest complete frame into last_frame; true when it is a new one */
static bool src_grab_frame(RcSource* s) {
    RataVcamHeader* h = s->hdr;
    if (!h || !h->active || h->width != s->w || h->height != s->h || h->frame_bytes != s->frame_bytes) return false;
    int64_t seq = h->seq;
    if (seq == 0 || seq == s->last_seq) return false;
    int slot = h->latest;
    if (slot < 0 || slot >= RATA_VCAM_SLOTS) return false;
    /* This runs inside a Windows service: never read past the view, whatever the header says */
    uint64_t at = RATA_VCAM_HEADER_SIZE + (uint64_t)slot * *(volatile uint32_t*)&h->slot_stride;
    if (at + s->frame_bytes > s->view_bytes) return false;
    MemoryBarrier();
    int64_t s1 = h->slot_seq[slot];
    const BYTE* px = (const BYTE*)h + (size_t)at;
    memcpy(s->last_frame, px, s->frame_bytes);
    MemoryBarrier();
    int64_t s2 = h->slot_seq[slot];
    if (s1 == 0 || s1 != s2) return false;   /* overwritten while copying: take the next one */
    s->last_seq = s1;
    return true;
}

static void fill_black(BYTE* p, uint32_t w, uint32_t h) {
    memset(p, 16, (size_t)w * h);
    memset(p + (size_t)w * h, 128, (size_t)w * h / 2);
}

/* Builds a sample from last_frame and answers the oldest pending request (under cs) */
static void src_deliver(RcSource* s, bool repeat) {
    RcStream* st = s->stream;
    if (!st || st->tok_n <= 0) return;
    IMFSample* smp = NULL;
    IMFMediaBuffer* buf = NULL;
    HRESULT hr = MFCreateMemoryBuffer(s->frame_bytes, &buf);
    if (SUCCEEDED(hr)) {
        BYTE* dst = NULL;
        hr = IMFMediaBuffer_Lock(buf, &dst, NULL, NULL);
        if (SUCCEEDED(hr)) {
            memcpy(dst, s->last_frame, s->frame_bytes);
            IMFMediaBuffer_Unlock(buf);
            IMFMediaBuffer_SetCurrentLength(buf, s->frame_bytes);
        }
    }
    if (SUCCEEDED(hr)) hr = MFCreateSample(&smp);
    if (SUCCEEDED(hr)) hr = IMFSample_AddBuffer(smp, buf);
    if (SUCCEEDED(hr)) {
        LONGLONG dur = (LONGLONG)(10000000.0 * (double)s->fps_d / (double)(s->fps_n ? s->fps_n : 30));
        IMFSample_SetSampleTime(smp, MFGetSystemTime());
        IMFSample_SetSampleDuration(smp, dur);
        IMFAttributes_SetUINT32((IMFAttributes*)smp, &MFSampleExtension_CleanPoint, 1);
    }
    IUnknown* tok = st->tokens[0];
    memmove(&st->tokens[0], &st->tokens[1], (size_t)(MAX_TOKENS - 1) * sizeof(IUnknown*));
    st->tokens[MAX_TOKENS - 1] = NULL;
    st->tok_n--;
    if (SUCCEEDED(hr) && tok) hr = IMFAttributes_SetUnknown((IMFAttributes*)smp, &MFSampleExtension_Token, tok);
    if (SUCCEEDED(hr)) hr = IMFMediaEventQueue_QueueEventParamUnk(st->queue, MEMediaSample, &kGuidNull, S_OK, (IUnknown*)smp);
    if (tok) IUnknown_Release(tok);
    if (smp) IMFSample_Release(smp);
    if (buf) IMFMediaBuffer_Release(buf);
    s->last_deliver_ms = GetTickCount64();
    if (src_hdr_writable(s)) {
        if (SUCCEEDED(hr)) {
            InterlockedIncrement64((volatile LONG64*)&s->hdr->src_delivered);
            if (repeat) InterlockedIncrement64((volatile LONG64*)&s->hdr->src_repeats);
        } else {
            src_report_hr(s, hr);
        }
    }
}

static DWORD WINAPI src_thread(void* arg) {
    RcSource* s = (RcSource*)arg;
    while (WaitForSingleObject(s->stop_evt, 2) == WAIT_TIMEOUT) {
        EnterCriticalSection(&s->cs);
        if (!s->shut) {
            src_try_open(s);
            RcStream* st = s->stream;
            if (st && st->state == MF_STREAM_STATE_RUNNING && st->tok_n > 0) {
                bool fresh = src_grab_frame(s);
                /* No new frame for two frame periods (RATA stalled or not live): repeat */
                ULONGLONG period = (ULONGLONG)(1000.0 * (double)s->fps_d / (double)(s->fps_n ? s->fps_n : 30));
                bool stale = GetTickCount64() - s->last_deliver_ms >= 2 * period + 1;
                if (fresh || stale) src_deliver(s, !fresh);
            }
        }
        LeaveCriticalSection(&s->cs);
    }
    return 0;
}

/* ---- RcStream ---------------------------------------------------------------------- */
static HRESULT STDMETHODCALLTYPE st_QueryInterface(RcStream* t, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &IID_IUnknown) || guid_eq(riid, &IID_IMFMediaEventGenerator) ||
        guid_eq(riid, &IID_IMFMediaStream) || guid_eq(riid, &kIidMediaStream2)) {
        *ppv = t;
        InterlockedIncrement(&t->ref);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE st_AddRef(RcStream* t) { return (ULONG)InterlockedIncrement(&t->ref); }
static ULONG STDMETHODCALLTYPE st_Release(RcStream* t) {
    LONG r = InterlockedDecrement(&t->ref);
    if (r == 0) {
        for (int i = 0; i < MAX_TOKENS; ++i) if (t->tokens[i]) IUnknown_Release(t->tokens[i]);
        if (t->queue) IMFMediaEventQueue_Release(t->queue);
        if (t->sd) IMFStreamDescriptor_Release(t->sd);
        HeapFree(GetProcessHeap(), 0, t);
        InterlockedDecrement(&g_objects);
    }
    return (ULONG)r;
}
static HRESULT STDMETHODCALLTYPE st_GetEvent(RcStream* t, DWORD fl, IMFMediaEvent** e) {
    IMFMediaEventQueue* q = NULL;
    if (t->src) EnterCriticalSection(&t->src->cs);
    if (!t->shut) { q = t->queue; IMFMediaEventQueue_AddRef(q); }
    if (t->src) LeaveCriticalSection(&t->src->cs);
    if (!q) return MF_E_SHUTDOWN;
    HRESULT hr = IMFMediaEventQueue_GetEvent(q, fl, e);   /* may block: outside the lock */
    IMFMediaEventQueue_Release(q);
    return hr;
}
static HRESULT STDMETHODCALLTYPE st_BeginGetEvent(RcStream* t, IMFAsyncCallback* cb, IUnknown* st) {
    return t->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_BeginGetEvent(t->queue, cb, st);
}
static HRESULT STDMETHODCALLTYPE st_EndGetEvent(RcStream* t, IMFAsyncResult* r, IMFMediaEvent** e) {
    return t->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_EndGetEvent(t->queue, r, e);
}
static HRESULT STDMETHODCALLTYPE st_QueueEvent(RcStream* t, MediaEventType met, REFGUID ext, HRESULT hrs, const PROPVARIANT* v) {
    return t->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_QueueEventParamVar(t->queue, met, ext, hrs, v);
}
static HRESULT STDMETHODCALLTYPE st_GetMediaSource(RcStream* t, IMFMediaSource** out) {
    if (!out) return E_POINTER;
    if (t->shut || !t->src) return MF_E_SHUTDOWN;
    *out = (IMFMediaSource*)t->src;
    IMFMediaSource_AddRef(*out);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE st_GetStreamDescriptor(RcStream* t, IMFStreamDescriptor** out) {
    if (!out) return E_POINTER;
    if (t->shut) return MF_E_SHUTDOWN;
    *out = t->sd;
    IMFStreamDescriptor_AddRef(*out);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE st_RequestSample(RcStream* t, IUnknown* token) {
    RcSource* s = t->src;
    if (!s) return MF_E_SHUTDOWN;
    HRESULT hr = S_OK;
    EnterCriticalSection(&s->cs);
    if (t->shut || s->shut)                          hr = MF_E_SHUTDOWN;
    else if (t->state != MF_STREAM_STATE_RUNNING)    hr = MF_E_MEDIA_SOURCE_WRONGSTATE;
    else if (t->tok_n >= MAX_TOKENS)                 hr = MF_E_SAMPLEALLOCATOR_EMPTY;
    else {
        if (token) IUnknown_AddRef(token);
        t->tokens[t->tok_n++] = token;
        if (src_hdr_writable(s)) InterlockedIncrement64((volatile LONG64*)&s->hdr->src_requests);
    }
    if (FAILED(hr)) src_report_hr(s, hr);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE st_SetStreamState(RcStream* t, MF_STREAM_STATE v) {
    RcSource* s = t->src;
    if (!s) return MF_E_SHUTDOWN;
    EnterCriticalSection(&s->cs);
    HRESULT hr = S_OK;
    if (t->shut) hr = MF_E_SHUTDOWN;
    else if (v != MF_STREAM_STATE_STOPPED && v != MF_STREAM_STATE_PAUSED && v != MF_STREAM_STATE_RUNNING) hr = E_INVALIDARG;
    else {
        t->state = v;
        src_set_streaming(s, v == MF_STREAM_STATE_RUNNING);
    }
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE st_GetStreamState(RcStream* t, MF_STREAM_STATE* v) {
    if (!v) return E_POINTER;
    if (t->shut) return MF_E_SHUTDOWN;
    *v = t->state;
    return S_OK;
}

static const RcStreamVtbl kStreamVtbl = {
    st_QueryInterface, st_AddRef, st_Release, st_GetEvent, st_BeginGetEvent, st_EndGetEvent, st_QueueEvent,
    st_GetMediaSource, st_GetStreamDescriptor, st_RequestSample, st_SetStreamState, st_GetStreamState
};

/* ---- RcSource: IMFMediaSourceEx ---------------------------------------------------- */
static HRESULT STDMETHODCALLTYPE src_QueryInterface(IMFMediaSourceEx* p, REFIID riid, void** ppv) {
    RcSource* s = (RcSource*)p;
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &IID_IUnknown) || guid_eq(riid, &IID_IMFMediaEventGenerator) ||
        guid_eq(riid, &IID_IMFMediaSource) || guid_eq(riid, &IID_IMFMediaSourceEx)) *ppv = &s->lpVtbl;
    else if (guid_eq(riid, &IID_IMFGetService)) *ppv = &s->svcVtbl;
    else if (guid_eq(riid, &kIidKsControl))     *ppv = &s->ksVtbl;
    else { *ppv = NULL; return E_NOINTERFACE; }
    InterlockedIncrement(&s->ref);
    return S_OK;
}
static ULONG STDMETHODCALLTYPE src_AddRef(IMFMediaSourceEx* p) { return (ULONG)InterlockedIncrement(&((RcSource*)p)->ref); }

static void src_shutdown_locked(RcSource* s);

static ULONG STDMETHODCALLTYPE src_Release(IMFMediaSourceEx* p) {
    RcSource* s = (RcSource*)p;
    LONG r = InterlockedDecrement(&s->ref);
    if (r == 0) {
        EnterCriticalSection(&s->cs);
        src_shutdown_locked(s);
        LeaveCriticalSection(&s->cs);
        if (s->thread) { SetEvent(s->stop_evt); WaitForSingleObject(s->thread, INFINITE); CloseHandle(s->thread); }
        if (s->stop_evt) CloseHandle(s->stop_evt);
        if (s->hdr) UnmapViewOfFile(s->hdr);
        if (s->map) CloseHandle(s->map);
        if (s->last_frame) HeapFree(GetProcessHeap(), 0, s->last_frame);
        DeleteCriticalSection(&s->cs);
        HeapFree(GetProcessHeap(), 0, s);
        MFShutdown();
        InterlockedDecrement(&g_objects);
    }
    return (ULONG)r;
}
static HRESULT STDMETHODCALLTYPE src_GetEvent(IMFMediaSourceEx* p, DWORD fl, IMFMediaEvent** e) {
    RcSource* s = (RcSource*)p;
    IMFMediaEventQueue* q = NULL;
    EnterCriticalSection(&s->cs);
    if (!s->shut) { q = s->queue; IMFMediaEventQueue_AddRef(q); }
    LeaveCriticalSection(&s->cs);
    if (!q) return MF_E_SHUTDOWN;
    HRESULT hr = IMFMediaEventQueue_GetEvent(q, fl, e);
    IMFMediaEventQueue_Release(q);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_BeginGetEvent(IMFMediaSourceEx* p, IMFAsyncCallback* cb, IUnknown* st) {
    RcSource* s = (RcSource*)p;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_BeginGetEvent(s->queue, cb, st);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_EndGetEvent(IMFMediaSourceEx* p, IMFAsyncResult* r, IMFMediaEvent** e) {
    RcSource* s = (RcSource*)p;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_EndGetEvent(s->queue, r, e);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_QueueEvent(IMFMediaSourceEx* p, MediaEventType met, REFGUID ext, HRESULT hrs, const PROPVARIANT* v) {
    RcSource* s = (RcSource*)p;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : IMFMediaEventQueue_QueueEventParamVar(s->queue, met, ext, hrs, v);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_GetCharacteristics(IMFMediaSourceEx* p, DWORD* c) {
    if (!c) return E_POINTER;
    if (((RcSource*)p)->shut) return MF_E_SHUTDOWN;
    *c = MFMEDIASOURCE_IS_LIVE;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE src_CreatePresentationDescriptor(IMFMediaSourceEx* p, IMFPresentationDescriptor** out) {
    RcSource* s = (RcSource*)p;
    if (!out) return E_POINTER;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : IMFPresentationDescriptor_Clone(s->pd, out);
    LeaveCriticalSection(&s->cs);
    return hr;
}

static HRESULT stream_create(RcSource* s, RcStream** out) {
    RcStream* t = (RcStream*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(RcStream));
    if (!t) return E_OUTOFMEMORY;
    t->lpVtbl = &kStreamVtbl;
    t->ref    = 1;
    t->state  = MF_STREAM_STATE_STOPPED;
    HRESULT hr = MFCreateEventQueue(&t->queue);
    if (FAILED(hr)) { HeapFree(GetProcessHeap(), 0, t); return hr; }
    t->sd = s->sd;
    IMFStreamDescriptor_AddRef(t->sd);
    t->src = s;
    IMFMediaSourceEx_AddRef((IMFMediaSourceEx*)s);
    InterlockedIncrement(&g_objects);
    *out = t;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE src_Start(IMFMediaSourceEx* p, IMFPresentationDescriptor* pd, const GUID* fmt, const PROPVARIANT* start) {
    RcSource* s = (RcSource*)p;
    if (!pd || !start) return E_INVALIDARG;
    if (fmt && !guid_eq(fmt, &kGuidNull)) return MF_E_UNSUPPORTED_TIME_FORMAT;
    if (start->vt != VT_EMPTY && start->vt != VT_I8) return MF_E_UNSUPPORTED_TIME_FORMAT;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : S_OK;
    BOOL selected = FALSE;
    IMFStreamDescriptor* sd = NULL;
    if (SUCCEEDED(hr)) hr = IMFPresentationDescriptor_GetStreamDescriptorByIndex(pd, 0, &selected, &sd);
    if (sd) IMFStreamDescriptor_Release(sd);
    if (SUCCEEDED(hr) && selected) {
        bool is_new = (s->stream == NULL);
        if (is_new) hr = stream_create(s, &s->stream);
        if (SUCCEEDED(hr)) {
            hr = IMFMediaEventQueue_QueueEventParamUnk(s->queue, is_new ? MENewStream : MEUpdatedStream,
                                                       &kGuidNull, S_OK, (IUnknown*)s->stream);
        }
        if (SUCCEEDED(hr)) {
            s->stream->state = MF_STREAM_STATE_RUNNING;
            s->last_deliver_ms = 0;
            src_set_streaming(s, true);
            hr = IMFMediaEventQueue_QueueEventParamVar(s->stream->queue, MEStreamStarted, &kGuidNull, S_OK, start);
        }
    }
    if (SUCCEEDED(hr)) hr = IMFMediaEventQueue_QueueEventParamVar(s->queue, MESourceStarted, &kGuidNull, S_OK, start);
    src_report_hr(s, hr);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_Stop(IMFMediaSourceEx* p) {
    RcSource* s = (RcSource*)p;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : S_OK;
    if (SUCCEEDED(hr) && s->stream) {
        RcStream* t = s->stream;
        t->state = MF_STREAM_STATE_STOPPED;
        for (int i = 0; i < MAX_TOKENS; ++i) if (t->tokens[i]) { IUnknown_Release(t->tokens[i]); t->tokens[i] = NULL; }
        t->tok_n = 0;
        src_set_streaming(s, false);
        hr = IMFMediaEventQueue_QueueEventParamVar(t->queue, MEStreamStopped, &kGuidNull, S_OK, NULL);
    }
    if (SUCCEEDED(hr)) hr = IMFMediaEventQueue_QueueEventParamVar(s->queue, MESourceStopped, &kGuidNull, S_OK, NULL);
    LeaveCriticalSection(&s->cs);
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_Pause(IMFMediaSourceEx* p) {
    return ((RcSource*)p)->shut ? MF_E_SHUTDOWN : MF_E_INVALID_STATE_TRANSITION;   /* live source */
}

/* Shuts the queues down and breaks the source <-> stream cycle (cs held) */
static void src_shutdown_locked(RcSource* s) {
    if (s->shut) return;
    s->shut = true;
    src_set_streaming(s, false);
    RcStream* t = s->stream;
    s->stream = NULL;
    if (t) {
        t->shut = true;
        if (t->queue) IMFMediaEventQueue_Shutdown(t->queue);
        RcSource* back = t->src;
        t->src = NULL;
        st_Release(t);
        /* The stream's reference to the source is dropped by the caller's own Release
           path; here only the counter is balanced (we hold cs, so no free can happen). */
        if (back) InterlockedDecrement(&back->ref);
    }
    if (s->queue) { IMFMediaEventQueue_Shutdown(s->queue); IMFMediaEventQueue_Release(s->queue); s->queue = NULL; }
    if (s->pd)    { IMFPresentationDescriptor_Release(s->pd); s->pd = NULL; }
    if (s->sd)    { IMFStreamDescriptor_Release(s->sd); s->sd = NULL; }
    if (s->attrs) { IMFAttributes_Release(s->attrs); s->attrs = NULL; }
}
static HRESULT STDMETHODCALLTYPE src_Shutdown(IMFMediaSourceEx* p) {
    RcSource* s = (RcSource*)p;
    EnterCriticalSection(&s->cs);
    HRESULT hr = s->shut ? MF_E_SHUTDOWN : S_OK;
    src_shutdown_locked(s);
    LeaveCriticalSection(&s->cs);
    if (s->thread) { SetEvent(s->stop_evt); WaitForSingleObject(s->thread, INFINITE); CloseHandle(s->thread); s->thread = NULL; }
    return hr;
}
static HRESULT STDMETHODCALLTYPE src_GetSourceAttributes(IMFMediaSourceEx* p, IMFAttributes** out) {
    RcSource* s = (RcSource*)p;
    if (!out) return E_POINTER;
    if (s->shut) return MF_E_SHUTDOWN;
    *out = s->attrs;
    IMFAttributes_AddRef(*out);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE src_GetStreamAttributes(IMFMediaSourceEx* p, DWORD id, IMFAttributes** out) {
    RcSource* s = (RcSource*)p;
    if (!out) return E_POINTER;
    if (s->shut) return MF_E_SHUTDOWN;
    if (id != 0) return MF_E_INVALIDSTREAMNUMBER;
    return IMFStreamDescriptor_QueryInterface(s->sd, &IID_IMFAttributes, (void**)out);
}
static HRESULT STDMETHODCALLTYPE src_SetD3DManager(IMFMediaSourceEx* p, IUnknown* m) {
    (void)m;
    return ((RcSource*)p)->shut ? MF_E_SHUTDOWN : S_OK;   /* system-memory samples only */
}

static const IMFMediaSourceExVtbl kSourceVtbl = {
    src_QueryInterface, src_AddRef, src_Release,
    src_GetEvent, src_BeginGetEvent, src_EndGetEvent, src_QueueEvent,
    src_GetCharacteristics, src_CreatePresentationDescriptor, src_Start, src_Stop, src_Pause, src_Shutdown,
    src_GetSourceAttributes, src_GetStreamAttributes, src_SetD3DManager
};

/* ---- RcSource: IMFGetService / IKsControl ------------------------------------------- */
static HRESULT STDMETHODCALLTYPE svc_QueryInterface(IMFGetService* p, REFIID riid, void** ppv) { return src_QueryInterface((IMFMediaSourceEx*)SRC_FROM_SVC(p), riid, ppv); }
static ULONG   STDMETHODCALLTYPE svc_AddRef(IMFGetService* p)  { return src_AddRef((IMFMediaSourceEx*)SRC_FROM_SVC(p)); }
static ULONG   STDMETHODCALLTYPE svc_Release(IMFGetService* p) { return src_Release((IMFMediaSourceEx*)SRC_FROM_SVC(p)); }
static HRESULT STDMETHODCALLTYPE svc_GetService(IMFGetService* p, REFGUID svc, REFIID riid, void** ppv) {
    (void)p; (void)svc; (void)riid;
    if (ppv) *ppv = NULL;
    return MF_E_UNSUPPORTED_SERVICE;
}
static const IMFGetServiceVtbl kSvcVtbl = { svc_QueryInterface, svc_AddRef, svc_Release, svc_GetService };

static HRESULT STDMETHODCALLTYPE ks_QueryInterface(RcKsControl* p, REFIID riid, void** ppv) { return src_QueryInterface((IMFMediaSourceEx*)SRC_FROM_KS(p), riid, ppv); }
static ULONG   STDMETHODCALLTYPE ks_AddRef(RcKsControl* p)  { return src_AddRef((IMFMediaSourceEx*)SRC_FROM_KS(p)); }
static ULONG   STDMETHODCALLTYPE ks_Release(RcKsControl* p) { return src_Release((IMFMediaSourceEx*)SRC_FROM_KS(p)); }
static HRESULT STDMETHODCALLTYPE ks_Unsupported(RcKsControl* p, void* a, ULONG b, void* c, ULONG d, ULONG* e) {
    (void)p; (void)a; (void)b; (void)c; (void)d;
    if (e) *e = 0;
    return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);   /* no camera controls */
}
static const RcKsControlVtbl kKsVtbl = { ks_QueryInterface, ks_AddRef, ks_Release, ks_Unsupported, ks_Unsupported, ks_Unsupported };

/* ---- Source creation ----------------------------------------------------------------- */
static HRESULT source_create(uint32_t cam_id, IMFMediaSource** out) {
    RcSource* s = (RcSource*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(RcSource));
    if (!s) return E_OUTOFMEMORY;
    s->lpVtbl  = &kSourceVtbl;
    s->svcVtbl = &kSvcVtbl;
    s->ksVtbl  = &kKsVtbl;
    s->ref     = 1;
    s->cam_id  = cam_id;
    InitializeCriticalSection(&s->cs);
    MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    InterlockedIncrement(&g_objects);

    /* Format: what RATA publishes, else 1280x720 at 30 fps until it goes live */
    s->w = 1280; s->h = 720; s->fps_n = 30; s->fps_d = 1;
    src_try_open(s);
    if (s->hdr && s->hdr->width >= 64 && s->hdr->height >= 64 && s->hdr->width <= RATA_VCAM_MAX_W &&
        s->hdr->height <= RATA_VCAM_MAX_H && s->hdr->fps_num && s->hdr->fps_den) {
        s->w = s->hdr->width & ~1u; s->h = s->hdr->height & ~1u;
        s->fps_n = s->hdr->fps_num;   s->fps_d = s->hdr->fps_den;
    }
    s->frame_bytes = s->w * s->h * 3u / 2u;
    s->last_frame  = (BYTE*)HeapAlloc(GetProcessHeap(), 0, s->frame_bytes);
    HRESULT hr = s->last_frame ? S_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) fill_black(s->last_frame, s->w, s->h);

    IMFMediaType* mt = NULL;
    IMFMediaTypeHandler* th = NULL;
    if (SUCCEEDED(hr)) hr = MFCreateEventQueue(&s->queue);
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&s->attrs, 2);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&mt);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_SIZE, ((UINT64)s->w << 32) | s->h);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_RATE, ((UINT64)s->fps_n << 32) | s->fps_d);
        IMFMediaType_SetUINT64(mt, &MF_MT_PIXEL_ASPECT_RATIO, ((UINT64)1 << 32) | 1);
        IMFMediaType_SetUINT32(mt, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        IMFMediaType_SetUINT32(mt, &MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
        IMFMediaType_SetUINT32(mt, &MF_MT_FIXED_SIZE_SAMPLES, 1);
        IMFMediaType_SetUINT32(mt, &MF_MT_SAMPLE_SIZE, s->frame_bytes);
        IMFMediaType_SetUINT32(mt, &MF_MT_DEFAULT_STRIDE, s->w);
        IMFMediaType_SetUINT32(mt, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        IMFMediaType_SetUINT32(mt, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        hr = MFCreateStreamDescriptor(0, 1, &mt, &s->sd);
    }
    if (SUCCEEDED(hr)) hr = IMFStreamDescriptor_GetMediaTypeHandler(s->sd, &th);
    if (SUCCEEDED(hr)) hr = IMFMediaTypeHandler_SetCurrentMediaType(th, mt);
    if (SUCCEEDED(hr)) {
        IMFAttributes* sa = (IMFAttributes*)s->sd;
        IMFAttributes_SetGUID(sa, &kAttrStreamCat, &kPinVideoCapture);
        IMFAttributes_SetUINT32(sa, &kAttrStreamId, 0);
        IMFAttributes_SetUINT32(sa, &kAttrFsShared, 1);
        IMFAttributes_SetUINT32(sa, &kAttrSourceTypes, 1);   /* MFFrameSourceTypes_Color */
        hr = MFCreatePresentationDescriptor(1, &s->sd, &s->pd);
    }
    if (SUCCEEDED(hr)) hr = IMFPresentationDescriptor_SelectStream(s->pd, 0);
    if (th) IMFMediaTypeHandler_Release(th);
    if (mt) IMFMediaType_Release(mt);
    if (SUCCEEDED(hr)) {
        s->stop_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
        s->thread   = s->stop_evt ? CreateThread(NULL, 0, src_thread, s, 0, NULL) : NULL;
        if (!s->thread) hr = E_FAIL;
    }
    if (FAILED(hr)) {
        src_Release((IMFMediaSourceEx*)s);
        return hr;
    }
    *out = (IMFMediaSource*)s;
    return S_OK;
}

/* ---- RcActivate ---------------------------------------------------------------------- */
#define ACT(p) ((RcActivate*)(p))
#define A(p)   (ACT(p)->attrs)

static HRESULT STDMETHODCALLTYPE act_QueryInterface(IMFActivate* p, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &IID_IUnknown) || guid_eq(riid, &IID_IMFAttributes) || guid_eq(riid, &IID_IMFActivate)) {
        *ppv = p;
        InterlockedIncrement(&ACT(p)->ref);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE act_AddRef(IMFActivate* p) { return (ULONG)InterlockedIncrement(&ACT(p)->ref); }
static ULONG STDMETHODCALLTYPE act_Release(IMFActivate* p) {
    LONG r = InterlockedDecrement(&ACT(p)->ref);
    if (r == 0) {
        if (ACT(p)->src) IMFMediaSource_Release(ACT(p)->src);
        if (ACT(p)->attrs) IMFAttributes_Release(ACT(p)->attrs);
        HeapFree(GetProcessHeap(), 0, p);
        InterlockedDecrement(&g_objects);
    }
    return (ULONG)r;
}
/* IMFAttributes, forwarded to the inner store */
static HRESULT STDMETHODCALLTYPE act_GetItem(IMFActivate* p, REFGUID k, PROPVARIANT* v) { return IMFAttributes_GetItem(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetItemType(IMFActivate* p, REFGUID k, MF_ATTRIBUTE_TYPE* t) { return IMFAttributes_GetItemType(A(p), k, t); }
static HRESULT STDMETHODCALLTYPE act_CompareItem(IMFActivate* p, REFGUID k, REFPROPVARIANT v, BOOL* r) { return IMFAttributes_CompareItem(A(p), k, v, r); }
static HRESULT STDMETHODCALLTYPE act_Compare(IMFActivate* p, IMFAttributes* t, MF_ATTRIBUTES_MATCH_TYPE m, BOOL* r) { return IMFAttributes_Compare(A(p), t, m, r); }
static HRESULT STDMETHODCALLTYPE act_GetUINT32(IMFActivate* p, REFGUID k, UINT32* v) { return IMFAttributes_GetUINT32(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetUINT64(IMFActivate* p, REFGUID k, UINT64* v) { return IMFAttributes_GetUINT64(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetDouble(IMFActivate* p, REFGUID k, double* v) { return IMFAttributes_GetDouble(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetGUID(IMFActivate* p, REFGUID k, GUID* v) { return IMFAttributes_GetGUID(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetStringLength(IMFActivate* p, REFGUID k, UINT32* v) { return IMFAttributes_GetStringLength(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetString(IMFActivate* p, REFGUID k, LPWSTR v, UINT32 n, UINT32* l) { return IMFAttributes_GetString(A(p), k, v, n, l); }
static HRESULT STDMETHODCALLTYPE act_GetAllocatedString(IMFActivate* p, REFGUID k, LPWSTR* v, UINT32* l) { return IMFAttributes_GetAllocatedString(A(p), k, v, l); }
static HRESULT STDMETHODCALLTYPE act_GetBlobSize(IMFActivate* p, REFGUID k, UINT32* v) { return IMFAttributes_GetBlobSize(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_GetBlob(IMFActivate* p, REFGUID k, UINT8* v, UINT32 n, UINT32* l) { return IMFAttributes_GetBlob(A(p), k, v, n, l); }
static HRESULT STDMETHODCALLTYPE act_GetAllocatedBlob(IMFActivate* p, REFGUID k, UINT8** v, UINT32* l) { return IMFAttributes_GetAllocatedBlob(A(p), k, v, l); }
static HRESULT STDMETHODCALLTYPE act_GetUnknown(IMFActivate* p, REFGUID k, REFIID r, LPVOID* v) { return IMFAttributes_GetUnknown(A(p), k, r, v); }
static HRESULT STDMETHODCALLTYPE act_SetItem(IMFActivate* p, REFGUID k, REFPROPVARIANT v) { return IMFAttributes_SetItem(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_DeleteItem(IMFActivate* p, REFGUID k) { return IMFAttributes_DeleteItem(A(p), k); }
static HRESULT STDMETHODCALLTYPE act_DeleteAllItems(IMFActivate* p) { return IMFAttributes_DeleteAllItems(A(p)); }
static HRESULT STDMETHODCALLTYPE act_SetUINT32(IMFActivate* p, REFGUID k, UINT32 v) { return IMFAttributes_SetUINT32(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_SetUINT64(IMFActivate* p, REFGUID k, UINT64 v) { return IMFAttributes_SetUINT64(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_SetDouble(IMFActivate* p, REFGUID k, double v) { return IMFAttributes_SetDouble(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_SetGUID(IMFActivate* p, REFGUID k, REFGUID v) { return IMFAttributes_SetGUID(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_SetString(IMFActivate* p, REFGUID k, LPCWSTR v) { return IMFAttributes_SetString(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_SetBlob(IMFActivate* p, REFGUID k, const UINT8* v, UINT32 n) { return IMFAttributes_SetBlob(A(p), k, v, n); }
static HRESULT STDMETHODCALLTYPE act_SetUnknown(IMFActivate* p, REFGUID k, IUnknown* v) { return IMFAttributes_SetUnknown(A(p), k, v); }
static HRESULT STDMETHODCALLTYPE act_LockStore(IMFActivate* p) { return IMFAttributes_LockStore(A(p)); }
static HRESULT STDMETHODCALLTYPE act_UnlockStore(IMFActivate* p) { return IMFAttributes_UnlockStore(A(p)); }
static HRESULT STDMETHODCALLTYPE act_GetCount(IMFActivate* p, UINT32* n) { return IMFAttributes_GetCount(A(p), n); }
static HRESULT STDMETHODCALLTYPE act_GetItemByIndex(IMFActivate* p, UINT32 i, GUID* k, PROPVARIANT* v) { return IMFAttributes_GetItemByIndex(A(p), i, k, v); }
static HRESULT STDMETHODCALLTYPE act_CopyAllItems(IMFActivate* p, IMFAttributes* d) { return IMFAttributes_CopyAllItems(A(p), d); }

static HRESULT STDMETHODCALLTYPE act_ActivateObject(IMFActivate* p, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (!ACT(p)->src) {
        HRESULT hr = source_create(ACT(p)->cam_id, &ACT(p)->src);
        if (FAILED(hr)) return hr;
    }
    return IMFMediaSource_QueryInterface(ACT(p)->src, riid, ppv);
}
static HRESULT STDMETHODCALLTYPE act_ShutdownObject(IMFActivate* p) {
    if (ACT(p)->src) {
        IMFMediaSource_Shutdown(ACT(p)->src);
        IMFMediaSource_Release(ACT(p)->src);
        ACT(p)->src = NULL;
    }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE act_DetachObject(IMFActivate* p) {
    if (ACT(p)->src) { IMFMediaSource_Release(ACT(p)->src); ACT(p)->src = NULL; }
    return S_OK;
}

static const IMFActivateVtbl kActivateVtbl = {
    act_QueryInterface, act_AddRef, act_Release,
    act_GetItem, act_GetItemType, act_CompareItem, act_Compare, act_GetUINT32, act_GetUINT64, act_GetDouble,
    act_GetGUID, act_GetStringLength, act_GetString, act_GetAllocatedString, act_GetBlobSize, act_GetBlob,
    act_GetAllocatedBlob, act_GetUnknown, act_SetItem, act_DeleteItem, act_DeleteAllItems, act_SetUINT32,
    act_SetUINT64, act_SetDouble, act_SetGUID, act_SetString, act_SetBlob, act_SetUnknown, act_LockStore,
    act_UnlockStore, act_GetCount, act_GetItemByIndex, act_CopyAllItems,
    act_ActivateObject, act_ShutdownObject, act_DetachObject
};

static HRESULT activate_create(uint32_t cam_id, REFIID riid, void** ppv) {
    RcActivate* a = (RcActivate*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(RcActivate));
    if (!a) return E_OUTOFMEMORY;
    a->lpVtbl = &kActivateVtbl;
    a->ref    = 1;
    a->cam_id = cam_id;
    HRESULT hr = MFCreateAttributes(&a->attrs, 4);
    if (FAILED(hr)) { HeapFree(GetProcessHeap(), 0, a); return hr; }
    InterlockedIncrement(&g_objects);
    hr = act_QueryInterface((IMFActivate*)a, riid, ppv);
    act_Release((IMFActivate*)a);
    return hr;
}

/* ---- Class factory and DLL exports --------------------------------------------------- */
/* One factory per request, carrying the camera id taken from the CLSID */
typedef struct RcFactory {
    const IClassFactoryVtbl* lpVtbl;
    volatile LONG            ref;
    uint32_t                 cam_id;
} RcFactory;
#define CF(p) ((RcFactory*)(p))

static HRESULT STDMETHODCALLTYPE cf_QueryInterface(IClassFactory* p, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &IID_IUnknown) || guid_eq(riid, &IID_IClassFactory)) {
        InterlockedIncrement(&CF(p)->ref);
        *ppv = p;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE cf_AddRef(IClassFactory* p) { return (ULONG)InterlockedIncrement(&CF(p)->ref); }
static ULONG STDMETHODCALLTYPE cf_Release(IClassFactory* p) {
    LONG r = InterlockedDecrement(&CF(p)->ref);
    if (r == 0) {
        HeapFree(GetProcessHeap(), 0, p);
        InterlockedDecrement(&g_objects);
    }
    return (ULONG)r;
}
static HRESULT STDMETHODCALLTYPE cf_CreateInstance(IClassFactory* p, IUnknown* outer, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return activate_create(CF(p)->cam_id, riid, ppv);
}
static HRESULT STDMETHODCALLTYPE cf_LockServer(IClassFactory* p, BOOL lock) {
    (void)p;
    if (lock) InterlockedIncrement(&g_locks); else InterlockedDecrement(&g_locks);
    return S_OK;
}
static const IClassFactoryVtbl kFactoryVtbl = { cf_QueryInterface, cf_AddRef, cf_Release, cf_CreateInstance, cf_LockServer };

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID res) {
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hinst = h;
        DisableThreadLibraryCalls(h);
    }
    return TRUE;
}

__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    uint32_t id = cam_id_from_clsid(clsid);
    if (id == 0) return CLASS_E_CLASSNOTAVAILABLE;
    RcFactory* f = (RcFactory*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(RcFactory));
    if (!f) return E_OUTOFMEMORY;
    f->lpVtbl = &kFactoryVtbl;
    f->ref    = 1;
    f->cam_id = id;
    InterlockedIncrement(&g_objects);
    HRESULT hr = cf_QueryInterface((IClassFactory*)f, riid, ppv);
    cf_Release((IClassFactory*)f);
    return hr;
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void) {
    return (g_objects == 0 && g_locks == 0) ? S_OK : S_FALSE;
}

/* Registration is written by rata.exe (--reg-cam / --unreg-cam), one CLSID per camera */