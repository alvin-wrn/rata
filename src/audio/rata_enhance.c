#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif

#include "net/rata_share.h"
#include "audio/rata_enhance.h"
#include "common/rata_config.h"
#include "common/rata_node.h"

#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_WANT 64
#define MAX_HELD 64

/* What the sound panel of Windows uses to change a device: the service writes it, so it needs no
   administrator. The methods before these two are not used. */
typedef struct Policy Policy;
typedef struct PolicyVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(Policy*, REFIID, void**);
    ULONG   (STDMETHODCALLTYPE *AddRef)(Policy*);
    ULONG   (STDMETHODCALLTYPE *Release)(Policy*);
    void*   unused[8];
    HRESULT (STDMETHODCALLTYPE *GetPropertyValue)(Policy*, LPCWSTR id, INT fx_store, const PROPERTYKEY*, PROPVARIANT*);
    HRESULT (STDMETHODCALLTYPE *SetPropertyValue)(Policy*, LPCWSTR id, INT fx_store, const PROPERTYKEY*, PROPVARIANT*);
} PolicyVtbl;
struct Policy { const PolicyVtbl* v; };

static const GUID kCLSID_Policy      = {0x870af99c,0x171d,0x4f9e,{0xaf,0x0d,0xe6,0x3d,0xf4,0x0c,0x2b,0xc9}};
static const GUID kIID_Policy        = {0xf8679f50,0x850a,0x41cf,{0x9c,0x72,0x43,0x0f,0x29,0x02,0x90,0xc8}};
static const GUID kCLSID_Enumerator  = {0xBCDE0395,0xE52F,0x467C,{0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E}};
static const GUID kIID_Enumerator    = {0xA95664D2,0x9614,0x4F35,{0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6}};
static const GUID kIID_SessionMgr2   = {0x77AA99A0,0x1BD6,0x484F,{0x8B,0xC7,0x2C,0x65,0x4C,0x9A,0x9B,0x6F}};
static const GUID kIID_SessionCtl2   = {0xbfb7ff88,0x7239,0x4fc9,{0x8f,0xa2,0x07,0xc9,0x50,0xbe,0x9c,0x6d}};
/* PKEY_AudioEndpoint_Disable_SysFx: 1 = the enhancements are off; not there or 0 = on */
static const PROPERTYKEY kDisableSysFx = {{0x1da5d803,0xd492,0x4edd,{0x8c,0x23,0xe0,0xc0,0xff,0xee,0x7f,0x0e}}, 5};

typedef struct Want { RataNodeKind kind; wchar_t id[256]; } Want;
typedef struct Held { wchar_t id[256]; bool was_there; } Held;   /* off because of RATA; the value was 0, or not there */

static CRITICAL_SECTION s_cs;
static HANDLE           s_thread, s_wake;
static Want             s_want[MAX_WANT];
static int              s_want_n;
static bool             s_quit;
static volatile LONG    s_refused;

/* Only the worker thread */
static Held s_held[MAX_HELD];
static int  s_held_n;

static bool memory_path(wchar_t* out, size_t cap)
{
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 40) return false;
    swprintf(out, cap, L"%ls\\RATA", appdata);
    CreateDirectoryW(out, NULL);
    if (rata_config_instance() > 1) swprintf(out, cap, L"%ls\\RATA\\enhancements-%d.txt", appdata, rata_config_instance());
    else                            swprintf(out, cap, L"%ls\\RATA\\enhancements.txt", appdata);
    return true;
}

static void memory_load(void)
{
    wchar_t path[MAX_PATH + 40], line[300];
    if (!memory_path(path, MAX_PATH + 40)) return;
    FILE* f = _wfopen(path, L"rt, ccs=UTF-8");
    if (!f) return;
    while (s_held_n < MAX_HELD && fgetws(line, 300, f)) {
        size_t l = wcslen(line);
        while (l && (line[l - 1] == L'\n' || line[l - 1] == L'\r')) line[--l] = L'\0';
        if (l < 4 || l > 257 || line[1] != L' ') continue;
        Held* h = &s_held[s_held_n++];
        h->was_there = line[0] == L'1';
        wcsncpy(h->id, line + 2, 255);
        h->id[255] = L'\0';
    }
    fclose(f);
}

/* False: it could not be written, and nothing may be turned off that would not be put back */
static bool memory_save(void)
{
    wchar_t path[MAX_PATH + 40];
    if (!memory_path(path, MAX_PATH + 40)) return false;
    if (s_held_n == 0) { DeleteFileW(path); return true; }
    FILE* f = _wfopen(path, L"wt, ccs=UTF-8");
    if (!f) return false;
    for (int i = 0; i < s_held_n; ++i) fwprintf(f, L"%d %ls\n", s_held[i].was_there ? 1 : 0, s_held[i].id);
    return fclose(f) == 0;
}

/* 0 on, 1 off; -1: the device is not there. there: the value is written, whatever it is */
static int read_off(Policy* p, const wchar_t* id, bool* there)
{
    PROPVARIANT v;
    PropVariantInit(&v);
    if (FAILED(p->v->GetPropertyValue(p, id, 1, &kDisableSysFx, &v))) return -1;
    int off = v.vt == VT_UI4 && v.ulVal != 0u;
    if (there) *there = v.vt == VT_UI4;
    PropVariantClear(&v);
    return off;
}

