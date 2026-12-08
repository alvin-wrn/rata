#include "common/rata_trigger.h"
#include "audio/rata_midi.h"
#include "ui/rata_hotkeys.h"

#include <hidsdi.h>
#include <hidpi.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_WANT  256
#define MAX_DOWN  64
#define MAX_QUEUE 128
#define MAX_HID   32
#define MAX_BTN   64
#define MAX_AXES  24

typedef struct Down {
    RataTrigger base;                      /* without what is held with it */
    int         n;                         /* of those told, in want */
    RataTrigger told[8];
    bool        seen;                      /* Windows also says it is down */
    bool        gone;                      /* and did not the last time */
} Down;

typedef struct Hid {
    HANDLE      h;                         /* of Raw Input */
    uint32_t    dev;                       /* vendor << 16 | product */
    PHIDP_PREPARSED_DATA pp;
    uint32_t    btn[MAX_BTN];              /* down: page << 16 | usage */
    int         n_btn;
    struct { uint16_t page, usage, size; LONG lo, hi; uint8_t rest; bool known; } ax[MAX_AXES];
    int         n_ax;
    bool        ready;
} Hid;

static struct {
    HANDLE       th;
    HWND         win, to;
    UINT         msg;
    SRWLOCK      lock;                     /* what follows */
    RataTrigger  want[MAX_WANT];
    int          n_want;
    bool         learn;
    Down         down[MAX_DOWN];
    int          n_down;
    RataTrigger  alone;                    /* learning: a modifier that may be meant by itself */
    RataTriggerEvent q[MAX_QUEUE];
    int          q_at, q_n;
    volatile LONG midi_gen;
    /* Its thread only */
    Hid          hid[MAX_HID];
    unsigned     listens;                  /* LISTEN_* */
    BYTE*        buf;
    UINT         cap;
} T;

enum { LISTEN_KEYS = 1, LISTEN_MOUSE = 2, LISTEN_HID = 4 };
#define WM_LISTEN (WM_APP + 1)

/* ---- what is pressed ------------------------------------------------------------------------- */

bool rata_trigger_same(const RataTrigger* a, const RataTrigger* b) {
    return a->kind == b->kind && a->mods == b->mods && a->code == b->code && a->dev == b->dev;
}

static bool has_mods(const RataTrigger* t) { return t->kind == RATA_TRIG_KEY || t->kind == RATA_TRIG_MOUSE; }

static bool same_base(const RataTrigger* a, const RataTrigger* b) {
    return a->kind == b->kind && a->code == b->code && a->dev == b->dev && (has_mods(a) || a->mods == b->mods);
}

static int bits(unsigned m) { int n = 0; for (; m; m >>= 1) n += (int)(m & 1u); return n; }

static void tell(const RataTrigger* t, bool down) {
    LARGE_INTEGER q;
    if (T.q_n >= MAX_QUEUE) return;
    QueryPerformanceCounter(&q);
    T.q[(T.q_at + T.q_n++) % MAX_QUEUE] = (RataTriggerEvent){ *t, down, q.QuadPart };
    PostMessageW(T.to, T.msg, 0, 0);
}

static unsigned mods_now(void) {
    return ((GetAsyncKeyState(VK_CONTROL) & 0x8000) ? (unsigned)MOD_CONTROL : 0u) | ((GetAsyncKeyState(VK_MENU) & 0x8000) ? (unsigned)MOD_ALT : 0u) |
           ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? (unsigned)MOD_SHIFT : 0u);
}

static unsigned mod_of(unsigned vk) {
    return vk == VK_LCONTROL || vk == VK_RCONTROL ? (unsigned)MOD_CONTROL : vk == VK_LMENU || vk == VK_RMENU ? (unsigned)MOD_ALT : vk == VK_LSHIFT || vk == VK_RSHIFT ? (unsigned)MOD_SHIFT : 0u;
}

