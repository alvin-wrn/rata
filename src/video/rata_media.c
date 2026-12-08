#define COBJMACROS
#include "video/rata_media.h"
#include "common/rata_node.h"
#include "common/rata_tables.h"
#include "net/rata_share.h"

#include <initguid.h>
#include <d3d11.h>
#include <d3d10.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define START_S   0.060                    /* from asking for it to the first sound: time to read it */
#define IN_FADE_S 0.004

static int64_t now_hns(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER q;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&q);
    return q.QuadPart / f.QuadPart * 10000000 + q.QuadPart % f.QuadPart * 10000000 / f.QuadPart;
}

/* ---- WAV and AIFF ------------------------------------------------------------------------- */

typedef struct Pcm {
    HANDLE   f;
    uint64_t at, frames, pos;              /* where the sound starts in the file; pos: next frame */
    uint32_t sr, ch, bits, bytes;
    bool     is_float, be, unsigned8;
} Pcm;

static uint32_t le32(const uint8_t* p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t* p) { return p[3] | (uint32_t)p[2] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[0] << 24; }
static uint64_t le64(const uint8_t* p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }

static bool read_at(HANDLE f, uint64_t at, void* d, uint32_t n, uint32_t* got) {
    LARGE_INTEGER o;
    DWORD r = 0;
    o.QuadPart = (LONGLONG)at;
    const bool ok = SetFilePointerEx(f, o, NULL, FILE_BEGIN) && ReadFile(f, d, n, &r, NULL);
    if (got) *got = r;
    return ok && (got || r == n);
}

static void pcm_close(Pcm* p) { if (p->f && p->f != INVALID_HANDLE_VALUE) CloseHandle(p->f); memset(p, 0, sizeof(*p)); }

/* False: not one of these, or compressed inside */
static bool pcm_open(Pcm* p, const wchar_t* path) {
    uint8_t  h[64];
    uint64_t size, data_len = 0u, ds64 = 0u;
    LARGE_INTEGER fs;
    memset(p, 0, sizeof(*p));
    p->f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (p->f == INVALID_HANDLE_VALUE || !GetFileSizeEx(p->f, &fs) || !read_at(p->f, 0u, h, 12u, NULL)) { pcm_close(p); return false; }
    size = (uint64_t)fs.QuadPart;
    const bool wav = (memcmp(h, "RIFF", 4) == 0 || memcmp(h, "RF64", 4) == 0 || memcmp(h, "BW64", 4) == 0) && memcmp(h + 8, "WAVE", 4) == 0;
    const bool aif = memcmp(h, "FORM", 4) == 0 && (memcmp(h + 8, "AIFF", 4) == 0 || memcmp(h + 8, "AIFC", 4) == 0);
    bool fmt = false, data = false;
    for (uint64_t at = 12u; (wav || aif) && at + 8u <= size && !(fmt && data);) {
        uint8_t ck[8];
        uint32_t got = 0u;
        if (!read_at(p->f, at, ck, 8u, NULL)) break;
        uint64_t len = wav ? le32(ck + 4) : be32(ck + 4);
        memset(h, 0, sizeof(h));
        read_at(p->f, at + 8u, h, len < sizeof(h) ? (uint32_t)len : (uint32_t)sizeof(h), &got);
        if (wav && memcmp(ck, "ds64", 4) == 0) ds64 = le64(h + 8);
        else if (wav && memcmp(ck, "fmt ", 4) == 0 && len >= 16u) {
            uint32_t tag = h[0] | (uint32_t)h[1] << 8;
            p->ch   = h[2] | (uint32_t)h[3] << 8;
            p->sr   = le32(h + 4);
            p->bits = h[14] | (uint32_t)h[15] << 8;
            if (tag == 0xFFFEu && len >= 40u) tag = h[24] | (uint32_t)h[25] << 8;
            p->bytes     = (p->bits + 7u) / 8u;
            p->is_float  = tag == 3u;
            p->unsigned8 = p->bits <= 8u;
            fmt = tag == 1u || tag == 3u;
            if (!fmt) break;
        } else if (wav && memcmp(ck, "data", 4) == 0) {
            if (len == 0xFFFFFFFFu) len = ds64;
            p->at = at + 8u;
            data_len = len && p->at + len <= size ? len : size - p->at;      /* one that was never closed: to its end */
            data = true;
        } else if (aif && memcmp(ck, "COMM", 4) == 0 && len >= 18u) {
            p->ch    = (uint32_t)h[0] << 8 | h[1];
            p->bits  = (uint32_t)h[6] << 8 | h[7];
            p->bytes = (p->bits + 7u) / 8u;
            const int      e = (((int)h[8] & 0x7F) << 8 | h[9]) - 16383;       /* an 80-bit float */
            p->sr    = e >= 0 && e < 31 ? be32(h + 10) >> (31 - e) : 0u;
            p->be    = true;
            fmt = true;
            if (len >= 22u) {
                if (memcmp(h + 18, "sowt", 4) == 0) p->be = false;
                else if (memcmp(h + 18, "fl32", 4) == 0 || memcmp(h + 18, "FL32", 4) == 0) { p->is_float = true; p->bits = 32u; p->bytes = 4u; }
                else if (memcmp(h + 18, "fl64", 4) == 0 || memcmp(h + 18, "FL64", 4) == 0) { p->is_float = true; p->bits = 64u; p->bytes = 8u; }
                else if (memcmp(h + 18, "NONE", 4) != 0 && memcmp(h + 18, "twos", 4) != 0) { fmt = false; break; }
            }
        } else if (aif && memcmp(ck, "SSND", 4) == 0 && len >= 8u) {
            p->at = at + 16u + be32(h);
            data_len = p->at < size ? (len - 8u < size - p->at ? len - 8u : size - p->at) : 0u;
            data = true;
        }
        at += 8u + len + (len & 1u);
    }
    if (!fmt || !data || !p->ch || p->ch > 64u || p->sr < 1000u || p->sr > 768000u || !p->bytes || p->bytes > 8u || (p->is_float && p->bytes != 4u && p->bytes != 8u)) { pcm_close(p); return false; }
    p->frames = data_len / (p->bytes * p->ch);
    return p->frames > 0u;
}

