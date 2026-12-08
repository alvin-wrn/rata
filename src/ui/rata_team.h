#ifndef RATA_TEAM_H
#define RATA_TEAM_H

/* The shared workspace on the screen: who is there and the chat, at the top right of the map; the mice of the
   others; and what they are holding.

   The mice are small windows of their own over the map, which the mouse goes through: they move without
   drawing the map again. The rest is drawn with everything else. The chat is lit while there is something new
   in it or it is being used, and fades (never away) when there is not. */

#include "common/rata_types.h"
#include "net/rata_share.h"
#include "ui/rata_draw.h"
#include "ui/rata_textedit.h"
#include "ui/rata_theme.h"

typedef struct RataTeamFonts { HFONT bold, reg, sm; } RataTeamFonts;

typedef struct RataTeamMouse {
    HWND     w;
    int      px, py;
    bool     shown;
    char     name[RATA_LAN_NAME];          /* what it was drawn with */
    uint32_t color;
} RataTeamMouse;

typedef struct RataTeam {
    RataTeamMouse mouse[RATA_SHARE_PEOPLE];
    wchar_t       buf[RATA_SHARE_TEXT / 2];
    RataTextEdit  te;
    bool          focus;                   /* what is typed goes to the chat */
    bool          over;                    /* the mouse is on it */
    float         lit;                     /* 1 in use, 0 resting */
    DWORD         last;                    /* when something happened in it */
    DWORD         tick;
    int           scroll;                  /* lines up from the last one */
    int           lines;                   /* lines of all the messages, the last time they were drawn */
    int           room;                    /* lines that fit */
    RECT          r_box, r_input;
    RECT          r_who[RATA_SHARE_PEOPLE];
    int           hov_who;                 /* -1 none */
    uint32_t      talks;                   /* a bit for each person being heard now */
    wchar_t       alert[120];              /* what could not be done, beside the mouse, for a moment */
    int           alert_no;
    POINT         alert_at;
    DWORD         alert_end;
} RataTeam;

void rata_team_start(RataTeam* t);
void rata_team_end(RataTeam* t);           /* the windows of the mice go */

/* Someone else has it: said where the mouse is */
void rata_team_alert(RataTeam* t, int no, const char* text, POINT at);
void rata_team_draw_alert(const RataTeam* t, RataSurface* s, const RataTheme* th, HFONT f, RECT area);
/* Something new: it lights up */
void rata_team_wake(RataTeam* t);
/* Time goes by; true when it has to be drawn again */
bool rata_team_tick(RataTeam* t);

/* area: the part of the map that can be seen */
void rata_team_draw(RataTeam* t, RataSurface* s, const RataShare* sh, const RataTheme* th, const RataTeamFonts* f, RECT area, POINT mouse);
/* The nodes others are holding: their colour around them and who it is */
void rata_team_draw_holds(RataSurface* s, const RataShare* sh, const RataAppState* st, const RataTheme* th, HFONT f, RECT vp);
/* A little tag with who it is, its right top corner at x, y */
void rata_team_tag(RataSurface* s, const RataShare* sh, int no, HFONT f, int x, int y);

/* Puts the mice of the others where they are. visible: in client coordinates, where they may be seen */
void rata_team_mice(RataTeam* t, HWND hwnd, const RataShare* sh, const RataAppState* st, RECT vp, RECT visible, HFONT f, bool hide);
/* Where the mouse of someone is in the map being shown: false when it is in another one that is not on it */
bool rata_team_mouse_at(const RataPerson* p, const RataAppState* st, float* x, float* y);

/* ---- Kept for the next time: %APPDATA%\RATA\sharing.txt (sharing-N.txt: another RATA of the same computer) ---- */

typedef struct RataTeamPrefs {
    char     space[RATA_LAN_NAME];
    char     user[RATA_LAN_NAME];
    int      pics;                                /* rata_netvid_grade */
    int      n_ban;
    uint32_t ban[RATA_LAN_BANS];                  /* network order */
    char     ban_name[RATA_LAN_BANS][RATA_LAN_NAME];
} RataTeamPrefs;

RataTeamPrefs* rata_team_prefs(void);
bool           rata_team_prefs_save(void);
void           rata_team_ban(uint32_t ip, const char* name);
void           rata_team_unban(int i);

#endif
