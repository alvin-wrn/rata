#include "media/rata_avi.h"

#include <stdlib.h>
#include <string.h>

#define SEG_LIMIT   0x3F000000ull   /* bytes per RIFF segment (keeps every offset well inside 32 bits) */
#define SUPER_SLOTS 512             /* super index entries per stream: 512 segments, about 500 GB */

typedef struct IxEntry { uint32_t off, size; } IxEntry;            /* size bit 31 = not a key frame */
typedef struct Idx1Entry { char id[4]; uint32_t flags, off, size; } Idx1Entry;

typedef struct Stream {
    char     id[4];          /* chunk id, '00dc' / '01wb' */
    IxEntry* ix;
    size_t   nix, capix;
    uint64_t seg_dur;        /* duration (stream ticks) of the current segment */
    uint64_t length;         /* total ticks */
    uint32_t max_chunk;
    int      nsuper;
    uint64_t super_at;       /* position of the indx chunk */
    uint64_t strh_at;        /* position of the strh data */
} Stream;

struct RataAviWriter {
    RataMFile     f;
    RataAviConfig c;
    Stream        s[2];      /* 0 video, 1 audio */
    int           ns;
    int           vi, ai;    /* stream numbers or -1 */
    int           seg;
    uint64_t      riff_at;   /* current RIFF header */
    uint64_t      movi_at;   /* current movi LIST header */
    uint64_t      avih_at, dmlh_at;
    uint64_t      first_frames;   /* video frames in the first segment (avih) */
    Idx1Entry*    idx1;
    size_t        nidx1, capidx1;
    uint32_t      block_align;
};

static bool grow(void** p, size_t* cap, size_t need, size_t el) {
    if (need <= *cap) return true;
    size_t nc = *cap ? *cap * 2 : 4096;
    while (nc < need) nc *= 2;
    void* np = realloc(*p, nc * el);
    if (!np) return false;
    *p = np;
    *cap = nc;
    return true;
}

static void put_chunk_hdr(RataMFile* f, const char* id, uint32_t size) {
    rata_mf_fourcc(f, id);
    rata_mf_le32(f, size);
}

/* opens "LIST size type" and returns the position of the size field's chunk */
static uint64_t open_list(RataMFile* f, const char* list, const char* type) {
    uint64_t at = rata_mf_tell(f);
    rata_mf_fourcc(f, list);
    rata_mf_le32(f, 0);
    rata_mf_fourcc(f, type);
    return at;
}
static void close_list(RataMFile* f, uint64_t at) {
    uint64_t end = rata_mf_tell(f);
    rata_mf_patch32(f, at + 4, (uint32_t)(end - at - 8));
}

