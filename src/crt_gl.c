#include "crt_gl.h"
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *k_vs_quad =
    "#version 330 core\n"
    "out vec2 v_uv;\n"
    "void main() {\n"
    "    vec2 pos[4] = vec2[4](\n"
    "        vec2(-1.0, -1.0), vec2( 1.0, -1.0),\n"
    "        vec2(-1.0,  1.0), vec2( 1.0,  1.0)\n"
    "    );\n"
    "    vec2 uv[4] = vec2[4](\n"
    "        vec2(0.0, 1.0), vec2(1.0, 1.0),\n"
    "        vec2(0.0, 0.0), vec2(1.0, 0.0)\n"
    "    );\n"
    "    gl_Position = vec4(pos[gl_VertexID], 0.0, 1.0);\n"
    "    v_uv = uv[gl_VertexID];\n"
    "}\n";

/* Pass 1: Phosphor burn-in / persistence decay */
static const char *k_fs_burn =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform sampler2D u_curr;\n"
    "uniform sampler2D u_prev;\n"
    "uniform float u_decay;\n"
    "void main() {\n"
    "    vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);\n"
    "    vec4 curr = texture(u_curr, v_uv);\n"
    "    vec3 prev = texture(u_prev, uv).rgb * u_decay;\n"
    "    o_col = vec4(max(curr.rgb, prev), curr.a);\n"
    "}\n";

/* Pass 2: Authentic per-terminal CRT Shader */
static const char *k_fs_crt =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform sampler2D u_tex;\n"
    "uniform sampler2D u_chrome;\n"
    "uniform vec2  u_tex_size;\n"
    "uniform float u_time;\n"
    "uniform int   u_term;     /* 0=vt430, 1=vt100, 2=vt220, 3=vt240, 4=vt52, 5=vt05, 6=la30, 7=vtrek, 8=amiga */\n"
    "uniform int   u_color_ov; /* 1=ANSI 16-color override */\n"
    "uniform int   u_crt_on;\n"
    "\n"
    "float rand(vec2 co) {\n"
    "    return fract(sin(dot(co, vec2(12.9898, 78.233))) * 43758.5453);\n"
    "}\n"
    "\n"
    "vec2 curve_uv(vec2 uv, float k) {\n"
    "    vec2 c = uv * 2.0 - 1.0;\n"
    "    vec2 off = c.yx / k;\n"
    "    c = c + c * off * off;\n"
    "    return c * 0.5 + 0.5;\n"
    "}\n"
    "\n"
    "float rounded_box_sdf(vec2 p, vec2 b, float r) {\n"
    "    vec2 q = abs(p) - b + vec2(r);\n"
    "    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
    "}\n"
    "\n"
    "vec3 phosphor_tint(int term) {\n"
    "    if (term == 0) return vec3(0.84, 0.42, 1.00);\n"
    "    if (term == 1) return vec3(0.76, 0.90, 1.00);\n"
    "    if (term == 2) return vec3(0.24, 1.00, 0.44);\n"
    "    if (term == 3) return vec3(1.00, 0.64, 0.10);\n"
    "    if (term == 4) return vec3(0.84, 0.92, 0.98);\n"
    "    if (term == 7) return vec3(1.00, 0.72, 0.30);\n"
    "    if (term == 8) return vec3(0.45, 0.72, 1.00);\n"
    "    return vec3(0.80, 0.98, 0.95);\n"
    "}\n"
    "\n"
    "vec3 apply_phosphor(vec3 rgb, vec3 ref_rgb, float is_amiga_cur, int term, int color_ov) {\n"
    "    float luma = dot(rgb, vec3(0.299, 0.587, 0.114));\n"
    "    luma = clamp((luma - 0.035) * 1.14, 0.0, 1.0);\n"
    "    vec3 bg, fg, mono;\n"
    "    if (term == 0) { /* VT-430: Electric Neon-Violet / Synthwave Plasma */\n"
    "        float vl = clamp(luma * 1.16, 0.0, 1.0);\n"
    "        bg = vec3(0.026, 0.009, 0.048);\n"
    "        fg = vec3(0.84, 0.42, 1.00);\n"
    "        mono = mix(bg, fg, vl) + vec3(0.28, 0.24, 0.34) * pow(vl, 2.2);\n"
    "    } else if (term == 1) { /* DEC VT100: Authentic P4 Cool Blue-White */\n"
    "        bg = vec3(0.020, 0.036, 0.062);\n"
    "        fg = vec3(0.76, 0.90, 1.00);\n"
    "        mono = mix(bg, fg, luma) + vec3(0.14, 0.12, 0.10) * pow(luma, 2.6);\n"
    "    } else if (term == 2) { /* DEC VT220: Authentic P31 Green */\n"
    "        bg = vec3(0.010, 0.048, 0.018);\n"
    "        fg = vec3(0.22, 1.00, 0.42);\n"
    "        mono = mix(bg, fg, luma) + vec3(0.16, 0.24, 0.18) * pow(luma, 2.8);\n"
    "    } else if (term == 3) { /* DEC VT240: Authentic P3 Amber / Orange */\n"
    "        bg = vec3(0.060, 0.024, 0.004);\n"
    "        fg = vec3(1.00, 0.62, 0.07);\n"
    "        mono = mix(bg, fg, luma) + vec3(0.22, 0.18, 0.06) * pow(luma, 2.6);\n"
    "    } else if (term == 4) { /* DEC VT52: 1975 P4 Crisp Luminous Blue-White */\n"
    "        float vl = clamp(luma * 1.22, 0.0, 1.0);\n"
    "        bg = vec3(0.020, 0.030, 0.042);\n"
    "        fg = vec3(0.88, 0.94, 1.00);\n"
    "        mono = mix(bg, fg, vl) + vec3(0.16, 0.18, 0.20) * pow(vl, 2.0);\n"
    "    } else if (term == 7) { /* VTREK: 24th-Century Starfleet LCARS Amber-Gold */\n"
    "        float vl = clamp(luma * 1.15, 0.0, 1.0);\n"
    "        bg = vec3(0.004, 0.003, 0.002);\n"
    "        fg = vec3(1.00, 0.72, 0.28);\n"
    "        mono = mix(bg, fg, vl) + vec3(0.20, 0.16, 0.08) * pow(vl, 2.2);\n"
    "    } else if (term == 8) { /* Amiga 1084S: Workbench 1.3 (#0055AA blue bg, #FFFFFF white fg) */\n"
    "        bg = vec3(0.000, 0.333, 0.667);\n"
    "        fg = vec3(1.000, 1.000, 1.000);\n"
    "        mono = mix(bg, fg, clamp(luma * 1.12, 0.0, 1.0));\n"
    "    } else { /* DEC VT05: 1970 P4 Luminous Pale Cyan-White */\n"
    "        float vl = clamp(luma * 1.28, 0.0, 1.0);\n"
    "        bg = vec3(0.014, 0.040, 0.044);\n"
    "        fg = vec3(0.84, 1.00, 0.97);\n"
    "        mono = mix(bg, fg, vl) + vec3(0.18, 0.22, 0.22) * pow(vl, 2.0);\n"
    "    }\n"
    "    if (term == 8 && color_ov == 0) {\n"
    "        /* Pure Workbench 1.3 mode (no -c): strictly #0055AA blue + #FFFFFF white,\n"
    "         * preserving ONLY the dedicated orange (#FF8800) cursor cell flagged in alpha. */\n"
    "        return mix(mono, clamp(rgb, 0.0, 1.0), is_amiga_cur);\n"
    "    }\n"
    "    if (color_ov == 0) return mono;\n"
    "    /* Hybrid color mode (-c / --color): keep primary phosphor on neutral/default text & glass,\n"
    "     * while rendering explicit ANSI / 256 / 24-bit RGB colors vividly on the CRT tube. */\n"
    "    float chroma = max(ref_rgb.r, max(ref_rgb.g, ref_rgb.b)) - min(ref_rgb.r, min(ref_rgb.g, ref_rgb.b));\n"
    "    float c_mix = smoothstep(0.035, 0.14, chroma);\n"
    "    vec3 vivid = (term == 8) ? clamp(rgb, 0.0, 1.0) : max(rgb, bg);\n"
    "    return mix(mono, vivid, c_mix);\n"
    "}\n"
    "\n"
    "vec3 sample_term(vec2 uv) {\n"
    "    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return vec3(0.0);\n"
    "    return texture(u_tex, vec2(uv.x, 1.0 - uv.y)).rgb;\n"
    "}\n"
    "\n"
    "float sample_amiga_cur(vec2 uv) {\n"
    "    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) return 0.0;\n"
    "    return (texture(u_tex, vec2(uv.x, 1.0 - uv.y)).a < 0.5) ? 1.0 : 0.0;\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec2 uv = v_uv;\n"
    "    if (u_crt_on == 0) {\n"
    "        vec2 pad = (u_term == 8) ? vec2(0.008, 0.010) : vec2(0.025, 0.030);\n"
    "        vec2 tuv = (uv - pad) / (1.0 - 2.0 * pad);\n"
    "        vec2 stuv = (u_term == 8) ? vec2((tuv.x - 0.0125) / 0.975, (tuv.y - 0.058) / 0.928) : tuv;\n"
    "        vec3 raw = sample_term(stuv);\n"
    "        float acur = (u_term == 8) ? sample_amiga_cur(stuv) : 0.0;\n"
    "        vec3 outc = apply_phosphor(raw, raw, acur, u_term, u_color_ov);\n"
    "        if (u_term == 8 && tuv.x >= 0.0 && tuv.x <= 1.0 && tuv.y >= 0.0 && tuv.y <= 1.0) {\n"
    "            vec4 ch = texture(u_chrome, vec2(tuv.x, tuv.y));\n"
    "            outc = mix(outc, ch.rgb, ch.a);\n"
    "        }\n"
    "        o_col = vec4(outc, 1.0);\n"
    "        return;\n"
    "    }\n"
    "\n"
    "    /* Per-terminal CRT geometry */\n"
    "    float k_curve = 4.6;\n"
    "    float corner_r = 0.075;\n"
    "    float scan_amp = 0.22;\n"
    "    if (u_term == 1)      { k_curve = 4.4; corner_r = 0.085; scan_amp = 0.24; }\n"
    "    else if (u_term == 2 || u_term == 3) { k_curve = 5.0; corner_r = 0.068; scan_amp = 0.20; }\n"
    "    else if (u_term == 4) { k_curve = 3.9; corner_r = 0.105; scan_amp = 0.24; }\n"
    "    else if (u_term == 5) { k_curve = 3.6; corner_r = 0.120; scan_amp = 0.24; }\n"
    "    else if (u_term == 7) { k_curve = 36.0; corner_r = 0.012; scan_amp = 0.06; }\n"
    "    else if (u_term == 8) { k_curve = 5.4; corner_r = 0.055; scan_amp = 0.11; }\n"
    "\n"
    "    vec2 cuv = curve_uv(uv, k_curve);\n"
    "    vec2 p = cuv * 2.0 - 1.0;\n"
    "    float d = rounded_box_sdf(p, vec2(0.985, 0.985), corner_r);\n"
    "    float mask = 1.0 - smoothstep(-0.012, 0.006, d);\n"
    "    if (mask <= 0.001) {\n"
    "        o_col = vec4(0.014, 0.015, 0.018, 1.0);\n"
    "        return;\n"
    "    }\n"
    "\n"
    "    /* Centered overscan safe area (slimmed to maximize readable text area) */\n"
    "    vec2 pad = (u_term == 8) ? vec2(0.024, 0.030) : vec2(0.032, 0.035);\n"
    "    vec2 tuv = (cuv - pad) / (1.0 - 2.0 * pad);\n"
    "    vec2 stuv = (u_term == 8) ? vec2((tuv.x - 0.0125) / 0.975, (tuv.y - 0.058) / 0.928) : tuv;\n"
    "    vec2 px = 1.0 / u_tex_size;\n"
    "\n"
    "    vec3 center_col = sample_term(stuv);\n"
    "    vec3 col;\n"
    "    if (u_color_ov != 0) {\n"
    "        col.r = sample_term(stuv + vec2(px.x * 0.35, 0.0)).r;\n"
    "        col.g = center_col.g;\n"
    "        col.b = sample_term(stuv - vec2(px.x * 0.35, 0.0)).b;\n"
    "    } else {\n"
    "        col = center_col;\n"
    "    }\n"
    "\n"
    "    /* Tight 9-tap phosphor bloom halo (keeps hi-res 16x32 text razor-sharp) */\n"
    "    vec3 bloom = vec3(0.0);\n"
    "    bloom += sample_term(stuv + vec2(-px.x*1.2, -px.y*1.2)) * 0.08;\n"
    "    bloom += sample_term(stuv + vec2( 0.0,      -px.y*1.2)) * 0.12;\n"
    "    bloom += sample_term(stuv + vec2( px.x*1.2, -px.y*1.2)) * 0.08;\n"
    "    bloom += sample_term(stuv + vec2(-px.x*1.2,  0.0     )) * 0.12;\n"
    "    bloom += sample_term(stuv + vec2( px.x*1.2,  0.0     )) * 0.12;\n"
    "    bloom += sample_term(stuv + vec2(-px.x*1.2,  px.y*1.2)) * 0.08;\n"
    "    bloom += sample_term(stuv + vec2( 0.0,       px.y*1.2)) * 0.12;\n"
    "    bloom += sample_term(stuv + vec2( px.x*1.2,  px.y*1.2)) * 0.08;\n"
    "    float bloom_gain = (u_term == 0) ? 0.34 : (u_term == 4 || u_term == 5) ? 0.28 : (u_term == 8) ? 0.14 : 0.22;\n"
    "    vec3 ref_col = center_col + bloom * bloom_gain;\n"
    "    col = col + bloom * bloom_gain;\n"
    "\n"
    "    float acur = (u_term == 8) ? sample_amiga_cur(stuv) : 0.0;\n"
    "    col = apply_phosphor(col, ref_col, acur, u_term, u_color_ov);\n"
    "    if (u_term == 8) {\n"
    "        if (tuv.x >= 0.0 && tuv.x <= 1.0 && tuv.y >= 0.0 && tuv.y <= 1.0) {\n"
    "            vec4 ch = texture(u_chrome, vec2(tuv.x, tuv.y));\n"
    "            col = mix(col, ch.rgb, ch.a);\n"
    "        } else {\n"
    "            col = vec3(0.000, 0.333, 0.667); /* Workbench 1.3 blue overscan border */\n"
    "        }\n"
    "    }\n"
    "\n"
    "    /* Anti-aliased horizontal CRT scanlines (fwidth low-pass eliminates moire at all scales) */\n"
    "    float scan_phase = cuv.y * (u_tex_size.y * 0.5) * 3.14159265;\n"
    "    float scan_fw = fwidth(scan_phase);\n"
    "    float scan_aa = exp(-0.22 * scan_fw * scan_fw);\n"
    "    float scan = sin(scan_phase) * scan_aa;\n"
    "    float scan_mul = mix(1.0 - scan_amp * 0.78, 1.0 + scan_amp * 0.22, 0.5 + 0.5 * scan);\n"
    "    col *= scan_mul;\n"
    "\n"
    "    /* cool-retro-term style effects: Glowing Line sweep + Static Noise + Flicker */\n"
    "    vec3 tint = phosphor_tint(u_term);\n"
    "    bool vintage70s = (u_term == 4 || u_term == 5);\n"
    "    float glow_amp  = vintage70s ? 0.042 : (u_term == 8) ? 0.022 : 0.032;\n"
    "    float noise_amp = (u_term == 8) ? 0.0 : (vintage70s ? 0.060 : 0.042);\n"
    "    float amb_amp   = vintage70s ? 0.100 : (u_term == 8) ? 0.055 : 0.085;\n"
    "\n"
    "    float sweep_y = fract(u_time * 0.13);\n"
    "    float sdist = fract(sweep_y - cuv.y);\n"
    "    float glow_line = smoothstep(0.24, 0.020, sdist) * smoothstep(0.0, 0.018, sdist);\n"
    "    col = col * (1.0 + glow_line * 0.09) + tint * (glow_line * glow_amp);\n"
    "\n"
    "    float flick = (u_term == 8) ? 1.0 : (0.988 + 0.012 * sin(u_time * 52.0));\n"
    "    vec2 ncell = floor(cuv * vec2(360.0, 270.0));\n"
    "    float snoise = rand(ncell + vec2(fract(u_time * 13.7), fract(u_time * 29.3))) - 0.5;\n"
    "    col = col * flick + tint * (snoise * noise_amp);\n"
    "\n"
    "    /* CRT glass vignette + curved-glass Ambient Light reflection */\n"
    "    float vig = 1.0 - dot(p * vec2(0.50, 0.46), p * vec2(0.50, 0.46));\n"
    "    vig = clamp(pow(vig, 0.44), 0.38, 1.05);\n"
    "    col *= vig;\n"
    "    vec2 ap = p - vec2(0.0, -0.22);\n"
    "    float amb_dome = exp(-dot(ap * vec2(0.95, 1.15), ap * vec2(0.95, 1.15)) * 1.45);\n"
    "    float spec = exp(-dot(p - vec2(-0.38, -0.50), p - vec2(-0.38, -0.50)) * 3.0) * 0.045;\n"
    "    vec3 amb_col = mix(vec3(0.86, 0.91, 0.96), tint, 0.18);\n"
    "    col += amb_col * (amb_dome * amb_amp * vig + spec);\n"
    "\n"
    "    col *= mask;\n"
    "    o_col = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
    "}\n";

