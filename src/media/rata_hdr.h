#ifndef RATA_HDR_H
#define RATA_HDR_H

#include <stdbool.h>
#include <stdint.h>

/* High dynamic range. Light is counted in nits (cd/m2); the white of a normal picture inside an HDR
   one is RATA_HDR_WHITE (BT.2408). An HDR frame holds the sRGB curve, which goes on above 1, of the
   light divided by that white, with BT.2020 colours: what is not brighter than white mixes as in a
   normal frame. The shaders of rata_gpu.c have the same formulas. */

#define RATA_HDR_WHITE 203.0f
#define RATA_HDR_PEAK  1000.0f      /* of an HLG screen, and what tone mapping turns into white */

float    rata_half_to_float(uint16_t h);
uint16_t rata_float_to_half(float f);

float rata_srgb_to_linear(float v);     /* odd around 0, go on above 1 */
float rata_linear_to_srgb(float v);
float rata_pq_from_nits(float nits);
float rata_pq_to_nits(float v);

void rata_709_to_2020(const float in[3], float out[3]);     /* light */
void rata_2020_to_709(const float in[3], float out[3]);
/* HLG signal to the light of a screen of RATA_HDR_PEAK nits, and back */
void rata_hlg_to_nits(const float v[3], float nits[3]);
void rata_hlg_from_nits(const float nits[3], float v[3]);

/* Light (BT.2020, 1 = white) as a normal sRGB picture: unchanged up to 0.85, what is brighter is
   squeezed into the rest keeping its hue, colours sRGB does not have are brought in */
void rata_tone_map(const float light[3], float srgb[3]);

/* BT.709 sRGB signal to the signal of an HDR frame */
void rata_hdr_from_srgb(const float v[3], float out[3]);

/* ---- whole pictures on the CPU, where there are no shaders. Interpolated from a table of colours ---- */

typedef enum RataHdrMap {
    RATA_HDR_MAP_NONE = 0,
    RATA_HDR_MAP_PQ,            /* PQ or HLG to normal sRGB (rata_tone_map) */
    RATA_HDR_MAP_HLG,
    RATA_HDR_MAP_TO_PQ,         /* normal sRGB to PQ or HLG */
    RATA_HDR_MAP_TO_HLG
} RataHdrMap;
typedef struct RataHdrTab { RataHdrMap map; float* v; } RataHdrTab;     /* v: where each level lies in the table, then the colours */

bool rata_hdr_tab(RataHdrTab* t, RataHdrMap map);       /* makes it when it is another one */
void rata_hdr_tab_free(RataHdrTab* t);
/* P010 (BT.2020, w even, rows packed) to BGRA. small n: quickly and smaller, w / (2 n) x h / (2 n) pixels; 0: as it is */
void rata_hdr_p010_bgra(const RataHdrTab* t, const uint16_t* p010, int w, int h, bool full, int small, uint8_t* bgra);
/* RGBA PQ, 16 bits each, to BGRA */
void rata_hdr_pq16_bgra(const RataHdrTab* t, const uint16_t* rgba, int w, int h, uint8_t* bgra);
/* A normal picture to P010, w and h even: BT.709 without a table, else BT.2020 */
void rata_hdr_bgra_p010(const RataHdrTab* t, const uint8_t* bgra, int w, int h, uint16_t* p010);
/* Nits of the brightest channel of the pixels of a PQ picture (P010, BT.2020, rows packed): the highest, and their
   average. It looks at one block of 2 x 2 out of four */
void rata_hdr_light(const uint16_t* p010, int w, int h, float* highest, float* average);
/* ...and to the half floats of a frame of more than 8 bits */
void rata_hdr_bgra_f16(const uint8_t* bgra, int w, int h, bool hdr, uint16_t* rgba);

#endif
