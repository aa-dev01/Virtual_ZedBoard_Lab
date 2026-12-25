#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vzlab::bench::d3d {

enum class SpeedMode : uint8_t { RealTime1x = 0, MaxSpeed, Slow0_5Hz, Slow2Hz, Slow10Hz, Slow100Hz };

inline constexpr std::array<SpeedMode, 6> kSpeedMenuOrder{
    SpeedMode::Slow0_5Hz, SpeedMode::Slow2Hz, SpeedMode::Slow10Hz, SpeedMode::Slow100Hz,
    SpeedMode::RealTime1x, SpeedMode::MaxSpeed};

inline constexpr uint32_t kSlowMotionMaxCyclesPerDispatch = 256u;
inline constexpr double kSlowMotionMaxDtS = 2.0;
inline constexpr double kSlowMotionMaxBacklog = 1024.0;
inline constexpr uint64_t kPlCyclePs = 10'000ULL;

constexpr bool is_slow_motion(SpeedMode m) noexcept { return static_cast<uint8_t>(m) >= static_cast<uint8_t>(SpeedMode::Slow0_5Hz); }
constexpr double slow_motion_hz(SpeedMode m) noexcept {
    constexpr std::array<double, 6> kHz{0.0, 0.0, 0.5, 2.0, 10.0, 100.0};
    const auto i = static_cast<std::size_t>(m);
    return i < kHz.size() ? kHz[i] : 0.0;
}
constexpr const char* speed_mode_short_label(SpeedMode m) noexcept {
    constexpr std::array<const char*, 6> kLbl{"1\xC3\x97 RT", "Turbo", "0.5 Hz", "2 Hz", "10 Hz", "100 Hz"};
    const auto i = static_cast<std::size_t>(m);
    return i < kLbl.size() ? kLbl[i] : "";
}
constexpr const char* speed_mode_menu_label(SpeedMode m) noexcept {
    constexpr std::array<const char*, 6> kLbl{
        "1\xC3\x97 Real-Time (100 MHz)", "Turbo (Max Speed)", "0.5 Hz \xE2\x80\x94 Watch Counter", "2 Hz", "10 Hz", "100 Hz"};
    const auto i = static_cast<std::size_t>(m);
    return i < kLbl.size() ? kLbl[i] : "";
}

class SlowMotionClock {
public:
    SpeedMode mode() const noexcept { return mode_; }
    bool active() const noexcept { return is_slow_motion(mode_); }
    double pending_cycles() const noexcept { return accum_; }
    bool set_mode(SpeedMode m) noexcept { if (m == mode_) return false; mode_ = m; accum_ = 0.0; return true; }
    void reset() noexcept { accum_ = 0.0; }
    void accumulate(double dt_s) noexcept {
        if (!active() || !std::isfinite(dt_s) || dt_s <= 0.0) return;
        accum_ = std::min(accum_ + std::min(dt_s, kSlowMotionMaxDtS) * slow_motion_hz(mode_), kSlowMotionMaxBacklog);
    }
    uint32_t take(bool queue_busy) noexcept {
        constexpr double kEps = 1e-9;
        if (!active() || queue_busy || accum_ + kEps < 1.0) return 0u;
        const auto c = static_cast<uint32_t>(std::clamp(std::floor(accum_ + kEps), 1.0, static_cast<double>(kSlowMotionMaxCyclesPerDispatch)));
        accum_ = std::max(0.0, accum_ - static_cast<double>(c));
        return c;
    }
    void refund(uint32_t cycles) noexcept {
        if (active()) accum_ = std::min(accum_ + static_cast<double>(cycles), kSlowMotionMaxBacklog);
    }
private:
    SpeedMode mode_{SpeedMode::MaxSpeed};
    double accum_{0.0};
};

} // namespace vzlab::bench::d3d
