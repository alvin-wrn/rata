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
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rata_audio.h"
#include "rata_midi.h"
#include "rata_devices.h"
#include "processors/rata_proc.h"
#include "../video/rata_export.h"
#include "../common/rata_asio_ipc.h"
#include "../common/rata_graph.h"
#include "../common/rata_node.h"
#include "../common/rata_fx.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RATA_DEFAULT_SR     48000u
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
    uint32_t            open_buf;
    RataAudioMode       open_mode;
    uint32_t            open_req_sr;   /* Node's requested rate (0 = device default) */
    bool                is_exclusive;

    /* Stereo capture ring buffer (written at hw_sr, read at eng_sr). */
    float*              ring;
    uint32_t            wp;
    uint32_t            rp;
    double              src_frac;
    bool                cap_priming;
    bool                cap_have_last;
    float               cap_last[2];
    uint32_t            cap_fade;
    /* Continuous 4-point Hermite render resampler state (eng_sr -> hw_sr). */
    double              ren_phase;
    float               ren_hist[4][2];
    bool                ren_have_hist;
    uint32_t            app_pid;
} RataStreamSlot;

typedef struct RataMidiInCtx {
    struct RataAudioEngine* eng;
    int                     node_idx;
} RataMidiInCtx;

struct RataAudioEngine {
    RataAppState*   st;
    HANDLE          thread;
    HANDLE          wake_ev;
    volatile LONG   stop_req;
    volatile LONG   sync_req;
    volatile LONG   refs;

    IMMDeviceEnumerator* enum_dev;
    PFN_ActivateAudioInterfaceAsync pfn_activate_async;
    HMODULE         mmdev_mod;

    RataStreamSlot  slots[RATA_MAX_NODES];
    RataProcState   dsp[RATA_MAX_NODES];
    /* Pre-allocated DSP instances staged by UI/init before activation in audio thread */
    RataPitch*      staged_pitch_l[RATA_MAX_NODES];
    RataPitch*      staged_pitch_r[RATA_MAX_NODES];
    RataPitch*      staged_vib_l[RATA_MAX_NODES];
    RataPitch*      staged_vib_r[RATA_MAX_NODES];
    RataAutotune*   staged_at[RATA_MAX_NODES];
    float*          staged_tuner[RATA_MAX_NODES];
    RataPitch*      retire_pitch_l[RATA_MAX_NODES];
    RataPitch*      retire_pitch_r[RATA_MAX_NODES];
    RataPitch*      retire_vib_l[RATA_MAX_NODES];
    RataPitch*      retire_vib_r[RATA_MAX_NODES];
    RataAutotune*   retire_at[RATA_MAX_NODES];
    float*          retire_tuner[RATA_MAX_NODES];
    RataMidiSeq*    staged_midi[RATA_MAX_NODES];
    volatile LONG   staged_midi_dirty[RATA_MAX_NODES];
    RataMidiSeq*    active_midi[RATA_MAX_NODES];
    RataMidiSeq*    retire_midi[RATA_MAX_NODES];
    wchar_t         loaded_midi_path[RATA_MAX_NODES][260];
    /* Table-driven processors: staged / retired instances, and the type and rate of the last
       instance prepared for a slot (the UI thread never reads the live pointer) */
    RataFxDsp*      staged_fx[RATA_MAX_NODES];
    RataFxDsp*      retire_fx[RATA_MAX_NODES];
    volatile LONG   fx_made_type[RATA_MAX_NODES];
    volatile LONG   fx_made_sr[RATA_MAX_NODES];

    volatile LONG   kbd_notes[RATA_MAX_NODES][4];
    volatile LONG   midi_in_notes[RATA_MAX_NODES][4];
    HMIDIIN         midi_in_h[RATA_MAX_NODES];
    char            midi_in_open_name[RATA_MAX_NODES][64];
    RataMidiInCtx   midi_cb_ctx[RATA_MAX_NODES];

    float           node_buf[RATA_MAX_NODES][RATA_MAX_STEP * 2u];
    float           dry_tmp[RATA_MAX_STEP * 2u];
    /* Analyzer tap: the node whose analyzer is on screen copies what reaches it here, the UI
       reads the newest frames (single writer: the audio thread; positions only grow) */
    volatile LONG   tap_node;                         /* -1 none */
    volatile LONG   tap_wpos;                         /* stereo frames written (wraps) */
    float           tap_ring[RATA_AUDIO_TAP_FRAMES * 2u];
    float           ren_tmp[RATA_MAX_STEP * 12u];

    RataAsioBusShm* shm_bus[RATA_MAX_BUSES];
    HANDLE          shm_h[RATA_MAX_BUSES];
    uint32_t        shm_bus_id[RATA_MAX_BUSES];
    float           bus_to_app[RATA_MAX_BUSES][RATA_MAX_STEP * 2u];
    float           bus_from_app[RATA_MAX_BUSES][RATA_MAX_STEP * 2u];

    /* Cached snapshot so mute/wire edits do not restart open streams. */
    uint32_t        last_seq;
    uint32_t        cur_buf_samples;
    RataAudioMode   cur_mode;
    uint32_t        dsp_sr;
    volatile LONG   cur_sr;
    RataNode        nodes_snap[RATA_MAX_NODES];
    RataWire        wires_snap[RATA_MAX_WIRES];
    RataBus         buses_snap[RATA_MAX_BUSES];
    int             order[RATA_MAX_NODES]; /* Graph processing order (rata_graph_topo_order) */
    int             order_n;
    DWORD           last_app_probe;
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

static IAudioClient* open_process_loopback_client(RataAudioEngine* eng, DWORD target_pid, bool exclude_mode)
{
    if (!eng->pfn_activate_async || target_pid == 0) return NULL;

    RataActivateHandler* h = (RataActivateHandler*)calloc(1, sizeof(*h));
    if (!h) return NULL;
    h->iface.lpVtbl = &g_ah_vtbl;
    h->ref_count    = 1;
    h->done_event   = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!h->done_event) { free(h); return NULL; }