/* Pass 2b: 1970 DEC LA30 DECwriter Continuous Greenbar Tractor-Feed Paper Shader */
static const char *k_fs_paper =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_rows;\n"
    "uniform float u_paper_line;\n"
    "uniform float u_head_col;\n"
    "uniform int   u_head_vis;\n"
    "\n"
    "float hash21(vec2 p) {\n"
    "    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec2 uv = v_uv;\n"
    "    /* Continuous paper vertical coordinate in text-line units (scrolls upward with output!) */\n"
    "    float y_line = uv.y * u_rows + u_paper_line;\n"
    "\n"
    "    /* Tractor-feed margins (left/right 6.8% each) + printable 80-col area */\n"
    "    const float m_edge = 0.068;\n"
    "    bool in_margin = (uv.x < m_edge || uv.x > (1.0 - m_edge));\n"
    "\n"
    "    /* Sprocket holes every 3 lines (0.5 in at 6 LPI) in both margins */\n"
    "    float hx_ctr = (uv.x < 0.5) ? 0.034 : (1.0 - 0.034);\n"
    "    float hy_cell = fract(y_line / 3.0) - 0.5;\n"
    "    /* Aspect-correct circle for ~9.875\" paper width vs ~4\" visible height */\n"
    "    vec2 hd = vec2((uv.x - hx_ctr) * 2.25, hy_cell * 0.42);\n"
    "    float hr = length(hd);\n"
    "    if (in_margin && hr < 0.032) {\n"
    "        /* Punched round sprocket hole showing dark studio background */\n"
    "        float rim = smoothstep(0.025, 0.032, hr);\n"
    "        o_col = vec4(mix(vec3(0.025, 0.027, 0.030), vec3(0.45, 0.44, 0.41), rim * 0.6), 1.0);\n"
    "        return;\n"
    "    }\n"
    "\n"
    "    /* Base continuous paper: alternating 3-line pale mint-green & warm cream greenbar */\n"
    "    vec3 cream = vec3(0.955, 0.946, 0.908);\n"
    "    vec3 green = vec3(0.842, 0.918, 0.848);\n"
    "    float band = mod(floor(y_line / 3.0), 2.0);\n"
    "    vec3 paper = in_margin ? (cream * 0.985) : mix(cream, green, band);\n"
    "\n"
    "    /* Subtle rule lines bounding each greenbar band */\n"
    "    if (!in_margin) {\n"
    "        float bf = fract(y_line / 3.0);\n"
    "        if (bf < 0.035 || bf > 0.965) {\n"
    "            paper = mix(paper, vec3(0.68, 0.79, 0.69), 0.35);\n"
    "        }\n"
    "    }\n"
    "\n"
    "    /* Vertical dashed tear-off perforation along inner margin edges */\n"
    "    float d_perf_l = abs(uv.x - m_edge);\n"
    "    float d_perf_r = abs(uv.x - (1.0 - m_edge));\n"
    "    if (min(d_perf_l, d_perf_r) < 0.0014 && fract(y_line * 2.5) < 0.55) {\n"
    "        paper *= 0.78;\n"
    "    }\n"
    "\n"
    "    /* Horizontal fanfold page-break crease & perforation every 66 lines (11 in form) */\n"
    "    float fold_pos = fract(y_line / 66.0 + 0.5) - 0.5;\n"
    "    float fold_lines = fold_pos * 66.0;\n"
    "    if (abs(fold_lines) < 1.2) {\n"
    "        float shade = (fold_lines < 0.0) ? -0.055 : 0.035;\n"
    "        paper += vec3(shade * (1.0 - abs(fold_lines) / 1.2));\n"
    "        if (abs(fold_lines) < 0.06 && fract(uv.x * 90.0) < 0.55) paper *= 0.72;\n"
    "    }\n"
    "\n"
    "    /* Subtle stationary paper fiber grain (moves with the paper!) */\n"
    "    float fiber = (hash21(floor(vec2(uv.x * 640.0, y_line * 18.0))) - 0.5) * 0.026;\n"
    "    paper += vec3(fiber);\n"
    "\n"
    "    /* Sample impact dot-matrix ink from terminal texture */\n"
    "    vec2 tuv = vec2((uv.x - 0.084) / 0.832, (uv.y - 0.015) / 0.945);\n"
    "    if (tuv.x >= 0.0 && tuv.x <= 1.0 && tuv.y >= 0.0 && tuv.y <= 1.0) {\n"
    "        vec3 raw = texture(u_tex, vec2(tuv.x, tuv.y)).rgb;\n"
    "        float luma = dot(raw, vec3(0.299, 0.587, 0.114));\n"
    "        float ink = clamp((luma - 0.06) * 1.28, 0.0, 1.0);\n"
    "        /* Realistic dark charcoal-indigo cloth ribbon impact ink */\n"
    "        float strike = 0.88 + 0.12 * hash21(floor(vec2(uv.x * 480.0, y_line * 24.0)));\n"
    "        vec3 ink_col = vec3(0.10, 0.11, 0.14);\n"
    "        paper = mix(paper, ink_col, ink * 0.93 * strike);\n"
    "    }\n"
    "\n"
    "    /* Soft ambient-occlusion shadow where paper emerges from LA30 tear bar at bottom */\n"
    "    float slot_ao = smoothstep(0.91, 1.00, uv.y);\n"
    "    paper *= (1.0 - slot_ao * 0.24);\n"
    "    /* Gentle paper edge shading */\n"
    "    float edge_sh = smoothstep(0.0, 0.02, uv.x) * smoothstep(1.0, 0.98, uv.x);\n"
    "    paper *= (0.90 + 0.10 * edge_sh);\n"
    "\n"
    "    /* Mechanical 5x7 print-head carriage pointer sliding horizontally at bottom active line */\n"
    "    if (u_head_vis != 0) {\n"
    "        float hx = 0.084 + u_head_col * 0.832;\n"
    "        if (uv.y > 0.962) {\n"
    "            float dx = abs(uv.x - hx);\n"
    "            if (dx < 0.018) {\n"
    "                float metal = 0.28 + 0.22 * (1.0 - dx / 0.018);\n"
    "                paper = vec3(metal * 0.95, metal * 0.97, metal * 1.02);\n"
    "                if (dx < 0.0025) paper = vec3(0.82, 0.24, 0.18); /* Red alignment index mark */\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "\n"
    "    o_col = vec4(clamp(paper, 0.0, 1.0), 1.0);\n"
    "}\n";

