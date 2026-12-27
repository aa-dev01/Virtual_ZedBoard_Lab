#include "artifacts.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace vzlab::bench3d_app {

namespace {

std::filesystem::path xdg_or_home(const char* env_var, const std::filesystem::path& home_sub, const char* tail) {
    if (const char* xdg = std::getenv(env_var); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) return p / "vzlab" / tail;
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        const std::filesystem::path p(home);
        if (p.is_absolute()) return p / home_sub / "vzlab" / tail;
    }
    return {};
}

} // namespace

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

bool write_all_fd(int fd, const void* buf, std::size_t len) noexcept {
    const auto* ptr = static_cast<const uint8_t*>(buf);
    for (std::size_t rem = len; rem > 0u;) {
        const ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) return false;
        ptr += static_cast<std::size_t>(n);
        rem -= static_cast<std::size_t>(n);
    }
    return true;
}

bool write_bytes_nofollow(const std::filesystem::path& path, const void* data, std::size_t len) noexcept {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    const bool ok = (len == 0u) || write_all_fd(fd, data, len);
    return (::close(fd) == 0) && ok;
}

bool write_ppm_fd(int fd, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    if (fd < 0) return false;
    const std::size_t pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (w == 0u || h == 0u || pixels / w != h ||
        pixels > (std::numeric_limits<std::size_t>::max() / 4u) || rgba.size() < pixels * 4u) {
        (void)::close(fd);
        return false;
    }
    char hdr[64];
    const int n = std::snprintf(hdr, sizeof(hdr), "P6\n%u %u\n255\n", w, h);
    bool ok = (n > 0 && static_cast<std::size_t>(n) < sizeof(hdr)) && write_all_fd(fd, hdr, static_cast<std::size_t>(n));
    if (ok) {
        std::vector<uint8_t> rgb(static_cast<std::size_t>(w) * 3u);
        for (uint32_t y = 0u; y < h && ok; ++y) {
            for (uint32_t x = 0u; x < w; ++x) {
                const std::size_t s = (static_cast<std::size_t>(y) * w + x) * 4u;
                rgb[x * 3u + 0u] = rgba[s + 0u];
                rgb[x * 3u + 1u] = rgba[s + 1u];
                rgb[x * 3u + 2u] = rgba[s + 2u];
            }
            ok = write_all_fd(fd, rgb.data(), rgb.size());
        }
    }
    return (::close(fd) == 0) && ok;
}

bool write_ppm_from_rgba(const std::filesystem::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    return fd >= 0 && write_ppm_fd(fd, w, h, rgba);
}

std::optional<std::filesystem::path> ensure_private_dir(const std::filesystem::path& base) {
    if (base.empty() || !base.is_absolute()) return std::nullopt;
    std::error_code ec;
    std::filesystem::create_directories(base, ec);
    if (ec) return std::nullopt;
    const int dir_fd = ::open(base.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir_fd < 0) return std::nullopt;
    struct stat st{};
    const uid_t uid = ::geteuid();
    bool ok = (::fstat(dir_fd, &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == uid);
    if (ok && (st.st_mode & 0077u) != 0u) {
        ok = (::fchmod(dir_fd, 0700) == 0 && ::fstat(dir_fd, &st) == 0 && (st.st_mode & 0077u) == 0u);
    }
    (void)::close(dir_fd);
    if (!ok || ::lstat(base.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != uid || (st.st_mode & 0077u) != 0u) {
        return std::nullopt;
    }
    return base;
}

std::optional<std::filesystem::path> ensure_private_screenshot_dir() {
    return ensure_private_dir(xdg_or_home("XDG_CACHE_HOME", ".cache", "screenshots"));
}

std::filesystem::path onboarding_state_path() {
    return xdg_or_home("XDG_STATE_HOME", std::filesystem::path(".local") / "state", "onboarding.state");
}

std::filesystem::path studio_settings_path() {
    return xdg_or_home("XDG_STATE_HOME", std::filesystem::path(".local") / "state", "studio.state");
}

std::optional<std::string> read_private_state_file(const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute()) return std::nullopt;
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return std::nullopt;
    struct stat st{};
    std::optional<std::string> out;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() &&
        st.st_size >= 0 && static_cast<std::size_t>(st.st_size) <= 4096u) {
        std::string buf(static_cast<std::size_t>(st.st_size), '\0');
        std::size_t got = 0u;
        bool ok = true;
        while (got < buf.size()) {
            const ssize_t n = ::read(fd, buf.data() + got, buf.size() - got);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { ok = false; break; }
            got += static_cast<std::size_t>(n);
        }
        if (ok) out = std::move(buf);
    }
    (void)::close(fd);
    return out;
}

bool write_private_state_file(const std::filesystem::path& path, std::string_view contents) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path() || !path.has_filename() || contents.size() > 4096u) {
        return false;
    }
    const auto dir = ensure_private_dir(path.parent_path());
    if (!dir) return false;
    const int dir_fd = ::open(dir->c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir_fd < 0) return false;
    const std::string fn = path.filename().string();
    const std::string tmp = "." + fn + ".tmp." + std::to_string(static_cast<long long>(::getpid()));
    (void)::unlinkat(dir_fd, tmp.c_str(), 0);
    const int fd = ::openat(dir_fd, tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    bool ok = false;
    if (fd >= 0) {
        const bool w = write_all_fd(fd, contents.data(), contents.size());
        const bool c = (::close(fd) == 0);
        ok = w && c && (::renameat(dir_fd, tmp.c_str(), dir_fd, fn.c_str()) == 0);
        if (!ok) (void)::unlinkat(dir_fd, tmp.c_str(), 0);
    }
    (void)::close(dir_fd);
    return ok;
}

} // namespace vzlab::bench3d_app
