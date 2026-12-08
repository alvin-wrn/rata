#ifndef RATA_NOTESRC_H
#define RATA_NOTESRC_H

/* Where Auto-Tune and Vocoder take their notes from: every note, a scale, a MIDI file that plays
   along with the sound, a MIDI device or the computer's keyboard (the at_* settings of the node). */

#include "../common/rata_types.h"
#include "rata_midi.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct RataNoteSrc {
    const RataMidiSeq* seq;
    int      ch;
    bool     playing;
    uint32_t cursor;
    double   time, silence;
    uint32_t on[4], last[4];        /* notes of the file now, and the last ones there were */
    uint8_t  cnt[128];
} RataNoteSrc;

/* What Auto-Tune or Vocoder are doing */
typedef struct RataNoteStatus {
    bool  playing;                  /* the MIDI file runs */
    bool  chord;                    /* several notes are heard at once (Auto-Tune) */
    int   note;                     /* where the sound is taken to, or the lowest note that sounds; -1 = none */
    int   count;                    /* how many sound */
    float in, out;                  /* MIDI notes heard and given, with decimals; 0 = none */
    float shift;                    /* semitones */
} RataNoteStatus;

void rata_notesrc_reset(RataNoteSrc* s);
/* One block, of the sound lr (it starts the file). seq: the MIDI file, or NULL; held: notes of the device or
   the keyboard. out receives the notes; returns true when they are being played (MIDI, keyboard),
   false when they are the ones allowed (Chromatic, Scale). */
bool rata_notesrc_step(RataNoteSrc* s, const RataNode* nd, const RataMidiSeq* seq, const uint32_t held[4],
                       const float* lr, uint32_t frames, uint32_t sr, uint32_t out[4]);

uint16_t       rata_notesrc_scale_mask(RataAtScale scale);      /* from its key */
const wchar_t* rata_notesrc_key_name(int key);
const wchar_t* rata_notesrc_scale_name(RataAtScale scale);

#endif /* RATA_NOTESRC_H */
