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

#include "net/rata_share.h"
#include "net/rata_files.h"
#include "net/rata_remote.h"
#include "common/rata_tables.h"
#include "common/rata_trigger.h"
#include "processors/rata_fx_family.h"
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

/* A Bus with more than two channels is one node for every pair of them. The first has the slot of the node, the
   others one after RATA_MAX_NODES: up to ENG_WIDE such nodes, with ENG_PAIRS each. */
#define ENG_PAIRS       (RATA_SHM_CH / 2u)
#define ENG_WIDE        256
#define ENG_SLOTS       (RATA_MAX_NODES + ENG_WIDE * (int)ENG_PAIRS)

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

typedef struct SnapItem {
    int32_t  slot;
    uint32_t uid;                    /* another node (or type of processor) in a slot has another uid */
    int32_t  nd;                     /* its settings: index of snap_nodes */
    int32_t  pair;                   /* Bus: channels 2 * pair and the next one */
} SnapItem;

typedef struct Snap {
    int      refs;                   /* graphs made from it (control thread only) */
    uint32_t bytes;                  /* of everything, to compare two of them from `cfg_sr` on */
    uint32_t cfg_sr;                 /* 0 = Auto */
    uint32_t cfg_buf;
    uint32_t perf;                   /* RataPerf */
    uint32_t cores;                  /* 0 = Auto */
    uint32_t out_sr;                 /* rate of the first Output's device, 0 = unknown */
    int32_t  n_nodes, n_wires;
    int32_t  n_set;                  /* RataNodes: the pairs of a Bus share theirs */
    int32_t  n_wide;                 /* wide buses have slots up to that of the last of these */
    RataBus  buses[RATA_MAX_BUSES];
    uint8_t  focus[ENG_SLOTS];  /* processors the user has in hand (by slot): they work for themselves; encoders that lead somewhere */
    /* n_set RataNode, n_nodes SnapItem and n_wires SnapWire follow */
} Snap;

#define SNAP_HEAD ((sizeof(Snap) + 15u) & ~(size_t)15u)
static RataNode* snap_nodes(const Snap* s) { return (RataNode*)(void*)((char*)(void*)(size_t)s + SNAP_HEAD); }
static SnapItem* snap_items(const Snap* s) { return (SnapItem*)(void*)(snap_nodes(s) + s->n_set); }
static SnapWire* snap_wires(const Snap* s) { return (SnapWire*)(void*)(snap_items(s) + s->n_nodes); }

/* ---- things graphs share --------------------------------------------------------------------- */

typedef struct StreamObj {
    volatile LONG     refs;
    volatile LONG     stale;         /* Windows means another device now: replace it */
    RataWaStream*     s;
    struct StreamObj* next;          /* waiting to be closed */
    DWORD             checked;       /* device thread */
    int               c_n;           /* control thread: nodes of the graph it is building that use it, and how */
    bool              c_live, c_deep;
    /* Several nodes use it: the first of a block reads it (the last one plays the sum), one at a time */
    volatile LONG     lock;
    uint32_t          block;
    int               left;
    float             live[RATA_MAX_STEP * 2u], deep[RATA_MAX_STEP * 2u];
} StreamObj;

typedef struct MidiDev {
    volatile LONG   refs;
    HMIDIIN         h;
    char            name[64];
    uint32_t        id;              /* of rata_trigger */
    bool            pedal[16];       /* callback thread */
    uint32_t        keys[16][4];
    volatile LONG   on[16][4];       /* sounding: pressed, or held by the pedal */
    struct MidiDev* next;
} MidiDev;

typedef struct NodeDsp {             /* heavy instances of one Audio Processor node */
    int           refs;
    uint32_t      uid, sr;
    int           type;
    RataVib*      vib;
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
    RataShm         m;
    RataAsioBusShm* p;               /* m.p */
    volatile LONG   told;            /* p has the settings of the bus */
    RataShmCard*    card;            /* as last saved, UI thread */
    volatile LONG   level;           /* most frames that wait in the rings of a program */
    volatile LONG   host_us;         /* longest half block of one */
    /* Audio thread */
    RataShmReader   rd[RATA_SHM_CLIENTS];
    LONG            token[RATA_SHM_CLIENTS];     /* the run of the program rd belongs to */
    uint32_t        to_quiet[RATA_SHM_CH];       /* samples of silence in a row in a ring to the programs, up to all of it */
    uint8_t         from_zero[ENG_PAIRS], to_any[ENG_PAIRS];
    uint32_t        top;                         /* most channels it has sent */
    float           from[ENG_PAIRS][RATA_MAX_STEP * 2u], to[ENG_PAIRS][RATA_MAX_STEP * 2u];    /* only what is used takes memory */
} BusObj;

/* A wire while it plays: its level and the last samples that went through (for delays) */
typedef struct WireRt {
    int      refs;
    float    gain;
    uint32_t wp, len;
    uint32_t delay, delay_to;        /* different while one fades into the other */
    uint32_t fade;
    uint32_t quiet;                  /* samples of silence in a row, up to len */
    uint32_t fill;                   /* samples of the ring that are what went through; a wire without delay needs none */
    float*   ring;
} WireRt;

typedef struct GNode {
    const RataNode* nd;              /* large and far from the others: what every block asks of it is here */
    uint8_t         kind;
    bool            muted;
    bool            sleeps;          /* a processor that gives nothing once nothing comes in and its tail is over */
    int             slot;
    uint32_t        uid;
    int             w0, wn;          /* its input wires */
    StreamObj*      so;
    int             so_n;            /* nodes of the graph that use it, */
    bool            so_live, so_deep;/* and how */
    bool            idle;            /* nobody hears it: the sound passes as it is */
    bool            own;             /* has a twin, but is about to be changed: gets ready to work for itself */
    int             fold;            /* an equal filter that ends up in the same mix: it takes this one's sound too, -1 = none */
    int             fold1;           /* the first that gives it its sound, -1 = none; then their fold1 ... */
    float           fold_g[2];       /* and at this level, when the two have different faders behind them */
    float           lv[2];           /* about what it does to the level of each side, for the meters of those that fold */
    int             via;             /* the filter or fader that all of its sound goes on to and no other, -1 = none; then its via ... */
    bool            changed;         /* its settings are not those of the graph before */
    int             twin;            /* a processor that gives the same: worked out once there, -1 = none */
    NodeDsp*        dsp;
    SeqObj*         seq;
    MidiDev*        md;
    int             bus;             /* bus slot, -1 = none */
    int             pair;            /* and the channels of it */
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
    uint32_t rev;                    /* never 0, another for every graph */
    bool     serial;                 /* who waits for whom is not known: one thread, in order */
    int      idx[ENG_SLOTS];         /* slot -> node, -1 */
    int32_t  rec_age;                /* samples from when a sound happened to the Audio Encoders */
    int      n_src;
    int*     src;                    /* nodes the sound starts from: captures and buses */
    int*     src_no;                 /* node -> its place in src, -1 */
    int32_t* path;                   /* [node * n_src + source]: samples from a source to the node's output, -1 = not reached */
    int32_t* at;                     /* align_inputs: one per source */
    /* Who waits for whom, to run it on several cores */
    int      n_unit;                 /* units: one node, or several processors of a type worked out at once. In an order they can run in */
    int     *unit0, *unit;           /* nodes of unit u: unit[unit0[u] .. unit0[u + 1]) */
    int*     n_in;                   /* wires a unit waits for */
    int     *next0, *next;           /* units that wait for unit u: next[next0[u] .. next0[u + 1]), one per wire */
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

/* Several cores for one block. The nodes whose inputs are ready wait in a queue; whoever is free
   takes one, and when it is done goes on with the next of the same chain. The helpers sleep
   between the blocks, and only as many come as the load asks for. */
#define CREW_MAX 32                          /* the audio thread and its helpers */

typedef struct Helper {
    struct RataAudioEngine* eng;
    int           no;
    HANDLE        th, go;
    float         dry_tmp[RATA_MAX_STEP * 2u];
    float         sc_buf[RATA_FX_LANES][RATA_MAX_STEP * 2u];
    uint16_t      some[ENG_SLOTS];
} Helper;

/* What a processor does: works for itself, takes what its twin gives, works again but is not heard
   yet (its twin is), rests because nobody hears it */
enum { RUN_OWN, RUN_FOLLOW, RUN_WARM, RUN_IDLE };

typedef struct Crew {
    Helper*       h[CREW_MAX];               /* 0: the audio thread itself */
    int           n;                         /* there are */
    int           use;                       /* this block */
    int           cpus;
    float         work;                      /* cores the last blocks needed */
    uint32_t      since;                     /* blocks since one thread tried alone */
    volatile LONG stop;
    /* The block */
    const struct Graph *g, *next;
    float         max_move, fall;
    uint32_t      fade_len;
    int64_t       now;
    volatile LONG64 head;                    /* block number << 32 | next of the queue */
    volatile LONG tail, left_n;              /* left_n: units not done yet */
    volatile LONG64 busy;                    /* 100 ns of work */
    volatile LONG queue[ENG_SLOTS];     /* unit + 1 */
    volatile LONG left[ENG_SLOTS];      /* inputs a unit still waits for */
    uint8_t       off[ENG_SLOTS];       /* units that sleep through this block */
    uint16_t      first[ENG_SLOTS];
} Crew;

#define VIEW_SPARES 1024
typedef struct ViewSpare { int slot, net, from; uint32_t id; } ViewSpare;     /* slot 0: free */

struct RataAudioEngine {
    volatile LONG share;                     /* RATA_PERF_SHARE, for the device thread */
    uint32_t      graph_rev;                 /* control thread */
    bool          share_new;                 /* control thread: it changed, every stream is opened again */
    volatile LONG refs, stop_req;
    HANDLE        th_audio, th_ctl, th_io;
    HANDLE        ev_audio, ev_ctl, ev_io, ev_ack;

    /* Owner of the state (UI thread) */
    RataAppState* st;
    UINT_PTR      timer;
    Snap*         ui_last;
    uint32_t      ui_uid[RATA_MAX_NODES], ui_next_uid;
    uint8_t       ui_focus[RATA_MAX_NODES];
    int           ui_open;                                            /* in the inspector, -1 */
    int           view_top;                                           /* shared: the slots right below are for what is not of the map */
    ViewSpare     view_spare[VIEW_SPARES];
    int           ui_kind[RATA_MAX_NODES], ui_type[RATA_MAX_NODES];   /* kind -1: slot empty */
    bool          voice_off[RATA_MAX_NODES];                          /* Group Voice of others not wanted here */
    uint16_t      ui_wide[RATA_MAX_NODES];                            /* Bus with several pairs: which of the ENG_WIDE, from 1 */
    bool          ui_wide_used[ENG_WIDE];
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
    int           a_wide;            /* n_wide of cur */
    RataProcState dsp[RATA_MAX_NODES];
    uint32_t      a_uid[ENG_SLOTS];
    NodeDsp*      a_dsp[RATA_MAX_NODES];
    StreamObj*    a_so[RATA_MAX_NODES];
    float         gain[ENG_SLOTS], g0[ENG_SLOTS], g1[ENG_SLOTS];
    float         env[ENG_SLOTS][2][2];
    float        *node_mem, *deep_mem;                                /* a block per slot, one after the other: buf_of. deep: captures, for what is only recorded */
    uint32_t      block_no;                                           /* from 1 */
    uint8_t       zero[ENG_SLOTS];                               /* bit 0: the block of the slot is silence, bit 1: the deep one */
    uint32_t      quiet[ENG_SLOTS];                              /* samples a processor has given nothing for */
    uint16_t      from[ENG_SLOTS];                               /* whose buffer has the block of a node: its own or its twin's */
    bool          clip[ENG_SLOTS];                               /* this block */
    uint8_t       mode[ENG_SLOTS];                               /* RUN_* */
    uint32_t      still[ENG_SLOTS];                              /* samples since its settings changed */
    bool          fold_zero[ENG_SLOTS];
    uint32_t      folded[ENG_SLOTS];                             /* the block in which its sound went to another */
    uint8_t       dorm[ENG_SLOTS];                               /* nothing in it, nothing on its meter: until something comes it needs no look */
    uint32_t      metered[ENG_SLOTS];                            /* the block whose level was found before the sound was mixed with others' */
    uint32_t      ran[ENG_SLOTS];                                /* blocks since it started */
    uint32_t      warm[ENG_SLOTS];                               /* samples: RUN_WARM, how long; RUN_OWN, how long it gave what its twin did */
    float         dry_tmp[RATA_MAX_STEP * 2u];
    Crew          crew;

    /* Audio thread -> anybody */
    volatile LONG cur_sr, cur_step;
    volatile LONG lv_on[ENG_SLOTS];
    volatile LONG lv_peak[ENG_SLOTS][2][2];                      /* [node][to app][L R], float bits */
    volatile LONG lv_clip[ENG_SLOTS][2];
    volatile LONG load_x1000, load_peak_x1000, overloads, stalls;

    volatile LONG kbd_notes[RATA_MAX_NODES][4];
    float         match_side[RATA_MAX_NODES];       /* 0 the inputs, 1 the ring: what a Match lets through */
    /* Analyzer taps: what reaches the nodes that are looked at. All of them are written by the audio
       thread at the position of one clock, so the same position is the same moment in every ring */
    struct Tap* volatile tap[ENG_SLOTS];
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
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || nd->kind != RATA_NODE_OUTPUT || !rata_share_mine(nd->owner)) continue;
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

/* The slot of a pair of a Bus */
static int pair_slot(const RataAudioEngine* eng, int node, int pair)
{
    return pair == 0 ? node : RATA_MAX_NODES + ((int)eng->ui_wide[node] - 1) * (int)ENG_PAIRS + pair;
}

static int bus_pairs(RataAudioEngine* eng, int node)
{
    const RataAppState* st = eng->st;
    const RataNode*     nd = &st->nodes[node];
    int ch = 0;
    for (int b = 0; nd->used && nd->kind == RATA_NODE_BUS && b < rata_top.buses && ch == 0; ++b) {
        const RataBus* bs = &st->buses[b];
        if (bs->used && bs->id == nd->bus_id) ch = bs->ch_to > bs->ch_from ? bs->ch_to : bs->ch_from;
    }
    int pairs = (int)clamp_u32(((uint32_t)ch + 1u) / 2u, 1u, ENG_PAIRS);
    uint16_t* w = &eng->ui_wide[node];
    if (pairs == 1) {
        if (*w) { eng->ui_wide_used[*w - 1] = false; *w = 0u; }
        return 1;
    }
    for (int k = 0; k < ENG_WIDE && !*w; ++k) if (!eng->ui_wide_used[k]) { eng->ui_wide_used[k] = true; *w = (uint16_t)(k + 1); }
    return *w ? pairs : 1;
}

/* Of another computer of a shared workspace */
static bool elsewhere(const RataAppState* st, const RataNode* nd)
{
    const RataBus* b = nd->kind == RATA_NODE_BUS ? rata_graph_bus(st, nd->bus_id) : NULL;
    return b ? !rata_share_mine(b->owner) : rata_node_owned(nd->kind) && !rata_share_mine(nd->owner);
}

/* ---- a shared workspace ----
   Every computer runs the same map, but plays and records only with what is its own. What comes from another
   one arrives over the network and what others need of this one goes to them, so here the map is a little
   different: their sources are Inputs, what they ask for has an Output behind it, and what leads to nothing of
   this computer is left out. The Voice node of this computer sends what is wired to it; behind it are the
   others' ones. */
enum { NET_NONE, NET_FROM, NET_TO, NET_OFF };

typedef struct ViewWire { int src, dst, sp, dp; bool muted; } ViewWire;
typedef struct View {
    int       n_wires;
    int8_t    kind[RATA_MAX_NODES];          /* -1: not here */
    uint8_t   net[RATA_MAX_NODES], from[RATA_MAX_NODES];
    uint32_t  id[RATA_MAX_NODES];
    uint8_t   need[RATA_MAX_NODES];
    ViewWire* wires;
    int       cap;
} View;

static void view_wire(View* v, int src, int sp, int dst, int dp, bool muted)
{
    if (v->n_wires == v->cap) {
        const int cap = v->cap ? v->cap * 2 : 1024;
        ViewWire* w = (ViewWire*)realloc(v->wires, (size_t)cap * sizeof(*w));
        if (!w) return;
        v->wires = w;
        v->cap   = cap;
    }
    v->wires[v->n_wires++] = (ViewWire){ src, dst, sp, dp, muted };
}

/* A slot the map does not use, the same one every time for the same thing: what plays goes on */
static int view_slot(RataAudioEngine* eng, View* v, RataNodeKind kind, int net, int from, uint32_t id)
{
    const RataAppState* st = eng->st;
    ViewSpare *a = NULL, *e = eng->view_spare + VIEW_SPARES;
    for (ViewSpare* s = eng->view_spare; s < e; ++s) if (s->slot && s->net == net && s->from == from && s->id == id) a = s;
    if (a && (st->nodes[a->slot].used || v->kind[a->slot] >= 0)) a->slot = 0;
    for (ViewSpare* s = eng->view_spare; s < e && !a; ++s) if (!s->slot) a = s;
    for (ViewSpare* s = eng->view_spare; s < e && !a; ++s) if (v->kind[s->slot] < 0) { a = s; s->slot = 0; }       /* not used lately */
    for (int i = eng->view_top - 1; a && i > 0 && !a->slot; --i) {
        bool taken = st->nodes[i].used || v->kind[i] >= 0;
        for (ViewSpare* s = eng->view_spare; s < e && !taken; ++s) taken = s->slot == i;
        if (!taken) a->slot = i;
    }
    if (!a || !a->slot) return -1;
    a->net = net; a->from = from; a->id = id;
    rata_table_raise(RATA_T_NODES, a->slot);
    v->kind[a->slot] = (int8_t)kind; v->net[a->slot] = (uint8_t)net; v->from[a->slot] = (uint8_t)from; v->id[a->slot] = id;
    return a->slot;
}

static const View* view_take(RataAudioEngine* eng)
{
    static View v;
    static int  pair_at[RATA_MAX_NODES];                     /* a Bus of others: the slots of its other pairs */
    const RataAppState* st = eng->st;
    const RataShare*    sh = rata_share_now();
    if (!sh) return NULL;
    const int top0 = rata_top.nodes < RATA_MAX_NODES - 1024 ? rata_top.nodes + 1024 : RATA_MAX_NODES;
    if (!eng->view_top) eng->view_top = top0;
    v.n_wires = 0;
    memset(v.kind, -1, sizeof(v.kind));
    memset(v.net, 0, sizeof(v.net));
    memset(v.need, 0, sizeof(v.need));
    int voice = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        pair_at[i] = -1;
        if (!nd->used || (!node_carries_audio(nd->kind) && nd->kind != RATA_NODE_VOICE)) continue;
        const RataBus* b   = nd->kind == RATA_NODE_BUS ? rata_graph_bus(st, nd->bus_id) : NULL;
        const bool     off = elsewhere(st, nd);
        v.kind[i] = (int8_t)nd->kind;
        v.id[i]   = RATA_REMOTE_ID(i, 0, false);
        if (nd->kind == RATA_NODE_VOICE && !off) { voice = i; v.kind[i] = RATA_NODE_OUTPUT; v.net[i] = NET_TO; continue; }
        if (!off) continue;
        if (nd->kind == RATA_NODE_OUTPUT) { v.net[i] = NET_OFF; if (eng->ui_open != i) v.kind[i] = -1; continue; }
        const int who = rata_share_owner(sh, b ? b->owner : nd->owner);
        v.kind[i] = who < 0 ? -1 : RATA_NODE_INPUT;
        v.net[i]  = NET_FROM;
        v.from[i] = (uint8_t)(who < 0 ? 0 : who);
    }
    /* Wires. Into a source of others there is nothing to bring: that is for its own computer */
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES || wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
        const int s = wr->src_node, d = wr->dst_node;
        const RataNodeKind dk = st->nodes[d].kind;
        if (st->nodes[s].kind == RATA_NODE_AUDIO_ENC && (dk == RATA_NODE_EXPORT || dk == RATA_NODE_STREAM) && rata_share_mine(st->nodes[d].owner)) v.need[s] = 1u;
        if (v.kind[d] < 0 || v.net[d] == NET_FROM) continue;
        if (s == voice) {
            for (int i = 0; i < rata_top.nodes; ++i) if (i != voice && st->nodes[i].used && st->nodes[i].kind == RATA_NODE_VOICE && v.kind[i] >= 0) view_wire(&v, i, wr->src_pin, d, wr->dst_pin, wr->muted || eng->voice_off[i]);
            continue;
        }
        if (v.kind[s] < 0) continue;
        int src = s, sp = wr->src_pin;
        if (v.net[s] == NET_FROM && sp > 1) {                /* other channels of a Bus of others: an Input each pair */
            int q = pair_at[s];
            while (q >= 0 && RATA_REMOTE_PAIR(v.id[q]) != sp / 2) q = pair_at[q];
            if (q < 0) {
                q = view_slot(eng, &v, RATA_NODE_INPUT, NET_FROM, v.from[s], RATA_REMOTE_ID(s, sp / 2, false));
                if (q < 0) continue;
                pair_at[q] = pair_at[s];
                pair_at[s] = q;
            }
            src = q;
            sp &= 1;
        }
        view_wire(&v, src, sp, d, wr->dst_pin, wr->muted);
    }
    /* What others ask for */
    static uint32_t ids[1024];
    const int n = rata_remote_asked(ids, 1024);
    for (int k = 0; k < n; ++k) {
        const int i = RATA_REMOTE_NODE(ids[k]), q = RATA_REMOTE_PAIR(ids[k]);
        if (RATA_REMOTE_VIDEO(ids[k]) || i >= rata_top.nodes || i == voice || v.kind[i] < 0 || v.net[i]) continue;
        if (!rata_node_is_audio_source(st->nodes[i].kind) && st->nodes[i].kind != RATA_NODE_BUS) continue;
        const int o = view_slot(eng, &v, RATA_NODE_OUTPUT, NET_TO, 0, ids[k]);
        if (o < 0) break;
        for (int c = 0; c < 2; ++c) view_wire(&v, i, 2 * q + c, o, c, false);
    }
    /* Only what leads to something of this computer, or is being looked at */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (v.kind[i] < 0) continue;
        if (v.kind[i] == RATA_NODE_OUTPUT || v.kind[i] == RATA_NODE_BUS || i == eng->ui_open || eng->ui_focus[i] || eng->tap[i] || (!v.net[i] && rata_node_is_audio_source((RataNodeKind)v.kind[i]))) v.need[i] = 1u;
    }
    for (bool more = true; more; ) {
        more = false;
        for (int w = v.n_wires - 1; w >= 0; --w) if (v.need[v.wires[w].dst] && !v.need[v.wires[w].src]) { v.need[v.wires[w].src] = 1u; more = true; }
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (!v.need[i]) v.kind[i] = -1;
    return &v;
}

