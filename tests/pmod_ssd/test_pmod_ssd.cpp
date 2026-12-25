#include "plugin/host.hpp"
#include "plugin/loader.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/pmod_ssd_ext_v1.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <systemc>
#include <vector>

using namespace vzlab;
using namespace vzlab::sim;

namespace {
void check(bool c, const std::string& m) { if (!c) throw std::runtime_error("ASSERT FAILED: " + m); }

class SsdHarness {
public:
    explicit SsdHarness(const std::filesystem::path& so)
        : guard_(4096), cap_(false), clk_("clk", 0, 1, Pull::none, guard_, cap_),
          rst_("reset_n", 1, 1, Pull::none, guard_, cap_), mux_(guard_, cap_) {
        d_rst_ = rst_.bind(kDrv, DriveMode::push_pull, Logic::known(0));
        static constexpr std::array<uint8_t, 8> kPins{1, 2, 3, 4, 7, 8, 9, 10};
        static constexpr const char* kNames[8]{"aa", "ab", "ac", "ad", "ae", "af", "ag", "cat"};
        std::vector<plugin::Grant> grants;
        for (std::size_t i = 0; i < 8u; ++i) {
            d_pins_[i] = mux_.bind(PmodHeader::JA, kPins[i], kDrv, DriveMode::push_pull, Logic::known(0));
            grants.push_back({kNames[i], plugin_net_id(PmodHeader::JA, kPins[i]), VZLAB_READ | VZLAB_SUBSCRIBE, VZLAB_PUSH_PULL});
        }
        host_ = std::make_unique<plugin::Host>("pmod_ssd_host", mux_.make_plugin_graph(clk_, rst_), 8192u);
        pid_ = host_->add(so, "", std::move(grants));
        ext_ = static_cast<const vzlab_pmod_ssd_ext_v1*>(host_->library(pid_).api().extension(VZLAB_PMOD_SSD_EXT_V1));
        check(ext_ && ext_->struct_bytes >= sizeof(vzlab_pmod_ssd_ext_v1) && ext_->abi_major == 1u && ext_->read_state && ext_->advance_time, "ext");
        sc_core::sc_start(sc_core::SC_ZERO_TIME);
        host_->cold_start();
        step();
    }
    ~SsdHarness() { if (host_) host_->shutdown(); }
    void step(uint64_t ps = 10u) { sc_core::sc_start(static_cast<double>(ps), sc_core::SC_PS); }
    void advance_ps(uint64_t dur) {
        const uint64_t tgt = now_ps() + dur;
        while (now_ps() < tgt) {
            if (host_->drain_due()) sc_core::sc_start(sc_core::SC_ZERO_TIME);
            const uint64_t now = now_ps();
            if (now >= tgt) break;
            uint64_t s = tgt - now;
            if (const uint64_t nx = host_->next_deadline(); nx != UINT64_MAX && nx > now && nx - now < s) s = nx - now;
            sc_core::sc_start(static_cast<double>(s), sc_core::SC_PS);
            if (host_->drain_due()) sc_core::sc_start(sc_core::SC_ZERO_TIME);
        }
        while (host_->drain_due()) sc_core::sc_start(sc_core::SC_ZERO_TIME);
    }
    void release_reset() { rst_.drive(d_rst_, kDrv, Logic::known(1u)); step(); }
    void drive_ssd(uint8_t mask, uint8_t cat) {
        static constexpr std::array<uint8_t, 7> kSeg{1, 2, 3, 4, 7, 8, 9};
        for (std::size_t i = 0; i < 7u; ++i) mux_.drive(PmodHeader::JA, kSeg[i], d_pins_[i], kDrv, Logic::known((mask >> i) & 1u));
        mux_.drive(PmodHeader::JA, 10, d_pins_[7], kDrv, Logic::known(cat ? 1u : 0u));
        step(10u);
    }
    void drive_cat_raw(Logic v) { mux_.drive(PmodHeader::JA, 10, d_pins_[7], kDrv, v); step(10u); }
    vzlab_pmod_ssd_state_v1 read_state(bool adv = true) const {
        if (adv) check(ext_->advance_time(host_->instance(pid_), now_ps()) == VZLAB_OK, "advance_time");
        vzlab_pmod_ssd_state_v1 st{}; st.struct_bytes = sizeof(st);
        check(ext_->read_state(host_->instance(pid_), &st) == VZLAB_OK, "read_state");
        return st;
    }
    const vzlab_pmod_ssd_ext_v1* ext() const noexcept { return ext_; }
    plugin::Host& host() noexcept { return *host_; }
    std::size_t pid() const noexcept { return pid_; }
    static uint64_t now_ps() { return sc_core::sc_time_stamp().value(); }

private:
    static constexpr ActorId kDrv = 77u;
    ActivityGuard guard_; Capture cap_; Net clk_, rst_; PmodMux mux_;
    DriverHandle d_rst_{}; std::array<DriverHandle, 8> d_pins_{};
    std::unique_ptr<plugin::Host> host_; std::size_t pid_{0u};
    const vzlab_pmod_ssd_ext_v1* ext_{nullptr};
};

void case_static_digits(const std::filesystem::path& so) {
    {
        plugin::Library lib(so); const auto& api = lib.api();
        const auto* ext = static_cast<const vzlab_pmod_ssd_ext_v1*>(api.extension(VZLAB_PMOD_SSD_EXT_V1));
        void* bad_out = reinterpret_cast<void*>(0x1); vzlab_pmod_ssd_state_v1 st{};
        check(std::string_view(api.identity) == "vzlab.pmod.ssd/1" && !api.extension("unknown.ext") && ext &&
                  api.create(nullptr, nullptr, &bad_out) == VZLAB_E_ABI && !bad_out &&
                  ext->read_state(nullptr, &st) == VZLAB_E_ARGUMENT && ext->advance_time(nullptr, 0u) == VZLAB_E_ARGUMENT, "ABI neg");
    }
    SsdHarness h(so); h.release_reset();
    h.drive_ssd(0x3Fu, 0u); h.advance_ps(500'000'000ULL);
    const auto s0 = h.read_state();
    check((s0.flags & VZLAB_PMOD_SSD_STATE_VALID) && !(s0.flags & (VZLAB_PMOD_SSD_STATE_CAT_HIGH | VZLAB_PMOD_SSD_STATE_MUX_ACTIVE)) &&
              s0.active_cat == 0u && s0.digit_seg_mask[0] == 0x3Fu && s0.digit_seg_mask[1] == 0u && s0.seg_intensity_q16[0][6] == 0u, "d0");
    for (int i = 0; i < 6; ++i) check(s0.seg_intensity_q16[0][i] >= 65000u, "d0 lit");
    for (int i = 0; i < 7; ++i) check(s0.seg_intensity_q16[1][i] == 0u, "d1 off");

    h.drive_ssd(0x06u, 1u); h.advance_ps(500'000'000ULL);
    const auto s1 = h.read_state();
    check((s1.flags & VZLAB_PMOD_SSD_STATE_CAT_HIGH) && s1.active_cat == 1u && s1.digit_seg_mask[1] == 0x06u &&
              s1.seg_intensity_q16[1][1] >= 65000u && s1.seg_intensity_q16[1][2] >= 65000u &&
              s1.seg_intensity_q16[1][0] == 0u && s1.seg_intensity_q16[1][6] == 0u &&
              s1.seg_intensity_q16[0][0] >= 62000u && s1.seg_intensity_q16[0][0] <= 64500u, "d1 + decay");

    h.drive_cat_raw(Logic::unknown()); h.advance_ps(1'000'000'000ULL);
    const auto sx = h.read_state();
    check((sx.flags & VZLAB_PMOD_SSD_STATE_VALID) && sx.seg_intensity_q16[1][1] < s1.seg_intensity_q16[1][1] &&
              h.ext()->advance_time(h.host().instance(h.pid()), 0u) == VZLAB_E_ARGUMENT, "cat X + backwards");
    std::cout << "PASS pmod_ssd.static-digits\n";
}

void case_pov_mux(const std::filesystem::path& so) {
    SsdHarness h(so); h.release_reset();
    for (int c = 0; c < 40; ++c) { h.drive_ssd(0x77u, 0u); h.advance_ps(500'000'000ULL); h.drive_ssd(0x6Du, 1u); h.advance_ps(500'000'000ULL); }
    const auto st = h.read_state();
    check((st.flags & (VZLAB_PMOD_SSD_STATE_VALID | VZLAB_PMOD_SSD_STATE_MUX_ACTIVE)) ==
              (VZLAB_PMOD_SSD_STATE_VALID | VZLAB_PMOD_SSD_STATE_MUX_ACTIVE) &&
              st.digit_seg_mask[0] == 0x77u && st.digit_seg_mask[1] == 0x6Du && st.cat_toggle_count >= 78u &&
              st.mux_period_ps >= 999'000'000ULL && st.mux_period_ps <= 1'001'000'000ULL && st.frame_seq > 0u, "pov meta");
    for (int i = 0; i < 7; ++i) {
        check(((0x77u >> i) & 1u) ? (st.seg_intensity_q16[0][i] >= 60000u) : (st.seg_intensity_q16[0][i] == 0u), "d0 pov");
        check(((0x6Du >> i) & 1u) ? (st.seg_intensity_q16[1][i] >= 60000u) : (st.seg_intensity_q16[1][i] == 0u), "d1 pov");
    }
    std::cout << "PASS pmod_ssd.pov-mux\n";
}

void case_pov_decay_timer(const std::filesystem::path& so) {
    SsdHarness h(so); h.release_reset();
    h.drive_ssd(0x7Fu, 0u); h.advance_ps(2'000'000'000ULL);
    check(h.host().timer_count() == 1u && h.read_state(false).seg_intensity_q16[0][0] >= 65000u, "charged");
    h.drive_ssd(0x00u, 0u); h.advance_ps(16'000'000'000ULL);
    const auto mid = h.read_state(false);
    check(mid.seg_intensity_q16[0][0] > 18000u && mid.seg_intensity_q16[0][0] < 32000u && h.host().timer_count() == 1u, "16ms decay");
    h.advance_ps(220'000'000'000ULL);
    const auto off = h.read_state(false);
    for (int d = 0; d < 2; ++d) {
        check(off.digit_seg_mask[d] == 0u, "mask 0");
        for (int s = 0; s < 7; ++s) check(off.seg_intensity_q16[d][s] == 0u, "seg 0");
    }
    check(h.host().timer_count() == 0u, "timer disarmed");
    std::cout << "PASS pmod_ssd.pov-decay-timer\n";
}
} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        std::filesystem::path so; std::string c;
        for (int i = 1; i < argc; ++i) {
            const std::string_view a = argv[i];
            if (a == "--plugin" && i + 1 < argc) so = argv[++i];
            else if (a == "--case" && i + 1 < argc) c = argv[++i];
            else throw std::runtime_error("usage: vzlab-pmod-ssd-tests --plugin <so> --case <static-digits|pov-mux|pov-decay-timer>");
        }
        check(!so.empty() && !c.empty(), "--plugin and --case required");
        if (c == "static-digits") case_static_digits(so);
        else if (c == "pov-mux") case_pov_mux(so);
        else if (c == "pov-decay-timer") case_pov_decay_timer(so);
        else throw std::runtime_error("unknown test case: " + c);
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
