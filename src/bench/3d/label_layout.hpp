#pragma once

// AR pin labels floating on the 3D ZedBoard (SDL/ImGui-free so it is unit tested headlessly).
//
//   1. infer_ar_bus_runs() collapses physically adjacent board pins driven by consecutive bits
//      of one RTL port into a single bus ("led(5:0)" across LD5..LD0). Gaps split a bus, and
//      different component groups (switches, LEDs, buttons, Pmod bays, VGA, clock) never merge.
//   2. solve_ar_labels() places one pill per label with a deterministic greedy search: every
//      pill stays inside the safe viewport and never overlaps another pill, a bus bracket, an
//      anchor dot or a HUD exclusion rect (Camera Dock, hint chip, Quick-Start strip, ...).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

enum class ArPinGroup : uint8_t {
    Switch = 0, // pos = SW bit 0..7
    Led = 1,    // pos = LD bit 0..7
    Button = 2, // pos = 0 BTNC, 1 BTND, 2 BTNL, 3 BTNR, 4 BTNU
    Pmod = 3,   // pos = bay 0 JA .. 3 JD
    Vga = 4,    // pos = 0 (J10)
    Clock = 5,  // pos = 0 (GCLK Y9)
};

enum class ArRange { Unspecified, To, Downto };

// One board pin, optionally bound to one bit of a student RTL port.
struct ArPinBit {
    ArPinGroup group{ArPinGroup::Switch};
    int pos{0};
    std::string port{}; // RTL port name; empty = unbound board pin (port_bit is then ignored)
    int port_bit{0};
    bool output{false};
    bool vga_sync{false}; // VGA hsync / vsync (not a colour bit)
    ArRange range{ArRange::Unspecified};
};

// A label: one pin, one collapsed bus, or one aggregated callout (Pmod bay, VGA).
struct ArBusRun {
    ArPinGroup group{ArPinGroup::Switch};
    std::string port{}; // empty for unbound board pins
    int pos_lo{0};
    int pos_hi{0};
    int bit_lo{0};
    int bit_hi{0};
    int count{0};
    bool output{false};
    std::string label{};
    bool is_bus() const noexcept { return count >= 2 && (group == ArPinGroup::Switch || group == ArPinGroup::Led); }
};

namespace detail_ar {

inline constexpr std::array<const char*, 5> kButtonNames{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
inline constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};
inline constexpr const char* kEnDash = "\xE2\x80\x93";

inline bool linear_group(ArPinGroup g) noexcept {
    return g == ArPinGroup::Switch || g == ArPinGroup::Led;
}

inline std::string board_pin_name(ArPinGroup g, int pos) {
    switch (g) {
    case ArPinGroup::Switch:
        return "SW" + std::to_string(pos);
    case ArPinGroup::Led:
        return "LD" + std::to_string(pos);
    case ArPinGroup::Button:
        return (pos >= 0 && pos < 5) ? kButtonNames[static_cast<std::size_t>(pos)] : "BTN";
    case ArPinGroup::Pmod:
        return (pos >= 0 && pos < 4) ? kBayNames[static_cast<std::size_t>(pos)] : "Pmod";
    case ArPinGroup::Vga:
        return "J10 VGA";
    case ArPinGroup::Clock:
        return "GCLK";
    }
    return {};
}

inline std::string range_label(const std::string& port, int hi, int lo) {
    return port + "(" + std::to_string(hi) + ":" + std::to_string(lo) + ")";
}

} // namespace detail_ar

// Concise label of one bound bit: the bare port name when it is a 1-bit port, otherwise
// "port(bit)". `port_bits_total` = how many board pins this port drives in total.
inline std::string ar_bit_label(const std::string& port, int port_bit, int port_bits_total,
                                ArRange range = ArRange::Unspecified) {
    if (range == ArRange::Unspecified && port_bits_total <= 1 && port_bit == 0) {
        return port;
    }
    return port + "(" + std::to_string(port_bit) + ")";
}

// ---- Hardware Deck PIN / PORT row (shares the AR bus grammar) ----
//
// The faceplate's eight switch columns (column 0 = SW7 .. column 7 = SW0) collapse adjacent
// columns bound to consecutive bits of one RTL port into one span, in either direction
// (`sw(7:0)` for a descending port, `sw(0:7)` for a `to` range), exactly like infer_ar_bus_runs.
// Unbound columns stay single, unbound spans (`bound == false`) so the deck can draw the package
// ball in a visibly different style from a bound port.
struct DeckPortSpan {
    int first_col{0};
    int last_col{0};
    bool bound{false};
    std::string text{};   // full label ("sw(7:0)", "en", "led(3)"); empty when unbound
    std::string suffix{}; // trailing "(7:0)" / "(3)" that truncation must keep visible
};

inline std::string deck_label_suffix(const std::string& label) {
    if (label.empty() || label.back() != ')') {
        return {};
    }
    const std::size_t open = label.rfind('(');
    return open == std::string::npos || open == 0u ? std::string{} : label.substr(open);
}

