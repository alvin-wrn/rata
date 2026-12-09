/* What AV1 and AV2 share in real time: pictures, the search for movement and how coarse each frame is. Included by both, each with its own Scene */

static bool pl_make(Pl* p, int w, int h, int pad_) {
    p->w = w;
    p->h = h;
    p->stride = ((w + 63) & ~63) + 2 * pad_;
    const size_t n = (size_t)p->stride * (size_t)(((h + 63) & ~63) + 2 * pad_);
    p->base = (uint16_t*)calloc(n, 2);
    p->p = p->base ? p->base + (size_t)pad_ * (size_t)p->stride + pad_ : NULL;
    return p->base != NULL;
}

static bool pic_make(Pic* p, int w, int h, int pad_) {
    bool ok = true;
    for (int i = 0; i < 3; i++) ok = pl_make(&p->pl[i], i ? (w + 1) >> 1 : w, i ? (h + 1) >> 1 : h, i ? pad_ >> 1 : pad_) && ok;
    return ok;
}

static void pic_free(Pic* p) { for (int i = 0; i < 3; i++) free(p->pl[i].base); }

static void load_rows(void* ctx, int k) {          /* a strip of 64 rows: to 16 bits, and at a quarter */
    Scene* v = (Scene*)ctx;
    const int y0 = k * 64, y1 = y0 + 64, deep = v->bits > 8, w16 = (v->mw + 3) >> 2;
    uint8_t other[4][512];                         /* 16x16s that are not as they were */
    memset(other, v->key, sizeof other);
    for (int i = 0; i < 2; i++) {
        const Pl* p = &v->src.pl[i];
        const int W = v->w, H = i ? (v->h + 1) >> 1 : v->h, aw = i ? ((v->w + 63) & ~63) >> 1 : (v->w + 63) & ~63;
        const uint8_t* s = v->in + (i ? (size_t)W * (size_t)v->h << deep : 0);
        for (int y = i ? y0 >> 1 : y0; y < (i ? y1 >> 1 : y1); y++) {
            const uint8_t* r = s + ((size_t)(i ? (W + 1) & ~1 : W) << deep) * (size_t)(y < H ? y : H - 1);
            uint16_t* d = p->p + y * p->stride;
            if (!i) {
                if (deep) for (int x = 0; x < W; x++) d[x] = ((const uint16_t*)r)[x] >> 6;
                else      for (int x = 0; x < W; x++) d[x] = r[x];
                for (int x = W; x < aw; x++) d[x] = d[W - 1];
            } else {
                uint16_t* e = v->src.pl[2].p + y * p->stride;
                const int cw = (W + 1) >> 1;
                if (deep) for (int x = 0; x < cw; x++) { d[x] = ((const uint16_t*)r)[x * 2] >> 6; e[x] = ((const uint16_t*)r)[x * 2 + 1] >> 6; }
                else      for (int x = 0; x < cw; x++) { d[x] = r[x * 2]; e[x] = r[x * 2 + 1]; }
                for (int x = cw; x < aw; x++) { d[x] = d[cw - 1]; e[x] = e[cw - 1]; }
            }
            if (!v->key) for (int c = i; c <= 2 * i; c++) {
                const uint16_t *a = v->src.pl[c].p + y * p->stride, *b = v->old.pl[c].p + y * p->stride;
                uint8_t* o = other[(i ? y * 2 - y0 : y - y0) >> 4];
                if (!i) for (int x = 0; x < w16; x++) {
                    const __m128i* g = (const __m128i*)(a + x * 16), *h = (const __m128i*)(b + x * 16);
                    o[x] |= _mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi16(_mm_loadu_si128(g), _mm_loadu_si128(h)), _mm_cmpeq_epi16(_mm_loadu_si128(g + 1), _mm_loadu_si128(h + 1)))) != 0xFFFF;
                } else for (int x = 0; x < w16; x++) o[x] |= _mm_movemask_epi8(_mm_cmpeq_epi16(_mm_loadu_si128((const __m128i*)(a + x * 8)), _mm_loadu_si128((const __m128i*)(b + x * 8)))) != 0xFFFF;
            }
        }
    }
    for (int by = 0; by < 4 && (y0 >> 2) + by * 4 < v->mh; by++) for (int bx = 0; bx < w16; bx++) {
        const int at = ((y0 >> 4) + by) * w16 + bx;
        if (other[by][bx]) v->tried[at] = 255;
        v->quiet[at] = !other[by][bx] && v->tried[at] <= v->q >> Q_SHIFT && ((int)(v->count & 15) != ((k * 5 + (bx >> 2) * 7) & 15));      /* by 64s, now and then again: the softened edges add up */
    }
    const Pl* p = &v->src.pl[0];
    uint16_t* l = v->low[0];
    for (int y = y0 >> 2; y < y1 >> 2; y++) {
        const uint16_t* a = p->p + y * 4 * p->stride;
        uint16_t* d = l + (y + 16) * v->lst + 16;
        for (int x = 0; x < v->lw; x++) {
            int s = 0;
            for (int j = 0; j < 4; j++) { const uint16_t* b = a + j * p->stride + x * 4; s += b[0] + b[1] + b[2] + b[3]; }
            d[x] = (uint16_t)(s >> 4);
        }
    }
}

