#include "plugin/host.hpp"
#include "plugin/loader.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/pmod_oled_ext_v1.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <systemc>
#include <vector>

using namespace vzlab;
using namespace vzlab::sim;

namespace {

void check(bool condition, const std::string& msg) {
    if (!condition) {
        throw std::runtime_error("ASSERT FAILED: " + msg);
    }
}

class OledHarness {
public:
    explicit OledHarness(const std::filesystem::path& plugin_path)
        : guard_(4096),
          capture_(false),
          clk_("clk", 0, 1, Pull::none, guard_, capture_),
          reset_n_("reset_n", 1, 1, Pull::none, guard_, capture_),
          mux_(guard_, capture_) {
        constexpr ActorId kDriver = 42u;
        d_reset_ = reset_n_.bind(kDriver, DriveMode::push_pull, Logic::known(0));
        d_cs_ = mux_.bind(PmodHeader::JA, 1, kDriver, DriveMode::push_pull, Logic::known(1));
        d_mosi_ = mux_.bind(PmodHeader::JA, 2, kDriver, DriveMode::push_pull, Logic::known(0));
        d_sclk_ = mux_.bind(PmodHeader::JA, 4, kDriver, DriveMode::push_pull, Logic::known(0));
        d_dc_ = mux_.bind(PmodHeader::JA, 7, kDriver, DriveMode::push_pull, Logic::known(0));
        d_res_ = mux_.bind(PmodHeader::JA, 8, kDriver, DriveMode::push_pull, Logic::known(1));
        d_vbat_ = mux_.bind(PmodHeader::JA, 9, kDriver, DriveMode::push_pull, Logic::known(1));
        d_vdd_ = mux_.bind(PmodHeader::JA, 10, kDriver, DriveMode::push_pull, Logic::known(1));

        host_ = std::make_unique<plugin::Host>(
            "pmod_oled_host", mux_.make_plugin_graph(clk_, reset_n_), 4096u);

        constexpr uint32_t kSub = VZLAB_READ | VZLAB_SUBSCRIBE;
        std::vector<plugin::Grant> grants = {
            {"reset", NetId::reset_n, kSub, VZLAB_PUSH_PULL},
            {"cs", plugin_net_id(PmodHeader::JA, 1), kSub, VZLAB_PUSH_PULL},
            {"mosi", plugin_net_id(PmodHeader::JA, 2), kSub, VZLAB_PUSH_PULL},
            {"sclk", plugin_net_id(PmodHeader::JA, 4), kSub, VZLAB_PUSH_PULL},
            {"dc", plugin_net_id(PmodHeader::JA, 7), kSub, VZLAB_PUSH_PULL},
            {"res", plugin_net_id(PmodHeader::JA, 8), kSub, VZLAB_PUSH_PULL},
            {"vbat", plugin_net_id(PmodHeader::JA, 9), kSub, VZLAB_PUSH_PULL},
            {"vdd", plugin_net_id(PmodHeader::JA, 10), kSub, VZLAB_PUSH_PULL},
        };
        plugin_id_ = host_->add(plugin_path, "", std::move(grants));

        sc_core::sc_start(sc_core::SC_ZERO_TIME);
        host_->cold_start();
    }

    ~OledHarness() {
        if (host_) {
            host_->shutdown();
        }
    }

    void step(uint64_t ps = 10u) {
        sc_core::sc_start(static_cast<double>(ps), sc_core::SC_PS);
    }

    void set_reset(bool high) {
        reset_n_.drive(d_reset_, kDriver_, Logic::known(high ? 1u : 0u));
        step();
    }

    void set_vdd_n(bool high) {
        mux_.drive(PmodHeader::JA, 10, d_vdd_, kDriver_, Logic::known(high ? 1u : 0u));
        step();
    }

    void set_vdd_n_raw(Logic v) {
        mux_.drive(PmodHeader::JA, 10, d_vdd_, kDriver_, v);
        step();
    }

