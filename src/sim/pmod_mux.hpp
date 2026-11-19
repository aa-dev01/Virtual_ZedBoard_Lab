#pragma once
#include "ipc/protocol.hpp"
#include "plugin/host.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace vzlab::sim {

enum class PmodHeader : uint8_t { JA = 0, JB = 1, JC = 2, JD = 3 };

inline constexpr uint32_t kBaseNetId = 27u;
inline constexpr std::size_t kPinsPerHeader = 8u;
inline constexpr std::size_t kHeaderCount = 4u;
inline constexpr std::size_t kPinCount = kHeaderCount * kPinsPerHeader;
inline constexpr std::array<uint8_t, kPinsPerHeader> kPhysicalPins = {1, 2, 3, 4, 7, 8, 9, 10};

inline constexpr std::array<const char*, kPinCount> kPinNames = {
    "ja1", "ja2", "ja3", "ja4", "ja7", "ja8", "ja9", "ja10",
    "jb1", "jb2", "jb3", "jb4", "jb7", "jb8", "jb9", "jb10",
    "jc1", "jc2", "jc3", "jc4", "jc7", "jc8", "jc9", "jc10",
    "jd1", "jd2", "jd3", "jd4", "jd7", "jd8", "jd9", "jd10"
};

inline constexpr std::optional<std::size_t> pin_slot(uint8_t physical_pin) noexcept {
    if (physical_pin >= 1u && physical_pin <= 4u) {
        return static_cast<std::size_t>(physical_pin - 1u);
    }
    if (physical_pin >= 7u && physical_pin <= 10u) {
        return static_cast<std::size_t>(physical_pin - 3u);
    }
    return std::nullopt;
}

inline std::size_t pin_index(PmodHeader header, uint8_t physical_pin) {
    const auto hdr = static_cast<std::size_t>(header);
    if (hdr >= kHeaderCount) {
        throw std::out_of_range("invalid Pmod header index");
    }
    const auto slot = pin_slot(physical_pin);
    if (!slot) {
        throw std::out_of_range("invalid Pmod physical pin number");
    }
    return hdr * kPinsPerHeader + *slot;
}

inline uint32_t canonical_net_id(PmodHeader header, uint8_t physical_pin) {
    return kBaseNetId + static_cast<uint32_t>(pin_index(header, physical_pin));
}

inline std::string_view pin_name(std::size_t index) {
    if (index >= kPinCount) {
        throw std::out_of_range("invalid Pmod pin index");
    }
    return kPinNames[index];
}

inline NetId plugin_net_id(PmodHeader header, uint8_t physical_pin) {
    return static_cast<NetId>(2u + pin_index(header, physical_pin));
}

class PmodMux {
public:
    PmodMux(ActivityGuard& guard, Capture& capture, std::array<Pull, kPinCount> pulls = {}) {
        for (std::size_t i = 0; i < kPinCount; ++i) {
            nets_[i] = std::make_unique<Net>(
                kPinNames[i],
                static_cast<uint16_t>(kBaseNetId + i),
                1u,
                pulls[i],
                guard,
                capture);
        }
    }

    PmodMux(const PmodMux&) = delete;
    PmodMux& operator=(const PmodMux&) = delete;
    ~PmodMux() = default;

    Net& net(PmodHeader header, uint8_t physical_pin) {
        return *nets_[pin_index(header, physical_pin)];
    }

    const Net& net(PmodHeader header, uint8_t physical_pin) const {
        return *nets_[pin_index(header, physical_pin)];
    }

    Net& net_by_index(std::size_t idx) {
        if (idx >= kPinCount) {
            throw std::out_of_range("Pmod pin index out of range");
        }
        return *nets_[idx];
    }

    const Net& net_by_index(std::size_t idx) const {
        if (idx >= kPinCount) {
            throw std::out_of_range("Pmod pin index out of range");
        }
        return *nets_[idx];
    }

    Net& net_by_canonical_id(uint32_t id) {
        if (id < kBaseNetId || id >= kBaseNetId + kPinCount) {
            throw std::out_of_range("Pmod canonical net ID out of range");
        }
        return *nets_[id - kBaseNetId];
    }

    const Net& net_by_canonical_id(uint32_t id) const {
        if (id < kBaseNetId || id >= kBaseNetId + kPinCount) {
            throw std::out_of_range("Pmod canonical net ID out of range");
        }
        return *nets_[id - kBaseNetId];
    }

