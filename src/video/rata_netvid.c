#define COBJMACROS
#include "video/rata_netvid.h"
#include "net/rata_remote.h"
#include "net/rata_share.h"
#include "stream/rata_videnc.h"
#include "video/rata_screen.h"
#include "common/rata_tables.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <stdlib.h>
#include <string.h>

static const GUID kClsidH264Dec = { 0x62ce7e72, 0x4c71, 0x4d20, { 0xb1, 0x5d, 0x45, 0x28, 0x31, 0xa8, 0x7d, 0x9d } };
static const GUID kLowLatency   = { 0x9c27891a, 0xed7a, 0x40e1, { 0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee } };

/* ---- decoder --------------------------------------------------------------------------- */

struct RataH264 {
    IMFTransform* mft;
    uint32_t      w, h;                    /* of the picture */
    uint32_t      bh;                      /* lines of the buffer: whole blocks */
    int           stride;
    DWORD         out_size;
    bool          provides;
};

static bool dec_type(RataH264* d)
{
    for (DWORD i = 0;; ++i) {
        IMFMediaType* t = NULL;
        GUID sub;
        if (FAILED(IMFTransform_GetOutputAvailableType(d->mft, 0, i, &t))) return false;
        const bool nv12 = SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &sub)) && memcmp(&sub, &MFVideoFormat_NV12, sizeof(GUID)) == 0;
        if (nv12 && SUCCEEDED(IMFTransform_SetOutputType(d->mft, 0, t, 0))) {
            UINT64 fs = 0;
            UINT32 st = 0;
            IMFMediaType_GetUINT64(t, &MF_MT_FRAME_SIZE, &fs);
            d->bh     = (uint32_t)fs ? (uint32_t)fs : d->h;
            d->stride = SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_DEFAULT_STRIDE, &st)) && (int)st > 0 ? (int)st : (int)(fs >> 32);
            IMFMediaType_Release(t);
            MFT_OUTPUT_STREAM_INFO si;
            memset(&si, 0, sizeof(si));
            if (FAILED(IMFTransform_GetOutputStreamInfo(d->mft, 0, &si))) return false;
            d->out_size = si.cbSize;
            d->provides = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
            return true;
        }
        IMFMediaType_Release(t);
    }
}

RataH264* rata_h264_open(uint32_t w, uint32_t h)
{
    RataH264* d = (RataH264*)calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->w = w; d->h = h;
    IMFAttributes* at = NULL;
    IMFMediaType*  mt = NULL;
    bool ok = SUCCEEDED(CoCreateInstance(&kClsidH264Dec, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void**)&d->mft));
    if (ok && SUCCEEDED(IMFTransform_GetAttributes(d->mft, &at))) {
        IMFAttributes_SetUINT32(at, &kLowLatency, 1u);
        IMFAttributes_Release(at);
    }
    ok = ok && SUCCEEDED(MFCreateMediaType(&mt));
    if (ok) {
        IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_SIZE, (UINT64)w << 32 | h);
        IMFMediaType_SetUINT32(mt, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        ok = SUCCEEDED(IMFTransform_SetInputType(d->mft, 0, mt, 0)) && dec_type(d);
    }
    if (mt) IMFMediaType_Release(mt);
    if (ok) {
        IMFTransform_ProcessMessage(d->mft, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        IMFTransform_ProcessMessage(d->mft, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        return d;
    }
    rata_h264_close(d);
    return NULL;
}

void rata_h264_close(RataH264* d)
{
    if (!d) return;
    if (d->mft) IMFTransform_Release(d->mft);
    free(d);
}

/* 1 = a picture went on, 0 = there is none, -1 = it failed */
static int dec_out(RataH264* d, RataH264Out out, void* user)
{
    MFT_OUTPUT_DATA_BUFFER ob;
    DWORD status = 0;
    memset(&ob, 0, sizeof(ob));
    if (!d->provides) {
        IMFMediaBuffer* b = NULL;
        if (FAILED(MFCreateSample(&ob.pSample))) return -1;
        if (FAILED(MFCreateMemoryBuffer(d->out_size, &b))) { IMFSample_Release(ob.pSample); return -1; }
        IMFSample_AddBuffer(ob.pSample, b);
        IMFMediaBuffer_Release(b);
    }
    const HRESULT hr = IMFTransform_ProcessOutput(d->mft, 0, 1, &ob, &status);
    if (ob.pEvents) IMFCollection_Release(ob.pEvents);
    int r = 1;
    if (FAILED(hr) || !ob.pSample) r = hr == MF_E_TRANSFORM_NEED_MORE_INPUT ? 0 : hr == MF_E_TRANSFORM_STREAM_CHANGE && dec_type(d) ? 1 : -1;
    else {
        IMFMediaBuffer* b = NULL;
        BYTE* p = NULL;
        DWORD len = 0;
        LONGLONG t = 0;
        IMFSample_GetSampleTime(ob.pSample, &t);
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(ob.pSample, &b))) {
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                if ((size_t)len >= (size_t)d->stride * d->bh * 3u / 2u && d->stride >= (int)d->w && d->bh >= d->h) {
                    const RataH264Pic pic = { p, p + (size_t)d->stride * d->bh, d->stride, (int)d->w, (int)d->h, t };
                    out(user, &pic);
                }
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
    }
    if (ob.pSample) IMFSample_Release(ob.pSample);
    return r;
}

