#define COBJMACROS
#include "stream/rata_videnc.h"

#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <strmif.h>
#include <codecapi.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* GUIDs from wmcodecdsp.h / codecapi.h / strmif.h / mfapi.h, here so no extra import library is
   needed */
static const GUID kClsidH264Enc   = { 0x6ca50344, 0x051a, 0x4ded, { 0x97, 0x79, 0xa4, 0x33, 0x05, 0x16, 0x5e, 0x35 } };
static const GUID kIidCodecApi    = { 0x901db4c7, 0x31ce, 0x41a2, { 0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda } };
static const GUID kAdapterLuid    = { 0x1d39518c, 0xe220, 0x4da8, { 0xa0, 0x7f, 0xba, 0x17, 0x25, 0x52, 0xd6, 0xb1 } };
static const GUID kApiRateMode    = { 0x1c0608e9, 0x370c, 0x4710, { 0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23 } };
static const GUID kApiQuality     = { 0xfcbf57a3, 0x7ea5, 0x4b0c, { 0x96, 0x44, 0x69, 0xb4, 0x0c, 0x39, 0xc3, 0x91 } };
static const GUID kApiMeanBitRate = { 0xf7222374, 0x2144, 0x4815, { 0xb5, 0x50, 0xa3, 0x7f, 0x8e, 0x12, 0xee, 0x52 } };
static const GUID kApiMaxBitRate  = { 0x9651eae4, 0x39b9, 0x4ebf, { 0x85, 0xef, 0xd7, 0xf4, 0x44, 0xec, 0x74, 0x65 } };
static const GUID kApiBufferSize  = { 0x0db96574, 0xb6a4, 0x4c8b, { 0x81, 0x06, 0x37, 0x73, 0xde, 0x03, 0x10, 0xcd } };
static const GUID kApiGopSize     = { 0x95f31b26, 0x95a4, 0x41aa, { 0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1 } };
static const GUID kApiBFrames     = { 0x8d390aac, 0xdc5c, 0x4200, { 0xb5, 0x7f, 0x81, 0x4d, 0x04, 0xba, 0xba, 0xb2 } };
static const GUID kApiLowLatency  = { 0x9c27891a, 0xed7a, 0x40e1, { 0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee } };
static const GUID kApiForceKey    = { 0x398c1b98, 0x8353, 0x475a, { 0x9e, 0xf2, 0x8f, 0x26, 0x5d, 0x26, 0x03, 0x45 } };
static const GUID kApiQvsSpeed    = { 0x98332df8, 0x03cd, 0x476b, { 0x89, 0xfa, 0x3f, 0x9e, 0x44, 0x2d, 0xec, 0x9f } };
static const GUID kApiCabac       = { 0xee6cad62, 0xd305, 0x4248, { 0xa5, 0x0e, 0xe1, 0xb2, 0x55, 0xf7, 0xca, 0xf8 } };

#define PS_MAX 512                       /* longest parameter set kept */

static bool api_set_u32(ICodecAPI* api, const GUID* key, ULONG v) {
    if (!api) return false;
    VARIANT var;
    VariantInit(&var);
    var.vt    = VT_UI4;
    var.ulVal = v;
    return SUCCEEDED(ICodecAPI_SetValue(api, key, &var));
}
static bool api_set_bool(ICodecAPI* api, const GUID* key, bool v) {
    if (!api) return false;
    VARIANT var;
    VariantInit(&var);
    var.vt      = VT_BOOL;
    var.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE;
    return SUCCEEDED(ICodecAPI_SetValue(api, key, &var));
}
/* Value in use, -1 when the encoder does not tell */
static int api_get_u32(ICodecAPI* api, const GUID* key) {
    VARIANT var;
    VariantInit(&var);
    if (!api || FAILED(ICodecAPI_GetValue(api, key, &var))) return -1;
    int v = var.vt == VT_UI4 ? (int)var.ulVal : -1;
    VariantClear(&var);
    return v;
}

/* Events of an asynchronous (hardware) transform, counted as they arrive */
typedef struct EvSink {
    IMFAsyncCallback        cb;          /* first: this is the COM object */
    volatile LONG           refs;
    IMFMediaEventGenerator* gen;
    HANDLE                  ev;
    volatile LONG           need, have, drained, dead;
} EvSink;

