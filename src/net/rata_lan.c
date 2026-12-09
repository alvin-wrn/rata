#include <winsock2.h>
#include <ws2tcpip.h>

#include "net/rata_lan.h"
#include "net/rata_seal.h"

#include <stdlib.h>
#include <string.h>

#define PING_MS    1000u
#define DEAD_MS    9000u               /* nothing heard for this long: gone */
#define HELLO_MS   5000u               /* a guest that says nothing this long is not one */
#define MAX_FRAME  (48u * 1024u * 1024u)
#define MAX_EARLY  4096u               /* before it was let in */
#define MAX_QUEUE  (96u * 1024u * 1024u)
#define HEAD       5u                  /* length of what follows the type, then the type */
#define TRIES      5                   /* wrong passwords of a computer before it has to wait, */
#define TRIES_MS   30000u              /* this long for each one more */
enum { T_PING = 3, T_PONG = 4, T_KEY = 5, T_PROOF = 6 };
/* A connection begins with the host's half of the keys and the guest's, in clear. From there on everything is
   sealed: a first message of each shows that they got the same keys, so the same password */
enum { MEET_KEYS, MEET_PROOF, MEET_DONE };

static const char kAsk[8] = { 'R', 'A', 'T', 'A', '?', 'w', 's', '2' }, kHere[8] = { 'R', 'A', 'T', 'A', '!', 'w', 's', '2' };

#pragma pack(push, 1)
typedef struct Here {
    char     magic[8];
    uint64_t id;
    uint16_t port;
    uint8_t  people, locked;
    char     name[RATA_LAN_NAME], host[RATA_LAN_NAME];
} Here;
#pragma pack(pop)

static void wsa_ready(void)
{
    static volatile LONG once;
    WSADATA d;
    if (InterlockedCompareExchange(&once, 1, 0) == 0) WSAStartup(MAKEWORD(2, 2), &d);
}

static uint32_t now_ms(void) { return GetTickCount(); }

static double now_fine(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ---------------------------------------------------------------------------------------------
   Looking for workspaces
   --------------------------------------------------------------------------------------------- */

static struct {
    SRWLOCK       lock;
    HANDLE        th;
    volatile LONG stop;
    HWND          hwnd;
    UINT          msg;
    RataLanSpace  s[64];
    uint32_t      seen[64];
    int           n;
} g_look = { SRWLOCK_INIT, NULL, 0, NULL, 0, { { 0 } }, { 0 }, 0 };

/* The question goes out on every network of this computer, and to itself */
static void ask(SOCKET s)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port   = htons(RATA_LAN_PORT);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(s, kAsk, sizeof(kAsk), 0, (struct sockaddr*)&to, sizeof(to));
    INTERFACE_INFO inf[32];
    DWORD got = 0;
    if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, NULL, 0, inf, sizeof(inf), &got, NULL, NULL) != 0) got = 0;
    for (DWORD i = 0; i < got / sizeof(INTERFACE_INFO); ++i) {
        if (!(inf[i].iiFlags & IFF_UP) || (inf[i].iiFlags & IFF_LOOPBACK)) continue;
        const uint32_t ip = inf[i].iiAddress.AddressIn.sin_addr.s_addr, mask = inf[i].iiNetmask.AddressIn.sin_addr.s_addr;
        to.sin_addr.s_addr = ip | ~mask;
        sendto(s, kAsk, sizeof(kAsk), 0, (struct sockaddr*)&to, sizeof(to));
    }
}

static void clean_name(char* s)                                 /* it came from elsewhere */
{
    s[RATA_LAN_NAME - 1] = '\0';
    for (char* p = s; *p; ++p) if ((unsigned char)*p < 32u) *p = ' ';
}

