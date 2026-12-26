/* The main window: its procedure, painting, map navigation, screenshots, undo, projects and the device lists.
   Its other parts are in rata_win_*.c, which share ui/rata_win.h. */
#include "ui/rata_win.h"

float clampf_ui(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* As wide as the user made it, leaving room for the map */
int insp_width(const RataWinState* ws) {
    int w = ws->app->cfg.insp_w, room = ws->w - 360;
    if (w > room)             w = room;
    if (w > RATA_RIGHT_MAX_W) w = RATA_RIGHT_MAX_W;
    return w < RATA_RIGHT_MIN_W ? RATA_RIGHT_MIN_W : w;
}

void release_mouse(RataWinState* ws) {
    ws->releasing_mouse = true;
    ReleaseCapture();
    ws->releasing_mouse = false;
}

/* Dry/Wet controls of the Audio Processor types that have one (indices match DSP_PARAM_*_MIX) */
#define RATA_INSP_MIX_N 4

float* insp_mix_ptr(RataNode* nd, int idx) {
    if (!nd) return NULL;
    switch (idx) {
        case 0: return &nd->eq.mix;
        case 1: return &nd->comp_mix;
        case 2: return &nd->lim_mix;
        case 3: return &nd->vib_mix;
        default: return NULL;
    }
}

static void insp_mix_rects(const RataWinState* ws, int idx, RECT* out_sl, RECT* out_val) {
    RECT sl = {0}, vr = {0};
    switch (idx) {
        case 0: sl = ws->ih.eq_box.mix_slider;   vr = ws->ih.eq_box.mix_val;   break;
        case 1: sl = ws->ih.r_insp_comp_mix_slider;   vr = ws->ih.r_insp_comp_mix_val;   break;
        case 2: sl = ws->ih.r_insp_lim_mix_slider;    vr = ws->ih.r_insp_lim_mix_val;    break;
        case 3: sl = ws->ih.r_insp_vib_mix_slider;    vr = ws->ih.r_insp_vib_mix_val;    break;
        default: break;
    }
    if (out_sl)  *out_sl  = sl;
    if (out_val) *out_val = vr;
}

static const char* insp_mix_title(int idx) {
    static const char* kTitles[RATA_INSP_MIX_N] = {
        "EQ Dry/Wet (%)",
        "Compressor Dry/Wet (%)", "Limiter Dry/Wet (%)", "Vibrato Dry/Wet (%)"
    };
    return (idx >= 0 && idx < RATA_INSP_MIX_N) ? kTitles[idx] : "Dry/Wet (%)";
}
/* UTF-8 -> wide for labels (four rotating buffers: several may be used in one call) */
const wchar_t* wtxt(const char* s) {
    static wchar_t buf[4][96];
    static int k = 0;
    k = (k + 1) & 3;
    buf[k][0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, buf[k], 96);
    return buf[k];
}
void free_bg_images(RataWinState* ws) {
    if (!ws) return;
    free(ws->bg_src_px);    ws->bg_src_px = NULL;
    free(ws->bg_scaled_px); ws->bg_scaled_px = NULL;
    ws->bg_src_w = ws->bg_src_h = 0;
    ws->bg_scaled_w = ws->bg_scaled_h = 0;
}

bool load_bg_image_file(RataWinState* ws, const wchar_t* path) {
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
#define RATA_ENUM_ALL     2   /* and the audio devices */

typedef struct DevEnumJob { HWND hwnd; LONG what; } DevEnumJob;

static DWORD WINAPI dev_enum_worker_proc(LPVOID param) {
    DevEnumJob job = *(DevEnumJob*)param;
    free(param);
    RataDeviceList* dl = (RataDeviceList*)calloc(1, sizeof(RataDeviceList));
    if (dl) {
        if (job.what == RATA_ENUM_ALL) rata_devices_enum(dl);
        else                           rata_devices_enum_apps(dl);   /* reads the screens too */
    }
    /* Without a list too: the window has to know this one is over */
    if (!PostMessageW(job.hwnd, RATA_MSG_DEV_READY, (WPARAM)job.what, (LPARAM)dl)) free(dl);
    return 0;
}

void start_async_dev_enum(HWND hwnd, RataWinState* ws, LONG what) {
    if (!hwnd || !ws) return;
    if (InterlockedCompareExchange(&ws->dev_enum_busy, 1, 0) != 0) {
        /* A device may come after the running one looked: once more when it is done */
        if (what > ws->dev_enum_again) ws->dev_enum_again = what;
        return;
    }
    DevEnumJob* job = (DevEnumJob*)malloc(sizeof(DevEnumJob));
    HANDLE th = NULL;
    if (job) {
        job->hwnd = hwnd;
        job->what = what;
        th = CreateThread(NULL, 0, dev_enum_worker_proc, job, 0, NULL);
    }
    if (th) {
        CloseHandle(th);
    } else {
        free(job);
        InterlockedExchange(&ws->dev_enum_busy, 0);
    }
}

/* A finished list into the state; true when something in it changed */
static bool take_device_list(RataWinState* ws, RataDeviceList* dl) {
    RataDeviceList* d = &ws->app->devs;
    if (memcmp(d, dl, sizeof(*d)) == 0) return false;
    memcpy(d, dl, sizeof(*d));
    return true;
}

static void ensure_bg_cover_cache(RataWinState* ws, int vw, int vh) {
    if (!ws || !ws->bg_src_px || ws->bg_src_w <= 0 || ws->bg_src_h <= 0 || vw <= 0 || vh <= 0) return;
    if (ws->bg_scaled_px && ws->bg_scaled_w == vw && ws->bg_scaled_h == vh) return;
    ws->bg_ver++;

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

void set_toast(RataWinState* ws, const wchar_t* msg, DWORD ms) {
    if (!ws || !msg) return;
    wcsncpy(ws->toast, msg, 127);
    ws->toast[127] = L'\0';
    ws->toast_until = GetTickCount() + ms;
}

int get_active_insp_node(const RataWinState* ws) {
    if (!ws || !ws->app) return -1;
    int idx = ws->insp_node_idx;
    if (idx < 0 || idx >= RATA_MAX_NODES || !ws->app->nodes[idx].used) return -1;
    if (rata_variant_is_special(ws->app->nodes[idx].kind)) return -1;   /* no settings: double-click opens it */
    return idx;
}

/* The whole map area between the title and status bars */
RECT get_base_vp(const RataWinState* ws) {
    int bottom = ws->h - RATA_SB_H;
    if (bottom < RATA_TB_H) bottom = RATA_TB_H;
    return (RECT){ 0, RATA_TB_H, ws->w, bottom };
}

/* The map being worked on: the main map, or the inside of the open variant in its panel */
RECT get_canvas_vp(const RataWinState* ws) {
    if (ws->app && ws->app->map_scope && ws->vpanel.map.right > ws->vpanel.map.left) return ws->vpanel.map;
    return get_base_vp(ws);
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

void delete_node_and_wires(RataWinState* ws, int node_idx) {
    if (!ws || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    RataAppState* st = ws->app;
    if (st->nodes[node_idx].kind == RATA_NODE_EXPORT) {
        rata_export_stop(node_idx);   /* files are finalized in the background */
    }
    if (st->nodes[node_idx].kind == RATA_NODE_STREAM) rata_stream_stop(node_idx);
    st->nodes[node_idx].used = false;
    ws->sel_nodes[node_idx]  = false;
    if (ws->insp_node_idx == node_idx) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        if (st->wires[w].used && (st->wires[w].src_node == node_idx || st->wires[w].dst_node == node_idx)) {
            st->wires[w].used = false;
            ws->sel_wires[w]  = false;
        }
    }
    /* Its node and setting notes go with it */
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (nt->used && nt->kind != RATA_NOTE_MAP && nt->node == node_idx) {
            nt->used = false;
            ws->sel_notes[n] = false;
        }
    }
    if (ws->notes_ui.open_node == node_idx)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node == node_idx) ws->notes_ui.open_param_node = -1;
}

typedef struct BridgeEnd {
    int      node, pin;        /* the other end (a Variant / Variant In / Out pin for a port wire) */
    int      bpin;             /* the pin of the deleted node */
    bool     muted;
    RataWire props;            /* outgoing ends: the settings the joined wire keeps */
} BridgeEnd;

bool is_sidechain_pin(const RataAppState* st, int node, int in_pin) {
    return in_pin == 2 && node >= 0 && node < RATA_MAX_NODES && rata_node_has_sidechain(&st->nodes[node]);
}

void bridge_node(RataAppState* st, int b) {
    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, b, &nin, &nout);
    if (nin <= 0 || nout <= 0) return;
    static BridgeEnd ins[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES], outs[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    int ni = 0, no = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived) continue;
        if (wr->dst_node == b && wr->src_node != b) {
            if (is_sidechain_pin(st, b, wr->dst_pin)) continue;   /* never heard: nothing to join */
            BridgeEnd e = { wr->src_node, wr->src_pin, wr->dst_pin, wr->muted, *wr };
            ins[ni++] = e;
        } else if (wr->src_node == b && wr->dst_node != b) {
            BridgeEnd e = { wr->dst_node, wr->dst_pin, wr->src_pin, wr->muted, *wr };
            outs[no++] = e;
        }
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int sn, sp, dn, dp;
        if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) continue;
        const RataWire* pr = &st->pwires[i].props;
        if (dn == b && sn != b && is_sidechain_pin(st, b, dp)) continue;
        if (dn == b && sn != b) { BridgeEnd e = { sn, sp, dp, pr->muted, *pr }; ins[ni++] = e; }
        else if (sn == b && dn != b) { BridgeEnd e = { dn, dp, sp, pr->muted, *pr }; outs[no++] = e; }
        else continue;
        st->pwires[i].used = false;
    }
    /* Its own wires go first: an input that takes a single one (pictures) has to be free for the new one */
    for (int w = 0; w < rata_top.wires; ++w) if (st->wires[w].used && (st->wires[w].src_node == b || st->wires[w].dst_node == b)) st->wires[w].used = false;
    for (int i = 0; i < ni; ++i) {
        int k = ins[i].bpin % nout;
        for (int o = 0; o < no; ++o) {
            if (outs[o].bpin != k) continue;
            const BridgeEnd* a = &ins[i];
            const BridgeEnd* c = &outs[o];
            bool a_port = rata_variant_is_special(st->nodes[a->node].kind);
            bool c_port = rata_variant_is_special(st->nodes[c->node].kind);
            if (!a_port && !c_port) {
                RataWire nw = c->props;
                nw.src_node = a->node;
                nw.src_pin  = a->pin;
                nw.dst_node = c->node;
                nw.dst_pin  = c->pin;
                nw.muted    = a->muted || c->muted;
                add_wire_copy(st, &nw);
            } else {
                rata_variant_connect_pins(st, a->node, a->pin, c->node, c->pin, NULL);
            }
        }
    }
}

/* The node is becoming one without a Sidechain input: its wires there go */
void drop_sidechain(RataWinState* ws, int node) {
    RataAppState* st = ws->app;
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || wr->dst_node != node || wr->dst_pin != 2) continue;
        if (!wr->derived) n++;
        wr->used = false;
        ws->sel_wires[w] = false;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        bool node_in = p->inner ? (p->side == 0) : (p->side == 1);
        if (!p->used || p->node != node || !node_in || p->node_pin != 2) continue;
        p->used = false;
        ws->sel_pwires[i] = false;
        n++;
    }
    if (n) set_toast(ws, L"This processor has no Sidechain input: its wires there were removed", 2600);
}

/* Something goes into a selected node and out of it again: deleting it can join what it leaves apart */
static bool selection_joins(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i] || rata_variant_is_special(st->nodes[i].kind)) continue;
        bool in = false, out = false;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];   /* the ones made from port wires count too */
            if (!wr->used) continue;
            if (wr->dst_node == i && !is_sidechain_pin(st, i, wr->dst_pin)) in = true;
            if (wr->src_node == i) out = true;
        }
        for (int k = 0; k < rata_top.pwires; ++k) {
            int sn, sp, dn, dp;
            if (!st->pwires[k].used || st->pwires[k].parked || !rata_variant_pwire_ends(st, k, &sn, &sp, &dn, &dp)) continue;
            if (dn == i && !is_sidechain_pin(st, i, dp)) in = true;
            if (sn == i) out = true;
        }
        if (in && out) return true;
    }
    return false;
}

/* Deletes the selected nodes (join: their wires joined across, see bridge_node), the selected wires
   that touch none of them and the selected map notes. A selected Variant node dissolves its
   variant; Variant In / Out stay (they belong to the variant). */
/* Out of what is about to be deleted: the own Group Voice, which is only hidden, and what someone else is holding */
static void delete_spare(RataWinState* ws) {
    for (int i = 0; ws->share && i < rata_top.nodes; ++i) {
        if (!ws->sel_nodes[i] || !ws->app->nodes[i].used) continue;
        const int who = rata_share_held(ws->share, i, 0u, true);
        if (ws->app->nodes[i].kind == RATA_NODE_VOICE) {
            ws->app->nodes[i].hidden = true;
            set_toast(ws, L"Hidden. The map's menu, Shared Workspace, brings it back", 3000);
        } else if (who >= 0) {
            set_toast(ws, L"What someone else is changing stays", 2400);
        } else continue;
        ws->sel_nodes[i] = false;
    }
}

void delete_selection(RataWinState* ws, bool join) {
    RataAppState* st = ws->app;
    delete_spare(ws);
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (ws->sel_pwires[i] && st->pwires[i].used) st->pwires[i].used = false;
    }
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    rata_variant_rebuild(st);
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived || !ws->sel_wires[w]) continue;
        bool touches = (st->nodes[wr->src_node].used && ws->sel_nodes[wr->src_node]) ||
                       (st->nodes[wr->dst_node].used && ws->sel_nodes[wr->dst_node]);
        if (touches) continue;   /* goes with its node, joined across */
        wr->used = false;
        ws->sel_wires[w] = false;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        RataNodeKind k = st->nodes[i].kind;
        if (k == RATA_NODE_VARIANT) { rata_variant_dissolve(st, (int)st->nodes[i].var_ref - 1); continue; }
        if (k == RATA_NODE_VAR_IN || k == RATA_NODE_VAR_OUT) continue;
        if (join) bridge_node(st, i);
        delete_node_and_wires(ws, i);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        if (st->notes[n].used && ws->sel_notes[n]) {
            st->notes[n].used = false;
            ws->sel_notes[n]  = false;
        }
    }
    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    rata_variant_rebuild(st);
}
/* The registered cameras of the Stream nodes about to be deleted (`single`, or the
   selection when -1) are unregistered first, with one UAC prompt; if Windows declines,
   nothing is deleted, like a registered ASIO bus */
bool release_cameras(HWND hwnd, RataWinState* ws, int single) {
    RataAppState* st = ws->app;
    int nodes[64], n = 0;
    for (int i = 0; i < rata_top.nodes && n < 64; ++i) {
        const RataNode* nd = &st->nodes[i];
        bool pick = (single >= 0) ? (i == single) : ws->sel_nodes[i];
        if (!pick || !nd->used || nd->kind != RATA_NODE_STREAM || nd->str_cam_reg == RATA_VCAM_UNREGISTERED) continue;
        if (!rata_share_mine(nd->owner)) {
            set_toast(ws, L"Its camera is registered on another computer: it has to be unregistered there first", 3200);
            return false;
        }
        nodes[n++] = i;
    }
    if (n == 0) return true;
    for (int i = 0; i < n; ++i) rata_stream_stop(nodes[i]);   /* the camera leaves Windows first */
    if (rata_stream_cam_register(hwnd, st, nodes, n, true)) return true;
    set_toast(ws, n == 1 ? L"The camera could not be unregistered: the Stream node was kept"
                         : L"The cameras could not be unregistered: nothing was deleted", 2600);
    return false;
}

bool pick_folder_dialog(HWND owner, wchar_t* out, size_t cap) {
    if (!out || cap == 0) return false;
    IFileOpenDialog* pfd = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IFileOpenDialog, (void**)&pfd);
    if (FAILED(hr) || !pfd) return false;

    DWORD opts = 0;
    if (SUCCEEDED(IFileOpenDialog_GetOptions(pfd, &opts))) {
        IFileOpenDialog_SetOptions(pfd, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    IFileOpenDialog_SetTitle(pfd, L"Select export folder");
    bool ok = false;
    if (SUCCEEDED(IFileOpenDialog_Show(pfd, owner))) {
        IShellItem* psi = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(pfd, &psi)) && psi) {
            LPWSTR path = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(psi, SIGDN_FILESYSPATH, &path)) && path) {
                wcsncpy(out, path, cap - 1);
                out[cap - 1] = L'\0';
                CoTaskMemFree(path);
                ok = (out[0] != L'\0');
            }
            IShellItem_Release(psi);
        }
    }
    IFileOpenDialog_Release(pfd);
    return ok;
}

/* Wires of channels the bus has no more. Returns how many went. */
int prune_bus_wires(RataAppState* st, const RataBus* b) {
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        const RataNode *sn = &st->nodes[wr->src_node], *dn = &st->nodes[wr->dst_node];
        if ((sn->kind == RATA_NODE_BUS && sn->bus_id == b->id && wr->src_pin >= b->ch_from) ||
            (dn->kind == RATA_NODE_BUS && dn->bus_id == b->id && wr->dst_pin >= b->ch_to)) {
            wr->used = false;
            n++;
        }
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used || p->node < 0 || p->node >= RATA_MAX_NODES || st->nodes[p->node].kind != RATA_NODE_BUS || st->nodes[p->node].bus_id != b->id) continue;
        bool node_in = p->inner ? (p->side == 0) : (p->side == 1);
        if (p->node_pin >= (node_in ? b->ch_to : b->ch_from)) { p->used = false; n++; }
    }
    return n;
}

static float get_screen_crop_norm_ar(const RataNode* nd) {
    if (!nd || nd->scr_crop_aspect == RATA_ASP_FREE) return 0.0f;
    RataNode full_nd = *nd;
    full_nd.scr_crop_w = 1.0f;
    full_nd.scr_crop_h = 1.0f;
    float sar = rata_screen_get_aspect_float(&full_nd, RATA_ASP_SOURCE);
    float tar = rata_screen_get_aspect_float(&full_nd, nd->scr_crop_aspect);
    if (sar <= 0.05f || tar <= 0.05f) return 0.0f;
    float norm_ar = tar / sar;
    if (norm_ar < 0.05f) norm_ar = 0.05f;
    return norm_ar;
}

void apply_screen_crop_aspect(RataNode* nd) {
    float norm_ar = get_screen_crop_norm_ar(nd);
    if (norm_ar <= 0.01f) return;

    float cx = nd->scr_crop_x + 0.5f * nd->scr_crop_w;
    float cy = nd->scr_crop_y + 0.5f * nd->scr_crop_h;
    float nw = (nd->scr_crop_w >= 0.05f) ? nd->scr_crop_w : 0.05f;
    float nh = nw / norm_ar;
    if (nh > 1.0f) { nh = 1.0f; nw = nh * norm_ar; }
    if (nw > 1.0f) { nw = 1.0f; nh = nw / norm_ar; }
    if (nw < 0.05f) { nw = 0.05f; nh = nw / norm_ar; }
    if (nh < 0.05f) { nh = 0.05f; nw = nh * norm_ar; }
    if (nw > 1.0f) nw = 1.0f;
    if (nh > 1.0f) nh = 1.0f;

    float nx = cx - 0.5f * nw;
    float ny = cy - 0.5f * nh;
    if (nx < 0.0f) nx = 0.0f;
    if (ny < 0.0f) ny = 0.0f;
    if (nx + nw > 1.0f) nx = 1.0f - nw;
    if (ny + nh > 1.0f) ny = 1.0f - nh;
    nd->scr_crop_x = nx;
    nd->scr_crop_y = ny;
    nd->scr_crop_w = nw;
    nd->scr_crop_h = nh;
}

void apply_wire_container_aspect(RataAppState* st, int wire_idx) {
    if (!st || wire_idx < 0 || wire_idx >= RATA_MAX_WIRES) return;
    RataWire* wr = &st->wires[wire_idx];
    if (!wr->used || wr->vid_aspect == RATA_ASP_FREE) return;
    if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES ||
        wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) return;
    const RataNode* src_nd = &st->nodes[wr->src_node];
    const RataNode* lay_nd = &st->nodes[wr->dst_node];
    if (!src_nd->used || !lay_nd->used) return;

    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(lay_nd, &rw, &rh);
    float tar = rata_screen_get_aspect_float(src_nd, wr->vid_aspect);
    if (tar <= 0.05f || rw < 2u || rh < 2u) return;

    /* Normalized canvas box ratio so pixel container (vid_w*rw)/(vid_h*rh) equals tar */
    float norm_ar = tar * ((float)rh / (float)rw);
    if (norm_ar < 0.05f) norm_ar = 0.05f;

    float cx = wr->vid_x + 0.5f * wr->vid_w;
    float cy = wr->vid_y + 0.5f * wr->vid_h;
    float nw = (wr->vid_w >= 0.08f) ? wr->vid_w : 0.08f;
    float nh = nw / norm_ar;
    if (nh > 1.0f && wr->vid_h <= 1.01f) {
        nh = (wr->vid_h >= 0.08f) ? wr->vid_h : 1.0f;
        if (nh > 1.0f) nh = 1.0f;
        nw = nh * norm_ar;
    }
    if (nw > 1.0f && wr->vid_w <= 1.01f) {
        nw = 1.0f;
        nh = nw / norm_ar;
    }
    if (nw < 0.08f) { nw = 0.08f; nh = nw / norm_ar; }
    if (nh < 0.08f) { nh = 0.08f; nw = nh * norm_ar; }
    wr->vid_w = nw;
    wr->vid_h = nh;
    wr->vid_x = cx - 0.5f * nw;
    wr->vid_y = cy - 0.5f * nh;
}

void sync_screen_node_preview_and_layouts(RataAppState* st, int screen_node_idx) {
    if (!st) return;
    if (screen_node_idx >= 0) {
        for (int w = 0; w < rata_top.wires; ++w) {
            RataWire* wr = &st->wires[w];
            if (!wr->used || wr->src_node != screen_node_idx) continue;
            if (wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES &&
                st->nodes[wr->dst_node].used && st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT &&
                wr->dst_pin == 0 && wr->vid_aspect == RATA_ASP_SOURCE) {
                apply_wire_container_aspect(st, w);
            }
        }
        rata_screen_preview_sync(screen_node_idx, st);
    }
    rata_export_update_live(st);
}

/* True while the node takes part in a running recording: an Export node recording, or an
   encoder wired into one. Settings that change the file format are locked meanwhile. */
bool node_is_recording(const RataAppState* st, int node_idx) {
    if (!st || node_idx < 0 || node_idx >= RATA_MAX_NODES || !st->nodes[node_idx].used) return false;
    const RataNode* nd = &st->nodes[node_idx];
    if (nd->kind == RATA_NODE_EXPORT) return rata_export_is_recording(node_idx);
    if (nd->kind == RATA_NODE_STREAM) return rata_stream_is_live(node_idx);
    if (!rata_node_is_encoder(nd->kind)) return false;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && wr->src_node == node_idx &&
            (rata_export_is_recording(wr->dst_node) || rata_stream_is_live(wr->dst_node))) return true;
    }
    return false;
}

