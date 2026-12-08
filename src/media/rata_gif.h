#ifndef RATA_GIF_H
#define RATA_GIF_H

/* Animated GIF (89a) encoder.

   Only what changed since a pixel was last written is stored, cropped to its rectangle; the rest is
   transparent. Each picture gets the colors that fit it best (or the ones of the first picture, when
   they are as good): exact when there are few enough, otherwise clusters in a perceptual color space.
   Below quality 100 small differences in time are left out and the LZW may take a color that is close.
   Every picture is a job of its own for the worker threads, written in order.

   GIF counts time in 1/100 s and viewers slow down pictures shorter than 2 of them: pictures that come
   faster than 50 per second are left out. */

#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

typedef enum RataGifDither {
    RATA_GIF_DITHER_NONE = 0,
    RATA_GIF_DITHER_PATTERN,        /* fixed pattern: smaller files */
    RATA_GIF_DITHER_DIFFUSION,      /* error diffusion: smoothest */
    RATA_GIF_DITHER_COUNT
} RataGifDither;

typedef struct RataGifOpts {
    int  w, h;
    int  colors;                    /* 2..256 in each picture */
    int  dither;                    /* RataGifDither */
    int  quality;                   /* 1..100, 100 = nothing is left out */
    bool loop;                      /* forever */
    int  threads;                   /* 0 = one per core, at most 8 */
} RataGifOpts;

typedef struct RataGif RataGif;

/* NULL on failure (GetLastError says why) */
RataGif* rata_gif_open(const wchar_t* path, const RataGifOpts* o);
/* The picture that is shown from t on (100 ns, rising), top row first */
bool     rata_gif_frame(RataGif* g, const uint8_t* bgra, int stride, int64_t t);
/* The last picture is shown until `end`. False when something could not be written. */
bool     rata_gif_close(RataGif* g, int64_t end);
uint64_t rata_gif_size(const RataGif* g);

#endif
