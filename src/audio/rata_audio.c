#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objbase.h>
#include <avrt.h>
#include <mmsystem.h>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rata_audio.h"
#include "rata_midi.h"
#include "rata_devices.h"
#include "rata_wasapi.h"
#include "processors/rata_proc.h"
#include "../video/rata_export.h"
#include "../common/rata_asio_ipc.h"
#include "../common/rata_graph.h"
#include "../common/rata_node.h"
#include "../common/rata_fx.h"

/* How the engine is put together
   - The thread that owns RataAppState copies its audio part into a Snap and hands it over.
   - The control thread turns the newest Snap into a Graph (order, wires, processor instances,
     delays) and gives it to the audio thread, one at a time. What an old graph used is released
     once the audio thread has taken the next one.
   - The device thread opens and closes WASAPI streams and MIDI inputs and looks for the programs
     of App nodes: those calls can take seconds.
   - The audio thread runs blocks from its current graph. It never waits, allocates or locks. */

#define RATA_DEFAULT_SR 48000u
#define RATA_MAX_STEP   1024u
#define ENG_RAMP_S      0.005        /* mutes, wires and nodes coming in or going out */
#define ENG_STALL_S     0.040        /* later than this the engine goes on from now instead of catching up */
#define WIRE_RING       4096u        /* shortest wire delay line (power of two) */
#define WIRE_RING_MAX   65536u

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/* ---- the copy of the app's state ------------------------------------------------------------- */

typedef struct SnapWire {
    int32_t src, dst;                /* index in the snapshot */
    uint8_t src_ch;                  /* 0 L, 1 R */
    uint8_t dst_in;                  /* WIRE_* */
    uint8_t muted;
    uint8_t pad;
} SnapWire;

/* Where a wire arrives */
enum { WIRE_L = 0, WIRE_R = 1, WIRE_SC_BOTH = 2, WIRE_SC_L = 3, WIRE_SC_R = 4 };

typedef struct Snap {
    int      refs;                   /* graphs made from it (control thread only) */
    uint32_t bytes;                  /* of everything, to compare two of them from `cfg_sr` on */
    uint32_t cfg_sr;                 /* 0 = Auto */
    uint32_t cfg_buf;
    uint32_t out_sr;                 /* rate of the first Output's device, 0 = unknown */
    int32_t  n_nodes, n_wires;
    RataBus  buses[RATA_MAX_BUSES];
    int32_t  slot[RATA_MAX_NODES];
    uint32_t uid[RATA_MAX_NODES];    /* another node (or type of processor) in a slot has another uid */
    /* n_nodes RataNode and n_wires SnapWire follow */
} Snap;

#define SNAP_HEAD ((sizeof(Snap) + 15u) & ~(size_t)15u)
static RataNode* snap_nodes(const Snap* s) { return (RataNode*)(void*)((char*)(void*)(size_t)s + SNAP_HEAD); }
static SnapWire* snap_wires(const Snap* s) { return (SnapWire*)(void*)(snap_nodes(s) + s->n_nodes); }

/* ---- things graphs share --------------------------------------------------------------------- */

typedef struct StreamObj {
    volatile LONG     refs;
    volatile LONG     stale;         /* Windows means another device now: replace it */
    RataWaStream*     s;
    struct StreamObj* next;          /* waiting to be closed */
} StreamObj;

typedef struct MidiDev {
    volatile LONG   refs;
    HMIDIIN         h;
    char            name[64];
    bool            pedal[16];       /* callback thread */
    uint32_t        keys[16][4];
    volatile LONG   on[16][4];       /* sounding: pressed, or held by the pedal */
    struct MidiDev* next;
} MidiDev;

typedef struct NodeDsp {             /* heavy instances of one Audio Processor node */
    int           refs;
    uint32_t      uid, sr;
    int           type;
    RataAutotune* at;
    RataPitch    *vib_l, *vib_r;
    RataFxDsp*    fx;
    float*        tuner;
} NodeDsp;

typedef struct SeqObj {
    int          refs;
    wchar_t      path[260];
    RataMidiSeq* seq;                /* NULL: not a MIDI file */
} SeqObj;

typedef struct BusObj {
    int             refs;
    uint32_t        id;
    RataAsioBusShm* p;
    HANDLE          h;
    RataShmReader   rd;              /* audio thread */
    LONG            owner;           /* the run of the program rd belongs to */
} BusObj;

/* A wire while it plays: its level and the last samples that went through (for delays) */
typedef struct WireRt {
    int      refs;
    float    gain;
    uint32_t wp, len;
    uint32_t delay, delay_to;        /* different while one fades into the other */
    uint32_t fade;
    float*   ring;
} WireRt;

typedef struct GNode {
    const RataNode* nd;
    int             slot;
    uint32_t        uid;
    int             w0, wn;          /* its input wires */
    StreamObj*      so;
    NodeDsp*        dsp;
    SeqObj*         seq;
    MidiDev*        md;
    int             bus;             /* bus slot, -1 = none */
    bool            mono;
    bool            sc;              /* something is wired to its Sidechain */
    uint32_t        lat;             /* samples it delays the signal */
    bool            live;            /* reaches an Output or a Bus: somebody listens */
    bool            rec;             /* reaches an Audio Encoder */
    bool            use_live, use_deep;  /* captures: how its wires read it */
    int32_t         age, deep_age;   /* samples from when the sound happened to its output */
    double          src_age[2];      /* sources: what those were found with, seconds */
} GNode;

typedef struct GWire {
    int      src;
    uint8_t  src_ch, dst_in;
    bool     on;
    bool     deep;                   /* reads a capture RATA_WA_DEEP_S behind */
    uint32_t delay;
    WireRt*  rt;
} GWire;

typedef struct Graph {
    Snap*    snap;
    uint32_t sr, step;
    int      n, nw;
    GNode*   nodes;
    int*     order;
    GWire*   wires;                  /* grouped by destination */
    BusObj*  bus[RATA_MAX_BUSES];
    int      idx[RATA_MAX_NODES];    /* slot -> node, -1 */
    int32_t  rec_age;                /* samples from when a sound happened to the Audio Encoders */
    int32_t* path;                   /* [node * n + source]: samples from a source to the node's output, -1 = not reached */
    /* What of the graph before this one is not in it: goes silent before this one starts */
    uint8_t* old_node_out;
    uint8_t* old_wire_out;
    bool     has_out;
} Graph;

typedef struct IoSlot {              /* what a node wants from the device thread, under io_lock */
    bool       want, hold;
    uint32_t   rev;
    RataWaKey  key;
    int        why;                  /* RataStreamState while there is no stream */
    DWORD      retry_at;
    StreamObj* so;
    bool       want_midi;
    char       midi_name[64];
    MidiDev*   md;
} IoSlot;

struct RataAudioEngine {
    volatile LONG refs, stop_req;
    HANDLE        th_audio, th_ctl, th_io;
    HANDLE        ev_audio, ev_ctl, ev_io, ev_ack;

    /* Owner of the state (UI thread) */
    RataAppState* st;
    UINT_PTR      timer;
    Snap*         ui_last;
    uint32_t      ui_uid[RATA_MAX_NODES], ui_next_uid;
    int           ui_kind[RATA_MAX_NODES], ui_type[RATA_MAX_NODES];   /* kind -1: slot empty */
    Snap* volatile pending;                                          /* -> control thread */

    /* Control thread */
    Snap*         snap;
    Graph*        pub;               /* the graph the audio thread has */
    SRWLOCK       bus_lock;          /* bus_keep: changed here, read by the status calls */
    BusObj*       bus_keep[RATA_MAX_BUSES];
    RataProcState* lat_state;
    uint32_t      auto_sr, seen_out_sr;
    volatile LONG io_changed;

    /* Device thread */
    SRWLOCK       io_lock;           /* never taken by the audio thread */
    IoSlot        io[RATA_MAX_NODES];
    StreamObj*    close_s;
    MidiDev*      close_m;
    MidiDev*      midi[RATA_MAX_MIDI_IN];
    volatile LONG io_poke;

    /* Audio thread */
    Graph* volatile next;            /* control -> audio: taken and cleared */
    Graph*        cur;
    RataProcState dsp[RATA_MAX_NODES];
    uint32_t      a_uid[RATA_MAX_NODES];
    NodeDsp*      a_dsp[RATA_MAX_NODES];
    StreamObj*    a_so[RATA_MAX_NODES];
    float         gain[RATA_MAX_NODES], g0[RATA_MAX_NODES], g1[RATA_MAX_NODES];
    float         env[RATA_MAX_NODES][2][2];
    float         node_buf[RATA_MAX_NODES][RATA_MAX_STEP * 2u];
    float         deep_buf[RATA_MAX_NODES][RATA_MAX_STEP * 2u];       /* captures, for what is only recorded */
    float         dry_tmp[RATA_MAX_STEP * 2u];
    float         sc_buf[RATA_MAX_STEP * 2u];
    float         bus_to_app[RATA_MAX_BUSES][RATA_MAX_STEP * 2u];
    float         bus_from_app[RATA_MAX_BUSES][RATA_MAX_STEP * 2u];

    /* Audio thread -> anybody */
    volatile LONG cur_sr, cur_step;
    volatile LONG lv_on[RATA_MAX_NODES];
    volatile LONG lv_peak[RATA_MAX_NODES][2][2];                      /* [node][to app][L R], float bits */
    volatile LONG lv_clip[RATA_MAX_NODES][2];
    volatile LONG load_x1000, load_peak_x1000, overloads, stalls;

    volatile LONG kbd_notes[RATA_MAX_NODES][4];
    float         match_side[RATA_MAX_NODES];       /* 0 the inputs, 1 the ring: what a Match lets through */
    /* Analyzer taps: what reaches the nodes that are looked at. All of them are written by the audio
       thread at the position of one clock, so the same position is the same moment in every ring */
    struct Tap* volatile tap[RATA_MAX_NODES];
    volatile LONG tap_clock;                        /* stereo frames of the blocks that are complete (wraps) */
    struct Tap*   tap_old;                          /* UI thread: taken away, the audio thread may still be in them */
};

typedef struct Tap {
    volatile LONG age;                              /* frames since what is in it happened */
    volatile LONG has_ref;                          /* something is wired to its Sidechain pin */
    uint32_t      asked_ms, off_at;                 /* UI thread */
    bool          fresh;                            /* audio thread: written in this block */
    struct Tap*   next;
    float*        ref;                              /* second half of ring; NULL: nobody wants it */
    float         ring[1];                          /* RATA_AUDIO_TAP_FRAMES stereo frames, once or twice */
} Tap;

static LONG lget(const volatile LONG* v) { return InterlockedCompareExchange((volatile LONG*)v, 0, 0); }
static LONG fbits(float f) { LONG l; memcpy(&l, &f, sizeof(l)); return l; }
static float bitsf(LONG l) { float f; memcpy(&f, &l, sizeof(f)); return f; }

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi) { return v < lo ? lo : (v > hi ? hi : v); }

static int64_t now_hns(void)         /* QPC in 100 ns units, as WASAPI counts it */
{
    static int64_t freq;
    LARGE_INTEGER q;
    if (!freq) { QueryPerformanceFrequency(&q); freq = q.QuadPart; }
    QueryPerformanceCounter(&q);
    return (q.QuadPart / freq) * 10000000 + (q.QuadPart % freq) * 10000000 / freq;
}

