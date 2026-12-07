#ifndef RATA_MATCH_VIEW_H
#define RATA_MATCH_VIEW_H

/* Match analyzer on the inspector: remembers some seconds of both inputs, whenever each one sounds, looks
   for the chain that gives the base the tone of the target (rata_match) and proposes it. */

#include "common/rata_types.h"
#include "audio/rata_match.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

void rata_match_view_map(const RataAppState* st);       /* once, at the start */
int  rata_match_view_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                            struct RataAudioEngine* audio, const RataNode* nd, int node_idx,
                            int px, int pw, int y, POINT mpt);
bool rata_match_view_click(POINT pt);
/* The chain the user has just accepted for *node (once), or NULL */
const RataMatchResult* rata_match_view_accepted(int* node);
/* The user wants it to listen again (once): -1 or the node */
int  rata_match_view_woken(void);
void rata_match_view_close(void);

#endif