    DriverHandle bind(PmodHeader header, uint8_t physical_pin, ActorId owner, DriveMode mode,
                      Logic initial = Logic::released()) {
        return net(header, physical_pin).bind(owner, mode, initial);
    }

    void drive(PmodHeader header, uint8_t physical_pin, DriverHandle handle, ActorId owner, Logic value) {
        net(header, physical_pin).drive(handle, owner, value);
    }

    void release(PmodHeader header, uint8_t physical_pin, DriverHandle handle, ActorId owner) {
        net(header, physical_pin).release(handle, owner);
    }

    Logic read(PmodHeader header, uint8_t physical_pin) const {
        return net(header, physical_pin).read();
    }

    bool inject_fault(uint32_t canonical_id, ipc::FaultKind kind, uint64_t bit_mask = 1ULL,
                      trace::Analyzer* analyzer = nullptr) {
        if (canonical_id < kBaseNetId || canonical_id >= kBaseNetId + kPinCount) {
            return false;
        }
        nets_[canonical_id - kBaseNetId]->set_fault(kind, bit_mask);
        if (analyzer) {
            analyzer->set_fault_state(canonical_id, kind, bit_mask);
        }
        return true;
    }

    bool clear_fault(uint32_t canonical_id = 0xFFFFFFFFu, trace::Analyzer* analyzer = nullptr) {
        if (canonical_id == 0xFFFFFFFFu) {
            for (std::size_t i = 0; i < kPinCount; ++i) {
                nets_[i]->clear_fault();
                if (analyzer) {
                    const uint32_t cid = static_cast<uint32_t>(kBaseNetId + i);
                    if (analyzer->net_fault_kind(cid) != ipc::FaultKind::none) {
                        analyzer->clear_fault_state(cid);
                    }
                }
            }
            return true;
        }
        if (canonical_id < kBaseNetId || canonical_id >= kBaseNetId + kPinCount) {
            return false;
        }
        nets_[canonical_id - kBaseNetId]->clear_fault();
        if (analyzer) {
            analyzer->clear_fault_state(canonical_id);
        }
        return true;
    }

    void rebind_capture(Capture& capture) {
        for (std::size_t i = 0; i < kPinCount; ++i) {
            nets_[i]->rebind_capture(capture, static_cast<uint32_t>(kBaseNetId + i));
        }
    }

    void seed_analyzer(trace::Analyzer& analyzer) const {
        for (std::size_t i = 0; i < kPinCount; ++i) {
            analyzer.seed_net(static_cast<uint32_t>(kBaseNetId + i), nets_[i]->read());
        }
    }

    plugin::Host::Graph make_plugin_graph(
        Net& clk,
        Net& reset_n,
        std::function<bool()> faulted = {},
        std::function<void(std::string)> fail = {},
        std::function<std::string()> diagnostic = {}) {
        if (static_cast<bool>(faulted) != static_cast<bool>(fail)) {
            throw std::invalid_argument(
                "PmodMux::make_plugin_graph requires both faulted and fail callbacks or neither");
        }
        struct DefaultFaultState {
            bool is_faulted{false};
            std::string diag;
        };
        std::shared_ptr<DefaultFaultState> fallback;
        if (!faulted || !fail || !diagnostic) {
            fallback = std::make_shared<DefaultFaultState>();
        }
        if (!faulted) {
            faulted = [fallback]() { return fallback->is_faulted; };
        }
        if (!fail) {
            fail = [fallback](std::string msg) {
                fallback->is_faulted = true;
                if (fallback->diag.empty()) {
                    fallback->diag = std::move(msg);
                }
            };
        }
        if (!diagnostic) {
            diagnostic = [fallback]() { return fallback->diag; };
        }

        plugin::Host::Graph graph;
        graph.nets.reserve(2u + kPinCount);
        graph.nets.push_back(&clk);
        graph.nets.push_back(&reset_n);
        for (const auto& pin : nets_) {
            graph.nets.push_back(pin.get());
        }
        graph.faulted = std::move(faulted);
        graph.fail = std::move(fail);
        graph.diagnostic = std::move(diagnostic);
        return graph;
    }

private:
    std::array<std::unique_ptr<Net>, kPinCount> nets_{};
};

} // namespace vzlab::sim
