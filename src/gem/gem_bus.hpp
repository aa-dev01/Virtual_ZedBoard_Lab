#pragma once

#include <systemc>
#include <tlm>
#include <tlm_utils/multi_passthrough_target_socket.h>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>

#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>

#include "gem/tap_bridge.hpp"

namespace vzlab::gem {

// Multi-master DDR bus combining managed DMA / GEM0 / GEM1 initiators into one slave target.
class DdrBus : public sc_core::sc_module {
public:
    tlm_utils::multi_passthrough_target_socket<DdrBus> target{"target"};
    tlm_utils::simple_initiator_socket<DdrBus> initiator{"initiator"};

    explicit DdrBus(sc_core::sc_module_name name) : sc_core::sc_module(name) {
        target.register_b_transport(this, &DdrBus::b_transport);
    }

private:
    void b_transport(int id, tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
        (void)id;
        initiator->b_transport(trans, delay);
    }
};

// Translates absolute Remote-Port memory accesses [base_addr, base_addr + span) or relative offsets.
class GemMmioWindow : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<GemMmioWindow> target{"target"};
    tlm_utils::simple_initiator_socket<GemMmioWindow> initiator{"initiator"};

    GemMmioWindow(sc_core::sc_module_name name, uint64_t base_addr, uint64_t span)
        : sc_core::sc_module(name),
          base_addr_(base_addr),
          span_(span) {
        target.register_b_transport(this, &GemMmioWindow::b_transport);
    }

private:
    void b_transport(tlm::tlm_generic_payload& trans, sc_core::sc_time& delay) {
        const uint64_t addr = trans.get_address();
        if (addr >= base_addr_ && (addr - base_addr_) < span_) {
            trans.set_address(addr - base_addr_);
            initiator->b_transport(trans, delay);
            trans.set_address(addr);
        } else if (addr < span_) {
            initiator->b_transport(trans, delay);
        } else {
            trans.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
        }
    }

    uint64_t base_addr_{0u};
    uint64_t span_{0u};
};

struct EchoConfig {
    std::array<uint8_t, 6> host_mac{0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u};
    std::array<uint8_t, 4> host_ip{10u, 0u, 2u, 2u};
};

// Single-thread, non-blocking L2 ARP (RFC 826) + ICMPv4 Echo (RFC 792) responder.
class EchoResponder {
public:
    using Config = EchoConfig;

    EchoResponder() = default;
    explicit EchoResponder(const EchoConfig& cfg) : cfg_(cfg) {}

    void attach_peer_fd(int peer_fd) noexcept { peer_fd_ = peer_fd; }
    [[nodiscard]] int peer_fd() const noexcept { return peer_fd_; }

    void set_reply_sink(std::function<bool(std::vector<uint8_t>)> sink) {
        reply_sink_ = std::move(sink);
    }

    [[nodiscard]] const Config& config() const noexcept { return cfg_; }
    [[nodiscard]] uint64_t arp_replies() const noexcept { return arp_replies_; }
    [[nodiscard]] uint64_t icmp_replies() const noexcept { return icmp_replies_; }

    [[nodiscard]] static uint16_t inet_checksum(const uint8_t* data, std::size_t len) noexcept {
        uint32_t sum = 0u;
        for (std::size_t i = 0u; i + 1u < len; i += 2u) {
            sum += (static_cast<uint32_t>(data[i]) << 8u) | static_cast<uint32_t>(data[i + 1u]);
        }
        if ((len & 1u) != 0u) {
            sum += static_cast<uint32_t>(data[len - 1u]) << 8u;
        }
        while ((sum >> 16u) != 0u) {
            sum = (sum & 0xFFFFu) + (sum >> 16u);
        }
        return static_cast<uint16_t>(~sum & 0xFFFFu);
    }

