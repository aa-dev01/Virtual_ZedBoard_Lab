#pragma once

#include "bench/3d/math.hpp"
#include "bench/3d/theme.hpp"

namespace vzlab::bench::d3d {

inline constexpr float kTopLampBlendStartDeg = 62.0f;
inline constexpr float kTopLampBlendEndDeg = 84.0f;
inline constexpr float kLightQuantDeg = 0.25f;

float smoothstep_f(float edge0, float edge1, float x) noexcept;
float top_lamp_blend(float cam_pitch_deg) noexcept;
Vec3 hero_key_light(LightingRig rig) noexcept;
Vec3 key_light_direction(LightingRig rig, float cam_yaw_deg, float cam_pitch_deg) noexcept;
float quantize_deg(float deg, float step = kLightQuantDeg) noexcept;
Vec3 quantized_key_light_direction(LightingRig rig, float cam_yaw_deg, float cam_pitch_deg) noexcept;

} // namespace vzlab::bench::d3d
