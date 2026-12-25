#pragma once

#include "bench/3d/scene.hpp"

#include <algorithm>

namespace vzlab::bench::d3d {

class BoardBootSequence {
public:
    static constexpr float kDoneDelayS = 0.6f;
    void begin(bool instant) noexcept { elapsed_s_ = instant ? kDoneDelayS : 0.0f; }
    void step(float dt_s) noexcept {
        if (dt_s > 0.0f && elapsed_s_ < kDoneDelayS) elapsed_s_ = std::min(kDoneDelayS, elapsed_s_ + dt_s);
    }
    bool done_ready() const noexcept { return elapsed_s_ >= kDoneDelayS; }
    bool active() const noexcept { return !done_ready(); }
private:
    float elapsed_s_{kDoneDelayS};
};

inline bool vga_signal_visible(bool power_on, bool has_signal) noexcept { return power_on && has_signal; }
inline const char* board_power_status_label(bool power_on) noexcept { return power_on ? "Powered on" : "Powered off"; }
inline const char* board_power_run_blocked_tooltip() noexcept { return "Board is powered off \xC2\xB7 flip SW8"; }
void apply_board_power(SceneInput& in, bool power_on, bool done_ready) noexcept;

} // namespace vzlab::bench::d3d
