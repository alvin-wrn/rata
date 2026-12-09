/* What the menus do (apply_menu_action), bus settings, and the buttons of the Video Encoder, Export and Stream
   inspectors. */
#include "ui/rata_win.h"

static void bus_changed(RataWinState* ws, const RataBus* b) {
    RataAppState* st = ws->app;
    int lost = prune_bus_wires(st, b);
    if (lost > 0) {
        wchar_t msg[80];
        rata_variant_rebuild(st);
        swprintf(msg, 80, L"%d wire%ls of channels it has no more %ls removed", lost, lost == 1 ? L"" : L"s", lost == 1 ? L"was" : L"were");
        set_toast(ws, msg, 2600);
    }
    rata_audio_sync(ws->audio);
    rata_config_save(st);
}

void bus_set(HWND hwnd, RataWinState* ws, const RataNode* nd, int what, int val) {
    RataAppState* st = ws->app;
    int bi = -1;
    for (int b = 0; b < rata_top.buses && bi < 0; ++b) if (st->buses[b].used && st->buses[b].id == nd->bus_id) bi = b;
    if (bi < 0) return;
    RataBus* b  = &st->buses[bi];
    int      ch = val < 1 ? 1 : val > RATA_BUS_CH ? RATA_BUS_CH : val;
    switch (what) {
    case BUS_SET_TO:        b->ch_to     = (uint16_t)ch;  break;
    case BUS_SET_FROM:      b->ch_from   = (uint16_t)ch;  break;
    case BUS_SET_EXCLUSIVE: b->exclusive = val != 0;      break;
    case BUS_SET_FORMAT:    b->format    = (uint8_t)val;  break;
    case BUS_SET_BUFFER:    b->buffer    = (uint16_t)val; break;
    case BUS_SET_RATE:      b->rate_lock = val != 0;      break;
    case BUS_SET_NAMES:     b->names     = val != 0;      break;
    case BUS_SET_REGISTER: {
        RataMenuResult r = { val ? RATA_ACT_BUS_REGISTER : RATA_ACT_BUS_UNREGISTER, 0 };
        apply_menu_action(hwnd, ws, r, bi);
        return;
    }
    default: return;
    }
    bus_changed(ws, b);
}

