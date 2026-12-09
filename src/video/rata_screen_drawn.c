/* Drawn sources: colours and gradients, text, and image files (also HDR), each drawn on its own thread. */
#include "video/rata_screen_int.h"

/* ---- Drawn sources --------------------------------------------------------------------------
 * An image file, a color or a text, drawn once on a worker whenever its settings (or the file)
 * change: BGRA with straight alpha. */
#define DRAWN_MAX_SIDE 8192
#define DRAWN_MAX_PX   16000000.0      /* a larger image is reduced to this when it is read */

static void hsv_rgb(const float* v, float* rgb) {
    float h = fmodf(v[0], 360.0f) / 60.0f, s = v[1] * 0.01f, b = v[2] * 0.01f;
    for (int i = 0; i < 3; i++) {
        float k = fmodf((i == 0 ? 5.0f : i == 1 ? 3.0f : 1.0f) + h, 6.0f), m = k < 4.0f - k ? k : 4.0f - k;
        m = m < 0.0f ? 0.0f : m > 1.0f ? 1.0f : m;
        rgb[i] = b - b * s * m;
    }
}

static uint32_t pack_bgra(const float* rgb, float a) {
    uint32_t c[4];
    for (int i = 0; i < 4; i++) {
        float f = i < 3 ? rgb[i] : a;
        c[i] = (uint32_t)((f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f) * 255.0f + 0.5f);
    }
    return c[3] << 24 | c[0] << 16 | c[1] << 8 | c[2];
}

static bool draw_color(const float* v, DibSurf* d, bool* opaque) {
    int w = (int)lroundf(v[RATA_COL_W]), h = (int)lroundf(v[RATA_COL_HT]), fill = (int)v[RATA_COL_FILL];
    if (!dib_ensure(d, w, h)) return false;
    w = d->w;
    h = d->h;
    float c0[4], c1[4];
    hsv_rgb(&v[RATA_COL_H], c0);
    hsv_rgb(&v[RATA_COL_H2], c1);
    c0[3] = v[RATA_COL_A] * 0.01f;
    c1[3] = v[RATA_COL_A2] * 0.01f;
    *opaque = c0[3] >= 1.0f && (fill == RATA_COLF_SOLID || c1[3] >= 1.0f);
    uint32_t* px = (uint32_t*)(void*)d->px;
    if (fill == RATA_COLF_SOLID) {
        uint32_t p = pack_bgra(c0, c0[3]);
        for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++) px[i] = p;
        return true;
    }
    float ang = v[RATA_COL_ANGLE] * 3.14159265f / 180.0f, dx = sinf(ang), dy = -cosf(ang);   /* 0 = up, clockwise */
    float len = fabsf(dx) * (float)w + fabsf(dy) * (float)h, rr = 0.5f * sqrtf((float)w * (float)w + (float)h * (float)h);
    for (int y = 0; y < h; y++) {
        float ky = (float)y + 0.5f - 0.5f * (float)h;
        for (int x = 0; x < w; x++) {
            float kx = (float)x + 0.5f - 0.5f * (float)w;
            float t = fill == RATA_COLF_LINEAR ? (kx * dx + ky * dy) / len + 0.5f : sqrtf(kx * kx + ky * ky) / rr;
            t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
            float a = c0[3] + (c1[3] - c0[3]) * t, wa = c0[3] * (1.0f - t), wb = c1[3] * t, rgb[3];
            /* less than a step of noise: no bands in a slow gradient */
            uint32_t q = (uint32_t)x * 0x9E3779B1u ^ (uint32_t)y * 0x85EBCA77u;
            q = (q ^ q >> 15) * 0x2C1B3C6Du;
            float nz = ((float)(q >> 16) / 65536.0f - 0.5f) / 255.0f;
            for (int i = 0; i < 3; i++) rgb[i] = (a > 0.0f ? (c0[i] * wa + c1[i] * wb) / a : c0[i]) + nz;
            px[(size_t)y * (size_t)w + (size_t)x] = pack_bgra(rgb, a);
        }
    }
    return true;
}

/* Text: laid out and drawn TXT_SS times larger with one bit per pixel, so a pixel of the picture gets one of
 * TXT_SS * TXT_SS + 1 coverages and the letters stand exactly where they belong at any size */
#define TXT_SS    8
#define TXT_LINES 64
typedef struct TextLay {
    HDC     dc;
    HFONT   font, old;
    wchar_t s[256];
    int     n, at[TXT_LINES], len[TXT_LINES], lw[TXT_LINES];   /* lines: start, length, width (large pixels) */
    int     step, margin;                                       /* large pixels */
    int     w, h;                                               /* size of the picture */
} TextLay;