/* Pass 3: Procedural Fallback Front Faceplates */
static const char *k_fs_bezel =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform int  u_term;\n"
    "uniform vec4 u_screen_rect; /* x0, y0, x1, y1 in UV [0..1] */\n"
    "uniform int  u_leds_mask;   /* 0=PWR, 1=ONLINE, 2=UART, 3=TURBO, 4=CAPS, 5..8=SD0..3, 9=P1R, 10=P1G */\n"
    "\n"
    "float rbox(vec2 p, vec2 b, float r) {\n"
    "    vec2 q = abs(p) - b + vec2(r);\n"
    "    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;\n"
    "}\n"
    "\n"
    "vec3 draw_led(vec3 col, vec2 uv, vec2 pos, float rad, bool on, vec3 on_col) {\n"
    "    float d = length((uv - pos) * vec2(1.4, 1.0));\n"
    "    if (d < rad * 1.48) col = mix(col, vec3(0.05, 0.05, 0.06), smoothstep(rad*1.48, rad*1.12, d));\n"
    "    vec3 c = on ? on_col : on_col * 0.14;\n"
    "    if (d < rad) {\n"
    "        float dome = 0.72 + 0.48 * (1.0 - d / rad);\n"
    "        col = c * dome;\n"
    "    }\n"
    "    if (on) {\n"
    "        float glow = exp(-d / (rad * 2.4)) * 0.62;\n"
    "        col += on_col * glow;\n"
    "    }\n"
    "    return col;\n"
    "}\n"
    "\n"
    "/* Classic 7-box DEC 'digital' geometric logo */\n"
    "vec3 draw_dec_logo(vec3 col, vec2 uv, vec2 p0, vec2 p1, vec3 box_col, vec3 ltr_col) {\n"
    "    if (uv.x > p0.x && uv.x < p1.x && uv.y > p0.y && uv.y < p1.y) {\n"
    "        float bx = (uv.x - p0.x) / (p1.x - p0.x) * 7.0;\n"
    "        float by = (uv.y - p0.y) / (p1.y - p0.y);\n"
    "        float cell = fract(bx);\n"
    "        if (cell > 0.11 && cell < 0.89) {\n"
    "            col = box_col;\n"
    "            if (cell > 0.30 && cell < 0.70 && by > 0.28 && by < 0.72) col = ltr_col;\n"
    "        }\n"
    "    }\n"
    "    return col;\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec2 uv = v_uv;\n"
    "    vec2 sc_min = u_screen_rect.xy;\n"
    "    vec2 sc_max = u_screen_rect.zw;\n"
    "    vec2 sc_ctr = 0.5 * (sc_min + sc_max);\n"
    "    vec2 sc_hsz = 0.5 * (sc_max - sc_min);\n"
    "    float hole_r = (u_term >= 4) ? 0.044 : 0.028;\n"
    "\n"
    "    float d_hole = rbox(uv - sc_ctr, sc_hsz + vec2(0.004, 0.006), hole_r);\n"
    "    if (d_hole < 0.0) discard;\n"
    "\n"
    "    float grain = fract(sin(dot(floor(uv * 900.0), vec2(12.9898, 78.233))) * 43758.5453) * 0.016;\n"
    "    vec3 col = vec3(0.2);\n"
    "\n"
    "    if (u_term == 0) { /* ================= VT-430 Retro-Futuristic Console ================= */\n"
    "        vec3 putty = vec3(0.83, 0.80, 0.73) - vec3(grain);\n"
    "        putty *= 0.90 + 0.14 * sin(uv.x * 3.14159);\n"
    "        putty *= 0.92 + 0.10 * (1.0 - uv.y);\n"
    "        float d_inner = rbox(uv - sc_ctr, sc_hsz + vec2(0.030, 0.038), 0.040);\n"
    "        vec3 charcoal = vec3(0.14, 0.14, 0.135) - vec3(grain * 0.6);\n"
    "        charcoal *= 0.45 + 0.65 * smoothstep(0.0, 0.024, d_hole);\n"
    "        col = mix(charcoal, putty, smoothstep(-0.003, 0.004, d_inner));\n"
    "        if (abs(d_inner) < 0.003) col *= 0.55;\n"
    "\n"
    "        /* Top cooling grille */\n"
    "        if (uv.y < sc_min.y - 0.044 && uv.y > 0.018 && uv.x > 0.14 && uv.x < 0.86) {\n"
    "            float slot = fract(uv.x * 46.0);\n"
    "            if (slot > 0.25 && slot < 0.72) col *= 0.42;\n"
    "        }\n"
    "        /* Bottom dark console strip with 11 live hardware LEDs */\n"
    "        float bar_y0 = sc_max.y + 0.044;\n"
    "        float bar_y1 = 0.968;\n"
    "        if (uv.y > bar_y0 && uv.y < bar_y1 && uv.x > 0.055 && uv.x < 0.945) {\n"
    "            col = vec3(0.10, 0.105, 0.115);\n"
    "            if (uv.y < bar_y0 + 0.004) col = vec3(0.62, 0.60, 0.56);\n"
    "        }\n"
    "        float ly = bar_y0 + (bar_y1 - bar_y0) * 0.36;\n"
    "        col = draw_led(col, uv, vec2(0.37, ly), 0.0080, (u_leds_mask & 1)    != 0, vec3(0.20, 1.00, 0.30)); /* PWR */\n"
    "        col = draw_led(col, uv, vec2(0.42, ly), 0.0080, (u_leds_mask & 2)    != 0, vec3(1.00, 0.68, 0.10)); /* ONLINE */\n"
    "        col = draw_led(col, uv, vec2(0.47, ly), 0.0080, (u_leds_mask & 4)    != 0, vec3(0.18, 0.92, 1.00)); /* UART */\n"
    "        col = draw_led(col, uv, vec2(0.52, ly), 0.0080, (u_leds_mask & 8)    != 0, vec3(0.35, 0.62, 1.00)); /* TURBO */\n"
    "        col = draw_led(col, uv, vec2(0.57, ly), 0.0080, (u_leds_mask & 16)   != 0, vec3(1.00, 0.45, 0.10)); /* CAPS */\n"
    "        col = draw_led(col, uv, vec2(0.65, ly), 0.0075, (u_leds_mask & 32)   != 0, vec3(0.25, 1.00, 0.35)); /* SD0 */\n"
    "        col = draw_led(col, uv, vec2(0.69, ly), 0.0075, (u_leds_mask & 64)   != 0, vec3(0.25, 1.00, 0.35)); /* SD1 */\n"
    "        col = draw_led(col, uv, vec2(0.73, ly), 0.0075, (u_leds_mask & 128)  != 0, vec3(0.25, 1.00, 0.35)); /* SD2 */\n"
    "        col = draw_led(col, uv, vec2(0.77, ly), 0.0075, (u_leds_mask & 256)  != 0, vec3(1.00, 0.72, 0.12)); /* SD3 */\n"
    "        col = draw_led(col, uv, vec2(0.85, ly), 0.0075, (u_leds_mask & 512)  != 0, vec3(1.00, 0.20, 0.15)); /* P1.0 */\n"
    "        col = draw_led(col, uv, vec2(0.89, ly), 0.0075, (u_leds_mask & 1024) != 0, vec3(0.20, 1.00, 0.30)); /* P1.1 */\n"
    "\n"
    "    } else if (u_term == 1) { /* ================= 1978 DEC VT100 ================= */\n"
    "        /* Iconic asymmetrical VT100 (45.7x36.8 cm): cream housing + left wrap-over dark hood */\n"
    "        vec3 cream = vec3(0.88, 0.85, 0.77) - vec3(grain * 0.9);\n"
    "        cream *= 0.88 + 0.14 * sin(uv.x * 3.14159);\n"
    "        cream *= 0.92 + 0.10 * (1.0 - uv.y);\n"
    "\n"
    "        /* Deep charcoal hood on left side wrapping smoothly over top edge */\n"
    "        vec2 hood_ctr = vec2(sc_ctr.x, sc_ctr.y - 0.04);\n"
    "        vec2 hood_hsz = vec2(sc_hsz.x + 0.042, sc_hsz.y + 0.095);\n"
    "        float d_hood = rbox(uv - hood_ctr, hood_hsz, 0.036);\n"
    "        vec3 charcoal = vec3(0.165, 0.16, 0.155) - vec3(grain * 0.5);\n"
    "        float overhang = smoothstep(sc_min.y - 0.06, sc_min.y + 0.04, uv.y);\n"
    "        charcoal *= (0.64 + 0.36 * overhang);\n"
    "        charcoal *= 0.52 + 0.56 * smoothstep(0.0, 0.024, d_hole);\n"
    "\n"
    "        col = mix(charcoal, cream, smoothstep(-0.003, 0.004, d_hood));\n"
    "        if (abs(d_hood) < 0.0035) col *= 0.52;\n"
    "\n"
    "        /* Horizontal lower undercut lip & recessed pedestal (no front LEDs on real VT100) */\n"
    "        if (abs(uv.y - 0.765) < 0.004 && uv.x > 0.05 && uv.x < 0.95) col *= 0.55;\n"
    "        if (uv.y > 0.770) col *= 0.80;\n"
    "\n"
    "    } else if (u_term == 2 || u_term == 3) { /* ======== 1983 DEC VT220 / VT240 ======== */\n"
    "        /* Compact DEC VT200-series: light warm putty with crisp chamfered inner slope */\n"
    "        vec3 putty = vec3(0.85, 0.83, 0.78) - vec3(grain * 0.8);\n"
    "        /* 4-sided chamfer lighting around CRT opening */\n"
    "        vec2 rel = uv - sc_ctr;\n"
    "        float d_chamfer = rbox(rel, sc_hsz + vec2(0.034, 0.040), 0.036);\n"
    "        float shade = 1.0;\n"
    "        if (d_chamfer < 0.0) {\n"
    "            /* Sloped inner lip */\n"
    "            shade = (rel.y < 0.0) ? 0.68 : 0.92;\n"
    "            if (abs(rel.x) > sc_hsz.x) shade *= 0.84;\n"
    "            shade *= 0.75 + 0.28 * smoothstep(0.0, 0.028, d_hole);\n"
    "        } else {\n"
    "            shade = 0.93 + 0.09 * (1.0 - uv.y);\n"
    "        }\n"
    "        col = putty * shade;\n"
    "        if (abs(d_chamfer) < 0.0025) col *= 0.65;\n"
    "\n"
    "        /* Clean putty lower bezel (no brown bar); single green PWR LED on VT220 only */\n"
    "        if (u_term == 2) {\n"
    "            col = draw_led(col, uv, vec2(0.813, 0.888), 0.0068, (u_leds_mask & 1) != 0, vec3(0.25, 1.00, 0.35));\n"
    "        }\n"
    "\n"
    "    } else if (u_term == 4) { /* ================= 1975 DEC VT52 ================= */\n"
    "        /* Sculptural 1970s cream wraparound case + dark charcoal-brown faceplate */\n"
    "        vec3 cream = vec3(0.87, 0.83, 0.75) - vec3(grain * 1.2);\n"
    "        cream *= 0.88 + 0.14 * sin(uv.x * 3.14159);\n"
    "        float d_face = rbox(uv - (sc_ctr + vec2(0.0, 0.015)), sc_hsz + vec2(0.050, 0.068), 0.060);\n"
    "        vec3 dark = vec3(0.13, 0.12, 0.115) - vec3(grain * 0.7);\n"
    "        /* Thick black rubber CRT gasket ring */\n"
    "        float gasket = smoothstep(0.0, 0.022, d_hole);\n"
    "        dark *= 0.38 + 0.68 * gasket;\n"
    "        col = mix(dark, cream, smoothstep(-0.003, 0.004, d_face));\n"
    "        if (abs(d_face) < 0.0035) col *= 0.45;\n"
    "        /* 1975 DEC VT52: no front LEDs on monitor */\n"
    "        if (uv.x > sc_max.x + 0.04 && uv.x < 0.94 && uv.y > 0.14 && uv.y < 0.84) {\n"
    "            col = vec3(0.18, 0.18, 0.18) - vec3(grain * 0.6);\n"
    "        }\n"
    "\n"
    "    } else if (u_term == 5) { /* ================= 1970 DEC VT05 ================= */\n"
    "        /* Retro-futuristic 1970 sculpted white fiberglass shell + dark charcoal inner bezel */\n"
    "        vec3 white = vec3(0.92, 0.92, 0.90) - vec3(grain * 0.5);\n"
    "        white *= 0.90 + 0.12 * sin(uv.x * 3.14159);\n"
    "        float d_shroud = rbox(uv - sc_ctr, sc_hsz + vec2(0.060, 0.058), 0.068);\n"
    "        vec3 charcoal = vec3(0.16, 0.17, 0.18) - vec3(grain * 0.6);\n"
    "        charcoal *= 0.48 + 0.58 * smoothstep(0.0, 0.026, d_hole);\n"
    "        col = mix(charcoal, white, smoothstep(-0.003, 0.004, d_shroud));\n"
    "        if (abs(d_shroud) < 0.004) col = vec3(0.28, 0.29, 0.30);\n"
    "    } else { /* ================= 1970 DEC LA30 DECwriter ================= */\n"
    "        /* White fiberglass top hood below paper-exit slot + brushed steel tear bar */\n"
    "        if (uv.y < sc_max.y - 0.004) {\n"
    "            col = vec3(0.02, 0.022, 0.026);\n"
    "        } else {\n"
    "            vec3 white = vec3(0.91, 0.91, 0.89) - vec3(grain * 0.4);\n"
    "            white *= 0.92 + 0.08 * sin(uv.x * 3.14159);\n"
    "            col = white;\n"
    "            /* Brushed steel tear-off bar right along paper exit */\n"
    "            if (uv.y < sc_max.y + 0.022 && uv.x > sc_min.x - 0.02 && uv.x < sc_max.x + 0.02) {\n"
    "                float sheen = 0.55 + 0.20 * sin((uv.y - sc_max.y) * 140.0);\n"
    "                col = vec3(sheen, sheen * 1.01, sheen * 1.03);\n"
    "            }\n"
    "            /* Dark charcoal recessed lower console strip */\n"
    "            if (uv.y > sc_max.y + 0.055 && uv.y < 0.96 && uv.x > 0.06 && uv.x < 0.94) {\n"
    "                col = vec3(0.15, 0.155, 0.165) - vec3(grain * 0.5);\n"
    "            }\n"
    "        }\n"
    "    }\n"
    "\n"
    "    o_col = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
    "}\n";

