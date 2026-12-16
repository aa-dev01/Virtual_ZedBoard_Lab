#pragma once

// Slow-Motion PL clock (SDL/ImGui-free so it is unit tested headlessly).
//
// The worker's TargetHz pacing cannot go below 1 Hz and Op::step is a single 5 ns half-edge,
// so slow motion is driven purely client-side: wall time accumulates into whole 10 ns PL
// cycles that the app dispatches as Op::advance(value = cycles) once the command queue is
// idle. No IPC protocol change is involved.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vzlab::bench::d3d {

enum class SpeedMode : uint8_t {
    RealTime1x = 0, // worker pacing 1x real time (live only)
    MaxSpeed,       // worker pacing Turbo (live only)
    Slow0_5Hz,
    Slow2Hz,
    Slow10Hz,
    Slow100Hz,
};

// Speed popup order: slowest first, then the worker pacing modes.
inline constexpr std::array<SpeedMode, 6> kSpeedMenuOrder{
    SpeedMode::Slow0_5Hz, SpeedMode::Slow2Hz, SpeedMode::Slow10Hz, SpeedMode::Slow100Hz,
    SpeedMode::RealTime1x, SpeedMode::MaxSpeed};

inline constexpr uint32_t kSlowMotionMaxCyclesPerDispatch = 256u; // Op::advance accepts 1..256
inline constexpr double kSlowMotionMaxDtS = 2.0;                  // one tick never adds more wall time
inline constexpr double kSlowMotionMaxBacklog = 1024.0;           // bounded catch-up after a stall
inline constexpr uint64_t kPlCyclePs = 10'000ULL;                 // FCLK0 = 100 MHz

constexpr bool is_slow_motion(SpeedMode m) noexcept {
    return m == SpeedMode::Slow0_5Hz || m == SpeedMode::Slow2Hz || m == SpeedMode::Slow10Hz ||
           m == SpeedMode::Slow100Hz;
}

constexpr double slow_motion_hz(SpeedMode m) noexcept {
    switch (m) {
    case SpeedMode::Slow0_5Hz: return 0.5;
    case SpeedMode::Slow2Hz: return 2.0;
    case SpeedMode::Slow10Hz: return 10.0;
    case SpeedMode::Slow100Hz: return 100.0;
    default: return 0.0;
    }
}

constexpr const char* speed_mode_short_label(SpeedMode m) noexcept {
    switch (m) {
    case SpeedMode::RealTime1x: return "1\xC3\x97 RT";
    case SpeedMode::MaxSpeed: return "Turbo";
    case SpeedMode::Slow0_5Hz: return "0.5 Hz";
    case SpeedMode::Slow2Hz: return "2 Hz";
    case SpeedMode::Slow10Hz: return "10 Hz";
    case SpeedMode::Slow100Hz: return "100 Hz";
    }
    return "";
}

constexpr const char* speed_mode_menu_label(SpeedMode m) noexcept {
    switch (m) {
    case SpeedMode::RealTime1x: return "1\xC3\x97 Real-Time (100 MHz)";
    case SpeedMode::MaxSpeed: return "Turbo (Max Speed)";
    case SpeedMode::Slow0_5Hz: return "0.5 Hz \xE2\x80\x94 Watch Counter";
    case SpeedMode::Slow2Hz: return "2 Hz";
    case SpeedMode::Slow10Hz: return "10 Hz";
    case SpeedMode::Slow100Hz: return "100 Hz";
    }
    return "";
}

class SlowMotionClock {
public:
    SpeedMode mode() const noexcept { return mode_; }
    bool active() const noexcept { return is_slow_motion(mode_); }
    double pending_cycles() const noexcept { return accum_; }

    // Returns true when the mode changed (the fractional backlog restarts at zero).
    bool set_mode(SpeedMode m) noexcept {
        if (m == mode_) {
            return false;
        }
        mode_ = m;
        accum_ = 0.0;
        return true;
    }

    void reset() noexcept { accum_ = 0.0; }

    void accumulate(double dt_s) noexcept {
        if (!active() || !std::isfinite(dt_s) || dt_s <= 0.0) {
            return;
        }
        accum_ = std::min(accum_ + std::min(dt_s, kSlowMotionMaxDtS) * slow_motion_hz(mode_), kSlowMotionMaxBacklog);
    }

    // Whole PL cycles ready to dispatch now (0 while the command queue is busy or < 1 cycle
    // has accumulated). Never more than one Op::advance can carry; the rest stays pending.
    uint32_t take(bool queue_busy) noexcept {
        // A tiny epsilon keeps floating-point drift (60 x 1/60 s) from losing a whole cycle.
        constexpr double kEps = 1e-9;
        if (!active() || queue_busy || accum_ + kEps < 1.0) {
            return 0u;
        }
        const double whole = std::floor(accum_ + kEps);
        const auto cycles = static_cast<uint32_t>(
            std::clamp(whole, 1.0, static_cast<double>(kSlowMotionMaxCyclesPerDispatch)));
        accum_ = std::max(0.0, accum_ - static_cast<double>(cycles));
        return cycles;
    }

    // Gives back cycles that could not be dispatched after take().
    void refund(uint32_t cycles) noexcept {
        if (active()) {
            accum_ = std::min(accum_ + static_cast<double>(cycles), kSlowMotionMaxBacklog);
        }
    }

private:
    SpeedMode mode_{SpeedMode::MaxSpeed};
    double accum_{0.0};
};

} // namespace vzlab::bench::d3d