static bool write_off(Policy* p, const wchar_t* id, bool off, bool there)
{
    PROPVARIANT v;
    PropVariantInit(&v);
    if (there) { v.vt = VT_UI4; v.ulVal = off ? 1u : 0u; }
    return SUCCEEDED(p->v->SetPropertyValue(p, id, 1, &kDisableSysFx, &v));
}

static void add_id(wchar_t (*ids)[256], int* n, const wchar_t* id)
{
    for (int i = 0; i < *n; ++i) if (wcscmp(ids[i], id) == 0) return;
    if (*n >= MAX_HELD) return;
    wcsncpy(ids[*n], id, 255);
    ids[(*n)++][255] = L'\0';
}

static void add_device(IMMDevice* d, wchar_t (*ids)[256], int* n)
{
    LPWSTR id = NULL;
    if (d && SUCCEEDED(IMMDevice_GetId(d, &id)) && id) { add_id(ids, n, id); CoTaskMemFree(id); }
}

/* pid is exe or was started by it, however far back */
static bool belongs_to(const PROCESSENTRY32W* pr, int n, DWORD pid, const wchar_t* exe)
{
    for (int depth = 0; depth < 16 && pid; ++depth) {
        int i = 0;
        while (i < n && pr[i].th32ProcessID != pid) i++;
        if (i == n) return false;
        if (_wcsicmp(pr[i].szExeFile, exe) == 0) return true;
        pid = pr[i].th32ParentProcessID;
    }
    return false;
}

/* The outputs a program plays on now */
static void add_app_devices(IMMDeviceEnumerator* en, const wchar_t* exe, wchar_t (*ids)[256], int* n)
{
    const int cap = 2048;
    IMMDeviceCollection* col = NULL;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W* pr = (PROCESSENTRY32W*)malloc((size_t)cap * sizeof(*pr));
    int np = 0;
    if (pr && snap != INVALID_HANDLE_VALUE) {
        pr[0].dwSize = sizeof(pr[0]);
        for (BOOL ok = Process32FirstW(snap, &pr[0]); ok && np < cap - 1; ok = Process32NextW(snap, &pr[np])) pr[++np].dwSize = sizeof(pr[0]);
    }
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    UINT nd = 0;
    if (np && SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(en, eRender, DEVICE_STATE_ACTIVE, &col)) && col) IMMDeviceCollection_GetCount(col, &nd);
    for (UINT i = 0; i < nd; ++i) {
        IMMDevice* d = NULL;
        IAudioSessionManager2* m = NULL;
        IAudioSessionEnumerator* se = NULL;
        int  ns = 0;
        bool plays = false;
        if (FAILED(IMMDeviceCollection_Item(col, i, &d)) || !d) continue;
        if (SUCCEEDED(IMMDevice_Activate(d, &kIID_SessionMgr2, CLSCTX_ALL, NULL, (void**)&m)) && m &&
            SUCCEEDED(IAudioSessionManager2_GetSessionEnumerator(m, &se)) && se) IAudioSessionEnumerator_GetCount(se, &ns);
        for (int k = 0; k < ns && !plays; ++k) {
            IAudioSessionControl*  c  = NULL;
            IAudioSessionControl2* c2 = NULL;
            DWORD pid = 0;
            if (SUCCEEDED(IAudioSessionEnumerator_GetSession(se, k, &c)) && c &&
                SUCCEEDED(IAudioSessionControl_QueryInterface(c, &kIID_SessionCtl2, (void**)&c2)) && c2) {
                IAudioSessionControl2_GetProcessId(c2, &pid);
                plays = belongs_to(pr, np, pid, exe);
            }
            if (c2) IAudioSessionControl2_Release(c2);
            if (c)  IAudioSessionControl_Release(c);
        }
        if (plays) add_device(d, ids, n);
        if (se) IAudioSessionEnumerator_Release(se);
        if (m)  IAudioSessionManager2_Release(m);
        IMMDevice_Release(d);
    }
    if (col) IMMDeviceCollection_Release(col);
    free(pr);
}

/* The devices the nodes mean now, as the streams find them (rata_wasapi.c). An App node means the
   default output, where programs play unless told otherwise, and the ones its program plays on. */
static int find_devices(IMMDeviceEnumerator* en, const Want* w, int nw, wchar_t (*ids)[256])
{
    int n = 0;
    for (int i = 0; i < nw; ++i) {
        IMMDevice* d = NULL;
        const bool app = w[i].kind == RATA_NODE_APP;
        if (!app && w[i].id[0] && wcscmp(w[i].id, L"SYSTEM_LOOPBACK") != 0 &&
            FAILED(IMMDeviceEnumerator_GetDevice(en, w[i].id, &d))) d = NULL;
        if (!d && FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, w[i].kind == RATA_NODE_INPUT ? eCapture : eRender, eConsole, &d))) d = NULL;
        if (d) { add_device(d, ids, &n); IMMDevice_Release(d); }
        if (app) add_app_devices(en, wcsncmp(w[i].id, L"APP:", 4) == 0 ? w[i].id + 4 : w[i].id, ids, &n);
    }
    return n;
}