/* Pass 4: Alpha-blended crisp silkscreen overlay ('d i g i t a l' logo, model name, LED labels) */
static const char *k_fs_overlay =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float     u_alpha;\n"
    "void main() {\n"
    "    vec4 c = texture(u_tex, v_uv);\n"
    "    o_col = vec4(c.rgb, c.a * u_alpha);\n"
    "}\n";

/* Pass 4b: Live glowing hardware LEDs + VT-430 Knight Rider Larson Scanner & Buttons */
static const char *k_fs_leds =
    "#version 330 core\n"
    "in vec2 v_uv;\n"
    "out vec4 o_col;\n"
    "uniform int   u_term;\n"
    "uniform int   u_leds_mask;\n"
    "uniform float u_time;\n"
    "uniform float u_alpha;\n"
    "\n"
    "vec4 add_kitt_btn(vec4 acc, vec2 uv, vec2 pos, vec2 hsz, float level, vec3 col) {\n"
    "    vec2 d = abs(uv - pos);\n"
    "    vec2 q = d - hsz;\n"
    "    float dist = length(max(q, 0.0));\n"
    "    if (d.x < hsz.x + 0.0022 && d.y < hsz.y + 0.0022 && (d.x >= hsz.x || d.y >= hsz.y)) {\n"
    "        acc = mix(acc, vec4(0.12, 0.08, 0.18, 0.92), 0.85);\n"
    "    }\n"
    "    if (d.x < hsz.x && d.y < hsz.y) {\n"
    "        float grad = 0.72 + 0.38 * (1.0 - max(d.x / hsz.x, d.y / hsz.y));\n"
    "        vec3 c = mix(col * 0.14, col * grad + vec3(0.18) * pow(level, 2.0), level);\n"
    "        acc = vec4(c, 1.0);\n"
    "    }\n"
    "    if (level > 0.05) {\n"
    "        float glow = exp(-dist / 0.011) * 0.58 * level;\n"
    "        acc.rgb += col * glow;\n"
    "        acc.a = max(acc.a, clamp(glow * 1.45, 0.0, 1.0));\n"
    "    }\n"
    "    return acc;\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec2 uv = v_uv;\n"
    "    vec4 acc = vec4(0.0);\n"
    "    if (u_term == 0) { /* VT-430 Neonlights: 8-segment KITT Larson Scanner + 10 Knight Rider Buttons */\n"
    "        float scan_spd = ((u_leds_mask & 8) != 0) ? 5.8 : 2.9;\n"
    "        float scan_pos = 3.5 + 3.5 * sin(u_time * scan_spd);\n"
    "        vec3 scan_col = vec3(1.00, 0.14, 0.42);\n"
    "        for (int i = 0; i < 8; i++) {\n"
    "            float lvl = exp(-abs(float(i) - scan_pos) * 1.15);\n"
    "            float sx = 0.3715 + float(i) * 0.0216;\n"
    "            acc = add_kitt_btn(acc, uv, vec2(sx, 0.919), vec2(0.0089, 0.0155), lvl, scan_col);\n"
    "        }\n"
    "        /* 2x5 bank of live illuminated Knight Rider rectangular buttons */\n"
    "        vec2 bsz = vec2(0.0193, 0.0108);\n"
    "        float y_top = 0.905;\n"
    "        float y_bot = 0.933;\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.5860, y_top), bsz, ((u_leds_mask & 1)    != 0) ? 1.0 : 0.0, vec3(0.84, 0.32, 1.00)); /* PWR */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.6338, y_top), bsz, ((u_leds_mask & 2)    != 0) ? 1.0 : 0.0, vec3(0.22, 0.95, 1.00)); /* RUN */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.6816, y_top), bsz, ((u_leds_mask & 4)    != 0) ? 1.0 : 0.0, vec3(1.00, 0.25, 0.85)); /* SIO */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.7294, y_top), bsz, ((u_leds_mask & 8)    != 0) ? 1.0 : 0.0, vec3(1.00, 0.68, 0.12)); /* TRB */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.7772, y_top), bsz, ((u_leds_mask & 16)   != 0) ? 1.0 : 0.0, vec3(0.95, 0.40, 1.00)); /* CAP */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.5860, y_bot), bsz, ((u_leds_mask & 32)   != 0) ? 1.0 : 0.0, vec3(0.62, 0.38, 1.00)); /* SD0 */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.6338, y_bot), bsz, ((u_leds_mask & 64)   != 0) ? 1.0 : 0.0, vec3(0.62, 0.38, 1.00)); /* SD1 */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.6816, y_bot), bsz, ((u_leds_mask & 128)  != 0) ? 1.0 : 0.0, vec3(0.62, 0.38, 1.00)); /* SD2 */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.7294, y_bot), bsz, ((u_leds_mask & 256)  != 0) ? 1.0 : 0.0, vec3(1.00, 0.55, 0.15)); /* SD3 */\n"
    "        acc = add_kitt_btn(acc, uv, vec2(0.7772, y_bot), bsz, ((u_leds_mask & 1536) != 0) ? 1.0 : 0.0, vec3(1.00, 0.16, 0.32)); /* P1  */\n"
    "    } else if (u_term == 1) { /* VT100: authentic monitor has no front LEDs (LEDs were on keyboard) */\n"
    "    } else if (u_term == 2) { /* VT220: single authentic rectangular green PWR LED */\n"
    "        vec2 d = abs(uv - vec2(0.8130, 0.8875));\n"
    "        bool pwr = (u_leds_mask & 1) != 0;\n"
    "        vec3 on_col = vec3(0.22, 1.00, 0.38);\n"
    "        if (d.x < 0.0115 && d.y < 0.0046) {\n"
    "            float core = 0.78 + 0.32 * (1.0 - max(d.x / 0.0115, d.y / 0.0046));\n"
    "            acc = vec4(pwr ? (on_col * core) : (on_col * 0.15), 1.0);\n"
    "        } else if (pwr) {\n"
    "            float g = exp(-length(max(d - vec2(0.0115, 0.0046), 0.0)) / 0.011) * 0.55;\n"
    "            acc.rgb += on_col * g;\n"
    "            acc.a = max(acc.a, clamp(g * 1.4, 0.0, 1.0));\n"
    "        }\n"
    "    } else if (u_term == 3) { /* VT240 (VR201): authentic monitor has no front LEDs */\n"
    "    } else if (u_term == 4) { /* VT52: authentic 1975 DECscope has no front LEDs */\n"
    "    } else if (u_term == 7) { /* VTREK LCARS: live flashing Starfleet sidebar pills + header telemetry */\n"
    "        int bits[9] = int[9](1, 2, 4, 8, 32, 64, 128, 256, 1536);\n"
    "        for (int i = 0; i < 9; i++) {\n"
    "            bool active = (u_leds_mask & bits[i]) != 0;\n"
    "            float py = 0.1867 + float(i) * 0.0811;\n"
    "            vec2 d = abs(uv - vec2(0.0757, py));\n"
    "            if (active && d.x < 0.0646 && d.y < 0.0367) {\n"
    "                float pulse = (i == 3) ? (0.45 + 0.45 * sin(u_time * 8.0)) : 0.34;\n"
    "                vec3 hi = (i == 3) ? vec3(1.00, 0.20, 0.15) : (i == 2) ? vec3(0.75, 0.95, 1.00) : vec3(1.00, 0.96, 0.85);\n"
    "                /* Bright vertical status bar along left edge + soft pill flash */\n"
    "                float edge = (uv.x < 0.024) ? 0.85 : pulse * 0.55;\n"
    "                acc = vec4(hi, edge);\n"
    "            }\n"
    "        }\n"
    "        /* Gentle rhythmic Starfleet computer pulse in top LCARS segments */\n"
    "        if (uv.y > 0.018 && uv.y < 0.062) {\n"
    "            int seg = int(mod(floor(u_time * 1.4), 3.0));\n"
    "            float sx0 = (seg == 0) ? 0.263 : (seg == 1) ? 0.365 : 0.436;\n"
    "            float sx1 = (seg == 0) ? 0.360 : (seg == 1) ? 0.431 : 0.526;\n"
    "            if (uv.x > sx0 && uv.x < sx1) {\n"
    "                acc = vec4(1.00, 0.96, 0.88, 0.22 + 0.14 * sin(u_time * 4.4));\n"
    "            }\n"
    "        }\n"
    "    } else if (u_term == 8) { /* Commodore 1084S: authentic rectangular green POWER LED */\n"
    "        vec2 d = abs(uv - vec2(0.8707, 0.9234));\n"
    "        bool pwr = (u_leds_mask & 1) != 0;\n"
    "        vec3 on_col = vec3(0.20, 0.98, 0.34);\n"
    "        if (d.x < 0.0085 && d.y < 0.0042) {\n"
    "            float core = 0.78 + 0.32 * (1.0 - max(d.x / 0.0085, d.y / 0.0042));\n"
    "            acc = vec4(pwr ? (on_col * core) : (on_col * 0.18), 1.0);\n"
    "        } else if (pwr) {\n"
    "            float g = exp(-length(max(d - vec2(0.0085, 0.0042), 0.0)) / 0.011) * 0.55;\n"
    "            acc.rgb += on_col * g;\n"
    "            acc.a = max(acc.a, clamp(g * 1.4, 0.0, 1.0));\n"
    "        }\n"
    "    } else { /* VT05: authentic 1970 monitor has no front LEDs */\n"
    "    }\n"
    "    if (acc.a <= 0.002) discard;\n"
    "    acc = clamp(acc, 0.0, 1.0);\n"
    "    o_col = vec4(acc.rgb, acc.a * u_alpha);\n"
    "}\n";

