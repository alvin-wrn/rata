#define COBJMACROS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rata_audio.h"

#define RATA_ENG_SR         48000u
#define RATA_RING_FRAMES    16384u
#define RATA_RING_MASK      (RATA_RING_FRAMES - 1u)
#define RATA_MAX_STEP       1024u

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

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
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

typedef struct RataStreamSlot {
    bool                active;
    bool                started;
    RataNodeKind        kind;
    wchar_t             dev_id[256];
    IAudioClient*       client;
    IAudioCaptureClient* cap;
    IAudioRenderClient*  ren;
    UINT32              buf_frames;
    uint32_t            hw_sr;
    uint32_t            hw_ch;
    uint16_t            hw_bits;
    bool                hw_float;

    /* Stereo capture ring buffer (written at hw_sr, read at RATA_ENG_SR). */
    float*              ring;
    uint32_t            wp;
    uint32_t            rp;
    double              src_frac;
} RataStreamSlot;

struct RataAudioEngine {
    RataAppState*   st;
    HANDLE          thread;
    HANDLE          wake_ev;
    volatile LONG   stop_req;
    volatile LONG   sync_req;

    IMMDeviceEnumerator* enum_dev;
    PFN_ActivateAudioInterfaceAsync pfn_activate_async;
    HMODULE         mmdev_mod;

    RataStreamSlot  slots[RATA_MAX_NODES];
    float           node_buf[RATA_MAX_NODES][RATA_MAX_STEP * 2u];
    float           ren_tmp[RATA_MAX_STEP * 8u];

    /* Cached snapshot so mute/wire edits do not restart open streams. */
    uint32_t        last_seq;
    uint32_t        cur_buf_samples;
    RataAudioMode   cur_mode;
    RataNode        nodes_snap[RATA_MAX_NODES];
    RataWire        wires_snap[RATA_MAX_WIRES];
    RataBus         buses_snap[RATA_MAX_BUSES];
};

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float clamp_f32(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static bool fmt_is_float(const WAVEFORMATEX* wf)
{
    if (!wf) return false;
    if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
        wf->cbSize >= (sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))) {
        const WAVEFORMATEXTENSIBLE* ext = (const WAVEFORMATEXTENSIBLE*)wf;
        return IsEqualGUID(&ext->SubFormat, &r_SUBTYPE_IEEE_FLOAT) != 0;
    }
    return false;
}

static float decode_sample(const uint8_t* p, bool is_float, uint16_t bits)
{
    if (is_float && bits == 32) {
        float v;
        memcpy(&v, p, sizeof(float));
        return clamp_f32(v, -2.0f, 2.0f);
    }
    if (!is_float && bits == 16) {
        int16_t v;
        memcpy(&v, p, sizeof(int16_t));
        return (float)v / 32768.0f;
    }
    if (!is_float && bits == 24) {
        int32_t v = ((int32_t)p[0] << 8) | ((int32_t)p[1] << 16) | ((int32_t)p[2] << 24);
        return (float)(v >> 8) / 8388608.0f;
    }
    if (!is_float && bits == 32) {
        int32_t v;
        memcpy(&v, p, sizeof(int32_t));
        return (float)v / 2147483648.0f;
    }
    return 0.0f;
}

static void encode_sample(uint8_t* p, float s, bool is_float, uint16_t bits)
{
    s = clamp_f32(s, -1.0f, 1.0f);
    if (is_float && bits == 32) {
        memcpy(p, &s, sizeof(float));
        return;
    }
    if (!is_float && bits == 16) {
        int32_t q = (int32_t)lrintf(s * 32767.0f);
        if (q < -32768) q = -32768;
        if (q >  32767) q =  32767;
        int16_t v = (int16_t)q;
        memcpy(p, &v, sizeof(int16_t));
        return;
    }
    if (!is_float && bits == 24) {
        int32_t q = (int32_t)lrintf(s * 8388607.0f);
        if (q < -8388608) q = -8388608;
        if (q >  8388607) q =  8388607;
        p[0] = (uint8_t)(q & 0xFF);
        p[1] = (uint8_t)((q >> 8) & 0xFF);
        p[2] = (uint8_t)((q >> 16) & 0xFF);
        return;
    }
    if (!is_float && bits == 32) {
        int64_t q = (int64_t)llround((double)s * 2147483647.0);
        if (q < -2147483648LL) q = -2147483648LL;
        if (q >  2147483647LL) q =  2147483647LL;
        int32_t v = (int32_t)q;
        memcpy(p, &v, sizeof(int32_t));
    }
}

