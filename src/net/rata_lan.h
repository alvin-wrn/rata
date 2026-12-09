#ifndef RATA_LAN_H
#define RATA_LAN_H

/* Messages between the RATAs of a local network: finding the workspaces being shared, and the connections
   between a host and its guests. What the messages say is in rata_share.c.

   Looking for them: a guest asks the whole network (UDP, port RATA_LAN_PORT) and every host answers it
   with the name of its workspace and the TCP port it listens on. Each connection carries messages of a
   type and some bytes, in order, closed to others (net/rata_seal.h): with a password only who knows it gets
   through. They are sent from the thread that has them, without waiting, and the
   window gets a message as soon as one arrives. IPv4. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define RATA_LAN_PORT   47811
#define RATA_LAN_PEERS  15             /* guests of a host */
#define RATA_LAN_NAME   40             /* UTF-8, with its end */
#define RATA_LAN_BANS   64
#define RATA_LAN_PASS   64             /* UTF-8, with its end */

/* ---- Workspaces on the network ---- */

typedef struct RataLanSpace {
    uint64_t id;                       /* this sharing; another one of the same name has another */
    uint32_t ip;                       /* network order */
    uint16_t port;
    int      people;
    bool     locked;                   /* asks for a password */
    char     name[RATA_LAN_NAME];
    char     host[RATA_LAN_NAME];      /* the name of who shares it */
} RataLanSpace;

/* While someone looks at the list; it is kept up to date. The window gets msg when it changes */
void rata_lan_look(HWND hwnd, UINT msg, bool on);
int  rata_lan_spaces(RataLanSpace* out, int cap);      /* by name */

/* ---- Connections ---- */

enum {                                 /* message types the connection itself makes; from 16 on they are the user's */
    RATA_LAN_IN  = 1,                  /* host: a guest connected (data: its ip). guest: connected to the host */
    RATA_LAN_OUT = 2                   /* that peer is gone; a guest could not connect, or lost its host. data: RATA_LAN_OUT_* */
};

enum { RATA_LAN_OUT_GONE = 0, RATA_LAN_OUT_PASS, RATA_LAN_OUT_WAIT };      /* guest: not the password; too many that were not */

typedef struct RataLanMsg {
    struct RataLanMsg* next;
    int      peer;                     /* host: 1 .. RATA_LAN_PEERS; guest: 0, the host */
    uint32_t len;
    uint8_t  type;
    uint8_t  data[];                   /* followed by a 0 that does not count */
} RataLanMsg;

typedef struct RataLan RataLan;

/* password: "" none. ban: addresses that are not let in; the caller may change them with rata_lan_ban */
RataLan*    rata_lan_host(HWND hwnd, UINT msg, const char* name, const char* user, const char* password, const uint32_t* ban, int n_ban);
RataLan*    rata_lan_join(HWND hwnd, UINT msg, uint32_t ip, uint16_t port, const char* password);
void        rata_lan_close(RataLan* l);

RataLanMsg* rata_lan_next(RataLan* l);                 /* the caller frees it; NULL: no more */
/* peer -1: all of them (that were let in) but `except`. spare: only worth it right now, left out when the
   connection is busy */
void        rata_lan_send(RataLan* l, int peer, int except, uint8_t type, const void* data, uint32_t len, bool spare);
void        rata_lan_trust(RataLan* l, int peer);      /* host: it said who it is; until then it may say little */
void        rata_lan_drop(RataLan* l, int peer);       /* after sending what is left */
uint32_t    rata_lan_ip(RataLan* l, int peer);
void        rata_lan_ban(RataLan* l, const uint32_t* ban, int n_ban);
void        rata_lan_people(RataLan* l, int n);        /* what the list of workspaces says */
float       rata_lan_ping(RataLan* l, int peer);       /* ms there and back, -1 not known yet */

#endif