    bool handle_frame(const std::vector<uint8_t>& frame) {
        if (frame.size() < TapBridge::kMinEthFrame || frame.size() > TapBridge::kMaxEthFrame) {
            return false;
        }

        const uint16_t ethertype =
            (static_cast<uint16_t>(frame[12]) << 8u) | static_cast<uint16_t>(frame[13]);

        // RFC 826 ARP Request targeting cfg_.host_ip.
        if (ethertype == 0x0806u && frame.size() >= 42u) {
            const uint16_t htype = (static_cast<uint16_t>(frame[14]) << 8u) | frame[15];
            const uint16_t ptype = (static_cast<uint16_t>(frame[16]) << 8u) | frame[17];
            const uint8_t hlen = frame[18];
            const uint8_t plen = frame[19];
            const uint16_t oper = (static_cast<uint16_t>(frame[20]) << 8u) | frame[21];
            const bool target_ip_match =
                std::memcmp(&frame[38], cfg_.host_ip.data(), cfg_.host_ip.size()) == 0;
            if (htype == 1u && ptype == 0x0800u && hlen == 6u && plen == 4u &&
                oper == 1u && target_ip_match) {
                std::vector<uint8_t> reply(60u, 0u);
                std::memcpy(&reply[0], &frame[22], 6u);
                std::memcpy(&reply[6], cfg_.host_mac.data(), 6u);
                reply[12] = 0x08u;
                reply[13] = 0x06u;
                reply[14] = 0x00u;
                reply[15] = 0x01u;
                reply[16] = 0x08u;
                reply[17] = 0x00u;
                reply[18] = 6u;
                reply[19] = 4u;
                reply[20] = 0x00u;
                reply[21] = 0x02u;
                std::memcpy(&reply[22], cfg_.host_mac.data(), 6u);
                std::memcpy(&reply[28], cfg_.host_ip.data(), 4u);
                std::memcpy(&reply[32], &frame[22], 6u);
                std::memcpy(&reply[38], &frame[28], 4u);
                if (emit_reply(std::move(reply))) {
                    ++arp_replies_;
                    return true;
                }
            }
            return false;
        }

        // RFC 792 IPv4 ICMP Echo Request targeting cfg_.host_ip.
        if (ethertype == 0x0800u && frame.size() >= 34u) {
            const uint8_t ver_ihl = frame[14];
            if ((ver_ihl >> 4u) != 4u) {
                return false;
            }
            const std::size_t ihl = static_cast<std::size_t>(ver_ihl & 0x0Fu) * 4u;
            if (ihl < 20u || 14u + ihl + 8u > frame.size()) {
                return false;
            }
            const std::size_t total_len =
                (static_cast<std::size_t>(frame[16]) << 8u) | static_cast<std::size_t>(frame[17]);
            if (total_len < ihl + 8u || 14u + total_len > frame.size()) {
                return false;
            }
            if (frame[23] != 1u) {
                return false;
            }
            if (std::memcmp(&frame[30], cfg_.host_ip.data(), cfg_.host_ip.size()) != 0) {
                return false;
            }
            const std::size_t icmp_off = 14u + ihl;
            if (frame[icmp_off] != 8u || frame[icmp_off + 1u] != 0u) {
                return false;
            }

            std::vector<uint8_t> reply(frame.begin(), frame.begin() + static_cast<std::ptrdiff_t>(14u + total_len));
            std::memcpy(&reply[0], &frame[6], 6u);
            std::memcpy(&reply[6], cfg_.host_mac.data(), 6u);
            std::memcpy(&reply[26], cfg_.host_ip.data(), 4u);
            std::memcpy(&reply[30], &frame[26], 4u);
            reply[22] = 64u;
            reply[24] = 0u;
            reply[25] = 0u;
            const uint16_t ip_sum = inet_checksum(&reply[14], ihl);
            reply[24] = static_cast<uint8_t>((ip_sum >> 8u) & 0xFFu);
            reply[25] = static_cast<uint8_t>(ip_sum & 0xFFu);

            reply[icmp_off] = 0u;
            reply[icmp_off + 1u] = 0u;
            reply[icmp_off + 2u] = 0u;
            reply[icmp_off + 3u] = 0u;
            const uint16_t icmp_sum = inet_checksum(&reply[icmp_off], total_len - ihl);
            reply[icmp_off + 2u] = static_cast<uint8_t>((icmp_sum >> 8u) & 0xFFu);
            reply[icmp_off + 3u] = static_cast<uint8_t>(icmp_sum & 0xFFu);

            if (emit_reply(std::move(reply))) {
                ++icmp_replies_;
                return true;
            }
        }
        return false;
    }

    std::size_t poll(std::size_t max_frames = 16u) {
        if (peer_fd_ < 0) {
            return 0u;
        }
        if (rx_scratch_.size() < TapBridge::kMaxEthFrame) {
            rx_scratch_.resize(TapBridge::kMaxEthFrame);
        }
        std::size_t handled = 0u;
        while (handled < max_frames) {
            ssize_t n = -1;
            do {
                n = ::recv(peer_fd_, rx_scratch_.data(), rx_scratch_.size(), MSG_DONTWAIT);
            } while (n < 0 && errno == EINTR);
            if (n <= 0) {
                break;
            }
            std::vector<uint8_t> frame(
                rx_scratch_.begin(),
                rx_scratch_.begin() + static_cast<std::ptrdiff_t>(n));
            (void)handle_frame(frame);
            ++handled;
        }
        return handled;
    }

private:
    bool emit_reply(std::vector<uint8_t> reply) {
        if (reply_sink_) {
            return reply_sink_(std::move(reply));
        }
        if (peer_fd_ < 0) {
            return false;
        }
        ssize_t sent = -1;
        do {
            sent = ::send(peer_fd_, reply.data(), reply.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        } while (sent < 0 && errno == EINTR);
        return sent == static_cast<ssize_t>(reply.size());
    }

    Config cfg_{};
    int peer_fd_{-1};
    std::function<bool(std::vector<uint8_t>)> reply_sink_{};
    uint64_t arp_replies_{0u};
    uint64_t icmp_replies_{0u};
    std::vector<uint8_t> rx_scratch_{};
};

}  // namespace vzlab::gem