static void slot_close(RataStreamSlot* s)
{
    if (s->started && s->client) {
        IAudioClient_Stop(s->client);
    }
    if (s->cap) { IAudioCaptureClient_Release(s->cap); s->cap = NULL; }
    if (s->ren) { IAudioRenderClient_Release(s->ren); s->ren = NULL; }
    if (s->client) { IAudioClient_Release(s->client); s->client = NULL; }
    if (s->ring) { free(s->ring); s->ring = NULL; }
    memset(s, 0, sizeof(*s));
}

static IAudioClient* open_process_loopback_client(RataAudioEngine* eng)
{
    if (!eng->pfn_activate_async) return NULL;

    RataActivateHandler* h = (RataActivateHandler*)calloc(1, sizeof(*h));
    if (!h) return NULL;
    h->iface.lpVtbl = &g_ah_vtbl;
    h->ref_count    = 1;
    h->done_event   = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!h->done_event) { free(h); return NULL; }

    RataAudioActivationParams ap;
    memset(&ap, 0, sizeof(ap));
    ap.ActivationType = RATA_ACTIVATION_PROCESS_LOOPBACK;
    ap.ProcessLoopbackParams.TargetProcessId     = GetCurrentProcessId();
    ap.ProcessLoopbackParams.ProcessLoopbackMode = RATA_PROC_LOOPBACK_EXCLUDE;

    PROPVARIANT pv;
    memset(&pv, 0, sizeof(pv));
    pv.vt               = VT_BLOB;
    pv.blob.cbSize      = sizeof(ap);
    pv.blob.pBlobData   = (BYTE*)&ap;

    IActivateAudioInterfaceAsyncOperation* op = NULL;
    HRESULT hr = eng->pfn_activate_async(
        VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
        &r_IID_IAudioClient,
        &pv,
        &h->iface,
        &op);

    IAudioClient* client = NULL;
    if (SUCCEEDED(hr) && op) {
        if (WaitForSingleObject(h->done_event, 3000) == WAIT_OBJECT_0) {
            HRESULT hr_act = E_FAIL;
            IUnknown* unk = NULL;
            if (SUCCEEDED(IActivateAudioInterfaceAsyncOperation_GetActivateResult(op, &hr_act, &unk)) &&
                SUCCEEDED(hr_act) && unk) {
                IUnknown_QueryInterface(unk, &r_IID_IAudioClient, (void**)&client);
                IUnknown_Release(unk);
            }
        }
        IActivateAudioInterfaceAsyncOperation_Release(op);
    }

    ah_release(&h->iface);
    return client;
}

static IMMDevice* get_mmdevice_for_node(IMMDeviceEnumerator* en, RataNodeKind kind, const wchar_t* dev_id)
{
    IMMDevice* dev = NULL;
    if (dev_id && dev_id[0] != L'\0' && wcscmp(dev_id, L"SYSTEM_LOOPBACK") != 0) {
        if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(en, dev_id, &dev)) && dev) {
            return dev;
        }
    }
    EDataFlow flow = (kind == RATA_NODE_INPUT) ? eCapture : eRender;
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, flow, eConsole, &dev);
    return dev;
}