bool rata_h264_decode(RataH264* d, const uint8_t* data, uint32_t size, int64_t t, RataH264Out out, void* user)
{
    IMFSample*      s = NULL;
    IMFMediaBuffer* b = NULL;
    BYTE*           p = NULL;
    bool ok = SUCCEEDED(MFCreateSample(&s)) && SUCCEEDED(MFCreateMemoryBuffer(size, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, NULL));
    if (ok) {
        memcpy(p, data, size);
        IMFMediaBuffer_Unlock(b);
        IMFMediaBuffer_SetCurrentLength(b, size);
        IMFSample_AddBuffer(s, b);
        IMFSample_SetSampleTime(s, t);
        int r = 1;
        HRESULT hr = IMFTransform_ProcessInput(d->mft, 0, s, 0);
        if (hr == MF_E_NOTACCEPTING) {
            while ((r = dec_out(d, out, user)) > 0) {}
            hr = r < 0 ? E_FAIL : IMFTransform_ProcessInput(d->mft, 0, s, 0);
        }
        if (SUCCEEDED(hr)) while ((r = dec_out(d, out, user)) > 0) {}
        ok = SUCCEEDED(hr) && r == 0;
    }
    if (b) IMFMediaBuffer_Release(b);
    if (s) IMFSample_Release(s);
    return ok;
}

/* ---- sender ---------------------------------------------------------------------------- */

#define SEND_FPS 60u
#define SEND_MAX 32

typedef struct Sender {
    uint32_t         id;                   /* RATA_REMOTE_ID */
    int              node;
    wchar_t          dev_id[256];
    uint32_t         w, h;
    int              grade;
    RataVencRun*     run;
    HANDLE           th, ev;
    volatile LONG    stop;
    SRWLOCK          lock;
    IMFMediaBuffer*  next;                 /* the newest one, not encoded yet (under lock) */
    int64_t          next_pts;
    int64_t          t0;                   /* 100 ns, the clock of rata_remote */
    uint8_t*         buf;
    size_t           cap;
    bool             key;
    RataVideoEnc*    enc;
    int              in_flight;
} Sender;

static Sender* g_send[SEND_MAX];
static int     g_grade = 2;

void rata_netvid_grade(int grade) { g_grade = grade < 0 ? 0 : grade >= RATA_NETVID_GRADES ? RATA_NETVID_GRADES - 1 : grade; }

static int64_t qpc_hns(int64_t q)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return (q / f.QuadPart) * 10000000 + (q % f.QuadPart) * 10000000 / f.QuadPart;
}