static bool node_carries_audio(RataNodeKind k)
{
    return k == RATA_NODE_INPUT || k == RATA_NODE_LOOPBACK || k == RATA_NODE_APP || k == RATA_NODE_BUS ||
           k == RATA_NODE_OUTPUT || k == RATA_NODE_AUDIO_PROC || k == RATA_NODE_AUDIO_ENC;
}

static uint32_t clamp_valid_sr(uint32_t sr)
{
    static const uint32_t kValid[6] = { 44100u, 48000u, 88200u, 96000u, 176400u, 192000u };
    for (int i = 0; i < 6; ++i) {
        if (sr == kValid[i]) return sr;
    }
    return RATA_DEFAULT_SR;
}

/* ---- owner of the state ---------------------------------------------------------------------- */

static uint32_t first_output_rate(const RataAppState* st)
{
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || nd->kind != RATA_NODE_OUTPUT) continue;
        if (nd->sample_rate) return nd->sample_rate;
        uint32_t def = 0u;
        for (uint32_t d = 0; d < st->devs.num_outputs && d < RATA_MAX_DEVICES; ++d) {
            const RataAudioDevice* dv = &st->devs.outputs[d];
            if (nd->dev_id[0] && wcscmp(dv->id, nd->dev_id) == 0) return dv->sample_rate;
            if (dv->is_default) def = dv->sample_rate;
        }
        return nd->dev_id[0] ? 0u : def;
    }
    return 0u;
}

static Snap* snap_take(RataAudioEngine* eng)
{
    const RataAppState* st = eng->st;
    int map[RATA_MAX_NODES], nn = 0, nw = 0;
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        const RataNode* nd = &st->nodes[i];
        bool on   = nd->used && node_carries_audio(nd->kind);
        int  kind = on ? (int)nd->kind : -1;
        int  type = (on && nd->kind == RATA_NODE_AUDIO_PROC) ? nd->proc_type : 0;
        if (on && (kind != eng->ui_kind[i] || type != eng->ui_type[i])) eng->ui_uid[i] = ++eng->ui_next_uid;
        eng->ui_kind[i] = kind;
        eng->ui_type[i] = type;
        map[i] = on ? nn++ : -1;
    }
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        if (st->wires[w].used) nw++;
    }
    size_t bytes = SNAP_HEAD + (size_t)nn * sizeof(RataNode) + (size_t)nw * sizeof(SnapWire);
    Snap* s = (Snap*)calloc(1, bytes);
    if (!s) return NULL;
    s->cfg_sr  = st->cfg.sample_rate;
    s->cfg_buf = st->cfg.buffer_samples;
    s->out_sr  = first_output_rate(st);
    s->n_nodes = nn;
    memcpy(s->buses, st->buses, sizeof(s->buses));
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        int k = map[i];
        if (k < 0) continue;
        s->slot[k] = i;
        s->uid[k]  = eng->ui_uid[i];
        RataNode* nd = &snap_nodes(s)[k];
        memcpy(nd, &st->nodes[i], sizeof(*nd));
        nd->x = nd->y = nd->w = nd->h = 0.0f;        /* moving a node is not a change */
    }
    SnapWire* out = snap_wires(s);
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES || wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
        int a = map[wr->src_node], b = map[wr->dst_node];
        if (a < 0 || b < 0) continue;
        const RataNode* dn = &snap_nodes(s)[b];
        if (wr->dst_pin > 1 && !rata_node_has_sidechain(dn)) continue;
        SnapWire* o = &out[s->n_wires++];
        o->src    = a;
        o->dst    = b;
        o->src_ch = wr->src_pin == 1 ? 1u : 0u;
        o->dst_in = wr->dst_pin > 1 ? WIRE_SC_BOTH : wr->dst_pin == 1 ? WIRE_R : WIRE_L;
        o->muted  = wr->muted ? 1u : 0u;
    }
    /* Sidechain: one side of a source reaches both channels, L and R together each its own */
    for (int a = 0; a < s->n_wires; ++a) {
        if (out[a].dst_in != WIRE_SC_BOTH) continue;
        for (int b = a + 1; b < s->n_wires; ++b) {
            if (out[b].dst_in == WIRE_SC_BOTH && out[b].src == out[a].src && out[b].dst == out[a].dst && out[b].src_ch != out[a].src_ch) {
                out[a].dst_in = out[a].src_ch ? WIRE_SC_R : WIRE_SC_L;
                out[b].dst_in = out[b].src_ch ? WIRE_SC_R : WIRE_SC_L;
                break;
            }
        }
    }
    s->bytes = (uint32_t)(SNAP_HEAD + (size_t)nn * sizeof(RataNode) + (size_t)s->n_wires * sizeof(SnapWire));
    return s;
}

/* Hands a fresh copy over when something changed. Returns false when nothing did. */
static bool snap_send(RataAudioEngine* eng)
{
    Snap* s = snap_take(eng);
    if (!s) return false;
    const size_t from = offsetof(Snap, cfg_sr);
    if (eng->ui_last && eng->ui_last->bytes == s->bytes &&
        memcmp((const char*)eng->ui_last + from, (const char*)s + from, s->bytes - from) == 0) {
        free(s);
        return false;
    }
    Snap* give = (Snap*)malloc(s->bytes);
    if (!give) { free(s); return false; }
    memcpy(give, s, s->bytes);
    free(eng->ui_last);
    eng->ui_last = s;
    free(InterlockedExchangePointer((PVOID volatile*)&eng->pending, give));
    SetEvent(eng->ev_ctl);
    return true;
}

static RataAudioEngine* g_timer_eng;

static void CALLBACK state_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD t)
{
    (void)hwnd; (void)msg; (void)t;
    if (g_timer_eng && g_timer_eng->timer == id) snap_send(g_timer_eng);
}

/* ---- references ------------------------------------------------------------------------------ */

static void stream_put(RataAudioEngine* eng, StreamObj* o)       /* control and device threads */
{
    if (!o || InterlockedDecrement(&o->refs) > 0) return;
    AcquireSRWLockExclusive(&eng->io_lock);
    o->next = eng->close_s;
    eng->close_s = o;
    ReleaseSRWLockExclusive(&eng->io_lock);
    SetEvent(eng->ev_io);
}

static void midi_put(RataAudioEngine* eng, MidiDev* m)
{
    if (!m || InterlockedDecrement(&m->refs) > 0) return;
    AcquireSRWLockExclusive(&eng->io_lock);
    m->next = eng->close_m;
    eng->close_m = m;
    ReleaseSRWLockExclusive(&eng->io_lock);
    SetEvent(eng->ev_io);
}

static void dsp_put(NodeDsp* d)
{
    if (!d || --d->refs > 0) return;
    if (d->at)      rata_autotune_destroy(d->at);
    if (d->vib_l)   rata_pitch_destroy(d->vib_l);
    if (d->vib_r)   rata_pitch_destroy(d->vib_r);
    if (d->fx)      rata_fx_dsp_destroy(d->fx);
    free(d->tuner);
    free(d);
}

static void seq_put(SeqObj* q)
{
    if (!q || --q->refs > 0) return;
    rata_midi_free_seq(q->seq);
    free(q);
}

static void bus_put(BusObj* b)
{
    if (!b || --b->refs > 0) return;
    rata_shm_close(b->p, b->h);
    free(b);
}

static void wire_put(WireRt* r)
{
    if (!r || --r->refs > 0) return;
    free(r->ring);
    free(r);
}

static void snap_put(Snap* s)
{
    if (s && --s->refs <= 0) free(s);
}

static void graph_free(RataAudioEngine* eng, Graph* g)
{
    if (!g) return;
    for (int i = 0; g->nodes && i < g->n; ++i) {
        stream_put(eng, g->nodes[i].so);
        midi_put(eng, g->nodes[i].md);
        dsp_put(g->nodes[i].dsp);
        seq_put(g->nodes[i].seq);
    }
    for (int w = 0; g->wires && w < g->nw; ++w) wire_put(g->wires[w].rt);
    for (int b = 0; b < RATA_MAX_BUSES; ++b) bus_put(g->bus[b]);
    snap_put(g->snap);
    free(g->nodes);
    free(g->order);
    free(g->wires);
    free(g->path);
    free(g->old_node_out);
    free(g->old_wire_out);
    free(g);
}

/* ---- control thread: graphs ------------------------------------------------------------------ */

static NodeDsp* dsp_make(const RataNode* nd, uint32_t uid, uint32_t sr)
{
    NodeDsp* d = (NodeDsp*)calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->refs = 1;
    d->uid  = uid;
    d->sr   = sr;
    d->type = nd->proc_type;
    switch (nd->proc_type) {
    case RATA_APROC_AUTOTUNE: d->at = rata_autotune_create(sr); break;
    case RATA_APROC_VIBRATO:  d->vib_l = rata_pitch_create(sr); d->vib_r = rata_pitch_create(sr); break;
    case RATA_APROC_TUNER:    d->tuner = (float*)calloc(RATA_PROC_TUNER_RING, sizeof(float)); break;
    default:
        if (rata_fx_is_fx(nd->proc_type)) d->fx = rata_fx_dsp_create(nd->proc_type, sr, &nd->fx);
        break;
    }
    return d;
}

static uint32_t node_latency(RataAudioEngine* eng, const NodeDsp* d, const RataNode* nd, uint32_t sr)
{
    if (!d || !d->fx || !eng->lat_state || nd->muted) return 0u;
    eng->lat_state->fx = d->fx;
    uint32_t l = rata_proc_latency(eng->lat_state, nd, sr);
    return l < WIRE_RING_MAX / 2u ? l : WIRE_RING_MAX / 2u;
}

/* The same source reaching a node by several paths (dry beside processed, sidechain, the other
   channel) has to arrive at one time: the early ones wait. Wires without a source in common are
   left alone, so a live input is never delayed because of somebody else's lookahead.
   off[w] (from 0) is how long input w of node i waits. */
static void align_inputs(Graph* g, const GNode* n, int* off, int* comp)
{
    const int N = g->n;
    for (int w = 0; w < n->wn; ++w) {
        comp[w] = -1;
        off[w]  = 0;
    }
    for (int c = 0; c < n->wn; ++c) {
        const GWire* gw = &g->wires[n->w0 + c];
        if (comp[c] >= 0 || !gw->on || g->nodes[gw->src].nd->muted) continue;
        comp[c] = c;
        int lo = 0;
        bool more = true;
        while (more) {
            more = false;
            for (int u = c + 1; u < n->wn; ++u) {
                const GWire* uw = &g->wires[n->w0 + u];
                if (comp[u] >= 0 || !uw->on || g->nodes[uw->src].nd->muted) continue;
                const int32_t* pu = g->path + (size_t)uw->src * (size_t)N;
                for (int v = c; v < n->wn && comp[u] < 0; ++v) {
                    if (comp[v] != c) continue;
                    const int32_t* pv = g->path + (size_t)g->wires[n->w0 + v].src * (size_t)N;
                    for (int s = 0; s < N; ++s) {
                        if (pu[s] < 0 || pv[s] < 0) continue;
                        comp[u] = c;
                        off[u]  = off[v] + pv[s] - pu[s];
                        if (off[u] < lo) lo = off[u];
                        more = true;
                        break;
                    }
                }
            }
        }
        for (int u = c; u < n->wn; ++u) if (comp[u] == c) off[u] -= lo;
    }
}

static bool is_capture(const RataNode* nd)
{
    return nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_LOOPBACK || nd->kind == RATA_NODE_APP;
}

/* Seconds from when the sound of a source happened to its block. What an ASIO program sends
   happens when it sends it. */
