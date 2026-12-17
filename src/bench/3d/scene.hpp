#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

enum class CameraPreset : uint8_t {
    TopDown = 0,
    IsometricDesk = 1,
    OledIoCloseUp = 2,
    PmodEdge = 3,
    EthernetPorts = 4,
};

// Extra pixel keep-outs inside the safe viewport (e.g. the bottom-left Camera Dock).
struct FramingInsets {
    float left{0.0f};
    float top{0.0f};
    float right{0.0f};
    float bottom{0.0f};
};

struct FramingSolution {
    Vec3 target{};
    float distance_mm{0.0f};
    bool ok{false};
};

struct OrbitCamera {
    // Zoom range (shared with solve_framing so a framed shot never snaps inward on first scroll).
    static constexpr float kMinDistanceMm = 40.0f;
    static constexpr float kMaxDistanceMm = 1600.0f;
    // Logarithmic zoom: every wheel notch scales the distance by this factor (~15 %).
    static constexpr float kZoomPerNotch = 0.85f;
    // Orbit pitch limits; 90 deg is exactly top-down (the view basis is singularity-free there).
    static constexpr float kMinPitchDeg = 8.0f;
    static constexpr float kMaxPitchDeg = 90.0f;
    // Plan-view yaw magnet: slow horizontal drag + settle to the nearest 90 deg.
    static constexpr float kYawMagnetMinPitchDeg = 80.0f;
    static constexpr float kYawMagnetCaptureDeg = 8.0f;
    static constexpr float kYawMagnetDurationS = 0.15f;
    // Pan clamps (world mm).
    static constexpr float kPanLimitX = 140.0f;
    static constexpr float kPanLimitZ = 120.0f;

    Vec3 target{0.0f, 2.0f, 0.0f};
    float yaw_deg{0.0f};
    float pitch_deg{90.0f};
    float distance_mm{620.0f};
    float fov_deg{14.0f};
    bool ortho_mode{false};

    float yaw_vel_deg_s{0.0f};
    float pitch_vel_deg_s{0.0f};
    bool target_dirty{false};

    // Cursor-anchored logarithmic zoom.
    bool zoom_tracking{false};
    float zoom_goal_mm{620.0f};
    Vec3 zoom_pivot{};
    bool zoom_has_pivot{false};

    // Plan-view yaw magnet.
    bool yaw_magnet_active{false};
    float yaw_magnet_elapsed{0.0f};
    float yaw_magnet_start_deg{0.0f};
    float yaw_magnet_goal_deg{0.0f};

    bool transitioning{false};
    float transition_elapsed{0.0f};
    float transition_duration{0.25f};
    Vec3 start_target{};
    float start_yaw_deg{};
    float start_pitch_deg{};
    float start_distance_mm{};
    float start_fov_deg{};
    Vec3 goal_target{};
    float goal_yaw_deg{};
    float goal_pitch_deg{};
    float goal_distance_mm{};
    float goal_fov_deg{};

    static void preset_params(
        CameraPreset preset,
        Vec3& out_target,
        float& out_yaw,
        float& out_pitch,
        float& out_dist,
        float& out_fov) noexcept {
        switch (preset) {
        case CameraPreset::TopDown:
            out_target = {0.0f, 2.0f, 0.0f};
            out_yaw = 0.0f;
            out_pitch = 90.0f;
            out_dist = 620.0f;
            out_fov = 14.0f; // ~30 % less connector splay than the old 20 deg plan view
            break;
        case CameraPreset::IsometricDesk:
            out_target = {0.0f, 3.0f, 4.0f};
            out_yaw = 26.0f;
            out_pitch = 35.0f;
            out_dist = 474.0f;
            out_fov = 27.0f;
            break;
        case CameraPreset::OledIoCloseUp:
            out_target = {-2.0f, 3.5f, 44.0f};
            out_yaw = 8.0f;
            out_pitch = 52.0f;
            out_dist = 135.0f;
            out_fov = 32.0f;
            break;
        case CameraPreset::PmodEdge:
            out_target = {-55.0f, 5.0f, 36.0f};
            out_yaw = -35.0f;
            out_pitch = 44.0f;
            out_dist = 130.0f;
            out_fov = 32.0f;
            break;
        case CameraPreset::EthernetPorts:
            out_target = {5.0f, 7.0f, -54.0f};
            out_yaw = 18.0f;
            out_pitch = 34.0f;
            out_dist = 145.0f;
            out_fov = 34.0f;
            break;
        }
    }

    void apply_preset(CameraPreset preset, bool instant = false) noexcept {
        Vec3 gt{};
        float gy{}, gp{}, gd{}, gf{};
        preset_params(preset, gt, gy, gp, gd, gf);
        yaw_vel_deg_s = 0.0f;
        pitch_vel_deg_s = 0.0f;
        cancel_zoom();
        yaw_magnet_active = false;
        if (instant) {
            target = gt;
            yaw_deg = gy;
            pitch_deg = gp;
            distance_mm = gd;
            fov_deg = gf;
            transitioning = false;
            transition_elapsed = 0.0f;
            target_dirty = true;
            return;
        }
        start_target = target;
        start_yaw_deg = yaw_deg;
        start_pitch_deg = pitch_deg;
        start_distance_mm = distance_mm;
        start_fov_deg = fov_deg;

        goal_target = gt;
        // Shortest angular delta for yaw
        float diff = std::fmod(gy - yaw_deg + 540.0f, 360.0f) - 180.0f;
        goal_yaw_deg = yaw_deg + diff;
        goal_pitch_deg = gp;
        goal_distance_mm = gd;
        goal_fov_deg = gf;
        transitioning = true;
        transition_elapsed = 0.0f;
    }

