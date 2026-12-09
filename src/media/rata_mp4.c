#include "media/rata_mp4.h"
#include "media/rata_hdr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOVIE_SCALE   48000u          /* ticks per second of the movie header */
#define PIECE_MIN_S   1.0             /* a piece ends at the next keyframe after this, */
#define PIECE_MAX_S   4.0             /* or without one after this, */
#define PIECE_BYTES   (64u << 20)     /* or when it holds this much */

typedef struct Buf { uint8_t* p; size_t n, cap; bool fail; } Buf;

typedef struct Smp {                  /* one frame, as the index needs it */
    uint32_t size;
    uint32_t dur;
    int32_t  cts;                     /* pts - dts */
    uint32_t key;
} Smp;

typedef struct Chunk { uint64_t at; uint32_t first, count; } Chunk;   /* frames of one piece */

typedef struct Track {
    RataMp4Track t;
    uint8_t*     cfg;
    size_t       cfg_len;
    Smp*         s;                   /* all frames so far; from `done` on not yet in the file */
    size_t       ns, caps, done;
    Chunk*       c;
    size_t       nc, capc;
    Buf          data;                /* of the frames from `done` on */
    int64_t      first_dts, last_dts;
    int64_t      shift;
    int64_t      done_dts;            /* decoding time of frame `done`, from first_dts */
    int64_t      max_pts;             /* of all frames, recording time */
    bool         any;
    uint32_t     max_cll, max_fall;
} Track;

typedef struct Piece { uint64_t end; } Piece;

struct RataMp4Writer {
    RataMFile f;
    Track     tr[RATA_MP4_MAX_TRACKS];
    int       nt;
    int       lead;                   /* track the pieces are cut by: the video, else the first */
    uint64_t  free_at;                /* 16 spare bytes: the head of the one big mdat at the end */
    bool      started;                /* the header is in the file */
    uint32_t  seq;
    Piece*    pc;                     /* ends of the pieces, for a full disk */
    size_t    npc, cappc;
    uint64_t  created;                /* seconds since 1904 */
    int64_t   end_hns;                /* length of the recording, 0 = unknown */
    Buf       box;
    bool      tc;                     /* a timecode track */
    uint32_t  tc_frame;               /* its one sample: frames since midnight */
    uint32_t  tc_num, tc_den;         /* frame rate */
    uint64_t  tc_at;                  /* where the sample is in the file */
};

/* ---- big-endian boxes in memory ---- */

