#include "bench/3d/scene.hpp"

#include <algorithm>
#include <cmath>

namespace vzlab::bench::d3d {
namespace {

struct PresetDef { Vec3 target; float yaw, pitch, dist, fov; };
constexpr std::array<PresetDef, 5> kPresets{{
    {{  0.0f, 2.0f,   0.0f},   0.0f, 90.0f, 620.0f, 14.0f}, // TopDown
    {{  0.0f, 3.0f,   4.0f},  26.0f, 35.0f, 474.0f, 27.0f}, // IsometricDesk
    {{ -2.0f, 3.5f,  44.0f},   8.0f, 52.0f, 135.0f, 32.0f}, // OledIoCloseUp
    {{-55.0f, 5.0f,  36.0f}, -35.0f, 44.0f, 130.0f, 32.0f}, // PmodEdge
    {{  5.0f, 7.0f, -54.0f},  18.0f, 34.0f, 145.0f, 34.0f}, // EthernetPorts
}};

// Precomputed axis-aligned envelope of all non-PCB board parts + 32 Pmod pins for O(1) miss reject.
const OBB& cached_board_envelope() noexcept {
    static const OBB kEnv = []() noexcept {
        Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        auto grow = [&](const OBB& o) noexcept {
            const Vec3 ex{
                std::abs(o.axis_x.x) * o.half_extents.x + std::abs(o.axis_y.x) * o.half_extents.y + std::abs(o.axis_z.x) * o.half_extents.z,
                std::abs(o.axis_x.y) * o.half_extents.x + std::abs(o.axis_y.y) * o.half_extents.y + std::abs(o.axis_z.y) * o.half_extents.z,
                std::abs(o.axis_x.z) * o.half_extents.x + std::abs(o.axis_y.z) * o.half_extents.y + std::abs(o.axis_z.z) * o.half_extents.z,
            };
            lo = {std::min(lo.x, o.center.x - ex.x), std::min(lo.y, o.center.y - ex.y), std::min(lo.z, o.center.z - ex.z)};
            hi = {std::max(hi.x, o.center.x + ex.x), std::max(hi.y, o.center.y + ex.y), std::max(hi.z, o.center.z + ex.z)};
        };
        const auto& obbs = cached_board_obbs();
        for (std::size_t i = 1u; i < obbs.size(); ++i) grow(obbs[i]);
        for (const auto& pin : cached_pmod_pin_specs()) grow(pin.obb);
        return OBB{(lo + hi) * 0.5f, (hi - lo) * 0.5f, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
    }();
    return kEnv;
}

} // namespace

void OrbitCamera::preset_params(
    CameraPreset preset, Vec3& out_target, float& out_yaw,
    float& out_pitch, float& out_dist, float& out_fov) noexcept {
    const auto idx = static_cast<std::size_t>(preset);
    const PresetDef& p = kPresets[idx < kPresets.size() ? idx : 0u];
    out_target = p.target; out_yaw = p.yaw; out_pitch = p.pitch; out_dist = p.dist; out_fov = p.fov;
}

void OrbitCamera::apply_preset(CameraPreset preset, bool instant) noexcept {
    Vec3 gt{}; float gy{}, gp{}, gd{}, gf{};
    preset_params(preset, gt, gy, gp, gd, gf);
    yaw_vel_deg_s = 0.0f; pitch_vel_deg_s = 0.0f;
    cancel_zoom(); yaw_magnet_active = false;
    if (instant) {
        target = gt; yaw_deg = gy; pitch_deg = gp; distance_mm = gd; fov_deg = gf;
        transitioning = false; transition_elapsed = 0.0f; target_dirty = true;
        return;
    }
    start_target = target; start_yaw_deg = yaw_deg; start_pitch_deg = pitch_deg;
    start_distance_mm = distance_mm; start_fov_deg = fov_deg;
    goal_target = gt;
    goal_yaw_deg = yaw_deg + std::remainder(gy - yaw_deg, 360.0f);
    goal_pitch_deg = gp; goal_distance_mm = gd; goal_fov_deg = gf;
    transitioning = true; transition_elapsed = 0.0f;
}

void OrbitCamera::view_basis(float yaw_deg, float pitch_deg, Vec3& right, Vec3& up, Vec3& fwd) noexcept {
    const float yr = yaw_deg * kDegToRad;
    const float pr = std::clamp(pitch_deg, -kMaxPitchDeg, kMaxPitchDeg) * kDegToRad;
    const float cp = std::cos(pr), sp = std::sin(pr), cy = std::cos(yr), sy = std::sin(yr);
    fwd = {-cp * sy, -sp, -cp * cy};
    right = {cy, 0.0f, -sy};
    up = normalized(cross(right, fwd));
}

Mat4 OrbitCamera::view_from_basis(const Vec3& eye, const Vec3& right, const Vec3& up, const Vec3& fwd) noexcept {
    Mat4 r = Mat4::identity();
    r.at(0, 0) = right.x; r.at(0, 1) = right.y; r.at(0, 2) = right.z; r.at(0, 3) = -dot(right, eye);
    r.at(1, 0) = up.x;    r.at(1, 1) = up.y;    r.at(1, 2) = up.z;    r.at(1, 3) = -dot(up, eye);
    r.at(2, 0) = -fwd.x;  r.at(2, 1) = -fwd.y;  r.at(2, 2) = -fwd.z;  r.at(2, 3) = dot(fwd, eye);
    return r;
}

void OrbitCamera::orbit(float d_yaw_deg, float d_pitch_deg, float dt_hint_s) noexcept {
    transitioning = false; yaw_magnet_active = false;
    const float d_yaw = d_yaw_deg * ((pitch_deg >= kYawMagnetMinPitchDeg) ? 0.5f : 1.0f);
    yaw_deg += d_yaw;
    pitch_deg = std::clamp(pitch_deg + d_pitch_deg, kMinPitchDeg, kMaxPitchDeg);
    const float safe_dt = std::max(dt_hint_s, 1e-3f);
    yaw_vel_deg_s = std::clamp(d_yaw / safe_dt, -480.0f, 480.0f);
    pitch_vel_deg_s = std::clamp(d_pitch_deg / safe_dt, -480.0f, 480.0f);
    target_dirty = true;
}

bool OrbitCamera::release_orbit() noexcept {
    if (pitch_deg < kYawMagnetMinPitchDeg) return false;
    const float goal = std::round(yaw_deg / 90.0f) * 90.0f;
    if (std::abs(goal - yaw_deg) >= kYawMagnetCaptureDeg) return false;
    yaw_vel_deg_s = 0.0f; yaw_magnet_active = true; yaw_magnet_elapsed = 0.0f;
    yaw_magnet_start_deg = yaw_deg; yaw_magnet_goal_deg = goal; target_dirty = true;
    return true;
}

void OrbitCamera::pan(float dx_right_mm, float dz_forward_mm) noexcept {
    transitioning = false;
    const Vec3 prev = target;
    const float yr = yaw_deg * kDegToRad;
    const float cy = std::cos(yr), sy = std::sin(yr);
    target += Vec3{cy, 0.0f, -sy} * dx_right_mm + Vec3{-sy, 0.0f, -cy} * dz_forward_mm;
    target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
    target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
    if (std::abs(target.x - prev.x) > 1e-6f || std::abs(target.y - prev.y) > 1e-6f || std::abs(target.z - prev.z) > 1e-6f) {
        target_dirty = true;
    }
}

float OrbitCamera::mm_per_pixel(float viewport_h_px) const noexcept {
    return 2.0f * distance_mm * std::tan(fov_deg * 0.5f * kDegToRad) / std::max(viewport_h_px, 1.0f);
}

void OrbitCamera::pan_screen(float drag_dx_px, float drag_dy_px, float viewport_h_px) noexcept {
    const float mm_px = mm_per_pixel(viewport_h_px);
    const float sin_p = std::max(std::sin(std::clamp(pitch_deg, 0.0f, 90.0f) * kDegToRad), 0.25f);
    pan(-drag_dx_px * mm_px, drag_dy_px * mm_px / sin_p);
}

void OrbitCamera::zoom(float wheel_steps, const Vec3* pivot, bool instant) noexcept {
    transitioning = false;
    const float base = zoom_tracking ? zoom_goal_mm : distance_mm;
    zoom_goal_mm = std::clamp(base * std::pow(kZoomPerNotch, wheel_steps), kMinDistanceMm, kMaxDistanceMm);
    zoom_tracking = true;
    zoom_has_pivot = (pivot != nullptr);
    if (pivot != nullptr) {
        zoom_pivot = {std::clamp(pivot->x, -kPanLimitX, kPanLimitX),
                      std::clamp(pivot->y, -20.0f, 80.0f),
                      std::clamp(pivot->z, -kPanLimitZ, kPanLimitZ)};
    }
    if (instant) { apply_zoom_distance(zoom_goal_mm); cancel_zoom(); }
}

Vec3 OrbitCamera::position() const noexcept {
    const float yr = yaw_deg * kDegToRad, pr = pitch_deg * kDegToRad;
    const float cp = std::cos(pr), sp = std::sin(pr);
    return target + Vec3{cp * std::sin(yr) * distance_mm, sp * distance_mm, cp * std::cos(yr) * distance_mm};
}

void OrbitCamera::compute_matrices(float aspect, Mat4& out_view, Mat4& out_proj, Vec3& out_eye) const noexcept {
    const float safe_aspect = (aspect > 1e-4f) ? aspect : 1.0f;
    out_eye = position();
    Vec3 right{}, up{}, fwd{};
    view_basis(yaw_deg, pitch_deg, right, up, fwd);
    out_view = view_from_basis(out_eye, right, up, fwd);
    if (ortho_mode) {
        const float hh = distance_mm * std::tan(fov_deg * 0.5f * kDegToRad);
        out_proj = Mat4::ortho(-hh * safe_aspect, hh * safe_aspect, -hh, hh, 5.0f, 4500.0f);
    } else {
        out_proj = Mat4::perspective(fov_deg * kDegToRad, safe_aspect, 5.0f, 4500.0f);
    }
}

// Exact analytical closed-form O(N) single-pass camera-space framing solver.
// Separating the linear perspective inequalities in camera-plane target (alpha, beta) and
// distance d decouples max_i and min_j identically for both perspective and orthographic modes.
FramingSolution OrbitCamera::solve_framing(
    const Vec3* pts, std::size_t count, float yaw, float pitch, float fov, bool ortho,
    const Rect& vp, const Rect& safe_vp, float margin_frac, const FramingInsets& insets) noexcept {
    FramingSolution out{};
    if (pts == nullptr || count == 0u || !(vp.w > 1.0f) || !(vp.h > 1.0f) ||
        !(safe_vp.w > 1.0f) || !(safe_vp.h > 1.0f) || !std::isfinite(fov) || fov <= 1.0f) {
        return out;
    }
    const float m = std::clamp(std::isfinite(margin_frac) ? margin_frac : 0.06f, 0.0f, 0.3f);
    const float cx = safe_vp.x + safe_vp.w * 0.5f;
    const float cy = safe_vp.y + safe_vp.h * 0.5f;
    const float lim_l = safe_vp.x + std::max(0.0f, insets.left) + m * safe_vp.w - cx;
    const float lim_r = safe_vp.x + safe_vp.w - std::max(0.0f, insets.right) - m * safe_vp.w - cx;
    const float lim_t = safe_vp.y + std::max(0.0f, insets.top) + m * safe_vp.h - cy;
    const float lim_b = safe_vp.y + safe_vp.h - std::max(0.0f, insets.bottom) - m * safe_vp.h - cy;
    if ((lim_r - lim_l) < 8.0f || (lim_b - lim_t) < 8.0f) return out;

    Vec3 right{}, up{}, fwd{};
    view_basis(yaw, pitch, right, up, fwd);
    const float inv_k = std::tan(fov * 0.5f * kDegToRad) / (vp.h * 0.5f);
    const float lK = lim_l * inv_k, rK = lim_r * inv_k;
    const float tK = lim_t * inv_k, bK = lim_b * inv_k;
    const float z_scale = ortho ? 0.0f : 1.0f;

    Vec3 lo = pts[0], hi = pts[0];
    float max_xr = -1e30f, min_xl = 1e30f, max_yt = -1e30f, min_yb = 1e30f, min_z = 1e30f;
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3& p = pts[i];
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        const float x = dot(p, right);
        const float y = dot(p, up);
        const float z = dot(p, fwd) * z_scale;
        max_xr = std::max(max_xr, x - rK * z);
        min_xl = std::min(min_xl, x - lK * z);
        max_yt = std::max(max_yt, y + tK * z);
        min_yb = std::min(min_yb, y + bK * z);
        min_z = std::min(min_z, z);
    }

