#include "bench/3d/png_writer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace vzlab::bench::d3d {
namespace {

constexpr std::array<uint32_t, 256> kCrc32Table = []() constexpr noexcept {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint32_t c = i;
        for (uint32_t k = 0u; k < 8u; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
        t[i] = c;
    }
    return t;
}();

uint32_t crc32_update(uint32_t crc, const uint8_t* data, std::size_t len) noexcept {
    for (std::size_t i = 0u; i < len; ++i) crc = kCrc32Table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8u);
    return crc;
}

void push_be32(std::vector<uint8_t>& out, uint32_t v) {
    out.insert(out.end(), {static_cast<uint8_t>(v >> 24u), static_cast<uint8_t>(v >> 16u),
                           static_cast<uint8_t>(v >> 8u), static_cast<uint8_t>(v)});
}

void append_chunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, std::size_t len) {
    const uint8_t tag[4] = {static_cast<uint8_t>(type[0]), static_cast<uint8_t>(type[1]),
                            static_cast<uint8_t>(type[2]), static_cast<uint8_t>(type[3])};
    push_be32(out, static_cast<uint32_t>(len));
    out.insert(out.end(), tag, tag + 4);
    if (len > 0u && data != nullptr) out.insert(out.end(), data, data + len);
    uint32_t crc = crc32_update(0xFFFFFFFFu, tag, 4u);
    if (len > 0u && data != nullptr) crc = crc32_update(crc, data, len);
    push_be32(out, crc ^ 0xFFFFFFFFu);
}

bool write_all_fd(int fd, const uint8_t* data, std::size_t len) noexcept {
    std::size_t w = 0u;
    while (w < len) {
        const ssize_t n = ::write(fd, data + w, len - w);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) { errno = EIO; return false; }
        w += static_cast<std::size_t>(n);
    }
    return true;
}

bool stage_png_temp_file(
    const std::filesystem::path& dir, uint32_t w, uint32_t h, const uint8_t* rgba,
    bool flip_y, std::string& out_tmp, std::string& err) {
    out_tmp.clear();
    std::vector<uint8_t> bytes;
    if (!encode_png_rgba(w, h, rgba, bytes, flip_y)) { err = "invalid PNG dimensions or pixel buffer"; return false; }
    std::error_code ec;
    const auto target_dir = dir.empty() ? std::filesystem::path(".") : dir;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir, ec);
        if (ec) { err = "failed to create PNG parent directory: " + ec.message(); return false; }
    }
    std::string tmpl = (target_dir / ".vzlab_png_tmp_XXXXXX").string();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) { err = std::string("failed to create exclusive temporary PNG file: ") + std::strerror(errno); return false; }
    if (::fchmod(fd, 0600) != 0) {
        const int e = errno; (void)::close(fd); (void)::unlink(tmpl.c_str());
        err = std::string("failed to set 0600 mode on temporary PNG file: ") + std::strerror(e); return false;
    }
    const bool wok = write_all_fd(fd, bytes.data(), bytes.size());
    const int we = wok ? 0 : errno;
    const bool cok = (::close(fd) == 0);
    const int ce = cok ? 0 : errno;
    if (!wok || !cok) {
        (void)::unlink(tmpl.c_str());
        err = std::string(wok ? "failed closing temporary PNG file: " : "failed writing PNG payload: ") + std::strerror(wok ? ce : we);
        return false;
    }
    out_tmp = std::move(tmpl);
    return true;
}

} // namespace

