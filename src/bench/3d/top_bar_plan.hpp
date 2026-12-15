#pragma once

// Pure, SDL/ImGui-free layout plan for the Studio top command bar.
//
// Tier 0 controls (logo, Run/Pause, Step, Reset, Sim Clock, Bench|Scope|Video switcher,
// Help "?" and the "•••" overflow) are ALWAYS planned. Everything else degrades in a fixed,
// deterministic order (keycaps -> wordmark -> labels -> overflow menu) so the bar never
// silently drops a primary control and never reflows between Demo and Live sessions. Spare
// room in the Compact tier is spent on pacing, the Inspector label and the status text.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vzlab::bench::d3d {

enum class TopBarTier : uint8_t {
    Ultra = 0,   // < 960 pt effective width
    Compact = 1, // 960 .. 1159 pt
    Medium = 2,  // 1160 .. 1359 pt
    Full = 3,    // >= 1360 pt
};

// Nominal control widths in logical points at ui_scale 1.0 (Inter / JetBrains Mono).
// The app overrides these with measured widths each frame so the plan is exact; the
// defaults are calibrated to the bundled fonts so headless tests model the real bar.
struct TopBarMetrics {
    float edge_pad{14.0f};
    float zone_gap{16.0f};
    float item_gap{10.0f};
    float tight_gap{6.0f};
    float logo{22.0f};
    float wordmark{110.0f};
    float status_full{112.0f};
    float status_compact{64.0f};
    float run{90.0f};
    float run_keycap_extra{46.0f};
    float icon_btn{34.0f};
    float step_keycap_extra{26.0f};
    float reset_keycap_extra{52.0f};
    float clock_dual{184.0f};
    float clock_single{124.0f};
    float search_field{210.0f};
    float search_icon{32.0f};
    float pacing{120.0f};
    float workspace_full{178.0f};
    float workspace_compact{154.0f};
    float inspector_label{106.0f};
    float inspector_icon{32.0f};
    float small_btn{32.0f};
};

struct TopBarPlan {
    TopBarTier tier{TopBarTier::Full};
    float effective_w{0.0f};

    // ---- Tier 0: never dropped ----
    bool show_logo{true};
    bool show_run_pause{true};
    bool show_step{true};
    bool show_reset{true};
    bool show_clock{true};
    bool show_workspace_switcher{true};
    bool show_help{true};
    bool show_overflow{true};

    // ---- Optional / compactable ----
    bool show_wordmark{false};
    bool show_status_chip{false};
    bool status_compact{false};
    bool inline_keycaps{false};
    bool search_field{false};      // full "Search commands… Ctrl K" field
    bool show_search_button{true}; // compact magnifier button (when !search_field)
    bool pacing_inline{false};     // [1x RT | Turbo] in the bar; otherwise inside •••
    bool clock_dual_unit{false};   // "64.000 µs · 6,400 cyc"
    bool workspace_full_labels{true};
    bool show_inspector{true};
    bool inspector_label{false};
    bool show_theme_button{true};
    bool overflow_badge{false};    // amber dot on ••• when non-default pacing hides inside it

    // Planned widths (logical points at ui_scale 1.0).
    float left_w{0.0f};
    float center_w{0.0f};
    float right_w{0.0f};
    float est_total_w{0.0f};
    bool fits{true}; // false only below top_bar_min_width(): the caller must not overlap zones
};

namespace detail_topbar {

inline void measure(TopBarPlan& p, const TopBarMetrics& m) noexcept {
    float left = m.edge_pad + m.logo;
    if (p.show_wordmark) {
        left += m.item_gap + m.wordmark;
    }
    if (p.show_status_chip) {
        left += 12.0f + (p.status_compact ? m.status_compact : m.status_full);
    }

    float center = m.run + (p.inline_keycaps ? m.run_keycap_extra : 0.0f);
    center += m.tight_gap + m.icon_btn + (p.inline_keycaps ? m.step_keycap_extra : 0.0f);
    center += m.tight_gap + m.icon_btn + (p.inline_keycaps ? m.reset_keycap_extra : 0.0f);
    center += m.item_gap + (p.clock_dual_unit ? m.clock_dual : m.clock_single);

    float right = m.edge_pad;
    auto add = [&](float w, float gap) noexcept { right += w + gap; };
    if (p.search_field) {
        add(m.search_field, m.item_gap);
    } else if (p.show_search_button) {
        add(m.search_icon, m.item_gap);
    }
    if (p.pacing_inline) {
        add(m.pacing, m.item_gap);
    }
    add(p.workspace_full_labels ? m.workspace_full : m.workspace_compact, m.item_gap);
    if (p.show_inspector) {
        add(p.inspector_label ? m.inspector_label : m.inspector_icon, m.item_gap);
    }
    add(m.small_btn, m.tight_gap); // ?
    if (p.show_theme_button) {
        add(m.small_btn, m.tight_gap);
    }
    right += m.small_btn; // •••

    p.left_w = left;
    p.center_w = center;
    p.right_w = right;
    p.est_total_w = left + m.zone_gap + center + m.zone_gap + right;
}

} // namespace detail_topbar

