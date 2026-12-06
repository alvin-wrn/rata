#ifndef RATA_TEXTEDIT_H
#define RATA_TEXTEDIT_H

/* Text field editing shared by every text input: caret, selection (mouse drag, Shift+keys,
   double-click word, Ctrl+A), word moves (Ctrl+arrows), clipboard (Ctrl+C / X / V).
   The field edits a caller-owned wide buffer; what may be typed and how much fits is
   decided by the caller through two callbacks. Single-line fields are drawn here too;
   multi-line fields (notes) lay out lines themselves and use the editing part. */

#include <windows.h>
#include <stdbool.h>
#include "ui/rata_draw.h"

typedef struct RataTextEdit {
    wchar_t* buf;
    int      cap;        /* characters, terminator included */
    int      caret;
    int      anchor;     /* selection = [min(caret, anchor), max(...)) */
    bool     multiline;  /* '\n' allowed */
    bool     secret;     /* no copy / cut (stream keys) */
    bool     mouse_sel;  /* a mouse drag is selecting */
    /* Single-line layout, kept by rata_te_draw_line for the mouse */
    int      org_x;      /* screen x of character 0 */
    int      scroll_px;
    HFONT    font;
    const wchar_t* shown; /* text as drawn (masked), NULL = buf */
} RataTextEdit;

/* May ch be typed into the field? */
typedef bool (*RataTeAccept)(void* ctx, wchar_t ch);
/* Does the whole text still fit (length limits measured in the caller's units)? */
typedef bool (*RataTeRoom)(void* ctx, const wchar_t* text);

typedef struct RataTeRules {
    RataTeAccept accept;   /* NULL: any printable character (and '\n' when multiline) */
    RataTeRoom   room;     /* NULL: only the buffer size limits */
    void*        ctx;
} RataTeRules;

void rata_te_bind(RataTextEdit* te, wchar_t* buf, int cap, bool multiline);
/* After the caller replaced the text: caret at the end, everything selected when select_all */
void rata_te_reset(RataTextEdit* te, bool select_all);

int  rata_te_len(const RataTextEdit* te);
bool rata_te_has_sel(const RataTextEdit* te);
void rata_te_sel(const RataTextEdit* te, int* a, int* b);
void rata_te_select_all(RataTextEdit* te);
/* Caret to pos; extend keeps the anchor (Shift) */
void rata_te_move(RataTextEdit* te, int pos, bool extend);
void rata_te_select_word(RataTextEdit* te, int pos);

/* Replaces the selection with txt (characters the rules refuse are dropped; stops when full).
   Returns true when the text changed. */
bool rata_te_insert(RataTextEdit* te, const wchar_t* txt, const RataTeRules* rules);
bool rata_te_delete_sel(RataTextEdit* te);

/* Copy / cut / paste through the clipboard */
void rata_te_copy(RataTextEdit* te, HWND hwnd);
bool rata_te_cut(RataTextEdit* te, HWND hwnd);
bool rata_te_paste(RataTextEdit* te, HWND hwnd, const RataTeRules* rules);

/* WM_KEYDOWN: arrows (Ctrl: words, Shift: select), Home / End, Backspace / Delete (Ctrl: words),
   Ctrl+A / C / X / V. Up / Down are left to multi-line callers. Returns true when used;
   *changed is set when the text changed. */
bool rata_te_key(RataTextEdit* te, HWND hwnd, UINT vk, const RataTeRules* rules, bool* changed);
/* WM_CHAR: printable characters ('\r' as a line break when multiline). Control characters,
   which the keys above already handled, are ignored. Returns true when the text changed. */
bool rata_te_char(RataTextEdit* te, wchar_t ch, const RataTeRules* rules);

/* Character nearest to x in s[0..n) drawn with font from x = 0 */
int  rata_te_hit(HDC hdc, HFONT font, const wchar_t* s, int n, int x);
int  rata_te_width(HDC hdc, HFONT font, const wchar_t* s, int n);

/* Single-line mouse: down (shift extends, dbl selects the word), move while dragging, up */
void rata_te_mouse_down(RataTextEdit* te, HDC hdc, int x, bool shift, bool dbl);
void rata_te_mouse_move(RataTextEdit* te, HDC hdc, int x);
void rata_te_mouse_up(RataTextEdit* te);

typedef struct RataTeStyle {
    HFONT    font;
    COLORREF text;
    COLORREF sel_bg;
    float    sel_alpha;
    COLORREF caret;
    bool     center;       /* centered while it fits */
    bool     focused;      /* caret and selection shown */
    const wchar_t* shown;  /* masked text of the same length, NULL = the text itself */
    const wchar_t* suffix; /* drawn after the text, not editable ("%") */
} RataTeStyle;

/* Draws a single-line field inside r (text, selection, blinking caret), scrolled so the caret
   stays visible; remembers the layout for the mouse. */
void rata_te_draw_line(RataTextEdit* te, RataSurface* s, RECT r, const RataTeStyle* st);

#endif
