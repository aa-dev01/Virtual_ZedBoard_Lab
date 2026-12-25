#include "bench/3d/label_layout.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace vzlab::bench::d3d {
namespace {

constexpr std::array<const char*, 5> kButtonNames{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};
constexpr const char* kEnDash = "\xE2\x80\x93";

bool linear_group(ArPinGroup g) noexcept { return g == ArPinGroup::Switch || g == ArPinGroup::Led; }

std::string board_pin_name(ArPinGroup g, int pos) {
    switch (g) {
    case ArPinGroup::Switch: return "SW" + std::to_string(pos);
    case ArPinGroup::Led:    return "LD" + std::to_string(pos);
    case ArPinGroup::Button: return (pos >= 0 && pos < 5) ? kButtonNames[static_cast<std::size_t>(pos)] : "BTN";
    case ArPinGroup::Pmod:   return (pos >= 0 && pos < 4) ? kBayNames[static_cast<std::size_t>(pos)] : "Pmod";
    case ArPinGroup::Vga:    return "J10 VGA";
    case ArPinGroup::Clock:  return "GCLK";
    }
    return {};
}

std::string range_label(const std::string& port, int hi, int lo) {
    return port + "(" + std::to_string(hi) + ":" + std::to_string(lo) + ")";
}

int leader_crossings(const ArMarginRequest& q, ArSide side, const ArRect& board, const std::vector<ArRect>& parts) noexcept {
    const float xa = side == ArSide::Left ? board.x0 : q.ax;
    const float xb = side == ArSide::Left ? q.ax : board.x1;
    int n = 0;
    for (const ArRect& r : parts) {
        if ((q.ax >= r.x0 && q.ax <= r.x1 && q.ay >= r.y0 && q.ay <= r.y1) || q.ay < r.y0 || q.ay > r.y1) continue;
        if (r.x1 > xa && r.x0 < xb) ++n;
    }
    return n;
}

bool fits_gutter(const ArMarginRequest& q, float gw) noexcept {
    return q.w <= gw + 0.01f || (q.w2 > 0.0f && q.h2 > 0.0f && q.w2 <= gw + 0.01f);
}

void finish_margin_leader(ArMarginPlacement& o, const ArMarginRequest& q, float lead_pad) noexcept {
    const bool left = (o.side == ArSide::Left);
    o.attach_x = left ? o.rect.x1 + lead_pad : o.rect.x0 - lead_pad;
    o.attach_y = (o.rect.y0 + o.rect.y1) * 0.5f;
    const float dy = std::fabs(q.ay - o.attach_y);
    float ex = left ? q.ax - dy : q.ax + dy;
    o.elbow_x = left ? std::max(ex, o.attach_x) : std::min(ex, o.attach_x);
    o.elbow_y = o.attach_y;
}

std::vector<std::size_t> stack_gutter(
    const std::vector<ArMarginRequest>& reqs, const std::vector<std::size_t>& order, ArSide side,
    float col_x0, float col_x1, const ArRect& safe, const std::vector<ArRect>& hud,
    const ArMarginParams& p, std::vector<ArMarginPlacement>& out, std::size_t& visible) {
    std::vector<std::size_t> overflow, placed_idx;
    float cursor_y = safe.y0;
    const float gw = col_x1 - col_x0;
    for (const std::size_t idx : order) {
        const ArMarginRequest& q0 = reqs[idx];
        const bool wrap = q0.w > gw + 0.01f && q0.w2 > 0.0f && q0.h2 > 0.0f && q0.w2 <= gw + 0.01f;
        const float qw = wrap ? q0.w2 : q0.w, qh = wrap ? q0.h2 : q0.h;
        if (visible >= p.max_visible || qw > gw + 0.01f || qh > safe.h()) { overflow.push_back(idx); continue; }
        const float x0 = (side == ArSide::Left) ? col_x1 - qw : col_x0;
        float y = std::max(q0.ay - qh * 0.5f, cursor_y);
        for (int g = 0; g < 16; ++g) {
            const ArRect r{x0, y, x0 + qw, y + qh};
            bool moved = false;
            for (const ArRect& hr : hud) { if (r.overlaps(hr, p.spacing)) { y = hr.y1 + p.spacing; moved = true; } }
            if (!moved) break;
        }
        if (y + qh > safe.y1 + 0.01f) { overflow.push_back(idx); continue; }
        ArMarginPlacement& o = out[idx];
        o.visible = true; o.margin = true; o.wrapped = wrap; o.side = side;
        o.rect = {x0, y, x0 + qw, y + qh};
        cursor_y = y + qh + p.spacing;
        placed_idx.push_back(idx);
        ++visible;
    }
    for (std::size_t k = placed_idx.size(); k-- > 0;) {
        ArMarginPlacement& o = out[placed_idx[k]];
        const ArMarginRequest& q = reqs[placed_idx[k]];
        const float ph = o.rect.h(), wy0 = std::max(safe.y0, q.ay - ph * 0.5f);
        if (o.rect.y0 <= wy0 + 0.01f) continue;
        const float fy0 = (k == 0) ? safe.y0 : out[placed_idx[k - 1]].rect.y1 + p.spacing;
        const float ny0 = std::max(wy0, fy0);
        const ArRect r{o.rect.x0, ny0, o.rect.x1, ny0 + ph};
        bool clash = false;
        for (const ArRect& hr : hud) clash = clash || r.overlaps(hr, p.spacing);
        if (!clash && ny0 < o.rect.y0) o.rect = r;
    }
    return overflow;
}

void place_fallback_pills(
    const std::vector<ArMarginRequest>& reqs, const std::vector<std::size_t>& idxs, const ArRect& safe,
    std::vector<ArRect> obstacles, const ArMarginParams& p, std::size_t max_visible,
    std::vector<ArMarginPlacement>& out) {
    if (idxs.empty() || max_visible == 0u) return;
    std::vector<ArLabelRequest> fb;
    fb.reserve(idxs.size());
    for (const std::size_t i : idxs) {
        const ArMarginRequest& q = reqs[i];
        fb.push_back({q.id, q.ax, q.ay, q.is_bus ? q.span_x0 : q.ax, q.is_bus ? q.span_x1 : q.ax,
                      q.span_y0, q.span_y1, q.w, q.h, q.prefer, q.priority, q.is_bus});
        if (q.part.w() > 0.0f && q.part.h() > 0.0f) obstacles.push_back(q.part);
    }
    ArLayoutParams lp = p.fallback;
    lp.max_visible = std::min(lp.max_visible, max_visible);
    const auto placed = solve_ar_labels(fb, safe, obstacles, lp);
    for (std::size_t k = 0; k < placed.size(); ++k) {
        ArMarginPlacement& o = out[idxs[k]];
        o.visible = placed[k].visible; o.margin = false; o.rect = placed[k].rect; o.side = placed[k].side;
        o.attach_x = o.elbow_x = placed[k].attach_x; o.attach_y = o.elbow_y = placed[k].attach_y;
    }
}

} // namespace

