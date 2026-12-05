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
#include "video/rata_vfx.h"
#include "common/rata_fx.h"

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
"    return float4(run_fx(q8(c.rgb)), g_mode.x == 3 ? c.a : 1.0);\n"
"}\n"
/* ---- Table-driven Video Processors (video/rata_vfx.c has the same math on the CPU) ----
   Every pass draws the work area f_rect (frame pixels) of one work texture from others;
   reads are clamped to that area. */
"cbuffer FX : register(b1) {\n"
"    float4 f_size;\n"     /* frame w, h, 1/w, 1/h */
"    float4 f_rect;\n"     /* work area x0 y0 x1 y1 */
"    int4   f_op;\n"       /* x: op, y: channel mask (1-3 rgb, 8 alpha), z: frame counter */
"    float4 f_k[4];\n"
"};\n"
"Texture2D t_tab : register(t2);\n"
"Texture2D t_aux : register(t3);\n"
"Texture2D t_org : register(t4);\n"
"float4 LD(Texture2D t, int2 p) { p = clamp(p, int2(f_rect.xy), int2(f_rect.zw) - 1); return t.Load(int3(p, 0)); }\n"
"float4 SPL(Texture2D t, float2 p) { p = clamp(p, f_rect.xy + 0.5, f_rect.zw - 0.5); return t.SampleLevel(g_smp, p * f_size.zw, 0); }\n"
"float lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }\n"
"float smt(float e0, float e1, float x) {\n"
"    if (e1 - e0 < 1e-6) return x < e0 ? 0.0 : 1.0;\n"
"    float t = saturate((x - e0) / (e1 - e0));\n"
"    return t * t * (3.0 - 2.0 * t);\n"
"}\n"
"float hsvh(float3 c, out float s) {\n"
"    float mx = max(c.r, max(c.g, c.b)), mn = min(c.r, min(c.g, c.b)), d = mx - mn;\n"
"    s = mx > 1e-6 ? d / mx : 0.0;\n"
"    if (d < 1e-6) return 0.0;\n"
"    float h;\n"
"    if (mx == c.r)      h = (c.g - c.b) / d + (c.g < c.b ? 6.0 : 0.0);\n"
"    else if (mx == c.g) h = (c.b - c.r) / d + 2.0;\n"
"    else                h = (c.r - c.g) / d + 4.0;\n"
"    return h / 6.0;\n"
"}\n"
"float pct(float q) { return (q - 0.5) * 4.0; }\n"
"float tab(int i, int row) { return t_tab.Load(int3(i, row, 0)).r; }\n"
"float hdist(float a, float b) { float d = fmod(abs(a - b), 360.0); return d > 180.0 ? 360.0 - d : d; }\n"
"uint hash3(uint x, uint y, uint z) {\n"
"    uint h = (x * 0x8da6b343u) ^ (y * 0xd8163841u) ^ (z * 0xcb1ab31fu);\n"
"    h ^= h >> 13; h *= 0x85ebca6bu; h ^= h >> 16;\n"
"    return h;\n"
"}\n"
"float trin(uint h) { return float(h & 0xFFFFu) / 65535.0 + float(h >> 16) / 65535.0 - 1.0; }\n"
"float edgec(float c, float n, int mode, inout bool o) {\n"
"    if (c >= 0.0 && c < n) return c;\n"
"    if (mode == 2) return clamp(c, 0.0, n - 0.001);\n"
"    if (mode == 4) { float r = fmod(c, n); return r < 0.0 ? r + n : r; }\n"
"    if (mode == 3) { float p = fmod(c, 2.0 * n); if (p < 0.0) p += 2.0 * n; return p < n ? p : 2.0 * n - p - 0.001; }\n"
"    o = true;\n"
"    return 0.0;\n"
"}\n"
"float4 ps_fx(VO i) : SV_Target {\n"
"    int2   ip = int2(i.pos.xy);\n"
"    float2 lp = i.pos.xy - f_rect.xy;\n"
"    float2 sz = f_rect.zw - f_rect.xy;\n"
"    float4 c  = LD(g_tex, ip);\n"
"    float4 k0 = f_k[0], k1 = f_k[1], k2 = f_k[2], k3 = f_k[3];\n"
"    int op = f_op.x;\n"
"    [branch] if (op == 1) {\n"                          /* Color */
"        int3 b = int3(floor(c.rgb * 255.0 + 0.5));\n"
"        float3 r = float3(tab(b.r, 0), tab(b.g, 1), tab(b.b, 2));\n"
"        if (k1.w > 0.5) {\n"
"            float sf = k0.x, rot = k0.z;\n"
"            if (k1.x > 0.5 || abs(k0.y) > 1e-4) {\n"
"                float hs;\n"
"                float hh = hsvh(r, hs);\n"
"                int bin = int(hh * 255.0 + 0.5) & 255;\n"
"                if (k1.x > 0.5) { sf *= 1.0 + pct(tab(bin, 3)) * hs; rot += pct(tab(bin, 4)) * 180.0; }\n"
"                if (abs(k0.y) > 1e-4) sf *= 1.0 + k0.y * (1.0 - hs);\n"
"            }\n"
"            if (k1.y > 0.5) sf *= 1.0 + pct(tab(int(saturate(lum(r)) * 255.0 + 0.5), 5));\n"
"            sf = max(sf, 0.0);\n"
"            float a = radians(rot), cs = cos(a), sn = sin(a);\n"
"            float3 r2;\n"
"            r2.r = dot(r, float3(0.213 + cs * 0.787 - sn * 0.213, 0.715 - cs * 0.715 - sn * 0.715, 0.072 - cs * 0.072 + sn * 0.928));\n"
"            r2.g = dot(r, float3(0.213 - cs * 0.213 + sn * 0.143, 0.715 + cs * 0.285 + sn * 0.140, 0.072 - cs * 0.072 - sn * 0.283));\n"
"            r2.b = dot(r, float3(0.213 - cs * 0.213 - sn * 0.787, 0.715 - cs * 0.715 + sn * 0.715, 0.072 + cs * 0.928 + sn * 0.072));\n"
"            float y2 = lum(r2);\n"
"            r = y2 + (r2 - y2) * sf;\n"
"            if (k0.w > 0.5) r = 16.0 / 255.0 + saturate(r) * (219.0 / 255.0);\n"
"        }\n"
"        return float4(lerp(c.rgb, saturate(r), k1.z), c.a);\n"
"    } else if (op == 2) {\n"                            /* edge-preserving smoothing, one direction */
"        float3 cc = floor(c.rgb * 255.0 + 0.5), acc = 0.0;\n"
"        float ws = 0.0;\n"
"        int r = int(k0.z);\n"
"        [loop] for (int o = -r; o <= r; o++) {\n"
"            float3 q = floor(LD(g_tex, ip + int2(k0.xy) * o).rgb * 255.0 + 0.5);\n"
"            float3 dd = abs(q - cc);\n"
"            float d = max(dd.r, max(dd.g, dd.b));\n"
"            float w = exp(-float(o * o) / (2.0 * k1.x * k1.x)) * exp(-d * d / (2.0 * k1.y * k1.y));\n"
"            acc += w * q; ws += w;\n"
"        }\n"
"        return float4((cc + k0.w * (acc / ws - cc)) / 255.0, c.a);\n"
"    } else if (op == 3) {\n"                            /* Gaussian, one direction */
"        float4 acc = 0.0;\n"
"        float ws = 0.0;\n"
"        int n = int(k1.x);\n"
"        [loop] for (int o = -n; o <= n; o++) {\n"
"            float d = (float)o * k0.w;\n"
"            float w = exp(-d * d / (2.0 * k0.z * k0.z));\n"
"            acc += w * SPL(g_tex, i.pos.xy + k0.xy * d); ws += w;\n"
"        }\n"
"        acc /= ws;\n"
"        return float4((f_op.y & 7) ? acc.rgb : c.rgb, (f_op.y & 8) ? acc.a : c.a);\n"
"    } else if (op == 4) {\n"                            /* clarity: aux = blurred */
"        float3 a = LD(t_aux, ip).rgb;\n"
"        float y = lum(c.rgb), w = 1.0 - (2.0 * y - 1.0) * (2.0 * y - 1.0);\n"
"        float k = max(k0.x * w, -1.0);\n"
"        return float4(saturate(c.rgb + k * (c.rgb - a)), c.a);\n"
"    } else if (op == 5) {\n"                            /* sharpen: aux = blurred */
"        float3 d = (c.rgb - LD(t_aux, ip).rgb) * 255.0;\n"
"        float3 r = c.rgb * 255.0 + k0.x * sign(d) * max(abs(d) - k0.y, 0.0);\n"
"        return float4(saturate(r / 255.0), c.a);\n"
"    } else if (op == 6) {\n"                            /* mix with the processor's input */
"        return lerp(LD(t_org, ip), c, k0.x);\n"
"    } else if (op == 7) {\n"                            /* key matte into alpha */
"        float y = lum(c.rgb);\n"
"        float lt = smt(k1.y - k1.w, k1.y, y) * (1.0 - smt(k1.z, k1.z + k1.w, y));\n"
"        float a = lt;\n"
"        if (k0.x > 0.5) {\n"
"            float s;\n"
"            float hd = hdist(hsvh(c.rgb, s) * 360.0, k0.y);\n"
"            a = 1.0 - (1.0 - smt(k0.w, k0.w + k1.x, hd)) * smt(k0.z - 0.08, k0.z + 0.08, s) * lt;\n"
"        }\n"
"        return float4(c.rgb, a * c.a);\n"
"    } else if (op == 8) {\n"                            /* alpha min / max, one direction */
"        float m = c.a;\n"
"        int r = int(k0.z);\n"
"        [loop] for (int o = -r; o <= r; o++) {\n"
"            float v = LD(g_tex, ip + int2(k0.xy) * o).a;\n"
"            m = k0.w > 0.5 ? max(m, v) : min(m, v);\n"
"        }\n"
"        return float4(c.rgb, m);\n"
"    } else if (op == 9) {\n"                            /* key: matte shape, spill, output */
"        float a = pow(max(c.a, 1e-8), k0.x);\n"
"        if (k0.y > 0.5) a = 1.0 - a;\n"
"        float3 o = c.rgb, cc = c.rgb;\n"
"        if (k0.z > 0.0) {\n"
"            float s;\n"
"            float hd = hdist(hsvh(o, s) * 360.0, k3.w);\n"
"            float hw = 1.0 - smt(0.5 * k0.w, k0.w, hd);\n"
"            float amt = dot(o - lum(o), k3.xyz);\n"
"            if (amt > 0.0) cc -= k0.z * hw * amt * k3.xyz;\n"
"        }\n"
"        float oa = a;\n"
"        int view = int(k1.x + 0.5);\n"
"        if (view == 1)      { cc = a; oa = 1.0; }\n"
"        else if (view == 2) { cc = o; oa = 1.0; }\n"
"        else if (k1.y > 0.5) { cc = k2.rgb + (cc - k2.rgb) * a; oa = 1.0; }\n"
"        cc = o + k1.z * (cc - o);\n"
"        oa = 1.0 + k1.z * (oa - 1.0);\n"
"        return float4(saturate(cc), saturate(oa));\n"
"    } else if (op == 10) {\n"                           /* pixelate + chromatic aberration */
"        float2 p = lp;\n"
"        if (k0.x >= 2.0) p = (floor(lp * k0.w) + 0.5) * k0.x;\n"
"        if (k0.z > 0.5) {\n"
"            float2 ctr = 0.5 * sz, d = p - ctr;\n"
"            float4 t1 = SPL(g_tex, f_rect.xy + ctr + d * (1.0 + k0.y));\n"
"            float4 t2 = SPL(g_tex, f_rect.xy + p);\n"
"            float4 t3 = SPL(g_tex, f_rect.xy + ctr + d * (1.0 - k0.y));\n"
"            return float4(t1.r, t2.g, t3.b, t2.a);\n"
"        }\n"
"        return SPL(g_tex, f_rect.xy + p);\n"
"    } else if (op == 11) {\n"                           /* glow source */
"        return float4(max(0.0, (c.rgb - k0.x) / (1.0 - k0.x)), 1.0);\n"
"    } else if (op == 12) {\n"                           /* glow, vignette, grain, posterize, scanlines */
"        float3 cc = c.rgb;\n"
"        if (k3.y > 0.5) cc = 1.0 - (1.0 - cc) * (1.0 - saturate(k0.x * LD(t_aux, ip).rgb));\n"
"        if (abs(k0.y) > 1e-4) {\n"
"            float2 n2 = lp / (0.5 * sz) - 1.0;\n"
"            float d = pow(pow(abs(n2.x), k1.x) + pow(abs(n2.y * k1.y), k1.x), 1.0 / k1.x);\n"
"            float t = smt(k0.z, k0.z + k0.w, d);\n"
"            cc = k0.y > 0.0 ? cc * (1.0 - k0.y * t) : cc + (1.0 - cc) * (-k0.y) * t;\n"
"        }\n"
"        if (k1.z > 1e-4) {\n"
"            uint gx = (uint)(lp.x * k2.x), gy = (uint)(lp.y * k2.x), gz = (uint)f_op.z * 4u;\n"
"            float y = lum(cc), w = 0.35 + 2.6 * y * (1.0 - y);\n"
"            float nl = trin(hash3(gx, gy, gz));\n"
"            float3 nc = float3(trin(hash3(gx, gy, gz + 1u)), trin(hash3(gx, gy, gz + 2u)), trin(hash3(gx, gy, gz + 3u)));\n"
"            cc += k1.z * 0.25 * w * ((1.0 - k1.w) * nl + k1.w * nc);\n"
"        }\n"
"        if (k2.z < 255.5) { float L = k2.z - 1.0; cc = floor(saturate(cc) * L + 0.5) / L; }\n"
"        float sl = k2.w > 0.0 ? 1.0 - k2.w * 0.5 * (1.0 - cos(6.28318531 * lp.y / k3.x)) : 1.0;\n"
"        return float4(saturate(cc * sl), c.a);\n"
"    } else if (op == 13) {\n"                           /* Transform: inverse map */
"        float hh = 0.5 * sz.y, hw = 0.5 * sz.x;\n"
"        float X = (lp.x - hw) / hh - k1.x, Y = (lp.y - hh) / hh - k1.y;\n"
"        float u = (k0.x * X + k0.y * Y) * hh + hw, v = (k0.z * X + k0.w * Y) * hh + hh;\n"
"        int mode = int(k1.z + 0.5);\n"
"        bool o = false;\n"
"        u = edgec(u, sz.x, mode, o);\n"
"        v = edgec(v, sz.y, mode, o);\n"
"        if (o) return float4(0.0, 0.0, 0.0, mode == 1 ? 0.0 : 1.0);\n"
"        return SPL(g_tex, f_rect.xy + float2(u, v));\n"
"    }\n"
"    return float4(c.rgb, c.a * (1.0 - k0.x));\n"   /* op 0: final blend, k0.x = transparency */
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
static ID3DBlob* g_bc_ps_fx;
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
    g_bc_ps_fx   = compile_entry(fn, "ps_fx",   "ps_4_0");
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