static HRESULT STDMETHODCALLTYPE ev_qi(IMFAsyncCallback* self, REFIID iid, void** out) {
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IMFAsyncCallback)) {
        *out = self;
        InterlockedIncrement(&((EvSink*)self)->refs);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE ev_addref(IMFAsyncCallback* self) { return (ULONG)InterlockedIncrement(&((EvSink*)self)->refs); }
static ULONG STDMETHODCALLTYPE ev_release(IMFAsyncCallback* self) {
    EvSink* s = (EvSink*)self;
    LONG n = InterlockedDecrement(&s->refs);
    if (n == 0) {
        if (s->gen) IMFMediaEventGenerator_Release(s->gen);
        if (s->ev) CloseHandle(s->ev);
        free(s);
    }
    return (ULONG)n;
}
static HRESULT STDMETHODCALLTYPE ev_params(IMFAsyncCallback* self, DWORD* fl, DWORD* q) {
    (void)self; (void)fl; (void)q;
    return E_NOTIMPL;
}
static HRESULT STDMETHODCALLTYPE ev_invoke(IMFAsyncCallback* self, IMFAsyncResult* res) {
    EvSink* s = (EvSink*)self;
    IMFMediaEvent* e = NULL;
    HRESULT hr = IMFMediaEventGenerator_EndGetEvent(s->gen, res, &e);
    if (SUCCEEDED(hr) && e) {
        MediaEventType t = MEUnknown;
        IMFMediaEvent_GetType(e, &t);
        if (t == METransformNeedInput)          InterlockedIncrement(&s->need);
        else if (t == METransformHaveOutput)    InterlockedIncrement(&s->have);
        else if (t == METransformDrainComplete) InterlockedExchange(&s->drained, 1);
        else if (t == MEError)                  InterlockedExchange(&s->dead, 1);
        IMFMediaEvent_Release(e);
        hr = IMFMediaEventGenerator_BeginGetEvent(s->gen, self, NULL);
    }
    if (FAILED(hr)) InterlockedExchange(&s->dead, 1);
    SetEvent(s->ev);
    return S_OK;
}
static IMFAsyncCallbackVtbl g_ev_vtbl = { ev_qi, ev_addref, ev_release, ev_params, ev_invoke };

struct RataVideoEnc {
    RataVideoEncOpts      o;
    IMFTransform*         mft;
    ICodecAPI*            api;
    EvSink*               ev;            /* NULL: synchronous (software) transform */
    ID3D11Device*         dev;
    IMFDXGIDeviceManager* mgr;
    DWORD                 out_size;
    bool                  provides;
    uint8_t               ps[3][PS_MAX]; /* VPS (HEVC), SPS, PPS */
    size_t                ps_len[3];
    uint8_t               ps_in[3][PS_MAX];   /* the same as the encoder wrote them */
    size_t                in_len[3];
    bool                  ps_changed;
    uint8_t*              buf;           /* length-prefixed frame being built */
    size_t                buf_cap;
    int64_t               last_dts;
    int64_t               first_pts;     /* of the first frame given */
    int64_t               shift;         /* what the encoder adds to every time (B-frames) */
    bool                  got_in, got_out;
    RataVideoEncInfo      info;
};

/* Output sample for transforms that do not allocate their own */
static IMFSample* make_sample(DWORD size) {
    IMFSample* s = NULL;
    IMFMediaBuffer* b = NULL;
    if (FAILED(MFCreateSample(&s))) return NULL;
    if (FAILED(MFCreateMemoryBuffer(size ? size : 1u << 20, &b))) { IMFSample_Release(s); return NULL; }
    IMFSample_AddBuffer(s, b);
    IMFMediaBuffer_Release(b);
    return s;
}

static bool buf_grow(RataVideoEnc* e, size_t need) {
    if (need <= e->buf_cap) return true;
    size_t cap = e->buf_cap ? e->buf_cap : 1u << 18;
    while (cap < need) cap *= 2;
    uint8_t* p = (uint8_t*)realloc(e->buf, cap);
    if (!p) return false;
    e->buf = p;
    e->buf_cap = cap;
    return true;
}

/* ---- Parameter sets ------------------------------------------------------------------- */
typedef struct Bits { const uint8_t* p; size_t n, pos; bool bad; } Bits;      /* pos in bits */

static uint32_t bit1(Bits* b) {
    if (b->pos >= b->n * 8u) { b->bad = true; return 0; }
    uint32_t v = (b->p[b->pos >> 3] >> (7 - (b->pos & 7))) & 1u;
    b->pos++;
    return v;
}
static uint32_t bitn(Bits* b, int n) { uint32_t v = 0; while (n-- > 0) v = (v << 1) | bit1(b); return v; }
static uint32_t bit_ue(Bits* b) {
    int z = 0;
    while (!bit1(b)) if (b->bad || ++z > 31) { b->bad = true; return 0; }
    return z ? ((1u << z) - 1u + bitn(b, z)) : 0u;
}
static int32_t bit_se(Bits* b) { uint32_t v = bit_ue(b); return (v & 1u) ? (int32_t)(v / 2u + 1u) : -(int32_t)(v / 2u); }

/* Takes out the emulation prevention bytes */
static size_t nal_unescape(const uint8_t* p, size_t n, uint8_t* out) {
    size_t k = 0;
    int z = 0;
    for (size_t i = 0; i < n; ++i) {
        if (z >= 2 && p[i] == 3) { z = 0; continue; }
        z = p[i] ? 0 : z + 1;
        out[k++] = p[i];
    }
    return k;
}
static void put_bits(uint8_t* out, size_t* pos, uint32_t v, int n) {
    while (n-- > 0) {
        if ((v >> n) & 1u) out[*pos >> 3] |= (uint8_t)(0x80u >> (*pos & 7));
        (*pos)++;
    }
}

/* Reads profile and level of the H.264 SPS. When it does not say which colours it carries,
   BT.709 limited range is written into it (players otherwise guess from the size). */
static void h264_sps(RataVideoEnc* e) {
    uint8_t r[PS_MAX];
    size_t n = nal_unescape(e->ps[1], e->ps_len[1], r);
    Bits b = { r, n, 8, false };
    uint32_t profile = bitn(&b, 8);
    bitn(&b, 8);
    uint32_t level = bitn(&b, 8);
    bit_ue(&b);
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244) {
        uint32_t cf = bit_ue(&b);
        if (cf == 3) bit1(&b);
        bit_ue(&b); bit_ue(&b); bit1(&b);
        if (bit1(&b)) {                                   /* scaling lists */
            for (int i = 0; i < (cf == 3 ? 12 : 8); ++i) {
                if (!bit1(&b)) continue;
                int last = 8, next = 8;
                for (int k = 0; k < (i < 6 ? 16 : 64); ++k) {
                    if (next) next = (last + bit_se(&b)) & 255;
                    if (next) last = next;
                }
            }
        }
    }
    bit_ue(&b);
    uint32_t poc = bit_ue(&b);
    if (poc == 0) bit_ue(&b);
    else if (poc == 1) {
        bit1(&b); bit_se(&b); bit_se(&b);
        uint32_t k = bit_ue(&b);
        while (k-- > 0 && !b.bad) bit_se(&b);
    }
    bit_ue(&b); bit1(&b); bit_ue(&b); bit_ue(&b);
    if (!bit1(&b)) bit1(&b);
    bit1(&b);
    if (bit1(&b)) { bit_ue(&b); bit_ue(&b); bit_ue(&b); bit_ue(&b); }
    if (b.bad) return;
    e->info.profile = (int)profile;
    e->info.level   = (int)level;

    size_t   head   = b.pos;                  /* bits kept as they are */
    bool     vui    = bit1(&b) != 0, type = false, colour = false;
    uint32_t vfmt   = 5, full = 0;
    if (vui) {
        if (bit1(&b) && bitn(&b, 8) == 255) bitn(&b, 32);
        if (bit1(&b)) bit1(&b);
        head = b.pos;
        type = bit1(&b) != 0;
        if (type) {
            vfmt   = bitn(&b, 3);
            full   = bit1(&b);
            colour = bit1(&b) != 0;
            if (colour) bitn(&b, 24);
        }
    }
    size_t tail = b.pos;                      /* where the kept bits go on */
    if (b.bad || colour) return;
    size_t end = n * 8u;                      /* just before the stop bit */
    while (end > tail && !((r[(end - 1) >> 3] >> (7 - ((end - 1) & 7))) & 1u)) end--;
    if (end <= tail) return;
    end--;

    uint8_t w[PS_MAX + 16];
    memset(w, 0, sizeof(w));
    size_t pos = 0;
    Bits c = { r, n, 0, false };
    while (c.pos < head) put_bits(w, &pos, bit1(&c), 1);
    if (!vui) put_bits(w, &pos, 4u, 3);       /* VUI present; no aspect ratio, no overscan */
    put_bits(w, &pos, 1u, 1);
    put_bits(w, &pos, vfmt, 3);
    put_bits(w, &pos, full, 1);
    put_bits(w, &pos, 1u, 1);
    put_bits(w, &pos, 0x010101u, 24);         /* primaries, transfer, matrix: BT.709 */
    if (!vui) put_bits(w, &pos, 0u, 6);       /* chroma place, timing, two HRD, picture structure, restrictions */
    else { c.pos = tail; while (c.pos < end) put_bits(w, &pos, bit1(&c), 1); }
    put_bits(w, &pos, 1u, 1);

    uint8_t esc[PS_MAX];
    size_t  wn = (pos + 7) / 8, k = 0;
    int     z = 0;
    for (size_t i = 0; i < wn; ++i) {
        if (k + 2 > sizeof(esc)) return;
        if (z >= 2 && w[i] <= 3) { esc[k++] = 3; z = 0; }
        esc[k++] = w[i];
        z = w[i] ? 0 : z + 1;
    }
    memcpy(e->ps[1], esc, k);
    e->ps_len[1] = k;
    e->info.colour_added = true;
}

