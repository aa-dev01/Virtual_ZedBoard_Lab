#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/meshgen.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint16_t kPmodCardPartIdOled = 100u;
inline constexpr uint16_t kPmodCardPartIdAcl = 101u;

struct PmodCardMount {
    uint8_t port{0u};             // 0=JA, 1=JB, 2=JC, 3=JD
    uint32_t header_part_id{28u}; // kBoardParts IDs 28..31
    Vec3 origin_mm{};             // Mating face center (y = 4.35 mm)
    Vec3 outward_dir{0.0f, 0.0f, 1.0f};
    float yaw_deg{0.0f};
};

struct PmodCardTransform {
    std::array<float, 16> model_matrix{}; // Column-major 4x4
    Mat4 model{Mat4::identity()};
    OBB obb{};
    PmodCardMount mount{};
};

struct PmodCardMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    DrawRange body{};
    DrawRange glass{};
};

struct PmodCardHit {
    uint16_t part_id{0u};
    uint8_t port{0u};
    float t_hit{0.0f};
    Vec3 world_pos{};
};

inline std::optional<PmodCardMount> pmod_card_mount(int port) noexcept {
    if (port < 0 || port > 3) {
        return std::nullopt;
    }
    const uint32_t hdr_id = 28u + static_cast<uint32_t>(port);
    const PartSpec* hdr = find_part_by_id(hdr_id);
    if (hdr == nullptr) {
        return std::nullopt;
    }

    // Matches append_pmod_header() in meshgen.hpp:
    // Female receptacle black shroud sits at local center (0, 2.75, 3.65) with size (16.2, 5.5, 7.2),
    // so the outward mating face is at local z = +7.25 mm and y = kBoardThicknessMm + 2.75 = 4.35 mm.
    constexpr float kReceptacleFaceZ = 7.25f;
    constexpr float kReceptacleCenterY = kBoardThicknessMm + 2.75f; // 4.35 mm

    const float rad = hdr->yaw_deg * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const Vec3 outward{s, 0.0f, c}; // +Z for JA/JB (yaw=0), -X for JC/JD (yaw=-90)
    const Vec3 origin{
        hdr->center_mm.x + outward.x * kReceptacleFaceZ,
        kReceptacleCenterY,
        hdr->center_mm.z + outward.z * kReceptacleFaceZ,
    };

    return PmodCardMount{
        static_cast<uint8_t>(port),
        hdr_id,
        origin,
        outward,
        hdr->yaw_deg,
    };
}

namespace detail_pmod_card_geom {

inline constexpr Vec3 kOledLocalObbCenter{0.0f, 0.25f, 11.25f};
inline constexpr Vec3 kOledLocalObbSize{35.0f, 5.8f, 22.5f};

// Tight dual card-local picking OBBs for Pmod OLED so the narrower 15.24 mm right-angle
// connector collar (z = 0..2.5) does not create phantom empty-space hits beside it.
inline constexpr Vec3 kOledConnectorObbCenter{0.0f, 0.0f, 1.25f};
inline constexpr Vec3 kOledConnectorObbSize{15.24f, 5.0f, 2.5f};
inline constexpr Vec3 kOledBodyObbCenter{0.0f, 0.25f, 12.5f};
inline constexpr Vec3 kOledBodyObbSize{35.0f, 5.8f, 20.0f};

inline constexpr Vec3 kAclLocalObbCenter{0.0f, 0.0f, 11.25f};
inline constexpr Vec3 kAclLocalObbSize{24.0f, 5.4f, 22.5f};

inline OBB make_local_obb(
    const Mat4& model,
    const Vec3& local_center,
    const Vec3& local_size) noexcept {
    OBB obb{};
    obb.center = model.transform_point(local_center);
    obb.half_extents = local_size * 0.5f;
    obb.axis_x = normalized(model.transform_dir({1.0f, 0.0f, 0.0f}));
    obb.axis_y = normalized(model.transform_dir({0.0f, 1.0f, 0.0f}));
    obb.axis_z = normalized(model.transform_dir({0.0f, 0.0f, 1.0f}));
    return obb;
}

inline PmodCardTransform build_card_transform(
    const PmodCardMount& mount,
    const Mat4& local_tilt,
    const Vec3& local_center,
    const Vec3& local_size) noexcept {
    const Mat4 base = Mat4::translate(mount.origin_mm) * Mat4::rotate_y(mount.yaw_deg * kDegToRad);
    const Mat4 model = base * local_tilt;

    PmodCardTransform tf{};
    tf.model = model;
    tf.model_matrix = model.m;
    tf.obb = make_local_obb(model, local_center, local_size);
    tf.mount = mount;
    return tf;
}

inline void append_right_angle_male_header(
    detail::MeshBuilder& b,
    uint32_t part_id) {
    const Vec3 plastic{0.09f, 0.10f, 0.12f};
    const Vec3 gold{0.93f, 0.76f, 0.28f};

    // Black 2x6 male pin header insulating collar flush against the female receptacle face (z = 0..2.5)
    b.append_chamfered_box({0.0f, 0.0f, 1.25f}, {15.24f, 5.0f, 2.5f}, 0.16f, 0.0f,
                           plastic, 0.48f, 0.03f, part_id);

    // 2x6 gleaming gold right-angle male header pins plugging into the socket (z = -1.6..+4.2)
    for (int row = 0; row < 2; ++row) {
        const float py = (row == 0) ? 1.27f : -1.27f;
        for (int col = 0; col < 6; ++col) {
            const float px = (static_cast<float>(col) - 2.5f) * 2.54f;
            // Mating pin shaft into female socket & through collar to card PCB
            b.append_box({px, py, 1.3f}, {0.64f, 0.64f, 5.8f}, 0.0f, gold, 0.19f, 0.94f, part_id);
            // Vertical solder tail into Pmod PCB at z = +4.1 mm
            if (row == 0) {
                b.append_box({px, 0.64f, 4.1f}, {0.64f, 1.50f, 0.64f}, 0.0f, gold, 0.19f, 0.94f, part_id);
            } else {
                b.append_box({px, -0.64f, 4.1f}, {0.64f, 1.50f, 0.64f}, 0.0f, gold, 0.19f, 0.94f, part_id);
            }
        }
    }
}

} // namespace detail_pmod_card_geom

