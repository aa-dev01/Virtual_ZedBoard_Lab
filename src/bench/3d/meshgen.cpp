#include "bench/3d/meshgen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vzlab::bench::d3d {
namespace detail {

Vec3 MeshBuilder::transform_local(const Vec3& p, const Vec3& center, float yaw_deg) noexcept {
    if (yaw_deg == 0.0f) return center + p;
    const float rad = yaw_deg * kDegToRad;
    const float c = std::cos(rad), s = std::sin(rad);
    return {center.x + p.x * c + p.z * s, center.y + p.y, center.z - p.x * s + p.z * c};
}

Vec3 MeshBuilder::rotate_local_dir(const Vec3& d, float yaw_deg) noexcept {
    if (yaw_deg == 0.0f) return d;
    const float rad = yaw_deg * kDegToRad;
    const float c = std::cos(rad), s = std::sin(rad);
    return {d.x * c + d.z * s, d.y, -d.x * s + d.z * c};
}

void MeshBuilder::append_oriented_tri(
    const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& n,
    const Vec2& uv0, const Vec2& uv1, const Vec2& uv2,
    const Vec3& color, float roughness, float metallic, uint32_t part_id) {
    const Vec3 un = normalized(n);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const bool flip = dot(cross(p1 - p0, p2 - p0), un) < 0.0f;
    mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
    mesh.vertices.push_back({flip ? p2 : p1, un, flip ? uv2 : uv1, color, roughness, metallic, part_id});
    mesh.vertices.push_back({flip ? p1 : p2, un, flip ? uv1 : uv2, color, roughness, metallic, part_id});
    mesh.indices.push_back(base + 0u);
    mesh.indices.push_back(base + 1u);
    mesh.indices.push_back(base + 2u);
}

void MeshBuilder::append_quad(
    const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& n,
    const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
    const Vec3& color, float roughness, float metallic, uint32_t part_id) {
    const Vec3 un = normalized(n);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    if (dot(cross(p1 - p0, p2 - p0), un) < 0.0f) {
        mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p3, un, uv3, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p2, un, uv2, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p1, un, uv1, color, roughness, metallic, part_id});
    } else {
        mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p1, un, uv1, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p2, un, uv2, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p3, un, uv3, color, roughness, metallic, part_id});
    }
    mesh.indices.insert(mesh.indices.end(), {base, base + 1u, base + 2u, base, base + 2u, base + 3u});
}

void MeshBuilder::append_box(
    const Vec3& center, const Vec3& size, float yaw_deg,
    const Vec3& color, float roughness, float metallic, uint32_t part_id) {
    const float hx = size.x * 0.5f, hy = size.y * 0.5f, hz = size.z * 0.5f;
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, center, yaw_deg); };
    auto dir = [&](float x, float y, float z) { return rotate_local_dir({x, y, z}, yaw_deg); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    append_quad(pt(-hx, hy, -hz), pt(-hx, hy, hz), pt(hx, hy, hz), pt(hx, hy, -hz), dir(0, 1, 0), u00, u01, u11, u10, color, roughness, metallic, part_id);
    append_quad(pt(-hx, -hy, hz), pt(-hx, -hy, -hz), pt(hx, -hy, -hz), pt(hx, -hy, hz), dir(0, -1, 0), u00, u01, u11, u10, color, roughness, metallic, part_id);
    append_quad(pt(hx, hy, hz), pt(hx, -hy, hz), pt(hx, -hy, -hz), pt(hx, hy, -hz), dir(1, 0, 0), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(-hx, hy, -hz), pt(-hx, -hy, -hz), pt(-hx, -hy, hz), pt(-hx, hy, hz), dir(-1, 0, 0), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(-hx, hy, hz), pt(-hx, -hy, hz), pt(hx, -hy, hz), pt(hx, hy, hz), dir(0, 0, 1), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(hx, hy, -hz), pt(hx, -hy, -hz), pt(-hx, -hy, -hz), pt(-hx, hy, -hz), dir(0, 0, -1), u01, u00, u10, u11, color, roughness, metallic, part_id);
}

void MeshBuilder::append_chamfered_box(
    const Vec3& center, const Vec3& size, float bevel, float yaw_deg,
    const Vec3& color, float roughness, float metallic, uint32_t part_id) {
    const float hx = size.x * 0.5f, hy = size.y * 0.5f, hz = size.z * 0.5f;
    const float b = std::min({bevel, hx * 0.42f, hy * 0.42f, hz * 0.42f});
    if (b <= 1e-4f) { append_box(center, size, yaw_deg, color, roughness, metallic, part_id); return; }
    const float ix = hx - b, iy = hy - b, iz = hz - b;
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, center, yaw_deg); };
    auto dir = [&](const Vec3& v) { return normalized(rotate_local_dir(v, yaw_deg)); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};

    append_quad(pt(-ix, hy, -iz), pt(-ix, hy, iz), pt(ix, hy, iz), pt(ix, hy, -iz), dir({0, 1, 0}), u00, u01, u11, u10, color, roughness, metallic, part_id);
    append_quad(pt(-ix, -hy, iz), pt(-ix, -hy, -iz), pt(ix, -hy, -iz), pt(ix, -hy, iz), dir({0, -1, 0}), u00, u01, u11, u10, color, roughness, metallic, part_id);
    append_quad(pt(hx, iy, iz), pt(hx, -iy, iz), pt(hx, -iy, -iz), pt(hx, iy, -iz), dir({1, 0, 0}), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(-hx, iy, -iz), pt(-hx, -iy, -iz), pt(-hx, -iy, iz), pt(-hx, iy, iz), dir({-1, 0, 0}), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(-ix, iy, hz), pt(-ix, -iy, hz), pt(ix, -iy, hz), pt(ix, iy, hz), dir({0, 0, 1}), u01, u00, u10, u11, color, roughness, metallic, part_id);
    append_quad(pt(ix, iy, -hz), pt(ix, -iy, -hz), pt(-ix, -iy, -hz), pt(-ix, iy, -hz), dir({0, 0, -1}), u01, u00, u10, u11, color, roughness, metallic, part_id);

    for (float sy : {-1.0f, 1.0f})
        for (float sz : {-1.0f, 1.0f})
            append_quad(pt(-ix, sy * hy, sz * iz), pt(-ix, sy * iy, sz * hz), pt(ix, sy * iy, sz * hz), pt(ix, sy * hy, sz * iz),
                        dir({0, sy, sz}), u00, u01, u11, u10, color, roughness, metallic, part_id);
    for (float sx : {-1.0f, 1.0f})
        for (float sy : {-1.0f, 1.0f})
            append_quad(pt(sx * ix, sy * hy, -iz), pt(sx * ix, sy * hy, iz), pt(sx * hx, sy * iy, iz), pt(sx * hx, sy * iy, -iz),
                        dir({sx, sy, 0}), u00, u01, u11, u10, color, roughness, metallic, part_id);
    for (float sx : {-1.0f, 1.0f})
        for (float sz : {-1.0f, 1.0f})
            append_quad(pt(sx * hx, iy, sz * iz), pt(sx * hx, -iy, sz * iz), pt(sx * ix, -iy, sz * hz), pt(sx * ix, iy, sz * hz),
                        dir({sx, 0, sz}), u01, u00, u10, u11, color, roughness, metallic, part_id);
    for (float sx : {-1.0f, 1.0f})
        for (float sy : {-1.0f, 1.0f})
            for (float sz : {-1.0f, 1.0f})
                append_oriented_tri(pt(sx * hx, sy * iy, sz * iz), pt(sx * ix, sy * hy, sz * iz), pt(sx * ix, sy * iy, sz * hz),
                                    dir({sx, sy, sz}), u00, {0.5f, 1.0f}, u10, color, roughness, metallic, part_id);
}

