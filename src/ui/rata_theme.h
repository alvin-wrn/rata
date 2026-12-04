#ifndef RATA_THEME_H
#define RATA_THEME_H

#include "common/rata_types.h"
#include <windows.h>

/* All colors stored as COLORREF (0x00BBGGRR) via RGB(...) */
typedef struct RataTheme {
    COLORREF bg_canvas;       /* Main map stage (#1A1A1A in dark) */
    COLORREF bg_chrome;       /* Titlebar & bottom status bar */
    COLORREF bg_surface;      /* Menus, modals, elevated cards */
    COLORREF bg_hover;        /* Hover row / pill background */
    COLORREF bg_input;        /* Text field inside modal */
    COLORREF border;          /* Subtle 1px divider / outline */
    COLORREF border_strong;   /* Focused border */

    COLORREF text;            /* Primary text */
    COLORREF text_soft;       /* Secondary text */
    COLORREF text_muted;      /* Muted hints & dividers */

    COLORREF accent;          /* Warm amber-orange primary (#F59E0B / #D97706) */
    COLORREF accent_hi;       /* Bright hover/highlight amber (#FBBF24 / #F59E0B) */
    COLORREF accent_soft;     /* Subtle translucent-feel pill highlight */
    COLORREF accent_text;     /* Text/glyph on filled accent */

    COLORREF dot_minor;       /* Canvas minor dot color */
    COLORREF dot_major;       /* Canvas major dot color */
    COLORREF grid_minor;      /* Canvas minor grid line color */
    COLORREF grid_major;      /* Canvas major grid line color */
    COLORREF danger;          /* Close button hover */
} RataTheme;

static inline RataTheme rata_get_theme(RataThemeId id) {
    RataTheme t;
    if (id == RATA_THEME_LIGHT) {
        t.bg_canvas     = RGB(244, 244, 246); /* #F4F4F6 */
        t.bg_chrome     = RGB(255, 255, 255); /* #FFFFFF */
        t.bg_surface    = RGB(255, 255, 255); /* #FFFFFF */
        t.bg_hover      = RGB(234, 234, 240); /* #EAEAF0 */
        t.bg_input      = RGB(245, 245, 248); /* #F5F5F8 */
        t.border        = RGB(220, 220, 228); /* #DCDCE4 */
        t.border_strong = RGB(190, 190, 202); /* #BEBEC A */

        t.text          = RGB(24, 24, 27);    /* #18181B */
        t.text_soft     = RGB(63, 63, 70);    /* #3F3F46 */
        t.text_muted    = RGB(113, 113, 122); /* #71717A */

        t.accent        = RGB(255, 203, 63);  /* #FFCB3F - Exact RATA logo yellow */
        t.accent_hi     = RGB(178, 118, 0);   /* High-contrast gold-amber for light surfaces */
        t.accent_soft   = RGB(255, 245, 209); /* #FFF5D1 */
        t.accent_text   = RGB(24, 24, 27);

        t.dot_minor     = RGB(202, 202, 212);
        t.dot_major     = RGB(172, 172, 184);
        t.grid_minor    = RGB(229, 229, 235);
        t.grid_major    = RGB(212, 212, 220);
        t.danger        = RGB(220, 38, 38);
    } else {
        t.bg_canvas     = RGB(26, 26, 26);    /* #1A1A1A - Requested canvas background */
        t.bg_chrome     = RGB(20, 20, 22);    /* #141416 */
        t.bg_surface    = RGB(32, 32, 35);    /* #202023 */
        t.bg_hover      = RGB(46, 46, 51);    /* #2E2E33 */
        t.bg_input      = RGB(22, 22, 24);    /* #161618 */
        t.border        = RGB(48, 48, 53);    /* #303035 */
        t.border_strong = RGB(74, 74, 82);    /* #4A4A52 */

        t.text          = RGB(244, 244, 245); /* #F4F4F5 */
        t.text_soft     = RGB(196, 196, 204); /* #C4C4CC */
        t.text_muted    = RGB(130, 130, 140); /* #82828C */

        t.accent        = RGB(255, 203, 63);  /* #FFCB3F - Exact RATA logo yellow */
        t.accent_hi     = RGB(255, 216, 102); /* #FFD866 - Bright hover/text highlight */
        t.accent_soft   = RGB(56, 46, 20);    /* Warm #FFCB3F tint over #1A1A1A */
        t.accent_text   = RGB(20, 20, 22);

        t.dot_minor     = RGB(54, 54, 58);
        t.dot_major     = RGB(86, 74, 46);    /* Subtle #FFCB3F tint on major dots */
        t.grid_minor    = RGB(35, 35, 38);
        t.grid_major    = RGB(46, 46, 50);
        t.danger        = RGB(200, 42, 48);
    }
    return t;
}

#endif
