#include "ui/rata_hotkeys.h"
#include "common/rata_node.h"
#include "common/rata_variant.h"
#include "net/rata_share.h"

#include <stdio.h>
#include <string.h>

void rata_hotkey_name(uint16_t hk, wchar_t* out, int cap) {
    unsigned vk = hk & 0xFFu, mods = hk >> 8;
    wchar_t key[48] = L"";
    if (vk >= VK_F1 && vk <= VK_F24) {
        swprintf(key, 48, L"F%u", vk - VK_F1 + 1u);
    } else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        swprintf(key, 48, L"Num %u", vk - VK_NUMPAD0);
    } else {
        UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        bool ext = vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END || vk == VK_PRIOR ||
                   vk == VK_NEXT || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
                   vk == VK_DIVIDE || vk == VK_NUMLOCK;
        if (!sc || GetKeyNameTextW((LONG)((sc << 16) | (ext ? (1u << 24) : 0u)), key, 48) <= 0) {
            swprintf(key, 48, L"Key %02X", vk);
        }
    }
    swprintf(out, (size_t)cap, L"%ls%ls%ls%ls", (mods & MOD_CONTROL) ? L"Ctrl+" : L"", (mods & MOD_ALT) ? L"Alt+" : L"",
             (mods & MOD_SHIFT) ? L"Shift+" : L"", key);
}

bool rata_hotkey_global_ok(uint16_t hk) {
    unsigned vk = hk & 0xFFu, mods = hk >> 8;
    if (mods) return true;
    return (vk >= VK_F1 && vk <= VK_F24 && vk != VK_F12) || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
           vk == VK_PAUSE || vk == VK_SCROLL || vk == VK_INSERT || vk == VK_HOME || vk == VK_END ||
           vk == VK_PRIOR || vk == VK_NEXT;
}

int rata_piano_semitone(WPARAM wp, LPARAM lp) {
    /* Return semitone offset relative to C3 (48):
     * Top row Q..P = low/mid range (C3..E4 = 0..16),
     * Bottom row Z..M/,/./;/'/' = mid/high range (C4..E5 = 12..28). */
    bool is_ext = ((lp & (1 << 24)) != 0);
    if (!is_ext) {
        UINT sc = (UINT)((lp >> 16) & 0xFF);
        switch (sc) {
            case 0x10: return 0;  /* Q = C3  */
            case 0x03: return 1;  /* 2 = C#3 */
            case 0x11: return 2;  /* W = D3  */
            case 0x04: return 3;  /* 3 = D#3 */
            case 0x12: return 4;  /* E = E3  */
            case 0x13: return 5;  /* R = F3  */
            case 0x06: return 6;  /* 5 = F#3 */
            case 0x14: return 7;  /* T = G3  */
            case 0x07: return 8;  /* 6 = G#3 */
            case 0x15: return 9;  /* Y = A3  */
            case 0x08: return 10; /* 7 = A#3 */
            case 0x16: return 11; /* U = B3  */
            case 0x17: return 12; /* I = C4  */
            case 0x0A: return 13; /* 9 = C#4 */
            case 0x18: return 14; /* O = D4  */
            case 0x0B: return 15; /* 0 = D#4 */
            case 0x19: return 16; /* P = E4  */

            case 0x2C: return 12; /* Z = C4  */
            case 0x1F: return 13; /* S = C#4 */
            case 0x2D: return 14; /* X = D4  */
            case 0x20: return 15; /* D = D#4 */
            case 0x2E: return 16; /* C = E4  */
            case 0x2F: return 17; /* V = F4  */
            case 0x22: return 18; /* G = F#4 */
            case 0x30: return 19; /* B = G4  */
            case 0x23: return 20; /* H = G#4 */
            case 0x31: return 21; /* N = A4  */
            case 0x24: return 22; /* J = A#4 */
            case 0x32: return 23; /* M = B4  */
            case 0x33: return 24; /* , = C5  */
            case 0x26: return 25; /* L = C#5 */
            case 0x34: return 26; /* . = D5  */
            case 0x27: return 27; /* ; / N~ = D#5 */
            case 0x35: return 28; /* / / - = E5 */
            default: break;
        }
    }
    switch (wp) {
        case 'Q': return 0;  case '2': return 1;  case 'W': return 2;  case '3': return 3;  case 'E': return 4;
        case 'R': return 5;  case '5': return 6;  case 'T': return 7;  case '6': return 8;  case 'Y': return 9;
        case '7': return 10; case 'U': return 11; case 'I': return 12; case '9': return 13; case 'O': return 14;
        case '0': return 15; case 'P': return 16;
        case 'Z': return 12; case 'S': return 13; case 'X': return 14; case 'D': return 15; case 'C': return 16;
        case 'V': return 17; case 'G': return 18; case 'B': return 19; case 'H': return 20; case 'N': return 21;
        case 'J': return 22; case 'M': return 23; case VK_OEM_COMMA: return 24; case 'L': return 25;
        case VK_OEM_PERIOD: return 26; case VK_OEM_1: case VK_OEM_3: return 27;
        case VK_OEM_2: case VK_OEM_MINUS: return 28;
        default: return -1;
    }
}

