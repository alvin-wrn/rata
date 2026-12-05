#ifndef COBJMACROS
#define COBJMACROS
#endif
#ifndef CINTERFACE
#define CINTERFACE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "video/rata_gpu.h"

#include <d3d11.h>
#include <d3dcommon.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GPU_SLOTS    RATA_MAX_LAYOUT_LAYERS
#define GPU_CUR_MAX  256
#define GPU_OPT3     (1u << 15) /* D3DCOMPILE_OPTIMIZATION_LEVEL3 */

/* ---- Shaders --------------------------------------------------------------------------
 * One quad per draw, generated from SV_VertexID (no vertex buffer). ps_main samples an
 * image and runs its Video Processors with the same math as the CPU path (rata_screen.c),
 * quantizing to 8 bits after each step like the CPU does; ps_y / ps_uv repeat the CPU's
 * integer BT.709 converter exactly. */
static const char kHlsl[] =
"cbuffer CB : register(b0) {\n"
"    float4 g_dst;\n"      /* NDC x0 y0 x1 y1 */
"    float4 g_src;\n"      /* UV u0 v0 u1 v1 */
"    int4   g_mode;\n"     /* x: 0 image, 1 black, 2 premultiplied cursor; y: fx count */
"    float4 g_fx[8];\n"    /* x: 1 HSL, 2 curve; y: hue/60; z: saturation k; w: lightness k */
"};\n"
"Texture2D    g_tex : register(t0);\n"
"Texture2D    g_lut : register(t1);\n"
"SamplerState g_smp : register(s0);\n"
"struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"VO vs_main(uint id : SV_VertexID) {\n"
"    float2 t = float2((float)(id & 1u), (float)(id >> 1));\n"
"    VO o;\n"
"    o.pos = float4(lerp(g_dst.x, g_dst.z, t.x), lerp(g_dst.y, g_dst.w, t.y), 0.0, 1.0);\n"
"    o.uv  = float2(lerp(g_src.x, g_src.z, t.x), lerp(g_src.y, g_src.w, t.y));\n"
"    return o;\n"
"}\n"
"float hue2rgb(float p, float q, float t) {\n"
"    if (t < 0.0) t += 1.0;\n"
"    if (t > 1.0) t -= 1.0;\n"
"    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;\n"
"    if (t < 0.5) return q;\n"
"    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;\n"
"    return p;\n"
"}\n"
"float3 q8(float3 c) { return floor(saturate(c) * 255.0 + 0.5) / 255.0; }\n"
"float3 run_fx(float3 c) {\n"
"    [loop] for (int k = 0; k < g_mode.y; k++) {\n"
"        float4 f = g_fx[k];\n"
"        if (f.x > 1.5) {\n"
"            int3 i = int3(floor(saturate(c) * 255.0 + 0.5));\n"
"            c = float3(g_lut.Load(int3(i.r, k, 0)).r, g_lut.Load(int3(i.g, k, 0)).r,\n"
"                       g_lut.Load(int3(i.b, k, 0)).r);\n"
"        } else {\n"
"            if (f.y != 0.0 || f.z != 0.0) {\n"
"                float mx = max(c.r, max(c.g, c.b));\n"
"                float mn = min(c.r, min(c.g, c.b));\n"
"                float d  = mx - mn;\n"
"                if (d > 1e-5) {\n"
"                    float l = 0.5 * (mx + mn);\n"
"                    float s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));\n"
"                    float h6;\n"
"                    if (mx == c.r)      h6 = (c.g - c.b) / d + ((c.g < c.b) ? 6.0 : 0.0);\n"
"                    else if (mx == c.g) h6 = (c.b - c.r) / d + 2.0;\n"
"                    else                h6 = (c.r - c.g) / d + 4.0;\n"
"                    h6 += f.y;\n"
"                    h6 -= 6.0 * floor(h6 / 6.0);\n"
"                    if (f.z < 0.0) s *= (1.0 + f.z); else s = s + (1.0 - s) * f.z;\n"
"                    s = saturate(s);\n"
"                    float q  = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s);\n"
"                    float p  = 2.0 * l - q;\n"
"                    float hn = h6 / 6.0;\n"
"                    c = float3(hue2rgb(p, q, hn + 1.0 / 3.0), hue2rgb(p, q, hn),\n"
"                               hue2rgb(p, q, hn - 1.0 / 3.0));\n"
"                }\n"
"            }\n"
"            if (f.w > 0.0)      c += (1.0 - c) * f.w;\n"
"            else if (f.w < 0.0) c *= max(1.0 + f.w, 0.0);\n"
"        }\n"
"        c = q8(c);\n"
"    }\n"
"    return c;\n"
"}\n"
"float4 ps_main(VO i) : SV_Target {\n"
"    if (g_mode.x == 1) return float4(0.0, 0.0, 0.0, 1.0);\n"
"    float4 c = g_tex.Sample(g_smp, i.uv);\n"
"    if (g_mode.x == 2) return c;\n"
"    return float4(run_fx(q8(c.rgb)), 1.0);\n"
"}\n"
"float3 px255(int2 p) { return floor(g_tex.Load(int3(p, 0)).rgb * 255.0 + 0.5); }\n"
"float ps_y(VO i) : SV_Target {\n"
"    float3 c = px255(int2(i.pos.xy));\n"
"    float  y = floor((47.0 * c.r + 157.0 * c.g + 16.0 * c.b + 128.0) / 256.0) + 16.0;\n"
"    return saturate(y / 255.0);\n"
"}\n"
"float2 ps_uv(VO i) : SV_Target {\n"
"    int2   p = int2(i.pos.xy) * 2;\n"
"    float3 s = px255(p) + px255(p + int2(1, 0)) + px255(p + int2(0, 1)) + px255(p + int2(1, 1));\n"
"    float3 a = floor((s + 2.0) / 4.0);\n"
"    float  u = floor((-26.0 * a.r - 86.0 * a.g + 112.0 * a.b + 128.0) / 256.0) + 128.0;\n"
"    float  v = floor((112.0 * a.r - 102.0 * a.g - 10.0 * a.b + 128.0) / 256.0) + 128.0;\n"
"    return saturate(float2(u, v) / 255.0);\n"
"}\n";

typedef HRESULT (WINAPI *PFN_RataD3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*,
                                             ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
                                             ID3DBlob**, ID3DBlob**);

/* Compiled once per process, on first use; the bytecode is shared by every device */
static INIT_ONCE g_sh_once = INIT_ONCE_STATIC_INIT;
static ID3DBlob* g_bc_vs;
static ID3DBlob* g_bc_ps_main;
static ID3DBlob* g_bc_ps_y;
static ID3DBlob* g_bc_ps_uv;
static char      g_err_once[512];   /* compiler failure, kept for every later create */
static __thread char g_err[512];   /* per thread: each encoder creates its own device */

static ID3DBlob* compile_entry(PFN_RataD3DCompile fn, const char* entry, const char* target) {
    ID3DBlob* code = NULL;
    ID3DBlob* err  = NULL;
    HRESULT hr = fn(kHlsl, sizeof(kHlsl) - 1, "rata_gpu", NULL, NULL, entry, target, GPU_OPT3, 0, &code, &err);
    if (FAILED(hr) && !g_err_once[0]) {
        snprintf(g_err_once, sizeof(g_err_once), "%s: %s", entry,
                 err ? (const char*)ID3D10Blob_GetBufferPointer(err) : "compile failed");
    }
    if (err) ID3D10Blob_Release(err);
    if (FAILED(hr)) {
        if (code) ID3D10Blob_Release(code);
        return NULL;
    }
    return code;
}

static BOOL CALLBACK compile_shaders_once(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    (void)once; (void)param; (void)ctx;
    /* System32 only: never pick up a planted copy from the working directory */
    HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    PFN_RataD3DCompile fn = m ? (PFN_RataD3DCompile)(void*)GetProcAddress(m, "D3DCompile") : NULL;
    if (!fn) {
        snprintf(g_err_once, sizeof(g_err_once), "d3dcompiler_47.dll not available");
        return TRUE;
    }
    g_bc_vs      = compile_entry(fn, "vs_main", "vs_4_0");
    g_bc_ps_main = compile_entry(fn, "ps_main", "ps_4_0");
    g_bc_ps_y    = compile_entry(fn, "ps_y",    "ps_4_0");
    g_bc_ps_uv   = compile_entry(fn, "ps_uv",   "ps_4_0");
    /* The module stays loaded: the bytecode no longer needs it, but other devices may */
    return TRUE;
}

/* ---- Device state -------------------------------------------------------------------- */

typedef struct GpuCB {
    float   dst[4];
    float   src[4];
    int32_t mode[4];
    float   fx[RATA_MAX_VFX][4];
} GpuCB;

typedef struct GpuTex {
    ID3D11Texture2D*          tex;
    ID3D11ShaderResourceView* srv;
    int                       w, h;
} GpuTex;

struct RataGpu {
    int                      w, h;
    bool                     ok;
    bool                     bound;
    ID3D11Device*            dev;
    ID3D11DeviceContext*     ctx;
    ID3D11VertexShader*      vs;
    ID3D11PixelShader*       ps_main;
    ID3D11PixelShader*       ps_y;
    ID3D11PixelShader*       ps_uv;
    ID3D11Buffer*            cb;
    ID3D11SamplerState*      smp;
    ID3D11RasterizerState*   rs;
    ID3D11BlendState*        bs_cursor;
    /* Frame being built */
    ID3D11Texture2D*         rt_tex;
    ID3D11RenderTargetView*  rt_rtv;
    ID3D11ShaderResourceView* rt_srv;
    /* NV12 planes and readback */
    ID3D11Texture2D*         y_tex;
    ID3D11RenderTargetView*  y_rtv;
    ID3D11Texture2D*         uv_tex;
    ID3D11RenderTargetView*  uv_rtv;
    /* Two NV12 readback slots: a frame is copied into one while the CPU reads the
       previous one from the other, so the CPU never waits for the GPU (submit/fetch) */
    ID3D11Texture2D*         y_stage[2];
    ID3D11Texture2D*         uv_stage[2];
    int                      stage_next;   /* slot the next submit uses */
    bool                     stage_full[2];
    ID3D11Texture2D*         bgra_stage;
    GpuTex                   scratch;           /* copy of a frame area for post Video Processors */
    GpuTex                   lut;               /* 256 x RATA_MAX_VFX, one Light Curve per row */
    uint8_t                  lut_rows[RATA_MAX_VFX][256];
    GpuTex                   slots[GPU_SLOTS];  /* uploaded views */
    /* Cursor bitmap (premultiplied), rebuilt only when the cursor or its size changes */
    GpuTex                   cur;
    HCURSOR                  cur_handle;
    int                      cur_w, cur_h;
    HDC                      cur_dc;
    HBITMAP                  cur_bmp;
    HBITMAP                  cur_old;
    uint8_t*                 cur_px;
    uint32_t*                cur_premul;
};

const char* rata_gpu_last_error(void) { return g_err; }

static void tex_free(GpuTex* t) {
    if (t->srv) { ID3D11ShaderResourceView_Release(t->srv); t->srv = NULL; }
    if (t->tex) { ID3D11Texture2D_Release(t->tex); t->tex = NULL; }
    t->w = t->h = 0;
}

/* Default-usage shader resource of exactly w x h (recreated when the size changes, so the
   bilinear filter never reaches past the uploaded pixels) */
static bool tex_ensure(RataGpu* g, GpuTex* t, int w, int h, DXGI_FORMAT fmt) {
    if (t->tex && t->w == w && t->h == h) return true;
    tex_free(t);
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width            = (UINT)w;
    d.Height           = (UINT)h;
    d.MipLevels        = 1;
    d.ArraySize        = 1;
    d.Format           = fmt;
    d.SampleDesc.Count = 1;
    d.Usage            = D3D11_USAGE_DEFAULT;
    d.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, &t->tex)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)t->tex, NULL, &t->srv))) {
        tex_free(t);
        g->ok = false;
        return false;
    }
    t->w = w;
    t->h = h;
    return true;
}

