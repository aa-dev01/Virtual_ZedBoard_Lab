#include "plugin/host.hpp"
#include "plugin/loader.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/pmod_ssd_ext_v1.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <systemc>
#include <vector>

using namespace vzlab;
using namespace vzlab::sim;

namespace {

void check(bool condition, const std::string& msg) {
    if (!condition) {
        throw std::runtime_error("ASSERT FAILED: " + msg);
    }
}

class SsdHarness {
public:
    explicit SsdHarness(const std::filesystem::path& plugin_path)
        : guard_(4096),
          capture_(false),
          clk_("clk", 0, 1, Pull::none, guard_, capture_),
          reset_n_("reset_n", 1, 1, Pull::none, guard_, capture_),
          mux_(guard_, capture_) {
        constexpr ActorId kDriver = 77u;
        d_reset_ = reset_n_.bind(kDriver, DriveMode::push_pull, Logic::known(0));
        static constexpr std::array<uint8_t, 8> kPins{1, 2, 3, 4, 7, 8, 9, 10};
        for (std::size_t i = 0; i < 8u; ++i) {
            d_pins_[i] = mux_.bind(PmodHeader::JA, kPins[i], kDriver, DriveMode::push_pull, Logic::known(0));
        }

        host_ = std::make_unique<plugin::Host>(
            "pmod_ssd_host", mux_.make_plugin_graph(clk_, reset_n_), 8192u);

        constexpr uint32_t kSub = VZLAB_READ | VZLAB_SUBSCRIBE;
        std::vector<plugin::Grant> grants = {
            {"aa", plugin_net_id(PmodHeader::JA, 1), kSub, VZLAB_PUSH_PULL},
            {"ab", plugin_net_id(PmodHeader::JA, 2), kSub, VZLAB_PUSH_PULL},
            {"ac", plugin_net_id(PmodHeader::JA, 3), kSub, VZLAB_PUSH_PULL},
            {"ad", plugin_net_id(PmodHeader::JA, 4), kSub, VZLAB_PUSH_PULL},
            {"ae", plugin_net_id(PmodHeader::JA, 7), kSub, VZLAB_PUSH_PULL},
            {"af", plugin_net_id(PmodHeader::JA, 8), kSub, VZLAB_PUSH_PULL},
            {"ag", plugin_net_id(PmodHeader::JA, 9), kSub, VZLAB_PUSH_PULL},
            {"cat", plugin_net_id(PmodHeader::JA, 10), kSub, VZLAB_PUSH_PULL},
        };
        plugin_id_ = host_->add(plugin_path, "", std::move(grants));
        ext_ = static_cast<const vzlab_pmod_ssd_ext_v1*>(
            host_->library(plugin_id_).api().extension(VZLAB_PMOD_SSD_EXT_V1));
        check(ext_ != nullptr, "missing VZLAB_PMOD_SSD_EXT_V1");
        check(ext_->struct_bytes >= sizeof(vzlab_pmod_ssd_ext_v1) && ext_->abi_major == 1u &&
                  ext_->read_state != nullptr && ext_->advance_time != nullptr,
              "invalid VZLAB_PMOD_SSD_EXT_V1 table");

        sc_core::sc_start(sc_core::SC_ZERO_TIME);
        host_->cold_start();
        step();
    }

    ~SsdHarness() {
        if (host_) {
            host_->shutdown();
        }
    }

    void step(uint64_t ps = 10u) {
        sc_core::sc_start(static_cast<double>(ps), sc_core::SC_PS);
    }

    void advance_ps(uint64_t duration_ps) {
        const uint64_t target = now_ps() + duration_ps;
        while (now_ps() < target) {
            if (host_->drain_due()) {
                sc_core::sc_start(sc_core::SC_ZERO_TIME);
            }
            const uint64_t now = now_ps();
            if (now >= target) {
                break;
            }
            uint64_t step_ps = target - now;
            const uint64_t next = host_->next_deadline();
            if (next != UINT64_MAX && next > now && (next - now) < step_ps) {
                step_ps = next - now;
            }
            sc_core::sc_start(static_cast<double>(step_ps), sc_core::SC_PS);
            if (host_->drain_due()) {
                sc_core::sc_start(sc_core::SC_ZERO_TIME);
            }
        }
        while (host_->drain_due()) {
            sc_core::sc_start(sc_core::SC_ZERO_TIME);
        }
    }