static GLuint load_png_rgba_tex(const char *path, float *out_aspect) {
    if (out_aspect) *out_aspect = 4.0f / 3.0f;
    FILE *fp = fopen(path, "rb");
#ifdef RETROGLASS_DATADIR
    if (!fp) {
        char alt[512];
        snprintf(alt, sizeof(alt), "%s/%s", RETROGLASS_DATADIR, path);
        fp = fopen(alt, "rb");
    }
#endif
    if (!fp) return 0;

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) { fclose(fp); return 0; }
    png_infop info = png_create_info_struct(png);
    if (!info || setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, info ? &info : NULL, NULL);
        fclose(fp);
        return 0;
    }

    png_init_io(png, fp);
    png_read_info(png, info);

    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    int bit_depth = png_get_bit_depth(png, info);
    int color_type = png_get_color_type(png, info);

    if (bit_depth == 16) png_set_strip_16(png);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    uint8_t *pixels = malloc((size_t)w * (size_t)h * 4);
    png_bytep *rows = malloc((size_t)h * sizeof(png_bytep));
    if (!pixels || !rows) {
        free(pixels); free(rows);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return 0;
    }
    for (png_uint_32 y = 0; y < h; y++) rows[y] = pixels + (size_t)y * w * 4;
    png_read_image(png, rows);

    free(rows);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (out_aspect && h > 0) *out_aspect = (float)w / (float)h;
    free(pixels);
    return tex;
}

#define OV_W 1024
#define OV_H 768

static void ov_fill_rect(uint8_t *buf, int x0, int y0, int w, int h,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int y = y0; y < y0 + h; y++) {
        if (y < 0 || y >= OV_H) continue;
        for (int x = x0; x < x0 + w; x++) {
            if (x < 0 || x >= OV_W) continue;
            uint8_t *p = buf + (y * OV_W + x) * 4;
            p[0] = r; p[1] = g; p[2] = b; p[3] = a;
        }
    }
}

static void ov_draw_text(uint8_t *buf, int x0, int y0, int scale, const char *txt,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int cx = x0;
    for (const char *s = txt; *s; s++) {
        uint8_t glyph[16];
        font8x16_get_glyph((uint8_t)*s, glyph);
        for (int gy = 0; gy < 16; gy++) {
            uint8_t bits = glyph[gy];
            for (int gx = 0; gx < 8; gx++) {
                if (bits & (0x80u >> gx)) {
                    ov_fill_rect(buf, cx + gx * scale, y0 + gy * scale, scale, scale, r, g, b, a);
                }
            }
        }
        cx += 8 * scale;
    }
}

/* Draw authentic 7-box DEC 'd | i | g | i | t | a | l' logo */
static void ov_draw_dec_digital(uint8_t *buf, int x0, int y0, int box_w, int box_h, int gap,
                                uint8_t br, uint8_t bg, uint8_t bb,
                                uint8_t lr, uint8_t lg, uint8_t lb) {
    static const char dec[8] = "digital";
    for (int i = 0; i < 7; i++) {
        int bx = x0 + i * (box_w + gap);
        ov_fill_rect(buf, bx, y0, box_w, box_h, br, bg, bb, 255);
        int scale = (box_h >= 24) ? 2 : 1;
        int lx = bx + (box_w - 8 * scale) / 2;
        int ly = y0 + (box_h - 16 * scale) / 2;
        char ch[2] = { dec[i], 0 };
        ov_draw_text(buf, lx, ly, scale, ch, lr, lg, lb, 255);
    }
}

