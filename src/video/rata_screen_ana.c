/* Analysis pictures: the frames the video analyzers look at, made on their own thread. */
#include "video/rata_screen_int.h"

bool is_video_node(RataNodeKind k) {
    return k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT || k == RATA_NODE_VIDEO_PROC || rata_node_is_venc(k);
}

/* The pictures of one size, built on one device from one set of captures */
typedef struct AnaSet {
    uint32_t       w, h;
    ULONGLONG      used_ms, gpu_retry;
    RataGpu*       gpu;
    RataScreenCap* caps;                                 /* RATA_MAX_LAYOUT_LAYERS of them */
    bool           cursor[RATA_MAX_LAYOUT_LAYERS];
    bool           taken[RATA_MAX_LAYOUT_LAYERS];        /* in this round */
    ULONGLONG      cap_ms[RATA_MAX_LAYOUT_LAYERS];       /* last used */
    FrameMonCache  fmc;
} AnaSet;

#define ANA_SETS    6
#define ANA_KEEP_MS 6000u          /* captures stay open this long after the last picture */

AnaState g_ana;

static void ana_job_free(AnaJob* a) {
    if (!a) return;
    for (int i = 0; i < 3; i++) free(a->px[i]);
    fade_free(&a->fade);
    free(a);
}

static void ana_set_free(AnaSet* s) {
    rata_gpu_destroy(s->gpu);
    if (s->caps) for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) cap_free(&s->caps[k]);
    free(s->caps);
    memset(s, 0, sizeof(*s));
}

/* One capture for every distinct source of the round, so all the pictures show the same moment of it */
static bool ana_pick_caps(AnaSet* s, const RataVideoJob* job, RataScreenCap** at, int* slot) {
    ULONGLONG now = GetTickCount64();
    for (int k = 0; k < job->num_layers; k++) {
        const RataLayoutLayer* l = &job->layers[k];
        int got = -1;
        for (int i = 0; i < RATA_MAX_LAYOUT_LAYERS && got < 0; i++) {
            if (cap_shows(&s->caps[i], l) && s->cursor[i] == l->cursor) got = i;
        }
        for (int i = 0; i < RATA_MAX_LAYOUT_LAYERS && got < 0; i++) {   /* a text or color being edited keeps its worker */
            if (!s->taken[i] && rata_screen_is_drawn(l->dev_id) && wcsncmp(s->caps[i].cur_dev_id, l->dev_id, 4) == 0) got = i;
        }
        for (int i = 0; i < RATA_MAX_LAYOUT_LAYERS && got < 0; i++) if (!s->caps[i].cur_dev_id[0] && !s->taken[i]) got = i;
        if (got < 0) {
            for (int i = 0; i < RATA_MAX_LAYOUT_LAYERS; i++) {
                if (!s->taken[i] && (got < 0 || s->cap_ms[i] < s->cap_ms[got])) got = i;
            }
        }
        if (got < 0) return false;
        s->taken[got]  = true;
        s->cursor[got] = l->cursor;
        s->cap_ms[got] = now;
        at[k]   = &s->caps[got];
        slot[k] = got;
    }
    return true;
}

