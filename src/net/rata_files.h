#ifndef RATA_FILES_H
#define RATA_FILES_H

/* The files a shared map uses (images, LUTs, MIDI), on every computer that needs them.

   Nodes only carry the path. Who does not have that file asks whoever does, and keeps a copy of it in
   %APPDATA%\RATA\shared, by the path and whose it is; the copy stays when its owner leaves. Only files the map
   refers to are given, only of these kinds. Sounds and videos are not copied: their computer plays them.
   Everything here is for the thread of the window, but rata_files_here. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include "common/rata_types.h"
#include "net/rata_share.h"

#define RATA_FILES_MSG 80                  /* the first of the types of rata_share_send it uses */

/* Where the file of a path can be read: the path itself if it is there, else its copy (or where it will be).
   owner: whose image it is; all 0: whoever has it. Any thread */
const wchar_t* rata_files_here(const wchar_t* path, RataOwner owner, wchar_t buf[260]);

/* Asks for what is missing, and now and then whether an image changed. Often is fine */
void rata_files_sync(RataShare* sh, const RataAppState* st);
/* A message of its types. True: a file has just arrived, whatever uses it has to look again */
bool rata_files_msg(RataShare* sh, const RataAppState* st, int from, uint8_t type, const uint8_t* data, uint32_t len);
void rata_files_end(void);

#endif
