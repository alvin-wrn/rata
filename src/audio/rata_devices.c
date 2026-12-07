#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif

#include "audio/rata_devices.h"
#include "video/rata_screen.h"

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <tlhelp32.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const GUID kMF_DevSrcType      = {0xc60ac5fe,0x252a,0x478f,{0xa0,0xef,0xbc,0x8f,0xa5,0xf7,0xca,0xd3}};
static const GUID kMF_VidCapGuid      = {0x8ac3587a,0x4ae7,0x42d8,{0x99,0xe0,0x0a,0x60,0x13,0xee,0xf9,0x0f}};
static const GUID kMF_VidCapFriendly  = {0x60d0e559,0x52f8,0x4fa2,{0xbb,0xce,0xac,0xdb,0x34,0xa8,0xec,0x01}};
static const GUID kMF_VidCapSymLink   = {0x58f0aad8,0x22bf,0x4f8a,{0xbb,0x3d,0xd2,0xc4,0x97,0x8c,0x6e,0x2f}};
static const GUID kMF_DevMtFSize      = {0x1652c33d,0xd6b2,0x4012,{0xb8,0x34,0x72,0x03,0x08,0x49,0xa3,0x7d}};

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

typedef HRESULT (WINAPI *PFN_DwmGetWindowAttribute)(HWND, DWORD, PVOID, DWORD);

static const wchar_t* path_basename_w(const wchar_t* path) {
    if (!path) return L"";
    const wchar_t* slash = wcsrchr(path, L'\\');
    return slash ? (slash + 1) : path;
}

static bool is_ignored_shell_exe(const wchar_t* exe) {
    static const wchar_t* const kIgnore[] = {
        L"rata.exe", L"explorer.exe", L"TextInputHost.exe", L"ApplicationFrameHost.exe",
        L"SearchHost.exe", L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe",
        L"SystemSettings.exe", L"Widgets.exe", L"LockApp.exe", L"dwm.exe", L"csrss.exe"
    };
    if (!exe || !exe[0]) return true;
    for (size_t i = 0; i < sizeof(kIgnore) / sizeof(kIgnore[0]); ++i) {
        if (_wcsicmp(exe, kIgnore[i]) == 0) return true;
    }
    return false;
}

static void make_app_display_name(const wchar_t* exe, char* out, size_t cap) {
    wchar_t tmp[128];
    wcsncpy(tmp, exe ? exe : L"App", 127);
    tmp[127] = L'\0';
    size_t len = wcslen(tmp);
    if (len > 4 && _wcsicmp(tmp + len - 4, L".exe") == 0) {
        tmp[len - 4] = L'\0';
    }
    WideCharToMultiByte(CP_UTF8, 0, tmp, -1, out, (int)cap, NULL, NULL);
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');
}

typedef struct ProcPair {
    DWORD   pid;
    DWORD   ppid;
    wchar_t exe[128];
} ProcPair;

static int snapshot_proc_list(ProcPair* list, int max_cnt) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    int cnt = 0;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (cnt < max_cnt) {
                list[cnt].pid  = pe.th32ProcessID;
                list[cnt].ppid = pe.th32ParentProcessID;
                wcsncpy(list[cnt].exe, pe.szExeFile, 127);
                list[cnt].exe[127] = L'\0';
                cnt++;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return cnt;
}

static uint32_t find_root_pid_in_list(const ProcPair* list, int cnt, const wchar_t* exe_name, DWORD self_pid) {
    if (!list || cnt <= 0 || !exe_name || !exe_name[0]) return 0;
    uint32_t fallback_pid = 0;
    uint32_t root_pid     = 0;

    for (int i = 0; i < cnt; ++i) {
        if (list[i].pid == self_pid || _wcsicmp(list[i].exe, exe_name) != 0) continue;
        if (fallback_pid == 0) fallback_pid = (uint32_t)list[i].pid;

        bool parent_is_same = false;
        for (int j = 0; j < cnt; ++j) {
            if (list[j].pid == list[i].ppid && _wcsicmp(list[j].exe, exe_name) == 0) {
                parent_is_same = true;
                break;
            }
        }
        if (!parent_is_same) {
            root_pid = (uint32_t)list[i].pid;
            break;
        }
    }
    return root_pid ? root_pid : fallback_pid;
}

void rata_devices_find_root_pids(const wchar_t* const* exe_names, int n, uint32_t* out_pids) {
    if (n <= 0) return;
    ProcPair* list = (ProcPair*)calloc(2048, sizeof(ProcPair));
    int cnt = list ? snapshot_proc_list(list, 2048) : 0;
    for (int i = 0; i < n; ++i) out_pids[i] = find_root_pid_in_list(list, cnt, exe_names[i], GetCurrentProcessId());
    free(list);
}

