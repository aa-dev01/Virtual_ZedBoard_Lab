#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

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
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const Vec3 un = normalized(n);
        mesh.vertices.push_back({p0, un, uv0, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p1, un, uv1, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p2, un, uv2, color, roughness, metallic, part_id});
        mesh.vertices.push_back({p3, un, uv3, color, roughness, metallic, part_id});
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 1u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 0u);
        mesh.indices.push_back(base + 2u);
        mesh.indices.push_back(base + 3u);
    }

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

        // +Y top (CCW from above: (-x,-z) -> (-x,+z) -> (+x,+z) -> (+x,-z))
        append_quad(
            pt(-hx, hy, -hz), pt(-hx, hy, hz), pt(hx, hy, hz), pt(hx, hy, -hz),
            dir(0.0f, 1.0f, 0.0f), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            color, roughness, metallic, part_id);
        // -Y bottom
        append_quad(
            pt(-hx, -hy, hz), pt(-hx, -hy, -hz), pt(hx, -hy, -hz), pt(hx, -hy, hz),
            dir(0.0f, -1.0f, 0.0f), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            color, roughness, metallic, part_id);
        // +X right
        append_quad(
            pt(hx, hy, hz), pt(hx, -hy, hz), pt(hx, -hy, -hz), pt(hx, hy, -hz),
            dir(1.0f, 0.0f, 0.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        // -X left
        append_quad(
            pt(-hx, hy, -hz), pt(-hx, -hy, -hz), pt(-hx, -hy, hz), pt(-hx, hy, hz),
            dir(-1.0f, 0.0f, 0.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        // +Z front
        append_quad(
            pt(-hx, hy, hz), pt(-hx, -hy, hz), pt(hx, -hy, hz), pt(hx, hy, hz),
            dir(0.0f, 0.0f, 1.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        // -Z back
        append_quad(
            pt(hx, hy, -hz), pt(hx, -hy, -hz), pt(-hx, -hy, -hz), pt(-hx, hy, -hz),
            dir(0.0f, 0.0f, -1.0f), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
    }

    void append_beveled_box(
        const Vec3& center,
        const Vec3& size,
        float bevel,
        float yaw_deg,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const float b = std::min({bevel, size.x * 0.25f, size.y * 0.35f, size.z * 0.25f});
        if (b <= 1e-4f) {
            append_box(center, size, yaw_deg, color, roughness, metallic, part_id);
            return;
        }
        // Main body + slightly inset chamfered top cap
        const float main_h = size.y - b;
        append_box(
            {center.x, center.y - b * 0.5f, center.z},
            {size.x, main_h, size.z},
            yaw_deg, color, roughness, metallic, part_id);

        const float hx0 = size.x * 0.5f;
        const float hz0 = size.z * 0.5f;
        const float hx1 = hx0 - b;
        const float hz1 = hz0 - b;
        const float y0 = size.y * 0.5f - b;
        const float y1 = size.y * 0.5f;

        auto pt = [&](float x, float y, float z) {
            return transform_local({x, y, z}, center, yaw_deg);
        };
        auto dir = [&](const Vec3& v) {
            return normalized(rotate_local_dir(v, yaw_deg));
        };

        // Top face
        append_quad(
            pt(-hx1, y1, -hz1), pt(-hx1, y1, hz1), pt(hx1, y1, hz1), pt(hx1, y1, -hz1),
            dir({0.0f, 1.0f, 0.0f}), {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            color, roughness, metallic, part_id);
        // 4 beveled edge slopes
        append_quad(
            pt(-hx1, y1, hz1), pt(-hx0, y0, hz0), pt(hx0, y0, hz0), pt(hx1, y1, hz1),
            dir({0.0f, 1.0f, 1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(hx1, y1, -hz1), pt(hx0, y0, -hz0), pt(-hx0, y0, -hz0), pt(-hx1, y1, -hz1),
            dir({0.0f, 1.0f, -1.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(hx1, y1, hz1), pt(hx0, y0, hz0), pt(hx0, y0, -hz0), pt(hx1, y1, -hz1),
            dir({1.0f, 1.0f, 0.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
        append_quad(
            pt(-hx1, y1, -hz1), pt(-hx0, y0, -hz0), pt(-hx0, y0, hz0), pt(-hx1, y1, hz1),
            dir({-1.0f, 1.0f, 0.0f}), {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            color, roughness, metallic, part_id);
    }

    void append_cylinder(
        const Vec3& center,
        float radius,
        float height,
        uint32_t segments,
        const Vec3& color,
        float roughness,
        float metallic,
        uint32_t part_id) {
        const float hy = height * 0.5f;
        const uint32_t segs = std::max(segments, 6u);
        for (uint32_t i = 0u; i < segs; ++i) {
            const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);

            const Vec3 p0_top{center.x + radius * c0, center.y + hy, center.z + radius * s0};
            const Vec3 p1_top{center.x + radius * c1, center.y + hy, center.z + radius * s1};
            const Vec3 p0_bot{center.x + radius * c0, center.y - hy, center.z + radius * s0};
            const Vec3 p1_bot{center.x + radius * c1, center.y - hy, center.z + radius * s1};

            const Vec3 side_n = normalized({(c0 + c1) * 0.5f, 0.0f, (s0 + s1) * 0.5f});
            append_quad(
                p0_top, p0_bot, p1_bot, p1_top,
                side_n, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
                color, roughness, metallic, part_id);

            // Top cap triangle
            const auto top_base = static_cast<uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back({{center.x, center.y + hy, center.z}, {0.0f, 1.0f, 0.0f}, {0.5f, 0.5f}, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p1_top, {0.0f, 1.0f, 0.0f}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p0_top, {0.0f, 1.0f, 0.0f}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, color, roughness, metallic, part_id});
            mesh.indices.push_back(top_base);
            mesh.indices.push_back(top_base + 1u);
            mesh.indices.push_back(top_base + 2u);

            // Bottom cap triangle
            const auto bot_base = static_cast<uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back({{center.x, center.y - hy, center.z}, {0.0f, -1.0f, 0.0f}, {0.5f, 0.5f}, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p0_bot, {0.0f, -1.0f, 0.0f}, {0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, color, roughness, metallic, part_id});
            mesh.vertices.push_back({p1_bot, {0.0f, -1.0f, 0.0f}, {0.5f + 0.5f * c1, 0.5f + 0.5f * s1}, color, roughness, metallic, part_id});
            mesh.indices.push_back(bot_base);
            mesh.indices.push_back(bot_base + 1u);
            mesh.indices.push_back(bot_base + 2u);
        }
    }

    void append_pmod_header(const PartSpec& part) {
        const float base_y = kBoardThicknessMm;
        const float w = part.size_mm.x;
        const float h = part.size_mm.y;
        const float d = part.size_mm.z;
        const float wall = 1.2f;
        const Vec3 plastic{0.10f, 0.11f, 0.13f};
        const Vec3 gold{0.92f, 0.75f, 0.28f};

        auto add_local_box = [&](const Vec3& local_c, const Vec3& s, const Vec3& col, float rough, float metal) {
            const Vec3 wc = transform_local(local_c, {part.center_mm.x, base_y, part.center_mm.z}, part.yaw_deg);
            append_box(wc, s, part.yaw_deg, col, rough, metal, part.id);
        };

        // Shroud floor + 4 perimeter walls
        add_local_box({0.0f, 1.0f, 0.0f}, {w, 2.0f, d}, plastic, 0.65f, 0.0f);
        add_local_box({0.0f, h * 0.5f, -d * 0.5f + wall * 0.5f}, {w, h, wall}, plastic, 0.65f, 0.0f);
        add_local_box({0.0f, h * 0.5f, d * 0.5f - wall * 0.5f}, {w, h, wall}, plastic, 0.65f, 0.0f);
        add_local_box({-w * 0.5f + wall * 0.5f, h * 0.5f, 0.0f}, {wall, h, d - 2.0f * wall}, plastic, 0.65f, 0.0f);
        add_local_box({w * 0.5f - wall * 0.5f, h * 0.5f, 0.0f}, {wall, h, d - 2.0f * wall}, plastic, 0.65f, 0.0f);

        // 2x6 gold square pins matching pmod_pin_specs() exact offsets
        for (int row = 0; row < 2; ++row) {
            const float lz = (row == 0) ? -1.27f : 1.27f;
            for (int col = 0; col < 6; ++col) {
                const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                add_local_box({lx, 4.2f, lz}, {0.64f, 6.8f, 0.64f}, gold, 0.22f, 0.92f);
            }
        }
    }

    void append_heatsink(const PartSpec& part) {
        const float base_y = kBoardThicknessMm;
        const float base_h = 2.4f;
        const Vec3 black_alu{0.15f, 0.16f, 0.19f};
        append_box(
            {part.center_mm.x, base_y + base_h * 0.5f, part.center_mm.z},
            {part.size_mm.x, base_h, part.size_mm.z},
            part.yaw_deg, black_alu, 0.35f, 0.80f, part.id);

        constexpr int kNumFins = 7;
        const float fin_h = part.size_mm.y - base_h;
        const float fin_t = 1.15f;
        const float span = part.size_mm.z - fin_t;
        for (int i = 0; i < kNumFins; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kNumFins - 1);
            const float fz = part.center_mm.z - span * 0.5f + t * span;
            append_box(
                {part.center_mm.x, base_y + base_h + fin_h * 0.5f, fz},
                {part.size_mm.x, fin_h, fin_t},
                part.yaw_deg, black_alu, 0.32f, 0.82f, part.id);
        }
    }
};

} // namespace detail

inline MeshData generate_zedboard_mesh() {
    MeshData mesh;
    detail::MeshBuilder b{mesh};

    const float hw = kBoardWidthMm * 0.5f;
    const float hd = kBoardDepthMm * 0.5f;

    // 1. BoardTop (single crisp quad at y = kBoardThicknessMm with [0,1] UV)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const Vec3 pcb_col{0.043f, 0.298f, 0.188f};
        b.append_quad(
            {-hw, kBoardThicknessMm, -hd},
            {-hw, kBoardThicknessMm, hd},
            {hw, kBoardThicknessMm, hd},
            {hw, kBoardThicknessMm, -hd},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            pcb_col, 0.42f, 0.05f, 0u);
        mesh.ranges.push_back({SubmeshKind::BoardTop, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 2. DeskPlane (420 x 340 mm studio desk at y = -2.0 mm)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const Vec3 desk_col{0.10f, 0.11f, 0.13f};
        b.append_quad(
            {-210.0f, -2.0f, -170.0f},
            {-210.0f, -2.0f, 170.0f},
            {210.0f, -2.0f, 170.0f},
            {210.0f, -2.0f, -170.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            desk_col, 0.85f, 0.04f, 0u);
        mesh.ranges.push_back({SubmeshKind::DeskPlane, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 3. StaticParts (PCB sides/bottom, housings, connectors, silicon, LEDs, standoffs)
    {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const Vec3 edge_col{0.06f, 0.22f, 0.14f};

        // PCB bottom and 4 edge walls
        b.append_quad(
            {-hw, 0.0f, hd}, {-hw, 0.0f, -hd}, {hw, 0.0f, -hd}, {hw, 0.0f, hd},
            {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            edge_col, 0.55f, 0.05f, 0u);
        b.append_quad(
            {-hw, kBoardThicknessMm, hd}, {-hw, 0.0f, hd}, {hw, 0.0f, hd}, {hw, kBoardThicknessMm, hd},
            {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            edge_col, 0.55f, 0.05f, 0u);
        b.append_quad(
            {hw, kBoardThicknessMm, -hd}, {hw, 0.0f, -hd}, {-hw, 0.0f, -hd}, {-hw, kBoardThicknessMm, -hd},
            {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            edge_col, 0.55f, 0.05f, 0u);
        b.append_quad(
            {hw, kBoardThicknessMm, hd}, {hw, 0.0f, hd}, {hw, 0.0f, -hd}, {hw, kBoardThicknessMm, -hd},
            {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            edge_col, 0.55f, 0.05f, 0u);
        b.append_quad(
            {-hw, kBoardThicknessMm, -hd}, {-hw, 0.0f, -hd}, {-hw, 0.0f, hd}, {-hw, kBoardThicknessMm, hd},
            {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
            edge_col, 0.55f, 0.05f, 0u);

        for (const auto& part : kBoardParts) {
            switch (part.kind) {
            case PartKind::PcbSlab:
                break;
            case PartKind::SlideSwitch: {
                // Switch base body (steel bezel + dark slot housing)
                b.append_box(
                    {part.center_mm.x, kBoardThicknessMm + 1.2f, part.center_mm.z},
                    {part.size_mm.x, 2.4f, part.size_mm.z},
                    part.yaw_deg, part.color_rgb, 0.45f, 0.35f, part.id);
                if (!part.interactive) {
                    // Static SW8 POWER red toggle lever in ON (-Z) tilt
                    b.append_box(
                        {part.center_mm.x, kBoardThicknessMm + 3.2f, part.center_mm.z - 0.8f},
                        {2.4f, 2.6f, 2.4f},
                        part.yaw_deg, {0.82f, 0.14f, 0.14f}, 0.42f, 0.0f, part.id);
                }
                break;
            }
            case PartKind::TactButton: {
                // Tact switch base frame
                b.append_box(
                    {part.center_mm.x, kBoardThicknessMm + 1.1f, part.center_mm.z},
                    {part.size_mm.x, 2.2f, part.size_mm.z},
                    part.yaw_deg, {0.72f, 0.74f, 0.77f}, 0.30f, 0.85f, part.id);
                break;
            }
            case PartKind::LedSmd: {
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.25f, part.yaw_deg,
                    part.color_rgb, 0.20f, 0.05f, part.id);
                break;
            }
            case PartKind::OledModule: {
                // OLED dark PCB carrier + bezel frame
                b.append_box(
                    {part.center_mm.x, kBoardThicknessMm + 1.8f, part.center_mm.z},
                    {part.size_mm.x, 3.6f, part.size_mm.z},
                    part.yaw_deg, {0.06f, 0.07f, 0.09f}, 0.55f, 0.05f, part.id);
                b.append_box(
                    {part.center_mm.x, kBoardThicknessMm + 4.0f, part.center_mm.z},
                    {31.0f, 0.9f, 10.6f},
                    part.yaw_deg, {0.09f, 0.10f, 0.12f}, 0.35f, 0.10f, part.id);
                break;
            }
            case PartKind::PmodHeader2x6:
                b.append_pmod_header(part);
                break;
            case PartKind::Heatsink:
                b.append_heatsink(part);
                break;
            case PartKind::IcPackage:
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.3f, part.yaw_deg,
                    part.color_rgb, 0.45f, 0.04f, part.id);
                break;
            case PartKind::Rj45Jack: {
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.6f, part.yaw_deg,
                    part.color_rgb, 0.26f, 0.88f, part.id);
                // Recessed dark RJ-45 aperture at top/front edge
                b.append_box(
                    {part.center_mm.x, part.center_mm.y - 0.8f, part.center_mm.z - part.size_mm.z * 0.5f + 0.6f},
                    {12.2f, 9.2f, 1.4f},
                    part.yaw_deg, {0.04f, 0.04f, 0.05f}, 0.70f, 0.0f, part.id);
                break;
            }
            case PartKind::AudioJack: {
                b.append_box(
                    part.center_mm, part.size_mm, part.yaw_deg,
                    part.color_rgb, 0.45f, 0.05f, part.id);
                // Metallic TRS collar at board edge
                b.append_box(
                    {part.center_mm.x, part.center_mm.y, part.center_mm.z - part.size_mm.z * 0.5f - 0.5f},
                    {4.8f, 4.8f, 1.2f},
                    part.yaw_deg, {0.82f, 0.83f, 0.86f}, 0.25f, 0.90f, part.id);
                break;
            }
            case PartKind::VgaPort: {
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.5f, part.yaw_deg,
                    part.color_rgb, 0.45f, 0.05f, part.id);
                b.append_box(
                    {part.center_mm.x, part.center_mm.y, part.center_mm.z - part.size_mm.z * 0.5f - 0.6f},
                    {28.0f, 10.6f, 1.4f},
                    part.yaw_deg, {0.76f, 0.78f, 0.82f}, 0.24f, 0.90f, part.id);
                break;
            }
            case PartKind::HdmiPort:
            case PartKind::MicroUsb:
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.3f, part.yaw_deg,
                    part.color_rgb, 0.25f, 0.88f, part.id);
                break;
            case PartKind::BarrelJack: {
                b.append_box(
                    part.center_mm, part.size_mm, part.yaw_deg,
                    part.color_rgb, 0.55f, 0.05f, part.id);
                b.append_cylinder(
                    {part.center_mm.x, part.center_mm.y, part.center_mm.z - part.size_mm.z * 0.5f + 0.5f},
                    2.6f, 1.8f, 12u, {0.75f, 0.77f, 0.80f}, 0.25f, 0.85f, part.id);
                break;
            }
            case PartKind::XadcHeader:
            case PartKind::JtagHeader:
            case PartKind::JumperBank:
            case PartKind::FmcConnector:
                b.append_beveled_box(
                    part.center_mm, part.size_mm, 0.4f, part.yaw_deg,
                    part.color_rgb, 0.55f, 0.05f, part.id);
                break;
            case PartKind::MountingHole: {
                // Top silver ring/screw head + brass standoff pillar underneath PCB (y = -2.0..0.0)
                b.append_cylinder(
                    {part.center_mm.x, kBoardThicknessMm + 0.35f, part.center_mm.z},
                    2.75f, 0.7f, 16u, part.color_rgb, 0.22f, 0.92f, part.id);
                b.append_cylinder(
                    {part.center_mm.x, -1.0f, part.center_mm.z},
                    2.3f, 2.0f, 8u, {0.76f, 0.64f, 0.30f}, 0.30f, 0.88f, part.id);
                break;
            }
            }
        }
        mesh.ranges.push_back({SubmeshKind::StaticParts, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, 0u});
    }

    // 4. SwitchLever ranges (8 interactive user switches SW7..SW0 in local pivot frame [-h/2..+h/2])
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::SlideSwitch && part.interactive) {
            const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
            b.append_beveled_box(
                {0.0f, 0.0f, 0.0f},
                {2.2f, 3.6f, 2.2f},
                0.25f, 0.0f,
                {0.88f, 0.89f, 0.92f}, 0.32f, 0.25f, part.id);
            mesh.ranges.push_back({SubmeshKind::SwitchLever, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, part.id});
        }
    }

    // 5. ButtonPlunger ranges (9 tactile pushbuttons in local frame centered at origin)
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::TactButton) {
            const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
            b.append_cylinder(
                {0.0f, 0.0f, 0.0f},
                1.75f, 1.8f, 14u,
                part.color_rgb, 0.42f, 0.05f, part.id);
            mesh.ranges.push_back({SubmeshKind::ButtonPlunger, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, part.id});
        }
    }

    // 6. OledGlass range (128x32 OLED active glass quad with [0,1] UV top-left -> bottom-right)
    if (const PartSpec* oled = find_part_by_name("DISP1")) {
        const uint32_t offset = static_cast<uint32_t>(mesh.indices.size());
        const float y = kBoardThicknessMm + 4.52f;
        const float gx = 13.5f;
        const float gz = 4.1f;
        b.append_quad(
            {oled->center_mm.x - gx, y, oled->center_mm.z - gz},
            {oled->center_mm.x - gx, y, oled->center_mm.z + gz},
            {oled->center_mm.x + gx, y, oled->center_mm.z + gz},
            {oled->center_mm.x + gx, y, oled->center_mm.z - gz},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
            {0.02f, 0.03f, 0.05f}, 0.10f, 0.05f, oled->id);
        mesh.ranges.push_back({SubmeshKind::OledGlass, offset, static_cast<uint32_t>(mesh.indices.size()) - offset, oled->id});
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