static bool make_tex(RataGpu* g, int w, int h, DXGI_FORMAT fmt, UINT bind, D3D11_USAGE usage,
                     UINT cpu, ID3D11Texture2D** out) {
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width            = (UINT)w;
    d.Height           = (UINT)h;
    d.MipLevels        = 1;
    d.ArraySize        = 1;
    d.Format           = fmt;
    d.SampleDesc.Count = 1;
    d.Usage            = usage;
    d.BindFlags        = bind;
    d.CPUAccessFlags   = cpu;
    return SUCCEEDED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, out));
}

static bool format_ok(ID3D11Device* dev, DXGI_FORMAT fmt, UINT need) {
    UINT sup = 0;
    return SUCCEEDED(ID3D11Device_CheckFormatSupport(dev, fmt, &sup)) && (sup & need) == need;
}

static bool create_pipeline(RataGpu* g) {
    if (FAILED(ID3D11Device_CreateVertexShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_vs),
                                               ID3D10Blob_GetBufferSize(g_bc_vs), NULL, &g->vs)) ||
        FAILED(ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_ps_main),
                                              ID3D10Blob_GetBufferSize(g_bc_ps_main), NULL, &g->ps_main)) ||
        FAILED(ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_ps_y),
                                              ID3D10Blob_GetBufferSize(g_bc_ps_y), NULL, &g->ps_y)) ||
        FAILED(ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_ps_uv),
                                              ID3D10Blob_GetBufferSize(g_bc_ps_uv), NULL, &g->ps_uv))) {
        return false;
    }

    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = sizeof(GpuCB);
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(ID3D11Device_CreateBuffer(g->dev, &bd, NULL, &g->cb))) return false;

    D3D11_SAMPLER_DESC sd;
    memset(&sd, 0, sizeof(sd));
    sd.Filter         = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressV       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.AddressW       = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD         = D3D11_FLOAT32_MAX;
    if (FAILED(ID3D11Device_CreateSamplerState(g->dev, &sd, &g->smp))) return false;

    D3D11_RASTERIZER_DESC rd;
    memset(&rd, 0, sizeof(rd));
    rd.FillMode        = D3D11_FILL_SOLID;
    rd.CullMode        = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable   = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(g->dev, &rd, &g->rs))) return false;

    D3D11_BLEND_DESC bl;
    memset(&bl, 0, sizeof(bl));
    bl.RenderTarget[0].BlendEnable           = TRUE;
    bl.RenderTarget[0].SrcBlend              = D3D11_BLEND_ONE;
    bl.RenderTarget[0].DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    bl.RenderTarget[0].BlendOp               = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha         = D3D11_BLEND_ZERO;
    bl.RenderTarget[0].DestBlendAlpha        = D3D11_BLEND_ONE;
    bl.RenderTarget[0].BlendOpAlpha          = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(ID3D11Device_CreateBlendState(g->dev, &bl, &g->bs_cursor))) return false;
    return true;
}

