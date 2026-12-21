#pragma once

// Pure, SDL/ImGui-free HiDPI policy for the 3D studio workbench.
//
// SDL3 reports two independent quantities per window:
//   * pixel_density  = framebuffer pixels per window (ImGui logical) unit
//                      (2.0 on a Wayland 200% output with HIGH_PIXEL_DENSITY,
//                       1.0 on X11 or without HIGH_PIXEL_DENSITY).
//   * display_scale  = content scale relative to framebuffer *pixels*
//                      (pixel_density * desktop content scale).
//
// ImGui lays out in window (logical) units and the OpenGL backend multiplies
// by DisplayFramebufferScale (== pixel_density), so the UI scale applied to
// logical sizes must be display_scale / pixel_density. Multiplying by the raw
// display_scale would double-scale every widget on Wayland HiDPI.

#include <algorithm>
#include <cmath>

namespace vzlab::bench::d3d {

struct DisplayMetrics {
    float pixel_density{1.0f};
    float display_scale{1.0f};
    float ui_scale{1.0f};

    constexpr bool operator==(const DisplayMetrics&) const noexcept = default;
};

inline constexpr float kMinUserZoom = 0.75f;
inline constexpr float kMaxUserZoom = 2.0f;
// Design points are drawn 25 % larger than a window unit, so the 12-13 pt body text of the panel
// layouts lands at 15-16 units. The user's text size (Ctrl + / Ctrl -) multiplies this.
inline constexpr float kComfortScale = 1.25f;
inline constexpr float kUserZoomStep = 0.10f;
inline constexpr float kMinUiScale = 0.75f;
inline constexpr float kMaxUiScale = 3.0f;

namespace detail {
// NaN-safe "finite and strictly positive" test usable in constant expressions.
constexpr bool positive_finite(float v) noexcept {
    return v > 0.0f && v < 1.0e30f;
}
} // namespace detail

constexpr DisplayMetrics derive_display_metrics(
    float display_scale,
    float pixel_density,
    float user_zoom,
    bool deterministic) noexcept {
    if (deterministic) {
        // Independent of the host display, but drawn at the same size a user sees.
        display_scale = 1.0f;
        pixel_density = 1.0f;
    }
    const float pd = detail::positive_finite(pixel_density) ? pixel_density : 1.0f;
    const float ds = detail::positive_finite(display_scale) ? display_scale : pd;
    const float uz = std::clamp(detail::positive_finite(user_zoom) ? user_zoom : 1.0f, kMinUserZoom, kMaxUserZoom);
    const float ui = std::clamp((ds / pd) * uz * kComfortScale, kMinUiScale, kMaxUiScale);
    return DisplayMetrics{pd, ds, ui};
}

// Next text size after `steps` presses of Ctrl + / Ctrl -, on a clean 10 % grid.
inline float step_user_zoom(float zoom, int steps) noexcept {
    const float z = detail::positive_finite(zoom) ? zoom : 1.0f;
    // From between two grid points (75 %), the first press goes to the neighbour in its direction.
    const float at = z / kUserZoomStep;
    const float near = std::round(at);
    const bool on_grid = std::abs(at - near) < 0.05f;
    const float from = on_grid || steps == 0 ? near : steps > 0 ? std::floor(at) : std::ceil(at);
    return std::clamp((from + static_cast<float>(steps)) * kUserZoomStep, kMinUserZoom, kMaxUserZoom);
}

} // namespace vzlab::bench::d3d
