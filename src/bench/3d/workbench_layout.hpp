#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace vzlab::bench::d3d {

enum class QualityTier : uint8_t { Software = 0, Gpu = 1 };

QualityTier select_tier(std::string_view gl_renderer, bool force_software) noexcept;

struct Rect {
    float x{}, y{}, w{}, h{};
    constexpr bool contains(float px, float py) const noexcept {
        return w > 0.0f && h > 0.0f && px >= x && px < (x + w) && py >= y && py < (y + h);
    }
};

enum class WorkspaceMode : int { Bench = 0, Scope = 1, Video = 2 };

inline constexpr std::string_view workspace_mode_name(WorkspaceMode m) noexcept {
    switch (m) {
    case WorkspaceMode::Bench: return "bench";
    case WorkspaceMode::Scope: return "scope";
    case WorkspaceMode::Video: return "video";
    }
    return "bench";
}

inline constexpr WorkspaceMode workspace_mode_from_int(int v) noexcept {
    if (v == 1) return WorkspaceMode::Scope;
    if (v == 2) return WorkspaceMode::Video;
    return WorkspaceMode::Bench;
}

std::optional<WorkspaceMode> parse_workspace_mode(std::string_view s) noexcept;

struct WorkbenchLayoutState {
    WorkspaceMode mode{WorkspaceMode::Bench};
    bool bottom_open{false}, right_open{false}, deck_open{true}, full_bleed{true}, vga_popped_out{false};
    float bottom_px{470.0f}, right_px{360.0f}, top_bar_px{48.0f}, deck_px{144.0f}, side_stage_px{560.0f};
};

struct WorkbenchRects {
    Rect top_bar{}, viewport{}, safe_viewport{}, bottom_drawer{}, right_drawer{};
    Rect bottom_splitter{}, right_splitter{}, side_stage{}, deck{};
};

inline constexpr float kProportionalBreakpointPt = 1440.0f;
inline constexpr float kRightDrawerMaxFrac = 0.30f;
inline constexpr float kBottomDrawerMaxFrac = 0.60f;
inline constexpr float kVideoMinSafeFrac = 0.40f;
inline constexpr float kDeckCompactBreakpointPt = 1100.0f;
inline constexpr float kDeckCompactPx = 128.0f;

inline constexpr float workbench_min_scope_height_pt() noexcept { return 48.0f + 220.0f + 5.0f + 100.0f; }

inline constexpr bool rects_overlap(const Rect& a, const Rect& b) noexcept {
    return a.w > 0.0f && a.h > 0.0f && b.w > 0.0f && b.h > 0.0f &&
           a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

WorkbenchRects compute_workbench_rects(
    const WorkbenchLayoutState& state, float win_w, float win_h, float dpi_scale = 1.0f) noexcept;

} // namespace vzlab::bench::d3d