    RataAudioActivationParams ap;
    memset(&ap, 0, sizeof(ap));
    ap.ActivationType = RATA_ACTIVATION_PROCESS_LOOPBACK;
    ap.ProcessLoopbackParams.TargetProcessId     = target_pid;
    ap.ProcessLoopbackParams.ProcessLoopbackMode = exclude_mode ? RATA_PROC_LOOPBACK_EXCLUDE : RATA_PROC_LOOPBACK_INCLUDE;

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

static uint32_t clamp_valid_sr(uint32_t sr)
{
    static const uint32_t kValid[6] = { 44100u, 48000u, 88200u, 96000u, 176400u, 192000u };
    for (int i = 0; i < 6; ++i) {
        if (sr == kValid[i]) return sr;
    }
    return RATA_DEFAULT_SR;
}

static bool slot_open(RataAudioEngine* eng, RataStreamSlot* s, const RataNode* nd,
                      uint32_t eng_sr, uint32_t buf_samples, RataAudioMode mode)
{
    slot_close(s);
    if (!eng->enum_dev || !nd->used) return false;
    if (nd->kind == RATA_NODE_BUS) return false;

    bool is_app_loop = (nd->kind == RATA_NODE_APP);
    bool is_sys_loop = (nd->kind == RATA_NODE_LOOPBACK &&
                        (nd->dev_id[0] == L'\0' || wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0));
    bool is_capture  = (nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_LOOPBACK || is_app_loop);
    DWORD flags      = (nd->kind == RATA_NODE_LOOPBACK || is_app_loop) ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0u;

    IMMDevice* dev = NULL;
    IAudioClient* client = NULL;
    WAVEFORMATEX* mix = NULL;
    WAVEFORMATEXTENSIBLE proc_wf;
    const WAVEFORMATEX* use_wf = NULL;
    uint32_t resolved_pid = 0;

    if (is_app_loop) {
        const wchar_t* exe = (wcsncmp(nd->dev_id, L"APP:", 4) == 0) ? (nd->dev_id + 4) : nd->dev_id;
        resolved_pid = rata_devices_find_root_pid(exe);
        if (resolved_pid == 0) {
            return false; /* Target app is currently not running */
        }
        client = open_process_loopback_client(eng, (DWORD)resolved_pid, false);
        if (!client) return false;
        fill_float_stereo_wf(&proc_wf, nd->sample_rate ? nd->sample_rate : eng_sr);
        use_wf = &proc_wf.Format;
    } else if (is_sys_loop) {
        client = open_process_loopback_client(eng, GetCurrentProcessId(), true);
        if (client) {
            fill_float_stereo_wf(&proc_wf, nd->sample_rate ? nd->sample_rate : eng_sr);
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

    /* Requested node rate on a device endpoint. Exclusive: the mix format at that rate
       (falls back below if the device refuses). Shared: float stereo at that rate, converted
       by Windows (AUTOCONVERTPCM). */
    WAVEFORMATEXTENSIBLE ex_req_wf, sh_req_wf;
    const WAVEFORMATEX* ex_wf = use_wf;
    const WAVEFORMATEX* sh_wf = use_wf;
    if (mix && nd->sample_rate >= 8000u && nd->sample_rate != mix->nSamplesPerSec) {
        size_t mlen = sizeof(WAVEFORMATEX) + mix->cbSize;
        if (mlen > sizeof(ex_req_wf)) mlen = sizeof(ex_req_wf);
        memset(&ex_req_wf, 0, sizeof(ex_req_wf));
        memcpy(&ex_req_wf, mix, mlen);
        ex_req_wf.Format.nSamplesPerSec  = nd->sample_rate;
        ex_req_wf.Format.nAvgBytesPerSec = nd->sample_rate * ex_req_wf.Format.nBlockAlign;
        ex_wf = &ex_req_wf.Format;
        fill_float_stereo_wf(&sh_req_wf, nd->sample_rate);
        sh_wf = &sh_req_wf.Format;
        flags |= AUDIOCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDIOCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    }

    uint32_t sr = ex_wf->nSamplesPerSec ? ex_wf->nSamplesPerSec : eng_sr;
    /* Shared-mode WASAPI needs >= 60ms kernel ring capacity so 10ms audio-engine bursts never drop packets;
     * real latency is governed by our ring read offset / render target padding, not bframes. */
    REFERENCE_TIME dur = (REFERENCE_TIME)((10000000ULL * clamp_u32(buf_samples * 4u, 256u, 4096u)) / sr);
    if (dur < 600000LL) dur = 600000LL; /* >= 60ms shared ring capacity */

    AUDCLNT_SHAREMODE share = AUDCLNT_SHAREMODE_SHARED;
    HRESULT hr = E_FAIL;

    /* Try Exclusive mode when requested on direct Input/Output nodes with a hardware IMMDevice. */
    if (mode == RATA_MODE_EXCLUSIVE && dev && nd->kind != RATA_NODE_LOOPBACK) {
        REFERENCE_TIME def_per = 0, min_per = 0;
        IAudioClient_GetDevicePeriod(client, &def_per, &min_per);
        REFERENCE_TIME ex_dur = (REFERENCE_TIME)((10000000ULL * buf_samples) / sr);
        if (ex_dur < min_per) ex_dur = min_per;
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, ex_dur, ex_dur, ex_wf, NULL);
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
            UINT32 aligned = 0;
            if (SUCCEEDED(IAudioClient_GetBufferSize(client, &aligned)) && aligned > 0) {
                REFERENCE_TIME aligned_hns = (REFERENCE_TIME)((10000000ULL * aligned + sr - 1u) / sr);
                IAudioClient_Release(client);
                client = NULL;
                if (SUCCEEDED(IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&client)) && client) {
                    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0,
                                                 aligned_hns, aligned_hns, ex_wf, NULL);
                }
            }
        }
        if (SUCCEEDED(hr)) {
            share  = AUDCLNT_SHAREMODE_EXCLUSIVE;
            use_wf = ex_wf;
        } else {
            /* Re-activate clean IAudioClient for Shared fallback */
            if (client) { IAudioClient_Release(client); client = NULL; }
            if (SUCCEEDED(IMMDevice_Activate(dev, &r_IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&client)) && client) {
                hr = E_FAIL;
            }
        }
    }

    if (share == AUDCLNT_SHAREMODE_SHARED && client) {
        use_wf = sh_wf;
        sr     = use_wf->nSamplesPerSec ? use_wf->nSamplesPerSec : eng_sr;
        dur    = (REFERENCE_TIME)((10000000ULL * clamp_u32(buf_samples * 4u, 256u, 4096u)) / sr);
        if (dur < 600000LL) dur = 600000LL;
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

    bool is_excl = (share == AUDCLNT_SHAREMODE_EXCLUSIVE);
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
            /* Pre-fill silence equal to target_pad so the 10ms Windows mixer tick never starves on start. */
            uint32_t pre = is_excl ? buf_samples : ((sr * 20u) / 1000u);
            if (!is_excl && buf_samples * 2u > pre) pre = buf_samples * 2u;
            if (pre > bframes / 2u) pre = bframes / 2u;
            if (pre == 0u) pre = bframes / 4u;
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

    s->active        = true;
    s->started       = true;
    s->kind          = nd->kind;
    s->app_pid       = resolved_pid;
    wcsncpy(s->dev_id, nd->dev_id, 255);
    s->dev_id[255]   = L'\0';
    s->client        = client;
    s->buf_frames    = bframes;
    s->hw_sr         = sr;
    s->hw_ch         = use_wf->nChannels ? use_wf->nChannels : 2u;
    s->hw_bits       = use_wf->wBitsPerSample ? use_wf->wBitsPerSample : 32u;
    s->hw_float      = fmt_is_float(use_wf);
    s->open_buf      = buf_samples;
    s->open_mode     = mode;
    s->open_req_sr   = nd->sample_rate;
    s->is_exclusive  = is_excl;
    s->cap_priming   = is_capture;
    s->cap_have_last = false;
    s->cap_last[0]   = 0.0f;
    s->cap_last[1]   = 0.0f;
    s->cap_fade      = 0u;
    s->ren_phase     = -1.0;
    s->ren_have_hist = false;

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

static inline float hermite4(float ym1, float y0, float y1, float y2, float t)
{
    float c0 = y0;
    float c1 = 0.5f * (y1 - ym1);
    float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

static inline void ren_fetch_sample(const float hist[4][2], const float* in_lr, int idx, float* out_l, float* out_r)
{
    if (idx < 0) {
        int hi = 4 + idx;
        if (hi < 0) hi = 0;
        if (hi > 3) hi = 3;
        *out_l = hist[hi][0];
        *out_r = hist[hi][1];
    } else {
        uint32_t ui = (uint32_t)idx * 2u;
        *out_l = in_lr[ui];
        *out_r = in_lr[ui + 1u];
    }
}

static double calc_drift_scale(double avail_err, double target)
{
    double deadband = target * 0.45;
    if (deadband < 192.0) deadband = 192.0;
    if (avail_err > deadband) {
        double d = (avail_err - deadband) / (target * 4.0 + 1.0);
        if (d > 0.0025) d = 0.0025;
        return 1.0 + d;
    }
    if (avail_err < -deadband) {
        double d = (-avail_err - deadband) / (target * 4.0 + 1.0);
        if (d > 0.0025) d = 0.0025;
        return 1.0 - d;
    }
    return 1.0;
}

static void pull_capture_resampled(RataStreamSlot* s, float* out_lr, uint32_t frames, uint32_t eng_sr, bool muted)
{
    if (muted || !s->active || !s->ring) {
        memset(out_lr, 0, frames * 2u * sizeof(float));
        if (s->active && s->ring) {
            s->rp            = s->wp;
            s->src_frac      = 0.0;
            s->cap_priming   = true;
            s->cap_have_last = false;
            s->cap_last[0]   = 0.0f;
            s->cap_last[1]   = 0.0f;
            s->cap_fade      = 0u;
        }
        return;
    }

    uint32_t target_lat = s->open_buf * 2u;
    if (frames * 2u > target_lat) target_lat = frames * 2u;
    if (!s->is_exclusive) {
        /* Shared WASAPI / Process Loopback arrives in 10ms (~441-480f) bursts with up to ~4ms OS jitter.
         * Keep an ~22ms capture jitter cushion so consecutive jitter spikes never starve the read pointer. */
        uint32_t shared_cush = (s->hw_sr * 22u) / 1000u;
        if (shared_cush > target_lat) target_lat = shared_cush;
    }
    if (target_lat < 64u) target_lat = 64u;
    if (target_lat > 3072u) target_lat = 3072u;

    uint32_t max_lat = target_lat + (s->hw_sr * 45u) / 1000u;
    if (max_lat > RATA_RING_FRAMES / 2u - 512u) max_lat = RATA_RING_FRAMES / 2u - 512u;

    int32_t avail = (int32_t)(s->wp - s->rp);

    if (s->cap_priming) {
        if (avail < (int32_t)target_lat) {
            for (uint32_t i = 0; i < frames; i++) {
                s->cap_last[0] *= 0.88f;
                s->cap_last[1] *= 0.88f;
                out_lr[i * 2u]      = s->cap_last[0];
                out_lr[i * 2u + 1u] = s->cap_last[1];
            }
            return;
        }
        s->cap_priming = false;
        s->src_frac    = 0.0;
        s->cap_fade    = 0u;
    }

    if (avail > (int32_t)max_lat) {
        s->rp          = s->wp - target_lat;
        s->src_frac    = 0.0;
        s->cap_fade    = 0u;
        avail          = (int32_t)(s->wp - s->rp);
    }

    double base_ratio = (double)s->hw_sr / (double)eng_sr;
    double scale      = s->is_exclusive ? 1.0 : calc_drift_scale((double)avail - (double)target_lat, (double)target_lat);
    double ratio      = base_ratio * scale;

    /* Fast path: 1:1 bit-exact copy when sample rate matches and clock drift is inside healthy deadband. */
    if (s->hw_sr == eng_sr && scale == 1.0 && s->src_frac == 0.0 && avail >= (int32_t)frames && s->cap_fade >= 48u) {
        for (uint32_t i = 0; i < frames; i++) {
            uint32_t i0 = (s->rp & RATA_RING_MASK) * 2u;
            float l = s->ring[i0];
            float r = s->ring[i0 + 1u];
            out_lr[i * 2u]      = l;
            out_lr[i * 2u + 1u] = r;
            s->rp++;
        }
        s->cap_last[0]   = out_lr[(frames - 1u) * 2u];
        s->cap_last[1]   = out_lr[(frames - 1u) * 2u + 1u];
        s->cap_have_last = true;
        return;
    }

    for (uint32_t i = 0; i < frames; i++) {
        avail = (int32_t)(s->wp - s->rp);
        if (avail <= 2) {
            s->cap_last[0] *= 0.88f;
            s->cap_last[1] *= 0.88f;
            out_lr[i * 2u]      = s->cap_last[0];
            out_lr[i * 2u + 1u] = s->cap_last[1];
            s->cap_priming      = true;
            s->cap_fade         = 0u;
            continue;
        }

        uint32_t im1 = ((s->rp - 1u) & RATA_RING_MASK) * 2u;
        uint32_t i0  = (s->rp & RATA_RING_MASK) * 2u;
        uint32_t i1  = ((s->rp + 1u) & RATA_RING_MASK) * 2u;
        uint32_t i2  = ((s->rp + 2u) & RATA_RING_MASK) * 2u;
        float t = (float)s->src_frac;

        float lm1 = s->cap_have_last ? s->ring[im1]      : s->ring[i0];
        float rm1 = s->cap_have_last ? s->ring[im1 + 1u] : s->ring[i0 + 1u];
        float l = hermite4(lm1, s->ring[i0],      s->ring[i1],      s->ring[i2],      t);
        float r = hermite4(rm1, s->ring[i0 + 1u], s->ring[i1 + 1u], s->ring[i2 + 1u], t);

        if (s->cap_fade < 48u) {
            float fg = (float)(s->cap_fade + 1u) / 48.0f;
            l = s->cap_last[0] + fg * (l - s->cap_last[0]);
            r = s->cap_last[1] + fg * (r - s->cap_last[1]);
            s->cap_fade++;
        }

        out_lr[i * 2u]      = l;
        out_lr[i * 2u + 1u] = r;
        s->cap_last[0]      = l;
        s->cap_last[1]      = r;
        s->cap_have_last    = true;

        s->src_frac += ratio;
        while (s->src_frac >= 1.0) {
            s->src_frac -= 1.0;
            s->rp++;
        }
    }
}

static void push_render_resampled(RataStreamSlot* s, const float* in_lr, uint32_t frames,
                                  uint32_t eng_sr, float* scratch, bool muted)
{
    if (!s->active || !s->client || !s->ren || s->buf_frames == 0 || frames == 0u) return;

    UINT32 pad = 0;
    if (FAILED(IAudioClient_GetCurrentPadding(s->client, &pad))) return;
    if (pad >= s->buf_frames) return;
    UINT32 space = s->buf_frames - pad;

    uint32_t target_pad = s->is_exclusive ? s->open_buf : ((s->hw_sr * 20u) / 1000u);
    if (!s->is_exclusive && s->open_buf * 2u > target_pad) target_pad = s->open_buf * 2u;
    if (target_pad > s->buf_frames / 2u) target_pad = s->buf_frames / 2u;
    if (target_pad < 32u) target_pad = 32u;

    double scale = s->is_exclusive ? 1.0 : calc_drift_scale((double)pad - (double)target_pad, (double)target_pad);

    uint32_t max_out = space;
    if (max_out > RATA_MAX_STEP * 5u) max_out = RATA_MAX_STEP * 5u;

    uint32_t out_frames = 0u;
    if (s->hw_sr == eng_sr && scale == 1.0 && (!s->ren_have_hist || fabs(s->ren_phase + 1.0) < 1e-6)) {
        out_frames = (frames <= max_out) ? frames : max_out;
        if (!muted) {
            for (uint32_t i = 0; i < out_frames; i++) {
                scratch[i * 2u]      = clamp_f32(in_lr[i * 2u],      -1.0f, 1.0f);
                scratch[i * 2u + 1u] = clamp_f32(in_lr[i * 2u + 1u], -1.0f, 1.0f);
            }
        }
        s->ren_phase = -1.0;
    } else {
        if (!s->ren_have_hist) {
            float l0 = muted ? 0.0f : in_lr[0];
            float r0 = muted ? 0.0f : in_lr[1];
            for (int k = 0; k < 4; k++) {
                s->ren_hist[k][0] = l0;
                s->ren_hist[k][1] = r0;
            }
            s->ren_phase     = -1.0;
            s->ren_have_hist = true;
        }

        double step_in = ((double)eng_sr / (double)s->hw_sr) * scale;
        double phase   = s->ren_phase;
        double end_pos = (double)frames - 2.0;

        while (phase < end_pos && out_frames < max_out) {
            int p0 = (int)floor(phase);
            float t = (float)(phase - (double)p0);
            if (!muted) {
                float lm1, rm1, l0, r0, l1, r1, l2, r2;
                ren_fetch_sample(s->ren_hist, in_lr, p0 - 1, &lm1, &rm1);
                ren_fetch_sample(s->ren_hist, in_lr, p0,     &l0,  &r0);
                ren_fetch_sample(s->ren_hist, in_lr, p0 + 1, &l1,  &r1);
                ren_fetch_sample(s->ren_hist, in_lr, p0 + 2, &l2,  &r2);
                scratch[out_frames * 2u]      = clamp_f32(hermite4(lm1, l0, l1, l2, t), -1.0f, 1.0f);
                scratch[out_frames * 2u + 1u] = clamp_f32(hermite4(rm1, r0, r1, r2, t), -1.0f, 1.0f);
            }
            out_frames++;
            phase += step_in;
        }
        s->ren_phase = phase - (double)frames;
        if (s->ren_phase < -2.0) s->ren_phase = -2.0;
    }

    for (int k = 0; k < 4; k++) {
        int src_idx = (int)frames - 4 + k;
        if (muted) {
            s->ren_hist[k][0] = 0.0f;
            s->ren_hist[k][1] = 0.0f;
        } else {
            ren_fetch_sample(s->ren_hist, in_lr, src_idx, &s->ren_hist[k][0], &s->ren_hist[k][1]);
        }
    }
    s->ren_have_hist = true;

    if (out_frames == 0u) return;

    BYTE* dst = NULL;
    if (FAILED(IAudioRenderClient_GetBuffer(s->ren, out_frames, &dst)) || !dst) return;

    if (muted) {
        IAudioRenderClient_ReleaseBuffer(s->ren, out_frames, AUDCLNT_BUFFERFLAGS_SILENT);
        return;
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

static int find_bus_slot_by_id(const RataAudioEngine* eng, uint32_t bus_id)
{
    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        if (eng->buses_snap[b].used && eng->buses_snap[b].id == bus_id) {
            return b;
        }
    }
    return -1;
}

static bool node_carries_audio(RataNodeKind k)
{
    return k != RATA_NODE_SCREEN && k != RATA_NODE_LAYOUT && k != RATA_NODE_VIDEO_PROC &&
           k != RATA_NODE_VIDEO_ENC && !rata_node_is_export(k);
}

/* Sums every unmuted audio wire into dst's buffer. Pin 1 is the right channel on both ends;
   a mono destination (mono Bus) folds both channels into the left one. */
static void sum_incoming_audio_wires(RataAudioEngine* eng, int dst_idx, float* db, bool mono_dst, uint32_t step)
{
    for (int w = 0; w < RATA_MAX_WIRES; w++) {
        const RataWire* wr = &eng->wires_snap[w];
        if (!wr->used || wr->muted || wr->dst_node != dst_idx) continue;
        int sn = wr->src_node;
        if (sn < 0 || sn >= RATA_MAX_NODES || !eng->nodes_snap[sn].used) continue;
        if (eng->nodes_snap[sn].muted || !node_carries_audio(eng->nodes_snap[sn].kind)) continue;

        uint32_t sch = (wr->src_pin == 1) ? 1u : 0u;
        uint32_t dch = (!mono_dst && wr->dst_pin == 1) ? 1u : 0u;
        const float* sb = eng->node_buf[sn];
        for (uint32_t f = 0; f < step; f++) {
            db[f * 2u + dch] += sb[f * 2u + sch];
        }
    }
}

static void process_audio_proc_node(RataAudioEngine* eng, int i, uint32_t step, uint32_t eng_sr)
{
    const RataNode* nd = &eng->nodes_snap[i];
    RataProcCtx ctx;
    ctx.sr      = eng_sr;
    ctx.dry_tmp = eng->dry_tmp;
    for (int w = 0; w < 4; ++w) {
        ctx.ext_notes[w] = 0u;
        if (nd->proc_type == RATA_APROC_AUTOTUNE) {
            if (nd->at_mode == RATA_AT_MIDI_IN) {
                ctx.ext_notes[w] = (uint32_t)InterlockedCompareExchange(&eng->midi_in_notes[i][w], 0, 0);
            } else if (nd->at_mode == RATA_AT_KEYBOARD) {
                ctx.ext_notes[w] = (uint32_t)InterlockedCompareExchange(&eng->kbd_notes[i][w], 0, 0);
            }
        }
    }
    rata_proc_process(&eng->dsp[i], nd, eng->node_buf[i], step, &ctx);
    if (InterlockedCompareExchange(&eng->tap_node, 0, 0) == (LONG)i) {
        uint32_t w = (uint32_t)InterlockedCompareExchange(&eng->tap_wpos, 0, 0);
        const float* src = eng->node_buf[i];
        for (uint32_t f = 0; f < step; ++f) {
            uint32_t k = ((w + f) & (RATA_AUDIO_TAP_FRAMES - 1u)) * 2u;
            eng->tap_ring[k]      = src[f * 2u];
            eng->tap_ring[k + 1u] = src[f * 2u + 1u];
        }
        InterlockedExchangeAdd(&eng->tap_wpos, (LONG)step);
    }
}

/* One engine block:
   1. sources (WASAPI capture, Bus returns from ASIO apps) fill their buffers;
   2. every other node runs in graph order: sum its input wires, then process
      (Audio Processor), hand the block to the export (Audio Encoder) or play it (Output);
   3. wires into Bus nodes are sent to the ASIO apps. */
static void process_audio_graph_step(RataAudioEngine* eng, uint32_t step)
{
    uint32_t eng_sr = eng->dsp_sr ? eng->dsp_sr : RATA_DEFAULT_SR;
    DWORD now_tick = GetTickCount();

    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        memset(eng->bus_to_app[b], 0, step * 2u * sizeof(float));
        RataAsioBusShm* sh = eng->shm_bus[b];
        if (sh && eng->buses_snap[b].used &&
            InterlockedCompareExchange(&sh->app_active, 0, 0) > 0 &&
            (uint32_t)(now_tick - (uint32_t)InterlockedCompareExchange(&sh->app_hb_tick, 0, 0)) < 500u) {
            rata_shm_read_ring(&sh->fr_wp, &sh->fr_rp, sh->fr_ring, eng->bus_from_app[b], step);
        } else {
            memset(eng->bus_from_app[b], 0, step * 2u * sizeof(float));
        }
    }

    for (int k = 0; k < eng->order_n; k++) {
        int i = eng->order[k];
        const RataNode* nd = &eng->nodes_snap[i];
        float* buf = eng->node_buf[i];
        memset(buf, 0, step * 2u * sizeof(float));

        switch (nd->kind) {
        case RATA_NODE_INPUT:
        case RATA_NODE_LOOPBACK:
        case RATA_NODE_APP:
            pull_capture_resampled(&eng->slots[i], buf, step, eng_sr, nd->muted);
            break;

        case RATA_NODE_BUS: {
            int b = find_bus_slot_by_id(eng, nd->bus_id);
            if (b >= 0 && !nd->muted) {
                memcpy(buf, eng->bus_from_app[b], step * 2u * sizeof(float));
                if (eng->buses_snap[b].routing == RATA_ROUTING_MONO) {
                    for (uint32_t f = 0; f < step; f++) buf[f * 2u + 1u] = buf[f * 2u];
                }
            }
            break;
        }

        case RATA_NODE_AUDIO_PROC:
            if (nd->muted) break;
            sum_incoming_audio_wires(eng, i, buf, false, step);
            process_audio_proc_node(eng, i, step, eng_sr); /* a bypassed node passes its input through */
            break;

        case RATA_NODE_AUDIO_ENC:
            if (!nd->muted) sum_incoming_audio_wires(eng, i, buf, false, step);
            rata_export_push_audio(i, buf, step, eng_sr, nd->muted);
            break;

        case RATA_NODE_OUTPUT:
            if (!nd->muted) sum_incoming_audio_wires(eng, i, buf, false, step);
            push_render_resampled(&eng->slots[i], buf, step, eng_sr, eng->ren_tmp, nd->muted);
            break;

        default:
            break;
        }
    }

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &eng->nodes_snap[i];
        if (!nd->used || nd->kind != RATA_NODE_BUS || nd->muted) continue;
        int b = find_bus_slot_by_id(eng, nd->bus_id);
        if (b < 0) continue;
        bool mono = (eng->buses_snap[b].routing == RATA_ROUTING_MONO);
        float* tb = eng->bus_to_app[b];
        sum_incoming_audio_wires(eng, i, tb, mono, step);
        if (mono) {
            for (uint32_t f = 0; f < step; f++) tb[f * 2u + 1u] = tb[f * 2u];
        }
    }
    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        RataAsioBusShm* sh = eng->shm_bus[b];
        if (sh && eng->buses_snap[b].used) {
            InterlockedExchange(&sh->rata_hb_tick, (LONG)now_tick);
            rata_shm_write_ring(&sh->to_wp, &sh->to_rp, sh->to_ring, eng->bus_to_app[b], step);
        }
    }
    rata_export_audio_step_end(step, eng_sr);
}

