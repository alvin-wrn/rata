#define COBJMACROS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "video/rata_media.h"
#include "rata_wasapi.h"
#include "rata_resample.h"
#include "net/rata_remote.h"

#define WA_MAX_STEP   1024u
#define WA_FADE       96u         /* frames a stream takes to come in or go out around a gap */
#define WA_JIT        0.0015      /* seconds kept on top of the furthest the level falls */
#define WA_LATE       0.005       /* how far it is taken to fall, besides half a period, until it was seen */
#define WA_LATE_EXCL  0.001
#define WA_SEE_FIRST  4.0         /* seconds looked at before the level comes down */
#define WA_SEE        60.0        /* the furthest fall of the last one or two of these counts */
#define WA_JIT_MAX    0.010       /* grows up to this when it was not enough */
#define WA_FALL_MAX   0.040       /* and the fall besides half a period */
#define WA_DEEP_MIN   0.065       /* the least the deep reader keeps for late packets */
#define WA_SLACK      0.05        /* of a period: the level may be this far from where it should */
#define WA_HNS        10000000.0  /* 100 ns units per second */
#define WA_STUCK      50000000    /* 5 s without moving: the device hangs */
#define WA_E_RESOURCES_INVALIDATED ((HRESULT)0x88890026L)

/* Process-loopback activation structs & GUIDs for MinGW compatibility. */
#ifndef VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK
#define VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK L"VAD\\Process_Loopback"
#endif

#ifndef AUDIOCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDIOCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000u
#endif
#ifndef AUDIOCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDIOCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000u
#endif

#ifndef AUDIOCLNT_E_BUFFER_SIZE_NOT_ALIGNED
#define AUDIOCLNT_E_BUFFER_SIZE_NOT_ALIGNED ((HRESULT)0x88890019L)
#endif

#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 0x0003
#endif
#ifndef WAVE_FORMAT_EXTENSIBLE
#define WAVE_FORMAT_EXTENSIBLE 0xFFFE
#endif

typedef enum RataProcessLoopbackMode {
    RATA_PROC_LOOPBACK_INCLUDE = 0,
    RATA_PROC_LOOPBACK_EXCLUDE = 1
} RataProcessLoopbackMode;

typedef struct RataProcessLoopbackParams {
    DWORD                   TargetProcessId;
    RataProcessLoopbackMode ProcessLoopbackMode;
} RataProcessLoopbackParams;

typedef enum RataActivationType {
    RATA_ACTIVATION_DEFAULT          = 0,
    RATA_ACTIVATION_PROCESS_LOOPBACK = 1
} RataActivationType;

typedef struct RataAudioActivationParams {
    RataActivationType ActivationType;
    union {
        RataProcessLoopbackParams ProcessLoopbackParams;
    };
} RataAudioActivationParams;