static void let_go(int k) {
    for (int i = 0; i < T.down[k].n; ++i) tell(&T.down[k].told[i], false);
    T.down[k] = T.down[--T.n_down];
}

/* b: what it is, without Ctrl, Alt and Shift. Under the lock */
static void pressed(const RataTrigger* b, bool down) {
    int k = 0;
    while (k < T.n_down && !same_base(&T.down[k].base, b)) k++;
    if (!down) {
        if (k < T.n_down) let_go(k);
        if (T.learn && T.alone.kind && same_base(&T.alone, b)) { T.learn = false; tell(&T.alone, true); }
        return;
    }
    if (k < T.n_down || T.n_down >= MAX_DOWN) return;                    /* it repeats */
    Down* d = &T.down[T.n_down++];
    memset(d, 0, sizeof(*d));
    d->base = *b;
    const unsigned with = has_mods(b) ? mods_now() & ~(b->kind == RATA_TRIG_KEY ? mod_of(b->code) : 0u) : b->mods;
    if (T.learn) {
        RataTrigger t = *b;
        t.mods = (uint8_t)with;
        if (b->kind == RATA_TRIG_KEY && mod_of(b->code)) { T.alone = *b; T.alone.mods = 0u; return; }      /* when it is let go and nothing came with it */
        T.learn = false;
        tell(&t, true);
        return;
    }
    int best = -1;                                                       /* Ctrl+F8 before F8; F8 also with Shift held for something else */
    for (int i = 0; i < T.n_want; ++i) {
        const RataTrigger* w = &T.want[i];
        if (same_base(w, b) && (!has_mods(w) || (w->mods & ~with) == 0u) && (has_mods(w) ? bits(w->mods) : 0) > best) best = has_mods(w) ? bits(w->mods) : 0;
    }
    for (int i = 0; i < T.n_want && best >= 0 && d->n < 8; ++i) {
        const RataTrigger* w = &T.want[i];
        if (!same_base(w, b) || (has_mods(w) && ((w->mods & ~with) != 0u || bits(w->mods) != best))) continue;
        d->told[d->n++] = *w;
        tell(w, true);
    }
}

static void press(const RataTrigger* b, bool down) {
    AcquireSRWLockExclusive(&T.lock);
    pressed(b, down);
    ReleaseSRWLockExclusive(&T.lock);
}

/* ---- keyboard and mouse ------------------------------------------------------------------------ */

static void key(const RAWKEYBOARD* k) {
    UINT vk = k->VKey;
    if (vk == 0xFFu || !vk) return;
    if (vk == VK_SHIFT)        vk = MapVirtualKeyW(k->MakeCode, MAPVK_VSC_TO_VK_EX);
    else if (vk == VK_CONTROL) vk = (k->Flags & RI_KEY_E0) ? VK_RCONTROL : VK_LCONTROL;
    else if (vk == VK_MENU)    vk = (k->Flags & RI_KEY_E0) ? VK_RMENU : VK_LMENU;
    if (!vk || vk > 0xFEu) return;
    const RataTrigger t = { RATA_TRIG_KEY, 0u, (uint16_t)vk, 0u };
    press(&t, !(k->Flags & RI_KEY_BREAK));
}

static void mouse(const RAWMOUSE* m) {
    static const struct { USHORT dn, up; uint16_t vk; } kB[3] = {
        { RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, VK_MBUTTON }, { RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, VK_XBUTTON1 }, { RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, VK_XBUTTON2 } };
    for (int i = 0; i < 3; ++i) {
        const RataTrigger t = { RATA_TRIG_MOUSE, 0u, kB[i].vk, 0u };
        if (m->usButtonFlags & kB[i].dn) press(&t, true);
        if (m->usButtonFlags & kB[i].up) press(&t, false);
    }
}

