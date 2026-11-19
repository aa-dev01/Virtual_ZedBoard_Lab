#pragma once

#include "vzlab/pmod_acl_ext_v1.h"
#include "vzlab/pmod_oled_ext_v1.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace vzlab::bench {

struct OledCanvasModel {
    static constexpr unsigned kWidth = 128u;
    static constexpr unsigned kHeight = 32u;
    static constexpr unsigned kPages = 4u;
    static constexpr unsigned kGddramBytes = 512u;

    static_assert(kWidth == VZLAB_OLED_WIDTH, "OLED width mismatch");
    static_assert(kHeight == VZLAB_OLED_HEIGHT, "OLED height mismatch");
    static_assert(kPages == VZLAB_OLED_PAGES, "OLED page count mismatch");
    static_assert(kGddramBytes == VZLAB_OLED_GDDRAM_BYTES, "OLED GDDRAM size mismatch");

    std::array<uint8_t, kGddramBytes> gddram{};
    std::array<float, kWidth * kHeight> phosphor{};
    bool display_on{false};
    bool inverted{false};
    bool entire_on{false};
    bool vdd_on{false};
    bool vbat_on{false};
    uint8_t contrast{0x7Fu};
    uint8_t start_line{0u};
    uint8_t com_scan_desc{0u};
    uint8_t display_offset{0u};
    uint8_t seg_remap{0u};
    uint32_t power_seq_faults{0u};
    uint32_t fault_count{0u};
    uint64_t frame_seq{0u};
    float phosphor_tau_s{0.045f};

    bool pixel_active(unsigned x, unsigned y) const noexcept {
        if (x >= kWidth || y >= kHeight) {
            return false;
        }
        if (!display_on || !vdd_on || !vbat_on) {
            return false;
        }
        if (entire_on) {
            return true;
        }
        const unsigned row = com_scan_desc ? (kHeight - 1u - y) : y;
        const unsigned ram_row =
            (row + (static_cast<unsigned>(start_line) & 31u) +
             (kHeight - (static_cast<unsigned>(display_offset) & 31u))) & 31u;
        const uint8_t col_byte = gddram[(ram_row / 8u) * kWidth + x];
        const bool bit = ((col_byte >> (ram_row & 7u)) & 1u) != 0u;
        return inverted ? !bit : bit;
    }

    void step_phosphor(float dt_s) noexcept {
        const float dt = std::clamp(dt_s, 0.0f, 1.0f);
        const float lit = static_cast<float>(contrast) / 255.0f;
        const float decay = (phosphor_tau_s > 1e-5f) ? std::exp(-dt / phosphor_tau_s) : 0.0f;
        for (unsigned y = 0u; y < kHeight; ++y) {
            for (unsigned x = 0u; x < kWidth; ++x) {
                float& p = phosphor[y * kWidth + x];
                if (pixel_active(x, y)) {
                    p = std::max(p * decay, lit);
                } else {
                    p *= decay;
                    if (p < 1e-4f) {
                        p = 0.0f;
                    }
                }
            }
        }
    }

    void apply_state(const vzlab_pmod_oled_state_v1& st) noexcept {
        display_on = st.display_on != 0u;
        inverted = st.inverted != 0u;
        entire_on = st.entire_on != 0u;
        vdd_on = st.vdd_on != 0u;
        vbat_on = st.vbat_on != 0u;
        contrast = static_cast<uint8_t>(st.contrast & 0xFFu);
        start_line = st.start_line;
        com_scan_desc = st.com_scan_desc;
        display_offset = st.display_offset;
        seg_remap = st.seg_remap;
        power_seq_faults = st.power_seq_faults;
        fault_count = st.fault_count;
        frame_seq = st.frame_seq;
        std::memcpy(gddram.data(), st.gddram, kGddramBytes);
    }

    void set_pixel(unsigned x, unsigned y, bool on = true) noexcept {
        if (x >= kWidth || y >= kHeight) {
            return;
        }
        uint8_t& byte = gddram[(y / 8u) * kWidth + x];
        const uint8_t mask = static_cast<uint8_t>(1u << (y & 7u));
        if (on) {
            byte = static_cast<uint8_t>(byte | mask);
        } else {
            byte = static_cast<uint8_t>(byte & static_cast<uint8_t>(~mask));
        }
    }