static void write_strl(RataAviWriter* w, int k) {
    RataMFile* f = &w->f;
    Stream* s = &w->s[k];
    bool vid = memcmp(s->id + 2, "wb", 2) != 0;
    uint64_t strl = open_list(f, "LIST", "strl");
    put_chunk_hdr(f, "strh", 56);
    s->strh_at = rata_mf_tell(f);
    uint8_t h[56];
    memset(h, 0, sizeof(h));
    if (vid) {
        memcpy(h, "vids", 4);
        memcpy(h + 4, w->c.vcodec == RATA_AVI_MJPEG ? "MJPG" : "\0\0\0\0", 4);
        rata_put_le32(h + 20, w->c.fps_den);                     /* scale */
        rata_put_le32(h + 24, w->c.fps_num);                     /* rate */
        rata_put_le32(h + 40, 0xFFFFFFFFu);                      /* quality: default */
        rata_put_le16(h + 52, (uint16_t)w->c.width);
        rata_put_le16(h + 54, (uint16_t)w->c.height);
    } else {
        memcpy(h, "auds", 4);
        rata_put_le32(h + 20, w->block_align);
        rata_put_le32(h + 24, w->c.rate * w->block_align);
        rata_put_le32(h + 40, 0xFFFFFFFFu);
        rata_put_le32(h + 44, w->block_align);                   /* sample size */
    }
    rata_mf_write(f, h, 56);
    if (vid) {
        uint8_t bi[40];
        memset(bi, 0, sizeof(bi));
        int bpp = w->c.vcodec == RATA_AVI_RGB24 ? 24 : (w->c.vcodec == RATA_AVI_RGB32 ? 32 : 24);
        uint32_t stride = (uint32_t)((w->c.width * bpp / 8 + 3) & ~3);
        rata_put_le32(bi + 0, 40);
        rata_put_le32(bi + 4, (uint32_t)w->c.width);
        rata_put_le32(bi + 8, (uint32_t)w->c.height);
        rata_put_le16(bi + 12, 1);
        rata_put_le16(bi + 14, (uint16_t)bpp);
        memcpy(bi + 16, w->c.vcodec == RATA_AVI_MJPEG ? "MJPG" : "\0\0\0\0", 4);
        rata_put_le32(bi + 20, w->c.vcodec == RATA_AVI_MJPEG ? (uint32_t)(w->c.width * w->c.height * 3) : stride * (uint32_t)w->c.height);
        put_chunk_hdr(f, "strf", 40);
        rata_mf_write(f, bi, 40);
    } else {
        uint8_t wf[40];
        size_t n = rata_pcm_waveformat(wf, w->c.rate, w->c.channels, w->c.afmt);
        put_chunk_hdr(f, "strf", (uint32_t)n);
        rata_mf_write(f, wf, n);
    }
    /* super index with room for SUPER_SLOTS segments, filled in as segments close */
    uint32_t isz = 24 + 16 * SUPER_SLOTS;
    s->super_at = rata_mf_tell(f);
    put_chunk_hdr(f, "indx", isz);
    uint8_t ih[24];
    memset(ih, 0, sizeof(ih));
    rata_put_le16(ih + 0, 4);                                    /* longs per entry */
    ih[2] = 0;                                                   /* sub type */
    ih[3] = 0;                                                   /* AVI_INDEX_OF_INDEXES */
    memcpy(ih + 8, s->id, 4);
    rata_mf_write(f, ih, 24);
    uint8_t zero[256];
    memset(zero, 0, sizeof(zero));
    for (uint32_t i = 0; i < 16 * SUPER_SLOTS; i += 256) rata_mf_write(f, zero, 256);
    close_list(f, strl);
}

static void begin_segment(RataAviWriter* w) {
    RataMFile* f = &w->f;
    if (w->seg > 0) w->riff_at = open_list(f, "RIFF", "AVIX");
    w->movi_at = open_list(f, "LIST", "movi");
    for (int k = 0; k < w->ns; ++k) { w->s[k].nix = 0; w->s[k].seg_dur = 0; }
}

/* writes the segment's ix## chunks, closes movi (plus idx1 in the first one) and RIFF */
static void end_segment(RataAviWriter* w) {
    RataMFile* f = &w->f;
    for (int k = 0; k < w->ns; ++k) {
        Stream* s = &w->s[k];
        if (!s->nix) continue;
        uint64_t at = rata_mf_tell(f);
        uint32_t sz = 24 + 8 * (uint32_t)s->nix;
        char id[4] = { 'i', 'x', s->id[0], s->id[1] };
        put_chunk_hdr(f, id, sz);
        uint8_t h[24];
        memset(h, 0, sizeof(h));
        rata_put_le16(h + 0, 2);
        h[2] = 0;
        h[3] = 1;                                                /* AVI_INDEX_OF_CHUNKS */
        rata_put_le32(h + 4, (uint32_t)s->nix);
        memcpy(h + 8, s->id, 4);
        rata_put_le64(h + 12, w->riff_at);                       /* base offset */
        rata_mf_write(f, h, 24);
        for (size_t i = 0; i < s->nix; ++i) { rata_mf_le32(f, s->ix[i].off); rata_mf_le32(f, s->ix[i].size); }
        if (s->nsuper < SUPER_SLOTS) {
            uint8_t e[16];
            rata_put_le64(e, at);
            rata_put_le32(e + 8, sz + 8);
            rata_put_le32(e + 12, (uint32_t)s->seg_dur);
            rata_mf_patch(f, s->super_at + 8 + 24 + 16u * (uint32_t)s->nsuper, e, 16);
            ++s->nsuper;
            rata_mf_patch32(f, s->super_at + 8 + 4, (uint32_t)s->nsuper);
        }
    }
    close_list(f, w->movi_at);
    if (w->seg == 0) {
        put_chunk_hdr(f, "idx1", (uint32_t)(w->nidx1 * 16));
        for (size_t i = 0; i < w->nidx1; ++i) {
            rata_mf_write(f, w->idx1[i].id, 4);
            rata_mf_le32(f, w->idx1[i].flags);
            rata_mf_le32(f, w->idx1[i].off);
            rata_mf_le32(f, w->idx1[i].size);
        }
        w->first_frames = w->vi >= 0 ? w->s[w->vi].length : 0;
    }
    close_list(f, w->riff_at);
    ++w->seg;
}