static double source_age(const Graph* g, const GNode* n, bool deep)
{
    if (n->so && is_capture(n->nd)) return rata_wa_age(n->so->s, deep);
    if (n->nd->kind != RATA_NODE_BUS || n->bus < 0 || deep) return 0.0;
    BusObj* o  = g->bus[n->bus];
    LONG    hs = rata_shm_get(&o->p->host_sample_rate), hb = rata_shm_get(&o->p->host_block);
    return (double)rata_shm_get(&o->rd.level) / (double)g->sr + (hs >= 8000 ? 0.5 * (double)hb / (double)hs : 0.0);
}

/* Who is listened to and who is only recorded (mutes do not count: they come and go). What is only
   recorded reads its captures deep, unless the same capture also gets to an encoder through
   something that is listened to: the two readings would not match to the sample. */
static void find_listeners(Graph* g)
{
    for (int i = 0; i < g->n; ++i) {
        GNode* n = &g->nodes[i];
        if (n->nd->kind == RATA_NODE_OUTPUT || n->nd->kind == RATA_NODE_BUS) n->live = true;
        if (n->nd->kind == RATA_NODE_AUDIO_ENC) n->rec = true;
        for (int w = n->w0; n->nd->kind == RATA_NODE_BUS && w < n->w0 + n->wn; ++w) g->nodes[g->wires[w].src].live = true;
    }
    for (int k = g->n - 1; k >= 0; --k) {
        const GNode* n = &g->nodes[g->order[k]];
        for (int w = n->w0; n->nd->kind != RATA_NODE_BUS && w < n->w0 + n->wn; ++w) {
            GNode* src = &g->nodes[g->wires[w].src];
            src->live = src->live || n->live;
            src->rec  = src->rec || n->rec;
        }
    }
    for (int i = 0; i < g->n; ++i) g->nodes[i].use_deep = is_capture(g->nodes[i].nd);
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < g->n; ++i) {
            const GNode* n = &g->nodes[i];
            for (int w = n->w0; w < n->w0 + n->wn; ++w) {
                GNode* src = &g->nodes[g->wires[w].src];
                if (pass == 0) {
                    if (n->live && n->rec && n->nd->kind != RATA_NODE_BUS) src->use_deep = false;
                } else {
                    g->wires[w].deep = src->use_deep && n->rec && !n->live;
                    if (!g->wires[w].deep) src->use_live = true;
                }
            }
        }
    }
    for (int i = 0; i < g->n; ++i) {
        GNode* n = &g->nodes[i];
        bool any = false;
        for (int w = 0; w < g->nw; ++w) any = any || (g->wires[w].src == i && g->wires[w].deep);
        n->use_deep = any;
        if (!any) n->use_live = true;
        for (int d = 0; d < 2; ++d) n->src_age[d] = source_age(g, n, d == 1);
        n->age      = (int32_t)lrint(n->src_age[0] * (double)g->sr);
        n->deep_age = (int32_t)lrint(n->src_age[1] * (double)g->sr);
    }
}

static int32_t wire_age(const Graph* g, const GWire* gw)
{
    return gw->deep ? g->nodes[gw->src].deep_age : g->nodes[gw->src].age;
}

static int32_t oldest_input(const Graph* g, const GNode* n, const int* off, const int* comp)
{
    int32_t to = INT32_MIN;
    for (int w = 0; w < n->wn; ++w) {
        int32_t a = wire_age(g, &g->wires[n->w0 + w]) + off[w];
        if (comp[w] >= 0 && a > to) to = a;
    }
    return to;
}

/* Inputs that share no source: where nobody listens they all wait until their sound is `to`
   samples old, so everything recorded keeps the time it happened at */
static void align_recorded(const Graph* g, const GNode* n, int* off, const int* comp, int32_t to)
{
    for (int c = 0; c < n->wn; ++c) {
        if (comp[c] != c) continue;
        int32_t a = INT32_MIN;
        for (int w = c; w < n->wn; ++w) {
            if (comp[w] == c && wire_age(g, &g->wires[n->w0 + w]) + off[w] > a) a = wire_age(g, &g->wires[n->w0 + w]) + off[w];
        }
        for (int w = c + 1; w < n->wn; ++w) if (comp[w] == c) off[w] += to - a;
        off[c] += to - a;
    }
}

static void find_delays(RataAudioEngine* eng, Graph* g)
{
    const int N = g->n;
    int* off = (int*)calloc((size_t)(g->nw + 1) * 2u, sizeof(int));
    g->path  = (int32_t*)malloc((size_t)(N ? N * N : 1) * sizeof(int32_t));
    if (!off || !g->path) { free(off); return; }
    for (int k = 0; k < N * N; ++k) g->path[k] = -1;
    g->rec_age = (int32_t)(RATA_AUDIO_REC_MS * g->sr / 1000u);
    for (int pass = 0; pass < 2; ++pass) {                  /* the inputs of a Bus come last, and the encoders: all wait for the oldest sound */
        for (int k = 0; k < N; ++k) {
            int      i  = g->order[k];
            GNode*   n  = &g->nodes[i];
            int32_t* pi = g->path + (size_t)i * (size_t)N;
            bool     is_bus = n->nd->kind == RATA_NODE_BUS, is_enc = n->nd->kind == RATA_NODE_AUDIO_ENC;
            if (pass == 0) {
                n->lat = node_latency(eng, n->dsp, n->nd, g->sr);
                if (is_bus || rata_node_is_audio_source(n->nd->kind)) { pi[i] = 0; continue; }
            } else if (!is_bus && !is_enc) {
                continue;
            }
            align_inputs(g, n, off, off + g->nw + 1);
            if (n->rec && !n->live) {
                int32_t to = oldest_input(g, n, off, off + g->nw + 1);
                if (is_enc && pass == 0) {
                    if (to > g->rec_age) g->rec_age = to;
                    continue;
                }
                align_recorded(g, n, off, off + g->nw + 1, is_enc ? g->rec_age : to);
            }
            if (!is_bus) n->age = INT32_MIN;
            for (int w = 0; w < n->wn; ++w) {
                GWire* gw = &g->wires[n->w0 + w];
                gw->delay = off[w] < (int)(WIRE_RING_MAX - RATA_MAX_STEP) ? (uint32_t)off[w] : WIRE_RING_MAX - RATA_MAX_STEP;
                if (is_bus || gw->dst_in >= WIRE_SC_BOTH || !gw->on || g->nodes[gw->src].nd->muted) continue;
                const int32_t* ps = g->path + (size_t)gw->src * (size_t)N;
                int32_t age = wire_age(g, gw) + (int32_t)gw->delay;
                if (age > n->age) n->age = age;
                for (int s = 0; s < N; ++s) {
                    int32_t t = ps[s] < 0 ? -1 : ps[s] + (int32_t)gw->delay + (int32_t)n->lat;
                    if (t > pi[s]) pi[s] = t;
                }
            }
            if (n->age == INT32_MIN) n->age = 0;
            n->age += (int32_t)n->lat;
        }
    }
    free(off);
}

static WireRt* wire_make(uint32_t delay, uint32_t room)
{
    WireRt* r = (WireRt*)calloc(1, sizeof(*r));
    if (!r) return NULL;
    r->refs = 1;
    r->len  = WIRE_RING;
    while (r->len < (delay > room ? delay : room) + RATA_MAX_STEP) r->len *= 2u;
    r->ring = (float*)calloc(r->len, sizeof(float));
    r->delay = r->delay_to = delay;
    if (!r->ring) { free(r); return NULL; }
    return r;
}

/* Asks the device thread for what node nd of a slot needs; returns the stream it has now */
static StreamObj* io_request(RataAudioEngine* eng, int slot, const RataWaKey* key, const char* midi_name, MidiDev** md)
{
    IoSlot* s = &eng->io[slot];
    StreamObj* old = NULL;
    MidiDev*   old_md = NULL;
    AcquireSRWLockExclusive(&eng->io_lock);
    bool bad = s->so && (rata_wa_lost(s->so->s) || lget(&s->so->stale));
    if (s->want != (key != NULL) || (key && memcmp(&s->key, key, sizeof(*key)) != 0) || bad) {
        old = s->so;
        s->so       = NULL;
        s->want     = key != NULL;
        s->why      = key ? RATA_STREAM_OPENING : RATA_STREAM_NONE;
        s->hold     = true;                  /* until the audio thread has let go of the old one */
        s->retry_at = GetTickCount();
        s->rev++;
        if (key) s->key = *key;
    }
    StreamObj* so = s->so;
    if (so) InterlockedIncrement(&so->refs);
    if (s->want_midi != (midi_name != NULL) || (midi_name && strcmp(s->midi_name, midi_name) != 0)) {
        old_md = s->md;
        s->md = NULL;
        s->want_midi = midi_name != NULL;
        snprintf(s->midi_name, sizeof(s->midi_name), "%s", midi_name ? midi_name : "");
        InterlockedExchange(&eng->io_poke, 1);
    }
    *md = s->md;
    if (*md) InterlockedIncrement(&(*md)->refs);
    ReleaseSRWLockExclusive(&eng->io_lock);
    stream_put(eng, old);
    midi_put(eng, old_md);
    return so;
}

static void bus_set(RataAudioEngine* eng, int b, BusObj* o)
{
    BusObj* old = eng->bus_keep[b];
    if (old == o) return;
    AcquireSRWLockExclusive(&eng->bus_lock);
    eng->bus_keep[b] = o;
    ReleaseSRWLockExclusive(&eng->bus_lock);
    bus_put(old);
}

static BusObj* bus_get(RataAudioEngine* eng, int b, uint32_t id)
{
    BusObj* o = eng->bus_keep[b];
    if (!o || o->id != id) {
        o = (BusObj*)calloc(1, sizeof(*o));
        if (o) {
            o->refs = 1;
            o->id   = id;
            o->p    = rata_shm_open_or_create(id, &o->h);
            if (!o->p) { free(o); o = NULL; }
        }
        bus_set(eng, b, o);
        if (!o) return NULL;
    }
    o->refs++;
    return o;
}

static uint32_t live_host_sr(RataAudioEngine* eng)
{
    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        BusObj* o = eng->bus_keep[b];
        if (!o || !rata_shm_app_running(o->p)) continue;
        LONG sr = rata_shm_get(&o->p->host_sample_rate);
        if (sr >= 8000) return clamp_valid_sr((uint32_t)sr);
    }
    return 0u;
}

/* Auto: the rate of the ASIO program that is running; without one, 44.1 or 48 kHz, whichever the
   first output's device is a multiple of. It stays when the program stops. */
static uint32_t wanted_sr(RataAudioEngine* eng, const Snap* s)
{
    if (s->cfg_sr) return clamp_valid_sr(s->cfg_sr);
    uint32_t host = live_host_sr(eng);
    if (host) {
        eng->auto_sr = host;
    } else if (s->out_sr && s->out_sr != eng->seen_out_sr) {
        eng->auto_sr = (s->out_sr % 11025u == 0u) ? 44100u : 48000u;
    }
    if (s->out_sr) eng->seen_out_sr = s->out_sr;
    return eng->auto_sr ? eng->auto_sr : RATA_DEFAULT_SR;
}

