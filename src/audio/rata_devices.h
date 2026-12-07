#ifndef RATA_DEVICES_H
#define RATA_DEVICES_H

#include "common/rata_types.h"
#include <windows.h>

typedef struct RataDeviceWatcher RataDeviceWatcher;

void rata_devices_enum(RataDeviceList* out);
void rata_devices_enum_apps(RataDeviceList* out);
void rata_devices_enum_screens(RataDeviceList* out);
/* Process ids of n programs (the root of each one's process tree, 0 = not running), from one look
   at the running processes. Slow: never from the audio thread. */
void rata_devices_find_root_pids(const wchar_t* const* exe_names, int n, uint32_t* out_pids);
RataDeviceWatcher* rata_devices_watch_start(HWND notify_hwnd, UINT notify_msg);
void rata_devices_watch_stop(RataDeviceWatcher* w);

#endif
