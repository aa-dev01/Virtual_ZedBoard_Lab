#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/capture.hpp"
#include "trace/decoder.hpp"
#include "bench/waveform.hpp"
#include <systemc>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
#include "spi/engine.hpp"
#include "i2c/engine.hpp"
#include "spi_registers.h"
#include "i2c_registers.h"
#include <tlm_utils/simple_initiator_socket.h>
#endif

using vzlab::ipc::Error;
using namespace vzlab::trace;

namespace {

void check(bool cond, const std::string& msg) {
    if (!cond) {
        throw Error("ASSERT " + msg);
    }
}

vzlab::ipc::EventSlot make_slot(uint64_t t, uint64_t seq, uint32_t net,
                                uint64_t bits, uint64_t x = 0, uint64_t z = 0, uint32_t flags = 0) {
    vzlab::ipc::EventSlot s{};
    s.time_ps = t;
    s.sequence = seq;
    s.net_id = net;
    s.flags = flags;
    s.value.bits = bits;
    s.value.x = x;
    s.value.z = z;
    return s;
}

// -----------------------------------------------------------------------------
// Test 1: SPI Mode 0 and X/Z Hazards
// -----------------------------------------------------------------------------
void test_spi_mode0_and_xz_hazards() {
    std::vector<vzlab::ipc::EventSlot> events;
    uint64_t seq = 1;

    // Normal 8-bit SPI mode 0 transfer: MOSI = 0x9F (10011111), MISO = 0xEF (11101111)
    // SCLK net 21, CS_N net 22, MOSI net 23, MISO net 24.
    // CS# falling at 1000 ps
    events.push_back(make_slot(1000, seq++, 22, 0));

    const uint8_t mosi_byte = 0x9F;
    const uint8_t miso_byte = 0xEF;

    for (int i = 0; i < 8; ++i) {
        const uint64_t mosi_bit = (mosi_byte >> (7 - i)) & 1;
        const uint64_t miso_bit = (miso_byte >> (7 - i)) & 1;
        const uint64_t t_data = 2000 + i * 2000;
        const uint64_t t_rise = 2500 + i * 2000;
        const uint64_t t_fall = 3500 + i * 2000;

        events.push_back(make_slot(t_data, seq++, 23, mosi_bit));
        events.push_back(make_slot(t_data, seq++, 24, miso_bit));
        events.push_back(make_slot(t_rise, seq++, 21, 1));
        events.push_back(make_slot(t_fall, seq++, 21, 0));
    }

    // CS# rising at 18000 ps
    events.push_back(make_slot(18000, seq++, 22, 1));

    SpiDecodeConfig cfg;
    auto annotations = decode_spi(events, cfg);
    check(annotations.size() == 3, "normal SPI mode 0 annotation count == 3");
    check(annotations[0].kind == DecodeEventKind::spi_frame_start, "ann[0] is frame start");
    check(annotations[1].kind == DecodeEventKind::spi_byte, "ann[1] is spi byte");
    check(annotations[1].primary_byte == 0x9F, "ann[1] primary MOSI byte is 0x9F");
    check(annotations[1].secondary_byte == 0xEF, "ann[1] secondary MISO byte is 0xEF");
    check(!annotations[1].has_unknown_x && !annotations[1].has_high_z, "ann[1] no X/Z hazards");
    check(annotations[1].label.find("MOSI:0x9F MISO:0xEF") != std::string::npos, "ann[1] label format");
    check(annotations[2].kind == DecodeEventKind::spi_frame_end, "ann[2] is frame end");

    // Partial byte error test: CS# deasserts after only 5 bits
    std::vector<vzlab::ipc::EventSlot> partial_events;
    seq = 1;
    partial_events.push_back(make_slot(1000, seq++, 22, 0));
    for (int i = 0; i < 5; ++i) {
        partial_events.push_back(make_slot(2000 + i * 2000, seq++, 23, 1));
        partial_events.push_back(make_slot(2500 + i * 2000, seq++, 21, 1));
        partial_events.push_back(make_slot(3500 + i * 2000, seq++, 21, 0));
    }
    partial_events.push_back(make_slot(13000, seq++, 22, 1));

    auto partial_ann = decode_spi(partial_events, cfg);
    bool saw_partial_err = false;
    for (const auto& a : partial_ann) {
        if (a.kind == DecodeEventKind::spi_error && a.label.find("Partial SPI byte") != std::string::npos) {
            saw_partial_err = true;
        }
    }
    check(saw_partial_err, "detected partial SPI byte error");

    // CS# unknown X hazard test
    std::vector<vzlab::ipc::EventSlot> x_cs_events;
    seq = 1;
    x_cs_events.push_back(make_slot(1000, seq++, 22, 0, 1, 0)); // X on CS#
    auto x_cs_ann = decode_spi(x_cs_events, cfg);
    check(!x_cs_ann.empty() && x_cs_ann[0].kind == DecodeEventKind::spi_error && x_cs_ann[0].has_unknown_x,
          "detected CS# unknown X error");

    // CS# recovery from 0 -> X -> 1 emits spi_frame_end
    std::vector<vzlab::ipc::EventSlot> cs_rec_events;
    seq = 1;
    cs_rec_events.push_back(make_slot(1000, seq++, 22, 0)); // CS# asserts
    cs_rec_events.push_back(make_slot(2000, seq++, 22, 0, 1, 0)); // CS# X hazard
    cs_rec_events.push_back(make_slot(3000, seq++, 22, 1)); // CS# recovers to 1
    auto cs_rec_ann = decode_spi(cs_rec_events, cfg);
    bool saw_frame_end = false;
    for (const auto& a : cs_rec_ann) {
        if (a.kind == DecodeEventKind::spi_frame_end) saw_frame_end = true;
    }
    check(saw_frame_end, "CS# recovery 0 -> X -> 1 properly emits spi_frame_end");

    // SCLK unknown X and high Z hazards while CS# = 0
    std::vector<vzlab::ipc::EventSlot> sclk_hazard_events;
    seq = 1;
    sclk_hazard_events.push_back(make_slot(1000, seq++, 22, 0)); // CS# = 0
    sclk_hazard_events.push_back(make_slot(2000, seq++, 21, 0, 1, 0)); // SCLK X
    sclk_hazard_events.push_back(make_slot(2500, seq++, 21, 0, 0, 0)); // SCLK 0
    sclk_hazard_events.push_back(make_slot(3000, seq++, 21, 0, 0, 1)); // SCLK Z
    sclk_hazard_events.push_back(make_slot(3500, seq++, 21, 0, 0, 0)); // SCLK 0
    sclk_hazard_events.push_back(make_slot(4000, seq++, 22, 1)); // CS# = 1

    auto sclk_ann = decode_spi(sclk_hazard_events, cfg);
    bool saw_sclk_x = false, saw_sclk_z = false;
    for (const auto& a : sclk_ann) {
        if (a.kind == DecodeEventKind::spi_error && a.has_unknown_x) saw_sclk_x = true;
        if (a.kind == DecodeEventKind::spi_error && a.has_high_z) saw_sclk_z = true;
    }
    check(saw_sclk_x, "detected SCLK unknown X hazard");
    check(saw_sclk_z, "detected SCLK high Z hazard");

    // MOSI/MISO sample instant X and Z hazard
    std::vector<vzlab::ipc::EventSlot> data_hazard_events;
    seq = 1;
    data_hazard_events.push_back(make_slot(1000, seq++, 22, 0));
    for (int i = 0; i < 8; ++i) {
        if (i == 2) {
            data_hazard_events.push_back(make_slot(2000 + i * 2000, seq++, 23, 0, 1, 0)); // MOSI = X
        } else {
            data_hazard_events.push_back(make_slot(2000 + i * 2000, seq++, 23, 1, 0, 0));
        }
        if (i == 4) {
            data_hazard_events.push_back(make_slot(2000 + i * 2000, seq++, 24, 0, 0, 1)); // MISO = Z
        } else {
            data_hazard_events.push_back(make_slot(2000 + i * 2000, seq++, 24, 1, 0, 0));
        }
        data_hazard_events.push_back(make_slot(2500 + i * 2000, seq++, 21, 1));
        data_hazard_events.push_back(make_slot(3500 + i * 2000, seq++, 21, 0));
    }
    data_hazard_events.push_back(make_slot(18000, seq++, 22, 1));

    auto data_ann = decode_spi(data_hazard_events, cfg);
    check(data_ann.size() >= 2 && data_ann[1].kind == DecodeEventKind::spi_byte, "data hazard byte decoded");
    check(data_ann[1].has_unknown_x, "data hazard byte flagged has_unknown_x");
    check(data_ann[1].has_high_z, "data hazard byte flagged has_high_z");
    check(data_ann[1].label.find("[X]") != std::string::npos, "label contains [X]");
    check(data_ann[1].label.find("[Z]") != std::string::npos, "label contains [Z]");

    std::cout << "PASS decoder.spi-mode0-and-xz-hazards\n";
}

// -----------------------------------------------------------------------------
// Test 2: I2C Transactions and Contention
// -----------------------------------------------------------------------------
void test_i2c_transactions_and_contention() {
    std::vector<vzlab::ipc::EventSlot> events;
    uint64_t seq = 1;
    I2cDecodeConfig cfg;

    // Bus idle high: SCL=1, SDA=1
    events.push_back(make_slot(500, seq++, 10, 1));
    events.push_back(make_slot(500, seq++, 11, 1));

    // START: SDA falls while SCL=1
    events.push_back(make_slot(1000, seq++, 11, 0));

    // Send 7-bit addr 0x48 + W (0) -> Byte = 0x90 = 10010000
    uint8_t addr_byte = 0x90;
    uint64_t t = 2000;
    for (int i = 0; i < 8; ++i) {
        uint64_t bit = (addr_byte >> (7 - i)) & 1;
        events.push_back(make_slot(t, seq++, 10, 0)); // SCL low
        events.push_back(make_slot(t + 200, seq++, 11, bit)); // SDA set
        events.push_back(make_slot(t + 500, seq++, 10, 1)); // SCL high (sample)
        events.push_back(make_slot(t + 800, seq++, 10, 0)); // SCL low
        t += 1000;
    }

    // 9th bit: ACK (SDA low)
    events.push_back(make_slot(t, seq++, 11, 0));
    events.push_back(make_slot(t + 500, seq++, 10, 1)); // SCL high (ACK sampled)
    events.push_back(make_slot(t + 800, seq++, 10, 0)); // SCL low
    t += 1000;

    // Send data byte 0xA5 (10100101)
    uint8_t data_byte = 0xA5;
    for (int i = 0; i < 8; ++i) {
        uint64_t bit = (data_byte >> (7 - i)) & 1;
        events.push_back(make_slot(t, seq++, 10, 0));
        events.push_back(make_slot(t + 200, seq++, 11, bit));
        events.push_back(make_slot(t + 500, seq++, 10, 1));
        events.push_back(make_slot(t + 800, seq++, 10, 0));
        t += 1000;
    }

    // 9th bit: ACK
    events.push_back(make_slot(t, seq++, 11, 0));
    events.push_back(make_slot(t + 500, seq++, 10, 1));
    events.push_back(make_slot(t + 800, seq++, 10, 0));
    t += 1000;

    // STOP: SDA low, SCL rises to 1, then SDA rises to 1
    events.push_back(make_slot(t, seq++, 11, 0));
    events.push_back(make_slot(t + 300, seq++, 10, 1));
    events.push_back(make_slot(t + 600, seq++, 11, 1));

    auto annotations = decode_i2c(events, cfg);
    check(annotations.size() == 6, "I2C transaction annotation count == 6");
    check(annotations[0].kind == DecodeEventKind::i2c_start, "ann[0] is START");
    check(annotations[1].kind == DecodeEventKind::i2c_address, "ann[1] is ADDRESS");
    check(annotations[1].primary_byte == 0x48 && annotations[1].secondary_byte == 0, "ann[1] is 0x48 W");
    check(annotations[1].label == "ADDR 0x48 W", "ann[1] label match");
    check(annotations[2].kind == DecodeEventKind::i2c_ack, "ann[2] is ACK");
    check(annotations[3].kind == DecodeEventKind::i2c_data_byte, "ann[3] is DATA");
    check(annotations[3].primary_byte == 0xA5, "ann[3] is 0xA5");
    check(annotations[3].label == "DATA 0xA5", "ann[3] label match");
    check(annotations[4].kind == DecodeEventKind::i2c_ack, "ann[4] is ACK");
    check(annotations[5].kind == DecodeEventKind::i2c_stop, "ann[5] is STOP");

    // Repeated START and NACK test
    std::vector<vzlab::ipc::EventSlot> rep_events;
    seq = 1;
    rep_events.push_back(make_slot(500, seq++, 10, 1));
    rep_events.push_back(make_slot(500, seq++, 11, 1));
    rep_events.push_back(make_slot(1000, seq++, 11, 0)); // START
    rep_events.push_back(make_slot(1500, seq++, 10, 0)); // SCL low after START

    // 8 bits dummy address
    t = 2000;
    for (int i = 0; i < 8; ++i) {
        rep_events.push_back(make_slot(t + 200, seq++, 11, 1));
        rep_events.push_back(make_slot(t + 500, seq++, 10, 1));
        rep_events.push_back(make_slot(t + 800, seq++, 10, 0));
        t += 1000;
    }
    // NACK on 9th bit: SDA=1 (or Z with open-drain pull-up)
    rep_events.push_back(make_slot(t, seq++, 11, 0, 0, 1)); // Z treated as 1
    rep_events.push_back(make_slot(t + 500, seq++, 10, 1)); // SCL high
    rep_events.push_back(make_slot(t + 800, seq++, 10, 0)); // SCL low
    t += 1000;

    // Repeated START: SCL high, SDA high -> low
    rep_events.push_back(make_slot(t, seq++, 10, 1));
    rep_events.push_back(make_slot(t + 200, seq++, 11, 1));
    rep_events.push_back(make_slot(t + 500, seq++, 11, 0)); // REPEATED START!

    auto rep_ann = decode_i2c(rep_events, cfg);
    bool saw_nack = false, saw_rep_start = false;
    for (const auto& a : rep_ann) {
        if (a.kind == DecodeEventKind::i2c_nack) saw_nack = true;
        if (a.kind == DecodeEventKind::i2c_repeated_start) saw_rep_start = true;
    }
    check(saw_nack, "detected I2C NACK on high/Z SDA");
    check(saw_rep_start, "detected I2C REPEATED_START");

    // Contention X test
    std::vector<vzlab::ipc::EventSlot> cont_events;
    seq = 1;
    cont_events.push_back(make_slot(1000, seq++, 11, 0, 1, 0)); // SDA = X
    auto cont_ann = decode_i2c(cont_events, cfg);
    check(!cont_ann.empty() && cont_ann[0].kind == DecodeEventKind::i2c_error && cont_ann[0].has_unknown_x,
          "detected I2C X contention");

    // Unexpected STOP mid-byte
    std::vector<vzlab::ipc::EventSlot> stop_events;
    seq = 1;
    stop_events.push_back(make_slot(500, seq++, 10, 1));
    stop_events.push_back(make_slot(1000, seq++, 11, 0)); // START
    stop_events.push_back(make_slot(1500, seq++, 10, 0)); // SCL low after START
    t = 2000;
    for (int i = 0; i < 3; ++i) {
        stop_events.push_back(make_slot(t + 200, seq++, 11, 1));
        stop_events.push_back(make_slot(t + 500, seq++, 10, 1));
        stop_events.push_back(make_slot(t + 800, seq++, 10, 0));
        t += 1000;
    }
    // STOP mid-byte: SCL=1, SDA rises 0 -> 1
    stop_events.push_back(make_slot(t, seq++, 11, 0));
    stop_events.push_back(make_slot(t + 200, seq++, 10, 1));
    stop_events.push_back(make_slot(t + 500, seq++, 11, 1));

    auto stop_ann = decode_i2c(stop_events, cfg);
    bool saw_unexpected_stop = false;
    for (const auto& a : stop_ann) {
        if (a.kind == DecodeEventKind::i2c_error && a.label.find("Unexpected STOP") != std::string::npos) {
            saw_unexpected_stop = true;
        }
    }
    check(saw_unexpected_stop, "detected unexpected STOP mid-byte");

    // Unexpected STOP during bit 0 before SCL falls
    std::vector<vzlab::ipc::EventSlot> stop_bit0_events;
    seq = 1;
    stop_bit0_events.push_back(make_slot(500, seq++, 10, 1));
    stop_bit0_events.push_back(make_slot(1000, seq++, 11, 0)); // START
    stop_bit0_events.push_back(make_slot(1500, seq++, 10, 0)); // SCL low
    stop_bit0_events.push_back(make_slot(1700, seq++, 11, 0)); // SDA low for bit 0
    stop_bit0_events.push_back(make_slot(2000, seq++, 10, 1)); // SCL high (samples bit 0)
    stop_bit0_events.push_back(make_slot(2300, seq++, 11, 1)); // SDA rises while SCL is STILL high! (STOP mid-bit 0)
    auto stop_bit0_ann = decode_i2c(stop_bit0_events, cfg);
    bool saw_stop_bit0 = false;
    for (const auto& a : stop_bit0_ann) {
        if (a.kind == DecodeEventKind::i2c_error && a.label.find("Unexpected STOP") != std::string::npos) {
            saw_stop_bit0 = true;
        }
    }
    check(saw_stop_bit0, "detected unexpected STOP during bit 0 before SCL falls");

    std::cout << "PASS decoder.i2c-transactions-and-contention\n";
}

// -----------------------------------------------------------------------------
// Test 3: UART 8N1 and Framing Errors
// -----------------------------------------------------------------------------
void test_uart_8n1_and_framing_errors() {
    std::vector<vzlab::ipc::EventSlot> events;
    uint64_t seq = 1;
    UartDecodeConfig cfg;
    cfg.rx_net = 4;
    cfg.bit_period_ps = 8'680'555ULL; // 115200 baud

    // Send ASCII 'Z' (0x5A = 0b01011010)
    events.push_back(make_slot(0, seq++, 4, 1));

    uint64_t t_frame = 10'000'000ULL;
    // Start bit (0)
    events.push_back(make_slot(t_frame, seq++, 4, 0));

    // 8 data bits LSB first:
    const uint8_t byte_val = 0x5A;
    uint64_t cur_val = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        uint64_t bit = (byte_val >> i) & 1;
        uint64_t t_bit = t_frame + (i + 1) * cfg.bit_period_ps;
        if (bit != cur_val) {
            events.push_back(make_slot(t_bit, seq++, 4, bit));
            cur_val = bit;
        }
    }

