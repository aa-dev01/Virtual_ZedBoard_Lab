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

// Design System v2 ImGui style: ghost buttons, tonal selection, flat docked chrome, and strokes
// only on floating surfaces (popups / tooltips) or as the keyboard focus ring.
inline void apply_studio_theme(const ThemeTokens& t, float dpi_scale) {
    const float s = std::clamp(dpi_scale, 0.75f, 3.0f);
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();

    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.TabBorderSize = 0.0f;
    style.TabBarBorderSize = 0.0f;
    style.TabBarOverlineSize = 0.0f;
    style.ImageBorderSize = 0.0f;
    style.SeparatorTextBorderSize = 0.0f;

    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f * s;
    style.PopupRounding = 10.0f * s;
    style.FrameRounding = 6.0f * s;
    style.GrabRounding = 6.0f * s;
    style.TabRounding = 6.0f * s;
    style.ScrollbarSize = 8.0f * s;
    style.ScrollbarRounding = 4.0f * s;
    style.ScrollbarPadding = 2.0f * s;

    style.WindowPadding = ImVec2(16.0f * s, 16.0f * s);
    style.FramePadding = ImVec2(10.0f * s, 6.0f * s);
    style.ItemSpacing = ImVec2(12.0f * s, 8.0f * s);
    style.ItemInnerSpacing = ImVec2(6.0f * s, 4.0f * s);
    style.CellPadding = ImVec2(8.0f * s, 5.0f * s);
    style.WindowMinSize = ImVec2(24.0f * s, 20.0f * s);
    style.GrabMinSize = 12.0f * s;
    style.ButtonTextAlign = ImVec2(0.5f, 0.5f);
    style.AntiAliasedLines = true;
    style.AntiAliasedFill = true;
    // Tooltips appear only after a deliberate, stationary hover (never while sweeping a toolbar).
    style.HoverStationaryDelay = 0.12f;
    style.HoverDelayShort = 0.15f;
    style.HoverDelayNormal = 0.45f;
    style.HoverFlagsForTooltipMouse =
        ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled;

    // Translucent v2 fills composited onto the surfaces they sit on (ImGui draws them opaque-safe).
    const ColorRgba hover_on_chrome = composite_over(t.hover, t.chrome);
    const ColorRgba pressed_on_chrome = composite_over(t.pressed, t.chrome);
    const ColorRgba selected_on_chrome = composite_over(t.selected, t.chrome);
    const ColorRgba hover_on_raised = composite_over(t.hover, t.raised);
    const ColorRgba selected_on_raised = composite_over(t.selected, t.raised);

    auto& c = style.Colors;
    const ImVec4 clear{0.0f, 0.0f, 0.0f, 0.0f};
    c[ImGuiCol_Text]                 = to_imvec4(t.text_primary);
    c[ImGuiCol_TextDisabled]         = to_imvec4(t.text_disabled);
    c[ImGuiCol_WindowBg]             = to_imvec4(t.chrome);
    c[ImGuiCol_ChildBg]              = clear;
    c[ImGuiCol_PopupBg]              = to_imvec4(t.raised);
    c[ImGuiCol_Border]               = to_imvec4(t.hairline_float);
    c[ImGuiCol_BorderShadow]         = clear;
    c[ImGuiCol_FrameBg]              = to_imvec4(t.well);
    c[ImGuiCol_FrameBgHovered]       = to_imvec4(composite_over(t.hover, t.well));
    c[ImGuiCol_FrameBgActive]        = to_imvec4(composite_over(t.pressed, t.well));
    c[ImGuiCol_TitleBg]              = to_imvec4(t.chrome);
    c[ImGuiCol_TitleBgActive]        = to_imvec4(t.chrome);
    c[ImGuiCol_TitleBgCollapsed]     = to_imvec4(t.chrome);
    c[ImGuiCol_MenuBarBg]            = to_imvec4(t.chrome);
    c[ImGuiCol_ScrollbarBg]          = clear;
    c[ImGuiCol_ScrollbarGrab]        = to_imvec4(t.text_tertiary, 0.40f);
    c[ImGuiCol_ScrollbarGrabHovered] = to_imvec4(t.text_secondary, 0.70f);
    c[ImGuiCol_ScrollbarGrabActive]  = to_imvec4(t.text_primary, 0.88f);
    c[ImGuiCol_CheckMark]            = to_imvec4(t.text_primary);
    c[ImGuiCol_SliderGrab]           = to_imvec4(t.text_primary);
    c[ImGuiCol_SliderGrabActive]     = to_imvec4(t.text_primary);
    c[ImGuiCol_Button]               = clear;
    c[ImGuiCol_ButtonHovered]        = to_imvec4(hover_on_chrome);
    c[ImGuiCol_ButtonActive]         = to_imvec4(pressed_on_chrome);
    c[ImGuiCol_Header]               = to_imvec4(selected_on_raised);
    c[ImGuiCol_HeaderHovered]        = to_imvec4(hover_on_raised);
    c[ImGuiCol_HeaderActive]         = to_imvec4(composite_over(t.pressed, t.raised));
    c[ImGuiCol_Separator]            = to_imvec4(t.hairline);
    c[ImGuiCol_SeparatorHovered]     = to_imvec4(t.focus, 0.70f);
    c[ImGuiCol_SeparatorActive]      = to_imvec4(t.focus);
    c[ImGuiCol_ResizeGrip]           = clear;
    c[ImGuiCol_ResizeGripHovered]    = clear;
    c[ImGuiCol_ResizeGripActive]     = clear;
    c[ImGuiCol_Tab]                  = clear;
    c[ImGuiCol_TabHovered]           = to_imvec4(hover_on_chrome);
    c[ImGuiCol_TabSelected]          = to_imvec4(selected_on_chrome);
    c[ImGuiCol_TabDimmed]            = clear;
    c[ImGuiCol_TabDimmedSelected]    = to_imvec4(selected_on_chrome);
    c[ImGuiCol_TableHeaderBg]        = to_imvec4(selected_on_chrome);
    c[ImGuiCol_TableBorderStrong]    = to_imvec4(t.hairline_float);
    c[ImGuiCol_TableBorderLight]     = to_imvec4(t.hairline);
    c[ImGuiCol_TableRowBg]           = clear;
    c[ImGuiCol_TableRowBgAlt]        = to_imvec4(t.wave_stripe, 0.80f);
    c[ImGuiCol_TextSelectedBg]       = to_imvec4(t.focus, 0.28f);
    c[ImGuiCol_NavCursor]            = to_imvec4(t.focus);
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
    Close,
    PopOut,
    Fit,   // four outward corner brackets (fit board in view)
    Ortho, // split frame (orthographic projection)
    Save,  // arrow into a tray (export / save to disk)
    Plus,
    Minus,
    Record, // filled dot (start capture)
    Folder, // open project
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
        // Sun: small central disc + 8 crisp radial rays (AddLine). The ray gap/length is sized so
        // it never collapses into a dotted ring (gear/spinner) at 1x scale.
        dl->AddCircleFilled(c, r * 0.32f, col, 16);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * (3.14159265f * 0.25f);
            const float ca = std::cos(a);
            const float sa = std::sin(a);
            const float r_in = r * 0.60f;
            const float r_out = r * ((i % 2 == 0) ? 0.98f : 0.88f);
            dl->AddLine(
                ImVec2(c.x + ca * r_in, c.y + sa * r_in),
                ImVec2(c.x + ca * r_out, c.y + sa * r_out),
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
    case IconId::Close: {
        const float k = r * 0.50f;
        dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), col, stroke * 1.1f);
        dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), col, stroke * 1.1f);
        break;
    }
    case IconId::PopOut: {
        // Window frame with an arrow leaving through the top-right corner.
        const ImVec2 b0(c.x - r * 0.72f, c.y - r * 0.40f);
        const ImVec2 b1(c.x + r * 0.40f, c.y + r * 0.72f);
        const ImVec2 frame[5]{
            {c.x - r * 0.05f, b0.y},
            {b0.x, b0.y},
            {b0.x, b1.y},
            {b1.x, b1.y},
            {b1.x, c.y + r * 0.05f},
        };
        dl->AddPolyline(frame, 5, col, ImDrawFlags_None, stroke);
        const ImVec2 tip(c.x + r * 0.74f, c.y - r * 0.74f);
        dl->AddLine(ImVec2(c.x - r * 0.12f, c.y + r * 0.12f), tip, col, stroke);
        dl->AddLine(ImVec2(tip.x - r * 0.48f, tip.y), tip, col, stroke);
        dl->AddLine(ImVec2(tip.x, tip.y + r * 0.48f), tip, col, stroke);
        break;
    }
    case IconId::Fit: {
        // Four corner brackets framing the view.
        const float o = r * 0.78f;
        const float a = r * 0.42f;
        for (const float sx : {-1.0f, 1.0f}) {
            for (const float sy : {-1.0f, 1.0f}) {
                const ImVec2 corner(c.x + sx * o, c.y + sy * o);
                const ImVec2 pts[3]{
                    {corner.x, corner.y - sy * a},
                    corner,
                    {corner.x - sx * a, corner.y},
                };
                dl->AddPolyline(pts, 3, col, ImDrawFlags_None, stroke);
            }
        }
        break;
    }
    case IconId::Ortho: {
        // Square frame split down the middle (parallel projection).
        const float o = r * 0.74f;
        dl->AddRect(ImVec2(c.x - o, c.y - o), ImVec2(c.x + o, c.y + o), col, r * 0.12f, ImDrawFlags_None, stroke);
        dl->AddLine(ImVec2(c.x, c.y - o), ImVec2(c.x, c.y + o), col, stroke);
        break;
    }
    case IconId::Folder: {
        const ImVec2 pts[7]{
            {c.x - r * 0.86f, c.y + r * 0.66f}, {c.x - r * 0.86f, c.y - r * 0.62f}, {c.x - r * 0.26f, c.y - r * 0.62f},
            {c.x - r * 0.02f, c.y - r * 0.32f}, {c.x + r * 0.86f, c.y - r * 0.32f}, {c.x + r * 0.86f, c.y + r * 0.66f},
            {c.x - r * 0.86f, c.y + r * 0.66f},
        };
        dl->AddPolyline(pts, 7, col, ImDrawFlags_None, stroke);
        break;
    }
    case IconId::Save: {
        // Down arrow dropping into an open tray.
        dl->AddLine(ImVec2(c.x, c.y - r * 0.78f), ImVec2(c.x, c.y + r * 0.22f), col, stroke);
        const ImVec2 head[3]{
            {c.x - r * 0.40f, c.y - r * 0.16f},
            {c.x, c.y + r * 0.24f},
            {c.x + r * 0.40f, c.y - r * 0.16f},
        };
        dl->AddPolyline(head, 3, col, ImDrawFlags_None, stroke);
        const ImVec2 tray[4]{
            {c.x - r * 0.78f, c.y + r * 0.30f},
            {c.x - r * 0.78f, c.y + r * 0.76f},
            {c.x + r * 0.78f, c.y + r * 0.76f},
            {c.x + r * 0.78f, c.y + r * 0.30f},
        };
        dl->AddPolyline(tray, 4, col, ImDrawFlags_None, stroke);
        break;
    }
    case IconId::Plus: {
        const float k = r * 0.62f;
        dl->AddLine(ImVec2(c.x - k, c.y), ImVec2(c.x + k, c.y), col, stroke * 1.1f);
        dl->AddLine(ImVec2(c.x, c.y - k), ImVec2(c.x, c.y + k), col, stroke * 1.1f);
        break;
    }
    case IconId::Minus: {
        const float k = r * 0.62f;
        dl->AddLine(ImVec2(c.x - k, c.y), ImVec2(c.x + k, c.y), col, stroke * 1.1f);
        break;
    }
    case IconId::Record: {
        dl->AddCircleFilled(c, r * 0.46f, col, 20);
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
    // Physical framebuffer pixels per ImGui logical unit (2.0 on Wayland 200% HiDPI).
    float fb_scale{1.0f};
    float dt_s{0.016f};
    bool deterministic{false};
    bool any_animating{false};
    // An eligible item is hovered but its tooltip delay has not elapsed yet: the app keeps
    // frames coming until the tooltip opens or the hover ends (cleared every frame).
    bool tooltip_pending{false};
    // Set by the app each frame while a transient floating element owns the cursor area (the 3D
    // hover card, the command palette, the help overlay): item tooltips stay off.
    bool suppress_tooltips{false};
    // Alt-hold "Shortcut X-ray": while set, controls that know their shortcut draw a compact mono
    // badge over themselves (into their own window draw list, never the foreground list).
    bool shortcut_xray{false};

    ImFont* font_sans{nullptr};
    ImFont* font_semibold{nullptr};
    ImFont* font_mono{nullptr};
    ImFont* font_mono_bold{nullptr};

    StudioCardState card{};

    float px(float logical) const noexcept {
        return logical * dpi_scale;
    }

    float safe_fb_scale() const noexcept {
        return (std::isfinite(fb_scale) && fb_scale > 0.0f) ? fb_scale : 1.0f;
    }

    // Snap an ImGui (logical) coordinate onto the physical framebuffer pixel grid.
    float snap(float v) const noexcept {
        const float s = safe_fb_scale();
        return std::round(v * s) / s;
    }

    ImVec2 snap(ImVec2 p) const noexcept {
        return ImVec2(snap(p.x), snap(p.y));
    }

    // Logical design size -> DPI-scaled size snapped to whole physical pixels.
    float px_snap(float logical) const noexcept {
        return snap(logical * dpi_scale);
    }

    // Stroke width (logical units) covering a whole number (>= 1) of physical pixels.
    float stroke(float pt = 1.0f) const noexcept {
        const float s = safe_fb_scale();
        return std::max(1.0f, std::round(pt * s)) / s;
    }

    // Exactly one physical pixel, in logical units.
    float hairline() const noexcept {
        return 1.0f / safe_fb_scale();
    }

    // Type scale in design points; 12 pt (about 14.4 units at the default size) is the floor.
    float font_px(int logical_px) const noexcept {
        const int clamped = std::max(12, logical_px);
        return std::round(static_cast<float>(clamped) * dpi_scale);
    }

    // Tracked caps section labels.
    float font_label_px(int logical_px) const noexcept {
        const int clamped = std::max(12, logical_px);
        return std::round(static_cast<float>(clamped) * dpi_scale);
    }

    // Mono captions (pin names, keycaps).
    float font_mono_px(int logical_px) const noexcept {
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

inline bool imu32_visible(ImU32 c) noexcept {
    return ((c >> IM_COL32_A_SHIFT) & 0xFFu) != 0u;
}

inline bool imu32_opaque(ImU32 c) noexcept {
    return ((c >> IM_COL32_A_SHIFT) & 0xFFu) == 0xFFu;
}

// Pixel-exact framed rectangle. The outer edge is snapped to the physical pixel
// grid and the border is rendered as "outer border fill + inset body fill" so the
// stroke covers exactly ctx.stroke(border_pt) physical pixels with no half-pixel
// AA smear. Falls back to an inset path stroke when the fill is translucent.
inline void crisp_frame(
    ImDrawList* dl,
    const StudioUiContext& ctx,
    ImVec2 a,
    ImVec2 b,
    ImU32 fill,
    ImU32 border,
    float r,
    float border_pt = 1.0f) {
    if (dl == nullptr) {
        return;
    }
    const ImVec2 p0 = ctx.snap(a);
    const ImVec2 p1 = ctx.snap(b);
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    if (w <= 0.0f || h <= 0.0f) {
        return;
    }
    const float rr = std::clamp(r, 0.0f, std::min(w, h) * 0.5f);
    const bool has_fill = imu32_visible(fill);
    if (!imu32_visible(border) || border_pt <= 0.0f) {
        if (has_fill) {
            dl->AddRectFilled(p0, p1, fill, rr);
        }
        return;
    }
    const float s = ctx.stroke(border_pt);
    if (imu32_opaque(fill) && w > s * 2.0f && h > s * 2.0f) {
        dl->AddRectFilled(p0, p1, border, rr);
        dl->AddRectFilled(ImVec2(p0.x + s, p0.y + s), ImVec2(p1.x - s, p1.y - s), fill, std::max(0.0f, rr - s));
        return;
    }
    if (has_fill) {
        dl->AddRectFilled(p0, p1, fill, rr);
    }
    const float hs = s * 0.5f;
    dl->PathRect(ImVec2(p0.x + hs, p0.y + hs), ImVec2(p1.x - hs, p1.y - hs), std::max(0.0f, rr - hs));
    dl->PathStroke(border, ImDrawFlags_Closed, s);
}

// Exactly-1-physical-pixel line along the inside top edge of a framed control:
// a light bevel for raised buttons, or a dark lip for recessed wells.
inline void top_bevel(
    ImDrawList* dl,
    const StudioUiContext& ctx,
    ImVec2 a,
    ImVec2 b,
    ImU32 col,
    float r,
    float border_pt = 1.0f) {
    if (dl == nullptr || !imu32_visible(col)) {
        return;
    }
    const ImVec2 p0 = ctx.snap(a);
    const ImVec2 p1 = ctx.snap(b);
    const float s = ctx.stroke(border_pt);
    const float inner_r = std::max(0.0f, r - s);
    const float x0 = p0.x + s + inner_r * 0.75f;
    const float x1 = p1.x - s - inner_r * 0.75f;
    const float y0 = p0.y + s;
    if (x1 - x0 <= 0.0f || (p1.y - p0.y) <= s * 2.0f + ctx.hairline()) {
        return;
    }
    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y0 + ctx.hairline()), col);
}

