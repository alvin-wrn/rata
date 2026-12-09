/* The Video Encoder frame producer: one thread per encoder builds its frames (on the GPU when it can), and the
   cores that turn them into files and streams. */
#include "video/rata_screen_int.h"

/* The node whose pictures and numbers an encoder shows */
int venc_lead(int enc_node) {
    LONG l = enc_node >= 0 && enc_node < RATA_MAX_NODES ? InterlockedCompareExchange(&g_venc_lead[enc_node], 0, 0) : 0;
    return l > 0 ? (int)l - 1 : enc_node;
}

/* Takes s out of r; the encoders left are told when the one r was named after has gone. Both under g_vencs_lock. */
static void core_leave(VencCore* r, const RataVencRun* s) {
    AcquireSRWLockExclusive(&r->subs_lock);
    for (int i = 0; i < r->nsubs; i++) {
        if (r->subs[i] != s) continue;
        memmove(&r->subs[i], &r->subs[i + 1], (size_t)(r->nsubs - i - 1) * sizeof(r->subs[0]));
        r->nsubs--;
        break;
    }
    ReleaseSRWLockExclusive(&r->subs_lock);
    bool node = false, lead = false;
    for (int i = 0; i < r->nsubs; i++) {
        if (r->subs[i]->from == r) continue;                        /* on its way to another */
        node = node || r->subs[i]->enc_node == s->enc_node;
        lead = lead || r->subs[i]->enc_node == r->enc_node;
    }
    if (!node && g_vencs[s->enc_node] == r) venc_point(s->enc_node, NULL);
    if (lead) return;
    for (int i = 0; i < r->nsubs; i++) {
        if (r->subs[i]->from == r) continue;
        InterlockedExchange(&r->enc_node, r->subs[i]->enc_node);
        break;
    }
    for (int i = 0; i < r->nsubs; i++) if (g_vencs[r->subs[i]->enc_node] == r) venc_point(r->subs[i]->enc_node, r);
}

/* A core with its first frame: from here on its subscribers get theirs from it. False: not now. */
static bool core_take(VencCore* r) {
    if (!InterlockedCompareExchange(&r->takes, 0, 0)) return true;
    if (!TryAcquireSRWLockExclusive(&g_vencs_lock)) return false;   /* somebody starts or stops: the next frame */
    for (int i = 0; i < r->nsubs; i++) {
        VencCore* old = r->subs[i]->from;
        if (!old) continue;
        r->subs[i]->from = NULL;
        core_leave(old, r->subs[i]);
        if (old->nsubs > 0) continue;
        InterlockedExchange(&old->stop, 1);
        old->next_dead = g_vencs_dead;
        g_vencs_dead   = old;
    }
    InterlockedExchange(&r->takes, 0);
    ReleaseSRWLockExclusive(&g_vencs_lock);
    return true;
}

/* Formats the subscribers want (RATA_GPU_OUT_*) */
static unsigned core_formats(VencCore* r) {
    unsigned f = 0u;
    AcquireSRWLockShared(&r->subs_lock);
    for (int i = 0; i < r->nsubs; i++) f |= 1u << r->subs[i]->pix;          /* RATA_GPU_OUT_* in the order of RataVencPix */
    ReleaseSRWLockShared(&r->subs_lock);
    return f ? f : RATA_GPU_OUT_NV12;
}

/* Hands a frame to every subscriber of its format, with times relative to each one's own start */
static void core_dispatch(VencCore* r, IMFMediaBuffer* buf, RataVencPix pix, LONGLONG pts, LONGLONG now) {
    if (!core_take(r)) return;
    AcquireSRWLockShared(&r->subs_lock);
    for (int i = 0; i < r->nsubs; i++) {
        RataVencRun* s = r->subs[i];
        LONGLONG d = ((r->t0_qpc - s->t0_qpc) * 10000000LL) / r->freq;
        if (s->pix != pix || pts + d < 0 || pts + d <= s->last_pts) continue;      /* on screen before that one started, or had from another core */
        s->last_pts = pts + d;
        s->fn(s->user, buf, pts + d, now + d);
    }
    ReleaseSRWLockShared(&r->subs_lock);
}

/* The GPU failed mid-recording: release it and render this frame on the CPU */
static RataGpu* venc_drop_gpu(VencCore* r, RataGpu* gpu, DibSurf* frame, const RataVideoJob* job,
                              RataScreenCap* caps, bool* io_on_cpu) {
    rata_gpu_destroy(gpu);
    InterlockedExchange(&r->gpu, 0);
    render_job(frame, NULL, job, caps);
    *io_on_cpu = true;
    return NULL;
}

/* Frame buffers go round: one is free again when only the pool still holds it. Allocating (and
   page-faulting) 3 to 33 MB for every frame costs more than converting it. */
#define VENC_POOL 12
typedef struct BufPool {
    IMFMediaBuffer* b[VENC_POOL];
    DWORD           size;
} BufPool;

