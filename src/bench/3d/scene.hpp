#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "ipc/board_visual.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

enum class CameraPreset : uint8_t {
    TopDown = 0, IsometricDesk = 1, OledIoCloseUp = 2, PmodEdge = 3, EthernetPorts = 4,
};

struct FramingInsets {
    float left{0.0f}, top{0.0f}, right{0.0f}, bottom{0.0f};
};

struct FramingSolution {
    Vec3 target{};
    float distance_mm{0.0f};
    bool ok{false};
};

struct OrbitCamera {
    static constexpr float kMinDistanceMm = 40.0f;
    static constexpr float kMaxDistanceMm = 1600.0f;
    static constexpr float kZoomPerNotch = 0.85f;
    static constexpr float kMinPitchDeg = 8.0f;
    static constexpr float kMaxPitchDeg = 90.0f;
    static constexpr float kYawMagnetMinPitchDeg = 80.0f;
    static constexpr float kYawMagnetCaptureDeg = 8.0f;
    static constexpr float kYawMagnetDurationS = 0.15f;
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

    bool zoom_tracking{false};
    float zoom_goal_mm{620.0f};
    Vec3 zoom_pivot{};
    bool zoom_has_pivot{false};

    bool yaw_magnet_active{false};
    float yaw_magnet_elapsed{0.0f};
    float yaw_magnet_start_deg{0.0f};
    float yaw_magnet_goal_deg{0.0f};

    bool transitioning{false};
    float transition_elapsed{0.0f};
    float transition_duration{0.25f};
    Vec3 start_target{};
    float start_yaw_deg{}, start_pitch_deg{}, start_distance_mm{}, start_fov_deg{};
    Vec3 goal_target{};
    float goal_yaw_deg{}, goal_pitch_deg{}, goal_distance_mm{}, goal_fov_deg{};

    static void preset_params(
        CameraPreset preset, Vec3& out_target, float& out_yaw,
        float& out_pitch, float& out_dist, float& out_fov) noexcept;
    static void view_basis(float yaw_deg, float pitch_deg, Vec3& right, Vec3& up, Vec3& fwd) noexcept;
    static Mat4 view_from_basis(const Vec3& eye, const Vec3& right, const Vec3& up, const Vec3& fwd) noexcept;
    static FramingSolution solve_framing(
        const Vec3* pts, std::size_t count, float yaw, float pitch, float fov, bool ortho,
        const Rect& vp, const Rect& safe_vp, float margin_frac = 0.06f,
        const FramingInsets& insets = {}) noexcept;

    void apply_preset(CameraPreset preset, bool instant = false) noexcept;
    bool is_animating() const noexcept {
        return target_dirty || transitioning || zoom_tracking || yaw_magnet_active ||
               std::abs(yaw_vel_deg_s) > 0.05f || std::abs(pitch_vel_deg_s) > 0.05f;
    }
    void orbit(float d_yaw_deg, float d_pitch_deg, float dt_hint_s = 0.016f) noexcept;
    bool release_orbit() noexcept;
    void pan(float dx_right_mm, float dz_forward_mm) noexcept;
    float mm_per_pixel(float viewport_h_px) const noexcept;
    void pan_screen(float drag_dx_px, float drag_dy_px, float viewport_h_px) noexcept;
    void cancel_zoom() noexcept { zoom_tracking = false; zoom_has_pivot = false; zoom_goal_mm = distance_mm; }
    void zoom(float wheel_steps, const Vec3* pivot = nullptr, bool instant = false) noexcept;
    Vec3 position() const noexcept;
    void compute_matrices(float aspect, Mat4& out_view, Mat4& out_proj, Vec3& out_eye) const noexcept;
    bool frame_points(
        const Vec3* pts, std::size_t count, const Rect& vp, const Rect& safe_vp,
        bool instant, float margin_frac = 0.06f, const FramingInsets& insets = {}) noexcept;
    bool step(float dt_s) noexcept;

private:
    void apply_zoom_distance(float new_distance_mm) noexcept;
};