/* What Windows took away without telling (the screen was locked, an elevated program came to the front): not down any more */
static void look_again(void) {
    AcquireSRWLockExclusive(&T.lock);
    for (int k = T.n_down - 1; k >= 0; --k) {
        Down* d = &T.down[k];
        if (!has_mods(&d->base)) continue;
        const bool is = (GetAsyncKeyState(d->base.code) & 0x8000) != 0;
        if (is) { d->seen = true; d->gone = false; continue; }
        if (!d->seen) continue;                                          /* a program keeps it from the others: only Raw Input knows */
        if (d->gone) let_go(k); else d->gone = true;
    }
    ReleaseSRWLockExclusive(&T.lock);
}

/* ---- HID: gamepads, pedals, headsets, button boxes ----------------------------------------------- */

static void hid_free(Hid* d) {
    free(d->pp);
    memset(d, 0, sizeof(*d));
}

/* Which of its values are axes, and their range */
static void hid_ready(Hid* d) {
    HIDP_CAPS c;
    HIDP_VALUE_CAPS v[64];
    USHORT n = 64;
    d->ready = true;
    if (!d->pp || HidP_GetCaps(d->pp, &c) != HIDP_STATUS_SUCCESS || !c.NumberInputValueCaps) return;
    if (HidP_GetValueCaps(HidP_Input, v, &n, d->pp) != HIDP_STATUS_SUCCESS) return;
    for (int i = 0; i < n && d->n_ax < MAX_AXES; ++i) {
        const USAGE a = v[i].IsRange ? v[i].Range.UsageMin : v[i].NotRange.Usage, b = v[i].IsRange ? v[i].Range.UsageMax : a;
        for (USAGE u = a; u <= b && d->n_ax < MAX_AXES; ++u) {
            if (!(v[i].UsagePage == 1u && u >= 0x30u && u <= 0x39u) && !(v[i].UsagePage == 2u && u >= 0xB0u && u <= 0xCFu)) continue;      /* X to Hat; throttle, accelerator, brake, clutch... */
            LONG lo = v[i].LogicalMin, hi = v[i].LogicalMax;
            if (hi <= lo) { lo = 0; hi = v[i].BitSize >= 31u ? 0x7FFFFFFF : (1L << v[i].BitSize) - 1; }       /* 16 bits without sign say -1 */
            d->ax[d->n_ax].size = v[i].BitSize;
            d->ax[d->n_ax].page = v[i].UsagePage; d->ax[d->n_ax].usage = u; d->ax[d->n_ax].lo = lo; d->ax[d->n_ax].hi = hi;
            d->n_ax++;
        }
    }
}

/* Where an axis rests (0 at its start, 1 in the middle, 2 at its end) is part of what is learned: a pedal is
   pressed when it leaves it by half of its way, a stick by six tenths, and let go a bit before */
static bool axis_down(double v, int rest, int way, bool was) {
    const double from = rest * 0.5, room = rest == 1 ? 0.5 : 1.0, go = (v - from) * way / room;
    return go > (rest == 1 ? (was ? 0.45 : 0.6) : (was ? 0.35 : 0.5));
}

