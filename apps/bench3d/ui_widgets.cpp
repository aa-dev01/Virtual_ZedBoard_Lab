#include "ui_widgets.hpp"

#include <array>
#include <cfloat>
#include <cstdio>

namespace vzlab::bench::d3d::ui {

namespace {

inline bool visible_col(ImU32 c) noexcept { return ((c >> IM_COL32_A_SHIFT) & 0xFFu) != 0u; }
inline bool opaque_col(ImU32 c) noexcept { return ((c >> IM_COL32_A_SHIFT) & 0xFFu) == 0xFFu; }

void top_bevel(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, ImU32 col, float r, float border_pt = 1.0f) {
    if (!dl || !visible_col(col)) return;
    const ImVec2 p0 = ctx.snap(a), p1 = ctx.snap(b);
    const float s = ctx.stroke(border_pt), ins = s + std::max(0.0f, r - s) * 0.75f;
    if (p1.x - ins > p0.x + ins && (p1.y - p0.y) > s * 2.0f + ctx.hairline()) {
        dl->AddRectFilled(ImVec2(p0.x + ins, p0.y + s), ImVec2(p1.x - ins, p0.y + s + ctx.hairline()), col);
    }
}

ImVec2 anchored_tooltip_pos(ImVec2 lo, ImVec2 hi, ImVec2 tip, ImVec2 disp, float gap, float margin) noexcept {
    const float x = std::clamp((lo.x + hi.x - tip.x) * 0.5f, margin, std::max(margin, disp.x - tip.x - margin));
    float y = hi.y + gap;
    if (y + tip.y > disp.y - margin) y = lo.y - gap - tip.y;
    return ImVec2(x, std::clamp(y, margin, std::max(margin, disp.y - tip.y - margin)));
}

} // namespace

float StudioUiContext::animate_id(ImGuiID id, bool target, float duration_s) {
    const float goal = target ? 1.0f : 0.0f;
    ImGuiStorage* st = ImGui::GetStateStorage();
    if (deterministic || duration_s <= 1e-4f || !st) {
        if (st) st->SetFloat(id, goal);
        return goal;
    }
    const float cur0 = st->GetFloat(id, goal), step = std::min(1.0f, std::max(dt_s, 1e-4f) / duration_s);
    const float cur = (cur0 < goal) ? std::min(goal, cur0 + step) : std::max(goal, cur0 - step);
    st->SetFloat(id, cur);
    if (std::abs(cur - goal) > 1e-4f) any_animating = true;
    const float inv = 1.0f - cur;
    return 1.0f - inv * inv * inv;
}

ScopedCard::ScopedCard(StudioUiContext& c, const char* id) : ctx(c) {
    const float pad_y = ctx.px(6.0f), avail_w = std::max(ctx.px(60.0f), ImGui::GetContentRegionAvail().x);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ctx.card = {p0, pad_y, avail_w, true};
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + pad_y));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(ctx.px(32.0f), avail_w));
}

ScopedCard::~ScopedCard() {
    if (!ctx.card.active) return;
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    const float y1 = std::max(ctx.card.min.y + ctx.card.pad_y * 2.0f, ImGui::GetItemRectMax().y + ctx.card.pad_y);
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(ctx.card.min.x, y1));
    ImGui::Dummy(ImVec2(ctx.card.width, 0.0f));
    ctx.card.active = false;
}

ScopedWindow::ScopedWindow(
    const char* name, ImVec2 pos, ImVec2 size, ImGuiWindowFlags flags,
    ImVec2 pad, float rounding, float border, std::optional<ColorRgba> bg, std::optional<ColorRgba> border_col) {
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, size.x), std::max(1.0f, size.y)), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad); ++vars;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, rounding); ++vars;
    if (border >= 0.0f) { ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, border); ++vars; }
    if (bg) { ImGui::PushStyleColor(ImGuiCol_WindowBg, to_imvec4(*bg)); ++cols; }
    if (border_col) { ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(*border_col)); ++cols; }
    visible = ImGui::Begin(name, nullptr, flags);
}

ScopedWindow::~ScopedWindow() {
    ImGui::End();
    if (cols > 0) ImGui::PopStyleColor(cols);
    if (vars > 0) ImGui::PopStyleVar(vars);
}

ScopedPopup::ScopedPopup(const StudioUiContext& ctx, const char* id, ImVec2 pad_l, float rnd_l, float min_w_l, float max_w_l, float max_h_l) {
    const ThemeTokens& t = *ctx.theme;
    if (min_w_l > 0.0f || max_w_l > 0.0f) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(ctx.px(min_w_l), 0.0f),
            ImVec2(max_w_l > 0.0f ? ctx.px(max_w_l) : FLT_MAX, max_h_l > 0.0f ? ctx.px(max_h_l) : FLT_MAX));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ctx.px(pad_l.x), ctx.px(pad_l.y)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ctx.px(rnd_l));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.raised));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(composite_over(t.hairline_float, t.raised)));
    open = ImGui::BeginPopup(id);
}