    void clear() noexcept {
        gddram.fill(0u);
        ++frame_seq;
    }

    void load_demo_pattern() noexcept {
        gddram.fill(0u);
        vdd_on = true;
        vbat_on = true;
        display_on = true;
        inverted = false;
        entire_on = false;
        contrast = 0xDFu;
        start_line = 0u;
        com_scan_desc = 0u;
        display_offset = 0u;
        seg_remap = 0u;

        // Crisp 128x32 border.
        for (unsigned x = 0u; x < kWidth; ++x) {
            set_pixel(x, 0u, true);
            set_pixel(x, kHeight - 1u, true);
        }
        for (unsigned y = 0u; y < kHeight; ++y) {
            set_pixel(0u, y, true);
            set_pixel(kWidth - 1u, y, true);
        }

        // 5x7 uppercase bitmap text: "ZEDBOARD OLED" centered on upper half.
        constexpr std::string_view kBanner = "ZEDBOARD OLED";
        const unsigned start_x = (kWidth - static_cast<unsigned>(kBanner.size()) * 6u) / 2u;
        for (unsigned i = 0u; i < static_cast<unsigned>(kBanner.size()); ++i) {
            const auto glyph = demo_glyph_5x7(kBanner[i]);
            for (unsigned col = 0u; col < 5u; ++col) {
                const uint8_t bits = glyph[col];
                for (unsigned row = 0u; row < 7u; ++row) {
                    if (((bits >> row) & 1u) != 0u) {
                        set_pixel(start_x + i * 6u + col, 4u + row, true);
                    }
                }
            }
        }

        // Horizontal divider line.
        for (unsigned x = 4u; x < kWidth - 4u; ++x) {
            set_pixel(x, 13u, true);
        }

        // Waveform / spectrum bar strip on lower half (y = 16..28).
        for (unsigned bar = 0u; bar < 28u; ++bar) {
            const unsigned bx = 8u + bar * 4u;
            const double phase = static_cast<double>(bar) * 0.45;
            const double norm = 0.5 + 0.5 * std::sin(phase);
            const unsigned bar_h = 2u + static_cast<unsigned>(std::lround(norm * 10.0));
            for (unsigned dy = 0u; dy < bar_h; ++dy) {
                const unsigned py = 28u - dy;
                set_pixel(bx, py, true);
                set_pixel(bx + 1u, py, true);
                set_pixel(bx + 2u, py, true);
            }
        }

        ++frame_seq;
    }

private:
    static constexpr std::array<uint8_t, 5> demo_glyph_5x7(char c) noexcept {
        switch (c) {
        case 'A': return {0x7Eu, 0x11u, 0x11u, 0x11u, 0x7Eu};
        case 'B': return {0x7Fu, 0x49u, 0x49u, 0x49u, 0x36u};
        case 'D': return {0x7Fu, 0x41u, 0x41u, 0x22u, 0x1Cu};
        case 'E': return {0x7Fu, 0x49u, 0x49u, 0x49u, 0x41u};
        case 'L': return {0x7Fu, 0x40u, 0x40u, 0x40u, 0x40u};
        case 'O': return {0x3Eu, 0x41u, 0x41u, 0x41u, 0x3Eu};
        case 'R': return {0x7Fu, 0x09u, 0x19u, 0x29u, 0x46u};
        case 'Z': return {0x61u, 0x51u, 0x49u, 0x45u, 0x43u};
        default:  return {0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
        }
    }
};

struct Vec2 {
    float x{};
    float y{};
};

struct Vec3 {
    float x{};
    float y{};
    float z{};
};

struct AclTiltModel {
    static constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

    float pitch_deg{0.0f};
    float roll_deg{0.0f};
    float yaw_deg{0.0f};
    bool manual_xyz{false};
    float manual_ax_g{0.0f};
    float manual_ay_g{0.0f};
    float manual_az_g{1.0f};
    bool free_fall{false};
    bool vibration_enabled{false};
    float vib_amp_g{0.25f};
    float vib_freq_hz{12.0f};
    float shock_peak_g{4.0f};
    uint32_t pending_shock_samples{0u};

