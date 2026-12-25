#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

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
    BoardTop = 0, StaticParts, SwitchLever, ButtonPlunger, OledGlass, DeskPlane, LedLens,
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
    uint32_t total_triangles() const noexcept { return static_cast<uint32_t>(indices.size() / 3u); }
};

namespace detail {

struct MeshBuilder {
    MeshData& mesh;

    static Vec3 transform_local(const Vec3& p, const Vec3& center, float yaw_deg) noexcept;
    static Vec3 rotate_local_dir(const Vec3& d, float yaw_deg) noexcept;

    void append_oriented_tri(
        const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& n,
        const Vec2& uv0, const Vec2& uv1, const Vec2& uv2,
        const Vec3& color, float roughness, float metallic, uint32_t part_id);
    void append_quad(
        const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& n,
        const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
        const Vec3& color, float roughness, float metallic, uint32_t part_id);
    void append_box(
        const Vec3& center, const Vec3& size, float yaw_deg,
        const Vec3& color, float roughness, float metallic, uint32_t part_id);
    void append_chamfered_box(
        const Vec3& center, const Vec3& size, float bevel, float yaw_deg,
        const Vec3& color, float roughness, float metallic, uint32_t part_id);
    void append_cylinder(
        int axis, const Vec3& center, float radius, float length, uint32_t segments, float bevel,
        const Vec3& color, float roughness, float metallic, uint32_t part_id, float phase_rad = 0.0f);
    void append_cylinder_y(const Vec3& c, float r, float h, uint32_t segs, float bev, const Vec3& col, float ro, float me, uint32_t pid, float ph = 0.0f) {
        append_cylinder(1, c, r, h, segs, bev, col, ro, me, pid, ph);
    }
    void append_cylinder_z(const Vec3& c, float r, float d, uint32_t segs, float bev, const Vec3& col, float ro, float me, uint32_t pid, float ph = 0.0f) {
        append_cylinder(2, c, r, d, segs, bev, col, ro, me, pid, ph);
    }
    void append_cylinder_x(const Vec3& c, float r, float l, uint32_t segs, float bev, const Vec3& col, float ro, float me, uint32_t pid) {
        append_cylinder(0, c, r, l, segs, bev, col, ro, me, pid, 0.0f);
    }
    void append_hollow_cylinder_y(
        const Vec3& center, float r_outer, float r_inner, float height, uint32_t segments,
        const Vec3& outer_col, const Vec3& inner_col,
        float outer_rough, float outer_metal, float inner_rough, float inner_metal, uint32_t part_id);
    void append_hollow_cylinder_z(
        const Vec3& center, float r_outer, float r_inner, float depth, uint32_t segments,
        const Vec3& outer_col, const Vec3& inner_col,
        float outer_rough, float outer_metal, uint32_t part_id, bool cap_back_bore = true);
    void append_trapezoid_shell_z(
        const Vec3& center, float w_top, float w_bot, float h, float depth, float wall, float yaw_deg,
        const Vec3& shell_col, const Vec3& cavity_col, float shell_rough, float shell_metal, uint32_t part_id);
    void append_smd_cap(
        const Vec3& center, float len_x, float h_y, float wid_z, float yaw_deg, uint32_t part_id, bool is_resistor = false);
};

} // namespace detail

MeshData generate_zedboard_mesh();
uint64_t hash_mesh(const MeshData& mesh) noexcept;

} // namespace vzlab::bench::d3d