ScopedPopup::~ScopedPopup() {
    if (open) ImGui::EndPopup();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

ImVec2 text_size(const StudioUiContext& ctx, FontRole r, int px, const char* s, float wrap_w) {
    ScopedFont sf(ctx, r, px);
    return ImGui::CalcTextSize(s ? s : "", nullptr, false, wrap_w);
}

ImVec2 draw_text(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, ImVec2 pos, ColorRgba col, const char* s, float alpha) {
    ScopedFont sf(ctx, r, px);
    const char* txt = s ? s : "";
    const ImVec2 sz = ImGui::CalcTextSize(txt);
    if (dl && txt[0]) dl->AddText(ctx.snap(pos), to_imu32(col, alpha), txt);
    return sz;
}

ImVec2 draw_text_mid(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, float x, float mid_y, ColorRgba col, const char* s, float alpha) {
    ScopedFont sf(ctx, r, px);
    const char* txt = s ? s : "";
    const ImVec2 sz = ImGui::CalcTextSize(txt);
    if (dl && txt[0]) dl->AddText(ctx.snap(ImVec2(x, mid_y - sz.y * 0.5f)), to_imu32(col, alpha), txt);
    return sz;
}

ImVec2 draw_text_center(ImDrawList* dl, const StudioUiContext& ctx, FontRole r, int px, ImVec2 center, ColorRgba col, const char* s, float alpha) {
    ScopedFont sf(ctx, r, px);
    const char* txt = s ? s : "";
    const ImVec2 sz = ImGui::CalcTextSize(txt);
    if (dl && txt[0]) dl->AddText(ctx.snap(ImVec2(center.x - sz.x * 0.5f, center.y - sz.y * 0.5f)), to_imu32(col, alpha), txt);
    return sz;
}

void text_colored(const StudioUiContext& ctx, FontRole r, int px, ColorRgba col, const char* s, bool wrap) {
    ScopedFont sf(ctx, r, px);
    if (wrap) ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(to_imvec4(col), "%s", s ? s : "");
    if (wrap) ImGui::PopTextWrapPos();
}

void apply_studio_theme(const ThemeTokens& t, float dpi_scale) {
    const float s = std::clamp(dpi_scale, 0.75f, 3.0f);
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowBorderSize = st.ChildBorderSize = st.FrameBorderSize = st.TabBorderSize =
        st.TabBarBorderSize = st.TabBarOverlineSize = st.ImageBorderSize = st.SeparatorTextBorderSize = 0.0f;
    st.PopupBorderSize = 1.0f; st.WindowRounding = 0.0f; st.PopupRounding = 10.0f * s;
    st.ChildRounding = st.FrameRounding = st.GrabRounding = st.TabRounding = 6.0f * s;
    st.ScrollbarSize = 8.0f * s; st.ScrollbarRounding = 4.0f * s; st.ScrollbarPadding = 2.0f * s;
    st.WindowPadding = ImVec2(16.0f * s, 16.0f * s); st.FramePadding = ImVec2(10.0f * s, 6.0f * s);
    st.ItemSpacing = ImVec2(12.0f * s, 8.0f * s); st.ItemInnerSpacing = ImVec2(6.0f * s, 4.0f * s);
    st.CellPadding = ImVec2(8.0f * s, 5.0f * s); st.WindowMinSize = ImVec2(24.0f * s, 20.0f * s);
    st.GrabMinSize = 12.0f * s; st.ButtonTextAlign = ImVec2(0.5f, 0.5f);
    st.AntiAliasedLines = st.AntiAliasedFill = true;
    st.HoverStationaryDelay = 0.12f; st.HoverDelayShort = 0.15f; st.HoverDelayNormal = 0.45f;
    st.HoverFlagsForTooltipMouse = ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled;

    auto& c = st.Colors;
    const ImVec4 clr(0, 0, 0, 0), chr = to_imvec4(t.chrome), pri = to_imvec4(t.text_primary);
    for (const ImGuiCol k : {ImGuiCol_WindowBg, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive, ImGuiCol_TitleBgCollapsed, ImGuiCol_MenuBarBg}) c[k] = chr;
    for (const ImGuiCol k : {ImGuiCol_ChildBg, ImGuiCol_BorderShadow, ImGuiCol_ScrollbarBg, ImGuiCol_Button, ImGuiCol_ResizeGrip,
                             ImGuiCol_ResizeGripHovered, ImGuiCol_ResizeGripActive, ImGuiCol_Tab, ImGuiCol_TabDimmed, ImGuiCol_TableRowBg}) c[k] = clr;
    c[ImGuiCol_Text] = c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SliderGrabActive] = pri;
    c[ImGuiCol_TextDisabled] = to_imvec4(t.text_disabled);
    c[ImGuiCol_PopupBg] = to_imvec4(t.raised);
    c[ImGuiCol_Border] = c[ImGuiCol_TableBorderStrong] = to_imvec4(t.hairline_float);
    c[ImGuiCol_FrameBg] = to_imvec4(t.well);
    c[ImGuiCol_FrameBgHovered] = to_imvec4(composite_over(t.hover, t.well));
    c[ImGuiCol_FrameBgActive] = to_imvec4(composite_over(t.pressed, t.well));
    c[ImGuiCol_ScrollbarGrab] = to_imvec4(t.text_tertiary, 0.40f);
    c[ImGuiCol_ScrollbarGrabHovered] = to_imvec4(t.text_secondary, 0.70f);
    c[ImGuiCol_ScrollbarGrabActive] = to_imvec4(t.text_primary, 0.88f);
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_TabHovered] = to_imvec4(composite_over(t.hover, t.chrome));
    c[ImGuiCol_ButtonActive] = to_imvec4(composite_over(t.pressed, t.chrome));
    c[ImGuiCol_Header] = to_imvec4(composite_over(t.selected, t.raised));
    c[ImGuiCol_HeaderHovered] = to_imvec4(composite_over(t.hover, t.raised));
    c[ImGuiCol_HeaderActive] = to_imvec4(composite_over(t.pressed, t.raised));
    c[ImGuiCol_Separator] = c[ImGuiCol_TableBorderLight] = to_imvec4(t.hairline);
    c[ImGuiCol_SeparatorHovered] = to_imvec4(t.focus, 0.70f);
    c[ImGuiCol_SeparatorActive] = c[ImGuiCol_NavCursor] = to_imvec4(t.focus);
    c[ImGuiCol_TabSelected] = c[ImGuiCol_TabDimmedSelected] = c[ImGuiCol_TableHeaderBg] = to_imvec4(composite_over(t.selected, t.chrome));
    c[ImGuiCol_TableRowBgAlt] = to_imvec4(t.wave_stripe, 0.80f);
    c[ImGuiCol_TextSelectedBg] = to_imvec4(t.focus, 0.28f);
}

void draw_soft_shadow(ImDrawList* dl, ImVec2 lo, ImVec2 hi, float r, ColorRgba col, float spread, float y_off) {
    if (!dl || spread <= 0.5f || col.a <= 0.001f) return;
    for (int i = 5; i >= 1; --i) {
        const float f = static_cast<float>(i) / 5.0f, g = spread * f, fall = 1.0f - f * 0.82f;
        dl->AddRectFilled(ImVec2(lo.x - g, lo.y - g * 0.45f + y_off * f), ImVec2(hi.x + g, hi.y + g + y_off * f),
                          to_imu32(col.with_alpha(col.a * fall * fall * 0.42f)), r + g * 0.65f);
    }
}

void floating_panel(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r, float alpha, float spread_l, float y_off_l) {
    const ThemeTokens& t = *ctx.theme;
    draw_soft_shadow(dl, a, b, r, t.shadow_float.with_alpha(t.shadow_float.a * alpha), ctx.px(spread_l), ctx.px(y_off_l));
    crisp_frame(dl, ctx, a, b, to_imu32(t.raised, alpha), to_imu32(composite_over(t.hairline_float, t.raised), alpha), r);
}

void draw_chevron_down(ImDrawList* dl, ImVec2 c, float sz, ImU32 col) {
    if (!dl || sz <= 1.0f) return;
    const ImVec2 pts[3]{{c.x - sz * 0.34f, c.y - sz * 0.20f}, {c.x, c.y + sz * 0.20f}, {c.x + sz * 0.34f, c.y - sz * 0.20f}};
    dl->AddPolyline(pts, 3, col, ImDrawFlags_None, std::max(1.3f, sz * 0.12f));
}

