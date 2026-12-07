/* The UI on the GPU.

   Every primitive of rata_draw becomes one or more boxes of whole pixels, already cut to the
   clip, recorded in painter's order and drawn in a handful of calls by one shader, which measures
   the same distances as the CPU code. Text is GDI's own: each glyph is rasterised once by GDI into
   an atlas and blended with GDI's gamma law.

   The swap chain copies into the window (blt model) instead of flipping. A flip present costs the
   CPU less, but a window that has flipped once never shows GDI's drawing again, even without its
   swap chain: the CPU path could not take over when the device is lost. With this one it can, as
   soon as the swap chain is released. Windows composes the window either way. */

#define COBJMACROS
#include "ui/rata_uigpu.h"

#include <d3d11.h>
#include <d3dcommon.h>
#include <dxgi1_2.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Shader -------------------------------------------------------------------------- */

enum { K_FILL, K_RRECT, K_SHADOW, K_CIRCLE, K_LINE, K_STROKE, K_MASK, K_TEXT_CT, K_TEXT_GREY, K_PIXELS, K_PICTURE, K_PAPER };

static const char kHlsl[] =
"cbuffer C : register(b0) { float4 scale; float4 gam; };\n"
"Texture2D<float4> atlas : register(t0);\n"
"Buffer<float4>    segs  : register(t1);\n"
"Buffer<uint>      texel : register(t2);\n"
"Texture2D<float4> pict  : register(t3);\n"
"struct V {\n"
"    float4 pos : SV_Position;\n"
"    nointerpolation uint2  c : C0;\n"
"    nointerpolation float4 p : P0;\n"
"    nointerpolation float4 q : Q0;\n"
"};\n"
"V vs_main(uint id : SV_VertexID, int4 box : BOX, uint2 c : COL, float4 p : P, float4 q : Q) {\n"
"    V v;\n"
"    float2 at = float2((id & 1) ? box.z : box.x, (id & 2) ? box.w : box.y);\n"
"    v.pos = float4(at * scale.xy + float2(-1.0, 1.0), 0.0, 1.0);\n"
"    v.c = c; v.p = p; v.q = q;\n"
"    return v;\n"
"}\n"
/* Colour already multiplied by the coverage, and the coverage of each channel */
"struct O { float4 c : SV_Target0; float4 a : SV_Target1; };\n"
"float3 rgb(uint c) { return float3((c >> 16) & 255, (c >> 8) & 255, c & 255) / 255.0; }\n"
"float  q8(float a) { return floor(saturate(a) * 255.0 + 0.5) / 255.0; }\n"
"float  box_sd(float2 at, float4 p, float r) {\n"
"    float2 d = abs(at - p.xy) - p.zw;\n"
"    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;\n"
"}\n"
"float seg_d(float2 at, float4 s) {\n"
"    float2 v = s.zw - s.xy, w = at - s.xy;\n"
"    float  l2 = dot(v, v);\n"
"    float  t = (l2 < 1e-6) ? 0.0 : saturate(dot(w, v) / max(l2, 1e-6));\n"
"    return length(w - t * v);\n"
"}\n"
"O one(float3 col, float a) { O o; o.c = float4(col * a, 1.0); o.a = float4(a, a, a, a); return o; }\n"
/* Sticky note paper, step by step as draw_paper does it, whole steps of colour included */
"float3 shade(float3 c, float f) { return min(floor(c * f + 0.0005), 255.0); }\n"
"float3 mixc(float3 a, float3 b, float t) { return floor(a + (b - a) * saturate(t) + 0.0005); }\n"
"float  box0(float2 at, float2 h) { float2 d = abs(at) - h; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0); }\n"
"void over(inout float4 c, float3 col, float a) { a = q8(a); c = float4(c.rgb * (1.0 - a) + col * a, c.a + a - c.a * a); }\n"
"O paper(float2 px, float3 pap, float3 sel_col, float4 p, float4 q) {\n"
"    float  sa, ca, z = q.y, hw = p.z, hh = p.w, sh_a = q.w;\n"
"    sincos(q.x, sa, ca);\n"
"    float2 d = px - p.xy, at = float2(d.x * ca + d.y * sa, d.y * ca - d.x * sa);\n"
"    float  cut = min(max(15.0 * z, 6.0), 0.5 * min(hw, hh));\n"
"    float  dc = (at.x + at.y - (hw + hh - cut)) * 0.70710678;\n"
"    float  dp = max(box0(at, p.zw), dc), cov = saturate(0.5 - dp);\n"
"    float4 o = float4(0.0, 0.0, 0.0, 0.0);\n"
"    if (cov < 1.0) {\n"
"        float s = saturate(1.0 - max(box0(at - (2.5 * z + 1.0) * float2(sa, ca), p.zw - 1.0), 0.0) / (7.0 * z + 3.0));\n"
"        float l = saturate(1.0 - length(at - (p.zw - cut * 0.35) - float2(1.5, 3.5) * z) / (cut * 1.25));\n"
"        over(o, float3(0.0, 0.0, 0.0), max(s * s * sh_a, l * l * sh_a * 0.9) * (1.0 - cov));\n"
"    }\n"
"    if (cov > 0.0) {\n"
"        float3 c = mixc(shade(pap, 1.04), shade(pap, 0.94), (at.y + hh) / (2.0 * hh));\n"
"        if (at.y < 9.0 * z - hh) c = shade(c, 0.965);\n"
"        float fl = max(max(hw - cut - at.x, hh - cut - at.y), dc), k = 1.0 - fl / (4.0 * z + 1.0);\n"
"        if (fl <= 0.5) c = mixc(c, mixc(shade(pap, 0.80), shade(pap, 1.05), (hw + hh - cut - at.x - at.y) / cut), 0.5 - fl);\n"
"        else if (k > 0.0) c = shade(c, 1.0 - 0.16 * k * k);\n"
"        else if (-dc < cut * 2.4) c = shade(c, 1.0 - 0.06 * (1.0 + dc / (cut * 2.4)));\n"
"        if (dp > -1.2) c = mixc(c, shade(pap, 0.78), saturate((dp + 1.2) / 1.2) * 0.55);\n"
"        over(o, c / 255.0, cov);\n"
"        if (q.z > 0.0) over(o, sel_col, 1.0 - abs(dp + 1.0) / 1.2);\n"
"    }\n"
"    if (q.z > 0.0 && dp > 0.0 && dp <= 3.5) over(o, sel_col, 1.0 - abs(dp - 1.6) / 1.6);\n"
"    O r; r.c = float4(o.rgb, 1.0); r.a = o.aaaa;\n"
"    return r;\n"
"}\n"
"O ps_main(V v) {\n"
"    float2 at = v.pos.xy;\n"
"    uint   kind = v.c.x >> 24;\n"
"    float3 col = rgb(v.c.x);\n"
"    float4 p = v.p, q = v.q;\n"
"    [branch] if (kind == 0) return one(col, q.x);\n"
"    [branch] if (kind == 7 || kind == 8) {\n"
"        float3 m = atlas.Load(int3(int2(at) + int2(p.xy), 0)).rgb;\n"
"        float3 bg = rgb(v.c.y), a, d = col - bg;\n"
"        if (kind == 7) {\n"
             /* ClearType mixes the powers of the colours: the coverage that gives the same over bg */
"            float  g = gam.x;\n"
"            float3 b = pow(max(bg, 1e-5), g), k = pow(max(m, 1e-5), g);\n"
"            float3 r = pow(max(lerp(b, pow(max(col, 1e-5), g), k), 1e-5), 1.0 / g);\n"
"            a = (abs(d) < 0.006) ? k : (r - bg) / (abs(d) < 0.006 ? 1.0 : d);\n"
"        } else {\n"
"            float  g = gam.y;\n"
"            a = (d < 0.0) ? 1.0 - pow(max(1.0 - pow(max(m, 1e-5), g), 1e-5), 1.0 / g) : m;\n"
"        }\n"
"        a = (m <= 0.0) ? 0.0 : (m >= 1.0) ? 1.0 : saturate(a);\n"
"        O o; o.c = float4(col * a, 1.0); o.a = float4(a, 1.0);\n"
"        return o;\n"
"    }\n"
"    [branch] if (kind == 1) {\n"
"        float sd = box_sd(at, p, q.x);\n"
"        float f = saturate(0.5 - sd), a = q8(f), b = q8(saturate(1.0 - abs(sd + 0.5)) * f * q.y);\n"
"        O o;\n"
"        float w = a + b - a * b;\n"
"        o.c = float4(col * a * (1.0 - b) + rgb(v.c.y) * b, 1.0);\n"
"        o.a = float4(w, w, w, w);\n"
"        return o;\n"
"    }\n"
"    [branch] if (kind == 2) {\n"
"        float t = 1.0 - saturate(box_sd(at, p, q.x) / q.y), a = q.z * t * t * t;\n"
"        return one(col, a > 0.004 ? q8(a) : 0.0);\n"
"    }\n"
"    [branch] if (kind == 3) return one(col, q8(saturate(0.5 + p.z - length(at - p.xy)) * q.x));\n"
"    [branch] if (kind == 4) return one(col, q8(saturate(0.5 + q.y - seg_d(at, p)) * q.x));\n"
"    [branch] if (kind == 5) {\n"
"        float d = 1e9;\n"
"        int   i = (int)q.z, e = i + (int)q.w;\n"
"        [loop] for (; i < e; i++) d = min(d, seg_d(at, segs.Load(i)));\n"
"        return one(col, q8(saturate(0.5 + q.y - d) * q.x));\n"
"    }\n"
"    [branch] if (kind == 6) return one(col, q8(atlas.Load(int3(int2(at) + int2(p.xy), 0)).g * q.x));\n"
"    [branch] if (kind == 9) {\n"
"        int2 i = int2(at) - int2(p.xy);\n"
"        uint t = texel.Load((int)q.z + i.y * (int)q.w + i.x);\n"
"        return one(rgb(t), (float)(t >> 24) / 255.0);\n"
"    }\n"
"    [branch] if (kind == 11) return paper(at, col * 255.0, rgb(v.c.y), p, q);\n"
"    {\n"
"        int2   i = int2(q.xy + (floor(at) - p.xy) * q.z);\n"
"        uint   w, h;\n"
"        pict.GetDimensions(w, h);\n"
"        float4 t = pict.Load(int3(clamp(i, int2(0, 0), int2(w, h) - 1), 0));\n"
"        return one(t.rgb, q8(t.a * q.w));\n"
"    }\n"
"}\n";