// cols[i] = the binding shown in column i (port empty = unbound); port_totals[i] = how many board
// pins that column's port drives in total (for the bare 1-bit-port label rule).
inline std::vector<DeckPortSpan> deck_port_spans(const std::array<ArPinBit, 8>& cols,
                                                 const std::array<int, 8>& port_totals) {
    std::vector<DeckPortSpan> spans;
    int i = 0;
    while (i < 8) {
        const ArPinBit& first = cols[static_cast<std::size_t>(i)];
        DeckPortSpan sp{};
        sp.first_col = sp.last_col = i;
        if (first.port.empty()) {
            spans.push_back(sp);
            ++i;
            continue;
        }
        sp.bound = true;
        int dir = 0;
        int j = i + 1;
        while (j < 8) {
            const ArPinBit& prev = cols[static_cast<std::size_t>(j - 1)];
            const ArPinBit& b = cols[static_cast<std::size_t>(j)];
            const int d = b.port_bit - prev.port_bit;
            if (b.port != first.port || (d != 1 && d != -1) || (dir != 0 && d != dir)) {
                break;
            }
            dir = d;
            ++j;
        }
        sp.last_col = j - 1;
        if (j - i >= 2) {
            const int a = first.port_bit;
            const int b = cols[static_cast<std::size_t>(j - 1)].port_bit;
            const int lo = std::min(a, b);
            const int hi = std::max(a, b);
            sp.text = first.range == ArRange::To ? detail_ar::range_label(first.port, lo, hi)
                                                 : detail_ar::range_label(first.port, hi, lo);
        } else {
            sp.text = ar_bit_label(first.port, first.port_bit, port_totals[static_cast<std::size_t>(i)], first.range);
        }
        sp.suffix = deck_label_suffix(sp.text);
        spans.push_back(std::move(sp));
        i = j;
    }
    return spans;
}

// Truncates `text` to `max_w` (per `measure`) while keeping its bit suffix visible:
// "really_long_port(7)" -> "really_l\u2026(7)" rather than eight identical "really_lo\u2026" prefixes.
template <class Measure>
inline std::string fit_label_keep_suffix(const std::string& text, const std::string& suffix, float max_w, Measure&& measure) {
    static constexpr const char* kEllipsis = "\xE2\x80\xA6";
    if (measure(text) <= max_w) {
        return text;
    }
    const bool has_suffix = !suffix.empty() && text.size() > suffix.size() &&
                            text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    std::string stem = has_suffix ? text.substr(0u, text.size() - suffix.size()) : text;
    const std::string tail = has_suffix ? suffix : std::string{};
    while (!stem.empty()) {
        // Pop one whole UTF-8 code point.
        std::size_t n = stem.size() - 1u;
        while (n > 0u && (static_cast<unsigned char>(stem[n]) & 0xC0u) == 0x80u) {
            --n;
        }
        stem.erase(n);
        const std::string probe = stem + kEllipsis + tail;
        if (!stem.empty() && measure(probe) <= max_w) {
            return probe;
        }
    }
    if (has_suffix) {
        const std::string probe = std::string(kEllipsis) + tail;
        if (measure(probe) <= max_w) {
            return probe;
        }
        if (measure(tail) <= max_w) {
            return tail;
        }
    }
    return kEllipsis;
}

