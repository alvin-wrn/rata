#include "video/rata_camlog.h"
#include "media/rata_hdr.h"
#include <math.h>
#include <string.h>

/* ---- Curves: signal to scene light (reflectance, 0.18 = middle grey), with the makers' constants ---- */

static float slog3(float t) {           /* Sony, S-Log3 technical summary */
    return t >= 171.2102946929f / 1023.0f ? powf(10.0f, (t * 1023.0f - 420.0f) / 261.5f) * 0.19f - 0.01f
                                          : (t * 1023.0f - 95.0f) * 0.01125f / (171.2102946929f - 95.0f);
}
static float logc3(float t) {           /* ARRI, LogC3 at EI 800 */
    const float cut = 0.010591f, a = 5.555556f, b = 0.052272f, c = 0.247190f, d = 0.385537f, e = 5.367655f, f = 0.092809f;
    return t > e * cut + f ? (powf(10.0f, (t - d) / c) - b) / a : (t - f) / e;
}
static float logc4(float t) {           /* ARRI, LogC4 specification */
    const double a = (262144.0 - 16.0) / 117.45, b = (1023.0 - 95.0) / 1023.0, c = 95.0 / 1023.0;
    const double s = (7.0 * log(2.0) * pow(2.0, 7.0 - 14.0 * c / b)) / (a * b), tt = (pow(2.0, 14.0 * (-c / b) + 6.0) - 64.0) / a;
    return t >= 0.0f ? (float)((pow(2.0, 14.0 * ((double)t - c) / b + 6.0) - 64.0) / a) : (float)((double)t * s + tt);
}
static float vlog(float t) {            /* Panasonic, V-Log/V-Gamut reference manual */
    return t < 0.181f ? (t - 0.125f) / 5.6f : powf(10.0f, (t - 0.598206f) / 0.241514f) - 0.00873f;
}
static float clog3(float t) {           /* Canon, Canon Log 3 (v1.2); 0.9 turns it into reflectance */
    float x = t < 0.04076162f    ? -(powf(10.0f, (0.07623209f - t) / 0.42889912f) - 1.0f) / 14.98325f
            : t <= 0.105357102f ? (t - 0.073059361f) / 2.3069815f
                                 : (powf(10.0f, (t - 0.069886632f) / 0.42889912f) - 1.0f) / 14.98325f;
    return x * 0.9f;
}
static float log3g10(float t) {         /* RED, Log3G10 (v3, with its 0.01 offset) */
    return (t < 0.0f ? t / 15.1927f : (powf(10.0f, t / 0.224282f) - 1.0f) / 155.975327f) - 0.01f;
}
static float flog(float t, bool two) {  /* Fujifilm, F-Log and F-Log2 data sheets */
    const float a = two ? 5.555556f : 0.555556f, b = two ? 0.064829f : 0.009468f, c = two ? 0.245281f : 0.344676f;
    const float d = two ? 0.384316f : 0.790453f, e = two ? 8.799461f : 8.735631f, f = 0.092864f;
    const float cut = two ? 0.100686685370811f : 0.100537775223865f;
    return t >= cut ? (powf(10.0f, (t - d) / c) - b) / a : (t - f) / e;
}
static float acescct(float t) {         /* Academy, S-2016-001 */
    if (t <= 0.155251141552511f) return (t - 0.0729055341958355f) / 10.5402377416545f;
    float x = powf(2.0f, t * 17.52f - 9.72f);
    return x < 65504.0f ? x : 65504.0f;
}

float rata_camlog_decode(int cam, float x) {
    /* Sony, ARRI, Panasonic and Fujifilm give their curves in codes of a 10-bit signal (code / 1023); Canon and
       RED on the signal from black to white of the video levels, as decoded, and ACEScct is a full-range space */
    const bool code = cam != RATA_CLOG_CLOG3 && cam != RATA_CLOG_LOG3G10 && cam != RATA_CLOG_ACESCCT;
    float t = code ? (x * 876.0f + 64.0f) / 1023.0f : x;
    switch (cam) {
    case RATA_CLOG_SLOG3_SG3C: case RATA_CLOG_SLOG3_SG3: return slog3(t);
    case RATA_CLOG_LOGC3:   return logc3(t);
    case RATA_CLOG_LOGC4:   return logc4(t);
    case RATA_CLOG_VLOG:    return vlog(t);
    case RATA_CLOG_CLOG3:   return clog3(t);
    case RATA_CLOG_LOG3G10: return log3g10(t);
    case RATA_CLOG_FLOG:    return flog(t, false);
    case RATA_CLOG_FLOG2:   return flog(t, true);
    case RATA_CLOG_ACESCCT: return acescct(t);
    default:               return x;
    }
}

/* ---- Colours: primaries (x, y of red, green, blue) and white ---- */

