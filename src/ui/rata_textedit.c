#include "ui/rata_textedit.h"

#include <string.h>
#include <wctype.h>

#define TE_MAX_MEASURE 1024

void rata_te_bind(RataTextEdit* te, wchar_t* buf, int cap, bool multiline) {
    memset(te, 0, sizeof(*te));
    te->buf       = buf;
    te->cap       = cap;
    te->multiline = multiline;
    rata_te_reset(te, false);
}

int rata_te_len(const RataTextEdit* te) {
    return te->buf ? (int)wcslen(te->buf) : 0;
}

void rata_te_reset(RataTextEdit* te, bool select_all) {
    int n = rata_te_len(te);
    te->caret     = n;
    te->anchor    = select_all ? 0 : n;
    te->scroll_px = 0;
    te->mouse_sel = false;
}

bool rata_te_has_sel(const RataTextEdit* te) {
    return te->caret != te->anchor;
}

void rata_te_sel(const RataTextEdit* te, int* a, int* b) {
    int x = te->caret, y = te->anchor;
    *a = (x < y) ? x : y;
    *b = (x < y) ? y : x;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void rata_te_select_all(RataTextEdit* te) {
    te->anchor = 0;
    te->caret  = rata_te_len(te);
}

void rata_te_move(RataTextEdit* te, int pos, bool extend) {
    te->caret = clampi(pos, 0, rata_te_len(te));
    if (!extend) te->anchor = te->caret;
}

static bool is_word(wchar_t c) { return iswalnum(c) || c == L'_'; }

static int word_left(const wchar_t* t, int p) {
    while (p > 0 && !is_word(t[p - 1])) --p;
    while (p > 0 &&  is_word(t[p - 1])) --p;
    return p;
}

static int word_right(const wchar_t* t, int p, int n) {
    while (p < n &&  is_word(t[p])) ++p;
    while (p < n && !is_word(t[p])) ++p;
    return p;
}

void rata_te_select_word(RataTextEdit* te, int pos) {
    int n = rata_te_len(te);
    pos = clampi(pos, 0, n);
    int a = pos, b = pos;
    if (pos < n && is_word(te->buf[pos])) {
        while (a > 0 && is_word(te->buf[a - 1])) --a;
        while (b < n && is_word(te->buf[b])) ++b;
    } else if (pos > 0 && is_word(te->buf[pos - 1])) {
        while (a > 0 && is_word(te->buf[a - 1])) --a;
    } else if (pos < n) {
        b = pos + 1;
    }
    te->anchor = a;
    te->caret  = b;
}

bool rata_te_delete_sel(RataTextEdit* te) {
    if (!rata_te_has_sel(te)) return false;
    int a, b;
    rata_te_sel(te, &a, &b);
    int n = rata_te_len(te);
    memmove(&te->buf[a], &te->buf[b], (size_t)(n - b + 1) * sizeof(wchar_t));
    te->caret = te->anchor = a;
    return true;
}

bool rata_te_insert(RataTextEdit* te, const wchar_t* txt, const RataTeRules* rules) {
    bool changed = rata_te_delete_sel(te);
    for (; txt && *txt; ++txt) {
        wchar_t c = *txt;
        if (c == L'\r') {
            if (txt[1] == L'\n') continue;
            c = L'\n';
        }
        if (c == L'\n' && !te->multiline) c = L' ';
        if (c == L'\t') c = L' ';
        if (c < 32 && c != L'\n') continue;
        if (c == 127) continue;
        if (rules && rules->accept && !rules->accept(rules->ctx, c)) continue;
        int n = rata_te_len(te);
        if (n >= te->cap - 1) break;
        int p = te->caret;
        memmove(&te->buf[p + 1], &te->buf[p], (size_t)(n - p + 1) * sizeof(wchar_t));
        te->buf[p] = c;
        if (rules && rules->room && !rules->room(rules->ctx, te->buf)) {
            memmove(&te->buf[p], &te->buf[p + 1], (size_t)(n - p + 1) * sizeof(wchar_t));
            break;
        }
        te->caret = te->anchor = p + 1;
        changed = true;
    }
    return changed;
}

static void clip_put(HWND hwnd, const wchar_t* s, int n) {
    if (n <= 0 || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (size_t)(n + 1) * sizeof(wchar_t));
    if (g) {
        wchar_t* p = (wchar_t*)GlobalLock(g);
        if (p) {
            memcpy(p, s, (size_t)n * sizeof(wchar_t));
            p[n] = L'\0';
            GlobalUnlock(g);
            if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
        } else {
            GlobalFree(g);
        }
    }
    CloseClipboard();
}

void rata_te_copy(RataTextEdit* te, HWND hwnd) {
    if (te->secret || !rata_te_has_sel(te)) return;
    int a, b;
    rata_te_sel(te, &a, &b);
    if (!te->multiline) { clip_put(hwnd, te->buf + a, b - a); return; }
    /* "\n" -> "\r\n" so other programs keep the line breaks */
    wchar_t tmp[TE_MAX_MEASURE * 2];
    int k = 0;
    for (int i = a; i < b && k < (int)(sizeof(tmp) / sizeof(tmp[0])) - 2; ++i) {
        if (te->buf[i] == L'\n') tmp[k++] = L'\r';
        tmp[k++] = te->buf[i];
    }
    clip_put(hwnd, tmp, k);
}

bool rata_te_cut(RataTextEdit* te, HWND hwnd) {
    if (te->secret) return false;
    rata_te_copy(te, hwnd);
    return rata_te_delete_sel(te);
}

bool rata_te_paste(RataTextEdit* te, HWND hwnd, const RataTeRules* rules) {
    if (!OpenClipboard(hwnd)) return false;
    bool changed = false;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    const wchar_t* txt = h ? (const wchar_t*)GlobalLock(h) : NULL;
    if (txt) {
        if (te->multiline) {
            changed = rata_te_insert(te, txt, rules);
        } else {
            /* One line: surrounding blanks of copied keys and links dropped */
            while (*txt == L' ' || *txt == L'\t' || *txt == L'\r' || *txt == L'\n') ++txt;
            wchar_t tmp[TE_MAX_MEASURE];
            int n = 0;
            while (txt[n] && n < TE_MAX_MEASURE - 1) { tmp[n] = txt[n]; ++n; }
            while (n > 0 && (tmp[n - 1] == L' ' || tmp[n - 1] == L'\t' || tmp[n - 1] == L'\r' || tmp[n - 1] == L'\n')) --n;
            tmp[n] = L'\0';
            changed = rata_te_insert(te, tmp, rules);
        }
        GlobalUnlock(h);
    }
    CloseClipboard();
    return changed;
}

bool rata_te_key(RataTextEdit* te, HWND hwnd, UINT vk, const RataTeRules* rules, bool* changed) {
    bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool ch = false;
    int  n = rata_te_len(te);
    switch (vk) {
    case VK_LEFT:
        if (rata_te_has_sel(te) && !shift) { int a, b; rata_te_sel(te, &a, &b); rata_te_move(te, a, false); }
        else rata_te_move(te, ctrl ? word_left(te->buf, te->caret) : te->caret - 1, shift);
        break;
    case VK_RIGHT:
        if (rata_te_has_sel(te) && !shift) { int a, b; rata_te_sel(te, &a, &b); rata_te_move(te, b, false); }
        else rata_te_move(te, ctrl ? word_right(te->buf, te->caret, n) : te->caret + 1, shift);
        break;
    case VK_HOME:
        if (te->multiline && !ctrl) return false;   /* line start: the caller knows the lines */
        rata_te_move(te, 0, shift);
        break;
    case VK_END:
        if (te->multiline && !ctrl) return false;
        rata_te_move(te, n, shift);
        break;
    case VK_BACK:
        if (!rata_te_has_sel(te) && te->caret > 0) te->anchor = ctrl ? word_left(te->buf, te->caret) : te->caret - 1;
        ch = rata_te_delete_sel(te);
        break;
    case VK_DELETE:
        if (!rata_te_has_sel(te) && te->caret < n) te->anchor = ctrl ? word_right(te->buf, te->caret, n) : te->caret + 1;
        ch = rata_te_delete_sel(te);
        break;
    case 'A':
        if (!ctrl) return false;
        rata_te_select_all(te);
        break;
    case 'C':
        if (!ctrl) return false;
        rata_te_copy(te, hwnd);
        break;
    case 'X':
        if (!ctrl) return false;
        ch = rata_te_cut(te, hwnd);
        break;
    case 'V':
        if (!ctrl) return false;
        ch = rata_te_paste(te, hwnd, rules);
        break;
    case VK_INSERT:
        if (ctrl)       rata_te_copy(te, hwnd);
        else if (shift) ch = rata_te_paste(te, hwnd, rules);
        else return false;
        break;
    default:
        return false;
    }
    if (changed) *changed = ch;
    return true;
}

bool rata_te_char(RataTextEdit* te, wchar_t ch, const RataTeRules* rules) {
    if (ch == L'\r') {
        if (!te->multiline) return false;
        wchar_t nl[2] = { L'\n', L'\0' };
        return rata_te_insert(te, nl, rules);
    }
    if (ch < 32 || ch == 127) return false;
    wchar_t one[2] = { ch, L'\0' };
    return rata_te_insert(te, one, rules);
}

int rata_te_width(HDC hdc, HFONT font, const wchar_t* s, int n) {
    if (!s || n <= 0) return 0;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, font);
    GetTextExtentPoint32W(hdc, s, n, &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

int rata_te_hit(HDC hdc, HFONT font, const wchar_t* s, int n, int x) {
    if (!s || n <= 0 || x <= 0) return 0;
    if (n > TE_MAX_MEASURE) n = TE_MAX_MEASURE;
    static int ext[TE_MAX_MEASURE];
    SIZE sz = { 0, 0 };
    int fit = 0;
    HGDIOBJ of = SelectObject(hdc, font);
    GetTextExtentExPointW(hdc, s, n, 1 << 28, &fit, ext, &sz);
    SelectObject(hdc, of);
    int prev = 0;
    for (int i = 0; i < n; ++i) {
        if (x < (prev + ext[i]) / 2) return i;
        prev = ext[i];
    }
    return n;
}

static int line_hit(RataTextEdit* te, HDC hdc, int x) {
    const wchar_t* d = te->shown ? te->shown : te->buf;
    return rata_te_hit(hdc, te->font, d, rata_te_len(te), x - te->org_x);
}

void rata_te_mouse_down(RataTextEdit* te, HDC hdc, int x, bool shift, bool dbl) {
    int p = line_hit(te, hdc, x);
    if (dbl) {
        if (te->secret) rata_te_select_all(te);
        else            rata_te_select_word(te, p);
        te->mouse_sel = false;
        return;
    }
    rata_te_move(te, p, shift);
    te->mouse_sel = true;
}

void rata_te_mouse_move(RataTextEdit* te, HDC hdc, int x) {
    if (!te->mouse_sel) return;
    rata_te_move(te, line_hit(te, hdc, x), true);
}

void rata_te_mouse_up(RataTextEdit* te) {
    te->mouse_sel = false;
}

void rata_te_draw_line(RataTextEdit* te, RataSurface* s, RECT r, const RataTeStyle* st) {
    HDC hdc = s->hdc;
    const wchar_t* d = st->shown ? st->shown : te->buf;
    int n = rata_te_len(te);
    te->font  = st->font;
    te->shown = st->shown;
    const int pad = 8;
    int avail = (r.right - r.left) - 2 * pad;
    int wtxt  = rata_te_width(hdc, st->font, d, n);
    int wsuf  = st->suffix ? rata_te_width(hdc, st->font, st->suffix, (int)wcslen(st->suffix)) : 0;
    int cpx   = rata_te_width(hdc, st->font, d, te->caret);
    if (st->center && wtxt + wsuf <= avail) {
        te->scroll_px = 0;
        te->org_x = (r.left + r.right - (wtxt + wsuf)) / 2;
    } else {
        int room = avail - wsuf - 2;
        int sc = te->scroll_px;
        if (cpx - sc > room) sc = cpx - room;
        if (cpx - sc < 0)    sc = cpx;
        if (wtxt + wsuf - sc < avail) sc = wtxt + wsuf - avail;
        if (sc < 0) sc = 0;
        te->scroll_px = sc;
        te->org_x = r.left + pad - sc;
    }
    RECT clip = { r.left + 3, r.top, r.right - 3, r.bottom };
    HGDIOBJ of = SelectObject(hdc, st->font);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, of);
    int th = (int)tm.tmHeight;
    int ty = (r.top + r.bottom - th) / 2;

    if (st->focused && rata_te_has_sel(te)) {
        int a, b;
        rata_te_sel(te, &a, &b);
        int x0 = te->org_x + rata_te_width(hdc, st->font, d, a);
        int x1 = te->org_x + rata_te_width(hdc, st->font, d, b);
        if (x0 < clip.left)  x0 = clip.left;
        if (x1 > clip.right) x1 = clip.right;
        if (x1 > x0) rata_fill_rect(s, (RECT){ x0, ty - 1, x1, ty + th + 1 }, st->sel_bg, st->sel_alpha);
    }
    GdiFlush();
    of = SelectObject(hdc, st->font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, st->text);
    if (n > 0) ExtTextOutW(hdc, te->org_x, ty, ETO_CLIPPED, &clip, d, (UINT)n, NULL);
    if (st->suffix && wsuf > 0) ExtTextOutW(hdc, te->org_x + wtxt, ty, ETO_CLIPPED, &clip, st->suffix, (UINT)wcslen(st->suffix), NULL);
    SelectObject(hdc, of);
    GdiFlush();
    if (st->focused && !rata_te_has_sel(te) && ((GetTickCount() / 500u) & 1u) == 0u) {
        int cx = te->org_x + cpx;
        if (cx >= clip.left - 1 && cx <= clip.right) {
            rata_fill_rect(s, (RECT){ cx, ty, cx + 1, ty + th }, st->caret, 1.0f);
        }
    }
}