static bool room(void** p, size_t* cap, size_t need, size_t el) {
    if (need <= *cap) return true;
    size_t nc = *cap ? *cap * 2u : 256u;
    while (nc < need) nc *= 2u;
    void* np = realloc(*p, nc * el);
    if (!np) return false;
    *p = np;
    *cap = nc;
    return true;
}
static void bput(Buf* b, const void* d, size_t n) {
    if (b->fail || !room((void**)&b->p, &b->cap, b->n + n, 1)) { b->fail = true; return; }
    if (n) memcpy(b->p + b->n, d, n);
    b->n += n;
}
static void b8(Buf* b, uint32_t v)  { uint8_t x = (uint8_t)v; bput(b, &x, 1); }
static void b16(Buf* b, uint32_t v) { uint8_t x[2] = { (uint8_t)(v >> 8), (uint8_t)v }; bput(b, x, 2); }
static void b32(Buf* b, uint32_t v) { uint8_t x[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; bput(b, x, 4); }
static void b64(Buf* b, uint64_t v) { b32(b, (uint32_t)(v >> 32)); b32(b, (uint32_t)v); }
static void bpad(Buf* b, int n)    { while (n-- > 0) b8(b, 0); }
static void bset32(Buf* b, size_t at, uint32_t v) {
    if (b->fail) return;
    b->p[at] = (uint8_t)(v >> 24); b->p[at + 1] = (uint8_t)(v >> 16); b->p[at + 2] = (uint8_t)(v >> 8); b->p[at + 3] = (uint8_t)v;
}
static size_t open_box(Buf* b, const char* type) { size_t at = b->n; b32(b, 0); bput(b, type, 4); return at; }
static size_t open_full(Buf* b, const char* type, uint32_t ver, uint32_t flags) {
    size_t at = open_box(b, type);
    b32(b, (ver << 24) | flags);
    return at;
}
static void close_box(Buf* b, size_t at) { bset32(b, at, (uint32_t)(b->n - at)); }

/* a / b rounded to the nearest, for times in another scale */
static uint64_t rescale(uint64_t v, uint64_t to, uint64_t from) {
    return v / from * to + (v % from * to + from / 2u) / from;
}

/* ---- header (moov), before any piece or for the finished file ---- */

static void box_matrix(Buf* b) {
    static const uint32_t m[9] = { 0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000 };
    for (int i = 0; i < 9; ++i) b32(b, m[i]);
}

static const char kVideo[4][5] = { "avc1", "hvc1", "av01", "av02" }, kConfig[4][5] = { "avcC", "hvcC", "av1C", "av2C" };

static void box_stsd(Buf* b, const Track* t) {
    size_t sd = open_full(b, "stsd", 0, 0);
    b32(b, 1);
    if (t->t.video) {
        size_t e = open_box(b, kVideo[t->t.codec]);
        bpad(b, 6); b16(b, 1);                              /* data reference */
        bpad(b, 16);
        b16(b, t->t.w); b16(b, t->t.h);
        b32(b, 0x00480000); b32(b, 0x00480000);              /* 72 dpi */
        b32(b, 0); b16(b, 1);                                /* one frame per sample */
        bpad(b, 32);                                        /* compressor name */
        b16(b, 24); b16(b, 0xFFFF);
        size_t c = open_box(b, kConfig[t->t.codec]);
        bput(b, t->cfg, t->cfg_len);
        close_box(b, c);
        c = open_box(b, "colr");                             /* primaries, transfer, matrix; 16..235 */
        bput(b, "nclx", 4);
        b16(b, t->t.transfer ? 9 : 1); b16(b, t->t.transfer ? t->t.transfer : 1); b16(b, t->t.transfer ? 9 : 1); b8(b, 0);
        close_box(b, c);
        if (t->max_cll) { c = open_box(b, "clli"); b16(b, t->max_cll); b16(b, t->max_fall); close_box(b, c); }
        if (t->t.transfer == 16) {
            /* Mastering display (SMPTE ST 2086): BT.2020 colours, D65, the project's HDR peak; green, blue, red in
               0.00002, light in 0.0001 nits */
            static const uint16_t pr[8] = { 8500, 39850, 6550, 2300, 35400, 14600, 15635, 16450 };
            c = open_box(b, "mdcv");
            for (int i = 0; i < 8; ++i) b16(b, pr[i]);
            b32(b, (uint32_t)(rata_hdr_peak() * 10000.0f + 0.5f)); b32(b, 1);
            close_box(b, c);
        }
        c = open_box(b, "pasp"); b32(b, 1); b32(b, 1); close_box(b, c);
        close_box(b, e);
    } else {
        size_t e = open_box(b, "mp4a");
        bpad(b, 6); b16(b, 1);
        bpad(b, 8);
        b16(b, t->t.channels); b16(b, 16);
        b32(b, 0);
        b32(b, t->t.timescale << 16);
        size_t c = open_full(b, "esds", 0, 0);
        uint32_t al = (uint32_t)t->cfg_len;
        b8(b, 0x03); b8(b, 3 + 2 + 13 + 2 + al + 3); b16(b, 0); b8(b, 0);      /* ES descriptor */
        b8(b, 0x04); b8(b, 13 + 2 + al); b8(b, 0x40); b8(b, 0x15);             /* AAC, audio stream */
        b8(b, 0); b16(b, 6144);
        b32(b, t->t.kbps * 1000u); b32(b, t->t.kbps * 1000u);
        b8(b, 0x05); b8(b, al); bput(b, t->cfg, t->cfg_len);
        b8(b, 0x06); b8(b, 1); b8(b, 2);
        close_box(b, c);
        close_box(b, e);
    }
    close_box(b, sd);
}

/* Sample tables of the frames already in the file */
static void box_tables(Buf* b, const Track* t) {
    size_t n = t->done;
    size_t x = open_full(b, "stts", 0, 0), at = b->n;
    uint32_t runs = 0;
    b32(b, 0);
    for (size_t i = 0; i < n;) {
        size_t k = i + 1;
        while (k < n && t->s[k].dur == t->s[i].dur) ++k;
        b32(b, (uint32_t)(k - i)); b32(b, t->s[i].dur);
        ++runs;
        i = k;
    }
    bset32(b, at, runs);
    close_box(b, x);

    bool cts = false, neg = false, all_key = true;
    for (size_t i = 0; i < n; ++i) { cts |= t->s[i].cts != 0; neg |= t->s[i].cts < 0; all_key &= t->s[i].key != 0; }
    if (cts) {
        x = open_full(b, "ctts", neg ? 1 : 0, 0);
        at = b->n;
        runs = 0;
        b32(b, 0);
        for (size_t i = 0; i < n;) {
            size_t k = i + 1;
            while (k < n && t->s[k].cts == t->s[i].cts) ++k;
            b32(b, (uint32_t)(k - i)); b32(b, (uint32_t)t->s[i].cts);
            ++runs;
            i = k;
        }
        bset32(b, at, runs);
        close_box(b, x);
    }
    if (!all_key) {
        x = open_full(b, "stss", 0, 0);
        at = b->n;
        runs = 0;
        b32(b, 0);
        for (size_t i = 0; i < n; ++i) if (t->s[i].key) { b32(b, (uint32_t)(i + 1)); ++runs; }
        bset32(b, at, runs);
        close_box(b, x);
    }
    x = open_full(b, "stsc", 0, 0);
    at = b->n;
    runs = 0;
    b32(b, 0);
    for (size_t i = 0; i < t->nc; ++i) {
        if (i && t->c[i].count == t->c[i - 1].count) continue;
        b32(b, (uint32_t)(i + 1)); b32(b, t->c[i].count); b32(b, 1);
        ++runs;
    }
    bset32(b, at, runs);
    close_box(b, x);

    x = open_full(b, "stsz", 0, 0);
    b32(b, 0); b32(b, (uint32_t)n);
    for (size_t i = 0; i < n; ++i) b32(b, t->s[i].size);
    close_box(b, x);

    bool big = t->nc && t->c[t->nc - 1].at > 0xFFFFFFFFull;
    x = open_full(b, big ? "co64" : "stco", 0, 0);
    b32(b, (uint32_t)t->nc);
    for (size_t i = 0; i < t->nc; ++i) { if (big) b64(b, t->c[i].at); else b32(b, (uint32_t)t->c[i].at); }
    close_box(b, x);
}

/* Length of what the track shows, in movie ticks */
static uint64_t shown(const Track* t, uint64_t media, int64_t start) {
    int64_t d = (int64_t)media - start;
    return d > 0 ? rescale((uint64_t)d, MOVIE_SCALE, t->t.timescale) : 0u;
}

static void box_moov(RataMp4Writer* w, bool final) {
    Buf* b = &w->box;
    b->n = 0;
    uint64_t media[RATA_MP4_MAX_TRACKS], show[RATA_MP4_MAX_TRACKS], longest = 0;
    int64_t  start[RATA_MP4_MAX_TRACKS];
    for (int i = 0; i < w->nt; ++i) {
        Track* t = &w->tr[i];
        media[i] = final ? (uint64_t)t->done_dts : 0u;
        start[i] = t->any ? -t->first_dts : 0;     /* media time of recording time 0 */
        show[i]  = shown(t, media[i], start[i]);
        if (!t->t.video && w->end_hns > 0) {                 /* without what filled the last AAC frame */
            uint64_t end = rescale((uint64_t)w->end_hns, MOVIE_SCALE, 10000000u);
            if (show[i] > end) show[i] = end;
        }        if (show[i] > longest) longest = show[i];
    }
    size_t mv = open_box(b, "moov");
    bool v1 = longest > 0xFFFFFFFFull;
    size_t x = open_full(b, "mvhd", v1, 0);
    if (v1) { b64(b, w->created); b64(b, w->created); } else { b32(b, (uint32_t)w->created); b32(b, (uint32_t)w->created); }
    b32(b, MOVIE_SCALE);
    if (v1) b64(b, longest); else b32(b, (uint32_t)longest);
    b32(b, 0x10000); b16(b, 0x100); bpad(b, 10);
    box_matrix(b);
    bpad(b, 24);
    const bool tc = final && w->tc && w->tr[w->lead].t.video && w->tr[w->lead].done;
    b32(b, (uint32_t)w->nt + (tc ? 2u : 1u));
    close_box(b, x);

    bool first_audio = true, first_video = true;
    for (int i = 0; i < w->nt; ++i) {
        Track* t = &w->tr[i];
        bool on = t->t.video ? first_video : first_audio;    /* players start with the first of each kind */
        if (t->t.video) first_video = false; else first_audio = false;
        if (!t->cfg_len || (final && !t->done)) continue;    /* nothing arrived */
        size_t tk = open_box(b, "trak");
        v1 = show[i] > 0xFFFFFFFFull;
        x = open_full(b, "tkhd", v1, on ? 7 : 6);
        if (v1) { b64(b, w->created); b64(b, w->created); } else { b32(b, (uint32_t)w->created); b32(b, (uint32_t)w->created); }
        b32(b, (uint32_t)i + 1u); b32(b, 0);
        if (v1) b64(b, show[i]); else b32(b, (uint32_t)show[i]);
        bpad(b, 8);
        b16(b, 0); b16(b, t->t.video ? 0 : 1);               /* layer; audio tracks are alternatives */
        b16(b, t->t.video ? 0 : 0x100); b16(b, 0);
        box_matrix(b);
        b32(b, t->t.video ? t->t.w << 16 : 0); b32(b, t->t.video ? t->t.h << 16 : 0);
        close_box(b, x);
        if (tc && i == w->lead) {                            /* the video's time code */
            size_t tr = open_box(b, "tref");
            x = open_box(b, "tmcd"); b32(b, (uint32_t)w->nt + 1u); close_box(b, x);
            close_box(b, tr);
        }

        /* Edit list: where recording time 0 is in the track (a file cut inside an AAC frame).
           Windows' AAC encoder needs no entry for its delay: frame n decodes to samples n * 1024
           on (measured). */
        size_t ed = open_box(b, "edts");
        int64_t gap = start[i] < 0 ? -start[i] : 0;          /* the track starts later than the recording */
        uint64_t gap_mv = rescale((uint64_t)gap, MOVIE_SCALE, t->t.timescale);
        v1 = show[i] > 0xFFFFFFFFull || start[i] > 0x7FFFFFFF;
        x = open_full(b, "elst", v1, 0);
        b32(b, gap_mv ? 2 : 1);
        if (gap_mv) {
            if (v1) { b64(b, gap_mv); b64(b, UINT64_MAX); } else { b32(b, (uint32_t)gap_mv); b32(b, 0xFFFFFFFFu); }
            b32(b, 0x10000);
        }
        uint64_t sh = show[i] - (final && show[i] > gap_mv ? gap_mv : 0u);
        if (v1) { b64(b, sh); b64(b, (uint64_t)(start[i] > 0 ? start[i] : 0)); }
        else    { b32(b, (uint32_t)sh); b32(b, (uint32_t)(start[i] > 0 ? start[i] : 0)); }
        b32(b, 0x10000);
        close_box(b, x);
        close_box(b, ed);

        size_t md = open_box(b, "mdia");
        v1 = media[i] > 0xFFFFFFFFull;
        x = open_full(b, "mdhd", v1, 0);
        if (v1) { b64(b, w->created); b64(b, w->created); } else { b32(b, (uint32_t)w->created); b32(b, (uint32_t)w->created); }
        b32(b, t->t.timescale);
        if (v1) b64(b, media[i]); else b32(b, (uint32_t)media[i]);
        b16(b, 0x55C4); b16(b, 0);                           /* language: undetermined */
        close_box(b, x);
        x = open_full(b, "hdlr", 0, 0);
        b32(b, 0); bput(b, t->t.video ? "vide" : "soun", 4); bpad(b, 12);
        const char* nm = t->t.name[0] ? t->t.name : (t->t.video ? "Video" : "Audio");
        bput(b, nm, strlen(nm) + 1u);
        close_box(b, x);
        size_t mi = open_box(b, "minf");
        if (t->t.video) { x = open_full(b, "vmhd", 0, 1); bpad(b, 8); close_box(b, x); }
        else            { x = open_full(b, "smhd", 0, 0); bpad(b, 4); close_box(b, x); }
        size_t di = open_box(b, "dinf");
        x = open_full(b, "dref", 0, 0);
        b32(b, 1);
        size_t u = open_full(b, "url ", 0, 1);
        close_box(b, u);
        close_box(b, x);
        close_box(b, di);
        size_t st = open_box(b, "stbl");
        box_stsd(b, t);
        if (final) {
            box_tables(b, t);
        } else {
            static const char* const none[4] = { "stts", "stsc", "stsz", "stco" };
            for (int k = 0; k < 4; ++k) { x = open_full(b, none[k], 0, 0); b32(b, 0); if (k == 2) b32(b, 0); close_box(b, x); }
        }
        close_box(b, st);
        close_box(b, mi);
        close_box(b, md);
        if (t->t.name[0]) {                                  /* where QuickTime and editors look for a name */
            size_t ud = open_box(b, "udta");
            x = open_box(b, "name"); bput(b, t->t.name, strlen(t->t.name)); close_box(b, x);
            close_box(b, ud);
        }
        close_box(b, tk);
    }
    if (tc) {
        /* Timecode track (QuickTime file format): one sample, the frame number of the first picture, lasting the
           whole video */
        const Track* v = &w->tr[w->lead];
        uint64_t len = rescale((uint64_t)v->done_dts, w->tc_num, v->t.timescale);
        if (!len) len = 1;
        uint64_t sh = rescale(len, MOVIE_SCALE, w->tc_num);
        v1 = sh > 0xFFFFFFFFull || len > 0xFFFFFFFFull;
        size_t tk = open_box(b, "trak");
        x = open_full(b, "tkhd", v1, 3);
        if (v1) { b64(b, w->created); b64(b, w->created); } else { b32(b, (uint32_t)w->created); b32(b, (uint32_t)w->created); }
        b32(b, (uint32_t)w->nt + 1u); b32(b, 0);
        if (v1) b64(b, sh); else b32(b, (uint32_t)sh);
        bpad(b, 8); b16(b, 0); b16(b, 0); b16(b, 0); b16(b, 0);
        box_matrix(b);
        b32(b, 0); b32(b, 0);
        close_box(b, x);
        size_t md = open_box(b, "mdia");
        x = open_full(b, "mdhd", v1, 0);
        if (v1) { b64(b, w->created); b64(b, w->created); } else { b32(b, (uint32_t)w->created); b32(b, (uint32_t)w->created); }
        b32(b, w->tc_num);
        if (v1) b64(b, len); else b32(b, (uint32_t)len);
        b16(b, 0x55C4); b16(b, 0);
        close_box(b, x);
        x = open_full(b, "hdlr", 0, 0);
        b32(b, 0); bput(b, "tmcd", 4); bpad(b, 12);
        bput(b, "Timecode", 9);
        close_box(b, x);
        size_t mi = open_box(b, "minf");
        size_t gm = open_box(b, "gmhd");
        x = open_full(b, "gmin", 0, 0);
        b16(b, 0x40); b16(b, 0x8000); b16(b, 0x8000); b16(b, 0x8000); b16(b, 0); b16(b, 0);
        close_box(b, x);
        size_t tm = open_box(b, "tmcd");
        x = open_full(b, "tcmi", 0, 0);
        b16(b, 0); b16(b, 0); b16(b, 12); b16(b, 0);         /* font, face, size */
        bpad(b, 6); b16(b, 0xFFFF); b16(b, 0xFFFF); b16(b, 0xFFFF);   /* black text on white */
        b8(b, 0);                                            /* no font name */
        close_box(b, x);
        close_box(b, tm);
        close_box(b, gm);
        size_t di = open_box(b, "dinf");
        x = open_full(b, "dref", 0, 0);
        b32(b, 1);
        size_t u = open_full(b, "url ", 0, 1);
        close_box(b, u);
        close_box(b, x);
        close_box(b, di);
        size_t st = open_box(b, "stbl");
        size_t sd = open_full(b, "stsd", 0, 0);
        b32(b, 1);
        size_t e = open_box(b, "tmcd");
        bpad(b, 6); b16(b, 1);
        b32(b, 0);
        b32(b, 0x02);                                        /* 24 hours, not drop frame */
        b32(b, w->tc_num); b32(b, w->tc_den);
        b8(b, (w->tc_num + w->tc_den / 2u) / w->tc_den); b8(b, 0);
        close_box(b, e);
        close_box(b, sd);
        x = open_full(b, "stts", 0, 0); b32(b, 1); b32(b, 1); b32(b, (uint32_t)(len < 0xFFFFFFFFull ? len : 0xFFFFFFFFull)); close_box(b, x);
        x = open_full(b, "stsc", 0, 0); b32(b, 1); b32(b, 1); b32(b, 1); b32(b, 1); close_box(b, x);
        x = open_full(b, "stsz", 0, 0); b32(b, 4); b32(b, 1); close_box(b, x);
        bool big = w->tc_at > 0xFFFFFFFFull;
        x = open_full(b, big ? "co64" : "stco", 0, 0); b32(b, 1);
        if (big) b64(b, w->tc_at); else b32(b, (uint32_t)w->tc_at);
        close_box(b, x);
        close_box(b, st);
        close_box(b, mi);
        close_box(b, md);
        close_box(b, tk);
    }
    if (!final) {
        size_t mx = open_box(b, "mvex");
        for (int i = 0; i < w->nt; ++i) {
            if (!w->tr[i].cfg_len) continue;
            x = open_full(b, "trex", 0, 0);
            b32(b, (uint32_t)i + 1u); b32(b, 1); bpad(b, 12);
            close_box(b, x);
        }
        close_box(b, mx);
    }
    close_box(b, mv);
}

/* ---- pieces (moof + mdat) ---- */

/* Frames of a track that may go to the file: all but the last, whose length is not known yet */
static size_t ready(const Track* t, bool all) {
    size_t n = t->ns - t->done;
    return (all || !n) ? n : n - 1u;
}

static bool put_piece(RataMp4Writer* w, bool all) {
    Buf* b = &w->box;
    size_t total = 0;
    for (int i = 0; i < w->nt; ++i) if (w->tr[i].cfg_len) total += ready(&w->tr[i], all);
    if (!total) return !w->f.failed;
    if (!w->started) {
        box_moov(w, false);
        if (b->fail || !rata_mf_write(&w->f, b->p, b->n)) return false;
        w->started = true;
    }
    uint64_t at = rata_mf_tell(&w->f);
    size_t off_pos[RATA_MP4_MAX_TRACKS], bytes[RATA_MP4_MAX_TRACKS];
    b->n = 0;
    size_t mf = open_box(b, "moof");
    size_t x = open_full(b, "mfhd", 0, 0);
    b32(b, ++w->seq);
    close_box(b, x);
    for (int i = 0; i < w->nt; ++i) {
        Track* t = &w->tr[i];
        size_t n = t->cfg_len ? ready(t, all) : 0u;
        bytes[i] = 0;
        if (!n) continue;
        size_t tf = open_box(b, "traf");
        x = open_full(b, "tfhd", 0, 0x020000);               /* offsets count from this moof */
        b32(b, (uint32_t)i + 1u);
        close_box(b, x);
        x = open_full(b, "tfdt", 1, 0);
        b64(b, (uint64_t)t->done_dts);
        close_box(b, x);
        x = open_full(b, "trun", 1, 0x000F01);               /* offset; duration, size, flags, cts each */
        b32(b, (uint32_t)n);
        off_pos[i] = b->n;
        b32(b, 0);
        for (size_t k = t->done; k < t->done + n; ++k) {
            const Smp* s = &t->s[k];
            b32(b, s->dur); b32(b, s->size); b32(b, s->key ? 0x02000000u : 0x01010000u); b32(b, (uint32_t)s->cts);
            bytes[i] += s->size;
        }
        close_box(b, x);
        close_box(b, tf);
    }
    close_box(b, mf);
    size_t moof = b->n, data = 0;
    for (int i = 0; i < w->nt; ++i) {
        if (!bytes[i]) continue;
        bset32(b, off_pos[i], (uint32_t)(moof + 8u + data));
        data += bytes[i];
    }
    if (data > 0xF0000000u) { SetLastError(ERROR_FILE_TOO_LARGE); return false; }
    b32(b, (uint32_t)(data + 8u)); bput(b, "mdat", 4);
    if (b->fail || !room((void**)&w->pc, &w->cappc, w->npc + 1u, sizeof(Piece))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    for (int i = 0; i < w->nt; ++i)
        if (bytes[i] && !room((void**)&w->tr[i].c, &w->tr[i].capc, w->tr[i].nc + 1u, sizeof(Chunk))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    rata_mf_write(&w->f, b->p, b->n);
    uint64_t pos = at + moof + 8u;
    for (int i = 0; i < w->nt; ++i) {
        Track* t = &w->tr[i];
        if (!bytes[i]) continue;
        size_t n = ready(t, all);
        rata_mf_write(&w->f, t->data.p, bytes[i]);
        t->c[t->nc].at    = pos;
        t->c[t->nc].first = (uint32_t)t->done;
        t->c[t->nc].count = (uint32_t)n;
        t->nc++;
        pos += bytes[i];
        for (size_t k = t->done; k < t->done + n; ++k) t->done_dts += t->s[k].dur;
        t->done += n;
        t->data.n -= bytes[i];
        memmove(t->data.p, t->data.p + bytes[i], t->data.n);
    }
    w->pc[w->npc++].end = pos;
    if (!rata_mf_flush(&w->f)) { SetLastError(w->f.error); return false; }
    return true;
}

/* ---- interface ---- */

RataMp4Writer* rata_mp4_open(const wchar_t* path, const RataMp4Track* tracks, int n) {
    if (n < 1 || n > RATA_MP4_MAX_TRACKS) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    RataMp4Writer* w = (RataMp4Writer*)calloc(1, sizeof(*w));
    if (!w) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    int codec = 0;
    w->nt = n;
    for (int i = n - 1; i >= 0; --i) {
        w->tr[i].t = tracks[i];
        if (tracks[i].video) { w->lead = i; codec = w->tr[i].t.codec = tracks[i].codec < 4 ? tracks[i].codec : 0; }
    }
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    w->created = ((((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ull) - 9561628800ull;   /* 1601 -> 1904 */
    if (!rata_mf_open(&w->f, path)) { free(w); return NULL; }
    Buf* b = &w->box;
    size_t x = open_box(b, "ftyp");
    bput(b, "isom", 4); b32(b, 0x200);
    bput(b, "isomiso5iso6mp41mp42", 20);
    bput(b, kVideo[codec], 4);
    close_box(b, x);
    w->free_at = b->n;
    x = open_box(b, "free");
    bpad(b, 8);
    close_box(b, x);
    if (b->fail || !rata_mf_write(&w->f, b->p, b->n)) {
        DWORD e = w->f.error ? w->f.error : ERROR_NOT_ENOUGH_MEMORY;
        rata_mf_close(&w->f);
        free(b->p);
        free(w);
        SetLastError(e);
        return NULL;
    }
    return w;
}

bool rata_mp4_config(RataMp4Writer* w, int track, const uint8_t* cfg, size_t len) {
    if (!w || track < 0 || track >= w->nt || !cfg || !len) return false;
    Track* t = &w->tr[track];
    if (w->started || (!t->t.video && len > 64u)) return false;
    uint8_t* p = (uint8_t*)malloc(len);
    if (!p) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    memcpy(p, cfg, len);
    free(t->cfg);
    t->cfg = p;
    t->cfg_len = len;
    return true;
}

bool rata_mp4_write(RataMp4Writer* w, int track, const uint8_t* data, size_t len, int64_t pts, int64_t dts, bool key) {
    if (!w || track < 0 || track >= w->nt || len > 0x7FFFFFFFu) return false;
    if (w->f.failed) { SetLastError(w->f.error); return false; }
    Track* t = &w->tr[track];
    /* With B-frames decoding starts before the first picture. The whole decoding time line moves
       to it instead of an edit list saying so, which Windows' own reader does not follow; pictures
       can then come before their decoding time, which the format allows. */
    if (!t->any && t->t.video) t->shift = pts - dts;
    dts += t->shift;
    if (!t->any) {
        t->any = true;
        t->first_dts = dts;
        t->max_pts   = pts;
    } else {
        if (dts <= t->last_dts) dts = t->last_dts + 1;
        t->s[t->ns - 1u].dur = (uint32_t)(dts - t->last_dts);
        if (pts > t->max_pts) t->max_pts = pts;
    }
    t->last_dts = dts;

    /* A piece ends in front of a keyframe of the leading track, or at its limits */
    if (track == w->lead && t->ns > t->done) {
        double secs  = (double)(dts - t->first_dts - t->done_dts) / (double)t->t.timescale;
        size_t bytes = 0;
        bool   cfg   = true;
        for (int i = 0; i < w->nt; ++i) { bytes += w->tr[i].data.n; cfg &= w->tr[i].cfg_len != 0; }
        if (cfg && ((key && secs >= PIECE_MIN_S) || secs >= PIECE_MAX_S || bytes >= PIECE_BYTES)) {
            /* the frame about to be added carries the next piece, so here every frame counts */
            size_t keep = t->ns;
            Smp    mark = { 0, 0, 0, 0 };
            if (!room((void**)&t->s, &t->caps, t->ns + 1u, sizeof(Smp))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
            t->s[t->ns++] = mark;
            bool ok = put_piece(w, false);
            t->ns = keep;
            if (!ok) return false;
        }
    }
    if (!room((void**)&t->s, &t->caps, t->ns + 1u, sizeof(Smp))) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    bput(&t->data, data, len);
    if (t->data.fail) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    Smp* s = &t->s[t->ns++];
    s->size = (uint32_t)len;
    s->dur  = t->t.video ? t->t.timescale / 30u : 1024u;     /* until the next one says */
    s->cts  = (int32_t)(pts - dts);
    s->key  = key;
    return true;
}

void rata_mp4_timecode(RataMp4Writer* w, const SYSTEMTIME* start, uint32_t num, uint32_t den) {
    if (!w || !start || !num || !den || num / den > 255u) return;
    uint32_t nf = (num + den / 2u) / den;                    /* frames counted per second */
    w->tc       = true;
    w->tc_num   = num;
    w->tc_den   = den;
    w->tc_frame = (((uint32_t)start->wHour * 60u + start->wMinute) * 60u + start->wSecond) * nf + (uint32_t)start->wMilliseconds * nf / 1000u;
}

void rata_mp4_light(RataMp4Writer* w, uint32_t max_cll, uint32_t max_fall) {
    for (int i = 0; w && i < w->nt; ++i) {
        if (!w->tr[i].t.video) continue;
        w->tr[i].max_cll  = max_cll  < 65535u ? max_cll  : 65535u;
        w->tr[i].max_fall = max_fall < 65535u ? max_fall : 65535u;
    }
}

uint64_t rata_mp4_size(const RataMp4Writer* w) {
    if (!w) return 0;
    uint64_t n = rata_mf_tell(&w->f);
    for (int i = 0; i < w->nt; ++i) n += w->tr[i].data.n;
    return n;
}

/* Takes the last piece out of the tables again */
static void drop_piece(RataMp4Writer* w) {
    uint64_t from = w->npc > 1u ? w->pc[w->npc - 2u].end : 0u;
    for (int i = 0; i < w->nt; ++i) {
        Track* t = &w->tr[i];
        if (!t->nc || t->c[t->nc - 1u].at < from) continue;
        const Chunk* c = &t->c[--t->nc];
        for (size_t k = c->first; k < t->done; ++k) t->done_dts -= t->s[k].dur;
        t->done = c->first;
    }
    w->npc--;
}

bool rata_mp4_close(RataMp4Writer* w, int64_t end_hns) {
    if (!w) return false;
    RataMFile* f = &w->f;
    bool ok = !f->failed;
    w->end_hns = end_hns;
    if (ok) {
        for (int i = 0; i < w->nt; ++i) {
            Track* t = &w->tr[i];
            if (!t->ns || !t->t.video) continue;
            int64_t end = (int64_t)rescale((uint64_t)(end_hns > 0 ? end_hns : 0), t->t.timescale, 10000000u);
            int64_t d   = end - t->max_pts;
            if (d < 1 && t->ns > 1u) d = t->s[t->ns - 2u].dur;
            if (d > 0) t->s[t->ns - 1u].dur = (uint32_t)d;
        }
        ok = put_piece(w, true);
    }
    DWORD e = ok ? 0 : f->error;
    while (w->npc) {
        uint64_t end = w->pc[w->npc - 1u].end;
        if (f->failed && end > f->disk) { drop_piece(w); continue; }
        /* the time code's sample goes at the end of the data, in front of the index */
        const uint32_t tcs = w->tc ? 4u : 0u;
        w->tc_at = end;
        box_moov(w, true);
        if (w->box.fail) { e = ERROR_NOT_ENOUGH_MEMORY; ok = false; break; }     /* stays a fragmented MP4 */
        if (!ok) {
            /* Disk full: the index goes where the last piece was */
            if (end + tcs + w->box.n > f->disk) { if (w->npc == 1u) break; drop_piece(w); continue; }
            if (!rata_mf_rewind(f, end)) break;
        }
        uint8_t tcb[4] = { (uint8_t)(w->tc_frame >> 24), (uint8_t)(w->tc_frame >> 16), (uint8_t)(w->tc_frame >> 8), (uint8_t)w->tc_frame };
        /* The index first; only then the pieces turn into the data of one ordinary MP4 */
        if ((tcs && !rata_mf_write(f, tcb, tcs)) || !rata_mf_write(f, w->box.p, w->box.n) || !rata_mf_flush(f)) {
            ok = false;
            e  = f->error;
            continue;
        }
        uint8_t h[16] = { 0, 0, 0, 1, 'm', 'd', 'a', 't' };
        uint64_t n = end + tcs - w->free_at;
        for (int i = 0; i < 8; ++i) h[8 + i] = (uint8_t)(n >> (56 - 8 * i));
        if (!rata_mf_patch(f, w->free_at, h, 16)) { ok = false; e = f->error; }
        break;
    }
    if (f->failed && w->npc) rata_mf_rewind(f, w->pc[w->npc - 1u].end);          /* ends with a whole piece */
    if (!rata_mf_close(f)) ok = false;
    for (int i = 0; i < w->nt; ++i) {
        free(w->tr[i].cfg);
        free(w->tr[i].s);
        free(w->tr[i].c);
        free(w->tr[i].data.p);
    }
    free(w->pc);
    free(w->box.p);
    free(w);
    if (!ok) SetLastError(e);
    return ok;
}
