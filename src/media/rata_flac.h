#ifndef RATA_FLAC_H
#define RATA_FLAC_H

/* FLAC encoder and writer (own implementation, no libFLAC).

   Per block and channel it keeps the smallest of CONSTANT, VERBATIM, FIXED (orders 0-4) and
   LPC (Tukey-windowed autocorrelation, Levinson-Durbin, quantized coefficients); residuals
   use partitioned Rice coding with per-partition parameters. Stereo tries left/right,
   left/side, right/side and mid/side per block. STREAMINFO carries exact frame sizes, the
   sample count and the MD5 of the PCM, patched in at close. */

#include "media/rata_wav.h"

typedef struct RataFlacParams {
    int  block_size;      /* 16..65535 samples (4096 typical) */
    int  max_lpc_order;   /* 0 = FIXED predictors only, up to 32 */
    int  qlp_precision;   /* LPC coefficient bits, 0 = automatic */
    int  max_part_order;  /* Rice partition order, 0..8 */
    bool stereo;          /* try inter-channel decorrelation (2 channels) */
    bool exhaustive;      /* encode every LPC order instead of estimating the best */
} RataFlacParams;

/* the familiar 0 (fastest) .. 8 (smallest) presets */
RataFlacParams rata_flac_level(int level);

typedef struct RataFlacWriter RataFlacWriter;

/* bits: 8, 12, 16, 20 or 24 */
RataFlacWriter* rata_flac_open(const wchar_t* path, uint32_t rate, int channels, int bits, const RataFlacParams* p,
                               RataDither dither, const RataMediaInfo* info);   /* info may be NULL */
bool            rata_flac_write(RataFlacWriter* w, const float* interleaved, size_t frames);
uint64_t        rata_flac_frames(const RataFlacWriter* w);
uint64_t        rata_flac_size(const RataFlacWriter* w);
/* Puts the length so far and the seek points in the header and flushes (the MD5 stays unknown
   until close), so a crash leaves a file that plays and seeks */
bool            rata_flac_refresh(RataFlacWriter* w);
bool            rata_flac_close(RataFlacWriter* w);

#endif
