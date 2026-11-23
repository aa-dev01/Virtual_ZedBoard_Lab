#pragma once

#include "bench/3d/theme.hpp"
#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vzlab::bench::d3d::ui {

inline ImVec4 to_imvec4(ColorRgba c, float alpha_mul = 1.0f) noexcept {
    return ImVec4(c.r, c.g, c.b, std::clamp(c.a * alpha_mul, 0.0f, 1.0f));
}

inline ImU32 to_imu32(ColorRgba c, float alpha_mul = 1.0f) noexcept {
    return ImGui::ColorConvertFloat4ToU32(to_imvec4(c, alpha_mul));
}

inline ColorRgba lerp_rgba(ColorRgba a, ColorRgba b, float t) noexcept {
    const float k = std::clamp(t, 0.0f, 1.0f);
    return {
        a.r + (b.r - a.r) * k,
        a.g + (b.g - a.g) * k,
        a.b + (b.b - a.b) * k,
        a.a + (b.a - a.a) * k,
    };
}

inline ImU32 lerp_imu32(ColorRgba a, ColorRgba b, float t, float alpha_mul = 1.0f) noexcept {
    return to_imu32(lerp_rgba(a, b, t), alpha_mul);
}

inline void apply_studio_theme(const ThemeTokens& t, float dpi_scale) {
    const float s = std::clamp(dpi_scale, 0.75f, 3.0f);
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();

    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;
    style.TabBarBorderSize = 0.0f;
    style.TabBarOverlineSize = 0.0f;
    style.ImageBorderSize = 0.0f;
    style.SeparatorTextBorderSize = 0.0f;

    style.WindowRounding = 8.0f * s;
    style.ChildRounding = 8.0f * s;
    style.PopupRounding = 8.0f * s;
    style.FrameRounding = 6.0f * s;
    style.GrabRounding = 6.0f * s;
    style.TabRounding = 6.0f * s;
    style.ScrollbarSize = 6.0f * s;
    style.ScrollbarRounding = 4.0f * s;
    style.ScrollbarPadding = 2.0f * s;

    style.WindowPadding = ImVec2(12.0f * s, 12.0f * s);
    style.FramePadding = ImVec2(10.0f * s, 6.0f * s);
    style.ItemSpacing = ImVec2(8.0f * s, 8.0f * s);
    style.ItemInnerSpacing = ImVec2(6.0f * s, 4.0f * s);
    style.CellPadding = ImVec2(8.0f * s, 5.0f * s);
    style.WindowMinSize = ImVec2(24.0f * s, 20.0f * s);
    style.GrabMinSize = 12.0f * s;
    style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
    style.AntiAliasedLines = true;
    style.AntiAliasedFill = true;

    auto& c = style.Colors;
    const ImVec4 clear{0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_Text]                 = to_imvec4(t.text_primary);
    c[ImGuiCol_TextDisabled]         = to_imvec4(t.text_disabled);
    c[ImGuiCol_WindowBg]             = to_imvec4(t.surface1);
    c[ImGuiCol_ChildBg]              = to_imvec4(t.surface2);
    c[ImGuiCol_PopupBg]              = to_imvec4(t.surface2, 0.99f);
    c[ImGuiCol_Border]               = to_imvec4(t.border);
    c[ImGuiCol_BorderShadow]         = clear;
    c[ImGuiCol_FrameBg]              = to_imvec4(t.surface3);
    c[ImGuiCol_FrameBgHovered]       = to_imvec4(t.surface_hover);
    c[ImGuiCol_FrameBgActive]        = to_imvec4(t.surface_hover);
    c[ImGuiCol_TitleBg]              = to_imvec4(t.surface1);
    c[ImGuiCol_TitleBgActive]        = to_imvec4(t.surface1);
    c[ImGuiCol_TitleBgCollapsed]     = to_imvec4(t.surface1);
    c[ImGuiCol_MenuBarBg]            = to_imvec4(t.surface1);
    c[ImGuiCol_ScrollbarBg]          = clear;
    c[ImGuiCol_ScrollbarGrab]        = to_imvec4(t.text_muted, 0.40f);
    c[ImGuiCol_ScrollbarGrabHovered] = to_imvec4(t.text_secondary, 0.70f);
    c[ImGuiCol_ScrollbarGrabActive]  = to_imvec4(t.text_primary, 0.88f);
    c[ImGuiCol_CheckMark]            = to_imvec4(t.accent_primary);
    c[ImGuiCol_SliderGrab]           = to_imvec4(t.accent_primary);
    c[ImGuiCol_SliderGrabActive]     = to_imvec4(t.accent_primary);
    c[ImGuiCol_Button]               = to_imvec4(t.surface3);
    c[ImGuiCol_ButtonHovered]        = to_imvec4(t.surface_hover);
    c[ImGuiCol_ButtonActive]         = to_imvec4(t.amber_tint);
    c[ImGuiCol_Header]               = to_imvec4(t.surface3);
    c[ImGuiCol_HeaderHovered]        = to_imvec4(t.surface_hover);
    c[ImGuiCol_HeaderActive]         = to_imvec4(t.amber_tint);
    c[ImGuiCol_Separator]            = to_imvec4(t.border);
    c[ImGuiCol_SeparatorHovered]     = to_imvec4(t.accent_primary, 0.70f);
    c[ImGuiCol_SeparatorActive]      = to_imvec4(t.accent_primary);
    c[ImGuiCol_ResizeGrip]           = clear;
    c[ImGuiCol_ResizeGripHovered]    = clear;
    c[ImGuiCol_ResizeGripActive]     = clear;
    c[ImGuiCol_Tab]                  = to_imvec4(t.surface2);
    c[ImGuiCol_TabHovered]           = to_imvec4(t.surface_hover);
    c[ImGuiCol_TabSelected]          = to_imvec4(t.surface3);
    c[ImGuiCol_TabDimmed]            = to_imvec4(t.surface1);
    c[ImGuiCol_TabDimmedSelected]    = to_imvec4(t.surface2);
    c[ImGuiCol_TableHeaderBg]        = to_imvec4(t.surface3);
    c[ImGuiCol_TableBorderStrong]    = to_imvec4(t.border);
    c[ImGuiCol_TableBorderLight]     = to_imvec4(t.border, 0.65f);
    c[ImGuiCol_TableRowBg]           = clear;
    c[ImGuiCol_TableRowBgAlt]        = to_imvec4(t.wave_stripe, 0.80f);
    c[ImGuiCol_TextSelectedBg]       = to_imvec4(t.accent_primary, 0.28f);
    c[ImGuiCol_NavCursor]            = to_imvec4(t.accent_primary, 0.85f);
}

enum class IconId : uint8_t {
    Play = 0,
    Pause,
    Step,
    Reset,
    Camera,
    Sun,
    Moon,
    Layers,
    Sliders,
    PanelRight,
    PanelBottom,
    OverflowDots,
    Search,
    ChipZ,
    Check,
    ChevronDown,
    Clear,
};

