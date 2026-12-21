#pragma once

// Pure, SDL/ImGui-free layout plan for the 48 pt Studio top bar (Design System v2).
//
//   ├pad┤Z├gap┤ Bench  Scope  Video ├─ flex ─┤▶ Run│⏭│↺├gap┤64.000 µs  6,400 cyc  Turbo ▾├─ flex ─┤🗀 counter├gap┤Demo · Paused ●├gap┤⌕ ▤ ☀ ⋯├pad┤
//
// Tier 0 controls -- the Z mark, the Bench|Scope|Video nav tabs, Run/Pause, Step, Reset, the sim
// clock, the Open Project button (icon at least), the Inspector toggle, the 1-click Theme toggle and the ••• overflow -- are ALWAYS planned.
// Everything else degrades in one fixed, deterministic order:
//
//   1. search field -> search icon        4. cycle count -> clock tooltip
//   2. wordmark                           5. speed text  -> speed glyph
//   3. project name -> folder icon         6. state word -> source label + dot ("Demo ●")
//   7. Run label -> icon (always below 960 pt; earlier only if nothing else fits)
//   8. compact nav-tab padding            9. search icon (Ctrl+K and ••• still reach the palette)
//  10. source label -> status dot (only when nothing else fits)
//
// The session source ("Demo", "PL", "ARM", "Offline") is persistent: it survives every comfort
// step and yields only at step 10. Steps 1-6 run until the bar keeps a comfortable share of free
// whitespace (kTopBarComfortFrac), steps 7-10 only when the bar would otherwise not fit. The plan never depends on the session kind,
// so Demo and Live sessions share one layout (the app measures the widest status / speed strings
// of every session into the metrics).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace vzlab::bench::d3d {

enum class TopBarTier : uint8_t {
    Ultra = 0,   // < 960 pt effective width
    Compact = 1, // 960 .. 1159 pt
    Medium = 2,  // 1160 .. 1359 pt
    Full = 3,    // 1360 .. 1919 pt
    Wide = 4,    // >= 1920 pt
};

inline constexpr float kTopBarHeightPt = 48.0f;
inline constexpr float kTopBarWideBreakpointPt = 1920.0f;
inline constexpr float kTopBarRunIconBreakpointPt = 960.0f;
// Optional slots yield until at least this share of the width is free whitespace.
inline constexpr float kTopBarComfortFrac = 0.20f;

// Nominal slot widths in logical points at ui_scale 1.0. The app overrides them with measured
// widths each frame so the plan is exact; the defaults follow the v2 slot budget.
struct TopBarMetrics {
    float edge_pad{16.0f};
    float edge_pad_wide{20.0f};
    float zone_gap{20.0f};      // minimum flex whitespace between the three zones
    float mark{20.0f};
    float mark_gap{20.0f};      // mark (or wordmark) -> nav tabs
    float wordmark{104.0f};
    float wordmark_gap{12.0f};
    float tabs{168.0f};
    float tabs_compact{132.0f};
    float run{76.0f};
    float transport_btn{32.0f}; // Step / Reset / icon-only Run
    float transport_gap{4.0f};
    float readout_gap{20.0f};   // transport -> clock
    float clock{84.0f};
    float cycles{64.0f};
    float speed{70.0f};         // "Turbo ▾" text dropdown
    float speed_glyph{28.0f};   // bolt / clock glyph + chevron
    float readout_inner_gap{12.0f};
    float status_short{132.0f}; // "Demo · Paused ●"
    float status_source{56.0f}; // "Demo ●" / "Offline ●"
    float status_dot{12.0f};
    float project{140.0f};      // "🗀 Open project" / "🗀 counter" (the icon alone is icon_btn)
    float project_gap{12.0f};   // project button -> status
    float status_gap{16.0f};    // status -> icon cluster
    float icon_btn{32.0f};      // search / Inspector / Theme / •••
    float icon_gap{4.0f};
    float search_field{220.0f}; // "⌕ Search commands  Ctrl K"
};

struct TopBarPlan {
    TopBarTier tier{TopBarTier::Full};
    float effective_w{0.0f};
    float edge_pad{16.0f};

    // ---- Tier 0: never dropped ----
    bool show_mark{true};
    bool show_tabs{true};
    bool show_run_pause{true};
    bool show_step{true};
    bool show_reset{true};
    bool show_clock{true};
    bool show_inspector{true};
    bool show_theme{true};
    bool show_overflow{true};

    // ---- Degradable (ladder order) ----
    bool search_field{false};     // 1. 220 pt tonal field (else the icon)
    bool show_wordmark{false};    // 2.
    bool show_design_name{true};  // 3. project button label (else the folder icon)
    bool show_cycles{true};       // 4.
    bool speed_text{true};        // 5. "Turbo ▾" (else glyph + chevron)
    bool status_text{true};       // 6. "Demo · Paused" (else the source label + dot)
    bool run_label{true};         // 7. "▶ Run" (else icon only)
    bool tabs_full{true};         // 8.
    bool show_search{true};       // 9.
    bool show_source{true};       // 10. persistent source label (else the semantic dot only)

    // Planned widths (logical points at ui_scale 1.0); the zone gaps are excluded from the three
    // zone widths and included in est_total_w.
    float left_w{0.0f};
    float center_w{0.0f};
    float right_w{0.0f};
    float est_total_w{0.0f};
    float free_w{0.0f}; // effective_w - (left_w + center_w + right_w)
    bool fits{true};    // false only below top_bar_min_width(): the caller must not overlap zones
};

