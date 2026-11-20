#include "bench/3d/gl_renderer.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/gl3_procs.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/silkscreen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace vzlab::bench::d3d {
namespace {

static_assert(std::is_standard_layout_v<Vertex>, "Vertex must be standard-layout for offsetof");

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

uniform int u_draw_mode; // 0=BoardTop, 1=DeskPlane, 2=Parts, 3=OledGlass
uniform vec3 u_camera_pos;
uniform sampler2D u_albedo_ao;
uniform sampler2D u_mat_norm;
uniform sampler2D u_oled_tex;
uniform vec3 u_led_pos[12];
uniform vec4 u_led_color_int[12];
uniform vec3 u_oled_center;
uniform vec3 u_oled_spill_color;
uniform uint u_hover_part_id;
uniform uint u_selected_part_id;

out vec4 frag_color;

vec3 eval_studio_env(vec3 dir, float rough) {
    vec3 sky = vec3(0.22, 0.27, 0.34);
    vec3 gnd = vec3(0.035, 0.042, 0.052);
    vec3 env = mix(gnd, sky, smoothstep(-0.25, 0.78, dir.y));

    vec3 sb1 = normalize(vec3(-0.32, 0.86, 0.39));
    float s1 = pow(max(dot(dir, sb1), 0.0), mix(52.0, 4.0, rough));
    env += vec3(1.55, 1.50, 1.44) * s1 * mix(0.95, 0.24, rough);

    vec3 sb2 = normalize(vec3(0.54, 0.72, -0.43));
    float s2 = pow(max(dot(dir, sb2), 0.0), mix(36.0, 3.0, rough));
    env += vec3(0.82, 1.02, 1.32) * s2 * mix(0.85, 0.20, rough);
    return env;
}

vec3 aces_tonemap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 eval_directional_pbr(vec3 N, vec3 V, vec3 L, vec3 light_col, vec3 albedo, float rough, float metallic, vec3 F0) {
    float ndl = max(dot(N, L), 0.0);
    if (ndl <= 0.0) {
        return vec3(0.0);
    }
    vec3 H = normalize(L + V);
    float ndh = max(dot(N, H), 0.0);
    float hdv = max(dot(H, V), 0.0);

    vec3 F = F0 + (1.0 - F0) * pow(1.0 - hdv, 5.0);
    vec3 kD = (1.0 - F) * (1.0 - metallic);

    float shininess = exp2(10.0 * (1.0 - rough) + 1.0);
    float spec_norm = (shininess + 8.0) / 25.13274123;
    float spec = spec_norm * pow(ndh, shininess) * 0.18;

    return (kD * albedo / 3.14159265 + F * spec) * light_col * ndl;
}

void main() {
    vec3 V = normalize(u_camera_pos - v_world_pos);
    vec3 N = normalize(v_world_norm);
    vec3 base_albedo = pow(max(v_color, vec3(0.0)), vec3(2.2));
    float rough = clamp(v_roughness, 0.04, 0.98);
    float metallic = clamp(v_metallic, 0.0, 1.0);
    float ao = 1.0;

    if (u_draw_mode == 0) {
        vec4 alb_ao = texture(u_albedo_ao, v_uv);
        vec4 mat_n = texture(u_mat_norm, v_uv);
        base_albedo = alb_ao.rgb; // GL_SRGB8_ALPHA8 already decoded to linear
        ao = alb_ao.a;
        rough = clamp(mat_n.r, 0.04, 0.98);
        metallic = clamp(mat_n.g, 0.0, 1.0);
        vec2 nxz = mat_n.ba * 2.0 - 1.0;
        float ny = sqrt(max(0.0, 1.0 - dot(nxz, nxz)));
        N = normalize(vec3(nxz.x, ny, nxz.y));
    } else if (u_draw_mode == 1) {
        // Dark matte studio desk plane with rounded-rect SDF shadow + radial vignette
        base_albedo = vec3(0.016, 0.020, 0.028);
        rough = 0.86;
        metallic = 0.03;

        vec2 p = abs(v_world_pos.xz) - (vec2(80.0, 67.3) - vec2(3.0));
        float sdf = length(max(p, 0.0)) + min(max(p.x, p.y), 0.0) - 3.0;
        float penumbra = smoothstep(-2.0, 15.0, sdf);
        float contact = smoothstep(-0.5, 3.5, sdf);
        ao = mix(0.24, 1.0, penumbra) * mix(0.62, 1.0, contact);

        float r_desk = length(v_world_pos.xz / vec2(210.0, 170.0));
        float vignette = clamp(1.0 - 0.58 * r_desk * r_desk, 0.20, 1.0);
        base_albedo *= vignette;
    } else if (u_draw_mode == 3) {
        // DISP1 128x32 OLED glass with GL_NEAREST phosphor sample + glass Fresnel
        float px = texture(u_oled_tex, v_uv).r;
        float NdotV = max(dot(N, V), 0.001);
        vec3 R = reflect(-V, N);
        float fresnel = 0.04 + 0.96 * pow(1.0 - NdotV, 5.0);
        vec3 env_refl = eval_studio_env(R, 0.08) * fresnel;
        vec3 glass_base = vec3(0.006, 0.010, 0.014);
        vec3 pixel_emit = vec3(0.14, 0.88, 1.0) * (px * 2.35);
        vec3 col = glass_base + env_refl * 0.65 + pixel_emit;
        if (v_part_id != 0u && v_part_id == u_selected_part_id) {
            col += vec3(0.06, 0.28, 0.22);
        } else if (v_part_id != 0u && v_part_id == u_hover_part_id) {
            col += vec3(0.05, 0.16, 0.24);
        }
        frag_color = vec4(aces_tonemap(col), 1.0);
        return;
    }

    float NdotV = max(dot(N, V), 0.001);
    vec3 R = reflect(-V, N);
    vec3 F0 = mix(vec3(0.04), base_albedo, metallic);
    vec3 F_env = F0 + (max(vec3(1.0 - rough), F0) - F0) * pow(1.0 - NdotV, 5.0);
    vec3 kD_env = (1.0 - F_env) * (1.0 - metallic);

    // Analytic Studio RoomEnvironment IBL
    vec3 sky_amb = vec3(0.24, 0.28, 0.35);
    vec3 gnd_amb = vec3(0.045, 0.052, 0.065);
    vec3 hemi = mix(gnd_amb, sky_amb, N.y * 0.5 + 0.5);
    vec3 spec_env = eval_studio_env(R, rough);

    vec3 color = (kD_env * base_albedo * hemi + F_env * spec_env * 0.52) * ao;

    // Key & fill lights
    vec3 L1 = normalize(vec3(-0.45, 0.82, 0.35));
    vec3 C1 = vec3(2.20, 2.12, 2.00);
    vec3 L2 = normalize(vec3(0.65, 0.52, -0.55));
    vec3 C2 = vec3(0.62, 0.78, 1.02);
    color += eval_directional_pbr(N, V, L1, C1, base_albedo, rough, metallic, F0) * mix(0.45, 1.0, ao);
    color += eval_directional_pbr(N, V, L2, C2, base_albedo, rough, metallic, F0) * mix(0.55, 1.0, ao);

    // 12 Analytic local LED point lights (inverse-square falloff, ~16 mm cutoff)
    vec3 kD_local = (1.0 - F0) * (1.0 - metallic);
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
        color += kD_local * base_albedo * u_led_color_int[i].rgb * (lint * 4.8 * ndl * atten);
    }