/* A buffer of p->size bytes with its own reference for the caller */
static IMFMediaBuffer* pool_get(BufPool* p) {
    IMFMediaBuffer* b = NULL;
    for (int i = 0; i < VENC_POOL; i++) {
        if (!p->b[i]) {
            if (FAILED(MFCreateMemoryBuffer(p->size, &p->b[i]))) { p->b[i] = NULL; return NULL; }
            IMFMediaBuffer_AddRef(p->b[i]);
            return p->b[i];
        }
        IMFMediaBuffer_AddRef(p->b[i]);
        if (IMFMediaBuffer_Release(p->b[i]) == 1u) {
            IMFMediaBuffer_AddRef(p->b[i]);
            return p->b[i];
        }
    }
    return SUCCEEDED(MFCreateMemoryBuffer(p->size, &b)) ? b : NULL;   /* a slow consumer holds them all */
}

static void pool_free(BufPool* p) {
    for (int i = 0; i < VENC_POOL; i++) if (p->b[i]) IMFMediaBuffer_Release(p->b[i]);
    memset(p->b, 0, sizeof(p->b));
}

/* Buffers of one frame in the formats somebody wants, by RataVencPix */
typedef struct FrameOut {
    IMFMediaBuffer* buf[RATA_VENC_PIXES];
    BYTE*           ptr[RATA_VENC_PIXES];
} FrameOut;

static void frame_out_open(FrameOut* f, BufPool pool[RATA_VENC_PIXES], unsigned formats) {
    memset(f, 0, sizeof(*f));
    for (int i = 0; i < RATA_VENC_PIXES; i++) {
        if (!(formats & 1u << i)) continue;
        f->buf[i] = pool_get(&pool[i]);
        if (f->buf[i] && FAILED(IMFMediaBuffer_Lock(f->buf[i], &f->ptr[i], NULL, NULL))) {
            IMFMediaBuffer_Release(f->buf[i]);
            f->buf[i] = NULL;
            f->ptr[i] = NULL;
        }
    }
}

/* Delivers the formats in `got` and lets go of the buffers */
static void frame_out_close(VencCore* r, FrameOut* f, const BufPool pool[RATA_VENC_PIXES], unsigned got, LONGLONG pts, LONGLONG now) {
    for (int i = 0; i < RATA_VENC_PIXES; i++) {
        if (!f->buf[i]) continue;
        IMFMediaBuffer_Unlock(f->buf[i]);
        if (got & 1u << i) {
            IMFMediaBuffer_SetCurrentLength(f->buf[i], pool[i].size);
            core_dispatch(r, f->buf[i], (RataVencPix)i, pts, now);
        }
        IMFMediaBuffer_Release(f->buf[i]);
    }
}

/* Hands the oldest frame queued on the GPU to the subscribers; false when the GPU failed */
static bool venc_emit_queued(VencCore* r, RataGpu* gpu, BufPool pool[RATA_VENC_PIXES], unsigned formats, LONGLONG pts, LONGLONG now) {
    FrameOut f;
    unsigned got = 0u;
    frame_out_open(&f, pool, formats);
    bool ok = rata_gpu_fetch(gpu, f.ptr, &got);
    frame_out_close(r, &f, pool, ok ? got : 0u, pts, now);
    return ok;
}

static RataGpu* venc_gpu(int w, int h, RataVencColor color) {
    RataGpu* g = rata_gpu_create(w, h);
    if (!g || color == RATA_VCOLOR_SDR || rata_gpu_set_depth(g, color == RATA_VCOLOR_SDR10 ? RATA_GPU_DEEP : RATA_GPU_HDR, color == RATA_VCOLOR_HLG)) return g;
    rata_gpu_destroy(g);
    return NULL;
}

/* A frame made on the CPU, in the formats of more than 8 bits: with the right colours, but nothing in it is brighter than white */
static void cpu_deep(const uint8_t* bgra, int w, int h, RataVencColor color, RataHdrTab* tab, BYTE* p010, BYTE* f16) {
    const bool hdr = color >= RATA_VCOLOR_PQ;
    if (p010 && (!hdr || rata_hdr_tab(tab, color == RATA_VCOLOR_HLG ? RATA_HDR_MAP_TO_HLG : RATA_HDR_MAP_TO_PQ)))
        rata_hdr_bgra_p010(hdr ? tab : NULL, bgra, w, h, (uint16_t*)(void*)p010);
    if (f16) rata_hdr_bgra_f16(bgra, w, h, hdr, (uint16_t*)(void*)f16);
}

/* A new GPU compositor after the last one was lost, made on a helper thread: creating a device
   takes longer than a frame */
typedef struct GpuRemake {
    HANDLE    thread;
    RataGpu*  g;
    int       w, h;
    RataVencColor color;
    bool      wanted;
    ULONGLONG next_ms;
    DWORD     wait_ms;
} GpuRemake;