    // Stop bit (1)
    uint64_t t_stop = t_frame + 9 * cfg.bit_period_ps;
    events.push_back(make_slot(t_stop, seq++, 4, 1));

    // End of capture buffer
    events.push_back(make_slot(t_frame + 12 * cfg.bit_period_ps, seq++, 4, 1));

    auto annotations = decode_uart(events, cfg);
    check(annotations.size() == 3, "normal UART annotation count == 3");
    check(annotations[0].kind == DecodeEventKind::uart_start_bit, "ann[0] is start bit");
    check(annotations[1].kind == DecodeEventKind::uart_data_byte, "ann[1] is data byte");
    check(annotations[1].primary_byte == 0x5A, "ann[1] primary byte is 0x5A ('Z')");
    check(annotations[1].label.find("DATA 0x5A 'Z'") != std::string::npos, "ann[1] label has ASCII");
    check(annotations[2].kind == DecodeEventKind::uart_stop_bit, "ann[2] is stop bit");

    // Framing error test: Stop bit is 0
    std::vector<vzlab::ipc::EventSlot> fe_events;
    seq = 1;
    fe_events.push_back(make_slot(0, seq++, 4, 1));
    fe_events.push_back(make_slot(t_frame, seq++, 4, 0)); // Start bit
    for (uint32_t i = 0; i < 8; ++i) {
        fe_events.push_back(make_slot(t_frame + (i + 1) * cfg.bit_period_ps, seq++, 4, 1));
    }
    fe_events.push_back(make_slot(t_frame + 9 * cfg.bit_period_ps, seq++, 4, 0)); // Stop bit is 0
    fe_events.push_back(make_slot(t_frame + 12 * cfg.bit_period_ps, seq++, 4, 0));

