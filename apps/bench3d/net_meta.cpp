#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>

namespace vzlab::bench3d_app {

std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return 0;
    int score = 0;
    std::size_t qi = 0u, last = std::string_view::npos;
    for (std::size_t i = 0u; i < hay.size() && qi < needle.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(hay[i])) != std::tolower(static_cast<unsigned char>(needle[qi]))) continue;
        int pts = 10;
        if (i == 0u) pts += 22;
        else if (const char p = hay[i - 1u]; p == ' ' || p == ':' || p == '/' || p == '-' || p == '(' || p == '_') pts += 16;
        if (last != std::string_view::npos) {
            pts += (i == last + 1u) ? 14 : -static_cast<int>(std::min<std::size_t>(i - last - 1u, 6u));
        }
        score += pts;
        last = i;
        ++qi;
    }
    return qi < needle.size() ? std::nullopt : std::make_optional(score - static_cast<int>(hay.size() / 4u));
}

std::string format_time_ps(uint64_t ps) {
    char buf[40];
    if (ps == 0ULL) return "0 \xC2\xB5s";
    struct Unit { uint64_t thr; double scale; const char* name; };
    static constexpr std::array<Unit, 4> kUnits{{
        {1'000'000'000'000ULL, 1e-12, "s"}, {1'000'000'000ULL, 1e-9, "ms"},
        {1'000'000ULL, 1e-6, "\xC2\xB5s"},  {1'000ULL, 1e-3, "ns"},
    }};
    for (const auto& u : kUnits) {
        if (ps >= u.thr) {
            const double v = static_cast<double>(ps) * u.scale;
            const double r = std::round(v);
            if (std::abs(v - r) < 1e-4) std::snprintf(buf, sizeof(buf), "%.0f %s", r, u.name);
            else if (std::abs(v * 10.0 - std::round(v * 10.0)) < 1e-3 || v >= 100.0) std::snprintf(buf, sizeof(buf), "%.1f %s", v, u.name);
            else std::snprintf(buf, sizeof(buf), "%.2f %s", v, u.name);
            return buf;
        }
    }
    std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    return buf;
}

std::string format_clock_ps(uint64_t ps) {
    char buf[40];
    if (ps >= 1'000'000'000'000ULL) std::snprintf(buf, sizeof(buf), "%.3f s", static_cast<double>(ps) * 1e-12);
    else if (ps >= 1'000'000'000ULL) std::snprintf(buf, sizeof(buf), "%.3f ms", static_cast<double>(ps) * 1e-9);
    else if (ps >= 1'000'000ULL) std::snprintf(buf, sizeof(buf), "%.3f \xC2\xB5s", static_cast<double>(ps) * 1e-6);
    else if (ps >= 1'000ULL) std::snprintf(buf, sizeof(buf), "%.1f ns", static_cast<double>(ps) * 1e-3);
    else if (ps > 0ULL) std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    else return "0.000 \xC2\xB5s";
    return buf;
}

uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept {
    if (span_ps == 0ULL || wave_w <= 1.0f) return 1000ULL;
    const double raw = static_cast<double>(span_ps) / std::max(2.0, static_cast<double>(wave_w / std::max(40.0f, target_px_per_tick)));
    if (raw <= 1.0) return 1ULL;
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw)));
    const double frac = raw / exp10;
    const double nice = (frac <= 1.5) ? 1.0 : (frac <= 3.5) ? 2.0 : (frac <= 7.5) ? 5.0 : 10.0;
    const double step = nice * exp10;
    if (!std::isfinite(step) || step <= 1.0) return 1ULL;
    if (step >= static_cast<double>(std::numeric_limits<int64_t>::max() / 2LL)) return std::max<uint64_t>(1ULL, span_ps / 4ULL);
    return std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::llround(step)));
}

bool is_actionable_hover(const std::optional<bench::d3d::PickHit>& hit) noexcept {
    using namespace vzlab::bench::d3d;
    if (!hit) return false;
    if (hit->kind == PickHit::Kind::PmodPin || hit->kind == PickHit::Kind::PmodCard) return true;
    const PartSpec* p = find_part_by_id(hit->id);
    return p && (p->id == kPartIdPowerSwitch || (p->kind == PartKind::SlideSwitch && p->interactive) ||
                 p->kind == PartKind::TactButton || p->kind == PartKind::OledModule || p->kind == PartKind::VgaPort);
}

} // namespace vzlab::bench3d_app