inline std::optional<PmodCardTransform> pmod_oled_card_transform(int oled_port) noexcept {
    const auto mount = pmod_card_mount(oled_port);
    if (!mount) {
        return std::nullopt;
    }
    return detail_pmod_card_geom::build_card_transform(
        *mount,
        Mat4::identity(),
        detail_pmod_card_geom::kOledLocalObbCenter,
        detail_pmod_card_geom::kOledLocalObbSize);
}

inline std::optional<PmodCardTransform> pmod_acl_card_transform(
    int acl_port,
    float pitch_deg,
    float roll_deg) noexcept {
    const auto mount = pmod_card_mount(acl_port);
    if (!mount) {
        return std::nullopt;
    }
    const float safe_p = std::isfinite(pitch_deg) ? std::clamp(pitch_deg, -85.0f, 85.0f) : 0.0f;
    const float safe_r = std::isfinite(roll_deg) ? std::clamp(roll_deg, -85.0f, 85.0f) : 0.0f;
    // Pivot smoothly around the header mating hinge at local origin (0, 0, 0)
    const Mat4 tilt = Mat4::rotate_x(safe_p * kDegToRad) * Mat4::rotate_z(safe_r * kDegToRad);
    return detail_pmod_card_geom::build_card_transform(
        *mount,
        tilt,
        detail_pmod_card_geom::kAclLocalObbCenter,
        detail_pmod_card_geom::kAclLocalObbSize);
}

