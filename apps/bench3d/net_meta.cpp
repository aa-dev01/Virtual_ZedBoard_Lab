#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>

namespace vzlab::bench3d_app {

std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) {
        return 0;
    }
    int score = 0;
    std::size_t qi = 0u;
    std::size_t last_match = std::string_view::npos;
    for (std::size_t i = 0u; i < hay.size() && qi < needle.size(); ++i) {
        const auto a = static_cast<unsigned char>(hay[i]);
        const auto b = static_cast<unsigned char>(needle[qi]);
        if (std::tolower(a) == std::tolower(b)) {
            int pts = 10;
            if (i == 0u) {
                pts += 22;
            } else {
                const char prev = hay[i - 1u];
                if (prev == ' ' || prev == ':' || prev == '/' || prev == '-' || prev == '(' || prev == '_') {
                    pts += 16;
                }
            }
            if (last_match != std::string_view::npos && i == last_match + 1u) {
                pts += 14;
            }
            if (last_match != std::string_view::npos && i > last_match + 1u) {
                pts -= static_cast<int>(std::min<std::size_t>(i - last_match - 1u, 6u));
            }
            score += pts;
            last_match = i;
            ++qi;
        }
    }
    if (qi < needle.size()) {
        return std::nullopt;
    }
    score -= static_cast<int>(hay.size() / 4u);
    return score;
}

std::string format_time_ps(uint64_t ps) {
    char buf[40];
    if (ps == 0ULL) {
        return "0 \xC2\xB5s";
    }
    auto fmt_clean = [&](double v, const char* unit) -> std::string {
        const double rounded = std::round(v);
        if (std::abs(v - rounded) < 1e-4) {
            std::snprintf(buf, sizeof(buf), "%.0f %s", rounded, unit);
        } else if (std::abs(v * 10.0 - std::round(v * 10.0)) < 1e-3 || v >= 100.0) {
            std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
        } else {
            std::snprintf(buf, sizeof(buf), "%.2f %s", v, unit);
        }
        return buf;
    };
    if (ps >= 1'000'000'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-12, "s");
    }
    if (ps >= 1'000'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-9, "ms");
    }
    if (ps >= 1'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-6, "\xC2\xB5s");
    }
    if (ps >= 1'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-3, "ns");
    }
    std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    return buf;
}

std::string format_clock_ps(uint64_t ps) {
    char buf[40];
    if (ps >= 1'000'000'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f s", static_cast<double>(ps) * 1e-12);
    } else if (ps >= 1'000'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f ms", static_cast<double>(ps) * 1e-9);
    } else if (ps >= 1'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f \xC2\xB5s", static_cast<double>(ps) * 1e-6);
    } else if (ps >= 1'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f ns", static_cast<double>(ps) * 1e-3);
    } else if (ps > 0ULL) {
        std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    } else {
        std::snprintf(buf, sizeof(buf), "0.000 \xC2\xB5s");
    }
    return buf;
}

uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept {
    if (span_ps == 0ULL || wave_w <= 1.0f) {
        return 1000ULL;
    }
    const double approx_ticks = std::max(2.0, static_cast<double>(wave_w / std::max(40.0f, target_px_per_tick)));
    const double raw_step = static_cast<double>(span_ps) / approx_ticks;
    if (raw_step <= 1.0) {
        return 1ULL;
    }
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw_step)));
    const double frac = raw_step / exp10;
    double nice = 1.0;
    if (frac <= 1.5) {
        nice = 1.0;
    } else if (frac <= 3.5) {
        nice = 2.0;
    } else if (frac <= 7.5) {
        nice = 5.0;
    } else {
        nice = 10.0;
    }
    const double step_d = nice * exp10;
    if (!std::isfinite(step_d) || step_d <= 1.0) {
        return 1ULL;
    }
    if (step_d >= static_cast<double>(std::numeric_limits<int64_t>::max() / 2LL)) {
        return std::max<uint64_t>(1ULL, span_ps / 4ULL);
    }
    return std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::llround(step_d)));
}

bool is_actionable_hover(const std::optional<bench::d3d::PickHit>& hit) noexcept {
    using namespace vzlab::bench::d3d;
    if (!hit.has_value()) {
        return false;
    }
    if (hit->kind == PickHit::Kind::PmodPin || hit->kind == PickHit::Kind::PmodCard) {
        return true;
    }
    const PartSpec* part = find_part_by_id(hit->id);
    if (part == nullptr) {
        return false;
    }
    return part->id == kPartIdPowerSwitch ||
           (part->kind == PartKind::SlideSwitch && part->interactive) ||
           part->kind == PartKind::TactButton ||
           part->kind == PartKind::OledModule ||
           part->kind == PartKind::VgaPort;
}

} // namespace vzlab::bench3d_app