/* Heavy instances an Audio Processor node needs, from its type (created even while bypassed
   so switching the processor on never allocates in the audio thread). */
static void node_proc_needs(const RataNode* nd, bool* at, bool* vib, bool* pitch, bool* tuner)
{
    bool p = nd && nd->used && nd->kind == RATA_NODE_AUDIO_PROC;
    *at    = p && nd->proc_type == RATA_APROC_AUTOTUNE;
    *vib   = p && nd->proc_type == RATA_APROC_VIBRATO;
    *pitch = p && nd->proc_type == RATA_APROC_PITCH;
    *tuner = p && nd->proc_type == RATA_APROC_TUNER;
}

static void CALLBACK midi_in_cb(HMIDIIN hmi, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    (void)hmi; (void)p2;
    if (msg != MIM_DATA) return;
    RataMidiInCtx* ctx = (RataMidiInCtx*)(void*)inst;
    if (!ctx || !ctx->eng || ctx->node_idx < 0 || ctx->node_idx >= RATA_MAX_NODES) return;

    RataAudioEngine* eng = ctx->eng;
    int i = ctx->node_idx;
    uint8_t st = (uint8_t)(p1 & 0xFFu);
    uint8_t d1 = (uint8_t)((p1 >> 8) & 0xFFu);
    uint8_t d2 = (uint8_t)((p1 >> 16) & 0xFFu);
    uint8_t hi = st & 0xF0u;

    if (hi == 0x90u && d2 > 0u) {
        uint8_t n = d1 & 0x7Fu;
        InterlockedOr(&eng->midi_in_notes[i][n >> 5], (LONG)(1u << (n & 31u)));
    } else if (hi == 0x80u || (hi == 0x90u && d2 == 0u)) {
        uint8_t n = d1 & 0x7Fu;
        InterlockedAnd(&eng->midi_in_notes[i][n >> 5], ~(LONG)(1u << (n & 31u)));
    } else if (hi == 0xB0u && (d1 == 120u || d1 == 123u)) {
        for (int w = 0; w < 4; ++w) InterlockedExchange(&eng->midi_in_notes[i][w], 0);
    }
}