static void ana_render(AnaSet* s, AnaJob* a, uint32_t w, uint32_t h, uint32_t pass) {
    size_t n = (size_t)w * h * 4u;
    int    b = a->back;
    if (!a->px[b] || a->w[b] != w || a->h[b] != h) {
        free(a->px[b]);
        a->px[b] = (uint32_t*)malloc(n);
        a->w[b]  = w;
        a->h[b]  = h;
        if (!a->px[b]) return;
    }
    RataScreenCap* at[RATA_MAX_LAYOUT_LAYERS];
    int            slot[RATA_MAX_LAYOUT_LAYERS];
    if (!ana_pick_caps(s, &a->my, at, slot)) return;
    for (int k = 0; k < a->my.num_layers; k++) at[k]->pass = pass;

    DibSurf dst, last;
    memset(&dst, 0, sizeof(dst));
    memset(&last, 0, sizeof(last));
    dst.px = (uint8_t*)a->px[b];
    dst.w  = (int)w;
    dst.h  = (int)h;
    /* The picture before this one, for the transition of a Layout: the thread wrote it and the UI only reads it */
    int p = a->fresh ? a->ready : a->ui;
    if (a->px[p] && a->w[p] == w && a->h[p] == h) { last = dst; last.px = (uint8_t*)a->px[p]; }
    fade_begin(&a->fade, &a->my, &last, NULL, last.px != NULL);

    bool ok = false;
    if (s->gpu) {
        render_job_from(&dst, s->gpu, &a->my, at, slot, &s->fmc);
        ok = rata_gpu_read_bgra(s->gpu, dst.px);
        if (!ok) {
            rata_gpu_destroy(s->gpu);
            s->gpu       = NULL;
            s->gpu_retry = GetTickCount64() + 5000u;
            s->fmc.count = 0;
            for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) s->caps[k].pass_got = 0;   /* their pictures were on that device */
        }
    }
    if (!ok) render_job_from(&dst, NULL, &a->my, at, slot, &s->fmc);
    fade_apply(&a->fade, &dst, NULL);
    a->done = !last.px || !a->seq[p] || memcmp(a->px[b], a->px[p], n) != 0;   /* the same again is not measured again */
}

static DWORD WINAPI screen_analysis_thread(LPVOID param) {
    (void)param;
    enable_thread_per_monitor_dpi();
    HRESULT  hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    AnaSet*  sets = (AnaSet*)calloc(ANA_SETS, sizeof(AnaSet));
    uint32_t pass = 0;
    while (sets && !InterlockedCompareExchange(&g_ana.stop, 0, 0)) {
        ULONGLONG t0 = GetTickCount64();
        AnaJob*   run[RATA_MAX_NODES];
        int       n = 0;
        bool      wanted = (DWORD)(GetTickCount() - (DWORD)InterlockedCompareExchange(&g_ana.asked_ms, 0, 0)) < SCR_ANA_LEASE;
        EnterCriticalSection(&g_ana.lock);
        for (int i = 0; i < rata_top.nodes; i++) {
            AnaJob* a = g_ana.jobs[i];
            if (!a) continue;
            if (a->dead) {
                ana_job_free(a);
                g_ana.jobs[i] = NULL;
                continue;
            }
            if (a->my_gen != a->gen) {
                job_copy(&a->my, &a->job);
                a->my_gen = a->gen;
            }
            if (wanted) run[n++] = a;
        }
        LeaveCriticalSection(&g_ana.lock);

        if (++pass == 0) pass = 1;
        for (int i = 0; i < ANA_SETS; i++) {
            memset(sets[i].taken, 0, sizeof(sets[i].taken));
            sets[i].fmc.count = 0;
        }
        for (int j = 0; j < n; j++) {
            AnaJob*  a = run[j];
            uint32_t ow = a->ow, oh = a->oh, w = 0, h = 0;
            const RataLayoutLayer* l0 = &a->my.layers[0];
            a->done = false;
            if (a->my.num_layers == 1 && l0->x <= 0.001f && l0->w >= 0.999f && comes_in(l0->dev_id)) {
                uint32_t cw = 0, ch = 0;
                if (cam_cache_get_dims(l0->dev_id, &cw, &ch) && cw && ch) { ow = cw; oh = ch; }
            }
            uint32_t bw = ow >= oh ? SCR_ANA_MAX_W : SCR_ANA_MAX_H, bh = ow >= oh ? SCR_ANA_MAX_H : SCR_ANA_MAX_W;
            if (ow >= 2u && ow < bw) bw = ow;
            if (oh >= 2u && oh < bh) bh = oh;
            compute_pv_fit_size(ow, oh, bw, bh, &w, &h);
            w = w > 2u ? w & ~1u : 2u;
            h = h > 2u ? h & ~1u : 2u;

            AnaSet* s = NULL;
            for (int i = 0; i < ANA_SETS && !s; i++) if (sets[i].caps && sets[i].w == w && sets[i].h == h) s = &sets[i];
            for (int i = 0; i < ANA_SETS && !s; i++) {
                if (sets[i].caps) continue;
                s = &sets[i];
                s->caps = (RataScreenCap*)calloc(RATA_MAX_LAYOUT_LAYERS, sizeof(RataScreenCap));
                if (!s->caps) { s = NULL; break; }
                for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) s->caps[k].use_async_win = true;
                s->w = w;
                s->h = h;
            }
            if (!s) continue;
            s->used_ms = t0;
            if (s->gpu && !rata_gpu_ok(s->gpu)) {
                rata_gpu_destroy(s->gpu);
                s->gpu       = NULL;
                s->gpu_retry = t0 + 5000u;
            }
            if (!s->gpu && t0 >= s->gpu_retry) {
                s->gpu = rata_gpu_create((int)w, (int)h);
                if (!s->gpu) s->gpu_retry = t0 + 30000u;
            }
            ana_render(s, a, w, h, pass);
        }

        if (n > 0) {   /* all at once: they are of the same moment */
            EnterCriticalSection(&g_ana.lock);
            uint32_t seq = ++g_ana.seq;
            for (int j = 0; j < n; j++) {
                AnaJob* a = run[j];
                if (!a->done) continue;
                int t = a->ready;
                a->ready = a->back;
                a->back  = t;
                a->seq[a->ready] = seq;
                a->fresh = true;
            }
            LeaveCriticalSection(&g_ana.lock);
        }

        ULONGLONG now = GetTickCount64();
        for (int i = 0; i < ANA_SETS; i++) {
            AnaSet* s = &sets[i];
            if (!s->caps) continue;
            if (now - s->used_ms > ANA_KEEP_MS) { ana_set_free(s); continue; }
            for (int k = 0; k < RATA_MAX_LAYOUT_LAYERS; k++) {
                if (!s->caps[k].cur_dev_id[0] || now - s->cap_ms[k] <= ANA_KEEP_MS) continue;
                cap_free(&s->caps[k]);
                memset(&s->caps[k], 0, sizeof(s->caps[k]));
                s->caps[k].use_async_win = true;
            }
        }
        DWORD spent = (DWORD)(now - t0);
        DWORD every = InterlockedCompareExchange(&g_ana.asked, 0, 0) > 1 ? 50u : 33u;    /* several to measure: 20 pictures a second */
        WaitForSingleObject(g_ana.wake, n == 0 ? 140u : (spent + 5u >= every ? 5u : every - spent));
    }
    if (sets) for (int i = 0; i < ANA_SETS; i++) if (sets[i].caps) ana_set_free(&sets[i]);
    free(sets);
    fx_thread_cleanup();
    if (SUCCEEDED(hr_com)) CoUninitialize();
    return 0;
}

