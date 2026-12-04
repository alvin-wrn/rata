#ifndef RATA_DEVICES_H
#define RATA_DEVICES_H

#include "common/rata_types.h"
#include <windows.h>

typedef struct RataDeviceWatcher RataDeviceWatcher;

void rata_devices_enum(RataDeviceList* out);
RataDeviceWatcher* rata_devices_watch_start(HWND notify_hwnd, UINT notify_msg);
void rata_devices_watch_stop(RataDeviceWatcher* w);

#endif