static void close_node_midi_in(RataAudioEngine* eng, int i)
{
    if (!eng || i < 0 || i >= RATA_MAX_NODES) return;
    if (eng->midi_in_h[i]) {
        HMIDIIN h = eng->midi_in_h[i];
        eng->midi_in_h[i] = NULL;
        midiInStop(h);
        midiInReset(h);
        midiInClose(h);
    }
    eng->midi_in_open_name[i][0] = '\0';
    for (int w = 0; w < 4; ++w) InterlockedExchange(&eng->midi_in_notes[i][w], 0);
}

static void sync_node_midi_in(RataAudioEngine* eng, int i, const RataNode* nd)
{
    bool want = nd && nd->used && nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_AUTOTUNE &&
                nd->at_on && (nd->at_mode == RATA_AT_MIDI_IN);
    if (!want) {
        if (eng->midi_in_h[i]) close_node_midi_in(eng, i);
        return;
    }

    RataMidiInputInfo list[RATA_MAX_MIDI_IN];
    int n_devs = rata_midi_enum_inputs(list, RATA_MAX_MIDI_IN);
    if (n_devs <= 0) {
        if (eng->midi_in_h[i]) close_node_midi_in(eng, i);
        return;
    }

    int target_idx = 0;
    if (nd->at_midi_in_name[0]) {
        bool found = false;
        for (int k = 0; k < n_devs; ++k) {
            if (_stricmp(list[k].name, nd->at_midi_in_name) == 0) {
                target_idx = k;
                found = true;
                break;
            }
        }
        if (!found) {
            if (eng->midi_in_h[i]) close_node_midi_in(eng, i);
            return;
        }
    }

    if (eng->midi_in_h[i] && strcmp(eng->midi_in_open_name[i], list[target_idx].name) == 0) {
        return;
    }

    close_node_midi_in(eng, i);
    eng->midi_cb_ctx[i].eng      = eng;
    eng->midi_cb_ctx[i].node_idx = i;
    HMIDIIN h = NULL;
    if (midiInOpen(&h, (UINT)list[target_idx].id, (DWORD_PTR)midi_in_cb,
                   (DWORD_PTR)&eng->midi_cb_ctx[i], CALLBACK_FUNCTION) == MMSYSERR_NOERROR && h) {
        eng->midi_in_h[i] = h;
        snprintf(eng->midi_in_open_name[i], sizeof(eng->midi_in_open_name[i]), "%s", list[target_idx].name);
        midiInStart(h);
    }
}