    // Singularity-free camera basis: right = (cos y, 0, -sin y), up = right x fwd. Well defined at
    // exactly pitch = 90 deg, where look_at() with a world-up vector degenerates.
    static void view_basis(float yaw_deg, float pitch_deg, Vec3& right, Vec3& up, Vec3& fwd) noexcept {
        const float yr = yaw_deg * kDegToRad;
        const float pr = std::clamp(pitch_deg, -kMaxPitchDeg, kMaxPitchDeg) * kDegToRad;
        const Vec3 back{std::cos(pr) * std::sin(yr), std::sin(pr), std::cos(pr) * std::cos(yr)};
        fwd = back * -1.0f;
        right = Vec3{std::cos(yr), 0.0f, -std::sin(yr)};
        up = normalized(cross(right, fwd));
    }

    static Mat4 view_from_basis(const Vec3& eye, const Vec3& right, const Vec3& up, const Vec3& fwd) noexcept {
        Mat4 r = Mat4::identity();
        r.at(0, 0) = right.x;
        r.at(0, 1) = right.y;
        r.at(0, 2) = right.z;
        r.at(1, 0) = up.x;
        r.at(1, 1) = up.y;
        r.at(1, 2) = up.z;
        r.at(2, 0) = -fwd.x;
        r.at(2, 1) = -fwd.y;
        r.at(2, 2) = -fwd.z;
        r.at(0, 3) = -dot(right, eye);
        r.at(1, 3) = -dot(up, eye);
        r.at(2, 3) = dot(fwd, eye);
        return r;
    }

    // True while the camera still has motion to render (zoom smoothing, yaw magnet, glide, a
    // preset transition or a pending target / orbit change). Drives render-on-demand wake-ups.
    bool is_animating() const noexcept {
        return target_dirty || transitioning || zoom_tracking || yaw_magnet_active ||
               std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f;
    }

    void orbit(float d_yaw_deg, float d_pitch_deg, float dt_hint_s = 0.016f) noexcept {
        transitioning = false;
        yaw_magnet_active = false;
        // Near plan view a horizontal drag spins the board in-plane: slow it down.
        const float d_yaw = d_yaw_deg * ((pitch_deg >= kYawMagnetMinPitchDeg) ? 0.5f : 1.0f);
        yaw_deg += d_yaw;
        pitch_deg = std::clamp(pitch_deg + d_pitch_deg, kMinPitchDeg, kMaxPitchDeg);
        const float safe_dt = std::max(dt_hint_s, 1e-3f);
        yaw_vel_deg_s = std::clamp(d_yaw / safe_dt, -480.0f, 480.0f);
        pitch_vel_deg_s = std::clamp(d_pitch_deg / safe_dt, -480.0f, 480.0f);
        target_dirty = true;
    }

    // Drag released. In the plan view a yaw within 8 deg of a cardinal direction springs to it
    // over 150 ms. Returns true when the magnet engaged (callers skip it in deterministic runs).
    bool release_orbit() noexcept {
        if (pitch_deg < kYawMagnetMinPitchDeg) {
            return false;
        }
        const float goal = std::round(yaw_deg / 90.0f) * 90.0f;
        if (std::abs(goal - yaw_deg) >= kYawMagnetCaptureDeg) {
            return false;
        }
        yaw_vel_deg_s = 0.0f;
        yaw_magnet_active = true;
        yaw_magnet_elapsed = 0.0f;
        yaw_magnet_start_deg = yaw_deg;
        yaw_magnet_goal_deg = goal;
        target_dirty = true;
        return true;
    }

    void pan(float dx_right_mm, float dz_forward_mm) noexcept {
        transitioning = false;
        const Vec3 prev_target = target;
        const float yr = yaw_deg * kDegToRad;
        const Vec3 right{std::cos(yr), 0.0f, -std::sin(yr)};
        const Vec3 forward{-std::sin(yr), 0.0f, -std::cos(yr)};
        target += right * dx_right_mm + forward * dz_forward_mm;
        target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
        target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
        if (std::abs(target.x - prev_target.x) > 1e-6f ||
            std::abs(target.y - prev_target.y) > 1e-6f ||
            std::abs(target.z - prev_target.z) > 1e-6f) {
            target_dirty = true;
        }
    }

    // World mm per screen pixel at the target depth (perspective and ortho share this scale).
    float mm_per_pixel(float viewport_h_px) const noexcept {
        return 2.0f * distance_mm * std::tan(fov_deg * 0.5f * kDegToRad) / std::max(viewport_h_px, 1.0f);
    }

    // Grab-hand pan: the board follows the cursor ~1:1 on both axes. Dragging right moves the
    // board right; dragging down moves the board down (the ground plane is foreshortened by
    // sin(pitch) vertically, so the forward travel is compensated).
    void pan_screen(float drag_dx_px, float drag_dy_px, float viewport_h_px) noexcept {
        const float mm_px = mm_per_pixel(viewport_h_px);
        const float sin_p = std::max(std::sin(std::clamp(pitch_deg, 0.0f, 90.0f) * kDegToRad), 0.25f);
        pan(-drag_dx_px * mm_px, drag_dy_px * mm_px / sin_p);
    }

    void cancel_zoom() noexcept {
        zoom_tracking = false;
        zoom_has_pivot = false;
        zoom_goal_mm = distance_mm;
    }

    // Logarithmic zoom: `wheel_steps` > 0 zooms in (~15 % per notch). With a world `pivot` (the
    // point under the cursor) the camera also moves toward it so that point stays put on screen,
    // in perspective and in ortho alike. `instant` (deterministic runs) skips the smoothing.
    void zoom(float wheel_steps, const Vec3* pivot = nullptr, bool instant = false) noexcept {
        transitioning = false;
        const float base = zoom_tracking ? zoom_goal_mm : distance_mm;
        zoom_goal_mm = std::clamp(base * std::pow(kZoomPerNotch, wheel_steps), kMinDistanceMm, kMaxDistanceMm);
        zoom_tracking = true;
        // The latest wheel event decides: a notch with no cursor pivot must not keep steering
        // the in-flight zoom toward the previous event's stale pivot.
        zoom_has_pivot = (pivot != nullptr);
        if (pivot != nullptr) {
            zoom_pivot = {
                std::clamp(pivot->x, -kPanLimitX, kPanLimitX),
                std::clamp(pivot->y, -20.0f, 80.0f),
                std::clamp(pivot->z, -kPanLimitZ, kPanLimitZ),
            };
        }
        if (instant) {
            apply_zoom_distance(zoom_goal_mm);
            cancel_zoom();
        }
    }