    // DISP1 OLED rectangular area spill onto surrounding silkscreen & switch housings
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
            color += kD_local * base_albedo * u_oled_spill_color * (3.2 * ndl * atten);
        }
    }

    // Subtle hover / selection highlight
    if (v_part_id != 0u) {
        float rim = pow(1.0 - NdotV, 2.0);
        if (v_part_id == u_selected_part_id) {
            color += vec3(0.08, 0.38, 0.26) * (0.35 + 0.65 * rim);
        } else if (v_part_id == u_hover_part_id) {
            color += vec3(0.07, 0.24, 0.36) * (0.28 + 0.72 * rim);
        }
    }

    frag_color = vec4(aces_tonemap(color), 1.0);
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
uniform int u_ring_mode; // 0=LED core+halo, 1=X/Z/fault halo ring, 2=pin selection ring

out vec4 frag_color;

void main() {
    float r = length(v_quad_uv);
    if (r > 1.0) {
        discard;
    }
    vec3 emit = vec3(0.0);
    if (u_ring_mode == 0) {
        float core = exp(-r * r * 18.0);
        float halo = 0.32 * exp(-r * r * 4.2);
        emit = u_glow_color * (u_intensity * (core * 2.2 + halo));
    } else if (u_ring_mode == 1) {
        float ring = smoothstep(0.14, 0.03, abs(r - 0.72));
        emit = u_glow_color * (ring * 1.45);
    } else {
        float ring = smoothstep(0.16, 0.03, abs(r - 0.68));
        emit = u_glow_color * (ring * 1.25);
    }
    frag_color = vec4(emit, 1.0);
}
)GLSL";