static DWORD WINAPI gpu_remake_proc(LPVOID p) {
    GpuRemake* m = (GpuRemake*)p;
    m->g = venc_gpu(m->w, m->h, m->color);
    return 0;
}

static void gpu_remake_want(GpuRemake* m) {
    m->wanted  = true;
    m->wait_ms = m->wait_ms ? (m->wait_ms < 15000u ? m->wait_ms * 2u : 30000u) : 2000u;
    m->next_ms = GetTickCount64() + m->wait_ms;
}

/* The new compositor once it is ready, else NULL */
static RataGpu* gpu_remake_poll(GpuRemake* m) {
    if (!m->wanted) return NULL;
    if (!m->thread) {
        if (GetTickCount64() >= m->next_ms) m->thread = CreateThread(NULL, 0, gpu_remake_proc, m, 0, NULL);
        return NULL;
    }
    if (WaitForSingleObject(m->thread, 0) != WAIT_OBJECT_0) return NULL;
    CloseHandle(m->thread);
    m->thread = NULL;
    RataGpu* g = m->g;
    m->g = NULL;
    if (g) m->wanted = false;
    else   gpu_remake_want(m);
    return g;
}

static void gpu_remake_end(GpuRemake* m) {
    if (!m->thread) return;
    WaitForSingleObject(m->thread, INFINITE);
    CloseHandle(m->thread);
    rata_gpu_destroy(m->g);
}

