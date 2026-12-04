#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif

#include "audio/rata_devices.h"

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const GUID kCLSID_MMDeviceEnumerator = {0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}};
static const GUID kIID_IMMDeviceEnumerator  = {0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}};
static const GUID kIID_IAudioClient         = {0x1CB9AD4C,0xDBFA,0x4C32,{0xB1,0x78,0xC2,0xF5,0x68,0xA7,0x03,0xB2}};
static const GUID kIID_IUnknown_Local       = {0x00000000,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID kIID_IMMNotificationClient_Local = {0x7991EEC9,0x7E89,0x4D85,{0x83,0x90,0x6C,0x70,0x3C,0xEC,0x60,0xC0}};

static const PROPERTYKEY kPKEY_Device_FriendlyName = {
    {0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}}, 14
};

static void enum_flow(IMMDeviceEnumerator* pEnum, EDataFlow flow, RataAudioDevice* arr, uint32_t* cnt) {
    *cnt = 0;
    LPWSTR def_id = NULL;
    IMMDevice* pDef = NULL;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(pEnum, flow, eConsole, &pDef)) && pDef) {
        IMMDevice_GetId(pDef, &def_id);
        IMMDevice_Release(pDef);
    }

    IMMDeviceCollection* pCol = NULL;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(pEnum, flow, DEVICE_STATE_ACTIVE, &pCol)) || !pCol) {
        if (def_id) CoTaskMemFree(def_id);
        return;
    }

    UINT count = 0;
    IMMDeviceCollection_GetCount(pCol, &count);
    for (UINT i = 0; i < count && *cnt < RATA_MAX_DEVICES; ++i) {
        IMMDevice* pDev = NULL;
        if (FAILED(IMMDeviceCollection_Item(pCol, i, &pDev)) || !pDev) continue;

        LPWSTR dev_id = NULL;
        IMMDevice_GetId(pDev, &dev_id);

        RataAudioDevice* d = &arr[*cnt];
        memset(d, 0, sizeof(*d));
        if (dev_id) {
            wcsncpy(d->id, dev_id, 255);
            d->is_default = (def_id && wcscmp(dev_id, def_id) == 0);
        }

        IPropertyStore* pStore = NULL;
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(pDev, STGM_READ, &pStore)) && pStore) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(IPropertyStore_GetValue(pStore, &kPKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
                WideCharToMultiByte(CP_UTF8, 0, pv.pwszVal, -1, d->name, RATA_MAX_STR, NULL, NULL);
            }
            PropVariantClear(&pv);
            IPropertyStore_Release(pStore);
        }
        if (!d->name[0]) snprintf(d->name, RATA_MAX_STR, "Audio Device %u", (unsigned)i + 1);

        IAudioClient* pAc = NULL;
        if (SUCCEEDED(IMMDevice_Activate(pDev, &kIID_IAudioClient, CLSCTX_ALL, NULL, (void**)&pAc)) && pAc) {
            WAVEFORMATEX* pwfx = NULL;
            if (SUCCEEDED(IAudioClient_GetMixFormat(pAc, &pwfx)) && pwfx) {
                d->sample_rate = pwfx->nSamplesPerSec;
                d->channels    = pwfx->nChannels;
                CoTaskMemFree(pwfx);
            }
            IAudioClient_Release(pAc);
        }

        if (dev_id) CoTaskMemFree(dev_id);
        IMMDevice_Release(pDev);
        (*cnt)++;
    }
    IMMDeviceCollection_Release(pCol);
    if (def_id) CoTaskMemFree(def_id);
}

void rata_devices_enum(RataDeviceList* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool did_init = SUCCEEDED(hr);

    IMMDeviceEnumerator* pEnum = NULL;
    if (SUCCEEDED(CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                   &kIID_IMMDeviceEnumerator, (void**)&pEnum)) && pEnum) {
        enum_flow(pEnum, eCapture, out->inputs,  &out->num_inputs);
        enum_flow(pEnum, eRender,  out->outputs, &out->num_outputs);
        IMMDeviceEnumerator_Release(pEnum);
    }

    if (did_init) CoUninitialize();
}