    void spi_sclk_1_x_1_probe(uint8_t byte) {
        mux_.drive(PmodHeader::JA, 7, d_dc_, kDriver_, Logic::known(0u));
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
        mux_.drive(PmodHeader::JA, 1, d_cs_, kDriver_, Logic::known(0u));
        step();

        /* Shift first 7 bits, leaving SCLK=1 after the 7th rising edge */
        for (int bit = 7; bit >= 1; --bit) {
            const uint64_t b = (byte >> bit) & 1u;
            mux_.drive(PmodHeader::JA, 2, d_mosi_, kDriver_, Logic::known(b));
            mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
            step();
            mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(1u));
            step();
        }
        /* Drive SCLK 1 -> X -> 1 with LSB ready on MOSI: must NOT manufacture an 8th rising edge
         * and must invalidate the partial 7-bit shift byte. */
        mux_.drive(PmodHeader::JA, 2, d_mosi_, kDriver_, Logic::known(byte & 1u));
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::unknown());
        step();
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(1u));
        step();
        /* Even a subsequent clean 0 -> 1 edge must not complete the invalidated partial byte */
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
        step();
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(1u));
        step();
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
        mux_.drive(PmodHeader::JA, 1, d_cs_, kDriver_, Logic::known(1u));
        step();
    }

    void set_vbat_n(bool high) {
        mux_.drive(PmodHeader::JA, 9, d_vbat_, kDriver_, Logic::known(high ? 1u : 0u));
        step();
    }

    void set_res_n(bool high) {
        mux_.drive(PmodHeader::JA, 8, d_res_, kDriver_, Logic::known(high ? 1u : 0u));
        step();
    }

    void pulse_res_n() {
        set_res_n(false);
        set_res_n(true);
    }

    void valid_power_on() {
        set_reset(true);
        set_vdd_n(false);
        pulse_res_n();
        set_vbat_n(false);
    }

    void spi_write_bytes(std::span<const uint8_t> bytes, bool is_data) {
        mux_.drive(PmodHeader::JA, 7, d_dc_, kDriver_, Logic::known(is_data ? 1u : 0u));
        mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
        mux_.drive(PmodHeader::JA, 1, d_cs_, kDriver_, Logic::known(0u));
        step();

        for (uint8_t byte : bytes) {
            for (int bit = 7; bit >= 0; --bit) {
                const uint64_t b = (byte >> bit) & 1u;
                mux_.drive(PmodHeader::JA, 2, d_mosi_, kDriver_, Logic::known(b));
                mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
                step();
                mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(1u));
                step();
                mux_.drive(PmodHeader::JA, 4, d_sclk_, kDriver_, Logic::known(0u));
                step();
            }
        }

        mux_.drive(PmodHeader::JA, 1, d_cs_, kDriver_, Logic::known(1u));
        step();
    }

    void send_cmd(uint8_t b0) {
        const std::array<uint8_t, 1> buf{b0};
        spi_write_bytes(buf, false);
    }

    void send_cmd(uint8_t b0, uint8_t b1) {
        const std::array<uint8_t, 2> buf{b0, b1};
        spi_write_bytes(buf, false);
    }

    void send_cmd(uint8_t b0, uint8_t b1, uint8_t b2) {
        const std::array<uint8_t, 3> buf{b0, b1, b2};
        spi_write_bytes(buf, false);
    }

    void send_data(uint8_t b0) {
        const std::array<uint8_t, 1> buf{b0};
        spi_write_bytes(buf, true);
    }

    void send_data_burst(std::span<const uint8_t> data) {
        spi_write_bytes(data, true);
    }

    vzlab_pmod_oled_state_v1 read_state() const {
        const auto* ext = static_cast<const vzlab_pmod_oled_ext_v1*>(
            host_->library(plugin_id_).extension(VZLAB_PMOD_OLED_EXT_V1));
        check(ext != nullptr, "OLED state extension must be present");
        check(ext->struct_bytes >= sizeof(vzlab_pmod_oled_ext_v1), "OLED ext struct_bytes valid");
        check(ext->abi_major == 1u, "OLED ext abi_major == 1");
        check(ext->read_state != nullptr, "OLED ext read_state non-null");

        vzlab_pmod_oled_state_v1 st{};
        st.struct_bytes = sizeof(st);
        const vzlab_status rc = ext->read_state(host_->instance(plugin_id_), &st);
        check(rc == VZLAB_OK, "read_state returned VZLAB_OK");
        return st;
    }

    const plugin::Host& host() const { return *host_; }