static void h264_pps(RataVideoEnc* e) {
    uint8_t r[PS_MAX];
    size_t n = nal_unescape(e->ps[2], e->ps_len[2], r);
    Bits b = { r, n, 8, false };
    bit_ue(&b); bit_ue(&b);
    uint32_t cabac = bit1(&b);
    if (!b.bad) e->info.cabac = (int)cabac;
}

/* Lowest HEVC level (times 30) that allows the size and frame rate */
static uint8_t hevc_level(const RataVideoEncOpts* o) {
    static const struct { uint8_t idc; uint32_t size; double rate; } kLv[] = {
        { 90, 552960, 16588800.0 },     { 93, 983040, 33177600.0 },     { 120, 2228224, 66846720.0 },
        { 123, 2228224, 133693440.0 },  { 150, 8912896, 267386880.0 },  { 153, 8912896, 534773760.0 },
        { 156, 8912896, 1069547520.0 }, { 180, 35651584, 1069547520.0 }, { 183, 35651584, 2139095040.0 } };
    uint32_t px = ((o->w + 15u) & ~15u) * ((o->h + 15u) & ~15u);
    double   rate = (double)px * o->fps_num / o->fps_den;
    for (size_t i = 0; i < sizeof(kLv) / sizeof(kLv[0]); ++i) if (px <= kLv[i].size && rate <= kLv[i].rate) return kLv[i].idc;
    return 186;
}

/* Index in an escaped parameter set of the byte that is the `at`-th once unescaped */
static size_t escaped_index(const uint8_t* p, size_t n, size_t at) {
    int z = 0;
    for (size_t i = 0, k = 0; i < n; ++i) {
        if (z >= 2 && p[i] == 3) { z = 0; continue; }
        z = p[i] ? 0 : z + 1;
        if (k++ == at) return i;
    }
    return n;
}

/* Profile and level: after two bytes of header and one of ids (four more in the VPS). The
   Windows software encoder writes level 0.4 whatever the size: replaced by the right one. */
static void hevc_ps_level(RataVideoEnc* e, int ps) {
    uint8_t r[PS_MAX];
    size_t at = ps == 0 ? 17 : 14, n = nal_unescape(e->ps[ps], e->ps_len[ps], r);
    if (n <= at) return;
    if (r[at] < 30 && r[at] > 3) {
        size_t i = escaped_index(e->ps[ps], e->ps_len[ps], at);
        if (i < e->ps_len[ps]) e->ps[ps][i] = r[at] = hevc_level(&e->o);
    }
    if (ps == 1) { e->info.profile = r[3] & 31; e->info.level = r[14]; }
}

static void keep_ps(RataVideoEnc* e, int i, const uint8_t* p, size_t len) {
    if (len > PS_MAX) return;
    if (e->in_len[i] == len && memcmp(e->ps_in[i], p, len) == 0) return;      /* encoders repeat them on every keyframe */
    memcpy(e->ps_in[i], p, len);
    memcpy(e->ps[i], p, len);
    e->in_len[i] = e->ps_len[i] = len;
    if (e->o.hevc)   { if (i < 2) hevc_ps_level(e, i); }
    else if (i == 1) h264_sps(e);
    else             h264_pps(e);
    e->ps_changed = true;
}

/* Annex-B -> length-prefixed NAL units; parameter sets are kept for the configuration record,
   access unit delimiters dropped */