// Unified axis-parameterized cylinder (axis: 0=X, 1=Y, 2=Z), bit-exact with legacy Y/Z/X builders.
void MeshBuilder::append_cylinder(
    int axis, const Vec3& center, float radius, float length, uint32_t segments, float bevel,
    const Vec3& color, float roughness, float metallic, uint32_t part_id, float phase_rad) {
    const uint32_t segs = std::max(segments, 6u);
    const float hl = length * 0.5f;
    const float b = std::min({bevel, radius * 0.35f, hl * 0.40f});
    const float r_cap = radius - b, l_in = hl - b;
    auto mk = [&](float u, float v, float w) noexcept -> Vec3 {
        if (axis == 1) return {center.x + u, center.y + w, center.z + v};
        if (axis == 2) return {center.x + u, center.y + v, center.z - w};
        return {center.x - w, center.y + u, center.z + v};
    };
    auto nd = [&](float u, float v, float w) noexcept -> Vec3 {
        if (axis == 1) return normalized({u, w, v});
        if (axis == 2) return normalized({u, v, -w});
        return normalized({-w, u, v});
    };
    const Vec3 cap_a_n = (axis == 1) ? Vec3{0, 1, 0} : ((axis == 2) ? Vec3{0, 0, -1} : Vec3{-1, 0, 0});
    constexpr Vec2 u01{0, 1}, u00{0, 0}, u10{1, 0}, u11{1, 1};

    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = phase_rad + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = phase_rad + (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 p0a = mk(radius * c0, radius * s0, l_in),  p1a = mk(radius * c1, radius * s1, l_in);
        const Vec3 p0b = mk(radius * c0, radius * s0, -l_in), p1b = mk(radius * c1, radius * s1, -l_in);
        const Vec3 side_n = nd(c0 + c1, s0 + s1, 0.0f);
        const Vec3 c0a = mk(r_cap * c0, r_cap * s0, hl),  c1a = mk(r_cap * c1, r_cap * s1, hl);
        const Vec3 c0b = mk(r_cap * c0, r_cap * s0, -hl), c1b = mk(r_cap * c1, r_cap * s1, -hl);
        const Vec2 uv0{0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, uv1{0.5f + 0.5f * c1, 0.5f + 0.5f * s1};

        if (axis == 1) {
            append_quad(p0a, p0b, p1b, p1a, side_n, u01, u00, u10, u11, color, roughness, metallic, part_id);
            if (b > 1e-4f) {
                append_quad(c0a, p0a, p1a, c1a, normalized({side_n.x, 1.0f, side_n.z}), u01, u00, u10, u11, color, roughness, metallic, part_id);
                append_quad(p0b, c0b, c1b, p1b, normalized({side_n.x, -1.0f, side_n.z}), u01, u00, u10, u11, color, roughness, metallic, part_id);
            }
            append_oriented_tri(mk(0, 0, hl), c1a, c0a, cap_a_n, {0.5f, 0.5f}, uv1, uv0, color, roughness, metallic, part_id);
            append_oriented_tri(mk(0, 0, -hl), c0b, c1b, -cap_a_n, {0.5f, 0.5f}, uv0, uv1, color, roughness, metallic, part_id);
        } else if (axis == 2) {
            append_quad(p0a, p1a, p1b, p0b, side_n, u01, u11, u10, u00, color, roughness, metallic, part_id);
            if (b > 1e-4f) {
                append_quad(c0a, c1a, p1a, p0a, normalized({side_n.x, side_n.y, -1.0f}), u01, u11, u10, u00, color, roughness, metallic, part_id);
                append_quad(p0b, p1b, c1b, c0b, normalized({side_n.x, side_n.y, 1.0f}), u01, u11, u10, u00, color, roughness, metallic, part_id);
            }
            append_oriented_tri(mk(0, 0, hl), c0a, c1a, cap_a_n, {0.5f, 0.5f}, uv0, uv1, color, roughness, metallic, part_id);
            append_oriented_tri(mk(0, 0, -hl), c1b, c0b, -cap_a_n, {0.5f, 0.5f}, uv1, uv0, color, roughness, metallic, part_id);
        } else {
            append_quad(p0a, p0b, p1b, p1a, side_n, u01, u11, u10, u00, color, roughness, metallic, part_id);
            if (b > 1e-4f) {
                append_quad(c0a, p0a, p1a, c1a, normalized({-1.0f, side_n.y, side_n.z}), u01, u11, u10, u00, color, roughness, metallic, part_id);
                append_quad(p0b, c0b, c1b, p1b, normalized({1.0f, side_n.y, side_n.z}), u01, u11, u10, u00, color, roughness, metallic, part_id);
            }
            append_oriented_tri(mk(0, 0, hl), c0a, c1a, cap_a_n, {0.5f, 0.5f}, uv0, uv1, color, roughness, metallic, part_id);
            append_oriented_tri(mk(0, 0, -hl), c1b, c0b, -cap_a_n, {0.5f, 0.5f}, uv1, uv0, color, roughness, metallic, part_id);
        }
    }
}

void MeshBuilder::append_hollow_cylinder_y(
    const Vec3& center, float r_outer, float r_inner, float height, uint32_t segments,
    const Vec3& outer_col, const Vec3& inner_col,
    float outer_rough, float outer_metal, float inner_rough, float inner_metal, uint32_t part_id) {
    const uint32_t segs = std::max(segments, 8u);
    const float hy = height * 0.5f;
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 o0t{center.x + r_outer * c0, center.y + hy, center.z + r_outer * s0};
        const Vec3 o1t{center.x + r_outer * c1, center.y + hy, center.z + r_outer * s1};
        const Vec3 o0b{center.x + r_outer * c0, center.y - hy, center.z + r_outer * s0};
        const Vec3 o1b{center.x + r_outer * c1, center.y - hy, center.z + r_outer * s1};
        const Vec3 i0t{center.x + r_inner * c0, center.y + hy, center.z + r_inner * s0};
        const Vec3 i1t{center.x + r_inner * c1, center.y + hy, center.z + r_inner * s1};
        const Vec3 i0b{center.x + r_inner * c0, center.y - hy, center.z + r_inner * s0};
        const Vec3 i1b{center.x + r_inner * c1, center.y - hy, center.z + r_inner * s1};
        const Vec3 out_n = normalized({c0 + c1, 0.0f, s0 + s1});
        append_quad(o0t, o0b, o1b, o1t, out_n, u01, u00, u10, u11, outer_col, outer_rough, outer_metal, part_id);
        append_quad(i0t, i1t, i1b, i0b, -out_n, u01, u11, u10, u00, inner_col, inner_rough, inner_metal, part_id);
        append_quad(i0t, o0t, o1t, i1t, {0, 1, 0}, u00, u01, u11, u10, outer_col, outer_rough, outer_metal, part_id);
        append_quad(o0b, i0b, i1b, o1b, {0, -1, 0}, u00, u01, u11, u10, outer_col, outer_rough, outer_metal, part_id);
    }
}

void MeshBuilder::append_hollow_cylinder_z(
    const Vec3& center, float r_outer, float r_inner, float depth, uint32_t segments,
    const Vec3& outer_col, const Vec3& inner_col,
    float outer_rough, float outer_metal, uint32_t part_id, bool cap_back_bore) {
    const uint32_t segs = std::max(segments, 10u);
    const float hz = depth * 0.5f;
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 o0f{center.x + r_outer * c0, center.y + r_outer * s0, center.z - hz};
        const Vec3 o1f{center.x + r_outer * c1, center.y + r_outer * s1, center.z - hz};
        const Vec3 o0r{center.x + r_outer * c0, center.y + r_outer * s0, center.z + hz};
        const Vec3 o1r{center.x + r_outer * c1, center.y + r_outer * s1, center.z + hz};
        const Vec3 i0f{center.x + r_inner * c0, center.y + r_inner * s0, center.z - hz};
        const Vec3 i1f{center.x + r_inner * c1, center.y + r_inner * s1, center.z - hz};
        const Vec3 i0r{center.x + r_inner * c0, center.y + r_inner * s0, center.z + hz};
        const Vec3 i1r{center.x + r_inner * c1, center.y + r_inner * s1, center.z + hz};
        const Vec3 out_n = normalized({c0 + c1, s0 + s1, 0.0f});
        append_quad(o0f, o1f, o1r, o0r, out_n, u01, u11, u10, u00, outer_col, outer_rough, outer_metal, part_id);
        append_quad(i0f, i0r, i1r, i1f, -out_n, u01, u00, u10, u11, inner_col, 0.55f, 0.25f, part_id);
        append_quad(o0f, i0f, i1f, o1f, {0, 0, -1}, u00, u01, u11, u10, outer_col, outer_rough, outer_metal, part_id);
        append_quad(i0r, o0r, o1r, i1r, {0, 0, 1}, u00, u01, u11, u10, outer_col, outer_rough, outer_metal, part_id);
        if (cap_back_bore) {
            append_oriented_tri({center.x, center.y, center.z + hz - 0.1f}, i0r, i1r, {0, 0, -1},
                                {0.5f, 0.5f}, u00, u10, {0.03f, 0.03f, 0.04f}, 0.85f, 0.0f, part_id);
        }
    }
}

