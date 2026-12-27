#include "bench/3d/board_model.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/silkscreen.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <initializer_list>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace vzlab::bench::d3d {

// ============================================================================
// 1. Board Model Cache & Layout Hash
// ============================================================================
uint64_t board_layout_hash() noexcept {
    static const uint64_t kHash = []() noexcept {
        uint64_t h = 14695981039346656037ULL;
        for (float v : {kBoardWidthMm, kBoardDepthMm, kBoardThicknessMm, kBoardStandoffHeightMm}) h = fnv1a64_float(v, h);
        for (const auto& p : kBoardParts) {
            h = fnv1a64_val(p.id, h);
            h = fnv1a64_val(static_cast<uint8_t>(p.kind), h);
            h = fnv1a64_bytes(p.name.data(), p.name.size(), h);
            h = fnv1a64_bytes(p.silkscreen.data(), p.silkscreen.size(), h);
            for (float v : {p.center_mm.x, p.center_mm.y, p.center_mm.z, p.size_mm.x, p.size_mm.y, p.size_mm.z, p.yaw_deg})
                h = fnv1a64_float(v, h);
            h = fnv1a64_val(p.signal_net_id, h);
            h = fnv1a64_val(p.bit_index, h);
            h = fnv1a64_val(p.emissive_index, h);
            h = fnv1a64_val(p.variant, h);
        }
        return h;
    }();
    return kHash;
}

const std::array<PmodPinSpec, 32>& cached_pmod_pin_specs() noexcept {
    static const std::array<PmodPinSpec, 32> kPins = []() noexcept {
        std::array<PmodPinSpec, 32> out{};
        constexpr std::array<std::string_view, 4> kNames{"JA", "JB", "JC", "JD"};
        constexpr std::array<uint32_t, 4> kNets{27u, 35u, 43u, 51u};
        constexpr std::array<uint8_t, 8> kNums{1u, 2u, 3u, 4u, 7u, 8u, 9u, 10u};
        std::size_t idx = 0u;
        for (std::size_t p = 0; p < 4u; ++p) {
            const PartSpec* hdr = find_part_by_name(kNames[p]);
            if (!hdr) continue;
            const float rad = hdr->yaw_deg * kDegToRad, c = std::cos(rad), s = std::sin(rad);
            for (std::size_t row = 0; row < 2u; ++row) {
                const float lz = row == 0u ? -4.30f : -1.76f;
                for (std::size_t col = 0; col < 4u; ++col) {
                    const float lx = (static_cast<float>(5 - static_cast<int>(col)) - 2.5f) * 2.54f;
                    const float wx = hdr->center_mm.x + lx * c + lz * s, wz = hdr->center_mm.z - lx * s + lz * c;
                    const std::size_t sig = row * 4u + col;
                    out[idx++] = {kNets[p] + static_cast<uint32_t>(sig), kNames[p], kNums[sig],
                                  OBB::from_center_size_yaw({wx, kBoardThicknessMm + 2.6f, wz}, {2.0f, 5.0f, 2.0f}, hdr->yaw_deg),
                                  {wx, kBoardThicknessMm + (row == 0u ? 4.8f : 2.3f), wz}};
                }
            }
        }
        return out;
    }();
    return kPins;
}

const std::array<OBB, kBoardParts.size()>& cached_board_obbs() noexcept {
    static const std::array<OBB, kBoardParts.size()> kObbs = []() noexcept {
        std::array<OBB, kBoardParts.size()> out{};
        for (std::size_t i = 0; i < kBoardParts.size(); ++i)
            out[i] = OBB::from_center_size_yaw(kBoardParts[i].center_mm, kBoardParts[i].size_mm, kBoardParts[i].yaw_deg);
        return out;
    }();
    return kObbs;
}

// ============================================================================
// 2. Procedural 3D Mesh Builder & ZedBoard Geometry (bit-exact golden hash)
// ============================================================================
namespace detail {

Vec3 MeshBuilder::transform_local(const Vec3& p, const Vec3& center, float yaw_deg) noexcept {
    if (yaw_deg == 0.0f) return center + p;
    const float r = yaw_deg * kDegToRad, c = std::cos(r), s = std::sin(r);
    return {center.x + p.x * c + p.z * s, center.y + p.y, center.z - p.x * s + p.z * c};
}

Vec3 MeshBuilder::rotate_local_dir(const Vec3& d, float yaw_deg) noexcept {
    if (yaw_deg == 0.0f) return d;
    const float r = yaw_deg * kDegToRad, c = std::cos(r), s = std::sin(r);
    return {d.x * c + d.z * s, d.y, -d.x * s + d.z * c};
}

void MeshBuilder::append_oriented_tri(
    const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& n,
    const Vec2& uv0, const Vec2& uv1, const Vec2& uv2,
    const Vec3& col, float ro, float me, uint32_t pid) {
    const Vec3 un = normalized(n);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const bool flip = dot(cross(p1 - p0, p2 - p0), un) < 0.0f;
    mesh.vertices.push_back({p0, un, uv0, col, ro, me, pid});
    mesh.vertices.push_back({flip ? p2 : p1, un, flip ? uv2 : uv1, col, ro, me, pid});
    mesh.vertices.push_back({flip ? p1 : p2, un, flip ? uv1 : uv2, col, ro, me, pid});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1u, base + 2u});
}

void MeshBuilder::append_quad(
    const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, const Vec3& n,
    const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
    const Vec3& col, float ro, float me, uint32_t pid) {
    const Vec3 un = normalized(n);
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    const bool flip = dot(cross(p1 - p0, p2 - p0), un) < 0.0f;
    mesh.vertices.push_back({p0, un, uv0, col, ro, me, pid});
    mesh.vertices.push_back({flip ? p3 : p1, un, flip ? uv3 : uv1, col, ro, me, pid});
    mesh.vertices.push_back({p2, un, uv2, col, ro, me, pid});
    mesh.vertices.push_back({flip ? p1 : p3, un, flip ? uv1 : uv3, col, ro, me, pid});
    mesh.indices.insert(mesh.indices.end(), {base, base + 1u, base + 2u, base, base + 2u, base + 3u});
}

void MeshBuilder::append_box(
    const Vec3& c, const Vec3& s, float yaw, const Vec3& col, float ro, float me, uint32_t pid) {
    const float hx = s.x * 0.5f, hy = s.y * 0.5f, hz = s.z * 0.5f;
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, c, yaw); };
    auto dn = [&](float x, float y, float z) { return rotate_local_dir({x, y, z}, yaw); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    append_quad(pt(-hx, hy, -hz), pt(-hx, hy, hz), pt(hx, hy, hz), pt(hx, hy, -hz), dn(0, 1, 0), u00, u01, u11, u10, col, ro, me, pid);
    append_quad(pt(-hx, -hy, hz), pt(-hx, -hy, -hz), pt(hx, -hy, -hz), pt(hx, -hy, hz), dn(0, -1, 0), u00, u01, u11, u10, col, ro, me, pid);
    append_quad(pt(hx, hy, hz), pt(hx, -hy, hz), pt(hx, -hy, -hz), pt(hx, hy, -hz), dn(1, 0, 0), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(-hx, hy, -hz), pt(-hx, -hy, -hz), pt(-hx, -hy, hz), pt(-hx, hy, hz), dn(-1, 0, 0), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(-hx, hy, hz), pt(-hx, -hy, hz), pt(hx, -hy, hz), pt(hx, hy, hz), dn(0, 0, 1), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(hx, hy, -hz), pt(hx, -hy, -hz), pt(-hx, -hy, -hz), pt(-hx, hy, -hz), dn(0, 0, -1), u01, u00, u10, u11, col, ro, me, pid);
}

void MeshBuilder::append_chamfered_box(
    const Vec3& c, const Vec3& s, float bev, float yaw, const Vec3& col, float ro, float me, uint32_t pid) {
    const float hx = s.x * 0.5f, hy = s.y * 0.5f, hz = s.z * 0.5f;
    const float b = std::min({bev, hx * 0.42f, hy * 0.42f, hz * 0.42f});
    if (b <= 1e-4f) { append_box(c, s, yaw, col, ro, me, pid); return; }
    const float ix = hx - b, iy = hy - b, iz = hz - b;
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, c, yaw); };
    auto dn = [&](const Vec3& v) { return normalized(rotate_local_dir(v, yaw)); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};

    append_quad(pt(-ix, hy, -iz), pt(-ix, hy, iz), pt(ix, hy, iz), pt(ix, hy, -iz), dn({0, 1, 0}), u00, u01, u11, u10, col, ro, me, pid);
    append_quad(pt(-ix, -hy, iz), pt(-ix, -hy, -iz), pt(ix, -hy, -iz), pt(ix, -hy, iz), dn({0, -1, 0}), u00, u01, u11, u10, col, ro, me, pid);
    append_quad(pt(hx, iy, iz), pt(hx, -iy, iz), pt(hx, -iy, -iz), pt(hx, iy, -iz), dn({1, 0, 0}), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(-hx, iy, -iz), pt(-hx, -iy, -iz), pt(-hx, -iy, iz), pt(-hx, iy, iz), dn({-1, 0, 0}), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(-ix, iy, hz), pt(-ix, -iy, hz), pt(ix, -iy, hz), pt(ix, iy, hz), dn({0, 0, 1}), u01, u00, u10, u11, col, ro, me, pid);
    append_quad(pt(ix, iy, -hz), pt(ix, -iy, -hz), pt(-ix, -iy, -hz), pt(-ix, iy, -hz), dn({0, 0, -1}), u01, u00, u10, u11, col, ro, me, pid);

    for (float sy : {-1.f, 1.f}) for (float sz : {-1.f, 1.f})
        append_quad(pt(-ix, sy * hy, sz * iz), pt(-ix, sy * iy, sz * hz), pt(ix, sy * iy, sz * hz), pt(ix, sy * hy, sz * iz), dn({0, sy, sz}), u00, u01, u11, u10, col, ro, me, pid);
    for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f})
        append_quad(pt(sx * ix, sy * hy, -iz), pt(sx * ix, sy * hy, iz), pt(sx * hx, sy * iy, iz), pt(sx * hx, sy * iy, -iz), dn({sx, sy, 0}), u00, u01, u11, u10, col, ro, me, pid);
    for (float sx : {-1.f, 1.f}) for (float sz : {-1.f, 1.f})
        append_quad(pt(sx * hx, iy, sz * iz), pt(sx * hx, -iy, sz * iz), pt(sx * ix, -iy, sz * hz), pt(sx * ix, iy, sz * hz), dn({sx, 0, sz}), u01, u00, u10, u11, col, ro, me, pid);
    for (float sx : {-1.f, 1.f}) for (float sy : {-1.f, 1.f}) for (float sz : {-1.f, 1.f})
        append_oriented_tri(pt(sx * hx, sy * iy, sz * iz), pt(sx * ix, sy * hy, sz * iz), pt(sx * ix, sy * iy, sz * hz), dn({sx, sy, sz}), u00, {0.5f, 1.0f}, u10, col, ro, me, pid);
}

void MeshBuilder::append_cylinder(
    int axis, const Vec3& center, float radius, float length, uint32_t segments, float bevel,
    const Vec3& col, float ro, float me, uint32_t pid, float phase_rad) {
    const uint32_t segs = std::max(segments, 6u);
    const float hl = length * 0.5f, b = std::min({bevel, radius * 0.35f, hl * 0.40f}), r_cap = radius - b, l_in = hl - b;
    auto mk = [&](float u, float v, float w) noexcept -> Vec3 {
        return axis == 1 ? Vec3{center.x + u, center.y + w, center.z + v}
             : axis == 2 ? Vec3{center.x + u, center.y + v, center.z - w}
                         : Vec3{center.x - w, center.y + u, center.z + v};
    };
    auto nd = [&](float u, float v, float w) noexcept -> Vec3 {
        return normalized(axis == 1 ? Vec3{u, w, v} : axis == 2 ? Vec3{u, v, -w} : Vec3{-w, u, v});
    };
    const Vec3 cap_n = axis == 1 ? Vec3{0, 1, 0} : axis == 2 ? Vec3{0, 0, -1} : Vec3{-1, 0, 0};
    constexpr Vec2 u01{0, 1}, u00{0, 0}, u10{1, 0}, u11{1, 1};
    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = phase_rad + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = phase_rad + (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 p0a = mk(radius * c0, radius * s0, l_in), p1a = mk(radius * c1, radius * s1, l_in);
        const Vec3 p0b = mk(radius * c0, radius * s0, -l_in), p1b = mk(radius * c1, radius * s1, -l_in);
        const Vec3 c0a = mk(r_cap * c0, r_cap * s0, hl), c1a = mk(r_cap * c1, r_cap * s1, hl);
        const Vec3 c0b = mk(r_cap * c0, r_cap * s0, -hl), c1b = mk(r_cap * c1, r_cap * s1, -hl);
        const Vec3 sn = nd(c0 + c1, s0 + s1, 0.0f);
        const Vec2 uv0{0.5f + 0.5f * c0, 0.5f + 0.5f * s0}, uv1{0.5f + 0.5f * c1, 0.5f + 0.5f * s1};
        const Vec2 ua = u01, ub = axis == 1 ? u00 : u11, uc = u10, ud = axis == 1 ? u11 : u00;
        const Vec3 bn_a = normalized(sn + cap_n), bn_b = normalized(sn - cap_n);
        if (axis == 2) {
            append_quad(p0a, p1a, p1b, p0b, sn, ua, ub, uc, ud, col, ro, me, pid);
            if (b > 1e-4f) {
                append_quad(c0a, c1a, p1a, p0a, bn_a, ua, ub, uc, ud, col, ro, me, pid);
                append_quad(p0b, p1b, c1b, c0b, bn_b, ua, ub, uc, ud, col, ro, me, pid);
            }
        } else {
            append_quad(p0a, p0b, p1b, p1a, sn, ua, ub, uc, ud, col, ro, me, pid);
            if (b > 1e-4f) {
                append_quad(c0a, p0a, p1a, c1a, bn_a, ua, ub, uc, ud, col, ro, me, pid);
                append_quad(p0b, c0b, c1b, p1b, bn_b, ua, ub, uc, ud, col, ro, me, pid);
            }
        }
        if (axis == 1) {
            append_oriented_tri(mk(0, 0, hl), c1a, c0a, cap_n, {0.5f, 0.5f}, uv1, uv0, col, ro, me, pid);
            append_oriented_tri(mk(0, 0, -hl), c0b, c1b, -cap_n, {0.5f, 0.5f}, uv0, uv1, col, ro, me, pid);
        } else {
            append_oriented_tri(mk(0, 0, hl), c0a, c1a, cap_n, {0.5f, 0.5f}, uv0, uv1, col, ro, me, pid);
            append_oriented_tri(mk(0, 0, -hl), c1b, c0b, -cap_n, {0.5f, 0.5f}, uv1, uv0, col, ro, me, pid);
        }
    }
}

void MeshBuilder::append_hollow_cylinder_y(
    const Vec3& c, float ro_r, float ri_r, float h, uint32_t segments,
    const Vec3& oc, const Vec3& ic, float oro, float ome, float iro, float ime, uint32_t pid) {
    const uint32_t segs = std::max(segments, 8u);
    const float hy = h * 0.5f;
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 o0t{c.x + ro_r * c0, c.y + hy, c.z + ro_r * s0}, o1t{c.x + ro_r * c1, c.y + hy, c.z + ro_r * s1};
        const Vec3 o0b{c.x + ro_r * c0, c.y - hy, c.z + ro_r * s0}, o1b{c.x + ro_r * c1, c.y - hy, c.z + ro_r * s1};
        const Vec3 i0t{c.x + ri_r * c0, c.y + hy, c.z + ri_r * s0}, i1t{c.x + ri_r * c1, c.y + hy, c.z + ri_r * s1};
        const Vec3 i0b{c.x + ri_r * c0, c.y - hy, c.z + ri_r * s0}, i1b{c.x + ri_r * c1, c.y - hy, c.z + ri_r * s1};
        const Vec3 on = normalized({c0 + c1, 0.0f, s0 + s1});
        append_quad(o0t, o0b, o1b, o1t, on, u01, u00, u10, u11, oc, oro, ome, pid);
        append_quad(i0t, i1t, i1b, i0b, -on, u01, u11, u10, u00, ic, iro, ime, pid);
        append_quad(i0t, o0t, o1t, i1t, {0, 1, 0}, u00, u01, u11, u10, oc, oro, ome, pid);
        append_quad(o0b, i0b, i1b, o1b, {0, -1, 0}, u00, u01, u11, u10, oc, oro, ome, pid);
    }
}

void MeshBuilder::append_hollow_cylinder_z(
    const Vec3& c, float ro_r, float ri_r, float d, uint32_t segments,
    const Vec3& oc, const Vec3& ic, float oro, float ome, uint32_t pid, bool cap_back) {
    const uint32_t segs = std::max(segments, 10u);
    const float hz = d * 0.5f;
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    for (uint32_t i = 0u; i < segs; ++i) {
        const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
        const float a1 = (2.0f * kPi * static_cast<float>(i + 1u)) / static_cast<float>(segs);
        const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
        const Vec3 o0f{c.x + ro_r * c0, c.y + ro_r * s0, c.z - hz}, o1f{c.x + ro_r * c1, c.y + ro_r * s1, c.z - hz};
        const Vec3 o0r{c.x + ro_r * c0, c.y + ro_r * s0, c.z + hz}, o1r{c.x + ro_r * c1, c.y + ro_r * s1, c.z + hz};
        const Vec3 i0f{c.x + ri_r * c0, c.y + ri_r * s0, c.z - hz}, i1f{c.x + ri_r * c1, c.y + ri_r * s1, c.z - hz};
        const Vec3 i0r{c.x + ri_r * c0, c.y + ri_r * s0, c.z + hz}, i1r{c.x + ri_r * c1, c.y + ri_r * s1, c.z + hz};
        const Vec3 on = normalized({c0 + c1, s0 + s1, 0.0f});
        append_quad(o0f, o1f, o1r, o0r, on, u01, u11, u10, u00, oc, oro, ome, pid);
        append_quad(i0f, i0r, i1r, i1f, -on, u01, u00, u10, u11, ic, 0.55f, 0.25f, pid);
        append_quad(o0f, i0f, i1f, o1f, {0, 0, -1}, u00, u01, u11, u10, oc, oro, ome, pid);
        append_quad(i0r, o0r, o1r, i1r, {0, 0, 1}, u00, u01, u11, u10, oc, oro, ome, pid);
        if (cap_back)
            append_oriented_tri({c.x, c.y, c.z + hz - 0.1f}, i0r, i1r, {0, 0, -1}, {0.5f, 0.5f}, u00, u10, {0.03f, 0.03f, 0.04f}, 0.85f, 0.0f, pid);
    }
}

void MeshBuilder::append_trapezoid_shell_z(
    const Vec3& c, float w_top, float w_bot, float h, float depth, float wall, float yaw,
    const Vec3& sc, const Vec3& cc, float sr, float sm, uint32_t pid) {
    const float hy = h * 0.5f, hz = depth * 0.5f, wt = w_top * 0.5f, wb = w_bot * 0.5f;
    const float iwt = std::max(0.2f, wt - wall), iwb = std::max(0.2f, wb - wall), ihy = std::max(0.2f, hy - wall);
    const std::array<Vec2, 4> oc{{{-wt, hy}, {wt, hy}, {wb, -hy}, {-wb, -hy}}};
    const std::array<Vec2, 4> ic{{{-iwt, ihy}, {iwt, ihy}, {iwb, -ihy}, {-iwb, -ihy}}};
    auto pt = [&](float x, float y, float z) { return transform_local({x, y, z}, c, yaw); };
    auto dn = [&](const Vec3& v) { return normalized(rotate_local_dir(v, yaw)); };
    constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
    for (std::size_t i = 0; i < 4u; ++i) {
        const Vec2 o0 = oc[i], o1 = oc[(i + 1u) % 4u], n0 = ic[i], n1 = ic[(i + 1u) % 4u];
        const Vec3 on = dn({-(o1.y - o0.y), o1.x - o0.x, 0.0f});
        append_quad(pt(o0.x, o0.y, -hz), pt(o1.x, o1.y, -hz), pt(o1.x, o1.y, hz), pt(o0.x, o0.y, hz), on, u01, u11, u10, u00, sc, sr, sm, pid);
        append_quad(pt(n0.x, n0.y, -hz), pt(n0.x, n0.y, hz - wall), pt(n1.x, n1.y, hz - wall), pt(n1.x, n1.y, -hz), -on, u01, u00, u10, u11, cc, 0.65f, 0.15f, pid);
        append_quad(pt(o0.x, o0.y, -hz), pt(n0.x, n0.y, -hz), pt(n1.x, n1.y, -hz), pt(o1.x, o1.y, -hz), dn({0, 0, -1}), u00, u01, u11, u10, sc, sr, sm, pid);
    }
    append_quad(pt(ic[0].x, ic[0].y, hz - wall), pt(ic[3].x, ic[3].y, hz - wall), pt(ic[2].x, ic[2].y, hz - wall), pt(ic[1].x, ic[1].y, hz - wall), dn({0, 0, -1}), u01, u00, u10, u11, cc, 0.72f, 0.02f, pid);
    append_quad(pt(oc[1].x, oc[1].y, hz), pt(oc[2].x, oc[2].y, hz), pt(oc[3].x, oc[3].y, hz), pt(oc[0].x, oc[0].y, hz), dn({0, 0, 1}), u01, u00, u10, u11, sc, sr, sm, pid);
}

void MeshBuilder::append_smd_cap(
    const Vec3& c, float lx, float hy, float wz, float yaw, uint32_t pid, bool is_res) {
    const Vec3 body = is_res ? Vec3{0.12f, 0.13f, 0.15f} : Vec3{0.68f, 0.56f, 0.36f};
    const float tw = lx * 0.23f, mw = lx - 2.0f * tw, off = mw * 0.5f + tw * 0.5f;
    append_box(c, {mw, hy, wz}, yaw, body, is_res ? 0.55f : 0.38f, 0.04f, pid);
    for (float sx : {-off, off})
        append_box(transform_local({sx, 0, 0}, c, yaw), {tw, hy * 1.03f, wz * 1.03f}, yaw, {0.82f, 0.84f, 0.87f}, 0.22f, 0.90f, pid);
}

} // namespace detail

