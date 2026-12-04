#ifndef COBJMACROS
#define COBJMACROS
#endif
#include "ui/rata_window.h"
#include "common/rata_config.h"
#include "common/rata_asio_reg.h"
#include "audio/rata_devices.h"
#include "audio/rata_audio.h"
#include "audio/rata_eq.h"
#include "audio/rata_autotune.h"
#include "audio/rata_midi.h"
#include "ui/rata_theme.h"
#include "ui/rata_draw.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_logo_data.h"
#include "ui/rata_canvas.h"
#include "ui/rata_menu.h"

#include <windowsx.h>
#include <commdlg.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATA_TB_H               34
#define RATA_SB_H               26
#define RATA_LEFT_W             418
#define RATA_RIGHT_W            340
#define RATA_TIMER_ANIM         1
#define RATA_TIMER_DEV_REFRESH  2
#define RATA_MSG_DEV_CHANGE     (WM_APP + 10)
#define RATA_MSG_DEV_READY      (WM_APP + 11)

typedef enum RataModalMode {
    MODAL_NONE = 0,
    MODAL_ZOOM,
    MODAL_NEW_BUS,
    MODAL_RENAME_BUS,
    MODAL_DSP_VAL,
    MODAL_BG_OPACITY
} RataModalMode;

typedef enum RataDspParamId {
    DSP_PARAM_GAIN_VAL = 0,
    DSP_PARAM_GAIN_MIN,
    DSP_PARAM_GAIN_MAX,
    DSP_PARAM_NORM_VAL,
    DSP_PARAM_NORM_MIN,
    DSP_PARAM_NORM_MAX,
    DSP_PARAM_PITCH_VAL,
    DSP_PARAM_PITCH_MIN,
    DSP_PARAM_PITCH_MAX,
    DSP_PARAM_AT_STRICT,
    DSP_PARAM_AT_TRIG,
    DSP_PARAM_AT_WAIT,
    DSP_PARAM_COMP_THRESH,
    DSP_PARAM_COMP_RATIO,
    DSP_PARAM_COMP_ATT,
    DSP_PARAM_COMP_REL,
    DSP_PARAM_COMP_MAKEUP,
    DSP_PARAM_LIM_CEIL,
    DSP_PARAM_LIM_REL,
    DSP_PARAM_EQ_YMAX,
    DSP_PARAM_EQ_YMIN,
    DSP_PARAM_EQ_XMIN,
    DSP_PARAM_EQ_XMAX,
    DSP_PARAM_TEQ_YMAX,
    DSP_PARAM_TEQ_YMIN,
    DSP_PARAM_TEQ_XMIN,
    DSP_PARAM_TEQ_XMAX,
    DSP_PARAM_AT_MIX,
    DSP_PARAM_PITCH_MIX,
    DSP_PARAM_EQ_MIX,
    DSP_PARAM_COMP_MIX,
    DSP_PARAM_TEQ_MIX,
    DSP_PARAM_LIM_MIX,
    DSP_PARAM_VIB_MIX,
    DSP_PARAM_VIB_MIN,
    DSP_PARAM_VIB_MAX,
    DSP_PARAM_VIB_RATE
} RataDspParamId;

typedef struct RataEqUiBoxes {
    RECT btn;
    RECT reset;
    RECT plot;
    RECT ymax;
    RECT ymin;
    RECT xmin;
    RECT xmax;
    RECT mix_slider;
    RECT mix_val;
} RataEqUiBoxes;

typedef enum RataLeftTab {
    TAB_INPUTS    = 0,
    TAB_APPS      = 1,
    TAB_LOOPBACKS = 2,
    TAB_BUSES     = 3,
    TAB_OUTPUTS   = 4
} RataLeftTab;

typedef struct RataWinState {
    RataAppState*      app;
    RataSurface        surf;
    RataCanvasAnim     anim;
    RataMenuState      menu;
    RataDeviceWatcher* watcher;
    RataAudioEngine*   audio;

    HFONT              f_title;
    HFONT              f_reg;
    HFONT              f_sm;
    HFONT              f_bold;

    int                w;
    int                h;
    int                mouse_x;
    int                mouse_y;

    /* Middle-mouse map panning */
    bool               panning;
    int                pan_last_x;
    int                pan_last_y;

    /* Selection & Multi-node drag */
    bool               sel_nodes[RATA_MAX_NODES];
    bool               sel_wires[RATA_MAX_WIRES];
    int                hov_wire;
    int                hov_pin_node;
    bool               hov_pin_in;
    int                hov_pin_idx;

    bool               dragging_nodes;
    float              drag_origin_wx;
    float              drag_origin_wy;
    float              drag_start_x[RATA_MAX_NODES];
    float              drag_start_y[RATA_MAX_NODES];

    /* Pin-to-pin wiring */
    bool               wiring;
    int                wire_src_node;
    bool               wire_src_is_in;
    int                wire_src_pin;

    /* Left-click marquee selection */
    bool               marquee;
    int                marq_x0, marq_y0, marq_x1, marq_y1;

    int                ctx_menu_x;
    int                ctx_menu_y;

    /* Modal input ("Set value...", "New Bus", "Rename Bus", "DSP Bound/Value") */
    RataModalMode      modal_mode;
    int                modal_bus_idx;
    int                modal_node_idx;
    int                modal_param_id;
    char               modal_title[64];
    char               modal_buf[48];
    bool               modal_select_all;
    RECT               r_modal_box;
    RECT               r_modal_input;
    RECT               r_modal_cancel;
    RECT               r_modal_ok;

    /* Docked left tabbed panel (Inputs, Apps, Loopbacks, Buses, Outputs) */
    bool               left_open;
    RataLeftTab        left_tab;
    int                tab_scroll[5];
    DWORD              last_apps_poll;
    RECT               r_bus_panel;
    RECT               r_left_close;
    RECT               r_panel_tabs[5];
    RECT               r_panel_rows[RATA_MAX_DEVICES + 4];
    int                panel_row_item[RATA_MAX_DEVICES + 4];
    int                panel_row_cnt;

    /* Drag-and-drop from left panel onto canvas */
    bool               panel_drag_pending;
    bool               panel_dragging;
    int                panel_drag_start_x;
    int                panel_drag_start_y;
    RataNodeKind       panel_drag_kind;
    char               panel_drag_name[64];
    wchar_t            panel_drag_dev_id[256];
    uint32_t           panel_drag_bus_id;

    /* Docked right sticky node DSP inspector (opened on double-click, closed on X) */
    int                insp_node_idx;
    int                insp_drag_slider; /* 0=none, 1=vol, 2=norm, 3=pitch, 4=at_strict, 5=thresh, 6=ratio, 7=makeup, 8=lim_ceil, 9..14=dry/wet mix */
    int                eq_drag_kind;     /* 0 = Corrective EQ, 1 = Tonal EQ */
    int                eq_drag_pt;       /* -1 or point index */
    int                insp_scroll;
    int                insp_max_scroll;
    RECT               r_insp_panel;
    RECT               r_insp_content;
    RECT               r_insp_close;
    RECT               r_insp_mute;
    RECT               r_insp_nd_mode;
    RECT               r_insp_nd_buf;
    RECT               r_insp_sr;
    RECT               r_insp_tuner_btn;
    RECT               r_insp_at_btn;
    RECT               r_insp_at_mode;
    RECT               r_insp_at_strict_slider;
    RECT               r_insp_at_strict_val;
    RECT               r_insp_at_key;
    RECT               r_insp_at_scale;
    RECT               r_insp_at_piano;
    RECT               r_insp_at_piano_key[12];
    RECT               r_insp_at_midi_file;
    RECT               r_insp_at_trig_slider;
    RECT               r_insp_at_trig_val;
    RECT               r_insp_at_wait_slider;
    RECT               r_insp_at_wait_val;
    RECT               r_insp_at_midi_dev;
    RECT               r_insp_at_kbd_oct_dn;
    RECT               r_insp_at_kbd_oct_up;
    RECT               r_insp_at_mix_slider;
    RECT               r_insp_at_mix_val;
    RECT               r_insp_vib_btn;
    RECT               r_insp_vib_unit;
    RECT               r_insp_vib_min;
    RECT               r_insp_vib_max;
    RECT               r_insp_vib_rate_slider;
    RECT               r_insp_vib_rate_val;
    RECT               r_insp_vib_mix_slider;
    RECT               r_insp_vib_mix_val;
    RECT               r_insp_pitch_btn;
    RECT               r_insp_pitch_val;
    RECT               r_insp_pitch_min;
    RECT               r_insp_pitch_max;
    RECT               r_insp_pitch_slider;
    RECT               r_insp_pitch_mix_slider;
    RECT               r_insp_pitch_mix_val;
    RECT               r_insp_comp_btn;
    RECT               r_insp_comp_thresh_slider;
    RECT               r_insp_comp_thresh_val;
    RECT               r_insp_comp_ratio_slider;
    RECT               r_insp_comp_ratio_val;
    RECT               r_insp_comp_att_val;
    RECT               r_insp_comp_rel_val;
    RECT               r_insp_comp_makeup_slider;
    RECT               r_insp_comp_makeup_val;
    RECT               r_insp_comp_mix_slider;
    RECT               r_insp_comp_mix_val;
    RECT               r_insp_lim_btn;
    RECT               r_insp_lim_ceil_slider;
    RECT               r_insp_lim_ceil_val;
    RECT               r_insp_lim_rel_val;
    RECT               r_insp_lim_mix_slider;
    RECT               r_insp_lim_mix_val;
    RECT               r_insp_vol_btn;
    RECT               r_insp_vol_val;
    RECT               r_insp_vol_min;
    RECT               r_insp_vol_max;
    RECT               r_insp_vol_slider;
    RECT               r_insp_norm_btn;
    RECT               r_insp_norm_val;
    RECT               r_insp_norm_min;
    RECT               r_insp_norm_max;
    RECT               r_insp_norm_slider;
    RataEqUiBoxes      eq_boxes[2];

    /* Hitboxes */
    RECT               r_tb_library;
    RECT               r_tb_min;
    RECT               r_tb_max;
    RECT               r_tb_close;
    RECT               r_sb_zoom;
    RECT               r_sb_theme;

    uint32_t*          bg_src_px;
    int                bg_src_w;
    int                bg_src_h;
    uint32_t*          bg_scaled_px;
    int                bg_scaled_w;
    int                bg_scaled_h;

    wchar_t            toast[128];
    DWORD              toast_until;
    volatile LONG      dev_enum_busy;
} RataWinState;

static float* insp_mix_ptr(RataNode* nd, int idx) {
    if (!nd) return NULL;
    switch (idx) {
        case 0: return &nd->at_mix;
        case 1: return &nd->pitch_mix;
        case 2: return &nd->eq.mix;
        case 3: return &nd->comp_mix;
        case 4: return &nd->tonal_eq.mix;
        case 5: return &nd->lim_mix;
        case 6: return &nd->vib_mix;
        default: return NULL;
    }
}

static void insp_mix_rects(const RataWinState* ws, int idx, RECT* out_sl, RECT* out_val) {
    RECT sl = {0}, vr = {0};
    switch (idx) {
        case 0: sl = ws->r_insp_at_mix_slider;     vr = ws->r_insp_at_mix_val;     break;
        case 1: sl = ws->r_insp_pitch_mix_slider;  vr = ws->r_insp_pitch_mix_val;  break;
        case 2: sl = ws->eq_boxes[0].mix_slider;   vr = ws->eq_boxes[0].mix_val;   break;
        case 3: sl = ws->r_insp_comp_mix_slider;   vr = ws->r_insp_comp_mix_val;   break;
        case 4: sl = ws->eq_boxes[1].mix_slider;   vr = ws->eq_boxes[1].mix_val;   break;
        case 5: sl = ws->r_insp_lim_mix_slider;    vr = ws->r_insp_lim_mix_val;    break;
        case 6: sl = ws->r_insp_vib_mix_slider;    vr = ws->r_insp_vib_mix_val;    break;
        default: break;
    }
    if (out_sl)  *out_sl  = sl;
    if (out_val) *out_val = vr;
}

static const char* insp_mix_title(int idx) {
    static const char* kTitles[7] = {
        "Auto-Tune Dry/Wet (%)", "Pitch Dry/Wet (%)", "Corrective EQ Dry/Wet (%)",
        "Compressor Dry/Wet (%)", "Tonal EQ Dry/Wet (%)", "Limiter Dry/Wet (%)",
        "Vibrato Dry/Wet (%)"
    };
    return (idx >= 0 && idx < 7) ? kTitles[idx] : "Dry/Wet (%)";
}

static void free_bg_images(RataWinState* ws) {
    if (!ws) return;
    free(ws->bg_src_px);    ws->bg_src_px = NULL;
    free(ws->bg_scaled_px); ws->bg_scaled_px = NULL;
    ws->bg_src_w = ws->bg_src_h = 0;
    ws->bg_scaled_w = ws->bg_scaled_h = 0;
}

static bool load_bg_image_file(RataWinState* ws, const wchar_t* path) {
    if (!ws) return false;
    free_bg_images(ws);
    if (!path || !path[0]) return false;

    HRESULT hr_co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* fac = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&fac);
    if (FAILED(hr) || !fac) {
        if (SUCCEEDED(hr_co)) CoUninitialize();
        return false;
    }

    bool ok = false;
    IWICBitmapDecoder* dec = NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ,
                                                              WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
        IWICBitmapFrameDecode* frame = NULL;
        if (SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) && frame) {
            IWICFormatConverter* conv = NULL;
            if (SUCCEEDED(IWICImagingFactory_CreateFormatConverter(fac, &conv)) && conv) {
                if (SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource*)frame,
                                                             &GUID_WICPixelFormat32bppBGRA,
                                                             WICBitmapDitherTypeNone, NULL, 0.0,
                                                             WICBitmapPaletteTypeCustom))) {
                    UINT iw = 0, ih = 0;
                    if (SUCCEEDED(IWICFormatConverter_GetSize(conv, &iw, &ih)) && iw > 0 && ih > 0 && iw <= 8192 && ih <= 8192) {
                        uint32_t* buf = (uint32_t*)malloc((size_t)iw * (size_t)ih * sizeof(uint32_t));
                        if (buf) {
                            UINT stride = iw * 4u;
                            UINT bytes  = stride * ih;
                            if (SUCCEEDED(IWICFormatConverter_CopyPixels(conv, NULL, stride, bytes, (BYTE*)buf))) {
                                ws->bg_src_px = buf;
                                ws->bg_src_w  = (int)iw;
                                ws->bg_src_h  = (int)ih;
                                ok = true;
                            } else {
                                free(buf);
                            }
                        }
                    }
                }
                IWICFormatConverter_Release(conv);
            }
            IWICBitmapFrameDecode_Release(frame);
        }
        IWICBitmapDecoder_Release(dec);
    }
    IWICImagingFactory_Release(fac);
    if (SUCCEEDED(hr_co)) CoUninitialize();
    return ok;
}

static DWORD WINAPI dev_enum_worker_proc(LPVOID param) {
    HWND hwnd = (HWND)param;
    RataDeviceList* dl = (RataDeviceList*)calloc(1, sizeof(RataDeviceList));
    if (!dl) return 0;
    rata_devices_enum(dl);
    if (!IsWindow(hwnd) || !PostMessageW(hwnd, RATA_MSG_DEV_READY, 0, (LPARAM)dl)) {
        free(dl);
    }
    return 0;
}

static void start_async_dev_enum(HWND hwnd, volatile LONG* in_flight_flag) {
    if (!hwnd || !in_flight_flag) return;
    if (InterlockedCompareExchange(in_flight_flag, 1, 0) != 0) return;
    HANDLE th = CreateThread(NULL, 0, dev_enum_worker_proc, (LPVOID)hwnd, 0, NULL);
    if (th) {
        CloseHandle(th);
    } else {
        InterlockedExchange(in_flight_flag, 0);
    }
}

static void ensure_bg_cover_cache(RataWinState* ws, int vw, int vh) {
    if (!ws || !ws->bg_src_px || ws->bg_src_w <= 0 || ws->bg_src_h <= 0 || vw <= 0 || vh <= 0) return;
    if (ws->bg_scaled_px && ws->bg_scaled_w == vw && ws->bg_scaled_h == vh) return;

    uint32_t* out = (uint32_t*)realloc(ws->bg_scaled_px, (size_t)vw * (size_t)vh * sizeof(uint32_t));
    if (!out) return;
    ws->bg_scaled_px = out;
    ws->bg_scaled_w  = vw;
    ws->bg_scaled_h  = vh;

    int* x0_lut = (int*)malloc((size_t)vw * sizeof(int));
    int* x1_lut = (int*)malloc((size_t)vw * sizeof(int));
    int* tx_lut = (int*)malloc((size_t)vw * sizeof(int));
    if (!x0_lut || !x1_lut || !tx_lut) {
        free(x0_lut); free(x1_lut); free(tx_lut);
        return;
    }

    int sw = ws->bg_src_w, sh = ws->bg_src_h;
    float sc_x = (float)vw / (float)sw;
    float sc_y = (float)vh / (float)sh;
    float sc   = (sc_x > sc_y) ? sc_x : sc_y;
    float inv_sc = 1.0f / sc;
    float ox = 0.5f * ((float)sw - (float)vw * inv_sc);
    float oy = 0.5f * ((float)sh - (float)vh * inv_sc);

    for (int x = 0; x < vw; ++x) {
        float fx = ox + ((float)x + 0.5f) * inv_sc - 0.5f;
        int ix0 = (int)floorf(fx);
        int ix1 = ix0 + 1;
        int itx = (int)((fx - (float)ix0) * 256.0f + 0.5f);
        if (ix0 < 0)   { ix0 = 0; itx = 0; }
        if (ix1 >= sw) { ix1 = sw - 1; }
        if (ix0 >= sw) { ix0 = sw - 1; itx = 0; }
        if (itx < 0) itx = 0;
        if (itx > 256) itx = 256;
        x0_lut[x] = ix0;
        x1_lut[x] = ix1;
        tx_lut[x] = itx;
    }

    const uint32_t* src = ws->bg_src_px;
    for (int y = 0; y < vh; ++y) {
        float fy = oy + ((float)y + 0.5f) * inv_sc - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        int ity = (int)((fy - (float)y0) * 256.0f + 0.5f);
        if (y0 < 0)   { y0 = 0; ity = 0; }
        if (y1 >= sh) { y1 = sh - 1; }
        if (y0 >= sh) { y0 = sh - 1; ity = 0; }
        if (ity < 0) ity = 0;
        if (ity > 256) ity = 256;
        int inv_ty = 256 - ity;

        const uint32_t* r0 = &src[y0 * sw];
        const uint32_t* r1 = &src[y1 * sw];
        uint32_t* dst = &out[y * vw];

        for (int x = 0; x < vw; ++x) {
            int ix0 = x0_lut[x], ix1 = x1_lut[x];
            int itx = tx_lut[x], inv_tx = 256 - itx;
            uint32_t w00 = (uint32_t)(inv_tx * inv_ty);
            uint32_t w10 = (uint32_t)(itx    * inv_ty);
            uint32_t w01 = (uint32_t)(inv_tx * ity);
            uint32_t w11 = (uint32_t)(itx    * ity);

            uint32_t p00 = r0[ix0], p10 = r0[ix1];
            uint32_t p01 = r1[ix0], p11 = r1[ix1];

            uint32_t ca = (w00 * ((p00 >> 24) & 0xFFu) + w10 * ((p10 >> 24) & 0xFFu) +
                           w01 * ((p01 >> 24) & 0xFFu) + w11 * ((p11 >> 24) & 0xFFu) + 32768u) >> 16;
            uint32_t cr = (w00 * ((p00 >> 16) & 0xFFu) + w10 * ((p10 >> 16) & 0xFFu) +
                           w01 * ((p01 >> 16) & 0xFFu) + w11 * ((p11 >> 16) & 0xFFu) + 32768u) >> 16;
            uint32_t cg = (w00 * ((p00 >> 8)  & 0xFFu) + w10 * ((p10 >> 8)  & 0xFFu) +
                           w01 * ((p01 >> 8)  & 0xFFu) + w11 * ((p11 >> 8)  & 0xFFu) + 32768u) >> 16;
            uint32_t cb = (w00 * ( p00        & 0xFFu) + w10 * ( p10        & 0xFFu) +
                           w01 * ( p01        & 0xFFu) + w11 * ( p11        & 0xFFu) + 32768u) >> 16;
            dst[x] = (ca << 24) | (cr << 16) | (cg << 8) | cb;
        }
    }
    free(x0_lut); free(x1_lut); free(tx_lut);
}

static void set_toast(RataWinState* ws, const wchar_t* msg, DWORD ms) {
    if (!ws || !msg) return;
    wcsncpy(ws->toast, msg, 127);
    ws->toast[127] = L'\0';
    ws->toast_until = GetTickCount() + ms;
}

static int get_active_insp_node(const RataWinState* ws) {
    if (!ws || !ws->app) return -1;
    int idx = ws->insp_node_idx;
    if (idx < 0 || idx >= RATA_MAX_NODES || !ws->app->nodes[idx].used) return -1;
    return idx;
}

static RECT get_canvas_vp(const RataWinState* ws) {
    int bottom = ws->h - RATA_SB_H;
    if (bottom < RATA_TB_H) bottom = RATA_TB_H;
    return (RECT){ 0, RATA_TB_H, ws->w, bottom };
}

static RECT norm_rect(int x0, int y0, int x1, int y1) {
    return (RECT){
        (x0 < x1) ? x0 : x1,
        (y0 < y1) ? y0 : y1,
        (x0 > x1) ? x0 : x1,
        (y0 > y1) ? y0 : y1
    };
}

static void save_window_placement(HWND hwnd, RataAppState* st) {
    if (!hwnd || !st) return;
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof(wp));
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp)) {
        st->cfg.win_max = (wp.showCmd == SW_SHOWMAXIMIZED);
        st->cfg.win_x   = wp.rcNormalPosition.left;
        st->cfg.win_y   = wp.rcNormalPosition.top;
        st->cfg.win_w   = wp.rcNormalPosition.right  - wp.rcNormalPosition.left;
        st->cfg.win_h   = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        st->cfg.win_pos_valid = true;
    }
    rata_config_clamp(&st->cfg);
    rata_config_save(st);
}

