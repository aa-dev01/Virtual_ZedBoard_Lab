#include "bench/3d/gl_renderer.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/gl3_procs.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/silkscreen.hpp"
#include "bench/3d/vga_texture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {
namespace {

static_assert(std::is_standard_layout_v<Vertex>, "Vertex must be standard-layout for offsetof");

// ============================================================================
// Shaders (OpenGL 3.3 Core)
// ============================================================================

constexpr const char* kShadowVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec3 a_pos;
uniform mat4 u_light_vp, u_model;
void main() { gl_Position = u_light_vp * u_model * vec4(a_pos, 1.0); }
)GLSL";

constexpr const char* kShadowFragSrc = R"GLSL(#version 330 core
void main() {}
)GLSL";

constexpr const char* kSceneVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec3 a_color;
layout(location = 4) in float a_roughness;
layout(location = 5) in float a_metallic;
layout(location = 6) in uint a_part_id;
uniform mat4 u_model, u_view_proj;
out vec3 v_world_pos, v_world_norm, v_color;
out vec2 v_uv;
out float v_roughness, v_metallic;
flat out uint v_part_id;
void main() {
    vec4 wp = u_model * vec4(a_pos, 1.0);
    v_world_pos = wp.xyz;
    v_world_norm = normalize(transpose(inverse(mat3(u_model))) * a_normal);
    v_uv = a_uv; v_color = a_color; v_roughness = a_roughness; v_metallic = a_metallic; v_part_id = a_part_id;
    gl_Position = u_view_proj * wp;
}
)GLSL";

constexpr const char* kSceneFragSrc = R"GLSL(#version 330 core
in vec3 v_world_pos, v_world_norm, v_color;
in vec2 v_uv;
in float v_roughness, v_metallic;
flat in uint v_part_id;
uniform int u_draw_mode, u_oled_on, u_oled_inv, u_oled_entire, u_is_light_theme, u_lighting_rig;
uniform float u_oled_contrast, u_shadow_texel_mm, u_shadow_inv_res, u_top_blend;
uniform vec3 u_camera_pos, u_key_light_dir, u_oled_center, u_oled_spill_color, u_bg_edge, u_bg_center;
uniform vec3 u_led_pos[12];
uniform vec4 u_led_color_int[12], u_led_lens_emit;
uniform mat4 u_light_vp;
uniform sampler2D u_albedo_ao, u_mat_norm, u_oled_tex, u_brdf_lut;
uniform sampler2DShadow u_shadow_map;
layout(location = 0) out vec4 frag_color;
layout(location = 1) out uint frag_part_id;

const float PI = 3.14159265359;
const vec2 kPoisson9[9] = vec2[9](
    vec2(0.0, 0.0), vec2(-0.6134, 0.6175), vec2(0.7519, 0.4533), vec2(-0.8411, -0.3210), vec2(0.1700, -0.8877),
    vec2(0.9267, -0.2412), vec2(-0.2738, -0.7812), vec2(-0.1846, 0.9032), vec2(0.4421, 0.7618));

float ign(vec2 px) { return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715)))); }

float sample_shadow_pcf(vec3 wp, vec3 N, vec3 L, float radius_texels) {
    float ndl = max(dot(N, L), 0.0);
    vec3 bp = wp + N * ((1.45 - 0.70 * ndl) * u_shadow_texel_mm) + L * (0.42 * u_shadow_texel_mm);
    vec4 lp = u_light_vp * vec4(bp, 1.0);
    vec3 proj = (lp.xyz / lp.w) * 0.5 + 0.5;
    if (proj.x <= 0.0 || proj.x >= 1.0 || proj.y <= 0.0 || proj.y >= 1.0 || proj.z >= 1.0) return 1.0;
    float ang = ign(gl_FragCoord.xy) * 6.2831853;
    mat2 rot = mat2(cos(ang), -sin(ang), sin(ang), cos(ang));
    float rad = radius_texels * u_shadow_inv_res, sum = 0.0;
    for (int i = 0; i < 9; ++i) sum += texture(u_shadow_map, vec3(proj.xy + (rot * kPoisson9[i]) * rad, proj.z));
    return sum / 9.0;
}

float D_GGX(float nh, float a) { float a2 = a * a, d = (nh * a2 - nh) * nh + 1.0; return a2 / max(PI * d * d, 1e-7); }
float V_SmithGGX(float nv, float nl, float a) {
    float a2 = a * a;
    return 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-5);
}
vec3 F_Schlick(float c, vec3 F0) { float t = clamp(1.0 - c, 0.0, 1.0), t2 = t * t; return F0 + (1.0 - F0) * (t2 * t2 * t); }
float F_Schlick_s(float c, float F0) { float t = clamp(1.0 - c, 0.0, 1.0), t2 = t * t; return F0 + (1.0 - F0) * (t2 * t2 * t); }

float softbox_rect(vec3 dir, vec3 ax, float hw1, float hw2, float rough) {
    float dz = dot(dir, ax);
    if (dz <= -0.25) return 0.0;
    vec3 t1 = normalize(cross(vec3(0.0, 1.0, 0.0), ax)), t2 = cross(ax, t1);
    vec2 p = vec2(dot(dir, t1), dot(dir, t2)) / max(dz, 0.16);
    float r2 = rough * rough, f = mix(0.05, 1.30, r2);
    float mx = 1.0 - smoothstep(hw1 - f * 0.20, hw1 + f, abs(p.x));
    float my = 1.0 - smoothstep(hw2 - f * 0.20, hw2 + f, abs(p.y));
    return mx * my * smoothstep(-0.12, 0.24, dz) * mix(1.0, 0.30, r2);
}

vec3 eval_studio_env(vec3 dir, float rough, int rig, int is_light) {
    float r2 = rough * rough;
    vec3 ceil_c = (is_light != 0) ? vec3(0.38, 0.38, 0.39) : vec3(0.24, 0.28, 0.34);
    vec3 horz_c = (is_light != 0) ? vec3(0.09, 0.095, 0.105) : vec3(0.045, 0.053, 0.066);
    vec3 gnd_c  = (is_light != 0) ? vec3(0.32, 0.305, 0.285) : vec3(0.12, 0.135, 0.155);
    float ds = (rig == 2) ? 0.24 : ((rig == 1) ? 0.64 : 1.0);
    float bs = (rig == 2) ? 0.36 : ((rig == 1) ? 1.45 : 1.0);
    float rs = (rig == 2) ? 0.92 : ((rig == 1) ? 1.62 : 1.0);
    float nw = mix(0.22, 0.55, r2);
    vec3 dome = mix(horz_c, ceil_c, smoothstep(0.02, nw + 0.35, dir.y));
    dome = mix(dome, gnd_c, 1.0 - smoothstep(-(nw + 0.25), -0.02, dir.y));
    vec3 env = dome * ds;
    env += ((is_light != 0) ? vec3(2.25, 2.20, 2.10) : vec3(2.10, 2.04, 1.94)) * softbox_rect(dir, normalize(vec3(-0.62, 0.74, -0.26)), 0.36, 0.26, rough) * bs;
    env += vec3(3.15, 2.96, 2.66) * softbox_rect(dir, normalize(vec3(-0.76, 0.50, 0.41)), 0.17, 0.54, rough) * bs * mix(1.0, 0.35, u_top_blend);
    env += vec3(1.85, 2.22, 2.90) * softbox_rect(dir, normalize(vec3(0.75, 0.46, -0.47)), 0.16, 0.52, rough) * rs;
    env += vec3(0.85, 0.90, 0.98) * softbox_rect(dir, normalize(vec3(0.28, 0.66, -0.70)), 0.28, 0.16, rough) * bs;
    env += vec3(1.05, 1.08, 1.15) * softbox_rect(dir, normalize(vec3(0.16, 0.36, 0.92)), 0.52, 0.32, max(rough, 0.35)) * ((is_light != 0) ? 0.55 : 0.30) * ds * mix(1.0, 0.35, u_top_blend);
    return env;
}

vec3 eval_studio_irradiance(vec3 N, int rig, int is_light) {
    float ri = (rig == 2) ? 0.28 : ((rig == 1) ? 0.88 : 1.0);
    vec3 sky = (is_light != 0) ? vec3(0.62, 0.61, 0.59) : vec3(0.46, 0.50, 0.56);
    vec3 gnd = (is_light != 0) ? vec3(0.30, 0.285, 0.265) : vec3(0.15, 0.165, 0.19);
    return (mix(gnd, sky, N.y * 0.5 + 0.5)
            + vec3(0.24, 0.23, 0.21) * max(dot(N, normalize(u_key_light_dir)), 0.0)
            + vec3(0.09, 0.12, 0.17) * max(dot(N, normalize(vec3(0.68, 0.48, -0.55))), 0.0)) * ri;
}

vec3 eval_direct_pbr(vec3 N, vec3 V, vec3 L, vec3 lcol, vec3 alb, float a, float met, vec3 F0, float cc, float ca) {
    float nl = max(dot(N, L), 0.0);
    if (nl <= 0.0) return vec3(0.0);
    float nv = max(dot(N, V), 1e-4);
    vec3 H = normalize(L + V);
    float nh = max(dot(N, H), 0.0), lh = max(dot(L, H), 0.0);
    vec3 F = F_Schlick(lh, F0);
    vec3 brdf = (1.0 - F) * (1.0 - met) * (alb / PI) + F * (D_GGX(nh, a) * V_SmithGGX(nv, nl, a));
    if (cc > 0.001) {
        float Fc = F_Schlick_s(lh, 0.04) * cc;
        brdf = brdf * (1.0 - Fc) + vec3(D_GGX(nh, ca) * (0.25 / max(lh * lh, 1e-4)) * Fc);
    }
    return brdf * lcol * nl;
}

vec3 rig_key_col(int rig) {
    return (rig == 2) ? vec3(0.95, 0.98, 1.06) : ((rig == 1) ? vec3(3.10, 2.96, 2.76) : vec3(2.38, 2.28, 2.14));
}

