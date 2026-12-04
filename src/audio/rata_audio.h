#ifndef RATA_AUDIO_H
#define RATA_AUDIO_H

#include "../common/rata_types.h"

typedef struct RataAudioEngine RataAudioEngine;

/* Starts the real-time WASAPI audio thread reading st (atomic st->seq). */
RataAudioEngine* rata_audio_start(RataAppState* st);

/* Signals engine that routing, mutes, devices, buffer, or mode changed. */
void rata_audio_sync(RataAudioEngine* eng);

/* Stops the audio thread and releases all WASAPI streams cleanly. */
void rata_audio_stop(RataAudioEngine* eng);

#endif
