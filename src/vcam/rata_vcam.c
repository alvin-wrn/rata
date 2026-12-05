#define COBJMACROS
#include "vcam/rata_vcam.h"
#include "vcam/rata_vcam_shared.h"

#include <mfapi.h>
#include <mfidl.h>
#include <sddl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* IMFVirtualCamera (mfvirtualcamera.h is not in the toolchain): IUnknown, IMFAttributes
   (30 methods), then its own methods. IID and slot order checked at run time against
   mfsensorgroup.dll (QueryInterface succeeds; Stop after Shutdown gives MF_E_SHUTDOWN). */
static const GUID kIidVirtualCamera = { 0x1C08A864, 0xEF6C, 0x4C75, { 0xAF, 0x59, 0x5F, 0x2D, 0x68, 0xDA, 0x95, 0x63 } };

typedef struct VCam { void** vt; } VCam;
#define VC_SLOT_START    (3 + 30 + 3)
#define VC_SLOT_STOP     (3 + 30 + 4)
#define VC_SLOT_REMOVE   (3 + 30 + 5)
#define VC_SLOT_SHUTDOWN (3 + 30 + 10)
typedef HRESULT (STDMETHODCALLTYPE *VcStartFn)(VCam*, IMFAsyncCallback*);
typedef HRESULT (STDMETHODCALLTYPE *VcNoArgFn)(VCam*);
typedef ULONG   (STDMETHODCALLTYPE *VcReleaseFn)(VCam*);
typedef HRESULT (WINAPI *CreateVcFn)(int type, int lifetime, int access, LPCWSTR name, LPCWSTR source_id,
                                     const GUID* categories, ULONG category_count, VCam** out);

struct RataVcam {
    HANDLE          map;
    RataVcamHeader* hdr;
    BYTE*           slots;
    VCam*           cam;
    HMODULE         sensor_dll;
    int64_t         frames;
};

static CreateVcFn load_create(HMODULE* out_mod) {
    HMODULE m = LoadLibraryExW(L"mfsensorgroup.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (out_mod) *out_mod = m;
    return m ? (CreateVcFn)(void*)GetProcAddress(m, "MFCreateVirtualCamera") : NULL;
}

bool rata_vcam_api_available(void) {
    HMODULE m = NULL;
    bool ok = load_create(&m) != NULL;
    if (m) FreeLibrary(m);
    return ok;
}

void rata_vcam_dll_path(wchar_t* path, size_t cap) {
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) { if (cap) path[0] = L'\0'; return; }
    wchar_t* sl = wcsrchr(exe, L'\\');
    if (sl) sl[1] = L'\0';
    swprintf(path, cap, L"%lsRataCam64.dll", exe);
}

bool rata_vcam_source_registered(wchar_t* path, size_t cap) {
    if (path && cap) path[0] = L'\0';
    wchar_t key[128], val[MAX_PATH] = L"";
    swprintf(key, 128, L"Software\\Classes\\CLSID\\%ls\\InprocServer32", RATA_VCAM_CLSID_STR);
    DWORD sz = sizeof(val);
    LONG e = RegGetValueW(HKEY_LOCAL_MACHINE, key, NULL, RRF_RT_REG_SZ, NULL, val, &sz);
    if (e != ERROR_SUCCESS) return false;
    if (path && cap) { wcsncpy(path, val, cap - 1); path[cap - 1] = L'\0'; }
    return GetFileAttributesW(val) != INVALID_FILE_ATTRIBUTES;
}

bool rata_vcam_install(HWND owner, bool uninstall) {
    wchar_t dll[MAX_PATH], args[MAX_PATH + 16], sys[MAX_PATH], exe[MAX_PATH];
    rata_vcam_dll_path(dll, MAX_PATH);
    if (!uninstall && GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES) return false;
    GetSystemDirectoryW(sys, MAX_PATH);
    swprintf(exe, MAX_PATH, L"%ls\\regsvr32.exe", sys);
    swprintf(args, MAX_PATH + 16, uninstall ? L"/s /u \"%ls\"" : L"/s \"%ls\"", dll);
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof(sei));
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.hwnd         = owner;
    sei.lpVerb       = L"runas";
    sei.lpFile       = exe;
    sei.lpParameters = args;
    sei.nShow        = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return false;   /* declined */
    WaitForSingleObject(sei.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    bool reg = rata_vcam_source_registered(NULL, 0);
    return code == 0 && (uninstall ? !reg : reg);
}