typedef struct AppEnumCtx {
    RataDeviceList*           out;
    DWORD                     self_pid;
    PFN_DwmGetWindowAttribute pfn_dwm;
    const ProcPair*           procs;
    int                       num_procs;
} AppEnumCtx;

static BOOL CALLBACK enum_app_win_proc(HWND hw, LPARAM lp) {
    AppEnumCtx* ctx = (AppEnumCtx*)lp;
    if (!ctx || !ctx->out || ctx->out->num_apps >= RATA_MAX_DEVICES) return TRUE;
    if (!IsWindowVisible(hw)) return TRUE;

    LONG ex = GetWindowLongW(hw, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    if (GetWindowTextLengthW(hw) <= 0) return TRUE;

    if (ctx->pfn_dwm) {
        DWORD cloaked = 0;
        if (SUCCEEDED(ctx->pfn_dwm(hw, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) && cloaked != 0) {
            return TRUE;
        }
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hw, &pid);
    if (pid == 0 || pid == ctx->self_pid) return TRUE;

    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return TRUE;
    wchar_t full[MAX_PATH] = L"";
    DWORD sz = MAX_PATH;
    BOOL got = QueryFullProcessImageNameW(hp, 0, full, &sz);
    CloseHandle(hp);
    if (!got || !full[0]) return TRUE;

    const wchar_t* exe = path_basename_w(full);
    if (is_ignored_shell_exe(exe)) return TRUE;

    for (uint32_t i = 0; i < ctx->out->num_apps; ++i) {
        if (_wcsicmp(ctx->out->apps[i].exe, exe) == 0) return TRUE;
    }

    RataOpenApp* a = &ctx->out->apps[ctx->out->num_apps++];
    memset(a, 0, sizeof(*a));
    uint32_t root_pid = find_root_pid_in_list(ctx->procs, ctx->num_procs, exe, ctx->self_pid);
    a->pid = root_pid ? root_pid : (uint32_t)pid;
    wcsncpy(a->exe, exe, 127);
    make_app_display_name(exe, a->name, sizeof(a->name));
    return TRUE;
}

void rata_devices_enum_apps(RataDeviceList* out) {
    if (!out) return;
    out->num_apps = 0;

    ProcPair* list = (ProcPair*)calloc(2048, sizeof(ProcPair));
    int num_procs = list ? snapshot_proc_list(list, 2048) : 0;

    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    AppEnumCtx ctx;
    ctx.out       = out;
    ctx.self_pid  = GetCurrentProcessId();
    ctx.pfn_dwm   = dwm ? (PFN_DwmGetWindowAttribute)(void*)GetProcAddress(dwm, "DwmGetWindowAttribute") : NULL;
    ctx.procs     = list;
    ctx.num_procs = num_procs;

    EnumWindows(enum_app_win_proc, (LPARAM)&ctx);
    if (dwm) FreeLibrary(dwm);
    free(list);
    rata_devices_enum_screens(out);
}

typedef struct ScreenEnumCtx {
    RataDeviceList*           out;
    PFN_DwmGetWindowAttribute pfn_dwm;
    int                       mon_idx;
} ScreenEnumCtx;

static BOOL CALLBACK enum_screen_mon_proc(HMONITOR hm, HDC hdc, LPRECT prc, LPARAM lp) {
    (void)hdc; (void)prc;
    ScreenEnumCtx* ctx = (ScreenEnumCtx*)lp;
    if (!ctx || !ctx->out || ctx->out->num_screens >= RATA_MAX_DEVICES) return TRUE;

    MONITORINFOEXW mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hm, (LPMONITORINFO)&mi)) return TRUE;

    ctx->mon_idx++;
    RataScreenTarget* t = &ctx->out->screens[ctx->out->num_screens++];
    memset(t, 0, sizeof(*t));
    t->kind = RATA_SCR_MONITOR;
    t->w = (int32_t)(mi.rcMonitor.right - mi.rcMonitor.left);
    t->h = (int32_t)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    t->is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    _snwprintf(t->id, 255, L"MON:%ls", mi.szDevice);
    t->id[255] = L'\0';

    DISPLAY_DEVICEW dd;
    memset(&dd, 0, sizeof(dd));
    dd.cb = sizeof(dd);
    char friendly[64] = "";
    if (EnumDisplayDevicesW(mi.szDevice, 0, &dd, 0) && dd.DeviceString[0] &&
        _wcsicmp(dd.DeviceString, L"Generic PnP Monitor") != 0) {
        WideCharToMultiByte(CP_UTF8, 0, dd.DeviceString, -1, friendly, sizeof(friendly), NULL, NULL);
    }
    if (friendly[0]) {
        snprintf(t->name, RATA_MAX_STR, "Monitor %d: %s", ctx->mon_idx, friendly);
    } else {
        snprintf(t->name, RATA_MAX_STR, "Monitor %d%s (%dx%d)",
                 ctx->mon_idx, t->is_primary ? " (Primary)" : "", (int)t->w, (int)t->h);
    }
    return TRUE;
}