/* A frame was made: one that could not be encoded in time gives way to it */
static void on_frame(void* user, void* mf_buffer, int64_t pts, int64_t now)
{
    Sender* s = (Sender*)user;
    (void)now;
    IMFMediaBuffer* b = (IMFMediaBuffer*)mf_buffer;
    IMFMediaBuffer_AddRef(b);
    AcquireSRWLockExclusive(&s->lock);
    IMFMediaBuffer* old = s->next;
    s->next = b;
    s->next_pts = pts;
    ReleaseSRWLockExclusive(&s->lock);
    if (old) IMFMediaBuffer_Release(old);
    SetEvent(s->ev);
}

static size_t put_nal(uint8_t* d, size_t at, const uint8_t* p, size_t n)
{
    d[at] = d[at + 1] = d[at + 2] = 0u;
    d[at + 3] = 1u;
    memcpy(d + at + 4, p, n);
    return at + 4u + n;
}

/* Start codes instead of lengths, and before a frame that can be read alone what is needed to read it */
static void on_h264(void* user, const RataVideoFrame* f)
{
    Sender* s = (Sender*)user;
    uint8_t cfg[1600];
    size_t  n = 0, at = 0;
    s->in_flight--;
    if (f->keyframe && !rata_video_config(s->enc, cfg, sizeof(cfg), &n)) return;
    if (s->cap < f->len + n + 64u) {
        uint8_t* b = (uint8_t*)realloc(s->buf, f->len * 2u + n + 4096u);
        if (!b) return;
        s->buf = b;
        s->cap = f->len * 2u + n + 4096u;
    }
    if (f->keyframe && n > 7u) {
        size_t i = 5u;
        for (int kind = 0; kind < 2 && i < n; ++kind) {
            for (int k = cfg[i++] & (kind ? 0xFF : 0x1F); k > 0 && i + 2u <= n; --k) {
                const size_t len = (size_t)cfg[i] << 8 | cfg[i + 1];
                i += 2u;
                if (i + len > n) break;
                at = put_nal(s->buf, at, cfg + i, len);
                i += len;
            }
        }
    }
    for (size_t i = 0; i + 4u <= f->len; ) {
        const size_t len = (size_t)f->data[i] << 24 | (size_t)f->data[i + 1] << 16 | (size_t)f->data[i + 2] << 8 | f->data[i + 3];
        i += 4u;
        if (len > f->len - i) break;
        at = put_nal(s->buf, at, f->data + i, len);
        i += len;
    }
    if (rata_remote_video_send(s->id, s->buf, (uint32_t)at, f->keyframe, (uint16_t)s->w, (uint16_t)s->h, s->t0 + f->pts)) s->key = true;
}

static DWORD WINAPI send_main(LPVOID arg)
{
    Sender* s = (Sender*)arg;
    static const double kBpp[RATA_NETVID_GRADES] = { 0.03, 0.07, 0.15, 0.40 };      /* bits of a pixel at 60 a second */
    const HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED), mf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    RataVideoEncOpts o;
    char err[200];
    memset(&o, 0, sizeof(o));
    o.live = true; o.w = s->w; o.h = s->h; o.fps_num = SEND_FPS; o.fps_den = 1u;
    o.kbps = (uint32_t)(kBpp[s->grade] * (double)s->w * (double)s->h * SEND_FPS / 1000.0);
    if (o.kbps < 800u) o.kbps = 800u;
    o.max_kbps = 2u * o.kbps;
    o.keyint_ms = 20000u;
    o.speed = 33u;
    DWORD again = 0u;
    s->key = true;
    while (!InterlockedCompareExchange(&s->stop, 0, 0)) {
        WaitForSingleObject(s->ev, s->in_flight > 0 ? 1u : 50u);
        if (s->enc && !rata_video_pump(s->enc, on_h264, s)) { rata_video_close(s->enc); s->enc = NULL; }
        AcquireSRWLockExclusive(&s->lock);
        IMFMediaBuffer* b = s->next;
        const int64_t pts = s->next_pts;
        s->next = NULL;
        ReleaseSRWLockExclusive(&s->lock);
        if (!b) continue;
        if (!s->enc && (int32_t)(GetTickCount() - again) >= 0) {
            s->enc = rata_video_open(&o, err, sizeof(err));
            s->in_flight = 0;
            s->key = true;
            if (!s->enc) again = GetTickCount() + 3000u;
        }
        if (s->enc) {
            if (rata_remote_video_key(s->id)) s->key = true;
            const bool key = s->key;
            s->key = false;
            s->in_flight++;
            if (!rata_video_encode(s->enc, b, pts, key, on_h264, s)) {     /* the driver went: with another one */
                rata_video_close(s->enc);
                s->enc = NULL;
                again = GetTickCount() + 300u;
            }
        }
        IMFMediaBuffer_Release(b);
    }
    rata_video_close(s->enc);
    s->enc = NULL;
    if (SUCCEEDED(mf)) MFShutdown();
    if (SUCCEEDED(co)) CoUninitialize();
    return 0;
}

