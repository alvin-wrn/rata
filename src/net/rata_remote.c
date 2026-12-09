#include <winsock2.h>
#include <ws2tcpip.h>
#include <avrt.h>

#include "net/rata_remote.h"
#include "net/rata_seal.h"

#include <stdlib.h>
#include <string.h>

#define MAGIC      0x32415452u             /* RTA2 */
#define KEY_MS     400u                    /* a new key is understood at once, and used this much later */
#define RUNS       4
#define WINDOW     1024u                   /* packets that may come late */
#define PART       80u                     /* frames of a piece of sound: two of them fit in a packet */
#define IN_PARTS   1024u                   /* power of two: 1.7 s at 48 kHz */
#define OUT_PARTS  256u
#define WANT_MS    200u
#define KEEP_MS    1500u                   /* nobody asked for it for this long: nobody wants it */
#define AWAY_MS    4000u
#define GAP_MAX    9600u                   /* a longer hole is not filled: it starts over */
#define CHUNK      1300u
#define VID_HIST   64                      /* frames kept to send a piece again */
#define VID_WAIT   32                      /* frames that may be arriving at once */
#define VID_QUEUE  32
#define VID_MAX    (16u * 1024u * 1024u)
#define GIVE_UP_MS 300u

enum { P_HELLO = 1, P_WANT, P_SOUND, P_PIC, P_AGAIN, P_KEY };

#pragma pack(push, 1)
/* Before everything, in clear. run: each time someone starts or gets a new key, and with it the key of those
   packets comes out of the shared one; no: never twice in a run */
typedef struct Cover { uint32_t magic; uint64_t run, no; } Cover;
typedef struct Head  { uint32_t magic; uint8_t type, flags; uint16_t n; } Head;
typedef struct Sound { Head h; uint32_t id, rate, run; uint64_t at; int64_t t; uint16_t before, pad; } Sound;     /* at: first frame of the second piece; n: frames of it */
typedef struct Pic   { Head h; uint32_t id, no, size; uint16_t chunk, w, hh, pad; uint32_t run; int64_t t; } Pic;
typedef struct Again { Head h; uint32_t id, no; uint16_t chunk[64]; } Again;                                       /* n of them */
typedef struct Clock { Head h; int64_t t1, t2; } Clock;                                                            /* flags 0: what time is it? 1: t2 */
typedef struct Key   { Head h; uint32_t id; } Key;
#pragma pack(pop)
enum { F_OLD_ZERO = 1, F_NEW_ZERO = 2, F_KEY = 1 };

typedef struct Part { int64_t t; uint32_t n; bool zero, lost; float lr[PART * 2u]; } Part;

struct RataRemoteIn {
    struct RataRemoteIn* next;
    int           from;
    uint32_t      id, run;
    volatile LONG rate, dead;
    HANDLE        first;
    uint64_t      pos;                     /* the next frame that is missing */
    bool          on, gap;
    float         last[2];
    volatile LONG rp, wp;
    DWORD         heard;
    Part          part[IN_PARTS];
};

struct RataRemoteOut {
    struct RataRemoteOut* next;
    uint32_t      id, rate, run;
    uint64_t      at;
    volatile LONG rp, wp;
    Part          old;                     /* tx: the one before */
    Part          part[OUT_PARTS];
};

typedef struct Frame { uint8_t* data; uint8_t* got; uint32_t no, size, run; uint16_t chunks, left, top, w, h; bool key, used; int64_t t; DWORD since, asked; } Frame;

struct RataRemoteVid {
    struct RataRemoteVid* next;
    int           from;
    uint32_t      id, run, want;           /* want: the number of the next frame to give */
    bool          on, sync;                /* sync: waits for one that can be read alone */
    DWORD         key_at;
    Frame         f[VID_WAIT];
    RataRemotePic q[VID_QUEUE];
    int           q0, qn;
    HANDLE        ev;
};

typedef struct Hist { uint32_t id; bool used; uint32_t no, run, at; volatile LONG key_wanted; Frame f[VID_HIST]; DWORD last; } Hist;

typedef struct Peer {
    struct sockaddr_in to;
    bool     on;
    /* Its clock: when one of its moments was here, at the latest. The least of the last seconds is the way with no wait */
    int64_t  off, off_now, off_prev;
    bool     off_on;
    DWORD    off_at, heard;
    /* The same asked directly, for the pictures: theirs less this one, from the quickest answer of the last seconds */
    int64_t  clk, trip;
    bool     clk_on;
    DWORD    trip_at;
    /* What it wants of here */
    uint32_t* want;
    DWORD*   want_at;
    int      n_want, cap_want;
} Peer;

/* What someone sends, as it is opened */
typedef struct Run { bool used; uint64_t id, top; uint64_t seen[WINDOW / 64u]; RataSeal k; } Run;
typedef struct Runs { Run r[RUNS]; int next; } Runs;

#define MAX_HIST 32

static struct {
    SRWLOCK       lock;                    /* the lists, the peers and what they want. Never taken by the audio thread */
    SRWLOCK       vlock;                   /* pictures that were sent */
    SOCKET        s;
    uint16_t      port;
    HWND          hwnd;
    UINT          msg;
    HANDLE        rx, tx, ev;
    volatile LONG stop;
    Peer          p[RATA_REMOTE_PEOPLE];
    Runs          runs[RATA_REMOTE_PEOPLE];
    uint8_t       key[2][RATA_SEAL_KEY];   /* the last and the one before */
    bool          key_on[2];
    SRWLOCK       klock;                   /* below: what is sent with */
    RataSeal      seal;
    uint64_t      tx_run, tx_no;
    uint8_t       tx_key[RATA_SEAL_KEY];   /* the next one, from tx_at on */
    bool          tx_new;
    DWORD         tx_at;
    RataRemoteIn* in;
    RataRemoteOut* out;
    RataRemoteVid* vid;
    Hist*         hist[MAX_HIST];
    DWORD         want_at;
    volatile LONG want_now;
    int           loss;
    uint32_t      rnd;
} g = { .lock = SRWLOCK_INIT, .vlock = SRWLOCK_INIT, .klock = SRWLOCK_INIT, .s = INVALID_SOCKET };