typedef HRESULT (WINAPI *PFN_UiD3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*,
                                           LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);

/* ---- State --------------------------------------------------------------------------- */

typedef struct Inst {
    int16_t  box[4];
    uint32_t col;        /* kind << 24 | RGB */
    uint32_t col2;
    float    p[4];
    float    q[4];
} Inst;

#define ATLAS_W     2048
#define ATLAS_H     2048
#define INK_MAX     32768
#define KEY_SLOTS   16384      /* power of two */
#define FONT_SLOTS  256        /* power of two */
#define TILE        16
#define CELL        8
#define KERN_ASK    127

/* A piece of the atlas and where it goes; a wide or tall text has several */
typedef struct Ink { int16_t ax, ay, w, h, dx, dy; int32_t next; } Ink;

typedef struct UiFont {
    HFONT    h;
    uint32_t seen;                 /* frame it was last compared with the real font */
    LOGFONTW lf;
    int      height;
    bool     grey;
    int      adv[256];
    int32_t  glyph[256];           /* 0: not yet; otherwise first piece + 2, or 1 when blank */
    int8_t   kern[256][256];       /* what DrawText adds between two letters (TextOut: nothing); KERN_ASK: not asked yet */
} UiFont;

typedef struct KeyEnt { uint32_t hash, off, len; int32_t ink; int ext_w, ext_h; } KeyEnt;   /* len 0: free */

typedef struct UiTex { ID3D11Texture2D* tex; ID3D11ShaderResourceView* srv; int w, h; } UiTex;
typedef struct UiBuf { ID3D11Buffer* buf; ID3D11ShaderResourceView* srv; UINT cap; } UiBuf;   /* cap in bytes */

typedef struct UiKeep { ID3D11Texture2D* tex; int tw, th; RECT r; bool valid; uint32_t* cells; } UiKeep;

/* What the background thread makes */
typedef struct UiDev {
    ID3D11Device*            dev;
    ID3D11DeviceContext*     ctx;
    IDXGIFactory2*           fac;
    LUID                     luid;
    ID3D11VertexShader*      vs;
    ID3D11PixelShader*       ps;
    ID3D11InputLayout*       il;
    ID3D11BlendState*        bs;
    ID3D11RasterizerState*   rs;
    ID3D11Buffer*            cb;
    UiTex                    atlas;
} UiDev;

struct RataUiGpu {
    HWND      hwnd;
    HANDLE    thread;              /* making d */
    volatile LONG built;           /* it has finished with d */
    HMONITOR  mon, mon_build;
    bool      ready;               /* d can be used */
    bool      lost;
    bool      unseen;              /* frames went out while nothing is shown (locked, screen off) */
    ULONGLONG retry_at;
    DWORD     backoff;
    UiDev     d;

    IDXGISwapChain1*        sc;
    ID3D11Texture2D*        target;
    ID3D11RenderTargetView* rtv;
    int       w, h;
    uint32_t  frame;

    Inst*     inst;  int n_inst, cap_inst;
    float*    seg;   int n_seg,  cap_seg;      /* four floats each */
    uint32_t* px;    int n_px,   cap_px;
    int       run_x1, run_y;                   /* the last instance is a row of pixels that goes on here */
    UiBuf     b_inst, b_seg, b_px;

    UiTex     pic;                             /* the picture drawn by K_PICTURE */
    const uint32_t* pic_px;
    uint32_t  pic_ver;
    UiKeep    keep[RATA_UIGPU_KEEP];

    /* What lies under the text, about: the colour at the middle pixel of every 8 x 8 cell */
    uint32_t* cells; int cw, ch;

    /* Binning of strokes */
    int*      head;  int cap_head;
    int       (*link)[2]; int cap_link;

    /* Text */
    HDC       dc;
    HBITMAP   bmp, bmp0;
    uint32_t* spx; int sw, sh;
    UINT      contrast, smooth_type;
    UiFont*   font[FONT_SLOTS]; int n_font;
    Ink*      ink;  int n_ink;
    KeyEnt*   keys; int n_keys;
    uint8_t*  arena; uint32_t n_arena, cap_arena;
    struct { int x, y; } shelf[128];           /* open row of each height class (4 px steps) */
    int       shelf_y;
};

#define REL(T, p) do { if (p) { T##_Release(p); (p) = NULL; } } while (0)

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline uint32_t bgr(COLORREF c) { return ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | GetBValue(c); }
static inline float q255(float a) { return a >= 1.0f ? 1.0f : (float)(int)(a * 255.0f + 0.5f) / 255.0f; }

/* ---- Device (background thread) ------------------------------------------------------- */

static ID3DBlob* g_vs_code;        /* compiled once; one thread at a time makes a device */
static ID3DBlob* g_ps_code;

static bool compile_shaders(void) {
    if (g_vs_code && g_ps_code) return true;
    /* System32 only: never pick up a planted copy from the working directory */
    HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    PFN_UiD3DCompile fn = m ? (PFN_UiD3DCompile)(void*)GetProcAddress(m, "D3DCompile") : NULL;
    if (!fn) return false;
    for (int k = 0; k < 2; ++k) {
        ID3DBlob* err = NULL;
        ID3DBlob** out = k ? &g_ps_code : &g_vs_code;
        if (*out) continue;
        HRESULT hr = fn(kHlsl, sizeof(kHlsl) - 1, "rata_uigpu", NULL, NULL, k ? "ps_main" : "vs_main", k ? "ps_4_0" : "vs_4_0",
                        1u << 15 /* highest optimisation */, 0, out, &err);
        if (FAILED(hr) && err) OutputDebugStringA((const char*)ID3D10Blob_GetBufferPointer(err));
        if (err) ID3D10Blob_Release(err);
        if (FAILED(hr)) { *out = NULL; return false; }
    }
    return true;
}

static bool is_software(const DXGI_ADAPTER_DESC1* d) {
    return (d->Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || (d->VendorId == 0x1414u && d->DeviceId == 0x8Cu);
}

/* The adapter whose output is this monitor: on a laptop with two, the one that drives the panel */
static IDXGIAdapter1* adapter_of(IDXGIFactory2* fac, HMONITOR mon, DXGI_ADAPTER_DESC1* desc) {
    IDXGIAdapter1* a = NULL;
    for (UINT i = 0; SUCCEEDED(IDXGIFactory2_EnumAdapters1(fac, i, &a)); ++i) {
        IDXGIOutput* o = NULL;
        for (UINT k = 0; SUCCEEDED(IDXGIAdapter1_EnumOutputs(a, k, &o)); ++k) {
            DXGI_OUTPUT_DESC od;
            bool here = SUCCEEDED(IDXGIOutput_GetDesc(o, &od)) && od.Monitor == mon;
            IDXGIOutput_Release(o);
            if (here && SUCCEEDED(IDXGIAdapter1_GetDesc1(a, desc))) return a;
        }
        IDXGIAdapter1_Release(a);
    }
    return NULL;
}

static void dev_free(UiDev* d) {
    if (d->ctx) ID3D11DeviceContext_ClearState(d->ctx);
    REL(ID3D11ShaderResourceView, d->atlas.srv);
    REL(ID3D11Texture2D, d->atlas.tex);
    REL(ID3D11Buffer, d->cb);
    REL(ID3D11RasterizerState, d->rs);
    REL(ID3D11BlendState, d->bs);
    REL(ID3D11InputLayout, d->il);
    REL(ID3D11PixelShader, d->ps);
    REL(ID3D11VertexShader, d->vs);
    if (d->ctx) ID3D11DeviceContext_Flush(d->ctx);
    REL(ID3D11DeviceContext, d->ctx);
    REL(ID3D11Device, d->dev);
    REL(IDXGIFactory2, d->fac);
    memset(d, 0, sizeof(*d));
}

static bool make_tex(UiDev* d, UiTex* t, int w, int h, const void* px) {
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof(td));
    td.Width            = (UINT)w;
    td.Height           = (UINT)h;
    td.MipLevels        = 1;
    td.ArraySize        = 1;
    td.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage            = D3D11_USAGE_DEFAULT;
    td.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = { px, (UINT)w * 4u, 0 };
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(d->dev, &td, px ? &sd : NULL, &t->tex)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(d->dev, (ID3D11Resource*)t->tex, NULL, &t->srv))) {
        t->w = w;
        t->h = h;
        return true;
    }
    REL(ID3D11Texture2D, t->tex);
    return false;
}