    const float cf = dot((lo + hi) * 0.5f, fwd);
    const float z_off = cf * z_scale;
    max_xr += rK * z_off;
    min_xl += lK * z_off;
    max_yt -= tK * z_off;
    min_yb -= bK * z_off;
    min_z -= z_off;

    const float d_x = (max_xr - min_xl) / (rK - lK);
    const float d_y = (max_yt - min_yb) / (bK - tK);
    const float d_near = ortho ? kMinDistanceMm : (6.0f - min_z);
    const float dist = std::max({kMinDistanceMm, d_near, d_x, d_y});
    if (!std::isfinite(dist) || dist < kMinDistanceMm || dist > kMaxDistanceMm) return out;

    const float alpha = 0.5f * ((max_xr - rK * dist) + (min_xl - lK * dist));
    const float beta  = 0.5f * ((max_yt + tK * dist) + (min_yb + bK * dist));
    const Vec3 tgt = right * alpha + up * beta + fwd * cf;
    if (!std::isfinite(tgt.x) || !std::isfinite(tgt.y) || !std::isfinite(tgt.z)) return out;

    out.target = tgt;
    out.distance_mm = dist;
    out.ok = true;
    return out;
}

bool OrbitCamera::frame_points(
    const Vec3* pts, std::size_t count, const Rect& vp, const Rect& safe_vp,
    bool instant, float margin_frac, const FramingInsets& insets) noexcept {
    const float yaw = transitioning ? goal_yaw_deg : yaw_deg;
    const float pitch = transitioning ? goal_pitch_deg : pitch_deg;
    const float fov = transitioning ? goal_fov_deg : fov_deg;
    const FramingSolution sol = solve_framing(pts, count, yaw, pitch, fov, ortho_mode, vp, safe_vp, margin_frac, insets);
    if (!sol.ok) return false;
    yaw_vel_deg_s = 0.0f; pitch_vel_deg_s = 0.0f;
    cancel_zoom(); yaw_magnet_active = false;
    if (instant) {
        target = sol.target; yaw_deg = yaw; pitch_deg = pitch; fov_deg = fov; distance_mm = sol.distance_mm;
        transitioning = false; transition_elapsed = 0.0f; target_dirty = true;
        return true;
    }
    start_target = target; start_yaw_deg = yaw_deg; start_pitch_deg = pitch_deg;
    start_distance_mm = distance_mm; start_fov_deg = fov_deg;
    goal_target = sol.target; goal_yaw_deg = yaw; goal_pitch_deg = pitch;
    goal_distance_mm = sol.distance_mm; goal_fov_deg = fov;
    transitioning = true; transition_elapsed = 0.0f;
    return true;
}

bool OrbitCamera::step(float dt_s) noexcept {
    const bool was_dirty = target_dirty;
    target_dirty = false;
    if (dt_s <= 0.0f) {
        return was_dirty || transitioning || zoom_tracking || yaw_magnet_active ||
               std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f;
    }
    const float dt = std::min(dt_s, 0.25f);
    bool moving = was_dirty;

    if (transitioning) {
        transition_elapsed += dt;
        const float raw = std::clamp(transition_elapsed / transition_duration, 0.0f, 1.0f);
        const float t = raw * raw * (3.0f - 2.0f * raw);
        target = lerp(start_target, goal_target, t);
        yaw_deg = start_yaw_deg + (goal_yaw_deg - start_yaw_deg) * t;
        pitch_deg = start_pitch_deg + (goal_pitch_deg - start_pitch_deg) * t;
        distance_mm = start_distance_mm + (goal_distance_mm - start_distance_mm) * t;
        fov_deg = start_fov_deg + (goal_fov_deg - start_fov_deg) * t;
        if (raw >= 1.0f) transitioning = false;
        moving = true;
    }
    if (std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f) {
        yaw_deg += yaw_vel_deg_s * dt;
        pitch_deg = std::clamp(pitch_deg + pitch_vel_deg_s * dt, kMinPitchDeg, kMaxPitchDeg);
        const float damp = std::exp(-11.0f * dt);
        yaw_vel_deg_s *= damp; pitch_vel_deg_s *= damp;
        if (std::abs(yaw_vel_deg_s) <= 0.05f) yaw_vel_deg_s = 0.0f;
        if (std::abs(pitch_vel_deg_s) <= 0.05f) pitch_vel_deg_s = 0.0f;
        moving = true;
    }
    if (yaw_magnet_active) {
        yaw_magnet_elapsed += dt;
        const float raw = std::clamp(yaw_magnet_elapsed / kYawMagnetDurationS, 0.0f, 1.0f);
        const float t = raw * raw * (3.0f - 2.0f * raw);
        yaw_deg = yaw_magnet_start_deg + (yaw_magnet_goal_deg - yaw_magnet_start_deg) * t;
        if (raw >= 1.0f) { yaw_deg = yaw_magnet_goal_deg; yaw_magnet_active = false; }
        moving = true;
    }
    if (zoom_tracking) {
        const float k = 1.0f - std::exp(-20.0f * dt);
        float next = std::exp(std::lerp(std::log(std::max(distance_mm, 1.0f)), std::log(std::max(zoom_goal_mm, 1.0f)), k));
        const bool done = std::abs(std::log(next / zoom_goal_mm)) < 1e-3f;
        if (done) next = zoom_goal_mm;
        apply_zoom_distance(next);
        if (done) { zoom_tracking = false; zoom_has_pivot = false; }
        moving = true;
    }
    return moving;
}

void OrbitCamera::apply_zoom_distance(float new_distance_mm) noexcept {
    const float prev = distance_mm;
    distance_mm = new_distance_mm;
    if (zoom_has_pivot && prev > 1e-3f) {
        target += (zoom_pivot - target) * (1.0f - new_distance_mm / prev);
        target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
        target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
        target_dirty = true;
    }
}

std::size_t collect_board_framing_points(
    const PmodCardsRenderState& cards,
    std::array<Vec3, kBoardFramingMaxPoints>& out) noexcept {
    std::size_t n = 0u;
    auto add_obb = [&](const OBB& o) noexcept {
        for (int s = 0; s < 8 && n < out.size(); ++s) {
            const float sx = (s & 4) ? o.half_extents.x : -o.half_extents.x;
            const float sy = (s & 2) ? o.half_extents.y : -o.half_extents.y;
            const float sz = (s & 1) ? o.half_extents.z : -o.half_extents.z;
            out[n++] = o.center + o.axis_x * sx + o.axis_y * sy + o.axis_z * sz;
        }
    };
    for (const auto& obb : cached_board_obbs()) add_obb(obb);
    if (const auto tf = pmod_oled_card_transform(cards.oled_port)) add_obb(tf->obb);
    if (const auto tf = pmod_acl_card_transform(cards.acl_port, cards.acl_pitch_deg, cards.acl_roll_deg)) add_obb(tf->obb);
    if (const auto tf = pmod_ssd_card_transform(cards.ssd_port)) add_obb(tf->obb);
    return n;
}

BenchScene::BenchScene() noexcept {
    for (auto& s : switch_springs_) { s.pos = 2.1f; s.vel = 0.0f; }
    for (auto& b : button_springs_) { b.pos = 0.0f; b.vel = 0.0f; }
    power_spring_ = {kPowerSliderOnMm, 0.0f};
}

void BenchScene::set_hovered(std::optional<PickHit> hit) noexcept {
    if (!same_hit(hovered_, hit)) { hovered_ = hit; dirty_ = true; }
}

void BenchScene::set_selected(std::optional<PickHit> hit) noexcept {
    if (!same_hit(selected_, hit)) { selected_ = hit; dirty_ = true; }
}

bool BenchScene::frame_board_to_viewport(
    const Rect& safe_vp, const Rect& full_vp, const PmodCardsRenderState& cards,
    bool instant, const FramingInsets& insets, float margin_frac) noexcept {
    std::array<Vec3, kBoardFramingMaxPoints> pts{};
    const std::size_t n = collect_board_framing_points(cards, pts);
    const bool ok = camera_.frame_points(pts.data(), n, full_vp, safe_vp, instant, margin_frac, insets);
    if (ok) dirty_ = true;
    return ok;
}

Ray BenchScene::make_pick_ray(
    float mouse_x, float mouse_y, const Rect& vp, const std::optional<Rect>& safe_vp) const noexcept {
    float ndc_cx = 0.0f, ndc_cy = 0.0f;
    if (safe_vp && safe_vp->w > 1e-4f && safe_vp->h > 1e-4f) {
        const float cx = ((safe_vp->x + 0.5f * safe_vp->w - vp.x) / vp.w) * 2.0f - 1.0f;
        const float cy = 1.0f - ((safe_vp->y + 0.5f * safe_vp->h - vp.y) / vp.h) * 2.0f;
        if (std::abs(cx) >= 1e-4f || std::abs(cy) >= 1e-4f) { ndc_cx = cx; ndc_cy = cy; }
    }
    const float nx = 2.0f * (mouse_x - vp.x) / vp.w - 1.0f - ndc_cx;
    const float ny = 1.0f - 2.0f * (mouse_y - vp.y) / vp.h - ndc_cy;
    const float aspect = vp.w / vp.h;
    const float tan_h = std::tan(camera_.fov_deg * 0.5f * kDegToRad);
    Vec3 right{}, up{}, fwd{};
    OrbitCamera::view_basis(camera_.yaw_deg, camera_.pitch_deg, right, up, fwd);
    const Vec3 eye = camera_.position();
    if (camera_.ortho_mode) {
        const float hh = camera_.distance_mm * tan_h;
        return {eye + fwd * 5.0f + right * (nx * hh * aspect) + up * (ny * hh), fwd};
    }
    const Vec3 ray_v = fwd + right * (nx * tan_h * aspect) + up * (ny * tan_h);
    return {eye + ray_v * 5.0f, normalized(ray_v)};
}

std::optional<PickHit> BenchScene::pick_ray(const Ray& ray, const PmodCardsRenderState& cards) const noexcept {
    std::optional<PickHit> best_board;
    if (intersect_ray_obb(ray, cached_board_envelope()).has_value()) {
        std::optional<PickHit> best_pin;
        for (const auto& pin : cached_pmod_pin_specs()) {
            if (const auto t = intersect_ray_obb(ray, pin.obb)) {
                if (!best_pin || *t < best_pin->distance) {
                    best_pin = PickHit{PickHit::Kind::PmodPin, pin.net_id, *t, ray.origin + ray.dir * (*t)};
                }
            }
        }
        std::optional<PickHit> best_part;
        const auto& obbs = cached_board_obbs();
        for (std::size_t i = 1u; i < kBoardParts.size(); ++i) {
            if (const auto t = intersect_ray_obb(ray, obbs[i])) {
                if (!best_part || *t < best_part->distance) {
                    best_part = PickHit{PickHit::Kind::Part, kBoardParts[i].id, *t, ray.origin + ray.dir * (*t)};
                }
            }
        }
        if (best_pin) {
            if (!best_part) {
                best_board = best_pin;
            } else {
                const PartSpec* hp = find_part_by_id(best_part->id);
                best_board = (hp != nullptr && hp->kind == PartKind::PmodHeader2x6)
                    ? best_pin
                    : ((best_pin->distance <= best_part->distance) ? best_pin : best_part);
            }
        } else {
            best_board = best_part;
        }
    }
    if (cards.oled_port >= 0 || cards.acl_port >= 0 || cards.ssd_port >= 0) {
        PmodCardHit ch{};
        if (pick_pmod_cards(ray.origin, ray.dir, cards.oled_port, cards.acl_port,
                            cards.acl_pitch_deg, cards.acl_roll_deg, ch, cards.ssd_port)) {
            if (!best_board || ch.t_hit <= best_board->distance) {
                return PickHit{PickHit::Kind::PmodCard, ch.part_id, ch.t_hit, ch.world_pos, ch.part_id, static_cast<int>(ch.port)};
            }
        }
    }
    return best_board;
}

std::optional<PickHit> BenchScene::pick(
    float mouse_x, float mouse_y, const Rect& vp, std::optional<Rect> safe_vp,
    const PmodCardsRenderState* cards_override) const noexcept {
    if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mouse_x, mouse_y)) return std::nullopt;
    const Ray ray = make_pick_ray(mouse_x, mouse_y, vp, safe_vp);
    return pick_ray(ray, cards_override != nullptr ? *cards_override : last_input_.pmod_cards);
}