static uint32_t pcm_read(Pcm* p, float* out, uint32_t n) {
    uint8_t buf[49152];
    uint32_t done = 0u;
    const uint32_t stride = p->bytes * p->ch, b = p->bytes;
    while (done < n && p->pos < p->frames) {
        uint32_t k = (uint32_t)sizeof(buf) / stride, got = 0u;
        if (k > n - done) k = n - done;
        if (k > p->frames - p->pos) k = (uint32_t)(p->frames - p->pos);
        if (!read_at(p->f, p->at + p->pos * stride, buf, k * stride, &got) || got < stride) break;
        k = got / stride;
        const uint8_t* s = buf;
        float* o = out + (size_t)done * p->ch;
        for (uint32_t i = 0u; i < k * p->ch; ++i, s += b) {
            if (p->is_float && b == 4u) {
                const uint32_t v = p->be ? be32(s) : le32(s);
                float f;
                memcpy(&f, &v, 4u);
                o[i] = isfinite(f) ? f : 0.0f;
            } else if (p->is_float) {
                const uint64_t v = p->be ? (uint64_t)be32(s) << 32 | be32(s + 4) : le64(s);
                double d;
                memcpy(&d, &v, 8u);
                o[i] = isfinite(d) ? (float)d : 0.0f;
            } else if (p->unsigned8 && b == 1u) {
                o[i] = ((float)s[0] - 128.0f) / 128.0f;
            } else {
                uint32_t v = 0u;                               /* to the top of 32 bits */
                for (uint32_t q = 0u; q < b && q < 4u; ++q) v |= (uint32_t)s[p->be ? q : b - 1u - q] << (24u - 8u * q);
                o[i] = (float)((double)(int32_t)v / 2147483648.0);
            }
        }
        done += k;
        p->pos += k;
        if (got < k * stride) break;
    }
    return done;
}

/* ---- Media Foundation ---------------------------------------------------------------------- */

static SRWLOCK       g_lock = SRWLOCK_INIT;
static ID3D11Device* g_dev;
static IMFDXGIDeviceManager* g_dxgi;
static bool          g_dev_tried;

/* A device only for the decoders, for as long as the program runs */
static IMFDXGIDeviceManager* gpu(void) {
    AcquireSRWLockExclusive(&g_lock);
    if (!g_dev_tried) {
        ID3D10Multithread* mt = NULL;
        UINT token = 0;
        g_dev_tried = true;
        if (SUCCEEDED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &g_dev, NULL, NULL))) {
            if (SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &IID_ID3D10Multithread, (void**)&mt))) { ID3D10Multithread_SetMultithreadProtected(mt, TRUE); ID3D10Multithread_Release(mt); }
            if (FAILED(MFCreateDXGIDeviceManager(&token, &g_dxgi)) || FAILED(IMFDXGIDeviceManager_ResetDevice(g_dxgi, (IUnknown*)g_dev, token))) g_dxgi = NULL;
        }
    }
    IMFDXGIDeviceManager* r = g_dxgi;
    ReleaseSRWLockExclusive(&g_lock);
    return r;
}