std::string ar_bit_label(const std::string& port, int port_bit, int port_bits_total, ArRange range) {
    if (range == ArRange::Unspecified && port_bits_total <= 1 && port_bit == 0) return port;
    return port + "(" + std::to_string(port_bit) + ")";
}

std::string deck_label_suffix(const std::string& label) {
    if (label.empty() || label.back() != ')') return {};
    const std::size_t open = label.rfind('(');
    return (open == std::string::npos || open == 0u) ? std::string{} : label.substr(open);
}

std::vector<DeckPortSpan> deck_port_spans(const std::array<ArPinBit, 8>& cols, const std::array<int, 8>& port_totals) {
    std::vector<DeckPortSpan> spans;
    for (int i = 0; i < 8;) {
        const ArPinBit& first = cols[static_cast<std::size_t>(i)];
        DeckPortSpan sp{i, i, false, {}, {}};
        if (first.port.empty()) { spans.push_back(sp); ++i; continue; }
        sp.bound = true;
        int dir = 0, j = i + 1;
        while (j < 8) {
            const int d = cols[static_cast<std::size_t>(j)].port_bit - cols[static_cast<std::size_t>(j - 1)].port_bit;
            if (cols[static_cast<std::size_t>(j)].port != first.port || (d != 1 && d != -1) || (dir != 0 && d != dir)) break;
            dir = d; ++j;
        }
        sp.last_col = j - 1;
        if (j - i >= 2) {
            const int a = first.port_bit, b = cols[static_cast<std::size_t>(j - 1)].port_bit;
            const int lo = std::min(a, b), hi = std::max(a, b);
            sp.text = first.range == ArRange::To ? range_label(first.port, lo, hi) : range_label(first.port, hi, lo);
        } else {
            sp.text = ar_bit_label(first.port, first.port_bit, port_totals[static_cast<std::size_t>(i)], first.range);
        }
        sp.suffix = deck_label_suffix(sp.text);
        spans.push_back(std::move(sp));
        i = j;
    }
    return spans;
}

