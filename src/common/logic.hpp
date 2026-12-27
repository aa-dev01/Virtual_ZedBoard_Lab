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
    static inline uint64_t mask(unsigned n) {
        if (n == 0 || n > 64) throw Error("logic width must be 1..64");
        return n == 64 ? UINT64_MAX : (uint64_t{1} << n) - 1;
    }
    static inline Logic known(uint64_t v, unsigned n = 1) {
        const auto m = mask(n);
        if (v & ~m) throw Error("logic value exceeds declared width");
        return {v, 0, 0, static_cast<uint8_t>(n)};
    }
    static inline Logic unknown(unsigned n = 1) { return {0, mask(n), 0, static_cast<uint8_t>(n)}; }
    static inline Logic released(unsigned n = 1) { return {0, 0, mask(n), static_cast<uint8_t>(n)}; }
    inline void validate() const {
        const auto m = mask(width);
        if (((bits | x | z) & ~m) || (x & z) || (bits & (x | z)))
            throw Error("noncanonical four-state value or overlapping X/Z masks");
    }
    uint64_t binary(const std::string& role) const;
    std::string str() const;
    bool operator==(const Logic&) const = default;
};

enum class Pull { none, up, down };
enum class DriveMode { push_pull, open_drain };
struct Resolution { Logic value; uint64_t contention{}; };
inline Resolution resolve(unsigned width, Pull pull, std::span<const Logic> drivers) {
    const auto m = Logic::mask(width);
    const size_t n = drivers.size();
    if (n == 1u) {
        const auto& d = drivers[0];
        d.validate();
        if (d.width != width) throw Error("driver/net width mismatch");
        if (!d.z || pull == Pull::none) return {d, 0};
        return {{d.bits | (pull == Pull::up ? d.z : 0), d.x, 0, static_cast<uint8_t>(width)}, 0};
    }
    if (n == 2u) {
        const auto& a = drivers[0];
        const auto& b = drivers[1];
        a.validate();
        if (a.width != width) throw Error("driver/net width mismatch");
        b.validate();
        if (b.width != width) throw Error("driver/net width mismatch");
        const uint64_t zeros = (m & ~(a.bits | a.x | a.z)) | (m & ~(b.bits | b.x | b.z));
        const uint64_t ones = a.bits | b.bits;
        const uint64_t contention = zeros & ones;
        const uint64_t unknown = a.x | b.x | contention;
        const uint64_t floating = a.z & b.z;
        return {{(ones & ~unknown) | (pull == Pull::up ? floating : 0), unknown,
                 pull == Pull::none ? floating : 0, static_cast<uint8_t>(width)}, contention};
    }
    uint64_t zeros = 0, ones = 0, unknown = 0;
    for (const auto& d : drivers) {
        d.validate();
        if (d.width != width) throw Error("driver/net width mismatch");
        unknown |= d.x;
        ones |= d.bits;
        zeros |= m & ~(d.bits | d.x | d.z);
    }
    const auto contention = zeros & ones;
    unknown |= contention;
    const auto floating = m & ~(zeros | ones | unknown);
    return {{(ones & ~unknown) | (pull == Pull::up ? floating : 0), unknown,
             pull == Pull::none ? floating : 0, static_cast<uint8_t>(width)}, contention};
}

} // namespace vzlab