void draw_vector_icon(ImDrawList* dl, IconId icon, ImVec2 c, float sz, ImU32 col) {
    if (!dl || sz <= 1.0f) return;
    const float r = sz * 0.5f, st = std::max(1.35f, sz * 0.115f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    auto poly = [&](std::initializer_list<std::pair<float, float>> pts, bool closed = false, float mul = 1.0f) {
        std::array<ImVec2, 8> buf{}; int n = 0;
        for (auto [x, y] : pts) buf[static_cast<std::size_t>(n++)] = P(x, y);
        dl->AddPolyline(buf.data(), n, col, closed ? ImDrawFlags_Closed : ImDrawFlags_None, st * mul);
    };
    auto ln = [&](float x0, float y0, float x1, float y1, float mul = 1.0f) { dl->AddLine(P(x0, y0), P(x1, y1), col, st * mul); };

    switch (icon) {
    case IconId::Play:   dl->AddTriangleFilled(P(-0.45f, -0.66f), P(0.72f, 0.0f), P(-0.45f, 0.66f), col); break;
    case IconId::Record: dl->AddCircleFilled(c, r * 0.46f, col, 20); break;
    case IconId::Pause: {
        const float bw = std::max(2.2f, r * 0.34f), gap = r * 0.22f, bh = r * 0.66f;
        dl->AddRectFilled(ImVec2(c.x - gap - bw, c.y - bh), ImVec2(c.x - gap, c.y + bh), col, bw * 0.35f);
        dl->AddRectFilled(ImVec2(c.x + gap, c.y - bh), ImVec2(c.x + gap + bw, c.y + bh), col, bw * 0.35f);
        break;
    }
    case IconId::Step: {
        dl->AddTriangleFilled(P(-0.65f, -0.60f), P(0.24f, 0.0f), P(-0.65f, 0.60f), col);
        const float bw = std::max(2.0f, r * 0.24f);
        dl->AddRectFilled(ImVec2(c.x + r * 0.38f, c.y - r * 0.58f), ImVec2(c.x + r * 0.38f + bw, c.y + r * 0.58f), col, bw * 0.35f);
        break;
    }
    case IconId::Reset: {
        std::array<ImVec2, 19> pts{};
        for (int i = 0; i <= 18; ++i) { const float a = -2.25f + 4.60f * (static_cast<float>(i) / 18.0f); pts[static_cast<std::size_t>(i)] = P(std::cos(a) * 0.66f, std::sin(a) * 0.66f); }
        dl->AddPolyline(pts.data(), 19, col, ImDrawFlags_None, st);
        dl->AddTriangleFilled(ImVec2(pts[0].x - r * 0.10f, pts[0].y - r * 0.38f), ImVec2(pts[0].x + r * 0.42f, pts[0].y + r * 0.06f), ImVec2(pts[0].x - r * 0.22f, pts[0].y + r * 0.24f), col);
        break;
    }
    case IconId::Sun:
        dl->AddCircleFilled(c, r * 0.32f, col, 16);
        for (int i = 0; i < 8; ++i) { const float a = static_cast<float>(i) * 0.78539816f, ro = (i % 2 == 0) ? 0.98f : 0.88f; ln(std::cos(a) * 0.60f, std::sin(a) * 0.60f, std::cos(a) * ro, std::sin(a) * ro); }
        break;
    case IconId::Moon: {
        std::array<ImVec2, 28> pts{};
        for (int i = 0; i < 16; ++i) { const float a = 0.72f + 4.30f * (static_cast<float>(i) / 15.0f); pts[static_cast<std::size_t>(i)] = P(std::cos(a) * 0.72f, std::sin(a) * 0.72f); }
        for (int i = 0; i < 12; ++i) { const float a = 4.45f - 3.13f * (static_cast<float>(i) / 11.0f); pts[static_cast<std::size_t>(16 + i)] = P(0.34f + std::cos(a) * 0.56f, -0.22f + std::sin(a) * 0.56f); }
        dl->AddPolyline(pts.data(), 28, col, ImDrawFlags_Closed, st * 1.1f);
        break;
    }
    case IconId::PanelRight:
        dl->AddRect(P(-0.80f, -0.68f), P(0.80f, 0.68f), col, r * 0.22f, 0, st);
        dl->AddRectFilled(ImVec2(c.x + r * 0.20f, c.y - r * 0.68f + st * 0.8f), ImVec2(c.x + r * 0.80f - st * 0.8f, c.y + r * 0.68f - st * 0.8f), col, r * 0.12f);
        break;
    case IconId::OverflowDots: for (float ox : {-0.56f, 0.0f, 0.56f}) dl->AddCircleFilled(P(ox, 0.0f), std::max(1.5f, r * 0.17f), col, 10); break;
    case IconId::Search:       dl->AddCircle(P(-0.16f, -0.16f), r * 0.52f, col, 18, st); ln(0.214f, 0.214f, 0.76f, 0.76f, 1.15f); break;
    case IconId::ChipZ:        dl->AddRect(P(-0.86f, -0.86f), P(0.86f, 0.86f), col, r * 0.28f, 0, st * 1.05f); poly({{-0.42f, -0.40f}, {0.42f, -0.40f}, {-0.42f, 0.40f}, {0.42f, 0.40f}}, false, 1.25f); break;
    case IconId::Check:        poly({{-0.60f, 0.04f}, {-0.15f, 0.48f}, {0.64f, -0.44f}}, false, 1.2f); break;
    case IconId::ChevronDown:  draw_chevron_down(dl, c, sz, col); break;
    case IconId::Clear:        ln(-0.72f, -0.44f, 0.72f, -0.44f); ln(-0.26f, -0.68f, 0.26f, -0.68f); poly({{-0.52f, -0.44f}, {-0.44f, 0.72f}, {0.44f, 0.72f}, {0.52f, -0.44f}}); ln(-0.16f, -0.16f, -0.16f, 0.44f, 0.9f); ln(0.16f, -0.16f, 0.16f, 0.44f, 0.9f); break;
    case IconId::Close:        ln(-0.50f, -0.50f, 0.50f, 0.50f, 1.1f); ln(-0.50f, 0.50f, 0.50f, -0.50f, 1.1f); break;
    case IconId::PopOut:       poly({{-0.05f, -0.40f}, {-0.72f, -0.40f}, {-0.72f, 0.72f}, {0.40f, 0.72f}, {0.40f, 0.05f}}); ln(-0.12f, 0.12f, 0.74f, -0.74f); ln(0.26f, -0.74f, 0.74f, -0.74f); ln(0.74f, -0.26f, 0.74f, -0.74f); break;
    case IconId::Fit:          for (float sx : {-1.0f, 1.0f}) for (float sy : {-1.0f, 1.0f}) poly({{sx * 0.78f, sy * 0.36f}, {sx * 0.78f, sy * 0.78f}, {sx * 0.36f, sy * 0.78f}}); break;
    case IconId::Ortho:        dl->AddRect(P(-0.74f, -0.74f), P(0.74f, 0.74f), col, r * 0.12f, 0, st); ln(0.0f, -0.74f, 0.0f, 0.74f); break;
    case IconId::Folder:       poly({{-0.86f, 0.66f}, {-0.86f, -0.62f}, {-0.26f, -0.62f}, {-0.02f, -0.32f}, {0.86f, -0.32f}, {0.86f, 0.66f}, {-0.86f, 0.66f}}); break;
    case IconId::Save:         ln(0.0f, -0.78f, 0.0f, 0.22f); poly({{-0.40f, -0.16f}, {0.0f, 0.24f}, {0.40f, -0.16f}}); poly({{-0.78f, 0.30f}, {-0.78f, 0.76f}, {0.78f, 0.76f}, {0.78f, 0.30f}}); break;
    case IconId::Plus:         ln(-0.62f, 0.0f, 0.62f, 0.0f, 1.1f); ln(0.0f, -0.62f, 0.0f, 0.62f, 1.1f); break;
    case IconId::Minus:        ln(-0.62f, 0.0f, 0.62f, 0.0f, 1.1f); break;
    }
}

void crisp_frame(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, ImU32 fill, ImU32 border, float r, float border_pt) {
    if (!dl) return;
    const ImVec2 p0 = ctx.snap(a), p1 = ctx.snap(b);
    const float w = p1.x - p0.x, h = p1.y - p0.y;
    if (w <= 0.0f || h <= 0.0f) return;
    const float rr = std::clamp(r, 0.0f, std::min(w, h) * 0.5f);
    if (!visible_col(border) || border_pt <= 0.0f) { if (visible_col(fill)) dl->AddRectFilled(p0, p1, fill, rr); return; }
    const float s = ctx.stroke(border_pt);
    if (opaque_col(fill) && w > s * 2.0f && h > s * 2.0f) {
        dl->AddRectFilled(p0, p1, border, rr);
        dl->AddRectFilled(ImVec2(p0.x + s, p0.y + s), ImVec2(p1.x - s, p1.y - s), fill, std::max(0.0f, rr - s));
        return;
    }
    if (visible_col(fill)) dl->AddRectFilled(p0, p1, fill, rr);
    const float hs = s * 0.5f;
    dl->PathRect(ImVec2(p0.x + hs, p0.y + hs), ImVec2(p1.x - hs, p1.y - hs), std::max(0.0f, rr - hs));
    dl->PathStroke(border, ImDrawFlags_Closed, s);
}

void crisp_hline(ImDrawList* dl, const StudioUiContext& ctx, float x0, float x1, float y, ImU32 col, float pt) {
    if (dl && visible_col(col)) { const float sy = ctx.snap(y); dl->AddRectFilled(ImVec2(ctx.snap(x0), sy), ImVec2(ctx.snap(x1), sy + ctx.stroke(pt)), col); }
}
void crisp_vline(ImDrawList* dl, const StudioUiContext& ctx, float x, float y0, float y1, ImU32 col, float pt) {
    if (dl && visible_col(col)) { const float sx = ctx.snap(x); dl->AddRectFilled(ImVec2(sx, ctx.snap(y0)), ImVec2(sx + ctx.stroke(pt), ctx.snap(y1)), col); }
}
void hairline(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, std::optional<ColorRgba> col) {
    if (!dl) return;
    const ImU32 c = to_imu32(col.value_or(ctx.theme->hairline));
    if (std::abs(a.y - b.y) < 0.5f) crisp_hline(dl, ctx, std::min(a.x, b.x), std::max(a.x, b.x), a.y, c);
    else crisp_vline(dl, ctx, a.x, std::min(a.y, b.y), std::max(a.y, b.y), c);
}
void readout_well(ImDrawList* dl, const StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r) { crisp_frame(dl, ctx, a, b, to_imu32(ctx.theme->well), 0u, r); }

bool any_popup_open() noexcept { return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); }
bool show_keyboard_focus_ring() noexcept { return ImGui::IsItemFocused() && ImGui::GetIO().NavVisible; }