static void adopt_staged_dsp(RataAudioEngine* eng, int i)
{
    RataProcState* d = &eng->dsp[i];

    RataAutotune* sat = (RataAutotune*)InterlockedExchangePointer((PVOID*)&eng->staged_at[i], NULL);
    if (sat) {
        if (!d->autotune) {
            d->autotune = sat;
            if (eng->active_midi[i]) {
                rata_autotune_set_midi_seq(d->autotune, eng->active_midi[i]);
            }
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_at[i], sat, NULL) != NULL) {
            rata_autotune_destroy(sat);
        }
    }

    if (InterlockedExchange(&eng->staged_midi_dirty[i], 0) != 0) {
        RataMidiSeq* nms = (RataMidiSeq*)InterlockedExchangePointer((PVOID*)&eng->staged_midi[i], NULL);
        RataMidiSeq* old = eng->active_midi[i];
        eng->active_midi[i] = nms;
        if (d->autotune) {
            rata_autotune_set_midi_seq(d->autotune, eng->active_midi[i]);
        }
        if (old) {
            if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_midi[i], old, NULL) != NULL) {
                rata_midi_free_seq(old);
            }
        }
    }

    RataPitch* spl = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->staged_pitch_l[i], NULL);
    if (spl) {
        if (!d->pitch_l) {
            d->pitch_l = spl;
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_l[i], spl, NULL) != NULL) {
            rata_pitch_destroy(spl);
        }
    }

    RataPitch* spr = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->staged_pitch_r[i], NULL);
    if (spr) {
        if (!d->pitch_r) {
            d->pitch_r = spr;
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_r[i], spr, NULL) != NULL) {
            rata_pitch_destroy(spr);
        }
    }

    RataPitch* svl = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->staged_vib_l[i], NULL);
    if (svl) {
        if (!d->vib_pitch_l) {
            d->vib_pitch_l = svl;
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_l[i], svl, NULL) != NULL) {
            rata_pitch_destroy(svl);
        }
    }

    RataPitch* svr = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->staged_vib_r[i], NULL);
    if (svr) {
        if (!d->vib_pitch_r) {
            d->vib_pitch_r = svr;
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_r[i], svr, NULL) != NULL) {
            rata_pitch_destroy(svr);
        }
    }

    RataFxDsp* sfx = (RataFxDsp*)InterlockedExchangePointer((PVOID*)&eng->staged_fx[i], NULL);
    if (sfx) {
        RataFxDsp* old = d->fx;
        d->fx = sfx;
        if (old && InterlockedCompareExchangePointer((PVOID*)&eng->retire_fx[i], old, NULL) != NULL) {
            rata_fx_dsp_destroy(old);
        }
    }

    float* str = (float*)InterlockedExchangePointer((PVOID*)&eng->staged_tuner[i], NULL);
    if (str) {
        if (!d->tuner_ring) {
            d->tuner_ring = str;
            d->tuner_rpos = 0;
            d->tuner_hop  = 0;
            d->last_midi  = -1;
            InterlockedExchange(&d->tuner_midi, -1);
        } else if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_tuner[i], str, NULL) != NULL) {
            free(str);
        }
    }
}

static void retire_node_fx(RataAudioEngine* eng, int i)
{
    RataProcState* d = &eng->dsp[i];
    if (d->fx) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_fx[i], d->fx, NULL) != NULL) {
            rata_fx_dsp_destroy(d->fx);
        }
        d->fx = NULL;
    }
    InterlockedExchange(&eng->fx_made_type[i], -1);
}

static void retire_node_dsp(RataAudioEngine* eng, int i)
{
    RataProcState* d = &eng->dsp[i];
    retire_node_fx(eng, i);
    if (d->tuner_ring) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_tuner[i], d->tuner_ring, NULL) != NULL) {
            free(d->tuner_ring);
        }
        d->tuner_ring = NULL;
    }
    if (d->pitch_l) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_l[i], d->pitch_l, NULL) != NULL) {
            rata_pitch_destroy(d->pitch_l);
        }
        d->pitch_l = NULL;
    }
    if (d->pitch_r) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_r[i], d->pitch_r, NULL) != NULL) {
            rata_pitch_destroy(d->pitch_r);
        }
        d->pitch_r = NULL;
    }
    if (d->vib_pitch_l) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_l[i], d->vib_pitch_l, NULL) != NULL) {
            rata_pitch_destroy(d->vib_pitch_l);
        }
        d->vib_pitch_l = NULL;
    }
    if (d->vib_pitch_r) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_r[i], d->vib_pitch_r, NULL) != NULL) {
            rata_pitch_destroy(d->vib_pitch_r);
        }
        d->vib_pitch_r = NULL;
    }
    if (d->autotune) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_at[i], d->autotune, NULL) != NULL) {
            rata_autotune_destroy(d->autotune);
        }
        d->autotune = NULL;
    }
    if (eng->active_midi[i]) {
        if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_midi[i], eng->active_midi[i], NULL) != NULL) {
            rata_midi_free_seq(eng->active_midi[i]);
        }
        eng->active_midi[i] = NULL;
    }
    eng->loaded_midi_path[i][0] = L'\0';
    memset(d, 0, sizeof(*d));
    d->at_status_midi = -1;
}

static void drain_retired_dsp(RataAudioEngine* eng)
{
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        float* tr = (float*)InterlockedExchangePointer((PVOID*)&eng->retire_tuner[i], NULL);
        if (tr) free(tr);
        RataPitch* pl = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->retire_pitch_l[i], NULL);
        if (pl) rata_pitch_destroy(pl);
        RataPitch* pr = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->retire_pitch_r[i], NULL);
        if (pr) rata_pitch_destroy(pr);
        RataPitch* vl = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->retire_vib_l[i], NULL);
        if (vl) rata_pitch_destroy(vl);
        RataPitch* vr = (RataPitch*)InterlockedExchangePointer((PVOID*)&eng->retire_vib_r[i], NULL);
        if (vr) rata_pitch_destroy(vr);
        RataAutotune* at = (RataAutotune*)InterlockedExchangePointer((PVOID*)&eng->retire_at[i], NULL);
        if (at) rata_autotune_destroy(at);
        RataMidiSeq* ms = (RataMidiSeq*)InterlockedExchangePointer((PVOID*)&eng->retire_midi[i], NULL);
        if (ms) rata_midi_free_seq(ms);
        RataFxDsp* fx = (RataFxDsp*)InterlockedExchangePointer((PVOID*)&eng->retire_fx[i], NULL);
        if (fx) rata_fx_dsp_destroy(fx);
    }
}

static void audio_engine_free_resources(RataAudioEngine* eng)
{
    if (!eng) return;
    drain_retired_dsp(eng);
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        close_node_midi_in(eng, i);
        if (eng->staged_tuner[i])   { free(eng->staged_tuner[i]);                     eng->staged_tuner[i]   = NULL; }
        if (eng->staged_pitch_l[i]) { rata_pitch_destroy(eng->staged_pitch_l[i]);     eng->staged_pitch_l[i] = NULL; }
        if (eng->staged_pitch_r[i]) { rata_pitch_destroy(eng->staged_pitch_r[i]);     eng->staged_pitch_r[i] = NULL; }
        if (eng->staged_vib_l[i])   { rata_pitch_destroy(eng->staged_vib_l[i]);       eng->staged_vib_l[i]   = NULL; }
        if (eng->staged_vib_r[i])   { rata_pitch_destroy(eng->staged_vib_r[i]);       eng->staged_vib_r[i]   = NULL; }
        if (eng->staged_at[i])      { rata_autotune_destroy(eng->staged_at[i]);       eng->staged_at[i]      = NULL; }
        if (eng->staged_midi[i])    { rata_midi_free_seq(eng->staged_midi[i]);        eng->staged_midi[i]    = NULL; }
        if (eng->staged_fx[i])      { rata_fx_dsp_destroy(eng->staged_fx[i]);         eng->staged_fx[i]      = NULL; }
        if (eng->dsp[i].fx)         { rata_fx_dsp_destroy(eng->dsp[i].fx);            eng->dsp[i].fx         = NULL; }
        if (eng->active_midi[i])    { rata_midi_free_seq(eng->active_midi[i]);        eng->active_midi[i]    = NULL; }

        if (eng->dsp[i].tuner_ring) { free(eng->dsp[i].tuner_ring);                   eng->dsp[i].tuner_ring = NULL; }
        if (eng->dsp[i].pitch_l)    { rata_pitch_destroy(eng->dsp[i].pitch_l);        eng->dsp[i].pitch_l    = NULL; }
        if (eng->dsp[i].pitch_r)    { rata_pitch_destroy(eng->dsp[i].pitch_r);        eng->dsp[i].pitch_r    = NULL; }
        if (eng->dsp[i].vib_pitch_l){ rata_pitch_destroy(eng->dsp[i].vib_pitch_l);    eng->dsp[i].vib_pitch_l= NULL; }
        if (eng->dsp[i].vib_pitch_r){ rata_pitch_destroy(eng->dsp[i].vib_pitch_r);    eng->dsp[i].vib_pitch_r= NULL; }
        if (eng->dsp[i].autotune)   { rata_autotune_destroy(eng->dsp[i].autotune);      eng->dsp[i].autotune   = NULL; }
    }
    if (eng->wake_ev) {
        CloseHandle(eng->wake_ev);
        eng->wake_ev = NULL;
    }
    free(eng);
}

static uint32_t detect_active_host_sr(RataAudioEngine* eng, DWORD now_tick)
{
    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        RataAsioBusShm* sh = eng->shm_bus[b];
        if (!sh || !eng->buses_snap[b].used) continue;
        if (InterlockedCompareExchange(&sh->app_active, 0, 0) > 0 &&
            (uint32_t)(now_tick - (uint32_t)InterlockedCompareExchange(&sh->app_hb_tick, 0, 0)) < 500u) {
            LONG hsr = InterlockedCompareExchange(&sh->host_sample_rate, 0, 0);
            if (hsr >= 8000) return clamp_valid_sr((uint32_t)hsr);
        }
    }
    return 0u;
}

