#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

std::string json_escape(std::string_view s);
bool write_all_fd(int fd, const void* buf, std::size_t len) noexcept;
bool write_bytes_nofollow(const std::filesystem::path& path, const void* data, std::size_t len) noexcept;
bool write_ppm_fd(
    int fd,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba);
bool write_ppm_from_rgba(
    const std::filesystem::path& path,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba);
std::optional<std::filesystem::path> ensure_private_screenshot_dir();

} // namespace vzlab::bench3d_app
