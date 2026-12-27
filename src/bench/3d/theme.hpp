#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace vzlab::bench::d3d {

enum class ThemeId : uint8_t { ObsidianStudio = 0, PrecisionLab = 1 };
enum class LightingRig : uint8_t { Studio = 0, KeyShot = 1, DarkLab = 2 };

struct ColorRgba {
    float r{0.0f}, g{0.0f}, b{0.0f}, a{1.0f};
    constexpr ColorRgba() noexcept = default;
    constexpr ColorRgba(float red, float green, float blue, float alpha = 1.0f) noexcept
        : r(red), g(green), b(blue), a(alpha) {}

    static constexpr ColorRgba from_rgba8(uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a8 = 255u) noexcept {
        return {r8 / 255.0f, g8 / 255.0f, b8 / 255.0f, a8 / 255.0f};
    }
    static constexpr ColorRgba from_rgba(uint8_t r8, uint8_t g8, uint8_t b8, float alpha) noexcept {
        return {r8 / 255.0f, g8 / 255.0f, b8 / 255.0f, alpha};
    }
    static constexpr ColorRgba from_hex(uint32_t rgb, float alpha = 1.0f) noexcept {
        return from_rgba(static_cast<uint8_t>(rgb >> 16u), static_cast<uint8_t>(rgb >> 8u), static_cast<uint8_t>(rgb), alpha);
    }
    static constexpr ColorRgba from_hex_string(std::string_view hex) noexcept {
        auto nib = [](char c) constexpr noexcept -> uint8_t {
            if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
            if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + (c - 'a'));
            if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(10 + (c - 'A'));
            return 0u;
        };
        auto byte_at = [&](std::size_t o) constexpr noexcept -> uint8_t {
            return static_cast<uint8_t>((nib(hex[o]) << 4u) | nib(hex[o + 1u]));
        };
        if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1u);
        if (hex.size() == 6u) return from_rgba8(byte_at(0u), byte_at(2u), byte_at(4u), 255u);
        if (hex.size() == 8u) return from_rgba8(byte_at(0u), byte_at(2u), byte_at(4u), byte_at(6u));
        return {};
    }

    constexpr ColorRgba with_alpha(float alpha) const noexcept { return {r, g, b, alpha}; }
    constexpr uint8_t r8() const noexcept { return static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f); }
    constexpr uint8_t g8() const noexcept { return static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f); }
    constexpr uint8_t b8() const noexcept { return static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f); }
    constexpr uint8_t a8() const noexcept { return static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f); }
    constexpr bool operator==(const ColorRgba&) const noexcept = default;
};

struct ThemeTokens {
    ThemeId id{ThemeId::ObsidianStudio};
    std::string_view name{"Night Bench"};
    bool is_dark{true};
    ColorRgba canvas_center{}, canvas_edge{}, chrome{}, raised{}, well{};
    ColorRgba hover{}, pressed{}, selected{}, hairline{}, hairline_float{}, shadow_float{};
    float shadow_float_y{8.0f}, shadow_float_blur{24.0f};
    ColorRgba text_primary{}, text_secondary{}, text_tertiary{}, accent{}, live{}, run_fill{}, run_text{};
    ColorRgba signal{}, warn{}, fault{}, focus{};
    ColorRgba switch_recess{}, switch_actuator{}, switch_marker{};
    // Legacy aliases
    ColorRgba surface0{}, surface1{}, surface2{}, surface3{}, surface_hover{}, surface_well{};
    ColorRgba border{}, border_control{}, text_muted{}, text_disabled{};
    ColorRgba text_on_accent{}, text_on_live{}, text_on_danger{};
    ColorRgba accent_primary{}, accent_live{}, accent_danger{}, accent_signal{}, focus_ring{};
    ColorRgba amber_tint{}, amber_tint_text{}, led_off_fill{}, led_off_ring{};
    ColorRgba wave_accent{}, wave_grid{}, wave_stripe{};
    ColorRgba cyclorama_edge{}, cyclorama_center{}, hud_glass{}, shadow_color{};
};

inline constexpr ColorRgba composite_over(ColorRgba fg, ColorRgba bg) noexcept {
    const float a = std::clamp(fg.a, 0.0f, 1.0f);
    return {fg.r * a + bg.r * (1.0f - a), fg.g * a + bg.g * (1.0f - a), fg.b * a + bg.b * (1.0f - a), 1.0f};
}

const ThemeTokens& theme_tokens(ThemeId id) noexcept;
float srgb_to_linear(float c) noexcept;
float relative_luminance(ColorRgba c) noexcept;
float contrast_ratio(ColorRgba a, ColorRgba b) noexcept;
std::string_view lighting_rig_name(LightingRig rig) noexcept;

} // namespace vzlab::bench::d3d
