#include "rtl_bindings.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>

namespace vzlab::bench3d_app {

namespace {

using bench::d3d::ArPinBit;
using bench::d3d::ArPinGroup;

struct BallEntry { const char* ball; const char* signal; int index; };

// Mirrors tools/zedboard_xdc.py ZEDBOARD_BALLS (ZedBoard Rev D.2, CLG484).
constexpr BallEntry kBalls[] = {
    {"Y9", "clk", 0},
    {"F22", "switches", 0}, {"G22", "switches", 1}, {"H22", "switches", 2}, {"F21", "switches", 3},
    {"H19", "switches", 4}, {"H18", "switches", 5}, {"H17", "switches", 6}, {"M15", "switches", 7},
    {"T22", "leds", 0}, {"T21", "leds", 1}, {"U22", "leds", 2}, {"U21", "leds", 3},
    {"V22", "leds", 4}, {"W22", "leds", 5}, {"U19", "leds", 6}, {"U14", "leds", 7},
    {"P16", "buttons", 0}, {"R16", "buttons", 1}, {"N15", "buttons", 2}, {"R18", "buttons", 3}, {"T18", "buttons", 4},
    {"Y11", "pmod", 0}, {"AA11", "pmod", 1}, {"Y10", "pmod", 2}, {"AA9", "pmod", 3},
    {"AB11", "pmod", 4}, {"AB10", "pmod", 5}, {"AB9", "pmod", 6}, {"AA8", "pmod", 7},
    {"W12", "pmod", 8}, {"W11", "pmod", 9}, {"V10", "pmod", 10}, {"W8", "pmod", 11},
    {"V12", "pmod", 12}, {"W10", "pmod", 13}, {"V9", "pmod", 14}, {"V8", "pmod", 15},
    {"AB7", "pmod", 16}, {"AB6", "pmod", 17}, {"Y4", "pmod", 18}, {"AA4", "pmod", 19},
    {"R6", "pmod", 20}, {"T6", "pmod", 21}, {"T4", "pmod", 22}, {"U4", "pmod", 23},
    {"V7", "pmod", 24}, {"W7", "pmod", 25}, {"V5", "pmod", 26}, {"V4", "pmod", 27},
    {"W6", "pmod", 28}, {"W5", "pmod", 29}, {"U6", "pmod", 30}, {"U5", "pmod", 31},
    {"V20", "vga_r", 0}, {"U20", "vga_r", 1}, {"V19", "vga_r", 2}, {"V18", "vga_r", 3},
    {"AB22", "vga_g", 0}, {"AA22", "vga_g", 1}, {"AB21", "vga_g", 2}, {"AA21", "vga_g", 3},
    {"Y21", "vga_b", 0}, {"Y20", "vga_b", 1}, {"AB20", "vga_b", 2}, {"AB19", "vga_b", 3},
    {"AA19", "vga_hs", 0}, {"Y19", "vga_vs", 0},
};
static_assert(std::size(kBalls) == 68u, "ZedBoard ball table drifted from tools/zedboard_xdc.py");

const BallEntry* ball_lookup(std::string_view ball) noexcept {
    if (ball.empty()) return nullptr;
    for (const BallEntry& e : kBalls) if (ball == e.ball) return &e;
    return nullptr;
}

struct Resolved {
    bool ok{false}, on_board{false};
    ArPinGroup group{ArPinGroup::Switch};
    int pos{0};
    uint32_t part_id{0u};
    bool must_output{false}, must_input{false};
};

Resolved resolve_signal(std::string_view sig, int idx) noexcept {
    if (sig == "switches" && idx >= 0 && idx < 8) return {true, true, ArPinGroup::Switch, idx, static_cast<uint32_t>(8 - idx), false, true};
    if (sig == "leds" && idx >= 0 && idx < 8) return {true, true, ArPinGroup::Led, idx, static_cast<uint32_t>(16 - idx), true, false};
    if (sig == "buttons" && idx >= 0 && idx < 5) return {true, true, ArPinGroup::Button, idx, static_cast<uint32_t>(18 + idx), false, true};
    if (sig == "pmod" && idx >= 0 && idx < 32) return {true, true, ArPinGroup::Pmod, idx / 8, static_cast<uint32_t>(28 + idx / 8), false, false};
    if ((sig == "vga_r" || sig == "vga_g" || sig == "vga_b") && idx >= 0 && idx < 4) return {true, true, ArPinGroup::Vga, 0, 47u, true, false};
    if ((sig == "vga_hs" || sig == "vga_vs") && idx == 0) return {true, true, ArPinGroup::Vga, 0, 47u, true, false};
    if (sig == "clk" && idx == 0) return {true, true, ArPinGroup::Clock, 0, 50u, false, true};
    if (sig == "reset_n" && idx == 0) return {true, false, ArPinGroup::Button, 0, 0u, false, true};
    return {};
}

bool parse_int(std::string_view s, int lo, int hi, int& out) noexcept {
    int v = 0;
    if (s.empty() || s.size() > 6u) return false;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size() || v < lo || v > hi) return false;
    out = v;
    return true;
}

bool printable(std::string_view s) noexcept {
    return !s.empty() && s.size() <= 128u && std::all_of(s.begin(), s.end(), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u >= 0x20u && u != 0x7Fu;
    });
}

