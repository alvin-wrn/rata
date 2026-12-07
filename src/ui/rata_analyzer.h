#ifndef RATA_ANALYZER_H
#define RATA_ANALYZER_H

/* Analyzers: nodes that only look at the signal, which passes unchanged. What they see is drawn in the node, on the
   map; their settings are in the inspector. Each one has its own history (ballistics, persistence, averages).
   All of them show the same moment: the audio ones read the engine taps up to one common position, earlier by as much
   as the sound takes longer to reach another analyzer that hears the same source; the pictures of the video ones come
   from one capture. rata_analyzer_freeze stops them all at it. UI thread. */

#include "common/rata_types.h"
#include "common/rata_room.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

/* Once per paint, before drawing: goes to the present and keeps what the analyzers of the map need. shown: those on
   screen (RATA_MAX_NODES), the only video ones whose picture is made */
void rata_analyzer_frame(const RataAppState* st, struct RataAudioEngine* audio, const bool* shown);
void rata_analyzer_freeze(bool on);
bool rata_analyzer_frozen(void);

/* What analyzer nd sees, in box: as wide as the node and as high as rata_node_room says, less the head.
   Within rata_view_begin box, mpt and the points below are in its units */
void rata_analyzer_draw(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, struct RataAudioEngine* audio,
                        const RataNode* nd, int node_idx, RECT box, POINT mpt);
/* There is something to click there; click: do it */
bool rata_analyzer_over(int node_idx, POINT pt);
bool rata_analyzer_click(struct RataAudioEngine* audio, int node_idx, POINT pt);

/* For those drawn elsewhere (Diagnosis, Match): the position a node shows, and the frames from *pos up to it, at most
   `most`. ref: what reaches its Sidechain pin (may be NULL). *lost: frames that were not kept, skipped (may be NULL) */
uint32_t rata_analyzer_now(int node_idx);
uint32_t rata_analyzer_next(struct RataAudioEngine* audio, int node_idx, uint32_t* pos, uint32_t most,
                            float* dst, float* ref, bool* has_ref, uint32_t* lost);

#endif
