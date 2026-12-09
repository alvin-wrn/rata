#ifndef RATA_AVIF_H
#define RATA_AVIF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* An AV1 picture in its file (AVIF, AV1 Image File Format), or an AV2 one in the same file, as libavif does it: there is no norm for that yet. */

typedef enum RataAvifColour {
    RATA_AVIF_SRGB = 0,
    RATA_AVIF_PQ                /* BT.2100 PQ: BT.2020 colours, high dynamic range */
} RataAvifColour;

/* rgb: R, G, B of the signal in 16 bits, rows packed. bits: 8 or 10. quality 1 to 100. av2: colour at half the size each way, sides up to
   RATA_AV2_SIDE. The caller frees *out */
#define RATA_AV2_SIDE 8192
bool rata_avif(const uint16_t* rgb, int w, int h, int bits, RataAvifColour col, int quality, bool av2, uint8_t** out, size_t* n);

#endif
