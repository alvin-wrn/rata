#ifndef RATA_WEBP_H
#define RATA_WEBP_H

#include <stdint.h>
#include <stdbool.h>
#include <wchar.h>

#define RATA_WEBP_MAX_SIDE 16384

/* A picture (0x00RRGGBB, top row first, the upper byte is ignored) as a lossless WebP file.
   False: nothing is left on disk. Any thread. */
bool rata_webp_write(const wchar_t* path, const uint32_t* px, int w, int h);

#endif