static size_t annexb_to_lp(RataVideoEnc* e, const uint8_t* p, size_t n, bool* key) {
    size_t out = 0, i = 0;
    *key = false;
    while (i + 3 <= n && !(p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)) i++;
    while (i + 3 <= n) {
        size_t s = i + 3, j = s;
        while (j + 3 <= n && !(p[j] == 0 && p[j + 1] == 0 && p[j + 2] == 1)) j++;
        size_t end = (j + 3 <= n) ? j : n;
        while (end > s && p[end - 1] == 0) end--;     /* zero bytes before the next start code */
        size_t len = end - s;
        if (len > 0) {
            int  t  = e->o.hevc ? ((p[s] >> 1) & 0x3F) : (p[s] & 0x1F);
            int  ps = -1;
            bool aud;
            if (e->o.hevc) {
                if (t >= 32 && t <= 34) ps = t - 32;
                aud = t == 35;
                if (t >= 16 && t <= 21) *key = true;
            } else {
                if (t == 7 || t == 8) ps = t - 6;
                aud = t == 9;
                if (t == 5) *key = true;
            }
            if (ps >= 0) keep_ps(e, ps, p + s, len);
            else if (!aud) {
                if (!buf_grow(e, out + 4 + len)) return 0;
                e->buf[out]     = (uint8_t)(len >> 24);
                e->buf[out + 1] = (uint8_t)(len >> 16);
                e->buf[out + 2] = (uint8_t)(len >> 8);
                e->buf[out + 3] = (uint8_t)len;
                memcpy(e->buf + out + 4, p + s, len);
                out += 4 + len;
            }
        }
        i = j;
    }
    return out;
}

/* ---- Encoders of this computer -------------------------------------------------------- */
typedef HRESULT (WINAPI *MftEnum2Fn)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO*, const MFT_REGISTER_TYPE_INFO*,
                                     IMFAttributes*, IMFActivate***, UINT32*);

#define HW_PER_ADAPTER 8

/* Hardware encoders of one display adapter, the maker's own before the ones Windows adds */
static int hw_encoders(IDXGIAdapter1* ad, bool hevc, IMFActivate** out) {
    HMODULE m = GetModuleHandleW(L"mfplat.dll");
    FARPROC fp = m ? GetProcAddress(m, "MFTEnum2") : NULL;        /* Windows 10 1703 */
    DXGI_ADAPTER_DESC1 d;
    if (!fp || FAILED(IDXGIAdapter1_GetDesc1(ad, &d)) || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) return 0;
    MftEnum2Fn enum2;
    memcpy(&enum2, &fp, sizeof(enum2));
    IMFAttributes* at = NULL;
    if (FAILED(MFCreateAttributes(&at, 1))) return 0;
    IMFAttributes_SetBlob(at, &kAdapterLuid, (const UINT8*)&d.AdapterLuid, sizeof(d.AdapterLuid));
    MFT_REGISTER_TYPE_INFO in = { MFMediaType_Video, MFVideoFormat_NV12 };
    MFT_REGISTER_TYPE_INFO ot = { MFMediaType_Video, hevc ? MFVideoFormat_HEVC : MFVideoFormat_H264 };
    IMFActivate** a = NULL;
    UINT32 n = 0;
    HRESULT hr = enum2(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER, &in, &ot, at, &a, &n);
    IMFAttributes_Release(at);
    if (FAILED(hr)) return 0;
    wchar_t mine[32];
    swprintf(mine, 32, L"VEN_%04X", (unsigned)d.VendorId);
    int k = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (UINT32 i = 0; i < n && k < HW_PER_ADAPTER; ++i) {
            wchar_t ven[32] = L"";
            IMFActivate_GetString(a[i], &MFT_ENUM_HARDWARE_VENDOR_ID_Attribute, ven, 32, NULL);
            bool own = _wcsicmp(ven, mine) == 0;
            if (pass == 0 ? own : (!own && _wcsicmp(ven, L"VEN_1414") == 0)) { IMFActivate_AddRef(a[i]); out[k++] = a[i]; }
        }
    }
    for (UINT32 i = 0; i < n; ++i) IMFActivate_Release(a[i]);
    CoTaskMemFree(a);
    return k;
}

static void adapter_name(IDXGIAdapter1* ad, char out[RATA_VIDEO_ENGINE_NAME]) {
    DXGI_ADAPTER_DESC1 d;
    memset(out, 0, RATA_VIDEO_ENGINE_NAME);
    if (SUCCEEDED(IDXGIAdapter1_GetDesc1(ad, &d)))
        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, out, RATA_VIDEO_ENGINE_NAME - 1, NULL, NULL);
}

int rata_video_engines(bool hevc, char names[][RATA_VIDEO_ENGINE_NAME], int max) {
    IDXGIFactory1* fac = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&fac))) return 0;
    int n = 0;
    IDXGIAdapter1* ad = NULL;
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(fac, i, &ad) == S_OK; ++i) {
        IMFActivate* a[HW_PER_ADAPTER];
        int k = hw_encoders(ad, hevc, a);
        /* A listed encoder may still refuse to start (NVIDIA on laptops where the program runs on
           the other adapter) */
        bool works = false;
        for (int j = 0; j < k; ++j) {
            IMFTransform* t = NULL;
            if (!works && SUCCEEDED(IMFActivate_ActivateObject(a[j], &IID_IMFTransform, (void**)&t)) && t) {
                works = true;
                IMFTransform_Release(t);
            }
            IMFActivate_ShutdownObject(a[j]);
            IMFActivate_Release(a[j]);
        }
        if (works && n < max) {
            adapter_name(ad, names[n]);
            bool dup = false;
            for (int j = 0; j < n; ++j) if (strcmp(names[j], names[n]) == 0) dup = true;
            if (!dup) n++;
        }
        IDXGIAdapter1_Release(ad);
    }
    IDXGIFactory1_Release(fac);
    return n;
}

#define ENGINES_MAX 8
static struct { char name[ENGINES_MAX][RATA_VIDEO_ENGINE_NAME]; int n; } s_engines[2];
static volatile LONG s_engines_state;   /* 0 not asked for, 1 looking, 2 known */

static DWORD WINAPI engines_thread(LPVOID arg) {
    (void)arg;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        for (int h = 0; h < 2; ++h) s_engines[h].n = rata_video_engines(h == 1, s_engines[h].name, ENGINES_MAX);
        MFShutdown();
    }
    if (SUCCEEDED(co)) CoUninitialize();
    InterlockedExchange(&s_engines_state, 2);
    return 0;
}

