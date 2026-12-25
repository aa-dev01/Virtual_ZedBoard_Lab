#pragma once

#include "bench/workspace.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr std::size_t kMaxWorkspace3dBytes = 1024u * 1024u;

inline constexpr float kCamTargetMinMm = -500.0f;
inline constexpr float kCamTargetMaxMm = 500.0f;
inline constexpr float kCamYawMinDeg = -3600.0f;
inline constexpr float kCamYawMaxDeg = 3600.0f;
inline constexpr float kCamPitchMinDeg = 5.0f;
inline constexpr float kCamPitchMaxDeg = 90.0f;
inline constexpr float kCamDistanceMinMm = 30.0f;
inline constexpr float kCamDistanceMaxMm = 2000.0f;
inline constexpr float kCamFovMinDeg = 10.0f;
inline constexpr float kCamFovMaxDeg = 90.0f;
inline constexpr int kCamPresetMin = 0;
inline constexpr int kCamPresetMax = 4;

struct Camera3dState {
    float target_x_mm{0.0f}, target_y_mm{2.0f}, target_z_mm{0.0f};
    float yaw_deg{0.0f}, pitch_deg{90.0f}, distance_mm{620.0f}, fov_deg{14.0f};
    bool ortho_mode{false};
    int preset{0};
};

struct Layout3dState {
    bool bottom_open{true}, right_open{true}, full_bleed{true};
    float bottom_px{286.0f}, right_px{360.0f};
    int theme_id{0}, lighting_rig{0};
    bool show_pin_overlays{true}, show_labels{false};
    // Appended last so positional aggregate initialisers stay valid.
    int workspace_mode{0};
    bool vga_popped_out{false};
    bool deck_open{true};
};

struct PmodCards3dState {
    int oled_port{-1}, acl_port{-1};
    float acl_pitch_deg{0.0f}, acl_roll_deg{0.0f}, acl_yaw_deg{0.0f};
    bool acl_free_fall{false}, acl_vibration{false};
    float acl_vib_amp_g{0.25f}, acl_vib_freq_hz{12.0f};
    int ssd_port{-1}, ssd_dual_port{-1};
};

struct Workspace3dConfig {
    bench::WorkspaceConfig base{};
    bool has_3d_state{false}, has_acl_oled_ports{false}, has_ssd_port{false};
    Camera3dState camera{};
    Layout3dState layout{};
    std::vector<uint32_t> probed_pmod_nets{};
    PmodCards3dState pmod_cards{};
};

std::string serialize_workspace3d_json(const Workspace3dConfig& cfg);
bool parse_workspace3d_json(std::string_view json, Workspace3dConfig& out, std::string& err);
bool save_workspace3d_file(const std::filesystem::path& path, const Workspace3dConfig& cfg, std::string& err);
bool load_workspace3d_file(const std::filesystem::path& path, Workspace3dConfig& out, std::string& err);

} // namespace vzlab::bench::d3d