// Pixel-exact horizontal / vertical hairline dividers (stroke() physical pixels thick).
inline void crisp_hline(ImDrawList* dl, const StudioUiContext& ctx, float x0, float x1, float y, ImU32 col, float pt = 1.0f) {
    if (dl == nullptr || !imu32_visible(col)) {
        return;
    }
    const float sy = ctx.snap(y);
    dl->AddRectFilled(ImVec2(ctx.snap(x0), sy), ImVec2(ctx.snap(x1), sy + ctx.stroke(pt)), col);
}

inline void crisp_vline(ImDrawList* dl, const StudioUiContext& ctx, float x, float y0, float y1, ImU32 col, float pt = 1.0f) {
    if (dl == nullptr || !imu32_visible(col)) {
        return;
    }
    const float sx = ctx.snap(x);
    dl->AddRectFilled(ImVec2(sx, ctx.snap(y0)), ImVec2(sx + ctx.stroke(pt), ctx.snap(y1)), col);
}

// Theme-tuned raised highlight / recessed lip colours.
inline ImU32 raised_bevel_col(const ThemeTokens& t, float alpha_mul = 1.0f) noexcept {
    return t.is_dark ? to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.085f), alpha_mul)
                     : to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.95f), alpha_mul);
}

inline ImU32 recessed_lip_col(const ThemeTokens& t) noexcept {
    return t.is_dark ? to_imu32(ColorRgba(0.0f, 0.0f, 0.0f, 0.55f))
                     : to_imu32(ColorRgba(0.0f, 0.0f, 0.0f, 0.10f));
}

// Boundary for read-only chips / wells. On the light Precision Lab surfaces the soft
// structural hairline nearly vanishes, so it moves most of the way to border_control
// (still lighter than a real control's boundary).
inline ColorRgba readout_border_col(const ThemeTokens& t) noexcept {
    return t.is_dark ? t.border : lerp_rgba(t.border, t.border_control, 0.62f);
}

// Recessed read-only display area: a borderless `well` fill (v2 never strokes a readout).
inline void readout_well(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r) {
    crisp_frame(dl, ctx, a, b, to_imu32(ctx.theme->well), IM_COL32(0, 0, 0, 0), r);
}