void draw_focus_ring(StudioUiContext& ctx, ImDrawList* dl, ImVec2 p0, ImVec2 p1, float rounding) {
    if (!dl) return;
    const float o = ctx.px_snap(2.0f);
    crisp_frame(dl, ctx, ImVec2(p0.x - o, p0.y - o), ImVec2(p1.x + o, p1.y + o), 0u, to_imu32(ctx.theme->focus), rounding + o, std::max(2.0f, ctx.px(2.0f)));
}

void studio_tooltip(StudioUiContext& ctx, const char* text, const char* shortcut) {
    if (!text || !text[0] || ctx.suppress_tooltips || any_popup_open()) return;
    const ImGuiIO& io = ImGui::GetIO();
    if (io.MouseDown[0] || io.MouseDown[1] || io.MouseDown[2] || ImGui::IsMouseReleased(ImGuiMouseButton_Left) || ImGui::IsItemActive()) return;
    const ImGuiHoveredFlags fl = ctx.deterministic ? ImGuiHoveredFlags_AllowWhenDisabled : (ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled);
    if (!ImGui::IsItemHovered(fl)) {
        if (!ctx.deterministic && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ctx.tooltip_pending = true;
        return;
    }
    const ThemeTokens& t = *ctx.theme;
    const bool has_sc = shortcut && shortcut[0];
    const float pad_x = ctx.px(12.0f), pad_y = ctx.px(7.0f), gap = ctx.px(16.0f);
    const ImVec2 ksz = has_sc ? text_size(ctx, FontRole::Mono, 12, shortcut) : ImVec2(0, 0);
    const float max_w = std::max(ctx.px(120.0f), io.DisplaySize.x - ctx.px(24.0f));
    const float wrap_w = std::max(ctx.px(60.0f), std::min(ctx.px(360.0f), max_w - pad_x * 2.0f - (has_sc ? gap + ksz.x : 0.0f)));
    const ImVec2 tsz = text_size(ctx, FontRole::Sans, 13, text, wrap_w);
    const ImVec2 tip(pad_x * 2.0f + tsz.x + (has_sc ? gap + ksz.x : 0.0f), pad_y * 2.0f + std::max(tsz.y, ksz.y));
    ImGui::SetNextWindowPos(anchored_tooltip_pos(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), tip, io.DisplaySize, ctx.px(6.0f), ctx.px(6.0f)));
    ImGui::SetNextWindowSize(tip);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ctx.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, ctx.stroke(1.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, to_imvec4(t.raised));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(t.hairline_float));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_primary));
    if (ImGui::BeginTooltip()) {
        { ScopedFont f(ctx, FontRole::Sans, 13); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w); ImGui::TextUnformatted(text); ImGui::PopTextWrapPos(); }
        if (has_sc) { ImGui::SameLine(0.0f, gap); text_colored(ctx, FontRole::Mono, 12, t.text_secondary, shortcut); }
        ImGui::EndTooltip();
    }
    ImGui::PopStyleColor(3); ImGui::PopStyleVar(3);
}

void status_chip(StudioUiContext& ctx, const char* label, ColorRgba dot_col, std::optional<ColorRgba> bg_override) {
    const ImVec2 ts = text_size(ctx, FontRole::Semi, 12, label);
    const float h = ctx.px(22.0f), px = ctx.px(9.0f), dr = ctx.px(3.2f), gap = ctx.px(6.0f), w = px * 2.0f + dr * 2.0f + gap + ts.x;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (bg_override) crisp_frame(dl, ctx, p0, ImVec2(p0.x + w, p0.y + h), to_imu32(*bg_override), 0u, h * 0.5f);
    const ImVec2 dc = ctx.snap(ImVec2(p0.x + px + dr, p0.y + h * 0.5f));
    dl->AddCircleFilled(dc, dr, to_imu32(dot_col), 14);
    draw_text_mid(dl, ctx, FontRole::Semi, 12, dc.x + dr + gap, p0.y + h * 0.5f, ctx.theme->text_primary, label);
}

void draw_xray_badge(ImDrawList* dl, StudioUiContext& ctx, ImVec2 center, const char* text) {
    if (!dl || !text || !text[0]) return;
    const ImVec2 ts = text_size(ctx, FontRole::Mono, 11, text);
    const float h = std::round(ts.y + ctx.px(4.0f)), w = std::round(std::max(h, ts.x + ctx.px(10.0f)));
    const ImVec2 p0 = ctx.snap(ImVec2(center.x - w * 0.5f, center.y - h * 0.5f));
    floating_panel(dl, ctx, p0, ImVec2(p0.x + w, p0.y + h), ctx.px(4.0f), 1.0f, 4.0f, 1.0f);
    draw_text_center(dl, ctx, FontRole::Mono, 11, ImVec2(p0.x + w * 0.5f, p0.y + h * 0.5f), ctx.theme->text_primary, text);
}

void xray_last_item(StudioUiContext& ctx, const char* shortcut) {
    if (!ctx.shortcut_xray || !shortcut || !shortcut[0]) return;
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float bh = ctx.px(17.0f);
    draw_xray_badge(ImGui::GetWindowDrawList(), ctx, ImVec2((a.x + b.x) * 0.5f, std::max(a.y + bh * 0.5f, b.y - bh * 0.5f)), shortcut);
}

float keycap_width(StudioUiContext& ctx, const char* text) {
    return (text && text[0]) ? std::max(text_size(ctx, FontRole::Mono, 11, text).x + ctx.px(10.0f), ctx.px(18.0f)) : 0.0f;
}

