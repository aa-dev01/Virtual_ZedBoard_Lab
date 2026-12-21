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

// "Night Bench" (dark) and "Day Bench" (light): the board lies on a slate-blue ESD mat, docked
// panels take their tone from that mat, and `accent` is the gold of the board's own pads.
//
// The board is the hero: docked chrome is one flat tonal `chrome` surface, buttons are ghosts (transparent at rest, `hover` / `pressed` fills), selection is a tonal `selected` fill,
// and a stroke exists only on floating surfaces (`hairline_float`) or as the keyboard `focus`
// ring. Colour is semantic only: `live` (running / logic 1), `run_fill` (the one filled button),
// `signal` (probe, AR, hardware selection), `warn` (armed trigger, X state, warnings -- never UI
// selection) and `fault` (fault, offline, powered off). Translucent tokens (hover, pressed,
// selected, hairlines) are composited over their surface with composite_over().
//
// The legacy fields below the v2 block keep the not-yet-restyled panels (Hardware Deck, Scope,
// Video, Inspector) compiling; their values are derived from the v2 palette so every surface
// shares one tonal family until those panels move to the v2 tokens.
struct ThemeTokens {
    ThemeId id{ThemeId::ObsidianStudio};
    std::string_view name{"Night Bench"};
    bool is_dark{true};

    // ---- v2 surfaces & elevation ----
    ColorRgba canvas_center{};  // 3D cyclorama centre
    ColorRgba canvas_edge{};    // 3D cyclorama edge / viewport scrim base
    ColorRgba chrome{};         // ALL docked chrome (top bar, deck, drawers)
    ColorRgba raised{};         // floating surfaces only (popovers, menus, tooltips, HUD cards)
    ColorRgba well{};           // waveform canvas, VGA bezel, text fields
    ColorRgba hover{};          // ghost-control hover fill (translucent)
    ColorRgba pressed{};        // ghost-control pressed fill (translucent)
    ColorRgba selected{};       // active segment / toggled control (tonal, translucent)
    ColorRgba hairline{};       // zone dividers only (translucent)
    ColorRgba hairline_float{}; // 1 px edge on floating surfaces (translucent)
    ColorRgba shadow_float{};   // floating-surface shadow colour
    float shadow_float_y{8.0f};
    float shadow_float_blur{24.0f};

    // ---- v2 text & semantic accents ----
    ColorRgba text_primary{};
    ColorRgba text_secondary{};
    ColorRgba text_tertiary{}; // legends & hints (11 px minimum)
    ColorRgba accent{}; // ENIG gold: primary action, selected tab, headings
    ColorRgba live{};
    ColorRgba run_fill{};
    ColorRgba run_text{};
    ColorRgba signal{};
    ColorRgba warn{};
    ColorRgba fault{};
    ColorRgba focus{};

    // ---- v2 hardware faceplate (deck slide switches) ----
    // The actuator's position is the switch state, so actuator vs recess must read >= 3:1 (and
    // the engraved position ridge >= 3:1 on the actuator) in both themes and in grayscale.
    ColorRgba switch_recess{};
    ColorRgba switch_actuator{};
    ColorRgba switch_marker{};

