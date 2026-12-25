#include "bench/3d/board_model.hpp"

#include <cmath>

namespace vzlab::bench::d3d {

uint64_t board_layout_hash() noexcept {
    static const uint64_t kHash = []() noexcept {
        uint64_t h = 14695981039346656037ULL;
        h = fnv1a64_float(kBoardWidthMm, h);
        h = fnv1a64_float(kBoardDepthMm, h);
        h = fnv1a64_float(kBoardThicknessMm, h);
        h = fnv1a64_float(kBoardStandoffHeightMm, h);
        for (const auto& p : kBoardParts) {
            h = fnv1a64_val(p.id, h);
            const auto kind_u8 = static_cast<uint8_t>(p.kind);
            h = fnv1a64_val(kind_u8, h);
            h = fnv1a64_bytes(p.name.data(), p.name.size(), h);
            h = fnv1a64_bytes(p.silkscreen.data(), p.silkscreen.size(), h);
            h = fnv1a64_float(p.center_mm.x, h);
            h = fnv1a64_float(p.center_mm.y, h);
            h = fnv1a64_float(p.center_mm.z, h);
            h = fnv1a64_float(p.size_mm.x, h);
            h = fnv1a64_float(p.size_mm.y, h);
            h = fnv1a64_float(p.size_mm.z, h);
            h = fnv1a64_float(p.yaw_deg, h);
            h = fnv1a64_val(p.signal_net_id, h);
            h = fnv1a64_val(p.bit_index, h);
            h = fnv1a64_val(p.emissive_index, h);
            h = fnv1a64_val(p.variant, h);
        }
        return h;
    }();
    return kHash;
}

const std::array<PmodPinSpec, 32>& cached_pmod_pin_specs() noexcept {
    static const std::array<PmodPinSpec, 32> kPins = []() noexcept {
        std::array<PmodPinSpec, 32> out{};
        constexpr std::array<std::string_view, 4> kPortNames{"JA", "JB", "JC", "JD"};
        constexpr std::array<uint32_t, 4> kBaseNets{27u, 35u, 43u, 51u};
        constexpr std::array<uint8_t, 8> kPinNums{1u, 2u, 3u, 4u, 7u, 8u, 9u, 10u};
        std::size_t idx = 0u;
        for (std::size_t p = 0; p < 4u; ++p) {
            const PartSpec* hdr = find_part_by_name(kPortNames[p]);
            if (hdr == nullptr) continue;
            const float rad = hdr->yaw_deg * kDegToRad;
            const float c = std::cos(rad), s = std::sin(rad);
            const float pin_y = kBoardThicknessMm + 2.6f;
            for (std::size_t row = 0; row < 2u; ++row) {
                const float lz = (row == 0u) ? -4.30f : -1.76f;
                for (std::size_t col = 0; col < 4u; ++col) {
                    const float lx = (static_cast<float>(5 - static_cast<int>(col)) - 2.5f) * 2.54f;
                    const float wx = hdr->center_mm.x + lx * c + lz * s;
                    const float wz = hdr->center_mm.z - lx * s + lz * c;
                    const std::size_t local_sig = row * 4u + col;
                    out[idx++] = PmodPinSpec{
                        kBaseNets[p] + static_cast<uint32_t>(local_sig),
                        kPortNames[p],
                        kPinNums[local_sig],
                        OBB::from_center_size_yaw({wx, pin_y, wz}, {2.0f, 5.0f, 2.0f}, hdr->yaw_deg),
                        {wx, kBoardThicknessMm + ((row == 0u) ? 4.8f : 2.3f), wz},
                    };
                }
            }
        }
        return out;
    }();
    return kPins;
}

const std::array<OBB, kBoardParts.size()>& cached_board_obbs() noexcept {
    static const std::array<OBB, kBoardParts.size()> kObbs = []() noexcept {
        std::array<OBB, kBoardParts.size()> out{};
        for (std::size_t i = 0; i < kBoardParts.size(); ++i) {
            out[i] = OBB::from_center_size_yaw(
                kBoardParts[i].center_mm, kBoardParts[i].size_mm, kBoardParts[i].yaw_deg);
        }
        return out;
    }();
    return kObbs;
}

} // namespace vzlab::bench::d3d