static Graph* graph_build(RataAudioEngine* eng, Snap* snap, uint32_t sr)
{
    const Graph* prev = eng->pub;
    Graph* g = (Graph*)calloc(1, sizeof(*g));
    if (!g) return NULL;
    const int n = snap->n_nodes, nw = snap->n_wires;
    const SnapWire* sw = snap_wires(snap);
    g->snap = snap;
    snap->refs++;
    g->sr     = sr;
    g->nodes  = (GNode*)calloc((size_t)n + 1u, sizeof(GNode));
    g->wires  = (GWire*)calloc((size_t)nw + 1u, sizeof(GWire));
    g->order  = (int*)calloc((size_t)n + 1u, sizeof(int));
    g->old_node_out = (uint8_t*)calloc((size_t)(prev ? prev->n : 0) + 1u, 1);
    g->old_wire_out = (uint8_t*)calloc((size_t)(prev ? prev->nw : 0) + 1u, 1);
    int* tmp = (int*)calloc((size_t)(2 * n + 2 * nw) + 1u, sizeof(int));
    if (!g->nodes || !g->wires || !g->order || !g->old_node_out || !g->old_wire_out || !tmp) {
        free(tmp);
        graph_free(eng, g);
        return NULL;
    }
    g->n = n;
    for (int i = 0; i < RATA_MAX_NODES; ++i) g->idx[i] = -1;

    uint32_t min_buf = 0u;
    for (int i = 0; i < n; ++i) {
        const RataNode* nd = &snap_nodes(snap)[i];
        g->idx[snap->slot[i]] = i;
        if (rata_node_is_wasapi(nd->kind) && nd->buf_samples >= 32u) {
            uint32_t b = clamp_u32(nd->buf_samples, 32u, RATA_MAX_STEP);
            if (min_buf == 0u || b < min_buf) min_buf = b;
        }
    }
    g->step = min_buf ? min_buf : clamp_u32(snap->cfg_buf, 32u, RATA_MAX_STEP);

    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        const RataBus* bus = &snap->buses[b];
        if (!bus->used) {
            bus_set(eng, b, NULL);
            continue;
        }
        BusObj* o = g->bus[b] = bus_get(eng, b, bus->id);
        if (!o) continue;
        snprintf(o->p->bus_name, sizeof(o->p->bus_name), "%s", bus->name);
        InterlockedExchange(&o->p->channels, bus->routing == RATA_ROUTING_MONO ? 1 : 2);
        InterlockedExchange(&o->p->buffer_samples, (LONG)g->step);
    }

    for (int i = 0; i < n; ++i) {
        GNode* gn = &g->nodes[i];
        const RataNode* nd = &snap_nodes(snap)[i];
        const GNode* pn = NULL;
        gn->nd   = nd;
        gn->slot = snap->slot[i];
        gn->uid  = snap->uid[i];
        gn->bus  = -1;
        if (prev && prev->idx[gn->slot] >= 0) {
            pn = &prev->nodes[prev->idx[gn->slot]];
            if (pn->uid != gn->uid) pn = NULL;
        }
        if (nd->kind == RATA_NODE_BUS) {
            for (int b = 0; b < RATA_MAX_BUSES; ++b) {
                if (g->bus[b] && snap->buses[b].id == nd->bus_id) {
                    gn->bus  = b;
                    gn->mono = snap->buses[b].routing == RATA_ROUTING_MONO;
                    break;
                }
            }
        }
        RataWaKey key;
        const bool dev = rata_node_is_wasapi(nd->kind);
        if (dev) {
            memset(&key, 0, sizeof(key));
            key.kind    = nd->kind;
            key.mode    = nd->audio_mode;
            key.buf     = clamp_u32(nd->buf_samples ? nd->buf_samples : g->step, 32u, RATA_MAX_STEP);
            key.req_sr  = nd->sample_rate;
            key.eng_sr  = sr;
            key.ch_pair = nd->kind == RATA_NODE_APP ? 0u : nd->ch_pair;
            wcsncpy(key.dev_id, nd->dev_id, 255);
        }
        const bool at   = nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_AUTOTUNE;
        const bool midi = at && nd->at_on && nd->at_mode == RATA_AT_MIDI_IN;
        gn->so = io_request(eng, gn->slot, dev ? &key : NULL, midi ? nd->at_midi_in_name : NULL, &gn->md);

        if (nd->kind == RATA_NODE_AUDIO_PROC) {
            if (pn && pn->dsp && pn->dsp->sr == sr && pn->dsp->type == nd->proc_type) {
                gn->dsp = pn->dsp;
                gn->dsp->refs++;
            } else {
                gn->dsp = dsp_make(nd, gn->uid, sr);
            }
        }
        if (at && nd->at_midi_path[0]) {
            if (pn && pn->seq && wcscmp(pn->seq->path, nd->at_midi_path) == 0) {
                gn->seq = pn->seq;
                gn->seq->refs++;
            } else if (nd->at_mode == RATA_AT_MIDI_FILE && (gn->seq = (SeqObj*)calloc(1, sizeof(SeqObj))) != NULL) {
                gn->seq->refs = 1;
                wcsncpy(gn->seq->path, nd->at_midi_path, 259);
                gn->seq->seq = rata_midi_load_file(nd->at_midi_path);
            }
        }
    }
    for (int s = 0; s < RATA_MAX_NODES; ++s) {              /* slots that are empty now */
        if (g->idx[s] >= 0) continue;
        MidiDev* md = NULL;
        io_request(eng, s, NULL, NULL, &md);
    }

    /* Wires grouped by destination, and the processing order */
    int ne = 0;
    for (int i = 0; i < n; ++i) {
        GNode* gn = &g->nodes[i];
        gn->w0 = g->nw;
        for (int w = 0; w < nw; ++w) {
            if (sw[w].dst != i) continue;
            GWire* gw = &g->wires[g->nw++];
            gw->src    = sw[w].src;
            gw->src_ch = sw[w].src_ch;
            gw->dst_in = (gn->mono && sw[w].dst_in == WIRE_R) ? WIRE_L : sw[w].dst_in;
            gw->on     = !sw[w].muted;
            if (gw->dst_in >= WIRE_SC_BOTH) gn->sc = true;
            if (gn->nd->kind != RATA_NODE_BUS) {
                tmp[2 * n + ne]      = sw[w].src;
                tmp[2 * n + nw + ne] = i;
                ne++;
            }
        }
        gn->wn = g->nw - gn->w0;
    }
    rata_graph_topo_order(n, tmp + 2 * n, tmp + 2 * n + nw, ne, g->order, tmp);
    free(tmp);
    find_listeners(g);
    find_delays(eng, g);

    /* Wires that were already playing go on as they are */
    for (int i = 0; i < n; ++i) {
        GNode* gn = &g->nodes[i];
        int pi = prev ? prev->idx[gn->slot] : -1;
        const GNode* pn = (pi >= 0 && prev->nodes[pi].uid == gn->uid) ? &prev->nodes[pi] : NULL;
        for (int w = gn->w0; w < gn->w0 + gn->wn; ++w) {
            GWire* gw = &g->wires[w];
            for (int k = pn ? pn->w0 : 0; pn && !gw->rt && k < pn->w0 + pn->wn; ++k) {
                const GWire* pw = &prev->wires[k];
                const GNode* ps = &prev->nodes[pw->src];
                if (g->old_wire_out[k] || !pw->rt || pw->src_ch != gw->src_ch || pw->dst_in != gw->dst_in || pw->deep != gw->deep ||
                    ps->slot != g->nodes[gw->src].slot || ps->uid != g->nodes[gw->src].uid ||
                    gw->delay + RATA_MAX_STEP > pw->rt->len) continue;
                gw->rt = pw->rt;
                gw->rt->refs++;
                g->old_wire_out[k] = 1;                     /* taken; turned around below */
            }
            if (!gw->rt) {                                  /* to an encoder: room for any change of its delay */
                uint32_t room = gn->nd->kind == RATA_NODE_AUDIO_ENC ? 2u * RATA_AUDIO_REC_MS * sr / 1000u : 0u;
                gw->rt = wire_make(gw->delay, room);
            }
        }
    }
    if (prev) {
        for (int k = 0; k < prev->nw; ++k) {
            g->old_wire_out[k] = !g->old_wire_out[k];
            if (g->old_wire_out[k]) g->has_out = true;
        }
        for (int i = 0; i < prev->n; ++i) {
            const GNode* pn = &prev->nodes[i];
            int k = g->idx[pn->slot];
            const GNode* gn = k >= 0 ? &g->nodes[k] : NULL;
            g->old_node_out[i] = !gn || gn->uid != pn->uid || gn->so != pn->so || gn->dsp != pn->dsp || gn->bus != pn->bus;
            if (g->old_node_out[i]) g->has_out = true;
        }
    }
    return g;
}

/* Gives g to the audio thread and, once it plays, lets go of the graph before it */
static void graph_publish(RataAudioEngine* eng, Graph* g)
{
    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        if (g->bus[b]) InterlockedExchange(&g->bus[b]->p->sample_rate, (LONG)g->sr);
    }
    InterlockedExchangePointer((PVOID volatile*)&eng->next, g);
    while (InterlockedCompareExchangePointer((PVOID volatile*)&eng->next, NULL, NULL) != NULL) {
        HANDLE w[2] = { eng->ev_ack, eng->th_audio };
        DWORD r = WaitForMultipleObjects(2, w, FALSE, 100);
        if (r == WAIT_OBJECT_0 + 1 || r == WAIT_FAILED) break;
    }
    if (InterlockedExchangePointer((PVOID volatile*)&eng->next, NULL) != NULL) {     /* the audio thread ended first */
        graph_free(eng, g);
        return;
    }
    Graph* old = eng->pub;
    eng->pub = g;
    graph_free(eng, old);
    AcquireSRWLockExclusive(&eng->io_lock);
    bool held = false;
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        held = held || eng->io[i].hold;
        eng->io[i].hold = false;
    }
    ReleaseSRWLockExclusive(&eng->io_lock);
    if (held || lget(&eng->io_poke)) SetEvent(eng->ev_io);
}

static double stream_latency(const GNode* n)
{
    if (!n->so) return 0.0;
    RataAudioStreamInfo in;
    memset(&in, 0, sizeof(in));
    rata_wa_info(n->so->s, &in);
    return (double)in.latency_ms * 1e-3;
}

/* What an ASIO program has to add for RATA: from the inputs that reach its bus, and to the
   outputs its bus reaches. The longest of each. */
static void tell_bus_latency(RataAudioEngine* eng)
{
    const Graph* g = eng->pub;
    if (!g || !g->path) return;
    double in[RATA_MAX_BUSES] = { 0 }, out[RATA_MAX_BUSES] = { 0 };
    const double sr = (double)g->sr;
    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        if (n->nd->kind == RATA_NODE_BUS && n->bus >= 0) {
            for (int w = n->w0; w < n->w0 + n->wn; ++w) {
                const GWire* gw = &g->wires[w];
                const int32_t* p = g->path + (size_t)gw->src * (size_t)g->n;
                for (int s = 0; s < g->n && gw->on; ++s) {
                    if (p[s] < 0 || g->nodes[s].nd->kind != RATA_NODE_INPUT) continue;
                    double t = (double)(p[s] + (int32_t)gw->delay) / sr + stream_latency(&g->nodes[s]);
                    if (t > in[n->bus]) in[n->bus] = t;
                }
            }
        } else if (n->nd->kind == RATA_NODE_OUTPUT) {
            const int32_t* p = g->path + (size_t)i * (size_t)g->n;
            double dev = stream_latency(n);
            for (int s = 0; s < g->n; ++s) {
                int b = g->nodes[s].bus;
                if (p[s] < 0 || b < 0) continue;
                double t = (double)p[s] / sr + dev;
                if (t > out[b]) out[b] = t;
            }
        }
    }
    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        BusObj* o = g->bus[b];
        if (!o) continue;
        double wait = (double)rata_shm_get(&o->rd.level) / sr + 0.5 * (double)g->step / sr;   /* in the bridge itself */
        InterlockedExchange(&o->p->rata_in_us, (LONG)(in[b] * 1e6));
        InterlockedExchange(&o->p->rata_out_us, (LONG)((out[b] + wait) * 1e6));
    }
}