inline std::vector<ArBusRun> infer_ar_bus_runs(std::vector<ArPinBit> bits) {
    using namespace detail_ar;
    // Deterministic order + one entry per physical pin (first binding wins).
    std::stable_sort(bits.begin(), bits.end(), [](const ArPinBit& a, const ArPinBit& b) {
        if (a.group != b.group) {
            return a.group < b.group;
        }
        if (a.pos != b.pos) {
            return a.pos < b.pos;
        }
        return a.port_bit < b.port_bit;
    });
    if (!bits.empty()) {
        std::vector<ArPinBit> uniq;
        uniq.reserve(bits.size());
        for (const ArPinBit& b : bits) {
            const bool aggregate = b.group == ArPinGroup::Pmod || b.group == ArPinGroup::Vga;
            if (!aggregate && !uniq.empty() && uniq.back().group == b.group && uniq.back().pos == b.pos) {
                continue;
            }
            uniq.push_back(b);
        }
        bits = std::move(uniq);
    }
    auto port_total = [&](const std::string& port) {
        return static_cast<int>(std::count_if(bits.begin(), bits.end(), [&](const ArPinBit& b) {
            return !b.port.empty() && b.port == port;
        }));
    };

    std::vector<ArBusRun> runs;
    std::size_t i = 0;
    while (i < bits.size()) {
        const ArPinBit& first = bits[i];
        ArBusRun run{};
        run.group = first.group;
        run.port = first.port;
        run.pos_lo = run.pos_hi = first.pos;
        run.bit_lo = run.bit_hi = first.port_bit;
        run.count = 1;
        const auto bus_label = [&] {
            return first.range == ArRange::To ? range_label(run.port, run.bit_lo, run.bit_hi)
                                              : range_label(run.port, run.bit_hi, run.bit_lo);
        };
        run.output = first.output;
        std::size_t j = i + 1;

        if (first.group == ArPinGroup::Pmod || first.group == ArPinGroup::Vga) {
            // Aggregated callout: every binding on one Pmod bay (or on J10) becomes one label.
            std::vector<std::string> ports;
            int rgb_bits = first.vga_sync ? 0 : 1;
            int lo = first.port_bit;
            int hi = first.port_bit;
            bool contiguous_one_port = true;
            std::vector<int> port_bits{first.port_bit};
            if (!first.port.empty()) {
                ports.push_back(first.port);
            }
            while (j < bits.size() && bits[j].group == first.group && bits[j].pos == first.pos) {
                const ArPinBit& b = bits[j];
                if (!b.port.empty() && std::find(ports.begin(), ports.end(), b.port) == ports.end()) {
                    ports.push_back(b.port);
                }
                rgb_bits += b.vga_sync ? 0 : 1;
                lo = std::min(lo, b.port_bit);
                hi = std::max(hi, b.port_bit);
                port_bits.push_back(b.port_bit);
                run.output = run.output || b.output;
                ++run.count;
                ++j;
            }
            run.bit_lo = lo;
            run.bit_hi = hi;
            if (ports.size() == 1u) {
                std::sort(port_bits.begin(), port_bits.end());
                for (std::size_t k = 1; k < port_bits.size(); ++k) {
                    contiguous_one_port = contiguous_one_port && port_bits[k] == port_bits[k - 1] + 1;
                }
            }
            if (first.group == ArPinGroup::Vga) {
                run.port = ports.empty() ? std::string{} : ports.front();
                run.label = ports.empty() ? board_pin_name(ArPinGroup::Vga, 0)
                                          : ("VGA " + std::to_string(rgb_bits) + "-bit");
            } else if (ports.empty()) {
                run.label = board_pin_name(ArPinGroup::Pmod, first.pos);
            } else if (ports.size() == 1u) {
                run.port = ports.front();
                if (run.count == 1) {
                    run.label = ar_bit_label(run.port, run.bit_lo, port_total(run.port), first.range);
                } else if (contiguous_one_port) {
                    run.label = bus_label();
                } else {
                    run.label = run.port + " \xC2\xB7 " + std::to_string(run.count) + " pins";
                }
            } else {
                run.port = ports.front();
                run.label = ports[0] + ", " + ports[1];
                if (ports.size() > 2u) {
                    run.label += " +" + std::to_string(ports.size() - 2u);
                }
            }
            runs.push_back(std::move(run));
            i = j;
            continue;
        }

        if (linear_group(first.group)) {
            int dir = 0;
            while (j < bits.size()) {
                const ArPinBit& prev = bits[j - 1];
                const ArPinBit& b = bits[j];
                if (b.group != first.group || b.port != first.port || b.pos != prev.pos + 1) {
                    break;
                }
                if (!first.port.empty()) {
                    const int d = b.port_bit - prev.port_bit;
                    if ((d != 1 && d != -1) || (dir != 0 && d != dir)) {
                        break;
                    }
                    dir = d;
                }
                run.pos_hi = b.pos;
                run.bit_lo = std::min(run.bit_lo, b.port_bit);
                run.bit_hi = std::max(run.bit_hi, b.port_bit);
                run.output = run.output || b.output;
                ++run.count;
                ++j;
            }
        }

        if (run.port.empty()) {
            run.label = run.count >= 2
                ? board_pin_name(run.group, run.pos_hi) + kEnDash + board_pin_name(run.group, run.pos_lo)
                : board_pin_name(run.group, run.pos_lo);
        } else if (run.count >= 2) {
            run.label = bus_label();
        } else {
            run.label = ar_bit_label(run.port, run.bit_lo, port_total(run.port), first.range);
        }
        runs.push_back(std::move(run));
        i = j;
    }
    return runs;
}

// Board PartId of a pin (src/bench/3d/board_model.hpp): SW b -> 8-b, LD b -> 16-b,
// BTNC/D/L/R/U -> 18..22, JA..JD -> 28..31, J10 -> 47, GCLK -> 50 (drawn on the Zynq).
inline constexpr uint32_t ar_part_for(ArPinGroup g, int pos) noexcept {
    switch (g) {
    case ArPinGroup::Switch:
        return (pos >= 0 && pos < 8) ? static_cast<uint32_t>(8 - pos) : 0u;
    case ArPinGroup::Led:
        return (pos >= 0 && pos < 8) ? static_cast<uint32_t>(16 - pos) : 0u;
    case ArPinGroup::Button:
        return (pos >= 0 && pos < 5) ? static_cast<uint32_t>(18 + pos) : 0u;
    case ArPinGroup::Pmod:
        return (pos >= 0 && pos < 4) ? static_cast<uint32_t>(28 + pos) : 0u;
    case ArPinGroup::Vga:
        return 47u;
    case ArPinGroup::Clock:
        return 50u;
    }
    return 0u;
}

// ---- Label placement ----

struct ArRect {
    float x0{0.0f};
    float y0{0.0f};
    float x1{0.0f};
    float y1{0.0f};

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
    float ax{0.0f}; // anchor (bus: bracket midpoint)
    float ay{0.0f};
    float span_x0{0.0f}; // bus bracket extent (== ax for single pins)
    float span_x1{0.0f};
    float span_y0{std::numeric_limits<float>::quiet_NaN()}; // bus bracket vertical extent (NaN = ay)
    float span_y1{std::numeric_limits<float>::quiet_NaN()};
    float w{0.0f}; // pill size
    float h{0.0f};
    ArSide prefer{ArSide::Above};
    int priority{0}; // lower values are placed first
    bool is_bus{false};
};