void MeshBuilder::append_trapezoid_shell_z(
    const Vec3& center, float w_top, float w_bot, float h, float depth, float wall, float yaw_deg,
    const Vec3& shell_col, const Vec3& cavity_col, float shell_rough, float shell_metal, uint32_t part_id) {
    const float hy = h * 0.5f, hz = depth * 0.5f, wt = w_top * 0.5f, wb = w_bot * 0.5f;
    const float iwt = std::max(0.2f, wt - wall), iwb = std::max(0.2f, wb - wall), ihy = std::max(0.2f, hy - wall);
    const std::array<Vec2, 4> out_c{{{-wt, hy}, {wt, hy}, {wb, -hy}, {-wb, -hy}}};
    const std::array<Vec2, 4> in_c{{{-iwt, ihy}, {iwt, ihy}, {iwb, -ihy}, {-iwb, -ihy}}};
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, center, yaw_deg); };
    auto dir = [&](const Vec3& v) { return normalized(rotate_local_dir(v, yaw_deg)); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};

    for (std::size_t i = 0; i < 4u; ++i) {
        const std::size_t j = (i + 1u) % 4u;
        const Vec2 o0 = out_c[i], o1 = out_c[j], n0 = in_c[i], n1 = in_c[j];
        const Vec3 out_n = dir({-(o1.y - o0.y), (o1.x - o0.x), 0.0f});
        append_quad(pt(o0.x, o0.y, -hz), pt(o1.x, o1.y, -hz), pt(o1.x, o1.y, hz), pt(o0.x, o0.y, hz), out_n, u01, u11, u10, u00, shell_col, shell_rough, shell_metal, part_id);
        append_quad(pt(n0.x, n0.y, -hz), pt(n0.x, n0.y, hz - wall), pt(n1.x, n1.y, hz - wall), pt(n1.x, n1.y, -hz), -out_n, u01, u00, u10, u11, cavity_col, 0.65f, 0.15f, part_id);
        append_quad(pt(o0.x, o0.y, -hz), pt(n0.x, n0.y, -hz), pt(n1.x, n1.y, -hz), pt(o1.x, o1.y, -hz), dir({0, 0, -1}), u00, u01, u11, u10, shell_col, shell_rough, shell_metal, part_id);
    }
    append_quad(pt(in_c[0].x, in_c[0].y, hz - wall), pt(in_c[3].x, in_c[3].y, hz - wall), pt(in_c[2].x, in_c[2].y, hz - wall), pt(in_c[1].x, in_c[1].y, hz - wall), dir({0, 0, -1}), u01, u00, u10, u11, cavity_col, 0.72f, 0.02f, part_id);
    append_quad(pt(out_c[1].x, out_c[1].y, hz), pt(out_c[2].x, out_c[2].y, hz), pt(out_c[3].x, out_c[3].y, hz), pt(out_c[0].x, out_c[0].y, hz), dir({0, 0, 1}), u01, u00, u10, u11, shell_col, shell_rough, shell_metal, part_id);
}

void MeshBuilder::append_smd_cap(
    const Vec3& center, float len_x, float h_y, float wid_z, float yaw_deg, uint32_t part_id, bool is_resistor) {
    const Vec3 body = is_resistor ? Vec3{0.12f, 0.13f, 0.15f} : Vec3{0.68f, 0.56f, 0.36f};
    const Vec3 silver{0.82f, 0.84f, 0.87f};
    const float term_w = len_x * 0.23f, mid_w = len_x - 2.0f * term_w, off = mid_w * 0.5f + term_w * 0.5f;
    append_box(center, {mid_w, h_y, wid_z}, yaw_deg, body, is_resistor ? 0.55f : 0.38f, 0.04f, part_id);
    append_box(transform_local({-off, 0, 0}, center, yaw_deg), {term_w, h_y * 1.03f, wid_z * 1.03f}, yaw_deg, silver, 0.22f, 0.90f, part_id);
    append_box(transform_local({ off, 0, 0}, center, yaw_deg), {term_w, h_y * 1.03f, wid_z * 1.03f}, yaw_deg, silver, 0.22f, 0.90f, part_id);
}

} // namespace detail