static GLuint build_bezel_overlay_tex(crt_term_t term) {
    uint8_t *buf = calloc((size_t)OV_W * OV_H * 4, 1);
    if (!buf) return 0;

    if (term == CRT_TERM_VT430) {
        /* Crisp dark etched labels overlaid on the 10 illuminated Knight Rider buttons */
        const char *top_lbl[5] = { "PWR", "RUN", "SIO", "TRB", "CAP" };
        const char *bot_lbl[5] = { "SD0", "SD1", "SD2", "SD3", "P1"  };
        const float y_top = 0.905f;
        const float y_bot = 0.933f;
        for (int i = 0; i < 5; i++) {
            float bx = 0.5860f + (float)i * 0.0478f;
            int tw1 = (int)strlen(top_lbl[i]) * 8;
            int tw2 = (int)strlen(bot_lbl[i]) * 8;
            ov_draw_text(buf, (int)(bx * OV_W) - tw1 / 2, (int)(y_top * OV_H) - 8, 1, top_lbl[i], 14, 6, 22, 235);
            ov_draw_text(buf, (int)(bx * OV_W) - tw2 / 2, (int)(y_bot * OV_H) - 8, 1, bot_lbl[i], 14, 6, 22, 235);
        }
    } else if (term == CRT_TERM_VT100) {
        ov_fill_rect(buf, 748, 444, 174, 34, 36, 35, 34, 255);
        ov_draw_dec_digital(buf, 756, 450, 12, 22, 2, 236, 232, 222, 34, 33, 32);
    } else if (term == CRT_TERM_VT220) {
        ov_draw_dec_digital(buf, 128, 676, 16, 24, 2, 52, 50, 48, 236, 234, 228);
        ov_draw_text(buf, 270, 675, 2, "VT220", 62, 60, 56, 255);
    } else if (term == CRT_TERM_VT240) {
        ov_draw_dec_digital(buf, 128, 676, 16, 24, 2, 52, 50, 48, 236, 234, 228);
        ov_draw_text(buf, 270, 675, 2, "VT240", 62, 60, 56, 255);
    } else if (term == CRT_TERM_VT52) {
        ov_draw_dec_digital(buf, 770, 500, 12, 20, 2, 236, 234, 228, 30, 30, 30);
        ov_draw_text(buf, 770, 526, 1, "decscope", 232, 230, 224, 255);
    } else if (term == CRT_TERM_VT05) {
        ov_draw_dec_digital(buf, 780, 560, 14, 22, 2, 232, 234, 238, 24, 26, 28);
    } else { /* LA30 DECwriter */
        ov_fill_rect(buf, 710, 646, 200, 44, 235, 235, 232, 255);
        ov_fill_rect(buf, 714, 650, 192, 36, 36, 38, 40, 255);
        ov_draw_text(buf, 738, 652, 2, "decwriter", 236, 236, 232, 255);
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, OV_W, OV_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    free(buf);
    return tex;
}

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "GL shader error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program(const char *vs_src, const char *fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "GL link error: %s\n", log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

static void wb_fill_rect(uint8_t *buf, int W, int H, int x0, int y0, int w, int h,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int y = y0; y < y0 + h; y++) {
        if (y < 0 || y >= H) continue;
        for (int x = x0; x < x0 + w; x++) {
            if (x < 0 || x >= W) continue;
            uint8_t *p = buf + ((size_t)y * (size_t)W + (size_t)x) * 4;
            p[0] = r; p[1] = g; p[2] = b; p[3] = a;
        }
    }
}

static void wb_draw_topaz_text(uint8_t *buf, int W, int H, int x0, int y0, int scale, const char *s,
                               uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; s[i]; i++) {
        uint8_t ch = (uint8_t)s[i];
        if (ch < 0x20 || ch > 0x7F) continue;
        uint8_t glyph[16];
        font8x16_get_amiga_glyph(ch, glyph);
        for (int gy = 0; gy < 16; gy++) {
            uint8_t bits = glyph[gy];
            for (int gx = 0; gx < 8; gx++) {
                if (bits & (0x80u >> gx)) {
                    wb_fill_rect(buf, W, H, x0 + (i * 8 + gx) * scale, y0 + gy * scale, scale, scale, r, g, b, 255);
                }
            }
        }
    }
}

/* Build 2x supersampled (1280x960) mipmapped Amiga Workbench 1.3 full-screen AmigaShell chrome
 * so curved title-bar stripes and gadgets stay razor-sharp with zero moire at every zoom scale. */
static GLuint build_amiga_chrome_tex(void) {
    const int S = 2;
    const int W = 640 * S, H = 480 * S;
    uint8_t *buf = calloc((size_t)W * (size_t)H * 4, 1);
    if (!buf) return 0;

    /* Exact Workbench 1.3 colors */
    const uint8_t br = 0,   bg = 85,  bb = 170; /* #0055AA Workbench Blue */
    const uint8_t wr = 255, wg = 255, wb = 255; /* #FFFFFF White */
    const uint8_t kr = 0,   kg = 0,   kb = 0;   /* #000000 Black */

    /* 1. White title bar background (y = 0..23 logical) */
    wb_fill_rect(buf, W, H, 0, 0, W, 24 * S, wr, wg, wb, 255);

    /* 2. "AmigaShell" title text in Topaz 8 (blue on white) */
    wb_draw_topaz_text(buf, W, H, 6 * S, 4 * S, S, "AmigaShell", br, bg, bb);

    /* 3. Classic twin horizontal Workbench 1.3 blue drag stripes */
    wb_fill_rect(buf, W, H, 92 * S, 6 * S,  490 * S, 4 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, 92 * S, 14 * S, 490 * S, 4 * S, br, bg, bb, 255);

    /* 4. Right-side decorative Depth Gadgets (Back + Front) matching Workbench 1.3 */
    wb_fill_rect(buf, W, H, 584 * S, 0, 2 * S, 24 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, 610 * S, 0, 2 * S, 24 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, 636 * S, 0, 4 * S, 24 * S, wr, wg, wb, 255);

    /* Back gadget */
    wb_fill_rect(buf, W, H, 588 * S, 3 * S, 12 * S, 10 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, 590 * S, 5 * S,  8 * S,  6 * S, wr, wg, wb, 255);
    wb_fill_rect(buf, W, H, 594 * S, 9 * S, 13 * S, 12 * S, kr, kg, kb, 255);

    /* Front gadget */
    wb_fill_rect(buf, W, H, 614 * S, 3 * S, 12 * S, 10 * S, kr, kg, kb, 255);
    wb_fill_rect(buf, W, H, 619 * S, 8 * S, 14 * S, 13 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, 621 * S, 10 * S, 10 * S, 9 * S, wr, wg, wb, 255);

    /* 5. Crisp white outer window frame (left, right, bottom) */
    wb_fill_rect(buf, W, H, 0, 24 * S, 4 * S, (480 - 24) * S, wr, wg, wb, 255);
    wb_fill_rect(buf, W, H, (640 - 4) * S, 24 * S, 4 * S, (480 - 24) * S, wr, wg, wb, 255);
    wb_fill_rect(buf, W, H, 0, (480 - 4) * S, W, 4 * S, wr, wg, wb, 255);

    /* 6. Bottom-right decorative Resize Gadget */
    wb_fill_rect(buf, W, H, (640 - 20) * S, (480 - 20) * S, 20 * S, 20 * S, wr, wg, wb, 255);
    wb_fill_rect(buf, W, H, (640 - 18) * S, (480 - 18) * S,  9 * S,  9 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, (640 - 16) * S, (480 - 16) * S,  5 * S,  5 * S, wr, wg, wb, 255);
    wb_fill_rect(buf, W, H, (640 - 14) * S, (480 - 14) * S, 11 * S, 11 * S, br, bg, bb, 255);
    wb_fill_rect(buf, W, H, (640 - 12) * S, (480 - 12) * S,  7 * S,  7 * S, wr, wg, wb, 255);

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    glGenerateMipmap(GL_TEXTURE_2D);
    free(buf);
    return tex;
}

const char *crt_term_name(crt_term_t t) {
    switch (t) {
    case CRT_TERM_VT430:  return "VT-430 (Neon Violet)";
    case CRT_TERM_VT100:  return "DEC VT100 (P4 Blue-White)";
    case CRT_TERM_VT220:  return "DEC VT220 (P31 Green)";
    case CRT_TERM_VT240:  return "DEC VT240 (P3 Amber)";
    case CRT_TERM_VT52:   return "DEC VT52 (P4 White 7x7)";
    case CRT_TERM_VT05:   return "DEC VT05 (P4 Cyan-White 5x7)";
    case CRT_TERM_LA30:   return "DEC LA30 DECwriter (Greenbar Paper)";
    case CRT_TERM_VTREK:  return "VTREK (Starfleet LCARS)";
    case CRT_TERM_AMIGA:  return "Commodore 1084S (Workbench 1.3 Topaz 8)";
    default:              return "VT-430";
    }
}

font_style_t crt_term_font_style(crt_term_t t) {
    switch (t) {
    case CRT_TERM_VT430:  return FONT_STYLE_VT430;
    case CRT_TERM_VT100:  return FONT_STYLE_VT100;
    case CRT_TERM_VT220:
    case CRT_TERM_VT240:  return FONT_STYLE_VT220;
    case CRT_TERM_VT52:   return FONT_STYLE_VT52;
    case CRT_TERM_VT05:   return FONT_STYLE_VT05;
    case CRT_TERM_LA30:   return FONT_STYLE_LA30;
    case CRT_TERM_VTREK:  return FONT_STYLE_VT430;
    case CRT_TERM_AMIGA:  return FONT_STYLE_AMIGA;
    default:              return FONT_STYLE_VT430;
    }
}

