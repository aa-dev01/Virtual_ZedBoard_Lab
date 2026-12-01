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

struct OrbitCamera {
    Vec3 target{0.0f, 2.0f, 0.0f};
    float yaw_deg{0.0f};
    float pitch_deg{89.5f};
    float distance_mm{620.0f};
    float fov_deg{20.0f};
    bool ortho_mode{false};

    float yaw_vel_deg_s{0.0f};
    float pitch_vel_deg_s{0.0f};
    float zoom_vel{0.0f};
    bool target_dirty{false};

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
            out_pitch = 89.5f;
            out_dist = 620.0f;
            out_fov = 20.0f;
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
        zoom_vel = 0.0f;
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

    void orbit(float d_yaw_deg, float d_pitch_deg, float dt_hint_s = 0.016f) noexcept {
        transitioning = false;
        yaw_deg += d_yaw_deg;
        pitch_deg = std::clamp(pitch_deg + d_pitch_deg, 8.0f, 89.5f);
        const float safe_dt = std::max(dt_hint_s, 1e-3f);
        yaw_vel_deg_s = std::clamp(d_yaw_deg / safe_dt, -480.0f, 480.0f);
        pitch_vel_deg_s = std::clamp(d_pitch_deg / safe_dt, -480.0f, 480.0f);
    }

    void pan(float dx_right_mm, float dz_forward_mm) noexcept {
        transitioning = false;
        const Vec3 prev_target = target;
        const float yr = yaw_deg * kDegToRad;
        const Vec3 right{std::cos(yr), 0.0f, -std::sin(yr)};
        const Vec3 forward{-std::sin(yr), 0.0f, -std::cos(yr)};
        target += right * dx_right_mm + forward * dz_forward_mm;
        target.x = std::clamp(target.x, -140.0f, 140.0f);
        target.z = std::clamp(target.z, -120.0f, 120.0f);
        if (std::abs(target.x - prev_target.x) > 1e-6f ||
            std::abs(target.y - prev_target.y) > 1e-6f ||
            std::abs(target.z - prev_target.z) > 1e-6f) {
            target_dirty = true;
        }
    }

    void zoom(float wheel_steps) noexcept {
        transitioning = false;
        zoom_vel += -wheel_steps * 40.0f;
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
        out_view = Mat4::look_at(out_eye, target, {0.0f, 1.0f, 0.0f});
        if (ortho_mode) {
            const float half_h = distance_mm * std::tan(fov_deg * 0.5f * kDegToRad);
            const float half_w = half_h * safe_aspect;
            out_proj = Mat4::ortho(-half_w, half_w, -half_h, half_h, 5.0f, 4500.0f);
        } else {
            out_proj = Mat4::perspective(fov_deg * kDegToRad, safe_aspect, 5.0f, 4500.0f);
        }
    }

    bool step(float dt_s) noexcept {
        const bool was_target_dirty = target_dirty;
        target_dirty = false;
        if (dt_s <= 0.0f) {
            return was_target_dirty ||
                   transitioning ||
                   std::abs(yaw_vel_deg_s) > 0.05f ||
                   std::abs(pitch_vel_deg_s) > 0.05f ||
                   std::abs(zoom_vel) > 0.05f;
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
            pitch_deg = std::clamp(pitch_deg + pitch_vel_deg_s * dt, 8.0f, 89.5f);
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

        if (std::abs(zoom_vel) > 0.05f) {
            distance_mm = std::clamp(distance_mm + zoom_vel * dt, 55.0f, 800.0f);
            zoom_vel *= std::exp(-12.0f * dt);
            if (std::abs(zoom_vel) <= 0.05f) {
                zoom_vel = 0.0f;
            }
            moving = true;
        }

        return moving;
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
        frame.dynamic_parts.reserve(17u);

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

        const bool input_changed = !(in == last_input_);
        last_input_ = in;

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
    std::optional<PickHit> hovered_{};
    std::optional<PickHit> selected_{};
    SceneInput last_input_{};
    bool dirty_{true};
};

} // namespace vzlab::bench::d3d