std::vector<ArBusRun> infer_ar_bus_runs(std::vector<ArPinBit> bits) {
    std::stable_sort(bits.begin(), bits.end(), [](const ArPinBit& a, const ArPinBit& b) {
        if (a.group != b.group) return a.group < b.group;
        if (a.pos != b.pos) return a.pos < b.pos;
        return a.port_bit < b.port_bit;
    });
    if (!bits.empty()) {
        std::vector<ArPinBit> uniq; uniq.reserve(bits.size());
        for (const ArPinBit& b : bits) {
            const bool agg = b.group == ArPinGroup::Pmod || b.group == ArPinGroup::Vga;
            if (!agg && !uniq.empty() && uniq.back().group == b.group && uniq.back().pos == b.pos) continue;
            uniq.push_back(b);
        }
        bits = std::move(uniq);
    }
    auto port_total = [&](const std::string& port) {
        return static_cast<int>(std::count_if(bits.begin(), bits.end(), [&](const ArPinBit& b) { return !b.port.empty() && b.port == port; }));
    };

    std::vector<ArBusRun> runs;
    for (std::size_t i = 0; i < bits.size();) {
        const ArPinBit& first = bits[i];
        ArBusRun run{first.group, first.port, first.pos, first.pos, first.port_bit, first.port_bit, 1, first.output, {}};
        auto bus_label = [&] {
            return first.range == ArRange::To ? range_label(run.port, run.bit_lo, run.bit_hi) : range_label(run.port, run.bit_hi, run.bit_lo);
        };
        std::size_t j = i + 1;
        if (first.group == ArPinGroup::Pmod || first.group == ArPinGroup::Vga) {
            std::vector<std::string> ports;
            std::vector<int> pbits{first.port_bit};
            int rgb = first.vga_sync ? 0 : 1, lo = first.port_bit, hi = first.port_bit;
            if (!first.port.empty()) ports.push_back(first.port);
            while (j < bits.size() && bits[j].group == first.group && bits[j].pos == first.pos) {
                const ArPinBit& b = bits[j++];
                if (!b.port.empty() && std::find(ports.begin(), ports.end(), b.port) == ports.end()) ports.push_back(b.port);
                rgb += b.vga_sync ? 0 : 1;
                lo = std::min(lo, b.port_bit); hi = std::max(hi, b.port_bit);
                pbits.push_back(b.port_bit); run.output = run.output || b.output; ++run.count;
            }
            run.bit_lo = lo; run.bit_hi = hi;
            bool contig = true;
            if (ports.size() == 1u) {
                std::sort(pbits.begin(), pbits.end());
                for (std::size_t k = 1; k < pbits.size(); ++k) contig = contig && pbits[k] == pbits[k - 1] + 1;
            }
            if (first.group == ArPinGroup::Vga) {
                run.port = ports.empty() ? std::string{} : ports.front();
                run.label = ports.empty() ? board_pin_name(ArPinGroup::Vga, 0) : ("VGA " + std::to_string(rgb) + "-bit");
            } else if (ports.empty()) {
                run.label = board_pin_name(ArPinGroup::Pmod, first.pos);
            } else if (ports.size() == 1u) {
                run.port = ports.front();
                run.label = (run.count == 1) ? ar_bit_label(run.port, run.bit_lo, port_total(run.port), first.range)
                                             : (contig ? bus_label() : (run.port + " \xC2\xB7 " + std::to_string(run.count) + " pins"));
            } else {
                run.port = ports.front();
                run.label = ports[0] + ", " + ports[1] + (ports.size() > 2u ? (" +" + std::to_string(ports.size() - 2u)) : "");
            }
            runs.push_back(std::move(run)); i = j; continue;
        }
        if (linear_group(first.group)) {
            int dir = 0;
            while (j < bits.size()) {
                const ArPinBit& prev = bits[j - 1], &b = bits[j];
                if (b.group != first.group || b.port != first.port || b.pos != prev.pos + 1) break;
                if (!first.port.empty()) {
                    const int d = b.port_bit - prev.port_bit;
                    if ((d != 1 && d != -1) || (dir != 0 && d != dir)) break;
                    dir = d;
                }
                run.pos_hi = b.pos; run.bit_lo = std::min(run.bit_lo, b.port_bit); run.bit_hi = std::max(run.bit_hi, b.port_bit);
                run.output = run.output || b.output; ++run.count; ++j;
            }
        }
        if (run.port.empty())
            run.label = run.count >= 2 ? board_pin_name(run.group, run.pos_hi) + kEnDash + board_pin_name(run.group, run.pos_lo) : board_pin_name(run.group, run.pos_lo);
        else
            run.label = run.count >= 2 ? bus_label() : ar_bit_label(run.port, run.bit_lo, port_total(run.port), first.range);
        runs.push_back(std::move(run)); i = j;
    }
    return runs;
}

