#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_power.hpp"
#include "bench/3d/highlight_bus.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/onboarding.hpp"
#include "bench/3d/scope_markers.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/studio_settings.hpp"
#include "bench/3d/theme.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace vzlab::bench::d3d {

// ---- analyzer_lanes ----
std::vector<uint32_t> select_default_analyzer_lanes(
    bool demo_mode, bool has_oled_pmod, bool has_acl_pmod, uint32_t session_mode) {
    std::vector<uint32_t> lanes{kLaneNetClk, kLaneNetSwitches, kLaneNetLeds, kLaneNetButtons};
    const bool live_ps = !demo_mode && session_mode != 0u;
    if (has_oled_pmod || live_ps) lanes.insert(lanes.end(), {kLaneNetSpiSclk, kLaneNetSpiCsN, kLaneNetSpiMosi});
    if (has_acl_pmod || live_ps)  lanes.insert(lanes.end(), {kLaneNetI2cScl, kLaneNetI2cSda});
    return lanes;
}

// ---- board_power ----
void apply_board_power(SceneInput& in, bool power_on, bool done_ready) noexcept {
    in.board_power_on = power_on;
    if (!power_on) {
        in.power_good = in.done_led = in.eth_link = in.eth_act = in.oled_active = false;
        in.leds_val = in.leds_x = in.leds_z = 0u;
        in.led_x_mask = in.led_z_mask = in.led_fault_mask = 0u;
        in.led_duty.fill(0.0f);
        in.pmod_cards.oled_display_on = false;
        in.pmod_cards.ssd_seg_glow.fill(0.0f);
        in.has_pmod_visual = false;
        in.pmod_pins.fill(ipc::PmodPinVisual{});
        return;
    }
    in.power_good = true;
    if (in.has_visual_state) in.led_duty[ipc::kBoardLedPower] = std::max(in.led_duty[ipc::kBoardLedPower], 1.0f);
    if (!done_ready) { in.done_led = false; in.led_duty[ipc::kBoardLedDone] = 0.0f; }
}

// ---- highlight_bus ----
namespace {
HighlightTarget make_hl(HighlightSource src, uint32_t p0, uint32_t p1, uint32_t n0, uint32_t n1) noexcept {
    HighlightTarget t{};
    t.source = src; t.part_min = static_cast<uint16_t>(p0); t.part_max = static_cast<uint16_t>(p1);
    t.net_min = n0; t.net_max = n1;
    return t;
}
} // namespace

