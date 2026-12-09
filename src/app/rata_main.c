#include "common/rata_types.h"
#include "common/rata_config.h"
#include "common/rata_asio_reg.h"
#include "net/rata_share.h"
#include "audio/rata_devices.h"
#include "stream/rata_videnc.h"
#include "vcam/rata_vcam.h"
#include "video/rata_stream.h"
#include "ui/rata_window.h"

#include <windows.h>
#include <objbase.h>
#include <ole2.h>
#include <shellapi.h>
#include <stdlib.h>
#include <string.h>

static void enable_dpi_awareness(void) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    typedef BOOL (WINAPI *PFN_SetProcessDPIAware)(void);
    PFN_SetProcessDPIAware fn = (PFN_SetProcessDPIAware)(void*)GetProcAddress(u32, "SetProcessDPIAware");
    if (fn) fn();
}

static void wide_to_utf8(const wchar_t* w, char* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = '\0';
    if (!w) return;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL);
}

static int handle_cli_args(void) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return -1;

    int rc = -1;
    if (argc >= 4 && wcscmp(argv[1], L"--reg-bus") == 0) {
        uint32_t id = (uint32_t)_wtoi(argv[2]);
        char name[96];
        wide_to_utf8(argv[3], name, sizeof(name));
        rc = rata_asio_reg_direct(id, name) ? 0 : 1;
    } else if (argc >= 4 && wcscmp(argv[1], L"--unreg-bus") == 0) {
        uint32_t id = (uint32_t)_wtoi(argv[2]);
        char name[96];
        wide_to_utf8(argv[3], name, sizeof(name));
        rc = rata_asio_unreg_direct(id, name) ? 0 : 1;
    } else if (argc >= 5 && wcscmp(argv[1], L"--rename-bus") == 0) {
        uint32_t id = (uint32_t)_wtoi(argv[2]);
        char old_n[96], new_n[96];
        wide_to_utf8(argv[3], old_n, sizeof(old_n));
        wide_to_utf8(argv[4], new_n, sizeof(new_n));
        bool ok = rata_asio_unreg_direct(id, old_n) && rata_asio_reg_direct(id, new_n);
        rc = ok ? 0 : 1;
    } else if (argc >= 3 && (wcscmp(argv[1], L"--reg-cam") == 0 || wcscmp(argv[1], L"--unreg-cam") == 0)) {
        /* Virtual cameras of Stream nodes: --reg-cam / --unreg-cam id [id...] */
        uint32_t ids[64];
        int n = 0;
        for (int i = 2; i < argc && n < 64; ++i) {
            long v = wcstol(argv[i], NULL, 10);
            if (v > 0 && v <= 0xFFFF) ids[n++] = (uint32_t)v;
        }
        bool reg = wcscmp(argv[1], L"--reg-cam") == 0;
        rc = (n > 0 && (reg ? rata_vcam_reg_direct(ids, n) : rata_vcam_unreg_direct(ids, n))) ? 0 : 1;
    } else if (argc >= 4 && wcscmp(argv[1], L"--probe-encoder") == 0) {
        rc = rata_video_probe((uint32_t)_wtoi(argv[2]), _wtoi(argv[3]) != 0) ? 0 : 1;
    }

    LocalFree(argv);
    return rc;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)pCmdLine;

    int cli = handle_cli_args();
    if (cli >= 0) return cli;

    /* One RATA per user unless they want several, each with its settings file. Otherwise a second start
       brings the first window up. */
    HANDLE one = CreateMutexW(NULL, FALSE, L"Local\\RataSingleInstance");
    DWORD got = one ? WaitForSingleObject(one, 0) : WAIT_OBJECT_0;
    if (got == WAIT_TIMEOUT && rata_config_several()) {
        for (int n = 2; n <= 16; ++n) {
            wchar_t name[48];
            swprintf(name, 48, L"Local\\RataInstance%d", n);
            HANDLE h = CreateMutexW(NULL, FALSE, name);
            DWORD  r = h ? WaitForSingleObject(h, 0) : WAIT_TIMEOUT;
            if (r == WAIT_TIMEOUT) { if (h) CloseHandle(h); continue; }
            CloseHandle(one);
            one = h;
            got = r;
            rata_config_set_instance(n);
            break;
        }
    }
    for (int t = 0; t < 600 && got == WAIT_TIMEOUT; ++t) {
        HWND w = FindWindowW(L"RataMainWndClass", NULL);
        if (w && IsWindowVisible(w)) {
            if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
            SetForegroundWindow(w);
            CloseHandle(one);
            return 0;
        }
        got = WaitForSingleObject(one, 100);   /* no window: it is starting, or finishing its files before it goes */
    }

    enable_dpi_awareness();
    OleInitialize(NULL);

    /* Several hundred KB: not on the stack */
    RataAppState* app = (RataAppState*)calloc(1, sizeof(RataAppState));
    if (!app) return 1;
    rata_config_load(app);
    rata_asio_sync_registry(app, rata_share_mine);
    rata_stream_sync_cameras(app);

    int rc = rata_run_app(app, hInstance, nCmdShow);
    rata_config_save(app);
    rata_config_flush(app, true);
    OleUninitialize();
    free(app);
    if (one) {
        if (got != WAIT_TIMEOUT) ReleaseMutex(one);
        CloseHandle(one);
    }
    return rc;
}
