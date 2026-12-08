#ifndef RATA_TRIGGER_H
#define RATA_TRIGGER_H

/* Keys, mouse buttons, pedals, gamepads, headset buttons and MIDI pads that do something in RATA, pressed
   and let go, whatever program has the focus. They are listened to on a thread of their own and not taken
   away from that program. What is pressed is told to a window, which asks for it with rata_trigger_next. */

#include <windows.h>
#include "common/rata_types.h"

typedef struct RataTriggerEvent {
    RataTrigger what;
    bool        down;
    int64_t     at;                        /* performance counter when it happened */
} RataTriggerEvent;

bool rata_trigger_start(HWND to, UINT msg);          /* msg is posted when there is something for rata_trigger_next */
void rata_trigger_stop(void);

/* The ones that matter now (copied). learn: tell the next thing that is pressed, whatever it is; until then
   nothing else is told, only that those which were down are not any more */
void rata_trigger_want(const RataTrigger* t, int n, bool learn);
bool rata_trigger_next(RataTriggerEvent* e);

bool rata_trigger_same(const RataTrigger* a, const RataTrigger* b);
/* "Ctrl+F8", "Mouse 4", "Button 3 · Foot Pedal" */
void rata_trigger_name(const RataTrigger* t, wchar_t* out, int cap);

/* From the MIDI devices, which the audio engine has open: which ones it has to, and what they say */
uint32_t rata_trigger_midi_id(const char* device);
bool     rata_trigger_midi_wants(uint32_t id);       /* 0: any of them */
LONG     rata_trigger_midi_gen(void);                /* changes when rata_trigger_midi_wants may say something else */
void     rata_trigger_midi(uint32_t id, uint32_t message);
void     rata_trigger_midi_gone(uint32_t id);

/* A report of a HID device; what it presses is told like the rest (for the tests) */
void rata_trigger_hid_report(uint32_t dev, void* preparsed, const uint8_t* report, uint32_t len);

#endif