private:
    static constexpr ActorId kDriver_ = 42u;
    ActivityGuard guard_;
    Capture capture_;
    Net clk_;
    Net reset_n_;
    PmodMux mux_;
    std::unique_ptr<plugin::Host> host_;
    size_t plugin_id_{0};

    DriverHandle d_reset_{0};
    DriverHandle d_cs_{0};
    DriverHandle d_mosi_{0};
    DriverHandle d_sclk_{0};
    DriverHandle d_dc_{0};
    DriverHandle d_res_{0};
    DriverHandle d_vbat_{0};
    DriverHandle d_vdd_{0};
};

void test_oled_spi_commands(const std::filesystem::path& plugin_path) {
    OledHarness h(plugin_path);
    h.valid_power_on();

    {
        const auto st = h.read_state();
        check(st.width == VZLAB_OLED_WIDTH && st.height == VZLAB_OLED_HEIGHT, "dimensions 128x32");
        check(st.display_on == 0u, "initial display_on == 0");
        check(st.inverted == 0u, "initial inverted == 0");
        check(st.entire_on == 0u, "initial entire_on == 0");
        check(st.contrast == 0x7Fu, "initial contrast == 0x7F");
        check(st.addr_mode == 2u, "initial addr_mode == 2 (Page)");
        check(st.vdd_on == 1u && st.vbat_on == 1u, "power rails VDD & VBAT on");
        check(st.charge_pump == 0u, "initial charge_pump == 0");
        check(st.power_seq_faults == 0u && st.fault_count == 0u, "zero power sequence faults");
    }

    // SSD1306 initialization sequence
    h.send_cmd(0xAEu);          // Display OFF
    h.send_cmd(0xD5u, 0x80u);   // Clock divide
    h.send_cmd(0xA8u, 0x1Fu);   // Multiplex ratio 32
    h.send_cmd(0xD3u, 0x02u);   // Display offset = 2
    h.send_cmd(0x41u);          // Start line = 1
    h.send_cmd(0x8Du, 0x14u);   // Charge pump ON
    h.send_cmd(0xA1u);          // Segment remap (logical col 0 -> physical col 127)
    h.send_cmd(0xC8u);          // COM scan dec
    h.send_cmd(0xDAu, 0x02u);   // COM pins
    h.send_cmd(0x81u, 0xCFu);   // Contrast = 0xCF
    h.send_cmd(0xD9u, 0xF1u);   // Precharge
    h.send_cmd(0xDBu, 0x40u);   // VCOMH
    h.send_cmd(0xE3u);          // NOP
    h.send_cmd(0xA7u);          // Inverse display
    h.send_cmd(0xA5u);          // Entire display ON
    h.send_cmd(0xAFu);          // Display ON

    // Write marker byte to GDDRAM logical page 0 col 0 under 0xA1 segment remap
    h.send_cmd(0xB0u);
    h.send_cmd(0x00u);
    h.send_cmd(0x10u);
    h.send_data(0xA5u);

    uint64_t seq_before_res = 0;
    {
        const auto st = h.read_state();
        check(st.display_on == 1u, "display_on == 1 after 0xAF");
        check(st.charge_pump == 1u, "charge_pump == 1 after 0x8D 0x14");
        check(st.contrast == 0xCFu, "contrast == 0xCF after 0x81 0xCF");
        check(st.inverted == 1u, "inverted == 1 after 0xA7");
        check(st.entire_on == 1u, "entire_on == 1 after 0xA5");
        check(st.start_line == 1u, "start_line == 1 after 0x41");
        check(st.com_scan_desc == 1u, "com_scan_desc == 1 after 0xC8");
        check(st.display_offset == 2u, "display_offset == 2 after 0xD3 0x02");
        check(st.seg_remap == 1u, "seg_remap == 1 after 0xA1");
        check(st.frame_seq > 0u, "frame_seq incremented on visual commands");
        check(st.gddram[127] == 0xA5u, "0xA1 segment remap writes logical col 0 to GDDRAM[127]");
        check(st.gddram[0] == 0x00u, "GDDRAM[0] untouched when 0xA1 remaps col 0 to col 127");
        seq_before_res = st.frame_seq;
    }

    // Switching back to 0xA0 does not retroactively remap existing GDDRAM bytes
    h.send_cmd(0xA0u);
    h.send_cmd(0xB0u);
    h.send_cmd(0x00u);
    h.send_cmd(0x10u);
    h.send_data(0x3Cu);
    {
        const auto st = h.read_state();
        check(st.seg_remap == 0u, "seg_remap == 0 after 0xA0");
        check(st.gddram[127] == 0xA5u, "existing GDDRAM[127] preserved after 0xA0");
        check(st.gddram[0] == 0x3Cu, "0xA0 writes logical col 0 to GDDRAM[0]");
        seq_before_res = st.frame_seq;
    }

    // Active-low RES# resets controller registers while preserving GDDRAM
    h.pulse_res_n();
    {
        const auto st = h.read_state();
        check(st.display_on == 0u, "RES# resets display_on == 0");
        check(st.inverted == 0u, "RES# resets inverted == 0");
        check(st.entire_on == 0u, "RES# resets entire_on == 0");
        check(st.contrast == 0x7Fu, "RES# resets contrast == 0x7F");
        check(st.charge_pump == 0u, "RES# resets charge_pump == 0");
        check(st.start_line == 0u, "RES# resets start_line == 0");
        check(st.com_scan_desc == 0u, "RES# resets com_scan_desc == 0");
        check(st.display_offset == 0u, "RES# resets display_offset == 0");
        check(st.seg_remap == 0u, "RES# resets seg_remap == 0");
        check(st.addr_mode == 2u, "RES# resets addr_mode == 2");
        check(st.page == 0u && st.col == 0u, "RES# resets page/col to 0");
        check(st.frame_seq > seq_before_res, "RES# increments frame_seq when visual state changes");
        check(st.gddram[0] == 0x3Cu && st.gddram[127] == 0xA5u, "RES# preserves GDDRAM contents");
        check(st.power_seq_faults == 0u && st.fault_count == 0u, "still zero power faults");
    }

    // 1 -> X -> 1 on SCLK must not manufacture a rising edge and must invalidate partial shift
    h.spi_sclk_1_x_1_probe(0xAFu);
    check(h.read_state().display_on == 0u, "1 -> X -> 1 on SCLK neither fabricates edge nor completes partial byte");
    h.send_cmd(0xAFu);
    check(h.read_state().display_on == 1u, "clean 0xAF command succeeds after SCLK unknown recovery");
}