void main() {
    vec3 V = normalize(u_camera_pos - v_world_pos), N = normalize(v_world_norm);

    if (u_draw_mode == 1) {
        frag_part_id = 0u;
        float r_desk = length(v_world_pos.xz / vec2(265.0, 220.0));
        float rs = smoothstep(0.05, 1.0, r_desk);
        vec3 cyc = mix(u_bg_center, u_bg_edge, rs * rs);
        vec2 mm = v_world_pos.xz, fw = max(fwidth(mm), vec2(1e-4));
        vec2 d10 = abs(fract(mm / 10.0 + 0.5) - 0.5) * 10.0, d50 = abs(fract(mm / 50.0 + 0.5) - 0.5) * 50.0;
        vec2 w10 = max(vec2(0.10), fw * 0.5), w50 = max(vec2(0.18), fw * 0.5);
        vec2 l10 = (1.0 - smoothstep(w10, w10 + fw, d10)) * clamp(0.10 / w10, 0.0, 1.0);
        vec2 l50 = (1.0 - smoothstep(w50, w50 + fw, d50)) * clamp(0.18 / w50, 0.0, 1.0);
        float ink = max(max(l10.x, l10.y) * 0.45, max(l50.x, l50.y));
        cyc *= 1.0 + ((u_is_light_theme != 0) ? -0.16 : 0.42) * ink * (1.0 - smoothstep(0.35, 0.95, r_desk));

        float cast_vis = sample_shadow_pcf(v_world_pos, vec3(0.0, 1.0, 0.0), u_key_light_dir, mix(2.35, 3.6, u_top_blend));
        vec2 p = abs(v_world_pos.xz) - vec2(77.0, 64.3);
        float sdf = length(max(p, 0.0)) + min(max(p.x, p.y), 0.0) - 3.0;
        float pen = smoothstep(-2.0, 22.0, sdf), con = smoothstep(-0.5, 4.5, sdf);
        float foot = smoothstep(2.0, 6.2, length(abs(v_world_pos.xz) - vec2(75.0, 62.3)));
        if (u_is_light_theme != 0) {
            float cs = mix((u_lighting_rig == 2) ? 0.76 : ((u_lighting_rig == 1) ? 0.48 : 0.54),
                           min(((u_lighting_rig == 2) ? 0.76 : ((u_lighting_rig == 1) ? 0.48 : 0.54)) + 0.12, 1.0), u_top_blend);
            cyc *= mix(cs, 1.0, cast_vis) * mix(0.78, 1.0, pen) * mix(0.68, 1.0, con) * mix(0.45, 1.0, foot);
        } else {
            float cs = (u_lighting_rig == 2) ? 0.50 : ((u_lighting_rig == 1) ? 0.36 : 0.46);
            cyc *= mix(cs, 1.0, cast_vis) * mix(mix(0.54, 0.72, u_top_blend), 1.0, pen) * mix(mix(0.48, 0.62, u_top_blend), 1.0, con) * mix(0.32, 1.0, foot);
        }
        vec3 spill = vec3(0.0);
        if (r_desk < 0.72) {
            float sg = (u_is_light_theme != 0) ? 0.32 : 0.55;
            for (int i = 0; i < 12; ++i) {
                float lint = u_led_color_int[i].a;
                if (lint <= 0.001) continue;
                vec3 dv = u_led_pos[i] - v_world_pos; float d2 = dot(dv, dv);
                if (d2 > 324.0) continue;
                float d = sqrt(d2), win = clamp(1.0 - d / 18.0, 0.0, 1.0);
                spill += u_led_color_int[i].rgb * (lint * sg * max(dv.y / max(d, 0.01), 0.0) * (win * win) / (1.0 + 0.30 * d2));
            }
        }
        frag_color = vec4(mix(cyc + spill, u_bg_edge, smoothstep(0.84, 1.06, r_desk)), 1.0);
        return;
    }

    frag_part_id = (u_draw_mode == 0) ? 1u : (v_part_id + 1u);
    vec3 dndu = dFdx(N), dndv = dFdy(N);
    float geom_var = clamp(0.25 * (dot(dndu, dndu) + dot(dndv, dndv)), 0.0, 0.18);

    if (u_draw_mode == 3) {
        float px = 0.0;
        if (u_oled_on != 0) {
            float cc = clamp(u_oled_contrast, 0.0, 1.0);
            float raw = texture(u_oled_tex, v_uv).r;
            px = (u_oled_entire != 0) ? cc : (((u_oled_inv != 0) ? (1.0 - raw) : raw) * cc);
        }
        float nv = max(dot(N, V), 0.001), ca = clamp(0.0025 + geom_var * 0.5, 0.0025, 1.0);
        vec3 env = eval_studio_env(reflect(-V, N), sqrt(ca), u_lighting_rig, u_is_light_theme) * (F_Schlick_s(nv, 0.04) * 0.90);
        vec3 dc = eval_direct_pbr(N, V, u_key_light_dir, rig_key_col(u_lighting_rig) * sample_shadow_pcf(v_world_pos, N, u_key_light_dir, 1.50),
                                  vec3(0.004, 0.007, 0.011), 0.16, 0.0, vec3(0.04), 0.90, ca);
        float eg = (u_lighting_rig == 2) ? 2.65 : ((u_is_light_theme != 0) ? 2.05 : 2.25);
        frag_color = vec4(max(vec3(0.004, 0.007, 0.011) + dc + env * 0.72 + vec3(0.10, 0.86, 1.0) * (px * eg), vec3(0.0)), 1.0);
        return;
    }

    if (u_draw_mode == 4) {
        float nv = max(dot(N, V), 0.001), ca = clamp(0.01 + geom_var * 0.5, 0.004, 1.0);
        vec3 env = eval_studio_env(reflect(-V, N), sqrt(ca), u_lighting_rig, u_is_light_theme) * (F_Schlick_s(nv, 0.05) * 0.92);
        vec3 roff = pow(max(v_color, vec3(0.0)), vec3(2.2)) * 0.42;
        vec3 dspec = eval_direct_pbr(N, V, u_key_light_dir, rig_key_col(u_lighting_rig), roff, 0.14, 0.0, vec3(0.05), 0.92, ca);
        float eg = (u_lighting_rig == 2) ? 18.0 : ((u_is_light_theme != 0) ? 12.0 : 14.5);
        frag_color = vec4(max(roff * eval_studio_irradiance(N, u_lighting_rig, u_is_light_theme) + dspec + env * 0.65 + u_led_lens_emit.rgb * (u_led_lens_emit.a * eg), vec3(0.0)), 1.0);
        return;
    }

    vec3 alb = pow(max(v_color, vec3(0.0)), vec3(2.2));
    float rough = clamp(v_roughness, 0.08, 0.98), met = clamp(v_metallic, 0.0, 1.0), ao = 1.0, cc = 0.0;
    if (u_draw_mode == 0) {
        vec4 aa_s = texture(u_albedo_ao, v_uv), mn_s = texture(u_mat_norm, v_uv);
        alb = aa_s.rgb; ao = aa_s.a; rough = clamp(mn_s.r, 0.08, 0.98); met = clamp(mn_s.g, 0.0, 1.0);
        vec2 nxz = mn_s.ba * 2.0 - 1.0;
        N = normalize(vec3(nxz.x, sqrt(max(0.0, 1.0 - dot(nxz, nxz))), nxz.y));
        vec3 dnu = dFdx(N), dnv = dFdy(N);
        geom_var = clamp(0.25 * (dot(dnu, dnu) + dot(dnv, dnv)), 0.0, 0.18);
        float luma = dot(alb, vec3(0.2126, 0.7152, 0.0722));
        cc = 0.32 * (1.0 - smoothstep(0.20, 0.60, met)) * (1.0 - 0.80 * smoothstep(0.32, 0.56, luma));
    }
    float alpha = clamp(rough * rough + geom_var, 0.0064, 1.0), r_aa = sqrt(alpha);
    float ca = clamp(0.0256 + geom_var * 0.5, 0.0064, 1.0), nv = max(dot(N, V), 0.001);
    vec3 R = reflect(-V, N), mf0 = alb;
    float ml = dot(mf0, vec3(0.2126, 0.7152, 0.0722));
    if (met > 0.5 && ml < 0.07) mf0 = mix(mf0, vec3(0.095, 0.104, 0.120), 1.0 - smoothstep(0.01, 0.07, ml));
    vec3 F0 = mix(vec3(0.04), mf0, met);

    vec2 brdf = texture(u_brdf_lut, vec2(clamp(nv, 0.001, 0.999), clamp(r_aa, 0.02, 0.999))).rg;
    vec3 FssEss = F0 * brdf.x + brdf.y;
    float Ems = max(1.0 - (brdf.x + brdf.y), 0.0);
    vec3 Favg = F0 + (1.0 - F0) / 21.0;
    vec3 Fms = FssEss * Favg / max(vec3(1.0) - Ems * Favg, vec3(1e-4));
    float spec_ao = clamp(pow(nv + ao, exp2(-16.0 * r_aa - 1.0)) - 1.0 + ao, 0.0, 1.0);
    vec3 ibl = max(vec3(1.0) - FssEss - Fms * Ems, vec3(0.0)) * (1.0 - met) * alb * eval_studio_irradiance(N, u_lighting_rig, u_is_light_theme) * ao
             + (FssEss + Fms * Ems) * eval_studio_env(R, r_aa, u_lighting_rig, u_is_light_theme) * spec_ao;
    if (cc > 0.001) {
        float Fc = F_Schlick_s(nv, 0.04) * cc;
        ibl = ibl * (1.0 - Fc) + eval_studio_env(R, sqrt(ca), u_lighting_rig, u_is_light_theme) * Fc * spec_ao;
    }

    vec3 color = ibl;
    color += eval_direct_pbr(N, V, u_key_light_dir, rig_key_col(u_lighting_rig), alb, alpha, met, F0, cc, ca)
           * sample_shadow_pcf(v_world_pos, N, u_key_light_dir, 1.55) * mix(0.55, 1.0, ao);
    vec3 C2 = (u_lighting_rig == 2) ? vec3(0.32, 0.44, 0.68) : ((u_lighting_rig == 1) ? vec3(0.84, 1.04, 1.34) : vec3(0.56, 0.72, 0.94));
    color += eval_direct_pbr(N, V, normalize(vec3(0.68, 0.48, -0.55)), C2, alb, alpha, met, F0, cc, ca) * mix(0.60, 1.0, ao);

    vec3 kD_loc = (1.0 - F0) * (1.0 - met);
    float lboost = (u_lighting_rig == 2) ? 6.2 : 4.8;
    for (int i = 0; i < 12; ++i) {
        float lint = u_led_color_int[i].a;
        if (lint <= 0.001) continue;
        vec3 dv = u_led_pos[i] - v_world_pos; float d2 = dot(dv, dv);
        if (d2 > 256.0) continue;
        float d = sqrt(d2), win = clamp(1.0 - d / 16.0, 0.0, 1.0);
        color += kD_loc * alb * u_led_color_int[i].rgb * (lint * lboost * max(dot(N, dv / max(d, 0.01)), 0.0) * (win * win) / (1.0 + 0.35 * d2));
    }
    if (u_oled_spill_color.r + u_oled_spill_color.g + u_oled_spill_color.b > 0.001) {
        vec2 cl = clamp(v_world_pos.xz - u_oled_center.xz, vec2(-13.5, -4.1), vec2(13.5, 4.1));
        vec3 dv = vec3(u_oled_center.x + cl.x, u_oled_center.y, u_oled_center.z + cl.y) - v_world_pos;
        float d2 = dot(dv, dv);
        if (d2 < 900.0) {
            float d = sqrt(d2), win = clamp(1.0 - d / 30.0, 0.0, 1.0);
            color += kD_loc * alb * u_oled_spill_color * (((u_lighting_rig == 2) ? 4.4 : 3.2) * max(dot(N, dv / max(d, 0.01)), 0.0) * (win * win) / (1.0 + 0.14 * d2));
        }
    }
    frag_color = vec4(max(color, vec3(0.0)), 1.0);
}
)GLSL";

// Instanced Billboard Shader: unifies additive (mode < 0) and alpha (mode > 0) under premultiplied blend!
constexpr const char* kBillboardVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_quad;
layout(location = 1) in vec4 a_cr;   // center.xyz, radius
layout(location = 2) in vec4 a_ci;   // color.rgb, intensity
layout(location = 3) in float a_mode;
uniform mat4 u_view_proj;
uniform vec3 u_cam_right, u_cam_up;
out vec2 v_quad_uv;
flat out vec4 v_ci;
flat out float v_mode;
void main() {
    v_quad_uv = a_quad; v_ci = a_ci; v_mode = a_mode;
    vec3 wp = a_cr.xyz + (u_cam_right * a_quad.x + u_cam_up * a_quad.y) * a_cr.w;
    gl_Position = u_view_proj * vec4(wp, 1.0);
}
)GLSL";

constexpr const char* kBillboardFragSrc = R"GLSL(#version 330 core
in vec2 v_quad_uv;
flat in vec4 v_ci;
flat in float v_mode;
layout(location = 0) out vec4 frag_color;
void main() {
    float r = length(v_quad_uv);
    if (r > 1.0) discard;
    int m = int(round(abs(v_mode)));
    bool additive = (v_mode < 0.0);
    if (m == 1) {
        float ring = 1.0 - smoothstep(0.03, 0.14, abs(r - 0.72));
        frag_color = vec4(v_ci.rgb * (ring * 1.65), additive ? 0.0 : clamp(ring, 0.0, 1.0));
    } else if (m == 2) {
        float ring = 1.0 - smoothstep(0.04, 0.18, abs(r - 0.72));
        vec3 emit = v_ci.rgb * (ring * 1.40 * v_ci.a);
        float a = clamp(ring, 0.0, 1.0);
        frag_color = additive ? vec4(emit, 0.0) : vec4(emit * a, a);
    } else {
        float oa = (1.0 - smoothstep(0.84, 0.98, r)) * 0.96;
        float cm = 1.0 - smoothstep(0.56, 0.70, r);
        float ch = 1.0 - smoothstep(0.0, 0.48, r);
        vec3 col = mix(vec3(0.020, 0.024, 0.032), v_ci.rgb * (v_ci.a * (0.90 + 0.18 * ch)), cm);
        frag_color = vec4(col * oa, oa);
    }
}
)GLSL";

constexpr const char* kFullscreenVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_quad;
out vec2 v_uv;
void main() { v_uv = a_quad * 0.5 + 0.5; gl_Position = vec4(a_quad, 0.0, 1.0); }
)GLSL";

constexpr const char* kMsaaResolveFragSrc = R"GLSL(#version 330 core
uniform sampler2DMS u_msaa_hdr;
uniform usampler2DMS u_msaa_id;
uniform int u_sample_count, u_has_id;
layout(location = 0) out vec4 out_hdr;
layout(location = 1) out uint out_id;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 acc = vec3(0.0); float wsum = 0.0;
    uint ids[16]; int n = 0;
    for (int i = 0; i < u_sample_count; ++i) {
        vec3 c = max(texelFetch(u_msaa_hdr, p, i).rgb, vec3(0.0));
        float w = 1.0 / (1.0 + dot(c, vec3(0.2126, 0.7152, 0.0722)));
        acc += c * w; wsum += w;
        if (u_has_id != 0 && i < 16) ids[n++] = texelFetch(u_msaa_id, p, i).r;
    }
    uint rid = 0u;
    if (u_has_id != 0 && n > 0) {
        int best = 0;
        for (int i = 0; i < n; ++i) {
            int cov = 0;
            for (int j = 0; j < n; ++j) if (ids[j] == ids[i]) ++cov;
            if (cov > best || (cov == best && ids[i] > rid)) { best = cov; rid = ids[i]; }
        }
    }
    out_hdr = vec4(acc / max(wsum, 1e-5), 1.0);
    out_id = rid;
}
)GLSL";

constexpr const char* kBloomDownFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;
uniform sampler2D u_src_tex;
uniform vec2 u_inv_src_size;
uniform int u_first_pass;
uniform float u_threshold, u_knee;
out vec4 frag_color;
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 tap(vec2 uv) {
    vec3 c = max(texture(u_src_tex, uv).rgb, vec3(0.0));
    if (u_first_pass == 0) return c;
    c = clamp(c, vec3(0.0), vec3(64.0));
    float br = luma(c), rq = clamp(br - u_threshold + u_knee, 0.0, 2.0 * u_knee);
    return c * (max((rq * rq) / max(4.0 * u_knee, 1e-4), br - u_threshold) / max(br, 1e-4));
}
float kw(vec3 c) { return 1.0 / (1.0 + luma(c)); }
void main() {
    vec2 d = u_inv_src_size;
    vec3 a = tap(v_uv + vec2(-2, 2) * d), b = tap(v_uv + vec2(0, 2) * d), c = tap(v_uv + vec2(2, 2) * d);
    vec3 dd = tap(v_uv + vec2(-2, 0) * d), e = tap(v_uv), f = tap(v_uv + vec2(2, 0) * d);
    vec3 g = tap(v_uv + vec2(-2, -2) * d), h = tap(v_uv + vec2(0, -2) * d), i = tap(v_uv + vec2(2, -2) * d);
    vec3 j = tap(v_uv + vec2(-1, 1) * d), k = tap(v_uv + vec2(1, 1) * d), l = tap(v_uv + vec2(-1, -1) * d), m = tap(v_uv + vec2(1, -1) * d);
    vec3 g0 = (j + k + l + m) * 0.25, g1 = (a + b + dd + e) * 0.25, g2 = (b + c + e + f) * 0.25;
    vec3 g3 = (dd + e + g + h) * 0.25, g4 = (e + f + h + i) * 0.25;
    vec3 col;
    if (u_first_pass != 0) {
        float w0 = 0.5 * kw(g0), w1 = 0.125 * kw(g1), w2 = 0.125 * kw(g2), w3 = 0.125 * kw(g3), w4 = 0.125 * kw(g4);
        col = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / max(w0 + w1 + w2 + w3 + w4, 1e-5);
    } else col = g0 * 0.5 + (g1 + g2 + g3 + g4) * 0.125;
    frag_color = vec4(max(col, vec3(0.0)), 1.0);
}
)GLSL";