/* way, for a picture: 0 with the graphics card, 1 without it, 2 letting Windows convert what comes out */
static IMFSourceReader* reader_open(const wchar_t* path, bool video, int way) {
    IMFAttributes*   at = NULL;
    IMFSourceReader* r  = NULL;
    if (FAILED(MFCreateAttributes(&at, 4))) return NULL;
    if (video && way == 2) IMFAttributes_SetUINT32(at, &MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
    if (video && way == 0) {
        IMFDXGIDeviceManager* m = gpu();
        if (!m) { IMFAttributes_Release(at); return NULL; }
        IMFAttributes_SetUnknown(at, &MF_SOURCE_READER_D3D_MANAGER, (IUnknown*)m);
        IMFAttributes_SetUINT32(at, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }
    if (FAILED(MFCreateSourceReaderFromURL(path, at, &r))) r = NULL;
    IMFAttributes_Release(at);
    if (!r) return NULL;
    IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (FAILED(IMFSourceReader_SetStreamSelection(r, video ? (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM : (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE))) { IMFSourceReader_Release(r); return NULL; }
    return r;
}

static void reader_seek(IMFSourceReader* r, double s) {
    PROPVARIANT v;
    memset(&v, 0, sizeof(v));
    v.vt = VT_I8;
    v.hVal.QuadPart = (LONGLONG)(s * 1e7 + 0.5);
    IMFSourceReader_SetCurrentPosition(r, &GUID_NULL, &v);
}

static double reader_dur(IMFSourceReader* r) {
    PROPVARIANT v;
    memset(&v, 0, sizeof(v));
    if (FAILED(IMFSourceReader_GetPresentationAttribute(r, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &v))) return 0.0;
    const double d = v.vt == VT_UI8 ? (double)v.uhVal.QuadPart * 1e-7 : 0.0;
    PropVariantClear(&v);
    return d;
}

/* The size that is shown: the coded one can be a little larger */
static void shown_size(IMFMediaType* t, uint32_t* w, uint32_t* h) {
    UINT64 v = 0;
    MFVideoArea a;
    if (SUCCEEDED(IMFMediaType_GetUINT64(t, &MF_MT_FRAME_SIZE, &v))) { *w = (uint32_t)(v >> 32); *h = (uint32_t)v; }
    if (SUCCEEDED(IMFMediaType_GetBlob(t, &MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&a, sizeof(a), NULL)) && a.Area.cx > 0 && a.Area.cy > 0 && !a.OffsetX.value && !a.OffsetY.value &&
        (uint32_t)a.Area.cx <= *w && (uint32_t)a.Area.cy <= *h) { *w = (uint32_t)a.Area.cx; *h = (uint32_t)a.Area.cy; }
}

/* What a stream is called: the four letters of the format, or a name people know */
static void codec_name(const GUID* g, bool audio, char out[16]) {
    static const struct { uint32_t tag; const char* name; } kA[] = { { 0x55, "MP3" }, { 0x1610, "AAC" }, { 0x1600, "AAC" }, { 0xF1AC, "FLAC" }, { 0x6C61, "ALAC" }, { 0x161, "WMA" },
        { 0x162, "WMA Pro" }, { 0x163, "WMA Lossless" }, { 0x1, "PCM" }, { 0x3, "PCM float" }, { 0x704F, "Opus" }, { 0x2000, "AC-3" }, { 0x50, "MPEG" } };
    static const struct { const char cc[5]; const char* name; } kV[] = { { "H264", "H.264" }, { "AVC1", "H.264" }, { "HEVC", "HEVC" }, { "HVC1", "HEVC" }, { "VP80", "VP8" }, { "VP90", "VP9" }, { "AV01", "AV1" },
        { "MJPG", "Motion JPEG" }, { "WMV3", "WMV" }, { "WVC1", "VC-1" }, { "MP4V", "MPEG-4" }, { "M4S2", "MPEG-4" }, { "NV12", "Uncompressed" }, { "YUY2", "Uncompressed" } };
    snprintf(out, 16, "%s", "?");
    if (audio) {
        for (size_t i = 0; i < sizeof(kA) / sizeof(kA[0]); ++i) if (g->Data1 == kA[i].tag) { snprintf(out, 16, "%s", kA[i].name); return; }
        return;
    }
    char cc[5] = { 0 };
    memcpy(cc, &g->Data1, 4);
    for (int i = 0; i < 4; ++i) if (cc[i] < 32 || cc[i] > 126) cc[i] = '\0';
    for (size_t i = 0; i < sizeof(kV) / sizeof(kV[0]); ++i) if (_stricmp(cc, kV[i].cc) == 0) { snprintf(out, 16, "%s", kV[i].name); return; }
    if (cc[0]) snprintf(out, 16, "%s", cc);
}

static bool com_in(HRESULT* co) { *co = CoInitializeEx(NULL, COINIT_MULTITHREADED); return SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL)); }
static void com_out(HRESULT co, bool mf) { if (mf) MFShutdown(); if (SUCCEEDED(co)) CoUninitialize(); }

static uint8_t trans_of(UINT32 t) { return t == 15u ? 1u : t == 16u ? 2u : 0u; }

static bool probe(const wchar_t* path, RataMediaInfo* o) {
    memset(o, 0, sizeof(*o));
    Pcm p;
    if (pcm_open(&p, path)) {
        o->ok = o->audio = true;
        o->sr = p.sr; o->ch = p.ch; o->bits = p.bits; o->is_float = p.is_float;
        o->dur = (double)p.frames / (double)p.sr;
        snprintf(o->acodec, sizeof(o->acodec), "%s", p.be ? "AIFF" : "WAV");
        pcm_close(&p);
        return true;
    }
    HRESULT co;
    const bool mf = com_in(&co);
    IMFSourceReader* r = NULL;
    if (mf && SUCCEEDED(MFCreateSourceReaderFromURL(path, NULL, &r))) {
        IMFMediaType* t = NULL;
        GUID g;
        o->dur = reader_dur(r);
        if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &t))) {
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &o->sr);
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &o->ch);
            IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, &o->bits);
            if (SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &g))) codec_name(&g, true, o->acodec);
            if (strcmp(o->acodec, "FLAC") != 0 && strcmp(o->acodec, "ALAC") != 0 && strncmp(o->acodec, "PCM", 3) != 0) o->bits = 0u;
            o->audio = o->sr >= 1000u && o->ch > 0u;
            IMFMediaType_Release(t);
        }
        if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &t))) {
            UINT64 v = 0;
            UINT32 q = 0;
            shown_size(t, &o->w, &o->h);
            if (SUCCEEDED(IMFMediaType_GetUINT64(t, &MF_MT_FRAME_RATE, &v))) { o->fps_num = (uint32_t)(v >> 32); o->fps_den = (uint32_t)v; }
            if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_VIDEO_ROTATION, &q))) o->turn = (int)(360u - q % 360u) % 360;
            if (SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &g))) codec_name(&g, false, o->vcodec);
            q = 0;
            IMFMediaType_GetUINT32(t, &MF_MT_TRANSFER_FUNCTION, &q);
            o->trans = trans_of(q);
            q = 0;
            o->vbits = o->trans ? 10u : 8u;
            if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_MPEG2_PROFILE, &q)) && ((strcmp(o->vcodec, "HEVC") == 0 && q == 2u) || (strcmp(o->vcodec, "VP9") == 0 && q == 2u) || (strcmp(o->vcodec, "H.264") == 0 && q == 110u))) o->vbits = 10u;
            o->video = o->w > 0u && o->h > 0u;
            IMFMediaType_Release(t);
        }
        IMFSourceReader_Release(r);
        o->ok = o->audio || o->video;
    }
    com_out(co, mf);
    return o->ok;
}

/* ---- the files in use and their clocks ------------------------------------------------------ */

typedef struct Tr {                        /* what it does, since when */
    int64_t  q0;                           /* it is at pos0 until then, and goes on from there */
    int64_t  at;                           /* when this was decided */
    double   pos0, in, out;                /* out: where it ends */
    uint32_t epoch;
    bool     playing, loop;
    bool     on;                           /* it goes on where the one before was at that moment */
} Tr;

typedef struct Player {
    wchar_t       path[260];
    RataMediaInfo info;
    DWORD         looked;                  /* when it could not be read */
    volatile LONG seq;                     /* odd: being written */
    Tr            tr;
    /* What the nodes said last */
    bool          set, playing, loop;
    float         in, out;
    uint32_t      seek_n;
} Player;

#define PLAYERS 512
static Player* g_pl[PLAYERS];              /* kept until the end: few, and small */
static volatile LONG g_n_pl;

static Player* player_find(const wchar_t* path) {
    const LONG n = InterlockedCompareExchange(&g_n_pl, 0, 0);
    for (LONG i = 0; i < n; ++i) if (_wcsicmp(g_pl[i]->path, path) == 0) return g_pl[i];
    return NULL;
}

/* Opens the file when it is not known, or could not be read a while ago */
static Player* player_of(const wchar_t* path) {
    Player* p = player_find(path);
    if (p && (p->info.ok || GetTickCount() - p->looked < 3000u)) return p;
    RataMediaInfo in;
    probe(path, &in);                      /* not under the lock: it takes a while */
    AcquireSRWLockExclusive(&g_lock);
    p = player_find(path);
    if (!p && g_n_pl < PLAYERS && (p = (Player*)calloc(1, sizeof(Player))) != NULL) {
        wcsncpy(p->path, path, 259);
        p->info   = in;
        p->tr.out = in.dur;
        p->tr.loop = true;
        g_pl[g_n_pl] = p;
        InterlockedIncrement(&g_n_pl);
    } else if (p && !p->info.ok && in.ok) {
        p->tr.out = in.dur;
        p->info   = in;
    }
    if (p) p->looked = GetTickCount();
    ReleaseSRWLockExclusive(&g_lock);
    return p;
}

static volatile LONG g_looking;
static DWORD WINAPI look_main(LPVOID path) {
    player_of((const wchar_t*)path);
    free(path);
    InterlockedExchange(&g_looking, 0);
    return 0;
}