void test_oled_gddram_page_mode(const std::filesystem::path& plugin_path) {
    OledHarness h(plugin_path);
    h.valid_power_on();

    h.send_cmd(0x20u, 0x02u); // Page addressing mode
    h.send_cmd(0xAFu);

    std::array<uint8_t, VZLAB_OLED_GDDRAM_BYTES> expected{};
    for (uint32_t p = 0; p < VZLAB_OLED_PAGES; ++p) {
        h.send_cmd(static_cast<uint8_t>(0xB0u | p));
        h.send_cmd(0x00u);
        h.send_cmd(0x10u);

        std::array<uint8_t, VZLAB_OLED_WIDTH> row{};
        for (uint32_t c = 0; c < VZLAB_OLED_WIDTH; ++c) {
            const uint8_t val = static_cast<uint8_t>(((p + 1u) * 37u + c * 3u) ^ 0x5Au);
            row[c] = val;
            expected[p * VZLAB_OLED_WIDTH + c] = val;
        }
        h.send_data_burst(row);
    }

    // Verify page-mode wrap from col 127 -> col 0 stays on the same page (page 3)
    h.send_cmd(0xB3u);
    h.send_cmd(0x0Fu); // low nibble 0xF
    h.send_cmd(0x17u); // high nibble 0x7 -> col = 0x7F (127)
    const std::array<uint8_t, 2> wrap_bytes{0xDEu, 0xADu};
    h.send_data_burst(wrap_bytes);
    expected[3u * VZLAB_OLED_WIDTH + 127u] = 0xDEu;
    expected[3u * VZLAB_OLED_WIDTH + 0u] = 0xADu;

    // Verify explicit column nibble positioning and LSB-top vertical pixel bit layout
    // Page 2 covers y=16..23: bit 0 is y=16 (top), bit 7 is y=23 (bottom).
    h.send_cmd(0xB2u);
    h.send_cmd(0x05u); // low nibble 5
    h.send_cmd(0x13u); // high nibble 3 -> col = 0x35 = 53
    h.send_data(0x81u); // pixels y=16 and y=23 ON, y=17..22 OFF
    expected[2u * VZLAB_OLED_WIDTH + 53u] = 0x81u;

    const auto st = h.read_state();
    check(st.addr_mode == 2u, "page mode active");
    check(st.page == 2u && st.col == 54u, "cursor advanced to page 2 col 54");
    for (std::size_t i = 0; i < VZLAB_OLED_GDDRAM_BYTES; ++i) {
        check(st.gddram[i] == expected[i], "GDDRAM byte mismatch at index " + std::to_string(i));
    }

    auto pixel = [&](uint32_t x, uint32_t y) -> bool {
        return ((st.gddram[(y / 8u) * VZLAB_OLED_WIDTH + x] >> (y % 8u)) & 1u) != 0u;
    };
    check(pixel(53u, 16u), "LSB bit 0 maps to top pixel y=16 of page 2");
    check(!pixel(53u, 17u) && !pixel(53u, 22u), "middle bits of 0x81 are OFF");
    check(pixel(53u, 23u), "MSB bit 7 maps to bottom pixel y=23 of page 2");
}

