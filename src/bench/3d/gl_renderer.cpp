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
#include <vector>

namespace vzlab::bench::d3d {
namespace {

static_assert(std::is_standard_layout_v<Vertex>, "Vertex must be standard-layout for offsetof");

// ============================================================================
// Shaders (OpenGL 3.3 Core)
// ============================================================================

constexpr const char* kShadowVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec3 a_pos;

uniform mat4 u_light_vp;
uniform mat4 u_model;

void main() {
    gl_Position = u_light_vp * u_model * vec4(a_pos, 1.0);
}
)GLSL";

constexpr const char* kShadowFragSrc = R"GLSL(#version 330 core
void main() {
}
)GLSL";

constexpr const char* kSceneVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec3 a_color;
layout(location = 4) in float a_roughness;
layout(location = 5) in float a_metallic;
layout(location = 6) in uint a_part_id;

uniform mat4 u_model;
uniform mat4 u_view_proj;

out vec3 v_world_pos;
out vec3 v_world_norm;
out vec2 v_uv;
out vec3 v_color;
out float v_roughness;
out float v_metallic;
flat out uint v_part_id;

void main() {
    vec4 wp = u_model * vec4(a_pos, 1.0);
    v_world_pos = wp.xyz;
    v_world_norm = normalize(mat3(u_model) * a_normal);
    v_uv = a_uv;
    v_color = a_color;
    v_roughness = a_roughness;
    v_metallic = a_metallic;
    v_part_id = a_part_id;
    gl_Position = u_view_proj * wp;
}
)GLSL";

constexpr const char* kSceneFragSrc = R"GLSL(#version 330 core
in vec3 v_world_pos;
in vec3 v_world_norm;
in vec2 v_uv;
in vec3 v_color;
in float v_roughness;
in float v_metallic;
flat in uint v_part_id;

uniform int u_draw_mode; // 0=BoardTop, 1=DeskPlane, 2=Parts, 3=OledGlass, 4=LedLens
uniform vec3 u_camera_pos;
uniform sampler2D u_albedo_ao;
uniform sampler2D u_mat_norm;
uniform sampler2D u_oled_tex;
uniform int u_oled_on;
uniform int u_oled_inv;
uniform int u_oled_entire;
uniform float u_oled_contrast;
uniform sampler2D u_brdf_lut;
uniform sampler2DShadow u_shadow_map;
uniform mat4 u_light_vp;
uniform vec3 u_key_light_dir;
uniform float u_shadow_texel_mm;
uniform float u_shadow_inv_res;
uniform vec3 u_led_pos[12];
uniform vec4 u_led_color_int[12];
uniform vec4 u_led_lens_emit;
uniform vec3 u_oled_center;
uniform vec3 u_oled_spill_color;
uniform vec3 u_bg_edge;
uniform vec3 u_bg_center;
uniform int u_is_light_theme;
uniform int u_lighting_rig; // 0=Studio, 1=KeyShot, 2=DarkLab
uniform float u_top_blend;  // 0 = Hero key light, 1 = plan-view overhead bench lamp

layout(location = 0) out vec4 frag_color;
layout(location = 1) out uint frag_part_id;

const float PI = 3.14159265359;

const vec2 kPoisson9[9] = vec2[9](
    vec2( 0.0000,  0.0000),
    vec2(-0.6134,  0.6175),
    vec2( 0.7519,  0.4533),
    vec2(-0.8411, -0.3210),
    vec2( 0.1700, -0.8877),
    vec2( 0.9267, -0.2412),
    vec2(-0.2738, -0.7812),
    vec2(-0.1846,  0.9032),
    vec2( 0.4421,  0.7618)
);

float ign(vec2 px) {
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

float sample_shadow_pcf(vec3 world_pos, vec3 N, vec3 L, float radius_texels) {
    float ndl = max(dot(N, L), 0.0);
    float normal_bias = (1.45 - 0.70 * ndl) * u_shadow_texel_mm;
    float light_bias = 0.42 * u_shadow_texel_mm;
    vec3 biased_pos = world_pos + N * normal_bias + L * light_bias;
    vec4 lp = u_light_vp * vec4(biased_pos, 1.0);
    vec3 proj = (lp.xyz / lp.w) * 0.5 + 0.5;
    if (proj.x <= 0.0 || proj.x >= 1.0 || proj.y <= 0.0 || proj.y >= 1.0 || proj.z >= 1.0) {
        return 1.0;
    }

    float ang = ign(gl_FragCoord.xy) * 6.2831853;
    float ca = cos(ang);
    float sa = sin(ang);
    mat2 rot = mat2(ca, -sa, sa, ca);
    float rad = radius_texels * u_shadow_inv_res;

    float sum = 0.0;
    for (int i = 0; i < 9; ++i) {
        vec2 off = (rot * kPoisson9[i]) * rad;
        sum += texture(u_shadow_map, vec3(proj.xy + off, proj.z));
    }
    return sum / 9.0;
}

// GGX Microfacet BRDF
float D_GGX(float NdotH, float alpha) {
    float a2 = alpha * alpha;
    float d = (NdotH * a2 - NdotH) * NdotH + 1.0;
    return a2 / max(PI * d * d, 1e-7);
}

float V_SmithGGXCorrelated(float NdotV, float NdotL, float alpha) {
    float a2 = alpha * alpha;
    float ggxV = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
    float ggxL = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
    return 0.5 / max(ggxV + ggxL, 1e-5);
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
    float t = clamp(1.0 - cosTheta, 0.0, 1.0);
    float t2 = t * t;
    return F0 + (1.0 - F0) * (t2 * t2 * t);
}

float F_Schlick_scalar(float cosTheta, float F0) {
    float t = clamp(1.0 - cosTheta, 0.0, 1.0);
    float t2 = t * t;
    return F0 + (1.0 - F0) * (t2 * t2 * t);
}

float V_Kelemen(float LdotH) {
    return 0.25 / max(LdotH * LdotH, 1e-4);
}

// High-contrast KeyShot-style procedural studio softbox panel
float softbox_rect(vec3 dir, vec3 axis, vec3 t1, vec3 t2, float hw1, float hw2, float rough) {
    float dz = dot(dir, axis);
    if (dz <= -0.25) {
        return 0.0;
    }
    vec2 p = vec2(dot(dir, t1), dot(dir, t2)) / max(dz, 0.16);
    float r2 = rough * rough;
    float feather = mix(0.05, 1.30, r2);
    float mx = 1.0 - smoothstep(hw1 - feather * 0.20, hw1 + feather, abs(p.x));
    float my = 1.0 - smoothstep(hw2 - feather * 0.20, hw2 + feather, abs(p.y));
    float front = smoothstep(-0.12, 0.24, dz);
    float energy = mix(1.0, 0.30, r2);
    return mx * my * front * energy;
}

vec3 eval_studio_env(vec3 dir, float rough, int rig, int is_light) {
    float r2 = rough * rough;

    // Studio dome with negative-fill horizon band (gives real contrast to brushed steel & anodized alu)
    vec3 ceiling_col = (is_light != 0) ? vec3(0.38, 0.38, 0.39) : vec3(0.24, 0.28, 0.34);
    vec3 horizon_col = (is_light != 0) ? vec3(0.09, 0.095, 0.105) : vec3(0.045, 0.053, 0.066);
    vec3 ground_col  = (is_light != 0) ? vec3(0.32, 0.305, 0.285) : vec3(0.12, 0.135, 0.155);

    float dome_scale = (rig == 2) ? 0.24 : ((rig == 1) ? 0.64 : 1.0);
    float box_scale  = (rig == 2) ? 0.36 : ((rig == 1) ? 1.45 : 1.0);
    float rim_scale  = (rig == 2) ? 0.92 : ((rig == 1) ? 1.62 : 1.0);

    // Horizon negative-fill sharpens at low roughness and blurs softly at high roughness
    float neg_width = mix(0.22, 0.55, r2);
    float upper_mix = smoothstep(0.02, neg_width + 0.35, dir.y);
    float lower_mix = 1.0 - smoothstep(-(neg_width + 0.25), -0.02, dir.y);
    vec3 dome = horizon_col;
    dome = mix(dome, ceiling_col, upper_mix);
    dome = mix(dome, ground_col, lower_mix);
    vec3 env = dome * dome_scale;

    // 1. Primary Studio Overhead-Left Softbox (angled off both zenith & Hero 3/4 glare axis so the
    //    emerald solder mask stays deep & saturated while bevels, traces & metallic tops gleam)
    vec3 ov_ax = normalize(vec3(-0.62, 0.74, -0.26));
    vec3 ov_t1 = normalize(cross(vec3(0.0, 1.0, 0.0), ov_ax));
    vec3 ov_t2 = cross(ov_ax, ov_t1);
    float sb_overhead = softbox_rect(dir, ov_ax, ov_t1, ov_t2, 0.36, 0.26, rough);
    vec3 ov_col = (is_light != 0) ? vec3(2.25, 2.20, 2.10) : vec3(2.10, 2.04, 1.94);
    env += ov_col * sb_overhead * box_scale;

    // 2. Crisp Left-Front Warm Key Rim Strip (-X, +Z) -> makes RJ-45, VGA, heatsink fins & gold pins GLEAM
    vec3 kl_ax = normalize(vec3(-0.76, 0.50, 0.41));
    vec3 kl_t1 = normalize(cross(vec3(0.0, 1.0, 0.0), kl_ax));
    vec3 kl_t2 = cross(kl_ax, kl_t1);
    float sb_key_strip = softbox_rect(dir, kl_ax, kl_t1, kl_t2, 0.17, 0.54, rough);
    env += vec3(3.15, 2.96, 2.66) * sb_key_strip * box_scale * mix(1.0, 0.35, u_top_blend);

    // 3. Crisp Right-Back Cool Rim Strip (+X, -Z) -> separates black silicon & anodized heatsink from backdrop
    vec3 cr_ax = normalize(vec3(0.75, 0.46, -0.47));
    vec3 cr_t1 = normalize(cross(vec3(0.0, 1.0, 0.0), cr_ax));
    vec3 cr_t2 = cross(cr_ax, cr_t1);
    float sb_rim_strip = softbox_rect(dir, cr_ax, cr_t1, cr_t2, 0.16, 0.52, rough);
    env += vec3(1.85, 2.22, 2.90) * sb_rim_strip * rim_scale;

    // 4. Secondary Subtle Back-Right Accent Strip (gives OLED glass & satin PCB a velvety studio roll-off)
    vec3 br_ax = normalize(vec3(0.28, 0.66, -0.70));
    vec3 br_t1 = normalize(cross(vec3(0.0, 1.0, 0.0), br_ax));
    vec3 br_t2 = cross(br_ax, br_t1);
    float sb_back = softbox_rect(dir, br_ax, br_t1, br_t2, 0.28, 0.16, rough);
    env += vec3(0.85, 0.90, 0.98) * sb_back * box_scale;

    // 5. Broad Gentle Front Fill Card (+Z) so front legends & dark plastics retain sculpted detail
    vec3 ff_ax = normalize(vec3(0.16, 0.36, 0.92));
    vec3 ff_t1 = normalize(cross(vec3(0.0, 1.0, 0.0), ff_ax));
    vec3 ff_t2 = cross(ff_ax, ff_t1);
    float sb_fill = softbox_rect(dir, ff_ax, ff_t1, ff_t2, 0.52, 0.32, max(rough, 0.35));
    float fill_boost = (is_light != 0) ? 0.55 : 0.30;
    env += vec3(1.05, 1.08, 1.15) * sb_fill * fill_boost * dome_scale * mix(1.0, 0.35, u_top_blend);

    return env;
}

vec3 eval_studio_irradiance(vec3 N, int rig, int is_light) {
    float rig_irr = (rig == 2) ? 0.28 : ((rig == 1) ? 0.88 : 1.0);
    vec3 sky_col = (is_light != 0) ? vec3(0.62, 0.61, 0.59) : vec3(0.46, 0.50, 0.56);
    vec3 gnd_col = (is_light != 0) ? vec3(0.30, 0.285, 0.265) : vec3(0.15, 0.165, 0.19);
    vec3 key_tint = vec3(0.24, 0.23, 0.21) * max(dot(N, normalize(u_key_light_dir)), 0.0);
    vec3 rim_tint = vec3(0.09, 0.12, 0.17) * max(dot(N, normalize(vec3(0.68, 0.48, -0.55))), 0.0);
    vec3 hemi = mix(gnd_col, sky_col, N.y * 0.5 + 0.5);
    return (hemi + key_tint + rim_tint) * rig_irr;
}

vec3 eval_direct_pbr(
    vec3 N,
    vec3 V,
    vec3 L,
    vec3 light_col,
    vec3 albedo,
    float alpha,
    float metallic,
    vec3 F0,
    float clearcoat,
    float coat_alpha) {
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) {
        return vec3(0.0);
    }
    float NdotV = max(dot(N, V), 1e-4);
    vec3 H = normalize(L + V);
    float NdotH = max(dot(N, H), 0.0);
    float LdotH = max(dot(L, H), 0.0);

    float D = D_GGX(NdotH, alpha);
    float Vis = V_SmithGGXCorrelated(NdotV, NdotL, alpha);
    vec3 F = F_Schlick(LdotH, F0);

    vec3 kD = (1.0 - F) * (1.0 - metallic);
    vec3 base_brdf = kD * (albedo / PI) + F * (D * Vis);

    if (clearcoat > 0.001) {
        float Dc = D_GGX(NdotH, coat_alpha);
        float Vc = V_Kelemen(LdotH);
        float Fc = F_Schlick_scalar(LdotH, 0.04) * clearcoat;
        base_brdf = base_brdf * (1.0 - Fc) + vec3(Dc * Vc * Fc);
    }

    return base_brdf * light_col * NdotL;
}