inline void draw_soft_shadow(
    ImDrawList* dl,
    ImVec2 min_pt,
    ImVec2 max_pt,
    float rounding,
    ColorRgba shadow_col,
    float spread,
    float y_offset = 2.0f) {
    if (dl == nullptr || spread <= 0.5f || shadow_col.a <= 0.001f) {
        return;
    }
    constexpr int kSteps = 5;
    for (int i = kSteps; i >= 1; --i) {
        const float frac = static_cast<float>(i) / static_cast<float>(kSteps);
        const float grow = spread * frac;
        const float falloff = (1.0f - frac * 0.82f);
        const float layer_alpha = shadow_col.a * (falloff * falloff) * 0.42f;
        const ImU32 col = to_imu32(shadow_col.with_alpha(layer_alpha));
        dl->AddRectFilled(
            ImVec2(min_pt.x - grow, min_pt.y - grow * 0.45f + y_offset * frac),
            ImVec2(max_pt.x + grow, max_pt.y + grow + y_offset * frac),
            col,
            rounding + grow * 0.65f);
    }
}

inline void draw_chevron_down(ImDrawList* dl, ImVec2 center, float size, ImU32 col) {
    if (dl == nullptr || size <= 1.0f) {
        return;
    }
    const float hw = size * 0.34f;
    const float hh = size * 0.20f;
    const float stroke = std::max(1.3f, size * 0.12f);
    const ImVec2 pts[3]{
        {center.x - hw, center.y - hh},
        {center.x,      center.y + hh},
        {center.x + hw, center.y - hh},
    };
    dl->AddPolyline(pts, 3, col, ImDrawFlags_None, stroke);
}

inline void draw_vector_icon(ImDrawList* dl, IconId icon, ImVec2 c, float size, ImU32 col) {
    if (dl == nullptr || size <= 1.0f) {
        return;
    }
    const float r = size * 0.5f;
    const float stroke = std::max(1.35f, size * 0.115f);

    switch (icon) {
    case IconId::Play: {
        const ImVec2 p0(c.x - r * 0.45f, c.y - r * 0.66f);
        const ImVec2 p1(c.x + r * 0.72f, c.y);
        const ImVec2 p2(c.x - r * 0.45f, c.y + r * 0.66f);
        dl->AddTriangleFilled(p0, p1, p2, col);
        break;
    }
    case IconId::Pause: {
        const float bw = std::max(2.2f, r * 0.34f);
        const float gap = r * 0.22f;
        const float bh = r * 0.66f;
        dl->AddRectFilled(ImVec2(c.x - gap - bw, c.y - bh), ImVec2(c.x - gap, c.y + bh), col, bw * 0.35f);
        dl->AddRectFilled(ImVec2(c.x + gap, c.y - bh), ImVec2(c.x + gap + bw, c.y + bh), col, bw * 0.35f);
        break;
    }
    case IconId::Step: {
        const ImVec2 p0(c.x - r * 0.65f, c.y - r * 0.60f);
        const ImVec2 p1(c.x + r * 0.24f, c.y);
        const ImVec2 p2(c.x - r * 0.65f, c.y + r * 0.60f);
        dl->AddTriangleFilled(p0, p1, p2, col);
        const float bw = std::max(2.0f, r * 0.24f);
        dl->AddRectFilled(
            ImVec2(c.x + r * 0.38f, c.y - r * 0.58f),
            ImVec2(c.x + r * 0.38f + bw, c.y + r * 0.58f),
            col, bw * 0.35f);
        break;
    }
    case IconId::Reset: {
        const float ar = r * 0.66f;
        constexpr int kSegs = 18;
        std::array<ImVec2, kSegs + 1> pts{};
        const float a0 = -2.25f;
        const float a1 = 2.35f;
        for (int i = 0; i <= kSegs; ++i) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(i) / static_cast<float>(kSegs));
            pts[static_cast<std::size_t>(i)] = ImVec2(c.x + std::cos(a) * ar, c.y + std::sin(a) * ar);
        }
        dl->AddPolyline(pts.data(), kSegs + 1, col, ImDrawFlags_None, stroke);
        const ImVec2 tip = pts[0];
        dl->AddTriangleFilled(
            ImVec2(tip.x - r * 0.10f, tip.y - r * 0.38f),
            ImVec2(tip.x + r * 0.42f, tip.y + r * 0.06f),
            ImVec2(tip.x - r * 0.22f, tip.y + r * 0.24f),
            col);
        break;
    }
    case IconId::Camera: {
        dl->AddRect(
            ImVec2(c.x - r * 0.80f, c.y - r * 0.46f),
            ImVec2(c.x + r * 0.80f, c.y + r * 0.62f),
            col, r * 0.22f, ImDrawFlags_None, stroke);
        dl->AddRectFilled(
            ImVec2(c.x - r * 0.32f, c.y - r * 0.72f),
            ImVec2(c.x + r * 0.32f, c.y - r * 0.46f),
            col, r * 0.12f);
        dl->AddCircle(ImVec2(c.x, c.y + r * 0.08f), r * 0.28f, col, 16, stroke);
        break;
    }
    case IconId::Sun: {
        dl->AddCircleFilled(c, r * 0.34f, col, 16);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * (3.14159265f * 0.25f);
            const float ca = std::cos(a);
            const float sa = std::sin(a);
            dl->AddLine(
                ImVec2(c.x + ca * r * 0.56f, c.y + sa * r * 0.56f),
                ImVec2(c.x + ca * r * 0.86f, c.y + sa * r * 0.86f),
                col, stroke);
        }
        break;
    }
    case IconId::Moon: {
        constexpr int kOuter = 16;
        constexpr int kInner = 12;
        std::array<ImVec2, kOuter + kInner> pts{};
        const float a0 = 0.72f;
        const float a1 = 5.02f;
        for (int i = 0; i < kOuter; ++i) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(i) / static_cast<float>(kOuter - 1));
            pts[static_cast<std::size_t>(i)] = ImVec2(c.x + std::cos(a) * r * 0.72f, c.y + std::sin(a) * r * 0.72f);
        }
        const ImVec2 ic(c.x + r * 0.34f, c.y - r * 0.22f);
        const float b0 = 4.45f;
        const float b1 = 1.32f;
        for (int i = 0; i < kInner; ++i) {
            const float a = b0 + (b1 - b0) * (static_cast<float>(i) / static_cast<float>(kInner - 1));
            pts[static_cast<std::size_t>(kOuter + i)] = ImVec2(ic.x + std::cos(a) * r * 0.56f, ic.y + std::sin(a) * r * 0.56f);
        }
        dl->AddPolyline(pts.data(), kOuter + kInner, col, ImDrawFlags_Closed, stroke * 1.1f);
        break;
    }
    case IconId::Layers: {
        const ImVec2 top[4]{
            {c.x, c.y - r * 0.72f},
            {c.x + r * 0.80f, c.y - r * 0.26f},
            {c.x, c.y + r * 0.18f},
            {c.x - r * 0.80f, c.y - r * 0.26f},
        };
        dl->AddPolyline(top, 4, col, ImDrawFlags_Closed, stroke);
        const ImVec2 mid[3]{
            {c.x - r * 0.76f, c.y + r * 0.14f},
            {c.x, c.y + r * 0.56f},
            {c.x + r * 0.76f, c.y + r * 0.14f},
        };
        dl->AddPolyline(mid, 3, col, ImDrawFlags_None, stroke);
        const ImVec2 bot[3]{
            {c.x - r * 0.76f, c.y + r * 0.44f},
            {c.x, c.y + r * 0.84f},
            {c.x + r * 0.76f, c.y + r * 0.44f},
        };
        dl->AddPolyline(bot, 3, col, ImDrawFlags_None, stroke);
        break;
    }
    case IconId::Sliders: {
        const float ys[3]{c.y - r * 0.52f, c.y, c.y + r * 0.52f};
        const float kx[3]{c.x - r * 0.24f, c.x + r * 0.30f, c.x - r * 0.10f};
        for (int i = 0; i < 3; ++i) {
            dl->AddLine(ImVec2(c.x - r * 0.78f, ys[i]), ImVec2(c.x + r * 0.78f, ys[i]), col, stroke);
            dl->AddCircleFilled(ImVec2(kx[i], ys[i]), r * 0.22f, col, 12);
        }
        break;
    }
    case IconId::PanelRight: {
        const ImVec2 p0(c.x - r * 0.80f, c.y - r * 0.68f);
        const ImVec2 p1(c.x + r * 0.80f, c.y + r * 0.68f);
        dl->AddRect(p0, p1, col, r * 0.22f, ImDrawFlags_None, stroke);
        dl->AddRectFilled(
            ImVec2(c.x + r * 0.20f, p0.y + stroke * 0.8f),
            ImVec2(p1.x - stroke * 0.8f, p1.y - stroke * 0.8f),
            col, r * 0.12f);
        break;
    }
    case IconId::PanelBottom: {
        const ImVec2 p0(c.x - r * 0.80f, c.y - r * 0.68f);
        const ImVec2 p1(c.x + r * 0.80f, c.y + r * 0.68f);
        dl->AddRect(p0, p1, col, r * 0.22f, ImDrawFlags_None, stroke);
        dl->AddRectFilled(
            ImVec2(p0.x + stroke * 0.8f, c.y + r * 0.14f),
            ImVec2(p1.x - stroke * 0.8f, p1.y - stroke * 0.8f),
            col, r * 0.12f);
        break;
    }
    case IconId::OverflowDots: {
        const float dr = std::max(1.5f, r * 0.17f);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.56f, c.y), dr, col, 10);
        dl->AddCircleFilled(ImVec2(c.x, c.y), dr, col, 10);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.56f, c.y), dr, col, 10);
        break;
    }
    case IconId::Search: {
        const ImVec2 lc(c.x - r * 0.16f, c.y - r * 0.16f);
        const float lr = r * 0.52f;
        dl->AddCircle(lc, lr, col, 18, stroke);
        dl->AddLine(
            ImVec2(lc.x + lr * 0.72f, lc.y + lr * 0.72f),
            ImVec2(c.x + r * 0.76f, c.y + r * 0.76f),
            col, stroke * 1.15f);
        break;
    }
    case IconId::ChipZ: {
        const ImVec2 p0(c.x - r * 0.86f, c.y - r * 0.86f);
        const ImVec2 p1(c.x + r * 0.86f, c.y + r * 0.86f);
        dl->AddRect(p0, p1, col, r * 0.28f, ImDrawFlags_None, stroke * 1.05f);
        const ImVec2 z_pts[4]{
            {c.x - r * 0.42f, c.y - r * 0.40f},
            {c.x + r * 0.42f, c.y - r * 0.40f},
            {c.x - r * 0.42f, c.y + r * 0.40f},
            {c.x + r * 0.42f, c.y + r * 0.40f},
        };
        dl->AddPolyline(z_pts, 4, col, ImDrawFlags_None, stroke * 1.25f);
        break;
    }
    case IconId::Check: {
        const ImVec2 pts[3]{
            {c.x - r * 0.60f, c.y + r * 0.04f},
            {c.x - r * 0.15f, c.y + r * 0.48f},
            {c.x + r * 0.64f, c.y - r * 0.44f},
        };
        dl->AddPolyline(pts, 3, col, ImDrawFlags_None, stroke * 1.2f);
        break;
    }
    case IconId::ChevronDown: {
        draw_chevron_down(dl, c, size, col);
        break;
    }
    case IconId::Clear: {
        // Crisp minimalist trash/clear glyph
        dl->AddLine(ImVec2(c.x - r * 0.72f, c.y - r * 0.44f), ImVec2(c.x + r * 0.72f, c.y - r * 0.44f), col, stroke);
        dl->AddLine(ImVec2(c.x - r * 0.26f, c.y - r * 0.68f), ImVec2(c.x + r * 0.26f, c.y - r * 0.68f), col, stroke);
        const ImVec2 body[4]{
            {c.x - r * 0.52f, c.y - r * 0.44f},
            {c.x - r * 0.44f, c.y + r * 0.72f},
            {c.x + r * 0.44f, c.y + r * 0.72f},
            {c.x + r * 0.52f, c.y - r * 0.44f},
        };
        dl->AddPolyline(body, 4, col, ImDrawFlags_None, stroke);
        dl->AddLine(ImVec2(c.x - r * 0.16f, c.y - r * 0.16f), ImVec2(c.x - r * 0.16f, c.y + r * 0.44f), col, stroke * 0.9f);
        dl->AddLine(ImVec2(c.x + r * 0.16f, c.y - r * 0.16f), ImVec2(c.x + r * 0.16f, c.y + r * 0.44f), col, stroke * 0.9f);
        break;
    }
    }
}

