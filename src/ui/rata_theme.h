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
        t.bg_canvas     = RGB(222, 221, 215); /* Soft warm matte stone (#DEDDD7) */
        t.bg_chrome     = RGB(211, 210, 204); /* Soft muted stone (#D3D2CC) */
        t.bg_surface    = RGB(230, 229, 224); /* Elevated card warm paper (#E6E5E0) */
        t.bg_hover      = RGB(202, 201, 194); /* #CAC9C2 */
        t.bg_input      = RGB(218, 217, 211); /* #DAD9D3 */
        t.border        = RGB(182, 180, 173); /* #B6B4AD */
        t.border_strong = RGB(150, 148, 140); /* #96948C */

        t.text          = RGB(34, 34, 38);    /* #222226 */
        t.text_soft     = RGB(74, 74, 80);    /* #4A4A50 */
        t.text_muted    = RGB(112, 112, 118); /* #707076 */

        t.accent        = RGB(230, 170, 32);  /* #E6AA20 - Muted warm amber */
        t.accent_hi     = RGB(164, 104, 0);   /* High-contrast warm bronze-amber */
        t.accent_soft   = RGB(236, 221, 184); /* Soft warm parchment highlight */
        t.accent_text   = RGB(26, 24, 20);

        t.dot_minor     = RGB(186, 184, 176);
        t.dot_major     = RGB(156, 142, 108);
        t.grid_minor    = RGB(208, 207, 200);
        t.grid_major    = RGB(190, 188, 180);
        t.danger        = RGB(204, 46, 46);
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