/* The thread of the window does not wait for a disk: NULL until it is known */
static Player* player_soon(const wchar_t* path) {
    Player* p = player_find(path);
    if (p && p->info.ok) return p;
    if ((!p || GetTickCount() - p->looked > 3000u) && InterlockedCompareExchange(&g_looking, 1, 0) == 0) {
        wchar_t* c = _wcsdup(path);
        if (!c || !QueueUserWorkItem(look_main, c, WT_EXECUTELONGFUNCTION)) { free(c); InterlockedExchange(&g_looking, 0); }
    }
    return NULL;
}

bool rata_media_peek(const wchar_t* path, RataMediaInfo* out) {
    const Player* p = player_soon(path);
    if (p) *out = p->info; else memset(out, 0, sizeof(*out));
    return p != NULL;
}

bool rata_media_info(const wchar_t* path, RataMediaInfo* out) {
    const Player* p = path && path[0] ? player_of(path) : NULL;
    if (p) *out = p->info; else memset(out, 0, sizeof(*out));
    return p && p->info.ok;
}

static Tr tr_get(Player* p) {
    for (;;) {
        const LONG a = InterlockedCompareExchange(&p->seq, 0, 0);
        const Tr   t = p->tr;
        MemoryBarrier();
        if (!(a & 1) && InterlockedCompareExchange(&p->seq, 0, 0) == a) return t;
        YieldProcessor();
    }
}

static void tr_put(Player* p, const Tr* t) {
    InterlockedIncrement(&p->seq);
    p->tr = *t;
    InterlockedIncrement(&p->seq);
}

static double tr_pos(const Tr* t, int64_t now) {
    double x = t->pos0;
    if (t->playing && now > t->q0) x += (double)(now - t->q0) * 1e-7;
    if (x < t->out) return x;
    const double len = t->out - t->in;
    return t->loop && len > 0.02 && t->playing ? t->in + fmod(x - t->in, len) : t->out;
}

double rata_media_later(const RataMediaNow* m, double s) {
    const double x = m->playing ? m->pos + s : m->pos, len = m->to - m->from;
    return x < m->to ? x : m->loop && len > 0.02 ? m->from + fmod(x - m->from, len) : m->to;
}

bool rata_media_now(const wchar_t* path, RataMediaNow* out) {
    Player* p = player_find(path);
    memset(out, 0, sizeof(*out));
    if (!p || !p->info.ok) return false;
    const Tr t = tr_get(p);
    out->pos     = tr_pos(&t, now_hns());
    out->from    = t.in;
    out->to      = t.out;
    out->ended   = !t.loop && out->pos >= t.out;
    out->playing = t.playing && !out->ended;
    out->loop    = t.loop;
    return true;
}

static void player_do(Player* p, const RataNode* nd) {
    const bool play = !nd->med.stop, loop = !nd->med_once, first = !p->set;
    const bool cut  = first || p->in != nd->med_in || p->out != nd->med_out, seek = !first && p->seek_n != nd->med.seek_n;
    if (!cut && !seek && p->playing == play && p->loop == loop) return;
    const int64_t now = now_hns(), soon = now + (int64_t)(START_S * 1e7);
    Tr t = tr_get(p);
    const double was  = tr_pos(&t, now);
    const bool   over = !t.loop && was >= t.out, again = play && over && (loop || !p->playing);     /* it had come to its end */
    t.loop = loop;
    if (!cut && !seek && !again && p->playing == play) {       /* only what it does at its end: nothing is interrupted */
        if (t.playing && now > t.q0) { t.pos0 = was; t.q0 = now; }
        tr_put(p, &t);
    } else {
        double pos = was;
        t.in  = nd->med_in > 0.0f && nd->med_in < p->info.dur - 0.02 ? nd->med_in : 0.0;
        t.out = nd->med_out > t.in + 0.02 && nd->med_out < p->info.dur ? nd->med_out : p->info.dur;
        if (first || again) pos = t.in;
        if (seek) pos = nd->med.seek;
        if (pos < 0.0 || pos > t.out || (pos == t.out && play) || (cut && pos < t.in)) pos = t.in;
        t.on      = !first && !seek && !cut && !again;
        t.at      = now;
        t.pos0    = pos;
        t.playing = play;
        t.q0      = play ? soon : now;
        t.epoch++;
        tr_put(p, &t);
    }
    p->set = true; p->playing = play; p->loop = loop; p->in = nd->med_in; p->out = nd->med_out; p->seek_n = nd->med.seek_n;
}

void rata_media_sync(const RataAppState* st) {
    static uint32_t round, seen[PLAYERS];
    round++;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || (nd->kind != RATA_NODE_INPUT && nd->kind != RATA_NODE_SCREEN) || !rata_is_media(nd->dev_id) || !rata_share_mine(nd->owner)) continue;
        Player* p = player_soon(nd->dev_id + 4);
        if (!p) continue;
        int at = 0;
        while (g_pl[at] != p) at++;
        if (seen[at] == round) continue;                       /* nodes of one file say the same */
        seen[at] = round;
        player_do(p, nd);
    }
}

/* Where and when a reader that starts now has to begin */
static Tr tr_from_now(Tr t) {
    const int64_t soon = now_hns() + (int64_t)(START_S * 1e7);
    if (t.playing && soon > t.q0) { t.pos0 = tr_pos(&t, soon); t.q0 = soon; }
    return t;
}

/* ---- sound ---------------------------------------------------------------------------------- */

typedef struct Ring {
    float*          b;
    volatile LONG64 wp, rp;                /* frames */
    Tr              tr;                    /* what it is for */
    uint32_t        no;                    /* each time it is filled from the start */
    volatile LONG   ended;
} Ring;

struct RataMediaIn {
    Player*       p;
    RataMediaInfo info;                    /* as it comes out: bits as in the file */
    HANDLE        th, ev;
    volatile LONG stop;
    uint32_t      cap;
    Ring          r[2];
    volatile LONG cur;                     /* -1 none yet */
    volatile LONG in_use;                  /* audio thread, -1 none */
    /* Reading */
    Pcm           pcm;
    bool          own;
    IMFSourceReader* rd;
    float*        left;                    /* decoded, not stored yet */
    uint32_t      n_left, at_left, cap_left;
    double        skip_to, skip_at;        /* seconds: what comes before is not wanted, < 0 nothing to skip; at: of what comes next, < 0 as it says */
    /* Audio thread */
    int64_t       base;                    /* frame 0 of this "device" happened then */
    int64_t       done;
    int64_t       f0;                      /* frame of the device at which the ring begins */
    const Ring*   with;
    uint32_t      epoch;
    bool          sounds;
    uint32_t      tail;                    /* frames left of going down from last to silence */
    float         gain, last[64];
};