static bool is_ignored_screen_exe(const wchar_t* exe) {
    static const wchar_t* const kSkip[] = {
        L"TextInputHost.exe", L"ApplicationFrameHost.exe",
        L"SearchHost.exe", L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe",
        L"LockApp.exe", L"dwm.exe", L"csrss.exe"
    };
    if (!exe || !exe[0]) return true;
    for (size_t i = 0; i < sizeof(kSkip) / sizeof(kSkip[0]); ++i) {
        if (_wcsicmp(exe, kSkip[i]) == 0) return true;
    }
    return false;
}

static BOOL CALLBACK enum_screen_win_proc(HWND hw, LPARAM lp) {
    ScreenEnumCtx* ctx = (ScreenEnumCtx*)lp;
    if (!ctx || !ctx->out || ctx->out->num_screens >= RATA_MAX_DEVICES) return TRUE;
    if (!IsWindowVisible(hw)) return TRUE;

    LONG ex = GetWindowLongW(hw, GWL_EXSTYLE);
    if (ex & WS_EX_TOOLWINDOW) return TRUE;

    int tlen = GetWindowTextLengthW(hw);
    if (tlen <= 0) return TRUE;

    if (ctx->pfn_dwm) {
        DWORD cloaked = 0;
        if (SUCCEEDED(ctx->pfn_dwm(hw, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) && cloaked != 0) {
            return TRUE;
        }
    }

    RECT wr = {0};
    if (ctx->pfn_dwm && SUCCEEDED(ctx->pfn_dwm(hw, 9 /* DWMWA_EXTENDED_FRAME_BOUNDS */, &wr, sizeof(wr)))) {
        /* use DWM frame bounds */
    } else {
        GetWindowRect(hw, &wr);
    }
    int32_t ww = (int32_t)(wr.right - wr.left);
    int32_t wh = (int32_t)(wr.bottom - wr.top);
    if (!IsIconic(hw) && (ww < 64 || wh < 48)) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hw, &pid);
    if (pid == 0) return TRUE;

    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return TRUE;
    wchar_t full[MAX_PATH] = L"";
    DWORD sz = MAX_PATH;
    BOOL got = QueryFullProcessImageNameW(hp, 0, full, &sz);
    CloseHandle(hp);
    if (!got || !full[0]) return TRUE;

    const wchar_t* exe = path_basename_w(full);
    if (is_ignored_screen_exe(exe)) return TRUE;

    wchar_t wtitle[128] = L"";
    GetWindowTextW(hw, wtitle, 128);
    if (!wtitle[0]) return TRUE;
    if (_wcsicmp(exe, L"explorer.exe") == 0 && wcscmp(wtitle, L"Program Manager") == 0) return TRUE;

    wchar_t id_buf[256];
    wchar_t hint[80];
    wcsncpy(hint, wtitle, 79);
    hint[79] = L'\0';
    _snwprintf(id_buf, 255, L"WIN:%ls|%ls", exe, hint);
    id_buf[255] = L'\0';

    for (uint32_t i = 0; i < ctx->out->num_screens; ++i) {
        if (ctx->out->screens[i].kind == RATA_SCR_WINDOW &&
            _wcsicmp(ctx->out->screens[i].id, id_buf) == 0) {
            return TRUE;
        }
    }

    RataScreenTarget* t = &ctx->out->screens[ctx->out->num_screens++];
    memset(t, 0, sizeof(*t));
    t->kind = RATA_SCR_WINDOW;
    t->w = ww;
    t->h = wh;
    wcsncpy(t->exe, exe, 127);
    wcsncpy(t->id, id_buf, 255);

    char app_nm[48] = "", title_u8[96] = "";
    make_app_display_name(exe, app_nm, sizeof(app_nm));
    WideCharToMultiByte(CP_UTF8, 0, wtitle, -1, title_u8, sizeof(title_u8), NULL, NULL);
    if (strcmp(app_nm, title_u8) == 0) {
        snprintf(t->name, RATA_MAX_STR, "%s", app_nm);
    } else {
        snprintf(t->name, RATA_MAX_STR, "%s: %s", app_nm, title_u8);
    }
    return TRUE;
}