/* ---------------------------------------------------------------- looking for the movement, first in the small picture */

static void far_row(void* ctx, int by) {
    Scene* v = (Scene*)ctx;
    const int st = v->lst;
    for (int bx = 0; bx < v->fw; bx++) {
        const uint16_t* s = v->low[0] + (by * 8 + 16) * st + 16 + bx * 8;
        const uint16_t* r = v->low[1] + (by * 8 + 16) * st + 16 + bx * 8;
        Mv* o = &v->far_[by * v->fw + bx];
        const int x0 = -bx * 8 - 8, x1 = v->lw - bx * 8, y0 = -by * 8 - 8, y1 = v->lh - by * 8;
        const int bias = 12 << (v->bits - 8);
        int best = av1_kern.sad(s, st, r, st, 8, 8), mx = 0, my = 0;
#define TRY(X, Y) do { const int X_ = (X), Y_ = (Y); if (X_ >= x0 && X_ <= x1 && Y_ >= y0 && Y_ <= y1) { \
            const int d = av1_kern.sad(s, st, r + Y_ * st + X_, st, 8, 8) + bias; if (d < best) { best = d; mx = X_; my = Y_; } } } while (0)
        if (best > 64 << (v->bits - 8)) {
            const int px = o->x / 4, py = o->y / 4;        /* what it did in the last frame */
            if (px || py) TRY(px, py);
            if (bx) TRY(o[-1].x / 4, o[-1].y / 4);
            for (int k = 8; k; k >>= 1) for (int again = 0; again < 2; again++) {
                const int cx = mx, cy = my;
                for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) if (i || j) TRY(cx + i * k, cy + j * k);
                if (cx == mx && cy == my) break;
            }
        }
#undef TRY
        o->x = (int16_t)(mx * 4);
        o->y = (int16_t)(my * 4);
    }
}

static inline int mv_bits(int dx, int dy) {        /* whole pixels from what is expected, about */
    int b = 1;
    if (dx) b += 4 + 2 * lg2((uint32_t)abs(dx));
    if (dy) b += 4 + 2 * lg2((uint32_t)abs(dy));
    return b;
}

typedef struct Me { int x, y, w, h, st, rst; const uint16_t *s, *r; int lx, hx, ly, hy; } Me;       /* a block and where it may go */

static void me_set(const Scene* v, Me* m, int x, int y, int w, int h) {
    const Pl *s = &v->src.pl[0], *r = &v->rec[v->cur ^ 1].pl[0];
    m->x = x; m->y = y; m->w = w; m->h = h; m->st = s->stride; m->rst = r->stride;
    m->s = s->p + y * s->stride + x;
    m->r = r->p + y * r->stride + x;
    m->lx = -x - w - 8; m->hx = v->w + 8 - x;
    m->ly = -y - h - 8; m->hy = v->h + 8 - y;
}

static inline int me_sad(const Me* m, int dx, int dy) { return av1_kern.sad(m->s, m->st, m->r + dy * m->rst + dx, m->rst, m->w, m->h); }
static inline Mv  me_clip(const Me* m, Mv a) {
    a.x = (int16_t)(a.x < m->lx ? m->lx : a.x > m->hx ? m->hx : a.x);
    a.y = (int16_t)(a.y < m->ly ? m->ly : a.y > m->hy ? m->hy : a.y);
    return a;
}