constexpr const char* kBloomUpFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;
uniform sampler2D u_src_tex;
uniform vec2 u_inv_src_size;
uniform float u_filter_radius;
out vec4 frag_color;
void main() {
    vec2 d = u_inv_src_size * u_filter_radius;
    vec3 s = texture(u_src_tex, v_uv).rgb * 4.0
           + (texture(u_src_tex, v_uv + vec2(0, d.y)).rgb + texture(u_src_tex, v_uv - vec2(d.x, 0)).rgb
            + texture(u_src_tex, v_uv + vec2(d.x, 0)).rgb + texture(u_src_tex, v_uv - vec2(0, d.y)).rgb) * 2.0
           + texture(u_src_tex, v_uv + vec2(-d.x, d.y)).rgb + texture(u_src_tex, v_uv + vec2(d.x, d.y)).rgb
           + texture(u_src_tex, v_uv + vec2(-d.x, -d.y)).rgb + texture(u_src_tex, v_uv + vec2(d.x, -d.y)).rgb;
    frag_color = vec4(max(s * (1.0 / 16.0), vec3(0.0)), 1.0);
}
)GLSL";

constexpr const char* kCompositeFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;
uniform sampler2D u_hdr_tex, u_bloom_tex;
uniform usampler2D u_id_tex;
uniform vec2 u_inv_tex_size;
uniform int u_enable_fxaa, u_has_id;
uniform float u_bloom_strength;
uniform uint u_hovered_id, u_selected_id, u_cross_id_min, u_cross_id_max;
uniform vec3 u_outline_color_hover, u_outline_color_select, u_outline_color_cross;
out vec4 frag_color;

vec3 pbr_neutral(vec3 c) {
    float x = min(c.r, min(c.g, c.b));
    c -= (x < 0.08) ? (x - 6.25 * x * x) : 0.04;
    float pk = max(c.r, max(c.g, c.b));
    if (pk < 0.76) return c;
    float np = 1.0 - 0.0576 / (pk - 0.52);
    c *= np / pk;
    return mix(c, vec3(np), 1.0 - 1.0 / (0.15 * (pk - np) + 1.0));
}
vec3 to_srgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
vec3 sample_srgb(vec2 uv) {
    return to_srgb(pbr_neutral(max(texture(u_hdr_tex, uv).rgb, vec3(0.0)) + max(texture(u_bloom_tex, uv).rgb, vec3(0.0)) * u_bloom_strength));
}
float outline_range(ivec2 p, ivec2 sz, uint lo, uint hi) {
    if (lo == 0u || lo > hi) return 0.0;
    ivec2 mp = sz - ivec2(1);
    uint cid = texelFetch(u_id_tex, clamp(p, ivec2(0), mp), 0).r;
    if (cid >= lo && cid <= hi) return 0.0;
    int r1 = 0, r2 = 0;
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 5) continue;
            uint sid = texelFetch(u_id_tex, clamp(p + ivec2(dx, dy), ivec2(0), mp), 0).r;
            if (sid >= lo && sid <= hi) { if (d2 <= 2) ++r1; else ++r2; }
        }
    if (r1 > 0) return clamp(0.80 + 0.20 * (float(r1) / 3.0), 0.0, 1.0);
    return (r2 > 0) ? clamp(float(r2) / 5.0, 0.0, 1.0) * 0.65 : 0.0;
}
void main() {
    vec3 sM = sample_srgb(v_uv), out_c = sM;
    if (u_enable_fxaa != 0) {
        const vec3 kL = vec3(0.299, 0.587, 0.114);
        float lNW = dot(sample_srgb(v_uv + vec2(-1, -1) * u_inv_tex_size), kL);
        float lNE = dot(sample_srgb(v_uv + vec2( 1, -1) * u_inv_tex_size), kL);
        float lSW = dot(sample_srgb(v_uv + vec2(-1,  1) * u_inv_tex_size), kL);
        float lSE = dot(sample_srgb(v_uv + vec2( 1,  1) * u_inv_tex_size), kL);
        float lM = dot(sM, kL);
        float lmin = min(lM, min(min(lNW, lNE), min(lSW, lSE))), lmax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
        if (lmax - lmin >= max(0.0312, lmax * 0.125)) {
            vec2 dir = vec2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));
            float red = max((lNW + lNE + lSW + lSE) * 0.03125, 1.0 / 128.0);
            dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + red), vec2(-6.0), vec2(6.0)) * u_inv_tex_size;
            vec3 rgbA = 0.5 * (sample_srgb(v_uv + dir * (-1.0 / 6.0)) + sample_srgb(v_uv + dir * (1.0 / 6.0)));
            vec3 rgbB = rgbA * 0.5 + 0.25 * (sample_srgb(v_uv - dir * 0.5) + sample_srgb(v_uv + dir * 0.5));
            float lB = dot(rgbB, kL);
            out_c = (lB < lmin || lB > lmax) ? rgbA : rgbB;
        }
    }
    bool hc = (u_cross_id_min != 0u && u_cross_id_min <= u_cross_id_max);
    if (u_has_id != 0 && (u_hovered_id != 0u || u_selected_id != 0u || hc)) {
        ivec2 px = ivec2(gl_FragCoord.xy), sz = textureSize(u_id_tex, 0);
        if (hc) out_c = mix(out_c, u_outline_color_cross, outline_range(px, sz, u_cross_id_min, u_cross_id_max));
        if (u_selected_id != 0u && u_selected_id != u_hovered_id)
            out_c = mix(out_c, u_outline_color_select, outline_range(px, sz, u_selected_id, u_selected_id));
        if (u_hovered_id != 0u) out_c = mix(out_c, u_outline_color_hover, outline_range(px, sz, u_hovered_id, u_hovered_id));
    }
    float u = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 2.0 - 1.0;
    float d = (u >= 0.0 ? 1.0 : -1.0) * (1.0 - sqrt(max(0.0, 1.0 - abs(u)))) * (0.5 / 255.0);
    frag_color = vec4(clamp(out_c + vec3(d), 0.0, 1.0), 1.0);
}
)GLSL";

// ============================================================================
// Move-only RAII GL Resource Wrappers & Helpers
// ============================================================================

struct GlTex {
    GLuint id{0u};
    GlTex() = default;
    ~GlTex() { reset(); }
    GlTex(const GlTex&) = delete; GlTex& operator=(const GlTex&) = delete;
    GlTex(GlTex&& o) noexcept : id(std::exchange(o.id, 0u)) {}
    GlTex& operator=(GlTex&& o) noexcept { if (this != &o) { reset(); id = std::exchange(o.id, 0u); } return *this; }
    void reset(GLuint n = 0u) noexcept { if (id != 0u) glDeleteTextures(1, &id); id = n; }
    void release() noexcept { id = 0u; }
    explicit operator bool() const noexcept { return id != 0u; }
};

template <void (*Del)(const Gl3Procs&, GLuint)>
struct GlObj {
    const Gl3Procs* gl{nullptr};
    GLuint id{0u};
    GlObj() = default;
    GlObj(const Gl3Procs* g, GLuint i) noexcept : gl(g), id(i) {}
    ~GlObj() { reset(); }
    GlObj(const GlObj&) = delete; GlObj& operator=(const GlObj&) = delete;
    GlObj(GlObj&& o) noexcept : gl(o.gl), id(std::exchange(o.id, 0u)) {}
    GlObj& operator=(GlObj&& o) noexcept { if (this != &o) { reset(); gl = o.gl; id = std::exchange(o.id, 0u); } return *this; }
    void reset(const Gl3Procs* g = nullptr, GLuint n = 0u) noexcept { if (id != 0u && gl != nullptr) Del(*gl, id); gl = g; id = n; }
    void release() noexcept { id = 0u; gl = nullptr; }
    explicit operator bool() const noexcept { return id != 0u; }
};

void del_prog(const Gl3Procs& g, GLuint id) { if (g.DeleteProgram) g.DeleteProgram(id); }
void del_vao(const Gl3Procs& g, GLuint id)  { if (g.DeleteVertexArrays) g.DeleteVertexArrays(1, &id); }
void del_buf(const Gl3Procs& g, GLuint id)  { if (g.DeleteBuffers) g.DeleteBuffers(1, &id); }
void del_fbo(const Gl3Procs& g, GLuint id)  { if (g.DeleteFramebuffers) g.DeleteFramebuffers(1, &id); }
void del_rbo(const Gl3Procs& g, GLuint id)  { if (g.DeleteRenderbuffers) g.DeleteRenderbuffers(1, &id); }

using GlProg = GlObj<del_prog>;
using GlVao  = GlObj<del_vao>;
using GlBuf  = GlObj<del_buf>;
using GlFbo  = GlObj<del_fbo>;
using GlRbo  = GlObj<del_rbo>;

struct GlMesh {
    GlVao vao; GlBuf vbo, ebo;
    void upload(const Gl3Procs& gl, const std::vector<Vertex>& verts, const std::vector<uint32_t>& idx) {
        GLuint va = 0u, vb = 0u, eb = 0u;
        gl.GenVertexArrays(1, &va); gl.GenBuffers(1, &vb); gl.GenBuffers(1, &eb);
        vao.reset(&gl, va); vbo.reset(&gl, vb); ebo.reset(&gl, eb);
        gl.BindVertexArray(va);
        gl.BindBuffer(GL_ARRAY_BUFFER, vb);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex)), verts.data(), GL_STATIC_DRAW);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, eb);
        gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * sizeof(uint32_t)), idx.data(), GL_STATIC_DRAW);
        const auto st = static_cast<GLsizei>(sizeof(Vertex));
        auto attr = [&](GLuint loc, GLint n, std::size_t off) {
            gl.EnableVertexAttribArray(loc);
            gl.VertexAttribPointer(loc, n, GL_FLOAT, GL_FALSE, st, reinterpret_cast<const void*>(off));
        };
        attr(0, 3, offsetof(Vertex, pos));    attr(1, 3, offsetof(Vertex, normal));
        attr(2, 2, offsetof(Vertex, uv));     attr(3, 3, offsetof(Vertex, color));
        attr(4, 1, offsetof(Vertex, roughness)); attr(5, 1, offsetof(Vertex, metallic));
        gl.EnableVertexAttribArray(6);
        gl.VertexAttribIPointer(6, 1, GL_UNSIGNED_INT, st, reinterpret_cast<const void*>(offsetof(Vertex, part_id)));
        gl.BindVertexArray(0);
    }
    static void draw(const DrawRange& r) noexcept {
        if (r.index_count == 0u) return;
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT,
                       reinterpret_cast<const void*>(static_cast<std::uintptr_t>(r.index_offset) * sizeof(uint32_t)));
    }
    void reset() noexcept { ebo.reset(); vbo.reset(); vao.reset(); }
    void release() noexcept { ebo.release(); vbo.release(); vao.release(); }
};

struct BbInst { float cx, cy, cz, radius, r, g, b, intensity, mode; };
static_assert(sizeof(BbInst) == 9u * sizeof(float));

GLuint compile_shader(const Gl3Procs& gl, GLenum type, const char* src) {
    const GLuint sh = gl.CreateShader(type);
    if (sh == 0u) throw std::runtime_error("glCreateShader failed");
    gl.ShaderSource(sh, 1, &src, nullptr);
    gl.CompileShader(sh);
    GLint ok = 0; gl.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (ok == 0) {
        GLint len = 0; gl.GetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(std::max(len, 1)), '\0');
        gl.GetShaderInfoLog(sh, len, nullptr, log.data());
        gl.DeleteShader(sh);
        throw std::runtime_error("Shader compile failed: " + log);
    }
    return sh;
}

GlProg link_program(const Gl3Procs& gl, const char* vs_src, const char* fs_src) {
    struct ShGuard { const Gl3Procs& gl; GLuint id; ~ShGuard() { gl.DeleteShader(id); } };
    ShGuard vs{gl, compile_shader(gl, GL_VERTEX_SHADER, vs_src)};
    ShGuard fs{gl, compile_shader(gl, GL_FRAGMENT_SHADER, fs_src)};
    const GLuint prog = gl.CreateProgram();
    if (prog == 0u) throw std::runtime_error("glCreateProgram failed");
    gl.AttachShader(prog, vs.id); gl.AttachShader(prog, fs.id); gl.LinkProgram(prog);
    GLint ok = 0; gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (ok == 0) {
        GLint len = 0; gl.GetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(std::max(len, 1)), '\0');
        gl.GetProgramInfoLog(prog, len, nullptr, log.data());
        gl.DeleteProgram(prog);
        throw std::runtime_error("Program link failed: " + log);
    }
    return GlProg(&gl, prog);
}

GlTex make_tex2d(GLint int_fmt, GLsizei w, GLsizei h, GLenum fmt, GLenum type, const void* data, GLint filt, GLint wrap = GL_CLAMP_TO_EDGE) {
    GlTex t; glGenTextures(1, &t.id); glBindTexture(GL_TEXTURE_2D, t.id);
    if (w > 0 && h > 0) glTexImage2D(GL_TEXTURE_2D, 0, int_fmt, w, h, 0, fmt, type, data);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt == GL_LINEAR_MIPMAP_LINEAR ? GL_LINEAR : filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return t;
}

