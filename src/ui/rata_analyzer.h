#ifndef RATA_ANALYZER_H
#define RATA_ANALYZER_H

/* Analyzer displays for the inspector. Analyzers are passive nodes: the signal passes unchanged
   and the node only looks at it. Audio analyzers read the engine tap (what reaches the node);
   video analyzers measure the picture that reaches the node at output resolution (up to
   1920x1080, rendered only while one is on screen), with the 320x180 preview as a stand-in.
   One analyzer is on screen at a time: its history (ballistics, persistence, loudness) is kept
   here and starts over when another node is inspected. */

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

/* Draws the display of analyzer `nd` (index `node_idx`) at y in the column px..px+pw and returns
   the y below it. Audio analyzers also point the engine tap at the node. */
int  rata_analyzer_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                          struct RataAudioEngine* audio, const RataNode* nd, int node_idx,
                          int px, int pw, int y, POINT mpt);

/* A click in the inspector: true when an analyzer took it (Loudness: the Integrated box resets) */
bool rata_analyzer_click(POINT pt);

/* Call once per paint, after the inspector: stops the tap when no audio analyzer was drawn. */
void rata_analyzer_frame_end(struct RataAudioEngine* audio);

#endif