bool rata_hotkey_is_modifier(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
           vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_LMENU || vk == VK_RMENU || vk == VK_CAPITAL || vk == VK_APPS;
}

/* A piano key: no Ctrl (the piano lets Ctrl shortcuts through) and on one of its keys */
static bool piano_takes(uint16_t hk) {
    if ((hk >> 8) & MOD_CONTROL) return false;
    UINT vk = hk & 0xFFu;
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    return rata_piano_semitone((WPARAM)vk, (LPARAM)((sc & 0xFFu) << 16)) >= 0;
}

static bool is_layout_view(const RataAppState* st, int node, int pin) {
    return pin == 0 && node >= 0 && node < RATA_MAX_NODES && (st->nodes[node].used || st->nodes[node].parked) &&
           st->nodes[node].kind == RATA_NODE_LAYOUT;
}

static void layout_desc(const RataAppState* st, int src, int dst, char* desc, int cap) {
    const char* sn = (src >= 0 && src < RATA_MAX_NODES) ? st->nodes[src].name : "";
    snprintf(desc, (size_t)cap, "the view of %s in %s", sn, st->nodes[dst].name);
}

bool rata_hotkey_owner(const RataAppState* st, uint16_t hk, const RataHotkeyOwner* self, RataHotkeyOwner* out,
                       char* desc, int cap) {
    if (!st || !hk) return false;
    RataHotkeyOwner none = { RATA_HKO_NONE, -1, -1 };
    if (!self) self = &none;
    char tmp[8];
    if (!desc || cap <= 0) { desc = tmp; cap = (int)sizeof(tmp); }
    desc[0] = '\0';
    /* Variant positions */
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &st->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos && p < RATA_VARIANT_MAX_POS; ++p) {
            if (va->hotkey[p] != hk || (self->kind == RATA_HKO_POSITION && self->a == v && self->b == p)) continue;
            char lbl[RATA_VARIANT_POS_NAME];
            rata_variant_pos_label(va, p, lbl, (int)sizeof(lbl));
            if (va->pos_name[p][0]) snprintf(desc, (size_t)cap, "%s in %s", lbl, va->name);
            else                    snprintf(desc, (size_t)cap, "position %s of %s", lbl, va->name);
            if (out) { out->kind = RATA_HKO_POSITION; out->a = v; out->b = p; }
            return true;
        }
    }
    /* Layout views: plain wires (every position's) and port wires into a Layout */
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if ((!wr->used && !wr->parked) || wr->derived || wr->vid_hotkey != hk) continue;
        if (self->kind == RATA_HKO_VIEW && self->b == 0 && self->a == w) continue;
        if (!is_layout_view(st, wr->dst_node, wr->dst_pin)) continue;
        layout_desc(st, wr->src_node, wr->dst_node, desc, cap);
        if (out) { out->kind = RATA_HKO_VIEW; out->a = w; out->b = 0; }
        return true;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        const RataPortWire* p = &st->pwires[i];
        if (!p->used || p->props.vid_hotkey != hk) continue;
        if (self->kind == RATA_HKO_VIEW && self->b == 1 && self->a == i) continue;
        /* a port wire into a Layout: an inner one from Variant In, an outer one from the Variant node */
        bool into = (p->inner ? p->side == 0 : p->side == 1) && is_layout_view(st, p->node, p->node_pin);
        if (!into) continue;
        int src = p->inner ? rata_variant_node(st, p->variant, RATA_NODE_VAR_IN) : rata_variant_node(st, p->variant, RATA_NODE_VARIANT);
        layout_desc(st, src, p->node, desc, cap);
        if (out) { out->kind = RATA_HKO_VIEW; out->a = i; out->b = 1; }
        return true;
    }
    /* What flips the mute of a source */
    for (int i = 0; i < rata_top.nodes && self->kind != RATA_HKO_MUTE; ++i) {
        const RataNode* nd = &st->nodes[i];
        if ((!nd->used && !nd->parked) || nd->mute_by.kind != RATA_TRIG_KEY || (nd->mute_by.code | nd->mute_by.mods << 8) != hk || !rata_node_is_source(nd->kind) || !rata_share_mine(nd->mute_own)) continue;
        snprintf(desc, (size_t)cap, "the mute of %s", nd->name);
        if (out) { out->kind = RATA_HKO_MUTE; out->a = i; out->b = -1; }
        return true;
    }
    /* The QWERTY piano of an Auto-Tune or Vocoder in Keyboard mode */
    if (piano_takes(hk)) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* nd = &st->nodes[i];
            if (!rata_node_plays_keyboard(nd)) continue;
            snprintf(desc, (size_t)cap, "the keyboard piano of %s", nd->name);
            if (out) { out->kind = RATA_HKO_PIANO; out->a = i; out->b = -1; }
            return true;
        }
    }
    return false;
}