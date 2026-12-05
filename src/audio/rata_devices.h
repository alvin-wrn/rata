#ifndef RATA_DEVICES_H
#define RATA_DEVICES_H

#include "common/rata_types.h"
#include <windows.h>

typedef struct RataDeviceWatcher RataDeviceWatcher;

void rata_devices_enum(RataDeviceList* out);
void rata_devices_enum_apps(RataDeviceList* out);
void rata_devices_enum_screens(RataDeviceList* out);
uint32_t rata_devices_find_root_pid(const wchar_t* exe_name);
RataDeviceWatcher* rata_devices_watch_start(HWND notify_hwnd, UINT notify_msg);
void rata_devices_watch_stop(RataDeviceWatcher* w);

#endif
