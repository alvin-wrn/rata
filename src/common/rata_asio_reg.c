#include "common/rata_asio_reg.h"
#include "common/rata_asio_ipc.h"

#include <shellapi.h>
#include <stdio.h>
#include <string.h>

void rata_asio_format_clsid(uint32_t bus_id, wchar_t* out, size_t cap) {
    if (!out || cap == 0) return;
    swprintf(out, cap, L"{9F4C2100-%04X-4E92-A6F0-81C3E5094B12}", (unsigned)(bus_id & 0xFFFFu));
}

static void get_dll_paths(wchar_t* out64, wchar_t* out32, size_t cap) {
    /* The folder of the module this code is in: rata.exe, or the driver itself under regsvr32 */
    static const int anchor = 0;
    HMODULE self = NULL;
    wchar_t exe[MAX_PATH] = L"";
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(const void*)&anchor, &self);
    GetModuleFileNameW(self, exe, MAX_PATH);
    wchar_t* slash = wcsrchr(exe, L'\\');
    if (slash) *slash = L'\0';
    swprintf(out64, cap, L"%ls\\RataAsio64.dll", exe);
    swprintf(out32, cap, L"%ls\\RataAsio32.dll", exe);
}

static void utf8_to_wide(const char* u8, wchar_t* out, int cap) {
    if (!out || cap <= 0) return;
    out[0] = L'\0';
    if (!u8 || !u8[0]) return;
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, out, cap);
}

/* Whose is SOFTWARE\ASIO\<name>: 0 nobody's, 1 this bus's, 2 another driver's */
static int name_owner(const wchar_t* clsid, const wchar_t* bus_name, REGSAM wow_flag) {
    wchar_t key[160], cur[64] = L"";
    swprintf(key, 160, L"SOFTWARE\\ASIO\\%ls", bus_name);
    HKEY hk = NULL;
    LSTATUS st = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ | wow_flag, &hk);
    if (st == ERROR_FILE_NOT_FOUND || st == ERROR_PATH_NOT_FOUND) return 0;
    if (st != ERROR_SUCCESS) return 2;
    DWORD sz = sizeof(cur) - sizeof(wchar_t), tp = 0;
    st = RegQueryValueExW(hk, L"CLSID", NULL, &tp, (BYTE*)cur, &sz);
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS && tp == REG_SZ && _wcsicmp(cur, clsid) == 0) ? 1 : 2;
}

static bool name_chars_ok(const char* name) {
    if (!name || !name[0]) return false;
    for (const char* p = name; *p; ++p) {
        if (*p == '\\' || *p == '"' || (unsigned char)*p < 0x20u) return false;
    }
    return true;
}

bool rata_asio_name_ok(uint32_t bus_id, const char* name) {
    if (!name_chars_ok(name)) return false;
    wchar_t clsid[64], wname[96];
    rata_asio_format_clsid(bus_id, clsid, 64);
    utf8_to_wide(name, wname, 96);
    return wname[0] && name_owner(clsid, wname, KEY_WOW64_64KEY) != 2 && name_owner(clsid, wname, KEY_WOW64_32KEY) != 2;
}