void draw_keycap(ImDrawList* dl, StudioUiContext& ctx, ImVec2 p0, const char* text, float h, ImU32 bg, ImU32 border, ImU32 fg) {
    if (!dl || !text || !text[0]) return;
    const float w = keycap_width(ctx, text);
    const ImVec2 a = ctx.snap(p0), b = ctx.snap(ImVec2(p0.x + w, p0.y + h));
    crisp_frame(dl, ctx, a, b, bg, border, ctx.px(4.0f));
    ScopedFont f(ctx, FontRole::Mono, 11);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    dl->AddText(ctx.snap(ImVec2(a.x + (w - ts.x) * 0.5f, a.y + (h - ts.y) * 0.5f)), fg, text);
}

float studio_button_width(StudioUiContext& ctx, const BtnSpec& s) {
    if (s.tone == BtnTone::Hold) return ctx.px(s.min_w > 0.0f ? s.min_w : s.height);
    const bool has_lbl = s.label && s.label[0];
    const float iw = s.icon ? ctx.px(s.icon_px) : 0.0f, kw = keycap_width(ctx, s.keycap);
    float content = iw + (has_lbl ? (iw > 0.0f ? ctx.px(6.0f) : 0.0f) + text_size(ctx, FontRole::Semi, s.label_px, s.label).x : 0.0f)
                       + (kw > 0.0f ? ctx.px(8.0f) + kw : 0.0f);
    const float pad = (!has_lbl && kw <= 0.0f) ? 0.0f : ctx.px(has_lbl ? 12.0f : 9.0f);
    return std::round(std::max(ctx.px(s.min_w), content + pad * 2.0f));
}

bool studio_button(StudioUiContext& ctx, const char* id_str, const BtnSpec& s) {
    const ThemeTokens& t = *ctx.theme;
    const bool has_lbl = s.label && s.label[0];
    const float h = ctx.px(s.height), w = studio_button_width(ctx, s);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + h);
    const bool clicked = !s.disabled && ImGui::InvisibleButton(id_str, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    if (s.disabled) ImGui::Dummy(ImVec2(w, h));
    const ImGuiID id = ImGui::GetID(id_str);
    const bool hov_raw = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled), hov = !s.disabled && ImGui::IsItemHovered();
    const bool held = !s.disabled && ImGui::IsItemActive(), focus = !s.disabled && show_keyboard_focus_ring();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const BtnTone tone = (s.active && (s.tone == BtnTone::Ghost || s.tone == BtnTone::Tonal)) ? BtnTone::Selected : s.tone;
    const float ht = ctx.animate_id(id, hov || held || focus, (tone == BtnTone::Tonal || tone == BtnTone::Raised || tone == BtnTone::Accent) ? 0.14f : 0.12f);
    const float rad = ctx.px((tone == BtnTone::Raised || tone == BtnTone::Accent) ? 7.0f : 6.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ColorRgba fg = t.text_primary;
    ImU32 kc_bg = to_imu32(t.surface_well), kc_bd = to_imu32(t.border_control), kc_fg = to_imu32(t.text_secondary);
    if (s.disabled) {
        if (tone == BtnTone::Raised || tone == BtnTone::Accent) { crisp_frame(dl, ctx, p0, p1, to_imu32(t.surface2), to_imu32(t.border_control, 0.55f), rad); kc_bd = to_imu32(t.border_control, 0.45f); }
        else if (tone == BtnTone::Run || tone == BtnTone::Selected) crisp_frame(dl, ctx, p0, p1, to_imu32(tone == BtnTone::Run ? t.selected : t.hover), 0u, rad);
        fg = t.text_disabled; kc_fg = to_imu32(t.text_disabled);
    } else if (tone == BtnTone::Hold) {
        const bool dn = s.active || held;
        crisp_frame(dl, ctx, p0, p1, to_imu32(dn ? t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 2.0f)) : lerp_rgba(t.hover, t.pressed, ht * 0.6f)), 0u, rad);
        fg = dn ? (s.active_col.a > 0.0f ? s.active_col : t.live) : t.text_secondary;
    } else if (tone == BtnTone::Run) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(held ? lerp_rgba(t.run_fill, {0, 0, 0, 1}, 0.12f) : lerp_rgba(t.run_fill, t.is_dark ? ColorRgba(1, 1, 1, 1) : ColorRgba(0, 0, 0, 1), ht * 0.08f)), 0u, rad);
        fg = t.run_text;
    } else if (tone == BtnTone::Accent) {
        const ColorRgba bg = held ? lerp_rgba(t.accent_primary, {0, 0, 0, 1}, 0.14f) : lerp_rgba(t.accent_primary, t.is_dark ? ColorRgba(1, 1, 1, 1) : ColorRgba(0, 0, 0, 1), ht * (t.is_dark ? 0.11f : 0.12f));
        crisp_frame(dl, ctx, p0, p1, to_imu32(bg), to_imu32(lerp_rgba(t.accent_primary, {0, 0, 0, 1}, t.is_dark ? 0.30f : 0.22f)), rad);
        if (!held) top_bevel(dl, ctx, p0, p1, to_imu32(ColorRgba(1, 1, 1, t.is_dark ? 0.32f : 0.22f)), rad);
        fg = t.text_on_accent; kc_bg = IM_COL32(0, 0, 0, 34); kc_bd = to_imu32(fg, 0.42f); kc_fg = to_imu32(fg, 0.92f);
    } else if (tone == BtnTone::Raised) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(held ? t.surface2 : lerp_rgba(t.surface3, t.surface_hover, ht)), to_imu32(t.border_control), rad);
        if (!held) top_bevel(dl, ctx, p0, p1, to_imu32(ColorRgba(1, 1, 1, t.is_dark ? 0.085f : 0.95f)), rad);
        fg = lerp_rgba(t.text_secondary, t.text_primary, std::max(ht, 0.7f));
    } else if (tone == BtnTone::Selected) {
        crisp_frame(dl, ctx, p0, p1, to_imu32((held || ht > 0.5f) ? t.pressed : t.selected), 0u, rad);
    } else if (tone == BtnTone::Tonal) {
        crisp_frame(dl, ctx, p0, p1, to_imu32(held ? t.pressed : lerp_rgba(t.hover, t.pressed, ht * 0.6f)), 0u, rad);
        fg = lerp_rgba(t.text_secondary, t.text_primary, std::max(ht, 0.6f));
    } else {
        if (const ColorRgba fill = held ? t.pressed : t.hover.with_alpha(t.hover.a * ht); fill.a > 0.001f) crisp_frame(dl, ctx, p0, p1, to_imu32(fill), 0u, rad);
        fg = lerp_rgba(t.text_secondary, t.text_primary, ht);
    }
    if (focus) draw_focus_ring(ctx, dl, p0, p1, rad);

    const float iw = s.icon ? ctx.px(s.icon_px) : 0.0f, kw = keycap_width(ctx, s.keycap), mid_y = p0.y + h * 0.5f;
    const FontRole fr = (tone == BtnTone::Hold) ? FontRole::MonoBold : ((tone == BtnTone::Tonal && !s.active) ? FontRole::Sans : FontRole::Semi);
    const ImVec2 ts = has_lbl ? text_size(ctx, fr, s.label_px, s.label) : ImVec2(0, 0);
    float cx = p0.x + (w - (iw + (has_lbl ? (iw > 0.0f ? ctx.px(6.0f) : 0.0f) + ts.x : 0.0f) + (kw > 0.0f ? ctx.px(8.0f) + kw : 0.0f))) * 0.5f;
    if (s.icon) { draw_vector_icon(dl, *s.icon, ctx.snap(ImVec2(cx + iw * 0.5f, mid_y)), iw, to_imu32(fg)); cx += iw + (has_lbl ? ctx.px(6.0f) : 0.0f); }
    if (has_lbl) { draw_text_mid(dl, ctx, fr, s.label_px, cx, mid_y, fg, s.label); cx += ts.x; }
    if (kw > 0.0f) { const float kh = ctx.px(18.0f); draw_keycap(dl, ctx, ImVec2(cx + ctx.px(8.0f), mid_y - kh * 0.5f), s.keycap, kh, kc_bg, kc_bd, kc_fg); }
    if (s.tooltip && s.tooltip[0] && (tone == BtnTone::Hold ? hov : hov_raw)) studio_tooltip(ctx, s.tooltip, s.shortcut);
    xray_last_item(ctx, s.shortcut);
    return tone == BtnTone::Hold ? held : clicked;
}