bool crt_parse_term(const char *s, crt_term_t *out) {
    if (!s || !out) return false;
    if (!strcmp(s, "vt430") || !strcmp(s, "vt-430"))    { *out = CRT_TERM_VT430;  return true; }
    if (!strcmp(s, "vt100") || !strcmp(s, "vt-100"))    { *out = CRT_TERM_VT100;  return true; }
    if (!strcmp(s, "vt220") || !strcmp(s, "vt-220"))    { *out = CRT_TERM_VT220;  return true; }
    if (!strcmp(s, "vt240") || !strcmp(s, "vt-240"))    { *out = CRT_TERM_VT240;  return true; }
    if (!strcmp(s, "vt52")  || !strcmp(s, "vt-52"))     { *out = CRT_TERM_VT52;   return true; }
    if (!strcmp(s, "vt05")  || !strcmp(s, "vt-05"))     { *out = CRT_TERM_VT05;   return true; }
    if (!strcmp(s, "la30")  || !strcmp(s, "la-30") || !strcmp(s, "decwriter")) { *out = CRT_TERM_LA30; return true; }
    if (!strcmp(s, "vtrek") || !strcmp(s, "lcars") || !strcmp(s, "trek"))      { *out = CRT_TERM_VTREK; return true; }
    if (!strcmp(s, "amiga") || !strcmp(s, "1084s") || !strcmp(s, "wb13"))      { *out = CRT_TERM_AMIGA; return true; }
    return false;
}