namespace {

constexpr Vec3 kSilver{0.82f, 0.84f, 0.87f}, kSteel{0.80f, 0.82f, 0.85f}, kGold{0.93f, 0.76f, 0.28f};
constexpr Vec3 kPlastic{0.10f, 0.11f, 0.13f}, kDarkCav{0.03f, 0.035f, 0.045f};
constexpr float kBy = kBoardThicknessMm;

void build_part(detail::MeshBuilder& b, const PartSpec& p) {
    const float cx = p.center_mm.x, cz = p.center_mm.z, w = p.size_mm.x, h = p.size_mm.y, d = p.size_mm.z;
    const uint32_t id = p.id;
    auto cbox = [&](Vec3 ct, Vec3 sz, float bv, Vec3 cl, float r, float m, float yw = 0.0f) {
        if (bv > 0.0f) b.append_chamfered_box(ct, sz, bv, yw, cl, r, m, id);
        else b.append_box(ct, sz, yw, cl, r, m, id);
    };
    auto loc = [&](Vec3 lp, Vec3 sz, float bv, Vec3 cl, float r, float m, float yw) {
        cbox(detail::MeshBuilder::transform_local(lp, {cx, kBy, cz}, yw), sz, bv, cl, r, m, yw);
    };

    switch (p.kind) {
    case PartKind::PcbSlab: break;
    case PartKind::SlideSwitch:
        if (p.variant == 0u) {
            constexpr Vec3 kBlk{0.12f, 0.13f, 0.15f};
            cbox({cx, kBy + 1.15f, cz}, {w, 2.3f, d}, 0.20f, kBlk, 0.44f, 0.04f);
            cbox({cx - w * 0.5f + 0.575f, kBy + 2.65f, cz}, {1.15f, 1.1f, d - 0.4f}, 0.14f, kBlk, 0.44f, 0.04f);
            cbox({cx + w * 0.5f - 0.575f, kBy + 2.65f, cz}, {1.15f, 1.1f, d - 0.4f}, 0.14f, kBlk, 0.44f, 0.04f);
            cbox({cx, kBy + 2.38f, cz}, {w - 2.30f, 0.25f, d - 1.6f}, 0, {0.04f, 0.045f, 0.055f}, 0.78f, 0.02f);
            for (float sz : {-1.f, 1.f}) cbox({cx, kBy + 2.70f, cz + sz * (d * 0.5f - 0.75f)}, {w - 1.6f, 0.95f, 1.1f}, 0.10f, kSteel, 0.24f, 0.90f);
            for (float sx : {-1.5f, 0.f, 1.5f}) cbox({cx + sx, kBy + 0.32f, cz - d * 0.5f - 0.45f}, {0.65f, 0.64f, 0.9f}, 0, kSteel, 0.24f, 0.90f);
        } else {
            cbox({cx, kBy + 1.35f, cz}, {w, 2.7f, d}, 0.22f, kSteel, 0.26f, 0.90f);
            cbox({cx, kBy + 2.72f, cz}, {w - 2.4f, 0.25f, d - 2.0f}, 0, {0.04f, 0.045f, 0.055f}, 0.76f, 0.02f);
        }
        break;
    case PartKind::TactButton: {
        constexpr Vec3 kBase{0.11f, 0.12f, 0.14f}, kCol{0.06f, 0.07f, 0.08f};
        cbox({cx, kBy + 0.95f, cz}, {w - 0.3f, 1.9f, d - 0.3f}, 0.18f, kBase, 0.48f, 0.03f);
        cbox({cx, kBy + 2.08f, cz}, {w, 0.55f, d}, 0.12f, kSilver, 0.28f, 0.86f);
        for (float sx : {-1.f, 1.f}) for (float sz : {-1.f, 1.f}) {
            b.append_cylinder_y({cx + sx * (w * 0.38f), kBy + 2.42f, cz + sz * (d * 0.38f)}, 0.46f, 0.30f, 8u, 0.06f, kBase, 0.50f, 0.03f, id);
            cbox({cx + sx * (w * 0.5f + 0.45f), kBy + 0.25f, cz + sz * (d * 0.34f)}, {0.95f, 0.50f, 0.85f}, 0, kSilver, 0.25f, 0.90f);
        }
        b.append_hollow_cylinder_y({cx, kBy + 2.45f, cz}, 2.15f, 1.78f, 0.42f, 16u, kCol, kCol, 0.46f, 0.04f, 0.55f, 0.04f, id);
        break;
    }
    case PartKind::LedSmd:
        if (p.variant == 0u) {
            cbox({cx, kBy + 0.22f, cz}, {1.75f, 0.44f, 1.38f}, 0.06f, {0.92f, 0.91f, 0.88f}, 0.42f, 0.02f);
            for (float sx : {-1.02f, 1.02f}) cbox({cx + sx, kBy + 0.26f, cz}, {0.44f, 0.52f, 1.44f}, 0, {0.84f, 0.86f, 0.89f}, 0.20f, 0.92f);
        }
        break;
    case PartKind::OledModule: {
        constexpr Vec3 kKap{0.78f, 0.36f, 0.08f}, kKcu{0.64f, 0.28f, 0.06f};
        cbox({cx + 0.6f, kBy + 1.15f, cz}, {w - 1.6f, 2.3f, d - 0.4f}, 0.22f, {0.07f, 0.08f, 0.10f}, 0.50f, 0.04f);
        cbox({cx + 0.8f, kBy + 2.90f, cz}, {29.8f, 1.20f, 10.6f}, 0.18f, {0.035f, 0.042f, 0.056f}, 0.10f, 0.06f);
        const float rx0 = cx - 14.1f, rr = 1.35f, cy = kBy + 2.15f, rt = 0.22f, hz = 3.7f;
        cbox({rx0 - 0.55f, cy + rr, cz}, {1.3f, rt, 7.4f}, 0, kKap, 0.30f, 0.12f);
        constexpr Vec2 u00{0, 0}, u01{0, 1}, u11{1, 1}, u10{1, 0};
        for (int i = 0; i < 7; ++i) {
            const float a0 = 0.5f * kPi + kPi * static_cast<float>(i) / 7.0f, a1 = 0.5f * kPi + kPi * static_cast<float>(i + 1) / 7.0f;
            const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
            const float ro = rr + rt * 0.5f, ri = rr - rt * 0.5f, ox = rx0 - 1.15f;
            const float ox0 = ox + ro * c0, oy0 = cy + ro * s0, ox1 = ox + ro * c1, oy1 = cy + ro * s1;
            const float ix0 = ox + ri * c0, iy0 = cy + ri * s0, ix1 = ox + ri * c1, iy1 = cy + ri * s1;
            const Vec3 on = normalized({c0 + c1, s0 + s1, 0.0f});
            b.append_quad({ox0, oy0, cz - hz}, {ox0, oy0, cz + hz}, {ox1, oy1, cz + hz}, {ox1, oy1, cz - hz}, on, u00, u01, u11, u10, i % 2 == 0 ? kKap : kKcu, 0.30f, 0.14f, id);
            b.append_quad({ix0, iy0, cz + hz}, {ix0, iy0, cz - hz}, {ix1, iy1, cz - hz}, {ix1, iy1, cz + hz}, -on, u00, u01, u11, u10, kKcu, 0.34f, 0.10f, id);
            b.append_quad({ox0, oy0, cz + hz}, {ix0, iy0, cz + hz}, {ix1, iy1, cz + hz}, {ox1, oy1, cz + hz}, {0, 0, 1}, u00, u01, u11, u10, kKap, 0.32f, 0.10f, id);
            b.append_quad({ix0, iy0, cz - hz}, {ox0, oy0, cz - hz}, {ox1, oy1, cz - hz}, {ix1, iy1, cz - hz}, {0, 0, -1}, u00, u01, u11, u10, kKap, 0.32f, 0.10f, id);
        }
        break;
    }
    case PartKind::PmodHeader2x6:
        loc({0, 2.75f, 3.65f}, {16.2f, 5.5f, 7.2f}, 0.22f, kPlastic, 0.46f, 0.03f, p.yaw_deg);
        for (int row = 0; row < 2; ++row) for (int col = 0; col < 6; ++col)
            loc({(col - 2.5f) * 2.54f, row == 0 ? 4.02f : 1.48f, 7.18f}, {1.35f, 1.35f, 0.35f}, 0, kDarkCav, 0.85f, 0, p.yaw_deg);
        for (int row = 0; row < 2; ++row) {
            const float lz = row == 0 ? -4.30f : -1.76f, bp = row == 0 ? 4.10f : 1.56f, hl = 0.2f - lz;
            for (int col = 0; col < 6; ++col) {
                const float lx = (col - 2.5f) * 2.54f;
                loc({lx, 0.35f, lz}, {1.65f, 0.70f, 1.65f}, 0, kPlastic, 0.55f, 0.02f, p.yaw_deg);
                loc({lx, bp * 0.5f, lz}, {0.66f, bp, 0.66f}, 0, kGold, 0.19f, 0.94f, p.yaw_deg);
                loc({lx, bp, lz + hl * 0.5f}, {0.66f, 0.66f, hl}, 0, kGold, 0.19f, 0.94f, p.yaw_deg);
            }
        }
        break;
    case PartKind::Heatsink: {
        constexpr Vec3 kAlu{0.12f, 0.13f, 0.155f};
        cbox({cx, kBy + 0.45f, cz}, {w, 0.90f, d}, 0.15f, {0.07f, 0.28f, 0.18f}, 0.38f, 0.05f, p.yaw_deg);
        cbox({cx, kBy + 1.45f, cz}, {w - 1.8f, 1.10f, d - 1.8f}, 0.20f, {0.11f, 0.12f, 0.14f}, 0.44f, 0.04f, p.yaw_deg);
        const float bh = 1.75f, fh = h - (2.0f + bh), fy = kBy + 2.0f + bh + fh * 0.5f;
        cbox({cx, kBy + 2.0f + bh * 0.5f, cz}, {19.0f, bh, 19.0f}, 0.22f, kAlu, 0.34f, 0.78f, p.yaw_deg);
        for (int rz = 0; rz < 7; ++rz) for (int rx = 0; rx < 7; ++rx)
            cbox({cx + (rx - 3.f) * 2.66f, fy, cz + (rz - 3.f) * 2.66f}, {1.62f, fh, 1.62f}, 0.18f, kAlu, 0.32f, 0.78f);
        for (const auto& [dx, dz, yw] : std::array<std::array<float, 3>, 4>{{{-13.6f, -13.6f, 45.f}, {13.6f, -13.6f, -45.f}, {-13.6f, 13.6f, -45.f}, {13.6f, 13.6f, 45.f}}})
            for (int r = 0; r < 2; ++r) for (int c = 0; c < 6; ++c)
                b.append_smd_cap(detail::MeshBuilder::transform_local({(c - 2.5f) * 1.45f, 0, (r - 0.5f) * 2.1f}, {cx + dx, kBy + 0.32f, cz + dz}, yw), 0.75f, 0.60f, 1.35f, yw, 0u, false);
        break;
    }
    case PartKind::IcPackage:
        cbox(p.center_mm, p.size_mm, 0.24f, p.color_rgb, 0.44f, 0.04f, p.yaw_deg);
        b.append_cylinder_y({cx - w * 0.35f, kBy + h + 0.02f, cz - d * 0.35f}, 0.48f, 0.08f, 8u, 0, {0.34f, 0.36f, 0.40f}, 0.55f, 0.04f, id);
        if (p.variant == 1u || p.variant == 2u) {
            const bool v1 = p.variant == 1u;
            const int cnt = v1 ? 16 : 12;
            const float span = w - (v1 ? 2.0f : 1.4f), hw = w * 0.5f;
            for (int i = 0; i < cnt; ++i) {
                const float off = -span * 0.5f + span * static_cast<float>(i) / static_cast<float>(cnt - 1);
                if (v1) {
                    for (float s : {-1.f, 1.f}) {
                        cbox({cx + s * (hw + 0.30f), kBy + 0.52f, cz + off}, {0.62f, 0.18f, 0.24f}, 0, kSilver, 0.20f, 0.92f);
                        cbox({cx + s * (hw + 0.78f), kBy + 0.14f, cz + off}, {0.68f, 0.28f, 0.24f}, 0, kSilver, 0.20f, 0.92f);
                    }
                    for (float s : {-1.f, 1.f}) {
                        cbox({cx + off, kBy + 0.52f, cz + s * (hw + 0.30f)}, {0.24f, 0.18f, 0.62f}, 0, kSilver, 0.20f, 0.92f);
                        cbox({cx + off, kBy + 0.14f, cz + s * (hw + 0.78f)}, {0.24f, 0.28f, 0.68f}, 0, kSilver, 0.20f, 0.92f);
                    }
                } else {
                    for (float s : {-1.f, 1.f}) cbox({cx + s * (hw + 0.18f), kBy + 0.16f, cz + off}, {0.40f, 0.32f, 0.26f}, 0, kSilver, 0.22f, 0.90f);
                    for (float s : {-1.f, 1.f}) cbox({cx + off, kBy + 0.16f, cz + s * (hw + 0.18f)}, {0.26f, 0.32f, 0.40f}, 0, kSilver, 0.22f, 0.90f);
                }
            }
        }
        break;
    case PartKind::Rj45Jack: {
        cbox({cx, kBy + h * 0.5f, cz + 0.8f}, {w, h, d - 1.6f}, 0.32f, kSteel, 0.24f, 0.92f);
        const float fz = cz - d * 0.5f + 0.8f, sw = 2.0f, th = 2.2f, bh = 1.6f;
        cbox({cx - w * 0.5f + sw * 0.5f, kBy + h * 0.5f, fz}, {sw, h, 2.0f}, 0.16f, kSteel, 0.24f, 0.92f);
        cbox({cx + w * 0.5f - sw * 0.5f, kBy + h * 0.5f, fz}, {sw, h, 2.0f}, 0.16f, kSteel, 0.24f, 0.92f);
        cbox({cx, kBy + h - th * 0.5f, fz}, {w - 2.0f * sw + 0.2f, th, 2.0f}, 0.16f, kSteel, 0.24f, 0.92f);
        cbox({cx, kBy + bh * 0.5f, fz}, {w - 2.0f * sw + 0.2f, bh, 2.0f}, 0.16f, kSteel, 0.24f, 0.92f);
        cbox({cx, kBy + bh + (h - th - bh) * 0.5f, fz + 0.45f}, {w - 2.0f * sw, h - th - bh, 1.2f}, 0, kDarkCav, 0.82f, 0.02f);
        for (int i = 0; i < 8; ++i) cbox({cx + (i - 3.5f) * 1.15f, kBy + h - th - 1.4f, fz + 0.1f}, {0.42f, 2.4f, 0.85f}, 0, kGold, 0.20f, 0.94f);
        for (float sx : {-4.2f, 4.2f}) {
            cbox({cx + sx, kBy + h + 0.12f, cz - 4.8f}, {2.8f, 0.28f, 5.2f}, 0.08f, {0.72f, 0.74f, 0.78f}, 0.28f, 0.90f);
            cbox({cx + sx * 1.26f, kBy + h - 0.55f, cz + d * 0.5f - 1.65f}, {2.9f, 1.3f, 2.2f}, 0.10f, kDarkCav, 0.70f, 0.05f);
        }
        break;
    }
    case PartKind::HdmiPort: {
        cbox({cx, kBy + h * 0.5f, cz + 1.6f}, {w, h, d - 3.2f}, 0.22f, kSteel, 0.25f, 0.91f);
        const Vec3 fc{cx, kBy + h * 0.5f, cz - d * 0.5f + 1.4f};
        b.append_trapezoid_shell_z(fc, w - 0.6f, w - 3.4f, h - 0.4f, 4.6f, 0.55f, 0, kSteel, kDarkCav, 0.24f, 0.92f, id);
        cbox({fc.x, fc.y + 0.1f, fc.z + 0.35f}, {w - 4.4f, 1.15f, 3.2f}, 0.10f, {0.08f, 0.09f, 0.11f}, 0.52f, 0.04f);
        for (int i = 0; i < 9; ++i) cbox({fc.x + (i - 4.f) * 1.02f, fc.y + 0.70f, fc.z + 0.2f}, {0.42f, 0.18f, 2.4f}, 0, kGold, 0.20f, 0.94f);
        break;
    }
    case PartKind::VgaPort: {
        constexpr Vec3 kHole{0.02f, 0.03f, 0.06f};
        cbox({cx, kBy + h * 0.5f, cz + 1.2f}, {w - 6.0f, h - 0.6f, d - 2.4f}, 0.30f, {0.15f, 0.17f, 0.20f}, 0.48f, 0.04f);
        for (float sx : {-8.5f, 8.5f}) cbox({cx + sx, kBy + h - 0.12f, cz + 0.6f}, {3.6f, 0.36f, 3.8f}, 0.08f, kSteel, 0.24f, 0.90f);
        const float fz = cz - d * 0.5f + 0.6f;
        cbox({cx, kBy + h * 0.5f, fz}, {w, h, 1.6f}, 0.22f, kSteel, 0.26f, 0.90f);
        for (float sx : {-1.f, 1.f}) {
            cbox({cx + sx * (w * 0.5f - 1.5f), kBy + 3.2f, cz - 0.5f}, {3.2f, 6.4f, d * 0.65f}, 0.18f, kSteel, 0.26f, 0.90f);
            const Vec3 hp{cx + sx * 12.5f, kBy + h * 0.5f, fz - 2.9f};
            b.append_cylinder_z(hp, 2.35f, 4.4f, 6u, 0.20f, kSteel, 0.22f, 0.92f, id, kPi / 6.0f);
            b.append_cylinder_z({hp.x, hp.y, hp.z - 2.25f}, 1.05f, 0.6f, 10u, 0, kHole, 0.80f, 0.05f, id);
        }
        const Vec3 tc{cx, kBy + h * 0.5f, fz - 3.6f};
        b.append_trapezoid_shell_z(tc, 16.4f, 14.8f, 8.2f, 5.8f, 0.75f, 0, kSteel, {0.08f, 0.24f, 0.62f}, 0.24f, 0.92f, id);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 5; ++c)
            b.append_cylinder_z({tc.x + (c - 2.f) * 2.29f + (r == 1 ? 0.55f : 0.0f) - 0.18f, tc.y + (1.f - r) * 1.98f, tc.z + 2.05f}, 0.46f, 0.45f, 8u, 0, kHole, 0.82f, 0.05f, id);
        break;
    }
    case PartKind::AudioJack: {
        constexpr Vec3 kBore{0.04f, 0.04f, 0.05f};
        cbox({cx, kBy + h * 0.5f, cz + 0.5f}, {w, h, d - 1.0f}, 0.24f, p.color_rgb, 0.36f, 0.03f, p.yaw_deg);
        cbox({cx, kBy + 1.1f, cz + d * 0.5f + 0.25f}, {w * 0.55f, 2.2f, 0.5f}, 0, kSteel, 0.26f, 0.90f);
        const float by_j = kBy + h * 0.52f, col_z = cz - d * 0.5f - 0.85f;
        b.append_hollow_cylinder_z({cx, by_j, col_z}, 2.65f, 1.80f, 2.8f, 16u, p.color_rgb, kBore, 0.32f, 0.04f, id, true);
        b.append_hollow_cylinder_z({cx, by_j, col_z - 0.65f}, 1.79f, 1.50f, 1.1f, 14u, kSteel, kBore, 0.24f, 0.90f, id, false);
        break;
    }
    case PartKind::FmcConnector: {
        constexpr Vec3 kBlk{0.10f, 0.115f, 0.135f};
        cbox({cx, kBy + 2.4f, cz}, {w, 4.8f, d}, 0.25f, kBlk, 0.42f, 0.04f, p.yaw_deg);
        const float wh = h - 4.4f, wy = kBy + 4.4f + wh * 0.5f, st = 1.55f, et = 2.8f;
        cbox({cx - w * 0.5f + st * 0.5f, wy, cz}, {st, wh, d}, 0.18f, kBlk, 0.42f, 0.04f);
        cbox({cx + w * 0.5f - st * 0.5f, wy, cz}, {st, wh, d}, 0.18f, kBlk, 0.42f, 0.04f);
        cbox({cx, wy, cz - d * 0.5f + et * 0.5f}, {w - 2.0f * st + 0.1f, wh, et}, 0.18f, kBlk, 0.42f, 0.04f);
        cbox({cx, wy, cz + d * 0.5f - et * 0.5f}, {w - 2.0f * st + 0.1f, wh, et}, 0.18f, kBlk, 0.42f, 0.04f);
        cbox({cx, kBy + 4.55f, cz}, {w - 2.0f * st, 0.35f, d - 2.0f * et}, 0, {0.03f, 0.035f, 0.042f}, 0.78f, 0.02f);
        cbox({cx, wy - 0.15f, cz}, {1.45f, wh - 0.3f, d - 2.0f * et - 0.6f}, 0.14f, kBlk, 0.40f, 0.04f);
        const float sz = d - 2.0f * et - 2.8f;
        for (int i = 0; i < 40; ++i) {
            const float pz = cz - sz * 0.5f + (static_cast<float>(i) / 39.0f) * sz;
            for (float sx : {-2.25f, 2.25f}) cbox({cx + sx, kBy + h - 1.35f, pz}, {2.35f, 2.1f, 0.38f}, 0, kSilver, 0.22f, 0.90f);
        }
        for (float s : {-1.f, 1.f}) {
            const float cz_c = cz + s * (d * 0.5f + 0.45f);
            cbox({cx, kBy + 1.8f, cz_c}, {w * 0.72f, 3.6f, 0.95f}, 0.12f, kSilver, 0.26f, 0.90f);
            cbox({cx, kBy + 0.35f, cz_c + s * 0.85f}, {w * 0.76f, 0.70f, 1.3f}, 0.08f, kSilver, 0.26f, 0.90f);
        }
        b.append_cylinder_y({cx + 0.8f, kBy + 0.9f, cz - d * 0.5f - 2.4f}, 1.65f, 1.8f, 14u, 0.25f, {0.88f, 0.86f, 0.80f}, 0.42f, 0.02f, id);
        b.append_cylinder_y({cx + 0.8f, kBy + 0.9f, cz + d * 0.5f + 2.4f}, 1.65f, 1.8f, 14u, 0.25f, {0.88f, 0.86f, 0.80f}, 0.42f, 0.02f, id);
        break;
    }
    case PartKind::XadcHeader:
    case PartKind::JtagHeader: {
        const bool az = p.kind == PartKind::JtagHeader;
        const int cols = az ? 7 : 10;
        const float wl = 1.25f, wh = h - 1.8f, wy = kBy + 1.8f + wh * 0.5f;
        cbox({cx, kBy + 1.1f, cz}, {w, 2.2f, d}, 0.16f, kPlastic, 0.50f, 0.03f);
        if (!az) {
            const float hs = (w - 4.2f) * 0.5f;
            cbox({cx, wy, cz - d * 0.5f + wl * 0.5f}, {w, wh, wl}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx - w * 0.5f + hs * 0.5f, wy, cz + d * 0.5f - wl * 0.5f}, {hs, wh, wl}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx + w * 0.5f - hs * 0.5f, wy, cz + d * 0.5f - wl * 0.5f}, {hs, wh, wl}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx - w * 0.5f + wl * 0.5f, wy, cz}, {wl, wh, d - 2.0f * wl + 0.1f}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx + w * 0.5f - wl * 0.5f, wy, cz}, {wl, wh, d - 2.0f * wl + 0.1f}, 0.14f, kPlastic, 0.50f, 0.03f);
            for (int r = 0; r < 2; ++r) for (int c = 0; c < cols; ++c)
                cbox({cx + (c - 0.5f * (cols - 1)) * 2.54f, kBy + 4.3f, cz + (r - 0.5f) * 2.54f}, {0.64f, 6.2f, 0.64f}, 0, kGold, 0.20f, 0.94f);
        } else {
            const float hs = (d - 3.6f) * 0.5f;
            cbox({cx - w * 0.5f + wl * 0.5f, wy, cz}, {wl, wh, d}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx + w * 0.5f - wl * 0.5f, wy, cz - d * 0.5f + hs * 0.5f}, {wl, wh, hs}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx + w * 0.5f - wl * 0.5f, wy, cz + d * 0.5f - hs * 0.5f}, {wl, wh, hs}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx, wy, cz - d * 0.5f + wl * 0.5f}, {w - 2.0f * wl + 0.1f, wh, wl}, 0.14f, kPlastic, 0.50f, 0.03f);
            cbox({cx, wy, cz + d * 0.5f - wl * 0.5f}, {w - 2.0f * wl + 0.1f, wh, wl}, 0.14f, kPlastic, 0.50f, 0.03f);
            for (int r = 0; r < 2; ++r) for (int c = 0; c < cols; ++c)
                cbox({cx + (r - 0.5f) * 2.15f, kBy + 4.3f, cz + (c - 0.5f * (cols - 1)) * 2.15f}, {0.58f, 6.2f, 0.58f}, 0, kGold, 0.20f, 0.94f);
        }
        break;
    }
    case PartKind::JumperBank: {
        constexpr Vec3 kBlue{0.11f, 0.34f, 0.72f}, kSlot{0.04f, 0.08f, 0.18f};
        const bool v0 = p.variant == 0u;
        cbox({cx, kBy + 1.25f, cz}, {v0 ? 13.4f : 5.2f, 2.5f, 7.6f}, 0.16f, kPlastic, 0.48f, 0.03f);
        if (v0) {
            for (int col = 0; col < 5; ++col) {
                const float px = cx + (col - 2.f) * 2.54f, sz = cz + (col == 2 ? -1.27f : 1.27f);
                for (int row = 0; row < 3; ++row) cbox({px, kBy + 3.8f, cz + (row - 1.f) * 2.54f}, {0.64f, 5.4f, 0.64f}, 0, kGold, 0.20f, 0.94f);
                cbox({px, kBy + 4.35f, sz}, {2.22f, 4.1f, 4.95f}, 0.18f, kBlue, 0.34f, 0.03f);
                for (float s : {-1.27f, 1.27f}) cbox({px, kBy + 6.38f, sz + s}, {1.05f, 0.18f, 1.05f}, 0, kSlot, 0.70f, 0);
            }
        } else {
            for (int col = 0; col < 2; ++col) for (int row = 0; row < 3; ++row)
                cbox({cx + (col - 0.5f) * 2.54f, kBy + 3.8f, cz + (row - 1.f) * 2.54f}, {0.64f, 5.4f, 0.64f}, 0, kGold, 0.20f, 0.94f);
            cbox({cx - 1.27f, kBy + 4.35f, cz + 1.27f}, {2.25f, 4.1f, 4.95f}, 0.18f, kBlue, 0.34f, 0.03f);
        }
        break;
    }
    case PartKind::BarrelJack: {
        constexpr Vec3 kBlk{0.10f, 0.11f, 0.125f};
        cbox({cx, kBy + h * 0.5f, cz + 1.0f}, {w, h, d - 2.0f}, 0.30f, kBlk, 0.44f, 0.04f);
        const float by_b = kBy + h * 0.55f, fz = cz - d * 0.5f + 1.0f;
        b.append_hollow_cylinder_z({cx, by_b, fz}, 3.95f, 2.75f, 3.6f, 16u, kBlk, {0.03f, 0.03f, 0.04f}, 0.42f, 0.04f, id, true);
        b.append_cylinder_z({cx, by_b, fz + 0.15f}, 1.02f, 3.2f, 12u, 0.15f, {0.86f, 0.72f, 0.34f}, 0.22f, 0.92f, id);
        cbox({cx, kBy + 1.2f, cz + d * 0.5f + 0.3f}, {3.2f, 2.4f, 0.6f}, 0, {0.78f, 0.80f, 0.83f}, 0.28f, 0.90f);
        break;
    }
    case PartKind::MicroUsb: {
        const float syaw = p.yaw_deg < -45.0f ? 90.0f : p.yaw_deg;
        loc({0, h * 0.5f, 0.85f}, {w, h, d - 1.7f}, 0.16f, kSteel, 0.25f, 0.90f, syaw);
        b.append_trapezoid_shell_z(detail::MeshBuilder::transform_local({0, h * 0.5f, -d * 0.5f + 0.65f}, {cx, kBy, cz}, syaw),
                                   w - 0.3f, w - 1.8f, h - 0.2f, 2.2f, 0.36f, syaw, kSteel, kDarkCav, 0.24f, 0.91f, id);
        loc({0, h * 0.54f, -d * 0.5f + 0.9f}, {w - 2.6f, 0.65f, 1.5f}, 0, {0.09f, 0.10f, 0.12f}, 0.50f, 0.04f, syaw);
        for (int i = 0; i < 5; ++i)
            loc({(i - 2.f) * 0.72f, h * 0.54f + 0.35f, -d * 0.5f + 0.85f}, {0.26f, 0.12f, 1.1f}, 0, {0.92f, 0.75f, 0.28f}, 0.20f, 0.94f, syaw);
        break;
    }
    case PartKind::MountingHole:
        b.append_hollow_cylinder_y({cx, kBy + 0.12f, cz}, 3.05f, 1.62f, 0.24f, 16u, {0.84f, 0.86f, 0.89f}, {0.68f, 0.70f, 0.73f}, 0.20f, 0.92f, 0.32f, 0.85f, id);
        b.append_hollow_cylinder_y({cx, kBy * 0.5f, cz}, 1.70f, 1.56f, kBy, 14u, {0.68f, 0.70f, 0.73f}, {0.68f, 0.70f, 0.73f}, 0.32f, 0.85f, 0.35f, 0.82f, id);
        b.append_cylinder_y({cx, -kBoardStandoffHeightMm * 0.5f, cz}, 2.65f, kBoardStandoffHeightMm, 6u, 0.24f, {0.80f, 0.68f, 0.34f}, 0.28f, 0.88f, id, kPi / 6.0f);
        break;
    case PartKind::Inductor:
        cbox(p.center_mm, p.size_mm, 0.32f, p.color_rgb, 0.52f, 0.08f);
        b.append_cylinder_y({cx, kBy + h - 0.15f, cz}, w * 0.34f, 0.36f, 16u, 0.08f, {0.20f, 0.21f, 0.23f}, 0.46f, 0.12f, id);
        for (float s : {-1.f, 1.f}) cbox({cx + s * (w * 0.5f + 0.25f), kBy + 0.45f, cz}, {0.70f, 0.90f, d * 0.52f}, 0.10f, kSilver, 0.22f, 0.92f);
        break;
    case PartKind::TantalumCap:
        cbox({cx, kBy + h * 0.5f + 0.15f, cz}, {w - 0.5f, h - 0.15f, d}, 0.22f, p.color_rgb, 0.34f, 0.03f);
        cbox({cx - (w - 0.5f) * 0.34f, kBy + h + 0.02f, cz}, {0.62f, 0.08f, d * 0.86f}, 0, {0.58f, 0.36f, 0.06f}, 0.40f, 0.02f);
        for (float s : {-1.f, 1.f}) cbox({cx + s * (w * 0.5f - 0.15f), kBy + h * 0.35f, cz}, {0.52f, h * 0.70f, d * 0.62f}, 0.08f, {0.84f, 0.86f, 0.89f}, 0.20f, 0.92f);
        break;
    }
}

} // namespace