typedef struct GpuFxCB {
    float   size[4];
    float   rect[4];
    int32_t op[4];
    float   k[4][4];
} GpuFxCB;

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
    /* Table-driven Video Processors: multi-pass shader, its constants, straight-alpha blend
       back into the frame, four frame-sized work textures (created on first use) and the
       tables of the current Color pass */
    ID3D11PixelShader*       ps_fx;
    ID3D11Buffer*            cb_fx;
    ID3D11BlendState*        bs_alpha;
    ID3D11BlendState*        bs_factor;      /* src * k + dst * (1 - k), k = blend factor */
    ID3D11Texture2D*         snap_tex;       /* outgoing picture of a transition */
    ID3D11ShaderResourceView* snap_srv;
    ID3D11Texture2D*         wk_tex[4];
    ID3D11RenderTargetView*  wk_rtv[4];
    ID3D11ShaderResourceView* wk_srv[4];
    GpuTex                   tab;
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
                                              ID3D10Blob_GetBufferSize(g_bc_ps_uv), NULL, &g->ps_uv)) ||
        FAILED(ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_ps_fx),
                                              ID3D10Blob_GetBufferSize(g_bc_ps_fx), NULL, &g->ps_fx))) {
        return false;
    }

    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof(bd));
    bd.ByteWidth = sizeof(GpuCB);
    bd.Usage     = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(ID3D11Device_CreateBuffer(g->dev, &bd, NULL, &g->cb))) return false;
    bd.ByteWidth = sizeof(GpuFxCB);
    if (FAILED(ID3D11Device_CreateBuffer(g->dev, &bd, NULL, &g->cb_fx))) return false;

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
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    if (FAILED(ID3D11Device_CreateBlendState(g->dev, &bl, &g->bs_alpha))) return false;
    bl.RenderTarget[0].SrcBlend  = D3D11_BLEND_BLEND_FACTOR;
    bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_BLEND_FACTOR;
    if (FAILED(ID3D11Device_CreateBlendState(g->dev, &bl, &g->bs_factor))) return false;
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
    if (!g_bc_vs || !g_bc_ps_main || !g_bc_ps_y || !g_bc_ps_uv || !g_bc_ps_fx) {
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
    tex_free(&g->tab);
#define REL(T, p) do { if (p) { T##_Release(p); (p) = NULL; } } while (0)
    for (int k = 0; k < 4; k++) {
        REL(ID3D11ShaderResourceView, g->wk_srv[k]);
        REL(ID3D11RenderTargetView, g->wk_rtv[k]);
        REL(ID3D11Texture2D, g->wk_tex[k]);
    }
    REL(ID3D11BlendState, g->bs_alpha);
    REL(ID3D11BlendState, g->bs_factor);
    REL(ID3D11ShaderResourceView, g->snap_srv);
    REL(ID3D11Texture2D, g->snap_tex);
    REL(ID3D11Buffer, g->cb_fx);
    REL(ID3D11PixelShader, g->ps_fx);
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
    cb.mode[1] = ((mode == 0 || mode == 3) && fx) ? pack_fx(g, &cb, fx, n_fx) : 0;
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

bool rata_gpu_snapshot(RataGpu* g) {
    if (!g || !g->ok) return false;
    if (!g->snap_tex) {
        if (!make_tex(g, g->w, g->h, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0, &g->snap_tex)) return false;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)g->snap_tex, NULL, &g->snap_srv))) {
            ID3D11Texture2D_Release(g->snap_tex);
            g->snap_tex = NULL;
            return false;
        }
    }
    ID3D11DeviceContext_CopyResource(g->ctx, (ID3D11Resource*)g->snap_tex, (ID3D11Resource*)g->rt_tex);
    return true;
}

