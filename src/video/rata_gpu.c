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
#define GPU_TABS     4
#define GPU_OPT3     (1u << 15) /* D3DCOMPILE_OPTIMIZATION_LEVEL3 */

/* ---- Shaders --------------------------------------------------------------------------
 * One quad per draw, generated from SV_VertexID (no vertex buffer); every pass works in target
 * pixels. The formulas are the ones of rata_vfx.c and read the same constants
 * (rata_vfx_consts). The last pass of a view dithers its float result into the 8-bit frame
 * (fin); ps_out does that for a float frame; ps_y / ps_uv repeat the CPU's integer BT.709
 * converter exactly. */
static const char kHlslA[] =
"cbuffer FX : register(b0) {\n"
"    float4 f_dst;\n"      /* NDC x0 y0 x1 y1 */
"    float4 f_size;\n"     /* g_tex w, h, 1/w, 1/h */
"    float4 f_rect;\n"     /* texels of g_tex that count: x0 y0 x1 y1 */
"    float4 f_box;\n"      /* the view's box in target pixels: x y w h */
"    int4   f_op;\n"       /* -, 1 = g_tex has no alpha, frame counter, end (fin) */
"    float4 f_off;\n"      /* target pixel of g_tex's first texel (passes that read one texel), colours (cconv) */
"    float4 f_org;\n"      /* target pixel of t_org's first texel, 1 = no alpha there, opacity */
"    float4 f_k[10];\n"
"    float4 f_hdr;\n"     /* reference white, peak (nits), HLG system gamma - 1, (1 - gamma) / gamma */
"};\n"
"Texture2D    g_tex : register(t0);\n"
"Texture2D    t_tab : register(t1);\n"
"Texture2D    t_aux : register(t2);\n"
"Texture2D    t_org : register(t3);\n"
"Texture3D    t_lut : register(t4);\n"
"SamplerState g_smp : register(s0);\n"
"float4 vs_main(uint id : SV_VertexID) : SV_Position {\n"
"    float2 t = float2((float)(id & 1u), (float)(id >> 1));\n"
"    return float4(lerp(f_dst.x, f_dst.z, t.x), lerp(f_dst.y, f_dst.w, t.y), 0.0, 1.0);\n"
"}\n"
"float4 LD(Texture2D t, int2 p) { p = clamp(p, int2(f_rect.xy), int2(f_rect.zw) - 1); return t.Load(int3(p, 0)); }\n"
"float4 SPL(Texture2D t, float2 p) { p = clamp(p, f_rect.xy + 0.5, f_rect.zw - 0.5); return t.SampleLevel(g_smp, p * f_size.zw, 0); }\n"
"float dith(int2 p) {\n"
"    uint h = (uint(p.x) * 12664745u + uint(p.y) * 9560333u) & 0xFFFFFFu;\n"
"    return (float(h) / 16777216.0 - 0.5) * 0.74;\n"
"}\n"
/* Light and colours: the formulas of media/rata_hdr.c. cconv: 1 = normal sRGB signal to the signal of an HDR frame,
   2 = PQ to it, 3 = it to PQ, 4 = it tone mapped */
"float3 sl(float3 v) { float3 a = abs(v); return sign(v) * (a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4)); }\n"
"float3 ls(float3 v) { float3 a = abs(v); return sign(v) * (a <= 0.0031308 ? a * 12.92 : 1.055 * pow(max(a, 1e-9), 1.0 / 2.4) - 0.055); }\n"
"float3 pqe(float3 n) { float3 p = pow(max(n, 0.0) / 10000.0, 0.1593017578125); return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), 78.84375); }\n"
"float3 pqd(float3 v) { float3 p = pow(max(v, 0.0), 1.0 / 78.84375); return 10000.0 * pow(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125); }\n"
"float3 to2020(float3 c) { return float3(dot(c, float3(0.627403896, 0.329283038, 0.043313066)), dot(c, float3(0.069097289, 0.919540395, 0.011362316)), dot(c, float3(0.016391439, 0.088013308, 0.895595253))); }\n"
"float3 to709(float3 c) { return float3(dot(c, float3(1.660491002, -0.587641139, -0.072849863)), dot(c, float3(-0.124550475, 1.132899897, -0.008349422)), dot(c, float3(-0.018150763, -0.100578898, 1.118729661))); }\n"
"float3 tone(float3 c) {\n"
"    const float k = 0.85, p = (f_hdr.y / f_hdr.x - k) / (1.0 - k);\n"
"    float m = max(c.r, max(c.g, c.b));\n"
"    if (m > k) { float t = (m - k) / (1.0 - k); c *= min(k + (1.0 - k) * t * (1.0 + t / (p * p)) / (1.0 + t), 1.0) / m; }\n"
"    c = to709(c);\n"
"    float lo = min(c.r, min(c.g, c.b)), y = dot(c, float3(0.2126, 0.7152, 0.0722));\n"
"    if (lo < 0.0 && y > 0.0) c = y + (c - y) * y / (y - lo);\n"
"    return ls(saturate(c));\n"
"}\n"
"float3 cconv(float m, float3 c) {\n"
"    [branch] if (m < 1.5) return ls(to2020(sl(c)));\n"
"    [branch] if (m < 2.5) return ls(pqd(c) / f_hdr.x);\n"
"    [branch] if (m < 3.5) return pqe(f_hdr.x * sl(c));\n"
"    return tone(sl(c));\n"
"}\n"
/* End of a pass. 0: as it is, 1: opaque into 8 bits, 2: blended (premultiplied) into 8 bits,
   3: already premultiplied, 4: blended into the float frame */
"float4 fin(float4 c, float2 pos) {\n"
"    [branch] if (f_off.z > 0.5) c.rgb = cconv(f_off.z, c.rgb);\n"
"    [branch] if (f_op.w == 0) return c;\n"
"    if (f_op.w == 1) return float4(floor(saturate(c.rgb) * 255.0 + 0.5 + dith(int2(pos))) / 255.0, 1.0);\n"
"    if (f_op.w != 3) { c.a *= f_org.w; c.rgb *= c.a; }\n"
"    if (f_op.w != 4) c.rgb += dith(int2(pos)) / 255.0;\n"
"    return c;\n"
"}\n"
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
"float hue2rgb(float p, float q, float t) {\n"
"    if (t < 0.0) t += 1.0;\n"
"    if (t > 1.0) t -= 1.0;\n"
"    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;\n"
"    if (t < 0.5) return q;\n"
"    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;\n"
"    return p;\n"
"}\n"
"float tabl(float x, int row) {\n"
"    float u = saturate(x) * 1023.0; int i = (int)u;\n"
"    return lerp(t_tab.Load(int3(i, row, 0)).r, t_tab.Load(int3(min(i + 1, 1023), row, 0)).r, u - (float)i);\n"
"}\n"
"float tabh(float h, int row) {\n"
"    float u = h * 1024.0; int i = (int)u;\n"
"    return lerp(t_tab.Load(int3(i & 1023, row, 0)).r, t_tab.Load(int3((i + 1) & 1023, row, 0)).r, u - (float)i);\n"
"}\n"
"float hdist(float a, float b) { float d = abs(a - b); if (d >= 360.0) d -= 360.0; return d > 180.0 ? 360.0 - d : d; }\n"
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
"float4 cubw(float f) {\n"
"    return float4(f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f),\n"
"                  f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f));\n"
"}\n"
"float3 lut3(float3 c) {\n"
"    float3 u = saturate((c - f_k[6].xyz) * f_k[7].xyz), o;\n"
"    if (f_k[2].w < 1.5) {\n"
"        o = float3(tabl(u.r, 9), tabl(u.g, 10), tabl(u.b, 11));\n"
"    } else {\n"
"        float  n = f_k[6].w;\n"
"        float3 s = u * (n - 1.0);\n"
"        int3   b = min(int3(s), int(n) - 2);\n"
"        float3 f = s - float3(b);\n"
"        int hi = f.r >= f.g ? (f.r >= f.b ? 0 : 2) : (f.g >= f.b ? 1 : 2);\n"
"        int lo = f.r < f.g ? (f.r < f.b ? 0 : 2) : (f.g < f.b ? 1 : 2);\n"
"        int md = 3 - hi - lo;\n"
"        int3 a1 = int3(hi == 0, hi == 1, hi == 2), a2 = a1 + int3(md == 0, md == 1, md == 2);\n"
"        float fh = max(f.r, max(f.g, f.b)), fl = min(f.r, min(f.g, f.b)), fm = f.r + f.g + f.b - fh - fl;\n"
"        o = t_lut.Load(int4(b, 0)).rgb * (1.0 - fh) + t_lut.Load(int4(b + a1, 0)).rgb * (fh - fm)\n"
"          + t_lut.Load(int4(b + a2, 0)).rgb * (fm - fl) + t_lut.Load(int4(b + 1, 0)).rgb * fl;\n"
"    }\n"
"    return saturate(lerp(c, o, f_k[4].w));\n"
"}\n"
"float3 blendm(int m, float3 d, float3 s) {\n"
"    if (m == 1) return min(d + s, 1.0);\n"
"    if (m == 2) return 1.0 - (1.0 - d) * (1.0 - s);\n"
"    if (m == 3) return d * s;\n"
"    if (m == 4) return d < 0.5 ? 2.0 * d * s : 1.0 - 2.0 * (1.0 - d) * (1.0 - s);\n"
"    if (m == 5) {\n"
"        float3 g = d <= 0.25 ? ((16.0 * d - 12.0) * d + 4.0) * d : sqrt(max(d, 0.0));\n"
"        return s <= 0.5 ? d - (1.0 - 2.0 * s) * d * (1.0 - d) : d + (2.0 * s - 1.0) * (g - d);\n"
"    }\n"
"    if (m == 6) return max(d, s);\n"
"    if (m == 7) return min(d, s);\n"
"    if (m == 8) return abs(d - s);\n"
"    return s;\n"
"}\n";