struct StudioCardState {
    ImVec2 content_min{};
    float pad_x{};
    float pad_y{};
    float width{};
    bool active{false};
};

struct StudioUiContext {
    const ThemeTokens* theme{&theme_tokens(ThemeId::ObsidianStudio)};
    float dpi_scale{1.0f};
    float dt_s{0.016f};
    bool deterministic{false};
    bool any_animating{false};

    ImFont* font_sans{nullptr};
    ImFont* font_semibold{nullptr};
    ImFont* font_mono{nullptr};
    ImFont* font_mono_bold{nullptr};

    StudioCardState card{};

    float px(float logical) const noexcept {
        return logical * dpi_scale;
    }

    // Strict integer pixel type scale (12 px minimum everywhere)
    float font_px(int logical_px) const noexcept {
        const int clamped = std::max(12, logical_px);
        return std::round(static_cast<float>(clamped) * dpi_scale);
    }

    float animate_id(ImGuiID id, bool target, float duration_s = 0.14f) {
        const float goal = target ? 1.0f : 0.0f;
        ImGuiStorage* storage = ImGui::GetStateStorage();
        if (deterministic || duration_s <= 1e-4f || storage == nullptr) {
            if (storage != nullptr) {
                storage->SetFloat(id, goal);
            }
            return goal;
        }
        float cur = storage->GetFloat(id, goal);
        const float step = std::min(1.0f, std::max(dt_s, 1e-4f) / duration_s);
        if (cur < goal) {
            cur = std::min(goal, cur + step);
        } else if (cur > goal) {
            cur = std::max(goal, cur - step);
        }
        storage->SetFloat(id, cur);
        if (std::abs(cur - goal) > 1e-4f) {
            any_animating = true;
        }
        const float inv = 1.0f - cur;
        return 1.0f - inv * inv * inv;
    }
};

