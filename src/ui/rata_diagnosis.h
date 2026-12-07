#ifndef RATA_DIAGNOSIS_H
#define RATA_DIAGNOSIS_H

/* Diagnosis analyzer on the inspector: what is wrong with the sound that reaches the node, why, and the
   chain of processors that repairs it (rata_saturation, rata_repair). One at a time, like the others. */

#include "common/rata_types.h"
#include "audio/rata_repair.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

/* The map the node is in: names the processors before it. Call once, at the start */
void rata_diagnosis_map(const RataAppState* st);
int  rata_diagnosis_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                           struct RataAudioEngine* audio, const RataNode* nd, int node_idx,
                           int px, int pw, int y, POINT mpt);
bool rata_diagnosis_click(POINT pt);
/* The repair the user has just accepted for *node (once), or NULL */
const RataRepairResult* rata_diagnosis_accepted(int* node);
/* The user wants it to listen again (once): -1 or the node */
int  rata_diagnosis_woken(void);
/* Not on screen any more */
void rata_diagnosis_close(void);
/* A repair is being looked for: the window keeps painting */
bool rata_diagnosis_busy(void);

/* The processors an analyzer put after node, one after another (a wire or several to a single one), at most cap */
int  rata_diagnosis_chain(const RataAppState* st, int node, int* out, int cap);
/* What the button that accepts a chain of n steps says */
void rata_diagnosis_offer(int node, const RataRepairStep* step, int n, wchar_t* out, int cap);

#endif
