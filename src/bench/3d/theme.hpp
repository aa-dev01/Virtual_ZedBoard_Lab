#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace vzlab::bench::d3d {

enum class ThemeId : uint8_t {
    ObsidianStudio = 0,
    PrecisionLab = 1,
};

enum class LightingRig : uint8_t {
    Studio = 0,
    KeyShot = 1,
    DarkLab = 2,
};

struct ColorRgba {
    float r{0.0f};
    float g{0.0f};
    float b{0.0f};
    float a{1.0f};

    constexpr ColorRgba() noexcept = default;
    constexpr ColorRgba(float red, float green, float blue, float alpha = 1.0f) noexcept
        : r(red), g(green), b(blue), a(alpha) {}

    static constexpr ColorRgba from_rgba8(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha = 255u) noexcept {
        return {
            static_cast<float>(red) / 255.0f,
            static_cast<float>(green) / 255.0f,
            static_cast<float>(blue) / 255.0f,
            static_cast<float>(alpha) / 255.0f,
        };
    }

    static constexpr ColorRgba from_rgba(uint8_t red, uint8_t green, uint8_t blue, float alpha) noexcept {
        return {
            static_cast<float>(red) / 255.0f,
            static_cast<float>(green) / 255.0f,
            static_cast<float>(blue) / 255.0f,
            alpha,
        };
    }

    static constexpr ColorRgba from_hex(uint32_t rgb, float alpha = 1.0f) noexcept {
        return from_rgba(
            static_cast<uint8_t>((rgb >> 16u) & 0xFFu),
            static_cast<uint8_t>((rgb >> 8u) & 0xFFu),
            static_cast<uint8_t>(rgb & 0xFFu),
            alpha);
    }

    static constexpr ColorRgba from_hex_string(std::string_view hex) noexcept {
        auto nibble = [](char c) constexpr noexcept -> uint8_t {
            if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
            if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(10 + (c - 'a'));
            if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(10 + (c - 'A'));
            return 0u;
        };
        auto byte_at = [&](std::size_t off) constexpr noexcept -> uint8_t {
            return static_cast<uint8_t>((nibble(hex[off]) << 4u) | nibble(hex[off + 1u]));
        };
        if (!hex.empty() && hex.front() == '#') {
            hex.remove_prefix(1u);
        }
        if (hex.size() == 6u) {
            return from_rgba8(byte_at(0u), byte_at(2u), byte_at(4u), 255u);
        }
        if (hex.size() == 8u) {
            return from_rgba8(byte_at(0u), byte_at(2u), byte_at(4u), byte_at(6u));
        }
        return {};
    }

    constexpr ColorRgba with_alpha(float alpha) const noexcept {
        return {r, g, b, alpha};
    }