static void heard(const Here* h, uint32_t ip)
{
    Here     c = *h;
    bool     changed = false;
    clean_name(c.name);
    clean_name(c.host);
    AcquireSRWLockExclusive(&g_look.lock);
    int i = 0;
    while (i < g_look.n && g_look.s[i].id != c.id) i++;
    if (i < 64) {
        RataLanSpace* s = &g_look.s[i];
        if (i == g_look.n) { memset(s, 0, sizeof(*s)); s->id = c.id; s->ip = ip; s->port = c.port; g_look.n++; changed = true; }
        /* this computer's own answers come by several ways: one that others can use is kept */
        if (s->ip == htonl(INADDR_LOOPBACK) && ip != s->ip) s->ip = ip;
        if (s->people != c.people || strcmp(s->name, c.name) || strcmp(s->host, c.host)) changed = true;
        s->people = c.people;
        s->locked = c.locked != 0;
        memcpy(s->name, c.name, sizeof(s->name));
        memcpy(s->host, c.host, sizeof(s->host));
        g_look.seen[i] = now_ms();
    }
    ReleaseSRWLockExclusive(&g_look.lock);
    if (changed) PostMessageW(g_look.hwnd, g_look.msg, 0, 0);
}

static DWORD WINAPI look_main(LPVOID p)
{
    (void)p;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL   yes = TRUE;
    DWORD  wait = 100;
    uint32_t last = now_ms() - 10000u;
    int      asked = 0;
    if (s == INVALID_SOCKET) return 0;
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof(yes));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&wait, sizeof(wait));
    while (!g_look.stop) {
        if (now_ms() - last >= (asked < 3 ? 200u : 1000u)) { last = now_ms(); asked++; ask(s); }
        Here h;
        struct sockaddr_in from;
        int fl = sizeof(from);
        const int r = recvfrom(s, (char*)&h, sizeof(h), 0, (struct sockaddr*)&from, &fl);
        if (r == (int)sizeof(h) && memcmp(h.magic, kHere, 8) == 0) heard(&h, from.sin_addr.s_addr);
        else if (r < 0 && WSAGetLastError() != WSAETIMEDOUT) Sleep(20);      /* "nobody listens there" comes as an error too */
        bool gone = false;
        AcquireSRWLockExclusive(&g_look.lock);
        for (int i = 0; i < g_look.n; ++i) {
            if (now_ms() - g_look.seen[i] < 3500u) continue;
            g_look.n--;
            g_look.s[i] = g_look.s[g_look.n]; g_look.seen[i] = g_look.seen[g_look.n];
            gone = true; --i;
        }
        ReleaseSRWLockExclusive(&g_look.lock);
        if (gone) PostMessageW(g_look.hwnd, g_look.msg, 0, 0);
    }
    closesocket(s);
    return 0;
}

void rata_lan_look(HWND hwnd, UINT msg, bool on)
{
    if (on == (g_look.th != NULL)) return;
    if (on) {
        wsa_ready();
        g_look.hwnd = hwnd; g_look.msg = msg; g_look.n = 0;
        InterlockedExchange(&g_look.stop, 0);
        g_look.th = CreateThread(NULL, 0, look_main, NULL, 0, NULL);
    } else {
        InterlockedExchange(&g_look.stop, 1);
        WaitForSingleObject(g_look.th, INFINITE);
        CloseHandle(g_look.th);
        g_look.th = NULL;
    }
}

static int by_name(const void* a, const void* b)
{
    const RataLanSpace *x = (const RataLanSpace*)a, *y = (const RataLanSpace*)b;
    const int c = strcmp(x->name, y->name);
    return c ? c : (x->id > y->id) - (x->id < y->id);
}

int rata_lan_spaces(RataLanSpace* out, int cap)
{
    AcquireSRWLockShared(&g_look.lock);
    const int n = g_look.n < cap ? g_look.n : cap;
    memcpy(out, g_look.s, (size_t)n * sizeof(*out));
    ReleaseSRWLockShared(&g_look.lock);
    qsort(out, (size_t)n, sizeof(*out), by_name);
    return n;
}

/* ---------------------------------------------------------------------------------------------
   Connections
   --------------------------------------------------------------------------------------------- */