float studio_segments_width(StudioUiContext& ctx, const char* const* labels, int count, float item_pad) {
    ScopedFont f(ctx, FontRole::Semi, 13);
    float w = 0.0f;
    for (int i = 0; i < count; ++i) w += std::round(ImGui::CalcTextSize(labels[i]).x + ctx.px(item_pad) * 2.0f);
    return w;
}

int studio_segments(
    StudioUiContext& ctx, const char* id_prefix, const char* const* labels, int count, int active_idx,
    SegStyle style, float h_or_top, float bottom, float hairline_px, float item_pad,
    const char* const* tooltips, const char* const* shortcuts, bool fill_width) {
    if (count <= 0 || !labels) return -1;
    const ThemeTokens& t = *ctx.theme;
    const bool ul = (style == SegStyle::Underline);
    const float pad = ul ? 0.0f : ctx.px(3.0f), h = ul ? std::max(1.0f, bottom - h_or_top) : ctx.px(h_or_top);
    const int n = std::min(count, 12);
    std::array<float, 12> ws{};
    float total_w = pad * 2.0f;
    if (!ul && fill_width) {
        total_w = std::max(ctx.px(100.0f), ImGui::GetContentRegionAvail().x);
        for (int i = 0; i < n; ++i) ws[static_cast<std::size_t>(i)] = (total_w - pad * 2.0f) / static_cast<float>(n);
    } else {
        ScopedFont f(ctx, FontRole::Semi, 13);
        for (int i = 0; i < n; ++i) {
            ws[static_cast<std::size_t>(i)] = std::round(ImGui::CalcTextSize(labels[i] ? labels[i] : "").x + ctx.px(item_pad) * 2.0f);
            total_w += ws[static_cast<std::size_t>(i)];
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ul ? ImVec2(ImGui::GetCursorScreenPos().x, h_or_top) : ImGui::GetCursorScreenPos();
    int clicked = -1; float cx = p0.x + pad;
    ImGui::PushID(id_prefix);
    for (int i = 0; i < n; ++i) {
        const char* lbl = labels[i] ? labels[i] : "";
        const float sw = std::max(1.0f, ws[static_cast<std::size_t>(i)]);
        const ImVec2 sp0(cx, p0.y + pad), sp1(cx + sw, p0.y + h - pad);
        ImGui::SetCursorScreenPos(sp0); ImGui::PushID(i);
        if (ImGui::InvisibleButton("##Seg", ImVec2(sw, sp1.y - sp0.y), ImGuiButtonFlags_EnableNav)) clicked = i;
        const ImGuiID sid = ImGui::GetItemID(); ImGui::PopID();
        const bool active = (i == active_idx), hov = ImGui::IsItemHovered(), foc = show_keyboard_focus_ring();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float ht = ctx.animate_id(sid, hov || foc, ul ? 0.12f : 0.14f);
        if (!ul) {
            if (active) crisp_frame(dl, ctx, sp0, sp1, to_imu32(t.selected), 0u, ctx.px(6.0f));
            else if (ht > 0.01f) crisp_frame(dl, ctx, sp0, sp1, to_imu32(t.hover.with_alpha(t.hover.a * ht)), 0u, ctx.px(6.0f));
            if (foc) draw_focus_ring(ctx, dl, sp0, sp1, ctx.px(6.0f));
        }
        const float mid_y = (sp0.y + sp1.y) * 0.5f;
        const ImVec2 ts = draw_text_center(dl, ctx, (active || ul) ? FontRole::Semi : FontRole::Sans, 13,
            ImVec2(sp0.x + sw * 0.5f, mid_y), active ? t.text_primary : lerp_rgba(t.text_secondary, t.text_primary, ht), lbl);
        if (ul && foc) {
            const float fy0 = mid_y - ts.y * 0.5f - ctx.px(5.0f);
            draw_focus_ring(ctx, dl, ImVec2(sp0.x + ctx.px(4.0f), fy0), ImVec2(sp1.x - ctx.px(4.0f), fy0 + ts.y + ctx.px(10.0f)), ctx.px(6.0f));
        }
        if (ul && active) {
            const float uh = ctx.stroke(ctx.px(2.5f)), y1 = ctx.snap(bottom) - hairline_px, ins = ctx.px(item_pad) - ctx.px(2.0f);
            dl->AddRectFilled(ImVec2(ctx.snap(sp0.x + ins), y1 - uh), ImVec2(ctx.snap(sp1.x - ins), y1), to_imu32(t.accent));
        }
        if (hov && tooltips && tooltips[i] && tooltips[i][0]) studio_tooltip(ctx, tooltips[i], shortcuts ? shortcuts[i] : nullptr);
        if (ul && shortcuts && ctx.shortcut_xray) draw_xray_badge(dl, ctx, ImVec2(sp0.x + sw * 0.5f, bottom - ctx.px(12.5f)), shortcuts[i]);
        cx += sw;
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ul ? ImVec2(cx, p0.y) : p0);
    ImGui::Dummy(ImVec2(ul ? 0.0f : total_w, h));
    return clicked;
}

bool studio_combo(
    StudioUiContext& ctx, const char* id_str, int& current_idx, const char* const* items, int item_count,
    float width_px, const char* tooltip, bool disabled, float height_logical, bool text_dropdown) {
    if (item_count <= 0 || !items) return false;
    current_idx = std::clamp(current_idx, 0, item_count - 1);
    const ThemeTokens& t = *ctx.theme;
    const float h = ctx.px(height_logical), w = std::max(ctx.px(text_dropdown ? 32.0f : 64.0f), width_px);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + h);
    ImGui::PushID(id_str);
    const bool clicked = !disabled && ImGui::InvisibleButton("##ComboBtn", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    if (disabled) ImGui::Dummy(ImVec2(w, h));
    const bool hov = !disabled && ImGui::IsItemHovered(), foc = !disabled && show_keyboard_focus_ring(), pop = ImGui::IsPopupOpen("##ComboPop");
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float ht = ctx.animate_id(ImGui::GetID("##ComboBtn"), hov || pop || foc, 0.14f);
    if (clicked) ImGui::OpenPopup("##ComboPop");

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ColorRgba hcol = pop ? t.pressed : t.hover.with_alpha(t.hover.a * ht);
    if (!text_dropdown) crisp_frame(dl, ctx, p0, p1, to_imu32(disabled ? t.well : composite_over(hcol, t.well)), 0u, ctx.px(6.0f));
    else if (!disabled && hcol.a > 0.001f) crisp_frame(dl, ctx, p0, p1, to_imu32(hcol), 0u, ctx.px(6.0f));
    if (foc) draw_focus_ring(ctx, dl, p0, p1, ctx.px(6.0f));

    const float pad_l = ctx.px(text_dropdown ? 8.0f : 10.0f), chev_z = ctx.px(text_dropdown ? 20.0f : 24.0f);
    dl->PushClipRect(ImVec2(p0.x + pad_l, p0.y), ImVec2(p1.x - chev_z, p1.y), true);
    draw_text_mid(dl, ctx, FontRole::Sans, 13, p0.x + pad_l, p0.y + h * 0.5f,
                  disabled ? t.text_disabled : (text_dropdown ? lerp_rgba(t.text_secondary, t.text_primary, ht) : t.text_primary), items[current_idx]);
    dl->PopClipRect();
    draw_chevron_down(dl, ctx.snap(ImVec2(p1.x - chev_z * 0.5f, p0.y + h * 0.5f)), ctx.px(12.0f), to_imu32(disabled ? t.text_disabled : t.text_secondary));
    if (hov && !pop && !clicked && tooltip && tooltip[0]) studio_tooltip(ctx, tooltip);

    bool changed = false;
    const float disp_h = ImGui::GetIO().DisplaySize.y, pop_h = ctx.px(std::min(static_cast<float>(item_count) * 24.0f + 12.0f, 280.0f));
    const float below = disp_h - p1.y - ctx.px(3.0f), above = p0.y - ctx.px(3.0f);
    if (disp_h > 0.0f && pop_h > below && above > below) ImGui::SetNextWindowPos(ImVec2(p0.x, above), ImGuiCond_Always, ImVec2(0, 1));
    else ImGui::SetNextWindowPos(ImVec2(p0.x, p1.y + ctx.px(3.0f)));
    if (ScopedPopup sp(ctx, "##ComboPop", ImVec2(6.0f, 6.0f), 10.0f, w / ctx.dpi_scale, std::max(w / ctx.dpi_scale, 240.0f), 280.0f); sp) {
        ScopedFont f(ctx, FontRole::Sans, 13);
        for (int i = 0; i < item_count; ++i) {
            const bool sel = (i == current_idx);
            ImGui::PushID(i);
            if (sel) { ImGui::PushStyleColor(ImGuiCol_Header, to_imvec4(composite_over(t.selected, t.raised))); ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(t.text_primary)); }
            if (ImGui::Selectable(items[i] ? items[i] : "", sel, 0, ImVec2(0.0f, ctx.px(24.0f)))) { current_idx = i; changed = true; }
            if (sel) { ImGui::PopStyleColor(2); ImGui::SetItemDefaultFocus(); }
            ImGui::PopID();
        }
    }
    ImGui::PopID();
    return changed;
}

bool studio_toggle(StudioUiContext& ctx, const char* id_str, const char* label, bool& value, const char* tooltip, bool accent_emerald) {
    const ThemeTokens& t = *ctx.theme;
    const float tw = ctx.px(36.0f), th = ctx.px(20.0f), h = ctx.px(30.0f);
    const ImVec2 lsz = (label && label[0]) ? text_size(ctx, FontRole::Sans, 13, label) : ImVec2(0, 0);
    const float gap = lsz.x > 0.0f ? ctx.px(8.0f) : 0.0f;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool toggled = ImGui::InvisibleButton(id_str, ImVec2(tw + gap + lsz.x, h), ImGuiButtonFlags_EnableNav);
    if (toggled) value = !value;
    const bool hov = ImGui::IsItemHovered(), foc = show_keyboard_focus_ring();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float at = ctx.animate_id(ImGui::GetID(id_str), value, 0.14f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 tp0 = ctx.snap(ImVec2(p0.x, p0.y + (h - th) * 0.5f)), tp1 = ctx.snap(ImVec2(tp0.x + tw, tp0.y + th));
    const ColorRgba off = composite_over(t.pressed.with_alpha(std::min(1.0f, t.pressed.a * (hov ? 1.8f : 1.4f))), t.chrome);
    crisp_frame(dl, ctx, tp0, tp1, to_imu32(lerp_rgba(off, accent_emerald ? t.live : t.text_secondary, at)), 0u, th * 0.5f);
    if (foc) draw_focus_ring(ctx, dl, tp0, tp1, th * 0.5f);
    const float tr = th * 0.36f; const ImVec2 tc(tp0.x + th * 0.5f + (tw - th) * at, tp0.y + th * 0.5f);
    dl->AddCircleFilled(ImVec2(tc.x, tc.y + ctx.px(0.9f)), tr + ctx.px(0.45f), IM_COL32(0, 0, 0, t.is_dark ? 78 : 44), 16);
    dl->AddCircleFilled(tc, tr, to_imu32(lerp_rgba(t.text_secondary, {1, 1, 1, 1}, at)), 16);
    if (lsz.x > 0.0f) draw_text_mid(dl, ctx, FontRole::Sans, 13, tp1.x + gap, p0.y + h * 0.5f, value ? t.text_primary : t.text_secondary, label);
    if (hov && tooltip && tooltip[0]) studio_tooltip(ctx, tooltip);
    return toggled;
}

bool studio_slider(StudioUiContext& ctx, const char* id, const char* label, float& value, float lo, float hi, const char* fmt, float width) {
    const ThemeTokens& t = *ctx.theme;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float h = ctx.px(28.0f), lw = ctx.px(72.0f), vw = ctx.px(64.0f), tx0 = p0.x + lw, tw = std::max(ctx.px(40.0f), width - lw - vw);
    for (const ImGuiCol c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Border, ImGuiCol_NavCursor})
        ImGui::PushStyleColor(c, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, std::max(0.0f, (h - ImGui::GetFontSize()) * 0.5f)));
    ImGui::SetCursorScreenPos(ImVec2(tx0, p0.y)); ImGui::SetNextItemWidth(tw);
    const bool changed = ImGui::SliderFloat(id, &value, lo, hi, "", ImGuiSliderFlags_NoInput);
    ImGui::PopStyleVar(); ImGui::PopStyleColor(7);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive(), foc = show_keyboard_focus_ring();
    const float ins = 2.0f + ImGui::GetStyle().GrabMinSize * 0.5f, frac = hi > lo ? std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;
    const float cy = ctx.snap(p0.y + h * 0.5f), x0 = tx0 + ins, x1 = tx0 + tw - ins, kx = x0 + (x1 - x0) * frac;
    const float zero = (lo < 0.0f && hi > 0.0f) ? x0 + (x1 - x0) * (-lo / (hi - lo)) : x0, half = ctx.px(2.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(x0, cy - half), ImVec2(x1, cy + half), to_imu32(t.border_control), half);
    dl->AddRectFilled(ImVec2(std::min(zero, kx), cy - half), ImVec2(std::max(zero, kx), cy + half), to_imu32(t.accent), half);
    dl->AddCircleFilled(ImVec2(kx, cy), ctx.px(hot ? 8.0f : 7.0f), to_imu32(t.text_primary), 24);
    if (foc) draw_focus_ring(ctx, dl, ImVec2(tx0, p0.y), ImVec2(tx0 + tw, p0.y + h), ctx.px(6.0f));
    draw_text_mid(dl, ctx, FontRole::Sans, 13, p0.x, cy, t.text_secondary, label);
    char buf[32]; std::snprintf(buf, sizeof(buf), fmt, static_cast<double>(value));
    draw_text_mid(dl, ctx, FontRole::Sans, 13, p0.x + width - text_size(ctx, FontRole::Sans, 13, buf).x, cy, t.text_primary, buf);
    ImGui::SetCursorScreenPos(p0); ImGui::Dummy(ImVec2(width, h));
    return changed;
}