static int find_free_node_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (!st->nodes[i].used) return i;
    }
    return -1;
}

static void delete_node_and_wires(RataWinState* ws, int node_idx) {
    if (!ws || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    RataAppState* st = ws->app;
    st->nodes[node_idx].used = false;
    ws->sel_nodes[node_idx]  = false;
    if (ws->insp_node_idx == node_idx) ws->insp_node_idx = -1;
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        if (st->wires[w].used && (st->wires[w].src_node == node_idx || st->wires[w].dst_node == node_idx)) {
            st->wires[w].used = false;
            ws->sel_wires[w]  = false;
        }
    }
}

static void prune_bus_wires_on_mono(RataAppState* st, uint32_t bus_id) {
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        if ((st->nodes[wr->src_node].used && st->nodes[wr->src_node].kind == RATA_NODE_BUS &&
             st->nodes[wr->src_node].bus_id == bus_id && wr->src_pin > 0) ||
            (st->nodes[wr->dst_node].used && st->nodes[wr->dst_node].kind == RATA_NODE_BUS &&
             st->nodes[wr->dst_node].bus_id == bus_id && wr->dst_pin > 0)) {
            wr->used = false;
        }
    }
}

static void add_node_at_screen(RataWinState* ws, RataNodeKind kind, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    RataAppState* st = ws->app;
    int slot = find_free_node_slot(st);
    if (slot < 0) {
        set_toast(ws, L"Maximum number of nodes reached", 2000);
        return;
    }
    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);

    RataNode* nd = &st->nodes[slot];
    memset(nd, 0, sizeof(*nd));
    nd->used   = true;
    nd->kind   = kind;
    nd->w      = 168.0f;
    nd->h      = 68.0f;
    nd->x      = wx - 0.5f * nd->w;
    nd->y      = wy - 0.5f * nd->h;
    nd->bus_id = bus_id;
    rata_node_init_dsp_defaults(nd);
    snprintf(nd->name, sizeof(nd->name), "%s", (name && name[0]) ? name : "Node");
    if (dev_id && dev_id[0]) wcsncpy(nd->dev_id, dev_id, 255);

    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    ws->sel_nodes[slot] = true;
    rata_audio_sync(ws->audio);
    rata_config_save(st);
}

static void open_modal(RataWinState* ws, RataModalMode mode, int bus_idx, const char* init_txt) {
    ws->modal_mode       = mode;
    ws->modal_bus_idx    = bus_idx;
    ws->modal_select_all = true;
    snprintf(ws->modal_buf, sizeof(ws->modal_buf), "%s", init_txt ? init_txt : "");
}

static double round_half_up_val(double v, int decimals) {
    double sc = 1.0;
    for (int i = 0; i < decimals; ++i) sc *= 10.0;
    double r = (v >= 0.0) ? floor(v * sc + 0.5) : ceil(v * sc - 0.5);
    if (r == 0.0) return 0.0;
    return r / sc;
}

static void open_dsp_modal(RataWinState* ws, int node_idx, int param_id, const char* title, float init_val, int decimals) {
    char buf[32];
    double rv = round_half_up_val((double)init_val, decimals);
    if (decimals <= 0)      snprintf(buf, sizeof(buf), "%.0f", rv);
    else if (decimals == 1) snprintf(buf, sizeof(buf), "%.1f", rv);
    else                    snprintf(buf, sizeof(buf), "%.2f", rv);
    ws->modal_node_idx = node_idx;
    ws->modal_param_id = param_id;
    snprintf(ws->modal_title, sizeof(ws->modal_title), "%s", title ? title : "Set value");
    open_modal(ws, MODAL_DSP_VAL, -1, buf);
}

