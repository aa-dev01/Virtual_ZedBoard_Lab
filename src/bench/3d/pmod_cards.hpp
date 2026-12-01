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
inline constexpr uint16_t kPmodCardPartIdSsd = 102u;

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

struct PmodSsdCardMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    DrawRange body{};
    std::array<DrawRange, 14> seg_ranges{};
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

inline constexpr Vec3 kSsdLocalObbCenter{0.0f, 0.4f, 11.25f};
inline constexpr Vec3 kSsdLocalObbSize{26.0f, 5.6f, 22.5f};
inline constexpr Vec3 kSsdConnectorObbCenter{0.0f, 0.0f, 1.25f};
inline constexpr Vec3 kSsdConnectorObbSize{15.24f, 5.0f, 2.5f};
inline constexpr Vec3 kSsdBodyObbCenter{0.0f, 0.4f, 12.5f};
inline constexpr Vec3 kSsdBodyObbSize{26.0f, 5.6f, 20.0f};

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

inline std::optional<PmodCardTransform> pmod_ssd_card_transform(int ssd_port) noexcept {
    const auto mount = pmod_card_mount(ssd_port);
    if (!mount) {
        return std::nullopt;
    }
    return detail_pmod_card_geom::build_card_transform(
        *mount,
        Mat4::identity(),
        detail_pmod_card_geom::kSsdLocalObbCenter,
        detail_pmod_card_geom::kSsdLocalObbSize);
}

inline constexpr uint8_t ssd_hex_seg_mask(uint8_t nibble) noexcept {
    constexpr std::array<uint8_t, 16> kHexTable{
        0x3Fu, // 0
        0x06u, // 1
        0x5Bu, // 2
        0x4Fu, // 3
        0x66u, // 4
        0x6Du, // 5
        0x7Du, // 6
        0x07u, // 7
        0x7Fu, // 8
        0x6Fu, // 9
        0x77u, // A
        0x7Cu, // b
        0x39u, // C
        0x5Eu, // d
        0x79u, // E
        0x71u, // F
    };
    return kHexTable[nibble & 0x0Fu];
}

inline constexpr char ssd_decode_seg_char(uint8_t mask) noexcept {
    const uint8_t m = static_cast<uint8_t>(mask & 0x7Fu);
    if (m == 0u) {
        return ' ';
    }
    constexpr std::array<char, 16> kChars{
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'b', 'C', 'd', 'E', 'F',
    };
    for (std::size_t i = 0u; i < 16u; ++i) {
        if (ssd_hex_seg_mask(static_cast<uint8_t>(i)) == m) {
            return kChars[i];
        }
    }
    if (m == 0x40u) {
        return '-';
    }
    if (m == 0x58u) {
        return 'c';
    }
    return '?';
}

