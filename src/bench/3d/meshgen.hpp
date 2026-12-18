#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vzlab::bench::d3d {

struct Vertex {
    Vec3 pos{};
    Vec3 normal{};
    Vec2 uv{};
    Vec3 color{};
    float roughness{0.5f};
    float metallic{0.0f};
    uint32_t part_id{0u};
};

enum class SubmeshKind : uint8_t {
    BoardTop = 0,
    StaticParts,
    SwitchLever,
    ButtonPlunger,
    OledGlass,
    DeskPlane,
    LedLens,
};

struct DrawRange {
    SubmeshKind kind{SubmeshKind::StaticParts};
    uint32_t index_offset{0u};
    uint32_t index_count{0u};
    uint32_t owner_part_id{0u};
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<DrawRange> ranges;

    uint32_t total_triangles() const noexcept {
        return static_cast<uint32_t>(indices.size() / 3u);
    }
};

namespace detail {

struct MeshBuilder {
    MeshData& mesh;

    static Vec3 transform_local(const Vec3& p, const Vec3& center, float yaw_deg) noexcept {
        if (yaw_deg == 0.0f) {
            return center + p;
        }
        const float rad = yaw_deg * kDegToRad;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        return {
            center.x + p.x * c + p.z * s,
            center.y + p.y,
            center.z - p.x * s + p.z * c,
        };
    }

    static Vec3 rotate_local_dir(const Vec3& d, float yaw_deg) noexcept {
        if (yaw_deg == 0.0f) {
            return d;
        }
        const float rad = yaw_deg * kDegToRad;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        return {d.x * c + d.z * s, d.y, -d.x * s + d.z * c};
    }