/* A video node's settings changed: refresh the preview and running encoders */
void refresh_video_node(RataAppState* st, int node_idx) {
    rata_screen_preview_sync(node_idx, st);
    rata_export_update_live(st);
}
/* "base", or "base 2", "base 3"... so new nodes of one kind are told apart */
void unique_node_name(const RataAppState* st, const char* base, char* out, size_t cap) {
    snprintf(out, cap, "%s", base);
    for (int k = 2; k < 1000; ++k) {
        bool taken = false;
        for (int i = 0; i < rata_top.nodes && !taken; ++i) {
            /* `out` may be a node's own name (a type change renames in place): not a clash */
            taken = st->nodes[i].used && st->nodes[i].name != out && strcmp(st->nodes[i].name, out) == 0;
        }
        if (!taken) return;
        /* The number always fits: a long name gives up its end, between two characters */
        char num[16];
        int  nl = snprintf(num, sizeof(num), " %d", k);
        size_t keep = strlen(base);
        if (cap <= (size_t)nl + 1) return;
        if (keep > cap - 1 - (size_t)nl) {
            keep = cap - 1 - (size_t)nl;
            while (keep > 0 && ((unsigned char)base[keep] & 0xC0) == 0x80) keep--;
        }
        memcpy(out, base, keep);
        memcpy(out + keep, num, (size_t)nl + 1);
    }
}

static void draw_tb_logo(RataSurface* s, int dx, int dy) {
    if (!s || !s->px) return;
    if (s->scale > 1) {              /* finer than the screen: from the larger sizes of the icon */
        int   n  = RATA_TB_LOGO_SIZE * s->scale;
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(101), IMAGE_ICON, n, n, 0);
        if (ic) {
            int save = SaveDC(s->hdc);
            SetMapMode(s->hdc, MM_TEXT);
            DrawIconEx(s->hdc, dx * s->scale, dy * s->scale, ic, n, n, 0, NULL, DI_NORMAL);
            RestoreDC(s->hdc, save);
            DestroyIcon(ic);
            return;
        }
    }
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

int measure_text_w(HDC hdc, HFONT f, const wchar_t* s) {
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, s, (int)wcslen(s), &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

static bool map_has_analyzers(const RataAppState* st) {
    for (int i = 0; i < rata_top.nodes; ++i) if (st->nodes[i].used && rata_node_is_analyzer(&st->nodes[i])) return true;
    return false;
}

static void toggle_freeze(HWND hwnd, RataWinState* ws) {
    rata_analyzer_freeze(!rata_analyzer_frozen());
    ws->an_settle = rata_analyzer_frozen();
    InvalidateRect(hwnd, NULL, FALSE);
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

    /* Freeze: every analyzer at the same instant */
    const wchar_t* ftxt = rata_analyzer_frozen() ? L"Analyzers: Frozen" : L"Analyzers: Live";
    bool any = map_has_analyzers(ws->app);
    SetRectEmpty(&ws->r_tb_freeze);
    if (any) ws->r_tb_freeze = (RECT){ ws->r_tb_library.right + 8, 5, ws->r_tb_library.right + 24 + measure_text_w(s->hdc, ws->f_sm, ftxt), RATA_TB_H - 6 };
    bool h_fr = PtInRect(&ws->r_tb_freeze, mpt);
    if (any && (h_fr || rata_analyzer_frozen())) rata_fill_round_rect(s, ws->r_tb_freeze, 5.0f, th->accent_soft, th->accent, h_fr ? 0.45f : 0.20f);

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
    if (any) rata_draw_text(s->hdc, ws->r_tb_freeze, ftxt, (h_fr || rata_analyzer_frozen()) ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

int eq_x_to_px(RECT pr, float x_norm) {
    if (x_norm < 0.0f) x_norm = 0.0f;
    if (x_norm > 1.0f) x_norm = 1.0f;
    return pr.left + (int)roundf(x_norm * (float)(pr.right - pr.left - 1));
}

/* Between pixels, for curves */
float eq_y_to_pyf(RECT pr, const RataEqCurve* c, float y_db) {
    float span = c->y_max - c->y_min;
    if (span < 0.1f) span = 1.0f;
    float t = (y_db - c->y_min) / span;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (float)(pr.bottom - 1) - t * (float)(pr.bottom - pr.top - 1);
}

int eq_y_to_py(RECT pr, const RataEqCurve* c, float y_db) {
    return pr.bottom - 1 - (int)roundf((float)(pr.bottom - 1) - eq_y_to_pyf(pr, c, y_db));
}

void draw_insp_slider(RataWinState* ws, const RataTheme* th, RECT track,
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

int render_eq_section(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                             int kind, const wchar_t* title, const RataEqCurve* ec) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    RataEqUiBoxes* bx = &ws->ih.eq_box;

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
    rata_path_start();
    for (int dx = 0; dx < plot_w; ++dx) {
        float xn = (float)dx / (float)(plot_w > 1 ? plot_w - 1 : 1);
        int cur_x = pr.left + dx;
        float yf = eq_y_to_pyf(pr, ec, rata_eq_eval(ec, xn));
        int cur_y = (int)roundf(yf);
        int y0 = cur_y < zy_clamp ? cur_y : zy_clamp;
        int y1 = cur_y > zy_clamp ? cur_y : zy_clamp;
        if (y1 > y0 && (dx & 1) == 0) {
            rata_fill_rect(s, (RECT){ cur_x, y0, cur_x + 1, y1 }, curve_col, 0.20f);
        }
        rata_path_to((float)cur_x, yf);
    }
    rata_path_stroke(s, 2.0f, curve_col, 0.95f);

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

int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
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

int draw_at_piano(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                         int px, int pw, int y, int now, POINT mpt) {
    RataSurface* s = &ws->surf;
    int gx = px + 12;
    int gw = pw - 26;
    int gh = 32;
    ws->ih.r_insp_at_piano = (RECT){ gx, y, gx + gw, y + gh };

    static const bool kIsSharp[12] = {
        false, true, false, true, false, false, true, false, true, false, true, false
    };
    static const wchar_t* kNames[12] = {
        L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
    };

    uint16_t sc_mask = (nd->at_mode == RATA_AT_SCALE) ? rata_notesrc_scale_mask(nd->at_scale) : 0x0FFFu;
    uint16_t u_mask  = (nd->at_note_mask & 0x0FFFu);
    if (u_mask == 0u) u_mask = 0x0FFFu;

    for (int pc = 0; pc < 12; ++pc) {
        int x0 = gx + (pc * gw) / 12;
        int x1 = gx + ((pc + 1) * gw) / 12 - 2;
        if (x1 <= x0 + 6) x1 = x0 + 6;
        RECT kr = { x0, y, x1, y + gh };
        ws->ih.r_insp_at_piano_key[pc] = kr;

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
                fill = nd->fx.on ? (hov ? th->accent : th->bg_input) : (hov ? th->bg_hover : th->bg_chrome);
            } else {
                fill = nd->fx.on ? (hov ? th->accent_hi : th->accent_soft) : (hov ? th->bg_hover : th->bg_surface);
            }
            bdr = nd->fx.on ? th->accent : th->border_strong;
        } else {
            fill = sharp ? th->bg_chrome : th->bg_canvas;
            bdr  = hov ? th->accent : th->border;
        }
        rata_fill_round_rect(s, kr, 3.0f, fill, bdr, enabled && nd->fx.on ? 1.0f : 0.7f);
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
        bool hov = PtInRect(&ws->ih.r_insp_at_piano_key[pc], mpt);
        COLORREF tcol = enabled
            ? (nd->fx.on ? ((hov && kIsSharp[pc]) ? th->accent_text : th->accent_hi) : th->text_soft)
            : th->text_muted;
        rata_draw_text(s->hdc, ws->ih.r_insp_at_piano_key[pc], kNames[pc], tcol, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    GdiFlush();
    if (now >= 0) {                              /* the one that sounds */
        RECT k = ws->ih.r_insp_at_piano_key[now % 12];
        rata_fill_rect(s, (RECT){ k.left + 4, k.bottom - 4, k.right - 4, k.bottom - 2 }, th->accent_hi, 1.0f);
    }
    return y + gh;
}

void draw_minimap_dot_grid(RataSurface* s, RECT mm, const RataTheme* th) {
    for (int gy = mm.top + 8; gy < mm.bottom - 4; gy += 12) {
        for (int gx = mm.left + 8; gx < mm.right - 4; gx += 12) {
            rata_draw_circle_aa(s, (float)gx, (float)gy, 1.0f, th->dot_minor, 0.78f);
        }
    }
}

void draw_preview_widget(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                                bool recording, uint32_t out_w, uint32_t out_h) {
    RataSurface* s = &ws->surf;
    int pv_w = pw - 26;
    int pv_h = 176;
    RECT pv_box = { px + 12, y, px + 12 + pv_w, y + pv_h };
    rata_fill_round_rect(s, pv_box, 6.0f, th->bg_canvas, recording ? RGB(244, 63, 94) : th->border_strong, 0.9f);
    RECT pv_inner = { pv_box.left + 2, pv_box.top + 2, pv_box.right - 2, pv_box.bottom - 2 };
    uint32_t draw_pw = 0, draw_ph = 0;
    GdiFlush();
    int pv_stride = 0;
    RECT pv_at = { 0, 0, pv_inner.right - pv_inner.left, pv_inner.bottom - pv_inner.top };
    uint32_t* pv_px = rata_surface_pixels(s, pv_inner, &pv_stride);
    if (pv_px && rata_screen_preview_blit(pv_px, pv_stride, pv_at.bottom, pv_at, th->bg_canvas, &draw_pw, &draw_ph)) {
        rata_surface_pixels_draw(s, pv_inner);
    } else {
        rata_draw_text(s->hdc, pv_inner, L"Capturing live preview...", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    RECT pv_pill = { pv_inner.left + 6, pv_inner.top + 6, pv_inner.left + 132, pv_inner.top + 22 };
    rata_fill_round_rect(s, pv_pill, 4.0f,
                         recording ? RGB(220, 38, 38) : th->bg_chrome,
                         recording ? RGB(220, 38, 38) : th->border, 0.85f);
    GdiFlush();
    wchar_t pv_tag[40];
    if (recording) swprintf(pv_tag, 40, L"\x25CF REC \u00B7 %ux%u", (unsigned)out_w, (unsigned)out_h);
    else           swprintf(pv_tag, 40, L"\x25CF LIVE \u00B7 %ux%u", (unsigned)out_w, (unsigned)out_h);
    rata_draw_text(s->hdc, pv_pill, pv_tag, recording ? RGB(255, 255, 255) : th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    /* A camera in this preview cannot be opened: say why instead of showing black. */
    long cam_hr = rata_screen_get_cam_error();
    if (cam_hr != 0) {
        wchar_t msg[200];
        if ((unsigned long)cam_hr == 0x80070490ul && rata_screen_running_from_virtual_drive()) {
            swprintf(msg, 200, L"Camera blocked by Windows: RATA is running from Google Drive. "
                               L"Run rata.exe from a local folder (e.g. C:\\) to use cameras.");
        } else {
            swprintf(msg, 200, L"Camera unavailable (0x%08lX) \u00B7 retrying...", (unsigned long)cam_hr);
        }
        RECT ban = { pv_inner.left + 6, pv_inner.bottom - 46, pv_inner.right - 6, pv_inner.bottom - 6 };
        rata_fill_round_rect(s, ban, 4.0f, RGB(60, 16, 24), th->danger, 0.92f);
        GdiFlush();
        RECT tr = { ban.left + 8, ban.top + 2, ban.right - 8, ban.bottom - 2 };
        rata_draw_text(s->hdc, tr, msg, RGB(255, 220, 225), ws->f_sm, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }
}

int draw_scr_slider_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               const wchar_t* label, float val, float vmin, float vmax,
                               const wchar_t* val_txt, bool active,
                               RECT* out_slider, RECT* out_val, POINT mpt) {
    RataSurface* s = &ws->surf;
    *out_slider = (RECT){ px + 58, y + 5, px + pw - 78, y + 17 };
    *out_val    = (RECT){ px + pw - 72, y + 1, px + pw - 14, y + 21 };
    rata_fill_round_rect(s, *out_val, 4.0f, th->bg_chrome,
                         PtInRect(out_val, mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, *out_slider, val, vmin, vmax,
                     active ? th->accent_hi : th->text_muted);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 1, px + 56, y + 21 }, label, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, *out_val, val_txt, active ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    return y + 24;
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

/* Where the number being typed stands in the inspector; false: it is not on screen (a dialog then) */
static bool modal_inline_rect(const RataWinState* ws, RECT* out) {
    if (ws->modal_mode != MODAL_DSP_VAL || ws->modal_node_idx != get_active_insp_node(ws)) return false;
    int id = ws->modal_param_id, i = id & 0xFF, hi = (id >> 8) & 0xFF;
    RECT r = { 0, 0, 0, 0 };
    if (id >= FX_MODAL_CURVE) {
        if (hi >= RATA_FX_MAX_CURVES || i > 5) return false;
        const RataEqUiBoxes* b = &ws->ih.fx_cv[hi];
        const RECT* bb[6] = { &b->ymax, &b->ymin, &b->xmin, &b->xmax, &b->pt_x, &b->pt_y };
        r = *bb[i];
    } else if (id >= FX_MODAL_PARAM) {
        if (i >= RATA_FX_MAX_PARAMS) return false;
        r = (hi == 0) ? ws->ih.fx_val[i] : (hi == 1) ? ws->ih.fx_min[i] : ws->ih.fx_max[i];
    } else if (ws->modal_ih >= 0) {
        r = ((const RECT*)&ws->ih)[ws->modal_ih];
    }
    if (IsRectEmpty(&r) || r.top < ws->r_insp_content.top || r.bottom > ws->r_insp_content.bottom) return false;
    int grow = 96 - (r.right - r.left);
    if (grow > 0) { r.left -= grow / 2; r.right += grow - grow / 2; }
    int l = ws->r_insp_panel.left + 6, rr = ws->r_insp_panel.right - 8;
    if (r.left < l)   OffsetRect(&r, l - r.left, 0);
    if (r.right > rr) OffsetRect(&r, rr - r.right, 0);
    InflateRect(&r, 0, 1);
    *out = r;
    return true;
}

static void render_modal_inline(RataWinState* ws, const RataTheme* th, RECT r) {
    ws->modal_inline  = true;
    ws->r_modal_box   = r;
    ws->r_modal_input = r;
    SetRectEmpty(&ws->r_modal_ok);
    SetRectEmpty(&ws->r_modal_cancel);
    rata_fill_round_rect(&ws->surf, r, 4.0f, th->bg_input, th->accent, 1.0f);
    char unit[24];
    wchar_t suffix[32];
    modal_unit(ws, unit, sizeof(unit));
    swprintf(suffix, 32, (unit[0] && unit[0] != '\xC2' && unit[0] != ':') ? L" %ls" : L"%ls", wtxt(unit));
    RataTeStyle ts = { 0 };
    ts.font      = ws->f_sm;
    ts.text      = th->text;
    ts.sel_bg    = th->accent;
    ts.sel_alpha = 0.38f;
    ts.caret     = th->accent_hi;
    ts.center    = true;
    ts.focused   = true;
    ts.suffix    = suffix;
    rata_te_draw_line(&ws->modal_te, &ws->surf, r, &ts);
}

static void render_modal(RataWinState* ws, const RataTheme* th) {
    if (ws->modal_mode == MODAL_NONE) return;
    if (ws->modal_mode == MODAL_NOTE) { render_note_editor(ws, th); return; }
    RECT ir;
    if (modal_inline_rect(ws, &ir)) { render_modal_inline(ws, th, ir); return; }
    ws->modal_inline = false;
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    float sh_alpha = (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.50f : 0.22f;

    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0),
                   (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.25f);

    bool ask = ws->modal_mode == MODAL_CONFIRM_CLOSE;
    int mw = (modal_is_wide(ws) || ask) ? 460 : 296, mh = 142;
    int mx = (ws->w - mw) / 2;
    int my = (ws->h - mh) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + mw, my + mh };
    ws->r_modal_input  = (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 };
    ws->r_modal_cancel = (RECT){ mx + 18, my + 96, mx + 142, my + 124 };
    ws->r_modal_ok     = (RECT){ mx + 154, my + 96, mx + mw - 18, my + 124 };

    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, sh_alpha);
    rata_fill_round_rect(s, ws->r_modal_box,   10.0f, th->bg_surface, th->border, 0.95f);
    if (!ask) rata_fill_round_rect(s, ws->r_modal_input,  6.0f, th->bg_input,   th->accent, 0.90f);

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
    } else if (ws->modal_mode == MODAL_NEW_LAYOUT) {
        title  = L"New Video Layout";
        ok_lbl = L"Create";
    } else if (ws->modal_mode == MODAL_RENAME_LAYOUT) {
        title  = L"Rename Video Layout";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_BG_OPACITY) {
        title  = L"Background Opacity (0% \u2013 100%)";
        ok_lbl = L"Apply";
    } else if (ws->modal_mode == MODAL_PRESET_NAME) {
        title  = L"New Preset";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_PRESET_RENAME) {
        title  = L"Rename Preset";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_SHARE_NAME) {
        title  = L"Name of the Workspace";
        ok_lbl = L"Next";
    } else if (ws->modal_mode == MODAL_SHARE_USER) {
        title  = L"Your Name, for the Others";
        ok_lbl = ws->modal_bus_idx == 0 || ws->join.locked ? L"Next" : L"Join";
    } else if (ws->modal_mode == MODAL_SHARE_PASS) {
        title  = ws->modal_bus_idx == 0 ? L"Password (empty: anyone in the network)" : L"Password of the Workspace";
        ok_lbl = ws->modal_bus_idx == 0 ? L"Share" : L"Join";
    } else if (ws->modal_mode == MODAL_RENAME_NODE) {
        title  = L"Rename Node";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_RENAME_VARIANT) {
        title  = L"Rename Variant";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_RENAME_POSITION) {
        title  = L"Rename Position (empty: its number)";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_DSP_VAL || ws->modal_mode == MODAL_EXPORT_NAME || modal_is_wide(ws)) {
        MultiByteToWideChar(CP_UTF8, 0, ws->modal_title, -1, wtitle, 70);
        ok_lbl = (ws->modal_mode == MODAL_DSP_VAL) ? L"Apply" : L"Save";
    } else if (ask) {
        title  = L"RATA is recording or live";
        ok_lbl = L"Stop and close";
    }

    static wchar_t masked[256];
    bool secret = ws->modal_te.secret;
    if (secret) {
        int n = rata_te_len(&ws->modal_te);   /* masked: the key is never shown */
        for (int i = 0; i < n && i < 255; ++i) masked[i] = L'\x2022';
        masked[n < 255 ? n : 255] = L'\0';
    }

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 14, mx + mw - 18, my + 38 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok,     ok_lbl,    th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);
    if (ask) {
        SetRectEmpty(&ws->r_modal_input);
        rata_draw_text(s->hdc, (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 },
                       L"Closing ends the stream and finishes the files being recorded.", th->text_soft, ws->f_reg, DT_LEFT | DT_VCENTER);
        return;
    }

    RataTeStyle ts = { 0 };
    ts.font      = ws->f_bold;
    ts.text      = th->text;
    ts.sel_bg    = th->accent;
    ts.sel_alpha = 0.38f;
    ts.caret     = th->accent_hi;
    ts.center    = true;
    ts.focused   = true;
    ts.shown     = secret ? masked : NULL;
    ts.suffix    = (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) ? L"%" : NULL;
    rata_te_draw_line(&ws->modal_te, s, ws->r_modal_input, &ts);
}

/* Save / restore the picture behind the inspector panel (see paint_anim): slot 0 of the surface. */
static void insp_bg_save(RataWinState* ws) {
    int px = ws->w - insp_width(ws);
    ws->insp_bg_valid = px >= 0 && rata_surface_keep(&ws->surf, 0, (RECT){ px, RATA_TB_H, ws->w, ws->h - RATA_SB_H });
}
static void insp_bg_load(RataWinState* ws) {
    if (ws->insp_bg_valid) rata_surface_restore(&ws->surf, 0);
}
/* The library panel occupies the left strip; it never changes while only animation is driving
   repaints, so it is saved once (slot 1) and copied back instead of being redrawn. */
static void lib_cache_store(RataWinState* ws) {
    ws->lib_cache_valid = rata_surface_keep(&ws->surf, 1, (RECT){ 0, RATA_TB_H, RATA_LEFT_W, ws->h - RATA_SB_H });
}
static void lib_cache_blit(RataWinState* ws) {
    if (ws->lib_cache_valid) rata_surface_restore(&ws->surf, 1);
}

/* Only the inspector changed. A repaint of the whole window already asked for stays one. */
static void repaint_insp(HWND hwnd, RataWinState* ws) {
    if (ws->anim_was || !GetUpdateRect(hwnd, NULL, FALSE)) ws->paint_anim = true;
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The analyzers in view, on the map shown and on the main one behind an open variant, go to the present */
static void analyzers_frame(RataWinState* ws, RECT base, RECT vp, const RataTheme* th) {
    RataAppState* st = ws->app;
    bool shown[RATA_MAX_NODES];
    ws->an_live = ws->an_pics = false;
    for (int i = 0; i < rata_top.nodes; ++i) shown[i] = rata_canvas_an_visible(st, vp, i);
    if (st->map_scope) {
        float z = st->cfg.zoom, px = st->cfg.pan_x, py = st->cfg.pan_y;
        st->cfg.zoom = st->main_zoom; st->cfg.pan_x = st->main_pan_x; st->cfg.pan_y = st->main_pan_y;
        rata_canvas_set_scope(0);
        for (int i = 0; i < rata_top.nodes; ++i) shown[i] |= rata_canvas_an_visible(st, base, i);
        rata_canvas_set_scope(st->map_scope);
        st->cfg.zoom = z; st->cfg.pan_x = px; st->cfg.pan_y = py;
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (shown[i]) *(st->nodes[i].kind == RATA_NODE_VIDEO_PROC ? &ws->an_pics : &ws->an_live) = true;
    rata_analyzer_frame(st, ws->audio, shown);
    if (!ws->an_settle) return;
    ws->an_settle = false;
    RataSurface* s = &ws->surf;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || shown[i] || nd->kind != RATA_NODE_AUDIO_PROC || !rata_node_is_analyzer(nd)) continue;
        rata_surface_set_clip(s, (RECT){ 0, 0, 0, 0 });
        rata_analyzer_draw(s, th, ws->f_sm, ws->f_title, ws->audio, nd, i, rata_canvas_an_box(nd), (POINT){ -10000, -10000 });
        rata_surface_clear_clip(s);
    }
}

/* The whole window on ws->surf, or only the inspector (insp_only, when nothing else can have changed:
   then it returns true). from_timer: the library may be taken from its copy. */
static bool draw_frame(HWND hwnd, RataWinState* ws, bool insp_only, bool from_timer) {
    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    RataAppState* st = ws->app;
    variant_panel_layout(ws);
    RECT base = get_base_vp(ws);
    RECT vp = get_canvas_vp(ws);

    /* Animation-only frame: the map and library are unchanged, so skip re-rendering them and
       keep what the surface already holds; only the inspector (a meter / graph) is redrawn. */
    int anim_node = get_active_insp_node(ws);
    bool anim = insp_only && !st->map_scope && ws->insp_bg_valid && anim_node >= 0 && ws->w >= 500 &&
                !ws->menu.open && (ws->modal_mode == MODAL_NONE || (ws->modal_mode == MODAL_DSP_VAL && ws->modal_inline));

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
    ov.sel_pwires     = ws->sel_pwires;
    ov.hov_pwire      = ws->hov_pwire;
    ov.hov_tab_node   = ws->hov_tab_node;
    ov.hov_tab        = ws->hov_tab;
    ov.audio          = ws->audio;
    ov.f_big          = ws->f_title;
    ov.hov_an         = ws->dragging_nodes || ws->wiring || ws->menu.open ? -1 : ws->hov_an;
    RataCanvasOverlay ov_main;   /* the main map behind an open variant: no selection, no hover */
    memset(&ov_main, 0, sizeof(ov_main));
    ov_main.hov_wire = ov_main.hov_pin_node = ov_main.hov_pwire = ov_main.hov_tab_node = ov_main.hov_an = -1;
    ov_main.audio = ov.audio;
    ov_main.f_big = ov.f_big;
        ov_main.sel_pwires = NULL;
    if (ws->bg_src_px) {
        int vw = base.right - base.left, vh = base.bottom - base.top;
        int k = ws->surf.scale > 1 ? ws->surf.scale : 1;
        ensure_bg_cover_cache(ws, vw * k, vh * k);
        ov.bg_px = ws->bg_scaled_px ? ws->bg_scaled_px : ws->bg_src_px;
        ov.bg_w  = ws->bg_scaled_px ? ws->bg_scaled_w  : ws->bg_src_w;
        ov.bg_h  = ws->bg_scaled_px ? ws->bg_scaled_h  : ws->bg_src_h;
        ov.bg_ver = ws->bg_ver;
        ov_main.bg_px = ov.bg_px; ov_main.bg_w = ov.bg_w; ov_main.bg_h = ov.bg_h; ov_main.bg_ver = ov.bg_ver;
        if (st->map_scope) ov.bg_px = NULL;   /* the picture covers the whole map area */
    }
    analyzers_frame(ws, base, vp, &th);

    RataNotesUi* nu = &ws->notes_ui;
    rata_notes_begin_frame(nu);
    nu->mouse     = (POINT){ ws->mouse_x, ws->mouse_y };
    nu->sel_notes = ws->sel_notes;
    nu->f_sm      = ws->f_sm;
    nu->f_bold    = ws->f_bold;
    nu->f_note       = ws->f_note;
    nu->f_note_title = ws->f_note_title;
    nu->f_note_link  = ws->f_note_link;
    ov.notes      = nu;

    int an = get_active_insp_node(ws);
    if (!anim) {
        if (st->map_scope) {
            /* The main map as it waits behind (its view, its scope), dimmed; then the inside in
               the panel. Only the inside's notes answer the mouse. */
            float z = st->cfg.zoom, px = st->cfg.pan_x, py = st->cfg.pan_y;
            st->cfg.zoom = st->main_zoom; st->cfg.pan_x = st->main_pan_x; st->cfg.pan_y = st->main_pan_y;
            rata_canvas_set_scope(0);
            int open_node = nu->open_node;
            nu->open_node = -1;
            ov_main.notes = nu;
            rata_canvas_render(&ws->surf, base, st, &th, &ov_main, ws->f_bold, ws->f_sm);
            nu->open_node = open_node;
            rata_canvas_set_scope(st->map_scope);
            st->cfg.zoom = z; st->cfg.pan_x = px; st->cfg.pan_y = py;
            rata_notes_begin_frame(nu);
            rata_varpanel_render_back(&ws->surf, &ws->vpanel, base, &th);
            rata_surface_set_clip(&ws->surf, vp);
            rata_canvas_render(&ws->surf, vp, st, &th, &ov, ws->f_bold, ws->f_sm);
            rata_surface_clear_clip(&ws->surf);
            int cap = (ws->vhk_cap >= 0 && ws->vhk_cap / RATA_VARIANT_MAX_POS == (int)st->map_scope - 1) ? ws->vhk_cap % RATA_VARIANT_MAX_POS : -1;
            rata_varpanel_render_chrome(&ws->surf, &ws->vpanel, &st->variants[st->map_scope - 1], &th,
                                        ws->f_bold, ws->f_sm, ws->f_reg, ws->vp_hov, cap);
        } else {
            rata_canvas_render(&ws->surf, vp, st, &th, &ov, ws->f_bold, ws->f_sm);
        }
        if (ws->share) {
            rata_surface_set_clip(&ws->surf, vp);
            rata_team_draw_holds(&ws->surf, ws->share, st, &th, ws->f_sm, vp);
            rata_surface_clear_clip(&ws->surf);
        }
        /* The library never changes during animation, so on a timer-driven repaint copy it back
           from the cache (over the freshly drawn canvas) instead of redrawing it. */
        if (from_timer && ws->lib_cache_valid && ws->left_open && !ws->lib.search_focus && !st->map_scope) {
            lib_cache_blit(ws);
        } else {
            render_library(ws, &th);
            if (ws->left_open && !st->map_scope) lib_cache_store(ws); else ws->lib_cache_valid = false;
        }
        /* Keep a copy of the canvas behind the inspector so an animation frame can repaint just
           the inspector without the translucent panel darkening the stale pixels each time. */
        if (an >= 0 && ws->w >= 500) insp_bg_save(ws);
    } else {
        insp_bg_load(ws);
    }

    /* The inspector's setting labels are collected as note anchors while it is drawn */
    nu->anchor_node = an;
    nu->n_anchors   = 0;
    nu->insp_left   = ws->w - insp_width(ws);
    if (an >= 0) {
        g_note_hook.ws    = ws;
        g_note_hook.soft  = th.text_soft;
        g_note_hook.muted = th.text_muted;
        g_note_hook.title = th.accent_hi;
        rata_text_hook     = note_text_hook;
        rata_text_hook_ctx = &g_note_hook;
    }
    ws->underlay = false;
    render_node_inspector(ws, &th);
    rata_text_hook     = NULL;
    rata_text_hook_ctx = NULL;
    nu->anchor_clip = ws->r_insp_content;
    if (an >= 0) rata_notes_draw_param(nu, &ws->surf, vp, ws->app, &th);
    for (int p = 0; an >= 0 && ws->share && p < RATA_SHARE_PEOPLE; ++p) {      /* who has which of its settings */
        const RataHold* h;
        if (p == rata_share_me(ws->share) || !rata_share_person(ws->share, p)) continue;
        for (int k = 0, n = rata_share_holds(ws->share, p, &h); k < n; ++k) {
            if (h[k].node != an || !h[k].mark) continue;
            for (int a = 0; a < nu->n_anchors; ++a) {
                if (rata_share_key(nu->anchors[a].key) != h[k].mark) continue;
                const RECT r = nu->anchors[a].r;
                if (r.top >= ws->r_insp_content.top && r.bottom <= ws->r_insp_content.bottom) rata_team_tag(&ws->surf, ws->share, p, ws->f_sm, ws->w - 14, r.top - 2);
                break;
            }
        }
    }
    if (!anim) {
        /* Title bar, status bar, drag ghost, menu and modal do not change while only a meter
           animates, so an animation frame leaves them as the surface already holds them. */
        render_titlebar(ws, hwnd, &th);
        render_statusbar(ws, &th);
        render_drag_ghost(ws, &th);
        if (ws->share) {
            const RataTeamFonts tf = { ws->f_bold, ws->f_reg, ws->f_sm };
            rata_team_draw(&ws->team, &ws->surf, ws->share, &th, &tf, team_area(ws), (POINT){ ws->mouse_x, ws->mouse_y });
            rata_team_draw_alert(&ws->team, &ws->surf, &th, ws->f_sm, (RECT){ 4, RATA_TB_H, ws->w - 4, ws->h - RATA_SB_H });
        }
        rata_menu_render(&ws->menu, &ws->surf, ws->app, &th, ws->f_reg);
        render_modal(ws, &th);
    }
    if (anim && ws->modal_mode == MODAL_DSP_VAL) render_modal(ws, &th);   /* the number being typed in it */
    return anim;
}

/* ms from one picture of what moves by itself to the next. Auto: at most a third of the time goes on whole ones. */
static uint32_t anim_every(const RataWinState* ws, bool whole) {
    const uint8_t fps = ws->app->cfg.perf_fps;
    if (fps) return fps >= 60u ? 15u : 1000u / fps - 3u;       /* the timer adds up to 16 */
    return whole && ws->paint_ms > 10.0f ? (uint32_t)(3.0f * ws->paint_ms) : 30u;
}

static void paint_window(HWND hwnd, RataWinState* ws) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    bool insp_only = ws->paint_anim;   /* for this paint alone: the next one is full unless asked again */
    ws->paint_anim = false;
    RECT cr;
    GetClientRect(hwnd, &cr);
    ws->w = cr.right - cr.left;
    ws->h = cr.bottom - cr.top;
    if (ws->w <= 0 || ws->h <= 0) { EndPaint(hwnd, &ps); return; }
    rata_audio_focus(ws->audio, ws->sel_nodes, get_active_insp_node(ws));

    rata_surface_resize(&ws->surf, hdc, ws->w, ws->h);
    if (!ws->surf.px) { EndPaint(hwnd, &ps); return; }
    bool holds = rata_surface_begin(&ws->surf, hwnd);   /* the last frame is still there */
    if (!holds) { ws->insp_bg_valid = false; ws->lib_cache_valid = false; }
    bool from_timer = ws->paint_from_timer; ws->paint_from_timer = false;

    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    if (holds && ps.rcPaint.top >= ws->h - RATA_SB_H && ws->modal_mode == MODAL_NONE && !ws->menu.open) {
        /* The mouse moved over the plain map: only its coordinates changed */
        render_statusbar(ws, &th);
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ 0, ws->h - RATA_SB_H, ws->w, ws->h });
        EndPaint(hwnd, &ps);
        return;
    }
    LARGE_INTEGER t0, t1, fq;
    QueryPerformanceCounter(&t0);
    const bool part = draw_frame(hwnd, ws, insp_only, from_timer);
    if (part) {
        /* Only the inspector changed: copy just its column to the window. */
        int bx = ws->w - insp_width(ws), bw = insp_width(ws), by = RATA_TB_H, bh = ws->h - RATA_SB_H - by;
        if (bx < 0) { bx = 0; bw = ws->w; }
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ bx, by, bx + bw, by + bh });
    } else {
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ 0, 0, ws->w, ws->h });
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&fq);
        const float ms = (float)((double)(t1.QuadPart - t0.QuadPart) * 1e3 / (double)fq.QuadPart);
        ws->paint_ms += 0.2f * (ms - ws->paint_ms);
    }
    EndPaint(hwnd, &ps);
}