// True only when live worker SSD telemetry matches BOTH the configured primary
// port and the configured secondary port (kPmodPortDetached for single-header
// targets), mirroring CLI readiness. Partial matches (e.g. JA+JB configured,
// telemetry JA + Detached) must keep the UI in its waiting/SYNC state.
inline constexpr bool pmod_ssd_live_ports_match(
    int ssd_port, int ssd_dual_port, const ipc::PmodSsdVisualState& live) noexcept {
    if (ssd_port < 0 || ssd_port > 3) {
        return false;
    }
    const uint8_t want_dual = (ssd_dual_port >= 0 && ssd_dual_port <= 3)
        ? static_cast<uint8_t>(ssd_dual_port)
        : ipc::kPmodPortDetached;
    return live.port == static_cast<uint8_t>(ssd_port) && live.dual_port == want_dual;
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

inline PmodSsdCardMesh generate_pmod_ssd_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2400u);
    tmp.indices.reserve(5200u);
    detail::MeshBuilder b{tmp};

    constexpr uint32_t kPid = kPmodCardPartIdSsd;
    const Vec3 pcb_col{0.07f, 0.10f, 0.14f};
    const Vec3 fr4_edge{0.18f, 0.22f, 0.18f};
    const Vec3 gold{0.93f, 0.76f, 0.28f};
    const Vec3 hole_inner{0.03f, 0.035f, 0.045f};
    const Vec3 housing_blk{0.045f, 0.050f, 0.062f};
    const Vec3 face_dark{0.025f, 0.028f, 0.036f};
    const Vec3 seg_off_base{0.15f, 0.035f, 0.035f};

    // 1. Body range (draw mode 2: right-angle header, dark PCB, mounting eyelets, dual-digit bezel)
    const uint32_t body_offset = static_cast<uint32_t>(tmp.indices.size());
    detail_pmod_card_geom::append_right_angle_male_header(b, kPid);

    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {26.0f, 1.6f, 20.0f}, 0.18f, 0.0f,
                           pcb_col, 0.38f, 0.04f, kPid);
    b.append_box({0.0f, 0.0f, 22.48f}, {25.2f, 0.75f, 0.08f}, 0.0f, fr4_edge, 0.58f, 0.02f, kPid);

    for (float sx : {-10.2f, 10.2f}) {
        b.append_hollow_cylinder_y(
            {sx, 0.0f, 19.6f}, 1.85f, 1.0f, 1.68f, 12u,
            gold, hole_inner, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    }

    // Current-limiting SMD resistor bank near header edge
    for (int i = 0; i < 4; ++i) {
        const float rx = -6.0f + static_cast<float>(i) * 4.0f;
        b.append_smd_cap({rx, 1.06f, 4.9f}, 1.8f, 0.50f, 1.0f, 0.0f, kPid, true);
    }

    // Matte black dual-digit 7-segment housing & recessed dark display face
    constexpr float kBezelZ = 13.4f;
    b.append_chamfered_box({0.0f, 1.85f, kBezelZ}, {21.6f, 2.10f, 13.6f}, 0.22f, 0.0f,
                           housing_blk, 0.46f, 0.04f, kPid);
    b.append_box({0.0f, 2.86f, kBezelZ}, {20.2f, 0.14f, 12.2f}, 0.0f,
                 face_dark, 0.35f, 0.05f, kPid);

    const uint32_t body_count = static_cast<uint32_t>(tmp.indices.size()) - body_offset;

    // 2. 14 beveled 3D LED bar segments (draw mode 4):
    //    seg_ranges[0..6]  = Digit 0 (right, cx = +4.8), AA..AG
    //    seg_ranges[7..13] = Digit 1 (left,  cx = -4.8), AA..AG
    PmodSsdCardMesh out{};
    struct SegGeom {
        float dx;
        float dz;
        float sx;
        float sz;
    };
    static constexpr std::array<SegGeom, 7> kSegGeoms{{
        {0.0f, -4.4f, 3.8f, 0.95f},  // AA (top)
        {2.25f, -2.2f, 0.95f, 3.6f}, // AB (upper-right)
        {2.25f, 2.2f, 0.95f, 3.6f},  // AC (lower-right)
        {0.0f, 4.4f, 3.8f, 0.95f},   // AD (bottom)
        {-2.25f, 2.2f, 0.95f, 3.6f}, // AE (lower-left)
        {-2.25f, -2.2f, 0.95f, 3.6f},// AF (upper-left)
        {0.0f, 0.0f, 3.8f, 0.95f},   // AG (middle)
    }};

    for (std::size_t d = 0u; d < 2u; ++d) {
        const float cx = (d == 0u) ? 4.8f : -4.8f;
        for (std::size_t seg = 0u; seg < 7u; ++seg) {
            const uint32_t seg_offset = static_cast<uint32_t>(tmp.indices.size());
            const auto& g = kSegGeoms[seg];
            b.append_chamfered_box(
                {cx + g.dx, 2.98f, kBezelZ + g.dz},
                {g.sx, 0.28f, g.sz},
                0.10f,
                0.0f,
                seg_off_base,
                0.20f,
                0.02f,
                kPid);
            const uint32_t seg_count = static_cast<uint32_t>(tmp.indices.size()) - seg_offset;
            out.seg_ranges[d * 7u + seg] = DrawRange{SubmeshKind::LedLens, seg_offset, seg_count, kPid};
        }
    }

    out.vertices = std::move(tmp.vertices);
    out.indices = std::move(tmp.indices);
    out.body = DrawRange{SubmeshKind::StaticParts, body_offset, body_count, kPid};
    return out;
}

