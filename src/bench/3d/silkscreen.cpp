#include "bench/3d/silkscreen.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <initializer_list>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace vzlab::bench::d3d {
namespace {

uint32_t normalize_tex_size(uint32_t size) noexcept {
    uint32_t s = std::clamp(size, 256u, 4096u);
    uint32_t pot = 256u;
    while (pot < s && pot < 4096u) pot <<= 1u;
    return pot;
}

uint64_t pcb_cache_key_hash(uint32_t size) noexcept {
    uint64_t h = 14695981039346656037ULL;
    h = fnv1a64_val(kPcbAtlasGeneratorVersion, h);
    h = fnv1a64_val(normalize_tex_size(size), h);
    return fnv1a64_val(board_layout_hash(), h);
}

// ============================================================================
// Packed Constexpr Gerber / Altium Vector Stroke Font (4 hex nibbles/segment)
// ============================================================================
struct StrokeSeg { uint8_t x0{}, y0{}, x1{}, y1{}; };
struct VectorGlyph { uint8_t advance{6u}, count{0u}; std::array<StrokeSeg, 10> segs{}; };

constexpr uint8_t hex_nib(char c) noexcept {
    return (c >= '0' && c <= '9') ? static_cast<uint8_t>(c - '0')
                                  : static_cast<uint8_t>(10 + (c - 'a'));
}

struct PackedGlyphSpec { char ch; uint8_t adv; std::string_view data; };

constexpr std::array<PackedGlyphSpec, 72> kPackedGlyphs{{
    {' ', 6, ""}, {'.', 4, "2c2c"}, {',', 4, "2c1e"}, {'-', 7, "1767"}, {'_', 8, "0d8d"},
    {'/', 8, "1c72"}, {':', 4, "26262b2b"}, {'+', 8, "1777444a"}, {'(', 6, "4124242a2a4d"}, {')', 6, "2144444a4a2d"},
    {'0',10, "22727284848a8a7c7c2c2c1a1a1414222a74"}, {'1', 8, "2442424c2c6c"},
    {'2',10, "1432326262848486861c1c8c"}, {'3',10, "133232626284846747676789898a8a6c6c3c3c1b"},
    {'4',10, "6c6262191989"}, {'5',10, "8222221616666688888a8a6c6c2c2c1b"},
    {'6',10, "72323215151a1a3c3c6c6c8a8a8888666616"}, {'7',10, "1282823c"},
    {'8',10, "326262848467673737141432371a1a3c3c6c6c8a"}, {'9',10, "86363614143232626284848a8a6c6c2c"},
    {'A',10, "1c424252528c2979"}, {'B',10, "121c12626284846717676789896c6c1c"},
    {'C',10, "846262323214141a1a3c3c6c6c8a"}, {'D',10, "121c125252858589895c5c1c"},
    {'E', 9, "121c127217671c7c"}, {'F', 9, "121c12721767"},
    {'G',10, "846262323214141a1a3c3c7c7c8a8a878757"}, {'H',10, "121c828c1787"},
    {'I', 6, "1252323c1c5c"}, {'J', 9, "2272626a6a4c4c2c2c1a"},
    {'K',10, "121c8218468c"}, {'L', 9, "121c1c7c"}, {'M',11, "1c1212585892929c"},
    {'N',10, "1c12128c8c82"}, {'O',10, "32626284848a8a6c6c3c3c1a1a141432"},
    {'P',10, "1c1212626284848585676717"}, {'Q',10, "32626284848a8a6c6c3c3c1a1a141432598d"},
    {'R',10, "1c1212626284848585676717578c"}, {'S',10, "836262323214143737676789896c6c3c3c1b"},
    {'T',10, "1292525c"}, {'U',10, "121a1a3c3c6c6c8a8a82"}, {'V',10, "125c5c92"},
    {'W',12, "123c3c66669c9cb2"}, {'X',10, "128c821c"}, {'Y',10, "12579257575c"}, {'Z',10, "1282821c1c8c"},
    {'a', 9, "26666678787c7929291a1a2c2c7c"}, {'b', 9, "121c173636666678787a7a6c6c1c"},
    {'c', 8, "775656363618181a1a3c3c5c5c7b"}, {'d', 9, "727c775656363618181a1a3c3c7c"},
    {'e', 9, "19797977775656363618181a1a3c3c7c"}, {'f', 7, "62424233333c1666"},
    {'g', 9, "767d7d5e5e2e775656363618181a1a3c3c7c"}, {'h', 9, "121c173636666678787c"},
    {'i', 4, "2323262c"}, {'j', 5, "3333363d3d1e"}, {'k', 8, "121c7619387c"}, {'l', 4, "222c"},
    {'m',11, "161c17363657575c57767697979c"}, {'n', 9, "161c173636666678787c"},
    {'o', 9, "36565678787a7a5c5c3c3c1a1a181836"}, {'p', 9, "161e173636565678787a7a5c5c1c"},
    {'q', 9, "767e775656363618181a1a3c3c7c"}, {'r', 7, "161c18363666"},
    {'s', 8, "77565626261717292969697a7a6c6c2c2c1b"}, {'t', 7, "333b3b5c5c6c1666"},
    {'u', 9, "161a1a3c3c6c6c7a767c"}, {'v', 8, "164c4c76"}, {'w',11, "163c3c58587c7c96"},
    {'x', 8, "167c761c"}, {'y', 9, "164c762e"}, {'z', 8, "1676761c1c7c"},
}};

constexpr std::array<VectorGlyph, 128> kGlyphLut = []() constexpr noexcept {
    std::array<VectorGlyph, 128> lut{};
    for (const auto& sp : kPackedGlyphs) {
        VectorGlyph g{sp.adv, static_cast<uint8_t>(sp.data.size() / 4u), {}};
        for (uint8_t i = 0u; i < g.count; ++i) {
            const std::size_t o = static_cast<std::size_t>(i) * 4u;
            g.segs[i] = {hex_nib(sp.data[o]), hex_nib(sp.data[o + 1u]), hex_nib(sp.data[o + 2u]), hex_nib(sp.data[o + 3u])};
        }
        lut[static_cast<unsigned char>(sp.ch)] = g;
    }
    return lut;
}();

inline const VectorGlyph& vector_glyph(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return (u < 128u) ? kGlyphLut[u] : kGlyphLut[0];
}

inline float smoothstep_f(float e0, float e1, float x) noexcept {
    if (std::abs(e1 - e0) < 1e-6f) return (x >= e1) ? 1.0f : 0.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float dist_sq_seg(float px, float py, float x0, float y0, float vx, float vy, float len2) noexcept {
    const float t = (len2 > 1e-6f) ? std::clamp(((px - x0) * vx + (py - y0) * vy) / len2, 0.0f, 1.0f) : 0.0f;
    const float dx = px - (x0 + t * vx), dy = py - (y0 + t * vy);
    return dx * dx + dy * dy;
}

struct InkStyle { uint8_t r{240u}, g{242u}, b{238u}, rough{148u}, metal{0u}; float h_um{44.0f}; };
constexpr InkStyle kSilkWhite{240u, 242u, 238u, 148u, 0u, 44.0f};
constexpr InkStyle kSilkEmerald{16u, 92u, 62u, 138u, 0u, 45.0f};
constexpr InkStyle kSilkDark{22u, 25u, 30u, 168u, 0u, 56.0f};

struct PcbCanvas {
    uint32_t size;
    float px_per_mm_x, px_per_mm_y;
    std::vector<uint8_t> albedo_ao, mat_norm;
    std::vector<float> height_um;

    explicit PcbCanvas(uint32_t s)
        : size(s), px_per_mm_x(static_cast<float>(s) / kBoardWidthMm), px_per_mm_y(static_cast<float>(s) / kBoardDepthMm)
        , albedo_ao(static_cast<std::size_t>(s) * s * 4u, 255u)
        , mat_norm(static_cast<std::size_t>(s) * s * 4u, 128u)
        , height_um(static_cast<std::size_t>(s) * s, 0.0f) {}

    float mx(float x_tl) const noexcept { return (x_tl / kBoardWidthMm) * static_cast<float>(size); }
    float my(float z_tl) const noexcept { return (z_tl / kBoardDepthMm) * static_cast<float>(size); }

    inline void write_solid(std::size_t p, uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov) noexcept {
        const std::size_t i = p * 4u;
        albedo_ao[i] = r; albedo_ao[i + 1u] = g; albedo_ao[i + 2u] = b;
        mat_norm[i] = ro; mat_norm[i + 1u] = me;
        height_um[p] = ov ? h : std::max(height_um[p], h);
    }

    inline void blend_pixel(int px, int py, float cov, uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        if (cov <= 0.004f || px < 0 || py < 0 || px >= static_cast<int>(size) || py >= static_cast<int>(size)) return;
        const std::size_t p = static_cast<std::size_t>(py) * size + static_cast<std::size_t>(px);
        if (cov >= 0.996f) { write_solid(p, r, g, b, ro, me, h, ov); return; }
        const std::size_t i = p * 4u;
        const float inv = 1.0f - cov;
        auto mix = [&](uint8_t dst, uint8_t src) noexcept -> uint8_t {
            return static_cast<uint8_t>(std::clamp(std::round(static_cast<float>(dst) * inv + static_cast<float>(src) * cov), 0.0f, 255.0f));
        };
        albedo_ao[i] = mix(albedo_ao[i], r); albedo_ao[i + 1u] = mix(albedo_ao[i + 1u], g); albedo_ao[i + 2u] = mix(albedo_ao[i + 2u], b);
        mat_norm[i] = mix(mat_norm[i], ro); mat_norm[i + 1u] = mix(mat_norm[i + 1u], me);
        const float bh = height_um[p] * inv + h * cov;
        height_um[p] = ov ? bh : std::max(height_um[p], bh);
    }

    void fill_rect_mm(float x0_tl, float z0_tl, float x1_tl, float z1_tl,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        const float fx0 = mx(std::min(x0_tl, x1_tl)), fx1 = mx(std::max(x0_tl, x1_tl));
        const float fy0 = my(std::min(z0_tl, z1_tl)), fy1 = my(std::max(z0_tl, z1_tl));
        const int s_i = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(fx0))), x1 = std::min(s_i - 1, static_cast<int>(std::ceil(fx1)));
        const int y0 = std::max(0, static_cast<int>(std::floor(fy0))), y1 = std::min(s_i - 1, static_cast<int>(std::ceil(fy1)));
        // Interior pixels where both cx_cov == 1 and cy_cov == 1 write directly without AA math
        const int ix0 = std::max(x0, static_cast<int>(std::ceil(fx0)));
        const int ix1 = std::min(x1, static_cast<int>(std::floor(fx1)) - 1);
        for (int py = y0; py <= y1; ++py) {
            const float cy = static_cast<float>(py) + 0.5f;
            const float cy_cov = std::clamp(std::min(cy - fy0, fy1 - cy) + 0.5f, 0.0f, 1.0f);
            if (cy_cov >= 0.996f && ix0 <= ix1) {
                for (int px = x0; px < ix0; ++px) {
                    const float cx = static_cast<float>(px) + 0.5f;
                    blend_pixel(px, py, std::clamp(std::min(cx - fx0, fx1 - cx) + 0.5f, 0.0f, 1.0f) * cy_cov, r, g, b, ro, me, h, ov);
                }
                const std::size_t row = static_cast<std::size_t>(py) * size;
                for (int px = ix0; px <= ix1; ++px) write_solid(row + static_cast<std::size_t>(px), r, g, b, ro, me, h, ov);
                for (int px = ix1 + 1; px <= x1; ++px) {
                    const float cx = static_cast<float>(px) + 0.5f;
                    blend_pixel(px, py, std::clamp(std::min(cx - fx0, fx1 - cx) + 0.5f, 0.0f, 1.0f) * cy_cov, r, g, b, ro, me, h, ov);
                }
            } else {
                for (int px = x0; px <= x1; ++px) {
                    const float cx = static_cast<float>(px) + 0.5f;
                    blend_pixel(px, py, std::clamp(std::min(cx - fx0, fx1 - cx) + 0.5f, 0.0f, 1.0f) * cy_cov, r, g, b, ro, me, h, ov);
                }
            }
        }
    }