MeshData generate_zedboard_mesh() {
    MeshData mesh;
    mesh.vertices.reserve(48000u); mesh.indices.reserve(120000u);
    detail::MeshBuilder b{mesh};
    const float hw = kBoardWidthMm * 0.5f, hd = kBoardDepthMm * 0.5f, r = std::min({2.0f, hw * 0.25f, hd * 0.25f});
    std::vector<Vec2> perim; perim.reserve(28u);
    for (const auto& [cx, cz, a0, a1] : std::array<std::array<float, 4>, 4>{{
            {hw - r, hd - r, 0.5f * kPi, 0.0f}, {hw - r, -hd + r, 0.0f, -0.5f * kPi},
            {-hw + r, -hd + r, -0.5f * kPi, -kPi}, {-hw + r, hd - r, kPi, 0.5f * kPi}}})
        for (int i = 0; i <= 6; ++i) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(i) / 6.0f);
            perim.push_back({cx + r * std::cos(a), cz + r * std::sin(a)});
        }
    auto push_r = [&](SubmeshKind k, uint32_t off, uint32_t pid = 0u) {
        mesh.ranges.push_back({k, off, static_cast<uint32_t>(mesh.indices.size()) - off, pid});
    };

    // 1. BoardTop
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i], &p1 = perim[(i + 1u) % perim.size()];
            b.append_oriented_tri({0, kBy, 0}, {p0.x, kBy, p0.y}, {p1.x, kBy, p1.y}, {0, 1, 0},
                                  {0.5f, 0.5f}, {(p0.x + hw) / (2.0f * hw), (p0.y + hd) / (2.0f * hd)},
                                  {(p1.x + hw) / (2.0f * hw), (p1.y + hd) / (2.0f * hd)},
                                  {0.055f, 0.302f, 0.212f}, 0.34f, 0.04f, 0u);
        }
        push_r(SubmeshKind::BoardTop, off);
    }
    // 2. DeskPlane
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        const float dy = -kBoardStandoffHeightMm;
        b.append_quad({-210.f, dy, -170.f}, {-210.f, dy, 170.f}, {210.f, dy, 170.f}, {210.f, dy, -170.f},
                      {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.10f, 0.11f, 0.13f}, 0.85f, 0.04f, 0u);
        push_r(SubmeshKind::DeskPlane, off);
    }
    // 3. StaticParts
    {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        constexpr Vec3 kBot{0.045f, 0.220f, 0.148f}, kFr4{0.235f, 0.310f, 0.205f}, kRim{0.052f, 0.265f, 0.180f};
        for (std::size_t i = 0; i < perim.size(); ++i) {
            const Vec2& p0 = perim[i], &p1 = perim[(i + 1u) % perim.size()];
            const float dx = p1.x - p0.x, dz = p1.y - p0.y;
            if (dx * dx + dz * dz < 1e-8f) continue;
            b.append_oriented_tri({0, 0, 0}, {p1.x, 0, p1.y}, {p0.x, 0, p0.y}, {0, -1, 0}, {0.5f, 0.5f}, {0, 0}, {1, 0}, kBot, 0.45f, 0.04f, 0u);
            const Vec3 on = normalized({-dz, 0.0f, dx});
            constexpr float y1 = 0.18f, y2 = kBy - 0.18f;
            b.append_quad({p0.x, y1, p0.y}, {p0.x, 0, p0.y}, {p1.x, 0, p1.y}, {p1.x, y1, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kBot, 0.46f, 0.04f, 0u);
            b.append_quad({p0.x, y2, p0.y}, {p0.x, y1, p0.y}, {p1.x, y1, p1.y}, {p1.x, y2, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kFr4, 0.62f, 0.02f, 0u);
            b.append_quad({p0.x, kBy, p0.y}, {p0.x, y2, p0.y}, {p1.x, y2, p1.y}, {p1.x, kBy, p1.y}, on, {0, 1}, {0, 0}, {1, 0}, {1, 1}, kRim, 0.40f, 0.04f, 0u);
        }
        for (const auto& part : kBoardParts) build_part(b, part);
        for (const Vec2& c : std::array<Vec2, 2>{{{73.5f, 36.0f}, {33.5f, 26.0f}}}) {
            const Vec3 pos = mm_from_tl(c.x, c.y, kBy, 0.0f);
            b.append_box({pos.x, kBy + 0.22f, pos.z}, {5.0f, 0.44f, 3.2f}, 0, {0.14f, 0.15f, 0.17f}, 0.50f, 0.04f, 0u);
            b.append_chamfered_box({pos.x, kBy + 0.72f, pos.z}, {4.8f, 0.70f, 3.0f}, 0.14f, 0, kSilver, 0.20f, 0.92f, 0u);
        }
        for (int i = 0; i < 8; ++i) {
            const float x_tl = 39.2f + i * 1.55f;
            b.append_smd_cap(mm_from_tl(x_tl, 54.4f, kBy, 0.55f), 0.72f, 0.55f, 1.35f, 0, 0u, false);
            b.append_smd_cap(mm_from_tl(x_tl, 83.2f, kBy, 0.55f), 0.72f, 0.55f, 1.35f, 0, 0u, false);
        }
        for (int i = 0; i < 6; ++i) b.append_smd_cap(mm_from_tl(33.5f, 32.5f + i * 2.1f, kBy, 0.58f), 1.65f, 0.58f, 0.85f, 0, 0u, i % 3 == 0);
        push_r(SubmeshKind::StaticParts, off);
    }
    // 4. SwitchLever
    for (const auto& p : kBoardParts) {
        if (p.kind == PartKind::SlideSwitch && p.interactive) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            b.append_chamfered_box({0, 0, 0}, {2.75f, 1.95f, 4.10f}, 0.16f, 0, {0.42f, 0.44f, 0.48f}, 0.36f, 0.05f, p.id);
            for (int r_i = -1; r_i <= 1; ++r_i) b.append_chamfered_box({0, 1.04f, r_i * 0.95f}, {2.35f, 0.24f, 0.36f}, 0.05f, 0, kSteel, 0.32f, 0.08f, p.id);
            push_r(SubmeshKind::SwitchLever, off, p.id);
        }
    }
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        constexpr Vec3 kRed{0.62f, 0.11f, 0.12f};
        b.append_chamfered_box({0, 0, 0}, {3.6f, 1.9f, 3.0f}, 0.16f, 0, kRed, 0.38f, 0.03f, pwr->id);
        for (int r_i = -1; r_i <= 1; ++r_i) b.append_box({r_i * 0.85f, 1.0f, 0}, {0.34f, 0.22f, 2.6f}, 0, kRed * 0.85f, 0.42f, 0.03f, pwr->id);
        push_r(SubmeshKind::SwitchLever, off, pwr->id);
    }
    // 5. ButtonPlunger
    for (const auto& p : kBoardParts) {
        if (p.kind == PartKind::TactButton) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            b.append_cylinder_y({0, 0, 0}, 1.72f, 1.75f, 18u, 0.24f, p.color_rgb, 0.38f, 0.03f, p.id);
            push_r(SubmeshKind::ButtonPlunger, off, p.id);
        }
    }
    // 6. OledGlass
    if (const PartSpec* oled = find_part_by_name("DISP1")) {
        const auto off = static_cast<uint32_t>(mesh.indices.size());
        const float y = kBy + 3.54f, gx = 13.0f, gz = 3.85f, cx = oled->center_mm.x + 0.8f;
        b.append_quad({cx - gx, y, oled->center_mm.z - gz}, {cx - gx, y, oled->center_mm.z + gz},
                      {cx + gx, y, oled->center_mm.z + gz}, {cx + gx, y, oled->center_mm.z - gz},
                      {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, oled->id);
        push_r(SubmeshKind::OledGlass, off, oled->id);
    }
    // 7. LedLens
    for (const auto& p : kBoardParts) {
        if (p.kind == PartKind::LedSmd && p.emissive_index >= 0) {
            const auto off = static_cast<uint32_t>(mesh.indices.size());
            if (p.variant == 0u) b.append_chamfered_box({p.center_mm.x, kBy + 0.74f, p.center_mm.z}, {1.42f, 0.62f, 1.12f}, 0.16f, 0, p.color_rgb, 0.12f, 0.04f, p.id);
            else b.append_chamfered_box(p.center_mm, p.size_mm, 0.18f, 0, p.color_rgb, 0.14f, 0.04f, p.id);
            push_r(SubmeshKind::LedLens, off, p.id);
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
        for (float f : {v.pos.x, v.pos.y, v.pos.z, v.normal.x, v.normal.y, v.normal.z, v.uv.x, v.uv.y,
                        v.color.x, v.color.y, v.color.z, v.roughness, v.metallic}) h = fnv1a64_float(f, h);
        h = fnv1a64_val(v.part_id, h);
    }
    for (uint32_t idx : mesh.indices) h = fnv1a64_val(idx, h);
    for (const auto& r : mesh.ranges) {
        h = fnv1a64_val(static_cast<uint8_t>(r.kind), h);
        h = fnv1a64_val(r.index_offset, h); h = fnv1a64_val(r.index_count, h); h = fnv1a64_val(r.owner_part_id, h);
    }
    return h;
}

// ============================================================================
// 3. Procedural Silkscreen, AO, Sobel Normal & Mipmap Baker (bit-exact & fast)
// ============================================================================
namespace {

inline uint8_t round_u8(float x) noexcept {
    const int v = static_cast<int>(x + 0.5f);
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

uint32_t normalize_tex_size(uint32_t size) noexcept {
    const uint32_t s = std::clamp(size, 256u, 4096u);
    uint32_t pot = 256u;
    while (pot < s && pot < 4096u) pot <<= 1u;
    return pot;
}

uint64_t pcb_cache_key_hash(uint32_t size) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(kPcbAtlasGeneratorVersion, h);
    h = fnv1a64_val(normalize_tex_size(size), h);
    return fnv1a64_val(board_layout_hash(), h);
}

struct StrokeSeg { uint8_t x0{}, y0{}, x1{}, y1{}; };
struct VectorGlyph { uint8_t advance{6u}, count{0u}; std::array<StrokeSeg, 10> segs{}; };
struct PackedGlyphSpec { char ch; uint8_t adv; std::string_view data; };

constexpr uint8_t hex_nib(char c) noexcept { return (c >= '0' && c <= '9') ? static_cast<uint8_t>(c - '0') : static_cast<uint8_t>(10 + c - 'a'); }

constexpr std::array<PackedGlyphSpec, 72> kPackedGlyphs{{
    {' ', 6, ""}, {'.', 4, "2c2c"}, {',', 4, "2c1e"}, {'-', 7, "1767"}, {'_', 8, "0d8d"},
    {'/', 8, "1c72"}, {':', 4, "26262b2b"}, {'+', 8, "1777444a"}, {'(', 6, "4124242a2a4d"}, {')', 6, "2144444a4a2d"},
    {'0',10, "22727284848a8a7c7c2c2c1a1a1414222a74"}, {'1', 8, "2442424c2c6c"},
    {'2',10, "1432326262848486861c1c8c"}, {'3',10, "133232626284846747676789898a8a6c6c3c3c1b"},
    {'4',10, "6c6262191989"}, {'5',10, "8222221616666688888a8a6c6c2c2c1b"},
    {'6',10, "72323215151a1a3c3c6c6c8a8a8888666616"}, {'7',10, "1282823c"},
    {'8',10, "326262848467673737141432371a1a3c3c6c6c8a"}, {'9',10, "86363614143232626284848a8a6c6c2c"},
    {'A',10, "1c424252528c2979"}, {'B',10, "121c12626284846717676789896c6c1c"},
    {'C',10, "846262323214141a1a3c3c6c6c8a"}, {'D',10, "121c125252858589895c5c1c"},
    {'E', 9, "121c127217671c7c"}, {'F', 9, "121c12721767"},
    {'G',10, "846262323214141a1a3c3c7c7c8a8a878757"}, {'H',10, "121c828c1787"},
    {'I', 6, "1252323c1c5c"}, {'J', 9, "2272626a6a4c4c2c2c1a"},
    {'K',10, "121c8218468c"}, {'L', 9, "121c1c7c"}, {'M',11, "1c1212585892929c"},
    {'N',10, "1c12128c8c82"}, {'O',10, "32626284848a8a6c6c3c3c1a1a141432"},
    {'P',10, "1c1212626284848585676717"}, {'Q',10, "32626284848a8a6c6c3c3c1a1a141432598d"},
    {'R',10, "1c1212626284848585676717578c"}, {'S',10, "836262323214143737676789896c6c3c3c1b"},
    {'T',10, "1292525c"}, {'U',10, "121a1a3c3c6c6c8a8a82"}, {'V',10, "125c5c92"},
    {'W',12, "123c3c66669c9cb2"}, {'X',10, "128c821c"}, {'Y',10, "12579257575c"}, {'Z',10, "1282821c1c8c"},
    {'a', 9, "26666678787c7929291a1a2c2c7c"}, {'b', 9, "121c173636666678787a7a6c6c1c"},
    {'c', 8, "775656363618181a1a3c3c5c5c7b"}, {'d', 9, "727c775656363618181a1a3c3c7c"},
    {'e', 9, "19797977775656363618181a1a3c3c7c"}, {'f', 7, "62424233333c1666"},
    {'g', 9, "767d7d5e5e2e775656363618181a1a3c3c7c"}, {'h', 9, "121c173636666678787c"},
    {'i', 4, "2323262c"}, {'j', 5, "3333363d3d1e"}, {'k', 8, "121c7619387c"}, {'l', 4, "222c"},
    {'m',11, "161c17363657575c57767697979c"}, {'n', 9, "161c173636666678787c"},
    {'o', 9, "36565678787a7a5c5c3c3c1a1a181836"}, {'p', 9, "161e173636565678787a7a5c5c1c"},
    {'q', 9, "767e775656363618181a1a3c3c7c"}, {'r', 7, "161c18363666"},
    {'s', 8, "77565626261717292969697a7a6c6c2c2c1b"}, {'t', 7, "333b3b5c5c6c1666"},
    {'u', 9, "161a1a3c3c6c6c7a767c"}, {'v', 8, "164c4c76"}, {'w',11, "163c3c58587c7c96"},
    {'x', 8, "167c761c"}, {'y', 9, "164c762e"}, {'z', 8, "1676761c1c7c"},
}};

constexpr std::array<VectorGlyph, 128> kGlyphLut = []() constexpr noexcept {
    std::array<VectorGlyph, 128> lut{};
    for (const auto& sp : kPackedGlyphs) {
        VectorGlyph g{sp.adv, static_cast<uint8_t>(sp.data.size() / 4u), {}};
        for (uint8_t i = 0u; i < g.count; ++i) {
            const std::size_t o = static_cast<std::size_t>(i) * 4u;
            g.segs[i] = {hex_nib(sp.data[o]), hex_nib(sp.data[o + 1u]), hex_nib(sp.data[o + 2u]), hex_nib(sp.data[o + 3u])};
        }
        lut[static_cast<unsigned char>(sp.ch)] = g;
    }
    return lut;
}();

inline float smooth_edge(float e0, float e1, float x) noexcept {
    if (std::abs(e1 - e0) < 1e-6f) return x >= e1 ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float dist_sq_seg(float px, float py, float x0, float y0, float vx, float vy, float l2) noexcept {
    const float t = l2 > 1e-6f ? std::clamp(((px - x0) * vx + (py - y0) * vy) / l2, 0.0f, 1.0f) : 0.0f;
    const float dx = px - (x0 + t * vx), dy = py - (y0 + t * vy);
    return dx * dx + dy * dy;
}

struct InkStyle { uint8_t r{240u}, g{242u}, b{238u}, rough{148u}, metal{0u}; float h_um{44.0f}; };
constexpr InkStyle kSilkWhite{240u, 242u, 238u, 148u, 0u, 44.0f};
constexpr InkStyle kSilkEmerald{16u, 92u, 62u, 138u, 0u, 45.0f};
constexpr InkStyle kSilkDark{22u, 25u, 30u, 168u, 0u, 56.0f};

struct PcbCanvas {
    uint32_t size;
    float ppm_x, ppm_y;
    std::vector<uint8_t> albedo_ao, mat_norm;
    std::vector<float> height_um;

    explicit PcbCanvas(uint32_t s)
        : size(s), ppm_x(static_cast<float>(s) / kBoardWidthMm), ppm_y(static_cast<float>(s) / kBoardDepthMm)
        , albedo_ao(static_cast<std::size_t>(s) * s * 4u, 255u)
        , mat_norm(static_cast<std::size_t>(s) * s * 4u, 128u)
        , height_um(static_cast<std::size_t>(s) * s, 0.0f) {}

    float mx(float x) const noexcept { return (x / kBoardWidthMm) * static_cast<float>(size); }
    float my(float z) const noexcept { return (z / kBoardDepthMm) * static_cast<float>(size); }

    inline void write_solid(std::size_t p, uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov) noexcept {
        const std::size_t i = p * 4u;
        albedo_ao[i] = r; albedo_ao[i + 1u] = g; albedo_ao[i + 2u] = b;
        mat_norm[i] = ro; mat_norm[i + 1u] = me;
        height_um[p] = ov ? h : std::max(height_um[p], h);
    }

    inline void blend_pixel(int px, int py, float cov, uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        if (cov <= 0.004f || px < 0 || py < 0 || px >= static_cast<int>(size) || py >= static_cast<int>(size)) return;
        const std::size_t p = static_cast<std::size_t>(py) * size + static_cast<std::size_t>(px);
        if (cov >= 0.996f) { write_solid(p, r, g, b, ro, me, h, ov); return; }
        const std::size_t i = p * 4u;
        const float inv = 1.0f - cov;
        auto mix = [&](uint8_t d, uint8_t s) noexcept { return round_u8(static_cast<float>(d) * inv + static_cast<float>(s) * cov); };
        albedo_ao[i] = mix(albedo_ao[i], r); albedo_ao[i + 1u] = mix(albedo_ao[i + 1u], g); albedo_ao[i + 2u] = mix(albedo_ao[i + 2u], b);
        mat_norm[i] = mix(mat_norm[i], ro); mat_norm[i + 1u] = mix(mat_norm[i + 1u], me);
        const float bh = height_um[p] * inv + h * cov;
        height_um[p] = ov ? bh : std::max(height_um[p], bh);
    }

    void fill_rect_mm(float x0_t, float z0_t, float x1_t, float z1_t,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        const float fx0 = mx(std::min(x0_t, x1_t)), fx1 = mx(std::max(x0_t, x1_t));
        const float fy0 = my(std::min(z0_t, z1_t)), fy1 = my(std::max(z0_t, z1_t));
        const int si = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(fx0))), x1 = std::min(si - 1, static_cast<int>(std::ceil(fx1)));
        const int y0 = std::max(0, static_cast<int>(std::floor(fy0))), y1 = std::min(si - 1, static_cast<int>(std::ceil(fy1)));
        const int ix0 = std::max(x0, static_cast<int>(std::ceil(fx0))), ix1 = std::min(x1, static_cast<int>(std::floor(fx1)) - 1);
        uint8_t* ap = albedo_ao.data(); uint8_t* mp = mat_norm.data(); float* hp = height_um.data();
        for (int py = y0; py <= y1; ++py) {
            const float cy = static_cast<float>(py) + 0.5f, cyc = std::clamp(std::min(cy - fy0, fy1 - cy) + 0.5f, 0.0f, 1.0f);
            if (cyc >= 0.996f && ix0 <= ix1) {
                for (int px = x0; px < ix0; ++px)
                    blend_pixel(px, py, std::clamp(std::min(px + 0.5f - fx0, fx1 - (px + 0.5f)) + 0.5f, 0.0f, 1.0f) * cyc, r, g, b, ro, me, h, ov);
                const std::size_t row = static_cast<std::size_t>(py) * size;
                uint8_t* ar = ap + (row + static_cast<std::size_t>(ix0)) * 4u;
                uint8_t* mr = mp + (row + static_cast<std::size_t>(ix0)) * 4u;
                float* hr = hp + row + static_cast<std::size_t>(ix0);
                const int cnt = ix1 - ix0 + 1;
                if (ov) {
                    for (int k = 0; k < cnt; ++k, ar += 4, mr += 4) { ar[0] = r; ar[1] = g; ar[2] = b; mr[0] = ro; mr[1] = me; hr[k] = h; }
                } else {
                    for (int k = 0; k < cnt; ++k, ar += 4, mr += 4) { ar[0] = r; ar[1] = g; ar[2] = b; mr[0] = ro; mr[1] = me; if (h > hr[k]) hr[k] = h; }
                }
                for (int px = ix1 + 1; px <= x1; ++px)
                    blend_pixel(px, py, std::clamp(std::min(px + 0.5f - fx0, fx1 - (px + 0.5f)) + 0.5f, 0.0f, 1.0f) * cyc, r, g, b, ro, me, h, ov);
            } else {
                for (int px = x0; px <= x1; ++px)
                    blend_pixel(px, py, std::clamp(std::min(px + 0.5f - fx0, fx1 - (px + 0.5f)) + 0.5f, 0.0f, 1.0f) * cyc, r, g, b, ro, me, h, ov);
            }
        }
    }

    void draw_capsule_mm(float x0_t, float z0_t, float x1_t, float z1_t, float w_mm,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h) noexcept {
        const float p0x = mx(x0_t), p0y = my(z0_t), p1x = mx(x1_t), p1y = my(z1_t);
        const float rad = std::max(0.55f, 0.5f * w_mm * ppm_x), aa = 0.85f, pad = rad + aa, pad2 = pad * pad;
        const float vx = p1x - p0x, vy = p1y - p0y, l2 = vx * vx + vy * vy;
        const int si = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min(p0x, p1x) - pad))), x1 = std::min(si - 1, static_cast<int>(std::ceil(std::max(p0x, p1x) + pad)));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min(p0y, p1y) - pad))), y1 = std::min(si - 1, static_cast<int>(std::ceil(std::max(p0y, p1y) + pad)));
        for (int py = y0; py <= y1; ++py) {
            const float y = static_cast<float>(py) + 0.5f;
            for (int px = x0; px <= x1; ++px) {
                const float d2 = dist_sq_seg(static_cast<float>(px) + 0.5f, y, p0x, p0y, vx, vy, l2);
                if (d2 < pad2) blend_pixel(px, py, 1.0f - smooth_edge(rad - aa, pad, std::sqrt(d2)), r, g, b, ro, me, h);
            }
        }
    }

    void stroke_rect_mm(float cx, float cz, float w, float d, float lw, const InkStyle& ink = kSilkWhite) noexcept {
        const float x0 = cx - w * 0.5f, x1 = cx + w * 0.5f, z0 = cz - d * 0.5f, z1 = cz + d * 0.5f;
        draw_capsule_mm(x0, z0, x1, z0, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x0, z1, x1, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x0, z0, x0, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x1, z0, x1, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
    }

    void draw_disk_mm(float cx_t, float cz_t, float rad_mm,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        const float rx = rad_mm * ppm_x, ry = rad_mm * ppm_y, cx = mx(cx_t), cy = my(cz_t), aa = 0.85f;
        const int si = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - aa))), x1 = std::min(si - 1, static_cast<int>(std::ceil(cx + rx + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry - aa))), y1 = std::min(si - 1, static_cast<int>(std::ceil(cy + ry + aa)));
        const float irx = 1.0f / std::max(0.5f, rx), iry = 1.0f / std::max(0.5f, ry), ar = 0.5f * (rx + ry);
        const float o2 = (1.0f + aa / ar) * (1.0f + aa / ar), inn = std::max(0.0f, 1.0f - aa / ar), i2 = inn * inn;
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy) * iry, dy2 = dy * dy;
            const std::size_t row = static_cast<std::size_t>(py) * size;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx) * irx, d2 = dx * dx + dy2;
                if (d2 >= o2) continue;
                if (d2 <= i2) write_solid(row + static_cast<std::size_t>(px), r, g, b, ro, me, h, ov);
                else blend_pixel(px, py, 1.0f - smooth_edge(-aa, aa, (std::sqrt(d2) - 1.0f) * ar), r, g, b, ro, me, h, ov);
            }
        }
    }

    void draw_ring_mm(float cx_t, float cz_t, float rad_mm, float sw_mm, const InkStyle& ink) noexcept {
        const float rx = rad_mm * ppm_x, ry = rad_mm * ppm_y, cx = mx(cx_t), cy = my(cz_t);
        const float hw = std::max(0.6f, 0.5f * sw_mm * ppm_x), aa = 0.85f;
        const int si = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - hw - aa))), x1 = std::min(si - 1, static_cast<int>(std::ceil(cx + rx + hw + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry - hw - aa))), y1 = std::min(si - 1, static_cast<int>(std::ceil(cy + ry + hw + aa)));
        const float irx = 1.0f / std::max(0.5f, rx), iry = 1.0f / std::max(0.5f, ry), ar = 0.5f * (rx + ry);
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy) * iry;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx) * irx;
                const float dist = std::abs(std::sqrt(dx * dx + dy * dy) - 1.0f) * ar;
                if (dist < hw + aa) blend_pixel(px, py, 1.0f - smooth_edge(hw - aa, hw + aa, dist), ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
            }
        }
    }

    void draw_cu_polyline(std::initializer_list<Vec2> pts, float w_mm = 0.24f) noexcept {
        const Vec2* prev = nullptr;
        for (const auto& pt : pts) {
            if (prev) draw_capsule_mm(prev->x, prev->y, pt.x, pt.y, w_mm, 23u, 102u, 73u, 61u, 18u, 35.0f);
            prev = &pt;
        }
    }

    void draw_via_mm(float x, float z, bool gold) noexcept {
        if (gold) { draw_disk_mm(x, z, 0.42f, 218u, 180u, 78u, 42u, 236u, 38.0f); draw_disk_mm(x, z, 0.17f, 12u, 24u, 20u, 165u, 0u, 2.0f, true); }
        else      { draw_disk_mm(x, z, 0.34f, 23u, 102u, 73u, 64u, 16u, 34.0f);  draw_disk_mm(x, z, 0.14f, 8u, 44u, 30u, 130u, 0u, 4.0f, true); }
    }

    void draw_smd_passive_mm(float cx, float cz, float len, float wid, bool vert, bool res) noexcept {
        const float hl = len * 0.5f, hw = wid * 0.5f, pl = len * 0.30f;
        const uint8_t br = res ? 30u : 178u, bg = res ? 33u : 146u, bb = res ? 38u : 94u, bro = res ? 145u : 104u;
        if (!vert) {
            fill_rect_mm(cx - hl, cz - hw, cx - hl + pl, cz + hw, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx + hl - pl, cz - hw, cx + hl, cz + hw, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hl + pl * 0.85f, cz - hw * 0.88f, cx + hl - pl * 0.85f, cz + hw * 0.88f, br, bg, bb, bro, 8u, 48.0f);
        } else {
            fill_rect_mm(cx - hw, cz - hl, cx + hw, cz - hl + pl, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hw, cz + hl - pl, cx + hw, cz + hl, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hw * 0.88f, cz - hl + pl * 0.85f, cx + hw * 0.88f, cz + hl - pl * 0.85f, br, bg, bb, bro, 8u, 48.0f);
        }
    }

    void draw_text_mm(float x_t, float z_t, std::string_view text, float cap_h,
                      bool centered = true, bool vert_ccw = false, float sr = 0.135f, const InkStyle& ink = kSilkWhite) noexcept {
        if (text.empty()) return;
        const float mpu = cap_h / 10.0f;
        float tot = 0.0f;
        for (char c : text) { const auto u = static_cast<unsigned char>(c); tot += static_cast<float>((u < 128u ? kGlyphLut[u] : kGlyphLut[0]).advance); }
        if (tot <= 0.0f) return;
        float cur = centered ? -tot * mpu * 0.5f : 0.0f;
        const float sv = -7.0f * mpu, rad = std::max(0.55f, 0.5f * cap_h * sr * ppm_x), aa = 0.85f, pad = rad + aa, pad2 = pad * pad;
        const int si = static_cast<int>(size);
        for (char c : text) {
            const auto u = static_cast<unsigned char>(c);
            const VectorGlyph& g = u < 128u ? kGlyphLut[u] : kGlyphLut[0];
            if (g.count > 0u) {
                std::array<float, 10> sx0{}, sy0{}, vx{}, vy{}, l2{};
                float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
                for (uint8_t k = 0u; k < g.count; ++k) {
                    const auto& sg = g.segs[k];
                    const float u0 = cur + sg.x0 * mpu, v0 = sv + sg.y0 * mpu, u1 = cur + sg.x1 * mpu, v1 = sv + sg.y1 * mpu;
                    sx0[k] = mx(vert_ccw ? x_t + v0 : x_t + u0); sy0[k] = my(vert_ccw ? z_t - u0 : z_t + v0);
                    const float ex = mx(vert_ccw ? x_t + v1 : x_t + u1), ey = my(vert_ccw ? z_t - u1 : z_t + v1);
                    vx[k] = ex - sx0[k]; vy[k] = ey - sy0[k]; l2[k] = vx[k] * vx[k] + vy[k] * vy[k];
                    bx0 = std::min({bx0, sx0[k], ex}); bx1 = std::max({bx1, sx0[k], ex});
                    by0 = std::min({by0, sy0[k], ey}); by1 = std::max({by1, sy0[k], ey});
                }
                const int ix0 = std::max(0, static_cast<int>(std::floor(bx0 - pad))), ix1 = std::min(si - 1, static_cast<int>(std::ceil(bx1 + pad)));
                const int iy0 = std::max(0, static_cast<int>(std::floor(by0 - pad))), iy1 = std::min(si - 1, static_cast<int>(std::ceil(by1 + pad)));
                for (int py = iy0; py <= iy1; ++py) {
                    const float fy = static_cast<float>(py) + 0.5f;
                    for (int px = ix0; px <= ix1; ++px) {
                        const float fx = static_cast<float>(px) + 0.5f;
                        float md2 = pad2;
                        for (uint8_t k = 0u; k < g.count; ++k) md2 = std::min(md2, dist_sq_seg(fx, fy, sx0[k], sy0[k], vx[k], vy[k], l2[k]));
                        if (md2 < pad2) blend_pixel(px, py, 1.0f - smooth_edge(rad - aa, pad, std::sqrt(md2)), ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
                    }
                }
            }
            cur += static_cast<float>(g.advance) * mpu;
        }
    }

    void draw_cubic_ribbon_mm(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float w0, float w1, int steps, const InkStyle& ink) noexcept {
        Vec2 prev = p0;
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps), it = 1.0f - t;
            const Vec2 cur{it*it*it*p0.x + 3.f*it*it*t*p1.x + 3.f*it*t*t*p2.x + t*t*t*p3.x,
                           it*it*it*p0.y + 3.f*it*it*t*p1.y + 3.f*it*t*t*p2.y + t*t*t*p3.y};
            draw_capsule_mm(prev.x, prev.y, cur.x, cur.y, w0 + (w1 - w0) * t, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
            prev = cur;
        }
    }
};

