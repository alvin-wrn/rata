#ifndef RATA_JPEG_H
#define RATA_JPEG_H

/* Baseline JPEG encoder (JFIF, Huffman, 8-bit), used for Motion JPEG in AVI.

   Input is NV12 (BT.709 limited range, what the video encoders produce: converted to the
   BT.601 full-range YCbCr every JPEG decoder expects) or BGRA. Quality 1..100 scales the
   standard quantization tables (IJG curve); chroma can be 4:2:0, 4:2:2 or 4:4:4; one restart
   marker per MCU row lets rows be encoded in parallel and keeps a damaged frame partly
   decodable. Rows are spread over worker threads. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum RataJpegSub {
    RATA_JPEG_420 = 0,
    RATA_JPEG_422,
    RATA_JPEG_444,
    RATA_JPEG_SUB_COUNT
} RataJpegSub;

typedef struct RataJpegEnc RataJpegEnc;

/* threads: 0 = one per core (at most 16) */
RataJpegEnc* rata_jpeg_create(int w, int h, int quality, RataJpegSub sub, int threads);
void         rata_jpeg_destroy(RataJpegEnc* e);
/* Returns the size of the JPEG and points *out at it (valid until the next call), 0 on failure.
   Strides are in bytes. */
size_t rata_jpeg_encode_nv12(RataJpegEnc* e, const uint8_t* y, int y_stride, const uint8_t* uv, int uv_stride,
                             const uint8_t** out);
size_t rata_jpeg_encode_bgra(RataJpegEnc* e, const uint8_t* bgra, int stride, const uint8_t** out);

#endif
