#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>

#include "audio/rata_midi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct RawNoteEv {
    uint64_t tick;
    uint32_t order;
    uint8_t  note;
    uint8_t  ch;
    bool     on;
} RawNoteEv;

typedef struct RawNotes {
    RawNoteEv* ev;
    size_t     cnt, cap;
    uint32_t   order;
} RawNotes;

static bool push_note(RawNotes* n, uint64_t tick, uint8_t ch, uint8_t note, bool on) {
    if (n->cnt >= n->cap) {
        size_t nc = n->cap ? n->cap * 2u : 256u;
        RawNoteEv* e = (RawNoteEv*)realloc(n->ev, nc * sizeof(RawNoteEv));
        if (!e) return false;
        n->ev  = e;
        n->cap = nc;
    }
    n->ev[n->cnt++] = (RawNoteEv){ tick, n->order++, note, ch, on };
    return true;
}

/* The On of a note on the tick the list ends at; NULL if there is none */
static RawNoteEv* on_now(RawNotes* n, uint64_t tick, uint8_t ch, uint8_t note) {
    for (size_t i = n->cnt; i > 0u && n->ev[i - 1u].tick == tick; --i) {
        RawNoteEv* e = &n->ev[i - 1u];
        if (e->on && e->ch == ch && e->note == note) return e;
    }
    return NULL;
}

/* Keeps the notes of a track balanced: a note struck again while it sounds ends first (twice on
   one tick is once), an Off without its On is dropped, and so is a note that ends on the tick it
   starts. held: per channel and note, the notes of this track that sound. */
static bool add_note(RawNotes* n, uint64_t tick, uint8_t ch, uint8_t note, bool on, bool held[16][128]) {
    if (on) {
        if (held[ch][note] && on_now(n, tick, ch, note)) return true;
        if (held[ch][note] && !push_note(n, tick, ch, note, false)) return false;
        held[ch][note] = true;
        return push_note(n, tick, ch, note, true);
    }
    if (!held[ch][note]) return true;
    held[ch][note] = false;
    RawNoteEv* e = on_now(n, tick, ch, note);
    if (!e) return push_note(n, tick, ch, note, false);
    memmove(e, e + 1, (size_t)(n->ev + n->cnt - (e + 1)) * sizeof(*e));
    n->cnt--;
    return true;
}

typedef struct RawTempoEv {
    uint64_t tick;
    uint32_t us_per_qn;
} RawTempoEv;

static uint16_t read_be16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t read_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static bool read_vlq(const uint8_t** p, const uint8_t* end, uint32_t* out) {
    uint32_t val = 0u;
    for (int i = 0; i < 4; ++i) {
        if (*p >= end) return false;
        uint8_t b = *(*p)++;
        val = (val << 7) | (uint32_t)(b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            *out = val;
            return true;
        }
    }
    *out = val;
    return true;
}

static int cmp_tempo(const void* a, const void* b) {
    const RawTempoEv* ta = (const RawTempoEv*)a;
    const RawTempoEv* tb = (const RawTempoEv*)b;
    if (ta->tick < tb->tick) return -1;
    if (ta->tick > tb->tick) return  1;
    return 0;
}

static int cmp_note(const void* a, const void* b) {
    const RawNoteEv* na = (const RawNoteEv*)a;
    const RawNoteEv* nb = (const RawNoteEv*)b;
    if (na->tick < nb->tick) return -1;
    if (na->tick > nb->tick) return  1;
    /* Note Off before Note On at the exact same tick so tied/repeated notes never cancel out. */
    if (na->on != nb->on) return na->on ? 1 : -1;
    if (na->order < nb->order) return -1;
    if (na->order > nb->order) return  1;
    return 0;
}