static bool create_targets(RataGpu* g) {
    int w = g->w, h = g->h;
    if (!make_tex(g, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                  D3D11_USAGE_DEFAULT, 0, &g->rt_tex) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource*)g->rt_tex, NULL, &g->rt_rtv)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)g->rt_tex, NULL, &g->rt_srv))) {
        return false;
    }
    if (!make_tex(g, w, h, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, &g->y_tex) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource*)g->y_tex, NULL, &g->y_rtv)) ||
        !make_tex(g, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET, D3D11_USAGE_DEFAULT, 0, &g->uv_tex) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource*)g->uv_tex, NULL, &g->uv_rtv))) {
        return false;
    }
    for (int k = 0; k < 2; k++) {
        if (!make_tex(g, w, h, DXGI_FORMAT_R8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &g->y_stage[k]) ||
            !make_tex(g, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &g->uv_stage[k])) {
            return false;
        }
    }
    if (
        !make_tex(g, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, &g->bgra_stage)) {
        return false;
    }
    return tex_ensure(g, &g->lut, 256, RATA_MAX_VFX, DXGI_FORMAT_R8_UNORM);
}

static bool create_cursor_dib(RataGpu* g) {
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth       = GPU_CUR_MAX;
    bi.bmiHeader.biHeight      = -GPU_CUR_MAX;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    g->cur_dc = CreateCompatibleDC(NULL);
    if (!g->cur_dc) return false;
    void* bits = NULL;
    g->cur_bmp = CreateDIBSection(g->cur_dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!g->cur_bmp || !bits) return false;
    g->cur_old    = (HBITMAP)SelectObject(g->cur_dc, g->cur_bmp);
    g->cur_px     = (uint8_t*)bits;
    g->cur_premul = (uint32_t*)malloc((size_t)GPU_CUR_MAX * GPU_CUR_MAX * sizeof(uint32_t));
    return g->cur_premul != NULL;
}

