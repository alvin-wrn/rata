#ifndef RATA_SHOT_H
#define RATA_SHOT_H

#include "ui/rata_draw.h"

/* A drawn surface saved as a picture while the program goes on. */
typedef struct RataShot RataShot;

typedef enum RataShotFormat {
    RATA_SHOT_PNG = 0,      /* lossless */
    RATA_SHOT_JPEG,         /* quality 100, 4:4:4 */
    RATA_SHOT_WEBP,         /* lossless */
    RATA_SHOT_FORMATS
} RataShotFormat;

/* Takes the surface over, also when it fails (NULL). msg is posted to hwnd when the file is done. */
RataShot* rata_shot_save(RataSurface* s, RataShotFormat fmt, const wchar_t* path, HWND hwnd, UINT msg);
/* Waits for it and frees it; false: not saved, and there is no file. UI thread. */
bool      rata_shot_finish(RataShot* j);

#endif