void section_label(StudioUiContext& ctx, const char* title, bool top_space) {
    if (top_space) ImGui::Dummy(ImVec2(0.0f, ctx.px(8.0f)));
    ImGui::Dummy(draw_text(ImGui::GetWindowDrawList(), ctx, FontRole::Semi, 14, ImGui::GetCursorScreenPos(), ctx.theme->text_primary, title));
}

void pin_badge(StudioUiContext& ctx, const char* text, float fixed_w_px) {
    const float h = ctx.px(18.0f), w = (fixed_w_px > 1.0f) ? fixed_w_px : (text_size(ctx, FontRole::Mono, 11, text).x + ctx.px(10.0f));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    draw_text_center(ImGui::GetWindowDrawList(), ctx, FontRole::Mono, 11, ImVec2(p0.x + w * 0.5f, p0.y + h * 0.5f), ctx.theme->text_muted, text);
}

bool vertical_slide_switch(StudioUiContext& ctx, const char* id_str, bool on, float col_w_px, const char* tooltip, float track_w_l, float track_h_l) {
    const ThemeTokens& t = *ctx.theme;
    const float sw = ctx.px_snap(track_w_l), sh = ctx.px_snap(track_h_l), hit_w = std::max(sw + ctx.px(6.0f), col_w_px);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id_str, ImVec2(hit_w, sh), ImGuiButtonFlags_EnableNav);
    const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive(), foc = show_keyboard_focus_ring();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float at = ctx.animate_id(ImGui::GetID(id_str), on, 0.12f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 tp0 = ctx.snap(ImVec2(p0.x + (hit_w - sw) * 0.5f, p0.y)), tp1(tp0.x + sw, tp0.y + sh);
    const float slot_r = ctx.px(4.0f), ins = ctx.px_snap(1.0f), act = sw - ins * 2.0f, act_r = ctx.px(3.0f);
    ColorRgba slot = lerp_rgba(t.switch_recess, lerp_rgba(t.live, t.switch_recess, t.is_dark ? 0.35f : 0.15f), at);
    if (hov || held) slot = composite_over(t.hover.with_alpha(t.hover.a * (held ? 1.6f : 1.0f)), slot);
    crisp_frame(dl, ctx, tp0, tp1, to_imu32(slot), 0u, slot_r);
    top_bevel(dl, ctx, tp0, tp1, IM_COL32(0, 0, 0, t.is_dark ? 120 : 70), slot_r, 0.0f);
    if (foc) draw_focus_ring(ctx, dl, tp0, tp1, slot_r);

    const float ay = ctx.snap((tp1.y - ins - act) + ((tp0.y + ins) - (tp1.y - ins - act)) * at);
    const ImVec2 a0(tp0.x + ins, ay), a1(a0.x + act, ay + act);
    const ColorRgba ac = hov ? lerp_rgba(t.switch_actuator, t.is_dark ? t.text_primary : t.raised, 0.18f) : t.switch_actuator;
    dl->AddRectFilled(ImVec2(a0.x, a0.y + ctx.hairline()), ImVec2(a1.x, a1.y + ctx.hairline()), IM_COL32(0, 0, 0, t.is_dark ? 200 : 110), act_r);
    crisp_frame(dl, ctx, a0, a1, to_imu32(ac), 0u, act_r);
    top_bevel(dl, ctx, a0, a1, to_imu32(ColorRgba(1, 1, 1, t.is_dark ? 0.35f : 0.95f)), act_r, 0.0f);
    const float rh = std::max(ctx.hairline() * 2.0f, ctx.px_snap(2.0f)), ry = ctx.snap(a0.y + (act - rh) * 0.5f);
    dl->AddRectFilled(ImVec2(a0.x + ctx.px(2.0f), ry), ImVec2(a1.x - ctx.px(2.0f), ry + rh), to_imu32(t.switch_marker));
    if (act >= ctx.px(10.0f)) {
        const float gh = std::max(ctx.hairline(), 1.0f), gap = ctx.px_snap(3.0f);
        for (float gy : {ry - gap, ry + rh + gap - gh}) {
            if (const float y = ctx.snap(gy); y > a0.y + ctx.px(1.5f) && y + gh < a1.y - ctx.px(1.5f))
                dl->AddRectFilled(ImVec2(a0.x + ctx.px(3.0f), y), ImVec2(a1.x - ctx.px(3.0f), y + gh), to_imu32(t.switch_marker, t.is_dark ? 0.55f : 0.60f));
        }
    }
    if (hov && tooltip && tooltip[0]) studio_tooltip(ctx, tooltip);
    return clicked;
}

