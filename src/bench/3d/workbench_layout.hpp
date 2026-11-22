#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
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

struct WorkbenchLayoutState {
    bool bottom_open{true};
    bool right_open{true};
    bool full_bleed{true};
    float bottom_px{286.0f};
    float right_px{360.0f};
    float top_bar_px{48.0f};
};

struct WorkbenchRects {
    Rect top_bar{};
    Rect viewport{};
    Rect safe_viewport{};
    Rect bottom_drawer{};
    Rect right_drawer{};
    Rect bottom_splitter{};
    Rect right_splitter{};
};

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
    const float kMinDrawerH = 100.0f * scale;
    const float kCollapseRightThreshold = 80.0f * scale;
    const float kCollapseBottomThreshold = 60.0f * scale;
    const float kMinTopBarH = 24.0f * scale;

    const float safe_w = std::isfinite(win_w) ? std::max(0.0f, win_w) : 0.0f;
    const float safe_h = std::isfinite(win_h) ? std::max(0.0f, win_h) : 0.0f;

    const float desired_top_h = state.top_bar_px * scale;
    float top_h = 0.0f;
    if (safe_h >= kMinViewportH + kMinTopBarH) {
        top_h = std::clamp(desired_top_h, kMinTopBarH, safe_h - kMinViewportH);
    } else {
        top_h = std::min(desired_top_h, safe_h * 0.15f);
    }

    const float avail_y = top_h;
    const float avail_h = std::max(0.0f, safe_h - top_h);

    float right_w = 0.0f;
    float right_split_w = 0.0f;
    if (state.right_open) {
        const float max_right = std::max(0.0f, safe_w - kMinViewportW - kSplitterPx);
        if (max_right >= kCollapseRightThreshold) {
            right_w = std::clamp(state.right_px * scale, std::min(kMinDrawerW, max_right), max_right);
            right_split_w = kSplitterPx;
        }
    }

    const float left_col_w = std::max(0.0f, safe_w - right_w - right_split_w);

    float bottom_h = 0.0f;
    float bottom_split_h = 0.0f;
    if (state.bottom_open) {
        const float max_bottom = std::max(0.0f, avail_h - kMinViewportH - kSplitterPx);
        if (max_bottom >= kCollapseBottomThreshold) {
            bottom_h = std::clamp(state.bottom_px * scale, std::min(kMinDrawerH, max_bottom), max_bottom);
            bottom_split_h = kSplitterPx;
        }
    }

    const float vp_h = std::max(0.0f, avail_h - bottom_h - bottom_split_h);

    WorkbenchRects r{};
    r.top_bar = {0.0f, 0.0f, safe_w, top_h};
    r.safe_viewport = {0.0f, avail_y, left_col_w, vp_h};
    r.viewport = state.full_bleed ? Rect{0.0f, 0.0f, safe_w, safe_h} : r.safe_viewport;
    if (bottom_h > 0.0f) {
        const float bottom_w = (right_w > 0.0f) ? (left_col_w + right_split_w) : left_col_w;
        r.bottom_splitter = {0.0f, avail_y + vp_h, bottom_w, bottom_split_h};
        r.bottom_drawer = {0.0f, avail_y + vp_h + bottom_split_h, bottom_w, bottom_h};
    }
    if (right_w > 0.0f) {
        r.right_splitter = {left_col_w, avail_y, right_split_w, avail_h};
        r.right_drawer = {left_col_w + right_split_w, avail_y, right_w, avail_h};
    }
    return r;
}

} // namespace vzlab::bench::d3d