RataVcam* rata_vcam_open(uint32_t w, uint32_t h, uint32_t fps_num, uint32_t fps_den, bool with_camera,
                         char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    w &= ~1u; h &= ~1u;
    if (w < 64 || h < 64 || w > RATA_VCAM_MAX_W || h > RATA_VCAM_MAX_H) {
        snprintf(err, err_cap, "Camera size %ux%u is not supported", (unsigned)w, (unsigned)h);
        return NULL;
    }
    RataVcam* v = (RataVcam*)calloc(1, sizeof(RataVcam));
    if (!v) return NULL;
    uint32_t frame = w * h * 3u / 2u;
    uint32_t stride = (frame + 4095u) & ~4095u;
    uint64_t total = (uint64_t)RATA_VCAM_HEADER_SIZE + (uint64_t)stride * RATA_VCAM_SLOTS;

    /* Owner: full; Frame Server (LocalService) and its monitor (SYSTEM): read + write
       (the source writes its counters back) */
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, FALSE };
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)(A;;GRGW;;;LS)(A;;GRGW;;;SY)",
                                                         SDDL_REVISION_1, &sa.lpSecurityDescriptor, NULL);
    wchar_t name[64];
    swprintf(name, 64, L"Local\\%ls", RATA_VCAM_SECTION);
    v->map = CreateFileMappingW(INVALID_HANDLE_VALUE, sa.lpSecurityDescriptor ? &sa : NULL, PAGE_READWRITE,
                                (DWORD)(total >> 32), (DWORD)total, name);
    DWORD gle = GetLastError();
    if (sa.lpSecurityDescriptor) LocalFree(sa.lpSecurityDescriptor);
    if (!v->map || gle == ERROR_ALREADY_EXISTS) {
        snprintf(err, err_cap, gle == ERROR_ALREADY_EXISTS ? "The camera is already in use by another Stream node"
                                                           : "Cannot create the camera buffer (error %lu)", (unsigned long)gle);
        if (v->map) CloseHandle(v->map);
        free(v);
        return NULL;
    }
    v->hdr = (RataVcamHeader*)MapViewOfFile(v->map, FILE_MAP_WRITE, 0, 0, 0);
    if (!v->hdr) {
        snprintf(err, err_cap, "Cannot map the camera buffer");
        CloseHandle(v->map);
        free(v);
        return NULL;
    }
    v->slots = (BYTE*)v->hdr + RATA_VCAM_HEADER_SIZE;
    RataVcamHeader* hd = v->hdr;
    hd->version     = RATA_VCAM_VERSION;
    hd->width       = w;
    hd->height      = h;
    hd->fps_num     = fps_num ? fps_num : 30u;
    hd->fps_den     = fps_den ? fps_den : 1u;
    hd->frame_bytes = frame;
    hd->slot_stride = stride;
    hd->writer_pid  = GetCurrentProcessId();
    hd->latest      = 0;
    /* Black until the first frame */
    for (int i = 0; i < RATA_VCAM_SLOTS; ++i) {
        memset(v->slots + (size_t)i * stride, 16, (size_t)w * h);
        memset(v->slots + (size_t)i * stride + (size_t)w * h, 128, (size_t)w * h / 2);
    }
    hd->active = 1;
    MemoryBarrier();
    hd->magic = RATA_VCAM_MAGIC;   /* last: readers check it first */

    if (with_camera) {
        CreateVcFn create = load_create(&v->sensor_dll);
        HRESULT hr = create ? create(0 /* SoftwareCameraSource */, 0 /* Session */, 0 /* CurrentUser */,
                                     RATA_VCAM_NAME, RATA_VCAM_CLSID_STR, NULL, 0, &v->cam)
                            : E_NOTIMPL;
        if (SUCCEEDED(hr)) {
            /* The object must really be an IMFVirtualCamera before slots are called by index */
            IUnknown* chk = NULL;
            hr = IUnknown_QueryInterface((IUnknown*)v->cam, &kIidVirtualCamera, (void**)&chk);
            if (chk) IUnknown_Release(chk);
        }
        if (SUCCEEDED(hr)) hr = ((VcStartFn)v->cam->vt[VC_SLOT_START])(v->cam, NULL);
        if (FAILED(hr)) {
            snprintf(err, err_cap, create ? "Windows refused the virtual camera (0x%08lX)" : "The virtual camera needs Windows 11",
                     (unsigned long)hr);
            rata_vcam_close(v);
            return NULL;
        }
    }
    return v;
}

void rata_vcam_push(RataVcam* v, const uint8_t* nv12, uint32_t pitch) {
    if (!v || !v->hdr || !nv12) return;
    RataVcamHeader* hd = v->hdr;
    uint32_t w = hd->width, h = hd->height;
    if (pitch < w) return;
    int slot = (hd->latest + 1) % RATA_VCAM_SLOTS;
    BYTE* dst = v->slots + (size_t)slot * hd->slot_stride;
    hd->slot_seq[slot] = 0;            /* being written */
    MemoryBarrier();
    if (pitch == w) {
        memcpy(dst, nv12, (size_t)w * h * 3u / 2u);
    } else {
        for (uint32_t y = 0; y < h * 3u / 2u; ++y) memcpy(dst + (size_t)y * w, nv12 + (size_t)y * pitch, w);
    }
    int64_t seq = ++v->frames;
    MemoryBarrier();
    hd->slot_seq[slot] = seq;
    hd->latest         = slot;
    hd->writer_tick    = (int64_t)GetTickCount64();
    MemoryBarrier();
    hd->seq = seq;
}

void rata_vcam_get_stats(RataVcam* v, RataVcamStats* out) {
    memset(out, 0, sizeof(*out));
    if (!v || !v->hdr) return;
    out->camera_on      = v->cam != NULL;
    out->streaming      = v->hdr->streaming != 0;
    out->frames_written = v->frames;
    out->requests       = v->hdr->src_requests;
    out->delivered      = v->hdr->src_delivered;
    out->repeats        = v->hdr->src_repeats;
    out->source_hr      = v->hdr->src_last_hr;
}

void rata_vcam_close(RataVcam* v) {
    if (!v) return;
    if (v->hdr) {
        v->hdr->active = 0;
        MemoryBarrier();
    }
    if (v->cam) {
        ((VcNoArgFn)v->cam->vt[VC_SLOT_REMOVE])(v->cam);
        ((VcNoArgFn)v->cam->vt[VC_SLOT_SHUTDOWN])(v->cam);
        ((VcReleaseFn)v->cam->vt[2])(v->cam);
        v->cam = NULL;
    }
    if (v->sensor_dll) FreeLibrary(v->sensor_dll);
    if (v->hdr) UnmapViewOfFile(v->hdr);
    if (v->map) CloseHandle(v->map);
    free(v);
}