inline void studio_tooltip(StudioUiContext& ctx, const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ctx.px(10.0f), ctx.px(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ctx.px(6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.surface2, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(t.border));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_primary));
    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    ImGui::BeginTooltip();
    ImGui::TextUnformatted(text);
    ImGui::EndTooltip();
    ImGui::PopFont();
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
}

inline void status_chip(
    StudioUiContext& ctx,
    const char* label,
    ColorRgba dot_col,
    std::optional<ColorRgba> bg_override = std::nullopt) {
    const ThemeTokens& t = *ctx.theme;
    ImFont* f = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    ImGui::PushFont(f, ctx.font_px(12));
    const ImVec2 text_sz = ImGui::CalcTextSize(label);
    const float h = ctx.px(22.0f);
    const float pad_x = ctx.px(9.0f);
    const float dot_r = ctx.px(3.2f);
    const float gap = ctx.px(6.0f);
    const float w = pad_x * 2.0f + dot_r * 2.0f + gap + text_sz.x;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorRgba bg = bg_override.value_or(t.surface3);
    dl->AddRectFilled(p0, p1, to_imu32(bg), h * 0.5f);
    dl->AddRect(p0, p1, to_imu32(t.border), h * 0.5f, ImDrawFlags_None, 1.0f);

    const ImVec2 dot_c(p0.x + pad_x + dot_r, p0.y + h * 0.5f);
    dl->AddCircleFilled(dot_c, dot_r * 1.75f, to_imu32(dot_col, 0.22f), 14);
    dl->AddCircleFilled(dot_c, dot_r, to_imu32(dot_col), 14);

    dl->AddText(
        ImVec2(std::round(dot_c.x + dot_r + gap), std::round(p0.y + (h - text_sz.y) * 0.5f)),
        to_imu32(t.text_primary),
        label);
    ImGui::PopFont();
}

inline bool show_keyboard_focus_ring() noexcept {
    return ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
}

