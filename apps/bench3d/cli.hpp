#pragma once

#include "bench/3d/scene.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "ipc/board_visual.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vzlab::bench3d_app {

struct Bench3dOptions {
    std::filesystem::path socket_path{};
    bool socket_explicit{false};
    bool demo_mode{false};
    bool force_software{false};
    int window_width{1440};
    int window_height{900};
    bool size_explicit{false};
    bool theme_explicit{false};
    bool rig_explicit{false};
    float text_zoom{0.0f}; // 0 = the saved preference
    std::filesystem::path project_path{};     // --project: what this session was built from
    std::vector<std::string> project_args{};  // --project-arg: launcher options to rebuild it with
    std::filesystem::path open_project{};     // --open: build and open this project right away
    std::string open_panel{}; // --show: panel opened on the first frame
    bench::d3d::CameraPreset initial_preset{bench::d3d::CameraPreset::IsometricDesk};
    bool initial_ortho{false};
    bench::d3d::ThemeId initial_theme{bench::d3d::ThemeId::ObsidianStudio};
    bench::d3d::LightingRig initial_rig{bench::d3d::LightingRig::Studio};
    bool builtin_font{false};
    bool deterministic{false};
    std::optional<uint32_t> hover_part_id{};
    std::vector<uint32_t> initial_probe_nets{};
    int initial_pmod_oled_port{-1};
    int initial_pmod_acl_port{-1};
    int initial_pmod_ssd_port{-1};
    int initial_pmod_ssd_dual_port{-1};
    float initial_acl_pitch_deg{0.0f};
    float initial_acl_roll_deg{0.0f};
    bool initial_acl_tilt_explicit{false};
    std::filesystem::path smoke_out{};
    std::filesystem::path window_out{};
    std::filesystem::path screenshot_out{};
    std::filesystem::path launch_report{};
    std::filesystem::path rtl_bindings_path{}; // bindings.tsv from tools/user_rtl.py (AR pin labels)
    bool display_probe{false};
    bool vga_monitor{false};
    ipc::SimPacingMode pacing{ipc::SimPacingMode::MaxSpeed};
    std::string profile_label{};
    std::filesystem::path workspace_preload{};
    bench::d3d::WorkspaceMode initial_workspace{bench::d3d::WorkspaceMode::Bench};
    bool workspace_explicit{false};
};

struct CliUsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool verify_trusted_socket_path(const std::filesystem::path& sock_path, std::string& reason);
std::filesystem::path default_socket_path();
Bench3dOptions parse_cli(int argc, char** argv);

} // namespace vzlab::bench3d_app