void populate_mip_pyramid(PcbTextureSet& tex) {
    static const auto s2l = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) { const float s = i / 255.0f; t[i] = s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); }
        return t;
    }();
    static const auto l2s = []() {
        std::array<uint8_t, 4096> t{};
        for (std::size_t i = 0; i < 4096u; ++i) {
            const float l = i / 4095.0f, s = l <= 0.0031308f ? l * 12.92f : (1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f);
            t[i] = round_u8(s * 255.0f);
        }
        return t;
    }();
    static const auto u2n = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) t[i] = (i / 255.0f) * 2.0f - 1.0f;
        return t;
    }();

    tex.albedo_ao_mips.clear(); tex.material_normal_mips.clear();
    const uint8_t* sa = tex.albedo_ao_rgba.data(), *sm = tex.material_normal_rgba.data();
    uint32_t sw = tex.width, sh = tex.height;
    constexpr float kLScale = 0.25f * 4095.0f;

    while (sw > 1u || sh > 1u) {
        const uint32_t dw = std::max(1u, sw >> 1u), dh = std::max(1u, sh >> 1u);
        PcbMipLevel am{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};
        PcbMipLevel mm{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};
        uint8_t* da = am.rgba.data(), *dm = mm.rgba.data();
        const std::size_t rs = static_cast<std::size_t>(sw) * 4u;
        const bool even = (sw == dw * 2u && sh == dh * 2u);

        for (uint32_t y = 0u; y < dh; ++y) {
            const uint32_t sy0 = even ? y * 2u : std::min(y * 2u, sh - 1u);
            const uint32_t sy1 = even ? y * 2u + 1u : std::min(y * 2u + 1u, sh - 1u);
            const uint8_t* a0 = sa + sy0 * rs, *a1 = sa + sy1 * rs, *m0 = sm + sy0 * rs, *m1 = sm + sy1 * rs;
            uint8_t* dar = da + static_cast<std::size_t>(y) * dw * 4u;
            uint8_t* dmr = dm + static_cast<std::size_t>(y) * dw * 4u;
            for (uint32_t x = 0u; x < dw; ++x) {
                const std::size_t c0 = (even ? x * 2u : std::min(x * 2u, sw - 1u)) * 4u;
                const std::size_t c1 = (even ? x * 2u + 1u : std::min(x * 2u + 1u, sw - 1u)) * 4u;
                const std::size_t di = static_cast<std::size_t>(x) * 4u;
                const float lr = (s2l[a0[c0]]   + s2l[a0[c1]]   + s2l[a1[c0]]   + s2l[a1[c1]])   * kLScale;
                const float lg = (s2l[a0[c0+1]] + s2l[a0[c1+1]] + s2l[a1[c0+1]] + s2l[a1[c1+1]]) * kLScale;
                const float lb = (s2l[a0[c0+2]] + s2l[a0[c1+2]] + s2l[a1[c0+2]] + s2l[a1[c1+2]]) * kLScale;
                dar[di]   = l2s[std::clamp(static_cast<int>(lr + 0.5f), 0, 4095)];
                dar[di+1] = l2s[std::clamp(static_cast<int>(lg + 0.5f), 0, 4095)];
                dar[di+2] = l2s[std::clamp(static_cast<int>(lb + 0.5f), 0, 4095)];
                dar[di+3] = static_cast<uint8_t>((uint32_t(a0[c0+3]) + a0[c1+3] + a1[c0+3] + a1[c1+3] + 2u) >> 2u);
                dmr[di]   = static_cast<uint8_t>((uint32_t(m0[c0])   + m0[c1]   + m1[c0]   + m1[c1]   + 2u) >> 2u);
                dmr[di+1] = static_cast<uint8_t>((uint32_t(m0[c0+1]) + m0[c1+1] + m1[c0+1] + m1[c1+1] + 2u) >> 2u);

                const float nx0 = u2n[m0[c0+2]], nz0 = u2n[m0[c0+3]], nx1 = u2n[m0[c1+2]], nz1 = u2n[m0[c1+3]];
                const float nx2 = u2n[m1[c0+2]], nz2 = u2n[m1[c0+3]], nx3 = u2n[m1[c1+2]], nz3 = u2n[m1[c1+3]];
                const float snx = nx0 + nx1 + nx2 + nx3, snz = nz0 + nz1 + nz2 + nz3;
                const float sny = std::sqrt(std::max(0.0f, 1.0f - nx0*nx0 - nz0*nz0))
                                + std::sqrt(std::max(0.0f, 1.0f - nx1*nx1 - nz1*nz1))
                                + std::sqrt(std::max(0.0f, 1.0f - nx2*nx2 - nz2*nz2))
                                + std::sqrt(std::max(0.0f, 1.0f - nx3*nx3 - nz3*nz3));
                const float inv = 1.0f / std::max(1e-5f, std::sqrt(snx*snx + sny*sny + snz*snz));
                dmr[di+2] = round_u8((snx * inv * 0.5f + 0.5f) * 255.0f);
                dmr[di+3] = round_u8((snz * inv * 0.5f + 0.5f) * 255.0f);
            }
        }
        tex.albedo_ao_mips.push_back(std::move(am)); tex.material_normal_mips.push_back(std::move(mm));
        sa = tex.albedo_ao_mips.back().rgba.data(); sm = tex.material_normal_mips.back().rgba.data();
        sw = dw; sh = dh;
    }
}

struct UniqueFd {
    int fd{-1};
    UniqueFd() noexcept = default;
    explicit UniqueFd(int f) noexcept : fd(f) {}
    ~UniqueFd() { reset(); }
    UniqueFd(const UniqueFd&) = delete; UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& o) noexcept : fd(std::exchange(o.fd, -1)) {}
    UniqueFd& operator=(UniqueFd&& o) noexcept { if (this != &o) { reset(); fd = std::exchange(o.fd, -1); } return *this; }
    explicit operator bool() const noexcept { return fd >= 0; }
    int release() noexcept { return std::exchange(fd, -1); }
    void reset(int f = -1) noexcept { if (fd >= 0) (void)::close(fd); fd = f; }
};

bool io_all_fd(int fd, void* buf, std::size_t len, bool wr) noexcept {
    auto* p = static_cast<uint8_t*>(buf);
    while (len > 0u) {
        const ssize_t n = wr ? ::write(fd, p, len) : ::read(fd, p, len);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) return false;
        p += static_cast<std::size_t>(n); len -= static_cast<std::size_t>(n);
    }
    return true;
}

bool is_safe_cache_fn(const std::string& n) noexcept {
    return !n.empty() && n != "." && n != ".." && n.find('/') == std::string::npos;
}

UniqueFd open_cache_dir(const std::filesystem::path& dir, bool create_missing) {
    if (dir.empty() || !dir.is_absolute()) return {};
    auto open_d = [&]() { return UniqueFd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)); };
    UniqueFd dfd = open_d();
    if (!dfd) {
        if (!create_missing || errno != ENOENT) return {};
        if (dir.has_parent_path() && dir.parent_path() != dir) {
            std::error_code ec; std::filesystem::create_directories(dir.parent_path(), ec);
            if (ec) return {};
        }
        if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return {};
        dfd = open_d();
        if (!dfd) return {};
    }
    struct stat st{};
    if (::fstat(dfd.fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u) return {};
    return dfd;
}

struct PcbCacheHeaderV2 {
    uint64_t magic{kPcbCacheMagicV2};
    uint32_t version{kPcbCacheVersionV2}, size{0u};
    uint64_t cache_key_hash{0u}, payload_hash{0u}, byte_len{0u};
};

uint64_t pcb_base_hash(uint32_t w, uint32_t h, const std::vector<uint8_t>& a, const std::vector<uint8_t>& m) noexcept {
    uint64_t hh = fnv1a64_val(h, fnv1a64_val(w, 14695981039346656037ULL));
    return fnv1a64_bytes(m.data(), m.size(), fnv1a64_bytes(a.data(), a.size(), hh));
}

} // namespace

uint64_t PcbTextureSet::hash() const noexcept {
    uint64_t h = fnv1a64_val(static_cast<uint64_t>(albedo_ao_mips.size()), pcb_base_hash(width, height, albedo_ao_rgba, material_normal_rgba));
    for (const auto& m : albedo_ao_mips) h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), fnv1a64_val(m.height, fnv1a64_val(m.width, h)));
    for (const auto& m : material_normal_mips) h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), fnv1a64_val(m.height, fnv1a64_val(m.width, h)));
    return h;
}