    Vec3 position() const noexcept {
        const float yr = yaw_deg * kDegToRad;
        const float pr = pitch_deg * kDegToRad;
        const float cp = std::cos(pr);
        const float sp = std::sin(pr);
        return target + Vec3{
            cp * std::sin(yr) * distance_mm,
            sp * distance_mm,
            cp * std::cos(yr) * distance_mm,
        };
    }

    void compute_matrices(float aspect, Mat4& out_view, Mat4& out_proj, Vec3& out_eye) const noexcept {
        const float safe_aspect = (aspect > 1e-4f) ? aspect : 1.0f;
        out_eye = position();
        Vec3 right{}, up{}, fwd{};
        view_basis(yaw_deg, pitch_deg, right, up, fwd);
        out_view = view_from_basis(out_eye, right, up, fwd);
        if (ortho_mode) {
            const float half_h = distance_mm * std::tan(fov_deg * 0.5f * kDegToRad);
            const float half_w = half_h * safe_aspect;
            out_proj = Mat4::ortho(-half_w, half_w, -half_h, half_h, 5.0f, 4500.0f);
        } else {
            out_proj = Mat4::perspective(fov_deg * kDegToRad, safe_aspect, 5.0f, 4500.0f);
        }
    }

    // Solve camera target + distance (keeping yaw/pitch/fov) so every world point projects
    // inside `safe_vp` shrunk by `margin_frac` of its size plus `insets`. The projection uses
    // the full-bleed `vp` aspect re-centred on `safe_vp` (see apply_safe_viewport_offset), so
    // the result is exact for what BenchScene::step renders. Pure: no camera state changes.
    static FramingSolution solve_framing(
        const Vec3* pts,
        std::size_t count,
        float yaw,
        float pitch,
        float fov,
        bool ortho,
        const Rect& vp,
        const Rect& safe_vp,
        float margin_frac = 0.06f,
        const FramingInsets& insets = {}) noexcept {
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
        const float avail_w = lim_r - lim_l;
        const float avail_h = lim_b - lim_t;
        if (avail_w < 8.0f || avail_h < 8.0f) {
            return out;
        }

        Vec3 right{}, up{}, fwd{};
        view_basis(yaw, pitch, right, up, fwd);
        const float tan_half = std::tan(fov * 0.5f * kDegToRad);
        const float aspect = vp.w / vp.h;
        const float half_w_px = vp.w * 0.5f;
        const float half_h_px = vp.h * 0.5f;

        Vec3 lo = pts[0];
        Vec3 hi = pts[0];
        for (std::size_t i = 1; i < count; ++i) {
            lo = {std::min(lo.x, pts[i].x), std::min(lo.y, pts[i].y), std::min(lo.z, pts[i].z)};
            hi = {std::max(hi.x, pts[i].x), std::max(hi.y, pts[i].y), std::max(hi.z, pts[i].z)};
        }
        Vec3 tgt = (lo + hi) * 0.5f;

        // Screen-space extents (px, y down) relative to the target's projection (= safe centre).
        auto extents = [&](const Vec3& t, float dist, float& x0, float& x1, float& y0, float& y1) noexcept {
            x0 = 1e30f;
            x1 = -1e30f;
            y0 = 1e30f;
            y1 = -1e30f;
            for (std::size_t i = 0; i < count; ++i) {
                const Vec3 q = pts[i] - t;
                const float vx = dot(q, right);
                const float vy = dot(q, up);
                float denom = dist * tan_half;
                if (!ortho) {
                    const float depth = dist + dot(q, fwd);
                    if (depth < 6.0f) {
                        return false;
                    }
                    denom = depth * tan_half;
                }
                const float sx = (vx / (denom * aspect)) * half_w_px;
                const float sy = -(vy / denom) * half_h_px;
                x0 = std::min(x0, sx);
                x1 = std::max(x1, sx);
                y0 = std::min(y0, sy);
                y1 = std::max(y1, sy);
            }
            return true;
        };

        // Distance bounds are enforced during the solve (not clamped afterwards), so a returned
        // solution is always one that was verified to fit.
        constexpr float kMinDist = kMinDistanceMm;
        constexpr float kMaxDist = kMaxDistanceMm;
        float dist = 400.0f;
        for (int outer = 0; outer < 8; ++outer) {
            float d_lo = kMinDist;
            float d_hi = kMaxDist;
            for (int it = 0; it < 48; ++it) {
                const float mid = 0.5f * (d_lo + d_hi);
                float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
                const bool fits = extents(tgt, mid, x0, x1, y0, y1) &&
                                  (x1 - x0) <= avail_w && (y1 - y0) <= avail_h;
                if (fits) {
                    d_hi = mid;
                } else {
                    d_lo = mid;
                }
            }
            dist = d_hi;
            float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
            if (!extents(tgt, dist, x0, x1, y0, y1)) {
                return out;
            }
            const float dx = 0.5f * (lim_l + lim_r) - 0.5f * (x0 + x1);
            const float dy = 0.5f * (lim_t + lim_b) - 0.5f * (y0 + y1);
            if (std::abs(dx) < 0.25f && std::abs(dy) < 0.25f) {
                break;
            }
            const float wpp_x = (dist * tan_half * aspect) / half_w_px;
            const float wpp_y = (dist * tan_half) / half_h_px;
            tgt = tgt - right * (dx * wpp_x) + up * (dy * wpp_y);
        }
        if (!std::isfinite(dist) || !std::isfinite(tgt.x) || !std::isfinite(tgt.y) || !std::isfinite(tgt.z) ||
            dist < kMinDist || dist > kMaxDist) {
            return out;
        }
        // Validate the final projected bounds against the limits (half-pixel tolerance). Fails when
        // no in-range distance fits (e.g. a very narrow FOV in a tall, thin viewport).
        {
            constexpr float kTol = 0.5f;
            float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;
            if (!extents(tgt, dist, x0, x1, y0, y1) || x0 < lim_l - kTol || x1 > lim_r + kTol || y0 < lim_t - kTol ||
                y1 > lim_b + kTol) {
                return out;
            }
        }
        out.target = tgt;
        out.distance_mm = dist;
        out.ok = true;
        return out;
    }