static DWORD WINAPI venc_thread(LPVOID param) {
    VencCore* r = (VencCore*)param;
    enable_thread_per_monitor_dpi();
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);

    /* Scheduled as a capture task, below the audio engine: a busy machine must not cost frames */
    DWORD  mm_idx = 0;
    HANDLE mm = AvSetMmThreadCharacteristicsW(L"Capture", &mm_idx);
    bool period_set = (timeBeginPeriod(1) == TIMERR_NOERROR);
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    RataScreenCap* caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) { caps[k].use_async_win = true; caps[k].hdr = r->color >= RATA_VCOLOR_PQ; }
    }
    RataVideoJob* job = (RataVideoJob*)calloc(1, sizeof(RataVideoJob));
    ViewFpsMeter* meters = (ViewFpsMeter*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(ViewFpsMeter));
    DibSurf frame = {0};
    dib_ensure(&frame, (int)r->w, (int)r->h);
    BufPool pool[RATA_VENC_PIXES];
    memset(pool, 0, sizeof(pool));
    pool[RATA_VENC_NV12].size = r->w * r->h * 3u / 2u;
    pool[RATA_VENC_BGRA].size = r->w * r->h * 4u;
    pool[RATA_VENC_P010].size = r->w * r->h * 3u;
    pool[RATA_VENC_F16].size  = r->w * r->h * 8u;
    RataHdrTab tab;
    memset(&tab, 0, sizeof(tab));
    /* GPU composition when a D3D11 device is available, the CPU path otherwise or as soon
       as the GPU fails (device removed, driver update) */
    RataGpu* gpu = venc_gpu((int)r->w, (int)r->h, r->color);
    InterlockedExchange(&r->gpu, gpu ? 1 : 0);
    GpuRemake remake;
    memset(&remake, 0, sizeof(remake));
    remake.w = (int)r->w;
    remake.h = (int)r->h;
    remake.color = r->color;
    bool had_gpu = gpu != NULL;
    bool frame_on_cpu = false; /* frame.px holds this frame (CPU render or BGRA readback) */

    /* Frame i belongs at i * sec / num (100 ns units): exact for 29.97 and the like, and nothing
       adds up over hours */
    const LONGLONG num = (LONGLONG)r->fps_num, sec = 10000000LL * (LONGLONG)r->fps_den;
    const LONGLONG frame_dur_hns = sec / num;
    static const LONGLONG kKeepAliveHns = 2500000LL;
    uint64_t frame_idx     = 0;
    DWORD    last_pv_ms    = 0;
    LONG     snap_async[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_sync[RATA_MAX_LAYOUT_LAYERS];
    LONG     snap_shown[RATA_MAX_LAYOUT_LAYERS];
    LONGLONG last_emit_hns = -1;
    LONGLONG last_emit_pts = -1;
    POINT    last_cursor   = { -1000000, -1000000 };
    struct { unsigned fmt; LONGLONG pts, now; } queued[2];   /* frames in the GPU readback slots, oldest first */
    memset(queued, 0, sizeof(queued));
    uint64_t win_frames    = 0;
    LONGLONG win_start_hns = 0;
    /* Pictures reach this thread after they were on screen, so a frame is built a little after its own time, always by
       as many frames: one for monitors (their copy lands a pass later), more when a camera is slower. Frame i is built at
       i and belongs at i - lag */
    LONGLONG lag           = 0;
    bool     lag_set       = false;
    bool     started       = false;       /* a capture takes a moment to open: no black frames before its first picture */
    LONG     job_gen       = 0;
    FadeState fade;
    memset(&fade, 0, sizeof(fade));

#define VENC_NOW_HNS() ((qpc_now() - r->t0_qpc) * 10000000LL / r->freq)

    while (caps && job && frame.px && !InterlockedCompareExchange(&r->stop, 0, 0)) {
        LONGLONG elapsed_hns = VENC_NOW_HNS();
        LONGLONG next_hns    = ((LONGLONG)frame_idx * sec) / num;
        if (elapsed_hns < next_hns) {
            LONGLONG wait_hns = next_hns - elapsed_hns;
            if (wait_hns > 5000LL && timer) {
                LARGE_INTEGER due;
                due.QuadPart = -(wait_hns > 100000LL ? 100000LL : wait_hns);
                SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
                WaitForSingleObject(timer, 12);
                continue;
            }
            if (wait_hns > 10000LL) { Sleep(1); continue; }
        }

        /* Frames queued on earlier passes: usually the GPU has finished the last one by now. A
           late one waits for the next pass, so this thread only stalls when the GPU is two behind */
        while (gpu && rata_gpu_ready(gpu)) {
            bool sent = venc_emit_queued(r, gpu, pool, queued[0].fmt, queued[0].pts, queued[0].now);
            queued[0] = queued[1];
            if (sent) continue;
            rata_gpu_destroy(gpu);
            gpu = NULL;
            InterlockedExchange(&r->gpu, 0);
        }
        if (!gpu && had_gpu) {
            if (!remake.wanted) gpu_remake_want(&remake);
            gpu = gpu_remake_poll(&remake);
            if (gpu) InterlockedExchange(&r->gpu, 1);
        }

        if (InterlockedCompareExchange(&r->job_gen, 0, 0) != job_gen) {
            EnterCriticalSection(&r->lock);
            job_copy(job, &r->job);
            job_gen = r->job_gen;
            LeaveCriticalSection(&r->lock);
        }
        int n_layers = job->num_layers;
        if (caps) caps_follow(caps, job->layers, n_layers);

        for (int k = 0; k < n_layers; k++) {
            snap_async[k] = cap_async_frames(&caps[k]);
            snap_sync[k]  = caps[k].frames_sync;
            snap_shown[k] = caps[k].shown;
        }
        if (!lag_set) {
            int cams = 0, known = 0;
            LONGLONG slow = 0;
            for (int k = 0; k < n_layers; k++) {
                if (!comes_in(job->layers[k].dev_id)) continue;
                cams++;
                const AsyncSrc* a = caps[k].cam;
                if (!a || a->lag_n < 20) continue;
                known++;
                if (a->lag_us * 10LL > slow) slow = a->lag_us * 10LL;
            }
            if (cams > 0 && known == cams) {
                if (slow > VENC_LAG_MAX) slow = VENC_LAG_MAX;
                lag = (slow * num + sec / 2) / sec;
                lag_set = true;
            }
        }
        bool     locked = InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0;
        LONGLONG at_hns = VENC_NOW_HNS();                      /* time on screen this frame shows */
        if (locked) at_hns = ((LONGLONG)frame_idx - lag) * sec / num;
        for (int k = 0; k < n_layers; k++) {
            caps[k].want = r->t0_qpc + (LONG64)((double)at_hns * ((double)r->freq / 1e7));
            caps[k].step = (LONG64)((double)frame_dur_hns * ((double)r->freq / 1e7));
        }
        fade_begin(&fade, job, &frame, gpu, frame_idx > 0);
        render_job(&frame, gpu, job, caps);
        bool fading = fade_apply(&fade, &frame, gpu);
        frame_on_cpu = (gpu == NULL);
        if (gpu && !rata_gpu_ok(gpu)) gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
        if (meters) view_fps_update(meters, job->layers, n_layers, caps, r->raw ? -1 : (int)InterlockedCompareExchange(&r->enc_node, 0, 0));

        DWORD now_ms = GetTickCount();
        if (!r->raw && venc_lead((int)InterlockedCompareExchange(&g_pv.target_node, 0, 0)) == (int)InterlockedCompareExchange(&r->enc_node, 0, 0) &&
            (uint32_t)(now_ms - last_pv_ms) >= 50u) {
            last_pv_ms = now_ms;
            if (!frame_on_cpu && gpu) {
                if (rata_gpu_read_bgra(gpu, frame.px)) frame_on_cpu = true;
                else gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
            }
            publish_preview_from_bgra(frame.px, (int)r->w, (int)r->h);
        }

        LONGLONG now_hns = VENC_NOW_HNS();
        LONGLONG pts     = now_hns;
        bool     emit    = true;
        if (locked) {
            pts  = at_hns;
            emit = pts >= 0 && pts > last_emit_pts;   /* not after the lag grew, or FPS Lock was just switched on */
        } else {
            bool   changed    = fading;   /* a crossfade changes every frame */
            bool   want_cur   = false;
            LONG64 newest_qpc = 0;
            for (int k = 0; k < n_layers; k++) {
                if (caps[k].drawn) {
                    if (snap_async[k] != caps[k].seen_async || caps[k].frames_sync != snap_sync[k] || caps[k].shown != snap_shown[k]) {
                        changed = true;
                        LONG64 q = cap_last_frame_qpc(&caps[k]);
                        if (q > newest_qpc) newest_qpc = q;
                    }
                    if (job->layers[k].cursor && !comes_in(job->layers[k].dev_id) && !rata_screen_is_drawn(job->layers[k].dev_id)) want_cur = true;
                }
                caps[k].seen_async = snap_async[k];
            }
            if (want_cur) {
                POINT cp;
                if (GetCursorPos(&cp) && (cp.x != last_cursor.x || cp.y != last_cursor.y)) {
                    last_cursor = cp;
                    changed     = true;
                    newest_qpc  = 0;
                }
            }
            if (!changed && last_emit_hns >= 0 && now_hns - last_emit_hns < kKeepAliveHns) {
                emit = false;
            } else if (changed && newest_qpc > 0) {
                LONGLONG src_hns = ((newest_qpc - r->t0_qpc) * 10000000LL) / r->freq;
                if (src_hns >= 0 && src_hns <= now_hns + frame_dur_hns && src_hns > now_hns - VENC_LAG_MAX) pts = src_hns;
            }
            if (emit && last_emit_pts >= 0 && pts < last_emit_pts + frame_dur_hns / 2) {
                pts = last_emit_pts + frame_dur_hns / 2;
                if (pts > now_hns) pts = now_hns;
            }
        }

        if (!started) {
            started = true;
            for (int k = 0; k < n_layers && now_hns < 20000000LL; k++) {
                if (now_hns < 6000000LL && caps[k].wgc[0] && caps[k].wgc_seq == 0) started = false;
                if ((caps[k].cam || caps[k].win) && !snap_async[k]) started = false;      /* a camera or a file takes longer; this frame has none of it */
            }
            if (!started) emit = false;
        }
        if (emit && SUCCEEDED(hr_mf)) {
            unsigned fmts = core_formats(r);
            if (gpu) {
                /* Queued now, handed over on the next pass (see venc_emit_queued) */
                int q = rata_gpu_pending(gpu) ? 1 : 0;
                if (rata_gpu_submit(gpu, fmts)) {
                    queued[q].fmt = fmts;
                    queued[q].pts = pts;
                    queued[q].now = now_hns;
                } else {
                    gpu = venc_drop_gpu(r, gpu, &frame, job, caps, &frame_on_cpu);
                }
            }
            if (!gpu) {
                FrameOut f;
                frame_out_open(&f, pool, fmts);
                if (f.ptr[RATA_VENC_NV12]) bgra_to_nv12_bt709(frame.px, (int)r->w, (int)r->h, f.ptr[RATA_VENC_NV12]);
                cpu_deep(frame.px, (int)r->w, (int)r->h, r->color, &tab, f.ptr[RATA_VENC_P010], f.ptr[RATA_VENC_F16]);
                if (f.ptr[RATA_VENC_BGRA]) {
                    const uint32_t* s = (const uint32_t*)(const void*)frame.px;
                    uint32_t* d = (uint32_t*)(void*)f.ptr[RATA_VENC_BGRA];
                    for (size_t i = 0, n = (size_t)r->w * (size_t)r->h; i < n; i++) d[i] = s[i] | 0xFF000000u;
                }
                frame_out_close(r, &f, pool, fmts, pts, now_hns);
            }
            last_emit_hns = now_hns;
            last_emit_pts = pts;
            win_frames++;
            if (win_start_hns == 0) {
                win_start_hns = now_hns;
            } else if (now_hns - win_start_hns >= 5000000LL) {
                double dt_s = (double)(now_hns - win_start_hns) / 10000000.0;
                InterlockedExchange(&r->actual_fps, (LONG)llround((double)win_frames / dt_s));
                win_frames    = 0;
                win_start_hns = now_hns;
            }
        }

        frame_idx++;
        LONGLONG after_hns   = VENC_NOW_HNS();
        LONGLONG target_next = ((LONGLONG)frame_idx * sec) / num;
        if (after_hns > target_next + frame_dur_hns * 2LL) {
            frame_idx = (uint64_t)((after_hns * num) / sec) + 1ULL;
        }
    }
#undef VENC_NOW_HNS

    /* The last frames are still queued: deliver them before the writer is told to stop */
    for (int i = 0; i < 2 && gpu && rata_gpu_pending(gpu) && SUCCEEDED(hr_mf); i++) {
        if (!venc_emit_queued(r, gpu, pool, queued[i].fmt, queued[i].pts, queued[i].now)) break;
    }
    gpu_remake_end(&remake);
    for (int i = 0; i < RATA_VENC_PIXES; i++) pool_free(&pool[i]);
    rata_hdr_tab_free(&tab);

    if (timer) CloseHandle(timer);
    if (period_set) timeEndPeriod(1);
    if (mm) AvRevertMmThreadCharacteristics(mm);
    rata_gpu_destroy(gpu);
    fx_thread_cleanup();
    fade_free(&fade);
    if (caps) {
        for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&caps[k]);
        free(caps);
    }
    dib_free(&frame);
    free(job);
    free(meters);
    if (SUCCEEDED(hr_mf)) MFShutdown();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