void rata_gpu_blend_snapshot(RataGpu* g, float keep) {
    if (!g || !g->ok || !g->snap_srv || keep <= 0.0f) return;
    if (keep > 1.0f) keep = 1.0f;
    bind_frame(g);
    const float bf[4] = { keep, keep, keep, keep };
    ID3D11DeviceContext_OMSetBlendState(g->ctx, g->bs_factor, bf, 0xFFFFFFFFu);
    draw_quad(g, g->snap_srv, 0.0f, 0.0f, (float)g->w, (float)g->h, 0.0f, 0.0f, 1.0f, 1.0f, 2, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g->ctx, NULL, NULL, 0xFFFFFFFFu);
}

void rata_gpu_fill_black(RataGpu* g, int x0, int y0, int x1, int y1) {
    if (!g || !g->ok || x1 <= x0 || y1 <= y0) return;
    bind_frame(g);
    draw_quad(g, NULL, (float)x0, (float)y0, (float)x1, (float)y1, 0.0f, 0.0f, 1.0f, 1.0f, 1, NULL, 0);
}

/* ---- Table-driven chains (multi-pass) ------------------------------------------------- */

typedef struct FxRun {
    RataGpu* g;
    int      x0, y0, x1, y1;   /* work area in frame pixels */
    float    sc;               /* pixel sizes are given for 1080 lines */
    uint32_t frame;
} FxRun;