    void release_reset() {
        reset_n_.drive(d_reset_, kDriver_, Logic::known(1u));
        step();
    }

    void drive_ssd(uint8_t seg_mask, uint8_t cat) {
        static constexpr std::array<uint8_t, 7> kSegPins{1, 2, 3, 4, 7, 8, 9};
        for (std::size_t i = 0; i < 7u; ++i) {
            mux_.drive(
                PmodHeader::JA,
                kSegPins[i],
                d_pins_[i],
                kDriver_,
                Logic::known(((seg_mask >> i) & 1u) != 0u ? 1u : 0u));
        }
        mux_.drive(PmodHeader::JA, 10, d_pins_[7], kDriver_, Logic::known(cat ? 1u : 0u));
        step(10u);
    }

    void drive_cat_raw(Logic v) {
        mux_.drive(PmodHeader::JA, 10, d_pins_[7], kDriver_, v);
        step(10u);
    }

    vzlab_pmod_ssd_state_v1 read_state(bool advance_now = true) const {
        if (advance_now) {
            check(ext_->advance_time(host_->instance(plugin_id_), now_ps()) == VZLAB_OK,
                  "advance_time failed");
        }
        vzlab_pmod_ssd_state_v1 st{};
        st.struct_bytes = static_cast<uint32_t>(sizeof(st));
        check(ext_->read_state(host_->instance(plugin_id_), &st) == VZLAB_OK, "read_state failed");
        return st;
    }

