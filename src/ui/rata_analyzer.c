#include "ui/rata_analyzer.h"
#include "ui/rata_diagnosis.h"
#include "ui/rata_match_view.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"
#include "audio/rata_audio.h"
#include "audio/rata_tonality.h"
#include "audio/processors/rata_proc.h"
#include "video/rata_screen.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define AN_PI      3.14159265358979323846
#define FFT_MAX    65536                /* Tonality at 192 kHz; the others stop at 16384 */
#define SPEC_COLS  1024
#define SG_ROWS    200                  /* spectrogram history, whatever its length in seconds */
#define POL_N      121                  /* polar level: directions over 180 degrees */
#define SQ_MAX     280                  /* goniometer / vectorscope side, at most */
#define TAP_MAX    RATA_AUDIO_TAP_FRAMES   /* g_tap holds the whole ring */
#define DELAY_MAX  65536u               /* a branch waits at most this long for the others */
#define TAP_READ   (RATA_AUDIO_TAP_FRAMES - DELAY_MAX - 8192u)   /* read at most: clear of what is being written */
#define VW_MAX_W   1024
#define VW_MAX_H   256
#define SCR_COLS_MAX 1920                /* widest analysis frame (RATA_SCREEN_ANALYSIS_MAX_PX) */

/* ---- state of the analyzer on screen ------------------------------------------------------ */

typedef struct AnState {
    int       kind, type;
    ULONGLONG last_ms;
    uint32_t  drawn, clock;             /* the paint it was last drawn in, and the moment it showed */
    bool      fresh;                    /* there is a new moment to measure */
    uint32_t  seq;                      /* the picture being measured, 0 = none */
    uint32_t  delay;                    /* frames it waits so that all the branches of a sound show the same of it */
    void*     mem[2];                   /* what only one kind of them needs (an_mem) */
    size_t    mem_n[2];
    uint32_t  start_wpos, last_wpos;
    float     dt;
    /* spectrum */
    int       spec_w;
    float     spec[2][SPEC_COLS], peak[2][SPEC_COLS];
    bool      spec_live;
    uint8_t   sg[SG_ROWS][SPEC_COLS];  /* dB + 200, newest row at sg_head */
    float     sg_cur[SPEC_COLS], sg_max[SPEC_COLS], sg_t, sg_len;
    float     avg[2][SPEC_COLS], avg_w;                 /* averaged power and how full the average is */
    float     ref[2][SPEC_COLS], ref_lo, ref_hi, run_t; /* reference curve without slope, on its own axis */
    int       ref_w, ref_ch;
    int       sg_head, sg_n;
    /* waveform */
    uint32_t  wf_n, wf_sr;
    bool      wf_have;                  /* its samples: an_mem(0) */
    /* goniometer */
    int       gon_side;
    float     gon[SQ_MAX * SQ_MAX];
    float     gon_env, s_lr, s_ll, s_rr;
    float     pol[POL_N];
    float     bz[2][4][2], b_lr[3], b_ll[3], b_rr[3];   /* band filters and their products */
    /* loudness (the meter runs in the audio thread; these are the display's ballistics) */
    LONG      ld_seen;
    float     pk[2], pk_hold[2], pk_hold_t[2];
    RECT      ld_reset;                 /* the Integrated box: a click starts it over */
    /* tonality (key / scale): smoothed quarter-tone chromagram and the last detection */
    float     ton_c24[RATA_TON_PC];     /* 0 = C, 2 units per semitone; an exponential average */
    float     ton_env, ton_tonal;       /* smoothed level and tonalness, for the silence and noise gates */
    bool      ton_have, ton_micro;
    float     ton_ref;                  /* the grid (ton_micro, ton_ref) the average was made on */
    RataTonKey ton_key, ton_alt;
    float     ton_neutral;
} AnState;

static AnState* g_state[RATA_MAX_NODES];
static AnState* g_an_cur;              /* the one being drawn */
#define g_an    (*g_an_cur)
#define g_frame_id (g_an_cur->seq)     /* another number whenever the picture being measured is another one */
static uint32_t g_clock;               /* the moment all of them show: position in the taps */
static uint32_t g_sr = 48000;
static uint32_t g_frame = 1;           /* paints */
static bool     g_hold;                /* all of them stand still */
static float    g_tap[TAP_MAX * 2u];
static float    g_re[FFT_MAX], g_im[FFT_MAX];
static float    g_win[FFT_MAX];
static int      g_win_n, g_win_type;
static float    g_win_sum;             /* of the window: a full-scale sine reads 0 dB with any of them */
static float    g_tw_c[FFT_MAX / 2], g_tw_s[FFT_MAX / 2];
static bool     g_tw_ready;
static float    g_pow[2][FFT_MAX / 2 + 1];
static double   g_cum[FFT_MAX / 2 + 2];
static uint32_t g_dots[VW_MAX_W * (VW_MAX_H + 1)];     /* a display being put together */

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
    rata_draw_rule(s, (RECT){ x0, y, x1, y + 1 }, c, a);
}
static void vline(RataSurface* s, int x, int y0, int y1, COLORREF c, float a) {
    rata_draw_rule(s, (RECT){ x, y0, x + 1, y1 }, c, a);
}

static void circle_outline(RataSurface* s, float cx, float cy, float r, COLORREF c, float a) {
    const int n = 96;
    rata_path_start();
    for (int i = 0; i <= n; ++i) {
        float t = (float)(2.0 * AN_PI * (i % n) / n);
        rata_path_to(cx + r * cosf(t), cy + r * sinf(t));
    }
    rata_path_stroke(s, 1.0f, c, a);
}

static inline uint32_t dot(COLORREF c, float a) {
    int v = (int)(a * 255.0f + 0.5f);
    return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << 24 | (rata_col_to_bgra(c) & 0xFFFFFFu);
}

/* Memory of the node being drawn: zeros the first time and when the size asked for is another one */
static void* an_mem(int i, size_t n) {
    if (!g_an.mem[i] || g_an.mem_n[i] != n) {
        free(g_an.mem[i]);
        g_an.mem[i]   = calloc(1, n);
        g_an.mem_n[i] = g_an.mem[i] ? n : 0;
    }
    return g_an.mem[i];
}

static void an_free(int idx) {
    AnState* a = g_state[idx];
    g_state[idx] = NULL;
    rata_diagnosis_close(idx);
    rata_match_view_close(idx);
    if (!a) return;
    for (int i = 0; i < 2; ++i) free(a->mem[i]);
    free(a);
}

/* The analyzer of this node; it starts over when the node is another analyzer than it was */
static bool an_use(const RataNode* nd, int idx) {
    AnState* a = g_state[idx];
    if (a && (a->kind != (int)nd->kind || a->type != nd->proc_type)) { an_free(idx); a = NULL; }
    if (!a) {
        a = (AnState*)calloc(1, sizeof(AnState));
        if (!a) return false;
        a->kind = (int)nd->kind;
        a->type = nd->proc_type;
        a->last_ms = GetTickCount64();
        a->pk[0] = a->pk[1] = a->pk_hold[0] = a->pk_hold[1] = -200.0f;
        a->ld_seen = -1;
        a->start_wpos = a->last_wpos = g_clock;
        a->clock = g_clock - 1u;
        g_state[idx] = a;
    }
    g_an_cur = a;
    return true;
}

static void an_begin(void) {
    ULONGLONG now = GetTickCount64();
    g_an.fresh = g_an.clock != g_clock || (!g_hold && g_an.drawn != g_frame);
    g_an.drawn = g_frame;
    g_an.clock = g_clock;
    g_an.dt = g_an.fresh ? clampf((float)(now - g_an.last_ms) * 0.001f, 0.0f, 0.25f) : 0.0f;
    g_an.last_ms = now;
}

uint32_t rata_analyzer_now(int idx) { return g_clock - (idx >= 0 && idx < RATA_MAX_NODES && g_state[idx] ? g_state[idx]->delay : 0u); }

uint32_t rata_analyzer_next(struct RataAudioEngine* audio, int idx, uint32_t* pos, uint32_t most, float* dst, float* ref, bool* has_ref, uint32_t* lost) {
    uint32_t end = rata_analyzer_now(idx);
    int32_t  n = (int32_t)(end - *pos);
    if (lost) *lost = 0;
    if (n <= 0) return 0;                       /* also when it has just begun to wait for a longer branch */
    if ((uint32_t)n > TAP_READ) {
        if (lost) *lost = (uint32_t)n - TAP_READ;
        *pos = end - TAP_READ;
        n = (int32_t)TAP_READ;
    }
    uint32_t k = (uint32_t)n < most ? (uint32_t)n : most;
    rata_audio_tap_copy(audio, idx, false, dst, *pos, k);
    if (ref) {
        bool has = rata_audio_tap_copy(audio, idx, true, ref, *pos, k);
        if (has_ref) *has_ref = has;
    }
    *pos += k;
    return k;
}