typedef struct Peer {
    SOCKET   s;                        /* INVALID_SOCKET: free */
    WSAEVENT ev;
    uint32_t ip, since, heard, pinged;
    bool     open, trusted, leaving;
    uint8_t  meet;
    uint8_t  sid[RATA_SEAL_SID], mine[32], say[32];
    RataSeal tx, rx;
    uint64_t tx_no, rx_no;
    float    ping;
    uint8_t *in, *out;                 /* what arrived of the next message; what is left to send from at on */
    size_t   in_n, in_cap, out_n, out_at, out_cap;
} Peer;

struct RataLan {
    bool          host;
    HWND          hwnd;
    UINT          msg;
    CRITICAL_SECTION cs;               /* everything below */
    HANDLE        th;
    WSAEVENT      wake;
    volatile LONG stop;
    SOCKET        listen, udp;
    WSAEVENT      ev_listen, ev_udp;
    Here          here;
    uint32_t      ban[RATA_LAN_BANS];
    int           n_ban;
    char          pass[RATA_LAN_PASS];
    struct { uint32_t ip, at; int n; } wrong[32];
    Peer          p[RATA_LAN_PEERS + 1];
    RataLanMsg   *first, *last;
};

static void push(RataLan* l, int peer, uint8_t type, const void* data, uint32_t len)
{
    RataLanMsg* m = (RataLanMsg*)malloc(sizeof(RataLanMsg) + len + 1u);
    if (!m) return;
    m->next = NULL; m->peer = peer; m->len = len; m->type = type;
    if (len) memcpy(m->data, data, len);
    m->data[len] = 0;
    const bool idle = l->first == NULL;
    if (l->last) l->last->next = m; else l->first = m;
    l->last = m;
    if (idle) PostMessageW(l->hwnd, l->msg, 0, 0);
}

static void peer_free(RataLan* l, int i, bool tell)
{
    Peer* p = &l->p[i];
    if (p->s == INVALID_SOCKET) return;
    closesocket(p->s);
    p->s = INVALID_SOCKET;
    WSACloseEvent(p->ev);
    free(p->in); free(p->out);
    p->in = p->out = NULL;
    rata_seal_free(&p->tx);
    rata_seal_free(&p->rx);
    SecureZeroMemory(p->mine, sizeof(p->mine));
    const uint8_t why = l->host || !p->open || p->leaving ? RATA_LAN_OUT_GONE : p->meet == MEET_PROOF ? RATA_LAN_OUT_PASS : p->meet == MEET_KEYS ? RATA_LAN_OUT_WAIT : RATA_LAN_OUT_GONE;
    p->in_n = p->in_cap = p->out_n = p->out_at = p->out_cap = 0;
    if (tell) push(l, i, RATA_LAN_OUT, &why, 1);
}

static bool peer_take(RataLan* l, int i, SOCKET s, uint32_t ip)
{
    Peer* p = &l->p[i];
    BOOL  yes = TRUE;
    int   buf = 1 << 20;
    memset(p, 0, sizeof(*p));
    p->s  = s;
    p->ev = WSACreateEvent();
    p->ip = ip;
    p->ping = -1.0f;
    p->since = p->heard = p->pinged = now_ms();
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&yes, sizeof(yes));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&buf, sizeof(buf));
    return WSAEventSelect(s, p->ev, FD_READ | FD_WRITE | FD_CLOSE | FD_CONNECT) == 0;
}

/* What fits now; false: the connection is gone */
static bool flush(Peer* p)
{
    while (p->open && p->out_at < p->out_n) {
        const size_t left = p->out_n - p->out_at;
        const int    r = send(p->s, (const char*)p->out + p->out_at, left > (1u << 20) ? (1 << 20) : (int)left, 0);
        if (r < 0) return WSAGetLastError() == WSAEWOULDBLOCK;
        p->out_at += (size_t)r;
    }
    if (p->out_at >= p->out_n) p->out_at = p->out_n = 0;
    return true;
}

