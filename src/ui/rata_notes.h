#ifndef RATA_NOTES_H
#define RATA_NOTES_H

/* Notes on screen.
   - Map notes: sticky notes on the map, moved and resized like nodes.
   - Node notes: a tab sticks out from under the node with the number of notes; clicked, the
     notes unfold below it, one under the other. They move with the node.
   - Param notes: the same tab sticks out from under the inspector, level with the setting the
     notes belong to; clicked, they unfold beside the inspector. */

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

typedef enum RataNoteHitType {
    RATA_NH_NONE = 0,
    RATA_NH_MAP,          /* map note body */
    RATA_NH_MAP_RESIZE,   /* its bottom-right grip */
    RATA_NH_NODE_TAB,     /* tab under a node */
    RATA_NH_PARAM_TAB,    /* tab beside the inspector */
    RATA_NH_CARD,         /* an unfolded note */
    RATA_NH_CARD_DEL,     /* its delete button */
    RATA_NH_CARD_ADD,     /* "Add note" closing an unfolded list */
    RATA_NH_LINK          /* a web link in a note's text: off / len in the text as UTF-16 */
} RataNoteHitType;

typedef struct RataNoteHit {
    RECT    r;
    uint8_t type;         /* RataNoteHitType */
    uint8_t layer;        /* 0: on the map (under the side panels), 1: over the panels */
    int16_t note;
    int16_t node;
    int16_t off, len;     /* RATA_NH_LINK */
    char    key[RATA_NOTE_KEY];
} RataNoteHit;

/* A setting label of the inspector (right-click: add a note to it) */
typedef struct RataNoteAnchor {
    RECT r;
    char key[RATA_NOTE_KEY];
} RataNoteAnchor;

#define RATA_NOTE_MAX_HITS    256
#define RATA_NOTE_MAX_ANCHORS 128

typedef struct RataNotesUi {
    HFONT       f_sm;
    HFONT       f_bold;
    HFONT       f_note;             /* handwriting-like: italic text, bold italic title, underlined links */
    HFONT       f_note_title;
    HFONT       f_note_link;
    POINT       mouse;
    const bool* sel_notes;          /* RATA_MAX_NOTES */
    int         open_node;          /* node whose notes are unfolded, -1 = none */
    int         open_param_node;    /* inspector setting whose notes are unfolded, -1 = none */
    char        open_param_key[RATA_NOTE_KEY];

    /* Filled while the inspector is drawn */
    int            anchor_node;
    int            insp_left;
    RECT           anchor_clip;
    int            n_anchors;
    RataNoteAnchor anchors[RATA_NOTE_MAX_ANCHORS];

    int         n_hits;
    RataNoteHit hits[RATA_NOTE_MAX_HITS];
} RataNotesUi;

COLORREF rata_note_color(int c);
const wchar_t* rata_note_color_name(int c);

int  rata_notes_count(const RataAppState* st, int kind, int node, const char* key);
int  rata_notes_first(const RataAppState* st, int kind, int node, const char* key);   /* -1 */
int  rata_notes_free_slot(const RataAppState* st);                                     /* -1 */

/* Label a param key is shown with ("# Output" is the section title Output) */
const char* rata_note_key_label(const char* key);

void rata_notes_begin_frame(RataNotesUi* ui);
void rata_notes_draw_map(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th);
void rata_notes_draw_node_tab(RataNotesUi* ui, RataSurface* s, RECT node_rc, float z, int node,
                              const RataAppState* st, const RataTheme* th);
void rata_notes_draw_node_list(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th);
void rata_notes_draw_param(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th);

/* Topmost hit of a layer at pt, NULL when none */
const RataNoteHit*    rata_notes_hit(const RataNotesUi* ui, POINT pt, int layer);
const RataNoteAnchor* rata_notes_anchor_at(const RataNotesUi* ui, POINT pt);
const RataNoteAnchor* rata_notes_anchor_find(const RataNotesUi* ui, const char* key);

/* Web link (http://, https://, www.) starting at t[i]: its length without trailing punctuation, 0 = none */
int  rata_note_link_len(const wchar_t* t, int i);

RECT rata_note_map_rect(const RataAppState* st, RECT vp, const RataNote* n);
bool rata_note_map_hits_rect(const RataAppState* st, RECT vp, const RataNote* n, RECT r);

#endif