static void hid_axis(Hid* d, int k, LONG raw) {
    const uint16_t usage = d->ax[k].usage;
    const LONG lo = d->ax[k].lo, hi = d->ax[k].hi;
    RataTrigger t = { RATA_TRIG_AXIS, (uint8_t)d->ax[k].page, usage, d->dev };
    if (usage == 0x39u && t.mods == 1u) {                                /* the hat: 8 ways from up, clockwise; out of its range: let go */
        const LONG steps = hi - lo + 1;
        const int  at = raw < lo || raw > hi ? -1 : (int)((raw - lo) * 8 / steps);
        for (int w = 0; w < 4; ++w) {
            t.code = (uint16_t)(usage | w << 8);
            press(&t, at >= 0 && (at == 2 * w || at == (2 * w + 7) % 8 || at == 2 * w + 1));
        }
        return;
    }
    const double v = (double)(raw - lo) / (double)(hi - lo);
    if (!d->ax[k].known) { d->ax[k].known = true; d->ax[k].rest = v < 0.25 ? 0u : v > 0.75 ? 2u : 1u; }

    AcquireSRWLockExclusive(&T.lock);
    RataTrigger look[MAX_WANT + 2];
    int n = 0;
    for (int i = 0; i < T.n_want; ++i) if (T.want[i].kind == RATA_TRIG_AXIS && T.want[i].dev == d->dev && T.want[i].mods == t.mods && (T.want[i].code & 0xFFu) == usage) look[n++] = T.want[i];
    for (int w = 0; w < 2 && T.learn; ++w) {
        if ((w && d->ax[k].rest == 0u) || (!w && d->ax[k].rest == 2u)) continue;
        t.code = (uint16_t)(usage | d->ax[k].rest << 8 | w << 10);
        look[n++] = t;
    }
    for (int i = 0; i < n; ++i) {
        bool was = false;
        for (int j = 0; j < T.n_down; ++j) was = was || same_base(&T.down[j].base, &look[i]);
        const bool is = axis_down(v, look[i].code >> 8 & 3, (look[i].code >> 10 & 1) ? -1 : 1, was);
        if (is != was) pressed(&look[i], is);
    }
    ReleaseSRWLockExclusive(&T.lock);
}

static void hid_report(Hid* d, const uint8_t* r, uint32_t len) {
    USAGE_AND_PAGE u[MAX_BTN];
    ULONG n = MAX_BTN;
    if (!d->ready) hid_ready(d);
    if (!d->pp) return;
    /* A device can have several kinds of report; only those of this one are told about, and buttons that are up are not in it */
    if (HidP_GetUsagesEx(HidP_Input, 0, u, &n, d->pp, (PCHAR)r, len) == HIDP_STATUS_SUCCESS) {
        uint32_t now[MAX_BTN];
        int      m = 0;
        for (ULONG i = 0; i < n; ++i) {
            if (!u[i].Usage || (u[i].UsagePage != 9u && u[i].UsagePage != 0x0Cu && u[i].UsagePage != 0x0Bu && u[i].UsagePage != 1u)) continue;
            now[m++] = (uint32_t)u[i].UsagePage << 16 | u[i].Usage;
        }
        for (int k = 0; k < 2; ++k) {                                    /* first those let go */
            const uint32_t *a = k ? now : d->btn, *b = k ? d->btn : now;
            const int na = k ? m : d->n_btn, nb = k ? d->n_btn : m;
            for (int i = 0; i < na; ++i) {
                bool in = false;
                for (int j = 0; j < nb && !in; ++j) in = a[i] == b[j];
                const RataTrigger t = { RATA_TRIG_BUTTON, (uint8_t)(a[i] >> 16), (uint16_t)a[i], d->dev };
                if (!in) press(&t, k == 1);
            }
        }
        memcpy(d->btn, now, sizeof(uint32_t) * (size_t)m);
        d->n_btn = m;
    }
    for (int k = 0; k < d->n_ax; ++k) {
        ULONG v = 0;
        if (HidP_GetUsageValue(HidP_Input, d->ax[k].page, 0, d->ax[k].usage, &v, d->pp, (PCHAR)r, len) != HIDP_STATUS_SUCCESS) continue;
        LONG s = (LONG)v;
        if (d->ax[k].lo < 0 && d->ax[k].size < 32u && (v >> (d->ax[k].size - 1u) & 1u)) s = (LONG)(v | ~0u << d->ax[k].size);      /* below zero */
        hid_axis(d, k, s);
    }
}