PcbTextureSet bake_pcb_textures(uint32_t size) {
    const uint32_t s = normalize_tex_size(size);
    PcbCanvas cv(s);

    // 1. 8x8 woven FR-4 emerald solder mask (tile-copied row by row)
    std::array<std::array<float, 8>, 8> wh{};
    std::array<std::array<uint8_t, 32>, 8> w_alb{}, w_mat{};
    for (int y = 0; y < 8; ++y) {
        const float wy = std::sin(y * (kPi * 0.25f));
        for (int x = 0; x < 8; ++x) {
            const float wx = std::sin(x * (kPi * 0.25f)), w = 0.55f * wx * wx + 0.45f * wy * wy - 0.50f;
            const int d = static_cast<int>(std::round(w * 4.5f));
            wh[y][x] = 2.0f + 1.6f * w;
            w_alb[y][x*4+0] = static_cast<uint8_t>(std::clamp(14 + d, 0, 255));
            w_alb[y][x*4+1] = static_cast<uint8_t>(std::clamp(77 + d * 2, 0, 255));
            w_alb[y][x*4+2] = static_cast<uint8_t>(std::clamp(54 + d, 0, 255));
            w_alb[y][x*4+3] = 255u;
            w_mat[y][x*4+0] = 87u; w_mat[y][x*4+1] = 0u; w_mat[y][x*4+2] = 128u; w_mat[y][x*4+3] = 128u;
        }
    }
    for (uint32_t py = 0u; py < s; ++py) {
        const std::size_t ty = py & 7u, row = static_cast<std::size_t>(py) * s;
        uint8_t* ar = cv.albedo_ao.data() + row * 4u, *mr = cv.mat_norm.data() + row * 4u;
        float* hr = cv.height_um.data() + row;
        for (uint32_t px = 0u; px < s; px += 8u) {
            std::memcpy(ar + px * 4u, w_alb[ty].data(), 32u);
            std::memcpy(mr + px * 4u, w_mat[ty].data(), 32u);
            std::memcpy(hr + px, wh[ty].data(), 32u);
        }
    }

    // 2. Ground-plane pours & keepouts
    struct PourRect { float x0, z0, x1, z1; uint8_t r, g, b, ro, me; float h; bool ov; };
    for (const auto& pr : std::array<PourRect, 6>{{
            {10, 12, 58, 48, 10, 60, 42, 78, 10, 14, false}, {60, 16, 140, 48, 10, 60, 42, 78, 10, 14, false},
            {16, 48, 138, 108, 11, 62, 44, 80, 8, 12, false}, {50, 109, 120, 132, 10, 58, 41, 80, 8, 12, false},
            {106, 92, 136, 101, 18, 96, 66, 92, 0, 4, true}, {16, 84, 58, 99, 16, 88, 61, 90, 0, 5, true}}})
        cv.fill_rect_mm(pr.x0, pr.z0, pr.x1, pr.z1, pr.r, pr.g, pr.b, pr.ro, pr.me, pr.h, pr.ov);

    // 3. Copper bus traces
    for (int i = 0; i < 12; ++i) {
        const float zb = 56.8f + i * 2.1f, zg = (i & 1) == 0 ? 0.95f : -0.95f;
        cv.draw_cu_polyline({{69.5f, zb}, {64.2f, zb}, {62.6f, zb + zg}, {61.0f, zb - zg}, {59.4f, zb + zg}, {57.8f, zb}, {52.0f, zb}}, 0.24f);
    }
    for (int i = 0; i < 16; ++i) {
        const float zs = 59.5f + i * 1.25f, zd = 43.0f + i * 3.45f, bx = 95.0f + (i % 5) * 2.2f;
        cv.draw_cu_polyline({{88.5f, zs}, {bx, zs}, {std::min(bx + std::abs(zd - zs) * 0.65f, 134.0f), zd}, {143.0f, zd}}, 0.24f);
    }
    for (int m = 0; m < 4; ++m) {
        const float mz = 62.0f + m * 4.8f;
        cv.draw_cu_polyline({{134, mz}, {135.2f, mz}, {135.2f, mz - 1.4f}, {136.4f, mz - 1.4f}, {136.4f, mz + 1.4f},
                             {137.6f, mz + 1.4f}, {137.6f, mz - 1.4f}, {138.8f, mz - 1.4f}, {138.8f, mz}, {143, mz}}, 0.22f);
    }
    for (int i = 0; i < 8; ++i) {
        const float o = i * 1.15f;
        cv.draw_cu_polyline({{75 + o, 59}, {75 + o, 46}, {80.5f + o * 0.9f, 40}, {80.5f + o * 0.9f, 20.5f}}, 0.24f);
        cv.draw_cu_polyline({{84 + o * 0.8f, 59}, {84 + o * 0.8f, 50}, {100.5f + o, 34}, {100.5f + o, 11.5f}}, 0.24f);
    }
    for (int i = 0; i < 6; ++i) {
        const float dz = i * 1.3f;
        cv.draw_cu_polyline({{109.5f, 23 + dz}, {116, 23 + dz}, {122, 17 + dz}, {128, 17 + dz}}, 0.24f);
        cv.draw_cu_polyline({{88.5f, 58 + dz}, {104, 58 + dz}, {116 + dz * 1.1f, 46}}, 0.22f);
    }
    for (int i = 0; i < 8; ++i) {
        const float xsw = 54.0f + i * 7.8f, xsrc = 73.0f + i * 1.65f;
        cv.draw_cu_polyline({{xsrc, 79}, {xsrc, 89.5f}, {xsw, 96.5f}, {xsw, 122.5f}}, 0.26f);
    }
    for (int i = 0; i < 5; ++i) { const float o = i * 1.4f; cv.draw_cu_polyline({{88.5f, 75 + o}, {101, 87.5f + o}, {126 + o * 2.2f, 112}}, 0.24f); }
    for (int i = 0; i < 6; ++i) {
        const float o = i * 1.9f;
        cv.draw_cu_polyline({{69, 76 + o}, {58, 87 + o}, {38 + o * 0.9f, 107}, {38 + o * 0.9f, 124.5f}}, 0.24f);
        cv.draw_cu_polyline({{38, 62 + o}, {24, 62 + o}, {12.5f, 66 + o}}, 0.24f);
        cv.draw_cu_polyline({{38, 75 + o}, {26, 85 + o}, {12.5f, 85 + o}}, 0.24f);
    }
    for (int i = 0; i < 4; ++i) { const float o = i * 1.3f; cv.draw_cu_polyline({{19, 15 + o}, {22.8f, 34 + o}, {44, 38 + o}, {66, 52 + o}}, 0.36f); }

    // 4. Vias & ENIG test pads
    for (int i = 0; i < 24; ++i) { const float x = 12.f + i * 5.9f; cv.draw_via_mm(x, 14.5f, i % 5 == 0); cv.draw_via_mm(x, 132.2f, i % 6 == 0); }
    for (int i = 0; i < 18; ++i) { const float z = 18.f + i * 6.0f; cv.draw_via_mm(14.5f, z, i % 4 == 0); cv.draw_via_mm(156.5f, z, i % 5 == 0); }
    for (int r = 0; r < 12; ++r) for (int c = 0; c < 14; ++c) {
        const float vx = 21.f + c * 9.4f + ((r * 7 + c * 3) % 5) * 0.7f, vz = 22.f + r * 8.4f + ((r * 5 + c * 11) % 5) * 0.6f;
        if ((vx > 102.f && vx < 136.f && vz > 49.f && vz < 96.f) || (vx > 15.f && vx < 60.f && vz > 83.f && vz < 100.f) ||
            (vx > 50.f && vx < 85.f && vz > 98.f && vz < 112.f)) continue;
        cv.draw_via_mm(vx, vz, ((r * 13 + c * 7) % 5) == 0);
    }
    for (const Vec2& tp : std::array<Vec2, 12>{{{66.5f, 38}, {69, 38}, {56, 21.5f}, {58.5f, 21.5f}, {14, 44}, {14, 57},
            {148, 102.5f}, {152.5f, 102.5f}, {147, 18}, {149.5f, 18}, {24, 24.5f}, {39.5f, 44.5f}}}) {
        cv.draw_disk_mm(tp.x, tp.y, 0.92f, 222u, 184u, 80u, 40u, 238u, 40.0f);
        cv.draw_disk_mm(tp.x, tp.y, 0.42f, 10u, 18u, 14u, 170u, 0u, 2.0f, true);
    }

    // 5. SMD passives
    for (int i = 0; i < 20; ++i) cv.draw_smd_passive_mm(35.8f, 55.6f + i * 1.32f, 1.55f, 0.78f, false, i % 7 == 0);
    for (int i = 0; i < 9; ++i) { cv.draw_smd_passive_mm(56.5f + i * 1.32f, 67.5f, 1.45f, 0.76f, true, false); cv.draw_smd_passive_mm(91.5f + i * 1.32f, 67.5f, 1.45f, 0.76f, true, false); }
    for (int i = 0; i < 5; ++i) { cv.draw_smd_passive_mm(79.f, 52.0f + i * 1.25f, 1.45f, 0.76f, false, false); cv.draw_smd_passive_mm(79.f, 81.2f + i * 1.25f, 1.45f, 0.76f, false, false); }
    for (int i = 0; i < 10; ++i) { cv.draw_smd_passive_mm(42.f + i * 1.5f, 30.5f, 1.35f, 0.72f, true, i % 2 == 0); cv.draw_smd_passive_mm(92.f + i * 1.4f, 17.5f, 1.35f, 0.72f, true, i % 3 == 0); }
    for (int i = 0; i < 8; ++i) {
        cv.draw_smd_passive_mm(113.5f, 20.5f + i * 1.45f, 1.40f, 0.72f, false, i % 2 == 1);
        cv.draw_smd_passive_mm(74.5f, 29.0f + i * 1.45f, 1.40f, 0.72f, false, i % 3 == 1);
        cv.draw_smd_passive_mm(22.f + i * 1.55f, 29.0f, 1.35f, 0.72f, true, i % 2 == 0);
    }

    // 6-7. Pads & Silkscreen outlines
    for (const auto& part : kBoardParts) {
        const float xt = part.center_mm.x + kBoardWidthMm * 0.5f, zt = part.center_mm.z + kBoardDepthMm * 0.5f;
        if (part.kind == PartKind::MountingHole) {
            cv.draw_disk_mm(xt, zt, 3.25f, 212u, 215u, 220u, 42u, 238u, 38.0f);
            cv.draw_disk_mm(xt, zt, 1.65f, 14u, 20u, 18u, 175u, 0u, 0.0f, true);
        } else if (part.kind == PartKind::LedSmd && part.variant == 0u) {
            cv.fill_rect_mm(xt - 1.55f, zt - 0.70f, xt - 0.72f, zt + 0.70f, 220u, 182u, 78u, 42u, 235u, 38.0f);
            cv.fill_rect_mm(xt + 0.72f, zt - 0.70f, xt + 1.55f, zt + 0.70f, 220u, 182u, 78u, 42u, 235u, 38.0f);
        } else if (part.kind == PartKind::PmodHeader2x6) {
            const float rad = part.yaw_deg * kDegToRad, c = std::cos(rad), sn = std::sin(rad);
            for (int r = 0; r < 2; ++r) {
                const float lz = r == 0 ? -4.30f : -1.76f;
                for (int col = 0; col < 6; ++col) {
                    const float lx = (col - 2.5f) * 2.54f;
                    cv.draw_disk_mm(xt + lx * c + lz * sn, zt - lx * sn + lz * c, 0.88f, 220u, 182u, 78u, 42u, 236u, 38.0f);
                }
            }
        }
    }
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.kind == PartKind::PmodHeader2x6 ||
            part.kind == PartKind::AudioJack || part.kind == PartKind::VgaPort ||
            part.kind == PartKind::MicroUsb || part.center_mm.y > kBoardThicknessMm + 10.0f) continue;
        const bool r90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        cv.stroke_rect_mm(part.center_mm.x + kBoardWidthMm * 0.5f, part.center_mm.z + kBoardDepthMm * 0.5f,
                          (r90 ? part.size_mm.z : part.size_mm.x) + 0.55f, (r90 ? part.size_mm.x : part.size_mm.z) + 0.55f, 0.16f);
    }

    // 8. Branding & stickers
    struct Ribbon { Vec2 p0, p1, p2, p3; float w0, w1; };
    for (const auto& rb : std::array<Ribbon, 5>{{
            {{21.0f, 88.2f}, {16.2f, 86.2f}, {19.5f, 84.4f}, {25.5f, 87.2f}, 0.85f, 1.15f},
            {{25.5f, 87.2f}, {31.8f, 89.2f}, {33.5f, 86.4f}, {28.5f, 89.2f}, 1.15f, 1.05f},
            {{28.5f, 89.2f}, {23.2f, 91.2f}, {19.5f, 91.8f}, {17.8f, 93.4f}, 1.05f, 1.15f},
            {{17.8f, 93.4f}, {16.2f, 95.8f}, {22.5f, 94.6f}, {26.8f, 96.4f}, 1.15f, 1.05f},
            {{26.8f, 96.4f}, {31.8f, 98.4f}, {34.2f, 95.8f}, {29.6f, 93.4f}, 1.05f, 0.85f}}})
        cv.draw_cubic_ribbon_mm(rb.p0, rb.p1, rb.p2, rb.p3, rb.w0, rb.w1, 12, kSilkWhite);
    cv.draw_text_mm(47.2f, 90.2f, "ZedBoard", 3.5f, true, false, 0.165f);
    cv.draw_text_mm(47.2f, 95.8f, "www.zedboard.org", 1.75f, true, false, 0.13f);
    cv.fill_rect_mm(104.2f, 51.0f, 131.6f, 56.4f, 240u, 242u, 238u, 152u, 0u, 44.0f);
    for (const auto& [x0, z0, x1, z1, w] : std::array<std::array<float, 5>, 5>{{
            {105.6f, 55.4f, 108.4f, 51.8f, 0.42f}, {108.4f, 51.8f, 111.2f, 55.4f, 0.42f},
            {105.6f, 55.4f, 111.2f, 55.4f, 0.38f}, {107.1f, 54.4f, 108.4f, 52.8f, 0.30f}, {108.4f, 52.8f, 109.7f, 54.4f, 0.30f}}})
        cv.draw_capsule_mm(x0, z0, x1, z1, w, 14u, 78u, 54u, 132u, 0u, 45.0f);
    cv.draw_text_mm(121.4f, 53.7f, "DIGILENT", 2.35f, true, false, 0.165f, kSilkEmerald);
    cv.draw_text_mm(118.2f, 58.1f, "www.digilentinc.com", 1.18f, true, false, 0.13f);
    cv.draw_text_mm(104.4f, 60.2f, "Copyright 2012", 1.05f, false, false, 0.125f);
    cv.fill_rect_mm(105.4f, 63.5f, 132.8f, 70.4f, 236u, 238u, 234u, 174u, 0u, 55.0f);
    float bx = 110.2f;
    for (int i = 0; i < 42 && bx <= 127.8f; ++i) {
        const uint32_t bits = i < 24 ? 0xB6AD35CAu : 0x5AD6B34Du;
        const float bw = (i % 5 == 0 || i % 7 == 0) ? 0.56f : 0.28f;
        if (((bits >> static_cast<unsigned>(i % 24)) & 1u) != 0u) cv.fill_rect_mm(bx, 64.4f, bx + bw, 68.2f, 22u, 25u, 28u, 180u, 0u, 56.0f);
        bx += bw + 0.14f;
    }
    cv.draw_text_mm(119.1f, 69.3f, "D651025", 1.18f, true, false, 0.13f, kSilkDark);
    cv.draw_text_mm(105.6f, 72.3f, "PB200-248", 1.38f, false, false, 0.14f);
    cv.draw_text_mm(126.2f, 72.3f, "REV D", 1.38f, false, false, 0.14f);
    cv.draw_disk_mm(119.2f, 80.2f, 4.15f, 240u, 243u, 239u, 160u, 0u, 52.0f);
    cv.draw_ring_mm(119.2f, 80.2f, 3.72f, 0.26f, kSilkEmerald);
    cv.draw_text_mm(119.2f, 78.9f, "QC.OK", 1.35f, true, false, 0.15f, kSilkEmerald);
    cv.draw_text_mm(119.2f, 81.6f, "15", 1.80f, true, false, 0.16f, kSilkEmerald);
    for (int i = 0; i < 7; ++i) {
        const float sz = 86.2f + i * 0.80f;
        cv.fill_rect_mm(105.6f + std::abs(i - 3.f) * 0.42f, sz, 113.8f + (i - 3.f) * 0.35f, sz + 0.46f, 240u, 242u, 238u, 148u, 0u, 44.0f);
    }
    cv.draw_text_mm(124.2f, 88.8f, "AVNET", 2.95f, true, false, 0.175f);

    // 9. Silkscreen legends
    static constexpr std::array<std::string_view, 8> kSwL{"SW7(M15)", "SW6(H17)", "SW5(H18)", "SW4(H19)", "SW3(F21)", "SW2(H22)", "SW1(G22)", "SW0(F22)"};
    static constexpr std::array<std::string_view, 8> kLdL{"LD7(U14)", "LD6(U19)", "LD5(W22)", "LD4(V22)", "LD3(U21)", "LD2(U22)", "LD1(T21)", "LD0(T22)"};
    for (int i = 0; i < 8; ++i) { cv.draw_text_mm(54.f + i * 7.8f, 119.3f, kSwL[i], 0.94f, true, false, 0.14f); cv.draw_text_mm(54.f + i * 7.8f, 116.8f, kLdL[i], 0.94f, true, false, 0.14f); }
    struct Txt { float x, z; std::string_view t; float h; bool v; };
    static constexpr std::array<Txt, 48> kLbl{{
        {136, 103.2f, "BTNU (T18)", 1.04f, false}, {125.5f, 113.8f, "BTNL (N15)", 0.96f, false}, {136, 113.8f, "BTNC (P16)", 0.96f, false},
        {146.5f, 113.8f, "BTNR (R18)", 0.96f, false}, {136, 123.7f, "BTND (R16)", 0.96f, false}, {97.5f, 99.5f, "BTN8", 1.12f, false},
        {97.5f, 110.8f, "PB1 MIO50", 1.02f, false}, {107.5f, 99.5f, "BTN9", 1.12f, false}, {107.5f, 110.8f, "PB2 MIO51", 1.02f, false},
        {25.5f, 101.4f, "BTN6", 1.12f, false}, {25.5f, 111.8f, "PROG", 1.18f, false}, {35.5f, 101.4f, "BTN7", 1.12f, false},
        {35.5f, 111.8f, "PS-RST", 1.18f, false}, {44.5f, 104.2f, "DONE", 1.15f, false}, {44.5f, 110.6f, "LD12", 1.10f, false},
        {67.5f, 97.6f, "DISP1", 1.45f, false}, {114.8f, 103.8f, "VADJ", 1.12f, false}, {114.8f, 105.6f, "SELECT", 1.12f, false},
        {126.4f, 105.5f, "J18", 1.15f, false}, {117.5f, 126.6f, "STM-5", 1.45f, false}, {117.5f, 129.6f, "94V-0", 1.45f, false},
        {41.5f, 15.6f, "LINE IN", 1.12f, false}, {50.2f, 15.6f, "MIC", 1.12f, false}, {59, 15.6f, "LINE OUT", 1.10f, false},
        {67.8f, 15.6f, "HPH OUT", 1.10f, false}, {104.5f, 13.6f, "HDMI OUT", 1.15f, false}, {132, 15.8f, "VGA", 1.35f, false},
        {138, 34, "XADC HEADER", 1.25f, false}, {139.2f, 69.5f, "FMC-LPC", 1.45f, true}, {22.2f, 4.5f, "J20", 1.15f, false},
        {34.2f, 4.5f, "PROG", 1.18f, false}, {5.2f, 29.8f, "JTAG", 1.25f, false}, {24, 23.5f, "POWER", 1.10f, true},
        {12.2f, 27.7f, "ON", 1.05f, false}, {16.5f, 27.7f, "SW8", 1.05f, false}, {20.8f, 27.7f, "OFF", 1.05f, false},
        {9.2f, 35, "UART", 1.18f, true}, {9.2f, 50.5f, "USB OTG", 1.18f, true}, {25, 57.5f, "LD13", 1.08f, false},
        {25, 62.5f, "POWER", 1.18f, false}, {44, 44.8f, "L6", 1.15f, false}, {22.8f, 31.8f, "L7", 1.15f, false},
        {56.2f, 37.2f, "C365", 1.00f, false}, {56.2f, 41.2f, "C366", 1.00f, false}, {40.5f, 67.6f, "IC25", 1.04f, false},
        {40.5f, 81.2f, "IC26", 1.04f, false}, {104.5f, 33.4f, "IC6", 1.12f, false}, {28.5f, 21.4f, "IC29", 1.08f, false},
    }};
    for (std::size_t i = 0; i < 29u; ++i) cv.draw_text_mm(kLbl[i].x, kLbl[i].z, kLbl[i].t, kLbl[i].h, true, kLbl[i].v);
    for (int i = 0; i < 5; ++i) {
        constexpr std::array<std::string_view, 5> kM{"MIO6", "MIO5", "MIO4", "MIO3", "MIO2"}, kJ{"JP11", "JP10", "JP9", "JP8", "JP7"};
        const float px = 121.0f + (i - 2.f) * 2.54f;
        cv.draw_text_mm(px, 47.7f, kM[i], 1.05f, true, true); cv.draw_text_mm(px, 35.6f, kJ[i], 0.95f, true, true);
    }
    for (std::size_t i = 29u; i < kLbl.size(); ++i) cv.draw_text_mm(kLbl[i].x, kLbl[i].z, kLbl[i].t, kLbl[i].h, true, kLbl[i].v);
    static constexpr std::array<std::array<std::string_view, 6>, 5> kPL{{
        {"VCC", "GND", "JA4", "JA3", "JA2", "JA1"}, {"VCC", "GND", "JB4", "JB3", "JB2", "JB1"},
        {"VCC", "GND", "JC4", "JC3", "JC2", "JC1"}, {"VCC", "GND", "JD4", "JD3", "JD2", "JD1"},
        {"VCC", "GND", "JE4", "JE3", "JE2", "JE1"}}};
    for (int col = 0; col < 6; ++col) {
        const float lx = (col - 2.5f) * 2.54f;
        cv.draw_text_mm(40.5f + lx, 121.6f, kPL[0][col], 0.98f, true, true);
        cv.draw_text_mm(20.5f + lx, 121.6f, kPL[1][col], 0.98f, true, true);
        cv.draw_text_mm(13.8f, 111.5f + lx, kPL[2][col], 0.98f, false, false);
        cv.draw_text_mm(13.8f,  90.0f + lx, kPL[3][col], 0.98f, false, false);
        cv.draw_text_mm(13.8f,  68.5f + lx, kPL[4][col], 0.98f, false, false);
    }
    for (const auto& l : std::array<Txt, 5>{{{49.2f, 129, "JA1", 1.15f, false}, {29.8f, 129, "JB1", 1.15f, false},
            {8.8f, 121.4f, "JC1", 1.15f, false}, {8.8f, 99.8f, "JD1", 1.15f, false}, {8.8f, 78.3f, "JE1", 1.15f, false}}})
        cv.draw_text_mm(l.x, l.z, l.t, l.h);

    // 10. Contact AO (interior fast path avoids sqrt inside component footprints)
    constexpr float kAoM = 2.8f, kAoM2 = kAoM * kAoM, kInvAoM = 1.0f / kAoM;
    const float sx = kBoardWidthMm / static_cast<float>(s), sz = kBoardDepthMm / static_cast<float>(s);
    const int si = static_cast<int>(s);
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.center_mm.y > kBoardThicknessMm + 10.0f) continue;
        const float cx = part.center_mm.x + kBoardWidthMm * 0.5f, cz = part.center_mm.z + kBoardDepthMm * 0.5f;
        const bool r90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        const float hx = (r90 ? part.size_mm.z : part.size_mm.x) * 0.5f, hz = (r90 ? part.size_mm.x : part.size_mm.z) * 0.5f;
        const float ao_fl = std::clamp(0.62f - part.size_mm.y * 0.032f, 0.28f, 0.58f);
        const uint8_t ao_u = round_u8(ao_fl * 255.0f);
        const int x0 = std::max(0, static_cast<int>(std::floor(cv.mx(cx - hx - kAoM))));
        const int x1 = std::min(si - 1, static_cast<int>(std::ceil(cv.mx(cx + hx + kAoM))));
        const int y0 = std::max(0, static_cast<int>(std::floor(cv.my(cz - hz - kAoM))));
        const int y1 = std::min(si - 1, static_cast<int>(std::ceil(cv.my(cz + hz + kAoM))));
        const int ix0 = std::clamp(static_cast<int>(std::ceil(cv.mx(cx - hx) - 0.5f)), x0, x1 + 1);
        const int ix1 = std::clamp(static_cast<int>(std::floor(cv.mx(cx + hx) - 0.5f)), x0 - 1, x1);
        for (int py = y0; py <= y1; ++py) {
            const float dz = std::max(0.0f, std::abs((static_cast<float>(py) + 0.5f) * sz - cz) - hz), dz2 = dz * dz;
            if (dz2 >= kAoM2) continue;
            uint8_t* row = cv.albedo_ao.data() + static_cast<std::size_t>(py) * s * 4u;
            auto ao_edge = [&](int a, int b_end) noexcept {
                for (int px = a; px <= b_end; ++px) {
                    const float dx = std::max(0.0f, std::abs((static_cast<float>(px) + 0.5f) * sx - cx) - hx), d2 = dx * dx + dz2;
                    if (d2 >= kAoM2) continue;
                    uint8_t v = ao_u;
                    if (d2 > 0.0f) { const float t = std::sqrt(d2) * kInvAoM; v = round_u8((ao_fl + (1.0f - ao_fl) * (t * t * (3.0f - 2.0f * t))) * 255.0f); }
                    uint8_t& dst = row[static_cast<std::size_t>(px) * 4u + 3u];
                    if (v < dst) dst = v;
                }
            };
            if (dz2 == 0.0f && ix0 <= ix1) {
                ao_edge(x0, ix0 - 1);
                for (int px = ix0; px <= ix1; ++px) {
                    uint8_t& dst = row[static_cast<std::size_t>(px) * 4u + 3u];
                    if (ao_u < dst) dst = ao_u;
                }
                ao_edge(ix1 + 1, x1);
            } else {
                ao_edge(x0, x1);
            }
        }
    }

    // 11. 3x3 Sobel Normal Map (sliding-window column sums + zero PLT roundf calls)
    const float gx = 3.4f / (8.0f * (kBoardWidthMm * 1000.0f) / static_cast<float>(s));
    const float gz = 3.4f / (8.0f * (kBoardDepthMm * 1000.0f) / static_cast<float>(s));
    const float* hp = cv.height_um.data(); uint8_t* mp = cv.mat_norm.data();
    auto emit_n = [&](std::size_t idx, float dx, float dz) noexcept {
        const float inv = 1.0f / std::sqrt(dx * dx + 1.0f + dz * dz);
        mp[idx + 2u] = round_u8((-dx * inv * 0.5f + 0.5f) * 255.0f);
        mp[idx + 3u] = round_u8((-dz * inv * 0.5f + 0.5f) * 255.0f);
    };
    for (uint32_t py = 0u; py < s; ++py) {
        const float* rm = hp + static_cast<std::size_t>(py > 0u ? py - 1u : 0u) * s;
        const float* r0 = hp + static_cast<std::size_t>(py) * s;
        const float* rp = hp + static_cast<std::size_t>(py + 1u < s ? py + 1u : s - 1u) * s;
        const std::size_t ri = static_cast<std::size_t>(py) * s;
        float c0 = rm[0] + 2.0f * r0[0] + rp[0], c1 = rm[1] + 2.0f * r0[1] + rp[1];
        float d0 = rp[0] - rm[0], d1 = rp[1] - rm[1];
        emit_n(ri * 4u, (c1 - c0) * gx, (3.0f * d0 + d1) * gz);
        for (uint32_t px = 1u; px + 1u < s; ++px) {
            const float c2 = rm[px + 1] + 2.0f * r0[px + 1] + rp[px + 1];
            const float d2 = rp[px + 1] - rm[px + 1];
            emit_n((ri + px) * 4u, (c2 - c0) * gx, (d0 + 2.0f * d1 + d2) * gz);
            c0 = c1; c1 = c2; d0 = d1; d1 = d2;
        }
        emit_n((ri + s - 1u) * 4u, (c1 - c0) * gx, (d0 + 3.0f * d1) * gz);
    }

    PcbTextureSet out{s, s, std::move(cv.albedo_ao), std::move(cv.mat_norm), {}, {}};
    populate_mip_pyramid(out);
    return out;
}