RataGpu* rata_gpu_create(int w, int h) {
    g_err[0] = '\0';
    if (w < 16 || h < 16 || (w & 1) || (h & 1)) {
        snprintf(g_err, sizeof(g_err), "unsupported frame size %dx%d", w, h);
        return NULL;
    }
    char env[8] = "";
    DWORD n = GetEnvironmentVariableA("RATA_GPU", env, sizeof(env));
    if (n == 1 && env[0] == '0') {
        snprintf(g_err, sizeof(g_err), "disabled by RATA_GPU=0");
        return NULL;
    }
    InitOnceExecuteOnce(&g_sh_once, compile_shaders_once, NULL, NULL);
    if (!g_bc_vs || !g_bc_ps_main || !g_bc_ps_y || !g_bc_ps_uv) {
        snprintf(g_err, sizeof(g_err), "%s", g_err_once[0] ? g_err_once : "shaders unavailable");
        return NULL;
    }

    RataGpu* g = (RataGpu*)calloc(1, sizeof(RataGpu));
    if (!g) return NULL;
    g->w  = w;
    g->h  = h;
    g->ok = true;

    /* Hardware only: integrated GPUs qualify; with no D3D11 hardware at all the SSE2 CPU
       path is faster than the WARP software rasterizer would be. */
    static const D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_SINGLETHREADED,
                                   kLevels, 3, D3D11_SDK_VERSION, &g->dev, NULL, &g->ctx);
    if (FAILED(hr) || !g->dev || !g->ctx) {
        snprintf(g_err, sizeof(g_err), "no hardware D3D11 device (0x%08lX)", (unsigned long)hr);
        rata_gpu_destroy(g);
        return NULL;
    }
    UINT rt_srv = D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
    if (!format_ok(g->dev, DXGI_FORMAT_B8G8R8A8_UNORM, rt_srv) ||
        !format_ok(g->dev, DXGI_FORMAT_R8_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET) ||
        !format_ok(g->dev, DXGI_FORMAT_R8G8_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET)) {
        snprintf(g_err, sizeof(g_err), "required texture formats not supported");
        rata_gpu_destroy(g);
        return NULL;
    }
    if (!create_pipeline(g) || !create_targets(g) || !create_cursor_dib(g)) {
        snprintf(g_err, sizeof(g_err), "D3D11 resource creation failed");
        rata_gpu_destroy(g);
        return NULL;
    }
    return g;
}