static void put_any(RataLan* l, int i, uint8_t type, const void* data, uint32_t len)
{
    Peer* p = &l->p[i];
    const size_t all = HEAD + len + (p->tx.k ? RATA_SEAL_TAG : 0u);
    if (p->out_at > 0 && p->out_n + all > p->out_cap) {
        memmove(p->out, p->out + p->out_at, p->out_n - p->out_at);
        p->out_n -= p->out_at; p->out_at = 0;
    }
    if (p->out_n + all > p->out_cap) {
        size_t cap = p->out_cap ? p->out_cap : 4096u;
        while (cap < p->out_n + all) cap *= 2u;
        uint8_t* q = cap <= MAX_QUEUE * 2u ? (uint8_t*)realloc(p->out, cap) : NULL;
        if (!q) { SetEvent(l->wake); p->leaving = true; p->out_n = p->out_at = 0; return; }       /* it can't keep up */
        p->out = q; p->out_cap = cap;
    }
    uint8_t* o = p->out + p->out_n;
    memcpy(o, &len, 4);
    o[4] = type;
    if (len) memcpy(o + HEAD, data, len);
    const bool ok = !p->tx.k || rata_seal_put(&p->tx, p->tx_no++, o, 4, o + 4, 1u + (size_t)len, o + HEAD + len);
    if (ok) p->out_n += all;
    if (!ok || !flush(p)) { p->leaving = true; p->out_n = p->out_at = 0; SetEvent(l->wake); }
}

static void put(RataLan* l, int i, uint8_t type, const void* data, uint32_t len, bool spare)
{
    const Peer* p = &l->p[i];
    if (p->s == INVALID_SOCKET || p->leaving || p->meet != MEET_DONE || (spare && p->out_n > 0)) return;
    put_any(l, i, type, data, len);
}

/* ---- wrong passwords ---- */

static bool must_wait(const RataLan* l, uint32_t ip)
{
    for (int i = 0; i < 32; ++i) if (l->wrong[i].ip == ip && l->wrong[i].n >= TRIES) return now_ms() - l->wrong[i].at < TRIES_MS;
    return false;
}

static void tried(RataLan* l, uint32_t ip, bool right)
{
    int k = 0;
    for (int i = 0; i < 32; ++i) {
        if (l->wrong[i].ip == ip) { k = i; break; }
        if (now_ms() - l->wrong[i].at > now_ms() - l->wrong[k].at) k = i;          /* the oldest */
    }
    if (l->wrong[k].ip != ip) { if (right) return; l->wrong[k].n = 0; }
    l->wrong[k].ip = ip;
    l->wrong[k].at = now_ms();
    l->wrong[k].n  = right ? 0 : l->wrong[k].n + 1;
}

static bool is_banned(const RataLan* l, uint32_t ip)
{
    for (int i = 0; i < l->n_ban; ++i) if (l->ban[i] == ip) return true;
    return false;
}

/* ---- the first messages ---- */

static bool meet_begin(RataLan* l, int i)                        /* host */
{
    Peer* p = &l->p[i];
    uint8_t d[RATA_SEAL_SID + 32];
    if (!rata_seal_random(p->sid, sizeof(p->sid)) || !rata_seal_half(l->pass, p->sid, p->mine, p->say)) return false;
    memcpy(d, p->sid, RATA_SEAL_SID);
    memcpy(d + RATA_SEAL_SID, p->say, 32);
    put_any(l, i, T_KEY, d, sizeof(d));
    return true;
}