    auto fe_ann = decode_uart(fe_events, cfg);
    bool saw_framing_err = false;
    for (const auto& a : fe_ann) {
        if (a.kind == DecodeEventKind::uart_framing_error) saw_framing_err = true;
    }
    check(saw_framing_err, "detected UART framing error");

    // Glitch rejection test: line goes to 0 briefly then returns to 1 before mid-start
    std::vector<vzlab::ipc::EventSlot> glitch_events;
    seq = 1;
    glitch_events.push_back(make_slot(0, seq++, 4, 1));
    glitch_events.push_back(make_slot(t_frame, seq++, 4, 0)); // Glitch fall
    glitch_events.push_back(make_slot(t_frame + 1000, seq++, 4, 1)); // Recovered to 1
    glitch_events.push_back(make_slot(t_frame + 12 * cfg.bit_period_ps, seq++, 4, 1));

    auto glitch_ann = decode_uart(glitch_events, cfg);
    check(glitch_ann.empty(), "glitch rejected; no annotations emitted");

    // Unknown X/Z hazard in data bit
    std::vector<vzlab::ipc::EventSlot> x_events;
    seq = 1;
    x_events.push_back(make_slot(0, seq++, 4, 1));
    x_events.push_back(make_slot(t_frame, seq++, 4, 0)); // Start
    for (uint32_t i = 0; i < 8; ++i) {
        if (i == 3) {
            x_events.push_back(make_slot(t_frame + (i + 1) * cfg.bit_period_ps, seq++, 4, 0, 1, 0)); // X
        } else {
            x_events.push_back(make_slot(t_frame + (i + 1) * cfg.bit_period_ps, seq++, 4, 1));
        }
    }
    x_events.push_back(make_slot(t_frame + 9 * cfg.bit_period_ps, seq++, 4, 1)); // Stop
    x_events.push_back(make_slot(t_frame + 12 * cfg.bit_period_ps, seq++, 4, 1));

