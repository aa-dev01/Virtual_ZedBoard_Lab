#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace vzlab::bench::d3d {

namespace detail_png {

inline constexpr std::array<uint32_t, 256> make_crc32_table() noexcept {
    std::array<uint32_t, 256> tbl{};
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint32_t c = i;
        for (uint32_t k = 0u; k < 8u; ++k) {
            c = ((c & 1u) != 0u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
        }
        tbl[i] = c;
    }
    return tbl;
}

inline constexpr auto kCrc32Table = make_crc32_table();

inline uint32_t crc32_update(uint32_t crc, const uint8_t* data, std::size_t len) noexcept {
    uint32_t c = crc;
    for (std::size_t i = 0u; i < len; ++i) {
        c = kCrc32Table[(c ^ data[i]) & 0xFFu] ^ (c >> 8u);
    }
    return c;
}

inline uint32_t crc32_chunk(const char type[4], const uint8_t* data, std::size_t len) noexcept {
    uint32_t c = 0xFFFFFFFFu;
    const uint8_t tag[4] = {
        static_cast<uint8_t>(type[0]),
        static_cast<uint8_t>(type[1]),
        static_cast<uint8_t>(type[2]),
        static_cast<uint8_t>(type[3]),
    };
    c = crc32_update(c, tag, 4u);
    if (len > 0u && data != nullptr) {
        c = crc32_update(c, data, len);
    }
    return c ^ 0xFFFFFFFFu;
}

inline void push_be32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

inline void push_le16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

inline void append_png_chunk(
    std::vector<uint8_t>& out,
    const char type[4],
    const uint8_t* data,
    std::size_t len) {
    push_be32(out, static_cast<uint32_t>(len));
    out.push_back(static_cast<uint8_t>(type[0]));
    out.push_back(static_cast<uint8_t>(type[1]));
    out.push_back(static_cast<uint8_t>(type[2]));
    out.push_back(static_cast<uint8_t>(type[3]));
    if (len > 0u && data != nullptr) {
        out.insert(out.end(), data, data + len);
    }
    push_be32(out, crc32_chunk(type, data, len));
}

inline bool write_all_fd(int fd, const uint8_t* data, std::size_t len) noexcept {
    std::size_t written = 0u;
    while (written < len) {
        const ssize_t n = ::write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            errno = EIO;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

} // namespace detail_png

inline bool encode_png_rgba(
    uint32_t width,
    uint32_t height,
    const uint8_t* rgba,
    std::vector<uint8_t>& out,
    bool flip_y = false) {
    out.clear();
    if (width == 0u || height == 0u || rgba == nullptr) {
        return false;
    }
    // Bound image size against integer overflow and unreasonable allocations (max 16384x16384).
    if (width > 16384u || height > 16384u) {
        return false;
    }
    const uint64_t row_bytes_u64 = static_cast<uint64_t>(width) * 4ULL;
    const uint64_t filtered_row_u64 = row_bytes_u64 + 1ULL;
    const uint64_t raw_total_u64 = filtered_row_u64 * static_cast<uint64_t>(height);
    if (raw_total_u64 > (512ULL * 1024ULL * 1024ULL) ||
        raw_total_u64 > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
        return false;
    }

    const std::size_t row_bytes = static_cast<std::size_t>(row_bytes_u64);
    const std::size_t raw_total = static_cast<std::size_t>(raw_total_u64);

    // Build filtered scanlines (filter type 0 = None per scanline) + Adler-32
    std::vector<uint8_t> raw;
    raw.reserve(raw_total);
    uint32_t adler_s1 = 1u;
    uint32_t adler_s2 = 0u;
    constexpr uint32_t kAdlerMod = 65521u;

    for (uint32_t y = 0u; y < height; ++y) {
        const uint32_t src_y = flip_y ? (height - 1u - y) : y;
        const uint8_t* src_row = rgba + static_cast<std::size_t>(src_y) * row_bytes;
        raw.push_back(0u);
        adler_s2 += adler_s1;
        if (adler_s2 >= kAdlerMod) {
            adler_s2 -= kAdlerMod;
        }
        raw.insert(raw.end(), src_row, src_row + row_bytes);
        for (std::size_t x = 0u; x < row_bytes; ++x) {
            adler_s1 += src_row[x];
            if (adler_s1 >= kAdlerMod) {
                adler_s1 -= kAdlerMod;
            }
            adler_s2 += adler_s1;
            if (adler_s2 >= kAdlerMod) {
                adler_s2 -= kAdlerMod;
            }
        }
    }
    const uint32_t adler32 = (adler_s2 << 16u) | adler_s1;

    // Wrap filtered data in RFC 1950 zlib header + RFC 1951 stored deflate blocks (<= 65535 B each)
    constexpr std::size_t kMaxBlock = 65535u;
    const std::size_t block_count = (raw.size() + kMaxBlock - 1u) / kMaxBlock;
    const uint64_t idat_size_u64 = 2ULL + raw.size() + block_count * 5ULL + 4ULL;
    if (idat_size_u64 > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
        return false;
    }

    std::vector<uint8_t> zlib_stream;
    zlib_stream.reserve(static_cast<std::size_t>(idat_size_u64));
    zlib_stream.push_back(0x78u); // CMF: Deflate, 32 KiB window
    zlib_stream.push_back(0x01u); // FLG: FCHECK so (0x78*256 + 0x01) % 31 == 0

    std::size_t offset = 0u;
    while (offset < raw.size()) {
        const std::size_t chunk_len = std::min(kMaxBlock, raw.size() - offset);
        const bool is_final = (offset + chunk_len) >= raw.size();
        const uint16_t len16 = static_cast<uint16_t>(chunk_len);
        const uint16_t nlen16 = static_cast<uint16_t>(~len16);

        zlib_stream.push_back(is_final ? 0x01u : 0x00u); // BFINAL | BTYPE=00 (stored)
        detail_png::push_le16(zlib_stream, len16);
        detail_png::push_le16(zlib_stream, nlen16);
        zlib_stream.insert(zlib_stream.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
                           raw.begin() + static_cast<std::ptrdiff_t>(offset + chunk_len));
        offset += chunk_len;
    }
    detail_png::push_be32(zlib_stream, adler32);

    // Assemble final PNG byte stream: signature + IHDR + IDAT + IEND
    out.reserve(8u + 25u + 12u + zlib_stream.size() + 12u);
    static constexpr std::array<uint8_t, 8> kPngSig{
        0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
    out.insert(out.end(), kPngSig.begin(), kPngSig.end());

    std::array<uint8_t, 13> ihdr{};
    ihdr[0] = static_cast<uint8_t>((width >> 24u) & 0xFFu);
    ihdr[1] = static_cast<uint8_t>((width >> 16u) & 0xFFu);
    ihdr[2] = static_cast<uint8_t>((width >> 8u) & 0xFFu);
    ihdr[3] = static_cast<uint8_t>(width & 0xFFu);
    ihdr[4] = static_cast<uint8_t>((height >> 24u) & 0xFFu);
    ihdr[5] = static_cast<uint8_t>((height >> 16u) & 0xFFu);
    ihdr[6] = static_cast<uint8_t>((height >> 8u) & 0xFFu);
    ihdr[7] = static_cast<uint8_t>(height & 0xFFu);
    ihdr[8] = 8u;  // bit depth = 8
    ihdr[9] = 6u;  // color type = 6 (RGBA)
    ihdr[10] = 0u; // compression = deflate
    ihdr[11] = 0u; // filter = adaptive
    ihdr[12] = 0u; // interlace = none
    detail_png::append_png_chunk(out, "IHDR", ihdr.data(), ihdr.size());
    detail_png::append_png_chunk(out, "IDAT", zlib_stream.data(), zlib_stream.size());
    detail_png::append_png_chunk(out, "IEND", nullptr, 0u);
    return true;
}

namespace detail_png {

inline bool stage_png_temp_file(
    const std::filesystem::path& dir,
    uint32_t width,
    uint32_t height,
    const uint8_t* rgba,
    bool flip_y,
    std::string& out_tmp_path,
    std::string& err) {
    out_tmp_path.clear();
    std::vector<uint8_t> bytes;
    if (!encode_png_rgba(width, height, rgba, bytes, flip_y)) {
        err = "invalid PNG dimensions or pixel buffer";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path target_dir = dir.empty() ? std::filesystem::path(".") : dir;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            err = "failed to create PNG parent directory: " + ec.message();
            return false;
        }
    }

    std::string tmpl = (target_dir / ".vzlab_png_tmp_XXXXXX").string();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) {
        err = std::string("failed to create exclusive temporary PNG file: ") + std::strerror(errno);
        return false;
    }

    if (::fchmod(fd, 0600) != 0) {
        const int saved_errno = errno;
        (void)::close(fd);
        (void)::unlink(tmpl.c_str());
        err = std::string("failed to set 0600 mode on temporary PNG file: ") + std::strerror(saved_errno);
        return false;
    }

    const bool write_ok = write_all_fd(fd, bytes.data(), bytes.size());
    const int write_errno = write_ok ? 0 : errno;
    const bool close_ok = (::close(fd) == 0);
    const int close_errno = close_ok ? 0 : errno;
    if (!write_ok || !close_ok) {
        (void)::unlink(tmpl.c_str());
        err = std::string(write_ok ? "failed closing temporary PNG file: " : "failed writing PNG payload: ") +
              std::strerror(write_ok ? close_errno : write_errno);
        return false;
    }

    out_tmp_path = std::move(tmpl);
    return true;
}

} // namespace detail_png

inline bool write_png_rgba(
    const std::filesystem::path& path,
    uint32_t width,
    uint32_t height,
    const uint8_t* rgba,
    std::string& err,
    bool flip_y = false,
    bool fail_if_exists = false,
    bool* already_exists = nullptr) {
    err.clear();
    if (already_exists != nullptr) {
        *already_exists = false;
    }
    if (path.empty()) {
        err = "PNG output path is empty";
        return false;
    }

    std::string tmpl;
    if (!detail_png::stage_png_temp_file(path.parent_path(), width, height, rgba, flip_y, tmpl, err)) {
        return false;
    }
    const std::filesystem::path tmp_path(tmpl);

    if (fail_if_exists) {
        if (::link(tmpl.c_str(), path.c_str()) != 0) {
            const int saved_errno = errno;
            (void)::unlink(tmpl.c_str());
            if (already_exists != nullptr && saved_errno == EEXIST) {
                *already_exists = true;
            }
            err = std::string("atomic no-replace PNG publish failed: ") + std::strerror(saved_errno);
            return false;
        }
        (void)::unlink(tmpl.c_str());
        return true;
    }

    std::error_code ec;
    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        const std::string rename_msg = ec.message();
        (void)::unlink(tmpl.c_str());
        err = "atomic PNG rename failed: " + rename_msg;
        return false;
    }
    return true;
}

