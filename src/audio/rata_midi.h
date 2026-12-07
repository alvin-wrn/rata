#ifndef RATA_MIDI_H
#define RATA_MIDI_H

#include "../common/rata_types.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct RataMidiEvent {
    double  time_sec;
    uint8_t note;
    uint8_t ch;             /* 0 .. 15 */
    bool    on;             /* every On has its Off: holders can count */
} RataMidiEvent;

typedef struct RataMidiSeq {
    uint32_t       count;
    double         duration_sec;
    double         loop_sec;
    bool           only_drums;      /* no notes outside channel 10 */
    wchar_t        path[260];
    RataMidiEvent* events;
} RataMidiSeq;

/* Parses a Standard MIDI File (.mid/.midi, Format 0/1/2, multi-track + tempo map) into a flat sorted timeline. */
RataMidiSeq* rata_midi_load_file(const wchar_t* path);

/* Frees a sequence returned by rata_midi_load_file. */
void rata_midi_free_seq(RataMidiSeq* seq);

/* Enumerates active Windows MIDI input devices via winmm. Returns count written. */
int rata_midi_enum_inputs(RataMidiInputInfo* out, int max_out);

#endif /* RATA_MIDI_H */