bool crt_gl_init(crt_gl_t *crt, int tex_w, int tex_h, crt_term_t term) {
    memset(crt, 0, sizeof(*crt));
    crt->tex_w = tex_w;
    crt->tex_h = tex_h;
    crt->term = term;
    crt->bezel_enabled = true;
    crt->crt_enabled = true;
    if (term == CRT_TERM_VT52) {
        crt->win_w = 1280;
        crt->win_h = 674;
    } else if (term == CRT_TERM_VT05) {
        crt->win_w = 1204;
        crt->win_h = 768;
    } else if (term == CRT_TERM_VT100) {
        crt->win_w = 1152;
        crt->win_h = 768;
    } else if (term == CRT_TERM_VT220 || term == CRT_TERM_VT240) {
        crt->win_w = 894;
        crt->win_h = 768;
    } else if (term == CRT_TERM_VT430) {
        crt->win_w = 1110;
        crt->win_h = 768;
    } else if (term == CRT_TERM_VTREK) {
        crt->win_w = 1228;
        crt->win_h = 768;
    } else if (term == CRT_TERM_AMIGA) {
        crt->win_w = 854;
        crt->win_h = 768;
    } else {
        crt->win_w = 1024;
        crt->win_h = 768;
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    crt->win = SDL_CreateWindow(
        "RetroGlass",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        crt->win_w, crt->win_h,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!crt->win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }

    crt->gl_ctx = SDL_GL_CreateContext(crt->win);
    if (!crt->gl_ctx) {
        fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_SetSwapInterval(1);

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        fprintf(stderr, "glewInit failed\n");
        return false;
    }

    glGenVertexArrays(1, &crt->vao);
    glBindVertexArray(crt->vao);

    crt->prog_burn    = link_program(k_vs_quad, k_fs_burn);
    crt->prog_crt     = link_program(k_vs_quad, k_fs_crt);
    crt->prog_paper   = link_program(k_vs_quad, k_fs_paper);
    crt->prog_bezel   = link_program(k_vs_quad, k_fs_bezel);
    crt->prog_overlay = link_program(k_vs_quad, k_fs_overlay);
    crt->prog_leds    = link_program(k_vs_quad, k_fs_leds);
    if (!crt->prog_burn || !crt->prog_crt || !crt->prog_paper || !crt->prog_bezel || !crt->prog_overlay || !crt->prog_leds) {
        return false;
    }

    static const char *k_bezel_files[CRT_TERM_COUNT] = {
        "assets/bezels/vt430.png",
        "assets/bezels/vt100.png",
        "assets/bezels/vt220.png",
        "assets/bezels/vt240.png",
        "assets/bezels/vt52.png",
        "assets/bezels/vt05.png",
        "assets/bezels/la30.png",
        "assets/bezels/vtrek.png",
        "assets/bezels/c1084s.png",
    };
    for (int t = 0; t < CRT_TERM_COUNT; t++) {
        crt->bezel_png_tex[t] = load_png_rgba_tex(k_bezel_files[t], &crt->bezel_aspect[t]);
        crt->label_tex[t] = build_bezel_overlay_tex((crt_term_t)t);
    }
    crt->amiga_chrome_tex = build_amiga_chrome_tex();

    glGenTextures(1, &crt->term_tex);
    glBindTexture(GL_TEXTURE_2D, crt->term_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex_w, tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(2, crt->burn_fbo);
    glGenTextures(2, crt->burn_tex);
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, crt->burn_tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex_w, tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

        glBindFramebuffer(GL_FRAMEBUFFER, crt->burn_fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, crt->burn_tex[i], 0);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    SDL_GL_GetDrawableSize(crt->win, &crt->win_w, &crt->win_h);
    crt->auto_zoom = false;
    crt->auto_zoom_timeout = 3.0f;
    crt->auto_zoom_idle = 0.0f;
    return true;
}

void crt_gl_destroy(crt_gl_t *crt) {
    if (crt->prog_burn)    glDeleteProgram(crt->prog_burn);
    if (crt->prog_crt)     glDeleteProgram(crt->prog_crt);
    if (crt->prog_paper)   glDeleteProgram(crt->prog_paper);
    if (crt->prog_bezel)   glDeleteProgram(crt->prog_bezel);
    if (crt->prog_overlay) glDeleteProgram(crt->prog_overlay);
    if (crt->prog_leds)    glDeleteProgram(crt->prog_leds);
    if (crt->term_tex)     glDeleteTextures(1, &crt->term_tex);
    glDeleteTextures(CRT_TERM_COUNT, crt->label_tex);
    glDeleteTextures(CRT_TERM_COUNT, crt->bezel_png_tex);
    if (crt->amiga_chrome_tex) glDeleteTextures(1, &crt->amiga_chrome_tex);
    glDeleteTextures(2, crt->burn_tex);
    glDeleteFramebuffers(2, crt->burn_fbo);
    if (crt->vao) glDeleteVertexArrays(1, &crt->vao);
    if (crt->gl_ctx) SDL_GL_DeleteContext(crt->gl_ctx);
    if (crt->win) SDL_DestroyWindow(crt->win);
    SDL_Quit();
}

void crt_gl_resize(crt_gl_t *crt, int win_w, int win_h) {
    if (win_w > 0 && win_h > 0) {
        crt->win_w = win_w;
        crt->win_h = win_h;
    }
}

void crt_gl_toggle_fullscreen(crt_gl_t *crt) {
    crt->fullscreen = !crt->fullscreen;
    SDL_SetWindowFullscreen(crt->win, crt->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_GL_GetDrawableSize(crt->win, &crt->win_w, &crt->win_h);
}

void crt_gl_toggle_zoom(crt_gl_t *crt) {
    crt->zoom_target = !crt->zoom_target;
    crt->auto_zoom_idle = 0.0f;
}

void crt_gl_notify_activity(crt_gl_t *crt) {
    if (!crt || !crt->auto_zoom) return;
    crt->auto_zoom_idle = 0.0f;
    crt->zoom_target = true;
}

void crt_gl_upload_frame(crt_gl_t *crt, const uint8_t *rgba) {
    glBindTexture(GL_TEXTURE_2D, crt->term_tex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, crt->tex_w, crt->tex_h,
                    GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

void crt_gl_render(crt_gl_t *crt, float dt, const crt_leds_t *leds) {
    crt->time_sec += dt;
    SDL_GL_GetDrawableSize(crt->win, &crt->win_w, &crt->win_h);
    glBindVertexArray(crt->vao);

    /* Pass 1: Phosphor persistence decay (tuned per phosphor P31 / P4 / P3) */
    int prev_i = crt->burn_idx;
    int next_i = 1 - prev_i;
    glBindFramebuffer(GL_FRAMEBUFFER, crt->burn_fbo[next_i]);
    glViewport(0, 0, crt->tex_w, crt->tex_h);
    glUseProgram(crt->prog_burn);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, crt->term_tex);
    glUniform1i(glGetUniformLocation(crt->prog_burn, "u_curr"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, crt->burn_tex[prev_i]);
    glUniform1i(glGetUniformLocation(crt->prog_burn, "u_prev"), 1);
    float decay = 0.0f;
    if (crt->crt_enabled && crt->term != CRT_TERM_LA30) {
        if (crt->term == CRT_TERM_VT05) decay = 0.78f;
        else if (crt->term == CRT_TERM_VT240) decay = 0.76f;
        else if (crt->term == CRT_TERM_VT220 || crt->term == CRT_TERM_VT430) decay = 0.73f;
        else decay = 0.68f; /* P4 phosphor */
    }
    glUniform1f(glGetUniformLocation(crt->prog_burn, "u_decay"), decay);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    crt->burn_idx = next_i;

    /* Compute CRT screen rect inside bezel (exact measured cutout for PNG bezels, or procedural fallback) */
    bool use_png = crt->bezel_enabled && (crt->bezel_png_tex[crt->term] != 0);
    float x0 = 0.0f, y0 = 0.0f, x1 = 1.0f, y1 = 1.0f;
    if (use_png) {
        switch (crt->term) {
        case CRT_TERM_VT430:  x0 = 0.2083f; y0 = 0.1483f; x1 = 0.7909f; y1 = 0.7817f; break;
        case CRT_TERM_VT100:  x0 = 0.1122f; y0 = 0.1662f; x1 = 0.6489f; y1 = 0.7704f; break;
        case CRT_TERM_VT220:  x0 = 0.1085f; y0 = 0.1184f; x1 = 0.8905f; y1 = 0.8038f; break;
        case CRT_TERM_VT240:  x0 = 0.1195f; y0 = 0.1473f; x1 = 0.8805f; y1 = 0.8138f; break;
        case CRT_TERM_VT52:   x0 = 0.1026f; y0 = 0.1462f; x1 = 0.5740f; y1 = 0.8171f; break;
        case CRT_TERM_VT05:   x0 = 0.1899f; y0 = 0.1440f; x1 = 0.7456f; y1 = 0.8027f; break;
        case CRT_TERM_LA30:   x0 = 0.0933f; y0 = 0.0000f; x1 = 0.9067f; y1 = 0.6882f; break;
        case CRT_TERM_VTREK:  x0 = 0.1583f; y0 = 0.0867f; x1 = 0.9806f; y1 = 0.9200f; break;
        case CRT_TERM_AMIGA:  x0 = 0.1092f; y0 = 0.1304f; x1 = 0.8897f; y1 = 0.8123f; break;
        default: break;
        }
    } else if (crt->bezel_enabled) {
        switch (crt->term) {
        case CRT_TERM_VT430:  x0 = 0.090f; x1 = 0.910f; y0 = 0.090f; y1 = 0.835f; break;
        case CRT_TERM_VT100:  x0 = 0.114f; x1 = 0.648f; y0 = 0.228f; y1 = 0.766f; break;
        case CRT_TERM_VT220:
        case CRT_TERM_VT240:  x0 = 0.070f; x1 = 0.930f; y0 = 0.068f; y1 = 0.855f; break;
        case CRT_TERM_VT52:   x0 = 0.103f; x1 = 0.574f; y0 = 0.146f; y1 = 0.817f; break;
        case CRT_TERM_VT05:   x0 = 0.190f; x1 = 0.746f; y0 = 0.144f; y1 = 0.803f; break;
        case CRT_TERM_LA30:   x0 = 0.095f; x1 = 0.905f; y0 = 0.000f; y1 = 0.745f; break;
        default: break;
        }
    }

    /* Auto-zoom idle timeout: return smoothly to full bezel when user stops typing */
    if (crt->auto_zoom && crt->zoom_target) {
        crt->auto_zoom_idle += dt;
        if (crt->auto_zoom_idle >= crt->auto_zoom_timeout) {
            crt->zoom_target = false;
        }
    }

    /* Animate smooth zoom-in / zoom-out (Shift+F11 / -a --auto) over ~0.45 seconds */
    float z_goal = crt->zoom_target ? 1.0f : 0.0f;
    float z_step = dt / 0.45f;
    if (crt->zoom_t < z_goal) {
        crt->zoom_t += z_step;
        if (crt->zoom_t > z_goal) crt->zoom_t = z_goal;
    } else if (crt->zoom_t > z_goal) {
        crt->zoom_t -= z_step;
        if (crt->zoom_t < z_goal) crt->zoom_t = z_goal;
    }
    float zt = crt->zoom_t * crt->zoom_t * (3.0f - 2.0f * crt->zoom_t);

    /* Unzoomed presentation box locked to the bezel's native aspect ratio */
    float aspect = use_png ? crt->bezel_aspect[crt->term] : (4.0f / 3.0f);
    int box_w = crt->win_w;
    int box_h = crt->win_h;
    if ((float)box_w > (float)box_h * aspect) {
        box_w = (int)((float)box_h * aspect + 0.5f);
    } else {
        box_h = (int)((float)box_w / aspect + 0.5f);
    }
    int box_x = (crt->win_w - box_w) / 2;
    int box_y = (crt->win_h - box_h) / 2;

    float vp0_x = (float)box_x + x0 * (float)box_w;
    float vp0_y = (float)box_y + (1.0f - y1) * (float)box_h;
    float vp0_w = (x1 - x0) * (float)box_w;
    float vp0_h = (y1 - y0) * (float)box_h;

    /* Zoomed-in target: full-window 4:3 CRT tube centered */
    int z1_w = crt->win_w;
    int z1_h = crt->win_h;
    if (z1_w * 3 > z1_h * 4) {
        z1_w = (z1_h * 4) / 3;
    } else {
        z1_h = (z1_w * 3) / 4;
    }
    float vp1_x = (float)((crt->win_w - z1_w) / 2);
    float vp1_y = (float)((crt->win_h - z1_h) / 2);
    float vp1_w = (float)z1_w;
    float vp1_h = (float)z1_h;

    /* Interpolate CRT tube rect & keep bezel locked to its exact edges while zooming */
    float fvp_x = vp0_x + (vp1_x - vp0_x) * zt;
    float fvp_y = vp0_y + (vp1_y - vp0_y) * zt;
    float fvp_w = vp0_w + (vp1_w - vp0_w) * zt;
    float fvp_h = vp0_h + (vp1_h - vp0_h) * zt;

    int vp_x = (int)(fvp_x + 0.5f);
    int vp_y = (int)(fvp_y + 0.5f);
    int vp_w = (int)(fvp_w + 0.5f);
    int vp_h = (int)(fvp_h + 0.5f);

    float span_x = (x1 - x0) > 0.01f ? (x1 - x0) : 1.0f;
    float span_y = (y1 - y0) > 0.01f ? (y1 - y0) : 1.0f;
    float fb_w = fvp_w / span_x;
    float fb_h = fvp_h / span_y;
    int b_x = (int)(fvp_x - x0 * fb_w + 0.5f);
    int b_y = (int)(fvp_y - (1.0f - y1) * fb_h + 0.5f);
    int b_w = (int)(fb_w + 0.5f);
    int b_h = (int)(fb_h + 0.5f);

    /* Fade bezel out smoothly during final 35% of zoom so 16:9 pillarboxes stay pure black */
    float bezel_alpha = 1.0f;
    if (zt > 0.65f) {
        float u = (zt - 0.65f) / 0.35f;
        if (u > 1.0f) u = 1.0f;
        bezel_alpha = 1.0f - (u * u * (3.0f - 2.0f * u));
    }

    /* Pass 2: Clear full window to pure black (pillarboxes) & render CRT screen */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, crt->win_w, crt->win_h);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glViewport(vp_x, vp_y, vp_w, vp_h);
    if (crt->term == CRT_TERM_LA30) {
        /* Smooth mechanical print-head carriage tracking */
        float alpha = dt * 22.0f;
        if (alpha > 1.0f) alpha = 1.0f;
        crt->head_col_smooth += (crt->head_col - crt->head_col_smooth) * alpha;

        glUseProgram(crt->prog_paper);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, crt->term_tex);
        glUniform1i(glGetUniformLocation(crt->prog_paper, "u_tex"), 0);
        glUniform1f(glGetUniformLocation(crt->prog_paper, "u_rows"), (float)(crt->term_rows > 0 ? crt->term_rows : 24));
        glUniform1f(glGetUniformLocation(crt->prog_paper, "u_paper_line"), crt->paper_line);
        glUniform1f(glGetUniformLocation(crt->prog_paper, "u_head_col"), crt->head_col_smooth);
        glUniform1i(glGetUniformLocation(crt->prog_paper, "u_head_vis"), crt->head_visible ? 1 : 0);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    } else {
        glUseProgram(crt->prog_crt);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, crt->burn_tex[next_i]);
        glUniform1i(glGetUniformLocation(crt->prog_crt, "u_tex"), 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, crt->amiga_chrome_tex);
        glUniform1i(glGetUniformLocation(crt->prog_crt, "u_chrome"), 1);
        glActiveTexture(GL_TEXTURE0);
        glUniform2f(glGetUniformLocation(crt->prog_crt, "u_tex_size"), (float)crt->tex_w, (float)crt->tex_h);
        glUniform1f(glGetUniformLocation(crt->prog_crt, "u_time"), crt->time_sec);
        glUniform1i(glGetUniformLocation(crt->prog_crt, "u_term"), (int)crt->term);
        glUniform1i(glGetUniformLocation(crt->prog_crt, "u_color_ov"), crt->color_override ? 1 : 0);
        glUniform1i(glGetUniformLocation(crt->prog_crt, "u_crt_on"), crt->crt_enabled ? 1 : 0);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    /* Pass 3 & 4: Render Photorealistic PNG Bezel + Live LEDs (fades out when zoomed in) */
    if (crt->bezel_enabled && bezel_alpha > 0.005f) {
        int mask = 0;
        if (leds) {
            if (leds->power_on)  mask |= (1 << 0);
            if (leds->online)    mask |= (1 << 1);
            if (leds->uart_act)  mask |= (1 << 2);
            if (leds->turbo)     mask |= (1 << 3);
            if (leds->caps_lock) mask |= (1 << 4);
            for (int i = 0; i < 4; i++) if (leds->sd_act[i]) mask |= (1 << (5 + i));
            if (leds->p1_red)    mask |= (1 << 9);
            if (leds->p1_green)  mask |= (1 << 10);
        }

        glViewport(b_x, b_y, b_w, b_h);
        if (use_png) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(crt->prog_overlay);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, crt->bezel_png_tex[crt->term]);
            glUniform1i(glGetUniformLocation(crt->prog_overlay, "u_tex"), 0);
            glUniform1f(glGetUniformLocation(crt->prog_overlay, "u_alpha"), bezel_alpha);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            glUseProgram(crt->prog_leds);
            glUniform1i(glGetUniformLocation(crt->prog_leds, "u_term"), (int)crt->term);
            glUniform1i(glGetUniformLocation(crt->prog_leds, "u_leds_mask"), mask);
            glUniform1f(glGetUniformLocation(crt->prog_leds, "u_time"), crt->time_sec);
            glUniform1f(glGetUniformLocation(crt->prog_leds, "u_alpha"), bezel_alpha);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            if (crt->term == CRT_TERM_VT430 && crt->label_tex[CRT_TERM_VT430]) {
                glUseProgram(crt->prog_overlay);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, crt->label_tex[CRT_TERM_VT430]);
                glUniform1i(glGetUniformLocation(crt->prog_overlay, "u_tex"), 0);
                glUniform1f(glGetUniformLocation(crt->prog_overlay, "u_alpha"), bezel_alpha);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            }
            glDisable(GL_BLEND);
        } else {
            glUseProgram(crt->prog_bezel);
            glUniform1i(glGetUniformLocation(crt->prog_bezel, "u_term"), (int)crt->term);
            glUniform4f(glGetUniformLocation(crt->prog_bezel, "u_screen_rect"), x0, y0, x1, y1);
            glUniform1i(glGetUniformLocation(crt->prog_bezel, "u_leds_mask"), mask);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(crt->prog_overlay);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, crt->label_tex[crt->term]);
            glUniform1i(glGetUniformLocation(crt->prog_overlay, "u_tex"), 0);
            glUniform1f(glGetUniformLocation(crt->prog_overlay, "u_alpha"), bezel_alpha);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glDisable(GL_BLEND);
        }
    }

    SDL_GL_SwapWindow(crt->win);
}