HighlightTarget highlight_from_deck_sw(int bit, HighlightSource src) noexcept {
    if (bit < 0 || bit > 7) return {};
    const auto b = static_cast<uint32_t>(bit);
    auto t = make_hl(src, kHlPartSw0 - b, kHlPartSw0 - b, kHlNetSwitches, kHlNetSwitches);
    t.sw_mask = static_cast<uint8_t>(1u << b); return t;
}
HighlightTarget highlight_from_deck_led(int bit, HighlightSource src) noexcept {
    if (bit < 0 || bit > 7) return {};
    const auto b = static_cast<uint32_t>(bit);
    auto t = make_hl(src, kHlPartLd0 - b, kHlPartLd0 - b, kHlNetLeds, kHlNetLeds);
    t.led_mask = static_cast<uint8_t>(1u << b); return t;
}
HighlightTarget highlight_from_deck_btn(int bit, HighlightSource src) noexcept {
    if (bit < 0 || bit > 4) return {};
    const auto b = static_cast<uint32_t>(bit);
    auto t = make_hl(src, kHlPartBtnC + b, kHlPartBtnC + b, kHlNetButtons, kHlNetButtons);
    t.btn_mask = static_cast<uint8_t>(1u << b); return t;
}
HighlightTarget highlight_from_deck_pmod(int bay, HighlightSource src) noexcept {
    if (bay < 0 || bay > 3) return {};
    const auto b = static_cast<uint32_t>(bay);
    auto t = make_hl(src, kHlPartJa + b, kHlPartJa + b, kHlNetPmodBase + 8u * b, kHlNetPmodBase + 8u * b + 7u);
    t.pmod_mask = static_cast<uint8_t>(1u << b); return t;
}
HighlightTarget highlight_from_part(uint32_t id, HighlightSource src) noexcept {
    if (id >= 1u && id <= kHlPartSw0) return highlight_from_deck_sw(static_cast<int>(kHlPartSw0 - id), src);
    if (id >= 9u && id <= kHlPartLd0) return highlight_from_deck_led(static_cast<int>(kHlPartLd0 - id), src);
    if (id >= kHlPartBtnC && id <= kHlPartBtnC + 4u) return highlight_from_deck_btn(static_cast<int>(id - kHlPartBtnC), src);
    if (id >= kHlPartJa && id <= kHlPartJa + 3u) return highlight_from_deck_pmod(static_cast<int>(id - kHlPartJa), src);
    if (id == kHlPartZynq) return make_hl(src, id, id, 0u, 0u);
    if (id == 0u || id > 0xFFFEu) return {};
    return make_hl(src, id, id, 1u, 0u);
}
HighlightTarget highlight_from_net(uint32_t net, HighlightSource src) noexcept {
    if (net == kHlNetSwitches) { auto t = make_hl(src, 1u, kHlPartSw0, net, net); t.sw_mask = 0xFFu; return t; }
    if (net == kHlNetLeds)     { auto t = make_hl(src, 9u, kHlPartLd0, net, net); t.led_mask = 0xFFu; return t; }
    if (net == kHlNetButtons)  { auto t = make_hl(src, kHlPartBtnC, kHlPartBtnC + 4u, net, net); t.btn_mask = 0x1Fu; return t; }
    if (net == 0u)             return make_hl(src, kHlPartZynq, kHlPartZynq, net, net);
    if (const int bay = pmod_bay_for_net(net); bay >= 0) {
        const auto b = static_cast<uint32_t>(bay);
        auto t = make_hl(src, kHlPartJa + b, kHlPartJa + b, net, net);
        t.pmod_mask = static_cast<uint8_t>(1u << b); return t;
    }
    return {};
}