static bool reg_one_arch(const wchar_t* clsid, const wchar_t* bus_name, const wchar_t* dll_path, REGSAM wow_flag) {
    wchar_t key_clsid[160], key_inproc[192], key_asio[160];
    swprintf(key_clsid,  160, L"SOFTWARE\\Classes\\CLSID\\%ls", clsid);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", clsid);
    swprintf(key_asio,   160, L"SOFTWARE\\ASIO\\%ls", bus_name);

    HKEY hk = NULL;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_clsid, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return false;
    }
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)bus_name, (DWORD)((wcslen(bus_name) + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_inproc, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return false;
    }
    RegSetValueExW(hk, NULL, 0, REG_SZ, (const BYTE*)dll_path, (DWORD)((wcslen(dll_path) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"ThreadingModel", 0, REG_SZ, (const BYTE*)L"Apartment", sizeof(L"Apartment"));
    RegCloseKey(hk);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_asio, 0, NULL, 0, KEY_WRITE | wow_flag, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return false;
    }
    RegSetValueExW(hk, L"CLSID",       0, REG_SZ, (const BYTE*)clsid,    (DWORD)((wcslen(clsid) + 1) * sizeof(wchar_t)));
    RegSetValueExW(hk, L"Description", 0, REG_SZ, (const BYTE*)bus_name, (DWORD)((wcslen(bus_name) + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);
    return true;
}

static bool unreg_one_arch(const wchar_t* clsid, const wchar_t* bus_name, REGSAM wow_flag) {
    wchar_t key_clsid[160], key_inproc[192], key_asio[160];
    swprintf(key_clsid,  160, L"SOFTWARE\\Classes\\CLSID\\%ls", clsid);
    swprintf(key_inproc, 192, L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", clsid);
    swprintf(key_asio,   160, L"SOFTWARE\\ASIO\\%ls", bus_name);

    /* Only the entry that points to this bus: another driver may have the same name */
    LSTATUS s1 = name_owner(clsid, bus_name, wow_flag) == 1 ? RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_asio, wow_flag, 0) : ERROR_SUCCESS;
    LSTATUS s2 = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_inproc, wow_flag, 0);
    LSTATUS s3 = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key_clsid,  wow_flag, 0);
    return (s1 != ERROR_ACCESS_DENIED && s2 != ERROR_ACCESS_DENIED && s3 != ERROR_ACCESS_DENIED);
}

bool rata_asio_reg_direct(uint32_t bus_id, const char* bus_name) {
    if (!rata_asio_name_ok(bus_id, bus_name)) return false;
    wchar_t clsid[64], wname[96], d64[MAX_PATH], d32[MAX_PATH];
    rata_asio_format_clsid(bus_id, clsid, 64);
    utf8_to_wide(bus_name, wname, 96);
    get_dll_paths(d64, d32, MAX_PATH);
    bool ok64 = reg_one_arch(clsid, wname, d64, KEY_WOW64_64KEY);
    bool ok32 = reg_one_arch(clsid, wname, d32, KEY_WOW64_32KEY);
    return ok64 && ok32;
}

bool rata_asio_unreg_direct(uint32_t bus_id, const char* bus_name) {
    if (!bus_name || !bus_name[0]) return false;
    wchar_t clsid[64], wname[96];
    rata_asio_format_clsid(bus_id, clsid, 64);
    utf8_to_wide(bus_name, wname, 96);
    bool ok64 = unreg_one_arch(clsid, wname, KEY_WOW64_64KEY);
    bool ok32 = unreg_one_arch(clsid, wname, KEY_WOW64_32KEY);
    return ok64 && ok32;
}

bool rata_asio_is_bus_registered(const RataBus* bus) {
    if (!bus || !bus->used || !bus->name[0]) return false;
    wchar_t clsid[64], wname[96], key_asio[160];
    rata_asio_format_clsid(bus->id, clsid, 64);
    utf8_to_wide(bus->name, wname, 96);
    swprintf(key_asio, 160, L"SOFTWARE\\ASIO\\%ls", wname);

    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_asio, 0, KEY_READ | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t reg_clsid[64] = L"";
    DWORD sz = sizeof(reg_clsid), tp = 0;
    LSTATUS st = RegQueryValueExW(hk, L"CLSID", NULL, &tp, (BYTE*)reg_clsid, &sz);
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS && _wcsicmp(reg_clsid, clsid) == 0);
}

void rata_asio_sync_registry(RataAppState* st, bool (*mine)(RataOwner)) {
    if (!st) return;
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        if (!st->buses[i].used || !mine(st->buses[i].owner)) continue;
        st->buses[i].registered = rata_asio_is_bus_registered(&st->buses[i]);
    }
}

static void restore_foreground(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);

    HWND fg = GetForegroundWindow();
    if (fg == hwnd) {
        BringWindowToTop(hwnd);
        return;
    }

    DWORD cur_tid = GetCurrentThreadId();
    DWORD fg_tid  = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    bool attached = false;
    if (fg_tid && fg_tid != cur_tid) {
        attached = (AttachThreadInput(cur_tid, fg_tid, TRUE) != 0);
    }
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    SetFocus(hwnd);
    if (attached) {
        AttachThreadInput(cur_tid, fg_tid, FALSE);
    }

    if (GetForegroundWindow() != hwnd) {
        bool was_topmost = (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        if (!was_topmost) {
            SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        }
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
    }
}