void main() {
    vec3 V = normalize(u_camera_pos - v_world_pos);
    vec3 N = normalize(v_world_norm);

    // ---- Mode 1: Seamless Infinite Studio Cyclorama Floor ----
    if (u_draw_mode == 1) {
        frag_part_id = 0u;

        // Smooth squared smoothstep radial studio light pool fading seamlessly to exact u_bg_edge
        float r_desk = length(v_world_pos.xz / vec2(265.0, 220.0));
        float rs = smoothstep(0.05, 1.0, r_desk);
        float radial_t = rs * rs;
        vec3 cyc = mix(u_bg_center, u_bg_edge, radial_t);

        // ESD-mat print: a 10 mm grid with a heavier 50 mm rule. Line coverage is integrated over
        // the pixel footprint, so it fades to a flat tone instead of shimmering when far away.
        {
            vec2 mm = v_world_pos.xz;
            vec2 fw = max(fwidth(mm), vec2(1e-4));
            vec2 d10 = abs(fract(mm / 10.0 + 0.5) - 0.5) * 10.0;
            vec2 d50 = abs(fract(mm / 50.0 + 0.5) - 0.5) * 50.0;
            vec2 w10 = max(vec2(0.10), fw * 0.5);
            vec2 w50 = max(vec2(0.18), fw * 0.5);
            vec2 l10 = (1.0 - smoothstep(w10, w10 + fw, d10)) * clamp(0.20 / w10 * 0.5, 0.0, 1.0);
            vec2 l50 = (1.0 - smoothstep(w50, w50 + fw, d50)) * clamp(0.36 / w50 * 0.5, 0.0, 1.0);
            float ink = max(max(l10.x, l10.y) * 0.45, max(l50.x, l50.y));
            float gain = (u_is_light_theme != 0) ? -0.16 : 0.42;
            cyc *= 1.0 + gain * ink * (1.0 - smoothstep(0.35, 0.95, r_desk));
        }

        // Real 2048^2 hardware PCF cast shadow from ZedBoard & tall connectors
        float cast_vis = sample_shadow_pcf(v_world_pos, vec3(0.0, 1.0, 0.0), u_key_light_dir, mix(2.35, 3.6, u_top_blend));

        // Soft rounded-rectangle ambient contact occlusion directly under the 160x134.6 mm PCB
        // plus tight contact shadows directly under the 4 corner brushed-brass hex standoffs
        vec2 p = abs(v_world_pos.xz) - (vec2(80.0, 67.3) - vec2(3.0));
        float sdf = length(max(p, 0.0)) + min(max(p.x, p.y), 0.0) - 3.0;
        float penumbra = smoothstep(-2.0, 22.0, sdf);
        float contact = smoothstep(-0.5, 4.5, sdf);
        float d_foot = length(abs(v_world_pos.xz) - vec2(75.0, 62.3));
        float foot_ao = smoothstep(2.0, 6.2, d_foot);

        float shadow_mult = 1.0;
        if (u_is_light_theme != 0) {
            float cast_strength = (u_lighting_rig == 2) ? 0.76 : ((u_lighting_rig == 1) ? 0.48 : 0.54);
            cast_strength = mix(cast_strength, min(cast_strength + 0.12, 1.0), u_top_blend);
            shadow_mult = mix(cast_strength, 1.0, cast_vis) *
                          mix(0.78, 1.0, penumbra) *
                          mix(0.68, 1.0, contact) *
                          mix(0.45, 1.0, foot_ao);
        } else {
            float cast_strength = (u_lighting_rig == 2) ? 0.50 : ((u_lighting_rig == 1) ? 0.36 : 0.46);
            shadow_mult = mix(cast_strength, 1.0, cast_vis) *
                          mix(mix(0.54, 0.72, u_top_blend), 1.0, penumbra) *
                          mix(mix(0.48, 0.62, u_top_blend), 1.0, contact) *
                          mix(0.32, 1.0, foot_ao);
        }
        cyc *= shadow_mult;

        // Subtle LED & OLED light spill onto the studio surface near the board perimeter
        vec3 local_spill = vec3(0.0);
        if (r_desk < 0.72) {
            for (int i = 0; i < 12; ++i) {
                float lint = u_led_color_int[i].a;
                if (lint <= 0.001) continue;
                vec3 dvec = u_led_pos[i] - v_world_pos;
                float d2 = dot(dvec, dvec);
                if (d2 > 324.0) continue;
                float d = sqrt(d2);
                float ndl = max(dvec.y / max(d, 0.01), 0.0);
                float win = clamp(1.0 - d / 18.0, 0.0, 1.0);
                float atten = (win * win) / (1.0 + 0.30 * d2);
                float spill_gain = (u_is_light_theme != 0) ? 0.32 : 0.55;
                local_spill += u_led_color_int[i].rgb * (lint * spill_gain * ndl * atten);
            }
        }

        float edge_lock = smoothstep(0.84, 1.06, r_desk);
        vec3 final_desk = mix(cyc + local_spill, u_bg_edge, edge_lock);
        frag_color = vec4(final_desk, 1.0);
        return;
    }

    // Part-ID MRT output: 0 = desk/background, 1+ = part_index + 1
    frag_part_id = (u_draw_mode == 0) ? 1u : (v_part_id + 1u);

    // Geometric Specular AA (suppresses sub-pixel specular fireflies on fins, pins & bevels)
    vec3 dndu = dFdx(N);
    vec3 dndv = dFdy(N);
    float geom_var = clamp(0.25 * (dot(dndu, dndu) + dot(dndv, dndv)), 0.0, 0.18);

    // ---- Mode 3: DISP1 / Pmod 128x32 OLED Active Glass (Glossy Clearcoat + HDR Phosphor) ----
    if (u_draw_mode == 3) {
        float raw_px = texture(u_oled_tex, v_uv).r;
        float px = 0.0;
        if (u_oled_on != 0) {
            float c_clamped = clamp(u_oled_contrast, 0.0, 1.0);
            if (u_oled_entire != 0) {
                px = c_clamped;
            } else {
                float eff = (u_oled_inv != 0) ? (1.0 - raw_px) : raw_px;
                px = eff * c_clamped;
            }
        }
        float NdotV = max(dot(N, V), 0.001);
        vec3 R = reflect(-V, N);
        float coat_rough = 0.05;
        float coat_alpha = clamp(coat_rough * coat_rough + geom_var * 0.5, 0.0025, 1.0);
        float coat_rough_aa = sqrt(coat_alpha);
        float Fc = F_Schlick_scalar(NdotV, 0.04) * 0.90;
        vec3 env_refl = eval_studio_env(R, coat_rough_aa, u_lighting_rig, u_is_light_theme) * Fc;

        float shadow_vis = sample_shadow_pcf(v_world_pos, N, u_key_light_dir, 1.50);
        vec3 key_col = (u_lighting_rig == 2)
            ? vec3(0.95, 0.98, 1.06)
            : ((u_lighting_rig == 1) ? vec3(3.10, 2.96, 2.76) : vec3(2.38, 2.28, 2.14));
        vec3 direct_coat = eval_direct_pbr(
            N, V, u_key_light_dir, key_col * shadow_vis,
            vec3(0.004, 0.007, 0.011), 0.16, 0.0, vec3(0.04), 0.90, coat_alpha);

        vec3 glass_base = vec3(0.004, 0.007, 0.011);
        float oled_emit_gain = (u_lighting_rig == 2) ? 2.65 : ((u_is_light_theme != 0) ? 2.05 : 2.25);
        vec3 pixel_emit = vec3(0.10, 0.86, 1.0) * (px * oled_emit_gain);
        vec3 col = glass_base + direct_coat + env_refl * 0.72 + pixel_emit;
        frag_color = vec4(max(col, vec3(0.0)), 1.0);
        return;
    }

    // ---- Mode 4: Physical 3D SMD LED Polycarbonate Lens (Glossy Clearcoat + Pure HDR Emission) ----
    if (u_draw_mode == 4) {
        float NdotV = max(dot(N, V), 0.001);
        vec3 R = reflect(-V, N);
        float coat_rough = 0.10;
        float coat_alpha = clamp(coat_rough * coat_rough + geom_var * 0.5, 0.004, 1.0);
        float Fc = F_Schlick_scalar(NdotV, 0.05) * 0.92;
        vec3 env_refl = eval_studio_env(R, sqrt(coat_alpha), u_lighting_rig, u_is_light_theme) * Fc;

        vec3 resin_off = pow(max(v_color, vec3(0.0)), vec3(2.2)) * 0.42;
        vec3 diff_irr = eval_studio_irradiance(N, u_lighting_rig, u_is_light_theme);
        vec3 key_col = (u_lighting_rig == 2)
            ? vec3(0.95, 0.98, 1.06)
            : ((u_lighting_rig == 1) ? vec3(3.10, 2.96, 2.76) : vec3(2.38, 2.28, 2.14));
        vec3 direct_spec = eval_direct_pbr(
            N, V, u_key_light_dir, key_col,
            resin_off, 0.14, 0.0, vec3(0.05), 0.92, coat_alpha);

        float emit_gain = (u_lighting_rig == 2) ? 18.0 : ((u_is_light_theme != 0) ? 12.0 : 14.5);
        vec3 emit_core = u_led_lens_emit.rgb * (u_led_lens_emit.a * emit_gain);
        vec3 col = resin_off * diff_irr + direct_spec + env_refl * 0.65 + emit_core;
        frag_color = vec4(max(col, vec3(0.0)), 1.0);
        return;
    }

    // ---- Modes 0 (BoardTop) & 2 (Parts) ----
    vec3 base_albedo = pow(max(v_color, vec3(0.0)), vec3(2.2));
    float rough = clamp(v_roughness, 0.08, 0.98);
    float metallic = clamp(v_metallic, 0.0, 1.0);
    float ao = 1.0;
    float clearcoat = 0.0;
    float coat_rough = 0.16;

    if (u_draw_mode == 0) {
        vec4 alb_ao = texture(u_albedo_ao, v_uv);
        vec4 mat_n = texture(u_mat_norm, v_uv);
        base_albedo = alb_ao.rgb; // GL_SRGB8_ALPHA8 already decoded to linear
        ao = alb_ao.a;
        rough = clamp(mat_n.r, 0.08, 0.98);
        metallic = clamp(mat_n.g, 0.0, 1.0);
        vec2 nxz = mat_n.ba * 2.0 - 1.0;
        float ny = sqrt(max(0.0, 1.0 - dot(nxz, nxz)));
        N = normalize(vec3(nxz.x, ny, nxz.y));

        // Recompute geometric normal variance after normal-map perturbation
        vec3 dn_u = dFdx(N);
        vec3 dn_v = dFdy(N);
        geom_var = clamp(0.25 * (dot(dn_u, dn_u) + dot(dn_v, dn_v)), 0.0, 0.18);

        // Satin-lacquer solder mask clearcoat, cleanly attenuated over exposed metallic pads & white silkscreen
        float alb_luma = dot(base_albedo, vec3(0.2126, 0.7152, 0.0722));
        float silk_mask = smoothstep(0.32, 0.56, alb_luma);
        float metal_mask = smoothstep(0.20, 0.60, metallic);
        clearcoat = 0.32 * (1.0 - metal_mask) * (1.0 - 0.80 * silk_mask);
        coat_rough = 0.16;
    }

    float alpha = clamp(rough * rough + geom_var, 0.0064, 1.0);
    float rough_aa = sqrt(alpha);
    float coat_alpha = clamp(coat_rough * coat_rough + geom_var * 0.5, 0.0064, 1.0);
    float coat_rough_aa = sqrt(coat_alpha);

    float NdotV = max(dot(N, V), 0.001);
    vec3 R = reflect(-V, N);
    vec3 metal_f0 = base_albedo;
    float metal_luma = dot(metal_f0, vec3(0.2126, 0.7152, 0.0722));
    if (metallic > 0.5 && metal_luma < 0.07) {
        // Physical anodized aluminum / dark metal reflectance floor (never below dielectric 0.04)
        metal_f0 = mix(metal_f0, vec3(0.095, 0.104, 0.120), 1.0 - smoothstep(0.01, 0.07, metal_luma));
    }
    vec3 F0 = mix(vec3(0.04), metal_f0, metallic);

    // Split-Sum GGX IBL with Fdez-Aguera multiscatter energy compensation
    vec2 brdf = texture(u_brdf_lut, vec2(clamp(NdotV, 0.001, 0.999), clamp(rough_aa, 0.02, 0.999))).rg;
    vec3 FssEss = F0 * brdf.x + brdf.y;
    float Ess = brdf.x + brdf.y;
    float Ems = max(1.0 - Ess, 0.0);
    vec3 Favg = F0 + (1.0 - F0) / 21.0;
    vec3 Fms = FssEss * Favg / max(vec3(1.0) - Ems * Favg, vec3(1e-4));

    vec3 spec_env = eval_studio_env(R, rough_aa, u_lighting_rig, u_is_light_theme);
    vec3 diff_irr = eval_studio_irradiance(N, u_lighting_rig, u_is_light_theme);

    vec3 kD_ibl = max(vec3(1.0) - FssEss - Fms * Ems, vec3(0.0)) * (1.0 - metallic);
    // Specular occlusion (Lagarde / Jimenez approximation preserves metallic grazing highlights)
    float spec_ao = clamp(pow(NdotV + ao, exp2(-16.0 * rough_aa - 1.0)) - 1.0 + ao, 0.0, 1.0);
    vec3 ibl = kD_ibl * base_albedo * diff_irr * ao + (FssEss + Fms * Ems) * spec_env * spec_ao;

    if (clearcoat > 0.001) {
        float Fc_ibl = F_Schlick_scalar(NdotV, 0.04) * clearcoat;
        vec3 coat_env = eval_studio_env(R, coat_rough_aa, u_lighting_rig, u_is_light_theme);
        ibl = ibl * (1.0 - Fc_ibl) + coat_env * Fc_ibl * spec_ao;
    }

    vec3 color = ibl;

    // Shadowed Key Light (L1) + Cool Rim/Fill Light (L2)
    float shadow_vis = sample_shadow_pcf(v_world_pos, N, u_key_light_dir, 1.55);
    vec3 C1 = (u_lighting_rig == 2)
        ? vec3(0.95, 0.98, 1.06)
        : ((u_lighting_rig == 1) ? vec3(3.10, 2.96, 2.76) : vec3(2.38, 2.28, 2.14));
    vec3 L2 = normalize(vec3(0.68, 0.48, -0.55));
    vec3 C2 = (u_lighting_rig == 2)
        ? vec3(0.32, 0.44, 0.68)
        : ((u_lighting_rig == 1) ? vec3(0.84, 1.04, 1.34) : vec3(0.56, 0.72, 0.94));

    color += eval_direct_pbr(N, V, u_key_light_dir, C1, base_albedo, alpha, metallic, F0, clearcoat, coat_alpha)
             * shadow_vis * mix(0.55, 1.0, ao);
    color += eval_direct_pbr(N, V, L2, C2, base_albedo, alpha, metallic, F0, clearcoat, coat_alpha)
             * mix(0.60, 1.0, ao);

    // 12 Analytic local LED point lights (inverse-square falloff, 16 mm window)
    vec3 kD_local = (1.0 - F0) * (1.0 - metallic);
    float led_local_boost = (u_lighting_rig == 2) ? 6.2 : 4.8;
    for (int i = 0; i < 12; ++i) {
        float lint = u_led_color_int[i].a;
        if (lint <= 0.001) {
            continue;
        }
        vec3 dvec = u_led_pos[i] - v_world_pos;
        float d2 = dot(dvec, dvec);
        if (d2 > 256.0) {
            continue;
        }
        float d = sqrt(d2);
        vec3 L = dvec / max(d, 0.01);
        float ndl = max(dot(N, L), 0.0);
        float win = clamp(1.0 - d / 16.0, 0.0, 1.0);
        float atten = (win * win) / (1.0 + 0.35 * d2);
        color += kD_local * base_albedo * u_led_color_int[i].rgb * (lint * led_local_boost * ndl * atten);
    }

    // DISP1 OLED rectangular area spill onto surrounding silkscreen & switches
    if (u_oled_spill_color.r + u_oled_spill_color.g + u_oled_spill_color.b > 0.001) {
        vec2 rel = v_world_pos.xz - u_oled_center.xz;
        vec2 clamped = clamp(rel, vec2(-13.5, -4.1), vec2(13.5, 4.1));
        vec3 closest = vec3(u_oled_center.x + clamped.x, u_oled_center.y, u_oled_center.z + clamped.y);
        vec3 dvec = closest - v_world_pos;
        float d2 = dot(dvec, dvec);
        if (d2 < 900.0) {
            float d = sqrt(d2);
            vec3 L = dvec / max(d, 0.01);
            float ndl = max(dot(N, L), 0.0);
            float win = clamp(1.0 - d / 30.0, 0.0, 1.0);
            float atten = (win * win) / (1.0 + 0.14 * d2);
            float spill_gain = (u_lighting_rig == 2) ? 4.4 : 3.2;
            color += kD_local * base_albedo * u_oled_spill_color * (spill_gain * ndl * atten);
        }
    }

    // Output pure linear HDR (bloom, tonemapping & screen-space Part-ID silhouette happen post-resolve!)
    frag_color = vec4(max(color, vec3(0.0)), 1.0);
}
)GLSL";

constexpr const char* kBillboardVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_quad;

uniform mat4 u_view_proj;
uniform vec3 u_center;
uniform vec3 u_cam_right;
uniform vec3 u_cam_up;
uniform float u_radius;

out vec2 v_quad_uv;

void main() {
    v_quad_uv = a_quad;
    vec3 wp = u_center + (u_cam_right * a_quad.x + u_cam_up * a_quad.y) * u_radius;
    gl_Position = u_view_proj * vec4(wp, 1.0);
}
)GLSL";

constexpr const char* kBillboardFragSrc = R"GLSL(#version 330 core
in vec2 v_quad_uv;

uniform vec3 u_glow_color;
uniform float u_intensity;
uniform int u_ring_mode; // 0=LED core+halo, 1=X/Z/fault halo ring, 2=pin ring, 3=pin logic disc w/ bezel

layout(location = 0) out vec4 frag_color;

void main() {
    float r = length(v_quad_uv);
    if (r > 1.0) {
        discard;
    }
    vec3 emit = vec3(0.0);
    if (u_ring_mode == 0) {
        float core = exp(-r * r * 20.0);
        float halo = 0.28 * exp(-r * r * 4.5);
        emit = u_glow_color * (u_intensity * (core * 3.1 + halo));
        frag_color = vec4(emit, 1.0);
    } else if (u_ring_mode == 1) {
        float ring = 1.0 - smoothstep(0.03, 0.14, abs(r - 0.72));
        emit = u_glow_color * (ring * 1.65);
        frag_color = vec4(emit, clamp(ring, 0.0, 1.0));
    } else if (u_ring_mode == 2) {
        float ring = 1.0 - smoothstep(0.04, 0.18, abs(r - 0.72));
        emit = u_glow_color * (ring * 1.40 * u_intensity);
        frag_color = vec4(emit, clamp(ring, 0.0, 1.0));
    } else {
        // Crisp anti-aliased logic disc with subtle dark outer bezel (strictly monotonic smoothstep)
        float outer_a = 1.0 - smoothstep(0.84, 0.98, r);
        float core_m = 1.0 - smoothstep(0.56, 0.70, r);
        float center_hi = 1.0 - smoothstep(0.0, 0.48, r);
        vec3 bezel = vec3(0.020, 0.024, 0.032);
        vec3 fill = u_glow_color * (u_intensity * (0.90 + 0.18 * center_hi));
        vec3 col = mix(bezel, fill, core_m);
        frag_color = vec4(col, outer_a * 0.96);
    }
}
)GLSL";

constexpr const char* kFullscreenVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_quad;
out vec2 v_uv;
void main() {
    v_uv = a_quad * 0.5 + 0.5;
    gl_Position = vec4(a_quad, 0.0, 1.0);
}
)GLSL";

// Custom Karis-weighted MSAA resolve for linear HDR + exact Part-ID sample resolve
constexpr const char* kMsaaResolveFragSrc = R"GLSL(#version 330 core
uniform sampler2DMS u_msaa_hdr;
uniform usampler2DMS u_msaa_id;
uniform int u_sample_count;
uniform int u_has_id;

layout(location = 0) out vec4 out_hdr;
layout(location = 1) out uint out_id;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec3 accum = vec3(0.0);
    float w_sum = 0.0;
    const int kMaxIdSamples = 16;
    uint sample_ids[kMaxIdSamples];
    int id_count = 0;

    for (int i = 0; i < u_sample_count; ++i) {
        vec3 c = max(texelFetch(u_msaa_hdr, p, i).rgb, vec3(0.0));
        float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
        float w = 1.0 / (1.0 + luma);
        accum += c * w;
        w_sum += w;

        if (u_has_id != 0 && i < kMaxIdSamples) {
            sample_ids[id_count++] = texelFetch(u_msaa_id, p, i).r;
        }
    }

    uint resolved_id = 0u;
    if (u_has_id != 0 && id_count > 0) {
        int best_cov = 0;
        for (int i = 0; i < id_count; ++i) {
            uint cand = sample_ids[i];
            int cov = 0;
            for (int j = 0; j < id_count; ++j) {
                if (sample_ids[j] == cand) {
                    ++cov;
                }
            }
            if (cov > best_cov || (cov == best_cov && cand > resolved_id)) {
                best_cov = cov;
                resolved_id = cand;
            }
        }
    }

    out_hdr = vec4(accum / max(w_sum, 1e-5), 1.0);
    out_id = resolved_id;
}
)GLSL";

// Multi-Pass HDR Bloom Downsample (13-tap Jimenez box/tent + Karis firefly suppression + soft-knee bright-pass)
constexpr const char* kBloomDownFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;

uniform sampler2D u_src_tex;
uniform vec2 u_inv_src_size;
uniform int u_first_pass;
uniform float u_threshold;
uniform float u_knee;

out vec4 frag_color;