static LONG lget(const volatile LONG* v) { return InterlockedCompareExchange((volatile LONG*)v, 0, 0); }

static int64_t now_hns(void)
{
    LARGE_INTEGER q, f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&q);
    return (q.QuadPart / f.QuadPart) * 10000000 + (q.QuadPart % f.QuadPart) * 10000000 / f.QuadPart;
}

static uint32_t fresh_run(void)
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return (uint32_t)q.QuadPart * 2654435761u | 1u;
}

static Head head(int type, int flags, uint32_t n) { return (Head){ MAGIC, (uint8_t)type, (uint8_t)flags, (uint16_t)n }; }

/* ---- closed to others ---- */

static bool run_key(const uint8_t* key, uint64_t run, RataSeal* k)
{
    uint8_t l[16] = { 'R', 'A', 'T', 'A', ' ', 'U', 'D', 'P' }, o[RATA_SEAL_KEY];
    memcpy(l + 8, &run, 8);
    const bool ok = rata_seal_derive(key, l, sizeof(l), o) && rata_seal_open(k, o);
    SecureZeroMemory(o, sizeof(o));
    return ok;
}

/* d: room for the cover, the n bytes and the tag */
static bool cover(uint8_t* d, int n)
{
    Cover c = { MAGIC, 0u, 0u };
    AcquireSRWLockExclusive(&g.klock);
    if (g.tx_new && (!g.seal.k || (int32_t)(GetTickCount() - g.tx_at) >= 0)) {
        g.tx_new = false;
        g.tx_no  = 0u;
        if (!rata_seal_random(&g.tx_run, 8) || !run_key(g.tx_key, g.tx_run, &g.seal)) rata_seal_free(&g.seal);
    }
    c.run = g.tx_run; c.no = ++g.tx_no;
    memcpy(d, &c, sizeof(c));
    const bool ok = rata_seal_put(&g.seal, c.no, d, sizeof(c), d + sizeof(c), (size_t)n, d + sizeof(c) + n);
    ReleaseSRWLockExclusive(&g.klock);
    return ok;
}

static void runs_free(Runs* r)
{
    for (int i = 0; i < RUNS; ++i) rata_seal_free(&r->r[i].k);
    memset(r, 0, sizeof(*r));
}

/* Opened in place, and only once: one that was copied on the way and comes again is not taken. Under lock */
static bool uncover(Runs* r, uint8_t* d, int n)
{
    Cover c;
    memcpy(&c, d, sizeof(c));
    uint8_t*     x = d + sizeof(c);
    const size_t len = (size_t)n - sizeof(c) - RATA_SEAL_TAG;
    Run* q = NULL;
    for (int i = 0; i < RUNS; ++i) if (r->r[i].used && r->r[i].id == c.run) q = &r->r[i];
    if (q) {
        if (c.no + WINDOW <= q->top || (c.no <= q->top && (q->seen[c.no % WINDOW / 64u] >> (c.no % 64u) & 1u))) return false;
        if (!rata_seal_get(&q->k, c.no, d, sizeof(c), x, len, x + len)) return false;
    } else {
        RataSeal k = { NULL };
        uint8_t  was[2048];
        bool     ok = false;
        memcpy(was, x, len);
        for (int i = 0; i < 2 && !ok; ++i) {
            if (!g.key_on[i] || !run_key(g.key[i], c.run, &k)) continue;
            ok = rata_seal_get(&k, c.no, d, sizeof(c), x, len, x + len);
            if (!ok) memcpy(x, was, len);
        }
        if (!ok) { rata_seal_free(&k); return false; }
        q = &r->r[r->next];
        r->next = (r->next + 1) % RUNS;
        rata_seal_free(&q->k);
        memset(q, 0, sizeof(*q));
        q->used = true; q->id = c.run; q->k = k;
    }
    if (c.no > q->top) {
        if (c.no - q->top >= WINDOW) memset(q->seen, 0, sizeof(q->seen));
        else for (uint64_t i = q->top + 1u; i <= c.no; ++i) q->seen[i % WINDOW / 64u] &= ~((uint64_t)1 << (i % 64u));
        q->top = c.no;
    }
    q->seen[c.no % WINDOW / 64u] |= (uint64_t)1 << (c.no % 64u);
    return true;
}

void rata_remote_key(const uint8_t* key)
{
    if (!key) return;
    AcquireSRWLockExclusive(&g.lock);
    if (!g.key_on[0] || memcmp(g.key[0], key, RATA_SEAL_KEY) != 0) {
        memcpy(g.key[1], g.key[0], RATA_SEAL_KEY);
        g.key_on[1] = g.key_on[0];
        memcpy(g.key[0], key, RATA_SEAL_KEY);
        g.key_on[0] = true;
        AcquireSRWLockExclusive(&g.klock);
        memcpy(g.tx_key, key, RATA_SEAL_KEY);
        g.tx_new = true;
        g.tx_at  = GetTickCount() + KEY_MS;
        ReleaseSRWLockExclusive(&g.klock);
    }
    ReleaseSRWLockExclusive(&g.lock);
}