    // Re-frame the given points at the current (or in-flight goal) orientation. Smoothly
    // animates unless `instant`. Preset math (preset_params / apply_preset) is untouched.
    bool frame_points(
        const Vec3* pts,
        std::size_t count,
        const Rect& vp,
        const Rect& safe_vp,
        bool instant,
        float margin_frac = 0.06f,
        const FramingInsets& insets = {}) noexcept {
        const float yaw = transitioning ? goal_yaw_deg : yaw_deg;
        const float pitch = transitioning ? goal_pitch_deg : pitch_deg;
        const float fov = transitioning ? goal_fov_deg : fov_deg;
        const FramingSolution sol = solve_framing(pts, count, yaw, pitch, fov, ortho_mode, vp, safe_vp, margin_frac, insets);
        if (!sol.ok) {
            return false;
        }
        yaw_vel_deg_s = 0.0f;
        pitch_vel_deg_s = 0.0f;
        cancel_zoom();
        yaw_magnet_active = false;
        if (instant) {
            target = sol.target;
            yaw_deg = yaw;
            pitch_deg = pitch;
            fov_deg = fov;
            distance_mm = sol.distance_mm;
            transitioning = false;
            transition_elapsed = 0.0f;
            target_dirty = true;
            return true;
        }
        start_target = target;
        start_yaw_deg = yaw_deg;
        start_pitch_deg = pitch_deg;
        start_distance_mm = distance_mm;
        start_fov_deg = fov_deg;
        goal_target = sol.target;
        goal_yaw_deg = yaw;
        goal_pitch_deg = pitch;
        goal_distance_mm = sol.distance_mm;
        goal_fov_deg = fov;
        transitioning = true;
        transition_elapsed = 0.0f;
        return true;
    }

    bool step(float dt_s) noexcept {
        const bool was_target_dirty = target_dirty;
        target_dirty = false;
        if (dt_s <= 0.0f) {
            return was_target_dirty ||
                   transitioning ||
                   zoom_tracking ||
                   yaw_magnet_active ||
                   std::abs(yaw_vel_deg_s) > 0.05f ||
                   std::abs(pitch_vel_deg_s) > 0.05f;
        }
        const float dt = std::min(dt_s, 0.25f);
        bool moving = was_target_dirty;

        if (transitioning) {
            transition_elapsed += dt;
            const float raw = std::clamp(transition_elapsed / transition_duration, 0.0f, 1.0f);
            const float t = raw * raw * (3.0f - 2.0f * raw);
            target = lerp(start_target, goal_target, t);
            yaw_deg = start_yaw_deg + (goal_yaw_deg - start_yaw_deg) * t;
            pitch_deg = start_pitch_deg + (goal_pitch_deg - start_pitch_deg) * t;
            distance_mm = start_distance_mm + (goal_distance_mm - start_distance_mm) * t;
            fov_deg = start_fov_deg + (goal_fov_deg - start_fov_deg) * t;
            if (raw >= 1.0f) {
                transitioning = false;
            }
            moving = true;
        }

        if (std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f) {
            yaw_deg += yaw_vel_deg_s * dt;
            pitch_deg = std::clamp(pitch_deg + pitch_vel_deg_s * dt, kMinPitchDeg, kMaxPitchDeg);
            const float damp = std::exp(-11.0f * dt);
            yaw_vel_deg_s *= damp;
            pitch_vel_deg_s *= damp;
            if (std::abs(yaw_vel_deg_s) <= 0.05f) {
                yaw_vel_deg_s = 0.0f;
            }
            if (std::abs(pitch_vel_deg_s) <= 0.05f) {
                pitch_vel_deg_s = 0.0f;
            }
            moving = true;
        }

        if (yaw_magnet_active) {
            yaw_magnet_elapsed += dt;
            const float raw = std::clamp(yaw_magnet_elapsed / kYawMagnetDurationS, 0.0f, 1.0f);
            const float t = raw * raw * (3.0f - 2.0f * raw);
            yaw_deg = yaw_magnet_start_deg + (yaw_magnet_goal_deg - yaw_magnet_start_deg) * t;
            if (raw >= 1.0f) {
                yaw_deg = yaw_magnet_goal_deg;
                yaw_magnet_active = false;
            }
            moving = true;
        }

        if (zoom_tracking) {
            const float k = 1.0f - std::exp(-20.0f * dt); // 50 ms time constant
            float next = std::exp(std::lerp(
                std::log(std::max(distance_mm, 1.0f)), std::log(std::max(zoom_goal_mm, 1.0f)), k));
            const bool done = std::abs(std::log(next / zoom_goal_mm)) < 1e-3f;
            if (done) {
                next = zoom_goal_mm;
            }
            apply_zoom_distance(next);
            if (done) {
                zoom_tracking = false;
                zoom_has_pivot = false;
            }
            moving = true;
        }

        return moving;
    }

private:
    // Set the zoom distance and, when a pivot is active, move the camera toward it by the same
    // fraction so the pivot's projected position is unchanged (homothety about the pivot).
    void apply_zoom_distance(float new_distance_mm) noexcept {
        const float prev = distance_mm;
        distance_mm = new_distance_mm;
        if (zoom_has_pivot && prev > 1e-3f) {
            target += (zoom_pivot - target) * (1.0f - new_distance_mm / prev);
            // Zooming out extrapolates away from the pivot: keep the target inside the pan bounds.
            target.x = std::clamp(target.x, -kPanLimitX, kPanLimitX);
            target.z = std::clamp(target.z, -kPanLimitZ, kPanLimitZ);
            target_dirty = true;
        }
    }
};