static void text_close(TextLay* t) {
    if (t->dc) {
        if (t->old) SelectObject(t->dc, t->old);
        DeleteDC(t->dc);
    }
    if (t->font) DeleteObject(t->font);
    t->dc   = NULL;
    t->font = NULL;
}

static bool text_open(TextLay* t, const wchar_t* dev_id, const float* v) {
    memset(t, 0, sizeof(*t));
    const wchar_t* f = dev_id + 4;
    const wchar_t* bar = wcschr(f, L'|');
    const wchar_t* txt = bar ? bar + 1 : f;
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    wcscpy(lf.lfFaceName, L"Segoe UI");
    if (bar && bar > f && bar - f < LF_FACESIZE) {
        memcpy(lf.lfFaceName, f, (size_t)(bar - f) * sizeof(wchar_t));
        lf.lfFaceName[bar - f] = 0;
    }
    float size = v[RATA_TXT_SIZE];
    lf.lfHeight  = -(LONG)lroundf(size * TXT_SS);
    lf.lfWeight  = v[RATA_TXT_BOLD] >= 0.5f ? FW_BOLD : FW_NORMAL;
    lf.lfItalic  = v[RATA_TXT_ITALIC] >= 0.5f;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = NONANTIALIASED_QUALITY;
    lf.lfOutPrecision = OUT_OUTLINE_PRECIS;
    t->dc   = CreateCompatibleDC(NULL);
    t->font = CreateFontIndirectW(&lf);
    if (!t->dc || !t->font) { text_close(t); return false; }
    t->old = (HFONT)SelectObject(t->dc, t->font);
    SetTextCharacterExtra(t->dc, (int)lroundf(v[RATA_TXT_SPACING] * 0.01f * size * TXT_SS));

    int wrap = (int)lroundf(v[RATA_TXT_WRAP] * TXT_SS), wide = 0, p = 0;
    while (t->n < TXT_LINES) {
        int a = p;
        const wchar_t* nl = wcsstr(txt, L"\\n");
        size_t part = nl ? (size_t)(nl - txt) : wcslen(txt);
        memcpy(t->s + p, txt, part * sizeof(wchar_t));
        p += (int)part;
        while (t->n < TXT_LINES) {
            SIZE e = { 0, 0 };
            int  left = p - a, fit = left;
            if (wrap > 0 && left > 0 && GetTextExtentExPointW(t->dc, t->s + a, left, wrap, &fit, NULL, &e) && fit < left) {
                int b = fit;
                while (b > 0 && t->s[a + b] != L' ') b--;      /* at the last space that fits, or inside a word that does not */
                if (b > 0) fit = b;
                if (fit < 1) fit = 1;
                if (fit < left && t->s[a + fit] >= 0xDC00 && t->s[a + fit] <= 0xDFFF) fit++;   /* not inside a pair */
            }
            int next = a + fit;
            while (next < p && t->s[next] == L' ') next++;
            GetTextExtentPoint32W(t->dc, t->s + a, fit, &e);
            t->at[t->n]  = a;
            t->len[t->n] = fit;
            t->lw[t->n]  = e.cx;
            if (e.cx > wide) wide = e.cx;
            t->n++;
            a = next;
            if (a >= p) break;
        }
        if (!nl) break;
        txt = nl + 2;
    }
    TEXTMETRICW tm;
    memset(&tm, 0, sizeof(tm));
    GetTextMetricsW(t->dc, &tm);
    t->step   = (int)lroundf((float)tm.tmHeight * v[RATA_TXT_LINE] * 0.01f);
    t->margin = (int)lroundf((v[RATA_TXT_PAD] + v[RATA_TXT_OUTLINE]) * TXT_SS) + (v[RATA_TXT_ITALIC] >= 0.5f ? (int)tm.tmHeight / 10 : 0);
    if (t->margin < TXT_SS) t->margin = TXT_SS;
    t->w = (wide + 2 * t->margin + TXT_SS - 1) / TXT_SS;
    t->h = ((int)tm.tmHeight + (t->n - 1) * t->step + 2 * t->margin + TXT_SS - 1) / TXT_SS;
    t->w = t->w < 16 ? 16 : t->w > DRAWN_MAX_SIDE ? DRAWN_MAX_SIDE : t->w;
    t->h = t->h < 16 ? 16 : t->h > DRAWN_MAX_SIDE ? DRAWN_MAX_SIDE : t->h;
    return true;
}

static void text_lines(const TextLay* t, int align, int oy) {
    for (int i = 0; i < t->n; i++) {
        int free_w = t->w * TXT_SS - 2 * t->margin - t->lw[i];
        int x = t->margin + (align == 0 ? 0 : align == 1 ? free_w / 2 : free_w);
        TextOutW(t->dc, x, t->margin + i * t->step - oy, t->s + t->at[i], t->len[i]);
    }
}