constexpr const char* kResolveVertSrc = R"GLSL(#version 330 core
layout(location = 0) in vec2 a_quad;
out vec2 v_uv;
void main() {
    v_uv = a_quad * 0.5 + 0.5;
    gl_Position = vec4(a_quad, 0.0, 1.0);
}
)GLSL";

constexpr const char* kResolveFragSrc = R"GLSL(#version 330 core
in vec2 v_uv;
uniform sampler2D u_scene_tex;
uniform vec2 u_inv_tex_size;
uniform int u_enable_fxaa;
out vec4 frag_color;

vec3 linear_to_srgb(vec3 c) {
    vec3 clamped = clamp(c, 0.0, 1.0);
    vec3 lo = clamped * 12.92;
    vec3 hi = 1.055 * pow(clamped, vec3(1.0 / 2.4)) - 0.055;
    return mix(lo, hi, step(vec3(0.0031308), clamped));
}

float luma_perceptual(vec3 linear_col) {
    return dot(sqrt(max(linear_col, vec3(0.0))), vec3(0.299, 0.587, 0.114));
}

void main() {
    vec3 rgbM = texture(u_scene_tex, v_uv).rgb;
    if (u_enable_fxaa == 0) {
        frag_color = vec4(linear_to_srgb(rgbM), 1.0);
        return;
    }

    vec3 rgbNW = texture(u_scene_tex, v_uv + vec2(-1.0, -1.0) * u_inv_tex_size).rgb;
    vec3 rgbNE = texture(u_scene_tex, v_uv + vec2( 1.0, -1.0) * u_inv_tex_size).rgb;
    vec3 rgbSW = texture(u_scene_tex, v_uv + vec2(-1.0,  1.0) * u_inv_tex_size).rgb;
    vec3 rgbSE = texture(u_scene_tex, v_uv + vec2( 1.0,  1.0) * u_inv_tex_size).rgb;

    float lumaNW = luma_perceptual(rgbNW);
    float lumaNE = luma_perceptual(rgbNE);
    float lumaSW = luma_perceptual(rgbSW);
    float lumaSE = luma_perceptual(rgbSE);
    float lumaM  = luma_perceptual(rgbM);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float range = lumaMax - lumaMin;

    if (range < max(0.0312, lumaMax * 0.125)) {
        frag_color = vec4(linear_to_srgb(rgbM), 1.0);
        return;
    }

    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * (1.0 / 8.0)), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-6.0), vec2(6.0)) * u_inv_tex_size;

    vec3 rgbA = 0.5 * (
        texture(u_scene_tex, v_uv + dir * (1.0 / 3.0 - 0.5)).rgb +
        texture(u_scene_tex, v_uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        texture(u_scene_tex, v_uv + dir * -0.5).rgb +
        texture(u_scene_tex, v_uv + dir *  0.5).rgb);

    float lumaB = luma_perceptual(rgbB);
    vec3 out_linear = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
    frag_color = vec4(linear_to_srgb(out_linear), 1.0);
}
)GLSL";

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
    const GLuint vs = compile_shader(gl, GL_VERTEX_SHADER, vs_src);
    const GLuint fs = compile_shader(gl, GL_FRAGMENT_SHADER, fs_src);
    const GLuint prog = gl.CreateProgram();
    if (prog == 0u) {
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        throw std::runtime_error("glCreateProgram failed");
    }
    gl.AttachShader(prog, vs);
    gl.AttachShader(prog, fs);
    gl.LinkProgram(prog);
    gl.DeleteShader(vs);
    gl.DeleteShader(fs);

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

} // namespace

struct GlRenderer::Impl {
    explicit Impl(bool force_sw)
        : force_software(force_sw) {
        for (const auto& part : kBoardParts) {
            if (part.emissive_index >= 0 && part.emissive_index < 12) {
                led_positions[static_cast<std::size_t>(part.emissive_index)] = {
                    part.center_mm.x,
                    part.center_mm.y + part.size_mm.y * 0.5f + 0.55f,
                    part.center_mm.z,
                };
            }
        }
        if (const PartSpec* oled = find_part_by_name("DISP1")) {
            oled_center = {oled->center_mm.x, kBoardThicknessMm + 4.55f, oled->center_mm.z};
        }
        oled_bytes.fill(0u);
    }