typedef struct RataNotifClient {
    IMMNotificationClient iface;
    volatile LONG         ref_cnt;
    HWND                  hwnd;
    UINT                  msg;
} RataNotifClient;

struct RataDeviceWatcher {
    IMMDeviceEnumerator* pEnum;
    RataNotifClient*     client;
    bool                 did_com;
};

static HRESULT STDMETHODCALLTYPE nc_QI(IMMNotificationClient* This, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (memcmp(riid, &kIID_IUnknown_Local, sizeof(GUID)) == 0 ||
        memcmp(riid, &kIID_IMMNotificationClient_Local, sizeof(GUID)) == 0) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE nc_AddRef(IMMNotificationClient* This) {
    return (ULONG)InterlockedIncrement(&((RataNotifClient*)This)->ref_cnt);
}

static ULONG STDMETHODCALLTYPE nc_Release(IMMNotificationClient* This) {
    RataNotifClient* c = (RataNotifClient*)This;
    ULONG r = (ULONG)InterlockedDecrement(&c->ref_cnt);
    if (r == 0) free(c);
    return r;
}

static void nc_ping(IMMNotificationClient* This) {
    RataNotifClient* c = (RataNotifClient*)This;
    if (c && c->hwnd) PostMessageW(c->hwnd, c->msg, 0, 0);
}

static HRESULT STDMETHODCALLTYPE nc_OnStateChanged(IMMNotificationClient* This, LPCWSTR id, DWORD st) {
    (void)id; (void)st; nc_ping(This); return S_OK;
}
static HRESULT STDMETHODCALLTYPE nc_OnAdded(IMMNotificationClient* This, LPCWSTR id) {
    (void)id; nc_ping(This); return S_OK;
}
static HRESULT STDMETHODCALLTYPE nc_OnRemoved(IMMNotificationClient* This, LPCWSTR id) {
    (void)id; nc_ping(This); return S_OK;
}
static HRESULT STDMETHODCALLTYPE nc_OnDefaultChanged(IMMNotificationClient* This, EDataFlow flow, ERole role, LPCWSTR id) {
    (void)flow; (void)role; (void)id; nc_ping(This); return S_OK;
}
static HRESULT STDMETHODCALLTYPE nc_OnPropertyChanged(IMMNotificationClient* This, LPCWSTR id, const PROPERTYKEY key) {
    (void)id; (void)key; nc_ping(This); return S_OK;
}

static IMMNotificationClientVtbl kNotifVtbl = {
    nc_QI,
    nc_AddRef,
    nc_Release,
    nc_OnStateChanged,
    nc_OnAdded,
    nc_OnRemoved,
    nc_OnDefaultChanged,
    nc_OnPropertyChanged
};

RataDeviceWatcher* rata_devices_watch_start(HWND notify_hwnd, UINT notify_msg) {
    RataDeviceWatcher* w = (RataDeviceWatcher*)calloc(1, sizeof(RataDeviceWatcher));
    if (!w) return NULL;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    w->did_com = SUCCEEDED(hr);

    if (FAILED(CoCreateInstance(&kCLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL,
                                &kIID_IMMDeviceEnumerator, (void**)&w->pEnum)) || !w->pEnum) {
        if (w->did_com) CoUninitialize();
        free(w);
        return NULL;
    }

    w->client = (RataNotifClient*)calloc(1, sizeof(RataNotifClient));
    if (!w->client) {
        IMMDeviceEnumerator_Release(w->pEnum);
        if (w->did_com) CoUninitialize();
        free(w);
        return NULL;
    }
    w->client->iface.lpVtbl = &kNotifVtbl;
    w->client->ref_cnt      = 1;
    w->client->hwnd         = notify_hwnd;
    w->client->msg          = notify_msg;

    IMMDeviceEnumerator_RegisterEndpointNotificationCallback(w->pEnum, &w->client->iface);
    return w;
}

void rata_devices_watch_stop(RataDeviceWatcher* w) {
    if (!w) return;
    if (w->pEnum && w->client) {
        IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(w->pEnum, &w->client->iface);
    }
    if (w->client) w->client->iface.lpVtbl->Release(&w->client->iface);
    if (w->pEnum)  IMMDeviceEnumerator_Release(w->pEnum);
    if (w->did_com) CoUninitialize();
    free(w);
}
