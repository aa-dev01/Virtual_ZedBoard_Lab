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
    std::size_t rem = len;
    while (rem > 0u) {
        const ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        ptr += static_cast<std::size_t>(n);
        rem -= static_cast<std::size_t>(n);
    }
    return true;
}

bool write_bytes_nofollow(const std::filesystem::path& path, const void* data, std::size_t len) noexcept {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    const bool ok = (len == 0u) || write_all_fd(fd, data, len);
    const bool closed_ok = (::close(fd) == 0);
    return ok && closed_ok;
}

bool write_ppm_fd(
    int fd,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba) {
    if (fd < 0) {
        return false;
    }
    if (w == 0u || h == 0u) {
        (void)::close(fd);
        return false;
    }
    const std::size_t pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (pixels / static_cast<std::size_t>(w) != static_cast<std::size_t>(h) ||
        pixels > (std::numeric_limits<std::size_t>::max() / 4u) ||
        rgba.size() < pixels * 4u) {
        (void)::close(fd);
        return false;
    }
    char header[64];
    const int hdr_len = std::snprintf(header, sizeof(header), "P6\n%u %u\n255\n", w, h);
    bool ok = (hdr_len > 0 && static_cast<std::size_t>(hdr_len) < sizeof(header)) &&
              write_all_fd(fd, header, static_cast<std::size_t>(hdr_len));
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
    const bool closed_ok = (::close(fd) == 0);
    return ok && closed_ok;
}

bool write_ppm_from_rgba(
    const std::filesystem::path& path,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    return write_ppm_fd(fd, w, h, rgba);
}

std::optional<std::filesystem::path> ensure_private_screenshot_dir() {
    std::filesystem::path base;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) {
            base = p / "vzlab" / "screenshots";
        }
    }
    if (base.empty()) {
        if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
            const std::filesystem::path p(home);
            if (p.is_absolute()) {
                base = p / ".cache" / "vzlab" / "screenshots";
            }
        }
    }
    if (base.empty()) {
        return std::nullopt;
    }
    return ensure_private_dir(base);
}

namespace {

// Creates (if needed) and verifies an owner-only 0700 directory that is not a symlink.
std::optional<std::filesystem::path> ensure_private_dir_impl(const std::filesystem::path& base) {
    std::error_code ec;
    std::filesystem::create_directories(base, ec);
    if (ec) {
        return std::nullopt;
    }
    const int dir_fd = ::open(base.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir_fd < 0) {
        return std::nullopt;
    }
    struct stat fd_st{};
    bool fd_ok = (::fstat(dir_fd, &fd_st) == 0 &&
                  S_ISDIR(fd_st.st_mode) &&
                  fd_st.st_uid == ::geteuid());
    if (fd_ok && (fd_st.st_mode & 0077u) != 0u) {
        fd_ok = (::fchmod(dir_fd, 0700) == 0) &&
                (::fstat(dir_fd, &fd_st) == 0) &&
                ((fd_st.st_mode & 0077u) == 0u);
    }
    (void)::close(dir_fd);
    if (!fd_ok) {
        return std::nullopt;
    }
    struct stat st{};
    if (::lstat(base.c_str(), &st) != 0 ||
        !S_ISDIR(st.st_mode) ||
        st.st_uid != ::geteuid() ||
        (st.st_mode & 0077u) != 0u) {
        return std::nullopt;
    }
    return base;
}

} // namespace

std::optional<std::filesystem::path> ensure_private_dir(const std::filesystem::path& base) {
    if (base.empty() || !base.is_absolute()) {
        return std::nullopt;
    }
    return ensure_private_dir_impl(base);
}

static std::filesystem::path private_state_path(const char* file_name) {
    if (const char* xdg = std::getenv("XDG_STATE_HOME"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) {
            return p / "vzlab" / file_name;
        }
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        const std::filesystem::path p(home);
        if (p.is_absolute()) {
            return p / ".local" / "state" / "vzlab" / file_name;
        }
    }
    return {};
}

std::filesystem::path onboarding_state_path() {
    return private_state_path("onboarding.state");
}

std::filesystem::path studio_settings_path() {
    return private_state_path("studio.state");
}

std::optional<std::string> read_private_state_file(const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute()) {
        return std::nullopt;
    }
    // O_NONBLOCK: a FIFO planted at the path must not hang startup before the S_ISREG check
    // below rejects it (no effect on regular-file reads).
    const int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return std::nullopt;
    }
    constexpr std::size_t kMaxBytes = 4096u;
    struct stat st{};
    std::optional<std::string> out;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() &&
        st.st_size >= 0 && static_cast<std::size_t>(st.st_size) <= kMaxBytes) {
        std::string buf(static_cast<std::size_t>(st.st_size), '\0');
        std::size_t got = 0u;
        bool ok = true;
        while (got < buf.size()) {
            const ssize_t n = ::read(fd, buf.data() + got, buf.size() - got);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                ok = false;
                break;
            }
            got += static_cast<std::size_t>(n);
        }
        if (ok) {
            out = std::move(buf);
        }
    }
    (void)::close(fd);
    return out;
}

bool write_private_state_file(const std::filesystem::path& path, std::string_view contents) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path() || !path.has_filename() ||
        contents.size() > 4096u) {
        return false;
    }
    const auto dir = ensure_private_dir(path.parent_path());
    if (!dir.has_value()) {
        return false;
    }
    const int dir_fd = ::open(dir->c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir_fd < 0) {
        return false;
    }
    const std::string filename = path.filename().string();
    const std::string tmp_name = "." + filename + ".tmp." + std::to_string(static_cast<long long>(::getpid()));
    (void)::unlinkat(dir_fd, tmp_name.c_str(), 0);
    const int fd = ::openat(dir_fd, tmp_name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        (void)::close(dir_fd);
        return false;
    }
    const bool write_ok = write_all_fd(fd, contents.data(), contents.size());
    const bool close_ok = (::close(fd) == 0);
    bool ok = write_ok && close_ok &&
              ::renameat(dir_fd, tmp_name.c_str(), dir_fd, filename.c_str()) == 0;
    if (!ok) {
        (void)::unlinkat(dir_fd, tmp_name.c_str(), 0);
    }
    (void)::close(dir_fd);
    return ok;
}

} // namespace vzlab::bench3d_app
