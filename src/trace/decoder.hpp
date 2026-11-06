#pragma once

#include "ipc/protocol.hpp"
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vzlab::trace {

enum class BitState : uint8_t {
    zero = 0,
    one = 1,
    x = 2,
    z = 3
};

inline BitState extract_bit_state(const ipc::Value& val, uint32_t bit_index = 0) noexcept {
    if (bit_index >= 64) {
        return BitState::x;
    }
    const uint64_t mask = 1ULL << bit_index;
    if ((val.x & mask) != 0) {
        return BitState::x;
    }
    if ((val.z & mask) != 0) {
        return BitState::z;
    }
    if ((val.bits & mask) != 0) {
        return BitState::one;
    }
    return BitState::zero;
}

inline char bit_state_char(BitState s) noexcept {
    switch (s) {
    case BitState::zero: return '0';
    case BitState::one:  return '1';
    case BitState::x:    return 'X';
    case BitState::z:    return 'Z';
    default:             return 'X';
    }
}

enum class ProtocolKind : uint8_t {
    spi = 0,
    i2c = 1,
    uart = 2
};

enum class DecodeEventKind : uint8_t {
    spi_frame_start,
    spi_byte,
    spi_frame_end,
    spi_error,
    i2c_start,
    i2c_repeated_start,
    i2c_address,
    i2c_ack,
    i2c_nack,
    i2c_data_byte,
    i2c_stop,
    i2c_error,
    uart_start_bit,
    uart_data_byte,
    uart_stop_bit,
    uart_framing_error,
    uart_unknown_error
};

const char* protocol_kind_name(ProtocolKind k) noexcept;
const char* decode_event_kind_name(DecodeEventKind k) noexcept;

struct DecodeAnnotation {
    ProtocolKind protocol{ProtocolKind::spi};
    DecodeEventKind kind{DecodeEventKind::spi_frame_start};
    uint64_t start_time_ps{};
    uint64_t end_time_ps{};
    uint64_t start_sequence{};
    uint64_t end_sequence{};
    uint8_t primary_byte{};
    uint8_t secondary_byte{};
    bool has_unknown_x{false};
    bool has_high_z{false};
    std::string label{};
};

struct SpiDecodeConfig {
    uint32_t sclk_net{21};
    uint32_t cs_n_net{22};
    uint32_t mosi_net{23};
    uint32_t miso_net{24};
    uint8_t cpol{0};
    uint8_t cpha{0};
    bool msb_first{true};
};

std::vector<DecodeAnnotation> decode_spi(
    std::span<const ipc::EventSlot> events,
    const SpiDecodeConfig& cfg = {});

struct I2cDecodeConfig {
    uint32_t scl_net{10};
    uint32_t sda_net{11};
    bool treat_z_as_high{true};
};

std::vector<DecodeAnnotation> decode_i2c(
    std::span<const ipc::EventSlot> events,
    const I2cDecodeConfig& cfg = {});

struct UartDecodeConfig {
    uint32_t rx_net{4};
    uint64_t bit_period_ps{8'680'555ULL};
    uint32_t bit_index{0};
};

std::vector<DecodeAnnotation> decode_uart(
    std::span<const ipc::EventSlot> events,
    const UartDecodeConfig& cfg = {});

} // namespace vzlab::trace