// Solid 2 pt selection indicator along the inner bottom edge of an active segment.
inline void active_indicator_bar(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, ColorRgba col) {
    if (dl == nullptr) {
        return;
    }
    const ImVec2 p0 = ctx.snap(a);
    const ImVec2 p1 = ctx.snap(b);
    const float bar_h = ctx.stroke(ctx.px(2.0f));
    const float inset_x = std::min(ctx.px_snap(8.0f), std::max(0.0f, (p1.x - p0.x) * 0.25f));
    const float bottom = p1.y - ctx.stroke(1.0f) - ctx.hairline();
    if ((p1.x - p0.x) - inset_x * 2.0f <= 0.0f) {
        return;
    }
    dl->AddRectFilled(
        ImVec2(p0.x + inset_x, bottom - bar_h),
        ImVec2(p1.x - inset_x, bottom),
        to_imu32(col),
        bar_h * 0.5f);
}

// True while any popup / menu / combo list / context menu is open. Tooltips, the 3D hover card and
// stale board hover state must stay off then (L4 popovers own the cursor area).
inline bool any_popup_open() noexcept {
    return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
}

// Where an item tooltip of size `tip` goes: centred below the item (never covering the item or
// its neighbours), flipped above when it would leave the display, clamped to the display.
inline ImVec2 anchored_tooltip_pos(
    const ImVec2& item_min,
    const ImVec2& item_max,
    const ImVec2& tip,
    const ImVec2& display,
    float gap,
    float margin) noexcept {
    float x = (item_min.x + item_max.x) * 0.5f - tip.x * 0.5f;
    x = std::clamp(x, margin, std::max(margin, display.x - tip.x - margin));
    float y = item_max.y + gap;
    if (y + tip.y > display.y - margin) {
        y = item_min.y - gap - tip.y;
    }
    y = std::clamp(y, margin, std::max(margin, display.y - tip.y - margin));
    return ImVec2(x, y);
}

// Delayed, anchored item tooltip for the item submitted last. `shortcut` (optional) is drawn on
// the right in mono tertiary text, without a keycap box. Gated on ImGuiHoveredFlags_ForTooltip
// (stationary + delay; bypassed in deterministic runs) and suppressed while any popup is open,
// while another transient (hover card / palette / help) is up, and while a mouse button is
// pressed or was just released -- so clicking to open a menu never flashes a tooltip over it.
inline void studio_tooltip(StudioUiContext& ctx, const char* text, const char* shortcut = nullptr) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    if (ctx.suppress_tooltips || any_popup_open()) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2] || ImGui::IsMouseReleased(ImGuiMouseButton_Left) ||
        ImGui::IsItemActive()) {
        return;
    }
    const ImGuiHoveredFlags hover_flags = ctx.deterministic
        ? ImGuiHoveredFlags_AllowWhenDisabled
        : (ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled);
    if (!ImGui::IsItemHovered(hover_flags)) {
        if (!ctx.deterministic && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ctx.tooltip_pending = true; // waiting on HoverDelayNormal: keep redrawing
        }
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    const bool has_shortcut = shortcut != nullptr && shortcut[0] != '\0';
    const float pad_x = ctx.px(12.0f);
    const float pad_y = ctx.px(7.0f);
    const float gap_cols = ctx.px(16.0f);

    ImVec2 key_sz(0.0f, 0.0f);
    if (has_shortcut) {
        ImGui::PushFont(ctx.font_mono, ctx.font_mono_px(12));
        key_sz = ImGui::CalcTextSize(shortcut);
        ImGui::PopFont();
    }
    // Long strings (e.g. design names) wrap instead of running past the display edge.
    const float edge_margin = ctx.px(12.0f);
    const float max_tip_w = std::max(ctx.px(120.0f), io.DisplaySize.x - 2.0f * edge_margin);
    const float key_block_w = has_shortcut ? gap_cols + key_sz.x : 0.0f;
    const float wrap_w = std::max(ctx.px(60.0f), std::min(ctx.px(360.0f), max_tip_w - 2.0f * pad_x - key_block_w));
    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    const ImVec2 text_sz = ImGui::CalcTextSize(text, nullptr, false, wrap_w);
    ImGui::PopFont();
    const ImVec2 tip(
        pad_x * 2.0f + text_sz.x + (has_shortcut ? gap_cols + key_sz.x : 0.0f),
        pad_y * 2.0f + std::max(text_sz.y, key_sz.y));
    const ImVec2 pos = anchored_tooltip_pos(
        ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), tip, io.DisplaySize, ctx.px(6.0f), ctx.px(6.0f));

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(tip);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ctx.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, ctx.stroke(1.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.raised));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(t.hairline_float));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_primary));
    if (ImGui::BeginTooltip()) {
        ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        if (has_shortcut) {
            ImGui::SameLine(0.0f, gap_cols);
            ImGui::PushFont(ctx.font_mono, ctx.font_mono_px(12));
            // text_secondary (not tertiary): keeps >= 7:1 on the raised tooltip surface.
            ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_secondary));
            ImGui::TextUnformatted(shortcut);
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        ImGui::EndTooltip();
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
}

// Design System v2 name for the delayed, anchored item tooltip: label left, shortcut right in mono
// text_secondary (no keycap box).
inline void item_tooltip(StudioUiContext& ctx, const char* text, const char* shortcut = nullptr) {
    studio_tooltip(ctx, text, shortcut);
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
    // v2: status is plain text with a semantic dot -- no chip frame. An explicit background
    // override still gets a quiet tonal fill (never a stroke).
    if (bg_override.has_value()) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(*bg_override), IM_COL32(0, 0, 0, 0), h * 0.5f);
    }
    (void)p1;

    const ImVec2 dot_c(ctx.snap(p0.x + pad_x + dot_r), ctx.snap(p0.y + h * 0.5f));
    dl->AddCircleFilled(dot_c, dot_r, to_imu32(dot_col), 14);

    dl->AddText(
        ImVec2(ctx.snap(dot_c.x + dot_r + gap), ctx.snap(p0.y + (h - text_sz.y) * 0.5f)),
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
    const float outset = ctx.px_snap(2.0f);
    crisp_frame(
        dl,
        ctx,
        ImVec2(p0.x - outset, p0.y - outset),
        ImVec2(p1.x + outset, p1.y + outset),
        IM_COL32(0, 0, 0, 0),
        to_imu32(t.focus),
        rounding + outset,
        std::max(2.0f, ctx.px(2.0f)));
}

// Raised action button: visible resting container (surface3 + border_control + top bevel).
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
    const float radius = ctx.px(6.0f);
    const ImU32 none = IM_COL32(0, 0, 0, 0);

    // v2 ghost: transparent at rest, `hover` / `pressed` tonal fills, `selected` when active.
    if (!disabled) {
        ColorRgba fill = active ? t.selected : t.hover.with_alpha(t.hover.a * hover_t);
        if (held) {
            fill = t.pressed;
        }
        if (fill.a > 0.001f) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(fill), none, radius);
        }
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const ColorRgba base_fg = disabled
        ? t.text_disabled
        : (active ? t.text_primary : lerp_rgba(t.text_secondary, t.text_primary, std::max(hover_t, 0.55f)));
    draw_vector_icon(dl, icon, ctx.snap(ImVec2(p0.x + sz * 0.5f, p0.y + sz * 0.5f)), ctx.px(16.0f), to_imu32(base_fg));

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
    const float radius = ctx.px(6.0f);
    const ImU32 none = IM_COL32(0, 0, 0, 0);

    // Design System v2: no button is ever stroked. live_fill = the region's one filled control
    // (run_fill / run_text); accent_fill / active = tonal `selected`; ghost = transparent at
    // rest; the default (tonal) button rests on the quiet `hover` tone so it stays discoverable.
    ColorRgba fg = t.text_primary;
    if (disabled) {
        if (live_fill || accent_fill || active) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(t.hover), none, radius);
        }
        fg = t.text_disabled;
    } else if (live_fill) {
        ColorRgba bg = t.run_fill;
        const ColorRgba toward = t.is_dark ? ColorRgba(1.0f, 1.0f, 1.0f, 1.0f) : ColorRgba(0.0f, 0.0f, 0.0f, 1.0f);
        bg = lerp_rgba(bg, toward, hover_t * 0.08f);
        if (held) {
            bg = lerp_rgba(t.run_fill, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), 0.12f);
        }
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), none, radius);
        fg = t.run_text;
    } else if (accent_fill || active) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(held || hover_t > 0.5f ? t.pressed : t.selected), none, radius);
        fg = t.text_primary;
    } else if (ghost) {
        ColorRgba fill = held ? t.pressed : t.hover.with_alpha(t.hover.a * hover_t);
        if (fill.a > 0.001f) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(fill), none, radius);
        }
        fg = lerp_rgba(t.text_secondary, t.text_primary, hover_t);
    } else {
        const ColorRgba fill = held ? t.pressed : lerp_rgba(t.hover, t.pressed, hover_t * 0.6f);
        crisp_frame(dl, ctx, p0, p1, to_imu32(fill), none, radius);
        fg = lerp_rgba(t.text_secondary, t.text_primary, std::max(hover_t, 0.6f));
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    float cx = p0.x + (w - content_w) * 0.5f;
    if (icon.has_value()) {
        draw_vector_icon(dl, *icon, ctx.snap(ImVec2(cx + icon_sz * 0.5f, p0.y + h * 0.5f)), icon_sz, to_imu32(fg));
        cx += icon_sz + icon_gap;
    }
    if (safe_label[0] != '\0') {
        dl->AddText(ImVec2(ctx.snap(cx), ctx.snap(p0.y + (h - text_sz.y) * 0.5f)), to_imu32(fg), safe_label);
    }
    ImGui::PopFont();

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return clicked;
}