int rata_video_engine_list(bool hevc, int wait_ms, char names[][RATA_VIDEO_ENGINE_NAME], int max) {
    if (InterlockedCompareExchange(&s_engines_state, 1, 0) == 0) {
        HANDLE t = CreateThread(NULL, 0, engines_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
        else   InterlockedExchange(&s_engines_state, 0);
    }
    ULONGLONG end = GetTickCount64() + (ULONGLONG)(wait_ms > 0 ? wait_ms : 0);
    while (InterlockedCompareExchange(&s_engines_state, 2, 2) != 2) {
        if (GetTickCount64() >= end) return -1;
        Sleep(5);
    }
    int n = s_engines[hevc].n < max ? s_engines[hevc].n : max;
    for (int i = 0; i < n; ++i) memcpy(names[i], s_engines[hevc].name[i], RATA_VIDEO_ENGINE_NAME);
    return n;
}
/* ---- Opening -------------------------------------------------------------------------- */
static void mt_pair(IMFMediaType* m, const GUID* k, uint32_t a, uint32_t b) { IMFMediaType_SetUINT64(m, k, ((UINT64)a << 32) | b); }

static HRESULT video_type(const RataVideoEncOpts* o, bool out, uint32_t profile, IMFMediaType** res) {
    IMFMediaType* m = NULL;
    HRESULT hr = MFCreateMediaType(&m);
    if (FAILED(hr)) return hr;
    IMFMediaType_SetGUID(m, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(m, &MF_MT_SUBTYPE, !out ? &MFVideoFormat_NV12 : (o->hevc ? &MFVideoFormat_HEVC : &MFVideoFormat_H264));
    mt_pair(m, &MF_MT_FRAME_SIZE, o->w, o->h);
    mt_pair(m, &MF_MT_FRAME_RATE, o->fps_num, o->fps_den);
    mt_pair(m, &MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    IMFMediaType_SetUINT32(m, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    IMFMediaType_SetUINT32(m, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    IMFMediaType_SetUINT32(m, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    IMFMediaType_SetUINT32(m, &MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    IMFMediaType_SetUINT32(m, &MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    if (out) {
        IMFMediaType_SetUINT32(m, &MF_MT_AVG_BITRATE, o->kbps * 1000u);
        IMFMediaType_SetUINT32(m, &MF_MT_MPEG2_PROFILE, profile);
    }
    *res = m;
    return S_OK;
}

static uint32_t gop_frames(const RataVideoEncOpts* o) {
    if (!o->keyint_ms) return 0u;
    uint32_t g = (uint32_t)(((uint64_t)o->keyint_ms * o->fps_num + 500ull * o->fps_den) / (1000ull * o->fps_den));
    return g ? g : 1u;
}

static void encoder_free(RataVideoEnc* e) {
    if (e->mft) {
        IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        IMFShutdown* sd = NULL;
        if (e->ev && SUCCEEDED(IMFTransform_QueryInterface(e->mft, &IID_IMFShutdown, (void**)&sd)) && sd) {
            IMFShutdown_Shutdown(sd);              /* ends the pending event wait */
            IMFShutdown_Release(sd);
        }
    }
    if (e->ev)  { IMFAsyncCallback_Release(&e->ev->cb); e->ev = NULL; }
    if (e->api) { ICodecAPI_Release(e->api); e->api = NULL; }
    if (e->mft) { IMFTransform_Release(e->mft); e->mft = NULL; }
    if (e->mgr) { IMFDXGIDeviceManager_Release(e->mgr); e->mgr = NULL; }
    if (e->dev) { ID3D11Device_Release(e->dev); e->dev = NULL; }
}

/* Configures e->mft (just created) and starts it */
static HRESULT encoder_setup(RataVideoEnc* e) {
    const RataVideoEncOpts* o = &e->o;
    bool async = false;
    IMFAttributes* at = NULL;
    if (SUCCEEDED(IMFTransform_GetAttributes(e->mft, &at)) && at) {
        UINT32 v = 0;
        if (SUCCEEDED(IMFAttributes_GetUINT32(at, &MF_TRANSFORM_ASYNC, &v)) && v) {
            async = true;
            IMFAttributes_SetUINT32(at, &MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
        }
        IMFAttributes_Release(at);
    }
    if (e->mgr) IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)e->mgr);
    IMFTransform_QueryInterface(e->mft, &kIidCodecApi, (void**)&e->api);

    /* Rate control and B-frames go before the output type */
    if (o->rc == 2) {
        api_set_u32(e->api, &kApiRateMode, 3);
        api_set_u32(e->api, &kApiQuality, o->quality);
    } else if (o->rc == 1) {
        api_set_u32(e->api, &kApiRateMode, 0);
        api_set_u32(e->api, &kApiMaxBitRate, o->kbps * 1000u);      /* AMD goes by this one, not by the average */
        api_set_u32(e->api, &kApiBufferSize, o->kbps * 125u);       /* one second, in bytes */
    } else if (o->max_kbps) {
        api_set_u32(e->api, &kApiRateMode, 1);                      /* peak constrained */
        api_set_u32(e->api, &kApiMaxBitRate, (o->max_kbps > o->kbps ? o->max_kbps : o->kbps) * 1000u);
    } else {
        api_set_u32(e->api, &kApiRateMode, 2);                      /* unconstrained */
    }
    api_set_u32(e->api, &kApiMeanBitRate, o->kbps * 1000u);
    if (gop_frames(o)) api_set_u32(e->api, &kApiGopSize, gop_frames(o));
    for (uint32_t b = o->bframes; !api_set_u32(e->api, &kApiBFrames, b) && b > 0; --b) {}    /* as many as it takes */
    /* Low latency only in software: AMD's hardware encoder drops frames and breaks the chroma
       of reference frames with it */
    if (o->live && !async) api_set_bool(e->api, &kApiLowLatency, true);
    /* The Windows H.264 encoder at exactly 100 with the High profile writes a stream that
       decodes to garbage (its 8x8 transform; seen on Windows 11 26200); 99 is right */
    api_set_u32(e->api, &kApiQvsSpeed, !async && !o->hevc && o->speed > 99 ? 99u : o->speed);
    if (!o->hevc) api_set_bool(e->api, &kApiCabac, o->profile != 2);

    static const uint32_t kH264Prof[3] = { 100, 77, 66 };
    uint32_t prof = o->hevc ? 1u : kH264Prof[o->profile < 3 ? o->profile : 0];
    IMFMediaType *ot = NULL, *it = NULL;
    HRESULT hr = video_type(o, true, prof, &ot);
    if (SUCCEEDED(hr)) {
        hr = IMFTransform_SetOutputType(e->mft, 0, ot, 0);
        if (FAILED(hr) && prof == 100) {
            IMFMediaType_SetUINT32(ot, &MF_MT_MPEG2_PROFILE, 77);
            hr = IMFTransform_SetOutputType(e->mft, 0, ot, 0);
        }
        if (FAILED(hr)) {
            IMFMediaType_DeleteItem(ot, &MF_MT_MPEG2_PROFILE);
            hr = IMFTransform_SetOutputType(e->mft, 0, ot, 0);
        }
        IMFMediaType_Release(ot);
    }
    if (SUCCEEDED(hr)) hr = video_type(o, false, 0, &it);
    if (SUCCEEDED(hr)) {
        hr = IMFTransform_SetInputType(e->mft, 0, it, 0);
        IMFMediaType_Release(it);
    }
    if (FAILED(hr)) return hr;

    MFT_OUTPUT_STREAM_INFO si;
    memset(&si, 0, sizeof(si));
    IMFTransform_GetOutputStreamInfo(e->mft, 0, &si);
    e->out_size = si.cbSize ? si.cbSize : o->w * o->h * 2u;
    e->provides = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;

    if (async) {
        EvSink* s = (EvSink*)calloc(1, sizeof(EvSink));
        if (!s) return E_OUTOFMEMORY;
        s->cb.lpVtbl = &g_ev_vtbl;
        s->refs = 1;
        s->ev   = CreateEventW(NULL, FALSE, FALSE, NULL);
        e->ev   = s;
        hr = s->ev ? IMFTransform_QueryInterface(e->mft, &IID_IMFMediaEventGenerator, (void**)&s->gen) : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) hr = IMFMediaEventGenerator_BeginGetEvent(s->gen, &s->cb, NULL);
        if (FAILED(hr)) return hr;
    }
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    hr = IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    if (FAILED(hr)) return hr;

    /* What the encoder says it applied */
    e->info.hardware = async;
    e->info.rc       = api_get_u32(e->api, &kApiRateMode);
    e->info.quality  = api_get_u32(e->api, &kApiQuality);
    e->info.kbps     = api_get_u32(e->api, &kApiMeanBitRate);
    if (e->info.kbps > 0) e->info.kbps /= 1000;
    e->info.gop      = api_get_u32(e->api, &kApiGopSize);
    e->info.bframes  = api_get_u32(e->api, &kApiBFrames);
    e->info.speed    = api_get_u32(e->api, &kApiQvsSpeed);
    return S_OK;
}

/* Media Foundation's way to give a hardware transform its graphics device */
static void make_device(RataVideoEnc* e, IDXGIAdapter1* ad) {
    static const D3D_FEATURE_LEVEL fl[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    UINT token = 0;
    if (FAILED(D3D11CreateDevice((IDXGIAdapter*)ad, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                 fl, 2, D3D11_SDK_VERSION, &e->dev, NULL, NULL))) { e->dev = NULL; return; }
    ID3D10Multithread* mt = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(e->dev, &IID_ID3D10Multithread, (void**)&mt)) && mt) {
        ID3D10Multithread_SetMultithreadProtected(mt, TRUE);
        ID3D10Multithread_Release(mt);
    }
    if (FAILED(MFCreateDXGIDeviceManager(&token, &e->mgr))) { e->mgr = NULL; return; }
    if (FAILED(IMFDXGIDeviceManager_ResetDevice(e->mgr, (IUnknown*)e->dev, token))) {
        IMFDXGIDeviceManager_Release(e->mgr);
        e->mgr = NULL;
    }
}

static bool open_hardware(RataVideoEnc* e, const char* want) {
    IDXGIFactory1* fac = NULL;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&fac))) return false;
    bool ok = false;
    IDXGIAdapter1* ad = NULL;
    for (UINT i = 0; !ok && IDXGIFactory1_EnumAdapters1(fac, i, &ad) == S_OK; ++i) {
        char nm[RATA_VIDEO_ENGINE_NAME];
        adapter_name(ad, nm);
        IMFActivate* a[HW_PER_ADAPTER];
        int k = (!want[0] || strcmp(want, nm) == 0) ? hw_encoders(ad, e->o.hevc, a) : 0;
        for (int j = 0; j < k; ++j) {
            if (!ok) {
                make_device(e, ad);
                HRESULT hr = IMFActivate_ActivateObject(a[j], &IID_IMFTransform, (void**)&e->mft);
                if (SUCCEEDED(hr)) hr = encoder_setup(e);
                else e->mft = NULL;
                e->info.hr = hr;
                ok = SUCCEEDED(hr);
                if (ok) memcpy(e->info.engine, nm, sizeof(nm));
                else { encoder_free(e); IMFActivate_ShutdownObject(a[j]); }
            }
            IMFActivate_Release(a[j]);
        }
        IDXGIAdapter1_Release(ad);
    }
    IDXGIFactory1_Release(fac);
    return ok;
}

static bool open_software(RataVideoEnc* e) {
    HRESULT hr;
    if (!e->o.hevc) {
        hr = CoCreateInstance(&kClsidH264Enc, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void**)&e->mft);
    } else {
        MFT_REGISTER_TYPE_INFO in = { MFMediaType_Video, MFVideoFormat_NV12 }, ot = { MFMediaType_Video, MFVideoFormat_HEVC };
        IMFActivate** a = NULL;
        UINT32 n = 0;
        hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, &in, &ot, &a, &n);
        if (SUCCEEDED(hr)) {
            hr = n ? IMFActivate_ActivateObject(a[0], &IID_IMFTransform, (void**)&e->mft) : MF_E_TOPO_CODEC_NOT_FOUND;
            for (UINT32 i = 0; i < n; ++i) IMFActivate_Release(a[i]);
            CoTaskMemFree(a);
        }
    }
    if (SUCCEEDED(hr)) hr = encoder_setup(e);
    else e->mft = NULL;
    e->info.hr = hr;
    if (FAILED(hr)) { encoder_free(e); return false; }
    snprintf(e->info.engine, sizeof(e->info.engine), "Software");
    return true;
}