/* Standard WASAPI / MMDevAPI / AgileObject GUIDs (file-local). */
static const CLSID r_CLSID_MMDeviceEnumerator =
    {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const IID r_IID_IMMDeviceEnumerator =
    {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const IID r_IID_IAudioClient =
    {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const IID r_IID_IAudioCaptureClient =
    {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
static const IID r_IID_IAudioRenderClient =
    {0xF294ACFC, 0x3146, 0x4483, {0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2}};
static const IID r_IID_IActivateCompletion =
    {0x41D949AB, 0x9862, 0x444A, {0x80, 0xF6, 0xC2, 0x61, 0x33, 0x4D, 0xA5, 0xEB}};
static const IID r_IID_IAgileObject =
    {0x94EA2B94, 0xE9CC, 0x49E0, {0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}};
static const IID r_IID_IAudioClient2 =
    {0x726778CD, 0xF60A, 0x4EDA, {0x82, 0xDE, 0xE4, 0x76, 0x10, 0xCD, 0x78, 0xAA}};
static const GUID r_SUBTYPE_IEEE_FLOAT =
    {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

typedef HRESULT (WINAPI *PFN_ActivateAudioInterfaceAsync)(
    LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*,
    IActivateAudioInterfaceAsyncOperation**);

/* Minimal COM completion handler for ActivateAudioInterfaceAsync. */
typedef struct RataActivateHandler {
    IActivateAudioInterfaceCompletionHandler iface;
    LONG   ref_count;
    HANDLE done_event;
} RataActivateHandler;

static HRESULT STDMETHODCALLTYPE ah_query_interface(
    IActivateAudioInterfaceCompletionHandler* This, REFIID riid, void** ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &r_IID_IActivateCompletion) ||
        IsEqualIID(riid, &r_IID_IAgileObject)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE ah_add_ref(IActivateAudioInterfaceCompletionHandler* This)
{
    RataActivateHandler* h = (RataActivateHandler*)This;
    return (ULONG)InterlockedIncrement(&h->ref_count);
}

static ULONG STDMETHODCALLTYPE ah_release(IActivateAudioInterfaceCompletionHandler* This)
{
    RataActivateHandler* h = (RataActivateHandler*)This;
    ULONG rc = (ULONG)InterlockedDecrement(&h->ref_count);
    if (rc == 0) {
        if (h->done_event) CloseHandle(h->done_event);
        free(h);
    }
    return rc;
}

static HRESULT STDMETHODCALLTYPE ah_activate_completed(
    IActivateAudioInterfaceCompletionHandler* This,
    IActivateAudioInterfaceAsyncOperation* op)
{
    RataActivateHandler* h = (RataActivateHandler*)This;
    (void)op;
    if (h->done_event) SetEvent(h->done_event);
    return S_OK;
}

static IActivateAudioInterfaceCompletionHandlerVtbl g_ah_vtbl = {
    ah_query_interface,
    ah_add_ref,
    ah_release,
    ah_activate_completed
};

/* ---- format ---------------------------------------------------------------------------------- */

static const GUID r_SUBTYPE_PCM =
    {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
static const IID r_IID_IAudioClock =
    {0xCD63314F, 0x3FBA, 0x4A1B, {0x81, 0x2C, 0xEF, 0x96, 0x35, 0x87, 0x28, 0xE7}};

typedef enum WaFmt { WA_F32, WA_I16, WA_I24, WA_I32, WA_NONE } WaFmt;

struct RataWaEnv {
    IMMDeviceEnumerator*            en;
    PFN_ActivateAudioInterfaceAsync activate_async;
    HMODULE                         mmdev;
};

/* A reader of the captured sound (or the writer of an output) */
typedef struct WaHead {
    RataRs*   rs;
    RataDrift drift;                        /* the deep one: only the level, the rate is the live one's */
    bool      on, primed;
    uint32_t  fade_in;                      /* frames already faded in, WA_FADE = done */
    double    run_s;                        /* seconds since it started or had a gap, up to one */
    float     last[2];
    int64_t   rp;
    double    age;                          /* seconds: live, measured; deep, wanted */
} WaHead;

struct RataWaStream {
    RataWaKey            key;
    bool                 capture;
    bool                 loop;              /* loopback / App: silence there is not a fault */
    bool                 exclusive, excl_refused;
    bool                 raw;               /* shared, past the effects of Windows and of the driver */
    uint32_t             app_pid;
    wchar_t              ep_id[256];        /* endpoint opened, empty for process loopback */
    IAudioClient*        client;
    IAudioCaptureClient* cap;
    IAudioRenderClient*  ren;
    IAudioClock*         clk;
    uint64_t             clk_freq;
    uint32_t             buf_frames, hw_sr, ch, bytes, valid_bits;
    WaFmt                fmt;
    double               period;            /* frames the device moves at a time */
    double               dev_lat;           /* seconds, as Windows tells it */
    /* Channels: L and R of the node, or a downmix of all of them (loopback of a surround device) */
    uint32_t             cl, cr;
    bool                 downmix;
    float                mix_l[8], mix_r[8];

    WaHead               h, deep;           /* deep: RATA_WA_DEEP_S behind, for what is only recorded */
    double               base;              /* input frames per output frame at equal clocks */
    double               jit;               /* seconds */
    /* How far the level falls below its average, in frames: that is what has to wait in the buffer */
    double               fall, fall_now, fall_prev;
    double               seen_s;            /* seconds of this look, the first one is short */
    bool                 seen;

    /* Capture: ring at the device's rate. Render: only wp, the frames written so far */
    float*               ring;
    uint32_t             ring_len;
    int64_t              wp;
    int64_t              clk_idx, clk_t;    /* the converter was at frame clk_idx at clk_t */
    bool                 clk_ok, got_first;
    double               dry_t;             /* when an input ran out, 0 = it did not */
    bool                 loop_dry;          /* loopback ran out: silence, or a late packet? */
    int64_t              map_idx;           /* frame map_idx happened at second map_t */
    double               map_t;
    bool                 map_ok;
    int64_t              clk_next;          /* render: when to read the clock again */
    int64_t              alive_t;           /* last time the device moved */
    uint32_t             last_pad;
    int64_t              push_t;            /* render: the last block while it was not playing */
    double               wait_s;            /* render: seconds waiting for the device to take a period */
    uint32_t             quiet;             /* render: silent frames in a row */
    uint32_t             pushed;            /* render: frames since it was opened, up to two seconds */
    uint32_t             err_run;
    float*               tmp;               /* render: converted block */
    RataRemoteIn*        rin;               /* no device: from or to other computers */
    RataRemoteOut*       rout;
    RataMediaIn*         med;               /* a file instead */
    double               happened;
    uint32_t             tmp_len;

    volatile LONG        lost;
    volatile LONG        under, over;
    volatile LONG        lat_us, ppm10;
    volatile LONG        age_us[2];         /* live, deep */
    volatile LONG        deep_only;
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static WaFmt fmt_of(const WAVEFORMATEXTENSIBLE* x)
{
    const WAVEFORMATEX* wf = &x->Format;
    bool flt = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
               (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && IsEqualGUID(&x->SubFormat, &r_SUBTYPE_IEEE_FLOAT));
    if (flt) return wf->wBitsPerSample == 32 ? WA_F32 : WA_NONE;
    switch (wf->wBitsPerSample) {
    case 16: return WA_I16;
    case 24: return WA_I24;
    case 32: return WA_I32;
    default: return WA_NONE;
    }
}

static float decode1(const uint8_t* p, WaFmt f)
{
    switch (f) {
    case WA_F32: { float v;   memcpy(&v, p, 4); return isfinite(v) ? clampf(v, -8.0f, 8.0f) : 0.0f; }
    case WA_I16: { int16_t v; memcpy(&v, p, 2); return (float)v / 32768.0f; }
    case WA_I24: {
        int32_t v = (int32_t)(((uint32_t)p[0] << 8) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 24));
        return (float)v / 2147483648.0f;
    }
    case WA_I32: { int32_t v; memcpy(&v, p, 4); return (float)v / 2147483648.0f; }
    default:     return 0.0f;
    }
}

static void encode1(uint8_t* p, float s, WaFmt f)
{
    s = clampf(s, -1.0f, 1.0f);
    switch (f) {
    case WA_F32: memcpy(p, &s, 4); break;
    case WA_I16: { int16_t v = (int16_t)lrintf(s * 32767.0f); memcpy(p, &v, 2); break; }
    case WA_I24: {
        int32_t v = (int32_t)lrint((double)s * 8388607.0);
        p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16);
        break;
    }
    case WA_I32: { int32_t v = (int32_t)llrint((double)s * 2147483647.0); memcpy(p, &v, 4); break; }
    default: break;
    }
}

static void make_wf(WAVEFORMATEXTENSIBLE* x, uint32_t sr, uint32_t ch, DWORD mask, uint32_t bits, uint32_t valid, bool flt)
{
    memset(x, 0, sizeof(*x));
    x->Format.wFormatTag           = WAVE_FORMAT_EXTENSIBLE;
    x->Format.nChannels            = (WORD)ch;
    x->Format.nSamplesPerSec       = sr;
    x->Format.wBitsPerSample       = (WORD)bits;
    x->Format.nBlockAlign          = (WORD)(ch * bits / 8u);
    x->Format.nAvgBytesPerSec      = sr * x->Format.nBlockAlign;
    x->Format.cbSize               = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    x->Samples.wValidBitsPerSample = (WORD)valid;
    x->dwChannelMask               = mask;
    x->SubFormat                   = flt ? r_SUBTYPE_IEEE_FLOAT : r_SUBTYPE_PCM;
}

static DWORD mask_of(const WAVEFORMATEXTENSIBLE* x)
{
    if (x->Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && x->dwChannelMask) return x->dwChannelMask;
    switch (x->Format.nChannels) {
    case 1:  return 0x4;
    case 4:  return 0x33;
    case 6:  return 0x3F;
    case 8:  return 0x63F;
    default: return 0x3;
    }
}

/* Which device channels are the node's L and R. Pair 0 is Auto: the first two, except for a
   loopback of a surround device and a file, which fold every speaker into stereo (ITU-R BS.775). */
static void set_channels(RataWaStream* s, DWORD mask)
{
    uint32_t ch = s->ch, pair = s->key.ch_pair;
    s->cl = 0u;
    s->cr = ch > 1u ? 1u : 0u;
    if (pair > 0u && (pair - 1u) * 2u < ch) {
        s->cl = (pair - 1u) * 2u;
        s->cr = s->cl + 1u < ch ? s->cl + 1u : s->cl;
        return;
    }
    if ((s->key.kind != RATA_NODE_LOOPBACK && !s->med) || ch < 3u || ch > 8u) return;
    s->downmix = true;
    static const struct { DWORD bit; float l, r; } k[] = {
        { 0x1,   1.0f, 0.0f },    { 0x2,   0.0f, 1.0f },        /* front left, right */
        { 0x4,   0.7071f, 0.7071f }, { 0x8, 0.0f, 0.0f },       /* center, subwoofer */
        { 0x10,  0.7071f, 0.0f }, { 0x20,  0.0f, 0.7071f },     /* back */
        { 0x40,  0.7071f, 0.0f }, { 0x80,  0.0f, 0.7071f },     /* front, left and right of center */
        { 0x100, 0.5f, 0.5f },                                  /* back center */
        { 0x200, 0.7071f, 0.0f }, { 0x400, 0.0f, 0.7071f }      /* side */
    };
    uint32_t c = 0u;
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]) && c < ch; ++i) {
        if (!(mask & k[i].bit)) continue;
        s->mix_l[c] = k[i].l;
        s->mix_r[c] = k[i].r;
        c++;
    }
}

/* ---- open / close ---------------------------------------------------------------------------- */

RataWaEnv* rata_wa_env_create(void)
{
    RataWaEnv* env = (RataWaEnv*)calloc(1, sizeof(*env));
    if (!env) return NULL;
    env->mmdev = LoadLibraryW(L"Mmdevapi.dll");
    if (env->mmdev) {
        env->activate_async = (PFN_ActivateAudioInterfaceAsync)(void*)GetProcAddress(env->mmdev, "ActivateAudioInterfaceAsync");
    }
    if (FAILED(CoCreateInstance(&r_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                                &r_IID_IMMDeviceEnumerator, (void**)&env->en))) env->en = NULL;
    return env;
}

void rata_wa_env_destroy(RataWaEnv* env)
{
    if (!env) return;
    if (env->en) IMMDeviceEnumerator_Release(env->en);
    if (env->mmdev) FreeLibrary(env->mmdev);
    free(env);
}

static IAudioClient* open_process_loopback(RataWaEnv* env, DWORD pid, bool exclude)
{
    if (!env->activate_async || pid == 0) return NULL;
    RataActivateHandler* h = (RataActivateHandler*)calloc(1, sizeof(*h));
    if (!h) return NULL;
    h->iface.lpVtbl = &g_ah_vtbl;
    h->ref_count    = 1;
    h->done_event   = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!h->done_event) { free(h); return NULL; }

    RataAudioActivationParams ap;
    memset(&ap, 0, sizeof(ap));
    ap.ActivationType = RATA_ACTIVATION_PROCESS_LOOPBACK;
    ap.ProcessLoopbackParams.TargetProcessId     = pid;
    ap.ProcessLoopbackParams.ProcessLoopbackMode = exclude ? RATA_PROC_LOOPBACK_EXCLUDE : RATA_PROC_LOOPBACK_INCLUDE;
    PROPVARIANT pv;
    memset(&pv, 0, sizeof(pv));
    pv.vt             = VT_BLOB;
    pv.blob.cbSize    = sizeof(ap);
    pv.blob.pBlobData = (BYTE*)&ap;

    IActivateAudioInterfaceAsyncOperation* op = NULL;
    IAudioClient* client = NULL;
    HRESULT hr = env->activate_async(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, &r_IID_IAudioClient, &pv, &h->iface, &op);
    if (SUCCEEDED(hr) && op) {
        if (WaitForSingleObject(h->done_event, 3000) == WAIT_OBJECT_0) {
            HRESULT hr_act = E_FAIL;
            IUnknown* unk = NULL;
            if (SUCCEEDED(IActivateAudioInterfaceAsyncOperation_GetActivateResult(op, &hr_act, &unk)) && unk) {
                if (SUCCEEDED(hr_act)) IUnknown_QueryInterface(unk, &r_IID_IAudioClient, (void**)&client);
                IUnknown_Release(unk);
            }
        }
        IActivateAudioInterfaceAsyncOperation_Release(op);
    }
    ah_release(&h->iface);
    return client;
}

/* The endpoint a node means now: the one it names, or the default one when Windows does not know it */
static IMMDevice* find_endpoint(RataWaEnv* env, const RataWaKey* k, wchar_t id[256])
{
    IMMDevice* dev = NULL;
    id[0] = L'\0';
    if (k->dev_id[0] != L'\0' && wcscmp(k->dev_id, L"SYSTEM_LOOPBACK") != 0) {
        if (FAILED(IMMDeviceEnumerator_GetDevice(env->en, k->dev_id, &dev))) dev = NULL;
    }
    if (!dev) {
        EDataFlow flow = k->kind == RATA_NODE_INPUT ? eCapture : eRender;
        if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(env->en, flow, eConsole, &dev))) dev = NULL;
    }
    if (!dev) return NULL;
    LPWSTR w = NULL;
    if (SUCCEEDED(IMMDevice_GetId(dev, &w)) && w) {
        wcsncpy(id, w, 255);
        id[255] = L'\0';
        CoTaskMemFree(w);
    }
    return dev;
}