static Snap* snap_take(RataAudioEngine* eng)
{
    const RataAppState* st = eng->st;
    static int map[RATA_MAX_NODES];
    static uint8_t pairs[RATA_MAX_NODES];
    int nn = 0, nw = 0, ns = 0;
    const View* v = view_take(eng);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        bool on   = v ? v->kind[i] >= 0 : nd->used && node_carries_audio(nd->kind) && !elsewhere(st, nd);
        int  kind = !on ? -1 : v ? v->kind[i] : (int)nd->kind;
        int  type = (on && kind == RATA_NODE_AUDIO_PROC) ? nd->proc_type : 0;
        if (on && (kind != eng->ui_kind[i] || type != eng->ui_type[i])) eng->ui_uid[i] = ++eng->ui_next_uid;
        eng->ui_kind[i] = kind;
        eng->ui_type[i] = type;
        map[i]   = on ? nn : -1;
        pairs[i] = (uint8_t)(!v || kind == RATA_NODE_BUS ? bus_pairs(eng, i) : 1);
        if (on) { nn += pairs[i]; ns++; }
    }
    if (v) nw = v->n_wires;
    else for (int w = 0; w < rata_top.wires; ++w) if (st->wires[w].used) nw++;
    size_t bytes = SNAP_HEAD + (size_t)ns * sizeof(RataNode) + (size_t)nn * sizeof(SnapItem) + (size_t)nw * sizeof(SnapWire);
    Snap* s = (Snap*)calloc(1, bytes);
    if (!s) return NULL;
    s->cfg_sr  = st->cfg.sample_rate;
    s->cfg_buf = st->cfg.buffer_samples;
    s->perf    = st->cfg.perf;
    s->cores   = st->cfg.perf_cores;
    if (s->perf & (RATA_PERF_MERGE | RATA_PERF_UNHEARD)) memcpy(s->focus, eng->ui_focus, sizeof(eng->ui_focus));
    s->out_sr  = first_output_rate(st);
    s->n_nodes = nn;
    s->n_set   = ns;
    memcpy(s->buses, st->buses, sizeof(s->buses));
    for (int b = 0; b < rata_top.buses; ++b) if (s->buses[b].used && !rata_share_mine(s->buses[b].owner)) memset(&s->buses[b], 0, sizeof(s->buses[b]));
    for (int k = 0; k < ENG_WIDE; ++k) if (eng->ui_wide_used[k]) s->n_wide = k + 1;
    ns = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        int k = map[i];
        if (k < 0) continue;
        for (int q = 0; q < pairs[i]; ++q) snap_items(s)[k + q] = (SnapItem){ pair_slot(eng, i, q), eng->ui_uid[i], ns, q };
        RataNode* nd = &snap_nodes(s)[ns++];
        if (v && v->net[i]) {                                   /* not a device of this computer */
            nd->used  = true;
            nd->kind  = (RataNodeKind)v->kind[i];
            nd->muted = st->nodes[i].used && st->nodes[i].muted;
            if (v->net[i] == NET_FROM)    swprintf(nd->dev_id, 32, RATA_WA_FROM L"%x:%x", (unsigned)v->from[i], (unsigned)v->id[i]);
            else if (v->net[i] == NET_TO) swprintf(nd->dev_id, 32, RATA_WA_TO L"%x", (unsigned)v->id[i]);
            else                          wcscpy(nd->dev_id, L"NET");
            continue;
        }
        /* Only what is heard: moving or renaming a node is not a change, and processors can be compared */
        const size_t a = offsetof(RataNode, scr_res), b = offsetof(RataNode, var_ref);
        memcpy(nd, &st->nodes[i], a);
        memcpy((char*)nd + b, (const char*)&st->nodes[i] + b, sizeof(*nd) - b);
        nd->x = nd->y = nd->w = nd->h = 0.0f;
        memset(nd->name, 0, sizeof(nd->name));
        nd->advised = false;
    }
    SnapWire* out = snap_wires(s);
    for (int w = 0; v && w < v->n_wires; ++w) {
        const ViewWire* wr = &v->wires[w];
        const int sq = pairs[wr->src] > 1 ? wr->sp / 2 : 0, dq = pairs[wr->dst] > 1 ? wr->dp / 2 : 0, dp = wr->dp - 2 * dq;
        if (map[wr->src] < 0 || map[wr->dst] < 0) continue;
        if (v->kind[wr->src] == RATA_NODE_AUDIO_ENC) s->focus[wr->src] = 1u;
        if (sq >= pairs[wr->src] || dq >= pairs[wr->dst] || (dp > 1 && (v->net[wr->dst] || !rata_node_has_sidechain(&st->nodes[wr->dst])))) continue;
        out[s->n_wires++] = (SnapWire){ map[wr->src] + sq, map[wr->dst] + dq, wr->sp - 2 * sq == 1 ? 1u : 0u, dp > 1 ? WIRE_SC_BOTH : dp == 1 ? WIRE_R : WIRE_L, wr->muted ? 1u : 0u, 0u };
    }
    for (int i = 0; v && i < rata_top.nodes; ++i) if (v->kind[i] == RATA_NODE_AUDIO_ENC) s->focus[i] = 1u;       /* only the ones that lead somewhere are here */
    for (int w = 0; !v && w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES || wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
        if (st->nodes[wr->src_node].kind == RATA_NODE_AUDIO_ENC) s->focus[wr->src_node] = 1u;
        int a = map[wr->src_node], b = map[wr->dst_node];
        if (a < 0 || b < 0) continue;
        const RataNode* dn = &st->nodes[wr->dst_node];
        const int sq = pairs[wr->src_node] > 1 ? wr->src_pin / 2 : 0, dq = pairs[wr->dst_node] > 1 ? wr->dst_pin / 2 : 0;
        const int dp = wr->dst_pin - 2 * dq;
        if (sq >= pairs[wr->src_node] || dq >= pairs[wr->dst_node] || (dp > 1 && !rata_node_has_sidechain(dn))) continue;
        SnapWire* o = &out[s->n_wires++];
        o->src    = a + sq;
        o->dst    = b + dq;
        o->src_ch = wr->src_pin - 2 * sq == 1 ? 1u : 0u;
        o->dst_in = dp > 1 ? WIRE_SC_BOTH : dp == 1 ? WIRE_R : WIRE_L;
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
    s->bytes = (uint32_t)(SNAP_HEAD + (size_t)ns * sizeof(RataNode) + (size_t)nn * sizeof(SnapItem) + (size_t)s->n_wires * sizeof(SnapWire));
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

/* The channels of a bus as its programs see them: what is wired to each */
static void bus_names(RataAudioEngine* eng)
{
    const RataAppState* st = eng->st;
    for (int b = 0; b < rata_top.buses; ++b) {
        if (!st->buses[b].used || !st->buses[b].names) continue;
        static wchar_t w[2][RATA_SHM_CH][48];
        static int     more[2][RATA_SHM_CH];
        static char    ch[2][RATA_SHM_CH][32];
        memset(w, 0, sizeof(w));
        memset(more, 0, sizeof(more));
        memset(ch, 0, sizeof(ch));
        for (int i = 0; i < rata_top.wires; ++i) {
            const RataWire* wr = &st->wires[i];
            for (int side = 0; wr->used && side < 2; ++side) {
                const RataNode *me = &st->nodes[side ? wr->src_node : wr->dst_node], *other = &st->nodes[side ? wr->dst_node : wr->src_node];
                const int pin = side ? wr->src_pin : wr->dst_pin, op = side ? wr->dst_pin : wr->src_pin;
                if (me->kind != RATA_NODE_BUS || me->bus_id != st->buses[b].id || pin < 0 || pin >= (int)RATA_SHM_CH) continue;
                if (w[side][pin][0]) { more[side][pin]++; continue; }
                MultiByteToWideChar(CP_UTF8, 0, other->name, -1, w[side][pin], 24);
                w[side][pin][23] = L'\0';
                if (op < 2 && other->kind != RATA_NODE_BUS) wcscat(w[side][pin], op ? L" R" : L" L");
            }
        }
        for (int k = 0; k < 2 * (int)RATA_SHM_CH; ++k) {
            const int side = k / (int)RATA_SHM_CH, c = k % (int)RATA_SHM_CH, m = more[side][c];
            wchar_t*  s    = w[side][c];
            if (m > 0) swprintf(s + wcslen(s), 8, L" +%d", m > 99 ? 99 : m);
            if (s[0] && WideCharToMultiByte(CP_ACP, 0, s, -1, ch[side][c], 32, NULL, NULL) <= 0) ch[side][c][31] = '\0';
        }
        AcquireSRWLockShared(&eng->bus_lock);
        BusObj* o = eng->bus_keep[b];
        if (o && o->id == st->buses[b].id && memcmp(o->p->ch_name, ch, sizeof(ch)) != 0) memcpy(o->p->ch_name, ch, sizeof(ch));
        ReleaseSRWLockShared(&eng->bus_lock);
    }
}

/* Keeps what the programs see of each registered bus, for when RATA is closed */
static void bus_cards(RataAudioEngine* eng)
{
    static RataShmCard now;
    for (int b = 0; b < rata_top.buses; ++b) {
        const RataBus* bus = &eng->st->buses[b];
        if (!bus->used || !bus->registered) continue;
        bool save = false;
        AcquireSRWLockShared(&eng->bus_lock);
        BusObj* o = eng->bus_keep[b];
        if (o && o->id == bus->id && o->told) {
            rata_shm_card_of(o->p, &now);
            if (!o->card) o->card = (RataShmCard*)calloc(1, sizeof(now));
            save = o->card && memcmp(o->card, &now, sizeof(now)) != 0;
            if (save) *o->card = now;
        }
        ReleaseSRWLockShared(&eng->bus_lock);
        if (save) rata_shm_card_save(bus->id, &now);
    }
}

static RataAudioEngine* g_timer_eng;

static void CALLBACK state_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD t)
{
    (void)hwnd; (void)msg; (void)t;
    if (!g_timer_eng || g_timer_eng->timer != id) return;
    snap_send(g_timer_eng);
    bus_names(g_timer_eng);
    bus_cards(g_timer_eng);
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
    if (d->vib)     rata_vib_destroy(d->vib);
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
    rata_shm_close(&b->m);
    free(b->card);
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
    for (int b = 0; b < rata_top.buses; ++b) bus_put(g->bus[b]);
    snap_put(g->snap);
    free(g->nodes);
    free(g->order);
    free(g->wires);
    free(g->path);
    free(g->at);
    free(g->src);
    free(g->src_no);
    free(g->n_in);
    free(g->next0);
    free(g->unit0);
    free(g->unit);
    free(g->next);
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
    case RATA_APROC_VIBRATO:  d->vib = rata_vib_create(sr); break;
    case RATA_APROC_TUNER:    d->tuner = (float*)calloc(RATA_PROC_TUNER_RING, sizeof(float)); break;
    default:
        if (rata_fx_is_fx(nd->proc_type)) d->fx = rata_fx_dsp_create(nd->proc_type, sr, &nd->fx);
        break;
    }
    return d;
}