static void send_to(const Peer* p, const void* a, int an, const void* b, int bn)
{
    uint8_t d[sizeof(Cover) + 1600 + RATA_SEAL_TAG];
    if (an + bn > 1600) return;
    memcpy(d + sizeof(Cover), a, (size_t)an);
    if (bn) memcpy(d + sizeof(Cover) + an, b, (size_t)bn);
    if (!cover(d, an + bn)) return;                                /* no key yet */
    if (g.loss) { g.rnd = g.rnd * 1664525u + 1013904223u; if ((int)(g.rnd >> 8) % 1000 < g.loss) return; }
    WSABUF w = { (ULONG)(sizeof(Cover) + RATA_SEAL_TAG) + (ULONG)(an + bn), (char*)d };
    DWORD  sent = 0;
    for (int k = 0; k < 20; ++k) {
        if (WSASendTo(g.s, &w, 1, &sent, 0, (const struct sockaddr*)&p->to, sizeof(p->to), NULL, NULL) == 0) return;
        if (WSAGetLastError() != WSAEWOULDBLOCK && WSAGetLastError() != WSAENOBUFS) return;
        Sleep(1);
    }
}

/* ---- what is asked for ---- */

static int wanted_at(const Peer* p, uint32_t id)
{
    for (int i = 0; i < p->n_want; ++i) if (p->want[i] == id) return i;
    return -1;
}

static int id_cmp(const void* a, const void* b) { const uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b; return (x > y) - (x < y); }

int rata_remote_asked(uint32_t* ids, int cap)
{
    int n = 0;
    AcquireSRWLockShared(&g.lock);
    for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i) for (int k = 0; k < g.p[i].n_want && n < cap; ++k) ids[n++] = g.p[i].want[k];
    ReleaseSRWLockShared(&g.lock);
    qsort(ids, (size_t)n, sizeof(uint32_t), id_cmp);
    int m = 0;
    for (int i = 0; i < n; ++i) if (i == 0 || ids[i] != ids[i - 1]) ids[m++] = ids[i];
    return m;
}

static void want_in(Peer* p, const uint32_t* id, int n)           /* under lock */
{
    bool fresh = false;
    for (int i = 0; i < n; ++i) {
        uint32_t v;
        memcpy(&v, id + i, 4);
        int k = wanted_at(p, v);
        if (k < 0) {
            if (p->n_want == p->cap_want) {
                const int cap = p->cap_want ? p->cap_want * 2 : 32;
                if (cap > 4096) return;
                uint32_t* w = (uint32_t*)realloc(p->want, (size_t)cap * sizeof(uint32_t));
                if (w) p->want = w;
                DWORD* a = (DWORD*)realloc(p->want_at, (size_t)cap * sizeof(DWORD));
                if (a) p->want_at = a;
                if (!w || !a) return;
                p->cap_want = cap;
            }
            k = p->n_want++;
            p->want[k] = v;
            fresh = true;
        }
        p->want_at[k] = GetTickCount();
    }
    if (fresh) PostMessageW(g.hwnd, g.msg, 0, 0);
}

static void tell_wants(void)                                       /* rx thread, under lock */
{
    const DWORD now = GetTickCount();
    if (!InterlockedExchange(&g.want_now, 0) && now - g.want_at < WANT_MS) return;
    g.want_at = now;
    bool gone = false;
    for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i) {
        Peer* p = &g.p[i];
        for (int k = 0; k < p->n_want; ++k) {
            if (now - p->want_at[k] < KEEP_MS) continue;
            p->n_want--;
            p->want[k] = p->want[p->n_want]; p->want_at[k] = p->want_at[p->n_want];
            gone = true; --k;
        }
        if (!p->on) continue;
        uint32_t ids[320];
        int n = 0;
        for (const RataRemoteIn* s = g.in; s; s = s->next) {
            if (s->from != i) continue;
            ids[n++] = s->id;
            if (n == 320) { const Head h = head(P_WANT, 0, 320u); send_to(p, &h, sizeof(h), ids, n * 4); n = 0; }
        }
        for (const RataRemoteVid* v = g.vid; v; v = v->next) if (v->from == i && n < 320) ids[n++] = v->id;
        const Clock c = { head(P_HELLO, 0, 0u), now_hns(), 0 };
        send_to(p, &c, sizeof(c), NULL, 0);
        const Head h = head(P_WANT, 0, (uint32_t)n);              /* with nothing too: it opens the way through the firewall */
        send_to(p, &h, sizeof(h), ids, n * 4);
    }
    if (gone) PostMessageW(g.hwnd, g.msg, 0, 0);
}

static void clock_in(Peer* p, const uint8_t* d, int len, int64_t now)
{
    Clock c;
    if (len < (int)sizeof(c)) return;
    memcpy(&c, d, sizeof(c));
    if (!c.h.flags) { c.h.flags = 1u; c.t2 = now; send_to(p, &c, sizeof(c), NULL, 0); return; }
    const int64_t  trip = now - c.t1;
    const DWORD    ms   = GetTickCount();
    if (trip < 0 || trip > 10000000) return;
    if (p->clk_on && trip > p->trip && ms - p->trip_at < 8000u) return;
    p->clk = c.t2 - (c.t1 + now) / 2; p->trip = trip; p->trip_at = ms; p->clk_on = true;
}

/* ---- sound that arrives ---- */

static Part* in_room(RataRemoteIn* s)
{
    return (uint32_t)(s->wp - lget(&s->rp)) < IN_PARTS ? &s->part[(uint32_t)s->wp & (IN_PARTS - 1u)] : NULL;
}

static void in_put(RataRemoteIn* s, const float* lr, uint32_t n, int64_t t)
{
    Part* p = in_room(s);
    if (!p || n == 0u || n > PART) return;                        /* nobody reads it: it goes on later */
    p->t = t; p->n = n; p->zero = !lr; p->lost = s->gap;
    if (lr) memcpy(p->lr, lr, (size_t)n * 8u); else memset(p->lr, 0, (size_t)n * 8u);
    if (s->gap) {                                                 /* comes back without a click */
        for (uint32_t i = 0; i < n && i < 48u; ++i) { const float a = (float)(i + 1u) / 48.0f; p->lr[2u * i] *= a; p->lr[2u * i + 1u] *= a; }
        s->gap = false;
    }
    s->last[0] = p->lr[2u * n - 2u]; s->last[1] = p->lr[2u * n - 1u];
    InterlockedExchange(&s->wp, s->wp + 1);
}