static void sync_streams_if_needed(RataAudioEngine* eng)
{
    uint32_t cur_seq = (uint32_t)InterlockedCompareExchange((LONG*)&eng->st->seq, 0, 0);
    DWORD now_tick = GetTickCount();
    bool app_poll = (uint32_t)(now_tick - eng->last_app_probe) >= 1000u;
    if (app_poll) eng->last_app_probe = now_tick;

    uint32_t host_sr_probe = (eng->st->cfg.sample_rate == 0u) ? detect_active_host_sr(eng, now_tick) : 0u;
    bool host_sr_changed = (eng->st->cfg.sample_rate == 0u && host_sr_probe != 0u && host_sr_probe != eng->dsp_sr);

    if (cur_seq == eng->last_seq && InterlockedExchange(&eng->sync_req, 0) == 0 && !app_poll && !host_sr_changed) {
        return;
    }

    uint32_t new_buf = clamp_u32(eng->st->cfg.buffer_samples, 32u, RATA_MAX_STEP);
    RataAudioMode new_mode = eng->st->cfg.audio_mode;
    uint32_t target_sr = eng->dsp_sr ? eng->dsp_sr : RATA_DEFAULT_SR;
    if (eng->st->cfg.sample_rate != 0u) {
        target_sr = clamp_valid_sr(eng->st->cfg.sample_rate);
    } else if (host_sr_probe != 0u) {
        target_sr = host_sr_probe;
    }
    bool sr_changed = (target_sr != eng->dsp_sr);
    bool global_reopen = sr_changed;

    RataNode  new_nodes[RATA_MAX_NODES];
    RataWire  new_wires[RATA_MAX_WIRES];
    memcpy(new_nodes, eng->st->nodes, sizeof(new_nodes));
    memcpy(new_wires, eng->st->wires, sizeof(new_wires));

    /* Compute effective engine cadence from active endpoint nodes' Buf setting */
    uint32_t min_node_buf = 0u;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        if (new_nodes[i].used && rata_node_is_wasapi(new_nodes[i].kind) && new_nodes[i].buf_samples >= 32u) {
            uint32_t nb = clamp_u32(new_nodes[i].buf_samples, 32u, RATA_MAX_STEP);
            if (min_node_buf == 0u || nb < min_node_buf) min_node_buf = nb;
        }
    }
    if (min_node_buf > 0u) new_buf = min_node_buf;

    if (sr_changed) {
        eng->dsp_sr = target_sr;
        InterlockedExchange(&eng->cur_sr, (LONG)target_sr);
    }

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        if (sr_changed && new_nodes[i].used) {
            /* Retire pitch/autotune instances calibrated for old sample rate; recreate cleanly for target_sr */
            RataProcState* d = &eng->dsp[i];
            if (d->autotune) {
                if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_at[i], d->autotune, NULL) != NULL) {
                    rata_autotune_destroy(d->autotune);
                }
                d->autotune = NULL;
            }
            if (d->pitch_l) {
                if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_l[i], d->pitch_l, NULL) != NULL) {
                    rata_pitch_destroy(d->pitch_l);
                }
                d->pitch_l = NULL;
            }
            if (d->pitch_r) {
                if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_pitch_r[i], d->pitch_r, NULL) != NULL) {
                    rata_pitch_destroy(d->pitch_r);
                }
                d->pitch_r = NULL;
            }
            if (d->vib_pitch_l) {
                if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_l[i], d->vib_pitch_l, NULL) != NULL) {
                    rata_pitch_destroy(d->vib_pitch_l);
                }
                d->vib_pitch_l = NULL;
            }
            if (d->vib_pitch_r) {
                if (InterlockedCompareExchangePointer((PVOID*)&eng->retire_vib_r[i], d->vib_pitch_r, NULL) != NULL) {
                    rata_pitch_destroy(d->vib_pitch_r);
                }
                d->vib_pitch_r = NULL;
            }
            retire_node_fx(eng, i);
        }
        /* A node slot reused by another node (or processor type) starts from clean state */
        if (eng->nodes_snap[i].used && new_nodes[i].used &&
            (eng->nodes_snap[i].kind != new_nodes[i].kind || eng->nodes_snap[i].proc_type != new_nodes[i].proc_type)) {
            retire_node_dsp(eng, i);
        }
        adopt_staged_dsp(eng, i);
        const RataNode* nd = &new_nodes[i];
        /* An instance made for another processor type or rate is dropped (a new one is staged) */
        if (eng->dsp[i].fx && (!nd->used || nd->kind != RATA_NODE_AUDIO_PROC ||
                               rata_fx_dsp_type(eng->dsp[i].fx) != nd->proc_type ||
                               rata_fx_dsp_sr(eng->dsp[i].fx) != target_sr)) {
            retire_node_fx(eng, i);
        }
        if (!nd->used) {
            retire_node_dsp(eng, i);
        } else {
            bool need_at, need_vib, need_pitch, need_tuner;
            node_proc_needs(nd, &need_at, &need_vib, &need_pitch, &need_tuner);
            if (sr_changed) {
                if (need_at && !eng->dsp[i].autotune) {
                    eng->dsp[i].autotune = rata_autotune_create(target_sr);
                    if (eng->dsp[i].autotune && eng->active_midi[i]) {
                        rata_autotune_set_midi_seq(eng->dsp[i].autotune, eng->active_midi[i]);
                    }
                }
                if (need_vib) {
                    if (!eng->dsp[i].vib_pitch_l) eng->dsp[i].vib_pitch_l = rata_pitch_create(target_sr);
                    if (!eng->dsp[i].vib_pitch_r) eng->dsp[i].vib_pitch_r = rata_pitch_create(target_sr);
                }
                if (need_pitch) {
                    if (!eng->dsp[i].pitch_l) eng->dsp[i].pitch_l = rata_pitch_create(target_sr);
                    if (!eng->dsp[i].pitch_r) eng->dsp[i].pitch_r = rata_pitch_create(target_sr);
                }
                if (nd->kind == RATA_NODE_AUDIO_PROC && rata_fx_is_fx(nd->proc_type) && !eng->dsp[i].fx) {
                    eng->dsp[i].fx = rata_fx_dsp_create(nd->proc_type, target_sr, &nd->fx);
                    if (eng->dsp[i].fx) {
                        InterlockedExchange(&eng->fx_made_type[i], nd->proc_type);
                        InterlockedExchange(&eng->fx_made_sr[i], (LONG)target_sr);
                    }
                }
            }
            sync_node_midi_in(eng, i, nd);
            if (nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_EQ) {
                rata_proc_eq_update(&eng->dsp[i], &nd->eq, target_sr);
            }        }
    }

    /* Update node, wire & bus snapshot */
    memcpy(eng->nodes_snap, new_nodes, sizeof(new_nodes));
    memcpy(eng->wires_snap, new_wires, sizeof(new_wires));
    memcpy(eng->buses_snap, eng->st->buses, sizeof(eng->buses_snap));
    eng->order_n         = rata_graph_topo_order(eng->nodes_snap, eng->wires_snap, eng->order);
    eng->cur_buf_samples = new_buf;
    eng->cur_mode        = new_mode;
    eng->last_seq        = cur_seq;

    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &new_nodes[i];
        RataStreamSlot* s  = &eng->slots[i];

        bool want_stream = nd->used && rata_node_is_wasapi(nd->kind);
        if (!want_stream) {
            if (s->active) slot_close(s);
            continue;
        }

        uint32_t nd_buf = clamp_u32(nd->buf_samples ? nd->buf_samples : new_buf, 32u, RATA_MAX_STEP);
        RataAudioMode nd_mode = nd->audio_mode;
        bool same_ep = s->active &&
                       s->kind == nd->kind &&
                       s->open_buf == nd_buf &&
                       s->open_mode == nd_mode &&
                       s->open_req_sr == nd->sample_rate &&
                       wcscmp(s->dev_id, nd->dev_id) == 0;
        if (nd->kind == RATA_NODE_APP && app_poll) {
            const wchar_t* exe = (wcsncmp(nd->dev_id, L"APP:", 4) == 0) ? (nd->dev_id + 4) : nd->dev_id;
            uint32_t live_pid = rata_devices_find_root_pid(exe);
            if (live_pid == 0 && s->active) {
                slot_close(s);
                continue;
            }
            if (live_pid != 0 && (!s->active || s->app_pid != live_pid)) {
                same_ep = false;
            }
        }
        if (!same_ep || global_reopen) {
            slot_open(eng, s, nd, target_sr, nd_buf, nd_mode);
        }
    }

    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        const RataBus* bus = &eng->buses_snap[b];
        if (!bus->used) {
            if (eng->shm_bus[b]) {
                rata_shm_close(eng->shm_bus[b], eng->shm_h[b]);
                eng->shm_bus[b]    = NULL;
                eng->shm_h[b]      = NULL;
                eng->shm_bus_id[b] = 0;
            }
            continue;
        }
        if (!eng->shm_bus[b] || eng->shm_bus_id[b] != bus->id) {
            if (eng->shm_bus[b]) {
                rata_shm_close(eng->shm_bus[b], eng->shm_h[b]);
            }
            eng->shm_bus[b]    = rata_shm_open_or_create(bus->id, &eng->shm_h[b], true);
            eng->shm_bus_id[b] = bus->id;
        }
        if (eng->shm_bus[b]) {
            snprintf(eng->shm_bus[b]->bus_name, sizeof(eng->shm_bus[b]->bus_name), "%s", bus->name);
            InterlockedExchange(&eng->shm_bus[b]->channels, (bus->routing == RATA_ROUTING_MONO) ? 1 : 2);
            InterlockedExchange(&eng->shm_bus[b]->sample_rate, (LONG)target_sr);
            InterlockedExchange(&eng->shm_bus[b]->buffer_samples, (LONG)new_buf);
        }
    }
}

