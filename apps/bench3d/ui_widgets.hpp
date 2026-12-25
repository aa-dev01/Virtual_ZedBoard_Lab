#pragma once

#include "bench/3d/theme.hpp"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace vzlab::bench::d3d::ui {

inline constexpr ImGuiWindowFlags kChromeFlags =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
inline constexpr ImGuiWindowFlags kHudFlags =
    kChromeFlags | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing;
inline constexpr ImGuiWindowFlags kHudPassiveFlags =
    kHudFlags | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;

inline ImVec4 to_imvec4(ColorRgba c, float alpha_mul = 1.0f) noexcept {
    return ImVec4(c.r, c.g, c.b, std::clamp(c.a * alpha_mul, 0.0f, 1.0f));
}
inline ImU32 to_imu32(ColorRgba c, float alpha_mul = 1.0f) noexcept {
    return ImGui::ColorConvertFloat4ToU32(to_imvec4(c, alpha_mul));
}
inline ColorRgba lerp_rgba(ColorRgba a, ColorRgba b, float t) noexcept {
    const float k = std::clamp(t, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
}

enum class FontRole : uint8_t { Sans, Semi, Mono, MonoBold };

enum class IconId : uint8_t {
    Play = 0, Pause, Step, Reset, Sun, Moon, PanelRight, OverflowDots,
    Search, ChipZ, Check, ChevronDown, Clear, Close, PopOut, Fit,
    Ortho, Save, Plus, Minus, Record, Folder,
};

struct StudioUiContext {
    const ThemeTokens* theme{&theme_tokens(ThemeId::ObsidianStudio)};
    float dpi_scale{1.0f}, fb_scale{1.0f}, dt_s{0.016f};
    bool deterministic{false}, any_animating{false}, tooltip_pending{false};
    bool suppress_tooltips{false}, shortcut_xray{false};
    ImFont* font_sans{nullptr};
    ImFont* font_semibold{nullptr};
    ImFont* font_mono{nullptr};
    ImFont* font_mono_bold{nullptr};
    struct { ImVec2 min{}; float pad_y{}, width{}; bool active{false}; } card{};

    float px(float logical) const noexcept { return logical * dpi_scale; }
    float safe_fb_scale() const noexcept { return (std::isfinite(fb_scale) && fb_scale > 0.0f) ? fb_scale : 1.0f; }
    float snap(float v) const noexcept { const float s = safe_fb_scale(); return std::round(v * s) / s; }
    ImVec2 snap(ImVec2 p) const noexcept { return ImVec2(snap(p.x), snap(p.y)); }
    float px_snap(float logical) const noexcept { return snap(logical * dpi_scale); }
    float stroke(float pt = 1.0f) const noexcept { const float s = safe_fb_scale(); return std::max(1.0f, std::round(pt * s)) / s; }
    float hairline() const noexcept { return 1.0f / safe_fb_scale(); }
    float font_px(int logical_px) const noexcept { return std::round(static_cast<float>(std::max(12, logical_px)) * dpi_scale); }
    float font_mono_px(int logical_px) const noexcept { return font_px(logical_px); }
    ImFont* semi() const noexcept { return font_semibold ? font_semibold : font_sans; }
    ImFont* mono() const noexcept { return font_mono ? font_mono : font_sans; }
    ImFont* mono_bold() const noexcept { return font_mono_bold ? font_mono_bold : mono(); }
    ImFont* font(FontRole r) const noexcept {
        switch (r) {
        case FontRole::Semi:     return semi();
        case FontRole::Mono:     return mono();
        case FontRole::MonoBold: return mono_bold();
        default:                 return font_sans;
        }
    }
    float animate_id(ImGuiID id, bool target, float duration_s = 0.14f);
};

struct ScopedFont {
    explicit ScopedFont(ImFont* f, float sz) { ImGui::PushFont(f, sz); }
    ScopedFont(const StudioUiContext& c, FontRole r, int px) { ImGui::PushFont(c.font(r), c.font_px(px)); }
    ~ScopedFont() { ImGui::PopFont(); }
    ScopedFont(const ScopedFont&) = delete;
    ScopedFont& operator=(const ScopedFont&) = delete;
};

struct ScopedCard {
    StudioUiContext& ctx;
    ScopedCard(StudioUiContext& c, const char* id);
    ~ScopedCard();
    ScopedCard(const ScopedCard&) = delete;
    ScopedCard& operator=(const ScopedCard&) = delete;
};

struct ScopedWindow {
    bool visible{false};
    int vars{0}, cols{0};
    ScopedWindow(
        const char* name, ImVec2 pos, ImVec2 size, ImGuiWindowFlags flags,
        ImVec2 pad = ImVec2(0.0f, 0.0f), float rounding = 0.0f, float border = -1.0f,
        std::optional<ColorRgba> bg = std::nullopt, std::optional<ColorRgba> border_col = std::nullopt);
    ~ScopedWindow();
    explicit operator bool() const noexcept { return visible; }
    ScopedWindow(const ScopedWindow&) = delete;
    ScopedWindow& operator=(const ScopedWindow&) = delete;
};

struct ScopedPopup {
    bool open{false};
    ScopedPopup(const StudioUiContext& ctx, const char* id, ImVec2 pad_l = ImVec2(12.0f, 10.0f), float rnd_l = 10.0f,
                float min_w_l = 0.0f, float max_w_l = 0.0f, float max_h_l = 0.0f);
    ~ScopedPopup();
    explicit operator bool() const noexcept { return open; }
    ScopedPopup(const ScopedPopup&) = delete;
    ScopedPopup& operator=(const ScopedPopup&) = delete;
};

void apply_studio_theme(const ThemeTokens& t, float dpi_scale);
ImVec2 text_size(const StudioUiContext& ctx, FontRole r, int px, const char* s, float wrap_w = -1.0f);
ImVec2 draw_text(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, ImVec2 pos, ColorRgba col, const char* s, float alpha = 1.0f);
ImVec2 draw_text_mid(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, float x, float mid_y, ColorRgba col, const char* s, float alpha = 1.0f);
ImVec2 draw_text_center(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, ImVec2 center, ColorRgba col, const char* s, float alpha = 1.0f);
void text_colored(const StudioUiContext& ctx, FontRole r, int px, ColorRgba col, const char* s, bool wrap = false);

void draw_soft_shadow(ImDrawList* dl, ImVec2 lo, ImVec2 hi, float r, ColorRgba col, float spread, float y_off = 2.0f);
void floating_panel(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r, float alpha = 1.0f, float spread_l = 10.0f, float y_off_l = 3.0f);
void draw_chevron_down(ImDrawList* dl, ImVec2 c, float sz, ImU32 col);
void draw_vector_icon(ImDrawList* dl, IconId icon, ImVec2 c, float sz, ImU32 col);
void crisp_frame(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, ImU32 fill, ImU32 border, float r, float border_pt = 1.0f);
void crisp_hline(ImDrawList* dl, const StudioUiContext& ctx, float x0, float x1, float y, ImU32 col, float pt = 1.0f);
void crisp_vline(ImDrawList* dl, const StudioUiContext& ctx, float x, float y0, float y1, ImU32 col, float pt = 1.0f);
void hairline(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, std::optional<ColorRgba> col = std::nullopt);
void readout_well(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r);

bool any_popup_open() noexcept;
bool show_keyboard_focus_ring() noexcept;
void draw_focus_ring(StudioUiContext& ctx, ImDrawList* dl, ImVec2 p0, ImVec2 p1, float rounding);
void studio_tooltip(StudioUiContext& ctx, const char* text, const char* shortcut = nullptr);
void status_chip(StudioUiContext& ctx, const char* label, ColorRgba dot_col, std::optional<ColorRgba> bg_override = std::nullopt);
void draw_xray_badge(ImDrawList* dl, StudioUiContext& ctx, ImVec2 center, const char* text);
void xray_last_item(StudioUiContext& ctx, const char* shortcut);
float keycap_width(StudioUiContext& ctx, const char* text);
void draw_keycap(ImDrawList* dl, StudioUiContext& ctx, ImVec2 p0, const char* text, float height, ImU32 bg, ImU32 border, ImU32 fg);

enum class BtnTone : uint8_t { Ghost, Tonal, Selected, Run, Accent, Raised, Hold };

struct BtnSpec {
    const char* label{nullptr};
    std::optional<IconId> icon{};
    const char* tooltip{nullptr};
    const char* shortcut{nullptr};
    const char* keycap{nullptr};
    BtnTone tone{BtnTone::Ghost};
    float height{30.0f}, min_w{0.0f}, icon_px{15.0f};
    int label_px{13};
    bool disabled{false}, active{false};
    ColorRgba active_col{};
};

float studio_button_width(StudioUiContext& ctx, const BtnSpec& s);
bool studio_button(StudioUiContext& ctx, const char* id_str, const BtnSpec& s);

inline bool ghost_icon_button(
    StudioUiContext& ctx, const char* id_str, IconId icon, const char* tooltip,
    const char* shortcut = nullptr, float sz = 32.0f, bool active = false, bool disabled = false) {
    return studio_button(ctx, id_str, {
        .icon = icon, .tooltip = tooltip, .shortcut = shortcut,
        .tone = active ? BtnTone::Selected : BtnTone::Ghost,
        .height = sz, .min_w = sz, .icon_px = 16.0f, .disabled = disabled,
    });
}

enum class SegStyle : uint8_t { Underline, Pills };

float studio_segments_width(StudioUiContext& ctx, const char* const* labels, int count, float item_pad_logical);
int studio_segments(
    StudioUiContext& ctx, const char* id_prefix, const char* const* labels, int count, int active_idx,
    SegStyle style, float height_or_top, float bottom_or_unused = 0.0f, float hairline_px = 0.0f,
    float item_pad_logical = 12.0f, const char* const* tooltips = nullptr, const char* const* shortcuts = nullptr,
    bool fill_width = false);

bool studio_combo(
    StudioUiContext& ctx, const char* id_str, int& current_idx, const char* const* items, int item_count,
    float width_px, const char* tooltip = nullptr, bool disabled = false, float height_logical = 30.0f,
    bool text_dropdown = false);
bool studio_toggle(
    StudioUiContext& ctx, const char* id_str, const char* label, bool& value,
    const char* tooltip = nullptr, bool accent_emerald = true);
bool studio_slider(
    StudioUiContext& ctx, const char* id, const char* label, float& value, float lo, float hi,
    const char* fmt, float width);
void section_label(StudioUiContext& ctx, const char* title, bool top_space = true);
void pin_badge(StudioUiContext& ctx, const char* text, float fixed_w_px = 0.0f);
bool vertical_slide_switch(
    StudioUiContext& ctx, const char* id_str, bool on, float col_w_px,
    const char* tooltip = nullptr, float track_w_logical = 14.0f, float track_h_logical = 28.0f);
void led_lamp(
    StudioUiContext& ctx, const char* label, bool on, bool is_x, bool is_z, bool fault,
    float col_w_px = 0.0f, const char* tooltip = nullptr, float pwm_duty = -1.0f);

} // namespace vzlab::bench::d3d::ui