/* Something a graph was built on has changed by itself: a device or an amount of oversampling */
static bool graph_outdated(RataAudioEngine* eng)
{
    const Graph* g = eng->pub;
    if (!g) return false;
    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        if (n->so && (rata_wa_lost(n->so->s) || lget(&n->so->stale))) return true;
        if (n->dsp && node_latency(eng, n->dsp, n->nd, g->sr) != n->lat) return true;
        if (n->rec && n->use_live && fabs(source_age(g, n, false) - n->src_age[0]) > 0.003) return true;
        if (n->use_deep && fabs(source_age(g, n, true) - n->src_age[1]) > 0.0005) return true;
    }
    return false;
}

static DWORD WINAPI ctl_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    DWORD last_lat = 0;
    while (!lget(&eng->stop_req)) {
        Snap* s = (Snap*)InterlockedExchangePointer((PVOID volatile*)&eng->pending, NULL);
        bool build = InterlockedExchange(&eng->io_changed, 0) != 0;
        if (s) {
            snap_put(eng->snap);
            eng->snap = s;
            s->refs   = 1;
            build     = true;
        }
        if (eng->snap) {
            uint32_t sr = wanted_sr(eng, eng->snap);
            if (build || !eng->pub || sr != eng->pub->sr || graph_outdated(eng)) {
                Graph* g = graph_build(eng, eng->snap, sr);
                if (g) graph_publish(eng, g);
            }
        }
        DWORD t = GetTickCount();
        if (t - last_lat >= 500u) {
            last_lat = t;
            tell_bus_latency(eng);
        }
        WaitForSingleObject(eng->ev_ctl, 100);
    }
    WaitForSingleObject(eng->th_audio, INFINITE);
    graph_free(eng, eng->pub);
    eng->pub = NULL;
    for (int b = 0; b < RATA_MAX_BUSES; ++b) bus_set(eng, b, NULL);
    snap_put(eng->snap);
    eng->snap = NULL;
    return 0;
}

/* ---- device thread --------------------------------------------------------------------------- */

static void CALLBACK midi_in_cb(HMIDIIN hmi, UINT msg, DWORD_PTR inst, DWORD_PTR p1, DWORD_PTR p2)
{
    (void)hmi; (void)p2;
    if (msg != MIM_DATA) return;
    MidiDev* m  = (MidiDev*)(void*)inst;
    uint32_t st = (uint32_t)(p1 & 0xF0u), ch = (uint32_t)(p1 & 0x0Fu);
    uint32_t d1 = (uint32_t)(p1 >> 8) & 0x7Fu, d2 = (uint32_t)(p1 >> 16) & 0x7Fu;
    uint32_t w  = d1 >> 5, bit = 1u << (d1 & 31u);

    if (st == 0x90u && d2 > 0u) {
        m->keys[ch][w] |= bit;
        InterlockedOr(&m->on[ch][w], (LONG)bit);
    } else if (st == 0x80u || st == 0x90u) {
        m->keys[ch][w] &= ~bit;
        if (!m->pedal[ch]) InterlockedAnd(&m->on[ch][w], ~(LONG)bit);
    } else if (st == 0xB0u) {
        if (d1 == 120u || d1 == 123u) memset(m->keys[ch], 0, sizeof(m->keys[ch]));   /* all sound / notes off */
        if (d1 == 64u)                     m->pedal[ch] = d2 >= 64u;
        else if (d1 == 120u || d1 == 121u) m->pedal[ch] = false;
        if ((d1 == 64u || d1 == 120u || d1 == 121u || d1 == 123u) && !m->pedal[ch]) {
            for (int k = 0; k < 4; ++k) InterlockedExchange(&m->on[ch][k], (LONG)m->keys[ch][k]);
        }
    }
}

static void close_pending(RataAudioEngine* eng)
{
    AcquireSRWLockExclusive(&eng->io_lock);
    StreamObj* s = eng->close_s;
    MidiDev*   m = eng->close_m;
    eng->close_s = NULL;
    eng->close_m = NULL;
    ReleaseSRWLockExclusive(&eng->io_lock);
    while (s) {
        StreamObj* n = s->next;
        rata_wa_close(s->s);
        free(s);
        s = n;
    }
    while (m) {
        MidiDev* n = m->next;
        midiInStop(m->h);
        midiInReset(m->h);
        midiInClose(m->h);
        free(m);
        m = n;
    }
}

/* One handle per MIDI device however many nodes listen to it (Windows gives only one) */
static void sync_midi(RataAudioEngine* eng)
{
    RataMidiInputInfo list[RATA_MAX_MIDI_IN];
    int  want[RATA_MAX_NODES];                              /* index in list, -1 */
    bool needed[RATA_MAX_MIDI_IN] = { false };
    bool any = false;
    char names[RATA_MAX_NODES][64];
    AcquireSRWLockShared(&eng->io_lock);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        want[i] = eng->io[i].want_midi ? 0 : -1;
        any = any || eng->io[i].want_midi;
        memcpy(names[i], eng->io[i].midi_name, sizeof(names[i]));
    }
    ReleaseSRWLockShared(&eng->io_lock);
    for (int k = 0; k < RATA_MAX_MIDI_IN; ++k) any = any || eng->midi[k];
    if (!any) return;

    int n = rata_midi_enum_inputs(list, RATA_MAX_MIDI_IN);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (want[i] < 0) continue;
        want[i] = -1;
        for (int k = 0; k < n && want[i] < 0; ++k) {
            if (!names[i][0] || _stricmp(list[k].name, names[i]) == 0) want[i] = k;
        }
        if (want[i] >= 0) needed[want[i]] = true;
    }

    MidiDev* dev[RATA_MAX_MIDI_IN] = { NULL };              /* open device of each list entry */
    for (int o = 0; o < RATA_MAX_MIDI_IN; ++o) {
        MidiDev* m = eng->midi[o];
        if (!m) continue;
        int k = 0;
        while (k < n && (strcmp(list[k].name, m->name) != 0 || !needed[k] || dev[k])) k++;
        if (k < n) { dev[k] = m; continue; }
        eng->midi[o] = NULL;                                /* unplugged, or nobody listens */
        midi_put(eng, m);
    }
    for (int k = 0; k < n; ++k) {
        if (!needed[k] || dev[k]) continue;
        MidiDev* m = (MidiDev*)calloc(1, sizeof(*m));
        if (!m) continue;
        m->refs = 1;
        memcpy(m->name, list[k].name, sizeof(m->name));
        if (midiInOpen(&m->h, (UINT)list[k].id, (DWORD_PTR)midi_in_cb, (DWORD_PTR)m, CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
            free(m);
            continue;
        }
        midiInStart(m->h);
        dev[k] = m;
        for (int o = 0; o < RATA_MAX_MIDI_IN; ++o) if (!eng->midi[o]) { eng->midi[o] = m; break; }
    }

    MidiDev* drop[RATA_MAX_NODES];
    bool changed = false;
    AcquireSRWLockExclusive(&eng->io_lock);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        IoSlot* s = &eng->io[i];
        MidiDev* m = want[i] >= 0 ? dev[want[i]] : NULL;
        drop[i] = NULL;
        if (!s->want_midi || strcmp(s->midi_name, names[i]) != 0 || s->md == m) continue;
        drop[i] = s->md;
        s->md = m;
        if (m) InterlockedIncrement(&m->refs);
        changed = true;
    }
    ReleaseSRWLockExclusive(&eng->io_lock);
    for (int i = 0; i < RATA_MAX_NODES; ++i) midi_put(eng, drop[i]);
    if (changed) {
        InterlockedExchange(&eng->io_changed, 1);
        SetEvent(eng->ev_ctl);
    }
}

static const wchar_t* app_exe(const RataWaKey* k)
{
    return wcsncmp(k->dev_id, L"APP:", 4) == 0 ? k->dev_id + 4 : k->dev_id;
}

static void find_apps(RataAudioEngine* eng, uint32_t pids[RATA_MAX_NODES])
{
    static wchar_t exe[RATA_MAX_NODES][256];                /* device thread only */
    const wchar_t* ptr[RATA_MAX_NODES];
    uint32_t       pid[RATA_MAX_NODES];
    int            node[RATA_MAX_NODES], n = 0;
    AcquireSRWLockShared(&eng->io_lock);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        pids[i] = 0u;
        if (!eng->io[i].want || eng->io[i].key.kind != RATA_NODE_APP) continue;
        wcscpy(exe[n], app_exe(&eng->io[i].key));
        ptr[n]    = exe[n];
        node[n++] = i;
    }
    ReleaseSRWLockShared(&eng->io_lock);
    rata_devices_find_root_pids(ptr, n, pid);
    for (int k = 0; k < n; ++k) pids[node[k]] = pid[k];
}

static void open_streams(RataAudioEngine* eng, RataWaEnv* env, const uint32_t pids[RATA_MAX_NODES])
{
    for (int i = 0; i < RATA_MAX_NODES && !lget(&eng->stop_req); ++i) {
        IoSlot* s = &eng->io[i];
        RataWaKey key;
        uint32_t  rev = 0;
        AcquireSRWLockShared(&eng->io_lock);
        bool go = s->want && !s->so && !s->hold && (LONG)(GetTickCount() - s->retry_at) >= 0;
        if (go) { key = s->key; rev = s->rev; }
        ReleaseSRWLockShared(&eng->io_lock);
        if (!go) continue;
        close_pending(eng);                                 /* the same device may still be open in there */

        int why = RATA_STREAM_NO_DEVICE;
        RataWaStream* ws = rata_wa_open(env, &key, pids[i], &why);
        StreamObj* o = ws ? (StreamObj*)calloc(1, sizeof(*o)) : NULL;
        if (o) {
            o->refs = 1;
            o->s    = ws;
        }
        AcquireSRWLockExclusive(&eng->io_lock);
        bool keep = s->rev == rev;                          /* asked for something else meanwhile? */
        if (keep) {
            s->so       = o;
            s->why      = why;
            s->retry_at = GetTickCount() + 1000u;
        }
        ReleaseSRWLockExclusive(&eng->io_lock);
        if (ws && (!keep || !o)) rata_wa_close(ws);
        if (!keep) free(o);
        if (keep && o) {
            InterlockedExchange(&eng->io_changed, 1);
            SetEvent(eng->ev_ctl);
        }
    }
}

