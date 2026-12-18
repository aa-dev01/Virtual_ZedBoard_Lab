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

// Design System v2 "Precision Lab Instrument" (Obsidian Lab dark / Drafting Vellum light).
//
// The board is the only hero: docked chrome is one flat tonal `chrome` surface, buttons are
// ghosts (transparent at rest, `hover` / `pressed` fills), selection is a tonal `selected` fill,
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
    std::string_view name{"Obsidian Lab"};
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
        .name = "Obsidian Lab",
        .is_dark = true,
        .canvas_center = ColorRgba::from_hex_string("#1A1D22"),
        .canvas_edge = ColorRgba::from_hex_string("#0C0E11"),
        .chrome = ColorRgba::from_hex_string("#111316"),
        .raised = ColorRgba::from_hex_string("#1A1D21"),
        .well = ColorRgba::from_hex_string("#0A0B0D"),
        .hover = ColorRgba::from_hex(0xFFFFFF, 0.06f),
        .pressed = ColorRgba::from_hex(0xFFFFFF, 0.10f),
        .selected = ColorRgba::from_hex(0xFFFFFF, 0.08f),
        .hairline = ColorRgba::from_hex(0xFFFFFF, 0.07f),
        .hairline_float = ColorRgba::from_hex(0xFFFFFF, 0.12f),
        .shadow_float = ColorRgba::from_hex(0x000000, 0.45f),
        .shadow_float_y = 8.0f,
        .shadow_float_blur = 24.0f,
        .text_primary = ColorRgba::from_hex_string("#E7E9EC"),
        .text_secondary = ColorRgba::from_hex_string("#A1A7AF"),
        .text_tertiary = ColorRgba::from_hex_string("#7D848D"),
        .live = ColorRgba::from_hex_string("#3DDC97"),
        .run_fill = ColorRgba::from_hex_string("#2C9C6A"),
        .run_text = ColorRgba::from_hex_string("#06140D"),
        .signal = ColorRgba::from_hex_string("#5CC8FF"),
        .warn = ColorRgba::from_hex_string("#F5A524"),
        .fault = ColorRgba::from_hex_string("#F25F5C"),
        .focus = ColorRgba::from_hex_string("#7CC4FF"),
        .switch_recess = ColorRgba::from_hex_string("#0A0B0D"),
        .switch_actuator = ColorRgba::from_hex_string("#6E747D"),
        .switch_marker = ColorRgba::from_hex_string("#0A0B0D"),
        // Legacy aliases.
        .surface0 = ColorRgba::from_hex_string("#0C0E11"),
        .surface1 = ColorRgba::from_hex_string("#111316"),
        .surface2 = ColorRgba::from_hex_string("#1A1D21"),
        .surface3 = ColorRgba::from_hex_string("#1F2226"),
        .surface_hover = ColorRgba::from_hex_string("#272A2E"),
        .surface_well = ColorRgba::from_hex_string("#0A0B0D"),
        .border = ColorRgba::from_hex_string("#2E2F32"),
        .border_control = ColorRgba::from_hex_string("#3A3E44"),
        .text_muted = ColorRgba::from_hex_string("#7D848D"),
        .text_disabled = ColorRgba::from_hex_string("#5F656D"),
        .text_on_accent = ColorRgba::from_hex_string("#121417"),
        .text_on_live = ColorRgba::from_hex_string("#06140D"),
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
        .cyclorama_edge = ColorRgba::from_hex_string("#0C0E11"),
        .cyclorama_center = ColorRgba::from_hex_string("#1A1D22"),
        .hud_glass = ColorRgba::from_rgba(26u, 29u, 33u, 0.96f),
        .shadow_color = ColorRgba::from_rgba(0u, 0u, 0u, 0.45f),
    };

    static constexpr ThemeTokens kPrecision{
        .id = ThemeId::PrecisionLab,
        .name = "Drafting Vellum",
        .is_dark = false,
        .canvas_center = ColorRgba::from_hex_string("#F7F6F3"),
        .canvas_edge = ColorRgba::from_hex_string("#E6E4DF"),
        .chrome = ColorRgba::from_hex_string("#F3F2EE"),
        .raised = ColorRgba::from_hex_string("#FFFFFF"),
        .well = ColorRgba::from_hex_string("#E9E7E2"),
        .hover = ColorRgba::from_hex(0x000000, 0.045f),
        .pressed = ColorRgba::from_hex(0x000000, 0.08f),
        .selected = ColorRgba::from_hex(0x000000, 0.06f),
        .hairline = ColorRgba::from_hex(0x000000, 0.08f),
        .hairline_float = ColorRgba::from_hex(0x000000, 0.12f),
        .shadow_float = ColorRgba::from_hex(0x14161A, 0.12f),
        .shadow_float_y = 6.0f,
        .shadow_float_blur = 20.0f,
        .text_primary = ColorRgba::from_hex_string("#15171A"),
        .text_secondary = ColorRgba::from_hex_string("#4B515A"),
        .text_tertiary = ColorRgba::from_hex_string("#656B74"),
        .live = ColorRgba::from_hex_string("#0B7A4D"),
        .run_fill = ColorRgba::from_hex_string("#0B7A4D"),
        .run_text = ColorRgba::from_hex_string("#FFFFFF"),
        .signal = ColorRgba::from_hex_string("#0A6E9E"),
        .warn = ColorRgba::from_hex_string("#A35A00"),
        .fault = ColorRgba::from_hex_string("#C42B2B"),
        .focus = ColorRgba::from_hex_string("#1A63D6"),
        .switch_recess = ColorRgba::from_hex_string("#7E838B"),
        .switch_actuator = ColorRgba::from_hex_string("#FFFFFF"),
        .switch_marker = ColorRgba::from_hex_string("#4B515A"),
        // Legacy aliases.
        .surface0 = ColorRgba::from_hex_string("#E6E4DF"),
        .surface1 = ColorRgba::from_hex_string("#F3F2EE"),
        .surface2 = ColorRgba::from_hex_string("#FFFFFF"),
        .surface3 = ColorRgba::from_hex_string("#EAE9E5"),
        .surface_hover = ColorRgba::from_hex_string("#E0DFDB"),
        .surface_well = ColorRgba::from_hex_string("#E9E7E2"),
        .border = ColorRgba::from_hex_string("#D6D5D1"),
        .border_control = ColorRgba::from_hex_string("#BDBAB3"),
        .text_muted = ColorRgba::from_hex_string("#656B74"),
        .text_disabled = ColorRgba::from_hex_string("#8A8F96"),
        .text_on_accent = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_live = ColorRgba::from_hex_string("#FFFFFF"),
        .text_on_danger = ColorRgba::from_hex_string("#FFFFFF"),
        .accent_primary = ColorRgba::from_hex_string("#A35A00"),
        .accent_live = ColorRgba::from_hex_string("#0B7A4D"),
        .accent_danger = ColorRgba::from_hex_string("#C42B2B"),
        .accent_signal = ColorRgba::from_hex_string("#0A6E9E"),
        .focus_ring = ColorRgba::from_hex_string("#1A63D6"),
        .amber_tint = ColorRgba::from_hex_string("#FBEBCF"),
        .amber_tint_text = ColorRgba::from_hex_string("#8A4C00"),
        .led_off_fill = ColorRgba::from_hex_string("#E2DDD4"),
        .led_off_ring = ColorRgba::from_hex_string("#857E72"),
        .wave_accent = ColorRgba::from_hex_string("#0B7A4D"),
        .wave_grid = ColorRgba::from_hex_string("#E4DFD6"),
        .wave_stripe = ColorRgba::from_hex_string("#F3F0EA"),
        .cyclorama_edge = ColorRgba::from_hex_string("#E6E4DF"),
        .cyclorama_center = ColorRgba::from_hex_string("#F7F6F3"),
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