    const vzlab_pmod_ssd_ext_v1* ext() const noexcept { return ext_; }
    plugin::Host& host() noexcept { return *host_; }
    std::size_t plugin_id() const noexcept { return plugin_id_; }
    static uint64_t now_ps() { return sc_core::sc_time_stamp().value(); }

private:
    static constexpr ActorId kDriver_ = 77u;
    ActivityGuard guard_;
    Capture capture_;
    Net clk_;
    Net reset_n_;
    PmodMux mux_;
    DriverHandle d_reset_{};
    std::array<DriverHandle, 8> d_pins_{};
    std::unique_ptr<plugin::Host> host_;
    std::size_t plugin_id_{0u};
    const vzlab_pmod_ssd_ext_v1* ext_{nullptr};
};

void case_static_digits(const std::filesystem::path& plugin_path) {
    // 1. Direct ABI negative validation on plugin entry & extension
    {
        plugin::Library lib(plugin_path);
        const auto& api = lib.api();
        check(std::string_view(api.identity) == "vzlab.pmod.ssd/1", "unexpected plugin identity");
        check(api.extension("unknown.ext") == nullptr, "unknown extension must return NULL");
        const auto* ext = static_cast<const vzlab_pmod_ssd_ext_v1*>(
            api.extension(VZLAB_PMOD_SSD_EXT_V1));
        check(ext != nullptr, "missing SSD extension");

        void* bad_out = reinterpret_cast<void*>(0x1);
        check(api.create(nullptr, nullptr, &bad_out) == VZLAB_E_ABI && bad_out == nullptr,
              "create(nullptr) must return VZLAB_E_ABI and null out");
        vzlab_pmod_ssd_state_v1 st{};
        check(ext->read_state(nullptr, &st) == VZLAB_E_ARGUMENT, "read_state(nullptr) rejected");
        check(ext->advance_time(nullptr, 0u) == VZLAB_E_ARGUMENT, "advance_time(nullptr) rejected");
    }

    SsdHarness h(plugin_path);
    h.release_reset();

    // 2. Drive Digit 0 ('0' = 0x3F: AA..AF high, AG low, CAT=0) for 500 us
    h.drive_ssd(0x3Fu, 0u);
    h.advance_ps(500'000'000ULL);
    auto s0 = h.read_state();
    check((s0.flags & VZLAB_PMOD_SSD_STATE_VALID) != 0u, "VALID flag must be set");
    check((s0.flags & VZLAB_PMOD_SSD_STATE_CAT_HIGH) == 0u, "CAT_HIGH must be clear when CAT=0");
    check((s0.flags & VZLAB_PMOD_SSD_STATE_MUX_ACTIVE) == 0u, "MUX_ACTIVE must be clear on static digit");
    check(s0.active_cat == 0u, "active_cat must be 0");
    check(s0.digit_seg_mask[0] == 0x3Fu, "digit 0 seg mask must be 0x3F");
    check(s0.digit_seg_mask[1] == 0u, "digit 1 seg mask must be 0");
    for (int seg = 0; seg < 6; ++seg) {
        check(s0.seg_intensity_q16[0][seg] >= 65000u, "digit 0 active segment must saturate near 65535");
    }
    check(s0.seg_intensity_q16[0][6] == 0u, "digit 0 AG must be 0");
    for (int seg = 0; seg < 7; ++seg) {
        check(s0.seg_intensity_q16[1][seg] == 0u, "digit 1 must remain 0");
    }

    // 3. Switch statically to Digit 1 ('1' = 0x06: AB, AC high, CAT=1) for 500 us
    h.drive_ssd(0x06u, 1u);
    h.advance_ps(500'000'000ULL);
    auto s1 = h.read_state();
    check((s1.flags & VZLAB_PMOD_SSD_STATE_CAT_HIGH) != 0u, "CAT_HIGH must be set when CAT=1");
    check(s1.active_cat == 1u, "active_cat must be 1");
    check(s1.digit_seg_mask[1] == 0x06u, "digit 1 seg mask must be 0x06");
    check(s1.seg_intensity_q16[1][1] >= 65000u && s1.seg_intensity_q16[1][2] >= 65000u,
          "digit 1 AB/AC must saturate near 65535");
    check(s1.seg_intensity_q16[1][0] == 0u && s1.seg_intensity_q16[1][6] == 0u,
          "digit 1 off segments must be 0");
    // Digit 0 was on at 65535, decayed over 500 us with tau=16 ms -> ~63519
    check(s1.seg_intensity_q16[0][0] >= 62000u && s1.seg_intensity_q16[0][0] <= 64500u,
          "digit 0 must decay slightly over 500 us");

    // 4. Unknown X on CAT pauses charging and decays cleanly without crashing
    h.drive_cat_raw(Logic::unknown());
    h.advance_ps(1'000'000'000ULL);
    auto sx = h.read_state();
    check((sx.flags & VZLAB_PMOD_SSD_STATE_VALID) != 0u, "VALID flag remains set on unknown CAT");
    check(sx.seg_intensity_q16[1][1] < s1.seg_intensity_q16[1][1], "unknown CAT must decay segments");

    // 5. Negative advance_time check
    check(h.ext()->advance_time(h.host().instance(h.plugin_id()), 0u) == VZLAB_E_ARGUMENT,
          "backwards advance_time must return VZLAB_E_ARGUMENT");

    std::cout << "PASS pmod_ssd.static-digits\n";
}

void case_pov_mux(const std::filesystem::path& plugin_path) {
    SsdHarness h(plugin_path);
    h.release_reset();

    // 1 kHz POV multiplex: 500 us Digit 0 ('A'=0x77), 500 us Digit 1 ('5'=0x6D) for 40 ms
    constexpr uint8_t kSegA = 0x77u; // A,B,C,E,F,G
    constexpr uint8_t kSeg5 = 0x6Du; // A,C,D,F,G
    constexpr uint64_t kHalfPeriodPs = 500'000'000ULL;

    for (int cycle = 0; cycle < 40; ++cycle) {
        h.drive_ssd(kSegA, 0u);
        h.advance_ps(kHalfPeriodPs);
        h.drive_ssd(kSeg5, 1u);
        h.advance_ps(kHalfPeriodPs);
    }

    const auto st = h.read_state();
    check((st.flags & VZLAB_PMOD_SSD_STATE_VALID) != 0u, "VALID flag missing in POV mux");
    check((st.flags & VZLAB_PMOD_SSD_STATE_MUX_ACTIVE) != 0u, "MUX_ACTIVE flag must be set");
    check(st.digit_seg_mask[0] == kSegA, "digit 0 mask mismatch in POV mux");
    check(st.digit_seg_mask[1] == kSeg5, "digit 1 mask mismatch in POV mux");
    check(st.cat_toggle_count >= 78u, "expected >= 78 CAT toggles over 40 cycles");
    check(st.mux_period_ps == 1'000'000'000ULL ||
              (st.mux_period_ps >= 999'000'000ULL && st.mux_period_ps <= 1'001'000'000ULL),
          "expected ~1 ms mux_period_ps, got " + std::to_string(st.mux_period_ps));
    check(st.frame_seq > 0u, "frame_seq must advance during POV mux");

    for (int seg = 0; seg < 7; ++seg) {
        const bool d0_on = ((kSegA >> seg) & 1u) != 0u;
        const bool d1_on = ((kSeg5 >> seg) & 1u) != 0u;
        if (d0_on) {
            check(st.seg_intensity_q16[0][seg] >= 60000u,
                  "digit 0 lit segment must persist brightly during 1 kHz POV mux");
        } else {
            check(st.seg_intensity_q16[0][seg] == 0u,
                  "digit 0 unlit segment must remain 0 during POV mux");
        }
        if (d1_on) {
            check(st.seg_intensity_q16[1][seg] >= 60000u,
                  "digit 1 lit segment must persist brightly during 1 kHz POV mux");
        } else {
            check(st.seg_intensity_q16[1][seg] == 0u,
                  "digit 1 unlit segment must remain 0 during POV mux");
        }
    }

    std::cout << "PASS pmod_ssd.pov-mux (toggles=" << st.cat_toggle_count
              << ", period_ps=" << st.mux_period_ps << ")\n";
}

void case_pov_decay_timer(const std::filesystem::path& plugin_path) {
    SsdHarness h(plugin_path);
    h.release_reset();

    // Charge Digit 0 ('8'=0x7F) for 2 ms (one timer tick), verify decay timer is armed
    h.drive_ssd(0x7Fu, 0u);
    h.advance_ps(2'000'000'000ULL);
    check(h.host().timer_count() == 1u, "decay timer must be armed while SSD segments glow");
    const auto lit = h.read_state(false);
    check(lit.seg_intensity_q16[0][0] >= 65000u, "expected full glow after 2 ms charge");

    // Turn off all segments, advance 16 ms via SystemC timer ticks ONLY (no advance_time!)
    h.drive_ssd(0x00u, 0u);
    h.advance_ps(16'000'000'000ULL);
    const auto mid = h.read_state(false);
    // ~16 ms decay -> exp(-1) ~= 0.3679 -> ~24110 (after 2ms quantized timer ticks)
    check(mid.seg_intensity_q16[0][0] > 18000u && mid.seg_intensity_q16[0][0] < 32000u,
          "expected ~1/e exponential POV decay at 16 ms, got " + std::to_string(mid.seg_intensity_q16[0][0]));
    check(h.host().timer_count() == 1u, "decay timer must stay armed while segments still glow");

    // Advance another 220 ms so all segments snap cleanly to 0 and disarm timer
    h.advance_ps(220'000'000'000ULL);
    const auto off = h.read_state(false);
    for (int d = 0; d < 2; ++d) {
        check(off.digit_seg_mask[d] == 0u, "decayed digit mask must clear to 0");
        for (int seg = 0; seg < 7; ++seg) {
            check(off.seg_intensity_q16[d][seg] == 0u,
                  "decayed segment intensity must reach exact 0");
        }
    }
    check(h.host().timer_count() == 0u, "decay timer must cancel/disarm once glow decays to 0");

    std::cout << "PASS pmod_ssd.pov-decay-timer\n";
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        std::filesystem::path plugin_path;
        std::string selected_case;
        for (int i = 1; i < argc; ++i) {
            const std::string_view a = argv[i];
            if (a == "--plugin" && i + 1 < argc) {
                plugin_path = argv[++i];
            } else if (a == "--case" && i + 1 < argc) {
                selected_case = argv[++i];
            } else {
                throw std::runtime_error("usage: vzlab-pmod-ssd-tests --plugin <so> --case <static-digits|pov-mux|pov-decay-timer>");
            }
        }
        if (plugin_path.empty() || selected_case.empty()) {
            throw std::runtime_error("--plugin and --case are required");
        }

        if (selected_case == "static-digits") {
            case_static_digits(plugin_path);
        } else if (selected_case == "pov-mux") {
            case_pov_mux(plugin_path);
        } else if (selected_case == "pov-decay-timer") {
            case_pov_decay_timer(plugin_path);
        } else {
            throw std::runtime_error("unknown test case: " + selected_case);
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