static const char kHlslB[] =
"float4 fx_main(float4 pos) {\n"
"    int2   ip = int2(pos.xy);\n"
"    float2 lp = pos.xy - f_box.xy;\n"
"    float2 sz = f_box.zw;\n"
"    float4 k0 = f_k[0], k1 = f_k[1], k2 = f_k[2], k3 = f_k[3], k4 = f_k[4];\n"
"    const int op = FXOP;\n"                               /* compiled once per operation */
"    if (op == 20) return k0;\n"                          /* plain colour */
"    float4 c  = LD(g_tex, ip - int2(f_off.xy));\n"
"    if (f_op.y) c.a = 1.0;\n"
"    if (op == 1) {\n"                           /* Color */
"        bool lf = k3.w > 0.5, lu = k2.w > 0.5;\n"
"        float3 r = c.rgb;\n"
"        if (f_k[8].w > 0.5) {\n"                         /* a camera's log into the frame */
"            float3 l = float3(tabl(r.r, 12), tabl(r.g, 13), tabl(r.b, 14));\n"
"            float3 m0 = float3(f_k[8].x, f_k[8].y, 1.0 - f_k[8].x - f_k[8].y);\n"
"            float3 m1 = float3(f_k[8].z, f_k[9].x, 1.0 - f_k[8].z - f_k[9].x);\n"
"            float3 m2 = float3(f_k[9].y, f_k[9].z, 1.0 - f_k[9].y - f_k[9].z);\n"
"            l = max(float3(dot(m0, l), dot(m1, l), dot(m2, l)), 0.0);\n"
"            l = l / (l + 0.02);\n"
"            if (lu && lf) r = float3(tabl(l.r, 15), tabl(l.g, 15), tabl(l.b, 15));\n"
"            else          r = float3(tabl(l.r, 16), tabl(l.g, 17), tabl(l.b, 18));\n"   /* and the tone stage */
"        }\n"
"        if (lu && lf) r = lut3(r);\n"
"        if (!(f_k[8].w > 0.5) || (lu && lf)) r = float3(tabl(r.r, 0), tabl(r.g, 1), tabl(r.b, 2));\n"
"        if (k1.w > 0.5) {\n"
"            if (k2.z > 0.5) r = saturate(float3(dot(k3.xyz, r), dot(k4.xyz, r), dot(f_k[5].xyz, r)));\n"
"            float sf = k0.x, br = 1.0, rot = k0.z;\n"
"            if (k1.x > 0.5 || abs(k0.y) > 1e-4 || k2.x > 0.5) {\n"
"                float s;\n"
"                float h = hsvh(r, s);\n"
"                if (k1.x > 0.5) {\n"
"                    sf *= 1.0 + tabh(h, 3) * s;\n"
"                    br *= 1.0 + tabh(h, 6) * s;\n"
"                    rot += tabh(h, 4) * 180.0;\n"
"                }\n"
"                if (k2.x > 0.5) sf *= 1.0 + tabl(s, 7);\n"
"                if (abs(k0.y) > 1e-4) sf *= 1.0 + k0.y * (1.0 - s);\n"
"            }\n"
"            float y = lum(r);\n"
"            if (k1.y > 0.5) sf *= 1.0 + tabl(y, 5);\n"
"            if (k2.y > 0.5) br *= 1.0 + tabl(y, 8);\n"
"            sf = max(sf, 0.0); br = max(br, 0.0);\n"
"            if (abs(rot) > 1e-3) {\n"
"                float a = radians(rot), cs = cos(a), sn = sin(a);\n"
"                float3 r2;\n"
"                r2.r = dot(r, float3(0.213 + cs * 0.787 - sn * 0.213, 0.715 - cs * 0.715 - sn * 0.715, 0.072 - cs * 0.072 + sn * 0.928));\n"
"                r2.g = dot(r, float3(0.213 - cs * 0.213 + sn * 0.143, 0.715 + cs * 0.285 + sn * 0.140, 0.072 - cs * 0.072 - sn * 0.283));\n"
"                r2.b = dot(r, float3(0.213 - cs * 0.213 - sn * 0.787, 0.715 - cs * 0.715 + sn * 0.715, 0.072 + cs * 0.928 + sn * 0.072));\n"
"                r = r2;\n"
"                y = lum(r);\n"
"            }\n"
"            r = saturate(br * (y + (r - y) * sf));\n"
"        }\n"
"        if (lu && !lf) r = lut3(r);\n"
"        if (k0.w > 0.5) r = 16.0 / 255.0 + r * (219.0 / 255.0);\n"
"        return float4(lerp(c.rgb, r, k1.z), c.a);\n"
"    } else if (op == 2) {\n"                            /* edge-preserving smoothing, one direction */
"        float3 acc = 0.0;\n"
"        float ws = 0.0;\n"
"        int r = int(k0.z);\n"
"        [loop] for (int o = -r; o <= r; o++) {\n"
"            float3 q = LD(g_tex, ip + int2(k0.xy) * o).rgb;\n"
"            float3 dd = abs(q - c.rgb);\n"
"            float d = max(dd.r, max(dd.g, dd.b));\n"
"            float w = exp(-float(o * o) * k1.x - d * d * k1.y);\n"
"            acc += w * q; ws += w;\n"
"        }\n"
"        return float4(c.rgb + k0.w * (acc / ws - c.rgb), c.a);\n"
"    } else if (op == 3) {\n"                            /* Gaussian, one direction: texel pairs through the sampler */
"        float4 acc = c;\n"
"        float ws = 1.0;\n"
"        int n = int(k0.w);\n"
"        [loop] for (int o = 1; o <= n; o += 2) {\n"
"            float w1 = exp(-float(o * o) * k0.z), w2 = exp(-float((o + 1) * (o + 1)) * k0.z), w = w1 + w2;\n"
"            float2 d = k0.xy * ((float)o + w2 / w);\n"
"            acc += w * (SPL(g_tex, pos.xy + d) + SPL(g_tex, pos.xy - d));\n"
"            ws += 2.0 * w;\n"
"        }\n"
"        return acc / ws;\n"
"    } else if (op == 4) {\n"                            /* clarity: aux = blurred */
"        float3 a = LD(t_aux, ip).rgb;\n"
"        float y = 2.0 * lum(c.rgb) - 1.0, k = max(k0.x * (1.0 - y * y), -1.0);\n"
"        return float4(saturate(c.rgb + k * (c.rgb - a)), c.a);\n"
"    } else if (op == 5) {\n"                            /* sharpen: aux = blurred */
"        float3 d = c.rgb - LD(t_aux, ip).rgb;\n"
"        return float4(saturate(c.rgb + k0.x * sign(d) * max(abs(d) - k0.y, 0.0)), c.a);\n"
"    } else if (op == 6) {\n"                            /* mix with the processor's input */
"        return lerp(LD(t_org, ip), c, k0.x);\n"
"    } else if (op == 7) {\n"                            /* raw key matte */
"        float y = lum(c.rgb);\n"
"        float lt = smt(k1.y - k1.w, k1.y, y) * (1.0 - smt(k1.z, k1.z + k1.w, y));\n"
"        float a = lt;\n"
"        if (k0.x < 0.5) {\n"
"            float s;\n"
"            float hd = hdist(hsvh(c.rgb, s) * 360.0, k0.y);\n"
"            a = 1.0 - (1.0 - smt(k0.w, k0.w + k1.x, hd)) * smt(k0.z - k2.x, k0.z + k2.x, s) * lt;\n"
"        } else if (k0.x > 1.5) a = 1.0;\n"
"        return a;\n"
"    } else if (op == 8) {\n"                            /* matte min / max, one direction */
"        float m = c.r;\n"
"        int r = int(k0.z);\n"
"        [loop] for (int o = -r; o <= r; o++) {\n"
"            float v = LD(g_tex, ip + int2(k0.xy) * o).r;\n"
"            m = k0.w > 0.5 ? max(m, v) : min(m, v);\n"
"        }\n"
"        return m;\n"
"    } else if (op == 9) {\n"                            /* key: g_tex = matte, org = picture */
"        float4 p = t_org.Load(int3(ip - int2(f_org.xy), 0));\n"
"        if (f_org.z > 0.5) p.a = 1.0;\n"
"        float a = saturate((c.r - k2.y) * k2.z);\n"
"        if (k3.x != 1.0) a = pow(max(a, 1e-8), k3.x);\n"
"        if (k2.w > 0.5) a = 1.0 - a;\n"
"        if (k4.z > 0.5) {\n"
"            float4 k7 = f_k[7], k8 = f_k[8];\n"
"            float2 dd = lp - k7.xy;\n"
"            float2 u = abs(float2(k7.z * dd.x + k7.w * dd.y, -k7.w * dd.x + k7.z * dd.y));\n"
"            float2 q = u - (k8.xy - k8.zw);\n"
"            float d = max(u.x - k8.x, u.y - k8.y);\n"
"            if (q.x > 0.0 && q.y > 0.0) {\n"
"                float2 e = q / k8.zw;\n"
"                float e0 = length(e), e1 = length(e / k8.zw);\n"
"                d = e1 > 1e-9 ? e0 * (e0 - 1.0) / e1 : -min(k8.z, k8.w);\n"
"            }\n"
"            float t = saturate(0.5 - d * f_k[9].x);\n"
"            if (f_k[9].x < 0.999) t = t * t * (3.0 - 2.0 * t);\n"
"            a *= k4.w > 0.5 ? 1.0 - t : t;\n"
"        }\n"
"        float3 cc = p.rgb;\n"
"        float oa = a * p.a;\n"
"        if (k3.y > 0.0) {\n"
"            float s;\n"
"            float hd = hdist(hsvh(p.rgb, s) * 360.0, k0.y);\n"
"            float hw = 1.0 - smt(0.5 * k3.z, k3.z, hd);\n"
"            float amt = dot(p.rgb - lum(p.rgb), f_k[6].xyz);\n"
"            if (amt > 0.0) cc -= k3.y * hw * amt * f_k[6].xyz;\n"
"        }\n"
"        int view = int(k3.w + 0.5);\n"
"        if (view == 1)      { cc = oa; oa = 1.0; }\n"
"        else if (view == 2) { cc = p.rgb; oa = p.a; }\n"
"        else if (k4.x > 0.5) { cc = f_k[5].rgb + (cc - f_k[5].rgb) * oa; oa = 1.0; }\n"
"        return float4(saturate(p.rgb + k4.y * (cc - p.rgb)), p.a + k4.y * (oa - p.a));\n"
"    } else if (op == 10) {\n"                           /* pixelate + chromatic aberration */
"        float2 p = lp;\n"
"        if (k2.y > 0.5) p = (floor(lp * k3.z) + 0.5) * k2.y;\n"
"        float4 t2 = SPL(g_tex, f_box.xy + p);\n"
"        if (k3.y != 0.0) {\n"
"            float2 ctr = 0.5 * sz, d = p - ctr;\n"
"            t2.r = SPL(g_tex, f_box.xy + ctr + d * (1.0 + k3.y)).r;\n"
"            t2.b = SPL(g_tex, f_box.xy + ctr + d * (1.0 - k3.y)).b;\n"
"        }\n"
"        return t2;\n"
"    } else if (op == 11) {\n"                           /* glow source */
"        return float4(max(0.0, (c.rgb - k0.x) / (1.0 - k0.x)) * (k0.y > 0.5 ? c.a : 1.0), 1.0);\n"
"    } else if (op == 12) {\n"                           /* glow, vignette, grain, posterize, scanlines */
"        float3 cc = c.rgb;\n"
"        if (k0.x > 1e-4) cc = 1.0 - (1.0 - cc) * (1.0 - saturate(k0.x * LD(t_aux, ip).rgb));\n"
"        if (abs(k0.y) > 1e-4) {\n"
"            float2 n2 = lp / (0.5 * sz) - 1.0;\n"
"            float d = pow(pow(abs(n2.x), k1.x) + pow(abs(n2.y * k1.y), k1.x), 1.0 / k1.x);\n"
"            float t = smt(k0.z, k0.z + k0.w, d);\n"
"            cc = k0.y > 0.0 ? cc * (1.0 - k0.y * t) : cc - (1.0 - cc) * k0.y * t;\n"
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
"    } else if (op == 13) {\n"                           /* Transform: inverse map, bicubic; k2 = box to texels */
"        float hh = 0.5 * sz.y, hw = 0.5 * sz.x;\n"
"        float X = (lp.x - hw) / hh - k1.x, Y = (lp.y - hh) / hh - k1.y;\n"
"        float u = (k0.x * X + k0.y * Y) * hh + hw, v = (k0.z * X + k0.w * Y) * hh + hh;\n"
"        int mode = int(k1.z + 0.5);\n"
"        bool o = false;\n"
"        u = edgec(u, sz.x, mode, o);\n"
"        v = edgec(v, sz.y, mode, o);\n"
"        if (o) return float4(0.0, 0.0, 0.0, mode == 1 ? 0.0 : 1.0);\n"
"        float2 q = float2(u, v) * k2.xy + k2.zw - 0.5, b = floor(q);\n"
"        float4 wx = cubw(q.x - b.x), wy = cubw(q.y - b.y), acc = 0.0;\n"
"        if (k1.w < 0.5) {\n"                             /* opaque: the two middle texels in one read */
"            float2 m = float2(wx.y + wx.z, wy.y + wy.z), e = b + 0.5 + float2(wx.z, wy.z) / m;\n"
"            float3 X = float3(b.x - 0.5, e.x, b.x + 2.5), Y3 = float3(b.y - 0.5, e.y, b.y + 2.5);\n"
"            float3 A = float3(wx.x, m.x, wx.w), B = float3(wy.x, m.y, wy.w);\n"
"            [unroll] for (int i = 0; i < 9; i++) acc += A[i % 3] * B[i / 3] * SPL(g_tex, float2(X[i % 3], Y3[i / 3]));\n"
"            return float4(saturate(acc.rgb), 1.0);\n"
"        }\n"
"        [loop] for (int j = 0; j < 4; j++) {\n"
"            float4 a0 = LD(g_tex, int2(b) + int2(-1, j - 1)), a1 = LD(g_tex, int2(b) + int2(0, j - 1));\n"
"            float4 a2 = LD(g_tex, int2(b) + int2(1, j - 1)),  a3 = LD(g_tex, int2(b) + int2(2, j - 1));\n"
"            a0.rgb *= a0.a; a1.rgb *= a1.a; a2.rgb *= a2.a; a3.rgb *= a3.a;\n"
"            acc += wy[j] * (wx.x * a0 + wx.y * a1 + wx.z * a2 + wx.w * a3);\n"
"        }\n"
"        acc.rgb *= acc.a > 1e-5 ? 1.0 / acc.a : 0.0;\n"
"        return saturate(acc);\n"
"    } else if (op == 14) {\n"                           /* halve: box average */
"        return SPL(g_tex, f_rect.xy + lp * k0.xy);\n"
"    } else if (op == 15) {\n"                           /* enlarge a reduced blur */
"        return SPL(g_tex, f_rect.xy + lp * k0.xy);\n"
"    } else if (op == 16) {\n"
"        return float4(c.rgb * c.a, c.a);\n"
"    } else if (op == 17) {\n"
"        return float4(c.a > 1e-5 ? c.rgb / c.a : 0.0, c.a);\n"
"    } else if (op == 18) {\n"                           /* HSL */
"        float3 r = c.rgb;\n"
"        float mx = max(r.r, max(r.g, r.b)), mn = min(r.r, min(r.g, r.b)), d = mx - mn;\n"
"        if (d > 1e-5) {\n"
"            float l = 0.5 * (mx + mn);\n"
"            float s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));\n"
"            float h6;\n"
"            if (mx == r.r)      h6 = (r.g - r.b) / d + ((r.g < r.b) ? 6.0 : 0.0);\n"
"            else if (mx == r.g) h6 = (r.b - r.r) / d + 2.0;\n"
"            else                h6 = (r.r - r.g) / d + 4.0;\n"
"            h6 += k0.x;\n"
"            h6 -= 6.0 * floor(h6 / 6.0);\n"
"            s = saturate(k0.y < 0.0 ? s * (1.0 + k0.y) : s + (1.0 - s) * k0.y);\n"
"            float q = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s), p = 2.0 * l - q, hn = h6 / 6.0;\n"
"            r = float3(hue2rgb(p, q, hn + 1.0 / 3.0), hue2rgb(p, q, hn), hue2rgb(p, q, hn - 1.0 / 3.0));\n"
"        }\n"
"        if (k0.z > 0.0)      r += (1.0 - r) * k0.z;\n"
"        else if (k0.z < 0.0) r *= max(1.0 + k0.z, 0.0);\n"
"        return float4(saturate(r), c.a);\n"
"    } else if (op == 19) {\n"                           /* Light Curve */
"        return float4(tabl(c.r, 0), tabl(c.g, 0), tabl(c.b, 0), c.a);\n"
"    } else if (op == 21) {\n"                           /* transition: g_tex = old picture, blended premultiplied */
"        float2 uv = pos.xy * f_size.zw;\n"
"        int m = int(k0.x + 0.5);\n"
"        float n = k0.y, ok = 1.0 - n;\n"
"        if (m == 1) { ok = n < 0.5 ? 1.0 - 2.0 * n : 0.0; n = n < 0.5 ? 0.0 : 2.0 * n - 1.0; }\n"
"        else if (m > 1) { n = saturate((n * (1.0 + k0.z) - (m == 2 ? uv.x : uv.y)) / k0.z); ok = 1.0 - n; }\n"
"        return float4(c.rgb * ok, 1.0 - n);\n"
"    } else if (op == 22) {\n"                           /* blend mode: aux = frame underneath */
"        float3 d = LD(t_aux, ip).rgb;\n"
"        [branch] if (k0.z > 0.5) {\n"                  /* HDR: what is above white goes on */
"            float3 s = cconv(k0.z, c.rgb), r;\n"
"            int m = int(k0.y + 0.5);\n"
"            if (m == 1) r = d + s;\n"
"            else if (m == 2 || m == 4 || m == 5) r = blendm(m, saturate(d), saturate(s)) + max(d - 1.0, 0.0) + (m == 2 ? max(s - 1.0, 0.0) : 0.0);\n"
"            else r = blendm(m, d, s);\n"
"            return float4(lerp(d, r, c.a * k0.x), 1.0);\n"
"        }\n"
"        return float4(lerp(d, blendm(int(k0.y + 0.5), d, c.rgb), c.a * k0.x), 1.0);\n"
"    }\n"
"    return c;\n"                                        /* op 0: final blend */
"}\n"
"float4 ps_fx(float4 pos : SV_Position) : SV_Target { return fin(fx_main(pos), pos.xy); }\n";

