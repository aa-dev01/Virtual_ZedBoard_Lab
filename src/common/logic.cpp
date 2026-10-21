#include "common/logic.hpp"

namespace vzlab {

uint64_t Logic::mask(unsigned n) {
    if (n == 0 || n > 64) throw Error("logic width must be 1..64");
    return n == 64 ? UINT64_MAX : (uint64_t{1} << n) - 1;
}
Logic Logic::known(uint64_t v, unsigned n) {
    const auto m = mask(n);
    if (v & ~m) throw Error("logic value exceeds declared width");
    return {v, 0, 0, static_cast<uint8_t>(n)};
}
Logic Logic::unknown(unsigned n) { return {0, mask(n), 0, static_cast<uint8_t>(n)}; }
Logic Logic::released(unsigned n) { return {0, 0, mask(n), static_cast<uint8_t>(n)}; }
void Logic::validate() const {
    const auto m = mask(width);
    if (((bits | x | z) & ~m) || (x & z) || (bits & (x | z)))
        throw Error("noncanonical four-state value or overlapping X/Z masks");
}
uint64_t Logic::binary(const std::string& role) const {
    validate();
    if (x || z) throw Error("binary RTL input " + role + " received " + str());
    return bits;
}
std::string Logic::str() const {
    std::string s;
    for (unsigned i = width; i > 0; --i) {
        auto b = uint64_t{1} << (i - 1);
        s += (x & b) ? 'X' : (z & b) ? 'Z' : (bits & b) ? '1' : '0';
    }
    return s;
}
Resolution resolve(unsigned width, Pull pull, std::span<const Logic> drivers) {
    const auto m = Logic::mask(width);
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