float luma_rgb(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 prefilter(vec3 c) {
    c = clamp(c, vec3(0.0), vec3(64.0));
    float br = luma_rgb(c);
    float rq = clamp(br - u_threshold + u_knee, 0.0, 2.0 * u_knee);
    rq = (rq * rq) / max(4.0 * u_knee, 1e-4);
    float weight = max(rq, br - u_threshold) / max(br, 1e-4);
    return c * weight;
}

float karis_weight(vec3 c) {
    return 1.0 / (1.0 + luma_rgb(c));
}

vec3 tap_src(vec2 uv) {
    vec3 c = max(texture(u_src_tex, uv).rgb, vec3(0.0));
    return (u_first_pass != 0) ? prefilter(c) : c;
}

void main() {
    vec2 d = u_inv_src_size;
    vec3 a  = tap_src(v_uv + vec2(-2.0,  2.0) * d);
    vec3 b  = tap_src(v_uv + vec2( 0.0,  2.0) * d);
    vec3 c  = tap_src(v_uv + vec2( 2.0,  2.0) * d);
    vec3 dd = tap_src(v_uv + vec2(-2.0,  0.0) * d);
    vec3 e  = tap_src(v_uv);
    vec3 f  = tap_src(v_uv + vec2( 2.0,  0.0) * d);
    vec3 g  = tap_src(v_uv + vec2(-2.0, -2.0) * d);
    vec3 h  = tap_src(v_uv + vec2( 0.0, -2.0) * d);
    vec3 i  = tap_src(v_uv + vec2( 2.0, -2.0) * d);
    vec3 j  = tap_src(v_uv + vec2(-1.0,  1.0) * d);
    vec3 k  = tap_src(v_uv + vec2( 1.0,  1.0) * d);
    vec3 l  = tap_src(v_uv + vec2(-1.0, -1.0) * d);
    vec3 m  = tap_src(v_uv + vec2( 1.0, -1.0) * d);

    vec3 g0 = (j + k + l + m) * 0.25;
    vec3 g1 = (a + b + dd + e) * 0.25;
    vec3 g2 = (b + c + e + f) * 0.25;
    vec3 g3 = (dd + e + g + h) * 0.25;
    vec3 g4 = (e + f + h + i) * 0.25;

    vec3 col;
    if (u_first_pass != 0) {
        float w0 = 0.500 * karis_weight(g0);
        float w1 = 0.125 * karis_weight(g1);
        float w2 = 0.125 * karis_weight(g2);
        float w3 = 0.125 * karis_weight(g3);
        float w4 = 0.125 * karis_weight(g4);
        col = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / max(w0 + w1 + w2 + w3 + w4, 1e-5);
    } else {
        col = g0 * 0.500 + (g1 + g2 + g3 + g4) * 0.125;
    }
    frag_color = vec4(max(col, vec3(0.0)), 1.0);
}
)GLSL";

// Multi-Pass HDR Bloom Upsample (9-tap tent filter, executed with additive blending)
constexpr const char* kBloomUpFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;

uniform sampler2D u_src_tex;
uniform vec2 u_inv_src_size;
uniform float u_filter_radius;

out vec4 frag_color;

void main() {
    vec2 d = u_inv_src_size * u_filter_radius;
    vec3 a  = texture(u_src_tex, v_uv + vec2(-d.x,  d.y)).rgb;
    vec3 b  = texture(u_src_tex, v_uv + vec2( 0.0,  d.y)).rgb;
    vec3 c  = texture(u_src_tex, v_uv + vec2( d.x,  d.y)).rgb;
    vec3 dd = texture(u_src_tex, v_uv + vec2(-d.x,  0.0)).rgb;
    vec3 e  = texture(u_src_tex, v_uv).rgb;
    vec3 f  = texture(u_src_tex, v_uv + vec2( d.x,  0.0)).rgb;
    vec3 g  = texture(u_src_tex, v_uv + vec2(-d.x, -d.y)).rgb;
    vec3 h  = texture(u_src_tex, v_uv + vec2( 0.0, -d.y)).rgb;
    vec3 i  = texture(u_src_tex, v_uv + vec2( d.x, -d.y)).rgb;

    vec3 col = (e * 4.0 + (b + dd + f + h) * 2.0 + (a + c + g + i)) * (1.0 / 16.0);
    frag_color = vec4(max(col, vec3(0.0)), 1.0);
}
)GLSL";

// Composite Pass: Linear Bloom + Khronos PBR Neutral Tonemap + Linear->sRGB + Optional FXAA +
// Screen-Space Part-ID Silhouette Outline + Triangular IGN Dither
constexpr const char* kCompositeFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;

uniform sampler2D u_hdr_tex;
uniform sampler2D u_bloom_tex;
uniform usampler2D u_id_tex;
uniform vec2 u_inv_tex_size;
uniform int u_enable_fxaa;
uniform float u_bloom_strength;
uniform int u_has_id;
uniform uint u_hovered_id;
uniform uint u_selected_id;
uniform uint u_cross_id_min;
uniform uint u_cross_id_max;
uniform vec3 u_outline_color_hover;
uniform vec3 u_outline_color_select;
uniform vec3 u_outline_color_cross;

out vec4 frag_color;

vec3 pbr_neutral_tonemap(vec3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;

    float x = min(color.r, min(color.g, color.b));
    float offset = (x < 0.08) ? (x - 6.25 * x * x) : 0.04;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) {
        return color;
    }

    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;

    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return mix(color, vec3(newPeak), g);
}

vec3 linear_to_srgb(vec3 c) {
    vec3 clamped = clamp(c, 0.0, 1.0);
    vec3 lo = clamped * 12.92;
    vec3 hi = 1.055 * pow(clamped, vec3(1.0 / 2.4)) - 0.055;
    return mix(lo, hi, step(vec3(0.0031308), clamped));
}

vec3 sample_tonemapped_srgb(vec2 uv) {
    vec3 hdr = max(texture(u_hdr_tex, uv).rgb, vec3(0.0));
    vec3 bloom = max(texture(u_bloom_tex, uv).rgb, vec3(0.0));
    hdr += bloom * u_bloom_strength;
    return linear_to_srgb(pbr_neutral_tonemap(hdr));
}

float eval_silhouette_outline_range(ivec2 p, ivec2 tex_sz, uint id_min, uint id_max) {
    if (id_min == 0u || id_min > id_max) {
        return 0.0;
    }
    ivec2 max_p = tex_sz - ivec2(1);
    uint center_id = texelFetch(u_id_tex, clamp(p, ivec2(0), max_p), 0).r;
    if (center_id >= id_min && center_id <= id_max) {
        return 0.0;
    }
    int ring1 = 0;
    int ring2 = 0;
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            int r2 = dx * dx + dy * dy;
            if (r2 == 0 || r2 > 5) {
                continue;
            }
            ivec2 sp = clamp(p + ivec2(dx, dy), ivec2(0), max_p);
            uint sid = texelFetch(u_id_tex, sp, 0).r;
            if (sid >= id_min && sid <= id_max) {
                if (r2 <= 2) {
                    ++ring1;
                } else {
                    ++ring2;
                }
            }
        }
    }
    if (ring1 > 0) {
        return clamp(0.80 + 0.20 * (float(ring1) / 3.0), 0.0, 1.0);
    }
    if (ring2 > 0) {
        return clamp(float(ring2) / 5.0, 0.0, 1.0) * 0.65;
    }
    return 0.0;
}

float eval_silhouette_outline(ivec2 p, ivec2 tex_sz, uint target_id) {
    return eval_silhouette_outline_range(p, tex_sz, target_id, target_id);
}

float ign(vec2 px) {
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

float dither_tri_8bit(vec2 px) {
    float u = ign(px) * 2.0 - 1.0;
    float t = (u >= 0.0 ? 1.0 : -1.0) * (1.0 - sqrt(max(0.0, 1.0 - abs(u))));
    return t * (0.5 / 255.0);
}

void main() {
    vec3 srgbM = sample_tonemapped_srgb(v_uv);
    vec3 out_srgb = srgbM;

    if (u_enable_fxaa != 0) {
        vec3 srgbNW = sample_tonemapped_srgb(v_uv + vec2(-1.0, -1.0) * u_inv_tex_size);
        vec3 srgbNE = sample_tonemapped_srgb(v_uv + vec2( 1.0, -1.0) * u_inv_tex_size);
        vec3 srgbSW = sample_tonemapped_srgb(v_uv + vec2(-1.0,  1.0) * u_inv_tex_size);
        vec3 srgbSE = sample_tonemapped_srgb(v_uv + vec2( 1.0,  1.0) * u_inv_tex_size);

        const vec3 kLuma = vec3(0.299, 0.587, 0.114);
        float lumaNW = dot(srgbNW, kLuma);
        float lumaNE = dot(srgbNE, kLuma);
        float lumaSW = dot(srgbSW, kLuma);
        float lumaSE = dot(srgbSE, kLuma);
        float lumaM  = dot(srgbM,  kLuma);

        float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
        float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
        float range = lumaMax - lumaMin;

        if (range >= max(0.0312, lumaMax * 0.125)) {
            vec2 dir;
            dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
            dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

            float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * (1.0 / 8.0)), 1.0 / 128.0);
            float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
            dir = clamp(dir * rcpDirMin, vec2(-6.0), vec2(6.0)) * u_inv_tex_size;

            vec3 rgbA = 0.5 * (
                sample_tonemapped_srgb(v_uv + dir * (1.0 / 3.0 - 0.5)) +
                sample_tonemapped_srgb(v_uv + dir * (2.0 / 3.0 - 0.5)));
            vec3 rgbB = rgbA * 0.5 + 0.25 * (
                sample_tonemapped_srgb(v_uv + dir * -0.5) +
                sample_tonemapped_srgb(v_uv + dir *  0.5));

            float lumaB = dot(rgbB, kLuma);
            out_srgb = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
        }
    }

    bool has_cross_range = (u_cross_id_min != 0u && u_cross_id_min <= u_cross_id_max);
    if (u_has_id != 0 && (u_hovered_id != 0u || u_selected_id != 0u || has_cross_range)) {
        ivec2 px = ivec2(gl_FragCoord.xy);
        ivec2 tex_sz = textureSize(u_id_tex, 0);
        if (has_cross_range) {
            float cross_a = eval_silhouette_outline_range(px, tex_sz, u_cross_id_min, u_cross_id_max);
            out_srgb = mix(out_srgb, u_outline_color_cross, cross_a);
        }
        if (u_selected_id != 0u && u_selected_id != u_hovered_id) {
            float sel_a = eval_silhouette_outline(px, tex_sz, u_selected_id);
            out_srgb = mix(out_srgb, u_outline_color_select, sel_a);
        }
        if (u_hovered_id != 0u) {
            float hov_a = eval_silhouette_outline(px, tex_sz, u_hovered_id);
            out_srgb = mix(out_srgb, u_outline_color_hover, hov_a);
        }
    }

    out_srgb = clamp(out_srgb + vec3(dither_tri_8bit(gl_FragCoord.xy)), 0.0, 1.0);
    frag_color = vec4(out_srgb, 1.0);
}
)GLSL";

// ============================================================================
// CPU Helpers (Shader compilation, Split-Sum BRDF LUT, Tonemap inverse, Shadows)
// ============================================================================

GLuint compile_shader(const Gl3Procs& gl, GLenum type, const char* src) {
    const GLuint sh = gl.CreateShader(type);
    if (sh == 0u) {
        throw std::runtime_error("glCreateShader failed");
    }
    gl.ShaderSource(sh, 1, &src, nullptr);
    gl.CompileShader(sh);
    GLint ok = 0;
    gl.GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (ok == 0) {
        GLint len = 0;
        gl.GetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(std::max(len, 1)), '\0');
        gl.GetShaderInfoLog(sh, len, nullptr, log.data());
        gl.DeleteShader(sh);
        throw std::runtime_error("Shader compile failed: " + log);
    }
    return sh;
}

GLuint link_program(const Gl3Procs& gl, const char* vs_src, const char* fs_src) {
    struct Shader {
        const Gl3Procs& gl;
        GLuint id;
        ~Shader() { gl.DeleteShader(id); }
    };
    const Shader vs{gl, compile_shader(gl, GL_VERTEX_SHADER, vs_src)};
    const Shader fs{gl, compile_shader(gl, GL_FRAGMENT_SHADER, fs_src)};
    const GLuint prog = gl.CreateProgram();
    if (prog == 0u) {
        throw std::runtime_error("glCreateProgram failed");
    }
    gl.AttachShader(prog, vs.id);
    gl.AttachShader(prog, fs.id);
    gl.LinkProgram(prog);

    GLint ok = 0;
    gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (ok == 0) {
        GLint len = 0;
        gl.GetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::string log(static_cast<std::size_t>(std::max(len, 1)), '\0');
        gl.GetProgramInfoLog(prog, len, nullptr, log.data());
        gl.DeleteProgram(prog);
        throw std::runtime_error("Program link failed: " + log);
    }
    return prog;
}

Vec3 srgb_u8_to_linear(uint8_t r, uint8_t g, uint8_t b) noexcept {
    auto conv = [](uint8_t c) noexcept -> float {
        const float v = static_cast<float>(c) / 255.0f;
        return std::pow(v, 2.2f);
    };
    return {conv(r), conv(g), conv(b)};
}

/// Exact closed-form inverse of Khronos PBR Neutral Tonemapper so studio cyclorama
/// colors round-trip through the linear HDR + tonemap pipeline to exact theme tokens.
Vec3 invert_pbr_neutral_tonemap(const Vec3& target) noexcept {
    constexpr float kStartCompression = 0.8f - 0.04f;
    constexpr float kDesaturation = 0.15f;
    constexpr float kD = 1.0f - kStartCompression;

    const Vec3 clamped{
        std::clamp(target.x, 0.0f, 0.995f),
        std::clamp(target.y, 0.0f, 0.995f),
        std::clamp(target.z, 0.0f, 0.995f),
    };

    Vec3 mid = clamped;
    const float peak_out = std::max({clamped.x, clamped.y, clamped.z});
    if (peak_out >= kStartCompression) {
        const float new_peak = peak_out;
        const float peak = kStartCompression - kD + (kD * kD) / std::max(1.0f - new_peak, 1e-4f);
        const float g = 1.0f - 1.0f / (kDesaturation * (peak - new_peak) + 1.0f);
        const float inv_1mg = 1.0f / std::max(1.0f - g, 1e-4f);
        const float unscale = peak / std::max(new_peak, 1e-5f);
        mid = {
            ((clamped.x - new_peak * g) * inv_1mg) * unscale,
            ((clamped.y - new_peak * g) * inv_1mg) * unscale,
            ((clamped.z - new_peak * g) * inv_1mg) * unscale,
        };
    }

    const float min_mid = std::min({mid.x, mid.y, mid.z});
    float offset = 0.04f;
    if (min_mid < 0.04f) {
        const float x_in = std::sqrt(std::max(min_mid, 0.0f) / 6.25f);
        offset = x_in - min_mid;
    }
    return {mid.x + offset, mid.y + offset, mid.z + offset};
}

float radical_inverse_vdc(uint32_t bits) noexcept {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return static_cast<float>(bits) * 2.3283064365386963e-10f; // / 2^32
}

/// Generates 128x128 RG32F Split-Sum GGX BRDF integration LUT (64 Hammersley samples/texel).
std::vector<float> generate_brdf_lut(uint32_t size = 128u) {
    constexpr uint32_t kSamples = 64u;
    std::vector<float> rg(static_cast<std::size_t>(size) * size * 2u, 0.0f);

    for (uint32_t y = 0u; y < size; ++y) {
        const float rough = std::clamp((static_cast<float>(y) + 0.5f) / static_cast<float>(size), 0.02f, 1.0f);
        const float alpha = rough * rough;
        const float a2 = alpha * alpha;

        for (uint32_t x = 0u; x < size; ++x) {
            const float ndotv = std::clamp((static_cast<float>(x) + 0.5f) / static_cast<float>(size), 0.001f, 1.0f);
            const float vx = std::sqrt(std::max(0.0f, 1.0f - ndotv * ndotv));
            const float vz = ndotv;

            float accum_a = 0.0f;
            float accum_b = 0.0f;
            for (uint32_t i = 0u; i < kSamples; ++i) {
                const float xi1 = (static_cast<float>(i) + 0.5f) / static_cast<float>(kSamples);
                const float xi2 = radical_inverse_vdc(i);

                const float phi = 2.0f * kPi * xi1;
                const float cos_theta = std::sqrt(std::max(0.0f, (1.0f - xi2) / (1.0f + (a2 - 1.0f) * xi2)));
                const float sin_theta = std::sqrt(std::max(0.0f, 1.0f - cos_theta * cos_theta));

                const float hx = std::cos(phi) * sin_theta;
                const float hz = cos_theta;

                const float vdoth = std::max(vx * hx + vz * hz, 0.0f);
                const float lz = 2.0f * vdoth * hz - vz;
                const float ndotl = std::max(lz, 0.0f);
                const float ndoth = std::max(hz, 0.0f);

                if (ndotl > 0.0f) {
                    const float ggx_v = ndotl * std::sqrt(ndotv * ndotv * (1.0f - a2) + a2);
                    const float ggx_l = ndotv * std::sqrt(ndotl * ndotl * (1.0f - a2) + a2);
                    const float g2 = (2.0f * ndotl * ndotv) / std::max(ggx_v + ggx_l, 1e-6f);
                    const float g_vis = (g2 * vdoth) / std::max(ndoth * ndotv, 1e-6f);
                    const float om = 1.0f - vdoth;
                    const float om2 = om * om;
                    const float fc = om2 * om2 * om;
                    accum_a += (1.0f - fc) * g_vis;
                    accum_b += fc * g_vis;
                }
            }

            const std::size_t idx = (static_cast<std::size_t>(y) * size + x) * 2u;
            rg[idx + 0u] = accum_a / static_cast<float>(kSamples);
            rg[idx + 1u] = accum_b / static_cast<float>(kSamples);
        }
    }
    return rg;
}

struct ShadowFrustum {
    Mat4 light_vp{Mat4::identity()};
    Vec3 light_dir{};
    float texel_world_mm{0.1f};
};

