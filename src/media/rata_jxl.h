#ifndef RATA_JXL_H
#define RATA_JXL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Own JPEG XL encoder (ISO/IEC 18181). */

typedef enum RataJxlColour {
    RATA_JXL_SRGB = 0,
    RATA_JXL_PQ                 /* BT.2100 PQ: BT.2020 colours, high dynamic range */
} RataJxlColour;

/* Without loss: R, G, B of `bits` each (8 to 16), rows packed. The caller frees *out. Uses all the cores. */
bool rata_jxl_lossless(const uint16_t* rgb, int w, int h, int bits, RataJxlColour col, uint8_t** out, size_t* n);

/* With loss, quality 1 to 99. rgb: the signal in 16 bits; bits: those the file says the picture has */
bool rata_jxl_lossy(const uint16_t* rgb, int w, int h, int bits, RataJxlColour col, int quality, uint8_t** out, size_t* n);

#endif