static bool dev_make(UiDev* d, HMONITOR mon) {
    if (!compile_shaders()) return false;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory2, (void**)&d->fac))) return false;
    DXGI_ADAPTER_DESC1 ad;
    IDXGIAdapter1* a = adapter_of(d->fac, mon, &ad);
    if (!a) return false;
    if (is_software(&ad)) { IDXGIAdapter1_Release(a); return false; }
    d->luid = ad.AdapterLuid;
    static const D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr = D3D11CreateDevice((IDXGIAdapter*)a, D3D_DRIVER_TYPE_UNKNOWN, NULL,
                                   D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS,
                                   kLevels, 3, D3D11_SDK_VERSION, &d->dev, NULL, &d->ctx);
    IDXGIAdapter1_Release(a);
    if (FAILED(hr)) return false;

    IDXGIDevice1* xd = NULL;
    if (SUCCEEDED(ID3D11Device_QueryInterface(d->dev, &IID_IDXGIDevice1, (void**)&xd))) {
        IDXGIDevice1_SetGPUThreadPriority(xd, -2);     /* the video pipeline goes first */
        IDXGIDevice1_SetMaximumFrameLatency(xd, 2);
        IDXGIDevice1_Release(xd);
    }

    const void* vs = ID3D10Blob_GetBufferPointer(g_vs_code);
    SIZE_T      vn = ID3D10Blob_GetBufferSize(g_vs_code);
    static const D3D11_INPUT_ELEMENT_DESC el[4] = {
        { "BOX", 0, DXGI_FORMAT_R16G16B16A16_SINT,  0, 0,  D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COL", 0, DXGI_FORMAT_R32G32_UINT,        0, 8,  D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "P",   0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "Q",   0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 } };
    if (FAILED(ID3D11Device_CreateVertexShader(d->dev, vs, vn, NULL, &d->vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(d->dev, ID3D10Blob_GetBufferPointer(g_ps_code), ID3D10Blob_GetBufferSize(g_ps_code), NULL, &d->ps)) ||
        FAILED(ID3D11Device_CreateInputLayout(d->dev, el, 4, vs, vn, &d->il))) return false;

    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = 32;
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_RASTERIZER_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    /* The second output of the shader is the coverage of each channel (ClearType has three) */
    D3D11_BLEND_DESC bl;
    memset(&bl, 0, sizeof(bl));
    bl.RenderTarget[0].BlendEnable           = TRUE;
    bl.RenderTarget[0].SrcBlend              = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC1_COLOR;
    bl.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ZERO;
    bl.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    return SUCCEEDED(ID3D11Device_CreateBuffer(d->dev, &bd, NULL, &d->cb)) &&
           SUCCEEDED(ID3D11Device_CreateRasterizerState(d->dev, &rd, &d->rs)) &&
           SUCCEEDED(ID3D11Device_CreateBlendState(d->dev, &bl, &d->bs)) &&
           make_tex(d, &d->atlas, ATLAS_W, ATLAS_H, NULL);
}

static DWORD WINAPI build_thread(LPVOID p) {
    RataUiGpu* g = (RataUiGpu*)p;
    bool ok = dev_make(&g->d, g->mon_build);
    if (!ok) dev_free(&g->d);
    InterlockedExchange(&g->built, 1);   /* before the repaint that looks at it */
    if (ok) InvalidateRect(g->hwnd, NULL, FALSE);
    return 0;
}

/* ---- Text cache ------------------------------------------------------------------------ */

static void text_clear(RataUiGpu* g) {
    for (int i = 0; i < FONT_SLOTS; ++i) { free(g->font[i]); g->font[i] = NULL; }
    g->n_font = 0;
    g->n_ink = 0;
    g->n_arena = 0;
    g->n_keys = 0;
    if (g->keys) memset(g->keys, 0, KEY_SLOTS * sizeof(KeyEnt));
    memset(g->shelf, 0, sizeof(g->shelf));
    g->shelf_y = 0;
}

static bool scratch(RataUiGpu* g, int w, int h) {
    if (g->dc && g->sw >= w && g->sh >= h) return true;
    w = (imax(w, imax(g->sw, 512)) + 63) & ~63;
    h = (imax(h, imax(g->sh, 64)) + 31) & ~31;
    if (!g->dc) {
        g->dc = CreateCompatibleDC(NULL);
        if (!g->dc) return false;
        SetBkMode(g->dc, TRANSPARENT);
        SetTextColor(g->dc, RGB(255, 255, 255));
    }
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize     = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth    = w;
    bi.bmiHeader.biHeight   = -h;
    bi.bmiHeader.biPlanes   = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = NULL;
    HBITMAP b = CreateDIBSection(g->dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!b || !bits) { if (b) DeleteObject(b); return false; }
    HBITMAP was = (HBITMAP)SelectObject(g->dc, b);
    if (!g->bmp0) g->bmp0 = was; else DeleteObject(was);
    g->bmp = b;
    g->spx = (uint32_t*)bits;
    g->sw  = w;
    g->sh  = h;
    return true;
}

static void flush(RataUiGpu* g);

/* Room for w x h in the atlas (rows of similar heights); false: full */
static bool atlas_room(RataUiGpu* g, int w, int h, int* ax, int* ay) {
    int c = (h + 3) / 4;
    if (w > ATLAS_W || c >= 128) return false;
    if (!g->shelf[c].x || g->shelf[c].x + w + 1 > ATLAS_W) {
        if (g->shelf_y + c * 4 > ATLAS_H) return false;
        g->shelf[c].x = 1;
        g->shelf[c].y = g->shelf_y;
        g->shelf_y += c * 4;
        if (w + 1 > ATLAS_W) return false;
    }
    *ax = g->shelf[c].x - 1;
    *ay = g->shelf[c].y;
    g->shelf[c].x += w;
    return true;
}

static void atlas_put(RataUiGpu* g, int ax, int ay, int w, int h, const uint32_t* px, int stride) {
    D3D11_BOX b = { (UINT)ax, (UINT)ay, 0, (UINT)(ax + w), (UINT)(ay + h), 1 };
    ID3D11DeviceContext_UpdateSubresource(g->d.ctx, (ID3D11Resource*)g->d.atlas.tex, 0, &b, px, (UINT)stride * 4u, 0);
}

/* What was drawn in the scratch bitmap (w x h) goes to the atlas; the pixel (ox, oy) is the text's
   origin. *first: pieces, -1 when nothing is inked. False: no room. */
static bool ink_take(RataUiGpu* g, int w, int h, int ox, int oy, int32_t* first) {
    GdiFlush();
    int x0 = w, x1 = 0, y0 = h, y1 = 0;
    for (int y = 0; y < h; ++y) {
        const uint32_t* row = g->spx + (size_t)y * (size_t)g->sw;
        uint32_t any = 0;
        for (int x = 0; x < w; ++x) any |= row[x];
        if (!(any & 0xFFFFFFu)) continue;
        if (y < y0) y0 = y;
        y1 = y + 1;
        for (int x = 0; x < x0; ++x) if (row[x] & 0xFFFFFFu) { x0 = x; break; }
        for (int x = w; x > x1; --x) if (row[x - 1] & 0xFFFFFFu) { x1 = x; break; }
    }
    *first = -1;
    bool ok = true;
    for (int y = y0; y < y1 && ok; y += 256) {
        for (int x = x0; x < x1 && ok; x += 1024) {
            int pw = imin(1024, x1 - x), ph = imin(256, y1 - y), ax, ay;
            ok = g->n_ink < INK_MAX && atlas_room(g, pw, ph, &ax, &ay);
            if (!ok) break;
            atlas_put(g, ax, ay, pw, ph, g->spx + (size_t)y * (size_t)g->sw + x, g->sw);
            g->ink[g->n_ink] = (Ink){ (int16_t)ax, (int16_t)ay, (int16_t)pw, (int16_t)ph, (int16_t)(x - ox), (int16_t)(y - oy), *first };
            *first = g->n_ink++;
        }
    }
    for (int y = y0; y < y1; ++y) memset(g->spx + (size_t)y * (size_t)g->sw + x0, 0, (size_t)(x1 - x0) * 4u);
    return ok;
}

/* Room was needed: everything drawn so far goes out, then the caches start again */
static void text_restart(RataUiGpu* g) {
    flush(g);
    text_clear(g);
}

static UiFont* font_of(RataUiGpu* g, HFONT h) {
    uint32_t i = (uint32_t)(((uintptr_t)h >> 2) * 2654435761u >> 16) & (FONT_SLOTS - 1u);
    for (; g->font[i]; i = (i + 1u) & (FONT_SLOTS - 1u)) {
        UiFont* f = g->font[i];
        if (f->h != h) continue;
        if (f->seen == g->frame) return f;
        /* A deleted font's handle may come back as another font */
        LOGFONTW lf;
        memset(&lf, 0, sizeof(lf));
        GetObjectW(h, sizeof(lf), &lf);
        if (memcmp(&lf, &f->lf, sizeof(lf)) == 0) { f->seen = g->frame; return f; }
        text_restart(g);
        return font_of(g, h);
    }
    if (g->n_font >= FONT_SLOTS / 2) { text_restart(g); return font_of(g, h); }
    if (!scratch(g, 512, 64)) return NULL;
    UiFont* f = (UiFont*)calloc(1, sizeof(UiFont));
    if (!f) return NULL;
    f->h = h;
    f->seen = g->frame;
    GetObjectW(h, sizeof(f->lf), &f->lf);
    HGDIOBJ of = SelectObject(g->dc, h);
    TEXTMETRICW tm;
    memset(&tm, 0, sizeof(tm));
    GetTextMetricsW(g->dc, &tm);
    f->height = tm.tmHeight;
    memset(f->kern, KERN_ASK, sizeof(f->kern));
    if (!GetCharWidth32W(g->dc, 0, 255, f->adv)) memset(f->adv, 0, sizeof(f->adv));
    /* One coverage per pixel, or one per channel? GDI decides (font, system settings) */
    TextOutW(g->dc, 4, 2, L"AWkx8", 5);
    GdiFlush();
    f->grey = true;
    for (int y = 0; y < g->sh; ++y) {
        uint32_t* row = g->spx + (size_t)y * (size_t)g->sw;
        for (int x = 0; x < g->sw; ++x) {
            uint32_t p = row[x] & 0xFFFFFFu;
            if (p != (p & 255u) * 0x10101u) f->grey = false;
            row[x] = 0;
        }
    }
    SelectObject(g->dc, of);
    g->font[i] = f;
    g->n_font++;
    return f;
}

/* Keys: any bytes. Returns the entry, or NULL with the free slot in *slot. */
static KeyEnt* key_find(RataUiGpu* g, const void* key, uint32_t len, uint32_t* hash, uint32_t* slot) {
    const uint8_t* p = (const uint8_t*)key;
    uint32_t h = 2166136261u;
    uint32_t i = 0;
    for (; i + 4 <= len; i += 4) { uint32_t v; memcpy(&v, p + i, 4); h = (h ^ v) * 16777619u; h ^= h >> 15; }
    for (; i < len; ++i) h = (h ^ p[i]) * 16777619u;
    h ^= h >> 13;
    *hash = h;
    uint32_t s = h & (KEY_SLOTS - 1u);
    for (; g->keys[s].len; s = (s + 1u) & (KEY_SLOTS - 1u)) {
        if (g->keys[s].hash == h && g->keys[s].len == len && memcmp(g->arena + g->keys[s].off, key, len) == 0) return &g->keys[s];
    }
    *slot = s;
    return NULL;
}

static KeyEnt* key_add(RataUiGpu* g, const void* key, uint32_t len, uint32_t hash, uint32_t slot) {
    if (g->n_arena + len > g->cap_arena) {
        uint32_t cap = (g->n_arena + len) * 2u + 65536u;
        uint8_t* p = (uint8_t*)realloc(g->arena, cap);
        if (!p) return NULL;
        g->arena = p;
        g->cap_arena = cap;
    }
    memcpy(g->arena + g->n_arena, key, len);
    KeyEnt* e = &g->keys[slot];
    e->hash = hash; e->off = g->n_arena; e->len = len; e->ink = -1; e->ext_w = e->ext_h = 0;
    g->n_arena += len;
    g->n_keys++;
    return e;
}

/* ---- Recording ------------------------------------------------------------------------- */

static bool grow(void** p, int* cap, int need, size_t size) {
    if (need <= *cap) return true;
    int   c = imax(need, *cap * 2 + 1024);
    void* n = realloc(*p, (size_t)c * size);
    if (!n) return false;
    *p = n;
    *cap = c;
    return true;
}

static Inst* add(RataUiGpu* g, RECT clip, int x0, int y0, int x1, int y1, int kind, uint32_t rgb) {
    x0 = imax(x0, clip.left);  y0 = imax(y0, clip.top);
    x1 = imin(x1, clip.right); y1 = imin(y1, clip.bottom);
    if (x0 >= x1 || y0 >= y1) return NULL;
    if (g->n_inst == g->cap_inst && !grow((void**)&g->inst, &g->cap_inst, g->n_inst + 1, sizeof(Inst))) return NULL;
    g->run_y = -1;
    Inst* i = &g->inst[g->n_inst++];
    i->box[0] = (int16_t)x0; i->box[1] = (int16_t)y0; i->box[2] = (int16_t)x1; i->box[3] = (int16_t)y1;
    i->col  = ((uint32_t)kind << 24) | rgb;
    i->col2 = 0;
    return i;
}

static inline uint32_t mix8(uint32_t d, uint32_t s, uint32_t a) {
    uint32_t ia = 255u - a;
    uint32_t rb = (s & 0xFF00FFu) * a + (d & 0xFF00FFu) * ia + 0x7F007Fu;
    uint32_t gg = ((s >> 8) & 0xFFu) * a + ((d >> 8) & 0xFFu) * ia + 127u;
    rb = ((rb + 0x10001u + ((rb >> 8) & 0xFF00FFu)) >> 8) & 0xFF00FFu;
    return rb | ((gg + 1u + (gg >> 8)) & 0xFF00u);
}

/* Remembers the colour under later texts */
static void cells_fill(RataUiGpu* g, RECT clip, RECT r, uint32_t rgb, uint32_t a) {
    int x0 = (imax(r.left, clip.left) + 3) >> 3, x1 = imin((imin(r.right, clip.right) + 3) >> 3, g->cw);
    int y0 = (imax(r.top, clip.top) + 3) >> 3,   y1 = imin((imin(r.bottom, clip.bottom) + 3) >> 3, g->ch);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    for (int y = y0; y < y1; ++y) {
        uint32_t* c = g->cells + (size_t)y * (size_t)g->cw;
        if (a >= 255u) for (int x = x0; x < x1; ++x) c[x] = rgb;
        else           for (int x = x0; x < x1; ++x) c[x] = mix8(c[x], rgb, a);
    }
}

static inline uint32_t cell_at(const RataUiGpu* g, int x, int y) {
    x >>= 3; y >>= 3;
    x = x < 0 ? 0 : (x >= g->cw ? g->cw - 1 : x);
    y = y < 0 ? 0 : (y >= g->ch ? g->ch - 1 : y);
    return g->cells[(size_t)y * (size_t)g->cw + (size_t)x];
}

void rata_uigpu_fill(RataUiGpu* g, RECT clip, RECT r, COLORREF col, float alpha) {
    float a = alpha >= 0.999f ? 1.0f : q255(alpha);
    Inst* i = add(g, clip, r.left, r.top, r.right, r.bottom, K_FILL, bgr(col));
    if (!i) return;
    i->q[0] = a;
    cells_fill(g, clip, r, bgr(col), (uint32_t)(a * 255.0f + 0.5f));
}

void rata_uigpu_round_rect(RataUiGpu* g, RECT clip, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha) {
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    Inst* i = add(g, clip, r.left, r.top, r.right, r.bottom, K_RRECT, bgr(fill));
    if (!i) return;
    i->col2 = bgr(border);
    i->p[0] = 0.5f * (float)(r.left + r.right);
    i->p[1] = 0.5f * (float)(r.top + r.bottom);
    i->p[2] = 0.5f * w - radius;
    i->p[3] = 0.5f * h - radius;
    i->q[0] = radius;
    i->q[1] = border_alpha > 0.001f ? border_alpha : 0.0f;
    cells_fill(g, clip, r, bgr(fill), 255u);
}

void rata_uigpu_shadow(RataUiGpu* g, RECT clip, RECT r, float radius, float spread, float offset_y, float max_alpha) {
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    int   pad = (int)ceilf(spread) + 1;
    Inst* i = add(g, clip, r.left - pad, r.top + (int)floorf(offset_y) - pad, r.right + pad, r.bottom + (int)ceilf(offset_y) + pad, K_SHADOW, 0u);
    if (!i) return;
    i->p[0] = 0.5f * (float)(r.left + r.right);
    i->p[1] = 0.5f * (float)(r.top + r.bottom) + offset_y;
    i->p[2] = 0.5f * w - radius;
    i->p[3] = 0.5f * h - radius;
    i->q[0] = radius;
    i->q[1] = spread;
    i->q[2] = max_alpha;
}

void rata_uigpu_circle(RataUiGpu* g, RECT clip, float cx, float cy, float radius, COLORREF col, float alpha) {
    float e = radius + 0.5f;
    Inst* i = add(g, clip, (int)floorf(cx - e), (int)floorf(cy - e), (int)ceilf(cx + e), (int)ceilf(cy + e), K_CIRCLE, bgr(col));
    if (!i) return;
    i->p[0] = cx; i->p[1] = cy; i->p[2] = radius;
    i->q[0] = alpha > 1.0f ? 1.0f : alpha;
}

void rata_uigpu_paper(RataUiGpu* g, RECT clip, float cx, float cy, float hw, float hh, float ang, float z,
                      COLORREF paper, bool sel, COLORREF sel_col, float shadow) {
    float ca = cosf(ang), sa = sinf(ang), ac = fabsf(ca), as = fabsf(sa);
    float m  = 17.0f * z + 12.0f;         /* the shadow of the lifted corner reaches the farthest */
    float ex = (hw + m) * ac + (hh + m) * as, ey = (hw + m) * as + (hh + m) * ac;
    Inst* i = add(g, clip, (int)floorf(cx - ex), (int)floorf(cy - ey), (int)ceilf(cx + ex), (int)ceilf(cy + ey), K_PAPER, bgr(paper));
    if (!i) return;
    i->col2 = bgr(sel_col);
    i->p[0] = cx;  i->p[1] = cy; i->p[2] = hw; i->p[3] = hh;
    i->q[0] = ang; i->q[1] = z;  i->q[2] = sel ? 1.0f : 0.0f; i->q[3] = shadow;
    /* Under the text: the paper from top to bottom, without its folds */
    for (int y = i->box[1] >> 3; y <= (i->box[3] - 1) >> 3 && y < g->ch; ++y) {
        for (int x = i->box[0] >> 3; x <= (i->box[2] - 1) >> 3 && x < g->cw; ++x) {
            int   px = x * CELL + CELL / 2, py = y * CELL + CELL / 2;
            float dx = (float)px + 0.5f - cx, dy = (float)py + 0.5f - cy, v = dy * ca - dx * sa;
            if (px < i->box[0] || py < i->box[1] || px >= i->box[2] || py >= i->box[3] ||
                fabsf(dx * ca + dy * sa) > hw || fabsf(v) > hh) continue;
            float f = (1.04f - 0.10f * (v + hh) / (2.0f * hh)) * (v < 9.0f * z - hh ? 0.965f : 1.0f);
            int   r = imin((int)((float)GetRValue(paper) * f), 255), gg = imin((int)((float)GetGValue(paper) * f), 255), b = imin((int)((float)GetBValue(paper) * f), 255);
            g->cells[(size_t)y * (size_t)g->cw + (size_t)x] = bgr(RGB(r, gg, b));
        }
    }
}

/* One stroke through all the points, drawn tile by tile: in each tile the shader takes the nearest
   of the pieces that reach it, so joints are round and nothing is covered twice */
void rata_uigpu_stroke(RataUiGpu* g, RECT clip, const float* xy, int n, float thickness, COLORREF col, float alpha) {
    if (n < 1) return;
    float reach = 0.5f * thickness + 0.5f;
    if (alpha > 1.0f) alpha = 1.0f;
    float fx0 = xy[0], fx1 = xy[0], fy0 = xy[1], fy1 = xy[1];
    for (int k = 1; k < n; ++k) {
        fx0 = fminf(fx0, xy[2 * k]);     fx1 = fmaxf(fx1, xy[2 * k]);
        fy0 = fminf(fy0, xy[2 * k + 1]); fy1 = fmaxf(fy1, xy[2 * k + 1]);
    }
    if (!(fx1 - fx0 < 1e6f) || !(fy1 - fy0 < 1e6f) || fx1 < -1e6f || fx0 > 1e6f || fy1 < -1e6f || fy0 > 1e6f) return;
    int x0 = imax((int)floorf(fx0 - reach), clip.left), x1 = imin((int)ceilf(fx1 + reach), clip.right);
    int y0 = imax((int)floorf(fy0 - reach), clip.top),  y1 = imin((int)ceilf(fy1 + reach), clip.bottom);
    if (x0 >= x1 || y0 >= y1) return;
    if (n <= 2 && ((x1 - x0) * (y1 - y0) <= 4096 || imin(x1 - x0, y1 - y0) <= 12)) {
        const float* e = n == 2 ? xy + 2 : xy;
        Inst* i = add(g, clip, x0, y0, x1, y1, K_LINE, bgr(col));
        if (!i) return;
        i->p[0] = xy[0]; i->p[1] = xy[1]; i->p[2] = e[0]; i->p[3] = e[1];
        i->q[0] = alpha;
        i->q[1] = 0.5f * thickness;
        return;
    }
    int tx0 = x0 / TILE, tx1 = (x1 - 1) / TILE, ty0 = y0 / TILE, ty1 = (y1 - 1) / TILE;
    int tw = tx1 - tx0 + 1, th = ty1 - ty0 + 1;
    if (!grow((void**)&g->head, &g->cap_head, tw * th, sizeof(int))) return;
    memset(g->head, 0xFF, (size_t)tw * (size_t)th * sizeof(int));
    int   n_link = 0;
    float far_r = reach + 0.7072f * (float)TILE;
    for (int k = 0; k + 1 < n || k == 0; ++k) {
        const float* a = xy + 2 * k;
        const float* b = n > 1 ? a + 2 : a;
        int sx0 = imax((int)floorf(fminf(a[0], b[0]) - reach), x0), sx1 = imin((int)ceilf(fmaxf(a[0], b[0]) + reach), x1);
        int sy0 = imax((int)floorf(fminf(a[1], b[1]) - reach), y0), sy1 = imin((int)ceilf(fmaxf(a[1], b[1]) + reach), y1);
        if (sx0 >= sx1 || sy0 >= sy1) continue;
        int ax0 = sx0 / TILE, ax1 = (sx1 - 1) / TILE, ay0 = sy0 / TILE, ay1 = (sy1 - 1) / TILE;
        bool big = (ax1 - ax0 + 1) * (ay1 - ay0 + 1) > 4;
        float vx = b[0] - a[0], vy = b[1] - a[1], l2 = vx * vx + vy * vy;
        for (int ty = ay0; ty <= ay1; ++ty) {
            for (int tx = ax0; tx <= ax1; ++tx) {
                if (big) {
                    float px = ((float)tx + 0.5f) * (float)TILE - a[0], py = ((float)ty + 0.5f) * (float)TILE - a[1];
                    float t = fminf(fmaxf((px * vx + py * vy) / l2, 0.0f), 1.0f);
                    px -= t * vx; py -= t * vy;
                    if (px * px + py * py > far_r * far_r) continue;
                }
                if (n_link == g->cap_link && !grow((void**)&g->link, &g->cap_link, n_link + 1, sizeof(*g->link))) return;
                int* hd = &g->head[(ty - ty0) * tw + tx - tx0];
                g->link[n_link][0] = k;
                g->link[n_link][1] = *hd;
                *hd = n_link++;
            }
        }
    }
    if (!grow((void**)&g->seg, &g->cap_seg, g->n_seg + n_link, 4 * sizeof(float))) return;
    RECT box = { x0, y0, x1, y1 };
    for (int ty = 0; ty < th; ++ty) {
        for (int tx = 0; tx < tw; ++tx) {
            int l = g->head[ty * tw + tx];
            if (l < 0) continue;
            int off = g->n_seg;
            for (; l >= 0; l = g->link[l][1]) {
                const float* a = xy + 2 * g->link[l][0];
                const float* b = n > 1 ? a + 2 : a;
                float* o = g->seg + 4 * (size_t)g->n_seg++;
                o[0] = a[0]; o[1] = a[1]; o[2] = b[0]; o[3] = b[1];
            }
            int bx = (tx0 + tx) * TILE, by = (ty0 + ty) * TILE;
            Inst* i = add(g, box, bx, by, bx + TILE, by + TILE, K_STROKE, bgr(col));
            if (!i) continue;
            i->q[0] = alpha;
            i->q[1] = 0.5f * thickness;
            i->q[2] = (float)off;
            i->q[3] = (float)(g->n_seg - off);
        }
    }
}

/* Pixels one by one: those that follow each other in a row share an instance */
void rata_uigpu_px(RataUiGpu* g, RECT clip, int x, int y, COLORREF col, int a255) {
    if (x < clip.left || y < clip.top || x >= clip.right || y >= clip.bottom || a255 <= 0) return;
    if (g->n_px == g->cap_px && !grow((void**)&g->px, &g->cap_px, g->n_px + 1, sizeof(uint32_t))) return;
    uint32_t c = bgr(col);
    if (y != g->run_y || x != g->run_x1) {
        Inst* i = add(g, clip, x, y, x + 1, y + 1, K_PIXELS, 0u);
        if (!i) return;
        i->p[0] = (float)x; i->p[1] = (float)y;
        i->q[2] = (float)g->n_px;
        i->q[3] = 0.0f;
        g->run_y = y;
    } else {
        g->inst[g->n_inst - 1].box[2]++;
    }
    g->run_x1 = x + 1;
    g->px[g->n_px++] = ((uint32_t)a255 << 24) | c;
    if ((x & 7) == 4 && (y & 7) == 4) {
        uint32_t* cell = &g->cells[(size_t)(y >> 3) * (size_t)g->cw + (size_t)(x >> 3)];
        *cell = mix8(*cell, c, (uint32_t)a255);
    }
}

uint32_t* rata_uigpu_pixels(RataUiGpu* g, RECT r) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return NULL;
    g->run_y = -1;
    return grow((void**)&g->px, &g->cap_px, g->n_px + w * h, sizeof(uint32_t)) ? g->px + g->n_px : NULL;
}

void rata_uigpu_pixels_draw(RataUiGpu* g, RECT clip, RECT r) {
    int w = r.right - r.left, h = r.bottom - r.top;
    Inst* i = add(g, clip, r.left, r.top, r.right, r.bottom, K_PIXELS, 0u);
    if (!i) return;
    uint32_t* p = g->px + g->n_px;
    for (int k = 0; k < w * h; ++k) p[k] |= 0xFF000000u;
    i->p[0] = (float)r.left; i->p[1] = (float)r.top;
    i->q[2] = (float)g->n_px;
    i->q[3] = (float)w;
    g->n_px += w * h;
}

void rata_uigpu_picture(RataUiGpu* g, RECT clip, RECT vp, const uint32_t* px, int w, int h, uint32_t version,
                        float ox, float oy, float step, int a255) {
    if (!g->pic.tex || g->pic_px != px || g->pic.w != w || g->pic.h != h || g->pic_ver != version) {
        flush(g);
        REL(ID3D11ShaderResourceView, g->pic.srv);
        REL(ID3D11Texture2D, g->pic.tex);
        if (!make_tex(&g->d, &g->pic, w, h, px)) return;
        g->pic_px  = px;
        g->pic_ver = version;
    }
    Inst* i = add(g, clip, vp.left, vp.top, vp.right, vp.bottom, K_PICTURE, 0u);
    if (!i) return;
    i->p[0] = (float)vp.left; i->p[1] = (float)vp.top;
    i->q[0] = ox; i->q[1] = oy; i->q[2] = step;
    i->q[3] = (float)a255 / 255.0f;
    for (int y = imax(clip.top, vp.top) >> 3; y < g->ch; ++y) {
        int py = y * CELL + CELL / 2;
        if (py < imax(clip.top, vp.top)) continue;
        if (py >= imin(clip.bottom, vp.bottom)) break;
        int sy = imin(imax((int)(oy + (float)(py - vp.top) * step), 0), h - 1);
        for (int x = (imax(clip.left, vp.left) + 3) >> 3; x < g->cw; ++x) {
            int qx = x * CELL + CELL / 2;
            if (qx >= imin(clip.right, vp.right)) break;
            uint32_t t = px[(size_t)sy * (size_t)w + (size_t)imin(imax((int)(ox + (float)(qx - vp.left) * step), 0), w - 1)];
            uint32_t* c = &g->cells[(size_t)y * (size_t)g->cw + (size_t)x];
            *c = mix8(*c, t & 0xFFFFFFu, ((t >> 24) * (uint32_t)a255 + 127u) / 255u);
        }
    }
}

/* ---- Masks and text -------------------------------------------------------------------- */

typedef struct MaskKey { uint32_t kind, zero; uint64_t key; } MaskKey;

bool rata_uigpu_mask_draw(RataUiGpu* g, RECT clip, uint64_t key, int x, int y, COLORREF col, float alpha) {
    MaskKey  k = { 1u, 0u, key };
    uint32_t hash, slot;
    KeyEnt*  e = key_find(g, &k, sizeof(k), &hash, &slot);
    if (!e) return false;
    if (e->ink < 0) return true;
    const Ink* m = &g->ink[e->ink];
    Inst* i = add(g, clip, x, y, x + m->w, y + m->h, K_MASK, bgr(col));
    if (!i) return true;
    i->p[0] = (float)(m->ax - x);
    i->p[1] = (float)(m->ay - y);
    i->q[0] = alpha > 1.0f ? 1.0f : alpha;
    return true;
}

bool rata_uigpu_mask_put(RataUiGpu* g, uint64_t key, const float* cov, int w, int h) {
    if (w <= 0 || h <= 0 || w > 500 || h > 500 || !scratch(g, w, h)) return false;
    int ax = 0, ay = 0;
    if (g->n_keys >= KEY_SLOTS * 3 / 4 || g->n_ink >= INK_MAX || !atlas_room(g, w, h, &ax, &ay)) {
        text_restart(g);
        if (!atlas_room(g, w, h, &ax, &ay)) return false;
    }
    MaskKey  k = { 1u, 0u, key };
    uint32_t hash, slot;
    if (key_find(g, &k, sizeof(k), &hash, &slot)) return true;
    KeyEnt* e = key_add(g, &k, sizeof(k), hash, slot);
    if (!e) return false;
    GdiFlush();
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) g->spx[(size_t)y * (size_t)g->sw + (size_t)x] = (uint32_t)(cov[y * w + x] * 255.0f + 0.5f) * 0x10101u;
    atlas_put(g, ax, ay, w, h, g->spx, g->sw);
    for (int y = 0; y < h; ++y) memset(g->spx + (size_t)y * (size_t)g->sw, 0, (size_t)w * 4u);
    g->ink[g->n_ink] = (Ink){ (int16_t)ax, (int16_t)ay, (int16_t)w, (int16_t)h, 0, 0, -1 };
    e->ink = g->n_ink++;
    return true;
}

