#pragma once

#include "bench/3d/math.hpp"
#include "bench/3d/theme.hpp"

#include <algorithm>
#include <cmath>

namespace vzlab::bench::d3d {

// Pure, GL-free key-light model shared by the renderer and the headless tests.
//
// In the Hero 3/4 view the key light is world-fixed (upper-front-left). Looking straight down
// that same light comes from the *bottom* of the screen, so shadows fall toward the top and the
// board reads upside-down (the "crater illusion"). As the camera rises into the plan view the
// key light therefore blends into an overhead bench lamp that sits at the screen's upper-left at
// any yaw, so shadows always fall to the lower-right.

inline constexpr float kTopLampBlendStartDeg = 62.0f;
inline constexpr float kTopLampBlendEndDeg = 84.0f;
// Quantisation step for the light direction fed to the shadow-map fingerprint (degrees).
inline constexpr float kLightQuantDeg = 0.25f;

inline float smoothstep_f(float edge0, float edge1, float x) noexcept {
    if (!(edge1 > edge0)) {
        return x >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// 0 in Hero (pitch 35), 1 in the plan view (pitch >= 84).
inline float top_lamp_blend(float cam_pitch_deg) noexcept {
    return smoothstep_f(kTopLampBlendStartDeg, kTopLampBlendEndDeg, cam_pitch_deg);
}

inline Vec3 hero_key_light(LightingRig rig) noexcept {
    if (rig == LightingRig::KeyShot) {
        // Dramatic ~46 deg raking upper-front-left studio key light
        return normalized({-0.58f, 0.72f, 0.38f});
    }
    // ~56 deg elevation upper-front-left studio key light
    return normalized({-0.46f, 0.83f, 0.32f});
}

inline Vec3 key_light_direction(LightingRig rig, float cam_yaw_deg, float cam_pitch_deg) noexcept {
    const Vec3 hero = hero_key_light(rig);
    const float w = top_lamp_blend(cam_pitch_deg);
    if (!(w > 0.0f)) {
        return hero; // bit-identical to the legacy world-fixed key
    }
    const float yr = cam_yaw_deg * kDegToRad;
    const Vec3 right{std::cos(yr), 0.0f, -std::sin(yr)};
    const Vec3 back{std::sin(yr), 0.0f, std::cos(yr)}; // toward the viewer = screen-down in plan view
    // Overhead lamp: screen upper-left, ~60 deg elevation -> soft shadows to the lower-right.
    const Vec3 lamp = normalized(right * -0.42f + back * -0.26f + Vec3{0.0f, 0.87f, 0.0f});
    return normalized(lerp(hero, lamp, w));
}

inline float quantize_deg(float deg, float step = kLightQuantDeg) noexcept {
    return std::round(deg / step) * step;
}

// The direction actually used by the renderer: camera angles are snapped to 0.25 deg so the
// cached shadow map only re-renders when the light moves visibly, and only inside the 62..84 deg
// pitch blend band (outside it the result is constant per rig, regardless of yaw).
inline Vec3 quantized_key_light_direction(LightingRig rig, float cam_yaw_deg, float cam_pitch_deg) noexcept {
    return key_light_direction(rig, quantize_deg(cam_yaw_deg), quantize_deg(cam_pitch_deg));
}

} // namespace vzlab::bench::d3d