static void fill_float_stereo_wf(WAVEFORMATEXTENSIBLE* ext, uint32_t sr)
{
    memset(ext, 0, sizeof(*ext));
    ext->Format.wFormatTag           = WAVE_FORMAT_EXTENSIBLE;
    ext->Format.nChannels            = 2;
    ext->Format.nSamplesPerSec       = sr;
    ext->Format.wBitsPerSample       = 32;
    ext->Format.nBlockAlign          = 8;
    ext->Format.nAvgBytesPerSec      = sr * 8u;
    ext->Format.cbSize               = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    ext->Samples.wValidBitsPerSample = 32;
    ext->dwChannelMask               = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    ext->SubFormat                   = r_SUBTYPE_IEEE_FLOAT;
}

static bool slot_open(RataAudioEngine* eng, RataStreamSlot* s, const RataNode* nd,
                      uint32_t buf_samples, RataAudioMode mode)
{
    slot_close(s);
    if (!eng->enum_dev || !nd->used) return false;
    if (nd->kind == RATA_NODE_BUS) return false;

    bool is_sys_loop = (nd->kind == RATA_NODE_LOOPBACK &&
                        (nd->dev_id[0] == L'\0' || wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0));
    bool is_capture  = (nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_LOOPBACK);
    DWORD flags      = (nd->kind == RATA_NODE_LOOPBACK) ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0u;

    IMMDevice* dev = NULL;
    IAudioClient* client = NULL;
    WAVEFORMATEX* mix = NULL;
    WAVEFORMATEXTENSIBLE proc_wf;
    const WAVEFORMATEX* use_wf = NULL;

    if (is_sys_loop) {
        client = open_process_loopback_client(eng);
        if (client) {
            fill_float_stereo_wf(&proc_wf, RATA_ENG_SR);
            use_wf = &proc_wf.Format;
        }
    }

    if (!client) {
        /* Either standard endpoint, per-device loopback, or older Win10 loopback fallback */
        dev = get_mmdevice_for_node(eng->enum_dev, nd->kind, nd->dev_id);
        if (!dev) return false;
        if (FAILED(IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&client)) || !client) {
            IMMDevice_Release(dev);
            return false;
        }
        if (FAILED(IAudioClient_GetMixFormat(client, &mix)) || !mix) {
            IAudioClient_Release(client);
            IMMDevice_Release(dev);
            return false;
        }
        use_wf = mix;
    }

    uint32_t sr = use_wf->nSamplesPerSec ? use_wf->nSamplesPerSec : RATA_ENG_SR;
    REFERENCE_TIME dur = (REFERENCE_TIME)((10000000ULL * clamp_u32(buf_samples * 2u, 256u, 2048u)) / sr);
    if (dur < 50000LL) dur = 50000LL; /* >= 5ms shared ring cushion */

    AUDCLNT_SHAREMODE share = AUDCLNT_SHAREMODE_SHARED;
    HRESULT hr = E_FAIL;

    /* Try Exclusive mode when requested on direct Input/Output nodes with a hardware IMMDevice. */
    if (mode == RATA_MODE_EXCLUSIVE && dev && nd->kind != RATA_NODE_LOOPBACK) {
        REFERENCE_TIME def_per = 0, min_per = 0;
        IAudioClient_GetDevicePeriod(client, &def_per, &min_per);
        REFERENCE_TIME ex_dur = (REFERENCE_TIME)((10000000ULL * buf_samples) / sr);
        if (ex_dur < min_per) ex_dur = min_per;
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, ex_dur, ex_dur, use_wf, NULL);
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
            UINT32 aligned = 0;
            if (SUCCEEDED(IAudioClient_GetBufferSize(client, &aligned)) && aligned > 0) {
                REFERENCE_TIME aligned_hns = (REFERENCE_TIME)((10000000ULL * aligned + sr - 1u) / sr);
                IAudioClient_Release(client);
                client = NULL;
                if (SUCCEEDED(IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&client)) && client) {
                    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0,
                                                 aligned_hns, aligned_hns, use_wf, NULL);
                }
            }
        }
        if (SUCCEEDED(hr)) {
            share = AUDCLNT_SHAREMODE_EXCLUSIVE;
        } else {
            /* Re-activate clean IAudioClient for Shared fallback */
            if (client) { IAudioClient_Release(client); client = NULL; }
            if (SUCCEEDED(IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&client)) && client) {
                hr = E_FAIL;
            }
        }
    }

    if (share == AUDCLNT_SHAREMODE_SHARED && client) {
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags, dur, 0, use_wf, NULL);
    }

    if (FAILED(hr) || !client) {
        if (mix) CoTaskMemFree(mix);
        if (client) IAudioClient_Release(client);
        if (dev) IMMDevice_Release(dev);
        return false;
    }

    UINT32 bframes = 0;
    IAudioClient_GetBufferSize(client, &bframes);

    bool ok = false;
    if (is_capture) {
        ok = SUCCEEDED(IAudioClient_GetService(client, &r_IID_IAudioCaptureClient, (void**)&s->cap)) && s->cap;
        if (ok) {
            s->ring = (float*)calloc(RATA_RING_FRAMES * 2u, sizeof(float));
            if (!s->ring) ok = false;
        }
    } else {
        ok = SUCCEEDED(IAudioClient_GetService(client, &r_IID_IAudioRenderClient, (void**)&s->ren)) && s->ren;
        if (ok && bframes > 0) {
            /* Pre-fill small silence cushion so render starts cleanly */
            UINT32 pre = bframes / 4u;
            if (pre > 256u) pre = 256u;
            BYTE* dst = NULL;
            if (pre > 0 && SUCCEEDED(IAudioRenderClient_GetBuffer(s->ren, pre, &dst)) && dst) {
                memset(dst, 0, pre * use_wf->nBlockAlign);
                IAudioRenderClient_ReleaseBuffer(s->ren, pre, AUDCLNT_BUFFERFLAGS_SILENT);
            }
        }
    }

    if (!ok || FAILED(IAudioClient_Start(client))) {
        if (mix) CoTaskMemFree(mix);
        if (s->cap) { IAudioCaptureClient_Release(s->cap); s->cap = NULL; }
        if (s->ren) { IAudioRenderClient_Release(s->ren); s->ren = NULL; }
        if (s->ring) { free(s->ring); s->ring = NULL; }
        IAudioClient_Release(client);
        if (dev) IMMDevice_Release(dev);
        return false;
    }

    s->active     = true;
    s->started    = true;
    s->kind       = nd->kind;
    wcsncpy(s->dev_id, nd->dev_id, 255);
    s->dev_id[255] = L'\0';
    s->client     = client;
    s->buf_frames = bframes;
    s->hw_sr      = sr;
    s->hw_ch      = use_wf->nChannels ? use_wf->nChannels : 2u;
    s->hw_bits    = use_wf->wBitsPerSample ? use_wf->wBitsPerSample : 32u;
    s->hw_float   = fmt_is_float(use_wf);

    if (mix) CoTaskMemFree(mix);
    if (dev) IMMDevice_Release(dev);
    return true;
}