static Hid* hid_of(HANDLE h) {
    Hid* d = NULL;
    for (int i = 0; i < MAX_HID; ++i) {
        if (T.hid[i].h == h) return &T.hid[i];
        if (!T.hid[i].h && !d) d = &T.hid[i];
    }
    RID_DEVICE_INFO in = { .cbSize = sizeof(in) };
    UINT n = sizeof(in), len = 0;
    if (!d || !h || GetRawInputDeviceInfoW(h, RIDI_DEVICEINFO, &in, &n) == (UINT)-1 || in.dwType != RIM_TYPEHID) return NULL;
    if (GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, NULL, &len) != 0 || !len) return NULL;
    d->pp = (PHIDP_PREPARSED_DATA)malloc(len);
    if (!d->pp || GetRawInputDeviceInfoW(h, RIDI_PREPARSEDDATA, d->pp, &len) == (UINT)-1) { hid_free(d); return NULL; }
    d->h   = h;
    d->dev = in.hid.dwVendorId << 16 | (in.hid.dwProductId & 0xFFFFu);
    return d;
}

static void dev_gone(uint32_t dev, bool midi) {
    AcquireSRWLockExclusive(&T.lock);
    for (int k = T.n_down - 1; k >= 0; --k) if (T.down[k].base.dev == dev && (T.down[k].base.kind == RATA_TRIG_MIDI) == midi && !has_mods(&T.down[k].base)) let_go(k);
    ReleaseSRWLockExclusive(&T.lock);
}

void rata_trigger_hid_report(uint32_t dev, void* preparsed, const uint8_t* report, uint32_t len) {
    static Hid d;
    if (d.pp != preparsed) { memset(&d, 0, sizeof(d)); d.pp = (PHIDP_PREPARSED_DATA)preparsed; d.dev = dev; }
    hid_report(&d, report, len);
}

/* ---- MIDI ---------------------------------------------------------------------------------------- */

uint32_t rata_trigger_midi_id(const char* device) {
    uint32_t h = 2166136261u;
    for (; *device; ++device) h = (h ^ (uint8_t)*device) * 16777619u;
    return h ? h : 1u;
}

LONG rata_trigger_midi_gen(void) { return InterlockedCompareExchange(&T.midi_gen, 0, 0); }

bool rata_trigger_midi_wants(uint32_t id) {
    AcquireSRWLockShared(&T.lock);
    bool w = T.learn;
    for (int i = 0; i < T.n_want && !w; ++i) w = T.want[i].kind == RATA_TRIG_MIDI && (!id || T.want[i].dev == id);
    ReleaseSRWLockShared(&T.lock);
    return w;
}

void rata_trigger_midi(uint32_t id, uint32_t m) {
    const uint32_t st = m & 0xF0u, d1 = m >> 8 & 0x7Fu, d2 = m >> 16 & 0x7Fu;
    if (st != 0x80u && st != 0x90u && st != 0xB0u) return;
    if (st == 0xB0u && d1 >= 120u) return;                               /* not a control: all notes off and the like */
    const RataTrigger t = { RATA_TRIG_MIDI, 0u, (uint16_t)((st == 0xB0u ? 0xB0u : 0x90u) | (m & 0x0Fu) | d1 << 8), id };
    press(&t, st == 0x90u ? d2 > 0u : st == 0xB0u ? d2 >= 64u : false);
}

void rata_trigger_midi_gone(uint32_t id) { dev_gone(id, true); }

/* ---- its thread ---------------------------------------------------------------------------------- */

