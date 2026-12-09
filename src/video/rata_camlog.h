#ifndef RATA_CAMLOG_H
#define RATA_CAMLOG_H

#include <stdbool.h>
#include <math.h>

/* What cinema cameras record: a log curve and the colours of the camera (its gamut). The Color processor
   takes it to scene light with the maker's formulas, turns the camera's colours into those of the frame
   (BT.709, or BT.2020 in an HDR frame), and brings the light into the frame with a soft shoulder above white:
   what a "camera to Rec.709 / HDR" conversion does. Scene light 1.0 is the reference white, 0.18 middle grey.
   Files decoded to RGB come in video levels (black and white of the signal at 0 and 1); each curve is read as
   its maker writes it into such a file (rata_camlog_decode). */
typedef enum RataCamLog {
    RATA_CLOG_NONE = 0,
    RATA_CLOG_SLOG3_SG3C,      /* Sony S-Log3, S-Gamut3.Cine */
    RATA_CLOG_SLOG3_SG3,       /* Sony S-Log3, S-Gamut3 */
    RATA_CLOG_LOGC3,           /* ARRI LogC3 (EI 800), ALEXA Wide Gamut 3 */
    RATA_CLOG_LOGC4,           /* ARRI LogC4, ALEXA Wide Gamut 4 */
    RATA_CLOG_VLOG,            /* Panasonic V-Log, V-Gamut */
    RATA_CLOG_CLOG3,           /* Canon Log 3, Cinema Gamut */
    RATA_CLOG_LOG3G10,         /* RED Log3G10, REDWideGamutRGB */
    RATA_CLOG_FLOG,            /* Fujifilm F-Log, F-Gamut */
    RATA_CLOG_FLOG2,           /* Fujifilm F-Log2, F-Gamut */
    RATA_CLOG_ACESCCT,         /* ACEScct, AP1 */
    RATA_CLOG_COUNT
} RataCamLog;

/* Scene light of a signal value (0..1 as decoded) of camera curve cam */
float rata_camlog_decode(int cam, float x);

/* Matrix from the camera's colours to BT.709 (bt2020 false) or BT.2020, white to white (rows add up to 1) */
void rata_camlog_matrix(int cam, bool bt2020, float m[9]);

/* Scene light (1.0 = reference white) to the frame's signal: sRGB with a shoulder up to white, or with pq,
   PQ with the shoulder up to the project's HDR peak */
float rata_camlog_display(float x, bool pq);

/* The encode table is read at u = x / (x + 1/50): all the light fits in 0..1, and near black, where PQ is steep,
   its steps are small (0.004 nits at 203). Read with straight lines it stays within a code of 10 bits of the exact
   curve everywhere (measured); one division, which goes four or eight at a time. */
#define RATA_CAMLOG_K 0.02f
static inline float rata_camlog_u(float x) { return x > 0.0f ? x / (x + RATA_CAMLOG_K) : 0.0f; }
static inline float rata_camlog_x(float u) { return u < 1.0f ? RATA_CAMLOG_K * u / (1.0f - u) : 1e9f; }

#endif