static void ink_draw(RataUiGpu* g, RECT clip, int32_t ink, int x, int y, uint32_t rgb, bool grey) {
    for (; ink >= 0; ink = g->ink[ink].next) {
        const Ink* k = &g->ink[ink];
        int bx = x + k->dx, by = y + k->dy;
        Inst* i = add(g, clip, bx, by, bx + k->w, by + k->h, grey ? K_TEXT_GREY : K_TEXT_CT, rgb);
        if (!i) continue;
        i->col2 = cell_at(g, (i->box[0] + i->box[2]) >> 1, (i->box[1] + i->box[3]) >> 1);
        i->p[0] = (float)(k->ax - bx);
        i->p[1] = (float)(k->ay - by);
    }
}

/* Letters that stand alone in GDI's layout: their bitmaps can be put side by side */
static bool plain_text(const wchar_t* t, int n) {
    for (int i = 0; i < n; ++i) if (t[i] < 32 || t[i] > 255 || (t[i] >= 127 && t[i] <= 160) || t[i] == 173) return false;
    return true;
}

static bool glyph_make(RataUiGpu* g, UiFont* f, int c) {
    int pad = f->height, w = f->adv[c] + 2 * pad, h = f->height + 8;
    if (!scratch(g, w, h)) return false;
    HGDIOBJ of = SelectObject(g->dc, f->h);
    wchar_t ch = (wchar_t)c;
    TextOutW(g->dc, pad, 4, &ch, 1);
    int32_t first;
    bool ok = ink_take(g, w, h, pad, 4, &first);
    SelectObject(g->dc, of);
    if (ok) f->glyph[c] = first + 2;
    return ok;
}