static void venc_build_job(const VencCore* r, int enc_node, const RataAppState* st, RataVideoJob* job) {
    if (r->raw) {
        RataLayoutLayer* l = &job->layers[0];
        job_clear(job);
        job->post_w = job->post_h = 1.0f;
        memset(l, 0, offsetof(RataLayoutLayer, fx));
        fill_layer_source_props(l, &st->nodes[enc_node]);
        l->crop_x = l->crop_y = 0.0f;
        l->crop_w = l->crop_h = 1.0f;
        l->orient_q = 0u;
        l->flip_h = l->flip_v = false;
        l->level  = 0.0f;
        l->aspect = RATA_ASP_FREE;
        l->fit    = RATA_SCR_FIT;
        l->w = l->h = 1.0f;
        job->num_layers = 1;
        return;
    }
    if (!rata_screen_build_job(st, enc_node, r->w, r->h, st->nodes[enc_node].scr_fit, job)) {
        job_clear(job); /* No source connected: black frames */
    }
}

RataVencColor rata_venc_color(const RataNode* nd) {
    if (nd->kind == RATA_NODE_IMAGE_ENC) {
        const RataImageDepth d = rata_image_depth(nd);
        return d == RATA_IMAGE_HDR ? RATA_VCOLOR_PQ : d == RATA_IMAGE_16 ? RATA_VCOLOR_SDR10 : RATA_VCOLOR_SDR;
    }
    return nd->kind == RATA_NODE_VIDEO_ENC && (nd->venc_codec == RATA_VCODEC_HEVC || nd->venc_codec == RATA_VCODEC_AV1 || nd->venc_codec == RATA_VCODEC_AV2) && nd->venc_color < RATA_VCOLOR_COUNT ? (RataVencColor)nd->venc_color : RATA_VCOLOR_SDR;
}