Vec3 srgb_u8_to_linear(uint8_t r, uint8_t g, uint8_t b) noexcept {
    static const auto kPow22 = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) t[i] = std::pow(static_cast<float>(i) / 255.0f, 2.2f);
        return t;
    }();
    return {kPow22[r], kPow22[g], kPow22[b]};
}

Vec3 invert_pbr_neutral_tonemap(const Vec3& target) noexcept {
    const Vec3 cl{std::clamp(target.x, 0.0f, 0.995f), std::clamp(target.y, 0.0f, 0.995f), std::clamp(target.z, 0.0f, 0.995f)};
    Vec3 mid = cl;
    const float pk_out = std::max({cl.x, cl.y, cl.z});
    if (pk_out >= 0.76f) {
        const float pk = 0.52f + 0.0576f / std::max(1.0f - pk_out, 1e-4f);
        const float g = 1.0f - 1.0f / (0.15f * (pk - pk_out) + 1.0f);
        const float sc = (pk / std::max(pk_out, 1e-5f)) / std::max(1.0f - g, 1e-4f);
        mid = {(cl.x - pk_out * g) * sc, (cl.y - pk_out * g) * sc, (cl.z - pk_out * g) * sc};
    }
    const float mn = std::min({mid.x, mid.y, mid.z});
    const float off = (mn < 0.04f) ? (std::sqrt(std::max(mn, 0.0f) / 6.25f) - mn) : 0.04f;
    return {mid.x + off, mid.y + off, mid.z + off};
}

std::vector<float> generate_brdf_lut(uint32_t size = 128u) {
    constexpr uint32_t kS = 64u;
    std::vector<float> rg(static_cast<std::size_t>(size) * size * 2u, 0.0f);
    for (uint32_t y = 0u; y < size; ++y) {
        const float r = std::clamp((y + 0.5f) / size, 0.02f, 1.0f), a = r * r, a2 = a * a;
        for (uint32_t x = 0u; x < size; ++x) {
            const float nv = std::clamp((x + 0.5f) / size, 0.001f, 1.0f), vx = std::sqrt(std::max(0.0f, 1.0f - nv * nv));
            float aa = 0.0f, ab = 0.0f;
            for (uint32_t i = 0u; i < kS; ++i) {
                uint32_t b = (i << 16u) | (i >> 16u);
                b = ((b & 0x55555555u) << 1u) | ((b & 0xAAAAAAAAu) >> 1u);
                b = ((b & 0x33333333u) << 2u) | ((b & 0xCCCCCCCCu) >> 2u);
                b = ((b & 0x0F0F0F0Fu) << 4u) | ((b & 0xF0F0F0F0u) >> 4u);
                b = ((b & 0x00FF00FFu) << 8u) | ((b & 0xFF00FF00u) >> 8u);
                const float xi1 = (i + 0.5f) / kS, xi2 = static_cast<float>(b) * 2.3283064365386963e-10f;
                const float ct = std::sqrt(std::max(0.0f, (1.0f - xi2) / (1.0f + (a2 - 1.0f) * xi2)));
                const float st = std::sqrt(std::max(0.0f, 1.0f - ct * ct));
                const float vh = std::max(vx * std::cos(2.0f * kPi * xi1) * st + nv * ct, 0.0f);
                const float nl = std::max(2.0f * vh * ct - nv, 0.0f);
                if (nl > 0.0f) {
                    const float gv = nl * std::sqrt(nv * nv * (1.0f - a2) + a2), gl_ = nv * std::sqrt(nl * nl * (1.0f - a2) + a2);
                    const float gvis = ((2.0f * nl * nv) / std::max(gv + gl_, 1e-6f)) * vh / std::max(ct * nv, 1e-6f);
                    const float om = 1.0f - vh, fc = om * om * om * om * om;
                    aa += (1.0f - fc) * gvis; ab += fc * gvis;
                }
            }
            const std::size_t idx = (static_cast<std::size_t>(y) * size + x) * 2u;
            rg[idx] = aa / kS; rg[idx + 1u] = ab / kS;
        }
    }
    return rg;
}

struct ShadowFrustum { Mat4 light_vp{Mat4::identity()}; Vec3 light_dir{}; float texel_world_mm{0.1f}; };

ShadowFrustum compute_board_shadow_frustum(
    LightingRig rig, float yaw, float pitch, uint32_t res, bool has_cards, bool has_acl) noexcept {
    const Vec3 ldir = quantized_key_light_direction(rig, yaw, pitch);
    const Vec3 ctr{0.0f, 4.0f, 0.0f}, lup = (std::abs(ldir.y) > 0.99f) ? Vec3{0, 0, -1} : Vec3{0, 1, 0};
    const Mat4 lview = Mat4::look_at(ctr + ldir * 120.0f, ctr, lup);
    const float hx = has_cards ? 120.f : 93.f, hz = has_cards ? 110.f : 80.f, ymin = has_acl ? -20.f : -6.f, ymax = has_cards ? 34.f : 26.f;
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    for (int s = 0; s < 8; ++s) {
        const Vec3 lv = lview.transform_point({(s & 4) ? hx : -hx, (s & 2) ? ymax : ymin, (s & 1) ? hz : -hz});
        lo = {std::min(lo.x, lv.x), std::min(lo.y, lv.y), std::min(lo.z, lv.z)};
        hi = {std::max(hi.x, lv.x), std::max(hi.y, lv.y), std::max(hi.z, lv.z)};
    }
    const Mat4 lproj = Mat4::ortho(lo.x - 2.f, hi.x + 2.f, lo.y - 2.f, hi.y + 2.f, std::max(1.f, -hi.z - 4.f), -lo.z + 4.f);
    return {lproj * lview, ldir, std::max((hi.x - lo.x) + 4.f, (hi.y - lo.y) + 4.f) / static_cast<float>(std::max(res, 1u))};
}

uint64_t compute_shadow_fingerprint(const SceneFrame& f, LightingRig rig, uint32_t res) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(res, h);
    h = fnv1a64_val(static_cast<uint8_t>(rig), h);
    const Vec3 ld = quantized_key_light_direction(rig, f.camera_yaw_deg, f.camera_pitch_deg);
    h = fnv1a64_float(ld.x, h); h = fnv1a64_float(ld.y, h); h = fnv1a64_float(ld.z, h);
    h = fnv1a64_val(static_cast<uint64_t>(f.dynamic_parts.size()), h);
    for (const auto& dp : f.dynamic_parts) {
        h = fnv1a64_val(dp.part_id, h);
        for (float v : dp.model.m) h = fnv1a64_float(v, h);
    }
    h = fnv1a64_val(static_cast<int32_t>(f.pmod_cards.oled_port), h);
    h = fnv1a64_val(static_cast<int32_t>(f.pmod_cards.acl_port), h);
    h = fnv1a64_val(static_cast<int32_t>(f.pmod_cards.ssd_port), h);
    if (f.pmod_cards.acl_port >= 0 && f.pmod_cards.acl_port <= 3) {
        const float sp = std::isfinite(f.pmod_cards.acl_pitch_deg) ? std::clamp(f.pmod_cards.acl_pitch_deg, -85.f, 85.f) : 0.f;
        const float sr = std::isfinite(f.pmod_cards.acl_roll_deg) ? std::clamp(f.pmod_cards.acl_roll_deg, -85.f, 85.f) : 0.f;
        h = fnv1a64_val(static_cast<int32_t>(std::lround(sp * 10.f)), h);
        h = fnv1a64_val(static_cast<int32_t>(std::lround(sr * 10.f)), h);
    }
    return h;
}

void flip_rgba_rows(uint32_t w, uint32_t h, const std::vector<uint8_t>& bottom_up, std::vector<uint8_t>& out) {
    out.resize(bottom_up.size());
    const std::size_t rb = static_cast<std::size_t>(w) * 4u;
    for (uint32_t y = 0u; y < h; ++y)
        std::memcpy(out.data() + static_cast<std::size_t>(y) * rb, bottom_up.data() + static_cast<std::size_t>(h - 1u - y) * rb, rb);
}

} // namespace

struct GlRenderer::Impl {
    explicit Impl(bool force_sw) : force_software(force_sw) {
        for (const auto& part : kBoardParts) {
            if (part.emissive_index >= 0 && part.emissive_index < 12)
                led_positions[static_cast<std::size_t>(part.emissive_index)] = {part.center_mm.x, part.center_mm.y + part.size_mm.y * 0.5f + 0.35f, part.center_mm.z};
        }
        if (const PartSpec* oled = find_part_by_name("DISP1"))
            oled_center = {oled->center_mm.x + 0.8f, kBoardThicknessMm + 3.58f, oled->center_mm.z};
        update_theme_cache();
    }

    ~Impl() {
        join_bake_thread();
        if ((initialized || procs_loaded) && SDL_GL_GetCurrentContext() != nullptr) destroy_gl();
        else release_all_handles_no_gl();
    }

    void join_bake_thread() { if (bake_thread.joinable()) bake_thread.join(); }

    void update_theme_cache() noexcept {
        const ThemeTokens& tok = theme_tokens(theme_id);
        cached_is_light = tok.is_dark ? 0 : 1;
        cached_bg_edge = invert_pbr_neutral_tonemap({srgb_to_linear(tok.cyclorama_edge.r), srgb_to_linear(tok.cyclorama_edge.g), srgb_to_linear(tok.cyclorama_edge.b)});
        cached_bg_center = invert_pbr_neutral_tonemap({srgb_to_linear(tok.cyclorama_center.r), srgb_to_linear(tok.cyclorama_center.g), srgb_to_linear(tok.cyclorama_center.b)});
        cached_bloom_strength = (lighting_rig == LightingRig::DarkLab) ? 0.36f : (!tok.is_dark ? 0.16f : 0.28f);
        cached_out_hover  = tok.is_dark ? ColorRgba::from_hex(0x5CC8FF) : ColorRgba::from_hex(0x0A6E9E);
        cached_out_select = tok.is_dark ? ColorRgba::from_hex(0x3DDC97) : ColorRgba::from_hex(0x047857);
        cached_out_cross  = tok.is_dark ? ColorRgba::from_hex(0xF5A524) : ColorRgba::from_hex(0xD97706);
    }

    void release_all_handles_no_gl() noexcept {
        msaa_fbo.release(); msaa_hdr_tex.release(); msaa_id_tex.release(); msaa_depth_rbo.release();
        hdr_fbo.release(); hdr_tex.release(); id_tex.release(); hdr_depth_rbo.release();
        resolve_fbo.release(); resolve_tex.release();
        for (std::size_t i = 0; i < kBloomLevels; ++i) { bloom_fbo[i].release(); bloom_tex[i].release(); }
        shadow_fbo.release(); shadow_depth_tex.release();
        brdf_lut_tex.release(); albedo_ao_tex.release(); mat_norm_tex.release(); oled_tex.release(); pmod_oled_tex.release();
        board_mesh.release(); pmod_oled_mesh.release(); pmod_acl_mesh.release(); pmod_ssd_mesh.release();
        quad_vbo.release(); quad_vao.release(); bb_inst_vbo.release(); bb_vao.release();
        shadow_prog.release(); scene_prog.release(); billboard_prog.release();
        msaa_resolve_prog.release(); bloom_down_prog.release(); bloom_up_prog.release(); composite_prog.release();
    }

    void release_fbo() noexcept {
        msaa_fbo.reset(); msaa_hdr_tex.reset(); msaa_id_tex.reset(); msaa_depth_rbo.reset();
        hdr_fbo.reset(); hdr_tex.reset(); id_tex.reset(); hdr_depth_rbo.reset();
        resolve_fbo.reset(); resolve_tex.reset();
        for (std::size_t i = 0; i < kBloomLevels; ++i) { bloom_fbo[i].reset(); bloom_tex[i].reset(); bloom_w[i] = bloom_h[i] = 0u; }
        fbo_w = fbo_h = 0u; fbo_msaa = false; fbo_samples = 1u; id_mrt_active = false;
    }

    void release_shadow_map() noexcept {
        shadow_fbo.reset(); shadow_depth_tex.reset(); shadow_res = 0u; shadow_dirty = true;
    }

    void destroy_gl() {
        join_bake_thread();
        { std::lock_guard<std::mutex> lk(bake_mutex); pending_bake.reset(); bake_finished = false; }
        stats.pcb_baked = stats.pcb_bake_done = false;
        if (!initialized && !procs_loaded) return;
        release_fbo(); release_shadow_map();
        brdf_lut_tex.reset(); albedo_ao_tex.reset(); mat_norm_tex.reset(); oled_tex.reset(); pmod_oled_tex.reset();
        vga_tex.release();
        board_mesh.reset(); pmod_oled_mesh.reset(); pmod_acl_mesh.reset(); pmod_ssd_mesh.reset();
        quad_vbo.reset(); quad_vao.reset(); bb_inst_vbo.reset(); bb_vao.reset();
        shadow_prog.reset(); scene_prog.reset(); billboard_prog.reset();
        msaa_resolve_prog.reset(); bloom_down_prog.reset(); bloom_up_prog.reset(); composite_prog.reset();
        initialized = procs_loaded = false;
    }