void rata_gpu_destroy(RataGpu* g) {
    if (!g) return;
    if (g->ctx) ID3D11DeviceContext_ClearState(g->ctx);
    for (int i = 0; i < GPU_SLOTS; i++) tex_free(&g->slots[i]);
    tex_free(&g->scratch);
    tex_free(&g->lut);
    tex_free(&g->cur);
#define REL(T, p) do { if (p) { T##_Release(p); (p) = NULL; } } while (0)
    REL(ID3D11Texture2D, g->bgra_stage);
    for (int k = 0; k < 2; k++) {
        REL(ID3D11Texture2D, g->uv_stage[k]);
        REL(ID3D11Texture2D, g->y_stage[k]);
    }
    REL(ID3D11RenderTargetView, g->uv_rtv);
    REL(ID3D11Texture2D, g->uv_tex);
    REL(ID3D11RenderTargetView, g->y_rtv);
    REL(ID3D11Texture2D, g->y_tex);
    REL(ID3D11ShaderResourceView, g->rt_srv);
    REL(ID3D11RenderTargetView, g->rt_rtv);
    REL(ID3D11Texture2D, g->rt_tex);
    REL(ID3D11BlendState, g->bs_cursor);
    REL(ID3D11RasterizerState, g->rs);
    REL(ID3D11SamplerState, g->smp);
    REL(ID3D11Buffer, g->cb);
    REL(ID3D11PixelShader, g->ps_uv);
    REL(ID3D11PixelShader, g->ps_y);
    REL(ID3D11PixelShader, g->ps_main);
    REL(ID3D11VertexShader, g->vs);
    REL(ID3D11DeviceContext, g->ctx);
    REL(ID3D11Device, g->dev);
#undef REL
    if (g->cur_dc) {
        if (g->cur_old) SelectObject(g->cur_dc, g->cur_old);
        DeleteDC(g->cur_dc);
    }
    if (g->cur_bmp) DeleteObject(g->cur_bmp);
    free(g->cur_premul);
    free(g);
}

bool rata_gpu_ok(const RataGpu* g) { return g && g->ok; }

/* ---- Drawing ------------------------------------------------------------------------- */

static void set_viewport(RataGpu* g, int w, int h) {
    D3D11_VIEWPORT vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width    = (float)w;
    vp.Height   = (float)h;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(g->ctx, 1, &vp);
    D3D11_RECT sc = { 0, 0, w, h };
    ID3D11DeviceContext_RSSetScissorRects(g->ctx, 1, &sc);
}

/* Fixed pipeline state, drawing into the frame */
static void bind_frame(RataGpu* g) {
    if (g->bound) return;
    ID3D11DeviceContext* c = g->ctx;
    ID3D11ShaderResourceView* none[2] = { NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g->rt_rtv, NULL);
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(c, g->vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 1, &g->cb);
    ID3D11DeviceContext_PSSetShader(c, g->ps_main, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &g->cb);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &g->smp);
    ID3D11DeviceContext_RSSetState(c, g->rs);
    ID3D11DeviceContext_OMSetBlendState(c, NULL, NULL, 0xFFFFFFFFu);
    set_viewport(g, g->w, g->h);
    g->bound = true;
}

