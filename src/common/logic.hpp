#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

namespace vzlab {

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

// Canonical <=64-bit four-state value: unknown/released bits have zero value bits.
struct Logic {
    uint64_t bits{};
    uint64_t x{};
    uint64_t z{};
    uint8_t width{1};
    static uint64_t mask(unsigned width);
    static Logic known(uint64_t value, unsigned width = 1);
    static Logic unknown(unsigned width = 1);
    static Logic released(unsigned width = 1);
    void validate() const;
    uint64_t binary(const std::string& role) const;
    std::string str() const;
    bool operator==(const Logic&) const = default;
};

enum class Pull { none, up, down };
enum class DriveMode { push_pull, open_drain };
struct Resolution { Logic value; uint64_t contention{}; };
Resolution resolve(unsigned width, Pull pull, std::span<const Logic> drivers);

} // namespace vzlab