    void draw_capsule_mm(float x0_tl, float z0_tl, float x1_tl, float z1_tl, float w_mm,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h) noexcept {
        const float p0x = mx(x0_tl), p0y = my(z0_tl), p1x = mx(x1_tl), p1y = my(z1_tl);
        const float rad = std::max(0.55f, 0.5f * w_mm * px_per_mm_x), aa = 0.85f, pad = rad + aa, pad2 = pad * pad;
        const float vx = p1x - p0x, vy = p1y - p0y, len2 = vx * vx + vy * vy;
        const int s_i = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min(p0x, p1x) - pad)));
        const int x1 = std::min(s_i - 1, static_cast<int>(std::ceil(std::max(p0x, p1x) + pad)));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min(p0y, p1y) - pad)));
        const int y1 = std::min(s_i - 1, static_cast<int>(std::ceil(std::max(p0y, p1y) + pad)));
        for (int py = y0; py <= y1; ++py) {
            const float y = static_cast<float>(py) + 0.5f;
            for (int px = x0; px <= x1; ++px) {
                const float d2 = dist_sq_seg(static_cast<float>(px) + 0.5f, y, p0x, p0y, vx, vy, len2);
                if (d2 >= pad2) continue;
                blend_pixel(px, py, 1.0f - smoothstep_f(rad - aa, pad, std::sqrt(d2)), r, g, b, ro, me, h);
            }
        }
    }

    void stroke_rect_mm(float cx, float cz, float w, float d, float lw, const InkStyle& ink = kSilkWhite) noexcept {
        const float x0 = cx - w * 0.5f, x1 = cx + w * 0.5f, z0 = cz - d * 0.5f, z1 = cz + d * 0.5f;
        draw_capsule_mm(x0, z0, x1, z0, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x0, z1, x1, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x0, z0, x0, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
        draw_capsule_mm(x1, z0, x1, z1, lw, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
    }

    void draw_disk_mm(float cx_tl, float cz_tl, float rad_mm,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t ro, uint8_t me, float h, bool ov = false) noexcept {
        const float rx = rad_mm * px_per_mm_x, ry = rad_mm * px_per_mm_y, cx = mx(cx_tl), cy = my(cz_tl), aa = 0.85f;
        const int s_i = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - aa))), x1 = std::min(s_i - 1, static_cast<int>(std::ceil(cx + rx + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry - aa))), y1 = std::min(s_i - 1, static_cast<int>(std::ceil(cy + ry + aa)));
        const float irx = 1.0f / std::max(0.5f, rx), iry = 1.0f / std::max(0.5f, ry), avg_r = 0.5f * (rx + ry);
        const float outer = 1.0f + aa / avg_r, outer2 = outer * outer;
        const float inner = std::max(0.0f, 1.0f - aa / avg_r), inner2 = inner * inner;
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy) * iry, dy2 = dy * dy;
            const std::size_t row = static_cast<std::size_t>(py) * size;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx) * irx, d2 = dx * dx + dy2;
                if (d2 >= outer2) continue;
                if (d2 <= inner2) { write_solid(row + static_cast<std::size_t>(px), r, g, b, ro, me, h, ov); continue; }
                blend_pixel(px, py, 1.0f - smoothstep_f(-aa, aa, (std::sqrt(d2) - 1.0f) * avg_r), r, g, b, ro, me, h, ov);
            }
        }
    }

    void draw_ring_mm(float cx_tl, float cz_tl, float rad_mm, float stroke_mm, const InkStyle& ink) noexcept {
        const float rx = rad_mm * px_per_mm_x, ry = rad_mm * px_per_mm_y, cx = mx(cx_tl), cy = my(cz_tl);
        const float hw = std::max(0.6f, 0.5f * stroke_mm * px_per_mm_x), aa = 0.85f;
        const int s_i = static_cast<int>(size);
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - rx - hw - aa))), x1 = std::min(s_i - 1, static_cast<int>(std::ceil(cx + rx + hw + aa)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - ry - hw - aa))), y1 = std::min(s_i - 1, static_cast<int>(std::ceil(cy + ry + hw + aa)));
        const float irx = 1.0f / std::max(0.5f, rx), iry = 1.0f / std::max(0.5f, ry), avg_r = 0.5f * (rx + ry);
        for (int py = y0; py <= y1; ++py) {
            const float dy = (static_cast<float>(py) + 0.5f - cy) * iry;
            for (int px = x0; px <= x1; ++px) {
                const float dx = (static_cast<float>(px) + 0.5f - cx) * irx;
                const float dist = std::abs(std::sqrt(dx * dx + dy * dy) - 1.0f) * avg_r;
                if (dist >= hw + aa) continue;
                blend_pixel(px, py, 1.0f - smoothstep_f(hw - aa, hw + aa, dist), ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
            }
        }
    }

    void draw_cu_polyline(std::initializer_list<Vec2> pts, float w_mm = 0.24f) noexcept {
        const Vec2* prev = nullptr;
        for (const auto& pt : pts) {
            if (prev != nullptr) draw_capsule_mm(prev->x, prev->y, pt.x, pt.y, w_mm, 23u, 102u, 73u, 61u, 18u, 35.0f);
            prev = &pt;
        }
    }

    void draw_via_mm(float x_tl, float z_tl, bool gold) noexcept {
        if (gold) {
            draw_disk_mm(x_tl, z_tl, 0.42f, 218u, 180u, 78u, 42u, 236u, 38.0f);
            draw_disk_mm(x_tl, z_tl, 0.17f, 12u, 24u, 20u, 165u, 0u, 2.0f, true);
        } else {
            draw_disk_mm(x_tl, z_tl, 0.34f, 23u, 102u, 73u, 64u, 16u, 34.0f);
            draw_disk_mm(x_tl, z_tl, 0.14f, 8u, 44u, 30u, 130u, 0u, 4.0f, true);
        }
    }

    void draw_smd_passive_mm(float cx, float cz, float len, float wid, bool vert, bool res) noexcept {
        const float hl = len * 0.5f, hw = wid * 0.5f, pl = len * 0.30f;
        const uint8_t br = res ? 30u : 178u, bg = res ? 33u : 146u, bb = res ? 38u : 94u, bro = res ? 145u : 104u;
        if (!vert) {
            fill_rect_mm(cx - hl, cz - hw, cx - hl + pl, cz + hw, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx + hl - pl, cz - hw, cx + hl, cz + hw, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hl + pl * 0.85f, cz - hw * 0.88f, cx + hl - pl * 0.85f, cz + hw * 0.88f, br, bg, bb, bro, 8u, 48.0f);
        } else {
            fill_rect_mm(cx - hw, cz - hl, cx + hw, cz - hl + pl, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hw, cz + hl - pl, cx + hw, cz + hl, 208u, 212u, 218u, 46u, 224u, 42.0f);
            fill_rect_mm(cx - hw * 0.88f, cz - hl + pl * 0.85f, cx + hw * 0.88f, cz + hl - pl * 0.85f, br, bg, bb, bro, 8u, 48.0f);
        }
    }

    void draw_text_mm(float x_tl, float z_tl, std::string_view text, float cap_h,
                      bool centered = true, bool vert_ccw = false, float stroke_ratio = 0.135f,
                      const InkStyle& ink = kSilkWhite) noexcept {
        if (text.empty()) return;
        const float mpu = cap_h / 10.0f;
        float total_u = 0.0f;
        for (char c : text) total_u += static_cast<float>(vector_glyph(c).advance);
        if (total_u <= 0.0f) return;
        float cur = centered ? (-total_u * mpu * 0.5f) : 0.0f;
        const float sv = -7.0f * mpu;
        const float rad = std::max(0.55f, 0.5f * cap_h * stroke_ratio * px_per_mm_x), aa = 0.85f, pad = rad + aa, pad2 = pad * pad;
        const int s_i = static_cast<int>(size);

        for (char c : text) {
            const VectorGlyph& g = vector_glyph(c);
            if (g.count > 0u) {
                std::array<float, 10> sx0{}, sy0{}, vx{}, vy{}, l2{};
                float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
                for (uint8_t si = 0u; si < g.count; ++si) {
                    const auto& seg = g.segs[si];
                    const float u0 = cur + static_cast<float>(seg.x0) * mpu, v0 = sv + static_cast<float>(seg.y0) * mpu;
                    const float u1 = cur + static_cast<float>(seg.x1) * mpu, v1 = sv + static_cast<float>(seg.y1) * mpu;
                    sx0[si] = mx(vert_ccw ? (x_tl + v0) : (x_tl + u0));
                    sy0[si] = my(vert_ccw ? (z_tl - u0) : (z_tl + v0));
                    const float ex = mx(vert_ccw ? (x_tl + v1) : (x_tl + u1));
                    const float ey = my(vert_ccw ? (z_tl - u1) : (z_tl + v1));
                    vx[si] = ex - sx0[si]; vy[si] = ey - sy0[si]; l2[si] = vx[si] * vx[si] + vy[si] * vy[si];
                    bx0 = std::min({bx0, sx0[si], ex}); bx1 = std::max({bx1, sx0[si], ex});
                    by0 = std::min({by0, sy0[si], ey}); by1 = std::max({by1, sy0[si], ey});
                }
                const int ix0 = std::max(0, static_cast<int>(std::floor(bx0 - pad)));
                const int ix1 = std::min(s_i - 1, static_cast<int>(std::ceil(bx1 + pad)));
                const int iy0 = std::max(0, static_cast<int>(std::floor(by0 - pad)));
                const int iy1 = std::min(s_i - 1, static_cast<int>(std::ceil(by1 + pad)));
                for (int py = iy0; py <= iy1; ++py) {
                    const float fy = static_cast<float>(py) + 0.5f;
                    for (int px = ix0; px <= ix1; ++px) {
                        const float fx = static_cast<float>(px) + 0.5f;
                        float md2 = pad2;
                        for (uint8_t si = 0u; si < g.count; ++si)
                            md2 = std::min(md2, dist_sq_seg(fx, fy, sx0[si], sy0[si], vx[si], vy[si], l2[si]));
                        if (md2 < pad2)
                            blend_pixel(px, py, 1.0f - smoothstep_f(rad - aa, pad, std::sqrt(md2)), ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
                    }
                }
            }
            cur += static_cast<float>(g.advance) * mpu;
        }
    }

    void draw_cubic_ribbon_mm(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float w0, float w1, int steps, const InkStyle& ink) noexcept {
        Vec2 prev = p0;
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps), it = 1.0f - t;
            const Vec2 cur{
                it * it * it * p0.x + 3.0f * it * it * t * p1.x + 3.0f * it * t * t * p2.x + t * t * t * p3.x,
                it * it * it * p0.y + 3.0f * it * it * t * p1.y + 3.0f * it * t * t * p2.y + t * t * t * p3.y};
            draw_capsule_mm(prev.x, prev.y, cur.x, cur.y, w0 + (w1 - w0) * t, ink.r, ink.g, ink.b, ink.rough, ink.metal, ink.h_um);
            prev = cur;
        }
    }
};

