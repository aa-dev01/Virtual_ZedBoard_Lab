#pragma once

#include "bench/3d/scene.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>

namespace vzlab::bench::d3d {

// SW8 / PWR_SW as a pure, GL-free model (no IPC change: the app maps power-off to the existing
// Pause message and power-on to the existing Reset message).
//
// Powered off: the 3V3 power-good LED (LD13) and the PL DONE LED (LD12) are dark, every user LED
// and the Ethernet LEDs are off, the OLED is blank, the Pmod header pins show no electrical
// level / activity and the VGA monitor shows "No signal". The
// slide switches and pushbuttons stay physically movable, exactly like the real board.

// Cosmetic FPGA configuration sequence after power-on / PROG_B: LD13 lights at once, the DONE
// LED (LD12) follows after 600 ms. `instant` (deterministic captures) skips the delay.
class BoardBootSequence {
public:
    static constexpr float kDoneDelayS = 0.6f;

    // Board just powered on (or PROG reconfigure pulse): DONE drops low and rises after 600 ms.
    void begin(bool instant) noexcept {
        elapsed_s_ = instant ? kDoneDelayS : 0.0f;
    }

    void step(float dt_s) noexcept {
        if (dt_s > 0.0f && elapsed_s_ < kDoneDelayS) {
            elapsed_s_ = std::min(kDoneDelayS, elapsed_s_ + dt_s);
        }
    }

    bool done_ready() const noexcept { return elapsed_s_ >= kDoneDelayS; }
    // True while the DONE LED is still waiting (the app keeps rendering frames).
    bool active() const noexcept { return !done_ready(); }

private:
    float elapsed_s_{kDoneDelayS};
};

// A VGA monitor only shows picture content while the board is powered.
inline bool vga_signal_visible(bool power_on, bool has_signal) noexcept {
    return power_on && has_signal;
}

inline const char* board_power_status_label(bool power_on) noexcept {
    return power_on ? "Powered on" : "Powered off";
}

inline const char* board_power_run_blocked_tooltip() noexcept {
    return "Board is powered off \xC2\xB7 flip SW8";
}

// Apply the board power state to the scene input built for this frame.
//   power_on == false : everything dark (see above); `done_ready` is ignored.
//   power_on == true  : LD13 lit; LD12 lit only once `done_ready` (the 600 ms boot delay).
inline void apply_board_power(SceneInput& in, bool power_on, bool done_ready) noexcept {
    in.board_power_on = power_on;
    if (!power_on) {
        in.power_good = false;
        in.done_led = false;
        in.leds_val = 0u;
        in.leds_x = 0u;
        in.leds_z = 0u;
        in.eth_link = false;
        in.eth_act = false;
        in.led_duty.fill(0.0f);
        in.led_x_mask = 0u;
        in.led_z_mask = 0u;
        in.led_fault_mask = 0u;
        in.oled_active = false;
        in.pmod_cards.oled_display_on = false;
        for (float& g : in.pmod_cards.ssd_seg_glow) {
            g = 0.0f;
        }
        // Pmod headers carry no electrical level or activity without power.
        in.has_pmod_visual = false;
        in.pmod_pins.fill(ipc::PmodPinVisual{});
        return;
    }
    in.power_good = true;
    if (in.has_visual_state) {
        in.led_duty[ipc::kBoardLedPower] = std::max(in.led_duty[ipc::kBoardLedPower], 1.0f);
    }
    if (!done_ready) {
        in.done_led = false;
        in.led_duty[ipc::kBoardLedDone] = 0.0f;
    }
}

} // namespace vzlab::bench::d3d
