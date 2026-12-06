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
} AnState;

static AnState  g_an = { .node = -1 };
static bool     g_tap_used;            /* this paint pointed the tap at an analyzer */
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

    RECT pr = { px + 44, y, px + pw - 14, y + 190 };
    int w = pr.right - pr.left - 2;
    if (w > SPEC_COLS) w = SPEC_COLS;
    if (w < 16) return y;
    if (g_an.spec_w != w) {
        g_an.spec_w = w;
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
                float* sp = &g_an.spec[c][x];
                *sp = d > *sp ? d : fmaxf(d, *sp - fall);
                float* pk = &g_an.peak[c][x];
                *pk = *sp > *pk ? *sp : *pk - 3.0f * g_an.dt;
            }
        }
    }

    /* grid */
    frame_box(s, th, pr);
    float lr = log2f(fhi / flo);
    float dstep = (dhi - dlo) > 60.0f ? 12.0f : 6.0f;
    for (float g = ceilf(dlo / dstep) * dstep; g <= dhi + 0.01f; g += dstep) {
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
    for (int c = nch - 1; c >= 0; --c) {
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

    /* peak meters: the block peaks published since the last frame */
    LONG from = g_an.ld_seen < 0 ? seq - 1 : g_an.ld_seen;
    if (from < seq0) from = seq0;
    if (seq - from > (LONG)RATA_LOUD_HIST - 8) from = seq - ((LONG)RATA_LOUD_HIST - 8);
    float pk[2] = { 0.0f, 0.0f };
    for (LONG b = from; b < seq; ++b) {
        uint32_t k = (uint32_t)b % RATA_LOUD_HIST;
        for (int c = 0; c < 2; ++c) if (m->pk[c][k] > pk[c]) pk[c] = m->pk[c][k];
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
    float max_pk = m->max_pk;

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
    wchar_t t[128], a[16], b[16], mx[16];
    if (g_an.pk_hold[0] <= -119.0f) wcscpy(a, L"\u2014"); else swprintf(a, 16, L"%.1f", (double)g_an.pk_hold[0]);
    if (g_an.pk_hold[1] <= -119.0f) wcscpy(b, L"\u2014"); else swprintf(b, 16, L"%.1f", (double)g_an.pk_hold[1]);
    if (max_pk <= 1e-6f) wcscpy(mx, L"\u2014"); else swprintf(mx, 16, L"%.1f", (double)db_of(max_pk));
    swprintf(t, 128, L"Sample peak  L %ls  \u00B7  R %ls  \u00B7  Max %ls dBFS", a, b, mx);
    bool over = max_pk > 1e-6f && db_of(max_pk) > warn;
    flush_text(s, (RECT){ px + 12, y, px + pw - 14, y + 18 }, t, over ? th->danger : th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    flush_text(s, (RECT){ px + 12, y + 18, px + pw - 14, y + 36 }, L"Measured all the time  \u00B7  click Integrated to reset",
               th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 44;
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
    if (full) swprintf(t, 128, L"Measured on the full %u×%u picture", iw, ih);
    else swprintf(t, 128, L"Measured on the %u×%u preview  ·  full size on the way", iw, ih);
    flush_text(s, (RECT){ px + 12, yt + 52, px + pw - 14, yt + 70 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 78;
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
        default: return y;
        }
    }
    an_begin(nd, node_idx, NULL);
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
    g_tap_used = false;
    g_audio_drawn = false;
}