/* From the best of some places, step by step to the best near it. Whole pixels */
static int me_walk(const Scene* v, const Me* m, const Mv* from, int n, Mv want, int steps, Mv* out) {
    Mv  b = { 0, 0 };
    int best = 1 << 30;
    for (int i = 0; i < n; i++) {
        const Mv a = me_clip(m, from[i]);
        bool again = false;
        for (int j = 0; j < i; j++) { const Mv c = me_clip(m, from[j]); again = again || (c.x == a.x && c.y == a.y); }
        if (again) continue;
        const int d = me_sad(m, a.x, a.y) + (int)(v->SM * (float)mv_bits(a.x - want.x, a.y - want.y));
        if (d < best) { best = d; b = a; }
    }
    static const int8_t k[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for (int step = steps > 6 ? 2 : 1; step; step--) for (int i = 0, back = -1; i < steps; i++) {
        const Mv c = b;
        int go = -1;
        for (int j = 0; j < 4; j++) {
            if (j == back) continue;
            const Mv a = { (int16_t)(c.y + k[j][1] * step), (int16_t)(c.x + k[j][0] * step) };
            if (a.x < m->lx || a.x > m->hx || a.y < m->ly || a.y > m->hy) continue;
            const int d = me_sad(m, a.x, a.y) + (int)(v->SM * (float)mv_bits(a.x - want.x, a.y - want.y));
            if (d < best) { best = d; b = a; go = j; }
        }
        if (go < 0) break;
        back = go ^ 1;
    }
    *out = b;
    return best;
}

static bool quiet_at(const Scene* v, int c, int r, int n, int m) {       /* 4x4s */
    const int w16 = (v->mw + 3) >> 2;
    for (int y = r >> 2; y < (r + m + 3) >> 2 && y * 4 < v->mh; y++) for (int x = c >> 2; x < (c + n + 3) >> 2 && x < w16; x++) if (!v->quiet[y * w16 + x]) return false;
    return true;
}

static void shift_luma(const Scene* v, int x, int y, int w, int h, int mvx, int mvy, uint16_t* d) {       /* mv: eighths */
    const Pl* r = &v->rec[v->cur ^ 1].pl[0];
    av1_kern.move(r->p + (y + (mvy >> 3)) * r->stride + x + (mvx >> 3), r->stride, (mvx & 7) * 2, (mvy & 7) * 2, w, h, v->bits, d, 64);
}

static void border(void* ctx, int i) {             /* what lies outside repeats the last pixel */
    Scene* v = (Scene*)ctx;
    Pl* p = &v->rec[v->cur].pl[i];
    const int pd = i ? PAD >> 1 : PAD, W = EDGE_W(v, p, i), H = EDGE_H(v, p, i), right = p->stride - pd - W, rows = (i ? ((v->h + 63) & ~63) >> 1 : (v->h + 63) & ~63) + pd;
    for (int y = 0; y < H; y++) {
        uint16_t* r = p->p + y * p->stride;
        for (int x = 1; x <= pd; x++) r[-x] = r[0];
        for (int x = 0; x < right; x++) r[W + x] = r[W - 1];
    }
    for (int y = 1; y <= pd; y++) memcpy(p->p - y * p->stride - pd, p->p - pd, (size_t)p->stride * 2u);
    for (int y = H; y < rows; y++) memcpy(p->p + y * p->stride - pd, p->p + (H - 1) * p->stride - pd, (size_t)p->stride * 2u);
}

static void choose_q(Scene* v) {
    const double px = (double)v->w * v->h;
    if (v->o.rc == 2) {
        v->q = q_quality(v, v->o.quality);
        if (v->key) v->q = q_of(v, step_of(v, v->q) * 0.85);
        return;
    }
    if (!v->count) { v->cx[0] = px * 0.12; v->cx[1] = px * 1.2; }        /* a guess: bits with a step of 1 */
    const double span = v->o.rc == 1 ? 12.0 : 40.0;                      /* frames to make up for what was spent */
    double want = v->target - v->err / span;
    if (want < v->target * 0.25) want = v->target * 0.25;
    if (want > v->target * 2.5) want = v->target * 2.5;
    double most = 1e18;                                                  /* for this frame */
    if (v->past) {
        const double room = v->o.max_kbps * 1000.0 - v->second + v->past[v->count % v->past_n], pace = v->o.max_kbps * 1000.0 / v->past_n;
        most = room > pace * 8.0 ? room * 0.4 : room * 0.85;
        if (most < pace * 0.1) most = pace * 0.1;
        if (want > most) want = most;
    }
    double step = pow(v->cx[0] / want, 1.0 / 1.1);
    if (v->key) {
        double big = v->target * (v->keyint > 30 ? 10.0 : v->keyint > 4 ? v->keyint * 0.35 : 1.0);
        if (big > most) big = most;
        const double own = pow(v->cx[1] / big, 1.0 / 1.1);
        step = v->count && v->since_key > 4 ? (step * 0.75 > own ? step * 0.75 : own) : own;
    } else if (v->count > 1) {
        if (step > v->last_step * 1.35 && most > v->target) step = v->last_step * 1.35;
        if (step < v->last_step * 0.85) step = v->last_step * 0.85;
    }
    const double least = LEAST_STEP;
    if (step < least) step = least;
    v->q = q_of(v, step);
    v->last_step = step_of(v, v->q) / (v->key ? 0.8 : 1.0);
}

static void learn_rate(Scene* v, size_t bytes) {
    const double bits = (double)bytes * 8.0, c = bits * pow(step_of(v, v->q), 1.1);
    double* k = &v->cx[v->key];
    *k = v->count ? *k * (v->key ? 0.3 : 0.6) + c * (v->key ? 0.7 : 0.4) : c;
    if (v->o.rc == 2) return;
    if (v->past) { float* p = &v->past[v->count % v->past_n]; v->second += bits - *p; *p = (float)bits; }
    v->err += bits - v->target;
    const double most = v->target * (v->o.rc == 1 ? 30.0 : 240.0);
    if (v->err < -most) v->err = -most;
    if (v->err > most) v->err = most;
}

static void scene_kbps(Scene* v, uint32_t kbps) {
    v->o.kbps = kbps;
    v->target = (double)kbps * 1000.0 * (v->o.fps_den ? (double)v->o.fps_den / v->o.fps_num : 1.0 / 30.0);
}