// ---------------------------------------------------------------------------------------------
// Design System v2 quiet-chrome primitives.
//
//   ghost_button / ghost_icon_button  transparent at rest, `hover` fill on hover, `pressed` fill
//                                     while held; zero border, zero bevel. GhostTone::Selected is
//                                     the tonal "on" state, GhostTone::Run the one filled button.
//   tonal_segment                     segmented choice: active = `selected` fill + text_primary,
//                                     inactive = text_secondary; no track, border or underline.
//   nav_tabs                          top-level text tabs with a crisp 2 px underline sitting flush
//                                     on the bar's bottom hairline; no box fill.
//   hairline                          zone dividers.
//   draw_xray_badge                   compact mono shortcut badge for the Alt-hold Shortcut X-ray.
// ---------------------------------------------------------------------------------------------

// One-physical-pixel divider in the `hairline` token (horizontal when a.y == b.y, else vertical).
inline void hairline(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, std::optional<ColorRgba> col = std::nullopt) {
    if (dl == nullptr) {
        return;
    }
    const ImU32 c = to_imu32(col.value_or(ctx.theme->hairline));
    if (std::abs(a.y - b.y) < 0.5f) {
        crisp_hline(dl, ctx, std::min(a.x, b.x), std::max(a.x, b.x), a.y, c);
    } else {
        crisp_vline(dl, ctx, a.x, std::min(a.y, b.y), std::max(a.y, b.y), c);
    }
}

// Byte length of the UTF-8 sequence starting at `p` (never steps past a NUL terminator).
inline int utf8_step(const char* p) noexcept {
    const auto c = static_cast<unsigned char>(*p);
    int n = 1;
    if ((c & 0xE0u) == 0xC0u) {
        n = 2;
    } else if ((c & 0xF0u) == 0xE0u) {
        n = 3;
    } else if ((c & 0xF8u) == 0xF0u) {
        n = 4;
    }
    for (int i = 1; i < n; ++i) {
        if (p[i] == '\0') {
            return i;
        }
    }
    return n;
}

// Width of `text` in the current font with `tracking` extra logical units between glyphs.
inline float tracked_text_width(const char* text, float tracking) {
    if (text == nullptr || text[0] == '\0') {
        return 0.0f;
    }
    float w = 0.0f;
    int glyphs = 0;
    const char* p = text;
    while (*p != '\0') {
        const int n = utf8_step(p);
        w += ImGui::CalcTextSize(p, p + n).x;
        ++glyphs;
        p += n;
    }
    return w + tracking * static_cast<float>(std::max(0, glyphs - 1));
}

// Draws `text` glyph by glyph with `tracking` extra space (current font); returns the width.
// Compact Shortcut X-ray badge centred on `center`: mono 11 px on the raised surface with the
// floating hairline (it floats over the control it labels).
inline void draw_xray_badge(ImDrawList* dl, StudioUiContext& ctx, ImVec2 center, const char* text) {
    if (dl == nullptr || text == nullptr || text[0] == '\0') {
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    ImGui::PushFont(ctx.font_mono ? ctx.font_mono : ctx.font_sans, ctx.font_mono_px(11));
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float h = std::round(ts.y + ctx.px(4.0f));
    const float w = std::round(std::max(h, ts.x + ctx.px(10.0f)));
    const ImVec2 p0 = ctx.snap(ImVec2(center.x - w * 0.5f, center.y - h * 0.5f));
    const ImVec2 p1(p0.x + w, p0.y + h);
    draw_soft_shadow(dl, p0, p1, ctx.px(4.0f), t.shadow_float.with_alpha(t.shadow_float.a * 0.6f), ctx.px(4.0f), ctx.px(1.0f));
    crisp_frame(dl, ctx, p0, p1, to_imu32(t.raised), to_imu32(composite_over(t.hairline_float, t.raised)), ctx.px(4.0f));
    dl->AddText(ImVec2(ctx.snap(p0.x + (w - ts.x) * 0.5f), ctx.snap(p0.y + (h - ts.y) * 0.5f)), to_imu32(t.text_primary), text);
    ImGui::PopFont();
}

// X-ray badge over the last submitted item (bottom-centre, inside the item) when the X-ray is on.
inline void xray_last_item(StudioUiContext& ctx, const char* shortcut) {
    if (!ctx.shortcut_xray || shortcut == nullptr || shortcut[0] == '\0') {
        return;
    }
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const float bh = ctx.px(17.0f);
    draw_xray_badge(ImGui::GetWindowDrawList(), ctx, ImVec2((a.x + b.x) * 0.5f, std::max(a.y + bh * 0.5f, b.y - bh * 0.5f)), shortcut);
}

enum class GhostTone : uint8_t {
    Ghost = 0,    // transparent at rest
    Selected = 1, // tonal "on" fill (toggled drawer, running Pause)
    Run = 2,      // the one filled control per region (run_fill / run_text)
};

inline float ghost_button_width(StudioUiContext& ctx, std::optional<IconId> icon, const char* label, float min_w_logical, float icon_px = 15.0f) {
    const bool has_label = label != nullptr && label[0] != '\0';
    float content = icon.has_value() ? ctx.px(icon_px) : 0.0f;
    if (has_label) {
        ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
        content += (icon.has_value() ? ctx.px(6.0f) : 0.0f) + ImGui::CalcTextSize(label).x;
        ImGui::PopFont();
    }
    const float pad = has_label ? ctx.px(12.0f) : 0.0f;
    return std::round(std::max(ctx.px(min_w_logical), content + pad * 2.0f));
}

// Ghost action button (icon and/or label). `shortcut` goes into the delayed tooltip (plain mono,
// no keycap) and into the Alt-hold Shortcut X-ray badge; it is never drawn inline.
inline bool ghost_button(
    StudioUiContext& ctx,
    const char* id_str,
    std::optional<IconId> icon,
    const char* label,
    const char* tooltip,
    const char* shortcut,
    float height_logical,
    float min_w_logical,
    GhostTone tone = GhostTone::Ghost,
    bool disabled = false,
    float icon_px = 15.0f) {
    const ThemeTokens& t = *ctx.theme;
    const bool has_label = label != nullptr && label[0] != '\0';
    const float h = ctx.px(height_logical);
    const float w = ghost_button_width(ctx, icon, label, min_w_logical, icon_px);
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
    const float hover_t = ctx.animate_id(id, hovered || focus_ring, 0.12f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = ctx.px(6.0f);
    const ImU32 none = IM_COL32(0, 0, 0, 0);

    ColorRgba fg = lerp_rgba(t.text_secondary, t.text_primary, hover_t);
    if (disabled) {
        fg = t.text_disabled;
        if (tone == GhostTone::Run) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(t.selected), none, radius);
        }
    } else if (tone == GhostTone::Run) {
        ColorRgba bg = t.run_fill;
        const ColorRgba toward = t.is_dark ? ColorRgba(1.0f, 1.0f, 1.0f, 1.0f) : ColorRgba(0.0f, 0.0f, 0.0f, 1.0f);
        bg = lerp_rgba(bg, toward, hover_t * 0.08f);
        if (held) {
            bg = lerp_rgba(t.run_fill, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), 0.12f);
        }
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), none, radius);
        fg = t.run_text;
    } else {
        ColorRgba fill = ColorRgba(0.0f, 0.0f, 0.0f, 0.0f);
        if (tone == GhostTone::Selected) {
            fill = t.selected;
            fg = t.text_primary;
        }
        if (held) {
            fill = t.pressed;
        } else if (hover_t > 0.01f) {
            fill = (tone == GhostTone::Selected) ? t.pressed : t.hover.with_alpha(t.hover.a * hover_t);
        }
        if (fill.a > 0.001f) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(fill), none, radius);
        }
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const float icon_w = icon.has_value() ? ctx.px(icon_px) : 0.0f;
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    const ImVec2 ts = has_label ? ImGui::CalcTextSize(label) : ImVec2(0.0f, 0.0f);
    const float content = icon_w + (has_label ? (icon_w > 0.0f ? ctx.px(6.0f) : 0.0f) + ts.x : 0.0f);
    float cx = p0.x + (w - content) * 0.5f;
    const float mid_y = p0.y + h * 0.5f;
    if (icon.has_value()) {
        draw_vector_icon(dl, *icon, ctx.snap(ImVec2(cx + icon_w * 0.5f, mid_y)), icon_w, to_imu32(fg));
        cx += icon_w + (has_label ? ctx.px(6.0f) : 0.0f);
    }
    if (has_label) {
        dl->AddText(ImVec2(ctx.snap(cx), ctx.snap(mid_y - ts.y * 0.5f)), to_imu32(fg), label);
    }
    ImGui::PopFont();

    if (tooltip != nullptr && tooltip[0] != '\0' && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        studio_tooltip(ctx, tooltip, shortcut);
    }
    xray_last_item(ctx, shortcut);
    return clicked;
}

// Square ghost icon button (top bar right cluster, viewport Fit / Ortho).
inline bool ghost_icon_button(
    StudioUiContext& ctx,
    const char* id_str,
    IconId icon,
    const char* tooltip,
    const char* shortcut,
    float size_logical = 32.0f,
    bool active = false,
    bool disabled = false) {
    return ghost_button(
        ctx, id_str, icon, nullptr, tooltip, shortcut, size_logical, size_logical,
        active ? GhostTone::Selected : GhostTone::Ghost, disabled, 16.0f);
}

inline float tonal_segment_width(StudioUiContext& ctx, const char* const* labels, int count, float item_pad_logical, float gap_logical = 2.0f) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    float w = 0.0f;
    for (int i = 0; i < count; ++i) {
        w += std::round(ImGui::CalcTextSize(labels[i]).x + ctx.px(item_pad_logical) * 2.0f);
    }
    ImGui::PopFont();
    return w + ctx.px(gap_logical) * static_cast<float>(std::max(0, count - 1));
}

