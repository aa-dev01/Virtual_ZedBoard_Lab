#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vzlab::bench::d3d {

enum class QualityTier : uint8_t {
    Software = 0,
    Gpu = 1,
};

namespace detail {

inline bool contains_icase(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || haystack.size() < needle.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const auto a = static_cast<unsigned char>(haystack[i + j]);
            const auto b = static_cast<unsigned char>(needle[j]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

} // namespace detail

inline QualityTier select_tier(std::string_view gl_renderer, bool force_software) noexcept {
    if (force_software) {
        return QualityTier::Software;
    }
    constexpr std::array<std::string_view, 4> kSoftwareRenderers{
        "llvmpipe",
        "softpipe",
        "swrast",
        "swiftshader",
    };
    for (const auto token : kSoftwareRenderers) {
        if (detail::contains_icase(gl_renderer, token)) {
            return QualityTier::Software;
        }
    }
    return QualityTier::Gpu;
}

struct Rect {
    float x{};
    float y{};
    float w{};
    float h{};

    constexpr bool contains(float px, float py) const noexcept {
        return w > 0.0f && h > 0.0f && px >= x && px < (x + w) && py >= y && py < (y + h);
    }
};

// One-click workspace arrangements. Bench = board-first (all drawers closed),
// Scope = board + Logic Analyzer drawer, Video = board + docked 4:3 VGA side stage.
enum class WorkspaceMode : int {
    Bench = 0,
    Scope = 1,
    Video = 2,
};

inline constexpr std::string_view workspace_mode_name(WorkspaceMode m) noexcept {
    switch (m) {
    case WorkspaceMode::Bench:
        return "bench";
    case WorkspaceMode::Scope:
        return "scope";
    case WorkspaceMode::Video:
        return "video";
    }
    return "bench";
}

inline constexpr WorkspaceMode workspace_mode_from_int(int v) noexcept {
    switch (v) {
    case 1:
        return WorkspaceMode::Scope;
    case 2:
        return WorkspaceMode::Video;
    default:
        return WorkspaceMode::Bench;
    }
}

// Case-insensitive "bench" | "scope" | "video"; nullopt for anything else.
inline std::optional<WorkspaceMode> parse_workspace_mode(std::string_view s) noexcept {
    auto ieq = [](std::string_view a, std::string_view b) noexcept {
        if (a.size() != b.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
                return false;
            }
        }
        return true;
    };
    for (const WorkspaceMode m : {WorkspaceMode::Bench, WorkspaceMode::Scope, WorkspaceMode::Video}) {
        if (ieq(s, workspace_mode_name(m))) {
            return m;
        }
    }
    return std::nullopt;
}

struct WorkbenchLayoutState {
    WorkspaceMode mode{WorkspaceMode::Bench};
    // Board-first default: every drawer closed so the 3D board owns the frame.
    bool bottom_open{false};
    bool right_open{false};
    // Tactile Hardware Deck under the board (Bench/Video); Scope collapses it.
    bool deck_open{true};
    bool full_bleed{true};
    bool vga_popped_out{false};
    float bottom_px{470.0f};
    float right_px{360.0f};
    float top_bar_px{48.0f};
    float deck_px{144.0f};
    float side_stage_px{560.0f};
};

struct WorkbenchRects {
    Rect top_bar{};
    Rect viewport{};
    Rect safe_viewport{};
    Rect bottom_drawer{};
    Rect right_drawer{};
    Rect bottom_splitter{};
    Rect right_splitter{};
    Rect side_stage{};
    Rect deck{};
};

// Below this logical width the drawers become proportional so small windows keep the board.
inline constexpr float kProportionalBreakpointPt = 1440.0f;
inline constexpr float kRightDrawerMaxFrac = 0.30f;
inline constexpr float kBottomDrawerMaxFrac = 0.60f;
inline constexpr float kVideoMinSafeFrac = 0.40f;
// Below this logical width the Hardware Deck uses its compact height.
inline constexpr float kDeckCompactBreakpointPt = 1100.0f;
inline constexpr float kDeckCompactPx = 128.0f;

// Shortest window (logical pt) where Scope still shows the analyzer at its 100 pt minimum:
// default 48 pt top bar + 220 pt board + 5 pt splitter + 100 pt drawer. The app keeps
// resizable windows at least this tall (x UI scale).
inline constexpr float workbench_min_scope_height_pt() noexcept {
    return 48.0f + 220.0f + 5.0f + 100.0f;
}

inline constexpr bool rects_overlap(const Rect& a, const Rect& b) noexcept {
    return a.w > 0.0f && a.h > 0.0f && b.w > 0.0f && b.h > 0.0f &&
           a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

inline WorkbenchRects compute_workbench_rects(
    const WorkbenchLayoutState& state,
    float win_w,
    float win_h,
    float dpi_scale = 1.0f) noexcept {
    const float finite_dpi = std::isfinite(dpi_scale) ? dpi_scale : 1.0f;
    const float scale = std::clamp(finite_dpi, 0.75f, 3.0f);
    const float kMinViewportW = 320.0f * scale;
    const float kMinViewportH = 220.0f * scale;
    const float kSplitterPx = 5.0f * scale;
    const float kMinDrawerW = 300.0f * scale;
    const float kMinPropDrawerW = 260.0f * scale;
    const float kMinDrawerH = 100.0f * scale;
    const float kCollapseBottomThreshold = 60.0f * scale;
    const float kMinTopBarH = 24.0f * scale;
    const float kMinSideStageW = 240.0f * scale;
    const float kMinDeckH = 48.0f * scale;

    const float safe_w = std::isfinite(win_w) ? std::max(0.0f, win_w) : 0.0f;
    const float safe_h = std::isfinite(win_h) ? std::max(0.0f, win_h) : 0.0f;
    const float logical_w = safe_w / scale;
    const bool proportional = logical_w < kProportionalBreakpointPt - 0.5f;

    const float desired_top_h = state.top_bar_px * scale;
    float top_h = 0.0f;
    if (safe_h >= kMinViewportH + kMinTopBarH) {
        top_h = std::clamp(desired_top_h, kMinTopBarH, safe_h - kMinViewportH);
    } else {
        top_h = std::min(desired_top_h, safe_h * 0.15f);
    }

    const float avail_y = top_h;
    const float avail_h = std::max(0.0f, safe_h - top_h);

    // Right Inspector drawer: fixed preference on wide windows, <= 30 % of the window below
    // the 1440 pt breakpoint (floor 260 pt while there is room), collapsed when cramped.
    float right_w = 0.0f;
    float right_split_w = 0.0f;
    if (state.right_open) {
        const float min_drawer = proportional ? kMinPropDrawerW : kMinDrawerW;
        float desired = std::isfinite(state.right_px) ? state.right_px * scale : 360.0f * scale;
        if (proportional) {
            desired = std::min(desired, kRightDrawerMaxFrac * safe_w);
        }
        const float max_right = std::max(0.0f, safe_w - kMinViewportW - kSplitterPx);
        if (max_right >= min_drawer) {
            right_w = std::clamp(desired, min_drawer, max_right);
            right_split_w = kSplitterPx;
        }
    }

    // Video split: docked VGA side stage to the right of the board, never under it.
    float side_w = 0.0f;
    if (state.mode == WorkspaceMode::Video && !state.vga_popped_out) {
        const float fit = std::min(1.0f, logical_w / kProportionalBreakpointPt);
        const float side_pref = std::isfinite(state.side_stage_px) ? state.side_stage_px : 560.0f;
        const float desired = std::max(0.0f, side_pref) * scale * fit;
        const float min_safe_w = std::max(kMinViewportW, kVideoMinSafeFrac * safe_w);
        float room = safe_w - right_w - right_split_w - min_safe_w;
        if (room < kMinSideStageW && right_w > 0.0f) {
            // Cramped: the explicit Video split wins over the optional Inspector drawer.
            right_w = 0.0f;
            right_split_w = 0.0f;
            room = safe_w - min_safe_w;
        }
        if (room >= kMinSideStageW) {
            side_w = std::clamp(desired, kMinSideStageW, room);
        }
    }

    const float left_col_w = std::max(0.0f, safe_w - side_w - right_w - right_split_w);

    float deck_h = 0.0f;
    if (state.deck_open) {
        const float max_deck = std::max(0.0f, avail_h - kMinViewportH);
        if (max_deck >= kMinDeckH) {
            float pref = std::isfinite(state.deck_px) ? state.deck_px : 144.0f;
            if (logical_w < kDeckCompactBreakpointPt - 0.5f) {
                pref = std::min(pref, kDeckCompactPx);
            }
            deck_h = std::clamp(pref * scale, kMinDeckH, max_deck);
        }
    }

    float bottom_h = 0.0f;
    float bottom_split_h = 0.0f;
    if (state.bottom_open) {
        const float max_bottom = std::max(0.0f, avail_h - deck_h - kMinViewportH - kSplitterPx);
        if (max_bottom >= kCollapseBottomThreshold) {
            // The analyzer is what the Scope is for: it may take up to 60 % of the area below the bar.
            const float upper = std::min(
                max_bottom,
                std::max(kBottomDrawerMaxFrac * avail_h, std::min(kMinDrawerH, max_bottom)));
            const float lower = std::min(kMinDrawerH, upper);
            const float desired = std::isfinite(state.bottom_px) ? state.bottom_px * scale : 470.0f * scale;
            bottom_h = std::clamp(desired, lower, upper);
            bottom_split_h = kSplitterPx;
        }
    }

    const float vp_h = std::max(0.0f, avail_h - deck_h - bottom_h - bottom_split_h);
    const float col_w = (right_w > 0.0f && side_w <= 0.0f) ? (left_col_w + right_split_w) : left_col_w;

    WorkbenchRects r{};
    r.top_bar = {0.0f, 0.0f, safe_w, top_h};
    r.safe_viewport = {0.0f, avail_y, left_col_w, vp_h};
    r.viewport = state.full_bleed ? Rect{0.0f, 0.0f, safe_w, safe_h} : r.safe_viewport;
    // Column stack: board viewport -> Hardware Deck (directly beneath the board) -> analyzer.
    if (deck_h > 0.0f) {
        r.deck = {0.0f, avail_y + vp_h, col_w, deck_h};
    }
    if (bottom_h > 0.0f) {
        r.bottom_splitter = {0.0f, avail_y + vp_h + deck_h, col_w, bottom_split_h};
        r.bottom_drawer = {0.0f, avail_y + vp_h + deck_h + bottom_split_h, col_w, bottom_h};
    }
    if (side_w > 0.0f) {
        r.side_stage = {left_col_w, avail_y, side_w, avail_h};
    }
    if (right_w > 0.0f) {
        r.right_splitter = {left_col_w + side_w, avail_y, right_split_w, avail_h};
        r.right_drawer = {left_col_w + side_w + right_split_w, avail_y, right_w, avail_h};
    }
    return r;
}

} // namespace vzlab::bench::d3d