/* What never came: what there was goes down to silence */
static void in_hole(RataRemoteIn* s, uint32_t n, int64_t t, uint32_t rate)
{
    float lr[PART * 2u], a = s->last[0], b = s->last[1];
    while (n) {
        const uint32_t k = n < PART ? n : PART;
        for (uint32_t i = 0; i < k; ++i) { lr[2u * i] = a; lr[2u * i + 1u] = b; a *= 0.93f; b *= 0.93f; }
        in_put(s, lr, k, t);
        t += (int64_t)k * 10000000 / rate;
        n -= k;
    }
    s->gap = true;
}

static void sound_in(Peer* p, int no, const uint8_t* d, int len, int64_t now)
{
    Sound m;
    if (len < (int)sizeof(m)) return;
    memcpy(&m, d, sizeof(m));
    const uint32_t n = m.h.n, old = m.before;
    const bool oz = (m.h.flags & F_OLD_ZERO) != 0, nz = (m.h.flags & F_NEW_ZERO) != 0;
    const int  need = (int)sizeof(m) + (oz ? 0 : (int)old * 8) + (nz ? 0 : (int)n * 8);
    if (n == 0u || n > PART || old > PART || len != need || m.rate < 8000u || m.rate > 400000u) return;

    const int64_t off = now - m.t;                                /* its clock against this one */
    const DWORD   ms  = GetTickCount();
    if (!p->off_on || off < p->off_now) p->off_now = off;
    if (!p->off_on) { p->off_prev = off; p->off_at = ms; p->off_on = true; }
    if (ms - p->off_at > 1000u) { p->off_prev = p->off_now; p->off_now = off; p->off_at = ms; }
    p->off = p->off_now < p->off_prev ? p->off_now : p->off_prev;

    static float a[PART * 2u], b[PART * 2u];
    d += sizeof(m);
    if (!oz && old) { memcpy(a, d, (size_t)old * 8u); d += (size_t)old * 8u; }
    if (!nz) memcpy(b, d, (size_t)n * 8u);
    const int64_t hz = (int64_t)m.rate, t = m.t + p->off;          /* when the last frame happened, here */
    for (RataRemoteIn* s = g.in; s; s = s->next) {
        if (s->from != no || s->id != m.id) continue;
        s->heard = ms;
        if (s->rate && (uint32_t)s->rate != m.rate) { InterlockedExchange(&s->dead, 1); continue; }
        if (!s->rate) { InterlockedExchange(&s->rate, (LONG)m.rate); SetEvent(s->first); }
        if (!s->on || s->run != m.run || m.at > s->pos + GAP_MAX) { s->gap = s->on; s->on = true; s->run = m.run; s->pos = m.at; }
        if (s->pos >= m.at + n) continue;                          /* was here before */
        if (s->pos + old < m.at) { const uint32_t k = (uint32_t)(m.at - old - s->pos); in_hole(s, k, t - (int64_t)(n + old + k) * 10000000 / hz, m.rate); s->pos = m.at - old; }
        if (s->pos < m.at) {
            const uint32_t skip = old - (uint32_t)(m.at - s->pos);
            in_put(s, oz ? NULL : a + 2u * skip, old - skip, t - (int64_t)(n + old - skip) * 10000000 / hz);
            s->pos = m.at;
        }
        const uint32_t skip = (uint32_t)(s->pos - m.at);
        in_put(s, nz ? NULL : b + 2u * skip, n - skip, t - (int64_t)(n - skip) * 10000000 / hz);
        s->pos = m.at + n;
    }
}