    bool ensure_shadow_map(QualityTier tier) {
        const uint32_t target = std::min(tier == QualityTier::Gpu ? 2048u : 1024u, static_cast<uint32_t>(std::max(max_tex_size, 512)));
        if (shadow_fbo && shadow_res == target) return false;
        release_shadow_map();
        shadow_depth_tex = make_tex2d(GL_DEPTH_COMPONENT24, static_cast<GLsizei>(target), static_cast<GLsizei>(target),
                                      GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr, GL_LINEAR, GL_CLAMP_TO_BORDER);
        constexpr std::array<float, 4> kB{1.f, 1.f, 1.f, 1.f};
        gl.TexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, kB.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindTexture(GL_TEXTURE_2D, 0);

        GLuint fbo = 0u; gl.GenFramebuffers(1, &fbo); shadow_fbo.reset(&gl, fbo);
        gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadow_depth_tex.id, 0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_shadow_map();
            throw std::runtime_error("Shadow framebuffer incomplete");
        }
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        shadow_res = target; stats.shadow_map_res = target; shadow_dirty = true;
        return true;
    }

    bool ensure_fbo(uint32_t w, uint32_t h, QualityTier tier) {
        const uint32_t md = static_cast<uint32_t>(std::max(max_tex_size, 1));
        const uint32_t cw = std::clamp(w, 1u, md), ch = std::clamp(h, 1u, md);
        const int cap = std::min({4, max_samples, max_color_tex_samples, max_integer_samples});
        bool want_msaa = (tier == QualityTier::Gpu) && (cap >= 2) && !msaa_disabled;
        if (resolve_fbo && fbo_w == cw && fbo_h == ch && fbo_msaa == want_msaa) return false;
        release_fbo();

        const auto gw = static_cast<GLsizei>(cw), gh = static_cast<GLsizei>(ch);
        auto gen_fbo = [&]() { GLuint f = 0u; gl.GenFramebuffers(1, &f); return GlFbo(&gl, f); };
        auto attach_depth = [&](GlRbo& rbo, GLsizei samps) {
            GLuint r = 0u; gl.GenRenderbuffers(1, &r); rbo.reset(&gl, r);
            gl.BindRenderbuffer(GL_RENDERBUFFER, r);
            if (samps > 1) gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, samps, GL_DEPTH_COMPONENT24, gw, gh);
            else gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, gw, gh);
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r);
        };

        // 1. Final sRGB resolve target
        resolve_tex = make_tex2d(GL_RGBA8, gw, gh, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR);
        resolve_fbo = gen_fbo();
        gl.BindFramebuffer(GL_FRAMEBUFFER, resolve_fbo.id);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolve_tex.id, 0);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("Composite resolve FBO incomplete");
        }

        // 2. Single-sample Linear HDR + Part-ID MRT FBO
        hdr_tex = make_tex2d(GL_RGBA16F, gw, gh, GL_RGBA, GL_HALF_FLOAT, nullptr, GL_LINEAR);
        id_tex  = make_tex2d(GL_R16UI,   gw, gh, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr, GL_NEAREST);
        hdr_fbo = gen_fbo();
        gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_fbo.id);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdr_tex.id, 0);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, id_tex.id, 0);
        constexpr std::array<GLenum, 2> kMrt2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
        gl.DrawBuffers(2, kMrt2.data());
        if (!want_msaa) attach_depth(hdr_depth_rbo, 1);

        id_mrt_active = true;
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
            gl.DrawBuffers(1, &kMrt1); id_tex.reset(); id_mrt_active = false;
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("Linear HDR FBO incomplete");
            }
        }

        // 3. Optional 4x MSAA HDR + Part-ID MRT FBO with clean fallback
        uint32_t actual_samples = 1u;
        if (want_msaa) {
            const auto samps = static_cast<GLsizei>(cap);
            glGenTextures(1, &msaa_hdr_tex.id);
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr_tex.id);
            gl.TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samps, GL_RGBA16F, gw, gh, GL_TRUE);
            if (id_mrt_active) {
                glGenTextures(1, &msaa_id_tex.id);
                glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_id_tex.id);
                gl.TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samps, GL_R16UI, gw, gh, GL_TRUE);
            }
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
            msaa_fbo = gen_fbo();
            gl.BindFramebuffer(GL_FRAMEBUFFER, msaa_fbo.id);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr_tex.id, 0);
            if (id_mrt_active) {
                gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, msaa_id_tex.id, 0);
                gl.DrawBuffers(2, kMrt2.data());
            } else gl.DrawBuffers(1, &kMrt1);
            attach_depth(msaa_depth_rbo, samps);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                actual_samples = static_cast<uint32_t>(samps);
            } else {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                msaa_fbo.reset(); msaa_hdr_tex.reset(); msaa_id_tex.reset(); msaa_depth_rbo.reset();
                msaa_disabled = stats.msaa_fallback = true; want_msaa = false;
                gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_fbo.id);
                attach_depth(hdr_depth_rbo, 1);
                if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                    gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo();
                    throw std::runtime_error("Single-sample HDR FBO incomplete after MSAA fallback");
                }
            }
        }

        // 4. 4-Level Bloom Chain
        uint32_t bw = cw, bh = ch;
        for (std::size_t lvl = 0; lvl < kBloomLevels; ++lvl) {
            bw = std::max(1u, bw >> 1u); bh = std::max(1u, bh >> 1u);
            bloom_w[lvl] = bw; bloom_h[lvl] = bh;
            bloom_tex[lvl] = make_tex2d(GL_RGBA16F, static_cast<GLsizei>(bw), static_cast<GLsizei>(bh), GL_RGBA, GL_HALF_FLOAT, nullptr, GL_LINEAR);
            bloom_fbo[lvl] = gen_fbo();
            gl.BindFramebuffer(GL_FRAMEBUFFER, bloom_fbo[lvl].id);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex[lvl].id, 0);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("HDR bloom FBO incomplete");
            }
        }

        gl.BindFramebuffer(GL_FRAMEBUFFER, 0); gl.BindRenderbuffer(GL_RENDERBUFFER, 0); glBindTexture(GL_TEXTURE_2D, 0);
        fbo_w = cw; fbo_h = ch; fbo_msaa = want_msaa; fbo_samples = actual_samples;
        stats.fbo_w = cw; stats.fbo_h = ch; stats.msaa_samples = actual_samples; stats.id_mrt_active = id_mrt_active;
        return true;
    }

    void apply_pcb_anisotropy(QualityTier tier) {
        const float aniso = (tier == QualityTier::Gpu) ? supported_max_anisotropy : 1.0f;
        if (supported_max_anisotropy > 1.0f) {
            for (GLuint tid : {albedo_ao_tex.id, mat_norm_tex.id}) {
                if (tid != 0u) { glBindTexture(GL_TEXTURE_2D, tid); glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso); }
            }
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        applied_anisotropy = stats.max_anisotropy = aniso;
    }

    void upload_pcb_textures(const PcbTextureSet& tex, bool is_final) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        auto up = [&](GLuint tid, GLint ifmt, const std::vector<uint8_t>& base, const std::vector<PcbMipLevel>& mips) {
            glBindTexture(GL_TEXTURE_2D, tid);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(mips.size()));
            glTexImage2D(GL_TEXTURE_2D, 0, ifmt, static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, base.data());
            for (std::size_t i = 0; i < mips.size(); ++i)
                glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(i + 1u), ifmt, static_cast<GLsizei>(mips[i].width), static_cast<GLsizei>(mips[i].height), 0, GL_RGBA, GL_UNSIGNED_BYTE, mips[i].rgba.data());
        };
        up(albedo_ao_tex.id, GL_SRGB8_ALPHA8, tex.albedo_ao_rgba, tex.albedo_ao_mips);
        up(mat_norm_tex.id,  GL_RGBA8,        tex.material_normal_rgba, tex.material_normal_mips);
        glBindTexture(GL_TEXTURE_2D, 0);
        apply_pcb_anisotropy(stats.tier);
        stats.pcb_tex_res = tex.width;
        if (is_final) stats.pcb_baked = true;
    }

    bool poll_and_upload_bake() {
        std::optional<PcbTextureSet> ready;
        bool fin = false;
        {
            std::lock_guard<std::mutex> lk(bake_mutex);
            if (pending_bake) { ready = std::move(pending_bake); pending_bake.reset(); }
            fin = bake_finished;
        }
        if (ready) { upload_pcb_textures(*ready, true); stats.pcb_bake_done = true; return true; }
        if (fin && !stats.pcb_bake_done) stats.pcb_bake_done = true;
        return false;
    }

    void render_shadow_pass(const SceneFrame& frame, const ShadowFrustum& fr) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, shadow_fbo.id);
        glViewport(0, 0, static_cast<GLsizei>(shadow_res), static_cast<GLsizei>(shadow_res));
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f, 1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);
        gl.UseProgram(shadow_prog.id);
        gl.UniformMatrix4fv(sh_light_vp, 1, GL_FALSE, fr.light_vp.m.data());

        const Mat4 id = Mat4::identity();
        gl.BindVertexArray(board_mesh.vao.id);
        for (const auto& r : ranges) {
            if (r.kind == SubmeshKind::DeskPlane || r.kind == SubmeshKind::LedLens) continue;
            const Mat4* m = &id;
            if (r.kind == SubmeshKind::SwitchLever || r.kind == SubmeshKind::ButtonPlunger)
                for (const auto& dp : frame.dynamic_parts) if (dp.part_id == r.owner_part_id) { m = &dp.model; break; }
            gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, m->m.data());
            GlMesh::draw(r);
        }
        if (pmod_oled_mesh.vao) {
            if (const auto tf = pmod_oled_card_transform(frame.pmod_cards.oled_port)) {
                gl.BindVertexArray(pmod_oled_mesh.vao.id);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                GlMesh::draw(pmod_oled_body_range); GlMesh::draw(pmod_oled_glass_range);
            }
        }
        if (pmod_acl_mesh.vao) {
            if (const auto tf = pmod_acl_card_transform(frame.pmod_cards.acl_port, frame.pmod_cards.acl_pitch_deg, frame.pmod_cards.acl_roll_deg)) {
                gl.BindVertexArray(pmod_acl_mesh.vao.id);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                GlMesh::draw(pmod_acl_body_range);
            }
        }
        if (pmod_ssd_mesh.vao) {
            if (const auto tf = pmod_ssd_card_transform(frame.pmod_cards.ssd_port)) {
                gl.BindVertexArray(pmod_ssd_mesh.vao.id);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                GlMesh::draw(pmod_ssd_body_range);
            }
        }
        gl.BindVertexArray(0);
        glDisable(GL_POLYGON_OFFSET_FILL);
        ++stats.shadow_renders;
    }

    bool force_software{false}, initialized{false}, procs_loaded{false};
    Gl3Procs gl{};
    std::string renderer_name{};
    QualityTier detected_tier{QualityTier::Gpu};
    std::optional<QualityTier> tier_override{};
    GLint max_samples{1}, max_color_tex_samples{1}, max_integer_samples{1}, max_tex_size{2048};
    float supported_max_anisotropy{1.0f}, applied_anisotropy{1.0f};

    GlProg shadow_prog, scene_prog, billboard_prog, msaa_resolve_prog, bloom_down_prog, bloom_up_prog, composite_prog;
    GLint sh_light_vp{-1}, sh_model{-1};
    GLint u_model{-1}, u_view_proj{-1}, u_draw_mode{-1}, u_camera_pos{-1};
    GLint u_albedo_ao{-1}, u_mat_norm{-1}, u_oled_tex{-1}, u_oled_on{-1}, u_oled_inv{-1}, u_oled_entire{-1}, u_oled_contrast{-1};
    GLint u_brdf_lut{-1}, u_shadow_map{-1}, u_light_vp{-1}, u_key_light_dir{-1}, u_shadow_texel_mm{-1}, u_shadow_inv_res{-1};
    GLint u_led_pos{-1}, u_led_color_int{-1}, u_led_lens_emit{-1}, u_oled_center{-1}, u_oled_spill_color{-1};
    GLint u_bg_edge{-1}, u_bg_center{-1}, u_is_light_theme{-1}, u_lighting_rig{-1}, u_top_blend{-1};
    GLint bb_view_proj{-1}, bb_cam_right{-1}, bb_cam_up{-1};
    GLint mr_msaa_hdr{-1}, mr_msaa_id{-1}, mr_sample_count{-1}, mr_has_id{-1};
    GLint bd_src_tex{-1}, bd_inv_src_size{-1}, bd_first_pass{-1}, bd_threshold{-1}, bd_knee{-1};
    GLint bu_src_tex{-1}, bu_inv_src_size{-1}, bu_filter_radius{-1};
    GLint cmp_hdr_tex{-1}, cmp_bloom_tex{-1}, cmp_id_tex{-1}, cmp_inv_tex_size{-1}, cmp_enable_fxaa{-1}, cmp_bloom_strength{-1};
    GLint cmp_has_id{-1}, cmp_hovered_id{-1}, cmp_selected_id{-1}, cmp_cross_id_min{-1}, cmp_cross_id_max{-1};
    GLint cmp_outline_hover{-1}, cmp_outline_select{-1}, cmp_outline_cross{-1};

    ThemeId theme_id{ThemeId::ObsidianStudio};
    LightingRig lighting_rig{LightingRig::Studio};
    int cached_is_light{0};
    Vec3 cached_bg_edge{}, cached_bg_center{};
    float cached_bloom_strength{0.28f};
    ColorRgba cached_out_hover{}, cached_out_select{}, cached_out_cross{};

    GlMesh board_mesh, pmod_oled_mesh, pmod_acl_mesh, pmod_ssd_mesh;
    std::vector<DrawRange> ranges{};
    DrawRange pmod_oled_body_range{}, pmod_oled_glass_range{}, pmod_acl_body_range{}, pmod_ssd_body_range{};
    std::array<DrawRange, 14> pmod_ssd_seg_ranges{};
    GlVao quad_vao, bb_vao;
    GlBuf quad_vbo, bb_inst_vbo;
    std::vector<BbInst> bb_batch{};

    GlTex albedo_ao_tex, mat_norm_tex, oled_tex, pmod_oled_tex, brdf_lut_tex;
    VgaTexture vga_tex{};

    GlFbo shadow_fbo; GlTex shadow_depth_tex;
    uint32_t shadow_res{0u}; bool shadow_dirty{true}; uint64_t last_shadow_hash{0u};
    ShadowFrustum cached_frustum{};

    GlFbo msaa_fbo, hdr_fbo, resolve_fbo;
    GlTex msaa_hdr_tex, msaa_id_tex, hdr_tex, id_tex, resolve_tex;
    GlRbo msaa_depth_rbo, hdr_depth_rbo;
    static constexpr std::size_t kBloomLevels = 4u;
    std::array<GlFbo, kBloomLevels> bloom_fbo{};
    std::array<GlTex, kBloomLevels> bloom_tex{};
    std::array<uint32_t, kBloomLevels> bloom_w{}, bloom_h{};
    uint32_t fbo_w{0u}, fbo_h{0u}, fbo_samples{1u};
    bool fbo_msaa{false}, id_mrt_active{false}, msaa_disabled{false};

    std::array<Vec3, 12> led_positions{};
    Vec3 oled_center{}, oled_spill_color{};
    std::array<uint8_t, 128u * 32u> oled_bytes{}, pmod_oled_bytes{};
    bool oled_dirty{true}, pmod_oled_dirty{true}, pending_redraw{true};

    std::mutex bake_mutex{};
    std::optional<PcbTextureSet> pending_bake{};
    bool bake_finished{false};
    std::thread bake_thread{};
    GlRendererStats stats{};
};

