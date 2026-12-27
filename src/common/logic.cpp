#include "common/logic.hpp"

namespace vzlab {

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

} // namespace vzlab