struct PickHit {
    enum class Kind : uint8_t {
        Part = 0,
        PmodPin = 1,
        PmodCard = 2,
    };

    Kind kind{Kind::Part};
    uint32_t id{0u};
    float distance{0.0f};
    Vec3 hit_mm{};
    uint16_t card_part_id{0u};
    int card_port{-1};
};

struct PmodCardsRenderState {
    int oled_port{-1};
    int acl_port{-1};
    float acl_pitch_deg{0.0f};
    float acl_roll_deg{0.0f};
    bool oled_valid{false};
    bool oled_display_on{false};
    bool oled_inverted{false};
    bool oled_entire_on{false};
    uint8_t oled_contrast{192u};
    uint32_t oled_frame_seq{0u};
    int ssd_port{-1};
    int ssd_dual_port{-1};
    std::array<float, 14> ssd_seg_glow{};

    bool operator==(const PmodCardsRenderState&) const noexcept = default;
};

// World-space corner cloud of the ZedBoard (every PartSpec OBB, so connectors and tall
// jacks overhanging the PCB edge count) plus every attached snap-on Pmod card.
inline constexpr std::size_t kBoardFramingMaxPoints = kBoardParts.size() * 8u + 3u * 8u;

inline std::size_t collect_board_framing_points(
    const PmodCardsRenderState& cards,
    std::array<Vec3, kBoardFramingMaxPoints>& out) noexcept {
    std::size_t n = 0u;
    auto add_obb = [&](const OBB& o) noexcept {
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                for (int sz = -1; sz <= 1; sz += 2) {
                    if (n >= out.size()) {
                        return;
                    }
                    out[n++] = o.center +
                               o.axis_x * (static_cast<float>(sx) * o.half_extents.x) +
                               o.axis_y * (static_cast<float>(sy) * o.half_extents.y) +
                               o.axis_z * (static_cast<float>(sz) * o.half_extents.z);
                }
            }
        }
    };
    for (const auto& part : kBoardParts) {
        add_obb(OBB::from_center_size_yaw(part.center_mm, part.size_mm, part.yaw_deg));
    }
    if (const auto tf = pmod_oled_card_transform(cards.oled_port)) {
        add_obb(tf->obb);
    }
    if (const auto tf = pmod_acl_card_transform(cards.acl_port, cards.acl_pitch_deg, cards.acl_roll_deg)) {
        add_obb(tf->obb);
    }
    if (const auto tf = pmod_ssd_card_transform(cards.ssd_port)) {
        add_obb(tf->obb);
    }
    return n;
}

struct DynamicPartTransform {
    uint32_t part_id{0u};
    Mat4 model{Mat4::identity()};
};

struct LedVisualState {
    uint8_t r{};
    uint8_t g{};
    uint8_t b{};
    float intensity{};
    bool unknown_x{};
    bool high_z{};
    bool fault{};
};

struct SceneInput {
    uint8_t switches_val{0u};
    uint8_t switches_x{0u};
    uint8_t switches_z{0u};
    uint16_t buttons_val{0u};
    uint8_t leds_val{0u};
    uint8_t leds_x{0u};
    uint8_t leds_z{0u};
    bool oled_active{false};
    uint64_t fault_mask_64{0u};
    bool eth_link{false};
    bool eth_act{false};
    bool power_good{true};
    bool done_led{false};
    // SW8 (PWR_SW) slider position. Off dims the board (see board_power.hpp) and slides the
    // red actuator right; the other fields above are already zeroed by apply_board_power.
    bool board_power_on{true};
    bool has_visual_state{false};
    std::array<float, 12> led_duty{};
    uint16_t led_x_mask{0u};
    uint16_t led_z_mask{0u};
    uint16_t led_fault_mask{0u};
    bool has_pmod_visual{false};
    bool show_pin_overlays{true};
    std::array<ipc::PmodPinVisual, 32> pmod_pins{};
    uint32_t probed_pmod_mask{0u};
    std::optional<uint32_t> cross_highlight_net{};
    // HighlightBus part range (Hardware Deck / AR label / 3D hover). When both are set they win
    // over the part range derived from cross_highlight_net (the Pmod pin highlight still applies).
    std::optional<uint32_t> cross_highlight_part_min{};
    std::optional<uint32_t> cross_highlight_part_max{};
    PmodCardsRenderState pmod_cards{};

    bool operator==(const SceneInput&) const noexcept = default;
};

struct SceneFrame {
    Mat4 view{Mat4::identity()};
    Mat4 proj{Mat4::identity()};
    Mat4 view_proj{Mat4::identity()};
    Mat4 inv_view_proj{Mat4::identity()};
    Vec3 camera_pos{};
    std::vector<DynamicPartTransform> dynamic_parts;
    std::array<LedVisualState, 12> leds{};
    std::optional<PickHit> hovered;
    std::optional<PickHit> selected;
    bool has_pmod_visual{false};
    bool show_pin_overlays{true};
    std::array<ipc::PmodPinVisual, 32> pmod_pins{};
    uint32_t probed_pmod_mask{0u};
    std::optional<uint8_t> cross_highlight_pmod_index{};
    uint16_t cross_highlight_part_min{0xFFFFu};
    uint16_t cross_highlight_part_max{0u};
    PmodCardsRenderState pmod_cards{};
    bool ortho_mode{false};
    bool needs_redraw{false};
    // Camera yaw / pitch of this frame (degrees): the renderer derives the pitch-aware key light.
    float camera_yaw_deg{0.0f};
    float camera_pitch_deg{35.0f};
};