static bool fx_targets(RataGpu* g) {
    for (int k = 0; k < 4; k++) {
        if (g->wk_tex[k]) continue;
        if (!make_tex(g, g->w, g->h, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                      D3D11_USAGE_DEFAULT, 0, &g->wk_tex[k]) ||
            FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource*)g->wk_tex[k], NULL, &g->wk_rtv[k])) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)g->wk_tex[k], NULL, &g->wk_srv[k]))) {
            g->ok = false;
            return false;
        }
    }
    return tex_ensure(g, &g->tab, 256, RATA_VFX_TABS, DXGI_FORMAT_R8_UNORM);
}

static void unbind_srvs(RataGpu* g) {
    ID3D11ShaderResourceView* none[5] = { NULL, NULL, NULL, NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(g->ctx, 0, 5, none);
}

/* Vertex constants for a quad covering the work area */
static void area_quad(FxRun* r) {
    RataGpu* g = r->g;
    GpuCB cb;
    memset(&cb, 0, sizeof(cb));
    cb.dst[0] = (float)r->x0 / (float)g->w * 2.0f - 1.0f;
    cb.dst[1] = 1.0f - (float)r->y0 / (float)g->h * 2.0f;
    cb.dst[2] = (float)r->x1 / (float)g->w * 2.0f - 1.0f;
    cb.dst[3] = 1.0f - (float)r->y1 / (float)g->h * 2.0f;
    cb.src[0] = (float)r->x0 / (float)g->w;
    cb.src[1] = (float)r->y0 / (float)g->h;
    cb.src[2] = (float)r->x1 / (float)g->w;
    cb.src[3] = (float)r->y1 / (float)g->h;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->cb, 0, NULL, &cb, 0, 0);
}

