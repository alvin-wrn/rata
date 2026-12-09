#ifndef RATA_SHARE_H
#define RATA_SHARE_H

/* A workspace shared on the local network: several people on one map, which stays on the host's computer.

   The host decides. Everyone keeps what the host last confirmed of every node, wire... and finds their own
   changes by comparing, so the code that edits the map knows nothing of this. A change goes to the host as a
   transaction, the host applies it to its map and tells everyone, in one order for all. Whoever made it sees
   it at once; if the host could not take it (what it changes is gone, someone else holds it) it goes back to
   what the host has.

   What is being dragged or typed is not sent until it is let go: only that it is taken (a hold), so nobody
   else takes it meanwhile. The first who asks the host gets it.

   Nodes that stand for something of a computer carry whose it is (RataOwner): the address, not the name, so
   they are there again when that computer comes back. All of this is for the thread of the window. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include "common/rata_types.h"
#include "net/rata_lan.h"
#include "ui/rata_undo.h"

#define RATA_SHARE_PEOPLE (RATA_LAN_PEERS + 1)
#define RATA_SHARE_KEY_MASK "********"            /* what guests have in the place of a stream key */
#define RATA_SHARE_TEXT   480                   /* of a chat message, UTF-8 */

typedef struct RataShare RataShare;

typedef struct RataPerson {
    bool      used;
    bool      here;                  /* the map has reached them */
    char      name[RATA_LAN_NAME];
    RataOwner owner;                 /* as nodes carry it; the host: 1, 0 for the guests and 0, 0 for itself */
    uint32_t  ip;
    /* Their mouse: on the map (scope: RataAppState.map_scope), in its coordinates */
    bool      on_map;
    uint8_t   scope;
    float     x, y;
    DWORD     moved;                 /* when */
    float     ping;                  /* ms there and back to the host, -1 unknown */
} RataPerson;

typedef struct RataHold {
    uint16_t  node;                  /* slot; | 0x8000: a note */
    uint16_t  pad;
    uint32_t  key;                   /* 0: the node itself is being moved; else which control of its settings */
    uint32_t  mark;                  /* rata_share_key of the label of that control, to show it beside it; 0 none */
} RataHold;

/* What rata_share_pump found */
enum {
    RATA_SHARE_MAP    = 1,           /* the map changed */
    RATA_SHARE_PEOPLE_= 2,           /* who is there, or what they hold */
    RATA_SHARE_MOUSE  = 4,
    RATA_SHARE_CHAT   = 8,
    RATA_SHARE_IN     = 16,          /* guest: the whole map is here */
    RATA_SHARE_DENIED = 32,          /* what was taken here belongs to rata_share_denied: let it go */
    RATA_SHARE_OVER   = 64,          /* guest: it ended, rata_share_why says why. Leave it */
    RATA_SHARE_BACK   = 128          /* something done here was not accepted and went back */
};

typedef struct RataShareHooks {
    void* ctx;
    /* Host: may a guest change this item (rata_tables.h)? was, now: NULL not there. Reasons of the program, like a recording */
    bool (*allow)(void* ctx, int t, int slot, const void* was, const void* now);
    /* Right before something of the map changes in rata_share_pump, once */
    void (*before)(void* ctx);
    /* Messages of rata_share_send. from: who */
    void (*other)(void* ctx, int from, uint8_t type, const uint8_t* data, uint32_t len);
} RataShareHooks;

/* Host: st is the map everyone will see. Guest: st is emptied and fills up with the host's. NULL: not possible */
RataShare* rata_share_host(HWND hwnd, UINT msg, RataAppState* st, RataUndo* undo, const char* name, const char* user, const char* password,
                           const uint32_t* ban, int n_ban, const RataShareHooks* hooks);
RataShare* rata_share_join(HWND hwnd, UINT msg, RataAppState* st, RataUndo* undo, uint32_t ip, uint16_t port,
                           const char* name, const char* user, const char* password, const RataShareHooks* hooks);
void       rata_share_close(RataShare* sh);

/* The window got msg: RATA_SHARE_* bits. Call rata_share_tell before, so the local changes are not mixed up */
uint32_t   rata_share_pump(RataShare* sh);
/* Sends what changed here. Not while something is being dragged or typed */
bool       rata_share_tell(RataShare* sh);
/* Something is being dragged or typed here: nothing of this map is told meanwhile */
void       rata_share_busy(RataShare* sh, bool busy);
/* The one there is, NULL: this map is not shared */
RataShare* rata_share_now(void);

bool              rata_share_is_host(const RataShare* sh);
bool              rata_share_ready(const RataShare* sh);      /* guest: the map is here */
const char*       rata_share_name(const RataShare* sh);
const char*       rata_share_why(const RataShare* sh);
int               rata_share_me(const RataShare* sh);         /* 0: the host */
const RataPerson* rata_share_person(const RataShare* sh, int no);
int               rata_share_count(const RataShare* sh);
const uint8_t*    rata_share_media(const RataShare* sh);      /* the key of the sound and pictures (32 bytes), NULL not yet. Another when someone leaves */
uint32_t          rata_share_color(int no);                   /* COLORREF */
/* The person at that computer now, -1: not here */
int               rata_share_node_at(const RataShare* sh, const RataNode* nd);     /* its number on the map, the same for everyone; -1 none */
int               rata_share_owner(const RataShare* sh, RataOwner o);

/* Something taken here: all of it, every time it changes; none: n = 0 */
void              rata_share_hold(RataShare* sh, const RataHold* h, int n);
uint32_t          rata_share_key(const char* setting);
/* Who else has that setting (or that node, whatever of it: any), -1 nobody */
int               rata_share_held(const RataShare* sh, int node, uint32_t key, bool any);
int               rata_share_holds(const RataShare* sh, int no, const RataHold** h);
int               rata_share_denied(const RataShare* sh);

void              rata_share_mouse(RataShare* sh, bool on_map, int scope, float x, float y);

typedef struct RataChatLine { int no; DWORD at; char name[RATA_LAN_NAME]; char text[RATA_SHARE_TEXT]; } RataChatLine;   /* no -1: RATA says it */
void              rata_share_say(RataShare* sh, const char* text);
int               rata_share_chat(const RataShare* sh, const RataChatLine** lines);      /* oldest first */

void              rata_share_expel(RataShare* sh, int no, bool ban);                     /* host */
void              rata_share_set_bans(RataShare* sh, const uint32_t* ban, int n);

/* For the sound and pictures: to one person, -1 everyone else. type from 64 on */
void              rata_share_send(RataShare* sh, int to, uint8_t type, const void* data, uint32_t len, bool spare);

/* Whose is it? Without a shared workspace too: then only what carries no owner is of this computer */
bool              rata_share_mine(RataOwner o);
RataOwner         rata_share_my_owner(void);

/* For the tests: what everyone should have the same */
uint64_t          rata_share_sum(const RataShare* sh);

#endif