    ~Impl() {
        join_bake_thread();
        if (initialized && SDL_GL_GetCurrentContext() != nullptr) {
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
        if (!initialized) {
            return;
        }
        release_fbo();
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
        if (mesh_ebo != 0u) {
            gl.DeleteBuffers(1, &mesh_ebo);
            mesh_ebo = 0u;
        }
        if (mesh_vbo != 0u) {
            gl.DeleteBuffers(1, &mesh_vbo);
            mesh_vbo = 0u;
        }
        if (mesh_vao != 0u) {
            gl.DeleteVertexArrays(1, &mesh_vao);
            mesh_vao = 0u;
        }
        if (quad_vbo != 0u) {
            gl.DeleteBuffers(1, &quad_vbo);
            quad_vbo = 0u;
        }
        if (quad_vao != 0u) {
            gl.DeleteVertexArrays(1, &quad_vao);
            quad_vao = 0u;
        }
        if (scene_prog != 0u) {
            gl.DeleteProgram(scene_prog);
            scene_prog = 0u;
        }
        if (billboard_prog != 0u) {
            gl.DeleteProgram(billboard_prog);
            billboard_prog = 0u;
        }
        if (resolve_prog != 0u) {
            gl.DeleteProgram(resolve_prog);
            resolve_prog = 0u;
        }
        initialized = false;
    }

    void release_fbo() {
        if (msaa_fbo != 0u) {
            gl.DeleteFramebuffers(1, &msaa_fbo);
            msaa_fbo = 0u;
        }
        if (msaa_color_rbo != 0u) {
            gl.DeleteRenderbuffers(1, &msaa_color_rbo);
            msaa_color_rbo = 0u;
        }
        if (msaa_depth_rbo != 0u) {
            gl.DeleteRenderbuffers(1, &msaa_depth_rbo);
            msaa_depth_rbo = 0u;
        }
        if (scene_fbo != 0u) {
            gl.DeleteFramebuffers(1, &scene_fbo);
            scene_fbo = 0u;
        }
        if (scene_tex != 0u) {
            glDeleteTextures(1, &scene_tex);
            scene_tex = 0u;
        }
        if (scene_depth_rbo != 0u) {
            gl.DeleteRenderbuffers(1, &scene_depth_rbo);
            scene_depth_rbo = 0u;
        }
        if (resolve_fbo != 0u) {
            gl.DeleteFramebuffers(1, &resolve_fbo);
            resolve_fbo = 0u;
        }
        if (resolve_tex != 0u) {
            glDeleteTextures(1, &resolve_tex);
            resolve_tex = 0u;
        }
        fbo_w = 0u;
        fbo_h = 0u;
    }

    bool ensure_fbo(uint32_t w, uint32_t h, QualityTier tier) {
        const uint32_t cw = std::max(1u, w);
        const uint32_t ch = std::max(1u, h);
        bool want_msaa = (tier == QualityTier::Gpu) && (max_samples >= 2) && !msaa_disabled;
        if (resolve_fbo != 0u && fbo_w == cw && fbo_h == ch && fbo_msaa == want_msaa) {
            return false;
        }
        release_fbo();

        // 1. Resolve texture & FBO (sRGB-encoded GL_RGBA8 ready for ImGui & readback)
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
            throw std::runtime_error("Resolve framebuffer incomplete");
        }

        // 2. Scene SRGB8_ALPHA8 texture + FBO (receives GL_FRAMEBUFFER_SRGB output or MSAA blit)
        glGenTextures(1, &scene_tex);
        glBindTexture(GL_TEXTURE_2D, scene_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8,
            static_cast<GLsizei>(cw), static_cast<GLsizei>(ch),
            0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        gl.GenFramebuffers(1, &scene_fbo);
        gl.BindFramebuffer(GL_FRAMEBUFFER, scene_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_tex, 0);
        if (!want_msaa) {
            gl.GenRenderbuffers(1, &scene_depth_rbo);
            gl.BindRenderbuffer(GL_RENDERBUFFER, scene_depth_rbo);
            gl.RenderbufferStorage(
                GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, scene_depth_rbo);
        }
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
            release_fbo();
            throw std::runtime_error("Scene framebuffer incomplete");
        }

        // 3. Optional 4x MSAA FBO for GPU tier (fall back cleanly to single-sample FXAA if incomplete)
        if (want_msaa) {
            const GLsizei samples = static_cast<GLsizei>(std::min(4, max_samples));
            gl.GenRenderbuffers(1, &msaa_color_rbo);
            gl.BindRenderbuffer(GL_RENDERBUFFER, msaa_color_rbo);
            gl.RenderbufferStorageMultisample(
                GL_RENDERBUFFER, samples, GL_SRGB8_ALPHA8,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));

            gl.GenRenderbuffers(1, &msaa_depth_rbo);
            gl.BindRenderbuffer(GL_RENDERBUFFER, msaa_depth_rbo);
            gl.RenderbufferStorageMultisample(
                GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24,
                static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));