static DWORD WINAPI audio_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    DWORD task_idx = 0;
    HANDLE avrt = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);

    typedef UINT (WINAPI *PFN_TimePeriod)(UINT);
    HMODULE winmm = LoadLibraryW(L"winmm.dll");
    PFN_TimePeriod pfn_tbeg = winmm ? (PFN_TimePeriod)(void*)GetProcAddress(winmm, "timeBeginPeriod") : NULL;
    PFN_TimePeriod pfn_tend = winmm ? (PFN_TimePeriod)(void*)GetProcAddress(winmm, "timeEndPeriod") : NULL;
    bool period_set = (pfn_tbeg && pfn_tbeg(1) == 0);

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
        uint32_t eng_sr = eng->dsp_sr ? eng->dsp_sr : RATA_DEFAULT_SR;
        QueryPerformanceCounter(&now);
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        prev = now;
        if (dt < 0.0) dt = 0.0;
        if (dt > 0.04) dt = 0.04; /* Clamp stall catchup <= 40ms */
        accum_frames += dt * (double)eng_sr;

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
            int64_t wait_us = (int64_t)(((double)step * 1000000.0) / (double)eng_sr);
            if (wait_us < 500) wait_us = 500;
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
        close_node_midi_in(eng, i);
    }
    for (int b = 0; b < RATA_MAX_BUSES; b++) {
        if (eng->shm_bus[b]) {
            rata_shm_close(eng->shm_bus[b], eng->shm_h[b]);
            eng->shm_bus[b] = NULL;
            eng->shm_h[b]   = NULL;
        }
    }
    if (timer) CloseHandle(timer);
    if (period_set && pfn_tend) pfn_tend(1);
    if (winmm) FreeLibrary(winmm);
    if (eng->enum_dev) { IMMDeviceEnumerator_Release(eng->enum_dev); eng->enum_dev = NULL; }
    if (eng->mmdev_mod) { FreeLibrary(eng->mmdev_mod); eng->mmdev_mod = NULL; }
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    if (InterlockedDecrement(&eng->refs) == 0) {
        audio_engine_free_resources(eng);
    }
    return 0;
}

static bool prepare_pitch_pair(RataPitch** live_l, RataPitch** live_r,
                               RataPitch** staged_l, RataPitch** staged_r,
                               uint32_t sr, bool direct_init)
{
    bool staged = false;
    if (!*live_l && !*staged_l) {
        RataPitch* pl = rata_pitch_create(sr);
        if (pl) {
            if (direct_init) {
                *live_l = pl;
            } else if (InterlockedCompareExchangePointer((PVOID*)staged_l, pl, NULL) == NULL) {
                staged = true;
            } else {
                rata_pitch_destroy(pl);
            }
        }
    }
    if (!*live_r && !*staged_r) {
        RataPitch* pr = rata_pitch_create(sr);
        if (pr) {
            if (direct_init) {
                *live_r = pr;
            } else if (InterlockedCompareExchangePointer((PVOID*)staged_r, pr, NULL) == NULL) {
                staged = true;
            } else {
                rata_pitch_destroy(pr);
            }
        }
    }
    return staged;
}

static bool prepare_node_dsp_instances(RataAudioEngine* eng, int i, bool need_at, bool need_vib, bool need_pitch, bool need_tuner, bool direct_init)
{
    if (!eng || i < 0 || i >= RATA_MAX_NODES) return false;
    bool staged_any = false;
    RataProcState* d = &eng->dsp[i];
    uint32_t prep_sr = (uint32_t)InterlockedCompareExchange(&eng->cur_sr, 0, 0);
    if (prep_sr < 8000u) prep_sr = RATA_DEFAULT_SR;

    if (need_at && eng->st && eng->st->nodes[i].used && eng->st->nodes[i].at_mode == RATA_AT_MIDI_FILE) {
        const wchar_t* want_path = eng->st->nodes[i].at_midi_path;
        if (wcscmp(want_path, eng->loaded_midi_path[i]) != 0) {
            wcsncpy(eng->loaded_midi_path[i], want_path, 259);
            eng->loaded_midi_path[i][259] = L'\0';
            RataMidiSeq* seq = want_path[0] ? rata_midi_load_file(want_path) : NULL;
            if (direct_init) {
                if (eng->active_midi[i]) rata_midi_free_seq(eng->active_midi[i]);
                eng->active_midi[i] = seq;
                if (d->autotune) rata_autotune_set_midi_seq(d->autotune, seq);
            } else {
                RataMidiSeq* prev_st = (RataMidiSeq*)InterlockedExchangePointer((PVOID*)&eng->staged_midi[i], seq);
                if (prev_st) rata_midi_free_seq(prev_st);
                InterlockedExchange(&eng->staged_midi_dirty[i], 1);
                staged_any = true;
            }
        }
    }

    if (need_at && !d->autotune && !eng->staged_at[i]) {
        RataAutotune* at = rata_autotune_create(prep_sr);
        if (at) {
            if (direct_init) {
                d->autotune = at;
                if (eng->active_midi[i]) rata_autotune_set_midi_seq(at, eng->active_midi[i]);
            } else if (InterlockedCompareExchangePointer((PVOID*)&eng->staged_at[i], at, NULL) == NULL) {
                staged_any = true;
            } else {
                rata_autotune_destroy(at);
            }
        }
    }

    if (need_vib) {
        if (prepare_pitch_pair(&d->vib_pitch_l, &d->vib_pitch_r, &eng->staged_vib_l[i], &eng->staged_vib_r[i], prep_sr, direct_init)) {
            staged_any = true;
        }
    }

    if (need_pitch) {
        if (prepare_pitch_pair(&d->pitch_l, &d->pitch_r, &eng->staged_pitch_l[i], &eng->staged_pitch_r[i], prep_sr, direct_init)) {
            staged_any = true;
        }
    }

    /* Table-driven processors (type and settings read from the shared state, like the MIDI path) */
    if (eng->st && eng->st->nodes[i].used && eng->st->nodes[i].kind == RATA_NODE_AUDIO_PROC &&
        rata_fx_is_fx(eng->st->nodes[i].proc_type)) {
        const RataNode* fnd = &eng->st->nodes[i];
        LONG mt = InterlockedCompareExchange(&eng->fx_made_type[i], 0, 0);
        LONG ms = InterlockedCompareExchange(&eng->fx_made_sr[i], 0, 0);
        bool have = direct_init ? (d->fx != NULL) : (mt == fnd->proc_type && (uint32_t)ms == prep_sr);
        if (!have && !eng->staged_fx[i]) {
            RataFxDsp* fx = rata_fx_dsp_create(fnd->proc_type, prep_sr, &fnd->fx);
            if (fx) {
                if (direct_init) {
                    d->fx = fx;
                } else if (InterlockedCompareExchangePointer((PVOID*)&eng->staged_fx[i], fx, NULL) == NULL) {
                    staged_any = true;
                } else {
                    rata_fx_dsp_destroy(fx);
                    fx = NULL;
                }
                if (fx) {
                    InterlockedExchange(&eng->fx_made_type[i], fnd->proc_type);
                    InterlockedExchange(&eng->fx_made_sr[i], (LONG)prep_sr);
                }
            }
        }
    }

    if (need_tuner && !d->tuner_ring && !eng->staged_tuner[i]) {
        float* tr = (float*)calloc(RATA_PROC_TUNER_RING, sizeof(float));
        if (tr) {
            if (direct_init) {
                d->tuner_ring = tr;
                d->tuner_rpos = 0;
                d->tuner_hop  = 0;
                d->last_midi  = -1;
                d->tuner_midi = -1;
            } else if (InterlockedCompareExchangePointer((PVOID*)&eng->staged_tuner[i], tr, NULL) == NULL) {
                staged_any = true;
            } else {
                free(tr);
            }
        }
    }
    return staged_any;
}