inline void draw_focus_ring(
    StudioUiContext& ctx,
    ImDrawList* dl,
    ImVec2 p0,
    ImVec2 p1,
    float rounding) {
    if (dl == nullptr) {
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    const float outset = ctx.px(1.5f);
    const float stroke = std::max(1.5f, ctx.px(1.5f));
    dl->AddRect(
        ImVec2(p0.x - outset, p0.y - outset),
        ImVec2(p1.x + outset, p1.y + outset),
        to_imu32(t.accent_primary, 0.92f),
        rounding + outset,
        ImDrawFlags_None,
        stroke);
}

inline bool icon_button(
    StudioUiContext& ctx,
    const char* id_str,
    IconId icon,
    bool active,
    const char* tooltip = nullptr,
    float size_logical = 32.0f,
    bool disabled = false) {
    const ThemeTokens& t = *ctx.theme;
    const float sz = ctx.px(size_logical);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + sz, p0.y + sz);

    const bool clicked = !disabled && ImGui::InvisibleButton(id_str, ImVec2(sz, sz), ImGuiButtonFlags_EnableNav);
    if (disabled) {
        ImGui::Dummy(ImVec2(sz, sz));
    }
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = !disabled && ImGui::IsItemHovered();
    const bool held = !disabled && ImGui::IsItemActive();
    const bool focus_ring = !disabled && show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float hover_t = ctx.animate_id(id, hovered || held || focus_ring, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = ctx.px(7.0f);

    if (active) {
        dl->AddRectFilled(p0, p1, to_imu32(t.amber_tint), radius);
        dl->AddRect(p0, p1, to_imu32(t.accent_primary, 0.45f), radius, ImDrawFlags_None, 1.0f);
    } else if (hover_t > 0.01f) {
        dl->AddRectFilled(p0, p1, to_imu32(t.surface3, hover_t), radius);
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const ColorRgba base_fg = disabled
        ? t.text_disabled
        : (active ? t.amber_tint_text : lerp_rgba(t.text_secondary, t.text_primary, hover_t));
    draw_vector_icon(dl, icon, ImVec2(p0.x + sz * 0.5f, p0.y + sz * 0.5f), ctx.px(16.0f), to_imu32(base_fg));

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return clicked;
}

inline bool pill_button(
    StudioUiContext& ctx,
    const char* id_str,
    const char* label,
    bool active = false,
    std::optional<IconId> icon = std::nullopt,
    bool accent_fill = false,
    bool disabled = false,
    const char* tooltip = nullptr,
    float height_logical = 30.0f,
    float min_width_logical = 0.0f,
    bool live_fill = false,
    bool ghost = false) {
    const char* safe_label = (label != nullptr) ? label : "";
    const ThemeTokens& t = *ctx.theme;
    ImFont* f = (active || accent_fill || live_fill)
        ? (ctx.font_semibold ? ctx.font_semibold : ctx.font_sans)
        : ctx.font_sans;
    ImGui::PushFont(f, ctx.font_px(13));
    const ImVec2 text_sz = ImGui::CalcTextSize(safe_label);
    const float h = ctx.px(height_logical);
    const float pad_x = ctx.px(12.0f);
    const float icon_sz = icon.has_value() ? ctx.px(14.0f) : 0.0f;
    const float icon_gap = (icon.has_value() && safe_label[0] != '\0') ? ctx.px(6.0f) : 0.0f;
    const float content_w = icon_sz + icon_gap + text_sz.x;
    const float w = std::max(ctx.px(min_width_logical), pad_x * 2.0f + content_w);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    bool clicked = false;
    if (!disabled) {
        clicked = ImGui::InvisibleButton(id_str, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    } else {
        ImGui::Dummy(ImVec2(w, h));
    }
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = !disabled && ImGui::IsItemHovered();
    const bool held = !disabled && ImGui::IsItemActive();
    const bool focus_ring = !disabled && show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float hover_t = ctx.animate_id(id, hovered || held || focus_ring, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = ctx.px(7.0f);

    ColorRgba bg = t.surface3;
    ColorRgba fg = t.text_primary;
    ColorRgba bdr = t.border;
    bool draw_bg = true;
    bool draw_bdr = true;

    if (disabled) {
        bg = t.surface2;
        fg = t.text_disabled;
        bdr = t.border.with_alpha(0.55f);
    } else if (live_fill) {
        bg = lerp_rgba(t.accent_live, ColorRgba(1.0f, 1.0f, 1.0f, 1.0f), hover_t * (t.is_dark ? 0.12f : 0.0f));
        if (!t.is_dark && hover_t > 0.01f) {
            bg = lerp_rgba(t.accent_live, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), hover_t * 0.12f);
        }
        fg = t.text_on_live;
        draw_bdr = false;
    } else if (accent_fill) {
        bg = lerp_rgba(t.accent_primary, ColorRgba(1.0f, 1.0f, 1.0f, 1.0f), hover_t * (t.is_dark ? 0.10f : 0.0f));
        if (!t.is_dark && hover_t > 0.01f) {
            bg = lerp_rgba(t.accent_primary, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), hover_t * 0.12f);
        }
        fg = t.text_on_accent;
        draw_bdr = false;
    } else if (active) {
        bg = t.amber_tint;
        fg = t.amber_tint_text;
        bdr = t.accent_primary.with_alpha(0.55f);
    } else if (ghost) {
        draw_bg = (hover_t > 0.01f);
        bg = t.surface3.with_alpha(hover_t);
        fg = lerp_rgba(t.text_secondary, t.text_primary, hover_t);
        draw_bdr = false;
    } else {
        bg = lerp_rgba(t.surface3, t.surface_hover, hover_t);
        fg = t.text_primary;
    }

    if (draw_bg) {
        dl->AddRectFilled(p0, p1, to_imu32(bg), radius);
    }
    if (draw_bdr) {
        dl->AddRect(p0, p1, to_imu32(bdr), radius, ImDrawFlags_None, 1.0f);
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    float cx = p0.x + (w - content_w) * 0.5f;
    if (icon.has_value()) {
        draw_vector_icon(dl, *icon, ImVec2(cx + icon_sz * 0.5f, p0.y + h * 0.5f), icon_sz, to_imu32(fg));
        cx += icon_sz + icon_gap;
    }
    if (safe_label[0] != '\0') {
        dl->AddText(ImVec2(std::round(cx), std::round(p0.y + (h - text_sz.y) * 0.5f)), to_imu32(fg), safe_label);
    }
    ImGui::PopFont();

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return clicked;
}

inline int segmented_pills(
    StudioUiContext& ctx,
    const char* id_prefix,
    const char* const* labels,
    int count,
    int active_idx,
    float height_logical = 32.0f,
    bool fill_width = false,
    bool amber_active = false,
    const char* const* tooltips = nullptr,
    bool draw_track = true) {
    if (count <= 0 || labels == nullptr) {
        return -1;
    }
    const ThemeTokens& t = *ctx.theme;
    ImFont* f_norm = ctx.font_sans;
    ImFont* f_semi = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    const float font_sz = ctx.font_px(13);
    const float h = ctx.px(height_logical);
    const float pad = draw_track ? ctx.px(3.0f) : 0.0f;
    const float item_pad_x = ctx.px(12.0f);

    std::array<float, 12> seg_ws{};
    const int n = std::min(count, 12);
    float total_w = pad * 2.0f;

    ImGui::PushFont(f_semi, font_sz);
    if (fill_width) {
        const float avail = std::max(ctx.px(100.0f), ImGui::GetContentRegionAvail().x);
        total_w = avail;
        const float each = (avail - pad * 2.0f) / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            seg_ws[static_cast<std::size_t>(i)] = each;
        }
    } else {
        for (int i = 0; i < n; ++i) {
            const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
            const float tw = ImGui::CalcTextSize(lbl).x;
            seg_ws[static_cast<std::size_t>(i)] = tw + item_pad_x * 2.0f;
            total_w += seg_ws[static_cast<std::size_t>(i)];
        }
    }
    ImGui::PopFont();

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + total_w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (draw_track) {
        const ColorRgba track_bg = t.is_dark ? t.surface0 : t.surface3;
        dl->AddRectFilled(p0, p1, to_imu32(track_bg), ctx.px(8.0f));
        dl->AddRect(p0, p1, to_imu32(t.border), ctx.px(8.0f), ImDrawFlags_None, 1.0f);
    }

    int clicked_idx = -1;
    float cx = p0.x + pad;
    const float seg_r = ctx.px(6.0f);
    const float inner_h = std::max(1.0f, h - pad * 2.0f);
    ImGui::PushID(id_prefix);
    for (int i = 0; i < n; ++i) {
        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const float sw = std::max(1.0f, seg_ws[static_cast<std::size_t>(i)]);
        const ImVec2 sp0(cx, p0.y + pad);
        const ImVec2 sp1(cx + sw, p1.y - pad);
        ImGui::SetCursorScreenPos(sp0);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##Seg", ImVec2(sw, inner_h), ImGuiButtonFlags_EnableNav)) {
            clicked_idx = i;
        }
        const ImGuiID sid = ImGui::GetID("##Seg");
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ctx.animate_id(sid, hovered || focus_ring, 0.14f);
        const bool is_active = (i == active_idx);

        if (is_active) {
            if (amber_active) {
                dl->AddRectFilled(sp0, sp1, to_imu32(t.amber_tint), seg_r);
                dl->AddRect(sp0, sp1, to_imu32(t.accent_primary, 0.45f), seg_r, ImDrawFlags_None, 1.0f);
            } else {
                const ColorRgba active_bg = t.is_dark ? t.surface3 : t.surface2;
                dl->AddRectFilled(sp0, sp1, to_imu32(active_bg), seg_r);
                dl->AddRect(sp0, sp1, to_imu32(t.border, t.is_dark ? 0.65f : 0.90f), seg_r, ImDrawFlags_None, 1.0f);
            }
        } else if (ht > 0.01f) {
            const ColorRgba hov_bg = t.is_dark ? t.surface3 : t.surface_hover;
            dl->AddRectFilled(sp0, sp1, to_imu32(hov_bg, ht * 0.70f), seg_r);
        }
        if (focus_ring) {
            draw_focus_ring(ctx, dl, sp0, sp1, seg_r);
        }

        ImGui::PushFont(is_active ? f_semi : f_norm, font_sz);
        const ImVec2 ts = ImGui::CalcTextSize(lbl);
        const ColorRgba fg = is_active
            ? (amber_active ? t.amber_tint_text : t.text_primary)
            : lerp_rgba(t.text_secondary, t.text_primary, ht);
        dl->AddText(
            ImVec2(std::round(sp0.x + (sw - ts.x) * 0.5f), std::round(sp0.y + ((sp1.y - sp0.y) - ts.y) * 0.5f)),
            to_imu32(fg),
            lbl);
        ImGui::PopFont();

        if (hovered && tooltips != nullptr && tooltips[i] != nullptr && tooltips[i][0] != '\0') {
            studio_tooltip(ctx, tooltips[i]);
        }
        ImGui::PopID();
        cx += sw;
    }
    ImGui::PopID();

    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(total_w, h));
    return clicked_idx;
}