static void drain_node_capture(RataStreamSlot* s)
{
    if (!s->active || !s->cap || !s->ring) return;

    UINT32 pkt = 0;
    uint32_t ch = s->hw_ch ? s->hw_ch : 2u;
    uint32_t stride = (s->hw_bits / 8u) * ch;
    if (stride == 0) return;

    while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(s->cap, &pkt)) && pkt > 0) {
        BYTE* data = NULL;
        UINT32 nf = 0;
        DWORD flags = 0;
        HRESULT hr = IAudioCaptureClient_GetBuffer(s->cap, &data, &nf, &flags, NULL, NULL);
        if (FAILED(hr) || nf == 0) break;

        bool silent = ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) || !data;
        uint32_t bps = s->hw_bits / 8u;

        for (UINT32 i = 0; i < nf; i++) {
            float l = 0.0f, r = 0.0f;
            if (!silent) {
                const uint8_t* frame = data + i * stride;
                l = decode_sample(frame, s->hw_float, s->hw_bits);
                r = (ch >= 2u) ? decode_sample(frame + bps, s->hw_float, s->hw_bits) : l;
            }
            uint32_t idx = (s->wp & RATA_RING_MASK) * 2u;
            s->ring[idx]      = l;
            s->ring[idx + 1u] = r;
            s->wp++;
        }

        IAudioCaptureClient_ReleaseBuffer(s->cap, nf);
    }

    /* Drop stale overflow if UI or consumer paused briefly */
    int32_t avail = (int32_t)(s->wp - s->rp);
    if (avail > (int32_t)(RATA_RING_FRAMES / 2u)) {
        s->rp = s->wp - 2048u;
    }
}

