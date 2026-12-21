#pragma once

// Student RTL pin bindings for the 3D bench (`--rtl-bindings PATH`).
//
// tools/user_rtl.py writes `bindings.tsv` next to the compiled model; scripts/lab.py forwards
// it. Format (UTF-8, '#' comment lines, then one exact header line, then one row per bit):
//
//   # vzlab-rtl-bindings v1 top=counter_top
//   ball  signal  index  port_orig  port_bit  direction  inverted
//   # range<TAB>sw<TAB>to   (optional vector direction, to or downto)
//   F22   switches 0     en         0         INPUT      0
//   # unbound<TAB>btn_x   (optional: an input without a board pin, held low)
//   # deadclock<TAB>clk_x (optional: an input named like a clock that is not on the clock pin)
//
// `ball` is "-" when the bit is bound by naming convention instead of an explicit XDC ball.
// The file is read through a strict, size-capped, no-follow loader; malformed rows are skipped.
// Nothing here touches the IPC wire format: the labels are purely presentational.

#include "bench/3d/label_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

inline constexpr std::size_t kRtlBindingsMaxBytes = 65536u;
inline constexpr std::size_t kRtlBindingsMaxRows = 256u;
inline constexpr std::string_view kRtlBindingsHeader =
    "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted";

// One TSV row resolved onto a canonical ZedBoard component.
struct RtlPinBinding {
    std::string ball{};   // "F22"; "-" when bound by convention
    std::string signal{}; // switches | leds | buttons | pmod | vga_r/g/b/hs/vs | clk | reset_n
    int index{0};
    std::string port{}; // RTL port name (port_orig)
    int port_bit{0}; // Declared RTL index
    bench::d3d::ArRange range{bench::d3d::ArRange::Unspecified};
    bool output{false};
    bool inverted{false};
    bool on_board{false}; // false for signals without a board pin (reset_n)
    bench::d3d::ArPinGroup group{bench::d3d::ArPinGroup::Switch};
    int pos{0};           // SW / LD / BTN bit, Pmod bay, or 0 (VGA, clock)
    uint32_t part_id{0u}; // board_model.hpp PartId (0 = none)
};

class RtlBindings {
public:
    // Parses TSV text. Returns false (and sets err) only when the header is missing; rows that
    // fail validation are skipped and counted in skipped_rows().
    static bool parse(std::string_view text, RtlBindings& out, std::string& err);

    bool empty() const noexcept { return rows_.empty(); }
    std::size_t size() const noexcept { return rows_.size(); }
    const std::vector<RtlPinBinding>& rows() const noexcept { return rows_; }
    const std::string& top_module() const noexcept { return top_module_; }
    std::size_t skipped_rows() const noexcept { return skipped_; }
    // Inputs the board does not drive; `dead_clock()` is the one that looks like the clock ("" = fine).
    const std::vector<std::string>& unbound_inputs() const noexcept { return unbound_; }
    const std::string& dead_clock() const noexcept { return dead_clock_; }

    const RtlPinBinding* find(bench::d3d::ArPinGroup g, int pos) const noexcept;
    const RtlPinBinding* switch_bit(int bit) const noexcept { return find(bench::d3d::ArPinGroup::Switch, bit); }
    const RtlPinBinding* led_bit(int bit) const noexcept { return find(bench::d3d::ArPinGroup::Led, bit); }
    const RtlPinBinding* button_bit(int bit) const noexcept { return find(bench::d3d::ArPinGroup::Button, bit); }
    const RtlPinBinding* clock() const noexcept { return find(bench::d3d::ArPinGroup::Clock, 0); }
    std::size_t pmod_bay_count(int bay) const noexcept;
    bool has_vga() const noexcept;
    std::size_t board_pin_count() const noexcept;

    // Concise label for one bound bit ("en", "led(3)").
    std::string bit_label(const RtlPinBinding& b) const;
    // Board pins for bus inference; `include_unbound` adds every unbound SW / LD / BTN / Pmod
    // bay / J10 / clock pin (the "All" label mode).
    std::vector<bench::d3d::ArPinBit> pin_bits(bool include_unbound) const;

private:
    std::vector<RtlPinBinding> rows_{};
    std::string top_module_{};
    std::vector<std::string> unbound_{};
    std::string dead_clock_{};
    std::size_t skipped_{0u};
};

// Strict loader: O_NOFOLLOW | O_NONBLOCK, regular files only, <= kRtlBindingsMaxBytes.
bool load_rtl_bindings(const std::filesystem::path& path, RtlBindings& out, std::string& err);

// ZedBoard ball for a board pin ("F22"), or "" when unknown.
const char* zedboard_ball_for(bench::d3d::ArPinGroup g, int pos) noexcept;

} // namespace vzlab::bench3d_app