inline int segmented_multi_pills(
    StudioUiContext& ctx,
    const char* id_prefix,
    const char* const* labels,
    const bool* active_flags,
    int count,
    float height_logical = 32.0f,
    const char* const* tooltips = nullptr,
    bool neutral_active = false) {
    if (count <= 0 || labels == nullptr || active_flags == nullptr) {
        return -1;
    }
    const ThemeTokens& t = *ctx.theme;
    ImFont* f_norm = ctx.font_sans;
    ImFont* f_semi = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    const float font_sz = ctx.font_px(13);
    const float h = ctx.px(height_logical);
    const float pad = ctx.px(3.0f);
    const float seg_gap = ctx.px(3.0f);
    const float item_pad_x = ctx.px(12.0f);

    std::array<float, 8> seg_ws{};
    const int n = std::min(count, 8);
    float total_w = pad * 2.0f + seg_gap * static_cast<float>(std::max(0, n - 1));

    ImGui::PushFont(f_semi, font_sz);
    for (int i = 0; i < n; ++i) {
        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const float tw = ImGui::CalcTextSize(lbl).x;
        seg_ws[static_cast<std::size_t>(i)] = tw + item_pad_x * 2.0f;
        total_w += seg_ws[static_cast<std::size_t>(i)];
    }
    ImGui::PopFont();

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + total_w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorRgba track_bg = t.is_dark ? t.surface0 : t.surface3;
    dl->AddRectFilled(p0, p1, to_imu32(track_bg), ctx.px(8.0f));
    dl->AddRect(p0, p1, to_imu32(t.border), ctx.px(8.0f), ImDrawFlags_None, 1.0f);

    int clicked_idx = -1;
    float cx = p0.x + pad;
    const float seg_r = ctx.px(5.5f);
    const float inner_h = std::max(1.0f, h - pad * 2.0f);
    ImGui::PushID(id_prefix);
    for (int i = 0; i < n; ++i) {
        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const float sw = std::max(1.0f, seg_ws[static_cast<std::size_t>(i)]);
        const ImVec2 sp0(cx, p0.y + pad);
        const ImVec2 sp1(cx + sw, p1.y - pad);
        ImGui::SetCursorScreenPos(sp0);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##MSeg", ImVec2(sw, inner_h), ImGuiButtonFlags_EnableNav)) {
            clicked_idx = i;
        }
        const ImGuiID sid = ImGui::GetID("##MSeg");
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ctx.animate_id(sid, hovered || focus_ring, 0.14f);
        const bool is_active = active_flags[i];

        if (is_active) {
            if (neutral_active) {
                const ColorRgba active_bg = t.is_dark ? t.surface3 : t.surface2;
                dl->AddRectFilled(sp0, sp1, to_imu32(active_bg), seg_r);
                dl->AddRect(sp0, sp1, to_imu32(t.border, t.is_dark ? 0.85f : 1.0f), seg_r, ImDrawFlags_None, 1.0f);
            } else {
                dl->AddRectFilled(sp0, sp1, to_imu32(t.amber_tint), seg_r);
                dl->AddRect(sp0, sp1, to_imu32(t.accent_primary, 0.45f), seg_r, ImDrawFlags_None, 1.0f);
            }
        } else if (ht > 0.01f) {
            dl->AddRectFilled(sp0, sp1, to_imu32(t.surface_hover, ht * 0.75f), seg_r);
        }
        if (focus_ring) {
            draw_focus_ring(ctx, dl, sp0, sp1, seg_r);
        }

        ImGui::PushFont(is_active ? f_semi : f_norm, font_sz);
        const ImVec2 ts = ImGui::CalcTextSize(lbl);
        const ColorRgba fg = is_active
            ? (neutral_active ? t.text_primary : t.amber_tint_text)
            : lerp_rgba(t.text_secondary, t.text_primary, ht);
        dl->AddText(
            ImVec2(std::round(sp0.x + (sw - ts.x) * 0.5f), std::round(sp0.y + ((sp1.y - sp0.y) - ts.y) * 0.5f)),
            to_imu32(fg),
            lbl);
        ImGui::PopFont();

        if (hovered && tooltips != nullptr && tooltips[i] != nullptr && tooltips[i][0] != '\0') {
            studio_tooltip(ctx, tooltips[i]);
        }
        ImGui::PopID();
        cx += sw + seg_gap;
    }
    ImGui::PopID();

    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(total_w, h));
    return clicked_idx;
}

