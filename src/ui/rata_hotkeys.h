#ifndef RATA_HOTKEYS_H
#define RATA_HOTKEYS_H

/* Keys RATA listens to: Layout view keys (vid_hotkey of a wire or port wire into a Layout),
   variant position keys, the keys that flip the mute of a source and the QWERTY piano of Auto-Tune and Vocoder nodes in Keyboard mode. One key,
   one job: before a key is given to something, rata_hotkey_owner says who holds it already.
   Key format: low byte virtual key, high byte MOD_ALT / MOD_CONTROL / MOD_SHIFT. */

#include <windows.h>
#include "common/rata_types.h"

/* "Ctrl+Shift+F5" */
void rata_hotkey_name(uint16_t hk, wchar_t* out, int cap);
/* A key registered with Windows (works while another program has the focus): with Ctrl, Alt
   or Shift, or an F-key / numpad / navigation key that no app types with */
bool rata_hotkey_global_ok(uint16_t hk);
/* Shift, Ctrl, Alt, Win, Caps Lock, Menu: wait for the key that comes with them */
bool rata_hotkey_is_modifier(WPARAM vk);
/* QWERTY piano: semitone above C3 of a key (scan code in lp bits 16..23), -1 when not a piano key */
int  rata_piano_semitone(WPARAM vk, LPARAM lp);

typedef enum RataHotkeyOwnerKind {
    RATA_HKO_NONE = 0,
    RATA_HKO_VIEW,       /* a = wire (b = 0) or port wire (b = 1) */
    RATA_HKO_POSITION,   /* a = variant slot, b = position */
    RATA_HKO_PIANO,      /* a = Auto-Tune or Vocoder node */
    RATA_HKO_MUTE        /* a = source node whose mute it flips. Several can have the same one */
} RataHotkeyOwnerKind;

typedef struct RataHotkeyOwner {
    int kind;            /* RataHotkeyOwnerKind */
    int a, b;
} RataHotkeyOwner;

/* Who holds hk already, leaving out `self` (what the key is being given to, may be NULL).
   desc gets a short UTF-8 description of the owner ("position Intro of Variant 1"). */
bool rata_hotkey_owner(const RataAppState* st, uint16_t hk, const RataHotkeyOwner* self, RataHotkeyOwner* out,
                       char* desc, int cap);

#endif
