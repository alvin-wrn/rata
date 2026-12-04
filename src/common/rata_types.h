#ifndef RATA_TYPES_H
#define RATA_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#define RATA_APP_NAME       "RATA"
#define RATA_MAX_NODES      64
#define RATA_ZOOM_MIN       0.20f
#define RATA_ZOOM_MAX       2.00f
#define RATA_GRID_STEP      28.0f

typedef enum RataThemeId {
    RATA_THEME_DARK  = 0,
    RATA_THEME_LIGHT = 1
} RataThemeId;

typedef enum RataAudioMode {
    RATA_MODE_SHARED    = 0,
    RATA_MODE_EXCLUSIVE = 1
} RataAudioMode;

typedef enum RataLocateTarget {
    RATA_LOCATE_CENTER = 0,
    RATA_LOCATE_LEFT   = 1,
    RATA_LOCATE_RIGHT  = 2,
    RATA_LOCATE_TOP    = 3,
    RATA_LOCATE_BOTTOM = 4
} RataLocateTarget;

/* Placeholder node geometry for upcoming tools & ASIO graph (not populated yet). */
typedef struct RataNode {
    bool  used;
    float x;
    float y;
    float w;
    float h;
} RataNode;

typedef struct RataViewConfig {
    RataThemeId   theme;
    uint32_t      buffer_samples; /* 32, 64 (default), 128, 256, 512, 1024 */
    RataAudioMode audio_mode;     /* Shared (default) or Exclusive */
    float         zoom;           /* 0.20 .. 2.00 */
    float         pan_x;          /* World X aligned with viewport center */
    float         pan_y;          /* World Y aligned with viewport center */
    bool          show_dots;      /* Background dot matrix (default: true) */
    bool          show_grid;      /* Background grid lines (default: false) */

    int32_t       win_x;
    int32_t       win_y;
    int32_t       win_w;
    int32_t       win_h;
    bool          win_max;
    bool          win_pos_valid;
} RataViewConfig;

typedef struct RataAppState {
    RataViewConfig cfg;
    RataNode       nodes[RATA_MAX_NODES];
} RataAppState;

#endif
