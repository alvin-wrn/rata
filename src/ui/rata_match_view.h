#ifndef RATA_MATCH_VIEW_H
#define RATA_MATCH_VIEW_H

/* Match analyzer, drawn in its node on the map: remembers some seconds of both inputs, whenever each one sounds, looks
   for the chain that gives the base the tone of the target (rata_match) and proposes it. */

#include "common/rata_types.h"
#include "audio/rata_match.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

void rata_match_view_map(const RataAppState* st);       /* once, at the start */
void rata_match_view_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                            struct RataAudioEngine* audio, const RataNode* nd, int node_idx, RECT box, POINT mpt);
bool rata_match_view_over(int node, POINT pt);      /* on one of its buttons */
bool rata_match_view_click(int node, POINT pt);
/* The chain the user has just accepted for *node (once), or NULL */
const RataMatchResult* rata_match_view_accepted(int* node);
/* The user wants it to listen again (once): -1 or the node */
int  rata_match_view_woken(void);
/* The node is gone, or something else now */
void rata_match_view_close(int node);

#endif