inline PmodCardMesh generate_pmod_oled_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2400u);
    tmp.indices.reserve(5000u);
    detail::MeshBuilder b{tmp};

    constexpr uint32_t kPid = kPmodCardPartIdOled;
    const Vec3 pcb_col{0.07f, 0.10f, 0.14f};       // Digilent matte dark-charcoal Pmod PCB
    const Vec3 fr4_edge{0.18f, 0.22f, 0.18f};
    const Vec3 gold{0.93f, 0.76f, 0.28f};
    const Vec3 hole_inner{0.03f, 0.035f, 0.045f};
    const Vec3 bezel_blk{0.055f, 0.062f, 0.078f};
    const Vec3 smoked_glass{0.03f, 0.038f, 0.052f};
    const Vec3 kapton{0.78f, 0.36f, 0.08f};

    // 1. Body range (draw mode 2: dark PCB, gold 2x6 right-angle pins, mounting eyelets, SSD1306 bezel)
    const uint32_t body_offset = static_cast<uint32_t>(tmp.indices.size());
    detail_pmod_card_geom::append_right_angle_male_header(b, kPid);

    // Pmod OLED PCB slab (35.0 x 1.6 x 20.0 mm, z = 2.5..22.5, y = -0.8..+0.8)
    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {35.0f, 1.6f, 20.0f}, 0.18f, 0.0f,
                           pcb_col, 0.38f, 0.04f, kPid);
    // Subtle FR-4 edge highlight along outer perimeter
    b.append_box({0.0f, 0.0f, 22.48f}, {34.2f, 0.75f, 0.08f}, 0.0f, fr4_edge, 0.58f, 0.02f, kPid);

    // 2 ENIG gold mounting eyelets at outward corners
    for (float sx : {-14.6f, 14.6f}) {
        b.append_hollow_cylinder_y(
            {sx, 0.0f, 19.6f}, 2.1f, 1.15f, 1.68f, 12u,
            gold, hole_inner, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    }

    // Decoupling capacitors near header edge
    b.append_smd_cap({-11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({-8.5f, 1.05f, 5.2f}, 1.8f, 0.50f, 1.0f, 0.0f, kPid, true);

    // SSD1306 OLED carrier bezel + rimless smoked glass frame (centered at z = 13.5)
    b.append_chamfered_box({0.0f, 1.55f, 13.5f}, {29.4f, 1.50f, 11.4f}, 0.20f, 0.0f,
                           bezel_blk, 0.44f, 0.04f, kPid);
    b.append_chamfered_box({0.0f, 2.50f, 13.5f}, {27.6f, 0.62f, 9.8f}, 0.14f, 0.0f,
                           smoked_glass, 0.10f, 0.06f, kPid);

    // Kapton flex ribbon tab tucking under the left edge of the OLED module
    b.append_box({-14.5f, 1.60f, 13.5f}, {1.6f, 0.30f, 6.8f}, 0.0f, kapton, 0.32f, 0.12f, kPid);

    const uint32_t body_count = static_cast<uint32_t>(tmp.indices.size()) - body_offset;

    // 2. Glass range (draw mode 3: active 24.4 x 7.6 mm OLED quad with upright [0..1] UVs)
    const uint32_t glass_offset = static_cast<uint32_t>(tmp.indices.size());
    constexpr float kGlassY = 2.86f;
    constexpr float kHalfW = 12.2f; // 24.4 mm wide
    constexpr float kHalfD = 3.8f;  // 7.6 mm tall
    constexpr float kCenterZ = 13.5f;
    b.append_quad(
        {-kHalfW, kGlassY, kCenterZ - kHalfD},
        {-kHalfW, kGlassY, kCenterZ + kHalfD},
        {kHalfW, kGlassY, kCenterZ + kHalfD},
        {kHalfW, kGlassY, kCenterZ - kHalfD},
        {0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f},
        {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, kPid);
    const uint32_t glass_count = static_cast<uint32_t>(tmp.indices.size()) - glass_offset;

    PmodCardMesh out{};
    out.vertices = std::move(tmp.vertices);
    out.indices = std::move(tmp.indices);
    out.body = DrawRange{SubmeshKind::StaticParts, body_offset, body_count, kPid};
    out.glass = DrawRange{SubmeshKind::OledGlass, glass_offset, glass_count, kPid};
    return out;
}

inline PmodCardMesh generate_pmod_acl_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2000u);
    tmp.indices.reserve(4500u);
    detail::MeshBuilder b{tmp};

    constexpr uint32_t kPid = kPmodCardPartIdAcl;
    const Vec3 pcb_col{0.08f, 0.11f, 0.15f};      // Digilent matte dark-slate Pmod PCB
    const Vec3 ic_col{0.11f, 0.12f, 0.14f};       // ADXL345 QFN-14 silicon mold
    const Vec3 pin1_dot{0.78f, 0.80f, 0.84f};
    const Vec3 silver{0.82f, 0.84f, 0.87f};
    const Vec3 gold{0.93f, 0.76f, 0.28f};
    const Vec3 silk_white{0.88f, 0.90f, 0.92f};
    const Vec3 axis_x_col{0.90f, 0.30f, 0.25f};
    const Vec3 axis_y_col{0.26f, 0.82f, 0.42f};
    const Vec3 hole_inner{0.03f, 0.035f, 0.045f};

    const uint32_t body_offset = static_cast<uint32_t>(tmp.indices.size());
    detail_pmod_card_geom::append_right_angle_male_header(b, kPid);

    // Pmod ACL PCB slab (24.0 x 1.6 x 20.0 mm, z = 2.5..22.5, y = -0.8..+0.8)
    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {24.0f, 1.6f, 20.0f}, 0.18f, 0.0f,
                           pcb_col, 0.36f, 0.04f, kPid);

    // 2 corner ENIG mounting eyelets
    for (float sx : {-9.2f, 9.2f}) {
        b.append_hollow_cylinder_y(
            {sx, 0.0f, 19.6f}, 1.85f, 1.0f, 1.68f, 12u,
            gold, hole_inner, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    }

    // ADXL345 LGA/QFN-14 package centered at (0, 1.28, 12.5)
    b.append_chamfered_box({0.0f, 1.28f, 12.5f}, {5.2f, 0.96f, 3.4f}, 0.14f, 0.0f,
                           ic_col, 0.42f, 0.04f, kPid);
    // Pin-1 circular corner dot
    b.append_cylinder_y({-1.85f, 1.78f, 11.45f}, 0.32f, 0.08f, 8u, 0.0f,
                        pin1_dot, 0.45f, 0.05f, kPid);

    // Fine silver perimeter QFN pads around ADXL345 (5 on +/-X sides, 2 on +/-Z sides)
    for (int i = 0; i < 5; ++i) {
        const float px = -1.6f + static_cast<float>(i) * 0.80f;
        for (float sz : {-1.82f, 1.82f}) {
            b.append_box({px, 0.88f, 12.5f + sz}, {0.36f, 0.22f, 0.38f}, 0.0f, silver, 0.22f, 0.92f, kPid);
        }
    }
    for (int i = 0; i < 2; ++i) {
        const float pz = 12.5f + (i == 0 ? -0.55f : 0.55f);
        for (float sx : {-2.72f, 2.72f}) {
            b.append_box({sx, 0.88f, pz}, {0.38f, 0.22f, 0.36f}, 0.0f, silver, 0.22f, 0.92f, kPid);
        }
    }

    // Decoupling capacitors & pull-up resistors beside ADXL345
    b.append_smd_cap({-6.2f, 1.12f, 11.2f}, 2.0f, 0.64f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({-6.2f, 1.12f, 13.8f}, 2.0f, 0.64f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({6.2f, 1.06f, 11.2f}, 1.8f, 0.52f, 1.0f, 0.0f, kPid, true);
    b.append_smd_cap({6.2f, 1.06f, 13.8f}, 1.8f, 0.52f, 1.0f, 0.0f, kPid, true);

    // Tactile orientation axis pad on top PCB surface (+X arrow in red, +Z/+Y arrow in green, center bullseye)
    b.append_cylinder_y({0.0f, 0.84f, 17.8f}, 0.60f, 0.10f, 10u, 0.0f, silk_white, 0.50f, 0.04f, kPid);
    b.append_box({2.3f, 0.84f, 17.8f}, {4.0f, 0.10f, 0.45f}, 0.0f, axis_x_col, 0.40f, 0.06f, kPid);
    b.append_box({4.3f, 0.84f, 17.8f}, {0.9f, 0.12f, 1.10f}, 0.0f, axis_x_col, 0.40f, 0.06f, kPid);
    b.append_box({0.0f, 0.84f, 19.8f}, {0.45f, 0.10f, 3.4f}, 0.0f, axis_y_col, 0.40f, 0.06f, kPid);
    b.append_box({0.0f, 0.84f, 21.5f}, {1.10f, 0.12f, 0.9f}, 0.0f, axis_y_col, 0.40f, 0.06f, kPid);

    const uint32_t body_count = static_cast<uint32_t>(tmp.indices.size()) - body_offset;

    PmodCardMesh out{};
    out.vertices = std::move(tmp.vertices);
    out.indices = std::move(tmp.indices);
    out.body = DrawRange{SubmeshKind::StaticParts, body_offset, body_count, kPid};
    out.glass = DrawRange{SubmeshKind::OledGlass, 0u, 0u, kPid};
    return out;
}

inline bool pick_pmod_cards(
    const Vec3& ray_origin,
    const Vec3& ray_dir,
    int oled_port,
    int acl_port,
    float acl_pitch_deg,
    float acl_roll_deg,
    PmodCardHit& out_hit) noexcept {
    if (!std::isfinite(ray_origin.x) || !std::isfinite(ray_origin.y) || !std::isfinite(ray_origin.z) ||
        !std::isfinite(ray_dir.x) || !std::isfinite(ray_dir.y) || !std::isfinite(ray_dir.z)) {
        return false;
    }
    const Vec3 dir_n = normalized(ray_dir);
    if (!std::isfinite(dir_n.x) || !std::isfinite(dir_n.y) || !std::isfinite(dir_n.z) ||
        !(length_sq(dir_n) >= 1e-8f)) {
        return false;
    }
    const Ray ray{ray_origin, dir_n};

    bool found = false;
    PmodCardHit best{};

    if (const auto oled_tf = pmod_oled_card_transform(oled_port)) {
        const std::array<OBB, 2> oled_obbs{
            detail_pmod_card_geom::make_local_obb(
                oled_tf->model,
                detail_pmod_card_geom::kOledConnectorObbCenter,
                detail_pmod_card_geom::kOledConnectorObbSize),
            detail_pmod_card_geom::make_local_obb(
                oled_tf->model,
                detail_pmod_card_geom::kOledBodyObbCenter,
                detail_pmod_card_geom::kOledBodyObbSize),
        };
        for (const OBB& sub_obb : oled_obbs) {
            if (const auto t = intersect_ray_obb(ray, sub_obb)) {
                if (!found || *t < best.t_hit) {
                    best = PmodCardHit{
                        kPmodCardPartIdOled,
                        oled_tf->mount.port,
                        *t,
                        ray.origin + ray.dir * (*t),
                    };
                    found = true;
                }
            }
        }
    }

    if (const auto acl_tf = pmod_acl_card_transform(acl_port, acl_pitch_deg, acl_roll_deg)) {
        if (const auto t = intersect_ray_obb(ray, acl_tf->obb)) {
            if (!found || *t < best.t_hit) {
                best = PmodCardHit{
                    kPmodCardPartIdAcl,
                    acl_tf->mount.port,
                    *t,
                    ray.origin + ray.dir * (*t),
                };
                found = true;
            }
        }
    }

    if (found) {
        out_hit = best;
    }
    return found;
}

inline void apply_acl_drag_delta(
    float dx_px,
    float dy_px,
    float& pitch_deg,
    float& roll_deg,
    float sensitivity_deg_per_px = 0.45f) noexcept {
    if (!std::isfinite(dx_px) || !std::isfinite(dy_px) || !std::isfinite(sensitivity_deg_per_px)) {
        return;
    }
    if (!std::isfinite(pitch_deg)) {
        pitch_deg = 0.0f;
    }
    if (!std::isfinite(roll_deg)) {
        roll_deg = 0.0f;
    }
    pitch_deg = std::clamp(pitch_deg - dy_px * sensitivity_deg_per_px, -85.0f, 85.0f);
    roll_deg = std::clamp(roll_deg + dx_px * sensitivity_deg_per_px, -85.0f, 85.0f);
}

struct PmodCardTrackedState {
    int oled_port{-1};
    int acl_port{-1};
    float acl_pitch_deg{0.0f};
    float acl_roll_deg{0.0f};
    float acl_yaw_deg{0.0f};
    bool acl_free_fall{false};
    bool acl_vibration{false};
    float acl_vib_amp_g{0.25f};
    float acl_vib_freq_hz{12.0f};

    bool operator==(const PmodCardTrackedState&) const noexcept = default;
};

inline PmodCardTrackedState normalize_pmod_card_state(PmodCardTrackedState s) noexcept {
    s.oled_port = (s.oled_port >= 0 && s.oled_port <= 3) ? s.oled_port : -1;
    s.acl_port = (s.acl_port >= 0 && s.acl_port <= 3) ? s.acl_port : -1;
    if (s.oled_port >= 0 && s.acl_port == s.oled_port) {
        s.acl_port = -1;
    }
    s.acl_pitch_deg = std::isfinite(s.acl_pitch_deg)
        ? std::clamp(s.acl_pitch_deg, -85.0f, 85.0f) : 0.0f;
    s.acl_roll_deg = std::isfinite(s.acl_roll_deg)
        ? std::clamp(s.acl_roll_deg, -85.0f, 85.0f) : 0.0f;
    s.acl_yaw_deg = std::isfinite(s.acl_yaw_deg)
        ? std::clamp(s.acl_yaw_deg, -180.0f, 180.0f) : 0.0f;
    s.acl_vib_amp_g = std::isfinite(s.acl_vib_amp_g)
        ? std::clamp(s.acl_vib_amp_g, 0.0f, 16.0f) : 0.25f;
    s.acl_vib_freq_hz = std::isfinite(s.acl_vib_freq_hz)
        ? std::clamp(s.acl_vib_freq_hz, 0.0f, 500.0f) : 12.0f;
    return s;
}

inline PmodCardTrackedState pmod_card_visual_fallback(
    bool has_visual_state,
    const ipc::BoardVisualState& visual) noexcept {
    PmodCardTrackedState out{};
    if (!has_visual_state) {
        return out;
    }
    const bool oled_valid = (visual.flags & ipc::kVisualFlagOled1Valid) != 0u;
    const bool acl_valid = (visual.flags & ipc::kVisualFlagPmodAclValid) != 0u;
    const int vis_oled = (oled_valid && visual.pmod_acl.oled_port <= 3u)
        ? static_cast<int>(visual.pmod_acl.oled_port)
        : -1;
    const int vis_acl = (acl_valid && visual.pmod_acl.acl_port <= 3u)
        ? static_cast<int>(visual.pmod_acl.acl_port)
        : -1;
    if (vis_oled >= 0 && vis_acl >= 0 && vis_oled == vis_acl) {
        return out;
    }
    out.oled_port = vis_oled;
    out.acl_port = vis_acl;
    if (vis_acl >= 0) {
        out.acl_pitch_deg = static_cast<float>(visual.pmod_acl.pitch_cdeg) * 0.01f;
        out.acl_roll_deg = static_cast<float>(visual.pmod_acl.roll_cdeg) * 0.01f;
        out.acl_yaw_deg = static_cast<float>(visual.pmod_acl.yaw_cdeg) * 0.01f;
        out.acl_free_fall = (visual.pmod_acl.flags & ipc::kPmodAclVisualFreeFall) != 0u;
        out.acl_vibration = (visual.pmod_acl.flags & ipc::kPmodAclVisualVibration) != 0u;
    }
    return normalize_pmod_card_state(out);
}

struct QueuedPmodCardCmd {
    uint64_t rev{0u};
    PmodCardTrackedState state{};
};

struct PmodCardRejectionResult {
    bool should_rollback{false};
    bool request_resync{false};
    PmodCardTrackedState restore_state{};
};

// Tracks queued/in-flight kOpPmodAclSet commands and the last worker-accepted
// PmodCardTrackedState (ports + ACL kinematics) so a rejected command rolls back
// to the latest accepted worker state rather than a potentially lagging
// BoardVisualState sample.
class PmodCardCommandTracker {
public:
    uint64_t config_rev() const noexcept { return config_rev_; }
    bool empty() const noexcept { return queued_.empty(); }
    std::size_t pending_count() const noexcept { return queued_.size(); }
    const std::optional<PmodCardTrackedState>& last_accepted_state() const noexcept {
        return last_accepted_state_;
    }

    uint64_t mark_edited() noexcept {
        return ++config_rev_;
    }

    void record_enqueued(const PmodCardTrackedState& state) {
        queued_.push_back(QueuedPmodCardCmd{config_rev_, state});
    }

    PmodCardRejectionResult on_reply(
        bool accepted,
        bool again,
        bool pending_sync,
        const PmodCardTrackedState& visual_fallback_state = {}) noexcept {
        PmodCardRejectionResult out{};
        if (again) {
            return out;
        }
        const bool had_entry = !queued_.empty();
        QueuedPmodCardCmd entry{config_rev_, PmodCardTrackedState{}};
        if (had_entry) {
            entry = queued_.front();
            queued_.pop_front();
        }
        if (accepted) {
            if (had_entry) {
                last_accepted_state_ = entry.state;
            }
            return out;
        }

        const bool more_queued = !queued_.empty();
        const bool has_newer_edit = (config_rev_ > entry.rev);
        if (!has_newer_edit && !pending_sync && !more_queued) {
            out.should_rollback = true;
            out.restore_state = last_accepted_state_.value_or(visual_fallback_state);
        } else if (has_newer_edit) {
            const bool current_rev_already_queued =
                more_queued && (queued_.back().rev == config_rev_);
            if (!current_rev_already_queued) {
                out.request_resync = true;
            }
        }
        return out;
    }

    void reset() noexcept {
        queued_.clear();
        last_accepted_state_.reset();
        if (config_rev_ == 0u) {
            config_rev_ = 1u;
        }
    }

private:
    uint64_t config_rev_{1u};
    std::deque<QueuedPmodCardCmd> queued_{};
    std::optional<PmodCardTrackedState> last_accepted_state_{};
};

} // namespace vzlab::bench::d3d