static IAudioClient* activate(IMMDevice* dev, HRESULT* hr)
{
    IAudioClient* c = NULL;
    *hr = IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&c);
    return SUCCEEDED(*hr) ? c : NULL;
}

/* The sound as it is: loudness, equalizers, noise suppression and the like of Windows and of the
   driver stay out of this stream. Not every device can; before asking for its format. */
static bool go_raw(IAudioClient* c)
{
    IAudioClient2* c2 = NULL;
    AudioClientProperties p;
    memset(&p, 0, sizeof(p));
    p.cbSize  = sizeof(p);
    p.Options = AUDCLNT_STREAMOPTIONS_RAW;
    if (FAILED(IAudioClient_QueryInterface(c, &r_IID_IAudioClient2, (void**)&c2)) || !c2) return false;
    bool ok = SUCCEEDED(IAudioClient2_SetClientProperties(c2, &p));
    IAudioClient2_Release(c2);
    return ok;
}

/* Exclusive: the device's own formats, best first (drivers take integers more often than the
   float format Windows mixes in), short periods and several of them in the buffer. */
static IAudioClient* open_exclusive(IMMDevice* dev, const RataWaKey* k, const WAVEFORMATEXTENSIBLE* mix,
                                    WAVEFORMATEXTENSIBLE* wf, double* period_s)
{
    static const struct { uint8_t bits, valid; bool flt; } kf[] = {
        { 32, 32, false }, { 32, 24, false }, { 24, 24, false }, { 32, 32, true }, { 16, 16, false }
    };
    const uint32_t msr = mix->Format.nSamplesPerSec, mch = mix->Format.nChannels;
    const uint32_t rates[3] = { k->req_sr >= 8000u ? k->req_sr : msr, msr, k->eng_sr };
    const uint32_t chs[2]   = { mch, 2u };
    HRESULT hr;
    IAudioClient* c = activate(dev, &hr);
    if (!c) return NULL;
    REFERENCE_TIME def_per = 0, min_per = 0;
    IAudioClient_GetDevicePeriod(c, &def_per, &min_per);

    for (int r = 0; r < 3; ++r) {
        if ((r > 0 && rates[r] == rates[0]) || (r == 2 && rates[2] == rates[1])) continue;
        for (int h = 0; h < 2; ++h) {
            if (h == 1 && chs[1] == chs[0]) continue;
            for (size_t f = 0; f < sizeof(kf) / sizeof(kf[0]); ++f) {
                make_wf(wf, rates[r], chs[h], h == 0 ? mask_of(mix) : 0x3u, kf[f].bits, kf[f].valid, kf[f].flt);
                if (IAudioClient_IsFormatSupported(c, AUDCLNT_SHAREMODE_EXCLUSIVE, &wf->Format, NULL) != S_OK) continue;
                REFERENCE_TIME per = (REFERENCE_TIME)(WA_HNS * (double)k->buf / (double)k->eng_sr);
                if (def_per > 0 && per > def_per) per = def_per;
                if (per < min_per) per = min_per;
                if (per < 10000) per = 10000;
                for (int attempt = 0; attempt < 3; ++attempt) {
                    REFERENCE_TIME n = 4;
                    while (n * per < 400000) n++;
                    hr = IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, n * per, per, &wf->Format, NULL);
                    if (SUCCEEDED(hr)) {
                        *period_s = (double)per / WA_HNS;
                        return c;
                    }
                    UINT32 al = 0;
                    bool unaligned = hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED &&
                                     SUCCEEDED(IAudioClient_GetBufferSize(c, &al)) && al > 0;
                    IAudioClient_Release(c);      /* a client can be initialized only once */
                    HRESULT hr2;
                    c = activate(dev, &hr2);
                    if (!c) return NULL;
                    if (!unaligned) break;
                    per = (REFERENCE_TIME)(WA_HNS * (double)al / (double)n / (double)rates[r] + 0.5);
                    if (per < min_per) per = min_per;
                }
                if (hr == AUDCLNT_E_DEVICE_IN_USE || hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED) {
                    IAudioClient_Release(c);
                    return NULL;
                }
            }
        }
    }
    IAudioClient_Release(c);
    return NULL;
}

static int why_of(HRESULT hr)
{
    if (hr == AUDCLNT_E_DEVICE_IN_USE) return RATA_STREAM_IN_USE;
    if (hr == E_ACCESSDENIED)          return RATA_STREAM_DENIED;
    return RATA_STREAM_NO_DEVICE;
}

static void stream_free(RataWaStream* s)
{
    if (s->clk)    IAudioClock_Release(s->clk);
    if (s->cap)    IAudioCaptureClient_Release(s->cap);
    if (s->ren)    IAudioRenderClient_Release(s->ren);
    if (s->client) IAudioClient_Release(s->client);
    rata_remote_in_close(s->rin);
    rata_remote_out_close(s->rout);
    rata_media_in_close(s->med);
    rata_rs_destroy(s->h.rs);
    rata_rs_destroy(s->deep.rs);
    free(s->ring);
    free(s->tmp);
    free(s);
}