static const char kHlslC[] =
/* Resampling. t1 / t2 list, per output column / row, the source positions to read and their weights
   (rata_vfx_axis; neighbours of the same sign share one filtered read).
   k0: reads across, reads down, 1 = exact texels, end (0 raw, 1 clamp, 2 unpremultiply + clamp)
   k1: turned picture to texels: origin; first target pixel   k2: ... its x axis, its y axis
   k3: premultiply, no alpha, pass (0 both axes, 1 across, 2 down), first source row in the pass between */
"float4 rd(float2 p) {\n"
"    p = f_k[1].xy + p.x * f_k[2].xy + p.y * f_k[2].zw;\n"
"    float4 c;\n"
"    [branch] if (f_k[0].z > 0.5) c = g_tex.Load(int3(int2(p), 0)); else c = g_tex.SampleLevel(g_smp, p * f_size.zw, 0);\n"
"    if (f_k[3].x > 0.5) c.rgb *= c.a;\n"
"    if (f_k[3].y > 0.5) c.a = 1.0;\n"
"    return c;\n"
"}\n"
"float4 ps_scale(float4 pos : SV_Position) : SV_Target {\n"
"    int2   o = int2(pos.xy) - int2(f_k[1].zw);\n"
"    int    tx = int(f_k[0].x), ty = int(f_k[0].y), ps = int(f_k[3].z + 0.5);\n"
"    float4 acc = 0.0;\n"
"    [loop] for (int j = 0; j < ty; j++) {\n"
"        float2 ey = ps == 1 ? float2((float)o.y + f_k[3].w + 0.5, 1.0) : t_aux.Load(int3(j, o.y, 0)).xy;\n"
"        float4 row = 0.0;\n"
"        [loop] for (int i = 0; i < tx; i++) {\n"
"            float2 ex = ps == 2 ? float2((float)o.x + 0.5, 1.0) : t_tab.Load(int3(i, o.x, 0)).xy;\n"
"            row += ex.y * rd(float2(ex.x, ey.x));\n"
"        }\n"
"        acc += ey.y * row;\n"
"    }\n"
"    if (f_k[0].w > 1.5) acc.rgb *= acc.a > 1e-5 ? 1.0 / acc.a : 0.0;\n"
"    if (f_k[0].w > 0.5) acc = saturate(acc);\n"
"    return fin(acc, pos.xy);\n"
"}\n"
"float4 ps_scale2(float4 pos : SV_Position) : SV_Target {\n"   /* both axes, filtered reads, no alpha */
"    int2   o = int2(pos.xy) - int2(f_k[1].zw);\n"
"    int    tx = int(f_k[0].x), ty = int(f_k[0].y);\n"
"    float3 acc = 0.0;\n"
"    float2 ax = f_k[2].xy * f_size.zw, ay = f_k[2].zw * f_size.zw, a0 = f_k[1].xy * f_size.zw;\n"
"    float2 ex[8];\n"
"    [unroll] for (int t = 0; t < 8; t++) ex[t] = t_tab.Load(int3(min(t, tx - 1), o.x, 0)).xy;\n"
"    [loop] for (int j = 0; j < ty; j++) {\n"
"        float2 ey = t_aux.Load(int3(j, o.y, 0)).xy, b = a0 + ey.x * ay;\n"
"        float3 row = ex[0].y * g_tex.SampleLevel(g_smp, b + ex[0].x * ax, 0).rgb;\n"
"        [loop] for (int i = 1; i < tx; i++) row += ex[i].y * g_tex.SampleLevel(g_smp, b + ex[i].x * ax, 0).rgb;\n"
"        acc += ey.y * row;\n"
"    }\n"
"    return fin(float4(saturate(acc), 1.0), pos.xy);\n"
"}\n"
"float4 ps_copy(float4 pos : SV_Position) : SV_Target {\n"   /* 1:1, 8 bits to 8 bits */
"    return float4(g_tex.Load(int3(int2(pos.xy) - int2(f_off.xy), 0)).rgb, 1.0);\n"
"}\n"
"float3 px255(int2 p) {\n"                                /* 8-bit values of a frame pixel; 8-bit pictures pass unchanged */
"    float3 c = g_tex.Load(int3(p, 0)).rgb;\n"
"    [branch] if (f_off.z > 0.5) c = cconv(f_off.z, c);\n"
"    return f_op.w ? floor(saturate(c) * 255.0 + 0.5 + dith(p)) : floor(c * 255.0 + 0.5);\n"
"}\n"
"float4 ps_out(float4 pos : SV_Position) : SV_Target {\n"
"    return float4(px255(int2(pos.xy)) / 255.0, 1.0);\n"
"}\n"
"float ps_y(float4 pos : SV_Position) : SV_Target {\n"
"    float3 c = px255(int2(pos.xy));\n"
"    float  y = floor((47.0 * c.r + 157.0 * c.g + 16.0 * c.b + 128.0) / 256.0) + 16.0;\n"
"    return saturate(y / 255.0);\n"
"}\n"
"float2 ps_uv(float4 pos : SV_Position) : SV_Target {\n"
"    int2   p = int2(pos.xy) * 2;\n"
"    float3 s = px255(p) + px255(p + int2(1, 0)) + px255(p + int2(0, 1)) + px255(p + int2(1, 1));\n"
"    float3 a = floor((s + 2.0) / 4.0);\n"
"    float  u = floor((-26.0 * a.r - 86.0 * a.g + 112.0 * a.b + 128.0) / 256.0) + 128.0;\n"
"    float  v = floor((112.0 * a.r - 102.0 * a.g - 10.0 * a.b + 128.0) / 256.0) + 128.0;\n"
"    return saturate(float2(u, v) / 255.0);\n"
"}\n"
/* 10 bits from a float frame. k0: 0 = BT.709, 1 = BT.2020 PQ, 2 = HLG */
"static const float HA = 0.17883277, HB = 0.28466892, HC = 0.55991073;\n"
"float3 sig10(int2 p) {\n"
"    float3 c = g_tex.Load(int3(clamp(p, int2(0, 0), int2(f_size.xy) - 1), 0)).rgb;\n"
"    [branch] if (f_k[0].x < 0.5) return saturate(c);\n"
"    c = max(sl(c), 0.0) * f_hdr.x;\n"
"    [branch] if (f_k[0].x < 1.5) return pqe(min(c, 10000.0));\n"
"    c /= f_hdr.y;\n"
"    float y = dot(c, float3(0.2627, 0.6780, 0.0593));\n"
"    c *= pow(max(y, 1e-9), f_hdr.w);\n"
"    return saturate(c <= 1.0 / 12.0 ? sqrt(3.0 * c) : HA * log(max(12.0 * c - HB, 1e-6)) + HC);\n"
"}\n"
"float2 kykb() { return f_k[0].x < 0.5 ? float2(0.2126, 0.0722) : float2(0.2627, 0.0593); }\n"
"float luma(float3 c) { float2 k = kykb(); return dot(c, float3(k.x, 1.0 - k.x - k.y, k.y)); }\n"
"float ps_y10(float4 pos : SV_Position) : SV_Target {\n"
"    int2 p = int2(pos.xy);\n"
"    return floor(64.0 + 876.0 * luma(sig10(p)) + 0.5 + dith(p)) * 64.0 / 65535.0;\n"
"}\n"
"float2 ps_uv10(float4 pos : SV_Position) : SV_Target {\n"      /* at the left pixel of the pair, between both rows */
"    int2   q = int2(pos.xy), p = q * 2;\n"
"    float3 c = 0.0;\n"
"    for (int j = 0; j < 2; j++) c += 0.125 * sig10(p + int2(-1, j)) + 0.25 * sig10(p + int2(0, j)) + 0.125 * sig10(p + int2(1, j));\n"
"    float2 k = kykb(), s = float2(c.b, c.r) - luma(c);\n"
"    s /= 2.0 * (1.0 - k.yx);\n"
"    return floor(clamp(512.0 + 896.0 * s + 0.5 + float2(dith(q), dith(q + 71)), 0.0, 1023.0)) * 64.0 / 65535.0;\n"
"}\n"
/* A picture that is not BGRA, into the signal the rest works with: normal sRGB, or PQ when the frame is HDR.
   k0: kind (RataGpuSrc), curve (1 PQ, 2 HLG), 1 = HDR frame, 1 = BT.2020 colours
   k1: black, scale of Y, V to R, U to B   k2: U to G, V to G, scale of U and V, nits of 1 (scRGB)   k3: 1 / size of the second plane */
"float4 ps_in(float4 pos : SV_Position) : SV_Target {\n"
"    int2   p = int2(pos.xy) - int2(f_off.xy);\n"
"    float4 t = g_tex.Load(int3(p, 0));\n"
"    float3 c = t.rgb, n;\n"
"    float  a = 1.0;\n"
"    [branch] if (f_k[0].x < 1.5) {\n"
"        float  y = (t.r - f_k[1].x) * f_k[1].y;\n"
"        float2 uv = (t_aux.SampleLevel(g_smp, float2((float)p.x * 0.5 + 0.5, ((float)p.y + 0.5) * 0.5) * f_k[3].xy, 0).rg - 32768.0 / 65535.0) * f_k[2].z;\n"
"        c = saturate(float3(y + f_k[1].z * uv.y, y - f_k[2].x * uv.x - f_k[2].y * uv.y, y + f_k[1].w * uv.x));\n"
"        [branch] if (f_k[0].y < 0.5) {\n"
"            [branch] if (f_k[0].w > 0.5) c = ls(saturate(to709(sl(c))));\n"
"            return float4(c, 1.0);\n"
"        }\n"
"        [branch] if (f_k[0].y > 1.5) {\n"
"            float3 s = c <= 0.5 ? c * c / 3.0 : (exp((c - HC) / HA) + HB) / 12.0;\n"
"            n = s * f_hdr.y * pow(max(dot(s, float3(0.2627, 0.6780, 0.0593)), 1e-9), f_hdr.z);\n"
"            c = pqe(n);\n"
"        } else n = pqd(c);\n"
"    } else if (f_k[0].x < 2.5) {\n"
"        a = t.a;\n"
"        n = pqd(c);\n"
"    } else {\n"
"        n = max(to2020(c), 0.0) * f_k[2].w;\n"
"        c = pqe(min(n, 10000.0));\n"
"    }\n"
"    return float4(f_k[0].z > 0.5 ? c : tone(n / f_hdr.x), a);\n"
"}\n";

typedef HRESULT (WINAPI *PFN_RataD3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*,
                                             ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
                                             ID3DBlob**, ID3DBlob**);

/* Compiled once per process, on first use; the bytecode is shared by every device */
#define FX_OPS 23
enum { SH_FX = 0, SH_SCALE = FX_OPS, SH_SCALE2, SH_COPY, SH_OUT, SH_Y, SH_UV, SH_Y10, SH_UV10, SH_IN, SH_COUNT };
/* SH_FX + op: operation `op` of ps_fx */
static const char* const kShName[SH_COUNT - FX_OPS] = { "ps_scale", "ps_scale2", "ps_copy", "ps_out", "ps_y", "ps_uv", "ps_y10", "ps_uv10", "ps_in" };
static INIT_ONCE g_sh_once = INIT_ONCE_STATIC_INIT;
static ID3DBlob* g_bc_vs;
static ID3DBlob* g_bc_ps[SH_COUNT];
static volatile LONG g_err_set;
static char      g_err_once[512];   /* compiler failure, kept for every later create */
static __thread char g_err[512];   /* per thread: each encoder creates its own device */

static ID3DBlob* compile_entry(PFN_RataD3DCompile fn, const char* src, const char* entry, const char* target, int op) {
    char num[12];
    snprintf(num, sizeof(num), "%d", op);
    const D3D_SHADER_MACRO def[2] = { { "FXOP", num }, { NULL, NULL } };
    ID3DBlob* code = NULL;
    ID3DBlob* err  = NULL;
    HRESULT hr = fn(src, strlen(src), "rata_gpu", def, NULL, entry, target, GPU_OPT3, 0, &code, &err);
    if (FAILED(hr) && InterlockedExchange(&g_err_set, 1) == 0) {
        snprintf(g_err_once, sizeof(g_err_once), "%s: %.480s", entry,
                 err ? (const char*)ID3D10Blob_GetBufferPointer(err) : "compile failed");
    }
    if (err) ID3D10Blob_Release(err);
    if (FAILED(hr)) {
        if (code) ID3D10Blob_Release(code);
        return NULL;
    }
    return code;
}

typedef struct ShaderJob { PFN_RataD3DCompile fn; const char* src; volatile LONG next; } ShaderJob;

static DWORD WINAPI compile_worker(LPVOID p) {
    ShaderJob* j = (ShaderJob*)p;
    for (LONG i; (i = InterlockedIncrement(&j->next) - 1) < SH_COUNT;) {
        g_bc_ps[i] = compile_entry(j->fn, j->src, i < FX_OPS ? "ps_fx" : kShName[i - FX_OPS], "ps_4_0", i < FX_OPS ? (int)i : 0);
    }
    return 0;
}

static BOOL CALLBACK compile_shaders_once(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    (void)once; (void)param; (void)ctx;
    /* System32 only: never pick up a planted copy from the working directory */
    HMODULE m = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    PFN_RataD3DCompile fn = m ? (PFN_RataD3DCompile)(void*)GetProcAddress(m, "D3DCompile") : NULL;
    size_t cap = sizeof(kHlslA) + sizeof(kHlslB) + sizeof(kHlslC);
    char*  src = fn ? (char*)malloc(cap) : NULL;
    if (!src) {
        snprintf(g_err_once, sizeof(g_err_once), "d3dcompiler_47.dll not available");
        return TRUE;
    }
    snprintf(src, cap, "%s%s%s", kHlslA, kHlslB, kHlslC);
    g_bc_vs = compile_entry(fn, src, "vs_main", "vs_4_0", 0);
    ShaderJob job = { fn, src, 0 };
    HANDLE    th[7];
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    DWORD n_th = 0;
    while (n_th < 7u && n_th + 1u < si.dwNumberOfProcessors && (th[n_th] = CreateThread(NULL, 0, compile_worker, &job, 0, NULL)) != NULL) n_th++;
    compile_worker(&job);
    if (n_th) WaitForMultipleObjects(n_th, th, TRUE, INFINITE);
    for (DWORD i = 0; i < n_th; i++) CloseHandle(th[i]);
    free(src);
    /* The module stays loaded: the bytecode no longer needs it, but other devices may */
    return TRUE;
}