void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx) {
    RataAppState* st = ws->app;
    RataViewConfig* cfg = &st->cfg;

    switch (res.action) {
        case RATA_ACT_ZOOM_PCT: {
            int pct = res.param;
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
            if (!rata_canvas_locate(cfg, &ws->anim, st->nodes, rata_top.nodes, tgt)) {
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
        case RATA_ACT_SEVERAL: {
            bool on = !rata_config_several();
            if (!rata_config_set_several(on)) set_toast(ws, L"That setting can't be written", 2600);
            else set_toast(ws, on ? L"Opening RATA again opens another one, with its own map" : L"Opening RATA again shows the one that is open", 3000);
            break;
        }
        case RATA_ACT_SHARE_START:
        case RATA_ACT_SHARE_JOIN:
        case RATA_ACT_SHARE_STOP:
        case RATA_ACT_SHARE_VOICE:
        case RATA_ACT_SHARE_GO:
        case RATA_ACT_SHARE_OUT:
        case RATA_ACT_SHARE_BAN:
        case RATA_ACT_SHARE_PICS:
        case RATA_ACT_SHARE_UNBAN:
            share_action(hwnd, ws, res, target_idx);
            break;
        case RATA_ACT_PERF_LEVEL:
        case RATA_ACT_PERF_BIT:
        case RATA_ACT_PERF_CORES:
            if (res.action == RATA_ACT_PERF_LEVEL)    cfg->perf = (uint32_t)res.param;
            else if (res.action == RATA_ACT_PERF_BIT) cfg->perf ^= (uint32_t)res.param;
            else                                      cfg->perf_cores = (uint8_t)res.param;
            rata_audio_sync(ws->audio);
            rata_export_update_live(st);
            rata_stream_update_live(st);
            rata_config_save(st);
            break;
        case RATA_ACT_PERF_DETAIL:
            cfg->perf_detail = (uint8_t)res.param;
            rata_config_save(st);
            break;
        case RATA_ACT_PERF_FPS:
            cfg->perf_fps = (uint8_t)res.param;
            rata_config_save(st);
            break;
        case RATA_ACT_HDR_WHITE:
        case RATA_ACT_HDR_PEAK:
            if (res.action == RATA_ACT_HDR_WHITE) cfg->hdr_white = (uint16_t)res.param;
            else                                  cfg->hdr_peak  = (uint16_t)res.param;
            rata_config_clamp(cfg);                /* puts them in use; a peak below the white is raised */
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
        case RATA_ACT_ADD_SCREEN: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_screens) {
                add_node_at_screen(ws, RATA_NODE_SCREEN, st->devs.screens[i].name, st->devs.screens[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_DRAWN: {
            static const wchar_t* const kId[3] = { L"", L"COL:", L"TXT:Segoe UI|Text" };
            wchar_t id[256];
            char base[64], nm[64];
            if (res.param == 3 || res.param == 4) {
                wchar_t path[260] = L"";
                RataMediaInfo in;
                if (!media_pick(hwnd, ws, res.param == 4, path, &in)) { ws->replace_node = -1; break; }
                if (res.param == 4) media_add_both(ws, path, &in, ws->ctx_menu_x, ws->ctx_menu_y);
                else                media_add(ws, path, &in, false, ws->ctx_menu_x, ws->ctx_menu_y);
                break;
            }
            int  k = (res.param == 1 || res.param == 2) ? (int)res.param : 0;
            wcscpy(id, kId[k]);
            snprintf(base, sizeof(base), "%s", k == 1 ? "Color" : "Text");
            if (k == 0) {
                if (!src_image_pick(hwnd, ws, id)) { ws->replace_node = -1; break; }
                const wchar_t* bn = wcsrchr(id, L'\\');
                char u8[780];
                if (WideCharToMultiByte(CP_UTF8, 0, bn ? bn + 1 : id + 4, -1, u8, sizeof(u8), NULL, NULL) <= 0) strcpy(u8, "Image");
                copy_trunc(base, 44, u8);
            }
            unique_node_name(st, base, nm, 48);
            int ni = add_node_at_screen_ex(ws, RATA_NODE_SCREEN, 0, nm, id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            if (ni >= 0 && k == 2) src_text_edit(ws, ni);
            break;
        }
        case RATA_ACT_ADD_LAYOUT: {
            int li = (int)res.param;
            if (li >= 0 && li < RATA_MAX_LAYOUTS && st->layouts[li].used) {
                add_node_at_screen(ws, RATA_NODE_LAYOUT, st->layouts[li].name, NULL, st->layouts[li].id, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_LAYOUT_NEW: {
            char def_name[32];
            snprintf(def_name, sizeof(def_name), "Layout %u", (unsigned)st->next_layout_id);
            open_modal(ws, MODAL_NEW_LAYOUT, -1, def_name);
            break;
        }
        case RATA_ACT_LAYOUT_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_LAYOUTS && st->layouts[target_idx].used) {
                open_modal(ws, MODAL_RENAME_LAYOUT, target_idx, st->layouts[target_idx].name);
            }
            break;
        case RATA_ACT_LAYOUT_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_LAYOUTS && st->layouts[target_idx].used) {
                uint32_t dead_id = st->layouts[target_idx].id;
                for (int n = 0; n < rata_top.nodes; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_LAYOUT && st->nodes[n].layout_id == dead_id) {
                        delete_node_and_wires(ws, n);
                    }
                }
                st->layouts[target_idx].used = false;
                set_toast(ws, L"Layout deleted", 1500);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_CHANNELS:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                st->buses[target_idx].ch_to = st->buses[target_idx].ch_from = (uint16_t)res.param;
                bus_changed(ws, &st->buses[target_idx]);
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
                rata_asio_sync_registry(st, rata_share_mine);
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
                rata_asio_sync_registry(st, rata_share_mine);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                open_modal(ws, MODAL_RENAME_BUS, target_idx, st->buses[target_idx].name);
            }
            break;
        case RATA_ACT_BUS_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                RataBus* b = &st->buses[target_idx];
                if (b->registered && !rata_asio_unregister_bus(hwnd, b)) {
                    set_toast(ws, L"Could not unregister bus before deleting", 2400);
                    break;
                }
                uint32_t bid = b->id;
                for (int n = 0; n < rata_top.nodes; ++n) {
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
                if (!release_cameras(hwnd, ws, target_idx)) break;
                bridge_node(st, target_idx);
                delete_node_and_wires(ws, target_idx);
                rata_variant_rebuild(st);
                variant_resync(hwnd, ws, NULL);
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
        case RATA_ACT_SEL_SWAP: {
            int a, b;
            if (selected_pair(ws, &a, &b)) swap_nodes(ws, a, b);
            break;
        }
        case RATA_ACT_VAR_CREATE:
            variant_create_ui(hwnd, ws);
            break;
        case RATA_ACT_VAR_OPEN:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                variant_panel_open(hwnd, ws, target_idx);
            }
            break;
        case RATA_ACT_VAR_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                open_modal(ws, MODAL_RENAME_VARIANT, target_idx, st->variants[target_idx].name);
            }
            break;
        case RATA_ACT_VAR_ADD_POS:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS) variant_add_pos_ui(hwnd, ws, target_idx);
            break;
        case RATA_ACT_VAR_BYPASS:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                int bn = rata_variant_node(st, target_idx, RATA_NODE_VARIANT);
                if (bn >= 0) {
                    st->nodes[bn].bypass = !st->nodes[bn].bypass;
                    rata_variant_rebuild(st);
                    variant_resync(hwnd, ws, NULL);
                    set_toast(ws, st->nodes[bn].bypass ? L"Bypassed · the signal passes through unchanged" : L"Bypass removed", 1600);
                }
            }
            break;
        case RATA_ACT_VAR_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS) variant_dissolve_ui(hwnd, ws, target_idx);
            break;
        case RATA_ACT_VAR_KEY:
        case RATA_ACT_VAR_KEY_CLEAR:
        case RATA_ACT_VAR_DEL_POS:
        case RATA_ACT_VAR_POS_RENAME: {
            int v = target_idx / RATA_VARIANT_MAX_POS, p = target_idx % RATA_VARIANT_MAX_POS;
            if (target_idx < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p >= st->variants[v].n_pos) break;
            if (res.action == RATA_ACT_VAR_POS_RENAME) {
                open_modal(ws, MODAL_RENAME_POSITION, target_idx, st->variants[v].pos_name[p]);
            } else if (res.action == RATA_ACT_VAR_KEY) {
                variant_key_capture(hwnd, ws, v, p);
            } else if (res.action == RATA_ACT_VAR_KEY_CLEAR) {
                st->variants[v].hotkey[p] = 0;
                vhotkeys_sync(hwnd, ws);
                rata_config_save(st);
            } else {
                variant_delete_pos_ui(hwnd, ws, v, p);
            }
            break;
        }
        case RATA_ACT_PWIRE_MUTE:
            if (target_idx >= 0 && target_idx < RATA_MAX_PORT_WIRES && st->pwires[target_idx].used) {
                st->pwires[target_idx].props.muted = !st->pwires[target_idx].props.muted;
                rata_variant_rebuild(st);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_PWIRE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_PORT_WIRES && st->pwires[target_idx].used) {
                rata_variant_remove_pwire(st, target_idx);
                ws->sel_pwires[target_idx] = false;
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_SEL_ALIGN_H:
        case RATA_ACT_SEL_ALIGN_V:
            align_selected(ws, res.action == RATA_ACT_SEL_ALIGN_H);
            rata_config_save(st);
            break;
        case RATA_ACT_ARRANGE_ALL: map_arrange(hwnd, ws, false); break;
        case RATA_ACT_SCREENSHOT:  take_screenshot(hwnd, ws, res.param >= RATA_IMAGE_FORMAT_COUNT, (RataImageFormat)(res.param % RATA_IMAGE_FORMAT_COUNT)); break;
        case RATA_ACT_SEL_ARRANGE: map_arrange(hwnd, ws, true);  break;
        case RATA_ACT_INSERT_AUDIO_PROC:
        case RATA_ACT_INSERT_AUDIO_ONE:
        case RATA_ACT_INSERT_VIDEO_PROC: {
            bool aud = (res.action != RATA_ACT_INSERT_VIDEO_PROC);
            int pt = (int)res.param;
            if (pt >= 0 && pt < (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT)) {
                insert_processors(ws, aud, pt, res.action == RATA_ACT_INSERT_AUDIO_ONE);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        }
        case RATA_ACT_SEL_BYPASS: {
            bool any_off = false;
            for (int i = 0; i < rata_top.nodes; ++i) {
                const RataNode* nd = &st->nodes[i];
                if (nd->used && ws->sel_nodes[i] && rata_node_can_bypass(nd) && !nd->bypass) any_off = true;
            }
            bool vid = false, var = false;
            for (int i = 0; i < rata_top.nodes; ++i) {
                RataNode* nd = &st->nodes[i];
                if (!nd->used || !ws->sel_nodes[i] || !rata_node_can_bypass(nd)) continue;
                nd->bypass = any_off;
                vid = vid || (nd->kind == RATA_NODE_VIDEO_PROC);
                var = var || (nd->kind == RATA_NODE_VARIANT);
            }
            if (vid) refresh_video_node(st, ws->insp_node_idx); /* preview stays on the inspected node */
            if (var) { rata_variant_rebuild(st); variant_resync(hwnd, ws, NULL); } /* remakes the derived wires */
            else { rata_audio_sync(ws->audio); rata_config_save(st); }
            set_toast(ws, any_off ? L"Bypassed \u00B7 the signal passes through unchanged" : L"Bypass removed", 1600);
            break;
        }
        case RATA_ACT_SEL_CAM_REG: {
            int nodes[64], n = 0;
            bool all_reg = true, any_live = false;
            for (int i = 0; i < rata_top.nodes && n < 64; ++i) {
                const RataNode* nd = &st->nodes[i];
                if (!nd->used || !ws->sel_nodes[i] || nd->kind != RATA_NODE_STREAM || !rata_share_mine(nd->owner)) continue;
                nodes[n++] = i;
                if (nd->str_cam_reg != RATA_VCAM_REGISTERED) all_reg = false;
                if (rata_stream_is_live(i)) any_live = true;
            }
            if (n == 0) { set_toast(ws, L"A camera is registered from its own computer", 2400); break; }
            if (all_reg && any_live) {
                set_toast(ws, L"End the stream before unregistering its camera", 2000);
                break;
            }
            for (int i = 0; i < n; ++i) {   /* registering: assign ids missing for any reason */
                RataNode* nd = &st->nodes[nodes[i]];
                if (!nd->str_cam_id && st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
            }
            bool ok = rata_stream_cam_register(hwnd, st, nodes, n, all_reg);
            if (all_reg) set_toast(ws, ok ? L"Camera unregistered (the node stays)" : L"Could not unregister the camera (permission declined?)", 2400);
            else         set_toast(ws, ok ? L"Camera registered" : L"Camera not registered (permission declined?)", 2400);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_SEL_MUTE:
            mute_selection(hwnd, ws);
            break;
        case RATA_ACT_SEL_DELETE:
        case RATA_ACT_SEL_DELETE_WIRES: {
            if (!release_cameras(hwnd, ws, -1)) break;
            delete_selection(ws, res.action == RATA_ACT_SEL_DELETE);
            variant_resync(hwnd, ws, NULL);
            break;
        }
        case RATA_ACT_PROJECT_OPEN:   project_dialog(hwnd, ws, false); break;
        case RATA_ACT_PROJECT_SAVE:   project_dialog(hwnd, ws, true);  break;
        case RATA_ACT_LOCATE_FIT:     map_fit(hwnd, ws, false); break;
        case RATA_ACT_LOCATE_FIT_SEL: map_fit(hwnd, ws, true);  break;
        case RATA_ACT_SEL_SIMPLIFY:   simplify_start(hwnd, ws); break;
        case RATA_ACT_SEL_COPY:       sel_copy(hwnd, ws); break;
        case RATA_ACT_SEL_CUT:
            if (sel_copy(hwnd, ws) && release_cameras(hwnd, ws, -1)) {
                delete_selection(ws, true);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_SEL_DUPLICATE:  sel_duplicate(hwnd, ws); break;
        case RATA_ACT_SEL_PARALLEL:   sel_parallel(hwnd, ws); break;
        case RATA_ACT_SEL_RENAME:     node_rename_open(hwnd, ws); break;
        case RATA_ACT_SEL_COPY_SET:   settings_copy(hwnd, ws); break;
        case RATA_ACT_SEL_PASTE_SET:  settings_paste(hwnd, ws); break;
        case RATA_ACT_PASTE:          sel_paste(hwnd, ws, ws->ctx_menu_x, ws->ctx_menu_y); break;
        case RATA_ACT_PRESET_NEW: {
            char nm[96];
            preset_default_name(ws, nm, sizeof(nm));
            open_modal(ws, MODAL_PRESET_NAME, -1, nm);
            break;
        }
        case RATA_ACT_PRESET_UPDATE: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (res.param >= 0 && res.param < np) {
                wchar_t path[260];
                char nm[96];
                wcsncpy(path, pl[res.param].path, 259);
                path[259] = L'\0';
                snprintf(nm, sizeof(nm), "%s", pl[res.param].name);
                preset_save_to(ws, path, nm, true);
            }
            break;
        }
        case RATA_ACT_PRESET_APPLY:
            preset_apply(hwnd, ws, res.param, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_PRESET_RENAME: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (target_idx >= 0 && target_idx < np) open_modal(ws, MODAL_PRESET_RENAME, target_idx, pl[target_idx].name);
            break;
        }
        case RATA_ACT_PRESET_DELETE:
            preset_delete(ws, target_idx);
            break;
        case RATA_ACT_PRESET_CATEGORY: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (target_idx < 0 || target_idx >= np || pl[target_idx].cat == res.param) break;
            bool ok = rata_preset_set_category(pl[target_idx].path, res.param);
            rata_preset_refresh();
            wchar_t wc[64], msg[128];
            MultiByteToWideChar(CP_UTF8, 0, res.param >= 0 ? rata_preset_cat_name(res.param) : "Your presets", -1, wc, 64);
            if (ok) swprintf(msg, 128, L"Preset moved to “%ls”", wc);
            else    swprintf(msg, 128, L"The preset could not be moved");
            set_toast(ws, msg, 2000);
            break;
        }
        case RATA_ACT_NOTE_ADD_MAP:
            note_add(ws, RATA_NOTE_MAP, -1, NULL, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_NOTE_ADD_NODE:
            if (res.param >= 0 && res.param < RATA_MAX_NODES && st->nodes[res.param].used) {
                note_add(ws, RATA_NOTE_NODE, res.param, NULL, 0, 0);
            }
            break;
        case RATA_ACT_NOTE_ADD_PARAM:
            if (ws->param_note_node >= 0 && ws->param_note_node < RATA_MAX_NODES && st->nodes[ws->param_note_node].used) {
                note_add(ws, RATA_NOTE_PARAM, ws->param_note_node, ws->param_note_key, 0, 0);
            }
            break;
        case RATA_ACT_NOTE_EDIT:
            note_editor_open(ws, target_idx, false);
            break;
        case RATA_ACT_NOTE_DELETE:
            note_delete(ws, target_idx);
            break;
        case RATA_ACT_NOTE_COLOR:
            if (target_idx >= 0 && target_idx < RATA_MAX_NOTES && st->notes[target_idx].used && res.param >= 0 && res.param < RATA_NOTE_COLORS) {
                st->notes[target_idx].color = (uint8_t)res.param;
                rata_config_save(st);
            }
            break;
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
        case RATA_ACT_AT_MIDI_CH: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                st->nodes[ni].at_midi_ch = (uint8_t)res.param;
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
        case RATA_ACT_SCR_RES:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing resolution", 1800);
                } else {
                    int r = (int)res.param;
                    if (r == RATA_SCR_RES_CUSTOM) {
                        uint32_t rw = 1920u, rh = 1080u;
                        rata_venc_size(st, target_idx, &rw, &rh);
                        st->nodes[target_idx].scr_w = rw;
                        st->nodes[target_idx].scr_h = rh;
                        open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_W, "Width (px)", (float)rw, 0);
                    } else if (r >= 0 && r < RATA_SCR_RES_COUNT) {
                        st->nodes[target_idx].scr_res = (RataScreenResPreset)r;
                    }
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing aspect ratio", 1800);
                } else if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->nodes[target_idx].scr_aspect = (RataScreenAspect)res.param;
                    rata_screen_preview_sync(target_idx, st);
                    rata_export_update_live(st);

                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_FIT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_SCR_FIT_CNT) {
                    st->nodes[target_idx].scr_fit = (RataScreenFit)res.param;
                    rata_screen_preview_sync(target_idx, st);
                    rata_export_update_live(st);

                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_FILTER:
        case RATA_ACT_LAY_TRANS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used && res.param >= 0) {
                if (res.action == RATA_ACT_SCR_FILTER) st->nodes[target_idx].scr_filter = (uint8_t)(res.param < RATA_SCALER_COUNT ? res.param : 0);
                else                                   st->nodes[target_idx].lay_trans  = (uint8_t)(res.param < RATA_TRANS_COUNT ? res.param : 0);
                rata_screen_preview_sync(target_idx, st);
                rata_export_update_live(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_LAYER_FILTER:
        case RATA_ACT_LAYER_BLEND:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used && res.param >= 0) {
                if (res.action == RATA_ACT_LAYER_FILTER) st->wires[target_idx].vid_filter = (uint8_t)(res.param < RATA_SCALER_COUNT ? res.param : 0);
                else                                     st->wires[target_idx].vid_blend  = (uint8_t)(res.param < RATA_BLEND_COUNT ? res.param : 0);
                rata_export_update_live(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SCR_FPS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing FPS", 1800);
                } else if (res.param < 0) {
                    const RataNode* fn = &st->nodes[target_idx];
                    bool frac = fn->scr_fps_den == 1001;
                    open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_FPS, "Frame Rate (5 - 120, 59.94 ... fps)",
                                   frac ? (float)fn->scr_fps / 1.001f : (float)fn->scr_fps, frac ? 3 : 0);
                } else if (res.param >= 5 && res.param <= 120000) {
                    bool frac = res.param >= 1000;      /* 60000 = 60000 / 1001 */
                    st->nodes[target_idx].scr_fps     = (uint32_t)(frac ? res.param / 1000 : res.param);
                    st->nodes[target_idx].scr_fps_den = frac ? 1001 : 1;
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_BITRATE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing bitrate", 1800);
                } else if (res.param < 0) {
                    float cur_mbps = st->nodes[target_idx].scr_bitrate_kbps ? ((float)st->nodes[target_idx].scr_bitrate_kbps * 0.001f) : 8.0f;
                    open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_BITRATE, "Bitrate (Mbps, 0=Auto)", cur_mbps, 1);
                } else if (res.param >= 0) {
                    st->nodes[target_idx].scr_bitrate_kbps = (uint32_t)res.param;
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_LAYER_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->wires[target_idx].vid_aspect = (RataScreenAspect)res.param;
                    apply_wire_container_aspect(st, target_idx);
                    rata_export_update_live(st);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_LAYER_FIT:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_SCR_FIT_CNT) {
                    st->wires[target_idx].vid_fit = (RataScreenFit)res.param;
                    rata_export_update_live(st);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_ADD_AUDIO_PROC:
        case RATA_ACT_ADD_VIDEO_PROC: {
            bool aud = (res.action == RATA_ACT_ADD_AUDIO_PROC);
            int pt = (int)res.param;
            if (pt < 0 || pt >= (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT)) break;
            char nm[64];
            unique_node_name(st, aud ? rata_audio_proc_name(pt) : rata_video_proc_name(pt), nm, sizeof(nm));
            add_node_at_screen_ex(ws, aud ? RATA_NODE_AUDIO_PROC : RATA_NODE_VIDEO_PROC, pt, nm, NULL, 0,
                                  ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        }
        case RATA_ACT_ADD_AUDIO_ENC:
        case RATA_ACT_ADD_VIDEO_ENC:
        case RATA_ACT_ADD_IMAGE_ENC:
        case RATA_ACT_ADD_EXPORT:
        case RATA_ACT_ADD_STREAM: {
            RataNodeKind k = (res.action == RATA_ACT_ADD_AUDIO_ENC) ? RATA_NODE_AUDIO_ENC
                           : (res.action == RATA_ACT_ADD_VIDEO_ENC) ? RATA_NODE_VIDEO_ENC
                           : (res.action == RATA_ACT_ADD_IMAGE_ENC) ? RATA_NODE_IMAGE_ENC
                           : (res.action == RATA_ACT_ADD_STREAM)    ? RATA_NODE_STREAM : RATA_NODE_EXPORT;
            const char* base = (k == RATA_NODE_AUDIO_ENC) ? "Audio Encoder" : (k == RATA_NODE_VIDEO_ENC) ? "Video Encoder"
                             : (k == RATA_NODE_IMAGE_ENC) ? "Image Encoder"
                             : (k == RATA_NODE_STREAM) ? "Stream" : "File";
            char nm[64];
            unique_node_name(st, base, nm, sizeof(nm));
            int slot = add_node_at_screen_ex(ws, k, 0, nm, NULL, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            if (k == RATA_NODE_STREAM && slot >= 0) {
                /* Every Stream node brings its own camera, registered now (like an ASIO bus) */
                RataNode* nd = &st->nodes[slot];
                if (st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
                rata_config_save(st);
                char why[96];
                if (!rata_stream_vcam_supported(why, sizeof(why))) {
                    set_toast(ws, L"Stream added \u00B7 the virtual camera needs Windows 11", 2600);
                } else {
                    InvalidateRect(hwnd, NULL, FALSE);
                    UpdateWindow(hwnd);
                    wchar_t cn[80], msg[160];
                    rata_stream_cam_name(nd, cn, 80);
                    if (rata_stream_cam_register(hwnd, st, &slot, 1, false)) {
                        swprintf(msg, 160, L"Camera registered \u00B7 apps list it as \u201C%ls\u201D while live", cn);
                        set_toast(ws, msg, 3000);
                    } else {
                        set_toast(ws, L"Camera not registered \u00B7 right-click the node > Register Camera", 3000);
                    }
                }
            }
            break;
        }
        case RATA_ACT_APROC_TYPE:
        case RATA_ACT_VPROC_TYPE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                bool aud = (res.action == RATA_ACT_APROC_TYPE);
                int pt = (int)res.param;
                if ((aud && nd->kind != RATA_NODE_AUDIO_PROC) || (!aud && nd->kind != RATA_NODE_VIDEO_PROC)) break;
                if (pt < 0 || pt >= (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT) || pt == nd->proc_type) break;
                /* A new type starts from its defaults; the name follows when it was the type's name */
                bool auto_name = strncmp(nd->name, aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type),
                                         strlen(aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type))) == 0;
                bool muted = nd->muted;
                if (is_sidechain_pin(st, target_idx, 2)) {
                    RataNode to = *nd;
                    to.proc_type = pt;
                    if (!rata_node_has_sidechain(&to)) drop_sidechain(ws, target_idx);
                }
                nd->proc_type = pt;
                rata_node_init_defaults(nd);
                nd->muted = muted;
                if (auto_name) {
                    nd->name[0] = '\0';
                    unique_node_name(st, aud ? rata_audio_proc_name(pt) : rata_video_proc_name(pt), nd->name, sizeof(nd->name));
                }
                if (!aud) refresh_video_node(st, target_idx);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_FX_CHOICE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                const RataFxDef* def = rata_node_fx_def(nd);
                int pi = (int)(res.param >> 8), ch = (int)(res.param & 0xFF);
                if (def && pi >= 0 && pi < def->n_params && def->params[pi].kind == RATA_FXP_CHOICE) {
                    rata_fx_set_value(&nd->fx, def, pi, (float)ch);
                    if (nd->kind == RATA_NODE_VIDEO_PROC)  refresh_video_node(st, target_idx);
                    else if (nd->kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(st, target_idx);
                    else rata_audio_sync(ws->audio);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_NODE_SR:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].sample_rate = (uint32_t)res.param;
                wchar_t msg[64];
                if (res.param == 0) swprintf(msg, 64, L"Node sample rate: engine rate");
                else                swprintf(msg, 64, L"Node sample rate: %d Hz", (int)res.param);
                set_toast(ws, msg, 1500);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_VENC_CODEC:
        case RATA_ACT_AENC_CODEC:
        case RATA_ACT_AENC_SR:
        case RATA_ACT_AENC_BITRATE:
        case RATA_ACT_AENC_BITS:
        case RATA_ACT_AENC_DITHER:
        case RATA_ACT_AENC_FLAC:
        case RATA_ACT_VENC_JPEG_SUB:
        case RATA_ACT_VENC_PROFILE:
        case RATA_ACT_VENC_BFRAMES:
        case RATA_ACT_VENC_ENGINE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing the format", 1800);
                    break;
                }
                switch (res.action) {
                case RATA_ACT_VENC_CODEC: {
                    nd->venc_codec = (RataVideoCodec)res.param;
                    char names[8][RATA_VIDEO_ENGINE_NAME];      /* a card that does not do this one: whichever does */
                    const int n = nd->venc_engine[0] && strcmp(nd->venc_engine, "software") != 0 && !rata_video_codec_is_avi(nd->venc_codec) && nd->venc_codec != RATA_VCODEC_GIF
                                ? rata_video_engine_list(rata_venc_list(nd), 0, names, 8) : -1;
                    bool found = n < 0;
                    for (int k = 0; k < n; ++k) found = found || strcmp(names[k], nd->venc_engine) == 0;
                    if (!found) nd->venc_engine[0] = '\0';
                    break;
                }
                case RATA_ACT_AENC_CODEC:
                    nd->aenc_codec = (RataAudioCodec)res.param;
                    /* Lossy formats only exist at 44.1/48 kHz; MP3 has no 96 kbps */
                    if ((nd->aenc_codec == RATA_ACODEC_AAC || nd->aenc_codec == RATA_ACODEC_MP3) &&
                        nd->aenc_sample_rate != 44100u) nd->aenc_sample_rate = 48000u;
                    if (nd->aenc_codec == RATA_ACODEC_AAC && nd->aenc_bitrate_kbps > 192u) nd->aenc_bitrate_kbps = 192u;
                    if (nd->aenc_codec == RATA_ACODEC_MP3 && nd->aenc_bitrate_kbps < 128u) nd->aenc_bitrate_kbps = 128u;
                    break;
                case RATA_ACT_AENC_SR:      nd->aenc_sample_rate  = (uint32_t)res.param; break;
                case RATA_ACT_AENC_BITRATE: nd->aenc_bitrate_kbps = (uint32_t)res.param; break;
                case RATA_ACT_AENC_DITHER:  if (res.param >= 0 && res.param < 3) nd->aenc_dither = (uint8_t)res.param; break;
                case RATA_ACT_AENC_FLAC:    if (res.param >= 0 && res.param <= 8) nd->aenc_flac_level = (uint8_t)res.param; break;
                case RATA_ACT_VENC_JPEG_SUB: if (res.param >= 0 && res.param < 3) nd->venc_jpeg_sub = (uint8_t)res.param; break;
                case RATA_ACT_VENC_PROFILE:  if (res.param >= 0 && res.param < 3) nd->venc_profile = (uint8_t)res.param; break;
                case RATA_ACT_VENC_BFRAMES:  if (res.param >= 0 && res.param <= 3) nd->venc_bframes = (uint8_t)res.param; break;
                case RATA_ACT_VENC_ENGINE: {
                    char names[8][RATA_VIDEO_ENGINE_NAME];
                    int  n = rata_video_engine_list(rata_venc_list(nd), 0, names, 8);
                    if (res.param == -1)                        nd->venc_engine[0] = '\0';
                    else if (res.param == -2)                   snprintf(nd->venc_engine, sizeof(nd->venc_engine), "software");
                    else if (res.param >= 0 && res.param < n)   snprintf(nd->venc_engine, sizeof(nd->venc_engine), "%s", names[res.param]);
                    break;
                }
                default:                    if (res.param >= 0 && res.param < 5) nd->aenc_fmt = (uint8_t)res.param; break;
                }
                rata_config_save(st);
            }
            break;
        case RATA_ACT_EXP_MODE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_EXPORT && res.param >= 0 && res.param < RATA_EXPORT_MODE_COUNT) {
                st->nodes[target_idx].exp_mode = (RataExportMode)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_EXP_TRACKS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_EXPORT && res.param >= 0 && res.param < RATA_TRACKS_COUNT) {
                st->nodes[target_idx].exp_tracks = (uint8_t)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_STR_SERVICE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_STREAM && res.param >= 0 && res.param < RATA_STREAM_SERVICE_COUNT) {
                st->nodes[target_idx].str_service = (RataStreamService)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SCR_CROP_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_SCREEN) {
                if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->nodes[target_idx].scr_crop_aspect = (RataScreenAspect)res.param;
                    apply_screen_crop_aspect(&st->nodes[target_idx]);
                    sync_screen_node_preview_and_layouts(st, target_idx);
                    rata_config_save(st);
                }
            }
            break;
        default:
            break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Sliders of the encoder inspectors (insp_drag_slider): 27 quality, 40 effort or colors, 41 sync offset */
void enc_slider_set(RataNode* nd, int id, float t, bool fine) {
    t = clampf_ui(t, 0.0f, 1.0f);
    if (id == 27) {
        uint8_t q = (uint8_t)(1 + lroundf(t * 99.0f));
        *rata_venc_quality(nd) = q;
    } else if (id == 40) {
        if (nd->venc_codec == RATA_VCODEC_GIF) nd->venc_gif_colors = (uint16_t)lroundf(powf(2.0f, 1.0f + 7.0f * t));
        else                                   nd->venc_speed = (uint8_t)lroundf(t * 100.0f);
    } else if (id == 41) {
        int ms = (int)lroundf(-1000.0f + t * 2000.0f);
        nd->aenc_offset_ms = (int16_t)((!fine && abs(ms) < 12) ? 0 : ms);
    }
}

/* Presses on the sliders, their numbers and the other settings of the encoders. True when used. */
bool handle_encoder_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataNode* nd = &ws->app->nodes[idx];
    struct { const RECT* track; int id; } sl[3] = {
        { &ws->ih.r_insp_venc_q, 27 }, { &ws->ih.r_insp_venc_speed, 40 }, { &ws->ih.r_insp_aenc_off, 41 }
    };
    struct { const RECT* r; int grp; } dd[3] = {
        { &ws->ih.r_insp_venc_prof, RATA_GRP_VENC_PROFILE }, { &ws->ih.r_insp_venc_bf, RATA_GRP_VENC_BFRAMES },
        { &ws->ih.r_insp_venc_engine, RATA_GRP_VENC_ENGINE }
    };
    const bool gif = nd->venc_codec == RATA_VCODEC_GIF;
    struct { const RECT* r; int id; const char* title; float v; int dec; } num[5] = {
        { &ws->ih.r_insp_venc_q_val, DSP_PARAM_VENC_QUALITY, "Quality (1..100)", (float)*rata_venc_quality(nd), 0 },
        { &ws->ih.r_insp_venc_max, DSP_PARAM_VENC_MAX, "Peak bitrate (0 = auto, Mbps)", (float)nd->venc_max_kbps * 0.001f, 1 },
        { &ws->ih.r_insp_venc_speed_val, gif ? DSP_PARAM_GIF_COLORS : DSP_PARAM_VENC_SPEED, gif ? "Colors in each picture (2..256)" : "Effort: 100 = best picture (0..100)",
          gif ? (float)nd->venc_gif_colors : (float)nd->venc_speed, 0 },
        { &ws->ih.r_insp_venc_key, DSP_PARAM_VENC_KEYINT, "Keyframe every (0 = auto, s)", (float)nd->venc_keyint_ds * 0.1f, 1 },
        { &ws->ih.r_insp_aenc_off_val, DSP_PARAM_AENC_OFFSET, "Sync offset (-1000..1000 ms)", (float)nd->aenc_offset_ms, 0 }
    };
    int slider = -1, menu = -1, number = -1, rc = -1, color = -1, fmt = -1, depth = -1;
    for (int k = 0; k < 3; ++k) {
        RECT hit = *sl[k].track;
        if (hit.right > hit.left) { InflateRect(&hit, 0, 5); if (PtInRect(&hit, pt)) slider = k; }
        if (PtInRect(dd[k].r, pt)) menu = k;
    }
    for (int k = 0; k < 5; ++k) if (PtInRect(num[k].r, pt)) number = k;
    for (int k = 0; k < RATA_VENC_RC_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_venc_rc[k], pt)) rc = k;
    for (int k = 0; k < 4; ++k) if (PtInRect(&ws->ih.r_insp_venc_color[k], pt)) color = k;
    for (int k = 0; k < RATA_IMAGE_FORMAT_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_img_fmt[k], pt)) fmt = k;
    for (int k = 0; k < RATA_IMAGE_DEPTH_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_img_depth[k], pt)) depth = k;
    if (slider < 0 && menu < 0 && number < 0 && rc < 0 && color < 0 && fmt < 0 && depth < 0) return false;

    if (node_is_recording(ws->app, idx)) {
        set_toast(ws, L"Stop recording before changing the format", 1800);
    } else if (slider >= 0) {
        RECT tr = *sl[slider].track;
        ws->insp_drag_slider = sl[slider].id;
        enc_slider_set(nd, sl[slider].id, (float)(pt.x - tr.left) / (float)(tr.right - tr.left), false);
        SetCapture(hwnd);
    } else if (menu >= 0) {
        char names[1][RATA_VIDEO_ENGINE_NAME];
        if (dd[menu].grp == RATA_GRP_VENC_ENGINE && rata_video_engine_list(RATA_VIDEO_LIST_H264, 0, names, 1) < 0)
            set_toast(ws, L"Still looking for the encoders of this computer", 1600);
        else
            rata_menu_open_node_dropdown(&ws->menu, dd[menu].grp, idx, *dd[menu].r, ws->w, ws->h, ws->app);
    } else if (number >= 0) {
        open_dsp_modal(ws, idx, num[number].id, num[number].title, num[number].v, num[number].dec);
    } else if (color >= 0 || fmt >= 0 || depth >= 0) {
        if (color >= 0) nd->venc_color = (uint8_t)color;
        if (fmt >= 0)   nd->img_fmt = (uint8_t)fmt;
        if (depth >= 0) nd->img_depth = (uint8_t)depth;
        refresh_video_node(ws->app, idx);
        rata_config_save(ws->app);
    } else {
        if (gif) nd->venc_gif_dither = (uint8_t)rc;
        else     nd->venc_rc = (uint8_t)rc;
        rata_config_save(ws->app);
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void open_export_name_modal(RataWinState* ws, int exp_node, int section, const char* cur) {
    ws->modal_node_idx = exp_node;
    ws->modal_param_id = section;   /* -1 = single file */
    snprintf(ws->modal_title, sizeof(ws->modal_title), "%s",
             section < 0 ? "Single file name: {date} {time} {take} {node}" : "File name: {date} {time} {take} {node}");
    open_modal(ws, MODAL_EXPORT_NAME, -1, cur);
}

static void open_folder_in_shell(HWND hwnd, const wchar_t* dir) {
    wchar_t full[260];
    if (dir && dir[0]) { wcsncpy(full, dir, 259); full[259] = L'\0'; }
    else rata_screen_default_save_dir(full, 260);
    CreateDirectoryW(full, NULL);
    ShellExecuteW(hwnd, L"open", full, NULL, NULL, SW_SHOWNORMAL);
}
enum { DO_REC, DO_PAUSE, DO_LIVE };

void node_do_here(RataWinState* ws, ShareDo d, char* said, size_t cap) {
    RataAppState* st = ws->app;
    const int idx = d.node;
    char msg[160] = "";
    said[0] = '\0';
    if (idx >= RATA_MAX_NODES || !st->nodes[idx].used || st->nodes[idx].kind != (d.what == DO_LIVE ? RATA_NODE_STREAM : RATA_NODE_EXPORT)) return;
    if (d.what == DO_LIVE) {
        if (rata_stream_is_live(idx) == (d.on != 0)) return;
        if (!d.on) { rata_stream_stop(idx); snprintf(said, cap, "Stream ended"); return; }
        const RataNode* nd = &st->nodes[idx];
        if (ws->share && !rata_share_is_host(ws->share) && nd->str_rtmp && strcmp(nd->str_key, RATA_SHARE_KEY_MASK) == 0) {
            rata_share_send(ws->share, 0, SHARE_M_KEY_ASK, &d, sizeof(d), false);       /* it goes on when it comes */
            return;
        }
        if (rata_stream_start(idx, st, msg, sizeof(msg))) snprintf(said, cap, "Live");
        else snprintf(said, cap, "%s", msg[0] ? msg : "Cannot go live");
        return;
    }
    RataExportStatus es;
    rata_export_get_status(idx, &es);
    if (d.what == DO_PAUSE) {
        if (!es.recording || es.paused == (d.on != 0)) return;
        rata_export_pause(idx, d.on != 0);
        snprintf(said, cap, d.on ? "Recording paused" : "Recording goes on");
    } else if (es.finishing) {
        snprintf(said, cap, "Still saving the previous files");
    } else if (es.recording != (d.on != 0)) {
        if (!d.on) { rata_export_stop(idx); snprintf(said, cap, "Stopped \xC2\xB7 finishing files"); return; }
        rata_export_sync_sections(st, idx);
        if (rata_export_start(idx, st, msg, sizeof(msg))) snprintf(said, cap, rata_export_only_images(st, idx) ? "Saving the image" : "Recording started");
        else snprintf(said, cap, "%s", msg[0] ? msg : "Cannot start recording");
    }
}

static void node_do(RataWinState* ws, int idx, int what, bool on) {
    const ShareDo d = { (uint16_t)idx, (uint8_t)what, on };
    char said[200];
    int  who = -1;
    if (!rata_canvas_node_elsewhere(ws->app, &ws->app->nodes[idx], &who)) {
        node_do_here(ws, d, said, sizeof(said));
        if (said[0]) toast_utf8(ws, said, strncmp(said, "Cannot", 6) == 0 ? 2600 : 1800);
        return;
    }
    if (!ws->share || who < 0) { set_toast(ws, L"Its computer is not here now", 2400); return; }
    rata_share_tell(ws->share);                    /* with the settings it has now */
    rata_share_send(ws->share, who, SHARE_M_DO, &d, sizeof(d), false);
}

/* A folder for the files: one of here is chosen, one of another computer written */
static bool export_dir_write(RataWinState* ws, int idx, int section, const wchar_t* now) {
    int  who;
    char u8[256];
    if (!rata_canvas_node_elsewhere(ws->app, &ws->app->nodes[idx], &who)) return false;
    if (WideCharToMultiByte(CP_UTF8, 0, now, -1, u8, (int)sizeof(u8), NULL, NULL) <= 0) u8[0] = '\0';
    ws->modal_node_idx = idx;
    ws->modal_param_id = section;
    const RataPerson* p = rata_share_person(ws->share, who);
    snprintf(ws->modal_title, sizeof(ws->modal_title), "Folder on %.32s's computer", p ? p->name : "its");
    open_modal(ws, MODAL_EXPORT_DIR, -1, u8);
    return true;
}

/* Export node inspector clicks: Record/Stop, mode, folders and file names */
void handle_export_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataAppState* st = ws->app;
    RataNode* nd = &st->nodes[idx];
    RataExportStatus es;
    rata_export_get_status(idx, &es);

    if (PtInRect(&ws->ih.r_insp_exp_rec, pt)) {
        node_do(ws, idx, DO_REC, !es.recording);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_exp_pause, pt)) {
        node_do(ws, idx, DO_PAUSE, !es.paused);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_exp_open, pt)) {
        open_folder_in_shell(hwnd, nd->exp_dir);
        return;
    }
    bool hit_any = PtInRect(&ws->ih.r_insp_exp_mode, pt) || PtInRect(&ws->ih.r_insp_exp_same, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_dir, pt) || PtInRect(&ws->ih.r_insp_exp_mix_name, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_tracks, pt) || PtInRect(&ws->ih.r_insp_exp_split_min, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_split_mb, pt);
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
        hit_any = hit_any || PtInRect(&ws->ih.r_insp_exp_sec_dir[i], pt) || PtInRect(&ws->ih.r_insp_exp_sec_name[i], pt);
    }
    if (!hit_any) return;
    if (es.recording || es.finishing) {
        set_toast(ws, L"Stop recording before changing export settings", 1800);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }

    if (PtInRect(&ws->ih.r_insp_exp_mode, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_EXP_MODE, idx, ws->ih.r_insp_exp_mode, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_exp_tracks, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_EXP_TRACKS, idx, ws->ih.r_insp_exp_tracks, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_exp_split_min, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_EXP_SPLIT_MIN, "New file every (0 = off, min)", (float)nd->exp_split_min, 0);
    } else if (PtInRect(&ws->ih.r_insp_exp_split_mb, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_EXP_SPLIT_MB, "New file at about (0 = off, GB)", (float)nd->exp_split_mb * 0.001f, 2);
    } else if (PtInRect(&ws->ih.r_insp_exp_same, pt)) {
        nd->exp_same_dir = !nd->exp_same_dir;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_exp_dir, pt)) {
        wchar_t sel[260] = L"";
        if (nd->exp_dir[0]) wcsncpy(sel, nd->exp_dir, 259);
        if (!export_dir_write(ws, idx, -1, nd->exp_dir) && pick_folder_dialog(hwnd, sel, 260) && sel[0]) {
            wcsncpy(nd->exp_dir, sel, 259);
            nd->exp_dir[259] = L'\0';
            rata_config_save(st);
        }
    } else if (PtInRect(&ws->ih.r_insp_exp_mix_name, pt)) {
        open_export_name_modal(ws, idx, -1, nd->exp_mix_name);
    } else {
        for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
            RataExportFile* ef = &nd->exp_files[i];
            if (PtInRect(&ws->ih.r_insp_exp_sec_dir[i], pt)) {
                wchar_t sel[260] = L"";
                wcsncpy(sel, rata_text_w_get(ef->dir), 259);
                if (!export_dir_write(ws, idx, i, sel) && pick_folder_dialog(hwnd, sel, 260) && sel[0]) {
                    ef->dir = rata_text_w(sel);
                    rata_config_save(st);
                }
                break;
            }
            if (PtInRect(&ws->ih.r_insp_exp_sec_name[i], pt)) {
                open_export_name_modal(ws, idx, i, rata_text_get(ef->name));
                break;
            }
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
}
/* Stream node inspector clicks */
void handle_stream_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataAppState* st = ws->app;
    RataNode* nd = &st->nodes[idx];
    bool live = rata_stream_is_live(idx);

    if (PtInRect(&ws->ih.r_insp_str_go, pt)) {
        node_do(ws, idx, DO_LIVE, !live);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_str_install, pt)) {
        bool reg = nd->str_cam_reg == RATA_VCAM_REGISTERED;
        if (live && reg) {
            set_toast(ws, L"End the stream before unregistering its camera", 1800);
        } else {
            if (!nd->str_cam_id && st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
            bool ok = rata_stream_cam_register(hwnd, st, &idx, 1, reg);
            if (reg) set_toast(ws, ok ? L"Camera unregistered (the node stays)" : L"Could not unregister the camera (permission declined?)", 2400);
            else     set_toast(ws, ok ? L"Camera registered" : L"Camera not registered (permission declined?)", 2400);
            rata_config_save(st);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    bool hit_any = PtInRect(&ws->ih.r_insp_str_vcam, pt) || PtInRect(&ws->ih.r_insp_str_rtmp, pt) ||
                   PtInRect(&ws->ih.r_insp_str_service, pt) || PtInRect(&ws->ih.r_insp_str_server, pt) ||
                   PtInRect(&ws->ih.r_insp_str_key, pt) || PtInRect(&ws->ih.r_insp_str_dyn, pt) ||
                   PtInRect(&ws->ih.r_insp_str_min, pt);
    if (!hit_any) return;
    if (live) {
        set_toast(ws, L"End the stream before changing its settings", 1800);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_str_vcam, pt)) {
        nd->str_vcam = !nd->str_vcam;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_rtmp, pt)) {
        nd->str_rtmp = !nd->str_rtmp;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_service, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_STR_SERVICE, idx, ws->ih.r_insp_str_service, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_str_server, pt)) {
        ws->modal_node_idx = idx;
        snprintf(ws->modal_title, sizeof(ws->modal_title), "Server URL (rtmp:// or rtmps://)");
        open_modal(ws, MODAL_STREAM_SERVER, -1, nd->str_server);
    } else if (PtInRect(&ws->ih.r_insp_str_key, pt)) {
        ws->modal_node_idx = idx;
        snprintf(ws->modal_title, sizeof(ws->modal_title), "Stream key (Ctrl+V to paste)");
        open_modal(ws, MODAL_STREAM_KEY, -1, nd->str_key);
    } else if (PtInRect(&ws->ih.r_insp_str_dyn, pt)) {
        nd->str_dyn = !nd->str_dyn;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_min, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_STR_MIN, "Lowest bitrate (0 = auto, Mbps)", (float)nd->str_min_kbps * 0.001f, 1);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}