GlRenderer::GlRenderer(bool force_software) : impl_(std::make_unique<Impl>(force_software)) {}
GlRenderer::~GlRenderer() = default;

void GlRenderer::init() {
    if (impl_->initialized) return;
    try {
        impl_->gl.load();
        impl_->procs_loaded = true;
        const auto& gl = impl_->gl;
        const GLubyte* raw_r = glGetString(GL_RENDERER);
        impl_->renderer_name = raw_r ? reinterpret_cast<const char*>(raw_r) : "Unknown GL Renderer";
        impl_->detected_tier = select_tier(impl_->renderer_name, impl_->force_software);
        impl_->stats.tier = impl_->tier_override.value_or(impl_->detected_tier);

        glGetIntegerv(GL_MAX_SAMPLES, &impl_->max_samples);
        glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &impl_->max_color_tex_samples);
        glGetIntegerv(GL_MAX_INTEGER_SAMPLES, &impl_->max_integer_samples);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &impl_->max_tex_size);
        impl_->supported_max_anisotropy = gl.query_max_anisotropy(16.0f);

        impl_->shadow_prog       = link_program(gl, kShadowVertSrc, kShadowFragSrc);
        impl_->scene_prog        = link_program(gl, kSceneVertSrc, kSceneFragSrc);
        impl_->billboard_prog    = link_program(gl, kBillboardVertSrc, kBillboardFragSrc);
        impl_->msaa_resolve_prog = link_program(gl, kFullscreenVertSrc, kMsaaResolveFragSrc);
        impl_->bloom_down_prog   = link_program(gl, kFullscreenVertSrc, kBloomDownFragSrc);
        impl_->bloom_up_prog     = link_program(gl, kFullscreenVertSrc, kBloomUpFragSrc);
        impl_->composite_prog    = link_program(gl, kFullscreenVertSrc, kCompositeFragSrc);

        auto bind_u = [&](GLuint prog, std::initializer_list<std::pair<GLint*, const char*>> list) {
            for (const auto& [dst, name] : list) *dst = gl.GetUniformLocation(prog, name);
        };
        bind_u(impl_->shadow_prog.id, {{&impl_->sh_light_vp, "u_light_vp"}, {&impl_->sh_model, "u_model"}});
        bind_u(impl_->scene_prog.id, {
            {&impl_->u_model, "u_model"}, {&impl_->u_view_proj, "u_view_proj"}, {&impl_->u_draw_mode, "u_draw_mode"},
            {&impl_->u_camera_pos, "u_camera_pos"}, {&impl_->u_albedo_ao, "u_albedo_ao"}, {&impl_->u_mat_norm, "u_mat_norm"},
            {&impl_->u_oled_tex, "u_oled_tex"}, {&impl_->u_oled_on, "u_oled_on"}, {&impl_->u_oled_inv, "u_oled_inv"},
            {&impl_->u_oled_entire, "u_oled_entire"}, {&impl_->u_oled_contrast, "u_oled_contrast"},
            {&impl_->u_brdf_lut, "u_brdf_lut"}, {&impl_->u_shadow_map, "u_shadow_map"}, {&impl_->u_light_vp, "u_light_vp"},
            {&impl_->u_key_light_dir, "u_key_light_dir"}, {&impl_->u_shadow_texel_mm, "u_shadow_texel_mm"},
            {&impl_->u_shadow_inv_res, "u_shadow_inv_res"}, {&impl_->u_led_pos, "u_led_pos"},
            {&impl_->u_led_color_int, "u_led_color_int"}, {&impl_->u_led_lens_emit, "u_led_lens_emit"},
            {&impl_->u_oled_center, "u_oled_center"}, {&impl_->u_oled_spill_color, "u_oled_spill_color"},
            {&impl_->u_bg_edge, "u_bg_edge"}, {&impl_->u_bg_center, "u_bg_center"},
            {&impl_->u_is_light_theme, "u_is_light_theme"}, {&impl_->u_lighting_rig, "u_lighting_rig"}, {&impl_->u_top_blend, "u_top_blend"}});
        bind_u(impl_->billboard_prog.id, {{&impl_->bb_view_proj, "u_view_proj"}, {&impl_->bb_cam_right, "u_cam_right"}, {&impl_->bb_cam_up, "u_cam_up"}});
        bind_u(impl_->msaa_resolve_prog.id, {{&impl_->mr_msaa_hdr, "u_msaa_hdr"}, {&impl_->mr_msaa_id, "u_msaa_id"}, {&impl_->mr_sample_count, "u_sample_count"}, {&impl_->mr_has_id, "u_has_id"}});
        bind_u(impl_->bloom_down_prog.id, {{&impl_->bd_src_tex, "u_src_tex"}, {&impl_->bd_inv_src_size, "u_inv_src_size"}, {&impl_->bd_first_pass, "u_first_pass"}, {&impl_->bd_threshold, "u_threshold"}, {&impl_->bd_knee, "u_knee"}});
        bind_u(impl_->bloom_up_prog.id, {{&impl_->bu_src_tex, "u_src_tex"}, {&impl_->bu_inv_src_size, "u_inv_src_size"}, {&impl_->bu_filter_radius, "u_filter_radius"}});
        bind_u(impl_->composite_prog.id, {
            {&impl_->cmp_hdr_tex, "u_hdr_tex"}, {&impl_->cmp_bloom_tex, "u_bloom_tex"}, {&impl_->cmp_id_tex, "u_id_tex"},
            {&impl_->cmp_inv_tex_size, "u_inv_tex_size"}, {&impl_->cmp_enable_fxaa, "u_enable_fxaa"}, {&impl_->cmp_bloom_strength, "u_bloom_strength"},
            {&impl_->cmp_has_id, "u_has_id"}, {&impl_->cmp_hovered_id, "u_hovered_id"}, {&impl_->cmp_selected_id, "u_selected_id"},
            {&impl_->cmp_cross_id_min, "u_cross_id_min"}, {&impl_->cmp_cross_id_max, "u_cross_id_max"},
            {&impl_->cmp_outline_hover, "u_outline_color_hover"}, {&impl_->cmp_outline_select, "u_outline_color_select"}, {&impl_->cmp_outline_cross, "u_outline_color_cross"}});

        MeshData mesh = generate_zedboard_mesh();
        impl_->stats.triangles = mesh.total_triangles();
        impl_->ranges = std::move(mesh.ranges);
        impl_->board_mesh.upload(gl, mesh.vertices, mesh.indices);

        const auto oled_c = generate_pmod_oled_card_mesh();
        impl_->pmod_oled_body_range = oled_c.body; impl_->pmod_oled_glass_range = oled_c.glass;
        impl_->pmod_oled_mesh.upload(gl, oled_c.vertices, oled_c.indices);
        const auto acl_c = generate_pmod_acl_card_mesh();
        impl_->pmod_acl_body_range = acl_c.body;
        impl_->pmod_acl_mesh.upload(gl, acl_c.vertices, acl_c.indices);
        const auto ssd_c = generate_pmod_ssd_card_mesh();
        impl_->pmod_ssd_body_range = ssd_c.body; impl_->pmod_ssd_seg_ranges = ssd_c.seg_ranges;
        impl_->pmod_ssd_mesh.upload(gl, ssd_c.vertices, ssd_c.indices);

        // Fullscreen quad VAO + Instanced billboard VAO sharing the unit quad VBO
        constexpr std::array<float, 12> kQuad{-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
        GLuint qva = 0u, qvb = 0u, bva = 0u, bvb = 0u;
        gl.GenVertexArrays(1, &qva); gl.GenBuffers(1, &qvb);
        impl_->quad_vao.reset(&gl, qva); impl_->quad_vbo.reset(&gl, qvb);
        gl.BindVertexArray(qva); gl.BindBuffer(GL_ARRAY_BUFFER, qvb);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(kQuad)), kQuad.data(), GL_STATIC_DRAW);
        gl.EnableVertexAttribArray(0); gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

        gl.GenVertexArrays(1, &bva); gl.GenBuffers(1, &bvb);
        impl_->bb_vao.reset(&gl, bva); impl_->bb_inst_vbo.reset(&gl, bvb);
        gl.BindVertexArray(bva);
        gl.BindBuffer(GL_ARRAY_BUFFER, qvb);
        gl.EnableVertexAttribArray(0); gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        gl.BindBuffer(GL_ARRAY_BUFFER, bvb);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(256u * sizeof(BbInst)), nullptr, GL_STREAM_DRAW);
        const auto bst = static_cast<GLsizei>(sizeof(BbInst));
        gl.EnableVertexAttribArray(1); gl.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, bst, reinterpret_cast<const void*>(offsetof(BbInst, cx))); gl.VertexAttribDivisor(1, 1);
        gl.EnableVertexAttribArray(2); gl.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, bst, reinterpret_cast<const void*>(offsetof(BbInst, r)));  gl.VertexAttribDivisor(2, 1);
        gl.EnableVertexAttribArray(3); gl.VertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, bst, reinterpret_cast<const void*>(offsetof(BbInst, mode))); gl.VertexAttribDivisor(3, 1);
        gl.BindVertexArray(0);

        const auto brdf = generate_brdf_lut(128u);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        impl_->brdf_lut_tex = make_tex2d(GL_RG16F, 128, 128, GL_RG, GL_FLOAT, brdf.data(), GL_LINEAR);
        impl_->albedo_ao_tex = make_tex2d(GL_SRGB8_ALPHA8, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR_MIPMAP_LINEAR);
        impl_->mat_norm_tex  = make_tex2d(GL_RGBA8, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR_MIPMAP_LINEAR);
        impl_->upload_pcb_textures(bake_pcb_textures(256u), false);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        impl_->oled_tex      = make_tex2d(GL_R8, 128, 32, GL_RED, GL_UNSIGNED_BYTE, impl_->oled_bytes.data(), GL_NEAREST);
        impl_->pmod_oled_tex = make_tex2d(GL_R8, 128, 32, GL_RED, GL_UNSIGNED_BYTE, impl_->pmod_oled_bytes.data(), GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);

        impl_->ensure_shadow_map(impl_->stats.tier);
        impl_->initialized = impl_->pending_redraw = impl_->oled_dirty = impl_->pmod_oled_dirty = true;

        const uint32_t res = std::min(impl_->stats.tier == QualityTier::Gpu ? 4096u : 2048u, static_cast<uint32_t>(std::max(impl_->max_tex_size, 256)));
        impl_->bake_finished = impl_->stats.pcb_baked = impl_->stats.pcb_bake_done = false;
        impl_->bake_thread = std::thread([impl = impl_.get(), res]() {
            try {
                PcbTextureSet baked = load_or_bake_pcb_textures(res);
                std::lock_guard<std::mutex> lk(impl->bake_mutex);
                impl->pending_bake = std::move(baked); impl->bake_finished = true;
            } catch (...) {
                std::lock_guard<std::mutex> lk(impl->bake_mutex);
                impl->bake_finished = true;
            }
        });
    } catch (...) {
        impl_->destroy_gl();
        throw;
    }
}

void GlRenderer::destroy() { impl_->destroy_gl(); }

void GlRenderer::finish_pending_bake() {
    impl_->join_bake_thread();
    if (impl_->initialized && impl_->poll_and_upload_bake()) impl_->pending_redraw = true;
}

void GlRenderer::upload_oled_gddram(
    const std::array<uint8_t, 512>& gddram, const std::array<float, 128 * 32>& phosphor,
    bool display_on, bool inverted, bool entire_on, float contrast) {
    bool any_p = false;
    for (float v : phosphor) if (v > 1e-4f) { any_p = true; break; }
    std::array<uint8_t, 128u * 32u> next{};
    double acc = 0.0;
    const float sc = std::clamp(contrast, 0.0f, 1.0f);
    for (unsigned y = 0u; y < 32u; ++y) {
        const std::size_t pb = (y / 8u) * 128u;
        const auto bm = static_cast<uint8_t>(1u << (y & 7u));
        for (unsigned x = 0u; x < 128u; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * 128u + x;
            float p = phosphor[idx];
            if (!any_p && display_on) {
                if (entire_on) p = sc;
                else { const bool bit = (gddram[pb + x] & bm) != 0u; p = (inverted ? !bit : bit) ? sc : 0.0f; }
            }
            const float cl = std::clamp(p, 0.0f, 1.0f);
            next[idx] = static_cast<uint8_t>(std::lround(cl * 255.0f));
            acc += cl;
        }
    }
    if (next != impl_->oled_bytes) {
        impl_->oled_bytes = next;
        const float avg = static_cast<float>(acc / static_cast<double>(next.size())) * 1.6f;
        impl_->oled_spill_color = {0.14f * avg, 0.85f * avg, 0.98f * avg};
        impl_->oled_dirty = true;
    }
}