class BenchScene {
public:
    BenchScene() noexcept {
        for (auto& s : switch_springs_) {
            s.pos = 2.1f; // +2.1 mm (+Z bottom edge = OFF), -2.1 mm (-Z inboard = ON)
            s.vel = 0.0f;
        }
        for (auto& b : button_springs_) {
            b.pos = 0.0f;
            b.vel = 0.0f;
        }
        power_spring_.pos = kPowerSliderOnMm;
        power_spring_.vel = 0.0f;
    }

    // SW8 actuator travel: ON = left (matches the "ON | SW8 | OFF" silkscreen), OFF = right.
    static constexpr float kPowerSliderOnMm = -1.65f;
    static constexpr float kPowerSliderOffMm = 1.65f;

    // True while anything in the scene still needs frames (camera glide / zoom, switch & plunger
    // springs, a pending invalidation). Lets the app wake the event loop for camera motion that
    // was started *after* this frame's step (wheel, orbit, pan) instead of sleeping 100 ms.
    bool wants_redraw() const noexcept {
        return dirty_ || springs_moving_ || camera_.is_animating();
    }

    // World point under the cursor: the pick hit when there is one, otherwise the ray's
    // intersection with the PCB plane (y = 1.6 mm). Used as the cursor-anchored zoom pivot.
    std::optional<Vec3> cursor_pivot(
        float mouse_x,
        float mouse_y,
        const Rect& vp,
        std::optional<Rect> safe_vp = std::nullopt) const noexcept {
        if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mouse_x, mouse_y)) {
            return std::nullopt;
        }
        if (const auto hit = pick(mouse_x, mouse_y, vp, safe_vp)) {
            return hit->hit_mm;
        }
        Mat4 view{}, proj{};
        Vec3 eye{};
        camera_.compute_matrices(vp.w / vp.h, view, proj, eye);
        proj = apply_safe_viewport_offset(proj, vp, safe_vp);
        const Ray ray = screen_to_ray(mouse_x, mouse_y, vp.x, vp.y, vp.w, vp.h, Mat4::inverse(proj * view));
        if (std::abs(ray.dir.y) < 1e-5f) {
            return std::nullopt;
        }
        const float t = (kBoardThicknessMm - ray.origin.y) / ray.dir.y;
        if (!(t > 0.0f)) {
            return std::nullopt;
        }
        return ray.origin + ray.dir * t;
    }

    OrbitCamera& camera() noexcept { return camera_; }
    const OrbitCamera& camera() const noexcept { return camera_; }

    void set_hovered(std::optional<PickHit> hit) noexcept {
        if (!same_hit(hovered_, hit)) {
            hovered_ = hit;
            dirty_ = true;
        }
    }

    void set_selected(std::optional<PickHit> hit) noexcept {
        if (!same_hit(selected_, hit)) {
            selected_ = hit;
            dirty_ = true;
        }
    }

    const std::optional<PickHit>& hovered() const noexcept { return hovered_; }
    const std::optional<PickHit>& selected() const noexcept { return selected_; }

    // Pmod-aware "Fit": frame the board + attached Pmod cards inside `safe_vp` (~6 % breathing
    // margin plus optional keep-out insets) at the current yaw/pitch/fov.
    bool frame_board_to_viewport(
        const Rect& safe_vp,
        const Rect& full_vp,
        const PmodCardsRenderState& cards,
        bool instant = false,
        const FramingInsets& insets = {},
        float margin_frac = 0.06f) noexcept {
        std::array<Vec3, kBoardFramingMaxPoints> pts{};
        const std::size_t n = collect_board_framing_points(cards, pts);
        const bool ok = camera_.frame_points(pts.data(), n, full_vp, safe_vp, instant, margin_frac, insets);
        if (ok) {
            dirty_ = true;
        }
        return ok;
    }

    std::optional<PickHit> pick(
        float mouse_x,
        float mouse_y,
        const Rect& vp,
        std::optional<Rect> safe_vp = std::nullopt,
        const PmodCardsRenderState* cards_override = nullptr) const noexcept {
        if (vp.w <= 1e-4f || vp.h <= 1e-4f || !vp.contains(mouse_x, mouse_y)) {
            return std::nullopt;
        }
        Mat4 view{}, proj{};
        Vec3 eye{};
        camera_.compute_matrices(vp.w / vp.h, view, proj, eye);
        proj = apply_safe_viewport_offset(proj, vp, safe_vp);
        const Mat4 inv_vp = Mat4::inverse(proj * view);
        const Ray ray = screen_to_ray(mouse_x, mouse_y, vp.x, vp.y, vp.w, vp.h, inv_vp);

        // 1. Check Pmod signal pins first so recessed header shrouds do not occlude their pins
        std::optional<PickHit> best_pin;
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (const auto t = intersect_ray_obb(ray, pin.obb)) {
                if (!best_pin || *t < best_pin->distance) {
                    best_pin = PickHit{
                        PickHit::Kind::PmodPin,
                        pin.net_id,
                        *t,
                        ray.origin + ray.dir * (*t),
                    };
                }
            }
        }

        // 2. Check all non-PCB PartSpecs
        std::optional<PickHit> best_part;
        for (const auto& part : kBoardParts) {
            if (part.id == 0u) {
                continue;
            }
            const OBB obb = OBB::from_center_size_yaw(part.center_mm, part.size_mm, part.yaw_deg);
            if (const auto t = intersect_ray_obb(ray, obb)) {
                if (!best_part || *t < best_part->distance) {
                    best_part = PickHit{
                        PickHit::Kind::Part,
                        part.id,
                        *t,
                        ray.origin + ray.dir * (*t),
                    };
                }
            }
        }

        std::optional<PickHit> best_board;
        if (best_pin) {
            if (!best_part) {
                best_board = best_pin;
            } else {
                const PartSpec* hit_part = find_part_by_id(best_part->id);
                if (hit_part != nullptr && hit_part->kind == PartKind::PmodHeader2x6) {
                    best_board = best_pin;
                } else {
                    best_board = (best_pin->distance <= best_part->distance) ? best_pin : best_part;
                }
            }
        } else {
            best_board = best_part;
        }

        // 3. Check attached 3D Pmod cards (OLED & tilted ACL) against closest board hit
        const PmodCardsRenderState& cards = (cards_override != nullptr) ? *cards_override : last_input_.pmod_cards;
        PmodCardHit card_hit{};
        if (pick_pmod_cards(
                ray.origin,
                ray.dir,
                cards.oled_port,
                cards.acl_port,
                cards.acl_pitch_deg,
                cards.acl_roll_deg,
                card_hit,
                cards.ssd_port)) {
            if (!best_board || card_hit.t_hit <= best_board->distance) {
                return PickHit{
                    PickHit::Kind::PmodCard,
                    card_hit.part_id,
                    card_hit.t_hit,
                    card_hit.world_pos,
                    card_hit.part_id,
                    static_cast<int>(card_hit.port),
                };
            }
        }

        return best_board;
    }

    SceneFrame step(
        const SceneInput& in,
        const Rect& vp,
        float dt_s,
        bool external_dirty = false,
        std::optional<Rect> safe_vp = std::nullopt) {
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

        bool springs_moving = false;
        frame.dynamic_parts.reserve(18u);
        frame.camera_yaw_deg = camera_.yaw_deg;
        frame.camera_pitch_deg = camera_.pitch_deg;

        // Step 8 linear slide switch actuator springs (+2.1 mm OFF toward +Z edge, -2.1 mm ON toward -Z)
        for (const auto& part : kBoardParts) {
            if (part.kind == PartKind::SlideSwitch && part.interactive && part.bit_index >= 0 && part.bit_index < 8) {
                const unsigned bit = static_cast<unsigned>(part.bit_index);
                const bool on = ((in.switches_val >> bit) & 1u) != 0u;
                const float target_z_mm = on ? -2.1f : 2.1f;
                auto& spring = switch_springs_[bit];
                spring.step(target_z_mm, dt_s, 46.0f);
                if (!spring.settled(target_z_mm)) {
                    springs_moving = true;
                }
                const Mat4 model = Mat4::translate({
                    part.center_mm.x,
                    kBoardThicknessMm + 3.45f,
                    part.center_mm.z + spring.pos,
                });
                frame.dynamic_parts.push_back({part.id, model});
            }
        }

        // SW8 POWER slide switch actuator (red slider; ON = left, OFF = right).
        if (const PartSpec* pwr = find_part_by_id(kPartIdPowerSwitch)) {
            const float target_x_mm = in.board_power_on ? kPowerSliderOnMm : kPowerSliderOffMm;
            power_spring_.step(target_x_mm, dt_s, 46.0f);
            if (!power_spring_.settled(target_x_mm)) {
                springs_moving = true;
            }
            frame.dynamic_parts.push_back({
                pwr->id,
                Mat4::translate({pwr->center_mm.x + power_spring_.pos, kBoardThicknessMm + 3.55f, pwr->center_mm.z}),
            });
        }

        // Step 9 tact button plunger springs (0..0.75 mm depression)
        std::size_t btn_idx = 0u;
        for (const auto& part : kBoardParts) {
            if (part.kind == PartKind::TactButton && btn_idx < button_springs_.size()) {
                const bool pressed = ((in.buttons_val >> static_cast<unsigned>(btn_idx)) & 1u) != 0u;
                const float target_mm = pressed ? 0.75f : 0.0f;
                auto& spring = button_springs_[btn_idx];
                spring.step(target_mm, dt_s, 48.0f);
                if (!spring.settled(target_mm)) {
                    springs_moving = true;
                }
                const Mat4 model = Mat4::translate({
                    part.center_mm.x,
                    kBoardThicknessMm + 2.95f - spring.pos,
                    part.center_mm.z,
                });
                frame.dynamic_parts.push_back({part.id, model});
                ++btn_idx;
            }
        }

        // Populate 12 LED emissive states (0..7=LD0..LD7, 8=POWER, 9=DONE, 10=ETH_LINK, 11=ETH_ACT)
        const bool led_net_fault = (in.fault_mask_64 & (1ULL << 18u)) != 0u;
        if (in.has_visual_state) {
            auto apply_visual_led = [&](unsigned ch,
                                        uint8_t on_r, uint8_t on_g, uint8_t on_b,
                                        uint8_t off_r, uint8_t off_g, uint8_t off_b) noexcept {
                const bool is_x = (((in.led_x_mask >> ch) & 1u) != 0u) ||
                                  (ch < 8u && ((in.leds_x >> ch) & 1u) != 0u);
                const bool is_z = (((in.led_z_mask >> ch) & 1u) != 0u) ||
                                  (ch < 8u && ((in.leds_z >> ch) & 1u) != 0u);
                const bool is_fault = (((in.led_fault_mask >> ch) & 1u) != 0u) ||
                                      (ch < 8u && led_net_fault);
                const float duty = std::clamp(in.led_duty[ch], 0.0f, 1.0f);
                if (is_x) {
                    frame.leds[ch] = {255u, 185u, 30u, 0.75f, true, false, is_fault};
                } else if (is_z) {
                    frame.leds[ch] = {90u, 175u, 255u, 0.50f, false, true, is_fault};
                } else if (duty > 1e-4f) {
                    frame.leds[ch] = {on_r, on_g, on_b, duty, false, false, is_fault};
                } else {
                    frame.leds[ch] = {off_r, off_g, off_b, 0.0f, false, false, is_fault};
                }
            };
            for (unsigned i = 0u; i < 8u; ++i) {
                apply_visual_led(i, 45u, 255u, 95u, 18u, 45u, 24u);
            }
            apply_visual_led(static_cast<unsigned>(kEmissivePower), 45u, 255u, 85u, 20u, 40u, 24u);
            apply_visual_led(static_cast<unsigned>(kEmissiveDone), 50u, 175u, 255u, 20u, 35u, 52u);
            apply_visual_led(static_cast<unsigned>(kEmissiveEthLink), 45u, 255u, 95u, 18u, 45u, 24u);
            apply_visual_led(static_cast<unsigned>(kEmissiveEthAct), 255u, 190u, 40u, 48u, 36u, 14u);
        } else {
            for (unsigned i = 0u; i < 8u; ++i) {
                const bool is_x = ((in.leds_x >> i) & 1u) != 0u;
                const bool is_z = ((in.leds_z >> i) & 1u) != 0u;
                const bool is_on = ((in.leds_val >> i) & 1u) != 0u;
                if (is_x) {
                    frame.leds[i] = {255u, 185u, 30u, 0.75f, true, false, led_net_fault};
                } else if (is_z) {
                    frame.leds[i] = {90u, 175u, 255u, 0.50f, false, true, led_net_fault};
                } else if (is_on) {
                    frame.leds[i] = {45u, 255u, 95u, 1.0f, false, false, led_net_fault};
                } else {
                    frame.leds[i] = {18u, 45u, 24u, 0.0f, false, false, led_net_fault};
                }
            }
            frame.leds[kEmissivePower] = in.power_good
                ? LedVisualState{45u, 255u, 85u, 1.0f, false, false, false}
                : LedVisualState{20u, 40u, 24u, 0.0f, false, false, false};
            frame.leds[kEmissiveDone] = in.done_led
                ? LedVisualState{50u, 175u, 255u, 1.0f, false, false, false}
                : LedVisualState{20u, 35u, 52u, 0.0f, false, false, false};
            frame.leds[kEmissiveEthLink] = in.eth_link
                ? LedVisualState{45u, 255u, 95u, 1.0f, false, false, false}
                : LedVisualState{18u, 45u, 24u, 0.0f, false, false, false};
            frame.leds[kEmissiveEthAct] = in.eth_act
                ? LedVisualState{255u, 190u, 40u, 1.0f, false, false, false}
                : LedVisualState{48u, 36u, 14u, 0.0f, false, false, false};
        }

        frame.has_pmod_visual = in.has_pmod_visual;
        frame.show_pin_overlays = in.show_pin_overlays;
        frame.pmod_pins = in.pmod_pins;
        frame.probed_pmod_mask = in.probed_pmod_mask;
        frame.pmod_cards = in.pmod_cards;
        frame.cross_highlight_pmod_index.reset();
        frame.cross_highlight_part_min = 0xFFFFu;
        frame.cross_highlight_part_max = 0u;
        if (in.cross_highlight_net.has_value()) {
            const uint32_t net = *in.cross_highlight_net;
            if (net >= ipc::kPmodBaseNetId && net < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
                frame.cross_highlight_pmod_index = static_cast<uint8_t>(net - ipc::kPmodBaseNetId);
            } else if (net == 16u) {
                // SW7..SW0 (part IDs 1..8)
                frame.cross_highlight_part_min = 1u;
                frame.cross_highlight_part_max = 8u;
            } else if (net == 18u) {
                // LD7..LD0 (part IDs 9..16)
                frame.cross_highlight_part_min = 9u;
                frame.cross_highlight_part_max = 16u;
            } else if (net == 17u) {
                // BTNC, BTND, BTNL, BTNR, BTNU (part IDs 18..22)
                frame.cross_highlight_part_min = 18u;
                frame.cross_highlight_part_max = 22u;
            } else if (net == 0u) {
                // Zynq-7000 XC7Z020 Heatsink (part ID 50)
                frame.cross_highlight_part_min = 50u;
                frame.cross_highlight_part_max = 50u;
            } else if (net >= 21u && net <= 25u) {
                // SPI signals -> JB Pmod header (part ID 29)
                frame.cross_highlight_part_min = 29u;
                frame.cross_highlight_part_max = 29u;
            } else if (net == 10u || net == 11u || net == 26u) {
                // I2C signals -> JC Pmod header (part ID 30)
                frame.cross_highlight_part_min = 30u;
                frame.cross_highlight_part_max = 30u;
            }
        }
        if (in.cross_highlight_part_min.has_value() && in.cross_highlight_part_max.has_value() &&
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

private:
    static Mat4 apply_safe_viewport_offset(
        const Mat4& proj,
        const Rect& vp,
        const std::optional<Rect>& safe_vp) noexcept {
        if (!safe_vp || vp.w <= 1e-4f || vp.h <= 1e-4f || safe_vp->w <= 1e-4f || safe_vp->h <= 1e-4f) {
            return proj;
        }
        const float ndc_cx = ((safe_vp->x + 0.5f * safe_vp->w - vp.x) / vp.w) * 2.0f - 1.0f;
        const float ndc_cy = 1.0f - ((safe_vp->y + 0.5f * safe_vp->h - vp.y) / vp.h) * 2.0f;
        if (std::abs(ndc_cx) < 1e-4f && std::abs(ndc_cy) < 1e-4f) {
            return proj;
        }
        return Mat4::translate({ndc_cx, ndc_cy, 0.0f}) * proj;
    }

    static bool same_hit(const std::optional<PickHit>& a, const std::optional<PickHit>& b) noexcept {
        if (a.has_value() != b.has_value()) {
            return false;
        }
        if (!a.has_value()) {
            return true;
        }
        return a->kind == b->kind && a->id == b->id &&
               a->card_part_id == b->card_part_id && a->card_port == b->card_port;
    }

    OrbitCamera camera_{};
    std::array<CriticallyDampedSpring, 8> switch_springs_{};
    std::array<CriticallyDampedSpring, 9> button_springs_{};
    CriticallyDampedSpring power_spring_{};
    bool springs_moving_{false};
    std::optional<PickHit> hovered_{};
    std::optional<PickHit> selected_{};
    SceneInput last_input_{};
    bool dirty_{true};
};

} // namespace vzlab::bench::d3d