// ============================================================================
// Deterministic CPU Box-Filter Mipmap Pyramid
// ============================================================================
void populate_mip_pyramid(PcbTextureSet& tex) {
    static const auto s2l = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) {
            const float s = static_cast<float>(i) / 255.0f;
            t[i] = (s <= 0.04045f) ? (s / 12.92f) : std::pow((s + 0.055f) / 1.055f, 2.4f);
        }
        return t;
    }();
    static const auto l2s = []() {
        std::array<uint8_t, 4096> t{};
        for (std::size_t i = 0; i < 4096u; ++i) {
            const float lin = static_cast<float>(i) / 4095.0f;
            const float s = (lin <= 0.0031308f) ? (lin * 12.92f) : (1.055f * std::pow(lin, 1.0f / 2.4f) - 0.055f);
            t[i] = static_cast<uint8_t>(std::clamp(std::round(s * 255.0f), 0.0f, 255.0f));
        }
        return t;
    }();
    static const auto u2n = []() {
        std::array<float, 256> t{};
        for (std::size_t i = 0; i < 256u; ++i) t[i] = (static_cast<float>(i) / 255.0f) * 2.0f - 1.0f;
        return t;
    }();

    tex.albedo_ao_mips.clear();
    tex.material_normal_mips.clear();
    const uint8_t* sa = tex.albedo_ao_rgba.data();
    const uint8_t* sm = tex.material_normal_rgba.data();
    uint32_t sw = tex.width, sh = tex.height;

    while (sw > 1u || sh > 1u) {
        const uint32_t dw = std::max(1u, sw >> 1u), dh = std::max(1u, sh >> 1u);
        PcbMipLevel am{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};
        PcbMipLevel mm{dw, dh, std::vector<uint8_t>(static_cast<std::size_t>(dw) * dh * 4u)};
        uint8_t* da = am.rgba.data();
        uint8_t* dm = mm.rgba.data();
        const std::size_t row_stride = static_cast<std::size_t>(sw) * 4u;

        for (uint32_t y = 0u; y < dh; ++y) {
            const uint8_t* a0 = sa + static_cast<std::size_t>(std::min(y * 2u, sh - 1u)) * row_stride;
            const uint8_t* a1 = sa + static_cast<std::size_t>(std::min(y * 2u + 1u, sh - 1u)) * row_stride;
            const uint8_t* m0 = sm + static_cast<std::size_t>(std::min(y * 2u, sh - 1u)) * row_stride;
            const uint8_t* m1 = sm + static_cast<std::size_t>(std::min(y * 2u + 1u, sh - 1u)) * row_stride;
            uint8_t* da_r = da + static_cast<std::size_t>(y) * dw * 4u;
            uint8_t* dm_r = dm + static_cast<std::size_t>(y) * dw * 4u;
            for (uint32_t x = 0u; x < dw; ++x) {
                const std::size_t c0 = static_cast<std::size_t>(std::min(x * 2u, sw - 1u)) * 4u;
                const std::size_t c1 = static_cast<std::size_t>(std::min(x * 2u + 1u, sw - 1u)) * 4u;
                const std::size_t di = static_cast<std::size_t>(x) * 4u;
                const float lr = 0.25f * (s2l[a0[c0]] + s2l[a0[c1]] + s2l[a1[c0]] + s2l[a1[c1]]);
                const float lg = 0.25f * (s2l[a0[c0 + 1]] + s2l[a0[c1 + 1]] + s2l[a1[c0 + 1]] + s2l[a1[c1 + 1]]);
                const float lb = 0.25f * (s2l[a0[c0 + 2]] + s2l[a0[c1 + 2]] + s2l[a1[c0 + 2]] + s2l[a1[c1 + 2]]);
                da_r[di]     = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lr * 4095.0f)), 0, 4095))];
                da_r[di + 1] = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lg * 4095.0f)), 0, 4095))];
                da_r[di + 2] = l2s[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(lb * 4095.0f)), 0, 4095))];
                da_r[di + 3] = static_cast<uint8_t>((uint32_t(a0[c0 + 3]) + a0[c1 + 3] + a1[c0 + 3] + a1[c1 + 3] + 2u) >> 2u);
                dm_r[di]     = static_cast<uint8_t>((uint32_t(m0[c0])     + m0[c1]     + m1[c0]     + m1[c1]     + 2u) >> 2u);
                dm_r[di + 1] = static_cast<uint8_t>((uint32_t(m0[c0 + 1]) + m0[c1 + 1] + m1[c0 + 1] + m1[c1 + 1] + 2u) >> 2u);

                const uint8_t* ms[4] = {m0 + c0, m0 + c1, m1 + c0, m1 + c1};
                float snx = 0.0f, sny = 0.0f, snz = 0.0f;
                for (const uint8_t* p : ms) {
                    const float nx = u2n[p[2]], nz = u2n[p[3]];
                    snx += nx; sny += std::sqrt(std::max(0.0f, 1.0f - nx * nx - nz * nz)); snz += nz;
                }
                const float inv = 1.0f / std::max(1e-5f, std::sqrt(snx * snx + sny * sny + snz * snz));
                dm_r[di + 2] = static_cast<uint8_t>(std::clamp(std::round((snx * inv * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
                dm_r[di + 3] = static_cast<uint8_t>(std::clamp(std::round((snz * inv * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
            }
        }
        tex.albedo_ao_mips.push_back(std::move(am));
        tex.material_normal_mips.push_back(std::move(mm));
        sa = tex.albedo_ao_mips.back().rgba.data();
        sm = tex.material_normal_mips.back().rgba.data();
        sw = dw; sh = dh;
    }
}

class UniqueFd {
public:
    UniqueFd() noexcept = default;
    explicit UniqueFd(int fd) noexcept : fd_(fd) {}
    ~UniqueFd() { reset(); }
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& o) noexcept : fd_(std::exchange(o.fd_, -1)) {}
    UniqueFd& operator=(UniqueFd&& o) noexcept { if (this != &o) { reset(); fd_ = std::exchange(o.fd_, -1); } return *this; }
    int get() const noexcept { return fd_; }
    explicit operator bool() const noexcept { return fd_ >= 0; }
    int release() noexcept { return std::exchange(fd_, -1); }
    void reset(int fd = -1) noexcept { if (fd_ >= 0) (void)::close(fd_); fd_ = fd; }
private:
    int fd_{-1};
};

bool io_all_fd(int fd, void* buf, std::size_t len, bool is_write) noexcept {
    auto* ptr = static_cast<uint8_t*>(buf);
    std::size_t rem = len;
    while (rem > 0u) {
        const ssize_t n = is_write ? ::write(fd, ptr, rem) : ::read(fd, ptr, rem);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) return false;
        ptr += static_cast<std::size_t>(n); rem -= static_cast<std::size_t>(n);
    }
    return true;
}

bool is_safe_cache_filename(const std::string& n) noexcept {
    return !n.empty() && n != "." && n != ".." && n.find('/') == std::string::npos;
}

UniqueFd open_verified_cache_dir(const std::filesystem::path& dir, bool create_missing) {
    if (dir.empty() || !dir.is_absolute()) return {};
    auto open_dir = [&]() { return UniqueFd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)); };
    UniqueFd dfd = open_dir();
    if (!dfd) {
        if (!create_missing || errno != ENOENT) return {};
        if (dir.has_parent_path() && dir.parent_path() != dir) {
            std::error_code ec; std::filesystem::create_directories(dir.parent_path(), ec);
            if (ec) return {};
        }
        if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return {};
        dfd = open_dir();
        if (!dfd) return {};
    }
    struct stat st{};
    if (::fstat(dfd.get(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u) return {};
    return dfd;
}

struct PcbCacheHeaderV2 {
    uint64_t magic{kPcbCacheMagicV2};
    uint32_t version{kPcbCacheVersionV2}, size{0u};
    uint64_t cache_key_hash{0u}, payload_hash{0u}, byte_len{0u};
};

uint64_t pcb_base_payload_hash(uint32_t w, uint32_t h, const std::vector<uint8_t>& alb, const std::vector<uint8_t>& mat) noexcept {
    uint64_t hash = 14695981039346656037ULL;
    hash = fnv1a64_val(w, hash); hash = fnv1a64_val(h, hash);
    hash = fnv1a64_bytes(alb.data(), alb.size(), hash);
    return fnv1a64_bytes(mat.data(), mat.size(), hash);
}

} // namespace

uint64_t PcbTextureSet::hash() const noexcept {
    uint64_t h = pcb_base_payload_hash(width, height, albedo_ao_rgba, material_normal_rgba);
    h = fnv1a64_val(static_cast<uint64_t>(albedo_ao_mips.size()), h);
    for (const auto& m : albedo_ao_mips) {
        h = fnv1a64_val(m.width, h); h = fnv1a64_val(m.height, h); h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), h);
    }
    for (const auto& m : material_normal_mips) {
        h = fnv1a64_val(m.width, h); h = fnv1a64_val(m.height, h); h = fnv1a64_bytes(m.rgba.data(), m.rgba.size(), h);
    }
    return h;
}