RataAviWriter* rata_avi_open(const wchar_t* path, const RataAviConfig* cfg) {
    if (!cfg || (!cfg->has_video && !cfg->has_audio)) return NULL;
    if (cfg->has_video && (cfg->width < 1 || cfg->height < 1 || cfg->width > 32767 || cfg->height > 32767 ||
                           !cfg->fps_num || !cfg->fps_den || cfg->vcodec < 0 || cfg->vcodec >= RATA_AVI_VCODEC_COUNT))
        return NULL;
    if (cfg->has_audio && (cfg->channels < 1 || cfg->channels > RATA_PCM_MAX_CH || cfg->rate < 1000 ||
                           cfg->afmt < 0 || cfg->afmt >= RATA_PCM_COUNT))
        return NULL;
    RataAviWriter* w = (RataAviWriter*)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->c = *cfg;
    w->vi = w->ai = -1;
    if (cfg->has_video) {
        w->vi = w->ns++;
        memcpy(w->s[w->vi].id, cfg->vcodec == RATA_AVI_MJPEG ? "00dc" : "00db", 4);
    }
    if (cfg->has_audio) {
        w->ai = w->ns++;
        w->s[w->ai].id[0] = '0';
        w->s[w->ai].id[1] = (char)('0' + w->ai);
        memcpy(w->s[w->ai].id + 2, "wb", 2);
        w->block_align = (uint32_t)(cfg->channels * rata_pcm_bytes(cfg->afmt));
    }
    if (!rata_mf_open(&w->f, path)) { free(w); return NULL; }
    RataMFile* f = &w->f;
    w->riff_at = open_list(f, "RIFF", "AVI ");
    uint64_t hdrl = open_list(f, "LIST", "hdrl");
    put_chunk_hdr(f, "avih", 56);
    w->avih_at = rata_mf_tell(f);
    uint8_t a[56];
    memset(a, 0, sizeof(a));
    if (cfg->has_video) rata_put_le32(a + 0, (uint32_t)((uint64_t)cfg->fps_den * 1000000u / cfg->fps_num));
    rata_put_le32(a + 12, 0x10 | 0x100);                         /* AVIF_HASINDEX | AVIF_ISINTERLEAVED */
    rata_put_le32(a + 24, (uint32_t)w->ns);
    rata_put_le32(a + 32, (uint32_t)(cfg->has_video ? cfg->width : 0));
    rata_put_le32(a + 36, (uint32_t)(cfg->has_video ? cfg->height : 0));
    rata_mf_write(f, a, 56);
    for (int k = 0; k < w->ns; ++k) write_strl(w, k);
    uint64_t odml = open_list(f, "LIST", "odml");
    put_chunk_hdr(f, "dmlh", 248);
    w->dmlh_at = rata_mf_tell(f);
    uint8_t z[248];
    memset(z, 0, sizeof(z));
    rata_mf_write(f, z, 248);
    close_list(f, odml);
    close_list(f, hdrl);
    begin_segment(w);
    if (f->failed) { rata_mf_close(f); free(w); return NULL; }
    return w;
}

