#include "rtl_bindings.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstring>
#include <system_error>
#include <map>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vzlab::bench3d_app {

namespace {

using bench::d3d::ArPinBit;
using bench::d3d::ArPinGroup;

struct BallEntry {
    const char* ball;
    const char* signal;
    int index;
};

// Mirrors tools/zedboard_xdc.py ZEDBOARD_BALLS (ZedBoard Rev D.2, CLG484).
constexpr BallEntry kBalls[] = {
    {"Y9", "clk", 0},
    {"F22", "switches", 0}, {"G22", "switches", 1}, {"H22", "switches", 2}, {"F21", "switches", 3},
    {"H19", "switches", 4}, {"H18", "switches", 5}, {"H17", "switches", 6}, {"M15", "switches", 7},
    {"T22", "leds", 0}, {"T21", "leds", 1}, {"U22", "leds", 2}, {"U21", "leds", 3},
    {"V22", "leds", 4}, {"W22", "leds", 5}, {"U19", "leds", 6}, {"U14", "leds", 7},
    {"P16", "buttons", 0}, {"R16", "buttons", 1}, {"N15", "buttons", 2}, {"R18", "buttons", 3},
    {"T18", "buttons", 4},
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
static_assert(sizeof(kBalls) / sizeof(kBalls[0]) == 68u, "ZedBoard ball table drifted from tools/zedboard_xdc.py");

const BallEntry* ball_lookup(std::string_view ball) noexcept {
    if (ball.empty()) {
        return nullptr;
    }
    for (const BallEntry& e : kBalls) {
        if (ball == e.ball) {
            return &e;
        }
    }
    return nullptr;
}

struct Resolved {
    bool ok{false};
    bool on_board{false};
    ArPinGroup group{ArPinGroup::Switch};
    int pos{0};
    uint32_t part_id{0u};
    bool must_output{false};
    bool must_input{false};
    bool vga_sync{false};
};

// (signal, index) -> canonical board component. PartIds follow src/bench/3d/board_model.hpp:
// 1..8 = SW7..SW0, 9..16 = LD7..LD0, 18..22 = BTNC/D/L/R/U, 28..31 = JA..JD, 47 = J10 VGA,
// 50 = Zynq (GCLK is drawn on the SoC).
Resolved resolve_signal(std::string_view signal, int index) noexcept {
    Resolved r{};
    if (signal == "switches" && index >= 0 && index < 8) {
        r = {true, true, ArPinGroup::Switch, index, static_cast<uint32_t>(8 - index), false, true, false};
    } else if (signal == "leds" && index >= 0 && index < 8) {
        r = {true, true, ArPinGroup::Led, index, static_cast<uint32_t>(16 - index), true, false, false};
    } else if (signal == "buttons" && index >= 0 && index < 5) {
        r = {true, true, ArPinGroup::Button, index, static_cast<uint32_t>(18 + index), false, true, false};
    } else if (signal == "pmod" && index >= 0 && index < 32) {
        r = {true, true, ArPinGroup::Pmod, index / 8, static_cast<uint32_t>(28 + index / 8), false, false, false};
    } else if ((signal == "vga_r" || signal == "vga_g" || signal == "vga_b") && index >= 0 && index < 4) {
        r = {true, true, ArPinGroup::Vga, 0, 47u, true, false, false};
    } else if ((signal == "vga_hs" || signal == "vga_vs") && index == 0) {
        r = {true, true, ArPinGroup::Vga, 0, 47u, true, false, true};
    } else if (signal == "clk" && index == 0) {
        r = {true, true, ArPinGroup::Clock, 0, 50u, false, true, false};
    } else if (signal == "reset_n" && index == 0) {
        // Convention-bound reset with no board ball: kept for the design summary, never drawn.
        r = {true, false, ArPinGroup::Button, 0, 0u, false, true, false};
    }
    return r;
}

bool parse_int(std::string_view s, int lo, int hi, int& out) noexcept {
    if (s.empty() || s.size() > 6u) {
        return false;
    }
    int v = 0;
    const auto res = std::from_chars(s.data(), s.data() + s.size(), v);
    if (res.ec != std::errc{} || res.ptr != s.data() + s.size() || v < lo || v > hi) {
        return false;
    }
    out = v;
    return true;
}

bool printable_field(std::string_view s) noexcept {
    if (s.empty() || s.size() > 128u) {
        return false;
    }
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20u || u == 0x7Fu) {
            return false;
        }
    }
    return true;
}

template<std::size_t N>
bool split_tabs(std::string_view line, std::array<std::string_view, N>& f) noexcept {
    std::size_t n = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (n >= f.size()) {
            return false;
        }
        if (tab == std::string_view::npos) {
            f[n++] = line.substr(start);
            break;
        }
        f[n++] = line.substr(start, tab - start);
        start = tab + 1u;
    }
    return n == f.size();
}

std::string_view trim_cr(std::string_view line) noexcept {
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    return line;
}

} // namespace