/* ---- Screenshots ----
   Drawn again for the picture, with up to 4 x 4 pixels for each one of the screen, not copied from it. */
#define SHOT_SCALE   4
#define SHOT_PIXELS  76e6       /* 300 MB, as much again to write it as WebP */
#define SHOT_SIDE    16384.0
#define SHOT_MARGIN  64.0f

static bool shot_open(RataSurface* s, int w, int h, double most, double side) {
    for (int k = SHOT_SCALE; k > 0; --k) {
        double pw = (double)w * k, ph = (double)h * k;
        if (k > 1 && (pw * ph > most || pw > side || ph > side)) continue;
        if (rata_surface_open_fine(s, w, h, k)) return true;
    }
    return false;
}

/* The map in view (the inside of the open variant, if there is one) from end to end at 100%, whatever part of it is on the screen; nothing selected */
static bool shot_map(RataWinState* ws, RataSurface* s, double most, double side) {
    RataAppState*  st   = ws->app;
    RataViewConfig view = st->cfg;
    RECT  vp = get_canvas_vp(ws);
    int   w = vp.right - vp.left, h = vp.bottom - vp.top;
    float x0, y0, x1, y1;
    if (map_bounds(ws, false, &x0, &y0, &x1, &y1)) {
        double mw = (double)(x1 - x0) + 2.0 * SHOT_MARGIN, mh = (double)(y1 - y0) + 2.0 * SHOT_MARGIN;
        double z  = fmin(1.0, fmin(fmin((side - 1) / mw, (side - 1) / mh), sqrt(most / (mw * mh))));
        w = (int)ceil(mw * z);
        h = (int)ceil(mh * z);
        st->cfg.zoom  = (float)z;
        st->cfg.pan_x = 0.5f * (x0 + x1);
        st->cfg.pan_y = 0.5f * (y0 + y1);
    }
    bool ok = shot_open(s, w, h, most, side);
    if (ok) {
        static const bool none[RATA_MAX_NOTES];
        RataTheme         th = rata_get_theme(st->cfg.theme);
        RataNotesUi*      nu = &ws->notes_ui;
        RataCanvasOverlay ov;
        memset(&ov, 0, sizeof(ov));
        ov.hov_wire = ov.hov_pin_node = ov.hov_pwire = ov.hov_tab_node = -1;
        ov.hov_an   = -1;
        ov.audio    = ws->audio;
        ov.f_big    = ws->f_title;
        ov.mouse_x  = ov.mouse_y = -10000;
        ov.notes    = nu;
        if (ws->bg_src_px && !st->map_scope) {          /* a variant's inside has no picture behind, as on the screen */
            ensure_bg_cover_cache(ws, w * s->scale, h * s->scale);
            ov.bg_px  = ws->bg_scaled_px ? ws->bg_scaled_px : ws->bg_src_px;
            ov.bg_w   = ws->bg_scaled_px ? ws->bg_scaled_w  : ws->bg_src_w;
            ov.bg_h   = ws->bg_scaled_px ? ws->bg_scaled_h  : ws->bg_src_h;
            ov.bg_ver = ws->bg_ver;
        }
        int open_node = nu->open_node;
        rata_notes_begin_frame(nu);
        nu->mouse     = (POINT){ -10000, -10000 };
        nu->sel_notes = none;
        nu->open_node = -1;
        rata_canvas_render(s, (RECT){ 0, 0, w, h }, st, &th, &ov, ws->f_bold, ws->f_sm);
        nu->open_node = open_node;
        nu->sel_notes = ws->sel_notes;
    }
    st->cfg = view;
    return ok;
}

/* The window as it is, without the menu this was asked from */
static bool shot_app(HWND hwnd, RataWinState* ws, RataSurface* s, double most, double side) {
    if (!shot_open(s, ws->w, ws->h, most, side)) return false;
    RataSurface live = ws->surf;
    bool menu = ws->menu.open;
    int  mx = ws->mouse_x, my = ws->mouse_y;
    ws->surf      = *s;
    ws->menu.open = false;
    ws->mouse_x   = ws->ctx_menu_x;      /* over the map, not over a button the menu was covering */
    ws->mouse_y   = ws->ctx_menu_y;
    draw_frame(hwnd, ws, false, false);
    *s = ws->surf;
    ws->surf      = live;
    ws->menu.open = menu;
    ws->mouse_x   = mx;
    ws->mouse_y   = my;
    ws->insp_bg_valid = ws->lib_cache_valid = false;
    return true;
}

void take_screenshot(HWND hwnd, RataWinState* ws, bool app, RataImageFormat fmt) {
    const bool   lean = fmt == RATA_IMAGE_PNG || fmt == RATA_IMAGE_JPEG || fmt == RATA_IMAGE_WEBP || fmt == RATA_IMAGE_BMP;      /* the others take several times the picture */
    const double most = lean ? SHOT_PIXELS : SHOT_PIXELS / 2, side = fmt == RATA_IMAGE_AV2 ? RATA_AV2_SIDE : SHOT_SIDE;
    InvalidateRect(hwnd, NULL, FALSE);
    if (ws->shot) { set_toast(ws, L"The last screenshot is still being saved", 1800); return; }
    wchar_t dir[MAX_PATH], path[MAX_PATH + 64];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_MYPICTURES | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, dir)) || wcslen(dir) > MAX_PATH - 64) {
        set_toast(ws, L"There is no Pictures folder to save the screenshot in", 2600);
        return;
    }
    wcscat(dir, L"\\RATA");
    CreateDirectoryW(dir, NULL);
    SYSTEMTIME t;
    GetLocalTime(&t);
    for (int i = 1; i < 100; ++i) {
        wchar_t more[8] = L"";
        if (i > 1) swprintf(more, 8, L" (%d)", i);
        swprintf(path, MAX_PATH + 64, L"%ls\\RATA %ls %04d-%02d-%02d %02d.%02d.%02d%ls.%ls", dir, app ? L"App" : L"Map",
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, more, rata_image_ext(fmt));
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) break;
    }
    HCURSOR     cur = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    RataSurface s;
    bool        ok = app ? shot_app(hwnd, ws, &s, most, side) : shot_map(ws, &s, most, side);
    if (ok) {
        swprintf(ws->shot_msg, 96, L"Screenshot saved in Pictures\\RATA \u00B7 %d \u00D7 %d", s.w * s.scale, s.h * s.scale);
        ws->shot = rata_shot_save(&s, fmt, path, hwnd, RATA_MSG_SHOT_DONE);
    }
    SetCursor(cur);
    if (ws->shot) set_toast(ws, L"Saving the screenshot\u2026", 20000);
    else          set_toast(ws, ok ? L"The screenshot could not be saved" : L"Not enough memory for the screenshot", 2600);
}

/* The nodes as they are, to see afterwards what a step changed. One copy, good until the next call;
   the whole table is only reserved, the part in use is what takes memory. */
const RataNode* nodes_before(const RataAppState* st) {
    static RataNode g_before[RATA_MAX_NODES];
    memcpy(g_before, st->nodes, (size_t)rata_top.nodes * sizeof(RataNode));
    return g_before;
}

/* ---- Undo / redo ----
   rata_undo records every change by comparing states; here the engine is brought in line
   after a step is put back. A step that would take away something live outside RATA (a
   registered ASIO bus or camera) or touch a running recording is put back as it was. */
bool undo_busy(HWND hwnd, const RataWinState* ws) {
    return GetCapture() == hwnd || (GetKeyState(VK_LBUTTON) & 0x8000) ||
           ws->modal_mode != MODAL_NONE || ws->hk_cap_wire >= 0 || ws->vhk_cap >= 0 || ws->mk_cap >= 0;
}

/* open: the map of an opened project takes the place of this one, as a step that can be undone */
static bool undo_step_ex(HWND hwnd, RataWinState* ws, bool redo, const RataAppState* open) {
    RataAppState* st = ws->app;
    static bool     rec[RATA_MAX_NODES];
    uint32_t reg_bus[RATA_MAX_BUSES];
    RataBus  bus0[RATA_MAX_BUSES];
    memcpy(bus0, st->buses, sizeof(bus0));
    const RataNode* before = nodes_before(st);
    for (int i = 0; i < rata_top.nodes; ++i) rec[i] = node_is_recording(st, i);
    for (int b = 0; b < rata_top.buses; ++b) reg_bus[b] = (st->buses[b].used && st->buses[b].registered) ? st->buses[b].id : 0;

    bool ok = open ? rata_undo_load(&ws->undo, st, open) : redo ? rata_undo_redo(&ws->undo, st) : rata_undo_undo(&ws->undo, st);
    if (!ok) {
        set_toast(ws, open ? L"Not enough memory to open it" : redo ? L"Nothing to redo" : L"Nothing to undo", 1400);
        InvalidateRect(hwnd, NULL, FALSE);
        return false;
    }

    const wchar_t* why = NULL;
    for (int b = 0; b < rata_top.buses && !why; ++b) {
        if (!reg_bus[b]) continue;
        bool kept = false;
        for (int k = 0; k < rata_top.buses; ++k) if (st->buses[k].used && st->buses[k].id == reg_bus[b] &&
                                                         (!open || strcmp(st->buses[k].name, bus0[b].name) == 0)) kept = true;
        if (!kept) why = L"a registered ASIO bus would be removed: unregister it first";
    }
    for (int i = 0; i < rata_top.nodes && !why; ++i) {
        if (!before[i].used) continue;
        const RataNode* now = &st->nodes[i];
        bool gone = !now->used || now->kind != before[i].kind;
        if ((gone || (open && now->str_cam_id != before[i].str_cam_id)) && before[i].kind == RATA_NODE_STREAM && before[i].str_cam_reg != RATA_VCAM_UNREGISTERED) {
            why = L"a registered Stream camera would be removed: delete its node instead";
        } else if (rec[i]) {
            RataNode a = before[i];
            a.x = now->x;   /* moving a node is fine while it records */
            a.y = now->y;
            if (gone || memcmp(&a, now, sizeof(RataNode)) != 0) why = L"it changes a node that is recording or live";
        }
    }
    if (why) {
        if (redo || open) rata_undo_undo(&ws->undo, st); else rata_undo_redo(&ws->undo, st);
        /* What is live outside the steps was lost with what had gone */
        for (int b = 0; b < rata_top.buses; ++b) st->buses[b].registered = bus0[b].registered;
        for (int i = 0; i < rata_top.nodes; ++i) {
            st->nodes[i].str_cam_reg   = before[i].str_cam_reg;
            st->nodes[i].lay_solo_wire = before[i].lay_solo_wire;
        }
        wchar_t msg[160];
        swprintf(msg, 160, L"Can't %ls: %ls", open ? L"open it" : redo ? L"redo" : L"undo", why);
        set_toast(ws, msg, 3000);
        InvalidateRect(hwnd, NULL, FALSE);
        return false;
    }

    rata_variant_rebuild(st);   /* the derived wires follow the port wires put back */
    ws->var_sig   = rata_variant_signature(st);
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->hov_pwire = -1;
    /* The open variant is gone: back to the main map */
    if (st->map_scope && !st->variants[st->map_scope - 1].used) variant_panel_close(hwnd, ws);

    /* Nodes that left or changed kind stop what they were running */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!before[i].used || (st->nodes[i].used && st->nodes[i].kind == before[i].kind)) continue;
        if (before[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
        if (before[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (!st->nodes[i].used) ws->sel_nodes[i] = false;
    for (int w = 0; w < rata_top.wires; ++w) if (!st->wires[w].used) ws->sel_wires[w] = false;
    for (int n = 0; n < rata_top.notes; ++n) if (!st->notes[n].used) ws->sel_notes[n] = false;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    if (ws->notes_ui.open_node >= 0       && !st->nodes[ws->notes_ui.open_node].used)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node >= 0 && !st->nodes[ws->notes_ui.open_param_node].used) ws->notes_ui.open_param_node = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->replace_node = -1;
    ws->note_drag    = -1;
    if (ws->menu.open) rata_menu_close(&ws->menu);

    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);   /* the one previewed */
    rata_stream_sync_cameras(st);
    rata_asio_sync_registry(st, rata_share_mine);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    rata_undo_rebase(&ws->undo, st);   /* the resync above is part of this step */
    set_toast(ws, redo ? L"Redone" : L"Undone", 1100);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void undo_step(HWND hwnd, RataWinState* ws, bool redo) { undo_step_ex(hwnd, ws, redo, NULL); }

/* ---- Projects ---- the whole map in a file of its own (the same format as rata.ini). The map in
   use goes on being saved by itself; opening a project leaves the theme, the background and the rest
   of the program's settings as they are. */
static bool project_open_file(HWND hwnd, RataWinState* ws, const wchar_t* path) {
    RataAppState* in = (RataAppState*)calloc(1, sizeof(RataAppState));   /* several hundred KB */
    bool ok = in && rata_config_open(in, path);
    if (ok) rata_make_room(in);
    if (!ok) {
        set_toast(ws, L"That file is not a project RATA can open", 3000);
    } else {
        if (ws->app->map_scope) variant_panel_close(hwnd, ws);
        ok = undo_step_ex(hwnd, ws, false, in);
        if (ok) {
            clear_selection(ws);
            rata_analyzer_freeze(false);
            ws->insp_node_idx = -1;
            rata_screen_preview_sync(-1, NULL);
            map_fit(hwnd, ws, false);
            set_toast(ws, L"Project opened (Ctrl+Z brings the last map back)", 3000);
        }
    }
    free(in);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

static bool project_save_file(HWND hwnd, RataWinState* ws, const wchar_t* path) {
    bool ok = rata_config_save_as(ws->app, path);
    set_toast(ws, ok ? L"Project saved" : L"The project can't be saved there", ok ? 1600 : 3000);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

void project_dialog(HWND hwnd, RataWinState* ws, bool save) {
    wchar_t path[260] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = L"RATA projects (*.rata)\0*.rata\0All Files (*.*)\0*.*\0";
    ofn.lpstrDefExt = L"rata";
    ofn.lpstrFile   = path;
    ofn.nMaxFile    = 260;
    ofn.Flags       = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn)) {
        if (save) project_save_file(hwnd, ws, path); else project_open_file(hwnd, ws, path);
    }
}

/* Ctrl+A on the map: every node, wire and map note */
static void map_select_all(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    /* What the map in view shows: the main map, or the inside of the open variant */
    for (int i = 0; i < rata_top.nodes; ++i) ws->sel_nodes[i] = rata_canvas_node_shown(st, i);
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        ws->sel_wires[w] = wr->used && !wr->derived && rata_canvas_node_shown(st, wr->src_node) && rata_canvas_node_shown(st, wr->dst_node);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        ws->sel_notes[n] = nt->used && nt->kind == RATA_NOTE_MAP && nt->variant == rata_canvas_scope();
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int sn, sp, dn, dp;
        ws->sel_pwires[i] = st->pwires[i].used && !st->pwires[i].parked && rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp) &&
                            rata_canvas_node_shown(st, sn) && rata_canvas_node_shown(st, dn);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The mouse was taken away in the middle of a drag (another window, Alt+Tab, a Windows prompt),
   or Esc was pressed (revert: back to how the drag began). Without this the drag would go on
   with no button held. */
void end_drags(HWND hwnd, RataWinState* ws, bool revert) {
    RataAppState* st = ws->app;
    bool insp = ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0 || ws->scr_crop_drag_mode >= 0 || ws->lay_drag_wire >= 0;
    bool map  = ws->dragging_nodes || ws->note_drag >= 0;
    bool any  = insp || map || ws->panel_drag_pending || ws->wiring || ws->marquee || ws->panning;
    ws->note_title_te.mouse_sel = false;
    ws->note_mouse_sel          = false;
    ws->modal_te.mouse_sel      = false;
    ws->lib.search_te.mouse_sel = false;
    if (!any) return;
    if (revert && insp) {
        int n = ws->drag0_node;
        if (n >= 0 && st->nodes[n].used && st->nodes[n].kind == ws->drag0_nd.kind) st->nodes[n] = ws->drag0_nd;
        for (int w = 0; w < rata_top.wires; ++w) {
            RataWire* a = &st->wires[w];
            const RataWire* b = &ws->drag0_wires[w];
            if (a->used && b->used && a->src_node == b->src_node && a->dst_node == b->dst_node) *a = *b;
        }
    }
    if (revert && ws->dragging_nodes) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (st->nodes[i].used && ws->sel_nodes[i]) { st->nodes[i].x = ws->drag_start_x[i]; st->nodes[i].y = ws->drag_start_y[i]; }
        }
    }
    if (revert && map) {
        for (int n = 0; n < rata_top.notes; ++n) {
            if (st->notes[n].used && ws->sel_notes[n] && !ws->note_resizing) { st->notes[n].x = ws->note_start_x[n]; st->notes[n].y = ws->note_start_y[n]; }
        }
        if (ws->note_resizing && ws->note_drag >= 0) { st->notes[ws->note_drag].w = ws->note_drag_w0; st->notes[ws->note_drag].h = ws->note_drag_h0; }
    }
    ws->insp_drag_slider   = 0;
    ws->eq_drag_pt         = -1;
    ws->scr_crop_drag_mode = -1;
    ws->lay_drag_wire      = -1;
    ws->panel_drag_pending = false;
    ws->panel_dragging     = false;
    ws->wiring             = false;
    ws->hov_pin_node       = -1;
    ws->note_drag          = -1;
    ws->note_resizing      = false;
    ws->dragging_nodes     = false;
    ws->panning            = false;
    ws->marquee            = false;
    if (GetCapture() == hwnd) release_mouse(ws);
    if (insp) {
        int sni = get_active_insp_node(ws);
        if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_SCREEN)          sync_screen_node_preview_and_layouts(st, sni);
        else if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_VIDEO_PROC) refresh_video_node(st, sni);
        else if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_LAYOUT)     rata_screen_preview_sync(sni, st);
        rata_export_update_live(st);
        rata_audio_sync(ws->audio);
    }
    rata_config_save(st);
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    InvalidateRect(hwnd, NULL, FALSE);
}