void rata_venc_size(const RataAppState* st, int enc_node, uint32_t* out_w, uint32_t* out_h) {
    const RataNode* nd = &st->nodes[enc_node];
    if (nd->kind != RATA_NODE_IMAGE_ENC) { rata_screen_resolve_dims(nd, out_w, out_h); return; }
    uint32_t  sw = 1920u, sh = 1080u;                            /* as large as what comes in, or shaped like it */
    const int src = rata_graph_video_input(st, enc_node), root = src >= 0 ? rata_graph_video_upstream(st, src, NULL, 0, NULL) : -1;
    if (root >= 0) rata_screen_resolve_dims(&st->nodes[root], &sw, &sh);
    frame_dims(nd, sw, sh, true, true, out_w, out_h);
}

/* What of a core does not come from its job */
static void core_settings(VencCore* r, const RataAppState* st, int enc_node) {
    const RataNode* nd = &st->nodes[enc_node];
    rata_venc_size(st, enc_node, &r->w, &r->h);
    r->color = rata_venc_color(nd);
    if (nd->kind == RATA_NODE_IMAGE_ENC) {                      /* only its first frame counts */
        r->fps = r->fps_num = 30u;
        r->fps_den  = 1u;
        r->fps_lock = 0;
        return;
    }
    r->fps = nd->scr_fps;
    if (r->fps < 5u) r->fps = 5u;
    if (r->fps > 120u) r->fps = 120u;
    r->fps_num = nd->scr_fps_den == 1001 ? r->fps * 1000u : r->fps;
    r->fps_den = nd->scr_fps_den == 1001 ? 1001u : 1u;
    r->fps_lock = nd->scr_fps_lock ? 1 : 0;
}

/* A running core whose frames are those this encoder would make (under g_vencs_lock) */
static VencCore* core_like(int enc_node, const RataAppState* st) {
    if (!(st->cfg.perf & RATA_PERF_VSHARE)) return NULL;
    VencCore*     want  = (VencCore*)calloc(1, sizeof(VencCore));
    VencCore*     found = NULL;
    if (!want) return NULL;
    core_settings(want, st, enc_node);
    venc_build_job(want, enc_node, st, &want->job);
    for (int i = 0; i < rata_top.nodes && !found && want->job.num_layers > 0; i++) {
        VencCore* r = g_vencs[i];
        if (!r || r->nsubs >= VENC_MAX_SUBS || r->w != want->w || r->h != want->h || r->fps_num != want->fps_num || r->fps_den != want->fps_den || r->fps_lock != want->fps_lock || r->color != want->color) continue;
        EnterCriticalSection(&r->lock);
        if (job_same(&r->job, &want->job)) found = r;
        LeaveCriticalSection(&r->lock);
    }
    free(want);
    return found;
}