    constexpr uint8_t r8() const noexcept {
        return static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    constexpr uint8_t g8() const noexcept {
        return static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    constexpr uint8_t b8() const noexcept {
        return static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    constexpr uint8_t a8() const noexcept {
        return static_cast<uint8_t>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    constexpr bool operator==(const ColorRgba&) const noexcept = default;
};

struct ThemeTokens {
    ThemeId id{ThemeId::ObsidianStudio};
    std::string_view name{"Obsidian Studio"};
    bool is_dark{true};

    ColorRgba surface0{};
    ColorRgba surface1{};
    ColorRgba surface2{};
    ColorRgba surface3{};
    ColorRgba surface_hover{};
    // Recessed inset well for read-only live readouts (sim clock, SW/LD hex).
    // Darker than surface1/surface2 so displays never read as raised buttons.
    ColorRgba surface_well{};
    // Passive structural hairline (cards, drawers, dividers). Intentionally soft.
    ColorRgba border{};
    // Interactive control boundary: >= 3.0:1 (WCAG 2.1 SC 1.4.11) against
    // surface1, surface2 and surface_well.
    ColorRgba border_control{};

    ColorRgba text_primary{};
    ColorRgba text_secondary{};
    ColorRgba text_muted{};
    ColorRgba text_disabled{};
    ColorRgba text_on_accent{};
    ColorRgba text_on_live{};
    ColorRgba text_on_danger{};

    ColorRgba accent_primary{};
    ColorRgba accent_live{};
    ColorRgba accent_danger{};
    // Live probe / signal highlight, distinct from amber selection.
    ColorRgba accent_signal{};
    // Keyboard / component focus indicator.
    ColorRgba focus_ring{};
    ColorRgba amber_tint{};
    ColorRgba amber_tint_text{};

    ColorRgba led_off_fill{};
    ColorRgba led_off_ring{};
    ColorRgba wave_accent{};
    ColorRgba wave_grid{};
    ColorRgba wave_stripe{};

    ColorRgba cyclorama_edge{};
    ColorRgba cyclorama_center{};
    ColorRgba hud_glass{};
    ColorRgba shadow_color{};
};

inline const ThemeTokens& theme_tokens(ThemeId id) noexcept {
    static constexpr ThemeTokens kObsidian{
        .id = ThemeId::ObsidianStudio,
        .name = "Obsidian Studio",
        .is_dark = true,
        .surface0 = ColorRgba::from_hex_string("#0E1013"),
        .surface1 = ColorRgba::from_hex_string("#15181C"),
        .surface2 = ColorRgba::from_hex_string("#1E2228"),
        .surface3 = ColorRgba::from_hex_string("#292E36"),
        .surface_hover = ColorRgba::from_hex_string("#343B44"),
        .surface_well = ColorRgba::from_hex_string("#0B0D10"),
        .border = ColorRgba::from_hex_string("#363D47"),
        .border_control = ColorRgba::from_hex_string("#727B88"),
        .text_primary = ColorRgba::from_hex_string("#E8EBEF"),
        .text_secondary = ColorRgba::from_hex_string("#B9BFC8"),
        .text_muted = ColorRgba::from_hex_string("#969EA9"),
        .text_disabled = ColorRgba::from_hex_string("#79818C"),
        .text_on_accent = ColorRgba::from_hex_string("#121417"),
        .text_on_live = ColorRgba::from_hex_string("#0B120E"),
        .text_on_danger = ColorRgba::from_hex_string("#121417"),
        .accent_primary = ColorRgba::from_hex_string("#F5A524"),
        .accent_live = ColorRgba::from_hex_string("#3DDC97"),
        .accent_danger = ColorRgba::from_hex_string("#F25F5C"),
        .accent_signal = ColorRgba::from_hex_string("#5CC8FF"),
        .focus_ring = ColorRgba::from_hex_string("#7CC4FF"),
        .amber_tint = ColorRgba::from_hex_string("#3A2E14"),
        .amber_tint_text = ColorRgba::from_hex_string("#F5A524"),
        .led_off_fill = ColorRgba::from_hex_string("#22262D"),
        .led_off_ring = ColorRgba::from_hex_string("#727B88"),
        .wave_accent = ColorRgba::from_hex_string("#4ADE9A"),
        .wave_grid = ColorRgba::from_hex_string("#22272E"),
        .wave_stripe = ColorRgba::from_hex_string("#171A1E"),
        .cyclorama_edge = ColorRgba::from_hex_string("#0E1013"),
        .cyclorama_center = ColorRgba::from_hex_string("#1A1E24"),
        .hud_glass = ColorRgba::from_rgba(21u, 24u, 28u, 0.90f),
        .shadow_color = ColorRgba::from_rgba(0u, 0u, 0u, 0.50f),
    };

    static constexpr ThemeTokens kPrecision{
        .id = ThemeId::PrecisionLab,
        .name = "Precision Lab",
        .is_dark = false,
        .surface0 = ColorRgba::from_hex_string("#ECE9E3"),
        .surface1 = ColorRgba::from_hex_string("#F8F6F2"),
        .surface2 = ColorRgba::from_hex_string("#FFFFFF"),
        .surface3 = ColorRgba::from_hex_string("#EEEAE3"),
        .surface_hover = ColorRgba::from_hex_string("#E3DED4"),
        .surface_well = ColorRgba::from_hex_string("#E5E1D9"),
        .border = ColorRgba::from_hex_string("#D2CBBE"),
        .border_control = ColorRgba::from_hex_string("#7C7569"),
        .text_primary = ColorRgba::from_hex_string("#1B1E23"),
        .text_secondary = ColorRgba::from_hex_string("#3E4550"),
        .text_muted = ColorRgba::from_hex_string("#555D68"),
        .text_disabled = ColorRgba::from_hex_string("#7B818A"),
        .text_on_accent = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_live = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_danger = ColorRgba::from_hex_string("#FFFFFF"),
        .accent_primary = ColorRgba::from_hex_string("#9E5600"),
        // WCAG >= 5.0:1 on surface0, >= 4.6:1 on surface_well (LD readout) & >= 6.0:1 with #FFFFFF
        .accent_live = ColorRgba::from_hex_string("#097147"),
        // WCAG >= 4.7:1 on surface0 & >= 5.7:1 with #FFFFFF
        .accent_danger = ColorRgba::from_hex_string("#C52222"),
        .accent_signal = ColorRgba::from_hex_string("#0B6E99"),
        .focus_ring = ColorRgba::from_hex_string("#1A63D6"),
        .amber_tint = ColorRgba::from_hex_string("#FBEBCF"),
        .amber_tint_text = ColorRgba::from_hex_string("#8A4C00"),
        .led_off_fill = ColorRgba::from_hex_string("#E2DDD4"),
        .led_off_ring = ColorRgba::from_hex_string("#857E72"),
        .wave_accent = ColorRgba::from_hex_string("#0B7A4D"),
        .wave_grid = ColorRgba::from_hex_string("#E4DFD6"),
        .wave_stripe = ColorRgba::from_hex_string("#F3F0EA"),
        .cyclorama_edge = ColorRgba::from_hex_string("#ECE9E3"),
        .cyclorama_center = ColorRgba::from_hex_string("#F7F5F1"),
        .hud_glass = ColorRgba::from_rgba(248u, 246u, 242u, 0.92f),
        .shadow_color = ColorRgba::from_rgba(24u, 26u, 31u, 0.16f),
    };

    return (id == ThemeId::PrecisionLab) ? kPrecision : kObsidian;
}

inline float srgb_to_linear(float c) noexcept {
    const float clamped = std::clamp(c, 0.0f, 1.0f);
    if (clamped <= 0.04045f) {
        return clamped / 12.92f;
    }
    return std::pow((clamped + 0.055f) / 1.055f, 2.4f);
}

inline float relative_luminance(ColorRgba c) noexcept {
    return 0.2126f * srgb_to_linear(c.r) +
           0.7152f * srgb_to_linear(c.g) +
           0.0722f * srgb_to_linear(c.b);
}

inline float contrast_ratio(ColorRgba a, ColorRgba b) noexcept {
    const float la = relative_luminance(a);
    const float lb = relative_luminance(b);
    const float hi = std::max(la, lb);
    const float lo = std::min(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

inline std::string_view lighting_rig_name(LightingRig rig) noexcept {
    switch (rig) {
    case LightingRig::Studio: return "Studio";
    case LightingRig::KeyShot: return "KeyShot";
    case LightingRig::DarkLab: return "Low-Key";
    }
    return "Studio";
}

} // namespace vzlab::bench::d3d