namespace {

constexpr Vec3 kSilver{0.82f, 0.84f, 0.87f};
constexpr Vec3 kSteel{0.80f, 0.82f, 0.85f};
constexpr Vec3 kGold{0.93f, 0.76f, 0.28f};
constexpr Vec3 kPlastic{0.10f, 0.11f, 0.13f};
constexpr Vec3 kDarkCav{0.03f, 0.035f, 0.045f};
constexpr float kBy = kBoardThicknessMm;

std::vector<Vec2> rounded_board_perimeter(float hw, float hd, float radius) {
    std::vector<Vec2> pts;
    pts.reserve(28u);
    const float r = std::min({radius, hw * 0.25f, hd * 0.25f});
    struct Corner { float cx, cz, a0, a1; };
    const std::array<Corner, 4> corners{{
        {hw - r, hd - r, 0.5f * kPi, 0.0f}, {hw - r, -hd + r, 0.0f, -0.5f * kPi},
        {-hw + r, -hd + r, -0.5f * kPi, -kPi}, {-hw + r, hd - r, kPi, 0.5f * kPi},
    }};
    for (const auto& c : corners)
        for (int i = 0; i <= 6; ++i) {
            const float a = c.a0 + (c.a1 - c.a0) * (static_cast<float>(i) / 6.0f);
            pts.push_back({c.cx + r * std::cos(a), c.cz + r * std::sin(a)});
        }
    return pts;
}

void build_part(detail::MeshBuilder& b, const PartSpec& part) {
    const float cx = part.center_mm.x, cz = part.center_mm.z;
    const float w = part.size_mm.x, h = part.size_mm.y, d = part.size_mm.z;
    const uint32_t pid = part.id;

    switch (part.kind) {
    case PartKind::PcbSlab: break;
    case PartKind::SlideSwitch:
        if (part.variant == 0u) {
            constexpr Vec3 kBlk{0.12f, 0.13f, 0.15f}, kTrk{0.04f, 0.045f, 0.055f};
            b.append_chamfered_box({cx, kBy + 1.15f, cz}, {w, 2.3f, d}, 0.20f, 0.0f, kBlk, 0.44f, 0.04f, pid);
            const float rw = 1.15f;
            b.append_chamfered_box({cx - w * 0.5f + rw * 0.5f, kBy + 2.65f, cz}, {rw, 1.1f, d - 0.4f}, 0.14f, 0.0f, kBlk, 0.44f, 0.04f, pid);
            b.append_chamfered_box({cx + w * 0.5f - rw * 0.5f, kBy + 2.65f, cz}, {rw, 1.1f, d - 0.4f}, 0.14f, 0.0f, kBlk, 0.44f, 0.04f, pid);
            b.append_box({cx, kBy + 2.38f, cz}, {w - 2.0f * rw, 0.25f, d - 1.6f}, 0.0f, kTrk, 0.78f, 0.02f, pid);
            for (float sz : {-1.0f, 1.0f})
                b.append_chamfered_box({cx, kBy + 2.70f, cz + sz * (d * 0.5f - 0.75f)}, {w - 1.6f, 0.95f, 1.1f}, 0.10f, 0.0f, kSteel, 0.24f, 0.90f, pid);
            for (float sx : {-1.5f, 0.0f, 1.5f})
                b.append_box({cx + sx, kBy + 0.32f, cz - d * 0.5f - 0.45f}, {0.65f, 0.64f, 0.9f}, 0.0f, kSteel, 0.24f, 0.90f, pid);
        } else {
            b.append_chamfered_box({cx, kBy + 1.35f, cz}, {w, 2.7f, d}, 0.22f, 0.0f, kSteel, 0.26f, 0.90f, pid);
            b.append_box({cx, kBy + 2.72f, cz}, {w - 2.4f, 0.25f, d - 2.0f}, 0.0f, {0.04f, 0.045f, 0.055f}, 0.76f, 0.02f, pid);
        }
        break;
    case PartKind::TactButton: {
        constexpr Vec3 kBase{0.11f, 0.12f, 0.14f}, kCollar{0.06f, 0.07f, 0.08f};
        b.append_chamfered_box({cx, kBy + 0.95f, cz}, {w - 0.3f, 1.9f, d - 0.3f}, 0.18f, 0.0f, kBase, 0.48f, 0.03f, pid);
        b.append_chamfered_box({cx, kBy + 2.08f, cz}, {w, 0.55f, d}, 0.12f, 0.0f, kSilver, 0.28f, 0.86f, pid);
        for (float sx : {-1.0f, 1.0f})
            for (float sz : {-1.0f, 1.0f}) {
                b.append_cylinder_y({cx + sx * (w * 0.38f), kBy + 2.42f, cz + sz * (d * 0.38f)}, 0.46f, 0.30f, 8u, 0.06f, kBase, 0.50f, 0.03f, pid);
                b.append_box({cx + sx * (w * 0.5f + 0.45f), kBy + 0.25f, cz + sz * (d * 0.34f)}, {0.95f, 0.50f, 0.85f}, 0.0f, kSilver, 0.25f, 0.90f, pid);
            }
        b.append_hollow_cylinder_y({cx, kBy + 2.45f, cz}, 2.15f, 1.78f, 0.42f, 16u, kCollar, kCollar, 0.46f, 0.04f, 0.55f, 0.04f, pid);
        break;
    }
    case PartKind::LedSmd:
        if (part.variant == 0u) {
            b.append_chamfered_box({cx, kBy + 0.22f, cz}, {1.75f, 0.44f, 1.38f}, 0.06f, 0.0f, {0.92f, 0.91f, 0.88f}, 0.42f, 0.02f, pid);
            for (float sx : {-1.02f, 1.02f})
                b.append_box({cx + sx, kBy + 0.26f, cz}, {0.44f, 0.52f, 1.44f}, 0.0f, {0.84f, 0.86f, 0.89f}, 0.20f, 0.92f, pid);
        }
        break;
    case PartKind::OledModule: {
        constexpr Vec3 kKap{0.78f, 0.36f, 0.08f}, kKapCu{0.64f, 0.28f, 0.06f};
        b.append_chamfered_box({cx + 0.6f, kBy + 1.15f, cz}, {w - 1.6f, 2.3f, d - 0.4f}, 0.22f, 0.0f, {0.07f, 0.08f, 0.10f}, 0.50f, 0.04f, pid);
        b.append_chamfered_box({cx + 0.8f, kBy + 2.90f, cz}, {29.8f, 1.20f, 10.6f}, 0.18f, 0.0f, {0.035f, 0.042f, 0.056f}, 0.10f, 0.06f, pid);
        const float rx0 = cx - 14.1f, r_rad = 1.35f, cy = kBy + 2.15f, rt = 0.22f, hz = 3.7f;
        b.append_box({rx0 - 0.55f, cy + r_rad, cz}, {1.3f, rt, 7.4f}, 0.0f, kKap, 0.30f, 0.12f, pid);
        constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
        for (int i = 0; i < 7; ++i) {
            const float a0 = 0.5f * kPi + (kPi * static_cast<float>(i)) / 7.0f;
            const float a1 = 0.5f * kPi + (kPi * static_cast<float>(i + 1)) / 7.0f;
            const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
            const float ox0 = rx0 - 1.15f + (r_rad + rt * 0.5f) * c0, oy0 = cy + (r_rad + rt * 0.5f) * s0;
            const float ox1 = rx0 - 1.15f + (r_rad + rt * 0.5f) * c1, oy1 = cy + (r_rad + rt * 0.5f) * s1;
            const float ix0 = rx0 - 1.15f + (r_rad - rt * 0.5f) * c0, iy0 = cy + (r_rad - rt * 0.5f) * s0;
            const float ix1 = rx0 - 1.15f + (r_rad - rt * 0.5f) * c1, iy1 = cy + (r_rad - rt * 0.5f) * s1;
            const Vec3 out_n = normalized({c0 + c1, s0 + s1, 0.0f});
            b.append_quad({ox0, oy0, cz - hz}, {ox0, oy0, cz + hz}, {ox1, oy1, cz + hz}, {ox1, oy1, cz - hz}, out_n, u00, u01, u11, u10, (i % 2 == 0) ? kKap : kKapCu, 0.30f, 0.14f, pid);
            b.append_quad({ix0, iy0, cz + hz}, {ix0, iy0, cz - hz}, {ix1, iy1, cz - hz}, {ix1, iy1, cz + hz}, -out_n, u00, u01, u11, u10, kKapCu, 0.34f, 0.10f, pid);
            b.append_quad({ox0, oy0, cz + hz}, {ix0, iy0, cz + hz}, {ix1, iy1, cz + hz}, {ox1, oy1, cz + hz}, {0, 0, 1}, u00, u01, u11, u10, kKap, 0.32f, 0.10f, pid);
            b.append_quad({ix0, iy0, cz - hz}, {ox0, oy0, cz - hz}, {ox1, oy1, cz - hz}, {ix1, iy1, cz - hz}, {0, 0, -1}, u00, u01, u11, u10, kKap, 0.32f, 0.10f, pid);
        }
        break;
    }
    case PartKind::PmodHeader2x6: {
        auto add_loc = [&](const Vec3& lp, const Vec3& s, float bev, const Vec3& col, float r, float m) {
            const Vec3 wc = detail::MeshBuilder::transform_local(lp, {cx, kBy, cz}, part.yaw_deg);
            if (bev > 0.0f) b.append_chamfered_box(wc, s, bev, part.yaw_deg, col, r, m, pid);
            else b.append_box(wc, s, part.yaw_deg, col, r, m, pid);
        };
        add_loc({0.0f, 2.75f, 3.65f}, {16.2f, 5.5f, 7.2f}, 0.22f, kPlastic, 0.46f, 0.03f);
        for (int row = 0; row < 2; ++row)
            for (int col = 0; col < 6; ++col)
                add_loc({(static_cast<float>(col) - 2.5f) * 2.54f, (row == 0) ? 4.02f : 1.48f, 7.18f}, {1.35f, 1.35f, 0.35f}, 0.0f, kDarkCav, 0.85f, 0.0f);
        for (int row = 0; row < 2; ++row) {
            const float lz = (row == 0) ? -4.30f : -1.76f, by_p = (row == 0) ? 4.10f : 1.56f, hl = 0.2f - lz;
            for (int col = 0; col < 6; ++col) {
                const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                add_loc({lx, 0.35f, lz}, {1.65f, 0.70f, 1.65f}, 0.0f, kPlastic, 0.55f, 0.02f);
                add_loc({lx, by_p * 0.5f, lz}, {0.66f, by_p, 0.66f}, 0.0f, kGold, 0.19f, 0.94f);
                add_loc({lx, by_p, lz + hl * 0.5f}, {0.66f, 0.66f, hl}, 0.0f, kGold, 0.19f, 0.94f);
            }
        }
        break;
    }
    case PartKind::Heatsink: {
        constexpr Vec3 kAlu{0.12f, 0.13f, 0.155f};
        b.append_chamfered_box({cx, kBy + 0.45f, cz}, {w, 0.90f, d}, 0.15f, part.yaw_deg, {0.07f, 0.28f, 0.18f}, 0.38f, 0.05f, pid);
        b.append_chamfered_box({cx, kBy + 1.45f, cz}, {w - 1.8f, 1.10f, d - 1.8f}, 0.20f, part.yaw_deg, {0.11f, 0.12f, 0.14f}, 0.44f, 0.04f, pid);
        const float bh = 1.75f, fh = h - (2.0f + bh), fy = kBy + 2.0f + bh + fh * 0.5f;
        b.append_chamfered_box({cx, kBy + 2.0f + bh * 0.5f, cz}, {19.0f, bh, 19.0f}, 0.22f, part.yaw_deg, kAlu, 0.34f, 0.78f, pid);
        for (int rz = 0; rz < 7; ++rz)
            for (int rx = 0; rx < 7; ++rx)
                b.append_chamfered_box({cx + (static_cast<float>(rx) - 3.0f) * 2.66f, fy, cz + (static_cast<float>(rz) - 3.0f) * 2.66f}, {1.62f, fh, 1.62f}, 0.18f, 0.0f, kAlu, 0.32f, 0.78f, pid);
        struct Bank { float dx, dz, yaw; };
        constexpr std::array<Bank, 4> kBanks{{{-13.6f, -13.6f, 45.f}, {13.6f, -13.6f, -45.f}, {-13.6f, 13.6f, -45.f}, {13.6f, 13.6f, 45.f}}};
        for (const auto& bk : kBanks) {
            const Vec3 bc{cx + bk.dx, kBy + 0.32f, cz + bk.dz};
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < 6; ++c)
                    b.append_smd_cap(detail::MeshBuilder::transform_local({(static_cast<float>(c) - 2.5f) * 1.45f, 0.0f, (static_cast<float>(r) - 0.5f) * 2.1f}, bc, bk.yaw), 0.75f, 0.60f, 1.35f, bk.yaw, 0u, false);
        }
        break;
    }
    case PartKind::IcPackage:
        b.append_chamfered_box(part.center_mm, part.size_mm, 0.24f, part.yaw_deg, part.color_rgb, 0.44f, 0.04f, pid);
        b.append_cylinder_y({cx - w * 0.35f, kBy + h + 0.02f, cz - d * 0.35f}, 0.48f, 0.08f, 8u, 0.0f, {0.34f, 0.36f, 0.40f}, 0.55f, 0.04f, pid);
        if (part.variant == 1u) {
            const float span = w - 2.0f, hw = w * 0.5f;
            for (int i = 0; i < 16; ++i) {
                const float off = -span * 0.5f + (span * static_cast<float>(i)) / 15.0f;
                for (float sx : {-1.0f, 1.0f}) {
                    b.append_box({cx + sx * (hw + 0.30f), kBy + 0.52f, cz + off}, {0.62f, 0.18f, 0.24f}, 0.0f, kSilver, 0.20f, 0.92f, pid);
                    b.append_box({cx + sx * (hw + 0.78f), kBy + 0.14f, cz + off}, {0.68f, 0.28f, 0.24f}, 0.0f, kSilver, 0.20f, 0.92f, pid);
                }
                for (float sz : {-1.0f, 1.0f}) {
                    b.append_box({cx + off, kBy + 0.52f, cz + sz * (hw + 0.30f)}, {0.24f, 0.18f, 0.62f}, 0.0f, kSilver, 0.20f, 0.92f, pid);
                    b.append_box({cx + off, kBy + 0.14f, cz + sz * (hw + 0.78f)}, {0.24f, 0.28f, 0.68f}, 0.0f, kSilver, 0.20f, 0.92f, pid);
                }
            }
        } else if (part.variant == 2u) {
            const float span = w - 1.4f, hw = w * 0.5f;
            for (int i = 0; i < 12; ++i) {
                const float off = -span * 0.5f + (span * static_cast<float>(i)) / 11.0f;
                for (float sx : {-1.0f, 1.0f}) b.append_box({cx + sx * (hw + 0.18f), kBy + 0.16f, cz + off}, {0.40f, 0.32f, 0.26f}, 0.0f, kSilver, 0.22f, 0.90f, pid);
                for (float sz : {-1.0f, 1.0f}) b.append_box({cx + off, kBy + 0.16f, cz + sz * (hw + 0.18f)}, {0.26f, 0.32f, 0.40f}, 0.0f, kSilver, 0.22f, 0.90f, pid);
            }
        }
        break;
    case PartKind::Rj45Jack: {
        b.append_chamfered_box({cx, kBy + h * 0.5f, cz + 0.8f}, {w, h, d - 1.6f}, 0.32f, 0.0f, kSteel, 0.24f, 0.92f, pid);
        const float fz = cz - d * 0.5f + 0.8f, sw = 2.0f, th = 2.2f, bh = 1.6f;
        b.append_chamfered_box({cx - w * 0.5f + sw * 0.5f, kBy + h * 0.5f, fz}, {sw, h, 2.0f}, 0.16f, 0.0f, kSteel, 0.24f, 0.92f, pid);
        b.append_chamfered_box({cx + w * 0.5f - sw * 0.5f, kBy + h * 0.5f, fz}, {sw, h, 2.0f}, 0.16f, 0.0f, kSteel, 0.24f, 0.92f, pid);
        b.append_chamfered_box({cx, kBy + h - th * 0.5f, fz}, {w - 2.0f * sw + 0.2f, th, 2.0f}, 0.16f, 0.0f, kSteel, 0.24f, 0.92f, pid);
        b.append_chamfered_box({cx, kBy + bh * 0.5f, fz}, {w - 2.0f * sw + 0.2f, bh, 2.0f}, 0.16f, 0.0f, kSteel, 0.24f, 0.92f, pid);
        b.append_box({cx, kBy + bh + (h - th - bh) * 0.5f, fz + 0.45f}, {w - 2.0f * sw, h - th - bh, 1.2f}, 0.0f, kDarkCav, 0.82f, 0.02f, pid);
        for (int i = 0; i < 8; ++i)
            b.append_box({cx + (static_cast<float>(i) - 3.5f) * 1.15f, kBy + h - th - 1.4f, fz + 0.1f}, {0.42f, 2.4f, 0.85f}, 0.0f, kGold, 0.20f, 0.94f, pid);
        for (float sx : {-4.2f, 4.2f}) {
            b.append_chamfered_box({cx + sx, kBy + h + 0.12f, cz - 4.8f}, {2.8f, 0.28f, 5.2f}, 0.08f, 0.0f, {0.72f, 0.74f, 0.78f}, 0.28f, 0.90f, pid);
            b.append_chamfered_box({cx + sx * 1.26f, kBy + h - 0.55f, cz + d * 0.5f - 1.65f}, {2.9f, 1.3f, 2.2f}, 0.10f, 0.0f, kDarkCav, 0.70f, 0.05f, pid);
        }
        break;
    }
    case PartKind::HdmiPort: {
        b.append_chamfered_box({cx, kBy + h * 0.5f, cz + 1.6f}, {w, h, d - 3.2f}, 0.22f, 0.0f, kSteel, 0.25f, 0.91f, pid);
        const Vec3 fc{cx, kBy + h * 0.5f, cz - d * 0.5f + 1.4f};
        b.append_trapezoid_shell_z(fc, w - 0.6f, w - 3.4f, h - 0.4f, 4.6f, 0.55f, 0.0f, kSteel, kDarkCav, 0.24f, 0.92f, pid);
        b.append_chamfered_box({fc.x, fc.y + 0.1f, fc.z + 0.35f}, {w - 4.4f, 1.15f, 3.2f}, 0.10f, 0.0f, {0.08f, 0.09f, 0.11f}, 0.52f, 0.04f, pid);
        for (int i = 0; i < 9; ++i)
            b.append_box({fc.x + (static_cast<float>(i) - 4.0f) * 1.02f, fc.y + 0.70f, fc.z + 0.2f}, {0.42f, 0.18f, 2.4f}, 0.0f, kGold, 0.20f, 0.94f, pid);
        break;
    }
    case PartKind::VgaPort: {
        constexpr Vec3 kHole{0.02f, 0.03f, 0.06f};
        b.append_chamfered_box({cx, kBy + h * 0.5f, cz + 1.2f}, {w - 6.0f, h - 0.6f, d - 2.4f}, 0.30f, 0.0f, {0.15f, 0.17f, 0.20f}, 0.48f, 0.04f, pid);
        for (float sx : {-8.5f, 8.5f})
            b.append_chamfered_box({cx + sx, kBy + h - 0.12f, cz + 0.6f}, {3.6f, 0.36f, 3.8f}, 0.08f, 0.0f, kSteel, 0.24f, 0.90f, pid);
        const float fz = cz - d * 0.5f + 0.6f;
        b.append_chamfered_box({cx, kBy + h * 0.5f, fz}, {w, h, 1.6f}, 0.22f, 0.0f, kSteel, 0.26f, 0.90f, pid);
        for (float sx : {-1.0f, 1.0f}) {
            b.append_chamfered_box({cx + sx * (w * 0.5f - 1.5f), kBy + 3.2f, cz - 0.5f}, {3.2f, 6.4f, d * 0.65f}, 0.18f, 0.0f, kSteel, 0.26f, 0.90f, pid);
            const Vec3 hp{cx + sx * 12.5f, kBy + h * 0.5f, fz - 2.9f};
            b.append_cylinder_z(hp, 2.35f, 4.4f, 6u, 0.20f, kSteel, 0.22f, 0.92f, pid, kPi / 6.0f);
            b.append_cylinder_z({hp.x, hp.y, hp.z - 2.25f}, 1.05f, 0.6f, 10u, 0.0f, kHole, 0.80f, 0.05f, pid);
        }
        const Vec3 tc{cx, kBy + h * 0.5f, fz - 3.6f};
        b.append_trapezoid_shell_z(tc, 16.4f, 14.8f, 8.2f, 5.8f, 0.75f, 0.0f, kSteel, {0.08f, 0.24f, 0.62f}, 0.24f, 0.92f, pid);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 5; ++c)
                b.append_cylinder_z({tc.x + (static_cast<float>(c) - 2.0f) * 2.29f + ((r == 1) ? 0.55f : 0.0f) - 0.18f, tc.y + (1.0f - static_cast<float>(r)) * 1.98f, tc.z + 2.05f}, 0.46f, 0.45f, 8u, 0.0f, kHole, 0.82f, 0.05f, pid);
        break;
    }
    case PartKind::AudioJack: {
        constexpr Vec3 kBore{0.04f, 0.04f, 0.05f};
        b.append_chamfered_box({cx, kBy + h * 0.5f, cz + 0.5f}, {w, h, d - 1.0f}, 0.24f, part.yaw_deg, part.color_rgb, 0.36f, 0.03f, pid);
        b.append_box({cx, kBy + 1.1f, cz + d * 0.5f + 0.25f}, {w * 0.55f, 2.2f, 0.5f}, 0.0f, kSteel, 0.26f, 0.90f, pid);
        const float by_j = kBy + h * 0.52f, col_z = cz - d * 0.5f - 0.85f;
        b.append_hollow_cylinder_z({cx, by_j, col_z}, 2.65f, 1.80f, 2.8f, 16u, part.color_rgb, kBore, 0.32f, 0.04f, pid, true);
        b.append_hollow_cylinder_z({cx, by_j, col_z - 0.65f}, 1.79f, 1.50f, 1.1f, 14u, kSteel, kBore, 0.24f, 0.90f, pid, false);
        break;
    }
    case PartKind::FmcConnector: {
        constexpr Vec3 kBlk{0.10f, 0.115f, 0.135f};
        b.append_chamfered_box({cx, kBy + 2.4f, cz}, {w, 4.8f, d}, 0.25f, part.yaw_deg, kBlk, 0.42f, 0.04f, pid);
        const float wh = h - 4.4f, wy = kBy + 4.4f + wh * 0.5f, st = 1.55f, et = 2.8f;
        b.append_chamfered_box({cx - w * 0.5f + st * 0.5f, wy, cz}, {st, wh, d}, 0.18f, 0.0f, kBlk, 0.42f, 0.04f, pid);
        b.append_chamfered_box({cx + w * 0.5f - st * 0.5f, wy, cz}, {st, wh, d}, 0.18f, 0.0f, kBlk, 0.42f, 0.04f, pid);
        b.append_chamfered_box({cx, wy, cz - d * 0.5f + et * 0.5f}, {w - 2.0f * st + 0.1f, wh, et}, 0.18f, 0.0f, kBlk, 0.42f, 0.04f, pid);
        b.append_chamfered_box({cx, wy, cz + d * 0.5f - et * 0.5f}, {w - 2.0f * st + 0.1f, wh, et}, 0.18f, 0.0f, kBlk, 0.42f, 0.04f, pid);
        b.append_box({cx, kBy + 4.55f, cz}, {w - 2.0f * st, 0.35f, d - 2.0f * et}, 0.0f, {0.03f, 0.035f, 0.042f}, 0.78f, 0.02f, pid);
        b.append_chamfered_box({cx, wy - 0.15f, cz}, {1.45f, wh - 0.3f, d - 2.0f * et - 0.6f}, 0.14f, 0.0f, kBlk, 0.40f, 0.04f, pid);
        const float span_z = d - 2.0f * et - 2.8f;
        for (int i = 0; i < 40; ++i) {
            const float pz = cz - span_z * 0.5f + (static_cast<float>(i) / 39.0f) * span_z;
            for (float sx : {-2.25f, 2.25f}) b.append_box({cx + sx, kBy + h - 1.35f, pz}, {2.35f, 2.1f, 0.38f}, 0.0f, kSilver, 0.22f, 0.90f, pid);
        }
        for (float sz : {-1.0f, 1.0f}) {
            const float clip_z = cz + sz * (d * 0.5f + 0.45f);
            b.append_chamfered_box({cx, kBy + 1.8f, clip_z}, {w * 0.72f, 3.6f, 0.95f}, 0.12f, 0.0f, kSilver, 0.26f, 0.90f, pid);
            b.append_chamfered_box({cx, kBy + 0.35f, clip_z + sz * 0.85f}, {w * 0.76f, 0.70f, 1.3f}, 0.08f, 0.0f, kSilver, 0.26f, 0.90f, pid);
        }
        b.append_cylinder_y({cx + 0.8f, kBy + 0.9f, cz - d * 0.5f - 2.4f}, 1.65f, 1.8f, 14u, 0.25f, {0.88f, 0.86f, 0.80f}, 0.42f, 0.02f, pid);
        b.append_cylinder_y({cx + 0.8f, kBy + 0.9f, cz + d * 0.5f + 2.4f}, 1.65f, 1.8f, 14u, 0.25f, {0.88f, 0.86f, 0.80f}, 0.42f, 0.02f, pid);
        break;
    }
    case PartKind::XadcHeader:
    case PartKind::JtagHeader: {
        const bool along_z = (part.kind == PartKind::JtagHeader);
        const int cols = along_z ? 7 : 10, rows = 2;
        const float wall = 1.25f, wh = h - 1.8f, wy = kBy + 1.8f + wh * 0.5f;
        b.append_chamfered_box({cx, kBy + 1.1f, cz}, {w, 2.2f, d}, 0.16f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
        if (!along_z) {
            const float hs = (w - 4.2f) * 0.5f;
            b.append_chamfered_box({cx, wy, cz - d * 0.5f + wall * 0.5f}, {w, wh, wall}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx - w * 0.5f + hs * 0.5f, wy, cz + d * 0.5f - wall * 0.5f}, {hs, wh, wall}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx + w * 0.5f - hs * 0.5f, wy, cz + d * 0.5f - wall * 0.5f}, {hs, wh, wall}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx - w * 0.5f + wall * 0.5f, wy, cz}, {wall, wh, d - 2.0f * wall + 0.1f}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx + w * 0.5f - wall * 0.5f, wy, cz}, {wall, wh, d - 2.0f * wall + 0.1f}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c)
                    b.append_box({cx + (static_cast<float>(c) - 0.5f * static_cast<float>(cols - 1)) * 2.54f, kBy + 4.3f, cz + (static_cast<float>(r) - 0.5f * static_cast<float>(rows - 1)) * 2.54f}, {0.64f, 6.2f, 0.64f}, 0.0f, kGold, 0.20f, 0.94f, pid);
        } else {
            const float hs = (d - 3.6f) * 0.5f;
            b.append_chamfered_box({cx - w * 0.5f + wall * 0.5f, wy, cz}, {wall, wh, d}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx + w * 0.5f - wall * 0.5f, wy, cz - d * 0.5f + hs * 0.5f}, {wall, wh, hs}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx + w * 0.5f - wall * 0.5f, wy, cz + d * 0.5f - hs * 0.5f}, {wall, wh, hs}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx, wy, cz - d * 0.5f + wall * 0.5f}, {w - 2.0f * wall + 0.1f, wh, wall}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            b.append_chamfered_box({cx, wy, cz + d * 0.5f - wall * 0.5f}, {w - 2.0f * wall + 0.1f, wh, wall}, 0.14f, 0.0f, kPlastic, 0.50f, 0.03f, pid);
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c)
                    b.append_box({cx + (static_cast<float>(r) - 0.5f * static_cast<float>(rows - 1)) * 2.15f, kBy + 4.3f, cz + (static_cast<float>(c) - 0.5f * static_cast<float>(cols - 1)) * 2.15f}, {0.58f, 6.2f, 0.58f}, 0.0f, kGold, 0.20f, 0.94f, pid);
        }
        break;
    }
    case PartKind::JumperBank: {
        constexpr Vec3 kBlue{0.11f, 0.34f, 0.72f}, kSlot{0.04f, 0.08f, 0.18f};
        if (part.variant == 0u) {
            b.append_chamfered_box({cx, kBy + 1.25f, cz}, {13.4f, 2.5f, 7.6f}, 0.16f, 0.0f, kPlastic, 0.48f, 0.03f, pid);
            for (int col = 0; col < 5; ++col) {
                const float px = cx + (static_cast<float>(col) - 2.0f) * 2.54f;
                for (int row = 0; row < 3; ++row)
                    b.append_box({px, kBy + 3.8f, cz + (static_cast<float>(row) - 1.0f) * 2.54f}, {0.64f, 5.4f, 0.64f}, 0.0f, kGold, 0.20f, 0.94f, pid);
                const float sz = cz + ((col == 2) ? -1.27f : 1.27f);
                b.append_chamfered_box({px, kBy + 4.35f, sz}, {2.22f, 4.1f, 4.95f}, 0.18f, 0.0f, kBlue, 0.34f, 0.03f, pid);
                b.append_box({px, kBy + 6.38f, sz - 1.27f}, {1.05f, 0.18f, 1.05f}, 0.0f, kSlot, 0.70f, 0.0f, pid);
                b.append_box({px, kBy + 6.38f, sz + 1.27f}, {1.05f, 0.18f, 1.05f}, 0.0f, kSlot, 0.70f, 0.0f, pid);
            }
        } else {
            b.append_chamfered_box({cx, kBy + 1.25f, cz}, {5.2f, 2.5f, 7.6f}, 0.16f, 0.0f, kPlastic, 0.48f, 0.03f, pid);
            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 3; ++row)
                    b.append_box({cx + (static_cast<float>(col) - 0.5f) * 2.54f, kBy + 3.8f, cz + (static_cast<float>(row) - 1.0f) * 2.54f}, {0.64f, 5.4f, 0.64f}, 0.0f, kGold, 0.20f, 0.94f, pid);
            b.append_chamfered_box({cx - 1.27f, kBy + 4.35f, cz + 1.27f}, {2.25f, 4.1f, 4.95f}, 0.18f, 0.0f, kBlue, 0.34f, 0.03f, pid);
        }
        break;
    }
    case PartKind::BarrelJack: {
        constexpr Vec3 kBlk{0.10f, 0.11f, 0.125f};
        b.append_chamfered_box({cx, kBy + h * 0.5f, cz + 1.0f}, {w, h, d - 2.0f}, 0.30f, 0.0f, kBlk, 0.44f, 0.04f, pid);
        const float by_b = kBy + h * 0.55f, fz = cz - d * 0.5f + 1.0f;
        b.append_hollow_cylinder_z({cx, by_b, fz}, 3.95f, 2.75f, 3.6f, 16u, kBlk, {0.03f, 0.03f, 0.04f}, 0.42f, 0.04f, pid, true);
        b.append_cylinder_z({cx, by_b, fz + 0.15f}, 1.02f, 3.2f, 12u, 0.15f, {0.86f, 0.72f, 0.34f}, 0.22f, 0.92f, pid);
        b.append_box({cx, kBy + 1.2f, cz + d * 0.5f + 0.3f}, {3.2f, 2.4f, 0.6f}, 0.0f, {0.78f, 0.80f, 0.83f}, 0.28f, 0.90f, pid);
        break;
    }
    case PartKind::MicroUsb: {
        const float syaw = (part.yaw_deg < -45.0f) ? 90.0f : part.yaw_deg;
        auto add_loc = [&](const Vec3& lp, const Vec3& s, float bev, const Vec3& col, float r, float m) {
            const Vec3 wc = detail::MeshBuilder::transform_local(lp, {cx, kBy, cz}, syaw);
            if (bev > 0.0f) b.append_chamfered_box(wc, s, bev, syaw, col, r, m, pid);
            else b.append_box(wc, s, syaw, col, r, m, pid);
        };
        add_loc({0.0f, h * 0.5f, 0.85f}, {w, h, d - 1.7f}, 0.16f, kSteel, 0.25f, 0.90f);
        b.append_trapezoid_shell_z(detail::MeshBuilder::transform_local({0.0f, h * 0.5f, -d * 0.5f + 0.65f}, {cx, kBy, cz}, syaw),
                                   w - 0.3f, w - 1.8f, h - 0.2f, 2.2f, 0.36f, syaw, kSteel, kDarkCav, 0.24f, 0.91f, pid);
        add_loc({0.0f, h * 0.54f, -d * 0.5f + 0.9f}, {w - 2.6f, 0.65f, 1.5f}, 0.0f, {0.09f, 0.10f, 0.12f}, 0.50f, 0.04f);
        for (int i = 0; i < 5; ++i)
            add_loc({(static_cast<float>(i) - 2.0f) * 0.72f, h * 0.54f + 0.35f, -d * 0.5f + 0.85f}, {0.26f, 0.12f, 1.1f}, 0.0f, {0.92f, 0.75f, 0.28f}, 0.20f, 0.94f);
        break;
    }
    case PartKind::MountingHole:
        b.append_hollow_cylinder_y({cx, kBy + 0.12f, cz}, 3.05f, 1.62f, 0.24f, 16u, {0.84f, 0.86f, 0.89f}, {0.68f, 0.70f, 0.73f}, 0.20f, 0.92f, 0.32f, 0.85f, pid);
        b.append_hollow_cylinder_y({cx, kBy * 0.5f, cz}, 1.70f, 1.56f, kBy, 14u, {0.68f, 0.70f, 0.73f}, {0.68f, 0.70f, 0.73f}, 0.32f, 0.85f, 0.35f, 0.82f, pid);
        b.append_cylinder_y({cx, -kBoardStandoffHeightMm * 0.5f, cz}, 2.65f, kBoardStandoffHeightMm, 6u, 0.24f, {0.80f, 0.68f, 0.34f}, 0.28f, 0.88f, pid, kPi / 6.0f);
        break;
    case PartKind::Inductor:
        b.append_chamfered_box(part.center_mm, part.size_mm, 0.32f, 0.0f, part.color_rgb, 0.52f, 0.08f, pid);
        b.append_cylinder_y({cx, kBy + h - 0.15f, cz}, w * 0.34f, 0.36f, 16u, 0.08f, {0.20f, 0.21f, 0.23f}, 0.46f, 0.12f, pid);
        for (float sx : {-1.0f, 1.0f})
            b.append_chamfered_box({cx + sx * (w * 0.5f + 0.25f), kBy + 0.45f, cz}, {0.70f, 0.90f, d * 0.52f}, 0.10f, 0.0f, kSilver, 0.22f, 0.92f, pid);
        break;
    case PartKind::TantalumCap:
        b.append_chamfered_box({cx, kBy + h * 0.5f + 0.15f, cz}, {w - 0.5f, h - 0.15f, d}, 0.22f, 0.0f, part.color_rgb, 0.34f, 0.03f, pid);
        b.append_box({cx - (w - 0.5f) * 0.34f, kBy + h + 0.02f, cz}, {0.62f, 0.08f, d * 0.86f}, 0.0f, {0.58f, 0.36f, 0.06f}, 0.40f, 0.02f, pid);
        for (float sx : {-1.0f, 1.0f})
            b.append_chamfered_box({cx + sx * (w * 0.5f - 0.15f), kBy + h * 0.35f, cz}, {0.52f, h * 0.70f, d * 0.62f}, 0.08f, 0.0f, {0.84f, 0.86f, 0.89f}, 0.20f, 0.92f, pid);
        break;
    }
}

} // namespace