typedef struct Gamut { double p[6], w[2]; } Gamut;
#define D65 { 0.3127, 0.3290 }
static const Gamut kGamut[RATA_CLOG_COUNT] = {
    { { 0.64, 0.33, 0.30, 0.60, 0.15, 0.06 }, D65 },                          /* none: BT.709 */
    { { 0.766, 0.275, 0.225, 0.800, 0.089, -0.087 }, D65 },                   /* S-Gamut3.Cine */
    { { 0.730, 0.280, 0.140, 0.855, 0.100, -0.050 }, D65 },                   /* S-Gamut3 */
    { { 0.6840, 0.3130, 0.2210, 0.8480, 0.0861, -0.1020 }, D65 },             /* ALEXA Wide Gamut 3 */
    { { 0.7347, 0.2653, 0.1424, 0.8576, 0.0991, -0.0308 }, D65 },             /* ALEXA Wide Gamut 4 */
    { { 0.730, 0.280, 0.165, 0.840, 0.100, -0.030 }, D65 },                   /* V-Gamut */
    { { 0.74, 0.27, 0.17, 1.14, 0.08, -0.10 }, D65 },                         /* Cinema Gamut */
    { { 0.780308, 0.304253, 0.121595, 1.493994, 0.095612, -0.084589 }, D65 }, /* REDWideGamutRGB */
    { { 0.708, 0.292, 0.170, 0.797, 0.131, 0.046 }, D65 },                    /* F-Gamut (= BT.2020) */
    { { 0.708, 0.292, 0.170, 0.797, 0.131, 0.046 }, D65 },
    { { 0.713, 0.293, 0.165, 0.830, 0.128, 0.044 }, { 0.32168, 0.33767 } },   /* AP1, ACES white */
};
static const Gamut k2020 = { { 0.708, 0.292, 0.170, 0.797, 0.131, 0.046 }, D65 };

static void mul3(const double a[9], const double b[9], double o[9]) {
    double r[9];
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
    memcpy(o, r, sizeof(r));
}
static void inv3(const double m[9], double o[9]) {
    double r[9];
    r[0] = m[4] * m[8] - m[5] * m[7]; r[1] = m[2] * m[7] - m[1] * m[8]; r[2] = m[1] * m[5] - m[2] * m[4];
    r[3] = m[5] * m[6] - m[3] * m[8]; r[4] = m[0] * m[8] - m[2] * m[6]; r[5] = m[2] * m[3] - m[0] * m[5];
    r[6] = m[3] * m[7] - m[4] * m[6]; r[7] = m[1] * m[6] - m[0] * m[7]; r[8] = m[0] * m[4] - m[1] * m[3];
    double d = m[0] * r[0] + m[1] * r[3] + m[2] * r[6];
    for (int i = 0; i < 9; i++) o[i] = r[i] / d;
}
static void xyz_of(double x, double y, double o[3]) { o[0] = x / y; o[1] = 1.0; o[2] = (1.0 - x - y) / y; }
/* RGB to XYZ of a gamut */
static void npm(const Gamut* g, double m[9]) {
    double p[9], ip[9], w[3], s[3];
    for (int i = 0; i < 3; i++) { double c[3]; xyz_of(g->p[i * 2], g->p[i * 2 + 1], c); p[i] = c[0]; p[3 + i] = c[1]; p[6 + i] = c[2]; }
    xyz_of(g->w[0], g->w[1], w);
    inv3(p, ip);
    for (int i = 0; i < 3; i++) s[i] = ip[i * 3] * w[0] + ip[i * 3 + 1] * w[1] + ip[i * 3 + 2] * w[2];
    for (int i = 0; i < 9; i++) m[i] = p[i] * s[i % 3];
}
/* Bradford adaptation from white a to white b, in XYZ */
static void bradford(const double a[2], const double b[2], double m[9]) {
    static const double B[9] = { 0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296 };
    double iB[9], wa[3], wb[3], la[3], lb[3], d[9] = { 0 };
    inv3(B, iB);
    xyz_of(a[0], a[1], wa); xyz_of(b[0], b[1], wb);
    for (int i = 0; i < 3; i++) { la[i] = B[i * 3] * wa[0] + B[i * 3 + 1] * wa[1] + B[i * 3 + 2] * wa[2]; lb[i] = B[i * 3] * wb[0] + B[i * 3 + 1] * wb[1] + B[i * 3 + 2] * wb[2]; }
    for (int i = 0; i < 3; i++) d[i * 4] = lb[i] / la[i];
    mul3(iB, d, m);
    mul3(m, B, m);
}

void rata_camlog_matrix(int cam, bool bt2020, float m[9]) {
    if (cam < 0 || cam >= RATA_CLOG_COUNT) cam = RATA_CLOG_NONE;
    const Gamut* src = &kGamut[cam];
    const Gamut* dst = bt2020 ? &k2020 : &kGamut[RATA_CLOG_NONE];
    double a[9], b[9], ib[9], r[9];
    npm(src, a);
    npm(dst, b);
    inv3(b, ib);
    if (src->w[0] != dst->w[0] || src->w[1] != dst->w[1]) {
        double c[9];
        bradford(src->w, dst->w, c);
        mul3(c, a, a);
    }
    mul3(ib, a, r);
    for (int i = 0; i < 3; i++) {       /* white stays white exactly */
        double s = r[i * 3] + r[i * 3 + 1] + r[i * 3 + 2];
        for (int j = 0; j < 3; j++) m[i * 3 + j] = (float)(r[i * 3 + j] / s);
    }
}

/* ---- Into the frame ---- */

static float to_srgb(float x) { return x <= 0.0031308f ? 12.92f * x : 1.055f * powf(x, 1.0f / 2.4f) - 0.055f; }

float rata_camlog_display(float x, bool pq) {
    /* Up to 3/4 of the top it stays as it is, then a shoulder (the one of rata_tone_map) reaches the top at 16 times
       white, some six and a half stops over middle grey, about where log cameras clip */
    const float top = pq ? rata_hdr_peak() / rata_hdr_white() : 1.0f, k = 0.75f;
    const float wp = 16.0f > top ? 16.0f / top : 1.0f, p = (wp - k) / (1.0f - k);
    float y = (x > 0.0f ? x : 0.0f) / top;
    if (y > k) {
        float t = (y - k) / (1.0f - k);
        y = k + (1.0f - k) * t * (1.0f + t / (p * p)) / (1.0f + t);
        if (y > 1.0f) y = 1.0f;
    }
    return pq ? rata_pq_from_nits(y * top * rata_hdr_white()) : to_srgb(y);
}