static void fxcb(FxRun* r, GpuFxCB* f, int op) {
    memset(f, 0, sizeof(*f));
    f->size[0] = (float)r->g->w;
    f->size[1] = (float)r->g->h;
    f->size[2] = 1.0f / (float)r->g->w;
    f->size[3] = 1.0f / (float)r->g->h;
    f->rect[0] = (float)r->x0;
    f->rect[1] = (float)r->y0;
    f->rect[2] = (float)r->x1;
    f->rect[3] = (float)r->y1;
    f->op[0]   = op;
    f->op[2]   = (int32_t)r->frame;
}

/* One ps_fx pass: work texture `src` (plus aux / org) -> work texture `dst` */
static void fx_pass(FxRun* r, const GpuFxCB* f, int dst, int src, int aux, int org) {
    RataGpu* g = r->g;
    ID3D11DeviceContext* c = g->ctx;
    unbind_srvs(g);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g->wk_rtv[dst], NULL);
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g->cb_fx, 0, NULL, f, 0, 0);
    area_quad(r);
    ID3D11ShaderResourceView* srvs[5] = { g->wk_srv[src], NULL, g->tab.srv,
                                          aux >= 0 ? g->wk_srv[aux] : NULL, org >= 0 ? g->wk_srv[org] : NULL };
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 5, srvs);
    ID3D11DeviceContext_PSSetShader(c, g->ps_fx, NULL, 0);
    ID3D11DeviceContext_Draw(c, 4, 0);
}

/* First work texture not in `used` (bit k = texture k) */
static int pick(unsigned used) {
    for (int k = 0; k < 4; k++) if (!(used & (1u << k))) return k;
    return 0;
}

/* Gaussian of sigma sx / sy (frame pixels) on texture s; never writes the textures in keep */
static int fx_gauss(FxRun* r, int s, float sx, float sy, int mask, unsigned keep) {
    for (int dir = 0; dir < 2; dir++) {
        float sg = dir ? sy : sx;
        if (sg < 0.3f) continue;
        float reach = 3.0f * sg;
        int   n     = (int)ceilf(reach);
        float step  = 1.0f;
        if (n > 48) { step = reach / 48.0f; n = 48; }
        GpuFxCB f;
        fxcb(r, &f, 3);
        f.op[1]   = mask;
        f.k[0][0] = dir ? 0.0f : 1.0f;
        f.k[0][1] = dir ? 1.0f : 0.0f;
        f.k[0][2] = sg;
        f.k[0][3] = step;
        f.k[1][0] = (float)n;
        int t = pick(keep | (1u << s));
        fx_pass(r, &f, t, s, -1, -1);
        s = t;
    }
    return s;
}

static int fx_mix(FxRun* r, int x, int org, float m) {
    if (m >= 0.9999f || x == org) return x;
    GpuFxCB f;
    fxcb(r, &f, 6);
    f.k[0][0] = m;
    int t = pick((1u << x) | (1u << org));
    fx_pass(r, &f, t, x, -1, org);
    return t;
}