static bool add_chunk(RataAviWriter* w, int k, const void* data, size_t size, bool key, uint64_t ticks) {
    if (!w || k < 0 || size > 0x7FFFFFF0u) return false;
    RataMFile* f = &w->f;
    Stream* s = &w->s[k];
    uint64_t pos = rata_mf_tell(f);
    uint64_t index_reserve = 0;
    for (int i = 0; i < w->ns; ++i) index_reserve += 32 + 8 * (w->s[i].nix + 1);
    if (w->seg == 0) index_reserve += 16 * (w->nidx1 + 1) + 8;
    size_t seg_chunks = 0;
    for (int i = 0; i < w->ns; ++i) seg_chunks += w->s[i].nix;
    if (pos + 8 + size + index_reserve - w->riff_at > SEG_LIMIT && seg_chunks > 0) {
        end_segment(w);
        begin_segment(w);
        pos = rata_mf_tell(f);
    }
    if (!grow((void**)&s->ix, &s->capix, s->nix + 1, sizeof(IxEntry))) return false;
    s->ix[s->nix].off = (uint32_t)(pos + 8 - w->riff_at);
    s->ix[s->nix].size = (uint32_t)size | (key ? 0u : 0x80000000u);
    ++s->nix;
    if (w->seg == 0) {
        if (!grow((void**)&w->idx1, &w->capidx1, w->nidx1 + 1, sizeof(Idx1Entry))) return false;
        Idx1Entry* e = &w->idx1[w->nidx1++];
        memcpy(e->id, s->id, 4);
        e->flags = key ? 0x10u : 0u;                             /* AVIIF_KEYFRAME */
        e->off = (uint32_t)(pos - (w->movi_at + 8));             /* relative to the 'movi' fourcc */
        e->size = (uint32_t)size;
    }
    put_chunk_hdr(f, s->id, (uint32_t)size);
    if (size) rata_mf_write(f, data, size);
    if (size & 1u) rata_mf_u8(f, 0);
    s->seg_dur += ticks;
    s->length += ticks;
    if (size > s->max_chunk) s->max_chunk = (uint32_t)size;
    return !f->failed;
}

bool rata_avi_video(RataAviWriter* w, const void* data, size_t size, bool key) {
    return w && add_chunk(w, w->vi, data, size, key, 1);
}
bool rata_avi_video_repeat(RataAviWriter* w) { return w && add_chunk(w, w->vi, NULL, 0, false, 1); }
bool rata_avi_audio(RataAviWriter* w, const void* pcm, size_t bytes, uint32_t frames) {
    return w && add_chunk(w, w->ai, pcm, bytes, true, frames);
}
uint64_t rata_avi_video_frames(const RataAviWriter* w) { return (w && w->vi >= 0) ? w->s[w->vi].length : 0; }
uint64_t rata_avi_size(const RataAviWriter* w) { return w ? rata_mf_tell(&w->f) : 0; }

bool rata_avi_close(RataAviWriter* w) {
    if (!w) return false;
    RataMFile* f = &w->f;
    end_segment(w);
    uint32_t maxbuf = 0;
    for (int k = 0; k < w->ns; ++k) {
        Stream* s = &w->s[k];
        rata_mf_patch32(f, s->strh_at + 32, (uint32_t)s->length);            /* dwLength */
        rata_mf_patch32(f, s->strh_at + 36, s->max_chunk + 8);               /* suggested buffer */
        if (s->max_chunk + 8 > maxbuf) maxbuf = s->max_chunk + 8;
    }
    rata_mf_patch32(f, w->avih_at + 16, (uint32_t)w->first_frames);          /* frames in RIFF 'AVI ' */
    rata_mf_patch32(f, w->avih_at + 28, maxbuf);
    rata_mf_patch32(f, w->dmlh_at, (uint32_t)(w->vi >= 0 ? w->s[w->vi].length : 0));
    if (w->vi >= 0 && w->s[w->vi].length && w->c.fps_num) {
        double secs = (double)w->s[w->vi].length * w->c.fps_den / w->c.fps_num;
        rata_mf_patch32(f, w->avih_at + 4, (uint32_t)((double)rata_mf_tell(f) / (secs > 0 ? secs : 1)));   /* max bytes/s (average) */
    }
    bool ok = rata_mf_close(f);
    for (int k = 0; k < w->ns; ++k) free(w->s[k].ix);
    free(w->idx1);
    free(w);
    return ok;
}