struct ArLabelPlacement {
    uint32_t id{0};
    bool visible{false};
    ArRect rect{};
    ArSide side{ArSide::Above};
    float attach_x{0.0f}; // leader-line endpoint on the pill edge
    float attach_y{0.0f};
};

struct ArLayoutParams {
    float gap{12.0f};        // anchor -> pill clearance
    float step{5.0f};        // vertical / lateral nudge spacing
    int max_nudges{6};
    float margin{4.0f};      // minimum spacing between pills
    float anchor_r{4.0f};    // keep-out radius around every anchor dot
    float bracket_h{6.0f};   // keep-out half height around a bus bracket
    std::size_t max_visible{24u};
};

inline std::vector<ArLabelPlacement> solve_ar_labels(
    const std::vector<ArLabelRequest>& reqs,
    const ArRect& safe,
    const std::vector<ArRect>& hud,
    const ArLayoutParams& p = {}) {
    std::vector<ArLabelPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) {
        out[i].id = reqs[i].id;
    }
    if (reqs.empty() || safe.w() <= 1.0f || safe.h() <= 1.0f) {
        return out;
    }

    // Static keep-outs: every anchor dot and every bus bracket (a pill never covers one, its own
    // included).
    auto bus_y0 = [](const ArLabelRequest& q) noexcept {
        return std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay;
    };
    auto bus_y1 = [](const ArLabelRequest& q) noexcept {
        return std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay;
    };
    std::vector<ArRect> keep;
    keep.reserve(reqs.size() * 2u);
    for (std::size_t i = 0; i < reqs.size(); ++i) {
        const ArLabelRequest& q = reqs[i];
        if (q.is_bus) {
            keep.push_back({q.span_x0 - p.anchor_r, bus_y0(q) - p.bracket_h, q.span_x1 + p.anchor_r,
                            bus_y1(q) + p.bracket_h});
        } else {
            keep.push_back({q.ax - p.anchor_r, q.ay - p.anchor_r, q.ax + p.anchor_r, q.ay + p.anchor_r});
        }
    }

    std::vector<std::size_t> order(reqs.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (reqs[a].priority != reqs[b].priority) {
            return reqs[a].priority < reqs[b].priority;
        }
        if (reqs[a].ax != reqs[b].ax) {
            return reqs[a].ax < reqs[b].ax;
        }
        return reqs[a].id < reqs[b].id;
    });

    auto side_rank = [](ArSide prefer, ArSide s) noexcept {
        static constexpr std::array<std::array<int, 4>, 4> kRank{{
            {0, 1, 2, 3}, // prefer Above: Above, Below, Left, Right
            {1, 0, 3, 2}, // prefer Below
            {2, 3, 0, 1}, // prefer Left
            {2, 3, 1, 0}, // prefer Right
        }};
        return kRank[static_cast<std::size_t>(prefer)][static_cast<std::size_t>(s)];
    };

    struct Candidate {
        ArRect r;
        ArSide side;
        float cost;
    };
    std::vector<ArRect> placed;
    std::size_t visible = 0;
    for (const std::size_t idx : order) {
        if (visible >= p.max_visible) {
            break;
        }
        const ArLabelRequest& q = reqs[idx];
        if (!(q.w > 0.0f) || !(q.h > 0.0f) || q.w > safe.w() || q.h > safe.h() ||
            !std::isfinite(q.ax) || !std::isfinite(q.ay)) {
            continue;
        }
        const float top_y = q.is_bus ? bus_y0(q) - p.bracket_h : q.ay;
        const float bot_y = q.is_bus ? bus_y1(q) + p.bracket_h : q.ay;
        std::vector<Candidate> cands;
        // Lateral shifts: centred, half a pill either way, a whole pill either way.
        static constexpr std::array<float, 5> kShift{0.0f, -0.5f, 0.5f, -1.0f, 1.0f};
        cands.reserve(static_cast<std::size_t>(p.max_nudges + 1) * (kShift.size() * 2u + 2u));
        for (int k = 0; k <= p.max_nudges; ++k) {
            const float dv = static_cast<float>(k) * (q.h + p.step);
            const float dh = static_cast<float>(k) * (q.h + p.step);
            for (std::size_t shift = 0; shift < kShift.size(); ++shift) {
                const float sx = kShift[shift] * q.w + (shift == 0 ? 0.0f : (kShift[shift] < 0.0f ? -p.margin : p.margin));
                const float shift_cost = std::fabs(kShift[shift]) * 1.2f;
                // Above / below: centred on the anchor, then nudged outwards.
                {
                    const float y1 = top_y - p.gap - dv;
                    const ArRect r{q.ax - q.w * 0.5f + sx, y1 - q.h, q.ax + q.w * 0.5f + sx, y1};
                    cands.push_back({r, ArSide::Above, side_rank(q.prefer, ArSide::Above) * 1.2f + k * 1.5f + shift_cost});
                }
                {
                    const float y0 = bot_y + p.gap + dv;
                    const ArRect r{q.ax - q.w * 0.5f + sx, y0, q.ax + q.w * 0.5f + sx, y0 + q.h};
                    cands.push_back({r, ArSide::Below, side_rank(q.prefer, ArSide::Below) * 1.2f + k * 1.5f + shift_cost});
                }
                if (shift != 0u) {
                    continue;
                }
                // Left / right: vertically centred, nudged outwards.
                {
                    const float x1 = q.span_x0 - p.gap - dh;
                    const ArRect r{x1 - q.w, q.ay - q.h * 0.5f, x1, q.ay + q.h * 0.5f};
                    cands.push_back({r, ArSide::Left, side_rank(q.prefer, ArSide::Left) * 1.2f + k * 1.5f});
                }
                {
                    const float x0 = q.span_x1 + p.gap + dh;
                    const ArRect r{x0, q.ay - q.h * 0.5f, x0 + q.w, q.ay + q.h * 0.5f};
                    cands.push_back({r, ArSide::Right, side_rank(q.prefer, ArSide::Right) * 1.2f + k * 1.5f});
                }
            }
        }
        std::stable_sort(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) {
            return a.cost < b.cost;
        });

        for (Candidate c : cands) {
            // Clamp inside the safe viewport (shift, never shrink).
            if (c.r.x0 < safe.x0) {
                c.r.x1 += safe.x0 - c.r.x0;
                c.r.x0 = safe.x0;
            }
            if (c.r.x1 > safe.x1) {
                c.r.x0 -= c.r.x1 - safe.x1;
                c.r.x1 = safe.x1;
            }
            if (c.r.y0 < safe.y0) {
                c.r.y1 += safe.y0 - c.r.y0;
                c.r.y0 = safe.y0;
            }
            if (c.r.y1 > safe.y1) {
                c.r.y0 -= c.r.y1 - safe.y1;
                c.r.y1 = safe.y1;
            }
            if (!safe.contains(c.r) || c.r.contains_point(q.ax, q.ay)) {
                continue;
            }
            bool clash = false;
            for (const ArRect& h : hud) {
                if (c.r.overlaps(h)) {
                    clash = true;
                    break;
                }
            }
            for (std::size_t k = 0; !clash && k < placed.size(); ++k) {
                clash = c.r.overlaps(placed[k], p.margin);
            }
            for (std::size_t k = 0; !clash && k < keep.size(); ++k) {
                clash = c.r.overlaps(keep[k]); // own anchor / bracket included
            }
            if (clash) {
                continue;
            }
            ArLabelPlacement& o = out[idx];
            o.visible = true;
            o.rect = c.r;
            o.side = c.side;
            switch (c.side) {
            case ArSide::Above:
                o.attach_x = std::clamp(q.ax, c.r.x0 + 4.0f, c.r.x1 - 4.0f);
                o.attach_y = c.r.y1;
                break;
            case ArSide::Below:
                o.attach_x = std::clamp(q.ax, c.r.x0 + 4.0f, c.r.x1 - 4.0f);
                o.attach_y = c.r.y0;
                break;
            case ArSide::Left:
                o.attach_x = c.r.x1;
                o.attach_y = std::clamp(q.ay, c.r.y0 + 3.0f, c.r.y1 - 3.0f);
                break;
            case ArSide::Right:
                o.attach_x = c.r.x0;
                o.attach_y = std::clamp(q.ay, c.r.y0 + 3.0f, c.r.y1 - 3.0f);
                break;
            }
            placed.push_back(c.r);
            ++visible;
            break;
        }
    }
    return out;
}

