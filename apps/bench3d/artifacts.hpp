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
// Creates (if needed) and verifies an owner-only 0700, non-symlink directory.
std::optional<std::filesystem::path> ensure_private_dir(const std::filesystem::path& base);

// First-launch onboarding state: $XDG_STATE_HOME/vzlab/onboarding.state, falling back to
// $HOME/.local/state/vzlab/onboarding.state. Empty when neither variable is an absolute
// path (never a shared location such as /tmp).
std::filesystem::path onboarding_state_path();
// Text size, theme, lighting rig and recent projects (same directory, "studio.state").
std::filesystem::path studio_settings_path();
// Reads a small private state file (regular, owned by the effective uid, <= 4 KiB, opened
// O_NOFOLLOW). nullopt when missing or unsafe.
std::optional<std::string> read_private_state_file(const std::filesystem::path& path);
// Atomically replaces a small private state file: 0700 owner-verified parent directory,
// 0600 O_NOFOLLOW | O_CLOEXEC temp file, then renameat() over the target.
bool write_private_state_file(const std::filesystem::path& path, std::string_view contents);

} // namespace vzlab::bench3d_app