/* ---- Device state -------------------------------------------------------------------- */

typedef struct GpuCB {
    float    dst[4];
    float    size[4];
    float    rect[4];
    float    box[4];
    int32_t  op[4];
    float    off[4];
    float    org[4];
    RataVfxK k;
    float    hdr[4];      /* f_hdr: the same in every pass */
} GpuCB;

typedef struct GpuTex {
    ID3D11Texture2D*          tex;
    ID3D11ShaderResourceView* srv;
    ID3D11RenderTargetView*   rtv;    /* render targets only */
    int                       w, h;
    DXGI_FORMAT               fmt;
} GpuTex;

/* Reads and weights of one axis of a view (positions and weights, taps x n_out) */
typedef struct GpuAxis {
    GpuTex t;
    int    filter, n_src, f, o0, n_out, taps;
    bool   pair;
} GpuAxis;

typedef struct GpuUp {                /* pictures on their way, in turn: quicker than UpdateSubresource */
    ID3D11Texture2D* t[2];
    int              w, h, next;
    DXGI_FORMAT      fmt;
} GpuUp;

typedef struct GpuSlot {              /* uploaded view */
    GpuTex   t;
    GpuTex   raw[2];                  /* what t is made from when the picture is not BGRA */
    GpuUp    up[2];
    int      src;                     /* RataGpuSrc */
    float    white;
    uint64_t content;
    int      sx, sy;
    RECT     patch;                   /* texels that differ from the content (image coordinates) */
    GpuAxis  ax[2];
} GpuSlot;

typedef struct GpuTabs { GpuTex t; uint32_t id, stamp; } GpuTabs;

struct RataGpu {
    int                      w, h;
    bool                     ok;
    RataGpuDepth             depth;
    bool                     hlg;
    int                      conv;           /* HDR: how what is being drawn gets into the frame (cconv) */
    ID3D11Device*            dev;
    ID3D11DeviceContext*     ctx;
    ID3D11VertexShader*      vs;
    ID3D11PixelShader*       ps[SH_COUNT];   /* created on first use */
    ID3D11Buffer*            cb;
    ID3D11SamplerState*      smp;
    ID3D11RasterizerState*   rs;
    ID3D11BlendState*        bs_premul;      /* premultiplied alpha over the frame */
    const GpuTex*            fb;             /* frame being built: out, or rt while processors follow */
    GpuTex                   rt;             /* RGBA 16-bit float, created on first use */
    GpuTex                   wk[4];          /* frame-sized float work textures, created on first use */
    GpuTex                   mt[4];          /* the same for mattes, one channel */
    GpuTex                   under;          /* blend modes: the frame underneath */
    GpuTex                   pass0;          /* scaling: the picture resampled across; grows as needed */
    GpuTex                   pre;            /* picture a leading Transform reads */
    GpuTex                   snap;           /* outgoing picture of a transition */
    GpuTex                   out;            /* the frame in 8 bits */
    bool                     out_done;       /* ...holds the current frame */
    GpuTabs                  tabs[GPU_TABS];
    uint32_t                 tab_clock;
    uint32_t                 lut_id;         /* 3D LUT on the GPU */
    ID3D11Texture3D*         lut_tex;
    ID3D11ShaderResourceView* lut_srv;
    GpuSlot                  slots[GPU_SLOTS];
    /* NV12 planes */
    GpuTex                   y, uv;
    /* Two readback slots: a frame is copied into one while the CPU reads the previous one from
       the other, so the CPU never waits for the GPU (submit / fetch) */
    ID3D11Texture2D*         y_stage[2];
    ID3D11Texture2D*         uv_stage[2];
    GpuTex                   y10, uv10;
    ID3D11Texture2D*         y10_stage[2];
    ID3D11Texture2D*         uv10_stage[2];
    ID3D11Texture2D*         f16_stage[2];
    ID3D11Texture2D*         bgra_stage[3];  /* [2]: rata_gpu_read_bgra */
    int                      stage_next;     /* slot the next submit uses */
    unsigned                 stage_has[2];   /* formats queued in each slot, 0 = free */
};

const char* rata_gpu_last_error(void) { return g_err; }

static void tex_free(GpuTex* t) {
    if (t->rtv) ID3D11RenderTargetView_Release(t->rtv);
    if (t->srv) ID3D11ShaderResourceView_Release(t->srv);
    if (t->tex) ID3D11Texture2D_Release(t->tex);
    memset(t, 0, sizeof(*t));
}

/* Texture of exactly w x h (recreated when the size changes) */
static bool tex_ensure(RataGpu* g, GpuTex* t, int w, int h, DXGI_FORMAT fmt, bool target) {
    if (t->tex && t->w == w && t->h == h && t->fmt == fmt) return true;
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
    d.BindFlags        = D3D11_BIND_SHADER_RESOURCE | (target ? D3D11_BIND_RENDER_TARGET : 0);
    if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, &t->tex)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)t->tex, NULL, &t->srv)) ||
        (target && FAILED(ID3D11Device_CreateRenderTargetView(g->dev, (ID3D11Resource*)t->tex, NULL, &t->rtv)))) {
        tex_free(t);
        g->ok = false;
        return false;
    }
    t->w   = w;
    t->h   = h;
    t->fmt = fmt;
    return true;
}

/* Float target of at least w x h */
static bool tex_grow(RataGpu* g, GpuTex* t, int w, int h) {
    if (t->tex && t->w >= w && t->h >= h) return true;
    if (t->w > w) w = t->w;
    if (t->h > h) h = t->h;
    return tex_ensure(g, t, w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
}

static bool make_stage(RataGpu* g, int w, int h, DXGI_FORMAT fmt, ID3D11Texture2D** out) {
    if (*out) return true;
    D3D11_TEXTURE2D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width            = (UINT)w;
    d.Height           = (UINT)h;
    d.MipLevels        = 1;
    d.ArraySize        = 1;
    d.Format           = fmt;
    d.SampleDesc.Count = 1;
    d.Usage            = D3D11_USAGE_STAGING;
    d.CPUAccessFlags   = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, out))) return true;
    g->ok = false;
    return false;
}

static bool format_ok(ID3D11Device* dev, DXGI_FORMAT fmt, UINT need) {
    UINT sup = 0;
    return SUCCEEDED(ID3D11Device_CheckFormatSupport(dev, fmt, &sup)) && (sup & need) == need;
}

static bool create_pipeline(RataGpu* g) {
    if (FAILED(ID3D11Device_CreateVertexShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_vs),
                                               ID3D10Blob_GetBufferSize(g_bc_vs), NULL, &g->vs))) return false;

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
    return SUCCEEDED(ID3D11Device_CreateBlendState(g->dev, &bl, &g->bs_premul));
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
    bool have = g_bc_vs != NULL;
    for (int i = 0; i < SH_COUNT; i++) have = have && g_bc_ps[i];
    if (!have) {
        snprintf(g_err, sizeof(g_err), "%s", g_err_once[0] ? g_err_once : "shaders unavailable");
        return NULL;
    }

    RataGpu* g = (RataGpu*)calloc(1, sizeof(RataGpu));
    if (!g) return NULL;
    g->w  = w;
    g->h  = h;
    g->ok = true;

    /* Hardware only: integrated GPUs qualify; with no D3D11 hardware at all the CPU path is
       faster than the WARP software rasterizer would be. */
    static const D3D_FEATURE_LEVEL kLevels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   kLevels, 3, D3D11_SDK_VERSION, &g->dev, NULL, &g->ctx);
    if (FAILED(hr) || !g->dev || !g->ctx) {
        snprintf(g_err, sizeof(g_err), "no hardware D3D11 device (0x%08lX)", (unsigned long)hr);
        rata_gpu_destroy(g);
        return NULL;
    }
    UINT rt_srv = D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
    if (!format_ok(g->dev, DXGI_FORMAT_B8G8R8A8_UNORM, rt_srv | D3D11_FORMAT_SUPPORT_BLENDABLE) ||
        !format_ok(g->dev, DXGI_FORMAT_R16_FLOAT, rt_srv) ||
        !format_ok(g->dev, DXGI_FORMAT_R16G16B16A16_FLOAT, rt_srv | D3D11_FORMAT_SUPPORT_BLENDABLE) ||
        !format_ok(g->dev, DXGI_FORMAT_R32_FLOAT, D3D11_FORMAT_SUPPORT_SHADER_LOAD) ||
        !format_ok(g->dev, DXGI_FORMAT_R8_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET) ||
        !format_ok(g->dev, DXGI_FORMAT_R8G8_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET)) {
        snprintf(g_err, sizeof(g_err), "required texture formats not supported");
        rata_gpu_destroy(g);
        return NULL;
    }
    if (!create_pipeline(g) ||
        !tex_ensure(g, &g->out, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, true)) {
        snprintf(g_err, sizeof(g_err), "D3D11 resource creation failed");
        rata_gpu_destroy(g);
        return NULL;
    }
    g->fb = &g->out;
    return g;
}

void rata_gpu_destroy(RataGpu* g) {
    if (!g) return;
    if (g->ctx) ID3D11DeviceContext_ClearState(g->ctx);
    for (int i = 0; i < GPU_SLOTS; i++) {
        tex_free(&g->slots[i].t);
        for (int k = 0; k < 2; k++) {
            GpuUp* u = &g->slots[i].up[k];
            for (int j = 0; j < 2; j++) if (u->t[j]) ID3D11Texture2D_Release(u->t[j]);
            tex_free(&g->slots[i].raw[k]);
        }
        tex_free(&g->slots[i].ax[0].t);
        tex_free(&g->slots[i].ax[1].t);
    }
    for (int i = 0; i < GPU_TABS; i++) tex_free(&g->tabs[i].t);
    for (int i = 0; i < 4; i++) { tex_free(&g->wk[i]); tex_free(&g->mt[i]); }
    tex_free(&g->under);
    tex_free(&g->rt);
    tex_free(&g->pass0);
    tex_free(&g->pre);
    tex_free(&g->snap);
    tex_free(&g->out);
    tex_free(&g->y);
    tex_free(&g->uv);
    tex_free(&g->y10);
    tex_free(&g->uv10);
#define REL(T, p) do { if (p) { T##_Release(p); (p) = NULL; } } while (0)
    REL(ID3D11ShaderResourceView, g->lut_srv);
    REL(ID3D11Texture3D, g->lut_tex);
    for (int k = 0; k < 2; k++) {
        REL(ID3D11Texture2D, g->uv_stage[k]);
        REL(ID3D11Texture2D, g->y_stage[k]);
        REL(ID3D11Texture2D, g->uv10_stage[k]);
        REL(ID3D11Texture2D, g->y10_stage[k]);
        REL(ID3D11Texture2D, g->f16_stage[k]);
    }
    for (int k = 0; k < 3; k++) REL(ID3D11Texture2D, g->bgra_stage[k]);
    REL(ID3D11BlendState, g->bs_premul);
    REL(ID3D11RasterizerState, g->rs);
    REL(ID3D11SamplerState, g->smp);
    REL(ID3D11Buffer, g->cb);
    for (int i = 0; i < SH_COUNT; i++) REL(ID3D11PixelShader, g->ps[i]);
    REL(ID3D11VertexShader, g->vs);
    REL(ID3D11DeviceContext, g->ctx);
    REL(ID3D11Device, g->dev);
#undef REL
    free(g);
}

bool rata_gpu_ok(const RataGpu* g) { return g && g->ok; }

bool rata_gpu_set_depth(RataGpu* g, RataGpuDepth depth, bool hlg) {
    if (!g || !g->ok) return false;
    if (depth != RATA_GPU_8 &&
        (!format_ok(g->dev, DXGI_FORMAT_R16_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_LOAD) ||
         !format_ok(g->dev, DXGI_FORMAT_R16G16_UNORM, D3D11_FORMAT_SUPPORT_RENDER_TARGET | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE))) return false;
    g->depth = depth;
    g->hlg   = hlg;
    return true;
}

void* rata_gpu_device(RataGpu* g) { return g ? g->dev : NULL; }

/* ---- Passes --------------------------------------------------------------------------- */

typedef struct Pass {
    int                       shader;
    const GpuTex*             dst;
    const GpuTex*             src;          /* t0 */
    ID3D11ShaderResourceView* tab;          /* t1 */
    const GpuTex*             aux;          /* t2 */
    const GpuTex*             org;          /* t3 */
    ID3D11ShaderResourceView* lut;          /* t4 */
    ID3D11BlendState*         blend;
    int                       x0, y0, x1, y1;   /* target pixels drawn */
    GpuCB                     cb;
} Pass;

/* Makes p draw into the frame: opaque, or blended with the given opacity */
static void to_frame(RataGpu* g, Pass* p, bool alpha, float opacity) {
    bool deep = g->fb == &g->rt;
    p->dst = g->fb;
    p->cb.org[3] = opacity;
    p->cb.off[2] = (float)g->conv;
    if (alpha || opacity < 0.9999f) {
        p->blend    = g->bs_premul;
        p->cb.op[3] = deep ? 4 : 2;
    } else {
        p->cb.op[3] = deep ? 0 : 1;
    }
    g->out_done = false;
}