inline bool write_png_rgba_unique(
    const std::filesystem::path& dir,
    const std::string& base_name,
    uint32_t width,
    uint32_t height,
    const uint8_t* rgba,
    std::filesystem::path& out_path,
    std::string& err,
    bool flip_y = false,
    int max_attempts = 100) {
    err.clear();
    out_path.clear();
    if (dir.empty() || base_name.empty() || max_attempts <= 0) {
        err = "invalid unique PNG output arguments";
        return false;
    }
    if (base_name.find('/') != std::string::npos ||
        base_name.find('\\') != std::string::npos ||
        base_name == "." || base_name == "..") {
        err = "invalid PNG base_name";
        return false;
    }

    std::string tmpl;
    if (!detail_png::stage_png_temp_file(dir, width, height, rgba, flip_y, tmpl, err)) {
        return false;
    }

    for (int attempt = 0; attempt < max_attempts; ++attempt) {
        const std::string filename = (attempt == 0)
            ? (base_name + ".png")
            : (base_name + "_" + std::to_string(attempt) + ".png");
        const std::filesystem::path candidate = dir / filename;
        if (::link(tmpl.c_str(), candidate.c_str()) == 0) {
            (void)::unlink(tmpl.c_str());
            out_path = candidate;
            return true;
        }
        const int saved_errno = errno;
        if (saved_errno == EEXIST) {
            continue;
        }
        (void)::unlink(tmpl.c_str());
        err = std::string("atomic unique PNG publish failed: ") + std::strerror(saved_errno);
        return false;
    }

    (void)::unlink(tmpl.c_str());
    err = "failed to allocate unique PNG filename after " + std::to_string(max_attempts) + " attempts";
    return false;
}

} // namespace vzlab::bench::d3d