/* Packs the processors that change anything (same thresholds as the CPU path) and uploads
   the Light Curve LUTs. Returns how many were packed. */
static int pack_fx(RataGpu* g, GpuCB* cb, const RataVideoFx* fx, int n_fx) {
    uint8_t (*lut_rows)[256] = g->lut_rows;
    int n = 0;
    bool any_lut = false;
    for (int k = 0; k < n_fx && k < RATA_MAX_VFX; k++) {
        const RataVideoFx* v = &fx[k];
        if (v->type == RATA_VPROC_CURVE) {
            cb->fx[n][0] = 2.0f;
            cb->fx[n][1] = cb->fx[n][2] = cb->fx[n][3] = 0.0f;
            memcpy(lut_rows[n], v->lut, 256);
            any_lut = true;
            n++;
        } else if (v->type == RATA_VPROC_HSL) {
            bool hs = fabsf(v->hue) > 0.2f || fabsf(v->sat) > 0.2f;
            bool lt = fabsf(v->light) > 0.2f;
            if (!hs && !lt) continue;
            cb->fx[n][0] = 1.0f;
            cb->fx[n][1] = hs ? v->hue / 60.0f : 0.0f;
            cb->fx[n][2] = hs ? v->sat * 0.01f : 0.0f;
            cb->fx[n][3] = lt ? v->light * 0.01f : 0.0f;
            n++;
        }
    }
    if (any_lut) {
        ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->lut.tex, 0, NULL, lut_rows, 256, 0);
    }
    return n;
}

static void draw_quad(RataGpu* g, ID3D11ShaderResourceView* srv, float x0, float y0, float x1, float y1,
                      float u0, float v0, float u1, float v1, int mode, const RataVideoFx* fx, int n_fx) {
    GpuCB cb;
    memset(&cb, 0, sizeof(cb));
    cb.dst[0]  = x0 / (float)g->w * 2.0f - 1.0f;
    cb.dst[1]  = 1.0f - y0 / (float)g->h * 2.0f;
    cb.dst[2]  = x1 / (float)g->w * 2.0f - 1.0f;
    cb.dst[3]  = 1.0f - y1 / (float)g->h * 2.0f;
    cb.src[0]  = u0;
    cb.src[1]  = v0;
    cb.src[2]  = u1;
    cb.src[3]  = v1;
    cb.mode[0] = mode;
    cb.mode[1] = (mode == 0 && fx) ? pack_fx(g, &cb, fx, n_fx) : 0;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->cb, 0, NULL, &cb, 0, 0);
    ID3D11ShaderResourceView* srvs[2] = { srv, g->lut.srv };
    ID3D11DeviceContext_PSSetShaderResources(g->ctx, 0, 2, srvs);
    ID3D11DeviceContext_Draw(g->ctx, 4, 0);
}

void rata_gpu_clear(RataGpu* g) {
    if (!g || !g->ok) return;
    bind_frame(g);
    static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ID3D11DeviceContext_ClearRenderTargetView(g->ctx, g->rt_rtv, black);
}

void rata_gpu_fill_black(RataGpu* g, int x0, int y0, int x1, int y1) {
    if (!g || !g->ok || x1 <= x0 || y1 <= y0) return;
    bind_frame(g);
    draw_quad(g, NULL, (float)x0, (float)y0, (float)x1, (float)y1, 0.0f, 0.0f, 1.0f, 1.0f, 1, NULL, 0);
}

void rata_gpu_draw(RataGpu* g, int slot, const uint8_t* src_px, int src_w, int src_h,
                   int sx, int sy, int sw, int sh, int fx, int fy, int fw, int fh,
                   const RataVideoFx* vfx, int n_fx) {
    if (!g || !g->ok || !src_px || slot < 0 || slot >= GPU_SLOTS) return;
    if (sw < 1 || sh < 1 || fw < 1 || fh < 1) return;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (sx + sw > src_w) sw = src_w - sx;
    if (sy + sh > src_h) sh = src_h - sy;
    if (sw < 1 || sh < 1) return;
    bind_frame(g);
    GpuTex* t = &g->slots[slot];
    if (!tex_ensure(g, t, sw, sh, DXGI_FORMAT_B8G8R8A8_UNORM)) return;
    const uint8_t* p = src_px + ((size_t)sy * (size_t)src_w + (size_t)sx) * 4u;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)t->tex, 0, NULL, p, (UINT)src_w * 4u, 0);
    draw_quad(g, t->srv, (float)fx, (float)fy, (float)(fx + fw), (float)(fy + fh),
              0.0f, 0.0f, 1.0f, 1.0f, 0, vfx, n_fx);
}