bool RtlBindings::parse(std::string_view text, RtlBindings& out, std::string& err) {
    out = RtlBindings{};
    bool header_seen = false;
    std::map<std::string_view, bench::d3d::ArRange> ranges;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            nl = text.size();
        }
        const std::string_view line = trim_cr(text.substr(pos, nl - pos));
        pos = nl + 1u;
        if (line.empty()) {
            continue;
        }
        if (line.front() == '#') {
            std::array<std::string_view, 3> fields{};
            if (header_seen && split_tabs(line, fields) && fields[0] == "# range" &&
                printable_field(fields[1]) && (fields[2] == "to" || fields[2] == "downto")) {
                ranges.emplace(fields[1], fields[2] == "to" ? bench::d3d::ArRange::To : bench::d3d::ArRange::Downto);
            }
            std::array<std::string_view, 2> note{};
            if (header_seen && split_tabs(line, note) && printable_field(note[1])) {
                if (note[0] == "# unbound" && out.unbound_.size() < kRtlBindingsMaxRows) {
                    out.unbound_.emplace_back(note[1]);
                } else if (note[0] == "# deadclock" && out.dead_clock_.empty()) {
                    out.dead_clock_.assign(note[1]);
                }
            }
            if (!header_seen) {
                const std::size_t t = line.find("top=");
                if (t != std::string_view::npos) {
                    std::string_view top = line.substr(t + 4u);
                    const std::size_t sp = top.find_first_of(" \t");
                    if (sp != std::string_view::npos) {
                        top = top.substr(0, sp);
                    }
                    if (printable_field(top) && top != "-" && top.size() <= 64u) {
                        out.top_module_.assign(top);
                    }
                }
            }
            continue;
        }
        if (!header_seen) {
            if (line != kRtlBindingsHeader) {
                err = "missing bindings.tsv header";
                out = RtlBindings{};
                return false;
            }
            header_seen = true;
            continue;
        }
        if (out.rows_.size() >= kRtlBindingsMaxRows) {
            ++out.skipped_;
            continue;
        }

        std::array<std::string_view, 7> f{};
        RtlPinBinding b{};
        int inverted = 0;
        if (!split_tabs(line, f) || !printable_field(f[0]) || !printable_field(f[1]) ||
            !printable_field(f[3]) || !parse_int(f[2], 0, 4095, b.index) ||
            !parse_int(f[4], 0, 4095, b.port_bit) || !parse_int(f[6], 0, 1, inverted) ||
            (f[5] != "INPUT" && f[5] != "OUTPUT") || f[3] == "-") {
            ++out.skipped_;
            continue;
        }
        b.ball.assign(f[0]);
        b.signal.assign(f[1]);
        b.port.assign(f[3]);
        if (auto it = ranges.find(f[3]); it != ranges.end()) {
            b.range = it->second;
        }
        b.output = f[5] == "OUTPUT";
        b.inverted = inverted != 0;

        // (signal, index) first; ball lookup only when the signal is unknown.
        Resolved r = resolve_signal(b.signal, b.index);
        const BallEntry* ball = (b.ball == "-") ? nullptr : ball_lookup(b.ball);
        if (!r.ok && ball != nullptr) {
            r = resolve_signal(ball->signal, ball->index);
            if (r.ok) {
                b.signal = ball->signal;
                b.index = ball->index;
            }
        }
        if (!r.ok || (r.must_output && !b.output) || (r.must_input && b.output)) {
            ++out.skipped_;
            continue;
        }
        if (b.ball != "-" && (ball == nullptr || b.signal != ball->signal || b.index != ball->index)) {
            ++out.skipped_; // ball and signal disagree: refuse to guess
            continue;
        }
        if (b.ball == "-" && r.on_board) {
            if (const char* canon = zedboard_ball_for(r.group, r.group == ArPinGroup::Pmod ? b.index : r.pos);
                canon != nullptr && *canon != '\0' && r.group != ArPinGroup::Vga) {
                b.ball = canon;
            }
        }
        b.on_board = r.on_board;
        b.group = r.group;
        b.pos = r.pos;
        b.part_id = r.part_id;

        const bool aggregate = r.group == ArPinGroup::Pmod || r.group == ArPinGroup::Vga;
        const bool dup = std::any_of(out.rows_.begin(), out.rows_.end(), [&](const RtlPinBinding& o) {
            if (!o.on_board || !b.on_board) {
                return o.signal == b.signal && o.index == b.index;
            }
            if (aggregate) {
                return o.signal == b.signal && o.index == b.index;
            }
            return o.group == b.group && o.pos == b.pos;
        });
        if (dup) {
            ++out.skipped_;
            continue;
        }
        out.rows_.push_back(std::move(b));
    }
    if (!header_seen) {
        err = "missing bindings.tsv header";
        out = RtlBindings{};
        return false;
    }
    return true;
}

const RtlPinBinding* RtlBindings::find(ArPinGroup g, int pos) const noexcept {
    for (const RtlPinBinding& b : rows_) {
        if (b.on_board && b.group == g && b.pos == pos) {
            return &b;
        }
    }
    return nullptr;
}