std::vector<ArLabelPlacement> solve_ar_labels(
    const std::vector<ArLabelRequest>& reqs, const ArRect& safe,
    const std::vector<ArRect>& hud, const ArLayoutParams& p) {
    std::vector<ArLabelPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) out[i].id = reqs[i].id;
    if (reqs.empty() || safe.w() <= 1.0f || safe.h() <= 1.0f) return out;

    auto bus_y0 = [](const ArLabelRequest& q) noexcept { return std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay; };
    auto bus_y1 = [](const ArLabelRequest& q) noexcept { return std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay; };
    std::vector<ArRect> keep; keep.reserve(reqs.size());
    for (const ArLabelRequest& q : reqs) {
        if (q.is_bus) keep.push_back({q.span_x0 - p.anchor_r, bus_y0(q) - p.bracket_h, q.span_x1 + p.anchor_r, bus_y1(q) + p.bracket_h});
        else keep.push_back({q.ax - p.anchor_r, q.ay - p.anchor_r, q.ax + p.anchor_r, q.ay + p.anchor_r});
    }
    std::vector<std::size_t> order(reqs.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (reqs[a].priority != reqs[b].priority) return reqs[a].priority < reqs[b].priority;
        if (reqs[a].ax != reqs[b].ax) return reqs[a].ax < reqs[b].ax;
        return reqs[a].id < reqs[b].id;
    });

    static constexpr std::array<std::array<int, 4>, 4> kRank{{{0, 1, 2, 3}, {1, 0, 3, 2}, {2, 3, 0, 1}, {2, 3, 1, 0}}};
    static constexpr std::array<float, 5> kShift{0.0f, -0.5f, 0.5f, -1.0f, 1.0f};
    struct Candidate { ArRect r; ArSide side; float cost; };
    std::vector<Candidate> cands;
    cands.reserve(static_cast<std::size_t>(std::max(p.max_nudges, 0) + 1) * 12u);
    std::vector<ArRect> placed;
    placed.reserve(std::min(reqs.size(), p.max_visible));
    std::size_t visible = 0u;

    for (const std::size_t idx : order) {
        if (visible >= p.max_visible) break;
        const ArLabelRequest& q = reqs[idx];
        if (!(q.w > 0.0f) || !(q.h > 0.0f) || q.w > safe.w() || q.h > safe.h() || !std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
        const float top_y = q.is_bus ? bus_y0(q) - p.bracket_h : q.ay;
        const float bot_y = q.is_bus ? bus_y1(q) + p.bracket_h : q.ay;
        const auto& rk = kRank[static_cast<std::size_t>(q.prefer)];
        cands.clear();
        for (int k = 0; k <= p.max_nudges; ++k) {
            const float d = static_cast<float>(k) * (q.h + p.step), kc = static_cast<float>(k) * 1.5f;
            for (std::size_t si = 0; si < kShift.size(); ++si) {
                const float sx = kShift[si] * q.w + (si == 0u ? 0.0f : (kShift[si] < 0.0f ? -p.margin : p.margin));
                const float sc = std::fabs(kShift[si]) * 1.2f;
                const float y1 = top_y - p.gap - d, y0 = bot_y + p.gap + d;
                cands.push_back({{q.ax - q.w * 0.5f + sx, y1 - q.h, q.ax + q.w * 0.5f + sx, y1}, ArSide::Above, rk[0] * 1.2f + kc + sc});
                cands.push_back({{q.ax - q.w * 0.5f + sx, y0, q.ax + q.w * 0.5f + sx, y0 + q.h}, ArSide::Below, rk[1] * 1.2f + kc + sc});
                if (si != 0u) continue;
                const float x1 = q.span_x0 - p.gap - d, x0 = q.span_x1 + p.gap + d;
                cands.push_back({{x1 - q.w, q.ay - q.h * 0.5f, x1, q.ay + q.h * 0.5f}, ArSide::Left, rk[2] * 1.2f + kc});
                cands.push_back({{x0, q.ay - q.h * 0.5f, x0 + q.w, q.ay + q.h * 0.5f}, ArSide::Right, rk[3] * 1.2f + kc});
            }
        }
        std::stable_sort(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) { return a.cost < b.cost; });
        for (Candidate c : cands) {
            if (c.r.x0 < safe.x0) { c.r.x1 += safe.x0 - c.r.x0; c.r.x0 = safe.x0; }
            if (c.r.x1 > safe.x1) { c.r.x0 -= c.r.x1 - safe.x1; c.r.x1 = safe.x1; }
            if (c.r.y0 < safe.y0) { c.r.y1 += safe.y0 - c.r.y0; c.r.y0 = safe.y0; }
            if (c.r.y1 > safe.y1) { c.r.y0 -= c.r.y1 - safe.y1; c.r.y1 = safe.y1; }
            if (!safe.contains(c.r) || c.r.contains_point(q.ax, q.ay)) continue;
            bool clash = false;
            for (const ArRect& h : hud)    if (c.r.overlaps(h)) { clash = true; break; }
            for (const ArRect& pl : placed) if (!clash && c.r.overlaps(pl, p.margin)) { clash = true; break; }
            for (const ArRect& kp : keep)   if (!clash && c.r.overlaps(kp)) { clash = true; break; }
            if (clash) continue;
            ArLabelPlacement& o = out[idx];
            o.visible = true; o.rect = c.r; o.side = c.side;
            if (c.side == ArSide::Above || c.side == ArSide::Below) {
                o.attach_x = std::clamp(q.ax, c.r.x0 + 4.0f, c.r.x1 - 4.0f);
                o.attach_y = (c.side == ArSide::Above) ? c.r.y1 : c.r.y0;
            } else {
                o.attach_x = (c.side == ArSide::Left) ? c.r.x1 : c.r.x0;
                o.attach_y = std::clamp(q.ay, c.r.y0 + 3.0f, c.r.y1 - 3.0f);
            }
            placed.push_back(c.r); ++visible; break;
        }
    }
    return out;
}