/* From letter a to the next one, b (0: none, or not kerned) */
static int advance(RataUiGpu* g, UiFont* f, int a, int b) {
    if (!b) return f->adv[a];
    int8_t* k = &f->kern[a][b];
    if (*k == KERN_ASK) {
        wchar_t t[2] = { (wchar_t)a, (wchar_t)b };
        RECT r = { 0, 0, 0, 0 };
        HGDIOBJ of = SelectObject(g->dc, f->h);
        DrawTextW(g->dc, t, 2, &r, DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        SelectObject(g->dc, of);
        *k = (int8_t)imin(imax((int)r.right - f->adv[a] - f->adv[b], -126), 126);
    }
    return f->adv[a] + *k;
}

static void glyphs_draw(RataUiGpu* g, RECT clip, HFONT font, int x, int y, const wchar_t* t, int n, uint32_t rgb, bool kern) {
    UiFont* f = font_of(g, font);
    for (int i = 0; f && i < n && x < clip.right + f->height; ++i) {
        int c = (int)t[i];
        if (x + f->adv[c] + f->height > clip.left) {
            if (!f->glyph[c] && !glyph_make(g, f, c)) {
                text_restart(g);
                f = font_of(g, font);
                if (!f || !glyph_make(g, f, c)) return;
            }
            ink_draw(g, clip, f->glyph[c] - 2, x, y, rgb, f->grey);
        }
        x += advance(g, f, c, kern && i + 1 < n ? (int)t[i + 1] : 0);
    }
}

/* A whole text as GDI draws it, kept under everything that decides its look */
typedef struct TextKey {
    uint32_t kind;        /* 2: DrawText at the origin, unclipped; 3: DrawText in rw x rh; 4: TextOut turned by m */
    uint32_t fmt;
    HFONT    font;
    int32_t  rw, rh;
    float    m[6];
    wchar_t  t[1024];
} TextKey;

static KeyEnt* text_entry(RataUiGpu* g, TextKey* k, int n) {
    uint32_t len = (uint32_t)(offsetof(TextKey, t) + (size_t)n * sizeof(wchar_t)), hash, slot;
    for (int pass = 0; pass < 2; ++pass) {
        UiFont* f = font_of(g, k->font);   /* first: it may clear the caches */
        KeyEnt* e = key_find(g, k, len, &hash, &slot);
        if (e) return e;
        if (g->n_keys >= KEY_SLOTS * 3 / 4) { text_restart(g); continue; }
        if (!f || !scratch(g, 512, 64)) return NULL;
        HGDIOBJ of = SelectObject(g->dc, k->font);
        RECT    r = { 0, 0, k->rw, k->rh };
        int     pad = f->height, w, h;
        SIZE    sz = { 0, 0 };
        if (k->kind == 2) {
            DrawTextW(g->dc, k->t, n, &r, k->fmt | DT_CALCRECT);
            sz.cx = r.right - r.left;
            sz.cy = r.bottom - r.top;
        } else if (k->kind == 4) {
            GetTextExtentPoint32W(g->dc, k->t, n, &sz);
        }
        int ox = pad, oy = pad;
        if (k->kind == 4) {   /* the box the turned text may touch */
            float lo_x = 0, hi_x = 0, lo_y = 0, hi_y = 0;
            for (int c = 1; c < 4; ++c) {
                float tx = (c & 1) ? (float)sz.cx : 0.0f, ty = (c & 2) ? (float)sz.cy : 0.0f;
                float qx = k->m[0] * tx + k->m[2] * ty, qy = k->m[1] * tx + k->m[3] * ty;
                lo_x = fminf(lo_x, qx); hi_x = fmaxf(hi_x, qx);
                lo_y = fminf(lo_y, qy); hi_y = fmaxf(hi_y, qy);
            }
            pad = (int)ceilf((float)f->height * fmaxf(1.0f, fabsf(k->m[0]) + fabsf(k->m[1]))) + 2;
            ox = pad - (int)floorf(lo_x);
            oy = pad - (int)floorf(lo_y);
            w = (int)ceilf(hi_x - lo_x) + 2 * pad + 2;
            h = (int)ceilf(hi_y - lo_y) + 2 * pad + 2;
        } else {
            w = (k->kind == 2 ? (int)sz.cx : k->rw) + 2 * pad;
            h = (k->kind == 2 ? (int)sz.cy : k->rh) + 2 * pad;
        }
        if (w > 8192 || h > 8192 || !scratch(g, w, h)) { SelectObject(g->dc, of); return NULL; }
        if (k->kind == 4) {
            SetGraphicsMode(g->dc, GM_ADVANCED);
            XFORM xf = { k->m[0], k->m[1], k->m[2], k->m[3], k->m[4] + (float)ox, k->m[5] + (float)oy };
            SetWorldTransform(g->dc, &xf);
            TextOutW(g->dc, 0, 0, k->t, n);
            ModifyWorldTransform(g->dc, NULL, MWT_IDENTITY);
            SetGraphicsMode(g->dc, GM_COMPATIBLE);
        } else {
            r = (RECT){ ox, oy, ox + (k->kind == 2 ? (int)sz.cx : k->rw), oy + (k->kind == 2 ? (int)sz.cy : k->rh) };
            DrawTextW(g->dc, k->t, n, &r, k->fmt | (k->kind == 2 ? DT_NOCLIP : 0u));
        }
        SelectObject(g->dc, of);
        int32_t first;
        if (!ink_take(g, w, h, ox, oy, &first)) { text_restart(g); continue; }
        e = key_add(g, k, len, hash, slot);
        if (!e) return NULL;
        e->ink   = first;
        e->ext_w = (int)sz.cx;
        e->ext_h = (int)sz.cy;
        return e;
    }
    return NULL;
}

void rata_uigpu_text(RataUiGpu* g, RECT clip, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt) {
    int n = (int)wcslen(txt);
    UiFont* f = font_of(g, font);
    if (n <= 0 || !f) return;
    uint32_t rgb = bgr(col);
    int rw = r.right - r.left, rh = r.bottom - r.top;
    RECT rc;
    if (!IntersectRect(&rc, &clip, &r)) { if (!(fmt & DT_NOCLIP)) return; rc = clip; }
    if (fmt & DT_NOCLIP) rc = clip;
    if (n > 1023) n = 1023;
    static TextKey k;      /* the head is cleared in full: it is compared as bytes */
    memset(&k, 0, offsetof(TextKey, t));
    k.font = font;
    if (fmt & DT_SINGLELINE) {
        int w = 0, h = f->height;
        bool plain = plain_text(txt, n);
        KeyEnt* e = NULL;
        if (plain) {
            for (int i = 0; i < n; ++i) w += advance(g, f, (int)txt[i], i + 1 < n ? (int)txt[i + 1] : 0);
        } else {
            k.kind = 2;
            k.fmt  = DT_SINGLELINE | DT_NOPREFIX;
            memcpy(k.t, txt, (size_t)n * sizeof(wchar_t));
            e = text_entry(g, &k, n);
            if (!e) return;
            w = e->ext_w;
            h = e->ext_h;
        }
        if (w <= rw || !(fmt & DT_END_ELLIPSIS)) {
            int x = (fmt & DT_CENTER) ? r.left + (rw - w) / 2 : (fmt & DT_RIGHT) ? r.right - w : r.left;
            int y = (fmt & DT_VCENTER) ? r.top + (rh - h) / 2 : (fmt & DT_BOTTOM) ? r.bottom - h : r.top;
            if (plain) glyphs_draw(g, rc, font, x, y, txt, n, rgb, true);
            else       ink_draw(g, rc, e->ink, x, y, rgb, font_of(g, font)->grey);
            return;
        }
    }
    if (rw <= 0 || rh <= 0) return;
    k.kind = 3;
    k.fmt  = fmt;
    k.rw   = rw;
    k.rh   = rh;
    memcpy(k.t, txt, (size_t)n * sizeof(wchar_t));
    KeyEnt* e = text_entry(g, &k, n);
    f = e ? font_of(g, font) : NULL;
    if (f) ink_draw(g, rc, e->ink, r.left, r.top, rgb, f->grey);
}

void rata_uigpu_text_out(RataUiGpu* g, RECT clip, int x, int y, const wchar_t* txt, int n, COLORREF col, HFONT font) {
    if (n > 0 && plain_text(txt, n)) { glyphs_draw(g, clip, font, x, y, txt, n, bgr(col), false); return; }
    rata_uigpu_text_turned(g, clip, NULL, x, y, txt, n, col, font);
}

void rata_uigpu_text_turned(RataUiGpu* g, RECT clip, const XFORM* m, int x, int y, const wchar_t* txt, int n, COLORREF col, HFONT font) {
    if (n <= 0) return;
    if (n > 1023) n = 1023;
    static TextKey k;
    memset(&k, 0, offsetof(TextKey, t));
    k.kind = 4;
    k.font = font;
    k.m[0] = k.m[3] = 1.0f;
    float fx = (float)x, fy = (float)y;
    if (m) {
        k.m[0] = m->eM11; k.m[1] = m->eM12; k.m[2] = m->eM21; k.m[3] = m->eM22;
        fx = m->eM11 * (float)x + m->eM21 * (float)y + m->eDx;
        fy = m->eM12 * (float)x + m->eM22 * (float)y + m->eDy;
    }
    float ix = floorf(fx), iy = floorf(fy);
    k.m[4] = fx - ix;
    k.m[5] = fy - iy;
    memcpy(k.t, txt, (size_t)n * sizeof(wchar_t));
    KeyEnt* e = text_entry(g, &k, n);
    UiFont* f = e ? font_of(g, font) : NULL;
    if (f) ink_draw(g, clip, e->ink, (int)ix, (int)iy, bgr(col), f->grey);
}

/* ---- Drawing --------------------------------------------------------------------------- */

static bool buf_put(RataUiGpu* g, UiBuf* b, const void* data, size_t bytes, DXGI_FORMAT fmt, UINT elem) {
    if (!bytes) return true;
    if (b->cap < bytes) {
        REL(ID3D11ShaderResourceView, b->srv);
        REL(ID3D11Buffer, b->buf);
        b->cap = 65536u;
        while (b->cap < bytes) b->cap *= 2u;
        D3D11_BUFFER_DESC bd;
        memset(&bd, 0, sizeof(bd));
        bd.ByteWidth      = b->cap;
        bd.Usage          = D3D11_USAGE_DYNAMIC;
        bd.BindFlags      = fmt ? D3D11_BIND_SHADER_RESOURCE : D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd;
        memset(&vd, 0, sizeof(vd));
        vd.Format        = fmt;
        vd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        vd.Buffer.NumElements = fmt ? b->cap / elem : 0u;
        if (FAILED(ID3D11Device_CreateBuffer(g->d.dev, &bd, NULL, &b->buf)) ||
            (fmt && FAILED(ID3D11Device_CreateShaderResourceView(g->d.dev, (ID3D11Resource*)b->buf, &vd, &b->srv)))) {
            REL(ID3D11Buffer, b->buf);
            b->cap = 0;
            return false;
        }
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ID3D11DeviceContext_Map(g->d.ctx, (ID3D11Resource*)b->buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, data, bytes);
    ID3D11DeviceContext_Unmap(g->d.ctx, (ID3D11Resource*)b->buf, 0);
    return true;
}

static void flush(RataUiGpu* g) {
    if (g->n_inst && !g->lost) {
        ID3D11DeviceContext* c = g->d.ctx;
        if (buf_put(g, &g->b_inst, g->inst, (size_t)g->n_inst * sizeof(Inst), DXGI_FORMAT_UNKNOWN, 0) &&
            buf_put(g, &g->b_seg, g->seg, (size_t)g->n_seg * 16u, DXGI_FORMAT_R32G32B32A32_FLOAT, 16) &&
            buf_put(g, &g->b_px, g->px, (size_t)g->n_px * 4u, DXGI_FORMAT_R32_UINT, 4)) {
            UINT stride = sizeof(Inst), off = 0;
            D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)g->w, (float)g->h, 0.0f, 1.0f };
            ID3D11ShaderResourceView* sv[4] = { g->d.atlas.srv, g->b_seg.srv, g->b_px.srv, g->pic.srv };
            ID3D11DeviceContext_IASetInputLayout(c, g->d.il);
            ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            ID3D11DeviceContext_IASetVertexBuffers(c, 0, 1, &g->b_inst.buf, &stride, &off);
            ID3D11DeviceContext_VSSetShader(c, g->d.vs, NULL, 0);
            ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 1, &g->d.cb);
            ID3D11DeviceContext_RSSetState(c, g->d.rs);
            ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
            ID3D11DeviceContext_PSSetShader(c, g->d.ps, NULL, 0);
            ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &g->d.cb);
            ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, sv);
            ID3D11DeviceContext_OMSetBlendState(c, g->d.bs, NULL, 0xFFFFFFFFu);
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g->rtv, NULL);
            ID3D11DeviceContext_DrawInstanced(c, 4, (UINT)g->n_inst, 0, 0);
        } else {
            g->lost = true;
        }
    }
    g->n_inst = g->n_seg = g->n_px = 0;
    g->run_y = -1;
}