template <std::size_t N>
bool split_tabs(std::string_view line, std::array<std::string_view, N>& f) noexcept {
    std::size_t n = 0, start = 0;
    while (true) {
        if (n >= N) return false;
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) { f[n++] = line.substr(start); break; }
        f[n++] = line.substr(start, tab - start);
        start = tab + 1u;
    }
    return n == N;
}

} // namespace

bool RtlBindings::parse(std::string_view text, RtlBindings& out, std::string& err) {
    out = RtlBindings{};
    bool header_seen = false;
    std::map<std::string_view, bench::d3d::ArRange> ranges;
    for (std::size_t pos = 0; pos < text.size();) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) nl = text.size();
        std::string_view line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = nl + 1u;
        if (line.empty()) continue;

        if (line.front() == '#') {
            std::array<std::string_view, 3> rf{};
            if (header_seen && split_tabs(line, rf) && rf[0] == "# range" && printable(rf[1]) && (rf[2] == "to" || rf[2] == "downto")) {
                ranges.emplace(rf[1], rf[2] == "to" ? bench::d3d::ArRange::To : bench::d3d::ArRange::Downto);
            }
            std::array<std::string_view, 2> nf{};
            if (header_seen && split_tabs(line, nf) && printable(nf[1])) {
                if (nf[0] == "# unbound" && out.unbound_.size() < kRtlBindingsMaxRows) out.unbound_.emplace_back(nf[1]);
                else if (nf[0] == "# deadclock" && out.dead_clock_.empty()) out.dead_clock_.assign(nf[1]);
            }
            if (!header_seen) {
                if (const auto t = line.find("top="); t != std::string_view::npos) {
                    auto top = line.substr(t + 4u);
                    if (const auto sp = top.find_first_of(" \t"); sp != std::string_view::npos) top = top.substr(0, sp);
                    if (printable(top) && top != "-" && top.size() <= 64u) out.top_module_.assign(top);
                }
            }
            continue;
        }
        if (!header_seen) {
            if (line != kRtlBindingsHeader) { err = "missing bindings.tsv header"; out = RtlBindings{}; return false; }
            header_seen = true;
            continue;
        }
        std::array<std::string_view, 7> f{};
        RtlPinBinding b{};
        int inv = 0;
        if (out.rows_.size() >= kRtlBindingsMaxRows || !split_tabs(line, f) || !printable(f[0]) || !printable(f[1]) ||
            !printable(f[3]) || !parse_int(f[2], 0, 4095, b.index) || !parse_int(f[4], 0, 4095, b.port_bit) ||
            !parse_int(f[6], 0, 1, inv) || (f[5] != "INPUT" && f[5] != "OUTPUT") || f[3] == "-") {
            ++out.skipped_; continue;
        }
        b.ball.assign(f[0]); b.signal.assign(f[1]); b.port.assign(f[3]);
        if (auto it = ranges.find(f[3]); it != ranges.end()) b.range = it->second;
        b.output = (f[5] == "OUTPUT"); b.inverted = (inv != 0);

        Resolved r = resolve_signal(b.signal, b.index);
        const BallEntry* ball = (b.ball == "-") ? nullptr : ball_lookup(b.ball);
        if (!r.ok && ball != nullptr) {
            r = resolve_signal(ball->signal, ball->index);
            if (r.ok) { b.signal = ball->signal; b.index = ball->index; }
        }
        if (!r.ok || (r.must_output && !b.output) || (r.must_input && b.output) ||
            (b.ball != "-" && (ball == nullptr || b.signal != ball->signal || b.index != ball->index))) {
            ++out.skipped_; continue;
        }
        if (b.ball == "-" && r.on_board && r.group != ArPinGroup::Vga) {
            if (const char* canon = zedboard_ball_for(r.group, r.group == ArPinGroup::Pmod ? b.index : r.pos); *canon != '\0') {
                b.ball = canon;
            }
        }
        b.on_board = r.on_board; b.group = r.group; b.pos = r.pos; b.part_id = r.part_id;
        const bool agg = (r.group == ArPinGroup::Pmod || r.group == ArPinGroup::Vga);
        const bool dup = std::any_of(out.rows_.begin(), out.rows_.end(), [&](const RtlPinBinding& o) {
            return (!o.on_board || !b.on_board || agg) ? (o.signal == b.signal && o.index == b.index) : (o.group == b.group && o.pos == b.pos);
        });
        if (dup) { ++out.skipped_; continue; }
        out.rows_.push_back(std::move(b));
    }
    if (!header_seen) { err = "missing bindings.tsv header"; out = RtlBindings{}; return false; }
    return true;
}