ShadowFrustum compute_board_shadow_frustum(
    LightingRig rig,
    float cam_yaw_deg,
    float cam_pitch_deg,
    uint32_t shadow_res,
    bool has_pmod_cards = false,
    bool has_acl_card = false) noexcept {
    const Vec3 ldir = quantized_key_light_direction(rig, cam_yaw_deg, cam_pitch_deg);
    const Vec3 center{0.0f, 4.0f, 0.0f};
    const Vec3 eye = center + ldir * 120.0f;
    // A top-down key light is (anti)parallel to world up: pick a non-collinear up vector so the
    // light view basis stays well-conditioned for every possible light direction.
    const Vec3 lup = (std::abs(ldir.y) > 0.99f) ? Vec3{0.0f, 0.0f, -1.0f} : Vec3{0.0f, 1.0f, 0.0f};
    const Mat4 lview = Mat4::look_at(eye, center, lup);

    // Tight 186 x 160 mm footprint covering [-6..+26 mm] vertical board + tall connectors + desk shadow apron
    // Expanded cleanly when snap-on 3D Pmod cards are attached on JA..JD so card shadows never clip.
    // Extend kYMin to -20 mm when Pmod ACL is attached so extreme +85 deg downward pitch stays inside the frustum.
    const float kHx = has_pmod_cards ? 120.0f : 93.0f;
    const float kHz = has_pmod_cards ? 110.0f : 80.0f;
    const float kYMin = has_acl_card ? -20.0f : -6.0f;
    const float kYMax = has_pmod_cards ? 34.0f : 26.0f;

    float min_x = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float min_y = std::numeric_limits<float>::max();
    float max_y = std::numeric_limits<float>::lowest();
    float min_z = std::numeric_limits<float>::max();
    float max_z = std::numeric_limits<float>::lowest();

    for (int ix = 0; ix < 2; ++ix) {
        const float wx = (ix == 0) ? -kHx : kHx;
        for (int iy = 0; iy < 2; ++iy) {
            const float wy = (iy == 0) ? kYMin : kYMax;
            for (int iz = 0; iz < 2; ++iz) {
                const float wz = (iz == 0) ? -kHz : kHz;
                const Vec3 lv = lview.transform_point({wx, wy, wz});
                min_x = std::min(min_x, lv.x);
                max_x = std::max(max_x, lv.x);
                min_y = std::min(min_y, lv.y);
                max_y = std::max(max_y, lv.y);
                min_z = std::min(min_z, lv.z);
                max_z = std::max(max_z, lv.z);
            }
        }
    }

    // Small 2 mm pad on XY and 4 mm on depth so edge casters never clip
    min_x -= 2.0f;
    max_x += 2.0f;
    min_y -= 2.0f;
    max_y += 2.0f;
    const float z_near = std::max(1.0f, -max_z - 4.0f);
    const float z_far = -min_z + 4.0f;

    const Mat4 lproj = Mat4::ortho(min_x, max_x, min_y, max_y, z_near, z_far);
    const float span_xy = std::max(max_x - min_x, max_y - min_y);
    const float texel_mm = span_xy / static_cast<float>(std::max(shadow_res, 1u));
    return ShadowFrustum{lproj * lview, ldir, texel_mm};
}

uint64_t compute_shadow_fingerprint(
    const SceneFrame& frame,
    LightingRig rig,
    uint32_t shadow_res) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(shadow_res, h);
    const auto rig_u8 = static_cast<uint8_t>(rig);
    h = fnv1a64_val(rig_u8, h);
    // The light follows the camera only inside the 62..84 deg pitch blend band; the direction is
    // derived from 0.25 deg-quantised angles so the shadow map re-renders only on visible change.
    const Vec3 ldir = quantized_key_light_direction(rig, frame.camera_yaw_deg, frame.camera_pitch_deg);
    h = fnv1a64_float(ldir.x, h);
    h = fnv1a64_float(ldir.y, h);
    h = fnv1a64_float(ldir.z, h);
    const auto count = static_cast<uint64_t>(frame.dynamic_parts.size());
    h = fnv1a64_val(count, h);
    for (const auto& dp : frame.dynamic_parts) {
        h = fnv1a64_val(dp.part_id, h);
        for (float v : dp.model.m) {
            h = fnv1a64_float(v, h);
        }
    }
    const int32_t oled_p = frame.pmod_cards.oled_port;
    const int32_t acl_p = frame.pmod_cards.acl_port;
    const int32_t ssd_p = frame.pmod_cards.ssd_port;
    h = fnv1a64_val(oled_p, h);
    h = fnv1a64_val(acl_p, h);
    h = fnv1a64_val(ssd_p, h);
    if (acl_p >= 0 && acl_p <= 3) {
        const float safe_p = std::isfinite(frame.pmod_cards.acl_pitch_deg)
            ? std::clamp(frame.pmod_cards.acl_pitch_deg, -85.0f, 85.0f) : 0.0f;
        const float safe_r = std::isfinite(frame.pmod_cards.acl_roll_deg)
            ? std::clamp(frame.pmod_cards.acl_roll_deg, -85.0f, 85.0f) : 0.0f;
        const auto q_pitch = static_cast<int32_t>(std::lround(safe_p * 10.0f));
        const auto q_roll = static_cast<int32_t>(std::lround(safe_r * 10.0f));
        h = fnv1a64_val(q_pitch, h);
        h = fnv1a64_val(q_roll, h);
    }
    return h;
}

} // namespace

struct GlRenderer::Impl {
    explicit Impl(bool force_sw)
        : force_software(force_sw) {
        for (const auto& part : kBoardParts) {
            if (part.emissive_index >= 0 && part.emissive_index < 12) {
                led_positions[static_cast<std::size_t>(part.emissive_index)] = {
                    part.center_mm.x,
                    part.center_mm.y + part.size_mm.y * 0.5f + 0.35f,
                    part.center_mm.z,
                };
            }
        }
        if (const PartSpec* oled = find_part_by_name("DISP1")) {
            oled_center = {oled->center_mm.x + 0.8f, kBoardThicknessMm + 3.58f, oled->center_mm.z};
        }
        oled_bytes.fill(0u);
        pmod_oled_bytes.fill(0u);
    }

    ~Impl() {
        join_bake_thread();
        if ((initialized || procs_loaded) && SDL_GL_GetCurrentContext() != nullptr) {
            destroy_gl();
        }
    }

    void join_bake_thread() {
        if (bake_thread.joinable()) {
            bake_thread.join();
        }
    }