// Segmented choice with a tonal active fill. Returns the clicked index (or -1).
inline int tonal_segment(
    StudioUiContext& ctx,
    const char* id_prefix,
    const char* const* labels,
    int count,
    int active_idx,
    float height_logical = 28.0f,
    float item_pad_logical = 10.0f,
    const char* const* tooltips = nullptr,
    const char* const* shortcuts = nullptr,
    float gap_logical = 2.0f) {
    const ThemeTokens& t = *ctx.theme;
    const float h = ctx.px(height_logical);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 start = pos;
    int clicked = -1;
    ImFont* f_semi = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    for (int i = 0; i < count; ++i) {
        ImGui::PushFont(f_semi, ctx.font_px(13));
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImGui::PopFont();
        const float w = std::round(ts.x + ctx.px(item_pad_logical) * 2.0f);
        ImGui::SetCursorScreenPos(pos);
        ImGui::PushID(id_prefix);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##seg", ImVec2(w, h), ImGuiButtonFlags_EnableNav)) {
            clicked = i;
        }
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        ImGui::PopID();
        const bool active = (i == active_idx);
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        const bool focus_ring = show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float hover_t = ctx.animate_id(id, hovered || focus_ring, 0.12f);
        const ImVec2 p0 = pos;
        const ImVec2 p1(pos.x + w, pos.y + h);
        ColorRgba fill = active ? t.selected : t.hover.with_alpha(t.hover.a * hover_t);
        if (held) {
            fill = t.pressed;
        }
        if (fill.a > 0.001f) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(fill), IM_COL32(0, 0, 0, 0), ctx.px(6.0f));
        }
        if (focus_ring) {
            draw_focus_ring(ctx, dl, p0, p1, ctx.px(6.0f));
        }
        const ColorRgba fg = active ? t.text_primary : lerp_rgba(t.text_secondary, t.text_primary, hover_t);
        ImGui::PushFont(f_semi, ctx.font_px(13));
        dl->AddText(ImVec2(ctx.snap(p0.x + (w - ts.x) * 0.5f), ctx.snap(p0.y + (h - ts.y) * 0.5f)), to_imu32(fg), labels[i]);
        ImGui::PopFont();
        if (tooltips != nullptr && tooltips[i] != nullptr && hovered) {
            studio_tooltip(ctx, tooltips[i], shortcuts != nullptr ? shortcuts[i] : nullptr);
        }
        if (shortcuts != nullptr) {
            xray_last_item(ctx, shortcuts[i]);
        }
        pos.x += w + ctx.px(gap_logical);
    }
    ImGui::SetCursorScreenPos(ImVec2(pos.x - ctx.px(gap_logical), start.y));
    ImGui::Dummy(ImVec2(0.0f, h));
    return clicked;
}

inline float nav_tabs_width(StudioUiContext& ctx, const char* const* labels, int count, float item_pad_logical) {
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    float w = 0.0f;
    for (int i = 0; i < count; ++i) {
        w += std::round(ImGui::CalcTextSize(labels[i]).x + ctx.px(item_pad_logical) * 2.0f);
    }
    ImGui::PopFont();
    return w;
}

// Borderless top-level text tabs spanning [bar_top, bar_bottom): the active tab gets text_primary
// and a crisp 2 px underline flush on top of the bar's bottom hairline (`hairline_px` thick).
inline int nav_tabs(
    StudioUiContext& ctx,
    const char* id_prefix,
    const char* const* labels,
    int count,
    int active_idx,
    float bar_top,
    float bar_bottom,
    float hairline_px,
    float item_pad_logical = 12.0f,
    const char* const* tooltips = nullptr,
    const char* const* shortcuts = nullptr) {
    const ThemeTokens& t = *ctx.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float x_start = ImGui::GetCursorScreenPos().x;
    float x = x_start;
    const float h = std::max(1.0f, bar_bottom - bar_top);
    const float mid_y = (bar_top + bar_bottom) * 0.5f;
    int clicked = -1;
    ImFont* f_semi = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    for (int i = 0; i < count; ++i) {
        ImGui::PushFont(f_semi, ctx.font_px(13));
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImGui::PopFont();
        const float w = std::round(ts.x + ctx.px(item_pad_logical) * 2.0f);
        ImGui::SetCursorScreenPos(ImVec2(x, bar_top));
        ImGui::PushID(id_prefix);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(w, h), ImGuiButtonFlags_EnableNav)) {
            clicked = i;
        }
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        ImGui::PopID();
        const bool active = (i == active_idx);
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float hover_t = ctx.animate_id(id, hovered || focus_ring, 0.12f);
        const ColorRgba fg = active ? t.text_primary : lerp_rgba(t.text_secondary, t.text_primary, hover_t);
        ImGui::PushFont(f_semi, ctx.font_px(13));
        dl->AddText(ImVec2(ctx.snap(x + (w - ts.x) * 0.5f), ctx.snap(mid_y - ts.y * 0.5f)), to_imu32(fg), labels[i]);
        ImGui::PopFont();
        if (active) {
            const float ul_h = ctx.stroke(ctx.px(2.5f));
            const float y1 = ctx.snap(bar_bottom) - hairline_px;
            const float inset = ctx.px(item_pad_logical) - ctx.px(2.0f);
            dl->AddRectFilled(
                ImVec2(ctx.snap(x + inset), y1 - ul_h), ImVec2(ctx.snap(x + w - inset), y1), to_imu32(t.accent));
        }
        if (focus_ring) {
            const float fy0 = mid_y - ts.y * 0.5f - ctx.px(5.0f);
            draw_focus_ring(ctx, dl, ImVec2(x + ctx.px(4.0f), fy0), ImVec2(x + w - ctx.px(4.0f), fy0 + ts.y + ctx.px(10.0f)), ctx.px(6.0f));
        }
        if (tooltips != nullptr && tooltips[i] != nullptr && hovered) {
            studio_tooltip(ctx, tooltips[i], shortcuts != nullptr ? shortcuts[i] : nullptr);
        }
        if (shortcuts != nullptr && ctx.shortcut_xray) {
            const float bh = ctx.px(17.0f);
            draw_xray_badge(dl, ctx, ImVec2(x + w * 0.5f, bar_bottom - bh * 0.5f - ctx.px(4.0f)), shortcuts[i]);
        }
        x += w;
    }
    ImGui::SetCursorScreenPos(ImVec2(x, bar_top));
    ImGui::Dummy(ImVec2(0.0f, h));
    return clicked;
}

// Inline keyboard keycap ("Space", "S", "Ctrl+R"): mono 11 px in a hairline-bordered cap.
inline float keycap_width(StudioUiContext& ctx, const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return 0.0f;
    }
    ImGui::PushFont(ctx.font_mono ? ctx.font_mono : ctx.font_sans, ctx.font_mono_px(11));
    const float w = ImGui::CalcTextSize(text).x + ctx.px(10.0f);
    ImGui::PopFont();
    return std::max(w, ctx.px(18.0f));
}

inline void draw_keycap(
    ImDrawList* dl,
    StudioUiContext& ctx,
    ImVec2 p0,
    const char* text,
    float height,
    ImU32 bg,
    ImU32 border,
    ImU32 fg) {
    if (dl == nullptr || text == nullptr || text[0] == '\0') {
        return;
    }
    const float w = keycap_width(ctx, text);
    const ImVec2 a = ctx.snap(p0);
    const ImVec2 b = ctx.snap(ImVec2(p0.x + w, p0.y + height));
    crisp_frame(dl, ctx, a, b, bg, border, ctx.px(4.0f));
    ImGui::PushFont(ctx.font_mono ? ctx.font_mono : ctx.font_sans, ctx.font_mono_px(11));
    const ImVec2 ts = ImGui::CalcTextSize(text);
    dl->AddText(ImVec2(ctx.snap(a.x + (w - ts.x) * 0.5f), ctx.snap(a.y + (height - ts.y) * 0.5f)), fg, text);
    ImGui::PopFont();
}

enum class ActionFill : uint8_t {
    Raised = 0, // neutral contained button (surface3 + border_control + bevel)
    Live = 1,   // vivid green primary (Run)
    Accent = 2, // warm amber primary (Pause)
};

// Transport button: icon + optional label + optional inline keycap, always contained
// (visible border at rest) so compact icon-only variants stay discoverable.
inline float action_pill_width(StudioUiContext& ctx, std::optional<IconId> icon, const char* label, const char* keycap, float min_w_logical) {
    const bool has_label = label != nullptr && label[0] != '\0';
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    const float text_w = has_label ? ImGui::CalcTextSize(label).x : 0.0f;
    ImGui::PopFont();
    const float icon_w = icon.has_value() ? ctx.px(15.0f) : 0.0f;
    const float kc_w = keycap_width(ctx, keycap);
    float content = icon_w;
    if (has_label) {
        content += (icon_w > 0.0f ? ctx.px(6.0f) : 0.0f) + text_w;
    }
    if (kc_w > 0.0f) {
        content += ctx.px(8.0f) + kc_w;
    }
    const bool icon_only = !has_label && kc_w <= 0.0f;
    const float pad = icon_only ? 0.0f : ctx.px(has_label ? 12.0f : 9.0f);
    return std::max(ctx.px(min_w_logical), content + pad * 2.0f);
}

