#include "bench/pmod_widgets.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

using namespace vzlab::bench;

void require(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        std::exit(1);
    }
}

bool near(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

bool near_d(double a, double b, double eps = 1e-5) {
    return std::fabs(a - b) <= eps;
}

void test_oled_gddram_and_gating() {
    OledCanvasModel m{};
    require(!m.pixel_active(0u, 0u), "unpowered OLED pixel must be inactive");

    // Populate one pixel in each of the 4 pages (LSB-top vertical columns).
    // Page 0: y=0 (bit 0) and y=7 (bit 7) at x=5
    m.gddram[0u * OledCanvasModel::kWidth + 5u] = 0x81u;
    // Page 1: y=8 (bit 0) and y=11 (bit 3) at x=12
    m.gddram[1u * OledCanvasModel::kWidth + 12u] = 0x09u;
    // Page 2: y=18 (bit 2) at x=64
    m.gddram[2u * OledCanvasModel::kWidth + 64u] = 0x04u;
    // Page 3: y=31 (bit 7) at x=127
    m.gddram[3u * OledCanvasModel::kWidth + 127u] = 0x80u;

    // Power/display gating: all three (vdd_on, vbat_on, display_on) required.
    m.vdd_on = true;
    m.vbat_on = true;
    m.display_on = false;
    require(!m.pixel_active(5u, 0u), "display_on=false must gate pixels off");

    m.display_on = true;
    m.vdd_on = false;
    require(!m.pixel_active(5u, 0u), "vdd_on=false must gate pixels off");

    m.vdd_on = true;
    m.vbat_on = false;
    require(!m.pixel_active(5u, 0u), "vbat_on=false must gate pixels off");

    m.vbat_on = true;
    require(m.pixel_active(5u, 0u), "page 0 bit 0 active");
    require(!m.pixel_active(5u, 1u), "page 0 bit 1 inactive");
    require(m.pixel_active(5u, 7u), "page 0 bit 7 active");
    require(m.pixel_active(12u, 8u), "page 1 bit 0 active");
    require(m.pixel_active(12u, 11u), "page 1 bit 3 active");
    require(!m.pixel_active(12u, 12u), "page 1 bit 4 inactive");
    require(m.pixel_active(64u, 18u), "page 2 bit 2 active");
    require(m.pixel_active(127u, 31u), "page 3 bit 7 active");

    // Bounds checks.
    require(!m.pixel_active(128u, 0u), "x=128 out of bounds");
    require(!m.pixel_active(0u, 32u), "y=32 out of bounds");
    require(!m.pixel_active(999u, 999u), "large coords out of bounds");

    // Inverted flag.
    m.inverted = true;
    require(!m.pixel_active(5u, 0u), "inverted lit pixel becomes dark");
    require(m.pixel_active(5u, 1u), "inverted dark pixel becomes lit");
    m.inverted = false;

    // Entire-on flag (SSD1306 0xA5 forces all pixels ON regardless of 0xA7 inversion).
    m.entire_on = true;
    require(m.pixel_active(0u, 0u), "entire_on lights dark pixel");
    require(m.pixel_active(5u, 1u), "entire_on lights all pixels");
    m.inverted = true;
    require(m.pixel_active(0u, 0u), "entire_on (0xA5) stays lit even when inverted (0xA7)");
    m.entire_on = false;
    m.inverted = false;

    // Row scan mapping: start_line = 1 maps RAM row 1 to display y = 0.
    m.gddram.fill(0u);
    m.set_pixel(10u, 1u, true);  // RAM row 1 at x=10
    m.set_pixel(20u, 31u, true); // RAM row 31 at x=20
    m.start_line = 1u;
    m.com_scan_desc = 0u;
    m.display_offset = 0u;
    require(m.pixel_active(10u, 0u), "start_line=1 maps RAM row 1 to display y=0");
    require(!m.pixel_active(10u, 1u), "start_line=1 shifts RAM row 1 off display y=1");
    require(m.pixel_active(20u, 30u), "start_line=1 maps RAM row 31 to display y=30");

    // COM scan direction: com_scan_desc = 1 mirrors rows vertically.
    m.start_line = 0u;
    m.com_scan_desc = 1u;
    require(m.pixel_active(20u, 0u), "com_scan_desc=1 maps RAM row 31 to display y=0");
    require(!m.pixel_active(20u, 31u), "com_scan_desc=1 moves RAM row 31 off display y=31");
    require(m.pixel_active(10u, 30u), "com_scan_desc=1 maps RAM row 1 to display y=30");

    // Display offset: display_offset = 2 shifts RAM row 1 down to display y = 3.
    m.com_scan_desc = 0u;
    m.display_offset = 2u;
    require(m.pixel_active(10u, 3u), "display_offset=2 shifts RAM row 1 to display y=3");
    m.display_offset = 0u;
}

void test_oled_phosphor_decay() {
    OledCanvasModel m{};
    m.vdd_on = true;
    m.vbat_on = true;
    m.display_on = true;
    m.contrast = 255u;
    m.phosphor_tau_s = 0.045f;
    m.set_pixel(10u, 10u, true);

    // Step once while lit: pixel snaps immediately to contrast/255 = 1.0f.
    m.step_phosphor(1.0f / 60.0f);
    const float p0 = m.phosphor[10u * OledCanvasModel::kWidth + 10u];
    require(near(p0, 1.0f, 1e-5f), "lit pixel snaps to 1.0 at full contrast");
    require(near(m.phosphor[0u], 0.0f, 1e-5f), "unlit pixel remains 0.0");

    // Turn pixel off and verify monotonic exponential decay: 1.0 -> mid -> <0.01 -> 0.0.
    m.set_pixel(10u, 10u, false);
    m.step_phosphor(0.045f); // 1 * tau -> exp(-1) ~ 0.36788
    const float p1 = m.phosphor[10u * OledCanvasModel::kWidth + 10u];
    require(p1 < p0 && p1 > 0.30f && p1 < 0.42f, "1*tau decay in expected mid range");

    m.step_phosphor(0.045f); // 2 * tau -> exp(-2) ~ 0.13534
    const float p2 = m.phosphor[10u * OledCanvasModel::kWidth + 10u];
    require(p2 < p1 && p2 > 0.10f && p2 < 0.18f, "2*tau decay strictly monotonic");

    // Advance 5 more tau -> < 0.01
    for (int i = 0; i < 5; ++i) {
        m.step_phosphor(0.045f);
    }
    const float p3 = m.phosphor[10u * OledCanvasModel::kWidth + 10u];
    require(p3 < 0.01f && p3 < p2, "phosphor decays below 0.01");

    // Advance large step -> clamped to zero below 1e-4f.
    m.step_phosphor(1.0f);
    require(m.phosphor[10u * OledCanvasModel::kWidth + 10u] == 0.0f, "phosphor zeroes below 1e-4f");

    // Contrast scaling check.
    m.contrast = 0x7Fu;
    m.set_pixel(10u, 10u, true);
    m.step_phosphor(0.016f);
    require(near(m.phosphor[10u * OledCanvasModel::kWidth + 10u], 127.0f / 255.0f, 1e-4f),
            "phosphor respects contrast level");
}

void test_oled_apply_state_and_demo() {
    OledCanvasModel m{};
    vzlab_pmod_oled_state_v1 st{};
    st.struct_bytes = sizeof(st);
    st.width = VZLAB_OLED_WIDTH;
    st.height = VZLAB_OLED_HEIGHT;
    st.display_on = 1u;
    st.inverted = 0u;
    st.entire_on = 0u;
    st.contrast = 0xA5u;
    st.vdd_on = 1u;
    st.vbat_on = 1u;
    st.power_seq_faults = VZLAB_OLED_FAULT_VBAT_BEFORE_VDD;
    st.fault_count = 3u;
    st.start_line = 2u;
    st.com_scan_desc = 1u;
    st.display_offset = 4u;
    st.seg_remap = 1u;
    st.frame_seq = 42u;
    st.gddram[128u + 33u] = 0x55u;

    m.apply_state(st);
    require(m.display_on && m.vdd_on && m.vbat_on && !m.inverted && !m.entire_on, "apply_state flags");
    require(m.contrast == 0xA5u, "apply_state contrast");
    require(m.start_line == 2u && m.com_scan_desc == 1u &&
            m.display_offset == 4u && m.seg_remap == 1u,
            "apply_state scan mapping fields");
    require(m.power_seq_faults == VZLAB_OLED_FAULT_VBAT_BEFORE_VDD, "apply_state power_seq_faults");
    require(m.fault_count == 3u, "apply_state fault_count");
    require(m.frame_seq == 42u, "apply_state frame_seq");
    // Reset scan mapping to defaults before checking direct GDDRAM row coordinates
    m.start_line = 0u;
    m.com_scan_desc = 0u;
    m.display_offset = 0u;
    require(m.pixel_active(33u, 8u), "apply_state gddram bit 0 set");
    require(!m.pixel_active(33u, 9u), "apply_state gddram bit 1 clear");
    require(m.pixel_active(33u, 10u), "apply_state gddram bit 2 set");

    const uint64_t seq_before_demo = m.frame_seq;
    m.load_demo_pattern();
    require(m.vdd_on && m.vbat_on && m.display_on, "demo pattern powers on display");
    require(m.contrast == 0xDFu, "demo pattern sets contrast 0xDF");
    require(m.frame_seq == seq_before_demo + 1u, "demo pattern increments frame_seq");
    require(m.pixel_active(0u, 0u) && m.pixel_active(127u, 0u) &&
            m.pixel_active(0u, 31u) && m.pixel_active(127u, 31u),
            "demo pattern draws border corners");

    unsigned lit_count = 0u;
    for (unsigned y = 0u; y < OledCanvasModel::kHeight; ++y) {
        for (unsigned x = 0u; x < OledCanvasModel::kWidth; ++x) {
            if (m.pixel_active(x, y)) {
                ++lit_count;
            }
        }
    }
    require(lit_count > 400u && lit_count < 3500u, "demo pattern draws banner and bars");

    m.clear();
    require(m.frame_seq == seq_before_demo + 2u, "clear increments frame_seq");
    require(!m.pixel_active(0u, 0u), "clear zeroes gddram");
}

void test_acl_kinematics_and_projection() {
    AclTiltModel acl{};

    // Level: (0, 0, +1g)
    {
        const Vec3 g = acl.gravity_vector();
        require(near(g.x, 0.0f) && near(g.y, 0.0f) && near(g.z, 1.0f), "level gravity is (0, 0, +1)");
        const auto lsb = acl.quantized_full_res_lsb();
        require(lsb[0] == 0 && lsb[1] == 0 && lsb[2] == 256, "level FULL_RES LSB is (0, 0, +256)");
    }

    // pitch = +90 -> (-1, 0, 0)
    acl.pitch_deg = 90.0f;
    acl.roll_deg = 0.0f;
    {
        const Vec3 g = acl.gravity_vector();
        require(near(g.x, -1.0f) && near(g.y, 0.0f) && near(g.z, 0.0f), "pitch=+90 gives (-1, 0, 0)");
        const auto lsb = acl.quantized_full_res_lsb();
        require(lsb[0] == -256 && lsb[1] == 0 && lsb[2] == 0, "pitch=+90 FULL_RES LSB is (-256, 0, 0)");
    }

    // roll = +90 -> (0, +1, 0)
    acl.pitch_deg = 0.0f;
    acl.roll_deg = 90.0f;
    {
        const Vec3 g = acl.gravity_vector();
        require(near(g.x, 0.0f) && near(g.y, 1.0f) && near(g.z, 0.0f), "roll=+90 gives (0, +1, 0)");
    }

    // Diagonal pitch/roll unit norm |g| == 1.0
    const std::array<std::pair<float, float>, 4> angles{{
        {35.0f, -42.0f},
        {-60.0f, 125.0f},
        {45.0f, 45.0f},
        {-15.5f, -170.0f},
    }};
    for (const auto& [p, r] : angles) {
        acl.pitch_deg = p;
        acl.roll_deg = r;
        const Vec3 g = acl.gravity_vector();
        const float norm = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
        require(near(norm, 1.0f, 1e-5f), "diagonal pitch/roll gravity has unit norm");
    }

    // Manual XYZ & saturation clamping
    acl.manual_xyz = true;
    acl.manual_ax_g = 2.5f;
    acl.manual_ay_g = -20.0f;
    acl.manual_az_g = 20.0f;
    {
        const Vec3 g = acl.gravity_vector();
        require(near(g.x, 2.5f) && near(g.y, -20.0f) && near(g.z, 20.0f), "manual_xyz returns manual values");
        const auto lsb = acl.quantized_full_res_lsb();
        require(lsb[0] == 640 && lsb[1] == -4096 && lsb[2] == 4095, "FULL_RES clamps to [-4096, 4095]");
    }

    // Free-fall overrides tilt & manual_xyz
    acl.free_fall = true;
    {
        const Vec3 g = acl.gravity_vector();
        require(near(g.x, 0.0f) && near(g.y, 0.0f) && near(g.z, 0.0f), "free_fall returns (0, 0, 0)");
    }

    // trigger_shock + vibration + to_kinematics()
    acl.vibration_enabled = true;
    acl.vib_amp_g = 0.35f;
    acl.vib_freq_hz = 25.0f;
    acl.shock_peak_g = 5.5f;
    acl.trigger_shock(6u);
    {
        const vzlab_pmod_acl_kinematics_v1 kin = acl.to_kinematics();
        require(kin.struct_bytes == sizeof(vzlab_pmod_acl_kinematics_v1), "kinematics struct_bytes");
        require((kin.flags & VZLAB_ACL_KIN_FREE_FALL) != 0u, "kinematics FREE_FALL flag");
        require((kin.flags & VZLAB_ACL_KIN_VIBRATION) != 0u, "kinematics VIBRATION flag");
        require(near_d(kin.ax_g, 0.0) && near_d(kin.ay_g, 0.0) && near_d(kin.az_g, 0.0), "kinematics free-fall g");
        require(near_d(kin.vib_amp_g, 0.35) && near_d(kin.vib_freq_hz, 25.0), "kinematics vibration params");
        require(near_d(kin.shock_az_g, 5.5) && kin.shock_samples == 6u, "kinematics shock params");
        require(kin.reserved == 0u, "kinematics reserved zero");
    }

    // reset_level
    acl.reset_level();
    require(near(acl.pitch_deg, 0.0f) && near(acl.roll_deg, 0.0f) && near(acl.yaw_deg, 0.0f), "reset_level angles");
    require(!acl.manual_xyz && !acl.free_fall && !acl.vibration_enabled && acl.pending_shock_samples == 0u,
            "reset_level flags and shock");
    require(near(acl.gravity_vector().z, 1.0f), "reset_level gravity +1g");

    // rotate_point preserves norm and project_sphere stays within radius
    acl.pitch_deg = 37.0f;
    acl.roll_deg = -58.0f;
    acl.yaw_deg = 22.0f;
    const Vec3 rot = acl.rotate_point({1.0f, 0.0f, 0.0f});
    const float rlen = std::sqrt(rot.x * rot.x + rot.y * rot.y + rot.z * rot.z);
    require(near(rlen, 1.0f, 1e-5f), "rotate_point preserves unit norm");

    const float radius = 64.0f;
    const Vec2 p_unit = acl.project_sphere(rot, radius);
    require(std::hypot(p_unit.x, p_unit.y) <= radius + 1e-3f, "project_sphere unit vector inside radius");

    const Vec2 p_big = acl.project_sphere({10.0f, -10.0f, 3.0f}, radius);
    require(near(std::hypot(p_big.x, p_big.y), radius, 1e-3f), "project_sphere clamps large vector to radius");

    const Vec2 p_top = acl.project_sphere({0.0f, 1.0f, 0.0f}, radius);
    require(near(p_top.x, 0.0f) && near(p_top.y, -radius), "project_sphere flips Y for screen coordinates");

    const Vec2 p_zero = acl.project_sphere({1.0f, 1.0f, 1.0f}, 0.0f);
    require(near(p_zero.x, 0.0f) && near(p_zero.y, 0.0f), "project_sphere zero radius returns origin");
}

} // namespace

int main() {
    test_oled_gddram_and_gating();
    test_oled_phosphor_decay();
    test_oled_apply_state_and_demo();
    test_acl_kinematics_and_projection();
    std::cout << "PASS bench.pmod-widgets\n";
    return 0;
}