/* Draws one quad. Reads of the source are clamped to the drawn area unless cb.rect is set */
static void run_pass(RataGpu* g, Pass* p) {
    ID3D11DeviceContext* c = g->ctx;
    int sh = p->shader == SH_FX ? SH_FX + p->cb.op[0] : p->shader;
    if (!g->ps[sh] && FAILED(ID3D11Device_CreatePixelShader(g->dev, ID3D10Blob_GetBufferPointer(g_bc_ps[sh]),
                                                            ID3D10Blob_GetBufferSize(g_bc_ps[sh]), NULL, &g->ps[sh]))) {
        g->ps[sh] = NULL;
        g->ok = false;
        return;
    }
    float tw = (float)p->dst->w, th = (float)p->dst->h;
    p->cb.dst[0] = (float)p->x0 / tw * 2.0f - 1.0f;
    p->cb.dst[1] = 1.0f - (float)p->y0 / th * 2.0f;
    p->cb.dst[2] = (float)p->x1 / tw * 2.0f - 1.0f;
    p->cb.dst[3] = 1.0f - (float)p->y1 / th * 2.0f;
    if (p->src) {
        p->cb.size[0] = (float)p->src->w;
        p->cb.size[1] = (float)p->src->h;
        p->cb.size[2] = 1.0f / (float)p->src->w;
        p->cb.size[3] = 1.0f / (float)p->src->h;
    }
    if (p->cb.rect[2] <= p->cb.rect[0]) {
        p->cb.rect[0] = (float)p->x0; p->cb.rect[1] = (float)p->y0;
        p->cb.rect[2] = (float)p->x1; p->cb.rect[3] = (float)p->y1;
    }
    ID3D11ShaderResourceView* none[5] = { NULL, NULL, NULL, NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 5, none);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &p->dst->rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(c, p->blend, NULL, 0xFFFFFFFFu);
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, tw, th, 0.0f, 1.0f };
    ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
    const float gm = rata_hdr_hlg_gamma();
    p->cb.hdr[0] = rata_hdr_white();
    p->cb.hdr[1] = rata_hdr_peak();
    p->cb.hdr[2] = gm - 1.0f;
    p->cb.hdr[3] = (1.0f - gm) / gm;
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g->cb, 0, NULL, &p->cb, 0, 0);
    ID3D11ShaderResourceView* srvs[5] = { p->src ? p->src->srv : NULL, p->tab, p->aux ? p->aux->srv : NULL,
                                          p->org ? p->org->srv : NULL, p->lut };
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 5, srvs);
    ID3D11DeviceContext_PSSetShader(c, g->ps[sh], NULL, 0);
    ID3D11DeviceContext_Draw(c, 4, 0);
}

static void unbind(RataGpu* g) {
    ID3D11ShaderResourceView* none[5] = { NULL, NULL, NULL, NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(g->ctx, 0, 5, none);
    ID3D11DeviceContext_OMSetRenderTargets(g->ctx, 0, NULL, NULL);
}

void rata_gpu_clear(RataGpu* g, bool deep) {
    if (!g || !g->ok) return;
    deep = deep || g->depth != RATA_GPU_8;
    g->conv = 0;
    if (deep && !tex_ensure(g, &g->rt, g->w, g->h, DXGI_FORMAT_R16G16B16A16_FLOAT, true)) return;
    g->fb = deep ? &g->rt : &g->out;
    ID3D11DeviceContext* c = g->ctx;
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_VSSetShader(c, g->vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 1, &g->cb);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &g->cb);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &g->smp);
    ID3D11DeviceContext_RSSetState(c, g->rs);
    static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    ID3D11DeviceContext_ClearRenderTargetView(c, g->fb->rtv, black);
    g->out_done = false;
}

void rata_gpu_fill_black(RataGpu* g, int x0, int y0, int x1, int y1) {
    if (!g || !g->ok) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g->w) x1 = g->w;
    if (y1 > g->h) y1 = g->h;
    if (x1 <= x0 || y1 <= y0) return;
    Pass p;
    memset(&p, 0, sizeof(p));
    p.shader = SH_FX;
    p.dst    = g->fb;
    p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
    p.cb.op[0]      = 20;
    p.cb.k.k[0][3]  = 1.0f;
    run_pass(g, &p);
    g->out_done = false;
}

bool rata_gpu_snapshot(RataGpu* g) {
    if (!g || !g->ok) return false;
    if (!tex_ensure(g, &g->snap, g->w, g->h, g->fb->fmt, false)) return false;
    ID3D11DeviceContext_CopyResource(g->ctx, (ID3D11Resource*)g->snap.tex, (ID3D11Resource*)g->fb->tex);
    return true;
}

void rata_gpu_blend_snapshot(RataGpu* g, int type, float t) {
    if (!g || !g->ok || !g->snap.srv || t >= 1.0f) return;
    Pass p;
    memset(&p, 0, sizeof(p));
    p.shader = SH_FX;
    p.dst    = g->fb;
    p.src    = &g->snap;
    p.blend  = g->bs_premul;
    p.x1 = g->w; p.y1 = g->h;
    p.cb.op[0]     = 21;
    p.cb.op[3]     = g->fb == &g->rt ? 0 : 3;
    p.cb.k.k[0][0] = (float)type;
    p.cb.k.k[0][1] = t < 0.0f ? 0.0f : t;
    p.cb.k.k[0][2] = RATA_WIPE_SOFT;
    run_pass(g, &p);
    g->out_done = false;
}

/* ---- Video Processor chains ------------------------------------------------------------- */

typedef struct FxRun {
    RataGpu* g;
    int      x0, y0, x1, y1;   /* work area in frame pixels */
    float    bx, by, bw, bh;   /* the view's whole box, also outside the frame */
    float    sc;               /* pixel sizes are given for 1080 lines */
    uint32_t frame;
    bool     alpha;            /* the picture has transparent parts */
    GpuTex*  tex;              /* work textures: g->wk, for mattes g->mt */
    bool     direct;           /* the running processor is the last: its final pass may draw into the frame */
    float    opacity;          /* ...with this opacity */
    const GpuTex* first;       /* picture the first processor reads instead of work texture 0: the */
    bool     first_opaque;     /* uploaded view itself; its alpha does not count */
} FxRun;

#define FX_DRAWN (-1)          /* fx_one: the result already is in the frame */

static bool fx_targets(RataGpu* g) {
    for (int k = 0; k < 4; k++) {
        if (!tex_ensure(g, &g->wk[k], g->w, g->h, DXGI_FORMAT_R16G16B16A16_FLOAT, true)) return false;
    }
    return true;
}

static void fx_init(FxRun* r, Pass* p, int op) {
    memset(p, 0, sizeof(*p));
    p->shader = SH_FX;
    p->x0 = r->x0; p->y0 = r->y0; p->x1 = r->x1; p->y1 = r->y1;
    p->cb.box[0] = r->bx; p->cb.box[1] = r->by; p->cb.box[2] = r->bw; p->cb.box[3] = r->bh;
    p->cb.op[0]  = op;
    p->cb.op[2]  = (int32_t)r->frame;
}

/* First work texture not in `used` (bit k = texture k) */
static int pick(unsigned used) {
    for (int k = 0; k < 4; k++) if (!(used & (1u << k))) return k;
    return 0;
}

static int fx_go(FxRun* r, Pass* p, int src, unsigned keep) {
    int t = pick(keep | (1u << src));
    if (!p->src) p->src = &r->tex[src];
    p->dst = &r->tex[t];
    run_pass(r->g, p);
    return t;
}

/* Final pass of a processor */
static int fx_end(FxRun* r, const RataVideoFx* fx, Pass* p, int src, unsigned keep) {
    if (!r->direct) return fx_go(r, p, src, keep);
    if (!p->src) p->src = &r->tex[src];
    to_frame(r->g, p, r->alpha || rata_vfx_writes_alpha(fx), r->opacity);
    run_pass(r->g, p);
    return FX_DRAWN;
}

static int fx_simple(FxRun* r, int op, int src, unsigned keep) {
    Pass p;
    fx_init(r, &p, op);
    return fx_go(r, &p, src, keep);
}

/* Gaussian of sigma sx / sy (frame pixels) on texture s; never writes the textures in keep.
   Large ones run on a reduced picture (halved until sigma is at most 8 texels), with what the
   averaging and the enlarging blur by themselves taken off */
static int fx_gauss(FxRun* r, int s, float sx, float sy, unsigned keep) {
    int      f[2] = { 1, 1 };
    float    sg[2] = { sx, sy };
    FxRun    q = *r;
    Pass     p;
    for (int a = 0; a < 2; a++) while (sg[a] / (float)f[a] > 8.0f && f[a] < 256) f[a] *= 2;
    for (int hx = 1, hy = 1; hx < f[0] || hy < f[1];) {
        int dx = hx < f[0] ? 2 : 1, dy = hy < f[1] ? 2 : 1;
        FxRun b = q;
        q.x1 = q.x0 + (q.x1 - q.x0 + dx - 1) / dx;
        q.y1 = q.y0 + (q.y1 - q.y0 + dy - 1) / dy;
        fx_init(&q, &p, 14);
        p.cb.box[0] = (float)q.x0; p.cb.box[1] = (float)q.y0;
        p.cb.rect[0] = (float)b.x0; p.cb.rect[1] = (float)b.y0; p.cb.rect[2] = (float)b.x1; p.cb.rect[3] = (float)b.y1;
        p.cb.k.k[0][0] = (float)dx; p.cb.k.k[0][1] = (float)dy;
        s = fx_go(&q, &p, s, keep);
        hx *= dx;
        hy *= dy;
    }
    for (int dir = 0; dir < 2; dir++) {
        float v = sg[dir];
        if (v < 0.3f) continue;
        if (f[dir] > 1) {
            float F = (float)f[dir], var = v * v / (F * F) - (1.0f - 1.0f / (F * F)) / 12.0f - 1.0f / 6.0f;
            v = sqrtf(var);
        }
        fx_init(&q, &p, 3);
        p.cb.k.k[0][0] = dir ? 0.0f : 1.0f;
        p.cb.k.k[0][1] = dir ? 1.0f : 0.0f;
        p.cb.k.k[0][2] = 1.0f / (2.0f * v * v);
        p.cb.k.k[0][3] = ceilf(3.0f * v);
        s = fx_go(&q, &p, s, keep);
    }
    if (f[0] > 1 || f[1] > 1) {
        fx_init(r, &p, 15);
        p.cb.box[0] = (float)r->x0; p.cb.box[1] = (float)r->y0;
        p.cb.rect[0] = (float)q.x0; p.cb.rect[1] = (float)q.y0; p.cb.rect[2] = (float)q.x1; p.cb.rect[3] = (float)q.y1;
        p.cb.k.k[0][0] = 1.0f / (float)f[0]; p.cb.k.k[0][1] = 1.0f / (float)f[1];
        s = fx_go(r, &p, s, keep);
    }
    return s;
}

/* The same with transparent pixels left out of the colours */
static int fx_gauss_alpha(FxRun* r, int s, float sx, float sy, unsigned keep) {
    if (!r->alpha) return fx_gauss(r, s, sx, sy, keep);
    s = fx_simple(r, 16, s, keep);
    s = fx_gauss(r, s, sx, sy, keep);
    return fx_simple(r, 17, s, keep);
}

static int fx_mix(FxRun* r, int x, int org, float m) {
    if (m >= 0.9999f || x == org) return x;
    Pass p;
    fx_init(r, &p, 6);
    p.cb.k.k[0][0] = m;
    p.org = &r->g->wk[org];
    return fx_go(r, &p, x, 1u << org);
}

static float clamp01f(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

/* Tables of a processor on the GPU; the last few stay there */
static ID3D11ShaderResourceView* gpu_tables(RataGpu* g, const RataVideoFx* fx) {
    const RataVfxTab* t = rata_vfx_tables_pq(fx, g->conv == 2);         /* PQ is what the processors of an HDR frame see */
    if (!t) return NULL;
    int old = 0;
    g->tab_clock++;
    for (int i = 0; i < GPU_TABS; i++) {
        if (g->tabs[i].t.srv && g->tabs[i].id == t->id) { g->tabs[i].stamp = g->tab_clock; return g->tabs[i].t.srv; }
        if (g->tabs[i].stamp < g->tabs[old].stamp) old = i;
    }
    GpuTabs* d = &g->tabs[old];
    if (!tex_ensure(g, &d->t, RATA_VFX_TAB_N, RATA_VFX_TABS, DXGI_FORMAT_R32_FLOAT, false)) return NULL;
    ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)d->t.tex, 0, NULL, t->t, RATA_VFX_TAB_N * 4u, 0);
    d->id    = t->id;
    d->stamp = g->tab_clock;
    return d->t.srv;
}

static ID3D11ShaderResourceView* gpu_lut(RataGpu* g, uint32_t id) {
    const RataLut* l = rata_lut_get(id);
    if (!l || l->is_1d) return NULL;
    if (g->lut_srv && g->lut_id == id) return g->lut_srv;
    if (g->lut_srv) { ID3D11ShaderResourceView_Release(g->lut_srv); g->lut_srv = NULL; }
    if (g->lut_tex) { ID3D11Texture3D_Release(g->lut_tex); g->lut_tex = NULL; }
    size_t n = (size_t)l->n, cnt = n * n * n;
    float* px = (float*)malloc(cnt * 4u * sizeof(float));
    if (!px) return NULL;
    for (size_t i = 0; i < cnt; i++) {
        px[i * 4u] = l->rgb[i * 3u]; px[i * 4u + 1u] = l->rgb[i * 3u + 1u]; px[i * 4u + 2u] = l->rgb[i * 3u + 2u]; px[i * 4u + 3u] = 1.0f;
    }
    D3D11_TEXTURE3D_DESC d;
    memset(&d, 0, sizeof(d));
    d.Width = d.Height = d.Depth = (UINT)n;
    d.MipLevels = 1;
    d.Format    = DXGI_FORMAT_R32G32B32A32_FLOAT;
    d.Usage     = D3D11_USAGE_IMMUTABLE;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = { px, (UINT)(n * 16u), (UINT)(n * n * 16u) };
    if (FAILED(ID3D11Device_CreateTexture3D(g->dev, &d, &sd, &g->lut_tex)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g->dev, (ID3D11Resource*)g->lut_tex, NULL, &g->lut_srv))) g->ok = false;
    free(px);
    g->lut_id = id;
    return g->lut_srv;
}