static void sender_end(Sender* s)
{
    rata_venc_stop(s->run);                                    /* no more frames after this */
    InterlockedExchange(&s->stop, 1);
    SetEvent(s->ev);
    if (s->th) { WaitForSingleObject(s->th, INFINITE); CloseHandle(s->th); }
    if (s->next) IMFMediaBuffer_Release(s->next);
    CloseHandle(s->ev);
    free(s->buf);
    free(s);
}

static Sender* sender_start(const RataAppState* st, int node, uint32_t id, uint32_t w, uint32_t h)
{
    Sender* s = (Sender*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    s->id = id; s->node = node; s->w = w; s->h = h; s->grade = g_grade;
    s->t0 = qpc_hns(q.QuadPart);
    wcscpy(s->dev_id, st->nodes[node].dev_id);
    s->ev  = CreateEventW(NULL, FALSE, FALSE, NULL);
    s->th  = CreateThread(NULL, 0, send_main, s, 0, NULL);
    s->run = s->th ? rata_venc_start_source(node, st, q.QuadPart, w, h, SEND_FPS, on_frame, s) : NULL;
    if (s->run) return s;
    sender_end(s);
    return NULL;
}

void rata_netvid_sync(const RataAppState* st)
{
    static uint32_t ids[1024];
    const int n = st ? rata_remote_asked(ids, 1024) : 0;
    bool keep[SEND_MAX] = { false };
    for (int k = 0; k < n; ++k) {
        const int node = RATA_REMOTE_NODE(ids[k]);
        if (!RATA_REMOTE_VIDEO(ids[k]) || node >= rata_top.nodes) continue;
        const RataNode* nd = &st->nodes[node];
        if (!nd->used || nd->kind != RATA_NODE_SCREEN || !rata_share_mine(nd->owner)) continue;
        uint32_t w, h;
        rata_screen_source_size(nd, &w, &h);
        int at = -1;
        for (int i = 0; i < SEND_MAX; ++i) if (g_send[i] && g_send[i]->id == ids[k]) at = i;
        if (at >= 0 && (g_send[at]->w != w || g_send[at]->h != h || g_send[at]->grade != g_grade || wcscmp(g_send[at]->dev_id, nd->dev_id) != 0)) { sender_end(g_send[at]); g_send[at] = NULL; }
        for (int i = 0; i < SEND_MAX && at < 0; ++i) if (!g_send[i]) at = i;
        if (at < 0) continue;
        if (!g_send[at]) g_send[at] = sender_start(st, node, ids[k], w, h);
        else             rata_venc_update_live(g_send[at]->run, st);
        keep[at] = true;
    }
    for (int i = 0; i < SEND_MAX; ++i) if (g_send[i] && !keep[i]) { sender_end(g_send[i]); g_send[i] = NULL; }
}