void GlRenderer::upload_pmod_oled_gddram(const uint8_t* gddram_512) {
    std::array<uint8_t, 128u * 32u> next{};
    if (gddram_512 != nullptr) {
        for (unsigned y = 0u; y < 32u; ++y) {
            const std::size_t pb = (y / 8u) * 128u;
            const auto bm = static_cast<uint8_t>(1u << (y & 7u));
            for (unsigned x = 0u; x < 128u; ++x) next[static_cast<std::size_t>(y) * 128u + x] = (gddram_512[pb + x] & bm) ? 255u : 0u;
        }
    }
    if (next != impl_->pmod_oled_bytes) { impl_->pmod_oled_bytes = next; impl_->pmod_oled_dirty = true; }
}

void GlRenderer::upload_vga_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool lin) { if (impl_->initialized) impl_->vga_tex.upload_rgba(rgba, w, h, lin); }
void GlRenderer::clear_vga() noexcept { if (impl_->initialized) impl_->vga_tex.release(); }
uint32_t GlRenderer::vga_texture_id() const noexcept { return impl_->initialized ? impl_->vga_tex.id() : 0u; }

void GlRenderer::set_tier_override(std::optional<QualityTier> ov) {
    impl_->tier_override = ov;
    const QualityTier nt = ov.value_or(impl_->detected_tier);
    if (nt != impl_->stats.tier) { impl_->stats.tier = nt; impl_->shadow_dirty = impl_->pending_redraw = true; }
}

void GlRenderer::set_backdrop_theme(ThemeId theme, LightingRig rig) {
    if (impl_->theme_id != theme || impl_->lighting_rig != rig) {
        if (impl_->lighting_rig != rig) impl_->shadow_dirty = true;
        impl_->theme_id = theme; impl_->lighting_rig = rig;
        impl_->update_theme_cache();
        impl_->pending_redraw = true;
    }
}

void GlRenderer::render(const SceneFrame& frame, uint32_t vp_w, uint32_t vp_h) {
    if (!impl_->initialized) return;
    const QualityTier tier = impl_->tier_override.value_or(impl_->detected_tier);
    impl_->stats.tier = tier;
    const float des_aniso = (tier == QualityTier::Gpu) ? impl_->supported_max_anisotropy : 1.0f;
    if (std::abs(des_aniso - impl_->applied_anisotropy) > 1e-3f) impl_->apply_pcb_anisotropy(tier);

    const bool fbo_r = impl_->ensure_fbo(vp_w, vp_h, tier);
    const bool sh_r  = impl_->ensure_shadow_map(tier);
    const bool bk_u  = impl_->poll_and_upload_bake();
    if (!(frame.needs_redraw || fbo_r || sh_r || impl_->oled_dirty || impl_->pmod_oled_dirty || bk_u || impl_->pending_redraw)) return;

    const auto& gl = impl_->gl;
    glDisable(GL_FRAMEBUFFER_SRGB);

    auto sync_oled = [&](bool& dirty, GLuint tid, const std::array<uint8_t, 128u * 32u>& buf) {
        if (!dirty) return;
        glBindTexture(GL_TEXTURE_2D, tid); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 32, GL_RED, GL_UNSIGNED_BYTE, buf.data());
        glBindTexture(GL_TEXTURE_2D, 0); dirty = false;
    };
    sync_oled(impl_->oled_dirty, impl_->oled_tex.id, impl_->oled_bytes);
    sync_oled(impl_->pmod_oled_dirty, impl_->pmod_oled_tex.id, impl_->pmod_oled_bytes);

    // Pass 0: Cached Shadow Map
    const uint64_t shash = compute_shadow_fingerprint(frame, impl_->lighting_rig, impl_->shadow_res);
    if (impl_->shadow_dirty || shash != impl_->last_shadow_hash) {
        const bool has_acl = (frame.pmod_cards.acl_port >= 0 && frame.pmod_cards.acl_port <= 3);
        const bool has_any = has_acl || (frame.pmod_cards.oled_port >= 0 && frame.pmod_cards.oled_port <= 3)
                                     || (frame.pmod_cards.ssd_port >= 0 && frame.pmod_cards.ssd_port <= 3);
        impl_->cached_frustum = compute_board_shadow_frustum(impl_->lighting_rig, frame.camera_yaw_deg, frame.camera_pitch_deg, impl_->shadow_res, has_any, has_acl);
        impl_->render_shadow_pass(frame, impl_->cached_frustum);
        impl_->last_shadow_hash = shash; impl_->shadow_dirty = false;
    }

    // Pass 1: HDR + Part-ID MRT Scene
    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->fbo_msaa ? impl_->msaa_fbo.id : impl_->hdr_fbo.id);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));
    constexpr std::array<GLenum, 2> kMrt2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
    gl.DrawBuffers(impl_->id_mrt_active ? 2 : 1, impl_->id_mrt_active ? kMrt2.data() : &kMrt1);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_BLEND);

    const std::array<GLfloat, 4> clear_hdr{impl_->cached_bg_edge.x, impl_->cached_bg_edge.y, impl_->cached_bg_edge.z, 1.0f};
    gl.ClearBufferfv(GL_COLOR, 0, clear_hdr.data());
    if (impl_->id_mrt_active) { constexpr std::array<GLuint, 4> kZ{}; gl.ClearBufferuiv(GL_COLOR, 1, kZ.data()); }
    glClear(GL_DEPTH_BUFFER_BIT);

    gl.UseProgram(impl_->scene_prog.id);
    gl.UniformMatrix4fv(impl_->u_view_proj, 1, GL_FALSE, frame.view_proj.m.data());
    gl.Uniform3f(impl_->u_camera_pos, frame.camera_pos.x, frame.camera_pos.y, frame.camera_pos.z);
    gl.UniformMatrix4fv(impl_->u_light_vp, 1, GL_FALSE, impl_->cached_frustum.light_vp.m.data());
    gl.Uniform3f(impl_->u_key_light_dir, impl_->cached_frustum.light_dir.x, impl_->cached_frustum.light_dir.y, impl_->cached_frustum.light_dir.z);
    gl.Uniform1f(impl_->u_shadow_texel_mm, impl_->cached_frustum.texel_world_mm);
    gl.Uniform1f(impl_->u_shadow_inv_res, 1.0f / static_cast<float>(std::max(impl_->shadow_res, 1u)));
    gl.Uniform3f(impl_->u_bg_edge, impl_->cached_bg_edge.x, impl_->cached_bg_edge.y, impl_->cached_bg_edge.z);
    gl.Uniform3f(impl_->u_bg_center, impl_->cached_bg_center.x, impl_->cached_bg_center.y, impl_->cached_bg_center.z);
    gl.Uniform1i(impl_->u_is_light_theme, impl_->cached_is_light);
    gl.Uniform1i(impl_->u_lighting_rig, static_cast<GLint>(impl_->lighting_rig));
    gl.Uniform1f(impl_->u_top_blend, top_lamp_blend(quantize_deg(frame.camera_pitch_deg)));

    const std::array<std::pair<GLint, GLuint>, 5> kTexBinds{{
        {impl_->u_albedo_ao, impl_->albedo_ao_tex.id}, {impl_->u_mat_norm, impl_->mat_norm_tex.id},
        {impl_->u_oled_tex, impl_->oled_tex.id}, {impl_->u_brdf_lut, impl_->brdf_lut_tex.id},
        {impl_->u_shadow_map, impl_->shadow_depth_tex.id}}};
    for (int u = 0; u < 5; ++u) {
        gl.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + u));
        glBindTexture(GL_TEXTURE_2D, kTexBinds[static_cast<std::size_t>(u)].second);
        gl.Uniform1i(kTexBinds[static_cast<std::size_t>(u)].first, u);
    }
    gl.Uniform1i(impl_->u_oled_on, 1); gl.Uniform1i(impl_->u_oled_inv, 0); gl.Uniform1i(impl_->u_oled_entire, 0); gl.Uniform1f(impl_->u_oled_contrast, 1.0f);

    std::array<float, 36> lp_flat{}; std::array<float, 48> lc_flat{};
    for (std::size_t i = 0; i < 12u; ++i) {
        lp_flat[i * 3u] = impl_->led_positions[i].x; lp_flat[i * 3u + 1u] = impl_->led_positions[i].y; lp_flat[i * 3u + 2u] = impl_->led_positions[i].z;
        const auto& l = frame.leds[i]; const Vec3 lin = srgb_u8_to_linear(l.r, l.g, l.b);
        lc_flat[i * 4u] = lin.x; lc_flat[i * 4u + 1u] = lin.y; lc_flat[i * 4u + 2u] = lin.z; lc_flat[i * 4u + 3u] = l.intensity;
    }
    gl.Uniform3fv(impl_->u_led_pos, 12, lp_flat.data());
    gl.Uniform4fv(impl_->u_led_color_int, 12, lc_flat.data());
    gl.Uniform3f(impl_->u_oled_center, impl_->oled_center.x, impl_->oled_center.y, impl_->oled_center.z);
    gl.Uniform3f(impl_->u_oled_spill_color, impl_->oled_spill_color.x, impl_->oled_spill_color.y, impl_->oled_spill_color.z);

    const Mat4 id = Mat4::identity(), cyc_m = Mat4::scale({7.5f, 1.0f, 9.0f});
    gl.BindVertexArray(impl_->board_mesh.vao.id);
    for (const auto& r : impl_->ranges) {
        if (r.kind == SubmeshKind::DeskPlane) {
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, cyc_m.m.data()); gl.Uniform1i(impl_->u_draw_mode, 1);
        } else if (r.kind == SubmeshKind::SwitchLever || r.kind == SubmeshKind::ButtonPlunger) {
            const Mat4* dm = &id;
            for (const auto& dp : frame.dynamic_parts) if (dp.part_id == r.owner_part_id) { dm = &dp.model; break; }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, dm->m.data()); gl.Uniform1i(impl_->u_draw_mode, 2);
        } else if (r.kind == SubmeshKind::LedLens) {
            Vec3 el{}; float ei = 0.0f;
            if (const PartSpec* p = find_part_by_id(r.owner_part_id); p && p->emissive_index >= 0 && p->emissive_index < 12) {
                const auto& l = frame.leds[static_cast<std::size_t>(p->emissive_index)];
                el = srgb_u8_to_linear(l.r, l.g, l.b); ei = l.intensity;
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, id.m.data());
            gl.Uniform4f(impl_->u_led_lens_emit, el.x, el.y, el.z, ei); gl.Uniform1i(impl_->u_draw_mode, 4);
        } else {
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, id.m.data());
            gl.Uniform1i(impl_->u_draw_mode, r.kind == SubmeshKind::BoardTop ? 0 : (r.kind == SubmeshKind::OledGlass ? 3 : 2));
        }
        GlMesh::draw(r);
    }

    // Pass 1a: Snap-on Pmod cards
    if (impl_->pmod_oled_mesh.vao) {
        if (const auto tf = pmod_oled_card_transform(frame.pmod_cards.oled_port)) {
            gl.BindVertexArray(impl_->pmod_oled_mesh.vao.id);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 2); GlMesh::draw(impl_->pmod_oled_body_range);
            if (impl_->pmod_oled_glass_range.index_count > 0u) {
                gl.ActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, impl_->pmod_oled_tex.id);
                gl.Uniform1i(impl_->u_oled_on, (frame.pmod_cards.oled_valid && frame.pmod_cards.oled_display_on) ? 1 : 0);
                gl.Uniform1i(impl_->u_oled_inv, frame.pmod_cards.oled_inverted ? 1 : 0);
                gl.Uniform1i(impl_->u_oled_entire, frame.pmod_cards.oled_entire_on ? 1 : 0);
                gl.Uniform1f(impl_->u_oled_contrast, static_cast<float>(frame.pmod_cards.oled_contrast) / 255.0f);
                gl.Uniform1i(impl_->u_draw_mode, 3); GlMesh::draw(impl_->pmod_oled_glass_range);
                glBindTexture(GL_TEXTURE_2D, impl_->oled_tex.id);
                gl.Uniform1i(impl_->u_oled_on, 1); gl.Uniform1i(impl_->u_oled_inv, 0); gl.Uniform1i(impl_->u_oled_entire, 0); gl.Uniform1f(impl_->u_oled_contrast, 1.0f);
            }
        }
    }
    if (impl_->pmod_acl_mesh.vao) {
        if (const auto tf = pmod_acl_card_transform(frame.pmod_cards.acl_port, frame.pmod_cards.acl_pitch_deg, frame.pmod_cards.acl_roll_deg)) {
            gl.BindVertexArray(impl_->pmod_acl_mesh.vao.id);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 2); GlMesh::draw(impl_->pmod_acl_body_range);
        }
    }
    if (impl_->pmod_ssd_mesh.vao) {
        if (const auto tf = pmod_ssd_card_transform(frame.pmod_cards.ssd_port)) {
            gl.BindVertexArray(impl_->pmod_ssd_mesh.vao.id);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 2); GlMesh::draw(impl_->pmod_ssd_body_range);
            gl.Uniform1i(impl_->u_draw_mode, 4);
            for (std::size_t i = 0u; i < 14u; ++i) {
                if (impl_->pmod_ssd_seg_ranges[i].index_count == 0u) continue;
                gl.Uniform4f(impl_->u_led_lens_emit, 1.0f, 0.08f, 0.04f, std::clamp(frame.pmod_cards.ssd_seg_glow[i], 0.0f, 1.0f));
                GlMesh::draw(impl_->pmod_ssd_seg_ranges[i]);
            }
        }
    }
    gl.BindVertexArray(0);

    // Pass 1b: Single-Draw-Call Instanced HDR Indicator Rings & Pmod Pin Logic Overlays
    impl_->bb_batch.clear();
    auto push_bb = [&](const Vec3& c, float rad, const Vec3& col, float inten, float mode) {
        impl_->bb_batch.push_back({c.x, c.y, c.z, rad, col.x, col.y, col.z, inten, mode});
    };
    for (std::size_t i = 0; i < 12u; ++i) {
        const auto& l = frame.leds[i];
        if (!l.unknown_x && !l.high_z && !l.fault) continue;
        const Vec3 col = l.fault ? Vec3{1.0f, 0.12f, 0.10f} : (l.high_z ? Vec3{0.22f, 0.55f, 1.0f} : Vec3{1.0f, 0.55f, 0.04f});
        const Vec3& p = impl_->led_positions[i];
        push_bb({p.x, p.y + 0.15f, p.z}, 5.2f, col, 1.0f, -1.0f);
    }
    const bool draw_pmod = frame.has_pmod_visual && frame.show_pin_overlays;
    const bool draw_probe = frame.show_pin_overlays && (frame.probed_pmod_mask != 0u);
    const auto& pins = cached_pmod_pin_specs();
    if (draw_pmod || draw_probe || frame.cross_highlight_pmod_index.has_value()) {
        static const Vec3 kCHigh = srgb_u8_to_linear(0x22, 0xD4, 0x7E), kCLow = srgb_u8_to_linear(0x52, 0x60, 0x71);
        static const Vec3 kCX = srgb_u8_to_linear(0xF5, 0xA5, 0x24), kCZ = srgb_u8_to_linear(0x8B, 0x94, 0x9E);
        static const Vec3 kCFault = srgb_u8_to_linear(0xEF, 0x44, 0x44), kCProbe = srgb_u8_to_linear(0x38, 0xBD, 0xF8);
        for (std::size_t i = 0; i < pins.size(); ++i) {
            const Vec3 to_cam = normalized(frame.camera_pos - pins[i].pin_tip_mm);
            const Vec3 bp = Vec3{pins[i].pin_tip_mm.x, pins[i].pin_tip_mm.y + 0.50f, pins[i].pin_tip_mm.z} + to_cam * 0.55f;
            const auto& pv = frame.pmod_pins[i];
            if (draw_pmod) {
                if (pv.level == ipc::PmodPinLevel::kHigh)      push_bb(bp, 0.72f, kCHigh, 1.12f, 3.0f);
                else if (pv.level == ipc::PmodPinLevel::kLow)  push_bb(bp, 0.70f, kCLow,  1.00f, 3.0f);
                else if (pv.level == ipc::PmodPinLevel::kX)    push_bb(bp, 0.72f, kCX,    1.12f, 3.0f);
                else                                           push_bb(bp, 0.80f, kCZ,    0.78f, 2.0f);
            }
            if (frame.show_pin_overlays && (((frame.probed_pmod_mask >> i) & 1u) != 0u)) push_bb(bp + to_cam * 0.04f, 1.06f, kCProbe, 1.10f, 2.0f);
            if (draw_pmod && pv.fault != ipc::PmodPinFault::kNone)                       push_bb(bp + to_cam * 0.08f, 1.24f, kCFault, 1.18f, 2.0f);
            if (frame.cross_highlight_pmod_index && *frame.cross_highlight_pmod_index == static_cast<uint8_t>(i))
                push_bb(bp + to_cam * 0.12f, 1.40f, kCX, 1.22f, 2.0f);
        }
    }
    auto add_pin_hi = [&](const std::optional<PickHit>& hit, const Vec3& col) {
        if (!hit || hit->kind != PickHit::Kind::PmodPin) return;
        for (const auto& pin : pins) if (pin.net_id == hit->id) {
            const Vec3 tc = normalized(frame.camera_pos - pin.pin_tip_mm);
            push_bb(Vec3{pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.50f, pin.pin_tip_mm.z} + tc * 0.65f, 1.65f, col, 1.0f, -2.0f);
            break;
        }
    };
    add_pin_hi(frame.hovered, {1.0f, 0.71f, 0.28f});
    add_pin_hi(frame.selected, {0.24f, 0.86f, 0.59f});

    if (!impl_->bb_batch.empty()) {
        gl.DrawBuffers(1, &kMrt1);
        gl.UseProgram(impl_->billboard_prog.id);
        gl.UniformMatrix4fv(impl_->bb_view_proj, 1, GL_FALSE, frame.view_proj.m.data());
        gl.Uniform3f(impl_->bb_cam_right, frame.view.at(0, 0), frame.view.at(0, 1), frame.view.at(0, 2));
        gl.Uniform3f(impl_->bb_cam_up, frame.view.at(1, 0), frame.view.at(1, 1), frame.view.at(1, 2));
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
        gl.BindVertexArray(impl_->bb_vao.id);
        gl.BindBuffer(GL_ARRAY_BUFFER, impl_->bb_inst_vbo.id);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(impl_->bb_batch.size() * sizeof(BbInst)), impl_->bb_batch.data(), GL_STREAM_DRAW);
        gl.DrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(impl_->bb_batch.size()));
    }

    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    gl.BindVertexArray(impl_->quad_vao.id);

    // Pass 2: Karis MSAA Resolve
    if (impl_->fbo_msaa) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->hdr_fbo.id);
        glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));
        gl.DrawBuffers(impl_->id_mrt_active ? 2 : 1, impl_->id_mrt_active ? kMrt2.data() : &kMrt1);
        gl.UseProgram(impl_->msaa_resolve_prog.id);
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->msaa_hdr_tex.id); gl.Uniform1i(impl_->mr_msaa_hdr, 0);
        gl.ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->id_mrt_active ? impl_->msaa_id_tex.id : 0u); gl.Uniform1i(impl_->mr_msaa_id, 1);
        gl.Uniform1i(impl_->mr_sample_count, static_cast<GLint>(impl_->fbo_samples));
        gl.Uniform1i(impl_->mr_has_id, impl_->id_mrt_active ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    }

    // Pass 2b: 4-Level HDR Dual-Kawase / Jimenez Bloom
    gl.UseProgram(impl_->bloom_down_prog.id);
    gl.Uniform1i(impl_->bd_src_tex, 0); gl.Uniform1f(impl_->bd_threshold, 1.15f); gl.Uniform1f(impl_->bd_knee, 0.50f);
    GLuint stex = impl_->hdr_tex.id; uint32_t sw = impl_->fbo_w, sh = impl_->fbo_h;
    for (std::size_t lvl = 0; lvl < Impl::kBloomLevels; ++lvl) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bloom_fbo[lvl].id);
        glViewport(0, 0, static_cast<GLsizei>(impl_->bloom_w[lvl]), static_cast<GLsizei>(impl_->bloom_h[lvl]));
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, stex);
        gl.Uniform2f(impl_->bd_inv_src_size, 1.0f / std::max(1u, sw), 1.0f / std::max(1u, sh));
        gl.Uniform1i(impl_->bd_first_pass, lvl == 0u ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        stex = impl_->bloom_tex[lvl].id; sw = impl_->bloom_w[lvl]; sh = impl_->bloom_h[lvl];
    }
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    gl.UseProgram(impl_->bloom_up_prog.id); gl.Uniform1i(impl_->bu_src_tex, 0); gl.Uniform1f(impl_->bu_filter_radius, 1.0f);
    for (std::size_t lvl = Impl::kBloomLevels - 1u; lvl > 0u; --lvl) {
        const std::size_t dst = lvl - 1u;
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bloom_fbo[dst].id);
        glViewport(0, 0, static_cast<GLsizei>(impl_->bloom_w[dst]), static_cast<GLsizei>(impl_->bloom_h[dst]));
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, impl_->bloom_tex[lvl].id);
        gl.Uniform2f(impl_->bu_inv_src_size, 1.0f / std::max(1u, impl_->bloom_w[lvl]), 1.0f / std::max(1u, impl_->bloom_h[lvl]));
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_BLEND);

    // Pass 3: Composite (Bloom + Khronos PBR Neutral + sRGB + FXAA + Silhouette + Dither)
    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->resolve_fbo.id);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));
    gl.UseProgram(impl_->composite_prog.id);
    gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, impl_->hdr_tex.id);      gl.Uniform1i(impl_->cmp_hdr_tex, 0);
    gl.ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, impl_->bloom_tex[0].id); gl.Uniform1i(impl_->cmp_bloom_tex, 1);
    gl.ActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, impl_->id_mrt_active ? impl_->id_tex.id : 0u); gl.Uniform1i(impl_->cmp_id_tex, 2);
    gl.Uniform2f(impl_->cmp_inv_tex_size, 1.0f / impl_->fbo_w, 1.0f / impl_->fbo_h);
    gl.Uniform1i(impl_->cmp_enable_fxaa, impl_->fbo_msaa ? 0 : 1);
    gl.Uniform1f(impl_->cmp_bloom_strength, impl_->cached_bloom_strength);

    auto mrt_id = [](const std::optional<PickHit>& h) noexcept -> uint32_t {
        if (!h) return 0u;
        if (h->kind == PickHit::Kind::Part && h->id > 0u) return h->id + 1u;
        if (h->kind == PickHit::Kind::PmodCard && h->card_part_id > 0u) return static_cast<uint32_t>(h->card_part_id) + 1u;
        return 0u;
    };
    const bool hcp = (frame.cross_highlight_part_min <= frame.cross_highlight_part_max) && (frame.cross_highlight_part_min > 0u);
    gl.Uniform1i(impl_->cmp_has_id, impl_->id_mrt_active ? 1 : 0);
    gl.Uniform1ui(impl_->cmp_hovered_id, mrt_id(frame.hovered));
    gl.Uniform1ui(impl_->cmp_selected_id, mrt_id(frame.selected));
    gl.Uniform1ui(impl_->cmp_cross_id_min, hcp ? (frame.cross_highlight_part_min + 1u) : 0u);
    gl.Uniform1ui(impl_->cmp_cross_id_max, hcp ? (frame.cross_highlight_part_max + 1u) : 0u);
    gl.Uniform3f(impl_->cmp_outline_hover,  impl_->cached_out_hover.r,  impl_->cached_out_hover.g,  impl_->cached_out_hover.b);
    gl.Uniform3f(impl_->cmp_outline_select, impl_->cached_out_select.r, impl_->cached_out_select.g, impl_->cached_out_select.b);
    gl.Uniform3f(impl_->cmp_outline_cross,  impl_->cached_out_cross.r,  impl_->cached_out_cross.g,  impl_->cached_out_cross.b);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisable(GL_FRAMEBUFFER_SRGB); gl.BindVertexArray(0); gl.UseProgram(0);
    for (int u = 4; u >= 0; --u) { gl.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + u)); glBindTexture(GL_TEXTURE_2D, 0); }
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    impl_->pending_redraw = false;
    ++impl_->stats.redraws;
}