void led_lamp(StudioUiContext& ctx, const char* label, bool on, bool is_x, bool is_z, bool fault, float col_w_px, const char* tooltip, float pwm_duty) {
    const ThemeTokens& t = *ctx.theme;
    const float cw = (col_w_px > 1.0f) ? col_w_px : ctx.px(36.0f), lr = ctx.px(8.0f), h = ctx.px(38.0f), rw = ctx.stroke(ctx.px(1.5f));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(cw, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c = ctx.snap(ImVec2(p0.x + cw * 0.5f, p0.y + ctx.px(10.0f)));
    const float duty = (pwm_duty >= 0.0f) ? std::clamp(pwm_duty, 0.0f, 1.0f) : (on ? 1.0f : 0.0f);
    ColorRgba col = t.led_off_fill; float glow = 0.0f;
    if (is_x) { col = t.accent_primary; glow = 1.0f; }
    else if (is_z) { col = ColorRgba::from_hex_string("#4EA8FF"); glow = 1.0f; }
    else if (duty > 0.01f) { col = lerp_rgba(t.led_off_fill, t.accent_live, std::pow(duty, 0.65f)); glow = duty; }
    if (glow > 0.0f) {
        dl->AddCircleFilled(c, lr + ctx.px(3.5f), to_imu32(col, (t.is_dark ? 0.25f : 0.20f) * glow), 24);
        dl->AddCircleFilled(c, lr, to_imu32(col), 24);
        if (glow < 0.35f) dl->AddCircle(c, lr - rw * 0.5f, to_imu32(t.hairline, 1.0f - glow * 2.0f), 24, rw);
        dl->AddCircleFilled(ImVec2(c.x - lr * 0.30f, c.y - lr * 0.30f), lr * 0.26f, to_imu32(ColorRgba(1, 1, 1, 0.62f * glow)), 12);
    } else {
        dl->AddCircleFilled(c, lr, to_imu32(t.led_off_fill), 24);
        dl->AddCircle(c, lr - rw * 0.5f, to_imu32(t.is_dark ? ColorRgba(1, 1, 1, 0.06f) : ColorRgba(0, 0, 0, 0.10f)), 24, rw);
    }
    if (fault) dl->AddCircle(c, lr + ctx.px(2.5f), to_imu32(t.accent_danger), 24, rw);
    const ImVec2 ts = text_size(ctx, FontRole::Mono, 12, label);
    draw_text(dl, ctx, FontRole::Mono, 12, ImVec2(p0.x + (cw - ts.x) * 0.5f, p0.y + ctx.px(22.0f)), glow > 0.0f ? t.text_primary : t.text_secondary, label);
    if (hov && tooltip && tooltip[0]) studio_tooltip(ctx, tooltip);
}

} // namespace vzlab::bench::d3d::ui