/* like: one whose frames have the size and rate the new ones must have, or NULL */
static VencCore* core_start(int enc_node, const RataAppState* st, int64_t t0_qpc, const VencCore* like, bool raw) {
    VencCore* r = (VencCore*)calloc(1, sizeof(VencCore));
    if (!r) return NULL;
    InitializeCriticalSection(&r->lock);
    InitializeSRWLock(&r->subs_lock);
    r->enc_node = enc_node;
    core_settings(r, st, enc_node);
    if (like) { r->w = like->w; r->h = like->h; r->color = like->color; r->fps = like->fps; r->fps_num = like->fps_num; r->fps_den = like->fps_den; }
    r->raw = raw;
    if (raw) r->fps_lock = 0;
    r->job_gen = 1;
    r->actual_fps = (LONG)r->fps;
    r->t0_qpc     = t0_qpc;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    r->freq = f.QuadPart;
    venc_build_job(r, enc_node, st, &r->job);

    if (!raw) venc_point(enc_node, r);
    r->thread = CreateThread(NULL, 0, venc_thread, r, 0, NULL);
    if (!r->thread) {
        if (!raw) venc_point(enc_node, NULL);
        DeleteCriticalSection(&r->lock);
        free(r);
        return NULL;
    }
    return r;
}

static void core_stop(VencCore* r) {
    InterlockedExchange(&r->stop, 1);
    if (r->thread) {
        WaitForSingleObject(r->thread, INFINITE);
        CloseHandle(r->thread);
    }
    for (int i = 0; i < rata_top.nodes; i++) if (g_vencs[i] == r) venc_point(i, NULL);
    DeleteCriticalSection(&r->lock);
    free(r);
}

static void cores_bury(void) {                               /* under g_vencs_lock */
    while (g_vencs_dead) {
        VencCore* r = g_vencs_dead;
        g_vencs_dead = r->next_dead;
        core_stop(r);
    }
}

/* Subscribes to the encoder: the first subscriber starts its capture thread, later ones
   (another export using the same encoder, or an encoder with the same picture) share it */
RataVencRun* rata_venc_start_ex(int enc_node, const RataAppState* st, int64_t t0_qpc, RataVencPix pix,
                                RataVencFrameFn fn, void* user) {
    if (!g_scr_inited) rata_screen_init_all();
    if (!st || !fn || enc_node < 0 || enc_node >= RATA_MAX_NODES) return NULL;
    const RataNode* nd = &st->nodes[enc_node];
    if (!nd->used || !rata_node_is_venc(nd->kind)) return NULL;

    RataVencRun* s = (RataVencRun*)calloc(1, sizeof(RataVencRun));
    if (!s) return NULL;
    s->fn     = fn;
    s->user   = user;
    s->pix    = pix;
    s->t0_qpc = t0_qpc;
    s->enc_node = enc_node;
    s->last_pts = -1;
    AcquireSRWLockExclusive(&g_vencs_lock);
    cores_bury();
    VencCore* r = (VencCore*)InterlockedCompareExchangePointer((PVOID*)&g_vencs[enc_node], NULL, NULL);
    if (r && r->nsubs >= VENC_MAX_SUBS) r = NULL, s->core = NULL;
    else if (!r) {
        r = core_like(enc_node, st);
        if (r) venc_point(enc_node, r);
        else   r = core_start(enc_node, st, t0_qpc, NULL, false);
    }
    if (r) {
        AcquireSRWLockExclusive(&r->subs_lock);
        r->subs[r->nsubs++] = s;
        ReleaseSRWLockExclusive(&r->subs_lock);
        s->core = r;
    }
    ReleaseSRWLockExclusive(&g_vencs_lock);
    if (!s->core) { free(s); return NULL; }
    return s;
}

RataVencRun* rata_venc_start(int enc_node, const RataAppState* st, int64_t t0_qpc,
                             RataVencFrameFn fn, void* user) {
    return rata_venc_start_ex(enc_node, st, t0_qpc, RATA_VENC_NV12, fn, user);
}

