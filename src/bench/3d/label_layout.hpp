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

// One board pin, optionally bound to one bit of a student RTL port.
struct ArPinBit {
    ArPinGroup group{ArPinGroup::Switch};
    int pos{0};
    std::string port{}; // RTL port name; empty = unbound board pin (port_bit is then ignored)
    int port_bit{0};
    bool output{false};
    bool vga_sync{false}; // VGA hsync / vsync (not a colour bit)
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
inline std::string ar_bit_label(const std::string& port, int port_bit, int port_bits_total) {
    if (port_bits_total <= 1 && port_bit == 0) {
        return port;
    }
    return port + "(" + std::to_string(port_bit) + ")";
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
                    run.label = ar_bit_label(run.port, run.bit_lo, port_total(run.port));
                } else if (contiguous_one_port) {
                    run.label = range_label(run.port, hi, lo);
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
            run.label = range_label(run.port, run.bit_hi, run.bit_lo);
        } else {
            run.label = ar_bit_label(run.port, run.bit_lo, port_total(run.port));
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

} // namespace vzlab::bench::d3d