RataRemoteIn* rata_remote_in_open(int from, uint32_t id)
{
    if (from < 0 || from >= RATA_REMOTE_PEOPLE || g.s == INVALID_SOCKET) return NULL;
    RataRemoteIn* s = (RataRemoteIn*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->from = from; s->id = id;
    s->first = CreateEventW(NULL, TRUE, FALSE, NULL);
    s->heard = GetTickCount();
    AcquireSRWLockExclusive(&g.lock);
    const bool on = g.p[from].on;
    if (on) { s->next = g.in; g.in = s; }
    ReleaseSRWLockExclusive(&g.lock);
    if (!on) { CloseHandle(s->first); free(s); return NULL; }
    InterlockedExchange(&g.want_now, 1);
    return s;
}

void rata_remote_in_close(RataRemoteIn* s)
{
    if (!s) return;
    AcquireSRWLockExclusive(&g.lock);
    for (RataRemoteIn** q = &g.in; *q; q = &(*q)->next) if (*q == s) { *q = s->next; break; }
    ReleaseSRWLockExclusive(&g.lock);
    CloseHandle(s->first);
    free(s);
}

uint32_t rata_remote_in_rate(RataRemoteIn* s, DWORD wait) { if (!lget(&s->rate)) WaitForSingleObject(s->first, wait); return (uint32_t)lget(&s->rate); }
bool     rata_remote_in_dead(const RataRemoteIn* s)       { return lget(&s->dead) != 0; }

const float* rata_remote_in_next(RataRemoteIn* s, uint32_t* n, int64_t* t, bool* lost)
{
    if (lget(&s->wp) == s->rp) return NULL;
    const Part* p = &s->part[(uint32_t)s->rp & (IN_PARTS - 1u)];
    *n = p->n; *t = p->t; *lost = p->lost;
    return p->lr;
}

void rata_remote_in_done(RataRemoteIn* s) { InterlockedExchange(&s->rp, s->rp + 1); }

/* ---- sound that leaves ---- */

RataRemoteOut* rata_remote_out_open(uint32_t id, uint32_t rate)
{
    if (g.s == INVALID_SOCKET) return NULL;
    RataRemoteOut* o = (RataRemoteOut*)calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->id = id; o->rate = rate; o->run = fresh_run();
    AcquireSRWLockExclusive(&g.lock);
    o->next = g.out;
    g.out = o;
    ReleaseSRWLockExclusive(&g.lock);
    return o;
}

void rata_remote_out_close(RataRemoteOut* o)
{
    if (!o) return;
    AcquireSRWLockExclusive(&g.lock);
    for (RataRemoteOut** q = &g.out; *q; q = &(*q)->next) if (*q == o) { *q = o->next; break; }
    ReleaseSRWLockExclusive(&g.lock);
    free(o);
}

void rata_remote_out_push(RataRemoteOut* o, const float* lr, uint32_t frames, int64_t t)
{
    bool zero = true;
    for (uint32_t i = 0; i < frames * 2u && zero; ++i) zero = lr[i] == 0.0f;
    for (uint32_t i = 0; i < frames; ) {
        const uint32_t n = frames - i < PART ? frames - i : PART;
        if ((uint32_t)(o->wp - lget(&o->rp)) >= OUT_PARTS) return;
        Part* p = &o->part[(uint32_t)o->wp & (OUT_PARTS - 1u)];
        i += n;
        p->n = n; p->zero = zero;
        p->t = t - (int64_t)(frames - i) * 10000000 / (int64_t)o->rate;
        if (!zero) memcpy(p->lr, lr + 2u * (i - n), (size_t)n * 8u);
        InterlockedExchange(&o->wp, o->wp + 1);
    }
    SetEvent(g.ev);
}

static void sound_out(RataRemoteOut* o)                            /* tx thread, under lock */
{
    while (o->rp != lget(&o->wp)) {
        const Part* p = &o->part[(uint32_t)o->rp & (OUT_PARTS - 1u)];
        Sound m;
        float d[PART * 4u];
        uint32_t k = 0u;
        memset(&m, 0, sizeof(m));
        m.h = head(P_SOUND, (o->old.zero ? F_OLD_ZERO : 0) | (p->zero ? F_NEW_ZERO : 0), p->n);
        m.id = o->id; m.rate = o->rate; m.run = o->run; m.at = o->at; m.t = p->t; m.before = (uint16_t)o->old.n;
        if (!o->old.zero) { memcpy(d, o->old.lr, (size_t)o->old.n * 8u); k = o->old.n; }
        if (!p->zero)     { memcpy(d + 2u * k, p->lr, (size_t)p->n * 8u); k += p->n; }
        for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i) if (g.p[i].on && wanted_at(&g.p[i], o->id) >= 0) send_to(&g.p[i], &m, sizeof(m), d, (int)k * 8);
        o->at += p->n;
        memcpy(&o->old, p, sizeof(*p));
        InterlockedExchange(&o->rp, o->rp + 1);
    }
}

static DWORD WINAPI tx_main(LPVOID arg)
{
    (void)arg;
    DWORD  idx = 0;
    HANDLE av = AvSetMmThreadCharacteristicsW(L"Pro Audio", &idx);
    while (!lget(&g.stop)) {
        WaitForSingleObject(g.ev, 100);
        AcquireSRWLockShared(&g.lock);
        for (RataRemoteOut* o = g.out; o; o = o->next) sound_out(o);
        ReleaseSRWLockShared(&g.lock);
    }
    if (av) AvRevertMmThreadCharacteristics(av);
    return 0;
}

/* ---- pictures ---- */

static void frame_free(Frame* f) { free(f->data); free(f->got); memset(f, 0, sizeof(*f)); }

static void chunk_out(const Peer* p, uint32_t id, const Frame* f, uint32_t c)
{
    const uint32_t at = c * CHUNK, n = f->size - at < CHUNK ? f->size - at : CHUNK;
    Pic m;
    memset(&m, 0, sizeof(m));
    m.h = head(P_PIC, f->key ? F_KEY : 0, n);
    m.id = id; m.no = f->no; m.size = f->size; m.chunk = (uint16_t)c; m.w = f->w; m.hh = f->h; m.run = f->run; m.t = f->t;
    send_to(p, &m, sizeof(m), f->data + at, (int)n);
}

static Hist* hist_of(uint32_t id, bool make)                       /* under vlock */
{
    int spare = -1;
    for (int i = 0; i < MAX_HIST; ++i) {
        if (g.hist[i] && g.hist[i]->used && g.hist[i]->id == id) return g.hist[i];
        if (g.hist[i] && g.hist[i]->used && GetTickCount() - g.hist[i]->last > 10000u) {      /* long over */
            for (int k = 0; k < VID_HIST; ++k) frame_free(&g.hist[i]->f[k]);
            g.hist[i]->used = false;
        }
        if (spare < 0 && (!g.hist[i] || !g.hist[i]->used)) spare = i;
    }
    if (!make || spare < 0) return NULL;
    if (!g.hist[spare]) g.hist[spare] = (Hist*)calloc(1, sizeof(Hist));
    Hist* h = g.hist[spare];
    if (!h) return NULL;
    h->used = true; h->id = id; h->no = 0u; h->run = fresh_run(); h->at = 0u; h->last = GetTickCount();
    InterlockedExchange(&h->key_wanted, 0);
    return h;
}

bool rata_remote_video_key(uint32_t id)
{
    AcquireSRWLockExclusive(&g.vlock);
    Hist* h = hist_of(id, false);
    const bool k = h && InterlockedExchange(&h->key_wanted, 0) != 0;
    ReleaseSRWLockExclusive(&g.vlock);
    return k;
}