inline bool action_pill(
    StudioUiContext& ctx,
    const char* id_str,
    std::optional<IconId> icon,
    const char* label,
    const char* keycap,
    const char* tooltip,
    float height_logical,
    float min_w_logical,
    ActionFill fill,
    bool disabled) {
    const ThemeTokens& t = *ctx.theme;
    const bool has_label = label != nullptr && label[0] != '\0';
    const float h = ctx.px(height_logical);
    const float w = action_pill_width(ctx, icon, label, keycap, min_w_logical);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    bool clicked = false;
    if (!disabled) {
        clicked = ImGui::InvisibleButton(id_str, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    } else {
        ImGui::Dummy(ImVec2(w, h));
    }
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const bool held = !disabled && ImGui::IsItemActive();
    const bool focus_ring = !disabled && show_keyboard_focus_ring();
    if (hovered && !disabled) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    const float hover_t = ctx.animate_id(id, (hovered && !disabled) || held || focus_ring, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = ctx.px(7.0f);

    ColorRgba fg = t.text_primary;
    ImU32 kc_bg = to_imu32(t.surface_well);
    ImU32 kc_border = to_imu32(t.border_control);
    ImU32 kc_fg = to_imu32(t.text_secondary);
    if (disabled) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(t.surface2), to_imu32(t.border_control, 0.55f), radius);
        fg = t.text_disabled;
        kc_fg = to_imu32(t.text_disabled);
        kc_border = to_imu32(t.border_control, 0.45f);
    } else if (fill == ActionFill::Live || fill == ActionFill::Accent) {
        const ColorRgba base = (fill == ActionFill::Live) ? t.accent_live : t.accent_primary;
        ColorRgba bg = base;
        if (t.is_dark) {
            bg = lerp_rgba(base, ColorRgba(1.0f, 1.0f, 1.0f, 1.0f), hover_t * 0.11f);
        } else if (hover_t > 0.01f) {
            bg = lerp_rgba(base, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), hover_t * 0.12f);
        }
        if (held) {
            bg = lerp_rgba(base, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), 0.14f);
        }
        const ColorRgba edge = lerp_rgba(base, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), t.is_dark ? 0.30f : 0.22f);
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), to_imu32(edge), radius);
        if (!held) {
            top_bevel(dl, ctx, p0, p1, to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, t.is_dark ? 0.32f : 0.22f)), radius);
        }
        fg = (fill == ActionFill::Live) ? t.text_on_live : t.text_on_accent;
        if (fill == ActionFill::Live) {
            // Deep-green inset cap with a crisp light legend so "Space" reads instantly on the
            // vivid Run face in both themes (>= 4.5:1 legend contrast).
            const ColorRgba cap = lerp_rgba(base, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), t.is_dark ? 0.56f : 0.38f);
            kc_bg = to_imu32(cap);
            kc_border = to_imu32(lerp_rgba(base, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), t.is_dark ? 0.70f : 0.55f));
            kc_fg = to_imu32(ColorRgba::from_hex_string("#F2FFF8"));
        } else {
            kc_bg = IM_COL32(0, 0, 0, 34);
            kc_border = to_imu32(fg, 0.42f);
            kc_fg = to_imu32(fg, 0.92f);
        }
    } else {
        const ColorRgba bg = held ? t.surface2 : lerp_rgba(t.surface3, t.surface_hover, hover_t);
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), to_imu32(t.border_control), radius);
        if (!held) {
            top_bevel(dl, ctx, p0, p1, raised_bevel_col(t), radius);
        }
        fg = lerp_rgba(t.text_secondary, t.text_primary, std::max(hover_t, 0.7f));
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const float icon_w = icon.has_value() ? ctx.px(15.0f) : 0.0f;
    const float kc_w = keycap_width(ctx, keycap);
    ImGui::PushFont(ctx.font_semibold ? ctx.font_semibold : ctx.font_sans, ctx.font_px(13));
    const ImVec2 ts = has_label ? ImGui::CalcTextSize(label) : ImVec2(0.0f, 0.0f);
    float content = icon_w;
    if (has_label) {
        content += (icon_w > 0.0f ? ctx.px(6.0f) : 0.0f) + ts.x;
    }
    if (kc_w > 0.0f) {
        content += ctx.px(8.0f) + kc_w;
    }
    float cx = p0.x + (w - content) * 0.5f;
    const float mid_y = p0.y + h * 0.5f;
    if (icon.has_value()) {
        draw_vector_icon(dl, *icon, ctx.snap(ImVec2(cx + icon_w * 0.5f, mid_y)), icon_w, to_imu32(fg));
        cx += icon_w;
    }
    if (has_label) {
        cx += (icon_w > 0.0f ? ctx.px(6.0f) : 0.0f);
        dl->AddText(ImVec2(ctx.snap(cx), ctx.snap(mid_y - ts.y * 0.5f)), to_imu32(fg), label);
        cx += ts.x;
    }
    ImGui::PopFont();
    if (kc_w > 0.0f) {
        cx += ctx.px(8.0f);
        const float kh = ctx.px(18.0f);
        draw_keycap(dl, ctx, ImVec2(cx, mid_y - kh * 0.5f), keycap, kh, kc_bg, kc_border, kc_fg);
    }

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return clicked;
}

// v2 segmented controls have no track: the group is defined by proximity alone.
inline void segmented_track(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 p0, ImVec2 p1, float r) {
    (void)dl;
    (void)ctx;
    (void)p0;
    (void)p1;
    (void)r;
}