void test_oled_gddram_horiz_vert(const std::filesystem::path& plugin_path) {
    OledHarness h(plugin_path);
    h.valid_power_on();

    // 1. Horizontal mode (0x20 0x00) with col window [10..12] and page window [1..2]
    h.send_cmd(0x20u, 0x00u);
    h.send_cmd(0x21u, 10u, 12u);
    h.send_cmd(0x22u, 1u, 2u);

    const std::array<uint8_t, 7> horiz_bytes{0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u};
    h.send_data_burst(horiz_bytes);

    {
        const auto st = h.read_state();
        check(st.addr_mode == 0u, "horizontal mode active");
        check(st.page == 1u && st.col == 11u, "horizontal wrap cursor at (page=1, col=11)");
        check(st.gddram[1u * 128u + 10u] == 0x77u, "horiz (1,10) wrapped overwrite == 0x77");
        check(st.gddram[1u * 128u + 11u] == 0x22u, "horiz (1,11) == 0x22");
        check(st.gddram[1u * 128u + 12u] == 0x33u, "horiz (1,12) == 0x33");
        check(st.gddram[2u * 128u + 10u] == 0x44u, "horiz (2,10) == 0x44");
        check(st.gddram[2u * 128u + 11u] == 0x55u, "horiz (2,11) == 0x55");
        check(st.gddram[2u * 128u + 12u] == 0x66u, "horiz (2,12) == 0x66");
        check(st.gddram[1u * 128u + 9u] == 0x00u && st.gddram[1u * 128u + 13u] == 0x00u,
              "horiz neighbors untouched");
        check(st.gddram[0u * 128u + 10u] == 0x00u && st.gddram[3u * 128u + 10u] == 0x00u,
              "horiz page neighbors untouched");
    }

    // 2. Vertical mode (0x20 0x01) with col window [20..22] and page window [1..2]
    h.send_cmd(0x20u, 0x01u);
    h.send_cmd(0x21u, 20u, 22u);
    h.send_cmd(0x22u, 1u, 2u);

    const std::array<uint8_t, 7> vert_bytes{0xA1u, 0xA2u, 0xA3u, 0xA4u, 0xA5u, 0xA6u, 0xA7u};
    h.send_data_burst(vert_bytes);

    {
        const auto st = h.read_state();
        check(st.addr_mode == 1u, "vertical mode active");
        check(st.page == 2u && st.col == 20u, "vertical wrap cursor at (page=2, col=20)");
        check(st.gddram[1u * 128u + 20u] == 0xA7u, "vert (1,20) wrapped overwrite == 0xA7");
        check(st.gddram[2u * 128u + 20u] == 0xA2u, "vert (2,20) == 0xA2");
        check(st.gddram[1u * 128u + 21u] == 0xA3u, "vert (1,21) == 0xA3");
        check(st.gddram[2u * 128u + 21u] == 0xA4u, "vert (2,21) == 0xA4");
        check(st.gddram[1u * 128u + 22u] == 0xA5u, "vert (1,22) == 0xA5");
        check(st.gddram[2u * 128u + 22u] == 0xA6u, "vert (2,22) == 0xA6");
        check(st.gddram[1u * 128u + 19u] == 0x00u && st.gddram[1u * 128u + 23u] == 0x00u,
              "vert neighbors untouched");
    }

    // 3. Unknown addressing mode clamps to Page (2)
    h.send_cmd(0x20u, 0x03u);
    check(h.read_state().addr_mode == 2u, "unknown addr mode 3 clamps to Page (2)");
}

