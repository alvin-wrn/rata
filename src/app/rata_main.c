#include "common/rata_types.h"
#include "common/rata_config.h"
#include "ui/rata_window.h"

#include <windows.h>
#include <string.h>

static void enable_dpi_awareness(void) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (!u32) return;
    typedef BOOL (WINAPI *PFN_SetProcessDPIAware)(void);
    PFN_SetProcessDPIAware fn = (PFN_SetProcessDPIAware)(void*)GetProcAddress(u32, "SetProcessDPIAware");
    if (fn) fn();
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)pCmdLine;

    enable_dpi_awareness();

    RataAppState app;
    memset(&app, 0, sizeof(app));
    rata_config_load(&app.cfg);

    int rc = rata_run_app(&app, hInstance, nCmdShow);
    rata_config_save(&app.cfg);
    return rc;
}
