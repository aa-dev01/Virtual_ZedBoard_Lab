#pragma once

// First-run onboarding state (pure, SDL/ImGui-free so it is unit tested headlessly).
//
// The private state file ($XDG_STATE_HOME/vzlab/onboarding.state) is a tiny line-based record:
//
//   version=1
//   dismissed=0|1      Quick-Start strip dismissed
//   steps=0..7         Quick-Start steps done (bit mask)
//   orbited=0|1        the user has orbited the board at least once
//   part_clicked=0|1   the user has clicked a board part at least once
//
// The viewport's plain "Drag to orbit · Scroll to zoom · F1" hint shows on first run only and
// fades out permanently once the user has BOTH orbited and clicked a part. Unknown lines are
// ignored so older and newer builds can share the file.

#include <array>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>

namespace vzlab::bench::d3d {

struct OnboardingState {
    bool quick_start_dismissed{false};
    std::array<bool, 3> quick_start_done{};
    bool orbited{false};
    bool part_clicked{false};

    // The first-run viewport hint is permanently gone after the first orbit AND first part click.
    bool viewport_hint_dismissed() const noexcept { return orbited && part_clicked; }

    // Returns true when the call changed the state (the caller persists it).
    bool note_orbit() noexcept {
        if (orbited) {
            return false;
        }
        orbited = true;
        return true;
    }
    bool note_part_click() noexcept {
        if (part_clicked) {
            return false;
        }
        part_clicked = true;
        return true;
    }
};

inline OnboardingState parse_onboarding_state(std::string_view text) {
    OnboardingState s{};
    std::istringstream in{std::string(text)};
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line == "dismissed=1") {
            s.quick_start_dismissed = true;
        } else if (line.rfind("steps=", 0) == 0 && line.size() == 7u && line[6] >= '0' && line[6] <= '7') {
            const unsigned mask = static_cast<unsigned>(line[6] - '0');
            for (std::size_t i = 0u; i < s.quick_start_done.size(); ++i) {
                s.quick_start_done[i] = ((mask >> i) & 1u) != 0u;
            }
        } else if (line == "orbited=1") {
            s.orbited = true;
        } else if (line == "part_clicked=1") {
            s.part_clicked = true;
        }
    }
    return s;
}

inline std::string serialize_onboarding_state(const OnboardingState& s) {
    unsigned mask = 0u;
    for (std::size_t i = 0u; i < s.quick_start_done.size(); ++i) {
        mask |= (s.quick_start_done[i] ? 1u : 0u) << i;
    }
    std::string body = "version=1\n";
    body += s.quick_start_dismissed ? "dismissed=1\n" : "dismissed=0\n";
    body += "steps=" + std::to_string(mask) + "\n";
    body += s.orbited ? "orbited=1\n" : "orbited=0\n";
    body += s.part_clicked ? "part_clicked=1\n" : "part_clicked=0\n";
    return body;
}

} // namespace vzlab::bench::d3d
