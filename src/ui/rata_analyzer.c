#include "ui/rata_analyzer.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"
#include "audio/rata_audio.h"
#include "audio/processors/rata_proc.h"
#include "video/rata_screen.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define AN_PI      3.14159265358979323846
#define FFT_MAX    16384
#define SPEC_COLS  1024
#define SG_ROWS    200                  /* spectrogram history: 5 s at 40 rows a second */
#define SG_RATE    40.0f
#define SQ_MAX     280                  /* goniometer / vectorscope side, at most */
#define TAP_MAX    RATA_AUDIO_TAP_FRAMES   /* g_tap holds the whole ring */
#define TAP_READ   (RATA_AUDIO_TAP_FRAMES - 4096u)   /* read at most: clear of the block being written */
#define LD_SHOW    300                  /* loudness history on screen: 30 s of 100 ms blocks */
#define VW_MAX_W   1024
#define VW_MAX_H   200
#define SCR_COLS_MAX 1920                /* widest analysis frame (RATA_SCREEN_ANALYSIS_MAX_PX) */

/* ---- state of the analyzer on screen ------------------------------------------------------ */

typedef struct AnState {
    int       node, kind, type;
    ULONGLONG last_ms;
    uint32_t  start_wpos, last_wpos;
    float     dt;
    /* spectrum */
    int       spec_w;
    float     spec[2][SPEC_COLS], peak[2][SPEC_COLS];
    bool      spec_live;
    uint8_t   sg[SG_ROWS][SPEC_COLS];  /* dB + 200, newest row at sg_head */
    float     sg_cur[SPEC_COLS], sg_t;
    int       sg_head, sg_n;
    /* waveform */
    uint32_t  wf_n, wf_off, wf_sr;
    bool      wf_have;
    /* goniometer */
    int       gon_side;
    float     gon[SQ_MAX * SQ_MAX];
    float     gon_env, s_lr, s_ll, s_rr;
    /* loudness (the meter runs in the audio thread; these are the display's ballistics) */
    LONG      ld_seen;
    float     pk[2], pk_hold[2], pk_hold_t[2];
    RECT      ld_reset;                 /* the Integrated box: a click starts it over */
    struct RataAudioEngine* ld_audio;
    int       ld_node;
    /* tonality (key / scale): smoothed quarter-tone chromagram and the last detection */
    float     ton_c24[24];              /* 0 = C, 2 units per semitone; a rolling average */
    float     ton_env;                  /* smoothed spectral level, for the silence gate */
    bool      ton_have;
    int       ton_tonic, ton_scale, ton_alt_tonic, ton_alt_scale;
    float     ton_conf, ton_alt_conf, ton_neutral;
} AnState;

static AnState  g_an = { .node = -1 };
static bool     g_tap_used;            /* this paint pointed the tap at an analyzer */
static bool     g_video_drawn;         /* this paint drew a video analyzer (keeps g_full alive) */
static bool     g_audio_drawn;         /* this paint drew an audio analyzer */
static float    g_tap[TAP_MAX * 2u];
static float    g_re[FFT_MAX], g_im[FFT_MAX];
static float    g_win[FFT_MAX];
static int      g_win_n;
static float    g_tw_c[FFT_MAX / 2], g_tw_s[FFT_MAX / 2];
static bool     g_tw_ready;
static float    g_pow[2][FFT_MAX / 2 + 1];
static double   g_cum[FFT_MAX / 2 + 2];
static uint32_t g_img[RATA_SCREEN_PREVIEW_MAX_W * RATA_SCREEN_PREVIEW_MAX_H];
static uint32_t* g_full;               /* analysis frame at output resolution (allocated on first use) */
static uint32_t g_full_seq = 0xFFFFFFFFu;   /* the frame g_full holds */
static uint32_t g_frame_id;            /* bumped whenever the picture being measured changes */
static float    g_acc[3][VW_MAX_W * VW_MAX_H];

static const COLORREF kColB  = RGB(92, 176, 255);
static const COLORREF kColR  = RGB(240, 86, 86);
static const COLORREF kColG  = RGB(86, 214, 120);
static const COLORREF kColBl = RGB(92, 140, 255);
static const COLORREF kColOk = RGB(86, 200, 128);

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float db_of(float lin) { return 20.0f * log10f(lin > 1e-12f ? lin : 1e-12f); }

static void flush_text(RataSurface* s, RECT r, const wchar_t* t, COLORREF c, HFONT f, UINT fmt) {
    GdiFlush();
    rata_draw_text(s->hdc, r, t, c, f, fmt);
    GdiFlush();
}

static void frame_box(RataSurface* s, const RataTheme* th, RECT r) {
    rata_fill_round_rect(s, r, 4.0f, th->bg_canvas, th->border, 0.8f);
}

static void hline(RataSurface* s, int x0, int x1, int y, COLORREF c, float a) {
    rata_fill_rect(s, (RECT){ x0, y, x1, y + 1 }, c, a);
}
static void vline(RataSurface* s, int x, int y0, int y1, COLORREF c, float a) {
    rata_fill_rect(s, (RECT){ x, y0, x + 1, y1 }, c, a);
}

static void circle_outline(RataSurface* s, float cx, float cy, float r, COLORREF c, float a) {
    const int n = 96;
    for (int i = 0; i < n; ++i) {
        float a0 = (float)(2.0 * AN_PI * i / n), a1 = (float)(2.0 * AN_PI * (i + 1) / n);
        rata_draw_line_aa(s, cx + r * cosf(a0), cy + r * sinf(a0), cx + r * cosf(a1), cy + r * sinf(a1), 1.0f, c, a);
    }
}

/* Starts over when another node (or another analyzer type) is on screen. */
static void an_begin(const RataNode* nd, int idx, struct RataAudioEngine* audio) {
    ULONGLONG now = GetTickCount64();
    if (g_an.node != idx || g_an.kind != (int)nd->kind || g_an.type != nd->proc_type) {
        memset(&g_an, 0, sizeof(g_an));
        g_an.node = idx;
        g_an.kind = (int)nd->kind;
        g_an.type = nd->proc_type;
        g_an.last_ms = now;
        g_an.pk[0] = g_an.pk[1] = g_an.pk_hold[0] = g_an.pk_hold[1] = -200.0f;
        g_an.ld_seen = -1;
        if (audio) {
            uint32_t sr = 0;
            g_an.start_wpos = g_an.last_wpos = rata_audio_tap_read(audio, NULL, 0, &sr);
        }
    }
    g_an.dt = clampf((float)(now - g_an.last_ms) * 0.001f, 0.0f, 0.25f);
    g_an.last_ms = now;
}

/* The newest n frames into g_tap; frames from before this analyzer came on screen read as silence. */
static uint32_t tap_fetch(struct RataAudioEngine* audio, uint32_t n, uint32_t* sr) {
    if (n > TAP_READ) n = TAP_READ;
    uint32_t end = rata_audio_tap_read(audio, g_tap, n, sr);
    uint32_t avail = end - g_an.start_wpos;
    if (avail < n) memset(g_tap, 0, (size_t)(n - avail) * 2u * sizeof(float));
    return end;
}

/* ---- tiny thread pool (Win32, dependency-free): a blocking parallel-for over an index range.
   Spreads the heaviest per-frame video measurement (palette k-means) across the machine's cores.
   Workers live for the life of the process and idle on an event between jobs. ------------------ */
#define TP_MAX 16
typedef struct { HANDLE go, done, th; int lo, hi, idx; void (*fn)(int, int, int, void*); void* ctx; } TpWorker;
static TpWorker g_tp[TP_MAX];
static int      g_tp_n;
static bool     g_tp_ready;

static DWORD WINAPI tp_main(LPVOID p) {
    TpWorker* w = (TpWorker*)p;
    for (;;) {
        WaitForSingleObject(w->go, INFINITE);
        if (w->fn) w->fn(w->lo, w->hi, w->idx, w->ctx);
        SetEvent(w->done);
    }
    return 0;   /* not reached: the worker idles here for the life of the process */
}
static void tp_init(void) {
    if (g_tp_ready) return;
    g_tp_ready = true;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int n = (int)si.dwNumberOfProcessors;
    if (n > TP_MAX) n = TP_MAX;
    if (n < 1) n = 1;
    g_tp_n = 1;
    for (int i = 0; i < n; ++i) {
        g_tp[i].idx = i;
        g_tp[i].go = CreateEvent(NULL, FALSE, FALSE, NULL);
        g_tp[i].done = CreateEvent(NULL, FALSE, FALSE, NULL);
        g_tp[i].th = (g_tp[i].go && g_tp[i].done) ? CreateThread(NULL, 0, tp_main, &g_tp[i], 0, NULL) : NULL;
        if (!g_tp[i].th) break;
        g_tp_n = i + 1;
    }
}
/* Runs fn(lo, hi, worker_index, ctx) over [0,total) split into chunks; returns the chunk count. */
static int parallel_for(int total, void (*fn)(int, int, int, void*), void* ctx) {
    if (total <= 0) return 0;
    tp_init();
    int n = g_tp_n;
    if (n <= 1 || total < 8192) { fn(0, total, 0, ctx); return 1; }
    if (n > total) n = total;
    HANDLE dones[TP_MAX];
    int per = (total + n - 1) / n, used = 0;
    for (int i = 0; i < n; ++i) {
        int lo = i * per, hi = lo + per;
        if (hi > total) hi = total;
        if (lo >= hi) break;
        g_tp[i].lo = lo; g_tp[i].hi = hi; g_tp[i].fn = fn; g_tp[i].ctx = ctx;
        dones[used++] = g_tp[i].done;
        SetEvent(g_tp[i].go);
    }
    WaitForMultipleObjects((DWORD)used, dones, TRUE, INFINITE);
    return used;
}

/* ---- FFT --------------------------------------------------------------------------------- */

static void fft_prepare(int n) {
    if (!g_tw_ready) {
        for (int k = 0; k < FFT_MAX / 2; ++k) {
            g_tw_c[k] = (float)cos(2.0 * AN_PI * k / FFT_MAX);
            g_tw_s[k] = (float)-sin(2.0 * AN_PI * k / FFT_MAX);
        }
        g_tw_ready = true;
    }
    if (g_win_n != n) {
        for (int i = 0; i < n; ++i) g_win[i] = (float)(0.5 - 0.5 * cos(2.0 * AN_PI * i / n));
        g_win_n = n;
    }
}

static void fft_run(float* re, float* im, int n) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int half = len >> 1, stride = FFT_MAX / len;
        for (int i = 0; i < n; i += len) {
            for (int k = 0; k < half; ++k) {
                float wr = g_tw_c[k * stride], wi = g_tw_s[k * stride];
                int a = i + k, b = a + half;
                float xr = re[b] * wr - im[b] * wi;
                float xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr;        im[a] += xi;
            }
        }
    }
}

/* ---- audio: spectrum ----------------------------------------------------------------------- */

static COLORREF sg_color(float t) {
    static const float kStop[5][4] = { { 0.00f, 24, 20, 48 }, { 0.30f, 76, 42, 150 }, { 0.55f, 196, 62, 112 },
                                       { 0.80f, 250, 152, 52 }, { 1.00f, 255, 242, 176 } };
    int i = 0;
    while (i < 3 && t > kStop[i + 1][0]) ++i;
    float u = clampf((t - kStop[i][0]) / (kStop[i + 1][0] - kStop[i][0]), 0.0f, 1.0f);
    return RGB((int)(kStop[i][1] + (kStop[i + 1][1] - kStop[i][1]) * u),
               (int)(kStop[i][2] + (kStop[i + 1][2] - kStop[i][2]) * u),
               (int)(kStop[i][3] + (kStop[i + 1][3] - kStop[i][3]) * u));
}