uint32_t GlRenderer::color_texture_id() const noexcept { return impl_->resolve_tex.id; }
uint32_t GlRenderer::part_id_texture_id() const noexcept { return impl_->id_tex.id; }
const GlRendererStats& GlRenderer::stats() const noexcept { return impl_->stats; }
std::string_view GlRenderer::gl_renderer_name() const noexcept { return impl_->renderer_name; }

bool GlRenderer::read_rgba_pixels(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) const {
    if (!impl_->initialized || !impl_->resolve_fbo || impl_->fbo_w == 0u || impl_->fbo_h == 0u) return false;
    const uint32_t w = impl_->fbo_w, h = impl_->fbo_h;
    std::vector<uint8_t> bu(static_cast<std::size_t>(w) * h * 4u);
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->resolve_fbo.id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, bu.data());
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    flip_rgba_rows(w, h, bu, out_rgba);
    out_w = w; out_h = h;
    return true;
}

void GlRenderer::clear_default_framebuffer(uint32_t win_w, uint32_t win_h, ColorRgba c) noexcept {
    glDisable(GL_FRAMEBUFFER_SRGB);
    glViewport(0, 0, static_cast<GLsizei>(std::max(1u, win_w)), static_cast<GLsizei>(std::max(1u, win_h)));
    glClearColor(c.r, c.g, c.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

bool GlRenderer::read_default_framebuffer_rgba(uint32_t win_w, uint32_t win_h, std::vector<uint8_t>& out_rgba) {
    out_rgba.clear();
    if (win_w == 0u || win_h == 0u) return false;
    const std::size_t px = static_cast<std::size_t>(win_w) * win_h;
    if (px / win_w != win_h || px > std::numeric_limits<std::size_t>::max() / 4u) return false;
    glFinish();
    while (glGetError() != GL_NO_ERROR) {}
    GLint db = GL_NONE; glGetIntegerv(GL_DRAW_BUFFER, &db);
    std::vector<uint8_t> bu(px * 4u);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer((db == GL_FRONT || db == GL_BACK) ? static_cast<GLenum>(db) : GL_BACK);
    if (glGetError() != GL_NO_ERROR) return false;
    glReadPixels(0, 0, static_cast<GLsizei>(win_w), static_cast<GLsizei>(win_h), GL_RGBA, GL_UNSIGNED_BYTE, bu.data());
    if (glGetError() != GL_NO_ERROR) return false;
    flip_rgba_rows(win_w, win_h, bu, out_rgba);
    return true;
}

} // namespace vzlab::bench::d3d