    // ---- Legacy aliases (derived from the v2 palette) ----
    ColorRgba surface0{};
    ColorRgba surface1{};
    ColorRgba surface2{};
    ColorRgba surface3{};
    ColorRgba surface_hover{};
    ColorRgba surface_well{};
    ColorRgba border{};
    ColorRgba border_control{};
    ColorRgba text_muted{};
    ColorRgba text_disabled{};
    ColorRgba text_on_accent{};
    ColorRgba text_on_live{};
    ColorRgba text_on_danger{};
    ColorRgba accent_primary{}; // amber == warn (armed trigger / warnings only)
    ColorRgba accent_live{};
    ColorRgba accent_danger{};
    ColorRgba accent_signal{};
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

// Source-over composite of a (possibly translucent) colour onto an opaque background.
inline constexpr ColorRgba composite_over(ColorRgba fg, ColorRgba bg) noexcept {
    const float a = std::clamp(fg.a, 0.0f, 1.0f);
    return {
        fg.r * a + bg.r * (1.0f - a),
        fg.g * a + bg.g * (1.0f - a),
        fg.b * a + bg.b * (1.0f - a),
        1.0f,
    };
}

inline const ThemeTokens& theme_tokens(ThemeId id) noexcept {
    static constexpr ThemeTokens kObsidian{
        .id = ThemeId::ObsidianStudio,
        .name = "Night Bench",
        .is_dark = true,
        .canvas_center = ColorRgba::from_hex_string("#2C3946"),
        .canvas_edge = ColorRgba::from_hex_string("#151C24"),
        .chrome = ColorRgba::from_hex_string("#1B232C"),
        .raised = ColorRgba::from_hex_string("#27323E"),
        .well = ColorRgba::from_hex_string("#111820"),
        .hover = ColorRgba::from_hex(0xD6E6F5, 0.08f),
        .pressed = ColorRgba::from_hex(0xD6E6F5, 0.15f),
        .selected = ColorRgba::from_hex(0xD6E6F5, 0.12f),
        .hairline = ColorRgba::from_hex(0xD6E6F5, 0.11f),
        .hairline_float = ColorRgba::from_hex(0xD6E6F5, 0.18f),
        .shadow_float = ColorRgba::from_hex(0x000000, 0.45f),
        .shadow_float_y = 8.0f,
        .shadow_float_blur = 24.0f,
        .text_primary = ColorRgba::from_hex_string("#F2F5F8"),
        .text_secondary = ColorRgba::from_hex_string("#BBC6D1"),
        .text_tertiary = ColorRgba::from_hex_string("#97A5B3"),
        .accent = ColorRgba::from_hex_string("#EDB94F"),
        .live = ColorRgba::from_hex_string("#4FE09A"),
        .run_fill = ColorRgba::from_hex_string("#EDB94F"),
        .run_text = ColorRgba::from_hex_string("#1E1604"),
        .signal = ColorRgba::from_hex_string("#62CCFF"),
        .warn = ColorRgba::from_hex_string("#FF9A4D"),
        .fault = ColorRgba::from_hex_string("#FF7A75"),
        .focus = ColorRgba::from_hex_string("#8FD2FF"),
        .switch_recess = ColorRgba::from_hex_string("#0D1319"),
        .switch_actuator = ColorRgba::from_hex_string("#A9B5C1"),
        .switch_marker = ColorRgba::from_hex_string("#1B232C"),
        // Legacy aliases.
        .surface0 = ColorRgba::from_hex_string("#151C24"),
        .surface1 = ColorRgba::from_hex_string("#1B232C"),
        .surface2 = ColorRgba::from_hex_string("#27323E"),
        .surface3 = ColorRgba::from_hex_string("#2B3744"),
        .surface_hover = ColorRgba::from_hex_string("#354352"),
        .surface_well = ColorRgba::from_hex_string("#111820"),
        .border = ColorRgba::from_hex_string("#34414E"),
        .border_control = ColorRgba::from_hex_string("#4A5A6A"),
        .text_muted = ColorRgba::from_hex_string("#97A5B3"),
        .text_disabled = ColorRgba::from_hex_string("#6B7988"),
        .text_on_accent = ColorRgba::from_hex_string("#1E1604"),
        .text_on_live = ColorRgba::from_hex_string("#06180F"),
        .text_on_danger = ColorRgba::from_hex_string("#1C0706"),
        .accent_primary = ColorRgba::from_hex_string("#EDB94F"),
        .accent_live = ColorRgba::from_hex_string("#4FE09A"),
        .accent_danger = ColorRgba::from_hex_string("#FF7A75"),
        .accent_signal = ColorRgba::from_hex_string("#62CCFF"),
        .focus_ring = ColorRgba::from_hex_string("#8FD2FF"),
        .amber_tint = ColorRgba::from_hex_string("#40351C"),
        .amber_tint_text = ColorRgba::from_hex_string("#F4CB77"),
        .led_off_fill = ColorRgba::from_hex_string("#2F3B47"),
        .led_off_ring = ColorRgba::from_hex_string("#7E8D9B"),
        .wave_accent = ColorRgba::from_hex_string("#4FE09A"),
        .wave_grid = ColorRgba::from_hex_string("#25303B"),
        .wave_stripe = ColorRgba::from_hex_string("#161E27"),
        .cyclorama_edge = ColorRgba::from_hex_string("#151C24"),
        .cyclorama_center = ColorRgba::from_hex_string("#2C3946"),
        .hud_glass = ColorRgba::from_rgba(39u, 50u, 62u, 0.96f),
        .shadow_color = ColorRgba::from_rgba(0u, 0u, 0u, 0.45f),
    };

    static constexpr ThemeTokens kPrecision{
        .id = ThemeId::PrecisionLab,
        .name = "Day Bench",
        .is_dark = false,
        .canvas_center = ColorRgba::from_hex_string("#DDE4EA"),
        .canvas_edge = ColorRgba::from_hex_string("#BECAD4"),
        .chrome = ColorRgba::from_hex_string("#F4F7F9"),
        .raised = ColorRgba::from_hex_string("#FFFFFF"),
        .well = ColorRgba::from_hex_string("#E4EAEF"),
        .hover = ColorRgba::from_hex(0x10283C, 0.06f),
        .pressed = ColorRgba::from_hex(0x10283C, 0.12f),
        .selected = ColorRgba::from_hex(0x10283C, 0.09f),
        .hairline = ColorRgba::from_hex(0x10283C, 0.13f),
        .hairline_float = ColorRgba::from_hex(0x10283C, 0.18f),
        .shadow_float = ColorRgba::from_hex(0x14161A, 0.12f),
        .shadow_float_y = 6.0f,
        .shadow_float_blur = 20.0f,
        .text_primary = ColorRgba::from_hex_string("#131C25"),
        .text_secondary = ColorRgba::from_hex_string("#3F4E5C"),
        .text_tertiary = ColorRgba::from_hex_string("#566573"),
        .accent = ColorRgba::from_hex_string("#8F5E00"),
        .live = ColorRgba::from_hex_string("#08734A"),
        .run_fill = ColorRgba::from_hex_string("#8F5E00"),
        .run_text = ColorRgba::from_hex_string("#FFFFFF"),
        .signal = ColorRgba::from_hex_string("#0A6594"),
        .warn = ColorRgba::from_hex_string("#A84300"),
        .fault = ColorRgba::from_hex_string("#BC2626"),
        .focus = ColorRgba::from_hex_string("#1A5FCC"),
        .switch_recess = ColorRgba::from_hex_string("#6F7E8B"),
        .switch_actuator = ColorRgba::from_hex_string("#FFFFFF"),
        .switch_marker = ColorRgba::from_hex_string("#3F4E5C"),
        // Legacy aliases.
        .surface0 = ColorRgba::from_hex_string("#D3DCE3"),
        .surface1 = ColorRgba::from_hex_string("#F4F7F9"),
        .surface2 = ColorRgba::from_hex_string("#FFFFFF"),
        .surface3 = ColorRgba::from_hex_string("#E8EDF1"),
        .surface_hover = ColorRgba::from_hex_string("#DCE3E9"),
        .surface_well = ColorRgba::from_hex_string("#E4EAEF"),
        .border = ColorRgba::from_hex_string("#CBD5DD"),
        .border_control = ColorRgba::from_hex_string("#A6B4C0"),
        .text_muted = ColorRgba::from_hex_string("#566573"),
        .text_disabled = ColorRgba::from_hex_string("#84919D"),
        .text_on_accent = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_live = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_danger = ColorRgba::from_hex_string("#FFFFFF"),
        .accent_primary = ColorRgba::from_hex_string("#8F5E00"),
        .accent_live = ColorRgba::from_hex_string("#08734A"),
        .accent_danger = ColorRgba::from_hex_string("#BC2626"),
        .accent_signal = ColorRgba::from_hex_string("#0A6594"),
        .focus_ring = ColorRgba::from_hex_string("#1A5FCC"),
        .amber_tint = ColorRgba::from_hex_string("#F8E6BF"),
        .amber_tint_text = ColorRgba::from_hex_string("#6E4700"),
        .led_off_fill = ColorRgba::from_hex_string("#D3DCE3"),
        .led_off_ring = ColorRgba::from_hex_string("#6F7E8B"),
        .wave_accent = ColorRgba::from_hex_string("#08734A"),
        .wave_grid = ColorRgba::from_hex_string("#D5DDE4"),
        .wave_stripe = ColorRgba::from_hex_string("#EEF2F5"),
        .cyclorama_edge = ColorRgba::from_hex_string("#BECAD4"),
        .cyclorama_center = ColorRgba::from_hex_string("#DDE4EA"),
        .hud_glass = ColorRgba::from_rgba(255u, 255u, 255u, 0.97f),
        .shadow_color = ColorRgba::from_rgba(20u, 22u, 26u, 0.12f),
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
