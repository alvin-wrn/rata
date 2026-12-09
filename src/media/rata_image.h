#ifndef RATA_IMAGE_H
#define RATA_IMAGE_H

#include "media/rata_jpeg.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

typedef enum RataImageFormat {
    RATA_IMAGE_PNG = 0,       /* 8 or 16 bits, HDR (BT.2100 PQ, 16 bits) */
    RATA_IMAGE_JPEG,
    RATA_IMAGE_WEBP,          /* lossless */
    RATA_IMAGE_TIFF,          /* 8 or 16 bits */
    RATA_IMAGE_BMP,
    RATA_IMAGE_EXR,           /* linear light, 16-bit floating point */
    RATA_IMAGE_JXL,           /* JPEG XL, 8 or 16 bits, HDR (BT.2100 PQ); quality 100: lossless */
    RATA_IMAGE_AVIF,          /* AV1 picture: 8 or 10 bits, HDR (BT.2100 PQ, 10 bits) */
    RATA_IMAGE_AV2,           /* AV2 picture in an AVIF file: the same depths */
    RATA_IMAGE_FORMAT_COUNT
} RataImageFormat;

typedef enum RataImageDepth {
    RATA_IMAGE_8 = 0,
    RATA_IMAGE_16,
    RATA_IMAGE_HDR,
    RATA_IMAGE_DEPTH_COUNT
} RataImageDepth;

/* What a picture holds. BGRA8 and F16 carry the sRGB signal (BT.709 colours, 1 = white); HDR is F16 of
   an HDR frame (media/rata_hdr.h). */
typedef enum RataImagePix {
    RATA_IMAGE_BGRA8 = 0,
    RATA_IMAGE_RGBA_F16,
    RATA_IMAGE_RGBA_F16_HDR
} RataImagePix;

typedef struct RataImage {
    int          w, h;
    RataImagePix pix;
    const void*  px;              /* top row first */
    size_t       stride;          /* bytes */
} RataImage;

/* The depths a format has: bit d for RataImageDepth d */
unsigned       rata_image_depths(RataImageFormat f);
const wchar_t* rata_image_ext(RataImageFormat f);
bool           rata_image_has_quality(RataImageFormat f);
bool           rata_image_lossless(RataImageFormat f, int quality);       /* at that quality */

/* Writes the file; depth: one the format has (HDR needs an HDR picture, EXR takes any).
   quality 1..100 only where the format has it, sub for JPEG. False: nothing is left on disk. Any thread. */
bool rata_image_write(const wchar_t* path, const RataImage* im, RataImageFormat f, RataImageDepth depth, int quality, RataJpegSub sub);

#endif