static void pull_capture_resampled(RataStreamSlot* s, float* out_lr, uint32_t frames, bool muted)
{
    if (muted || !s->active || !s->ring) {
        memset(out_lr, 0, frames * 2u * sizeof(float));
        if (s->active && s->ring) s->rp = s->wp;
        return;
    }

    int32_t avail = (int32_t)(s->wp - s->rp);
    if (avail <= 1) {
        memset(out_lr, 0, frames * 2u * sizeof(float));
        return;
    }

    /* Keep catchup latency tight (~2 * frames + small jitter margin) */
    int32_t max_lat = (int32_t)(frames * 4u + (s->hw_sr / 100u));
    if (avail > max_lat) {
        s->rp = s->wp - (uint32_t)(frames * 2u);
        s->src_frac = 0.0;
        avail = (int32_t)(s->wp - s->rp);
    }

    double ratio = (double)s->hw_sr / (double)RATA_ENG_SR;
    for (uint32_t i = 0; i < frames; i++) {
        avail = (int32_t)(s->wp - s->rp);
        if (avail <= 1) {
            out_lr[i * 2u]      = 0.0f;
            out_lr[i * 2u + 1u] = 0.0f;
            continue;
        }

        uint32_t i0 = (s->rp & RATA_RING_MASK) * 2u;
        uint32_t i1 = ((s->rp + 1u) & RATA_RING_MASK) * 2u;
        float t = (float)s->src_frac;
        out_lr[i * 2u]      = s->ring[i0]      + (s->ring[i1]      - s->ring[i0])      * t;
        out_lr[i * 2u + 1u] = s->ring[i0 + 1u] + (s->ring[i1 + 1u] - s->ring[i0 + 1u]) * t;

        s->src_frac += ratio;
        while (s->src_frac >= 1.0) {
            s->src_frac -= 1.0;
            s->rp++;
        }
    }
}