void test_oled_power_sequence(const std::filesystem::path& plugin_path) {
    OledHarness h(plugin_path);
    h.set_reset(true);

    // (a) Valid power-on (VDD# low -> VBAT# low) and valid power-off (VBAT# high -> VDD# high)
    h.set_vdd_n(false);
    h.set_vbat_n(false);
    {
        const auto st = h.read_state();
        check(st.vdd_on == 1u && st.vbat_on == 1u, "valid power-on rails active");
        check(st.power_seq_faults == 0u && st.fault_count == 0u, "no fault on valid power-on");
    }
    // Unknown VDD# while powered must be ignored (not treated as shutdown or fault)
    h.set_vdd_n_raw(Logic::unknown());
    {
        const auto st = h.read_state();
        check(st.vdd_on == 1u && st.vbat_on == 1u, "unknown VDD# preserves rail state");
        check(st.power_seq_faults == 0u && st.fault_count == 0u, "unknown VDD# causes zero power faults");
        check(h.host().publications().empty(), "unknown VDD# emits zero publications");
    }
    h.set_vdd_n(false);
    h.set_vbat_n(true);
    h.set_vdd_n(true);
    {
        const auto st = h.read_state();
        check(st.vdd_on == 0u && st.vbat_on == 0u, "valid power-off rails off");
        check(st.power_seq_faults == 0u && st.fault_count == 0u, "no fault on valid power-off");
        check(h.host().publications().empty(), "zero publications after valid power cycles");
    }

    // (b) Fault: VBAT# asserted low before VDD#
    h.set_vbat_n(false);
    {
        const auto st = h.read_state();
        check((st.power_seq_faults & VZLAB_OLED_FAULT_VBAT_BEFORE_VDD) != 0u,
              "VZLAB_OLED_FAULT_VBAT_BEFORE_VDD latched");
        check((st.power_seq_faults & VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT) == 0u,
              "power-off fault not yet set");
        check(st.fault_count == 1u, "fault_count == 1");

        const auto pubs = h.host().publications();
        check(pubs.size() == 1u, "one fault message published");
        check(pubs[0].message.type == 1u, "fault message type == 1");
        check(pubs[0].message.flags == 0u, "fault message flags == 0");
        check(pubs[0].message.cookie == VZLAB_OLED_FAULT_VBAT_BEFORE_VDD,
              "fault message cookie == VBAT_BEFORE_VDD");
        check(pubs[0].message.value.u64 == 1u && pubs[0].message.value.words[0] == 1u,
              "fault message value == fault_count (1)");
    }
    h.set_vbat_n(true);

    // (c) Fault: VDD# deasserted high before VBAT#
    h.set_vdd_n(false);
    h.set_vbat_n(false);
    h.set_vdd_n(true);
    {
        const auto st = h.read_state();
        check((st.power_seq_faults & VZLAB_OLED_FAULT_VBAT_BEFORE_VDD) != 0u,
              "first fault remains latched");
        check((st.power_seq_faults & VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT) != 0u,
              "VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT latched");
        check(st.fault_count == 2u, "fault_count == 2");

        const auto pubs = h.host().publications();
        check(pubs.size() == 2u, "two fault messages published");
        check(pubs[1].message.type == 1u, "second fault message type == 1");
        check(pubs[1].message.cookie == VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT,
              "second fault message cookie == VDD_OFF_BEFORE_VBAT");
        check(pubs[1].message.value.u64 == 2u, "second fault message value == 2");
    }

    // RES# pulse preserves latched power sequence faults
    h.set_vbat_n(true);
    h.pulse_res_n();
    {
        const auto st = h.read_state();
        check(st.power_seq_faults ==
                  (VZLAB_OLED_FAULT_VBAT_BEFORE_VDD | VZLAB_OLED_FAULT_VDD_OFF_BEFORE_VBAT),
              "RES# preserves latched power_seq_faults");
        check(st.fault_count == 2u, "RES# preserves fault_count");
    }
}