static float clamp01f(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

/* Runs one processor on texture `in`; returns the texture holding the result */
static int fx_one(FxRun* r, const RataVideoFx* fx, int in) {
    RataGpu* g = r->g;
    const float* v = fx->v;
    float sc = r->sc;
    GpuFxCB f;
    switch ((int)fx->type) {
    case RATA_VPROC_HSL:
    case RATA_VPROC_CURVE: {
        int o = pick(1u << in);
        unbind_srvs(g);
        ID3D11DeviceContext_OMSetRenderTargets(g->ctx, 1, &g->wk_rtv[o], NULL);
        ID3D11DeviceContext_PSSetShader(g->ctx, g->ps_main, NULL, 0);
        float fw = (float)g->w, fh = (float)g->h;
        draw_quad(g, g->wk_srv[in], (float)r->x0, (float)r->y0, (float)r->x1, (float)r->y1,
                  (float)r->x0 / fw, (float)r->y0 / fh, (float)r->x1 / fw, (float)r->y1 / fh, 3, fx, 1);
        return o;
    }
    case RATA_VPROC_COLOR: {
        const uint8_t* ths = fx->tab[RATA_VFX_TAB_HUE_SAT];
        const uint8_t* thh = fx->tab[RATA_VFX_TAB_HUE_HUE];
        const uint8_t* tls = fx->tab[RATA_VFX_TAB_LUMA_SAT];
        bool hue_curves = false, luma_curve = false;
        for (int i = 0; i < 256; i++) {
            if (ths[i] != 128 || thh[i] != 128) hue_curves = true;
            if (tls[i] != 128) luma_curve = true;
        }
        float sat = 1.0f + v[RATA_VCC_SAT] * 0.01f, vib = v[RATA_VCC_VIBRANCE] * 0.01f, rot = v[RATA_VCC_HUE];
        bool limited = v[RATA_VCC_RANGE] >= 0.5f;
        bool stage_b = hue_curves || luma_curve || fabsf(sat - 1.0f) > 1e-4f || fabsf(vib) > 1e-4f ||
                       fabsf(rot) > 1e-3f || limited;
        ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->tab.tex, 0, NULL, fx->tab, 256, 0);
        fxcb(r, &f, 1);
        f.k[0][0] = sat; f.k[0][1] = vib; f.k[0][2] = rot; f.k[0][3] = limited ? 1.0f : 0.0f;
        f.k[1][0] = hue_curves ? 1.0f : 0.0f;
        f.k[1][1] = luma_curve ? 1.0f : 0.0f;
        f.k[1][2] = clamp01f(v[RATA_VCC_MIX] * 0.01f);
        f.k[1][3] = stage_b ? 1.0f : 0.0f;
        int o = pick(1u << in);
        fx_pass(r, &f, o, in, -1, -1);
        return o;
    }
    case RATA_VPROC_DETAIL: {
        int org = in, x = in;
        if (v[RATA_VDT_DENOISE] > 0.01f) {
            int rad = (int)roundf(v[RATA_VDT_DN_RADIUS] * sc);
            if (rad < 1) rad = 1;
            if (rad > 16) rad = 16;
            for (int dir = 0; dir < 2; dir++) {
                fxcb(r, &f, 2);
                f.k[0][0] = dir ? 0.0f : 1.0f;
                f.k[0][1] = dir ? 1.0f : 0.0f;
                f.k[0][2] = (float)rad;
                f.k[0][3] = clamp01f(v[RATA_VDT_DENOISE] * 0.01f);
                f.k[1][0] = 0.5f * (float)rad + 0.5f;
                f.k[1][1] = fmaxf(1.0f, v[RATA_VDT_DN_THRESH] * 0.01f * 255.0f);
                int t = pick((1u << x) | (1u << org));
                fx_pass(r, &f, t, x, -1, -1);
                x = t;
            }
        }
        if (v[RATA_VDT_BLUR] > 0.01f) {
            float s = 0.5f * v[RATA_VDT_BLUR] * sc, a = v[RATA_VDT_BLUR_ASPECT] * 0.01f;
            a = a < -1.0f ? -1.0f : (a > 1.0f ? 1.0f : a);
            x = fx_gauss(r, x, s * (1.0f + a), s * (1.0f - a), 0xF, 1u << org);
        }
        if (fabsf(v[RATA_VDT_CLARITY]) > 0.01f) {
            float s = 0.5f * v[RATA_VDT_CL_RADIUS] * sc;
            int b = fx_gauss(r, x, s, s, 0x7, (1u << org) | (1u << x));
            if (b != x) {
                fxcb(r, &f, 4);
                f.k[0][0] = v[RATA_VDT_CLARITY] * 0.01f;
                int t = pick((1u << x) | (1u << org) | (1u << b));
                fx_pass(r, &f, t, x, b, -1);
                x = t;
            }
        }
        if (v[RATA_VDT_SHARPEN] > 0.01f) {
            float s = v[RATA_VDT_SH_RADIUS] * sc;
            int b = fx_gauss(r, x, s, s, 0x7, (1u << org) | (1u << x));
            if (b != x) {
                fxcb(r, &f, 5);
                f.k[0][0] = v[RATA_VDT_SHARPEN] * 0.01f;
                f.k[0][1] = v[RATA_VDT_SH_THRESH];
                int t = pick((1u << x) | (1u << org) | (1u << b));
                fx_pass(r, &f, t, x, b, -1);
                x = t;
            }
        }
        return fx_mix(r, x, org, clamp01f(v[RATA_VDT_MIX] * 0.01f));
    }
    case RATA_VPROC_KEYER: {
        bool chroma = v[RATA_VKY_MODE] < 0.5f;
        fxcb(r, &f, 7);
        f.k[0][0] = chroma ? 1.0f : 0.0f;
        f.k[0][1] = v[RATA_VKY_KEY_HUE];
        f.k[0][2] = v[RATA_VKY_KEY_SAT] * 0.01f;
        f.k[0][3] = v[RATA_VKY_TOLERANCE];
        f.k[1][0] = v[RATA_VKY_SOFTNESS];
        f.k[1][1] = v[RATA_VKY_LUMA_LOW] * 0.01f;
        f.k[1][2] = v[RATA_VKY_LUMA_HIGH] * 0.01f;
        f.k[1][3] = v[RATA_VKY_LUMA_SOFT] * 0.01f;
        int x = pick(1u << in);
        fx_pass(r, &f, x, in, -1, -1);
        int ch = (int)roundf(fabsf(v[RATA_VKY_CHOKE]) * sc);
        if (ch > 0) {
            for (int dir = 0; dir < 2; dir++) {
                fxcb(r, &f, 8);
                f.k[0][0] = dir ? 0.0f : 1.0f;
                f.k[0][1] = dir ? 1.0f : 0.0f;
                f.k[0][2] = (float)ch;
                f.k[0][3] = v[RATA_VKY_CHOKE] < 0.0f ? 1.0f : 0.0f;
                int t = pick(1u << x);
                fx_pass(r, &f, t, x, -1, -1);
                x = t;
            }
        }
        float fe = 0.5f * v[RATA_VKY_FEATHER] * sc;
        if (fe > 0.3f) x = fx_gauss(r, x, fe, fe, 0x8, 0u);
        float kd[3];
        {
            /* chroma direction of the key hue (zero luma), as in video/rata_vfx.c */
            float h6 = fmodf(v[RATA_VKY_KEY_HUE] / 60.0f, 6.0f);
            if (h6 < 0.0f) h6 += 6.0f;
            float xx = 1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f), cr = 0, cg = 0, cb = 0;
            int s6 = (int)h6;
            if (s6 == 0) { cr = 1; cg = xx; } else if (s6 == 1) { cr = xx; cg = 1; } else if (s6 == 2) { cg = 1; cb = xx; }
            else if (s6 == 3) { cg = xx; cb = 1; } else if (s6 == 4) { cr = xx; cb = 1; } else { cr = 1; cb = xx; }
            float y = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
            kd[0] = cr - y; kd[1] = cg - y; kd[2] = cb - y;
            float l = sqrtf(kd[0] * kd[0] + kd[1] * kd[1] + kd[2] * kd[2]);
            if (l > 1e-6f) { kd[0] /= l; kd[1] /= l; kd[2] /= l; }
        }
        float mg = v[RATA_VKY_MATTE_GAMMA];
        mg = mg < 0.05f ? 0.05f : (mg > 20.0f ? 20.0f : mg);
        fxcb(r, &f, 9);
        f.k[0][0] = 1.0f / mg;
        f.k[0][1] = v[RATA_VKY_INVERT] >= 0.5f ? 1.0f : 0.0f;
        f.k[0][2] = chroma ? v[RATA_VKY_SPILL] * 0.01f : 0.0f;
        f.k[0][3] = v[RATA_VKY_SPILL_RANGE];
        f.k[1][0] = (float)lroundf(v[RATA_VKY_VIEW]);
        f.k[1][1] = v[RATA_VKY_BG] >= 0.5f ? 1.0f : 0.0f;
        f.k[1][2] = clamp01f(v[RATA_VKY_MIX] * 0.01f);
        f.k[2][0] = v[RATA_VKY_BG_R] / 255.0f;
        f.k[2][1] = v[RATA_VKY_BG_G] / 255.0f;
        f.k[2][2] = v[RATA_VKY_BG_B] / 255.0f;
        f.k[3][0] = kd[0]; f.k[3][1] = kd[1]; f.k[3][2] = kd[2];
        f.k[3][3] = v[RATA_VKY_KEY_HUE];
        int o = pick(1u << x);
        fx_pass(r, &f, o, x, -1, -1);
        return o;
    }
    case RATA_VPROC_STYLIZE: {
        int org = in, x = in;
        float w = (float)(r->x1 - r->x0), h = (float)(r->y1 - r->y0);
        int blk = (int)roundf(v[RATA_VST_PIXELATE] * sc);
        float ca = v[RATA_VST_CA] * sc;
        if (blk >= 2 || fabsf(ca) > 0.05f) {
            fxcb(r, &f, 10);
            f.k[0][0] = blk >= 2 ? (float)blk : 0.0f;
            f.k[0][1] = ca / sqrtf(0.25f * w * w + 0.25f * h * h);
            f.k[0][2] = fabsf(ca) > 0.05f ? 1.0f : 0.0f;
            f.k[0][3] = 1.0f / (float)(blk >= 2 ? blk : 1);
            int t = pick((1u << x) | (1u << org));
            fx_pass(r, &f, t, x, -1, -1);
            x = t;
        }
        int gl = -1;
        float glow = v[RATA_VST_GLOW] * 0.01f;
        if (glow > 0.0001f) {
            float th = v[RATA_VST_GLOW_THRESH] * 0.01f;
            th = th < 0.0f ? 0.0f : (th > 0.99f ? 0.99f : th);
            fxcb(r, &f, 11);
            f.k[0][0] = th;
            gl = pick((1u << x) | (1u << org));
            fx_pass(r, &f, gl, x, -1, -1);
            float s = 0.5f * v[RATA_VST_GLOW_RADIUS] * sc;
            gl = fx_gauss(r, gl, s, s, 0x7, (1u << x) | (1u << org));
        }
        float vround = v[RATA_VST_VIG_ROUND] * 0.01f;
        vround = vround < -1.0f ? -1.0f : (vround > 1.0f ? 1.0f : vround);
        fxcb(r, &f, 12);
        f.k[0][0] = glow;
        f.k[0][1] = v[RATA_VST_VIGNETTE] * 0.01f;
        f.k[0][2] = 0.3f + 1.2f * clamp01f(v[RATA_VST_VIG_SIZE] * 0.01f);
        f.k[0][3] = 0.05f + 1.2f * clamp01f(v[RATA_VST_VIG_FEATHER] * 0.01f);
        f.k[1][0] = 2.0f + (vround < 0.0f ? -vround * 6.0f : 0.0f);
        f.k[1][1] = 1.0f + (vround > 0.0f ? vround * (h / w - 1.0f) : 0.0f);
        f.k[1][2] = v[RATA_VST_GRAIN] * 0.01f;
        f.k[1][3] = clamp01f(v[RATA_VST_GRAIN_COLOR] * 0.01f);
        f.k[2][0] = 1.0f / fmaxf(1.0f, v[RATA_VST_GRAIN_SIZE] * sc);
        f.k[2][2] = v[RATA_VST_POSTERIZE];
        f.k[2][3] = clamp01f(v[RATA_VST_SCANLINES] * 0.01f);
        f.k[3][0] = fmaxf(1.0f, v[RATA_VST_SCAN_SPACING] * sc);
        f.k[3][1] = gl >= 0 ? 1.0f : 0.0f;
        if (v[RATA_VST_GRAIN_ANIM] < 0.5f) f.op[2] = 0;
        int used = (1 << x) | (1 << org) | (gl >= 0 ? (1 << gl) : 0);
        int t = pick((unsigned)used);
        fx_pass(r, &f, t, x, gl, -1);
        return fx_mix(r, t, org, clamp01f(v[RATA_VST_MIX] * 0.01f));
    }
    case RATA_VPROC_TRANSFORM: {
        float m[4], tr[2];
        rata_vfx_transform_matrix(fx, (float)(r->x1 - r->x0) / (float)(r->y1 - r->y0), m, tr);
        fxcb(r, &f, 13);
        f.k[0][0] = m[0]; f.k[0][1] = m[1]; f.k[0][2] = m[2]; f.k[0][3] = m[3];
        f.k[1][0] = tr[0]; f.k[1][1] = tr[1];
        f.k[1][2] = (float)lroundf(v[RATA_VTR_EDGE]);
        int o = pick(1u << in);
        fx_pass(r, &f, o, in, -1, -1);
        return o;
    }
    default:
        return in;
    }
}