bool rata_run_elevated_self(HWND parent_hwnd, const wchar_t* params) {
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(NULL, exe, MAX_PATH);

    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof(sei));
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd         = parent_hwnd;
    sei.lpVerb       = L"runas";
    sei.lpFile       = exe;
    sei.lpParameters = params;
    sei.nShow        = SW_HIDE;

    if (!ShellExecuteExW(&sei)) {
        restore_foreground(parent_hwnd);
        return false;
    }
    bool ok = false;
    if (sei.hProcess) {
        DWORD start_tick = GetTickCount();
        bool quit_seen = false;
        for (;;) {
            MSG msg;
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    PostQuitMessage((int)msg.wParam);
                    quit_seen = true;
                    break;
                }
                if ((msg.message >= WM_MOUSEFIRST && msg.message <= WM_MOUSELAST) ||
                    (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST)) {
                    continue;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (quit_seen) break;
            if (WaitForSingleObject(sei.hProcess, 0) == WAIT_OBJECT_0) break;
            DWORD elapsed = GetTickCount() - start_tick;
            if (elapsed >= 15000u) break;
            DWORD rem = 15000u - elapsed;
            DWORD w = MsgWaitForMultipleObjects(1, &sei.hProcess, FALSE, rem, QS_ALLINPUT);
            if (w == WAIT_OBJECT_0 || w == WAIT_FAILED) break;
        }
        DWORD code = 1;
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
        ok = (code == 0);
    }
    restore_foreground(parent_hwnd);
    return ok;
}

bool rata_asio_register_bus(HWND parent_hwnd, const RataBus* bus) {
    if (!bus || !bus->used || !rata_asio_name_ok(bus->id, bus->name)) return false;
    if (rata_asio_reg_direct(bus->id, bus->name)) return true;

    wchar_t wname[96], params[256];
    utf8_to_wide(bus->name, wname, 96);
    swprintf(params, 256, L"--reg-bus %u \"%ls\"", (unsigned)bus->id, wname);
    rata_run_elevated_self(parent_hwnd, params);
    return rata_asio_is_bus_registered(bus);
}

bool rata_asio_unregister_bus(HWND parent_hwnd, const RataBus* bus) {
    if (!bus || !bus->used) return false;
    if (rata_asio_unreg_direct(bus->id, bus->name)) {
        rata_shm_card_drop(bus->id);
        return true;
    }
    wchar_t wname[96], params[256];
    utf8_to_wide(bus->name, wname, 96);
    swprintf(params, 256, L"--unreg-bus %u \"%ls\"", (unsigned)bus->id, wname);
    rata_run_elevated_self(parent_hwnd, params);
    if (rata_asio_is_bus_registered(bus)) return false;
    rata_shm_card_drop(bus->id);
    return true;
}

bool rata_asio_rename_bus(HWND parent_hwnd, uint32_t bus_id, const char* old_name, const char* new_name) {
    if (!old_name || !rata_asio_name_ok(bus_id, new_name)) return false;   /* before the old entry goes */
    RataBus probe;
    memset(&probe, 0, sizeof(probe));
    probe.used = true;
    probe.id   = bus_id;
    snprintf(probe.name, sizeof(probe.name), "%s", new_name);

    if (rata_asio_unreg_direct(bus_id, old_name) && rata_asio_reg_direct(bus_id, new_name)) {
        return true;
    }

    wchar_t wold[96], wnew[96], params[384];
    utf8_to_wide(old_name, wold, 96);
    utf8_to_wide(new_name, wnew, 96);
    swprintf(params, 384, L"--rename-bus %u \"%ls\" \"%ls\"", (unsigned)bus_id, wold, wnew);
    rata_run_elevated_self(parent_hwnd, params);
    return rata_asio_is_bus_registered(&probe);
}