MeshData generate_zedboard_mesh() {
    MeshData mesh;
    mesh.vertices.reserve(48000u);
    mesh.indices.reserve(120000u);
    detail::MeshBuilder b{mesh};
    const float hw = kBoardWidthMm * 0.5f, hd = kBoardDepthMm * 0.5f;
    const auto perim = rounded_board_perimeter(hw, hd, 2.0f);
    auto push_range = [&](SubmeshKind kind, uint32_t off, uint32_t pid = 0u) {
        mesh.ranges.push_back({kind, off, static_cast<uint32_t>(mesh.indices.size()) - off, pid});
    };

    // 1. BoardTop
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i], &p1 = perim[(i + 1u) % perim.size()];
            b.append_oriented_tri({0.0f, kBy, 0.0f}, {p0.x, kBy, p0.y}, {p1.x, kBy, p1.y}, {0, 1, 0},
                                  {0.5f, 0.5f}, {(p0.x + hw) / (2.0f * hw), (p0.y + hd) / (2.0f * hd)},
                                  {(p1.x + hw) / (2.0f * hw), (p1.y + hd) / (2.0f * hd)},
                                  {0.055f, 0.302f, 0.212f}, 0.34f, 0.04f, 0u);
        }
        push_range(SubmeshKind::BoardTop, off);
    }

    // 2. DeskPlane
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        const float dy = -kBoardStandoffHeightMm;
        b.append_quad({-210.f, dy, -170.f}, {-210.f, dy, 170.f}, {210.f, dy, 170.f}, {210.f, dy, -170.f},
                      {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.10f, 0.11f, 0.13f}, 0.85f, 0.04f, 0u);
        push_range(SubmeshKind::DeskPlane, off);
    }

    // 3. StaticParts (layered PCB edge/bottom + parts + aux details)
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        constexpr Vec3 kBotMask{0.045f, 0.220f, 0.148f}, kFr4{0.235f, 0.310f, 0.205f}, kTopRim{0.052f, 0.265f, 0.180f};
        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i], &p1 = perim[(i + 1u) % perim.size()];
            const float dx = p1.x - p0.x, dz = p1.y - p0.y;
            if (dx * dx + dz * dz < 1e-8f) continue;
            b.append_oriented_tri({0, 0, 0}, {p1.x, 0, p1.y}, {p0.x, 0, p0.y}, {0, -1, 0}, {0.5f, 0.5f}, {0, 0}, {1, 0}, kBotMask, 0.45f, 0.04f, 0u);
            const Vec3 on = normalized({-dz, 0.0f, dx});
            const float y1 = 0.18f, y2 = kBy - 0.18f;
            b.append_quad({p0.x, y1, p0.y}, {p0.x, 0, p0.y}, {p1.x, 0, p1.y}, {p1.x, y1, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kBotMask, 0.46f, 0.04f, 0u);
            b.append_quad({p0.x, y2, p0.y}, {p0.x, y1, p0.y}, {p1.x, y1, p1.y}, {p1.x, y2, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kFr4, 0.62f, 0.02f, 0u);
            b.append_quad({p0.x, kBy, p0.y}, {p0.x, y2, p0.y}, {p1.x, y2, p1.y}, {p1.x, kBy, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kTopRim, 0.40f, 0.04f, 0u);
        }
        for (const auto& part : kBoardParts) build_part(b, part);
        for (const Vec2& c : std::array<Vec2, 2>{{{73.5f, 36.0f}, {33.5f, 26.0f}}}) {
            const Vec3 pos = mm_from_tl(c.x, c.y, kBy, 0.0f);
            b.append_box({pos.x, kBy + 0.22f, pos.z}, {5.0f, 0.44f, 3.2f}, 0.0f, {0.14f, 0.15f, 0.17f}, 0.50f, 0.04f, 0u);
            b.append_chamfered_box({pos.x, kBy + 0.72f, pos.z}, {4.8f, 0.70f, 3.0f}, 0.14f, 0.0f, kSilver, 0.20f, 0.92f, 0u);
        }
        for (int i = 0; i < 8; ++i) {
            const float x_tl = 39.2f + static_cast<float>(i) * 1.55f;
            b.append_smd_cap(mm_from_tl(x_tl, 54.4f, kBy, 0.55f), 0.72f, 0.55f, 1.35f, 0.0f, 0u, false);
            b.append_smd_cap(mm_from_tl(x_tl, 83.2f, kBy, 0.55f), 0.72f, 0.55f, 1.35f, 0.0f, 0u, false);
        }
        for (int i = 0; i < 6; ++i)
            b.append_smd_cap(mm_from_tl(33.5f, 32.5f + static_cast<float>(i) * 2.1f, kBy, 0.58f), 1.65f, 0.58f, 0.85f, 0.0f, 0u, (i % 3 == 0));
        push_range(SubmeshKind::StaticParts, off);
    }

    // 4. SwitchLever (8 user switches + SW8 power slider)
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::SlideSwitch && part.interactive) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            b.append_chamfered_box({0, 0, 0}, {2.75f, 1.95f, 4.10f}, 0.16f, 0.0f, {0.42f, 0.44f, 0.48f}, 0.36f, 0.05f, part.id);
            for (int r = -1; r <= 1; ++r)
                b.append_chamfered_box({0.0f, 1.04f, static_cast<float>(r) * 0.95f}, {2.35f, 0.24f, 0.36f}, 0.05f, 0.0f, kSteel, 0.32f, 0.08f, part.id);
            push_range(SubmeshKind::SwitchLever, off, part.id);
        }
    }
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        constexpr Vec3 kRed{0.62f, 0.11f, 0.12f};
        b.append_chamfered_box({0, 0, 0}, {3.6f, 1.9f, 3.0f}, 0.16f, 0.0f, kRed, 0.38f, 0.03f, pwr->id);
        for (int r = -1; r <= 1; ++r)
            b.append_box({static_cast<float>(r) * 0.85f, 1.0f, 0.0f}, {0.34f, 0.22f, 2.6f}, 0.0f, kRed * 0.85f, 0.42f, 0.03f, pwr->id);
        push_range(SubmeshKind::SwitchLever, off, pwr->id);
    }

    // 5. ButtonPlunger
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::TactButton) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            b.append_cylinder_y({0, 0, 0}, 1.72f, 1.75f, 18u, 0.24f, part.color_rgb, 0.38f, 0.03f, part.id);
            push_range(SubmeshKind::ButtonPlunger, off, part.id);
        }
    }

    // 6. OledGlass
    if (const PartSpec* oled = find_part_by_name("DISP1")) {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        const float y = kBy + 3.54f, gx = 13.0f, gz = 3.85f, cx = oled->center_mm.x + 0.8f;
        b.append_quad({cx - gx, y, oled->center_mm.z - gz}, {cx - gx, y, oled->center_mm.z + gz},
                      {cx + gx, y, oled->center_mm.z + gz}, {cx + gx, y, oled->center_mm.z - gz},
                      {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, oled->id);
        push_range(SubmeshKind::OledGlass, off, oled->id);
    }

    // 7. LedLens
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::LedSmd && part.emissive_index >= 0) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            if (part.variant == 0u)
                b.append_chamfered_box({part.center_mm.x, kBy + 0.74f, part.center_mm.z}, {1.42f, 0.62f, 1.12f}, 0.16f, 0.0f, part.color_rgb, 0.12f, 0.04f, part.id);
            else
                b.append_chamfered_box(part.center_mm, part.size_mm, 0.18f, 0.0f, part.color_rgb, 0.14f, 0.04f, part.id);
            push_range(SubmeshKind::LedLens, off, part.id);
        }
    }
    return mesh;
}