RataAudioEngine* rata_audio_start(RataAppState* st)
{
    if (!st) return NULL;
    RataAudioEngine* eng = (RataAudioEngine*)calloc(1, sizeof(*eng));
    if (eng) eng->tap_node = -1;
    if (!eng) return NULL;

    uint32_t init_sr = (st->cfg.sample_rate != 0u) ? clamp_valid_sr(st->cfg.sample_rate) : RATA_DEFAULT_SR;
    eng->st       = st;
    eng->wake_ev  = CreateEventW(NULL, FALSE, FALSE, NULL);
    eng->sync_req = 1;
    eng->last_seq = 0;
    eng->dsp_sr   = init_sr;
    eng->cur_sr   = (LONG)init_sr;
    eng->refs     = 2; /* 1 owner ref + 1 audio thread ref */

    /* Prepare pre-enabled Pitch / Auto-Tune / Vibrato / Tuner instances before starting thread */
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        bool at, vib, pitch, tuner;
        node_proc_needs(nd, &at, &vib, &pitch, &tuner);
        prepare_node_dsp_instances(eng, i, at, vib, pitch, tuner, true);
    }

    eng->thread = CreateThread(NULL, 0, audio_thread_proc, eng, 0, NULL);
    if (!eng->thread) {
        audio_engine_free_resources(eng);
        return NULL;
    }
    return eng;
}

uint32_t rata_audio_get_sr(RataAudioEngine* eng)
{
    if (!eng) return RATA_DEFAULT_SR;
    uint32_t sr = (uint32_t)InterlockedCompareExchange(&eng->cur_sr, 0, 0);
    return (sr >= 8000u) ? sr : RATA_DEFAULT_SR;
}

void rata_audio_prepare_node(RataAudioEngine* eng, int node_idx)
{
    if (!eng || !eng->st || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    drain_retired_dsp(eng);
    bool at, vib, pitch, tuner;
    node_proc_needs(&eng->st->nodes[node_idx], &at, &vib, &pitch, &tuner);
    if (prepare_node_dsp_instances(eng, node_idx, at, vib, pitch, tuner, false)) {
        InterlockedExchange(&eng->sync_req, 1);
        if (eng->wake_ev) SetEvent(eng->wake_ev);
    }
}
void rata_audio_sync(RataAudioEngine* eng)
{
    if (!eng || !eng->st) return;
    drain_retired_dsp(eng);
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        const RataNode* nd = &eng->st->nodes[i];
        if (!nd->used) {
            InterlockedExchange(&eng->dsp[i].loud.reset_req, 1);   /* a node made later in this slot starts fresh */
            continue;
        }
        bool at, vib, pitch, tuner;
        node_proc_needs(nd, &at, &vib, &pitch, &tuner);
        prepare_node_dsp_instances(eng, i, at, vib, pitch, tuner, false);
    }
    InterlockedIncrement((LONG*)&eng->st->seq);
    InterlockedExchange(&eng->sync_req, 1);
    if (eng->wake_ev) SetEvent(eng->wake_ev);
}

void rata_audio_tap_set(RataAudioEngine* eng, int node_idx)
{
    if (!eng) return;
    LONG want = (node_idx >= 0 && node_idx < RATA_MAX_NODES) ? (LONG)node_idx : -1;
    if (InterlockedCompareExchange(&eng->tap_node, 0, 0) != want) InterlockedExchange(&eng->tap_node, want);
}

uint32_t rata_audio_tap_read(RataAudioEngine* eng, float* dst, uint32_t frames, uint32_t* out_sr)
{
    if (out_sr) *out_sr = eng && eng->dsp_sr ? eng->dsp_sr : RATA_DEFAULT_SR;
    if (!eng) { if (dst) memset(dst, 0, frames * 2u * sizeof(float)); return 0; }
    if (frames > RATA_AUDIO_TAP_FRAMES) frames = RATA_AUDIO_TAP_FRAMES;
    uint32_t end = (uint32_t)InterlockedCompareExchange(&eng->tap_wpos, 0, 0);
    if (dst) {
        uint32_t start = end - frames;
        for (uint32_t f = 0; f < frames; ++f) {
            uint32_t k = ((start + f) & (RATA_AUDIO_TAP_FRAMES - 1u)) * 2u;
            dst[f * 2u]      = eng->tap_ring[k];
            dst[f * 2u + 1u] = eng->tap_ring[k + 1u];
        }
    }
    return end;
}

uint32_t rata_audio_tap_read_from(RataAudioEngine* eng, float* dst, uint32_t* pos, uint32_t max_frames,
                                  uint32_t* out_sr, uint32_t* out_lost)
{
    if (out_sr) *out_sr = eng && eng->dsp_sr ? eng->dsp_sr : RATA_DEFAULT_SR;
    if (out_lost) *out_lost = 0;
    if (!eng || !pos) return 0;
    uint32_t end = (uint32_t)InterlockedCompareExchange(&eng->tap_wpos, 0, 0);
    uint32_t avail = end - *pos;
    /* keep a block of margin: the writer may be filling the oldest slots right now */
    const uint32_t keep = RATA_AUDIO_TAP_FRAMES - 2u * RATA_PROC_MAX_STEP;
    if (avail > keep) {
        if (out_lost) *out_lost = avail - keep;
        *pos = end - keep;
        avail = keep;
    }
    uint32_t n = avail < max_frames ? avail : max_frames;
    if (dst) {
        for (uint32_t f = 0; f < n; ++f) {
            uint32_t k = ((*pos + f) & (RATA_AUDIO_TAP_FRAMES - 1u)) * 2u;
            dst[f * 2u]      = eng->tap_ring[k];
            dst[f * 2u + 1u] = eng->tap_ring[k + 1u];
        }
    }
    *pos += n;
    return n;
}

const struct RataLoudMeter* rata_audio_node_loudness(RataAudioEngine* eng, int node_idx)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) return NULL;
    return &eng->dsp[node_idx].loud;
}

void rata_audio_loudness_reset(RataAudioEngine* eng, int node_idx)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    InterlockedExchange(&eng->dsp[node_idx].loud.reset_req, 1);
}

bool rata_audio_get_node_tuner(RataAudioEngine* eng, int node_idx, int* out_midi, float* out_cents, float* out_hz)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) return false;
    RataProcState* d = &eng->dsp[node_idx];
    int m = (int)InterlockedCompareExchange(&d->tuner_midi, 0, 0);
    if (out_midi)  *out_midi  = m;
    if (out_cents) *out_cents = d->tuner_cents;
    if (out_hz)    *out_hz    = d->tuner_hz;
    return (m >= 0);
}

bool rata_audio_get_node_autotune_status(RataAudioEngine* eng, int node_idx, bool* out_playing, int* out_target_midi, bool* out_has_file)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) {
        if (out_playing)     *out_playing = false;
        if (out_target_midi) *out_target_midi = -1;
        if (out_has_file)    *out_has_file = false;
        return false;
    }
    RataProcState* d = &eng->dsp[node_idx];
    bool pl = (InterlockedCompareExchange(&d->at_status_playing, 0, 0) != 0);
    int tm  = (int)InterlockedCompareExchange(&d->at_status_midi, 0, 0);
    bool hf = (InterlockedCompareExchange(&d->at_status_has_file, 0, 0) != 0);
    if (out_playing)     *out_playing = pl;
    if (out_target_midi) *out_target_midi = tm;
    if (out_has_file)    *out_has_file = hf;
    return (tm >= 0 || pl);
}

void rata_audio_set_kbd_note(RataAudioEngine* eng, int node_idx, int midi_note, bool down)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    if (midi_note < 0 || midi_note > 127) return;
    uint32_t w   = (uint32_t)midi_note >> 5;
    LONG     bit = (LONG)(1u << ((uint32_t)midi_note & 31u));
    if (down) InterlockedOr(&eng->kbd_notes[node_idx][w], bit);
    else      InterlockedAnd(&eng->kbd_notes[node_idx][w], ~bit);
}

void rata_audio_clear_kbd_notes(RataAudioEngine* eng)
{
    if (!eng) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        for (int w = 0; w < 4; w++) {
            InterlockedExchange(&eng->kbd_notes[i][w], 0);
        }
    }
}

void rata_audio_get_node_dynamics(RataAudioEngine* eng, int node_idx, float* out_comp_gr_db, float* out_lim_gr_db)
{
    if (!eng || node_idx < 0 || node_idx >= RATA_MAX_NODES) {
        if (out_comp_gr_db) *out_comp_gr_db = 0.0f;
        if (out_lim_gr_db)  *out_lim_gr_db  = 0.0f;
        return;
    }
    RataProcState* d = &eng->dsp[node_idx];
    if (out_comp_gr_db) *out_comp_gr_db = d->comp_gr_db;
    if (out_lim_gr_db)  *out_lim_gr_db  = d->lim_gr_db;
}

void rata_audio_get_node_dyn_level(RataAudioEngine* eng, int node_idx, float* out_in_db)
{
    if (!out_in_db) return;
    *out_in_db = (eng && node_idx >= 0 && node_idx < RATA_MAX_NODES) ? eng->dsp[node_idx].dyn_in_db : -120.0f;
}

void rata_audio_stop(RataAudioEngine* eng)
{
    if (!eng) return;
    InterlockedExchange(&eng->stop_req, 1);
    if (eng->wake_ev) SetEvent(eng->wake_ev);
    if (eng->thread) {
        DWORD wr = WaitForSingleObject(eng->thread, 4000);
        CloseHandle(eng->thread);
        eng->thread = NULL;
        if (wr != WAIT_OBJECT_0) {
            /* Audio thread did not exit in 4s: release owner ref and let the thread free resources if/when it exits. */
            if (InterlockedDecrement(&eng->refs) == 0) {
                audio_engine_free_resources(eng);
            }
            return;
        }
    }
    if (InterlockedDecrement(&eng->refs) == 0) {
        audio_engine_free_resources(eng);
    }
}