// ---- Datasheet margin callouts ----
//
// solve_ar_margin_labels() stacks text-only callouts in the left and right gutters OUTSIDE the
// board's projected screen bounding box (like a datasheet margin): labels are sorted by anchor y,
// kept >= `spacing` apart, never overlap a HUD rect and never leave the safe viewport. Inside the
// board silhouette there are only the anchor dots and the leaders, which run orthogonally out of
// the label and then bend at 45 degrees onto the anchor.
//
// When a usable gutter is narrower than `min_gutter` (or no gutter can hold a label) the requests
// fall back to the greedy solve_ar_labels() placement, with every anchor's own projected part
// bounding box added as a keep-out so a label never covers the part it names.

struct ArMarginRequest {
    uint32_t id{0};
    float ax{0.0f}; // anchor (bus: bracket midpoint)
    float ay{0.0f};
    float w{0.0f}; // label size (single line)
    float h{0.0f};
    // Optional two-line form (name on line 1, metadata + value on line 2). A gutter callout whose
    // single line is wider than its gutter wraps to this size instead of dropping onto the board.
    float w2{0.0f}; // 0 = the label cannot wrap
    float h2{0.0f};
    int priority{0};      // lower values are placed first when a gutter overflows
    ArRect part{};        // projected bounding box of the anchor's own part (w()<=0 = unknown)
    ArSide prefer{ArSide::Above}; // fallback-solver preference
    bool is_bus{false};
    float span_x0{0.0f};
    float span_x1{0.0f};
    float span_y0{std::numeric_limits<float>::quiet_NaN()};
    float span_y1{std::numeric_limits<float>::quiet_NaN()};
};

struct ArMarginPlacement {
    uint32_t id{0};
    bool visible{false};
    bool margin{false}; // true = gutter callout, false = fallback greedy pill
    bool wrapped{false}; // gutter callout drawn in its two-line form (rect is w2 x h2)
    ArRect rect{};
    ArSide side{ArSide::Left};
    float attach_x{0.0f}; // leader start on the label edge
    float attach_y{0.0f};
    float elbow_x{0.0f};  // orthogonal run ends here, then 45 degrees onto the anchor
    float elbow_y{0.0f};
};