RataVencRun* rata_venc_start_source(int node, const RataAppState* st, int64_t t0_qpc, uint32_t w, uint32_t h, uint32_t fps,
                                    RataVencFrameFn fn, void* user) {
    if (!g_scr_inited) rata_screen_init_all();
    if (!st || !fn || node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used || st->nodes[node].kind != RATA_NODE_SCREEN) return NULL;
    RataVencRun* s    = (RataVencRun*)calloc(1, sizeof(RataVencRun));
    VencCore*    like = (VencCore*)calloc(1, sizeof(VencCore));
    VencCore*    r    = NULL;
    if (s && like) {
        like->w = w; like->h = h; like->fps = like->fps_num = fps; like->fps_den = 1u;
        s->fn = fn; s->user = user; s->pix = RATA_VENC_NV12; s->t0_qpc = t0_qpc; s->enc_node = node; s->last_pts = -1;
        AcquireSRWLockExclusive(&g_vencs_lock);
        cores_bury();
        r = core_start(node, st, t0_qpc, like, true);
        if (r) {
            AcquireSRWLockExclusive(&r->subs_lock);
            r->subs[r->nsubs++] = s;
            ReleaseSRWLockExclusive(&r->subs_lock);
            s->core = r;
        }
        ReleaseSRWLockExclusive(&g_vencs_lock);
    }
    free(like);
    if (r) return s;
    free(s);
    return NULL;
}

/* Ends a subscription: no callback reaches it once this returns; the last one stops the
   capture thread */
void rata_venc_stop(RataVencRun* s) {
    if (!s) return;
    AcquireSRWLockExclusive(&g_vencs_lock);
    VencCore* both[2] = { s->core, s->from };
    for (int i = 0; i < 2; i++) {
        if (!both[i]) continue;
        core_leave(both[i], s);
        if (both[i]->nsubs == 0) core_stop(both[i]);
    }
    cores_bury();
    ReleaseSRWLockExclusive(&g_vencs_lock);
    free(s);
}

/* An encoder whose picture is no longer that of the others of its core gets one of its own. Until that
   one has a frame it keeps getting the old ones, so there is no gap. Under g_vencs_lock. */
static void core_split(VencCore* r, int enc_node, const RataAppState* st, LONGLONG t0_qpc) {
    VencCore* own = core_start(enc_node, st, t0_qpc, r, false);
    if (!own) { venc_point(enc_node, r); return; }
    InterlockedExchange(&own->takes, 1);
    AcquireSRWLockExclusive(&own->subs_lock);
    for (int i = 0; i < r->nsubs; i++) {
        RataVencRun* s = r->subs[i];
        if (s->enc_node != enc_node || s->from) continue;
        s->from = r;
        s->core = own;
        own->subs[own->nsubs++] = s;
    }
    ReleaseSRWLockExclusive(&own->subs_lock);
}

void rata_venc_update_live(RataVencRun* s, const RataAppState* st) {
    if (!s || !st) return;
    RataVideoJob* job = (RataVideoJob*)malloc(2u * sizeof(RataVideoJob));
    if (!job) return;
    AcquireSRWLockExclusive(&g_vencs_lock);
    cores_bury();
    VencCore* r = s->core;
    if (r) {
        const LONG lock = !r->raw && st->nodes[s->enc_node].kind == RATA_NODE_VIDEO_ENC && st->nodes[s->enc_node].scr_fps_lock ? 1 : 0;
        venc_build_job(r, s->enc_node, st, &job[0]);
        bool change = lock != r->fps_lock, together = true;
        EnterCriticalSection(&r->lock);
        change = change || !job_same(&r->job, &job[0]);
        LeaveCriticalSection(&r->lock);
        for (int i = 0; change && together && i < r->nsubs; i++) {      /* do the others change with it? */
            const int e = r->subs[i]->enc_node;
            if (e == s->enc_node || r->subs[i]->from == r || !st->nodes[e].used || !rata_node_is_venc(st->nodes[e].kind)) continue;
            venc_build_job(r, e, st, &job[1]);
            together = job_same(&job[0], &job[1]) && (st->nodes[e].scr_fps_lock ? 1 : 0) == lock;
        }
        if (change && together) {
            InterlockedExchange(&r->fps_lock, lock);
            EnterCriticalSection(&r->lock);
            job_copy(&r->job, &job[0]);
            InterlockedIncrement(&r->job_gen);
            LeaveCriticalSection(&r->lock);
        } else if (change && !r->takes) {
            core_split(r, s->enc_node, st, s->t0_qpc);
        }
    }
    ReleaseSRWLockExclusive(&g_vencs_lock);
    free(job);
}

void rata_venc_get_info(RataVencRun* s, uint32_t* out_w, uint32_t* out_h, uint32_t* out_fps,
                        bool* out_lock, uint32_t* out_actual_fps) {
    if (!s || !s->core) return;
    VencCore* r = s->core;
    if (out_w)   *out_w   = r->w;
    if (out_h)   *out_h   = r->h;
    if (out_fps) *out_fps = r->fps;
    if (out_lock) *out_lock = InterlockedCompareExchange(&r->fps_lock, 0, 0) != 0;
    if (out_actual_fps) *out_actual_fps = (uint32_t)InterlockedCompareExchange(&r->actual_fps, 0, 0);
}

bool rata_venc_uses_gpu(RataVencRun* s) {
    return s && s->core && InterlockedCompareExchange(&s->core->gpu, 0, 0) != 0;
}