static void commit_modal(HWND hwnd, RataWinState* ws) {
    if (ws->modal_mode == MODAL_NONE) return;
    RataAppState* st = ws->app;

    if (ws->modal_mode == MODAL_ZOOM) {
        float pct = (float)atof(ws->modal_buf);
        if (pct >= 1.0f) {
            if (pct < RATA_ZOOM_MIN * 100.0f) pct = RATA_ZOOM_MIN * 100.0f;
            if (pct > RATA_ZOOM_MAX * 100.0f) pct = RATA_ZOOM_MAX * 100.0f;
            rata_canvas_animate_to(&st->cfg, &ws->anim, pct / 100.0f, st->cfg.pan_x, st->cfg.pan_y);
            wchar_t msg[64];
            swprintf(msg, 64, L"Zoom: %d%%", (int)roundf(pct));
            set_toast(ws, msg, 1400);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_BG_OPACITY) {
        if (ws->modal_buf[0]) {
            float pct = (float)atof(ws->modal_buf);
            if (pct < 0.0f)   pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            st->cfg.bg_opacity = pct / 100.0f;
            wchar_t msg[64];
            swprintf(msg, 64, L"Background opacity: %d%%", (int)roundf(pct));
            set_toast(ws, msg, 1500);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_NEW_BUS) {
        char name[48];
        snprintf(name, sizeof(name), "%s", ws->modal_buf);
        size_t l = strlen(name);
        while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
        if (name[0]) {
            int slot = -1;
            for (int i = 1; i < RATA_MAX_BUSES; ++i) {
                if (!st->buses[i].used) { slot = i; break; }
            }
            if (slot < 0) {
                set_toast(ws, L"Maximum number of buses reached", 2200);
            } else {
                RataBus* b = &st->buses[slot];
                memset(b, 0, sizeof(*b));
                b->used       = true;
                b->id         = st->next_bus_id++;
                b->routing    = RATA_ROUTING_STEREO;
                b->registered = false;
                snprintf(b->name, sizeof(b->name), "%s", name);
                add_node_at_screen(ws, RATA_NODE_BUS, b->name, NULL, b->id, ws->ctx_menu_x, ws->ctx_menu_y);
                set_toast(ws, L"Bus created \u2014 right-click in Buses panel to register", 2400);
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        int idx = ws->modal_bus_idx;
        if (idx >= 1 && idx < RATA_MAX_BUSES && st->buses[idx].used) {
            RataBus* b = &st->buses[idx];
            char new_name[48];
            snprintf(new_name, sizeof(new_name), "%s", ws->modal_buf);
            size_t l = strlen(new_name);
            while (l > 0 && new_name[l - 1] == ' ') new_name[--l] = '\0';
            if (new_name[0] && strcmp(new_name, b->name) != 0) {
                bool ok = true;
                if (b->registered) {
                    ok = rata_asio_rename_bus(hwnd, b->id, b->name, new_name);
                }
                if (ok) {
                    snprintf(b->name, sizeof(b->name), "%s", new_name);
                    for (int n = 0; n < RATA_MAX_NODES; ++n) {
                        if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == b->id) {
                            snprintf(st->nodes[n].name, sizeof(st->nodes[n].name), "%s", new_name);
                        }
                    }
                    rata_asio_sync_registry(st);
                    rata_config_save(st);
                    set_toast(ws, L"Bus renamed", 1600);
                } else {
                    set_toast(ws, L"Rename cancelled or missing permissions", 2400);
                }
            }
        }
    } else if (ws->modal_mode == MODAL_DSP_VAL) {
        int ni = ws->modal_node_idx;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && ws->modal_buf[0]) {
            RataNode* nd = &st->nodes[ni];
            float val = (float)atof(ws->modal_buf);
            switch (ws->modal_param_id) {
                case DSP_PARAM_GAIN_VAL:
                    nd->vol_on = true;
                    if (val < nd->gain_min_db) nd->gain_min_db = val;
                    if (val > nd->gain_max_db) nd->gain_max_db = val;
                    nd->gain_db = val;
                    break;
                case DSP_PARAM_GAIN_MIN:
                    if (val >= nd->gain_max_db - 1.0f) val = nd->gain_max_db - 1.0f;
                    nd->gain_min_db = val;
                    if (nd->gain_db < val) nd->gain_db = val;
                    break;
                case DSP_PARAM_GAIN_MAX:
                    if (val <= nd->gain_min_db + 1.0f) val = nd->gain_min_db + 1.0f;
                    nd->gain_max_db = val;
                    if (nd->gain_db > val) nd->gain_db = val;
                    break;
                case DSP_PARAM_NORM_VAL:
                    if (val > 0.0f) val = 0.0f;
                    if (val < nd->norm_min_db) nd->norm_min_db = val;
                    if (val > nd->norm_max_db) nd->norm_max_db = val;
                    nd->norm_target_db = val;
                    break;
                case DSP_PARAM_NORM_MIN:
                    if (val >= nd->norm_max_db - 1.0f) val = nd->norm_max_db - 1.0f;
                    nd->norm_min_db = val;
                    if (nd->norm_target_db < val) nd->norm_target_db = val;
                    break;
                case DSP_PARAM_NORM_MAX:
                    if (val > 0.0f) val = 0.0f;
                    if (val <= nd->norm_min_db + 1.0f) val = nd->norm_min_db + 1.0f;
                    nd->norm_max_db = val;
                    if (nd->norm_target_db > val) nd->norm_target_db = val;
                    break;
                case DSP_PARAM_PITCH_VAL:
                    if (val < -48.0f) val = -48.0f;
                    if (val >  48.0f) val =  48.0f;
                    val = (float)round_half_up_val((double)val, 2);
                    if (val < nd->pitch_min_st) nd->pitch_min_st = val;
                    if (val > nd->pitch_max_st) nd->pitch_max_st = val;
                    nd->pitch_st = val;
                    break;
                case DSP_PARAM_PITCH_MIN:
                    if (val < -48.0f) val = -48.0f;
                    if (val >  47.5f) val =  47.5f;
                    if (val >= nd->pitch_max_st - 0.5f) val = nd->pitch_max_st - 0.5f;
                    nd->pitch_min_st = val;
                    if (nd->pitch_st < val) nd->pitch_st = val;
                    break;
                case DSP_PARAM_PITCH_MAX:
                    if (val >  48.0f) val =  48.0f;
                    if (val < -47.5f) val = -47.5f;
                    if (val <= nd->pitch_min_st + 0.5f) val = nd->pitch_min_st + 0.5f;
                    nd->pitch_max_st = val;
                    if (nd->pitch_st > val) nd->pitch_st = val;
                    break;
                case DSP_PARAM_AT_STRICT:
                    if (val < 0.0f) val = 0.0f;
                    if (val > 100.0f) val = 100.0f;
                    nd->at_strictness = val / 100.0f;
                    break;
                case DSP_PARAM_AT_TRIG:
                    if (val < -60.0f) val = -60.0f;
                    if (val >   0.0f) val =   0.0f;
                    nd->at_midi_trig_db = val;
                    break;
                case DSP_PARAM_AT_WAIT:
                    if (val < 0.05f) val = 0.05f;
                    if (val > 5.00f) val = 5.00f;
                    nd->at_midi_wait_s = val;
                    break;
                case DSP_PARAM_COMP_THRESH:
                    if (val < -60.0f) val = -60.0f;
                    if (val > 0.0f) val = 0.0f;
                    nd->comp_thresh_db = val;
                    break;
                case DSP_PARAM_COMP_RATIO:
                    if (val < 1.0f) val = 1.0f;
                    if (val > 20.0f) val = 20.0f;
                    nd->comp_ratio = val;
                    break;
                case DSP_PARAM_COMP_ATT:
                    if (val < 0.2f) val = 0.2f;
                    if (val > 200.0f) val = 200.0f;
                    nd->comp_attack_ms = val;
                    break;
                case DSP_PARAM_COMP_REL:
                    if (val < 5.0f) val = 5.0f;
                    if (val > 2000.0f) val = 2000.0f;
                    nd->comp_release_ms = val;
                    break;
                case DSP_PARAM_COMP_MAKEUP:
                    if (val < -24.0f) val = -24.0f;
                    if (val > 24.0f) val = 24.0f;
                    nd->comp_makeup_db = val;
                    break;
                case DSP_PARAM_LIM_CEIL:
                    if (val < -24.0f) val = -24.0f;
                    if (val > 0.0f) val = 0.0f;
                    nd->lim_ceiling_db = val;
                    break;
                case DSP_PARAM_LIM_REL:
                    if (val < 2.0f) val = 2.0f;
                    if (val > 1000.0f) val = 1000.0f;
                    nd->lim_release_ms = val;
                    break;
                case DSP_PARAM_EQ_YMAX: case DSP_PARAM_TEQ_YMAX: {
                    RataEqCurve* ec = (ws->modal_param_id == DSP_PARAM_TEQ_YMAX) ? &nd->tonal_eq : &nd->eq;
                    if (val < ec->y_min + 2.0f) val = ec->y_min + 2.0f;
                    ec->y_max = val;
                    break;
                }
                case DSP_PARAM_EQ_YMIN: case DSP_PARAM_TEQ_YMIN: {
                    RataEqCurve* ec = (ws->modal_param_id == DSP_PARAM_TEQ_YMIN) ? &nd->tonal_eq : &nd->eq;
                    if (val > ec->y_max - 2.0f) val = ec->y_max - 2.0f;
                    ec->y_min = val;
                    break;
                }
                case DSP_PARAM_EQ_XMIN: case DSP_PARAM_TEQ_XMIN: {
                    RataEqCurve* ec = (ws->modal_param_id == DSP_PARAM_TEQ_XMIN) ? &nd->tonal_eq : &nd->eq;
                    if (val < 5.0f) val = 5.0f;
                    if (val > ec->x_max - 20.0f) val = ec->x_max - 20.0f;
                    ec->x_min = val;
                    break;
                }
                case DSP_PARAM_EQ_XMAX: case DSP_PARAM_TEQ_XMAX: {
                    RataEqCurve* ec = (ws->modal_param_id == DSP_PARAM_TEQ_XMAX) ? &nd->tonal_eq : &nd->eq;
                    if (val > 23000.0f) val = 23000.0f;
                    if (val < ec->x_min + 20.0f) val = ec->x_min + 20.0f;
                    ec->x_max = val;
                    break;
                }
                case DSP_PARAM_AT_MIX:   case DSP_PARAM_PITCH_MIX: case DSP_PARAM_EQ_MIX:
                case DSP_PARAM_COMP_MIX: case DSP_PARAM_TEQ_MIX:   case DSP_PARAM_LIM_MIX:
                case DSP_PARAM_VIB_MIX: {
                    int midx = ws->modal_param_id - DSP_PARAM_AT_MIX;
                    float* mp = insp_mix_ptr(nd, midx);
                    if (mp) {
                        if (val < 0.0f) val = 0.0f;
                        if (val > 100.0f) val = 100.0f;
                        *mp = val / 100.0f;
                    }
                    break;
                }
                case DSP_PARAM_VIB_MIN:
                    if (val < -24.0f) val = -24.0f;
                    if (val >  24.0f) val =  24.0f;
                    val = (float)round_half_up_val((double)val, 2);
                    nd->vib_min_st = val;
                    if (nd->vib_max_st < val) nd->vib_max_st = val;
                    break;
                case DSP_PARAM_VIB_MAX:
                    if (val < -24.0f) val = -24.0f;
                    if (val >  24.0f) val =  24.0f;
                    val = (float)round_half_up_val((double)val, 2);
                    nd->vib_max_st = val;
                    if (nd->vib_min_st > val) nd->vib_min_st = val;
                    break;
                case DSP_PARAM_VIB_RATE:
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        if (val < 20.0f)  val = 20.0f;
                        if (val > 300.0f) val = 300.0f;
                        nd->vib_rate_bpm = val;
                    } else {
                        if (val < 20.0f)   val = 20.0f;
                        if (val > 5000.0f) val = 5000.0f;
                        nd->vib_rate_ms = val;
                    }
                    break;
                default: break;
            }
            rata_audio_sync(ws->audio);
            rata_config_save(st);
        }
    }

    ws->modal_mode = MODAL_NONE;
}

static void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx) {
    RataAppState* st = ws->app;
    RataViewConfig* cfg = &st->cfg;

    switch (res.action) {
        case RATA_ACT_ZOOM_20:  case RATA_ACT_ZOOM_40:  case RATA_ACT_ZOOM_60:
        case RATA_ACT_ZOOM_80:  case RATA_ACT_ZOOM_100: case RATA_ACT_ZOOM_120:
        case RATA_ACT_ZOOM_140: case RATA_ACT_ZOOM_160: case RATA_ACT_ZOOM_180:
        case RATA_ACT_ZOOM_200: {
            int pct = ((int)(res.action - RATA_ACT_ZOOM_20) + 1) * 20;
            rata_canvas_animate_to(cfg, &ws->anim, (float)pct / 100.0f, cfg->pan_x, cfg->pan_y);
            wchar_t msg[48];
            swprintf(msg, 48, L"Zoom: %d%%", pct);
            set_toast(ws, msg, 1200);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_ZOOM_SET_VALUE: {
            char init[16];
            snprintf(init, sizeof(init), "%d", (int)roundf(cfg->zoom * 100.0f));
            open_modal(ws, MODAL_ZOOM, -1, init);
            break;
        }
        case RATA_ACT_LOCATE_CENTER:
        case RATA_ACT_LOCATE_LEFT:
        case RATA_ACT_LOCATE_RIGHT:
        case RATA_ACT_LOCATE_TOP:
        case RATA_ACT_LOCATE_BOTTOM: {
            RataLocateTarget tgt = RATA_LOCATE_CENTER;
            if (res.action == RATA_ACT_LOCATE_LEFT)        tgt = RATA_LOCATE_LEFT;
            else if (res.action == RATA_ACT_LOCATE_RIGHT)  tgt = RATA_LOCATE_RIGHT;
            else if (res.action == RATA_ACT_LOCATE_TOP)    tgt = RATA_LOCATE_TOP;
            else if (res.action == RATA_ACT_LOCATE_BOTTOM) tgt = RATA_LOCATE_BOTTOM;
            if (!rata_canvas_locate(cfg, &ws->anim, st->nodes, RATA_MAX_NODES, tgt)) {
                set_toast(ws, L"No nodes on map \u2014 centering origin (0, 0)", 2200);
            }
            rata_config_save(st);
            break;
        }
        case RATA_ACT_VIEW_DOTS:
            cfg->show_dots = !cfg->show_dots;
            rata_config_save(st);
            break;
        case RATA_ACT_VIEW_GRID:
            cfg->show_grid = !cfg->show_grid;
            rata_config_save(st);
            break;
        case RATA_ACT_ADD_INPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_inputs) {
                add_node_at_screen(ws, RATA_NODE_INPUT, st->devs.inputs[i].name, st->devs.inputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_APP: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_apps) {
                wchar_t dev_key[256];
                swprintf(dev_key, 256, L"APP:%ls", st->devs.apps[i].exe);
                add_node_at_screen(ws, RATA_NODE_APP, st->devs.apps[i].name, dev_key, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_LOOPBACK_SYS:
            add_node_at_screen(ws, RATA_NODE_LOOPBACK, "System Loopback", L"SYSTEM_LOOPBACK", 0, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_ADD_LOOPBACK_DEV: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                char nm[64];
                snprintf(nm, sizeof(nm), "LB: %s", st->devs.outputs[i].name);
                add_node_at_screen(ws, RATA_NODE_LOOPBACK, nm, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS: {
            int bi = (int)res.param;
            if (bi >= 0 && bi < RATA_MAX_BUSES && st->buses[bi].used) {
                add_node_at_screen(ws, RATA_NODE_BUS, st->buses[bi].name, NULL, st->buses[bi].id, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS_NEW: {
            char def_name[32];
            snprintf(def_name, sizeof(def_name), "RATA App %u", (unsigned)st->next_bus_id);
            open_modal(ws, MODAL_NEW_BUS, -1, def_name);
            break;
        }
        case RATA_ACT_ADD_OUTPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                add_node_at_screen(ws, RATA_NODE_OUTPUT, st->devs.outputs[i].name, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_BUS_ROUTING_STEREO:
        case RATA_ACT_BUS_ROUTING_MONO:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                st->buses[target_idx].routing = (res.action == RATA_ACT_BUS_ROUTING_MONO) ? RATA_ROUTING_MONO : RATA_ROUTING_STEREO;
                if (st->buses[target_idx].routing == RATA_ROUTING_MONO) {
                    prune_bus_wires_on_mono(st, st->buses[target_idx].id);
                }
                set_toast(ws, st->buses[target_idx].routing == RATA_ROUTING_MONO ? L"Bus routing: Mono" : L"Bus routing: Stereo", 1500);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_REGISTER:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                if (rata_asio_register_bus(hwnd, &st->buses[target_idx])) {
                    st->buses[target_idx].registered = true;
                    set_toast(ws, L"Bus registered in Windows ASIO", 1800);
                } else {
                    set_toast(ws, L"Registration requires Administrator approval", 2400);
                }
                rata_asio_sync_registry(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_UNREGISTER:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                if (rata_asio_unregister_bus(hwnd, &st->buses[target_idx])) {
                    st->buses[target_idx].registered = false;
                    set_toast(ws, L"Bus unregistered (kept in Buses list)", 2000);
                } else {
                    set_toast(ws, L"Could not unregister bus (permissions)", 2400);
                }
                rata_asio_sync_registry(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_RENAME:
            if (target_idx >= 1 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                open_modal(ws, MODAL_RENAME_BUS, target_idx, st->buses[target_idx].name);
            }
            break;
        case RATA_ACT_BUS_DELETE:
            if (target_idx >= 1 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                RataBus* b = &st->buses[target_idx];
                if (b->registered && !rata_asio_unregister_bus(hwnd, b)) {
                    set_toast(ws, L"Could not unregister bus before deleting", 2400);
                    break;
                }
                uint32_t bid = b->id;
                for (int n = 0; n < RATA_MAX_NODES; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == bid) {
                        delete_node_and_wires(ws, n);
                    }
                }
                memset(b, 0, sizeof(*b));
                set_toast(ws, L"Bus deleted", 1600);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_WIRE_MUTE:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                st->wires[target_idx].muted = !st->wires[target_idx].muted;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_WIRE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                st->wires[target_idx].used = false;
                ws->sel_wires[target_idx]  = false;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_NODE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                delete_node_and_wires(ws, target_idx);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SEL_ORG_CENTER:
        case RATA_ACT_SEL_ORG_LEFT:
        case RATA_ACT_SEL_ORG_RIGHT:
        case RATA_ACT_SEL_ORG_TOP:
        case RATA_ACT_SEL_ORG_BOTTOM: {
            RataLocateTarget dir = RATA_LOCATE_CENTER;
            if (res.action == RATA_ACT_SEL_ORG_LEFT)        dir = RATA_LOCATE_LEFT;
            else if (res.action == RATA_ACT_SEL_ORG_RIGHT)  dir = RATA_LOCATE_RIGHT;
            else if (res.action == RATA_ACT_SEL_ORG_TOP)    dir = RATA_LOCATE_TOP;
            else if (res.action == RATA_ACT_SEL_ORG_BOTTOM) dir = RATA_LOCATE_BOTTOM;
            if (rata_canvas_organize_selected(st, ws->sel_nodes, dir)) {
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_SEL_MUTE: {
            bool any_unmuted = false;
            for (int i = 0; i < RATA_MAX_NODES; ++i) {
                if (st->nodes[i].used && ws->sel_nodes[i] && !st->nodes[i].muted) any_unmuted = true;
            }
            for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                if (st->wires[w].used && ws->sel_wires[w] && !st->wires[w].muted) any_unmuted = true;
            }
            for (int i = 0; i < RATA_MAX_NODES; ++i) {
                if (st->nodes[i].used && ws->sel_nodes[i]) st->nodes[i].muted = any_unmuted;
            }
            for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                if (st->wires[w].used && ws->sel_wires[w]) st->wires[w].muted = any_unmuted;
            }
            rata_audio_sync(ws->audio);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_SEL_DELETE: {
            for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                if (st->wires[w].used && ws->sel_wires[w]) {
                    st->wires[w].used = false;
                    ws->sel_wires[w]  = false;
                }
            }
            for (int i = 0; i < RATA_MAX_NODES; ++i) {
                if (st->nodes[i].used && ws->sel_nodes[i]) {
                    delete_node_and_wires(ws, i);
                }
            }
            rata_audio_sync(ws->audio);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_AT_MODE_CHROMATIC:
        case RATA_ACT_AT_MODE_SCALE:
        case RATA_ACT_AT_MODE_MIDI_FILE:
        case RATA_ACT_AT_MODE_MIDI_IN:
        case RATA_ACT_AT_MODE_KEYBOARD: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                RataAtMode nm = RATA_AT_CHROMATIC;
                if (res.action == RATA_ACT_AT_MODE_SCALE)     nm = RATA_AT_SCALE;
                else if (res.action == RATA_ACT_AT_MODE_MIDI_FILE) nm = RATA_AT_MIDI_FILE;
                else if (res.action == RATA_ACT_AT_MODE_MIDI_IN)   nm = RATA_AT_MIDI_IN;
                else if (res.action == RATA_ACT_AT_MODE_KEYBOARD)  nm = RATA_AT_KEYBOARD;
                if (st->nodes[ni].at_mode == RATA_AT_KEYBOARD && nm != RATA_AT_KEYBOARD) {
                    rata_audio_clear_kbd_notes(ws->audio);
                }
                st->nodes[ni].at_mode = nm;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_MIDI_IN_DEV: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                if (res.param < 0) {
                    st->nodes[ni].at_midi_in_name[0] = '\0';
                } else {
                    RataMidiInputInfo devs[RATA_MAX_MIDI_IN];
                    int n = rata_midi_enum_inputs(devs, RATA_MAX_MIDI_IN);
                    for (int k = 0; k < n; ++k) {
                        if (devs[k].id == (int)res.param) {
                            snprintf(st->nodes[ni].at_midi_in_name, sizeof(st->nodes[ni].at_midi_in_name), "%s", devs[k].name);
                            break;
                        }
                    }
                }
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_KEY: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                int k = (int)res.param % 12;
                if (k < 0) k += 12;
                st->nodes[ni].at_key = k;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_SCALE: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                int sc = (int)res.param;
                if (sc >= 0 && sc < RATA_SCALE_COUNT) {
                    st->nodes[ni].at_scale = (RataAtScale)sc;
                    rata_audio_sync(ws->audio);
                    rata_config_save(st);
                }
            }
            break;
        }
        case RATA_ACT_BG_CHANGE: {
            wchar_t fbuf[260] = L"";
            if (st->cfg.bg_image_path[0]) wcsncpy(fbuf, st->cfg.bg_image_path, 259);
            OPENFILENAMEW ofn;
            memset(&ofn, 0, sizeof(ofn));
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner   = hwnd;
            ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile   = fbuf;
            ofn.nMaxFile    = 260;
            ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                if (load_bg_image_file(ws, fbuf)) {
                    wcsncpy(st->cfg.bg_image_path, fbuf, 259);
                    st->cfg.bg_image_path[259] = L'\0';
                    set_toast(ws, L"Background image updated", 1800);
                    rata_config_save(st);
                } else {
                    set_toast(ws, L"Could not load image file", 2200);
                }
            }
            break;
        }
        case RATA_ACT_BG_REMOVE:
            st->cfg.bg_image_path[0] = L'\0';
            free_bg_images(ws);
            set_toast(ws, L"Background image removed", 1600);
            rata_config_save(st);
            break;
        case RATA_ACT_BG_OP_10:  case RATA_ACT_BG_OP_20:  case RATA_ACT_BG_OP_30:
        case RATA_ACT_BG_OP_40:  case RATA_ACT_BG_OP_50:  case RATA_ACT_BG_OP_60:
        case RATA_ACT_BG_OP_70:  case RATA_ACT_BG_OP_80:  case RATA_ACT_BG_OP_90:
        case RATA_ACT_BG_OP_100: {
            int pct = (int)res.param;
            st->cfg.bg_opacity = (float)pct / 100.0f;
            wchar_t msg[64];
            swprintf(msg, 64, L"Background opacity: %d%%", pct);
            set_toast(ws, msg, 1500);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_BG_OP_SET: {
            char init[16];
            snprintf(init, sizeof(init), "%d", (int)round_half_up_val((double)st->cfg.bg_opacity * 100.0, 0));
            open_modal(ws, MODAL_BG_OPACITY, -1, init);
            break;
        }
        case RATA_ACT_SR_AUTO:  case RATA_ACT_SR_44100: case RATA_ACT_SR_48000:
        case RATA_ACT_SR_88200: case RATA_ACT_SR_96000: {
            cfg->sample_rate = (uint32_t)res.param;
            wchar_t msg[64];
            if (cfg->sample_rate == 0u) swprintf(msg, 64, L"Sample Rate: Auto (Follow Host)");
            else                        swprintf(msg, 64, L"Sample Rate: %u Hz", (unsigned)cfg->sample_rate);
            set_toast(ws, msg, 1600);
            rata_audio_sync(ws->audio);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_NODE_MODE_SHARED:
        case RATA_ACT_NODE_MODE_EXCLUSIVE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].audio_mode = (res.action == RATA_ACT_NODE_MODE_EXCLUSIVE)
                                                 ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
                set_toast(ws, (res.action == RATA_ACT_NODE_MODE_EXCLUSIVE) ? L"Node Mode: Exclusive" : L"Node Mode: Shared", 1400);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_NODE_BUF_32:   case RATA_ACT_NODE_BUF_64:  case RATA_ACT_NODE_BUF_128:
        case RATA_ACT_NODE_BUF_256:  case RATA_ACT_NODE_BUF_512: case RATA_ACT_NODE_BUF_1024:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].buf_samples = (uint32_t)res.param;
                wchar_t msg[64];
                swprintf(msg, 64, L"Node Buffer: %u samples", (unsigned)st->nodes[target_idx].buf_samples);
                set_toast(ws, msg, 1400);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        default:
            break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void draw_tb_logo(RataSurface* s, int dx, int dy) {
    if (!s || !s->px) return;
    for (int sy = 0; sy < RATA_TB_LOGO_SIZE; ++sy) {
        int py = dy + sy;
        if (py < 0 || py >= s->h) continue;
        for (int sx = 0; sx < RATA_TB_LOGO_SIZE; ++sx) {
            int px = dx + sx;
            if (px < 0 || px >= s->w) continue;
            uint32_t c = kRataTbLogoARGB[sy * RATA_TB_LOGO_SIZE + sx];
            uint32_t a = (c >> 24) & 0xFFu;
            if (a == 0) continue;
            COLORREF col = RGB((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu);
            rata_blend_px(s, px, py, col, (float)a / 255.0f);
        }
    }
}

static int measure_text_w(HDC hdc, HFONT f, const wchar_t* s) {
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, s, (int)wcslen(s), &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

static void render_titlebar(RataWinState* ws, HWND hwnd, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    RECT tb = { 0, 0, ws->w, RATA_TB_H };
    rata_fill_rect(s, tb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H - 1, ws->w, RATA_TB_H }, th->border, 0.9f);

    draw_tb_logo(s, 10, (RATA_TB_H - RATA_TB_LOGO_SIZE) / 2);

    const wchar_t* ltxt = ws->left_open ? L"Library: Shown" : L"Library: Hidden";
    int w_lib = measure_text_w(s->hdc, ws->f_sm, ltxt) + 16;

    int cur_x = 94;
    ws->r_tb_library = (RECT){ cur_x, 5, cur_x + w_lib, RATA_TB_H - 6 };

    bool h_lib = PtInRect(&ws->r_tb_library, mpt);
    if (h_lib || ws->left_open) {
        rata_fill_round_rect(s, ws->r_tb_library, 5.0f, th->accent_soft, th->accent, h_lib ? 0.45f : 0.20f);
    }

    /* Right: Min / Max / Close */
    int bw = 38;
    ws->r_tb_close = (RECT){ ws->w - bw,     0, ws->w,          RATA_TB_H - 1 };
    ws->r_tb_max   = (RECT){ ws->w - bw * 2, 0, ws->w - bw,     RATA_TB_H - 1 };
    ws->r_tb_min   = (RECT){ ws->w - bw * 3, 0, ws->w - bw * 2, RATA_TB_H - 1 };

    bool h_min   = PtInRect(&ws->r_tb_min,   mpt);
    bool h_max   = PtInRect(&ws->r_tb_max,   mpt);
    bool h_close = PtInRect(&ws->r_tb_close, mpt);

    if (h_min)   rata_fill_rect(s, ws->r_tb_min,   th->bg_hover, 1.0f);
    if (h_max)   rata_fill_rect(s, ws->r_tb_max,   th->bg_hover, 1.0f);
    if (h_close) rata_fill_rect(s, ws->r_tb_close, th->danger,   1.0f);

    rata_draw_svg_icon(s, RATA_ICON_MINIMIZE, ws->r_tb_min, 14.0f,
                       h_min ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, IsZoomed(hwnd) ? RATA_ICON_RESTORE : RATA_ICON_MAXIMIZE,
                       ws->r_tb_max, 13.0f, h_max ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_tb_close, 14.0f,
                       h_close ? RGB(255, 255, 255) : th->text_muted, 1.0f);

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ 40, 0, 90, RATA_TB_H }, L"RATA", th->text, ws->f_title, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_tb_library, ltxt, (h_lib || ws->left_open) ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void render_bus_panel(RataWinState* ws, const RataTheme* th) {
    if (!ws->left_open) {
        SetRectEmpty(&ws->r_bus_panel);
        SetRectEmpty(&ws->r_left_close);
        ws->panel_row_cnt = 0;
        return;
    }

    RataSurface* s = &ws->surf;
    const RataAppState* st = ws->app;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    int bus_list[RATA_MAX_BUSES];
    int n_bus = 0;
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        if (st->buses[i].used) bus_list[n_bus++] = i;
    }

    int n_in  = (int)st->devs.num_inputs;
    int n_app = (int)st->devs.num_apps;
    int n_lb  = 1 + (int)st->devs.num_outputs;
    int n_out = (int)st->devs.num_outputs;
    int total_items = 0;
    if (ws->left_tab == TAB_INPUTS)         total_items = n_in;
    else if (ws->left_tab == TAB_APPS)      total_items = n_app;
    else if (ws->left_tab == TAB_LOOPBACKS) total_items = n_lb;
    else if (ws->left_tab == TAB_BUSES)     total_items = n_bus + (n_bus < RATA_MAX_BUSES ? 1 : 0);
    else                                    total_items = n_out;

    const int px = 0;
    const int py = RATA_TB_H;
    const int pw = RATA_LEFT_W;
    const int bottom = ws->h - RATA_SB_H;
    const int hdr_h = 30;
    const int tab_h = 34;
    const int list_y0 = py + hdr_h + tab_h + 6;
    const int row_h = 28;
    int max_vis = (bottom - 8 - list_y0) / row_h;
    if (max_vis < 1) max_vis = 1;
    if (max_vis > RATA_MAX_DEVICES + 2) max_vis = RATA_MAX_DEVICES + 2;

    int vis_rows = (total_items > 0) ? total_items : 1;
    if (vis_rows > max_vis) vis_rows = max_vis;

    int max_scroll = (total_items > max_vis) ? (total_items - max_vis) : 0;
    if (ws->tab_scroll[ws->left_tab] > max_scroll) ws->tab_scroll[ws->left_tab] = max_scroll;
    if (ws->tab_scroll[ws->left_tab] < 0)          ws->tab_scroll[ws->left_tab] = 0;
    int scroll = ws->tab_scroll[ws->left_tab];

    /* Docked full-height square sidebar (flush left edge, top-to-bottom of map) */
    ws->r_bus_panel = (RECT){ px, py, px + pw, bottom };
    rata_fill_rect(s, ws->r_bus_panel, th->bg_surface, 0.96f);
    rata_fill_rect(s, (RECT){ px + pw - 1, py, px + pw, bottom }, th->border, 0.90f);

    /* Top bar: Library title + Close X button */
    ws->r_left_close = (RECT){ px + pw - 30, py + 4, px + pw - 8, py + hdr_h - 2 };
    bool h_cls = PtInRect(&ws->r_left_close, mpt);
    if (h_cls) rata_fill_round_rect(s, ws->r_left_close, 4.0f, th->bg_hover, th->border, 0.4f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_left_close, 12.0f, h_cls ? th->text : th->text_muted, 1.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, py + 2, px + pw - 36, py + hdr_h },
                   L"Library", th->text, ws->f_bold, DT_LEFT | DT_VCENTER);

    /* 5 Category tabs: Inputs, Apps, Loopbacks, Buses, Outputs */
    int tab_counts[5] = { n_in, n_app, n_lb, n_bus, n_out };
    const wchar_t* tab_names[5] = { L"Inputs", L"Apps", L"Loopbacks", L"Buses", L"Outputs" };
    int tx = px + 8;
    const int tw = 78;
    for (int t = 0; t < 5; ++t) {
        RECT tr = { tx, py + hdr_h + 2, tx + tw, py + hdr_h + tab_h - 6 };
        ws->r_panel_tabs[t] = tr;
        bool act = ((int)ws->left_tab == t);
        bool hov = PtInRect(&tr, mpt);
        if (act) {
            rata_fill_round_rect(s, tr, 5.0f, th->accent_soft, th->accent, 0.65f);
        } else if (hov) {
            rata_fill_round_rect(s, tr, 5.0f, th->bg_hover, th->border, 0.35f);
        }
        wchar_t tlbl[32];
        swprintf(tlbl, 32, L"%ls (%d)", tab_names[t], tab_counts[t]);
        GdiFlush();
        rata_draw_text(s->hdc, tr, tlbl, act ? th->accent_hi : (hov ? th->text : th->text_muted),
                       act ? ws->f_bold : ws->f_sm, DT_CENTER | DT_VCENTER);
        tx += tw + 3;
    }

    rata_fill_rect(s, (RECT){ px + 8, py + hdr_h + tab_h, px + pw - 8, py + hdr_h + tab_h + 1 }, th->border, 0.70f);

    ws->panel_row_cnt = 0;
    if (total_items == 0) {
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, list_y0, px + pw - 12, list_y0 + row_h },
                       L"No devices detected", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        GdiFlush();
        return;
    }

    int ry = list_y0;
    for (int r = 0; r < vis_rows; ++r) {
        int idx = scroll + r;
        if (idx >= total_items) break;

        RECT rr = { px + 6, ry, px + pw - (max_scroll > 0 ? 14 : 6), ry + row_h - 2 };
        int slot = ws->panel_row_cnt++;
        ws->r_panel_rows[slot]   = rr;
        ws->panel_row_item[slot] = idx;

        bool ctx_open = (ws->left_tab == TAB_BUSES && idx < n_bus && ws->menu.open &&
                         ws->menu.root_group == RATA_GRP_BUS_CTX && ws->menu.target_idx == bus_list[idx]);
        bool hov = PtInRect(&rr, mpt) || ctx_open;
        if (hov) {
            rata_fill_round_rect(s, rr, 5.0f, th->accent_soft, th->accent, 0.40f);
        }

        char label_u8[80] = "";
        wchar_t btxt[24] = L"";
        COLORREF bcol = th->text_muted;
        int inst_cnt = 0;
        COLORREF active_col = RGB(74, 222, 128);

        if (ws->left_tab == TAB_INPUTS) {
            const RataAudioDevice* d = &st->devs.inputs[idx];
            for (int n = 0; n < RATA_MAX_NODES; ++n) {
                if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_INPUT && wcscmp(st->nodes[n].dev_id, d->id) == 0) inst_cnt++;
            }
            if (inst_cnt > 0) snprintf(label_u8, sizeof(label_u8), "%s (%d)", d->name, inst_cnt);
            else              snprintf(label_u8, sizeof(label_u8), "%s", d->name);
            swprintf(btxt, 24, L"%uch", d->channels ? d->channels : 2u);
        } else if (ws->left_tab == TAB_APPS) {
            const RataOpenApp* a = &st->devs.apps[idx];
            active_col = RGB(45, 212, 191);
            wchar_t key[256];
            swprintf(key, 256, L"APP:%ls", a->exe);
            for (int n = 0; n < RATA_MAX_NODES; ++n) {
                if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_APP && _wcsicmp(st->nodes[n].dev_id, key) == 0) inst_cnt++;
            }
            if (inst_cnt > 0) snprintf(label_u8, sizeof(label_u8), "%s (%d)", a->name, inst_cnt);
            else              snprintf(label_u8, sizeof(label_u8), "%s", a->name);
            wcscpy(btxt, L"APP");
            bcol = RGB(45, 212, 191);
        } else if (ws->left_tab == TAB_LOOPBACKS) {
            active_col = RGB(56, 189, 248);
            if (idx == 0) {
                ws->panel_row_item[slot] = -1;
                for (int n = 0; n < RATA_MAX_NODES; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_LOOPBACK &&
                        (st->nodes[n].dev_id[0] == L'\0' || wcscmp(st->nodes[n].dev_id, L"SYSTEM_LOOPBACK") == 0)) {
                        inst_cnt++;
                    }
                }
                if (inst_cnt > 0) snprintf(label_u8, sizeof(label_u8), "System Loopback (%d)", inst_cnt);
                else              snprintf(label_u8, sizeof(label_u8), "System Loopback");
                wcscpy(btxt, L"ALL");
                bcol = RGB(56, 189, 248);
            } else {
                int di = idx - 1;
                const RataAudioDevice* d = &st->devs.outputs[di];
                ws->panel_row_item[slot] = di;
                for (int n = 0; n < RATA_MAX_NODES; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_LOOPBACK && wcscmp(st->nodes[n].dev_id, d->id) == 0) inst_cnt++;
                }
                if (inst_cnt > 0) snprintf(label_u8, sizeof(label_u8), "%s (%d)", d->name, inst_cnt);
                else              snprintf(label_u8, sizeof(label_u8), "%s", d->name);
                wcscpy(btxt, L"LOOP");
            }
        } else if (ws->left_tab == TAB_BUSES) {
            if (idx < n_bus) {
                int bi = bus_list[idx];
                const RataBus* b = &st->buses[bi];
                ws->panel_row_item[slot] = bi;
                active_col = th->accent_hi;
                for (int n = 0; n < RATA_MAX_NODES; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == b->id) inst_cnt++;
                }
                snprintf(label_u8, sizeof(label_u8), "%s (%d)", b->name, inst_cnt);
                swprintf(btxt, 24, L"%ls%ls", b->registered ? L"ASIO · " : L"",
                         (b->routing == RATA_ROUTING_MONO) ? L"Mono" : L"Stereo");
                if (b->registered) bcol = th->accent_hi;
            } else {
                ws->panel_row_item[slot] = -2;
                GdiFlush();
                rata_draw_text(s->hdc, (RECT){ rr.left + 10, rr.top, rr.right - 8, rr.bottom },
                               L"+ New Bus...", th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
                GdiFlush();
                ry += row_h;
                continue;
            }
        } else {
            const RataAudioDevice* d = &st->devs.outputs[idx];
            active_col = RGB(251, 146, 60);
            for (int n = 0; n < RATA_MAX_NODES; ++n) {
                if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_OUTPUT && wcscmp(st->nodes[n].dev_id, d->id) == 0) inst_cnt++;
            }
            if (inst_cnt > 0) snprintf(label_u8, sizeof(label_u8), "%s (%d)", d->name, inst_cnt);
            else              snprintf(label_u8, sizeof(label_u8), "%s", d->name);
            swprintf(btxt, 24, L"%uch", d->channels ? d->channels : 2u);
        }

        /* Status circle highlights ONLY items with >= 1 active instance on the map */
        bool on_map = (inst_cnt > 0);
        float dot_cx = (float)(rr.left + 11);
        float dot_cy = 0.5f * (float)(rr.top + rr.bottom);
        if (on_map) {
            rata_draw_circle_aa(s, dot_cx, dot_cy, 3.4f, active_col, 1.0f);
        } else {
            rata_draw_circle_aa(s, dot_cx, dot_cy, 3.0f, th->text_muted, 0.45f);
            rata_draw_circle_aa(s, dot_cx, dot_cy, 1.5f, th->bg_surface, 0.95f);
        }

        int badge_w = (ws->left_tab == TAB_BUSES) ? 84 : 50;
        RECT badge = { rr.right - badge_w, rr.top + 4, rr.right - 4, rr.bottom - 4 };
        rata_fill_round_rect(s, badge, 4.0f, th->bg_chrome, th->border, 0.7f);

        COLORREF name_col = hov ? th->accent_hi : (on_map ? th->text : th->text_soft);
        GdiFlush();
        rata_draw_text_utf8(s->hdc, (RECT){ rr.left + 20, rr.top, badge.left - 4, rr.bottom },
                            label_u8, name_col, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, badge, btxt, bcol, ws->f_sm, DT_CENTER | DT_VCENTER);
        GdiFlush();
        ry += row_h;
    }

    if (max_scroll > 0) {
        int track_h = vis_rows * row_h - 4;
        int thumb_h = (track_h * vis_rows) / total_items;
        if (thumb_h < 18) thumb_h = 18;
        int thumb_y = list_y0 + ((track_h - thumb_h) * scroll) / max_scroll;
        RECT sb = { px + pw - 9, thumb_y, px + pw - 5, thumb_y + thumb_h };
        rata_fill_round_rect(s, sb, 2.0f, th->border_strong, th->border_strong, 0.0f);
    }
}

static int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               bool active, float mix, RECT* out_slider, RECT* out_val, POINT mpt);

static int eq_x_to_px(RECT pr, float x_norm) {
    if (x_norm < 0.0f) x_norm = 0.0f;
    if (x_norm > 1.0f) x_norm = 1.0f;
    return pr.left + (int)roundf(x_norm * (float)(pr.right - pr.left - 1));
}

static int eq_y_to_py(RECT pr, const RataEqCurve* c, float y_db) {
    float span = c->y_max - c->y_min;
    if (span < 0.1f) span = 1.0f;
    float t = (y_db - c->y_min) / span;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return pr.bottom - 1 - (int)roundf(t * (float)(pr.bottom - pr.top - 1));
}

static void draw_insp_slider(RataWinState* ws, const RataTheme* th, RECT track,
                             float val, float vmin, float vmax, COLORREF fill_col) {
    RataSurface* s = &ws->surf;
    int ky = (track.top + track.bottom) / 2;
    RECT bar = { track.left, ky - 2, track.right, ky + 2 };
    rata_fill_round_rect(s, bar, 2.0f, th->bg_chrome, th->border, 0.7f);
    float span = vmax - vmin;
    float t = (span > 1e-4f) ? ((val - vmin) / span) : 0.5f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    int tw = track.right - track.left;
    int fw = (int)roundf(t * (float)tw);
    if (fw > 2) {
        RECT fr = { track.left, ky - 2, track.left + fw, ky + 2 };
        rata_fill_round_rect(s, fr, 2.0f, fill_col, fill_col, 0.0f);
    }
    int kx = track.left + fw;
    if (kx < track.left + 4)  kx = track.left + 4;
    if (kx > track.right - 4) kx = track.right - 4;
    rata_draw_circle_aa(s, (float)kx, (float)ky, 4.5f, th->text, 1.0f);
    rata_draw_circle_aa(s, (float)kx, (float)ky, 2.2f, fill_col, 1.0f);
}

static int render_eq_section(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                             int kind, const wchar_t* title, const RataEqCurve* ec) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    RataEqUiBoxes* bx = &ws->eq_boxes[kind];

    bx->btn   = (RECT){ px + 12, y, px + 144, y + 22 };
    bx->reset = (RECT){ px + pw - 68, y, px + pw - 14, y + 22 };
    rata_fill_round_rect(s, bx->btn, 5.0f,
                         ec->enabled ? th->accent : (PtInRect(&bx->btn, mpt) ? th->bg_hover : th->bg_chrome),
                         ec->enabled ? th->accent_hi : th->border, ec->enabled ? 0.0f : 0.7f);
    rata_fill_round_rect(s, bx->reset, 5.0f,
                         PtInRect(&bx->reset, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);

    GdiFlush();
    rata_draw_text(s->hdc, bx->btn, title, ec->enabled ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->reset, L"Reset", th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 28;
    int gx = px + 12;
    int gw = pw - 26;
    int plot_h = 128;

    RECT pr = { gx + 48, y, gx + gw, y + plot_h };
    bx->plot = pr;
    bx->ymax = (RECT){ gx, pr.top, gx + 44, pr.top + 18 };
    bx->ymin = (RECT){ gx, pr.bottom - 18, gx + 44, pr.bottom };
    bx->xmin = (RECT){ pr.left, pr.bottom + 4, pr.left + 56, pr.bottom + 22 };
    bx->xmax = (RECT){ pr.right - 64, pr.bottom + 4, pr.right, pr.bottom + 22 };

    rata_fill_round_rect(s, pr, 6.0f, th->bg_canvas, th->border, 0.9f);

    if (ec->y_min < 0.0f && ec->y_max > 0.0f) {
        int zy = eq_y_to_py(pr, ec, 0.0f);
        rata_fill_rect(s, (RECT){ pr.left + 1, zy, pr.right - 1, zy + 1 }, th->border_strong, 0.9f);
    }

    static const float kTickHz[8] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    float fmin = ec->x_min > 5.0f ? ec->x_min : 5.0f;
    float fmax = ec->x_max > fmin + 10.0f ? ec->x_max : (fmin + 100.0f);
    float lspan = logf(fmax / fmin);
    for (int t = 0; t < 8; ++t) {
        if (kTickHz[t] <= fmin * 1.15f || kTickHz[t] >= fmax * 0.85f) continue;
        float xn = logf(kTickHz[t] / fmin) / (lspan > 1e-5f ? lspan : 1.0f);
        int tx = eq_x_to_px(pr, xn);
        rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border, 0.45f);
    }

    int plot_w = pr.right - pr.left;
    int zy_clamp = eq_y_to_py(pr, ec, 0.0f);
    COLORREF curve_col = ec->enabled ? th->accent_hi : th->text_muted;
    int prev_x = pr.left, prev_y = eq_y_to_py(pr, ec, rata_eq_eval(ec, 0.0f));
    for (int dx = 0; dx < plot_w; ++dx) {
        float xn = (float)dx / (float)(plot_w > 1 ? plot_w - 1 : 1);
        int cur_x = pr.left + dx;
        int cur_y = eq_y_to_py(pr, ec, rata_eq_eval(ec, xn));
        int y0 = cur_y < zy_clamp ? cur_y : zy_clamp;
        int y1 = cur_y > zy_clamp ? cur_y : zy_clamp;
        if (y1 > y0 && (dx & 1) == 0) {
            rata_fill_rect(s, (RECT){ cur_x, y0, cur_x + 1, y1 }, curve_col, 0.20f);
        }
        if (dx > 0) {
            rata_draw_line_aa(s, (float)prev_x, (float)prev_y, (float)cur_x, (float)cur_y, 2.0f, curve_col, 0.95f);
        }
        prev_x = cur_x; prev_y = cur_y;
    }

    for (int k = 0; k < ec->num_pts; ++k) {
        float px_k = (float)eq_x_to_px(pr, ec->pts[k].x_norm);
        float py_k = (float)eq_y_to_py(pr, ec, ec->pts[k].y_db);
        float dx = (float)mpt.x - px_k, dy = (float)mpt.y - py_k;
        bool hov = (dx * dx + dy * dy <= 64.0f) || (ws->eq_drag_kind == kind && ws->eq_drag_pt == k);
        if (hov) {
            rata_draw_circle_aa(s, px_k, py_k, 7.0f, curve_col, 0.35f);
        }
        rata_draw_circle_aa(s, px_k, py_k, hov ? 5.0f : 4.0f, hov ? th->text : curve_col, 1.0f);
    }

    rata_fill_round_rect(s, bx->ymax, 4.0f, th->bg_chrome, PtInRect(&bx->ymax, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->ymin, 4.0f, th->bg_chrome, PtInRect(&bx->ymin, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->xmin, 4.0f, th->bg_chrome, PtInRect(&bx->xmin, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->xmax, 4.0f, th->bg_chrome, PtInRect(&bx->xmax, mpt) ? th->accent : th->border, 0.8f);

    wchar_t ey_hi[24], ey_lo[24], ex_lo[24], ex_hi[24];
    swprintf(ey_hi, 24, L"%+.0fdB", ec->y_max);
    swprintf(ey_lo, 24, L"%+.0fdB", ec->y_min);
    swprintf(ex_lo, 24, L"%.0f Hz", ec->x_min);
    if (ec->x_max >= 1000.0f) swprintf(ex_hi, 24, L"%.1f kHz", ec->x_max * 0.001f);
    else                      swprintf(ex_hi, 24, L"%.0f Hz", ec->x_max);

    GdiFlush();
    rata_draw_text(s->hdc, bx->ymax, ey_hi, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->ymin, ey_lo, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->xmin, ex_lo, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->xmax, ex_hi, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    if (ec->y_min < 0.0f && ec->y_max > 0.0f) {
        int zy = eq_y_to_py(pr, ec, 0.0f);
        if (zy > pr.top + 20 && zy < pr.bottom - 20) {
            rata_draw_text(s->hdc, (RECT){ gx, zy - 9, gx + 44, zy + 9 }, L"0 dB", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    rata_draw_text(s->hdc, (RECT){ gx, pr.bottom + 24, gx + gw, pr.bottom + 40 },
                   L"Click: add/drag  \u00B7  Dbl-click: 0dB  \u00B7  Right-click: del", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
    return render_insp_mix_row(ws, th, px, pw, pr.bottom + 45, ec->enabled, ec->mix, &bx->mix_slider, &bx->mix_val, mpt);
}

static int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               bool active, float mix, RECT* out_slider, RECT* out_val, POINT mpt) {
    RataSurface* s = &ws->surf;
    float m = mix;
    if (m < 0.0f) m = 0.0f;
    if (m > 1.0f) m = 1.0f;
    *out_slider = (RECT){ px + 70, y + 5, px + pw - 74, y + 17 };
    *out_val    = (RECT){ px + pw - 68, y + 1, px + pw - 14, y + 21 };

    rata_fill_round_rect(s, *out_val, 4.0f, th->bg_chrome,
                         PtInRect(out_val, mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, *out_slider, m * 100.0f, 0.0f, 100.0f,
                     active ? th->accent_hi : th->text_muted);

    wchar_t mbuf[16];
    swprintf(mbuf, 16, L"%.0f%%", m * 100.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 1, px + 66, y + 21 }, L"Dry/Wet", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, *out_val, mbuf, active ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    return y + 22;
}

static int draw_at_piano(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                         int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    int gx = px + 12;
    int gw = pw - 26;
    int gh = 32;
    ws->r_insp_at_piano = (RECT){ gx, y, gx + gw, y + gh };

    static const bool kIsSharp[12] = {
        false, true, false, true, false, false, true, false, true, false, true, false
    };
    static const wchar_t* kNames[12] = {
        L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
    };

    uint16_t sc_mask = (nd->at_mode == RATA_AT_SCALE) ? rata_autotune_scale_mask(nd->at_scale) : 0x0FFFu;
    uint16_t u_mask  = (nd->at_note_mask & 0x0FFFu);
    if (u_mask == 0u) u_mask = 0x0FFFu;

    for (int pc = 0; pc < 12; ++pc) {
        int x0 = gx + (pc * gw) / 12;
        int x1 = gx + ((pc + 1) * gw) / 12 - 2;
        if (x1 <= x0 + 6) x1 = x0 + 6;
        RECT kr = { x0, y, x1, y + gh };
        ws->r_insp_at_piano_key[pc] = kr;

        bool in_scale = true;
        if (nd->at_mode == RATA_AT_SCALE) {
            int deg = ((pc - nd->at_key) % 12 + 12) % 12;
            in_scale = ((sc_mask & (1u << deg)) != 0u);
        }
        bool enabled = in_scale && ((u_mask & (1u << pc)) != 0u);
        bool sharp   = kIsSharp[pc];
        bool hov     = in_scale && PtInRect(&kr, mpt);

        COLORREF fill, bdr;
        if (!in_scale) {
            fill = sharp ? th->bg_chrome : th->bg_canvas;
            bdr  = th->border;
        } else if (enabled) {
            if (sharp) {
                fill = nd->at_on ? (hov ? th->accent : th->bg_input) : (hov ? th->bg_hover : th->bg_chrome);
            } else {
                fill = nd->at_on ? (hov ? th->accent_hi : th->accent_soft) : (hov ? th->bg_hover : th->bg_surface);
            }
            bdr = nd->at_on ? th->accent : th->border_strong;
        } else {
            fill = sharp ? th->bg_chrome : th->bg_canvas;
            bdr  = hov ? th->accent : th->border;
        }
        rata_fill_round_rect(s, kr, 3.0f, fill, bdr, enabled && nd->at_on ? 1.0f : 0.7f);
    }

    GdiFlush();
    for (int pc = 0; pc < 12; ++pc) {
        bool in_scale = true;
        if (nd->at_mode == RATA_AT_SCALE) {
            int deg = ((pc - nd->at_key) % 12 + 12) % 12;
            in_scale = ((sc_mask & (1u << deg)) != 0u);
        }
        if (!in_scale) continue;
        bool enabled = ((u_mask & (1u << pc)) != 0u);
        bool hov = PtInRect(&ws->r_insp_at_piano_key[pc], mpt);
        COLORREF tcol = enabled
            ? (nd->at_on ? ((hov && kIsSharp[pc]) ? th->accent_text : th->accent_hi) : th->text_soft)
            : th->text_muted;
        rata_draw_text(s->hdc, ws->r_insp_at_piano_key[pc], kNames[pc], tcol, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    GdiFlush();
    return y + gh;
}

static void draw_insp_sep(RataSurface* s, const RataTheme* th, int px, int pw, int y) {
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
}

static void render_node_inspector(RataWinState* ws, const RataTheme* th) {
    int idx = get_active_insp_node(ws);
    if (idx < 0 || ws->w < 500) {
        SetRectEmpty(&ws->r_insp_panel);
        SetRectEmpty(&ws->r_insp_content);
        return;
    }

    const RataNode* nd = &ws->app->nodes[idx];
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    const int pw = RATA_RIGHT_W;
    const int px = ws->w - pw;
    const int py = RATA_TB_H;
    const int bottom = ws->h - RATA_SB_H;

    ws->r_insp_panel = (RECT){ px, py, ws->w, bottom };
    rata_fill_rect(s, ws->r_insp_panel, th->bg_surface, 0.96f);
    rata_fill_rect(s, (RECT){ px, py, px + 1, bottom }, th->border, 0.90f);

    /* Sticky Header */
    int hy = py + 8;
    ws->r_insp_close = (RECT){ px + pw - 30, hy, px + pw - 8, hy + 22 };
    ws->r_insp_mute  = (RECT){ px + pw - 88, hy, px + pw - 34, hy + 22 };
    bool h_cls = PtInRect(&ws->r_insp_close, mpt);
    bool h_mut = PtInRect(&ws->r_insp_mute, mpt);
    if (h_cls) rata_fill_round_rect(s, ws->r_insp_close, 4.0f, th->bg_hover, th->border, 0.4f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_insp_close, 12.0f, h_cls ? th->text : th->text_muted, 1.0f);
    rata_fill_round_rect(s, ws->r_insp_mute, 5.0f,
                         nd->muted ? th->danger : (h_mut ? th->bg_hover : th->bg_chrome),
                         nd->muted ? th->danger : th->border, nd->muted ? 0.0f : 0.7f);

    const wchar_t* klbl = L"INPUT";
    if (nd->kind == RATA_NODE_LOOPBACK) klbl = L"LOOPBACK";
    else if (nd->kind == RATA_NODE_APP) klbl = L"APP";
    else if (nd->kind == RATA_NODE_BUS) klbl = L"APP BUS";
    else if (nd->kind == RATA_NODE_OUTPUT) klbl = L"OUTPUT";

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, hy, px + pw - 94, hy + 14 }, klbl, th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text_utf8(s->hdc, (RECT){ px + 12, hy + 14, px + pw - 12, hy + 34 }, nd->name, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_mute, nd->muted ? L"Muted" : L"Mute",
                   nd->muted ? RGB(255, 255, 255) : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    int content_top = py + 44;
    rata_fill_rect(s, (RECT){ px + 10, content_top - 2, px + pw - 10, content_top - 1 }, th->border, 0.75f);

    ws->r_insp_content = (RECT){ px + 1, content_top, ws->w, bottom };
    if (ws->insp_scroll < 0) ws->insp_scroll = 0;
    if (ws->insp_max_scroll > 0 && ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;

    rata_surface_set_clip(s, ws->r_insp_content);

    int y0 = content_top + 6 - ws->insp_scroll;
    int y  = y0;
    wchar_t vbuf[32], vmin[24], vmax[24];
    float comp_gr = 0.0f, lim_gr = 0.0f;
    rata_audio_get_node_dynamics(ws->audio, idx, &comp_gr, &lim_gr);

    /* Node stream / Sample Rate header row (Mode & Buf on WASAPI nodes, SR on all nodes) */
    uint32_t live_sr = rata_audio_get_sr(ws->audio);
    wchar_t sr_lbl[32];
    if (ws->app->cfg.sample_rate == 0u) {
        swprintf(sr_lbl, 32, L"SR: Auto (%.1fk) \u25BE", (double)live_sr * 0.001);
    } else {
        swprintf(sr_lbl, 32, L"SR: %.1fk \u25BE", (double)ws->app->cfg.sample_rate * 0.001);
    }
    if (nd->kind != RATA_NODE_BUS) {
        ws->r_insp_nd_mode = (RECT){ px + 12,  y, px + 120, y + 22 };
        ws->r_insp_nd_buf  = (RECT){ px + 124, y, px + 206, y + 22 };
        ws->r_insp_sr      = (RECT){ px + 210, y, px + pw - 14, y + 22 };
        rata_fill_round_rect(s, ws->r_insp_nd_mode, 4.0f,
                             PtInRect(&ws->r_insp_nd_mode, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_nd_mode, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->r_insp_nd_buf, 4.0f,
                             PtInRect(&ws->r_insp_nd_buf, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_nd_buf, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->r_insp_sr, 4.0f,
                             PtInRect(&ws->r_insp_sr, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_sr, mpt) ? th->accent : th->border, 0.75f);
        wchar_t nm_lbl[32], nb_lbl[32];
        swprintf(nm_lbl, 32, L"Mode: %ls \u25BE", (nd->audio_mode == RATA_MODE_EXCLUSIVE) ? L"Excl" : L"Shared");
        swprintf(nb_lbl, 32, L"Buf: %u \u25BE", (unsigned)(nd->buf_samples ? nd->buf_samples : 64u));
        GdiFlush();
        rata_draw_text(s->hdc, ws->r_insp_nd_mode, nm_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_nd_buf,  nb_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_sr,      sr_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    } else {
        SetRectEmpty(&ws->r_insp_nd_mode);
        SetRectEmpty(&ws->r_insp_nd_buf);
        ws->r_insp_sr = (RECT){ px + 12, y, px + 156, y + 22 };
        rata_fill_round_rect(s, ws->r_insp_sr, 4.0f,
                             PtInRect(&ws->r_insp_sr, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_sr, mpt) ? th->accent : th->border, 0.75f);
        GdiFlush();
        rata_draw_text(s->hdc, ws->r_insp_sr, sr_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    y += 38;
    draw_insp_sep(s, th, px, pw, y);
    y += 20;

    /* 1) Chromatic Tuner (first raw unprocessed input signal) */
    ws->r_insp_tuner_btn = (RECT){ px + 12, y, px + 114, y + 24 };
    RECT tr_box = { px + 120, y - 1, px + pw - 14, y + 27 };
    rata_fill_round_rect(s, ws->r_insp_tuner_btn, 5.0f,
                         nd->tuner_on ? th->accent : (PtInRect(&ws->r_insp_tuner_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->tuner_on ? th->accent_hi : th->border, nd->tuner_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, tr_box, 5.0f, th->bg_chrome, th->border, 0.7f);

    if (nd->tuner_on) {
        int midi = -1; float cents = 0.0f, hz = 0.0f;
        static const char* kNotes[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        if (rata_audio_get_node_tuner(ws->audio, idx, &midi, &cents, &hz) && midi >= 0) {
            int note = ((midi % 12) + 12) % 12;
            int oct  = (midi / 12) - 1;
            bool in_tune = fabsf(cents) <= 5.0f;
            COLORREF tc = in_tune ? RGB(74, 222, 128) : th->text;
            char tstr[40];
            snprintf(tstr, sizeof(tstr), "%s%d  %+dc (%.1f Hz)", kNotes[note], oct, (int)roundf(cents), hz);

            int bx = tr_box.left + 8, bw_t = (tr_box.right - tr_box.left) - 16;
            rata_fill_rect(s, (RECT){ bx, tr_box.bottom - 7, bx + bw_t, tr_box.bottom - 4 }, th->border_strong, 0.8f);
            int cx_t = bx + bw_t / 2 + (int)((cents / 50.0f) * (float)(bw_t / 2));
            if (cx_t < bx) cx_t = bx;
            if (cx_t > bx + bw_t - 4) cx_t = bx + bw_t - 4;
            rata_fill_rect(s, (RECT){ cx_t, tr_box.bottom - 8, cx_t + 4, tr_box.bottom - 3 }, in_tune ? RGB(74, 222, 128) : th->accent_hi, 1.0f);

            GdiFlush();
            rata_draw_text_utf8(s->hdc, (RECT){ tr_box.left + 4, tr_box.top + 1, tr_box.right - 4, tr_box.bottom - 9 },
                                tstr, tc, ws->f_sm, DT_CENTER | DT_VCENTER);
        } else {
            GdiFlush();
            rata_draw_text(s->hdc, tr_box, L"Listening...", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        }
    } else {
        GdiFlush();
        rata_draw_text(s->hdc, tr_box, L"Raw pitch monitor off", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    rata_draw_text(s->hdc, ws->r_insp_tuner_btn, L"Tuner",
                   nd->tuner_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 49;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 2) Auto-Tune (YIN / MIDI File / MIDI In / Keyboard + LAD 112-band Pitch Engine) */
    ws->r_insp_at_btn           = (RECT){ px + 12, y, px + 122, y + 22 };
    ws->r_insp_at_mode          = (RECT){ px + pw - 128, y, px + pw - 14, y + 22 };
    ws->r_insp_at_strict_slider = (RECT){ px + 88, y + 31, px + pw - 70, y + 43 };
    ws->r_insp_at_strict_val    = (RECT){ px + pw - 64, y + 27, px + pw - 14, y + 47 };

    rata_fill_round_rect(s, ws->r_insp_at_btn, 5.0f,
                         nd->at_on ? th->accent : (PtInRect(&ws->r_insp_at_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->at_on ? th->accent_hi : th->border, nd->at_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_at_mode, 4.0f,
                         PtInRect(&ws->r_insp_at_mode, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->r_insp_at_mode, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_at_strict_val, 4.0f, th->bg_chrome,
                         PtInRect(&ws->r_insp_at_strict_val, mpt) ? th->accent : th->border, 0.8f);
    draw_insp_slider(ws, th, ws->r_insp_at_strict_slider, nd->at_strictness * 100.0f, 0.0f, 100.0f,
                     nd->at_on ? th->accent_hi : th->text_muted);

    wchar_t at_mode_lbl[32], at_strict_lbl[16];
    swprintf(at_mode_lbl, 32, L"%ls \u25BE", rata_autotune_mode_name(nd->at_mode));
    swprintf(at_strict_lbl, 16, L"%.0f%%", nd->at_strictness * 100.0f);

    SetRectEmpty(&ws->r_insp_at_key);
    SetRectEmpty(&ws->r_insp_at_scale);
    SetRectEmpty(&ws->r_insp_at_piano);
    SetRectEmpty(&ws->r_insp_at_midi_file);
    SetRectEmpty(&ws->r_insp_at_trig_slider);
    SetRectEmpty(&ws->r_insp_at_trig_val);
    SetRectEmpty(&ws->r_insp_at_wait_slider);
    SetRectEmpty(&ws->r_insp_at_wait_val);
    SetRectEmpty(&ws->r_insp_at_midi_dev);
    SetRectEmpty(&ws->r_insp_at_kbd_oct_dn);
    SetRectEmpty(&ws->r_insp_at_kbd_oct_up);

    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_at_btn, L"Auto-Tune",
                   nd->at_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_at_mode, at_mode_lbl,
                   nd->at_on ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 84, y + 47 }, L"Strictness",
                   th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_at_strict_val, at_strict_lbl,
                   th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    int after_at_y = y + 50;
    bool at_playing = false, at_has_file = false;
    int at_tgt_midi = -1;
    rata_audio_get_node_autotune_status(ws->audio, idx, &at_playing, &at_tgt_midi, &at_has_file);
    static const wchar_t* kMidiNoteNames[12] = {
        L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
    };

    if (nd->at_mode == RATA_AT_SCALE) {
        ws->r_insp_at_key   = (RECT){ px + 12, y + 52, px + 106, y + 72 };
        ws->r_insp_at_scale = (RECT){ px + 112, y + 52, px + pw - 14, y + 72 };
        rata_fill_round_rect(s, ws->r_insp_at_key, 4.0f,
                             PtInRect(&ws->r_insp_at_key, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_key, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->r_insp_at_scale, 4.0f,
                             PtInRect(&ws->r_insp_at_scale, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_scale, mpt) ? th->accent : th->border, 0.75f);
        wchar_t key_lbl[24], sc_lbl[40];
        swprintf(key_lbl, 24, L"Key: %ls \u25BE", rata_autotune_key_name(nd->at_key));
        swprintf(sc_lbl, 40, L"%ls \u25BE", rata_autotune_scale_name(nd->at_scale));
        GdiFlush();
        rata_draw_text(s->hdc, ws->r_insp_at_key, key_lbl, nd->at_on ? th->text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_at_scale, sc_lbl, nd->at_on ? th->text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        after_at_y = draw_at_piano(ws, th, nd, px, pw, y + 78, mpt);
    } else if (nd->at_mode == RATA_AT_CHROMATIC) {
        after_at_y = draw_at_piano(ws, th, nd, px, pw, y + 53, mpt);
    } else if (nd->at_mode == RATA_AT_MIDI_FILE) {
        ws->r_insp_at_midi_file   = (RECT){ px + 12, y + 52, px + pw - 14, y + 72 };
        ws->r_insp_at_trig_slider = (RECT){ px + 76, y + 81, px + pw - 74, y + 93 };
        ws->r_insp_at_trig_val    = (RECT){ px + pw - 68, y + 77, px + pw - 14, y + 97 };
        ws->r_insp_at_wait_slider = (RECT){ px + 76, y + 106, px + pw - 74, y + 118 };
        ws->r_insp_at_wait_val    = (RECT){ px + pw - 68, y + 102, px + pw - 14, y + 122 };

        rata_fill_round_rect(s, ws->r_insp_at_midi_file, 4.0f,
                             PtInRect(&ws->r_insp_at_midi_file, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_midi_file, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->r_insp_at_trig_val, 4.0f, th->bg_chrome,
                             PtInRect(&ws->r_insp_at_trig_val, mpt) ? th->accent : th->border, 0.8f);
        rata_fill_round_rect(s, ws->r_insp_at_wait_val, 4.0f, th->bg_chrome,
                             PtInRect(&ws->r_insp_at_wait_val, mpt) ? th->accent : th->border, 0.8f);
        draw_insp_slider(ws, th, ws->r_insp_at_trig_slider, nd->at_midi_trig_db, -60.0f, 0.0f,
                         nd->at_on ? th->accent_hi : th->text_muted);
        draw_insp_slider(ws, th, ws->r_insp_at_wait_slider, nd->at_midi_wait_s, 0.05f, 5.0f,
                         nd->at_on ? th->accent_hi : th->text_muted);

        wchar_t flbl[80], tlbl[24], wlbl[24], stlbl[64];
        if (nd->at_midi_path[0]) {
            const wchar_t* sl = wcsrchr(nd->at_midi_path, L'\\');
            const wchar_t* bn = sl ? (sl + 1) : nd->at_midi_path;
            swprintf(flbl, 80, L"MIDI: %.42ls", bn);
        } else {
            swprintf(flbl, 80, L"Load MIDI File (.mid)...");
        }
        swprintf(tlbl, 24, L"%.1f dB", nd->at_midi_trig_db);
        swprintf(wlbl, 24, L"%.2f s",  nd->at_midi_wait_s);
        if (!nd->at_midi_path[0]) {
            swprintf(stlbl, 64, L"No .mid file selected");
        } else if (!nd->at_on) {
            swprintf(stlbl, 64, L"Auto-Tune off");
        } else if (at_playing && at_tgt_midi >= 0) {
            swprintf(stlbl, 64, L"Playing  |  Target: %ls%d", kMidiNoteNames[at_tgt_midi % 12], (at_tgt_midi / 12) - 1);
        } else if (at_playing) {
            swprintf(stlbl, 64, L"Playing  |  Rest");
        } else {
            swprintf(stlbl, 64, L"Waiting for input >= %.1f dB...", nd->at_midi_trig_db);
        }

        GdiFlush();
        rata_draw_text(s->hdc, ws->r_insp_at_midi_file, flbl,
                       nd->at_midi_path[0] ? th->text : th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 77, px + 72, y + 97 }, L"Trigger", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_at_trig_val, tlbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 102, px + 72, y + 122 }, L"Wait", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_at_wait_val, wlbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 125, px + pw - 14, y + 141 }, stlbl,
                       at_playing ? th->accent_hi : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        after_at_y = y + 143;
    } else if (nd->at_mode == RATA_AT_MIDI_IN) {
        ws->r_insp_at_midi_dev = (RECT){ px + 12, y + 52, px + pw - 14, y + 74 };
        rata_fill_round_rect(s, ws->r_insp_at_midi_dev, 4.0f,
                             PtInRect(&ws->r_insp_at_midi_dev, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_midi_dev, mpt) ? th->accent : th->border, 0.75f);
        wchar_t dlbl[80], stlbl[64];
        if (nd->at_midi_in_name[0]) {
            wchar_t wn[64] = L"";
            MultiByteToWideChar(CP_UTF8, 0, nd->at_midi_in_name, -1, wn, 64);
            swprintf(dlbl, 80, L"In: %.38ls \u25BE", wn);
        } else {
            swprintf(dlbl, 80, L"In: Auto (First Available) \u25BE");
        }
        if (nd->at_on && at_tgt_midi >= 0) {
            swprintf(stlbl, 64, L"Active Note: %ls%d (MIDI %d)",
                     kMidiNoteNames[at_tgt_midi % 12], (at_tgt_midi / 12) - 1, at_tgt_midi);
        } else {
            swprintf(stlbl, 64, L"Listening for MIDI Input notes...");
        }
        GdiFlush();
        rata_draw_text(s->hdc, ws->r_insp_at_midi_dev, dlbl,
                       nd->at_on ? th->text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 77, px + pw - 14, y + 93 }, stlbl,
                       (nd->at_on && at_tgt_midi >= 0) ? th->accent_hi : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        after_at_y = y + 95;
    } else if (nd->at_mode == RATA_AT_KEYBOARD) {
        ws->r_insp_at_kbd_oct_dn = (RECT){ px + 76, y + 52, px + 98, y + 72 };
        RECT oct_box             = (RECT){ px + 100, y + 52, px + 134, y + 72 };
        ws->r_insp_at_kbd_oct_up = (RECT){ px + 136, y + 52, px + 158, y + 72 };
        rata_fill_round_rect(s, ws->r_insp_at_kbd_oct_dn, 4.0f,
                             PtInRect(&ws->r_insp_at_kbd_oct_dn, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_kbd_oct_dn, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, oct_box, 4.0f, th->bg_chrome, th->border, 0.7f);
        rata_fill_round_rect(s, ws->r_insp_at_kbd_oct_up, 4.0f,
                             PtInRect(&ws->r_insp_at_kbd_oct_up, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&ws->r_insp_at_kbd_oct_up, mpt) ? th->accent : th->border, 0.75f);

        int oct_low = 3 + nd->at_kbd_oct;
        int oct_mid = 4 + nd->at_kbd_oct;
        wchar_t olbl[16], stlbl[40], hlbl[64];
        swprintf(olbl, 16, L"%+d", nd->at_kbd_oct);
        if (nd->at_on && at_tgt_midi >= 0) {
            swprintf(stlbl, 40, L"Note: %ls%d", kMidiNoteNames[at_tgt_midi % 12], (at_tgt_midi / 12) - 1);
        } else {
            swprintf(stlbl, 40, L"Ready (focus)");
        }
        swprintf(hlbl, 64, L"Low Q-P: C%d..E%d   Mid Z-/: C%d..E%d", oct_low, oct_low + 1, oct_mid, oct_mid + 1);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 52, px + 72, y + 72 }, L"Octave", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_at_kbd_oct_dn, L"-", th->text, ws->f_bold, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, oct_box, olbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, ws->r_insp_at_kbd_oct_up, L"+", th->text, ws->f_bold, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 164, y + 52, px + pw - 14, y + 72 }, stlbl,
                       (nd->at_on && at_tgt_midi >= 0) ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 75, px + pw - 14, y + 91 }, hlbl, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        after_at_y = y + 93;
    }

    y = render_insp_mix_row(ws, th, px, pw, after_at_y + 8, nd->at_on, nd->at_mix, &ws->r_insp_at_mix_slider, &ws->r_insp_at_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 3) Vibrato (LFO pitch modulation right after Auto-Tune) */
    ws->r_insp_vib_btn         = (RECT){ px + 12, y, px + 122, y + 22 };
    ws->r_insp_vib_unit        = (RECT){ px + pw - 110, y, px + pw - 14, y + 22 };
    ws->r_insp_vib_min         = (RECT){ px + 46, y + 27, px + 132, y + 47 };
    ws->r_insp_vib_max         = (RECT){ px + pw - 102, y + 27, px + pw - 14, y + 47 };
    ws->r_insp_vib_rate_slider = (RECT){ px + 56, y + 57, px + pw - 86, y + 69 };
    ws->r_insp_vib_rate_val    = (RECT){ px + pw - 80, y + 53, px + pw - 14, y + 73 };

    rata_fill_round_rect(s, ws->r_insp_vib_btn, 5.0f,
                         nd->vib_on ? th->accent : (PtInRect(&ws->r_insp_vib_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vib_on ? th->accent_hi : th->border, nd->vib_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_vib_unit, 4.0f,
                         PtInRect(&ws->r_insp_vib_unit, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->r_insp_vib_unit, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_vib_min, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vib_min, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_vib_max, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vib_max, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_vib_rate_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vib_rate_val, mpt) ? th->accent : th->border, 0.8f);

    float vr_cur = (nd->vib_rate_unit == RATA_VIB_BPM) ? nd->vib_rate_bpm : nd->vib_rate_ms;
    float vr_min = 20.0f;
    float vr_max = (nd->vib_rate_unit == RATA_VIB_BPM) ? 300.0f : 5000.0f;
    draw_insp_slider(ws, th, ws->r_insp_vib_rate_slider, vr_cur, vr_min, vr_max,
                     nd->vib_on ? th->accent_hi : th->text_muted);

    wchar_t vib_unit_lbl[24], vib_min_lbl[24], vib_max_lbl[24], vib_rate_lbl[24];
    swprintf(vib_unit_lbl, 24, L"Unit: %ls", (nd->vib_rate_unit == RATA_VIB_BPM) ? L"BPM" : L"ms");
    swprintf(vib_min_lbl,  24, L"%+.2f st", round_half_up_val((double)nd->vib_min_st, 2));
    swprintf(vib_max_lbl,  24, L"%+.2f st", round_half_up_val((double)nd->vib_max_st, 2));
    if (nd->vib_rate_unit == RATA_VIB_BPM) {
        swprintf(vib_rate_lbl, 24, L"%.0f BPM", round_half_up_val((double)nd->vib_rate_bpm, 0));
    } else {
        swprintf(vib_rate_lbl, 24, L"%.0f ms",  round_half_up_val((double)nd->vib_rate_ms, 0));
    }

    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_vib_btn, L"Vibrato",
                   nd->vib_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vib_unit, vib_unit_lbl,
                   nd->vib_on ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 44, y + 47 }, L"Min", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vib_min, vib_min_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 144, y + 27, px + pw - 106, y + 47 }, L"Max", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vib_max, vib_max_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 53, px + 52, y + 73 }, L"Rate", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vib_rate_val, vib_rate_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 80, nd->vib_on, nd->vib_mix, &ws->r_insp_vib_mix_slider, &ws->r_insp_vib_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 4) Pitch Shifter (LAD 112-band Quadrature SVF) */
    ws->r_insp_pitch_btn    = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->r_insp_pitch_val    = (RECT){ px + pw - 88, y + 1, px + pw - 14, y + 21 };
    ws->r_insp_pitch_slider = (RECT){ px + 12, y + 26, px + pw - 14, y + 38 };
    ws->r_insp_pitch_min    = (RECT){ px + 12, y + 42, px + 68, y + 60 };
    ws->r_insp_pitch_max    = (RECT){ px + pw - 70, y + 42, px + pw - 14, y + 60 };

    rata_fill_round_rect(s, ws->r_insp_pitch_btn, 5.0f,
                         nd->pitch_on ? th->accent : (PtInRect(&ws->r_insp_pitch_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->pitch_on ? th->accent_hi : th->border, nd->pitch_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_pitch_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_pitch_val, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_insp_pitch_min, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_pitch_min, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->r_insp_pitch_max, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_pitch_max, mpt) ? th->accent : th->border, 0.7f);
    draw_insp_slider(ws, th, ws->r_insp_pitch_slider, nd->pitch_st, nd->pitch_min_st, nd->pitch_max_st,
                     nd->pitch_on ? th->accent_hi : th->text_muted);

    swprintf(vbuf, 32, L"%+.2f st", round_half_up_val((double)nd->pitch_st, 2));
    swprintf(vmin, 24, L"%+.0f st", round_half_up_val((double)nd->pitch_min_st, 0));
    swprintf(vmax, 24, L"%+.0f st", round_half_up_val((double)nd->pitch_max_st, 0));
    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_pitch_btn, L"Pitch",
                   nd->pitch_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_pitch_val, vbuf, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_pitch_min, vmin, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_pitch_max, vmax, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 66, nd->pitch_on, nd->pitch_mix, &ws->r_insp_pitch_mix_slider, &ws->r_insp_pitch_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 4) Corrective EQ */
    y = render_eq_section(ws, th, px, pw, y, 0, L"Corrective EQ", &nd->eq) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 5) Compressor */
    ws->r_insp_comp_btn           = (RECT){ px + 12, y, px + 124, y + 22 };
    ws->r_insp_comp_thresh_slider = (RECT){ px + 70, y + 31, px + pw - 74, y + 43 };
    ws->r_insp_comp_thresh_val    = (RECT){ px + pw - 68, y + 27, px + pw - 14, y + 47 };
    ws->r_insp_comp_ratio_slider  = (RECT){ px + 70, y + 55, px + pw - 74, y + 67 };
    ws->r_insp_comp_ratio_val     = (RECT){ px + pw - 68, y + 51, px + pw - 14, y + 71 };
    ws->r_insp_comp_att_val       = (RECT){ px + 58, y + 75, px + 148, y + 95 };
    ws->r_insp_comp_rel_val       = (RECT){ px + pw - 104, y + 75, px + pw - 14, y + 95 };
    ws->r_insp_comp_makeup_slider = (RECT){ px + 70, y + 103, px + pw - 74, y + 115 };
    ws->r_insp_comp_makeup_val    = (RECT){ px + pw - 68, y + 99, px + pw - 14, y + 119 };

    rata_fill_round_rect(s, ws->r_insp_comp_btn, 5.0f,
                         nd->comp_on ? th->accent : (PtInRect(&ws->r_insp_comp_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->comp_on ? th->accent_hi : th->border, nd->comp_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_comp_thresh_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_comp_thresh_val, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_comp_ratio_val,  4.0f, th->bg_chrome, PtInRect(&ws->r_insp_comp_ratio_val,  mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_comp_att_val,    4.0f, th->bg_chrome, PtInRect(&ws->r_insp_comp_att_val,    mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_comp_rel_val,    4.0f, th->bg_chrome, PtInRect(&ws->r_insp_comp_rel_val,    mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_comp_makeup_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_comp_makeup_val, mpt) ? th->accent : th->border, 0.75f);

    COLORREF ccol = nd->comp_on ? th->accent_hi : th->text_muted;
    draw_insp_slider(ws, th, ws->r_insp_comp_thresh_slider, nd->comp_thresh_db, -60.0f, 0.0f,  ccol);
    draw_insp_slider(ws, th, ws->r_insp_comp_ratio_slider,  nd->comp_ratio,      1.0f, 20.0f, ccol);
    draw_insp_slider(ws, th, ws->r_insp_comp_makeup_slider, nd->comp_makeup_db, -12.0f, 24.0f, ccol);

    wchar_t gr_buf[32], th_s[24], ra_s[24], at_s[24], rl_s[24], mk_s[24];
    swprintf(gr_buf, 32, L"GR: %.1f dB", comp_gr);
    swprintf(th_s, 24, L"%.1f dB", nd->comp_thresh_db);
    swprintf(ra_s, 24, L"%.1f:1",  nd->comp_ratio);
    swprintf(at_s, 24, L"%.1f ms", nd->comp_attack_ms);
    swprintf(rl_s, 24, L"%.0f ms", nd->comp_release_ms);
    swprintf(mk_s, 24, L"%+.1f dB", nd->comp_makeup_db);

    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_comp_btn, L"Compressor",
                   nd->comp_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 132, y, px + pw - 14, y + 22 }, gr_buf,
                   (nd->comp_on && comp_gr < -0.2f) ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 66, y + 47 },  L"Thresh", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 51, px + 66, y + 71 },  L"Ratio",  th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 75, px + 56, y + 95 },  L"Attack", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 156, y + 75, px + pw - 108, y + 95 }, L"Release", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 99, px + 66, y + 119 }, L"Makeup", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_comp_thresh_val, th_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_comp_ratio_val,  ra_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_comp_att_val,    at_s, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_comp_rel_val,    rl_s, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_comp_makeup_val, mk_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 123, nd->comp_on, nd->comp_mix, &ws->r_insp_comp_mix_slider, &ws->r_insp_comp_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 6) Tonal EQ */
    y = render_eq_section(ws, th, px, pw, y, 1, L"Tonal EQ", &nd->tonal_eq) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 7) Limiter */
    ws->r_insp_lim_btn         = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->r_insp_lim_ceil_slider = (RECT){ px + 70, y + 31, px + pw - 74, y + 43 };
    ws->r_insp_lim_ceil_val    = (RECT){ px + pw - 68, y + 27, px + pw - 14, y + 47 };
    ws->r_insp_lim_rel_val     = (RECT){ px + 88, y + 51, px + 180, y + 71 };

    rata_fill_round_rect(s, ws->r_insp_lim_btn, 5.0f,
                         nd->lim_on ? th->accent : (PtInRect(&ws->r_insp_lim_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->lim_on ? th->accent_hi : th->border, nd->lim_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_lim_ceil_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_lim_ceil_val, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->r_insp_lim_rel_val,  4.0f, th->bg_chrome, PtInRect(&ws->r_insp_lim_rel_val,  mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, ws->r_insp_lim_ceil_slider, nd->lim_ceiling_db, -24.0f, 0.0f,
                     nd->lim_on ? th->accent_hi : th->text_muted);

    wchar_t lim_gr_buf[32], lceil_s[24], lrel_s[24];
    swprintf(lim_gr_buf, 32, L"GR: %.1f dB", lim_gr);
    swprintf(lceil_s, 24, L"%.1f dB", nd->lim_ceiling_db);
    swprintf(lrel_s,  24, L"%.0f ms", nd->lim_release_ms);

    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_lim_btn, L"Limiter",
                   nd->lim_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 124, y, px + pw - 14, y + 22 }, lim_gr_buf,
                   (nd->lim_on && lim_gr < -0.2f) ? th->danger : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 66, y + 47 }, L"Ceiling", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 51, px + 84, y + 71 }, L"Release", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_lim_ceil_val, lceil_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_lim_rel_val,  lrel_s,  th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 75, nd->lim_on, nd->lim_mix, &ws->r_insp_lim_mix_slider, &ws->r_insp_lim_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 8) Normalize */
    ws->r_insp_norm_btn    = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->r_insp_norm_val    = (RECT){ px + pw - 88, y + 1, px + pw - 14, y + 21 };
    ws->r_insp_norm_slider = (RECT){ px + 12, y + 26, px + pw - 14, y + 38 };
    ws->r_insp_norm_min    = (RECT){ px + 12, y + 42, px + 68, y + 60 };
    ws->r_insp_norm_max    = (RECT){ px + pw - 70, y + 42, px + pw - 14, y + 60 };

    rata_fill_round_rect(s, ws->r_insp_norm_btn, 5.0f,
                         nd->norm_on ? th->accent : (PtInRect(&ws->r_insp_norm_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->norm_on ? th->accent_hi : th->border, nd->norm_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_norm_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_norm_val, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_insp_norm_min, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_norm_min, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->r_insp_norm_max, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_norm_max, mpt) ? th->accent : th->border, 0.7f);
    draw_insp_slider(ws, th, ws->r_insp_norm_slider, nd->norm_target_db, nd->norm_min_db, nd->norm_max_db,
                     nd->norm_on ? th->accent_hi : th->text_muted);

    swprintf(vbuf, 32, L"%+.1f dB", nd->norm_target_db);
    swprintf(vmin, 24, L"%.0f dB", nd->norm_min_db);
    swprintf(vmax, 24, L"%+.0f dB", nd->norm_max_db);
    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_norm_btn, L"Normalize",
                   nd->norm_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_norm_val, vbuf, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_norm_min, vmin, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_norm_max, vmax, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 82;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    /* 9) Volume (final gain stage before output wire) */
    ws->r_insp_vol_btn    = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->r_insp_vol_val    = (RECT){ px + pw - 88, y + 1, px + pw - 14, y + 21 };
    ws->r_insp_vol_slider = (RECT){ px + 12, y + 26, px + pw - 14, y + 38 };
    ws->r_insp_vol_min    = (RECT){ px + 12, y + 42, px + 68, y + 60 };
    ws->r_insp_vol_max    = (RECT){ px + pw - 70, y + 42, px + pw - 14, y + 60 };

    rata_fill_round_rect(s, ws->r_insp_vol_btn, 5.0f,
                         nd->vol_on ? th->accent : (PtInRect(&ws->r_insp_vol_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vol_on ? th->accent_hi : th->border, nd->vol_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->r_insp_vol_val, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vol_val, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_insp_vol_min, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vol_min, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->r_insp_vol_max, 4.0f, th->bg_chrome, PtInRect(&ws->r_insp_vol_max, mpt) ? th->accent : th->border, 0.7f);
    draw_insp_slider(ws, th, ws->r_insp_vol_slider, nd->gain_db, nd->gain_min_db, nd->gain_max_db,
                     nd->vol_on ? th->accent : th->text_muted);

    swprintf(vbuf, 32, L"%+.1f dB", nd->gain_db);
    swprintf(vmin, 24, L"%.0f dB", nd->gain_min_db);
    swprintf(vmax, 24, L"%+.0f dB", nd->gain_max_db);
    GdiFlush();
    rata_draw_text(s->hdc, ws->r_insp_vol_btn, L"Volume",
                   nd->vol_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vol_val, vbuf, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vol_min, vmin, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_insp_vol_max, vmax, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 76;
    rata_surface_clear_clip(s);

    int total_h = y - y0;
    int vis_h   = bottom - content_top;
    ws->insp_max_scroll = (total_h > vis_h) ? (total_h - vis_h) : 0;
    if (ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;

    if (ws->insp_max_scroll > 0) {
        int track_h = vis_h - 8;
        int thumb_h = (track_h * vis_h) / total_h;
        if (thumb_h < 24) thumb_h = 24;
        int thumb_y = content_top + 4 + ((track_h - thumb_h) * ws->insp_scroll) / ws->insp_max_scroll;
        RECT sb = { px + pw - 7, thumb_y, px + pw - 3, thumb_y + thumb_h };
        rata_fill_round_rect(s, sb, 2.0f, th->border_strong, th->border_strong, 0.0f);
    }
}

static void render_drag_ghost(RataWinState* ws, const RataTheme* th) {
    if (!ws->panel_dragging) return;
    RataSurface* s = &ws->surf;
    const int gw = 168, gh = 68;
    int gx = ws->mouse_x - gw / 2;
    int gy = ws->mouse_y - gh / 2;
    RECT rc = { gx, gy, gx + gw, gy + gh };

    rata_draw_soft_shadow(s, rc, 9.0f, 14.0f, 4.0f, 0.45f);
    rata_fill_round_rect(s, rc, 9.0f, th->accent_soft, th->accent_hi, 0.92f);

    RataIconId ic = RATA_ICON_MIC;
    const char* lbl = "INPUT";
    if (ws->panel_drag_kind == RATA_NODE_LOOPBACK) {
        ic = RATA_ICON_LOOPBACK;
        lbl = "LOOPBACK";
    } else if (ws->panel_drag_kind == RATA_NODE_APP) {
        ic = RATA_ICON_LAYERS;
        lbl = "APP";
    } else if (ws->panel_drag_kind == RATA_NODE_BUS) {
        ic = RATA_ICON_BUS;
        lbl = "APP BUS";
    } else if (ws->panel_drag_kind == RATA_NODE_OUTPUT) {
        ic = RATA_ICON_SPEAKER;
        lbl = "OUTPUT";
    }

    RECT ir = { rc.left + 10, rc.top + 10, rc.left + 30, rc.top + 30 };
    rata_draw_svg_icon(s, ic, ir, 16.0f, th->accent_hi, 1.0f);
    GdiFlush();
    rata_draw_text_utf8(s->hdc, (RECT){ ir.right + 4, rc.top + 10, rc.right - 10, rc.top + 30 },
                        lbl, th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text_utf8(s->hdc, (RECT){ rc.left + 10, rc.top + 34, rc.right - 10, rc.bottom - 8 },
                        ws->panel_drag_name, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    GdiFlush();
}

static void render_statusbar(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    RataViewConfig* cfg = &ws->app->cfg;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    int top = ws->h - RATA_SB_H;
    RECT sb = { 0, top, ws->w, ws->h };
    rata_fill_rect(s, sb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, top, ws->w, top + 1 }, th->border, 0.9f);

    ws->r_sb_zoom  = (RECT){ ws->w - 74,  top + 3, ws->w - 10, top + RATA_SB_H - 3 };
    ws->r_sb_theme = (RECT){ ws->w - 154, top + 3, ws->w - 82, top + RATA_SB_H - 3 };

    bool hz = PtInRect(&ws->r_sb_zoom,  mpt);
    bool ht = PtInRect(&ws->r_sb_theme, mpt);
    if (hz) rata_fill_round_rect(s, ws->r_sb_zoom,  4.0f, th->accent_soft, th->accent, 0.4f);
    if (ht) rata_fill_round_rect(s, ws->r_sb_theme, 4.0f, th->bg_hover,    th->border, 0.5f);

    const wchar_t* ttxt = (cfg->theme == RATA_THEME_DARK) ? L"Dark" : L"Light";
    int ttxt_w = measure_text_w(s->hdc, ws->f_sm, ttxt);
    int icon_w = 12, gap = 5;
    int content_w = icon_w + gap + ttxt_w;
    int start_x = (ws->r_sb_theme.left + ws->r_sb_theme.right - content_w) / 2;

    rata_draw_svg_icon(s, (cfg->theme == RATA_THEME_DARK) ? RATA_ICON_MOON : RATA_ICON_SUN,
                       (RECT){ start_x, ws->r_sb_theme.top, start_x + icon_w, ws->r_sb_theme.bottom },
                       12.0f, ht ? th->accent_hi : th->text_muted, 1.0f);

    GdiFlush();

    wchar_t left_msg[140];
    if (ws->toast[0] && GetTickCount() < ws->toast_until) {
        wcsncpy(left_msg, ws->toast, 139);
        left_msg[139] = L'\0';
    } else {
        swprintf(left_msg, 140, L"Drag: pan map  \u00B7  Ctrl+Drag: select  \u00B7  Pin-drag: wire  \u00B7  Wheel: zoom  \u00B7  %u In / %u Out",
                 (unsigned)ws->app->devs.num_inputs, (unsigned)ws->app->devs.num_outputs);
    }

    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    if (PtInRect(&vp, mpt)) {
        rata_canvas_screen_to_world(cfg, vp, (float)mpt.x, (float)mpt.y, &wx, &wy);
    } else {
        wx = cfg->pan_x;
        wy = cfg->pan_y;
    }

    wchar_t coords[64];
    swprintf(coords, 64, L"X %+.0f  Y %+.0f", wx, wy);
    wchar_t ztxt[24];
    swprintf(ztxt, 24, L"%d%%", (int)roundf(cfg->zoom * 100.0f));

    rata_draw_text(s->hdc, (RECT){ 12, top, ws->w - 300, ws->h }, left_msg,
                   (ws->toast[0] && GetTickCount() < ws->toast_until) ? th->accent_hi : th->text_muted,
                   ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->w - 284, top, ws->w - 162, ws->h }, coords,
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ start_x + icon_w + gap, ws->r_sb_theme.top, ws->r_sb_theme.right, ws->r_sb_theme.bottom },
                   ttxt, ht ? th->text : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_sb_zoom, ztxt, th->accent_hi, ws->f_bold, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void render_modal(RataWinState* ws, const RataTheme* th) {
    if (ws->modal_mode == MODAL_NONE) return;
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    float sh_alpha = (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.50f : 0.22f;

    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0),
                   (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.25f);

    int mw = 296, mh = 142;
    int mx = (ws->w - mw) / 2;
    int my = (ws->h - mh) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + mw, my + mh };
    ws->r_modal_input  = (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 };
    ws->r_modal_cancel = (RECT){ mx + 18, my + 96, mx + 142, my + 124 };
    ws->r_modal_ok     = (RECT){ mx + 154, my + 96, mx + mw - 18, my + 124 };

    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, sh_alpha);
    rata_fill_round_rect(s, ws->r_modal_box,   10.0f, th->bg_surface, th->border, 0.95f);
    rata_fill_round_rect(s, ws->r_modal_input,  6.0f, th->bg_input,   th->accent, 0.90f);

    if (ws->modal_select_all && ws->modal_buf[0]) {
        RECT sel_rc = { ws->r_modal_input.left + 8, ws->r_modal_input.top + 4,
                        ws->r_modal_input.right - 8, ws->r_modal_input.bottom - 4 };
        rata_fill_round_rect(s, sel_rc, 4.0f, th->accent_soft, th->accent, 0.45f);
    }

    bool hc = PtInRect(&ws->r_modal_cancel, mpt);
    bool ho = PtInRect(&ws->r_modal_ok,     mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    wchar_t wtitle[72] = L"Scale map (20% \u2013 200%)";
    const wchar_t* title = wtitle;
    const wchar_t* ok_lbl = L"Apply";
    if (ws->modal_mode == MODAL_NEW_BUS) {
        title  = L"New ASIO Bus";
        ok_lbl = L"Create";
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        title  = L"Rename ASIO Bus";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_BG_OPACITY) {
        title  = L"Background Opacity (0% \u2013 100%)";
        ok_lbl = L"Apply";
    } else if (ws->modal_mode == MODAL_DSP_VAL) {
        MultiByteToWideChar(CP_UTF8, 0, ws->modal_title, -1, wtitle, 70);
        ok_lbl = L"Apply";
    }

    wchar_t ibuf[64] = L"";
    MultiByteToWideChar(CP_UTF8, 0, ws->modal_buf, -1, ibuf, 56);
    if (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) wcscat(ibuf, L"%");

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 14, mx + mw - 18, my + 38 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_input, ibuf, th->text, ws->f_bold, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok,     ok_lbl,    th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);

    if (!ws->modal_select_all && ((GetTickCount() / 480u) & 1u) == 0u) {
        SIZE sz = { 0, 0 }, full_sz = { 0, 0 };
        HGDIOBJ of = SelectObject(s->hdc, ws->f_bold);
        int txt_len = (int)wcslen(ibuf);
        if ((ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) && txt_len > 0) txt_len--;
        GetTextExtentPoint32W(s->hdc, ibuf, txt_len, &sz);
        GetTextExtentPoint32W(s->hdc, ibuf, (int)wcslen(ibuf), &full_sz);
        SelectObject(s->hdc, of);
        GdiFlush();

        int in_cx = (ws->r_modal_input.left + ws->r_modal_input.right) / 2;
        int caret_x = in_cx - full_sz.cx / 2 + sz.cx + 1;
        rata_fill_rect(s, (RECT){ caret_x, ws->r_modal_input.top + 7, caret_x + 2, ws->r_modal_input.bottom - 7 },
                       th->accent_hi, 1.0f);
    } else {
        GdiFlush();
    }
}

static void paint_window(HWND hwnd, RataWinState* ws) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT cr;
    GetClientRect(hwnd, &cr);
    ws->w = cr.right - cr.left;
    ws->h = cr.bottom - cr.top;
    if (ws->w <= 0 || ws->h <= 0) { EndPaint(hwnd, &ps); return; }

    rata_surface_resize(&ws->surf, hdc, ws->w, ws->h);
    if (!ws->surf.px) { EndPaint(hwnd, &ps); return; }

    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    RECT vp = get_canvas_vp(ws);

    RataCanvasOverlay ov;
    memset(&ov, 0, sizeof(ov));
    ov.sel_nodes      = ws->sel_nodes;
    ov.sel_wires      = ws->sel_wires;
    ov.hov_wire       = ws->hov_wire;
    ov.hov_pin_node   = ws->hov_pin_node;
    ov.hov_pin_in     = ws->hov_pin_in;
    ov.hov_pin_idx    = ws->hov_pin_idx;
    ov.wiring         = ws->wiring;
    ov.wire_src_node  = ws->wire_src_node;
    ov.wire_src_is_in = ws->wire_src_is_in;
    ov.wire_src_pin   = ws->wire_src_pin;
    ov.mouse_x        = ws->mouse_x;
    ov.mouse_y        = ws->mouse_y;
    ov.marquee        = ws->marquee;
    ov.marq_rc        = norm_rect(ws->marq_x0, ws->marq_y0, ws->marq_x1, ws->marq_y1);
    if (ws->bg_src_px) {
        int vw = vp.right - vp.left, vh = vp.bottom - vp.top;
        ensure_bg_cover_cache(ws, vw, vh);
        ov.bg_px = ws->bg_scaled_px ? ws->bg_scaled_px : ws->bg_src_px;
        ov.bg_w  = ws->bg_scaled_px ? ws->bg_scaled_w  : ws->bg_src_w;
        ov.bg_h  = ws->bg_scaled_px ? ws->bg_scaled_h  : ws->bg_src_h;
    }

    rata_canvas_render(&ws->surf, vp, ws->app, &th, &ov, ws->f_bold, ws->f_sm);
    render_bus_panel(ws, &th);
    render_node_inspector(ws, &th);
    render_titlebar(ws, hwnd, &th);
    render_statusbar(ws, &th);
    render_drag_ghost(ws, &th);
    rata_menu_render(&ws->menu, &ws->surf, ws->app, &th, ws->f_reg);
    render_modal(ws, &th);

    BitBlt(hdc, 0, 0, ws->w, ws->h, ws->surf.hdc, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

static int qwerty_key_to_midi_offset(WPARAM wp, LPARAM lp) {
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

static bool handle_kbd_midi_key(HWND hwnd, RataWinState* ws, WPARAM wp, LPARAM lp, bool down) {
    if (!ws || !ws->app || !ws->audio) return false;
    int semi = qwerty_key_to_midi_offset(wp, lp);
    if (semi < 0) return false;
    if (down && (GetKeyState(VK_CONTROL) & 0x8000)) return false;

    bool handled = false;
    bool was_repeat = down && ((lp & (1 << 30)) != 0);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (!nd->used || !nd->at_on || nd->at_mode != RATA_AT_KEYBOARD) continue;
        handled = true;
        if (!was_repeat) {
            int midi = 48 + nd->at_kbd_oct * 12 + semi;
            if (midi >= 0 && midi <= 127) {
                rata_audio_set_kbd_note(ws->audio, i, midi, down);
            }
        }
    }
    if (handled && !was_repeat) {
        int sni = get_active_insp_node(ws);
        if (sni >= 0 && ws->app->nodes[sni].at_mode == RATA_AT_KEYBOARD) {
            InvalidateRect(hwnd, NULL, FALSE);
        }
    }
    return handled;
}

static LRESULT CALLBACK rata_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            ws = (RataWinState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ws);
            ws->left_open     = true;
            ws->insp_node_idx = -1;
            ws->hov_wire      = -1;
            ws->hov_pin_node  = -1;
            ws->eq_drag_pt    = -1;
            ws->f_title = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_bold  = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_reg   = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->watcher = rata_devices_watch_start(hwnd, RATA_MSG_DEV_CHANGE);
            ws->audio   = rata_audio_start(ws->app);
            start_async_dev_enum(hwnd, &ws->dev_enum_busy);
            if (ws->app->cfg.bg_image_path[0]) {
                load_bg_image_file(ws, ws->app->cfg.bg_image_path);
            }
            SetTimer(hwnd, RATA_TIMER_ANIM, 16, NULL);
            return 0;
        }
        case WM_NCCALCSIZE: {
            if (wp == TRUE) {
                NCCALCSIZE_PARAMS* np = (NCCALCSIZE_PARAMS*)lp;
                if (IsZoomed(hwnd)) {
                    HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi;
                    memset(&mi, 0, sizeof(mi));
                    mi.cbSize = sizeof(mi);
                    if (GetMonitorInfoW(hm, &mi)) {
                        np->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;
        }
        case RATA_MSG_DEV_CHANGE:
        case WM_DEVICECHANGE: {
            if (ws) {
                /* Debounce burst notifications from Windows audio/USB/BT drivers */
                SetTimer(hwnd, RATA_TIMER_DEV_REFRESH, 250, NULL);
            }
            return TRUE;
        }
        case RATA_MSG_DEV_READY: {
            RataDeviceList* dl = (RataDeviceList*)lp;
            if (ws) {
                InterlockedExchange(&ws->dev_enum_busy, 0);
                if (dl) {
                    memcpy(&ws->app->devs, dl, sizeof(ws->app->devs));
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            free(dl);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)lp;
            mmi->ptMinTrackSize.x = 760;
            mmi->ptMinTrackSize.y = 620;
            HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top  - mi.rcMonitor.top;
                mmi->ptMaxSize.x     = mi.rcWork.right  - mi.rcWork.left;
                mmi->ptMaxSize.y     = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_NCACTIVATE:
            return TRUE;
        case WM_NCHITTEST: {
            if (!ws) break;
            POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            RECT wr;
            GetWindowRect(hwnd, &wr);

            if (!IsZoomed(hwnd)) {
                const int bw = 7;
                bool L = spt.x < wr.left + bw, R = spt.x >= wr.right - bw;
                bool T = spt.y < wr.top  + bw, B = spt.y >= wr.bottom - bw;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }

            POINT cpt = spt;
            ScreenToClient(hwnd, &cpt);
            if (cpt.y >= 0 && cpt.y < RATA_TB_H) {
                if (!PtInRect(&ws->r_tb_library, cpt) &&
                    !PtInRect(&ws->r_tb_min,     cpt) &&
                    !PtInRect(&ws->r_tb_max,     cpt) &&
                    !PtInRect(&ws->r_tb_close,   cpt)) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        case WM_NCLBUTTONDBLCLK:
            if (wp == HTCAPTION) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (ws) paint_window(hwnd, ws);
            return 0;
        case WM_SIZE:
            if (ws) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_TIMER:
            if (ws && wp == RATA_TIMER_DEV_REFRESH) {
                KillTimer(hwnd, RATA_TIMER_DEV_REFRESH);
                start_async_dev_enum(hwnd, &ws->dev_enum_busy);
                return 0;
            }
            if (ws && wp == RATA_TIMER_ANIM) {
                bool redraw = rata_canvas_tick_anim(&ws->app->cfg, &ws->anim);
                if (ws->toast[0] && GetTickCount() >= ws->toast_until) {
                    ws->toast[0] = L'\0';
                    redraw = true;
                }
                if (ws->modal_mode != MODAL_NONE && !ws->modal_select_all) redraw = true;
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && (ws->app->nodes[sni].tuner_on || ws->app->nodes[sni].comp_on ||
                                 ws->app->nodes[sni].lim_on ||
                                 (ws->app->nodes[sni].at_on && ws->app->nodes[sni].at_mode >= RATA_AT_MIDI_FILE))) {
                    redraw = true;
                }
                DWORD now_ms = GetTickCount();
                if (ws->left_open && ws->left_tab == TAB_APPS && (uint32_t)(now_ms - ws->last_apps_poll) >= 1500u) {
                    ws->last_apps_poll = now_ms;
                    rata_devices_enum_apps(&ws->app->devs);
                    redraw = true;
                }
                if (redraw) InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (ws && LOWORD(lp) == HTCLIENT) {
                POINT pt = { ws->mouse_x, ws->mouse_y };
                if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else if (ws->panning || ws->dragging_nodes || ws->panel_dragging) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                } else if (ws->wiring || ws->hov_pin_node >= 0) {
                    SetCursor(LoadCursor(NULL, IDC_CROSS));
                } else {
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                }
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            ws->mouse_x = x;
            ws->mouse_y = y;

            if (ws->insp_drag_slider != 0) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    RECT tr;
                    switch (ws->insp_drag_slider) {
                        case 1: tr = ws->r_insp_vol_slider; break;
                        case 2: tr = ws->r_insp_norm_slider; break;
                        case 3: tr = ws->r_insp_pitch_slider; break;
                        case 4: tr = ws->r_insp_at_strict_slider; break;
                        case 5: tr = ws->r_insp_comp_thresh_slider; break;
                        case 6: tr = ws->r_insp_comp_ratio_slider; break;
                        case 7: tr = ws->r_insp_comp_makeup_slider; break;
                        case 8: tr = ws->r_insp_lim_ceil_slider; break;
                        case 16: tr = ws->r_insp_at_trig_slider; break;
                        case 17: tr = ws->r_insp_at_wait_slider; break;
                        case 18: tr = ws->r_insp_vib_rate_slider; break;
                        default: insp_mix_rects(ws, ws->insp_drag_slider - 9, &tr, NULL); break;
                    }
                    int tw = tr.right - tr.left;
                    float t = (tw > 1) ? ((float)(x - tr.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    switch (ws->insp_drag_slider) {
                        case 1:
                            nd->vol_on  = true;
                            nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                            break;
                        case 2:
                            nd->norm_target_db = nd->norm_min_db + t * (nd->norm_max_db - nd->norm_min_db);
                            if (nd->norm_target_db > 0.0f) nd->norm_target_db = 0.0f;
                            break;
                        case 3:
                            nd->pitch_st = nd->pitch_min_st + t * (nd->pitch_max_st - nd->pitch_min_st);
                            break;
                        case 4:
                            nd->at_strictness = t;
                            break;
                        case 5:
                            nd->comp_thresh_db = -60.0f + t * 60.0f;
                            break;
                        case 6:
                            nd->comp_ratio = 1.0f + t * 19.0f;
                            break;
                        case 7:
                            nd->comp_makeup_db = -12.0f + t * 36.0f;
                            break;
                        case 8:
                            nd->lim_ceiling_db = -24.0f + t * 24.0f;
                            break;
                        case 16:
                            nd->at_midi_trig_db = -60.0f + t * 60.0f;
                            break;
                        case 17:
                            nd->at_midi_wait_s = 0.05f + t * 4.95f;
                            break;
                        case 18:
                            if (nd->vib_rate_unit == RATA_VIB_BPM) {
                                nd->vib_rate_bpm = 20.0f + t * 280.0f;
                            } else {
                                nd->vib_rate_ms = 20.0f + t * 4980.0f;
                            }
                            break;
                        default: {
                            float* mp = insp_mix_ptr(nd, ws->insp_drag_slider - 9);
                            if (mp) *mp = t;
                            break;
                        }
                    }
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->eq_drag_pt >= 0) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    int ek = (ws->eq_drag_kind == 1) ? 1 : 0;
                    RataEqCurve* ec = (ek == 1) ? &nd->tonal_eq : &nd->eq;
                    int k = ws->eq_drag_pt;
                    if (k >= 0 && k < ec->num_pts) {
                        RECT pr = ws->eq_boxes[ek].plot;
                        int pw = pr.right - pr.left - 1;
                        int ph = pr.bottom - pr.top - 1;
                        if (k > 0 && k < ec->num_pts - 1 && pw > 1) {
                            float xn = (float)(x - pr.left) / (float)pw;
                            float lo = ec->pts[k - 1].x_norm + 0.008f;
                            float hi = ec->pts[k + 1].x_norm - 0.008f;
                            if (xn < lo) xn = lo;
                            if (xn > hi) xn = hi;
                            ec->pts[k].x_norm = xn;
                        }
                        if (ph > 1) {
                            float yn = (float)(pr.bottom - 1 - y) / (float)ph;
                            if (yn < 0.0f) yn = 0.0f;
                            if (yn > 1.0f) yn = 1.0f;
                            ec->pts[k].y_db = ec->y_min + yn * (ec->y_max - ec->y_min);
                        }
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (ws->panel_drag_pending) {
                if (!ws->panel_dragging &&
                    (abs(x - ws->panel_drag_start_x) >= 5 || abs(y - ws->panel_drag_start_y) >= 5)) {
                    ws->panel_dragging = true;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panning) {
                float dx = (float)(x - ws->pan_last_x);
                float dy = (float)(y - ws->pan_last_y);
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                rata_canvas_pan_by_pixels(&ws->app->cfg, &ws->anim, dx, dy);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->dragging_nodes) {
                RECT vp = get_canvas_vp(ws);
                float wx = 0.0f, wy = 0.0f;
                rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                float ddx = wx - ws->drag_origin_wx;
                float ddy = wy - ws->drag_origin_wy;
                for (int i = 0; i < RATA_MAX_NODES; ++i) {
                    if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                        ws->app->nodes[i].x = ws->drag_start_x[i] + ddx;
                        ws->app->nodes[i].y = ws->drag_start_y[i] + ddy;
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->marquee) {
                ws->marq_x1 = x;
                ws->marq_y1 = y;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->menu.open) {
                if (rata_menu_on_move(&ws->menu, x, y, ws->app)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            RECT vp = get_canvas_vp(ws);
            if (ws->modal_mode == MODAL_NONE && PtInRect(&vp, (POINT){ x, y }) &&
                !PtInRect(&ws->r_bus_panel, (POINT){ x, y }) &&
                !PtInRect(&ws->r_insp_panel, (POINT){ x, y })) {
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi)) {
                    ws->hov_pin_node = pn;
                    ws->hov_pin_in   = pin_in;
                    ws->hov_pin_idx  = pi;
                    ws->hov_wire     = -1;
                } else {
                    ws->hov_pin_node = -1;
                    ws->hov_wire     = ws->wiring ? -1 : rata_canvas_hit_wire(ws->app, vp, x, y);
                }
            } else {
                ws->hov_pin_node = -1;
                ws->hov_wire     = -1;
            }

            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (!ws) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ws->mouse_x = pt.x;
            ws->mouse_y = pt.y;
            if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                ws->modal_select_all = true;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (!ws->menu.open) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt) && PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    if (PtInRect(&ws->r_insp_vol_slider, pt)) {
                        nd->gain_db = 0.0f;
                        if (nd->gain_min_db > 0.0f) nd->gain_min_db = 0.0f;
                        if (nd->gain_max_db < 0.0f) nd->gain_max_db = 0.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_norm_slider, pt)) {
                        nd->norm_target_db = -6.0f;
                        if (nd->norm_min_db > -6.0f) nd->norm_min_db = -6.0f;
                        if (nd->norm_max_db < -6.0f) nd->norm_max_db = -6.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_pitch_slider, pt)) {
                        nd->pitch_st = 0.0f;
                        if (nd->pitch_min_st > 0.0f) nd->pitch_min_st = 0.0f;
                        if (nd->pitch_max_st < 0.0f) nd->pitch_max_st = 0.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_strict_slider, pt)) {
                        nd->at_strictness = 0.80f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_trig_slider, pt)) {
                        nd->at_midi_trig_db = -40.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_wait_slider, pt)) {
                        nd->at_midi_wait_s = 1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_vib_rate_slider, pt)) {
                        if (nd->vib_rate_unit == RATA_VIB_BPM) nd->vib_rate_bpm = 120.0f;
                        else                                   nd->vib_rate_ms  = 200.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_comp_thresh_slider, pt)) {
                        nd->comp_thresh_db = -18.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_comp_ratio_slider, pt)) {
                        nd->comp_ratio = 4.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_comp_makeup_slider, pt)) {
                        nd->comp_makeup_db = 0.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_lim_ceil_slider, pt)) {
                        nd->lim_ceiling_db = -1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    for (int m = 0; m < 7; ++m) {
                        RECT msl;
                        insp_mix_rects(ws, m, &msl, NULL);
                        if (PtInRect(&msl, pt)) {
                            float* mp = insp_mix_ptr(nd, m);
                            if (mp) *mp = 1.0f;
                            rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    for (int ek = 0; ek < 2; ++ek) {
                        RECT pr = ws->eq_boxes[ek].plot;
                        if (!PtInRect(&pr, pt)) continue;
                        RataEqCurve* ec = (ek == 1) ? &nd->tonal_eq : &nd->eq;
                        for (int k = 0; k < ec->num_pts; ++k) {
                            int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                            int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                            int dx = pt.x - px_k, dy = pt.y - py_k;
                            if (dx * dx + dy * dy <= 81) {
                                ec->pts[k].y_db = 0.0f;
                                rata_audio_sync(ws->audio);
                                rata_config_save(ws->app);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                }
                if (ws->modal_mode == MODAL_NONE &&
                    !(ws->left_open && PtInRect(&ws->r_bus_panel, pt)) &&
                    !(sni >= 0 && PtInRect(&ws->r_insp_panel, pt))) {
                    RECT vp = get_canvas_vp(ws);
                    if (PtInRect(&vp, pt)) {
                        int pn = -1, pIdx = 0; bool pin_in = false;
                        if (!rata_canvas_hit_pin(ws->app, vp, pt.x, pt.y, &pn, &pin_in, &pIdx)) {
                            int hit_n = rata_canvas_hit_node(ws->app, vp, pt.x, pt.y);
                            if (hit_n >= 0) {
                                if (ws->insp_node_idx != hit_n) ws->insp_scroll = 0;
                                ws->insp_node_idx = hit_n;
                                memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                                memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                                ws->sel_nodes[hit_n] = true;
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                }
            }
            /* Rapid second clicks on buttons/toggles/keys/tabs without double-click actions
             * must execute as normal single clicks immediately instead of waiting for double-click timeout. */
            goto handle_lbuttondown;
        }
        case WM_LBUTTONDOWN: {
        handle_lbuttondown:
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };

            if (ws->modal_mode != MODAL_NONE) {
                if (PtInRect(&ws->r_modal_ok, pt)) {
                    commit_modal(hwnd, ws);
                } else if (PtInRect(&ws->r_modal_input, pt)) {
                    ws->modal_select_all = false;
                } else if (PtInRect(&ws->r_modal_cancel, pt) || !PtInRect(&ws->r_modal_box, pt)) {
                    ws->modal_mode = MODAL_NONE;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->menu.open) {
                int target_idx = ws->menu.target_idx;
                bool consumed = false;
                RataMenuResult res = rata_menu_on_click(&ws->menu, x, y, ws->app, &consumed);
                if (res.action != RATA_ACT_NONE) {
                    apply_menu_action(hwnd, ws, res, target_idx);
                    return 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                if (consumed) return 0;
            }

            if (PtInRect(&ws->r_tb_close, pt)) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (PtInRect(&ws->r_tb_min,   pt)) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_max,   pt)) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_library, pt)) {
                ws->left_open = !ws->left_open;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_theme, pt)) {
                ws->app->cfg.theme = (ws->app->cfg.theme == RATA_THEME_DARK) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_zoom, pt)) {
                char init[16];
                snprintf(init, sizeof(init), "%d", (int)roundf(ws->app->cfg.zoom * 100.0f));
                open_modal(ws, MODAL_ZOOM, -1, init);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            /* Docked left sidebar interactions: close button, tabs, + New Bus, and drag-and-drop */
            if (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) {
                if (PtInRect(&ws->r_left_close, pt)) {
                    ws->left_open = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int t = 0; t < 5; ++t) {
                    if (PtInRect(&ws->r_panel_tabs[t], pt)) {
                        ws->left_tab = (RataLeftTab)t;
                        if (ws->left_tab == TAB_APPS) {
                            ws->last_apps_poll = GetTickCount();
                            rata_devices_enum_apps(&ws->app->devs);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
                for (int r = 0; r < ws->panel_row_cnt; ++r) {
                    if (!PtInRect(&ws->r_panel_rows[r], pt)) continue;
                    int idx = ws->panel_row_item[r];
                    if (ws->left_tab == TAB_BUSES && idx == -2) {
                        char def_name[32];
                        ws->ctx_menu_x = ws->w / 2;
                        ws->ctx_menu_y = ws->h / 2;
                        snprintf(def_name, sizeof(def_name), "RATA App %u", (unsigned)ws->app->next_bus_id);
                        open_modal(ws, MODAL_NEW_BUS, -1, def_name);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    bool have = false;
                    ws->panel_drag_dev_id[0] = L'\0';
                    ws->panel_drag_bus_id    = 0;
                    if (ws->left_tab == TAB_INPUTS && idx >= 0 && idx < (int)ws->app->devs.num_inputs) {
                        ws->panel_drag_kind = RATA_NODE_INPUT;
                        snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "%s", ws->app->devs.inputs[idx].name);
                        wcsncpy(ws->panel_drag_dev_id, ws->app->devs.inputs[idx].id, 255);
                        have = true;
                    } else if (ws->left_tab == TAB_APPS && idx >= 0 && idx < (int)ws->app->devs.num_apps) {
                        ws->panel_drag_kind = RATA_NODE_APP;
                        snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "%s", ws->app->devs.apps[idx].name);
                        swprintf(ws->panel_drag_dev_id, 256, L"APP:%ls", ws->app->devs.apps[idx].exe);
                        have = true;
                    } else if (ws->left_tab == TAB_LOOPBACKS) {
                        ws->panel_drag_kind = RATA_NODE_LOOPBACK;
                        if (idx == -1) {
                            snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "System Loopback");
                            wcsncpy(ws->panel_drag_dev_id, L"SYSTEM_LOOPBACK", 255);
                            have = true;
                        } else if (idx >= 0 && idx < (int)ws->app->devs.num_outputs) {
                            snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "LB: %s", ws->app->devs.outputs[idx].name);
                            wcsncpy(ws->panel_drag_dev_id, ws->app->devs.outputs[idx].id, 255);
                            have = true;
                        }
                    } else if (ws->left_tab == TAB_BUSES && idx >= 0 && idx < RATA_MAX_BUSES && ws->app->buses[idx].used) {
                        ws->panel_drag_kind   = RATA_NODE_BUS;
                        ws->panel_drag_bus_id = ws->app->buses[idx].id;
                        snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "%s", ws->app->buses[idx].name);
                        have = true;
                    } else if (ws->left_tab == TAB_OUTPUTS && idx >= 0 && idx < (int)ws->app->devs.num_outputs) {
                        ws->panel_drag_kind = RATA_NODE_OUTPUT;
                        snprintf(ws->panel_drag_name, sizeof(ws->panel_drag_name), "%s", ws->app->devs.outputs[idx].name);
                        wcsncpy(ws->panel_drag_dev_id, ws->app->devs.outputs[idx].id, 255);
                        have = true;
                    }
                    if (have) {
                        ws->panel_drag_pending = true;
                        ws->panel_dragging     = false;
                        ws->panel_drag_start_x = x;
                        ws->panel_drag_start_y = y;
                        SetCapture(hwnd);
                    }
                    return 0;
                }
                return 0;
            }

            /* Docked right sticky node DSP inspector interactions */
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                RataNode* nd = &ws->app->nodes[sni];
                if (PtInRect(&ws->r_insp_close, pt)) {
                    ws->insp_node_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_mute, pt)) {
                    nd->muted = !nd->muted;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (!PtInRect(&ws->r_insp_content, pt)) return 0;

                /* Node WASAPI Mode / Buffer / Sample Rate selectors */
                if (PtInRect(&ws->r_insp_sr, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SR, sni, ws->r_insp_sr, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->kind != RATA_NODE_BUS) {
                    if (PtInRect(&ws->r_insp_nd_mode, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_MODE, sni, ws->r_insp_nd_mode, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_nd_buf, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_BUF, sni, ws->r_insp_nd_buf, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* Dry/Wet sliders and percentage boxes (0..6 = Auto-Tune, Pitch, Corr EQ, Comp, Tonal EQ, Limiter, Vibrato) */
                for (int m = 0; m < 7; ++m) {
                    RECT msl, mval;
                    insp_mix_rects(ws, m, &msl, &mval);
                    float* mp = insp_mix_ptr(nd, m);
                    if (!mp) continue;
                    if (PtInRect(&mval, pt)) {
                        open_dsp_modal(ws, sni, (RataDspParamId)(DSP_PARAM_AT_MIX + m), insp_mix_title(m), (*mp) * 100.0f, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&msl, pt)) {
                        int tw = msl.right - msl.left;
                        float t = (tw > 1) ? ((float)(x - msl.left) / (float)tw) : 1.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        *mp = t;
                        ws->insp_drag_slider = 9 + m;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* 1) Tuner */
                if (PtInRect(&ws->r_insp_tuner_btn, pt)) {
                    if (!nd->tuner_on) rata_audio_prepare_node(ws->audio, sni, false, false, true);
                    nd->tuner_on = !nd->tuner_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 2) Auto-Tune */
                if (PtInRect(&ws->r_insp_at_btn, pt)) {
                    if (!nd->at_on) rata_audio_prepare_node(ws->audio, sni, true, false, false);
                    nd->at_on = !nd->at_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_at_mode, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_MODE, sni, ws->r_insp_at_mode, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->at_mode == RATA_AT_SCALE && PtInRect(&ws->r_insp_at_key, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_KEY, sni, ws->r_insp_at_key, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->at_mode == RATA_AT_SCALE && PtInRect(&ws->r_insp_at_scale, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_SCALE, sni, ws->r_insp_at_scale, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_at_strict_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_AT_STRICT, "Auto-Tune Strictness (%)", nd->at_strictness * 100.0f, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_at_strict_slider, pt)) {
                    int tw = ws->r_insp_at_strict_slider.right - ws->r_insp_at_strict_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_at_strict_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->at_strictness = t;
                    ws->insp_drag_slider = 4;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->at_mode == RATA_AT_MIDI_FILE) {
                    if (PtInRect(&ws->r_insp_at_midi_file, pt)) {
                        wchar_t fbuf[260] = L"";
                        if (nd->at_midi_path[0]) wcsncpy(fbuf, nd->at_midi_path, 259);
                        OPENFILENAMEW ofn;
                        memset(&ofn, 0, sizeof(ofn));
                        ofn.lStructSize = sizeof(ofn);
                        ofn.hwndOwner   = hwnd;
                        ofn.lpstrFilter = L"MIDI Files (*.mid;*.midi)\0*.mid;*.midi\0All Files (*.*)\0*.*\0";
                        ofn.lpstrFile   = fbuf;
                        ofn.nMaxFile    = 260;
                        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                        if (GetOpenFileNameW(&ofn)) {
                            RataMidiSeq* test_seq = rata_midi_load_file(fbuf);
                            if (test_seq) {
                                rata_midi_free_seq(test_seq);
                                wcsncpy(nd->at_midi_path, fbuf, 259);
                                nd->at_midi_path[259] = L'\0';
                                set_toast(ws, L"MIDI file loaded", 1600);
                                rata_audio_sync(ws->audio);
                                rata_config_save(ws->app);
                            } else {
                                set_toast(ws, L"Invalid or unreadable MIDI file", 2200);
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_trig_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_AT_TRIG, "Auto-Tune Trigger (dB)", nd->at_midi_trig_db, 1);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_trig_slider, pt)) {
                        int tw = ws->r_insp_at_trig_slider.right - ws->r_insp_at_trig_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->r_insp_at_trig_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->at_midi_trig_db = -60.0f + t * 60.0f;
                        ws->insp_drag_slider = 16;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_wait_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_AT_WAIT, "Silence Wait (s)", nd->at_midi_wait_s, 2);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_wait_slider, pt)) {
                        int tw = ws->r_insp_at_wait_slider.right - ws->r_insp_at_wait_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->r_insp_at_wait_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->at_midi_wait_s = 0.05f + t * 4.95f;
                        ws->insp_drag_slider = 17;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                } else if (nd->at_mode == RATA_AT_MIDI_IN) {
                    if (PtInRect(&ws->r_insp_at_midi_dev, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_MIDI_IN, sni, ws->r_insp_at_midi_dev, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                } else if (nd->at_mode == RATA_AT_KEYBOARD) {
                    if (PtInRect(&ws->r_insp_at_kbd_oct_dn, pt)) {
                        if (nd->at_kbd_oct > -2) {
                            nd->at_kbd_oct--;
                            rata_audio_clear_kbd_notes(ws->audio);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->r_insp_at_kbd_oct_up, pt)) {
                        if (nd->at_kbd_oct < 2) {
                            nd->at_kbd_oct++;
                            rata_audio_clear_kbd_notes(ws->audio);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                }

                if (PtInRect(&ws->r_insp_at_piano, pt)) {
                    uint16_t sc_mask = (nd->at_mode == RATA_AT_SCALE) ? rata_autotune_scale_mask(nd->at_scale) : 0x0FFFu;
                    int hit_pc = -1;
                    for (int pc = 0; pc < 12; ++pc) {
                        if (PtInRect(&ws->r_insp_at_piano_key[pc], pt)) {
                            hit_pc = pc;
                            break;
                        }
                    }
                    if (hit_pc >= 0) {
                        bool allowed_in_mode = true;
                        if (nd->at_mode == RATA_AT_SCALE) {
                            int deg = ((hit_pc - nd->at_key) % 12 + 12) % 12;
                            allowed_in_mode = ((sc_mask & (1u << deg)) != 0u);
                        }
                        if (allowed_in_mode) {
                            uint16_t cur_mask = (nd->at_note_mask & 0x0FFFu);
                            if (cur_mask == 0u) cur_mask = 0x0FFFu;
                            uint16_t next_mask = cur_mask ^ (uint16_t)(1u << hit_pc);
                            /* Keep at least 1 active note available inside the active mode/scale */
                            bool any_left = false;
                            for (int pc = 0; pc < 12; ++pc) {
                                if ((next_mask & (1u << pc)) == 0u) continue;
                                if (nd->at_mode == RATA_AT_CHROMATIC) { any_left = true; break; }
                                int deg = ((pc - nd->at_key) % 12 + 12) % 12;
                                if ((sc_mask & (1u << deg)) != 0u) { any_left = true; break; }
                            }
                            if (any_left) {
                                nd->at_note_mask = next_mask;
                                rata_audio_sync(ws->audio);
                                rata_config_save(ws->app);
                                InvalidateRect(hwnd, NULL, FALSE);
                            }
                        }
                    }
                    return 0;
                }

                /* 3) Vibrato */
                if (PtInRect(&ws->r_insp_vib_btn, pt)) {
                    if (!nd->vib_on) rata_audio_prepare_vibrato(ws->audio, sni);
                    nd->vib_on = !nd->vib_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vib_unit, pt)) {
                    nd->vib_rate_unit = (nd->vib_rate_unit == RATA_VIB_BPM) ? RATA_VIB_MS : RATA_VIB_BPM;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vib_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MIN, "Vibrato Min (st)", nd->vib_min_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vib_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MAX, "Vibrato Max (st)", nd->vib_max_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vib_rate_val, pt)) {
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Rate (BPM, 1/4)", nd->vib_rate_bpm, 0);
                    } else {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Period (ms)", nd->vib_rate_ms, 0);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vib_rate_slider, pt)) {
                    int tw = ws->r_insp_vib_rate_slider.right - ws->r_insp_vib_rate_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_vib_rate_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        nd->vib_rate_bpm = 20.0f + t * 280.0f;
                    } else {
                        nd->vib_rate_ms = 20.0f + t * 4980.0f;
                    }
                    ws->insp_drag_slider = 18;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4) Pitch */
                if (PtInRect(&ws->r_insp_pitch_btn, pt)) {
                    if (!nd->pitch_on) rata_audio_prepare_node(ws->audio, sni, false, true, false);
                    nd->pitch_on = !nd->pitch_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_pitch_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_PITCH_VAL, "Pitch Shift (st)", nd->pitch_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_pitch_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_PITCH_MIN, "Pitch Min Bound (st)", nd->pitch_min_st, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_pitch_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_PITCH_MAX, "Pitch Max Bound (st)", nd->pitch_max_st, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_pitch_slider, pt)) {
                    int tw = ws->r_insp_pitch_slider.right - ws->r_insp_pitch_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_pitch_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->pitch_st = nd->pitch_min_st + t * (nd->pitch_max_st - nd->pitch_min_st);
                    ws->insp_drag_slider = 3;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4) & 6) Shared Corrective EQ (0) and Tonal EQ (1) */
                for (int ek = 0; ek < 2; ++ek) {
                    RataEqUiBoxes* bx = &ws->eq_boxes[ek];
                    RataEqCurve* ec = (ek == 1) ? &nd->tonal_eq : &nd->eq;
                    RataDspParamId pbase = (ek == 1) ? DSP_PARAM_TEQ_YMAX : DSP_PARAM_EQ_YMAX;
                    const char* lbl = (ek == 1) ? "Tonal EQ" : "Corrective EQ";
                    if (PtInRect(&bx->btn, pt)) {
                        ec->enabled = !ec->enabled;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->reset, pt)) {
                        bool was_en = ec->enabled;
                        rata_eq_init_default(ec);
                        ec->enabled = was_en;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->ymax, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Max Gain (dB)", lbl);
                        open_dsp_modal(ws, sni, pbase + 0, tbuf, ec->y_max, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->ymin, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Min Gain (dB)", lbl);
                        open_dsp_modal(ws, sni, pbase + 1, tbuf, ec->y_min, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->xmin, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Min Freq (Hz)", lbl);
                        open_dsp_modal(ws, sni, pbase + 2, tbuf, ec->x_min, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->xmax, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Max Freq (Hz)", lbl);
                        open_dsp_modal(ws, sni, pbase + 3, tbuf, ec->x_max, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->plot, pt)) {
                        RECT pr = bx->plot;
                        int hit_k = -1, best_d2 = 100;
                        for (int k = 0; k < ec->num_pts; ++k) {
                            int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                            int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                            int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                            if (d2 <= best_d2) { best_d2 = d2; hit_k = k; }
                        }
                        if (hit_k < 0 && ec->num_pts < RATA_EQ_MAX_PTS) {
                            int pw = pr.right - pr.left - 1;
                            int ph = pr.bottom - pr.top - 1;
                            float xn = (pw > 1) ? ((float)(x - pr.left) / (float)pw) : 0.5f;
                            float yn = (ph > 1) ? ((float)(pr.bottom - 1 - y) / (float)ph) : 0.5f;
                            if (xn < 0.01f) xn = 0.01f;
                            if (xn > 0.99f) xn = 0.99f;
                            if (yn < 0.0f) yn = 0.0f;
                            if (yn > 1.0f) yn = 1.0f;
                            float ydb = ec->y_min + yn * (ec->y_max - ec->y_min);
                            int ins = 1;
                            while (ins < ec->num_pts && ec->pts[ins].x_norm < xn) ins++;
                            for (int m = ec->num_pts; m > ins; --m) ec->pts[m] = ec->pts[m - 1];
                            ec->pts[ins] = (RataEqPoint){ xn, ydb };
                            ec->num_pts++;
                            hit_k = ins;
                            rata_audio_sync(ws->audio);
                        }
                        if (hit_k >= 0) {
                            ws->eq_drag_kind = ek;
                            ws->eq_drag_pt   = hit_k;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                }

                /* 5) Compressor */
                if (PtInRect(&ws->r_insp_comp_btn, pt)) {
                    nd->comp_on = !nd->comp_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_comp_thresh_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_THRESH, "Comp Threshold (dB)", nd->comp_thresh_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_comp_ratio_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_RATIO, "Comp Ratio (:1)", nd->comp_ratio, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_comp_att_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_ATT, "Comp Attack (ms)", nd->comp_attack_ms, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_comp_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_REL, "Comp Release (ms)", nd->comp_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_comp_makeup_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_MAKEUP, "Comp Makeup (dB)", nd->comp_makeup_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_comp_thresh_slider, pt) ||
                    PtInRect(&ws->r_insp_comp_ratio_slider, pt) ||
                    PtInRect(&ws->r_insp_comp_makeup_slider, pt)) {
                    RECT tr; int sid;
                    if (PtInRect(&ws->r_insp_comp_thresh_slider, pt))      { tr = ws->r_insp_comp_thresh_slider; sid = 5; }
                    else if (PtInRect(&ws->r_insp_comp_ratio_slider, pt))  { tr = ws->r_insp_comp_ratio_slider;  sid = 6; }
                    else                                                   { tr = ws->r_insp_comp_makeup_slider; sid = 7; }
                    int tw = tr.right - tr.left;
                    float t = (tw > 1) ? ((float)(x - tr.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    if (sid == 5)      nd->comp_thresh_db = -60.0f + t * 60.0f;
                    else if (sid == 6) nd->comp_ratio     = 1.0f + t * 19.0f;
                    else               nd->comp_makeup_db = -12.0f + t * 36.0f;
                    ws->insp_drag_slider = sid;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 7) Limiter */
                if (PtInRect(&ws->r_insp_lim_btn, pt)) {
                    nd->lim_on = !nd->lim_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_lim_ceil_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_CEIL, "Limiter Ceiling (dB)", nd->lim_ceiling_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_lim_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_REL, "Limiter Release (ms)", nd->lim_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->r_insp_lim_ceil_slider, pt)) {
                    int tw = ws->r_insp_lim_ceil_slider.right - ws->r_insp_lim_ceil_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_lim_ceil_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->lim_ceiling_db = -24.0f + t * 24.0f;
                    ws->insp_drag_slider = 8;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 8) Volume & Normalize */
                if (PtInRect(&ws->r_insp_vol_btn, pt)) {
                    nd->vol_on = !nd->vol_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vol_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_VAL, "Volume (dB)", nd->gain_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vol_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MIN, "Volume Min Bound (dB)", nd->gain_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vol_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MAX, "Volume Max Bound (dB)", nd->gain_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_vol_slider, pt)) {
                    int tw = ws->r_insp_vol_slider.right - ws->r_insp_vol_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_vol_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->vol_on  = true;
                    nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                    ws->insp_drag_slider = 1;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_norm_btn, pt)) {
                    nd->norm_on = !nd->norm_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_norm_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_VAL, "Normalize Target (dB)", nd->norm_target_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_norm_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MIN, "Normalize Min Bound (dB)", nd->norm_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_norm_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MAX, "Normalize Max Bound (dB)", nd->norm_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_norm_slider, pt)) {
                    int tw = ws->r_insp_norm_slider.right - ws->r_insp_norm_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->r_insp_norm_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->norm_target_db = nd->norm_min_db + t * (nd->norm_max_db - nd->norm_min_db);
                    if (nd->norm_target_db > 0.0f) nd->norm_target_db = 0.0f;
                    ws->insp_drag_slider = 2;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                return 0;
            }

            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                /* 1) Pin hit -> ALWAYS start wiring first so panning/nodes never interfere */
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi)) {
                    ws->wiring         = true;
                    ws->wire_src_node  = pn;
                    ws->wire_src_is_in = pin_in;
                    ws->wire_src_pin   = pi;
                    SetCapture(hwnd);
                    SetCursor(LoadCursor(NULL, IDC_CROSS));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool shift = (GetKeyState(VK_SHIFT)   & 0x8000) != 0;

                /* 2) Ctrl + Left-drag -> marquee box selection of nodes & wires (Ctrl+Click toggles single item) */
                if (ctrl) {
                    if (!shift) {
                        /* Only preserve existing selection if clicking directly on an item to toggle it */
                        int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                        int hit_w = (hit_n < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;
                        if (hit_n < 0 && hit_w < 0) {
                            memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                            memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        }
                    }
                    ws->marquee = true;
                    ws->marq_x0 = ws->marq_x1 = x;
                    ws->marq_y0 = ws->marq_y1 = y;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3) Node hit -> select & drag node(s) */
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                if (hit_n >= 0) {
                    if (shift) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else if (!ws->sel_nodes[hit_n]) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        ws->sel_nodes[hit_n] = true;
                    }
                    if (ws->sel_nodes[hit_n]) {
                        ws->dragging_nodes = true;
                        rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &ws->drag_origin_wx, &ws->drag_origin_wy);
                        for (int i = 0; i < RATA_MAX_NODES; ++i) {
                            ws->drag_start_x[i] = ws->app->nodes[i].x;
                            ws->drag_start_y[i] = ws->app->nodes[i].y;
                        }
                        SetCapture(hwnd);
                        SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4) Wire hit -> select wire */
                int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                if (hit_w >= 0) {
                    if (shift) {
                        ws->sel_wires[hit_w] = !ws->sel_wires[hit_w];
                    } else {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        ws->sel_wires[hit_w] = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 5) Empty canvas simple drag -> clear selection & pan map */
                if (!shift) {
                    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                }
                ws->panning    = true;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            if (ws->menu.open) rata_menu_close(&ws->menu);
            RECT vp = get_canvas_vp(ws);
            if (ws->modal_mode == MODAL_NONE && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
                ws->panning    = true;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);

            if (ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0) {
                ws->insp_drag_slider = 0;
                ws->eq_drag_pt       = -1;
                ReleaseCapture();
                rata_audio_sync(ws->audio);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panel_drag_pending) {
                bool drop = ws->panel_dragging;
                ws->panel_drag_pending = false;
                ws->panel_dragging     = false;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                RECT vp = get_canvas_vp(ws);
                POINT pt = { x, y };
                if (drop && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
                    add_node_at_screen(ws, ws->panel_drag_kind, ws->panel_drag_name,
                                       ws->panel_drag_dev_id, ws->panel_drag_bus_id, x, y);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->wiring) {
                RECT vp = get_canvas_vp(ws);
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi) &&
                    pn != ws->wire_src_node && pin_in != ws->wire_src_is_in) {
                    bool added = false;
                    if (!ws->wire_src_is_in && pin_in) {
                        added = rata_canvas_add_wire(ws->app, ws->wire_src_node, ws->wire_src_pin, pn, pi);
                    } else if (ws->wire_src_is_in && !pin_in) {
                        added = rata_canvas_add_wire(ws->app, pn, pi, ws->wire_src_node, ws->wire_src_pin);
                    }
                    if (added) {
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                    }
                }
                ws->wiring       = false;
                ws->hov_pin_node = -1;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->dragging_nodes) {
                ws->dragging_nodes = false;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panning) {
                ws->panning = false;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->marquee) {
                RECT mr = norm_rect(ws->marq_x0, ws->marq_y0, x, y);
                RECT vp = get_canvas_vp(ws);
                if (mr.right - mr.left > 3 || mr.bottom - mr.top > 3) {
                    for (int i = 0; i < RATA_MAX_NODES; ++i) {
                        if (rata_canvas_node_hits_rect(ws->app, vp, i, mr)) ws->sel_nodes[i] = true;
                    }
                    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                        if (rata_canvas_wire_hits_rect(ws->app, vp, w, mr)) ws->sel_wires[w] = true;
                    }
                } else {
                    /* Ctrl+Click without drag toggles single node or wire */
                    int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                    if (hit_n >= 0) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else {
                        int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                        if (hit_w >= 0) ws->sel_wires[hit_w] = !ws->sel_wires[hit_w];
                    }
                }
                ws->marquee = false;
                ReleaseCapture();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_MBUTTONUP: {
            if (!ws) break;
            if (ws->panning) {
                ws->panning = false;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (!ws || ws->modal_mode != MODAL_NONE || ws->panning || ws->dragging_nodes || ws->wiring || ws->marquee) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->ctx_menu_x = x;
            ws->ctx_menu_y = y;

            /* 1) Right-click on any Bus row in the left Buses floating panel */
            /* 1) Right-click inside left sidebar (Buses menu) or right inspector (EQ delete point) */
            if (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) {
                if (ws->left_tab == TAB_BUSES) {
                    for (int r = 0; r < ws->panel_row_cnt; ++r) {
                        if (ws->panel_row_item[r] >= 0 && PtInRect(&ws->r_panel_rows[r], pt)) {
                            int bi = ws->panel_row_item[r];
                            rata_menu_open_ctx(&ws->menu, RATA_GRP_BUS_CTX, bi, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                }
                return 0;
            }
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                if (PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    for (int ek = 0; ek < 2; ++ek) {
                        RECT pr = ws->eq_boxes[ek].plot;
                        RataEqCurve* ec = (ek == 1) ? &nd->tonal_eq : &nd->eq;
                        if (PtInRect(&pr, pt) && ec->num_pts > 2) {
                            for (int k = 1; k < ec->num_pts - 1; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                                if (d2 <= 100) {
                                    for (int m = k; m + 1 < ec->num_pts; ++m) ec->pts[m] = ec->pts[m + 1];
                                    ec->num_pts--;
                                    rata_audio_sync(ws->audio);
                                    rata_config_save(ws->app);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                            }
                        }
                    }
                }
                return 0;
            }

            /* 2) Right-click on Node, Wire, or Canvas background (preserve multi-selection!) */
            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                int hit_w = (hit_n < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;

                if (hit_n >= 0 || hit_w >= 0) {
                    bool clicked_selected = (hit_n >= 0 && ws->sel_nodes[hit_n]) ||
                                            (hit_w >= 0 && ws->sel_wires[hit_w]);
                    if (!clicked_selected) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        if (hit_n >= 0) ws->sel_nodes[hit_n] = true;
                        else            ws->sel_wires[hit_w] = true;
                    }

                    int sel_n_cnt = 0, sel_w_cnt = 0, single_w = -1;
                    bool any_unmuted = false;
                    for (int i = 0; i < RATA_MAX_NODES; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                            sel_n_cnt++;
                            if (!ws->app->nodes[i].muted) any_unmuted = true;
                        }
                    }
                    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w]) {
                            sel_w_cnt++;
                            single_w = w;
                            if (!ws->app->wires[w].muted) any_unmuted = true;
                        }
                    }

                    if (sel_n_cnt == 0 && sel_w_cnt == 1 && single_w >= 0) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_WIRE_CTX, single_w, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    } else {
                        rata_menu_open_sel_ctx(&ws->menu, sel_n_cnt > 0, any_unmuted, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                rata_devices_enum(&ws->app->devs);
                rata_menu_open(&ws->menu, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!ws || ws->modal_mode != MODAL_NONE) break;
            if (ws->menu.open) rata_menu_close(&ws->menu);

            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            short delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) {
                int step = (delta > 0) ? -1 : 1;
                ws->tab_scroll[ws->left_tab] += step;
                if (ws->tab_scroll[ws->left_tab] < 0) ws->tab_scroll[ws->left_tab] = 0;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                int step = (delta > 0) ? -42 : 42;
                ws->insp_scroll += step;
                if (ws->insp_scroll < 0) ws->insp_scroll = 0;
                if (ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            RECT vp = get_canvas_vp(ws);
            if (!PtInRect(&vp, pt)) {
                pt.x = (vp.left + vp.right) / 2;
                pt.y = (vp.top  + vp.bottom) / 2;
            }

            float step = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.05f : 0.10f;
            float new_z = ws->app->cfg.zoom + ((delta > 0) ? step : -step);
            new_z = roundf(new_z / step) * step;
            rata_canvas_zoom_at_screen(&ws->app->cfg, &ws->anim, vp, (float)pt.x, (float)pt.y, new_z);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!ws) break;
            if (ws->modal_mode != MODAL_NONE) {
                if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'A') {
                    ws->modal_select_all = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (wp == VK_DELETE) {
                    if (ws->modal_select_all) {
                        ws->modal_buf[0] = '\0';
                        ws->modal_select_all = false;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    ws->modal_mode = MODAL_NONE;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            } else {
                if (handle_kbd_midi_key(hwnd, ws, wp, lp, true)) {
                    return 0;
                }
                if (wp == VK_DELETE) {
                    bool changed = false;
                    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w]) {
                            ws->app->wires[w].used = false;
                            ws->sel_wires[w] = false;
                            changed = true;
                        }
                    }
                    for (int i = 0; i < RATA_MAX_NODES; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                            delete_node_and_wires(ws, i);
                            changed = true;
                        }
                    }
                    if (changed) {
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (wp == 'M') {
                    bool any_unmuted = false;
                    for (int i = 0; i < RATA_MAX_NODES; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i] && !ws->app->nodes[i].muted) any_unmuted = true;
                    }
                    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w] && !ws->app->wires[w].muted) any_unmuted = true;
                    }
                    bool changed = false;
                    for (int i = 0; i < RATA_MAX_NODES; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                            ws->app->nodes[i].muted = any_unmuted;
                            changed = true;
                        }
                    }
                    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w]) {
                            ws->app->wires[w].muted = any_unmuted;
                            changed = true;
                        }
                    }
                    if (changed) {
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    if (ws->panel_drag_pending) {
                        ws->panel_drag_pending = false;
                        ws->panel_dragging = false;
                        ReleaseCapture();
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (ws->wiring)  { ws->wiring = false; ReleaseCapture(); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                    if (ws->marquee) { ws->marquee = false; ReleaseCapture(); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                    if (ws->menu.open) { rata_menu_close(&ws->menu); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                }
            }
            break;
        }
        case WM_KEYUP: {
            if (ws && ws->modal_mode == MODAL_NONE) {
                if (handle_kbd_midi_key(hwnd, ws, wp, lp, false)) {
                    return 0;
                }
            }
            break;
        }
        case WM_KILLFOCUS:
            if (ws && ws->audio) {
                rata_audio_clear_kbd_notes(ws->audio);
            }
            break;
        case WM_CHAR: {
            if (!ws) break;
            wchar_t ch = (wchar_t)wp;
            if (ws->modal_mode != MODAL_NONE) {
                if (ch == 1) {
                    ws->modal_select_all = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (ch == L'\r') {
                    commit_modal(hwnd, ws);
                } else if (ch == 27) {
                    ws->modal_mode = MODAL_NONE;
                } else if (ch == L'\b') {
                    if (ws->modal_select_all) {
                        ws->modal_buf[0] = '\0';
                        ws->modal_select_all = false;
                    } else {
                        size_t len = strlen(ws->modal_buf);
                        if (len > 0) ws->modal_buf[len - 1] = '\0';
                    }
                } else if (ch >= 32 && ch < 127) {
                    bool allow = false;
                    if (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) {
                        allow = (ch >= L'0' && ch <= L'9');
                    } else if (ws->modal_mode == MODAL_DSP_VAL) {
                        allow = ((ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'.');
                    } else {
                        allow = (ch != L'=' && ch != L'[' && ch != L']');
                    }
                    if (allow) {
                        if (ws->modal_select_all) {
                            ws->modal_buf[0] = '\0';
                            ws->modal_select_all = false;
                        }
                        size_t max_len = (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) ? 3u : 44u;
                        size_t len = strlen(ws->modal_buf);
                        if (len < max_len) {
                            ws->modal_buf[len]     = (char)ch;
                            ws->modal_buf[len + 1] = '\0';
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            if (ws) save_window_placement(hwnd, ws->app);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (ws) {
                KillTimer(hwnd, RATA_TIMER_ANIM);
                KillTimer(hwnd, RATA_TIMER_DEV_REFRESH);
                MSG dm;
                while (PeekMessageW(&dm, hwnd, RATA_MSG_DEV_READY, RATA_MSG_DEV_READY, PM_REMOVE)) {
                    free((void*)dm.lParam);
                }
                if (ws->audio)   { rata_audio_stop(ws->audio);         ws->audio   = NULL; }
                if (ws->watcher) { rata_devices_watch_stop(ws->watcher); ws->watcher = NULL; }
                rata_config_save(ws->app);
                free_bg_images(ws);
                rata_surface_free(&ws->surf);
                if (ws->f_title) DeleteObject(ws->f_title);
                if (ws->f_bold)  DeleteObject(ws->f_bold);
                if (ws->f_reg)   DeleteObject(ws->f_reg);
                if (ws->f_sm)    DeleteObject(ws->f_sm);
                free(ws);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int rata_run_app(RataAppState* state, HINSTANCE hinst, int nCmdShow) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = rata_wnd_proc;
    wc.hInstance     = hinst;
    wc.hIcon         = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hIconSm       = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"RataMainWndClass";
    if (!RegisterClassExW(&wc)) return 1;

    RataWinState* ws = (RataWinState*)calloc(1, sizeof(RataWinState));
    if (!ws) return 1;
    ws->app = state;

    int x = state->cfg.win_pos_valid ? state->cfg.win_x : CW_USEDEFAULT;
    int y = state->cfg.win_pos_valid ? state->cfg.win_y : CW_USEDEFAULT;
    int w = state->cfg.win_w;
    int h = state->cfg.win_h;

    if (state->cfg.win_pos_valid) {
        RECT r = { x, y, x + w, y + h };
        HMONITOR hm = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            if (x > mi.rcWork.right - 120) x = mi.rcWork.left + 80;
            if (y > mi.rcWork.bottom - 80) y = mi.rcWork.top  + 60;
            if (x + w < mi.rcWork.left + 120) x = mi.rcWork.left + 80;
            if (y + h < mi.rcWork.top  + 80)  y = mi.rcWork.top  + 60;
        }
    }

    HWND hwnd = CreateWindowExW(
        0,
        L"RataMainWndClass",
        L"RATA",
        WS_OVERLAPPEDWINDOW,
        x, y, w, h,
        NULL, NULL, hinst, ws
    );
    if (!hwnd) {
        free(ws);
        return 1;
    }

    if (state->cfg.win_max) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    } else {
        ShowWindow(hwnd, (nCmdShow == SW_HIDE) ? SW_SHOW : nCmdShow);
    }
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