            gl.GenFramebuffers(1, &msaa_fbo);
            gl.BindFramebuffer(GL_FRAMEBUFFER, msaa_fbo);
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa_color_rbo);
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msaa_depth_rbo);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                gl.DeleteFramebuffers(1, &msaa_fbo);
                msaa_fbo = 0u;
                gl.DeleteRenderbuffers(1, &msaa_color_rbo);
                msaa_color_rbo = 0u;
                gl.DeleteRenderbuffers(1, &msaa_depth_rbo);
                msaa_depth_rbo = 0u;

                msaa_disabled = true;
                want_msaa = false;

                gl.BindFramebuffer(GL_FRAMEBUFFER, scene_fbo);
                gl.GenRenderbuffers(1, &scene_depth_rbo);
                gl.BindRenderbuffer(GL_RENDERBUFFER, scene_depth_rbo);
                gl.RenderbufferStorage(
                    GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                    static_cast<GLsizei>(cw), static_cast<GLsizei>(ch));
                gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, scene_depth_rbo);
                if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
                    release_fbo();
                    throw std::runtime_error("Scene framebuffer incomplete after MSAA fallback");
                }
            }
        }

        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        fbo_w = cw;
        fbo_h = ch;
        fbo_msaa = want_msaa;
        stats.fbo_w = cw;
        stats.fbo_h = ch;
        return true;
    }

    void upload_pcb_textures(const PcbTextureSet& tex, bool is_final_bake) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        glBindTexture(GL_TEXTURE_2D, albedo_ao_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8,
            static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height),
            0, GL_RGBA, GL_UNSIGNED_BYTE, tex.albedo_ao_rgba.data());
        gl.GenerateMipmap(GL_TEXTURE_2D);

        glBindTexture(GL_TEXTURE_2D, mat_norm_tex);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_RGBA8,
            static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height),
            0, GL_RGBA, GL_UNSIGNED_BYTE, tex.material_normal_rgba.data());
        gl.GenerateMipmap(GL_TEXTURE_2D);

        glBindTexture(GL_TEXTURE_2D, 0);
        stats.pcb_tex_res = tex.width;
        if (is_final_bake) {
            stats.pcb_baked = true;
        }
    }

    bool poll_and_upload_bake() {
        std::optional<PcbTextureSet> ready;
        {
            std::lock_guard<std::mutex> lock(bake_mutex);
            if (pending_bake.has_value()) {
                ready = std::move(pending_bake);
                pending_bake.reset();
            }
        }
        if (ready.has_value()) {
            upload_pcb_textures(*ready, true);
            return true;
        }
        return false;
    }

    bool force_software{false};
    bool initialized{false};
    Gl3Procs gl{};
    std::string renderer_name{};
    QualityTier detected_tier{QualityTier::Gpu};
    std::optional<QualityTier> tier_override{};
    GLint max_samples{0};

    GLuint scene_prog{0u};
    GLuint billboard_prog{0u};
    GLuint resolve_prog{0u};

    // Scene program uniform locations
    GLint u_model{-1};
    GLint u_view_proj{-1};
    GLint u_draw_mode{-1};
    GLint u_camera_pos{-1};
    GLint u_albedo_ao{-1};
    GLint u_mat_norm{-1};
    GLint u_oled_tex{-1};
    GLint u_led_pos{-1};
    GLint u_led_color_int{-1};
    GLint u_oled_center{-1};
    GLint u_oled_spill_color{-1};
    GLint u_hover_part_id{-1};
    GLint u_selected_part_id{-1};

    // Billboard program uniform locations
    GLint bb_view_proj{-1};
    GLint bb_center{-1};
    GLint bb_cam_right{-1};
    GLint bb_cam_up{-1};
    GLint bb_radius{-1};
    GLint bb_glow_color{-1};
    GLint bb_intensity{-1};
    GLint bb_ring_mode{-1};

    // Resolve/FXAA uniform locations
    GLint res_scene_tex{-1};
    GLint res_inv_tex_size{-1};
    GLint res_enable_fxaa{-1};

    GLuint mesh_vao{0u};
    GLuint mesh_vbo{0u};
    GLuint mesh_ebo{0u};
    std::vector<DrawRange> ranges{};

    GLuint quad_vao{0u};
    GLuint quad_vbo{0u};

    GLuint albedo_ao_tex{0u};
    GLuint mat_norm_tex{0u};
    GLuint oled_tex{0u};

    GLuint msaa_fbo{0u};
    GLuint msaa_color_rbo{0u};
    GLuint msaa_depth_rbo{0u};
    GLuint scene_fbo{0u};
    GLuint scene_tex{0u};
    GLuint scene_depth_rbo{0u};
    GLuint resolve_fbo{0u};
    GLuint resolve_tex{0u};

    uint32_t fbo_w{0u};
    uint32_t fbo_h{0u};
    bool fbo_msaa{false};
    bool msaa_disabled{false};

    std::array<Vec3, 12> led_positions{};
    Vec3 oled_center{};
    Vec3 oled_spill_color{};
    std::array<uint8_t, 128u * 32u> oled_bytes{};
    bool oled_dirty{true};
    bool pending_redraw{true};

    std::mutex bake_mutex{};
    std::optional<PcbTextureSet> pending_bake{};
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
    impl_->gl.load();

    const GLubyte* raw_renderer = glGetString(GL_RENDERER);
    impl_->renderer_name = (raw_renderer != nullptr)
        ? reinterpret_cast<const char*>(raw_renderer)
        : "Unknown GL Renderer";

    impl_->detected_tier = select_tier(impl_->renderer_name, impl_->force_software);
    impl_->stats.tier = impl_->tier_override.value_or(impl_->detected_tier);

    glGetIntegerv(GL_MAX_SAMPLES, &impl_->max_samples);

    GLint max_tex_size = 2048;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex_size);

    impl_->scene_prog = link_program(impl_->gl, kSceneVertSrc, kSceneFragSrc);
    impl_->billboard_prog = link_program(impl_->gl, kBillboardVertSrc, kBillboardFragSrc);
    impl_->resolve_prog = link_program(impl_->gl, kResolveVertSrc, kResolveFragSrc);

    const auto& gl = impl_->gl;
    impl_->u_model = gl.GetUniformLocation(impl_->scene_prog, "u_model");
    impl_->u_view_proj = gl.GetUniformLocation(impl_->scene_prog, "u_view_proj");
    impl_->u_draw_mode = gl.GetUniformLocation(impl_->scene_prog, "u_draw_mode");
    impl_->u_camera_pos = gl.GetUniformLocation(impl_->scene_prog, "u_camera_pos");
    impl_->u_albedo_ao = gl.GetUniformLocation(impl_->scene_prog, "u_albedo_ao");
    impl_->u_mat_norm = gl.GetUniformLocation(impl_->scene_prog, "u_mat_norm");
    impl_->u_oled_tex = gl.GetUniformLocation(impl_->scene_prog, "u_oled_tex");
    impl_->u_led_pos = gl.GetUniformLocation(impl_->scene_prog, "u_led_pos");
    impl_->u_led_color_int = gl.GetUniformLocation(impl_->scene_prog, "u_led_color_int");
    impl_->u_oled_center = gl.GetUniformLocation(impl_->scene_prog, "u_oled_center");
    impl_->u_oled_spill_color = gl.GetUniformLocation(impl_->scene_prog, "u_oled_spill_color");
    impl_->u_hover_part_id = gl.GetUniformLocation(impl_->scene_prog, "u_hover_part_id");
    impl_->u_selected_part_id = gl.GetUniformLocation(impl_->scene_prog, "u_selected_part_id");

    impl_->bb_view_proj = gl.GetUniformLocation(impl_->billboard_prog, "u_view_proj");
    impl_->bb_center = gl.GetUniformLocation(impl_->billboard_prog, "u_center");
    impl_->bb_cam_right = gl.GetUniformLocation(impl_->billboard_prog, "u_cam_right");
    impl_->bb_cam_up = gl.GetUniformLocation(impl_->billboard_prog, "u_cam_up");
    impl_->bb_radius = gl.GetUniformLocation(impl_->billboard_prog, "u_radius");
    impl_->bb_glow_color = gl.GetUniformLocation(impl_->billboard_prog, "u_glow_color");
    impl_->bb_intensity = gl.GetUniformLocation(impl_->billboard_prog, "u_intensity");
    impl_->bb_ring_mode = gl.GetUniformLocation(impl_->billboard_prog, "u_ring_mode");

    impl_->res_scene_tex = gl.GetUniformLocation(impl_->resolve_prog, "u_scene_tex");
    impl_->res_inv_tex_size = gl.GetUniformLocation(impl_->resolve_prog, "u_inv_tex_size");
    impl_->res_enable_fxaa = gl.GetUniformLocation(impl_->resolve_prog, "u_enable_fxaa");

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

    // OLED 128x32 GL_R8 GL_NEAREST texture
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
    glBindTexture(GL_TEXTURE_2D, 0);

    impl_->initialized = true;
    impl_->pending_redraw = true;
    impl_->oled_dirty = true;

    const uint32_t desired_res = (impl_->stats.tier == QualityTier::Gpu) ? 4096u : 2048u;
    const uint32_t clamped_res = std::min(desired_res, static_cast<uint32_t>(std::max(max_tex_size, 256)));
    impl_->bake_thread = std::thread([impl = impl_.get(), clamped_res]() {
        try {
            PcbTextureSet baked = load_or_bake_pcb_textures(clamped_res);
            std::lock_guard<std::mutex> lock(impl->bake_mutex);
            impl->pending_bake = std::move(baked);
        } catch (...) {
            // Retain 256^2 fallback texture if disk cache or bake fails unexpectedly
        }
    });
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