    auto x_ann = decode_uart(x_events, cfg);
    bool saw_uart_x = false;
    for (const auto& a : x_ann) {
        if (a.kind == DecodeEventKind::uart_unknown_error && a.has_unknown_x) saw_uart_x = true;
    }
    check(saw_uart_x, "detected UART unknown X hazard");

    std::cout << "PASS decoder.uart-8n1-and-framing-errors\n";
}

// -----------------------------------------------------------------------------
// Test 4: Live SPI/I2C Capture & CLI
// -----------------------------------------------------------------------------
struct Server {
    std::filesystem::path path, build;
    pid_t pid{-1};
    explicit Server(std::filesystem::path dir) : build(std::move(dir)) {
        path = build / ("decoder-test-" + std::to_string(getpid()) + ".sock");
        pid = fork();
        check(pid >= 0, "fork supervisor");
        if (!pid) {
            execl((build / "vzlabctl").c_str(), "vzlabctl", "--socket", path.c_str(), "serve", nullptr);
            _exit(127);
        }
        for (unsigned n = 0; n < 150; ++n) {
            if (std::filesystem::exists(path)) return;
            poll(nullptr, 0, 20);
        }
        throw Error("supervisor startup timed out");
    }
    ~Server() {
        if (pid > 0) {
            kill(pid, SIGCONT);
            kill(pid, SIGTERM);
            int status{};
            for (unsigned n = 0; n < 100; ++n) {
                if (waitpid(pid, &status, WNOHANG) == pid) return;
                poll(nullptr, 0, 10);
            }
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
        }
    }
    void stop() {
        vzlab::control::Client client(path);
        check(client.command(vzlab::ipc::Op::server_stop).status == vzlab::ipc::ok, "stop supervisor");
        int status{};
        check(waitpid(pid, &status, 0) == pid && status == 0, "child process exit ok");
        pid = -1;
        check(!std::filesystem::exists(path), "socket cleanup");
    }
};