/* Average level wanted in the buffer, seen just before a block moves, in device frames */
static double level_target(const RataWaStream* s, uint32_t frames)
{
    double f    = (double)s->hw_sr / (double)s->key.eng_sr;
    double min2 = 2.0 * (double)s->key.buf * f;          /* a larger Buf always means a larger margin */
    double t    = s->jit * (double)s->hw_sr + s->fall;
    if (s->capture) t += (double)frames * f;
    if (t < min2) t = min2;
    if (!s->capture && t > 0.75 * (double)s->buf_frames) t = 0.75 * (double)s->buf_frames;
    return t;
}

/* How long ago the last frame of the next block happened, when it is read from frame rp on */
static double head_age(const RataWaStream* s, const WaHead* h, int64_t rp, uint32_t frames, double now)
{
    double hz = (double)s->hw_sr * rata_drift_rate(&s->h.drift);
    return now - s->map_t - ((double)(rp - s->map_idx) - rata_rs_delay(h->rs)) / hz - (double)frames / (double)s->key.eng_sr;
}

/* Looks at the level of every block against its average */
static void see_fall(RataWaStream* s, double level, double avg, double dt)
{
    double d = avg - level;
    if (s->h.run_s < 1.0) { s->h.run_s += dt; return; }  /* the average is not one yet */
    if (d > WA_FALL_MAX * (double)s->hw_sr + 0.5 * s->period) return;
    if (d > s->fall_now) s->fall_now = d;
    if (d > s->fall) s->fall = d;                        /* at once: the level starts to go up before it runs out */
    s->seen_s += dt;
    if (s->seen_s < (s->seen ? WA_SEE : WA_SEE_FIRST)) return;
    double most = s->fall_now > s->fall_prev ? s->fall_now : s->fall_prev;
    s->fall      = most > 0.5 * s->period ? most : 0.5 * s->period;
    s->fall_prev = s->fall_now;
    s->fall_now  = 0.0;
    s->seen_s    = 0.0;
    s->seen      = true;
}

static HRESULT render_silence(RataWaStream* s, uint32_t n)
{
    BYTE* dst = NULL;
    if (n == 0u) return S_OK;
    HRESULT hr = IAudioRenderClient_GetBuffer(s->ren, n, &dst);
    if (SUCCEEDED(hr)) hr = IAudioRenderClient_ReleaseBuffer(s->ren, n, AUDCLNT_BUFFERFLAGS_SILENT);
    if (SUCCEEDED(hr)) s->wp += n;
    return hr;
}

/* The client for a named device, or for the whole system where Windows has no process loopback */
static HRESULT open_endpoint(RataWaEnv* env, RataWaStream* s, DWORD flags, REFERENCE_TIME dur,
                             WAVEFORMATEXTENSIBLE* wf, double* period_s, bool raw)
{
    const RataWaKey* key = &s->key;
    HRESULT hr = E_FAIL;
    IMMDevice* dev = find_endpoint(env, key, s->ep_id);
    if (!dev) return hr;
    IAudioClient* c = activate(dev, &hr);
    WAVEFORMATEX* m = NULL;
    s->raw = c && raw && go_raw(c);
    if (c) hr = IAudioClient_GetMixFormat(c, &m);
    if (!c || FAILED(hr) || !m) {
        if (c) IAudioClient_Release(c);
        IMMDevice_Release(dev);
        return FAILED(hr) ? hr : E_FAIL;
    }
    WAVEFORMATEXTENSIBLE mix;
    size_t len = sizeof(WAVEFORMATEX) + m->cbSize;
    memset(&mix, 0, sizeof(mix));
    memcpy(&mix, m, len < sizeof(mix) ? len : sizeof(mix));
    CoTaskMemFree(m);

    if (key->mode == RATA_MODE_EXCLUSIVE && !s->loop) {
        s->client = open_exclusive(dev, key, &mix, wf, period_s);
        s->exclusive    = s->client != NULL;
        s->excl_refused = !s->exclusive;
    }
    if (s->client) {
        s->raw = false;
        IAudioClient_Release(c);
        IMMDevice_Release(dev);
        return S_OK;
    }
    s->client = c;
    REFERENCE_TIME def_per = 0, min_per = 0;
    if (SUCCEEDED(IAudioClient_GetDevicePeriod(c, &def_per, &min_per)) && def_per > 0) *period_s = (double)def_per / WA_HNS;
    *wf = mix;
    if (key->req_sr >= 8000u && key->req_sr != mix.Format.nSamplesPerSec) {
        /* Another rate in shared mode: Windows converts */
        flags |= AUDIOCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDIOCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        wf->Format.nSamplesPerSec  = key->req_sr;
        wf->Format.nAvgBytesPerSec = key->req_sr * wf->Format.nBlockAlign;
    }
    hr = IAudioClient_Initialize(c, AUDCLNT_SHAREMODE_SHARED, flags, dur, 0, &wf->Format, NULL);
    IMMDevice_Release(dev);
    return hr;
}

/* The ring and the converters of a capture whose rate is known */
static bool capture_parts(RataWaStream* s)
{
    const double   f     = (double)s->hw_sr / (double)s->key.eng_sr;
    const uint32_t block = (uint32_t)(1.02 * f * (double)WA_MAX_STEP) + 64u;   /* the largest engine block here */
    s->ring_len = 16384u;
    while (s->ring_len < s->hw_sr / 3u) s->ring_len *= 2u;
    s->ring    = (float*)calloc((size_t)s->ring_len * 2u, sizeof(float));
    s->h.rs    = rata_rs_create((double)s->hw_sr, (double)s->key.eng_sr, block);
    s->deep.rs = rata_rs_create((double)s->hw_sr, (double)s->key.eng_sr, block);
    s->base    = f;
    return s->ring && s->h.rs && s->deep.rs;
}

static void capture_ready(RataWaStream* s)
{
    rata_drift_init(&s->h.drift, (double)s->hw_sr);
    rata_drift_init(&s->deep.drift, (double)s->hw_sr);
    if (!s->capture) return;
    s->age_us[0] = (LONG)(1e6 * level_target(s, s->key.buf) / (double)s->hw_sr);
    s->age_us[1] = (LONG)(1e6 * RATA_WA_DEEP_S);
}