RataVideoEnc* rata_video_open(const RataVideoEncOpts* opts, char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    RataVideoEnc* e = (RataVideoEnc*)calloc(1, sizeof(RataVideoEnc));
    if (!e) return NULL;
    e->o = *opts;
    e->o.w &= ~1u;
    e->o.h &= ~1u;
    if (!e->o.fps_num || !e->o.fps_den) { e->o.fps_num = 30; e->o.fps_den = 1; }
    if (!e->o.hevc && e->o.profile == 2) e->o.bframes = 0;      /* Baseline has none */
    e->last_dts = INT64_MIN;
    e->info.profile = e->info.level = e->info.cabac = -1;
    const char* want = opts->engine ? opts->engine : "";
    bool sw = strcmp(want, "software") == 0;
    bool ok = !sw && open_hardware(e, want);
    if (!ok && (sw || !want[0])) ok = open_software(e);
    e->o.engine = NULL;
    if (!ok) {
        const char* codec = e->o.hevc ? "HEVC" : "H.264";
        if (want[0] && !sw) snprintf(err, err_cap, "%s does not encode %ux%u %s (0x%08lX): choose another encoder", want,
                                     (unsigned)e->o.w, (unsigned)e->o.h, codec, (unsigned long)e->info.hr);
        else snprintf(err, err_cap, "No %s encoder takes %ux%u at %.5g fps (0x%08lX)", codec, (unsigned)e->o.w,
                      (unsigned)e->o.h, (double)e->o.fps_num / e->o.fps_den, (unsigned long)e->info.hr);
        free(e);
        return NULL;
    }
    return e;
}