    void append_oriented_tri(
        const Vec3& p0,
        const Vec3& p1,
        const Vec3& p2,
        const Vec3& n,
        const Vec2& uv0,
        const Vec2& uv1,
        const Vec2& uv2,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const Vec3 un = normalized(n);
        const Vec3 gn = cross(p1 - p0, p2 - p0);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        if (dot(gn, un) < 0.0f) {
            mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p2, un, uv2, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p1, un, uv1, color, roughness, metallic, part_id});
        } else {
            mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p1, un, uv1, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p2, un, uv2, color, roughness, metallic, part_id});
        }
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 1u);
        mesh.indices.push_back(base + 2u);
    }

    void append_quad(
        const Vec3& p0,
        const Vec3& p1,
        const Vec3& p2,
        const Vec3& p3,
        const Vec3& n,
        const Vec2& uv0,
        const Vec2& uv1,
        const Vec2& uv2,
        const Vec2& uv3,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const Vec3 un = normalized(n);
        const Vec3 gn = cross(p1 - p0, p2 - p0);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        if (dot(gn, un) < 0.0f) {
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
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 1u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 3u);
    }

    void append_box(
        const Vec3& center,
        const Vec3& size,
        float yaw_deg,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const float hx = size.x * 0.5f;
        const float hy = size.y * 0.5f;
        const float hz = size.z * 0.5f;

        auto pt = [&](float x, float y, float z) {
            return transform_local({x, y, z}, center, yaw_deg);
        };
        auto dir = [&](float x, float y, float z) {
            return rotate_local_dir({x, y, z}, yaw_deg);
        };

        append_quad(
            pt(-hx, hy, -hz), pt(-hx, hy, hz), pt(hx, hy, hz), pt(hx, hy, -hz),
            dir(0.0f, 1.0f, 0.0f), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(-hx, -hy, hz), pt(-hx, -hy, -hz), pt(hx, -hy, -hz), pt(hx, -hy, hz),
            dir(0.0f, -1.0f, 0.0f), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(hx, hy, hz), pt(hx, -hy, hz), pt(hx, -hy, -hz), pt(hx, hy, -hz),
            dir(1.0f, 0.0f, 0.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(-hx, hy, -hz), pt(-hx, -hy, -hz), pt(-hx, -hy, hz), pt(-hx, hy, hz),
            dir(-1.0f, 0.0f, 0.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(-hx, hy, hz), pt(-hx, -hy, hz), pt(hx, -hy, hz), pt(hx, hy, hz),
            dir(0.0f, 0.0f, 1.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(hx, hy, -hz), pt(hx, -hy, -hz), pt(-hx, -hy, -hz), pt(-hx, hy, -hz),
            dir(0.0f, 0.0f, -1.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
    }

    /// True 3-axis chamfered/beveled box (44 triangles: 6 faces, 12 beveled edges, 8 corners)
    void append_chamfered_box(
        const Vec3& center,
        const Vec3& size,
        float bevel,
        float yaw_deg,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const float hx = size.x * 0.5f;
        const float hy = size.y * 0.5f;
        const float hz = size.z * 0.5f;
        const float b = std::min({bevel, hx * 0.42f, hy * 0.42f, hz * 0.42f});
        if (b <= 1e-4f) {
            append_box(center, size, yaw_deg, color, roughness, metallic, part_id);
            return;
        }
        const float ix = hx - b;
        const float iy = hy - b;
        const float iz = hz - b;

        auto pt = [&](float x, float y, float z) {
            return transform_local({x, y, z}, center, yaw_deg);
        };
        auto dir = [&](const Vec3& v) {
            return normalized(rotate_local_dir(v, yaw_deg));
        };

        // 6 main planar faces
        append_quad(pt(-ix, hy, -iz), pt(-ix, hy, iz), pt(ix, hy, iz), pt(ix, hy, -iz),
                    dir({0.0f, 1.0f, 0.0f}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                    color, roughness, metallic, part_id);
        append_quad(pt(-ix, -hy, iz), pt(-ix, -hy, -iz), pt(ix, -hy, -iz), pt(ix, -hy, iz),
                    dir({0.0f, -1.0f, 0.0f}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                    color, roughness, metallic, part_id);
        append_quad(pt(hx, iy, iz), pt(hx, -iy, iz), pt(hx, -iy, -iz), pt(hx, iy, -iz),
                    dir({1.0f, 0.0f, 0.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
        append_quad(pt(-hx, iy, -iz), pt(-hx, -iy, -iz), pt(-hx, -iy, iz), pt(-hx, iy, iz),
                    dir({-1.0f, 0.0f, 0.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
        append_quad(pt(-ix, iy, hz), pt(-ix, -iy, hz), pt(ix, -iy, hz), pt(ix, iy, hz),
                    dir({0.0f, 0.0f, 1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
        append_quad(pt(ix, iy, -hz), pt(ix, -iy, -hz), pt(-ix, -iy, -hz), pt(-ix, iy, -hz),
                    dir({0.0f, 0.0f, -1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);

        // 4 X-parallel beveled edges (sy, sz in {-1, +1})
        for (float sy : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                append_quad(
                    pt(-ix, sy * hy, sz * iz),
                    pt(-ix, sy * iy, sz * hz),
                    pt(ix, sy * iy, sz * hz),
                    pt(ix, sy * hy, sz * iz),
                    dir({0.0f, sy, sz}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                    color, roughness, metallic, part_id);
            }
        }
        // 4 Z-parallel beveled edges (sx, sy in {-1, +1})
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                append_quad(
                    pt(sx * ix, sy * hy, -iz),
                    pt(sx * ix, sy * hy, iz),
                    pt(sx * hx, sy * iy, iz),
                    pt(sx * hx, sy * iy, -iz),
                    dir({sx, sy, 0.0f}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                    color, roughness, metallic, part_id);
            }
        }
        // 4 Y-parallel vertical beveled edges (sx, sz in {-1, +1})
        for (float sx : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                append_quad(
                    pt(sx * hx, iy, sz * iz),
                    pt(sx * hx, -iy, sz * iz),
                    pt(sx * ix, -iy, sz * hz),
                    pt(sx * ix, iy, sz * hz),
                    dir({sx, 0.0f, sz}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
            }
        }

        // 8 corner bevel triangles
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                for (float sz : {-1.0f, 1.0f}) {
                    const Vec3 vx = pt(sx * hx, sy * iy, sz * iz);
                    const Vec3 vy = pt(sx * ix, sy * hy, sz * iz);
                    const Vec3 vz = pt(sx * ix, sy * iy, sz * hz);
                    append_oriented_tri(
                        vx, vy, vz, dir({sx, sy, sz}),
                        {0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f},
                        color, roughness, metallic, part_id);
                }
            }
        }
    }

    void append_cylinder_y(
        const Vec3& center,
        float radius,
        float height,
        uint32_t segments,
        float bevel,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id,
        float phase_rad = 0.0f) {
        const uint32_t segs = std::max(segments, 6u);
        const float hy = height * 0.5f;
        const float b = std::min({bevel, radius * 0.35f, hy * 0.40f});
        const float r_cap = radius - b;
        const float y_inner = hy - b;

        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = phase_rad + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = phase_rad + (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 p0_t{center.x + radius * c0, center.y + y_inner, center.z + radius * s0};
            const Vec3 p1_t{center.x + radius * c1, center.y + y_inner, center.z + radius * s1};
            const Vec3 p0_b{center.x + radius * c0, center.y - y_inner, center.z + radius * s0};
            const Vec3 p1_b{center.x + radius * c1, center.y - y_inner, center.z + radius * s1};
            const Vec3 side_n = normalized({c0 + c1, 0.0f, s0 + s1});

            append_quad(
                p0_t, p0_b, p1_b, p1_t, side_n,
                {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                color, roughness, metallic, part_id);

            const Vec3 c0_t{center.x + r_cap * c0, center.y + hy, center.z + r_cap * s0};
            const Vec3 c1_t{center.x + r_cap * c1, center.y + hy, center.z + r_cap * s1};
            const Vec3 c0_b{center.x + r_cap * c0, center.y - hy, center.z + r_cap * s0};
            const Vec3 c1_b{center.x + r_cap * c1, center.y - hy, center.z + r_cap * s1};

            if (b > 1e-4f) {
                const Vec3 tn = normalized({side_n.x, 1.0f, side_n.z});
                const Vec3 bn = normalized({side_n.x, -1.0f, side_n.z});
                append_quad(
                    c0_t, p0_t, p1_t, c1_t, tn,
                    {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
                append_quad(
                    p0_b, c0_b, c1_b, p1_b, bn,
                    {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                    color, roughness, metallic, part_id);
            }

            append_oriented_tri(
                {center.x, center.y + hy, center.z}, c1_t, c0_t, {0.0f, 1.0f, 0.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0},
                color, roughness, metallic, part_id);
            append_oriented_tri(
                {center.x, center.y - hy, center.z}, c0_b, c1_b, {0.0f, -1.0f, 0.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1},
                color, roughness, metallic, part_id);
        }
    }

    void append_cylinder_z(
        const Vec3& center,
        float radius,
        float depth,
        uint32_t segments,
        float bevel,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id,
        float phase_rad = 0.0f) {
        const uint32_t segs = std::max(segments, 6u);
        const float hz = depth * 0.5f;
        const float b = std::min({bevel, radius * 0.35f, hz * 0.40f});
        const float r_cap = radius - b;
        const float z_inner = hz - b;

        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = phase_rad + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = phase_rad + (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 p0_f{center.x + radius * c0, center.y + radius * s0, center.z - z_inner};
            const Vec3 p1_f{center.x + radius * c1, center.y + radius * s1, center.z - z_inner};
            const Vec3 p0_r{center.x + radius * c0, center.y + radius * s0, center.z + z_inner};
            const Vec3 p1_r{center.x + radius * c1, center.y + radius * s1, center.z + z_inner};
            const Vec3 side_n = normalized({c0 + c1, s0 + s1, 0.0f});

            append_quad(
                p0_f, p1_f, p1_r, p0_r, side_n,
                {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                color, roughness, metallic, part_id);

            const Vec3 c0_f{center.x + r_cap * c0, center.y + r_cap * s0, center.z - hz};
            const Vec3 c1_f{center.x + r_cap * c1, center.y + r_cap * s1, center.z - hz};
            const Vec3 c0_r{center.x + r_cap * c0, center.y + r_cap * s0, center.z + hz};
            const Vec3 c1_r{center.x + r_cap * c1, center.y + r_cap * s1, center.z + hz};

            if (b > 1e-4f) {
                append_quad(
                    c0_f, c1_f, p1_f, p0_f, normalized({side_n.x, side_n.y, -1.0f}),
                    {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                    color, roughness, metallic, part_id);
                append_quad(
                    p0_r, p1_r, c1_r, c0_r, normalized({side_n.x, side_n.y, 1.0f}),
                    {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                    color, roughness, metallic, part_id);
            }

            append_oriented_tri(
                {center.x, center.y, center.z - hz}, c0_f, c1_f, {0.0f, 0.0f, -1.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1},
                color, roughness, metallic, part_id);
            append_oriented_tri(
                {center.x, center.y, center.z + hz}, c1_r, c0_r, {0.0f, 0.0f, 1.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0},
                color, roughness, metallic, part_id);
        }
    }

    void append_cylinder_x(
        const Vec3& center,
        float radius,
        float length,
        uint32_t segments,
        float bevel,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const uint32_t segs = std::max(segments, 6u);
        const float hx = length * 0.5f;
        const float b = std::min({bevel, radius * 0.35f, hx * 0.40f});
        const float r_cap = radius - b;
        const float x_inner = hx - b;

        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 p0_l{center.x - x_inner, center.y + radius * c0, center.z + radius * s0};
            const Vec3 p1_l{center.x - x_inner, center.y + radius * c1, center.z + radius * s1};
            const Vec3 p0_r{center.x + x_inner, center.y + radius * c0, center.z + radius * s0};
            const Vec3 p1_r{center.x + x_inner, center.y + radius * c1, center.z + radius * s1};
            const Vec3 side_n = normalized({0.0f, c0 + c1, s0 + s1});

            append_quad(
                p0_l, p0_r, p1_r, p1_l, side_n,
                {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                color, roughness, metallic, part_id);

            const Vec3 c0_l{center.x - hx, center.y + r_cap * c0, center.z + r_cap * s0};
            const Vec3 c1_l{center.x - hx, center.y + r_cap * c1, center.z + r_cap * s1};
            const Vec3 c0_r{center.x + hx, center.y + r_cap * c0, center.z + r_cap * s0};
            const Vec3 c1_r{center.x + hx, center.y + r_cap * c1, center.z + r_cap * s1};

            if (b > 1e-4f) {
                append_quad(
                    c0_l, p0_l, p1_l, c1_l, normalized({-1.0f, side_n.y, side_n.z}),
                    {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                    color, roughness, metallic, part_id);
                append_quad(
                    p0_r, c0_r, c1_r, p1_r, normalized({1.0f, side_n.y, side_n.z}),
                    {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                    color, roughness, metallic, part_id);
            }

            append_oriented_tri(
                {center.x - hx, center.y, center.z}, c0_l, c1_l, {-1.0f, 0.0f, 0.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1},
                color, roughness, metallic, part_id);
            append_oriented_tri(
                {center.x + hx, center.y, center.z}, c1_r, c0_r, {1.0f, 0.0f, 0.0f},
                {0.5f, 0.5f}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0},
                color, roughness, metallic, part_id);
        }
    }

    /// Hollow cylindrical ring along Y (mounting hole ENIG pads, tact switch collars)
    void append_hollow_cylinder_y(
        const Vec3& center,
        float r_outer,
        float r_inner,
        float height,
        uint32_t segments,
        const Vec3& outer_col,
        const Vec3& inner_col,
        float outer_rough,
        float outer_metal,
        float inner_rough,
        float inner_metal,
        uint32_t part_id) {
        const uint32_t segs = std::max(segments, 8u);
        const float hy = height * 0.5f;
        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 o0_t{center.x + r_outer * c0, center.y + hy, center.z + r_outer * s0};
            const Vec3 o1_t{center.x + r_outer * c1, center.y + hy, center.z + r_outer * s1};
            const Vec3 o0_b{center.x + r_outer * c0, center.y - hy, center.z + r_outer * s0};
            const Vec3 o1_b{center.x + r_outer * c1, center.y - hy, center.z + r_outer * s1};

            const Vec3 i0_t{center.x + r_inner * c0, center.y + hy, center.z + r_inner * s0};
            const Vec3 i1_t{center.x + r_inner * c1, center.y + hy, center.z + r_inner * s1};
            const Vec3 i0_b{center.x + r_inner * c0, center.y - hy, center.z + r_inner * s0};
            const Vec3 i1_b{center.x + r_inner * c1, center.y - hy, center.z + r_inner * s1};

            const Vec3 out_n = normalized({c0 + c1, 0.0f, s0 + s1});
            append_quad(o0_t, o0_b, o1_b, o1_t, out_n,
                        {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                        outer_col, outer_rough, outer_metal, part_id);
            append_quad(i0_t, i1_t, i1_b, i0_b, -out_n,
                        {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                        inner_col, inner_rough, inner_metal, part_id);
            append_quad(i0_t, o0_t, o1_t, i1_t, {0.0f, 1.0f, 0.0f},
                        {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                        outer_col, outer_rough, outer_metal, part_id);
            append_quad(o0_b, i0_b, i1_b, o1_b, {0.0f, -1.0f, 0.0f},
                        {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                        outer_col, outer_rough, outer_metal, part_id);
        }
    }

    /// Hollow cylindrical bore along Z (facing -Z board edge: 3.5 mm audio jacks & 12V barrel jack)
    void append_hollow_cylinder_z(
        const Vec3& center,
        float r_outer,
        float r_inner,
        float depth,
        uint32_t segments,
        const Vec3& outer_col,
        const Vec3& inner_col,
        float outer_rough,
        float outer_metal,
        uint32_t part_id,
        bool cap_back_bore = true) {
        const uint32_t segs = std::max(segments, 10u);
        const float hz = depth * 0.5f;
        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 o0_f{center.x + r_outer * c0, center.y + r_outer * s0, center.z - hz};
            const Vec3 o1_f{center.x + r_outer * c1, center.y + r_outer * s1, center.z - hz};
            const Vec3 o0_r{center.x + r_outer * c0, center.y + r_outer * s0, center.z + hz};
            const Vec3 o1_r{center.x + r_outer * c1, center.y + r_outer * s1, center.z + hz};

            const Vec3 i0_f{center.x + r_inner * c0, center.y + r_inner * s0, center.z - hz};
            const Vec3 i1_f{center.x + r_inner * c1, center.y + r_inner * s1, center.z - hz};
            const Vec3 i0_r{center.x + r_inner * c0, center.y + r_inner * s0, center.z + hz};
            const Vec3 i1_r{center.x + r_inner * c1, center.y + r_inner * s1, center.z + hz};

            const Vec3 out_n = normalized({c0 + c1, s0 + s1, 0.0f});
            append_quad(o0_f, o1_f, o1_r, o0_r, out_n,
                        {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                        outer_col, outer_rough, outer_metal, part_id);
            append_quad(i0_f, i0_r, i1_r, i1_f, -out_n,
                        {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                        inner_col, 0.55f, 0.25f, part_id);
            // Front rim (-Z)
            append_quad(o0_f, i0_f, i1_f, o1_f, {0.0f, 0.0f, -1.0f},
                        {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                        outer_col, outer_rough, outer_metal, part_id);
            // Rear rim (+Z)
            append_quad(i0_r, o0_r, o1_r, i1_r, {0.0f, 0.0f, 1.0f},
                        {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                        outer_col, outer_rough, outer_metal, part_id);
            if (cap_back_bore) {
                append_oriented_tri(
                    {center.x, center.y, center.z + hz - 0.1f}, i0_r, i1_r, {0.0f, 0.0f, -1.0f},
                    {0.5f, 0.5f}, {0.0f, 0.0f}, {1.0f, 0.0f},
                    {0.03f, 0.03f, 0.04f}, 0.85f, 0.0f, part_id);
            }
        }
    }

    /// Trapezoidal metallic shell facing -Z (DE-15 VGA D-sub & HDMI receptacle)
    void append_trapezoid_shell_z(
        const Vec3& center,
        float w_top,
        float w_bot,
        float h,
        float depth,
        float wall,
        float yaw_deg,
        const Vec3& shell_col,
        const Vec3& cavity_col,
        float shell_rough,
        float shell_metal,
        uint32_t part_id) {
        const float hy = h * 0.5f;
        const float hz = depth * 0.5f;
        const float wt = w_top * 0.5f;
        const float wb = w_bot * 0.5f;
        const float iwt = std::max(0.2f, wt - wall);
        const float iwb = std::max(0.2f, wb - wall);
        const float ihy = std::max(0.2f, hy - wall);

        // 4 outer corners: TL, TR, BR, BL in XY plane
        const std::array<Vec2, 4> out_c{{{-wt, hy}, {wt, hy}, {wb, -hy}, {-wb, -hy}}};
        const std::array<Vec2, 4> in_c{{{-iwt, ihy}, {iwt, ihy}, {iwb, -ihy}, {-iwb, -ihy}}};

        auto pt = [&](float x, float y, float z) {
            return transform_local({x, y, z}, center, yaw_deg);
        };
        auto dir = [&](const Vec3& v) {
            return normalized(rotate_local_dir(v, yaw_deg));
        };

        for (std::size_t i = 0; i < 4u; ++i) {
            const std::size_t j = (i + 1u) % 4u;
            const Vec2 o0 = out_c[i];
            const Vec2 o1 = out_c[j];
            const Vec2 n0 = in_c[i];
            const Vec2 n1 = in_c[j];

            // Outward normal in XY plane for edge o0 -> o1 (CW in XY => outward = (-(o1.y-o0.y), o1.x-o0.x))
            const Vec3 out_n = dir({-(o1.y - o0.y), (o1.x - o0.x), 0.0f});
            const Vec3 in_n = -out_n;

            // Outer wall
            append_quad(
                pt(o0.x, o0.y, -hz), pt(o1.x, o1.y, -hz), pt(o1.x, o1.y, hz), pt(o0.x, o0.y, hz),
                out_n, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f},
                shell_col, shell_rough, shell_metal, part_id);
            // Inner cavity wall
            append_quad(
                pt(n0.x, n0.y, -hz), pt(n0.x, n0.y, hz - wall), pt(n1.x, n1.y, hz - wall), pt(n1.x, n1.y, -hz),
                in_n, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                cavity_col, 0.65f, 0.15f, part_id);
            // Front lip (-Z)
            append_quad(
                pt(o0.x, o0.y, -hz), pt(n0.x, n0.y, -hz), pt(n1.x, n1.y, -hz), pt(o1.x, o1.y, -hz),
                dir({0.0f, 0.0f, -1.0f}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                shell_col, shell_rough, shell_metal, part_id);
        }

        // Recessed inner backplate facing -Z
        append_quad(
            pt(in_c[0].x, in_c[0].y, hz - wall),
            pt(in_c[3].x, in_c[3].y, hz - wall),
            pt(in_c[2].x, in_c[2].y, hz - wall),
            pt(in_c[1].x, in_c[1].y, hz - wall),
            dir({0.0f, 0.0f, -1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            cavity_col, 0.72f, 0.02f, part_id);

        // Rear sealed wall facing +Z
        append_quad(
            pt(out_c[1].x, out_c[1].y, hz),
            pt(out_c[2].x, out_c[2].y, hz),
            pt(out_c[3].x, out_c[3].y, hz),
            pt(out_c[0].x, out_c[0].y, hz),
            dir({0.0f, 0.0f, 1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            shell_col, shell_rough, shell_metal, part_id);
    }

    /// Generate 2D perimeter points of a rounded-corner board (CCW looking down from +Y)
    static std::vector<Vec2> rounded_board_perimeter(float hw, float hd, float radius, int segs_per_corner = 6) {
        std::vector<Vec2> pts;
        pts.reserve(static_cast<std::size_t>(segs_per_corner + 1) * 4u);
        const float r = std::min({radius, hw * 0.25f, hd * 0.25f});
        struct Corner {
            float cx, cz, a0, a1;
        };
        // Angles in XZ where (cx + r*cos(a), cz + r*sin(a)) traces CCW viewed from +Y:
        // (+X,+Z) -> (+X,-Z) -> (-X,-Z) -> (-X,+Z)
        const std::array<Corner, 4> corners{{
            {hw - r, hd - r, 0.5f * kPi, 0.0f},
            {hw - r, -hd + r, 0.0f, -0.5f * kPi},
            {-hw + r, -hd + r, -0.5f * kPi, -kPi},
            {-hw + r, hd - r, kPi, 0.5f * kPi},
        }};
        for (const auto& c : corners) {
            for (int i = 0; i <= segs_per_corner; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(segs_per_corner);
                const float a = c.a0 + (c.a1 - c.a0) * t;
                pts.push_back({c.cx + r * std::cos(a), c.cz + r * std::sin(a)});
            }
        }
        return pts;
    }

    void append_rounded_board_top(float hw, float hd, float radius) {
        const auto perim = rounded_board_perimeter(hw, hd, radius, 6);
        const Vec3 pcb_col{0.055f, 0.302f, 0.212f};
        const Vec3 center_pt{0.0f, kBoardThicknessMm, 0.0f};
        const Vec2 center_uv{0.5f, 0.5f};

        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i];
            const Vec2& p1 = perim[(i + 1u) % perim.size()];
            const Vec2 uv0{(p0.x + hw) / (2.0f * hw), (p0.y + hd) / (2.0f * hd)};
            const Vec2 uv1{(p1.x + hw) / (2.0f * hw), (p1.y + hd) / (2.0f * hd)};
            append_oriented_tri(
                center_pt, {p0.x, kBoardThicknessMm, p0.y}, {p1.x, kBoardThicknessMm, p1.y},
                {0.0f, 1.0f, 0.0f}, center_uv, uv0, uv1,
                pcb_col, 0.34f, 0.04f, 0u);
        }
    }

    void append_rounded_board_body(float hw, float hd, float radius) {
        const auto perim = rounded_board_perimeter(hw, hd, radius, 6);
        const Vec3 bot_mask{0.045f, 0.220f, 0.148f};
        const Vec3 fr4_core{0.235f, 0.310f, 0.205f}; // Layered fiberglass FR-4 substrate edge
        const Vec3 top_rim{0.052f, 0.265f, 0.180f};
        const Vec3 center_bot{0.0f, 0.0f, 0.0f};

        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i];
            const Vec2& p1 = perim[(i + 1u) % perim.size()];
            const float dx = p1.x - p0.x;
            const float dz = p1.y - p0.y;
            if (dx * dx + dz * dz < 1e-8f) {
                continue;
            }
            // Bottom cap triangle
            append_oriented_tri(
                center_bot, {p1.x, 0.0f, p1.y}, {p0.x, 0.0f, p0.y},
                {0.0f, -1.0f, 0.0f}, {0.5f, 0.5f}, {0.0f, 0.0f}, {1.0f, 0.0f},
                bot_mask, 0.45f, 0.04f, 0u);

            // Outward horizontal edge normal (perim is CCW from +Y => tangent (dx,dz), outward = (-dz, dx))
            const Vec3 out_n = normalized({-dz, 0.0f, dx});
            const float y0 = 0.0f;
            const float y1 = 0.18f;
            const float y2 = kBoardThicknessMm - 0.18f;
            const float y3 = kBoardThicknessMm;

            // Lower solder mask band
            append_quad(
                {p0.x, y1, p0.y}, {p0.x, y0, p0.y}, {p1.x, y0, p1.y}, {p1.x, y1, p1.y},
                out_n, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                bot_mask, 0.46f, 0.04f, 0u);
            // Middle FR-4 glass-epoxy laminate core
            append_quad(
                {p0.x, y2, p0.y}, {p0.x, y1, p0.y}, {p1.x, y1, p1.y}, {p1.x, y2, p1.y},
                out_n, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                fr4_core, 0.62f, 0.02f, 0u);
            // Upper solder mask rim
            append_quad(
                {p0.x, y3, p0.y}, {p0.x, y2, p0.y}, {p1.x, y2, p1.y}, {p1.x, y3, p1.y},
                out_n, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                top_rim, 0.40f, 0.04f, 0u);
        }
    }

    void append_smd_cap(
        const Vec3& center,
        float len_x,
        float h_y,
        float wid_z,
        float yaw_deg,
        uint32_t part_id,
        bool is_resistor = false) {
        const Vec3 body_col = is_resistor ? Vec3{0.12f, 0.13f, 0.15f} : Vec3{0.68f, 0.56f, 0.36f};
        const Vec3 silver{0.82f, 0.84f, 0.87f};
        const float term_w = len_x * 0.23f;
        const float mid_w = len_x - 2.0f * term_w;

        append_box(center, {mid_w, h_y, wid_z}, yaw_deg, body_col, is_resistor ? 0.55f : 0.38f, 0.04f, part_id);
        const float off = mid_w * 0.5f + term_w * 0.5f;
        append_box(
            transform_local({-off, 0.0f, 0.0f}, center, yaw_deg),
            {term_w, h_y * 1.03f, wid_z * 1.03f}, yaw_deg, silver, 0.22f, 0.90f, part_id);
        append_box(
            transform_local({off, 0.0f, 0.0f}, center, yaw_deg),
            {term_w, h_y * 1.03f, wid_z * 1.03f}, yaw_deg, silver, 0.22f, 0.90f, part_id);
    }

    // ---- Photorealistic Rev D Hero Component Builders ----

    void append_zynq_heatsink(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 bga_sub{0.07f, 0.28f, 0.18f};
        const Vec3 die_pkg{0.11f, 0.12f, 0.14f};
        const Vec3 anod_alu{0.12f, 0.13f, 0.155f}; // Dark anodized aluminum (#17191D linear-friendly)

        // BGA dark-green substrate + molded silicon package
        append_chamfered_box(
            {part.center_mm.x, by + 0.45f, part.center_mm.z},
            {part.size_mm.x, 0.90f, part.size_mm.z}, 0.15f, part.yaw_deg,
            bga_sub, 0.38f, 0.05f, part.id);
        append_chamfered_box(
            {part.center_mm.x, by + 1.45f, part.center_mm.z},
            {part.size_mm.x - 1.8f, 1.10f, part.size_mm.z - 1.8f}, 0.20f, part.yaw_deg,
            die_pkg, 0.44f, 0.04f, part.id);

        // Anodized heatsink baseplate
        const float base_h = 1.75f;
        append_chamfered_box(
            {part.center_mm.x, by + 2.0f + base_h * 0.5f, part.center_mm.z},
            {19.0f, base_h, 19.0f}, 0.22f, part.yaw_deg,
            anod_alu, 0.34f, 0.78f, part.id);

        // 7x7 = 49 beveled square pin fins catching studio IBL across every fin tip
        constexpr int kGrid = 7;
        const float fin_h = part.size_mm.y - (2.0f + base_h);
        const float fin_w = 1.62f;
        const float pitch = 2.66f;
        const float fin_y = by + 2.0f + base_h + fin_h * 0.5f;
        for (int rz = 0; rz < kGrid; ++rz) {
            const float fz = part.center_mm.z + (static_cast<float>(rz) - 3.0f) * pitch;
            for (int cx = 0; cx < kGrid; ++cx) {
                const float fx = part.center_mm.x + (static_cast<float>(cx) - 3.0f) * pitch;
                append_chamfered_box(
                    {fx, fin_y, fz},
                    {fin_w, fin_h, fin_w}, 0.18f, 0.0f,
                    anod_alu, 0.32f, 0.78f, part.id);
            }
        }

        // 4 diagonal 45-deg rotated SMD ceramic decoupling capacitor banks framing all 4 corners (C140..C249)
        struct CapBank {
            float dx;
            float dz;
            float yaw;
        };
        constexpr std::array<CapBank, 4> kBanks{{
            {-13.6f, -13.6f,  45.0f},
            { 13.6f, -13.6f, -45.0f},
            {-13.6f,  13.6f, -45.0f},
            { 13.6f,  13.6f,  45.0f},
        }};
        for (const auto& bank : kBanks) {
            const Vec3 bc{part.center_mm.x + bank.dx, by + 0.32f, part.center_mm.z + bank.dz};
            for (int row = 0; row < 2; ++row) {
                const float lz = (static_cast<float>(row) - 0.5f) * 2.1f;
                for (int col = 0; col < 6; ++col) {
                    const float lx = (static_cast<float>(col) - 2.5f) * 1.45f;
                    const Vec3 cpos = transform_local({lx, 0.0f, lz}, bc, bank.yaw);
                    append_smd_cap(cpos, 0.75f, 0.60f, 1.35f, bank.yaw, 0u, false);
                }
            }
        }
    }

    void append_fmc_lpc(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 matte_blk{0.10f, 0.115f, 0.135f};
        const Vec3 dark_cavity{0.03f, 0.035f, 0.042f};
        const Vec3 silver{0.82f, 0.84f, 0.87f};
        const Vec3 cream{0.88f, 0.86f, 0.80f};

        // Main chamfered matte-black body lower skirt
        append_chamfered_box(
            {part.center_mm.x, by + 2.4f, part.center_mm.z},
            {w, 4.8f, d}, 0.25f, part.yaw_deg, matte_blk, 0.42f, 0.04f, part.id);

        // Raised perimeter walls framing dual contact trenches
        const float wall_h = h - 4.4f;
        const float wall_y = by + 4.4f + wall_h * 0.5f;
        const float side_t = 1.55f;
        const float end_t = 2.8f;
        append_chamfered_box(
            {part.center_mm.x - w * 0.5f + side_t * 0.5f, wall_y, part.center_mm.z},
            {side_t, wall_h, d}, 0.18f, 0.0f, matte_blk, 0.42f, 0.04f, part.id);
        append_chamfered_box(
            {part.center_mm.x + w * 0.5f - side_t * 0.5f, wall_y, part.center_mm.z},
            {side_t, wall_h, d}, 0.18f, 0.0f, matte_blk, 0.42f, 0.04f, part.id);
        append_chamfered_box(
            {part.center_mm.x, wall_y, part.center_mm.z - d * 0.5f + end_t * 0.5f},
            {w - 2.0f * side_t + 0.1f, wall_h, end_t}, 0.18f, 0.0f, matte_blk, 0.42f, 0.04f, part.id);
        append_chamfered_box(
            {part.center_mm.x, wall_y, part.center_mm.z + d * 0.5f - end_t * 0.5f},
            {w - 2.0f * side_t + 0.1f, wall_h, end_t}, 0.18f, 0.0f, matte_blk, 0.42f, 0.04f, part.id);

        // Center dividing island + dark recessed channel floors
        append_box(
            {part.center_mm.x, by + 4.55f, part.center_mm.z},
            {w - 2.0f * side_t, 0.35f, d - 2.0f * end_t}, 0.0f, dark_cavity, 0.78f, 0.02f, part.id);
        append_chamfered_box(
            {part.center_mm.x, wall_y - 0.15f, part.center_mm.z},
            {1.45f, wall_h - 0.3f, d - 2.0f * end_t - 0.6f}, 0.14f, 0.0f, matte_blk, 0.40f, 0.04f, part.id);

        // 2x40 gleaming parallel high-density silver contact bars inside the twin channels
        constexpr int kRows = 40;
        const float span_z = d - 2.0f * end_t - 2.8f;
        for (int i = 0; i < kRows; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kRows - 1);
            const float pz = part.center_mm.z - span_z * 0.5f + t * span_z;
            for (float sx : {-2.25f, 2.25f}) {
                append_box(
                    {part.center_mm.x + sx, by + h - 1.35f, pz},
                    {2.35f, 2.1f, 0.38f}, 0.0f, silver, 0.22f, 0.90f, part.id);
            }
        }

        // Brushed stainless-steel retaining end clips
        for (float sz : {-1.0f, 1.0f}) {
            const float cz = part.center_mm.z + sz * (d * 0.5f + 0.45f);
            append_chamfered_box(
                {part.center_mm.x, by + 1.8f, cz},
                {w * 0.72f, 3.6f, 0.95f}, 0.12f, 0.0f, silver, 0.26f, 0.90f, part.id);
            append_chamfered_box(
                {part.center_mm.x, by + 0.35f, cz + sz * 0.85f},
                {w * 0.76f, 0.70f, 1.3f}, 0.08f, 0.0f, silver, 0.26f, 0.90f, part.id);
        }

        // Iconic twin cream/white alignment posts just outside top & bottom of FMC-LPC
        append_cylinder_y(
            {part.center_mm.x + 0.8f, by + 0.9f, part.center_mm.z - d * 0.5f - 2.4f},
            1.65f, 1.8f, 14u, 0.25f, cream, 0.42f, 0.02f, part.id);
        append_cylinder_y(
            {part.center_mm.x + 0.8f, by + 0.9f, part.center_mm.z + d * 0.5f + 2.4f},
            1.65f, 1.8f, 14u, 0.25f, cream, 0.42f, 0.02f, part.id);
    }

    void append_vga_port(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 slate{0.15f, 0.17f, 0.20f};
        const Vec3 steel{0.80f, 0.82f, 0.85f};
        const Vec3 vga_blue{0.08f, 0.24f, 0.62f};
        const Vec3 dark_hole{0.02f, 0.03f, 0.06f};

        // Dark charcoal/slate chamfered rear housing + metallic top retention tabs
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, part.center_mm.z + 1.2f},
            {w - 6.0f, h - 0.6f, d - 2.4f}, 0.30f, 0.0f, slate, 0.48f, 0.04f, part.id);
        for (float sx : {-8.5f, 8.5f}) {
            append_chamfered_box(
                {part.center_mm.x + sx, by + h - 0.12f, part.center_mm.z + 0.6f},
                {3.6f, 0.36f, 3.8f}, 0.08f, 0.0f, steel, 0.24f, 0.90f, part.id);
        }

        // Brushed stainless-steel D-sub shield faceplate
        const float face_z = part.center_mm.z - d * 0.5f + 0.6f;
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, face_z},
            {w, h, 1.6f}, 0.22f, 0.0f, steel, 0.26f, 0.90f, part.id);

        // Rolled steel side mounting wings & top/side retention brackets
        for (float sx : {-1.0f, 1.0f}) {
            append_chamfered_box(
                {part.center_mm.x + sx * (w * 0.5f - 1.5f), by + 3.2f, part.center_mm.z - 0.5f},
                {3.2f, 6.4f, d * 0.65f}, 0.18f, 0.0f, steel, 0.26f, 0.90f, part.id);
            // Protruding gleaming hexagonal jackscrew standoffs facing -Z
            const Vec3 hex_pos{part.center_mm.x + sx * 12.5f, by + h * 0.5f, face_z - 2.9f};
            append_cylinder_z(hex_pos, 2.35f, 4.4f, 6u, 0.20f, steel, 0.22f, 0.92f, part.id, kPi / 6.0f);
            append_cylinder_z(
                {hex_pos.x, hex_pos.y, hex_pos.z - 2.25f},
                1.05f, 0.6f, 10u, 0.0f, dark_hole, 0.80f, 0.05f, part.id);
        }

        // Protruding trapezoidal brushed-steel D-sub shroud facing -Z
        const Vec3 trap_c{part.center_mm.x, by + h * 0.5f, face_z - 3.6f};
        append_trapezoid_shell_z(
            trap_c, 16.4f, 14.8f, 8.2f, 5.8f, 0.75f, 0.0f,
            steel, vga_blue, 0.24f, 0.92f, part.id);

        // 3-row 15-pin DE-15 socket array recessed on the blue insulator face
        for (int row = 0; row < 3; ++row) {
            const float py = trap_c.y + (1.0f - static_cast<float>(row)) * 1.98f;
            const float row_shift = (row == 1) ? 0.55f : 0.0f;
            for (int col = 0; col < 5; ++col) {
                const float px = trap_c.x + (static_cast<float>(col) - 2.0f) * 2.29f + row_shift - 0.18f;
                append_cylinder_z(
                    {px, py, trap_c.z + 2.05f},
                    0.46f, 0.45f, 8u, 0.0f, dark_hole, 0.82f, 0.05f, part.id);
            }
        }
    }

    void append_audio_jack(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 dark_bore{0.04f, 0.04f, 0.05f};
        const Vec3 steel{0.80f, 0.82f, 0.85f};

        // Chamfered pastel/black rectangular housing
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, part.center_mm.z + 0.5f},
            {w, h, d - 1.0f}, 0.24f, part.yaw_deg,
            part.color_rgb, 0.36f, 0.03f, part.id);

        // Rear metallic solder terminal tab
        append_box(
            {part.center_mm.x, by + 1.1f, part.center_mm.z + d * 0.5f + 0.25f},
            {w * 0.55f, 2.2f, 0.5f}, 0.0f, steel, 0.26f, 0.90f, part.id);

        // Protruding cylindrical colored collar facing -Z with true recessed hollow 3.5 mm bore
        const float bore_y = by + h * 0.52f;
        const float collar_z = part.center_mm.z - d * 0.5f - 0.85f;
        append_hollow_cylinder_z(
            {part.center_mm.x, bore_y, collar_z},
            2.65f, 1.80f, 2.8f, 16u,
            part.color_rgb, dark_bore, 0.32f, 0.04f, part.id, true);

        // Gleaming recessed metallic sleeve lip inside the bore
        append_hollow_cylinder_z(
            {part.center_mm.x, bore_y, collar_z - 0.65f},
            1.79f, 1.50f, 1.1f, 14u,
            steel, dark_bore, 0.24f, 0.90f, part.id, false);
    }

    void append_rj45_jack(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 steel{0.80f, 0.82f, 0.85f};
        const Vec3 dark_cav{0.03f, 0.035f, 0.045f};
        const Vec3 gold{0.93f, 0.76f, 0.28f};

        // Main chamfered brushed stainless-steel enclosure
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, part.center_mm.z + 0.8f},
            {w, h, d - 1.6f}, 0.32f, 0.0f, steel, 0.24f, 0.92f, part.id);

        // Stepped front face frame around recessed RJ-45 aperture (at -Z)
        const float front_z = part.center_mm.z - d * 0.5f + 0.8f;
        const float side_w = 2.0f;
        const float top_h = 2.2f;
        const float bot_h = 1.6f;
        append_chamfered_box(
            {part.center_mm.x - w * 0.5f + side_w * 0.5f, by + h * 0.5f, front_z},
            {side_w, h, 2.0f}, 0.16f, 0.0f, steel, 0.24f, 0.92f, part.id);
        append_chamfered_box(
            {part.center_mm.x + w * 0.5f - side_w * 0.5f, by + h * 0.5f, front_z},
            {side_w, h, 2.0f}, 0.16f, 0.0f, steel, 0.24f, 0.92f, part.id);
        append_chamfered_box(
            {part.center_mm.x, by + h - top_h * 0.5f, front_z},
            {w - 2.0f * side_w + 0.2f, top_h, 2.0f}, 0.16f, 0.0f, steel, 0.24f, 0.92f, part.id);
        append_chamfered_box(
            {part.center_mm.x, by + bot_h * 0.5f, front_z},
            {w - 2.0f * side_w + 0.2f, bot_h, 2.0f}, 0.16f, 0.0f, steel, 0.24f, 0.92f, part.id);

        // Deep dark recessed RJ-45 stepped cavity + 8 gleaming gold spring fingers
        append_box(
            {part.center_mm.x, by + bot_h + (h - top_h - bot_h) * 0.5f, front_z + 0.45f},
            {w - 2.0f * side_w, h - top_h - bot_h, 1.2f}, 0.0f, dark_cav, 0.82f, 0.02f, part.id);
        for (int i = 0; i < 8; ++i) {
            const float gx = part.center_mm.x + (static_cast<float>(i) - 3.5f) * 1.15f;
            append_box(
                {gx, by + h - top_h - 1.4f, front_z + 0.1f},
                {0.42f, 2.4f, 0.85f}, 0.0f, gold, 0.20f, 0.94f, part.id);
        }

        // Authentic stamped EMI spring tabs & relief creases on top of the stainless shell
        for (float sx : {-4.2f, 4.2f}) {
            append_chamfered_box(
                {part.center_mm.x + sx, by + h + 0.12f, part.center_mm.z - 4.8f},
                {2.8f, 0.28f, 5.2f}, 0.08f, 0.0f, {0.72f, 0.74f, 0.78f}, 0.28f, 0.90f, part.id);
            // Dark recessed LED bezel pockets at rear-top corners (for ETH_LINK & ETH_ACT)
            append_chamfered_box(
                {part.center_mm.x + sx * 1.26f, by + h - 0.55f, part.center_mm.z + d * 0.5f - 1.65f},
                {2.9f, 1.3f, 2.2f}, 0.10f, 0.0f, dark_cav, 0.70f, 0.05f, part.id);
        }
    }

    void append_hdmi_port(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 steel{0.80f, 0.82f, 0.85f};
        const Vec3 dark_cav{0.03f, 0.035f, 0.045f};
        const Vec3 tongue{0.08f, 0.09f, 0.11f};
        const Vec3 gold{0.93f, 0.76f, 0.28f};

        // Main chamfered brushed-steel rear enclosure
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, part.center_mm.z + 1.6f},
            {w, h, d - 3.2f}, 0.22f, 0.0f, steel, 0.25f, 0.91f, part.id);

        // Front overhanging trapezoidal HDMI receptacle shell facing -Z
        const Vec3 front_c{part.center_mm.x, by + h * 0.5f, part.center_mm.z - d * 0.5f + 1.4f};
        append_trapezoid_shell_z(
            front_c, w - 0.6f, w - 3.4f, h - 0.4f, 4.6f, 0.55f, 0.0f,
            steel, dark_cav, 0.24f, 0.92f, part.id);

        // Internal dark contact tongue + gleaming gold contact pins
        append_chamfered_box(
            {front_c.x, front_c.y + 0.1f, front_c.z + 0.35f},
            {w - 4.4f, 1.15f, 3.2f}, 0.10f, 0.0f, tongue, 0.52f, 0.04f, part.id);
        for (int i = 0; i < 9; ++i) {
            const float gx = front_c.x + (static_cast<float>(i) - 4.0f) * 1.02f;
            append_box(
                {gx, front_c.y + 0.70f, front_c.z + 0.2f},
                {0.42f, 0.18f, 2.4f}, 0.0f, gold, 0.20f, 0.94f, part.id);
        }
    }

    void append_micro_usb(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 steel{0.80f, 0.82f, 0.85f};
        const Vec3 dark_cav{0.03f, 0.035f, 0.045f};
        const Vec3 gold{0.92f, 0.75f, 0.28f};

        // For J17 (yaw=0) face points -Z (top edge); for J14/J13 (yaw=-90) local +Z points -X (left edge)!
        // Let's orient all Micro-USBs so outward opening faces local -Z for yaw=0 and local +Z for yaw=-90?
        // Easier: rotate J14/J13 by +90 deg so local -Z ALWAYS faces outward (-X)!
        // Check: yaw=+90 => x' = z, z' = -x => local -Z maps to (-1, 0, 0) = -X!
        // Check: yaw=-90 => x' = -z, z' = x => local +Z maps to (-1, 0, 0) = -X!
        // Since board_model uses yaw=-90 for J14/J13, handle via local_yaw:
        const float shell_yaw = (part.yaw_deg < -45.0f) ? 90.0f : part.yaw_deg;

        auto add_loc = [&](const Vec3& lp, const Vec3& s, float bev, const Vec3& col, float r, float m) {
            const Vec3 wc = transform_local(lp, {part.center_mm.x, by, part.center_mm.z}, shell_yaw);
            if (bev > 0.0f) {
                append_chamfered_box(wc, s, bev, shell_yaw, col, r, m, part.id);
            } else {
                append_box(wc, s, shell_yaw, col, r, m, part.id);
            }
        };

        // Rear brushed-steel shield shell
        add_loc({0.0f, h * 0.5f, 0.85f}, {w, h, d - 1.7f}, 0.16f, steel, 0.25f, 0.90f);
        // Front trapezoidal micro-USB mouth facing local -Z
        const Vec3 mouth_c = transform_local({0.0f, h * 0.5f, -d * 0.5f + 0.65f}, {part.center_mm.x, by, part.center_mm.z}, shell_yaw);
        append_trapezoid_shell_z(
            mouth_c, w - 0.3f, w - 1.8f, h - 0.2f, 2.2f, 0.36f, shell_yaw,
            steel, dark_cav, 0.24f, 0.91f, part.id);
        // Inner dark tongue + 5 gold contacts
        add_loc({0.0f, h * 0.54f, -d * 0.5f + 0.9f}, {w - 2.6f, 0.65f, 1.5f}, 0.0f, {0.09f, 0.10f, 0.12f}, 0.50f, 0.04f);
        for (int i = 0; i < 5; ++i) {
            const float gx = (static_cast<float>(i) - 2.0f) * 0.72f;
            add_loc({gx, h * 0.54f + 0.35f, -d * 0.5f + 0.85f}, {0.26f, 0.12f, 1.1f}, 0.0f, gold, 0.20f, 0.94f);
        }
    }

    void append_barrel_jack(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 matte_blk{0.10f, 0.11f, 0.125f};
        const Vec3 dark_bore{0.03f, 0.03f, 0.04f};
        const Vec3 brass{0.86f, 0.72f, 0.34f};
        const Vec3 steel{0.78f, 0.80f, 0.83f};

        // Main chamfered matte-black coaxial housing
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f, part.center_mm.z + 1.0f},
            {w, h, d - 2.0f}, 0.30f, 0.0f, matte_blk, 0.44f, 0.04f, part.id);

        // Front cylindrical coaxial face facing -Z with true hollow circular bore
        const float bore_y = by + h * 0.55f;
        const float front_z = part.center_mm.z - d * 0.5f + 1.0f;
        append_hollow_cylinder_z(
            {part.center_mm.x, bore_y, front_z},
            3.95f, 2.75f, 3.6f, 16u,
            matte_blk, dark_bore, 0.42f, 0.04f, part.id, true);

        // Gleaming solid brass center power pin inside the coaxial bore
        append_cylinder_z(
            {part.center_mm.x, bore_y, front_z + 0.15f},
            1.02f, 3.2f, 12u, 0.15f,
            brass, 0.22f, 0.92f, part.id);

        // Rear exposed silver solder tabs
        append_box(
            {part.center_mm.x, by + 1.2f, part.center_mm.z + d * 0.5f + 0.3f},
            {3.2f, 2.4f, 0.6f}, 0.0f, steel, 0.28f, 0.90f, part.id);
    }

    void append_shrouded_header(const PartSpec& part, int cols, int rows, bool along_z) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const float wall = 1.25f;
        const Vec3 plastic{0.10f, 0.11f, 0.13f};
        const Vec3 gold{0.93f, 0.76f, 0.28f};

        // Floor
        append_chamfered_box(
            {part.center_mm.x, by + 1.1f, part.center_mm.z},
            {w, 2.2f, d}, 0.16f, 0.0f, plastic, 0.50f, 0.03f, part.id);

        // 4 perimeter shroud walls (with realistic keying notch split on one long wall)
        const float wh = h - 1.8f;
        const float wy = by + 1.8f + wh * 0.5f;
        if (!along_z) {
            // Long axis along X (XADC J2: 2x10)
            append_chamfered_box({part.center_mm.x, wy, part.center_mm.z - d * 0.5f + wall * 0.5f},
                                 {w, wh, wall}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            const float half_seg = (w - 4.2f) * 0.5f;
            append_chamfered_box({part.center_mm.x - w * 0.5f + half_seg * 0.5f, wy, part.center_mm.z + d * 0.5f - wall * 0.5f},
                                 {half_seg, wh, wall}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x + w * 0.5f - half_seg * 0.5f, wy, part.center_mm.z + d * 0.5f - wall * 0.5f},
                                 {half_seg, wh, wall}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x - w * 0.5f + wall * 0.5f, wy, part.center_mm.z},
                                 {wall, wh, d - 2.0f * wall + 0.1f}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x + w * 0.5f - wall * 0.5f, wy, part.center_mm.z},
                                 {wall, wh, d - 2.0f * wall + 0.1f}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);

            for (int r = 0; r < rows; ++r) {
                const float pz = part.center_mm.z + (static_cast<float>(r) - 0.5f * static_cast<float>(rows - 1)) * 2.54f;
                for (int c = 0; c < cols; ++c) {
                    const float px = part.center_mm.x + (static_cast<float>(c) - 0.5f * static_cast<float>(cols - 1)) * 2.54f;
                    append_box({px, by + 4.3f, pz}, {0.64f, 6.2f, 0.64f}, 0.0f, gold, 0.20f, 0.94f, part.id);
                }
            }
        } else {
            // Long axis along Z (JTAG top-left vertical: 2x7)
            append_chamfered_box({part.center_mm.x - w * 0.5f + wall * 0.5f, wy, part.center_mm.z},
                                 {wall, wh, d}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            const float half_seg = (d - 3.6f) * 0.5f;
            append_chamfered_box({part.center_mm.x + w * 0.5f - wall * 0.5f, wy, part.center_mm.z - d * 0.5f + half_seg * 0.5f},
                                 {wall, wh, half_seg}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x + w * 0.5f - wall * 0.5f, wy, part.center_mm.z + d * 0.5f - half_seg * 0.5f},
                                 {wall, wh, half_seg}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x, wy, part.center_mm.z - d * 0.5f + wall * 0.5f},
                                 {w - 2.0f * wall + 0.1f, wh, wall}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);
            append_chamfered_box({part.center_mm.x, wy, part.center_mm.z + d * 0.5f - wall * 0.5f},
                                 {w - 2.0f * wall + 0.1f, wh, wall}, 0.14f, 0.0f, plastic, 0.50f, 0.03f, part.id);

            for (int r = 0; r < rows; ++r) {
                const float px = part.center_mm.x + (static_cast<float>(r) - 0.5f * static_cast<float>(rows - 1)) * 2.15f;
                for (int c = 0; c < cols; ++c) {
                    const float pz = part.center_mm.z + (static_cast<float>(c) - 0.5f * static_cast<float>(cols - 1)) * 2.15f;
                    append_box({px, by + 4.3f, pz}, {0.58f, 6.2f, 0.58f}, 0.0f, gold, 0.20f, 0.94f, part.id);
                }
            }
        }
    }

    void append_jumper_bank(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 blk_base{0.10f, 0.11f, 0.13f};
        const Vec3 gold{0.93f, 0.76f, 0.28f};
        const Vec3 royal_blue{0.11f, 0.34f, 0.72f}; // #1C57B8 royal-blue jumper shunts
        const Vec3 dark_slot{0.04f, 0.08f, 0.18f};

        if (part.variant == 0u) {
            // JP7-11: 2x5 pin header strip + 5 distinct royal-blue boot jumper shunts (MIO6..MIO2)
            append_chamfered_box(
                {part.center_mm.x, by + 1.25f, part.center_mm.z},
                {13.4f, 2.5f, 7.6f}, 0.16f, 0.0f, blk_base, 0.48f, 0.03f, part.id);

            for (int col = 0; col < 5; ++col) {
                const float px = part.center_mm.x + (static_cast<float>(col) - 2.0f) * 2.54f;
                // 3-pin column (1x3 header per MIO jumper, shunt spanning lower 2 pins)
                for (int row = 0; row < 3; ++row) {
                    const float pz = part.center_mm.z + (static_cast<float>(row) - 1.0f) * 2.54f;
                    append_box({px, by + 3.8f, pz}, {0.64f, 5.4f, 0.64f}, 0.0f, gold, 0.20f, 0.94f, part.id);
                }
                // Royal-blue chamfered shunt bridging pins 1-2 (or 2-3 for visual realism matching photo)
                const float shunt_z = part.center_mm.z + ((col == 2) ? -1.27f : 1.27f);
                append_chamfered_box(
                    {px, by + 4.35f, shunt_z},
                    {2.22f, 4.1f, 4.95f}, 0.18f, 0.0f, royal_blue, 0.34f, 0.03f, part.id);
                // Tiny top inspection slots revealing gold pin tips
                append_box({px, by + 6.38f, shunt_z - 1.27f}, {1.05f, 0.18f, 1.05f}, 0.0f, dark_slot, 0.70f, 0.0f, part.id);
                append_box({px, by + 6.38f, shunt_z + 1.27f}, {1.05f, 0.18f, 1.05f}, 0.0f, dark_slot, 0.70f, 0.0f, part.id);
            }
        } else {
            // J18: VADJ SELECT 2x3 header + 1 royal-blue jumper shunt on 2V5/1V8
            append_chamfered_box(
                {part.center_mm.x, by + 1.25f, part.center_mm.z},
                {5.2f, 2.5f, 7.6f}, 0.16f, 0.0f, blk_base, 0.48f, 0.03f, part.id);
            for (int col = 0; col < 2; ++col) {
                const float px = part.center_mm.x + (static_cast<float>(col) - 0.5f) * 2.54f;
                for (int row = 0; row < 3; ++row) {
                    const float pz = part.center_mm.z + (static_cast<float>(row) - 1.0f) * 2.54f;
                    append_box({px, by + 3.8f, pz}, {0.64f, 5.4f, 0.64f}, 0.0f, gold, 0.20f, 0.94f, part.id);
                }
            }
            // Royal-blue shunt on left column (1V8)
            const float sx = part.center_mm.x - 1.27f;
            append_chamfered_box(
                {sx, by + 4.35f, part.center_mm.z + 1.27f},
                {2.25f, 4.1f, 4.95f}, 0.18f, 0.0f, royal_blue, 0.34f, 0.03f, part.id);
        }
    }

    void append_pmod_header(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 plastic{0.10f, 0.11f, 0.13f};
        const Vec3 dark_sock{0.03f, 0.035f, 0.045f};
        const Vec3 gold{0.93f, 0.76f, 0.28f};

        auto add_loc = [&](const Vec3& lp, const Vec3& s, float bev, const Vec3& col, float r, float m) {
            const Vec3 wc = transform_local(lp, {part.center_mm.x, by, part.center_mm.z}, part.yaw_deg);
            if (bev > 0.0f) {
                append_chamfered_box(wc, s, bev, part.yaw_deg, col, r, m, part.id);
            } else {
                append_box(wc, s, part.yaw_deg, col, r, m, part.id);
            }
        };

        // Right-angle horizontal matte-black 2x6 female socket overhanging outward (+Z local -> +Z bottom / -X left)
        add_loc({0.0f, 2.75f, 3.65f}, {16.2f, 5.5f, 7.2f}, 0.22f, plastic, 0.46f, 0.03f);

        // 2x6 recessed dark square female contact sockets on the outward face (+Z local = +7.25)
        for (int row = 0; row < 2; ++row) {
            const float sy = (row == 0) ? 4.02f : 1.48f;
            for (int col = 0; col < 6; ++col) {
                const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                add_loc({lx, sy, 7.18f}, {1.35f, 1.35f, 0.35f}, 0.0f, dark_sock, 0.85f, 0.0f);
            }
        }

        // 12 exposed vertical gleaming gold square L-pins entering PCB inboard (-Z local) matching pmod_pin_specs()
        for (int row = 0; row < 2; ++row) {
            const float lz = (row == 0) ? -4.30f : -1.76f;
            const float bend_y = (row == 0) ? 4.10f : 1.56f;
            const float horiz_len = 0.2f - lz;
            for (int col = 0; col < 6; ++col) {
                const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                // Small black PCB pin-spacer collar at board surface
                add_loc({lx, 0.35f, lz}, {1.65f, 0.70f, 1.65f}, 0.0f, plastic, 0.55f, 0.02f);
                // Vertical gleaming gold pin post rising from PCB
                add_loc({lx, bend_y * 0.5f, lz}, {0.66f, bend_y, 0.66f}, 0.0f, gold, 0.19f, 0.94f);
                // Horizontal 90-deg bent gold leg entering rear of overhanging black housing
                add_loc({lx, bend_y, lz + horiz_len * 0.5f}, {0.66f, 0.66f, horiz_len}, 0.0f, gold, 0.19f, 0.94f);
            }
        }
    }

    void append_slide_switch_housing(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 matte_blk{0.12f, 0.13f, 0.15f};
        const Vec3 dark_track{0.04f, 0.045f, 0.055f};
        const Vec3 steel{0.80f, 0.82f, 0.85f};

        if (part.variant == 0u) {
            // Interactive SW7..SW0 overhanging bottom +Z edge
            const float w = part.size_mm.x;
            const float d = part.size_mm.z;
            // Lower chamfered matte-charcoal switch body
            append_chamfered_box(
                {part.center_mm.x, by + 1.15f, part.center_mm.z},
                {w, 2.3f, d}, 0.20f, 0.0f, matte_blk, 0.44f, 0.04f, part.id);
            // Twin raised side rails framing the recessed linear actuator track
            const float rail_w = 1.15f;
            append_chamfered_box(
                {part.center_mm.x - w * 0.5f + rail_w * 0.5f, by + 2.65f, part.center_mm.z},
                {rail_w, 1.1f, d - 0.4f}, 0.14f, 0.0f, matte_blk, 0.44f, 0.04f, part.id);
            append_chamfered_box(
                {part.center_mm.x + w * 0.5f - rail_w * 0.5f, by + 2.65f, part.center_mm.z},
                {rail_w, 1.1f, d - 0.4f}, 0.14f, 0.0f, matte_blk, 0.44f, 0.04f, part.id);
            // Recessed dark track floor
            append_box(
                {part.center_mm.x, by + 2.38f, part.center_mm.z},
                {w - 2.0f * rail_w, 0.25f, d - 1.6f}, 0.0f, dark_track, 0.78f, 0.02f, part.id);
            // Tiny brushed-silver bezel retaining clips at top & bottom ends
            for (float sz : {-1.0f, 1.0f}) {
                append_chamfered_box(
                    {part.center_mm.x, by + 2.70f, part.center_mm.z + sz * (d * 0.5f - 0.75f)},
                    {w - 1.6f, 0.95f, 1.1f}, 0.10f, 0.0f, steel, 0.24f, 0.90f, part.id);
            }
            // Rear solder terminal tabs
            for (float sx : {-1.5f, 0.0f, 1.5f}) {
                append_box(
                    {part.center_mm.x + sx, by + 0.32f, part.center_mm.z - d * 0.5f - 0.45f},
                    {0.65f, 0.64f, 0.9f}, 0.0f, steel, 0.24f, 0.90f, part.id);
            }
        } else {
            // SW8 POWER switch housing: stamped brushed-steel horizontal bezel + recessed dark track
            const float w = part.size_mm.x;
            const float d = part.size_mm.z;
            append_chamfered_box(
                {part.center_mm.x, by + 1.35f, part.center_mm.z},
                {w, 2.7f, d}, 0.22f, 0.0f, steel, 0.26f, 0.90f, part.id);
            append_box(
                {part.center_mm.x, by + 2.72f, part.center_mm.z},
                {w - 2.4f, 0.25f, d - 2.0f}, 0.0f, dark_track, 0.76f, 0.02f, part.id);
            // The dark-red grooved slider is a separate SwitchLever range (see generate_zedboard_mesh)
            // so the scene can slide it 3.3 mm between ON (left) and OFF (right).
        }
    }

    void append_tact_button_housing(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float d = part.size_mm.z;
        const Vec3 base_blk{0.11f, 0.12f, 0.14f};
        const Vec3 steel{0.82f, 0.84f, 0.87f};
        const Vec3 dark_collar{0.06f, 0.07f, 0.08f};

        // Dark thermoplastic switch body
        append_chamfered_box(
            {part.center_mm.x, by + 0.95f, part.center_mm.z},
            {w - 0.3f, 1.9f, d - 0.3f}, 0.18f, 0.0f, base_blk, 0.48f, 0.03f, part.id);
        // Stamped brushed-silver metallic top frame plate
        append_chamfered_box(
            {part.center_mm.x, by + 2.08f, part.center_mm.z},
            {w, 0.55f, d}, 0.12f, 0.0f, steel, 0.28f, 0.86f, part.id);
        // 4 corner plastic heat-stake studs & gull-wing solder legs
        for (float sx : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                append_cylinder_y(
                    {part.center_mm.x + sx * (w * 0.38f), by + 2.42f, part.center_mm.z + sz * (d * 0.38f)},
                    0.46f, 0.30f, 8u, 0.06f, base_blk, 0.50f, 0.03f, part.id);
                append_box(
                    {part.center_mm.x + sx * (w * 0.5f + 0.45f), by + 0.25f, part.center_mm.z + sz * (d * 0.34f)},
                    {0.95f, 0.50f, 0.85f}, 0.0f, steel, 0.25f, 0.90f, part.id);
            }
        }
        // Dark circular inner bezel collar framing the circular plunger
        append_hollow_cylinder_y(
            {part.center_mm.x, by + 2.45f, part.center_mm.z},
            2.15f, 1.78f, 0.42f, 16u,
            dark_collar, dark_collar, 0.46f, 0.04f, 0.55f, 0.04f, part.id);
    }

    void append_oled_module(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float d = part.size_mm.z;
        const Vec3 carrier_blk{0.07f, 0.08f, 0.10f};
        const Vec3 smoked_glass{0.035f, 0.042f, 0.056f};
        const Vec3 kapton{0.78f, 0.36f, 0.08f}; // Amber-orange Kapton flex ribbon (#C96818)
        const Vec3 kapton_cu{0.64f, 0.28f, 0.06f};

        // Low-profile dark backing carrier resting on PCB
        append_chamfered_box(
            {part.center_mm.x + 0.6f, by + 1.15f, part.center_mm.z},
            {w - 1.6f, 2.3f, d - 0.4f}, 0.22f, 0.0f, carrier_blk, 0.50f, 0.04f, part.id);

        // Rimless smoked-glass top panel
        append_chamfered_box(
            {part.center_mm.x + 0.8f, by + 2.90f, part.center_mm.z},
            {29.8f, 1.20f, 10.6f}, 0.18f, 0.0f, smoked_glass, 0.10f, 0.06f, part.id);

        // Curled amber/orange Kapton flex ribbon wrapping around the left edge of the OLED glass
        constexpr int kSegs = 7;
        const float ribbon_d = 7.4f;
        const float rx0 = part.center_mm.x - 14.1f; // left edge of smoked glass
        const float r_rad = 1.35f;
        const float cy = by + 2.15f;
        const float ribbon_t = 0.22f;

        // Horizontal upper tab emerging from under left glass edge
        append_box(
            {rx0 - 0.55f, cy + r_rad, part.center_mm.z},
            {1.3f, ribbon_t, ribbon_d}, 0.0f, kapton, 0.30f, 0.12f, part.id);

        // Curved 180-deg semi-cylindrical Kapton loop at left edge
        for (int i = 0; i < kSegs; ++i) {
            const float a0 = 0.5f * kPi + (kPi * static_cast<float>(i)) / static_cast<float>(kSegs);
            const float a1 = 0.5f * kPi + (kPi * static_cast<float>(i + 1)) / static_cast<float>(kSegs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const float ox0 = rx0 - 1.15f + (r_rad + ribbon_t * 0.5f) * c0;
            const float oy0 = cy + (r_rad + ribbon_t * 0.5f) * s0;
            const float ox1 = rx0 - 1.15f + (r_rad + ribbon_t * 0.5f) * c1;
            const float oy1 = cy + (r_rad + ribbon_t * 0.5f) * s1;

            const float ix0 = rx0 - 1.15f + (r_rad - ribbon_t * 0.5f) * c0;
            const float iy0 = cy + (r_rad - ribbon_t * 0.5f) * s0;
            const float ix1 = rx0 - 1.15f + (r_rad - ribbon_t * 0.5f) * c1;
            const float iy1 = cy + (r_rad - ribbon_t * 0.5f) * s1;

            const float hz = ribbon_d * 0.5f;
            const Vec3 out_n = normalized({c0 + c1, s0 + s1, 0.0f});
            const Vec3& rcol = (i % 2 == 0) ? kapton : kapton_cu;

            // Outer curved Kapton skin
            append_quad(
                {ox0, oy0, part.center_mm.z - hz}, {ox0, oy0, part.center_mm.z + hz},
                {ox1, oy1, part.center_mm.z + hz}, {ox1, oy1, part.center_mm.z - hz},
                out_n, {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                rcol, 0.30f, 0.14f, part.id);
            // Inner curved Kapton skin
            append_quad(
                {ix0, iy0, part.center_mm.z + hz}, {ix0, iy0, part.center_mm.z - hz},
                {ix1, iy1, part.center_mm.z - hz}, {ix1, iy1, part.center_mm.z + hz},
                -out_n, {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                kapton_cu, 0.34f, 0.10f, part.id);
            // +Z and -Z side edges of ribbon
            append_quad(
                {ox0, oy0, part.center_mm.z + hz}, {ix0, iy0, part.center_mm.z + hz},
                {ix1, iy1, part.center_mm.z + hz}, {ox1, oy1, part.center_mm.z + hz},
                {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                kapton, 0.32f, 0.10f, part.id);
            append_quad(
                {ix0, iy0, part.center_mm.z - hz}, {ox0, oy0, part.center_mm.z - hz},
                {ox1, oy1, part.center_mm.z - hz}, {ix1, iy1, part.center_mm.z - hz},
                {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
                kapton, 0.32f, 0.10f, part.id);
        }
    }

    void append_ic_package(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 silver{0.82f, 0.84f, 0.87f};
        const Vec3 pin1_dot{0.34f, 0.36f, 0.40f};

        // Chamfered matte-charcoal silicon IC mold
        append_chamfered_box(
            part.center_mm, part.size_mm, 0.24f, part.yaw_deg,
            part.color_rgb, 0.44f, 0.04f, part.id);

        // Subtle recessed Pin-1 corner marker
        append_cylinder_y(
            {part.center_mm.x - part.size_mm.x * 0.35f, by + part.size_mm.y + 0.02f, part.center_mm.z - part.size_mm.z * 0.35f},
            0.48f, 0.08f, 8u, 0.0f, pin1_dot, 0.55f, 0.04f, part.id);

        if (part.variant == 1u) {
            // ADV7511 QFP-64: 16 gleaming gull-wing silver leads per side (64 leads)
            constexpr int kLeadsPerSide = 16;
            const float span = part.size_mm.x - 2.0f;
            const float half_w = part.size_mm.x * 0.5f;
            for (int i = 0; i < kLeadsPerSide; ++i) {
                const float off = -span * 0.5f + (span * static_cast<float>(i)) / static_cast<float>(kLeadsPerSide - 1);
                // +/-X sides
                for (float sx : {-1.0f, 1.0f}) {
                    append_box({part.center_mm.x + sx * (half_w + 0.30f), by + 0.52f, part.center_mm.z + off},
                               {0.62f, 0.18f, 0.24f}, 0.0f, silver, 0.20f, 0.92f, part.id);
                    append_box({part.center_mm.x + sx * (half_w + 0.78f), by + 0.14f, part.center_mm.z + off},
                               {0.68f, 0.28f, 0.24f}, 0.0f, silver, 0.20f, 0.92f, part.id);
                }
                // +/-Z sides
                for (float sz : {-1.0f, 1.0f}) {
                    append_box({part.center_mm.x + off, by + 0.52f, part.center_mm.z + sz * (half_w + 0.30f)},
                               {0.24f, 0.18f, 0.62f}, 0.0f, silver, 0.20f, 0.92f, part.id);
                    append_box({part.center_mm.x + off, by + 0.14f, part.center_mm.z + sz * (half_w + 0.78f)},
                               {0.24f, 0.28f, 0.68f}, 0.0f, silver, 0.20f, 0.92f, part.id);
                }
            }
        } else if (part.variant == 2u) {
            // QFN-48 (FT2232H IC29, Marvell 88E1518 IC7): 12 fine silver perimeter solder fillets per side
            constexpr int kPadsPerSide = 12;
            const float span = part.size_mm.x - 1.4f;
            const float half_w = part.size_mm.x * 0.5f;
            for (int i = 0; i < kPadsPerSide; ++i) {
                const float off = -span * 0.5f + (span * static_cast<float>(i)) / static_cast<float>(kPadsPerSide - 1);
                for (float sx : {-1.0f, 1.0f}) {
                    append_box({part.center_mm.x + sx * (half_w + 0.18f), by + 0.16f, part.center_mm.z + off},
                               {0.40f, 0.32f, 0.26f}, 0.0f, silver, 0.22f, 0.90f, part.id);
                }
                for (float sz : {-1.0f, 1.0f}) {
                    append_box({part.center_mm.x + off, by + 0.16f, part.center_mm.z + sz * (half_w + 0.18f)},
                               {0.26f, 0.32f, 0.40f}, 0.0f, silver, 0.22f, 0.90f, part.id);
                }
            }
        }
    }

    void append_inductor(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 core_dark{0.20f, 0.21f, 0.23f};
        const Vec3 silver{0.82f, 0.84f, 0.87f};

        // Chamfered grey shielded ferrite outer enclosure
        append_chamfered_box(
            part.center_mm, part.size_mm, 0.32f, 0.0f,
            part.color_rgb, 0.52f, 0.08f, part.id);

        // Exposed dark ferrite circular core drum visible through top shield ring
        append_cylinder_y(
            {part.center_mm.x, by + h - 0.15f, part.center_mm.z},
            w * 0.34f, 0.36f, 16u, 0.08f,
            core_dark, 0.46f, 0.12f, part.id);

        // Twin gleaming silver solder end pads
        for (float sx : {-1.0f, 1.0f}) {
            append_chamfered_box(
                {part.center_mm.x + sx * (w * 0.5f + 0.25f), by + 0.45f, part.center_mm.z},
                {0.70f, 0.90f, d * 0.52f}, 0.10f, 0.0f,
                silver, 0.22f, 0.92f, part.id);
        }
    }

    void append_tantalum_cap(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const Vec3 stripe{0.58f, 0.36f, 0.06f}; // Polarity anode band on + end
        const Vec3 silver{0.84f, 0.86f, 0.89f};

        // Bright yellow chamfered molded resin body
        append_chamfered_box(
            {part.center_mm.x, by + h * 0.5f + 0.15f, part.center_mm.z},
            {w - 0.5f, h - 0.15f, d}, 0.22f, 0.0f,
            part.color_rgb, 0.34f, 0.03f, part.id);
        // Polarity stripe on -X end
        append_box(
            {part.center_mm.x - (w - 0.5f) * 0.34f, by + h + 0.02f, part.center_mm.z},
            {0.62f, 0.08f, d * 0.86f}, 0.0f, stripe, 0.40f, 0.02f, part.id);
        // Twin wrapped silver SMD lead clips
        for (float sx : {-1.0f, 1.0f}) {
            append_chamfered_box(
                {part.center_mm.x + sx * (w * 0.5f - 0.15f), by + h * 0.35f, part.center_mm.z},
                {0.52f, h * 0.70f, d * 0.62f}, 0.08f, 0.0f,
                silver, 0.20f, 0.92f, part.id);
        }
    }

    void append_mounting_hole(const PartSpec& part) {
        const float by = kBoardThicknessMm;
        const Vec3 enig_silver{0.84f, 0.86f, 0.89f};
        const Vec3 bore_wall{0.68f, 0.70f, 0.73f};
        const Vec3 brass_hex{0.80f, 0.68f, 0.34f};

        // Top radial-plated ENIG/silver mounting ring with open circular center hole
        append_hollow_cylinder_y(
            {part.center_mm.x, by + 0.12f, part.center_mm.z},
            3.05f, 1.62f, 0.24f, 16u,
            enig_silver, bore_wall, 0.20f, 0.92f, 0.32f, 0.85f, part.id);

        // Plated cylindrical through-hole liner inside PCB slab
        append_hollow_cylinder_y(
            {part.center_mm.x, by * 0.5f, part.center_mm.z},
            1.70f, 1.56f, by, 14u,
            bore_wall, bore_wall, 0.32f, 0.85f, 0.35f, 0.82f, part.id);

        // Brushed-brass 6-sided hexagonal standoff underneath PCB (y = -3.6..0.0 mm, flush with DeskPlane!)
        append_cylinder_y(
            {part.center_mm.x, -kBoardStandoffHeightMm * 0.5f, part.center_mm.z},
            2.65f, kBoardStandoffHeightMm, 6u, 0.24f,
            brass_hex, 0.28f, 0.88f, part.id, kPi / 6.0f);
    }

    void append_led_carrier(const PartSpec& part) {
        if (part.variant != 0u) {
            return; // RJ-45 LEDs sit inside MagJack cutouts
        }
        const float by = kBoardThicknessMm;
        const Vec3 ceramic{0.92f, 0.91f, 0.88f};
        const Vec3 silver{0.84f, 0.86f, 0.89f};

        // Crisp 0805 white SMD ceramic base carrier + twin silver solder fillets
        append_chamfered_box(
            {part.center_mm.x, by + 0.22f, part.center_mm.z},
            {1.75f, 0.44f, 1.38f}, 0.06f, 0.0f, ceramic, 0.42f, 0.02f, part.id);
        for (float sx : {-1.02f, 1.02f}) {
            append_box(
                {part.center_mm.x + sx, by + 0.26f, part.center_mm.z},
                {0.44f, 0.52f, 1.44f}, 0.0f, silver, 0.20f, 0.92f, part.id);
        }
    }

    void append_aux_board_details() {
        const float by = kBoardThicknessMm;
        const Vec3 steel{0.82f, 0.84f, 0.87f};
        const Vec3 dark_base{0.14f, 0.15f, 0.17f};

        // 2 gleaming brushed-silver SMD crystal oscillator cans (near Ethernet PHY & FTDI/power)
        for (const Vec2& c : std::array<Vec2, 2>{{{73.5f, 36.0f}, {33.5f, 26.0f}}}) {
            const Vec3 pos = mm_from_tl(c.x, c.y, by, 0.0f);
            append_box({pos.x, by + 0.22f, pos.z}, {5.0f, 0.44f, 3.2f}, 0.0f, dark_base, 0.50f, 0.04f, 0u);
            append_chamfered_box({pos.x, by + 0.72f, pos.z}, {4.8f, 0.70f, 3.0f}, 0.14f, 0.0f, steel, 0.20f, 0.92f, 0u);
        }

        // Miniature 3D ceramic decoupling cap rows framing DDR3 IC25/IC26 (C286..C313)
        for (int i = 0; i < 8; ++i) {
            const float x_tl = 39.2f + static_cast<float>(i) * 1.55f;
            const Vec3 top_c = mm_from_tl(x_tl, 54.4f, by, 0.55f);
            const Vec3 bot_c = mm_from_tl(x_tl, 83.2f, by, 0.55f);
            append_smd_cap(top_c, 0.72f, 0.55f, 1.35f, 0.0f, 0u, false);
            append_smd_cap(bot_c, 0.72f, 0.55f, 1.35f, 0.0f, 0u, false);
        }

        // Compact 3D power-regulation passives around L6/L7 & audio codec
        for (int i = 0; i < 6; ++i) {
            const float z_tl = 32.5f + static_cast<float>(i) * 2.1f;
            const Vec3 cpos = mm_from_tl(33.5f, z_tl, by, 0.58f);
            append_smd_cap(cpos, 1.65f, 0.58f, 0.85f, 0.0f, 0u, (i % 3 == 0));
        }
    }
};

} // namespace detail

inline MeshData generate_zedboard_mesh() {
    MeshData mesh;
    mesh.vertices.reserve(48000u);
    mesh.indices.reserve(120000u);
    detail::MeshBuilder b{mesh};

    const float hw = kBoardWidthMm * 0.5f;
    const float hd = kBoardDepthMm * 0.5f;
    constexpr float kBoardCornerRadiusMm = 2.0f;

    // 1. BoardTop (rounded-corner PCB top face at y = kBoardThicknessMm with exact [0,1] UV)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        b.append_rounded_board_top(hw, hd, kBoardCornerRadiusMm);
        mesh.ranges.push_back({SubmeshKind::BoardTop, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 2. DeskPlane (studio cyclorama flush with the 3.6 mm hex standoffs at y = -3.6 mm)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const Vec3 desk_col{0.10f, 0.11f, 0.13f};
        const float desk_y = -kBoardStandoffHeightMm;
        b.append_quad(
            {-210.0f, desk_y, -170.0f},
            {-210.0f, desk_y, 170.0f},
            {210.0f, desk_y, 170.0f},
            {210.0f, desk_y, -170.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            desk_col, 0.85f, 0.04f, 0u);
        mesh.ranges.push_back({SubmeshKind::DeskPlane, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 3. StaticParts (layered rounded PCB sides/bottom, connectors, heatsink, ICs, LED carriers, standoffs)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        b.append_rounded_board_body(hw, hd, kBoardCornerRadiusMm);

        for (const auto& part : kBoardParts) {
            switch (part.kind) {
            case PartKind::PcbSlab:
                break;
            case PartKind::SlideSwitch:
                b.append_slide_switch_housing(part);
                break;
            case PartKind::TactButton:
                b.append_tact_button_housing(part);
                break;
            case PartKind::LedSmd:
                b.append_led_carrier(part);
                break;
            case PartKind::OledModule:
                b.append_oled_module(part);
                break;
            case PartKind::PmodHeader2x6:
                b.append_pmod_header(part);
                break;
            case PartKind::Heatsink:
                b.append_zynq_heatsink(part);
                break;
            case PartKind::IcPackage:
                b.append_ic_package(part);
                break;
            case PartKind::Rj45Jack:
                b.append_rj45_jack(part);
                break;
            case PartKind::HdmiPort:
                b.append_hdmi_port(part);
                break;
            case PartKind::VgaPort:
                b.append_vga_port(part);
                break;
            case PartKind::AudioJack:
                b.append_audio_jack(part);
                break;
            case PartKind::FmcConnector:
                b.append_fmc_lpc(part);
                break;
            case PartKind::XadcHeader:
                b.append_shrouded_header(part, 10, 2, false);
                break;
            case PartKind::JtagHeader:
                b.append_shrouded_header(part, 7, 2, true);
                break;
            case PartKind::JumperBank:
                b.append_jumper_bank(part);
                break;
            case PartKind::BarrelJack:
                b.append_barrel_jack(part);
                break;
            case PartKind::MicroUsb:
                b.append_micro_usb(part);
                break;
            case PartKind::MountingHole:
                b.append_mounting_hole(part);
                break;
            case PartKind::Inductor:
                b.append_inductor(part);
                break;
            case PartKind::TantalumCap:
                b.append_tantalum_cap(part);
                break;
            }
        }
        b.append_aux_board_details();
        mesh.ranges.push_back({SubmeshKind::StaticParts, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 4. SwitchLever ranges (8 grooved linear slide actuators translating along Z in scene.hpp).
    // The actuator is a mid-grey body with light grip ridges so its position reads against the
    // near-black track and charcoal housing (>= 3:1 contact contrast, also in grayscale).
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::SlideSwitch && part.interactive) {
            const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
            const Vec3 slider_blk{0.42f, 0.44f, 0.48f};
            const Vec3 ridge_col{0.80f, 0.82f, 0.85f};
            b.append_chamfered_box(
                {0.0f, 0.0f, 0.0f}, {2.75f, 1.95f, 4.10f}, 0.16f, 0.0f,
                slider_blk, 0.36f, 0.05f, part.id);
            for (int r = -1; r <= 1; ++r) {
                b.append_chamfered_box(
                    {0.0f, 1.04f, static_cast<float>(r) * 0.95f}, {2.35f, 0.24f, 0.36f}, 0.05f, 0.0f,
                    ridge_col, 0.32f, 0.08f, part.id);
            }
            mesh.ranges.push_back({SubmeshKind::SwitchLever, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, part.id});
        }
    }

    // 4b. SW8 POWER slider: dark-red grooved actuator, local origin = slider centre. The scene
    // translates it to (center.x +/- 1.65 mm, board + 3.55 mm, center.z).
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const Vec3 dark_red{0.62f, 0.11f, 0.12f};
        b.append_chamfered_box({0.0f, 0.0f, 0.0f}, {3.6f, 1.9f, 3.0f}, 0.16f, 0.0f, dark_red, 0.38f, 0.03f, pwr->id);
        for (int r = -1; r <= 1; ++r) {
            b.append_box(
                {static_cast<float>(r) * 0.85f, 1.0f, 0.0f},
                {0.34f, 0.22f, 2.6f}, 0.0f, dark_red * 0.85f, 0.42f, 0.03f, pwr->id);
        }
        mesh.ranges.push_back({SubmeshKind::SwitchLever, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, pwr->id});
    }

    // 5. ButtonPlunger ranges (9 chamfered circular plungers: matte-black or safety-orange)
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::TactButton) {
            const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
            b.append_cylinder_y(
                {0.0f, 0.0f, 0.0f}, 1.72f, 1.75f, 18u, 0.24f,
                part.color_rgb, 0.38f, 0.03f, part.id);
            mesh.ranges.push_back({SubmeshKind::ButtonPlunger, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, part.id});
        }
    }

    // 6. OledGlass range (128x32 active OLED phosphor face flush atop rimless smoked glass)
    if (const PartSpec* oled = find_part_by_name("DISP1")) {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const float y = kBoardThicknessMm + 3.54f;
        const float gx = 13.0f;
        const float gz = 3.85f;
        const float cx = oled->center_mm.x + 0.8f;
        b.append_quad(
            {cx - gx, y, oled->center_mm.z - gz},
            {cx - gx, y, oled->center_mm.z + gz},
            {cx + gx, y, oled->center_mm.z + gz},
            {cx + gx, y, oled->center_mm.z - gz},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, oled->id);
        mesh.ranges.push_back({SubmeshKind::OledGlass, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, oled->id});
    }

    // 7. LedLens ranges (12 individual physical 3D SMD LED polycarbonate lenses for direct HDR emission)
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::LedSmd && part.emissive_index >= 0) {
            const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
            if (part.variant == 0u) {
                b.append_chamfered_box(
                    {part.center_mm.x, kBoardThicknessMm + 0.74f, part.center_mm.z},
                    {1.42f, 0.62f, 1.12f}, 0.16f, 0.0f,
                    part.color_rgb, 0.12f, 0.04f, part.id);
            } else {
                // RJ-45 translucent lightpipe lens
                b.append_chamfered_box(
                    {part.center_mm.x, part.center_mm.y, part.center_mm.z},
                    {part.size_mm.x, part.size_mm.y, part.size_mm.z}, 0.18f, 0.0f,
                    part.color_rgb, 0.14f, 0.04f, part.id);
            }
            mesh.ranges.push_back({SubmeshKind::LedLens, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, part.id});
        }
    }

    return mesh;
}

inline uint64_t hash_mesh(const MeshData& mesh) noexcept {
    uint64_t h = 14695981039346656037ULL;
    const auto v_count = static_cast<uint64_t>(mesh.vertices.size());
    const auto i_count = static_cast<uint64_t>(mesh.indices.size());
    const auto r_count = static_cast<uint64_t>(mesh.ranges.size());
    h = fnv1a64_val(v_count, h);
    h = fnv1a64_val(i_count, h);
    h = fnv1a64_val(r_count, h);

    for (const auto& v : mesh.vertices) {
        h = fnv1a64_float(v.pos.x, h);
        h = fnv1a64_float(v.pos.y, h);
        h = fnv1a64_float(v.pos.z, h);
        h = fnv1a64_float(v.normal.x, h);
        h = fnv1a64_float(v.normal.y, h);
        h = fnv1a64_float(v.normal.z, h);
        h = fnv1a64_float(v.uv.x, h);
        h = fnv1a64_float(v.uv.y, h);
        h = fnv1a64_float(v.color.x, h);
        h = fnv1a64_float(v.color.y, h);
        h = fnv1a64_float(v.color.z, h);
        h = fnv1a64_float(v.roughness, h);
        h = fnv1a64_float(v.metallic, h);
        h = fnv1a64_val(v.part_id, h);
    }
    for (uint32_t idx : mesh.indices) {
        h = fnv1a64_val(idx, h);
    }
    for (const auto& r : mesh.ranges) {
        const auto kind_u8 = static_cast<uint8_t>(r.kind);
        h = fnv1a64_val(kind_u8, h);
        h = fnv1a64_val(r.index_offset, h);
        h = fnv1a64_val(r.index_count, h);
        h = fnv1a64_val(r.owner_part_id, h);
    }
    return h;
}

} // namespace vzlab::bench::d3d