const RtlPinBinding* RtlBindings::find(ArPinGroup g, int pos) const noexcept {
    for (const auto& b : rows_) if (b.on_board && b.group == g && b.pos == pos) return &b;
    return nullptr;
}

std::size_t RtlBindings::pmod_bay_count(int bay) const noexcept {
    return static_cast<std::size_t>(std::count_if(rows_.begin(), rows_.end(), [&](const auto& b) {
        return b.on_board && b.group == ArPinGroup::Pmod && b.pos == bay;
    }));
}

bool RtlBindings::has_vga() const noexcept {
    return std::any_of(rows_.begin(), rows_.end(), [](const auto& b) { return b.on_board && b.group == ArPinGroup::Vga; });
}

std::size_t RtlBindings::board_pin_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(rows_.begin(), rows_.end(), [](const auto& b) { return b.on_board; }));
}

std::string RtlBindings::bit_label(const RtlPinBinding& b) const {
    const int total = static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [&](const auto& o) {
        return o.on_board && o.port == b.port;
    }));
    return bench::d3d::ar_bit_label(b.port, b.port_bit, total, b.range);
}

std::vector<ArPinBit> RtlBindings::pin_bits(bool include_unbound) const {
    std::vector<ArPinBit> bits;
    bits.reserve(rows_.size() + (include_unbound ? 28u : 0u));
    for (const auto& b : rows_) {
        if (b.on_board) bits.push_back({b.group, b.pos, b.port, b.port_bit, b.output, b.signal == "vga_hs" || b.signal == "vga_vs", b.range});
    }
    if (include_unbound) {
        auto add = [&](ArPinGroup g, int pos, bool output) {
            if (!find(g, pos)) bits.push_back({g, pos, {}, 0, output, false, bench::d3d::ArRange::Unspecified});
        };
        for (int i = 0; i < 8; ++i) { add(ArPinGroup::Switch, i, false); add(ArPinGroup::Led, i, true); }
        for (int i = 0; i < 5; ++i) add(ArPinGroup::Button, i, false);
        for (int i = 0; i < 4; ++i) add(ArPinGroup::Pmod, i, false);
        add(ArPinGroup::Vga, 0, true);
        add(ArPinGroup::Clock, 0, false);
    }
    return bits;
}

const char* zedboard_ball_for(ArPinGroup g, int pos) noexcept {
    const char* sig = nullptr;
    switch (g) {
    case ArPinGroup::Switch: sig = "switches"; break;
    case ArPinGroup::Led:    sig = "leds"; break;
    case ArPinGroup::Button: sig = "buttons"; break;
    case ArPinGroup::Pmod:   sig = "pmod"; break;
    case ArPinGroup::Clock:  sig = "clk"; break;
    case ArPinGroup::Vga:    return "";
    }
    for (const BallEntry& e : kBalls) if (e.index == pos && std::strcmp(e.signal, sig) == 0) return e.ball;
    return "";
}

bool load_rtl_bindings(const std::filesystem::path& path, RtlBindings& out, std::string& err) {
    out = RtlBindings{};
    if (path.empty()) { err = "empty --rtl-bindings path"; return false; }
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { err = (errno == ELOOP) ? "refusing to follow a symlink" : std::strerror(errno); return false; }
    struct FdGuard { int fd; ~FdGuard() { ::close(fd); } } guard{fd};
    struct stat st{};
    if (::fstat(fd, &st) != 0) { err = std::strerror(errno); return false; }
    if (!S_ISREG(st.st_mode)) { err = "not a regular file"; return false; }
    if (st.st_size < 0 || static_cast<unsigned long long>(st.st_size) > kRtlBindingsMaxBytes) { err = "file larger than 64 KiB"; return false; }
    std::string text(static_cast<std::size_t>(st.st_size), '\0');
    std::size_t got = 0;
    while (got < text.size()) {
        const ssize_t n = ::read(fd, text.data() + got, text.size() - got);
        if (n < 0) { if (errno == EINTR) continue; err = std::strerror(errno); return false; }
        if (n == 0) break;
        got += static_cast<std::size_t>(n);
    }
    text.resize(got);
    char extra = 0;
    if (::read(fd, &extra, 1) > 0) { err = "file changed while reading"; return false; }
    if (text.find('\0') != std::string::npos) { err = "binary content"; return false; }
    return RtlBindings::parse(text, out, err);
}

} // namespace vzlab::bench3d_app