/* Coverage (0..1) of the corner-rounded rectangle w x h at a pixel */
static float round_cover(int x, int y, int w, int h, float r) {
    if (r < 0.5f) return 1.0f;
    float px = (float)x + 0.5f, py = (float)y + 0.5f;
    float dx = px < r ? r - px : px > (float)w - r ? px - ((float)w - r) : 0.0f;
    float dy = py < r ? r - py : py > (float)h - r ? py - ((float)h - r) : 0.0f;
    if (dx <= 0.0f || dy <= 0.0f) return 1.0f;
    float c = r - sqrtf(dx * dx + dy * dy) + 0.5f;
    return c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
}

#define TXT_BAND 32
static bool draw_text(const wchar_t* dev_id, const float* v, DibSurf* d, bool* opaque) {
    TextLay t;
    if (!text_open(&t, dev_id, v)) return false;
    bool ok = dib_ensure(d, t.w, t.h);
    float fill[3], line[3], back[3], ow = v[RATA_TXT_OUTLINE], fa = v[RATA_TXT_A] * 0.01f, ba = v[RATA_TXT_BACK] * 0.01f;
    hsv_rgb(&v[RATA_TXT_H], fill);
    hsv_rgb(&v[RATA_TXT_OH], line);
    hsv_rgb(&v[RATA_TXT_BH], back);
    float rad = fminf(v[RATA_TXT_ROUND], 0.5f * (float)(t.w < t.h ? t.w : t.h));
    int   align = (int)v[RATA_TXT_ALIGN], stride = (t.w + 3) & ~3;
    struct { BITMAPINFOHEADER h; RGBQUAD c[2]; } bi;
    memset(&bi, 0, sizeof(bi));
    bi.h.biSize     = sizeof(bi.h);
    bi.h.biWidth    = stride * 8;                 /* a byte is one pixel of the picture across */
    bi.h.biHeight   = -TXT_BAND * TXT_SS;
    bi.h.biPlanes   = 1;
    bi.h.biBitCount = 1;
    bi.c[1].rgbRed = bi.c[1].rgbGreen = bi.c[1].rgbBlue = 255;
    void*    bits = NULL;
    HBITMAP  bm  = CreateDIBSection(t.dc, (BITMAPINFO*)(void*)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    LOGBRUSH lb  = { BS_SOLID, RGB(255, 255, 255), 0 };
    HPEN     pen = ow > 0.0f ? ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, (DWORD)lroundf(2.0f * ow * TXT_SS), &lb, 0, NULL) : NULL;
    uint16_t* cov = (uint16_t*)calloc((size_t)t.w * TXT_BAND * 2u, sizeof(uint16_t));
    ok = ok && bm && bits && cov;
    if (ok) {
        HGDIOBJ obm = SelectObject(t.dc, bm), old_pen = pen ? SelectObject(t.dc, pen) : NULL;
        size_t  nb = (size_t)stride * TXT_BAND * TXT_SS;
        SetBkMode(t.dc, TRANSPARENT);
        SetTextColor(t.dc, RGB(255, 255, 255));
        for (int y0 = 0; y0 < t.h; y0 += TXT_BAND) {
            int rows = t.h - y0 < TXT_BAND ? t.h - y0 : TXT_BAND;
            memset(cov, 0, (size_t)t.w * TXT_BAND * 2u * sizeof(uint16_t));
            memset(bits, 0, nb);
            for (int pass = 0; pass < (pen ? 2 : 1); pass++) {   /* the letters, then letters and outline together */
                if (pass) {
                    BeginPath(t.dc);
                    text_lines(&t, align, y0 * TXT_SS);
                    EndPath(t.dc);
                    StrokePath(t.dc);
                } else {
                    text_lines(&t, align, y0 * TXT_SS);
                }
                GdiFlush();
                for (int y = 0; y < rows * TXT_SS; y++) {
                    const uint8_t* b = (const uint8_t*)bits + (size_t)y * (size_t)stride;
                    uint16_t* c = cov + ((size_t)(y / TXT_SS) + (pass ? TXT_BAND : 0)) * (size_t)t.w;
                    for (int x = 0; x < t.w; x++) {
                        unsigned q = b[x];                       /* bits set */
                        q = q - ((q >> 1) & 0x55u);
                        q = (q & 0x33u) + ((q >> 2) & 0x33u);
                        c[x] = (uint16_t)(c[x] + ((q + (q >> 4)) & 0x0Fu));
                    }
                }
            }
            for (int y = 0; y < rows; y++) {
                uint32_t* px = (uint32_t*)(void*)d->px + (size_t)(y0 + y) * (size_t)d->w;
                for (int x = 0; x < t.w; x++) {
                    float cf = (float)cov[(size_t)y * (size_t)t.w + (size_t)x] * (1.0f / 64.0f);
                    float ca = pen ? (float)cov[(size_t)(y + TXT_BAND) * (size_t)t.w + (size_t)x] * (1.0f / 64.0f) : cf;
                    float a = ba > 0.0f ? ba * round_cover(x, y0 + y, t.w, t.h, rad) : 0.0f, la = ca * fa, rgb[3];
                    float mix = pen ? cf : 1.0f;             /* the edge of a letter shows its outline, not what is behind */
                    for (int i = 0; i < 3; i++) rgb[i] = back[i] * a * (1.0f - la) + (line[i] * (1.0f - mix) + fill[i] * mix) * la;
                    a = a + la - a * la;
                    for (int i = 0; i < 3; i++) rgb[i] = a > 0.0f ? rgb[i] / a : fill[i];
                    px[x] = pack_bgra(rgb, a);
                }
            }
        }
        if (pen) SelectObject(t.dc, old_pen);
        SelectObject(t.dc, obm);
    }
    if (pen) DeleteObject(pen);
    if (bm)  DeleteObject(bm);
    free(cov);
    text_close(&t);
    *opaque = ba >= 1.0f && rad < 0.5f;
    return ok;
}