/* The newest n frames into g_tap; frames from before this analyzer was there read as silence. */
static uint32_t tap_fetch(struct RataAudioEngine* audio, int idx, uint32_t n) {
    if (n > TAP_READ) n = TAP_READ;
    uint32_t end = rata_analyzer_now(idx);
    rata_audio_tap_copy(audio, idx, false, g_tap, end - n, n);
    int32_t avail = (int32_t)(end - g_an.start_wpos);
    if (avail < 0) avail = 0;
    if ((uint32_t)avail < n) memset(g_tap, 0, (size_t)(n - (uint32_t)avail) * 2u * sizeof(float));
    else if ((uint32_t)avail > TAP_READ) g_an.start_wpos = end - TAP_READ;      /* before it wraps around */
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
static int parallel_for_n(int total, int most, void (*fn)(int, int, int, void*), void* ctx) {
    if (total <= 0) return 0;
    tp_init();
    int n = g_tp_n < most ? g_tp_n : most;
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
static int parallel_for(int total, void (*fn)(int, int, int, void*), void* ctx) { return parallel_for_n(total, TP_MAX, fn, ctx); }

/* ---- FFT --------------------------------------------------------------------------------- */

/* Window: cosine sums (Hann; 4-term Blackman-Harris, -92 dB side lobes; flat top, 0.01 dB), or none */
static void fft_prepare_win(int n, int type) {
    if (!g_tw_ready) {
        for (int k = 0; k < FFT_MAX / 2; ++k) {
            g_tw_c[k] = (float)cos(2.0 * AN_PI * k / FFT_MAX);
            g_tw_s[k] = (float)-sin(2.0 * AN_PI * k / FFT_MAX);
        }
        g_tw_ready = true;
    }
    if (g_win_n != n || g_win_type != type) {
        static const double kW[4][5] = { { 0.5, 0.5, 0.0, 0.0, 0.0 }, { 0.35875, 0.48829, 0.14128, 0.01168, 0.0 },
                                         { 0.21557895, 0.41663158, 0.277263158, 0.083578947, 0.006947368 }, { 1.0, 0.0, 0.0, 0.0, 0.0 } };
        const double* k = kW[type];
        double sum = 0.0;
        for (int i = 0; i < n; ++i) {
            double a = 2.0 * AN_PI * i / n, w = k[0];
            if (k[1] != 0.0) w += -k[1] * cos(a) + k[2] * cos(2.0 * a) - k[3] * cos(3.0 * a) + k[4] * cos(4.0 * a);
            g_win[i] = (float)w;
            sum += w;
        }
        g_win_n = n; g_win_type = type; g_win_sum = (float)sum;
    }
}
static void fft_prepare(int n) { fft_prepare_win(n, RATA_ASPC_WIN_HANN); }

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

/* Spectrogram: the same frequency axis as the curve, newest row on top, the last len seconds down. */
static void sg_draw(RataSurface* s, const RataTheme* th, HFONT f_sm, RECT r, int w, float dlo, float dhi, int px, float len) {
    frame_box(s, th, r);
    int H = r.bottom - r.top - 2;
    if (H < 4) return;
    float span = dhi - dlo;
    uint32_t lut[64];
    for (int i = 0; i < 64; ++i) lut[i] = dot(sg_color((float)i / 63.0f), 1.0f);
    if (H > VW_MAX_H) H = VW_MAX_H;
    memset(g_dots, 0, sizeof(g_dots[0]) * (size_t)(w * H));
    for (int yy = 0; yy < H; ++yy) {
        int age = (int)((float)yy * (float)SG_ROWS / (float)H);
        if (age >= g_an.sg_n) break;
        const uint8_t* row = g_an.sg[(g_an.sg_head - age + SG_ROWS) % SG_ROWS];
        for (int x = 0; x < w; ++x) {
            float u = ((float)row[x] - 200.0f - dlo) / span;
            if (u <= 0.02f) continue;
            g_dots[yy * w + x] = lut[(int)(clampf(u, 0.0f, 1.0f) * 63.0f)];
        }
    }
    rata_draw_dots(s, (RECT){ r.left + 1, r.top + 1, r.left + 1 + w, r.top + 1 + H }, g_dots);
    static const int kStep[10] = { 1, 2, 5, 10, 20, 30, 60, 120, 300, 600 };
    int st = 0;
    while (st < 9 && len / (float)kStep[st] > 5.5f) ++st;
    for (int sc = 0; sc <= (int)(len + 0.01f); sc += kStep[st]) {
        int gy = r.top + 1 + (int)((float)sc * (float)H / len);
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
                           const RataNode* nd, int idx, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    static const int kSizes[4] = { 2048, 4096, 8192, 16384 };
    static const float kOct[5] = { 0.0f, 1.0f / 24.0f, 1.0f / 12.0f, 1.0f / 6.0f, 1.0f / 3.0f };
    int n = kSizes[(int)clampf(v[RATA_ASPC_SIZE], 0.0f, 3.0f)];
    int chm = (int)v[RATA_ASPC_CHANNELS];
    int nch = chm == RATA_ASPC_CH_SUM ? 1 : 2;
    float flo = v[RATA_ASPC_F_LO], fhi = v[RATA_ASPC_F_HI];
    float dlo = v[RATA_ASPC_FLOOR], dhi = v[RATA_ASPC_CEIL];
    /* nothing exists above Nyquist: the axis ends there whatever the range asks */
    uint32_t sr = g_sr;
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
    float sg_len = fmaxf(1.0f, v[RATA_ASPC_SG_LEN]);
    if (g_an.sg_len != sg_len) { g_an.sg_len = sg_len; g_an.sg_n = 0; }
    if (g_an.spec_w != w) {
        g_an.spec_w = w;
        g_an.sg_n = 0;
        g_an.avg_w = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int x = 0; x < SPEC_COLS; ++x) g_an.spec[c][x] = g_an.peak[c][x] = g_an.sg_max[x] = -200.0f;
    }

    bool frozen = v[RATA_ASPC_FREEZE] >= 0.5f;
    bool peaks = v[RATA_ASPC_PEAK] >= 0.5f;
    if (!frozen && g_an.fresh) {
        tap_fetch(audio, idx, (uint32_t)n);
        fft_prepare_win(n, (int)clampf(v[RATA_ASPC_WINDOW], 0.0f, 3.0f));
        float df = (float)sr / (float)n;
        float norm = 4.0f / (g_win_sum * g_win_sum);         /* full-scale sine = 0 dB */
        /* average of the power, as if it had always run: the first frames weigh what they should */
        float avg_t = v[RATA_ASPC_AVG] * 0.001f, aa = avg_t > 0.0f ? 1.0f - expf(-fmaxf(g_an.dt, 0.001f) / avg_t) : 1.0f;
        if (avg_t <= 0.0f) g_an.avg_w = 0.0f;
        float avg_w = g_an.avg_w + aa * (1.0f - g_an.avg_w);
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
                float* av = &g_an.avg[c][x];
                *av = g_an.avg_w > 0.0f ? *av + aa * (p - *av) : aa * p;
                p = *av / avg_w;
                float d = 10.0f * log10f(p > 1e-20f ? p : 1e-20f) + slope * log2f(f / 1000.0f);
                if (c == 0 || d > g_an.sg_cur[x]) g_an.sg_cur[x] = d;
                float* sp = &g_an.spec[c][x];
                *sp = d > *sp ? d : fmaxf(d, *sp - fall);
                float* pk = &g_an.peak[c][x];
                *pk = *sp > *pk || !peaks ? *sp : fmaxf(*sp, *pk - v[RATA_ASPC_PEAK_FALL] * g_an.dt);
            }
        }
        g_an.avg_w = avg_w;
        g_an.run_t += g_an.dt;
        /* spectrogram rows at a fixed rate, whatever the paint rate */
        float row_t = sg_len / (float)SG_ROWS;
        for (int x = 0; x < w; ++x) if (g_an.sg_cur[x] > g_an.sg_max[x]) g_an.sg_max[x] = g_an.sg_cur[x];
        g_an.sg_t += g_an.dt;
        if (g_an.sg_t > 0.5f + row_t) g_an.sg_t = 0.5f + row_t;
        bool rows = g_an.sg_t >= row_t;
        while (g_an.sg_t >= row_t) {
            g_an.sg_t -= row_t;
            g_an.sg_head = (g_an.sg_head + 1) % SG_ROWS;
            uint8_t* row = g_an.sg[g_an.sg_head];
            for (int x = 0; x < w; ++x) row[x] = (uint8_t)clampf(g_an.sg_max[x] + 200.0f, 0.0f, 255.0f);
            if (g_an.sg_n < SG_ROWS) g_an.sg_n++;
        }
        if (rows) for (int x = 0; x < SPEC_COLS; ++x) g_an.sg_max[x] = -200.0f;
    }
    /* reference: the curves as they were when it was switched on (a second after opening at the earliest) */
    bool ref = v[RATA_ASPC_REF] >= 0.5f;
    if (!ref) g_an.ref_w = 0;
    else if (!g_an.ref_w && g_an.run_t > 1.0f) {
        g_an.ref_w = w; g_an.ref_lo = flo; g_an.ref_hi = fhi; g_an.ref_ch = chm;
        float k = log2f(fhi / flo) / (float)(w - 1), k0 = log2f(flo / 1000.0f);
        for (int c = 0; c < nch; ++c)
            for (int x = 0; x < w; ++x) g_an.ref[c][x] = g_an.spec[c][x] - v[RATA_ASPC_SLOPE] * (k0 + k * (float)x);
    }

    /* grid */
    float lr = log2f(fhi / flo);
    float dstep = (dhi - dlo) > 60.0f ? 12.0f : 6.0f;
    if (show_curve) frame_box(s, th, pr);
    else sg_draw(s, th, f_sm, pr, w, dlo, dhi, px, sg_len);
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
    float ref_y[2] = { 0.0f, 0.0f };   /* of the reference at the pointer, dB */
    bool ref_on = ref && g_an.ref_w > 1 && g_an.ref_ch == chm;
    for (int c = show_curve ? nch - 1 : -1; c >= 0; --c) {
        COLORREF col = c ? kColB : th->accent_hi;
        static float xy[2 * SPEC_COLS];
        if (ref_on) {
            float rk = (float)(g_an.ref_w - 1) / log2f(g_an.ref_hi / g_an.ref_lo);
            int k = 0;
            for (int x = 0; x < w; ++x) {
                float f = log2f(flo) + lr * (float)x / (float)(w - 1), rx = (f - log2f(g_an.ref_lo)) * rk;
                if (rx < -0.01f || rx > (float)(g_an.ref_w - 1) + 0.01f) continue;
                rx = clampf(rx, 0.0f, (float)(g_an.ref_w - 1) - 0.001f);
                int i = (int)rx;
                float t = rx - (float)i, d = g_an.ref[c][i] * (1.0f - t) + g_an.ref[c][i + 1] * t + v[RATA_ASPC_SLOPE] * (f - log2f(1000.0f));
                if (pr.left + 1 + x == mpt.x) ref_y[c] = d;
                xy[k * 2] = (float)(pr.left + 1 + x);
                xy[k * 2 + 1] = (float)(pr.bottom - 1) - (clampf(d, dlo, dhi) - dlo) * ys;
                k++;
            }
            if (k > 1) rata_draw_polyline(s, xy, k, 1.2f, th->text, c ? 0.4f : 0.65f);
        }
        rata_path_start();
        for (int x = 0; x < w; ++x) {
            float d = clampf(g_an.spec[c][x], dlo, dhi);
            float yy = (float)(pr.bottom - 1) - (d - dlo) * ys;
            if (nch == 1 || c == 0) rata_fill_rect(s, (RECT){ pr.left + 1 + x, (int)yy, pr.left + 2 + x, pr.bottom - 1 }, col, 0.10f);
            rata_path_to((float)(pr.left + 1 + x), yy);
        }
        rata_path_stroke(s, 1.4f, col, 0.95f);
        for (int x = 0, k = 0; peaks && x <= w; ++x) {     /* only where the peak is above the floor */
            bool on = x < w && g_an.peak[c][x] > dlo;
            if (on) {
                xy[k * 2] = (float)(pr.left + 1 + x);
                xy[k * 2 + 1] = (float)(pr.bottom - 1) - (clampf(g_an.peak[c][x], dlo, dhi) - dlo) * ys;
                k++;
            } else {
                if (k > 1) rata_draw_polyline(s, xy, k, 1.0f, col, 0.35f);
                k = 0;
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
    if (info[0] && ref_on && show_curve && ref_y[0] != 0.0f) {
        size_t L = wcslen(info);
        swprintf(info + L, 96 - L, L"  \u00B7  ref %+.1f", (double)(g_an.spec[0][mpt.x - pr.left - 1] - ref_y[0]));
    }
    int yt = pr.bottom + 18;
    if (view == RATA_ASPC_VIEW_BOTH) {
        RECT gr = { pr.left, yt, pr.right, yt + 110 };
        sg_draw(s, th, f_sm, gr, w, dlo, dhi, px, sg_len);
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

static void wf_lane(RataSurface* s, RECT lr, const float* d, uint32_t n, int sel, float gain, COLORREF col, float alpha) {
    int w = lr.right - lr.left;
    float cy = 0.5f * (float)(lr.top + lr.bottom), hh = 0.5f * (float)(lr.bottom - lr.top - 4);
    if (w <= 1 || n < 2) return;
#define WF_S(i) ( sel == 0 ? d[(i) * 2] : sel == 1 ? d[(i) * 2 + 1] : \
                  sel == 2 ? 0.5f * (d[(i) * 2] + d[(i) * 2 + 1]) : 0.5f * (d[(i) * 2] - d[(i) * 2 + 1]) )
    float fpc = (float)n / (float)w;
    if (fpc >= 1.5f) {
        int st = (int)ceilf(0.999f / rata_view_scale());      /* a column of the screen at least: no peak falls between two */
        if (st < 1) st = 1;
        for (int x = 0; x < w; x += st) {
            uint32_t a = (uint32_t)((float)x * fpc), b = (uint32_t)((float)(x + st) * fpc);
            if (b > n) b = n;
            if (b <= a) b = a + 1;
            float mn = 1e9f, mx = -1e9f;
            for (uint32_t i = a; i < b; ++i) { float q = WF_S(i) * gain; if (q < mn) mn = q; if (q > mx) mx = q; }
            mn = clampf(mn, -1.0f, 1.0f); mx = clampf(mx, -1.0f, 1.0f);
            int y0 = (int)(cy - mx * hh), y1 = (int)(cy - mn * hh) + 1;
            rata_fill_rect(s, (RECT){ lr.left + x, y0, lr.left + (x + st < w ? x + st : w), y1 }, col, alpha);
        }
    } else {
        rata_path_start();
        for (uint32_t i = 0; i < n; ++i) {
            float xx = (float)lr.left + (float)i * (float)(w - 1) / (float)(n - 1);
            float yy = cy - clampf(WF_S(i) * gain, -1.0f, 1.0f) * hh;
            rata_path_to(xx, yy);
        }
        rata_path_stroke(s, 1.4f, col, alpha);
    }
#undef WF_S
}

static int waveform_render(RataSurface* s, const RataTheme* th, HFONT f_sm, struct RataAudioEngine* audio,
                           const RataNode* nd, int idx, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_AWF_CHANNELS];
    bool frozen = v[RATA_AWF_FREEZE] >= 0.5f;
    float gain = powf(10.0f, v[RATA_AWF_GAIN] / 20.0f);
    RECT pr = { px + 44, y, px + pw - 14, y + 180 };

    if ((!frozen && g_an.fresh) || !g_an.wf_have) {
        uint32_t sr = g_sr;
        uint32_t n = (uint32_t)(v[RATA_AWF_TIME] * 0.001f * (float)sr);
        if (n < 16) n = 16;
        if (n > TAP_READ - 4096u) n = TAP_READ - 4096u;   /* 1 s up to 192 kHz, with room for the trigger */
        bool trig = v[RATA_AWF_TRIGGER] >= 0.5f;
        uint32_t extra = trig ? (n < 4096 ? 4096 : n) : 0;
        if (n + extra > TAP_READ) extra = TAP_READ - n;
        tap_fetch(audio, idx, n + extra);
        uint32_t off = extra;
        if (trig) {
            /* the latest rising zero crossing that still leaves a full window after it */
            for (uint32_t i = extra; i >= 1; --i) {
                float a = g_tap[(i - 1) * 2] + g_tap[(i - 1) * 2 + 1], b = g_tap[i * 2] + g_tap[i * 2 + 1];
                if (a < 0.0f && b >= 0.0f) { off = i; break; }
            }
        }
        float* keep = (float*)an_mem(0, (size_t)n * 2u * sizeof(float));
        if (keep) memcpy(keep, g_tap + (size_t)off * 2u, (size_t)n * 2u * sizeof(float));
        g_an.wf_n = keep ? n : 0; g_an.wf_sr = sr; g_an.wf_have = true;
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
    uint32_t n = g_an.wf_n;
    const float* d = (const float*)g_an.mem[0];
    const wchar_t* tags[2] = { L"", L"" };
    switch (mode) {
    case RATA_AWF_CH_SPLIT:
        wf_lane(s, in0, d, n, 0, gain, th->accent_hi, 0.95f);
        wf_lane(s, in1, d, n, 1, gain, kColB, 0.95f);
        tags[0] = L"L"; tags[1] = L"R";
        break;
    case RATA_AWF_CH_MIDSIDE:
        wf_lane(s, in0, d, n, 2, gain, th->accent_hi, 0.95f);
        wf_lane(s, in1, d, n, 3, gain, kColB, 0.95f);
        tags[0] = L"M"; tags[1] = L"S";
        break;
    case RATA_AWF_CH_MONO:
        wf_lane(s, in0, d, n, 2, gain, th->accent_hi, 0.95f);
        tags[0] = L"L + R";
        break;
    default:
        wf_lane(s, in0, d, n, 1, gain, kColB, 0.7f);
        wf_lane(s, in0, d, n, 0, gain, th->accent_hi, 0.75f);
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

/* Second order Butterworth, low or high pass */
static void band_coef(double fs, double f0, bool high, float* k) {
    double K = tan(AN_PI * clampf((float)(f0 / fs), 0.0001f, 0.49f)), a0 = 1.0 + 1.4142135623730951 * K + K * K, b = (high ? 1.0 : K * K) / a0;
    k[0] = (float)b; k[1] = (float)(high ? -2.0 * b : 2.0 * b); k[2] = (float)b;
    k[3] = (float)(2.0 * (K * K - 1.0) / a0); k[4] = (float)((1.0 - 1.4142135623730951 * K + K * K) / a0);
}
static inline float band_run(const float* k, float* z, float x) {
    float y = k[0] * x + z[0];
    z[0] = k[1] * x - k[3] * y + z[1];
    z[1] = k[2] * x - k[4] * y;
    return y;
}
#define BAND_F1 250.0
#define BAND_F2 4000.0

/* Products of L and R per band (below 250 Hz, up to 4 kHz, above), over nn new frames */
static void band_products(const float* lr, uint32_t nn, uint32_t sr, float keep) {
    float k[4][5];
    band_coef(sr, BAND_F1, false, k[0]);
    band_coef(sr, BAND_F1, true, k[1]);
    band_coef(sr, BAND_F2, false, k[2]);
    band_coef(sr, BAND_F2, true, k[3]);
    double p[3][3];
    memset(p, 0, sizeof(p));
    for (uint32_t i = 0; i < nn; ++i) {
        float b[3][2];
        for (int c = 0; c < 2; ++c) {
            float x = lr[i * 2 + (uint32_t)c] + 1e-20f;        /* keeps denormals out of silence */
            b[0][c] = band_run(k[0], g_an.bz[c][0], x);
            b[1][c] = band_run(k[2], g_an.bz[c][2], band_run(k[1], g_an.bz[c][1], x));
            b[2][c] = band_run(k[3], g_an.bz[c][3], x);
        }
        for (int q = 0; q < 3; ++q) { p[q][0] += (double)b[q][0] * b[q][1]; p[q][1] += (double)b[q][0] * b[q][0]; p[q][2] += (double)b[q][1] * b[q][1]; }
    }
    for (int q = 0; q < 3; ++q) {
        g_an.b_lr[q] = g_an.b_lr[q] * keep + (float)p[q][0];
        g_an.b_ll[q] = g_an.b_ll[q] * keep + (float)p[q][1];
        g_an.b_rr[q] = g_an.b_rr[q] * keep + (float)p[q][2];
    }
}

/* Direction of a stereo sample, as a bin: middle = mono, a quarter in = only L or only R, the ends
   = opposite phase */
static int polar_bin(float l, float r) {
    if (l + r < 0.0f) { l = -l; r = -r; }
    float a = atan2f(r - l, l + r) / (float)AN_PI + 0.5f;      /* 0..1 over 180 degrees */
    return (int)clampf(a * (float)(POL_N - 1) + 0.5f, 0.0f, (float)(POL_N - 1));
}

static int stereo_render(RataSurface* s, const RataTheme* th, HFONT f_sm, struct RataAudioEngine* audio,
                         const RataNode* nd, int idx, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int side = pw - 40;
    if (side > 240) side = 240;
    if (side > SQ_MAX) side = SQ_MAX;
    if (side < 60) return y;
    if (g_an.gon_side != side) { g_an.gon_side = side; memset(g_an.gon, 0, sizeof(g_an.gon)); }
    bool polar = (int)v[RATA_AST_VIEW] == RATA_AST_VIEW_POLAR;
    RECT pr = { px + (pw - side) / 2, y, px + (pw - side) / 2 + side, y + (polar ? side * 11 / 20 : side) };

    /* in order from where the last frame left off; after a long pause only the newest 16384 */
    uint32_t sr = g_sr, end = rata_analyzer_now(idx);
    if ((int32_t)(end - g_an.last_wpos) > 16384) g_an.last_wpos = end - 16384u;
    uint32_t nn = rata_analyzer_next(audio, idx, &g_an.last_wpos, 16384u, g_tap, NULL, NULL, NULL);

    float decay = expf(-g_an.dt / fmaxf(0.01f, v[RATA_AST_DECAY] * 0.001f));
    for (int i = 0; i < side * side; ++i) g_an.gon[i] *= decay;
    float pk = 0.0f;
    for (uint32_t i = 0; i < nn; ++i) { float a = fabsf(g_tap[i * 2]), b = fabsf(g_tap[i * 2 + 1]); if (a > pk) pk = a; if (b > pk) pk = b; }
    g_an.gon_env = fmaxf(pk, g_an.gon_env * expf(-g_an.dt / 1.5f));
    float env = v[RATA_AST_AUTO] >= 0.5f ? fmaxf(g_an.gon_env, 0.003f) : 1.0f;
    float scale = 0.46f * (float)side / (1.41421356f * env) * powf(10.0f, v[RATA_AST_GAIN] / 20.0f);
    float cx = 0.5f * (float)side, cy = 0.5f * (float)side;
    double lr = 0.0, ll = 0.0, rr = 0.0;
    float* pol = g_an.pol;
    for (int i = 0; i < POL_N; ++i) pol[i] *= decay;
    for (uint32_t i = 0; i < nn; ++i) {
        float l = g_tap[i * 2], r = g_tap[i * 2 + 1];
        lr += (double)l * r; ll += (double)l * l; rr += (double)r * r;
        if (polar) {
            float m = sqrtf(l * l + r * r);
            if (m > 1e-5f) { float* q = &pol[polar_bin(l, r)]; if (m > *q) *q = m; }
            continue;
        }
        int x = (int)(cx + (r - l) * 0.70710678f * scale), yy = (int)(cy - (l + r) * 0.70710678f * scale);
        if (x < 0 || yy < 0 || x >= side || yy >= side) continue;
        float* p = &g_an.gon[yy * side + x];
        *p = fminf(1.0f, *p + 0.18f);
    }
    float a = expf(-g_an.dt / fmaxf(0.01f, v[RATA_AST_TIME] * 0.001f));
    bool bands = v[RATA_AST_BANDS] >= 0.5f;
    if (bands) band_products(g_tap, nn, sr, a);
    g_an.s_lr = g_an.s_lr * a + (float)lr; g_an.s_ll = g_an.s_ll * a + (float)ll; g_an.s_rr = g_an.s_rr * a + (float)rr;

    frame_box(s, th, pr);
    float r0 = 0.46f * (float)side;
    float ccx = (float)pr.left + cx, ccy = (float)pr.top + cy;
    if (polar) {
        ccy = (float)pr.bottom - 12.0f;
        for (int q = 1; q <= 4; ++q) {
            rata_path_start();
            for (int i = 0; i <= 48; ++i) { float t = (float)(AN_PI * i / 48.0); rata_path_to(ccx - r0 * 0.25f * (float)q * cosf(t), ccy - r0 * 0.25f * (float)q * sinf(t)); }
            rata_path_stroke(s, 1.0f, th->border, q == 4 ? 0.8f : 0.4f);
        }
        for (int q = 0; q <= 4; ++q) {
            float t = (float)(AN_PI * q / 4.0);
            rata_draw_line_aa(s, ccx, ccy, ccx - r0 * cosf(t), ccy - r0 * sinf(t), 1.0f, th->border, 0.6f);
        }
        float sc = r0 / (1.41421356f * env) * powf(10.0f, v[RATA_AST_GAIN] / 20.0f);
        for (int i = 0; i < POL_N; ++i) {
            float rr_ = fminf(pol[i] * sc, r0), t = (float)(AN_PI * i / (POL_N - 1));
            if (rr_ > 1.0f) rata_draw_line_aa(s, ccx, ccy, ccx - rr_ * cosf(t), ccy - rr_ * sinf(t), 2.0f, th->accent_hi, 0.35f);
        }
        rata_path_start();
        for (int i = 0; i < POL_N; ++i) {
            float rr_ = fminf(pol[i] * sc, r0), t = (float)(AN_PI * i / (POL_N - 1));
            rata_path_to(ccx - rr_ * cosf(t), ccy - rr_ * sinf(t));
        }
        rata_path_stroke(s, 1.4f, th->accent_hi, 0.95f);
    } else {
    circle_outline(s, ccx, ccy, r0, th->border, 0.6f);
    rata_draw_line_aa(s, ccx - r0 * 0.7071f, ccy - r0 * 0.7071f, ccx + r0 * 0.7071f, ccy + r0 * 0.7071f, 1.0f, th->border, 0.6f);
    rata_draw_line_aa(s, ccx + r0 * 0.7071f, ccy - r0 * 0.7071f, ccx - r0 * 0.7071f, ccy + r0 * 0.7071f, 1.0f, th->border, 0.6f);
    vline(s, (int)ccx, pr.top + 4, pr.bottom - 4, th->border, 0.6f);
    hline(s, pr.left + 4, pr.right - 4, (int)ccy, th->border, 0.6f);
    for (int i = 0; i < side * side; ++i) g_dots[i] = g_an.gon[i] > 0.004f ? dot(th->accent_hi, sqrtf(g_an.gon[i])) : 0u;
    rata_draw_dots(s, pr, g_dots);
    }
    flush_text(s, (RECT){ (int)ccx - 10, pr.top + 2, (int)ccx + 10, pr.top + 16 }, L"M", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    flush_text(s, (RECT){ (int)(ccx - r0 * 0.7071f) - 16, (int)(ccy - r0 * 0.7071f) - 16, (int)(ccx - r0 * 0.7071f), (int)(ccy - r0 * 0.7071f) }, L"L", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    flush_text(s, (RECT){ (int)(ccx + r0 * 0.7071f), (int)(ccy - r0 * 0.7071f) - 16, (int)(ccx + r0 * 0.7071f) + 16, (int)(ccy - r0 * 0.7071f) }, L"R", th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
    if (!polar) flush_text(s, (RECT){ pr.left + 4, (int)ccy - 16, pr.left + 30, (int)ccy }, L"+S", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
    if (!polar) flush_text(s, (RECT){ pr.right - 30, (int)ccy - 16, pr.right - 4, (int)ccy }, L"−S", th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);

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
    for (int q = 0; bands && q < 3; ++q) {
        static const wchar_t* kB[3] = { L"< 250 Hz", L"to 4 kHz", L"> 4 kHz" };
        double dq = sqrt((double)g_an.b_ll[q] * (double)g_an.b_rr[q]);
        bool on = g_an.b_ll[q] + g_an.b_rr[q] > 1e-7f && dq > 1e-12;
        float cq = on ? (float)(g_an.b_lr[q] / dq) : 0.0f;
        RECT r = { px + 96, yb, px + pw - 60, yb + 12 };
        meter_bar(s, th, f_sm, r, cq, kB[q], L"", L"", cq < 0.0f ? th->danger : kColOk);
        if (on) swprintf(t, 24, L"%+.2f", (double)cq); else wcscpy(t, L"\u2014");
        flush_text(s, (RECT){ r.right + 6, r.top - 3, px + pw - 12, r.bottom + 3 }, t, th->text, f_sm, DT_RIGHT | DT_VCENTER);
        yb += q == 2 ? 26 : 20;
    }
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
    if (g_hold && g_an.mem[0]) m = (const RataLoudMeter*)g_an.mem[0];      /* it goes on measuring; shown is how it was */
    float target = v[RATA_ALD_TARGET], warn = v[RATA_ALD_PEAK_WARN], hold_s = v[RATA_ALD_HOLD];
    const int sd = (int)lroundf(v[RATA_ALD_STANDARD]);
    const RataLoudStd* std = sd > 0 && sd < RATA_LOUD_STD_COUNT ? &rata_loud_std[sd] : NULL;
    if (std) { target = std->lufs; warn = std->tp; }
    LONG seq  = InterlockedCompareExchange((volatile LONG*)&m->seq, 0, 0);
    LONG seq0 = InterlockedCompareExchange((volatile LONG*)&m->seq0, 0, 0);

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
    for (int c = 0; c < 2 && g_an.fresh; ++c) {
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

    /* history and peak meters */
    int show = (int)clampf(v[RATA_ALD_SPAN] * 10.0f + 0.5f, 20.0f, (float)RATA_LOUD_HIST - 8.0f);   /* 100 ms blocks */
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
        static float xy[2 * RATA_LOUD_HIST];
        int np = 0;
        for (int i = 0; i <= show; ++i) {
            LONG b = seq - show + i;
            uint32_t k = (uint32_t)(b < 0 ? 0 : b) % RATA_LOUD_HIST;
            float d = pass ? m->sht[k] : m->mom[k];
            if (i == show || b < seq0 || b < 0 || d <= lo) {   /* a gap, or the end */
                if (np > 1) rata_draw_polyline(s, xy, np, pass ? 1.8f : 1.0f, pass ? th->accent_hi : th->text_soft, pass ? 1.0f : 0.5f);
                np = 0;
                continue;
            }
            xy[np * 2] = (float)(hr.left + 1) + (float)i * (float)(hw - 1) / (float)(show - 1);
            xy[np * 2 + 1] = (float)(hr.bottom - 1) - (fminf(d, hi) - lo) * sc;
            np++;
        }
    }
    wchar_t ls[24];
    swprintf(ls, 24, L"Last %d s", (show + 5) / 10);
    flush_text(s, (RECT){ hr.left + 6, hr.top + 3, hr.right - 6, hr.top + 17 }, ls, th->text_muted, f_sm, DT_LEFT | DT_VCENTER);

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
    /* highest values since the start, peak to short-term ratio (3 s), RMS over 600 ms */
    wchar_t mm[16], mt[16], ps[16], rm[2][16];
    if (m->max_mom <= -69.95f) wcscpy(mm, L"\u2014"); else swprintf(mm, 16, L"%.1f", (double)m->max_mom);
    if (m->max_sht <= -69.95f) wcscpy(mt, L"\u2014"); else swprintf(mt, 16, L"%.1f", (double)m->max_sht);
    float p3 = 0.0f;
    for (LONG q = seq - 30; q < seq; ++q) if (q >= seq0 && q >= 0) p3 = fmaxf(p3, fmaxf(m->tp[0][(uint32_t)q % RATA_LOUD_HIST], m->tp[1][(uint32_t)q % RATA_LOUD_HIST]));
    if (seq - seq0 < 30 || sht <= -69.95f || p3 <= 1e-6f) wcscpy(ps, L"\u2014"); else swprintf(ps, 16, L"%.1f", (double)(db_of(p3) - sht));
    swprintf(t, 160, L"Max M %ls  \u00B7  Max S %ls LUFS  \u00B7  PSR %ls LU", mm, mt, ps);
    flush_text(s, (RECT){ px + 12, y + 36, px + pw - 14, y + 54 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    static const float kK[4] = { 0.0f, 12.0f, 14.0f, 20.0f };
    static const wchar_t* kKn[4] = { L"dBFS", L"K-12", L"K-14", L"K-20" };
    int ks = (int)clampf(v[RATA_ALD_RMS], 0.0f, 3.0f);
    for (int c = 0; c < 2; ++c) {
        double e = 0.0;
        int nb = 0;
        for (LONG q = seq - 6; q < seq; ++q) if (q >= seq0 && q >= 0) { e += m->msq[c][(uint32_t)q % RATA_LOUD_HIST]; nb++; }
        e = nb ? 2.0 * e / nb : 0.0;       /* AES17: a full-scale sine reads 0 */
        if (e < 1e-12) wcscpy(rm[c], L"\u2014"); else swprintf(rm[c], 16, ks ? L"%+.1f" : L"%.1f", 10.0 * log10(e) + (double)kK[ks]);
    }
    swprintf(t, 160, L"RMS (AES17)  L %ls  \u00B7  R %ls  %ls", rm[0], rm[1], kKn[ks]);
    flush_text(s, (RECT){ px + 12, y + 54, px + pw - 14, y + 72 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 36;
    if (std) {      /* whether the programme so far is as the standard asks */
        wchar_t vi[48], vp[48];
        bool    in_ok = integ > -69.95f && fabsf(integ - std->lufs) <= std->tol + 0.05f;
        bool    tp_ok = max_tp <= 1e-6f || db_of(max_tp) <= std->tp + 0.05f;
        if (integ <= -69.95f) wcscpy(vi, L"Integrated \u2014");
        else swprintf(vi, 48, L"Integrated %.1f %ls (%.0f \u00B1%.1f)", (double)integ, in_ok ? L"passes" : L"fails", (double)std->lufs, (double)std->tol);
        swprintf(vp, 48, L"true peak %ls (%.0f dBTP)", tp_ok ? L"passes" : L"fails", (double)std->tp);
        swprintf(t, 160, L"%ls  \u00B7  %ls  \u00B7  %ls", std->name, vi, vp);
        flush_text(s, (RECT){ px + 12, y + 36, px + pw - 14, y + 54 }, t, in_ok && tp_ok ? kColOk : (integ <= -69.95f ? th->text_soft : th->danger),
                   f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 18;
    }
    flush_text(s, (RECT){ px + 12, y + 36, px + pw - 14, y + 54 }, L"Measured all the time  \u00B7  click Integrated to reset",
               th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 62;
}
/* ---- video ----------------------------------------------------------------------------------- */

static inline void px_rgb(uint32_t p, int* r, int* g, int* b) { *r = (int)((p >> 16) & 255u); *g = (int)((p >> 8) & 255u); *b = (int)(p & 255u); }
static inline int luma709(int r, int g, int b) { return (2126 * r + 7152 * g + 722 * b + 5000) / 10000; }

static void no_picture(RataSurface* s, const RataTheme* th, HFONT f_sm, int px, int pw, int y, int h) {
    RECT pr = { px + 12, y, px + pw - 14, y + h };
    frame_box(s, th, pr);
    flush_text(s, pr, g_hold ? L"Not on screen when the analyzers were frozen" : L"No picture reaches this node", th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---- color measures --------------------------------------------------------------------------
   The picture is sRGB / Rec. 709 primaries with a D65 white. Everything photometric is computed in
   linear light, from the code values through g_lin. */

static float g_lin[256];

static void lin_prepare(void) {
    if (g_lin[255] > 0.0f) return;
    for (int i = 0; i < 256; ++i) {
        double c = (double)i / 255.0;
        g_lin[i] = (float)(c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
    }
}
static float lin_to_code(float l) { l = clampf(l, 0.0f, 1.0f); return 255.0f * (l <= 0.0031308f ? 12.92f * l : 1.055f * powf(l, 1.0f / 2.4f) - 0.055f); }

static void lin_to_xyz(const float* c, float* xyz) {
    xyz[0] = 0.4123908f * c[0] + 0.3575843f * c[1] + 0.1804808f * c[2];
    xyz[1] = 0.2126390f * c[0] + 0.7151687f * c[1] + 0.0721923f * c[2];
    xyz[2] = 0.0193308f * c[0] + 0.1191948f * c[1] + 0.9505322f * c[2];
}
static void xyz_to_lab(const float* xyz, float* lab) {
    static const float wp[3] = { 0.9504559f, 1.0f, 1.0890578f };
    float f[3];
    for (int i = 0; i < 3; ++i) {
        float t = xyz[i] / wp[i];
        f[i] = t > 216.0f / 24389.0f ? cbrtf(t) : (24389.0f / 27.0f * t + 16.0f) / 116.0f;
    }
    lab[0] = 116.0f * f[1] - 16.0f;
    lab[1] = 500.0f * (f[0] - f[1]);
    lab[2] = 200.0f * (f[1] - f[2]);
}
static void rgb_to_hsl(const float* c, float* hsl) {
    float mx = fmaxf(c[0], fmaxf(c[1], c[2])), mn = fminf(c[0], fminf(c[1], c[2])), d = mx - mn;
    hsl[2] = 0.5f * (mx + mn);
    hsl[0] = hsl[1] = 0.0f;
    if (d < 1e-6f) return;
    hsl[1] = d / (1.0f - fabsf(2.0f * hsl[2] - 1.0f));
    float h = mx == c[0] ? (c[1] - c[2]) / d : mx == c[1] ? 2.0f + (c[2] - c[0]) / d : 4.0f + (c[0] - c[1]) / d;
    hsl[0] = h < 0.0f ? h * 60.0f + 360.0f : h * 60.0f;
}

/* Correlated color temperature and distance from the black body (Duv, + is greenish), in CIE 1960
   u, v. The locus is Krystek's (1985), good from 1000 to 15000 K. False when the color is too far
   from a white (more than 0.05) or beyond that range. */
static void planck_uv(double T, double* u, double* v) {
    *u = (0.860117757 + 1.54118254e-4 * T + 1.28641212e-7 * T * T) / (1.0 + 8.42420235e-4 * T + 7.08145163e-7 * T * T);
    *v = (0.317398726 + 4.22806245e-5 * T + 4.20481691e-8 * T * T) / (1.0 - 2.89741816e-5 * T + 1.61456053e-7 * T * T);
}
static bool cct_of_xy(float x, float y, float* cct, float* duv) {
    double den = -2.0 * (double)x + 12.0 * (double)y + 3.0;
    if (den < 1e-6) return false;
    double u = 4.0 * (double)x / den, v = 6.0 * (double)y / den;
    double a = 1e6 / 15000.0, b = 1000.0;          /* reciprocal megakelvin: the locus is nearly even in it */
    double pu, pv;
    for (int i = 0; i < 60; ++i) {
        double m1 = a + (b - a) / 3.0, m2 = b - (b - a) / 3.0, d1, d2;
        planck_uv(1e6 / m1, &pu, &pv); d1 = (pu - u) * (pu - u) + (pv - v) * (pv - v);
        planck_uv(1e6 / m2, &pu, &pv); d2 = (pu - u) * (pu - u) + (pv - v) * (pv - v);
        if (d1 < d2) b = m2; else a = m1;
    }
    double m = 0.5 * (a + b);
    planck_uv(1e6 / m, &pu, &pv);
    double d = sqrt((pu - u) * (pu - u) + (pv - v) * (pv - v));
    *cct = (float)(1e6 / m);
    *duv = (float)(v >= pv ? d : -d);
    return d <= 0.05 && m > 67.0 && m < 999.0;
}

/* Saturation, skin and white of the picture, from an even grid of about 130000 pixels */
typedef struct ColorStats {
    float sat_mean, sat_high;          /* mean chroma and share above half, of the most Rec. 709 reaches at that hue */
    float skin_share, skin_off, skin_luma;   /* skin tones: share, degrees from the skin line, luma */
    float white[3];                    /* x, y and share of the pixels that look neutral and bright */
} ColorStats;

static void ycc709(float r, float g, float b, float* cb, float* cr) {
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    *cb = (b - y) / 1.8556f;
    *cr = (r - y) / 1.5748f;
}

static void color_stats(const uint32_t* img, uint32_t iw, uint32_t ih, ColorStats* o) {
    lin_prepare();
    uint32_t step = 1;
    while ((uint64_t)(iw / step) * (ih / step) > 130000u) ++step;
    uint32_t n = 0, hi = 0, ns = 0, nw = 0;
    double sat = 0.0, so = 0.0, sl = 0.0, wx[3] = { 0.0, 0.0, 0.0 };
    for (uint32_t y = step / 2; y < ih; y += step)
        for (uint32_t x = step / 2; x < iw; x += step) {
            uint32_t p = img[(size_t)y * iw + x];
            int ir = (int)((p >> 16) & 255u), ig = (int)((p >> 8) & 255u), ib = (int)(p & 255u);
            float r = (float)ir / 255.0f, g = (float)ig / 255.0f, b = (float)ib / 255.0f;
            float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), s = mx - mn;
            n++;
            sat += s;                  /* 1 only for a fully saturated color at full level */
            if (s > 0.5f) hi++;
            float cb, cr;
            ycc709(r, g, b, &cb, &cr);
            float ch = sqrtf(cb * cb + cr * cr), lu = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            if (ch > 0.03f && ch < 0.25f && lu > 0.12f && lu < 0.95f && cr > 0.0f) {
                float off = atan2f(cr, cb) * 180.0f / (float)AN_PI - 123.0f;
                if (fabsf(off) < 18.0f) { ns++; so += off; sl += lu; }
            }
            if (lu > 0.4f && mx < 0.998f && s < 0.18f * mx) {
                float c[3] = { g_lin[ir], g_lin[ig], g_lin[ib] }, q[3];
                lin_to_xyz(c, q);
                wx[0] += q[0]; wx[1] += q[1]; wx[2] += q[2];
                nw++;
            }
        }
    memset(o, 0, sizeof(*o));
    if (!n) return;
    o->sat_mean = (float)(sat / n);
    o->sat_high = (float)hi / (float)n;
    o->skin_share = (float)ns / (float)n;
    if (ns) { o->skin_off = (float)(so / ns); o->skin_luma = (float)(sl / ns); }
    double t = wx[0] + wx[1] + wx[2];
    if (nw && t > 1e-9) { o->white[0] = (float)(wx[0] / t); o->white[1] = (float)(wx[1] / t); o->white[2] = (float)nw / (float)n; }
}

/* ---- monitor ---------------------------------------------------------------------------------
   The picture with the marks of a field monitor. Every mark is decided on the full-size pixels a
   display pixel covers, not on the reduced picture: one clipped or sharp pixel is enough to show. */

typedef struct MonOpt {
    float zoom, cx, cy;                /* part shown: 1 / zoom of the picture around cx, cy (0..1, from the top left) */
    bool  mono, clip, zebra, falsec, peaking;
    float clip_lo, clip_hi, zebra_lo, zebra_hi, fc[8], sens;   /* levels in percent */
    int   peak_col;
} MonOpt;

/* The part of the picture on screen */
static void mon_view(const MonOpt* o, uint32_t iw, uint32_t ih, float* x0, float* y0, float* w, float* h) {
    float z = fmaxf(1.0f, o->zoom);
    *w = (float)iw / z; *h = (float)ih / z;
    *x0 = clampf(o->cx * (float)iw - 0.5f * *w, 0.0f, (float)iw - *w);
    *y0 = clampf(o->cy * (float)ih - 0.5f * *h, 0.0f, (float)ih - *h);
}

static const uint32_t kFalse[6] = { 0x8A2BE2u, 0x2F6BFFu, 0x35C759u, 0xFF8FB0u, 0xFFE03Au, 0xFF2D2Du };

/* False color of a luma level in percent; -1: none, the picture stays grey there */
static int false_band(const float* fc, float pct) {
    if (pct >= fc[7]) return 5;
    if (pct >= fc[6]) return 4;
    if (pct <= fc[0]) return 0;
    if (pct <= fc[1]) return 1;
    if (pct >= fc[2] && pct <= fc[3]) return 2;
    if (pct >= fc[4] && pct <= fc[5]) return 3;
    return -1;
}

typedef struct MonJob {
    const uint32_t* img;
    uint32_t iw, ih;
    int bw, bh;
    const MonOpt* o;
    uint32_t* out;
} MonJob;

static void mon_rows(int lo, int hi, int wi, void* ctx) {
    (void)wi;
    const MonJob* j = (const MonJob*)ctx;
    const MonOpt* o = j->o;
    static const uint32_t kPk[5] = { 0xFF3030u, 0x30FF50u, 0x40A0FFu, 0xFFE830u, 0xFFFFFFu };
    int iw = (int)j->iw, ih = (int)j->ih;
    int r0 = (lo + j->bw - 1) / j->bw, r1 = (hi + j->bw - 1) / j->bw;
    float vx, vy, vw, vh;
    mon_view(o, j->iw, j->ih, &vx, &vy, &vw, &vh);
    int clo = (int)floorf(o->clip_lo * 2.55f + 0.001f), chi = (int)ceilf(o->clip_hi * 2.55f - 0.001f);
    /* a second difference of luma, in code values: focus shows in it, a smooth ramp does not */
    int thr = (int)(8.0f + 120.0f * (1.0f - o->sens * 0.01f) * (1.0f - o->sens * 0.01f));
    for (int y = r0; y < r1 && y < j->bh; ++y) {
        int sy0 = (int)(vy + (float)y * vh / (float)j->bh), sy1 = (int)(vy + (float)(y + 1) * vh / (float)j->bh);
        if (sy0 > ih - 1) sy0 = ih - 1;
        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > ih) sy1 = ih;
        uint32_t* out = j->out + (size_t)y * (size_t)j->bw;
        for (int x = 0; x < j->bw; ++x) {
            int sx0 = (int)(vx + (float)x * vw / (float)j->bw), sx1 = (int)(vx + (float)(x + 1) * vw / (float)j->bw);
            if (sx0 > iw - 1) sx0 = iw - 1;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            if (sx1 > iw) sx1 = iw;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = (uint32_t)((sx1 - sx0) * (sy1 - sy0));
            int mxr = 0, mxg = 0, mxb = 0, mnr = 255, mng = 255, mnb = 255, pk = 0;
            for (int yy = sy0; yy < sy1; ++yy) {
                const uint32_t* row = j->img + (size_t)yy * (size_t)iw;
                for (int xx = sx0; xx < sx1; ++xx) {
                    int r, g, b;
                    px_rgb(row[xx], &r, &g, &b);
                    sr += (uint32_t)r; sg += (uint32_t)g; sb += (uint32_t)b;
                    if (r > mxr) mxr = r;
                    if (g > mxg) mxg = g;
                    if (b > mxb) mxb = b;
                    if (r < mnr) mnr = r;
                    if (g < mng) mng = g;
                    if (b < mnb) mnb = b;
                }
                if (o->peaking && yy > 0 && yy < ih - 1) {
                    for (int xx = sx0 > 0 ? sx0 : 1; xx < sx1 && xx < iw - 1; ++xx) {
                        /* luma with whole weights 54, 183, 19 of 256 */
#define MON_L(p) ((int)((54u * (((p) >> 16) & 255u) + 183u * (((p) >> 8) & 255u) + 19u * ((p) & 255u)) >> 8))
                        int c = 2 * MON_L(row[xx]);
                        int dx = abs(c - MON_L(row[xx - 1]) - MON_L(row[xx + 1])), dy = abs(c - MON_L(row[xx - iw]) - MON_L(row[xx + iw]));
#undef MON_L
                        if (dx > pk) pk = dx;
                        if (dy > pk) pk = dy;
                    }
                }
            }
            uint32_t r = (sr + cnt / 2) / cnt, g = (sg + cnt / 2) / cnt, b = (sb + cnt / 2) / cnt;
            float pct = (0.2126f * (float)sr + 0.7152f * (float)sg + 0.0722f * (float)sb) / ((float)cnt * 2.55f);
            uint32_t px = (r << 16) | (g << 8) | b;
            uint32_t grey = (uint32_t)clampf(pct * 2.55f + 0.5f, 0.0f, 255.0f) * 0x010101u;
            if (o->mono) px = grey;
            if (o->falsec) {
                int k = false_band(o->fc, pct);
                px = k >= 0 ? kFalse[k] : grey;
            }
            if (o->zebra && pct >= o->zebra_lo && pct <= o->zebra_hi && ((x + y) & 7) < 3) px = pct > 50.0f ? 0x000000u : 0xFFFFFFu;
            if (o->clip) {
                /* the channels that clip: highlights in their own color, shadows in the opposite one */
                uint32_t h = (mxr >= chi ? 0xFF0000u : 0u) | (mxg >= chi ? 0x00FF00u : 0u) | (mxb >= chi ? 0x0000FFu : 0u);
                uint32_t l = (mnr <= clo ? 0xFF0000u : 0u) | (mng <= clo ? 0x00FF00u : 0u) | (mnb <= clo ? 0x0000FFu : 0u);
                bool tick = ((x - y) & 7) < 4;
                if (h == 0xFFFFFFu) px = tick ? 0xFF2D2Du : 0xFFFFFFu;
                else if (l == 0xFFFFFFu) px = tick ? 0x2F6BFFu : 0x000000u;
                else if (h && tick) px = h;
                else if (l && !h && tick) px = ((0xFFFFFFu ^ l) >> 1) & 0x7F7F7Fu;
            }
            if (o->peaking && pk >= thr) px = kPk[o->peak_col];
            out[x] = px;
        }
    }
}

static void mon_make(const uint32_t* img, uint32_t iw, uint32_t ih, int bw, int bh, const MonOpt* o, uint32_t* out) {
    MonJob j = { img, iw, ih, bw, bh, o, out };
    parallel_for(bw * bh, mon_rows, &j);
}

/* Mean of the pixels around fx, fy (0..1), size in percent of the width, averaged as light */
typedef struct Probe { int x, y, side; float code[3], lin[3], luma, xyz[3], lab[3], hsl[3]; } Probe;

static void probe_read(const uint32_t* img, uint32_t iw, uint32_t ih, float fx, float fy, float size, Probe* o) {
    lin_prepare();
    int side = (int)(size * 0.01f * (float)iw + 0.5f);
    if (side < 1) side = 1;
    int cx = (int)clampf(fx * (float)iw, 0.0f, (float)iw - 1.0f), cy = (int)clampf(fy * (float)ih, 0.0f, (float)ih - 1.0f);
    int x0 = cx - side / 2, y0 = cy - side / 2, x1 = x0 + side, y1 = y0 + side;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)iw) x1 = (int)iw;
    if (y1 > (int)ih) y1 = (int)ih;
    uint32_t h[3][256];
    memset(h, 0, sizeof(h));
    for (int y = y0; y < y1; ++y) {
        const uint32_t* row = img + (size_t)y * iw;
        for (int x = x0; x < x1; ++x) { uint32_t p = row[x]; h[0][(p >> 16) & 255u]++; h[1][(p >> 8) & 255u]++; h[2][p & 255u]++; }
    }
    double n = (double)(x1 - x0) * (double)(y1 - y0);
    float c[3];
    for (int k = 0; k < 3; ++k) {
        double s = 0.0;
        for (int i = 0; i < 256; ++i) s += (double)h[k][i] * g_lin[i];
        o->lin[k] = (float)(s / n);
        o->code[k] = lin_to_code(o->lin[k]);
        c[k] = o->code[k] / 255.0f;
    }
    o->x = cx; o->y = cy; o->side = side;
    o->luma = 100.0f * (0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]);
    lin_to_xyz(o->lin, o->xyz);
    xyz_to_lab(o->xyz, o->lab);
    rgb_to_hsl(c, o->hsl);
}

/* The golden spiral in a box of any shape: quarter turns through ever smaller squares, drawn from
   the outside in. flip: bit 0 left-right, bit 1 up-down. Points as x, y pairs; returns how many. */
static int spiral_points(RECT r, int flip, float* xy, int cap) {
    const double PHI = 1.6180339887498949;
    double x = 0.0, y = 0.0, w = PHI, h = 1.0;
    int n = 0;
    for (int q = 0; q < 9; ++q) {
        double cx, cy, ax, ay, bx, by;
        switch (q & 3) {
        case 0:  ax = x;     ay = y + h; bx = x + h;     by = y;         cx = x + h;     cy = y + h;     x += h; w -= h; break;
        case 1:  ax = x;     ay = y;     bx = x + w;     by = y + w;     cx = x;         cy = y + w;     y += w; h -= w; break;
        case 2:  ax = x + w; ay = y;     bx = x + w - h; by = y + h;     cx = x + w - h; cy = y;         w -= h; break;
        default: ax = x + w; ay = y + h; bx = x;         by = y + h - w; cx = x + w;     cy = y + h - w; h -= w; break;
        }
        for (int i = q ? 1 : 0; i <= 16 && n < cap; ++i) {
            double t = AN_PI * 0.5 * i / 16.0;
            double u = (cx + (ax - cx) * cos(t) + (bx - cx) * sin(t)) / PHI, v = cy + (ay - cy) * cos(t) + (by - cy) * sin(t);
            if (flip & 1) u = 1.0 - u;
            if (flip & 2) v = 1.0 - v;
            xy[n * 2] = (float)(r.left + u * (r.right - r.left));
            xy[n * 2 + 1] = (float)(r.top + v * (r.bottom - r.top));
            n++;
        }
    }
    return n;
}

static void box_lines(RataSurface* s, RECT r, COLORREF c, float a) {
    hline(s, r.left, r.right, r.top, c, a);
    hline(s, r.left, r.right, r.bottom - 1, c, a);
    vline(s, r.left, r.top + 1, r.bottom - 1, c, a);
    vline(s, r.right - 1, r.top + 1, r.bottom - 1, c, a);
}

/* A box of the given share (0..1) of r, centered */
static RECT inner_box(RECT r, float k) {
    int w = r.right - r.left, h = r.bottom - r.top;
    int dx = (int)(0.5f * (1.0f - k) * (float)w + 0.5f), dy = (int)(0.5f * (1.0f - k) * (float)h + 0.5f);
    return (RECT){ r.left + dx, r.top + dy, r.right - dx, r.bottom - dy };
}

/* The part of r an aspect mask leaves open */
static RECT mask_box(RECT r, float ratio) {
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    if (ratio <= 0.0f) return r;
    if (w / h > ratio) { int d = (int)(0.5f * (w - h * ratio) + 0.5f); r.left += d; r.right -= d; }
    else               { int d = (int)(0.5f * (h - w / ratio) + 0.5f); r.top += d; r.bottom -= d; }
    return r;
}

/* Where a picture of iw x ih goes in the node: as large as it fits */
static RECT picture_box(int px, int pw, int y, uint32_t iw, uint32_t ih) {
    int W = pw - 26, w = W, h = (int)((float)W * (float)ih / (float)iw + 0.5f);
    if (h > RATA_PICTURE_H) { h = RATA_PICTURE_H; w = (int)((float)h * (float)iw / (float)ih + 0.5f); }
    if (w < 4) w = 4;
    if (h < 4) h = 4;
    int x = px + 12 + (W - w) / 2, t = y + (RATA_PICTURE_H - h) / 2;
    return (RECT){ x, t, x + w, t + h };
}

/* Pixels to make of it: those of the screen, never more than the picture has */
static void picture_px(RECT r, uint32_t iw, uint32_t ih, int* w, int* h) {
    float z = clampf(rata_view_scale(), 0.25f, 2.5f);
    *w = (int)((float)(r.right - r.left) * z + 0.5f);
    *h = (int)((float)(r.bottom - r.top) * z + 0.5f);
    if (*w > (int)iw || *h > (int)ih) { *w = (int)iw; *h = (int)ih; }
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

typedef struct MonState { MonOpt o; uint32_t frame; int w, h; } MonState;

static int monitor_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                          const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    static const float kRatio[9] = { 0.0f, 9.0f / 16.0f, 0.8f, 1.0f, 4.0f / 3.0f, 16.0f / 9.0f, 1.85f, 2.0f, 2.39f };
    RECT pr = picture_box(px, pw, y, iw, ih);
    int bw = pr.right - pr.left, bh = pr.bottom - pr.top, mw, mh;
    picture_px(pr, iw, ih, &mw, &mh);

    MonOpt o;
    memset(&o, 0, sizeof(o));          /* compared whole below */
    o.zoom = v[RATA_VAS_ZOOM];
    o.cx = clampf(v[RATA_VAS_PROBE_X] * 0.01f, 0.0f, 1.0f);
    o.cy = 1.0f - clampf(v[RATA_VAS_PROBE_Y] * 0.01f, 0.0f, 1.0f);
    o.mono = v[RATA_VAS_MONO] >= 0.5f;
    o.clip = v[RATA_VAS_CLIP] >= 0.5f;
    o.zebra = v[RATA_VAS_ZEBRA] >= 0.5f;
    o.falsec = v[RATA_VAS_FALSE] >= 0.5f;
    o.peaking = v[RATA_VAS_PEAKING] >= 0.5f;
    o.clip_lo = v[RATA_VAS_CLIP_LO]; o.clip_hi = v[RATA_VAS_CLIP_HI];
    o.zebra_lo = v[RATA_VAS_ZEBRA_LO]; o.zebra_hi = v[RATA_VAS_ZEBRA_HI];
    for (int i = 0; i < 8; ++i) o.fc[i] = v[RATA_VAS_FC_BLACK + i];
    o.sens = v[RATA_VAS_PEAK_SENS];
    o.peak_col = (int)clampf(v[RATA_VAS_PEAK_COLOR], 0.0f, 4.0f);
    MonState* C = (MonState*)an_mem(0, sizeof(MonState));
    uint32_t* mon = (uint32_t*)an_mem(1, (size_t)mw * (size_t)mh * sizeof(uint32_t));
    if (!C || !mon) return y;
    if (C->frame != g_frame_id || C->w != mw || C->h != mh || memcmp(&C->o, &o, sizeof(o)) != 0) {
        mon_make(img, iw, ih, mw, mh, &o, mon);
        C->frame = g_frame_id; C->w = mw; C->h = mh; C->o = o;
    }
    rata_draw_block(s, pr, mon, mw, mh);

    /* guides: they belong to the whole frame, so a zoomed picture hides them */
    const COLORREF wh = RGB(255, 255, 255);
    float ga = v[RATA_VAS_GUIDE_ALPHA] * 0.01f;
    if (o.zoom < 1.001f) {
        int mk = (int)clampf(v[RATA_VAS_MASK], 0.0f, (float)RATA_VAS_MASK_CUSTOM);
        RECT fr = mask_box(pr, mk == RATA_VAS_MASK_CUSTOM ? v[RATA_VAS_MASK_RATIO] : kRatio[mk]);
        float dim = v[RATA_VAS_MASK_DIM] * 0.01f;
        if (mk) {
            if (fr.left > pr.left) {
                rata_fill_rect(s, (RECT){ pr.left, pr.top, fr.left, pr.bottom }, RGB(0, 0, 0), dim);
                rata_fill_rect(s, (RECT){ fr.right, pr.top, pr.right, pr.bottom }, RGB(0, 0, 0), dim);
            }
            if (fr.top > pr.top) {
                rata_fill_rect(s, (RECT){ pr.left, pr.top, pr.right, fr.top }, RGB(0, 0, 0), dim);
                rata_fill_rect(s, (RECT){ pr.left, fr.bottom, pr.right, pr.bottom }, RGB(0, 0, 0), dim);
            }
            box_lines(s, fr, wh, ga);
        }
        float fw = (float)(fr.right - fr.left), fh = (float)(fr.bottom - fr.top);
        for (int g = 0; g < 2; ++g) {
            if (v[g ? RATA_VAS_GOLDEN : RATA_VAS_THIRDS] < 0.5f) continue;
            float a = g ? 0.38196601f : 1.0f / 3.0f;
            for (int q = 0; q < 2; ++q) {
                float k = q ? 1.0f - a : a;
                vline(s, fr.left + (int)(k * fw + 0.5f), fr.top + 1, fr.bottom - 1, wh, ga);
                hline(s, fr.left + 1, fr.right - 1, fr.top + (int)(k * fh + 0.5f), wh, ga);
            }
        }
        if (v[RATA_VAS_DIAGONALS] >= 0.5f) {
            rata_draw_line_aa(s, (float)fr.left, (float)fr.top, (float)fr.right, (float)fr.bottom, 1.0f, wh, ga);
            rata_draw_line_aa(s, (float)fr.right, (float)fr.top, (float)fr.left, (float)fr.bottom, 1.0f, wh, ga);
        }
        int sp = (int)clampf(v[RATA_VAS_SPIRAL], 0.0f, 4.0f);
        if (sp) {
            /* unflipped, the spiral winds in towards the lower right */
            static const int kFlip[5] = { 0, 2, 3, 0, 1 };
            float xy[2 * 160];
            int n = spiral_points(fr, kFlip[sp], xy, 160);
            rata_draw_polyline(s, xy, n, 1.2f, wh, ga);
        }
        if (v[RATA_VAS_CENTER] >= 0.5f) {
            int cx = (fr.left + fr.right) / 2, cy = (fr.top + fr.bottom) / 2;
            hline(s, cx - 9, cx + 10, cy, wh, ga);
            vline(s, cx, cy - 9, cy + 10, wh, ga);
        }
        if (v[RATA_VAS_SAFE] >= 0.5f) {
            box_lines(s, inner_box(fr, v[RATA_VAS_SAFE_ACTION] * 0.01f), wh, ga);
            box_lines(s, inner_box(fr, v[RATA_VAS_SAFE_TITLE] * 0.01f), wh, ga * 0.7f);
        }
    }

    /* probe: under the pointer while it is on the picture, otherwise where the node keeps it */
    float vx, vy, vw, vh;
    mon_view(&o, iw, ih, &vx, &vy, &vw, &vh);
    float fx = o.cx, fy = o.cy;
    bool hov = PtInRect(&pr, mpt) != 0;
    if (hov) {
        fx = (vx + ((float)(mpt.x - pr.left) + 0.5f) * vw / (float)bw) / (float)iw;
        fy = (vy + ((float)(mpt.y - pr.top) + 0.5f) * vh / (float)bh) / (float)ih;
    }
    Probe p;
    probe_read(img, iw, ih, fx, fy, v[RATA_VAS_PROBE_SIZE], &p);
    {
        float k = (float)bw / vw, half = fmaxf(4.0f, 0.5f * (float)p.side * k);
        float cx = (float)pr.left + (((float)p.x + 0.5f) - vx) * k, cy = (float)pr.top + (((float)p.y + 0.5f) - vy) * (float)bh / vh;
        RECT b = { (int)(cx - half), (int)(cy - half), (int)(cx + half) + 1, (int)(cy + half) + 1 }, c;
        if (IntersectRect(&c, &b, &pr)) {
            RECT b2 = { c.left + 1, c.top + 1, c.right - 1, c.bottom - 1 };
            box_lines(s, c, RGB(0, 0, 0), 0.8f);
            if (b2.right > b2.left && b2.bottom > b2.top) box_lines(s, b2, th->accent_hi, 1.0f);
        }
    }
    int yt = y + RATA_PICTURE_H + 6;
    if (o.falsec) {
        /* the scale, as it is drawn on the picture */
        RECT br = { px + 12, yt, px + pw - 14, yt + 10 };
        int W = br.right - br.left;
        for (int x = 0; x < W; ++x) {
            float pct = 100.0f * (float)x / (float)(W - 1);
            int k = false_band(o.fc, pct), g = (int)(pct * 2.55f);
            uint32_t c = k >= 0 ? kFalse[k] : (uint32_t)g * 0x010101u;
            rata_fill_rect(s, (RECT){ br.left + x, br.top, br.left + x + 1, br.bottom }, RGB((c >> 16) & 255u, (c >> 8) & 255u, c & 255u), 1.0f);
        }
        for (int q = 0; q <= 4; ++q) {
            wchar_t n[8];
            swprintf(n, 8, L"%d", q * 25);
            int gx = br.left + W * q / 4;
            RECT lr = { q == 0 ? gx : q == 4 ? gx - 40 : gx - 20, br.bottom, q == 0 ? gx + 40 : q == 4 ? gx : gx + 20, br.bottom + 14 };
            flush_text(s, lr, n, th->text_muted, f_sm, (q == 0 ? DT_LEFT : q == 4 ? DT_RIGHT : DT_CENTER) | DT_VCENTER);
        }
        yt += 28;
    }
    RECT sw = { px + 12, yt + 1, px + 46, yt + 35 };
    rata_fill_round_rect(s, sw, 4.0f, RGB((int)(p.code[0] + 0.5f), (int)(p.code[1] + 0.5f), (int)(p.code[2] + 0.5f)), th->border_strong, 1.0f);
    wchar_t t[160];
    const UINT f = DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS;
    swprintf(t, 160, L"RGB %.0f  %.0f  %.0f  ·  HSL %.0f°  %.0f  %.0f %%", (double)p.code[0], (double)p.code[1], (double)p.code[2],
             (double)p.hsl[0], (double)(p.hsl[1] * 100.0f), (double)(p.hsl[2] * 100.0f));
    flush_text(s, (RECT){ px + 54, yt, px + pw - 14, yt + 18 }, t, th->text, f_sm, f);
    swprintf(t, 160, L"Lab %.1f  %.1f  %.1f  ·  Luma %.1f %%  ·  %.1f nits", (double)p.lab[0], (double)p.lab[1], (double)p.lab[2],
             (double)p.luma, (double)(p.xyz[1] * v[RATA_VAS_WHITE_NITS]));
    flush_text(s, (RECT){ px + 54, yt + 18, px + pw - 14, yt + 36 }, t, th->text_soft, f_sm, f);
    yt += 38;
    float sum = p.xyz[0] + p.xyz[1] + p.xyz[2], cct, duv;
    if (sum < 1e-5f) wcscpy(t, L"Black: no chromaticity");
    else {
        float x = p.xyz[0] / sum, yy = p.xyz[1] / sum;
        if (cct_of_xy(x, yy, &cct, &duv)) swprintf(t, 160, L"xy %.4f  %.4f  ·  %.0f K  ·  Duv %+.3f", (double)x, (double)yy, (double)cct, (double)duv);
        else swprintf(t, 160, L"xy %.4f  %.4f  ·  not a white", (double)x, (double)yy);
    }
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_soft, f_sm, f);
    swprintf(t, 160, L"%ls at %d, %d  ·  %d×%d px  ·  %u×%u picture", hov ? L"Pointer" : L"Probe", p.x, p.y, p.side, p.side, iw, ih);
    flush_text(s, (RECT){ px + 12, yt + 18, px + pw - 14, yt + 36 }, t, th->text_muted, f_sm, f);
    return yt + 44;
}

/* ---- CIE chromaticity (Vectorscope views) ------------------------------------------------------ */

static const float kLocus[32][2] = {   /* CIE 1931 2 degree observer, 380 to 700 nm */
    { .1741f, .0050f }, { .1733f, .0048f }, { .1726f, .0048f }, { .1714f, .0051f }, { .1689f, .0069f }, { .1644f, .0109f }, { .1566f, .0177f }, { .1440f, .0297f },
    { .1241f, .0578f }, { .1096f, .0868f }, { .0913f, .1327f }, { .0687f, .2007f }, { .0454f, .2950f }, { .0235f, .4127f }, { .0082f, .5384f }, { .0039f, .6548f },
    { .0139f, .7502f }, { .0389f, .8120f }, { .0743f, .8338f }, { .1142f, .8262f }, { .1547f, .8059f }, { .2296f, .7543f }, { .3016f, .6923f }, { .3731f, .6245f },
    { .4441f, .5547f }, { .5125f, .4866f }, { .5752f, .4242f }, { .6270f, .3725f }, { .6658f, .3340f }, { .6915f, .3083f }, { .7190f, .2809f }, { .7347f, .2653f }
};

/* Where a chromaticity goes on the square display */
typedef struct CieMap { bool uv; float ox, oy, k; } CieMap;   /* column = ox + k * a, row = oy - k * b */

static void cie_ab(bool uv, float x, float y, float* a, float* b) {
    if (!uv) { *a = x; *b = y; return; }
    float d = -2.0f * x + 12.0f * y + 3.0f;
    *a = 4.0f * x / d; *b = 9.0f * y / d;
}
static CieMap cie_map(bool uv, int side, float zoom) {
    CieMap m;
    float span = uv ? 0.66f : 0.88f, a, b;
    m.uv = uv;
    m.k = (float)side / span * zoom;
    if (zoom <= 1.001f) { m.ox = 0.03f * m.k; m.oy = (float)side - 0.03f * m.k; return m; }
    cie_ab(uv, 0.3127f, 0.3290f, &a, &b);      /* closer: around the white */
    m.ox = 0.5f * (float)side - a * m.k;
    m.oy = 0.5f * (float)side + b * m.k;
    return m;
}

#define VS_JOBS 8
typedef struct VsState {               /* of a Vectorscope: the same cells for its three views */
    uint32_t   frame, cs_frame;
    int        side;
    float      zoom;                   /* Cb / Cr; 0 = the cells are of a CIE view */
    CieMap     m;
    ColorStats cs;
    uint32_t   n[SQ_MAX * SQ_MAX], r[SQ_MAX * SQ_MAX], g[SQ_MAX * SQ_MAX], b[SQ_MAX * SQ_MAX];
} VsState;

typedef struct CieJob { const uint32_t* img; int side; CieMap m; uint32_t* n; } CieJob;   /* n: one count field per worker */

static void cie_count(int lo, int hi, int wi, void* ctx) {
    const CieJob* j = (const CieJob*)ctx;
    uint32_t* n = j->n + (size_t)wi * (size_t)(j->side * j->side);
    bool uv = j->m.uv;
    for (int i = lo; i < hi; ++i) {
        uint32_t p = j->img[i];
        float r = g_lin[(p >> 16) & 255u], g = g_lin[(p >> 8) & 255u], b = g_lin[p & 255u];
        float X = 0.4123908f * r + 0.3575843f * g + 0.1804808f * b;
        float Y = 0.2126390f * r + 0.7151687f * g + 0.0721923f * b;
        float Z = 0.0193308f * r + 0.1191948f * g + 0.9505322f * b;
        if (Y < 0.0005f) continue;     /* nearly black: its chromaticity is only rounding */
        float d = 1.0f / (uv ? X + 15.0f * Y + 3.0f * Z : X + Y + Z);
        float a = (uv ? 4.0f * X : X) * d, bb = (uv ? 9.0f * Y : Y) * d;
        int x = (int)(j->m.ox + j->m.k * a), y = (int)(j->m.oy - j->m.k * bb);
        if ((unsigned)x < (unsigned)j->side && (unsigned)y < (unsigned)j->side) n[y * j->side + x]++;
    }
}

static void clip_line(RataSurface* s, RECT r, float x0, float y0, float x1, float y1, float w, COLORREF c, float a) {
    float t0 = 0.0f, t1 = 1.0f, dx = x1 - x0, dy = y1 - y0;
    const float p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { x0 - (float)r.left - 1.0f, (float)r.right - 1.0f - x0, y0 - (float)r.top - 1.0f, (float)r.bottom - 1.0f - y0 };
    for (int i = 0; i < 4; ++i) {
        if (fabsf(p[i]) < 1e-9f) { if (q[i] < 0.0f) return; continue; }
        float t = q[i] / p[i];
        if (p[i] < 0.0f) { if (t > t0) t0 = t; } else if (t < t1) t1 = t;
    }
    if (t0 < t1) rata_draw_line_aa(s, x0 + t0 * dx, y0 + t0 * dy, x0 + t1 * dx, y0 + t1 * dy, w, c, a);
}

static void cie_draw(RataSurface* s, const RataTheme* th, HFONT f_sm, RECT pr, int side, const uint32_t* img, uint32_t np,
                     bool uv, float zoom, float intensity, bool gamuts, const ColorStats* cs) {
    static uint32_t* f;                /* a count field per worker */
    VsState* C = (VsState*)an_mem(0, sizeof(VsState));
    lin_prepare();
    CieMap m = cie_map(uv, side, zoom);
    if (!f) f = (uint32_t*)malloc(sizeof(uint32_t) * SQ_MAX * SQ_MAX * VS_JOBS);
    if (!f || !C) return;
    uint32_t* n = C->n;
    size_t cells = (size_t)(side * side);
    if (C->frame != g_frame_id || C->side != side || C->zoom != 0.0f || C->m.uv != m.uv || C->m.k != m.k) {
        memset(f, 0, sizeof(uint32_t) * cells * VS_JOBS);
        CieJob j = { img, side, m, f };
        int used = parallel_for_n((int)np, VS_JOBS, cie_count, &j);
        memcpy(n, f, sizeof(uint32_t) * cells);
        for (int w = 1; w < used; ++w) for (size_t i = 0; i < cells; ++i) n[i] += f[(size_t)w * cells + i];
        C->frame = g_frame_id; C->side = side; C->m = m; C->zoom = 0.0f;
    }
    float kk = intensity * (float)cells / fmaxf(1.0f, (float)np) * 0.25f;
    memset(g_dots, 0, sizeof(g_dots[0]) * cells);
    for (int yy = 0; yy < side; ++yy)
        for (int x = 0; x < side; ++x) {
            uint32_t c = n[yy * side + x];
            if (!c) continue;
            /* the color of that chromaticity, as bright as Rec. 709 shows it */
            float a = ((float)x + 0.5f - m.ox) / m.k, b = (m.oy - (float)yy - 0.5f) / m.k, cx = a, cy = b;
            if (uv) { float d = 6.0f * a - 16.0f * b + 12.0f; cx = 9.0f * a / d; cy = 4.0f * b / d; }
            if (cy < 1e-4f) continue;
            float X = cx / cy, Z = (1.0f - cx - cy) / cy;
            float l[3] = { 3.2409699f * X - 1.5373832f - 0.4986108f * Z, -0.9692436f * X + 1.8759675f + 0.0415551f * Z, 0.0556301f * X - 0.2039770f + 1.0569715f * Z };
            float mx = fmaxf(l[0], fmaxf(l[1], l[2]));
            if (mx < 1e-6f) continue;
            g_dots[yy * side + x] = dot(RGB((int)lin_to_code(l[0] / mx), (int)lin_to_code(l[1] / mx), (int)lin_to_code(l[2] / mx)), 1.0f - expf(-(float)c * kk));
        }
    rata_draw_dots(s, pr, g_dots);
#define CIE_PT(x, y, sx, sy) do { float a_, b_; cie_ab(uv, (x), (y), &a_, &b_); sx = (float)pr.left + m.ox + m.k * a_; sy = (float)pr.top + m.oy - m.k * b_; } while (0)
    for (int i = 0; i < 32; ++i) {
        float x0, y0, x1, y1;
        int q = (i + 1) % 32;
        CIE_PT(kLocus[i][0], kLocus[i][1], x0, y0);
        CIE_PT(kLocus[q][0], kLocus[q][1], x1, y1);
        clip_line(s, pr, x0, y0, x1, y1, 1.0f, th->text_muted, 0.8f);
    }
    if (gamuts) {
        static const float kG[3][3][2] = { { { .640f, .330f }, { .300f, .600f }, { .150f, .060f } }, { { .680f, .320f }, { .265f, .690f }, { .150f, .060f } },
                                           { { .708f, .292f }, { .170f, .797f }, { .131f, .046f } } };
        static const wchar_t* kN[3] = { L"709", L"P3", L"2020" };
        const COLORREF gc[3] = { th->text, kColOk, kColB };
        for (int g = 2; g >= 0; --g) {
            for (int i = 0; i < 3; ++i) {
                float x0, y0, x1, y1;
                CIE_PT(kG[g][i][0], kG[g][i][1], x0, y0);
                CIE_PT(kG[g][(i + 1) % 3][0], kG[g][(i + 1) % 3][1], x1, y1);
                clip_line(s, pr, x0, y0, x1, y1, 1.0f, gc[g], 0.75f);
            }
            flush_text(s, (RECT){ pr.right - 46, pr.top + 4 + g * 14, pr.right - 6, pr.top + 18 + g * 14 }, kN[g], gc[g], f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    /* white bodies from 2000 to 15000 K, D65, and the white of the picture */
    float px_ = 0.0f, py_ = 0.0f;
    for (int i = 0; i <= 24; ++i) {
        double pu, pv;
        planck_uv(1e6 / (500.0 + (1e6 / 15000.0 - 500.0) * i / 24.0), &pu, &pv);
        double d = 2.0 * pu - 8.0 * pv + 4.0;
        float sx, sy;
        CIE_PT((float)(3.0 * pu / d), (float)(2.0 * pv / d), sx, sy);
        if (i) clip_line(s, pr, px_, py_, sx, sy, 1.0f, th->text_soft, 0.6f);
        px_ = sx; py_ = sy;
    }
    float sx, sy;
    CIE_PT(0.3127f, 0.3290f, sx, sy);
    rata_draw_line_aa(s, sx - 5.0f, sy, sx + 5.0f, sy, 1.0f, th->text, 0.9f);
    rata_draw_line_aa(s, sx, sy - 5.0f, sx, sy + 5.0f, 1.0f, th->text, 0.9f);
    if (cs->white[2] > 0.002f) {
        CIE_PT(cs->white[0], cs->white[1], sx, sy);
        if (sx > (float)pr.left + 5.0f && sx < (float)pr.right - 5.0f && sy > (float)pr.top + 5.0f && sy < (float)pr.bottom - 5.0f)
            circle_outline(s, sx, sy, 4.0f, th->accent_hi, 1.0f);
    }
#undef CIE_PT
}

/* Contrast ratio between two luma code values, in light. A low end of 0 counts as code 1: the result
   is then "more than". */
static float contrast_ratio(int lo, int hi) {
    lin_prepare();
    return g_lin[hi] / g_lin[lo < 1 ? 1 : lo];
}

typedef struct HistJob { const uint32_t* img; uint32_t h[TP_MAX][4][256]; } HistJob;
typedef struct HistState { uint32_t frame, h[4][256]; } HistState;

static void hist_count(int lo, int hi, int wi, void* ctx) {
    HistJob* j = (HistJob*)ctx;
    uint32_t (*h)[256] = j->h[wi];
    for (int i = lo; i < hi; ++i) {
        int r, g, b;
        px_rgb(j->img[i], &r, &g, &b);
        h[0][r]++; h[1][g]++; h[2][b]++; h[3][luma709(r, g, b)]++;
    }
}

static int histogram_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_VHS_MODE];
    bool logs = v[RATA_VHS_SCALE] >= 0.5f;
    HistState* C = (HistState*)an_mem(0, sizeof(HistState));
    if (!C) return y;
    uint32_t (*h)[256] = C->h;
    uint32_t np = iw * ih;
    if (C->frame != g_frame_id) {      /* counted once per picture, not once per paint */
        static HistJob j;
        memset(&j, 0, sizeof(j));
        j.img = img;
        int used = parallel_for((int)np, hist_count, &j);
        memset(C->h, 0, sizeof(C->h));
        for (int w = 0; w < used; ++w) for (int c = 0; c < 4; ++c) for (int i = 0; i < 256; ++i) h[c][i] += j.h[w][c][i];
        C->frame = g_frame_id;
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
    if (PtInRect(&pr, mpt) && mpt.x > pr.left && mpt.x < pr.left + 1 + W) {
        int sct = (mpt.x - pr.left - 1) * sections / W, x0 = pr.left + 1 + W * sct / sections, x1 = pr.left + 1 + W * (sct + 1) / sections;
        int b = (int)clampf((float)((mpt.x - x0) * 256 / (x1 - x0)), 0.0f, 255.0f);
        vline(s, mpt.x, pr.top + 1, pr.bottom - 1, th->text_soft, 0.6f);
        wchar_t hv[96];
        const double k = 100.0 / (double)(np ? np : 1);
        if (mode == RATA_VHS_LUMA) swprintf(hv, 96, L"%d (%.1f %%)  \u00B7  %.2f %%", b, b / 2.55, h[3][b] * k);
        else if (mode == RATA_VHS_PARADE) swprintf(hv, 96, L"%ls %d (%.1f %%)  \u00B7  %.2f %%", sct == 0 ? L"R" : sct == 1 ? L"G" : L"B", b, b / 2.55, h[sct][b] * k);
        else swprintf(hv, 96, L"%d (%.1f %%)  \u00B7  R %.2f  G %.2f  B %.2f %%", b, b / 2.55, h[0][b] * k, h[1][b] * k, h[2][b] * k);
        flush_text(s, (RECT){ pr.left + 30, yt, pr.right - 34, yt + 14 }, hv, th->text, f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    }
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
    if (np) {
        uint32_t acc = 0;
        int lo = 0, hi = 255, at = 0;
        while (at < 255 && (acc += h[3][at]) * 1000ull < np) ++at;       /* the darkest and brightest 0.1 % set aside */
        lo = at;
        for (at = 255, acc = 0; at > 0 && (acc += h[3][at]) * 1000ull < np; ) --at;
        hi = at > lo ? at : lo;
        float cr = contrast_ratio(lo, hi);
        swprintf(t, 128, L"Contrast ratio %ls%.0f:1  \u00B7  %.1f stops", lo < 1 && hi > 0 ? L"over " : L"", (double)(cr < 1.0f ? 1.0f : cr), (double)log2f(cr < 1.0f ? 1.0f : cr));
        flush_text(s, (RECT){ px + 12, yt + 88, px + pw - 14, yt + 106 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        yt += 18;
    }
    swprintf(t, 128, L"Measured on the full %u×%u picture", iw, ih);
    flush_text(s, (RECT){ px + 12, yt + 88, px + pw - 14, yt + 106 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 114;
}

static void acc_show(RataSurface* s, const float* acc, int W, int H, int ox, int oy, float k, COLORREF col) {
    static uint32_t of[4096];                       /* acc holds counts */
    for (int i = 1; i < 4096; ++i) of[i] = dot(col, 1.0f - expf(-(float)i * k));
    for (int i = 0; i < W * H; ++i) g_dots[i] = of[acc[i] < 4095.0f ? (int)acc[i] : 4095];
    rata_draw_dots(s, (RECT){ ox, oy, ox + W, oy + H }, g_dots);
}

typedef struct VwState {
    uint32_t frame;
    int      mode, w, h;
    float    lo, hi;
    float    acc[3][VW_MAX_W * (VW_MAX_H + 1)];    /* the last row takes what is outside the range shown */
} VwState;

/* Counts the picture into acc. Each worker has its own columns of the scope, so none waits. */
typedef struct VwJob { float (*acc)[VW_MAX_W * (VW_MAX_H + 1)]; const uint32_t* img; uint32_t iw, ih; int mode, sw; const int* colx; const int* roff; } VwJob;

static void vw_count(int lo, int hi, int wi, void* ctx) {
    (void)wi;
    const VwJob* j = (const VwJob*)ctx;
    uint32_t iw = j->iw, total = iw * j->ih;
    int c0 = (int)((uint64_t)lo * (uint32_t)j->sw / total), c1 = (int)((uint64_t)hi * (uint32_t)j->sw / total);
    uint32_t x0 = 0, x1;
    while (x0 < iw && j->colx[x0] < c0) ++x0;
    for (x1 = x0; x1 < iw && j->colx[x1] < c1; ) ++x1;
    const int* roff = j->roff;
    const int* colx = j->colx;
    int p = j->mode == RATA_VWF_OVERLAY ? 0 : j->sw;
    for (uint32_t y = 0; y < j->ih; ++y) {
        const uint32_t* row = j->img + (size_t)y * iw;
        for (uint32_t x = x0; x < x1; ++x) {
            int r, g, b, col = colx[x];
            px_rgb(row[x], &r, &g, &b);
            if (j->mode == RATA_VWF_LUMA) { j->acc[0][roff[luma709(r, g, b)] + col] += 1.0f; continue; }
            if (j->mode == RATA_VWF_YCBCR) {           /* Y, then Cb and Cr with their zero in the middle */
                int l = luma709(r, g, b), cb = (b - l) * 35318 / 65536 + 128, cr = (r - l) * 41615 / 65536 + 128;
                r = l; g = cb; b = cr;
            }
            j->acc[0][roff[r] + col] += 1.0f;
            j->acc[1][roff[g] + col + p] += 1.0f;
            j->acc[2][roff[b] + col + 2 * p] += 1.0f;
        }
    }
}

static int vwaveform_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y, POINT mpt) {
    const float* v = nd->fx.val;
    int mode = (int)v[RATA_VWF_MODE];
    VwState* C = (VwState*)an_mem(0, sizeof(VwState));
    if (!C) return y;
    float lo = clampf(v[RATA_VWF_LO], 0.0f, 99.0f), hi = clampf(v[RATA_VWF_HI], lo + 1.0f, 100.0f);   /* percent shown */
    RECT pr = { px + 40, y, px + pw - 14, y + (v[RATA_VWF_TALL] >= 0.5f ? 260 : 170) };
    frame_box(s, th, pr);
    int W = pr.right - pr.left - 2, H = pr.bottom - pr.top - 4;
    if (W > VW_MAX_W) W = VW_MAX_W;
    if (H > VW_MAX_H) H = VW_MAX_H;
    if (W < 12 || H < 12) return pr.bottom + 8;
    bool parade = mode == RATA_VWF_PARADE || mode == RATA_VWF_YCBCR;
    int sections = parade ? 3 : 1;
    int sw = W / sections;
    int nacc = mode == RATA_VWF_LUMA ? 1 : 3;
    bool redo = C->frame != g_frame_id || C->mode != mode || C->w != W || C->h != H || C->lo != lo || C->hi != hi;
    C->frame = g_frame_id; C->mode = mode; C->w = W; C->h = H; C->lo = lo; C->hi = hi;
    if (redo) for (int c = 0; c < nacc; ++c) memset(C->acc[c], 0, sizeof(float) * (size_t)(W * (H + 1)));
    if (redo && iw <= SCR_COLS_MAX) {
        /* tables: picture column -> scope column, level -> scope row offset (no per-pixel divisions) */
        static int colx[SCR_COLS_MAX], roff[256];
        for (uint32_t x = 0; x < iw; ++x) colx[x] = (int)((x * (uint32_t)sw) / iw);
        for (int q = 0; q < 256; ++q) {
            float p = (hi * 2.55f - (float)q) / ((hi - lo) * 2.55f);
            roff[q] = (p < -0.0001f || p > 1.0001f ? H : (int)(clampf(p, 0.0f, 1.0f) * (float)(H - 1) + 0.001f)) * W;
        }
        VwJob j = { C->acc, img, iw, ih, mode, sw, colx, roff };
        parallel_for((int)(iw * ih), vw_count, &j);
    }
    float expect = fmaxf(1.0f, (float)iw * (float)ih / (float)sw / (float)H);
    float k = (0.15f + 3.0f * v[RATA_VWF_INTENSITY] * 0.01f) / expect;
    if (mode == RATA_VWF_LUMA) acc_show(s, C->acc[0], W, H, pr.left + 1, pr.top + 2, k, RGB(150, 235, 170));
    else {
        const COLORREF cols[3] = { mode == RATA_VWF_YCBCR ? RGB(150, 235, 170) : kColR, mode == RATA_VWF_YCBCR ? kColBl : kColG, mode == RATA_VWF_YCBCR ? kColR : kColBl };
        for (int c = 0; c < 3; ++c) acc_show(s, C->acc[c], W, H, pr.left + 1, pr.top + 2, k, cols[c]);
        if (sections == 3) for (int sct = 1; sct < 3; ++sct) vline(s, pr.left + 1 + sct * sw, pr.top + 1, pr.bottom - 1, th->border_strong, 0.8f);
    }
    if (v[RATA_VWF_GUIDES] >= 0.5f) {
        for (int g = 0; g <= 100; g += 25) {
            int gy = pr.top + 2 + (100 - g) * (H - 1) / 100;
            hline(s, pr.left + 1, pr.right - 1, gy, th->text_soft, g == 0 || g == 100 ? 0.45f : 0.25f);
            wchar_t t[16];
            int un = (int)clampf(v[RATA_VWF_UNIT], 0.0f, 2.0f);
            float lv = lo + (hi - lo) * (float)g * 0.01f;
            lv = un == 2 ? 16.0f + 2.19f * lv : un == 1 ? 2.55f * lv : lv;
            swprintf(t, 16, hi - lo < 20.0f && !un ? L"%.1f" : L"%.0f", (double)lv);
            flush_text(s, (RECT){ px + 4, gy - 8, pr.left - 4, gy + 8 }, t, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    const wchar_t* lab = mode == RATA_VWF_YCBCR ? L"Y  \u00B7  Cb  \u00B7  Cr parade" : mode == RATA_VWF_LUMA ? L"Luma (Rec. 709)"
                       : mode == RATA_VWF_PARADE ? L"R  \u00B7  G  \u00B7  B parade" : L"RGB overlaid";
    wchar_t t[128];
    swprintf(t, 128, L"%ls  \u00B7  %.4g\u2013%.4g %%  \u00B7  %u\u00D7%u", lab, (double)lo, (double)hi, iw, ih);
    if (PtInRect(&pr, mpt) && mpt.y >= pr.top + 2 && mpt.y < pr.top + 2 + H) {
        float lv = hi - (hi - lo) * (float)(mpt.y - pr.top - 2) / (float)(H - 1);
        hline(s, pr.left + 1, pr.right - 1, mpt.y, th->text_soft, 0.6f);
        swprintf(t, 128, L"%.1f %%  \u00B7  code %.0f  \u00B7  video level %.0f", (double)lv, (double)(lv * 2.55f), (double)(16.0f + 2.19f * lv));
    }
    flush_text(s, (RECT){ px + 12, pr.bottom + 4, px + pw - 14, pr.bottom + 22 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return pr.bottom + 30;
}

/* The lines under the Vectorscope, the same for its three views */
static int color_lines(RataSurface* s, const RataTheme* th, HFONT f_sm, const ColorStats* c, int px, int pw, int y) {
    wchar_t t[160];
    const UINT f = DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS;
    float cct, duv;
    swprintf(t, 160, L"Saturation %.0f %%  \u00B7  %.0f %% of the picture above half", (double)(c->sat_mean * 100.0f), (double)(c->sat_high * 100.0f));
    flush_text(s, (RECT){ px + 12, y, px + pw - 14, y + 18 }, t, th->text_soft, f_sm, f);
    if (c->skin_share < 0.005f) wcscpy(t, L"Skin tones: none to speak of");
    else swprintf(t, 160, L"Skin tones %.0f %%  \u00B7  %+.1f\u00B0 from the line  \u00B7  luma %.0f %%", (double)(c->skin_share * 100.0f), (double)c->skin_off, (double)(c->skin_luma * 100.0f));
    flush_text(s, (RECT){ px + 12, y + 18, px + pw - 14, y + 36 }, t, th->text_soft, f_sm, f);
    if (c->white[2] <= 0.002f) wcscpy(t, L"White: no bright neutral area");
    else if (cct_of_xy(c->white[0], c->white[1], &cct, &duv))
        swprintf(t, 160, L"White %.0f K  \u00B7  Duv %+.3f  \u00B7  xy %.4f  %.4f", (double)cct, (double)duv, (double)c->white[0], (double)c->white[1]);
    else swprintf(t, 160, L"White xy %.4f  %.4f", (double)c->white[0], (double)c->white[1]);
    flush_text(s, (RECT){ px + 12, y + 36, px + pw - 14, y + 54 }, t, th->text_soft, f_sm, f);
    return y + 62;
}

typedef struct VsJob { const uint32_t* img; int side; int32_t bx, by; int32_t (*tx)[256]; int32_t (*ty)[256]; uint32_t* f; } VsJob;

static void vs_count(int lo, int hi, int wi, void* ctx) {
    const VsJob* j = (const VsJob*)ctx;
    uint32_t side = (uint32_t)j->side, *f = j->f + (size_t)wi * 4u * side * side;
    for (int i = lo; i < hi; ++i) {
        uint32_t p = j->img[i], r = (p >> 16) & 255u, g = (p >> 8) & 255u, b = p & 255u;
        uint32_t x = (uint32_t)((j->bx + j->tx[0][r] + j->tx[1][g] + j->tx[2][b]) >> 16);
        uint32_t y = (uint32_t)((j->by + j->ty[0][r] + j->ty[1][g] + j->ty[2][b]) >> 16);
        if (x >= side || y >= side) continue;
        uint32_t* c = f + 4u * (y * side + x);
        c[0]++; c[1] += r; c[2] += g; c[3] += b;
    }
}

static int vectorscope_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                              const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y) {
    const float* v = nd->fx.val;
    static const float kZoom[3] = { 1.0f, 2.0f, 4.0f };
    VsState* C = (VsState*)an_mem(0, sizeof(VsState));
    if (!C) return y;
    float zoom = kZoom[(int)clampf(v[RATA_VVS_ZOOM], 0.0f, 2.0f)] * clampf(v[RATA_VVS_FINE], 1.0f, 2.0f);
    const ColorStats* cs = &C->cs;
    if (C->cs_frame != g_frame_id) { color_stats(img, iw, ih, &C->cs); C->cs_frame = g_frame_id; }
    int side = pw - 40;
    if (side > 240) side = 240;
    if (side > SQ_MAX) side = SQ_MAX;
    if (side < 60) return y;
    RECT pr = { px + (pw - side) / 2, y, px + (pw - side) / 2 + side, y + side };
    frame_box(s, th, pr);
    int view = (int)clampf(v[RATA_VVS_VIEW], 0.0f, 2.0f);
    if (view != RATA_VVS_CBCR) {
        cie_draw(s, th, f_sm, pr, side, img, iw * ih, view == RATA_VVS_UV, zoom, 0.3f + 6.0f * v[RATA_VVS_INTENSITY] * 0.01f, v[RATA_VVS_GAMUTS] >= 0.5f, cs);
        wchar_t ct[128];
        swprintf(ct, 128, L"%ls  \u00B7  %.3gx  \u00B7  %u\u00D7%u", view == RATA_VVS_UV ? L"CIE 1976 u'v'" : L"CIE 1931 xy", (double)zoom, iw, ih);
        flush_text(s, (RECT){ px + 12, pr.bottom + 4, px + pw - 14, pr.bottom + 22 }, ct, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        return color_lines(s, th, f_sm, cs, px, pw, pr.bottom + 22);
    }
    float cx = 0.5f * (float)side, cy = 0.5f * (float)side;
    float rad = 0.9f * (float)side * zoom;            /* chroma 0.5 reaches 0.45 side at 1x */
    const uint32_t *n = C->n, *sr_ = C->r, *sg_ = C->g, *sb_ = C->b;
    uint32_t np = iw * ih;
    if (C->frame != g_frame_id || C->side != side || C->zoom != zoom) {
        size_t cells = (size_t)(side * side);
        /* Cb and Cr are linear in R, G, B: per-channel tables in 16.16 fixed point turn the
           per-pixel work of a full-size frame into six lookups and two shifts */
        static int32_t tx[3][256], ty[3][256];
        static int   t_side;
        static float t_zoom;
        if (t_side != side || t_zoom != zoom) {
            for (int c = 0; c < 3; ++c)
                for (int q = 0; q < 256; ++q) {
                    float in[3] = { 0.0f, 0.0f, 0.0f }, cb, cr;
                    in[c] = (float)q / 255.0f;
                    ycc709(in[0], in[1], in[2], &cb, &cr);
                    tx[c][q] = (int32_t)lrintf(cb * rad * 65536.0f);
                    ty[c][q] = (int32_t)lrintf(-cr * rad * 65536.0f);
                }
            t_side = side; t_zoom = zoom;
        }
        static uint32_t* f;            /* n, r, g, b of each cell, a field per worker */
        if (!f) f = (uint32_t*)malloc(sizeof(uint32_t) * 4u * SQ_MAX * SQ_MAX * VS_JOBS);
        if (!f) return y;
        memset(f, 0, sizeof(uint32_t) * 4u * cells * VS_JOBS);
        VsJob j = { img, side, (int32_t)lrintf(cx * 65536.0f), (int32_t)lrintf(cy * 65536.0f), tx, ty, f };
        int used = parallel_for_n((int)np, VS_JOBS, vs_count, &j);
        for (int w = 1; w < used; ++w) for (size_t i = 0; i < 4u * cells; ++i) f[i] += f[(size_t)w * 4u * cells + i];
        for (size_t i = 0; i < cells; ++i) { C->n[i] = f[4u * i]; C->r[i] = f[4u * i + 1u]; C->g[i] = f[4u * i + 2u]; C->b[i] = f[4u * i + 3u]; }
        C->frame = g_frame_id; C->side = side; C->zoom = zoom;
    }
    float kk = (0.3f + 6.0f * v[RATA_VVS_INTENSITY] * 0.01f) * (float)(side * side) / fmaxf(1.0f, (float)np) * 0.25f;
    for (int k = 0; k < side * side; ++k) {
            g_dots[k] = 0u;
            if (!n[k]) continue;
            float inv = 1.0f / (float)n[k];
            float r = (float)sr_[k] * inv, g = (float)sg_[k] * inv, b = (float)sb_[k] * inv;
            float m = fmaxf(r, fmaxf(g, b));
            float boost = m > 1.0f ? 255.0f / m : 1.0f;
            COLORREF col = RGB((int)clampf(r * boost * 0.6f + 102.0f, 0, 255), (int)clampf(g * boost * 0.6f + 102.0f, 0, 255),
                               (int)clampf(b * boost * 0.6f + 102.0f, 0, 255));
            g_dots[k] = dot(col, 1.0f - expf(-(float)n[k] * kk));
    }
    rata_draw_dots(s, pr, g_dots);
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
            float tl = v[RATA_VVS_LEVEL] >= 0.5f ? 1.0f / 0.75f : 1.0f;
            ycc709(kT[t][0] * tl, kT[t][1] * tl, kT[t][2] * tl, &cb, &cr);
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
    swprintf(t, 128, L"Cb / Cr (Rec. 709)  \u00B7  %.3gx%ls  \u00B7  %u\u00D7%u", (double)zoom,
             v[RATA_VVS_TARGETS] < 0.5f ? L"" : v[RATA_VVS_LEVEL] >= 0.5f ? L"  \u00B7  100 % targets" : L"  \u00B7  75 % targets", iw, ih);
    flush_text(s, (RECT){ px + 12, pr.bottom + 4, px + pw - 14, pr.bottom + 22 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return color_lines(s, th, f_sm, cs, px, pw, pr.bottom + 22);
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
    float    hsv[PL_MAX_S][3];          /* the samples */
} PlState;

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

static void pl_analyze(PlState* P, const uint32_t* img, uint32_t iw, uint32_t ih, int K, bool neutrals) {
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
            rgb_to_hsv(r, g, b, &P->hsv[n][0], &P->hsv[n][1], &P->hsv[n][2]);
            g_pl_rgb[n][0] = (uint8_t)r; g_pl_rgb[n][1] = (uint8_t)g; g_pl_rgb[n][2] = (uint8_t)b;
            double rg = (double)r - (double)g, yb = 0.5 * ((double)r + (double)g) - (double)b;
            srg += rg; syb += yb; srg2 += rg * rg; syb2 += yb * yb;
            n++;
        }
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
        float h = P->hsv[i][0], s = P->hsv[i][1], v = P->hsv[i][2];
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
static float pl_cover(const PlState* P, float a) {
    float sum = 0.0f;
    for (int b = 0; b < PL_BINS; ++b) {
        float d = hue_dist((float)b * 5.0f + 2.5f, a);
        if (d < 25.0f) sum += P->hist[b] * (1.0f - d / 25.0f);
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
                          const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int mode = (int)clampf(v[RATA_VPL_MODE], 0.0f, (float)(RATA_VPL_MODE_COUNT - 1));
    int K = (int)clampf(v[RATA_VPL_COLORS], 3.0f, (float)PL_MAX_K);
    bool neu = v[RATA_VPL_NEUTRALS] >= 0.5f;
    PlState* P = (PlState*)an_mem(0, sizeof(PlState));
    if (!P) return y;
    if (P->frame != g_frame_id || P->k != K || P->neutrals != (int)neu) {
        pl_analyze(P, img, iw, ih, K, neu);
        P->frame = g_frame_id; P->k = K; P->neutrals = (int)neu;
    }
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
                float h = P->hsv[i][0], sa = P->hsv[i][1], va = P->hsv[i][2];
                if (sa <= 0.12f || va <= 0.12f || hue_dist(h, a) > 25.0f) continue;
                float wi = sa * va;
                w += wi; ss += wi * sa; vv += wi * va;
            }
            cov[q] = pl_cover(P, a) / P->hist_total;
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
    swprintf(t, 128, L"Measured on the full %u×%u picture", iw, ih);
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
    float    mx, my, left, top;        /* center of visual weight (0..1) and the share left of / above the middle */
    uint32_t hz_frame, pic_frame;
    bool     hz_ok, pic_heat;
    float    hz_deg, hz_at, pic_bias;
} AtState;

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

static void at_analyze(AtState* A, const uint32_t* img, uint32_t iw, uint32_t ih, int fix_n, float cbias) {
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
    /* visual weight: what draws the eye, before the center bias */
    double mw = 0.0, mwx = 0.0, mwy = 0.0, ml = 0.0, mt = 0.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double q = (double)m1[y * w + x] + m2[y * w + x] + m3[y * w + x];
            mw += q; mwx += q * (x + 0.5); mwy += q * (y + 0.5);
            ml += 2 * x + 1 < w ? q : 2 * x + 1 == w ? 0.5 * q : 0.0;
            mt += 2 * y + 1 < h ? q : 2 * y + 1 == h ? 0.5 * q : 0.0;
        }
    bool any = mw > 1e-9;
    A->mx = any ? (float)(mwx / mw / w) : 0.5f;
    A->my = any ? (float)(mwy / mw / h) : 0.5f;
    A->left = any ? (float)(ml / mw) : 0.5f;
    A->top = any ? (float)(mt / mw) : 0.5f;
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

typedef struct AtPic { const AtState* A; const uint32_t* img; uint32_t iw, ih; int w, h; bool heat; uint32_t* out; } AtPic;

/* The picture reduced to w x h (the mean of what each pixel covers), with the map over it */
static void at_picture(int lo, int hi, int wi, void* ctx) {
    (void)wi;
    const AtPic*   j = (const AtPic*)ctx;
    const AtState* A = j->A;
    const float    dim = j->heat ? 0.45f : 0.9f;
    const uint32_t w = (uint32_t)j->w, h = (uint32_t)j->h;
    float col[256][3], al[256];
    for (int i = 0; i < 256; ++i) {
        COLORREF c = heat_col((float)i / 255.0f);
        col[i][0] = (float)GetRValue(c); col[i][1] = (float)GetGValue(c); col[i][2] = (float)GetBValue(c);
        al[i] = clampf(((float)i / 255.0f - 0.12f) / 0.55f, 0.0f, 0.78f);
    }
    for (int i = lo; i < hi; ++i) {
        uint32_t x = (uint32_t)i % w, y = (uint32_t)i / w, r = 0, g = 0, b = 0;
        uint32_t x0 = x * j->iw / w, x1 = (x + 1u) * j->iw / w, y0 = y * j->ih / h, y1 = (y + 1u) * j->ih / h;
        if (x1 <= x0) x1 = x0 + 1u;
        if (y1 <= y0) y1 = y0 + 1u;
        for (uint32_t yy = y0; yy < y1; ++yy) {
            const uint32_t* p = j->img + (size_t)yy * j->iw;
            for (uint32_t xx = x0; xx < x1; ++xx) { r += (p[xx] >> 16) & 255u; g += (p[xx] >> 8) & 255u; b += p[xx] & 255u; }
        }
        float k = dim / (float)((x1 - x0) * (y1 - y0)), c[3] = { (float)r * k, (float)g * k, (float)b * k };
        if (j->heat) {                 /* between the four nearest cells of the map */
            float mx = clampf(((float)x + 0.5f) * (float)A->w / (float)w - 0.5f, 0.0f, (float)(A->w - 1));
            float my = clampf(((float)y + 0.5f) * (float)A->h / (float)h - 0.5f, 0.0f, (float)(A->h - 1));
            int   a = (int)mx, q = (int)my, a1 = a + 1 < A->w ? a + 1 : a, q1 = q + 1 < A->h ? q + 1 : q;
            float u = mx - (float)a, v = my - (float)q;
            const float *s0 = A->sal + q * A->w, *s1 = A->sal + q1 * A->w;
            int   t = (int)clampf(((s0[a] * (1.0f - u) + s0[a1] * u) * (1.0f - v) + (s1[a] * (1.0f - u) + s1[a1] * u) * v) * 255.0f + 0.5f, 0.0f, 255.0f);
            for (int n = 0; n < 3; ++n) c[n] += (col[t][n] - c[n]) * al[t];
        }
        j->out[i] = (uint32_t)(c[0] + 0.5f) << 16 | (uint32_t)(c[1] + 0.5f) << 8 | (uint32_t)(c[2] + 0.5f);
    }
}

/* How far the picture leans, from its near-horizontal edges: the vertical gradient is summed along
   lines of every slope within 15 degrees; the slope where the sums pile up into a few strong lines
   is that of the horizon. Degrees, + when the right side is lower. at: where the strongest line
   crosses the middle (0..1 from the top). False when no slope stands out. */
#define HZ_W 320
#define HZ_H 320

static float hz_score(const float* g, int w, int h, float deg, int* line) {
    float sum[HZ_H * 2], t = tanf(deg * (float)AN_PI / 180.0f);
    int cnt[HZ_H * 2];
    int off = HZ_H / 2, n = h + HZ_H;
    memset(sum, 0, sizeof(sum));
    memset(cnt, 0, sizeof(cnt));
    for (int x = 0; x < w; ++x) {
        int sh = off - (int)lroundf(((float)x + 0.5f - 0.5f * (float)w) * t);
        for (int y = 0; y < h; ++y) { sum[sh + y] += g[y * w + x]; cnt[sh + y]++; }
    }
    float s = 0.0f, best = 0.0f;
    for (int i = 0; i < n; ++i) {
        if (cnt[i] < w / 3) continue;
        float q = sum[i] * sum[i] / (float)cnt[i];
        s += q;
        if (q > best) { best = q; if (line) *line = i - off; }
    }
    return s;
}

static bool horizon_find(const uint32_t* img, uint32_t iw, uint32_t ih, float* deg, float* at) {
    static float L[HZ_W * HZ_H], g[HZ_W * HZ_H];
    uint32_t big = iw > ih ? iw : ih, k = (big + HZ_W - 1) / HZ_W;
    if (k < 1) k = 1;
    int w = (int)(iw / k), h = (int)(ih / k);
    if (w < 32 || h < 32) return false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t s = 0;
            for (uint32_t yy = 0; yy < k; ++yy) {
                const uint32_t* row = img + (size_t)((uint32_t)y * k + yy) * iw + (uint32_t)x * k;
                for (uint32_t xx = 0; xx < k; ++xx) { uint32_t p = row[xx]; s += 54u * ((p >> 16) & 255u) + 183u * ((p >> 8) & 255u) + 19u * (p & 255u); }
            }
            L[y * w + x] = (float)s / (256.0f * 255.0f * (float)(k * k));
        }
    double e = 0.0;
    memset(g, 0, sizeof(g));
    for (int y = 1; y < h - 1; ++y)
        for (int x = 0; x < w; ++x) {
            float d = L[(y + 1) * w + x] - L[(y - 1) * w + x];
            g[y * w + x] = d;
            e += (double)d * d;
        }
    if (e < 1e-5 * (double)(w * h)) return false;
    float best = 0.0f, ba = 0.0f, mean = 0.0f;
    for (int i = -15; i <= 15; ++i) {
        float q = hz_score(g, w, h, (float)i, NULL);
        mean += q / 31.0f;
        if (q > best) { best = q; ba = (float)i; }
    }
    /* finer around the best: half, quarter, eighth of a degree, then a parabola through three */
    for (float st = 0.5f; st > 0.1f; st *= 0.5f) {
        float q0 = hz_score(g, w, h, ba - st, NULL), q1 = hz_score(g, w, h, ba + st, NULL);
        if (q0 > best && q0 >= q1) { best = q0; ba -= st; }
        else if (q1 > best) { best = q1; ba += st; }
    }
    float q0 = hz_score(g, w, h, ba - 0.25f, NULL), q1 = hz_score(g, w, h, ba + 0.25f, NULL), dn = q0 - 2.0f * best + q1;
    if (dn < -1e-9f) ba += clampf(0.5f * (q0 - q1) / dn, -0.5f, 0.5f) * 0.25f;
    int line = h / 2;
    float q = hz_score(g, w, h, ba, &line);
    *deg = ba;
    *at = clampf(((float)line + 0.5f) / (float)h, 0.0f, 1.0f);
    return (q > best ? q : best) > 2.0f * mean && fabsf(ba) < 14.9f;
}

static int attention_render(RataSurface* s, const RataTheme* th, HFONT f_sm, const RataNode* nd,
                            const uint32_t* img, uint32_t iw, uint32_t ih, int px, int pw, int y) {
    const float* v = nd->fx.val;
    int view = (int)clampf(v[RATA_VAT_VIEW], 0.0f, 2.0f);
    int fix_n = (int)clampf(v[RATA_VAT_FIXATIONS], 1.0f, 12.0f);
    float cbias = clampf(v[RATA_VAT_CENTER] * 0.01f, 0.0f, 1.0f);
    AtState* A = (AtState*)an_mem(0, sizeof(AtState));
    if (!A) return y;
    if (A->frame != g_frame_id || A->fix_n != fix_n || A->cbias != cbias) {
        at_analyze(A, img, iw, ih, fix_n, cbias);
        A->frame = g_frame_id; A->fix_n = fix_n; A->cbias = cbias;
    }
    RECT pr = picture_box(px, pw, y, iw, ih);
    int bw = pr.right - pr.left, bh = pr.bottom - pr.top, mw, mh;
    picture_px(pr, iw, ih, &mw, &mh);
    bool heat = view != RATA_VAT_PATH, path = view != RATA_VAT_HEAT;
    /* the picture, dimmed under the heatmap so the colors of the map read */
    bool made = g_an.mem[1] && g_an.mem_n[1] == (size_t)mw * (size_t)mh * sizeof(uint32_t);
    uint32_t* pic = (uint32_t*)an_mem(1, (size_t)mw * (size_t)mh * sizeof(uint32_t));
    if (!pic) return y;
    if (!made || A->pic_frame != g_frame_id || A->pic_heat != heat || A->pic_bias != cbias) {
        AtPic j = { A, img, iw, ih, mw, mh, heat, pic };
        parallel_for(mw * mh, at_picture, &j);
        A->pic_frame = g_frame_id; A->pic_heat = heat; A->pic_bias = cbias;
    }
    rata_draw_block(s, pr, pic, mw, mh);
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
    int yt = y + RATA_PICTURE_H + 6;
    wchar_t t[128];
    if (v[RATA_VAT_BALANCE] >= 0.5f) {
        float bx = (float)pr.left + A->mx * (float)bw, by = (float)pr.top + A->my * (float)bh;
        vline(s, (pr.left + pr.right) / 2, pr.top + 1, pr.bottom - 1, RGB(255, 255, 255), 0.25f);
        hline(s, pr.left + 1, pr.right - 1, (pr.top + pr.bottom) / 2, RGB(255, 255, 255), 0.25f);
        circle_outline(s, bx, by, 7.0f, RGB(0, 0, 0), 0.7f);
        circle_outline(s, bx, by, 6.0f, th->accent_hi, 1.0f);
        rata_draw_circle_aa(s, bx, by, 2.0f, th->accent_hi, 1.0f);
        float off = fmaxf(fabsf(A->left - 0.5f), fabsf(A->top - 0.5f));
        swprintf(t, 128, L"Weight  left %.0f / right %.0f  \u00B7  top %.0f / bottom %.0f %%  \u00B7  %ls", (double)(A->left * 100.0f), (double)(100.0f - A->left * 100.0f),
                 (double)(A->top * 100.0f), (double)(100.0f - A->top * 100.0f), off < 0.08f ? L"balanced" : off < 0.2f ? L"leaning" : L"one-sided");
        flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        yt += 18;
    }
    if (v[RATA_VAT_LEVEL] >= 0.5f) {
        if (A->hz_frame != g_frame_id) { A->hz_ok = horizon_find(img, iw, ih, &A->hz_deg, &A->hz_at); A->hz_frame = g_frame_id; }
        const float hz_deg = A->hz_deg, hz_at = A->hz_at;
        if (A->hz_ok) {
            float dy = 0.5f * (float)bw * tanf(hz_deg * (float)AN_PI / 180.0f), yc = (float)pr.top + hz_at * (float)bh;
            bool lev = fabsf(hz_deg) < 0.3f;
            clip_line(s, pr, (float)pr.left, yc - dy, (float)pr.right, yc + dy, 1.4f, lev ? kColOk : th->accent_hi, 0.95f);
            if (lev) wcscpy(t, L"Horizon level");
            else swprintf(t, 128, L"Horizon %.1f\u00B0, %ls side lower", (double)fabsf(hz_deg), hz_deg > 0.0f ? L"right" : L"left");
        } else wcscpy(t, L"Horizon: no clear line");
        flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        yt += 18;
    }
    const wchar_t* fw = A->focus >= 0.45f ? L"one clear subject" : A->focus >= 0.3f ? L"a few focal points" : L"spread out, busy";
    swprintf(t, 128, L"Focus %.0f %%  ·  %ls", (double)(A->focus * 100.0f), fw);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, A->focus >= 0.3f ? th->text : th->accent_hi, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    yt += 18;
    swprintf(t, 128, L"On the thirds points %.0f %%  ·  first look at %.0f %%, %.0f %%", (double)(A->thirds * 100.0f),
             A->nf ? (double)(A->fx[0] * 100.0f) : 50.0, A->nf ? (double)(A->fy[0] * 100.0f) : 50.0);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    yt += 18;
    swprintf(t, 128, L"Bottom-up saliency (Itti-Koch)  ·  %u×%u picture", iw, ih);
    flush_text(s, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t, th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 26;
}

/* ---- audio: tonality (key / scale) --------------------------------------------------------
   The pitch classes of the notes sounding (rata_tonality.c) are averaged over time and matched
   against every key. */

/* The newest n frames as the power of L and R, averaged: each channel has its own spectrum, so
   content that is out of phase between them does not cancel. One complex FFT carries both. */
static float ton_spectrum(int n) {
    fft_prepare(n);
    for (int i = 0; i < n; ++i) { g_re[i] = g_tap[i * 2] * g_win[i]; g_im[i] = g_tap[i * 2 + 1] * g_win[i]; }
    fft_run(g_re, g_im, n);
    float norm = 4.0f / ((float)n * (float)n);       /* Hann: a full-scale sine in both reads 1 */
    double sum = 0.0;
    for (int k = 0; k <= n / 2; ++k) {
        int q = (n - k) & (n - 1);
        g_pow[0][k] = (g_re[k] * g_re[k] + g_im[k] * g_im[k] + g_re[q] * g_re[q] + g_im[q] * g_im[q]) * norm;
        sum += g_pow[0][k];
    }
    return (float)sqrt(sum);
}

static int tonality_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big,
                           struct RataAudioEngine* audio, const RataNode* nd, int idx, int px, int pw, int y) {
    const float* v = nd->fx.val;
    static const int kSizes[3] = { 4096, 8192, 16384 };
    int n48 = kSizes[(int)clampf(v[RATA_ATON_SIZE], 0.0f, 2.0f)];
    bool micro = v[RATA_ATON_MICRO] >= 0.5f;        /* quarter-tone grid and maqamat; the 12-tone scales are always on */
    float ref = v[RATA_ATON_REF]; if (ref < 390.0f) ref = 440.0f;
    int  mode = (int)clampf(v[RATA_ATON_MODE], 0.0f, 1.0f);
    /* Both modes average exponentially; this is the time constant. Real-time: short, so the read
       follows the chord sounding now. Temporal: long, so a whole section settles into one key. */
    float resp = mode == RATA_ATON_MODE_TEMPORAL ? fmaxf(0.5f, v[RATA_ATON_WINDOW]) : fmaxf(0.03f, v[RATA_ATON_SMOOTH]);
    bool frozen = v[RATA_ATON_FREEZE] >= 0.5f;

    if (!frozen && g_an.fresh) {
        if (g_an.ton_micro != micro || g_an.ton_ref != ref) {   /* another grid: the average starts over */
            memset(g_an.ton_c24, 0, sizeof(g_an.ton_c24));
            g_an.ton_have = false;
            g_an.ton_micro = micro;
            g_an.ton_ref = ref;
        }
        uint32_t sr = g_sr, end = rata_analyzer_now(idx);
        int n = n48 * (sr > 100000u ? 4 : sr > 50000u ? 2 : 1);   /* the size is for 44.1 / 48 kHz: same span at any rate */
        int32_t  ahead = (int32_t)(end - g_an.last_wpos);
        uint32_t fresh = ahead > 0 ? (uint32_t)ahead : 0u;
        /* a frame per 1/16 window of new audio, once the window is full */
        if (fresh >= (uint32_t)n / 16u && (int32_t)(end - g_an.start_wpos) >= n) {
            g_an.last_wpos = tap_fetch(audio, idx, (uint32_t)n);
            float dt = clampf((float)fresh / (float)sr, 0.0f, 0.25f);
            float env = ton_spectrum(n);
            g_an.ton_env = fmaxf(env, g_an.ton_env * expf(-dt / 0.5f));
            RataTonFrame fr;
            /* silence, dying tails and noise leave the average alone. Noise shows peaks by chance:
               a frame has to look tonal, and so do the last moments as a whole */
            if (env > 0.1f * g_an.ton_env && rata_ton_analyze(g_pow[0], n / 2 + 1, (float)sr / (float)n, ref, micro, &fr)) {
                g_an.ton_tonal = fr.tonal + (g_an.ton_tonal - fr.tonal) * expf(-dt / 0.6f);
                if (fr.tonal >= 0.4f && g_an.ton_tonal >= 0.45f) {
                    float a = expf(-dt / resp);
                    for (int i = 0; i < RATA_TON_PC; ++i) g_an.ton_c24[i] = g_an.ton_c24[i] * a + fr.chroma[i] * (1.0f - a);
                    g_an.ton_have = true;
                }
            }
        }
    }
    if (g_an.ton_have) {
        rata_ton_detect(g_an.ton_c24, g_an.ton_micro, &g_an.ton_key, &g_an.ton_alt);
        float odd = 0.0f, all = 1e-9f;
        for (int i = 0; i < RATA_TON_PC; ++i) { all += g_an.ton_c24[i]; if (i & 1) odd += g_an.ton_c24[i]; }
        g_an.ton_neutral = odd / all;
    }
    micro = g_an.ton_micro;                          /* frozen: show the grid the average was made on */
    if (frozen && g_an.ton_ref > 0.0f) ref = g_an.ton_ref;

    const RataTonKey* key = &g_an.ton_key;
    const RataTonKey* alt = &g_an.ton_alt;
    int x0 = px + 12, x1 = px + pw - 14;
    bool live = (mode == RATA_ATON_MODE_LIVE);
    bool listening = !g_an.ton_have || key->match < 0.3f;
    float match = clampf(key->match * 100.0f, 0.0f, 100.0f);
    wchar_t tn[12];
    rata_ton_spell(key->tonic, key->scale, 0, tn, 12);

    if (live) {
        /* Real-time: lead with the notes sounding now (chord read), loudest first, key guess beneath */
        wchar_t notes[80] = L"";
        int ord[RATA_TON_PC], nc = 0;
        float mx = 1e-6f;
        for (int i = 0; i < RATA_TON_PC; ++i) mx = fmaxf(mx, g_an.ton_c24[i]);
        for (int i = 0; i < RATA_TON_PC; ++i) if (g_an.ton_c24[i] >= 0.3f * mx) ord[nc++] = i;
        for (int a = 0; a < nc; ++a) for (int b = a + 1; b < nc; ++b)
            if (g_an.ton_c24[ord[b]] > g_an.ton_c24[ord[a]]) { int tt = ord[a]; ord[a] = ord[b]; ord[b] = tt; }
        if (nc > 6) nc = 6;
        for (int i = 0; i < nc; ++i) { if (i) wcscat(notes, L"  "); wcscat(notes, rata_ton_pc_name(ord[i])); }
        bool quiet = !g_an.ton_have || nc == 0;
        flush_text(s, (RECT){ x0, y, x1, y + 34 }, quiet ? L"Listening…" : notes, quiet ? th->text_muted : th->accent_hi, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 38;
        wchar_t sub[96];
        if (quiet || listening) wcscpy(sub, L"Play or hold a chord to read its notes");
        else swprintf(sub, 96, L"Key  ~  %ls %ls  ·  match %.0f %%", tn, rata_ton_scale_name(key->scale), (double)match);
        flush_text(s, (RECT){ x0, y, x1, y + 18 }, sub, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 24;
    } else {
        /* Temporal: lead with the overall key, its scale notes beneath */
        wchar_t keystr[64];
        if (listening) wcscpy(keystr, L"Collecting…");
        else swprintf(keystr, 64, L"%ls %ls", tn, rata_ton_scale_name(key->scale));
        flush_text(s, (RECT){ x0, y, x1 - 86, y + 34 }, keystr, listening ? th->text_muted : th->accent_hi, f_big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        if (!listening) {
            wchar_t cf[24];
            swprintf(cf, 24, L"Match %.0f %%", (double)match);
            flush_text(s, (RECT){ x1 - 86, y, x1, y + 34 }, cf, th->text_soft, f_sm, DT_RIGHT | DT_VCENTER);
        }
        y += 38;
        if (!listening) {
            wchar_t line[128] = L"";
            for (int d = 0; d < 7; ++d) { wchar_t nn[12]; rata_ton_spell(key->tonic, key->scale, d, nn, 12); if (d) wcscat(line, L"   "); wcscat(line, nn); }
            flush_text(s, (RECT){ x0, y, x1, y + 18 }, line, th->text, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        } else {
            flush_text(s, (RECT){ x0, y, x1, y + 18 }, L"Play the section to find its overall key", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
        }
        y += 24;
    }

    /* chromagram: a bar per quarter-tone (or per semitone), scale degrees highlighted, the tonic
       marked on the base line, 12 semitone labels */
    RECT pr = { px + 24, y, px + pw - 14, y + 92 };
    frame_box(s, th, pr);
    int W = pr.right - pr.left - 2, H = pr.bottom - pr.top - 4;
    int step = micro ? 1 : 2;
    float cmax = 1e-6f;
    bool in24[RATA_TON_PC] = { false };
    for (int i = 0; i < RATA_TON_PC; ++i) cmax = fmaxf(cmax, g_an.ton_c24[i]);
    if (!listening) for (int d = 0; d < 7; ++d) in24[rata_ton_degree(key->tonic, key->scale, d)] = true;
    for (int i = 0; i < RATA_TON_PC; i += step) {
        int bx0 = pr.left + 1 + i * W / RATA_TON_PC, bx1 = pr.left + 1 + (i + step) * W / RATA_TON_PC;
        int inset = !micro ? 4 : (i & 1) ? 3 : 1;
        float hgt = g_an.ton_c24[i] / cmax;
        int top = pr.bottom - 2 - (int)(hgt * (float)H);
        if (hgt > 0.01f) rata_fill_rect(s, (RECT){ bx0 + inset, top, bx1 - inset, pr.bottom - 2 }, in24[i] ? th->accent_hi : th->text_soft, in24[i] ? 0.9f : 0.4f);
        bool tonic = !listening && !live && i == key->tonic;
        if (tonic) rata_fill_rect(s, (RECT){ bx0, pr.bottom - 1, bx1, pr.bottom + 1 }, th->accent_hi, 1.0f);
        if (!(i & 1)) {
            int cx = (bx0 + bx1) / 2;
            flush_text(s, (RECT){ cx - 16, pr.bottom + 2, cx + 16, pr.bottom + 16 }, rata_ton_pc_name(i), tonic ? th->accent_hi : th->text_muted, f_sm, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
    y = pr.bottom + 20;

    wchar_t t[160];
    if (!listening) {
        /* how far behind the second key is says more about certainty than the match itself */
        float lead = (key->score - alt->score) * 100.0f;
        wchar_t an[12];
        rata_ton_spell(alt->tonic, alt->scale, 0, an, 12);
        swprintf(t, 160, L"%ls  %ls %ls  ·  %.1f pts behind", lead < 2.0f ? L"Nearly tied with" : L"Also likely", an, rata_ton_scale_name(alt->scale), (double)lead);
        flush_text(s, (RECT){ x0, y, x1, y + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    y += 18;
    if (micro) {
        if (!listening) {
            swprintf(t, 160, L"Quarter-tone notes  %.0f %%", (double)(g_an.ton_neutral * 100.0f));
            flush_text(s, (RECT){ x0, y, x1, y + 18 }, t, th->text_soft, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
        y += 18;
    }
    const wchar_t* scn = micro ? L"12-tone + maqam" : L"12-tone";
    if (live) swprintf(t, 160, L"Real-time  ·  %ls scales  ·  A4 = %.0f Hz%ls", scn, (double)ref, frozen ? L"  ·  Frozen" : L"");
    else      swprintf(t, 160, L"Response %.0f s  ·  %ls scales  ·  A4 = %.0f Hz%ls", (double)resp, scn, (double)ref, frozen ? L"  ·  Frozen" : L"");
    flush_text(s, (RECT){ x0, y, x1, y + 18 }, t, frozen ? th->accent_hi : th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 26;
}

/* ---- audio: tuner (the pitch is found in the audio thread) ----------------------------------- */

typedef struct TunState { int midi; float cents, hz; bool have; } TunState;

static void tuner_render(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, const RataNode* nd, int px, int pw, int y) {
    static const wchar_t* kN[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
    const TunState* T = (const TunState*)an_mem(0, sizeof(TunState));
    if (!T) return;
    int  x0 = px + 14, x1 = px + pw - 14, cx = (x0 + x1) / 2;
    bool in = T->have && fabsf(T->cents) <= 5.0f;
    wchar_t t[48];
    if (T->have) swprintf(t, 48, L"%ls%d", kN[((T->midi % 12) + 12) % 12], T->midi / 12 - 1);
    else         wcscpy(t, nd->tuner_on ? L"Listening…" : L"Off");
    flush_text(s, (RECT){ x0 + 80, y, x1 - 80, y + 34 }, t, in ? kColOk : T->have ? th->text : th->text_muted, f_big, DT_CENTER | DT_VCENTER);
    if (T->have) {
        swprintf(t, 48, L"%+.0f cents", (double)T->cents);
        flush_text(s, (RECT){ x0, y, x0 + 90, y + 34 }, t, in ? kColOk : th->text_soft, f_sm, DT_LEFT | DT_VCENTER);
        swprintf(t, 48, L"%.1f Hz", (double)T->hz);
        flush_text(s, (RECT){ x1 - 90, y, x1, y + 34 }, t, th->text_soft, f_sm, DT_RIGHT | DT_VCENTER);
    }
    /* 50 cents to each side, the middle 5 green */
    RECT r = { x0, y + 40, x1, y + 62 };
    frame_box(s, th, r);
    float k = (float)(x1 - x0 - 8) / 100.0f;
    rata_fill_rect(s, (RECT){ cx - (int)(5.0f * k), r.top + 1, cx + (int)(5.0f * k) + 1, r.bottom - 1 }, kColOk, in ? 0.45f : 0.18f);
    for (int c = -40; c <= 40; c += 10) if (c) vline(s, cx + (int)((float)c * k), r.top + 14, r.bottom - 2, th->border_strong, 0.8f);
    vline(s, cx, r.top + 2, r.bottom - 2, th->text_muted, 0.9f);
    if (T->have) {
        int x = cx + (int)lroundf(clampf(T->cents, -50.0f, 50.0f) * k);
        rata_fill_round_rect(s, (RECT){ x - 2, r.top - 3, x + 3, r.bottom + 3 }, 2.0f, in ? kColOk : th->accent_hi, 0, 0.0f);
    }
    flush_text(s, (RECT){ x0, r.bottom + 4, x0 + 60, r.bottom + 20 }, L"−50", th->text_muted, f_sm, DT_LEFT | DT_VCENTER);
    flush_text(s, (RECT){ x1 - 60, r.bottom + 4, x1, r.bottom + 20 }, L"+50", th->text_muted, f_sm, DT_RIGHT | DT_VCENTER);
    swprintf(t, 48, L"A4 = %.4g Hz", (double)nd->tuner_ref);
    flush_text(s, (RECT){ cx - 70, r.bottom + 4, cx + 70, r.bottom + 20 }, t, th->text_muted, f_sm, DT_CENTER | DT_VCENTER);
}

/* ---- the same moment in every branch ---------------------------------------------------------- */

static int g_group[RATA_MAX_NODES];                 /* align: nodes heard together, joined */

static int group_of(int i) {
    while (g_group[i] != i) i = g_group[i] = g_group[g_group[i]];
    return i;
}

/* Analyzers that hear a common source wait for the one it takes longest to get to. Everything one
   hears joins its group; where another has been already, so has all that is before it. */
static void align(const RataAppState* st, struct RataAudioEngine* audio) {
    static int      at[RATA_MAX_NODES], first[RATA_MAX_NODES], next[RATA_MAX_WIRES], q[RATA_MAX_NODES];
    static uint32_t age[RATA_MAX_NODES], last[RATA_MAX_NODES];
    static bool     seen[RATA_MAX_NODES];
    const int N = rata_top.nodes;
    int n = 0;
    for (int i = 0; i < N; ++i) {
        if (!g_state[i] || g_state[i]->kind != RATA_NODE_AUDIO_PROC) continue;
        at[n]    = i;
        age[n++] = rata_audio_tap_age(audio, i);
    }
    if (n == 0) return;
    if (n == 1) { g_state[at[0]]->delay = 0; return; }
    for (int i = 0; i < N; ++i) { g_group[i] = i; first[i] = -1; seen[i] = false; last[i] = 0u; }
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->dst_node < 0 || wr->dst_node >= N || wr->src_node < 0 || wr->src_node >= N) continue;
        if (st->nodes[wr->dst_node].kind == RATA_NODE_AUDIO_PROC && wr->dst_pin > 1) continue;      /* a Sidechain is not heard */
        next[w] = first[wr->dst_node];
        first[wr->dst_node] = w;
    }
    for (int k = 0; k < n; ++k) {
        int a = 0, b = 0;
        if (seen[at[k]]) continue;
        seen[at[k]] = true;
        q[b++] = at[k];
        while (a < b) {
            int d = q[a++];
            for (int w = first[d]; w >= 0; w = next[w]) {
                int s = st->wires[w].src_node;
                g_group[group_of(s)] = group_of(d);
                if (!seen[s]) { seen[s] = true; q[b++] = s; }
            }
        }
    }
    for (int k = 0; k < n; ++k) { int g = group_of(at[k]); if (age[k] > last[g]) last[g] = age[k]; }
    for (int k = 0; k < n; ++k) {
        uint32_t d = last[group_of(at[k])] - age[k];
        g_state[at[k]]->delay = d > DELAY_MAX ? DELAY_MAX : d;
    }
}

/* ---- entry --------------------------------------------------------------------------------- */

void rata_analyzer_frame(const RataAppState* st, struct RataAudioEngine* audio, const bool* shown) {
    static int want[RATA_MAX_NODES];
    int  n = 0;
    bool any = false;
    if (++g_frame == 0) g_frame = 1;
    g_sr = audio ? rata_audio_get_sr(audio) : 48000u;
    if (!g_sr) g_sr = 48000u;
    if (!g_hold && audio) g_clock = rata_audio_tap_clock(audio);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || !rata_node_is_analyzer(nd)) { if (g_state[i]) an_free(i); continue; }
        any = true;
        if (!an_use(nd, i)) continue;
        if (nd->kind == RATA_NODE_VIDEO_PROC) { if (shown[i]) want[n++] = i; continue; }
        if (!audio) continue;
        if (nd->proc_type == RATA_APROC_TUNER) {
            TunState* T = (TunState*)an_mem(0, sizeof(TunState));
            if (T && !g_hold) T->have = nd->tuner_on && rata_audio_get_node_tuner(audio, i, &T->midi, &T->cents, &T->hz) && T->midi >= 0;
        } else if (nd->proc_type == RATA_APROC_LOUDNESS) {
            const RataLoudMeter* m = rata_audio_node_loudness(audio, i);
            if (!g_hold) { free(g_an.mem[0]); g_an.mem[0] = NULL; }
            else if (!g_an.mem[0] && m && an_mem(0, sizeof(*m))) memcpy(g_an.mem[0], (const void*)m, sizeof(*m));
        } else if (!(nd->bypass && rata_node_can_bypass(nd)))
            rata_audio_tap_ask(audio, i, rata_node_has_sidechain(nd));
    }
    if (audio) { rata_audio_tap_tidy(audio); if (!g_hold) align(st, audio); }
    if (!any) g_hold = false;
    if (g_hold) return;                             /* the pictures there are stay */
    rata_screen_analysis_want(st, want, n);
    rata_screen_analysis_latch();
}

void rata_analyzer_freeze(bool on) { g_hold = on; }
bool rata_analyzer_frozen(void) { return g_hold; }

void rata_analyzer_draw(RataSurface* s, const RataTheme* th, HFONT f_sm, HFONT f_big, struct RataAudioEngine* audio,
                        const RataNode* nd, int idx, RECT box, POINT mpt) {
    if (!s || !th || !nd || !rata_node_is_analyzer(nd) || !an_use(nd, idx)) return;
    int px = box.left, pw = box.right - box.left, y = box.top;
    an_begin();
    if (nd->kind == RATA_NODE_AUDIO_PROC) {
        if (!audio) return;
        switch (nd->proc_type) {
        case RATA_APROC_TUNER:     tuner_render(s, th, f_sm, f_big, nd, px, pw, y); break;
        case RATA_APROC_WAVEFORM:  waveform_render(s, th, f_sm, audio, nd, idx, px, pw, y); break;
        case RATA_APROC_SPECTRUM:  spectrum_render(s, th, f_sm, audio, nd, idx, px, pw, y, mpt); break;
        case RATA_APROC_STEREO:    stereo_render(s, th, f_sm, audio, nd, idx, px, pw, y); break;
        case RATA_APROC_LOUDNESS:  loudness_render(s, th, f_sm, f_big, audio, nd, idx, px, pw, y, mpt); break;
        case RATA_APROC_TONALITY:  tonality_render(s, th, f_sm, f_big, audio, nd, idx, px, pw, y); break;
        case RATA_APROC_DIAGNOSIS: rata_diagnosis_render(s, th, f_sm, f_big, audio, nd, idx, box, mpt); break;
        case RATA_APROC_MATCH:     rata_match_view_render(s, th, f_sm, f_big, audio, nd, idx, box, mpt); break;
        default: break;
        }
        return;
    }
    uint32_t iw = 0, ih = 0;
    const uint32_t* img = rata_screen_analysis_get(idx, &g_an.seq, &iw, &ih);
    if (!img || !iw || !ih) { no_picture(s, th, f_sm, px, pw, y, box.bottom - y - 14); return; }
    switch (nd->proc_type) {
    case RATA_VPROC_HISTOGRAM:   histogram_render(s, th, f_sm, nd, img, iw, ih, px, pw, y, mpt); break;
    case RATA_VPROC_WAVEFORM:    vwaveform_render(s, th, f_sm, nd, img, iw, ih, px, pw, y, mpt); break;
    case RATA_VPROC_VECTORSCOPE: vectorscope_render(s, th, f_sm, nd, img, iw, ih, px, pw, y); break;
    case RATA_VPROC_PALETTE:     palette_render(s, th, f_sm, nd, img, iw, ih, px, pw, y); break;
    case RATA_VPROC_ATTENTION:   attention_render(s, th, f_sm, nd, img, iw, ih, px, pw, y); break;
    case RATA_VPROC_ASSIST:      monitor_render(s, th, f_sm, nd, img, iw, ih, px, pw, y, mpt); break;
    default: break;
    }
}

bool rata_analyzer_over(int idx, POINT pt) {
    const AnState* a = idx >= 0 && idx < RATA_MAX_NODES ? g_state[idx] : NULL;
    if (!a || a->kind != RATA_NODE_AUDIO_PROC) return false;
    if (a->type == RATA_APROC_LOUDNESS) return PtInRect(&a->ld_reset, pt) != 0;
    return a->type == RATA_APROC_DIAGNOSIS ? rata_diagnosis_over(idx, pt) : a->type == RATA_APROC_MATCH ? rata_match_view_over(idx, pt) : false;
}

bool rata_analyzer_click(struct RataAudioEngine* audio, int idx, POINT pt) {
    if (!rata_analyzer_over(idx, pt)) return false;
    if (g_state[idx]->type == RATA_APROC_DIAGNOSIS) return rata_diagnosis_click(idx, pt);
    if (g_state[idx]->type == RATA_APROC_MATCH) return rata_match_view_click(idx, pt);
    if (audio) rata_audio_loudness_reset(audio, idx);
    return true;
}