uint64_t hash_mesh(const MeshData& mesh) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(static_cast<uint64_t>(mesh.vertices.size()), h);
    h = fnv1a64_val(static_cast<uint64_t>(mesh.indices.size()), h);
    h = fnv1a64_val(static_cast<uint64_t>(mesh.ranges.size()), h);
    for (const auto& v : mesh.vertices) {
        h = fnv1a64_float(v.pos.x, h); h = fnv1a64_float(v.pos.y, h); h = fnv1a64_float(v.pos.z, h);
        h = fnv1a64_float(v.normal.x, h); h = fnv1a64_float(v.normal.y, h); h = fnv1a64_float(v.normal.z, h);
        h = fnv1a64_float(v.uv.x, h); h = fnv1a64_float(v.uv.y, h);
        h = fnv1a64_float(v.color.x, h); h = fnv1a64_float(v.color.y, h); h = fnv1a64_float(v.color.z, h);
        h = fnv1a64_float(v.roughness, h); h = fnv1a64_float(v.metallic, h);
        h = fnv1a64_val(v.part_id, h);
    }
    for (uint32_t idx : mesh.indices) h = fnv1a64_val(idx, h);
    for (const auto& r : mesh.ranges) {
        h = fnv1a64_val(static_cast<uint8_t>(r.kind), h);
        h = fnv1a64_val(r.index_offset, h);
        h = fnv1a64_val(r.index_count, h);
        h = fnv1a64_val(r.owner_part_id, h);
    }
    return h;
}

} // namespace vzlab::bench::d3d