static void listen_to(void) {
    static const struct { USHORT page, usage; unsigned what; } kL[] = {
        { 1, 6, LISTEN_KEYS }, { 1, 2, LISTEN_MOUSE }, { 1, 4, LISTEN_HID }, { 1, 5, LISTEN_HID }, { 1, 8, LISTEN_HID }, { 1, 7, LISTEN_HID },      /* joystick, gamepad, several axes, keypad */
        { 2, 1, LISTEN_HID }, { 2, 4, LISTEN_HID }, { 2, 5, LISTEN_HID }, { 0x0C, 1, LISTEN_HID }, { 0x0B, 5, LISTEN_HID }, { 0x0B, 1, LISTEN_HID } };      /* simulators; volume and media keys; headsets and phones */
    unsigned want = 0u;
    AcquireSRWLockShared(&T.lock);
    if (T.learn) want = LISTEN_KEYS | LISTEN_MOUSE | LISTEN_HID;
    for (int i = 0; i < T.n_want; ++i) want |= T.want[i].kind == RATA_TRIG_KEY ? LISTEN_KEYS : T.want[i].kind == RATA_TRIG_MOUSE ? LISTEN_MOUSE : T.want[i].kind == RATA_TRIG_MIDI ? 0u : LISTEN_HID;
    if (T.n_down) want |= T.listens;                                     /* until it is let go */
    ReleaseSRWLockShared(&T.lock);
    for (size_t i = 0; i < sizeof(kL) / sizeof(kL[0]); ++i) {
        const bool on = (want & kL[i].what) != 0u;
        if (on == ((T.listens & kL[i].what) != 0u)) continue;
        RAWINPUTDEVICE d = { kL[i].page, kL[i].usage, on ? RIDEV_INPUTSINK | (kL[i].what == LISTEN_HID ? RIDEV_DEVNOTIFY : 0u) : RIDEV_REMOVE, on ? T.win : NULL };
        RegisterRawInputDevices(&d, 1, sizeof(d));                       /* each on its own: one that can't be does not take the others with it */
    }
    T.listens = want;
}

static LRESULT CALLBACK trigger_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INPUT) {
        UINT n = 0;
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, NULL, &n, sizeof(RAWINPUTHEADER)) == 0 && n) {
            if (n > T.cap) { BYTE* b = (BYTE*)realloc(T.buf, n); if (b) { T.buf = b; T.cap = n; } }
            RAWINPUT* r = (RAWINPUT*)(void*)T.buf;
            if (n <= T.cap && GetRawInputData((HRAWINPUT)lp, RID_INPUT, r, &n, sizeof(RAWINPUTHEADER)) == n) {
                if (r->header.dwType == RIM_TYPEKEYBOARD)   key(&r->data.keyboard);
                else if (r->header.dwType == RIM_TYPEMOUSE) mouse(&r->data.mouse);
                else if (r->header.dwType == RIM_TYPEHID) {
                    Hid* d = hid_of(r->header.hDevice);
                    for (DWORD i = 0; d && i < r->data.hid.dwCount; ++i) hid_report(d, r->data.hid.bRawData + (size_t)i * r->data.hid.dwSizeHid, r->data.hid.dwSizeHid);
                }
            }
        }
        return DefWindowProcW(w, msg, wp, lp);
    }
    if (msg == WM_INPUT_DEVICE_CHANGE) {
        for (int i = 0; i < MAX_HID && wp == GIDC_REMOVAL; ++i) if (T.hid[i].h && T.hid[i].h == (HANDLE)lp) { dev_gone(T.hid[i].dev, false); hid_free(&T.hid[i]); }
        return 0;
    }
    if (msg == WM_TIMER)  { look_again(); return 0; }
    if (msg == WM_LISTEN) { listen_to(); return 0; }
    if (msg == WM_CLOSE)  { DestroyWindow(w); PostQuitMessage(0); return 0; }
    return DefWindowProcW(w, msg, wp, lp);
}

static DWORD WINAPI trigger_main(LPVOID ready) {
    WNDCLASSW c;
    memset(&c, 0, sizeof(c));
    c.lpfnWndProc   = trigger_proc;
    c.hInstance     = GetModuleHandleW(NULL);
    c.lpszClassName = L"RataTrigger";
    RegisterClassW(&c);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);      /* it does next to nothing, and at once */
    T.win = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
    if (T.win) SetTimer(T.win, 1, 100, NULL);
    SetEvent((HANDLE)ready);
    MSG m;
    while (T.win && GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
    for (int i = 0; i < MAX_HID; ++i) hid_free(&T.hid[i]);
    free(T.buf);
    T.buf = NULL;
    T.cap = 0u;
    return 0;
}

