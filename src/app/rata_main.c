#include "common/rata_types.h"
#include "common/rata_config.h"
#include "common/rata_asio_reg.h"
#include "audio/rata_devices.h"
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
    }

    LocalFree(argv);
    return rc;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)pCmdLine;

    int cli = handle_cli_args();
    if (cli >= 0) return cli;

    enable_dpi_awareness();
    OleInitialize(NULL);

    RataAppState app;
    memset(&app, 0, sizeof(app));
    rata_config_load(&app);
    rata_asio_sync_registry(&app);

    int rc = rata_run_app(&app, hInstance, nCmdShow);
    rata_config_save(&app);
    OleUninitialize();
    return rc;
}