    void destroy_gl() {
        join_bake_thread();
        {
            std::lock_guard<std::mutex> lock(bake_mutex);
            pending_bake.reset();
            bake_finished = false;
        }
        stats.pcb_baked = false;
        stats.pcb_bake_done = false;
        if (!initialized && !procs_loaded) {
            return;
        }
        release_fbo();
        release_shadow_map();
        if (brdf_lut_tex != 0u) {
            glDeleteTextures(1, &brdf_lut_tex);
            brdf_lut_tex = 0u;
        }
        if (albedo_ao_tex != 0u) {
            glDeleteTextures(1, &albedo_ao_tex);
            albedo_ao_tex = 0u;
        }
        if (mat_norm_tex != 0u) {
            glDeleteTextures(1, &mat_norm_tex);
            mat_norm_tex = 0u;
        }
        if (oled_tex != 0u) {
            glDeleteTextures(1, &oled_tex);
            oled_tex = 0u;
        }
        if (pmod_oled_tex != 0u) {
            glDeleteTextures(1, &pmod_oled_tex);
            pmod_oled_tex = 0u;
        }
        vga_tex.release();
        if (pmod_oled_ebo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_oled_ebo);
            pmod_oled_ebo = 0u;
        }
        if (pmod_oled_vbo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_oled_vbo);
            pmod_oled_vbo = 0u;
        }
        if (pmod_oled_vao != 0u && gl.DeleteVertexArrays != nullptr) {
            gl.DeleteVertexArrays(1, &pmod_oled_vao);
            pmod_oled_vao = 0u;
        }
        if (pmod_acl_ebo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_acl_ebo);
            pmod_acl_ebo = 0u;
        }
        if (pmod_acl_vbo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_acl_vbo);
            pmod_acl_vbo = 0u;
        }
        if (pmod_acl_vao != 0u && gl.DeleteVertexArrays != nullptr) {
            gl.DeleteVertexArrays(1, &pmod_acl_vao);
            pmod_acl_vao = 0u;
        }
        if (pmod_ssd_ebo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_ssd_ebo);
            pmod_ssd_ebo = 0u;
        }
        if (pmod_ssd_vbo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &pmod_ssd_vbo);
            pmod_ssd_vbo = 0u;
        }
        if (pmod_ssd_vao != 0u && gl.DeleteVertexArrays != nullptr) {
            gl.DeleteVertexArrays(1, &pmod_ssd_vao);
            pmod_ssd_vao = 0u;
        }
        if (mesh_ebo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &mesh_ebo);
            mesh_ebo = 0u;
        }
        if (mesh_vbo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &mesh_vbo);
            mesh_vbo = 0u;
        }
        if (mesh_vao != 0u && gl.DeleteVertexArrays != nullptr) {
            gl.DeleteVertexArrays(1, &mesh_vao);
            mesh_vao = 0u;
        }
        if (quad_vbo != 0u && gl.DeleteBuffers != nullptr) {
            gl.DeleteBuffers(1, &quad_vbo);
            quad_vbo = 0u;
        }
        if (quad_vao != 0u && gl.DeleteVertexArrays != nullptr) {
            gl.DeleteVertexArrays(1, &quad_vao);
            quad_vao = 0u;
        }
        if (shadow_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(shadow_prog);
            shadow_prog = 0u;
        }
        if (scene_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(scene_prog);
            scene_prog = 0u;
        }
        if (billboard_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(billboard_prog);
            billboard_prog = 0u;
        }
        if (msaa_resolve_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(msaa_resolve_prog);
            msaa_resolve_prog = 0u;
        }
        if (bloom_down_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(bloom_down_prog);
            bloom_down_prog = 0u;
        }
        if (bloom_up_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(bloom_up_prog);
            bloom_up_prog = 0u;
        }
        if (composite_prog != 0u && gl.DeleteProgram != nullptr) {
            gl.DeleteProgram(composite_prog);
            composite_prog = 0u;
        }
        initialized = false;
        procs_loaded = false;
    }

    void release_shadow_map() {
        if (shadow_fbo != 0u) {
            gl.DeleteFramebuffers(1, &shadow_fbo);
            shadow_fbo = 0u;
        }
        if (shadow_depth_tex != 0u) {
            glDeleteTextures(1, &shadow_depth_tex);
            shadow_depth_tex = 0u;
        }
        shadow_res = 0u;
        shadow_dirty = true;
    }

    bool ensure_shadow_map(QualityTier tier) {
        const uint32_t desired = (tier == QualityTier::Gpu) ? 2048u : 1024u;
        const uint32_t target = std::min(desired, static_cast<uint32_t>(std::max(max_tex_size, 512)));
        if (shadow_fbo != 0u && shadow_res == target) {
            return false;
        }
        release_shadow_map();

        glGenTextures(1, &shadow_depth_tex);
        glBindTexture(GL_TEXTURE_2D, shadow_depth_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
            static_cast<GLsizei>(target), static_cast<GLsizei>(target),
            0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        constexpr std::array<float, 4> kBorder{1.0f, 1.0f, 1.0f, 1.0f};
        gl.TexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, kBorder.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindTexture(GL_TEXTURE_2D, 0);

        gl.GenFramebuffers(1, &shadow_fbo);
        gl.BindFramebuffer(GL_FRAMEBUFFER, shadow_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadow_depth_tex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
            release_shadow_map();
            throw std::runtime_error("Shadow framebuffer incomplete");
        }
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

        shadow_res = target;
        stats.shadow_map_res = target;
        shadow_dirty = true;
        return true;
    }

    void release_fbo() {
        if (msaa_fbo != 0u) {
            gl.DeleteFramebuffers(1, &msaa_fbo);
            msaa_fbo = 0u;
        }
        if (msaa_hdr_tex != 0u) {
            glDeleteTextures(1, &msaa_hdr_tex);
            msaa_hdr_tex = 0u;
        }
        if (msaa_id_tex != 0u) {
            glDeleteTextures(1, &msaa_id_tex);
            msaa_id_tex = 0u;
        }
        if (msaa_depth_rbo != 0u) {
            gl.DeleteRenderbuffers(1, &msaa_depth_rbo);
            msaa_depth_rbo = 0u;
        }
        if (hdr_resolved_fbo != 0u) {
            gl.DeleteFramebuffers(1, &hdr_resolved_fbo);
            hdr_resolved_fbo = 0u;
        }
        if (hdr_resolved_tex != 0u) {
            glDeleteTextures(1, &hdr_resolved_tex);
            hdr_resolved_tex = 0u;
        }
        if (id_resolved_tex != 0u) {
            glDeleteTextures(1, &id_resolved_tex);
            id_resolved_tex = 0u;
        }
        if (hdr_depth_rbo != 0u) {
            gl.DeleteRenderbuffers(1, &hdr_depth_rbo);
            hdr_depth_rbo = 0u;
        }
        if (resolve_fbo != 0u) {
            gl.DeleteFramebuffers(1, &resolve_fbo);
            resolve_fbo = 0u;
        }
        if (resolve_tex != 0u) {
            glDeleteTextures(1, &resolve_tex);
            resolve_tex = 0u;
        }
        for (std::size_t lvl = 0; lvl < kBloomLevels; ++lvl) {
            if (bloom_fbo[lvl] != 0u) {
                gl.DeleteFramebuffers(1, &bloom_fbo[lvl]);
                bloom_fbo[lvl] = 0u;
            }
            if (bloom_tex[lvl] != 0u) {
                glDeleteTextures(1, &bloom_tex[lvl]);
                bloom_tex[lvl] = 0u;
            }
            bloom_w[lvl] = 0u;
            bloom_h[lvl] = 0u;
        }
        fbo_w = 0u;
        fbo_h = 0u;
        fbo_msaa = false;
        fbo_samples = 1u;
        id_mrt_active = false;
    }

    bool ensure_fbo(uint32_t w, uint32_t h, QualityTier tier) {
        const uint32_t max_dim = static_cast<uint32_t>(std::max(max_tex_size, 1));
        const uint32_t cw = std::clamp(w, 1u, max_dim);
        const uint32_t ch = std::clamp(h, 1u, max_dim);
        const int cap_samples = std::min({4, max_samples, max_color_tex_samples, max_integer_samples});
        bool want_msaa = (tier == QualityTier::Gpu) && (cap_samples >= 2) && !msaa_disabled;
        if (resolve_fbo != 0u && fbo_w == cw && fbo_h == ch && fbo_msaa == want_msaa) {
            return false;
        }
        release_fbo();

        // 1. Final sRGB-encoded GL_RGBA8 target for ImGui & pixel readback
        glGenTextures(1, &resolve_tex);
        glBindTexture(GL_TEXTURE_2D, resolve_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_RGBA8,
            static_cast<GLsizei>(cw), static_cast<GLsizei>(ch),
            0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        gl.GenFramebuffers(1, &resolve_fbo);
        gl.BindFramebuffer(GL_FRAMEBUFFER, resolve_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolve_tex, 0);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
            release_fbo();
            throw std::runtime_error("Composite resolve framebuffer incomplete");
        }

        // 2. Single-sample Linear HDR (GL_RGBA16F) + Part-ID (GL_R16UI) MRT FBO
        //    (Acts as Karis resolve target on GPU MSAA, or direct scene target on SW / MSAA fallback)
        glGenTextures(1, &hdr_resolved_tex);
        glBindTexture(GL_TEXTURE_2D, hdr_resolved_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_RGBA16F,
            static_cast<GLsizei>(cw), static_cast<GLsizei>(ch),
            0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glGenTextures(1, &id_resolved_tex);
        glBindTexture(GL_TEXTURE_2D, id_resolved_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_R16UI,
            static_cast<GLsizei>(cw), static_cast<GLsizei>(ch),
            0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        gl.GenFramebuffers(1, &hdr_resolved_fbo);
        gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_resolved_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdr_resolved_tex, 0);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, id_resolved_tex, 0);
        constexpr std::array<GLenum, 2> kMrt2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        gl.DrawBuffers(2, kMrt2.data());

        if (!want_msaa) {
            gl.GenRenderbuffers(1, &hdr_depth_rbo);
            gl.BindRenderbuffer(GL_RENDERBUFFER, hdr_depth_rbo);
            gl.RenderbufferStorage(
                GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, hdr_depth_rbo);
        }

        id_mrt_active = true;
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            // Fallback without integer Part-ID attachment if a driver rejects mixed float/uint MRT
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
            constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
            gl.DrawBuffers(1, &kMrt1);
            glDeleteTextures(1, &id_resolved_tex);
            id_resolved_tex = 0u;
            id_mrt_active = false;
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                release_fbo();
                throw std::runtime_error("Linear HDR framebuffer incomplete");
            }
        }

        // 3. Optional 4x MSAA Linear HDR + Part-ID MRT FBO (GPU tier) with clean fallback
        uint32_t actual_samples = 1u;
        if (want_msaa) {
            const GLsizei samples = static_cast<GLsizei>(cap_samples);

            glGenTextures(1, &msaa_hdr_tex);
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr_tex);
            gl.TexImage2DMultisample(
                GL_TEXTURE_2D_MULTISAMPLE, samples, GL_RGBA16F,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch), GL_TRUE);

            if (id_mrt_active) {
                glGenTextures(1, &msaa_id_tex);
                glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_id_tex);
                gl.TexImage2DMultisample(
                    GL_TEXTURE_2D_MULTISAMPLE, samples, GL_R16UI,
                    static_cast<GLsizei>(cw), static_cast<GLsizei>(ch), GL_TRUE);
            }
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);

            gl.GenRenderbuffers(1, &msaa_depth_rbo);
            gl.BindRenderbuffer(GL_RENDERBUFFER, msaa_depth_rbo);
            gl.RenderbufferStorageMultisample(
                GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));

            gl.GenFramebuffers(1, &msaa_fbo);
            gl.BindFramebuffer(GL_FRAMEBUFFER, msaa_fbo);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr_tex, 0);
            if (id_mrt_active) {
                gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, msaa_id_tex, 0);
                gl.DrawBuffers(2, kMrt2.data());
            } else {
                constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
                gl.DrawBuffers(1, &kMrt1);
            }
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaa_depth_rbo);

            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                actual_samples = static_cast<uint32_t>(samples);
            } else {
                // Clean fallback to single-sample HDR + Part-ID MRT + FXAA
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                gl.DeleteFramebuffers(1, &msaa_fbo);
                msaa_fbo = 0u;
                glDeleteTextures(1, &msaa_hdr_tex);
                msaa_hdr_tex = 0u;
                if (msaa_id_tex != 0u) {
                    glDeleteTextures(1, &msaa_id_tex);
                    msaa_id_tex = 0u;
                }
                gl.DeleteRenderbuffers(1, &msaa_depth_rbo);
                msaa_depth_rbo = 0u;

                msaa_disabled = true;
                stats.msaa_fallback = true;
                want_msaa = false;
                actual_samples = 1u;

                gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_resolved_fbo);
                gl.GenRenderbuffers(1, &hdr_depth_rbo);
                gl.BindRenderbuffer(GL_RENDERBUFFER, hdr_depth_rbo);
                gl.RenderbufferStorage(
                    GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                    static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));
                gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, hdr_depth_rbo);
                if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                    release_fbo();
                    throw std::runtime_error("Single-sample HDR framebuffer incomplete after MSAA fallback");
                }
            }
        }

        // 4. 4-Level Half-Resolution Linear HDR Bloom Mip Chain (GL_RGBA16F, W/2 .. W/16)
        uint32_t bw = cw;
        uint32_t bh = ch;
        for (std::size_t lvl = 0; lvl < kBloomLevels; ++lvl) {
            bw = std::max(1u, bw >> 1u);
            bh = std::max(1u, bh >> 1u);
            bloom_w[lvl] = bw;
            bloom_h[lvl] = bh;

            glGenTextures(1, &bloom_tex[lvl]);
            glBindTexture(GL_TEXTURE_2D, bloom_tex[lvl]);
            glTexImage2D(
                GL_TEXTURE_2D, 0, GL_RGBA16F,
                static_cast<GLsizei>(bw), static_cast<GLsizei>(bh),
                0, GL_RGBA, GL_HALF_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

            gl.GenFramebuffers(1, &bloom_fbo[lvl]);
            gl.BindFramebuffer(GL_FRAMEBUFFER, bloom_fbo[lvl]);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex[lvl], 0);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                release_fbo();
                throw std::runtime_error("HDR bloom framebuffer incomplete");
            }
        }

        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        gl.BindRenderbuffer(GL_RENDERBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        fbo_w = cw;
        fbo_h = ch;
        fbo_msaa = want_msaa;
        fbo_samples = actual_samples;

        stats.fbo_w = cw;
        stats.fbo_h = ch;
        stats.msaa_samples = actual_samples;
        stats.id_mrt_active = id_mrt_active;
        return true;
    }

    void apply_pcb_anisotropy(QualityTier tier) {
        const float target_aniso = (tier == QualityTier::Gpu) ? supported_max_anisotropy : 1.0f;
        if (supported_max_anisotropy > 1.0f) {
            if (albedo_ao_tex != 0u) {
                glBindTexture(GL_TEXTURE_2D, albedo_ao_tex);
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, target_aniso);
            }
            if (mat_norm_tex != 0u) {
                glBindTexture(GL_TEXTURE_2D, mat_norm_tex);
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, target_aniso);
            }
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        applied_anisotropy = target_aniso;
        stats.max_anisotropy = target_aniso;
    }

    void upload_pcb_textures(const PcbTextureSet& tex, bool is_final_bake) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        const GLint max_level = static_cast<GLint>(tex.albedo_ao_mips.size());

        // Upload deterministic CPU-generated box-filter mipmap pyramid (level 0..N)
        glBindTexture(GL_TEXTURE_2D, albedo_ao_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max_level);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8,
            static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height),
            0, GL_RGBA, GL_UNSIGNED_BYTE, tex.albedo_ao_rgba.data());
        for (std::size_t lvl = 0; lvl < tex.albedo_ao_mips.size(); ++lvl) {
            const auto& m = tex.albedo_ao_mips[lvl];
            glTexImage2D(
                GL_TEXTURE_2D, static_cast<GLint>(lvl + 1u), GL_SRGB8_ALPHA8,
                static_cast<GLsizei>(m.width), static_cast<GLsizei>(m.height),
                0, GL_RGBA, GL_UNSIGNED_BYTE, m.rgba.data());
        }

        const GLint mat_max_level = static_cast<GLint>(tex.material_normal_mips.size());
        glBindTexture(GL_TEXTURE_2D, mat_norm_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, mat_max_level);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_RGBA8,
            static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height),
            0, GL_RGBA, GL_UNSIGNED_BYTE, tex.material_normal_rgba.data());
        for (std::size_t lvl = 0; lvl < tex.material_normal_mips.size(); ++lvl) {
            const auto& m = tex.material_normal_mips[lvl];
            glTexImage2D(
                GL_TEXTURE_2D, static_cast<GLint>(lvl + 1u), GL_RGBA8,
                static_cast<GLsizei>(m.width), static_cast<GLsizei>(m.height),
                0, GL_RGBA, GL_UNSIGNED_BYTE, m.rgba.data());
        }

        glBindTexture(GL_TEXTURE_2D, 0);
        apply_pcb_anisotropy(stats.tier);
        stats.pcb_tex_res = tex.width;
        if (is_final_bake) {
            stats.pcb_baked = true;
        }
    }

    bool poll_and_upload_bake() {
        std::optional<PcbTextureSet> ready;
        bool finished_now = false;
        {
            std::lock_guard<std::mutex> lock(bake_mutex);
            if (pending_bake.has_value()) {
                ready = std::move(pending_bake);
                pending_bake.reset();
            }
            finished_now = bake_finished;
        }
        if (ready.has_value()) {
            upload_pcb_textures(*ready, true);
            stats.pcb_bake_done = true;
            return true;
        }
        if (finished_now && !stats.pcb_bake_done) {
            stats.pcb_bake_done = true;
        }
        return false;
    }

    void render_shadow_pass(const SceneFrame& frame, const ShadowFrustum& frustum) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, shadow_fbo);
        glViewport(0, 0, static_cast<GLsizei>(shadow_res), static_cast<GLsizei>(shadow_res));

        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glFrontFace(GL_CCW);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);

        glClear(GL_DEPTH_BUFFER_BIT);

        gl.UseProgram(shadow_prog);
        gl.UniformMatrix4fv(sh_light_vp, 1, GL_FALSE, frustum.light_vp.m.data());

        const Mat4 identity = Mat4::identity();
        gl.BindVertexArray(mesh_vao);

        for (const auto& r : ranges) {
            if (r.kind == SubmeshKind::DeskPlane || r.kind == SubmeshKind::LedLens) {
                continue;
            }
            const void* offset_ptr = reinterpret_cast<const void*>(
                static_cast<std::uintptr_t>(r.index_offset) * sizeof(uint32_t));
            if (r.kind == SubmeshKind::SwitchLever || r.kind == SubmeshKind::ButtonPlunger) {
                const Mat4* dyn_mat = &identity;
                for (const auto& dp : frame.dynamic_parts) {
                    if (dp.part_id == r.owner_part_id) {
                        dyn_mat = &dp.model;
                        break;
                    }
                }
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, dyn_mat->m.data());
            } else {
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, identity.m.data());
            }
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
        }

        // Render attached 3D Pmod cards into shadow map so cards cast realistic shadows onto PCB/desk
        if (pmod_oled_vao != 0u) {
            if (const auto tf = pmod_oled_card_transform(frame.pmod_cards.oled_port)) {
                gl.BindVertexArray(pmod_oled_vao);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                if (pmod_oled_body_range.index_count > 0u) {
                    const void* off = reinterpret_cast<const void*>(
                        static_cast<std::uintptr_t>(pmod_oled_body_range.index_offset) * sizeof(uint32_t));
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pmod_oled_body_range.index_count), GL_UNSIGNED_INT, off);
                }
                if (pmod_oled_glass_range.index_count > 0u) {
                    const void* off = reinterpret_cast<const void*>(
                        static_cast<std::uintptr_t>(pmod_oled_glass_range.index_offset) * sizeof(uint32_t));
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pmod_oled_glass_range.index_count), GL_UNSIGNED_INT, off);
                }
            }
        }
        if (pmod_acl_vao != 0u) {
            if (const auto tf = pmod_acl_card_transform(
                    frame.pmod_cards.acl_port,
                    frame.pmod_cards.acl_pitch_deg,
                    frame.pmod_cards.acl_roll_deg)) {
                gl.BindVertexArray(pmod_acl_vao);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                if (pmod_acl_body_range.index_count > 0u) {
                    const void* off = reinterpret_cast<const void*>(
                        static_cast<std::uintptr_t>(pmod_acl_body_range.index_offset) * sizeof(uint32_t));
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pmod_acl_body_range.index_count), GL_UNSIGNED_INT, off);
                }
            }
        }
        if (pmod_ssd_vao != 0u) {
            if (const auto tf = pmod_ssd_card_transform(frame.pmod_cards.ssd_port)) {
                gl.BindVertexArray(pmod_ssd_vao);
                gl.UniformMatrix4fv(sh_model, 1, GL_FALSE, tf->model.m.data());
                if (pmod_ssd_body_range.index_count > 0u) {
                    const void* off = reinterpret_cast<const void*>(
                        static_cast<std::uintptr_t>(pmod_ssd_body_range.index_offset) * sizeof(uint32_t));
                    glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(pmod_ssd_body_range.index_count), GL_UNSIGNED_INT, off);
                }
            }
        }
        gl.BindVertexArray(0);

        glDisable(GL_POLYGON_OFFSET_FILL);
        ++stats.shadow_renders;
    }

    bool force_software{false};
    bool initialized{false};
    bool procs_loaded{false};
    Gl3Procs gl{};
    std::string renderer_name{};
    QualityTier detected_tier{QualityTier::Gpu};
    std::optional<QualityTier> tier_override{};
    GLint max_samples{1};
    GLint max_color_tex_samples{1};
    GLint max_integer_samples{1};
    GLint max_tex_size{2048};
    float supported_max_anisotropy{1.0f};
    float applied_anisotropy{1.0f};

    GLuint shadow_prog{0u};
    GLuint scene_prog{0u};
    GLuint billboard_prog{0u};
    GLuint msaa_resolve_prog{0u};
    GLuint bloom_down_prog{0u};
    GLuint bloom_up_prog{0u};
    GLuint composite_prog{0u};

    // Shadow uniform locations
    GLint sh_light_vp{-1};
    GLint sh_model{-1};

    // Scene program uniform locations
    GLint u_model{-1};
    GLint u_view_proj{-1};
    GLint u_draw_mode{-1};
    GLint u_camera_pos{-1};
    GLint u_albedo_ao{-1};
    GLint u_mat_norm{-1};
    GLint u_oled_tex{-1};
    GLint u_oled_on{-1};
    GLint u_oled_inv{-1};
    GLint u_oled_entire{-1};
    GLint u_oled_contrast{-1};
    GLint u_brdf_lut{-1};
    GLint u_shadow_map{-1};
    GLint u_light_vp{-1};
    GLint u_key_light_dir{-1};
    GLint u_shadow_texel_mm{-1};
    GLint u_shadow_inv_res{-1};
    GLint u_led_pos{-1};
    GLint u_led_color_int{-1};
    GLint u_led_lens_emit{-1};
    GLint u_oled_center{-1};
    GLint u_oled_spill_color{-1};
    GLint u_bg_edge{-1};
    GLint u_bg_center{-1};
    GLint u_is_light_theme{-1};
    GLint u_lighting_rig{-1};
    GLint u_top_blend{-1};

    ThemeId theme_id{ThemeId::ObsidianStudio};
    LightingRig lighting_rig{LightingRig::Studio};

    // Billboard program uniform locations
    GLint bb_view_proj{-1};
    GLint bb_center{-1};
    GLint bb_cam_right{-1};
    GLint bb_cam_up{-1};
    GLint bb_radius{-1};
    GLint bb_glow_color{-1};
    GLint bb_intensity{-1};
    GLint bb_ring_mode{-1};

    // MSAA Karis Resolve uniform locations
    GLint mr_msaa_hdr{-1};
    GLint mr_msaa_id{-1};
    GLint mr_sample_count{-1};
    GLint mr_has_id{-1};

    // Bloom Downsample / Upsample uniform locations
    GLint bd_src_tex{-1};
    GLint bd_inv_src_size{-1};
    GLint bd_first_pass{-1};
    GLint bd_threshold{-1};
    GLint bd_knee{-1};

    GLint bu_src_tex{-1};
    GLint bu_inv_src_size{-1};
    GLint bu_filter_radius{-1};

    // Composite / Tonemap / Bloom / Silhouette / FXAA uniform locations
    GLint cmp_hdr_tex{-1};
    GLint cmp_bloom_tex{-1};
    GLint cmp_id_tex{-1};
    GLint cmp_inv_tex_size{-1};
    GLint cmp_enable_fxaa{-1};
    GLint cmp_bloom_strength{-1};
    GLint cmp_has_id{-1};
    GLint cmp_hovered_id{-1};
    GLint cmp_selected_id{-1};
    GLint cmp_cross_id_min{-1};
    GLint cmp_cross_id_max{-1};
    GLint cmp_outline_hover{-1};
    GLint cmp_outline_select{-1};
    GLint cmp_outline_cross{-1};

    GLuint mesh_vao{0u};
    GLuint mesh_vbo{0u};
    GLuint mesh_ebo{0u};
    std::vector<DrawRange> ranges{};

    GLuint pmod_oled_vao{0u};
    GLuint pmod_oled_vbo{0u};
    GLuint pmod_oled_ebo{0u};
    DrawRange pmod_oled_body_range{};
    DrawRange pmod_oled_glass_range{};

    GLuint pmod_acl_vao{0u};
    GLuint pmod_acl_vbo{0u};
    GLuint pmod_acl_ebo{0u};
    DrawRange pmod_acl_body_range{};

    GLuint pmod_ssd_vao{0u};
    GLuint pmod_ssd_vbo{0u};
    GLuint pmod_ssd_ebo{0u};
    DrawRange pmod_ssd_body_range{};
    std::array<DrawRange, 14> pmod_ssd_seg_ranges{};

    GLuint quad_vao{0u};
    GLuint quad_vbo{0u};

    GLuint albedo_ao_tex{0u};
    GLuint mat_norm_tex{0u};
    GLuint oled_tex{0u};
    GLuint pmod_oled_tex{0u};
    VgaTexture vga_tex{};
    GLuint brdf_lut_tex{0u};

    // Shadow map cache
    GLuint shadow_fbo{0u};
    GLuint shadow_depth_tex{0u};
    uint32_t shadow_res{0u};
    bool shadow_dirty{true};
    uint64_t last_shadow_hash{0u};
    ShadowFrustum cached_frustum{};

    // Linear HDR + Part-ID MRT + Final Resolve FBOs
    GLuint msaa_fbo{0u};
    GLuint msaa_hdr_tex{0u};
    GLuint msaa_id_tex{0u};
    GLuint msaa_depth_rbo{0u};

    GLuint hdr_resolved_fbo{0u};
    GLuint hdr_resolved_tex{0u};
    GLuint id_resolved_tex{0u};
    GLuint hdr_depth_rbo{0u};

    GLuint resolve_fbo{0u};
    GLuint resolve_tex{0u};

    static constexpr std::size_t kBloomLevels = 4u;
    std::array<GLuint, kBloomLevels> bloom_fbo{};
    std::array<GLuint, kBloomLevels> bloom_tex{};
    std::array<uint32_t, kBloomLevels> bloom_w{};
    std::array<uint32_t, kBloomLevels> bloom_h{};

    uint32_t fbo_w{0u};
    uint32_t fbo_h{0u};
    bool fbo_msaa{false};
    uint32_t fbo_samples{1u};
    bool id_mrt_active{false};
    bool msaa_disabled{false};

    std::array<Vec3, 12> led_positions{};
    Vec3 oled_center{};
    Vec3 oled_spill_color{};
    std::array<uint8_t, 128u * 32u> oled_bytes{};
    bool oled_dirty{true};
    std::array<uint8_t, 128u * 32u> pmod_oled_bytes{};
    bool pmod_oled_dirty{true};
    bool pending_redraw{true};

    std::mutex bake_mutex{};
    std::optional<PcbTextureSet> pending_bake{};
    bool bake_finished{false};
    std::thread bake_thread{};

    GlRendererStats stats{};
};

GlRenderer::GlRenderer(bool force_software)
    : impl_(std::make_unique<Impl>(force_software)) {}

GlRenderer::~GlRenderer() = default;

