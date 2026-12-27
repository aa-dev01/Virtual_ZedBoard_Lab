#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vzlab::bench::d3d {

bool encode_png_rgba(
    uint32_t width, uint32_t height, const uint8_t* rgba,
    std::vector<uint8_t>& out, bool flip_y = false);

bool write_png_rgba(
    const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* rgba,
    std::string& err, bool flip_y = false, bool fail_if_exists = false, bool* already_exists = nullptr);

bool write_png_rgba_unique(
    const std::filesystem::path& dir, const std::string& base_name,
    uint32_t width, uint32_t height, const uint8_t* rgba,
    std::filesystem::path& out_path, std::string& err,
    bool flip_y = false, int max_attempts = 100);

} // namespace vzlab::bench::d3d