/* Transform of `src` (rect: the texels that count; they cover box pixels from (ox, oy) on at
   kx, ky texels per box pixel) into work texture dst, or the frame (FX_DRAWN) */
static void fx_transform(FxRun* r, const RataVideoFx* fx, const GpuTex* src, const float rect[4],
                         float kx, float ky, float ox, float oy, bool alpha, int dst) {
    Pass p;
    fx_init(r, &p, 13);
    rata_vfx_consts(fx, r->bw, r->bh, &p.cb.k);
    memcpy(p.cb.rect, rect, sizeof(p.cb.rect));
    p.cb.k.k[1][3] = alpha ? 1.0f : 0.0f;
    p.cb.k.k[2][0] = kx;
    p.cb.k.k[2][1] = ky;
    p.cb.k.k[2][2] = rect[0] - ox * kx;
    p.cb.k.k[2][3] = rect[1] - oy * ky;
    p.src = src;
    p.dst = &r->g->wk[dst < 0 ? 0 : dst];
    if (dst < 0) to_frame(r->g, &p, alpha || rata_vfx_writes_alpha(fx), r->opacity);
    run_pass(r->g, &p);
}

/* A pass that works pixel by pixel can read the uploaded view itself */
static void fx_first(FxRun* r, Pass* p) {
    if (!r->first) return;
    p->src = r->first;
    p->cb.op[1]   = r->first_opaque ? 1 : 0;
    p->cb.off[0]  = r->bx;
    p->cb.off[1]  = r->by;
    p->cb.rect[2] = (float)r->first->w;
    p->cb.rect[3] = (float)r->first->h;
}

/* Runs one processor on texture `in`; returns the texture holding the result, or FX_DRAWN */
static int fx_one(FxRun* r, const RataVideoFx* fx, int in) {
    RataGpu* g = r->g;
    const float* v = fx->v;
    float sc = r->sc;
    Pass p;
    switch ((int)fx->type) {
    case RATA_VPROC_HSL:
        fx_init(r, &p, 18);
        fx_first(r, &p);
        rata_vfx_consts(fx, r->bw, r->bh, &p.cb.k);
        return fx_end(r, fx, &p, in, 0u);
    case RATA_VPROC_CURVE:
        fx_init(r, &p, 19);
        fx_first(r, &p);
        p.tab = gpu_tables(g, fx);
        if (!p.tab) { g->ok = false; return in; }
        return fx_end(r, fx, &p, in, 0u);
    case RATA_VPROC_COLOR:
        fx_init(r, &p, 1);
        fx_first(r, &p);
        rata_vfx_consts(fx, r->bw, r->bh, &p.cb.k);
        if (g->conv == 2) rata_vfx_cam_consts(fx, true, &p.cb.k);   /* an HDR frame has BT.2020 colours */
        p.tab = gpu_tables(g, fx);
        p.lut = p.cb.k.k[2][3] > 1.5f ? gpu_lut(g, fx->lut) : NULL;
        if (p.cb.k.k[2][3] > 1.5f && !p.lut) p.cb.k.k[2][3] = 0.0f;
        if (!p.tab) { g->ok = false; return in; }
        return fx_end(r, fx, &p, in, 0u);
    case RATA_VPROC_DETAIL: {
        int org = in, x = in;
        unsigned ko = 1u << org;
        if (v[RATA_VDT_DENOISE] > 0.01f) {
            int rad = (int)roundf(v[RATA_VDT_DN_RADIUS] * sc);
            rad = rad < 1 ? 1 : (rad > 16 ? 16 : rad);
            float ss = 0.5f * (float)rad + 0.5f, sr = fmaxf(1.0f / 255.0f, v[RATA_VDT_DN_THRESH] * 0.01f);
            for (int dir = 0; dir < 2; dir++) {
                fx_init(r, &p, 2);
                p.cb.k.k[0][0] = dir ? 0.0f : 1.0f;
                p.cb.k.k[0][1] = dir ? 1.0f : 0.0f;
                p.cb.k.k[0][2] = (float)rad;
                p.cb.k.k[0][3] = clamp01f(v[RATA_VDT_DENOISE] * 0.01f);
                p.cb.k.k[1][0] = 1.0f / (2.0f * ss * ss);
                p.cb.k.k[1][1] = 1.0f / (2.0f * sr * sr);
                x = fx_go(r, &p, x, ko);
            }
        }
        if (v[RATA_VDT_BLUR] > 0.01f) {
            float s = 0.5f * v[RATA_VDT_BLUR] * sc, a = v[RATA_VDT_BLUR_ASPECT] * 0.01f;
            a = a < -1.0f ? -1.0f : (a > 1.0f ? 1.0f : a);
            x = fx_gauss_alpha(r, x, s * (1.0f + a), s * (1.0f - a), ko);
        }
        for (int st = 0; st < 2; st++) {   /* clarity, sharpen: both against a blurred copy */
            float amt = v[st ? RATA_VDT_SHARPEN : RATA_VDT_CLARITY] * 0.01f;
            if (fabsf(amt) <= 0.0001f) continue;
            float s = st ? v[RATA_VDT_SH_RADIUS] * sc : 0.5f * v[RATA_VDT_CL_RADIUS] * sc;
            int b = fx_gauss_alpha(r, x, s, s, ko | (1u << x));
            if (b == x) continue;
            fx_init(r, &p, st ? 5 : 4);
            p.cb.k.k[0][0] = amt;
            p.cb.k.k[0][1] = v[RATA_VDT_SH_THRESH] / 255.0f;
            p.aux = &g->wk[b];
            bool end = (st || v[RATA_VDT_SHARPEN] * 0.01f <= 0.0001f) && v[RATA_VDT_MIX] >= 99.99f;
            x = end ? fx_end(r, fx, &p, x, ko | (1u << b)) : fx_go(r, &p, x, ko | (1u << b));
            if (x == FX_DRAWN) return x;
        }
        return fx_mix(r, x, org, clamp01f(v[RATA_VDT_MIX] * 0.01f));
    }
    case RATA_VPROC_KEYER: {
        RataVfxK k;
        rata_vfx_consts(fx, r->bw, r->bh, &k);
        bool     keyed = k.k[0][0] < 1.5f;
        for (int i = 0; i < 4; i++) if (!tex_ensure(g, &g->mt[i], g->w, g->h, DXGI_FORMAT_R16_FLOAT, true)) return in;
        FxRun m = *r;
        m.tex = g->mt;
        fx_init(r, &p, 7);
        p.src = &g->wk[in];
        fx_first(r, &p);
        p.cb.k = k;
        int x = fx_go(&m, &p, 0, 0u);
        int ch = (int)roundf(fabsf(v[RATA_VKY_CHOKE]) * sc);
        for (int dir = 0; keyed && ch > 0 && dir < 2; dir++) {
            fx_init(r, &p, 8);
            p.cb.k.k[0][0] = dir ? 0.0f : 1.0f;
            p.cb.k.k[0][1] = dir ? 1.0f : 0.0f;
            p.cb.k.k[0][2] = (float)ch;
            p.cb.k.k[0][3] = v[RATA_VKY_CHOKE] < 0.0f ? 1.0f : 0.0f;
            x = fx_go(&m, &p, x, 0u);
        }
        float fe = 0.5f * v[RATA_VKY_FEATHER] * sc;
        if (keyed && fe > 0.3f) x = fx_gauss(&m, x, fe, fe, 0u);
        fx_init(r, &p, 9);
        p.cb.k = k;
        p.src  = &g->mt[x];
        p.org  = r->first ? r->first : &g->wk[in];
        if (r->first) { p.cb.org[0] = r->bx; p.cb.org[1] = r->by; p.cb.org[2] = r->first_opaque ? 1.0f : 0.0f; }
        return fx_end(r, fx, &p, in, 0u);
    }
    case RATA_VPROC_STYLIZE: {
        RataVfxK k;
        rata_vfx_consts(fx, r->bw, r->bh, &k);
        int org = in, x = in, gl = -1;
        unsigned ko = 1u << org;
        if (k.k[2][1] > 0.5f || k.k[3][1] != 0.0f) {
            fx_init(r, &p, 10);
            p.cb.k = k;
            x = fx_go(r, &p, x, ko);
        }
        if (k.k[0][0] > 0.0001f) {
            float th = v[RATA_VST_GLOW_THRESH] * 0.01f, s = 0.5f * v[RATA_VST_GLOW_RADIUS] * sc;
            fx_init(r, &p, 11);
            p.cb.k.k[0][0] = th < 0.0f ? 0.0f : (th > 0.99f ? 0.99f : th);
            p.cb.k.k[0][1] = r->alpha ? 1.0f : 0.0f;
            gl = fx_go(r, &p, x, ko | (1u << x));
            gl = fx_gauss(r, gl, s, s, ko | (1u << x));
        }
        fx_init(r, &p, 12);
        p.cb.k = k;
        if (v[RATA_VST_GRAIN_ANIM] < 0.5f) p.cb.op[2] = 0;
        if (gl >= 0) p.aux = &g->wk[gl];
        unsigned kg = ko | (gl >= 0 ? 1u << gl : 0u);
        if (v[RATA_VST_MIX] >= 99.99f) return fx_end(r, fx, &p, x, kg);
        x = fx_go(r, &p, x, kg);
        return fx_mix(r, x, org, clamp01f(v[RATA_VST_MIX] * 0.01f));
    }
    case RATA_VPROC_TRANSFORM: {
        float rect[4] = { (float)r->x0, (float)r->y0, (float)r->x1, (float)r->y1 };
        int o = r->direct ? FX_DRAWN : pick(1u << in);
        fx_transform(r, fx, &g->wk[in], rect, 1.0f, 1.0f, rect[0] - r->bx, rect[1] - r->by, r->alpha, o);
        return o;
    }
    default:
        return in;
    }
}

/* Runs a chain on work texture 0 and blends the result into the frame; over_black: the area
   counts as black first */
static void fx_chain(FxRun* r, const RataVideoFx* fx, int n_fx, bool over_black, float opacity, int blend) {
    RataGpu* g = r->g;
    int cur = 0;
    r->opacity = opacity;
    for (int k = 0; k < n_fx && k < RATA_MAX_VFX; k++) {
        r->direct = k == n_fx - 1 && blend == RATA_BLEND_NORMAL &&
                    !(over_black && (r->alpha || rata_vfx_writes_alpha(&fx[k])));
        cur = fx_one(r, &fx[k], cur);
        if (cur == FX_DRAWN) return;
        r->alpha = r->alpha || rata_vfx_writes_alpha(&fx[k]);
        r->first = NULL;
    }
    if (over_black && r->alpha) rata_gpu_fill_black(g, r->x0, r->y0, r->x1, r->y1);
    Pass p;
    if (blend > RATA_BLEND_NORMAL && blend < RATA_BLEND_COUNT) {
        if (!tex_ensure(g, &g->under, g->w, g->h, g->fb->fmt, false)) return;
        unbind(g);
        D3D11_BOX b = { (UINT)r->x0, (UINT)r->y0, 0, (UINT)r->x1, (UINT)r->y1, 1 };
        ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)g->under.tex, 0, (UINT)r->x0, (UINT)r->y0, 0,
                                                  (ID3D11Resource*)g->fb->tex, 0, &b);
        fx_init(r, &p, 22);
        p.aux = &g->under;
        p.cb.k.k[0][0] = opacity;
        p.cb.k.k[0][1] = (float)blend;
        to_frame(g, &p, false, 1.0f);
        p.cb.k.k[0][2] = p.cb.off[2];
        p.cb.off[2]    = 0.0f;
    } else {
        fx_init(r, &p, 0);
        to_frame(g, &p, r->alpha, opacity);
    }
    p.src = &g->wk[cur];
    run_pass(g, &p);
}

/* ---- Views ------------------------------------------------------------------------------ */

/* A whole picture into texture t, px bytes each pixel */
static void upload_all(RataGpu* g, GpuUp* u, const GpuTex* t, const uint8_t* p, size_t pitch, size_t px) {
    int w = t->w, h = t->h;
    if (u->w != w || u->h != h || u->fmt != t->fmt) {
        D3D11_TEXTURE2D_DESC d;
        ID3D11Texture2D_GetDesc(t->tex, &d);
        d.Usage          = D3D11_USAGE_STAGING;
        d.BindFlags      = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        for (int k = 0; k < 2; k++) {
            if (u->t[k]) ID3D11Texture2D_Release(u->t[k]);
            u->t[k] = NULL;
            if (FAILED(ID3D11Device_CreateTexture2D(g->dev, &d, NULL, &u->t[k]))) u->t[k] = NULL;
        }
        u->w   = w;
        u->h   = h;
        u->fmt = t->fmt;
    }
    ID3D11Texture2D* up = u->t[u->next];
    u->next ^= 1;
    D3D11_MAPPED_SUBRESOURCE m;
    if (!up || FAILED(ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource*)up, 0, D3D11_MAP_WRITE, 0, &m))) {
        ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)t->tex, 0, NULL, p, (UINT)pitch, 0);
        return;
    }
    size_t rb = (size_t)w * px;
    for (int y = 0; y < h; y++) memcpy((uint8_t*)m.pData + (size_t)y * m.RowPitch, p + (size_t)y * pitch, rb);
    ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource*)up, 0);
    ID3D11DeviceContext_CopyResource(g->ctx, (ID3D11Resource*)t->tex, (ID3D11Resource*)up);
}