bool rata_uigpu_keep(RataUiGpu* g, int slot, RECT r) {
    UiKeep* k = &g->keep[slot];
    k->valid = false;
    r.left = imax(r.left, 0); r.top = imax(r.top, 0); r.right = imin(r.right, g->w); r.bottom = imin(r.bottom, g->h);
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    flush(g);
    if (!k->tex || k->tw != w || k->th != h) {
        REL(ID3D11Texture2D, k->tex);
        D3D11_TEXTURE2D_DESC td;
        ID3D11Texture2D_GetDesc(g->target, &td);
        td.Width     = (UINT)w;
        td.Height    = (UINT)h;
        td.Usage     = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = 0;
        td.CPUAccessFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g->d.dev, &td, NULL, &k->tex))) return false;
        k->tw = w;
        k->th = h;
    }
    size_t nc = (size_t)g->cw * (size_t)g->ch * 4u;
    uint32_t* c = (uint32_t*)realloc(k->cells, nc);
    if (!c) return false;
    memcpy(c, g->cells, nc);
    k->cells = c;
    D3D11_BOX b = { (UINT)r.left, (UINT)r.top, 0, (UINT)r.right, (UINT)r.bottom, 1 };
    ID3D11DeviceContext_CopySubresourceRegion(g->d.ctx, (ID3D11Resource*)k->tex, 0, 0, 0, 0, (ID3D11Resource*)g->target, 0, &b);
    k->r = r;
    k->valid = true;
    return true;
}