struct PickHit {
    enum class Kind : uint8_t { Part = 0, PmodPin = 1, PmodCard = 2 };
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

inline constexpr std::size_t kBoardFramingMaxPoints = kBoardParts.size() * 8u + 3u * 8u;

std::size_t collect_board_framing_points(
    const PmodCardsRenderState& cards,
    std::array<Vec3, kBoardFramingMaxPoints>& out) noexcept;

struct DynamicPartTransform {
    uint32_t part_id{0u};
    Mat4 model{Mat4::identity()};
};

struct LedVisualState {
    uint8_t r{}, g{}, b{};
    float intensity{};
    bool unknown_x{}, high_z{}, fault{};
};

struct SceneInput {
    uint8_t switches_val{0u}, switches_x{0u}, switches_z{0u};
    uint16_t buttons_val{0u};
    uint8_t leds_val{0u}, leds_x{0u}, leds_z{0u};
    bool oled_active{false};
    uint64_t fault_mask_64{0u};
    bool eth_link{false}, eth_act{false}, power_good{true}, done_led{false}, board_power_on{true};
    bool has_visual_state{false};
    std::array<float, 12> led_duty{};
    uint16_t led_x_mask{0u}, led_z_mask{0u}, led_fault_mask{0u};
    bool has_pmod_visual{false}, show_pin_overlays{true};
    std::array<ipc::PmodPinVisual, 32> pmod_pins{};
    uint32_t probed_pmod_mask{0u};
    std::optional<uint32_t> cross_highlight_net{};
    std::optional<uint32_t> cross_highlight_part_min{};
    std::optional<uint32_t> cross_highlight_part_max{};
    PmodCardsRenderState pmod_cards{};
    bool operator==(const SceneInput&) const noexcept = default;
};

struct SceneFrame {
    Mat4 view{Mat4::identity()}, proj{Mat4::identity()};
    Mat4 view_proj{Mat4::identity()}, inv_view_proj{Mat4::identity()};
    Vec3 camera_pos{};
    std::vector<DynamicPartTransform> dynamic_parts;
    std::array<LedVisualState, 12> leds{};
    std::optional<PickHit> hovered;
    std::optional<PickHit> selected;
    bool has_pmod_visual{false}, show_pin_overlays{true};
    std::array<ipc::PmodPinVisual, 32> pmod_pins{};
    uint32_t probed_pmod_mask{0u};
    std::optional<uint8_t> cross_highlight_pmod_index{};
    uint16_t cross_highlight_part_min{0xFFFFu};
    uint16_t cross_highlight_part_max{0u};
    PmodCardsRenderState pmod_cards{};
    bool ortho_mode{false}, needs_redraw{false};
    float camera_yaw_deg{0.0f}, camera_pitch_deg{35.0f};
};

class BenchScene {
public:
    static constexpr float kPowerSliderOnMm = -1.65f;
    static constexpr float kPowerSliderOffMm = 1.65f;

    BenchScene() noexcept;

    bool wants_redraw() const noexcept { return dirty_ || springs_moving_ || camera_.is_animating(); }
    OrbitCamera& camera() noexcept { return camera_; }
    const OrbitCamera& camera() const noexcept { return camera_; }
    const std::optional<PickHit>& hovered() const noexcept { return hovered_; }
    const std::optional<PickHit>& selected() const noexcept { return selected_; }

    void set_hovered(std::optional<PickHit> hit) noexcept;
    void set_selected(std::optional<PickHit> hit) noexcept;
    bool frame_board_to_viewport(
        const Rect& safe_vp, const Rect& full_vp, const PmodCardsRenderState& cards,
        bool instant = false, const FramingInsets& insets = {}, float margin_frac = 0.06f) noexcept;
    std::optional<PickHit> pick(
        float mouse_x, float mouse_y, const Rect& vp, std::optional<Rect> safe_vp = std::nullopt,
        const PmodCardsRenderState* cards_override = nullptr) const noexcept;
    std::optional<Vec3> cursor_pivot(
        float mouse_x, float mouse_y, const Rect& vp, std::optional<Rect> safe_vp = std::nullopt) const noexcept;
    SceneFrame step(
        const SceneInput& in, const Rect& vp, float dt_s, bool external_dirty = false,
        std::optional<Rect> safe_vp = std::nullopt);

private:
    Ray make_pick_ray(float mouse_x, float mouse_y, const Rect& vp, const std::optional<Rect>& safe_vp) const noexcept;
    std::optional<PickHit> pick_ray(const Ray& ray, const PmodCardsRenderState& cards) const noexcept;
    static Mat4 apply_safe_viewport_offset(const Mat4& proj, const Rect& vp, const std::optional<Rect>& safe_vp) noexcept;
    static bool same_hit(const std::optional<PickHit>& a, const std::optional<PickHit>& b) noexcept;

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
