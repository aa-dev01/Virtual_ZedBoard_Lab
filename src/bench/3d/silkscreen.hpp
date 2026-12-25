#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint64_t kPcbCacheMagicV2 = 0x565A503250434232ULL; // "VZP2PCB2"
inline constexpr uint32_t kPcbCacheVersionV2 = 2u;
inline constexpr uint32_t kPcbAtlasGeneratorVersion = 201u;

struct PcbMipLevel {
    uint32_t width{};
    uint32_t height{};
    std::vector<uint8_t> rgba;
};

struct PcbTextureSet {
    uint32_t width{};
    uint32_t height{};
    std::vector<uint8_t> albedo_ao_rgba;
    std::vector<uint8_t> material_normal_rgba;
    std::vector<PcbMipLevel> albedo_ao_mips;
    std::vector<PcbMipLevel> material_normal_mips;

    uint64_t hash() const noexcept;
};

PcbTextureSet bake_pcb_textures(uint32_t size = 2048u);
std::filesystem::path cache_file_path(uint32_t size, const std::filesystem::path& override_dir = {});
bool save_pcb_cache(const PcbTextureSet& tex, const std::filesystem::path& path);
std::optional<PcbTextureSet> load_pcb_cache(const std::filesystem::path& path, uint32_t expected_size);
PcbTextureSet load_or_bake_pcb_textures(uint32_t size = 2048u, const std::filesystem::path& override_dir = {});

} // namespace vzlab::bench::d3d