std::optional<Vec3> BenchScene::cursor_pivot(
    float mouse_x, float mouse_y, const Rect& vp, std::optional<Rect> safe_vp) const noexcept {
    if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mouse_x, mouse_y)) return std::nullopt;
    const Ray ray = make_pick_ray(mouse_x, mouse_y, vp, safe_vp);
    if (const auto hit = pick_ray(ray, last_input_.pmod_cards)) return hit->hit_mm;
    if (std::abs(ray.dir.y) < 1e-5f) return std::nullopt;
    const float t = (kBoardThicknessMm - ray.origin.y) / ray.dir.y;
    return (t > 0.0f) ? std::optional<Vec3>(ray.origin + ray.dir * t) : std::nullopt;
}

SceneFrame BenchScene::step(
    const SceneInput& in, const Rect& vp, float dt_s, bool external_dirty, std::optional<Rect> safe_vp) {
    SceneFrame frame{};
    const bool cam_moving = camera_.step(dt_s);
    const float aspect = (vp.h > 1e-4f) ? (vp.w / vp.h) : 1.0f;
    camera_.compute_matrices(aspect, frame.view, frame.proj, frame.camera_pos);
    frame.proj = apply_safe_viewport_offset(frame.proj, vp, safe_vp);
    frame.view_proj = frame.proj * frame.view;
    frame.inv_view_proj = Mat4::inverse(frame.view_proj);
    frame.ortho_mode = camera_.ortho_mode;
    frame.hovered = hovered_;
    frame.selected = selected_;
    frame.camera_yaw_deg = camera_.yaw_deg;
    frame.camera_pitch_deg = camera_.pitch_deg;

    bool springs_moving = false;
    frame.dynamic_parts.reserve(18u);

    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::SlideSwitch && part.interactive && part.bit_index >= 0 && part.bit_index < 8) {
            const auto bit = static_cast<unsigned>(part.bit_index);
            const float tgt = (((in.switches_val >> bit) & 1u) != 0u) ? -2.1f : 2.1f;
            auto& sp = switch_springs_[bit];
            sp.step(tgt, dt_s, 46.0f);
            springs_moving |= !sp.settled(tgt);
            frame.dynamic_parts.push_back({part.id, Mat4::translate({part.center_mm.x, kBoardThicknessMm + 3.45f, part.center_mm.z + sp.pos})});
        }
    }
    if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
        const float tgt = in.board_power_on ? kPowerSliderOnMm : kPowerSliderOffMm;
        power_spring_.step(tgt, dt_s, 46.0f);
        springs_moving |= !power_spring_.settled(tgt);
        frame.dynamic_parts.push_back({pwr->id, Mat4::translate({pwr->center_mm.x + power_spring_.pos, kBoardThicknessMm + 3.55f, pwr->center_mm.z})});
    }
    for (const auto& part : kBoardParts) {
        if (part.kind == PartKind::TactButton && part.bit_index >= 0 &&
            static_cast<std::size_t>(part.bit_index) < button_springs_.size()) {
            const auto bit = static_cast<unsigned>(part.bit_index);
            const float tgt = (((in.buttons_val >> bit) & 1u) != 0u) ? 0.75f : 0.0f;
            auto& sp = button_springs_[bit];
            sp.step(tgt, dt_s, 48.0f);
            springs_moving |= !sp.settled(tgt);
            frame.dynamic_parts.push_back({part.id, Mat4::translate({part.center_mm.x, kBoardThicknessMm + 2.95f - sp.pos, part.center_mm.z})});
        }
    }

    struct LedPalette { uint8_t on_r, on_g, on_b, off_r, off_g, off_b; };
    static constexpr std::array<LedPalette, 12> kLedPal{{
        {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24},
        {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24}, {45, 255, 95, 18, 45, 24},
        {45, 255, 85, 20, 40, 24}, {50, 175, 255, 20, 35, 52}, {45, 255, 95, 18, 45, 24}, {255, 190, 40, 48, 36, 14},
    }};
    const bool led_net_fault = (in.fault_mask_64 & (1ULL << 18u)) != 0u;
    const std::array<bool, 4> status_on{in.power_good, in.done_led, in.eth_link, in.eth_act};
    for (unsigned ch = 0u; ch < 12u; ++ch) {
        const auto& pal = kLedPal[ch];
        const bool is_user = ch < 8u;
        const bool is_x = (in.has_visual_state && ((in.led_x_mask >> ch) & 1u)) || (is_user && ((in.leds_x >> ch) & 1u));
        const bool is_z = (in.has_visual_state && ((in.led_z_mask >> ch) & 1u)) || (is_user && ((in.leds_z >> ch) & 1u));
        const bool is_f = (in.has_visual_state && ((in.led_fault_mask >> ch) & 1u)) || (is_user && led_net_fault);
        const float duty = in.has_visual_state
            ? std::clamp(in.led_duty[ch], 0.0f, 1.0f)
            : ((is_user ? (((in.leds_val >> ch) & 1u) != 0u) : status_on[ch - 8u]) ? 1.0f : 0.0f);
        if (is_x)        frame.leds[ch] = {255u, 185u, 30u, 0.75f, true, false, is_f};
        else if (is_z)   frame.leds[ch] = {90u, 175u, 255u, 0.50f, false, true, is_f};
        else if (duty > 1e-4f) frame.leds[ch] = {pal.on_r, pal.on_g, pal.on_b, duty, false, false, is_f};
        else             frame.leds[ch] = {pal.off_r, pal.off_g, pal.off_b, 0.0f, false, false, is_f};
    }

    frame.has_pmod_visual = in.has_pmod_visual;
    frame.show_pin_overlays = in.show_pin_overlays;
    frame.pmod_pins = in.pmod_pins;
    frame.probed_pmod_mask = in.probed_pmod_mask;
    frame.pmod_cards = in.pmod_cards;
    if (in.cross_highlight_net.has_value()) {
        const uint32_t net = *in.cross_highlight_net;
        if (net >= ipc::kPmodBaseNetId && net < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
            frame.cross_highlight_pmod_index = static_cast<uint8_t>(net - ipc::kPmodBaseNetId);
        } else {
            auto set_r = [&](uint16_t a, uint16_t b) noexcept { frame.cross_highlight_part_min = a; frame.cross_highlight_part_max = b; };
            if (net == 16u) set_r(1u, 8u);
            else if (net == 18u) set_r(9u, 16u);
            else if (net == 17u) set_r(18u, 22u);
            else if (net == 0u)  set_r(50u, 50u);
            else if (net >= 21u && net <= 25u) set_r(29u, 29u);
            else if (net == 10u || net == 11u || net == 26u) set_r(30u, 30u);
        }
    }
    if (in.cross_highlight_part_min && in.cross_highlight_part_max &&
        *in.cross_highlight_part_min <= *in.cross_highlight_part_max && *in.cross_highlight_part_max < 0xFFFFu) {
        frame.cross_highlight_part_min = static_cast<uint16_t>(*in.cross_highlight_part_min);
        frame.cross_highlight_part_max = static_cast<uint16_t>(*in.cross_highlight_part_max);
    }

    const bool input_changed = !(in == last_input_);
    last_input_ = in;
    springs_moving_ = springs_moving;
    frame.needs_redraw = external_dirty || dirty_ || cam_moving || springs_moving || input_changed;
    dirty_ = false;
    return frame;
}

Mat4 BenchScene::apply_safe_viewport_offset(const Mat4& proj, const Rect& vp, const std::optional<Rect>& safe_vp) noexcept {
    if (!safe_vp || vp.w <= 1e-4f || vp.h <= 1e-4f || safe_vp->w <= 1e-4f || safe_vp->h <= 1e-4f) return proj;
    const float ndc_cx = ((safe_vp->x + 0.5f * safe_vp->w - vp.x) / vp.w) * 2.0f - 1.0f;
    const float ndc_cy = 1.0f - ((safe_vp->y + 0.5f * safe_vp->h - vp.y) / vp.h) * 2.0f;
    if (std::abs(ndc_cx) < 1e-4f && std::abs(ndc_cy) < 1e-4f) return proj;
    return Mat4::translate({ndc_cx, ndc_cy, 0.0f}) * proj;
}

bool BenchScene::same_hit(const std::optional<PickHit>& a, const std::optional<PickHit>& b) noexcept {
    if (a.has_value() != b.has_value()) return false;
    if (!a.has_value()) return true;
    return a->kind == b->kind && a->id == b->id && a->card_part_id == b->card_part_id && a->card_port == b->card_port;
}

} // namespace vzlab::bench::d3d