    Vec3 gravity_vector() const noexcept {
        if (free_fall) {
            return {0.0f, 0.0f, 0.0f};
        }
        if (manual_xyz) {
            return {manual_ax_g, manual_ay_g, manual_az_g};
        }
        const float p = pitch_deg * kDegToRad;
        const float r = roll_deg * kDegToRad;
        return {-std::sin(p), std::cos(p) * std::sin(r), std::cos(p) * std::cos(r)};
    }

    Vec3 rotate_point(Vec3 pt) const noexcept {
        const float r = roll_deg * kDegToRad;
        const float p = pitch_deg * kDegToRad;
        const float y = yaw_deg * kDegToRad;

        const float cr = std::cos(r);
        const float sr = std::sin(r);
        const float cp = std::cos(p);
        const float sp = std::sin(p);
        const float cy = std::cos(y);
        const float sy = std::sin(y);

        // Roll (X)
        const float x1 = pt.x;
        const float y1 = pt.y * cr - pt.z * sr;
        const float z1 = pt.y * sr + pt.z * cr;

        // Pitch (Y)
        const float x2 = x1 * cp + z1 * sp;
        const float y2 = y1;
        const float z2 = -x1 * sp + z1 * cp;

        // Yaw (Z)
        const float x3 = x2 * cy - y2 * sy;
        const float y3 = x2 * sy + y2 * cy;
        const float z3 = z2;

        return {x3, y3, z3};
    }

    Vec2 project_sphere(Vec3 pt, float radius) const noexcept {
        if (radius <= 0.0f) {
            return {0.0f, 0.0f};
        }
        float px = pt.x * radius;
        float py = -pt.y * radius;
        const float dist = std::hypot(px, py);
        if (dist > radius) {
            const float scale = radius / dist;
            px *= scale;
            py *= scale;
        }
        return {px, py};
    }

    void trigger_shock(uint32_t samples = 4u) noexcept {
        pending_shock_samples = samples;
    }

    void reset_level() noexcept {
        pitch_deg = 0.0f;
        roll_deg = 0.0f;
        yaw_deg = 0.0f;
        manual_xyz = false;
        manual_ax_g = 0.0f;
        manual_ay_g = 0.0f;
        manual_az_g = 1.0f;
        free_fall = false;
        vibration_enabled = false;
        pending_shock_samples = 0u;
    }

    vzlab_pmod_acl_kinematics_v1 to_kinematics() const noexcept {
        vzlab_pmod_acl_kinematics_v1 kin{};
        kin.struct_bytes = sizeof(vzlab_pmod_acl_kinematics_v1);
        kin.flags = 0u;
        if (free_fall) {
            kin.flags |= VZLAB_ACL_KIN_FREE_FALL;
        }
        if (vibration_enabled) {
            kin.flags |= VZLAB_ACL_KIN_VIBRATION;
        }
        const Vec3 g = gravity_vector();
        kin.ax_g = static_cast<double>(g.x);
        kin.ay_g = static_cast<double>(g.y);
        kin.az_g = static_cast<double>(g.z);
        kin.vib_amp_g = static_cast<double>(vib_amp_g);
        kin.vib_freq_hz = static_cast<double>(vib_freq_hz);
        kin.shock_ax_g = 0.0;
        kin.shock_ay_g = 0.0;
        kin.shock_az_g = static_cast<double>(shock_peak_g);
        kin.shock_samples = pending_shock_samples;
        kin.reserved = 0u;
        return kin;
    }

    std::array<int16_t, 3> quantized_full_res_lsb() const noexcept {
        const auto quantize = [](float g) noexcept -> int16_t {
            const long v = std::lround(static_cast<double>(g) * 256.0);
            return static_cast<int16_t>(std::clamp<long>(v, -4096L, 4095L));
        };
        const Vec3 g = gravity_vector();
        return {quantize(g.x), quantize(g.y), quantize(g.z)};
    }
};

} // namespace vzlab::bench
