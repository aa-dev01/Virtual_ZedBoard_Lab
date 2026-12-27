#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

enum class ArPinGroup : uint8_t { Switch = 0, Led = 1, Button = 2, Pmod = 3, Vga = 4, Clock = 5 };
enum class ArRange { Unspecified, To, Downto };

struct ArPinBit {
    ArPinGroup group{ArPinGroup::Switch};
    int pos{0};
    std::string port{};
    int port_bit{0};
    bool output{false};
    bool vga_sync{false};
    ArRange range{ArRange::Unspecified};
};

struct ArBusRun {
    ArPinGroup group{ArPinGroup::Switch};
    std::string port{};
    int pos_lo{0}, pos_hi{0}, bit_lo{0}, bit_hi{0}, count{0};
    bool output{false};
    std::string label{};
    bool is_bus() const noexcept { return count >= 2 && (group == ArPinGroup::Switch || group == ArPinGroup::Led); }
};

struct DeckPortSpan {
    int first_col{0}, last_col{0};
    bool bound{false};
    std::string text{}, suffix{};
};

std::string ar_bit_label(const std::string& port, int port_bit, int port_bits_total,
                         ArRange range = ArRange::Unspecified);
std::string deck_label_suffix(const std::string& label);
std::vector<DeckPortSpan> deck_port_spans(const std::array<ArPinBit, 8>& cols,
                                          const std::array<int, 8>& port_totals);
std::vector<ArBusRun> infer_ar_bus_runs(std::vector<ArPinBit> bits);

template <class Measure>
inline std::string fit_label_keep_suffix(const std::string& text, const std::string& suffix, float max_w, Measure&& measure) {
    static constexpr const char* kEllipsis = "\xE2\x80\xA6";
    if (measure(text) <= max_w) return text;
    const bool has_suf = !suffix.empty() && text.size() > suffix.size() &&
                         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    std::string stem = has_suf ? text.substr(0u, text.size() - suffix.size()) : text;
    const std::string tail = has_suf ? suffix : std::string{};
    while (!stem.empty()) {
        std::size_t n = stem.size() - 1u;
        while (n > 0u && (static_cast<unsigned char>(stem[n]) & 0xC0u) == 0x80u) --n;
        stem.erase(n);
        const std::string probe = stem + kEllipsis + tail;
        if (!stem.empty() && measure(probe) <= max_w) return probe;
    }
    if (has_suf) {
        if (const std::string probe = std::string(kEllipsis) + tail; measure(probe) <= max_w) return probe;
        if (measure(tail) <= max_w) return tail;
    }
    return kEllipsis;
}

inline constexpr uint32_t ar_part_for(ArPinGroup g, int pos) noexcept {
    switch (g) {
    case ArPinGroup::Switch: return (pos >= 0 && pos < 8) ? static_cast<uint32_t>(8 - pos) : 0u;
    case ArPinGroup::Led:    return (pos >= 0 && pos < 8) ? static_cast<uint32_t>(16 - pos) : 0u;
    case ArPinGroup::Button: return (pos >= 0 && pos < 5) ? static_cast<uint32_t>(18 + pos) : 0u;
    case ArPinGroup::Pmod:   return (pos >= 0 && pos < 4) ? static_cast<uint32_t>(28 + pos) : 0u;
    case ArPinGroup::Vga:    return 47u;
    case ArPinGroup::Clock:  return 50u;
    }
    return 0u;
}

struct ArRect {
    float x0{0.0f}, y0{0.0f}, x1{0.0f}, y1{0.0f};
    float w() const noexcept { return x1 - x0; }
    float h() const noexcept { return y1 - y0; }
    bool overlaps(const ArRect& o, float pad = 0.0f) const noexcept {
        return x0 < o.x1 + pad && o.x0 < x1 + pad && y0 < o.y1 + pad && o.y0 < y1 + pad;
    }
    bool contains(const ArRect& o) const noexcept {
        return o.x0 >= x0 - 0.01f && o.y0 >= y0 - 0.01f && o.x1 <= x1 + 0.01f && o.y1 <= y1 + 0.01f;
    }
    bool contains_point(float x, float y) const noexcept { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
};

enum class ArSide : uint8_t { Above = 0, Below = 1, Left = 2, Right = 3 };

struct ArLabelRequest {
    uint32_t id{0};
    float ax{0.0f}, ay{0.0f}, span_x0{0.0f}, span_x1{0.0f};
    float span_y0{std::numeric_limits<float>::quiet_NaN()};
    float span_y1{std::numeric_limits<float>::quiet_NaN()};
    float w{0.0f}, h{0.0f};
    ArSide prefer{ArSide::Above};
    int priority{0};
    bool is_bus{false};
};

struct ArLabelPlacement {
    uint32_t id{0};
    bool visible{false};
    ArRect rect{};
    ArSide side{ArSide::Above};
    float attach_x{0.0f}, attach_y{0.0f};
};

struct ArLayoutParams {
    float gap{12.0f}, step{5.0f};
    int max_nudges{6};
    float margin{4.0f}, anchor_r{4.0f}, bracket_h{6.0f};
    std::size_t max_visible{24u};
};

struct ArMarginRequest {
    uint32_t id{0};
    float ax{0.0f}, ay{0.0f}, w{0.0f}, h{0.0f}, w2{0.0f}, h2{0.0f};
    int priority{0};
    ArRect part{};
    ArSide prefer{ArSide::Above};
    bool is_bus{false};
    float span_x0{0.0f}, span_x1{0.0f};
    float span_y0{std::numeric_limits<float>::quiet_NaN()};
    float span_y1{std::numeric_limits<float>::quiet_NaN()};
};

struct ArMarginPlacement {
    uint32_t id{0};
    bool visible{false}, margin{false}, wrapped{false};
    ArRect rect{};
    ArSide side{ArSide::Left};
    float attach_x{0.0f}, attach_y{0.0f}, elbow_x{0.0f}, elbow_y{0.0f};
};

struct ArMarginParams {
    float gap{16.0f}, spacing{4.0f}, min_gutter{120.0f}, lead_pad{4.0f};
    std::size_t max_visible{24u};
    ArLayoutParams fallback{};
    std::vector<ArRect> interactive{};
};

std::vector<ArLabelPlacement> solve_ar_labels(
    const std::vector<ArLabelRequest>& reqs, const ArRect& safe,
    const std::vector<ArRect>& hud, const ArLayoutParams& p = {});
std::vector<ArMarginPlacement> solve_ar_margin_labels(
    const std::vector<ArMarginRequest>& reqs, const ArRect& safe,
    const ArRect& board, const std::vector<ArRect>& hud, const ArMarginParams& p = {});

} // namespace vzlab::bench::d3d