/* The format comes from the decoder; some only know it after the first sound */
static bool mf_format(RataMediaIn* m) {
    IMFMediaType* t = NULL;
    UINT32 sr = 0, ch = 0;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(m->rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &t))) return false;
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
    IMFMediaType_Release(t);
    if (sr < 1000u || !ch || ch > 64u) return false;
    m->info.sr = sr; m->info.ch = ch;
    return true;
}

/* More decoded sound into left. False: that was all */
static bool mf_more(RataMediaIn* m) {
    while (!InterlockedCompareExchange(&m->stop, 0, 0)) {
        IMFSample* s = NULL;
        DWORD      fl = 0;
        LONGLONG   ts = 0;
        if (FAILED(IMFSourceReader_ReadSample(m->rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &fl, &ts, &s))) return false;
        if (fl & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) { if (s) IMFSample_Release(s); return false; }
        if (fl & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            const uint32_t sr = m->info.sr, ch = m->info.ch;
            if (!mf_format(m) || (m->r[0].b && (sr != m->info.sr || ch != m->info.ch))) { if (s) IMFSample_Release(s); m->info.sr = sr; m->info.ch = ch; return false; }
        }
        if (!s) continue;
        IMFMediaBuffer* b = NULL;
        BYTE* d = NULL;
        DWORD len = 0;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b))) {
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &d, NULL, &len))) {
                uint32_t n = len / (4u * m->info.ch), cut = 0u;
                if (m->skip_to >= 0.0) {
                    if (m->skip_at < 0.0) m->skip_at = (double)ts * 1e-7;      /* then it is counted: in MP3 the second one is not told right */
                    const double before = (m->skip_to - m->skip_at) * (double)m->info.sr;
                    m->skip_at += (double)n / (double)m->info.sr;
                    if (before >= (double)n) cut = n;
                    else { cut = before > 0.0 ? (uint32_t)(before + 0.5) : 0u; m->skip_to = -1.0; }
                }
                n -= cut;
                if (n > m->cap_left) {
                    float* q = (float*)realloc(m->left, (size_t)n * m->info.ch * 4u);
                    if (q) { m->left = q; m->cap_left = n; } else n = 0u;
                }
                if (n) memcpy(m->left, d + (size_t)cut * m->info.ch * 4u, (size_t)n * m->info.ch * 4u);
                m->n_left  = n;
                m->at_left = 0u;
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        IMFSample_Release(s);
        if (m->n_left) return true;
    }
    return false;
}

static void in_seek(RataMediaIn* m, double s) {
    if (m->own) { m->pcm.pos = (uint64_t)(s * (double)m->pcm.sr + 0.5); return; }
    reader_seek(m->rd, s > 0.1 ? s - 0.1 : 0.0);               /* the first sound after a jump is not whole yet */
    m->n_left = 0u;
    m->skip_to = s;
    m->skip_at = -1.0;
}

static uint32_t in_read(RataMediaIn* m, float* out, uint32_t n) {
    if (m->own) return pcm_read(&m->pcm, out, n);
    uint32_t done = 0u;
    while (done < n) {
        if (m->at_left >= m->n_left && !mf_more(m)) break;
        uint32_t k = m->n_left - m->at_left;
        if (k > n - done) k = n - done;
        memcpy(out + (size_t)done * m->info.ch, m->left + (size_t)m->at_left * m->info.ch, (size_t)k * m->info.ch * 4u);
        m->at_left += k;
        done += k;
    }
    return done;
}

static bool in_source(RataMediaIn* m) {
    if (pcm_open(&m->pcm, m->p->path)) { m->own = true; m->info.sr = m->pcm.sr; m->info.ch = m->pcm.ch; return true; }
    m->rd = reader_open(m->p->path, false, 0);
    if (!m->rd) return false;
    IMFMediaType* t = NULL;
    bool ok = SUCCEEDED(MFCreateMediaType(&t));
    if (ok) {
        IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
        ok = SUCCEEDED(IMFSourceReader_SetCurrentMediaType(m->rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, t)) && mf_format(m);
        IMFMediaType_Release(t);
    }
    m->skip_to = -1.0;
    return ok && mf_more(m);                                   /* with the first sound the format is sure */
}

static DWORD WINAPI in_main(LPVOID arg) {
    RataMediaIn* m = (RataMediaIn*)arg;
    HRESULT co;
    const bool mf = com_in(&co), ok = in_source(m);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    m->cap = ok ? m->info.sr / 2u + 4096u : 0u;
    for (int i = 0; i < 2 && ok; ++i) m->r[i].b = (float*)malloc((size_t)m->cap * m->info.ch * 4u);
    if (!ok || !m->r[0].b || !m->r[1].b) InterlockedExchange(&m->stop, 2);
    SetEvent(m->ev);                                           /* in_open waits for this */
    uint32_t epoch = 0u;
    double   end = 0.0;                                        /* where this time round ends, in frames of the ring */
    LONG64   made = 0;
    bool     fresh = true, quiet = false;                      /* quiet: no sound is left in it, the picture goes on */
    while (!InterlockedCompareExchange(&m->stop, 0, 0)) {
        const Tr t = tr_get(m->p);
        const double sr = (double)m->info.sr;
        Ring* r = m->cur >= 0 ? &m->r[m->cur] : NULL;
        int   next = -1;
        if (r && r->tr.playing && InterlockedCompareExchange64(&r->rp, 0, 0) - r->wp > (LONG64)(2.0 * sr)) fresh = true;      /* the computer slept */
        if (fresh || t.epoch != epoch) {
            next = m->cur == 0 ? 1 : 0;
            while (InterlockedCompareExchange(&m->in_use, 0, 0) == next && !InterlockedCompareExchange(&m->stop, 0, 0)) Sleep(0);
            r = &m->r[next];
            r->wp = r->rp = 0; r->ended = 0;
            r->tr = fresh ? tr_from_now(t) : t;
            r->no++;
            in_seek(m, r->tr.pos0);
            end   = (t.out - r->tr.pos0) * sr;
            made  = 0;
            fresh = quiet = false;
            epoch = t.epoch;
        }
        bool idle = true;
        for (int turns = 0; turns < 8 && !InterlockedCompareExchange(&m->stop, 0, 0); ++turns) {
            const LONG64 room = (LONG64)m->cap - (made - InterlockedCompareExchange64(&r->rp, 0, 0)), left = (LONG64)floor(end + 0.5) - made;
            const Tr u = tr_get(m->p);
            const bool round = u.loop && u.out - u.in > 0.02;
            if (u.epoch != epoch) break;
            if (left <= 0) {
                if (!round) { InterlockedExchange(&r->ended, 1); break; }
                in_seek(m, u.in);
                end  += (u.out - u.in) * sr;
                quiet = false;
                InterlockedExchange(&r->ended, 0);
                continue;
            }
            if (room < 1024) break;
            if (quiet && !round) { InterlockedExchange(&r->ended, 1); break; }
            const uint32_t at = (uint32_t)(made % m->cap);
            uint32_t n = m->cap - at < 2048u ? m->cap - at : 2048u;
            if (n > left) n = (uint32_t)left;
            if (n > room) n = (uint32_t)room;
            float* o = r->b + (size_t)at * m->info.ch;
            if (quiet) memset(o, 0, (size_t)n * m->info.ch * 4u);
            else {
                const uint32_t got = in_read(m, o, n);
                quiet = got < n;
                n     = got;
            }
            made += n;
            InterlockedExchange64(&r->wp, made);
            idle = false;
        }
        if (next >= 0) InterlockedExchange(&m->cur, next);
        if (idle) WaitForSingleObject(m->ev, 10);
    }
    pcm_close(&m->pcm);
    if (m->rd) IMFSourceReader_Release(m->rd);
    com_out(co, mf);
    return 0;
}