static void push_render_resampled(RataStreamSlot* s, const float* in_lr, uint32_t frames,
                                  float* scratch, bool muted)
{
    if (!s->active || !s->client || !s->ren || s->buf_frames == 0) return;

    UINT32 pad = 0;
    if (FAILED(IAudioClient_GetCurrentPadding(s->client, &pad))) return;
    if (pad >= s->buf_frames) return;

    /* Compute target output frames corresponding to `frames` at hw_sr */
    uint32_t out_frames = (s->hw_sr == RATA_ENG_SR)
        ? frames
        : (uint32_t)(((uint64_t)frames * s->hw_sr + RATA_ENG_SR / 2u) / RATA_ENG_SR);
    if (out_frames == 0) out_frames = 1u;

    UINT32 space = s->buf_frames - pad;
    if (out_frames > space) out_frames = space;
    if (out_frames == 0) return;

    if (out_frames > RATA_MAX_STEP * 4u) out_frames = RATA_MAX_STEP * 4u;

    BYTE* dst = NULL;
    if (FAILED(IAudioRenderClient_GetBuffer(s->ren, out_frames, &dst)) || !dst) return;

    if (muted) {
        IAudioRenderClient_ReleaseBuffer(s->ren, out_frames, AUDCLNT_BUFFERFLAGS_SILENT);
        return;
    }

    if (s->hw_sr == RATA_ENG_SR) {
        for (uint32_t i = 0; i < out_frames; i++) {
            scratch[i * 2u]      = clamp_f32(in_lr[i * 2u],      -1.0f, 1.0f);
            scratch[i * 2u + 1u] = clamp_f32(in_lr[i * 2u + 1u], -1.0f, 1.0f);
        }
    } else {
        double step = (double)frames / (double)out_frames;
        for (uint32_t i = 0; i < out_frames; i++) {
            double pos = i * step;
            uint32_t idx = (uint32_t)pos;
            if (idx >= frames) idx = frames - 1u;
            uint32_t nxt = (idx + 1u < frames) ? (idx + 1u) : idx;
            float t = (float)(pos - (double)idx);
            float l = in_lr[idx * 2u]      + (in_lr[nxt * 2u]      - in_lr[idx * 2u])      * t;
            float r = in_lr[idx * 2u + 1u] + (in_lr[nxt * 2u + 1u] - in_lr[idx * 2u + 1u]) * t;
            scratch[i * 2u]      = clamp_f32(l, -1.0f, 1.0f);
            scratch[i * 2u + 1u] = clamp_f32(r, -1.0f, 1.0f);
        }
    }

    uint32_t ch = s->hw_ch ? s->hw_ch : 2u;
    uint32_t bps = s->hw_bits / 8u;
    uint32_t stride = bps * ch;

    for (uint32_t i = 0; i < out_frames; i++) {
        uint8_t* frame = dst + i * stride;
        float l = scratch[i * 2u];
        float r = scratch[i * 2u + 1u];
        if (ch == 1u) {
            encode_sample(frame, 0.5f * (l + r), s->hw_float, s->hw_bits);
        } else {
            encode_sample(frame,       l, s->hw_float, s->hw_bits);
            encode_sample(frame + bps, r, s->hw_float, s->hw_bits);
            for (uint32_t c = 2u; c < ch; c++) {
                encode_sample(frame + c * bps, 0.0f, s->hw_float, s->hw_bits);
            }
        }
    }

    IAudioRenderClient_ReleaseBuffer(s->ren, out_frames, 0);
}

static bool bus_is_mono(const RataAudioEngine* eng, uint32_t bus_id)
{
    for (int i = 0; i < RATA_MAX_BUSES; i++) {
        if (eng->buses_snap[i].used && eng->buses_snap[i].id == bus_id) {
            return eng->buses_snap[i].routing == RATA_ROUTING_MONO;
        }
    }
    return false;
}