bool rata_remote_video_send(uint32_t id, const void* data, uint32_t size, bool key, uint16_t w, uint16_t hh, int64_t t)
{
    if (size == 0u || size > VID_MAX || g.s == INVALID_SOCKET) return false;
    AcquireSRWLockExclusive(&g.vlock);
    Hist* h = hist_of(id, true);
    Frame* f = h ? &h->f[h->at] : NULL;
    if (f) {
        frame_free(f);
        f->data = (uint8_t*)malloc(size);
        if (f->data) {
            memcpy(f->data, data, size);
            f->used = true; f->no = h->no++; f->run = h->run; f->size = size; f->chunks = (uint16_t)((size + CHUNK - 1u) / CHUNK);
            f->key = key; f->w = w; f->h = hh; f->t = t;
            h->at = (h->at + 1u) % VID_HIST;
            h->last = GetTickCount();
            Peer to[RATA_REMOTE_PEOPLE];            /* a copy: the sound does not wait for the pictures */
            int  n = 0;
            AcquireSRWLockShared(&g.lock);
            for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i) if (g.p[i].on && wanted_at(&g.p[i], id) >= 0) to[n++] = g.p[i];
            ReleaseSRWLockShared(&g.lock);
            for (int i = 0; i < n; ++i) for (uint32_t c = 0; c < f->chunks; ++c) chunk_out(&to[i], id, f, c);
        }
    }
    const bool k = h && InterlockedExchange(&h->key_wanted, 0) != 0;
    ReleaseSRWLockExclusive(&g.vlock);
    return k;
}

static void again_in(const Peer* p, const uint8_t* d, int len)
{
    Again m;
    if (len < (int)(sizeof(Head) + 8u)) return;
    memset(&m, 0, sizeof(m));
    memcpy(&m, d, (size_t)len < sizeof(m) ? (size_t)len : sizeof(m));
    AcquireSRWLockShared(&g.vlock);
    for (int i = 0; i < MAX_HIST; ++i) {
        if (!g.hist[i] || !g.hist[i]->used || g.hist[i]->id != m.id) continue;
        for (int k = 0; k < VID_HIST; ++k) {
            const Frame* f = &g.hist[i]->f[k];
            if (!f->used || f->no != m.no) continue;
            for (int c = 0; c < m.h.n && c < 64; ++c) if (m.chunk[c] < f->chunks) chunk_out(p, m.id, f, m.chunk[c]);
        }
    }
    ReleaseSRWLockShared(&g.vlock);
}

static void ask_key(RataRemoteVid* v)
{
    const DWORD now = GetTickCount();
    if (now - v->key_at < 100u) return;
    v->key_at = now;
    const Key k = { head(P_KEY, 0, 0u), v->id };
    send_to(&g.p[v->from], &k, sizeof(k), NULL, 0);
}

static void vid_clear(RataRemoteVid* v) { for (int i = 0; i < VID_WAIT; ++i) frame_free(&v->f[i]); }

/* Gives on what is whole and in its turn */
static void vid_deliver(RataRemoteVid* v)
{
    for (;;) {
        Frame* f = NULL;
        for (int i = 0; i < VID_WAIT; ++i) {
            Frame* c = &v->f[i];
            if (!c->used || c->left) continue;
            if (v->sync ? c->key && (!f || (int32_t)(c->no - f->no) < 0) : c->no == v->want) f = c;
        }
        if (!f) return;
        if (v->qn == VID_QUEUE) { v->sync = true; vid_clear(v); ask_key(v); return; }       /* whoever reads it can't keep up */
        v->q[(v->q0 + v->qn++) % VID_QUEUE] = (RataRemotePic){ f->data, f->size, f->key, f->w, f->h, f->t };
        f->data = NULL;
        v->want = f->no + 1u;
        v->sync = false;
        frame_free(f);
        for (int i = 0; i < VID_WAIT; ++i) if (v->f[i].used && (int32_t)(v->f[i].no - v->want) < 0) frame_free(&v->f[i]);
        SetEvent(v->ev);
    }
}

static void pic_in(int no, const uint8_t* d, int len, int64_t now)
{
    Pic m;
    if (len < (int)sizeof(m)) return;
    memcpy(&m, d, sizeof(m));
    const uint32_t chunks = (m.size + CHUNK - 1u) / CHUNK;
    if (m.size == 0u || m.size > VID_MAX || m.chunk >= chunks || len != (int)(sizeof(m) + m.h.n) || m.h.n > CHUNK || m.chunk * CHUNK + m.h.n > m.size) return;
    for (RataRemoteVid* v = g.vid; v; v = v->next) {
        if (v->from != no || v->id != m.id) continue;
        if (!v->on || v->run != m.run) { vid_clear(v); v->on = v->sync = true; v->run = m.run; if (!(m.h.flags & F_KEY)) ask_key(v); }
        if (!v->sync && (int32_t)(m.no - v->want) < 0) continue;
        Frame *f = NULL, *spare = NULL, *oldest = NULL;
        for (int i = 0; i < VID_WAIT; ++i) {
            Frame* c = &v->f[i];
            if (!c->used) { spare = c; continue; }
            if (c->no == m.no) f = c;
            if (!oldest || (int32_t)(c->no - oldest->no) < 0) oldest = c;
        }
        if (!f) {
            if (!spare) { frame_free(oldest); spare = oldest; if (!v->sync) { v->sync = true; ask_key(v); } }
            f = spare;
            f->data = (uint8_t*)malloc(m.size);
            f->got  = (uint8_t*)calloc(chunks, 1);
            if (!f->data || !f->got) { frame_free(f); continue; }
            f->used = true; f->no = m.no; f->size = m.size; f->chunks = f->left = (uint16_t)chunks;
            f->key = (m.h.flags & F_KEY) != 0; f->w = m.w; f->h = m.hh; f->t = g.p[no].clk_on ? m.t - g.p[no].clk : now;
            f->since = f->asked = GetTickCount();
        }
        if (f->size != m.size || !f->left || f->got[m.chunk]) continue;
        memcpy(f->data + m.chunk * CHUNK, d + sizeof(m), m.h.n);
        f->got[m.chunk] = 1u;
        if (m.chunk > f->top) f->top = m.chunk;
        if (--f->left == 0u) vid_deliver(v);
    }
}