namespace detail_topbar {

inline float status_width(const TopBarPlan& p, const TopBarMetrics& m) noexcept {
    if (!p.status_text) {
        return p.show_source ? m.status_source : m.status_dot;
    }
    return m.status_short;
}

inline void measure(TopBarPlan& p, const TopBarMetrics& m) noexcept {
    float left = p.edge_pad + m.mark;
    if (p.show_wordmark) {
        left += m.wordmark_gap + m.wordmark;
    }
    left += m.mark_gap + (p.tabs_full ? m.tabs : m.tabs_compact);

    float center = (p.run_label ? m.run : m.transport_btn);
    center += 2.0f * (m.transport_gap + m.transport_btn);
    center += m.readout_gap + m.clock;
    if (p.show_cycles) {
        center += m.readout_inner_gap + m.cycles;
    }
    center += m.readout_inner_gap + (p.speed_text ? m.speed : m.speed_glyph);

    float right = (p.show_design_name ? m.project : m.icon_btn) + m.project_gap;
    right += status_width(p, m) + m.status_gap;
    if (p.show_search) {
        right += (p.search_field ? m.search_field : m.icon_btn) + m.icon_gap;
    }
    right += 3.0f * m.icon_btn + 2.0f * m.icon_gap; // Inspector, Theme, •••
    right += p.edge_pad;

    p.left_w = left;
    p.center_w = center;
    p.right_w = right;
    p.est_total_w = left + m.zone_gap + center + m.zone_gap + right;
    p.free_w = p.effective_w - (left + center + right);
}

inline TopBarPlan fully_degraded(float eff, const TopBarMetrics& m) noexcept {
    TopBarPlan p{};
    p.effective_w = eff;
    p.edge_pad = m.edge_pad;
    p.search_field = false;
    p.show_wordmark = false;
    p.show_design_name = false;
    p.show_cycles = false;
    p.speed_text = false;
    p.status_text = false;
    p.run_label = false;
    p.tabs_full = false;
    p.show_search = false;
    p.show_source = false;
    measure(p, m);
    return p;
}

} // namespace detail_topbar

// Narrowest effective width (logical points) at which every Tier 0 control fits without
// overlap: the fully degraded plan. The app keeps the window at least this wide (x ui_scale).
inline float top_bar_min_width(const TopBarMetrics& m = TopBarMetrics{}) noexcept {
    return detail_topbar::fully_degraded(0.0f, m).est_total_w;
}

inline TopBarTier top_bar_tier_for(float eff) noexcept {
    if (eff >= kTopBarWideBreakpointPt) {
        return TopBarTier::Wide;
    }
    if (eff >= 1360.0f) {
        return TopBarTier::Full;
    }
    if (eff >= 1160.0f) {
        return TopBarTier::Medium;
    }
    if (eff >= kTopBarRunIconBreakpointPt) {
        return TopBarTier::Compact;
    }
    return TopBarTier::Ultra;
}

inline TopBarPlan plan_top_bar(float logical_w, float ui_scale, const TopBarMetrics& m = TopBarMetrics{}) noexcept {
    const float scale = (std::isfinite(ui_scale) && ui_scale > 0.25f) ? ui_scale : 1.0f;
    const float w = (std::isfinite(logical_w) && logical_w > 0.0f) ? logical_w : 0.0f;
    const float eff = w / scale;

    TopBarPlan p{};
    p.effective_w = eff;
    p.tier = top_bar_tier_for(eff);
    const bool wide = (p.tier == TopBarTier::Wide);
    p.edge_pad = wide ? m.edge_pad_wide : m.edge_pad;
    p.search_field = wide;
    p.show_wordmark = wide;
    p.run_label = (eff >= kTopBarRunIconBreakpointPt);
    detail_topbar::measure(p, m);

    auto fits = [&]() noexcept { return p.est_total_w <= eff + 0.01f; };
    auto comfortable = [&]() noexcept { return p.est_total_w + kTopBarComfortFrac * eff <= eff + 0.01f; };
    auto step = [&](bool& flag, bool ok) noexcept {
        if (!ok && flag) {
            flag = false;
            detail_topbar::measure(p, m);
        }
    };
    // Steps 1-6: keep breathing room. Tier 0 is never touched.
    step(p.search_field, comfortable());
    step(p.show_wordmark, comfortable());
    step(p.show_design_name, comfortable());
    step(p.show_cycles, comfortable());
    step(p.speed_text, comfortable());
    step(p.status_text, comfortable());
    // Steps 7-10: only to avoid overlap.
    step(p.run_label, fits());
    step(p.tabs_full, fits());
    step(p.show_search, fits());
    step(p.show_source, fits());

    p.fits = fits();
    return p;
}

// ---- Persistent session source label ----

enum class SessionSource : uint8_t { Demo = 0, Pl, Arm, Offline };

inline constexpr std::string_view session_source_label(SessionSource src) noexcept {
    switch (src) {
    case SessionSource::Demo: return "Demo";
    case SessionSource::Pl: return "PL";
    case SessionSource::Arm: return "ARM";
    case SessionSource::Offline: return "Offline";
    }
    return "Offline";
}

// Status text for the right zone: "zed_demo · Demo · Paused", "PL · Running", "ARM · Paused",
// "Offline". The source is never omitted; Offline carries no separate state word. With
// `with_state == false` only the source remains ("Demo"), the dot then carries the state.
inline std::string top_bar_status_text(SessionSource src, std::string_view state, std::string_view design,
                                       bool show_design, bool with_state = true) {
    constexpr std::string_view kSep = " \xC2\xB7 ";
    std::string out;
    if (show_design && !design.empty() && src != SessionSource::Offline) {
        out.append(design);
        out.append(kSep);
    }
    out.append(session_source_label(src));
    if (with_state && src != SessionSource::Offline && !state.empty()) {
        out.append(kSep);
        out.append(state);
    }
    return out;
}

} // namespace vzlab::bench::d3d