/* Image files, through the decoders of Windows. d NULL: only the size it will have. */
static bool draw_image(const wchar_t* path, DibSurf* d, bool* opaque, uint32_t* out_w, uint32_t* out_h) {
    IWICImagingFactory*      fac = NULL;
    IWICBitmapDecoder*       dec = NULL;
    IWICBitmapFrameDecode*   fr  = NULL;
    IWICMetadataQueryReader* mq  = NULL;
    bool ok = false;
    UINT w = 0, h = 0, turn = 1;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void**)&fac)) || !fac) return false;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) && dec &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) && fr && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &w, &h)) && w && h) {
        if (SUCCEEDED(IWICBitmapFrameDecode_GetMetadataQueryReader(fr, &mq)) && mq) {     /* a photo may lie on its side */
            static const wchar_t* const kQ[2] = { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" };
            for (int i = 0; i < 2; i++) {
                PROPVARIANT pv;
                memset(&pv, 0, sizeof(pv));
                if (SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(mq, kQ[i], &pv)) && pv.vt == VT_UI2 && pv.uiVal >= 1 && pv.uiVal <= 8) turn = pv.uiVal;
                PropVariantClear(&pv);
            }
            IWICMetadataQueryReader_Release(mq);
        }
        double k = 1.0, side = (double)(w > h ? w : h), area = (double)w * (double)h;
        if (side > DRAWN_MAX_SIDE)       k = DRAWN_MAX_SIDE / side;
        if (area * k * k > DRAWN_MAX_PX) k = sqrt(DRAWN_MAX_PX / area);
        UINT sw = k < 1.0 ? (UINT)(w * k) : w, sh = k < 1.0 ? (UINT)(h * k) : h;
        sw = sw ? sw : 1u;
        sh = sh ? sh : 1u;
        bool lies = turn >= 5u;
        *out_w = lies ? sh : sw;
        *out_h = lies ? sw : sh;
        ok = true;
        if (d) {
            IWICBitmapSource* s = (IWICBitmapSource*)fr;      /* the last step of the chain; every step holds the one before */
            IWICBitmapFrameDecode_AddRef(fr);
            IWICFormatConverter* cv = NULL;
            ok = SUCCEEDED(IWICImagingFactory_CreateFormatConverter(fac, &cv)) && cv &&
                 SUCCEEDED(IWICFormatConverter_Initialize(cv, s, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom));
            if (ok)      { IWICBitmapSource_Release(s); s = (IWICBitmapSource*)cv; }
            else if (cv) IWICFormatConverter_Release(cv);
            /* Colors of another space (a phone photo in Display P3) as sRGB */
            IWICColorContext *cs = NULL, *cd = NULL;
            IWICColorTransform* ct = NULL;
            UINT nc = 0;
            if (ok && SUCCEEDED(IWICImagingFactory_CreateColorContext(fac, &cs)) && SUCCEEDED(IWICImagingFactory_CreateColorContext(fac, &cd)) &&
                SUCCEEDED(IWICBitmapFrameDecode_GetColorContexts(fr, 1, &cs, &nc)) && nc >= 1u &&
                SUCCEEDED(IWICColorContext_InitializeFromExifColorSpace(cd, 1)) && SUCCEEDED(IWICImagingFactory_CreateColorTransformer(fac, &ct)) && ct &&
                SUCCEEDED(IWICColorTransform_Initialize(ct, s, cs, cd, &GUID_WICPixelFormat32bppBGRA))) {
                IWICBitmapSource_Release(s);
                s  = (IWICBitmapSource*)ct;
                ct = NULL;
            }
            if (ct) IWICColorTransform_Release(ct);
            if (cs) IWICColorContext_Release(cs);
            if (cd) IWICColorContext_Release(cd);
            if (ok && (sw != w || sh != h)) {
                IWICBitmapScaler* sc = NULL;
                ok = SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(fac, &sc)) && sc && SUCCEEDED(IWICBitmapScaler_Initialize(sc, s, sw, sh, WICBitmapInterpolationModeFant));
                if (ok)      { IWICBitmapSource_Release(s); s = (IWICBitmapSource*)sc; }
                else if (sc) IWICBitmapScaler_Release(sc);
            }
            uint32_t* tmp = ok && turn > 1u ? (uint32_t*)malloc((size_t)sw * (size_t)sh * 4u) : NULL;
            ok = ok && (turn == 1u || tmp) && dib_ensure(d, (int)*out_w, (int)*out_h);
            if (ok) {
                UINT stride = turn == 1u ? (UINT)d->w * 4u : sw * 4u;
                WICRect rc = { 0, 0, (INT)sw, (INT)sh };
                ok = SUCCEEDED(IWICBitmapSource_CopyPixels(s, &rc, stride, stride * sh, turn == 1u ? d->px : (BYTE*)tmp));
            }
            if (ok && turn > 1u) {
                uint32_t* out = (uint32_t*)(void*)d->px;
                for (UINT y = 0; y < *out_h; y++) {
                    for (UINT x = 0; x < *out_w; x++) {
                        UINT a = lies ? y : x, b = lies ? x : y;                                  /* column and row of the file */
                        if (turn == 2u || turn == 3u || turn == 7u || turn == 8u) a = sw - 1u - a;
                        if (turn == 3u || turn == 4u || turn == 6u || turn == 7u) b = sh - 1u - b;
                        out[(size_t)y * (size_t)d->w + x] = tmp[(size_t)b * sw + a];
                    }
                }
            }
            free(tmp);
            if (ok) {
                uint32_t all = 0xFF000000u;
                const uint32_t* p = (const uint32_t*)(const void*)d->px;
                for (size_t i = 0, n = (size_t)d->w * (size_t)d->h; i < n; i++) all &= p[i];
                *opaque = all == 0xFF000000u;
            }
            IWICBitmapSource_Release(s);
        }
    }
    if (fr)  IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    IWICImagingFactory_Release(fac);
    return ok;
}