struct ArMarginParams {
    float gap{16.0f};       // board bbox -> gutter label clearance
    float spacing{4.0f};    // minimum vertical spacing between stacked labels
    float min_gutter{120.0f};
    float lead_pad{4.0f};   // label edge -> leader start
    std::size_t max_visible{24u};
    ArLayoutParams fallback{};
    // Projected boxes of interactive parts (switches, buttons, Pmod headers): a leader that would
    // run across one of them (other than the part it names) prefers the other gutter.
    std::vector<ArRect> interactive{};
};

namespace detail_ar {

// Interactive parts the orthogonal leader run of `q` crosses on its way out to `side` (the part
// under the anchor itself does not count).
inline int leader_crossings(const ArMarginRequest& q, ArSide side, const ArRect& board,
                            const std::vector<ArRect>& parts) noexcept {
    const float xa = side == ArSide::Left ? board.x0 : q.ax;
    const float xb = side == ArSide::Left ? q.ax : board.x1;
    int n = 0;
    for (const ArRect& r : parts) {
        const bool holds_anchor = q.ax >= r.x0 && q.ax <= r.x1 && q.ay >= r.y0 && q.ay <= r.y1;
        if (holds_anchor || q.ay < r.y0 || q.ay > r.y1) {
            continue;
        }
        if (r.x1 > xa && r.x0 < xb) {
            ++n;
        }
    }
    return n;
}

// True when the label fits a gutter of width `gw` on one line or, if it can wrap, on two.
inline bool fits_gutter(const ArMarginRequest& q, float gw) noexcept {
    return q.w <= gw + 0.01f || (q.w2 > 0.0f && q.h2 > 0.0f && q.w2 <= gw + 0.01f);
}

inline void finish_margin_leader(ArMarginPlacement& o, const ArMarginRequest& q, float lead_pad) noexcept {
    const bool left = (o.side == ArSide::Left);
    o.attach_x = left ? o.rect.x1 + lead_pad : o.rect.x0 - lead_pad;
    o.attach_y = (o.rect.y0 + o.rect.y1) * 0.5f;
    const float dy = std::fabs(q.ay - o.attach_y);
    // Orthogonal run out of the gutter, then a 45 degree bend that lands exactly on the anchor;
    // when the anchor is too close horizontally the bend starts at the label (steeper leader).
    float ex = left ? q.ax - dy : q.ax + dy;
    ex = left ? std::max(ex, o.attach_x) : std::min(ex, o.attach_x);
    o.elbow_x = ex;
    o.elbow_y = o.attach_y;
}

// Stacks one gutter column. `order` lists request indices sorted by anchor y. Returns the indices
// that did not fit (their placements stay invisible).
inline std::vector<std::size_t> stack_gutter(
    const std::vector<ArMarginRequest>& reqs,
    const std::vector<std::size_t>& order,
    ArSide side,
    float col_x0,
    float col_x1,
    const ArRect& safe,
    const std::vector<ArRect>& hud,
    const ArMarginParams& p,
    std::vector<ArMarginPlacement>& out,
    std::size_t& visible) {
    std::vector<std::size_t> overflow;
    std::vector<std::size_t> placed_idx;
    float cursor_y = safe.y0;
    for (const std::size_t idx : order) {
        const ArMarginRequest& q0 = reqs[idx];
        const float gutter_w = col_x1 - col_x0;
        // Wrap to two tidy lines only when the single line does not fit the gutter.
        const bool wrap = q0.w > gutter_w + 0.01f && q0.w2 > 0.0f && q0.h2 > 0.0f && q0.w2 <= gutter_w + 0.01f;
        ArMarginRequest q = q0;
        if (wrap) {
            q.w = q0.w2;
            q.h = q0.h2;
        }
        if (visible >= p.max_visible || q.w > gutter_w + 0.01f || q.h > safe.h()) {
            overflow.push_back(idx);
            continue;
        }
        const float x0 = (side == ArSide::Left) ? col_x1 - q.w : col_x0;
        float y = std::max(q.ay - q.h * 0.5f, cursor_y);
        // Skip past HUD rects that block this column.
        for (int guard = 0; guard < 16; ++guard) {
            const ArRect r{x0, y, x0 + q.w, y + q.h};
            bool moved = false;
            for (const ArRect& hr : hud) {
                if (r.overlaps(hr, p.spacing)) {
                    y = hr.y1 + p.spacing;
                    moved = true;
                }
            }
            if (!moved) {
                break;
            }
        }
        if (y + q.h > safe.y1 + 0.01f) {
            overflow.push_back(idx);
            continue;
        }
        ArMarginPlacement& o = out[idx];
        o.visible = true;
        o.margin = true;
        o.wrapped = wrap;
        o.side = side;
        o.rect = {x0, y, x0 + q.w, y + q.h};
        cursor_y = y + q.h + p.spacing;
        placed_idx.push_back(idx);
        ++visible;
    }
    // Pull a column that ran into the bottom edge back up towards its anchors (bottom-up pass):
    // a label may only move up while it stays below its predecessor and clear of HUD rects.
    for (std::size_t k = placed_idx.size(); k-- > 0;) {
        ArMarginPlacement& o = out[placed_idx[k]];
        const ArMarginRequest& q = reqs[placed_idx[k]];
        const float placed_h = o.rect.h();
        const float want_y0 = std::max(safe.y0, q.ay - placed_h * 0.5f);
        if (o.rect.y0 <= want_y0 + 0.01f) {
            continue;
        }
        const float floor_y0 = (k == 0) ? safe.y0 : out[placed_idx[k - 1]].rect.y1 + p.spacing;
        const float new_y0 = std::max(want_y0, floor_y0);
        const ArRect r{o.rect.x0, new_y0, o.rect.x1, new_y0 + placed_h};
        bool clash = false;
        for (const ArRect& hr : hud) {
            clash = clash || r.overlaps(hr, p.spacing);
        }
        if (!clash && new_y0 < o.rect.y0) {
            o.rect = r;
        }
    }
    return overflow;
}

// Greedy fallback pills (margin = false) for the requests listed in `idxs`. `obstacles` are
// fixed keep-outs (HUD rects, already placed gutter labels, other anchors); each requested
// anchor's own projected part box is added so a pill never covers the part it names.
inline void place_fallback_pills(
    const std::vector<ArMarginRequest>& reqs,
    const std::vector<std::size_t>& idxs,
    const ArRect& safe,
    std::vector<ArRect> obstacles,
    const ArMarginParams& p,
    std::size_t max_visible,
    std::vector<ArMarginPlacement>& out) {
    if (idxs.empty() || max_visible == 0u) {
        return;
    }
    std::vector<ArLabelRequest> fb;
    fb.reserve(idxs.size());
    for (const std::size_t i : idxs) {
        const ArMarginRequest& q = reqs[i];
        ArLabelRequest r{};
        r.id = q.id;
        r.ax = q.ax;
        r.ay = q.ay;
        r.w = q.w;
        r.h = q.h;
        r.prefer = q.prefer;
        r.priority = q.priority;
        r.is_bus = q.is_bus;
        r.span_x0 = q.is_bus ? q.span_x0 : q.ax;
        r.span_x1 = q.is_bus ? q.span_x1 : q.ax;
        r.span_y0 = q.span_y0;
        r.span_y1 = q.span_y1;
        fb.push_back(r);
        if (q.part.w() > 0.0f && q.part.h() > 0.0f) {
            obstacles.push_back(q.part);
        }
    }
    ArLayoutParams lp = p.fallback;
    lp.max_visible = std::min(lp.max_visible, max_visible);
    const std::vector<ArLabelPlacement> placed = solve_ar_labels(fb, safe, obstacles, lp);
    for (std::size_t k = 0; k < placed.size(); ++k) {
        ArMarginPlacement& o = out[idxs[k]];
        o.visible = placed[k].visible;
        o.margin = false;
        o.rect = placed[k].rect;
        o.side = placed[k].side;
        o.attach_x = placed[k].attach_x;
        o.attach_y = placed[k].attach_y;
        o.elbow_x = placed[k].attach_x;
        o.elbow_y = placed[k].attach_y;
    }
}

} // namespace detail_ar