bool encode_png_rgba(uint32_t width, uint32_t height, const uint8_t* rgba, std::vector<uint8_t>& out, bool flip_y) {
    out.clear();
    if (width == 0u || height == 0u || rgba == nullptr || width > 16384u || height > 16384u) return false;
    const uint64_t row_bytes_u64 = static_cast<uint64_t>(width) * 4ULL;
    const uint64_t raw_total_u64 = (row_bytes_u64 + 1ULL) * static_cast<uint64_t>(height);
    if (raw_total_u64 > (512ULL * 1024ULL * 1024ULL) || raw_total_u64 > std::numeric_limits<uint32_t>::max()) return false;

    const auto row_bytes = static_cast<std::size_t>(row_bytes_u64);
    const auto raw_total = static_cast<std::size_t>(raw_total_u64);
    std::vector<uint8_t> raw;
    raw.reserve(raw_total);
    uint32_t s1 = 1u, s2 = 0u;
    constexpr uint32_t kMod = 65521u;
    for (uint32_t y = 0u; y < height; ++y) {
        const uint8_t* src = rgba + static_cast<std::size_t>(flip_y ? (height - 1u - y) : y) * row_bytes;
        raw.push_back(0u);
        s2 += s1;
        if (s2 >= kMod) s2 -= kMod;
        raw.insert(raw.end(), src, src + row_bytes);
        // Deferred modulo every <=5552 bytes (RFC 1950 Adler-32 max without uint32 overflow)
        std::size_t x = 0u;
        while (x < row_bytes) {
            const std::size_t chunk = std::min<std::size_t>(row_bytes - x, 5552u);
            for (std::size_t k = 0u; k < chunk; ++k) { s1 += src[x + k]; s2 += s1; }
            s1 %= kMod; s2 %= kMod;
            x += chunk;
        }
    }

    constexpr std::size_t kMaxBlk = 65535u;
    const std::size_t blks = (raw.size() + kMaxBlk - 1u) / kMaxBlk;
    const uint64_t idat_u64 = 2ULL + raw.size() + blks * 5ULL + 4ULL;
    if (idat_u64 > std::numeric_limits<uint32_t>::max()) return false;
    std::vector<uint8_t> zlib;
    zlib.reserve(static_cast<std::size_t>(idat_u64));
    zlib.insert(zlib.end(), {0x78u, 0x01u});
    for (std::size_t off = 0u; off < raw.size();) {
        const std::size_t len = std::min(kMaxBlk, raw.size() - off);
        const auto l16 = static_cast<uint16_t>(len), nl16 = static_cast<uint16_t>(~l16);
        zlib.insert(zlib.end(), {static_cast<uint8_t>((off + len >= raw.size()) ? 1u : 0u),
                                 static_cast<uint8_t>(l16), static_cast<uint8_t>(l16 >> 8u),
                                 static_cast<uint8_t>(nl16), static_cast<uint8_t>(nl16 >> 8u)});
        zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(off),
                    raw.begin() + static_cast<std::ptrdiff_t>(off + len));
        off += len;
    }
    push_be32(zlib, (s2 << 16u) | s1);

    out.reserve(8u + 25u + 12u + zlib.size() + 12u);
    static constexpr std::array<uint8_t, 8> kSig{0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
    out.insert(out.end(), kSig.begin(), kSig.end());
    const std::array<uint8_t, 13> ihdr{
        static_cast<uint8_t>(width >> 24u), static_cast<uint8_t>(width >> 16u), static_cast<uint8_t>(width >> 8u), static_cast<uint8_t>(width),
        static_cast<uint8_t>(height >> 24u), static_cast<uint8_t>(height >> 16u), static_cast<uint8_t>(height >> 8u), static_cast<uint8_t>(height),
        8u, 6u, 0u, 0u, 0u};
    append_chunk(out, "IHDR", ihdr.data(), ihdr.size());
    append_chunk(out, "IDAT", zlib.data(), zlib.size());
    append_chunk(out, "IEND", nullptr, 0u);
    return true;
}

bool write_png_rgba(
    const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* rgba,
    std::string& err, bool flip_y, bool fail_if_exists, bool* already_exists) {
    err.clear();
    if (already_exists) *already_exists = false;
    if (path.empty()) { err = "PNG output path is empty"; return false; }
    std::string tmpl;
    if (!stage_png_temp_file(path.parent_path(), width, height, rgba, flip_y, tmpl, err)) return false;
    if (fail_if_exists) {
        if (::link(tmpl.c_str(), path.c_str()) != 0) {
            const int e = errno; (void)::unlink(tmpl.c_str());
            if (already_exists && e == EEXIST) *already_exists = true;
            err = std::string("atomic no-replace PNG publish failed: ") + std::strerror(e);
            return false;
        }
        (void)::unlink(tmpl.c_str());
        return true;
    }
    std::error_code ec;
    std::filesystem::rename(std::filesystem::path(tmpl), path, ec);
    if (ec) { (void)::unlink(tmpl.c_str()); err = "atomic PNG rename failed: " + ec.message(); return false; }
    return true;
}

bool write_png_rgba_unique(
    const std::filesystem::path& dir, const std::string& base_name,
    uint32_t width, uint32_t height, const uint8_t* rgba,
    std::filesystem::path& out_path, std::string& err, bool flip_y, int max_attempts) {
    err.clear(); out_path.clear();
    if (dir.empty() || base_name.empty() || max_attempts <= 0) { err = "invalid unique PNG output arguments"; return false; }
    if (base_name.find('/') != std::string::npos || base_name.find('\\') != std::string::npos || base_name == "." || base_name == "..") {
        err = "invalid PNG base_name"; return false;
    }
    std::string tmpl;
    if (!stage_png_temp_file(dir, width, height, rgba, flip_y, tmpl, err)) return false;
    for (int a = 0; a < max_attempts; ++a) {
        const auto cand = dir / (a == 0 ? (base_name + ".png") : (base_name + "_" + std::to_string(a) + ".png"));
        if (::link(tmpl.c_str(), cand.c_str()) == 0) { (void)::unlink(tmpl.c_str()); out_path = cand; return true; }
        if (errno == EEXIST) continue;
        const int e = errno; (void)::unlink(tmpl.c_str());
        err = std::string("atomic unique PNG publish failed: ") + std::strerror(e); return false;
    }
    (void)::unlink(tmpl.c_str());
    err = "failed to allocate unique PNG filename after " + std::to_string(max_attempts) + " attempts";
    return false;
}

} // namespace vzlab::bench::d3d