/* The colours a PNG says it has (chunk cICP): its transfer, 16 PQ or 18 HLG, and its primaries; 0: a normal one */
static int png_hdr(const wchar_t* path, int* prim) {
    static const uint8_t kSig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    FILE* f = _wfopen(path, L"rb");
    if (!f) return 0;
    uint8_t b[8], c[4];
    int trans = 0;
    if (fread(b, 1, 8, f) == 8 && memcmp(b, kSig, 8) == 0) {
        for (int i = 0; i < 64 && fread(b, 1, 8, f) == 8 && memcmp(b + 4, "IDAT", 4) != 0; i++) {
            uint32_t n = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
            if (memcmp(b + 4, "cICP", 4) == 0 && n == 4u && fread(c, 1, 4, f) == 4) {
                *prim = c[0];
                trans = c[1];
                break;
            }
            if (n > 0x7FFFFFF0u || _fseeki64(f, (int64_t)n + 4, SEEK_CUR) != 0) break;
        }
    }
    fclose(f);
    return trans == 16 || trans == 18 ? trans : 0;
}

static void to_2020(int prim, float n[3]) {
    float o[3];
    if (prim == 1) rata_709_to_2020(n, o);
    else if (prim == 11 || prim == 12) {                     /* Display P3 */
        o[0] = 0.753833f * n[0] + 0.198597f * n[1] + 0.047570f * n[2];
        o[1] = 0.045744f * n[0] + 0.941777f * n[1] + 0.012479f * n[2];
        o[2] = -0.001210f * n[0] + 0.017602f * n[1] + 0.983609f * n[2];
    } else return;
    memcpy(n, o, sizeof(o));
}

/* An image of high dynamic range: a PNG that says so, or floating point light (JPEG XR, the captures of Windows).
   In raw as it is, in d as a normal picture. False: it is a normal image. */
