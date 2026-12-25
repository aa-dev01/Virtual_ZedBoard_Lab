#include "bench/3d/pmod_cards.hpp"

#include <cmath>

namespace vzlab::bench::d3d {
namespace {

constexpr Vec3 kOledObbC{0.0f, 0.25f, 11.25f}, kOledObbS{35.0f, 5.8f, 22.5f};
constexpr Vec3 kOledConnC{0.0f, 0.0f, 1.25f},  kOledConnS{15.24f, 5.0f, 2.5f};
constexpr Vec3 kOledBodyC{0.0f, 0.25f, 12.5f}, kOledBodyS{35.0f, 5.8f, 20.0f};
constexpr Vec3 kAclObbC{0.0f, 0.0f, 11.25f},   kAclObbS{24.0f, 5.4f, 22.5f};
constexpr Vec3 kSsdObbC{0.0f, 0.4f, 11.25f},   kSsdObbS{26.0f, 5.6f, 22.5f};
constexpr Vec3 kSsdConnC{0.0f, 0.0f, 1.25f},   kSsdConnS{15.24f, 5.0f, 2.5f};
constexpr Vec3 kSsdBodyC{0.0f, 0.4f, 12.5f},   kSsdBodyS{26.0f, 5.6f, 20.0f};

OBB make_local_obb(const Mat4& m, const Vec3& c, const Vec3& s) noexcept {
    return {m.transform_point(c), s * 0.5f,
            normalized(m.transform_dir({1, 0, 0})),
            normalized(m.transform_dir({0, 1, 0})),
            normalized(m.transform_dir({0, 0, 1}))};
}

PmodCardTransform build_card_transform(
    const PmodCardMount& mount, const Mat4& tilt, const Vec3& lc, const Vec3& ls) noexcept {
    const Mat4 model = Mat4::translate(mount.origin_mm) * Mat4::rotate_y(mount.yaw_deg * kDegToRad) * tilt;
    return {model.m, model, make_local_obb(model, lc, ls), mount};
}

void append_right_angle_male_header(detail::MeshBuilder& b, uint32_t pid) {
    constexpr Vec3 kGold{0.93f, 0.76f, 0.28f};
    b.append_chamfered_box({0.0f, 0.0f, 1.25f}, {15.24f, 5.0f, 2.5f}, 0.16f, 0.0f, {0.09f, 0.10f, 0.12f}, 0.48f, 0.03f, pid);
    for (int row = 0; row < 2; ++row) {
        const float py = (row == 0) ? 1.27f : -1.27f, ty = (row == 0) ? 0.64f : -0.64f;
        for (int col = 0; col < 6; ++col) {
            const float px = (static_cast<float>(col) - 2.5f) * 2.54f;
            b.append_box({px, py, 1.3f}, {0.64f, 0.64f, 5.8f}, 0.0f, kGold, 0.19f, 0.94f, pid);
            b.append_box({px, ty, 4.1f}, {0.64f, 1.50f, 0.64f}, 0.0f, kGold, 0.19f, 0.94f, pid);
        }
    }
}

} // namespace

std::optional<PmodCardMount> pmod_card_mount(int port) noexcept {
    if (port < 0 || port > 3) return std::nullopt;
    const uint32_t hdr_id = 28u + static_cast<uint32_t>(port);
    const PartSpec* hdr = find_part_by_id(hdr_id);
    if (hdr == nullptr) return std::nullopt;
    const float rad = hdr->yaw_deg * kDegToRad;
    const Vec3 outward{std::sin(rad), 0.0f, std::cos(rad)};
    return PmodCardMount{
        static_cast<uint8_t>(port), hdr_id,
        {hdr->center_mm.x + outward.x * 7.25f, kBoardThicknessMm + 2.75f, hdr->center_mm.z + outward.z * 7.25f},
        outward, hdr->yaw_deg};
}

std::optional<PmodCardTransform> pmod_oled_card_transform(int oled_port) noexcept {
    if (const auto m = pmod_card_mount(oled_port)) return build_card_transform(*m, Mat4::identity(), kOledObbC, kOledObbS);
    return std::nullopt;
}

std::optional<PmodCardTransform> pmod_acl_card_transform(int acl_port, float pitch_deg, float roll_deg) noexcept {
    const auto m = pmod_card_mount(acl_port);
    if (!m) return std::nullopt;
    const float sp = std::isfinite(pitch_deg) ? std::clamp(pitch_deg, -85.0f, 85.0f) : 0.0f;
    const float sr = std::isfinite(roll_deg) ? std::clamp(roll_deg, -85.0f, 85.0f) : 0.0f;
    return build_card_transform(*m, Mat4::rotate_x(sp * kDegToRad) * Mat4::rotate_z(sr * kDegToRad), kAclObbC, kAclObbS);
}

std::optional<PmodCardTransform> pmod_ssd_card_transform(int ssd_port) noexcept {
    if (const auto m = pmod_card_mount(ssd_port)) return build_card_transform(*m, Mat4::identity(), kSsdObbC, kSsdObbS);
    return std::nullopt;
}

PmodCardMesh generate_pmod_oled_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2400u); tmp.indices.reserve(5000u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t kPid = kPmodCardPartIdOled;
    const uint32_t bo = 0u;
    append_right_angle_male_header(b, kPid);
    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {35.0f, 1.6f, 20.0f}, 0.18f, 0.0f, {0.07f, 0.10f, 0.14f}, 0.38f, 0.04f, kPid);
    b.append_box({0.0f, 0.0f, 22.48f}, {34.2f, 0.75f, 0.08f}, 0.0f, {0.18f, 0.22f, 0.18f}, 0.58f, 0.02f, kPid);
    for (float sx : {-14.6f, 14.6f})
        b.append_hollow_cylinder_y({sx, 0.0f, 19.6f}, 2.1f, 1.15f, 1.68f, 12u, {0.93f, 0.76f, 0.28f}, {0.03f, 0.035f, 0.045f}, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    b.append_smd_cap({-11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({ 11.5f, 1.10f, 5.2f}, 2.0f, 0.60f, 1.2f, 0.0f, kPid, false);
    b.append_smd_cap({ -8.5f, 1.05f, 5.2f}, 1.8f, 0.50f, 1.0f, 0.0f, kPid, true);
    b.append_chamfered_box({0.0f, 1.55f, 13.5f}, {29.4f, 1.50f, 11.4f}, 0.20f, 0.0f, {0.055f, 0.062f, 0.078f}, 0.44f, 0.04f, kPid);
    b.append_chamfered_box({0.0f, 2.50f, 13.5f}, {27.6f, 0.62f, 9.8f}, 0.14f, 0.0f, {0.03f, 0.038f, 0.052f}, 0.10f, 0.06f, kPid);
    b.append_box({-14.5f, 1.60f, 13.5f}, {1.6f, 0.30f, 6.8f}, 0.0f, {0.78f, 0.36f, 0.08f}, 0.32f, 0.12f, kPid);
    const auto bc = static_cast<uint32_t>(tmp.indices.size()) - bo;
    const auto go = static_cast<uint32_t>(tmp.indices.size());
    b.append_quad({-12.2f, 2.86f, 9.7f}, {-12.2f, 2.86f, 17.3f}, {12.2f, 2.86f, 17.3f}, {12.2f, 2.86f, 9.7f},
                  {0, 1, 0}, {0, 0}, {0, 1}, {1, 1}, {1, 0}, {0.02f, 0.03f, 0.05f}, 0.08f, 0.05f, kPid);
    const auto gc = static_cast<uint32_t>(tmp.indices.size()) - go;
    return {std::move(tmp.vertices), std::move(tmp.indices),
            {SubmeshKind::StaticParts, bo, bc, kPid},
            {SubmeshKind::OledGlass, go, gc, kPid}};
}

PmodCardMesh generate_pmod_acl_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2000u); tmp.indices.reserve(4500u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t kPid = kPmodCardPartIdAcl;
    constexpr Vec3 kSilver{0.82f, 0.84f, 0.87f}, kAxX{0.90f, 0.30f, 0.25f}, kAxY{0.26f, 0.82f, 0.42f};
    append_right_angle_male_header(b, kPid);
    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {24.0f, 1.6f, 20.0f}, 0.18f, 0.0f, {0.08f, 0.11f, 0.15f}, 0.36f, 0.04f, kPid);
    for (float sx : {-9.2f, 9.2f})
        b.append_hollow_cylinder_y({sx, 0.0f, 19.6f}, 1.85f, 1.0f, 1.68f, 12u, {0.93f, 0.76f, 0.28f}, {0.03f, 0.035f, 0.045f}, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    b.append_chamfered_box({0.0f, 1.28f, 12.5f}, {5.2f, 0.96f, 3.4f}, 0.14f, 0.0f, {0.11f, 0.12f, 0.14f}, 0.42f, 0.04f, kPid);
    b.append_cylinder_y({-1.85f, 1.78f, 11.45f}, 0.32f, 0.08f, 8u, 0.0f, {0.78f, 0.80f, 0.84f}, 0.45f, 0.05f, kPid);
    for (int i = 0; i < 5; ++i)
        for (float sz : {-1.82f, 1.82f})
            b.append_box({-1.6f + static_cast<float>(i) * 0.80f, 0.88f, 12.5f + sz}, {0.36f, 0.22f, 0.38f}, 0.0f, kSilver, 0.22f, 0.92f, kPid);
    for (float dz : {-0.55f, 0.55f})
        for (float sx : {-2.72f, 2.72f})
            b.append_box({sx, 0.88f, 12.5f + dz}, {0.38f, 0.22f, 0.36f}, 0.0f, kSilver, 0.22f, 0.92f, kPid);
    for (float z : {11.2f, 13.8f}) {
        b.append_smd_cap({-6.2f, 1.12f, z}, 2.0f, 0.64f, 1.2f, 0.0f, kPid, false);
        b.append_smd_cap({ 6.2f, 1.06f, z}, 1.8f, 0.52f, 1.0f, 0.0f, kPid, true);
    }
    b.append_cylinder_y({0.0f, 0.84f, 17.8f}, 0.60f, 0.10f, 10u, 0.0f, {0.88f, 0.90f, 0.92f}, 0.50f, 0.04f, kPid);
    b.append_box({2.3f, 0.84f, 17.8f}, {4.0f, 0.10f, 0.45f}, 0.0f, kAxX, 0.40f, 0.06f, kPid);
    b.append_box({4.3f, 0.84f, 17.8f}, {0.9f, 0.12f, 1.10f}, 0.0f, kAxX, 0.40f, 0.06f, kPid);
    b.append_box({0.0f, 0.84f, 19.8f}, {0.45f, 0.10f, 3.4f}, 0.0f, kAxY, 0.40f, 0.06f, kPid);
    b.append_box({0.0f, 0.84f, 21.5f}, {1.10f, 0.12f, 0.9f}, 0.0f, kAxY, 0.40f, 0.06f, kPid);
    const auto bc = static_cast<uint32_t>(tmp.indices.size());
    return {std::move(tmp.vertices), std::move(tmp.indices),
            {SubmeshKind::StaticParts, 0u, bc, kPid}, {SubmeshKind::OledGlass, 0u, 0u, kPid}};
}

PmodSsdCardMesh generate_pmod_ssd_card_mesh() {
    MeshData tmp{};
    tmp.vertices.reserve(2400u); tmp.indices.reserve(5200u);
    detail::MeshBuilder b{tmp};
    constexpr uint32_t kPid = kPmodCardPartIdSsd;
    append_right_angle_male_header(b, kPid);
    b.append_chamfered_box({0.0f, 0.0f, 12.5f}, {26.0f, 1.6f, 20.0f}, 0.18f, 0.0f, {0.07f, 0.10f, 0.14f}, 0.38f, 0.04f, kPid);
    b.append_box({0.0f, 0.0f, 22.48f}, {25.2f, 0.75f, 0.08f}, 0.0f, {0.18f, 0.22f, 0.18f}, 0.58f, 0.02f, kPid);
    for (float sx : {-10.2f, 10.2f})
        b.append_hollow_cylinder_y({sx, 0.0f, 19.6f}, 1.85f, 1.0f, 1.68f, 12u, {0.93f, 0.76f, 0.28f}, {0.03f, 0.035f, 0.045f}, 0.22f, 0.90f, 0.75f, 0.04f, kPid);
    for (int i = 0; i < 4; ++i) b.append_smd_cap({-6.0f + static_cast<float>(i) * 4.0f, 1.06f, 4.9f}, 1.8f, 0.50f, 1.0f, 0.0f, kPid, true);
    constexpr float kBezelZ = 13.4f;
    b.append_chamfered_box({0.0f, 1.85f, kBezelZ}, {21.6f, 2.10f, 13.6f}, 0.22f, 0.0f, {0.045f, 0.050f, 0.062f}, 0.46f, 0.04f, kPid);
    b.append_box({0.0f, 2.86f, kBezelZ}, {20.2f, 0.14f, 12.2f}, 0.0f, {0.025f, 0.028f, 0.036f}, 0.35f, 0.05f, kPid);
    const auto bc = static_cast<uint32_t>(tmp.indices.size());

    PmodSsdCardMesh out{};
    struct SegGeom { float dx, dz, sx, sz; };
    static constexpr std::array<SegGeom, 7> kSegs{{
        {0.0f, -4.4f, 3.8f, 0.95f}, {2.25f, -2.2f, 0.95f, 3.6f}, {2.25f, 2.2f, 0.95f, 3.6f},
        {0.0f,  4.4f, 3.8f, 0.95f}, {-2.25f, 2.2f, 0.95f, 3.6f}, {-2.25f, -2.2f, 0.95f, 3.6f}, {0.0f, 0.0f, 3.8f, 0.95f},
    }};
    for (std::size_t d = 0u; d < 2u; ++d) {
        const float cx = (d == 0u) ? 4.8f : -4.8f;
        for (std::size_t seg = 0u; seg < 7u; ++seg) {
            const auto so = static_cast<uint32_t>(tmp.indices.size());
            const auto& g = kSegs[seg];
            b.append_chamfered_box({cx + g.dx, 2.98f, kBezelZ + g.dz}, {g.sx, 0.28f, g.sz}, 0.10f, 0.0f, {0.15f, 0.035f, 0.035f}, 0.20f, 0.02f, kPid);
            out.seg_ranges[d * 7u + seg] = {SubmeshKind::LedLens, so, static_cast<uint32_t>(tmp.indices.size()) - so, kPid};
        }
    }
    out.vertices = std::move(tmp.vertices);
    out.indices = std::move(tmp.indices);
    out.body = {SubmeshKind::StaticParts, 0u, bc, kPid};
    return out;
}

bool pick_pmod_cards(
    const Vec3& ray_origin, const Vec3& ray_dir,
    int oled_port, int acl_port, float acl_pitch_deg, float acl_roll_deg,
    PmodCardHit& out_hit, int ssd_port) noexcept {
    if (!std::isfinite(ray_origin.x) || !std::isfinite(ray_origin.y) || !std::isfinite(ray_origin.z) ||
        !std::isfinite(ray_dir.x) || !std::isfinite(ray_dir.y) || !std::isfinite(ray_dir.z)) return false;
    const Vec3 dir_n = normalized(ray_dir);
    if (!std::isfinite(dir_n.x) || !std::isfinite(dir_n.y) || !std::isfinite(dir_n.z) || !(length_sq(dir_n) >= 1e-8f)) return false;
    const Ray ray{ray_origin, dir_n};
    bool found = false;
    PmodCardHit best{};
    auto test = [&](uint16_t pid, uint8_t port, const OBB& obb) noexcept {
        if (const auto t = intersect_ray_obb(ray, obb); t && (!found || *t < best.t_hit)) {
            best = {pid, port, *t, ray.origin + ray.dir * (*t)};
            found = true;
        }
    };
    if (const auto tf = pmod_oled_card_transform(oled_port)) {
        test(kPmodCardPartIdOled, tf->mount.port, make_local_obb(tf->model, kOledConnC, kOledConnS));
        test(kPmodCardPartIdOled, tf->mount.port, make_local_obb(tf->model, kOledBodyC, kOledBodyS));
    }
    if (const auto tf = pmod_acl_card_transform(acl_port, acl_pitch_deg, acl_roll_deg)) {
        test(kPmodCardPartIdAcl, tf->mount.port, tf->obb);
    }
    if (const auto tf = pmod_ssd_card_transform(ssd_port)) {
        test(kPmodCardPartIdSsd, tf->mount.port, make_local_obb(tf->model, kSsdConnC, kSsdConnS));
        test(kPmodCardPartIdSsd, tf->mount.port, make_local_obb(tf->model, kSsdBodyC, kSsdBodyS));
    }
    if (found) out_hit = best;
    return found;
}

void apply_acl_drag_delta(float dx_px, float dy_px, float& pitch_deg, float& roll_deg, float sens) noexcept {
    if (!std::isfinite(dx_px) || !std::isfinite(dy_px) || !std::isfinite(sens)) return;
    if (!std::isfinite(pitch_deg)) pitch_deg = 0.0f;
    if (!std::isfinite(roll_deg)) roll_deg = 0.0f;
    pitch_deg = std::clamp(pitch_deg - dy_px * sens, -85.0f, 85.0f);
    roll_deg = std::clamp(roll_deg + dx_px * sens, -85.0f, 85.0f);
}

PmodCardTrackedState normalize_pmod_card_state(PmodCardTrackedState s) noexcept {
    auto clamp_f = [](float v, float lo, float hi, float def) noexcept {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
    };
    s.oled_port = (s.oled_port >= 0 && s.oled_port <= 3) ? s.oled_port : -1;
    s.acl_port = (s.acl_port >= 0 && s.acl_port <= 3) ? s.acl_port : -1;
    if (s.oled_port >= 0 && s.acl_port == s.oled_port) s.acl_port = -1;
    s.ssd_port = (s.ssd_port >= 0 && s.ssd_port <= 3) ? s.ssd_port : -1;
    if (s.ssd_port < 0 || !((s.ssd_port == 0 && s.ssd_dual_port == 1) || (s.ssd_port == 2 && s.ssd_dual_port == 3))) {
        s.ssd_dual_port = -1;
    }
    if (s.ssd_port >= 0 && (s.ssd_port == s.oled_port || s.ssd_port == s.acl_port ||
                            (s.ssd_dual_port >= 0 && (s.ssd_dual_port == s.oled_port || s.ssd_dual_port == s.acl_port)))) {
        s.ssd_port = -1; s.ssd_dual_port = -1;
    }
    s.acl_pitch_deg = clamp_f(s.acl_pitch_deg, -85.0f, 85.0f, 0.0f);
    s.acl_roll_deg = clamp_f(s.acl_roll_deg, -85.0f, 85.0f, 0.0f);
    s.acl_yaw_deg = clamp_f(s.acl_yaw_deg, -180.0f, 180.0f, 0.0f);
    s.acl_vib_amp_g = clamp_f(s.acl_vib_amp_g, 0.0f, 16.0f, 0.25f);
    s.acl_vib_freq_hz = clamp_f(s.acl_vib_freq_hz, 0.0f, 500.0f, 12.0f);
    return s;
}

PmodCardTrackedState pmod_card_visual_fallback(bool has_visual_state, const ipc::BoardVisualState& v) noexcept {
    PmodCardTrackedState out{};
    if (!has_visual_state) return out;
    const int vis_oled = ((v.flags & ipc::kVisualFlagOled1Valid) && v.pmod_acl.oled_port <= 3u) ? static_cast<int>(v.pmod_acl.oled_port) : -1;
    const int vis_acl = ((v.flags & ipc::kVisualFlagPmodAclValid) && v.pmod_acl.acl_port <= 3u) ? static_cast<int>(v.pmod_acl.acl_port) : -1;
    if (vis_oled >= 0 && vis_acl >= 0 && vis_oled == vis_acl) return out;
    out.oled_port = vis_oled; out.acl_port = vis_acl;
    if (vis_acl >= 0) {
        out.acl_pitch_deg = static_cast<float>(v.pmod_acl.pitch_cdeg) * 0.01f;
        out.acl_roll_deg = static_cast<float>(v.pmod_acl.roll_cdeg) * 0.01f;
        out.acl_yaw_deg = static_cast<float>(v.pmod_acl.yaw_cdeg) * 0.01f;
        out.acl_free_fall = (v.pmod_acl.flags & ipc::kPmodAclVisualFreeFall) != 0u;
        out.acl_vibration = (v.pmod_acl.flags & ipc::kPmodAclVisualVibration) != 0u;
    }
    if ((v.flags & ipc::kVisualFlagPmodSsdValid) && v.pmod_ssd.port <= 3u) {
        out.ssd_port = static_cast<int>(v.pmod_ssd.port);
        if ((v.pmod_ssd.port == 0u && v.pmod_ssd.dual_port == 1u) || (v.pmod_ssd.port == 2u && v.pmod_ssd.dual_port == 3u)) {
            out.ssd_dual_port = static_cast<int>(v.pmod_ssd.dual_port);
        }
    }
    return normalize_pmod_card_state(out);
}

PmodCardSyncPlan plan_pmod_card_reconnect_sync(
    const PmodCardTrackedState& target, bool ssd_detach, bool acl_oled_detach) noexcept {
    PmodCardSyncPlan p{};
    p.pending_acl_oled = (target.oled_port >= 0 || target.acl_port >= 0) || acl_oled_detach;
    p.pending_ssd = (target.ssd_port >= 0) || ssd_detach;
    p.pending_ssd_pre_detach = p.pending_acl_oled && (target.ssd_port >= 0);
    return p;
}

PmodCardFlushStep next_pmod_card_flush_step(
    bool pending_acl_oled, bool pending_ssd, bool pending_ssd_pre_detach, int target_ssd_port) noexcept {
    if (pending_ssd_pre_detach) return PmodCardFlushStep::ssd_pre_detach;
    if (pending_ssd && target_ssd_port < 0) return PmodCardFlushStep::ssd_detach;
    if (pending_acl_oled) return PmodCardFlushStep::acl_oled;
    if (pending_ssd && target_ssd_port >= 0) return PmodCardFlushStep::ssd_attach;
    return PmodCardFlushStep::none;
}

uint64_t PmodCardCommandTracker::mark_edited(PmodCardCmdScope scope) noexcept {
    if (scope_has_acl_oled(scope)) ++acl_oled_rev_;
    if (scope_has_ssd(scope)) ++ssd_rev_;
    return config_rev();
}

void PmodCardCommandTracker::record_enqueued(const PmodCardTrackedState& state, PmodCardCmdScope scope) {
    queued_.push_back({acl_oled_rev_, ssd_rev_, state, scope});
}

PmodCardRejectionResult PmodCardCommandTracker::on_reply(
    bool accepted, bool again, bool acl_oled_pending_sync, bool ssd_pending_sync,
    const PmodCardTrackedState& visual_fallback_state) noexcept {
    PmodCardRejectionResult out{};
    if (again) return out;
    const bool had_entry = !queued_.empty();
    QueuedPmodCardCmd entry{acl_oled_rev_, ssd_rev_, {}, PmodCardCmdScope::all};
    if (had_entry) { entry = queued_.front(); queued_.pop_front(); }
    const bool more_ao = has_more_queued(PmodCardCmdScope::acl_oled);
    const bool more_ssd = has_more_queued(PmodCardCmdScope::ssd);
    if (pending_acl_oled_rollback_ && acl_oled_rev_ > rejected_acl_oled_rev_) pending_acl_oled_rollback_ = false;
    if (pending_ssd_rollback_ && ssd_rev_ > rejected_ssd_rev_) pending_ssd_rollback_ = false;

    if (accepted) {
        if (had_entry) {
            if (entry.scope == PmodCardCmdScope::all) {
                last_accepted_state_ = normalize_pmod_card_state(entry.state);
            } else {
                PmodCardTrackedState merged = last_accepted_state_.value_or(visual_fallback_state);
                if (entry.scope == PmodCardCmdScope::acl_oled) {
                    const int sp = merged.ssd_port, sdp = merged.ssd_dual_port;
                    merged = entry.state; merged.ssd_port = sp; merged.ssd_dual_port = sdp;
                } else {
                    merged.ssd_port = entry.state.ssd_port; merged.ssd_dual_port = entry.state.ssd_dual_port;
                }
                last_accepted_state_ = normalize_pmod_card_state(merged);
            }
            if (scope_has_acl_oled(entry.scope)) {
                out.acked_acl_oled_detached = (entry.state.oled_port < 0 && entry.state.acl_port < 0);
                out.acked_acl_oled_rev = entry.acl_oled_rev;
                if (pending_acl_oled_rollback_ && entry.acl_oled_rev >= rejected_acl_oled_rev_) pending_acl_oled_rollback_ = false;
            }
            if (scope_has_ssd(entry.scope)) {
                out.acked_ssd = true; out.acked_ssd_detached = (entry.state.ssd_port < 0);
                out.more_ssd_queued = more_ssd; out.acked_ssd_rev = entry.ssd_rev;
                if (pending_ssd_rollback_ && entry.ssd_rev >= rejected_ssd_rev_) pending_ssd_rollback_ = false;
            }
        }
        if (pending_acl_oled_rollback_ && !more_ao && !acl_oled_pending_sync) { out.rollback_acl_oled = true; pending_acl_oled_rollback_ = false; }
        if (pending_ssd_rollback_ && !more_ssd && !ssd_pending_sync) { out.rollback_ssd = true; pending_ssd_rollback_ = false; }
        out.should_rollback = out.rollback_acl_oled || out.rollback_ssd;
        if (out.should_rollback) out.restore_state = last_accepted_state_.value_or(visual_fallback_state);
        return out;
    }

    auto handle_reject = [&](PmodCardCmdScope dom, uint64_t cur_rev, uint64_t ent_rev, bool pending_sync, bool more,
                             bool& pend_rb, uint64_t& rej_rev, bool& rb_out, bool& resync_out) noexcept {
        if (cur_rev <= ent_rev && !pending_sync) {
            if (!more) { pend_rb = false; rb_out = true; }
            else { pend_rb = true; rej_rev = ent_rev; }
        } else if (cur_rev > ent_rev) {
            pend_rb = false;
            if (!has_current_rev_queued(dom)) resync_out = true;
        }
    };
    if (scope_has_acl_oled(entry.scope))
        handle_reject(PmodCardCmdScope::acl_oled, acl_oled_rev_, entry.acl_oled_rev, acl_oled_pending_sync, more_ao,
                      pending_acl_oled_rollback_, rejected_acl_oled_rev_, out.rollback_acl_oled, out.resync_acl_oled);
    if (scope_has_ssd(entry.scope))
        handle_reject(PmodCardCmdScope::ssd, ssd_rev_, entry.ssd_rev, ssd_pending_sync, more_ssd,
                      pending_ssd_rollback_, rejected_ssd_rev_, out.rollback_ssd, out.resync_ssd);
    out.should_rollback = out.rollback_acl_oled || out.rollback_ssd;
    out.request_resync = out.resync_acl_oled || out.resync_ssd;
    if (out.should_rollback) out.restore_state = last_accepted_state_.value_or(visual_fallback_state);
    return out;
}

void PmodCardCommandTracker::reset() noexcept {
    queued_.clear(); last_accepted_state_.reset();
    pending_acl_oled_rollback_ = false; rejected_acl_oled_rev_ = 0u;
    pending_ssd_rollback_ = false; rejected_ssd_rev_ = 0u;
    if (acl_oled_rev_ == 0u) acl_oled_rev_ = 1u;
    if (ssd_rev_ == 0u) ssd_rev_ = 1u;
}

bool PmodCardCommandTracker::has_more_queued(PmodCardCmdScope domain) const noexcept {
    for (const auto& q : queued_)
        if (domain == PmodCardCmdScope::acl_oled ? scope_has_acl_oled(q.scope) : scope_has_ssd(q.scope)) return true;
    return false;
}

bool PmodCardCommandTracker::has_current_rev_queued(PmodCardCmdScope domain) const noexcept {
    for (const auto& q : queued_) {
        if (domain == PmodCardCmdScope::acl_oled) {
            if (scope_has_acl_oled(q.scope) && q.acl_oled_rev == acl_oled_rev_) return true;
        } else if (scope_has_ssd(q.scope) && q.ssd_rev == ssd_rev_) {
            return true;
        }
    }
    return false;
}

} // namespace vzlab::bench::d3d
