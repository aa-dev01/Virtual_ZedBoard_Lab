#pragma once

#include <array>
#include <string>
#include <string_view>

namespace vzlab::bench::d3d {

struct OnboardingState {
    bool quick_start_dismissed{false};
    std::array<bool, 3> quick_start_done{};
    bool orbited{false};
    bool part_clicked{false};

    bool viewport_hint_dismissed() const noexcept { return orbited && part_clicked; }
    bool note_orbit() noexcept { if (orbited) return false; orbited = true; return true; }
    bool note_part_click() noexcept { if (part_clicked) return false; part_clicked = true; return true; }
};

OnboardingState parse_onboarding_state(std::string_view text);
std::string serialize_onboarding_state(const OnboardingState& s);

} // namespace vzlab::bench::d3d