static bool draw_image_hdr(const wchar_t* path, RawPic* raw, DibSurf* d, bool* opaque, uint32_t* out_w, uint32_t* out_h) {
    int prim = 9, trans = png_hdr(path, &prim);
    IWICImagingFactory*    fac = NULL;
    IWICBitmapDecoder*     dec = NULL;
    IWICBitmapFrameDecode* fr  = NULL;
    IWICFormatConverter*   cv  = NULL;
    IWICBitmapScaler*      sc  = NULL;
    UINT  w = 0, h = 0;
    float* row = NULL;
    bool  ok = false;
    WICPixelFormatGUID pf;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void**)&fac)) || !fac) return false;
    if (FAILED(IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) || !dec ||
        FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) || !fr || FAILED(IWICBitmapFrameDecode_GetSize(fr, &w, &h)) || !w || !h ||
        FAILED(IWICBitmapFrameDecode_GetPixelFormat(fr, &pf))) goto out;
    if (!trans) {
        const GUID* const kLight[] = { &GUID_WICPixelFormat128bppRGBAFloat, &GUID_WICPixelFormat128bppRGBFloat, &GUID_WICPixelFormat128bppPRGBAFloat,
            &GUID_WICPixelFormat64bppRGBAHalf, &GUID_WICPixelFormat64bppRGBHalf, &GUID_WICPixelFormat48bppRGBHalf, &GUID_WICPixelFormat32bppRGBE,
            &GUID_WICPixelFormat64bppRGBAFixedPoint, &GUID_WICPixelFormat64bppRGBFixedPoint, &GUID_WICPixelFormat48bppRGBFixedPoint,
            &GUID_WICPixelFormat128bppRGBAFixedPoint, &GUID_WICPixelFormat128bppRGBFixedPoint };
        bool light = false;
        for (size_t i = 0; i < sizeof(kLight) / sizeof(kLight[0]); i++) light = light || IsEqualGUID(&pf, kLight[i]);
        if (!light) goto out;
    }
    if (FAILED(IWICImagingFactory_CreateFormatConverter(fac, &cv)) || !cv ||
        FAILED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource*)fr, trans ? &GUID_WICPixelFormat64bppRGBA : &GUID_WICPixelFormat128bppRGBAFloat,
                                              WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom))) goto out;
    {
        IWICBitmapSource* s = (IWICBitmapSource*)cv;
        double k = 1.0, side = (double)(w > h ? w : h), area = (double)w * (double)h;
        if (side > DRAWN_MAX_SIDE)       k = DRAWN_MAX_SIDE / side;
        if (area * k * k > DRAWN_MAX_PX) k = sqrt(DRAWN_MAX_PX / area);
        if (k < 1.0) {
            w = (UINT)(w * k) ? (UINT)(w * k) : 1u;
            h = (UINT)(h * k) ? (UINT)(h * k) : 1u;
            if (FAILED(IWICImagingFactory_CreateBitmapScaler(fac, &sc)) || !sc || FAILED(IWICBitmapScaler_Initialize(sc, s, w, h, WICBitmapInterpolationModeFant))) goto out;
            s = (IWICBitmapSource*)sc;
        }
        raw->w = (int)w;
        raw->h = (int)h;
        raw->src = RATA_GPU_SRC_PQ16;
        raw->trans = 1; raw->matrix = 0; raw->range = 1; raw->prim = 0;
        if (!raw_ensure(raw, raw_size(raw)) || !dib_ensure(d, (int)w, (int)h)) goto out;
        uint16_t* px   = (uint16_t*)(void*)raw->px;
        bool      over = trans != 0;
        uint16_t  all  = 0xFFFFu;
        row = trans ? NULL : (float*)malloc((size_t)w * 16u);
        if (!trans && !row) goto out;
        for (UINT y = 0; y < h; y++) {
            WICRect   rc = { 0, (INT)y, (INT)w, 1 };
            uint16_t* p  = px + (size_t)y * w * 4u;
            if (trans) {
                if (FAILED(IWICBitmapSource_CopyPixels(s, &rc, w * 8u, w * 8u, (BYTE*)p))) goto out;
            } else if (FAILED(IWICBitmapSource_CopyPixels(s, &rc, w * 16u, w * 16u, (BYTE*)row))) goto out;
            for (UINT x = 0; x < w; x++, p += 4) {
                float n[3];
                if (trans == 16 && prim == 9) { all &= p[3]; continue; }
                if (trans) {
                    float v[3] = { p[0] / 65535.0f, p[1] / 65535.0f, p[2] / 65535.0f };
                    if (trans == 18) rata_hlg_to_nits(v, n);
                    else for (int i = 0; i < 3; i++) n[i] = rata_pq_to_nits(v[i]);
                    to_2020(prim, n);
                } else {
                    const float* v = row + (size_t)x * 4u;
                    for (int i = 0; i < 3; i++) { over = over || v[i] > 1.001f; n[i] = v[i] == v[i] ? v[i] * 80.0f : 0.0f; }
                    to_2020(1, n);
                    p[3] = (uint16_t)lroundf((v[3] > 0.0f ? v[3] < 1.0f ? v[3] : 1.0f : 0.0f) * 65535.0f);
                }
                for (int i = 0; i < 3; i++) p[i] = (uint16_t)lroundf(rata_pq_from_nits(n[i] > 0.0f ? n[i] < 10000.0f ? n[i] : 10000.0f : 0.0f) * 65535.0f);
                all &= p[3];
            }
        }
        RataHdrTab tab;
        memset(&tab, 0, sizeof(tab));
        if (over && rata_hdr_tab(&tab, RATA_HDR_MAP_PQ)) {     /* nothing brighter than white: as a normal one */
            rata_hdr_pq16_bgra(&tab, px, (int)w, (int)h, d->px);
            *opaque = all == 0xFFFFu;
            *out_w  = w;
            *out_h  = h;
            ok = true;
        }
        rata_hdr_tab_free(&tab);
    }