static void enum_screen_cameras(RataDeviceList* out) {
    if (!out || out->num_screens >= RATA_MAX_DEVICES) return;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    bool did_com = SUCCEEDED(hr_com);
    HRESULT hr_mf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    if (SUCCEEDED(hr_mf)) {
        IMFAttributes* attr = NULL;
        if (SUCCEEDED(MFCreateAttributes(&attr, 1)) && attr) {
            if (SUCCEEDED(IMFAttributes_SetGUID(attr, &kMF_DevSrcType, &kMF_VidCapGuid))) {
                IMFActivate** acts = NULL;
                UINT32 cnt = 0;
                if (SUCCEEDED(MFEnumDeviceSources(attr, &acts, &cnt)) && acts) {
                    for (UINT32 i = 0; i < cnt; ++i) {
                        if (out->num_screens < RATA_MAX_DEVICES) {
                            LPWSTR fname = NULL, slink = NULL;
                            UINT32 flen = 0, slen = 0;
                            IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapFriendly, &fname, &flen);
                            IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapSymLink,  &slink, &slen);

                            const wchar_t* id_src = (slink && slink[0]) ? slink : ((fname && fname[0]) ? fname : L"default");
                            RataScreenTarget* t = &out->screens[out->num_screens++];
                            memset(t, 0, sizeof(*t));
                            t->kind = RATA_SCR_CAMERA;
                            _snwprintf(t->id, 255, L"CAM:%ls", id_src);
                            t->id[255] = L'\0';
                            uint32_t cw = 0, ch = 0;
                            /* This list refreshes every 1.5 s while a video tab is open: open the
                             * camera to read its size at most once per session, and never while
                             * RATA is already capturing from it (that stalled Wi-Fi cameras). */
                            if (!rata_screen_get_cached_cam_dims(t->id, &cw, &ch) &&
                                rata_screen_cam_probe_claim(t->id)) {
                                IMFMediaSource* src = NULL;
                                if (SUCCEEDED(IMFActivate_ActivateObject(acts[i], &IID_IMFMediaSource, (void**)&src)) && src) {
                                    IMFSourceReader* rdr = NULL;
                                    if (SUCCEEDED(MFCreateSourceReaderFromMediaSource(src, NULL, &rdr)) && rdr) {
                                        IMFMediaType* mt = NULL;
                                        if (SUCCEEDED(IMFSourceReader_GetCurrentMediaType(rdr, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &mt)) && mt) {
                                            UINT64 fs = 0;
                                            if (SUCCEEDED(IMFMediaType_GetUINT64(mt, &kMF_DevMtFSize, &fs))) {
                                                UINT32 w0 = (UINT32)(fs >> 32);
                                                UINT32 h0 = (UINT32)(fs & 0xFFFFFFFFu);
                                                if (w0 >= 16u && h0 >= 16u) { cw = w0; ch = h0; }
                                            }
                                            IMFMediaType_Release(mt);
                                        }
                                        IMFSourceReader_Release(rdr);
                                    }
                                    IMFMediaSource_Shutdown(src);
                                    IMFMediaSource_Release(src);
                                }
                                if (cw >= 16u && ch >= 16u) {
                                    rata_screen_set_cached_cam_dims(t->id, cw, ch);
                                }
                            }
                            t->w = (cw >= 16u) ? (int32_t)cw : 1280;
                            t->h = (ch >= 16u) ? (int32_t)ch : 720;
                            if (fname && fname[0]) {
                                WideCharToMultiByte(CP_UTF8, 0, fname, -1, t->name, RATA_MAX_STR, NULL, NULL);
                                t->name[RATA_MAX_STR - 1] = '\0';
                            } else {
                                snprintf(t->name, RATA_MAX_STR, "Camera %u", (unsigned)(i + 1u));
                            }

                            if (fname) CoTaskMemFree(fname);
                            if (slink) CoTaskMemFree(slink);
                        }
                        IMFActivate_Release(acts[i]);
                    }
                    CoTaskMemFree(acts);
                }
            }
            IMFAttributes_Release(attr);
        }
        MFShutdown();
    }
    if (did_com) CoUninitialize();
}

void rata_devices_enum_screens(RataDeviceList* out) {
    if (!out) return;
    out->num_screens = 0;

    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    ScreenEnumCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.out     = out;
    ctx.pfn_dwm = dwm ? (PFN_DwmGetWindowAttribute)(void*)GetProcAddress(dwm, "DwmGetWindowAttribute") : NULL;

    EnumDisplayMonitors(NULL, NULL, enum_screen_mon_proc, (LPARAM)&ctx);
    enum_screen_cameras(out);
    EnumWindows(enum_screen_win_proc, (LPARAM)&ctx);

    if (dwm) FreeLibrary(dwm);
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
    rata_devices_enum_apps(out);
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