/* 0 nothing is being recorded or sent, 1 sound only, 2 with video (the display has to stay on) */
int recording_or_live(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    int act = 0;
    for (int k = 0; k < rata_top.nodes; ++k) {
        if (!st->nodes[k].used || !rata_share_mine(st->nodes[k].owner)) continue;
        bool on = false;
        if (st->nodes[k].kind == RATA_NODE_EXPORT) {
            RataExportStatus es;
            rata_export_get_status(k, &es);
            on = es.recording || es.finishing;
        } else if (st->nodes[k].kind == RATA_NODE_STREAM) {
            on = rata_stream_is_live(k);
        }
        if (!on) continue;
        if (act < 1) act = 1;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];
            if (wr->used && wr->dst_node == k && wr->src_node >= 0 && st->nodes[wr->src_node].kind == RATA_NODE_VIDEO_ENC) act = 2;
        }
    }
    return act;
}

/* A recording or a stream that fails says so at once, whatever the inspector is showing */
static bool tell_failures(RataWinState* ws) {
    static bool told[RATA_MAX_NODES];
    const RataAppState* st = ws->app;
    bool said = false;
    for (int k = 0; k < rata_top.nodes; ++k) {
        const RataNode* nd = &st->nodes[k];
        bool err = false;
        char why[160] = "";
        if (nd->used && nd->kind == RATA_NODE_EXPORT) {
            RataExportStatus es;
            rata_export_get_status(k, &es);
            err = es.has_error;
            snprintf(why, sizeof(why), "%s", es.status_text);
        } else if (nd->used && nd->kind == RATA_NODE_STREAM) {
            RataStreamStatus ss;
            rata_stream_get_status(k, &ss);
            err = ss.has_error;
            snprintf(why, sizeof(why), "%s", ss.status_text);
        }
        if (err && !told[k] && get_active_insp_node(ws) != k) {
            char    line[240];
            wchar_t wl[128];
            snprintf(line, sizeof(line), "%.60s: %.60s", nd->name, why[0] ? why : "failed");
            if (MultiByteToWideChar(CP_UTF8, 0, line, -1, wl, 128) > 0) { set_toast(ws, wl, 10000); said = true; }
        }
        told[k] = err;
    }
    return said;
}

/* Windows must not go to sleep in the middle of a recording nobody is touching */
static void keep_awake(RataWinState* ws, int act) {
    if (act == ws->awake) return;
    ws->awake = act;
    SetThreadExecutionState(ES_CONTINUOUS | (act >= 1 ? ES_SYSTEM_REQUIRED : 0u) | (act >= 2 ? ES_DISPLAY_REQUIRED : 0u));
}