static void process_audio_graph_step(RataAudioEngine* eng, uint32_t step)
{
    /* 1. Fill capture / loopback source buffers */
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &eng->nodes_snap[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_LOOPBACK) {
            pull_capture_resampled(&eng->slots[i], eng->node_buf[i], step, nd->muted);
        } else {
            memset(eng->node_buf[i], 0, step * 2u * sizeof(float));
        }
    }

    /* 2. Propagate signals across BUS nodes in topological passes (loop-safe). */
    bool bus_ready[RATA_MAX_NODES];
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        bus_ready[i] = eng->nodes_snap[i].used &&
                       (eng->nodes_snap[i].kind == RATA_NODE_INPUT ||
                        eng->nodes_snap[i].kind == RATA_NODE_LOOPBACK);
    }

    for (int pass = 0; pass < 8; pass++) {
        bool progressed = false;
        for (int i = 0; i < RATA_MAX_NODES; i++) {
            const RataNode* nd = &eng->nodes_snap[i];
            if (!nd->used || nd->kind != RATA_NODE_BUS || bus_ready[i]) continue;

            /* Wait until upstream nodes feeding this bus are ready unless last pass */
            bool all_up_ready = true;
            for (int w = 0; w < RATA_MAX_WIRES; w++) {
                const RataWire* wr = &eng->wires_snap[w];
                if (!wr->used || wr->muted || wr->dst_node != i) continue;
                int sn = wr->src_node;
                if (sn >= 0 && sn < RATA_MAX_NODES && eng->nodes_snap[sn].used && !bus_ready[sn]) {
                    all_up_ready = false;
                    break;
                }
            }
            if (!all_up_ready && pass < 7) continue;

            if (!nd->muted) {
                bool mono = bus_is_mono(eng, nd->bus_id);
                for (int w = 0; w < RATA_MAX_WIRES; w++) {
                    const RataWire* wr = &eng->wires_snap[w];
                    if (!wr->used || wr->muted || wr->dst_node != i) continue;
                    int sn = wr->src_node;
                    if (sn < 0 || sn >= RATA_MAX_NODES || !eng->nodes_snap[sn].used) continue;
                    if (eng->nodes_snap[sn].muted) continue;

                    uint32_t sch = (wr->src_pin == 1) ? 1u : 0u;
                    uint32_t dch = mono ? 0u : ((wr->dst_pin == 1) ? 1u : 0u);
                    const float* sb = eng->node_buf[sn];
                    float*       db = eng->node_buf[i];
                    for (uint32_t f = 0; f < step; f++) {
                        db[f * 2u + dch] += sb[f * 2u + sch];
                    }
                }
                if (mono) {
                    /* Mirror mono channel 0 to 1 for convenience */
                    float* db = eng->node_buf[i];
                    for (uint32_t f = 0; f < step; f++) {
                        db[f * 2u + 1u] = db[f * 2u];
                    }
                }
            }
            bus_ready[i] = true;
            progressed = true;
        }
        if (!progressed) break;
    }

    /* 3. Sum wires into active OUTPUT nodes and push to WASAPI render endpoints */
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &eng->nodes_snap[i];
        if (!nd->used || nd->kind != RATA_NODE_OUTPUT) continue;

        float* db = eng->node_buf[i];
        if (!nd->muted) {
            for (int w = 0; w < RATA_MAX_WIRES; w++) {
                const RataWire* wr = &eng->wires_snap[w];
                if (!wr->used || wr->muted || wr->dst_node != i) continue;
                int sn = wr->src_node;
                if (sn < 0 || sn >= RATA_MAX_NODES || !eng->nodes_snap[sn].used) continue;
                if (eng->nodes_snap[sn].muted) continue;

                uint32_t sch = (wr->src_pin == 1) ? 1u : 0u;
                uint32_t dch = (wr->dst_pin == 1) ? 1u : 0u;
                const float* sb = eng->node_buf[sn];
                for (uint32_t f = 0; f < step; f++) {
                    db[f * 2u + dch] += sb[f * 2u + sch];
                }
            }
        }
        push_render_resampled(&eng->slots[i], db, step, eng->ren_tmp, nd->muted);
    }
}

static void sync_streams_if_needed(RataAudioEngine* eng)
{
    uint32_t cur_seq = (uint32_t)InterlockedCompareExchange((LONG*)&eng->st->seq, 0, 0);
    if (cur_seq == eng->last_seq && InterlockedExchange(&eng->sync_req, 0) == 0) {
        return;
    }

    uint32_t new_buf = clamp_u32(eng->st->cfg.buffer_samples, 32u, RATA_MAX_STEP);
    RataAudioMode new_mode = eng->st->cfg.audio_mode;
    bool global_reopen = (new_buf != eng->cur_buf_samples) || (new_mode != eng->cur_mode);

    RataNode  new_nodes[RATA_MAX_NODES];
    RataWire  new_wires[RATA_MAX_WIRES];
    memcpy(new_nodes, eng->st->nodes, sizeof(new_nodes));
    memcpy(new_wires, eng->st->wires, sizeof(new_wires));

    /* Update node, wire & bus snapshot */
    memcpy(eng->nodes_snap, new_nodes, sizeof(new_nodes));
    memcpy(eng->wires_snap, new_wires, sizeof(new_wires));
    memcpy(eng->buses_snap, eng->st->buses, sizeof(eng->buses_snap));
    eng->cur_buf_samples = new_buf;
    eng->cur_mode        = new_mode;
    eng->last_seq        = cur_seq;

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &new_nodes[i];
        RataStreamSlot* s  = &eng->slots[i];

        bool want_stream = nd->used && (nd->kind != RATA_NODE_BUS);
        if (!want_stream) {
            if (s->active) slot_close(s);
            continue;
        }

        bool same_ep = s->active &&
                       s->kind == nd->kind &&
                       wcscmp(s->dev_id, nd->dev_id) == 0;
        if (!same_ep || global_reopen) {
            slot_open(eng, s, nd, new_buf, new_mode);
        }
    }
}