/* A picture that is not BGRA: up as it is, then its area turned into what the passes work with */
static GpuSlot* upload_raw(RataGpu* g, GpuSlot* s, const RataGpuDraw* d) {
    if (d->content != 0u && s->t.tex && s->src == d->src && s->content == d->content && s->white == d->white &&
        s->sx == d->sx && s->sy == d->sy && s->t.w == d->sw && s->t.h == d->sh) return s;
    static const DXGI_FORMAT fmt[4] = { DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT };
    const bool tex = d->src == RATA_GPU_SRC_SCRGB, yuv = d->src == RATA_GPU_SRC_P010;
    const int  uw = (d->src_w + 1) / 2, uh = (d->src_h + 1) / 2;
    if (!tex_ensure(g, &s->raw[0], tex ? d->sw : d->src_w, tex ? d->sh : d->src_h, fmt[d->src], false) ||
        (yuv && !tex_ensure(g, &s->raw[1], uw, uh, DXGI_FORMAT_R16G16_UNORM, false)) ||
        !tex_ensure(g, &s->t, d->sw, d->sh, DXGI_FORMAT_R16G16B16A16_FLOAT, true)) return NULL;
    unbind(g);
    if (tex) {
        D3D11_BOX b = { (UINT)d->sx, (UINT)d->sy, 0, (UINT)(d->sx + d->sw), (UINT)(d->sy + d->sh), 1 };
        ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)s->raw[0].tex, 0, 0, 0, 0, (ID3D11Resource*)d->tex, 0, &b);
    } else {
        size_t px = yuv ? 2u : 8u, row = (size_t)d->src_w * px;
        upload_all(g, &s->up[0], &s->raw[0], d->px, row, px);
        if (yuv) upload_all(g, &s->up[1], &s->raw[1], d->px + row * (size_t)d->src_h, (size_t)uw * 4u, 4u);
    }
    Pass p;
    memset(&p, 0, sizeof(p));
    p.shader = SH_IN;
    p.src    = &s->raw[0];
    p.dst    = &s->t;
    p.x1     = d->sw;
    p.y1     = d->sh;
    if (!tex) { p.cb.off[0] = (float)-d->sx; p.cb.off[1] = (float)-d->sy; }
    p.cb.k.k[0][0] = (float)d->src;
    p.cb.k.k[0][2] = g->depth == RATA_GPU_HDR ? 1.0f : 0.0f;
    p.cb.k.k[2][3] = 80.0f * RATA_HDR_WHITE / (d->white > 1.0f ? d->white : 80.0f);
    if (yuv) {
        unsigned mx = d->matrix >= 1u && d->matrix <= 5u ? d->matrix : (d->trans ? 4u : d->src_h >= 720 ? 1u : 2u);
        float kr = mx == 2u ? 0.299f : mx == 3u ? 0.212f : mx >= 4u ? 0.2627f : 0.2126f;
        float kb = mx == 2u ? 0.114f : mx == 3u ? 0.087f : mx >= 4u ? 0.0593f : 0.0722f;
        float kg = 1.0f - kr - kb;
        bool  full = d->range == 1u;
        p.aux = &s->raw[1];
        p.cb.k.k[0][1] = (float)d->trans;
        p.cb.k.k[0][3] = d->prim == 9u ? 1.0f : 0.0f;
        p.cb.k.k[1][0] = full ? 0.0f : 4096.0f / 65535.0f;
        p.cb.k.k[1][1] = 65535.0f / 64.0f / (full ? 1023.0f : 876.0f);
        p.cb.k.k[1][2] = 2.0f * (1.0f - kr);
        p.cb.k.k[1][3] = 2.0f * (1.0f - kb);
        p.cb.k.k[2][0] = 2.0f * (1.0f - kb) * kb / kg;
        p.cb.k.k[2][1] = 2.0f * (1.0f - kr) * kr / kg;
        p.cb.k.k[2][2] = 65535.0f / 64.0f / (full ? 1023.0f : 896.0f);
        p.cb.k.k[3][0] = 1.0f / (float)uw;
        p.cb.k.k[3][1] = 1.0f / (float)uh;
    }
    run_pass(g, &p);
    unbind(g);
    s->src     = d->src;
    s->white   = d->white;
    s->content = d->content;
    s->sx = d->sx;
    s->sy = d->sy;
    SetRectEmpty(&s->patch);
    return s;
}

/* Puts the source area on the GPU, or only what changed since the last time */
static GpuSlot* upload(RataGpu* g, const RataGpuDraw* d) {
    GpuSlot* s = &g->slots[d->slot];
    if (d->src != RATA_GPU_SRC_BGRA) return upload_raw(g, s, d);
    bool same = d->content != 0u && s->t.tex && s->src == RATA_GPU_SRC_BGRA && s->content == d->content && s->sx == d->sx && s->sy == d->sy &&
                s->t.w == d->sw && s->t.h == d->sh;
    if (!tex_ensure(g, &s->t, d->sw, d->sh, DXGI_FORMAT_B8G8R8A8_UNORM, false)) return NULL;
    s->src = RATA_GPU_SRC_BGRA;
    UINT pitch = (UINT)d->src_w * 4u;
    if (d->tex) {
        if (!same) {
            D3D11_BOX b = { (UINT)d->sx, (UINT)d->sy, 0, (UINT)(d->sx + d->sw), (UINT)(d->sy + d->sh), 1 };
            ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)s->t.tex, 0, 0, 0, 0, (ID3D11Resource*)d->tex, 0, &b);
            s->content = d->content;
            s->sx = d->sx;
            s->sy = d->sy;
        }
        SetRectEmpty(&s->patch);
        return s;
    }
    if (!same) {
        const uint8_t* p = d->px + ((size_t)d->sy * (size_t)d->src_w + (size_t)d->sx) * 4u;
        upload_all(g, &s->up[0], &s->t, p, pitch, 4u);
        s->content = d->content;
        s->sx = d->sx;
        s->sy = d->sy;
    } else {
        RECT area = { d->sx, d->sy, d->sx + d->sw, d->sy + d->sh }, rc[2] = { s->patch, d->patch };
        for (int i = 0; i < 2; i++) {
            RECT c;
            if (!IntersectRect(&c, &rc[i], &area)) continue;
            D3D11_BOX b = { (UINT)(c.left - d->sx), (UINT)(c.top - d->sy), 0, (UINT)(c.right - d->sx), (UINT)(c.bottom - d->sy), 1 };
            const uint8_t* p = d->px + ((size_t)c.top * (size_t)d->src_w + (size_t)c.left) * 4u;
            ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)s->t.tex, 0, &b, p, pitch, 0);
        }
    }
    s->patch = d->patch;
    return s;
}

/* Tables of one axis; kept while the view keeps its size and place. pair: neighbours of the same
   sign are read together through the sampler */
static bool axis_table(RataGpu* g, GpuAxis* a, int filter, int n_src, int f, int o0, int n_out, bool pair) {
    if (a->t.tex && a->filter == filter && a->n_src == n_src && a->f == f && a->o0 == o0 && a->n_out == n_out && a->pair == pair) return true;
    int    taps = rata_vfx_axis(filter, n_src, f, o0, 0, NULL, NULL, 0), used = 1;
    size_t n = (size_t)n_out * (size_t)taps;
    int*   first = (int*)malloc((size_t)n_out * sizeof(int));
    float* w = (float*)malloc(n * 3u * sizeof(float));
    bool   ok = false;
    if (first && w && rata_vfx_axis(filter, n_src, f, o0, n_out, first, w, taps) == taps) {
        float* e = w + n;                        /* pairs position, weight; taps per output pixel */
        for (int i = 0; i < n_out; i++) {
            float* d = e + (size_t)i * (size_t)taps * 2u;
            int    c = 0, li = -2;               /* li: last texel of the open entry, -2 = closed */
            bool   single = false;               /* ...which holds one texel so far */
            for (int t = 0; t < taps; t++) {
                int   j = first[i] + t;
                float k = w[(size_t)i * (size_t)taps + (size_t)t];
                j = j < 0 ? 0 : (j >= n_src ? n_src - 1 : j);
                if (k == 0.0f) continue;
                if (c && single && j == li) {    /* the edge texel again */
                    d[c * 2 - 1] += k;
                } else if (c && single && pair && j == li + 1 && k * d[c * 2 - 1] > 0.0f) {
                    float s = d[c * 2 - 1] + k;
                    d[c * 2 - 2] += k / s;
                    d[c * 2 - 1]  = s;
                    single = false;
                } else {
                    d[c * 2]     = (float)j + 0.5f;
                    d[c * 2 + 1] = k;
                    c++;
                    single = true;
                }
                li = j;
            }
            if (c > used) used = c;
            for (; c < taps; c++) { d[c * 2] = 0.5f; d[c * 2 + 1] = 0.0f; }
        }
        ok = tex_ensure(g, &a->t, used, n_out, DXGI_FORMAT_R32G32_FLOAT, false);
        if (ok) ID3D11DeviceContext_UpdateSubresource(g->ctx, (ID3D11Resource*)a->t.tex, 0, NULL, e, (UINT)taps * 8u, 0);
    }
    free(first);
    free(w);
    a->filter = filter; a->n_src = n_src; a->f = f; a->o0 = o0; a->n_out = n_out; a->pair = pair; a->taps = used;
    return ok;
}

/* Resamples the uploaded view into the box (bx, by, bw, bh) of dst (NULL: the frame, blended as d
   says), pixels x0..x1, y0..y1 of it */
static bool scale_into(RataGpu* g, const RataGpuDraw* d, GpuSlot* s, const GpuTex* dst,
                       int bx, int by, int bw, int bh, int x0, int y0, int x1, int y1) {
    int      nw = (d->q & 1) ? d->sh : d->sw, nh = (d->q & 1) ? d->sw : d->sh;
    bool     pair = !d->alpha && d->filter != RATA_SCALER_NEAREST && (nw != bw || nh != bh);
    Pass     p;
    if (!dst && g->fb == &g->out && !d->alpha && d->transp < 0.0001f && !(d->q & 3) && !d->flip_h && !d->flip_v && nw == bw && nh == bh) {
        memset(&p, 0, sizeof(p));
        p.shader = SH_COPY;
        p.src    = &s->t;
        p.dst    = g->fb;
        p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
        p.cb.off[0] = (float)bx; p.cb.off[1] = (float)by;
        run_pass(g, &p);
        g->out_done = false;
        return true;
    }
    GpuAxis* ax = &s->ax[0], *ay = &s->ax[1];
    if (!axis_table(g, ax, d->filter, nw, bw, x0 - bx, x1 - x0, pair) ||
        !axis_table(g, ay, d->filter, nh, bh, y0 - by, y1 - y0, pair)) return false;
    float W = (float)d->sw, H = (float)d->sh, o[2] = { 0.0f, 0.0f }, ux[2] = { 1.0f, 0.0f }, uy[2] = { 0.0f, 1.0f };
    switch (d->q & 3) {   /* where (x, y) of the turned picture comes from */
    case 1: o[1] = H;           ux[0] = 0.0f;  ux[1] = -1.0f; uy[0] = 1.0f;  uy[1] = 0.0f;  break;
    case 2: o[0] = W; o[1] = H; ux[0] = -1.0f;                               uy[1] = -1.0f; break;
    case 3: o[0] = W;           ux[0] = 0.0f;  ux[1] = 1.0f;  uy[0] = -1.0f; uy[1] = 0.0f;  break;
    default: break;
    }
    if (d->flip_h) for (int i = 0; i < 2; i++) { o[i] += (float)nw * ux[i]; ux[i] = -ux[i]; }
    if (d->flip_v) for (int i = 0; i < 2; i++) { o[i] += (float)nh * uy[i]; uy[i] = -uy[i]; }
    bool  one = ax->taps * ay->taps <= (pair ? 20 : 4);   /* few enough reads: both axes at once */
    float fin = d->alpha ? 2.0f : 1.0f;                   /* clamp; with alpha also back to straight */
    memset(&p, 0, sizeof(p));
    p.shader = SH_SCALE;
    p.src    = &s->t;
    p.tab    = ax->t.srv;
    p.cb.k.k[0][0] = (float)ax->taps; p.cb.k.k[0][2] = pair ? 0.0f : 1.0f;
    p.cb.k.k[1][0] = o[0]; p.cb.k.k[1][1] = o[1];
    p.cb.k.k[2][0] = ux[0]; p.cb.k.k[2][1] = ux[1]; p.cb.k.k[2][2] = uy[0]; p.cb.k.k[2][3] = uy[1];
    p.cb.k.k[3][0] = d->alpha ? 1.0f : 0.0f;
    p.cb.k.k[3][1] = d->alpha ? 0.0f : 1.0f;
    if (one) {
        p.dst = dst;
        if (!dst) to_frame(g, &p, d->alpha, 1.0f - d->transp);
        p.aux = &ay->t;
        if (pair && ax->taps <= 8) p.shader = SH_SCALE2;
        p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
        p.cb.k.k[0][1] = (float)ay->taps; p.cb.k.k[0][3] = fin;
        p.cb.k.k[1][2] = (float)x0; p.cb.k.k[1][3] = (float)y0;
        run_pass(g, &p);
        return true;
    }
    float ratio = (float)nh / (float)bh, rad = rata_vfx_kernel_radius(rata_vfx_filter_for(d->filter, ratio)) * fmaxf(ratio, 1.0f);
    int   r0 = (int)floorf((float)(y0 - by) * ratio - rad) - 2, r1 = (int)ceilf((float)(y1 - by) * ratio + rad) + 2;
    if (r0 < 0) r0 = 0;
    if (r1 > nh) r1 = nh;
    if (r1 <= r0 || !tex_grow(g, &g->pass0, x1 - x0, r1 - r0)) return false;
    p.dst = &g->pass0;
    p.x1  = x1 - x0;
    p.y1  = r1 - r0;
    p.cb.k.k[0][1] = 1.0f;
    p.cb.k.k[3][2] = 1.0f; p.cb.k.k[3][3] = (float)r0;
    run_pass(g, &p);

    memset(&p, 0, sizeof(p));
    p.shader = SH_SCALE;
    p.src    = &g->pass0;
    p.dst    = dst;
    if (!dst) to_frame(g, &p, d->alpha, 1.0f - d->transp);
    p.aux    = &ay->t;
    p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
    p.cb.k.k[0][0] = 1.0f; p.cb.k.k[0][1] = (float)ay->taps; p.cb.k.k[0][2] = pair ? 0.0f : 1.0f; p.cb.k.k[0][3] = fin;
    p.cb.k.k[1][1] = (float)-r0; p.cb.k.k[1][2] = (float)x0; p.cb.k.k[1][3] = (float)y0;
    p.cb.k.k[2][0] = 1.0f; p.cb.k.k[2][3] = 1.0f;
    p.cb.k.k[3][2] = 2.0f;
    run_pass(g, &p);
    return true;
}