#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
struct SpiI2cCaptureFixture : public sc_core::sc_module {
    sc_core::sc_clock clk{"clk", sc_core::sc_time(10, sc_core::SC_NS)};
    sc_core::sc_signal<bool> rst{"rst"};
    vzlab::Capture capture{false};
    vzlab::trace::Analyzer analyzer;
    vzlab::spi::Engine spi;
    vzlab::i2c::Engine i2c;
    tlm_utils::simple_initiator_socket<SpiI2cCaptureFixture> spi_mmio{"spi_mmio"};
    tlm_utils::simple_initiator_socket<SpiI2cCaptureFixture> i2c_mmio{"i2c_mmio"};

    SC_HAS_PROCESS(SpiI2cCaptureFixture);

    SpiI2cCaptureFixture(sc_core::sc_module_name name,
                         const char* spi_model_path, const char* spi_dev_path,
                         const char* i2c_model_path, const char* i2c_dev_path)
        : sc_core::sc_module(name),
          spi("spi", spi_model_path, spi_dev_path),
          i2c("i2c", i2c_model_path, i2c_dev_path) {

        capture.attach_analyzer(&analyzer);
        spi.attach_capture(&capture);
        i2c.attach_capture(&capture);
        spi.clk(clk);
        spi.reset_n(rst);
        i2c.clk(clk);
        i2c.reset_n(rst);
        spi_mmio.bind(spi.bridge.tgt_socket);
        i2c_mmio.bind(i2c.bridge.tgt_socket);

        analyzer.control(vzlab::ipc::AnalyzerSubop::freerun);

        SC_THREAD(run);
    }