bool rata_uigpu_restore(RataUiGpu* g, int slot) {
    UiKeep* k = &g->keep[slot];
    if (!k->valid) return false;
    flush(g);
    ID3D11DeviceContext_CopySubresourceRegion(g->d.ctx, (ID3D11Resource*)g->target, 0, (UINT)k->r.left, (UINT)k->r.top, 0, (ID3D11Resource*)k->tex, 0, NULL);
    for (int y = k->r.top >> 3; y < imin((k->r.bottom + 3) >> 3, g->ch); ++y) {
        int x0 = k->r.left >> 3, x1 = imin((k->r.right + 3) >> 3, g->cw);
        if (x1 > x0) memcpy(g->cells + (size_t)y * (size_t)g->cw + x0, k->cells + (size_t)y * (size_t)g->cw + x0, (size_t)(x1 - x0) * 4u);
    }
    return true;
}

/* ---- Window ---------------------------------------------------------------------------- */

static void target_free(RataUiGpu* g) {
    if (g->d.ctx) ID3D11DeviceContext_ClearState(g->d.ctx);
    REL(ID3D11RenderTargetView, g->rtv);
    REL(ID3D11Texture2D, g->target);
    for (int i = 0; i < RATA_UIGPU_KEEP; ++i) g->keep[i].valid = false;
    g->w = g->h = 0;
}

