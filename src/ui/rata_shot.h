#ifndef RATA_SHOT_H
#define RATA_SHOT_H

#include "ui/rata_draw.h"
#include "media/rata_image.h"

/* A drawn surface saved as a picture while the program goes on. */
typedef struct RataShot RataShot;

/* In any format, at its best. Takes the surface over, also when it fails (NULL). msg is posted to hwnd when the file is done. */
RataShot* rata_shot_save(RataSurface* s, RataImageFormat fmt, const wchar_t* path, HWND hwnd, UINT msg);
/* Waits for it and frees it; false: not saved, and there is no file. UI thread. */
bool      rata_shot_finish(RataShot* j);

#endif