static DWORD WINAPI io_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    HRESULT    hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    RataWaEnv* env    = rata_wa_env_create();
    DWORD      last   = GetTickCount() - 1000u;
    uint32_t   pids[RATA_MAX_NODES] = { 0 };

    while (!lget(&eng->stop_req)) {
        bool tick = GetTickCount() - last >= 1000u, app = false, due = false;
        bool poke = InterlockedExchange(&eng->io_poke, 0) != 0;
        close_pending(eng);
        AcquireSRWLockExclusive(&eng->io_lock);
        for (int i = 0; i < RATA_MAX_NODES; ++i) {
            IoSlot* s = &eng->io[i];
            if (!s->want) continue;
            /* Devices came or went: try before the second is over, but not in a row */
            if (poke && GetTickCount() - (s->retry_at - 1000u) >= 250u) s->retry_at = GetTickCount();
            if (!s->so && !s->hold && (LONG)(GetTickCount() - s->retry_at) >= 0) due = true;
            if (s->key.kind == RATA_NODE_APP) app = true;
        }
        ReleaseSRWLockExclusive(&eng->io_lock);
        if (app && (tick || due)) find_apps(eng, pids);
        else if (!app) memset(pids, 0, sizeof(pids));
        if (due) open_streams(eng, env, pids);
        if (tick) {
            last = GetTickCount();
            bool stale = false;
            for (int i = 0; i < RATA_MAX_NODES; ++i) {
                AcquireSRWLockShared(&eng->io_lock);
                StreamObj* o = eng->io[i].so;
                if (o) InterlockedIncrement(&o->refs);
                ReleaseSRWLockShared(&eng->io_lock);
                if (!o) continue;
                if (env && !rata_wa_check(env, o->s, pids[i])) {
                    InterlockedExchange(&o->stale, 1);
                    stale = true;
                }
                stream_put(eng, o);
            }
            if (stale) SetEvent(eng->ev_ctl);
        }
        if (tick || poke) sync_midi(eng);
        WaitForSingleObject(eng->ev_io, 250);
    }

    WaitForSingleObject(eng->th_ctl, INFINITE);             /* after it nobody holds a stream but the slots */
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        stream_put(eng, eng->io[i].so);
        midi_put(eng, eng->io[i].md);
        eng->io[i].so = NULL;
        eng->io[i].md = NULL;
    }
    for (int k = 0; k < RATA_MAX_MIDI_IN; ++k) { midi_put(eng, eng->midi[k]); eng->midi[k] = NULL; }
    close_pending(eng);
    rata_wa_env_destroy(env);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

/* ---- audio thread ---------------------------------------------------------------------------- */

static void clear_instances(RataProcState* d)
{
    d->autotune = NULL;
    d->vib_pitch_l = d->vib_pitch_r = NULL;
    d->fx         = NULL;
    d->tuner_ring = NULL;
}

/* Another node in the slot: everything from zero. The loudness meter starts over by itself (the
   inspector may be reading it). */
static void reset_state(RataProcState* d)
{
    size_t a = offsetof(RataProcState, loud), b = a + sizeof(d->loud);
    memset(d, 0, a);
    memset((char*)d + b, 0, sizeof(*d) - b);
    d->loud.armed = false;
    d->last_midi  = -1;
    InterlockedExchange(&d->tuner_midi, -1);
    InterlockedExchange(&d->at_status_midi, -1);
}

static void adopt_graph(RataAudioEngine* eng, Graph* g)
{
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        RataProcState* d = &eng->dsp[i];
        const GNode*   n = g->idx[i] >= 0 ? &g->nodes[g->idx[i]] : NULL;
        if (!n) {
            if (eng->a_uid[i]) {
                clear_instances(d);
                reset_state(d);
                eng->a_uid[i] = 0u;
                eng->a_dsp[i] = NULL;
                eng->a_so[i]  = NULL;
                eng->gain[i]  = 0.0f;
                memset(eng->env[i], 0, sizeof(eng->env[i]));
                InterlockedExchange(&eng->lv_on[i], 0);
            }
            continue;
        }
        if (eng->a_uid[i] != n->uid) {
            clear_instances(d);
            reset_state(d);
            eng->a_uid[i] = n->uid;
            eng->a_dsp[i] = NULL;
            eng->gain[i]  = 0.0f;
            memset(eng->env[i], 0, sizeof(eng->env[i]));
            InterlockedExchange(&eng->lv_on[i], 1);
        }
        if (eng->a_so[i] != n->so) {
            eng->a_so[i] = n->so;
            eng->gain[i] = 0.0f;
        }
        if (eng->a_dsp[i] != n->dsp) {
            eng->a_dsp[i] = n->dsp;
            eng->gain[i]  = 0.0f;
            clear_instances(d);
            if (n->dsp) {
                d->autotune    = n->dsp->at;
                d->vib_pitch_l = n->dsp->vib_l;
                d->vib_pitch_r = n->dsp->vib_r;
                d->fx          = n->dsp->fx;
                d->tuner_ring  = n->dsp->tuner;
            }
        }
        if (d->autotune) {
            rata_autotune_set_midi_seq(d->autotune, n->seq ? n->seq->seq : NULL);
            rata_autotune_set_midi_ch(d->autotune, n->nd->at_midi_ch);
        }
    }
    eng->cur = g;
    InterlockedExchange(&eng->cur_sr, (LONG)g->sr);
    InterlockedExchange(&eng->cur_step, (LONG)g->step);
    InterlockedExchangePointer((PVOID volatile*)&eng->next, NULL);      /* from here on the old graph is not ours */
    SetEvent(eng->ev_ack);
}

static float ramp_to(float g, float target, float max_move)
{
    if (g < target) return g + max_move < target ? g + max_move : target;
    return g - max_move > target ? g - max_move : target;
}

static void apply_gain(float* lr, uint32_t n, float g0, float g1)
{
    if (g0 == 1.0f && g1 == 1.0f) return;
    if (g0 == 0.0f && g1 == 0.0f) { memset(lr, 0, (size_t)n * 2u * sizeof(float)); return; }
    const float d = (g1 - g0) / (float)n;
    for (uint32_t i = 0; i < n; ++i) {
        float g = g0 + d * (float)(i + 1u);
        lr[i * 2u]      *= g;
        lr[i * 2u + 1u] *= g;
    }
}

/* Adds a wire to the stereo buffer db */
static void mix_wire(const GWire* gw, const float* src, float* db, uint32_t n, float max_move, uint32_t fade_len, bool out)
{
    WireRt* r = gw->rt;
    if (!r) return;
    const uint32_t mask = r->len - 1u;
    for (uint32_t i = 0; i < n; ++i) r->ring[(r->wp + i) & mask] = src[i * 2u + gw->src_ch];

    const float g0 = r->gain, g1 = ramp_to(g0, gw->on && !out ? 1.0f : 0.0f, max_move);
    r->gain = g1;
    if (r->delay == r->delay_to && gw->delay != r->delay) {
        r->delay_to = gw->delay;
        r->fade     = 0u;
    }
    if (g0 == 0.0f && g1 == 0.0f) {
        r->delay = r->delay_to = gw->delay;                 /* nobody hears it: no need to fade */
        r->wp += n;
        return;
    }
    const float    d  = (g1 - g0) / (float)n;
    const uint32_t lo = (gw->dst_in == WIRE_R || gw->dst_in == WIRE_SC_R) ? 1u : 0u;
    const uint32_t hi = gw->dst_in == WIRE_SC_BOTH ? 1u : lo;
    for (uint32_t i = 0; i < n; ++i) {
        float v = r->ring[(r->wp + i - r->delay) & mask];
        if (r->delay != r->delay_to) {
            float t = (float)(++r->fade) / (float)fade_len;
            v += t * (r->ring[(r->wp + i - r->delay_to) & mask] - v);
            if (r->fade >= fade_len) r->delay = r->delay_to;
        }
        v *= g0 + d * (float)(i + 1u);
        db[i * 2u + lo] += v;
        if (hi != lo) db[i * 2u + hi] += v;
    }
    r->wp += n;
}

static void sum_wires(RataAudioEngine* eng, const Graph* g, const GNode* n, const Graph* next, float* db, float* sc, float max_move, uint32_t fade_len)
{
    for (int w = n->w0; w < n->w0 + n->wn; ++w) {
        const GWire* gw = &g->wires[w];
        mix_wire(gw, (gw->deep ? eng->deep_buf : eng->node_buf)[g->nodes[gw->src].slot], gw->dst_in >= WIRE_SC_BOTH ? sc : db, g->step,
                 max_move, fade_len, next && next->old_wire_out[w]);
    }
}

static void meter(RataAudioEngine* eng, int slot, int side, const float* lr, uint32_t n, float fall)
{
    float pk[2] = { 0.0f, 0.0f };
    for (uint32_t i = 0; i < n; ++i) {
        float l = fabsf(lr[i * 2u]), r = fabsf(lr[i * 2u + 1u]);
        if (l > pk[0]) pk[0] = l;
        if (r > pk[1]) pk[1] = r;
    }
    for (int c = 0; c < 2; ++c) {
        float* e = &eng->env[slot][side][c];
        *e *= fall;
        if (pk[c] > *e) *e = pk[c];
        InterlockedExchange(&eng->lv_peak[slot][side][c], fbits(*e));
    }
    if (pk[0] >= 0.9999f || pk[1] >= 0.9999f) InterlockedIncrement(&eng->lv_clip[slot][side]);
}

/* src NULL: silence */
static void tap_write(float* ring, uint32_t at, const float* src, uint32_t n)
{
    at &= RATA_AUDIO_TAP_FRAMES - 1u;
    const uint32_t a = n < RATA_AUDIO_TAP_FRAMES - at ? n : RATA_AUDIO_TAP_FRAMES - at, b = n - a;
    const size_t   fr = 2u * sizeof(float);
    if (!src) { memset(ring + at * 2u, 0, a * fr); memset(ring, 0, b * fr); return; }
    memcpy(ring + at * 2u, src, a * fr);
    memcpy(ring, src + a * 2u, b * fr);
}

static void process_proc(RataAudioEngine* eng, const Graph* g, const GNode* n, const float* sc)
{
    const int       i  = n->slot;
    const RataNode* nd = n->nd;
    float*          buf = eng->node_buf[i];
    RataProcCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.sr      = g->sr;
    ctx.dry_tmp = eng->dry_tmp;
    ctx.sc      = sc;
    if (nd->proc_type == RATA_APROC_AUTOTUNE) {
        for (int w = 0; w < 4; ++w) {
            if (nd->at_mode == RATA_AT_KEYBOARD) {
                ctx.ext_notes[w] = (uint32_t)lget(&eng->kbd_notes[i][w]);
            } else if (nd->at_mode == RATA_AT_MIDI_IN && n->md) {
                for (int c = 0; c < 16; ++c) {
                    if (nd->at_midi_ch == 0u || nd->at_midi_ch == c + 1) ctx.ext_notes[w] |= (uint32_t)lget(&n->md->on[c][w]);
                }
            }
        }
    }
    rata_proc_process(&eng->dsp[i], nd, buf, g->step, &ctx);
    Tap* t = eng->tap[i];
    if (t) {
        uint32_t w = (uint32_t)lget(&eng->tap_clock);
        tap_write(t->ring, w, buf, g->step);
        if (t->ref) tap_write(t->ref, w, sc, g->step);
        InterlockedExchange(&t->has_ref, sc != NULL);
        InterlockedExchange(&t->age, (LONG)n->age);
        t->fresh = true;
    }
    /* A Match whose base comes in at the ring lets that one through (a change of sides is faded) */
    if (nd->proc_type == RATA_APROC_MATCH) {
        const float to = nd->fx.val[RATA_AMT_BASE] > 0.5f ? 1.0f : 0.0f, from = eng->match_side[i];
        if (to > 0.0f || from > 0.0f) {
            for (uint32_t f = 0; f < g->step; ++f) {
                float k = from + (to - from) * (float)(f + 1u) / (float)g->step;
                for (uint32_t c = 0; c < 2u; ++c) { float* v = &buf[f * 2u + c]; *v = *v * (1.0f - k) + (sc ? sc[f * 2u + c] : 0.0f) * k; }
            }
        }
        eng->match_side[i] = to;
    }
}