out:
    if (!ok) raw->src = 0;
    free(row);
    if (sc)  IWICBitmapScaler_Release(sc);
    if (cv)  IWICFormatConverter_Release(cv);
    if (fr)  IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    IWICImagingFactory_Release(fac);
    return ok;
}

static uint64_t file_stamp(const wchar_t* path) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) return 0;
    uint64_t t = (uint64_t)fa.ftLastWriteTime.dwHighDateTime << 32 | fa.ftLastWriteTime.dwLowDateTime;
    return (t ^ (uint64_t)fa.nFileSizeLow * 0x9E3779B97F4A7C15ull) | 1u;
}

/* Sizes already known, by source and settings */
#define DRAWN_SIZES 32
static struct { uint64_t key; uint32_t w, h; bool ok; DWORD ms; } g_drawn[DRAWN_SIZES];
static int     g_drawn_next;
static SRWLOCK g_drawn_lock = SRWLOCK_INIT;

static uint64_t drawn_key(const wchar_t* dev_id, const float* v) {
    uint64_t k = 1469598103934665603ull;
    for (const wchar_t* p = dev_id; *p; p++) k = (k ^ (uint64_t)*p) * 1099511628211ull;
    if (wcsncmp(dev_id, L"TXT:", 4) == 0) {
        for (int i = 0; i < RATA_TXT_COUNT; i++) {
            uint32_t u;
            memcpy(&u, &v[i], 4);
            k = (k ^ u) * 1099511628211ull;
        }
    }
    return k;
}

static void drawn_size_put(const wchar_t* dev_id, const float* v, uint32_t w, uint32_t h, bool ok) {
    uint64_t k = drawn_key(dev_id, v);
    AcquireSRWLockExclusive(&g_drawn_lock);
    int i = 0;
    while (i < DRAWN_SIZES && g_drawn[i].key != k) i++;
    if (i == DRAWN_SIZES) { i = g_drawn_next; g_drawn_next = (g_drawn_next + 1) % DRAWN_SIZES; }
    g_drawn[i].key = k;
    g_drawn[i].w   = w;
    g_drawn[i].h   = h;
    g_drawn[i].ok  = ok;
    g_drawn[i].ms  = GetTickCount();
    ReleaseSRWLockExclusive(&g_drawn_lock);
}

bool rata_screen_is_drawn(const wchar_t* d) {
    return d && (wcsncmp(d, L"IMG:", 4) == 0 || wcsncmp(d, L"COL:", 4) == 0 || wcsncmp(d, L"TXT:", 4) == 0);
}

bool rata_screen_drawn_size(const RataNode* nd, uint32_t* out_w, uint32_t* out_h) {
    wchar_t buf[256];
    return drawn_size(source_id(nd, buf), nd->fx.val, out_w, out_h);
}