RataMidiSeq* rata_midi_load_file(const wchar_t* path) {
    if (!path || !path[0]) return NULL;
    FILE* f = _wfopen(path, L"rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long fsz = ftell(f);
    if (fsz <= 14L || fsz > 16 * 1024 * 1024L) { fclose(f); return NULL; }
    rewind(f);

    uint8_t* raw = (uint8_t*)malloc((size_t)fsz);
    if (!raw) { fclose(f); return NULL; }
    if (fread(raw, 1, (size_t)fsz, f) != (size_t)fsz) { free(raw); fclose(f); return NULL; }
    fclose(f);

    const uint8_t* p   = raw;
    const uint8_t* end = raw + (size_t)fsz;
    if (end - p < 14 || memcmp(p, "MThd", 4) != 0) { free(raw); return NULL; }
    uint32_t hdr_len = read_be32(p + 4);
    if (hdr_len < 6 || end - (p + 8) < (ptrdiff_t)hdr_len) { free(raw); return NULL; }

    /* uint16_t format = read_be16(p + 8); */
    uint16_t ntrks    = read_be16(p + 10);
    uint16_t division = read_be16(p + 12);
    p += 8u + hdr_len;

    bool is_smpte = ((division & 0x8000u) != 0u);
    double smpte_sec_per_tick = 0.0;
    uint32_t ppqn = 480u;
    if (is_smpte) {
        int8_t fps_neg = (int8_t)(division >> 8);
        double fps = (double)(-fps_neg);
        if (fps_neg == -29) fps = 29.97;
        uint32_t sub = (uint32_t)(division & 0xFFu);
        if (fps <= 0.0) fps = 25.0;
        if (sub == 0u) sub = 40u;
        smpte_sec_per_tick = 1.0 / (fps * (double)sub);
    } else {
        ppqn = (division & 0x7FFFu);
        if (ppqn == 0u) ppqn = 480u;
    }

    RawNotes rn;
    memset(&rn, 0, sizeof(rn));
    size_t t_cap = 32u, t_cnt = 0u;
    RawTempoEv* tempos = (RawTempoEv*)malloc(t_cap * sizeof(RawTempoEv));
    if (!tempos) {
        free(raw);
        return NULL;
    }
    tempos[t_cnt++] = (RawTempoEv){ 0ULL, 500000u }; /* Default 120 BPM */

    uint64_t max_eot_tick = 0ULL;
    uint64_t max_note_tick = 0ULL;
    for (uint16_t tr = 0; tr < ntrks && (end - p) >= 8; ++tr) {
        while ((end - p) >= 8 && memcmp(p, "MTrk", 4) != 0) {
            uint32_t skip = read_be32(p + 4);
            p += 8;
            if ((uint32_t)(end - p) < skip) { p = end; break; }
            p += skip;
        }
        if ((end - p) < 8) break;
        uint32_t trk_len = read_be32(p + 4);
        p += 8;
        const uint8_t* trk_end = ((uint32_t)(end - p) < trk_len) ? end : (p + trk_len);

        uint64_t tick = 0ULL;
        uint8_t running = 0u;
        bool held[16][128];
        memset(held, 0, sizeof(held));
        while (p < trk_end) {
            uint32_t delta = 0u;
            if (!read_vlq(&p, trk_end, &delta)) break;
            tick += (uint64_t)delta;
            if (p >= trk_end) break;

            uint8_t st = *p;
            if (st < 0x80u) {
                if (running == 0u) break;
                st = running;
            } else {
                p++;
                if (st < 0xF0u) running = st;
                else if (st < 0xF8u || st == 0xFFu) running = 0u;
            }

            if (st == 0xFFu) {
                if (p >= trk_end) break;
                uint8_t meta_type = *p++;
                uint32_t mlen = 0u;
                if (!read_vlq(&p, trk_end, &mlen)) break;
                if ((uint32_t)(trk_end - p) < mlen) break;
                if (meta_type == 0x51u && mlen == 3u) {
                    uint32_t us = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
                    if (us > 0u) {
                        if (t_cnt >= t_cap) {
                            size_t nc = t_cap * 2u;
                            RawTempoEv* nt = (RawTempoEv*)realloc(tempos, nc * sizeof(RawTempoEv));
                            if (nt) { tempos = nt; t_cap = nc; }
                        }
                        if (t_cnt < t_cap) {
                            tempos[t_cnt++] = (RawTempoEv){ tick, us };
                        }
                    }
                }
                p += mlen;
                if (meta_type == 0x2Fu) {
                    if (tick > max_eot_tick) max_eot_tick = tick;
                    break;
                }
            } else if (st == 0xF0u || st == 0xF7u) {
                uint32_t slen = 0u;
                if (!read_vlq(&p, trk_end, &slen)) break;
                if ((uint32_t)(trk_end - p) < slen) break;
                p += slen;
            } else {
                uint8_t hi = st & 0xF0u;
                int dbytes = (hi == 0xC0u || hi == 0xD0u) ? 1 : 2;
                if (st >= 0xF0u) {
                    if (st == 0xF1u || st == 0xF3u) dbytes = 1;
                    else if (st == 0xF2u) dbytes = 2;
                    else dbytes = 0;
                }
                if ((int)(trk_end - p) < dbytes) break;
                uint8_t d1 = (dbytes >= 1) ? p[0] : 0u;
                uint8_t d2 = (dbytes >= 2) ? p[1] : 0u;
                p += dbytes;

                if (hi == 0x80u || hi == 0x90u) {
                    bool is_on = (hi == 0x90u && d2 > 0u);
                    if (!add_note(&rn, tick, st & 0x0Fu, d1 & 0x7Fu, is_on, held)) break;
                    if (tick > max_note_tick) max_note_tick = tick;
                }
            }
        }
        for (int c = 0; c < 16; ++c) {               /* notes the track never ends */
            for (int k = 0; k < 128; ++k) {
                if (held[c][k]) add_note(&rn, tick, (uint8_t)c, (uint8_t)k, false, held);
            }
        }
        if (tick > max_eot_tick) max_eot_tick = tick;
        p = trk_end;
    }

    free(raw);
    RawNoteEv* notes = rn.ev;
    size_t     n_cnt = rn.cnt;

    if (t_cnt > 1u) qsort(tempos, t_cnt, sizeof(RawTempoEv), cmp_tempo);
    if (n_cnt > 1u) qsort(notes,  n_cnt, sizeof(RawNoteEv),  cmp_note);

    RataMidiSeq* seq = (RataMidiSeq*)calloc(1, sizeof(RataMidiSeq));
    if (!seq) { free(notes); free(tempos); return NULL; }
    wcsncpy(seq->path, path, 259);
    seq->path[259] = L'\0';
    seq->count = (uint32_t)n_cnt;
    if (n_cnt > 0u) {
        seq->events = (RataMidiEvent*)calloc(n_cnt, sizeof(RataMidiEvent));
        if (!seq->events) {
            free(seq); free(notes); free(tempos);
            return NULL;
        }
    }

    seq->only_drums = true;
    for (size_t i = 0; i < n_cnt; ++i) if (notes[i].ch != 9u) seq->only_drums = false;

    size_t ti = 0u;
    uint64_t prev_tick = 0ULL;
    double cur_sec = 0.0;
    uint32_t cur_us_qn = tempos[0].us_per_qn;

    for (size_t i = 0; i < n_cnt; ++i) {
        uint64_t target_t = notes[i].tick;
        if (is_smpte) {
            cur_sec = (double)target_t * smpte_sec_per_tick;
        } else {
            while (ti + 1u < t_cnt && tempos[ti + 1u].tick <= target_t) {
                ti++;
                uint64_t next_tick = tempos[ti].tick;
                if (next_tick > prev_tick) {
                    cur_sec += ((double)(next_tick - prev_tick) * (double)cur_us_qn) / (1000000.0 * (double)ppqn);
                    prev_tick = next_tick;
                }
                cur_us_qn = tempos[ti].us_per_qn;
            }
            if (target_t > prev_tick) {
                cur_sec += ((double)(target_t - prev_tick) * (double)cur_us_qn) / (1000000.0 * (double)ppqn);
                prev_tick = target_t;
            }
        }
        seq->events[i].time_sec = cur_sec;
        seq->events[i].note     = notes[i].note;
        seq->events[i].ch       = notes[i].ch;
        seq->events[i].on       = notes[i].on;
        if (cur_sec > seq->duration_sec) seq->duration_sec = cur_sec;
    }

    /* Compute BPM-aligned loop duration up to declared End-of-Track / beat boundary */
    uint64_t loop_tick = (max_eot_tick > max_note_tick) ? max_eot_tick : max_note_tick;
    if (!is_smpte && ppqn > 0u) {
        if (loop_tick == 0ULL) {
            loop_tick = (uint64_t)ppqn;
        } else if (max_eot_tick <= max_note_tick && (loop_tick % (uint64_t)ppqn) != 0ULL) {
            loop_tick = ((loop_tick / (uint64_t)ppqn) + 1ULL) * (uint64_t)ppqn;
        }
    }
    if (is_smpte) {
        seq->loop_sec = (double)loop_tick * smpte_sec_per_tick;
    } else {
        while (ti + 1u < t_cnt && tempos[ti + 1u].tick <= loop_tick) {
            ti++;
            uint64_t next_tick = tempos[ti].tick;
            if (next_tick > prev_tick) {
                cur_sec += ((double)(next_tick - prev_tick) * (double)cur_us_qn) / (1000000.0 * (double)ppqn);
                prev_tick = next_tick;
            }
            cur_us_qn = tempos[ti].us_per_qn;
        }
        if (loop_tick > prev_tick) {
            cur_sec += ((double)(loop_tick - prev_tick) * (double)cur_us_qn) / (1000000.0 * (double)ppqn);
            prev_tick = loop_tick;
        }
        seq->loop_sec = cur_sec;
    }
    if (seq->loop_sec <= 0.0 && seq->duration_sec > 0.0) seq->loop_sec = seq->duration_sec;

    free(notes);
    free(tempos);
    return seq;
}

void rata_midi_free_seq(RataMidiSeq* seq) {
    if (!seq) return;
    free(seq->events);
    free(seq);
}

int rata_midi_enum_inputs(RataMidiInputInfo* out, int max_out) {
    if (!out || max_out <= 0) return 0;
    UINT num = midiInGetNumDevs();
    int cnt = 0;
    for (UINT i = 0; i < num && cnt < max_out; ++i) {
        MIDIINCAPSW caps;
        memset(&caps, 0, sizeof(caps));
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) {
            out[cnt].id = (int)i;
            WideCharToMultiByte(CP_UTF8, 0, caps.szPname, -1, out[cnt].name, (int)sizeof(out[cnt].name), NULL, NULL);
            if (!out[cnt].name[0]) snprintf(out[cnt].name, sizeof(out[cnt].name), "MIDI Input %u", i + 1u);
            cnt++;
        }
    }
    return cnt;
}