std::filesystem::path cache_file_path(uint32_t size, const std::filesystem::path& ov) {
    std::filesystem::path base;
    if (!ov.empty()) { if (!ov.is_absolute()) return {}; base = ov; }
    else if (const char* x = std::getenv("XDG_CACHE_HOME"); x && x[0]) { std::filesystem::path d(x); if (!d.is_absolute()) return {}; base = d / "vzlab"; }
    else if (const char* h = std::getenv("HOME"); h && h[0]) { std::filesystem::path d(h); if (!d.is_absolute()) return {}; base = d / ".cache" / "vzlab"; }
    else return {};
    return base / ("zedboard_pcb_v2_" + std::to_string(normalize_tex_size(size)) + ".vzp");
}

bool save_pcb_cache(const PcbTextureSet& tex, const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) return false;
    const std::string fn = path.filename().string();
    const std::size_t exp = static_cast<std::size_t>(tex.width) * tex.height * 4u;
    if (!is_safe_cache_fn(fn) || tex.width == 0u || tex.width != tex.height ||
        tex.albedo_ao_rgba.size() != exp || tex.material_normal_rgba.size() != exp) return false;
    UniqueFd dfd = open_cache_dir(path.parent_path(), true);
    if (!dfd) return false;
    PcbCacheHeaderV2 hdr{kPcbCacheMagicV2, kPcbCacheVersionV2, tex.width, pcb_cache_key_hash(tex.width),
                         pcb_base_hash(tex.width, tex.height, tex.albedo_ao_rgba, tex.material_normal_rgba), exp};
    static std::atomic<uint64_t> seq{0u};
    std::string tmp; UniqueFd tfd;
    for (int a = 0; a < 64; ++a) {
        tmp = "." + fn + ".tmp." + std::to_string(static_cast<long long>(::getpid())) + "." + std::to_string(seq.fetch_add(1u, std::memory_order_relaxed));
        if (const int fd = ::openat(dfd.fd, tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600); fd >= 0) { tfd.reset(fd); break; }
        if (errno != EEXIST) return false;
    }
    if (!tfd) return false;
    const bool ok = io_all_fd(tfd.fd, &hdr, sizeof(hdr), true) &&
                    io_all_fd(tfd.fd, const_cast<uint8_t*>(tex.albedo_ao_rgba.data()), exp, true) &&
                    io_all_fd(tfd.fd, const_cast<uint8_t*>(tex.material_normal_rgba.data()), exp, true);
    if (!ok || ::close(tfd.release()) != 0 || ::renameat(dfd.fd, tmp.c_str(), dfd.fd, fn.c_str()) != 0) {
        (void)::unlinkat(dfd.fd, tmp.c_str(), 0); return false;
    }
    return true;
}