    void put_spi(uint32_t reg, uint32_t val) {
        tlm::tlm_generic_payload p;
        sc_core::sc_time d = sc_core::SC_ZERO_TIME;
        p.set_address(SPI_BASE + reg);
        p.set_command(tlm::TLM_WRITE_COMMAND);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        p.set_data_length(4);
        p.set_streaming_width(4);
        spi_mmio->b_transport(p, d);
    }

    void put_i2c(uint32_t reg, uint32_t val) {
        tlm::tlm_generic_payload p;
        sc_core::sc_time d = sc_core::SC_ZERO_TIME;
        p.set_address(I2C_BASE + reg);
        p.set_command(tlm::TLM_WRITE_COMMAND);
        p.set_data_ptr(reinterpret_cast<unsigned char*>(&val));
        p.set_data_length(4);
        p.set_streaming_width(4);
        i2c_mmio->b_transport(p, d);
    }

    void run() {
        rst = false;
        sc_core::wait(20, sc_core::SC_NS);
        rst = true;
        sc_core::wait(40, sc_core::SC_NS);

        put_spi(SPI_COMMAND, SPI_SELECT);
        sc_core::wait(30, sc_core::SC_NS);
        put_spi(SPI_TX, 0xA5);
        put_spi(SPI_COMMAND, SPI_START);
        sc_core::wait(500, sc_core::SC_NS);
        put_spi(SPI_COMMAND, SPI_DESELECT);
        sc_core::wait(50, sc_core::SC_NS);

        put_i2c(I2C_COMMAND, I2C_START);
        sc_core::wait(500, sc_core::SC_NS);

        capture.commit();
    }
};
#endif