bool rata_trigger_start(HWND to, UINT msg) {
    if (T.th) return true;
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    T.to  = to;
    T.msg = msg;
    T.th  = ready ? CreateThread(NULL, 0, trigger_main, ready, 0, NULL) : NULL;
    if (T.th) WaitForSingleObject(ready, 5000);
    if (ready) CloseHandle(ready);
    return T.th && T.win;
}

void rata_trigger_stop(void) {
    if (!T.th) return;
    if (T.win) PostMessageW(T.win, WM_CLOSE, 0, 0);
    WaitForSingleObject(T.th, 3000);
    CloseHandle(T.th);
    T.th  = NULL;
    T.win = NULL;
}

void rata_trigger_want(const RataTrigger* t, int n, bool learn) {
    if (n > MAX_WANT) n = MAX_WANT;
    AcquireSRWLockExclusive(&T.lock);
    if (learn != T.learn) memset(&T.alone, 0, sizeof(T.alone));
    if (learn) while (T.n_down) let_go(T.n_down - 1);
    if (n > 0) memcpy(T.want, t, sizeof(RataTrigger) * (size_t)n);
    T.n_want = n;
    T.learn  = learn;
    ReleaseSRWLockExclusive(&T.lock);
    InterlockedIncrement(&T.midi_gen);
    if (T.win) PostMessageW(T.win, WM_LISTEN, 0, 0);
}

bool rata_trigger_next(RataTriggerEvent* e) {
    AcquireSRWLockExclusive(&T.lock);
    const bool any = T.q_n > 0;
    if (any) { *e = T.q[T.q_at]; T.q_at = (T.q_at + 1) % MAX_QUEUE; T.q_n--; }
    ReleaseSRWLockExclusive(&T.lock);
    return any;
}

/* ---- names ---------------------------------------------------------------------------------------- */

static void hid_name(uint32_t dev, wchar_t* out, int cap) {
    static uint32_t s_dev;                                               /* the last one: it is asked for at each paint */
    static wchar_t  s_name[64];
    static DWORD    s_at;
    if (dev != s_dev || GetTickCount() - s_at > 5000u) {
        RAWINPUTDEVICELIST* l = NULL;
        UINT n = 0;
        s_dev = dev; s_at = GetTickCount(); s_name[0] = L'\0';
        if (GetRawInputDeviceList(NULL, &n, sizeof(*l)) == 0 && n) l = (RAWINPUTDEVICELIST*)malloc(sizeof(*l) * n);
        if (l) n = GetRawInputDeviceList(l, &n, sizeof(*l));
        for (UINT i = 0; l && n != (UINT)-1 && i < n && !s_name[0]; ++i) {
            RID_DEVICE_INFO in = { .cbSize = sizeof(in) };
            UINT sz = sizeof(in), len = 512;
            wchar_t path[512];
            if (l[i].dwType != RIM_TYPEHID || GetRawInputDeviceInfoW(l[i].hDevice, RIDI_DEVICEINFO, &in, &sz) == (UINT)-1) continue;
            if ((in.hid.dwVendorId << 16 | (in.hid.dwProductId & 0xFFFFu)) != dev || GetRawInputDeviceInfoW(l[i].hDevice, RIDI_DEVICENAME, path, &len) == (UINT)-1) continue;
            HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (h == INVALID_HANDLE_VALUE) continue;
            wchar_t p[128] = L"";
            if (HidD_GetProductString(h, p, sizeof(p) - 2u) && p[0]) swprintf(s_name, 64, L"%.60ls", p);
            CloseHandle(h);
        }
        free(l);
        if (!s_name[0]) swprintf(s_name, 64, L"device %04X:%04X", (unsigned)(dev >> 16), (unsigned)(dev & 0xFFFFu));
    }
    swprintf(out, (size_t)cap, L"%ls", s_name);
}