std::optional<PcbTextureSet> load_pcb_cache(const std::filesystem::path& path, uint32_t expected_size) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) return std::nullopt;
    const std::string fn = path.filename().string();
    if (!is_safe_cache_fn(fn)) return std::nullopt;
    UniqueFd dfd = open_cache_dir(path.parent_path(), false);
    if (!dfd) return std::nullopt;
    UniqueFd ffd(::openat(dfd.fd, fn.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    if (!ffd) return std::nullopt;
    struct stat st{};
    const uint32_t s = normalize_tex_size(expected_size);
    const std::size_t exp = static_cast<std::size_t>(s) * s * 4u;
    if (::fstat(ffd.fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid() ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u || st.st_size < 0 ||
        static_cast<std::size_t>(st.st_size) != sizeof(PcbCacheHeaderV2) + exp * 2u) return std::nullopt;
    PcbCacheHeaderV2 hdr{};
    if (!io_all_fd(ffd.fd, &hdr, sizeof(hdr), false) || hdr.magic != kPcbCacheMagicV2 ||
        hdr.version != kPcbCacheVersionV2 || hdr.size != s || hdr.cache_key_hash != pcb_cache_key_hash(s) || hdr.byte_len != exp)
        return std::nullopt;
    PcbTextureSet tex{s, s, std::vector<uint8_t>(exp), std::vector<uint8_t>(exp), {}, {}};
    if (!io_all_fd(ffd.fd, tex.albedo_ao_rgba.data(), exp, false) ||
        !io_all_fd(ffd.fd, tex.material_normal_rgba.data(), exp, false) ||
        pcb_base_hash(s, s, tex.albedo_ao_rgba, tex.material_normal_rgba) != hdr.payload_hash) return std::nullopt;
    populate_mip_pyramid(tex);
    return tex;
}

PcbTextureSet load_or_bake_pcb_textures(uint32_t size, const std::filesystem::path& ov) {
    const uint32_t s = normalize_tex_size(size);
    const auto p = cache_file_path(s, ov);
    if (!p.empty()) if (auto c = load_pcb_cache(p, s)) return *c;
    PcbTextureSet baked = bake_pcb_textures(s);
    if (!p.empty()) (void)save_pcb_cache(baked, p);
    return baked;
}

// ============================================================================
// 4. Pmod Cards Geometry, Transforms, Picking & Command Tracker
// ============================================================================
namespace {

constexpr Vec3 kOledObbC{0, 0.25f, 11.25f}, kOledObbS{35.f, 5.8f, 22.5f}, kOledConnC{0, 0, 1.25f}, kOledConnS{15.24f, 5.f, 2.5f}, kOledBodyC{0, 0.25f, 12.5f}, kOledBodyS{35.f, 5.8f, 20.f};
constexpr Vec3 kAclObbC{0, 0, 11.25f}, kAclObbS{24.f, 5.4f, 22.5f};
constexpr Vec3 kSsdObbC{0, 0.4f, 11.25f}, kSsdObbS{26.f, 5.6f, 22.5f}, kSsdConnC{0, 0, 1.25f}, kSsdConnS{15.24f, 5.f, 2.5f}, kSsdBodyC{0, 0.4f, 12.5f}, kSsdBodyS{26.f, 5.6f, 20.f};

OBB make_local_obb(const Mat4& m, const Vec3& c, const Vec3& s) noexcept {
    return {m.transform_point(c), s * 0.5f, normalized(m.transform_dir({1, 0, 0})), normalized(m.transform_dir({0, 1, 0})), normalized(m.transform_dir({0, 0, 1}))};
}
PmodCardTransform build_card_tf(const PmodCardMount& mount, const Mat4& tilt, const Vec3& lc, const Vec3& ls) noexcept {
    const Mat4 model = Mat4::translate(mount.origin_mm) * Mat4::rotate_y(mount.yaw_deg * kDegToRad) * tilt;
    return {model.m, model, make_local_obb(model, lc, ls), mount};
}
void append_male_hdr(detail::MeshBuilder& b, uint32_t pid) {
    b.append_chamfered_box({0, 0, 1.25f}, {15.24f, 5.0f, 2.5f}, 0.16f, 0, {0.09f, 0.10f, 0.12f}, 0.48f, 0.03f, pid);
    for (int r = 0; r < 2; ++r) {
        const float py = r == 0 ? 1.27f : -1.27f, ty = r == 0 ? 0.64f : -0.64f;
        for (int c = 0; c < 6; ++c) {
            const float px = (c - 2.5f) * 2.54f;
            b.append_box({px, py, 1.3f}, {0.64f, 0.64f, 5.8f}, 0, kGold, 0.19f, 0.94f, pid);
            b.append_box({px, ty, 4.1f}, {0.64f, 1.50f, 0.64f}, 0, kGold, 0.19f, 0.94f, pid);
        }
    }
}

} // namespace

std::optional<PmodCardMount> pmod_card_mount(int port) noexcept {
    if (port < 0 || port > 3) return std::nullopt;
    const uint32_t hid = 28u + static_cast<uint32_t>(port);
    const PartSpec* h = find_part_by_id(hid);
    if (!h) return std::nullopt;
    const float rad = h->yaw_deg * kDegToRad;
    const Vec3 out{std::sin(rad), 0.0f, std::cos(rad)};
    return PmodCardMount{static_cast<uint8_t>(port), hid, {h->center_mm.x + out.x * 7.25f, kBy + 2.75f, h->center_mm.z + out.z * 7.25f}, out, h->yaw_deg};
}

std::optional<PmodCardTransform> pmod_oled_card_transform(int port) noexcept {
    if (const auto m = pmod_card_mount(port)) return build_card_tf(*m, Mat4::identity(), kOledObbC, kOledObbS);
    return std::nullopt;
}
std::optional<PmodCardTransform> pmod_acl_card_transform(int port, float pitch, float roll) noexcept {
    const auto m = pmod_card_mount(port);
    if (!m) return std::nullopt;
    const float sp = std::isfinite(pitch) ? std::clamp(pitch, -85.f, 85.f) : 0.f, sr = std::isfinite(roll) ? std::clamp(roll, -85.f, 85.f) : 0.f;
    return build_card_tf(*m, Mat4::rotate_x(sp * kDegToRad) * Mat4::rotate_z(sr * kDegToRad), kAclObbC, kAclObbS);
}
std::optional<PmodCardTransform> pmod_ssd_card_transform(int port) noexcept {
    if (const auto m = pmod_card_mount(port)) return build_card_tf(*m, Mat4::identity(), kSsdObbC, kSsdObbS);
    return std::nullopt;
}

PmodCardMesh generate_pmod_oled_card_mesh() {
    MeshData tmp{}; tmp.vertices.reserve(2400u); tmp.indices.reserve(5000u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t id = kPmodCardPartIdOled;
    append_male_hdr(b, id);
    b.append_chamfered_box({0, 0, 12.5f}, {35.f, 1.6f, 20.f}, 0.18f, 0, {0.07f, 0.10f, 0.14f}, 0.38f, 0.04f, id);
    b.append_box({0, 0, 22.48f}, {34.2f, 0.75f, 0.08f}, 0, {0.18f, 0.22f, 0.18f}, 0.58f, 0.02f, id);
    for (float sx : {-14.6f, 14.6f}) b.append_hollow_cylinder_y({sx, 0, 19.6f}, 2.1f, 1.15f, 1.68f, 12u, kGold, kDarkCav, 0.22f, 0.90f, 0.75f, 0.04f, id);
    b.append_smd_cap({-11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0, id, false);
    b.append_smd_cap({ 11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0, id, false);
    b.append_smd_cap({ -8.5f, 1.05f, 5.2f}, 1.8f, 0.50f, 1.0f, 0, id, true);
    b.append_chamfered_box({0, 1.55f, 13.5f}, {29.4f, 1.50f, 11.4f}, 0.20f, 0, {0.055f, 0.062f, 0.078f}, 0.44f, 0.04f, id);
    b.append_chamfered_box({0, 2.50f, 13.5f}, {27.6f, 0.62f, 9.8f}, 0.14f, 0, {0.03f, 0.038f, 0.052f}, 0.10f, 0.06f, id);
    b.append_box({-14.5f, 1.60f, 13.5f}, {1.6f, 0.30f, 6.8f}, 0, {0.78f, 0.36f, 0.08f}, 0.32f, 0.12f, id);
    const auto bc = static_cast<uint32_t>(tmp.indices.size());
    b.append_quad({-12.2f, 2.86f, 9.7f}, {-12.2f, 2.86f, 17.3f}, {12.2f, 2.86f, 17.3f}, {12.2f, 2.86f, 9.7f},
                  {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, id);
    const auto gc = static_cast<uint32_t>(tmp.indices.size()) - bc;
    return {std::move(tmp.vertices), std::move(tmp.indices), {SubmeshKind::StaticParts, 0u, bc, id}, {SubmeshKind::OledGlass, bc, gc, id}};
}

PmodCardMesh generate_pmod_acl_card_mesh() {
    MeshData tmp{}; tmp.vertices.reserve(2000u); tmp.indices.reserve(4500u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t id = kPmodCardPartIdAcl;
    constexpr Vec3 kAxX{0.90f, 0.30f, 0.25f}, kAxY{0.26f, 0.82f, 0.42f};
    append_male_hdr(b, id);
    b.append_chamfered_box({0, 0, 12.5f}, {24.f, 1.6f, 20.f}, 0.18f, 0, {0.08f, 0.11f, 0.15f}, 0.36f, 0.04f, id);
    for (float sx : {-9.2f, 9.2f}) b.append_hollow_cylinder_y({sx, 0, 19.6f}, 1.85f, 1.0f, 1.68f, 12u, kGold, kDarkCav, 0.22f, 0.90f, 0.75f, 0.04f, id);
    b.append_chamfered_box({0, 1.28f, 12.5f}, {5.2f, 0.96f, 3.4f}, 0.14f, 0, {0.11f, 0.12f, 0.14f}, 0.42f, 0.04f, id);
    b.append_cylinder_y({-1.85f, 1.78f, 11.45f}, 0.32f, 0.08f, 8u, 0, {0.78f, 0.80f, 0.84f}, 0.45f, 0.05f, id);
    for (int i = 0; i < 5; ++i) for (float sz : {-1.82f, 1.82f}) b.append_box({-1.6f + i * 0.80f, 0.88f, 12.5f + sz}, {0.36f, 0.22f, 0.38f}, 0, kSilver, 0.22f, 0.92f, id);
    for (float dz : {-0.55f, 0.55f}) for (float sx : {-2.72f, 2.72f}) b.append_box({sx, 0.88f, 12.5f + dz}, {0.38f, 0.22f, 0.36f}, 0, kSilver, 0.22f, 0.92f, id);
    for (float z : {11.2f, 13.8f}) { b.append_smd_cap({-6.2f, 1.12f, z}, 2.0f, 0.64f, 1.2f, 0, id, false); b.append_smd_cap({6.2f, 1.06f, z}, 1.8f, 0.52f, 1.0f, 0, id, true); }
    b.append_cylinder_y({0, 0.84f, 17.8f}, 0.60f, 0.10f, 10u, 0, {0.88f, 0.90f, 0.92f}, 0.50f, 0.04f, id);
    b.append_box({2.3f, 0.84f, 17.8f}, {4.0f, 0.10f, 0.45f}, 0, kAxX, 0.40f, 0.06f, id);
    b.append_box({4.3f, 0.84f, 17.8f}, {0.9f, 0.12f, 1.10f}, 0, kAxX, 0.40f, 0.06f, id);
    b.append_box({0.0f, 0.84f, 19.8f}, {0.45f, 0.10f, 3.4f}, 0, kAxY, 0.40f, 0.06f, id);
    b.append_box({0.0f, 0.84f, 21.5f}, {1.10f, 0.12f, 0.9f}, 0, kAxY, 0.40f, 0.06f, id);
    const auto bc = static_cast<uint32_t>(tmp.indices.size());
    return {std::move(tmp.vertices), std::move(tmp.indices), {SubmeshKind::StaticParts, 0u, bc, id}, {SubmeshKind::OledGlass, 0u, 0u, id}};
}

PmodSsdCardMesh generate_pmod_ssd_card_mesh() {
    MeshData tmp{}; tmp.vertices.reserve(2400u); tmp.indices.reserve(5200u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t id = kPmodCardPartIdSsd;
    append_male_hdr(b, id);
    b.append_chamfered_box({0, 0, 12.5f}, {26.f, 1.6f, 20.f}, 0.18f, 0, {0.07f, 0.10f, 0.14f}, 0.38f, 0.04f, id);
    b.append_box({0, 0, 22.48f}, {25.2f, 0.75f, 0.08f}, 0, {0.18f, 0.22f, 0.18f}, 0.58f, 0.02f, id);
    for (float sx : {-10.2f, 10.2f}) b.append_hollow_cylinder_y({sx, 0, 19.6f}, 1.85f, 1.0f, 1.68f, 12u, kGold, kDarkCav, 0.22f, 0.90f, 0.75f, 0.04f, id);
    for (int i = 0; i < 4; ++i) b.append_smd_cap({-6.0f + i * 4.0f, 1.06f, 4.9f}, 1.8f, 0.50f, 1.0f, 0, id, true);
    constexpr float kBz = 13.4f;
    b.append_chamfered_box({0, 1.85f, kBz}, {21.6f, 2.10f, 13.6f}, 0.22f, 0, {0.045f, 0.050f, 0.062f}, 0.46f, 0.04f, id);
    b.append_box({0, 2.86f, kBz}, {20.2f, 0.14f, 12.2f}, 0, {0.025f, 0.028f, 0.036f}, 0.35f, 0.05f, id);
    const auto bc = static_cast<uint32_t>(tmp.indices.size());
    PmodSsdCardMesh out{};
    constexpr std::array<std::array<float, 4>, 7> kSegs{{
        {0, -4.4f, 3.8f, 0.95f}, {2.25f, -2.2f, 0.95f, 3.6f}, {2.25f, 2.2f, 0.95f, 3.6f},
        {0,  4.4f, 3.8f, 0.95f}, {-2.25f, 2.2f, 0.95f, 3.6f}, {-2.25f, -2.2f, 0.95f, 3.6f}, {0, 0, 3.8f, 0.95f}}};
    for (std::size_t d = 0u; d < 2u; ++d) {
        const float cx = d == 0u ? 4.8f : -4.8f;
        for (std::size_t s = 0u; s < 7u; ++s) {
            const auto so = static_cast<uint32_t>(tmp.indices.size());
            b.append_chamfered_box({cx + kSegs[s][0], 2.98f, kBz + kSegs[s][1]}, {kSegs[s][2], 0.28f, kSegs[s][3]}, 0.10f, 0, {0.15f, 0.035f, 0.035f}, 0.20f, 0.02f, id);
            out.seg_ranges[d * 7u + s] = {SubmeshKind::LedLens, so, static_cast<uint32_t>(tmp.indices.size()) - so, id};
        }
    }
    out.vertices = std::move(tmp.vertices); out.indices = std::move(tmp.indices);
    out.body = {SubmeshKind::StaticParts, 0u, bc, id};
    return out;
}

bool pick_pmod_cards(
    const Vec3& orig, const Vec3& dir, int oled_port, int acl_port,
    float acl_pitch, float acl_roll, PmodCardHit& out, int ssd_port) noexcept {
    if (!std::isfinite(orig.x) || !std::isfinite(orig.y) || !std::isfinite(orig.z) ||
        !std::isfinite(dir.x) || !std::isfinite(dir.y) || !std::isfinite(dir.z)) return false;
    const Vec3 dn = normalized(dir);
    if (!std::isfinite(dn.x) || !std::isfinite(dn.y) || !std::isfinite(dn.z) || length_sq(dn) < 1e-8f) return false;
    const Ray ray{orig, dn};
    bool found = false; PmodCardHit best{};
    auto test = [&](uint16_t pid, uint8_t port, const OBB& obb) noexcept {
        if (const auto t = intersect_ray_obb(ray, obb); t && (!found || *t < best.t_hit)) {
            best = {pid, port, *t, ray.origin + ray.dir * (*t)}; found = true;
        }
    };
    if (const auto tf = pmod_oled_card_transform(oled_port)) {
        test(kPmodCardPartIdOled, tf->mount.port, make_local_obb(tf->model, kOledConnC, kOledConnS));
        test(kPmodCardPartIdOled, tf->mount.port, make_local_obb(tf->model, kOledBodyC, kOledBodyS));
    }
    if (const auto tf = pmod_acl_card_transform(acl_port, acl_pitch, acl_roll)) test(kPmodCardPartIdAcl, tf->mount.port, tf->obb);
    if (const auto tf = pmod_ssd_card_transform(ssd_port)) {
        test(kPmodCardPartIdSsd, tf->mount.port, make_local_obb(tf->model, kSsdConnC, kSsdConnS));
        test(kPmodCardPartIdSsd, tf->mount.port, make_local_obb(tf->model, kSsdBodyC, kSsdBodyS));
    }
    if (found) out = best;
    return found;
}

void apply_acl_drag_delta(float dx, float dy, float& pitch, float& roll, float sens) noexcept {
    if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(sens)) return;
    pitch = std::clamp((std::isfinite(pitch) ? pitch : 0.0f) - dy * sens, -85.0f, 85.0f);
    roll  = std::clamp((std::isfinite(roll)  ? roll  : 0.0f) + dx * sens, -85.0f, 85.0f);
}

PmodCardTrackedState normalize_pmod_card_state(PmodCardTrackedState s) noexcept {
    auto cf = [](float v, float lo, float hi, float def) noexcept { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
    s.oled_port = (s.oled_port >= 0 && s.oled_port <= 3) ? s.oled_port : -1;
    s.acl_port  = (s.acl_port >= 0 && s.acl_port <= 3 && s.acl_port != s.oled_port) ? s.acl_port : -1;
    s.ssd_port  = (s.ssd_port >= 0 && s.ssd_port <= 3) ? s.ssd_port : -1;
    if (s.ssd_port < 0 || !((s.ssd_port == 0 && s.ssd_dual_port == 1) || (s.ssd_port == 2 && s.ssd_dual_port == 3))) s.ssd_dual_port = -1;
    if (s.ssd_port >= 0 && (s.ssd_port == s.oled_port || s.ssd_port == s.acl_port ||
                            (s.ssd_dual_port >= 0 && (s.ssd_dual_port == s.oled_port || s.ssd_dual_port == s.acl_port))))
        { s.ssd_port = -1; s.ssd_dual_port = -1; }
    s.acl_pitch_deg = cf(s.acl_pitch_deg, -85.f, 85.f, 0.f); s.acl_roll_deg = cf(s.acl_roll_deg, -85.f, 85.f, 0.f);
    s.acl_yaw_deg = cf(s.acl_yaw_deg, -180.f, 180.f, 0.f); s.acl_vib_amp_g = cf(s.acl_vib_amp_g, 0.f, 16.f, 0.25f);
    s.acl_vib_freq_hz = cf(s.acl_vib_freq_hz, 0.f, 500.f, 12.f);
    return s;
}

PmodCardTrackedState pmod_card_visual_fallback(bool has_vis, const ipc::BoardVisualState& v) noexcept {
    PmodCardTrackedState out{};
    if (!has_vis) return out;
    const int vo = ((v.flags & ipc::kVisualFlagOled1Valid) && v.pmod_acl.oled_port <= 3u) ? static_cast<int>(v.pmod_acl.oled_port) : -1;
    const int va = ((v.flags & ipc::kVisualFlagPmodAclValid) && v.pmod_acl.acl_port <= 3u) ? static_cast<int>(v.pmod_acl.acl_port) : -1;
    if (vo >= 0 && va == vo) return out;
    out.oled_port = vo; out.acl_port = va;
    if (va >= 0) {
        out.acl_pitch_deg = v.pmod_acl.pitch_cdeg * 0.01f; out.acl_roll_deg = v.pmod_acl.roll_cdeg * 0.01f;
        out.acl_yaw_deg = v.pmod_acl.yaw_cdeg * 0.01f;
        out.acl_free_fall = (v.pmod_acl.flags & ipc::kPmodAclVisualFreeFall) != 0u;
        out.acl_vibration = (v.pmod_acl.flags & ipc::kPmodAclVisualVibration) != 0u;
    }
    if ((v.flags & ipc::kVisualFlagPmodSsdValid) && v.pmod_ssd.port <= 3u) {
        out.ssd_port = static_cast<int>(v.pmod_ssd.port);
        if ((v.pmod_ssd.port == 0u && v.pmod_ssd.dual_port == 1u) || (v.pmod_ssd.port == 2u && v.pmod_ssd.dual_port == 3u))
            out.ssd_dual_port = static_cast<int>(v.pmod_ssd.dual_port);
    }
    return normalize_pmod_card_state(out);
}

PmodCardSyncPlan plan_pmod_card_reconnect_sync(const PmodCardTrackedState& t, bool sd, bool aod) noexcept {
    const bool ao = (t.oled_port >= 0 || t.acl_port >= 0) || aod, ss = (t.ssd_port >= 0) || sd;
    return {ao, ss, ao && t.ssd_port >= 0};
}

PmodCardFlushStep next_pmod_card_flush_step(bool p_ao, bool p_ssd, bool p_pre, int ssd_port) noexcept {
    if (p_pre) return PmodCardFlushStep::ssd_pre_detach;
    if (p_ssd && ssd_port < 0) return PmodCardFlushStep::ssd_detach;
    if (p_ao) return PmodCardFlushStep::acl_oled;
    if (p_ssd && ssd_port >= 0) return PmodCardFlushStep::ssd_attach;
    return PmodCardFlushStep::none;
}

uint64_t PmodCardCommandTracker::mark_edited(PmodCardCmdScope s) noexcept {
    if (scope_has_acl_oled(s)) ++acl_oled_rev_;
    if (scope_has_ssd(s)) ++ssd_rev_;
    return config_rev();
}
void PmodCardCommandTracker::record_enqueued(const PmodCardTrackedState& st, PmodCardCmdScope s) {
    queued_.push_back({acl_oled_rev_, ssd_rev_, st, s});
}
PmodCardRejectionResult PmodCardCommandTracker::on_reply(
    bool accepted, bool again, bool ao_sync, bool ssd_sync, const PmodCardTrackedState& fb) noexcept {
    PmodCardRejectionResult out{};
    if (again) return out;
    const bool had = !queued_.empty();
    QueuedPmodCardCmd ent{acl_oled_rev_, ssd_rev_, {}, PmodCardCmdScope::all};
    if (had) { ent = queued_.front(); queued_.pop_front(); }
    const bool m_ao = has_more_queued(PmodCardCmdScope::acl_oled), m_ssd = has_more_queued(PmodCardCmdScope::ssd);
    if (pending_acl_oled_rollback_ && acl_oled_rev_ > rejected_acl_oled_rev_) pending_acl_oled_rollback_ = false;
    if (pending_ssd_rollback_ && ssd_rev_ > rejected_ssd_rev_) pending_ssd_rollback_ = false;
    if (accepted) {
        if (had) {
            if (ent.scope == PmodCardCmdScope::all) {
                last_accepted_state_ = normalize_pmod_card_state(ent.state);
            } else {
                PmodCardTrackedState m = last_accepted_state_.value_or(fb);
                if (ent.scope == PmodCardCmdScope::acl_oled) {
                    const int sp = m.ssd_port, sdp = m.ssd_dual_port;
                    m = ent.state; m.ssd_port = sp; m.ssd_dual_port = sdp;
                } else { m.ssd_port = ent.state.ssd_port; m.ssd_dual_port = ent.state.ssd_dual_port; }
                last_accepted_state_ = normalize_pmod_card_state(m);
            }
            if (scope_has_acl_oled(ent.scope)) {
                out.acked_acl_oled_detached = (ent.state.oled_port < 0 && ent.state.acl_port < 0);
                out.acked_acl_oled_rev = ent.acl_oled_rev;
                if (pending_acl_oled_rollback_ && ent.acl_oled_rev >= rejected_acl_oled_rev_) pending_acl_oled_rollback_ = false;
            }
            if (scope_has_ssd(ent.scope)) {
                out.acked_ssd = true; out.acked_ssd_detached = ent.state.ssd_port < 0;
                out.more_ssd_queued = m_ssd; out.acked_ssd_rev = ent.ssd_rev;
                if (pending_ssd_rollback_ && ent.ssd_rev >= rejected_ssd_rev_) pending_ssd_rollback_ = false;
            }
        }
        if (pending_acl_oled_rollback_ && !m_ao && !ao_sync) { out.rollback_acl_oled = true; pending_acl_oled_rollback_ = false; }
        if (pending_ssd_rollback_ && !m_ssd && !ssd_sync) { out.rollback_ssd = true; pending_ssd_rollback_ = false; }
    } else {
        auto rej = [&](PmodCardCmdScope dom, uint64_t crev, uint64_t erev, bool psync, bool more,
                       bool& prb, uint64_t& rrev, bool& rb_o, bool& rs_o) noexcept {
            if (crev <= erev && !psync) { if (!more) { prb = false; rb_o = true; } else { prb = true; rrev = erev; } }
            else if (crev > erev) { prb = false; if (!has_current_rev_queued(dom)) rs_o = true; }
        };
        if (scope_has_acl_oled(ent.scope)) rej(PmodCardCmdScope::acl_oled, acl_oled_rev_, ent.acl_oled_rev, ao_sync, m_ao, pending_acl_oled_rollback_, rejected_acl_oled_rev_, out.rollback_acl_oled, out.resync_acl_oled);
        if (scope_has_ssd(ent.scope)) rej(PmodCardCmdScope::ssd, ssd_rev_, ent.ssd_rev, ssd_sync, m_ssd, pending_ssd_rollback_, rejected_ssd_rev_, out.rollback_ssd, out.resync_ssd);
        out.request_resync = out.resync_acl_oled || out.resync_ssd;
    }
    out.should_rollback = out.rollback_acl_oled || out.rollback_ssd;
    if (out.should_rollback) out.restore_state = last_accepted_state_.value_or(fb);
    return out;
}
void PmodCardCommandTracker::reset() noexcept {
    queued_.clear(); last_accepted_state_.reset();
    pending_acl_oled_rollback_ = pending_ssd_rollback_ = false; rejected_acl_oled_rev_ = rejected_ssd_rev_ = 0u;
    if (acl_oled_rev_ == 0u) acl_oled_rev_ = 1u;
    if (ssd_rev_ == 0u) ssd_rev_ = 1u;
}
bool PmodCardCommandTracker::has_more_queued(PmodCardCmdScope d) const noexcept {
    for (const auto& q : queued_) if (d == PmodCardCmdScope::acl_oled ? scope_has_acl_oled(q.scope) : scope_has_ssd(q.scope)) return true;
    return false;
}
bool PmodCardCommandTracker::has_current_rev_queued(PmodCardCmdScope d) const noexcept {
    for (const auto& q : queued_)
        if (d == PmodCardCmdScope::acl_oled ? (scope_has_acl_oled(q.scope) && q.acl_oled_rev == acl_oled_rev_)
                                            : (scope_has_ssd(q.scope) && q.ssd_rev == ssd_rev_)) return true;
    return false;
}

// ============================================================================
// 5. OrbitCamera & BenchScene (Ultra-Fast Flat AABB Spatial Pick < 200 ns)
// ============================================================================
namespace {

struct PresetDef { Vec3 target; float yaw, pitch, dist, fov; };
constexpr std::array<PresetDef, 5> kPresets{{
    {{0, 2, 0}, 0, 90, 620, 14}, {{0, 3, 4}, 26, 35, 474, 27},
    {{-2, 3.5f, 44}, 8, 52, 135, 32}, {{-55, 5, 36}, -35, 44, 130, 32}, {{5, 7, -54}, 18, 34, 145, 34},
}};

struct Aabb {
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    void grow(const Aabb& o) noexcept {
        lo = {std::min(lo.x, o.lo.x), std::min(lo.y, o.lo.y), std::min(lo.z, o.lo.z)};
        hi = {std::max(hi.x, o.hi.x), std::max(hi.y, o.hi.y), std::max(hi.z, o.hi.z)};
    }
    static Aabb from_obb(const OBB& o) noexcept {
        const Vec3 ex{std::abs(o.axis_x.x)*o.half_extents.x + std::abs(o.axis_y.x)*o.half_extents.y + std::abs(o.axis_z.x)*o.half_extents.z,
                      std::abs(o.axis_x.y)*o.half_extents.x + std::abs(o.axis_y.y)*o.half_extents.y + std::abs(o.axis_z.y)*o.half_extents.z,
                      std::abs(o.axis_x.z)*o.half_extents.x + std::abs(o.axis_y.z)*o.half_extents.y + std::abs(o.axis_z.z)*o.half_extents.z};
        return {o.center - ex, o.center + ex};
    }
};

struct FastRay {
    Vec3 o, d, inv;
    bool nzx, nzy, nzz, all_nz;
    explicit FastRay(const Ray& r) noexcept
        : o(r.origin), d(r.dir)
        , nzx(std::abs(r.dir.x) > 1e-6f), nzy(std::abs(r.dir.y) > 1e-6f), nzz(std::abs(r.dir.z) > 1e-6f)
        , all_nz(nzx && nzy && nzz) {
        inv = {nzx ? 1.0f / d.x : 0.0f, nzy ? 1.0f / d.y : 0.0f, nzz ? 1.0f / d.z : 0.0f};
    }
    // Branchless fast slab test when all 3 ray dir components are nonzero.
    inline bool hit_fast(const Aabb& b, float max_t, float& out_t) const noexcept {
        const float tx1 = (b.lo.x - o.x) * inv.x, tx2 = (b.hi.x - o.x) * inv.x;
        float tmin = std::min(tx1, tx2), tmax = std::max(tx1, tx2);
        const float ty1 = (b.lo.y - o.y) * inv.y, ty2 = (b.hi.y - o.y) * inv.y;
        tmin = std::max(tmin, std::min(ty1, ty2)); tmax = std::min(tmax, std::max(ty1, ty2));
        const float tz1 = (b.lo.z - o.z) * inv.z, tz2 = (b.hi.z - o.z) * inv.z;
        tmin = std::max(tmin, std::min(tz1, tz2)); tmax = std::min(tmax, std::max(tz1, tz2));
        if (tmax < 0.0f || tmin > tmax) return false;
        const float t = tmin >= 0.0f ? tmin : tmax;
        if (t >= max_t) return false;
        out_t = t;
        return true;
    }
    inline bool hit_general(const Aabb& b, float max_t, float& out_t) const noexcept {
        float tmin = -1e30f, tmax = 1e30f;
        if (nzx) { const float a = (b.lo.x - o.x) * inv.x, c = (b.hi.x - o.x) * inv.x; tmin = std::max(tmin, std::min(a, c)); tmax = std::min(tmax, std::max(a, c)); }
        else if (o.x < b.lo.x || o.x > b.hi.x) return false;
        if (nzy) { const float a = (b.lo.y - o.y) * inv.y, c = (b.hi.y - o.y) * inv.y; tmin = std::max(tmin, std::min(a, c)); tmax = std::min(tmax, std::max(a, c)); }
        else if (o.y < b.lo.y || o.y > b.hi.y) return false;
        if (nzz) { const float a = (b.lo.z - o.z) * inv.z, c = (b.hi.z - o.z) * inv.z; tmin = std::max(tmin, std::min(a, c)); tmax = std::min(tmax, std::max(a, c)); }
        else if (o.z < b.lo.z || o.z > b.hi.z) return false;
        if (tmax < 0.0f || tmin > tmax) return false;
        const float t = tmin >= 0.0f ? tmin : tmax;
        if (t >= max_t) return false;
        out_t = t;
        return true;
    }
    inline bool hit(const Aabb& b, float max_t, float& out_t) const noexcept {
        return all_nz ? hit_fast(b, max_t, out_t) : hit_general(b, max_t, out_t);
    }
};

struct PickAccel {
    struct Entry { Aabb box; uint32_t id; uint8_t is_pmod_hdr; uint8_t is_aa; uint16_t obb_idx; };
    struct Bucket { Aabb bounds; uint16_t start{}, count{}; };
    Aabb env{};
    std::array<Bucket, 4> port_buckets{};
    std::array<Entry, 32> pins{};
    std::array<Bucket, 4> part_buckets{};
    std::vector<Entry> parts; // contiguous flat entries per quadrant
};

const PickAccel& cached_pick_accel() noexcept {
    static const PickAccel kAccel = []() {
        PickAccel a{};
        const auto& pin_specs = cached_pmod_pin_specs();
        for (std::size_t p = 0; p < 4u; ++p) {
            a.port_buckets[p].start = static_cast<uint16_t>(p * 8u);
            a.port_buckets[p].count = 8u;
            for (std::size_t k = 0; k < 8u; ++k) {
                const std::size_t idx = p * 8u + k;
                const Aabb box = Aabb::from_obb(pin_specs[idx].obb);
                a.pins[idx] = {box, pin_specs[idx].net_id, 0u, 1u, static_cast<uint16_t>(idx)};
                a.port_buckets[p].bounds.grow(box);
                a.env.grow(box);
            }
        }
        const auto& obbs = cached_board_obbs();
        std::array<std::vector<PickAccel::Entry>, 4> quads{};
        for (std::size_t i = 1u; i < kBoardParts.size(); ++i) {
            const Aabb box = Aabb::from_obb(obbs[i]);
            a.env.grow(box);
            const float ay = std::abs(std::remainder(kBoardParts[i].yaw_deg, 90.0f));
            const PickAccel::Entry e{box, kBoardParts[i].id, static_cast<uint8_t>(kBoardParts[i].kind == PartKind::PmodHeader2x6),
                                     static_cast<uint8_t>(ay < 1e-3f), static_cast<uint16_t>(i)};
            const int x0 = box.lo.x < 0.0f ? 0 : 1, x1 = box.hi.x >= 0.0f ? 1 : 0;
            const int z0 = box.lo.z < 0.0f ? 0 : 1, z1 = box.hi.z >= 0.0f ? 1 : 0;
            for (int qz = z0; qz <= z1; ++qz)
                for (int qx = x0; qx <= x1; ++qx) {
                    const int q = qz * 2 + qx;
                    quads[static_cast<std::size_t>(q)].push_back(e);
                    a.part_buckets[static_cast<std::size_t>(q)].bounds.grow(box);
                }
        }
        for (std::size_t q = 0; q < 4u; ++q) {
            a.part_buckets[q].start = static_cast<uint16_t>(a.parts.size());
            a.part_buckets[q].count = static_cast<uint16_t>(quads[q].size());
            a.parts.insert(a.parts.end(), quads[q].begin(), quads[q].end());
        }
        return a;
    }();
    return kAccel;
}

} // namespace

void OrbitCamera::preset_params(CameraPreset p, Vec3& tgt, float& yaw, float& pitch, float& dist, float& fov) noexcept {
    const auto i = static_cast<std::size_t>(p);
    const auto& d = kPresets[i < kPresets.size() ? i : 0u];
    tgt = d.target; yaw = d.yaw; pitch = d.pitch; dist = d.dist; fov = d.fov;
}

void OrbitCamera::apply_preset(CameraPreset p, bool instant) noexcept {
    Vec3 gt{}; float gy{}, gp{}, gd{}, gf{};
    preset_params(p, gt, gy, gp, gd, gf);
    yaw_vel_deg_s = pitch_vel_deg_s = 0.0f; cancel_zoom(); yaw_magnet_active = false;
    if (instant) { target = gt; yaw_deg = gy; pitch_deg = gp; distance_mm = gd; fov_deg = gf; transitioning = false; transition_elapsed = 0.0f; target_dirty = true; return; }
    start_target = target; start_yaw_deg = yaw_deg; start_pitch_deg = pitch_deg; start_distance_mm = distance_mm; start_fov_deg = fov_deg;
    goal_target = gt; goal_yaw_deg = yaw_deg + std::remainder(gy - yaw_deg, 360.0f); goal_pitch_deg = gp; goal_distance_mm = gd; goal_fov_deg = gf;
    transitioning = true; transition_elapsed = 0.0f;
}

void OrbitCamera::view_basis(float yaw_d, float pitch_d, Vec3& r, Vec3& u, Vec3& f) noexcept {
    const float yr = yaw_d * kDegToRad, pr = std::clamp(pitch_d, -kMaxPitchDeg, kMaxPitchDeg) * kDegToRad;
    const float cp = std::cos(pr), sp = std::sin(pr), cy = std::cos(yr), sy = std::sin(yr);
    f = {-cp * sy, -sp, -cp * cy}; r = {cy, 0, -sy}; u = normalized(cross(r, f));
}

Mat4 OrbitCamera::view_from_basis(const Vec3& eye, const Vec3& r, const Vec3& u, const Vec3& f) noexcept {
    Mat4 m = Mat4::identity();
    m.at(0, 0) = r.x; m.at(0, 1) = r.y; m.at(0, 2) = r.z; m.at(0, 3) = -dot(r, eye);
    m.at(1, 0) = u.x; m.at(1, 1) = u.y; m.at(1, 2) = u.z; m.at(1, 3) = -dot(u, eye);
    m.at(2, 0) = -f.x; m.at(2, 1) = -f.y; m.at(2, 2) = -f.z; m.at(2, 3) = dot(f, eye);
    return m;
}

void OrbitCamera::orbit(float dy, float dp, float dt) noexcept {
    transitioning = yaw_magnet_active = false;
    const float d = dy * (pitch_deg >= kYawMagnetMinPitchDeg ? 0.5f : 1.0f), sdt = std::max(dt, 1e-3f);
    yaw_deg += d; pitch_deg = std::clamp(pitch_deg + dp, kMinPitchDeg, kMaxPitchDeg);
    yaw_vel_deg_s = std::clamp(d / sdt, -480.f, 480.f); pitch_vel_deg_s = std::clamp(dp / sdt, -480.f, 480.f);
    target_dirty = true;
}

bool OrbitCamera::release_orbit() noexcept {
    if (pitch_deg < kYawMagnetMinPitchDeg) return false;
    const float g = std::round(yaw_deg / 90.0f) * 90.0f;
    if (std::abs(g - yaw_deg) >= kYawMagnetCaptureDeg) return false;
    yaw_vel_deg_s = 0.0f; yaw_magnet_active = true; yaw_magnet_elapsed = 0.0f;
    yaw_magnet_start_deg = yaw_deg; yaw_magnet_goal_deg = g; target_dirty = true;
    return true;
}

void OrbitCamera::pan(float dx, float dz) noexcept {
    transitioning = false;
    const Vec3 prev = target;
    const float yr = yaw_deg * kDegToRad, cy = std::cos(yr), sy = std::sin(yr);
    target += Vec3{cy, 0, -sy} * dx + Vec3{-sy, 0, -cy} * dz;
    target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
    target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
    if (length_sq(target - prev) > 1e-12f) target_dirty = true;
}

float OrbitCamera::mm_per_pixel(float vh) const noexcept {
    return 2.0f * distance_mm * std::tan(fov_deg * 0.5f * kDegToRad) / std::max(vh, 1.0f);
}

void OrbitCamera::pan_screen(float dx, float dy, float vh) noexcept {
    const float m = mm_per_pixel(vh), sp = std::max(std::sin(std::clamp(pitch_deg, 0.f, 90.f) * kDegToRad), 0.25f);
    pan(-dx * m, dy * m / sp);
}

void OrbitCamera::zoom(float steps, const Vec3* pivot, bool instant) noexcept {
    transitioning = false;
    zoom_goal_mm = std::clamp((zoom_tracking ? zoom_goal_mm : distance_mm) * std::pow(kZoomPerNotch, steps), kMinDistanceMm, kMaxDistanceMm);
    zoom_tracking = true; zoom_has_pivot = (pivot != nullptr);
    if (pivot) zoom_pivot = {std::clamp(pivot->x, -kPanLimitX, kPanLimitX), std::clamp(pivot->y, -20.f, 80.f), std::clamp(pivot->z, -kPanLimitZ, kPanLimitZ)};
    if (instant) { apply_zoom_distance(zoom_goal_mm); cancel_zoom(); }
}

Vec3 OrbitCamera::position() const noexcept {
    const float yr = yaw_deg * kDegToRad, pr = pitch_deg * kDegToRad, cp = std::cos(pr);
    return target + Vec3{cp * std::sin(yr) * distance_mm, std::sin(pr) * distance_mm, cp * std::cos(yr) * distance_mm};
}

void OrbitCamera::compute_matrices(float aspect, Mat4& view, Mat4& proj, Vec3& eye) const noexcept {
    const float sa = aspect > 1e-4f ? aspect : 1.0f;
    eye = position();
    Vec3 r{}, u{}, f{}; view_basis(yaw_deg, pitch_deg, r, u, f);
    view = view_from_basis(eye, r, u, f);
    if (ortho_mode) { const float hh = distance_mm * std::tan(fov_deg * 0.5f * kDegToRad); proj = Mat4::ortho(-hh * sa, hh * sa, -hh, hh, 5.f, 4500.f); }
    else proj = Mat4::perspective(fov_deg * kDegToRad, sa, 5.f, 4500.f);
}

FramingSolution OrbitCamera::solve_framing(
    const Vec3* pts, std::size_t n, float yaw, float pitch, float fov, bool ortho,
    const Rect& vp, const Rect& svp, float mf, const FramingInsets& ins) noexcept {
    FramingSolution out{};
    if (!pts || n == 0u || !(vp.w > 1.f) || !(vp.h > 1.f) || !(svp.w > 1.f) || !(svp.h > 1.f) || !std::isfinite(fov) || fov <= 1.f) return out;
    const float m = std::clamp(std::isfinite(mf) ? mf : 0.06f, 0.f, 0.3f);
    const float cx = svp.x + svp.w * 0.5f, cy = svp.y + svp.h * 0.5f;
    const float ll = svp.x + std::max(0.f, ins.left) + m * svp.w - cx, lr = svp.x + svp.w - std::max(0.f, ins.right) - m * svp.w - cx;
    const float lt = svp.y + std::max(0.f, ins.top) + m * svp.h - cy, lb = svp.y + svp.h - std::max(0.f, ins.bottom) - m * svp.h - cy;
    if (lr - ll < 8.f || lb - lt < 8.f) return out;
    Vec3 r{}, u{}, f{}; view_basis(yaw, pitch, r, u, f);
    const float ik = std::tan(fov * 0.5f * kDegToRad) / (vp.h * 0.5f), lK = ll * ik, rK = lr * ik, tK = lt * ik, bK = lb * ik, zs = ortho ? 0.f : 1.f;
    Vec3 lo = pts[0], hi = pts[0];
    float mxr = -1e30f, mxl = 1e30f, myt = -1e30f, myb = 1e30f, mz = 1e30f;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3& p = pts[i];
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        const float x = dot(p, r), y = dot(p, u), z = dot(p, f) * zs;
        mxr = std::max(mxr, x - rK * z); mxl = std::min(mxl, x - lK * z);
        myt = std::max(myt, y + tK * z); myb = std::min(myb, y + bK * z); mz = std::min(mz, z);
    }
    const float cf = dot((lo + hi) * 0.5f, f), zo = cf * zs;
    mxr += rK * zo; mxl += lK * zo; myt -= tK * zo; myb -= bK * zo; mz -= zo;
    const float dist = std::max({kMinDistanceMm, ortho ? kMinDistanceMm : (6.f - mz), (mxr - mxl) / (rK - lK), (myt - myb) / (bK - tK)});
    if (!std::isfinite(dist) || dist < kMinDistanceMm || dist > kMaxDistanceMm) return out;
    const Vec3 tgt = r * (0.5f * ((mxr - rK * dist) + (mxl - lK * dist))) + u * (0.5f * ((myt + tK * dist) + (myb + bK * dist))) + f * cf;
    if (!std::isfinite(tgt.x) || !std::isfinite(tgt.y) || !std::isfinite(tgt.z)) return out;
    return {tgt, dist, true};
}

bool OrbitCamera::frame_points(
    const Vec3* pts, std::size_t n, const Rect& vp, const Rect& svp, bool instant, float mf, const FramingInsets& ins) noexcept {
    const float y = transitioning ? goal_yaw_deg : yaw_deg, p = transitioning ? goal_pitch_deg : pitch_deg, fv = transitioning ? goal_fov_deg : fov_deg;
    const FramingSolution sol = solve_framing(pts, n, y, p, fv, ortho_mode, vp, svp, mf, ins);
    if (!sol.ok) return false;
    yaw_vel_deg_s = pitch_vel_deg_s = 0.0f; cancel_zoom(); yaw_magnet_active = false;
    if (instant) { target = sol.target; yaw_deg = y; pitch_deg = p; fov_deg = fv; distance_mm = sol.distance_mm; transitioning = false; transition_elapsed = 0.0f; target_dirty = true; return true; }
    start_target = target; start_yaw_deg = yaw_deg; start_pitch_deg = pitch_deg; start_distance_mm = distance_mm; start_fov_deg = fov_deg;
    goal_target = sol.target; goal_yaw_deg = y; goal_pitch_deg = p; goal_distance_mm = sol.distance_mm; goal_fov_deg = fv;
    transitioning = true; transition_elapsed = 0.0f;
    return true;
}

bool OrbitCamera::step(float dt_s) noexcept {
    const bool wd = target_dirty; target_dirty = false;
    if (dt_s <= 0.0f) return wd || is_animating();
    const float dt = std::min(dt_s, 0.25f);
    bool mv = wd;
    if (transitioning) {
        transition_elapsed += dt;
        const float raw = std::clamp(transition_elapsed / transition_duration, 0.f, 1.f), t = raw * raw * (3.f - 2.f * raw);
        target = lerp(start_target, goal_target, t);
        yaw_deg = start_yaw_deg + (goal_yaw_deg - start_yaw_deg) * t;
        pitch_deg = start_pitch_deg + (goal_pitch_deg - start_pitch_deg) * t;
        distance_mm = start_distance_mm + (goal_distance_mm - start_distance_mm) * t;
        fov_deg = start_fov_deg + (goal_fov_deg - start_fov_deg) * t;
        if (raw >= 1.f) transitioning = false;
        mv = true;
    }
    if (std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f) {
        yaw_deg += yaw_vel_deg_s * dt; pitch_deg = std::clamp(pitch_deg + pitch_vel_deg_s * dt, kMinPitchDeg, kMaxPitchDeg);
        const float damp = std::exp(-11.f * dt);
        yaw_vel_deg_s *= damp; pitch_vel_deg_s *= damp;
        if (std::abs(yaw_vel_deg_s) <= 0.05f) yaw_vel_deg_s = 0.0f;
        if (std::abs(pitch_vel_deg_s) <= 0.05f) pitch_vel_deg_s = 0.0f;
        mv = true;
    }
    if (yaw_magnet_active) {
        yaw_magnet_elapsed += dt;
        const float raw = std::clamp(yaw_magnet_elapsed / kYawMagnetDurationS, 0.f, 1.f), t = raw * raw * (3.f - 2.f * raw);
        yaw_deg = yaw_magnet_start_deg + (yaw_magnet_goal_deg - yaw_magnet_start_deg) * t;
        if (raw >= 1.f) { yaw_deg = yaw_magnet_goal_deg; yaw_magnet_active = false; }
        mv = true;
    }
    if (zoom_tracking) {
        const float k = 1.f - std::exp(-20.f * dt);
        float nxt = std::exp(std::lerp(std::log(std::max(distance_mm, 1.f)), std::log(std::max(zoom_goal_mm, 1.f)), k));
        const bool done = std::abs(std::log(nxt / zoom_goal_mm)) < 1e-3f;
        apply_zoom_distance(done ? zoom_goal_mm : nxt);
        if (done) { zoom_tracking = zoom_has_pivot = false; }
        mv = true;
    }
    return mv;
}

void OrbitCamera::apply_zoom_distance(float nd) noexcept {
    const float prev = distance_mm; distance_mm = nd;
    if (zoom_has_pivot && prev > 1e-3f) {
        target += (zoom_pivot - target) * (1.f - nd / prev);
        target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
        target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
        target_dirty = true;
    }
}

std::size_t collect_board_framing_points(const PmodCardsRenderState& cards, std::array<Vec3, kBoardFramingMaxPoints>& out) noexcept {
    std::size_t n = 0u;
    auto add = [&](const OBB& o) noexcept {
        for (int s = 0; s < 8 && n < out.size(); ++s)
            out[n++] = o.center + o.axis_x * ((s & 4) ? o.half_extents.x : -o.half_extents.x)
                                + o.axis_y * ((s & 2) ? o.half_extents.y : -o.half_extents.y)
                                + o.axis_z * ((s & 1) ? o.half_extents.z : -o.half_extents.z);
    };
    for (const auto& o : cached_board_obbs()) add(o);
    if (const auto tf = pmod_oled_card_transform(cards.oled_port)) add(tf->obb);
    if (const auto tf = pmod_acl_card_transform(cards.acl_port, cards.acl_pitch_deg, cards.acl_roll_deg)) add(tf->obb);
    if (const auto tf = pmod_ssd_card_transform(cards.ssd_port)) add(tf->obb);
    return n;
}

BenchScene::BenchScene() noexcept {
    for (auto& s : switch_springs_) s = {2.1f, 0.0f};
    for (auto& b : button_springs_) b = {0.0f, 0.0f};
    power_spring_ = {kPowerSliderOnMm, 0.0f};
}

void BenchScene::set_hovered(std::optional<PickHit> h) noexcept { if (!same_hit(hovered_, h)) { hovered_ = h; dirty_ = true; } }
void BenchScene::set_selected(std::optional<PickHit> h) noexcept { if (!same_hit(selected_, h)) { selected_ = h; dirty_ = true; } }

bool BenchScene::frame_board_to_viewport(const Rect& svp, const Rect& vp, const PmodCardsRenderState& cards, bool instant, const FramingInsets& ins, float mf) noexcept {
    std::array<Vec3, kBoardFramingMaxPoints> pts{};
    const bool ok = camera_.frame_points(pts.data(), collect_board_framing_points(cards, pts), vp, svp, instant, mf, ins);
    if (ok) dirty_ = true;
    return ok;
}

Ray BenchScene::make_pick_ray(float mx, float my, const Rect& vp, const std::optional<Rect>& svp) const noexcept {
    float ncx = 0.f, ncy = 0.f;
    if (svp && svp->w > 1e-4f && svp->h > 1e-4f) {
        const float cx = ((svp->x + 0.5f * svp->w - vp.x) / vp.w) * 2.f - 1.f;
        const float cy = 1.f - ((svp->y + 0.5f * svp->h - vp.y) / vp.h) * 2.f;
        if (std::abs(cx) >= 1e-4f || std::abs(cy) >= 1e-4f) { ncx = cx; ncy = cy; }
    }
    const float nx = 2.f * (mx - vp.x) / vp.w - 1.f - ncx, ny = 1.f - 2.f * (my - vp.y) / vp.h - ncy;
    const float aspect = vp.w / vp.h, th = std::tan(camera_.fov_deg * 0.5f * kDegToRad);
    Vec3 r{}, u{}, f{}; OrbitCamera::view_basis(camera_.yaw_deg, camera_.pitch_deg, r, u, f);
    const Vec3 eye = camera_.position();
    if (camera_.ortho_mode) { const float hh = camera_.distance_mm * th; return {eye + f * 5.f + r * (nx * hh * aspect) + u * (ny * hh), f}; }
    const Vec3 rv = f + r * (nx * th * aspect) + u * (ny * th);
    return {eye + rv * 5.f, normalized(rv)};
}

std::optional<PickHit> BenchScene::pick_ray(const Ray& ray, const PmodCardsRenderState& cards) const noexcept {
    const PickAccel& acc = cached_pick_accel();
    const FastRay fr(ray);
    std::optional<PickHit> best_board;
    float dummy_t = 0.0f;
    if (fr.hit(acc.env, 1e30f, dummy_t)) {
        // 1. Pmod pins (4 port AABBs -> at most 1 port's 8 pins tested)
        float pin_t = 1e30f; uint32_t pin_id = 0u; bool has_pin = false;
        for (const auto& pb : acc.port_buckets) {
            float bt = 0.0f;
            if (!fr.hit(pb.bounds, pin_t, bt)) continue;
            for (uint16_t k = 0; k < pb.count; ++k) {
                const auto& e = acc.pins[pb.start + k];
                float t = 0.0f;
                if (fr.hit(e.box, pin_t, t)) { pin_t = t; pin_id = e.id; has_pin = true; }
            }
        }
        // 2. Board parts (4 quadrant AABBs -> branchless slab test + best_t pruning)
        float part_t = 1e30f; uint32_t part_id = 0u; bool has_part = false, part_is_pmod = false;
        const auto& obbs = cached_board_obbs();
        for (const auto& qb : acc.part_buckets) {
            float bt = 0.0f;
            if (!fr.hit(qb.bounds, part_t, bt)) continue;
            const auto* p = acc.parts.data() + qb.start;
            for (uint16_t k = 0; k < qb.count; ++k) {
                float t = 0.0f;
                if (!fr.hit(p[k].box, part_t, t)) continue;
                if (!p[k].is_aa) {
                    const auto ot = intersect_ray_obb(ray, obbs[p[k].obb_idx]);
                    if (!ot || *ot >= part_t) continue;
                    t = *ot;
                }
                part_t = t; part_id = p[k].id; part_is_pmod = p[k].is_pmod_hdr != 0u; has_part = true;
            }
        }
        if (has_pin && (!has_part || part_is_pmod || pin_t <= part_t))
            best_board = PickHit{PickHit::Kind::PmodPin, pin_id, pin_t, ray.origin + ray.dir * pin_t};
        else if (has_part)
            best_board = PickHit{PickHit::Kind::Part, part_id, part_t, ray.origin + ray.dir * part_t};
    }
    if (cards.oled_port >= 0 || cards.acl_port >= 0 || cards.ssd_port >= 0) {
        PmodCardHit ch{};
        if (pick_pmod_cards(ray.origin, ray.dir, cards.oled_port, cards.acl_port, cards.acl_pitch_deg, cards.acl_roll_deg, ch, cards.ssd_port) &&
            (!best_board || ch.t_hit <= best_board->distance)) {
            return PickHit{PickHit::Kind::PmodCard, ch.part_id, ch.t_hit, ch.world_pos, ch.part_id, static_cast<int>(ch.port)};
        }
    }
    return best_board;
}

std::optional<PickHit> BenchScene::pick(float mx, float my, const Rect& vp, std::optional<Rect> svp, const PmodCardsRenderState* co) const noexcept {
    if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mx, my)) return std::nullopt;
    return pick_ray(make_pick_ray(mx, my, vp, svp), co ? *co : last_input_.pmod_cards);
}

std::optional<Vec3> BenchScene::cursor_pivot(float mx, float my, const Rect& vp, std::optional<Rect> svp) const noexcept {
    if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mx, my)) return std::nullopt;
    const Ray ray = make_pick_ray(mx, my, vp, svp);
    if (const auto hit = pick_ray(ray, last_input_.pmod_cards)) return hit->hit_mm;
    if (std::abs(ray.dir.y) < 1e-5f) return std::nullopt;
    const float t = (kBy - ray.origin.y) / ray.dir.y;
    return t > 0.0f ? std::optional<Vec3>(ray.origin + ray.dir * t) : std::nullopt;
}

SceneFrame BenchScene::step(const SceneInput& in, const Rect& vp, float dt_s, bool ext_dirty, std::optional<Rect> svp) {
    SceneFrame fr{};
    const bool cm = camera_.step(dt_s);
    camera_.compute_matrices(vp.h > 1e-4f ? vp.w / vp.h : 1.0f, fr.view, fr.proj, fr.camera_pos);
    fr.proj = apply_safe_viewport_offset(fr.proj, vp, svp);
    fr.view_proj = fr.proj * fr.view;
    fr.inv_view_proj = Mat4::inverse(fr.view_proj);
    fr.ortho_mode = camera_.ortho_mode; fr.hovered = hovered_; fr.selected = selected_;
    fr.camera_yaw_deg = camera_.yaw_deg; fr.camera_pitch_deg = camera_.pitch_deg;

    bool sm = false;
    fr.dynamic_parts.reserve(18u);
    for (const auto& p : kBoardParts) {
        if (p.kind == PartKind::SlideSwitch && p.interactive && p.bit_index >= 0 && p.bit_index < 8) {
            const auto bit = static_cast<unsigned>(p.bit_index);
            const float tgt = ((in.switches_val >> bit) & 1u) ? -2.1f : 2.1f;
            switch_springs_[bit].step(tgt, dt_s, 46.0f); sm |= !switch_springs_[bit].settled(tgt);
            fr.dynamic_parts.push_back({p.id, Mat4::translate({p.center_mm.x, kBy + 3.45f, p.center_mm.z + switch_springs_[bit].pos})});
        }
    }
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const float tgt = in.board_power_on ? kPowerSliderOnMm : kPowerSliderOffMm;
        power_spring_.step(tgt, dt_s, 46.0f); sm |= !power_spring_.settled(tgt);
        fr.dynamic_parts.push_back({pwr->id, Mat4::translate({pwr->center_mm.x + power_spring_.pos, kBy + 3.55f, pwr->center_mm.z})});
    }
    for (const auto& p : kBoardParts) {
        if (p.kind == PartKind::TactButton && p.bit_index >= 0 && static_cast<std::size_t>(p.bit_index) < button_springs_.size()) {
            const auto bit = static_cast<unsigned>(p.bit_index);
            const float tgt = ((in.buttons_val >> bit) & 1u) ? 0.75f : 0.0f;
            button_springs_[bit].step(tgt, dt_s, 48.0f); sm |= !button_springs_[bit].settled(tgt);
            fr.dynamic_parts.push_back({p.id, Mat4::translate({p.center_mm.x, kBy + 2.95f - button_springs_[bit].pos, p.center_mm.z})});
        }
    }

    struct Pal { uint8_t r1, g1, b1, r0, g0, b0; };
    static constexpr std::array<Pal, 5> kPal{{
        {45, 255, 95, 18, 45, 24}, {45, 255, 85, 20, 40, 24}, {50, 175, 255, 20, 35, 52}, {45, 255, 95, 18, 45, 24}, {255, 190, 40, 48, 36, 14}}};
    const bool lfault = (in.fault_mask_64 & (1ULL << 18u)) != 0u;
    const std::array<bool, 4> st_on{in.power_good, in.done_led, in.eth_link, in.eth_act};
    for (unsigned ch = 0u; ch < 12u; ++ch) {
        const auto& pal = kPal[ch < 8u ? 0u : ch - 7u];
        const bool u = ch < 8u;
        const bool ix = (in.has_visual_state && ((in.led_x_mask >> ch) & 1u)) || (u && ((in.leds_x >> ch) & 1u));
        const bool iz = (in.has_visual_state && ((in.led_z_mask >> ch) & 1u)) || (u && ((in.leds_z >> ch) & 1u));
        const bool fl = (in.has_visual_state && ((in.led_fault_mask >> ch) & 1u)) || (u && lfault);
        const float duty = in.has_visual_state ? std::clamp(in.led_duty[ch], 0.f, 1.f)
                                               : ((u ? (((in.leds_val >> ch) & 1u) != 0u) : st_on[ch - 8u]) ? 1.f : 0.f);
        if (ix) fr.leds[ch] = {255u, 185u, 30u, 0.75f, true, false, fl};
        else if (iz) fr.leds[ch] = {90u, 175u, 255u, 0.50f, false, true, fl};
        else if (duty > 1e-4f) fr.leds[ch] = {pal.r1, pal.g1, pal.b1, duty, false, false, fl};
        else fr.leds[ch] = {pal.r0, pal.g0, pal.b0, 0.0f, false, false, fl};
    }

    fr.has_pmod_visual = in.has_pmod_visual; fr.show_pin_overlays = in.show_pin_overlays;
    fr.pmod_pins = in.pmod_pins; fr.probed_pmod_mask = in.probed_pmod_mask; fr.pmod_cards = in.pmod_cards;
    if (in.cross_highlight_net) {
        const uint32_t net = *in.cross_highlight_net;
        if (net >= ipc::kPmodBaseNetId && net < ipc::kPmodBaseNetId + ipc::kPmodPinCount) fr.cross_highlight_pmod_index = static_cast<uint8_t>(net - ipc::kPmodBaseNetId);
        else {
            auto sr = [&](uint16_t a, uint16_t b) noexcept { fr.cross_highlight_part_min = a; fr.cross_highlight_part_max = b; };
            if (net == 16u) sr(1u, 8u); else if (net == 18u) sr(9u, 16u); else if (net == 17u) sr(18u, 22u);
            else if (net == 0u) sr(50u, 50u); else if (net >= 21u && net <= 25u) sr(29u, 29u); else if (net == 10u || net == 11u || net == 26u) sr(30u, 30u);
        }
    }
    if (in.cross_highlight_part_min && in.cross_highlight_part_max && *in.cross_highlight_part_min <= *in.cross_highlight_part_max && *in.cross_highlight_part_max < 0xFFFFu) {
        fr.cross_highlight_part_min = static_cast<uint16_t>(*in.cross_highlight_part_min);
        fr.cross_highlight_part_max = static_cast<uint16_t>(*in.cross_highlight_part_max);
    }
    const bool changed = !(in == last_input_);
    last_input_ = in; springs_moving_ = sm;
    fr.needs_redraw = ext_dirty || dirty_ || cm || sm || changed;
    dirty_ = false;
    return fr;
}

Mat4 BenchScene::apply_safe_viewport_offset(const Mat4& proj, const Rect& vp, const std::optional<Rect>& svp) noexcept {
    if (!svp || vp.w <= 1e-4f || vp.h <= 1e-4f || svp->w <= 1e-4f || svp->h <= 1e-4f) return proj;
    const float cx = ((svp->x + 0.5f * svp->w - vp.x) / vp.w) * 2.f - 1.f, cy = 1.f - ((svp->y + 0.5f * svp->h - vp.y) / vp.h) * 2.f;
    return (std::abs(cx) < 1e-4f && std::abs(cy) < 1e-4f) ? proj : (Mat4::translate({cx, cy, 0.0f}) * proj);
}

bool BenchScene::same_hit(const std::optional<PickHit>& a, const std::optional<PickHit>& b) noexcept {
    return a.has_value() == b.has_value() && (!a || (a->kind == b->kind && a->id == b->id && a->card_part_id == b->card_part_id && a->card_port == b->card_port));
}

} // namespace vzlab::bench::d3d