static bool run_for_box(RataGpu* g, int x, int y, int w, int h, FxRun* r) {
    memset(r, 0, sizeof(*r));
    r->g  = g;
    r->tex = g->wk;
    r->x0 = x < 0 ? 0 : x;
    r->y0 = y < 0 ? 0 : y;
    r->x1 = x + w > g->w ? g->w : x + w;
    r->y1 = y + h > g->h ? g->h : y + h;
    r->bx = (float)x; r->by = (float)y; r->bw = (float)w; r->bh = (float)h;
    r->sc    = (float)h / 1080.0f;
    r->frame = rata_vfx_frame_now();
    return r->x1 > r->x0 && r->y1 > r->y0;
}

void rata_gpu_draw(RataGpu* g, const RataGpuDraw* in) {
    if (!g || !g->ok || (!in->px && !in->tex) || in->slot < 0 || in->slot >= GPU_SLOTS) return;
    RataGpuDraw d = *in;
    if (d.sx < 0) { d.sw += d.sx; d.sx = 0; }
    if (d.sy < 0) { d.sh += d.sy; d.sy = 0; }
    if (d.sx + d.sw > d.src_w) d.sw = d.src_w - d.sx;
    if (d.sy + d.sh > d.src_h) d.sh = d.src_h - d.sy;
    FxRun r;
    if (d.sw < 1 || d.sh < 1 || d.fw < 1 || d.fh < 1 || !run_for_box(g, d.fx, d.fy, d.fw, d.fh, &r)) return;
    GpuSlot* s = upload(g, &d);
    if (!s) return;
    g->conv = g->depth != RATA_GPU_HDR ? 0 : d.src > RATA_GPU_SRC_P010 || (d.src == RATA_GPU_SRC_P010 && d.trans) ? 2 : 1;
    const RataVideoFx* fx = d.vfx;
    int n_fx = fx ? d.n_fx : 0;
    /* A camera's log says nothing about HDR, yet it holds light far above white: read in an HDR frame, the chain works
       in PQ (Color reads the log as it came and turns it into PQ), so that light reaches the frame */
    for (int i = 0; g->conv == 1 && i < n_fx; ++i)
        if (fx[i].type == RATA_VPROC_COLOR && lroundf(fx[i].v[RATA_VCC_CAMERA]) > 0) g->conv = 2;
    if (n_fx <= 0 && d.blend == RATA_BLEND_NORMAL) {
        scale_into(g, &d, s, NULL, d.fx, d.fy, d.fw, d.fh, r.x0, r.y0, r.x1, r.y1);
        return;
    }
    if (!fx_targets(g)) return;
    r.alpha = d.alpha;
    bool plain = d.sw == d.fw && d.sh == d.fh && !(d.q & 3) && !d.flip_h && !d.flip_v;   /* 1:1 */
    if (plain && n_fx > 0 && (fx[0].type == RATA_VPROC_HSL || fx[0].type == RATA_VPROC_CURVE || fx[0].type == RATA_VPROC_COLOR ||
                             fx[0].type == RATA_VPROC_KEYER)) {
        r.first        = &s->t;
        r.first_opaque = !d.alpha;
    } else if (n_fx > 0 && fx[0].type == RATA_VPROC_TRANSFORM) {
        /* Turned and zoomed straight from the source's own detail, not from the picture already
           reduced to the box */
        int nw = (d.q & 1) ? d.sh : d.sw, nh = (d.q & 1) ? d.sw : d.sh, pw, ph;
        rata_vfx_transform_presize(&fx[0], d.fw, d.fh, nw, nh, &pw, &ph);
        bool raw = !(d.q & 3) && !d.flip_h && !d.flip_v && pw == nw && ph == nh;   /* the upload serves as it is */
        if (!raw && (!tex_grow(g, &g->pre, pw, ph) || !scale_into(g, &d, s, &g->pre, 0, 0, pw, ph, 0, 0, pw, ph))) return;
        float rect[4] = { 0.0f, 0.0f, (float)pw, (float)ph };
        bool last = n_fx == 1 && d.blend == RATA_BLEND_NORMAL;
        r.opacity = 1.0f - d.transp;
        fx_transform(&r, &fx[0], raw ? &s->t : &g->pre, rect, (float)pw / (float)d.fw, (float)ph / (float)d.fh, 0.0f, 0.0f, d.alpha, last ? FX_DRAWN : 0);
        if (last) return;
        r.alpha = r.alpha || rata_vfx_writes_alpha(&fx[0]);
        fx++;
        n_fx--;
    } else if (!scale_into(g, &d, s, &g->wk[0], d.fx, d.fy, d.fw, d.fh, r.x0, r.y0, r.x1, r.y1)) {
        return;
    }
    fx_chain(&r, fx, n_fx, false, 1.0f - d.transp, d.blend);
}

void rata_gpu_apply_fx(RataGpu* g, int x, int y, int w, int h, const RataVideoFx* fx, int n_fx) {
    FxRun r;
    if (!g || !g->ok || g->fb != &g->rt || !fx || n_fx <= 0 || w < 1 || h < 1 || !run_for_box(g, x, y, w, h, &r) || !fx_targets(g)) return;
    unbind(g);
    if (g->depth == RATA_GPU_HDR) {                          /* processors work with what lies between 0 and 1: PQ */
        Pass p;
        fx_init(&r, &p, 0);
        p.src = &g->rt;
        p.dst = &g->wk[0];
        p.cb.off[2] = 3.0f;
        run_pass(g, &p);
        g->conv = 2;
    } else {
        D3D11_BOX b = { (UINT)r.x0, (UINT)r.y0, 0, (UINT)r.x1, (UINT)r.y1, 1 };
        ID3D11DeviceContext_CopySubresourceRegion(g->ctx, (ID3D11Resource*)g->wk[0].tex, 0, (UINT)r.x0, (UINT)r.y0, 0,
                                                  (ID3D11Resource*)g->rt.tex, 0, &b);
        g->conv = 0;
    }
    fx_chain(&r, fx, n_fx, true, 1.0f, RATA_BLEND_NORMAL);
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
    if (m.RowPitch == row_b) memcpy(dst, s, row_b * (size_t)rows);
    else for (int y = 0; y < rows; y++) memcpy(dst + (size_t)y * row_b, s + (size_t)y * m.RowPitch, row_b);
    ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource*)stage, 0);
    return true;
}

static void whole_pass(RataGpu* g, int shader, const GpuTex* src, const GpuTex* dst) {
    Pass p;
    memset(&p, 0, sizeof(p));
    p.shader = shader;
    p.src    = src;
    p.dst    = dst;
    p.x1     = dst->w;
    p.y1     = dst->h;
    p.cb.op[3] = src == &g->rt;          /* float: dither */
    if (shader == SH_OUT && src == &g->rt && g->depth == RATA_GPU_HDR) p.cb.off[2] = 4.0f;
    if (g->depth == RATA_GPU_HDR) p.cb.k.k[0][0] = g->hlg ? 2.0f : 1.0f;      /* ps_y10, ps_uv10 */
    run_pass(g, &p);
}

/* The frame in 8 bits */
static void make_out(RataGpu* g) {
    if (g->out_done || g->fb == &g->out) return;
    whole_pass(g, SH_OUT, &g->rt, &g->out);
    g->out_done = true;
}

bool rata_gpu_submit(RataGpu* g, unsigned formats) {
    if (!g || !g->ok || !formats || ((formats & (RATA_GPU_OUT_P010 | RATA_GPU_OUT_F16)) && g->fb != &g->rt)) return false;
    int k = g->stage_next;
    if (g->stage_has[k]) return false;   /* both slots waiting: fetch first */
    ID3D11DeviceContext* c = g->ctx;
    if ((formats & RATA_GPU_OUT_BGRA) || ((formats & RATA_GPU_OUT_NV12) && g->depth == RATA_GPU_HDR)) make_out(g);
    if (formats & RATA_GPU_OUT_NV12) {
        if (!tex_ensure(g, &g->y, g->w, g->h, DXGI_FORMAT_R8_UNORM, true) ||
            !tex_ensure(g, &g->uv, g->w / 2, g->h / 2, DXGI_FORMAT_R8G8_UNORM, true) ||
            !make_stage(g, g->w, g->h, DXGI_FORMAT_R8_UNORM, &g->y_stage[k]) ||
            !make_stage(g, g->w / 2, g->h / 2, DXGI_FORMAT_R8G8_UNORM, &g->uv_stage[k])) return false;
        const GpuTex* from = g->out_done ? &g->out : g->fb;   /* both give the same values */
        whole_pass(g, SH_Y, from, &g->y);
        whole_pass(g, SH_UV, from, &g->uv);
        unbind(g);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->y_stage[k], (ID3D11Resource*)g->y.tex);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->uv_stage[k], (ID3D11Resource*)g->uv.tex);
    }
    if (formats & RATA_GPU_OUT_BGRA) {
        if (!make_stage(g, g->w, g->h, DXGI_FORMAT_B8G8R8A8_UNORM, &g->bgra_stage[k])) return false;
        unbind(g);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->bgra_stage[k], (ID3D11Resource*)g->out.tex);
    }
    if (formats & RATA_GPU_OUT_P010) {
        if (!tex_ensure(g, &g->y10, g->w, g->h, DXGI_FORMAT_R16_UNORM, true) ||
            !tex_ensure(g, &g->uv10, g->w / 2, g->h / 2, DXGI_FORMAT_R16G16_UNORM, true) ||
            !make_stage(g, g->w, g->h, DXGI_FORMAT_R16_UNORM, &g->y10_stage[k]) ||
            !make_stage(g, g->w / 2, g->h / 2, DXGI_FORMAT_R16G16_UNORM, &g->uv10_stage[k])) return false;
        whole_pass(g, SH_Y10, &g->rt, &g->y10);
        whole_pass(g, SH_UV10, &g->rt, &g->uv10);
        unbind(g);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->y10_stage[k], (ID3D11Resource*)g->y10.tex);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->uv10_stage[k], (ID3D11Resource*)g->uv10.tex);
    }
    if (formats & RATA_GPU_OUT_F16) {
        if (!make_stage(g, g->w, g->h, DXGI_FORMAT_R16G16B16A16_FLOAT, &g->f16_stage[k])) return false;
        unbind(g);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g->f16_stage[k], (ID3D11Resource*)g->rt.tex);
    }
    ID3D11DeviceContext_Flush(c);         /* start the GPU now, not at the next Map */
    g->stage_has[k] = formats;
    g->stage_next = k ^ 1;
    return true;
}

bool rata_gpu_pending(const RataGpu* g) {
    return g && g->ok && (g->stage_has[0] || g->stage_has[1]);
}

bool rata_gpu_ready(RataGpu* g) {
    if (!rata_gpu_pending(g)) return false;
    int k = g->stage_next;
    if (g->stage_has[k]) return true;     /* no slot left: the next submit needs this one */
    k ^= 1;
    /* The last copy queued is the last one done */
    unsigned has = g->stage_has[k];
    ID3D11Texture2D* s = (has & RATA_GPU_OUT_F16) ? g->f16_stage[k] : (has & RATA_GPU_OUT_P010) ? g->uv10_stage[k] :
                         (has & RATA_GPU_OUT_BGRA) ? g->bgra_stage[k] : g->uv_stage[k];
    D3D11_MAPPED_SUBRESOURCE m;
    HRESULT hr = ID3D11DeviceContext_Map(g->ctx, (ID3D11Resource*)s, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
    if (SUCCEEDED(hr)) ID3D11DeviceContext_Unmap(g->ctx, (ID3D11Resource*)s, 0);
    return hr != DXGI_ERROR_WAS_STILL_DRAWING;   /* a failure shows up in the fetch */
}

/* Reads the oldest submitted frame (waits only if the GPU has not finished it) */
bool rata_gpu_fetch(RataGpu* g, uint8_t* const dst[RATA_GPU_OUTS], unsigned* got) {
    if (got) *got = 0u;
    if (!g || !g->ok) return false;
    int k = g->stage_next;                /* the older slot, when both are full */
    if (!g->stage_has[k]) k ^= 1;
    unsigned has = g->stage_has[k];
    if (!has) return false;
    g->stage_has[k] = 0u;
    size_t w = (size_t)g->w, px = w * (size_t)g->h;
    for (int i = 0; i < RATA_GPU_OUTS; i++) {
        if (!(has & (1u << i)) || !dst || !dst[i]) continue;
        bool ok = i == 0 ? map_rows(g, g->y_stage[k], dst[0], w, g->h) && map_rows(g, g->uv_stage[k], dst[0] + px, w, g->h / 2)
                : i == 1 ? map_rows(g, g->bgra_stage[k], dst[1], w * 4u, g->h)
                : i == 2 ? map_rows(g, g->y10_stage[k], dst[2], w * 2u, g->h) && map_rows(g, g->uv10_stage[k], dst[2] + px * 2u, w * 2u, g->h / 2)
                         : map_rows(g, g->f16_stage[k], dst[3], w * 8u, g->h);
        if (!ok) return false;
        if (got) *got |= 1u << i;
    }
    return true;
}

/* Synchronous: the current frame, now (any queued frame is dropped) */
bool rata_gpu_read_nv12(RataGpu* g, uint8_t* nv12) {
    if (!g || !g->ok || !nv12) return false;
    while (rata_gpu_pending(g)) if (!rata_gpu_fetch(g, NULL, NULL)) return false;
    uint8_t* dst[RATA_GPU_OUTS] = { nv12 };
    return rata_gpu_submit(g, RATA_GPU_OUT_NV12) && rata_gpu_fetch(g, dst, NULL);
}

bool rata_gpu_read_bgra(RataGpu* g, uint8_t* bgra) {
    if (!g || !g->ok || !bgra || !make_stage(g, g->w, g->h, DXGI_FORMAT_B8G8R8A8_UNORM, &g->bgra_stage[2])) return false;
    make_out(g);
    unbind(g);
    ID3D11DeviceContext_CopyResource(g->ctx, (ID3D11Resource*)g->bgra_stage[2], (ID3D11Resource*)g->out.tex);
    return map_rows(g, g->bgra_stage[2], bgra, (size_t)g->w * 4u, g->h);
}