inline bool pick_pmod_cards(
    const Vec3& ray_origin,
    const Vec3& ray_dir,
    int oled_port,
    int acl_port,
    float acl_pitch_deg,
    float acl_roll_deg,
    PmodCardHit& out_hit,
    int ssd_port = -1) noexcept {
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

    if (const auto ssd_tf = pmod_ssd_card_transform(ssd_port)) {
        const std::array<OBB, 2> ssd_obbs{
            detail_pmod_card_geom::make_local_obb(
                ssd_tf->model,
                detail_pmod_card_geom::kSsdConnectorObbCenter,
                detail_pmod_card_geom::kSsdConnectorObbSize),
            detail_pmod_card_geom::make_local_obb(
                ssd_tf->model,
                detail_pmod_card_geom::kSsdBodyObbCenter,
                detail_pmod_card_geom::kSsdBodyObbSize),
        };
        for (const OBB& sub_obb : ssd_obbs) {
            if (const auto t = intersect_ray_obb(ray, sub_obb)) {
                if (!found || *t < best.t_hit) {
                    best = PmodCardHit{
                        kPmodCardPartIdSsd,
                        ssd_tf->mount.port,
                        *t,
                        ray.origin + ray.dir * (*t),
                    };
                    found = true;
                }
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
    int ssd_port{-1};
    int ssd_dual_port{-1};

    bool operator==(const PmodCardTrackedState&) const noexcept = default;
};

inline PmodCardTrackedState normalize_pmod_card_state(PmodCardTrackedState s) noexcept {
    s.oled_port = (s.oled_port >= 0 && s.oled_port <= 3) ? s.oled_port : -1;
    s.acl_port = (s.acl_port >= 0 && s.acl_port <= 3) ? s.acl_port : -1;
    if (s.oled_port >= 0 && s.acl_port == s.oled_port) {
        s.acl_port = -1;
    }
    s.ssd_port = (s.ssd_port >= 0 && s.ssd_port <= 3) ? s.ssd_port : -1;
    if (s.ssd_port < 0) {
        s.ssd_dual_port = -1;
    } else if (!((s.ssd_port == 0 && s.ssd_dual_port == 1) ||
                 (s.ssd_port == 2 && s.ssd_dual_port == 3))) {
        s.ssd_dual_port = -1;
    }
    if (s.ssd_port >= 0 &&
        (s.ssd_port == s.oled_port || s.ssd_port == s.acl_port ||
         (s.ssd_dual_port >= 0 && (s.ssd_dual_port == s.oled_port || s.ssd_dual_port == s.acl_port)))) {
        s.ssd_port = -1;
        s.ssd_dual_port = -1;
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
    const bool ssd_valid = (visual.flags & ipc::kVisualFlagPmodSsdValid) != 0u;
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
    if (ssd_valid && visual.pmod_ssd.port <= 3u) {
        out.ssd_port = static_cast<int>(visual.pmod_ssd.port);
        if ((visual.pmod_ssd.port == 0u && visual.pmod_ssd.dual_port == 1u) ||
            (visual.pmod_ssd.port == 2u && visual.pmod_ssd.dual_port == 3u)) {
            out.ssd_dual_port = static_cast<int>(visual.pmod_ssd.dual_port);
        }
    }
    return normalize_pmod_card_state(out);
}

enum class PmodCardCmdScope : uint8_t {
    all = 0u,
    acl_oled = 1u,
    ssd = 2u,
};

struct QueuedPmodCardCmd {
    uint64_t acl_oled_rev{0u};
    uint64_t ssd_rev{0u};
    PmodCardTrackedState state{};
    PmodCardCmdScope scope{PmodCardCmdScope::all};
};

struct PmodCardRejectionResult {
    bool should_rollback{false};
    bool request_resync{false};
    bool rollback_acl_oled{false};
    bool rollback_ssd{false};
    bool resync_acl_oled{false};
    bool resync_ssd{false};
    bool acked_acl_oled_detached{false};
    uint64_t acked_acl_oled_rev{0u};
    bool acked_ssd{false};
    bool acked_ssd_detached{false};
    bool more_ssd_queued{false};
    uint64_t acked_ssd_rev{0u};
    PmodCardTrackedState restore_state{};
};

struct PmodCardSyncPlan {
    bool pending_acl_oled{false};
    bool pending_ssd{false};
    bool pending_ssd_pre_detach{false};
};

// Computes collision-free pending sync flags on session connect/reconnect
// from the client's desired PmodCardTrackedState and explicit detach intents.
inline PmodCardSyncPlan plan_pmod_card_reconnect_sync(
    const PmodCardTrackedState& target,
    bool ssd_explicit_detach_intent,
    bool acl_oled_explicit_detach_intent = false) noexcept {
    PmodCardSyncPlan plan{};
    plan.pending_acl_oled =
        (target.oled_port >= 0 || target.acl_port >= 0) || acl_oled_explicit_detach_intent;
    plan.pending_ssd = (target.ssd_port >= 0) || ssd_explicit_detach_intent;
    plan.pending_ssd_pre_detach = plan.pending_acl_oled && (target.ssd_port >= 0);
    return plan;
}

enum class PmodCardFlushStep : uint8_t {
    none = 0u,
    ssd_pre_detach = 1u,
    ssd_detach = 2u,
    acl_oled = 3u,
    ssd_attach = 4u,
};

// Selects the next pending Pmod card command to flush to a live worker so SSD
// header releases always precede ACL/OLED header assignments, and ACL/OLED
// assignments always precede SSD attachments.
inline PmodCardFlushStep next_pmod_card_flush_step(
    bool pending_acl_oled,
    bool pending_ssd,
    bool pending_ssd_pre_detach,
    int target_ssd_port) noexcept {
    if (pending_ssd_pre_detach) {
        return PmodCardFlushStep::ssd_pre_detach;
    }
    if (pending_ssd && target_ssd_port < 0) {
        return PmodCardFlushStep::ssd_detach;
    }
    if (pending_acl_oled) {
        return PmodCardFlushStep::acl_oled;
    }
    if (pending_ssd && target_ssd_port >= 0) {
        return PmodCardFlushStep::ssd_attach;
    }
    return PmodCardFlushStep::none;
}

// Tracks queued/in-flight kOpPmodAclSet / kOpPmodSsdSet commands and the last
// worker-accepted PmodCardTrackedState fields per command domain so a rejected
// command never commits sibling fields and rolls back/resyncs per domain.
class PmodCardCommandTracker {
public:
    uint64_t config_rev() const noexcept { return std::max(acl_oled_rev_, ssd_rev_); }
    uint64_t acl_oled_rev() const noexcept { return acl_oled_rev_; }
    uint64_t ssd_rev() const noexcept { return ssd_rev_; }
    bool empty() const noexcept { return queued_.empty(); }
    std::size_t pending_count() const noexcept { return queued_.size(); }
    const std::optional<PmodCardTrackedState>& last_accepted_state() const noexcept {
        return last_accepted_state_;
    }

    uint64_t mark_edited(PmodCardCmdScope scope = PmodCardCmdScope::all) noexcept {
        if (scope_has_acl_oled(scope)) {
            ++acl_oled_rev_;
        }
        if (scope_has_ssd(scope)) {
            ++ssd_rev_;
        }
        return config_rev();
    }

    void record_enqueued(
        const PmodCardTrackedState& state,
        PmodCardCmdScope scope = PmodCardCmdScope::all) {
        queued_.push_back(QueuedPmodCardCmd{acl_oled_rev_, ssd_rev_, state, scope});
    }

    PmodCardRejectionResult on_reply(
        bool accepted,
        bool again,
        bool acl_oled_pending_sync,
        bool ssd_pending_sync,
        const PmodCardTrackedState& visual_fallback_state = {}) noexcept {
        PmodCardRejectionResult out{};
        if (again) {
            return out;
        }
        const bool had_entry = !queued_.empty();
        QueuedPmodCardCmd entry{acl_oled_rev_, ssd_rev_, PmodCardTrackedState{}, PmodCardCmdScope::all};
        if (had_entry) {
            entry = queued_.front();
            queued_.pop_front();
        }
        const bool more_acl_oled = has_more_queued(PmodCardCmdScope::acl_oled);
        const bool more_ssd = has_more_queued(PmodCardCmdScope::ssd);
        if (pending_acl_oled_rollback_ && acl_oled_rev_ > rejected_acl_oled_rev_) {
            pending_acl_oled_rollback_ = false;
        }
        if (pending_ssd_rollback_ && ssd_rev_ > rejected_ssd_rev_) {
            pending_ssd_rollback_ = false;
        }

        if (accepted) {
            if (had_entry) {
                if (entry.scope == PmodCardCmdScope::all) {
                    last_accepted_state_ = normalize_pmod_card_state(entry.state);
                } else {
                    PmodCardTrackedState merged = last_accepted_state_.value_or(visual_fallback_state);
                    if (entry.scope == PmodCardCmdScope::acl_oled) {
                        merged.oled_port = entry.state.oled_port;
                        merged.acl_port = entry.state.acl_port;
                        merged.acl_pitch_deg = entry.state.acl_pitch_deg;
                        merged.acl_roll_deg = entry.state.acl_roll_deg;
                        merged.acl_yaw_deg = entry.state.acl_yaw_deg;
                        merged.acl_free_fall = entry.state.acl_free_fall;
                        merged.acl_vibration = entry.state.acl_vibration;
                        merged.acl_vib_amp_g = entry.state.acl_vib_amp_g;
                        merged.acl_vib_freq_hz = entry.state.acl_vib_freq_hz;
                    } else if (entry.scope == PmodCardCmdScope::ssd) {
                        merged.ssd_port = entry.state.ssd_port;
                        merged.ssd_dual_port = entry.state.ssd_dual_port;
                    }
                    last_accepted_state_ = normalize_pmod_card_state(merged);
                }
                if (scope_has_acl_oled(entry.scope)) {
                    out.acked_acl_oled_detached =
                        (entry.state.oled_port < 0 && entry.state.acl_port < 0);
                    out.acked_acl_oled_rev = entry.acl_oled_rev;
                    if (pending_acl_oled_rollback_ && entry.acl_oled_rev >= rejected_acl_oled_rev_) {
                        pending_acl_oled_rollback_ = false;
                    }
                }
                if (scope_has_ssd(entry.scope)) {
                    out.acked_ssd = true;
                    out.acked_ssd_detached = (entry.state.ssd_port < 0);
                    out.more_ssd_queued = more_ssd;
                    out.acked_ssd_rev = entry.ssd_rev;
                    if (pending_ssd_rollback_ && entry.ssd_rev >= rejected_ssd_rev_) {
                        pending_ssd_rollback_ = false;
                    }
                }
            }
            if (pending_acl_oled_rollback_ && !more_acl_oled && !acl_oled_pending_sync) {
                out.rollback_acl_oled = true;
                pending_acl_oled_rollback_ = false;
            }
            if (pending_ssd_rollback_ && !more_ssd && !ssd_pending_sync) {
                out.rollback_ssd = true;
                pending_ssd_rollback_ = false;
            }
            out.should_rollback = out.rollback_acl_oled || out.rollback_ssd;
            if (out.should_rollback) {
                out.restore_state = last_accepted_state_.value_or(visual_fallback_state);
            }
            return out;
        }

        if (scope_has_acl_oled(entry.scope)) {
            const bool has_newer_acl_oled = (acl_oled_rev_ > entry.acl_oled_rev);
            if (!has_newer_acl_oled && !acl_oled_pending_sync) {
                if (!more_acl_oled) {
                    pending_acl_oled_rollback_ = false;
                    out.rollback_acl_oled = true;
                } else {
                    pending_acl_oled_rollback_ = true;
                    rejected_acl_oled_rev_ = entry.acl_oled_rev;
                }
            } else if (has_newer_acl_oled) {
                pending_acl_oled_rollback_ = false;
                if (!has_current_rev_queued(PmodCardCmdScope::acl_oled)) {
                    out.resync_acl_oled = true;
                }
            }
        }
        if (scope_has_ssd(entry.scope)) {
            const bool has_newer_ssd = (ssd_rev_ > entry.ssd_rev);
            if (!has_newer_ssd && !ssd_pending_sync) {
                if (!more_ssd) {
                    pending_ssd_rollback_ = false;
                    out.rollback_ssd = true;
                } else {
                    pending_ssd_rollback_ = true;
                    rejected_ssd_rev_ = entry.ssd_rev;
                }
            } else if (has_newer_ssd) {
                pending_ssd_rollback_ = false;
                if (!has_current_rev_queued(PmodCardCmdScope::ssd)) {
                    out.resync_ssd = true;
                }
            }
        }

        out.should_rollback = out.rollback_acl_oled || out.rollback_ssd;
        out.request_resync = out.resync_acl_oled || out.resync_ssd;
        if (out.should_rollback) {
            out.restore_state = last_accepted_state_.value_or(visual_fallback_state);
        }
        return out;
    }

    void reset() noexcept {
        queued_.clear();
        last_accepted_state_.reset();
        pending_acl_oled_rollback_ = false;
        rejected_acl_oled_rev_ = 0u;
        pending_ssd_rollback_ = false;
        rejected_ssd_rev_ = 0u;
        if (acl_oled_rev_ == 0u) {
            acl_oled_rev_ = 1u;
        }
        if (ssd_rev_ == 0u) {
            ssd_rev_ = 1u;
        }
    }

private:
    static constexpr bool scope_has_acl_oled(PmodCardCmdScope s) noexcept {
        return s == PmodCardCmdScope::all || s == PmodCardCmdScope::acl_oled;
    }

    static constexpr bool scope_has_ssd(PmodCardCmdScope s) noexcept {
        return s == PmodCardCmdScope::all || s == PmodCardCmdScope::ssd;
    }

    bool has_more_queued(PmodCardCmdScope domain) const noexcept {
        for (const auto& q : queued_) {
            if (domain == PmodCardCmdScope::acl_oled ? scope_has_acl_oled(q.scope) : scope_has_ssd(q.scope)) {
                return true;
            }
        }
        return false;
    }

    bool has_current_rev_queued(PmodCardCmdScope domain) const noexcept {
        for (const auto& q : queued_) {
            if (domain == PmodCardCmdScope::acl_oled) {
                if (scope_has_acl_oled(q.scope) && q.acl_oled_rev == acl_oled_rev_) {
                    return true;
                }
            } else if (scope_has_ssd(q.scope) && q.ssd_rev == ssd_rev_) {
                return true;
            }
        }
        return false;
    }

    uint64_t acl_oled_rev_{1u};
    uint64_t ssd_rev_{1u};
    std::deque<QueuedPmodCardCmd> queued_{};
    std::optional<PmodCardTrackedState> last_accepted_state_{};
    bool pending_acl_oled_rollback_{false};
    uint64_t rejected_acl_oled_rev_{0u};
    bool pending_ssd_rollback_{false};
    uint64_t rejected_ssd_rev_{0u};
};

} // namespace vzlab::bench::d3d