static bool meet(RataLan* l, int i, uint8_t type, const uint8_t* d, uint32_t len)
{
    Peer* p = &l->p[i];
    if (p->meet == MEET_KEYS) {
        uint8_t tx[RATA_SEAL_KEY], rx[RATA_SEAL_KEY];
        if (type != T_KEY || len != (l->host ? 32u : RATA_SEAL_SID + 32u)) return false;
        if (!l->host) {
            memcpy(p->sid, d, RATA_SEAL_SID);
            d += RATA_SEAL_SID;
            if (!rata_seal_half(l->pass, p->sid, p->mine, p->say)) return false;
            put_any(l, i, T_KEY, p->say, 32u);
        }
        const bool ok = rata_seal_agree(p->sid, p->mine, p->say, d, l->host, tx, rx) && rata_seal_open(&p->tx, tx) && rata_seal_open(&p->rx, rx);
        SecureZeroMemory(tx, sizeof(tx));
        SecureZeroMemory(rx, sizeof(rx));
        SecureZeroMemory(p->mine, sizeof(p->mine));
        if (!ok) return false;
        p->meet = MEET_PROOF;
        if (!l->host) put_any(l, i, T_PROOF, NULL, 0u);
        return true;
    }
    if (type != T_PROOF) return false;
    p->meet = MEET_DONE;
    if (l->host) {
        put_any(l, i, T_PROOF, NULL, 0u);
        tried(l, p->ip, true);
        uint8_t q[5];
        memcpy(q, &p->ip, 4);
        q[4] = is_banned(l, p->ip);                             /* the user tells it, and sends it away */
        push(l, i, RATA_LAN_IN, q, 5);
    } else push(l, i, RATA_LAN_IN, &p->ip, 4);
    return true;
}

/* Reads what is there and takes out the whole messages; false: the connection is gone */
static bool receive(RataLan* l, int i)
{
    Peer* p = &l->p[i];
    for (int turns = 0; turns < 64; ++turns) {
        if (p->in_cap - p->in_n < 65536u) {
            const size_t cap = p->in_cap ? p->in_cap * 2u : 131072u;
            uint8_t* q = (uint8_t*)realloc(p->in, cap);
            if (!q) return false;
            p->in = q; p->in_cap = cap;
        }
        const int r = recv(p->s, (char*)p->in + p->in_n, (int)(p->in_cap - p->in_n > (1u << 24) ? (1u << 24) : p->in_cap - p->in_n), 0);
        if (r == 0) return false;
        if (r < 0) return WSAGetLastError() == WSAEWOULDBLOCK;
        p->in_n += (size_t)r;
        p->heard = now_ms();
        size_t at = 0;
        while (p->in_n - at >= HEAD) {
            uint32_t len;
            const size_t tail = p->rx.k ? RATA_SEAL_TAG : 0u;
            memcpy(&len, p->in + at, 4);
            if (len > (p->trusted && p->meet == MEET_DONE ? MAX_FRAME : MAX_EARLY)) return false;
            if (p->in_n - at < HEAD + (size_t)len + tail) break;
            uint8_t* o = p->in + at;
            if (tail && !rata_seal_get(&p->rx, p->rx_no++, o, 4, o + 4, 1u + (size_t)len, o + HEAD + len)) {
                if (l->host && p->meet == MEET_PROOF) tried(l, p->ip, false);
                return false;
            }
            const uint8_t  type = o[4];
            const uint8_t* d = o + HEAD;
            if (p->meet != MEET_DONE) { if (!meet(l, i, type, d, len)) return false; }
            else if (type == T_PING) put(l, i, T_PONG, d, len, false);
            else if (type == T_PONG && len == 8u) {
                double t;
                memcpy(&t, d, 8);
                const float ms = (float)(now_fine() - t);
                p->ping = p->ping < 0.0f ? ms : p->ping + 0.3f * (ms - p->ping);
            } else if (type >= 16u) push(l, i, type, d, len);
            at += HEAD + len + tail;
        }
        if (at) { memmove(p->in, p->in + at, p->in_n - at); p->in_n -= at; }
    }
    WSASetEvent(p->ev);                                         /* more to read, after the others */
    return true;
}