void rata_screen_analysis_want(const RataAppState* st, const int* nodes, int n) {
    if (!g_scr_inited) return;
    if (n <= 0 && !g_ana.thread) return;
    AnaJob* of[RATA_MAX_NODES];
    memset(of, 0, sizeof(of));
    bool wake = false;
    RataVideoJob* job = n > 0 ? (RataVideoJob*)malloc(sizeof(RataVideoJob)) : NULL;
    if (n > 0 && !job) return;
    DWORD t = GetTickCount();
    InterlockedExchange(&g_ana.asked, n);
    if (n > 0 && (DWORD)(t - (DWORD)InterlockedExchange(&g_ana.asked_ms, (LONG)t)) >= SCR_ANA_LEASE) wake = true;
    for (int i = 0; i < n; i++) {
        int x = nodes[i];
        uint32_t ow, oh;
        RataScreenFit fit;
        if (x < 0 || x >= RATA_MAX_NODES || !st->nodes[x].used || !is_video_node(st->nodes[x].kind)) continue;
        node_frame_size(st, x, &ow, &oh, &fit);
        if (!rata_screen_build_job(st, x, ow, oh, fit, job)) continue;
        EnterCriticalSection(&g_ana.lock);
        AnaJob* a = NULL;
        for (int k = 0; k < rata_top.nodes && !a; k++) {   /* nodes that show the same share it */
            AnaJob* j = g_ana.jobs[k];
            if (j && !j->dead && j->ow == ow && j->oh == oh && job_same(&j->job, job)) a = j;
        }
        if (!a && g_ana.of[x] && !g_ana.of[x]->dead) {     /* the one it had, unless another node shows it as it was */
            a = g_ana.of[x];
            for (int k = 0; k < rata_top.nodes && a; k++) if (k != x && (g_ana.of[k] == a || of[k] == a)) a = NULL;
            if (a) {
                job_copy(&a->job, job);
                a->ow = ow;
                a->oh = oh;
                a->gen++;
            }
        }
        if (!a) {
            int at = -1;
            for (int k = 0; k < rata_top.nodes && at < 0; k++) if (!g_ana.jobs[k]) at = k;
            a = at >= 0 ? (AnaJob*)calloc(1, sizeof(AnaJob)) : NULL;
            if (a) {
                job_copy(&a->job, job);
                a->ow = ow;
                a->oh = oh;
                a->gen   = 1;
                a->ready = 1;
                a->ui    = 2;
                g_ana.jobs[at] = a;
                wake = true;
            }
        }
        LeaveCriticalSection(&g_ana.lock);
        of[x] = a;
    }
    EnterCriticalSection(&g_ana.lock);
    for (int k = 0; k < rata_top.nodes; k++) {
        AnaJob* j = g_ana.jobs[k];
        bool    used = false;
        for (int x = 0; x < rata_top.nodes && j && !used; x++) used = of[x] == j;
        if (j && !used) j->dead = true;
    }
    memcpy(g_ana.of, of, sizeof(of));
    LeaveCriticalSection(&g_ana.lock);
    free(job);
    if (!g_ana.thread && n > 0) g_ana.thread = CreateThread(NULL, 0, screen_analysis_thread, NULL, 0, NULL);
    else if (wake) SetEvent(g_ana.wake);
}