RataMediaIn* rata_media_in_open(const wchar_t* path) {
    Player* p = player_of(path);
    if (!p || !p->info.ok || !p->info.audio) return NULL;
    RataMediaIn* m = (RataMediaIn*)calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->p = p; m->info = p->info; m->cur = m->in_use = -1; m->skip_to = -1.0;
    m->ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    m->th = m->ev ? CreateThread(NULL, 0, in_main, m, 0, NULL) : NULL;
    if (m->th) {
        HANDLE w[2] = { m->ev, m->th };
        WaitForMultipleObjects(2, w, FALSE, 8000);
        if (InterlockedCompareExchange(&m->stop, 0, 0) == 0 && m->cap) return m;
    }
    rata_media_in_close(m);
    return NULL;
}

void rata_media_in_close(RataMediaIn* m) {
    if (!m) return;
    InterlockedExchange(&m->stop, 1);
    if (m->ev) SetEvent(m->ev);
    if (m->th) { WaitForSingleObject(m->th, INFINITE); CloseHandle(m->th); }
    if (m->ev) CloseHandle(m->ev);
    free(m->r[0].b); free(m->r[1].b); free(m->left);
    free(m);
}

const RataMediaInfo* rata_media_in_info(const RataMediaIn* m) { return &m->info; }

uint32_t rata_media_in_take(RataMediaIn* m, int64_t now, float* out, uint32_t cap, int64_t* t) {
    const double   sr = (double)m->info.sr;
    const uint32_t ch = m->info.ch, fade = (uint32_t)(IN_FADE_S * sr) + 1u;
    if (!m->base) m->base = now - (int64_t)(0.002 * 1e7);
    int64_t due = (int64_t)((double)(now - m->base) * 1e-7 * sr) - m->done;
    if (due <= 0) return 0u;
    if (due > (int64_t)sr) { m->done += due - cap; due = cap; m->with = NULL; }      /* nobody took it for a while */
    const uint32_t n = due < (int64_t)cap ? (uint32_t)due : cap;
    *t = m->base + (int64_t)((double)m->done * 1e7 / sr);
    memset(out, 0, (size_t)n * ch * 4u);

    LONG c;
    do { c = InterlockedCompareExchange(&m->cur, 0, 0); InterlockedExchange(&m->in_use, c); } while (c != InterlockedCompareExchange(&m->cur, 0, 0));
    Ring* r = c >= 0 ? &m->r[c] : NULL;
    if (r && (m->with != r || m->epoch != r->no)) {
        m->with  = r;
        m->epoch = r->no;
        m->f0    = (int64_t)ceil((double)(r->tr.q0 - m->base) * 1e-7 * sr);
        m->gain  = r->tr.pos0 < 0.0005 ? 1.0f : 0.0f;          /* the first moment of a file is as it is */
        if (m->sounds) { m->sounds = false; m->tail = fade; }
    }
    const bool   good = r && r->tr.playing && tr_get(m->p).epoch == r->tr.epoch;      /* or it stops, or goes somewhere else */
    const LONG64 wp   = r ? InterlockedCompareExchange64(&r->wp, 0, 0) : 0;
    LONG64       rp   = r ? r->rp : 0;
    int64_t      k    = m->done - m->f0;
    for (uint32_t i = 0u; i < n; ++i, ++k) {
        float* o = out + (size_t)i * ch;
        bool   got = false;
        if (good && k >= 0) {
            if (rp < k) { rp = k; if (m->sounds || k > 1) m->gain = 0.0f; }      /* it came late: from where it should be */
            got = rp == k && rp < wp;
        }
        if (got) {
            const float* s = r->b + (size_t)(rp % m->cap) * ch;
            for (uint32_t q = 0u; q < ch; ++q) m->last[q] = o[q] = s[q] * m->gain;
            m->gain += 1.0f / (float)fade;
            if (m->gain > 1.0f) m->gain = 1.0f;
            rp++;
        } else if (m->sounds) { m->tail = fade; m->gain = 0.0f; }
        m->sounds = got;
        if (!got && m->tail) {
            m->tail--;
            for (uint32_t q = 0u; q < ch; ++q) o[q] = m->last[q] * (float)m->tail / (float)fade;
        }
    }
    if (r) InterlockedExchange64(&r->rp, rp);
    InterlockedExchange(&m->in_use, -1);
    m->done += n;
    return n;
}

/* ---- picture --------------------------------------------------------------------------------- */

#define PICS 12
typedef struct Pic { uint8_t* b; size_t cap; double u; RataMediaPic pic; } Pic;      /* u: seconds after q0 it is due */

struct RataMediaVid {
    Player*            p;
    HANDLE             th;
    volatile LONG      stop;
    CRITICAL_SECTION   lock;
    CONDITION_VARIABLE more, room;
    Pic                q[PICS];            /* first..first + n - 1 in turn; the one being shown is apart */
    int                first, n;
    Pic                shown;
    Tr                 tr;                 /* what the ones in q are for */
    bool               any;                /* one of these was shown */
    bool               ended;
};

typedef struct VidSrc {
    IMFSourceReader* rd;
    uint32_t w, h;
    uint8_t  bits, trans, matrix, range, prim;
    double   frame;                        /* seconds each one lasts */
} VidSrc;