/* Draws the cursor on black and on white to recover its premultiplied colour and alpha
   (monochrome and inverting cursors come out as their white/black pixels). */
static bool build_cursor(RataGpu* g, HCURSOR cur, int w, int h) {
    if (g->cur.tex && g->cur_handle == cur && g->cur_w == w && g->cur_h == h) return true;
    const size_t stride = GPU_CUR_MAX * 4u;
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < h; y++) memset(g->cur_px + (size_t)y * stride, pass ? 0xFF : 0x00, (size_t)w * 4u);
        GdiFlush();
        DrawIconEx(g->cur_dc, 0, 0, cur, w, h, 0, NULL, DI_NORMAL);
        GdiFlush();
        for (int y = 0; y < h; y++) {
            const uint8_t* s = g->cur_px + (size_t)y * stride;
            uint32_t* d = g->cur_premul + (size_t)y * (size_t)w;
            for (int x = 0; x < w; x++, s += 4) {
                if (pass == 0) {
                    d[x] = (uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16);
                } else {
                    int bg = (int)((d[x] >> 8) & 0xFFu);
                    int a  = 255 - ((int)s[1] - bg);
                    if (a < 0) a = 0;
                    if (a > 255) a = 255;
                    uint32_t b  = d[x] & 0xFFu, gg = (d[x] >> 8) & 0xFFu, r = (d[x] >> 16) & 0xFFu;
                    if (b  > (uint32_t)a) b  = (uint32_t)a;
                    if (gg > (uint32_t)a) gg = (uint32_t)a;
                    if (r  > (uint32_t)a) r  = (uint32_t)a;
                    d[x] = b | (gg << 8) | (r << 16) | ((uint32_t)a << 24);
                }
            }
        }
    }
    if (!tex_ensure(g, &g->cur, w, h, DXGI_FORMAT_B8G8R8A8_UNORM)) return false;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->cur.tex, 0, NULL, g->cur_premul, (UINT)w * 4u, 0);
    g->cur_handle = cur;
    g->cur_w      = w;
    g->cur_h      = h;
    return true;
}

void rata_gpu_draw_cursor(RataGpu* g, HCURSOR cur, int x, int y, int w, int h, RECT clip) {
    if (!g || !g->ok || !cur || w < 1 || h < 1 || w > GPU_CUR_MAX || h > GPU_CUR_MAX) return;
    if (clip.left < 0) clip.left = 0;
    if (clip.top < 0) clip.top = 0;
    if (clip.right > g->w) clip.right = g->w;
    if (clip.bottom > g->h) clip.bottom = g->h;
    if (clip.right <= clip.left || clip.bottom <= clip.top) return;
    bind_frame(g);
    if (!build_cursor(g, cur, w, h)) return;
    D3D11_RECT sc = { clip.left, clip.top, clip.right, clip.bottom };
    ID3D11DeviceContext_RSSetScissorRects(g->ctx, 1, &sc);
    ID3D11DeviceContext_OMSetBlendState(g->ctx, g->bs_cursor, NULL, 0xFFFFFFFFu);
    draw_quad(g, g->cur.srv, (float)x, (float)y, (float)(x + w), (float)(y + h), 0.0f, 0.0f, 1.0f, 1.0f, 2, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g->ctx, NULL, NULL, 0xFFFFFFFFu);
    D3D11_RECT full = { 0, 0, g->w, g->h };
    ID3D11DeviceContext_RSSetScissorRects(g->ctx, 1, &full);
}

void rata_gpu_apply_fx(RataGpu* g, int x, int y, int w, int h, const RataVideoFx* fx, int n_fx) {
    if (!g || !g->ok || !fx || n_fx <= 0) return;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = (x + w > g->w) ? g->w : x + w;
    int y1 = (y + h > g->h) ? g->h : y + h;
    if (x1 <= x0 || y1 <= y0) return;
    bind_frame(g);
    if (!tex_ensure(g, &g->scratch, g->w, g->h, DXGI_FORMAT_B8G8R8A8_UNORM)) return;
    D3D11_BOX box = { (UINT)x0, (UINT)y0, 0, (UINT)x1, (UINT)y1, 1 };
    ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)g->scratch.tex, 0, (UINT)x0, (UINT)y0, 0,
                                              (ID3D11Resource*)g->rt_tex, 0, &box);
    float fw = (float)g->w, fh = (float)g->h;
    draw_quad(g, g->scratch.srv, (float)x0, (float)y0, (float)x1, (float)y1,
              (float)x0 / fw, (float)y0 / fh, (float)x1 / fw, (float)y1 / fh, 0, fx, n_fx);
}