PcbTextureSet bake_pcb_textures(uint32_t size) {
    const uint32_t s = normalize_tex_size(size);
    PcbCanvas cv(s);

    // 1. Satin Emerald-Teal Solder Mask + 8x8 woven FR-4 fiberglass micro-fabric
    std::array<std::array<float, 8>, 8> wh{};
    std::array<std::array<uint8_t, 8>, 8> wr{}, wg{}, wb{};
    for (int y = 0; y < 8; ++y) {
        const float wy = std::sin(static_cast<float>(y) * (kPi * 0.25f));
        for (int x = 0; x < 8; ++x) {
            const float wx = std::sin(static_cast<float>(x) * (kPi * 0.25f));
            const float w = 0.55f * wx * wx + 0.45f * wy * wy - 0.50f;
            const int d = static_cast<int>(std::round(w * 4.5f));
            wh[y][x] = 2.0f + 1.6f * w;
            wr[y][x] = static_cast<uint8_t>(std::clamp(14 + d, 0, 255));
            wg[y][x] = static_cast<uint8_t>(std::clamp(77 + d * 2, 0, 255));
            wb[y][x] = static_cast<uint8_t>(std::clamp(54 + d, 0, 255));
        }
    }
    for (uint32_t py = 0u; py < s; ++py) {
        const std::size_t ty = py & 7u, row = static_cast<std::size_t>(py) * s;
        for (uint32_t px = 0u; px < s; ++px) {
            const std::size_t tx = px & 7u, p = row + px, idx = p * 4u;
            cv.albedo_ao[idx] = wr[ty][tx]; cv.albedo_ao[idx + 1] = wg[ty][tx]; cv.albedo_ao[idx + 2] = wb[ty][tx]; cv.albedo_ao[idx + 3] = 255u;
            cv.mat_norm[idx] = 87u; cv.mat_norm[idx + 1] = 0u;
            cv.height_um[p] = wh[ty][tx];
        }
    }

    // 2. Ground-plane pours & keepout zones
    struct PourRect { float x0, z0, x1, z1; uint8_t r, g, b, ro, me; float h; bool ov; };
    static constexpr std::array<PourRect, 6> kPours{{
        {10.f, 12.f, 58.f, 48.f, 10, 60, 42, 78, 10, 14.f, false},
        {60.f, 16.f, 140.f, 48.f, 10, 60, 42, 78, 10, 14.f, false},
        {16.f, 48.f, 138.f, 108.f, 11, 62, 44, 80, 8, 12.f, false},
        {50.f, 109.f, 120.f, 132.f, 10, 58, 41, 80, 8, 12.f, false},
        {106.f, 92.f, 136.f, 101.f, 18, 96, 66, 92, 0, 4.f, true},
        {16.f, 84.f, 58.f, 99.f, 16, 88, 61, 90, 0, 5.f, true},
    }};
    for (const auto& pr : kPours) cv.fill_rect_mm(pr.x0, pr.z0, pr.x1, pr.z1, pr.r, pr.g, pr.b, pr.ro, pr.me, pr.h, pr.ov);

    // 3. Copper bus traces & serpentine length-matching
    for (int i = 0; i < 12; ++i) {
        const float zb = 56.8f + static_cast<float>(i) * 2.1f, zig = ((i & 1) == 0) ? 0.95f : -0.95f;
        cv.draw_cu_polyline({{69.5f, zb}, {64.2f, zb}, {62.6f, zb + zig}, {61.0f, zb - zig}, {59.4f, zb + zig}, {57.8f, zb}, {52.0f, zb}}, 0.24f);
    }
    for (int i = 0; i < 16; ++i) {
        const float zs = 59.5f + static_cast<float>(i) * 1.25f, zd = 43.0f + static_cast<float>(i) * 3.45f;
        const float bx = 95.0f + static_cast<float>(i % 5) * 2.2f;
        cv.draw_cu_polyline({{88.5f, zs}, {bx, zs}, {std::min(bx + std::abs(zd - zs) * 0.65f, 134.0f), zd}, {143.0f, zd}}, 0.24f);
    }
    for (int m = 0; m < 4; ++m) {
        const float mz = 62.0f + static_cast<float>(m) * 4.8f;
        cv.draw_cu_polyline({{134.f, mz}, {135.2f, mz}, {135.2f, mz - 1.4f}, {136.4f, mz - 1.4f}, {136.4f, mz + 1.4f},
                             {137.6f, mz + 1.4f}, {137.6f, mz - 1.4f}, {138.8f, mz - 1.4f}, {138.8f, mz}, {143.f, mz}}, 0.22f);
    }
    for (int i = 0; i < 8; ++i) {
        const float o = static_cast<float>(i) * 1.15f;
        cv.draw_cu_polyline({{75.f + o, 59.f}, {75.f + o, 46.f}, {80.5f + o * 0.9f, 40.f}, {80.5f + o * 0.9f, 20.5f}}, 0.24f);
        cv.draw_cu_polyline({{84.f + o * 0.8f, 59.f}, {84.f + o * 0.8f, 50.f}, {100.5f + o, 34.f}, {100.5f + o, 11.5f}}, 0.24f);
    }
    for (int i = 0; i < 6; ++i) {
        const float dz = static_cast<float>(i) * 1.3f;
        cv.draw_cu_polyline({{109.5f, 23.f + dz}, {116.f, 23.f + dz}, {122.f, 17.f + dz}, {128.f, 17.f + dz}}, 0.24f);
        cv.draw_cu_polyline({{88.5f, 58.f + dz}, {104.f, 58.f + dz}, {116.f + dz * 1.1f, 46.f}}, 0.22f);
    }
    for (int i = 0; i < 8; ++i) {
        const float xsw = 54.0f + static_cast<float>(i) * 7.8f, xsrc = 73.0f + static_cast<float>(i) * 1.65f;
        cv.draw_cu_polyline({{xsrc, 79.f}, {xsrc, 89.5f}, {xsw, 96.5f}, {xsw, 122.5f}}, 0.26f);
    }
    for (int i = 0; i < 5; ++i) {
        const float o = static_cast<float>(i) * 1.4f;
        cv.draw_cu_polyline({{88.5f, 75.f + o}, {101.f, 87.5f + o}, {126.f + o * 2.2f, 112.f}}, 0.24f);
    }
    for (int i = 0; i < 6; ++i) {
        const float o = static_cast<float>(i) * 1.9f;
        cv.draw_cu_polyline({{69.f, 76.f + o}, {58.f, 87.f + o}, {38.f + o * 0.9f, 107.f}, {38.f + o * 0.9f, 124.5f}}, 0.24f);
        cv.draw_cu_polyline({{38.f, 62.f + o}, {24.f, 62.f + o}, {12.5f, 66.f + o}}, 0.24f);
        cv.draw_cu_polyline({{38.f, 75.f + o}, {26.f, 85.f + o}, {12.5f, 85.f + o}}, 0.24f);
    }
    for (int i = 0; i < 4; ++i) {
        const float o = static_cast<float>(i) * 1.3f;
        cv.draw_cu_polyline({{19.f, 15.f + o}, {22.8f, 34.f + o}, {44.f, 38.f + o}, {66.f, 52.f + o}}, 0.36f);
    }

    // 4. Micro-vias & ENIG test pads
    for (int i = 0; i < 24; ++i) { const float x = 12.f + i * 5.9f; cv.draw_via_mm(x, 14.5f, i % 5 == 0); cv.draw_via_mm(x, 132.2f, i % 6 == 0); }
    for (int i = 0; i < 18; ++i) { const float z = 18.f + i * 6.0f; cv.draw_via_mm(14.5f, z, i % 4 == 0); cv.draw_via_mm(156.5f, z, i % 5 == 0); }
    for (int r = 0; r < 12; ++r)
        for (int c = 0; c < 14; ++c) {
            const float vx = 21.f + c * 9.4f + ((r * 7 + c * 3) % 5) * 0.7f;
            const float vz = 22.f + r * 8.4f + ((r * 5 + c * 11) % 5) * 0.6f;
            if ((vx > 102.f && vx < 136.f && vz > 49.f && vz < 96.f) ||
                (vx > 15.f && vx < 60.f && vz > 83.f && vz < 100.f) ||
                (vx > 50.f && vx < 85.f && vz > 98.f && vz < 112.f)) continue;
            cv.draw_via_mm(vx, vz, ((r * 13 + c * 7) % 5) == 0);
        }
    static constexpr std::array<Vec2, 12> kTestPads{{
        {66.5f, 38.f}, {69.f, 38.f}, {56.f, 21.5f}, {58.5f, 21.5f}, {14.f, 44.f}, {14.f, 57.f},
        {148.f, 102.5f}, {152.5f, 102.5f}, {147.f, 18.f}, {149.5f, 18.f}, {24.f, 24.5f}, {39.5f, 44.5f},
    }};
    for (const auto& tp : kTestPads) {
        cv.draw_disk_mm(tp.x, tp.y, 0.92f, 222u, 184u, 80u, 40u, 238u, 40.0f);
        cv.draw_disk_mm(tp.x, tp.y, 0.42f, 10u, 18u, 14u, 170u, 0u, 2.0f, true);
    }

    // 5. Painted 0402/0603 SMD passives
    for (int i = 0; i < 20; ++i) cv.draw_smd_passive_mm(35.8f, 55.6f + i * 1.32f, 1.55f, 0.78f, false, i % 7 == 0);
    for (int i = 0; i < 9; ++i) {
        cv.draw_smd_passive_mm(56.5f + i * 1.32f, 67.5f, 1.45f, 0.76f, true, false);
        cv.draw_smd_passive_mm(91.5f + i * 1.32f, 67.5f, 1.45f, 0.76f, true, false);
    }
    for (int i = 0; i < 5; ++i) {
        cv.draw_smd_passive_mm(79.f, 52.0f + i * 1.25f, 1.45f, 0.76f, false, false);
        cv.draw_smd_passive_mm(79.f, 81.2f + i * 1.25f, 1.45f, 0.76f, false, false);
    }
    for (int i = 0; i < 10; ++i) {
        cv.draw_smd_passive_mm(42.f + i * 1.5f, 30.5f, 1.35f, 0.72f, true, i % 2 == 0);
        cv.draw_smd_passive_mm(92.f + i * 1.4f, 17.5f, 1.35f, 0.72f, true, i % 3 == 0);
    }
    for (int i = 0; i < 8; ++i) {
        cv.draw_smd_passive_mm(113.5f, 20.5f + i * 1.45f, 1.40f, 0.72f, false, i % 2 == 1);
        cv.draw_smd_passive_mm(74.5f, 29.0f + i * 1.45f, 1.40f, 0.72f, false, i % 3 == 1);
        cv.draw_smd_passive_mm(22.f + i * 1.55f, 29.0f, 1.35f, 0.72f, true, i % 2 == 0);
    }

    // 6. Exposed ENIG pads for mounting holes, LEDs, Pmods
    for (const auto& part : kBoardParts) {
        const float xt = part.center_mm.x + kBoardWidthMm * 0.5f, zt = part.center_mm.z + kBoardDepthMm * 0.5f;
        if (part.kind == PartKind::MountingHole) {
            cv.draw_disk_mm(xt, zt, 3.25f, 212u, 215u, 220u, 42u, 238u, 38.0f);
            cv.draw_disk_mm(xt, zt, 1.65f, 14u, 20u, 18u, 175u, 0u, 0.0f, true);
        } else if (part.kind == PartKind::LedSmd && part.variant == 0u) {
            cv.fill_rect_mm(xt - 1.55f, zt - 0.70f, xt - 0.72f, zt + 0.70f, 220u, 182u, 78u, 42u, 235u, 38.0f);
            cv.fill_rect_mm(xt + 0.72f, zt - 0.70f, xt + 1.55f, zt + 0.70f, 220u, 182u, 78u, 42u, 235u, 38.0f);
        } else if (part.kind == PartKind::PmodHeader2x6) {
            const float rad = part.yaw_deg * kDegToRad, c = std::cos(rad), sn = std::sin(rad);
            for (int r = 0; r < 2; ++r) {
                const float lz = (r == 0) ? -4.30f : -1.76f;
                for (int col = 0; col < 6; ++col) {
                    const float lx = (static_cast<float>(col) - 2.5f) * 2.54f;
                    cv.draw_disk_mm(xt + lx * c + lz * sn, zt - lx * sn + lz * c, 0.88f, 220u, 182u, 78u, 42u, 236u, 38.0f);
                }
            }
        }
    }

    // 7. Silkscreen outlines
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.kind == PartKind::PmodHeader2x6 ||
            part.kind == PartKind::AudioJack || part.kind == PartKind::VgaPort ||
            part.kind == PartKind::MicroUsb || part.center_mm.y > kBoardThicknessMm + 10.0f) continue;
        const bool rot90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        cv.stroke_rect_mm(part.center_mm.x + kBoardWidthMm * 0.5f, part.center_mm.z + kBoardDepthMm * 0.5f,
                          (rot90 ? part.size_mm.z : part.size_mm.x) + 0.55f,
                          (rot90 ? part.size_mm.x : part.size_mm.z) + 0.55f, 0.16f, kSilkWhite);
    }

    // 8. Rev D branding, logos & stickers
    struct Ribbon { Vec2 p0, p1, p2, p3; float w0, w1; };
    static constexpr std::array<Ribbon, 5> kZSwirl{{
        {{21.0f, 88.2f}, {16.2f, 86.2f}, {19.5f, 84.4f}, {25.5f, 87.2f}, 0.85f, 1.15f},
        {{25.5f, 87.2f}, {31.8f, 89.2f}, {33.5f, 86.4f}, {28.5f, 89.2f}, 1.15f, 1.05f},
        {{28.5f, 89.2f}, {23.2f, 91.2f}, {19.5f, 91.8f}, {17.8f, 93.4f}, 1.05f, 1.15f},
        {{17.8f, 93.4f}, {16.2f, 95.8f}, {22.5f, 94.6f}, {26.8f, 96.4f}, 1.15f, 1.05f},
        {{26.8f, 96.4f}, {31.8f, 98.4f}, {34.2f, 95.8f}, {29.6f, 93.4f}, 1.05f, 0.85f},
    }};
    for (const auto& rb : kZSwirl) cv.draw_cubic_ribbon_mm(rb.p0, rb.p1, rb.p2, rb.p3, rb.w0, rb.w1, 12, kSilkWhite);
    cv.draw_text_mm(47.2f, 90.2f, "ZedBoard", 3.5f, true, false, 0.165f);
    cv.draw_text_mm(47.2f, 95.8f, "www.zedboard.org", 1.75f, true, false, 0.13f);

    cv.fill_rect_mm(104.2f, 51.0f, 131.6f, 56.4f, 240u, 242u, 238u, 152u, 0u, 44.0f);
    struct TriSeg { float x0, z0, x1, z1, w; };
    for (const auto& ts : std::array<TriSeg, 5>{{{105.6f, 55.4f, 108.4f, 51.8f, 0.42f}, {108.4f, 51.8f, 111.2f, 55.4f, 0.42f},
        {105.6f, 55.4f, 111.2f, 55.4f, 0.38f}, {107.1f, 54.4f, 108.4f, 52.8f, 0.30f}, {108.4f, 52.8f, 109.7f, 54.4f, 0.30f}}}) {
        cv.draw_capsule_mm(ts.x0, ts.z0, ts.x1, ts.z1, ts.w, 14u, 78u, 54u, 132u, 0u, 45.0f);
    }
    cv.draw_text_mm(121.4f, 53.7f, "DIGILENT", 2.35f, true, false, 0.165f, kSilkEmerald);
    cv.draw_text_mm(118.2f, 58.1f, "www.digilentinc.com", 1.18f, true, false, 0.13f);
    cv.draw_text_mm(104.4f, 60.2f, "Copyright 2012", 1.05f, false, false, 0.125f);

    cv.fill_rect_mm(105.4f, 63.5f, 132.8f, 70.4f, 236u, 238u, 234u, 174u, 0u, 55.0f);
    float bx = 110.2f;
    for (int i = 0; i < 42; ++i) {
        const uint32_t bits = (i < 24) ? 0xB6AD35CAu : 0x5AD6B34Du;
        const float bw = ((i % 5) == 0 || (i % 7) == 0) ? 0.56f : 0.28f;
        if (((bits >> static_cast<unsigned>(i % 24)) & 1u) != 0u) cv.fill_rect_mm(bx, 64.4f, bx + bw, 68.2f, 22u, 25u, 28u, 180u, 0u, 56.0f);
        bx += bw + 0.14f;
        if (bx > 127.8f) break;
    }
    cv.draw_text_mm(119.1f, 69.3f, "D651025", 1.18f, true, false, 0.13f, kSilkDark);
    cv.draw_text_mm(105.6f, 72.3f, "PB200-248", 1.38f, false, false, 0.14f);
    cv.draw_text_mm(126.2f, 72.3f, "REV D", 1.38f, false, false, 0.14f);

    cv.draw_disk_mm(119.2f, 80.2f, 4.15f, 240u, 243u, 239u, 160u, 0u, 52.0f);
    cv.draw_ring_mm(119.2f, 80.2f, 3.72f, 0.26f, kSilkEmerald);
    cv.draw_text_mm(119.2f, 78.9f, "QC.OK", 1.35f, true, false, 0.15f, kSilkEmerald);
    cv.draw_text_mm(119.2f, 81.6f, "15", 1.80f, true, false, 0.16f, kSilkEmerald);

    for (int i = 0; i < 7; ++i) {
        const float sz = 86.2f + i * 0.80f;
        cv.fill_rect_mm(105.6f + std::abs(i - 3.0f) * 0.42f, sz, 113.8f + (i - 3.0f) * 0.35f, sz + 0.46f, 240u, 242u, 238u, 148u, 0u, 44.0f);
    }
    cv.draw_text_mm(124.2f, 88.8f, "AVNET", 2.95f, true, false, 0.175f);

    // 9. Silkscreen legends (data-driven tables)
    static constexpr std::array<std::string_view, 8> kSwLbl{"SW7(M15)", "SW6(H17)", "SW5(H18)", "SW4(H19)", "SW3(F21)", "SW2(H22)", "SW1(G22)", "SW0(F22)"};
    static constexpr std::array<std::string_view, 8> kLdLbl{"LD7(U14)", "LD6(U19)", "LD5(W22)", "LD4(V22)", "LD3(U21)", "LD2(U22)", "LD1(T21)", "LD0(T22)"};
    for (int i = 0; i < 8; ++i) {
        const float x = 54.0f + i * 7.8f;
        cv.draw_text_mm(x, 119.3f, kSwLbl[i], 0.94f, true, false, 0.14f);
        cv.draw_text_mm(x, 116.8f, kLdLbl[i], 0.94f, true, false, 0.14f);
    }

    struct TextSpec { float x, z; std::string_view txt; float h; bool vert; };
    static constexpr std::array<TextSpec, 48> kLabels{{
        {136.0f, 103.2f, "BTNU (T18)", 1.04f, false}, {125.5f, 113.8f, "BTNL (N15)", 0.96f, false},
        {136.0f, 113.8f, "BTNC (P16)", 0.96f, false}, {146.5f, 113.8f, "BTNR (R18)", 0.96f, false},
        {136.0f, 123.7f, "BTND (R16)", 0.96f, false},
        { 97.5f,  99.5f, "BTN8",       1.12f, false}, { 97.5f, 110.8f, "PB1 MIO50",  1.02f, false},
        {107.5f,  99.5f, "BTN9",       1.12f, false}, {107.5f, 110.8f, "PB2 MIO51",  1.02f, false},
        { 25.5f, 101.4f, "BTN6",       1.12f, false}, { 25.5f, 111.8f, "PROG",       1.18f, false},
        { 35.5f, 101.4f, "BTN7",       1.12f, false}, { 35.5f, 111.8f, "PS-RST",     1.18f, false},
        { 44.5f, 104.2f, "DONE",       1.15f, false}, { 44.5f, 110.6f, "LD12",       1.10f, false},
        { 67.5f,  97.6f, "DISP1",      1.45f, false}, {114.8f, 103.8f, "VADJ",       1.12f, false},
        {114.8f, 105.6f, "SELECT",     1.12f, false}, {126.4f, 105.5f, "J18",        1.15f, false},
        {117.5f, 126.6f, "STM-5",      1.45f, false}, {117.5f, 129.6f, "94V-0",      1.45f, false},
        { 41.5f,  15.6f, "LINE IN",    1.12f, false}, { 50.2f,  15.6f, "MIC",        1.12f, false},
        { 59.0f,  15.6f, "LINE OUT",   1.10f, false}, { 67.8f,  15.6f, "HPH OUT",    1.10f, false},
        {104.5f,  13.6f, "HDMI OUT",   1.15f, false}, {132.0f,  15.8f, "VGA",        1.35f, false},
        {138.0f,  34.0f, "XADC HEADER",1.25f, false}, {139.2f,  69.5f, "FMC-LPC",    1.45f, true},
        { 22.2f,   4.5f, "J20",        1.15f, false}, { 34.2f,   4.5f, "PROG",       1.18f, false},
        {  5.2f,  29.8f, "JTAG",       1.25f, false}, { 24.0f,  23.5f, "POWER",      1.10f, true},
        { 12.2f,  27.7f, "ON",         1.05f, false}, { 16.5f,  27.7f, "SW8",        1.05f, false},
        { 20.8f,  27.7f, "OFF",        1.05f, false}, {  9.2f,  35.0f, "UART",       1.18f, true},
        {  9.2f,  50.5f, "USB OTG",    1.18f, true},  { 25.0f,  57.5f, "LD13",       1.08f, false},
        { 25.0f,  62.5f, "POWER",      1.18f, false}, { 44.0f,  44.8f, "L6",         1.15f, false},
        { 22.8f,  31.8f, "L7",         1.15f, false}, { 56.2f,  37.2f, "C365",       1.00f, false},
        { 56.2f,  41.2f, "C366",       1.00f, false}, { 40.5f,  67.6f, "IC25",       1.04f, false},
        { 40.5f,  81.2f, "IC26",       1.04f, false}, {104.5f,  33.4f, "IC6",        1.12f, false},
        { 28.5f,  21.4f, "IC29",       1.08f, false},
    }};
    for (std::size_t i = 0; i < 29u; ++i) cv.draw_text_mm(kLabels[i].x, kLabels[i].z, kLabels[i].txt, kLabels[i].h, true, kLabels[i].vert);
    static constexpr std::array<std::string_view, 5> kMio{"MIO6", "MIO5", "MIO4", "MIO3", "MIO2"}, kJp{"JP11", "JP10", "JP9", "JP8", "JP7"};
    for (int i = 0; i < 5; ++i) {
        const float px = 121.0f + (i - 2.0f) * 2.54f;
        cv.draw_text_mm(px, 47.7f, kMio[i], 1.05f, true, true);
        cv.draw_text_mm(px, 35.6f, kJp[i],  0.95f, true, true);
    }
    for (std::size_t i = 29u; i < kLabels.size(); ++i) cv.draw_text_mm(kLabels[i].x, kLabels[i].z, kLabels[i].txt, kLabels[i].h, true, kLabels[i].vert);

    static constexpr std::array<std::array<std::string_view, 6>, 5> kPmodPinLbl{{
        {"VCC", "GND", "JA4", "JA3", "JA2", "JA1"}, {"VCC", "GND", "JB4", "JB3", "JB2", "JB1"},
        {"VCC", "GND", "JC4", "JC3", "JC2", "JC1"}, {"VCC", "GND", "JD4", "JD3", "JD2", "JD1"},
        {"VCC", "GND", "JE4", "JE3", "JE2", "JE1"},
    }};
    for (int col = 0; col < 6; ++col) {
        const float lx = (col - 2.5f) * 2.54f;
        cv.draw_text_mm(40.5f + lx, 121.6f, kPmodPinLbl[0][col], 0.98f, true, true);
        cv.draw_text_mm(20.5f + lx, 121.6f, kPmodPinLbl[1][col], 0.98f, true, true);
        cv.draw_text_mm(13.8f, 111.5f + lx, kPmodPinLbl[2][col], 0.98f, false, false);
        cv.draw_text_mm(13.8f,  90.0f + lx, kPmodPinLbl[3][col], 0.98f, false, false);
        cv.draw_text_mm(13.8f,  68.5f + lx, kPmodPinLbl[4][col], 0.98f, false, false);
    }
    for (const auto& l : std::array<TextSpec, 5>{{{49.2f, 129.0f, "JA1", 1.15f, false}, {29.8f, 129.0f, "JB1", 1.15f, false},
        {8.8f, 121.4f, "JC1", 1.15f, false}, {8.8f, 99.8f, "JD1", 1.15f, false}, {8.8f, 78.3f, "JE1", 1.15f, false}}}) {
        cv.draw_text_mm(l.x, l.z, l.txt, l.h);
    }

    // 10. Baked Contact AO (fast squared-distance reject + constant interior)
    constexpr float kAoM = 2.8f, kAoM2 = kAoM * kAoM;
    const float sx = kBoardWidthMm / static_cast<float>(s), sz = kBoardDepthMm / static_cast<float>(s);
    const int s_i = static_cast<int>(s);
    for (const auto& part : kBoardParts) {
        if (part.id == 0u || part.kind == PartKind::MountingHole || part.center_mm.y > kBoardThicknessMm + 10.0f) continue;
        const float cx = part.center_mm.x + kBoardWidthMm * 0.5f, cz = part.center_mm.z + kBoardDepthMm * 0.5f;
        const bool rot90 = std::abs(std::abs(part.yaw_deg) - 90.0f) < 1.0f;
        const float hx = (rot90 ? part.size_mm.z : part.size_mm.x) * 0.5f;
        const float hz = (rot90 ? part.size_mm.x : part.size_mm.z) * 0.5f;
        const float ao_fl = std::clamp(0.62f - part.size_mm.y * 0.032f, 0.28f, 0.58f);
        const auto ao_fl_u8 = static_cast<uint8_t>(std::clamp(std::round(ao_fl * 255.0f), 0.0f, 255.0f));
        const int x0 = std::max(0, static_cast<int>(std::floor(cv.mx(cx - hx - kAoM))));
        const int x1 = std::min(s_i - 1, static_cast<int>(std::ceil(cv.mx(cx + hx + kAoM))));
        const int y0 = std::max(0, static_cast<int>(std::floor(cv.my(cz - hz - kAoM))));
        const int y1 = std::min(s_i - 1, static_cast<int>(std::ceil(cv.my(cz + hz + kAoM))));
        for (int py = y0; py <= y1; ++py) {
            const float dz = std::max(0.0f, std::abs((static_cast<float>(py) + 0.5f) * sz - cz) - hz);
            const float dz2 = dz * dz;
            if (dz2 >= kAoM2) continue;
            uint8_t* row = cv.albedo_ao.data() + static_cast<std::size_t>(py) * s * 4u;
            for (int px = x0; px <= x1; ++px) {
                const float dx = std::max(0.0f, std::abs((static_cast<float>(px) + 0.5f) * sx - cx) - hx);
                const float d2 = dx * dx + dz2;
                if (d2 >= kAoM2) continue;
                uint8_t ao_u8 = ao_fl_u8;
                if (d2 > 0.0f) {
                    const float t = std::sqrt(d2) / kAoM;
                    const float ao = ao_fl + (1.0f - ao_fl) * (t * t * (3.0f - 2.0f * t));
                    ao_u8 = static_cast<uint8_t>(std::clamp(std::round(ao * 255.0f), 0.0f, 255.0f));
                }
                uint8_t& dst = row[static_cast<std::size_t>(px) * 4u + 3u];
                if (ao_u8 < dst) dst = ao_u8;
            }
        }
    }

    // 11. 3x3 Sobel Normal Map (branchless interior hot loop)
    const float inv_sx = 1.0f / (8.0f * (kBoardWidthMm * 1000.0f) / static_cast<float>(s));
    const float inv_sz = 1.0f / (8.0f * (kBoardDepthMm * 1000.0f) / static_cast<float>(s));
    constexpr float kGain = 3.4f;
    const float* hp = cv.height_um.data();
    uint8_t* mp = cv.mat_norm.data();
    auto emit_norm = [&](std::size_t idx, float htl, float ht, float htr, float hl, float hr, float hbl, float hb, float hbr) noexcept {
        const float dx = ((htr + 2.0f * hr + hbr) - (htl + 2.0f * hl + hbl)) * inv_sx * kGain;
        const float dz = ((hbl + 2.0f * hb + hbr) - (htl + 2.0f * ht + htr)) * inv_sz * kGain;
        const float inv = 1.0f / std::sqrt(dx * dx + 1.0f + dz * dz);
        mp[idx + 2u] = static_cast<uint8_t>(std::clamp(std::round((-dx * inv * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
        mp[idx + 3u] = static_cast<uint8_t>(std::clamp(std::round((-dz * inv * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
    };
    for (uint32_t py = 0u; py < s; ++py) {
        const float* rm = hp + static_cast<std::size_t>(py > 0u ? py - 1u : 0u) * s;
        const float* r0 = hp + static_cast<std::size_t>(py) * s;
        const float* rp = hp + static_cast<std::size_t>(py + 1u < s ? py + 1u : s - 1u) * s;
        const std::size_t r_idx = static_cast<std::size_t>(py) * s;
        emit_norm(r_idx * 4u, rm[0], rm[0], rm[1], r0[0], r0[1], rp[0], rp[0], rp[1]);
        for (uint32_t px = 1u; px + 1u < s; ++px) {
            emit_norm((r_idx + px) * 4u, rm[px - 1], rm[px], rm[px + 1], r0[px - 1], r0[px + 1], rp[px - 1], rp[px], rp[px + 1]);
        }
        emit_norm((r_idx + s - 1u) * 4u, rm[s - 2], rm[s - 1], rm[s - 1], r0[s - 2], r0[s - 1], rp[s - 2], rp[s - 1], rp[s - 1]);
    }

    PcbTextureSet out{s, s, std::move(cv.albedo_ao), std::move(cv.mat_norm), {}, {}};
    populate_mip_pyramid(out);
    return out;
}

std::filesystem::path cache_file_path(uint32_t size, const std::filesystem::path& override_dir) {
    std::filesystem::path base;
    if (!override_dir.empty()) {
        if (!override_dir.is_absolute()) return {};
        base = override_dir;
    } else if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && xdg[0] != '\0') {
        std::filesystem::path d(xdg);
        if (!d.is_absolute()) return {};
        base = d / "vzlab";
    } else if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        std::filesystem::path d(home);
        if (!d.is_absolute()) return {};
        base = d / ".cache" / "vzlab";
    } else {
        return {};
    }
    return base / ("zedboard_pcb_v2_" + std::to_string(normalize_tex_size(size)) + ".vzp");
}

bool save_pcb_cache(const PcbTextureSet& tex, const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) return false;
    const std::string fn = path.filename().string();
    const std::size_t exp = static_cast<std::size_t>(tex.width) * tex.height * 4u;
    if (!is_safe_cache_filename(fn) || tex.width == 0u || tex.width != tex.height ||
        tex.albedo_ao_rgba.size() != exp || tex.material_normal_rgba.size() != exp) return false;
    UniqueFd dfd = open_verified_cache_dir(path.parent_path(), true);
    if (!dfd) return false;

    PcbCacheHeaderV2 hdr{};
    hdr.size = tex.width;
    hdr.cache_key_hash = pcb_cache_key_hash(tex.width);
    hdr.payload_hash = pcb_base_payload_hash(tex.width, tex.height, tex.albedo_ao_rgba, tex.material_normal_rgba);
    hdr.byte_len = exp;

    static std::atomic<uint64_t> tmp_seq{0u};
    std::string tmp;
    UniqueFd tfd;
    for (int a = 0; a < 64; ++a) {
        tmp = "." + fn + ".tmp." + std::to_string(static_cast<long long>(::getpid())) + "." +
              std::to_string(tmp_seq.fetch_add(1u, std::memory_order_relaxed));
        const int fd = ::openat(dfd.get(), tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd >= 0) { tfd.reset(fd); break; }
        if (errno != EEXIST) return false;
    }
    if (!tfd) return false;
    const bool ok =
        io_all_fd(tfd.get(), &hdr, sizeof(hdr), true) &&
        io_all_fd(tfd.get(), const_cast<uint8_t*>(tex.albedo_ao_rgba.data()), exp, true) &&
        io_all_fd(tfd.get(), const_cast<uint8_t*>(tex.material_normal_rgba.data()), exp, true);
    const bool closed = (::close(tfd.release()) == 0);
    if (!ok || !closed || ::renameat(dfd.get(), tmp.c_str(), dfd.get(), fn.c_str()) != 0) {
        (void)::unlinkat(dfd.get(), tmp.c_str(), 0);
        return false;
    }
    return true;
}

std::optional<PcbTextureSet> load_pcb_cache(const std::filesystem::path& path, uint32_t expected_size) {
    if (path.empty() || !path.is_absolute() || !path.has_parent_path()) return std::nullopt;
    const std::string fn = path.filename().string();
    if (!is_safe_cache_filename(fn)) return std::nullopt;
    UniqueFd dfd = open_verified_cache_dir(path.parent_path(), false);
    if (!dfd) return std::nullopt;
    UniqueFd ffd(::openat(dfd.get(), fn.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
    if (!ffd) return std::nullopt;
    struct stat st{};
    const uint32_t s = normalize_tex_size(expected_size);
    const std::size_t exp = static_cast<std::size_t>(s) * s * 4u;
    if (::fstat(ffd.get(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid() ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) != 0u || st.st_size < 0 ||
        static_cast<std::size_t>(st.st_size) != sizeof(PcbCacheHeaderV2) + exp * 2u) return std::nullopt;
    PcbCacheHeaderV2 hdr{};
    if (!io_all_fd(ffd.get(), &hdr, sizeof(hdr), false) || hdr.magic != kPcbCacheMagicV2 ||
        hdr.version != kPcbCacheVersionV2 || hdr.size != s ||
        hdr.cache_key_hash != pcb_cache_key_hash(s) || hdr.byte_len != exp) return std::nullopt;
    PcbTextureSet tex{s, s, std::vector<uint8_t>(exp), std::vector<uint8_t>(exp), {}, {}};
    if (!io_all_fd(ffd.get(), tex.albedo_ao_rgba.data(), exp, false) ||
        !io_all_fd(ffd.get(), tex.material_normal_rgba.data(), exp, false) ||
        pcb_base_payload_hash(s, s, tex.albedo_ao_rgba, tex.material_normal_rgba) != hdr.payload_hash) return std::nullopt;
    populate_mip_pyramid(tex);
    return tex;
}

PcbTextureSet load_or_bake_pcb_textures(uint32_t size, const std::filesystem::path& override_dir) {
    const uint32_t s = normalize_tex_size(size);
    const auto path = cache_file_path(s, override_dir);
    if (!path.empty()) {
        if (auto cached = load_pcb_cache(path, s)) return *cached;
    }
    PcbTextureSet baked = bake_pcb_textures(s);
    if (!path.empty()) (void)save_pcb_cache(baked, path);
    return baked;
}

} // namespace vzlab::bench::d3d