vzlab_status stub_resolve(void*, const char*, uint32_t, uint32_t, vzlab_pin* out) {
    static uint64_t next_pin = 100u;
    *out = next_pin++;
    return VZLAB_OK;
}
vzlab_status stub_bind(void*, const char*, uint32_t, uint32_t, vzlab_driver*) {
    return VZLAB_E_RIGHTS;
}
vzlab_status stub_read(void*, vzlab_pin, vzlab_logic64* out) {
    *out = {1u, 0u, 0u, 1u, 0u};
    return VZLAB_OK;
}
vzlab_status stub_drive(void*, vzlab_driver, const vzlab_logic64*) { return VZLAB_E_RIGHTS; }
vzlab_status stub_timer_set(void*, uint64_t, uint64_t) { return VZLAB_E_RIGHTS; }
vzlab_status stub_timer_cancel(void*, uint64_t) { return VZLAB_E_RIGHTS; }
vzlab_status stub_publish(void*, const vzlab_message*) { return VZLAB_OK; }

void test_oled_plugin_abi_isolation(const std::filesystem::path& plugin_path) {
    plugin::Library lib(plugin_path);
    const auto& api = lib.api();

    check(std::string_view(api.identity) == "vzlab.pmod.oled/1",
          "plugin identity == vzlab.pmod.oled/1");
    check(lib.extension("unknown") == nullptr, "unknown extension returns nullptr");
    check(lib.extension(nullptr) == nullptr, "null extension name returns nullptr");

    const auto* ext = static_cast<const vzlab_pmod_oled_ext_v1*>(
        lib.extension(VZLAB_PMOD_OLED_EXT_V1));
    check(ext != nullptr, "OLED extension discovered");
    check(ext->struct_bytes == sizeof(vzlab_pmod_oled_ext_v1), "ext struct_bytes matches");
    check(ext->abi_major == 1u, "ext abi_major == 1");
    check(ext->read_state != nullptr, "ext read_state non-null");

    vzlab_host_v1 good_host{
        VZLAB_HEADER(vzlab_host_v1),
        nullptr,
        stub_resolve,
        stub_bind,
        stub_read,
        stub_drive,
        stub_timer_set,
        stub_timer_cancel,
        stub_publish,
        nullptr
    };
    vzlab_instance_v1 good_desc{VZLAB_HEADER(vzlab_instance_v1), 1u, ""};

    void* inst = reinterpret_cast<void*>(0x1234);
    check(api.create(nullptr, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
          "create rejects null host with VZLAB_E_ABI");
    inst = reinterpret_cast<void*>(0x1234);
    check(api.create(&good_host, nullptr, &inst) == VZLAB_E_ABI && inst == nullptr,
          "create rejects null descriptor with VZLAB_E_ABI");
    check(api.create(&good_host, &good_desc, nullptr) == VZLAB_E_ABI,
          "create rejects null out with VZLAB_E_ABI");

    {
        vzlab_host_v1 bad = good_host;
        bad.header.abi_major = 2u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&bad, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects bad host abi_major");
    }
    {
        vzlab_host_v1 bad = good_host;
        bad.header.struct_bytes = VZLAB_HOST_REQUIRED_BYTES - 1u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&bad, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects truncated host struct_bytes");
    }
    {
        vzlab_host_v1 bad = good_host;
        bad.header.flags = 1u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&bad, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects non-zero host flags");
    }
    {
        vzlab_instance_v1 bad = good_desc;
        bad.header.abi_major = 99u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&good_host, &bad, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects bad descriptor abi_major");
    }
    {
        vzlab_instance_v1 bad = good_desc;
        bad.header.struct_bytes = sizeof(vzlab_instance_v1) - 1u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&good_host, &bad, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects truncated descriptor struct_bytes");
    }
    {
        vzlab_instance_v1 bad = good_desc;
        bad.header.flags = 1u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&good_host, &bad, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects non-zero descriptor flags");
    }

    // Create a valid instance to test dispatch() and read_state() ABI checks
    check(api.create(&good_host, &good_desc, &inst) == VZLAB_OK && inst != nullptr,
          "create succeeds with valid ABI tables");
    check(api.connect(inst) == VZLAB_OK, "connect succeeds with stub host");

    {
        vzlab_pmod_oled_state_v1 bad_st{};
        bad_st.struct_bytes = 4u;
        check(ext->read_state(inst, &bad_st) == VZLAB_E_ABI,
              "read_state rejects truncated struct_bytes with VZLAB_E_ABI");
        check(ext->read_state(inst, nullptr) == VZLAB_E_ARGUMENT,
              "read_state rejects null out with VZLAB_E_ARGUMENT");
    }

    alignas(8) vzlab_event ev{};
    ev.kind = VZLAB_EVENT_PIN;
    ev.flags = 0u;
    ev.target = 0xDEADBEEFULL; // unknown pin handle

    vzlab_batch_v1 good_batch{
        VZLAB_HEADER(vzlab_batch_v1),
        &ev,
        1u,
        sizeof(vzlab_event)
    };

    check(api.dispatch(inst, nullptr) == VZLAB_E_ABI, "dispatch rejects null batch");
    {
        vzlab_batch_v1 bad = good_batch;
        bad.header.abi_major = 2u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects bad abi_major");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.header.struct_bytes = sizeof(vzlab_batch_v1) - 4u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects truncated struct_bytes");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.header.flags = 1u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects non-zero header flags");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.stride = sizeof(vzlab_event) - 8u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects small stride");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.stride = sizeof(vzlab_event) + 4u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects non-8-byte stride");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.count = 4097u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects count > 4096");
    }
    {
        vzlab_batch_v1 bad = good_batch;
        bad.events = nullptr;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects null events with count > 0");
    }
    {
        alignas(8) unsigned char unaligned_buf[sizeof(vzlab_event) + 8u]{};
        vzlab_batch_v1 bad = good_batch;
        bad.events = unaligned_buf + 1u;
        check(api.dispatch(inst, &bad) == VZLAB_E_ABI, "dispatch rejects misaligned events pointer");
    }
    {
        // Unknown target -> VZLAB_E_ARGUMENT
        check(api.dispatch(inst, &good_batch) == VZLAB_E_ARGUMENT,
              "dispatch rejects unknown event target");
    }
    {
        vzlab_event timer_ev{};
        timer_ev.kind = VZLAB_EVENT_TIMER;
        vzlab_batch_v1 bad = good_batch;
        bad.events = &timer_ev;
        check(api.dispatch(inst, &bad) == VZLAB_E_ARGUMENT,
              "dispatch rejects unsupported timer event kind");
    }
    {
        vzlab_event flag_ev{};
        flag_ev.kind = VZLAB_EVENT_PIN;
        flag_ev.flags = 1u;
        vzlab_batch_v1 bad = good_batch;
        bad.events = &flag_ev;
        check(api.dispatch(inst, &bad) == VZLAB_E_ARGUMENT,
              "dispatch rejects non-zero event flags");
    }

    api.destroy(inst);
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        std::filesystem::path plugin_path;
        std::string test_case;

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--plugin" && i + 1 < argc) {
                plugin_path = argv[++i];
            } else if (arg == "--case" && i + 1 < argc) {
                test_case = argv[++i];
            } else {
                throw std::runtime_error("unexpected argument: " + arg);
            }
        }
        check(!plugin_path.empty() && !test_case.empty(),
              "usage: vzlab-pmod-oled-tests --plugin PATH --case CASE");

        if (test_case == "oled-spi-commands") {
            test_oled_spi_commands(plugin_path);
        } else if (test_case == "oled-gddram-page-mode") {
            test_oled_gddram_page_mode(plugin_path);
        } else if (test_case == "oled-gddram-horiz-vert") {
            test_oled_gddram_horiz_vert(plugin_path);
        } else if (test_case == "oled-power-sequence") {
            test_oled_power_sequence(plugin_path);
        } else if (test_case == "oled-plugin-abi-isolation") {
            test_oled_plugin_abi_isolation(plugin_path);
        } else {
            throw std::runtime_error("unknown pmod oled test case: " + test_case);
        }

        std::cout << "PASS pmod." << test_case << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL pmod: " << e.what() << '\n';
        return 1;
    }
}