/* ids are off; with all, the rest RATA turned off is put back. first: what is held is what a RATA that
   did not get to close left, and may have been turned on since */
static void apply(Policy* p, wchar_t (*ids)[256], int n, bool all, bool first)
{
    bool changed = false;
    for (int i = s_held_n - 1; i >= 0 && all; --i) {
        bool wanted = false;
        for (int k = 0; k < n; ++k) wanted |= wcscmp(ids[k], s_held[i].id) == 0;
        int off = read_off(p, s_held[i].id, NULL);
        if (wanted && !(first && off == 0)) continue;
        /* Not there now: for another time. Already on: someone did it, and that stays */
        if (off < 0 || (off == 1 && !write_off(p, s_held[i].id, false, s_held[i].was_there))) continue;
        s_held[i] = s_held[--s_held_n];
        changed = true;
    }
    if (changed) memory_save();
    for (int k = 0; k < n; ++k) {
        bool there = false;
        if (read_off(p, ids[k], &there) != 0) continue;    /* off already, by RATA or by the user */
        int at = 0;
        while (at < s_held_n && wcscmp(s_held[at].id, ids[k]) != 0) at++;
        if (at < s_held_n) continue;                       /* turned on again in Windows while RATA is open: as the user says */
        if (s_held_n >= MAX_HELD) break;
        wcscpy(s_held[s_held_n].id, ids[k]);
        s_held[s_held_n++].was_there = there;
        bool ok = memory_save() && write_off(p, ids[k], true, true) && read_off(p, ids[k], NULL) == 1;
        if (!ok) { s_held_n--; memory_save(); }
        InterlockedExchange(&s_refused, ok ? 0 : 1);
    }
}

static DWORD WINAPI enhance_proc(LPVOID arg)
{
    (void)arg;
    static Want    w[MAX_WANT];
    static wchar_t ids[MAX_HELD][256];
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    Policy*              p  = NULL;
    IMMDeviceEnumerator* en = NULL;
    memory_load();
    for (bool quit = false, woken = true, first = true; !quit;) {
        EnterCriticalSection(&s_cs);
        quit = s_quit;
        int n = quit ? 0 : s_want_n;
        memcpy(w, s_want, sizeof(w));
        LeaveCriticalSection(&s_cs);
        if (n > 0 || s_held_n > 0) {
            if (!p)  CoCreateInstance(&kCLSID_Policy, NULL, CLSCTX_ALL, &kIID_Policy, (void**)&p);
            if (!en) CoCreateInstance(&kCLSID_Enumerator, NULL, CLSCTX_ALL, &kIID_Enumerator, (void**)&en);
            if (p && en) apply(p, ids, find_devices(en, w, n, ids), woken || quit, first);
            else         InterlockedExchange(&s_refused, 1);
            first = false;
        }
        /* A device may come, or a program start to play on another one */
        if (!quit) woken = WaitForSingleObject(s_wake, n > 0 ? 2000u : INFINITE) == WAIT_OBJECT_0;
    }
    if (en) IMMDeviceEnumerator_Release(en);
    if (p)  p->v->Release(p);
    if (com) CoUninitialize();
    return 0;
}

void rata_enhance_start(const RataAppState* st)
{
    if (s_wake) return;
    InitializeCriticalSection(&s_cs);
    s_quit = false;
    s_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    rata_enhance_sync(st);
    s_thread = s_wake ? CreateThread(NULL, 0, enhance_proc, NULL, 0, NULL) : NULL;
}

void rata_enhance_sync(const RataAppState* st)
{
    static Want w[MAX_WANT];
    int n = 0;
    if (!s_wake) return;
    memset(w, 0, sizeof(w));
    for (int i = 0; i < rata_top.nodes && n < MAX_WANT; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || !nd->enh_off || !rata_node_is_wasapi(nd->kind) || !rata_share_mine(nd->owner)) continue;
        w[n].kind = nd->kind;
        wcsncpy(w[n++].id, nd->dev_id, 255);
    }
    EnterCriticalSection(&s_cs);
    const bool same = n == s_want_n && memcmp(w, s_want, sizeof(w)) == 0;
    if (!same) { memcpy(s_want, w, sizeof(w)); s_want_n = n; }
    LeaveCriticalSection(&s_cs);
    if (!same) SetEvent(s_wake);
}

void rata_enhance_stop(void)
{
    if (!s_thread) return;
    EnterCriticalSection(&s_cs);
    s_quit = true;
    LeaveCriticalSection(&s_cs);
    SetEvent(s_wake);
    if (WaitForSingleObject(s_thread, 5000) != WAIT_OBJECT_0) return;   /* the audio service hangs: the file remembers */
    CloseHandle(s_thread);
    CloseHandle(s_wake);
    s_thread = s_wake = NULL;
    DeleteCriticalSection(&s_cs);
}

bool rata_enhance_refused(void) { return s_refused != 0; }
