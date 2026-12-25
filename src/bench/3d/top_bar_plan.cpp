#include "bench/3d/top_bar_plan.hpp"

#include <cmath>

namespace vzlab::bench::d3d {
namespace {

void measure_bar(TopBarPlan& p, const TopBarMetrics& m) noexcept {
    float left = p.edge_pad + m.mark + (p.show_wordmark ? (m.wordmark_gap + m.wordmark) : 0.0f)
               + m.mark_gap + (p.tabs_full ? m.tabs : m.tabs_compact);
    float center = (p.run_label ? m.run : m.transport_btn) + 2.0f * (m.transport_gap + m.transport_btn)
                 + m.readout_gap + m.clock + (p.show_cycles ? (m.readout_inner_gap + m.cycles) : 0.0f)
                 + m.readout_inner_gap + (p.speed_text ? m.speed : m.speed_glyph);
    const float st_w = p.status_text ? m.status_short : (p.show_source ? m.status_source : m.status_dot);
    float right = (p.show_design_name ? m.project : m.icon_btn) + m.project_gap + st_w + m.status_gap
                + (p.show_search ? ((p.search_field ? m.search_field : m.icon_btn) + m.icon_gap) : 0.0f)
                + 3.0f * m.icon_btn + 2.0f * m.icon_gap + p.edge_pad;
    p.left_w = left; p.center_w = center; p.right_w = right;
    p.est_total_w = left + m.zone_gap + center + m.zone_gap + right;
    p.free_w = p.effective_w - (left + center + right);
}

} // namespace

float top_bar_min_width(const TopBarMetrics& m) noexcept {
    TopBarPlan p{};
    p.edge_pad = m.edge_pad;
    p.search_field = p.show_wordmark = p.show_design_name = p.show_cycles = false;
    p.speed_text = p.status_text = p.run_label = p.tabs_full = p.show_search = p.show_source = false;
    measure_bar(p, m);
    return p.est_total_w;
}

TopBarTier top_bar_tier_for(float eff) noexcept {
    if (eff >= kTopBarWideBreakpointPt) return TopBarTier::Wide;
    if (eff >= 1360.0f) return TopBarTier::Full;
    if (eff >= 1160.0f) return TopBarTier::Medium;
    if (eff >= kTopBarRunIconBreakpointPt) return TopBarTier::Compact;
    return TopBarTier::Ultra;
}

TopBarPlan plan_top_bar(float logical_w, float ui_scale, const TopBarMetrics& m) noexcept {
    const float scale = (std::isfinite(ui_scale) && ui_scale > 0.25f) ? ui_scale : 1.0f;
    const float eff = ((std::isfinite(logical_w) && logical_w > 0.0f) ? logical_w : 0.0f) / scale;
    TopBarPlan p{};
    p.effective_w = eff;
    p.tier = top_bar_tier_for(eff);
    const bool wide = (p.tier == TopBarTier::Wide);
    p.edge_pad = wide ? m.edge_pad_wide : m.edge_pad;
    p.search_field = wide; p.show_wordmark = wide; p.run_label = (eff >= kTopBarRunIconBreakpointPt);
    measure_bar(p, m);

    auto fits = [&]() noexcept { return p.est_total_w <= eff + 0.01f; };
    auto comf = [&]() noexcept { return p.est_total_w + kTopBarComfortFrac * eff <= eff + 0.01f; };
    auto step = [&](bool& flag, bool ok) noexcept { if (!ok && flag) { flag = false; measure_bar(p, m); } };
    step(p.search_field, comf()); step(p.show_wordmark, comf()); step(p.show_design_name, comf());
    step(p.show_cycles, comf());  step(p.speed_text, comf());    step(p.status_text, comf());
    step(p.run_label, fits());    step(p.tabs_full, fits());     step(p.show_search, fits());
    step(p.show_source, fits());
    p.fits = fits();
    return p;
}

std::string top_bar_status_text(
    SessionSource src, std::string_view state, std::string_view design, bool show_design, bool with_state) {
    constexpr std::string_view kSep = " \xC2\xB7 ";
    std::string out;
    if (show_design && !design.empty() && src != SessionSource::Offline) { out.append(design); out.append(kSep); }
    out.append(session_source_label(src));
    if (with_state && src != SessionSource::Offline && !state.empty()) { out.append(kSep); out.append(state); }
    return out;
}

} // namespace vzlab::bench::d3d