// Narrowest effective width (logical points) at which every Tier 0 control fits without
// overlap: the fully degraded plan. The app keeps the window at least this wide (x ui_scale).
inline float top_bar_min_width(const TopBarMetrics& m = TopBarMetrics{}) noexcept {
    TopBarPlan p{};
    p.show_wordmark = false;
    p.show_status_chip = false;
    p.inline_keycaps = false;
    p.search_field = false;
    p.show_search_button = false;
    p.pacing_inline = false;
    p.clock_dual_unit = false;
    p.workspace_full_labels = false;
    p.show_inspector = false;
    p.show_theme_button = false;
    detail_topbar::measure(p, m);
    return p.est_total_w;
}

inline TopBarPlan plan_top_bar(
    float logical_w,
    float ui_scale,
    bool has_pacing,
    bool pacing_non_default = false,
    const TopBarMetrics& m = TopBarMetrics{}) noexcept {
    const float scale = (std::isfinite(ui_scale) && ui_scale > 0.25f) ? ui_scale : 1.0f;
    const float w = (std::isfinite(logical_w) && logical_w > 0.0f) ? logical_w : 0.0f;
    const float eff = w / scale;

    TopBarPlan p{};
    p.effective_w = eff;
    if (eff >= 1360.0f) {
        p.tier = TopBarTier::Full;
    } else if (eff >= 1160.0f) {
        p.tier = TopBarTier::Medium;
    } else if (eff >= 960.0f) {
        p.tier = TopBarTier::Compact;
    } else {
        p.tier = TopBarTier::Ultra;
    }

    const bool full = (p.tier == TopBarTier::Full);
    const bool medium_up = (p.tier >= TopBarTier::Medium);
    p.show_wordmark = full;
    p.show_status_chip = (p.tier != TopBarTier::Ultra);
    p.status_compact = !medium_up;
    p.inline_keycaps = full;
    p.search_field = false;
    p.show_search_button = true;
    p.pacing_inline = medium_up;
    p.clock_dual_unit = (p.tier != TopBarTier::Ultra);
    p.workspace_full_labels = medium_up;
    p.show_inspector = true;
    p.inspector_label = medium_up;
    p.show_theme_button = (p.tier != TopBarTier::Ultra);

    detail_topbar::measure(p, m);

    // Deterministic degrade ladder; Tier 0 is never touched.
    auto fits = [&]() noexcept { return p.est_total_w <= eff + 0.01f; };
    auto step = [&](bool& flag, bool value) noexcept {
        if (!fits() && flag != value) {
            flag = value;
            detail_topbar::measure(p, m);
        }
    };
    step(p.inline_keycaps, false);
    step(p.show_wordmark, false);
    step(p.status_compact, true);
    step(p.inspector_label, false);
    step(p.pacing_inline, false);
    step(p.clock_dual_unit, false);
    step(p.show_status_chip, false);
    step(p.show_theme_button, false);
    step(p.workspace_full_labels, false);
    step(p.show_search_button, false);
    step(p.show_inspector, false);

    // Upgrades (Compact tier): surface the pacing control, the Inspector label and the full
    // status chip when they fit with comfortable room, in that order. Independent of
    // has_pacing so Demo and Live sessions share one layout.
    constexpr float kUpgradeSlack = 24.0f;
    auto upgrade = [&](bool& flag, bool value) noexcept {
        if (flag == value) {
            return;
        }
        const bool before = flag;
        flag = value;
        detail_topbar::measure(p, m);
        if (p.est_total_w + kUpgradeSlack > eff) {
            flag = before;
            detail_topbar::measure(p, m);
        }
    };
    if (p.tier == TopBarTier::Compact) {
        upgrade(p.pacing_inline, true);
        upgrade(p.inspector_label, true);
        upgrade(p.status_compact, false);
    }

    // Upgrade: the full search field only when there is comfortable room left over.
    if (full && !p.search_field && p.show_search_button) {
        p.search_field = true;
        detail_topbar::measure(p, m);
        if (p.est_total_w + 48.0f > eff) {
            p.search_field = false;
            detail_topbar::measure(p, m);
        }
    }

    p.overflow_badge = !p.pacing_inline && has_pacing && pacing_non_default;
    p.fits = fits();
    return p;
}

} // namespace vzlab::bench::d3d