static void drop_device(RataUiGpu* g) {
    target_free(g);
    for (int i = 0; i < RATA_UIGPU_KEEP; ++i) REL(ID3D11Texture2D, g->keep[i].tex);
    UiBuf* b[3] = { &g->b_inst, &g->b_seg, &g->b_px };
    for (int i = 0; i < 3; ++i) {
        REL(ID3D11ShaderResourceView, b[i]->srv);
        REL(ID3D11Buffer, b[i]->buf);
        b[i]->cap = 0;
    }
    REL(ID3D11ShaderResourceView, g->pic.srv);
    REL(ID3D11Texture2D, g->pic.tex);
    REL(IDXGISwapChain1, g->sc);
    dev_free(&g->d);
    text_clear(g);
    g->n_inst = g->n_seg = g->n_px = 0;
    g->ready = g->lost = false;
}

/* Without a device: the next try, later each time */
static void try_later(RataUiGpu* g) {
    g->backoff  = g->backoff ? (g->backoff < 60000u ? g->backoff * 2u : 60000u) : 250u;
    g->retry_at = GetTickCount64() + g->backoff;
}

static bool target_make(RataUiGpu* g, int w, int h) {
    target_free(g);
    if (!g->sc) {
        DXGI_SWAP_CHAIN_DESC1 sd;
        memset(&sd, 0, sizeof(sd));
        sd.Width            = (UINT)w;
        sd.Height           = (UINT)h;
        sd.Format           = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount      = 1;
        sd.SwapEffect       = DXGI_SWAP_EFFECT_SEQUENTIAL;   /* the picture stays in the buffer: only changes are drawn */
        if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(g->d.fac, (IUnknown*)g->d.dev, g->hwnd, &sd, NULL, NULL, &g->sc))) return false;
        IDXGIFactory2_MakeWindowAssociation(g->d.fac, g->hwnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_PRINT_SCREEN);
    } else if (FAILED(IDXGISwapChain1_ResizeBuffers(g->sc, 1, (UINT)w, (UINT)h, DXGI_FORMAT_B8G8R8A8_UNORM, 0))) {
        return false;
    }
    if (FAILED(IDXGISwapChain1_GetBuffer(g->sc, 0, &IID_ID3D11Texture2D, (void**)&g->target)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g->d.dev, (ID3D11Resource*)g->target, NULL, &g->rtv))) return false;
    int cw = (w + 7) >> 3, ch = (h + 7) >> 3;
    uint32_t* c = (uint32_t*)realloc(g->cells, (size_t)cw * (size_t)ch * 4u);
    if (!c) return false;
    memset(c, 0, (size_t)cw * (size_t)ch * 4u);
    g->cells = c;
    g->cw = cw;
    g->ch = ch;
    g->w = w;
    g->h = h;
    return true;
}

RataUiGpu* rata_uigpu_open(HWND hwnd) {
    char env[8] = "";
    if (GetEnvironmentVariableA("RATA_UIGPU", env, sizeof(env)) == 1 && env[0] == '0') return NULL;
    RataUiGpu* g = (RataUiGpu*)calloc(1, sizeof(RataUiGpu));
    if (!g) return NULL;
    g->hwnd  = hwnd;
    g->run_y = -1;
    g->ink   = (Ink*)malloc(INK_MAX * sizeof(Ink));
    g->keys  = (KeyEnt*)calloc(KEY_SLOTS, sizeof(KeyEnt));
    if (!g->ink || !g->keys) { rata_uigpu_close(g); return NULL; }
    return g;
}

void rata_uigpu_close(RataUiGpu* g) {
    if (!g) return;
    if (g->thread) { WaitForSingleObject(g->thread, INFINITE); CloseHandle(g->thread); }
    drop_device(g);
    if (g->dc) {
        if (g->bmp0) { SelectObject(g->dc, g->bmp0); DeleteObject(g->bmp); }
        DeleteDC(g->dc);
    }
    for (int i = 0; i < RATA_UIGPU_KEEP; ++i) free(g->keep[i].cells);
    free(g->inst); free(g->seg); free(g->px); free(g->cells); free(g->head); free(g->link);
    free(g->ink); free(g->keys); free(g->arena);
    free(g);
}

bool rata_uigpu_begin(RataUiGpu* g, int w, int h, bool* fresh) {
    *fresh = false;
    if (g->thread) {
        if (!InterlockedCompareExchange(&g->built, 0, 0)) return false;
        WaitForSingleObject(g->thread, INFINITE);      /* only its last line is left */
        CloseHandle(g->thread);
        g->thread = NULL;
        g->mon    = g->mon_build;
        g->ready  = g->d.dev != NULL;
        if (!g->ready) try_later(g);
    }
    if (GetSystemMetrics(SM_REMOTESESSION)) {
        if (g->ready) drop_device(g);
        return false;
    }
    HMONITOR mon = MonitorFromWindow(g->hwnd, MONITOR_DEFAULTTONEAREST);
    if (g->ready && mon != g->mon) {
        /* Another screen: another GPU may be driving it */
        IDXGIFactory2* fac = NULL;
        bool same = false;
        if (SUCCEEDED(CreateDXGIFactory1(&IID_IDXGIFactory2, (void**)&fac))) {
            DXGI_ADAPTER_DESC1 ad;
            IDXGIAdapter1* a = adapter_of(fac, mon, &ad);
            same = a && memcmp(&ad.AdapterLuid, &g->d.luid, sizeof(LUID)) == 0;
            if (a) IDXGIAdapter1_Release(a);
            IDXGIFactory2_Release(fac);
        }
        g->mon = mon;
        if (!same) { drop_device(g); g->retry_at = 0; }
    }
    if (!g->ready) {
        if (!IsWindowVisible(g->hwnd) || GetTickCount64() < g->retry_at) return false;
        g->mon_build = mon;
        g->built  = 0;
        g->thread = CreateThread(NULL, 0, build_thread, g, 0, NULL);
        if (!g->thread) try_later(g);
        return false;
    }
    if (!g->target || g->w != w || g->h != h) {
        if (!target_make(g, w, h)) { drop_device(g); try_later(g); return false; }
        *fresh = true;
    }
    UINT con = 1400, type = 0;
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &con, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &type, 0);
    if (con != g->contrast || type != g->smooth_type) { text_clear(g); g->contrast = con; g->smooth_type = type; *fresh = true; }
    if (*fresh) {
        /* GDI blends ClearType in the power the user chose, grey letters in one of its own */
        float cb[8] = { 2.0f / (float)w, -2.0f / (float)h, 0.0f, 0.0f, (float)con * 0.001f, 2.3f, 0.0f, 0.0f };
        ID3D11DeviceContext_UpdateSubresource(g->d.ctx, (ID3D11Resource*)g->d.cb, 0, NULL, cb, 0, 0);
    }
    g->frame++;
    return true;
}

bool rata_uigpu_end(RataUiGpu* g, RECT dirty) {
    flush(g);
    RECT all = { 0, 0, g->w, g->h }, r;
    if (!g->lost && IntersectRect(&r, &dirty, &all)) {
        DXGI_PRESENT_PARAMETERS pp;
        memset(&pp, 0, sizeof(pp));
        if (!EqualRect(&r, &all) && !g->unseen) { pp.DirtyRectsCount = 1; pp.pDirtyRects = &r; }
        HRESULT hr = IDXGISwapChain1_Present1(g->sc, 0, 0, &pp);
        if (FAILED(hr)) g->lost = true;
        g->unseen = hr == DXGI_STATUS_OCCLUDED;        /* the next one shows everything */
    }
    if (!g->lost) { if ((g->frame & 1023u) == 0) g->backoff = 0; return true; }
    drop_device(g);
    try_later(g);
    return false;
}