static DWORD WINAPI audio_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    DWORD task_idx = 0;
    HANDLE avrt = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    eng->mmdev_mod = LoadLibraryW(L"Mmdevapi.dll");
    if (eng->mmdev_mod) {
        eng->pfn_activate_async = (PFN_ActivateAudioInterfaceAsync)(void*)
            GetProcAddress(eng->mmdev_mod, "ActivateAudioInterfaceAsync");
    }

    CoCreateInstance(&r_CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER,
                     &r_IID_IMMDeviceEnumerator, (void**)&eng->enum_dev);

    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_ALL_ACCESS);
    if (!timer) {
        timer = CreateWaitableTimerW(NULL, FALSE, NULL);
    }

    LARGE_INTEGER freq, prev, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);
    double accum_frames = 0.0;

    while (!InterlockedCompareExchange(&eng->stop_req, 0, 0)) {
        sync_streams_if_needed(eng);

        uint32_t step = clamp_u32(eng->cur_buf_samples, 32u, RATA_MAX_STEP);
        QueryPerformanceCounter(&now);
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        prev = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.04) dt = 0.04; /* Clamp stall catchup <= 40ms */
        accum_frames += dt * (double)RATA_ENG_SR;

        while (accum_frames >= (double)step) {
            for (int i = 0; i < RATA_MAX_NODES; i++) {
                if (eng->slots[i].active && eng->slots[i].cap) {
                    drain_node_capture(&eng->slots[i]);
                }
            }
            process_audio_graph_step(eng, step);
            accum_frames -= (double)step;
        }

        if (timer) {
            int64_t wait_us = (int64_t)(((double)step * 1000000.0) / (double)RATA_ENG_SR);
            if (wait_us < 600) wait_us = 600;
            if (wait_us > 15000) wait_us = 15000;
            LARGE_INTEGER due;
            due.QuadPart = -(wait_us * 10LL);
            SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
            HANDLE waits[2] = { timer, eng->wake_ev };
            WaitForMultipleObjects(2, waits, FALSE, 20);
        } else {
            WaitForSingleObject(eng->wake_ev, 1);
        }
    }

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        slot_close(&eng->slots[i]);
    }
    if (timer) CloseHandle(timer);
    if (eng->enum_dev) { IMMDeviceEnumerator_Release(eng->enum_dev); eng->enum_dev = NULL; }
    if (eng->mmdev_mod) { FreeLibrary(eng->mmdev_mod); eng->mmdev_mod = NULL; }
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

RataAudioEngine* rata_audio_start(RataAppState* st)
{
    if (!st) return NULL;
    RataAudioEngine* eng = (RataAudioEngine*)calloc(1, sizeof(*eng));
    if (!eng) return NULL;

    eng->st      = st;
    eng->wake_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    eng->sync_req = 1;
    eng->last_seq = 0;

    eng->thread = CreateThread(NULL, 0, audio_thread_proc, eng, 0, NULL);
    if (!eng->thread) {
        if (eng->wake_ev) CloseHandle(eng->wake_ev);
        free(eng);
        return NULL;
    }
    return eng;
}

void rata_audio_sync(RataAudioEngine* eng)
{
    if (!eng || !eng->st) return;
    InterlockedIncrement((LONG*)&eng->st->seq);
    InterlockedExchange(&eng->sync_req, 1);
    if (eng->wake_ev) SetEvent(eng->wake_ev);
}

void rata_audio_stop(RataAudioEngine* eng)
{
    if (!eng) return;
    InterlockedExchange(&eng->stop_req, 1);
    if (eng->wake_ev) SetEvent(eng->wake_ev);
    if (eng->thread) {
        WaitForSingleObject(eng->thread, 4000);
        CloseHandle(eng->thread);
    }
    if (eng->wake_ev) CloseHandle(eng->wake_ev);
    free(eng);
}