void GlRenderer::init() {
    if (impl_->initialized) {
        return;
    }
    try {
        impl_->gl.load();
        impl_->procs_loaded = true;

        const GLubyte* raw_renderer = glGetString(GL_RENDERER);
        impl_->renderer_name = (raw_renderer != nullptr)
            ? reinterpret_cast<const char*>(raw_renderer)
            : "Unknown GL Renderer";

        impl_->detected_tier = select_tier(impl_->renderer_name, impl_->force_software);
        impl_->stats.tier = impl_->tier_override.value_or(impl_->detected_tier);

        glGetIntegerv(GL_MAX_SAMPLES, &impl_->max_samples);
        glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &impl_->max_color_tex_samples);
        glGetIntegerv(GL_MAX_INTEGER_SAMPLES, &impl_->max_integer_samples);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &impl_->max_tex_size);
        impl_->supported_max_anisotropy = impl_->gl.query_max_anisotropy(16.0f);

        impl_->shadow_prog = link_program(impl_->gl, kShadowVertSrc, kShadowFragSrc);
        impl_->scene_prog = link_program(impl_->gl, kSceneVertSrc, kSceneFragSrc);
        impl_->billboard_prog = link_program(impl_->gl, kBillboardVertSrc, kBillboardFragSrc);
        impl_->msaa_resolve_prog = link_program(impl_->gl, kFullscreenVertSrc, kMsaaResolveFragSrc);
        impl_->bloom_down_prog = link_program(impl_->gl, kFullscreenVertSrc, kBloomDownFragSrc);
        impl_->bloom_up_prog = link_program(impl_->gl, kFullscreenVertSrc, kBloomUpFragSrc);
        impl_->composite_prog = link_program(impl_->gl, kFullscreenVertSrc, kCompositeFragSrc);

        const auto& gl = impl_->gl;
        impl_->sh_light_vp = gl.GetUniformLocation(impl_->shadow_prog, "u_light_vp");
        impl_->sh_model = gl.GetUniformLocation(impl_->shadow_prog, "u_model");

        impl_->u_model = gl.GetUniformLocation(impl_->scene_prog, "u_model");
        impl_->u_view_proj = gl.GetUniformLocation(impl_->scene_prog, "u_view_proj");
        impl_->u_draw_mode = gl.GetUniformLocation(impl_->scene_prog, "u_draw_mode");
        impl_->u_camera_pos = gl.GetUniformLocation(impl_->scene_prog, "u_camera_pos");
        impl_->u_albedo_ao = gl.GetUniformLocation(impl_->scene_prog, "u_albedo_ao");
        impl_->u_mat_norm = gl.GetUniformLocation(impl_->scene_prog, "u_mat_norm");
        impl_->u_oled_tex = gl.GetUniformLocation(impl_->scene_prog, "u_oled_tex");
        impl_->u_oled_on = gl.GetUniformLocation(impl_->scene_prog, "u_oled_on");
        impl_->u_oled_inv = gl.GetUniformLocation(impl_->scene_prog, "u_oled_inv");
        impl_->u_oled_entire = gl.GetUniformLocation(impl_->scene_prog, "u_oled_entire");
        impl_->u_oled_contrast = gl.GetUniformLocation(impl_->scene_prog, "u_oled_contrast");
        impl_->u_brdf_lut = gl.GetUniformLocation(impl_->scene_prog, "u_brdf_lut");
        impl_->u_shadow_map = gl.GetUniformLocation(impl_->scene_prog, "u_shadow_map");
        impl_->u_light_vp = gl.GetUniformLocation(impl_->scene_prog, "u_light_vp");
        impl_->u_key_light_dir = gl.GetUniformLocation(impl_->scene_prog, "u_key_light_dir");
        impl_->u_shadow_texel_mm = gl.GetUniformLocation(impl_->scene_prog, "u_shadow_texel_mm");
        impl_->u_shadow_inv_res = gl.GetUniformLocation(impl_->scene_prog, "u_shadow_inv_res");
        impl_->u_led_pos = gl.GetUniformLocation(impl_->scene_prog, "u_led_pos");
        impl_->u_led_color_int = gl.GetUniformLocation(impl_->scene_prog, "u_led_color_int");
        impl_->u_led_lens_emit = gl.GetUniformLocation(impl_->scene_prog, "u_led_lens_emit");
        impl_->u_oled_center = gl.GetUniformLocation(impl_->scene_prog, "u_oled_center");
        impl_->u_oled_spill_color = gl.GetUniformLocation(impl_->scene_prog, "u_oled_spill_color");
        impl_->u_bg_edge = gl.GetUniformLocation(impl_->scene_prog, "u_bg_edge");
        impl_->u_bg_center = gl.GetUniformLocation(impl_->scene_prog, "u_bg_center");
        impl_->u_is_light_theme = gl.GetUniformLocation(impl_->scene_prog, "u_is_light_theme");
        impl_->u_lighting_rig = gl.GetUniformLocation(impl_->scene_prog, "u_lighting_rig");
        impl_->u_top_blend = gl.GetUniformLocation(impl_->scene_prog, "u_top_blend");

        impl_->bb_view_proj = gl.GetUniformLocation(impl_->billboard_prog, "u_view_proj");
        impl_->bb_center = gl.GetUniformLocation(impl_->billboard_prog, "u_center");
        impl_->bb_cam_right = gl.GetUniformLocation(impl_->billboard_prog, "u_cam_right");
        impl_->bb_cam_up = gl.GetUniformLocation(impl_->billboard_prog, "u_cam_up");
        impl_->bb_radius = gl.GetUniformLocation(impl_->billboard_prog, "u_radius");
        impl_->bb_glow_color = gl.GetUniformLocation(impl_->billboard_prog, "u_glow_color");
        impl_->bb_intensity = gl.GetUniformLocation(impl_->billboard_prog, "u_intensity");
        impl_->bb_ring_mode = gl.GetUniformLocation(impl_->billboard_prog, "u_ring_mode");

        impl_->mr_msaa_hdr = gl.GetUniformLocation(impl_->msaa_resolve_prog, "u_msaa_hdr");
        impl_->mr_msaa_id = gl.GetUniformLocation(impl_->msaa_resolve_prog, "u_msaa_id");
        impl_->mr_sample_count = gl.GetUniformLocation(impl_->msaa_resolve_prog, "u_sample_count");
        impl_->mr_has_id = gl.GetUniformLocation(impl_->msaa_resolve_prog, "u_has_id");

        impl_->bd_src_tex = gl.GetUniformLocation(impl_->bloom_down_prog, "u_src_tex");
        impl_->bd_inv_src_size = gl.GetUniformLocation(impl_->bloom_down_prog, "u_inv_src_size");
        impl_->bd_first_pass = gl.GetUniformLocation(impl_->bloom_down_prog, "u_first_pass");
        impl_->bd_threshold = gl.GetUniformLocation(impl_->bloom_down_prog, "u_threshold");
        impl_->bd_knee = gl.GetUniformLocation(impl_->bloom_down_prog, "u_knee");

        impl_->bu_src_tex = gl.GetUniformLocation(impl_->bloom_up_prog, "u_src_tex");
        impl_->bu_inv_src_size = gl.GetUniformLocation(impl_->bloom_up_prog, "u_inv_src_size");
        impl_->bu_filter_radius = gl.GetUniformLocation(impl_->bloom_up_prog, "u_filter_radius");

        impl_->cmp_hdr_tex = gl.GetUniformLocation(impl_->composite_prog, "u_hdr_tex");
        impl_->cmp_bloom_tex = gl.GetUniformLocation(impl_->composite_prog, "u_bloom_tex");
        impl_->cmp_id_tex = gl.GetUniformLocation(impl_->composite_prog, "u_id_tex");
        impl_->cmp_inv_tex_size = gl.GetUniformLocation(impl_->composite_prog, "u_inv_tex_size");
        impl_->cmp_enable_fxaa = gl.GetUniformLocation(impl_->composite_prog, "u_enable_fxaa");
        impl_->cmp_bloom_strength = gl.GetUniformLocation(impl_->composite_prog, "u_bloom_strength");
        impl_->cmp_has_id = gl.GetUniformLocation(impl_->composite_prog, "u_has_id");
        impl_->cmp_hovered_id = gl.GetUniformLocation(impl_->composite_prog, "u_hovered_id");
        impl_->cmp_selected_id = gl.GetUniformLocation(impl_->composite_prog, "u_selected_id");
        impl_->cmp_cross_id_min = gl.GetUniformLocation(impl_->composite_prog, "u_cross_id_min");
        impl_->cmp_cross_id_max = gl.GetUniformLocation(impl_->composite_prog, "u_cross_id_max");
        impl_->cmp_outline_hover = gl.GetUniformLocation(impl_->composite_prog, "u_outline_color_hover");
        impl_->cmp_outline_select = gl.GetUniformLocation(impl_->composite_prog, "u_outline_color_select");
        impl_->cmp_outline_cross = gl.GetUniformLocation(impl_->composite_prog, "u_outline_color_cross");

        // Upload static ZedBoard + Desk mesh
        MeshData mesh = generate_zedboard_mesh();
        impl_->stats.triangles = mesh.total_triangles();
        impl_->ranges = std::move(mesh.ranges);

        gl.GenVertexArrays(1, &impl_->mesh_vao);
        gl.GenBuffers(1, &impl_->mesh_vbo);
        gl.GenBuffers(1, &impl_->mesh_ebo);

        gl.BindVertexArray(impl_->mesh_vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, impl_->mesh_vbo);
        gl.BufferData(
            GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(mesh.vertices.size() * sizeof(Vertex)),
            mesh.vertices.data(),
            GL_STATIC_DRAW);

        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, impl_->mesh_ebo);
        gl.BufferData(
            GL_ELEMENT_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(uint32_t)),
            mesh.indices.data(),
            GL_STATIC_DRAW);

        const auto stride = static_cast<GLsizei>(sizeof(Vertex));
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, pos)));
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, normal)));
        gl.EnableVertexAttribArray(2);
        gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, uv)));
        gl.EnableVertexAttribArray(3);
        gl.VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, color)));
        gl.EnableVertexAttribArray(4);
        gl.VertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, roughness)));
        gl.EnableVertexAttribArray(5);
        gl.VertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, metallic)));
        gl.EnableVertexAttribArray(6);
        gl.VertexAttribIPointer(6, 1, GL_UNSIGNED_INT, stride, reinterpret_cast<const void*>(offsetof(Vertex, part_id)));
        gl.BindVertexArray(0);

        // Upload dedicated snap-on 3D Pmod card VAOs (never modifying the golden ZedBoard VAO)
        auto upload_card_mesh = [&](const auto& cm, GLuint& vao, GLuint& vbo, GLuint& ebo) {
            gl.GenVertexArrays(1, &vao);
            gl.GenBuffers(1, &vbo);
            gl.GenBuffers(1, &ebo);
            gl.BindVertexArray(vao);
            gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
            gl.BufferData(
                GL_ARRAY_BUFFER,
                static_cast<GLsizeiptr>(cm.vertices.size() * sizeof(Vertex)),
                cm.vertices.data(),
                GL_STATIC_DRAW);
            gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
            gl.BufferData(
                GL_ELEMENT_ARRAY_BUFFER,
                static_cast<GLsizeiptr>(cm.indices.size() * sizeof(uint32_t)),
                cm.indices.data(),
                GL_STATIC_DRAW);
            gl.EnableVertexAttribArray(0);
            gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, pos)));
            gl.EnableVertexAttribArray(1);
            gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, normal)));
            gl.EnableVertexAttribArray(2);
            gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, uv)));
            gl.EnableVertexAttribArray(3);
            gl.VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, color)));
            gl.EnableVertexAttribArray(4);
            gl.VertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, roughness)));
            gl.EnableVertexAttribArray(5);
            gl.VertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offsetof(Vertex, metallic)));
            gl.EnableVertexAttribArray(6);
            gl.VertexAttribIPointer(6, 1, GL_UNSIGNED_INT, stride, reinterpret_cast<const void*>(offsetof(Vertex, part_id)));
            gl.BindVertexArray(0);
        };
        {
            const PmodCardMesh oled_card = generate_pmod_oled_card_mesh();
            impl_->pmod_oled_body_range = oled_card.body;
            impl_->pmod_oled_glass_range = oled_card.glass;
            upload_card_mesh(oled_card, impl_->pmod_oled_vao, impl_->pmod_oled_vbo, impl_->pmod_oled_ebo);

            const PmodCardMesh acl_card = generate_pmod_acl_card_mesh();
            impl_->pmod_acl_body_range = acl_card.body;
            upload_card_mesh(acl_card, impl_->pmod_acl_vao, impl_->pmod_acl_vbo, impl_->pmod_acl_ebo);

            const PmodSsdCardMesh ssd_card = generate_pmod_ssd_card_mesh();
            impl_->pmod_ssd_body_range = ssd_card.body;
            impl_->pmod_ssd_seg_ranges = ssd_card.seg_ranges;
            upload_card_mesh(ssd_card, impl_->pmod_ssd_vao, impl_->pmod_ssd_vbo, impl_->pmod_ssd_ebo);
        }

        // Fullscreen / billboard quad VAO
        constexpr std::array<float, 12> kQuadVerts{
            -1.0f, -1.0f,
             1.0f, -1.0f,
             1.0f,  1.0f,
            -1.0f, -1.0f,
             1.0f,  1.0f,
            -1.0f,  1.0f,
        };
        gl.GenVertexArrays(1, &impl_->quad_vao);
        gl.GenBuffers(1, &impl_->quad_vbo);
        gl.BindVertexArray(impl_->quad_vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, impl_->quad_vbo);
        gl.BufferData(
            GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(sizeof(kQuadVerts)),
            kQuadVerts.data(),
            GL_STATIC_DRAW);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        gl.BindVertexArray(0);

        // Split-Sum GGX BRDF LUT (128x128 GL_RG16F)
        const std::vector<float> brdf_data = generate_brdf_lut(128u);
        glGenTextures(1, &impl_->brdf_lut_tex);
        glBindTexture(GL_TEXTURE_2D, impl_->brdf_lut_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, 128, 128, 0, GL_RG, GL_FLOAT, brdf_data.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        // PCB textures: fast 256^2 synchronous fallback, then async full-res bake
        glGenTextures(1, &impl_->albedo_ao_tex);
        glBindTexture(GL_TEXTURE_2D, impl_->albedo_ao_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glGenTextures(1, &impl_->mat_norm_tex);
        glBindTexture(GL_TEXTURE_2D, impl_->mat_norm_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        const PcbTextureSet fallback_tex = bake_pcb_textures(256u);
        impl_->upload_pcb_textures(fallback_tex, false);

        // OLED 128x32 GL_R8 GL_NEAREST texture (DISP1 + snap-on Pmod OLED card)
        glGenTextures(1, &impl_->oled_tex);
        glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_R8,
            128, 32, 0, GL_RED, GL_UNSIGNED_BYTE, impl_->oled_bytes.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glGenTextures(1, &impl_->pmod_oled_tex);
        glBindTexture(GL_TEXTURE_2D, impl_->pmod_oled_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_R8,
            128, 32, 0, GL_RED, GL_UNSIGNED_BYTE, impl_->pmod_oled_bytes.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);

        impl_->ensure_shadow_map(impl_->stats.tier);

        impl_->initialized = true;
        impl_->pending_redraw = true;
        impl_->oled_dirty = true;
        impl_->pmod_oled_dirty = true;

        const uint32_t desired_res = (impl_->stats.tier == QualityTier::Gpu) ? 4096u : 2048u;
        const uint32_t clamped_res = std::min(desired_res, static_cast<uint32_t>(std::max(impl_->max_tex_size, 256)));
        impl_->bake_finished = false;
        impl_->stats.pcb_baked = false;
        impl_->stats.pcb_bake_done = false;
        impl_->bake_thread = std::thread([impl = impl_.get(), clamped_res]() {
            try {
                PcbTextureSet baked = load_or_bake_pcb_textures(clamped_res);
                std::lock_guard<std::mutex> lock(impl->bake_mutex);
                impl->pending_bake = std::move(baked);
                impl->bake_finished = true;
            } catch (...) {
                // Retain 256^2 fallback texture and mark bake settled so UI stops spinning
                std::lock_guard<std::mutex> lock(impl->bake_mutex);
                impl->bake_finished = true;
            }
        });
    } catch (...) {
        impl_->destroy_gl();
        throw;
    }
}

void GlRenderer::destroy() {
    impl_->destroy_gl();
}

void GlRenderer::finish_pending_bake() {
    impl_->join_bake_thread();
    if (impl_->initialized && impl_->poll_and_upload_bake()) {
        impl_->pending_redraw = true;
    }
}

void GlRenderer::upload_oled_gddram(
    const std::array<uint8_t, 512>& gddram,
    const std::array<float, 128 * 32>& phosphor,
    bool display_on,
    bool inverted,
    bool entire_on,
    float contrast) {
    bool any_phosphor = false;
    for (float v : phosphor) {
        if (v > 1e-4f) {
            any_phosphor = true;
            break;
        }
    }

    std::array<uint8_t, 128u * 32u> next_bytes{};
    double accum_luma = 0.0;
    const float safe_contrast = std::clamp(contrast, 0.0f, 1.0f);

    for (unsigned y = 0u; y < 32u; ++y) {
        for (unsigned x = 0u; x < 128u; ++x) {
            const std::size_t idx = static_cast<std::size_t>(y) * 128u + x;
            float p = phosphor[idx];
            if (!any_phosphor && display_on) {
                if (entire_on) {
                    p = safe_contrast;
                } else {
                    const uint8_t col_byte = gddram[(y / 8u) * 128u + x];
                    const bool bit = ((col_byte >> (y & 7u)) & 1u) != 0u;
                    const bool active = inverted ? !bit : bit;
                    p = active ? safe_contrast : 0.0f;
                }
            }
            const float clamped = std::clamp(p, 0.0f, 1.0f);
            next_bytes[idx] = static_cast<uint8_t>(std::lround(clamped * 255.0f));
            accum_luma += static_cast<double>(clamped);
        }
    }

    if (next_bytes != impl_->oled_bytes) {
        impl_->oled_bytes = next_bytes;
        const float avg = static_cast<float>(accum_luma / static_cast<double>(next_bytes.size()));
        impl_->oled_spill_color = {0.14f * avg * 1.6f, 0.85f * avg * 1.6f, 0.98f * avg * 1.6f};
        impl_->oled_dirty = true;
    }
}

void GlRenderer::upload_pmod_oled_gddram(const uint8_t* gddram_512) {
    std::array<uint8_t, 128u * 32u> next_bytes{};
    if (gddram_512 != nullptr) {
        for (unsigned y = 0u; y < 32u; ++y) {
            const std::size_t page_base = static_cast<std::size_t>(y / 8u) * 128u;
            const uint8_t bit_mask = static_cast<uint8_t>(1u << (y & 7u));
            for (unsigned x = 0u; x < 128u; ++x) {
                const bool bit = (gddram_512[page_base + x] & bit_mask) != 0u;
                next_bytes[static_cast<std::size_t>(y) * 128u + x] = bit ? 255u : 0u;
            }
        }
    }
    if (next_bytes != impl_->pmod_oled_bytes) {
        impl_->pmod_oled_bytes = next_bytes;
        impl_->pmod_oled_dirty = true;
    }
}

void GlRenderer::upload_vga_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool linear_filter) {
    if (!impl_->initialized) {
        return;
    }
    impl_->vga_tex.upload_rgba(rgba, w, h, linear_filter);
}