void test_live_spi_i2c_capture_and_cli(const char* build_dir) {
    // 1. Live server & CLI decoder verification
    Server server(build_dir);
    {
        vzlab::control::Client client(server.path);
        auto free_msg = vzlab::ipc::pack_analyzer_control(vzlab::ipc::AnalyzerSubop::freerun);
        check(client.command(free_msg).status == vzlab::ipc::ok, "freerun control ok");

        check(client.command(vzlab::ipc::Op::sda_drive, 0).status == vzlab::ipc::ok, "sda-drive 0");
        check(client.command(vzlab::ipc::Op::step).status == vzlab::ipc::ok, "step 1");
        check(client.command(vzlab::ipc::Op::sda_drive, 1).status == vzlab::ipc::ok, "sda-drive 1");
        check(client.command(vzlab::ipc::Op::step).status == vzlab::ipc::ok, "step 2");
        check(client.command(vzlab::ipc::Op::sda_drive, 3).status == vzlab::ipc::ok, "sda-drive Z (released)");
        check(client.command(vzlab::ipc::Op::advance, 10).status == vzlab::ipc::ok, "advance 10");
    }

    const std::string ctl_bin = (std::filesystem::path(build_dir) / "vzlabctl").string();
    std::string cmd = "\"" + ctl_bin + "\" --socket \"" + server.path.string() + "\" analyzer decode i2c --csv > /dev/null 2>&1";
    int ret = std::system(cmd.c_str());
    check(ret == 0, "vzlabctl analyzer decode i2c --csv returned 0");

    cmd = "\"" + ctl_bin + "\" --socket \"" + server.path.string() + "\" analyzer decode spi --csv > /dev/null 2>&1";
    ret = std::system(cmd.c_str());
    check(ret == 0, "vzlabctl analyzer decode spi --csv returned 0");

    cmd = "\"" + ctl_bin + "\" --socket \"" + server.path.string() + "\" analyzer decode uart --csv > /dev/null 2>&1";
    ret = std::system(cmd.c_str());
    check(ret == 0, "vzlabctl analyzer decode uart --csv returned 0");

    server.stop();

#if defined(VZLAB_SPI_ENABLED) && defined(VZLAB_I2C_ENABLED)
    // 2. Real SystemC simulation of SPI and I2C engines with live decode
    SpiI2cCaptureFixture fixture("spi_i2c_capture",
                                 VZLAB_SPI_MODEL, VZLAB_SPI_DEVICE,
                                 VZLAB_I2C_MODEL, VZLAB_I2C_DEVICE);
    sc_core::sc_start(2000, sc_core::SC_NS);

    const auto& events = fixture.analyzer.internal_events();
    check(!events.empty(), "captured live SystemC events");

    auto spi_annotations = decode_spi(events);
    check(!spi_annotations.empty(), "decoded live SPI annotations from SystemC run");

    auto i2c_annotations = decode_i2c(events);
    check(!i2c_annotations.empty(), "decoded live I2C annotations from SystemC run");
#endif

    std::cout << "PASS decoder.live-spi-i2c-capture-and-cli\n";
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        check(argc >= 2, "usage: vzlab-decoder-tests CASE [BUILD]");
        const std::string test = argv[1];

        if (test == "spi-mode0-and-xz-hazards") {
            test_spi_mode0_and_xz_hazards();
        } else if (test == "i2c-transactions-and-contention") {
            test_i2c_transactions_and_contention();
        } else if (test == "uart-8n1-and-framing-errors") {
            test_uart_8n1_and_framing_errors();
        } else if (test == "live-spi-i2c-capture-and-cli") {
            check(argc >= 3, "missing build directory for live test");
            test_live_spi_i2c_capture_and_cli(argv[2]);
        } else {
            throw Error("unknown decoder test case: " + test);
        }

        return 0;
    } catch (const std::exception& e) {
        std::cerr << "decoder failure: " << e.what() << '\n';
        return 1;
    }
}