std::vector<ArMarginPlacement> solve_ar_margin_labels(
    const std::vector<ArMarginRequest>& reqs, const ArRect& safe,
    const ArRect& board, const std::vector<ArRect>& hud, const ArMarginParams& p) {
    std::vector<ArMarginPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) out[i].id = reqs[i].id;
    if (reqs.empty() || safe.w() <= 1.0f || safe.h() <= 1.0f) return out;

    const float lx0 = safe.x0, lx1 = std::min(safe.x1, board.x0 - p.gap);
    const float rx0 = std::max(safe.x0, board.x1 + p.gap), rx1 = safe.x1;
    const bool lok = (lx1 - lx0) >= p.min_gutter, rok = (rx1 - rx0) >= p.min_gutter;
    if (!lok && !rok) {
        std::vector<std::size_t> all(reqs.size()); std::iota(all.begin(), all.end(), std::size_t{0});
        place_fallback_pills(reqs, all, safe, hud, p, p.max_visible, out);
        return out;
    }

    const float mid_x = (board.x0 + board.x1) * 0.5f;
    std::vector<std::size_t> l_ord, r_ord;
    for (std::size_t i = 0; i < reqs.size(); ++i) {
        const ArMarginRequest& q = reqs[i];
        if (!(q.w > 0.0f) || !(q.h > 0.0f) || !std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
        bool want_l = q.ax < mid_x;
        if (lok && rok && !p.interactive.empty()) {
            const int cl = leader_crossings(q, ArSide::Left, board, p.interactive);
            const int cr = leader_crossings(q, ArSide::Right, board, p.interactive);
            if (want_l ? (cr < cl) : (cl < cr)) want_l = !want_l;
        }
        const bool fl = lok && fits_gutter(q, lx1 - lx0), fr = rok && fits_gutter(q, rx1 - rx0);
        if (fl != fr) want_l = fl;
        ((want_l && lok) || !rok ? l_ord : r_ord).push_back(i);
    }
    auto by_y = [&](std::size_t a, std::size_t b) {
        if (reqs[a].ay != reqs[b].ay) return reqs[a].ay < reqs[b].ay;
        if (reqs[a].priority != reqs[b].priority) return reqs[a].priority < reqs[b].priority;
        return reqs[a].id < reqs[b].id;
    };
    auto run_side = [&](std::vector<std::size_t>& ord, ArSide side, float x0, float x1, std::size_t& vis) {
        std::stable_sort(ord.begin(), ord.end(), by_y);
        auto spill = stack_gutter(reqs, ord, side, x0, x1, safe, hud, p, out, vis);
        if (!spill.empty()) {
            for (std::size_t idx : ord) if (out[idx].visible) { out[idx].visible = false; --vis; }
            auto pri = ord;
            std::stable_sort(pri.begin(), pri.end(), [&](std::size_t a, std::size_t b) { return reqs[a].priority < reqs[b].priority; });
            std::vector<std::size_t> keep;
            float budget = safe.h();
            for (std::size_t idx : pri) {
                const float need = (reqs[idx].w2 > 0.0f ? std::max(reqs[idx].h, reqs[idx].h2) : reqs[idx].h) + p.spacing;
                if (need <= budget) { keep.push_back(idx); budget -= need; }
            }
            std::stable_sort(keep.begin(), keep.end(), by_y);
            spill = stack_gutter(reqs, keep, side, x0, x1, safe, hud, p, out, vis);
            for (std::size_t idx : ord) if (!out[idx].visible) spill.push_back(idx);
            std::sort(spill.begin(), spill.end());
            spill.erase(std::unique(spill.begin(), spill.end()), spill.end());
        }
        return spill;
    };

    std::size_t vis = 0u;
    auto sl = lok ? run_side(l_ord, ArSide::Left, lx0, lx1, vis) : std::vector<std::size_t>{};
    auto sr = rok ? run_side(r_ord, ArSide::Right, rx0, rx1, vis) : std::vector<std::size_t>{};
    for (std::size_t i = 0; i < reqs.size(); ++i) if (out[i].visible) finish_margin_leader(out[i], reqs[i], p.lead_pad);

    sl.insert(sl.end(), sr.begin(), sr.end());
    std::sort(sl.begin(), sl.end());
    sl.erase(std::unique(sl.begin(), sl.end()), sl.end());
    if (!sl.empty() && vis < p.max_visible) {
        std::vector<ArRect> obs = hud;
        for (std::size_t i = 0; i < reqs.size(); ++i) if (out[i].visible) obs.push_back(out[i].rect);
        for (std::size_t i = 0; i < reqs.size(); ++i) {
            if (std::binary_search(sl.begin(), sl.end(), i)) continue;
            const ArMarginRequest& q = reqs[i];
            if (!std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
            if (q.is_bus) {
                const float y0 = std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay;
                const float y1 = std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay;
                obs.push_back({q.span_x0 - p.fallback.anchor_r, y0 - p.fallback.bracket_h, q.span_x1 + p.fallback.anchor_r, y1 + p.fallback.bracket_h});
            } else {
                obs.push_back({q.ax - p.fallback.anchor_r, q.ay - p.fallback.anchor_r, q.ax + p.fallback.anchor_r, q.ay + p.fallback.anchor_r});
            }
        }
        place_fallback_pills(reqs, sl, safe, std::move(obs), p, p.max_visible - vis, out);
    }
    return out;
}

} // namespace vzlab::bench::d3d