inline bool studio_combo(
    StudioUiContext& ctx,
    const char* id_str,
    int& current_idx,
    const char* const* items,
    int item_count,
    float width_px,
    const char* tooltip = nullptr,
    bool disabled = false,
    float height_logical = 30.0f) {
    if (item_count <= 0 || items == nullptr) {
        return false;
    }
    current_idx = std::clamp(current_idx, 0, item_count - 1);
    const ThemeTokens& t = *ctx.theme;
    const float h = ctx.px(height_logical);
    const float w = std::max(ctx.px(64.0f), width_px);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);

    ImGui::PushID(id_str);
    bool clicked = false;
    if (!disabled) {
        clicked = ImGui::InvisibleButton("##ComboBtn", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    } else {
        ImGui::Dummy(ImVec2(w, h));
    }
    const ImGuiID btn_id = ImGui::GetID("##ComboBtn");
    const bool hovered = !disabled && ImGui::IsItemHovered();
    const bool focus_ring = !disabled && show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    const bool popup_open = ImGui::IsPopupOpen("##ComboPop");
    const float ht = ctx.animate_id(btn_id, hovered || popup_open || focus_ring, 0.14f);

    if (clicked) {
        ImGui::OpenPopup("##ComboPop");
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = ctx.px(7.0f);
    const ColorRgba bg = disabled ? t.surface2 : lerp_rgba(t.surface3, t.surface_hover, ht);
    const ColorRgba bdr = popup_open ? t.accent_primary : (disabled ? t.border.with_alpha(0.55f) : t.border);
    const ColorRgba fg = disabled ? t.text_disabled : t.text_primary;

    dl->AddRectFilled(p0, p1, to_imu32(bg), radius);
    dl->AddRect(p0, p1, to_imu32(bdr), radius, ImDrawFlags_None, 1.0f);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const float pad_l = ctx.px(10.0f);
    const float chev_zone = ctx.px(24.0f);
    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    const char* cur_lbl = (items[current_idx] != nullptr) ? items[current_idx] : "";
    const ImVec2 tsz = ImGui::CalcTextSize(cur_lbl);
    dl->PushClipRect(ImVec2(p0.x + pad_l, p0.y), ImVec2(p1.x - chev_zone, p1.y), true);
    dl->AddText(
        ImVec2(std::round(p0.x + pad_l), std::round(p0.y + (h - tsz.y) * 0.5f)),
        to_imu32(fg),
        cur_lbl);
    dl->PopClipRect();
    ImGui::PopFont();

    draw_chevron_down(
        dl,
        ImVec2(p1.x - chev_zone * 0.5f, p0.y + h * 0.5f),
        ctx.px(12.0f),
        to_imu32(disabled ? t.text_disabled : t.text_secondary));

    if (hovered && !popup_open && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }

    bool changed = false;
    const float disp_h = ImGui::GetIO().DisplaySize.y;
    const bool open_above = (disp_h > 0.0f) && ((disp_h - p1.y) < ctx.px(200.0f)) && (p0.y > (disp_h - p1.y));
    if (open_above) {
        ImGui::SetNextWindowPos(ImVec2(p0.x, p0.y - ctx.px(3.0f)), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    } else {
        ImGui::SetNextWindowPos(ImVec2(p0.x, p1.y + ctx.px(3.0f)));
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(std::max(w, ctx.px(240.0f)), ctx.px(280.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ctx.px(6.0f), ctx.px(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ctx.px(8.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.surface2, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(t.border));
    if (ImGui::BeginPopup("##ComboPop")) {
        ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
        for (int i = 0; i < item_count; ++i) {
            const char* item_lbl = (items[i] != nullptr) ? items[i] : "";
            const bool is_sel = (i == current_idx);
            ImGui::PushID(i);
            if (is_sel) {
                ImGui::PushStyleColor(ImGuiCol_Header, to_imvec4(t.amber_tint));
                ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.amber_tint_text));
            }
            if (ImGui::Selectable(item_lbl, is_sel, ImGuiSelectableFlags_None, ImVec2(0.0f, ctx.px(24.0f)))) {
                current_idx = i;
                changed = true;
            }
            if (is_sel) {
                ImGui::PopStyleColor(2);
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::PopFont();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return changed;
}

inline bool studio_toggle(
    StudioUiContext& ctx,
    const char* id_str,
    const char* label,
    bool& value,
    const char* tooltip = nullptr,
    bool accent_emerald = true) {
    const ThemeTokens& t = *ctx.theme;
    const float track_w = ctx.px(36.0f);
    const float track_h = ctx.px(20.0f);
    const float h = ctx.px(30.0f);

    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    const ImVec2 lbl_sz = (label != nullptr && label[0] != '\0') ? ImGui::CalcTextSize(label) : ImVec2(0.0f, 0.0f);
    ImGui::PopFont();

    const float gap = (lbl_sz.x > 0.0f) ? ctx.px(8.0f) : 0.0f;
    const float total_w = track_w + gap + lbl_sz.x;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    bool toggled = false;
    if (ImGui::InvisibleButton(id_str, ImVec2(total_w, h), ImGuiButtonFlags_EnableNav)) {
        value = !value;
        toggled = true;
    }
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = ImGui::IsItemHovered();
    const bool focus_ring = show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float anim_t = ctx.animate_id(id, value, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 tp0(p0.x, p0.y + (h - track_h) * 0.5f);
    const ImVec2 tp1(tp0.x + track_w, tp0.y + track_h);
    const ColorRgba on_col = accent_emerald ? t.accent_live : t.accent_primary;
    const ColorRgba off_track_col = t.is_dark ? t.surface3 : ColorRgba::from_hex_string("#C4BEB3");
    const ColorRgba track_col = lerp_rgba(off_track_col, on_col, anim_t);
    dl->AddRectFilled(tp0, tp1, to_imu32(track_col), track_h * 0.5f);
    if (!value) {
        dl->AddRect(tp0, tp1, to_imu32(t.border), track_h * 0.5f, ImDrawFlags_None, 1.0f);
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, tp0, tp1, track_h * 0.5f);
    }

    const float thumb_r = track_h * 0.36f;
    const float thumb_x0 = tp0.x + track_h * 0.5f;
    const float thumb_x1 = tp1.x - track_h * 0.5f;
    const float thumb_x = thumb_x0 + (thumb_x1 - thumb_x0) * anim_t;
    const ImVec2 thumb_c(thumb_x, tp0.y + track_h * 0.5f);
    dl->AddCircleFilled(
        ImVec2(thumb_c.x, thumb_c.y + ctx.px(0.9f)),
        thumb_r + ctx.px(0.45f),
        IM_COL32(0, 0, 0, t.is_dark ? 78 : 44),
        16);
    const ColorRgba thumb_col = ColorRgba::from_hex_string("#FFFFFF");
    dl->AddCircleFilled(thumb_c, thumb_r, to_imu32(thumb_col), 16);

    if (lbl_sz.x > 0.0f) {
        ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
        dl->AddText(
            ImVec2(std::round(tp1.x + gap), std::round(p0.y + (h - lbl_sz.y) * 0.5f)),
            to_imu32(value ? t.text_primary : t.text_secondary),
            label);
        ImGui::PopFont();
    }

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return toggled;
}

inline void section_label(StudioUiContext& ctx, const char* title, bool top_space = true) {
    const ThemeTokens& t = *ctx.theme;
    if (top_space) {
        ImGui::Dummy(ImVec2(0.0f, ctx.px(8.0f)));
    }
    ImFont* f = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    ImGui::PushFont(f, ctx.font_px(12));
    ImGui::TextColored(to_imvec4(t.text_secondary), "%s", title);
    ImGui::PopFont();
}

inline void begin_studio_card(StudioUiContext& ctx, const char* id_str, float pad_y_logical = 11.0f) {
    const float pad_x = ctx.px(11.0f);
    const float pad_y = ctx.px(pad_y_logical);
    const float avail_w = std::max(ctx.px(60.0f), ImGui::GetContentRegionAvail().x);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();

    ctx.card.content_min = p0;
    ctx.card.pad_x = pad_x;
    ctx.card.pad_y = pad_y;
    ctx.card.width = avail_w;
    ctx.card.active = true;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);
    dl->ChannelsSetCurrent(1);

    ImGui::PushID(id_str);
    ImGui::SetCursorScreenPos(ImVec2(p0.x + pad_x, p0.y + pad_y));
    const float local_wrap_x = ImGui::GetCursorPosX() + std::max(ctx.px(32.0f), avail_w - pad_x * 2.0f);
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(local_wrap_x);
}

inline void end_studio_card(StudioUiContext& ctx) {
    if (!ctx.card.active) {
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    const ImVec2 grp_max = ImGui::GetItemRectMax();
    ImGui::PopID();

    const ImVec2 p0 = ctx.card.content_min;
    const ImVec2 p1(p0.x + ctx.card.width, std::max(p0.y + ctx.card.pad_y * 2.0f, grp_max.y + ctx.card.pad_y));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSetCurrent(0);
    const float r = ctx.px(8.0f);
    dl->AddRectFilled(p0, p1, to_imu32(t.surface2), r);
    dl->AddRect(p0, p1, to_imu32(t.border), r, ImDrawFlags_None, 1.0f);
    dl->ChannelsMerge();

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::Dummy(ImVec2(ctx.card.width, ctx.px(4.0f)));
    ctx.card.active = false;
}

inline void pin_badge(StudioUiContext& ctx, const char* text, float fixed_w_px = 0.0f) {
    const ThemeTokens& t = *ctx.theme;
    ImFont* fm = ctx.font_mono ? ctx.font_mono : ctx.font_sans;
    ImGui::PushFont(fm, ctx.font_px(12));
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float h = ctx.px(18.0f);
    const float pad_x = ctx.px(5.0f);
    const float w = (fixed_w_px > 1.0f) ? fixed_w_px : (ts.x + pad_x * 2.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = ctx.px(4.0f);
    dl->AddRectFilled(p0, p1, to_imu32(t.surface3), r);
    dl->AddRect(p0, p1, to_imu32(t.border), r, ImDrawFlags_None, 1.0f);
    dl->AddText(
        ImVec2(std::round(p0.x + (w - ts.x) * 0.5f), std::round(p0.y + (h - ts.y) * 0.5f)),
        to_imu32(t.text_secondary),
        text);
    ImGui::PopFont();
}

inline bool vertical_slide_switch(
    StudioUiContext& ctx,
    const char* id_str,
    bool on,
    float col_w_px,
    const char* tooltip = nullptr) {
    const ThemeTokens& t = *ctx.theme;
    const float sw_w = ctx.px(18.0f);
    const float sw_h = ctx.px(32.0f);
    const float hit_w = std::max(sw_w + ctx.px(6.0f), col_w_px);
    const float hit_h = sw_h + ctx.px(4.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id_str, ImVec2(hit_w, hit_h), ImGuiButtonFlags_EnableNav);
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = ImGui::IsItemHovered();
    const bool focus_ring = show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float anim_t = ctx.animate_id(id, on, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 tp0(std::round(p0.x + (hit_w - sw_w) * 0.5f), std::round(p0.y + (hit_h - sw_h) * 0.5f));
    const ImVec2 tp1(tp0.x + sw_w, tp0.y + sw_h);
    const float r = sw_w * 0.5f;

    const ColorRgba light_off = ColorRgba::from_hex_string("#C4BEB3");
    const ColorRgba light_off_hov = ColorRgba::from_hex_string("#B4AEA2");
    const ColorRgba off_bg = t.is_dark
        ? (hovered ? t.surface_hover : t.surface3)
        : (hovered ? light_off_hov : light_off);
    const ColorRgba track_col = lerp_rgba(off_bg, t.accent_live, anim_t);
    dl->AddRectFilled(tp0, tp1, to_imu32(track_col), r);
    dl->AddRect(tp0, tp1, to_imu32(on ? t.accent_live : (hovered ? t.text_muted : t.border)), r, ImDrawFlags_None, 1.0f);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, tp0, tp1, r);
    }

    const float knob_r = sw_w * 0.34f;
    const float y_off = tp1.y - sw_w * 0.5f;
    const float y_on = tp0.y + sw_w * 0.5f;
    const float knob_y = y_off + (y_on - y_off) * anim_t;
    const ImVec2 knob_c(tp0.x + sw_w * 0.5f, knob_y);

    dl->AddCircleFilled(
        ImVec2(knob_c.x, knob_c.y + ctx.px(0.8f)),
        knob_r + ctx.px(0.4f),
        IM_COL32(0, 0, 0, t.is_dark ? 84 : 46),
        16);
    const ColorRgba knob_col = ColorRgba::from_hex_string("#FFFFFF");
    dl->AddCircleFilled(knob_c, knob_r, to_imu32(knob_col), 16);

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return clicked;
}

inline bool dpad_button(
    StudioUiContext& ctx,
    const char* id_str,
    const char* label,
    bool pressed_visual,
    ColorRgba active_col,
    const char* tooltip = nullptr,
    float size_logical = 36.0f,
    float width_override_logical = 0.0f) {
    const ThemeTokens& t = *ctx.theme;
    const float w = ctx.px(width_override_logical > 0.0f ? width_override_logical : size_logical);
    const float h = ctx.px(size_logical);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);

    ImGui::InvisibleButton(id_str, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = ImGui::IsItemHovered();
    const bool focus_ring = show_keyboard_focus_ring();
    const bool held = ImGui::IsItemActive();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const bool is_down = pressed_visual || held;
    const float ht = ctx.animate_id(id, hovered || focus_ring, 0.12f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = ctx.px(7.0f);

    const ColorRgba bg = is_down
        ? active_col
        : lerp_rgba(t.surface3, t.surface_hover, ht);
    const ColorRgba bdr = is_down ? active_col : (hovered ? t.text_muted : t.border);
    const ColorRgba fg = is_down ? t.text_on_accent : t.text_primary;

    dl->AddRectFilled(p0, p1, to_imu32(bg), r);
    dl->AddRect(p0, p1, to_imu32(bdr), r, ImDrawFlags_None, 1.0f);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, r);
    }

    ImFont* fm = ctx.font_mono_bold ? ctx.font_mono_bold : (ctx.font_semibold ? ctx.font_semibold : ctx.font_sans);
    ImGui::PushFont(fm, ctx.font_px(12));
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(
        ImVec2(std::round(p0.x + (w - ts.x) * 0.5f), std::round(p0.y + (h - ts.y) * 0.5f)),
        to_imu32(fg),
        label);
    ImGui::PopFont();

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return held;
}

inline void led_lamp(
    StudioUiContext& ctx,
    const char* label,
    bool on,
    bool is_x,
    bool is_z,
    bool fault,
    float col_w_px = 0.0f,
    const char* tooltip = nullptr,
    float pwm_duty = -1.0f) {
    const ThemeTokens& t = *ctx.theme;
    const float col_w = (col_w_px > 1.0f) ? col_w_px : ctx.px(36.0f);
    const float lamp_r = ctx.px(8.0f); // 16 px diameter LED circle
    const float h = ctx.px(38.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(col_w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 center(std::round(p0.x + col_w * 0.5f), std::round(p0.y + ctx.px(10.0f)));
    const float eff_duty = (pwm_duty >= 0.0f) ? std::clamp(pwm_duty, 0.0f, 1.0f) : (on ? 1.0f : 0.0f);
    ColorRgba led_col = t.led_off_fill;
    float glow_strength = 0.0f;
    bool lit = false;
    if (is_x) {
        led_col = t.accent_primary;
        glow_strength = 1.0f;
        lit = true;
    } else if (is_z) {
        led_col = ColorRgba::from_hex_string("#4EA8FF");
        glow_strength = 1.0f;
        lit = true;
    } else if (eff_duty > 0.01f) {
        const float perceptual = std::pow(eff_duty, 0.65f);
        led_col = lerp_rgba(t.led_off_fill, t.accent_live, perceptual);
        glow_strength = eff_duty;
        lit = true;
    }

    if (lit) {
        dl->AddCircleFilled(center, lamp_r + ctx.px(3.5f), to_imu32(led_col, (t.is_dark ? 0.25f : 0.20f) * glow_strength), 24);
        dl->AddCircleFilled(center, lamp_r, to_imu32(led_col), 24);
        if (glow_strength < 0.35f) {
            dl->AddCircle(center, lamp_r, to_imu32(t.led_off_ring, 1.0f - glow_strength * 2.0f), 24, ctx.px(1.25f));
        }
        dl->AddCircleFilled(
            ImVec2(center.x - lamp_r * 0.30f, center.y - lamp_r * 0.30f),
            lamp_r * 0.26f,
            to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.62f * glow_strength)),
            12);
    } else {
        dl->AddCircleFilled(center, lamp_r, to_imu32(t.led_off_fill), 24);
        dl->AddCircle(center, lamp_r, to_imu32(t.led_off_ring), 24, ctx.px(1.5f));
    }
    if (fault) {
        dl->AddCircle(center, lamp_r + ctx.px(2.5f), to_imu32(t.accent_danger), 24, ctx.px(1.5f));
    }

    ImGui::PushFont(ctx.font_mono ? ctx.font_mono : ctx.font_sans, ctx.font_px(12));
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(
        ImVec2(std::round(p0.x + (col_w - ts.x) * 0.5f), std::round(p0.y + ctx.px(22.0f))),
        to_imu32(lit ? t.text_primary : t.text_secondary),
        label);
    ImGui::PopFont();

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
}

} // namespace vzlab::bench::d3d::ui