/* Runs a chain on work texture 0 (already holding the area's picture, alpha 1) and blends
   the result into the frame with its alpha; over_black: the area is cleared first */
static void fx_chain(RataGpu* g, int x0, int y0, int x1, int y1, const RataVideoFx* fx, int n_fx, bool over_black,
                     float transp) {
    FxRun r;
    r.g     = g;
    r.x0    = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
    r.sc    = (float)(y1 - y0) / 1080.0f;
    r.frame = rata_vfx_frame_now();
    D3D11_RECT sc = { x0, y0, x1, y1 };
    ID3D11DeviceContext_RSSetScissorRects(g->ctx, 1, &sc);
    ID3D11DeviceContext_PSSetConstantBuffers(g->ctx, 1, 1, &g->cb_fx);
    int cur = 0;
    for (int k = 0; k < n_fx && k < RATA_MAX_VFX; k++) cur = fx_one(&r, &fx[k], cur);

    unbind_srvs(g);
    ID3D11DeviceContext_OMSetRenderTargets(g->ctx, 1, &g->rt_rtv, NULL);
    ID3D11DeviceContext_PSSetShader(g->ctx, g->ps_main, NULL, 0);
    if (over_black) {
        draw_quad(g, NULL, (float)x0, (float)y0, (float)x1, (float)y1, 0.0f, 0.0f, 1.0f, 1.0f, 1, NULL, 0);
    }
    GpuFxCB f;
    fxcb(&r, &f, 0);
    f.k[0][0] = transp;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)g->cb_fx, 0, NULL, &f, 0, 0);
    area_quad(&r);
    ID3D11DeviceContext_PSSetShaderResources(g->ctx, 0, 1, &g->wk_srv[cur]);
    ID3D11DeviceContext_PSSetShader(g->ctx, g->ps_fx, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(g->ctx, g->bs_alpha, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_Draw(g->ctx, 4, 0);
    ID3D11DeviceContext_OMSetBlendState(g->ctx, NULL, NULL, 0xFFFFFFFFu);

    unbind_srvs(g);
    g->bound = false;
    bind_frame(g);   /* frame target, ps_main, full scissor */
}

void rata_gpu_draw(RataGpu* g, int slot, const uint8_t* src_px, int src_w, int src_h,
                   int sx, int sy, int sw, int sh, int fx, int fy, int fw, int fh,
                   const RataVideoFx* vfx, int n_fx, float transp) {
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
    bool table = vfx && rata_vfx_chain_has_table(vfx, n_fx);
    if (table || transp > 0.001f) {
        int x0 = fx < 0 ? 0 : fx, y0 = fy < 0 ? 0 : fy;
        int x1 = fx + fw > g->w ? g->w : fx + fw, y1 = fy + fh > g->h ? g->h : fy + fh;
        if (x1 - x0 < 2 || y1 - y0 < 2 || !fx_targets(g)) return;
        /* the scaled picture into work texture 0, then the chain */
        D3D11_RECT sc = { x0, y0, x1, y1 };
        ID3D11DeviceContext_RSSetScissorRects(g->ctx, 1, &sc);
        ID3D11DeviceContext_OMSetRenderTargets(g->ctx, 1, &g->wk_rtv[0], NULL);
        /* a chain without table processors runs in this first pass; the blend applies the transparency */
        draw_quad(g, t->srv, (float)fx, (float)fy, (float)(fx + fw), (float)(fy + fh),
                  0.0f, 0.0f, 1.0f, 1.0f, 0, table ? NULL : vfx, table ? 0 : n_fx);
        fx_chain(g, x0, y0, x1, y1, vfx, table ? n_fx : 0, false, transp);
        return;
    }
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
    if (rata_vfx_chain_has_table(fx, n_fx)) {
        if (x1 - x0 < 2 || y1 - y0 < 2 || !fx_targets(g)) return;
        D3D11_BOX wb = { (UINT)x0, (UINT)y0, 0, (UINT)x1, (UINT)y1, 1 };
        ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)g->wk_tex[0], 0, (UINT)x0, (UINT)y0, 0,
                                                  (ID3D11Resource*)g->rt_tex, 0, &wb);
        fx_chain(g, x0, y0, x1, y1, fx, n_fx, true, 0.0f);
        return;
    }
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