/* One engine block:
   1. the buses take what their ASIO programs sent;
   2. every node runs in graph order: sources fill their buffer, the others sum their input wires
      and process (Audio Processor), hand the block to the export (Audio Encoder) or play it (Output);
   3. the wires into Bus nodes are sent to the programs.
   next: a graph waiting for what it does not keep to fade out. True when that has happened. */
static bool process_block(RataAudioEngine* eng, const Graph* g, const Graph* next)
{
    const uint32_t step     = g->step;
    const size_t   bytes    = (size_t)step * 2u * sizeof(float);
    const float    dt       = (float)step / (float)g->sr;
    const float    max_move = dt / (float)ENG_RAMP_S;
    const uint32_t fade_len = (uint32_t)(2.0 * ENG_RAMP_S * (double)g->sr);
    const float    fall     = expf(-2.302585f * dt / 0.6f);
    const int64_t  now      = now_hns();
    bool           silent   = true;

    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        BusObj* o = g->bus[b];
        if (!o) continue;
        memset(eng->bus_to_app[b], 0, bytes);
        LONG hsr = rata_shm_get(&o->p->host_sample_rate), owner = rata_shm_get(&o->p->owner);
        if (owner != o->owner) {                                /* every start has its own: learn the margin afresh */
            o->owner = owner;
            o->rd.armed = o->rd.primed = o->rd.gap = false;
            o->rd.margin_us = 0u;
        }
        if (rata_shm_app_running(o->p) && hsr >= 8000) {
            uint32_t hb = clamp_u32((uint32_t)rata_shm_get(&o->p->host_block), 1u, 2048u);
            rata_shm_read(&o->rd, &o->p->fr_wp, o->p->fr_ring, eng->bus_from_app[b], step,
                          (uint32_t)((uint64_t)hb * g->sr / (uint32_t)hsr) + 1u, g->sr);
        } else {
            memset(eng->bus_from_app[b], 0, bytes);
            o->rd.armed = o->rd.primed = o->rd.gap = false;     /* it stopped: not a dropout */
        }
    }
    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        const int    s = n->slot;
        const bool   out = next && next->old_node_out[i];
        eng->g0[s] = eng->gain[s];
        eng->g1[s] = eng->gain[s] = ramp_to(eng->gain[s], (out || n->nd->muted) ? 0.0f : 1.0f, max_move);
        if (out && eng->g1[s] > 0.0f) silent = false;
    }

    for (int k = 0; k < g->n; ++k) {
        const GNode*    n  = &g->nodes[g->order[k]];
        const RataNode* nd = n->nd;
        const int       s  = n->slot;
        const bool      off = eng->g0[s] == 0.0f && eng->g1[s] == 0.0f;
        float* buf = eng->node_buf[s];

        switch (nd->kind) {
        case RATA_NODE_INPUT:
        case RATA_NODE_LOOPBACK:
        case RATA_NODE_APP:
            if (n->so) rata_wa_pull(n->so->s, n->use_live ? buf : NULL, n->use_deep ? eng->deep_buf[s] : NULL, step, now);   /* muted too: it stays in step with the device */
            if (!n->so || !n->use_live) memset(buf, 0, bytes);
            if (!n->so) memset(eng->deep_buf[s], 0, bytes);
            if (n->use_deep) {
                apply_gain(eng->deep_buf[s], step, eng->g0[s], eng->g1[s]);
                if (!n->use_live) {                                 /* for the meter; the gain is already in it */
                    memcpy(buf, eng->deep_buf[s], bytes);
                    meter(eng, s, 0, buf, step, fall);
                    continue;
                }
            }
            break;
        case RATA_NODE_BUS:
            if (n->bus < 0) { memset(buf, 0, bytes); break; }
            memcpy(buf, eng->bus_from_app[n->bus], bytes);
            if (n->mono) for (uint32_t f = 0; f < step; ++f) buf[f * 2u + 1u] = buf[f * 2u];
            break;
        default:
            memset(buf, 0, bytes);
            if (n->sc) memset(eng->sc_buf, 0, bytes);
            sum_wires(eng, g, n, next, buf, eng->sc_buf, max_move, fade_len);
            if (nd->kind == RATA_NODE_AUDIO_PROC && !off) process_proc(eng, g, n, n->sc ? eng->sc_buf : NULL);
            break;
        }
        apply_gain(buf, step, eng->g0[s], eng->g1[s]);
        meter(eng, s, 0, buf, step, fall);
        if (nd->kind == RATA_NODE_AUDIO_ENC)         rata_export_push_audio(s, buf, step, g->sr, nd->muted && off, (uint32_t)g->rec_age);
        else if (nd->kind == RATA_NODE_OUTPUT && n->so) rata_wa_push(n->so->s, buf, step, now);
    }

    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        if (n->nd->kind != RATA_NODE_BUS || n->bus < 0) continue;
        float* tmp = eng->dry_tmp;
        memset(tmp, 0, bytes);
        sum_wires(eng, g, n, next, tmp, tmp, max_move, fade_len);
        if (n->mono) for (uint32_t f = 0; f < step; ++f) tmp[f * 2u + 1u] = tmp[f * 2u];
        apply_gain(tmp, step, eng->g0[n->slot], eng->g1[n->slot]);
        meter(eng, n->slot, 1, tmp, step, fall);
        for (uint32_t f = 0; f < step * 2u; ++f) eng->bus_to_app[n->bus][f] += tmp[f];
    }
    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        BusObj* o = g->bus[b];
        if (!o) continue;
        rata_shm_write(&o->p->to_wp, o->p->to_ring, eng->bus_to_app[b], step);
        InterlockedExchange(&o->p->rata_hb_tick, (LONG)GetTickCount());
    }
    rata_export_audio_step_end(step, g->sr, (uint32_t)g->rec_age);

    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        Tap* t = eng->tap[i];
        if (!t) continue;
        if (!t->fresh) {                                         /* it did not run: muted, or gone */
            tap_write(t->ring, (uint32_t)lget(&eng->tap_clock), NULL, step);
            if (t->ref) tap_write(t->ref, (uint32_t)lget(&eng->tap_clock), NULL, step);
        }
        t->fresh = false;
    }
    InterlockedExchangeAdd(&eng->tap_clock, (LONG)step);

    for (int w = 0; next && silent && w < g->nw; ++w) {
        if (next->old_wire_out[w] && g->wires[w].rt && g->wires[w].rt->gain > 0.0f) silent = false;
    }
    return silent;
}

static DWORD WINAPI audio_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    DWORD   task_idx = 0;
    HANDLE  avrt = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);
    bool    period_set = timeBeginPeriod(1) == TIMERR_NOERROR;
    unsigned int fp = 0;
    _controlfp_s(&fp, _DN_FLUSH, _MCW_DN);       /* tails that fade for minutes must not get 100 times slower */

    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    int64_t  t0 = now_hns();                     /* when block 0 of the current rate and size began */
    int64_t  blocks = 0;
    uint32_t sr = 0u, step = 0u;
    float    load = 0.0f, load_peak = 0.0f;

    while (!lget(&eng->stop_req)) {
        Graph* next = (Graph*)InterlockedCompareExchangePointer((PVOID volatile*)&eng->next, NULL, NULL);
        if (next && (!eng->cur || !next->has_out)) {
            adopt_graph(eng, next);
            next = NULL;
        }
        if (!eng->cur) {
            WaitForSingleObject(eng->ev_audio, 5);
            continue;
        }
        if (eng->cur->sr != sr || eng->cur->step != step) {
            sr     = eng->cur->sr;
            step   = eng->cur->step;
            t0     = now_hns();
            blocks = 0;
        }
        const double  dur = 1e7 * (double)step / (double)sr;
        const int64_t due = t0 + (int64_t)((double)(blocks + 1) * dur);
        int64_t now = now_hns();
        if (now < due) {
            LARGE_INTEGER rel;
            rel.QuadPart = now - due;
            HANDLE waits[2] = { timer, eng->ev_audio };
            if (timer && SetWaitableTimer(timer, &rel, 0, NULL, NULL, FALSE)) WaitForMultipleObjects(2, waits, FALSE, 100);
            else WaitForSingleObject(eng->ev_audio, 1);
            continue;
        }
        if ((double)(now - due) > ENG_STALL_S * 1e7) {
            t0 += now - due;
            InterlockedIncrement(&eng->stalls);
        }
        bool done = process_block(eng, eng->cur, next);
        blocks++;
        float x = (float)((double)(now_hns() - now) / dur), dt = (float)(dur * 1e-7);
        load     += (x - load) * (dt / (0.5f + dt));
        load_peak = x > load_peak ? x : load_peak * expf(-dt / 2.0f);
        InterlockedExchange(&eng->load_x1000, (LONG)(load * 1000.0f));
        InterlockedExchange(&eng->load_peak_x1000, (LONG)(load_peak * 1000.0f));
        if (x > 1.0f) InterlockedIncrement(&eng->overloads);
        if (next && done) adopt_graph(eng, next);
    }

    if (timer) CloseHandle(timer);
    if (period_set) timeEndPeriod(1);
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

/* ---- start / stop ---------------------------------------------------------------------------- */

static void engine_free(RataAudioEngine* eng)                /* every thread has ended */
{
    free(eng->pending);
    free(eng->ui_last);
    free(eng->lat_state);
    for (int i = 0; i < RATA_MAX_NODES; ++i) free(eng->tap[i]);
    for (Tap* t = eng->tap_old; t; ) { Tap* x = t->next; free(t); t = x; }
    HANDLE h[7] = { eng->th_audio, eng->th_ctl, eng->th_io, eng->ev_audio, eng->ev_ctl, eng->ev_io, eng->ev_ack };
    for (int i = 0; i < 7; ++i) if (h[i]) CloseHandle(h[i]);
    free(eng);
}

/* The device thread is the last to end: it waits for the control thread, and that one for the
   audio thread. Whoever is later, it or the owner, frees the engine. */
static DWORD WINAPI io_thread_entry(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    io_thread_proc(eng);
    if (InterlockedDecrement(&eng->refs) == 0) engine_free(eng);
    return 0;
}

RataAudioEngine* rata_audio_start(RataAppState* st)
{
    if (!st) return NULL;
    RataAudioEngine* eng = (RataAudioEngine*)calloc(1, sizeof(*eng));
    if (!eng) return NULL;
    InitializeSRWLock(&eng->io_lock);
    InitializeSRWLock(&eng->bus_lock);
    eng->st        = st;
    eng->refs      = 1;
    eng->cur_sr    = (LONG)(st->cfg.sample_rate ? clamp_valid_sr(st->cfg.sample_rate) : RATA_DEFAULT_SR);
    eng->cur_step  = (LONG)clamp_u32(st->cfg.buffer_samples, 32u, RATA_MAX_STEP);
    eng->lat_state = (RataProcState*)calloc(1, sizeof(RataProcState));
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        eng->ui_kind[i] = -1;
        reset_state(&eng->dsp[i]);
    }
    eng->ev_audio = CreateEventW(NULL, FALSE, FALSE, NULL);
    eng->ev_ctl   = CreateEventW(NULL, FALSE, FALSE, NULL);
    eng->ev_io    = CreateEventW(NULL, FALSE, FALSE, NULL);
    eng->ev_ack   = CreateEventW(NULL, FALSE, FALSE, NULL);
    (void)now_hns();                                         /* sets its constant before there are threads */
    snap_send(eng);

    /* Each thread needs the handle of the one it outlives */
    if (eng->ev_audio && eng->ev_ctl && eng->ev_io && eng->ev_ack) {
        eng->th_audio = CreateThread(NULL, 0, audio_thread_proc, eng, 0, NULL);
        if (eng->th_audio) eng->th_ctl = CreateThread(NULL, 0, ctl_thread_proc, eng, 0, NULL);
        if (eng->th_ctl) {
            eng->refs  = 2;
            eng->th_io = CreateThread(NULL, 0, io_thread_entry, eng, 0, NULL);
            if (!eng->th_io) eng->refs = 1;
        }
    }
    if (!eng->th_io) {
        rata_audio_stop(eng);
        return NULL;
    }
    g_timer_eng = eng;
    eng->timer  = SetTimer(NULL, 0, 1000, state_timer);
    return eng;
}