/* ---- Encoding ------------------------------------------------------------------------- */
/* Takes one finished frame out of the transform: 1 = went on, 0 = nothing ready, -1 = failed */
static int video_output(RataVideoEnc* e, RataVideoOut out, void* user) {
    MFT_OUTPUT_DATA_BUFFER ob;
    memset(&ob, 0, sizeof(ob));
    if (!e->provides) {
        ob.pSample = make_sample(e->out_size);
        if (!ob.pSample) return -1;
    }
    DWORD status = 0;
    HRESULT hr = IMFTransform_ProcessOutput(e->mft, 0, 1, &ob, &status);
    if (!e->ev) _fpreset();      /* the software HEVC encoder leaves the x87 registers in MMX state */
    if (ob.pEvents) IMFCollection_Release(ob.pEvents);
    if (FAILED(hr) || !ob.pSample) {
        if (ob.pSample) IMFSample_Release(ob.pSample);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return 0;
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            IMFMediaType* t = NULL;
            hr = IMFTransform_GetOutputAvailableType(e->mft, 0, 0, &t);
            if (SUCCEEDED(hr)) {
                hr = IMFTransform_SetOutputType(e->mft, 0, t, 0);
                IMFMediaType_Release(t);
            }
            if (SUCCEEDED(hr)) return 1;
        }
        e->info.hr = hr;
        return -1;
    }
    IMFMediaBuffer* b = NULL;
    if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(ob.pSample, &b))) {
        BYTE* p = NULL;
        DWORD len = 0;
        if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
            bool key = false;
            size_t n = annexb_to_lp(e, p, len, &key);
            IMFMediaBuffer_Unlock(b);
            LONGLONG t = 0;
            UINT64 d = 0;
            IMFSample_GetSampleTime(ob.pSample, &t);
            int64_t dts = SUCCEEDED(IMFSample_GetUINT64(ob.pSample, &MFSampleExtension_DecodeTimestamp, &d)) ? (int64_t)d : (int64_t)t;
            if (n > 0) {
                /* With B-frames the encoder moves every picture later so that no decoding time
                   falls before zero: taken back, or the video would lag behind the sound */
                if (!e->got_out) { e->got_out = true; e->shift = t > e->first_pts ? t - e->first_pts : 0; }
                t   -= e->shift;
                dts -= e->shift;
                if (dts > t) dts = t;
                if (e->last_dts != INT64_MIN && dts <= e->last_dts) dts = e->last_dts + 1;
                e->last_dts = dts;
                RataVideoFrame f = { e->buf, n, t, dts, key, key && e->ps_changed };
                if (f.new_config) e->ps_changed = false;
                if (t != dts) e->info.reorders = true;
                if (out) out(user, &f);
            }
        }
        IMFMediaBuffer_Release(b);
    }
    IMFSample_Release(ob.pSample);
    return 1;
}

bool rata_video_pump(RataVideoEnc* e, RataVideoOut out, void* user) {
    if (!e) return false;
    if (!e->ev) {
        int r;
        while ((r = video_output(e, out, user)) > 0) {}
        return r == 0;
    }
    while (InterlockedCompareExchange(&e->ev->have, 0, 0) > 0) {
        InterlockedDecrement(&e->ev->have);
        if (video_output(e, out, user) < 0) return false;
    }
    return !InterlockedCompareExchange(&e->ev->dead, 0, 0);
}

