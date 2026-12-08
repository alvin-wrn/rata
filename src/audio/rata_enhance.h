#ifndef RATA_ENHANCE_H
#define RATA_ENHANCE_H

/* The audio enhancements of Windows and of the driver (loudness, equalizers, speaker protection) of
   the devices some nodes ask to have as they are. They are turned off while RATA is open and put back
   as they were when it closes; a file remembers them, so a RATA that did not get to close puts them
   back the next time it starts. Windows makes every program open its sound on a device again when
   this changes, so it is only touched when it has to be. */

#include "common/rata_types.h"

void rata_enhance_start(const RataAppState* st);
/* What the map asks for now; cheap when it is what it was */
void rata_enhance_sync(const RataAppState* st);
/* Puts everything back; returns when it is done */
void rata_enhance_stop(void);
/* Windows did not let it be changed the last time */
bool rata_enhance_refused(void);

#endif