void GlRenderer::clear_vga() noexcept {
    if (!impl_->initialized) {
        return;
    }
    impl_->vga_tex.release();
}

uint32_t GlRenderer::vga_texture_id() const noexcept {
    if (!impl_->initialized) {
        return 0u;
    }
    return impl_->vga_tex.id();
}

void GlRenderer::set_tier_override(std::optional<QualityTier> override_tier) {
    impl_->tier_override = override_tier;
    const QualityTier next_tier = override_tier.value_or(impl_->detected_tier);
    if (next_tier != impl_->stats.tier) {
        impl_->stats.tier = next_tier;
        impl_->shadow_dirty = true;
        impl_->pending_redraw = true;
    }
}

void GlRenderer::set_backdrop_theme(ThemeId theme, LightingRig rig) {
    if (impl_->theme_id != theme || impl_->lighting_rig != rig) {
        if (impl_->lighting_rig != rig) {
            impl_->shadow_dirty = true;
        }
        impl_->theme_id = theme;
        impl_->lighting_rig = rig;
        impl_->pending_redraw = true;
    }
}

void GlRenderer::render(const SceneFrame& frame, uint32_t vp_w, uint32_t vp_h) {
    if (!impl_->initialized) {
        return;
    }

    const QualityTier active_tier = impl_->tier_override.value_or(impl_->detected_tier);
    impl_->stats.tier = active_tier;
    const float desired_aniso = (active_tier == QualityTier::Gpu) ? impl_->supported_max_anisotropy : 1.0f;
    if (std::abs(desired_aniso - impl_->applied_anisotropy) > 1e-3f) {
        impl_->apply_pcb_anisotropy(active_tier);
    }

    const bool fbo_resized = impl_->ensure_fbo(vp_w, vp_h, active_tier);
    const bool shadow_resized = impl_->ensure_shadow_map(active_tier);
    const bool bake_uploaded = impl_->poll_and_upload_bake();

    const bool should_draw =
        frame.needs_redraw ||
        fbo_resized ||
        shadow_resized ||
        impl_->oled_dirty ||
        impl_->pmod_oled_dirty ||
        bake_uploaded ||
        impl_->pending_redraw;

    if (!should_draw) {
        return;
    }

    const auto& gl = impl_->gl;
    glDisable(GL_FRAMEBUFFER_SRGB);

    if (impl_->oled_dirty) {
        glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(
            GL_TEXTURE_2D, 0, 0, 0, 128, 32,
            GL_RED, GL_UNSIGNED_BYTE, impl_->oled_bytes.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        impl_->oled_dirty = false;
    }
    if (impl_->pmod_oled_dirty) {
        glBindTexture(GL_TEXTURE_2D, impl_->pmod_oled_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(
            GL_TEXTURE_2D, 0, 0, 0, 128, 32,
            GL_RED, GL_UNSIGNED_BYTE, impl_->pmod_oled_bytes.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        impl_->pmod_oled_dirty = false;
    }

    // ---- Pass 0: Cached Orthographic PCF Shadow Map (only when switches/buttons/cards/rig/res change) ----
    const uint64_t shadow_hash = compute_shadow_fingerprint(frame, impl_->lighting_rig, impl_->shadow_res);
    if (impl_->shadow_dirty || shadow_hash != impl_->last_shadow_hash) {
        const bool has_acl_card =
            (frame.pmod_cards.acl_port >= 0 && frame.pmod_cards.acl_port <= 3);
        const bool has_pmod_cards =
            has_acl_card ||
            (frame.pmod_cards.oled_port >= 0 && frame.pmod_cards.oled_port <= 3) ||
            (frame.pmod_cards.ssd_port >= 0 && frame.pmod_cards.ssd_port <= 3);
        impl_->cached_frustum = compute_board_shadow_frustum(
            impl_->lighting_rig, frame.camera_yaw_deg, frame.camera_pitch_deg, impl_->shadow_res,
            has_pmod_cards, has_acl_card);
        impl_->render_shadow_pass(frame, impl_->cached_frustum);
        impl_->last_shadow_hash = shadow_hash;
        impl_->shadow_dirty = false;
    }

    // ---- Pass 1: Linear HDR (GL_RGBA16F) + Part-ID (GL_R16UI) MRT Scene Render ----
    const GLuint target_fbo = impl_->fbo_msaa ? impl_->msaa_fbo : impl_->hdr_resolved_fbo;
    gl.BindFramebuffer(GL_FRAMEBUFFER, target_fbo);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));

    if (impl_->id_mrt_active) {
        constexpr std::array<GLenum, 2> kMrt2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        gl.DrawBuffers(2, kMrt2.data());
    } else {
        constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
        gl.DrawBuffers(1, &kMrt1);
    }

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);

    const ThemeTokens& tok = theme_tokens(impl_->theme_id);
    const Vec3 bg_edge_target{
        srgb_to_linear(tok.cyclorama_edge.r),
        srgb_to_linear(tok.cyclorama_edge.g),
        srgb_to_linear(tok.cyclorama_edge.b),
    };
    const Vec3 bg_center_target{
        srgb_to_linear(tok.cyclorama_center.r),
        srgb_to_linear(tok.cyclorama_center.g),
        srgb_to_linear(tok.cyclorama_center.b),
    };
    const Vec3 bg_edge_hdr = invert_pbr_neutral_tonemap(bg_edge_target);
    const Vec3 bg_center_hdr = invert_pbr_neutral_tonemap(bg_center_target);

    // Clear float HDR attachment, integer Part-ID attachment, and depth buffer explicitly per GL 3.3 spec
    const std::array<GLfloat, 4> clear_hdr{bg_edge_hdr.x, bg_edge_hdr.y, bg_edge_hdr.z, 1.0f};
    gl.ClearBufferfv(GL_COLOR, 0, clear_hdr.data());
    if (impl_->id_mrt_active) {
        constexpr std::array<GLuint, 4> kClearId{0u, 0u, 0u, 0u};
        gl.ClearBufferuiv(GL_COLOR, 1, kClearId.data());
    }
    glClear(GL_DEPTH_BUFFER_BIT);

    gl.UseProgram(impl_->scene_prog);
    gl.UniformMatrix4fv(impl_->u_view_proj, 1, GL_FALSE, frame.view_proj.m.data());
    gl.Uniform3f(impl_->u_camera_pos, frame.camera_pos.x, frame.camera_pos.y, frame.camera_pos.z);
    gl.UniformMatrix4fv(impl_->u_light_vp, 1, GL_FALSE, impl_->cached_frustum.light_vp.m.data());
    gl.Uniform3f(
        impl_->u_key_light_dir,
        impl_->cached_frustum.light_dir.x,
        impl_->cached_frustum.light_dir.y,
        impl_->cached_frustum.light_dir.z);
    gl.Uniform1f(impl_->u_shadow_texel_mm, impl_->cached_frustum.texel_world_mm);
    gl.Uniform1f(impl_->u_shadow_inv_res, 1.0f / static_cast<float>(std::max(impl_->shadow_res, 1u)));
    gl.Uniform3f(impl_->u_bg_edge, bg_edge_hdr.x, bg_edge_hdr.y, bg_edge_hdr.z);
    gl.Uniform3f(impl_->u_bg_center, bg_center_hdr.x, bg_center_hdr.y, bg_center_hdr.z);
    gl.Uniform1i(impl_->u_is_light_theme, tok.is_dark ? 0 : 1);
    gl.Uniform1i(impl_->u_lighting_rig, static_cast<GLint>(impl_->lighting_rig));
    gl.Uniform1f(impl_->u_top_blend, top_lamp_blend(quantize_deg(frame.camera_pitch_deg)));

    // Bind PBR & Shadow textures
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, impl_->albedo_ao_tex);
    gl.Uniform1i(impl_->u_albedo_ao, 0);

    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, impl_->mat_norm_tex);
    gl.Uniform1i(impl_->u_mat_norm, 1);

    gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
    gl.Uniform1i(impl_->u_oled_tex, 2);
    gl.Uniform1i(impl_->u_oled_on, 1);
    gl.Uniform1i(impl_->u_oled_inv, 0);
    gl.Uniform1i(impl_->u_oled_entire, 0);
    gl.Uniform1f(impl_->u_oled_contrast, 1.0f);

    gl.ActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, impl_->brdf_lut_tex);
    gl.Uniform1i(impl_->u_brdf_lut, 3);

    gl.ActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, impl_->shadow_depth_tex);
    gl.Uniform1i(impl_->u_shadow_map, 4);

    // Upload 12 LED point lights & OLED spill
    std::array<float, 36> led_pos_flat{};
    std::array<float, 48> led_col_flat{};
    for (std::size_t i = 0; i < 12u; ++i) {
        led_pos_flat[i * 3u + 0u] = impl_->led_positions[i].x;
        led_pos_flat[i * 3u + 1u] = impl_->led_positions[i].y;
        led_pos_flat[i * 3u + 2u] = impl_->led_positions[i].z;

        const auto& l = frame.leds[i];
        const Vec3 lin = srgb_u8_to_linear(l.r, l.g, l.b);
        led_col_flat[i * 4u + 0u] = lin.x;
        led_col_flat[i * 4u + 1u] = lin.y;
        led_col_flat[i * 4u + 2u] = lin.z;
        led_col_flat[i * 4u + 3u] = l.intensity;
    }
    gl.Uniform3fv(impl_->u_led_pos, 12, led_pos_flat.data());
    gl.Uniform4fv(impl_->u_led_color_int, 12, led_col_flat.data());
    gl.Uniform3f(impl_->u_oled_center, impl_->oled_center.x, impl_->oled_center.y, impl_->oled_center.z);
    gl.Uniform3f(
        impl_->u_oled_spill_color,
        impl_->oled_spill_color.x,
        impl_->oled_spill_color.y,
        impl_->oled_spill_color.z);

    const Mat4 identity = Mat4::identity();
    // Scale 420x340 mm DeskPlane to seamless 3150x3060 mm infinite studio sweep without altering geometry
    const Mat4 cyclorama_model = Mat4::scale({7.5f, 1.0f, 9.0f});
    gl.BindVertexArray(impl_->mesh_vao);

    for (const auto& r : impl_->ranges) {
        const void* offset_ptr = reinterpret_cast<const void*>(
            static_cast<std::uintptr_t>(r.index_offset) * sizeof(uint32_t));
        switch (r.kind) {
        case SubmeshKind::BoardTop:
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 0);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        case SubmeshKind::DeskPlane:
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, cyclorama_model.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 1);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        case SubmeshKind::StaticParts:
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 2);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        case SubmeshKind::SwitchLever:
        case SubmeshKind::ButtonPlunger: {
            const Mat4* dyn_mat = &identity;
            for (const auto& dp : frame.dynamic_parts) {
                if (dp.part_id == r.owner_part_id) {
                    dyn_mat = &dp.model;
                    break;
                }
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, dyn_mat->m.data());
            gl.Uniform1i(impl_->u_draw_mode, 2);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        }
        case SubmeshKind::OledGlass:
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
            gl.Uniform1i(impl_->u_draw_mode, 3);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        case SubmeshKind::LedLens: {
            Vec3 emit_lin{0.0f, 0.0f, 0.0f};
            float emit_int = 0.0f;
            if (const PartSpec* part = find_part_by_id(r.owner_part_id)) {
                if (part->emissive_index >= 0 && part->emissive_index < 12) {
                    const auto& l = frame.leds[static_cast<std::size_t>(part->emissive_index)];
                    emit_lin = srgb_u8_to_linear(l.r, l.g, l.b);
                    emit_int = l.intensity;
                }
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
            gl.Uniform4f(impl_->u_led_lens_emit, emit_lin.x, emit_lin.y, emit_lin.z, emit_int);
            gl.Uniform1i(impl_->u_draw_mode, 4);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, offset_ptr);
            break;
        }
        }
    }

    // ---- Pass 1a: Snap-on 3D Pmod Cards (OLED with live GL_R8 glass & tilted ACL) ----
    if (impl_->pmod_oled_vao != 0u) {
        if (const auto tf = pmod_oled_card_transform(frame.pmod_cards.oled_port)) {
            gl.BindVertexArray(impl_->pmod_oled_vao);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            if (impl_->pmod_oled_body_range.index_count > 0u) {
                const void* body_off = reinterpret_cast<const void*>(
                    static_cast<std::uintptr_t>(impl_->pmod_oled_body_range.index_offset) * sizeof(uint32_t));
                gl.Uniform1i(impl_->u_draw_mode, 2);
                glDrawElements(
                    GL_TRIANGLES,
                    static_cast<GLsizei>(impl_->pmod_oled_body_range.index_count),
                    GL_UNSIGNED_INT,
                    body_off);
            }
            if (impl_->pmod_oled_glass_range.index_count > 0u) {
                const void* glass_off = reinterpret_cast<const void*>(
                    static_cast<std::uintptr_t>(impl_->pmod_oled_glass_range.index_offset) * sizeof(uint32_t));
                gl.ActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, impl_->pmod_oled_tex);
                gl.Uniform1i(impl_->u_oled_on, (frame.pmod_cards.oled_valid && frame.pmod_cards.oled_display_on) ? 1 : 0);
                gl.Uniform1i(impl_->u_oled_inv, frame.pmod_cards.oled_inverted ? 1 : 0);
                gl.Uniform1i(impl_->u_oled_entire, frame.pmod_cards.oled_entire_on ? 1 : 0);
                gl.Uniform1f(impl_->u_oled_contrast, static_cast<float>(frame.pmod_cards.oled_contrast) / 255.0f);
                gl.Uniform1i(impl_->u_draw_mode, 3);
                glDrawElements(
                    GL_TRIANGLES,
                    static_cast<GLsizei>(impl_->pmod_oled_glass_range.index_count),
                    GL_UNSIGNED_INT,
                    glass_off);

                // Restore DISP1 OLED texture & default OLED uniforms cleanly
                gl.ActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
                gl.Uniform1i(impl_->u_oled_on, 1);
                gl.Uniform1i(impl_->u_oled_inv, 0);
                gl.Uniform1i(impl_->u_oled_entire, 0);
                gl.Uniform1f(impl_->u_oled_contrast, 1.0f);
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
        }
    }
    if (impl_->pmod_acl_vao != 0u) {
        if (const auto tf = pmod_acl_card_transform(
                frame.pmod_cards.acl_port,
                frame.pmod_cards.acl_pitch_deg,
                frame.pmod_cards.acl_roll_deg)) {
            gl.BindVertexArray(impl_->pmod_acl_vao);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            if (impl_->pmod_acl_body_range.index_count > 0u) {
                const void* body_off = reinterpret_cast<const void*>(
                    static_cast<std::uintptr_t>(impl_->pmod_acl_body_range.index_offset) * sizeof(uint32_t));
                gl.Uniform1i(impl_->u_draw_mode, 2);
                glDrawElements(
                    GL_TRIANGLES,
                    static_cast<GLsizei>(impl_->pmod_acl_body_range.index_count),
                    GL_UNSIGNED_INT,
                    body_off);
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
        }
    }
    if (impl_->pmod_ssd_vao != 0u) {
        if (const auto tf = pmod_ssd_card_transform(frame.pmod_cards.ssd_port)) {
            gl.BindVertexArray(impl_->pmod_ssd_vao);
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, tf->model.m.data());
            if (impl_->pmod_ssd_body_range.index_count > 0u) {
                const void* body_off = reinterpret_cast<const void*>(
                    static_cast<std::uintptr_t>(impl_->pmod_ssd_body_range.index_offset) * sizeof(uint32_t));
                gl.Uniform1i(impl_->u_draw_mode, 2);
                glDrawElements(
                    GL_TRIANGLES,
                    static_cast<GLsizei>(impl_->pmod_ssd_body_range.index_count),
                    GL_UNSIGNED_INT,
                    body_off);
            }
            gl.Uniform1i(impl_->u_draw_mode, 4);
            for (std::size_t i = 0u; i < 14u; ++i) {
                const DrawRange& sr = impl_->pmod_ssd_seg_ranges[i];
                if (sr.index_count == 0u) {
                    continue;
                }
                const float glow = std::clamp(frame.pmod_cards.ssd_seg_glow[i], 0.0f, 1.0f);
                const void* seg_off = reinterpret_cast<const void*>(
                    static_cast<std::uintptr_t>(sr.index_offset) * sizeof(uint32_t));
                gl.Uniform4f(impl_->u_led_lens_emit, 1.0f, 0.08f, 0.04f, glow);
                glDrawElements(
                    GL_TRIANGLES,
                    static_cast<GLsizei>(sr.index_count),
                    GL_UNSIGNED_INT,
                    seg_off);
            }
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
        }
    }
    gl.BindVertexArray(0);

    // ---- Pass 1b: HDR Indicator Rings & 3D Pmod Pin Logic Overlays ----
    // Note: Legacy mode 0 circular LED glow billboards are retired; all 12 LEDs now emit pure linear HDR
    // radiance from their physical 3D LedLens geometry + PCB point-light spill + 4-level HDR Dual-Kawase bloom.
    const bool draw_pmod_overlays = frame.has_pmod_visual && frame.show_pin_overlays;
    const bool draw_probe_rings = frame.show_pin_overlays && (frame.probed_pmod_mask != 0u);
    bool any_indicator_ring =
        draw_pmod_overlays ||
        draw_probe_rings ||
        frame.cross_highlight_pmod_index.has_value() ||
        (frame.hovered && frame.hovered->kind == PickHit::Kind::PmodPin) ||
        (frame.selected && frame.selected->kind == PickHit::Kind::PmodPin);
    if (!any_indicator_ring) {
        for (std::size_t i = 0; i < 12u; ++i) {
            if (frame.leds[i].unknown_x || frame.leds[i].high_z || frame.leds[i].fault) {
                any_indicator_ring = true;
                break;
            }
        }
    }
    if (any_indicator_ring) {
        constexpr GLenum kColorOnly = GL_COLOR_ATTACHMENT0;
        gl.DrawBuffers(1, &kColorOnly);

        const Vec3 cam_right{frame.view.at(0, 0), frame.view.at(0, 1), frame.view.at(0, 2)};
        const Vec3 cam_up{frame.view.at(1, 0), frame.view.at(1, 1), frame.view.at(1, 2)};

        gl.UseProgram(impl_->billboard_prog);
        gl.UniformMatrix4fv(impl_->bb_view_proj, 1, GL_FALSE, frame.view_proj.m.data());
        gl.Uniform3f(impl_->bb_cam_right, cam_right.x, cam_right.y, cam_right.z);
        gl.Uniform3f(impl_->bb_cam_up, cam_up.x, cam_up.y, cam_up.z);

        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        gl.BindVertexArray(impl_->quad_vao);

        for (std::size_t i = 0; i < 12u; ++i) {
            const auto& l = frame.leds[i];
            if (!l.unknown_x && !l.high_z && !l.fault) {
                continue;
            }
            const Vec3& pos = impl_->led_positions[i];
            Vec3 ring_col{1.0f, 0.55f, 0.04f};
            if (l.fault) {
                ring_col = {1.0f, 0.12f, 0.10f};
            } else if (l.high_z) {
                ring_col = {0.22f, 0.55f, 1.0f};
            }
            gl.Uniform3f(impl_->bb_center, pos.x, pos.y + 0.15f, pos.z);
            gl.Uniform1f(impl_->bb_radius, 5.2f);
            gl.Uniform3f(impl_->bb_glow_color, ring_col.x, ring_col.y, ring_col.z);
            gl.Uniform1f(impl_->bb_intensity, 1.0f);
            gl.Uniform1i(impl_->bb_ring_mode, 1);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }

        const auto pins = pmod_pin_specs();

        // Alpha-blended crisp Pmod pin logic beads (mode 3) + compact Z/probe/fault/cross-highlight rings (mode 2)
        if (draw_pmod_overlays || draw_probe_rings || frame.cross_highlight_pmod_index.has_value()) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            const Vec3 col_high = srgb_u8_to_linear(0x22u, 0xD4u, 0x7Eu);
            const Vec3 col_low  = srgb_u8_to_linear(0x52u, 0x60u, 0x71u);
            const Vec3 col_x    = srgb_u8_to_linear(0xF5u, 0xA5u, 0x24u);
            const Vec3 col_z    = srgb_u8_to_linear(0x8Bu, 0x94u, 0x9Eu);
            const Vec3 col_fault = srgb_u8_to_linear(0xEFu, 0x44u, 0x44u);
            const Vec3 col_probe = srgb_u8_to_linear(0x38u, 0xBDu, 0xF8u);
            const Vec3 col_cross = srgb_u8_to_linear(0xF5u, 0xA5u, 0x24u);

            auto draw_bb = [&](const Vec3& center, float radius, const Vec3& col, float intensity, int mode) {
                gl.Uniform3f(impl_->bb_center, center.x, center.y, center.z);
                gl.Uniform1f(impl_->bb_radius, radius);
                gl.Uniform3f(impl_->bb_glow_color, col.x, col.y, col.z);
                gl.Uniform1f(impl_->bb_intensity, intensity);
                gl.Uniform1i(impl_->bb_ring_mode, mode);
                glDrawArrays(GL_TRIANGLES, 0, 6);
            };

            for (std::size_t i = 0u; i < pins.size(); ++i) {
                const auto& pin = pins[i];
                const Vec3 to_cam = normalized(frame.camera_pos - pin.pin_tip_mm);
                const Vec3 base_pos = Vec3{pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.50f, pin.pin_tip_mm.z} + to_cam * 0.55f;
                const auto& pv = frame.pmod_pins[i];
                const bool is_probed = frame.show_pin_overlays && (((frame.probed_pmod_mask >> i) & 1u) != 0u);
                const bool is_faulted = draw_pmod_overlays && (pv.fault != ipc::PmodPinFault::kNone);
                const bool is_cross = frame.cross_highlight_pmod_index.has_value() &&
                                      (*frame.cross_highlight_pmod_index == static_cast<uint8_t>(i));

                if (draw_pmod_overlays) {
                    switch (pv.level) {
                    case ipc::PmodPinLevel::kHigh:
                        draw_bb(base_pos, 0.72f, col_high, 1.12f, 3);
                        break;
                    case ipc::PmodPinLevel::kLow:
                        draw_bb(base_pos, 0.70f, col_low, 1.00f, 3);
                        break;
                    case ipc::PmodPinLevel::kX:
                        draw_bb(base_pos, 0.72f, col_x, 1.12f, 3);
                        break;
                    case ipc::PmodPinLevel::kZ:
                    default:
                        draw_bb(base_pos, 0.80f, col_z, 0.78f, 2);
                        break;
                    }
                }
                if (is_probed) {
                    draw_bb(base_pos + to_cam * 0.04f, 1.06f, col_probe, 1.10f, 2);
                }
                if (is_faulted) {
                    draw_bb(base_pos + to_cam * 0.08f, 1.24f, col_fault, 1.18f, 2);
                }
                if (is_cross) {
                    draw_bb(base_pos + to_cam * 0.12f, 1.40f, col_cross, 1.22f, 2);
                }
            }
            glBlendFunc(GL_ONE, GL_ONE);
        }

        auto draw_pin_highlight = [&](const std::optional<PickHit>& hit, const Vec3& col) {
            if (!hit || hit->kind != PickHit::Kind::PmodPin) {
                return;
            }
            for (const auto& pin : pins) {
                if (pin.net_id == hit->id) {
                    const Vec3 to_cam = normalized(frame.camera_pos - pin.pin_tip_mm);
                    const Vec3 pos = Vec3{pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.50f, pin.pin_tip_mm.z} + to_cam * 0.65f;
                    gl.Uniform3f(impl_->bb_center, pos.x, pos.y, pos.z);
                    gl.Uniform1f(impl_->bb_radius, 1.65f);
                    gl.Uniform3f(impl_->bb_glow_color, col.x, col.y, col.z);
                    gl.Uniform1f(impl_->bb_intensity, 1.0f);
                    gl.Uniform1i(impl_->bb_ring_mode, 2);
                    glDrawArrays(GL_TRIANGLES, 0, 6);
                    break;
                }
            }
        };
        draw_pin_highlight(frame.hovered, {1.0f, 0.71f, 0.28f});
        draw_pin_highlight(frame.selected, {0.24f, 0.86f, 0.59f});
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    // ---- Pass 2: Custom Karis-Weighted HDR MSAA Resolve + Part-ID Resolve (GPU MSAA path) ----
    if (impl_->fbo_msaa) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->hdr_resolved_fbo);
        glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));
        if (impl_->id_mrt_active) {
            constexpr std::array<GLenum, 2> kMrt2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
            gl.DrawBuffers(2, kMrt2.data());
        } else {
            constexpr GLenum kMrt1 = GL_COLOR_ATTACHMENT0;
            gl.DrawBuffers(1, &kMrt1);
        }

        gl.UseProgram(impl_->msaa_resolve_prog);
        gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->msaa_hdr_tex);
        gl.Uniform1i(impl_->mr_msaa_hdr, 0);

        gl.ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->id_mrt_active ? impl_->msaa_id_tex : 0u);
        gl.Uniform1i(impl_->mr_msaa_id, 1);

        gl.Uniform1i(impl_->mr_sample_count, static_cast<GLint>(impl_->fbo_samples));
        gl.Uniform1i(impl_->mr_has_id, impl_->id_mrt_active ? 1 : 0);

        gl.BindVertexArray(impl_->quad_vao);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        gl.ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
        gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    }

    // ---- Pass 2b: Multi-Pass HDR Dual-Kawase / Jimenez 4-Level Bloom ----
    gl.BindVertexArray(impl_->quad_vao);
    glDisable(GL_BLEND);
    gl.UseProgram(impl_->bloom_down_prog);
    gl.Uniform1i(impl_->bd_src_tex, 0);
    gl.Uniform1f(impl_->bd_threshold, 1.15f);
    gl.Uniform1f(impl_->bd_knee, 0.50f);

    GLuint src_tex = impl_->hdr_resolved_tex;
    uint32_t src_w = impl_->fbo_w;
    uint32_t src_h = impl_->fbo_h;
    for (std::size_t lvl = 0; lvl < Impl::kBloomLevels; ++lvl) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bloom_fbo[lvl]);
        glViewport(0, 0, static_cast<GLsizei>(impl_->bloom_w[lvl]), static_cast<GLsizei>(impl_->bloom_h[lvl]));
        gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, src_tex);
        gl.Uniform2f(
            impl_->bd_inv_src_size,
            1.0f / static_cast<float>(std::max(1u, src_w)),
            1.0f / static_cast<float>(std::max(1u, src_h)));
        gl.Uniform1i(impl_->bd_first_pass, (lvl == 0u) ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        src_tex = impl_->bloom_tex[lvl];
        src_w = impl_->bloom_w[lvl];
        src_h = impl_->bloom_h[lvl];
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    gl.UseProgram(impl_->bloom_up_prog);
    gl.Uniform1i(impl_->bu_src_tex, 0);
    gl.Uniform1f(impl_->bu_filter_radius, 1.0f);
    for (std::size_t lvl = Impl::kBloomLevels - 1u; lvl > 0u; --lvl) {
        const std::size_t dst_lvl = lvl - 1u;
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bloom_fbo[dst_lvl]);
        glViewport(0, 0, static_cast<GLsizei>(impl_->bloom_w[dst_lvl]), static_cast<GLsizei>(impl_->bloom_h[dst_lvl]));
        gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, impl_->bloom_tex[lvl]);
        gl.Uniform2f(
            impl_->bu_inv_src_size,
            1.0f / static_cast<float>(std::max(1u, impl_->bloom_w[lvl])),
            1.0f / static_cast<float>(std::max(1u, impl_->bloom_h[lvl])));
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_BLEND);

    // ---- Pass 3: Composite (Linear Bloom + Khronos PBR Neutral Tonemap + sRGB + FXAA +
    //              Screen-Space Part-ID Silhouette Outline + IGN Dither) ----
    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->resolve_fbo);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));

    gl.UseProgram(impl_->composite_prog);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, impl_->hdr_resolved_tex);
    gl.Uniform1i(impl_->cmp_hdr_tex, 0);

    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, impl_->bloom_tex[0]);
    gl.Uniform1i(impl_->cmp_bloom_tex, 1);

    gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, impl_->id_mrt_active ? impl_->id_resolved_tex : 0u);
    gl.Uniform1i(impl_->cmp_id_tex, 2);

    gl.Uniform2f(
        impl_->cmp_inv_tex_size,
        1.0f / static_cast<float>(impl_->fbo_w),
        1.0f / static_cast<float>(impl_->fbo_h));
    gl.Uniform1i(impl_->cmp_enable_fxaa, impl_->fbo_msaa ? 0 : 1);

    float bloom_strength = 0.28f;
    if (impl_->lighting_rig == LightingRig::DarkLab) {
        bloom_strength = 0.36f;
    } else if (!tok.is_dark) {
        bloom_strength = 0.16f;
    }
    gl.Uniform1f(impl_->cmp_bloom_strength, bloom_strength);

    const auto mrt_id_for_hit = [](const std::optional<PickHit>& hit) noexcept -> uint32_t {
        if (!hit) {
            return 0u;
        }
        if (hit->kind == PickHit::Kind::Part && hit->id > 0u) {
            return hit->id + 1u;
        }
        if (hit->kind == PickHit::Kind::PmodCard && hit->card_part_id > 0u) {
            return static_cast<uint32_t>(hit->card_part_id) + 1u;
        }
        return 0u;
    };
    const uint32_t hover_mrt_id = mrt_id_for_hit(frame.hovered);
    const uint32_t select_mrt_id = mrt_id_for_hit(frame.selected);
    const bool has_cross_parts =
        (frame.cross_highlight_part_min <= frame.cross_highlight_part_max) &&
        (frame.cross_highlight_part_min > 0u);
    const uint32_t cross_mrt_min = has_cross_parts ? (static_cast<uint32_t>(frame.cross_highlight_part_min) + 1u) : 0u;
    const uint32_t cross_mrt_max = has_cross_parts ? (static_cast<uint32_t>(frame.cross_highlight_part_max) + 1u) : 0u;
    gl.Uniform1i(impl_->cmp_has_id, impl_->id_mrt_active ? 1 : 0);
    gl.Uniform1ui(impl_->cmp_hovered_id, hover_mrt_id);
    gl.Uniform1ui(impl_->cmp_selected_id, select_mrt_id);
    gl.Uniform1ui(impl_->cmp_cross_id_min, cross_mrt_min);
    gl.Uniform1ui(impl_->cmp_cross_id_max, cross_mrt_max);

    // v2: hover is the `signal` blue (probe / selection language); amber is reserved for warnings.
    const ColorRgba hover_outline = tok.is_dark
        ? ColorRgba::from_hex_string("#5CC8FF")
        : ColorRgba::from_hex_string("#0A6E9E");
    const ColorRgba select_outline = tok.is_dark
        ? ColorRgba::from_hex_string("#3DDC97")
        : ColorRgba::from_hex_string("#047857");
    const ColorRgba cross_outline = tok.is_dark
        ? ColorRgba::from_hex_string("#F5A524")
        : ColorRgba::from_hex_string("#D97706");
    gl.Uniform3f(impl_->cmp_outline_hover, hover_outline.r, hover_outline.g, hover_outline.b);
    gl.Uniform3f(impl_->cmp_outline_select, select_outline.r, select_outline.g, select_outline.b);
    gl.Uniform3f(impl_->cmp_outline_cross, cross_outline.r, cross_outline.g, cross_outline.b);

    gl.BindVertexArray(impl_->quad_vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Restore spotless GL state for ImGui_ImplOpenGL3_RenderDrawData (GL_FRAMEBUFFER_SRGB strictly OFF!)
    glDisable(GL_FRAMEBUFFER_SRGB);
    gl.BindVertexArray(0);
    gl.UseProgram(0);
    for (int unit = 4; unit >= 0; --unit) {
        gl.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    impl_->pending_redraw = false;
    ++impl_->stats.redraws;
}

uint32_t GlRenderer::color_texture_id() const noexcept {
    return impl_->resolve_tex;
}

uint32_t GlRenderer::part_id_texture_id() const noexcept {
    return impl_->id_resolved_tex;
}

bool GlRenderer::read_rgba_pixels(
    uint32_t& out_w,
    uint32_t& out_h,
    std::vector<uint8_t>& out_rgba) const {
    if (!impl_->initialized || impl_->resolve_fbo == 0u || impl_->fbo_w == 0u || impl_->fbo_h == 0u) {
        return false;
    }
    const uint32_t w = impl_->fbo_w;
    const uint32_t h = impl_->fbo_h;
    std::vector<uint8_t> bottom_up(static_cast<std::size_t>(w) * h * 4u);

    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->resolve_fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, bottom_up.data());
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    out_rgba.resize(bottom_up.size());
    const std::size_t row_bytes = static_cast<std::size_t>(w) * 4u;
    for (uint32_t y = 0u; y < h; ++y) {
        const std::size_t src_row = static_cast<std::size_t>(h - 1u - y) * row_bytes;
        const std::size_t dst_row = static_cast<std::size_t>(y) * row_bytes;
        std::memcpy(out_rgba.data() + dst_row, bottom_up.data() + src_row, row_bytes);
    }
    out_w = w;
    out_h = h;
    return true;
}