void GlRenderer::set_tier_override(std::optional<QualityTier> override_tier) {
    impl_->tier_override = override_tier;
    const QualityTier next_tier = override_tier.value_or(impl_->detected_tier);
    if (next_tier != impl_->stats.tier) {
        impl_->stats.tier = next_tier;
        impl_->pending_redraw = true;
    }
}

void GlRenderer::render(const SceneFrame& frame, uint32_t vp_w, uint32_t vp_h) {
    if (!impl_->initialized) {
        return;
    }

    const QualityTier active_tier = impl_->tier_override.value_or(impl_->detected_tier);
    impl_->stats.tier = active_tier;

    const bool fbo_resized = impl_->ensure_fbo(vp_w, vp_h, active_tier);
    const bool bake_uploaded = impl_->poll_and_upload_bake();

    const bool should_draw =
        frame.needs_redraw ||
        fbo_resized ||
        impl_->oled_dirty ||
        bake_uploaded ||
        impl_->pending_redraw;

    if (!should_draw) {
        return;
    }

    const auto& gl = impl_->gl;
    if (impl_->oled_dirty) {
        glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(
            GL_TEXTURE_2D, 0, 0, 0, 128, 32,
            GL_RED, GL_UNSIGNED_BYTE, impl_->oled_bytes.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        impl_->oled_dirty = false;
    }

    const GLuint target_fbo = impl_->fbo_msaa ? impl_->msaa_fbo : impl_->scene_fbo;
    gl.BindFramebuffer(GL_FRAMEBUFFER, target_fbo);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_FRAMEBUFFER_SRGB);

    glClearColor(0.014f, 0.018f, 0.024f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    gl.UseProgram(impl_->scene_prog);
    gl.UniformMatrix4fv(impl_->u_view_proj, 1, GL_FALSE, frame.view_proj.m.data());
    gl.Uniform3f(impl_->u_camera_pos, frame.camera_pos.x, frame.camera_pos.y, frame.camera_pos.z);

    // Bind textures
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, impl_->albedo_ao_tex);
    gl.Uniform1i(impl_->u_albedo_ao, 0);

    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, impl_->mat_norm_tex);
    gl.Uniform1i(impl_->u_mat_norm, 1);

    gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, impl_->oled_tex);
    gl.Uniform1i(impl_->u_oled_tex, 2);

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

    const uint32_t hover_id =
        (frame.hovered && frame.hovered->kind == PickHit::Kind::Part) ? frame.hovered->id : 0xFFFFFFFFu;
    const uint32_t selected_id =
        (frame.selected && frame.selected->kind == PickHit::Kind::Part) ? frame.selected->id : 0xFFFFFFFFu;
    gl.Uniform1ui(impl_->u_hover_part_id, hover_id);
    gl.Uniform1ui(impl_->u_selected_part_id, selected_id);

    const Mat4 identity = Mat4::identity();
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
            gl.UniformMatrix4fv(impl_->u_model, 1, GL_FALSE, identity.m.data());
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
        }
    }

    // Additive emissive LED billboards & X/Z/fault/PmodPin indicator rings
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
        const Vec3& pos = impl_->led_positions[i];
        if (l.intensity > 0.01f) {
            const Vec3 lin = srgb_u8_to_linear(l.r, l.g, l.b);
            gl.Uniform3f(impl_->bb_center, pos.x, pos.y, pos.z);
            gl.Uniform1f(impl_->bb_radius, 4.2f);
            gl.Uniform3f(impl_->bb_glow_color, lin.x, lin.y, lin.z);
            gl.Uniform1f(impl_->bb_intensity, l.intensity);
            gl.Uniform1i(impl_->bb_ring_mode, 0);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        if (l.unknown_x || l.high_z || l.fault) {
            Vec3 ring_col{1.0f, 0.55f, 0.04f}; // Amber X
            if (l.fault) {
                ring_col = {1.0f, 0.12f, 0.10f}; // Red fault
            } else if (l.high_z) {
                ring_col = {0.22f, 0.55f, 1.0f}; // Blue Z
            }
            gl.Uniform3f(impl_->bb_center, pos.x, pos.y + 0.15f, pos.z);
            gl.Uniform1f(impl_->bb_radius, 5.2f);
            gl.Uniform3f(impl_->bb_glow_color, ring_col.x, ring_col.y, ring_col.z);
            gl.Uniform1f(impl_->bb_intensity, 1.0f);
            gl.Uniform1i(impl_->bb_ring_mode, 1);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
    }

    auto draw_pin_highlight = [&](const std::optional<PickHit>& hit, const Vec3& col) {
        if (!hit || hit->kind != PickHit::Kind::PmodPin) {
            return;
        }
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == hit->id) {
                gl.Uniform3f(impl_->bb_center, pin.pin_tip_mm.x, pin.pin_tip_mm.y, pin.pin_tip_mm.z);
                gl.Uniform1f(impl_->bb_radius, 2.2f);
                gl.Uniform3f(impl_->bb_glow_color, col.x, col.y, col.z);
                gl.Uniform1f(impl_->bb_intensity, 1.0f);
                gl.Uniform1i(impl_->bb_ring_mode, 2);
                glDrawArrays(GL_TRIANGLES, 0, 6);
                break;
            }
        }
    };
    draw_pin_highlight(frame.hovered, {0.15f, 0.72f, 0.95f});
    draw_pin_highlight(frame.selected, {0.15f, 0.95f, 0.45f});

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // Resolve MSAA (GPU tier) to scene_fbo, then encode/FXAA to resolve_fbo
    if (impl_->fbo_msaa) {
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, impl_->msaa_fbo);
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, impl_->scene_fbo);
        gl.BlitFramebuffer(
            0, 0, static_cast<GLint>(impl_->fbo_w), static_cast<GLint>(impl_->fbo_h),
            0, 0, static_cast<GLint>(impl_->fbo_w), static_cast<GLint>(impl_->fbo_h),
            GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    // Fullscreen resolve/FXAA pass into sRGB-ready GL_RGBA8 resolve_tex
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->resolve_fbo);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fbo_w), static_cast<GLsizei>(impl_->fbo_h));

    gl.UseProgram(impl_->resolve_prog);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, impl_->scene_tex);
    gl.Uniform1i(impl_->res_scene_tex, 0);
    gl.Uniform2f(
        impl_->res_inv_tex_size,
        1.0f / static_cast<float>(impl_->fbo_w),
        1.0f / static_cast<float>(impl_->fbo_h));
    gl.Uniform1i(impl_->res_enable_fxaa, impl_->fbo_msaa ? 0 : 1);

    gl.BindVertexArray(impl_->quad_vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    // Restore clean default GL state for ImGui_ImplOpenGL3_RenderDrawData
    gl.BindVertexArray(0);
    gl.UseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    impl_->pending_redraw = false;
    ++impl_->stats.redraws;
}

uint32_t GlRenderer::color_texture_id() const noexcept {
    return impl_->resolve_tex;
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

void GlRenderer::clear_default_framebuffer(uint32_t win_w, uint32_t win_h) noexcept {
    glViewport(0, 0, static_cast<GLsizei>(std::max(1u, win_w)), static_cast<GLsizei>(std::max(1u, win_h)));
    glClearColor(0.055f, 0.071f, 0.090f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

} // namespace vzlab::bench::d3d