bool rata_screen_analysis_new(void) {
    bool fresh = false;
    if (!g_scr_inited || !g_ana.thread) return false;
    InterlockedExchange(&g_ana.asked_ms, (LONG)GetTickCount());
    EnterCriticalSection(&g_ana.lock);
    for (int k = 0; k < rata_top.nodes && !fresh; k++) fresh = g_ana.jobs[k] && g_ana.jobs[k]->fresh;
    LeaveCriticalSection(&g_ana.lock);
    return fresh;
}

void rata_screen_analysis_latch(void) {
    if (!g_scr_inited || !g_ana.thread) return;
    EnterCriticalSection(&g_ana.lock);
    for (int k = 0; k < rata_top.nodes; k++) {
        AnaJob* a = g_ana.jobs[k];
        if (!a || !a->fresh) continue;
        int t = a->ui;
        a->ui    = a->ready;
        a->ready = t;
        a->fresh = false;
    }
    LeaveCriticalSection(&g_ana.lock);
}

const uint32_t* rata_screen_analysis_get(int node_idx, uint32_t* seq, uint32_t* w, uint32_t* h) {
    AnaJob* a = g_scr_inited && node_idx >= 0 && node_idx < RATA_MAX_NODES ? g_ana.of[node_idx] : NULL;
    if (!a || !a->px[a->ui] || !a->seq[a->ui]) return NULL;
    *seq = a->seq[a->ui];
    *w   = a->w[a->ui];
    *h   = a->h[a->ui];
    return a->px[a->ui];
}

void ana_shutdown(void) {
    InterlockedExchange(&g_ana.stop, 1);
    SetEvent(g_ana.wake);
    bool done = !g_ana.thread || WaitForSingleObject(g_ana.thread, 5000) == WAIT_OBJECT_0;
    if (g_ana.thread) CloseHandle(g_ana.thread);
    g_ana.thread = NULL;
    memset(g_ana.of, 0, sizeof(g_ana.of));
    if (!done) return;                     /* it may still touch the rest; the process is ending */
    for (int k = 0; k < rata_top.nodes; k++) { ana_job_free(g_ana.jobs[k]); g_ana.jobs[k] = NULL; }
    CloseHandle(g_ana.wake);
    DeleteCriticalSection(&g_ana.lock);
}