/* Another computer instead of a device */
static RataWaStream* open_remote(const RataWaKey* key, int* why)
{
    const bool to = wcsncmp(key->dev_id, RATA_WA_TO, 4) == 0;
    unsigned   no = 0u, id = 0u;
    if (to ? swscanf(key->dev_id + 4, L"%x", &id) != 1 : swscanf(key->dev_id + 4, L"%x:%x", &no, &id) != 2) { *why = RATA_STREAM_NONE; return NULL; }
    RataWaStream* s = (RataWaStream*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->key     = *key;
    s->capture = !to;
    s->ch      = 2u;
    s->cr      = 1u;
    s->bytes   = 4u;
    s->fmt     = WA_F32;
    s->valid_bits = 32u;
    s->hw_sr   = key->eng_sr;
    if (to) {
        s->rout = rata_remote_out_open(id, key->eng_sr);
        if (!s->rout) { stream_free(s); return NULL; }
        *why = RATA_STREAM_RUNNING;
        return s;
    }
    s->rin = rata_remote_in_open((int)no, id);
    if (s->rin) s->hw_sr = rata_remote_in_rate(s->rin, 400);
    if (!s->rin || s->hw_sr < 8000u) { stream_free(s); return NULL; }
    s->period = 80.0;
    s->jit    = WA_JIT;
    s->fall   = WA_LATE * (double)s->hw_sr;
    if (!capture_parts(s)) { stream_free(s); return NULL; }
    capture_ready(s);
    *why = RATA_STREAM_RUNNING;
    return s;
}

#define WA_MED_FRAMES 1024u

static RataWaStream* open_media(const RataWaKey* key, int* why)
{
    RataWaStream* s = (RataWaStream*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->key     = *key;
    s->capture = true;
    s->loop    = true;                                   /* nothing to wait for: it comes at once */
    s->med     = rata_media_in_open(key->dev_id + 4);
    if (!s->med) { stream_free(s); return NULL; }
    const RataMediaInfo* in = rata_media_in_info(s->med);
    WAVEFORMATEXTENSIBLE wf;
    memset(&wf, 0, sizeof(wf));
    wf.Format.nChannels = (WORD)in->ch;
    s->hw_sr      = in->sr;
    s->ch         = in->ch;
    s->bytes      = 4u;
    s->fmt        = in->bits && !in->is_float ? WA_NONE : WA_F32;
    s->valid_bits = in->bits ? in->bits : 32u;
    s->fall       = 0.0005 * (double)s->hw_sr;
    s->jit        = 0.0005;
    set_channels(s, mask_of(&wf));
    s->tmp = (float*)malloc((size_t)WA_MED_FRAMES * s->ch * sizeof(float));
    if (!s->tmp || !capture_parts(s)) { stream_free(s); return NULL; }
    capture_ready(s);
    *why = RATA_STREAM_RUNNING;
    return s;
}

void rata_wa_happened(RataWaStream* s, double age) { s->happened = age; }

RataWaStream* rata_wa_open(RataWaEnv* env, const RataWaKey* key, uint32_t app_pid, int* why)
{
    *why = RATA_STREAM_NO_DEVICE;
    if (wcsncmp(key->dev_id, L"NET", 3) == 0) return open_remote(key, why);
    if (key->kind == RATA_NODE_INPUT && rata_is_media(key->dev_id)) return open_media(key, why);
    if (!env || !env->en) return NULL;
    bool is_app = key->kind == RATA_NODE_APP;
    bool is_sys = key->kind == RATA_NODE_LOOPBACK && (key->dev_id[0] == L'\0' || wcscmp(key->dev_id, L"SYSTEM_LOOPBACK") == 0);
    if (is_app && app_pid == 0u) { *why = RATA_STREAM_NO_APP; return NULL; }

    RataWaStream* s = (RataWaStream*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->key     = *key;
    s->app_pid = app_pid;
    s->loop    = is_app || key->kind == RATA_NODE_LOOPBACK;
    s->capture = s->loop || key->kind == RATA_NODE_INPUT;

    WAVEFORMATEXTENSIBLE wf;
    DWORD   flags = s->loop ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0u;
    HRESULT hr = E_FAIL;
    double  period_s = 0.010;
    memset(&wf, 0, sizeof(wf));

    /* Shared: room for 60 ms at least, so the 10 ms bursts of Windows never find it full. How
       much really waits in it is level_target's business. */
    double dur_s = 4.0 * (double)key->buf / (double)key->eng_sr;
    if (dur_s < 0.060) dur_s = 0.060;
    if (s->capture && dur_s < 0.200) dur_s = 0.200;      /* room for what comes late all at once; it is emptied every block */
    REFERENCE_TIME dur = (REFERENCE_TIME)(dur_s * WA_HNS);

    if (is_app || is_sys) {
        s->client = open_process_loopback(env, is_app ? app_pid : GetCurrentProcessId(), !is_app);
        if (s->client) {
            make_wf(&wf, key->req_sr >= 8000u ? key->req_sr : key->eng_sr, 2u, 0x3u, 32u, 32u, true);
            hr = IAudioClient_Initialize(s->client, AUDCLNT_SHAREMODE_SHARED, flags, dur, 0, &wf.Format, NULL);
            if (FAILED(hr)) { IAudioClient_Release(s->client); s->client = NULL; }
        }
    }
    if (!s->client && !is_app) {
        hr = open_endpoint(env, s, flags, dur, &wf, &period_s, !s->loop);
        if (FAILED(hr) && s->raw && s->client) {         /* it said it could */
            IAudioClient_Release(s->client);
            s->client = NULL;
            hr = open_endpoint(env, s, flags, dur, &wf, &period_s, false);
        }
    }
    if (!s->client || FAILED(hr)) {
        *why = why_of(hr);
        stream_free(s);
        return NULL;
    }

    s->hw_sr      = wf.Format.nSamplesPerSec;
    s->ch         = wf.Format.nChannels;
    s->bytes      = wf.Format.wBitsPerSample / 8u;
    s->fmt        = fmt_of(&wf);
    s->valid_bits = wf.Format.wBitsPerSample;
    if (wf.Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf.Samples.wValidBitsPerSample) s->valid_bits = wf.Samples.wValidBitsPerSample;
    s->period     = period_s * (double)s->hw_sr;
    s->jit        = WA_JIT;
    s->fall       = 0.5 * s->period + (s->exclusive ? WA_LATE_EXCL : WA_LATE) * (double)s->hw_sr;
    set_channels(s, mask_of(&wf));
    REFERENCE_TIME lat = 0;
    if (SUCCEEDED(IAudioClient_GetStreamLatency(s->client, &lat)) && lat > 0 && lat < 10000000) s->dev_lat = (double)lat / WA_HNS;

    bool     ok = s->fmt != WA_NONE && s->hw_sr >= 8000u && s->ch > 0u;
    double   f  = (double)s->hw_sr / (double)key->eng_sr;
    uint32_t block = (uint32_t)(1.02 * f * (double)WA_MAX_STEP) + 64u;   /* the largest engine block here */
    if (ok && s->capture) {
        ok = capture_parts(s) &&
             SUCCEEDED(IAudioClient_GetService(s->client, &r_IID_IAudioCaptureClient, (void**)&s->cap)) && s->cap;
    } else if (ok) {
        UINT32 bf = 0;
        s->tmp_len = block;
        s->tmp     = (float*)calloc((size_t)block * 2u, sizeof(float));
        s->h.rs      = rata_rs_create((double)key->eng_sr, (double)s->hw_sr, WA_MAX_STEP);
        s->base    = 1.0 / f;
        ok = s->tmp && s->h.rs && SUCCEEDED(IAudioClient_GetBufferSize(s->client, &bf)) && bf > 0u &&
             SUCCEEDED(IAudioClient_GetService(s->client, &r_IID_IAudioRenderClient, (void**)&s->ren)) && s->ren;
        s->buf_frames = bf;
        if (ok && SUCCEEDED(IAudioClient_GetService(s->client, &r_IID_IAudioClock, (void**)&s->clk)) && s->clk) {
            UINT64 fq = 0;
            if (FAILED(IAudioClock_GetFrequency(s->clk, &fq)) || fq == 0) { IAudioClock_Release(s->clk); s->clk = NULL; }
            s->clk_freq = fq;
        }
        if (ok) {
            ok = SUCCEEDED(render_silence(s, (uint32_t)level_target(s, key->buf)));      /* filled up again at the first block */
        }
    }
    if (ok) {
        capture_ready(s);
        hr = IAudioClient_Start(s->client);
        ok = SUCCEEDED(hr);
    }
    if (!ok) {
        *why = why_of(hr);
        stream_free(s);
        return NULL;
    }
    *why = RATA_STREAM_RUNNING;
    return s;
}

void rata_wa_close(RataWaStream* s)
{
    if (!s) return;
    if (!s->client) { stream_free(s); return; }
    if (!s->capture && !rata_wa_lost(s)) {
        UINT32 pad = 0;
        if (SUCCEEDED(IAudioClient_GetCurrentPadding(s->client, &pad)) && pad > 0u) {
            DWORD ms = (DWORD)(1000.0 * (double)pad / (double)s->hw_sr) + 12u;
            Sleep(ms < 150u ? ms : 150u);
        }
    }
    IAudioClient_Stop(s->client);
    stream_free(s);
}

bool rata_wa_check(RataWaEnv* env, const RataWaStream* s, uint32_t app_pid)
{
    if (rata_wa_lost(s)) return false;
    if (s->rin) return !rata_remote_in_dead(s->rin);
    if (s->rout || s->med) return true;
    if (s->key.kind == RATA_NODE_APP) return app_pid != 0u && app_pid == s->app_pid;
    if (!s->ep_id[0] || !env->en) return true;            /* process loopback follows the default device by itself */
    wchar_t id[256];
    IMMDevice* dev = find_endpoint(env, &s->key, id);
    if (!dev) return false;
    IMMDevice_Release(dev);
    return wcscmp(id, s->ep_id) == 0;
}

bool rata_wa_lost(const RataWaStream* s)
{
    return InterlockedCompareExchange((volatile LONG*)&s->lost, 0, 0) != 0;
}

const RataWaKey* rata_wa_key(const RataWaStream* s) { return &s->key; }

double rata_wa_age(const RataWaStream* s, bool deep)
{
    return (double)InterlockedCompareExchange((volatile LONG*)&s->age_us[deep ? 1 : 0], 0, 0) * 1e-6;
}

void rata_wa_info(const RataWaStream* s, RataAudioStreamInfo* o)
{
    o->state        = rata_wa_lost(s) ? RATA_STREAM_NO_DEVICE : RATA_STREAM_RUNNING;
    o->exclusive    = s->exclusive;
    o->excl_refused = s->excl_refused;
    o->raw          = s->raw;
    o->is_float     = s->fmt == WA_F32;
    o->sample_rate  = s->hw_sr;
    o->bits         = s->valid_bits;
    o->channels     = s->ch;
    o->ch_left      = s->cl + 1u;
    o->ch_right     = s->cr + 1u;
    o->downmix      = s->downmix;
    bool deep = InterlockedCompareExchange((volatile LONG*)&s->deep_only, 0, 0) != 0;
    o->latency_ms   = (float)InterlockedCompareExchange((volatile LONG*)(deep ? &s->age_us[1] : &s->lat_us), 0, 0) / 1000.0f;
    o->drift_ppm    = (float)InterlockedCompareExchange((volatile LONG*)&s->ppm10, 0, 0) / 10.0f;
    o->underruns    = (uint32_t)InterlockedCompareExchange((volatile LONG*)&s->under, 0, 0);
    o->overruns     = (uint32_t)InterlockedCompareExchange((volatile LONG*)&s->over, 0, 0);
}

/* ---- audio thread ---------------------------------------------------------------------------- */

static void stream_error(RataWaStream* s, HRESULT hr)
{
    if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING ||
        hr == WA_E_RESOURCES_INVALIDATED || ++s->err_run > 100u) {
        InterlockedExchange(&s->lost, 1);
    }
}

static void fade_in(WaHead* h, float* lr, uint32_t n)
{
    for (uint32_t i = 0; i < n && h->fade_in < WA_FADE; ++i) {
        float g = (float)(++h->fade_in) / (float)WA_FADE;
        lr[2u * i]      *= g;
        lr[2u * i + 1u] *= g;
    }
}

/* Takes the n frames of lr down to silence at their end */
static void fade_out(float* lr, uint32_t n)
{
    uint32_t k = n < WA_FADE ? n : WA_FADE;
    for (uint32_t i = 0; i < k; ++i) {
        float g = (float)(k - 1u - i) / (float)k;
        lr[2u * (n - k + i)]      *= g;
        lr[2u * (n - k + i) + 1u] *= g;
    }
}

/* A block without audio: the last sample goes down to silence instead of stopping dead */
static void let_down(WaHead* h, float* lr, uint32_t frames)
{
    uint32_t k = frames < WA_FADE ? frames : WA_FADE;
    for (uint32_t i = 0; i < frames; ++i) {
        float g = i < k ? (float)(k - 1u - i) / (float)k : 0.0f;
        lr[2u * i]      = h->last[0] * g;
        lr[2u * i + 1u] = h->last[1] * g;
    }
    h->last[0] = h->last[1] = 0.0f;
}

/* It ran out: by this many seconds, as far as that is known. It counts as a fall, and a little stays for good. */
static void grow_margin(RataWaStream* s, double by)
{
    const double hw = (double)s->hw_sr, most = WA_FALL_MAX * hw + 0.5 * s->period;
    s->fall += (by > 0.002 ? by : 0.002) * hw;
    if (s->fall > most) s->fall = most;
    if (s->fall > s->fall_now) s->fall_now = s->fall;
    s->jit += 0.001;
    if (s->jit > WA_JIT_MAX) s->jit = WA_JIT_MAX;
}

/* When the packet about to be stored happened */
static void map_time(RataWaStream* s, uint32_t nf, uint64_t qpc, int64_t now)
{
    double next = s->map_t + (double)(s->wp - s->map_idx) / ((double)s->hw_sr * rata_drift_rate(&s->h.drift));
    double came = (double)now / WA_HNS - (double)nf / (double)s->hw_sr;
    if (s->clk_ok) {
        s->map_t = (double)qpc / WA_HNS;
    } else if (s->map_ok && s->clk_t && now - s->clk_t < 20000000) {
        s->map_t = next;                                 /* one stamp missing: it goes on from the last good one */
    } else if (!s->map_ok || came < next || came > next + 0.2) {
        s->map_t = came;                                 /* never earlier than it came; much later: after a pause */
    } else {
        s->map_t = next + 0.0005 * (came - next);        /* late packets do not count, a slow clock does */
    }
    s->map_idx = s->wp;
    s->map_ok  = true;
}

/* Before the frames of a packet are stored: when they happened, and what was waited for */
static void packet_time(RataWaStream* s, uint32_t nf, uint64_t qpc, bool bad, int64_t now)
{
    int64_t age = now - (int64_t)qpc;
    s->got_first = true;
    s->clk_ok = !bad && qpc != 0 && age > -2000000 && age < 5000000 && (int64_t)qpc > s->clk_t;
    map_time(s, nf, qpc, now);
    if (s->dry_t > 0.0) {                                /* an input: this one was waited for */
        grow_margin(s, (double)now / WA_HNS - s->dry_t);
        s->dry_t = 0.0;
    }
}

static void drain_remote(RataWaStream* s, int64_t now)
{
    const uint32_t mask = s->ring_len - 1u;
    const float*   d;
    uint32_t n;
    int64_t  t;
    bool     lost;
    while ((d = rata_remote_in_next(s->rin, &n, &t, &lost)) != NULL) {
        if (lost) InterlockedIncrement(&s->over);
        packet_time(s, n, (uint64_t)t, false, now);
        if (s->clk_ok) { s->clk_idx = s->wp; s->clk_t = t; rata_drift_point(&s->h.drift, s->clk_idx, (double)t / WA_HNS); }
        for (uint32_t i = 0; i < n; ++i) {
            float* o = s->ring + 2u * ((uint32_t)(s->wp + i) & mask);
            for (int c = 0; c < 2; ++c) { const float v = d[2u * i + (uint32_t)c]; o[c] = isfinite(v) ? clampf(v, -64.0f, 64.0f) : 0.0f; }
        }
        s->wp += n;
        rata_remote_in_done(s->rin);
    }
    if (rata_remote_in_dead(s->rin)) InterlockedExchange(&s->lost, 1);
}

static void drain_media(RataWaStream* s, int64_t now)
{
    const uint32_t mask = s->ring_len - 1u, ch = s->ch;
    uint32_t n;
    int64_t  t;
    while ((n = rata_media_in_take(s->med, now, s->tmp, WA_MED_FRAMES, &t)) > 0u) {
        packet_time(s, n, (uint64_t)t, false, now);
        if (s->clk_ok) { s->clk_idx = s->wp; s->clk_t = t; rata_drift_point(&s->h.drift, s->clk_idx, (double)t / WA_HNS); }
        for (uint32_t i = 0; i < n; ++i) {
            const float* d = s->tmp + (size_t)i * ch;
            float*       o = s->ring + 2u * ((uint32_t)(s->wp + i) & mask);
            float l = d[s->cl], r = d[s->cr];
            if (s->downmix) {
                l = r = 0.0f;
                for (uint32_t c = 0; c < ch; ++c) { l += s->mix_l[c] * d[c]; r += s->mix_r[c] * d[c]; }
            }
            o[0] = isfinite(l) ? clampf(l, -64.0f, 64.0f) : 0.0f;
            o[1] = isfinite(r) ? clampf(r, -64.0f, 64.0f) : 0.0f;
        }
        s->wp += n;
    }
}

static void drain(RataWaStream* s, int64_t now)
{
    UINT32 pkt = 0;
    HRESULT hr;
    const uint32_t stride = s->bytes * s->ch, mask = s->ring_len - 1u;
    while (SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(s->cap, &pkt)) && pkt > 0u) {
        BYTE*  data = NULL;
        UINT32 nf = 0;
        DWORD  fl = 0;
        UINT64 dpos = 0, qpc = 0;
        hr = IAudioCaptureClient_GetBuffer(s->cap, &data, &nf, &fl, &dpos, &qpc);
        if (FAILED(hr) || nf == 0u) break;
        bool silent = (fl & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data;
        if ((fl & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) && s->got_first && !s->loop) InterlockedIncrement(&s->over);
        packet_time(s, nf, qpc, (fl & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0, now);
        if (s->loop_dry) {
            /* Goes on exactly where it stopped: the packet was late. Otherwise nothing was playing. */
            double gap = (double)((int64_t)qpc - s->clk_t) / WA_HNS - (double)(s->wp - s->clk_idx) / (double)s->hw_sr;
            s->loop_dry = false;
            if (s->clk_ok && s->clk_t && fabs(gap) < 0.003) {
                InterlockedIncrement(&s->under);
                if (s->h.on && !s->h.primed) grow_margin(s, 0.0);
            }
        }
        if (s->clk_ok) {
            s->clk_idx = s->wp;
            s->clk_t   = (int64_t)qpc;
            rata_drift_point(&s->h.drift, s->clk_idx, (double)s->clk_t / WA_HNS);
        }
        for (UINT32 i = 0; i < nf; ++i) {
            float* d = s->ring + 2u * ((uint32_t)(s->wp + i) & mask);
            if (silent) { d[0] = d[1] = 0.0f; continue; }
            const uint8_t* fr = data + (size_t)i * stride;
            if (s->downmix) {
                float l = 0.0f, r = 0.0f;
                for (uint32_t c = 0; c < s->ch; ++c) {
                    float v = decode1(fr + c * s->bytes, s->fmt);
                    l += s->mix_l[c] * v;
                    r += s->mix_r[c] * v;
                }
                d[0] = l;
                d[1] = r;
            } else {
                d[0] = decode1(fr + s->cl * s->bytes, s->fmt);
                d[1] = decode1(fr + s->cr * s->bytes, s->fmt);
            }
        }
        s->wp += nf;
        s->err_run = 0u;
        s->alive_t = now;
        IAudioCaptureClient_ReleaseBuffer(s->cap, nf);
    }
    if (FAILED(hr)) stream_error(s, hr);
    if (s->alive_t == 0) s->alive_t = now;
    if (!s->loop && now - s->alive_t > WA_STUCK) InterlockedExchange(&s->lost, 1);
}

static void feed_ring(RataWaStream* s, WaHead* h, uint32_t n)
{
    uint32_t at = (uint32_t)h->rp & (s->ring_len - 1u);
    uint32_t a  = s->ring_len - at < n ? s->ring_len - at : n;
    rata_rs_feed(h->rs, s->ring + 2u * at, a);
    if (n > a) rata_rs_feed(h->rs, s->ring, n - a);
    h->rp += n;
}

static void head_pull(RataWaStream* s, bool deep, float* out, uint32_t frames, bool lost, double now)
{
    WaHead*      h      = deep ? &s->deep : &s->h;
    const double hw     = (double)s->hw_sr, dt = (double)frames / (double)s->key.eng_sr;
    double       target = level_target(s, frames);
    double       start  = target + 0.5 * s->period;      /* a packet has usually just come in */
    if (!h->on) {                                        /* nobody read here until now: what the ring still has is good */
        int64_t old = s->wp - (int64_t)(s->ring_len / 2u);
        h->on     = true;
        h->primed = false;
        h->rp     = old > h->rp ? old : h->rp;
    }
    double  level  = (double)(s->wp - h->rp);

    if (!h->primed) {
        int64_t at = s->wp - (int64_t)start;
        if (deep) {
            /* The frame that happened RATA_WA_DEEP_S ago, or an older one when the packets take so
               long that too little would be left to wait for late ones */
            int64_t most = s->wp - (int64_t)(WA_DEEP_MIN * hw + 0.5 * s->period + dt * hw);
            at = h->rp + (int64_t)((head_age(s, h, h->rp, frames, now) - RATA_WA_DEEP_S) * hw * rata_drift_rate(&s->h.drift));
            if (at > most) at = most;
        }
        if (!s->map_ok || at < h->rp || lost) { let_down(h, out, frames); return; }
        h->rp  = at;
        h->age = head_age(s, h, at, frames, now);
        level  = (double)(s->wp - h->rp);
        rata_rs_reset(h->rs);
        rata_drift_restart(&h->drift);
        h->run_s   = 0.0;
        h->primed  = true;
        h->fade_in = 0u;
    }

    /* The live reader keeps its level, the deep one the time: that has no steps of a packet */
    double   age  = head_age(s, h, h->rp, frames, now);
    double   corr = deep ? rata_drift_level(&h->drift, age * hw, h->age * hw, 0.0001 * hw, dt)
                         : rata_drift_level(&h->drift, level, target, WA_SLACK * s->period, dt);
    if (!deep) {
        h->age += (age - h->age) * (1.0 - exp(-dt / 2.0));
        see_fall(s, level, h->drift.level, dt);
    }
    double   step = s->base * rata_drift_rate(&s->h.drift) * (1.0 + corr);
    uint32_t need = rata_rs_need(h->rs, frames, step);
    uint32_t have = level > 0.0 ? (uint32_t)level : 0u;
    bool     dry  = have < need;
    bool     over = level > target + 0.045 * hw;         /* far behind: the engine stopped for a while */
    if (deep) over = age > h->age + 0.045 || fabs(h->drift.level / hw - h->age) > 0.010;     /* or frames were lost */

    feed_ring(s, h, dry ? have : need);
    uint32_t n = rata_rs_run(h->rs, out, frames, step);
    fade_in(h, out, n);
    if (dry || over) {
        h->primed = false;
        if (!s->loop) {
            InterlockedIncrement(dry ? &s->under : &s->over);
            if (dry && !deep) s->dry_t = now;
        } else if (dry) {
            s->loop_dry = true;
        }
        if (n < frames - n) {                            /* too few to fade: the rest of the block goes down */
            if (n) { h->last[0] = out[2u * n - 2u]; h->last[1] = out[2u * n - 1u]; }
            let_down(h, out + 2u * n, frames - n);
            return;
        }
        fade_out(out, n);
    }
    if (n < frames) memset(out + 2u * n, 0, (size_t)(frames - n) * 2u * sizeof(float));
    h->last[0] = out[2u * (frames - 1u)];
    h->last[1] = out[2u * (frames - 1u) + 1u];
    InterlockedExchange(&s->age_us[deep ? 1 : 0], (LONG)lrint(h->age * 1e6));
    if (!deep) InterlockedExchange(&s->lat_us, (LONG)(1e6 * ((target + rata_rs_delay(h->rs)) / hw + s->dev_lat)));
}

void rata_wa_pull(RataWaStream* s, float* live, float* deep, uint32_t frames, int64_t now)
{
    bool lost = rata_wa_lost(s);
    if (!lost) { if (s->rin) drain_remote(s, now); else if (s->med) drain_media(s, now); else drain(s, now); }
    if (live) head_pull(s, false, live, frames, lost, (double)now / WA_HNS);
    else      s->h.on = false;
    if (deep) head_pull(s, true, deep, frames, lost, (double)now / WA_HNS);
    else      s->deep.on = false;
    InterlockedExchange(&s->deep_only, !live && deep);
    InterlockedExchange(&s->ppm10, (LONG)lrint((rata_drift_rate(&s->h.drift) - 1.0) * 1e7));
}

static void render_clock(RataWaStream* s, int64_t now)
{
    if (!s->clk || now < s->clk_next) return;
    s->clk_next = now + 100000;                          /* every 10 ms */
    UINT64 pos = 0, qpc = 0;
    if (IAudioClock_GetPosition(s->clk, &pos, &qpc) != S_OK || qpc == 0 || pos == 0) return;
    s->clk_idx = (int64_t)((double)pos * (double)s->hw_sr / (double)s->clk_freq);
    s->clk_t   = (int64_t)qpc;
    s->clk_ok  = now - s->clk_t > -2000000 && now - s->clk_t < 5000000;
    if (s->clk_ok) rata_drift_point(&s->h.drift, s->clk_idx, (double)s->clk_t / WA_HNS);
}

void rata_wa_push(RataWaStream* s, const float* in, uint32_t frames, int64_t now)
{
    if (rata_wa_lost(s)) return;
    if (s->rout) { rata_remote_out_push(s->rout, in, frames, now - (int64_t)(s->happened * WA_HNS)); return; }
    UINT32  pad = 0;
    HRESULT hr = IAudioClient_GetCurrentPadding(s->client, &pad);
    if (FAILED(hr)) { stream_error(s, hr); return; }
    if (pad != s->last_pad || s->alive_t == 0 || pad == 0u) s->alive_t = now;
    if (now - s->alive_t > WA_STUCK) { InterlockedExchange(&s->lost, 1); return; }
    render_clock(s, now);
    double target = level_target(s, frames);

    if (pad == 0u && s->h.primed) {
        if (s->pushed > 2u * s->key.eng_sr) {            /* not while the device gets going: it takes a period more */
            InterlockedIncrement(&s->under);
            grow_margin(s, 0.0);
            target = level_target(s, frames);
        }
        s->h.primed = false;
    }
    if (s->pushed <= 2u * s->key.eng_sr) s->pushed += frames;
    if (!s->h.primed) {
        /* The device takes a period at a time. Right after it took one the level is at its lowest:
           half a period under its average. Anywhere else nobody knows where in between it is. */
        bool   rush = now - s->push_t < (int64_t)(0.25 * WA_HNS * (double)frames / (double)s->key.eng_sr);
        s->push_t = now;
        if (rush) { s->last_pad = pad; return; }         /* the engine makes up for lost time: these blocks are late already */
        bool   took = (double)s->last_pad - (double)pad > 0.25 * s->period;
        double top  = target + 0.5 * s->period;
        if (top > (double)s->buf_frames) top = (double)s->buf_frames;
        double want = took ? target - 0.5 * s->period : top;
        s->wait_s += (double)frames / (double)s->key.eng_sr;
        bool   late = s->wait_s * (double)s->hw_sr > 6.0 * s->period + (double)s->buf_frames;       /* it moves in another way */
        if (late && !took) want = target;
        if ((double)pad < want) {
            uint32_t fill = (uint32_t)(want - (double)pad);
            if (FAILED(hr = render_silence(s, fill))) { stream_error(s, hr); return; }
            pad += fill;
        }
        if ((!took && !late) || (double)pad > want + 0.1 * s->period + 2.0 * (double)frames / s->base) { s->last_pad = pad; return; }
        s->wait_s = 0.0;
        rata_rs_reset(s->h.rs);
        rata_drift_restart(&s->h.drift);
        s->h.run_s   = 0.0;
        s->h.primed  = true;
        s->h.fade_in = 0u;
    }

    double corr = rata_drift_level(&s->h.drift, (double)pad, target, WA_SLACK * s->period, (double)frames / (double)s->key.eng_sr);

    see_fall(s, (double)pad, s->h.drift.level, (double)frames / (double)s->key.eng_sr);

    /* In silence a block more or less is not heard: the level goes back at once */
    float pk = 0.0f;
    for (uint32_t i = 0; i < frames * 2u; ++i) if (fabsf(in[i]) > pk) pk = fabsf(in[i]);
    s->quiet = pk < 1e-5f ? s->quiet + frames : 0u;
    if (s->quiet > 2048u) {
        double blk = (double)frames / s->base, off = s->h.drift.level - target;
        if (off > blk + WA_SLACK * s->period) {
            s->h.drift.level -= blk;
            s->last_pad     = pad;
            return;
        }
        if (off < -blk - WA_SLACK * s->period && s->buf_frames > pad + 2u * (uint32_t)blk + 64u) {
            if (FAILED(hr = render_silence(s, (uint32_t)blk))) { stream_error(s, hr); return; }
            pad            += (uint32_t)blk;
            s->h.drift.level += blk;
        }
    }

    double step = s->base / rata_drift_rate(&s->h.drift) * (1.0 + corr);
    rata_rs_feed(s->h.rs, in, frames);
    uint32_t n = rata_rs_run(s->h.rs, s->tmp, s->tmp_len, step);
    uint32_t space = s->buf_frames > pad ? s->buf_frames - pad : 0u;
    fade_in(&s->h, s->tmp, n);
    if (n > space || (double)pad > target + 0.045 * (double)s->hw_sr) {
        if (n > space) n = space;
        fade_out(s->tmp, n);
        s->h.primed = false;
        InterlockedIncrement(&s->over);
    }
    if (n > 0u) {
        BYTE* dst = NULL;
        hr = IAudioRenderClient_GetBuffer(s->ren, n, &dst);
        if (FAILED(hr) || !dst) { stream_error(s, hr); return; }
        const uint32_t stride = s->bytes * s->ch;
        if (s->ch > 2u) memset(dst, 0, (size_t)n * stride);
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t* fr = dst + (size_t)i * stride;
            float l = s->tmp[2u * i], r = s->tmp[2u * i + 1u];
            if (s->cl == s->cr) {
                encode1(fr + s->cl * s->bytes, 0.5f * (l + r), s->fmt);
            } else {
                encode1(fr + s->cl * s->bytes, l, s->fmt);
                encode1(fr + s->cr * s->bytes, r, s->fmt);
            }
        }
        hr = IAudioRenderClient_ReleaseBuffer(s->ren, n, 0);
        if (FAILED(hr)) { stream_error(s, hr); return; }
        s->wp += n;
        s->err_run = 0u;
    }
    s->last_pad = pad + n;

    double lat = target / (double)s->hw_sr + ((double)frames + rata_rs_delay(s->h.rs)) / (double)s->key.eng_sr + s->dev_lat;
    InterlockedExchange(&s->lat_us, (LONG)(lat * 1e6));
    InterlockedExchange(&s->ppm10, (LONG)lrint((rata_drift_rate(&s->h.drift) - 1.0) * 1e7));
}