void rata_audio_stop(RataAudioEngine* eng)
{
    if (!eng) return;
    if (eng->timer) KillTimer(NULL, eng->timer);
    if (g_timer_eng == eng) g_timer_eng = NULL;
    InterlockedExchange(&eng->stop_req, 1);
    if (eng->ev_audio) SetEvent(eng->ev_audio);
    if (eng->ev_ctl)   SetEvent(eng->ev_ctl);
    if (eng->ev_io)    SetEvent(eng->ev_io);
    if (eng->th_io) {
        WaitForSingleObject(eng->th_io, 4000);               /* a device that does not answer: it ends by itself later */
    } else {
        if (eng->th_ctl)   WaitForSingleObject(eng->th_ctl, INFINITE);
        if (eng->th_audio) WaitForSingleObject(eng->th_audio, INFINITE);
    }
    if (InterlockedDecrement(&eng->refs) == 0) engine_free(eng);
}

/* ---- calls of the rest of the app ------------------------------------------------------------ */

static bool slot_ok(const RataAudioEngine* eng, int i) { return eng && i >= 0 && i < RATA_MAX_NODES; }

uint32_t rata_audio_get_sr(RataAudioEngine* eng)
{
    uint32_t sr = eng ? (uint32_t)lget(&eng->cur_sr) : 0u;
    return sr >= 8000u ? sr : RATA_DEFAULT_SR;
}

void rata_audio_sync(RataAudioEngine* eng)
{
    if (!eng) return;
    if (!snap_send(eng)) {                                   /* called with nothing new: devices came or went */
        InterlockedExchange(&eng->io_poke, 1);
        SetEvent(eng->ev_io);
    }
}

void rata_audio_prepare_node(RataAudioEngine* eng, int node_idx)
{
    if (slot_ok(eng, node_idx)) snap_send(eng);
}

bool rata_audio_node_level(RataAudioEngine* eng, int node_idx, bool to_app, float out_peak[2], uint32_t* out_clips)
{
    bool ok = slot_ok(eng, node_idx) && lget(&eng->lv_on[node_idx]);
    int  s  = to_app ? 1 : 0;
    for (int c = 0; out_peak && c < 2; ++c) out_peak[c] = ok ? bitsf(lget(&eng->lv_peak[node_idx][s][c])) : 0.0f;
    if (out_clips) *out_clips = ok ? (uint32_t)lget(&eng->lv_clip[node_idx][s]) : 0u;
    return ok;
}

void rata_audio_node_stream(RataAudioEngine* eng, int node_idx, RataAudioStreamInfo* out)
{
    memset(out, 0, sizeof(*out));
    if (!slot_ok(eng, node_idx)) return;
    AcquireSRWLockShared(&eng->io_lock);
    const IoSlot* s = &eng->io[node_idx];
    if (s->so)        rata_wa_info(s->so->s, out);
    else if (s->want) out->state = s->why;
    ReleaseSRWLockShared(&eng->io_lock);
}

void rata_audio_bus_info(RataAudioEngine* eng, uint32_t bus_id, RataAudioBusInfo* out)
{
    memset(out, 0, sizeof(*out));
    if (!eng) return;
    AcquireSRWLockShared(&eng->bus_lock);
    for (int b = 0; b < RATA_MAX_BUSES; ++b) {
        BusObj* o = eng->bus_keep[b];
        if (!o || o->id != bus_id) continue;
        out->app_active = rata_shm_app_running(o->p);
        out->app_sr     = (uint32_t)rata_shm_get(&o->p->host_sample_rate);
        out->app_block  = (uint32_t)rata_shm_get(&o->p->host_block);
        out->dropouts   = (uint32_t)rata_shm_get(&o->rd.gaps);
        break;
    }
    ReleaseSRWLockShared(&eng->bus_lock);
}

void rata_audio_engine_info(RataAudioEngine* eng, RataAudioEngineInfo* out)
{
    memset(out, 0, sizeof(*out));
    if (!eng) return;
    out->sample_rate = rata_audio_get_sr(eng);
    out->block       = (uint32_t)lget(&eng->cur_step);
    out->load        = (float)lget(&eng->load_x1000) / 1000.0f;
    out->load_peak   = (float)lget(&eng->load_peak_x1000) / 1000.0f;
    out->overloads   = (uint32_t)lget(&eng->overloads);
    out->stalls      = (uint32_t)lget(&eng->stalls);
}

static void tap_off(RataAudioEngine* eng, int i)
{
    Tap* t = (Tap*)InterlockedExchangePointer((PVOID volatile*)&eng->tap[i], NULL);
    if (!t) return;
    t->off_at    = (uint32_t)lget(&eng->tap_clock);
    t->next      = eng->tap_old;
    eng->tap_old = t;
}

bool rata_audio_tap_ask(RataAudioEngine* eng, int node_idx, bool ref)
{
    if (!slot_ok(eng, node_idx)) return false;
    Tap* t = eng->tap[node_idx];
    if (t && ref && !t->ref) { tap_off(eng, node_idx); t = NULL; }
    if (!t) {
        const size_t ring = RATA_AUDIO_TAP_FRAMES * 2u;
        t = (Tap*)calloc(1, sizeof(Tap) + ring * (ref ? 2u : 1u) * sizeof(float));
        if (!t) return false;
        if (ref) t->ref = t->ring + ring;
        InterlockedExchangePointer((PVOID volatile*)&eng->tap[node_idx], t);
    }
    t->asked_ms = GetTickCount();
    return true;
}

void rata_audio_tap_tidy(RataAudioEngine* eng)
{
    if (!eng) return;
    const uint32_t now = GetTickCount(), clock = (uint32_t)lget(&eng->tap_clock);
    for (int i = 0; i < RATA_MAX_NODES; ++i)
        if (eng->tap[i] && now - eng->tap[i]->asked_ms > 3000u) tap_off(eng, i);
    for (Tap** p = &eng->tap_old; *p; ) {                        /* two blocks later nobody is in it */
        Tap* t = *p;
        if (clock - t->off_at >= 2u * RATA_MAX_STEP) { *p = t->next; free(t); }
        else p = &t->next;
    }
}

uint32_t rata_audio_tap_clock(RataAudioEngine* eng) { return eng ? (uint32_t)lget(&eng->tap_clock) : 0u; }

uint32_t rata_audio_tap_age(RataAudioEngine* eng, int node_idx)
{
    Tap* t = slot_ok(eng, node_idx) ? eng->tap[node_idx] : NULL;
    LONG a = t ? lget(&t->age) : 0;
    return a > 0 ? (uint32_t)a : 0u;
}

bool rata_audio_tap_copy(RataAudioEngine* eng, int node_idx, bool ref, float* dst, uint32_t pos, uint32_t frames)
{
    Tap*         t = slot_ok(eng, node_idx) ? eng->tap[node_idx] : NULL;
    const float* r = !t ? NULL : !ref ? t->ring : lget(&t->has_ref) ? t->ref : NULL;
    if (!r || frames > RATA_AUDIO_TAP_FRAMES) { memset(dst, 0, (size_t)frames * 2u * sizeof(float)); return false; }
    const uint32_t at = pos & (RATA_AUDIO_TAP_FRAMES - 1u);
    const uint32_t a  = frames < RATA_AUDIO_TAP_FRAMES - at ? frames : RATA_AUDIO_TAP_FRAMES - at;
    memcpy(dst, r + at * 2u, (size_t)a * 2u * sizeof(float));
    memcpy(dst + a * 2u, r, (size_t)(frames - a) * 2u * sizeof(float));
    return true;
}

const struct RataLoudMeter* rata_audio_node_loudness(RataAudioEngine* eng, int node_idx)
{
    return slot_ok(eng, node_idx) ? &eng->dsp[node_idx].loud : NULL;
}

void rata_audio_loudness_reset(RataAudioEngine* eng, int node_idx)
{
    if (slot_ok(eng, node_idx)) InterlockedExchange(&eng->dsp[node_idx].loud.reset_req, 1);
}

bool rata_audio_get_node_tuner(RataAudioEngine* eng, int node_idx, int* out_midi, float* out_cents, float* out_hz)
{
    if (!slot_ok(eng, node_idx)) return false;
    RataProcState* d = &eng->dsp[node_idx];
    int m = (int)lget(&d->tuner_midi);
    if (out_midi)  *out_midi  = m;
    if (out_cents) *out_cents = d->tuner_cents;
    if (out_hz)    *out_hz    = d->tuner_hz;
    return (m >= 0);
}

bool rata_audio_get_node_autotune_status(RataAudioEngine* eng, int node_idx, bool* out_playing, int* out_target_midi, bool* out_has_file)
{
    const RataProcState* d = slot_ok(eng, node_idx) ? &eng->dsp[node_idx] : NULL;
    bool pl = d && lget(&d->at_status_playing) != 0;
    int  tm = d ? (int)lget(&d->at_status_midi) : -1;
    if (out_playing)     *out_playing = pl;
    if (out_target_midi) *out_target_midi = tm;
    if (out_has_file)    *out_has_file = d && lget(&d->at_status_has_file) != 0;
    return (tm >= 0 || pl);
}

void rata_audio_set_kbd_note(RataAudioEngine* eng, int node_idx, int midi_note, bool down)
{
    if (!slot_ok(eng, node_idx) || midi_note < 0 || midi_note > 127) return;
    uint32_t w   = (uint32_t)midi_note >> 5;
    LONG     bit = (LONG)(1u << ((uint32_t)midi_note & 31u));
    if (down) InterlockedOr(&eng->kbd_notes[node_idx][w], bit);
    else      InterlockedAnd(&eng->kbd_notes[node_idx][w], ~bit);
}

void rata_audio_clear_kbd_notes(RataAudioEngine* eng)
{
    if (!eng) return;
    for (int i = 0; i < RATA_MAX_NODES; i++) {
        for (int w = 0; w < 4; w++) {
            InterlockedExchange(&eng->kbd_notes[i][w], 0);
        }
    }
}

void rata_audio_get_node_dynamics(RataAudioEngine* eng, int node_idx, float* out_comp_gr_db, float* out_lim_gr_db)
{
    const RataProcState* d = slot_ok(eng, node_idx) ? &eng->dsp[node_idx] : NULL;
    if (out_comp_gr_db) *out_comp_gr_db = d ? d->comp_gr_db : 0.0f;
    if (out_lim_gr_db)  *out_lim_gr_db  = d ? d->lim_gr_db : 0.0f;
}

void rata_audio_get_node_dyn_level(RataAudioEngine* eng, int node_idx, float* out_in_db)
{
    if (out_in_db) *out_in_db = slot_ok(eng, node_idx) ? eng->dsp[node_idx].dyn_in_db : -120.0f;
}