// ---- lighting ----
float smoothstep_f(float e0, float e1, float x) noexcept {
    if (!(e1 > e0)) return x >= e1 ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
float top_lamp_blend(float cam_pitch_deg) noexcept { return smoothstep_f(kTopLampBlendStartDeg, kTopLampBlendEndDeg, cam_pitch_deg); }
Vec3 hero_key_light(LightingRig rig) noexcept {
    return (rig == LightingRig::KeyShot) ? normalized({-0.58f, 0.72f, 0.38f}) : normalized({-0.46f, 0.83f, 0.32f});
}
Vec3 key_light_direction(LightingRig rig, float yaw_deg, float pitch_deg) noexcept {
    const Vec3 hero = hero_key_light(rig);
    const float w = top_lamp_blend(pitch_deg);
    if (!(w > 0.0f)) return hero;
    const float yr = yaw_deg * kDegToRad, cy = std::cos(yr), sy = std::sin(yr);
    const Vec3 lamp = normalized(Vec3{cy, 0.0f, -sy} * -0.42f + Vec3{sy, 0.0f, cy} * -0.26f + Vec3{0.0f, 0.87f, 0.0f});
    return normalized(lerp(hero, lamp, w));
}
float quantize_deg(float deg, float step) noexcept { return std::round(deg / step) * step; }
Vec3 quantized_key_light_direction(LightingRig rig, float yaw_deg, float pitch_deg) noexcept {
    return key_light_direction(rig, quantize_deg(yaw_deg), quantize_deg(pitch_deg));
}

// ---- onboarding ----
OnboardingState parse_onboarding_state(std::string_view text) {
    OnboardingState s{};
    while (!text.empty()) {
        const std::size_t eol = text.find('\n');
        std::string_view line = text.substr(0u, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (line.ends_with('\r')) line.remove_suffix(1u);
        if (line == "dismissed=1") s.quick_start_dismissed = true;
        else if (line.size() == 7u && line.starts_with("steps=") && line[6] >= '0' && line[6] <= '7') {
            const auto m = static_cast<unsigned>(line[6] - '0');
            for (std::size_t i = 0; i < 3u; ++i) s.quick_start_done[i] = ((m >> i) & 1u) != 0u;
        } else if (line == "orbited=1") s.orbited = true;
        else if (line == "part_clicked=1") s.part_clicked = true;
    }
    return s;
}
std::string serialize_onboarding_state(const OnboardingState& s) {
    unsigned m = (s.quick_start_done[0] ? 1u : 0u) | (s.quick_start_done[1] ? 2u : 0u) | (s.quick_start_done[2] ? 4u : 0u);
    return std::string("version=1\n") + (s.quick_start_dismissed ? "dismissed=1\n" : "dismissed=0\n") +
           "steps=" + std::to_string(m) + "\n" + (s.orbited ? "orbited=1\n" : "orbited=0\n") +
           (s.part_clicked ? "part_clicked=1\n" : "part_clicked=0\n");
}

// ---- scope_markers ----
void push_input_marker(std::deque<InputMarker>& ring, InputMarker m) {
    ring.push_back(std::move(m));
    while (ring.size() > kInputMarkerCap) ring.pop_front();
}
std::string format_effect_delta(uint64_t delta_ps) {
    if (delta_ps == 0u) return "0 ns (comb)";
    char buf[64];
    if (delta_ps < kMarkerPlCyclePs) {
        std::snprintf(buf, sizeof(buf), "+%llu ps (comb)", static_cast<unsigned long long>(delta_ps));
        return buf;
    }
    const uint64_t cyc = (delta_ps + kMarkerPlCyclePs / 2u) / kMarkerPlCyclePs;
    if (delta_ps % 1000u == 0u)
        std::snprintf(buf, sizeof(buf), "+%llu cyc (%llu ns)", static_cast<unsigned long long>(cyc), static_cast<unsigned long long>(delta_ps / 1000u));
    else
        std::snprintf(buf, sizeof(buf), "+%llu cyc (%.1f ns)", static_cast<unsigned long long>(cyc), static_cast<double>(delta_ps) / 1000.0);
    return buf;
}

// ---- scope_truth ----
std::optional<uint64_t> demo_clock_next_edge(ipc::TriggerKind kind, uint64_t after_ps, uint64_t expected) noexcept {
    constexpr uint64_t half = kStudioCyclePs / 2u;
    const uint64_t next_half = (after_ps / half + 1u) * half;
    switch (kind) {
    case ipc::TriggerKind::any_edge:     return next_half;
    case ipc::TriggerKind::rising_edge:  return (next_half % kStudioCyclePs) == 0u ? next_half : next_half + half;
    case ipc::TriggerKind::falling_edge: return (next_half % kStudioCyclePs) != 0u ? next_half : next_half + half;
    case ipc::TriggerKind::value_eq: {
        const bool want = (expected & 1u) != 0u;
        if (demo_clock_level(after_ps + 1u) == want) return after_ps + 1u;
        return demo_clock_next_edge(want ? ipc::TriggerKind::rising_edge : ipc::TriggerKind::falling_edge, after_ps);
    }
    default: return std::nullopt;
    }
}
std::string group_thousands(uint64_t v) {
    const std::string d = std::to_string(v);
    std::string out; out.reserve(d.size() + d.size() / 3u);
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (i != 0u && ((d.size() - i) % 3u) == 0u) out.push_back(',');
        out.push_back(d[i]);
    }
    return out;
}
double view_fraction_at(uint64_t ps, uint64_t start_ps, uint64_t end_ps) noexcept {
    if (end_ps <= start_ps || ps <= start_ps) return 0.0;
    if (ps >= end_ps) return 1.0;
    return static_cast<double>(ps - start_ps) / static_cast<double>(end_ps - start_ps);
}
std::optional<uint64_t> first_sample_ps(std::span<const ipc::EventSlot> events, uint32_t net_id) noexcept {
    std::optional<uint64_t> first;
    for (const auto& ev : events)
        if (ev.net_id == net_id && (!first || ev.time_ps < *first)) first = ev.time_ps;
    return first;
}
std::vector<uint8_t> waveform_unavailable_columns(
    std::optional<uint64_t> first, uint64_t start_ps, uint64_t end_ps, uint32_t width_px) {
    std::vector<uint8_t> out(width_px, 0u);
    if (width_px == 0u) return out;
    if (end_ps <= start_ps) end_ps = start_ps + 1u;
    const uint64_t span = end_ps - start_ps;
    __extension__ typedef unsigned __int128 u128;
    for (uint32_t c = 0; c < width_px; ++c) {
        const uint64_t ce = start_ps + static_cast<uint64_t>((static_cast<u128>(c + 1u) * span) / width_px);
        out[c] = (!first || ((c + 1u == width_px) ? *first > ce : *first >= ce)) ? 1u : 0u;
    }
    return out;
}
std::vector<uint8_t> merge_unavailable_columns(const std::vector<uint8_t>& prev) {
    std::vector<uint8_t> next; next.reserve((prev.size() + 1u) / 2u);
    for (std::size_t i = 0; i < prev.size(); i += 2u)
        next.push_back(i + 1u < prev.size() ? static_cast<uint8_t>(prev[i] & prev[i + 1u]) : prev[i]);
    return next;
}

// ---- studio_settings ----
void StudioSettings::note_project(std::string_view path) {
    if (path.empty() || path.size() > kMaxRecentPathBytes ||
        path.find_first_of("\r\n") != std::string_view::npos || path.find('\0') != std::string_view::npos) return;
    std::erase(recent_projects, path);
    recent_projects.insert(recent_projects.begin(), std::string(path));
    if (recent_projects.size() > kMaxRecentProjects) recent_projects.resize(kMaxRecentProjects);
}
StudioSettings parse_studio_settings(std::string_view text) {
    StudioSettings s{};
    while (!text.empty()) {
        const std::size_t eol = text.find('\n');
        std::string_view line = text.substr(0u, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (line.ends_with('\r')) line.remove_suffix(1u);
        if (line.starts_with("text=")) {
            line.remove_prefix(5u); int pct = 0;
            const auto [end, ec] = std::from_chars(line.data(), line.data() + line.size(), pct);
            if (ec == std::errc{} && end == line.data() + line.size())
                s.text_zoom = std::clamp(static_cast<float>(pct) / 100.0f, kMinUserZoom, kMaxUserZoom);
        } else if (line == "theme=light") s.theme = ThemeId::PrecisionLab;
        else if (line == "theme=dark") s.theme = ThemeId::ObsidianStudio;
        else if (line.size() == 5u && line.starts_with("rig=") && line[4] >= '0' && line[4] <= '2')
            s.rig = static_cast<LightingRig>(line[4] - '0');
        else if (line.starts_with("recent=") && line.size() > 7u && s.recent_projects.size() < kMaxRecentProjects) {
            const auto p = line.substr(7u);
            if (std::find(s.recent_projects.begin(), s.recent_projects.end(), p) == s.recent_projects.end())
                s.recent_projects.emplace_back(p);
        }
    }
    return s;
}
std::string serialize_studio_settings(const StudioSettings& s) {
    std::string out = "version=1\ntext=" + std::to_string(static_cast<int>(std::lround(s.text_zoom * 100.0f))) + "\n"
                    + (s.theme == ThemeId::PrecisionLab ? "theme=light\n" : "theme=dark\n")
                    + "rig=" + std::to_string(static_cast<int>(s.rig)) + "\n";
    for (const auto& p : s.recent_projects)
        if (out.size() + p.size() + 8u <= kMaxSettingsBytes) out += "recent=" + p + "\n";
    return out;
}

// ---- theme ----
const ThemeTokens& theme_tokens(ThemeId id) noexcept {
    constexpr auto hx = [](uint32_t rgb, float a = 1.0f) constexpr noexcept { return ColorRgba::from_hex(rgb, a); };
    static constexpr ThemeTokens kObsidian{
        ThemeId::ObsidianStudio, "Night Bench", true,
        hx(0x2C3946), hx(0x151C24), hx(0x1B232C), hx(0x27323E), hx(0x111820),
        hx(0xD6E6F5, 0.08f), hx(0xD6E6F5, 0.15f), hx(0xD6E6F5, 0.12f), hx(0xD6E6F5, 0.11f), hx(0xD6E6F5, 0.18f),
        hx(0x000000, 0.45f), 8.0f, 24.0f,
        hx(0xF2F5F8), hx(0xBBC6D1), hx(0x97A5B3), hx(0xEDB94F), hx(0x4FE09A), hx(0xEDB94F), hx(0x1E1604),
        hx(0x62CCFF), hx(0xFF9A4D), hx(0xFF7A75), hx(0x8FD2FF),
        hx(0x0D1319), hx(0xA9B5C1), hx(0x1B232C),
        hx(0x151C24), hx(0x1B232C), hx(0x27323E), hx(0x2B3744), hx(0x354352), hx(0x111820),
        hx(0x34414E), hx(0x4A5A6A), hx(0x97A5B3), hx(0x6B7988), hx(0x1E1604), hx(0x06180F), hx(0x1C0706),
        hx(0xEDB94F), hx(0x4FE09A), hx(0xFF7A75), hx(0x62CCFF), hx(0x8FD2FF),
        hx(0x40351C), hx(0xF4CB77), hx(0x2F3B47), hx(0x7E8D9B), hx(0x4FE09A), hx(0x25303B), hx(0x161E27),
        hx(0x151C24), hx(0x2C3946), ColorRgba::from_rgba(39u, 50u, 62u, 0.96f), ColorRgba::from_rgba(0u, 0u, 0u, 0.45f),
    };
    static constexpr ThemeTokens kPrecision{
        ThemeId::PrecisionLab, "Day Bench", false,
        hx(0xDDE4EA), hx(0xBECAD4), hx(0xF4F7F9), hx(0xFFFFFF), hx(0xE4EAEF),
        hx(0x10283C, 0.06f), hx(0x10283C, 0.12f), hx(0x10283C, 0.09f), hx(0x10283C, 0.13f), hx(0x10283C, 0.18f),
        hx(0x14161A, 0.12f), 6.0f, 20.0f,
        hx(0x131C25), hx(0x3F4E5C), hx(0x566573), hx(0x8F5E00), hx(0x08734A), hx(0x8F5E00), hx(0xFFFFFF),
        hx(0x0A6594), hx(0xA84300), hx(0xBC2626), hx(0x1A5FCC),
        hx(0x6F7E8B), hx(0xFFFFFF), hx(0x3F4E5C),
        hx(0xD3DCE3), hx(0xF4F7F9), hx(0xFFFFFF), hx(0xE8EDF1), hx(0xDCE3E9), hx(0xE4EAEF),
        hx(0xCBD5DD), hx(0xA6B4C0), hx(0x566573), hx(0x84919D), hx(0xFFFFFF), hx(0xFFFFFF), hx(0xFFFFFF),
        hx(0x8F5E00), hx(0x08734A), hx(0xBC2626), hx(0x0A6594), hx(0x1A5FCC),
        hx(0xF8E6BF), hx(0x6E4700), hx(0xD3DCE3), hx(0x6F7E8B), hx(0x08734A), hx(0xD5DDE4), hx(0xEEF2F5),
        hx(0xBECAD4), hx(0xDDE4EA), ColorRgba::from_rgba(255u, 255u, 255u, 0.97f), ColorRgba::from_rgba(20u, 22u, 26u, 0.12f),
    };
    return (id == ThemeId::PrecisionLab) ? kPrecision : kObsidian;
}
float srgb_to_linear(float c) noexcept {
    const float cl = std::clamp(c, 0.0f, 1.0f);
    return (cl <= 0.04045f) ? (cl / 12.92f) : std::pow((cl + 0.055f) / 1.055f, 2.4f);
}
float relative_luminance(ColorRgba c) noexcept {
    return 0.2126f * srgb_to_linear(c.r) + 0.7152f * srgb_to_linear(c.g) + 0.0722f * srgb_to_linear(c.b);
}
float contrast_ratio(ColorRgba a, ColorRgba b) noexcept {
    const float la = relative_luminance(a), lb = relative_luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}
std::string_view lighting_rig_name(LightingRig rig) noexcept {
    switch (rig) {
    case LightingRig::Studio: return "Studio";
    case LightingRig::KeyShot: return "KeyShot";
    case LightingRig::DarkLab: return "Low-Key";
    }
    return "Studio";
}

} // namespace vzlab::bench::d3d
