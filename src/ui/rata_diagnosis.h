#ifndef RATA_DIAGNOSIS_H
#define RATA_DIAGNOSIS_H

/* Diagnosis analyzer, drawn in its node on the map: what is wrong with the sound that reaches the node, why, and the
   chain of processors that repairs it (rata_saturation, rata_repair). Each node has its own. */

#include "common/rata_types.h"
#include "audio/rata_repair.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

struct RataAudioEngine;

/* The map the node is in: names the processors before it. Call once, at the start */
void rata_diagnosis_map(const RataAppState* st);
void rata_diagnosis_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                           struct RataAudioEngine* audio, const RataNode* nd, int node_idx, RECT box, POINT mpt);
bool rata_diagnosis_over(int node, POINT pt);       /* on one of its buttons */
bool rata_diagnosis_click(int node, POINT pt);
/* The repair the user has just accepted for *node (once), or NULL */
const RataRepairResult* rata_diagnosis_accepted(int* node);
/* The user wants it to listen again (once): -1 or the node */
int  rata_diagnosis_woken(void);
/* The node is gone, or something else now */
void rata_diagnosis_close(int node);

/* The processors an analyzer put after node, one after another (a wire or several to a single one), at most cap */
int  rata_diagnosis_chain(const RataAppState* st, int node, int* out, int cap);
/* What the button that accepts a chain of n steps says */
void rata_diagnosis_offer(int node, const RataRepairStep* step, int n, wchar_t* out, int cap);
/* The steps of a chain, as long as there is room above bottom; returns the y below */
int  rata_advice_steps(RataSurface* s, const RataTheme* th, HFONT f, const RataRepairStep* step, int n, int x0, int x1, int y, int bottom);

#endif