static void arrivals(RataLan* l)
{
    for (;;) {
        struct sockaddr_in from;
        int fl = sizeof(from);
        SOCKET s = accept(l->listen, (struct sockaddr*)&from, &fl);
        if (s == INVALID_SOCKET) return;
        int i = 1, same = 0;
        for (int k = 1; k <= RATA_LAN_PEERS; ++k) if (l->p[k].s != INVALID_SOCKET && !l->p[k].trusted && l->p[k].ip == from.sin_addr.s_addr) same++;
        while (i <= RATA_LAN_PEERS && l->p[i].s != INVALID_SOCKET) i++;
        if (i > RATA_LAN_PEERS || same >= 4 || must_wait(l, from.sin_addr.s_addr)) { closesocket(s); continue; }
        if (!peer_take(l, i, s, from.sin_addr.s_addr)) { peer_free(l, i, false); continue; }
        l->p[i].open = true;
        if (!meet_begin(l, i)) peer_free(l, i, false);
    }
}

static void answers(RataLan* l)
{
    for (;;) {
        char q[64];
        struct sockaddr_in from;
        int fl = sizeof(from);
        const int r = recvfrom(l->udp, q, sizeof(q), 0, (struct sockaddr*)&from, &fl);
        if (r < 0 && WSAGetLastError() == WSAECONNRESET) continue;
        if (r < 0) return;
        if (r == (int)sizeof(kAsk) && memcmp(q, kAsk, sizeof(kAsk)) == 0)
            sendto(l->udp, (const char*)&l->here, sizeof(l->here), 0, (struct sockaddr*)&from, fl);
    }
}

static DWORD WINAPI lan_main(LPVOID arg)
{
    RataLan* l = (RataLan*)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    while (!l->stop) {
        WSAEVENT ev[RATA_LAN_PEERS + 4];
        DWORD n = 0;
        ev[n++] = l->wake;
        EnterCriticalSection(&l->cs);
        if (l->ev_listen) ev[n++] = l->ev_listen;
        if (l->ev_udp)    ev[n++] = l->ev_udp;
        for (int i = 0; i <= RATA_LAN_PEERS; ++i) if (l->p[i].s != INVALID_SOCKET) ev[n++] = l->p[i].ev;
        LeaveCriticalSection(&l->cs);
        WSAWaitForMultipleEvents(n, ev, FALSE, 250, FALSE);
        EnterCriticalSection(&l->cs);
        WSAResetEvent(l->wake);
        if (l->host) {
            WSANETWORKEVENTS e;
            WSAEnumNetworkEvents(l->listen, l->ev_listen, &e);
            arrivals(l);
            if (l->ev_udp) { WSAEnumNetworkEvents(l->udp, l->ev_udp, &e); answers(l); }
        }
        for (int i = 0; i <= RATA_LAN_PEERS; ++i) {
            Peer* p = &l->p[i];
            if (p->s == INVALID_SOCKET) continue;
            WSANETWORKEVENTS e;
            bool ok = WSAEnumNetworkEvents(p->s, p->ev, &e) == 0;
            if (ok && (e.lNetworkEvents & FD_CONNECT) && !p->open) {
                if (e.iErrorCode[FD_CONNECT_BIT]) ok = false;
                else { p->open = true; p->heard = now_ms(); }
            }
            if (ok && p->open) ok = receive(l, i) && flush(p);
            const uint32_t t = now_ms();
            if (ok && p->open && t - p->pinged >= PING_MS) {
                const double f = now_fine();
                p->pinged = t;
                put(l, i, T_PING, &f, 8, false);
            }
            if (t - p->heard > DEAD_MS || (!p->open && t - p->since > HELLO_MS) || (l->host && !p->trusted && t - p->since > HELLO_MS)) ok = false;
            if (p->leaving && (p->out_n == 0 || t - p->since > DEAD_MS)) { shutdown(p->s, SD_SEND); ok = false; }
            if (!ok) peer_free(l, i, true);
        }
        LeaveCriticalSection(&l->cs);
    }
    return 0;
}

static RataLan* lan_new(HWND hwnd, UINT msg)
{
    wsa_ready();
    RataLan* l = (RataLan*)calloc(1, sizeof(*l));
    if (!l) return NULL;
    InitializeCriticalSection(&l->cs);
    l->hwnd = hwnd; l->msg = msg;
    l->listen = l->udp = INVALID_SOCKET;
    for (int i = 0; i <= RATA_LAN_PEERS; ++i) l->p[i].s = INVALID_SOCKET;
    l->wake = WSACreateEvent();
    return l;
}