/* Asks again for what did not come; gives up on what takes too long. True: something is on its way */
static bool vid_mend(void)
{
    const DWORD now = GetTickCount();
    bool busy = false;
    for (RataRemoteVid* v = g.vid; v; v = v->next) {
        uint32_t last = v->want;
        bool any = false;
        for (int i = 0; i < VID_WAIT; ++i) if (v->f[i].used && (!any || (int32_t)(v->f[i].no - last) > 0)) { last = v->f[i].no; any = true; }
        if (v->sync) { if (v->on) ask_key(v); else if (now - v->key_at > 500u) ask_key(v); }
        if (!any) continue;
        busy = true;
        for (int i = 0; i < VID_WAIT; ++i) {
            Frame* f = &v->f[i];
            if (!f->used || !f->left || now - f->asked < 8u) continue;
            f->asked = now;
            Again a;
            memset(&a, 0, sizeof(a));
            uint32_t n = 0u;
            for (uint32_t c = 0; c < f->chunks && n < 64u; ++c) if (!f->got[c]) a.chunk[n++] = (uint16_t)c;
            a.h = head(P_AGAIN, 0, n); a.id = v->id; a.no = f->no;
            send_to(&g.p[v->from], &a, (int)(sizeof(Head) + 8u + n * 2u), NULL, 0);
            if (now - f->since > GIVE_UP_MS && !v->sync) { v->sync = true; ask_key(v); }
        }
        /* A frame of which nothing came at all: what is behind it waits */
        if (!v->sync && last != v->want) {
            bool have = false;
            DWORD since = now;
            for (int i = 0; i < VID_WAIT; ++i) { if (!v->f[i].used) continue; have = have || v->f[i].no == v->want; if ((int32_t)(since - v->f[i].since) > 0) since = v->f[i].since; }
            if (!have && now - since >= 8u) {
                Again a;
                memset(&a, 0, sizeof(a));
                for (int c = 0; c < 64; ++c) a.chunk[c] = (uint16_t)c;
                a.h = head(P_AGAIN, 0, 64u); a.id = v->id; a.no = v->want;
                send_to(&g.p[v->from], &a, sizeof(a), NULL, 0);
                if (now - since > GIVE_UP_MS) { v->sync = true; ask_key(v); }
            }
        }
        if (v->sync) vid_deliver(v);
    }
    return busy;
}

RataRemoteVid* rata_remote_video_open(int from, uint32_t id)
{
    if (from < 0 || from >= RATA_REMOTE_PEOPLE || g.s == INVALID_SOCKET) return NULL;
    RataRemoteVid* v = (RataRemoteVid*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->from = from; v->id = id; v->sync = true;
    v->key_at = GetTickCount() - 1000u;
    v->ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    AcquireSRWLockExclusive(&g.lock);
    v->next = g.vid;
    g.vid = v;
    ReleaseSRWLockExclusive(&g.lock);
    InterlockedExchange(&g.want_now, 1);
    return v;
}

void rata_remote_video_close(RataRemoteVid* v)
{
    if (!v) return;
    AcquireSRWLockExclusive(&g.lock);
    for (RataRemoteVid** q = &g.vid; *q; q = &(*q)->next) if (*q == v) { *q = v->next; break; }
    ReleaseSRWLockExclusive(&g.lock);
    vid_clear(v);
    while (v->qn) { free(v->q[v->q0].data); v->q0 = (v->q0 + 1) % VID_QUEUE; v->qn--; }
    CloseHandle(v->ev);
    free(v);
}

bool rata_remote_video_next(RataRemoteVid* v, RataRemotePic* out, DWORD wait)
{
    for (int turn = 0; turn < 2; ++turn) {
        AcquireSRWLockExclusive(&g.lock);
        const bool any = v->qn > 0;
        if (any) { *out = v->q[v->q0]; v->q0 = (v->q0 + 1) % VID_QUEUE; v->qn--; }
        ReleaseSRWLockExclusive(&g.lock);
        if (any) return true;
        if (turn == 0) WaitForSingleObject(v->ev, wait);
    }
    return false;
}

void rata_remote_video_restart(RataRemoteVid* v)
{
    AcquireSRWLockExclusive(&g.lock);
    while (v->qn) { free(v->q[v->q0].data); v->q0 = (v->q0 + 1) % VID_QUEUE; v->qn--; }
    v->sync = true;
    ReleaseSRWLockExclusive(&g.lock);
}

/* ---- everything that arrives ---- */

static DWORD WINAPI rx_main(LPVOID arg)
{
    (void)arg;
    DWORD  idx = 0;
    HANDLE av = AvSetMmThreadCharacteristicsW(L"Pro Audio", &idx);
    static uint8_t in[2048];
    uint8_t* const d = in + sizeof(Cover);
    bool busy = false;
    while (!lget(&g.stop)) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(g.s, &r);
        struct timeval tv = { 0, busy ? 4000 : 20000 };
        const int ready = select(0, &r, NULL, NULL, &tv);
        for (int k = 0; ready > 0 && k < 256; ++k) {
            struct sockaddr_in from;
            int fl = sizeof(from);
            int n = recvfrom(g.s, (char*)in, sizeof(in), 0, (struct sockaddr*)&from, &fl);
            if (n < 0 && WSAGetLastError() == WSAECONNRESET) continue;       /* nobody there yet */
            if (n < 0) break;
            Head h;
            uint32_t magic;
            if (n < (int)(sizeof(Cover) + sizeof(h) + RATA_SEAL_TAG)) continue;
            memcpy(&magic, in, 4);
            if (magic != MAGIC) continue;
            const int64_t now = now_hns();
            AcquireSRWLockExclusive(&g.lock);
            int no = -1;
            for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i)
                if (g.p[i].on && g.p[i].to.sin_port == from.sin_port && g.p[i].to.sin_addr.s_addr == from.sin_addr.s_addr) no = i;
            if (no >= 0 && !uncover(&g.runs[no], in, n)) no = -1;
            n -= (int)(sizeof(Cover) + RATA_SEAL_TAG);
            memcpy(&h, d, sizeof(h));
            if (no >= 0) {
                Peer* p = &g.p[no];
                p->heard = GetTickCount();
                switch (h.type) {
                case P_WANT:  if (n >= (int)(sizeof(h) + h.n * 4u)) want_in(p, (const uint32_t*)(const void*)(d + sizeof(h)), h.n); break;
                case P_SOUND: sound_in(p, no, d, n, now); break;
                case P_PIC:   pic_in(no, d, n, now); break;
                case P_HELLO: clock_in(p, d, n, now); break;
                default: break;
                }
            }
            ReleaseSRWLockExclusive(&g.lock);
            if (no < 0) continue;
            if (h.type == P_AGAIN) { AcquireSRWLockShared(&g.lock); const Peer p = g.p[no]; ReleaseSRWLockShared(&g.lock); again_in(&p, d, n); }
            if (h.type == P_KEY && n >= (int)sizeof(Key)) {
                Key q;
                memcpy(&q, d, sizeof(q));
                AcquireSRWLockExclusive(&g.vlock);
                Hist* x = hist_of(q.id, false);
                if (x) InterlockedExchange(&x->key_wanted, 1);
                ReleaseSRWLockExclusive(&g.vlock);
            }
        }
        AcquireSRWLockExclusive(&g.lock);
        tell_wants();
        busy = vid_mend();
        const DWORD now = GetTickCount();
        for (RataRemoteIn* s = g.in; s; s = s->next) if (now - s->heard > AWAY_MS || !g.p[s->from].on) InterlockedExchange(&s->dead, 1);
        ReleaseSRWLockExclusive(&g.lock);
    }
    if (av) AvRevertMmThreadCharacteristics(av);
    return 0;
}