bool rata_video_encode(RataVideoEnc* e, void* mf_buffer, int64_t pts, bool force_key, RataVideoOut out, void* user) {
    if (!e || !mf_buffer) return false;
    if (e->ev) {
        /* A hardware encoder says when it takes a frame */
        ULONGLONG t0 = GetTickCount64();
        for (;;) {
            if (!rata_video_pump(e, out, user)) return false;
            if (InterlockedCompareExchange(&e->ev->need, 0, 0) > 0) break;
            if (GetTickCount64() - t0 > 3000) { e->info.hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT); return false; }
            WaitForSingleObject(e->ev->ev, 50);
        }
        InterlockedDecrement(&e->ev->need);
    }
    IMFSample* s = NULL;
    if (FAILED(MFCreateSample(&s))) return false;
    IMFSample_AddBuffer(s, (IMFMediaBuffer*)mf_buffer);
    IMFSample_SetSampleTime(s, pts);
    if (!e->got_in) { e->got_in = true; e->first_pts = pts; }
    IMFSample_SetSampleDuration(s, 10000000LL * e->o.fps_den / e->o.fps_num);
    if (force_key) api_set_u32(e->api, &kApiForceKey, 1);
    HRESULT hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    if (hr == MF_E_NOTACCEPTING && !e->ev && rata_video_pump(e, out, user)) hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    IMFSample_Release(s);
    if (FAILED(hr)) { e->info.hr = hr; return false; }
    return rata_video_pump(e, out, user);
}

bool rata_video_finish(RataVideoEnc* e, RataVideoOut out, void* user) {
    if (!e) return false;
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    if (FAILED(IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_COMMAND_DRAIN, 0))) return false;
    if (!e->ev) return rata_video_pump(e, out, user);
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        bool done = InterlockedCompareExchange(&e->ev->drained, 0, 0) != 0;    /* sent after the last frame */
        if (!rata_video_pump(e, out, user)) return false;
        if (done) return true;
        if (GetTickCount64() - t0 > 5000) return false;
        WaitForSingleObject(e->ev->ev, 50);
    }
}

bool rata_video_set_kbps(RataVideoEnc* e, uint32_t kbps) {
    if (!e || !kbps) return false;
    if (e->o.rc == 1) { api_set_u32(e->api, &kApiMaxBitRate, kbps * 1000u); api_set_u32(e->api, &kApiBufferSize, kbps * 125u); }
    if (!api_set_u32(e->api, &kApiMeanBitRate, kbps * 1000u)) return false;
    e->info.kbps = (int)kbps;
    return true;
}

void rata_video_info(const RataVideoEnc* e, RataVideoEncInfo* out) {
    if (e) *out = e->info;
    else memset(out, 0, sizeof(*out));
}

void rata_video_describe(const RataVideoEncInfo* i, bool hevc, char* out, size_t cap) {
    const char* prof = "";
    if (hevc) prof = i->profile == 1 ? " Main" : (i->profile == 2 ? " Main 10" : "");
    else      prof = i->profile == 100 ? " High" : (i->profile == 77 ? " Main" : (i->profile == 66 ? " Baseline" : ""));
    char lvl[16] = "", gop[32] = "", rate[40] = "";
    if (i->level > 0) snprintf(lvl, sizeof(lvl), " %.1f", hevc ? i->level / 30.0 : i->level / 10.0);
    if (i->rc == 3 && i->quality >= 0) snprintf(rate, sizeof(rate), ", quality %d", i->quality);
    else if (i->kbps > 0) snprintf(rate, sizeof(rate), ", %d kbps%s", i->kbps, i->rc == 0 ? " CBR" : (i->rc > 0 ? " VBR" : ""));
    if (i->gop > 0) snprintf(gop, sizeof(gop), ", keyframe every %d", i->gop);
    snprintf(out, cap, "%s: %s%s%s%s%s%s", i->engine, hevc ? "HEVC" : "H.264", prof, lvl, rate, gop, i->reorders ? ", B-frames" : "");
}

/* ---- Configuration records ------------------------------------------------------------ */
static size_t put_ps(uint8_t* out, size_t i, const uint8_t* p, size_t n) {
    out[i++] = (uint8_t)(n >> 8);
    out[i++] = (uint8_t)n;
    memcpy(out + i, p, n);
    return i + n;
}

bool rata_video_config(const RataVideoEnc* e, uint8_t* out, size_t cap, size_t* len) {
    if (!e || e->ps_len[1] < 4 || !e->ps_len[2] || (e->o.hevc && !e->ps_len[0])) return false;
    if (cap < 48 + e->ps_len[0] + e->ps_len[1] + e->ps_len[2]) return false;
    const uint8_t* sps = e->ps[1];
    size_t i = 0;
    out[i++] = 1;
    if (!e->o.hevc) {
        out[i++] = sps[1];                 /* profile */
        out[i++] = sps[2];                 /* constraints */
        out[i++] = sps[3];                 /* level */
        out[i++] = 0xFF;                   /* 4-byte NAL lengths */
        out[i++] = 0xE1;                   /* one SPS */
        i = put_ps(out, i, sps, e->ps_len[1]);
        out[i++] = 1;                      /* one PPS */
        i = put_ps(out, i, e->ps[2], e->ps_len[2]);
        if (sps[1] == 100) {               /* High: 4:2:0, 8 bits */
            out[i++] = 0xFD; out[i++] = 0xF8; out[i++] = 0xF8; out[i++] = 0;
        }
    } else {
        uint8_t r[PS_MAX];
        size_t n = nal_unescape(sps, e->ps_len[1], r);
        if (n < 15) return false;
        memcpy(out + i, r + 3, 12);        /* profile, compatibility, constraints, level */
        i += 12;
        out[i++] = 0xF0; out[i++] = 0;     /* no limit on spatial segments */
        out[i++] = 0xFC;                   /* parallelism not stated */
        out[i++] = 0xFD;                   /* 4:2:0 */
        out[i++] = 0xF8; out[i++] = 0xF8;  /* 8 bits */
        out[i++] = 0; out[i++] = 0;        /* average frame rate not stated */
        out[i++] = (uint8_t)((1 << 3) | ((r[2] & 1) << 2) | 3);   /* one temporal layer, 4-byte lengths */
        out[i++] = 3;
        for (int k = 0; k < 3; ++k) {
            out[i++] = (uint8_t)(0x80 | (32 + k));
            out[i++] = 0; out[i++] = 1;
            i = put_ps(out, i, e->ps[k], e->ps_len[k]);
        }
    }
    *len = i;
    return true;
}

void rata_video_close(RataVideoEnc* e) {
    if (!e) return;
    encoder_free(e);
    free(e->buf);
    free(e);
}
