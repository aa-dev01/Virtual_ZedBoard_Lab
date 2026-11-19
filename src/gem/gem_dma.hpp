#pragma once

#include <systemc>
#include <tlm>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace vzlab::gem {

// 8-byte (2-word) Receive Buffer Descriptor (UG585).
namespace rx_bd {
inline constexpr uint32_t ADDR_MASK = 0xFFFFFFFCu;
inline constexpr uint32_t WRAP = 1u << 1;
inline constexpr uint32_t USED = 1u << 0;

inline constexpr uint32_t BCAST = 1u << 31;
inline constexpr uint32_t MCAST = 1u << 30;
inline constexpr uint32_t UCAST = 1u << 29;
inline constexpr uint32_t EOF_BIT = 1u << 15;
inline constexpr uint32_t SOF_BIT = 1u << 14;
inline constexpr uint32_t LEN_MASK = 0x1FFFu;
}  // namespace rx_bd

struct RxBd {
    uint32_t word0{0u};
    uint32_t word1{0u};
};

// 8-byte (2-word) Transmit Buffer Descriptor (UG585).
namespace tx_bd {
inline constexpr uint32_t USED = 1u << 31;
inline constexpr uint32_t WRAP = 1u << 30;
inline constexpr uint32_t NO_CRC = 1u << 16;
inline constexpr uint32_t LAST_BUF = 1u << 15;
inline constexpr uint32_t LEN_MASK = 0x3FFFu;
}  // namespace tx_bd

struct TxBd {
    uint32_t word0{0u};
    uint32_t word1{0u};
};

[[nodiscard]] inline bool in_ddr_range(
    uint64_t addr,
    std::size_t len,
    uint64_t ddr_base,
    uint64_t ddr_end) noexcept {
    if (ddr_end < ddr_base || addr < ddr_base || addr > ddr_end) {
        return false;
    }
    return static_cast<uint64_t>(len) <= (ddr_end - addr);
}

template <typename Socket>
[[nodiscard]] inline bool tlm_read_bytes(
    Socket& sock,
    uint64_t addr,
    uint8_t* dst,
    std::size_t len,
    uint64_t ddr_base,
    uint64_t ddr_end) {
    if (sock.size() == 0 || !in_ddr_range(addr, len, ddr_base, ddr_end)) {
        return false;
    }
    if (len > static_cast<std::size_t>(std::numeric_limits<unsigned int>::max())) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (dst == nullptr) {
        return false;
    }

    tlm::tlm_generic_payload trans;
    sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
    trans.set_command(tlm::TLM_READ_COMMAND);
    trans.set_address(addr);
    trans.set_data_ptr(dst);
    trans.set_data_length(static_cast<unsigned int>(len));
    trans.set_streaming_width(static_cast<unsigned int>(len));
    trans.set_byte_enable_ptr(nullptr);
    trans.set_byte_enable_length(0u);
    trans.set_dmi_allowed(false);
    trans.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);

    sock->b_transport(trans, delay);
    if (delay != sc_core::SC_ZERO_TIME) {
        sc_core::wait(delay);
    }
    return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
}

template <typename Socket>
[[nodiscard]] inline bool tlm_write_bytes(
    Socket& sock,
    uint64_t addr,
    const uint8_t* src,
    std::size_t len,
    uint64_t ddr_base,
    uint64_t ddr_end) {
    if (sock.size() == 0 || !in_ddr_range(addr, len, ddr_base, ddr_end)) {
        return false;
    }
    if (len > static_cast<std::size_t>(std::numeric_limits<unsigned int>::max())) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (src == nullptr) {
        return false;
    }

    std::vector<uint8_t> buf(src, src + len);
    tlm::tlm_generic_payload trans;
    sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
    trans.set_command(tlm::TLM_WRITE_COMMAND);
    trans.set_address(addr);
    trans.set_data_ptr(buf.data());
    trans.set_data_length(static_cast<unsigned int>(len));
    trans.set_streaming_width(static_cast<unsigned int>(len));
    trans.set_byte_enable_ptr(nullptr);
    trans.set_byte_enable_length(0u);
    trans.set_dmi_allowed(false);
    trans.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);

    sock->b_transport(trans, delay);
    if (delay != sc_core::SC_ZERO_TIME) {
        sc_core::wait(delay);
    }
    return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
}

template <typename Socket>
[[nodiscard]] inline bool tlm_read_u32(
    Socket& sock,
    uint64_t addr,
    uint32_t& value,
    uint64_t ddr_base,
    uint64_t ddr_end) {
    std::array<uint8_t, 4> buf{};
    if (!tlm_read_bytes(sock, addr, buf.data(), buf.size(), ddr_base, ddr_end)) {
        return false;
    }
    value = static_cast<uint32_t>(buf[0]) |
            (static_cast<uint32_t>(buf[1]) << 8u) |
            (static_cast<uint32_t>(buf[2]) << 16u) |
            (static_cast<uint32_t>(buf[3]) << 24u);
    return true;
}

template <typename Socket>
[[nodiscard]] inline bool tlm_write_u32(
    Socket& sock,
    uint64_t addr,
    uint32_t value,
    uint64_t ddr_base,
    uint64_t ddr_end) {
    const std::array<uint8_t, 4> buf{
        static_cast<uint8_t>(value & 0xFFu),
        static_cast<uint8_t>((value >> 8u) & 0xFFu),
        static_cast<uint8_t>((value >> 16u) & 0xFFu),
        static_cast<uint8_t>((value >> 24u) & 0xFFu)};
    return tlm_write_bytes(sock, addr, buf.data(), buf.size(), ddr_base, ddr_end);
}

}  // namespace vzlab::gem