/* ---- Readback ------------------------------------------------------------------------ */

static bool map_rows(RataGpu* g, ID3D11Texture2D* stage, uint8_t* dst, size_t row_b, int rows) {
    D3D11_MAPPED_SUBRESOURCE m;
    HRESULT hr = ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource*)stage, 0, D3D11_MAP_READ, 0, &m);
    if (FAILED(hr)) {
        g->ok = false; /* device removed / reset: the caller falls back to the CPU */
        return false;
    }
    const uint8_t* s = (const uint8_t*)m.pData;
    for (int y = 0; y < rows; y++) memcpy(dst + (size_t)y * row_b, s + (size_t)y * m.RowPitch, row_b);
    ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource*)stage, 0);
    return true;
}

/* Converts the frame to NV12 and queues its copy into a free readback slot */
bool rata_gpu_submit_nv12(RataGpu* g) {
    if (!g || !g->ok) return false;
    int k = g->stage_next;
    if (g->stage_full[k]) return false;   /* both slots waiting: fetch first */
    bind_frame(g);
    ID3D11DeviceContext* c = g->ctx;
    ID3D11ShaderResourceView* none[2] = { NULL, NULL };

    GpuCB cb;
    memset(&cb, 0, sizeof(cb));
    cb.dst[0] = -1.0f; cb.dst[1] = 1.0f; cb.dst[2] = 1.0f; cb.dst[3] = -1.0f;
    cb.src[2] = 1.0f;  cb.src[3] = 1.0f;
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g->cb, 0, NULL, &cb, 0, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g->y_rtv, NULL);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &g->rt_srv);
    set_viewport(g, g->w, g->h);
    ID3D11DeviceContext_PSSetShader(c, g->ps_y, NULL, 0);
    ID3D11DeviceContext_Draw(c, 4, 0);

    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g->uv_rtv, NULL);
    set_viewport(g, g->w / 2, g->h / 2);
    ID3D11DeviceContext_PSSetShader(c, g->ps_uv, NULL, 0);
    ID3D11DeviceContext_Draw(c, 4, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 0, NULL, NULL);
    g->bound = false;

    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->y_stage[k], (ID3D11Resource*)g->y_tex);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->uv_stage[k], (ID3D11Resource*)g->uv_tex);
    ID3D11DeviceContext_Flush(c);         /* start the GPU now, not at the next Map */
    g->stage_full[k] = true;
    g->stage_next = k ^ 1;
    return true;
}

bool rata_gpu_nv12_pending(const RataGpu* g) {
    return g && g->ok && (g->stage_full[0] || g->stage_full[1]);
}

/* Reads the oldest submitted frame (waits only if the GPU has not finished it) */
bool rata_gpu_fetch_nv12(RataGpu* g, uint8_t* nv12) {
    if (!g || !g->ok) return false;
    int k = g->stage_next;                /* the older slot, when both are full */
    if (!g->stage_full[k]) k ^= 1;
    if (!g->stage_full[k]) return false;
    g->stage_full[k] = false;
    if (!nv12) return true;               /* discarded */
    size_t w = (size_t)g->w;
    return map_rows(g, g->y_stage[k], nv12, w, g->h) &&
           map_rows(g, g->uv_stage[k], nv12 + w * (size_t)g->h, w, g->h / 2);
}

/* Synchronous: the current frame, now (any queued frame is read first and dropped) */
bool rata_gpu_read_nv12(RataGpu* g, uint8_t* nv12) {
    if (!g || !g->ok || !nv12) return false;
    while (rata_gpu_nv12_pending(g)) {
        if (!rata_gpu_fetch_nv12(g, nv12)) return false;
    }
    return rata_gpu_submit_nv12(g) && rata_gpu_fetch_nv12(g, nv12);
}
bool rata_gpu_read_bgra(RataGpu* g, uint8_t* bgra) {
    if (!g || !g->ok || !bgra) return false;
    ID3D11DeviceContext_CopyResource(g->ctx, (ID3D11Resource*)g->bgra_stage, (ID3D11Resource*)g->rt_tex);
    return map_rows(g, g->bgra_stage, bgra, (size_t)g->w * 4u, g->h);
}