static void copy_pass(RataLan* l, const char* s) { strncpy(l->pass, s, sizeof(l->pass) - 1u); }

static void copy_name(char* o, const char* s)
{
    size_t n = strlen(s);
    if (n >= RATA_LAN_NAME) { n = RATA_LAN_NAME - 1u; while (n > 0 && ((unsigned char)s[n] & 0xC0u) == 0x80u) --n; }
    memset(o, 0, RATA_LAN_NAME);
    memcpy(o, s, n);
}

RataLan* rata_lan_host(HWND hwnd, UINT msg, const char* name, const char* user, const char* password, const uint32_t* ban, int n_ban)
{
    RataLan* l = lan_new(hwnd, msg);
    if (!l) return NULL;
    l->host = true;
    copy_pass(l, password);
    rata_lan_ban(l, ban, n_ban);
    struct sockaddr_in a;
    int  al = sizeof(a);
    BOOL yes = TRUE;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port   = htons(RATA_LAN_PORT);                        /* the known one when it is free, so a firewall rule can name it */
    l->listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    setsockopt(l->listen, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&yes, sizeof(yes));
    bool ok = bind(l->listen, (struct sockaddr*)&a, sizeof(a)) == 0;
    if (!ok) { a.sin_port = 0; ok = bind(l->listen, (struct sockaddr*)&a, sizeof(a)) == 0; }
    ok = ok && listen(l->listen, 8) == 0 && getsockname(l->listen, (struct sockaddr*)&a, &al) == 0;
    l->ev_listen = WSACreateEvent();
    ok = ok && WSAEventSelect(l->listen, l->ev_listen, FD_ACCEPT) == 0;
    memcpy(l->here.magic, kHere, 8);
    LARGE_INTEGER t;
    FILETIME ft;
    QueryPerformanceCounter(&t);
    GetSystemTimeAsFileTime(&ft);
    l->here.id = (((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) ^ ((uint64_t)t.QuadPart << 20) ^ ((uint64_t)GetCurrentProcessId() << 44);
    l->here.port   = ntohs(a.sin_port);
    l->here.people = 1;
    l->here.locked = l->pass[0] != 0;
    copy_name(l->here.name, name);
    copy_name(l->here.host, user);
    if (ok) {                                                   /* several hosts of one computer all hear the question */
        l->udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        setsockopt(l->udp, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port   = htons(RATA_LAN_PORT);
        ok = bind(l->udp, (struct sockaddr*)&a, sizeof(a)) == 0;
        l->ev_udp = WSACreateEvent();
        ok = ok && WSAEventSelect(l->udp, l->ev_udp, FD_READ) == 0;
    }
    if (ok) l->th = CreateThread(NULL, 0, lan_main, l, 0, NULL);
    if (!l->th) { rata_lan_close(l); return NULL; }
    return l;
}

RataLan* rata_lan_join(HWND hwnd, UINT msg, uint32_t ip, uint16_t port, const char* password)
{
    RataLan* l = lan_new(hwnd, msg);
    if (!l) return NULL;
    copy_pass(l, password);
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = ip;
    a.sin_port   = htons(port);
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    bool ok = s != INVALID_SOCKET && peer_take(l, 0, s, ip);
    if (ok) l->p[0].trusted = true;
    ok = ok && (connect(s, (struct sockaddr*)&a, sizeof(a)) == 0 || WSAGetLastError() == WSAEWOULDBLOCK);
    if (ok) l->th = CreateThread(NULL, 0, lan_main, l, 0, NULL);
    if (!l->th) { rata_lan_close(l); return NULL; }
    return l;
}

void rata_lan_close(RataLan* l)
{
    if (!l) return;
    /* a moment for the last words */
    for (int t = 0; t < 20 && l->th; ++t) {
        bool left = false;
        EnterCriticalSection(&l->cs);
        for (int i = 0; i <= RATA_LAN_PEERS; ++i) left = left || (l->p[i].s != INVALID_SOCKET && l->p[i].open && l->p[i].out_n > 0);
        LeaveCriticalSection(&l->cs);
        if (!left) break;
        Sleep(10);
    }
    InterlockedExchange(&l->stop, 1);
    WSASetEvent(l->wake);
    if (l->th) { WaitForSingleObject(l->th, INFINITE); CloseHandle(l->th); }
    for (int i = 0; i <= RATA_LAN_PEERS; ++i) peer_free(l, i, false);
    if (l->listen != INVALID_SOCKET) closesocket(l->listen);
    if (l->udp != INVALID_SOCKET) closesocket(l->udp);
    if (l->ev_listen) WSACloseEvent(l->ev_listen);
    if (l->ev_udp) WSACloseEvent(l->ev_udp);
    WSACloseEvent(l->wake);
    while (l->first) { RataLanMsg* m = l->first; l->first = m->next; free(m); }
    DeleteCriticalSection(&l->cs);
    SecureZeroMemory(l->pass, sizeof(l->pass));
    free(l);
}

RataLanMsg* rata_lan_next(RataLan* l)
{
    EnterCriticalSection(&l->cs);
    RataLanMsg* m = l->first;
    if (m) { l->first = m->next; if (!l->first) l->last = NULL; }
    LeaveCriticalSection(&l->cs);
    return m;
}

void rata_lan_send(RataLan* l, int peer, int except, uint8_t type, const void* data, uint32_t len, bool spare)
{
    EnterCriticalSection(&l->cs);
    if (peer >= 0) { if (peer <= RATA_LAN_PEERS) put(l, peer, type, data, len, spare); }
    else for (int i = 0; i <= RATA_LAN_PEERS; ++i) if (i != except && l->p[i].trusted) put(l, i, type, data, len, spare);
    LeaveCriticalSection(&l->cs);
}

void rata_lan_trust(RataLan* l, int peer)
{
    EnterCriticalSection(&l->cs);
    if (peer >= 0 && peer <= RATA_LAN_PEERS) l->p[peer].trusted = true;
    LeaveCriticalSection(&l->cs);
}

void rata_lan_drop(RataLan* l, int peer)
{
    EnterCriticalSection(&l->cs);
    if (peer >= 0 && peer <= RATA_LAN_PEERS && l->p[peer].s != INVALID_SOCKET) { l->p[peer].leaving = true; l->p[peer].since = now_ms(); }
    LeaveCriticalSection(&l->cs);
    WSASetEvent(l->wake);
}

uint32_t rata_lan_ip(RataLan* l, int peer)
{
    EnterCriticalSection(&l->cs);
    const uint32_t ip = peer >= 0 && peer <= RATA_LAN_PEERS ? l->p[peer].ip : 0u;
    LeaveCriticalSection(&l->cs);
    return ip;
}

void rata_lan_ban(RataLan* l, const uint32_t* ban, int n_ban)
{
    EnterCriticalSection(&l->cs);
    l->n_ban = n_ban < RATA_LAN_BANS ? n_ban : RATA_LAN_BANS;
    if (l->n_ban > 0) memcpy(l->ban, ban, (size_t)l->n_ban * sizeof(l->ban[0]));
    LeaveCriticalSection(&l->cs);
}

void rata_lan_people(RataLan* l, int n)
{
    EnterCriticalSection(&l->cs);
    l->here.people = (uint8_t)n;
    LeaveCriticalSection(&l->cs);
}

float rata_lan_ping(RataLan* l, int peer)
{
    EnterCriticalSection(&l->cs);
    const float p = peer >= 0 && peer <= RATA_LAN_PEERS && l->p[peer].s != INVALID_SOCKET ? l->p[peer].ping : -1.0f;
    LeaveCriticalSection(&l->cs);
    return p;
}
