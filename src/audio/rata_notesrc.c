#include "audio/rata_notesrc.h"

#include <math.h>
#include <string.h>

#define S(a, b, c, d, e, f, g) (uint16_t)((1u << a) | (1u << b) | (1u << c) | (1u << d) | (1u << e) | (1u << f) | (1u << g))
static const struct { uint16_t mask; const wchar_t* name; } kScales[RATA_SCALE_COUNT] = {
    [RATA_SCALE_IONIAN]     = { S(0, 2, 4, 5, 7, 9, 11), L"Ionian (Major)" },
    [RATA_SCALE_DORIAN]     = { S(0, 2, 3, 5, 7, 9, 10), L"Dorian" },
    [RATA_SCALE_PHRYGIAN]   = { S(0, 1, 3, 5, 7, 8, 10), L"Phrygian" },
    [RATA_SCALE_LYDIAN]     = { S(0, 2, 4, 6, 7, 9, 11), L"Lydian" },
    [RATA_SCALE_MIXOLYDIAN] = { S(0, 2, 4, 5, 7, 9, 10), L"Mixolydian" },
    [RATA_SCALE_AEOLIAN]    = { S(0, 2, 3, 5, 7, 8, 10), L"Aeolian (Minor)" },
    [RATA_SCALE_LOCRIAN]    = { S(0, 1, 3, 5, 6, 8, 10), L"Locrian" },
    [RATA_SCALE_HARM_MINOR] = { S(0, 2, 3, 5, 7, 8, 11), L"Harmonic Minor" },
    [RATA_SCALE_MEL_MINOR]  = { S(0, 2, 3, 5, 7, 9, 11), L"Melodic Minor" },
    [RATA_SCALE_MAJ_PENT]   = { S(0, 2, 4, 7, 9, 9, 9),  L"Major Pentatonic" },
    [RATA_SCALE_MIN_PENT]   = { S(0, 3, 5, 7, 10, 10, 10), L"Minor Pentatonic" },
};
#undef S

static int scale_of(RataAtScale s) { return (int)s >= 0 && (int)s < RATA_SCALE_COUNT ? (int)s : 0; }

uint16_t       rata_notesrc_scale_mask(RataAtScale s) { return kScales[scale_of(s)].mask; }
const wchar_t* rata_notesrc_scale_name(RataAtScale s) { return kScales[scale_of(s)].name; }

const wchar_t* rata_notesrc_key_name(int key)
{
    static const wchar_t* const kNames[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
    return kNames[((key % 12) + 12) % 12];
}

/* ---- MIDI file ---- */

static void file_rewind(RataNoteSrc* s, bool play)
{
    s->playing = play;
    s->cursor  = 0u;
    s->time = s->silence = 0.0;
    memset(s->on, 0, sizeof(s->on));
    memset(s->last, 0, sizeof(s->last));
    memset(s->cnt, 0, sizeof(s->cnt));
}

void rata_notesrc_reset(RataNoteSrc* s) { file_rewind(s, false); }

static void file_until(RataNoteSrc* s, double t)
{
    const RataMidiSeq* q = s->seq;
    for (; s->cursor < q->count && q->events[s->cursor].time_sec <= t; ++s->cursor) {
        const RataMidiEvent* e = &q->events[s->cursor];
        if (s->ch > 0 ? e->ch != s->ch - 1 : (e->ch == 9u && !q->only_drums)) continue;
        const uint8_t n = e->note & 0x7Fu;
        if (e->on) {
            if (s->cnt[n] < 255u) s->cnt[n]++;
            s->on[n >> 5] |= 1u << (n & 31u);
        } else if (s->cnt[n] > 0u && --s->cnt[n] == 0u) s->on[n >> 5] &= ~(1u << (n & 31u));
    }
}

static void file_step(RataNoteSrc* s, const RataNode* nd, const float* lr, uint32_t frames, uint32_t sr)
{
    float p = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        const float l = lr[i * 2u], r = lr[i * 2u + 1u], a = fabsf(l) > fabsf(r) ? l : r;
        p += a * a;
    }
    const bool   loud = sqrtf(p / (float)frames) >= powf(10.0f, nd->at_midi_trig_db / 20.0f);
    const double dt = (double)frames / (double)sr;
    if (!s->playing) {
        if (!loud) return;
        file_rewind(s, true);
    }
    s->silence = loud ? 0.0 : s->silence + dt;
    if (s->silence >= (double)nd->at_midi_wait_s) { file_rewind(s, false); return; }
    s->time += dt;
    const double loop = s->seq->loop_sec > 0.0 ? s->seq->loop_sec : s->seq->duration_sec;
    if (loop > 0.0 && s->time >= loop) {
        file_until(s, loop);
        s->time   = fmod(s->time, loop);
        s->cursor = 0u;
        memset(s->on, 0, sizeof(s->on));
        memset(s->cnt, 0, sizeof(s->cnt));
    }
    file_until(s, s->time);
    if (s->on[0] | s->on[1] | s->on[2] | s->on[3]) memcpy(s->last, s->on, sizeof(s->last));     /* a rest keeps the last notes */
}

/* ---- */

bool rata_notesrc_step(RataNoteSrc* s, const RataNode* nd, const RataMidiSeq* seq, const uint32_t held[4],
                       const float* lr, uint32_t frames, uint32_t sr, uint32_t out[4])
{
    memset(out, 0, 4u * sizeof(uint32_t));
    if (s->seq != seq || s->ch != nd->at_midi_ch) { s->seq = seq; s->ch = nd->at_midi_ch; file_rewind(s, false); }
    if (nd->at_mode == RATA_AT_MIDI_FILE) {
        if (seq && seq->count > 0u && frames > 0u) file_step(s, nd, lr, frames, sr);
        else s->playing = false;
        if (s->playing) memcpy(out, s->last, sizeof(s->last));
        return true;
    }
    if (s->playing) file_rewind(s, false);
    if (nd->at_mode == RATA_AT_MIDI_IN || nd->at_mode == RATA_AT_KEYBOARD) {
        if (held) memcpy(out, held, 4u * sizeof(uint32_t));
        return true;
    }
    uint32_t pcs = 0xFFFu;
    if (nd->at_mode == RATA_AT_SCALE) {
        const uint32_t m = rata_notesrc_scale_mask(nd->at_scale), k = (uint32_t)(((nd->at_key % 12) + 12) % 12);
        pcs = ((m << k) | (m >> (12u - k))) & 0xFFFu;
    }
    if (pcs & nd->at_note_mask) pcs &= nd->at_note_mask;            /* the ones switched off on the piano; all off: none is */
    for (int n = 0; n < 128; ++n) if (pcs >> (n % 12) & 1u) out[n >> 5] |= 1u << (n & 31);
    return false;
}