/* Spectrogram: the same frequency axis as the curve, newest row on top, the last 5 s down. */
static void sg_draw(RataSurface* s, const RataTheme* th, HFONT f_sm, RECT r, int w, float dlo, float dhi, int px) {
    frame_box(s, th, r);
    int H = r.bottom - r.top - 2;
    if (H < 4) return;
    float span = dhi - dlo;
    COLORREF lut[64];
    for (int i = 0; i < 64; ++i) lut[i] = sg_color((float)i / 63.0f);
    for (int yy = 0; yy < H; ++yy) {
        int age = (int)((float)yy * (float)SG_ROWS / (float)H);
        if (age >= g_an.sg_n) break;
        const uint8_t* row = g_an.sg[(g_an.sg_head - age + SG_ROWS) % SG_ROWS];
        for (int x = 0; x < w; ++x) {
            float u = ((float)row[x] - 200.0f - dlo) / span;
            if (u <= 0.02f) continue;
            rata_blend_px(s, r.left + 1 + x, r.top + 1 + yy, lut[(int)(clampf(u, 0.0f, 1.0f) * 63.0f)], 1.0f);
        }
    }
    int secs = (int)((float)SG_ROWS / SG_RATE);
    for (int sc = 0; sc <= secs; ++sc) {
        int gy = r.top + 1 + (int)((float)sc * SG_RATE * (float)H / (float)SG_ROWS);
        if (gy > r.bottom - 2) gy = r.bottom - 2;
        hline(s, r.left - 4, r.left, gy, th->border_strong, 0.8f);
        wchar_t t[12];
        if (sc == 0) wcscpy(t, L"now"); else swprintf(t, 12, L"-%ds", sc);
        if (sc > 0 && gy + 8 > r.bottom) continue;   /* the tick stays; its label would sit on the one above */
        int ty = gy - 8 < r.top ? r.top : gy - 8;
        flush_text(s, (RECT){ px + 2, ty, r.left - 6, ty + 16 }, t, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    }
}

static int spectrum_render(RataSurface* s, const RataTheme* th, HFONT f_sm, struct RataAudioEngine* audio,
                           const RataNode* nd, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    static const int kSizes[4] = { 2048, 4096, 8192, 16384 };
    static const float kOct[5] = { 0.0f, 1.0f / 24.0f, 1.0f / 12.0f, 1.0f / 6.0f, 1.0f / 3.0f };
    int n = kSizes[(int)clampf(v[RATA_ASPC_SIZE], 0.0f, 3.0f)];
    int chm = (int)v[RATA_ASPC_CHANNELS];
    int nch = chm == RATA_ASPC_CH_SUM ? 1 : 2;
    float flo = v[RATA_ASPC_F_LO], fhi = v[RATA_ASPC_F_HI];
    float dlo = v[RATA_ASPC_FLOOR], dhi = v[RATA_ASPC_CEIL];
    /* nothing exists above Nyquist: the axis ends there whatever the range asks */
    uint32_t sr = 48000;
    if (audio) rata_audio_tap_read(audio, NULL, 0, &sr);
    float nyq = 0.5f * (float)sr;
    bool cut = fhi > nyq;
    if (cut) fhi = nyq;
    if (flo > fhi * 0.5f) flo = fhi * 0.5f;
    if (fhi < flo * 2.0f) fhi = flo * 2.0f;
    if (dhi < dlo + 12.0f) dhi = dlo + 12.0f;

    int view = (int)clampf(v[RATA_ASPC_VIEW], 0.0f, 2.0f);
    bool show_curve = view != RATA_ASPC_VIEW_SPECTROGRAM;
    RECT pr = { px + 44, y, px + pw - 14, y + (view == RATA_ASPC_VIEW_BOTH ? 150 : 190) };
    int w = pr.right - pr.left - 2;
    if (w > SPEC_COLS) w = SPEC_COLS;
    if (w < 16) return y;
    if (g_an.spec_w != w) {
        g_an.spec_w = w;
        g_an.sg_n = 0;
        for (int c = 0; c < 2; ++c)
            for (int x = 0; x < SPEC_COLS; ++x) g_an.spec[c][x] = g_an.peak[c][x] = -200.0f;
    }

    bool frozen = v[RATA_ASPC_FREEZE] >= 0.5f;
    if (!frozen) {
        tap_fetch(audio, (uint32_t)n, &sr);
        fft_prepare(n);
        float df = (float)sr / (float)n;
        float norm = 4.0f / ((float)n * (float)n * 0.25f);   /* Hann: sum = n/2; full-scale sine = 0 dB */
        float oct = kOct[(int)clampf(v[RATA_ASPC_SMOOTH], 0.0f, 4.0f)];
        float lr = log2f(fhi / flo);
        float fall = 60.0f / fmaxf(0.02f, v[RATA_ASPC_FALL] * 0.001f) * g_an.dt;
        float slope = v[RATA_ASPC_SLOPE];
        int half = n / 2;
        for (int c = 0; c < nch; ++c) {
            for (int i = 0; i < n; ++i) {
                float l = g_tap[i * 2], r = g_tap[i * 2 + 1], x;
                if (chm == RATA_ASPC_CH_LR) x = c ? r : l;
                else if (chm == RATA_ASPC_CH_MIDSIDE) x = c ? 0.5f * (l - r) : 0.5f * (l + r);
                else x = 0.5f * (l + r);
                g_re[i] = x * g_win[i];
                g_im[i] = 0.0f;
            }
            fft_run(g_re, g_im, n);
            g_cum[0] = 0.0;
            for (int k = 0; k <= half; ++k) {
                g_pow[c][k] = (g_re[k] * g_re[k] + g_im[k] * g_im[k]) * norm;
                g_cum[k + 1] = g_cum[k] + g_pow[c][k];
            }
            for (int x = 0; x < w; ++x) {
                float f = flo * exp2f(lr * (float)x / (float)(w - 1));
                float bw = oct > 0.0f ? oct : lr / (float)(w - 1);
                float fa = f * exp2f(-0.5f * bw), fb = f * exp2f(0.5f * bw);
                float ka = fa / df, kb = fb / df, p;
                if (kb - ka < 1.0f) {
                    float kc = clampf(f / df, 0.0f, (float)half - 1.001f);
                    int k0 = (int)kc;
                    float t = kc - (float)k0;
                    p = g_pow[c][k0] * (1.0f - t) + g_pow[c][k0 + 1] * t;
                } else {
                    int a = (int)clampf(ka, 0.0f, (float)half), b = (int)clampf(kb, 0.0f, (float)half);
                    if (b <= a) b = a + 1;
                    if (oct > 0.0f) {
                        p = (float)((g_cum[b] - g_cum[a]) / (double)(b - a));
                    } else {
                        p = 0.0f;
                        for (int k = a; k < b && k <= half; ++k) if (g_pow[c][k] > p) p = g_pow[c][k];
                    }
                }
                float d = 10.0f * log10f(p > 1e-20f ? p : 1e-20f) + slope * log2f(f / 1000.0f);
                if (c == 0 || d > g_an.sg_cur[x]) g_an.sg_cur[x] = d;
                float* sp = &g_an.spec[c][x];
                *sp = d > *sp ? d : fmaxf(d, *sp - fall);
                float* pk = &g_an.peak[c][x];
                *pk = *sp > *pk ? *sp : *pk - 3.0f * g_an.dt;
            }
        }
        /* spectrogram rows at a fixed rate, whatever the paint rate */
        g_an.sg_t += g_an.dt;
        if (g_an.sg_t > 0.5f) g_an.sg_t = 0.5f;
        while (g_an.sg_t >= 1.0f / SG_RATE) {
            g_an.sg_t -= 1.0f / SG_RATE;
            g_an.sg_head = (g_an.sg_head + 1) % SG_ROWS;
            uint8_t* row = g_an.sg[g_an.sg_head];
            for (int x = 0; x < w; ++x) row[x] = (uint8_t)clampf(g_an.sg_cur[x] + 200.0f, 0.0f, 255.0f);
            if (g_an.sg_n < SG_ROWS) g_an.sg_n++;
        }
    }

    /* grid */
    float lr = log2f(fhi / flo);
    float dstep = (dhi - dlo) > 60.0f ? 12.0f : 6.0f;
    if (show_curve) frame_box(s, th, pr);
    else sg_draw(s, th, f_sm, pr, w, dlo, dhi, px);
    for (float g = ceilf(dlo / dstep) * dstep; show_curve && g <= dhi + 0.01f; g += dstep) {
        int gy = pr.bottom - 1 - (int)((g - dlo) / (dhi - dlo) * (float)(pr.bottom - pr.top - 2));
        if (gy > pr.top && gy < pr.bottom - 1) hline(s, pr.left + 1, pr.right - 1, gy, th->border, 0.45f);
        wchar_t t[12];
        swprintf(t, 12, L"%d", (int)g);
        flush_text(s, (RECT){ px + 4, gy - 8, pr.left - 4, gy + 8 }, t, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    }
    static const float kF[] = { 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000 };
    for (int i = 0; i < (int)(sizeof(kF) / sizeof(kF[0])); ++i) {
        if (kF[i] < flo * 0.999f || kF[i] > fhi * 1.001f) continue;
        int gx = pr.left + 1 + (int)(log2f(kF[i] / flo) / lr * (float)(w - 1));
        vline(s, gx, pr.top + 1, pr.bottom - 1, th->border, 0.45f);
        wchar_t t[12];
        if (kF[i] >= 1000.0f) swprintf(t, 12, L"%gk", (double)(kF[i] / 1000.0f));
        else swprintf(t, 12, L"%g", (double)kF[i]);
        RECT lr = { gx - 20, pr.bottom + 2, gx + 20, pr.bottom + 16 };
        UINT al = DT_CENTER;
        if (lr.right > pr.right) { lr.right = pr.right; lr.left = pr.right - 40; al = DT_RIGHT; }
        if (lr.left < pr.left)   { lr.left = pr.left; lr.right = pr.left + 40; al = DT_LEFT; }
        flush_text(s, lr, t, th->text_muted, f_sm, al | DT_VCENTER);
    }

    /* curves: the second one (R / S) under the first */
    float ys = (float)(pr.bottom - pr.top - 2) / (dhi - dlo);
    bool peaks = v[RATA_ASPC_PEAK] >= 0.5f;
    for (int c = show_curve ? nch - 1 : -1; c >= 0; --c) {
        COLORREF col = c ? kColB : th->accent_hi;
        float xp = 0.0f, yp = 0.0f, qx = 0.0f, qy = 0.0f;
        for (int x = 0; x < w; ++x) {
            float d = clampf(g_an.spec[c][x], dlo, dhi);
            float yy = (float)(pr.bottom - 1) - (d - dlo) * ys;
            if (nch == 1 || c == 0) rata_fill_rect(s, (RECT){ pr.left + 1 + x, (int)yy, pr.left + 2 + x, pr.bottom - 1 }, col, 0.10f);
            if (x > 0) rata_draw_line_aa(s, xp, yp, (float)(pr.left + 1 + x), yy, 1.4f, col, 0.95f);
            xp = (float)(pr.left + 1 + x); yp = yy;
            if (peaks) {
                float pd = clampf(g_an.peak[c][x], dlo, dhi);
                float py = (float)(pr.bottom - 1) - (pd - dlo) * ys;
                if (x > 0 && pd > dlo) rata_draw_line_aa(s, qx, qy, xp, py, 1.0f, col, 0.35f);
                qx = xp; qy = py;
            }
        }
    }

    /* hover readout */
    wchar_t info[96] = L"";
    if (PtInRect(&pr, mpt) && mpt.x > pr.left && mpt.x < pr.left + 1 + w) {
        int x = mpt.x - pr.left - 1;
        float f = flo * exp2f(lr * (float)x / (float)(w - 1));
        vline(s, mpt.x, pr.top + 1, pr.bottom - 1, th->text_soft, 0.5f);
        static const wchar_t* kN[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
        int midi = (int)lroundf(69.0f + 12.0f * log2f(f / 440.0f));
        int ni = ((midi % 12) + 12) % 12;
        if (f >= 1000.0f) swprintf(info, 96, L"%.2f kHz  ·  %.1f dB  ·  %ls%d", (double)(f / 1000.0f), (double)g_an.spec[0][x], kN[ni], midi / 12 - 1);
        else swprintf(info, 96, L"%.0f Hz  ·  %.1f dB  ·  %ls%d", (double)f, (double)g_an.spec[0][x], kN[ni], midi / 12 - 1);
    }
    int yt = pr.bottom + 18;
    if (view == RATA_ASPC_VIEW_BOTH) {
        RECT gr = { pr.left, yt, pr.right, yt + 110 };
        sg_draw(s, th, f_sm, gr, w, dlo, dhi, px);
        for (int i = 0; i < (int)(sizeof(kF) / sizeof(kF[0])); ++i) {
            if (kF[i] < flo * 0.999f || kF[i] > fhi * 1.001f) continue;
            vline(s, pr.left + 1 + (int)(log2f(kF[i] / flo) / lr * (float)(w - 1)), gr.top + 1, gr.bottom - 1, th->border, 0.35f);
        }
        yt = gr.bottom + 6;
    }
    const wchar_t* chn = chm == RATA_ASPC_CH_LR ? L"L  /  R" : chm == RATA_ASPC_CH_MIDSIDE ? L"Mid  /  Side" : L"L + R";
    wchar_t left[64];
    if (cut) swprintf(left, 64, L"%ls  ·  to %.1f kHz (Nyquist)%ls", chn, (double)(nyq / 1000.0f), frozen ? L"  ·  Frozen" : L"");
    else swprintf(left, 64, L"%ls%ls", chn, frozen ? L"  ·  Frozen" : L"");
    /* the hover readout takes the right half; otherwise the caption has the whole line */
    flush_text(s, (RECT){ px + 12, yt, info[0] ? px + pw / 3 : px + pw - 14, yt + 18 }, left, frozen ? th->accent_hi : th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    flush_text(s, (RECT){ px + pw / 3, yt, px + pw - 14, yt + 18 }, info, th->text, f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
    if (nch == 2) {
        rata_fill_rect(s, (RECT){ px + 12, yt + 22, px + 22, yt + 24 }, th->accent_hi, 1.0f);
        flush_text(s, (RECT){ px + 26, yt + 16, px + 90, yt + 30 }, chm == RATA_ASPC_CH_LR ? L"Left" : L"Mid", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
        rata_fill_rect(s, (RECT){ px + 92, yt + 22, px + 102, yt + 24 }, kColB, 1.0f);
        flush_text(s, (RECT){ px + 106, yt + 16, px + 170, yt + 30 }, chm == RATA_ASPC_CH_LR ? L"Right" : L"Side", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
        yt += 14;
    }
    return yt + 26;
}

/* ---- audio: waveform ----------------------------------------------------------------------- */

static void wf_lane(RataSurface* s, RECT lr, uint32_t off, uint32_t n, int sel, float gain, COLORREF col, float alpha) {
    int w = lr.right - lr.left;
    float cy = 0.5f * (float)(lr.top + lr.bottom), hh = 0.5f * (float)(lr.bottom - lr.top - 4);
    if (w <= 1 || n < 2) return;
#define WF_S(i) ( sel == 0 ? g_tap[((off) + (i)) * 2] : sel == 1 ? g_tap[((off) + (i)) * 2 + 1] : \
                  sel == 2 ? 0.5f * (g_tap[((off) + (i)) * 2] + g_tap[((off) + (i)) * 2 + 1]) : \
                             0.5f * (g_tap[((off) + (i)) * 2] - g_tap[((off) + (i)) * 2 + 1]) )
    float fpc = (float)n / (float)w;
    if (fpc >= 1.5f) {
        for (int x = 0; x < w; ++x) {
            uint32_t a = (uint32_t)((float)x * fpc), b = (uint32_t)((float)(x + 1) * fpc);
            if (b > n) b = n;
            if (b <= a) b = a + 1;
            float mn = 1e9f, mx = -1e9f;
            for (uint32_t i = a; i < b; ++i) { float q = WF_S(i) * gain; if (q < mn) mn = q; if (q > mx) mx = q; }
            mn = clampf(mn, -1.0f, 1.0f); mx = clampf(mx, -1.0f, 1.0f);
            int y0 = (int)(cy - mx * hh), y1 = (int)(cy - mn * hh) + 1;
            rata_fill_rect(s, (RECT){ lr.left + x, y0, lr.left + x + 1, y1 }, col, alpha);
        }
    } else {
        float xp = 0.0f, yp = 0.0f;
        for (uint32_t i = 0; i < n; ++i) {
            float xx = (float)lr.left + (float)i * (float)(w - 1) / (float)(n - 1);
            float yy = cy - clampf(WF_S(i) * gain, -1.0f, 1.0f) * hh;
            if (i) rata_draw_line_aa(s, xp, yp, xx, yy, 1.4f, col, alpha);
            xp = xx; yp = yy;
        }
    }
#undef WF_S
}

static int waveform_render(RataSurface* s, const RataTheme* th, HFONT f_sm, struct RataAudioEngine* audio,
                           const RataNode* nd, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_AWF_CHANNELS];
    bool frozen = v[RATA_AWF_FREEZE] >= 0.5f;
    float gain = powf(10.0f, v[RATA_AWF_GAIN] / 20.0f);
    RECT pr = { px + 44, y, px + pw - 14, y + 180 };

    if (!frozen || !g_an.wf_have) {
        uint32_t sr = 48000;
        rata_audio_tap_read(audio, NULL, 0, &sr);
        uint32_t n = (uint32_t)(v[RATA_AWF_TIME] * 0.001f * (float)sr);
        if (n < 16) n = 16;
        if (n > TAP_READ - 4096u) n = TAP_READ - 4096u;   /* 1 s up to 192 kHz, with room for the trigger */
        bool trig = v[RATA_AWF_TRIGGER] >= 0.5f;
        uint32_t extra = trig ? (n < 4096 ? 4096 : n) : 0;
        if (n + extra > TAP_READ) extra = TAP_READ - n;
        tap_fetch(audio, n + extra, &sr);
        uint32_t off = extra;
        if (trig) {
            /* the latest rising zero crossing that still leaves a full window after it */
            for (uint32_t i = extra; i >= 1; --i) {
                float a = g_tap[(i - 1) * 2] + g_tap[(i - 1) * 2 + 1], b = g_tap[i * 2] + g_tap[i * 2 + 1];
                if (a < 0.0f && b >= 0.0f) { off = i; break; }
            }
        }
        g_an.wf_n = n; g_an.wf_off = off; g_an.wf_sr = sr; g_an.wf_have = true;
    }

    frame_box(s, th, pr);
    bool two = mode == RATA_AWF_CH_SPLIT || mode == RATA_AWF_CH_MIDSIDE;
    RECT lanes[2] = { pr, pr };
    if (two) {
        int mid = (pr.top + pr.bottom) / 2;
        lanes[0].bottom = mid; lanes[1].top = mid;
        hline(s, pr.left + 1, pr.right - 1, mid, th->border_strong, 0.8f);
    }
    int nl = two ? 2 : 1;
    for (int l = 0; l < nl; ++l) {
        RECT r = lanes[l];
        int cy = (r.top + r.bottom) / 2, hh = (r.bottom - r.top - 4) / 2;
        hline(s, r.left + 1, r.right - 1, cy, th->border_strong, 0.7f);
        hline(s, r.left + 1, r.right - 1, cy - hh / 2, th->border, 0.35f);
        hline(s, r.left + 1, r.right - 1, cy + hh / 2, th->border, 0.35f);
        wchar_t g[16];
        float half_db = db_of(0.5f / gain);
        swprintf(g, 16, L"%.0f", (double)half_db);
        flush_text(s, (RECT){ px + 4, cy - hh / 2 - 8, pr.left - 4, cy - hh / 2 + 8 }, g, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
        flush_text(s, (RECT){ px + 4, cy - 8, pr.left - 4, cy + 8 }, L"0", th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    }
    for (int k = 1; k < 4; ++k) vline(s, pr.left + (pr.right - pr.left) * k / 4, pr.top + 1, pr.bottom - 1, th->border, 0.3f);

    RECT in0 = lanes[0], in1 = lanes[1];
    in0.left += 1; in0.right -= 1; in1.left += 1; in1.right -= 1;
    uint32_t n = g_an.wf_n, off = g_an.wf_off;
    const wchar_t* tags[2] = { L"", L"" };
    switch (mode) {
    case RATA_AWF_CH_SPLIT:
        wf_lane(s, in0, off, n, 0, gain, th->accent_hi, 0.95f);
        wf_lane(s, in1, off, n, 1, gain, kColB, 0.95f);
        tags[0] = L"L"; tags[1] = L"R";
        break;
    case RATA_AWF_CH_MIDSIDE:
        wf_lane(s, in0, off, n, 2, gain, th->accent_hi, 0.95f);
        wf_lane(s, in1, off, n, 3, gain, kColB, 0.95f);
        tags[0] = L"M"; tags[1] = L"S";
        break;
    case RATA_AWF_CH_MONO:
        wf_lane(s, in0, off, n, 2, gain, th->accent_hi, 0.95f);
        tags[0] = L"L + R";
        break;
    default:
        wf_lane(s, in0, off, n, 1, gain, kColB, 0.7f);
        wf_lane(s, in0, off, n, 0, gain, th->accent_hi, 0.75f);
        tags[0] = L"L  R";
        break;
    }
    for (int l = 0; l < nl; ++l)
        flush_text(s, (RECT){ lanes[l].left + 6, lanes[l].top + 3, lanes[l].left + 60, lanes[l].top + 17 }, tags[l], th->text_muted, f_sm, DT_LEFT | DT_VCENTER);

    float tms = (float)n * 1000.0f / (float)(g_an.wf_sr ? g_an.wf_sr : 48000);
    for (int k = 0; k <= 4; ++k) {
        int gx = pr.left + (pr.right - pr.left) * k / 4;
        wchar_t t[16];
        swprintf(t, 16, tms * (float)k / 4.0f >= 100.0f ? L"%.0f" : L"%.1f", (double)(tms * (float)k / 4.0f));
        UINT al = k == 0 ? DT_LEFT : (k == 4 ? DT_RIGHT : DT_CENTER);
        RECT tr = k == 0 ? (RECT){ gx, pr.bottom + 2, gx + 50, pr.bottom + 16 }
                : k == 4 ? (RECT){ gx - 50, pr.bottom + 2, gx, pr.bottom + 16 }
                         : (RECT){ gx - 25, pr.bottom + 2, gx + 25, pr.bottom + 16 };
        flush_text(s, tr, t, th->text_muted, f_sm, al | DT_VCENTER);
    }
    int yt = pr.bottom + 18;
    wchar_t inf[64];
    swprintf(inf, 64, L"%.1f ms%ls%ls", (double)tms, v[RATA_AWF_TRIGGER] >= 0.5f ? L"  ·  Triggered" : L"",
             frozen ? L"  ·  Frozen" : L"");
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, inf, frozen ? th->accent_hi : th->text_soft, f_sm, DT_LEFT | DT_VCENTER);
    return yt + 26;
}

/* ---- audio: stereo (goniometer, correlation, balance) -------------------------------------- */

static void meter_bar(RataSurface* s, const RataTheme* th, HFONT f_sm, RECT r, float val, const wchar_t* name,
                      const wchar_t* lo, const wchar_t* hi, COLORREF col) {
    flush_text(s, (RECT){ r.left - 74, r.top - 3, r.left - 8, r.bottom + 3 }, name, th->text_soft, f_sm, DT_RIGHT | DT_VCENTER);
    rata_fill_round_rect(s, r, 3.0f, th->bg_canvas, th->border, 0.8f);
    int cx = (r.left + r.right) / 2;
    vline(s, cx, r.top + 1, r.bottom - 1, th->border_strong, 0.9f);
    int vx = cx + (int)(clampf(val, -1.0f, 1.0f) * (float)(r.right - r.left - 4) * 0.5f);
    rata_fill_rect(s, (RECT){ vx < cx ? vx : cx, r.top + 2, vx < cx ? cx : vx + 1, r.bottom - 2 }, col, 0.85f);
    rata_fill_rect(s, (RECT){ vx - 1, r.top, vx + 2, r.bottom }, th->text, 0.9f);
    flush_text(s, (RECT){ r.left, r.bottom + 1, r.left + 40, r.bottom + 15 }, lo, th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
    flush_text(s, (RECT){ r.right - 40, r.bottom + 1, r.right, r.bottom + 15 }, hi, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
}

static int stereo_render(RataSurface* s, const RataTheme* th, HFONT f_sm, struct RataAudioEngine* audio,
                         const RataNode* nd, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int side = pw - 40;
    if (side > 240) side = 240;
    if (side > SQ_MAX) side = SQ_MAX;
    if (side < 60) return y;
    if (g_an.gon_side != side) { g_an.gon_side = side; memset(g_an.gon, 0, sizeof(g_an.gon)); }
    RECT pr = { px + (pw - side) / 2, y, px + (pw - side) / 2 + side, y + side };

    /* in order from where the last frame left off; after a long pause only the newest 16384 */
    uint32_t sr = 48000;
    uint32_t end = rata_audio_tap_read(audio, NULL, 0, &sr);
    if (end - g_an.last_wpos > 16384u) g_an.last_wpos = end - 16384u;
    uint32_t nn = rata_audio_tap_read_from(audio, g_tap, &g_an.last_wpos, 16384u, &sr, NULL);

    float decay = expf(-g_an.dt / fmaxf(0.01f, v[RATA_AST_DECAY] * 0.001f));
    for (int i = 0; i < side * side; ++i) g_an.gon[i] *= decay;
    float pk = 0.0f;
    for (uint32_t i = 0; i < nn; ++i) { float a = fabsf(g_tap[i * 2]), b = fabsf(g_tap[i * 2 + 1]); if (a > pk) pk = a; if (b > pk) pk = b; }
    g_an.gon_env = fmaxf(pk, g_an.gon_env * expf(-g_an.dt / 1.5f));
    float env = v[RATA_AST_AUTO] >= 0.5f ? fmaxf(g_an.gon_env, 0.003f) : 1.0f;
    float scale = 0.46f * (float)side / (1.41421356f * env) * powf(10.0f, v[RATA_AST_GAIN] / 20.0f);
    float cx = 0.5f * (float)side, cy = 0.5f * (float)side;
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (uint32_t i = 0; i < nn; ++i) {
        float l = g_tap[i * 2], r = g_tap[i * 2 + 1];
        lr += (double)l * r; ll += (double)l * l; rr += (double)r * r;
        int x = (int)(cx + (r - l) * 0.70710678f * scale), yy = (int)(cy - (l + r) * 0.70710678f * scale);
        if (x < 0 || yy < 0 || x >= side || yy >= side) continue;
        float* p = &g_an.gon[yy * side + x];
        *p = fminf(1.0f, *p + 0.18f);
    }
    float a = expf(-g_an.dt / 0.3f);
    g_an.s_lr = g_an.s_lr * a + (float)lr; g_an.s_ll = g_an.s_ll * a + (float)ll; g_an.s_rr = g_an.s_rr * a + (float)rr;

    frame_box(s, th, pr);
    float r0 = 0.46f * (float)side;
    float ccx = (float)pr.left + cx, ccy = (float)pr.top + cy;
    circle_outline(s, ccx, ccy, r0, th->border, 0.6f);
    rata_draw_line_aa(s, ccx - r0 * 0.7071f, ccy - r0 * 0.7071f, ccx + r0 * 0.7071f, ccy + r0 * 0.7071f, 1.0f, th->border, 0.6f);
    rata_draw_line_aa(s, ccx + r0 * 0.7071f, ccy - r0 * 0.7071f, ccx - r0 * 0.7071f, ccy + r0 * 0.7071f, 1.0f, th->border, 0.6f);
    vline(s, (int)ccx, pr.top + 4, pr.bottom - 4, th->border, 0.6f);
    hline(s, pr.left + 4, pr.right - 4, (int)ccy, th->border, 0.6f);
    COLORREF col = th->accent_hi;
    for (int yy = 0; yy < side; ++yy)
        for (int x = 0; x < side; ++x) {
            float q = g_an.gon[yy * side + x];
            if (q > 0.004f) rata_blend_px(s, pr.left + x, pr.top + yy, col, sqrtf(q));
        }
    flush_text(s, (RECT){ (int)ccx - 10, pr.top + 2, (int)ccx + 10, pr.top + 16 }, L"M", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    flush_text(s, (RECT){ (int)(ccx - r0 * 0.7071f) - 16, (int)(ccy - r0 * 0.7071f) - 16, (int)(ccx - r0 * 0.7071f), (int)(ccy - r0 * 0.7071f) }, L"L", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    flush_text(s, (RECT){ (int)(ccx + r0 * 0.7071f), (int)(ccy - r0 * 0.7071f) - 16, (int)(ccx + r0 * 0.7071f) + 16, (int)(ccy - r0 * 0.7071f) }, L"R", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    flush_text(s, (RECT){ pr.left + 4, (int)ccy - 16, pr.left + 30, (int)ccy }, L"+S", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
    flush_text(s, (RECT){ pr.right - 30, (int)ccy - 16, pr.right - 4, (int)ccy }, L"−S", th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);

    double den = sqrt((double)g_an.s_ll * (double)g_an.s_rr);
    bool sig = (g_an.s_ll + g_an.s_rr) > 1e-7f;
    float corr = sig && den > 1e-12 ? (float)(g_an.s_lr / den) : 0.0f;
    float bal = sig ? (g_an.s_rr - g_an.s_ll) / (g_an.s_rr + g_an.s_ll) : 0.0f;
    int yb = pr.bottom + 16;
    RECT cr = { px + 96, yb, px + pw - 60, yb + 12 };
    meter_bar(s, th, f_sm, cr, corr, L"Correlation", L"−1", L"+1", corr < 0.0f ? th->danger : kColOk);
    wchar_t t[24];
    if (sig) swprintf(t, 24, L"%+.2f", (double)corr); else wcscpy(t, L"—");
    flush_text(s, (RECT){ cr.right + 6, cr.top - 3, px + pw - 12, cr.bottom + 3 }, t, th->text, f_sm, DT_RIGHT | DT_VCENTER);
    yb += 36;
    RECT br = { px + 96, yb, px + pw - 60, yb + 12 };
    meter_bar(s, th, f_sm, br, bal, L"Balance", L"L", L"R", th->accent_hi);
    if (sig) {
        float bdb = 10.0f * log10f(fmaxf(g_an.s_rr, 1e-12f) / fmaxf(g_an.s_ll, 1e-12f));
        if (fabsf(bdb) < 0.05f) wcscpy(t, L"C");
        else swprintf(t, 24, L"%ls %.1f", bdb < 0.0f ? L"L" : L"R", (double)fabsf(bdb));
    } else wcscpy(t, L"—");
    flush_text(s, (RECT){ br.right + 6, br.top - 3, px + pw - 12, br.bottom + 3 }, t, th->text, f_sm, DT_RIGHT | DT_VCENTER);
    return yb + 32;
}

/* ---- audio: loudness (metered in the audio thread, ITU-R BS.1770) -------------------------- */

static int loudness_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, struct RataAudioEngine* audio,
                           const RataNode* nd, int node_idx, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    const RataLoudMeter* m = rata_audio_node_loudness(audio, node_idx);
    if (!m) return y;
    float target = v[RATA_ALD_TARGET], warn = v[RATA_ALD_PEAK_WARN], hold_s = v[RATA_ALD_HOLD];
    LONG seq  = InterlockedCompareExchange((volatile LONG*)&m->seq, 0, 0);
    LONG seq0 = InterlockedCompareExchange((volatile LONG*)&m->seq0, 0, 0);
    g_an.ld_audio = audio;
    g_an.ld_node = node_idx;

    /* peak meters: the block true peaks published since the last frame */
    LONG from = g_an.ld_seen < 0 ? seq - 1 : g_an.ld_seen;
    if (from < seq0) from = seq0;
    if (seq - from > (LONG)RATA_LOUD_HIST - 8) from = seq - ((LONG)RATA_LOUD_HIST - 8);
    float pk[2] = { 0.0f, 0.0f };
    for (LONG b = from; b < seq; ++b) {
        uint32_t k = (uint32_t)b % RATA_LOUD_HIST;
        for (int c = 0; c < 2; ++c) if (m->tp[c][k] > pk[c]) pk[c] = m->tp[c][k];
    }
    g_an.ld_seen = seq;
    for (int c = 0; c < 2; ++c) {
        float d = db_of(pk[c]);
        g_an.pk[c] = d > g_an.pk[c] ? d : fmaxf(d, g_an.pk[c] - 24.0f * g_an.dt);
        if (d >= g_an.pk_hold[c] || g_an.pk_hold_t[c] <= 0.0f) { g_an.pk_hold[c] = fmaxf(d, g_an.pk[c]); g_an.pk_hold_t[c] = hold_s; }
        else g_an.pk_hold_t[c] -= g_an.dt;
    }
    bool have = seq - 1 >= seq0 && seq > 0;
    uint32_t kl = have ? (uint32_t)(seq - 1) % RATA_LOUD_HIST : 0;
    float mom = have ? m->mom[kl] : -200.0f, sht = have ? m->sht[kl] : -200.0f;
    static uint32_t ig[RATA_LOUD_BINS];
    memcpy(ig, m->ig, sizeof(ig));
    float integ = rata_proc_loudness_integrated(ig);
    float max_pk = m->max_pk, max_tp = m->max_tp;
    static uint32_t st_ig[RATA_LOUD_BINS];
    memcpy(st_ig, m->st_ig, sizeof(st_ig));
    float lra = rata_proc_loudness_range(st_ig);

    /* readouts */
    const wchar_t* names[3] = { L"Momentary", L"Short-term", L"Integrated" };
    float vals[3] = { mom, sht, integ };
    int cw = (pw - 24) / 3;
    for (int i = 0; i < 3; ++i) {
        RECT r = { px + 12 + i * cw, y, px + 12 + (i + 1) * cw - 6, y + 50 };
        bool hov = i == 2 && PtInRect(&r, mpt);
        rata_fill_round_rect(s, r, 4.0f, hov ? th->bg_hover : th->bg_canvas, hov ? th->border_strong : th->border, 0.8f);
        flush_text(s, (RECT){ r.left + 8, r.top + 4, r.right - 6, r.top + 18 }, hov ? L"Click to reset" : names[i],
                   hov ? th->accent_hi : th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
        wchar_t t[24];
        COLORREF col = th->text;
        if (vals[i] <= -69.95f) wcscpy(t, L"\u2014");
        else {
            swprintf(t, 24, L"%.1f", (double)vals[i]);
            float dlt = vals[i] - target;
            col = fabsf(dlt) <= 1.0f ? kColOk : (dlt > 1.0f ? th->accent_hi : th->text);
        }
        flush_text(s, (RECT){ r.left + 8, r.top + 18, r.right - 40, r.bottom - 4 }, t, col, f_big, DT_LEFT | DT_VCENTER);
        flush_text(s, (RECT){ r.right - 44, r.top + 18, r.right - 6, r.bottom - 6 }, L"LUFS", th->text_muted, f_sm, DT_RIGHT | DT_BOTTOM | DT_SINGLELINE);
        if (i == 2) g_an.ld_reset = r;
    }
    y += 58;

    /* history (30 s) and peak meters */
    float lo = -42.0f, hi = 0.0f;
    if (target - 12.0f < lo) lo = 6.0f * floorf((target - 12.0f) / 6.0f);
    RECT hr = { px + 44, y, px + pw - 62, y + 130 };
    frame_box(s, th, hr);
    float sc = (float)(hr.bottom - hr.top - 2) / (hi - lo);
    for (float g = lo; g <= hi + 0.01f; g += 6.0f) {
        int gy = hr.bottom - 1 - (int)((g - lo) * sc);
        if (gy > hr.top && gy < hr.bottom - 1) hline(s, hr.left + 1, hr.right - 1, gy, th->border, 0.4f);
        wchar_t t[12];
        swprintf(t, 12, L"%d", (int)g);
        flush_text(s, (RECT){ px + 4, gy - 8, hr.left - 4, gy + 8 }, t, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    }
    int ty = hr.bottom - 1 - (int)((target - lo) * sc);
    for (int x = hr.left + 2; x < hr.right - 2; x += 8) hline(s, x, x + 4 < hr.right - 2 ? x + 4 : hr.right - 2, ty, kColOk, 0.85f);
    int hw = hr.right - hr.left - 2;
    for (int pass = 0; pass < 2; ++pass) {
        float xp = 0.0f, yp = 0.0f;
        bool on = false;
        for (int i = 0; i < LD_SHOW; ++i) {
            LONG b = seq - LD_SHOW + i;
            float xx = (float)(hr.left + 1) + (float)i * (float)(hw - 1) / (float)(LD_SHOW - 1);
            if (b < seq0 || b < 0) { on = false; continue; }
            uint32_t k = (uint32_t)b % RATA_LOUD_HIST;
            float d = pass ? m->sht[k] : m->mom[k];
            if (d <= lo) { on = false; continue; }
            float yy = (float)(hr.bottom - 1) - (fminf(d, hi) - lo) * sc;
            if (on) rata_draw_line_aa(s, xp, yp, xx, yy, pass ? 1.8f : 1.0f, pass ? th->accent_hi : th->text_soft, pass ? 1.0f : 0.5f);
            xp = xx; yp = yy; on = true;
        }
    }
    flush_text(s, (RECT){ hr.left + 6, hr.top + 3, hr.right - 6, hr.top + 17 }, L"Last 30 s", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);

    float mlo = -60.0f;
    for (int c = 0; c < 2; ++c) {
        RECT mr = { hr.right + 10 + c * 20, hr.top, hr.right + 24 + c * 20, hr.bottom };
        rata_fill_round_rect(s, mr, 3.0f, th->bg_canvas, th->border, 0.8f);
        float ms = (float)(mr.bottom - mr.top - 4) / -mlo;
        float d = clampf(g_an.pk[c], mlo, 0.0f);
        int top = mr.bottom - 2 - (int)((d - mlo) * ms);
        int wy = mr.bottom - 2 - (int)((clampf(warn, mlo, 0.0f) - mlo) * ms);
        if (d > mlo) {
            rata_fill_rect(s, (RECT){ mr.left + 2, top > wy ? top : wy, mr.right - 2, mr.bottom - 2 }, kColOk, 0.85f);
            if (top < wy) rata_fill_rect(s, (RECT){ mr.left + 2, top, mr.right - 2, wy }, th->danger, 0.9f);
        }
        hline(s, mr.left + 1, mr.right - 1, wy, th->text_soft, 0.6f);
        float hd = clampf(g_an.pk_hold[c], mlo, 0.0f);
        if (hd > mlo) {
            int hy = mr.bottom - 2 - (int)((hd - mlo) * ms);
            rata_fill_rect(s, (RECT){ mr.left + 2, hy, mr.right - 2, hy + 2 }, g_an.pk_hold[c] > warn ? th->danger : th->text, 1.0f);
        }
        flush_text(s, (RECT){ mr.left - 2, mr.bottom + 2, mr.right + 2, mr.bottom + 16 }, c ? L"R" : L"L", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    }
    y = hr.bottom + 20;
    wchar_t t[160], a[16], b[16], mx[16], sp[16], lr[16], pl[16];
    if (g_an.pk_hold[0] <= -119.0f) wcscpy(a, L"\u2014"); else swprintf(a, 16, L"%.1f", (double)g_an.pk_hold[0]);
    if (g_an.pk_hold[1] <= -119.0f) wcscpy(b, L"\u2014"); else swprintf(b, 16, L"%.1f", (double)g_an.pk_hold[1]);
    if (max_tp <= 1e-6f) wcscpy(mx, L"\u2014"); else swprintf(mx, 16, L"%.1f", (double)db_of(max_tp));
    swprintf(t, 160, L"True peak  L %ls  \u00B7  R %ls  \u00B7  Max %ls dBTP", a, b, mx);
    bool over = max_tp > 1e-6f && db_of(max_tp) > warn;
    flush_text(s, (RECT){ px + 12, y, px + pw - 14, y + 18 }, t, over ? th->danger : th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    if (max_pk <= 1e-6f) wcscpy(sp, L"\u2014"); else swprintf(sp, 16, L"%.1f", (double)db_of(max_pk));
    if (lra < 0.0f) wcscpy(lr, L"\u2014"); else swprintf(lr, 16, L"%.1f", (double)lra);
    if (max_tp <= 1e-6f || integ <= -69.95f) wcscpy(pl, L"\u2014"); else swprintf(pl, 16, L"%.1f", (double)(db_of(max_tp) - integ));
    swprintf(t, 160, L"LRA %ls LU  \u00B7  PLR %ls LU  \u00B7  Sample peak max %ls dBFS", lr, pl, sp);
    flush_text(s, (RECT){ px + 12, y + 18, px + pw - 14, y + 36 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    flush_text(s, (RECT){ px + 12, y + 36, px + pw - 14, y + 54 }, L"Measured all the time  \u00B7  click Integrated to reset",
               th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 62;
}
/* ---- video ----------------------------------------------------------------------------------- */

static inline void px_rgb(uint32_t p, int* r, int* g, int* b) { *r = (int)((p >> 16) & 255u); *g = (int)((p >> 8) & 255u); *b = (int)(p & 255u); }
static inline int luma709(int r, int g, int b) { return (2126 * r + 7152 * g + 722 * b + 5000) / 10000; }

static int no_picture(RataSurface* s, const RataTheme* th, HFONT f_sm, int px, int pw, int y, int h) {
    RECT pr = { px + 12, y, px + pw - 14, y + h };
    frame_box(s, th, pr);
    flush_text(s, pr, L"No picture reaches this node", th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    return pr.bottom + 12;
}

static int histogram_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, bool full, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_VHS_MODE];
    bool logs = v[RATA_VHS_SCALE] >= 0.5f;
    static uint32_t h[4][256];
    static uint32_t h_frame;
    uint32_t np = iw * ih;
    if (h_frame != g_frame_id) {       /* counted once per picture, not once per paint */
        h_frame = g_frame_id;
        memset(h, 0, sizeof(h));
        for (uint32_t i = 0; i < np; ++i) {
            int r, g, b;
            px_rgb(img[i], &r, &g, &b);
            h[0][r]++; h[1][g]++; h[2][b]++; h[3][luma709(r, g, b)]++;
        }
    }
    RECT pr = { px + 12, y, px + pw - 14, y + 150 };
    frame_box(s, th, pr);
    const COLORREF cols[4] = { kColR, kColG, kColBl, th->text_soft };
    int sections = mode == RATA_VHS_PARADE ? 3 : 1;
    int W = pr.right - pr.left - 2, H = pr.bottom - pr.top - 4;
    for (int sct = 0; sct < sections; ++sct) {
        int x0 = pr.left + 1 + W * sct / sections, x1 = pr.left + 1 + W * (sct + 1) / sections;
        if (sct) vline(s, x0, pr.top + 1, pr.bottom - 1, th->border_strong, 0.8f);
        for (int k = 1; k < 4; ++k) vline(s, x0 + (x1 - x0) * k / 4, pr.top + 1, pr.bottom - 1, th->border, 0.3f);
        int c0, c1;
        if (mode == RATA_VHS_LUMA) { c0 = 3; c1 = 3; }
        else if (mode == RATA_VHS_PARADE) { c0 = sct; c1 = sct; }
        else { c0 = 0; c1 = 2; }
        uint32_t mx = 1;
        for (int c = c0; c <= c1; ++c) for (int b = 1; b < 255; ++b) if (h[c][b] > mx) mx = h[c][b];
        for (int c = c0; c <= c1; ++c) {
            int sw = x1 - x0;
            for (int x = 0; x < sw; ++x) {
                int b0 = x * 256 / sw, b1 = (x + 1) * 256 / sw;
                if (b1 <= b0) b1 = b0 + 1;
                uint32_t cnt = 0;
                for (int b = b0; b < b1 && b < 256; ++b) if (h[c][b] > cnt) cnt = h[c][b];
                float f = logs ? logf(1.0f + (float)cnt) / logf(1.0f + (float)mx) : (float)cnt / (float)mx;
                f = clampf(f, 0.0f, 1.0f);
                int top = pr.bottom - 2 - (int)(f * (float)H);
                if (cnt) rata_fill_rect(s, (RECT){ x0 + x, top, x0 + x + 1, pr.bottom - 2 }, cols[c], c0 == c1 ? 0.8f : 0.45f);
            }
        }
    }
    int yt = pr.bottom + 4;
    flush_text(s, (RECT){ pr.left, yt, pr.left + 40, yt + 14 }, L"0", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
    flush_text(s, (RECT){ pr.right - 40, yt, pr.right, yt + 14 }, L"255", th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    /* per channel: a channel at 0 or 255 is clipped even when the luma is not */
    float hi_c[3], lo_c[3];
    bool warn_hi = false, warn_lo = false;
    for (int c = 0; c < 3; ++c) {
        hi_c[c] = np ? 100.0f * (float)h[c][255] / (float)np : 0.0f;
        lo_c[c] = np ? 100.0f * (float)h[c][0] / (float)np : 0.0f;
        if (hi_c[c] > 1.0f) warn_hi = true;
        if (lo_c[c] > 1.0f) warn_lo = true;
    }
    wchar_t t[128];
    swprintf(t, 128, L"Clipped highlights  R %.1f  ·  G %.1f  ·  B %.1f %%", (double)hi_c[0], (double)hi_c[1], (double)hi_c[2]);
    flush_text(s, (RECT){ px + 12, yt + 16, px + pw - 14, yt + 34 }, t, warn_hi ? th->accent_hi : th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    swprintf(t, 128, L"Clipped shadows  R %.1f  ·  G %.1f  ·  B %.1f %%", (double)lo_c[0], (double)lo_c[1], (double)lo_c[2]);
    flush_text(s, (RECT){ px + 12, yt + 34, px + pw - 14, yt + 52 }, t, warn_lo ? th->accent_hi : th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    /* luminosity: zones, mean, contrast and the range the picture really uses (luma, Rec. 709) */
    if (np) {
        double sum = 0.0, sum2 = 0.0;
        uint32_t zs = 0, zm = 0, zh = 0, acc = 0;
        int p1 = 0, p99 = 255;
        bool got1 = false, got99 = false;
        for (int b = 0; b < 256; ++b) {
            uint32_t c = h[3][b];
            sum += (double)c * b; sum2 += (double)c * b * b;
            if (b < 64) zs += c; else if (b < 192) zm += c; else zh += c;
            acc += c;
            if (!got1 && acc >= np / 100u) { p1 = b; got1 = true; }
            if (!got99 && acc >= np - np / 100u) { p99 = b; got99 = true; }
        }
        double mean = sum / np, sd = sqrt(fmax(0.0, sum2 / np - mean * mean));
        float fs = 100.0f * (float)zs / (float)np, fm = 100.0f * (float)zm / (float)np, fh = 100.0f * (float)zh / (float)np;
        const wchar_t* key = (mean < 85.0 && fh < 10.0f) ? L"low key" : (mean > 170.0 && fs < 10.0f) ? L"high key" : L"mid key";
        swprintf(t, 128, L"Shadows %.0f %%  ·  Midtones %.0f %%  ·  Highlights %.0f %%", (double)fs, (double)fm, (double)fh);
        flush_text(s, (RECT){ px + 12, yt + 52, px + pw - 14, yt + 70 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        swprintf(t, 128, L"Mean %.0f %%  ·  Contrast %.2f  ·  Range %d–%d %%  ·  %ls",
                 mean / 2.55, sd / 255.0, (int)(p1 / 2.55 + 0.5), (int)(p99 / 2.55 + 0.5), key);
        flush_text(s, (RECT){ px + 12, yt + 70, px + pw - 14, yt + 88 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    if (full) swprintf(t, 128, L"Measured on the full %u×%u picture", iw, ih);
    else swprintf(t, 128, L"Measured on the %u×%u preview  ·  full size on the way", iw, ih);
    flush_text(s, (RECT){ px + 12, yt + 88, px + pw - 14, yt + 106 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 114;
}

static void acc_show(RataSurface* s, const float* acc, int W, int H, int ox, int oy, float k, COLORREF col) {
    for (int yy = 0; yy < H; ++yy)
        for (int x = 0; x < W; ++x) {
            float c = acc[yy * W + x];
            if (c > 0.0f) rata_blend_px(s, ox + x, oy + yy, col, 1.0f - expf(-c * k));
        }
}

static int vwaveform_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, bool full, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_VWF_MODE];
    static uint32_t c_frame;
    static int c_mode = -1, c_w, c_h;
    RECT pr = { px + 40, y, px + pw - 14, y + 170 };
    frame_box(s, th, pr);
    int W = pr.right - pr.left - 2, H = pr.bottom - pr.top - 4;
    if (W > VW_MAX_W) W = VW_MAX_W;
    if (H > VW_MAX_H) H = VW_MAX_H;
    if (W < 12 || H < 12) return pr.bottom + 8;
    int sections = mode == RATA_VWF_PARADE ? 3 : 1;
    int sw = W / sections;
    int nacc = mode == RATA_VWF_LUMA ? 1 : 3;
    bool redo = c_frame != g_frame_id || c_mode != mode || c_w != W || c_h != H;
    c_frame = g_frame_id; c_mode = mode; c_w = W; c_h = H;
    if (redo) for (int c = 0; c < nacc; ++c) memset(g_acc[c], 0, sizeof(float) * (size_t)(W * H));
    if (redo && iw <= SCR_COLS_MAX) {
        /* tables: picture column -> scope column, level -> scope row offset (no per-pixel divisions) */
        static int colx[SCR_COLS_MAX], roff[256];
        for (uint32_t x = 0; x < iw; ++x) colx[x] = (int)((x * (uint32_t)sw) / iw);
        for (int q = 0; q < 256; ++q) roff[q] = (255 - q) * (H - 1) / 255 * W;
        int pofs[3] = { 0, mode == RATA_VWF_PARADE ? sw : 0, mode == RATA_VWF_PARADE ? 2 * sw : 0 };
        for (uint32_t yy = 0; yy < ih; ++yy) {
            const uint32_t* row = img + (size_t)yy * iw;
            if (mode == RATA_VWF_LUMA) {
                for (uint32_t x = 0; x < iw; ++x) {
                    int r, g, b;
                    px_rgb(row[x], &r, &g, &b);
                    g_acc[0][roff[luma709(r, g, b)] + colx[x]] += 1.0f;
                }
            } else {
                for (uint32_t x = 0; x < iw; ++x) {
                    int r, g, b;
                    px_rgb(row[x], &r, &g, &b);
                    int col = colx[x];
                    g_acc[0][roff[r] + col + pofs[0]] += 1.0f;
                    g_acc[1][roff[g] + col + pofs[1]] += 1.0f;
                    g_acc[2][roff[b] + col + pofs[2]] += 1.0f;
                }
            }
        }
    }
    float expect = fmaxf(1.0f, (float)iw * (float)ih / (float)sw / (float)H);
    float k = (0.15f + 3.0f * v[RATA_VWF_INTENSITY] * 0.01f) / expect;
    if (mode == RATA_VWF_LUMA) acc_show(s, g_acc[0], W, H, pr.left + 1, pr.top + 2, k, RGB(150, 235, 170));
    else {
        const COLORREF cols[3] = { kColR, kColG, kColBl };
        for (int c = 0; c < 3; ++c) acc_show(s, g_acc[c], W, H, pr.left + 1, pr.top + 2, k, cols[c]);
        if (sections == 3) for (int sct = 1; sct < 3; ++sct) vline(s, pr.left + 1 + sct * sw, pr.top + 1, pr.bottom - 1, th->border_strong, 0.8f);
    }
    if (v[RATA_VWF_GUIDES] >= 0.5f) {
        for (int g = 0; g <= 100; g += 25) {
            int gy = pr.top + 2 + (100 - g) * (H - 1) / 100;
            hline(s, pr.left + 1, pr.right - 1, gy, th->text_soft, g == 0 || g == 100 ? 0.45f : 0.25f);
            wchar_t t[8];
            swprintf(t, 8, L"%d", g);
            flush_text(s, (RECT){ px + 4, gy - 8, pr.left - 4, gy + 8 }, t, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    const wchar_t* lab = mode == RATA_VWF_LUMA ? L"Luma (Rec. 709)  ·  0–100 %" : mode == RATA_VWF_PARADE ? L"R  ·  G  ·  B parade  ·  0–100 %" : L"RGB overlaid  ·  0–100 %";
    wchar_t t[128];
    swprintf(t, 128, L"%ls  ·  %u×%u%ls", lab, iw, ih, full ? L"" : L" preview");
    flush_text(s, (RECT){ px + 12, pr.bottom + 4, px + pw - 14, pr.bottom + 22 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return pr.bottom + 30;
}

static void ycc709(float r, float g, float b, float* cb, float* cr) {
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    *cb = (b - y) / 1.8556f;
    *cr = (r - y) / 1.5748f;
}

static int vectorscope_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                              const uint32_t* img, uint32_t iw, uint32_t ih, bool full, int px, int pw, int y) {
    const float* v = nd->fx.val;
    static const float kZoom[3] = { 1.0f, 2.0f, 4.0f };
    static uint32_t c_frame;
    static int c_side;
    static float c_zoom;
    float zoom = kZoom[(int)clampf(v[RATA_VVS_ZOOM], 0.0f, 2.0f)];
    int side = pw - 40;
    if (side > 240) side = 240;
    if (side > SQ_MAX) side = SQ_MAX;
    if (side < 60) return y;
    RECT pr = { px + (pw - side) / 2, y, px + (pw - side) / 2 + side, y + side };
    frame_box(s, th, pr);
    float cx = 0.5f * (float)side, cy = 0.5f * (float)side;
    float rad = 0.9f * (float)side * zoom;            /* chroma 0.5 reaches 0.45 side at 1x */
    static uint32_t n[SQ_MAX * SQ_MAX];
    static uint64_t sr_[SQ_MAX * SQ_MAX], sg_[SQ_MAX * SQ_MAX], sb_[SQ_MAX * SQ_MAX];
    uint32_t np = iw * ih;
    bool redo = c_frame != g_frame_id || c_side != side || c_zoom != zoom;
    if (redo) {
        size_t cells = (size_t)(side * side);
        memset(n, 0, sizeof(n[0]) * cells);
        memset(sr_, 0, sizeof(sr_[0]) * cells);
        memset(sg_, 0, sizeof(sg_[0]) * cells);
        memset(sb_, 0, sizeof(sb_[0]) * cells);
        /* Cb and Cr are linear in R, G, B: per-channel tables in 16.16 fixed point turn the
           per-pixel work of a full-size frame into six lookups and two shifts */
        static int32_t tx[3][256], ty[3][256];
        if (c_side != side || c_zoom != zoom) {
            for (int c = 0; c < 3; ++c)
                for (int q = 0; q < 256; ++q) {
                    float in[3] = { 0.0f, 0.0f, 0.0f }, cb, cr;
                    in[c] = (float)q / 255.0f;
                    ycc709(in[0], in[1], in[2], &cb, &cr);
                    tx[c][q] = (int32_t)lrintf(cb * rad * 65536.0f);
                    ty[c][q] = (int32_t)lrintf(-cr * rad * 65536.0f);
                }
        }
        int32_t bx = (int32_t)lrintf(cx * 65536.0f), by = (int32_t)lrintf(cy * 65536.0f);
        for (uint32_t i = 0; i < np; ++i) {
            uint32_t p = img[i];
            uint32_t r = (p >> 16) & 255u, g = (p >> 8) & 255u, b = p & 255u;
            int32_t x = (bx + tx[0][r] + tx[1][g] + tx[2][b]) >> 16;
            int32_t yy = (by + ty[0][r] + ty[1][g] + ty[2][b]) >> 16;
            if ((uint32_t)x >= (uint32_t)side || (uint32_t)yy >= (uint32_t)side) continue;
            int k = yy * side + x;
            n[k]++; sr_[k] += r; sg_[k] += g; sb_[k] += b;
        }
    }
    c_frame = g_frame_id; c_side = side; c_zoom = zoom;
    float kk = (0.3f + 6.0f * v[RATA_VVS_INTENSITY] * 0.01f) * (float)(side * side) / fmaxf(1.0f, (float)np) * 0.25f;
    for (int yy = 0; yy < side; ++yy)
        for (int x = 0; x < side; ++x) {
            int k = yy * side + x;
            if (!n[k]) continue;
            float inv = 1.0f / (float)n[k];
            float r = (float)sr_[k] * inv, g = (float)sg_[k] * inv, b = (float)sb_[k] * inv;
            float m = fmaxf(r, fmaxf(g, b));
            float boost = m > 1.0f ? 255.0f / m : 1.0f;
            COLORREF col = RGB((int)clampf(r * boost * 0.6f + 102.0f, 0, 255), (int)clampf(g * boost * 0.6f + 102.0f, 0, 255),
                               (int)clampf(b * boost * 0.6f + 102.0f, 0, 255));
            rata_blend_px(s, pr.left + x, pr.top + yy, col, 1.0f - expf(-(float)n[k] * kk));
        }
    float ccx = (float)pr.left + cx, ccy = (float)pr.top + cy;
    circle_outline(s, ccx, ccy, 0.5f * rad * 0.9f > 0.5f * (float)side ? 0.48f * (float)side : 0.5f * rad * 0.9f, th->border, 0.7f);
    rata_draw_line_aa(s, (float)pr.left + 4.0f, ccy, (float)pr.right - 4.0f, ccy, 1.0f, th->border, 0.5f);
    rata_draw_line_aa(s, ccx, (float)pr.top + 4.0f, ccx, (float)pr.bottom - 4.0f, 1.0f, th->border, 0.5f);
    if (v[RATA_VVS_SKIN] >= 0.5f) {
        float ang = (float)(123.0 * AN_PI / 180.0);
        rata_draw_line_aa(s, ccx, ccy, ccx + cosf(ang) * 0.48f * (float)side, ccy - sinf(ang) * 0.48f * (float)side, 1.0f, th->accent_hi, 0.55f);
    }
    if (v[RATA_VVS_TARGETS] >= 0.5f) {
        static const float kT[6][3] = { { 0.75f, 0, 0 }, { 0.75f, 0.75f, 0 }, { 0, 0.75f, 0 }, { 0, 0.75f, 0.75f }, { 0, 0, 0.75f }, { 0.75f, 0, 0.75f } };
        static const wchar_t* kL[6] = { L"R", L"Yl", L"G", L"Cy", L"B", L"Mg" };
        for (int t = 0; t < 6; ++t) {
            float cb, cr;
            ycc709(kT[t][0], kT[t][1], kT[t][2], &cb, &cr);
            float tx = ccx + cb * rad, ty = ccy - cr * rad;
            if (tx < (float)pr.left + 6 || tx > (float)pr.right - 6 || ty < (float)pr.top + 6 || ty > (float)pr.bottom - 6) continue;
            RECT b = { (int)tx - 5, (int)ty - 5, (int)tx + 5, (int)ty + 5 };
            hline(s, b.left, b.right, b.top, th->text_soft, 0.8f); hline(s, b.left, b.right, b.bottom, th->text_soft, 0.8f);
            vline(s, b.left, b.top, b.bottom + 1, th->text_soft, 0.8f); vline(s, b.right, b.top, b.bottom + 1, th->text_soft, 0.8f);
            float lx = tx + (cb >= 0 ? 8.0f : -26.0f), ly = ty + (cr >= 0 ? -16.0f : 2.0f);
            flush_text(s, (RECT){ (int)lx, (int)ly, (int)lx + 18, (int)ly + 14 }, kL[t], th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
        }
    }
    wchar_t t[128];
    swprintf(t, 128, L"Cb / Cr (Rec. 709)  ·  %gx%ls  ·  %u×%u%ls", (double)zoom, v[RATA_VVS_TARGETS] >= 0.5f ? L"  ·  75 % targets" : L"",
             iw, ih, full ? L"" : L" preview");
    flush_text(s, (RECT){ px + 12, pr.bottom + 4, px + pw - 14, pr.bottom + 22 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return pr.bottom + 30;
}

/* ---- palette ---------------------------------------------------------------------------------
   The colors of the picture are grouped (k-means in OKLab, where distances follow what the eye
   sees) and shown with their share. Their hues, weighted by how vivid and how present they are,
   go around a hue wheel; the chosen harmony (complementary, triadic ...) is turned to where it
   covers the most of that weight, and its colors take the saturation and brightness the picture
   already has at those hues: the palette that fits what is on screen. */

#define PL_MAX_S   65536
#define PL_BINS    72                   /* 5 degree hue bins */
#define PL_MAX_K   8

typedef struct PlSwatch { float rgb[3]; float w; float hue; } PlSwatch;

static float    g_pl_lab[PL_MAX_S][3];
static float    g_pl_hsv[PL_MAX_S][3];
static uint8_t  g_pl_rgb[PL_MAX_S][3];
static float    g_lin[256];
static bool     g_lin_ready;

typedef struct PlState {
    uint32_t frame;
    int      k, neutrals;
    int      n;                         /* samples taken */
    int      nk;
    PlSwatch meas[PL_MAX_K];
    float    neutral_share;
    float    hist[PL_BINS];
    float    hist_total;
    float    colorful, warm;
    float    gs, gv;                    /* weighted mean saturation / value of the vivid pixels */
} PlState;
static PlState g_pl = { .frame = 0xFFFFFFFFu };

static float srgb_enc(float l) {
    l = clampf(l, 0.0f, 1.0f);
    return l <= 0.0031308f ? 12.92f * l : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f;
}

static void rgb_to_hsv(int r, int g, int b, float* h, float* s, float* v) {
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = (float)(mx - mn);
    *v = (float)mx / 255.0f;
    *s = mx ? d / (float)mx : 0.0f;
    if (d <= 0.0f) { *h = 0.0f; return; }
    float hh;
    if (mx == r)      hh = (float)(g - b) / d;
    else if (mx == g) hh = 2.0f + (float)(b - r) / d;
    else              hh = 4.0f + (float)(r - g) / d;
    hh *= 60.0f;
    if (hh < 0.0f) hh += 360.0f;
    *h = hh;
}

static void hsv_to_rgb(float h, float s, float v, float* r, float* g, float* b) {
    float h6 = fmodf(h / 60.0f, 6.0f);
    if (h6 < 0.0f) h6 += 6.0f;
    float c = v * s, x = c * (1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f)), m = v - c;
    float rr = 0, gg = 0, bb = 0;
    int sx = (int)h6;
    if (sx == 0) { rr = c; gg = x; } else if (sx == 1) { rr = x; gg = c; } else if (sx == 2) { gg = c; bb = x; }
    else if (sx == 3) { gg = x; bb = c; } else if (sx == 4) { rr = x; bb = c; } else { rr = c; bb = x; }
    *r = rr + m; *g = gg + m; *b = bb + m;
}

static float hue_dist(float a, float b) {
    float d = fmodf(fabsf(a - b), 360.0f);
    return d > 180.0f ? 360.0f - d : d;
}

static const wchar_t* hue_name(float h) {
    if (h < 15.0f || h >= 345.0f) return L"red";
    if (h < 45.0f)  return L"orange";
    if (h < 70.0f)  return L"yellow";
    if (h < 100.0f) return L"lime";
    if (h < 160.0f) return L"green";
    if (h < 200.0f) return L"cyan";
    if (h < 255.0f) return L"blue";
    if (h < 285.0f) return L"violet";
    if (h < 330.0f) return L"magenta";
    return L"rose";
}

/* k-means assignment step, parallelized per sample into per-worker partial sums. */
typedef struct {
    const float (*lab)[3];
    const uint8_t (*rgb)[3];
    const float* lin;
    const uint8_t* incl;
    const float (*cen)[3];
    int K;
    double pacc[TP_MAX][PL_MAX_K][3];
    double plin[TP_MAX][PL_MAX_K][3];
    int    pcnt[TP_MAX][PL_MAX_K];
} KmCtx;
static KmCtx g_km;

static void km_assign(int lo, int hi, int idx, void* vp) {
    KmCtx* c = (KmCtx*)vp;
    double (*acc)[3] = c->pacc[idx];
    double (*lin)[3] = c->plin[idx];
    int* cnt = c->pcnt[idx];
    for (int k = 0; k < c->K; ++k) { acc[k][0] = acc[k][1] = acc[k][2] = 0.0; lin[k][0] = lin[k][1] = lin[k][2] = 0.0; cnt[k] = 0; }
    for (int i = lo; i < hi; ++i) {
        if (!c->incl[i]) continue;
        int bk = 0;
        float bd = 1e30f;
        for (int k = 0; k < c->K; ++k) {
            float dL = c->lab[i][0] - c->cen[k][0], da = c->lab[i][1] - c->cen[k][1], db = c->lab[i][2] - c->cen[k][2];
            float d = dL * dL + da * da + db * db;
            if (d < bd) { bd = d; bk = k; }
        }
        acc[bk][0] += c->lab[i][0]; acc[bk][1] += c->lab[i][1]; acc[bk][2] += c->lab[i][2];
        lin[bk][0] += c->lin[c->rgb[i][0]]; lin[bk][1] += c->lin[c->rgb[i][1]]; lin[bk][2] += c->lin[c->rgb[i][2]];
        cnt[bk]++;
    }
}

static void pl_analyze(const uint32_t* img, uint32_t iw, uint32_t ih, int K, bool neutrals) {
    if (!g_lin_ready) {
        for (int q = 0; q < 256; ++q) { float c = (float)q / 255.0f; g_lin[q] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
        g_lin_ready = true;
    }
    uint32_t np = iw * ih, stride = 1;
    while (np / (stride * stride) > PL_MAX_S) stride++;
    int n = 0;
    double srg = 0, syb = 0, srg2 = 0, syb2 = 0;
    for (uint32_t yy = 0; yy < ih && n < PL_MAX_S; yy += stride)
        for (uint32_t x = 0; x < iw && n < PL_MAX_S; x += stride) {
            int r, g, b;
            px_rgb(img[yy * iw + x], &r, &g, &b);
            float lr = g_lin[r], lg = g_lin[g], lb = g_lin[b];
            float l = cbrtf(0.4122214708f * lr + 0.5363325363f * lg + 0.0514459929f * lb);
            float m = cbrtf(0.2119034982f * lr + 0.6806995451f * lg + 0.1073969566f * lb);
            float s = cbrtf(0.0883024619f * lr + 0.2817188376f * lg + 0.6299787005f * lb);
            g_pl_lab[n][0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
            g_pl_lab[n][1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
            g_pl_lab[n][2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
            rgb_to_hsv(r, g, b, &g_pl_hsv[n][0], &g_pl_hsv[n][1], &g_pl_hsv[n][2]);
            g_pl_rgb[n][0] = (uint8_t)r; g_pl_rgb[n][1] = (uint8_t)g; g_pl_rgb[n][2] = (uint8_t)b;
            double rg = (double)r - (double)g, yb = 0.5 * ((double)r + (double)g) - (double)b;
            srg += rg; syb += yb; srg2 += rg * rg; syb2 += yb * yb;
            n++;
        }
    PlState* P = &g_pl;
    P->n = n;
    memset(P->hist, 0, sizeof(P->hist));
    P->hist_total = 0.0f;
    P->nk = 0;
    P->neutral_share = 0.0f;
    P->colorful = 0.0f;
    P->warm = 0.5f;
    P->gs = 0.5f; P->gv = 0.7f;
    if (n == 0) return;
    double mrg = srg / n, myb = syb / n;
    double vrg = fmax(0.0, srg2 / n - mrg * mrg), vyb = fmax(0.0, syb2 / n - myb * myb);
    P->colorful = (float)(sqrt(vrg + vyb) + 0.3 * sqrt(mrg * mrg + myb * myb));   /* Hasler & Suesstrunk */

    /* hue weight: vividness (saturation x value) of every chromatic sample */
    static uint8_t incl[PL_MAX_S];
    int ni = 0, nneu = 0;
    double ws = 0.0, wsv = 0.0, wvv = 0.0, wwarm = 0.0;
    for (int i = 0; i < n; ++i) {
        float c = sqrtf(g_pl_lab[i][1] * g_pl_lab[i][1] + g_pl_lab[i][2] * g_pl_lab[i][2]);
        bool chroma = c >= 0.035f;
        if (!chroma) nneu++;
        incl[i] = (uint8_t)(chroma || neutrals);
        if (incl[i]) ni++;
        float h = g_pl_hsv[i][0], s = g_pl_hsv[i][1], v = g_pl_hsv[i][2];
        if (chroma && s > 0.12f && v > 0.12f) {
            float w = s * v;
            int b = (int)(h / 5.0f) % PL_BINS;
            P->hist[b] += w;
            ws += w; wsv += w * s; wvv += w * v;
            if (h < 90.0f || h >= 330.0f) wwarm += w;
        }
    }
    P->neutral_share = (float)nneu / (float)n;
    P->hist_total = (float)ws;
    if (ws > 1e-6) { P->gs = (float)(wsv / ws); P->gv = (float)(wvv / ws); P->warm = (float)(wwarm / ws); }

    /* k-means in OKLab over the included samples: farthest-point start, 10 passes */
    if (K > PL_MAX_K) K = PL_MAX_K;
    if (K > ni) K = ni;
    if (K <= 0) return;
    float cen[PL_MAX_K][3];
    double mL = 0, ma = 0, mb = 0;
    for (int i = 0; i < n; ++i) if (incl[i]) { mL += g_pl_lab[i][0]; ma += g_pl_lab[i][1]; mb += g_pl_lab[i][2]; }
    mL /= ni; ma /= ni; mb /= ni;
    static float mind[PL_MAX_S];
    int first = 0;
    float best = 1e30f;
    for (int i = 0; i < n; ++i) {
        if (!incl[i]) continue;
        float dL = g_pl_lab[i][0] - (float)mL, da = g_pl_lab[i][1] - (float)ma, db = g_pl_lab[i][2] - (float)mb;
        float d = dL * dL + da * da + db * db;
        if (d < best) { best = d; first = i; }
    }
    memcpy(cen[0], g_pl_lab[first], sizeof(cen[0]));
    for (int i = 0; i < n; ++i) mind[i] = 1e30f;
    for (int k = 1; k < K; ++k) {
        int fp = first;
        float fd = -1.0f;
        for (int i = 0; i < n; ++i) {
            if (!incl[i]) continue;
            float dL = g_pl_lab[i][0] - cen[k - 1][0], da = g_pl_lab[i][1] - cen[k - 1][1], db = g_pl_lab[i][2] - cen[k - 1][2];
            float d = dL * dL + da * da + db * db;
            if (d < mind[i]) mind[i] = d;
            if (mind[i] > fd) { fd = mind[i]; fp = i; }
        }
        memcpy(cen[k], g_pl_lab[fp], sizeof(cen[k]));
    }
    double acc[PL_MAX_K][3], lin[PL_MAX_K][3];
    int cnt[PL_MAX_K];
    g_km.lab = g_pl_lab; g_km.rgb = g_pl_rgb; g_km.lin = g_lin; g_km.incl = incl; g_km.cen = cen; g_km.K = K;
    for (int it = 0; it < 10; ++it) {
        int used = parallel_for(n, km_assign, &g_km);   /* nearest centroid per sample, across cores */
        memset(acc, 0, sizeof(acc)); memset(lin, 0, sizeof(lin)); memset(cnt, 0, sizeof(cnt));
        for (int u = 0; u < used; ++u)
            for (int k = 0; k < K; ++k) {
                acc[k][0] += g_km.pacc[u][k][0]; acc[k][1] += g_km.pacc[u][k][1]; acc[k][2] += g_km.pacc[u][k][2];
                lin[k][0] += g_km.plin[u][k][0]; lin[k][1] += g_km.plin[u][k][1]; lin[k][2] += g_km.plin[u][k][2];
                cnt[k]   += g_km.pcnt[u][k];
            }
        for (int k = 0; k < K; ++k)
            if (cnt[k]) for (int c = 0; c < 3; ++c) cen[k][c] = (float)(acc[k][c] / cnt[k]);
    }
    for (int k = 0; k < K; ++k) {
        if (!cnt[k]) continue;
        PlSwatch* sw = &P->meas[P->nk++];
        for (int c = 0; c < 3; ++c) sw->rgb[c] = srgb_enc((float)(lin[k][c] / cnt[k]));
        sw->w = (float)cnt[k] / (float)ni;
        float hh, ss, vv;
        rgb_to_hsv((int)(sw->rgb[0] * 255.0f), (int)(sw->rgb[1] * 255.0f), (int)(sw->rgb[2] * 255.0f), &hh, &ss, &vv);
        sw->hue = hh;
    }
    for (int a = 0; a < P->nk; ++a)            /* largest share first */
        for (int b = a + 1; b < P->nk; ++b)
            if (P->meas[b].w > P->meas[a].w) { PlSwatch tmp = P->meas[a]; P->meas[a] = P->meas[b]; P->meas[b] = tmp; }
}

static int harmony_spokes(int mode, float* off) {
    switch (mode) {
    case RATA_VPL_MONO:          off[0] = 0; return 1;
    case RATA_VPL_ANALOGOUS:     off[0] = 0; off[1] = -30; off[2] = 30; return 3;
    case RATA_VPL_COMPLEMENTARY: off[0] = 0; off[1] = 180; return 2;
    case RATA_VPL_SPLIT:         off[0] = 0; off[1] = 150; off[2] = 210; return 3;
    case RATA_VPL_TRIADIC:       off[0] = 0; off[1] = 120; off[2] = 240; return 3;
    case RATA_VPL_TETRADIC:      off[0] = 0; off[1] = 90; off[2] = 180; off[3] = 270; return 4;
    default:                     return 0;
    }
}

/* Weight of the hue histogram within reach (25 degrees, tapering) of angle a */
static float pl_cover(float a) {
    float sum = 0.0f;
    for (int b = 0; b < PL_BINS; ++b) {
        float d = hue_dist((float)b * 5.0f + 2.5f, a);
        if (d < 25.0f) sum += g_pl.hist[b] * (1.0f - d / 25.0f);
    }
    return sum;
}

static void swatch_bar(RataSurface* s, const RataTheme* th, HFONT f_sm, RECT r, const PlSwatch* sw, int n, bool hex) {
    float tot = 0.0f;
    for (int i = 0; i < n; ++i) tot += fmaxf(sw[i].w, 0.06f);
    int W = r.right - r.left, x = r.left;
    frame_box(s, th, r);
    for (int i = 0; i < n; ++i) {
        int w = i == n - 1 ? r.right - x : (int)((float)W * fmaxf(sw[i].w, 0.06f) / tot);
        COLORREF c = RGB((int)(sw[i].rgb[0] * 255.0f + 0.5f), (int)(sw[i].rgb[1] * 255.0f + 0.5f), (int)(sw[i].rgb[2] * 255.0f + 0.5f));
        rata_fill_rect(s, (RECT){ x + 1, r.top + 1, x + w - (i == n - 1 ? 1 : 0), r.bottom - 1 }, c, 1.0f);
        if (i) vline(s, x, r.top + 1, r.bottom - 1, th->bg_canvas, 1.0f);
        wchar_t t[24];
        if (hex) swprintf(t, 24, L"#%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
        else     swprintf(t, 24, L"%.0f%%", (double)(sw[i].w * 100.0f));
        if (w >= (hex ? 54 : 28))
            flush_text(s, (RECT){ x, r.bottom + 2, x + w, r.bottom + 16 }, t, th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        x += w;
    }
}

static int palette_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                          const uint32_t* img, uint32_t iw, uint32_t ih, bool full, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)clampf(v[RATA_VPL_MODE], 0.0f, (float)(RATA_VPL_MODE_COUNT - 1));
    int K = (int)clampf(v[RATA_VPL_COLORS], 3.0f, (float)PL_MAX_K);
    bool neu = v[RATA_VPL_NEUTRALS] >= 0.5f;
    if (g_pl.frame != g_frame_id || g_pl.k != K || g_pl.neutrals != (int)neu) {
        pl_analyze(img, iw, ih, K, neu);
        g_pl.frame = g_frame_id; g_pl.k = K; g_pl.neutrals = (int)neu;
    }
    const PlState* P = &g_pl;
    int x0 = px + 12, x1 = px + pw - 14;

    flush_text(s, (RECT){ x0, y, x1, y + 16 }, neu ? L"In the picture" : L"In the picture  ·  colored areas", th->text_soft, f_sm, DT_LEFT | DT_VCENTER);
    y += 18;
    if (P->nk) swatch_bar(s, th, f_sm, (RECT){ x0, y, x1, y + 26 }, P->meas, P->nk, false);
    else { frame_box(s, th, (RECT){ x0, y, x1, y + 26 }); flush_text(s, (RECT){ x0, y, x1, y + 26 }, L"No color: the picture is neutral", th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE); }
    y += 44;

    /* hue wheel with the weight of each hue and the harmony turned to fit it */
    float off[4];
    int ns = harmony_spokes(mode, off);
    float rot = 0.0f, fit = 0.0f;
    if (ns && P->hist_total > 1e-6f) {
        float bestv = -1.0f;
        for (int r = 0; r < 360; r += 2) {
            float sc = 0.0f;
            for (int b = 0; b < PL_BINS; ++b) {
                float a = (float)b * 5.0f + 2.5f, k = 0.0f;
                for (int q = 0; q < ns; ++q) { float d = hue_dist(a, (float)r + off[q]); if (d < 25.0f) k = fmaxf(k, 1.0f - d / 25.0f); }
                sc += P->hist[b] * k;
            }
            if (sc > bestv) { bestv = sc; rot = (float)r; }
        }
        fit = 100.0f * bestv / P->hist_total;
    }
    int side = 150;
    float cx = (float)x0 + (float)side * 0.5f, cy = (float)y + (float)side * 0.5f, R = (float)side * 0.5f - 4.0f;
    for (int a = 0; a < 360; a += 3) {
        float r, g, b;
        hsv_to_rgb((float)a, 0.85f, 0.9f, &r, &g, &b);
        float a0 = ((float)a - 90.0f) * (float)AN_PI / 180.0f, a1 = ((float)a + 3.5f - 90.0f) * (float)AN_PI / 180.0f;
        rata_draw_line_aa(s, cx + R * cosf(a0), cy + R * sinf(a0), cx + R * cosf(a1), cy + R * sinf(a1), 4.0f,
                          RGB((int)(r * 255), (int)(g * 255), (int)(b * 255)), 0.95f);
    }
    float hm = 1e-6f;
    for (int b = 0; b < PL_BINS; ++b) hm = fmaxf(hm, P->hist[b]);
    for (int b = 0; b < PL_BINS; ++b) {
        if (P->hist[b] <= 0.0f) continue;
        float a = ((float)b * 5.0f + 2.5f - 90.0f) * (float)AN_PI / 180.0f, len = (R - 10.0f) * sqrtf(P->hist[b] / hm);
        float r, g, bb;
        hsv_to_rgb((float)b * 5.0f + 2.5f, 0.7f, 0.95f, &r, &g, &bb);
        rata_draw_line_aa(s, cx + (R - 6.0f) * cosf(a), cy + (R - 6.0f) * sinf(a), cx + (R - 6.0f - len) * cosf(a), cy + (R - 6.0f - len) * sinf(a),
                          3.0f, RGB((int)(r * 255), (int)(g * 255), (int)(bb * 255)), 0.85f);
    }
    for (int q = 0; q < ns; ++q) {
        float a = (rot + off[q] - 90.0f) * (float)AN_PI / 180.0f;
        rata_draw_line_aa(s, cx, cy, cx + (R + 2.0f) * cosf(a), cy + (R + 2.0f) * sinf(a), q ? 1.2f : 1.8f, th->text, q ? 0.6f : 0.9f);
        rata_draw_circle_aa(s, cx + R * cosf(a), cy + R * sinf(a), 4.5f, th->text, 1.0f);
        rata_draw_circle_aa(s, cx + R * cosf(a), cy + R * sinf(a), 2.5f, th->bg_canvas, 1.0f);
    }
    rata_draw_circle_aa(s, cx, cy, 3.0f, th->text_soft, 0.9f);

    /* readings beside the wheel */
    int tx = x0 + side + 12, ty = y + 4;
    wchar_t t[128];
    static const wchar_t* kMode[RATA_VPL_MODE_COUNT] = { L"Measured", L"Monochromatic", L"Analogous", L"Complementary", L"Split complementary", L"Triadic", L"Tetradic" };
    if (ns) swprintf(t, 128, L"%ls  ·  fits %.0f %%", kMode[mode], (double)fit);
    else    swprintf(t, 128, L"Measured palette");
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, ns && fit >= 60.0f ? th->accent_hi : th->text, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    ty += 22;
    int bmax = 0;
    for (int b = 1; b < PL_BINS; ++b) if (P->hist[b] > P->hist[bmax]) bmax = b;
    if (P->hist_total > 1e-6f) swprintf(t, 128, L"Dominant hue %d° %ls", bmax * 5 + 2, hue_name((float)bmax * 5.0f + 2.5f));
    else                       swprintf(t, 128, L"No dominant hue");
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    ty += 20;
    const wchar_t* cw = P->colorful < 15.0f ? L"not colorful" : P->colorful < 33.0f ? L"slightly" : P->colorful < 45.0f ? L"moderately"
                      : P->colorful < 59.0f ? L"averagely" : P->colorful < 82.0f ? L"quite" : L"highly";
    swprintf(t, 128, L"Colorfulness %.0f  (%ls)", (double)P->colorful, cw);
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    ty += 20;
    swprintf(t, 128, L"Warm %.0f %%  ·  Cool %.0f %%", (double)(P->warm * 100.0f), (double)((1.0f - P->warm) * 100.0f));
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    ty += 20;
    swprintf(t, 128, L"Neutral areas %.0f %%", (double)(P->neutral_share * 100.0f));
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    ty += 20;
    swprintf(t, 128, L"Saturation %.0f %%  ·  value %.0f %%", (double)(P->gs * 100.0f), (double)(P->gv * 100.0f));
    flush_text(s, (RECT){ tx, ty, x1, ty + 18 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += side + 10;

    /* the suggested palette: one color per spoke (as saturated and bright as the picture is at
       that hue), widened with lighter and darker steps up to the number of colors asked for */
    PlSwatch sug[PL_MAX_K];
    int nsug = 0;
    if (!ns) {
        for (int i = 0; i < P->nk; ++i) sug[nsug++] = P->meas[i];
    } else if (P->hist_total > 1e-6f) {
        float base_s[4], base_v[4], cov[4];
        for (int q = 0; q < ns; ++q) {
            float a = rot + off[q];
            double w = 0, ss = 0, vv = 0;
            for (int i = 0; i < P->n; ++i) {
                float h = g_pl_hsv[i][0], sa = g_pl_hsv[i][1], va = g_pl_hsv[i][2];
                if (sa <= 0.12f || va <= 0.12f || hue_dist(h, a) > 25.0f) continue;
                float wi = sa * va;
                w += wi; ss += wi * sa; vv += wi * va;
            }
            cov[q] = pl_cover(a) / P->hist_total;
            if (w > 1e-3 * P->hist_total) { base_s[q] = (float)(ss / w); base_v[q] = (float)(vv / w); }
            else                          { base_s[q] = P->gs; base_v[q] = P->gv; }   /* hue absent: the picture's own vividness */
        }
        int want = K < ns ? ns : K;
        if (mode == RATA_VPL_MONO) {
            for (int i = 0; i < want; ++i) {
                float vv = 0.25f + 0.7f * (float)i / (float)(want - 1);
                PlSwatch* w = &sug[nsug++];
                hsv_to_rgb(rot, base_s[0] * (1.0f - 0.35f * (vv - 0.25f)), vv, &w->rgb[0], &w->rgb[1], &w->rgb[2]);
                w->w = 1.0f / (float)want;
                w->hue = rot;
            }
        } else {
            for (int i = 0; i < want && nsug < PL_MAX_K; ++i) {
                int q = i % ns, step = i / ns;               /* 0: the hue itself, 1: lighter, 2: darker ... */
                float ss = base_s[q], vv = base_v[q];
                if (step % 2 == 1) { ss *= 0.55f; vv = vv + (1.0f - vv) * 0.6f; }
                else if (step > 0) { vv *= 0.55f; }
                PlSwatch* w = &sug[nsug++];
                hsv_to_rgb(rot + off[q], clampf(ss, 0.0f, 1.0f), clampf(vv, 0.0f, 1.0f), &w->rgb[0], &w->rgb[1], &w->rgb[2]);
                w->w = fmaxf(cov[q], 0.02f) / (float)(1 + step);
                w->hue = rot + off[q];
            }
        }
    }
    flush_text(s, (RECT){ x0, y, x1, y + 16 }, ns ? L"Suggested palette  ·  wider = already more present" : L"Measured palette",
               th->text_soft, f_sm, DT_LEFT | DT_VCENTER);
    y += 18;
    if (nsug) swatch_bar(s, th, f_sm, (RECT){ x0, y, x1, y + 30 }, sug, nsug, true);
    else { frame_box(s, th, (RECT){ x0, y, x1, y + 30 }); flush_text(s, (RECT){ x0, y, x1, y + 30 }, L"No hue to build on", th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE); }
    y += 50;
    swprintf(t, 128, L"Measured on the %ls%u×%u picture", full ? L"full " : L"", iw, ih);
    flush_text(s, (RECT){ x0, y, x1, y + 16 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 24;
}

/* ---- attention -------------------------------------------------------------------------------
   Bottom-up saliency after Itti, Koch & Niebur (1998): center-surround contrast of intensity,
   red-green and blue-yellow opponency and edge energy, each map normalized so that a few strong
   peaks outweigh many weak ones, summed, with an optional center bias (people look at the
   middle first, Tatler 2007). The gaze path is the classic winner-take-all with inhibition of
   return: the strongest point is looked at, suppressed, and the next one follows. */

#define AT_MAX_W 160
#define AT_MAX_H 160

typedef struct AtState {
    uint32_t frame;
    int      fix_n;
    float    cbias;
    int      w, h;
    float    sal[AT_MAX_W * AT_MAX_H];
    float    fx[12], fy[12];
    int      nf;
    float    focus, thirds;
} AtState;
static AtState g_at = { .frame = 0xFFFFFFFFu };

static void box_blur(float* m, int w, int h, int r, float* tmp) {
    if (r < 1) return;
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) {
            float acc = 0.0f;
            int cnt = 0;
            for (int x = 0; x <= r && x < w; ++x) { acc += m[y * w + x]; cnt++; }
            for (int x = 0; x < w; ++x) {
                tmp[y * w + x] = acc / (float)cnt;
                int xo = x - r, xi = x + r + 1;
                if (xo >= 0) { acc -= m[y * w + xo]; cnt--; }
                if (xi < w)  { acc += m[y * w + xi]; cnt++; }
            }
        }
        for (int x = 0; x < w; ++x) {
            float acc = 0.0f;
            int cnt = 0;
            for (int y = 0; y <= r && y < h; ++y) { acc += tmp[y * w + x]; cnt++; }
            for (int y = 0; y < h; ++y) {
                m[y * w + x] = acc / (float)cnt;
                int yo = y - r, yi = y + r + 1;
                if (yo >= 0) { acc -= tmp[yo * w + x]; cnt--; }
                if (yi < h)  { acc += tmp[yi * w + x]; cnt++; }
            }
        }
    }
}

/* Itti's N(.): to 0..1, then weighted by how much the peak stands above the mean */
static void sal_norm(float* m, int n) {
    float mn = 1e30f, mx = -1e30f;
    for (int i = 0; i < n; ++i) { mn = fminf(mn, m[i]); mx = fmaxf(mx, m[i]); }
    if (mx - mn < 1e-9f) { memset(m, 0, sizeof(float) * (size_t)n); return; }
    double mean = 0.0;
    for (int i = 0; i < n; ++i) { m[i] = (m[i] - mn) / (mx - mn); mean += m[i]; }
    mean /= n;
    float k = (float)((1.0 - mean) * (1.0 - mean));
    for (int i = 0; i < n; ++i) m[i] *= k;
}

static void center_surround(const float* f, float* out, int w, int h, float* a, float* b, float* tmp) {
    static const int kC[2] = { 1, 2 }, kS[2] = { 5, 9 };
    int n = w * h;
    memset(out, 0, sizeof(float) * (size_t)n);
    for (int c = 0; c < 2; ++c)
        for (int s = 0; s < 2; ++s) {
            memcpy(a, f, sizeof(float) * (size_t)n);
            memcpy(b, f, sizeof(float) * (size_t)n);
            box_blur(a, w, h, kC[c], tmp);
            box_blur(b, w, h, kS[s], tmp);
            for (int i = 0; i < n; ++i) out[i] += fabsf(a[i] - b[i]);
        }
}

static void at_analyze(const uint32_t* img, uint32_t iw, uint32_t ih, int fix_n, float cbias) {
    AtState* A = &g_at;
    int w = AT_MAX_W, h = (int)((float)AT_MAX_W * (float)ih / (float)iw + 0.5f);
    if (h > AT_MAX_H) { h = AT_MAX_H; w = (int)((float)AT_MAX_H * (float)iw / (float)ih + 0.5f); }
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    A->w = w; A->h = h;
    int n = w * h;
    static float I[AT_MAX_W * AT_MAX_H], RG[AT_MAX_W * AT_MAX_H], BY[AT_MAX_W * AT_MAX_H], E[AT_MAX_W * AT_MAX_H];
    static float m1[AT_MAX_W * AT_MAX_H], m2[AT_MAX_W * AT_MAX_H], m3[AT_MAX_W * AT_MAX_H];
    static float ta[AT_MAX_W * AT_MAX_H], tb[AT_MAX_W * AT_MAX_H], tt[AT_MAX_W * AT_MAX_H];
    /* area average down to w x h (up to 6 x 6 samples per cell) */
    for (int y = 0; y < h; ++y) {
        uint32_t y0 = (uint32_t)((uint64_t)y * ih / (uint32_t)h), y1 = (uint32_t)((uint64_t)(y + 1) * ih / (uint32_t)h);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < w; ++x) {
            uint32_t x0 = (uint32_t)((uint64_t)x * iw / (uint32_t)w), x1 = (uint32_t)((uint64_t)(x + 1) * iw / (uint32_t)w);
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            uint32_t sty = (y1 - y0 > 6) ? (y1 - y0) / 6 : 1, stx = (x1 - x0 > 6) ? (x1 - x0) / 6 : 1;
            for (uint32_t yy = y0; yy < y1 && yy < ih; yy += sty)
                for (uint32_t xx = x0; xx < x1 && xx < iw; xx += stx) {
                    uint32_t p = img[yy * iw + xx];
                    sr += (p >> 16) & 255u; sg += (p >> 8) & 255u; sb += p & 255u; cnt++;
                }
            if (!cnt) cnt = 1;
            float r = (float)sr / (255.0f * (float)cnt), g = (float)sg / (255.0f * (float)cnt), b = (float)sb / (255.0f * (float)cnt);
            int k = y * w + x;
            I[k] = (r + g + b) / 3.0f;
            RG[k] = r - g;
            BY[k] = b - 0.5f * (r + g);
        }
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int xm = x > 0 ? x - 1 : x, xp = x < w - 1 ? x + 1 : x, ym = y > 0 ? y - 1 : y, yp = y < h - 1 ? y + 1 : y;
            float gx = I[y * w + xp] - I[y * w + xm], gy = I[yp * w + x] - I[ym * w + x];
            E[y * w + x] = sqrtf(gx * gx + gy * gy);
        }
    center_surround(I, m1, w, h, ta, tb, tt);
    sal_norm(m1, n);
    center_surround(RG, m2, w, h, ta, tb, tt);
    center_surround(BY, m3, w, h, ta, tb, tt);
    for (int i = 0; i < n; ++i) m2[i] += m3[i];
    sal_norm(m2, n);
    memcpy(m3, E, sizeof(float) * (size_t)n);
    box_blur(m3, w, h, 2, tt);
    sal_norm(m3, n);
    const float sig = 0.3f;
    float mx = 1e-9f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int k = y * w + x;
            float dx = ((float)x + 0.5f) / (float)w - 0.5f, dy = ((float)y + 0.5f) / (float)h - 0.5f;
            float cb = expf(-(dx * dx + dy * dy) / (2.0f * sig * sig));
            A->sal[k] = (m1[k] + m2[k] + m3[k]) * ((1.0f - cbias) + cbias * cb);
        }
    box_blur(A->sal, w, h, 2, tt);
    for (int i = 0; i < n; ++i) mx = fmaxf(mx, A->sal[i]);
    double tot = 0.0;
    for (int i = 0; i < n; ++i) { A->sal[i] /= mx; tot += A->sal[i]; }

    /* how concentrated the attention is: share of the saliency in the top tenth of the area */
    int top = n / 10, hist_c[256] = { 0 };
    for (int i = 0; i < n; ++i) hist_c[(int)(A->sal[i] * 255.0f)]++;
    double top_sum = 0.0;
    int taken = 0;
    for (int b = 255; b >= 0 && taken < top; --b) {
        int use = hist_c[b] < top - taken ? hist_c[b] : top - taken;
        top_sum += (double)use * ((double)b + 0.5) / 255.0;
        taken += use;
    }
    A->focus = tot > 1e-9 ? (float)(top_sum / tot) : 0.0f;

    /* share near the four thirds intersections (within 8 % of the width) */
    double near_sum = 0.0;
    float rr = 0.08f * (float)w;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            bool in = false;
            for (int q = 0; q < 4 && !in; ++q) {
                float tx = (float)w * ((q & 1) ? 2.0f : 1.0f) / 3.0f, ty = (float)h * ((q & 2) ? 2.0f : 1.0f) / 3.0f;
                float dx = (float)x + 0.5f - tx, dy = (float)y + 0.5f - ty;
                in = dx * dx + dy * dy <= rr * rr;
            }
            if (in) near_sum += A->sal[y * w + x];
        }
    A->thirds = tot > 1e-9 ? (float)(near_sum / tot) : 0.0f;

    /* gaze path: winner-take-all, inhibition of return */
    memcpy(m1, A->sal, sizeof(float) * (size_t)n);
    float ior = 0.09f * (float)w;
    A->nf = 0;
    for (int f = 0; f < fix_n && f < 12; ++f) {
        int bi = 0;
        for (int i = 1; i < n; ++i) if (m1[i] > m1[bi]) bi = i;
        if (m1[bi] < 0.05f) break;
        float fxp = (float)(bi % w) + 0.5f, fyp = (float)(bi / w) + 0.5f;
        A->fx[A->nf] = fxp / (float)w;
        A->fy[A->nf] = fyp / (float)h;
        A->nf++;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float dx = (float)x + 0.5f - fxp, dy = (float)y + 0.5f - fyp;
                m1[y * w + x] *= 1.0f - expf(-(dx * dx + dy * dy) / (2.0f * ior * ior));
            }
    }
}

static COLORREF heat_col(float v) {
    static const float k[4][3] = { { 90, 40, 170 }, { 225, 60, 70 }, { 255, 185, 60 }, { 255, 248, 215 } };
    float t = clampf(v, 0.0f, 1.0f) * 3.0f;
    int i = (int)t;
    if (i > 2) i = 2;
    float f = t - (float)i;
    return RGB((int)(k[i][0] + (k[i + 1][0] - k[i][0]) * f), (int)(k[i][1] + (k[i + 1][1] - k[i][1]) * f), (int)(k[i][2] + (k[i + 1][2] - k[i][2]) * f));
}

static int attention_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, bool full, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int view = (int)clampf(v[RATA_VAT_VIEW], 0.0f, 2.0f);
    int fix_n = (int)clampf(v[RATA_VAT_FIXATIONS], 1.0f, 12.0f);
    float cbias = clampf(v[RATA_VAT_CENTER] * 0.01f, 0.0f, 1.0f);
    if (g_at.frame != g_frame_id || g_at.fix_n != fix_n || g_at.cbias != cbias) {
        at_analyze(img, iw, ih, fix_n, cbias);
        g_at.frame = g_frame_id; g_at.fix_n = fix_n; g_at.cbias = cbias;
    }
    const AtState* A = &g_at;
    int bw = pw - 26, bh = (int)((float)bw * (float)ih / (float)iw);
    if (bh > 260) { bh = 260; bw = (int)((float)bh * (float)iw / (float)ih); }
    RECT pr = { px + 12 + (pw - 26 - bw) / 2, y, px + 12 + (pw - 26 - bw) / 2 + bw, y + bh };
    frame_box(s, th, pr);
    bool heat = view != RATA_VAT_PATH, path = view != RATA_VAT_HEAT;
    /* the picture, dimmed under the heatmap so the colors of the map read */
    float dim = heat ? 0.45f : 0.9f;
    for (int yy = pr.top + 1; yy < pr.bottom - 1; ++yy) {
        uint32_t sy = (uint32_t)((uint64_t)(yy - pr.top) * ih / (uint32_t)bh);
        if (sy >= ih) sy = ih - 1;
        int my = (int)((float)(yy - pr.top) * (float)A->h / (float)bh);
        if (my >= A->h) my = A->h - 1;
        for (int xx = pr.left + 1; xx < pr.right - 1; ++xx) {
            uint32_t sx = (uint32_t)((uint64_t)(xx - pr.left) * iw / (uint32_t)bw);
            if (sx >= iw) sx = iw - 1;
            uint32_t p = img[sy * iw + sx];
            rata_blend_px(s, xx, yy, RGB((int)((float)((p >> 16) & 255u) * dim), (int)((float)((p >> 8) & 255u) * dim), (int)((float)(p & 255u) * dim)), 1.0f);
            if (heat) {
                int mx = (int)((float)(xx - pr.left) * (float)A->w / (float)bw);
                if (mx >= A->w) mx = A->w - 1;
                float sv = A->sal[my * A->w + mx];
                float a = clampf((sv - 0.12f) / 0.55f, 0.0f, 0.78f);
                if (a > 0.0f) rata_blend_px(s, xx, yy, heat_col(sv), a);
            }
        }
    }
    if (v[RATA_VAT_THIRDS] >= 0.5f) {
        for (int q = 1; q < 3; ++q) {
            int gx = pr.left + bw * q / 3, gy = pr.top + bh * q / 3;
            vline(s, gx, pr.top + 1, pr.bottom - 1, RGB(255, 255, 255), 0.35f);
            hline(s, pr.left + 1, pr.right - 1, gy, RGB(255, 255, 255), 0.35f);
        }
    }
    if (path) {
        for (int f = 1; f < A->nf; ++f) {
            float fx = (float)pr.left + A->fx[f] * (float)bw, fy = (float)pr.top + A->fy[f] * (float)bh;
            float qx = (float)pr.left + A->fx[f - 1] * (float)bw, qy = (float)pr.top + A->fy[f - 1] * (float)bh;
            rata_draw_line_aa(s, qx, qy, fx, fy, 1.6f, RGB(255, 255, 255), 0.75f);
        }
        for (int f = 0; f < A->nf; ++f) {
            float fx = (float)pr.left + A->fx[f] * (float)bw, fy = (float)pr.top + A->fy[f] * (float)bh;
            rata_draw_circle_aa(s, fx, fy, 9.0f, th->bg_canvas, 0.85f);
            rata_draw_circle_aa(s, fx, fy, 9.0f, f == 0 ? th->accent_hi : RGB(255, 255, 255), 0.25f);
            wchar_t nb[4];
            swprintf(nb, 4, L"%d", f + 1);
            flush_text(s, (RECT){ (int)fx - 9, (int)fy - 9, (int)fx + 10, (int)fy + 10 }, nb, f == 0 ? th->accent_hi : RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
    int yt = pr.bottom + 6;
    wchar_t t[128];
    const wchar_t* fw = A->focus >= 0.45f ? L"one clear subject" : A->focus >= 0.3f ? L"a few focal points" : L"spread out, busy";
    swprintf(t, 128, L"Focus %.0f %%  ·  %ls", (double)(A->focus * 100.0f), fw);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, A->focus >= 0.3f ? th->text : th->accent_hi, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    yt += 18;
    swprintf(t, 128, L"On the thirds points %.0f %%  ·  first look at %.0f %%, %.0f %%", (double)(A->thirds * 100.0f),
             A->nf ? (double)(A->fx[0] * 100.0f) : 50.0, A->nf ? (double)(A->fy[0] * 100.0f) : 50.0);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    yt += 18;
    swprintf(t, 128, L"Bottom-up saliency (Itti-Koch)  ·  %ls%u×%u picture", full ? L"full " : L"", iw, ih);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 26;
}

/* ---- audio: tonality (key / scale) --------------------------------------------------------
   The chromagram (energy per pitch class, folded over octaves) is averaged over a few seconds
   and matched against weighted scale profiles for every tonic: the Western modes and the
   harmonic / melodic minor and harmonic major on the 12-tone grid, and the main maqamat on a
   quarter-tone (24) grid, so neutral (half-flat) degrees are caught. The best correlation names
   the key and its notes are spelled out. After Krumhansl & Schmuckler's profile matching. */

typedef struct TonScale { const wchar_t* name; uint8_t micro; uint8_t deg[7]; } TonScale;
static const TonScale kScaleDefs[] = {       /* deg: 24-TET units from the tonic (2 = one semitone) */
    { L"Major",          0, { 0, 4, 8, 10, 14, 18, 22 } },
    { L"Dorian",         0, { 0, 4, 6, 10, 14, 18, 20 } },
    { L"Phrygian",       0, { 0, 2, 6, 10, 14, 16, 20 } },
    { L"Lydian",         0, { 0, 4, 8, 12, 14, 18, 22 } },
    { L"Mixolydian",     0, { 0, 4, 8, 10, 14, 18, 20 } },
    { L"Minor",          0, { 0, 4, 6, 10, 14, 16, 20 } },
    { L"Locrian",        0, { 0, 2, 6, 10, 12, 16, 20 } },
    { L"Harmonic Minor", 0, { 0, 4, 6, 10, 14, 16, 22 } },
    { L"Melodic Minor",  0, { 0, 4, 6, 10, 14, 18, 22 } },
    { L"Harmonic Major", 0, { 0, 4, 8, 10, 14, 16, 22 } },
    { L"Rast",           1, { 0, 4, 7, 10, 14, 18, 21 } },   /* neutral 3rd and 7th */
    { L"Bayati",         1, { 0, 3, 6, 10, 14, 16, 20 } },   /* neutral 2nd */
    { L"Sikah",          1, { 0, 3, 7, 10, 13, 17, 20 } },
    { L"Saba",           1, { 0, 3, 6, 8, 14, 16, 22 } },
};
#define TON_NSCALE ((int)(sizeof(kScaleDefs) / sizeof(kScaleDefs[0])))

static void ton_profile(const TonScale* sc, float* p) {
    for (int i = 0; i < 24; ++i) p[i] = 0.0f;
    for (int d = 0; d < 7; ++d) {
        int u = sc->deg[d];
        float w = 1.0f;
        if (u == 0) w = 3.0f;                            /* tonic */
        else if (u == 14) w = 2.0f;                      /* perfect fifth */
        else if (u == 6 || u == 7 || u == 8) w = 1.5f;   /* third (minor / neutral / major) */
        p[u] = w;
    }
}

static float ton_corr(const float* a, const float* b) {   /* Pearson correlation over 24 bins */
    double ma = 0.0, mb = 0.0;
    for (int i = 0; i < 24; ++i) { ma += a[i]; mb += b[i]; }
    ma /= 24.0; mb /= 24.0;
    double num = 0.0, da = 0.0, db = 0.0;
    for (int i = 0; i < 24; ++i) { double x = a[i] - ma, yv = b[i] - mb; num += x * yv; da += x * x; db += yv * yv; }
    if (da < 1e-12 || db < 1e-12) return 0.0f;
    return (float)(num / sqrt(da * db));
}

/* Commonness prior: when two scales fit the chroma equally (a bare triad fits a scale and its
   harmonic variant alike), prefer the everyday one. Strong evidence for a raised 6th/7th or a
   neutral degree still overcomes it. Indexed like kScaleDefs. */
static const float kScalePrior[TON_NSCALE] = {
    0.06f, 0.03f, 0.03f, 0.03f, 0.03f, 0.06f, 0.02f, 0.03f, 0.02f, 0.00f, 0.01f, 0.01f, 0.00f, 0.00f
};
static void ton_detect(const float* c24, bool western, bool micro, AnState* a) {
    float best = -2.0f, best2 = -2.0f, bestr = 0.0f, best2r = 0.0f;
    int bt = 0, bs = 0, at = 0, as = 0;
    float rot[24], prof[24];
    for (int si = 0; si < TON_NSCALE; ++si) {
        if (kScaleDefs[si].micro ? !micro : !western) continue;
        ton_profile(&kScaleDefs[si], prof);
        for (int t = 0; t < 12; ++t) {
            int off = 2 * t;
            for (int i = 0; i < 24; ++i) rot[i] = c24[(off + i) % 24];
            float r = ton_corr(rot, prof);
            float sc = r + kScalePrior[si];
            if (sc > best)       { best2 = best; best2r = bestr; at = bt; as = bs; best = sc; bestr = r; bt = t; bs = si; }
            else if (sc > best2) { best2 = sc; best2r = r; at = t; as = si; }
        }
    }
    a->ton_tonic = bt; a->ton_scale = bs; a->ton_conf = bestr;
    a->ton_alt_tonic = at; a->ton_alt_scale = as; a->ton_alt_conf = best2r;
}

static const int     kLetterSemi[7] = { 0, 2, 4, 5, 7, 9, 11 };
static const wchar_t kLetterCh[7]   = { L'C', L'D', L'E', L'F', L'G', L'A', L'B' };
static const struct { int letter; int acc; } kTonicSpell[12] = {
    { 0, 0 }, { 1, -1 }, { 1, 0 }, { 2, -1 }, { 2, 0 }, { 3, 0 },
    { 3, 1 }, { 4, 0 }, { 5, -1 }, { 5, 0 }, { 6, -1 }, { 6, 0 }
};
/* Names one scale degree so the seven notes land on seven ascending letters, with the
   accidental in quarter-tones (b, half-flat, natural, half-sharp, #). */
static void ton_spell(int tonic, int scale, int degree, wchar_t* out, int cap) {
    int li = (kTonicSpell[tonic].letter + degree) % 7;
    int actual = (2 * tonic + kScaleDefs[scale].deg[degree]) % 24;
    int natural = (2 * kLetterSemi[li]) % 24;
    int diff = ((actual - natural) % 24 + 24) % 24;
    if (diff > 12) diff -= 24;
    const wchar_t* acc = diff <= -2 ? L"b" : diff == -1 ? L"½b" : diff == 0 ? L"" : diff == 1 ? L"½#" : L"#";
    swprintf(out, cap, L"%lc%ls", (wint_t)kLetterCh[li], acc);
}

static int tonality_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                           struct RataAudioEngine* audio, const RataNode* nd, int px, int pw, int y) {
    const float* v = nd->fx.val;
    static const int kSizes[3] = { 4096, 8192, 16384 };
    int n = kSizes[(int)clampf(v[RATA_ATON_SIZE], 0.0f, 2.0f)];
    int scope = (int)clampf(v[RATA_ATON_SCALES], 0.0f, 2.0f);
    bool western = scope != RATA_ATON_SC_MICROTONAL;
    bool micro   = scope != RATA_ATON_SC_WESTERN;
    float ref = v[RATA_ATON_REF]; if (ref < 390.0f) ref = 440.0f;
    int  mode = (int)clampf(v[RATA_ATON_MODE], 0.0f, 1.0f);
    /* Real-time: a short smoothing, so the read follows the chord sounding now.
       Temporal: a long window, so the chromagram averages a whole section into one key. */
    float resp = mode == RATA_ATON_MODE_TEMPORAL ? fmaxf(0.5f, v[RATA_ATON_WINDOW]) : fmaxf(0.03f, v[RATA_ATON_SMOOTH]);
    bool frozen = v[RATA_ATON_FREEZE] >= 0.5f;
    uint32_t sr = 48000;

    if (!frozen) {
        tap_fetch(audio, (uint32_t)n, &sr);
        fft_prepare(n);
        for (int i = 0; i < n; ++i) { g_re[i] = 0.5f * (g_tap[i * 2] + g_tap[i * 2 + 1]) * g_win[i]; g_im[i] = 0.0f; }
        fft_run(g_re, g_im, n);
        float df = (float)sr / (float)n;
        int half = n / 2;
        int k0 = (int)(55.0f / df);   if (k0 < 1) k0 = 1;
        int k1 = (int)(2100.0f / df); if (k1 > half) k1 = half;
        float cnow[24];
        for (int i = 0; i < 24; ++i) cnow[i] = 0.0f;
        double etot = 0.0;
        for (int k = k0; k <= k1; ++k) {
            float f = (float)k * df;
            float mag = sqrtf(g_re[k] * g_re[k] + g_im[k] * g_im[k]);
            int ui = (int)lroundf(2.0f * (69.0f + 12.0f * log2f(f / ref))) % 24;
            if (ui < 0) ui += 24;
            cnow[ui] += mag;
            etot += mag;
        }
        float env = (float)etot;
        g_an.ton_env = fmaxf(env, g_an.ton_env * expf(-g_an.dt / 0.5f));
        if (env > 1e-4f && env > 0.15f * g_an.ton_env) {   /* signal present: fold into the average */
            float sum = 0.0f;
            for (int i = 0; i < 24; ++i) sum += cnow[i];
            if (sum > 1e-9f) {
                float a = expf(-g_an.dt / resp);
                for (int i = 0; i < 24; ++i) g_an.ton_c24[i] = g_an.ton_c24[i] * a + (cnow[i] / sum) * (1.0f - a);
                g_an.ton_have = true;
            }
        }
    }
    if (g_an.ton_have) {
        ton_detect(g_an.ton_c24, western, micro, &g_an);
        float odd = 0.0f, all = 1e-9f;
        for (int i = 0; i < 24; ++i) { all += g_an.ton_c24[i]; if (i & 1) odd += g_an.ton_c24[i]; }
        g_an.ton_neutral = odd / all;
    }

    static const wchar_t* kSemi[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
    int x0 = px + 12, x1 = px + pw - 14;
    bool live = (mode == RATA_ATON_MODE_LIVE);
    bool listening = !g_an.ton_have || g_an.ton_conf < 0.1f;

    /* pitch classes sounding now (chord tones): the strongest semitone bins, loudest first */
    wchar_t notes[80] = L"";
    int nnotes = 0;
    {
        float mx = 1e-6f;
        for (int sd = 0; sd < 12; ++sd) mx = fmaxf(mx, g_an.ton_c24[2 * sd]);
        int ord[12], nc = 0;
        for (int sd = 0; sd < 12; ++sd) if (g_an.ton_c24[2 * sd] >= 0.45f * mx) ord[nc++] = sd;
        for (int a = 0; a < nc; ++a) for (int b = a + 1; b < nc; ++b)
            if (g_an.ton_c24[2 * ord[b]] > g_an.ton_c24[2 * ord[a]]) { int tt = ord[a]; ord[a] = ord[b]; ord[b] = tt; }
        if (nc > 6) nc = 6;
        for (int i = 0; i < nc; ++i) { if (i) wcscat(notes, L"  "); wcscat(notes, kSemi[ord[i]]); }
        nnotes = nc;
    }

    if (live) {
        /* Real-time: lead with the notes sounding now (chord read), key guess beneath */
        bool quiet = !g_an.ton_have || nnotes == 0;
        const wchar_t* big = quiet ? L"Listening…" : notes;
        flush_text(s, (RECT){ x0, y, x1, y + 34 }, big, quiet ? th->text_muted : th->accent_hi, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 38;
        wchar_t sub[96];
        if (quiet || listening) wcscpy(sub, L"Play or hold a chord to read its notes");
        else {
            wchar_t tn[8];
            ton_spell(g_an.ton_tonic, g_an.ton_scale, 0, tn, 8);
            swprintf(sub, 96, L"Key  ~  %ls %ls  (%.0f %%)", tn, kScaleDefs[g_an.ton_scale].name, (double)clampf(g_an.ton_conf * 100.0f, 0.0f, 100.0f));
        }
        flush_text(s, (RECT){ x0, y, x1, y + 18 }, sub, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 24;
    } else {
        /* Temporal: lead with the overall key, its scale notes beneath */
        wchar_t keystr[64];
        if (listening) wcscpy(keystr, L"Collecting…");
        else {
            wchar_t tn[8];
            ton_spell(g_an.ton_tonic, g_an.ton_scale, 0, tn, 8);
            swprintf(keystr, 64, L"%ls %ls", tn, kScaleDefs[g_an.ton_scale].name);
        }
        flush_text(s, (RECT){ x0, y, x1 - 56, y + 34 }, keystr, listening ? th->text_muted : th->accent_hi, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        if (!listening) {
            wchar_t cf[24];
            swprintf(cf, 24, L"%.0f %%", (double)clampf(g_an.ton_conf * 100.0f, 0.0f, 100.0f));
            flush_text(s, (RECT){ x1 - 56, y + 6, x1, y + 34 }, cf, th->text_soft, f_sm, DT_RIGHT | DT_VCENTER);
        }
        y += 38;
        if (!listening) {
            wchar_t line[96] = L"";
            for (int d = 0; d < 7; ++d) { wchar_t nn[8]; ton_spell(g_an.ton_tonic, g_an.ton_scale, d, nn, 8); if (d) wcscat(line, L"   "); wcscat(line, nn); }
            flush_text(s, (RECT){ x0, y, x1, y + 18 }, line, th->text, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        } else {
            flush_text(s, (RECT){ x0, y, x1, y + 18 }, L"Play the section to find its overall key", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
        }
        y += 24;
    }

    /* chromagram: 24 quarter-tone bars, scale degrees highlighted, 12 semitone labels */
    RECT pr = { px + 24, y, px + pw - 14, y + 92 };
    frame_box(s, th, pr);
    int W = pr.right - pr.left - 2, H = pr.bottom - pr.top - 4;
    float cmax = 1e-6f;
    for (int i = 0; i < 24; ++i) cmax = fmaxf(cmax, g_an.ton_c24[i]);
    bool in24[24];
    for (int i = 0; i < 24; ++i) in24[i] = false;
    if (!listening) for (int d = 0; d < 7; ++d) in24[(2 * g_an.ton_tonic + kScaleDefs[g_an.ton_scale].deg[d]) % 24] = true;
    for (int i = 0; i < 24; ++i) {
        int bx0 = pr.left + 1 + i * W / 24, bx1 = pr.left + 1 + (i + 1) * W / 24;
        int inset = (i & 1) ? 3 : 1;
        float hgt = g_an.ton_c24[i] / cmax;
        int top = pr.bottom - 2 - (int)(hgt * (float)H);
        if (hgt > 0.01f) rata_fill_rect(s, (RECT){ bx0 + inset, top, bx1 - inset, pr.bottom - 2 }, in24[i] ? th->accent_hi : th->text_soft, in24[i] ? 0.9f : 0.4f);
    }
    for (int sd = 0; sd < 12; ++sd) {
        int bx = pr.left + 1 + (2 * sd) * W / 24;
        bool tonic = !listening && !live && sd == g_an.ton_tonic;
        flush_text(s, (RECT){ bx - 6, pr.bottom + 2, bx + W / 12, pr.bottom + 16 }, kSemi[sd], tonic ? th->accent_hi : th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    y = pr.bottom + 20;

    wchar_t t[160];
    if (!listening && g_an.ton_alt_conf > 0.0f) {
        wchar_t an[8];
        ton_spell(g_an.ton_alt_tonic, g_an.ton_alt_scale, 0, an, 8);
        swprintf(t, 160, L"Also likely  %ls %ls  ·  neutral content %.0f %%",
                 an, kScaleDefs[g_an.ton_alt_scale].name, (double)(g_an.ton_neutral * 100.0f));
        flush_text(s, (RECT){ x0, y, x1, y + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    y += 18;
    const wchar_t* scn = scope == RATA_ATON_SC_WESTERN ? L"12-tone" : scope == RATA_ATON_SC_MICROTONAL ? L"maqam" : L"auto";
    if (live) swprintf(t, 160, L"Real-time  ·  %ls scales  ·  A4 = %.0f Hz%ls", scn, (double)ref, frozen ? L"  ·  Frozen" : L"");
    else      swprintf(t, 160, L"Temporal %.0f s  ·  %ls scales  ·  A4 = %.0f Hz%ls", (double)fmaxf(0.5f, v[RATA_ATON_WINDOW]), scn, (double)ref, frozen ? L"  ·  Frozen" : L"");
    flush_text(s, (RECT){ x0, y, x1, y + 18 }, t, frozen ? th->accent_hi : th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 26;
}

/* ---- entry --------------------------------------------------------------------------------- */

int rata_analyzer_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                         struct RataAudioEngine* audio, const RataNode* nd, int node_idx,
                         int px, int pw, int y, POINT mpt) {
    if (!s || !th || !nd || !rata_node_is_analyzer(nd)) return y;
    if (nd->kind == RATA_NODE_AUDIO_PROC) {
        if (nd->proc_type == RATA_APROC_TUNER || !audio) return y;
        if (nd->proc_type != RATA_APROC_LOUDNESS) {   /* Loudness reads its own meter */
            rata_audio_tap_set(audio, node_idx);
            g_tap_used = true;
        }
        g_audio_drawn = true;
        an_begin(nd, node_idx, audio);
        switch (nd->proc_type) {
        case RATA_APROC_WAVEFORM: return waveform_render(s, th, f_sm, audio, nd, px, pw, y);
        case RATA_APROC_SPECTRUM: return spectrum_render(s, th, f_sm, audio, nd, px, pw, y, mpt);
        case RATA_APROC_STEREO:   return stereo_render(s, th, f_sm, audio, nd, px, pw, y);
        case RATA_APROC_LOUDNESS: return loudness_render(s, th, f_sm, f_big, audio, nd, node_idx, px, pw, y, mpt);
        case RATA_APROC_TONALITY: return tonality_render(s, th, f_sm, f_big, audio, nd, px, pw, y);
        default: return y;
        }
    }
    an_begin(nd, node_idx, NULL);
    g_video_drawn = true;
    /* Measure the picture at output resolution; the 320x180 preview stands in until the first
       full-size frame is ready. Each new frame bumps g_frame_id, and the scopes count it once. */
    rata_screen_analysis_request();
    if (!g_full) g_full = (uint32_t*)malloc((size_t)RATA_SCREEN_ANALYSIS_MAX_PX * sizeof(uint32_t));
    uint32_t iw = 0, ih = 0, seq = g_full_seq;
    const uint32_t* img = NULL;
    bool full = false;
    if (g_full && rata_screen_analysis_copy(g_full, RATA_SCREEN_ANALYSIS_MAX_PX, &seq, &iw, &ih) && iw && ih) {
        if (seq != g_full_seq) { g_full_seq = seq; g_frame_id++; }
        img = g_full;
        full = true;
    } else {
        g_full_seq = 0xFFFFFFFFu;
        if (rata_screen_preview_copy(g_img, RATA_SCREEN_PREVIEW_MAX_W, RATA_SCREEN_PREVIEW_MAX_H, &iw, &ih) && iw && ih) {
            img = g_img;
            g_frame_id++;
        }
    }
    bool ok = img != NULL;
    switch (nd->proc_type) {
    case RATA_VPROC_HISTOGRAM:   return ok ? histogram_render(s, th, f_sm, nd, img, iw, ih, full, px, pw, y) : no_picture(s, th, f_sm, px, pw, y, 150);
    case RATA_VPROC_WAVEFORM:    return ok ? vwaveform_render(s, th, f_sm, nd, img, iw, ih, full, px, pw, y) : no_picture(s, th, f_sm, px, pw, y, 170);
    case RATA_VPROC_VECTORSCOPE: return ok ? vectorscope_render(s, th, f_sm, nd, img, iw, ih, full, px, pw, y) : no_picture(s, th, f_sm, px, pw, y, 200);
    case RATA_VPROC_PALETTE:     return ok ? palette_render(s, th, f_sm, nd, img, iw, ih, full, px, pw, y) : no_picture(s, th, f_sm, px, pw, y, 200);
    case RATA_VPROC_ATTENTION:   return ok ? attention_render(s, th, f_sm, nd, img, iw, ih, full, px, pw, y) : no_picture(s, th, f_sm, px, pw, y, 200);
    default: return y;
    }
}

bool rata_analyzer_click(POINT pt) {
    if (g_an.node >= 0 && g_an.ld_audio && g_an.type == RATA_APROC_LOUDNESS && g_an.kind == RATA_NODE_AUDIO_PROC && PtInRect(&g_an.ld_reset, pt)) {
        rata_audio_loudness_reset(g_an.ld_audio, g_an.ld_node);
        return true;
    }
    return false;
}

void rata_analyzer_frame_end(struct RataAudioEngine* audio) {
    if (!g_tap_used && audio) rata_audio_tap_set(audio, -1);
    if (!g_audio_drawn && g_an.kind == RATA_NODE_AUDIO_PROC) g_an.node = -1;
    /* No video analyzer on screen: give back the output-resolution analysis frame (~8 MB) */
    if (!g_video_drawn && g_full) { free(g_full); g_full = NULL; g_full_seq = 0xFFFFFFFFu; }
    g_tap_used = false;
    g_audio_drawn = false;
    g_video_drawn = false;
}