const GlRendererStats& GlRenderer::stats() const noexcept {
    return impl_->stats;
}

std::string_view GlRenderer::gl_renderer_name() const noexcept {
    return impl_->renderer_name;
}

void GlRenderer::clear_default_framebuffer(uint32_t win_w, uint32_t win_h, ColorRgba color) noexcept {
    glDisable(GL_FRAMEBUFFER_SRGB);
    glViewport(0, 0, static_cast<GLsizei>(std::max(1u, win_w)), static_cast<GLsizei>(std::max(1u, win_h)));
    glClearColor(color.r, color.g, color.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

bool GlRenderer::read_default_framebuffer_rgba(
    uint32_t win_w,
    uint32_t win_h,
    std::vector<uint8_t>& out_rgba) {
    out_rgba.clear();
    if (win_w == 0u || win_h == 0u) {
        return false;
    }
    const std::size_t pixels = static_cast<std::size_t>(win_w) * static_cast<std::size_t>(win_h);
    if (pixels / static_cast<std::size_t>(win_w) != static_cast<std::size_t>(win_h) ||
        pixels > (std::numeric_limits<std::size_t>::max() / 4u)) {
        return false;
    }
    glFinish();
    while (glGetError() != GL_NO_ERROR) {
    }
    GLint draw_buf = GL_NONE;
    glGetIntegerv(GL_DRAW_BUFFER, &draw_buf);
    const GLenum read_target = (draw_buf == GL_FRONT || draw_buf == GL_BACK)
        ? static_cast<GLenum>(draw_buf)
        : GL_BACK;

    std::vector<uint8_t> bottom_up(pixels * 4u);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(read_target);
    if (glGetError() != GL_NO_ERROR) {
        return false;
    }
    glReadPixels(
        0, 0,
        static_cast<GLsizei>(win_w),
        static_cast<GLsizei>(win_h),
        GL_RGBA,
        GL_UNSIGNED_BYTE,
        bottom_up.data());
    if (glGetError() != GL_NO_ERROR) {
        return false;
    }

    out_rgba.resize(bottom_up.size());
    const std::size_t row_bytes = static_cast<std::size_t>(win_w) * 4u;
    for (uint32_t y = 0u; y < win_h; ++y) {
        const std::size_t src_row = static_cast<std::size_t>(win_h - 1u - y) * row_bytes;
        const std::size_t dst_row = static_cast<std::size_t>(y) * row_bytes;
        std::memcpy(out_rgba.data() + dst_row, bottom_up.data() + src_row, row_bytes);
    }
    return true;
}

} // namespace vzlab::bench::d3d