std::size_t RtlBindings::pmod_bay_count(int bay) const noexcept {
    return static_cast<std::size_t>(std::count_if(rows_.begin(), rows_.end(), [&](const RtlPinBinding& b) {
        return b.on_board && b.group == ArPinGroup::Pmod && b.pos == bay;
    }));
}

bool RtlBindings::has_vga() const noexcept {
    return std::any_of(rows_.begin(), rows_.end(), [](const RtlPinBinding& b) {
        return b.on_board && b.group == ArPinGroup::Vga;
    });
}

std::size_t RtlBindings::board_pin_count() const noexcept {
    return static_cast<std::size_t>(std::count_if(rows_.begin(), rows_.end(), [](const RtlPinBinding& b) {
        return b.on_board;
    }));
}

std::string RtlBindings::bit_label(const RtlPinBinding& b) const {
    const int total = static_cast<int>(std::count_if(rows_.begin(), rows_.end(), [&](const RtlPinBinding& o) {
        return o.on_board && o.port == b.port;
    }));
    return bench::d3d::ar_bit_label(b.port, b.port_bit, total, b.range);
}

std::vector<ArPinBit> RtlBindings::pin_bits(bool include_unbound) const {
    std::vector<ArPinBit> bits;
    bits.reserve(rows_.size() + (include_unbound ? 28u : 0u));
    for (const RtlPinBinding& b : rows_) {
        if (!b.on_board) {
            continue;
        }
        ArPinBit p{};
        p.group = b.group;
        p.pos = b.pos;
        p.port = b.port;
        p.port_bit = b.port_bit;
        p.range = b.range;
        p.output = b.output;
        p.vga_sync = b.signal == "vga_hs" || b.signal == "vga_vs";
        bits.push_back(std::move(p));
    }
    if (include_unbound) {
        auto add_unbound = [&](ArPinGroup g, int pos, bool output) {
            const bool bound = std::any_of(rows_.begin(), rows_.end(), [&](const RtlPinBinding& b) {
                return b.on_board && b.group == g && b.pos == pos;
            });
            if (!bound) {
                ArPinBit p{};
                p.group = g;
                p.pos = pos;
                p.output = output;
                bits.push_back(std::move(p));
            }
        };
        for (int i = 0; i < 8; ++i) {
            add_unbound(ArPinGroup::Switch, i, false);
            add_unbound(ArPinGroup::Led, i, true);
        }
        for (int i = 0; i < 5; ++i) {
            add_unbound(ArPinGroup::Button, i, false);
        }
        for (int i = 0; i < 4; ++i) {
            add_unbound(ArPinGroup::Pmod, i, false);
        }
        add_unbound(ArPinGroup::Vga, 0, true);
        add_unbound(ArPinGroup::Clock, 0, false);
    }
    return bits;
}

const char* zedboard_ball_for(ArPinGroup g, int pos) noexcept {
    const char* signal = nullptr;
    switch (g) {
    case ArPinGroup::Switch:
        signal = "switches";
        break;
    case ArPinGroup::Led:
        signal = "leds";
        break;
    case ArPinGroup::Button:
        signal = "buttons";
        break;
    case ArPinGroup::Pmod:
        signal = "pmod"; // pos = pmod bit 0..31 here
        break;
    case ArPinGroup::Clock:
        signal = "clk";
        break;
    case ArPinGroup::Vga:
        return "";
    }
    for (const BallEntry& e : kBalls) {
        if (e.index == pos && signal != nullptr && std::strcmp(e.signal, signal) == 0) {
            return e.ball;
        }
    }
    return "";
}

bool load_rtl_bindings(const std::filesystem::path& path, RtlBindings& out, std::string& err) {
    out = RtlBindings{};
    if (path.empty()) {
        err = "empty --rtl-bindings path";
        return false;
    }
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        err = (errno == ELOOP) ? "refusing to follow a symlink" : std::strerror(errno);
        return false;
    }
    struct FdGuard {
        int fd;
        ~FdGuard() { ::close(fd); }
    } guard{fd};

    struct stat st{};
    if (::fstat(fd, &st) != 0) {
        err = std::strerror(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        err = "not a regular file";
        return false;
    }
    if (st.st_size < 0 || static_cast<unsigned long long>(st.st_size) > kRtlBindingsMaxBytes) {
        err = "file larger than 64 KiB";
        return false;
    }
    std::string text;
    text.resize(static_cast<std::size_t>(st.st_size));
    std::size_t got = 0;
    while (got < text.size()) {
        const ssize_t n = ::read(fd, text.data() + got, text.size() - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = std::strerror(errno);
            return false;
        }
        if (n == 0) {
            break;
        }
        got += static_cast<std::size_t>(n);
    }
    text.resize(got);
    // A file that grew after fstat is rejected rather than silently truncated.
    char extra = 0;
    if (::read(fd, &extra, 1) > 0) {
        err = "file changed while reading";
        return false;
    }
    if (text.find('\0') != std::string::npos) {
        err = "binary content";
        return false;
    }
    return RtlBindings::parse(text, out, err);
}

} // namespace vzlab::bench3d_app