static bool vid_format(VidSrc* s) {
    IMFMediaType* t = NULL;
    UINT32 x = 0;
    GUID   g;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(s->rd, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t))) return false;
    shown_size(t, &s->w, &s->h);
    s->bits = SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &g)) && memcmp(&g, &MFVideoFormat_P010, sizeof(g)) == 0 ? 10u : 8u;
    if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_YUV_MATRIX, &x))) s->matrix = (uint8_t)x;
    if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_VIDEO_NOMINAL_RANGE, &x))) s->range = (uint8_t)x;
    if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_TRANSFER_FUNCTION, &x))) s->trans = trans_of(x);
    if (SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_VIDEO_PRIMARIES, &x))) s->prim = (uint8_t)x;
    IMFMediaType_Release(t);
    return s->w >= 2u && s->h >= 2u;
}

static bool vid_open(VidSrc* s, const Player* p, int way) {
    memset(s, 0, sizeof(*s));
    s->rd = reader_open(p->path, true, way);
    if (!s->rd) return false;
    IMFMediaType* n = NULL;
    UINT32 x = 0;
    if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(s->rd, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &n))) {     /* the decoder may not repeat them */
        if (SUCCEEDED(IMFMediaType_GetUINT32(n, &MF_MT_YUV_MATRIX, &x))) s->matrix = (uint8_t)x;
        if (SUCCEEDED(IMFMediaType_GetUINT32(n, &MF_MT_VIDEO_NOMINAL_RANGE, &x))) s->range = (uint8_t)x;
        if (SUCCEEDED(IMFMediaType_GetUINT32(n, &MF_MT_TRANSFER_FUNCTION, &x))) s->trans = trans_of(x);
        if (SUCCEEDED(IMFMediaType_GetUINT32(n, &MF_MT_VIDEO_PRIMARIES, &x))) s->prim = (uint8_t)x;
        IMFMediaType_Release(n);
    }
    s->frame = p->info.fps_num && p->info.fps_den ? (double)p->info.fps_den / (double)p->info.fps_num : 1.0 / 30.0;
    const GUID* k[2] = { &MFVideoFormat_P010, &MFVideoFormat_NV12 };
    for (int i = p->info.vbits > 8u ? 0 : 1; i < 2; ++i) {
        IMFMediaType* t = NULL;
        if (FAILED(MFCreateMediaType(&t))) break;
        IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, k[i]);
        const bool ok = SUCCEEDED(IMFSourceReader_SetCurrentMediaType(s->rd, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, t)) && vid_format(s);
        IMFMediaType_Release(t);
        if (ok) return true;
    }
    IMFSourceReader_Release(s->rd);
    s->rd = NULL;
    return false;
}

/* 1: one in smp, 0: the end, -1: it failed */
static int vid_read(VidSrc* s, IMFSample** smp, double* pts) {
    for (;;) {
        DWORD    fl = 0;
        LONGLONG ts = 0;
        *smp = NULL;
        if (FAILED(IMFSourceReader_ReadSample(s->rd, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL, &fl, &ts, smp)) || (fl & MF_SOURCE_READERF_ERROR)) { if (*smp) IMFSample_Release(*smp); *smp = NULL; return -1; }
        if (fl & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) vid_format(s);
        if (*smp) { *pts = (double)ts * 1e-7; return 1; }
        if (fl & MF_SOURCE_READERF_ENDOFSTREAM) return 0;
    }
}

static bool vid_copy(const VidSrc* s, IMFSample* smp, Pic* o) {
    IMFMediaBuffer* b = NULL;
    IMF2DBuffer2*   b2 = NULL;
    BYTE *d = NULL, *start = NULL;
    LONG  pitch = 0;
    DWORD len = 0;
    bool  ok = false;
    if (FAILED(IMFSample_GetBufferByIndex(smp, 0, &b))) return false;
    const int    bp = s->bits > 8u ? 2 : 1, stride = ((int)s->w * bp + 63) & ~63;
    const size_t need = (size_t)stride * (s->h + (s->h + 1u) / 2u) + 64u;
    if (o->cap < need) {
        _aligned_free(o->b);
        o->b = (uint8_t*)_aligned_malloc(need, 64);
        o->cap = o->b ? need : 0u;
    }
    const bool two = SUCCEEDED(IMFMediaBuffer_QueryInterface(b, &IID_IMF2DBuffer2, (void**)&b2)) && SUCCEEDED(IMF2DBuffer2_Lock2DSize(b2, MF2DBuffer_LockFlags_Read, &d, &pitch, &start, &len));
    if (!two && SUCCEEDED(IMFMediaBuffer_Lock(b, &d, NULL, &len))) {
        start = d;
        pitch = (LONG)(len / (s->h * 3u / 2u));
        if (pitch < (LONG)s->w * bp) { IMFMediaBuffer_Unlock(b); d = NULL; }
    }
    if (d && o->b && pitch > 0) {
        const size_t lines = (size_t)len / (size_t)pitch * 2u / 3u, wide = (size_t)s->w * (size_t)bp, uw = (size_t)(s->w + 1u) / 2u * 2u * (size_t)bp;
        if (lines >= s->h) {
            uint8_t* uv = o->b + (size_t)stride * s->h;
            for (uint32_t y = 0u; y < s->h; ++y) memcpy(o->b + (size_t)stride * y, start + (size_t)pitch * y, wide);
            for (uint32_t y = 0u; y < (s->h + 1u) / 2u; ++y) memcpy(uv + (size_t)stride * y, start + (size_t)pitch * (lines + y), uw < (size_t)pitch ? uw : (size_t)pitch);
            o->pic = (RataMediaPic){ o->b, uv, stride, (int)s->w, (int)s->h, s->bits, s->trans, s->matrix, s->range, s->prim, 0 };
            ok = true;
        }
    }
    if (two) IMF2DBuffer2_Unlock2D(b2); else if (d) IMFMediaBuffer_Unlock(b);
    if (b2) IMF2DBuffer2_Release(b2);
    IMFMediaBuffer_Release(b);
    return ok;
}

