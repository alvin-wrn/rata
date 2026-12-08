#ifndef RATA_ASIO_REG_H
#define RATA_ASIO_REG_H

#include "common/rata_types.h"
#include <windows.h>

void rata_asio_format_clsid(uint32_t bus_id, wchar_t* out, size_t cap);
bool rata_asio_is_bus_registered(const RataBus* bus);
/* mine: is that bus of this computer (rata_share_mine) */
void rata_asio_sync_registry(RataAppState* st, bool (*mine)(RataOwner));

/* True when the bus can have that name in the list ASIO programs read: not empty, without \ " or
   control characters, and not the name of another driver (or of another bus). */
bool rata_asio_name_ok(uint32_t bus_id, const char* name);

/* Registers / unregisters / renames in Windows Registry (auto-elevates via UAC if needed). */
bool rata_asio_register_bus(HWND parent_hwnd, const RataBus* bus);
bool rata_asio_unregister_bus(HWND parent_hwnd, const RataBus* bus);
bool rata_asio_rename_bus(HWND parent_hwnd, uint32_t bus_id, const char* old_name, const char* new_name);

/* Runs this rata.exe elevated (one UAC prompt) with `params` and waits up to 15 s, keeping
   the window painted. True when the elevated run exited with 0. Also used for the cameras. */
bool rata_run_elevated_self(HWND parent_hwnd, const wchar_t* params);

/* Direct non-elevated/worker entrypoints used when running elevated via CLI */
bool rata_asio_reg_direct(uint32_t bus_id, const char* bus_name);
bool rata_asio_unreg_direct(uint32_t bus_id, const char* bus_name);

#endif
