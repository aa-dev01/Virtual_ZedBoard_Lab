#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace vzlab::bench::d3d {

enum class TopBarTier : uint8_t { Ultra = 0, Compact = 1, Medium = 2, Full = 3, Wide = 4 };

inline constexpr float kTopBarHeightPt = 48.0f;
inline constexpr float kTopBarWideBreakpointPt = 1920.0f;
inline constexpr float kTopBarRunIconBreakpointPt = 960.0f;
inline constexpr float kTopBarComfortFrac = 0.20f;

struct TopBarMetrics {
    float edge_pad{16.0f}, edge_pad_wide{20.0f}, zone_gap{20.0f};
    float mark{20.0f}, mark_gap{20.0f}, wordmark{104.0f}, wordmark_gap{12.0f};
    float tabs{168.0f}, tabs_compact{132.0f};
    float run{76.0f}, transport_btn{32.0f}, transport_gap{4.0f};
    float readout_gap{20.0f}, clock{84.0f}, cycles{64.0f};
    float speed{70.0f}, speed_glyph{28.0f}, readout_inner_gap{12.0f};
    float status_short{132.0f}, status_source{56.0f}, status_dot{12.0f};
    float project{140.0f}, project_gap{12.0f}, status_gap{16.0f};
    float icon_btn{32.0f}, icon_gap{4.0f}, search_field{220.0f};
};

struct TopBarPlan {
    TopBarTier tier{TopBarTier::Full};
    float effective_w{0.0f}, edge_pad{16.0f};
    bool show_mark{true}, show_tabs{true}, show_run_pause{true}, show_step{true}, show_reset{true};
    bool show_clock{true}, show_inspector{true}, show_theme{true}, show_overflow{true};
    bool search_field{false}, show_wordmark{false}, show_design_name{true}, show_cycles{true};
    bool speed_text{true}, status_text{true}, run_label{true}, tabs_full{true}, show_search{true}, show_source{true};
    float left_w{0.0f}, center_w{0.0f}, right_w{0.0f}, est_total_w{0.0f}, free_w{0.0f};
    bool fits{true};
};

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

float top_bar_min_width(const TopBarMetrics& m = TopBarMetrics{}) noexcept;
TopBarTier top_bar_tier_for(float eff) noexcept;
TopBarPlan plan_top_bar(float logical_w, float ui_scale, const TopBarMetrics& m = TopBarMetrics{}) noexcept;
std::string top_bar_status_text(
    SessionSource src, std::string_view state, std::string_view design,
    bool show_design, bool with_state = true);

} // namespace vzlab::bench::d3d