/* The control panel of the ASIO driver of a bus: that bus, with its settings */
static void show_bus(HWND hwnd, RataWinState* ws, uint32_t bus_id) {
    RataAppState* st = ws->app;
    ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd);
    if (ws->modal_mode != MODAL_NONE || GetCapture() == hwnd) return;
    if (ws->menu.open) rata_menu_close(&ws->menu);
    int n = -1;
    for (int i = 0; i < rata_top.nodes && n < 0; ++i) {
        if (st->nodes[i].kind == RATA_NODE_BUS && st->nodes[i].bus_id == bus_id && rata_canvas_node_shown(st, i)) n = i;
    }
    if (n < 0) {
        set_toast(ws, L"The bus of that program is not on this map: add it from Buses", 3000);
    } else {
        clear_selection(ws);
        ws->sel_nodes[n]  = true;
        ws->insp_node_idx = n;
        ws->insp_scroll   = 0;
        map_fit(hwnd, ws, true);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static LRESULT CALLBACK rata_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    LRESULT r = msg == WM_SETCURSOR;
    if (ws && msg == RATA_MSG_SPACES) {
        if (ws->menu.open) { rata_menu_relayout(&ws->menu, ws->app); InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    if (!ws || !ws->share || !share_takes(hwnd, ws, msg, wp, lp)) r = window_proc(hwnd, msg, wp, lp);
    ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);    /* it may have gone */
    if (ws && ws->share) share_after(hwnd, ws, msg);
    if (ws && (msg == WM_MOUSEMOVE || msg == WM_TIMER || msg == WM_LBUTTONDOWN)) share_look(hwnd, ws);
    return r;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    static UINT s_panel;
    if (!s_panel) s_panel = RegisterWindowMessageW(RATA_SHM_PANEL_MSG);
    if (ws && s_panel && msg == s_panel) {
        show_bus(hwnd, ws, (uint32_t)wp);
        return 0;
    }

    /* Any message other than the animation tick and the paint it triggers is a real change, so it
       cancels the animation-only repaint: the next WM_PAINT redraws the whole window. */
    if (ws && msg == WM_MOUSEMOVE) ws->anim_was = ws->paint_anim && GetUpdateRect(hwnd, NULL, FALSE);
    if (ws && msg != WM_TIMER && msg != WM_PAINT) { ws->paint_anim = false; ws->paint_from_timer = false; }

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            ws = (RataWinState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ws);
            ws->left_open          = true;
            rata_library_init(&ws->lib);
            rata_preset_install();
            rata_preset_refresh();
            ws->notes_ui.open_node       = -1;
            ws->notes_ui.open_param_node = -1;
            ws->notes_ui.anchor_node     = -1;
            ws->note_edit          = -1;
            ws->note_drag          = -1;
            ws->param_note_node    = -1;
            ws->insp_node_idx      = -1;
            ws->replace_node       = -1;
            ws->hov_wire      = -1;
            ws->hov_pin_node  = -1;
            ws->hov_an        = -1;
            ws->eq_drag_pt         = -1;
            ws->lay_drag_wire      = -1;
            ws->hk_cap_wire        = -1;
            memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
            ws->hov_pwire          = -1;
            ws->hov_tab_node       = -1;
            ws->hov_tab            = -1;
            ws->vhk_cap            = -1;
            ws->mk_cap             = -1;
            rata_trigger_start(hwnd, RATA_MSG_TRIGGER);
            ws->lay_op_wire        = -1;
            ws->scr_crop_drag_mode = -1;
            ws->f_title = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_bold  = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_reg   = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_xs    = CreateFontW(12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_note       = CreateFontW(14, 0, 0, 0, FW_NORMAL, TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->f_note_title = CreateFontW(16, 0, 0, 0, FW_BOLD,   TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->f_note_link  = CreateFontW(14, 0, 0, 0, FW_NORMAL, TRUE, TRUE,  FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->watcher = rata_devices_watch_start(hwnd, RATA_MSG_DEV_CHANGE);
            rata_screen_init_all();
            rata_enhance_start(ws->app);
            ws->audio   = rata_audio_start(ws->app);
            start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
            if (ws->app->cfg.bg_image_path[0]) {
                load_bg_image_file(ws, ws->app->cfg.bg_image_path);
            }
            if (rata_make_room(ws->app)) rata_config_save(ws->app);   /* saved when the analyzers were cards */
            rata_undo_init(&ws->undo, ws->app);
            rata_diagnosis_map(ws->app);
    rata_match_view_map(ws->app);
            ws->drag0_node = -1;
            switch (rata_config_load_notice()) {
            case RATA_CFG_FROM_BACKUP: set_toast(ws, L"The last save was damaged: its backup was opened", 8000); break;
            case RATA_CFG_DAMAGED:     set_toast(ws, L"The last save was damaged: opened what was left (copy kept as rata.ini.damaged)", 8000); break;
            case RATA_CFG_NEWER:       set_toast(ws, L"Saved by a newer RATA: some settings may be missing (a copy was kept)", 8000); break;
            default: break;
            }
            SetTimer(hwnd, RATA_TIMER_ANIM, 16, NULL);
            DragAcceptFiles(hwnd, TRUE);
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
        case WM_DROPFILES: {                  /* files dropped on the map: each one a source */
            HDROP  d = (HDROP)wp;
            POINT  at;
            const UINT n = ws ? DragQueryFileW(d, 0xFFFFFFFFu, NULL, 0) : 0u;
            RECT   vp;
            DragQueryPoint(d, &at);
            if (n) vp = get_canvas_vp(ws);
            if (n && PtInRect(&vp, at) && ws->modal_mode == MODAL_NONE) {
                const int step = (int)(84.0f * ws->app->cfg.zoom);
                int got = 0;
                ws->replace_node = -1;
                for (UINT i = 0; i < n && i < 32u; ++i) {
                    wchar_t path[260];
                    RataMediaInfo in;
                    if (!DragQueryFileW(d, i, path, 260) || wcslen(path) > 250u) continue;
                    const int y = at.y + got * step;
                    RataNode t;
                    uint32_t w = 0u, h = 0u;
                    memset(&t, 0, sizeof(t));
                    t.kind = RATA_NODE_SCREEN;
                    swprintf(t.dev_id, 256, L"IMG:%.250ls", path);
                    if (rata_screen_drawn_size(&t, &w, &h)) {
                        char base[44], nm[64];
                        media_name(path, base);
                        unique_node_name(ws->app, base, nm, 48);
                        got += add_node_at_screen_ex(ws, RATA_NODE_SCREEN, 0, nm, t.dev_id, 0, at.x, y) >= 0;
                    } else if (rata_media_info(path, &in)) {
                        if (in.video) media_add_both(ws, path, &in, at.x, y);
                        else          media_add(ws, path, &in, false, at.x, y);
                        got++;
                    }
                }
                if (!got) set_toast(ws, L"Windows cannot read that as an image, a sound or a video", 2800);
                SetForegroundWindow(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            DragFinish(d);
            return 0;
        }
        case RATA_MSG_SHOT_DONE:
            if (ws && ws->shot) {
                bool ok = rata_shot_finish(ws->shot);
                ws->shot = NULL;
                set_toast(ws, ok ? ws->shot_msg : L"The screenshot could not be saved", 4500);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case RATA_MSG_DEV_READY: {
            RataDeviceList* dl = (RataDeviceList*)lp;
            if (ws) {
                InterlockedExchange(&ws->dev_enum_busy, 0);
                bool audio_devs = wp == RATA_ENUM_ALL;
                if (dl && !audio_devs) {
                    /* Sources only: the audio devices stay as they are */
                    const RataDeviceList* d = ws->devs_pending ? ws->devs_pending : &ws->app->devs;
                    memcpy(dl->inputs, d->inputs, sizeof(dl->inputs));
                    memcpy(dl->outputs, d->outputs, sizeof(dl->outputs));
                    dl->num_inputs  = d->num_inputs;
                    dl->num_outputs = d->num_outputs;
                }
                if (dl && ws->menu.open && (uint32_t)(GetTickCount() - ws->menu_open_ms) > 400u) {
                    /* An open menu keeps the rows being pointed at; the list waits for it to close */
                    free(ws->devs_pending);
                    ws->devs_pending = dl;
                    dl = NULL;
                }
                if (dl) {
                    bool changed = take_device_list(ws, dl);
                    if (audio_devs) rata_audio_sync(ws->audio);
                    if (changed && ws->menu.open) rata_menu_relayout(&ws->menu, ws->app);
                    if (changed) InvalidateRect(hwnd, NULL, FALSE);
                }
                if (ws->dev_enum_again) {
                    LONG what = ws->dev_enum_again;
                    ws->dev_enum_again = 0;
                    start_async_dev_enum(hwnd, ws, what);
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
                    !PtInRect(&ws->r_tb_freeze,  cpt) &&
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
                start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
                return 0;
            }
            if (ws && wp == RATA_TIMER_ANIM) {
                if (ws->simplify) simplify_poll(hwnd, ws);
                if (!undo_busy(hwnd, ws)) variant_poll(hwnd, ws);   /* before the undo poll: one step */
                rata_media_sync(ws->app);
                hotkeys_sync(hwnd, ws);
                vhotkeys_sync(hwnd, ws);
                mute_keys_sync(hwnd, ws);
                bool redraw = rata_canvas_tick_anim(&ws->app->cfg, &ws->anim);
                if (!undo_busy(hwnd, ws) && rata_make_room(ws->app)) {   /* an analyzer was added or shows more: part of that step */
                    rata_config_save(ws->app);
                    redraw = true;
                }
                if ((ws->an_live || ws->an_pics) && !rata_analyzer_frozen() && GetTickCount() - ws->last_anim_paint >= anim_every(ws, true) &&
                    ((ws->an_pics && rata_screen_analysis_new()) || ws->an_live)) {
                    ws->last_anim_paint = GetTickCount();
                    redraw = true;
                }
                if (ws->devs_pending && !ws->menu.open) {
                    if (take_device_list(ws, ws->devs_pending)) { rata_audio_sync(ws->audio); redraw = true; }
                    free(ws->devs_pending);
                    ws->devs_pending = NULL;
                }
                if (rata_config_flush(ws->app, false)) {
                    ws->save_fail_told = false;
                } else if (!ws->save_fail_told) {
                    ws->save_fail_told = true;
                    set_toast(ws, L"RATA can't save its settings file (disk full or in use?). It keeps trying.", 8000);
                    redraw = true;
                }
                bool redraw_insp = false;   /* only an inspector meter/graph animates */
                if (ws->toast[0] && GetTickCount() >= ws->toast_until) {
                    ws->toast[0] = L'\0';
                    redraw = true;
                }
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && (ws->underlay || rata_node_is_media(&ws->app->nodes[sni]) ||
                                 rata_node_is_wasapi(ws->app->nodes[sni].kind) || ws->app->nodes[sni].kind == RATA_NODE_BUS || ws->app->nodes[sni].kind == RATA_NODE_VOICE ||
                                 (dyn_is_graph_node(&ws->app->nodes[sni]) && ws->app->nodes[sni].fx.on) ||
                                 ((rata_node_has_notes(&ws->app->nodes[sni]) || (ws->app->nodes[sni].kind == RATA_NODE_AUDIO_PROC && ws->app->nodes[sni].proc_type == RATA_APROC_HUM)) && ws->app->nodes[sni].fx.on))) {
                    redraw_insp = true;
                }
                DWORD now_ms = GetTickCount();
                if (now_ms - ws->undo_poll_ms >= 50u) {
                    ws->undo_poll_ms = now_ms;
                    /* A drag or a dialog that just ended closes its step at once, so two quick
                       drags stay two steps; other changes (keys, wheel) wait to settle */
                    bool busy = undo_busy(hwnd, ws);
                    rata_undo_poll(&ws->undo, ws->app, busy, now_ms, ws->undo_was_busy && !busy);
                    ws->undo_was_busy = busy;
                }
                if (lib_poll_sources(hwnd, ws, false)) redraw = true;
                {
                    /* Caret blink of the focused text field */
                    static DWORD last_blink = 0;
                    DWORD blink = now_ms / 500u;
                    if ((ws->lib.search_focus || ws->modal_mode != MODAL_NONE) && blink != last_blink) redraw = true;
                    last_blink = blink;
                }
                uint32_t pv_seq = rata_screen_preview_seq();
                if (pv_seq != ws->last_scr_pv_seq) {
                    redraw_insp = true;   /* the picture is in the inspector: taken as seen when painted */
                }
                static DWORD last_rec_ui_ms = 0;
                if ((uint32_t)(now_ms - last_rec_ui_ms) >= 200u) {
                    last_rec_ui_ms = now_ms;
                    rata_enhance_sync(ws->app);
                    int act = recording_or_live(ws);
                    keep_awake(ws, act);
                    if (tell_failures(ws) || act) redraw = true;
                }
                if (redraw) {
                    ws->last_scr_pv_seq = pv_seq;
                    ws->paint_anim = false;
                    ws->paint_from_timer = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                } else if (redraw_insp && (uint32_t)(now_ms - ws->last_anim_paint) >= anim_every(ws, false)) {
                    /* Inspector-only animation: ~33 fps, and paint_window keeps the map/library */
                    ws->last_anim_paint = now_ms;
                    ws->last_scr_pv_seq = pv_seq;
                    ws->paint_anim = !GetUpdateRect(hwnd, NULL, FALSE) || ws->paint_anim;
                    ws->paint_from_timer = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_SETCURSOR:
            if (ws && LOWORD(lp) == HTCLIENT) {
                POINT pt = { ws->mouse_x, ws->mouse_y };
                if ((ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) ||
                    (ws->modal_mode == MODAL_NONE && ws->left_open && PtInRect(&ws->lib.r_search, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else if (ws->insp_drag_slider == 33 || (ws->modal_mode == MODAL_NONE && !ws->menu.open && GetCapture() != hwnd &&
                           PtInRect(&ws->r_insp_panel, pt) && pt.x < ws->r_insp_panel.left + 5)) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                } else if (ws->insp_drag_slider >= FX_DRAG_VALUE || (ws->modal_mode == MODAL_NONE && GetCapture() != hwnd && fx_over_number(ws, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));   /* numbers can be dragged */
                } else if (ws->modal_mode == MODAL_NOTE &&
                           (PtInRect(&ws->r_note_title, pt) || PtInRect(&ws->r_modal_input, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else if (ws->modal_mode == MODAL_NONE && !ws->dragging_nodes && !ws->panning &&
                           note_hit_type_at(ws, pt) == RATA_NH_LINK) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                } else if (ws->note_resizing || (ws->modal_mode == MODAL_NONE && !ws->dragging_nodes && !ws->panning &&
                           note_hit_type_at(ws, pt) == RATA_NH_MAP_RESIZE)) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENWSE));
                } else if (ws->panning || ws->dragging_nodes || ws->panel_dragging) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                } else if (ws->wiring || ws->hov_pin_node >= 0) {
                    SetCursor(LoadCursor(NULL, IDC_CROSS));
                } else if (ws->modal_mode == MODAL_NONE && (ws->hov_tab_node >= 0 ||
                           (ws->app->map_scope && (ws->vp_hov.part == RATA_VP_CHIP || ws->vp_hov.part == RATA_VP_KEY ||
                                                   ws->vp_hov.part == RATA_VP_ADD || ws->vp_hov.part == RATA_VP_CLOSE)))) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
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

            if (text_fields_drag(ws, x, y)) {
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0) vdrag_move(ws, x, y);
            if (ws->insp_drag_slider != 0) {
                int sni = get_active_insp_node(ws);
                if (ws->insp_drag_slider == 33) {   /* the inspector's left edge */
                    int iw = ws->w - x;
                    ws->app->cfg.insp_w = iw < RATA_RIGHT_MIN_W ? RATA_RIGHT_MIN_W : (iw > RATA_RIGHT_MAX_W ? RATA_RIGHT_MAX_W : iw);
                    ws->insp_bg_valid = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (ws->insp_drag_slider == 34) {
                    if (sni >= 0) tuner_ref_drag(ws, &ws->app->nodes[sni]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider >= 35 && ws->insp_drag_slider <= 37) {
                    media_drag(ws, sni, x, false);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 32) {
                    rvb_room_drag(ws, &ws->app->nodes[sni], false);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 31) {
                    dyn_graph_drag(ws, &ws->app->nodes[sni], false);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 30) {
                    lay_fade_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 29) {
                    lay_opacity_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 28) {
                    scr_rot_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider >= 100) {
                    fx_insp_drag_slider(ws, &ws->app->nodes[sni]);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                } else if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    RECT tr;
                    switch (ws->insp_drag_slider) {
                        case 1: tr = ws->ih.r_insp_gain_slider; break;
                        case 2: tr = ws->ih.r_insp_norm_slider; break;
                        case 5: tr = ws->ih.r_insp_comp_thresh_slider; break;
                        case 6: tr = ws->ih.r_insp_comp_ratio_slider; break;
                        case 7: tr = ws->ih.r_insp_comp_makeup_slider; break;
                        case 8: tr = ws->ih.r_insp_lim_ceil_slider; break;
                        case 16: tr = ws->ih.r_insp_at_trig_slider; break;
                        case 17: tr = ws->ih.r_insp_at_wait_slider; break;
                        case 18: tr = ws->ih.r_insp_vib_rate_slider; break;
                        case 19: tr = ws->ih.r_insp_vib_trig_slider; break;
                        case 20: tr = ws->ih.r_insp_vib_wait_slider; break;
                        case 21: tr = ws->ih.r_insp_vib_delay_slider; break;
                        case 24: tr = ws->ih.r_insp_vp_hue_slider; break;
                        case 25: tr = ws->ih.r_insp_vp_sat_slider; break;
                        case 26: tr = ws->ih.r_insp_vp_light_slider; break;
                        case 27: tr = ws->ih.r_insp_venc_q; break;
                        case 40: tr = ws->ih.r_insp_venc_speed; break;
                        case 41: tr = ws->ih.r_insp_aenc_off; break;
                        default: insp_mix_rects(ws, ws->insp_drag_slider - 9, &tr, NULL); break;
                    }
                    int tw = tr.right - tr.left;
                    vdrag_keep_in(ws, tr);
                    float t = (tw > 1) ? ((ws->vd_x - (float)tr.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    switch (ws->insp_drag_slider) {
                        case 1:
                            nd->gain_on  = true;
                            nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                            if (!(wp & MK_SHIFT) && fabsf(nd->gain_db) < 0.02f * (nd->gain_max_db - nd->gain_min_db)) nd->gain_db = 0.0f;
                            break;
                        case 2:
                            nd->norm_target_db = nd->norm_min_db + t * (nd->norm_max_db - nd->norm_min_db);
                            if (nd->norm_target_db > 0.0f) nd->norm_target_db = 0.0f;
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
                            /* logarithmic: equal travel per octave of rate */
                            if (nd->vib_rate_unit == RATA_VIB_BPM) {
                                nd->vib_rate_bpm = roundf(20.0f * powf(300.0f / 20.0f, t));
                            } else {
                                nd->vib_rate_ms = roundf(20.0f * powf(5000.0f / 20.0f, t));
                            }
                            break;
                        case 19:
                            nd->vib_trig_db = -60.0f + t * 60.0f;
                            break;
                        case 20:
                            nd->vib_wait_s = 0.05f + t * 4.95f;
                            break;
                        case 21:
                            nd->vib_delay_ms = roundf(0.5f * powf(40.0f, t) * 100.0f) / 100.0f;      /* to 20 ms; more by typing it */
                            break;
                        case 24:
                            nd->vp_hsl_on = true;
                            nd->vp_hue = -180.0f + t * 360.0f;
                            break;
                        case 25:
                            nd->vp_hsl_on = true;
                            nd->vp_sat = -100.0f + t * 200.0f;
                            break;
                        case 26:
                            nd->vp_hsl_on = true;
                            nd->vp_light = -100.0f + t * 200.0f;
                            break;
                        case 27:
                        case 40:
                        case 41:
                            enc_slider_set(nd, ws->insp_drag_slider, t, (wp & MK_SHIFT) != 0);
                            break;
                        default: {
                            float* mp = insp_mix_ptr(nd, ws->insp_drag_slider - 9);
                            if (mp) *mp = t;
                            break;
                        }
                    }
                    if (ws->insp_drag_slider >= 24 && ws->insp_drag_slider <= 26) {
                        refresh_video_node(ws->app, sni);
                    } else {
                        rata_audio_sync(ws->audio);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->eq_drag_pt >= 0) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->eq_drag_kind >= 10) {
                    fx_insp_drag_point(ws, &ws->app->nodes[sni]);
                    fx_notify(ws, sni);
                    InvalidateRect(hwnd, NULL, FALSE);
                } else if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    int ek = ws->eq_drag_kind;
                    RataEqCurve* ec = (ek == 2) ? &nd->vp_curve : &nd->eq;
                    int k = ws->eq_drag_pt;
                    if (k >= 0 && k < ec->num_pts) {
                        RECT pr = (ek == 2) ? ws->ih.r_insp_vp_cv_plot : ws->ih.eq_box.plot;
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
                        if (ek == 2) {
                            refresh_video_node(ws->app, sni);
                        } else {
                            rata_audio_sync(ws->audio);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (ws->scr_crop_drag_mode >= 0) {
                int sni = get_active_insp_node(ws);
                int fw = ws->scr_crop_frame.right  - ws->scr_crop_frame.left;
                int fh = ws->scr_crop_frame.bottom - ws->scr_crop_frame.top;
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN && fw > 1 && fh > 1) {
                    RataNode* nd = &ws->app->nodes[sni];
                    float dx = (float)(x - ws->scr_crop_mx) / (float)fw;
                    float dy = (float)(y - ws->scr_crop_my) / (float)fh;
                    float nx = ws->scr_crop_dx, ny = ws->scr_crop_dy;
                    float nw = ws->scr_crop_dw, nh = ws->scr_crop_dh;
                    const float min_sz = 0.05f;
                    bool lock_ar = nd->scr_crop_lock_ar || (nd->scr_crop_aspect != RATA_ASP_FREE);
                    if (ws->scr_crop_drag_mode == 0) {
                        nx += dx;
                        ny += dy;
                        if (nx < 0.0f) nx = 0.0f;
                        if (ny < 0.0f) ny = 0.0f;
                        if (nx + nw > 1.0f) nx = 1.0f - nw;
                        if (ny + nh > 1.0f) ny = 1.0f - nh;
                    } else if (lock_ar) {
                        float ar = get_screen_crop_norm_ar(nd);
                        if (ar <= 0.01f) ar = (ws->scr_crop_dh > 0.01f) ? (ws->scr_crop_dw / ws->scr_crop_dh) : 1.0f;
                        if (ar < 0.05f) ar = 0.05f;
                        float sx = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 3) ? -dx : dx;
                        float sy = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 2) ? -dy : dy;
                        if (fabsf(sx) >= fabsf(sy) * ar) { nw = ws->scr_crop_dw + sx; nh = nw / ar; }
                        else                             { nh = ws->scr_crop_dh + sy; nw = nh * ar; }
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        float max_w = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 3) ? rx : (1.0f - ws->scr_crop_dx);
                        float max_h = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 2) ? by : (1.0f - ws->scr_crop_dy);
                        if (nw > max_w) { nw = max_w; nh = nw / ar; }
                        if (nh > max_h) { nh = max_h; nw = nh * ar; }
                        if (nw < min_sz) { nw = min_sz; nh = nw / ar; }
                        if (nh < min_sz) { nh = min_sz; nw = nh * ar; }
                        if (ws->scr_crop_drag_mode == 1)      { nx = rx - nw; ny = by - nh; }
                        else if (ws->scr_crop_drag_mode == 2) { ny = by - nh; }
                        else if (ws->scr_crop_drag_mode == 3) { nx = rx - nw; }
                    } else if (ws->scr_crop_drag_mode == 1) {
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        nx = ws->scr_crop_dx + dx; if (nx < 0.0f) nx = 0.0f; if (rx - nx < min_sz) nx = rx - min_sz;
                        ny = ws->scr_crop_dy + dy; if (ny < 0.0f) ny = 0.0f; if (by - ny < min_sz) ny = by - min_sz;
                        nw = rx - nx; nh = by - ny;
                    } else if (ws->scr_crop_drag_mode == 2) {
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        nw = ws->scr_crop_dw + dx; if (nw < min_sz) nw = min_sz; if (ws->scr_crop_dx + nw > 1.0f) nw = 1.0f - ws->scr_crop_dx;
                        ny = ws->scr_crop_dy + dy; if (ny < 0.0f) ny = 0.0f; if (by - ny < min_sz) ny = by - min_sz;
                        nh = by - ny;
                    } else if (ws->scr_crop_drag_mode == 3) {
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        nx = ws->scr_crop_dx + dx; if (nx < 0.0f) nx = 0.0f; if (rx - nx < min_sz) nx = rx - min_sz;
                        nw = rx - nx;
                        nh = ws->scr_crop_dh + dy; if (nh < min_sz) nh = min_sz; if (ws->scr_crop_dy + nh > 1.0f) nh = 1.0f - ws->scr_crop_dy;
                    } else if (ws->scr_crop_drag_mode == 4) {
                        nw = ws->scr_crop_dw + dx; if (nw < min_sz) nw = min_sz; if (ws->scr_crop_dx + nw > 1.0f) nw = 1.0f - ws->scr_crop_dx;
                        nh = ws->scr_crop_dh + dy; if (nh < min_sz) nh = min_sz; if (ws->scr_crop_dy + nh > 1.0f) nh = 1.0f - ws->scr_crop_dy;
                    }
                    nd->scr_crop_x = nx;
                    nd->scr_crop_y = ny;
                    nd->scr_crop_w = nw;
                    nd->scr_crop_h = nh;
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->lay_drag_wire >= 0 && ws->lay_drag_wire < RATA_MAX_WIRES &&
                ws->app->wires[ws->lay_drag_wire].used) {
                RataWire* wr = &ws->app->wires[ws->lay_drag_wire];
                int fw = ws->lay_drag_frame.right  - ws->lay_drag_frame.left;
                int fh = ws->lay_drag_frame.bottom - ws->lay_drag_frame.top;
                if (fw > 1 && fh > 1 && !wr->vid_lock_pos) {
                    float dx = (float)(x - ws->lay_drag_mx) / (float)fw;
                    float dy = (float)(y - ws->lay_drag_my) / (float)fh;
                    float nx = ws->lay_drag_vx, ny = ws->lay_drag_vy;
                    float nw = ws->lay_drag_vw, nh = ws->lay_drag_vh;
                    const float min_sz = 0.08f;
                    bool lock_ar = wr->vid_lock_ar || (wr->vid_aspect != RATA_ASP_FREE);
                    if (ws->lay_drag_mode == 0) {
                        nx += dx;
                        ny += dy;
                    } else if (lock_ar) {
                        float ar = (ws->lay_drag_vh > 0.01f) ? (ws->lay_drag_vw / ws->lay_drag_vh) : 1.0f;
                        if (wr->vid_aspect != RATA_ASP_FREE && wr->src_node >= 0 && wr->dst_node >= 0) {
                            uint32_t rw = 1920u, rh = 1080u;
                            rata_screen_resolve_dims(&ws->app->nodes[wr->dst_node], &rw, &rh);
                            float tar = rata_screen_get_aspect_float(&ws->app->nodes[wr->src_node], wr->vid_aspect);
                            if (tar > 0.05f && rw > 1u && rh > 1u) ar = tar * ((float)rh / (float)rw);
                        }
                        if (ar < 0.05f) ar = 0.05f;
                        float sx = (ws->lay_drag_mode == 1 || ws->lay_drag_mode == 3) ? -dx : dx;
                        float sy = (ws->lay_drag_mode == 1 || ws->lay_drag_mode == 2) ? -dy : dy;
                        if (fabsf(sx) >= fabsf(sy) * ar) {
                            nw = ws->lay_drag_vw + sx;
                            nh = nw / ar;
                        } else {
                            nh = ws->lay_drag_vh + sy;
                            nw = nh * ar;
                        }
                        if (nw < min_sz) { nw = min_sz; nh = nw / ar; }
                        if (nh < min_sz) { nh = min_sz; nw = nh * ar; }
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        if (ws->lay_drag_mode == 1)      { nx = rx - nw; ny = by - nh; }
                        else if (ws->lay_drag_mode == 2) { ny = by - nh; }
                        else if (ws->lay_drag_mode == 3) { nx = rx - nw; }
                    } else if (ws->lay_drag_mode == 1) {
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        nx = ws->lay_drag_vx + dx;
                        ny = ws->lay_drag_vy + dy;
                        if (rx - nx < min_sz) nx = rx - min_sz;
                        if (by - ny < min_sz) ny = by - min_sz;
                        nw = rx - nx;
                        nh = by - ny;
                    } else if (ws->lay_drag_mode == 2) {
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        nw = ws->lay_drag_vw + dx;
                        if (nw < min_sz) nw = min_sz;
                        ny = ws->lay_drag_vy + dy;
                        if (by - ny < min_sz) ny = by - min_sz;
                        nh = by - ny;
                    } else if (ws->lay_drag_mode == 3) {
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        nx = ws->lay_drag_vx + dx;
                        if (rx - nx < min_sz) nx = rx - min_sz;
                        nw = rx - nx;
                        nh = ws->lay_drag_vh + dy;
                        if (nh < min_sz) nh = min_sz;
                    } else if (ws->lay_drag_mode == 4) {
                        nw = ws->lay_drag_vw + dx;
                        nh = ws->lay_drag_vh + dy;
                        if (nw < min_sz) nw = min_sz;
                        if (nh < min_sz) nh = min_sz;
                    }
                    if (nx < -1.5f) nx = -1.5f;
                    if (nx >  1.5f) nx =  1.5f;
                    if (ny < -1.5f) ny = -1.5f;
                    if (ny >  1.5f) ny =  1.5f;
                    if (nw >  2.5f) nw =  2.5f;
                    if (nh >  2.5f) nh =  2.5f;
                    wr->vid_x = nx;
                    wr->vid_y = ny;
                    wr->vid_w = nw;
                    wr->vid_h = nh;
                    int sni = get_active_insp_node(ws);
                    if (sni >= 0) rata_export_update_live(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->note_drag >= 0 && ws->note_resizing) {
                RataNote* n = &ws->app->notes[ws->note_drag];
                RECT vp = get_canvas_vp(ws);
                float wx = 0.0f, wy = 0.0f;
                rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                float nw = ws->note_drag_w0 + (wx - ws->drag_origin_wx);
                float nh = ws->note_drag_h0 + (wy - ws->drag_origin_wy);
                n->w = (nw < 120.0f) ? 120.0f : (nw > 900.0f ? 900.0f : nw);
                n->h = (nh < 60.0f) ? 60.0f : (nh > 900.0f ? 900.0f : nh);
                InvalidateRect(hwnd, NULL, FALSE);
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
                if (GetKeyState(VK_SHIFT) < 0) {
                    /* Shift: straight moves along 0, 15, 30 ... 345 degrees */
                    const float step = 3.14159265f / 12.0f;
                    float ang  = roundf(atan2f(ddy, ddx) / step) * step;
                    float proj = ddx * cosf(ang) + ddy * sinf(ang);
                    ddx = proj * cosf(ang);
                    ddy = proj * sinf(ang);
                }
                for (int i = 0; i < rata_top.nodes; ++i) {
                    if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                        ws->app->nodes[i].x = ws->drag_start_x[i] + ddx;
                        ws->app->nodes[i].y = ws->drag_start_y[i] + ddy;
                    }
                }
                for (int n = 0; n < rata_top.notes; ++n) {
                    RataNote* nt = &ws->app->notes[n];
                    if (nt->used && nt->kind == RATA_NOTE_MAP && ws->sel_notes[n]) {
                        nt->x = ws->note_start_x[n] + ddx;
                        nt->y = ws->note_start_y[n] + ddy;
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
            int o_pin = ws->hov_pin_node, o_wire = ws->hov_wire, o_pw = ws->hov_pwire, o_tab = ws->hov_tab_node, o_zone = ws->hov_zone, o_an = ws->hov_an;
            ws->hov_zone = 0;
            ws->hov_an   = -1;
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
                ws->hov_pwire = (ws->wiring || ws->hov_pin_node >= 0 || ws->hov_wire >= 0) ? -1 : rata_canvas_hit_pwire(ws->app, vp, x, y);
                if (ws->wiring || !rata_canvas_hit_var_tab(ws->app, vp, x, y, &ws->hov_tab_node, &ws->hov_tab)) ws->hov_tab_node = -1;
                int an = rata_canvas_hit_node(ws->app, vp, x, y);
                if (an >= 0 && ws->hov_pin_node < 0 && rata_canvas_an_visible(ws->app, vp, an)) ws->hov_an = an;
            } else {
                ws->hov_pin_node = -1;
                ws->hov_wire     = -1;
                ws->hov_pwire    = -1;
                ws->hov_tab_node = -1;
            }
            ws->vp_hov.part = RATA_VP_NONE;
            if (ws->app->map_scope && ws->modal_mode == MODAL_NONE) ws->vp_hov = rata_varpanel_hit(&ws->vpanel, (POINT){ x, y });

            /* Repaint what the move can have changed */
            POINT mp = { x, y };
            if (ws->modal_mode == MODAL_NONE && !ws->app->map_scope && !ws->wiring && GetCapture() != hwnd) {
                if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, mp)) {
                    ws->hov_zone = PtInRect(&ws->r_insp_content, mp) ? 2 : 0;
                } else if (PtInRect(&vp, mp) && !(ws->left_open && PtInRect(&ws->r_bus_panel, mp)) && y < ws->h - RATA_SB_H && y >= RATA_TB_H) {
                    bool hov = ws->hov_pin_node >= 0 || ws->hov_wire >= 0 || ws->hov_pwire >= 0 || ws->hov_tab_node >= 0 || ws->hov_an >= 0 || rata_notes_hit(&ws->notes_ui, mp, 0);
                    ws->hov_zone = hov ? 0 : 1;
                }
            }
            bool calm = o_an < 0 && o_pin < 0 && o_wire < 0 && o_pw < 0 && o_tab < 0 && ws->hov_zone == o_zone;
            if (calm && ws->hov_zone == 1) {
                RECT sb = { 0, ws->h - RATA_SB_H, ws->w, ws->h };
                if (ws->anim_was) ws->paint_anim = true;   /* a meter waiting to be painted stays just that */
                InvalidateRect(hwnd, &sb, FALSE);
            } else if (calm && ws->hov_zone == 2) {
                repaint_insp(hwnd, ws);
            } else {
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (!ws) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ws->mouse_x = pt.x;
            ws->mouse_y = pt.y;
            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_click(hwnd, ws, pt, true);
                return 0;
            }
            if (ws->modal_mode == MODAL_DSP_VAL && ws->modal_inline && ws->modal_param_id == DSP_PARAM_TUNER_REF &&
                PtInRect(&ws->ih.r_insp_tuner_ref, pt) && strcmp(ws->modal_buf, ws->modal_init) == 0) {
                /* the first click opened the number: the second one puts 440 back */
                ws->modal_mode = MODAL_NONE;
                tuner_ref_set(ws, &ws->app->nodes[ws->modal_node_idx], 440.0f);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                rata_te_mouse_down(&ws->modal_te, ws->surf.hdc, pt.x, false, true);   /* the word */
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && ws->left_open && PtInRect(&ws->lib.r_search, pt) &&
                !PtInRect(&ws->lib.r_search_clear, pt)) {
                ws->lib.search_focus = true;
                rata_te_mouse_down(&ws->lib.search_te, ws->surf.hdc, pt.x, false, true);   /* the word */
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && ws->left_open && PtInRect(&ws->lib.r_panel, pt)) {
                /* Double-click on an entry: added in the middle of the visible map */
                const RataLibItem* it = rata_library_item_at(&ws->lib, pt);
                if (it && !it->action_row) {
                    RataLibItem item = *it;
                    int cx, cy;
                    visible_map_center(ws, &cx, &cy);
                    lib_add_item(hwnd, ws, &item, cx, cy);
                    return 0;
                }
                if (rata_library_header_at(&ws->lib, pt) >= 0) return 0;
                goto handle_lbuttondown;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && rata_notes_hit(&ws->notes_ui, pt, 1)) return 0;
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && !PtInRect(&ws->r_insp_panel, pt)) {
                /* Variants: the panel's name renames the variant, a position chip (or a tab on a
                   Variant node) its position; a Variant node opens its inside */
                RataAppState* st = ws->app;
                RECT vp = get_canvas_vp(ws);
                int sv = (int)st->map_scope - 1;
                RataVarPanelHit vh = { RATA_VP_MAP, -1 };
                if (sv >= 0) vh = rata_varpanel_hit(&ws->vpanel, pt);
                if (vh.part == RATA_VP_NAME) {
                    open_modal(ws, MODAL_RENAME_VARIANT, sv, st->variants[sv].name);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part == RATA_VP_CHIP) {
                    open_modal(ws, MODAL_RENAME_POSITION, sv * RATA_VARIANT_MAX_POS + vh.pos, st->variants[sv].pos_name[vh.pos]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part != RATA_VP_MAP) return 0;   /* the rest of the panel and the dimmed map */
                int tn = -1, tp = 0;
                if (PtInRect(&vp, pt) && rata_canvas_hit_var_tab(st, vp, pt.x, pt.y, &tn, &tp)) {
                    int v = (int)st->nodes[tn].var_ref - 1;
                    open_modal(ws, MODAL_RENAME_POSITION, v * RATA_VARIANT_MAX_POS + tp, st->variants[v].pos_name[tp]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                int hn = PtInRect(&vp, pt) ? rata_canvas_hit_node(st, vp, pt.x, pt.y) : -1;
                if (hn >= 0 && st->nodes[hn].kind == RATA_NODE_VARIANT) {
                    variant_panel_open(hwnd, ws, (int)st->nodes[hn].var_ref - 1);
                    return 0;
                }
                if (hn >= 0 && rata_variant_is_special(st->nodes[hn].kind)) return 0;   /* Variant In / Out: nothing to set */
            }
            if (!ws->menu.open) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt) && PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    if (rata_node_fx_def(nd)) {
                        bool did = ws->modal_mode == MODAL_NONE && (notes_dblclk(hwnd, ws, nd, pt) || fx_insp_dblclk(hwnd, ws, nd, pt));
                        if (did || nd->kind != RATA_NODE_SCREEN) return 0;   /* a Screen has buttons of its own, clicked fast */
                    }
                    if (nd->kind == RATA_NODE_VIDEO_PROC) {
                        bool sc_chg = false;
                        if (PtInRect(&ws->ih.r_insp_vp_hue_slider, pt))        { nd->vp_hue   = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_sat_slider, pt))   { nd->vp_sat   = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_light_slider, pt)) { nd->vp_light = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_cv_plot, pt)) {
                            RECT pr = ws->ih.r_insp_vp_cv_plot;
                            RataEqCurve* ec = &nd->vp_curve;
                            for (int k = 0; k < ec->num_pts; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int dx = pt.x - px_k, dy = pt.y - py_k;
                                if (dx * dx + dy * dy <= 81) {
                                    ec->pts[k].y_db = ec->pts[k].x_norm * 255.0f;
                                    sc_chg = true;
                                    break;
                                }
                            }
                        }
                        if (sc_chg) {
                            refresh_video_node(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_gain_slider, pt)) {
                        nd->gain_db = 0.0f;
                        if (nd->gain_min_db > 0.0f) nd->gain_min_db = 0.0f;
                        if (nd->gain_max_db < 0.0f) nd->gain_max_db = 0.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_norm_slider, pt)) {
                        nd->norm_target_db = -6.0f;
                        if (nd->norm_min_db > -6.0f) nd->norm_min_db = -6.0f;
                        if (nd->norm_max_db < -6.0f) nd->norm_max_db = -6.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_rate_slider, pt)) {
                        if (nd->vib_rate_unit == RATA_VIB_BPM) nd->vib_rate_bpm = 120.0f;
                        else                                   nd->vib_rate_ms  = 200.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_trig_slider, pt)) {
                        nd->vib_trig_db = -40.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_slider, pt)) {
                        nd->vib_wait_s = 1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_delay_slider, pt)) {
                        nd->vib_delay_ms = 3.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt)) {
                        nd->comp_thresh_db = -18.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt)) {
                        nd->comp_ratio = 4.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_makeup_slider, pt)) {
                        nd->comp_makeup_db = 0.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lim_ceil_slider, pt)) {
                        nd->lim_ceiling_db = -1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    for (int m = 0; m < RATA_INSP_MIX_N; ++m) {
                        RECT msl;
                        insp_mix_rects(ws, m, &msl, NULL);
                        if (PtInRect(&msl, pt)) {
                            float* mp = insp_mix_ptr(nd, m);
                            if (mp) *mp = 1.0f;
                            rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    if (PtInRect(&ws->ih.eq_box.plot, pt)) {
                        RECT pr = ws->ih.eq_box.plot;
                        RataEqCurve* ec = &nd->eq;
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
                            const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 0);
                            if (nh && (nh->type == RATA_NH_MAP || nh->type == RATA_NH_MAP_RESIZE)) {
                                note_editor_open(ws, nh->note, false);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                            if (nh) return 0;   /* note tabs and cards: the first click did it */
                            if (rata_canvas_hit_wire(ws->app, vp, pt.x, pt.y) < 0) {
                                /* Double-click on the empty map: same as Organize > Locate > Center */
                                RataMenuResult loc = { RATA_ACT_LOCATE_CENTER, 0 };
                                apply_menu_action(hwnd, ws, loc, -1);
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
            rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);   /* a new action starts a new step */
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->mouse_x = x;
            ws->mouse_y = y;
            vdrag_begin(ws, (float)x, (float)y);
            ws->press_insp = false;
            if (!PtInRect(&ws->r_modal_input, pt)) modal_leave_inline(hwnd, ws);   /* and the click goes on */
            if (ws->vhk_cap >= 0) { ws->vhk_cap = -1; set_toast(ws, L"Key not changed", 1200); InvalidateRect(hwnd, NULL, FALSE); }
            const int mk_was_cap = ws->mk_cap;
            ws->mk_cap = -1;
            int hk_was_cap = ws->hk_cap_wire;
            if (hk_was_cap >= 0) { ws->hk_cap_wire = -1; InvalidateRect(hwnd, NULL, FALSE); }
            ws->drag0_node = get_active_insp_node(ws);
            if (ws->drag0_node >= 0) {
                ws->drag0_nd = ws->app->nodes[ws->drag0_node];
                memcpy(ws->drag0_wires, ws->app->wires, sizeof(ws->drag0_wires));
            }

            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_click(hwnd, ws, pt, false);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (PtInRect(&ws->r_modal_ok, pt)) {
                    commit_modal(hwnd, ws);
                } else if (PtInRect(&ws->r_modal_input, pt)) {
                    rata_te_mouse_down(&ws->modal_te, ws->surf.hdc, pt.x, (GetKeyState(VK_SHIFT) & 0x8000) != 0, false);
                    SetCapture(hwnd);
                } else if (PtInRect(&ws->r_modal_cancel, pt) || !PtInRect(&ws->r_modal_box, pt)) {
                    ws->modal_mode = MODAL_NONE; ws->replace_node = -1;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (!ws->menu.open) ws->loose = false;
            if (ws->menu.open) {
                int target_idx = ws->menu.target_idx;
                /* An Add action picked from a selection menu is a Replace of its node */
                int repl = (ws->menu.root_group == RATA_GRP_SEL_CTX) ? ws->menu.replace_node : -1;
                bool consumed = false;
                RataMenuResult res = rata_menu_on_click(&ws->menu, x, y, ws->app, &consumed);
                if (res.action != RATA_ACT_NONE) {
                    ws->replace_node = repl;
                    apply_menu_action(hwnd, ws, res, target_idx);
                    if (ws->modal_mode == MODAL_NONE) ws->replace_node = -1; /* New... keeps it until the modal closes */
                    return 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                if (consumed) return 0;
            }

            if (PtInRect(&ws->r_tb_close, pt)) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (PtInRect(&ws->r_tb_min,   pt)) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_max,   pt)) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_freeze, pt)) { toggle_freeze(hwnd, ws); return 0; }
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

            /* Notes beside the inspector (tabs, unfolded cards) sit over everything but menus */
            {
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 1);
                if (nh) { notes_click(hwnd, ws, nh); return 0; }
            }

            /* Library: search, sections, groups, drag-and-drop */
            if (lib_lbutton(hwnd, ws, pt)) return 0;

            /* Docked right sticky node DSP inspector interactions */
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                RataNode* nd = &ws->app->nodes[sni];
                if (pt.x < ws->r_insp_panel.left + 5) {
                    ws->insp_drag_slider = 33;
                    SetCapture(hwnd);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_close, pt)) {
                    ws->insp_node_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_mute, pt)) {
                    nd->muted     = !nd->muted;
                    nd->mute_held = 0u;                        /* this is how it stays, whatever is held */
                    mute_changed(hwnd, ws, sni);
                    return 0;
                }
                if (!PtInRect(&ws->r_insp_content, pt)) return 0;
                ws->press_insp = true;

                if (mute_key_click(hwnd, ws, sni, pt, mk_was_cap)) return 0;
                if (media_click(hwnd, ws, sni, pt)) { InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (nd->kind == RATA_NODE_SCREEN) {
                    if (PtInRect(&ws->ih.r_insp_src_font, pt)) {
                        src_font_pick(hwnd, ws, sni);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_src, pt)) {
                        if (wcsncmp(nd->dev_id, L"TXT:", 4) == 0) {
                            src_text_edit(ws, sni);
                        } else if (src_image_pick(hwnd, ws, nd->dev_id)) {
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                        }
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_cursor, pt)) {
                        nd->scr_cursor = !nd->scr_cursor;
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_rot_dial, pt)) {
                        ws->insp_drag_slider = 28;
                        SetCapture(hwnd);
                        scr_rot_drag(ws, sni, pt);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    {
                        static const float kPre[4] = { -90.0f, 0.0f, 90.0f, 180.0f };
                        bool hit = false;
                        for (int b = 0; b < 4; ++b) {
                            if (PtInRect(&ws->ih.r_insp_scr_rot_pre[b], pt)) { nd->scr_rotate = kPre[b]; hit = true; }
                        }
                        if (PtInRect(&ws->ih.r_insp_scr_flip_h, pt)) { nd->scr_flip_h = !nd->scr_flip_h; hit = true; }
                        if (PtInRect(&ws->ih.r_insp_scr_flip_v, pt)) { nd->scr_flip_v = !nd->scr_flip_v; hit = true; }
                        if (PtInRect(&ws->ih.r_insp_scr_orient_reset, pt)) {
                            nd->scr_rotate = 0.0f; nd->scr_flip_h = false; nd->scr_flip_v = false; hit = true;
                        }
                        if (hit) {
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE); return 0;
                        }
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_aspect, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_CROP_ASPECT, sni, ws->ih.r_insp_scr_crop_aspect, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_lock_ar, pt)) {
                        nd->scr_crop_lock_ar = !nd->scr_crop_lock_ar;
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_center, pt) || PtInRect(&ws->ih.r_insp_scr_crop_left, pt) ||
                        PtInRect(&ws->ih.r_insp_scr_crop_right, pt)  || PtInRect(&ws->ih.r_insp_scr_crop_top, pt)  ||
                        PtInRect(&ws->ih.r_insp_scr_crop_bottom, pt)) {
                        if (PtInRect(&ws->ih.r_insp_scr_crop_center, pt)) {
                            nd->scr_crop_x = (1.0f - nd->scr_crop_w) * 0.5f;
                            nd->scr_crop_y = (1.0f - nd->scr_crop_h) * 0.5f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_left, pt)) {
                            nd->scr_crop_x = 0.0f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_right, pt)) {
                            nd->scr_crop_x = 1.0f - nd->scr_crop_w;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_top, pt)) {
                            nd->scr_crop_y = 0.0f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_bottom, pt)) {
                            nd->scr_crop_y = 1.0f - nd->scr_crop_h;
                        }
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_reset, pt)) {
                        nd->scr_crop_x = 0.0f; nd->scr_crop_y = 0.0f;
                        nd->scr_crop_w = 1.0f; nd->scr_crop_h = 1.0f;
                        apply_screen_crop_aspect(nd);
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_mm, pt)) {
                        int dmode = -1;
                        if (PtInRect(&ws->ih.r_insp_scr_crop_tl, pt))      dmode = 1;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_tr, pt)) dmode = 2;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_bl, pt)) dmode = 3;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_br, pt)) dmode = 4;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_box, pt)) dmode = 0;
                        if (dmode >= 0) {
                            ws->scr_crop_drag_mode = dmode;
                            ws->scr_crop_dx        = nd->scr_crop_x;
                            ws->scr_crop_dy        = nd->scr_crop_y;
                            ws->scr_crop_dw        = nd->scr_crop_w;
                            ws->scr_crop_dh        = nd->scr_crop_h;
                            ws->scr_crop_mx        = x;
                            ws->scr_crop_my        = y;
                            ws->scr_crop_frame     = ws->ih.r_insp_scr_crop_frame;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    if (rata_node_fx_def(nd)) fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                    return 0;
                }

                if (nd->kind == RATA_NODE_VIDEO_PROC) {
                    if (PtInRect(&ws->ih.r_insp_vc_lut_clr, pt)) {
                        nd->vc_lut_path[0] = 0;
                        rata_export_update_live(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vc_lut, pt)) {
                        wchar_t fbuf[260];
                        wcscpy(fbuf, nd->vc_lut_path);
                        OPENFILENAMEW ofn;
                        memset(&ofn, 0, sizeof(ofn));
                        ofn.lStructSize = sizeof(ofn);
                        ofn.hwndOwner   = hwnd;
                        ofn.lpstrFilter = L"LUT files (*.cube)\0*.cube\0All Files (*.*)\0*.*\0";
                        ofn.lpstrFile   = fbuf;
                        ofn.nMaxFile    = 260;
                        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                        if (GetOpenFileNameW(&ofn)) {
                            rata_lut_refresh(fbuf);      /* it may have been edited since it was loaded */
                            if (rata_lut_load(fbuf)) {
                                wcscpy(nd->vc_lut_path, fbuf);
                                rata_export_update_live(ws->app);
                                rata_config_save(ws->app);
                            } else {
                                set_toast(ws, L"Not a readable .cube file", 2200);
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_type, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VPROC_TYPE, sni, ws->ih.r_insp_vp_type, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (rata_node_fx_def(nd)) {
                        fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hsl_btn, pt)) {
                        nd->vp_hsl_on = !nd->vp_hsl_on;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hsl_reset, pt)) {
                        nd->vp_hue = 0.0f; nd->vp_sat = 0.0f; nd->vp_light = 0.0f;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hue_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_HUE, "Hue Shift (-180..+180 deg)", nd->vp_hue, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_sat_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_SAT, "Saturation (-100..+100 %)", nd->vp_sat, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_light_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_LIGHT, "Lightness (-100..+100 %)", nd->vp_light, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    {
                        RECT*  scr_sls[3] = { &ws->ih.r_insp_vp_hue_slider, &ws->ih.r_insp_vp_sat_slider, &ws->ih.r_insp_vp_light_slider };
                        for (int si = 0; si < 3; ++si) {
                            if (PtInRect(scr_sls[si], pt)) {
                                int tw = scr_sls[si]->right - scr_sls[si]->left;
                                float t = (tw > 1) ? ((float)(x - scr_sls[si]->left) / (float)tw) : 0.0f;
                                if (t < 0.0f) t = 0.0f;
                                if (t > 1.0f) t = 1.0f;
                                nd->vp_hsl_on = true;
                                switch (si) {
                                    case 0: nd->vp_hue   = -180.0f + t * 360.0f; break;
                                    case 1: nd->vp_sat   = -100.0f + t * 200.0f; break;
                                    case 2: nd->vp_light = -100.0f + t * 200.0f; break;
                                }
                                ws->insp_drag_slider = 24 + si;
                                SetCapture(hwnd);
                                refresh_video_node(ws->app, sni);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_btn, pt)) {
                        nd->vp_curve.enabled = !nd->vp_curve.enabled;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_reset, pt)) {
                        bool was_en = nd->vp_curve.enabled;
                        rata_light_curve_init_default(&nd->vp_curve);
                        nd->vp_curve.enabled = was_en;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_plot, pt)) {
                        RECT pr = ws->ih.r_insp_vp_cv_plot;
                        RataEqCurve* ec = &nd->vp_curve;
                        ec->enabled = true;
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
                            if (yn < 0.0f)  yn = 0.0f;
                            if (yn > 1.0f)  yn = 1.0f;
                            float yv = ec->y_min + yn * (ec->y_max - ec->y_min);
                            int ins = 1;
                            while (ins < ec->num_pts && ec->pts[ins].x_norm < xn) ins++;
                            for (int m = ec->num_pts; m > ins; --m) ec->pts[m] = ec->pts[m - 1];
                            ec->pts[ins] = (RataEqPoint){ xn, yv };
                            ec->num_pts++;
                            hit_k = ins;
                            refresh_video_node(ws->app, sni);
                        }
                        if (hit_k >= 0) {
                            ws->eq_drag_kind = 2;
                            ws->eq_drag_pt   = hit_k;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    return 0;
                }

                /* Sample rate: per node on WASAPI nodes, engine rate on a Bus */
                if (PtInRect(&ws->ih.r_insp_sr, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, nd->kind == RATA_NODE_BUS ? RATA_GRP_SR : RATA_GRP_NODE_SR,
                                                 sni, ws->ih.r_insp_sr, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; i < 2; ++i) {
                    if (!PtInRect(&ws->ih.r_insp_level[i], pt)) continue;
                    rata_audio_node_level(ws->audio, sni, i == 1, NULL, &s_clip_seen[sni][i]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; nd->kind == RATA_NODE_VOICE && i < ws->ih.bus_ui_cnt; ++i) {
                    if (!PtInRect(&ws->ih.bus_ui[i].r, pt)) continue;
                    rata_audio_voice_off(ws->audio, ws->ih.bus_ui[i].val, !rata_audio_voice_is_off(ws->audio, ws->ih.bus_ui[i].val));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; nd->kind == RATA_NODE_BUS && i < ws->ih.bus_ui_cnt; ++i) {
                    if (!PtInRect(&ws->ih.bus_ui[i].r, pt)) continue;
                    bus_set(hwnd, ws, nd, ws->ih.bus_ui[i].what, ws->ih.bus_ui[i].val);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->kind == RATA_NODE_AUDIO_PROC && PtInRect(&ws->ih.r_insp_proc_type, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_APROC_TYPE, sni, ws->ih.r_insp_proc_type, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (rata_node_fx_def(nd)) {
                    if (!notes_lbutton(hwnd, ws, sni, nd, pt)) fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                    return 0;
                }
                if (rata_node_is_encoder(nd->kind) && handle_encoder_click(hwnd, ws, sni, pt)) return 0;
                if (nd->kind == RATA_NODE_AUDIO_ENC) {
                    struct { RECT* r; int grp; } dd[6] = {
                        { &ws->ih.r_insp_aenc_codec, RATA_GRP_AENC_CODEC }, { &ws->ih.r_insp_aenc_sr, RATA_GRP_AENC_SR },
                        { &ws->ih.r_insp_aenc_br, RATA_GRP_AENC_BITRATE },  { &ws->ih.r_insp_aenc_bits, RATA_GRP_AENC_BITS },
                        { &ws->ih.r_insp_aenc_dither, RATA_GRP_AENC_DITHER }, { &ws->ih.r_insp_aenc_flac, RATA_GRP_AENC_FLAC }
                    };
                    for (int k = 0; k < 6; ++k) {
                        if (!PtInRect(dd[k].r, pt)) continue;
                        if (node_is_recording(ws->app, sni)) set_toast(ws, L"Stop recording before changing the format", 1800);
                        else rata_menu_open_node_dropdown(&ws->menu, dd[k].grp, sni, *dd[k].r, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    return 0;
                }
                if (nd->kind == RATA_NODE_EXPORT) {
                    handle_export_click(hwnd, ws, sni, pt);
                    return 0;
                }
                if (nd->kind == RATA_NODE_STREAM) {
                    handle_stream_click(hwnd, ws, sni, pt);
                    return 0;
                }
                if (nd->kind == RATA_NODE_LAYOUT || rata_node_is_venc(nd->kind)) {
                    bool locked = node_is_recording(ws->app, sni);
                    if (PtInRect(&ws->ih.r_insp_venc_codec, pt)) {
                        if (locked) set_toast(ws, L"Stop recording before changing the codec", 1800);
                        else rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VENC_CODEC, sni, ws->ih.r_insp_venc_codec, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (rata_node_is_venc(nd->kind) && PtInRect(&ws->ih.r_insp_venc_sub, pt)) {
                        if (locked) set_toast(ws, L"Stop recording before changing the codec", 1800);
                        else if (nd->kind == RATA_NODE_VIDEO_ENC && nd->venc_codec == RATA_VCODEC_GIF) {
                            nd->venc_gif_once = !nd->venc_gif_once;
                            rata_config_save(ws->app);
                        }
                        else rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VENC_JPEG_SUB, sni, ws->ih.r_insp_venc_sub, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }

                    if (PtInRect(&ws->ih.r_insp_scr_res, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_RES, sni, ws->ih.r_insp_scr_res, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_w, pt) || PtInRect(&ws->ih.r_insp_scr_h, pt)) {
                        bool is_w = PtInRect(&ws->ih.r_insp_scr_w, pt);
                        if (locked) {
                            set_toast(ws, L"Stop recording before changing the size", 1800);
                        } else {
                            uint32_t rw = 1920u, rh = 1080u;
                            rata_venc_size(ws->app, sni, &rw, &rh);
                            if (is_w) open_dsp_modal(ws, sni, DSP_PARAM_SCR_W, "Width (px)", (float)rw, 0);
                            else      open_dsp_modal(ws, sni, DSP_PARAM_SCR_H, "Height (px)", (float)rh, 0);
                        }
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_aspect, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_ASPECT, sni, ws->ih.r_insp_scr_aspect, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fit, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FIT, sni, ws->ih.r_insp_scr_fit, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_filter, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FILTER, sni, ws->ih.r_insp_scr_filter, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lay_trans, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAY_TRANS, sni, ws->ih.r_insp_lay_trans, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lay_trans_var, pt)) {
                        nd->lay_trans_variant = !nd->lay_trans_variant;
                        rata_export_update_live(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fps, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FPS, sni, ws->ih.r_insp_scr_fps, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fps_lock, pt)) {
                        nd->scr_fps_lock = !nd->scr_fps_lock;
                        rata_export_update_live(ws->app); /* applies live while recording */
                        rata_config_save(ws->app);
                        set_toast(ws, nd->scr_fps_lock ? L"FPS Lock on: always records at the set FPS"
                                                       : L"FPS Lock off: follows the fastest view, up to the set FPS", 2200);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_bitrate, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_BITRATE, sni, ws->ih.r_insp_scr_bitrate, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (nd->kind == RATA_NODE_LAYOUT && ws->ih.r_insp_lay_fade.right > ws->ih.r_insp_lay_fade.left) {
                        RECT ft = ws->ih.r_insp_lay_fade;
                        InflateRect(&ft, 4, 6);
                        if (PtInRect(&ft, pt)) {
                            ws->insp_drag_slider = 30;
                            SetCapture(hwnd);
                            lay_fade_drag(ws, sni, pt);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    for (int li = 0; li < ws->lay_ui_cnt; ++li) {
                        RataLayUiSlot* sl = &ws->lay_ui[li];
                        int wi = sl->wire_idx;
                        if (wi < 0 || wi >= RATA_MAX_WIRES || !ws->app->wires[wi].used) continue;
                        RataWire* wr = &ws->app->wires[wi];
                        {
                            RECT ot = sl->sld_opacity;
                            InflateRect(&ot, 4, 6);
                            if (ot.right > ot.left && PtInRect(&ot, pt)) {
                                ws->lay_op_wire = wi;
                                ws->insp_drag_slider = 29;
                                SetCapture(hwnd);
                                lay_opacity_drag(ws, sni, pt);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                        if (PtInRect(&sl->btn_solo, pt)) {
                            layout_solo_toggle(hwnd, ws, wi);
                            return 0;
                        }
                        if (wr->vid_hotkey && PtInRect(&sl->btn_key_clr, pt)) {
                            wr->vid_hotkey = 0;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_key, pt)) {
                            ws->hk_cap_wire = (hk_was_cap == wi) ? -1 : wi;
                            hotkeys_sync(hwnd, ws);
                            SetFocus(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_black, pt)) {
                            wr->vid_black = !wr->vid_black;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_hide, pt)) {
                            wr->vid_hidden = !wr->vid_hidden;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_up, pt) && li > 0) {
                            for (int k = 0; k < ws->lay_ui_cnt; ++k) {
                                int kw = ws->lay_ui[k].wire_idx;
                                if (kw >= 0 && kw < RATA_MAX_WIRES && ws->app->wires[kw].used) {
                                    ws->app->wires[kw].vid_z = k;
                                }
                            }
                            int pw = ws->lay_ui[li - 1].wire_idx;
                            int tmp = wr->vid_z;
                            wr->vid_z = ws->app->wires[pw].vid_z;
                            ws->app->wires[pw].vid_z = tmp;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_dn, pt) && li + 1 < ws->lay_ui_cnt) {
                            for (int k = 0; k < ws->lay_ui_cnt; ++k) {
                                int kw = ws->lay_ui[k].wire_idx;
                                if (kw >= 0 && kw < RATA_MAX_WIRES && ws->app->wires[kw].used) {
                                    ws->app->wires[kw].vid_z = k;
                                }
                            }
                            int nw = ws->lay_ui[li + 1].wire_idx;
                            int tmp = wr->vid_z;
                            wr->vid_z = ws->app->wires[nw].vid_z;
                            ws->app->wires[nw].vid_z = tmp;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_aspect, pt)) {
                            rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAYER_ASPECT, wi, sl->btn_aspect, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_fit, pt)) {
                            rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAYER_FIT, wi, sl->btn_fit, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_blend, pt) || PtInRect(&sl->btn_filter, pt)) {
                            bool bm = PtInRect(&sl->btn_blend, pt);
                            rata_menu_open_node_dropdown(&ws->menu, bm ? RATA_GRP_LAYER_BLEND : RATA_GRP_LAYER_FILTER, wi,
                                                         bm ? sl->btn_blend : sl->btn_filter, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_lock_pos, pt)) {
                            wr->vid_lock_pos = !wr->vid_lock_pos;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_lock_ar, pt)) {
                            wr->vid_lock_ar = !wr->vid_lock_ar;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_center, pt) || PtInRect(&sl->btn_left, pt) ||
                            PtInRect(&sl->btn_right, pt)  || PtInRect(&sl->btn_top, pt)  ||
                            PtInRect(&sl->btn_bottom, pt)) {
                            if (wr->vid_lock_pos) {
                                set_toast(ws, L"Position is locked", 1500);
                            } else {
                                if (PtInRect(&sl->btn_center, pt)) {
                                    wr->vid_x = (1.0f - wr->vid_w) * 0.5f;
                                    wr->vid_y = (1.0f - wr->vid_h) * 0.5f;
                                } else if (PtInRect(&sl->btn_left, pt)) {
                                    wr->vid_x = 0.0f;
                                } else if (PtInRect(&sl->btn_right, pt)) {
                                    wr->vid_x = 1.0f - wr->vid_w;
                                } else if (PtInRect(&sl->btn_top, pt)) {
                                    wr->vid_y = 0.0f;
                                } else if (PtInRect(&sl->btn_bottom, pt)) {
                                    wr->vid_y = 1.0f - wr->vid_h;
                                }
                                rata_export_update_live(ws->app);
                                rata_config_save(ws->app);
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_reset, pt)) {
                            wr->vid_x = 0.0f;
                            wr->vid_y = 0.0f;
                            wr->vid_w = 1.0f;
                            wr->vid_h = 1.0f;
                            wr->vid_black  = false;
                            wr->vid_hidden = false;
                            apply_wire_container_aspect(ws->app, wi);
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->minimap, pt)) {
                            int dmode = -1;
                            if (PtInRect(&sl->corner_tl, pt))      dmode = 1;
                            else if (PtInRect(&sl->corner_tr, pt)) dmode = 2;
                            else if (PtInRect(&sl->corner_bl, pt)) dmode = 3;
                            else if (PtInRect(&sl->corner_br, pt)) dmode = 4;
                            else if (PtInRect(&sl->box_rc, pt))    dmode = 0;
                            if (dmode >= 0) {
                                if (wr->vid_lock_pos) {
                                    set_toast(ws, L"Position is locked", 1500);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                                ws->lay_drag_wire  = wi;
                                ws->lay_drag_mode  = dmode;
                                ws->lay_drag_vx    = wr->vid_x;
                                ws->lay_drag_vy    = wr->vid_y;
                                ws->lay_drag_vw    = wr->vid_w;
                                ws->lay_drag_vh    = wr->vid_h;
                                ws->lay_drag_mx    = x;
                                ws->lay_drag_my    = y;
                                ws->lay_drag_frame = sl->frame_rc;
                                SetCapture(hwnd);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                } else if (nd->kind != RATA_NODE_BUS) {
                    if (PtInRect(&ws->ih.r_insp_nd_mode, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_MODE, sni, ws->ih.r_insp_nd_mode, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_nd_buf, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_BUF, sni, ws->ih.r_insp_nd_buf, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_enh, pt)) {
                        nd->enh_off = !nd->enh_off;
                        rata_enhance_sync(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    for (int i = 0; i < 17; ++i) {
                        if (!PtInRect(&ws->ih.r_insp_ch_pair[i], pt)) continue;
                        nd->ch_pair = (uint8_t)i;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* Dry/Wet sliders and percentage boxes (EQ, Compressor, Limiter, Vibrato) */
                for (int m = 0; m < RATA_INSP_MIX_N; ++m) {
                    RECT msl, mval;
                    insp_mix_rects(ws, m, &msl, &mval);
                    float* mp = insp_mix_ptr(nd, m);
                    if (!mp) continue;
                    if (PtInRect(&mval, pt)) {
                        open_dsp_modal(ws, sni, (RataDspParamId)(DSP_PARAM_EQ_MIX + m), insp_mix_title(m), (*mp) * 100.0f, 0);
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
                if (PtInRect(&ws->ih.r_insp_tuner_ref, pt)) {
                    vdrag_begin(ws, (float)pt.x, (float)pt.y);
                    ws->fx_scrubbing     = false;
                    ws->insp_drag_slider = 34;
                    SetCapture(hwnd);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_tuner_btn, pt)) {
                    nd->tuner_on = !nd->tuner_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3) Vibrato */
                if (PtInRect(&ws->ih.r_insp_vib_btn, pt)) {
                    nd->vib_on = !nd->vib_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_trig_btn, pt)) {
                    nd->vib_trig_on = !nd->vib_trig_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_unit, pt)) {
                    nd->vib_rate_unit = (nd->vib_rate_unit == RATA_VIB_BPM) ? RATA_VIB_MS : RATA_VIB_BPM;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MIN, "Vibrato Min (st)", nd->vib_min_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MAX, "Vibrato Max (st)", nd->vib_max_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_rate_val, pt)) {
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Rate (BPM, 1/4)", nd->vib_rate_bpm, 0);
                    } else {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Period (ms)", nd->vib_rate_ms, 0);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_rate_slider, pt)) {
                    int tw = ws->ih.r_insp_vib_rate_slider.right - ws->ih.r_insp_vib_rate_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_rate_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        nd->vib_rate_bpm = roundf(20.0f * powf(300.0f / 20.0f, t));
                    } else {
                        nd->vib_rate_ms = roundf(20.0f * powf(5000.0f / 20.0f, t));
                    }
                    ws->insp_drag_slider = 18;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_delay_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_DELAY, "Vibrato Output Delay (ms)", nd->vib_delay_ms, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_delay_slider, pt)) {
                    const RECT r = ws->ih.r_insp_vib_delay_slider;
                    const float t = clampf_ui((float)(x - r.left) / (float)(r.right > r.left ? r.right - r.left : 1), 0.0f, 1.0f);
                    nd->vib_delay_ms = roundf(0.5f * powf(40.0f, t) * 100.0f) / 100.0f;
                    ws->insp_drag_slider = 21;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->vib_trig_on) {
                    if (PtInRect(&ws->ih.r_insp_vib_trig_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_TRIG, "Vibrato Trigger (dB)", nd->vib_trig_db, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_trig_slider, pt)) {
                        int tw = ws->ih.r_insp_vib_trig_slider.right - ws->ih.r_insp_vib_trig_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_trig_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->vib_trig_db = -60.0f + t * 60.0f;
                        ws->insp_drag_slider = 19;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_WAIT, "Vibrato Reset Wait (s)", nd->vib_wait_s, 2);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_slider, pt)) {
                        int tw = ws->ih.r_insp_vib_wait_slider.right - ws->ih.r_insp_vib_wait_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_wait_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->vib_wait_s = 0.05f + t * 4.95f;
                        ws->insp_drag_slider = 20;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* EQ */
                {
                    RataEqUiBoxes* bx = &ws->ih.eq_box;
                    RataEqCurve* ec = &nd->eq;
                    RataDspParamId pbase = DSP_PARAM_EQ_YMAX;
                    const char* lbl = "EQ";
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
                            ws->eq_drag_kind = 0;
                            ws->eq_drag_pt   = hit_k;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                }

                /* 5) Compressor */
                if (PtInRect(&ws->ih.r_insp_comp_btn, pt)) {
                    nd->comp_on = !nd->comp_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_thresh_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_THRESH, "Comp Threshold (dB)", nd->comp_thresh_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_ratio_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_RATIO, "Comp Ratio (:1)", nd->comp_ratio, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_att_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_ATT, "Comp Attack (ms)", nd->comp_attack_ms, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_REL, "Comp Release (ms)", nd->comp_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_makeup_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_MAKEUP, "Comp Makeup (dB)", nd->comp_makeup_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt) ||
                    PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt) ||
                    PtInRect(&ws->ih.r_insp_comp_makeup_slider, pt)) {
                    RECT tr; int sid;
                    if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt))      { tr = ws->ih.r_insp_comp_thresh_slider; sid = 5; }
                    else if (PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt))  { tr = ws->ih.r_insp_comp_ratio_slider;  sid = 6; }
                    else                                                   { tr = ws->ih.r_insp_comp_makeup_slider; sid = 7; }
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
                if (PtInRect(&ws->ih.r_insp_lim_btn, pt)) {
                    nd->lim_on = !nd->lim_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_ceil_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_CEIL, "Limiter Ceiling (dB)", nd->lim_ceiling_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_REL, "Limiter Release (ms)", nd->lim_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_ceil_slider, pt)) {
                    int tw = ws->ih.r_insp_lim_ceil_slider.right - ws->ih.r_insp_lim_ceil_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_lim_ceil_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->lim_ceiling_db = -24.0f + t * 24.0f;
                    ws->insp_drag_slider = 8;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 8) Volume & Normalize */
                if (PtInRect(&ws->ih.r_insp_gain_btn, pt)) {
                    nd->gain_on = !nd->gain_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_VAL, "Volume (dB)", nd->gain_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MIN, "Volume Min Bound (dB)", nd->gain_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MAX, "Volume Max Bound (dB)", nd->gain_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_slider, pt)) {
                    int tw = ws->ih.r_insp_gain_slider.right - ws->ih.r_insp_gain_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_gain_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->gain_on  = true;
                    nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                    if (!(wp & MK_SHIFT) && fabsf(nd->gain_db) < 0.02f * (nd->gain_max_db - nd->gain_min_db)) nd->gain_db = 0.0f;
                    ws->insp_drag_slider = 1;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_btn, pt)) {
                    nd->norm_on = !nd->norm_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_VAL, "Normalize Target (dB)", nd->norm_target_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MIN, "Normalize Min Bound (dB)", nd->norm_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MAX, "Normalize Max Bound (dB)", nd->norm_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_slider, pt)) {
                    int tw = ws->ih.r_insp_norm_slider.right - ws->ih.r_insp_norm_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_norm_slider.left) / (float)tw) : 0.0f;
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

            if (ws->app->map_scope) {
                /* The open variant's panel: around it closes it, its bar switches and sets keys */
                int sv = (int)ws->app->map_scope - 1;
                RataVarPanelHit vh = rata_varpanel_hit(&ws->vpanel, pt);
                switch (vh.part) {
                case RATA_VP_OUTSIDE:
                case RATA_VP_CLOSE: variant_panel_close(hwnd, ws); return 0;
                case RATA_VP_CHIP:  variant_switch_ui(hwnd, ws, sv, vh.pos); return 0;
                case RATA_VP_KEY:   variant_key_capture(hwnd, ws, sv, vh.pos); return 0;
                case RATA_VP_ADD:   variant_add_pos_ui(hwnd, ws, sv); return 0;
                case RATA_VP_MAP:   break;
                default:            return 0;
                }
            }

            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                /* 0) Note tabs and unfolded note cards lie on top of the map */
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 0);
                if (nh && nh->type == RATA_NH_LINK && nh->node < 0 && rata_canvas_hit_node(ws->app, vp, x, y) >= 0) {
                    nh = NULL;   /* a link of a map note under a node: the node is on top */
                }
                if (nh && nh->type != RATA_NH_MAP && nh->type != RATA_NH_MAP_RESIZE) {
                    notes_click(hwnd, ws, nh);
                    return 0;
                }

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

                /* 1c) A position tab on a Variant node switches to it */
                int tab_node = -1, tab_pos = 0;
                if (!ctrl && !shift && rata_canvas_hit_var_tab(ws->app, vp, x, y, &tab_node, &tab_pos)) {
                    variant_switch_ui(hwnd, ws, (int)ws->app->nodes[tab_node].var_ref - 1, tab_pos);
                    return 0;
                }

                /* 2) Ctrl + Left-drag -> marquee box selection of nodes & wires (Ctrl+Click toggles single item) */
                if (ctrl) {
                    if (!shift) {
                        /* Only preserve existing selection if clicking directly on an item to toggle it */
                        int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                        int hit_w = (hit_n < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;
                        int hit_p = (hit_n < 0 && hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;
                        if (hit_n < 0 && hit_w < 0 && hit_p < 0 && !nh) {
                            memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                            memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                            memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                            memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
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
                    if (!shift && analyzer_lbutton(hwnd, ws, vp, hit_n, x, y)) return 0;
                    if (shift) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else if (!ws->sel_nodes[hit_n]) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_nodes[hit_n] = true;
                    }
                    if (ws->sel_nodes[hit_n]) {
                        ws->dragging_nodes = true;
                        rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &ws->drag_origin_wx, &ws->drag_origin_wy);
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            ws->drag_start_x[i] = ws->app->nodes[i].x;
                            ws->drag_start_y[i] = ws->app->nodes[i].y;
                        }
                        for (int n = 0; n < rata_top.notes; ++n) {
                            ws->note_start_x[n] = ws->app->notes[n].x;
                            ws->note_start_y[n] = ws->app->notes[n].y;
                        }
                        SetCapture(hwnd);
                        SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3b) Map note -> select & drag (with the selection), or resize from its corner */
                if (nh) {
                    int ni = nh->note;
                    rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &ws->drag_origin_wx, &ws->drag_origin_wy);
                    if (nh->type == RATA_NH_MAP_RESIZE) {
                        ws->note_drag     = ni;
                        ws->note_resizing = true;
                        ws->note_drag_w0  = ws->app->notes[ni].w;
                        ws->note_drag_h0  = ws->app->notes[ni].h;
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (shift) {
                        ws->sel_notes[ni] = !ws->sel_notes[ni];
                    } else if (!ws->sel_notes[ni]) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_notes[ni] = true;
                    }
                    if (ws->sel_notes[ni]) {
                        ws->dragging_nodes = true;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            ws->drag_start_x[i] = ws->app->nodes[i].x;
                            ws->drag_start_y[i] = ws->app->nodes[i].y;
                        }
                        for (int n = 0; n < rata_top.notes; ++n) {
                            ws->note_start_x[n] = ws->app->notes[n].x;
                            ws->note_start_y[n] = ws->app->notes[n].y;
                        }
                        SetCapture(hwnd);
                        SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4) Port wire hit -> select it, like a wire (Shift adds / removes it) */
                int hit_pw = rata_canvas_hit_pwire(ws->app, vp, x, y);
                if (hit_pw >= 0) {
                    if (shift) {
                        ws->sel_pwires[hit_pw] = !ws->sel_pwires[hit_pw];
                    } else {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_pwires[hit_pw] = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4b) Wire hit -> select wire */
                int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                if (hit_w >= 0) {
                    if (shift) {
                        ws->sel_wires[hit_w] = !ws->sel_wires[hit_w];
                    } else {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_wires[hit_w] = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 5) Empty canvas simple drag -> clear selection, fold open note lists & pan map */
                if (!shift) {
                    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                }
                ws->notes_ui.open_node       = -1;
                ws->notes_ui.open_param_node = -1;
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
        case WM_CAPTURECHANGED:
            if (ws && (HWND)lp != hwnd && !ws->releasing_mouse) end_drags(hwnd, ws, false);
            return 0;
        case WM_LBUTTONUP: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (text_fields_release(hwnd, ws)) return 0;

            if (ws->scr_crop_drag_mode >= 0) {
                ws->scr_crop_drag_mode = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0) sync_screen_node_preview_and_layouts(ws->app, sni);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->lay_drag_wire >= 0) {
                ws->lay_drag_wire = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0) rata_export_update_live(ws->app);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->insp_drag_slider == 34 && !ws->fx_scrubbing) {
                int sni = get_active_insp_node(ws);
                ws->insp_drag_slider = 0;
                release_mouse(ws);
                if (sni >= 0) open_dsp_modal(ws, sni, DSP_PARAM_TUNER_REF, "Reference A4 (Hz)", ws->app->nodes[sni].tuner_ref, 2);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->insp_drag_slider >= FX_DRAG_VALUE && !ws->fx_scrubbing) {   /* pressed and let go: typed */
                int i = ws->insp_drag_slider - FX_DRAG_VALUE, sni = get_active_insp_node(ws);
                ws->insp_drag_slider = 0;
                release_mouse(ws);
                if (sni >= 0 && rata_node_fx_def(&ws->app->nodes[sni])) fx_open_value(hwnd, ws, sni, &ws->app->nodes[sni], i, 0);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0) {
                ws->insp_drag_slider = 0;
                ws->eq_drag_pt       = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN) {
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                } else {
                    rata_audio_sync(ws->audio);
                }
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panel_drag_pending) {
                bool drop = ws->panel_dragging;
                ws->panel_drag_pending = false;
                ws->panel_dragging     = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                RECT vp = get_canvas_vp(ws);
                POINT pt = { x, y };
                if (drop && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
                    RataLibItem item = ws->panel_drag_item;
                    lib_add_item(hwnd, ws, &item, x, y);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->wiring) {
                RECT vp = get_canvas_vp(ws);
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi) &&
                    pn != ws->wire_src_node && pin_in != ws->wire_src_is_in) {
                    int snode = (!ws->wire_src_is_in && pin_in) ? ws->wire_src_node : pn;
                    int spin  = (!ws->wire_src_is_in && pin_in) ? ws->wire_src_pin  : pi;
                    int dnode = (!ws->wire_src_is_in && pin_in) ? pn                : ws->wire_src_node;
                    int dpin  = (!ws->wire_src_is_in && pin_in) ? pi                : ws->wire_src_pin;
                    if ((GetKeyState(VK_SHIFT) & 0x8000) && wire_rest(ws, snode, spin, dnode, dpin, (GetKeyState(VK_CONTROL) & 0x8000) != 0)) {
                        /* done */
                    } else if (rata_variant_is_special(ws->app->nodes[snode].kind) || rata_variant_is_special(ws->app->nodes[dnode].kind)) {
                        /* A variant's pins: the wire becomes a port wire of that variant */
                        const char* err = NULL;
                        if (rata_variant_connect_pins(ws->app, snode, spin, dnode, dpin, &err)) variant_resync(hwnd, ws, NULL);
                        else if (err) toast_utf8(ws, err, 2400);
                    } else if (rata_canvas_add_wire(ws->app, snode, spin, dnode, dpin)) {
                        if (ws->app->nodes[dnode].kind == RATA_NODE_EXPORT) rata_export_sync_sections(ws->app, dnode);
                        /* A live Stream re-reads its encoders on the next frame (see rata_stream.c) */
                        rata_export_update_live(ws->app);
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                    } else {
                        RataMedia sm = rata_graph_pin_media(ws->app, snode, false, spin);
                        RataMedia dm = rata_graph_pin_media(ws->app, dnode, true, dpin);
                        const RataNode* dn = &ws->app->nodes[dnode];
                        if (sm != dm)                            set_toast(ws, L"Audio and video pins cannot be connected", 2200);
                        else if (rata_node_is_export(dn->kind))  set_toast(ws, L"Exports accept only encoders: video on the left pin, audio L/R on the right pins", 2600);
                        else if (rata_node_is_encoder(ws->app->nodes[snode].kind)) set_toast(ws, L"Encoders connect only to a File or Stream export", 2200);
                        else                                     set_toast(ws, L"This connection is not allowed", 1800);
                    }
                }
                ws->wiring       = false;
                ws->hov_pin_node = -1;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                {
                    /* Let go over the empty map: what can be added at its end */
                    POINT pt = { x, y };
                    float px = 0.0f, py = 0.0f;
                    rata_canvas_get_pin_pos(ws->app, vp, ws->wire_src_node, ws->wire_src_is_in, ws->wire_src_pin, &px, &py);
                    const RataNode* sn = &ws->app->nodes[ws->wire_src_node];
                    RataMedia md = rata_graph_pin_media(ws->app, ws->wire_src_node, ws->wire_src_is_in, ws->wire_src_pin);
                    if (pn < 0 && md != RATA_MEDIA_NONE && PtInRect(&vp, pt) && !(ws->left_open && PtInRect(&ws->r_bus_panel, pt)) &&
                        !(get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) &&
                        rata_canvas_hit_node(ws->app, vp, x, y) < 0 && hypotf((float)x - px, (float)y - py) > 40.0f) {
                        int off = (int)(40.0f * ws->app->cfg.zoom);
                        ws->ctx_menu_x   = x;
                        ws->ctx_menu_y   = ws->wire_src_is_in ? y - off : y + off;   /* its pins near the wire's end */
                        ws->replace_node = -1;
                        int grp = (md == RATA_MEDIA_AUDIO) ? RATA_GRP_ADD_AUDIO : RATA_GRP_ADD_VIDEO;
                        bool to_export = !ws->wire_src_is_in && rata_node_is_encoder(sn->kind), enc = ws->wire_src_is_in && rata_node_is_export(sn->kind);
                        if (enc) {   /* an export takes encoders only */
                            RataMenuResult add = { md == RATA_MEDIA_AUDIO ? RATA_ACT_ADD_AUDIO_ENC : RATA_ACT_ADD_VIDEO_ENC, 0 };
                            ws->loose = true;
                            apply_menu_action(hwnd, ws, add, -1);
                            ws->loose = false;
                        } else {
                            ws->loose = true;
                            rata_menu_open_ctx(&ws->menu, to_export ? RATA_GRP_ADD_EXPORT : grp, -1, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                            ws->menu.wire_from = ws->wire_src_is_in ? 2 : 1;
                            rata_menu_relayout(&ws->menu, ws->app);
                            ws->menu_open_ms = GetTickCount();
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->note_drag >= 0) {
                ws->note_drag     = -1;
                ws->note_resizing = false;
                release_mouse(ws);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->dragging_nodes) {
                ws->dragging_nodes = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panning) {
                ws->panning = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->marquee) {
                RECT mr = norm_rect(ws->marq_x0, ws->marq_y0, x, y);
                RECT vp = get_canvas_vp(ws);
                if (mr.right - mr.left > 3 || mr.bottom - mr.top > 3) {
                    for (int i = 0; i < rata_top.nodes; ++i) {
                        if (rata_canvas_node_hits_rect(ws->app, vp, i, mr)) ws->sel_nodes[i] = true;
                    }
                    for (int w = 0; w < rata_top.wires; ++w) {
                        if (rata_canvas_wire_hits_rect(ws->app, vp, w, mr)) ws->sel_wires[w] = true;
                    }
                    for (int i = 0; i < rata_top.pwires; ++i) {
                        if (rata_canvas_pwire_hits_rect(ws->app, vp, i, mr)) ws->sel_pwires[i] = true;
                    }
                    for (int n = 0; n < rata_top.notes; ++n) {
                        if (rata_note_map_hits_rect(ws->app, vp, &ws->app->notes[n], mr)) ws->sel_notes[n] = true;
                    }
                } else {
                    /* Ctrl+Click without drag toggles single node, map note or wire */
                    int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                    const RataNoteHit* nh = (hit_n < 0) ? rata_notes_hit(&ws->notes_ui, (POINT){ x, y }, 0) : NULL;
                    if (hit_n >= 0) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else if (nh && (nh->type == RATA_NH_MAP || nh->type == RATA_NH_MAP_RESIZE)) {
                        ws->sel_notes[nh->note] = !ws->sel_notes[nh->note];
                    } else {
                        int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                        int hit_p = (hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;
                        if (hit_w >= 0)      ws->sel_wires[hit_w]  = !ws->sel_wires[hit_w];
                        else if (hit_p >= 0) ws->sel_pwires[hit_p] = !ws->sel_pwires[hit_p];
                    }
                }
                ws->marquee = false;
                release_mouse(ws);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_MBUTTONUP: {
            if (!ws) break;
            if (ws->panning) {
                ws->panning = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (ws) modal_leave_inline(hwnd, ws);
            if (!ws || ws->modal_mode != MODAL_NONE || ws->panning || ws->dragging_nodes || ws->wiring || ws->marquee) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->menu_open_ms = GetTickCount();
            ws->ctx_menu_x = x;
            ws->ctx_menu_y = y;

            /* 1) Notes beside the inspector, the library (bus / layout / preset menus), the inspector
                  (setting label: Add Note; minimap reset / EQ delete point) */
            {
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 1);
                if (nh) {
                    if (nh->type == RATA_NH_CARD || nh->type == RATA_NH_CARD_DEL) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, nh->note, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (lib_rbutton(hwnd, ws, pt)) return 0;
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                const RataNoteAnchor* na = PtInRect(&ws->r_insp_content, pt) ? rata_notes_anchor_at(&ws->notes_ui, pt) : NULL;
                if (na) {
                    ws->param_note_node = sni;
                    snprintf(ws->param_note_key, sizeof(ws->param_note_key), "%s", na->key);
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_PARAM_CTX, sni, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    if (nd->kind == RATA_NODE_SCREEN) {
                        if (PtInRect(&ws->ih.r_insp_scr_crop_mm, pt)) {
                            nd->scr_crop_x = 0.0f; nd->scr_crop_y = 0.0f;
                            nd->scr_crop_w = 1.0f; nd->scr_crop_h = 1.0f;
                            apply_screen_crop_aspect(nd);
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        return 0;
                    }
                    if (rata_node_fx_def(nd)) {
                        fx_insp_rbutton(hwnd, ws, nd, pt);
                        return 0;
                    }
                    if (nd->kind == RATA_NODE_VIDEO_PROC) {
                        RECT pr = ws->ih.r_insp_vp_cv_plot;
                        RataEqCurve* ec = &nd->vp_curve;
                        if (PtInRect(&pr, pt) && ec->num_pts > 2) {
                            for (int k = 1; k < ec->num_pts - 1; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                                if (d2 <= 100) {
                                    for (int m = k; m + 1 < ec->num_pts; ++m) ec->pts[m] = ec->pts[m + 1];
                                    ec->num_pts--;
                                    refresh_video_node(ws->app, sni);
                                    rata_config_save(ws->app);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                            }
                        }
                        return 0;
                    }
                    if (nd->kind == RATA_NODE_LAYOUT) {
                        for (int li = 0; li < ws->lay_ui_cnt; ++li) {
                            RataLayUiSlot* sl = &ws->lay_ui[li];
                            int wi = sl->wire_idx;
                            if (wi >= 0 && wi < RATA_MAX_WIRES && ws->app->wires[wi].used &&
                                PtInRect(&sl->minimap, pt)) {
                                RataWire* wr = &ws->app->wires[wi];
                                if (wr->vid_lock_pos) {
                                    set_toast(ws, L"Position is locked", 1500);
                                } else {
                                    wr->vid_x = 0.0f;
                                    wr->vid_y = 0.0f;
                                    wr->vid_w = 1.0f;
                                    wr->vid_h = 1.0f;
                                    wr->vid_black  = false;
                                    wr->vid_hidden = false;
                                    apply_wire_container_aspect(ws->app, wi);
                                    rata_export_update_live(ws->app);
                                    rata_config_save(ws->app);
                                }
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                    {
                        RECT pr = ws->ih.eq_box.plot;
                        RataEqCurve* ec = &nd->eq;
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

            /* The open variant's panel: its name and position chips have their menus */
            if (ws->app->map_scope) {
                int sv = (int)ws->app->map_scope - 1;
                RataVarPanelHit vh = rata_varpanel_hit(&ws->vpanel, pt);
                if (vh.part == RATA_VP_CHIP || vh.part == RATA_VP_KEY) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_VTAB_CTX, sv * RATA_VARIANT_MAX_POS + vh.pos, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part == RATA_VP_NAME) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_VAR_CTX, sv, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part != RATA_VP_MAP) return 0;
            }

            /* 2) Right-click on Node, Wire, or Canvas background (preserve multi-selection!) */
            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                const RataNoteHit* nh0 = rata_notes_hit(&ws->notes_ui, pt, 0);
                if (nh0 && (nh0->type == RATA_NH_CARD || nh0->type == RATA_NH_CARD_DEL)) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, nh0->note, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nh0 && nh0->type == RATA_NH_NODE_TAB) return 0;
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                int hit_m = (hit_n < 0 && nh0) ? nh0->note : -1;   /* map note */
                int hit_w = (hit_n < 0 && hit_m < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;

                /* A position tab on a Variant node has its own menu; the node itself gets the
                   selection menu like any node (with the variant's actions when it is alone) */
                {
                    int tab_node = -1, tab_pos = 0;
                    if (hit_n >= 0 && rata_canvas_hit_var_tab(ws->app, vp, x, y, &tab_node, &tab_pos)) {
                        int tv = (int)ws->app->nodes[tab_node].var_ref - 1;
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_VTAB_CTX, tv * RATA_VARIANT_MAX_POS + tab_pos, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* A port wire is selected like a wire */
                int hit_pw = (hit_n < 0 && hit_m < 0 && hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;

                if (hit_n >= 0 || hit_w >= 0 || hit_m >= 0 || hit_pw >= 0) {
                    bool clicked_selected = (hit_n >= 0 && ws->sel_nodes[hit_n]) ||
                                            (hit_w >= 0 && ws->sel_wires[hit_w]) ||
                                            (hit_m >= 0 && ws->sel_notes[hit_m]) ||
                                            (hit_pw >= 0 && ws->sel_pwires[hit_pw]);
                    if (!clicked_selected) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        if (hit_n >= 0)      ws->sel_nodes[hit_n] = true;
                        else if (hit_m >= 0) ws->sel_notes[hit_m] = true;
                        else if (hit_w >= 0) ws->sel_wires[hit_w] = true;
                        else                 ws->sel_pwires[hit_pw] = true;
                    }

                    int sel_n_cnt = 0, sel_w_cnt = 0, single_w = -1, sel_pw_cnt = 0, single_pw = -1;
                    bool any_unmuted = false;
                    for (int i = 0; i < rata_top.pwires; ++i) {
                        if (!ws->app->pwires[i].used || !ws->sel_pwires[i]) continue;
                        sel_pw_cnt++;
                        single_pw = i;
                        if (!ws->app->pwires[i].props.muted) any_unmuted = true;
                    }
                    for (int i = 0; i < rata_top.nodes; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                            sel_n_cnt++;
                            if (!ws->app->nodes[i].muted) any_unmuted = true;
                        }
                    }
                    for (int w = 0; w < rata_top.wires; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w]) {
                            sel_w_cnt++;
                            single_w = w;
                            if (!ws->app->wires[w].muted) any_unmuted = true;
                        }
                    }

                    /* Replace: the selected nodes all become the one picked, when one node can stand for them */
                    int single_n = -1;
                    bool repl_mixed = false;
                    if (sel_n_cnt >= 1) {
                        int g0 = -2;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
                            int g = rata_menu_replace_group(ws->app, i);
                            if (single_n < 0) { single_n = i; g0 = g; }
                            else if (g != g0) repl_mixed = true;
                        }
                        /* Replace lists devices: refresh them like the Add menu does */
                        RataNodeKind k = ws->app->nodes[single_n].kind;
                        if (!repl_mixed && (rata_node_is_wasapi(k) || k == RATA_NODE_SCREEN)) start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
                    }
                    int ins_media = sel_insert_media(ws);
                    int sel_m_cnt = notes_selected_count(ws);
                    if (sel_n_cnt == 0 && sel_w_cnt == 0 && sel_pw_cnt == 0 && sel_m_cnt == 1 && hit_m >= 0) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, hit_m, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (sel_n_cnt == 0 && sel_w_cnt == 0 && sel_pw_cnt == 1 && sel_m_cnt == 0 && single_pw >= 0) {
                        /* One port wire: its own menu, like one wire */
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_PWIRE_CTX, single_pw, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        ws->menu.ins_media = ins_media;
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (sel_n_cnt == 0 && sel_w_cnt == 1 && sel_pw_cnt == 0 && sel_m_cnt == 0 && single_w >= 0) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_WIRE_CTX, single_w, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    } else {
                        rata_menu_open_sel_ctx(&ws->menu, sel_n_cnt > 0, any_unmuted, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    ws->menu.sel_node_cnt = sel_n_cnt;
                    ws->menu.sel_note_cnt = sel_m_cnt;
                    ws->menu.sel_chain    = sel_is_chain(ws);
                    ws->menu.ins_media    = ins_media;
                    ws->menu.ins_several  = ins_media == RATA_MEDIA_AUDIO && insert_several(ws);   /* video: one input, one wire */
                    ws->menu.ins_loops    = ws->menu.ins_several && insert_one_loops(ws);
                    {
                        /* Variant nodes in the selection */
                        int n_fixed = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || !rata_variant_is_special(sn->kind)) continue;
                            ws->menu.sel_special = true;
                            if (sn->kind != RATA_NODE_VARIANT) n_fixed++;
                        }
                        ws->menu.sel_fixed_only = n_fixed > 0 && n_fixed == sel_n_cnt && sel_w_cnt == 0 && sel_m_cnt == 0;
                        if (sel_n_cnt == 1 && single_n >= 0 && ws->app->nodes[single_n].kind == RATA_NODE_VARIANT) {
                            ws->menu.sel_variant = (int)ws->app->nodes[single_n].var_ref - 1;
                            ws->menu.target_idx  = ws->menu.sel_variant;   /* for Open / Rename / Add Position */
                        }
                    }
                    {
                        /* Bypass is offered while a processor is selected; Remove Bypass once all are bypassed */
                        int can = 0, on = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || !rata_node_can_bypass(sn)) continue;
                            can++;
                            if (sn->bypass) on++;
                        }
                        ws->menu.sel_bypass = (can == 0) ? -1 : (on == can ? 1 : 0);
                        /* Register Camera while a selected Stream node's camera is not; Unregister once all are */
                        int ns = 0, reg = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || sn->kind != RATA_NODE_STREAM) continue;
                            ns++;
                            if (sn->str_cam_reg == RATA_VCAM_REGISTERED) reg++;
                        }
                        ws->menu.sel_cam = (ns == 0 || !rata_stream_vcam_supported(NULL, 0)) ? -1 : (reg == ns ? 1 : 0);
                    }
                    ws->menu.sel_parallel  = parallel_any(ws);
                    ws->menu.sel_joins     = selection_joins(ws);
                    ws->menu.can_copy_set  = sel_n_cnt == 1 && single_n >= 0 && settings_kind(&ws->app->nodes[single_n]);
                    for (int i = 0; i < rata_top.nodes && !ws->menu.can_paste_set; ++i) ws->menu.can_paste_set = ws->sel_nodes[i] && settings_fit(ws, i);
                    ws->menu.replace_node  = single_n;
                    ws->menu.replace_mixed = repl_mixed;
                    {
                        int sa = -1, sb = -1;
                        ws->menu.sel_swap = sel_n_cnt == 2 && selected_pair(ws, &sa, &sb) && nodes_swappable(ws->app, sa, sb);
                    }
                    rata_menu_relayout(&ws->menu, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);   /* usually changes nothing: drivers tell when they do */
                ws->loose = false;
                rata_menu_open(&ws->menu, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                ws->menu.can_paste = IsClipboardFormatAvailable(clip_format()) != 0;
                if (ws->menu.can_paste) rata_menu_relayout(&ws->menu, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (ws) modal_leave_inline(hwnd, ws);
            if (!ws || ws->modal_mode != MODAL_NONE) break;

            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            short delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (ws->menu.open) {
                if (rata_menu_on_wheel(&ws->menu, pt.x, pt.y, delta > 0 ? -2 : 2, ws->app)) { InvalidateRect(hwnd, NULL, FALSE); return 0; }
                rata_menu_close(&ws->menu);
            }
            if (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) {
                ws->wheel_rest += (float)delta * 64.0f / (float)WHEEL_DELTA;
                int px = (int)ws->wheel_rest;
                ws->wheel_rest -= (float)px;
                rata_library_scroll(&ws->lib, -px);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN && PtInRect(&ws->ih.r_insp_scr_rot_dial, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    float st = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.1f : 1.0f;
                    float r = nd->scr_rotate + ((delta > 0) ? st : -st);
                    r = roundf(r / st) * st;
                    if (r > 180.0f) r -= 360.0f;
                    if (r < -180.0f) r += 360.0f;
                    nd->scr_rotate = r;
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_content, pt) && GetCapture() != hwnd) {
                int sni = get_active_insp_node(ws);
                RataNode* nd = &ws->app->nodes[sni];
                float notches = (float)delta / (float)WHEEL_DELTA;
                if (delta != 0 && PtInRect(&ws->ih.r_insp_tuner_ref, pt)) {
                    tuner_ref_set(ws, nd, roundf((nd->tuner_ref + notches * (key_down(VK_SHIFT) ? 0.1f : 1.0f)) * 100.0f) / 100.0f);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (delta != 0 && rata_node_fx_def(nd)) {
                    if (key_down(VK_CONTROL) && fx_wheel_at(hwnd, ws, nd, pt, notches, key_down(VK_SHIFT))) return 0;
                    if (eq_band_wheel(hwnd, ws, nd, pt, notches, key_down(VK_SHIFT))) return 0;
                }
            }
            if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                ws->wheel_rest += (float)delta * 42.0f / (float)WHEEL_DELTA;
                int px = (int)ws->wheel_rest;
                ws->wheel_rest -= (float)px;
                ws->insp_scroll -= px;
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

            /* The same proportion at every zoom, as far as the wheel (or the touchpad) turned */
            float n = (float)delta / (float)WHEEL_DELTA, old_z = ws->app->cfg.zoom;
            float new_z = old_z * powf((GetKeyState(VK_SHIFT) & 0x8000) ? 1.03f : 1.1f, n);
            if (delta % WHEEL_DELTA == 0) {
                new_z = roundf(new_z * 100.0f) / 100.0f;
                if (fabsf(new_z - old_z) < 0.005f) new_z = old_z + (n > 0.0f ? 0.01f : -0.01f);       /* far away 10 % of it is less than 1 % */
                if ((old_z < 1.0f && new_z > 1.0f) || (old_z > 1.0f && new_z < 1.0f)) new_z = 1.0f;   /* never past 100 % */
            }
            rata_canvas_zoom_at_screen(&ws->app->cfg, &ws->anim, vp, (float)pt.x, (float)pt.y, new_z);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_MOUSEHWHEEL: {
            if (!ws || ws->modal_mode != MODAL_NONE || GetCapture() == hwnd) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            RECT vp = get_canvas_vp(ws);
            if (!PtInRect(&vp, pt) || (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) ||
                (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt))) break;
            if (ws->menu.open) rata_menu_close(&ws->menu);
            rata_canvas_pan_by_pixels(&ws->app->cfg, &ws->anim, -(float)GET_WHEEL_DELTA_WPARAM(wp) * 60.0f / (float)WHEEL_DELTA, 0.0f);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return TRUE;
        }
        case WM_HOTKEY:
            if (ws && wp >= RATA_HOTKEY_BASE && wp < (WPARAM)(RATA_HOTKEY_BASE + RATA_MAX_WIRES)) {
                layout_solo_toggle(hwnd, ws, (int)wp - RATA_HOTKEY_BASE);
                return 0;
            }
            if (ws && wp >= RATA_VHOTKEY_BASE && wp < (WPARAM)(RATA_VHOTKEY_BASE + RATA_MAX_VARIANTS * RATA_VARIANT_MAX_POS)) {
                int k = (int)wp - RATA_VHOTKEY_BASE;
                variant_switch_ui(hwnd, ws, k / RATA_VARIANT_MAX_POS, k % RATA_VARIANT_MAX_POS);
                return 0;
            }
            break;
        case RATA_MSG_TRIGGER:
            if (ws) mute_keys_pump(hwnd, ws);
            return 0;
        case WM_SYSKEYDOWN:
            if (ws && (ws->mk_cap >= 0 || mute_key_takes(ws, wp))) return 0;
            if (ws && ws->hk_cap_wire >= 0) { hotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws && ws->vhk_cap >= 0)     { vhotkey_capture_key(hwnd, ws, wp); return 0; }
            break;
        case WM_KEYDOWN: {
            if (!ws) break;
            if (ws->mk_cap >= 0 || (ws->mk_eat && ws->mk_eat == wp)) return 0;
            if (ws->hk_cap_wire >= 0) { hotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws->vhk_cap >= 0)     { vhotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_key(hwnd, ws, wp);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && ws->lib.search_focus && ws->left_open) {
                /* Typing goes to the library search; keys never reach the map meanwhile */
                if (wp == VK_ESCAPE) {
                    if (ws->lib.search[0]) { ws->lib.search[0] = L'\0'; rata_te_reset(&ws->lib.search_te, false); }
                    else                   ws->lib.search_focus = false;
                    ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                } else {
                    bool changed = false;
                    rata_te_key(&ws->lib.search_te, hwnd, (UINT)wp, NULL, &changed);
                    if (changed) ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && (GetKeyState(VK_CONTROL) & 0x8000) && wp == 'F') {
                ws->left_open = true;
                ws->lib.search_focus = true;
                lib_poll_sources(hwnd, ws, true);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (wp == VK_ESCAPE) {
                    ws->modal_mode = MODAL_NONE; ws->replace_node = -1;
                    ws->modal_te.mouse_sel = false;
                } else if (ws->modal_mode == MODAL_DSP_VAL && wp == VK_TAB) {
                    modal_tab(hwnd, ws, key_down(VK_SHIFT) ? -1 : 1);
                } else if (ws->modal_mode == MODAL_DSP_VAL && (wp == VK_UP || wp == VK_DOWN)) {
                    modal_nudge(ws, wp == VK_UP ? 1 : -1);
                } else {
                    modal_field_key(hwnd, ws, (UINT)wp);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            } else {
                if (mute_key_takes(ws, wp)) return 0;
                if (!(lp & (1 << 30))) rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);   /* not on auto-repeat */
                if (GetKeyState(VK_CONTROL) & 0x8000) {
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (wp == 'Z' || wp == 'Y') {
                        if (!ws->dragging_nodes && !ws->wiring && !ws->marquee && !ws->panning && GetCapture() != hwnd) {
                            undo_step(hwnd, ws, wp == 'Y' || shift);
                        }
                        return 0;
                    }
                    if (wp == 'A') { map_select_all(hwnd, ws); return 0; }
                    if (wp == 'O' || wp == 'S') {
                        if (GetCapture() != hwnd && !(lp & (1 << 30))) {
                            if (ws->menu.open) rata_menu_close(&ws->menu);
                            project_dialog(hwnd, ws, wp == 'S');
                        }
                        return 0;
                    }
                    bool edit = GetCapture() != hwnd && !(lp & (1 << 30));
                    if (wp == 'C' || wp == 'V' || wp == 'X' || wp == 'D') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        if (wp == 'C' && shift)      settings_copy(hwnd, ws);
                        else if (wp == 'V' && shift) settings_paste(hwnd, ws);
                        else if (wp == 'C')          sel_copy(hwnd, ws);
                        else if (wp == 'D' && shift) sel_parallel(hwnd, ws);
                        else if (wp == 'D')          sel_duplicate(hwnd, ws);
                        else if (wp == 'X') {
                            RataMenuResult cut = { RATA_ACT_SEL_CUT, 0 };
                            apply_menu_action(hwnd, ws, cut, -1);
                        } else {
                            /* at the mouse when it is over the map */
                            RECT vp = get_canvas_vp(ws);
                            POINT mp = { ws->mouse_x, ws->mouse_y };
                            int cx = mp.x, cy = mp.y;
                            if (!PtInRect(&vp, mp) || (ws->left_open && PtInRect(&ws->r_bus_panel, mp)) ||
                                (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, mp))) visible_map_center(ws, &cx, &cy);
                            sel_paste(hwnd, ws, cx, cy);
                        }
                        return 0;
                    }
                    if (wp == 'M') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        simplify_start(hwnd, ws);
                        return 0;
                    }
                    if (wp == 'L') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        map_arrange(hwnd, ws, !shift);   /* the selection; with Shift, or without one, everything */
                        return 0;
                    }
                    if (wp == '0' || wp == VK_NUMPAD0) {
                        RataMenuResult z = { RATA_ACT_ZOOM_PCT, 100 };
                        apply_menu_action(hwnd, ws, z, -1);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
                if (wp == VK_F2 && GetCapture() != hwnd && !ws->menu.open) { node_rename_open(hwnd, ws); return 0; }
                if (wp == VK_HOME && GetCapture() != hwnd) { map_fit(hwnd, ws, key_down(VK_SHIFT)); return 0; }
                if (wp >= VK_LEFT && wp <= VK_DOWN && GetCapture() != hwnd && !ws->menu.open) {
                    float st = key_down(VK_SHIFT) ? 1.0f : 8.0f;
                    if (sel_nudge(hwnd, ws, wp == VK_LEFT ? -st : wp == VK_RIGHT ? st : 0.0f, wp == VK_UP ? -st : wp == VK_DOWN ? st : 0.0f)) return 0;
                }
                if (!(lp & (1 << 30)) && vhotkey_local(hwnd, ws, wp)) return 0;   /* a position key */
                if (handle_kbd_midi_key(hwnd, ws, wp, lp, true)) {
                    return 0;
                }
                if (wp == VK_TAB && !ws->menu.open && GetCapture() != hwnd && get_active_insp_node(ws) >= 0) {
                    modal_tab(hwnd, ws, key_down(VK_SHIFT) ? -1 : 1);
                    return 0;
                }
                if (wp == VK_DELETE) {
                    if (!release_cameras(hwnd, ws, -1)) {
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    bool changed = false;
                    for (int i = 0; i < rata_top.pwires && !changed; ++i) changed = ws->app->pwires[i].used && ws->sel_pwires[i];
                    for (int w = 0; w < rata_top.wires && !changed; ++w) changed = ws->app->wires[w].used && ws->sel_wires[w];
                    for (int i = 0; i < rata_top.nodes && !changed; ++i) changed = ws->app->nodes[i].used && ws->sel_nodes[i];
                    for (int n = 0; n < rata_top.notes && !changed; ++n) changed = ws->app->notes[n].used && ws->sel_notes[n];
                    if (changed) {
                        if (fixed_only_selected(ws)) set_toast(ws, L"Variant Input and Output stay as long as their variant", 2200);
                        delete_selection(ws, (GetKeyState(VK_SHIFT) & 0x8000) == 0);   /* Shift: its wires go too */
                        variant_resync(hwnd, ws, NULL);
                    }
                    return 0;
                }
                if (wp == VK_SPACE && GetCapture() != hwnd && !ws->menu.open && map_has_analyzers(ws->app)) {
                    if (!(lp & (1 << 30))) toggle_freeze(hwnd, ws);
                    return 0;
                }
                if (wp == 'M') {
                    mute_selection(hwnd, ws);
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    if (GetCapture() == hwnd) { end_drags(hwnd, ws, true); return 0; }   /* as if the drag never was */
                    if (ws->menu.open) { rata_menu_close(&ws->menu); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                    if (ws->notes_ui.open_node >= 0 || ws->notes_ui.open_param_node >= 0) {
                        ws->notes_ui.open_node       = -1;
                        ws->notes_ui.open_param_node = -1;
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (ws->app->map_scope && !ws->dragging_nodes && !ws->panning) { variant_panel_close(hwnd, ws); return 0; }
                }
            }
            break;
        }
        case WM_KEYUP: {
            if (ws) ws->mk_eat = 0;
            if (ws) {   /* with a dialog open too: the key may have been held when it opened */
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
            if (ws->modal_mode == MODAL_NOTE) {
                if (ch != 1 && ch != 22) note_editor_char(hwnd, ws, ch);   /* Ctrl+A / Ctrl+V come as keys */
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && ws->lib.search_focus && ws->left_open) {
                if (rata_te_char(&ws->lib.search_te, ch, NULL)) ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (ch == L'\r') {
                    commit_modal(hwnd, ws);
                } else {
                    modal_field_char(ws, ch);   /* control characters were keys */
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            if (ws && !ws->close_ok && recording_or_live(ws)) {
                if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                end_drags(hwnd, ws, false);
                if (ws->menu.open) rata_menu_close(&ws->menu);
                open_modal(ws, MODAL_CONFIRM_CLOSE, -1, "");
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws) save_window_placement(hwnd, ws->app);
            DestroyWindow(hwnd);
            return 0;
        case WM_QUERYENDSESSION:
            /* Shutting down or signing out: everything is finished in WM_ENDSESSION. The reason is
               what Windows shows if that takes longer than it likes to wait. */
            if (ws && recording_or_live(ws)) ShutdownBlockReasonCreate(hwnd, L"RATA is finishing a recording");
            return TRUE;
        case WM_ENDSESSION:
            if (ws && wp) {
                save_window_placement(hwnd, ws->app);
                rata_config_flush(ws->app, true);
                rata_stream_shutdown_all();
                rata_export_shutdown_all();
                rata_enhance_stop();
            }
            ShutdownBlockReasonDestroy(hwnd);
            return 0;
        case WM_DESTROY:
            if (ws) {
                KillTimer(hwnd, RATA_TIMER_ANIM);
                KillTimer(hwnd, RATA_TIMER_DEV_REFRESH);
                hotkeys_unregister_all(hwnd, ws);
                vhotkeys_unregister_all(hwnd, ws);
                rata_trigger_stop();
                MSG dm;
                while (PeekMessageW(&dm, hwnd, RATA_MSG_DEV_READY, RATA_MSG_DEV_READY, PM_REMOVE)) {
                    free((void*)dm.lParam);
                }
                free(ws->devs_pending);
                keep_awake(ws, 0);
                rata_config_flush(ws->app, true);   /* before anything below can hang or fail */
                rata_stream_shutdown_all();
                rata_export_shutdown_all();
                rata_screen_shutdown_all();
                if (ws->audio)   { rata_audio_stop(ws->audio);         ws->audio   = NULL; }
                rata_enhance_stop();
                if (ws->watcher) { rata_devices_watch_stop(ws->watcher); ws->watcher = NULL; }
                rata_config_save(ws->app);
                free_bg_images(ws);
                if (ws->shot) { rata_shot_finish(ws->shot); ws->shot = NULL; }
                rata_surface_free(&ws->surf);
                rata_canvas_free_fonts();
                if (ws->f_title) DeleteObject(ws->f_title);
                if (ws->f_bold)  DeleteObject(ws->f_bold);
                if (ws->f_reg)   DeleteObject(ws->f_reg);
                if (ws->f_sm)    DeleteObject(ws->f_sm);
                if (ws->f_xs)    DeleteObject(ws->f_xs);
                if (ws->f_note)       DeleteObject(ws->f_note);
                if (ws->f_note_title) DeleteObject(ws->f_note_title);
                if (ws->f_note_link)  DeleteObject(ws->f_note_link);
                simplify_stop(ws);
                rata_undo_free(&ws->undo);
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