bool drawn_size(const wchar_t* id, const float* v, uint32_t* out_w, uint32_t* out_h) {
    if (wcsncmp(id, L"COL:", 4) == 0) {
        *out_w = (uint32_t)lroundf(v[RATA_COL_W]);
        *out_h = (uint32_t)lroundf(v[RATA_COL_HT]);
        return true;
    }
    bool     img = wcsncmp(id, L"IMG:", 4) == 0, known = false, ok = false;
    uint32_t w = 1920u, h = 1080u;
    uint64_t k = drawn_key(id, v);
    AcquireSRWLockShared(&g_drawn_lock);
    for (int i = 0; i < DRAWN_SIZES && !known; i++) {
        if (g_drawn[i].key != k) continue;
        ok    = g_drawn[i].ok;
        known = ok || (DWORD)(GetTickCount() - g_drawn[i].ms) < 2000u;      /* a file that could not be read is tried again */
        if (ok) { w = g_drawn[i].w; h = g_drawn[i].h; }
    }
    ReleaseSRWLockShared(&g_drawn_lock);
    if (!known) {
        if (img) {
            HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
            ok = draw_image(id + 4, NULL, NULL, &w, &h);
            if (SUCCEEDED(co)) CoUninitialize();
        } else {
            TextLay t;
            ok = text_open(&t, id, v);
            if (ok) { w = (uint32_t)t.w; h = (uint32_t)t.h; text_close(&t); }
        }
        drawn_size_put(id, v, w, h, ok);
    }
    *out_w = w;
    *out_h = h;
    return ok;
}

static DWORD WINAPI drawn_worker_proc(LPVOID param) {
    AsyncSrc* a = (AsyncSrc*)param;
    HRESULT  co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    LONG     gen = -1;
    uint64_t stamp = 0;
    wchar_t  id[256] = L"", shown[256] = L"";      /* shown: the source of a->ready */
    float    v[RATA_SRC_V] = { 0 };
    RawPic   raw;
    memset(&raw, 0, sizeof(raw));
    while (!InterlockedCompareExchange(&a->stop, 0, 0)) {
        bool fresh = InterlockedCompareExchange(&a->want_gen, 0, 0) != gen;
        if (fresh) {
            EnterCriticalSection(&a->lock);
            gen = a->want_gen;
            wcscpy(id, a->dev_id);
            memcpy(v, a->want, sizeof(v));
            LeaveCriticalSection(&a->lock);
        }
        bool     img = wcsncmp(id, L"IMG:", 4) == 0;
        uint64_t st  = img ? file_stamp(id + 4) : 0;
        if (fresh || (img && st != stamp)) {            /* asked for something else, or the file was written again */
            DibSurf  d;
            bool     opaque = false;
            uint32_t w = 0, h = 0;
            memset(&d, 0, sizeof(d));
            raw.src = 0;
            bool ok = img                           ? draw_image_hdr(id + 4, &raw, &d, &opaque, &w, &h) || draw_image(id + 4, &d, &opaque, &w, &h)
                    : wcsncmp(id, L"TXT:", 4) == 0 ? draw_text(id, v, &d, &opaque)
                                                    : draw_color(v, &d, &opaque);
            bool other = wcscmp(shown, id) != 0;
            if (img && (ok || other)) drawn_size_put(id, v, ok ? w : 1920u, ok ? h : 1080u, ok);
            if (ok || other) {                          /* a file being saved keeps its last picture, another file does not */
                EnterCriticalSection(&a->lock);
                DibSurf t = a->ready;
                a->ready       = d;
                d              = t;
                a->ready_valid = ok;
                a->opaque      = opaque;
                RawPic u = a->raw;
                a->raw   = raw;
                raw      = u;
                LeaveCriticalSection(&a->lock);
                async_note_frame(a, qpc_now());
                wcscpy(shown, ok ? id : L"");
            }
            stamp = ok ? st : 0;                        /* not readable now: tried again */
            dib_free(&d);
        }
        if (InterlockedCompareExchange(&a->want_gen, 0, 0) == gen) WaitForSingleObject(a->wake, img ? 1000u : INFINITE);
    }
    raw_free(&raw);
    if (SUCCEEDED(co)) CoUninitialize();
    async_src_release(a);
    return 0;
}

void ensure_drawn_async(RataScreenCap* c, const RataLayoutLayer* l) {
    if (!c->win) {
        AsyncSrc* a = async_src_create();
        if (!a) return;
        a->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        wcscpy(a->dev_id, l->dev_id);
        memcpy(a->want, l->src_v, sizeof(a->want));
        memcpy(c->cam_v, l->src_v, sizeof(c->cam_v));
        c->win        = a;
        c->win_drawn  = true;
        c->cam_set    = true;
        c->win_thread = async_src_spawn(a, drawn_worker_proc);
        return;
    }
    if (c->cam_set && memcmp(c->cam_v, l->src_v, sizeof(c->cam_v)) == 0) return;
    memcpy(c->cam_v, l->src_v, sizeof(c->cam_v));
    c->cam_set = true;
    EnterCriticalSection(&c->win->lock);
    wcscpy(c->win->dev_id, l->dev_id);
    memcpy(c->win->want, l->src_v, sizeof(c->win->want));
    c->win->want_gen++;
    LeaveCriticalSection(&c->win->lock);
    SetEvent(c->win->wake);
}