/* ---- beginning and end ---- */

bool rata_remote_start(HWND hwnd, UINT msg)
{
    if (g.s != INVALID_SOCKET) return true;
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a;
    int    al = sizeof(a), buf = 8 << 20, snd = 4 << 20;
    u_long nb = 1;
    BOOL   no = FALSE;
    DWORD  got = 0;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    if (s == INVALID_SOCKET) return false;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&buf, sizeof(buf));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&snd, sizeof(snd));
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &no, sizeof(no), NULL, 0, &got, NULL, NULL);        /* SIO_UDP_CONNRESET */
    if (bind(s, (struct sockaddr*)&a, sizeof(a)) != 0 || ioctlsocket(s, FIONBIO, &nb) != 0 || getsockname(s, (struct sockaddr*)&a, &al) != 0) { closesocket(s); return false; }
    g.hwnd = hwnd; g.msg = msg;
    g.port = ntohs(a.sin_port);
    g.s = s;
    g.ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    InterlockedExchange(&g.stop, 0);
    g.rx = CreateThread(NULL, 0, rx_main, NULL, 0, NULL);
    g.tx = CreateThread(NULL, 0, tx_main, NULL, 0, NULL);
    if (g.rx && g.tx) return true;
    rata_remote_stop();
    return false;
}

void rata_remote_stop(void)
{
    if (g.s == INVALID_SOCKET) return;
    InterlockedExchange(&g.stop, 1);
    SetEvent(g.ev);
    if (g.rx) { WaitForSingleObject(g.rx, INFINITE); CloseHandle(g.rx); }
    if (g.tx) { WaitForSingleObject(g.tx, INFINITE); CloseHandle(g.tx); }
    g.rx = g.tx = NULL;
    AcquireSRWLockExclusive(&g.vlock);
    AcquireSRWLockExclusive(&g.lock);
    closesocket(g.s);
    g.s = INVALID_SOCKET;
    g.port = 0;
    for (int i = 0; i < RATA_REMOTE_PEOPLE; ++i) { free(g.p[i].want); free(g.p[i].want_at); runs_free(&g.runs[i]); }
    memset(g.p, 0, sizeof(g.p));
    AcquireSRWLockExclusive(&g.klock);
    rata_seal_free(&g.seal);
    g.tx_new = g.key_on[0] = g.key_on[1] = false;
    SecureZeroMemory(g.key, sizeof(g.key));
    SecureZeroMemory(g.tx_key, sizeof(g.tx_key));
    ReleaseSRWLockExclusive(&g.klock);
    for (RataRemoteIn* s = g.in; s; s = s->next) InterlockedExchange(&s->dead, 1);
    for (int i = 0; i < MAX_HIST; ++i) {
        for (int k = 0; g.hist[i] && k < VID_HIST; ++k) frame_free(&g.hist[i]->f[k]);
        free(g.hist[i]);
        g.hist[i] = NULL;
    }
    ReleaseSRWLockExclusive(&g.lock);
    ReleaseSRWLockExclusive(&g.vlock);
}

uint16_t rata_remote_port(void) { return g.port; }

void rata_remote_peer(int no, uint32_t ip, uint16_t port)
{
    if (no < 0 || no >= RATA_REMOTE_PEOPLE) return;
    AcquireSRWLockExclusive(&g.lock);
    Peer* p = &g.p[no];
    const bool on = port != 0 && ip != 0u;
    if (on != p->on || (on && (p->to.sin_port != htons(port) || p->to.sin_addr.s_addr != ip))) {
        free(p->want); free(p->want_at);
        runs_free(&g.runs[no]);
        memset(p, 0, sizeof(*p));
        p->on = on;
        p->to.sin_family = AF_INET;
        p->to.sin_port   = htons(port);
        p->to.sin_addr.s_addr = ip;
        InterlockedExchange(&g.want_now, 1);
    }
    ReleaseSRWLockExclusive(&g.lock);
}

void rata_remote_test_loss(int per_mille) { g.loss = per_mille; }