// v2 active segment: the tonal `selected` fill only (no stroke, bevel, underline or amber); the
// label switches to text_primary SemiBold, so the state also reads in grayscale.
inline void segmented_active_face(
    ImDrawList* dl,
    const StudioUiContext& ctx,
    ImVec2 sp0,
    ImVec2 sp1,
    float r,
    bool amber) {
    (void)amber;
    crisp_frame(dl, ctx, sp0, sp1, to_imu32(ctx.theme->selected), IM_COL32(0, 0, 0, 0), r);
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
    bool draw_track = true,
    bool disabled = false,
    const char* disabled_tooltip = nullptr,
    float item_pad_logical = 12.0f,
    uint32_t disabled_item_mask = 0u) {
    if (count <= 0 || labels == nullptr) {
        return -1;
    }
    const ThemeTokens& t = *ctx.theme;
    ImFont* f_norm = ctx.font_sans;
    ImFont* f_semi = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    const float font_sz = ctx.font_px(13);
    const float h = ctx.px(height_logical);
    // Layout padding is unchanged (draw_track=false keeps zero padding so embedded
    // HUD groups keep their measured widths); the visual track is always drawn.
    const float pad = draw_track ? ctx.px(3.0f) : 0.0f;
    const float face_inset = draw_track ? 0.0f : ctx.px_snap(2.0f);
    const float item_pad_x = ctx.px(item_pad_logical);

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
    const float track_r = draw_track ? ctx.px(8.0f) : ctx.px(7.0f);
    if (disabled) {
        // Same footprint as the live control (never reflows); dimmed labels, no frame.
        (void)track_r;
        float dx = p0.x + pad;
        ImGui::PushFont(f_norm, font_sz);
        for (int i = 0; i < n; ++i) {
            const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
            const float sw = std::max(1.0f, seg_ws[static_cast<std::size_t>(i)]);
            const ImVec2 ts = ImGui::CalcTextSize(lbl);
            dl->AddText(
                ImVec2(ctx.snap(dx + (sw - ts.x) * 0.5f), ctx.snap(p0.y + (h - ts.y) * 0.5f)),
                to_imu32(t.text_disabled),
                lbl);
            dx += sw;
        }
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(p0);
        ImGui::Dummy(ImVec2(total_w, h));
        if (disabled_tooltip != nullptr && disabled_tooltip[0] != '\0' &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            studio_tooltip(ctx, disabled_tooltip);
        }
        return -1;
    }
    segmented_track(dl, ctx, p0, p1, track_r);

    int clicked_idx = -1;
    float cx = p0.x + pad;
    const float seg_r = draw_track ? ctx.px(6.0f) : ctx.px(5.5f);
    const float inner_h = std::max(1.0f, h - pad * 2.0f);
    ImGui::PushID(id_prefix);
    for (int i = 0; i < n; ++i) {
        const char* lbl = (labels[i] != nullptr) ? labels[i] : "";
        const float sw = std::max(1.0f, seg_ws[static_cast<std::size_t>(i)]);
        const ImVec2 sp0(cx, p0.y + pad);
        const ImVec2 sp1(cx + sw, p1.y - pad);
        ImGui::SetCursorScreenPos(sp0);
        ImGui::PushID(i);
        // Per-item disable: same footprint, not clickable, dimmed legend, tooltip explains why.
        const bool item_disabled = i < 32 && ((disabled_item_mask >> static_cast<uint32_t>(i)) & 1u) != 0u;
        if (item_disabled) {
            ImGui::Dummy(ImVec2(sw, inner_h));
        } else if (ImGui::InvisibleButton("##Seg", ImVec2(sw, inner_h), ImGuiButtonFlags_EnableNav)) {
            clicked_idx = i;
        }
        const ImGuiID sid = ImGui::GetID("##Seg");
        const bool hovered = item_disabled ? ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) : ImGui::IsItemHovered();
        const bool focus_ring = !item_disabled && show_keyboard_focus_ring();
        if (hovered && !item_disabled) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ctx.animate_id(sid, (hovered && !item_disabled) || focus_ring, 0.14f);
        const bool is_active = (i == active_idx);

        const ImVec2 fp0(sp0.x + face_inset, sp0.y + face_inset);
        const ImVec2 fp1(sp1.x - face_inset, sp1.y - face_inset);
        if (is_active) {
            segmented_active_face(dl, ctx, fp0, fp1, seg_r, amber_active);
        } else if (ht > 0.01f) {
            crisp_frame(dl, ctx, fp0, fp1, to_imu32(t.hover.with_alpha(t.hover.a * ht)), IM_COL32(0, 0, 0, 0), seg_r);
        }
        if (focus_ring) {
            draw_focus_ring(ctx, dl, fp0, fp1, seg_r);
        }

        ImGui::PushFont(is_active ? f_semi : f_norm, font_sz);
        const ImVec2 ts = ImGui::CalcTextSize(lbl);
        const ColorRgba fg = item_disabled
            ? t.text_disabled
            : (is_active ? t.text_primary : lerp_rgba(t.text_secondary, t.text_primary, ht));
        dl->AddText(
            ImVec2(ctx.snap(sp0.x + (sw - ts.x) * 0.5f), ctx.snap(sp0.y + ((sp1.y - sp0.y) - ts.y) * 0.5f)),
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
    segmented_track(dl, ctx, p0, p1, ctx.px(8.0f));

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
            segmented_active_face(dl, ctx, sp0, sp1, seg_r, !neutral_active);
        } else if (ht > 0.01f) {
            crisp_frame(dl, ctx, sp0, sp1, to_imu32(t.hover.with_alpha(t.hover.a * ht)), IM_COL32(0, 0, 0, 0), seg_r);
        }
        if (focus_ring) {
            draw_focus_ring(ctx, dl, sp0, sp1, seg_r);
        }

        ImGui::PushFont(is_active ? f_semi : f_norm, font_sz);
        const ImVec2 ts = ImGui::CalcTextSize(lbl);
        const ColorRgba fg = is_active
            ? t.text_primary
            : lerp_rgba(t.text_secondary, t.text_primary, ht);
        dl->AddText(
            ImVec2(ctx.snap(sp0.x + (sw - ts.x) * 0.5f), ctx.snap(sp0.y + ((sp1.y - sp0.y) - ts.y) * 0.5f)),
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
    float height_logical = 30.0f,
    bool text_dropdown = false) {
    if (item_count <= 0 || items == nullptr) {
        return false;
    }
    current_idx = std::clamp(current_idx, 0, item_count - 1);
    const ThemeTokens& t = *ctx.theme;
    const float h = ctx.px(height_logical);
    const float w = std::max(ctx.px(text_dropdown ? 32.0f : 64.0f), width_px);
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
    const float radius = ctx.px(6.0f);
    const ColorRgba fg = disabled ? t.text_disabled
                                  : (text_dropdown ? lerp_rgba(t.text_secondary, t.text_primary, ht) : t.text_primary);

    // v2: no stroke. A field combo is a borderless `well` fill; a text dropdown ("One-shot v")
    // is transparent at rest with the ghost `hover` fill. An open list keeps the `pressed` tone.
    if (text_dropdown) {
        const ColorRgba fill = popup_open ? t.pressed : t.hover.with_alpha(t.hover.a * ht);
        if (!disabled && fill.a > 0.001f) {
            crisp_frame(dl, ctx, p0, p1, to_imu32(fill), IM_COL32(0, 0, 0, 0), radius);
        }
    } else {
        ColorRgba bg = t.well;
        if (!disabled) {
            bg = composite_over(popup_open ? t.pressed : t.hover.with_alpha(t.hover.a * ht), t.well);
        }
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), IM_COL32(0, 0, 0, 0), radius);
    }
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, radius);
    }

    const float pad_l = ctx.px(text_dropdown ? 8.0f : 10.0f);
    const float chev_zone = ctx.px(text_dropdown ? 20.0f : 24.0f);
    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    const char* cur_lbl = (items[current_idx] != nullptr) ? items[current_idx] : "";
    const ImVec2 tsz = ImGui::CalcTextSize(cur_lbl);
    dl->PushClipRect(ImVec2(p0.x + pad_l, p0.y), ImVec2(p1.x - chev_zone, p1.y), true);
    dl->AddText(
        ImVec2(ctx.snap(p0.x + pad_l), ctx.snap(p0.y + (h - tsz.y) * 0.5f)),
        to_imu32(fg),
        cur_lbl);
    dl->PopClipRect();
    ImGui::PopFont();

    draw_chevron_down(
        dl,
        ctx.snap(ImVec2(p1.x - chev_zone * 0.5f, p0.y + h * 0.5f)),
        ctx.px(12.0f),
        to_imu32(disabled ? t.text_disabled : t.text_secondary));

    if (hovered && !popup_open && !clicked && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }

    bool changed = false;
    const float disp_h = ImGui::GetIO().DisplaySize.y;
    // Compare the REAL popup height (rows + padding, capped at 280 pt) with the room below.
    const float popup_h = ctx.px(std::min(static_cast<float>(item_count) * 24.0f + 12.0f, 280.0f));
    const float space_below = disp_h - p1.y - ctx.px(3.0f);
    const float space_above = p0.y - ctx.px(3.0f);
    const bool open_above = (disp_h > 0.0f) && (popup_h > space_below) && (space_above > space_below);
    if (open_above) {
        ImGui::SetNextWindowPos(ImVec2(p0.x, p0.y - ctx.px(3.0f)), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    } else {
        ImGui::SetNextWindowPos(ImVec2(p0.x, p1.y + ctx.px(3.0f)));
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(std::max(w, ctx.px(240.0f)), ctx.px(280.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ctx.px(6.0f), ctx.px(6.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ctx.px(10.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.raised));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(composite_over(t.hairline_float, t.raised)));
    if (ImGui::BeginPopup("##ComboPop")) {
        ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
        for (int i = 0; i < item_count; ++i) {
            const char* item_lbl = (items[i] != nullptr) ? items[i] : "";
            const bool is_sel = (i == current_idx);
            ImGui::PushID(i);
            if (is_sel) {
                ImGui::PushStyleColor(ImGuiCol_Header, to_imvec4(composite_over(t.selected, t.raised)));
                ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_primary));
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

// Subdued graphite knob for OFF switches/toggles (never a glaring white knob at rest).
inline ColorRgba off_knob_color(const ThemeTokens& t) noexcept {
    return t.is_dark ? lerp_rgba(t.border_control, t.text_muted, 0.35f) : t.border_control;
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

    const ImVec2 tp0 = ctx.snap(ImVec2(p0.x, p0.y + (h - track_h) * 0.5f));
    const ImVec2 tp1 = ctx.snap(ImVec2(tp0.x + track_w, tp0.y + track_h));
    // v2: borderless tonal track (stronger `pressed` tone when off, `live` / secondary when on).
    const ColorRgba on_col = accent_emerald ? t.live : t.text_secondary;
    const ColorRgba off_fill = t.pressed.with_alpha(std::min(1.0f, t.pressed.a * (hovered ? 1.8f : 1.4f)));
    const ColorRgba off_col = composite_over(off_fill, t.chrome);
    const ColorRgba track_col = lerp_rgba(off_col, on_col, anim_t);
    crisp_frame(dl, ctx, tp0, tp1, to_imu32(track_col), IM_COL32(0, 0, 0, 0), track_h * 0.5f);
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
    const ColorRgba thumb_col = lerp_rgba(t.text_secondary, ColorRgba(1.0f, 1.0f, 1.0f, 1.0f), anim_t);
    dl->AddCircleFilled(thumb_c, thumb_r, to_imu32(thumb_col), 16);

    if (lbl_sz.x > 0.0f) {
        ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
        dl->AddText(
            ImVec2(ctx.snap(tp1.x + gap), ctx.snap(p0.y + (h - lbl_sz.y) * 0.5f)),
            to_imu32(value ? t.text_primary : t.text_secondary),
            label);
        ImGui::PopFont();
    }

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
    return toggled;
}

// Labelled slider: name on the left, value on the right, a thin filled track between them, so the
// handle never covers the number. Arrow keys / gamepad nav work as on any ImGui slider.
inline bool studio_slider(
    StudioUiContext& ctx, const char* id, const char* label, float& value, float lo, float hi, const char* fmt, float width) {
    const ThemeTokens& t = *ctx.theme;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = ctx.px(28.0f);
    const float label_w = ctx.px(72.0f);
    const float value_w = ctx.px(64.0f);
    const float track_x0 = p0.x + label_w;
    const float track_w = std::max(ctx.px(40.0f), width - label_w - value_w);

    for (const ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab,
                             ImGuiCol_SliderGrabActive, ImGuiCol_Border, ImGuiCol_NavCursor}) {
        ImGui::PushStyleColor(c, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, std::max(0.0f, (h - ImGui::GetFontSize()) * 0.5f)));
    ImGui::SetCursorScreenPos(ImVec2(track_x0, p0.y));
    ImGui::SetNextItemWidth(track_w);
    // Typing a value (Ctrl+click) would open a text field in the invisible frame: slider only.
    const bool changed = ImGui::SliderFloat(id, &value, lo, hi, "", ImGuiSliderFlags_NoInput);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(7);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const bool focus_ring = show_keyboard_focus_ring();

    // Handle centre as ImGui maps it (2 px frame inset + half a grab at both ends).
    const float inset = 2.0f + ImGui::GetStyle().GrabMinSize * 0.5f;
    const float frac = hi > lo ? std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;
    const float cy = ctx.snap(p0.y + h * 0.5f);
    const float x0 = track_x0 + inset;
    const float x1 = track_x0 + track_w - inset;
    const float kx = x0 + (x1 - x0) * frac;
    // A range that crosses zero fills from its zero point, so "level" reads as an empty track.
    const float zero = (lo < 0.0f && hi > 0.0f) ? x0 + (x1 - x0) * (-lo / (hi - lo)) : x0;
    const float half = ctx.px(2.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // GetColorU32(ImVec4) applies the disabled alpha of BeginDisabled().
    const auto col = [](ColorRgba c) { return ImGui::GetColorU32(to_imvec4(c)); };
    dl->AddRectFilled(ImVec2(x0, cy - half), ImVec2(x1, cy + half), col(t.border_control), half);
    dl->AddRectFilled(ImVec2(std::min(zero, kx), cy - half), ImVec2(std::max(zero, kx), cy + half), col(t.accent), half);
    dl->AddCircleFilled(ImVec2(kx, cy), ctx.px(hot ? 8.0f : 7.0f), col(t.text_primary), 24);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, ImVec2(track_x0, p0.y), ImVec2(track_x0 + track_w, p0.y + h), ctx.px(6.0f));
    }

    ImGui::PushFont(ctx.font_sans, ctx.font_px(13));
    const float ty = ctx.snap(p0.y + (h - ImGui::GetTextLineHeight()) * 0.5f);
    dl->AddText(ImVec2(ctx.snap(p0.x), ty), col(t.text_secondary), label);
    char buf[32];
    std::snprintf(buf, sizeof(buf), fmt, static_cast<double>(value));
    const float bw = ImGui::CalcTextSize(buf).x;
    dl->AddText(ImVec2(ctx.snap(p0.x + width - bw), ty), col(t.text_primary), buf);
    ImGui::PopFont();

    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(width, h));
    return changed;
}

inline void section_label(StudioUiContext& ctx, const char* title, bool top_space = true) {
    const ThemeTokens& t = *ctx.theme;
    if (top_space) {
        ImGui::Dummy(ImVec2(0.0f, ctx.px(8.0f)));
    }
    ImFont* f = ctx.font_semibold ? ctx.font_semibold : ctx.font_sans;
    ImGui::PushFont(f, ctx.font_px(14));
    const ImVec2 pos = ctx.snap(ImGui::GetCursorScreenPos());
    const ImVec2 ts = ImGui::CalcTextSize(title);
    ImGui::GetWindowDrawList()->AddText(pos, to_imu32(t.text_primary), title);
    ImGui::Dummy(ts);
    ImGui::PopFont();
}

// v2 "card": a frameless section body. Content aligns with its section label; the
// next section starts 24 pt below (16 pt here + the section label's 8 pt top space).
inline void begin_studio_card(StudioUiContext& ctx, const char* id_str, float pad_y_logical = 11.0f) {
    (void)pad_y_logical;
    const float pad_x = 0.0f;
    const float pad_y = ctx.px(6.0f);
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
    (void)t;
    dl->ChannelsMerge();

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::Dummy(ImVec2(ctx.card.width, 0.0f));
    ctx.card.active = false;
}

// Passive FPGA pin / MIO silkscreen caption. Deliberately unboxed so students never
// mistake a package pin name for a dead button.
inline void pin_badge(StudioUiContext& ctx, const char* text, float fixed_w_px = 0.0f) {
    const ThemeTokens& t = *ctx.theme;
    ImFont* fm = ctx.font_mono ? ctx.font_mono : ctx.font_sans;
    ImGui::PushFont(fm, ctx.font_mono_px(11));
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float h = ctx.px(18.0f);
    const float pad_x = ctx.px(5.0f);
    const float w = (fixed_w_px > 1.0f) ? fixed_w_px : (ts.x + pad_x * 2.0f);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(
        ImVec2(ctx.snap(p0.x + (w - ts.x) * 0.5f), ctx.snap(p0.y + (h - ts.y) * 0.5f)),
        to_imu32(t.text_muted),
        text);
    ImGui::PopFont();
}

// Machined vertical slide switch (ZedBoard SW0..SW7): a `switch_recess` slot with a
// `switch_actuator` cap (>= 3:1 against the recess in both themes, asserted by theme-contrast),
// a crisp contact edge and one engraved `switch_marker` position ridge. ON = actuator up, OFF =
// actuator down. No colour fill: the LED above carries the colour, and position alone encodes
// the state (grayscale-safe).
inline bool vertical_slide_switch(
    StudioUiContext& ctx,
    const char* id_str,
    bool on,
    float col_w_px,
    const char* tooltip = nullptr,
    float track_w_logical = 14.0f,
    float track_h_logical = 28.0f) {
    const ThemeTokens& t = *ctx.theme;
    const float sw_w = ctx.px_snap(track_w_logical);
    const float sw_h = ctx.px_snap(track_h_logical);
    const float hit_w = std::max(sw_w + ctx.px(6.0f), col_w_px);
    const float hit_h = sw_h;

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id_str, ImVec2(hit_w, hit_h), ImGuiButtonFlags_EnableNav);
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const bool focus_ring = show_keyboard_focus_ring();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    const float anim_t = ctx.animate_id(id, on, 0.12f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 none = IM_COL32(0, 0, 0, 0);

    const ImVec2 tp0 = ctx.snap(ImVec2(p0.x + (hit_w - sw_w) * 0.5f, p0.y + (hit_h - sw_h) * 0.5f));
    const ImVec2 tp1(tp0.x + sw_w, tp0.y + sw_h);
    const float slot_r = ctx.px(4.0f);

    // Slot: the recess tone (a touch lighter under the cursor) with a 1 px inner top shade.
    // An ON switch uncovers a `live` slot below the cap, so the row reads as a bit pattern.
    ColorRgba slot = lerp_rgba(t.switch_recess, lerp_rgba(t.live, t.switch_recess, t.is_dark ? 0.35f : 0.15f), anim_t);
    if (hovered || held) {
        slot = composite_over(t.hover.with_alpha(t.hover.a * (held ? 1.6f : 1.0f)), slot);
    }
    crisp_frame(dl, ctx, tp0, tp1, to_imu32(slot), none, slot_r);
    top_bevel(dl, ctx, tp0, tp1, IM_COL32(0, 0, 0, t.is_dark ? 120 : 70), slot_r, 0.0f);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, tp0, tp1, slot_r);
    }

    // Actuator: (slot - 2) square cap with a crisp contact edge on its travel side, a top
    // highlight, and one engraved ridge across its middle (the position marker).
    const float inset = ctx.px_snap(1.0f);
    const float act = sw_w - inset * 2.0f;
    const float y_on = tp0.y + inset;
    const float y_off = tp1.y - inset - act;
    const float ay = ctx.snap(y_off + (y_on - y_off) * anim_t);
    const ImVec2 a0(tp0.x + inset, ay);
    const ImVec2 a1(a0.x + act, ay + act);
    const float act_r = ctx.px(3.0f);
    ColorRgba act_col = t.switch_actuator;
    if (hovered) {
        act_col = lerp_rgba(act_col, t.is_dark ? t.text_primary : t.raised, 0.18f);
    }
    // Contact edge: a dark 1 px shadow under the cap (it sits on the recess, so it never washes out).
    dl->AddRectFilled(ImVec2(a0.x, a0.y + ctx.hairline()), ImVec2(a1.x, a1.y + ctx.hairline()),
                      IM_COL32(0, 0, 0, t.is_dark ? 200 : 110), act_r);
    crisp_frame(dl, ctx, a0, a1, to_imu32(act_col), none, act_r);
    top_bevel(dl, ctx, a0, a1, to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, t.is_dark ? 0.35f : 0.95f)), act_r, 0.0f);
    const float ridge_h = std::max(ctx.hairline() * 2.0f, ctx.px_snap(2.0f));
    const float ry = ctx.snap(a0.y + (act - ridge_h) * 0.5f);
    dl->AddRectFilled(ImVec2(a0.x + ctx.px(2.0f), ry), ImVec2(a1.x - ctx.px(2.0f), ry + ridge_h), to_imu32(t.switch_marker));
    // Grip: one crisp hairline groove each side of the ridge (a knurled finger-rest on the cap).
    if (act >= ctx.px(10.0f)) {
        const float groove_h = std::max(ctx.hairline(), 1.0f);
        const float gap = ctx.px_snap(3.0f);
        const ImU32 groove_col = to_imu32(t.switch_marker, t.is_dark ? 0.55f : 0.60f);
        for (const float gy : {ry - gap, ry + ridge_h + gap - groove_h}) {
            const float y = ctx.snap(gy);
            if (y > a0.y + ctx.px(1.5f) && y + groove_h < a1.y - ctx.px(1.5f)) {
                dl->AddRectFilled(ImVec2(a0.x + ctx.px(3.0f), y), ImVec2(a1.x - ctx.px(3.0f), y + groove_h), groove_col);
            }
        }
    }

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
    float width_override_logical = 0.0f,
    int label_px = 12) {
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
    const float r = ctx.px(6.0f);

    // v2 tonal key: quiet `hover` tone at rest, `pressed` when down (legend turns active_col).
    const ColorRgba rest = lerp_rgba(t.hover, t.pressed, ht * 0.6f);
    const ColorRgba fill = is_down ? t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 2.0f)) : rest;
    crisp_frame(dl, ctx, p0, p1, to_imu32(fill), IM_COL32(0, 0, 0, 0), r);
    if (focus_ring) {
        draw_focus_ring(ctx, dl, p0, p1, r);
    }

    const ColorRgba fg = is_down ? active_col : t.text_secondary;
    ImFont* fm = ctx.font_mono_bold ? ctx.font_mono_bold : (ctx.font_semibold ? ctx.font_semibold : ctx.font_sans);
    ImGui::PushFont(fm, ctx.font_px(label_px));
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(
        ImVec2(ctx.snap(p0.x + (w - ts.x) * 0.5f), ctx.snap(p0.y + (h - ts.y) * 0.5f)),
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

    const ImVec2 center = ctx.snap(ImVec2(p0.x + col_w * 0.5f, p0.y + ctx.px(10.0f)));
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

    const float ring_w = ctx.stroke(ctx.px(1.5f));
    if (lit) {
        dl->AddCircleFilled(center, lamp_r + ctx.px(3.5f), to_imu32(led_col, (t.is_dark ? 0.25f : 0.20f) * glow_strength), 24);
        dl->AddCircleFilled(center, lamp_r, to_imu32(led_col), 24);
        if (glow_strength < 0.35f) {
            dl->AddCircle(center, lamp_r - ring_w * 0.5f, to_imu32(t.hairline, 1.0f - glow_strength * 2.0f), 24, ring_w);
        }
        dl->AddCircleFilled(
            ImVec2(center.x - lamp_r * 0.30f, center.y - lamp_r * 0.30f),
            lamp_r * 0.26f,
            to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.62f * glow_strength)),
            12);
    } else {
        dl->AddCircleFilled(center, lamp_r, to_imu32(t.led_off_fill), 24);
        const ColorRgba ring = t.is_dark ? ColorRgba(1.0f, 1.0f, 1.0f, 0.06f) : ColorRgba(0.0f, 0.0f, 0.0f, 0.10f);
        dl->AddCircle(center, lamp_r - ring_w * 0.5f, to_imu32(ring), 24, ring_w);
    }
    if (fault) {
        dl->AddCircle(center, lamp_r + ctx.px(2.5f), to_imu32(t.accent_danger), 24, ctx.stroke(ctx.px(1.5f)));
    }

    ImGui::PushFont(ctx.font_mono ? ctx.font_mono : ctx.font_sans, ctx.font_px(12));
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(
        ImVec2(ctx.snap(p0.x + (col_w - ts.x) * 0.5f), ctx.snap(p0.y + ctx.px(22.0f))),
        to_imu32(lit ? t.text_primary : t.text_secondary),
        label);
    ImGui::PopFont();

    if (hovered && tooltip != nullptr && tooltip[0] != '\0') {
        studio_tooltip(ctx, tooltip);
    }
}

} // namespace vzlab::bench::d3d::ui