static uint32_t node_latency(RataAudioEngine* eng, const NodeDsp* d, const RataNode* nd, uint32_t sr)
{
    if (!d || (!d->fx && !d->vib) || !eng->lat_state || nd->muted) return 0u;
    eng->lat_state->fx  = d->fx;
    eng->lat_state->vib = d->vib;
    uint32_t l = rata_proc_latency(eng->lat_state, nd, sr);
    return l < WIRE_RING_MAX / 2u ? l : WIRE_RING_MAX / 2u;
}

/* The same source reaching a node by several paths (dry beside processed, sidechain, the other
   channel) has to arrive at one time: the early ones wait. Wires without a source in common are
   left alone, so a live input is never delayed because of somebody else's lookahead.
   off[w] (from 0) is how long input w of node i waits. */
static void align_inputs(Graph* g, const GNode* n, int* off, int* comp)
{
    const int S = g->n_src;
    for (int w = 0; w < n->wn; ++w) {
        comp[w] = -1;
        off[w]  = 0;
    }
    for (int c = 0; c < n->wn; ++c) {
        const GWire* gw = &g->wires[n->w0 + c];
        if (comp[c] >= 0 || !gw->on || g->nodes[gw->src].nd->muted) continue;
        comp[c] = c;
        int lo = 0;
        /* at[s]: when the sound of source s gets there by the inputs found so far, -1 = by none */
        int32_t*       at = g->at;
        const int32_t* pc = g->path + (size_t)gw->src * (size_t)S;
        memcpy(at, pc, (size_t)S * sizeof(int32_t));
        bool more = c + 1 < n->wn;
        while (more) {
            more = false;
            for (int u = c + 1; u < n->wn; ++u) {
                const GWire* uw = &g->wires[n->w0 + u];
                if (comp[u] >= 0 || !uw->on || g->nodes[uw->src].nd->muted) continue;
                const int32_t* pu = g->path + (size_t)uw->src * (size_t)S;
                int s = 0;
                while (s < S && (pu[s] < 0 || at[s] == INT32_MIN || at[s] == -1)) ++s;
                if (s == S) continue;
                comp[u] = c;
                off[u]  = at[s] - pu[s];
                if (off[u] < lo) lo = off[u];
                for (s = 0; s < S; ++s) {
                    if (pu[s] < 0 || at[s] != -1) continue;
                    at[s] = off[u] + pu[s];
                    if (at[s] == -1) at[s] = -2;                /* a sample more or less than "by none" */
                    more = true;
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
    return (double)rata_shm_get(&o->level) / (double)g->sr + 1e-6 * (double)rata_shm_get(&o->host_us);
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
    for (int i = 0; i < g->n; ++i) g->nodes[i].use_deep = false;
    for (int w = 0; w < g->nw; ++w) if (g->wires[w].deep) g->nodes[g->wires[w].src].use_deep = true;
    for (int i = 0; i < g->n; ++i) {
        GNode* n = &g->nodes[i];
        if (!n->use_deep) n->use_live = true;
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
    g->src    = (int*)malloc((size_t)(N + 1) * sizeof(int));
    g->src_no = (int*)malloc((size_t)(N + 1) * sizeof(int));
    if (!off || !g->src || !g->src_no) { free(off); return; }
    for (int i = 0; i < N; ++i) {
        const RataNode* nd = g->nodes[i].nd;
        g->src_no[i] = -1;
        if (g->nodes[i].pair > 0) { g->src_no[i] = g->src_no[i - g->nodes[i].pair]; continue; }     /* the channels of a Bus come at once */
        if (nd->kind == RATA_NODE_BUS || rata_node_is_audio_source(nd->kind)) { g->src_no[i] = g->n_src; g->src[g->n_src++] = i; }
    }
    const int    S     = g->n_src;
    const size_t cells = (size_t)N * (size_t)S;
    g->at   = (int32_t*)malloc((size_t)(S + 1) * sizeof(int32_t));
    g->path = (int32_t*)malloc((cells + 1u) * sizeof(int32_t));
    if (!g->at || !g->path) { free(off); free(g->path); g->path = NULL; return; }
    memset(g->path, 0xFF, cells * sizeof(int32_t));
    g->rec_age = (int32_t)(RATA_AUDIO_REC_MS * g->sr / 1000u);
    for (int pass = 0; pass < 2; ++pass) {                  /* the inputs of a Bus come last, and the encoders: all wait for the oldest sound */
        for (int k = 0; k < N; ++k) {
            int      i  = g->order[k];
            GNode*   n  = &g->nodes[i];
            int32_t* pi = g->path + (size_t)i * (size_t)S;
            bool     is_bus = n->nd->kind == RATA_NODE_BUS, is_enc = n->nd->kind == RATA_NODE_AUDIO_ENC;
            if (pass == 0) {
                n->lat = node_latency(eng, n->dsp, n->nd, g->sr);
                if (g->src_no[i] >= 0) { pi[g->src_no[i]] = 0; continue; }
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
                const int32_t* ps = g->path + (size_t)gw->src * (size_t)S;
                int32_t age = wire_age(g, gw) + (int32_t)gw->delay;
                if (age > n->age) n->age = age;
                for (int s = 0; s < S; ++s) {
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

/* Nodes of one device: they read one stream, or play into it together */
static void find_shared(Graph* g)
{
    for (int i = 0; i < g->n; ++i) if (g->nodes[i].so) { StreamObj* o = g->nodes[i].so; o->c_n = 0; o->c_live = o->c_deep = false; }
    for (int i = 0; i < g->n; ++i) {
        GNode* n = &g->nodes[i];
        if (!n->so) continue;
        n->so->c_n++;
        n->so->c_live = n->so->c_live || n->use_live;
        n->so->c_deep = n->so->c_deep || n->use_deep;
    }
    for (int i = 0; i < g->n; ++i) {
        GNode* n = &g->nodes[i];
        if (!n->so) continue;
        n->so_n    = n->so->c_n;
        n->so_live = n->so->c_live;
        n->so_deep = n->so->c_deep;
    }
}

/* ---- processors that do the same ---- */

static uint64_t mix64(uint64_t h, uint64_t v)
{
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

static bool same_wires(const Graph* g, const GNode* a, const GNode* b, const int* cls)
{
    if (a->wn != b->wn) return false;
    for (int w = 0; w < a->wn; ++w) {
        const GWire* x = &g->wires[a->w0 + w];
        bool found = false;
        for (int k = 0; k < b->wn && !found; ++k) {
            const GWire* y = &g->wires[b->w0 + k];
            found = cls[x->src] == cls[y->src] && x->src_ch == y->src_ch && x->dst_in == y->dst_in && x->on == y->on && x->deep == y->deep && x->delay == y->delay;
        }
        if (!found) return false;
    }
    return true;
}

/* about: a hundredth of a slider apart is the same */
static bool same_settings(const RataNode* a, const RataNode* b, bool about)
{
    if (!about || !rata_fx_is_fx(a->proc_type)) return memcmp(a, b, sizeof(RataNode)) == 0;
    const size_t f = offsetof(RataNode, fx), e = f + sizeof(RataFxSettings);
    if (memcmp(a, b, f) != 0 || memcmp((const char*)a + e, (const char*)b + e, sizeof(RataNode) - e) != 0) return false;
    if (a->fx.on != b->fx.on || memcmp(a->fx.curve, b->fx.curve, sizeof(a->fx.curve)) != 0) return false;
    const RataFxDef* d = rata_fx_def(a->proc_type);
    for (int p = 0; p < d->n_params; ++p) {
        const RataFxParamDesc* q = &d->params[p];
        const float x = a->fx.val[p], y = b->fx.val[p];
        if (x == y) continue;
        if (q->n_choices > 0 || q->kind != RATA_FXP_NUM) return false;
        if (q->log && x > 0.0f && y > 0.0f ? fabsf(x - y) > 0.01f * (x > y ? x : y) : fabsf(x - y) > 0.01f * (q->hi - q->lo) || fabsf(x - y) > 0.25f) return false;
    }
    return true;
}

/* Processors with the same settings, fed the same from the same nodes (or from nodes that give the
   same), give the same: one of them works and the others take what it gives. The one that worked
   before goes on being it. True when there are any.
   What the user has in hand is about to change, and then it needs a tail and a detector of its own:
   it gets them ready from the moment it is selected (own), and so does whoever takes from it. */
static bool find_twins(Graph* g, const Graph* prev)
{
    if (!(g->snap->perf & RATA_PERF_MERGE) || g->n < 2) return false;
    int size = 64;
    while (size < g->n * 2) size *= 2;
    int*      tab  = (int*)malloc((size_t)size * sizeof(int));       /* hash -> one of the class, -1 */
    int*      cls  = (int*)malloc((size_t)g->n * 2u * sizeof(int));  /* a node of the class */
    int*      lead = cls ? cls + g->n : NULL;                        /* [that node]: the one that works */
    uint64_t* h    = (uint64_t*)malloc((size_t)g->n * sizeof(uint64_t));
    uint8_t*  many = (uint8_t*)calloc((size_t)g->n * 2u, 1);         /* [that node]: the class has several; then tainted */
    const bool about = (g->snap->perf & RATA_PERF_NEAR) != 0u;
    bool any = false;
    if (tab && cls && h && many) {
        uint8_t* hand = many + g->n;
        for (int i = 0; i < size; ++i) tab[i] = -1;
        for (int k = 0; k < g->n; ++k) {
            const int    i = g->order[k];
            const GNode* n = &g->nodes[i];
            cls[i]  = i;
            lead[i] = i;
            uint64_t v;
            if (is_capture(n->nd)) {
                if (!n->so || n->so_n < 2 || n->muted) continue;
                v = mix64(n->kind, (uint64_t)(uintptr_t)n->so);
            } else if (n->kind == RATA_NODE_BUS) {
                if (n->bus < 0 || n->muted) continue;
                v = mix64(n->kind, (uint64_t)n->bus << 8 | (uint64_t)n->pair);
            } else {
                if (!n->sleeps || n->muted || n->nd->bypass || n->wn == 0 || n->wn > 16) continue;
                uint64_t x;
                const char* p = (const char*)n->nd;
                v = n->kind;
                const size_t skip = offsetof(RataNode, fx) & ~(size_t)7, skip_to = about ? (offsetof(RataNode, fx) + sizeof(RataFxSettings) + 7u) & ~(size_t)7 : skip;
                for (size_t b = 0; b + 8u <= sizeof(RataNode); b = b + 8u == skip ? skip_to : b + 8u) { memcpy(&x, p + b, 8); if (x) v = mix64(v, x + b); }
                uint64_t sum = 0u;
                for (int w = n->w0; w < n->w0 + n->wn; ++w) {
                    const GWire* gw = &g->wires[w];
                    sum += mix64(mix64((uint64_t)cls[gw->src] + 1u, (uint64_t)gw->src_ch | (uint64_t)gw->dst_in << 8 | (uint64_t)gw->on << 16 | (uint64_t)gw->deep << 24), gw->delay);
                }
                v = mix64(v, sum);
            }
            h[i] = v;
            for (uint32_t s = (uint32_t)v & (uint32_t)(size - 1); ; s = (s + 1u) & (uint32_t)(size - 1)) {
                const int j = tab[s];
                if (j < 0) { tab[s] = i; break; }
                const GNode* m = &g->nodes[j];
                if (h[j] != v || m->kind != n->kind) continue;
                if (is_capture(n->nd) ? m->so != n->so : n->kind == RATA_NODE_BUS ? m->bus != n->bus || m->pair != n->pair
                                      : !same_settings(m->nd, n->nd, about) || !same_wires(g, n, m, cls)) continue;
                cls[i]  = j;
                many[j] = 1u;
                break;
            }
        }
        for (int i = 0; i < g->n; ++i) {                             /* who worked before */
            const GNode* n = &g->nodes[i];
            if (!many[cls[i]] || n->kind != RATA_NODE_AUDIO_PROC || lead[cls[i]] != cls[i]) continue;
            const int    pi = prev ? prev->idx[n->slot] : -1;
            const GNode* pn = pi >= 0 && prev->nodes[pi].uid == n->uid ? &prev->nodes[pi] : NULL;
            const int    c0 = prev ? prev->idx[g->nodes[cls[i]].slot] : -1;
            if (pn && pn->twin < 0 && !pn->idle && (c0 < 0 || prev->nodes[c0].uid != g->nodes[cls[i]].uid || prev->nodes[c0].twin >= 0 || prev->nodes[c0].idle))
                lead[cls[i]] = i;
        }
        for (int k = 0; k < g->n; ++k) {
            const int    i = g->order[k];
            const GNode* n = &g->nodes[i];
            hand[i] = g->snap->focus[n->slot];
            for (int w = n->w0; w < n->w0 + n->wn && !hand[i] && n->kind == RATA_NODE_AUDIO_PROC; ++w)
                hand[i] = hand[g->wires[w].src] && many[cls[g->wires[w].src]];
        }
        for (int i = 0; i < g->n; ++i) {
            GNode* n = &g->nodes[i];
            if (n->kind != RATA_NODE_AUDIO_PROC || !many[cls[i]] || lead[cls[i]] == i) continue;
            n->twin = lead[cls[i]];
            n->own  = hand[i] || hand[n->twin];
            any = true;
        }
    }
    free(tab);
    free(cls);
    free(h);
    free(many);
    return any;
}

/* Processors nobody hears: what they give gets to no Output, Bus, encoder or analyzer */
static void find_unheard(Graph* g)
{
    if (!(g->snap->perf & RATA_PERF_UNHEARD)) return;
    uint8_t* heard = (uint8_t*)calloc((size_t)g->n + 1u, 1);
    if (!heard) return;
    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        heard[i] = n->live || g->snap->focus[n->slot] || (n->kind == RATA_NODE_AUDIO_PROC && rata_node_is_analyzer(n->nd));
    }
    for (int k = g->n - 1; k >= 0; --k) {
        const int    i = g->order[k];
        const GNode* n = &g->nodes[i];
        if (!heard[i]) continue;
        for (int w = n->w0; w < n->w0 + n->wn; ++w) heard[g->wires[w].src] = 1u;
        if (n->twin >= 0) heard[n->twin] = 1u;
    }
    for (int i = 0; i < g->n; ++i) g->nodes[i].idle = !heard[i] && g->nodes[i].kind == RATA_NODE_AUDIO_PROC;
    free(heard);
}

/* ---- equal filters before one mix ---- */

/* What comes out for a sum is the sum of what comes out for each */
static bool is_linear(const RataNode* nd, bool about, float lv[2])
{
    const float* v = nd->fx.val;
    lv[0] = lv[1] = 1.0f;
    switch (nd->proc_type) {
    case RATA_APROC_GAIN:
        (void)rata_gain_levels(&nd->fx, lv);
        return true;
    case RATA_APROC_EQ:
        for (int b = 0; b < RATA_EQ_NB; ++b) if (v[RATA_EQ_BAND(b, RATA_EQB_TYPE)] >= 0.5f && v[RATA_EQ_BAND(b, RATA_EQB_DYN)] >= 0.5f) return false;
        lv[0] = lv[1] = powf(10.0f, v[RATA_EQ_OUTPUT] / 20.0f);
        return true;
    case RATA_APROC_DELAY:
        return about && v[RATA_DLY_SAT] <= 0.01f && v[RATA_DLY_DUCK] <= 0.0f && v[RATA_DLY_FREEZE] < 0.5f && v[RATA_DLY_FEEDBACK] <= 95.0f;
    case RATA_APROC_REVERB:
        return about && v[RATA_RVB_DUCK] <= 0.0f && v[RATA_RVB_FREEZE] < 0.5f;
    default:
        return false;
    }
}

/* Left only goes to left and right to right, both the same way */
static bool keeps_sides(const RataNode* nd)
{
    if (nd->proc_type != RATA_APROC_EQ) return false;
    for (int b = 0; b < RATA_EQ_NB; ++b) {
        const float* v = &nd->fx.val[RATA_EQ_BAND(b, 0)];
        if (v[RATA_EQB_TYPE] >= 0.5f && lroundf(v[RATA_EQB_CHAN]) != RATA_EQCH_STEREO) return false;
    }
    return true;
}

typedef struct OutWire { int dst; uint32_t how, delay; } OutWire;

static bool same_outs(const OutWire* a, int na, const OutWire* b, int nb)
{
    if (na != nb) return false;
    for (int i = 0; i < na; ++i) {
        bool found = false;
        for (int k = 0; k < nb && !found; ++k) found = a[i].dst == b[k].dst && a[i].how == b[k].how && a[i].delay == b[k].delay;
        if (!found) return false;
    }
    return true;
}

/* Two chains that go different ways and come back to the same: from there to the mix they end up in, one
   filter does the work of both on the sum of their sound. From the mixes backwards, so a whole chain
   of equal filters is found one after the other. A filter is as it was the moment it gives its
   sound away: what is in it rings out where it is and nothing is heard of the change.
   A fader behind a filter could as well be before it. So equal filters with different faders behind
   them are one too, each sound coming in at the level its fader has against that of the one that works. */
static bool find_folds(Graph* g)
{
    if (!(g->snap->perf & RATA_PERF_FOLD) || g->n < 2) return false;
    const bool about = (g->snap->perf & RATA_PERF_NEAR) != 0u;
    int size = 64;
    while (size < g->n * 2) size *= 2;
    int*      tab  = (int*)malloc((size_t)size * sizeof(int));
    int*      o0   = (int*)calloc((size_t)g->n + 2u, sizeof(int));      /* wires out of a node: out[o0[i] .. o0[i + 1]) */
    OutWire*  out  = (OutWire*)malloc(((size_t)g->nw + 1u) * sizeof(OutWire));
    int*      at   = (int*)malloc(((size_t)g->n + 1u) * sizeof(int));
    uint64_t* h    = (uint64_t*)malloc(((size_t)g->n + 1u) * sizeof(uint64_t));
    uint8_t*  lead = (uint8_t*)calloc(((size_t)g->n + 1u) * 2u, 1);
    uint8_t*  cand = lead ? lead + g->n + 1 : NULL;                                    /* linear, and free to fold */
    int*      eo   = (int*)malloc(((size_t)g->n + 1u) * sizeof(int));                  /* whose wires its sound leaves by: its own or those of the last fader */
    float   (*sc)[2] = (float(*)[2])malloc(((size_t)g->n + 1u) * sizeof(float[2]));    /* level up to there */
    bool any = false;
    if (tab && o0 && out && at && h && lead && eo && sc) {
        for (int i = 0; i < size; ++i) tab[i] = -1;
        for (int i = 0; i < g->n; ++i) {
            if (g->nodes[i].twin >= 0) lead[g->nodes[i].twin] = 1u;
            for (int w = g->nodes[i].w0; w < g->nodes[i].w0 + g->nodes[i].wn; ++w) o0[g->wires[w].src + 1]++;
        }
        for (int i = 0; i < g->n; ++i) { o0[i + 1] += o0[i]; at[i] = o0[i]; }
        for (int i = 0; i < g->n; ++i) {
            for (int w = g->nodes[i].w0; w < g->nodes[i].w0 + g->nodes[i].wn; ++w) {
                const GWire* gw = &g->wires[w];
                out[at[gw->src]++] = (OutWire){ i, (uint32_t)gw->src_ch | (uint32_t)gw->dst_in << 8 | (uint32_t)gw->on << 16, gw->delay };
            }
        }
        for (int k = g->n - 1; k >= 0; --k) {
            const int i = g->order[k];
            GNode*    n = &g->nodes[i];
            int       no = o0[i + 1] - o0[i];
            eo[i]    = i;
            sc[i][0] = sc[i][1] = 1.0f;
            if (n->kind != RATA_NODE_AUDIO_PROC || !n->sleeps || n->muted || n->nd->bypass || !n->nd->fx.on || n->idle || n->sc || n->twin >= 0 || lead[i] ||
                g->snap->focus[n->slot] || n->wn == 0 || no == 0 || no > 16 || !is_linear(n->nd, about, n->lv)) continue;
            cand[i] = 1u;
            float lv[2] = { 1.0f, 1.0f };
            const OutWire *a = &out[o0[i]], *b = a + 1;
            const uint32_t to_l = 1u << 16 | (uint32_t)WIRE_L << 8, to_r = 1u << 16 | (uint32_t)WIRE_R << 8 | 1u;
            if (no == 2 && a->dst == b->dst && a->delay == 0u && b->delay == 0u && ((a->how == to_l && b->how == to_r) || (a->how == to_r && b->how == to_l)) &&
                cand[a->dst] && g->nodes[a->dst].wn == 2) {            /* all of it goes on to another filter, and nothing else does */
                const int    q = a->dst;
                const GNode* m = &g->nodes[q];
                n->via = q;
                if (m->nd->proc_type == RATA_APROC_GAIN && rata_gain_levels(&m->nd->fx, lv)) {
                    for (int c = 0; c < 2; ++c) lv[c] *= sc[q][c];
                    eo[i] = eo[q];
                } else lv[0] = lv[1] = 1.0f;
                if (eo[i] == i && m->fold >= 0) { lv[0] = m->fold_g[0]; lv[1] = m->fold_g[1]; }
                if (fabsf(lv[0]) < 1e-3f || fabsf(lv[1]) < 1e-3f || (lv[0] != lv[1] && n->nd->proc_type != RATA_APROC_GAIN && !keeps_sides(n->nd))) { eo[i] = i; cand[i] = 0u; continue; }
            } else {
                bool even = true;
                for (int w = 0; w < no; ++w) {
                    const GNode* m = &g->nodes[a[w].dst];
                    even = even && (m->fold < 0 || (m->fold_g[0] == 1.0f && m->fold_g[1] == 1.0f));
                }
                if (!even) { cand[i] = 0u; continue; }
            }
            sc[i][0] = lv[0];
            sc[i][1] = lv[1];
            if (n->nd->proc_type == RATA_APROC_GAIN && rata_gain_levels(&n->nd->fx, lv)) continue;      /* a fader is as cheap as folding it */
            uint64_t sum = 0u;
            const int e = eo[i];
            no = o0[e + 1] - o0[e];
            for (int w = o0[e]; w < o0[e + 1]; ++w) {
                if (g->nodes[out[w].dst].fold >= 0) out[w].dst = g->nodes[out[w].dst].fold;
                sum += mix64(mix64((uint64_t)out[w].dst + 1u, out[w].how), out[w].delay);
            }
            h[i] = mix64((uint64_t)n->nd->proc_type, sum);
            for (uint32_t s = (uint32_t)h[i] & (uint32_t)(size - 1); ; s = (s + 1u) & (uint32_t)(size - 1)) {
                const int j = tab[s];
                if (j < 0) { tab[s] = i; break; }
                if (h[j] != h[i] || g->nodes[j].nd->proc_type != n->nd->proc_type || !same_outs(&out[o0[e]], no, &out[o0[eo[j]]], o0[eo[j] + 1] - o0[eo[j]]) ||
                    !same_settings(g->nodes[j].nd, n->nd, about)) continue;
                n->fold  = j;
                for (int c = 0; c < 2; ++c) n->fold_g[c] = sc[i][c] / sc[j][c];
                n->fold1 = g->nodes[j].fold1;
                g->nodes[j].fold1 = i;
                any = true;
                break;
            }
        }
    }
    free(tab);
    free(o0);
    free(out);
    free(at);
    free(h);
    free(lead);
    free(eo);
    free(sc);
    return any;
}

/* ---- several processors at once ---- */

#define LANE_TYPES 3
static int lane_type(const GNode* n)
{
    if (n->kind != RATA_NODE_AUDIO_PROC || n->idle || n->twin >= 0 || n->muted || n->nd->bypass) return -1;
    switch (n->nd->proc_type) {
    case RATA_APROC_COMPRESSOR: return 0;
    case RATA_APROC_GATE:       return 1;
    case RATA_APROC_EQ:         return 2;
    default:                    return -1;
    }
}

/* What a unit takes: so much, and so much more with each processor in it (ns a frame, measured) */
static const float kUnitCost[LANE_TYPES][2] = { { 95.0f, 5.0f }, { 70.0f, 4.0f }, { 35.0f, 5.0f } };
static const float kOneCost[LANE_TYPES]     = { 72.0f, 40.0f, 15.0f };

/* One way to run the graph: units in an order. While anything else can run it does, since it only
   frees more; then one type goes with all that are ready, and which one is the question: the others
   may still get company. how 0: the one with most ready, 1: the one with the largest part of what is
   left of it ready (waiting gains it least), 2 ..: one or the other by chance. */
static float plan_try(const Graph* g, const int8_t* lt, const int* in0, const int* adj0, const int* adj, int how, int* in, int* queue, int* unit0, int* unit, int* n_unit)
{
    const int n = g->n;
    int   rem[LANE_TYPES] = { 0 }, nr[LANE_TYPES] = { 0 }, r0[LANE_TYPES] = { 0 }, nu = 0, put = 0, qh = 0, qt = 0;
    int*  ready[LANE_TYPES];                                /* processors that can run: each type its own queue */
    float cost = 0.0f;
    uint32_t seed = (uint32_t)how * 2654435761u + 1u;
    for (int i = 0; i < n; ++i) if (lt[i] >= 0) rem[lt[i]]++;
    ready[0] = queue + n;
    for (int t = 1; t < LANE_TYPES; ++t) ready[t] = ready[t - 1] + rem[t - 1];
    memcpy(in, in0, (size_t)n * sizeof(int));
    for (int k = 0; k < n; ++k) {
        int i = g->order[k];
        if (in[i] == 0) { if (lt[i] >= 0) ready[lt[i]][nr[lt[i]]++] = i; else queue[qt++] = i; }
    }
    for (;;) {
        int first = put, t = -1, take = 1;
        if (qh < qt) {
            unit[put++] = queue[qh++];
        } else {
            float best = -1.0f;
            bool  part = how == 1;
            if (how >= 2) { seed = seed * 1664525u + 1013904223u; part = (seed >> 16) & 1u; }
            for (int k = 0; k < LANE_TYPES; ++k) {
                const int a = nr[k] - r0[k];
                if (a == 0) continue;
                float s = part ? (float)a / (float)rem[k] : (float)(a < RATA_FX_LANES ? a : RATA_FX_LANES);
                if (how >= 2) { seed = seed * 1664525u + 1013904223u; s *= 0.6f + 0.8f * (float)(seed >> 16) / 65536.0f; }
                if (s > best) { best = s; t = k; }
            }
            if (t < 0) break;
            take = nr[t] - r0[t] < RATA_FX_LANES ? nr[t] - r0[t] : RATA_FX_LANES;
            float u = kUnitCost[t][0] + kUnitCost[t][1] * (float)take;
            if (u > kOneCost[t] * (float)take) { take = 1; u = kOneCost[t]; }
            cost += u;
            for (int k = 0; k < take; ++k) unit[put++] = ready[t][r0[t]++];
            rem[t] -= take;
        }
        unit0[nu++] = first;
        for (int k = first; k < put; ++k) {
            for (int e = adj0[unit[k]]; e < adj0[unit[k] + 1]; ++e) {
                int d = adj[e];
                if (--in[d] > 0) continue;
                if (lt[d] >= 0) ready[lt[d]][nr[lt[d]]++] = d; else queue[qt++] = d;
            }
        }
    }
    if (put < n) {                                          /* a circle of wires: as they come */
        uint8_t* done = (uint8_t*)calloc((size_t)n, 1);
        for (int k = 0; done && k < put; ++k) done[unit[k]] = 1u;
        for (int k = 0; done && k < n; ++k) if (!done[g->order[k]]) { unit0[nu++] = put; unit[put++] = g->order[k]; }
        free(done);
    }
    unit0[nu] = put;
    *n_unit = nu;
    return cost;
}

static void plan_units(Graph* g, const int* es, const int* ed, int ne)
{
    const int n = g->n;
    int*    m  = (int*)malloc(((size_t)n * 9u + (size_t)ne + 16u) * sizeof(int));
    int8_t* lt = (int8_t*)malloc((size_t)n + 1u);
    int*    in0 = m, *adj0 = m + n, *in = adj0 + n + 2, *queue = in + n, *u0 = queue + 2 * n, *u = u0 + n + 2, *at = u + n, *adj = at + n;
    int     lanes = 0;
    for (int i = 0; i < n; ++i) { g->unit0[i] = i; g->unit[i] = g->order[i]; }
    g->unit0[n] = g->n_unit = n;
    if (m && lt) {
        for (int i = 0; i < n; ++i) {
            lt[i] = (g->snap->perf & RATA_PERF_LANES) ? (int8_t)lane_type(&g->nodes[i]) : (int8_t)-1;
            lanes += lt[i] >= 0;
        }
        memset(in0, 0, (size_t)(2 * n + 2) * sizeof(int));
        for (int e = 0; e < ne; ++e) { in0[ed[e]]++; adj0[es[e] + 1]++; }
        for (int i = 0; i < n; ++i) { adj0[i + 1] += adj0[i]; at[i] = adj0[i]; }
        for (int e = 0; e < ne; ++e) adj[at[es[e]]++] = ed[e];
        if (lanes > 1) {
            float   best = 1e30f;
            int64_t t0 = now_hns();
            const int tries = (g->snap->perf & RATA_PERF_DEEP) ? 2000 : 2;
            for (int k = 0; k < tries && (k < 2 || now_hns() - t0 < 200000); ++k) {       /* 20 ms */
                int   nu;
                float c = plan_try(g, lt, in0, adj0, adj, k, in, queue, u0, u, &nu);
                if (c >= best || u0[nu] != n) continue;
                best = c;
                g->n_unit = nu;
                memcpy(g->unit0, u0, (size_t)(nu + 1) * sizeof(int));
                memcpy(g->unit, u, (size_t)n * sizeof(int));
            }
        }
    }
    /* Who waits for whom */
    int* of = in0;
    if (m) {
        for (int k = 0; k < g->n_unit; ++k) for (int i = g->unit0[k]; i < g->unit0[k + 1]; ++i) of[g->unit[i]] = k;
        memset(at, 0, (size_t)n * sizeof(int));
        for (int e = 0; e < ne; ++e) if (of[es[e]] < of[ed[e]]) { g->n_in[of[ed[e]]]++; g->next0[of[es[e]] + 1]++; }
        for (int k = 0; k < g->n_unit; ++k) { g->next0[k + 1] += g->next0[k]; at[k] = g->next0[k]; }
        for (int e = 0; e < ne; ++e) if (of[es[e]] < of[ed[e]]) g->next[at[of[es[e]]]++] = of[ed[e]];
    } else {
        g->serial = true;
    }
    free(m);
    free(lt);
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
    r->fill  = r->len;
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
    bool bad = s->so && (rata_wa_lost(s->so->s) || lget(&s->so->stale) || eng->share_new);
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
            if (!rata_shm_open(id, true, &o->m)) { free(o); o = NULL; }
            else o->p = o->m.p;
        }
        bus_set(eng, b, o);
        if (!o) return NULL;
    }
    o->refs++;
    return o;
}

static uint32_t live_host_sr(RataAudioEngine* eng)
{
    for (int b = 0; b < rata_top.buses; ++b) {
        BusObj* o = eng->bus_keep[b];
        for (uint32_t k = 0; o && k < RATA_SHM_CLIENTS; ++k) {
            if (rata_shm_client_on(&o->p->client[k])) return clamp_valid_sr((uint32_t)rata_shm_get(&o->p->client[k].rate));
        }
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

static bool tell(volatile LONG* v, LONG to) { return InterlockedExchange(v, to) != to; }

/* What the programs see of a bus. They are asked to open it again when it is not what they opened. */
static void bus_tell(BusObj* o, const RataBus* bus, uint32_t step)
{
    RataAsioBusShm* p = o->p;
    const uint32_t  to = clamp_u32(bus->ch_to, 1u, RATA_SHM_CH), from = clamp_u32(bus->ch_from, 1u, RATA_SHM_CH);
    if (strcmp(p->bus_name, bus->name) != 0) snprintf(p->bus_name, sizeof(p->bus_name), "%s", bus->name);
    if (!rata_shm_commit(o->m.to, to)) return;
    bool again = tell(&p->ch_to, (LONG)to);
    again |= tell(&p->ch_from, (LONG)from);
    again |= tell(&p->format, (LONG)bus->format);
    again |= tell(&p->buffer, (LONG)bus->buffer);
    again |= tell(&p->buffer_samples, (LONG)step) && bus->buffer == 0u;
    again |= tell(&p->rate_lock, bus->rate_lock ? 1 : 0);
    again |= tell(&p->names, bus->names ? 1 : 0);
    tell(&p->exclusive, bus->exclusive ? 1 : 0);
    if (again) InterlockedIncrement(&p->rev);
    InterlockedExchange(&o->told, 1);
}

/* Memory for the blocks of the nodes of a graph, all slots that follow each other at once */
static size_t slot_bytes(uint32_t step) { return (size_t)((step * 2u + 31u) & ~15u) * sizeof(float); }

static bool node_memory(RataAudioEngine* eng, const Graph* g)
{
    const size_t one = slot_bytes(g->step);
    for (int s = 0; s < ENG_SLOTS; ) {
        if (g->idx[s] < 0) { ++s; continue; }
        int e = s + 1;
        while (e < ENG_SLOTS && g->idx[e] >= 0) ++e;
        if (!VirtualAlloc((char*)eng->node_mem + (size_t)s * one, (size_t)(e - s) * one, MEM_COMMIT, PAGE_READWRITE)) return false;
        s = e;
    }
    return true;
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
    int* tmp = (int*)calloc((size_t)(9 * n + 4 * nw) + 4u, sizeof(int));
    g->n_in  = (int*)calloc((size_t)n + 1u, sizeof(int));
    g->next0 = (int*)calloc((size_t)n + 2u, sizeof(int));
    g->next  = (int*)calloc((size_t)(nw + 2 * n) + 1u, sizeof(int));
    g->unit0 = (int*)calloc((size_t)n + 2u, sizeof(int));
    g->unit  = (int*)calloc((size_t)n + 1u, sizeof(int));
    if (!g->nodes || !g->wires || !g->order || !g->old_node_out || !g->old_wire_out || !tmp || !g->n_in || !g->next0 || !g->next || !g->unit0 || !g->unit) {
        free(tmp);
        graph_free(eng, g);
        return NULL;
    }
    g->n = n;
    if (++eng->graph_rev == 0u) eng->graph_rev = 1u;
    g->rev = eng->graph_rev;
    const LONG share = (snap->perf & RATA_PERF_SHARE) != 0u;
    eng->share_new = InterlockedExchange(&eng->share, share) != share && prev;
    for (int i = 0; i < ENG_SLOTS; ++i) g->idx[i] = -1;

    uint32_t min_buf = 0u;
    for (int i = 0; i < n; ++i) {
        const RataNode* nd = &snap_nodes(snap)[snap_items(snap)[i].nd];
        g->idx[snap_items(snap)[i].slot] = i;
        if (rata_node_is_wasapi(nd->kind) && !rata_node_is_media(nd) && nd->buf_samples >= 32u) {
            uint32_t b = clamp_u32(nd->buf_samples, 32u, RATA_MAX_STEP);
            if (min_buf == 0u || b < min_buf) min_buf = b;
        }
    }
    g->step = min_buf ? min_buf : clamp_u32(snap->cfg_buf, 32u, RATA_MAX_STEP);
    if (!node_memory(eng, g)) {
        free(tmp);
        graph_free(eng, g);
        return NULL;
    }

    for (int b = 0; b < rata_top.buses; ++b) {
        const RataBus* bus = &snap->buses[b];
        if (!bus->used) {
            bus_set(eng, b, NULL);
            continue;
        }
        BusObj* o = g->bus[b] = bus_get(eng, b, bus->id);
        if (o) bus_tell(o, bus, g->step);
    }

    for (int i = 0; i < n; ++i) {
        GNode* gn = &g->nodes[i];
        const SnapItem* it = &snap_items(snap)[i];
        const RataNode* nd = &snap_nodes(snap)[it->nd];
        const GNode* pn = NULL;
        gn->nd     = nd;
        gn->kind   = (uint8_t)nd->kind;
        gn->muted  = nd->muted;
        gn->sleeps = nd->kind == RATA_NODE_AUDIO_PROC && !rata_node_is_analyzer(nd) && !rata_node_has_notes(nd);
        gn->slot = it->slot;
        gn->uid  = it->uid;
        gn->pair = it->pair;
        gn->bus  = -1;
        gn->twin = gn->fold = gn->fold1 = gn->via = -1;
        gn->changed = true;
        if (prev && prev->idx[gn->slot] >= 0) {
            pn = &prev->nodes[prev->idx[gn->slot]];
            if (pn->uid != gn->uid) pn = NULL;
        }
        if (nd->kind == RATA_NODE_AUDIO_PROC && pn) gn->changed = memcmp(pn->nd, nd, sizeof(*nd)) != 0;
        if (nd->kind == RATA_NODE_BUS) {
            for (int b = 0; b < rata_top.buses; ++b) {
                if (g->bus[b] && snap->buses[b].id == nd->bus_id) {
                    gn->bus = b;
                    break;
                }
            }
        }
        if (gn->slot >= RATA_MAX_NODES) continue;               /* has nothing else */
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
            if (rata_node_is_media(nd)) { key.mode = RATA_MODE_SHARED; key.buf = g->step; key.req_sr = 0u; }      /* a file has no settings of a device */
            wcsncpy(key.dev_id, nd->dev_id, 255);
        }
        const bool at   = rata_node_has_notes(nd);
        const bool midi = at && nd->fx.on && nd->at_mode == RATA_AT_MIDI_IN;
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
            if (pn && pn->seq && pn->seq->seq && wcscmp(pn->seq->path, nd->at_midi_path) == 0) {
                gn->seq = pn->seq;
                gn->seq->refs++;
            } else if (nd->at_mode == RATA_AT_MIDI_FILE && (gn->seq = (SeqObj*)calloc(1, sizeof(SeqObj))) != NULL) {
                gn->seq->refs = 1;
                wcsncpy(gn->seq->path, nd->at_midi_path, 259);
                wchar_t here[260];
                const RataOwner any = { 0u, 0u };
                gn->seq->seq = rata_midi_load_file(rata_files_here(nd->at_midi_path, any, here));
            }
        }
    }
    for (int s = 0; s < rata_top.nodes; ++s) {              /* slots that are empty now */
        if (g->idx[s] >= 0) continue;
        MidiDev* md = NULL;
        io_request(eng, s, NULL, NULL, &md);
    }

    /* Wires grouped by destination, and the processing order */
    int  ne = 0;
    int *es = tmp, *ed = tmp + nw + 2 * n, *work = tmp + 2 * (nw + 2 * n);
    for (int w = 0; w < nw; ++w) g->nodes[sw[w].dst].wn++;
    for (int i = 0; i < n; ++i) { g->nodes[i].w0 = g->nw; g->nw += g->nodes[i].wn; g->nodes[i].wn = 0; }
    for (int w = 0; w < nw; ++w) {
        GNode* gn = &g->nodes[sw[w].dst];
        GWire* gw = &g->wires[gn->w0 + gn->wn++];
        gw->src    = sw[w].src;
        gw->src_ch = sw[w].src_ch;
        gw->dst_in = sw[w].dst_in;
        gw->on     = !sw[w].muted;
        if (gw->dst_in >= WIRE_SC_BOTH) gn->sc = true;
        if (gn->nd->kind == RATA_NODE_BUS) continue;
        es[ne]   = sw[w].src;
        ed[ne++] = sw[w].dst;
    }
    rata_graph_topo_order(n, es, ed, ne, g->order, work);
    find_listeners(g);
    find_delays(eng, g);
    find_shared(g);
    if (find_twins(g, prev)) {                              /* one waits for the one that does its work */
        for (int i = 0; i < n; ++i) if (g->nodes[i].twin >= 0) { es[ne] = g->nodes[i].twin; ed[ne++] = i; }
        rata_graph_topo_order(n, es, ed, ne, g->order, work);
    }
    find_unheard(g);
    if (find_folds(g)) {                                    /* and the one that takes the sound, for those that give it */
        for (int i = 0; i < n; ++i) if (g->nodes[i].fold >= 0) { es[ne] = i; ed[ne++] = g->nodes[i].fold; }
        rata_graph_topo_order(n, es, ed, ne, g->order, work);
    }
    plan_units(g, es, ed, ne);
    free(tmp);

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
    for (int b = 0; b < rata_top.buses; ++b) {
        RataAsioBusShm* p = g->bus[b] ? g->bus[b]->p : NULL;
        if (p && tell(&p->sample_rate, (LONG)g->sr) && rata_shm_get(&p->rate_lock)) InterlockedIncrement(&p->rev);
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
    for (int i = 0; i < rata_top.nodes; ++i) {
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
                const int32_t* p = g->path + (size_t)gw->src * (size_t)g->n_src;
                for (int s = 0; s < g->n_src && gw->on; ++s) {
                    if (p[s] < 0 || g->nodes[g->src[s]].nd->kind != RATA_NODE_INPUT) continue;
                    double t = (double)(p[s] + (int32_t)gw->delay) / sr + stream_latency(&g->nodes[g->src[s]]);
                    if (t > in[n->bus]) in[n->bus] = t;
                }
            }
        } else if (n->nd->kind == RATA_NODE_OUTPUT) {
            const int32_t* p = g->path + (size_t)i * (size_t)g->n_src;
            double dev = stream_latency(n);
            for (int s = 0; s < g->n_src; ++s) {
                int b = g->nodes[g->src[s]].bus;
                if (p[s] < 0 || b < 0) continue;
                double t = (double)p[s] / sr + dev;
                if (t > out[b]) out[b] = t;
            }
        }
    }
    for (int b = 0; b < rata_top.buses; ++b) {
        BusObj* o = g->bus[b];
        if (!o) continue;
        double wait = (double)rata_shm_get(&o->level) / sr + 0.5 * (double)g->step / sr;   /* in the bridge itself */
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
    for (int b = 0; b < rata_top.buses; ++b) bus_set(eng, b, NULL);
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
    rata_trigger_midi(m->id, (uint32_t)p1);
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
        rata_trigger_midi_gone(m->id);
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
    static int  want[RATA_MAX_NODES];                       /* index in list, -1 (device thread only) */
    bool needed[RATA_MAX_MIDI_IN] = { false };
    bool any = false;
    static char names[RATA_MAX_NODES][64];
    AcquireSRWLockShared(&eng->io_lock);
    for (int i = 0; i < rata_top.nodes; ++i) {
        want[i] = eng->io[i].want_midi ? 0 : -1;
        any = any || eng->io[i].want_midi;
        memcpy(names[i], eng->io[i].midi_name, sizeof(names[i]));
    }
    ReleaseSRWLockShared(&eng->io_lock);
    for (int k = 0; k < RATA_MAX_MIDI_IN; ++k) any = any || eng->midi[k];
    any = any || rata_trigger_midi_wants(0u);
    if (!any) return;

    int n = rata_midi_enum_inputs(list, RATA_MAX_MIDI_IN);
    for (int k = 0; k < n; ++k) needed[k] = rata_trigger_midi_wants(rata_trigger_midi_id(list[k].name));
    for (int i = 0; i < rata_top.nodes; ++i) {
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
        m->id = rata_trigger_midi_id(m->name);
        if (midiInOpen(&m->h, (UINT)list[k].id, (DWORD_PTR)midi_in_cb, (DWORD_PTR)m, CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
            free(m);
            continue;
        }
        midiInStart(m->h);
        dev[k] = m;
        for (int o = 0; o < RATA_MAX_MIDI_IN; ++o) if (!eng->midi[o]) { eng->midi[o] = m; break; }
    }

    static MidiDev* drop[RATA_MAX_NODES];
    bool changed = false;
    AcquireSRWLockExclusive(&eng->io_lock);
    for (int i = 0; i < rata_top.nodes; ++i) {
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
    for (int i = 0; i < rata_top.nodes; ++i) midi_put(eng, drop[i]);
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
    static const wchar_t* ptr[RATA_MAX_NODES];
    static uint32_t       pid[RATA_MAX_NODES];
    static int            node[RATA_MAX_NODES];
    int n = 0;
    AcquireSRWLockShared(&eng->io_lock);
    for (int i = 0; i < rata_top.nodes; ++i) {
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
    bool some = false;
    for (int i = 0; i < rata_top.nodes && !lget(&eng->stop_req); ++i) {
        IoSlot* s = &eng->io[i];
        RataWaKey key;
        uint32_t  rev = 0;
        AcquireSRWLockShared(&eng->io_lock);
        bool go = s->want && !s->so && !s->hold && (LONG)(GetTickCount() - s->retry_at) >= 0;
        if (go) { key = s->key; rev = s->rev; }
        ReleaseSRWLockShared(&eng->io_lock);
        if (!go) continue;
        close_pending(eng);                                 /* the same device may still be open in there */

        /* Open already for another node */
        if (lget(&eng->share)) {
            bool got = false;
            AcquireSRWLockExclusive(&eng->io_lock);
            for (int k = 0; k < rata_top.nodes && !got && s->rev == rev; ++k) {
                IoSlot* t = &eng->io[k];
                if (!t->so || lget(&t->so->stale) || memcmp(&t->key, &key, sizeof(key)) != 0 || rata_wa_lost(t->so->s)) continue;
                s->so  = t->so;
                s->why = t->why;
                InterlockedIncrement(&t->so->refs);
                got = true;
            }
            ReleaseSRWLockExclusive(&eng->io_lock);
            if (got) { InterlockedExchange(&eng->io_changed, 1); some = true; continue; }
        }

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
    if (some) SetEvent(eng->ev_ctl);
}

static DWORD WINAPI io_thread_proc(LPVOID param)
{
    RataAudioEngine* eng = (RataAudioEngine*)param;
    HRESULT    hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    RataWaEnv* env    = rata_wa_env_create();
    DWORD      last   = GetTickCount() - 1000u;
    LONG       trig   = 0;
    static uint32_t pids[RATA_MAX_NODES];

    while (!lget(&eng->stop_req)) {
        bool tick = GetTickCount() - last >= 1000u, app = false, due = false;
        bool poke = InterlockedExchange(&eng->io_poke, 0) != 0;
        close_pending(eng);
        AcquireSRWLockExclusive(&eng->io_lock);
        for (int i = 0; i < rata_top.nodes; ++i) {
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
            for (int i = 0; i < rata_top.nodes; ++i) {
                AcquireSRWLockShared(&eng->io_lock);
                StreamObj* o = eng->io[i].so;
                if (o) InterlockedIncrement(&o->refs);
                ReleaseSRWLockShared(&eng->io_lock);
                if (!o) continue;
                const bool seen = o->checked == last;       /* another node had it: once a second is enough */
                o->checked = last;
                if (env && !seen && !lget(&o->stale) && !rata_wa_check(env, o->s, pids[i])) {
                    InterlockedExchange(&o->stale, 1);
                    stale = true;
                }
                stream_put(eng, o);
            }
            if (stale) SetEvent(eng->ev_ctl);
        }
        const LONG gen = rata_trigger_midi_gen();
        if (tick || poke || gen != trig) sync_midi(eng);
        trig = gen;
        WaitForSingleObject(eng->ev_io, 250);
    }

    WaitForSingleObject(eng->th_ctl, INFINITE);             /* after it nobody holds a stream but the slots */
    for (int i = 0; i < rata_top.nodes; ++i) {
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
    d->vib        = NULL;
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
    d->notes.note = -1;
}

static void adopt_graph(RataAudioEngine* eng, Graph* g)
{
    const int wide = RATA_MAX_NODES + (g->snap->n_wide > eng->a_wide ? g->snap->n_wide : eng->a_wide) * (int)ENG_PAIRS;
    eng->a_wide = g->snap->n_wide;
    for (int i = RATA_MAX_NODES; i < wide; ++i) {            /* the other pairs of wide buses */
        const uint32_t uid = g->idx[i] >= 0 ? g->nodes[g->idx[i]].uid : 0u;
        if (eng->a_uid[i] == uid) continue;
        eng->a_uid[i] = uid;
        eng->gain[i]  = 0.0f;
        eng->mode[i]  = RUN_OWN;
        memset(eng->env[i], 0, sizeof(eng->env[i]));
        for (int k = 0; k < 4; ++k) InterlockedExchange(&eng->lv_peak[i][k >> 1][k & 1], 0);
        InterlockedExchange(&eng->lv_on[i], uid != 0u);
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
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
            eng->quiet[i] = eng->ran[i] = eng->warm[i] = 0u;
            eng->mode[i]  = RUN_OWN;
            memset(eng->env[i], 0, sizeof(eng->env[i]));
            InterlockedExchange(&eng->lv_on[i], 1);
        }
        if (n->changed) eng->still[i] = 0u;
        if (eng->a_so[i] != n->so) {
            eng->a_so[i] = n->so;
            eng->gain[i] = 0.0f;
        }
        if (eng->a_dsp[i] != n->dsp) {
            eng->a_dsp[i] = n->dsp;
            eng->gain[i]  = 0.0f;
            eng->mode[i]  = RUN_OWN;
            eng->ran[i]   = eng->quiet[i] = eng->warm[i] = 0u;
            clear_instances(d);
            if (n->dsp) {
                d->vib         = n->dsp->vib;
                d->fx          = n->dsp->fx;
                d->tuner_ring  = n->dsp->tuner;
            }
        }
    }
    memset(eng->dorm, 0, sizeof(eng->dorm));
    eng->cur = g;
    InterlockedExchange(&eng->cur_sr, (LONG)g->sr);
    InterlockedExchange(&eng->cur_step, (LONG)g->step);
    InterlockedExchangePointer((PVOID volatile*)&eng->next, NULL);      /* from here on the old graph is not ours */
    SetEvent(eng->ev_ack);
}

static float* buf_of(const RataAudioEngine* eng, const Graph* g, int slot, bool deep)
{
    return (deep ? eng->deep_mem : eng->node_mem) + (size_t)slot * (slot_bytes(g->step) / sizeof(float));
}

/* Largest sample of each side */
static void peaks(const float* lr, uint32_t n, float pk[2])
{
    float m[8] = { 0.0f };
    uint32_t i = 0;
    for (; i + 8u <= n * 2u; i += 8u) for (int k = 0; k < 8; ++k) { float a = fabsf(lr[i + (uint32_t)k]); m[k] = a > m[k] ? a : m[k]; }
    for (; i < n * 2u; ++i) { float a = fabsf(lr[i]); m[i & 1u] = a > m[i & 1u] ? a : m[i & 1u]; }
    pk[0] = pk[1] = 0.0f;
    for (int k = 0; k < 8; ++k) if (m[k] > pk[k & 1]) pk[k & 1] = m[k];
}

static bool is_zero(const float* lr, uint32_t n)
{
    float pk[2];
    peaks(lr, n, pk);
    return pk[0] == 0.0f && pk[1] == 0.0f;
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

/* Adds a wire to the stereo buffer db. False: it was silence. */
static bool mix_wire(const GWire* gw, const float* src, bool zero, float* db, uint32_t n, float max_move, uint32_t fade_len, bool out)
{
    WireRt* r = gw->rt;
    if (!r) return false;
    const uint32_t mask = r->len - 1u;
    if (!zero) r->quiet = 0u;
    else if (r->quiet < r->len) r->quiet += n;
    else {                                                  /* nothing in it and nothing coming */
        if (r->fill < r->len) { memset(r->ring, 0, r->len * sizeof(float)); r->fill = r->len; }
        r->gain  = ramp_to(r->gain, gw->on && !out ? 1.0f : 0.0f, max_move);
        r->delay = r->delay_to = gw->delay;
        r->wp   += n;
        return false;
    }
    const float    g0 = r->gain, g1 = ramp_to(g0, gw->on && !out ? 1.0f : 0.0f, max_move);
    const uint32_t lo = (gw->dst_in == WIRE_R || gw->dst_in == WIRE_SC_R) ? 1u : 0u;
    const uint32_t hi = gw->dst_in == WIRE_SC_BOTH ? 1u : lo;
    const bool     now = r->delay == 0u && r->delay_to == 0u;       /* as it comes */
    r->gain = g1;
    if (now && gw->delay == 0u) r->fill = 0u;
    else {
        if (r->fill == 0u) memset(r->ring, 0, r->len * sizeof(float));
        for (uint32_t i = 0; i < n; ++i) r->ring[(r->wp + i) & mask] = src[i * 2u + gw->src_ch];
        if (r->fill < r->len) r->fill += n;
    }
    if (now && (g0 > 0.0f || g1 > 0.0f) && (gw->delay == 0u || r->fill < gw->delay + n)) {     /* a delay to come starts once the ring has it */
        r->wp += n;
        if (zero) return false;
        const float d = (g1 - g0) / (float)n;
        for (uint32_t i = 0; i < n; ++i) {
            float v = src[i * 2u + gw->src_ch] * (g0 + d * (float)(i + 1u));
            db[i * 2u + lo] += v;
            if (hi != lo) db[i * 2u + hi] += v;
        }
        return true;
    }
    if (r->delay == r->delay_to && gw->delay != r->delay) {
        r->delay_to = gw->delay;
        r->fade     = 0u;
    }
    if (g0 == 0.0f && g1 == 0.0f) {
        r->delay = r->delay_to = gw->delay;                 /* nobody hears it: no need to fade */
        r->wp += n;
        return false;
    }
    const float    d  = (g1 - g0) / (float)n;
    if (g0 == 1.0f && g1 == 1.0f && r->delay == r->delay_to && hi == lo) {
        const float*   ring = r->ring;
        const uint32_t at = (r->wp - r->delay) & mask, a = n < r->len - at ? n : r->len - at;
        for (uint32_t i = 0; i < a; ++i) db[i * 2u + lo] += ring[at + i];
        for (uint32_t i = a; i < n; ++i) db[i * 2u + lo] += ring[i - a];
        r->wp += n;
        return true;
    }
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
    return true;
}

/* The wire takes the sound through as it comes, at full level */
static bool is_plain(const GWire* gw)
{
    const WireRt* r = gw->rt;
    return r && r->delay == 0u && r->delay_to == 0u && gw->delay == 0u && r->gain == 1.0f && gw->on;
}

/* Fills db. False: all of it was silence */
static bool sum_wires(RataAudioEngine* eng, const Graph* g, const GNode* n, const Graph* next, float* db, float* sc, float max_move, uint32_t fade_len)
{
    const size_t bytes = (size_t)g->step * 2u * sizeof(float);
    bool any = false, empty = true;
    for (int w = n->w0; w < n->w0 + n->wn; ++w) {
        const GWire* gw = &g->wires[w];
        const int    s  = g->nodes[gw->src].slot;
        /* Both sides of one node, as most are wired */
        if (w + 1 < n->w0 + n->wn && gw[1].src == gw->src && gw->src_ch == 0u && gw[1].src_ch == 1u && gw->dst_in == WIRE_L && gw[1].dst_in == WIRE_R && gw->deep == gw[1].deep &&
            is_plain(gw) && is_plain(&gw[1]) && !(next && (next->old_wire_out[w] || next->old_wire_out[w + 1]))) {
            const bool zero = (eng->zero[s] >> (gw->deep ? 1 : 0)) & 1u;
            for (int k = 0; k < 2; ++k) {
                WireRt* r = gw[k].rt;
                r->quiet = zero ? (r->quiet < r->len ? r->quiet + g->step : r->quiet) : 0u;
                r->fill  = 0u;
                r->wp   += g->step;
            }
            if (!zero) {
                const float* restrict src = buf_of(eng, g, gw->deep ? s : eng->from[s], gw->deep);
                if (empty) memcpy(db, src, bytes);
                else for (uint32_t f = 0; f < g->step * 2u; ++f) db[f] += src[f];
                empty = false;
                any   = true;
            }
            ++w;
            continue;
        }
        if (empty) { memset(db, 0, bytes); empty = false; }
        any |= mix_wire(gw, buf_of(eng, g, gw->deep ? s : eng->from[s], gw->deep), (eng->zero[s] >> (gw->deep ? 1 : 0)) & 1u, gw->dst_in >= WIRE_SC_BOTH ? sc : db, g->step,
                        max_move, fade_len, next && next->old_wire_out[w]);
    }
    if (empty) memset(db, 0, bytes);
    return any;
}

static void meter(RataAudioEngine* eng, int slot, int side, const float* lr, uint32_t n, float fall)
{
    float pk[2] = { 0.0f, 0.0f };
    if (!lr) {                                              /* silence */
        if (eng->env[slot][side][0] == 0.0f && eng->env[slot][side][1] == 0.0f) return;
        if (eng->env[slot][side][0] < 1e-6f && eng->env[slot][side][1] < 1e-6f) fall = 0.0f;
    }
    if (lr) peaks(lr, n, pk);
    for (int c = 0; c < 2; ++c) {
        float* e = &eng->env[slot][side][c];
        *e *= fall;
        if (pk[c] > *e) *e = pk[c];
        eng->lv_peak[slot][side][c] = fbits(*e);
    }
    eng->clip[slot] = pk[0] >= 0.9999f || pk[1] >= 0.9999f;
    if (eng->clip[slot]) InterlockedIncrement(&eng->lv_clip[slot][side]);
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

static RataProcCtx proc_ctx(RataAudioEngine* eng, Helper* me, const Graph* g, const GNode* n, const float* sc)
{
    const int       i  = n->slot;
    const RataNode* nd = n->nd;
    RataProcCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.sr      = g->sr;
    ctx.rev     = g->rev;
    ctx.dry_tmp = me->dry_tmp;
    ctx.sc      = sc;
    if (rata_node_has_notes(nd)) {
        ctx.seq = n->seq ? n->seq->seq : NULL;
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
    return ctx;
}

/* What has come out of a processor is looked at */
static void proc_done(RataAudioEngine* eng, const Graph* g, const GNode* n, const float* sc)
{
    const int       i  = n->slot;
    const RataNode* nd = n->nd;
    float*          buf = buf_of(eng, g, i, false);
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

#define QUIET_LEVEL 1e-7f        /* -140 dB */
#define QUIET_S     7.0f         /* longer than any gap in a tail (5 s between two echoes) */
#define PROBE       512u         /* blocks: a sleeping processor runs one of them, in case its settings make sound of nothing now */

static void so_lock(StreamObj* o)   { while (InterlockedExchange(&o->lock, 1)) YieldProcessor(); }
static void so_unlock(StreamObj* o) { InterlockedExchange(&o->lock, 0); }

/* Both buffers of a capture, whoever else uses it */
static void capture_read(const RataAudioEngine* eng, const GNode* n, float* live, float* deep, uint32_t step, int64_t now)
{
    StreamObj* o = n->so;
    if (n->so_n < 2) { rata_wa_pull(o->s, live, deep, step, now); return; }
    so_lock(o);
    if (o->block != eng->block_no) {
        o->block = eng->block_no;
        rata_wa_pull(o->s, n->so_live ? o->live : NULL, n->so_deep ? o->deep : NULL, step, now);
    }
    so_unlock(o);
    if (live) memcpy(live, o->live, (size_t)step * 2u * sizeof(float));
    if (deep) memcpy(deep, o->deep, (size_t)step * 2u * sizeof(float));
}

static void output_write(const RataAudioEngine* eng, const GNode* n, const float* lr, bool zero, uint32_t step, int64_t now)
{
    StreamObj* o = n->so;
    rata_wa_happened(o->s, (double)n->age / (double)lget(&eng->cur_sr));
    if (n->so_n < 2) { rata_wa_push(o->s, lr, step, now); return; }
    so_lock(o);
    if (o->block != eng->block_no) {
        o->block = eng->block_no;
        o->left  = n->so_n;
        memset(o->live, 0, (size_t)step * 2u * sizeof(float));
    }
    for (uint32_t i = 0; i < step * 2u && !zero; ++i) o->live[i] += lr[i];
    if (--o->left == 0) rata_wa_push(o->s, o->live, step, now);
    so_unlock(o);
}

#define WARM_MAX_S  10.0f        /* a processor is ready to take over when it gives the same as its twin, or after this */
#define WARM_FADE   2048u

/* How far two blocks are from being the same: largest difference, and level of b */
static float block_diff(const float* a, const float* b, uint32_t step, float* level)
{
    float d = 0.0f, m = 0.0f;
    for (uint32_t i = 0; i < step * 2u; ++i) {
        float x = fabsf(a[i] - b[i]), y = fabsf(b[i]);
        if (x > d) d = x;
        if (y > m) m = y;
    }
    *level = m;
    return d;
}

/* A processor starts to work again: its tail and what its wires held are from another time */
static void wake_proc(RataAudioEngine* eng, const Graph* g, const GNode* n)
{
    rata_proc_restart(&eng->dsp[n->slot]);
    eng->quiet[n->slot] = eng->warm[n->slot] = eng->ran[n->slot] = 0u;
    for (int w = n->w0; w < n->w0 + n->wn; ++w) {
        WireRt* r = g->wires[w].rt;
        if (r) { memset(r->ring, 0, r->len * sizeof(float)); r->quiet = 0u; r->fill = r->len; }
    }
}

/* Whether the block of processor n is the one its twin has given */
static bool twin_gives(RataAudioEngine* eng, const Graph* g, const GNode* n)
{
    const int s = n->slot, l = n->twin >= 0 ? g->nodes[n->twin].slot : -1;
    uint8_t*  m = &eng->mode[s];
    const bool even = l >= 0 && !n->idle && eng->g0[l] == eng->g0[s] && eng->g1[l] == eng->g1[s];
    if (*m == RUN_OWN && even && !n->own && eng->ran[s] == 0u && eng->ran[l] == 1u) *m = RUN_FOLLOW;   /* they start together */
    if (*m == RUN_FOLLOW && even && !n->own) {
        eng->from[s] = (uint16_t)l;
        eng->zero[s] = eng->zero[l];
        for (int c = 0; c < 2; ++c) eng->lv_peak[s][0][c] = fbits(eng->env[s][0][c] = eng->env[l][0][c]);
        if (eng->clip[l]) InterlockedIncrement(&eng->lv_clip[s][0]);
        eng->dsp[s].comp_gr_db = eng->dsp[l].comp_gr_db;
        eng->dsp[s].lim_gr_db  = eng->dsp[l].lim_gr_db;
        eng->dsp[s].dyn_in_db  = eng->dsp[l].dyn_in_db;
        eng->dorm[s]           = eng->dorm[l];
        return true;
    }
    if (*m == RUN_FOLLOW || (*m == RUN_IDLE && !n->idle)) {
        wake_proc(eng, g, n);
        if (*m == RUN_FOLLOW && even) *m = RUN_WARM;
        else { *m = RUN_OWN; eng->gain[s] = eng->g0[s] = eng->g1[s] = 0.0f; }                          /* fades in */
    }
    if (*m == RUN_WARM && !even) *m = RUN_OWN;
    return false;
}

/* After processor n has worked: which of the two is heard, and whether they give the same now */
static void twin_compare(RataAudioEngine* eng, const Graph* g, const GNode* n, float* buf, uint32_t step)
{
    const int s = n->slot, l = n->twin >= 0 ? g->nodes[n->twin].slot : -1;
    uint8_t*  m = &eng->mode[s];
    if (l < 0 || (*m == RUN_OWN && n->own) || eng->g0[s] != 1.0f || eng->g0[l] != 1.0f || eng->g1[l] != 1.0f) { if (*m == RUN_WARM) *m = RUN_OWN; eng->warm[s] = 0u; return; }
    const float* tw = buf_of(eng, g, l, false);
    float level, d = block_diff(buf, tw, step, &level);
    const bool same = d <= 1e-5f * level + 1e-7f;
    if (*m == RUN_OWN) {
        if (!same) eng->warm[s] = 0u;
        else if (level > 1e-4f && (eng->warm[s] += step) > g->sr) *m = RUN_FOLLOW;
        return;
    }
    const uint32_t end = (uint32_t)(WARM_MAX_S * (float)g->sr), at = eng->warm[s];
    eng->warm[s] = at + step;
    if (at >= end) {
        for (uint32_t f = 0; f < step; ++f) {
            float k = (float)(at - end + f) / (float)WARM_FADE;
            if (k >= 1.0f) break;
            for (uint32_t c = 0; c < 2u; ++c) { float* v = &buf[f * 2u + c]; *v = tw[f * 2u + c] + k * (*v - tw[f * 2u + c]); }
        }
        if (at - end + step >= WARM_FADE) { *m = RUN_OWN; eng->warm[s] = 0u; }
        return;
    }
    if (same && level > 1e-4f && at > g->sr / 2u) { *m = RUN_OWN; eng->warm[s] = 0u; return; }
    memcpy(buf, tw, (size_t)step * 2u * sizeof(float));
}

static bool nothing_comes(const RataAudioEngine* eng, const Graph* g, const GNode* n)
{
    if (n->kind == RATA_NODE_BUS) return n->bus < 0 || g->bus[n->bus]->from_zero[n->pair];
    if (eng->mode[n->slot] == RUN_FOLLOW && n->twin >= 0) return eng->dorm[g->nodes[n->twin].slot] != 0u;
    for (int w = n->w0; w < n->w0 + n->wn; ++w) if (!((eng->zero[g->nodes[g->wires[w].src].slot] >> (g->wires[w].deep ? 1 : 0)) & 1u)) return false;
    return true;
}

/* This block is as the last one if nothing comes; now and then it looks anyway */
static bool sleeps_on(const RataAudioEngine* eng, const Graph* g, const GNode* n, bool changing)
{
    (void)g;
    return eng->dorm[n->slot] && !changing && !eng->tap[n->slot] && (eng->block_no + (uint32_t)n->slot * 37u) % PROBE != 0u;
}

/* After a block of silence: whether the next ones will be the same until something comes */
static bool is_dormant(const RataAudioEngine* eng, const Graph* g, const GNode* n)
{
    const int s = n->slot;
    if ((n->kind != RATA_NODE_AUDIO_PROC && n->kind != RATA_NODE_BUS) || eng->env[s][0][0] != 0.0f || eng->env[s][0][1] != 0.0f || eng->g0[s] != eng->g1[s] || !(g->snap->perf & RATA_PERF_SLEEP)) return false;
    if (n->kind == RATA_NODE_BUS) return true;
    if (!n->idle && (!n->sleeps || eng->mode[s] != RUN_OWN || n->fold1 >= 0 || eng->quiet[s] < (uint32_t)(QUIET_S * (float)g->sr))) return false;
    for (int w = n->w0; w < n->w0 + n->wn; ++w) if (g->wires[w].rt && g->wires[w].rt->quiet < g->wires[w].rt->len) return false;
    return true;
}

/* The end of every node: level, meter, and for an Output the device */
static void node_end(RataAudioEngine* eng, int i, bool zero)
{
    const Crew*  c = &eng->crew;
    const GNode* n = &c->g->nodes[i];
    const int    s = n->slot;
    float*       buf = buf_of(eng, c->g, s, false);
    zero = zero || (eng->g0[s] == 0.0f && eng->g1[s] == 0.0f);
    apply_gain(buf, c->g->step, eng->g0[s], eng->g1[s]);
    eng->zero[s] = zero ? 1u : 0u;
    eng->dorm[s] = zero && is_dormant(eng, c->g, n);
    if (eng->metered[s] != eng->block_no) meter(eng, s, 0, zero ? NULL : buf, c->g->step, c->fall);
    if (n->kind == RATA_NODE_OUTPUT && n->so) output_write(eng, n, buf, zero, c->g->step, c->now);
}

/* After a processor has worked; zero: nothing came in */
static void proc_end(RataAudioEngine* eng, int i, const float* sc, bool zero)
{
    const Graph* g = eng->crew.g;
    const GNode* n = &g->nodes[i];
    const int    s = n->slot;
    float*       buf = buf_of(eng, g, s, false);
    proc_done(eng, g, n, sc);
    if (n->twin >= 0 || eng->mode[s] == RUN_WARM) twin_compare(eng, g, n, buf, g->step);
    if (!zero || !n->sleeps) {
        zero = false;
        eng->quiet[s] = 0u;
    } else {
        float m[2];
        peaks(buf, g->step, m);
        zero = m[0] < QUIET_LEVEL && m[1] < QUIET_LEVEL;
        if (!zero) eng->quiet[s] = 0u;
        else if (eng->quiet[s] < UINT32_MAX / 2u) eng->quiet[s] += g->step;
        if (zero) memset(buf, 0, (size_t)g->step * 2u * sizeof(float));
    }
    node_end(eng, i, zero);
}

#define FOLD_S 0.5f              /* smoothed settings have arrived by then */

/* It and the faders behind it are at what they are set to */
static bool at_rest(const RataAudioEngine* eng, const Graph* g, const GNode* n, uint32_t wait)
{
    for (;; n = &g->nodes[n->via]) {
        const int s = n->slot;
        if (eng->still[s] < wait || eng->gain[s] != 1.0f || eng->dsp[s].on_fade < 1.0f) return false;
        if (n->via < 0) return true;
    }
}

/* Its meter and those of the faders behind it, from what comes in: what comes out is mixed with the sound of others */
static void fold_meters(RataAudioEngine* eng, const Graph* g, const GNode* n, const float* in, bool zero)
{
    float pk[2] = { 0.0f, 0.0f };
    if (!zero) peaks(in, g->step, pk);
    for (;; n = &g->nodes[n->via]) {
        pk[0] *= fabsf(n->lv[0]);
        pk[1] *= fabsf(n->lv[1]);
        if (eng->metered[n->slot] != eng->block_no) meter(eng, n->slot, 0, zero ? NULL : pk, 1u, eng->crew.fall);   /* who comes before it knows better */
        eng->metered[n->slot] = eng->block_no;
        if (n->via < 0) return;
    }
}

/* The sound of a folded filter goes to the one it is folded into, that of those folded into this one comes */
static bool fold_sound(RataAudioEngine* eng, const Graph* g, const GNode* n, float* buf, bool zero)
{
    const int      s = n->slot;
    const uint32_t step = g->step, wait = (uint32_t)(FOLD_S * (float)g->sr);
    if (eng->still[s] < UINT32_MAX / 2u) eng->still[s] += step;
    if (n->fold >= 0) {
        if (eng->g0[s] != 1.0f || !at_rest(eng, g, n, wait) || !at_rest(eng, g, &g->nodes[n->fold], wait)) return zero;
        eng->fold_zero[s] = zero;
        fold_meters(eng, g, n, buf, zero);
        if (!zero) {
            float* keep = buf_of(eng, g, s, true);
            for (uint32_t f = 0; f < step; ++f) {
                keep[f * 2u]      = buf[f * 2u] * n->fold_g[0];
                keep[f * 2u + 1u] = buf[f * 2u + 1u] * n->fold_g[1];
            }
            memset(buf, 0, (size_t)step * 2u * sizeof(float));
        }
        eng->folded[s] = eng->block_no;
        return true;
    }
    bool mine = true;
    for (int k = n->fold1; k >= 0; k = g->nodes[k].fold1) {
        const int f = g->nodes[k].slot;
        if (eng->folded[f] != eng->block_no) continue;
        if (mine) { fold_meters(eng, g, n, buf, zero); mine = false; }
        if (eng->fold_zero[f]) continue;
        const float* in = buf_of(eng, g, f, true);
        for (uint32_t q = 0; q < step * 2u; ++q) buf[q] += in[q];
        zero = false;
    }
    return zero;
}

/* Everything of a node but what encoders and buses do with it (that is for one thread), and but what a
   processor does with the sound: true when that is missing, and proc_end after it. *quiet: nothing came in. */
static bool node_begin(RataAudioEngine* eng, int i, float* sc_buf, bool* quiet)
{
    const Crew*     c  = &eng->crew;
    const Graph*    g  = c->g;
    const GNode*    n  = &g->nodes[i];
    const uint32_t  step  = g->step;
    const size_t    bytes = (size_t)step * 2u * sizeof(float);
    const int       s  = n->slot;
    float*          buf = buf_of(eng, g, s, false);
    bool            zero = false;
    if (sleeps_on(eng, g, n, c->next != NULL) && nothing_comes(eng, g, n)) return false;
    eng->dorm[s] = 0u;
    eng->g0[s] = eng->gain[s];
    eng->g1[s] = eng->gain[s] = ramp_to(eng->gain[s], n->muted || (c->next && c->next->old_node_out[i]) ? 0.0f : 1.0f, c->max_move);
    if (n->kind == RATA_NODE_AUDIO_PROC && twin_gives(eng, g, n)) return false;
    eng->from[s] = (uint16_t)s;
    const float g0 = eng->g0[s], g1 = eng->g1[s];
    const bool  off = g0 == 0.0f && g1 == 0.0f;

    switch (n->kind) {
    case RATA_NODE_INPUT:
    case RATA_NODE_LOOPBACK:
    case RATA_NODE_APP: {
        float* deep = buf_of(eng, g, s, true);
        if (n->so) capture_read(eng, n, n->use_live ? buf : NULL, n->use_deep ? deep : NULL, step, c->now);   /* muted too: it stays in step with the device */
        else if (n->use_deep) memset(deep, 0, bytes);
        if (!n->so || !n->use_live) memset(buf, 0, bytes);
        if (n->use_deep) {
            apply_gain(deep, step, g0, g1);
            zero = off || !n->so || is_zero(deep, step);
            if (!n->use_live) {                                 /* for the meter; the gain is already in it */
                if (!zero) memcpy(buf, deep, bytes);
                eng->zero[s] = zero ? 3u : 0u;
                meter(eng, s, 0, zero ? NULL : buf, step, c->fall);
                return false;
            }
        }
        const uint8_t dz = zero ? 2u : 0u;
        apply_gain(buf, step, g0, g1);
        zero = off || !n->so || is_zero(buf, step);
        eng->zero[s] = (uint8_t)(dz | (zero ? 1u : 0u));
        meter(eng, s, 0, zero ? NULL : buf, step, c->fall);
        return false;
    }
    case RATA_NODE_BUS:
        if (n->bus < 0) { memset(buf, 0, bytes); zero = true; break; }
        zero = g->bus[n->bus]->from_zero[n->pair] != 0u;
        if (zero) { memset(buf, 0, bytes); break; }
        memcpy(buf, g->bus[n->bus]->from[n->pair], bytes);
        if (g->snap->buses[n->bus].ch_from == 1u) for (uint32_t f = 0; f < step; ++f) buf[f * 2u + 1u] = buf[f * 2u];
        break;
    default:
        if (n->sc) memset(sc_buf, 0, bytes);
        zero = !sum_wires(eng, g, n, c->next, buf, sc_buf, c->max_move, c->fade_len);
        if (n->kind != RATA_NODE_AUDIO_PROC || off) break;
        if (n->idle) { eng->mode[s] = RUN_IDLE; break; }
        zero = fold_sound(eng, g, n, buf, zero);
        if (eng->ran[s] != UINT32_MAX) eng->ran[s]++;
        if (zero && n->sleeps && (g->snap->perf & RATA_PERF_SLEEP) && eng->mode[s] == RUN_OWN && !eng->tap[s] && eng->quiet[s] >= (uint32_t)(QUIET_S * (float)g->sr) &&
            (eng->block_no + (uint32_t)s * 37u) % PROBE != 0u) break;
        *quiet = zero;
        return true;
    }
    node_end(eng, i, zero);
    return false;
}

static void run_unit(RataAudioEngine* eng, Helper* me, int u)
{
    const Graph* g = eng->crew.g;
    const int    a = g->unit0[u], count = g->unit0[u + 1] - a;
    if (count == 1) {
        const int    i = g->unit[a];
        const GNode* n = &g->nodes[i];
        const float* sc = n->sc ? me->sc_buf[0] : NULL;
        bool zero;
        if (!node_begin(eng, i, me->sc_buf[0], &zero)) return;
        RataProcCtx ctx = proc_ctx(eng, me, g, n, sc);
        rata_proc_process(&eng->dsp[n->slot], n->nd, buf_of(eng, g, n->slot, false), g->step, &ctx);
        proc_end(eng, i, sc, zero);
        return;
    }
    RataProcState*  d[RATA_FX_LANES];
    const RataNode* nd[RATA_FX_LANES];
    float*          lr[RATA_FX_LANES];
    RataProcCtx     ctx[RATA_FX_LANES];
    int             who[RATA_FX_LANES], k = 0;
    bool            zero[RATA_FX_LANES];
    for (int q = 0; q < count; ++q) {
        const int    i = g->unit[a + q];
        const GNode* n = &g->nodes[i];
        if (!node_begin(eng, i, me->sc_buf[k], &zero[k])) continue;
        who[k] = i;
        d[k]   = &eng->dsp[n->slot];
        nd[k]  = n->nd;
        lr[k]  = buf_of(eng, g, n->slot, false);
        ctx[k] = proc_ctx(eng, me, g, n, n->sc ? me->sc_buf[k] : NULL);
        k++;
    }
    if (k == 0) return;
    rata_proc_many(d, nd, lr, ctx, k, g->step);
    for (int q = 0; q < k; ++q) proc_end(eng, who[q], ctx[q].sc, zero[q]);
}

static void crew_push(Crew* c, int i)
{
    LONG t = InterlockedIncrement(&c->tail) - 1;
    InterlockedExchange(&c->queue[t], i + 1);
}

/* Takes nodes until all are done. `head` carries the number of the block: whoever took a node is in
   that block, and it does not end before that node does, so a helper that comes late or falls asleep
   in here holds nothing back. A helper that finds nothing for a while leaves: what is left is one
   chain and the one in it goes on alone. */
static void crew_work(RataAudioEngine* eng, Helper* me)
{
    Crew*    c = &eng->crew;
    uint32_t idle = 0u;
    while (lget(&c->left_n) > 0) {
        LONG64 h  = InterlockedCompareExchange64(&c->head, 0, 0);
        LONG   at = (LONG)(h & 0xFFFFFFFF);
        if (at >= lget(&c->tail) || InterlockedCompareExchange64(&c->head, h + 1, h) != h) {
            YieldProcessor();
            if (++idle > 400u && me->no > 0) return;
            continue;
        }
        LONG i;
        while ((i = lget(&c->queue[at])) == 0) YieldProcessor();
        const Graph* g  = c->g;
        int64_t      t0 = now_hns();
        idle = 0u;
        int  some = 0;                                      /* nodes that cost less than handing them over */
        LONG done = 0;
        for (--i; i >= 0; ) {
            run_unit(eng, me, (int)i);
            done++;
            int go = -1;
            for (int k = g->next0[i]; k < g->next0[i + 1]; ++k) {
                int d = g->next[k];
                if (InterlockedDecrement(&c->left[d]) > 0) continue;
                const GNode* n = &g->nodes[g->unit[g->unit0[d]]];
                if (n->kind != RATA_NODE_AUDIO_PROC || n->idle || (n->twin >= 0 && !n->own && eng->mode[n->slot] == RUN_FOLLOW)) me->some[some++] = (uint16_t)d;
                else if (go < 0) go = d;
                else             crew_push(c, d);
            }
            i = go >= 0 ? go : some > 0 ? me->some[--some] : -1;
        }
        InterlockedExchangeAdd64(&c->busy, now_hns() - t0);
        InterlockedExchangeAdd(&c->left_n, -done);
    }
}

static DWORD WINAPI helper_proc(LPVOID param)
{
    Helper* me = (Helper*)param;
    Crew*   c  = &me->eng->crew;
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    DWORD   task_idx = 0;
    HANDLE  avrt = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_idx);
    unsigned int fp = 0;
    _controlfp_s(&fp, _DN_FLUSH, _MCW_DN);
    while (WaitForSingleObject(me->go, INFINITE) == WAIT_OBJECT_0 && !lget(&c->stop)) crew_work(me->eng, me);
    if (avrt) AvRevertMmThreadCharacteristics(avrt);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

static void crew_start(RataAudioEngine* eng)                 /* audio thread */
{
    Crew* c = &eng->crew;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    c->cpus  = (int)si.dwNumberOfProcessors;
    int want = c->cpus - 1;                                  /* one is left for the rest */
    if (want > CREW_MAX) want = CREW_MAX;
    if (want < 1) want = 1;
    for (int i = 0; i < want; ++i) {
        Helper* h = (Helper*)calloc(1, sizeof(*h));
        if (!h) break;
        h->eng = eng;
        h->no  = i;
        if (i > 0) {
            h->go = CreateEventW(NULL, FALSE, FALSE, NULL);
            h->th = h->go ? CreateThread(NULL, 0, helper_proc, h, 0, NULL) : NULL;
            if (!h->th) { if (h->go) CloseHandle(h->go); free(h); break; }
        }
        c->h[c->n++] = h;
    }
    c->use = 1;
}

static void crew_end(RataAudioEngine* eng)
{
    Crew* c = &eng->crew;
    InterlockedExchange(&c->stop, 1);
    for (int i = 0; i < c->n; ++i) {
        Helper* h = c->h[i];
        if (h->th) {
            SetEvent(h->go);
            WaitForSingleObject(h->th, INFINITE);
            CloseHandle(h->th);
            CloseHandle(h->go);
        }
        free(h);
        c->h[i] = NULL;
    }
    c->n = 0;
}

/* Runs every node of the graph, each after the ones it hears */
static void crew_run(RataAudioEngine* eng)
{
    Crew*        c = &eng->crew;
    const Graph* g = c->g;
    const float  dur = (float)g->step / (float)g->sr;
    int64_t      t0 = now_hns(), sum;
    /* What sleeps and gets nothing from anyone who is awake is not handed out at all */
    int up = 0;
    memset(c->off, 0, (size_t)g->n_unit);
    for (int u = 0; u < g->n_unit; ++u) {
        bool off = c->off[u] == 0u;
        for (int k = g->unit0[u]; k < g->unit0[u + 1] && off; ++k) {
            const GNode* n = &g->nodes[g->unit[k]];
            off = sleeps_on(eng, g, n, c->next != NULL) && nothing_comes(eng, g, n);
        }
        c->off[u] = off ? 1u : 0u;
        if (off) continue;
        up++;
        for (int k = g->next0[u]; k < g->next0[u + 1]; ++k) c->off[g->next[k]] = 2u;      /* who hears it has to be awake */
    }
    if (up == 0) { c->work *= 0.99f; return; }
    /* What several take together is also what they cost each other: now and then one shows what it takes alone */
    const bool alone = c->use > 1 && c->work < 0.6f && ++c->since >= 500u;
    if (alone) c->since = 0u;
    if (c->use <= 1 || g->serial || alone) {
        for (int k = 0; k < g->n_unit; ++k) if (!c->off[k]) run_unit(eng, c->h[0], k);
        sum = now_hns() - t0;
    } else {
        /* Nobody takes a node before tail says there is one: the last block left head at its tail */
        LONG64 block = ((c->head >> 32) + 1) << 32;
        InterlockedExchange(&c->tail, 0);
        InterlockedExchange64(&c->head, block);
        for (int i = 0; i < g->n_unit; ++i) { c->left[i] = g->n_in[i]; c->queue[i] = 0; }
        for (int i = 0; i < g->n_unit; ++i) for (int k = g->next0[i]; c->off[i] && k < g->next0[i + 1]; ++k) c->left[g->next[k]]--;
        c->busy = 0;
        InterlockedExchange(&c->left_n, up);
        int first = 0;                                       /* all found before the first is handed out: from then on the crew changes left */
        for (int k = 0; k < g->n_unit; ++k) if (!c->off[k] && c->left[k] == 0) c->first[first++] = (uint16_t)k;
        for (int k = 0; k < first; ++k) crew_push(c, c->first[k]);
        for (int i = 1; i < c->use; ++i) SetEvent(c->h[i]->go);
        crew_work(eng, c->h[0]);
        sum = c->busy;
    }
    /* One thread is enough up to two fifths of the time (waking another costs more than it saves). From there on as many as it takes for each to
       work less than half of it, so what comes with a change of load still fits. */
    float w = (float)sum * 1e-7f / dur;
    if (alone && w < 0.35f) { c->work = w; c->use = 1; }
    c->work += (w > c->work ? dur / (0.02f + dur) : dur / (2.0f + dur)) * (w - c->work);
    int need = c->work < (c->use > 1 ? 0.25f : 0.4f) ? 1 : 2 + (int)(c->work / 0.4f);
    int most = g->snap->cores ? (int)g->snap->cores : (c->cpus + 1) / 2;    /* the rest of the computer has to go on */
    if (most > c->n) most = c->n;
    c->use = need < most ? need : most;
}

/* What the programs of a bus have sent, mixed */
static void bus_read(BusObj* o, const RataBus* bus, uint32_t step, uint32_t sr)
{
    bool     had[ENG_PAIRS] = { false };
    LONG     level = 0, us = 0;
    uint32_t pairs = (clamp_u32(bus->ch_from, 1u, RATA_SHM_CH) + 1u) / 2u;
    memset(o->to_any, 0, sizeof(o->to_any));
    memset(o->from_zero, 1, sizeof(o->from_zero));
    for (uint32_t k = 0; k < RATA_SHM_CLIENTS; ++k) {
        RataShmClient* c  = &o->p->client[k];
        RataShmReader* rd = &o->rd[k];
        LONG           token = rata_shm_get(&c->token);
        const bool     on = rata_shm_client_on(c);
        if (token != o->token[k]) {                             /* every start has its own: learn the margin afresh */
            o->token[k] = token;
            rata_shm_restart(rd);
            rd->margin_us = 0u;
            if (token) { InterlockedExchange(&rd->gaps, 0); InterlockedExchange(&rd->level, 0); }
        }
        if (!on && !rd->armed) continue;
        RataShmPlan plan = { step, 0u, 0u, 0u, 0u };            /* it stopped, which is not a dropout: what was left fades out */
        const LONG  rate = on ? rata_shm_get(&c->rate) : 0;
        uint32_t    ch   = clamp_u32((uint32_t)rata_shm_get(&c->ch), 0u, RATA_SHM_CH);
        if (rate >= 8000) {
            uint32_t hb = clamp_u32((uint32_t)rata_shm_get(&c->block), 1u, 2048u);
            plan = rata_shm_plan(rd, &c->wp, step, (uint32_t)((uint64_t)hb * sr / (uint32_t)rate) + 1u, sr);
            LONG lv = rata_shm_get(&rd->level), half = (LONG)(500000.0 * (double)hb / (double)rate);
            if (ch > 0u && lv > level) level = lv;
            if (ch > 0u && half > us) us = half;
        } else {
            rata_shm_restart(rd);
            ch = RATA_SHM_CH;
        }
        if (ch > 2u * pairs) ch = 2u * pairs;
        if (ch > bus->ch_from) ch = bus->ch_from;
        const float* ring = o->m.fr + (size_t)k * RATA_SHM_CH * RATA_SHM_RING;
        for (uint32_t i = 0; i < ch; ++i) {
            const uint32_t q = i >> 1;
            if (!had[q]) {
                if (plan.k == 0u && rd->last[i] == 0.0f) continue;
                memset(o->from[q], 0, (size_t)step * 2u * sizeof(float));
                had[q] = true;
            }
            if (rata_shm_take(rd, &plan, i, ring + (size_t)i * RATA_SHM_RING, &o->from[q][i & 1u], 2u, true)) o->from_zero[q] = 0u;
        }
    }
    InterlockedExchange(&o->level, level);
    InterlockedExchange(&o->host_us, us);
}

static void bus_write(BusObj* o, const RataBus* bus, uint32_t step)
{
    const uint32_t ch = clamp_u32(bus->ch_to, 1u, RATA_SHM_CH), w = (uint32_t)rata_shm_get(&o->p->to_wp);
    if (ch > o->top) o->top = ch;
    for (uint32_t i = 0; i < o->top; ++i) {                     /* also those it had before: programs may still read them */
        const bool any = i < ch && o->to_any[i >> 1];
        if (!any && o->to_quiet[i] >= RATA_SHM_RING) continue;
        o->to_quiet[i] = any ? 0u : o->to_quiet[i] + step;
        rata_shm_put(o->m.to + (size_t)i * RATA_SHM_RING, w, any ? &o->to[i >> 1][i & 1u] : NULL, 2u, step);
    }
    InterlockedExchange(&o->p->to_wp, (LONG)(w + step));
    InterlockedExchange(&o->p->rata_hb_tick, (LONG)GetTickCount());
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

    for (int b = 0; b < rata_top.buses; ++b) if (g->bus[b]) bus_read(g->bus[b], &g->snap->buses[b], step, g->sr);
    Crew* c = &eng->crew;
    c->g        = g;
    c->next     = next;
    c->max_move = max_move;
    c->fall     = fall;
    c->fade_len = fade_len;
    c->now      = now;
    if (++eng->block_no == 0u) eng->block_no = 1u;
    crew_run(eng);
    for (int i = 0; next && i < g->n; ++i) if (next->old_node_out[i] && eng->g1[g->nodes[i].slot] > 0.0f) silent = false;

    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        const int    s = n->slot;
        if (n->kind != RATA_NODE_AUDIO_ENC) continue;
        rata_export_push_audio(s, buf_of(eng, g, s, false), step, g->sr, n->muted && eng->g0[s] == 0.0f && eng->g1[s] == 0.0f, (uint32_t)g->rec_age);
    }

    for (int i = 0; i < g->n; ++i) {
        const GNode* n = &g->nodes[i];
        if (n->kind != RATA_NODE_BUS || n->bus < 0) continue;
        BusObj* o   = g->bus[n->bus];
        float*  tmp = eng->dry_tmp;
        if (!sum_wires(eng, g, n, next, tmp, tmp, max_move, fade_len) || (eng->g0[n->slot] == 0.0f && eng->g1[n->slot] == 0.0f)) {
            meter(eng, n->slot, 1, NULL, step, fall);
            continue;
        }
        if (g->snap->buses[n->bus].ch_to == 1u) for (uint32_t f = 0; f < step; ++f) tmp[f * 2u + 1u] = tmp[f * 2u];
        apply_gain(tmp, step, eng->g0[n->slot], eng->g1[n->slot]);
        meter(eng, n->slot, 1, tmp, step, fall);
        float* to = o->to[n->pair];
        if (!o->to_any[n->pair]) memcpy(to, tmp, bytes);
        else for (uint32_t f = 0; f < step * 2u; ++f) to[f] += tmp[f];
        o->to_any[n->pair] = 1u;
    }
    for (int b = 0; b < rata_top.buses; ++b) if (g->bus[b]) bus_write(g->bus[b], &g->snap->buses[b], step);
    rata_export_audio_step_end(step, g->sr, (uint32_t)g->rec_age);

    for (int i = 0; i < rata_top.nodes; ++i) {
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

    crew_start(eng);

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

    crew_end(eng);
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
    if (eng->node_mem) VirtualFree(eng->node_mem, 0, MEM_RELEASE);
    free(eng->deep_mem);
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
    eng->node_mem = (float*)VirtualAlloc(NULL, (size_t)ENG_SLOTS * (RATA_MAX_STEP * 2u + 32u) * sizeof(float), MEM_RESERVE, PAGE_READWRITE);   /* node_memory */
    eng->deep_mem = (float*)calloc((size_t)RATA_MAX_NODES * (RATA_MAX_STEP * 2u + 32u), sizeof(float));   /* only what is used takes memory */
    if (!eng->node_mem || !eng->deep_mem) { if (eng->node_mem) VirtualFree(eng->node_mem, 0, MEM_RELEASE); free(eng->deep_mem); free(eng); return NULL; }
    InitializeSRWLock(&eng->io_lock);
    InitializeSRWLock(&eng->bus_lock);
    eng->st        = st;
    eng->ui_open   = -1;
    eng->refs      = 1;
    eng->cur_sr    = (LONG)(st->cfg.sample_rate ? clamp_valid_sr(st->cfg.sample_rate) : RATA_DEFAULT_SR);
    eng->cur_step  = (LONG)clamp_u32(st->cfg.buffer_samples, 32u, RATA_MAX_STEP);
    eng->lat_state = (RataProcState*)calloc(1, sizeof(RataProcState));
    for (int i = 0; i < RATA_MAX_NODES; ++i) eng->ui_kind[i] = -1;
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
    bus_cards(eng);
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

void rata_audio_focus(RataAudioEngine* eng, const bool* sel, int open_node)
{
    if (!eng) return;
    bool change = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        uint8_t f = (sel[i] || i == open_node) && eng->st->nodes[i].used && eng->st->nodes[i].kind == RATA_NODE_AUDIO_PROC;
        if (f != eng->ui_focus[i]) { eng->ui_focus[i] = f; change = true; }
    }
    if (eng->ui_open != open_node) { eng->ui_open = open_node; change = change || rata_share_now(); }
    if (change) snap_send(eng);
}

void rata_audio_sync(RataAudioEngine* eng)
{
    if (!eng) return;
    if (!snap_send(eng)) {                                   /* called with nothing new: devices came or went */
        InterlockedExchange(&eng->io_poke, 1);
        SetEvent(eng->ev_io);
    }
}

bool rata_audio_node_level(RataAudioEngine* eng, int node_idx, bool to_app, float out_peak[2], uint32_t* out_clips)
{
    bool ok = slot_ok(eng, node_idx) && lget(&eng->lv_on[node_idx]);
    int  s  = to_app ? 1 : 0;
    if (out_peak) out_peak[0] = out_peak[1] = 0.0f;
    if (out_clips) *out_clips = 0u;
    for (int q = 0; ok && q < (eng->ui_wide[node_idx] ? (int)ENG_PAIRS : 1); ++q) {      /* of a wide Bus the loudest */
        const int k = pair_slot(eng, node_idx, q);
        for (int c = 0; out_peak && c < 2; ++c) { float v = bitsf(lget(&eng->lv_peak[k][s][c])); if (v > out_peak[c]) out_peak[c] = v; }
        if (out_clips) *out_clips += (uint32_t)lget(&eng->lv_clip[k][s]);
    }
    return ok;
}

void rata_audio_bus_levels(RataAudioEngine* eng, int node_idx, bool to_app, float* out_peak, int channels)
{
    const bool ok = slot_ok(eng, node_idx) && lget(&eng->lv_on[node_idx]);
    for (int c = 0; c < channels; ++c) {
        const bool has = ok && (c < 2 || eng->ui_wide[node_idx]) && c < (int)RATA_SHM_CH;
        out_peak[c] = has ? bitsf(lget(&eng->lv_peak[pair_slot(eng, node_idx, c / 2)][to_app ? 1 : 0][c & 1])) : 0.0f;
    }
}

void rata_audio_voice_off(RataAudioEngine* eng, int node, bool off)
{
    if (!slot_ok(eng, node) || eng->voice_off[node] == off) return;
    eng->voice_off[node] = off;
    snap_send(eng);
}

bool rata_audio_voice_is_off(RataAudioEngine* eng, int node) { return slot_ok(eng, node) && eng->voice_off[node]; }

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
    for (int b = 0; b < rata_top.buses; ++b) {
        BusObj* o = eng->bus_keep[b];
        if (!o || o->id != bus_id) continue;
        for (uint32_t k = 0; k < RATA_SHM_CLIENTS; ++k) {
            RataShmClient* c = &o->p->client[k];
            if (!rata_shm_client_on(c)) continue;
            RataAudioBusApp* a = &out->app[out->n_apps++];
            memcpy(a->prog, c->prog, sizeof(a->prog) - 1u);
            a->sr       = (uint32_t)rata_shm_get(&c->rate);
            a->block    = (uint32_t)rata_shm_get(&c->block);
            a->channels = (uint32_t)rata_shm_get(&c->ch);
            a->dropouts = (uint32_t)rata_shm_get(&o->rd[k].gaps);
            a->late     = (uint32_t)rata_shm_get(&c->late);
        }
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
        t->asked_ms = GetTickCount();
        if (rata_share_now()) snap_send(eng);                /* it may be one that was not needed here */
    }
    t->asked_ms = GetTickCount();
    return true;
}

void rata_audio_tap_tidy(RataAudioEngine* eng)
{
    if (!eng) return;
    const uint32_t now = GetTickCount(), clock = (uint32_t)lget(&eng->tap_clock);
    for (int i = 0; i < rata_top.nodes; ++i)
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
    if (!slot_ok(eng, node_idx) || !lget(&eng->lv_on[node_idx])) return false;
    RataProcState* d = &eng->dsp[node_idx];
    int m = (int)lget(&d->tuner_midi);
    if (out_midi)  *out_midi  = m;
    if (out_cents) *out_cents = d->tuner_cents;
    if (out_hz)    *out_hz    = d->tuner_hz;
    return (m >= 0);
}

void rata_audio_get_node_notes(RataAudioEngine* eng, int node_idx, RataNoteStatus* out)
{
    memset(out, 0, sizeof(*out));
    out->note = -1;
    if (slot_ok(eng, node_idx) && lget(&eng->lv_on[node_idx])) *out = eng->dsp[node_idx].notes;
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
    for (int i = 0; i < rata_top.nodes; i++) {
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