static DWORD WINAPI vid_main(LPVOID arg) {
    RataMediaVid* v = (RataMediaVid*)arg;
    HRESULT co;
    const bool mf = com_in(&co);
    int    way = 0;
    bool   fresh = true;
    VidSrc s;
    Pic    mine;
    double lap_u = 0.0, lap_at = 0.0, want = 0.0;              /* this time round began lap_u after q0, at lap_at of the file; want: from where they are good */
    uint32_t epoch = 0u;
    memset(&mine, 0, sizeof(mine));
    memset(&s, 0, sizeof(s));
    while (mf && way < 3 && !vid_open(&s, v->p, way)) way++;
    if (!s.rd) InterlockedExchange(&v->stop, 2);
    while (!InterlockedCompareExchange(&v->stop, 0, 0)) {
        const Tr t = tr_get(v->p);
        if (fresh || t.epoch != epoch) {
            const bool on = !fresh && t.on && t.epoch == epoch + 1u;
            EnterCriticalSection(&v->lock);
            if (on) {                                          /* the same, stopped or going again: what was read is still good */
                const double gone = v->tr.playing && t.at > v->tr.q0 ? (double)(t.at - v->tr.q0) * 1e-7 : 0.0;
                for (int i = 0; i < v->n; ++i) v->q[(v->first + i) % PICS].u -= gone;
                lap_u -= gone;
                v->tr  = t;
            } else {
                v->tr   = fresh ? tr_from_now(t) : t;
                v->n    = 0;
                v->any  = v->ended = false;
                lap_u   = 0.0;
                lap_at  = want = v->tr.pos0;
            }
            const double to = v->tr.pos0;
            LeaveCriticalSection(&v->lock);
            if (!on) reader_seek(s.rd, to);
            WakeConditionVariable(&v->more);
            fresh = false;
            epoch = t.epoch;
        }
        const bool round = t.loop && t.out - t.in > 0.02;
        EnterCriticalSection(&v->lock);
        const size_t fb = (size_t)s.w * s.h * (s.bits > 8u ? 3u : 2u);
        const int  most = fb ? (int)(100000000u / fb) : PICS;
        const bool over = v->ended, full = v->n >= (most < 3 ? 3 : most > PICS ? PICS : most);
        if (full || (over && !round)) SleepConditionVariableCS(&v->room, &v->lock, 20);
        LeaveCriticalSection(&v->lock);
        if (full || (over && !round)) continue;

        IMFSample* smp = NULL;
        double pts = 0.0;
        const int r = over ? 0 : vid_read(&s, &smp, &pts);
        bool bad = r < 0;
        if (r == 0 || (r > 0 && pts >= t.out - 0.0005)) {
            if (smp) IMFSample_Release(smp);
            if (round) {
                lap_u += t.out - lap_at;
                lap_at = want = t.in;
                reader_seek(s.rd, t.in);
            }
            EnterCriticalSection(&v->lock);
            v->ended = !round;
            LeaveCriticalSection(&v->lock);
            continue;
        }
        if (!bad) {
            const double u = lap_u + pts - lap_at, late = v->tr.playing ? (double)(now_hns() - v->tr.q0) * 1e-7 - u : 0.0;
            if (pts + 0.75 * s.frame <= want || (late > 0.25 && v->n > 0)) {      /* from the last whole one to where it has to be; or too late for anyone to see */
                IMFSample_Release(smp);
                if (late > 2.0 && v->any) fresh = true;
                continue;
            }
            bad = !vid_copy(&s, smp, &mine);
            IMFSample_Release(smp);
            mine.u = u;
        }
        if (bad) {                                             /* the graphics card may have gone, or gives what can't be read: another way */
            IMFSourceReader_Release(s.rd);
            s.rd = NULL;
            do way++; while (way < 3 && !vid_open(&s, v->p, way));
            if (!s.rd) InterlockedExchange(&v->stop, 2);
            fresh = true;
            continue;
        }
        EnterCriticalSection(&v->lock);
        const int at = (v->first + v->n) % PICS;
        const Pic old = v->q[at];
        v->q[at] = mine;
        v->n++;
        mine = old;
        LeaveCriticalSection(&v->lock);
        WakeConditionVariable(&v->more);
    }
    if (s.rd) IMFSourceReader_Release(s.rd);
    _aligned_free(mine.b);
    com_out(co, mf);
    return 0;
}

RataMediaVid* rata_media_vid_open(const wchar_t* path) {
    Player* p = player_of(path);
    if (!p || !p->info.ok || !p->info.video) return NULL;
    RataMediaVid* v = (RataMediaVid*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->p = p;
    InitializeCriticalSection(&v->lock);
    InitializeConditionVariable(&v->more);
    InitializeConditionVariable(&v->room);
    v->th = CreateThread(NULL, 0, vid_main, v, 0, NULL);
    if (v->th) return v;
    rata_media_vid_close(v);
    return NULL;
}

void rata_media_vid_close(RataMediaVid* v) {
    if (!v) return;
    InterlockedExchange(&v->stop, 1);
    WakeConditionVariable(&v->room);
    if (v->th) { WaitForSingleObject(v->th, INFINITE); CloseHandle(v->th); }
    for (int i = 0; i < PICS; ++i) _aligned_free(v->q[i].b);
    _aligned_free(v->shown.b);
    DeleteCriticalSection(&v->lock);
    free(v);
}

bool rata_media_vid_next(RataMediaVid* v, RataMediaPic* out, DWORD wait_ms) {
    const int64_t until = now_hns() + (int64_t)wait_ms * 10000;
    bool got = false;
    EnterCriticalSection(&v->lock);
    for (;;) {
        const int64_t now = now_hns();
        const double  u   = v->tr.playing ? (double)(now - v->tr.q0) * 1e-7 : 0.0;
        int take = 0;                                          /* as many as are due; the first one at once */
        while (take < v->n && (v->q[(v->first + take) % PICS].u <= u + 0.0005)) take++;
        if (!take && v->n && !v->any) take = 1;
        if (take) {
            const int at = (v->first + take - 1) % PICS;
            const Pic old = v->shown;
            v->shown = v->q[at];
            v->q[at] = old;
            v->first = (v->first + take) % PICS;
            v->n -= take;
            v->any = true;
            *out = v->shown.pic;
            out->t = v->tr.playing ? v->tr.q0 + (int64_t)(v->shown.u * 1e7) : now;
            if (out->t > now) out->t = now;
            got = true;
            break;
        }
        int64_t left = until - now;
        if (left <= 0 || v->stop) break;
        if (v->tr.playing && v->n) {
            const int64_t due = v->tr.q0 + (int64_t)(v->q[v->first].u * 1e7) - now;
            if (due < left) left = due > 0 ? due : 0;
        }
        SleepConditionVariableCS(&v->more, &v->lock, (DWORD)((left + 5000) / 10000));
    }
    LeaveCriticalSection(&v->lock);
    if (got) WakeConditionVariable(&v->room);
    return got;
}