inline std::vector<ArMarginPlacement> solve_ar_margin_labels(
    const std::vector<ArMarginRequest>& reqs,
    const ArRect& safe,
    const ArRect& board,
    const std::vector<ArRect>& hud,
    const ArMarginParams& p = {}) {
    std::vector<ArMarginPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) {
        out[i].id = reqs[i].id;
    }
    if (reqs.empty() || safe.w() <= 1.0f || safe.h() <= 1.0f) {
        return out;
    }

    // Gutters between the safe viewport edges and the board's screen bounding box.
    const float left_x0 = safe.x0;
    const float left_x1 = std::min(safe.x1, board.x0 - p.gap);
    const float right_x0 = std::max(safe.x0, board.x1 + p.gap);
    const float right_x1 = safe.x1;
    const bool left_ok = (left_x1 - left_x0) >= p.min_gutter;
    const bool right_ok = (right_x1 - right_x0) >= p.min_gutter;

    std::vector<std::size_t> fallback;
    if (left_ok || right_ok) {
        // Left of the board centre -> left gutter, else right (or everything into the one usable
        // gutter). Within a gutter: sorted by anchor y, ties by priority then id.
        const float mid_x = (board.x0 + board.x1) * 0.5f;
        std::vector<std::size_t> left_order;
        std::vector<std::size_t> right_order;
        for (std::size_t i = 0; i < reqs.size(); ++i) {
            const ArMarginRequest& q = reqs[i];
            if (!(q.w > 0.0f) || !(q.h > 0.0f) || !std::isfinite(q.ax) || !std::isfinite(q.ay)) {
                continue;
            }
            bool want_left = q.ax < mid_x;
            if (left_ok && right_ok && !p.interactive.empty()) {
                // Penalize leaders that cross interactive parts: switch gutters only when the other
                // side crosses strictly fewer of them.
                const int cl = detail_ar::leader_crossings(q, ArSide::Left, board, p.interactive);
                const int cr = detail_ar::leader_crossings(q, ArSide::Right, board, p.interactive);
                if (want_left ? (cr < cl) : (cl < cr)) {
                    want_left = !want_left;
                }
            }
            // A label that only fits one gutter (even wrapped) goes there rather than dropping
            // onto the board, whatever its anchor side or leader crossings say.
            const bool fit_l = left_ok && detail_ar::fits_gutter(q, left_x1 - left_x0);
            const bool fit_r = right_ok && detail_ar::fits_gutter(q, right_x1 - right_x0);
            if (fit_l != fit_r) {
                want_left = fit_l;
            }
            if ((want_left && left_ok) || !right_ok) {
                left_order.push_back(i);
            } else {
                right_order.push_back(i);
            }
        }
        auto by_y = [&](std::size_t a, std::size_t b) {
            if (reqs[a].ay != reqs[b].ay) {
                return reqs[a].ay < reqs[b].ay;
            }
            if (reqs[a].priority != reqs[b].priority) {
                return reqs[a].priority < reqs[b].priority;
            }
            return reqs[a].id < reqs[b].id;
        };
        // Overflowing gutters drop their least important labels first: place by priority, then
        // re-stack the survivors in y order.
        auto run_side = [&](std::vector<std::size_t>& order, ArSide side, float x0, float x1, std::size_t& vis) {
            std::stable_sort(order.begin(), order.end(), by_y);
            std::vector<std::size_t> spill = detail_ar::stack_gutter(reqs, order, side, x0, x1, safe, hud, p, out, vis);
            if (!spill.empty()) {
                // Retry: keep the highest-priority labels only.
                for (const std::size_t idx : order) {
                    if (out[idx].visible) {
                        out[idx].visible = false;
                        --vis;
                    }
                }
                std::vector<std::size_t> pri = order;
                std::stable_sort(pri.begin(), pri.end(), [&](std::size_t a, std::size_t b) {
                    return reqs[a].priority < reqs[b].priority;
                });
                std::vector<std::size_t> keep;
                float budget = safe.h();
                for (const std::size_t idx : pri) {
                    const float need = (reqs[idx].w2 > 0.0f ? std::max(reqs[idx].h, reqs[idx].h2) : reqs[idx].h) + p.spacing;
                    if (need <= budget) {
                        keep.push_back(idx);
                        budget -= need;
                    }
                }
                std::stable_sort(keep.begin(), keep.end(), by_y);
                spill = detail_ar::stack_gutter(reqs, keep, side, x0, x1, safe, hud, p, out, vis);
                for (const std::size_t idx : order) {
                    if (!out[idx].visible) {
                        spill.push_back(idx);
                    }
                }
                std::sort(spill.begin(), spill.end());
                spill.erase(std::unique(spill.begin(), spill.end()), spill.end());
            }
            return spill;
        };
        std::size_t vis = 0;
        std::vector<std::size_t> spill_l;
        std::vector<std::size_t> spill_r;
        if (left_ok) {
            spill_l = run_side(left_order, ArSide::Left, left_x0, left_x1, vis);
        }
        if (right_ok) {
            spill_r = run_side(right_order, ArSide::Right, right_x0, right_x1, vis);
        }
        for (std::size_t i = 0; i < reqs.size(); ++i) {
            if (out[i].visible) {
                detail_ar::finish_margin_leader(out[i], reqs[i], p.lead_pad);
            }
        }
        // Labels that fit in no gutter (wider than the gutter or out of vertical room) are routed
        // through the greedy fallback instead of being dropped. Placed gutter labels, HUD rects and
        // every other anchor / bus bracket are fixed obstacles; the pills are margin = false.
        std::vector<std::size_t> spilled;
        spilled.insert(spilled.end(), spill_l.begin(), spill_l.end());
        spilled.insert(spilled.end(), spill_r.begin(), spill_r.end());
        std::sort(spilled.begin(), spilled.end());
        spilled.erase(std::unique(spilled.begin(), spilled.end()), spilled.end());
        if (!spilled.empty() && vis < p.max_visible) {
            std::vector<ArRect> obstacles = hud;
            for (std::size_t i = 0; i < reqs.size(); ++i) {
                if (out[i].visible) {
                    obstacles.push_back(out[i].rect);
                }
            }
            for (std::size_t i = 0; i < reqs.size(); ++i) {
                if (std::binary_search(spilled.begin(), spilled.end(), i)) {
                    continue; // the fallback adds the spilled requests' own anchors itself
                }
                const ArMarginRequest& q = reqs[i];
                if (!std::isfinite(q.ax) || !std::isfinite(q.ay)) {
                    continue;
                }
                if (q.is_bus) {
                    const float y0 = std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay;
                    const float y1 = std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay;
                    obstacles.push_back({q.span_x0 - p.fallback.anchor_r, y0 - p.fallback.bracket_h,
                                         q.span_x1 + p.fallback.anchor_r, y1 + p.fallback.bracket_h});
                } else {
                    obstacles.push_back({q.ax - p.fallback.anchor_r, q.ay - p.fallback.anchor_r,
                                         q.ax + p.fallback.anchor_r, q.ay + p.fallback.anchor_r});
                }
            }
            detail_ar::place_fallback_pills(reqs, spilled, safe, std::move(obstacles), p, p.max_visible - vis, out);
        }
        return out;
    }

    // Fallback: greedy pills around the anchors, never covering any anchor's own part.
    std::vector<std::size_t> all(reqs.size());
    std::iota(all.begin(), all.end(), std::size_t{0});
    detail_ar::place_fallback_pills(reqs, all, safe, hud, p, p.max_visible, out);
    return out;
}

} // namespace vzlab::bench::d3d