static void midi_name(uint32_t id, wchar_t* out, int cap) {
    RataMidiInputInfo l[RATA_MAX_MIDI_IN];
    static uint32_t s_id;
    static wchar_t  s_name[64];
    static DWORD    s_at;
    if (id != s_id || GetTickCount() - s_at > 5000u) {
        const int n = rata_midi_enum_inputs(l, RATA_MAX_MIDI_IN);
        s_id = id; s_at = GetTickCount();
        wcscpy(s_name, L"a MIDI device that is not there");
        for (int i = 0; i < n; ++i) if (rata_trigger_midi_id(l[i].name) == id) MultiByteToWideChar(CP_UTF8, 0, l[i].name, -1, s_name, 64);
    }
    swprintf(out, (size_t)cap, L"%ls", s_name);
}

void rata_trigger_name(const RataTrigger* t, wchar_t* out, int cap) {
    static const wchar_t* const kMod[6] = { L"Left Shift", L"Right Shift", L"Left Ctrl", L"Right Ctrl", L"Left Alt", L"Right Alt" };
    static const wchar_t* const kNote[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
    static const wchar_t* const kHat[4] = { L"up", L"right", L"down", L"left" };
    wchar_t who[72];
    out[0] = L'\0';
    if (t->kind == RATA_TRIG_KEY) {
        if (t->code >= VK_LSHIFT && t->code <= VK_RMENU) swprintf(out, (size_t)cap, L"%ls", kMod[t->code - VK_LSHIFT]);
        else rata_hotkey_name((uint16_t)(t->code | t->mods << 8), out, cap);
    } else if (t->kind == RATA_TRIG_MOUSE) {
        swprintf(out, (size_t)cap, L"%ls%ls%lsMouse %d", (t->mods & MOD_CONTROL) ? L"Ctrl+" : L"", (t->mods & MOD_ALT) ? L"Alt+" : L"", (t->mods & MOD_SHIFT) ? L"Shift+" : L"",
                 t->code == VK_MBUTTON ? 3 : t->code == VK_XBUTTON1 ? 4 : 5);
    } else if (t->kind == RATA_TRIG_BUTTON) {
        hid_name(t->dev, who, 72);
        if (t->mods == 0x0Bu && t->code == 0x2Fu)      swprintf(out, (size_t)cap, L"Mute button · %ls", who);
        else if (t->mods == 0x0Bu && t->code == 0x20u) swprintf(out, (size_t)cap, L"Call button · %ls", who);
        else if (t->mods == 9u)                        swprintf(out, (size_t)cap, L"Button %u · %ls", (unsigned)t->code, who);
        else                                           swprintf(out, (size_t)cap, L"Button %X.%X · %ls", (unsigned)t->mods, (unsigned)t->code, who);
    } else if (t->kind == RATA_TRIG_AXIS) {
        static const wchar_t* const kAx[9] = { L"X", L"Y", L"Z", L"Rx", L"Ry", L"Rz", L"Slider", L"Dial", L"Wheel" };
        const unsigned u = t->code & 0xFFu;
        hid_name(t->dev, who, 72);
        if (t->mods == 1u && u == 0x39u)      swprintf(out, (size_t)cap, L"Hat %ls · %ls", kHat[t->code >> 8 & 3], who);
        else if (t->mods == 1u && u >= 0x30u && u <= 0x38u) swprintf(out, (size_t)cap, L"%ls %ls · %ls", kAx[u - 0x30u], (t->code >> 10 & 1) ? L"−" : L"+", who);
        else                                  swprintf(out, (size_t)cap, L"Pedal %X · %ls", u, who);
    } else if (t->kind == RATA_TRIG_MIDI) {
        const unsigned d1 = t->code >> 8, ch = (t->code & 0x0Fu) + 1u;
        midi_name(t->dev, who, 72);
        if ((t->code & 0xF0u) == 0xB0u) swprintf(out, (size_t)cap, L"CC %u ch %u · %ls", d1, ch, who);
        else                            swprintf(out, (size_t)cap, L"%ls%d ch %u · %ls", kNote[d1 % 12u], (int)(d1 / 12u) - 1, ch, who);
    }
}
