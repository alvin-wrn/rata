#include "audio/rata_tonality.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- pitch classes of the fundamentals -----------------------------------------------------
   1. Spectral peaks, each placed between bins by a parabola through its log power.
   2. The peaks are explained as a sum of notes, each with its whole harmonic series: a
      non-negative decomposition by expectation-maximization (Mauch & Dixon's NNLS chroma and
      Smaragdis' PLCA are the same idea). A harmonic belongs to its note instead of counting as
      a note of its own; the 7th, 11th and 13th fall near quarter-tones and would otherwise read
      as neutral intervals.
   3. The notes are folded into 24 pitch classes. */

#define TON_PEAKS   160
#define TON_LO      56              /* quarter-tone units (MIDI * 2): E1... */
#define TON_HI      192             /* ...to C7 */
#define TON_NOTES   (TON_HI - TON_LO + 1)
#define TON_HARM    40
#define TON_PRUNE   0.2f            /* a note under this share of the strongest is a leftover */
#define TON_ITER    40
#define TON_ROLL    0.6f            /* harmonic h of a note is expected at h^-TON_ROLL (compressed level) */
#define TON_F_LO    30.0f
#define TON_F_HI    3500.0f

typedef struct { float pitch, amp, sigma; } TonPeak;

static int peak_cmp(const void* a, const void* b) {
    float d = ((const TonPeak*)b)->amp - ((const TonPeak*)a)->amp;
    return d > 0.0f ? 1 : d < 0.0f ? -1 : 0;
}

/* Peaks that stand clear of their surroundings. `tonal`: their share of the band's power. */
static int find_peaks(const float* pw, int bins, float df, float ref, TonPeak* out, float* tonal) {
    static TonPeak all[4096];
    int k0 = (int)(TON_F_LO / df), k1 = (int)(TON_F_HI / df);
    if (k0 < 2) k0 = 2;
    if (k1 > bins - 3) k1 = bins - 3;
    float pmax = 0.0f;
    double ptot = 0.0, ppk = 0.0;
    for (int k = k0; k <= k1; ++k) { if (pw[k] > pmax) pmax = pw[k]; ptot += pw[k]; }
    *tonal = 0.0f;
    if (pmax < 1e-8f) return 0;                      /* nothing above -80 dBFS */
    float gate = pmax * 1e-5f;                       /* 50 dB under the loudest */
    if (gate < 1e-9f) gate = 1e-9f;
    int n = 0;
    for (int k = k0; k <= k1 && n < 4096; ++k) {
        float p = pw[k];
        if (p < gate || p <= pw[k - 1] || p < pw[k + 1]) continue;
        /* the floor around it: 3..12 bins away on both sides, clear of its own main lobe */
        float fl = 0.0f;
        int cnt = 0;
        for (int d = 3; d <= 12; ++d) {
            if (k - d >= 1)   { fl += sqrtf(pw[k - d]); cnt++; }
            if (k + d < bins) { fl += sqrtf(pw[k + d]); cnt++; }
        }
        fl /= (float)cnt;
        if (sqrtf(p) < 2.0f * fl) continue;
        float a = logf(pw[k - 1] + 1e-20f), b = logf(p), c = logf(pw[k + 1] + 1e-20f);
        float den = a - 2.0f * b + c;
        float off = den < -1e-6f ? 0.5f * (a - c) / den : 0.0f;
        if (off > 0.5f) off = 0.5f; else if (off < -0.5f) off = -0.5f;
        float f = ((float)k + off) * df;
        TonPeak* q = &all[n++];
        q->pitch = 2.0f * (69.0f + 12.0f * log2f(f / ref));
        /* compressed, so a loud bass does not hide the chord over it */
        q->amp = powf(expf(b - 0.25f * (a - c) * off), 0.3f);
        /* how far its pitch can be off: intonation, plus a tenth of a bin, which is wide at the
           bottom (24 units an octave: d(pitch) = 24 / ln 2 * df / f) */
        float w = 3.46f * df / f;
        q->sigma = sqrtf(0.30f * 0.30f + w * w);
        ppk += pw[k - 1] + p + pw[k + 1];
    }
    *tonal = ptot > 0.0 ? (float)(ppk / ptot) : 0.0f;
    if (*tonal > 1.0f) *tonal = 1.0f;
    if (n > TON_PEAKS) qsort(all, (size_t)n, sizeof(all[0]), peak_cmp);
    if (n > TON_PEAKS) n = TON_PEAKS;
    memcpy(out, all, (size_t)n * sizeof(all[0]));
    return n;
}

bool rata_ton_analyze(const float* pw, int bins, float df, float ref, bool micro, RataTonFrame* out) {
    static TonPeak pk[TON_PEAKS];
    static float   w[TON_PEAKS][TON_NOTES];
    static float   hp[TON_HARM + 1], hg[TON_HARM + 1];
    float act[TON_NOTES], acc[TON_NOTES];
    memset(out, 0, sizeof(*out));
    int np = find_peaks(pw, bins, df, ref, pk, &out->tonal);
    if (np == 0) return false;
    if (hg[1] == 0.0f)
        for (int h = 1; h <= TON_HARM; ++h) { hp[h] = 24.0f * log2f((float)h); hg[h] = powf((float)h, -TON_ROLL); }

    int step = micro ? 1 : 2;
    float top = 2.0f * (69.0f + 12.0f * log2f(TON_F_HI / ref));
    /* w[m][j]: how well peak m fits one of the harmonics of note j */
    for (int m = 0; m < np; ++m) {
        float sg = micro ? pk[m].sigma : sqrtf(pk[m].sigma * pk[m].sigma + 0.25f);
        float reach = 3.0f * sg;
        for (int j = 0; j < TON_NOTES; j += step) {
            float d = pk[m].pitch - (float)(TON_LO + j), v = 0.0f;
            if (d > -reach) {
                int h = (int)(exp2f(d / 24.0f) + 0.5f);
                if (h < 1) h = 1;
                if (h <= TON_HARM) {
                    float e = (d - hp[h]) / sg;
                    if (e > -3.0f && e < 3.0f) v = hg[h] * expf(-0.5f * e * e);
                }
            }
            w[m][j] = v;
        }
    }
    /* what a note is expected to show in the band: one that lacks its harmonics pays for them */
    float want[TON_NOTES];
    for (int j = 0; j < TON_NOTES; j += step) {
        want[j] = 0.0f;
        for (int h = 1; h <= TON_HARM && (float)(TON_LO + j) + hp[h] < top; ++h) want[j] += hg[h];
        if (want[j] < 1.0f) want[j] = 1.0f;
        act[j] = 1.0f;
    }
    int live[TON_NOTES], nl = 0;
    for (int j = 0; j < TON_NOTES; j += step) live[nl++] = j;
    float amax = 0.0f;
    for (int m = 0; m < np; ++m) amax = fmaxf(amax, pk[m].amp);
    for (int it = 0; it < TON_ITER; ++it) {
        for (int i = 0; i < nl; ++i) acc[live[i]] = 0.0f;
        for (int m = 0; m < np; ++m) {
            float sum = 0.02f * amax;                /* a little of every peak may be no note at all */
            for (int i = 0; i < nl; ++i) sum += w[m][live[i]] * act[live[i]];
            float r = pk[m].amp / sum;
            for (int i = 0; i < nl; ++i) acc[live[i]] += w[m][live[i]] * r;
        }
        float top_act = 0.0f;
        for (int i = 0; i < nl; ++i) { int j = live[i]; act[j] *= acc[j] / want[j]; top_act = fmaxf(top_act, act[j]); }
        /* notes that only pick up leftovers drop out along the way, and the others take their peaks */
        float cut = top_act * TON_PRUNE * (float)(it + 1) / (float)TON_ITER;
        int keep = 0;
        for (int i = 0; i < nl; ++i) {
            int j = live[i];
            if (it >= 4 && act[j] < cut) act[j] = 0.0f; else live[keep++] = j;
        }
        nl = keep;
    }
    float tot = 0.0f;
    for (int j = 0; j < TON_NOTES; j += step) { out->chroma[(TON_LO + j) % RATA_TON_PC] += act[j]; tot += act[j]; }
    if (tot < 1e-12f) { memset(out->chroma, 0, sizeof(out->chroma)); return false; }
    for (int i = 0; i < RATA_TON_PC; ++i) out->chroma[i] /= tot;
    return true;
}

/* ---- scales --------------------------------------------------------------------------------
   Every tonic of every scale is tried: the correlation between the chroma and the scale's
   weighted degrees ranks them, after Krumhansl & Schmuckler's profile matching. The Western
   scales start on the 12 semitones; the maqamat on any of the 24 quarter-tones (Sikah's home is
   a half-flat note). */

/* bias: when two scales fit equally (a bare triad fits a scale and its harmonic variant alike)
   the everyday one wins; real evidence for the other still overcomes it. */
typedef struct TonScale { const wchar_t* name; bool micro; float bias; unsigned char deg[7]; } TonScale;
static const TonScale kScales[] = {          /* deg: quarter-tone units from the tonic */
    { L"Major",          false, 0.06f, { 0, 4, 8, 10, 14, 18, 22 } },
    { L"Dorian",         false, 0.03f, { 0, 4, 6, 10, 14, 18, 20 } },
    { L"Phrygian",       false, 0.03f, { 0, 2, 6, 10, 14, 16, 20 } },
    { L"Lydian",         false, 0.03f, { 0, 4, 8, 12, 14, 18, 22 } },
    { L"Mixolydian",     false, 0.03f, { 0, 4, 8, 10, 14, 18, 20 } },
    { L"Minor",          false, 0.06f, { 0, 4, 6, 10, 14, 16, 20 } },
    { L"Locrian",        false, 0.02f, { 0, 2, 6, 10, 12, 16, 20 } },
    { L"Harmonic Minor", false, 0.03f, { 0, 4, 6, 10, 14, 16, 22 } },
    { L"Melodic Minor",  false, 0.02f, { 0, 4, 6, 10, 14, 18, 22 } },
    { L"Harmonic Major", false, 0.00f, { 0, 4, 8, 10, 14, 16, 22 } },
    { L"Rast",           true,  0.01f, { 0, 4, 7, 10, 14, 18, 21 } },   /* C D E½b F G A B½b */
    { L"Bayati",         true,  0.01f, { 0, 3, 6, 10, 14, 16, 20 } },   /* D E½b F G A Bb C */
    { L"Sikah",          true,  0.00f, { 0, 3, 7, 11, 14, 17, 21 } },   /* E½b F G A B½b C D: Rast from its third */
    { L"Saba",           true,  0.00f, { 0, 3, 6, 8, 14, 16, 20 } },    /* D E½b F Gb A Bb C */
};
#define TON_NSCALE ((int)(sizeof(kScales) / sizeof(kScales[0])))

static int scale_ok(int s) { return s < 0 ? 0 : s >= TON_NSCALE ? TON_NSCALE - 1 : s; }

static void profile(const TonScale* sc, float* p) {
    for (int i = 0; i < RATA_TON_PC; ++i) p[i] = 0.0f;
    for (int d = 0; d < 7; ++d) {
        int u = sc->deg[d];
        p[u] = u == 0 ? 3.0f : u == 14 ? 2.0f : (u >= 6 && u <= 8 && d == 2) ? 1.5f : 1.0f;   /* tonic, fifth, third */
    }
}

/* Pearson correlation of the chroma, read from pitch class `off`, with a profile */
static float correlate(const float* c, int off, const float* p, int step) {
    double ma = 0.0, mb = 0.0, num = 0.0, da = 0.0, db = 0.0;
    int n = RATA_TON_PC / step;
    for (int i = 0; i < RATA_TON_PC; i += step) { ma += c[(off + i) % RATA_TON_PC]; mb += p[i]; }
    ma /= n; mb /= n;
    for (int i = 0; i < RATA_TON_PC; i += step) {
        double x = c[(off + i) % RATA_TON_PC] - ma, y = p[i] - mb;
        num += x * y; da += x * x; db += y * y;
    }
    return da < 1e-12 || db < 1e-12 ? 0.0f : (float)(num / sqrt(da * db));
}

void rata_ton_detect(const float* chroma, bool micro, RataTonKey* best, RataTonKey* second) {
    RataTonKey a = { 0, 0, 0.0f, -2.0f }, b = a;
    float prof[RATA_TON_PC];
    for (int s = 0; s < TON_NSCALE; ++s) {
        if (kScales[s].micro && !micro) continue;
        profile(&kScales[s], prof);
        for (int t = 0; t < RATA_TON_PC; t += kScales[s].micro ? 1 : 2) {
            float r = correlate(chroma, t, prof, micro ? 1 : 2);
            RataTonKey k = { t, s, r, r + kScales[s].bias };
            if (k.score > a.score)      { b = a; a = k; }
            else if (k.score > b.score) b = k;
        }
    }
    *best = a;
    *second = b;
}

/* ---- names --------------------------------------------------------------------------------- */

static const int     kLetterPc[7] = { 0, 4, 8, 10, 14, 18, 22 };
static const wchar_t kLetterCh[7] = { L'C', L'D', L'E', L'F', L'G', L'A', L'B' };

const wchar_t* rata_ton_scale_name(int scale) { return kScales[scale_ok(scale)].name; }

int rata_ton_degree(int tonic, int scale, int degree) {
    return (tonic + kScales[scale_ok(scale)].deg[degree]) % RATA_TON_PC;
}

/* Quarter-tones from the natural letter to a pitch class, -12..11 */
static int accidental(int letter, int pc) { return ((pc - kLetterPc[letter] + 36) % RATA_TON_PC) - 12; }

/* The letter of the tonic: the one that spells the scale with the fewest accidentals (C# Minor,
   not Db Minor), then with the fewest notes named after a neighbour (Cb, E#, F##); on a tie F#
   over Gb and flats elsewhere. */
static int tonic_letter(int tonic, int scale) {
    int best = 0, cost_best = 1000;
    for (int l = 0; l < 7; ++l) {
        int a = accidental(l, tonic), cost = 0;
        if (abs(a) > ((tonic & 1) ? 1 : 2)) continue;
        for (int d = 0; d < 7; ++d) {
            int pc = rata_ton_degree(tonic, scale, d), ac = accidental((l + d) % 7, pc);
            cost += 4 * abs(ac);
            for (int n = 0; n < 7 && ac; ++n) if (kLetterPc[n] == pc) cost += 2;
        }
        if (tonic == 12 ? a < 0 : a > 0) cost++;
        if (cost < cost_best) { cost_best = cost; best = l; }
    }
    return best;
}

void rata_ton_spell(int tonic, int scale, int degree, wchar_t* out, int cap) {
    static const wchar_t* kAcc[9] = { L"bb", L"1½b", L"b", L"½b", L"", L"½#", L"#", L"1½#", L"##" };
    int l = (tonic_letter(tonic, scale) + degree) % 7;
    int a = accidental(l, rata_ton_degree(tonic, scale, degree));
    if (a < -4) a = -4; else if (a > 4) a = 4;
    swprintf(out, (size_t)cap, L"%lc%ls", (wint_t)kLetterCh[l], kAcc[a + 4]);
}

const wchar_t* rata_ton_pc_name(int pc) {
    static const wchar_t* kName[RATA_TON_PC] = {
        L"C", L"C½#", L"C#", L"D½b", L"D", L"D½#", L"D#", L"E½b", L"E", L"E½#", L"F", L"F½#",
        L"F#", L"G½b", L"G", L"G½#", L"G#", L"A½b", L"A", L"A½#", L"A#", L"B½b", L"B", L"B½#"
    };
    return kName[((pc % RATA_TON_PC) + RATA_TON_PC) % RATA_TON_PC];
}
