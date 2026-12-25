#include "bench/3d/workbench_layout.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace vzlab::bench::d3d {
namespace {

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) != std::tolower(static_cast<unsigned char>(needle[j]))) {
                ok = false; break;
            }
        }
        if (ok) return true;
    }
    return false;
}

} // namespace

QualityTier select_tier(std::string_view gl_renderer, bool force_software) noexcept {
    if (force_software) return QualityTier::Software;
    for (std::string_view tok : {"llvmpipe", "softpipe", "swrast", "swiftshader"}) {
        if (contains_icase(gl_renderer, tok)) return QualityTier::Software;
    }
    return QualityTier::Gpu;
}

std::optional<WorkspaceMode> parse_workspace_mode(std::string_view s) noexcept {
    for (WorkspaceMode m : {WorkspaceMode::Bench, WorkspaceMode::Scope, WorkspaceMode::Video}) {
        const auto name = workspace_mode_name(m);
        if (s.size() == name.size() && contains_icase(s, name)) return m;
    }
    return std::nullopt;
}

WorkbenchRects compute_workbench_rects(const WorkbenchLayoutState& st, float win_w, float win_h, float dpi_scale) noexcept {
    const float sc = std::clamp(std::isfinite(dpi_scale) ? dpi_scale : 1.0f, 0.75f, 3.0f);
    const float min_vp_w = 320.f * sc, min_vp_h = 220.f * sc, split_px = 5.f * sc;
    const float min_drw_w = 300.f * sc, min_pdrw_w = 260.f * sc, min_drw_h = 100.f * sc;
    const float min_top_h = 24.f * sc, min_side_w = 240.f * sc, min_deck_h = 48.f * sc;
    const float sw = std::isfinite(win_w) ? std::max(0.0f, win_w) : 0.0f;
    const float sh = std::isfinite(win_h) ? std::max(0.0f, win_h) : 0.0f;
    const float lw = sw / sc;
    const bool prop = lw < kProportionalBreakpointPt - 0.5f;

    const float des_top = st.top_bar_px * sc;
    const float top_h = (sh >= min_vp_h + min_top_h) ? std::clamp(des_top, min_top_h, sh - min_vp_h) : std::min(des_top, sh * 0.15f);
    const float avail_h = std::max(0.0f, sh - top_h);

    float rw = 0.0f, rsw = 0.0f;
    if (st.right_open) {
        const float md = prop ? min_pdrw_w : min_drw_w;
        float des = (std::isfinite(st.right_px) ? st.right_px : 360.f) * sc;
        if (prop) des = std::min(des, kRightDrawerMaxFrac * sw);
        const float max_r = std::max(0.0f, sw - min_vp_w - split_px);
        if (max_r >= md) { rw = std::clamp(des, md, max_r); rsw = split_px; }
    }

    float side_w = 0.0f;
    if (st.mode == WorkspaceMode::Video && !st.vga_popped_out) {
        const float fit = std::min(1.0f, lw / kProportionalBreakpointPt);
        const float des = std::max(0.0f, std::isfinite(st.side_stage_px) ? st.side_stage_px : 560.f) * sc * fit;
        const float min_sw = std::max(min_vp_w, kVideoMinSafeFrac * sw);
        float room = sw - rw - rsw - min_sw;
        if (room < min_side_w && rw > 0.0f) { rw = 0.0f; rsw = 0.0f; room = sw - min_sw; }
        if (room >= min_side_w) side_w = std::clamp(des, min_side_w, room);
    }

    const float lcol_w = std::max(0.0f, sw - side_w - rw - rsw);
    float deck_h = 0.0f;
    if (st.deck_open) {
        const float max_d = std::max(0.0f, avail_h - min_vp_h);
        if (max_d >= min_deck_h) {
            float pref = std::isfinite(st.deck_px) ? st.deck_px : 144.f;
            if (lw < kDeckCompactBreakpointPt - 0.5f) pref = std::min(pref, kDeckCompactPx);
            deck_h = std::clamp(pref * sc, min_deck_h, max_d);
        }
    }

    float bh = 0.0f, bsh = 0.0f;
    if (st.bottom_open) {
        const float max_b = std::max(0.0f, avail_h - deck_h - min_vp_h - split_px);
        if (max_b >= 60.f * sc) {
            const float hi = std::min(max_b, std::max(kBottomDrawerMaxFrac * avail_h, std::min(min_drw_h, max_b)));
            const float lo = std::min(min_drw_h, hi);
            bh = std::clamp((std::isfinite(st.bottom_px) ? st.bottom_px : 470.f) * sc, lo, hi);
            bsh = split_px;
        }
    }

    const float vp_h = std::max(0.0f, avail_h - deck_h - bh - bsh);
    const float col_w = (rw > 0.0f && side_w <= 0.0f) ? (lcol_w + rsw) : lcol_w;
    WorkbenchRects r{};
    r.top_bar = {0.0f, 0.0f, sw, top_h};
    r.safe_viewport = {0.0f, top_h, lcol_w, vp_h};
    r.viewport = st.full_bleed ? Rect{0.0f, 0.0f, sw, sh} : r.safe_viewport;
    if (deck_h > 0.0f) r.deck = {0.0f, top_h + vp_h, col_w, deck_h};
    if (bh > 0.0f) { r.bottom_splitter = {0.0f, top_h + vp_h + deck_h, col_w, bsh}; r.bottom_drawer = {0.0f, top_h + vp_h + deck_h + bsh, col_w, bh}; }
    if (side_w > 0.0f) r.side_stage = {lcol_w, top_h, side_w, avail_h};
    if (rw > 0.0f) { r.right_splitter = {lcol_w + side_w, top_h, rsw, avail_h}; r.right_drawer = {lcol_w + side_w + rsw, top_h, rw, avail_h}; }
    return r;
}

} // namespace vzlab::bench::d3d
