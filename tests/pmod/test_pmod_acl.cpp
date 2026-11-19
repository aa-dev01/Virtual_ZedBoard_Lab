#include "plugin/host.hpp"
#include "plugin/loader.hpp"
#include "sim/pmod_mux.hpp"
#include "vzlab/pmod_acl_ext_v1.h"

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

int16_t decode_le16(uint8_t lo, uint8_t hi) {
    const uint16_t u = static_cast<uint16_t>(lo) | (static_cast<uint16_t>(hi) << 8u);
    int16_t s = 0;
    std::memcpy(&s, &u, sizeof(s));
    return s;
}

class AclHarness {
public:
    enum class BusMode { spi, i2c };

    AclHarness(const std::filesystem::path& plugin_path,
               BusMode bus_mode,
               std::string config = "")
        : bus_mode_(bus_mode),
          guard_(4096),
          capture_(false),
          clk_("clk", 0, 1, Pull::none, guard_, capture_),
          reset_n_("reset_n", 1, 1, Pull::none, guard_, capture_),
          mux_(guard_, capture_, make_pulls(bus_mode)) {
        d_reset_ = reset_n_.bind(kDriver_, DriveMode::push_pull, Logic::known(0));
        d_cs_ = mux_.bind(PmodHeader::JB, 1, kDriver_, DriveMode::push_pull, Logic::known(1));

        if (bus_mode == BusMode::spi) {
            d_sda_sdi_ = mux_.bind(PmodHeader::JB, 3, kDriver_, DriveMode::push_pull, Logic::known(0));
            d_scl_sclk_ = mux_.bind(PmodHeader::JB, 4, kDriver_, DriveMode::push_pull, Logic::known(1));
        } else {
            /* Start SDO released during cold_start so Host's initial push-pull 0 causes zero contention */
            d_sdo_ = mux_.bind(PmodHeader::JB, 2, kDriver_, DriveMode::push_pull, Logic::released());
            d_sda_sdi_ = mux_.bind(PmodHeader::JB, 3, kDriver_, DriveMode::open_drain, Logic::released());
            d_scl_sclk_ = mux_.bind(PmodHeader::JB, 4, kDriver_, DriveMode::open_drain, Logic::released());
        }

        host_ = std::make_unique<plugin::Host>(
            "pmod_acl_host", mux_.make_plugin_graph(clk_, reset_n_), 4096u);

        constexpr uint32_t kSub = VZLAB_READ | VZLAB_SUBSCRIBE;
        constexpr uint32_t kSubDrive = VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE;
        std::vector<plugin::Grant> grants = {
            {"reset", NetId::reset_n, kSub, VZLAB_PUSH_PULL},
            {"cs", plugin_net_id(PmodHeader::JB, 1), kSub, VZLAB_PUSH_PULL},
            {"sdo", plugin_net_id(PmodHeader::JB, 2), kSubDrive, VZLAB_PUSH_PULL},
            {"sda_sdi", plugin_net_id(PmodHeader::JB, 3), kSubDrive, VZLAB_OPEN_DRAIN},
            {"scl_sclk", plugin_net_id(PmodHeader::JB, 4), kSub, VZLAB_PUSH_PULL},
            {"int1", plugin_net_id(PmodHeader::JB, 7), VZLAB_DRIVE, VZLAB_PUSH_PULL},
            {"int2", plugin_net_id(PmodHeader::JB, 8), VZLAB_DRIVE, VZLAB_PUSH_PULL},
        };
        plugin_id_ = host_->add(plugin_path, std::move(config), std::move(grants));

        sc_core::sc_start(sc_core::SC_ZERO_TIME);
        host_->cold_start();
        step();
    }

    ~AclHarness() {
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

    void set_i2c_sdo_level(bool high) {
        check(bus_mode_ == BusMode::i2c, "set_i2c_sdo_level requires I2C harness");
        mux_.drive(PmodHeader::JB, 2, d_sdo_, kDriver_, Logic::known(high ? 1u : 0u));
        step();
    }

    /* SPI Mode 3 (CPOL=1, CPHA=1): idle SCLK=1, drive MOSI on falling, sample MISO on rising */
    std::vector<uint8_t> spi_transfer(std::span<const uint8_t> tx) {
        check(bus_mode_ == BusMode::spi, "spi_transfer requires SPI harness");
        std::vector<uint8_t> rx;
        rx.reserve(tx.size());

        mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(0u));
        step();

        for (uint8_t out_byte : tx) {
            uint8_t in_byte = 0u;
            for (int bit = 7; bit >= 0; --bit) {
                const uint64_t mosi_bit = (out_byte >> bit) & 1u;
                mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(0u));
                mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::known(mosi_bit));
                step();
                mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
                step();
                const Logic miso = mux_.read(PmodHeader::JB, 2);
                check(miso.x == 0u && miso.z == 0u, "SPI MISO must be known 0/1 on rising SCLK");
                in_byte = static_cast<uint8_t>((in_byte << 1u) | (miso.bits & 1u));
            }
            rx.push_back(in_byte);
        }

        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(1u));
        step();
        return rx;
    }

    void spi_write_reg(uint8_t addr, uint8_t value) {
        const std::array<uint8_t, 2> cmd{static_cast<uint8_t>(addr & 0x3Fu), value};
        (void)spi_transfer(cmd);
    }

    uint8_t spi_read_reg(uint8_t addr) {
        const std::array<uint8_t, 2> cmd{static_cast<uint8_t>(0x80u | (addr & 0x3Fu)), 0x00u};
        const auto rx = spi_transfer(cmd);
        return rx[1];
    }

    void spi_partial_read_reg(uint8_t addr, unsigned data_bits) {
        check(bus_mode_ == BusMode::spi, "spi_partial_read_reg requires SPI harness");
        check(data_bits < 8u, "spi_partial_read_reg expects < 8 data bits");
        const uint8_t cmd = static_cast<uint8_t>(0x80u | (addr & 0x3Fu));

        mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(0u));
        step();

        for (int bit = 7; bit >= 0; --bit) {
            const uint64_t mosi_bit = (cmd >> bit) & 1u;
            mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(0u));
            mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::known(mosi_bit));
            step();
            mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
            step();
        }
        for (unsigned bit = 0u; bit < data_bits; ++bit) {
            mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(0u));
            mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::known(0u));
            step();
            mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
            step();
        }

        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(1u));
        step();
    }

    std::vector<uint8_t> spi_read_burst(uint8_t start_addr, std::size_t count) {
        std::vector<uint8_t> tx(1u + count, 0x00u);
        tx[0] = static_cast<uint8_t>(0xC0u | (start_addr & 0x3Fu));
        const auto rx = spi_transfer(tx);
        return std::vector<uint8_t>(rx.begin() + 1, rx.end());
    }

    template <typename Fn>
    std::vector<uint8_t> spi_read_burst_with_hook(
        uint8_t start_addr, std::size_t count, std::size_t hook_after_data_bytes, Fn&& hook) {
        check(bus_mode_ == BusMode::spi, "spi_read_burst_with_hook requires SPI harness");
        std::vector<uint8_t> tx(1u + count, 0x00u);
        tx[0] = static_cast<uint8_t>(0xC0u | (start_addr & 0x3Fu));
        std::vector<uint8_t> rx;
        rx.reserve(count);

        mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(0u));
        step();

        for (std::size_t idx = 0; idx < tx.size(); ++idx) {
            uint8_t in_byte = 0u;
            for (int bit = 7; bit >= 0; --bit) {
                const uint64_t mosi_bit = (tx[idx] >> bit) & 1u;
                mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(0u));
                mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::known(mosi_bit));
                step();
                mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(1u));
                step();
                const Logic miso = mux_.read(PmodHeader::JB, 2);
                check(miso.x == 0u && miso.z == 0u, "SPI MISO must be known 0/1 on rising SCLK");
                in_byte = static_cast<uint8_t>((in_byte << 1u) | (miso.bits & 1u));
            }
            if (idx >= 1u) {
                rx.push_back(in_byte);
                if (idx == hook_after_data_bytes) {
                    hook();
                }
            }
        }

        mux_.drive(PmodHeader::JB, 1, d_cs_, kDriver_, Logic::known(1u));
        step();
        return rx;
    }

    /* I2C 7-bit Open-Drain helpers */
    void i2c_sda_low() { mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::known(0u)); step(); }
    void i2c_sda_rel() { mux_.drive(PmodHeader::JB, 3, d_sda_sdi_, kDriver_, Logic::released()); step(); }
    void i2c_scl_low() { mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::known(0u)); step(); }
    void i2c_scl_rel() { mux_.drive(PmodHeader::JB, 4, d_scl_sclk_, kDriver_, Logic::released()); step(); }

    void i2c_start() {
        i2c_sda_rel();
        i2c_scl_rel();
        i2c_sda_low();
        i2c_scl_low();
    }

    void i2c_stop() {
        i2c_sda_low();
        i2c_scl_rel();
        i2c_sda_rel();
    }

    bool i2c_write_byte(uint8_t byte) {
        for (int bit = 7; bit >= 0; --bit) {
            if (((byte >> bit) & 1u) != 0u) {
                i2c_sda_rel();
            } else {
                i2c_sda_low();
            }
            i2c_scl_rel();
            i2c_scl_low();
        }
        /* 9th clock: release SDA and sample slave ACK (0 = ACK, 1 = NACK) */
        i2c_sda_rel();
        i2c_scl_rel();
        const Logic ack_bit = mux_.read(PmodHeader::JB, 3);
        check(ack_bit.x == 0u && ack_bit.z == 0u, "I2C ACK bit must be known");
        const bool acked = (ack_bit.bits & 1u) == 0u;
        i2c_scl_low();
        return acked;
    }

    uint8_t i2c_read_byte(bool send_ack) {
        i2c_sda_rel();
        uint8_t val = 0u;
        for (int bit = 7; bit >= 0; --bit) {
            i2c_scl_rel();
            const Logic sda = mux_.read(PmodHeader::JB, 3);
            check(sda.x == 0u && sda.z == 0u, "I2C read bit must be known");
            val = static_cast<uint8_t>((val << 1u) | (sda.bits & 1u));
            i2c_scl_low();
        }
        if (send_ack) {
            i2c_sda_low();
        } else {
            i2c_sda_rel();
        }
        i2c_scl_rel();
        i2c_scl_low();
        i2c_sda_rel();
        return val;
    }

    bool i2c_probe(uint8_t addr7) {
        i2c_start();
        const bool ack = i2c_write_byte(static_cast<uint8_t>((addr7 << 1u) | 0u));
        i2c_stop();
        return ack;
    }

    bool i2c_write_reg(uint8_t addr7, uint8_t reg, uint8_t val) {
        i2c_start();
        if (!i2c_write_byte(static_cast<uint8_t>((addr7 << 1u) | 0u))) {
            i2c_stop();
            return false;
        }
        if (!i2c_write_byte(reg)) {
            i2c_stop();
            return false;
        }
        const bool ok = i2c_write_byte(val);
        i2c_stop();
        return ok;
    }

    bool i2c_read_regs(uint8_t addr7, uint8_t reg, std::vector<uint8_t>& out, std::size_t count) {
        out.clear();
        i2c_start();
        if (!i2c_write_byte(static_cast<uint8_t>((addr7 << 1u) | 0u))) {
            i2c_stop();
            return false;
        }
        if (!i2c_write_byte(reg)) {
            i2c_stop();
            return false;
        }
        i2c_start(); /* Repeated START */
        if (!i2c_write_byte(static_cast<uint8_t>((addr7 << 1u) | 1u))) {
            i2c_stop();
            return false;
        }
        out.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            out.push_back(i2c_read_byte(i + 1u < count));
        }
        i2c_stop();
        return true;
    }

    const vzlab_pmod_acl_ext_v1* ext() const {
        const auto* e = static_cast<const vzlab_pmod_acl_ext_v1*>(
            host_->library(plugin_id_).extension(VZLAB_PMOD_ACL_EXT_V1));
        check(e != nullptr, "ACL kinematics extension must be present");
        check(e->struct_bytes >= sizeof(vzlab_pmod_acl_ext_v1), "ACL ext struct_bytes valid");
        check(e->abi_major == 1u, "ACL ext abi_major == 1");
        check(e->set_kinematics != nullptr && e->step_sample != nullptr && e->read_state != nullptr,
              "ACL ext callbacks non-null");
        return e;
    }

    void set_kinematics(const vzlab_pmod_acl_kinematics_v1& kin) {
        auto copy = kin;
        copy.struct_bytes = sizeof(copy);
        check(ext()->set_kinematics(host_->instance(plugin_id_), &copy) == VZLAB_OK,
              "set_kinematics returned VZLAB_OK");
    }

    void step_sample(double dt_s = 0.01) {
        check(ext()->step_sample(host_->instance(plugin_id_), dt_s) == VZLAB_OK,
              "step_sample returned VZLAB_OK");
    }

    vzlab_pmod_acl_state_v1 read_state() const {
        vzlab_pmod_acl_state_v1 st{};
        st.struct_bytes = sizeof(st);
        check(ext()->read_state(host_->instance(plugin_id_), &st) == VZLAB_OK,
              "read_state returned VZLAB_OK");
        return st;
    }

    Logic read_pin(uint8_t jb_pin) const { return mux_.read(PmodHeader::JB, jb_pin); }
    uint64_t contention(uint8_t jb_pin) const { return mux_.net(PmodHeader::JB, jb_pin).contention(); }

private:
    static std::array<Pull, kPinCount> make_pulls(BusMode mode) {
        std::array<Pull, kPinCount> pulls{};
        pulls.fill(Pull::none);
        if (mode == BusMode::i2c) {
            pulls[pin_index(PmodHeader::JB, 3)] = Pull::up;
            pulls[pin_index(PmodHeader::JB, 4)] = Pull::up;
        }
        return pulls;
    }

    static constexpr ActorId kDriver_ = 77u;
    BusMode bus_mode_;
    ActivityGuard guard_;
    Capture capture_;
    Net clk_;
    Net reset_n_;
    PmodMux mux_;
    std::unique_ptr<plugin::Host> host_;
    size_t plugin_id_{0};

    DriverHandle d_reset_{0};
    DriverHandle d_cs_{0};
    DriverHandle d_sdo_{0};
    DriverHandle d_sda_sdi_{0};
    DriverHandle d_scl_sclk_{0};
};

/* Stub host callbacks for standalone ABI isolation verification */
struct StubHostCtx {
    uint64_t next_handle{1u};
    uint32_t drive_calls{0u};
    uint32_t read_calls{0u};
    uint32_t timer_calls{0u};
};

vzlab_status stub_resolve(void* ctx, const char*, uint32_t, uint32_t, vzlab_pin* out) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    *out = (1ULL << 32) | c->next_handle++;
    return VZLAB_OK;
}
vzlab_status stub_bind(void* ctx, const char*, uint32_t, uint32_t, vzlab_driver* out) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    *out = (2ULL << 32) | c->next_handle++;
    return VZLAB_OK;
}
vzlab_status stub_read(void* ctx, vzlab_pin, vzlab_logic64* out) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    c->read_calls++;
    *out = {1u, 0u, 0u, 1u, 0u};
    return VZLAB_OK;
}
vzlab_status stub_drive(void* ctx, vzlab_driver, const vzlab_logic64*) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    c->drive_calls++;
    return VZLAB_OK;
}
vzlab_status stub_timer_set(void* ctx, uint64_t, uint64_t) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    c->timer_calls++;
    return VZLAB_OK;
}
vzlab_status stub_timer_cancel(void* ctx, uint64_t) {
    auto* c = static_cast<StubHostCtx*>(ctx);
    c->timer_calls++;
    return VZLAB_OK;
}
vzlab_status stub_publish(void*, const vzlab_message*) { return VZLAB_OK; }

void verify_abi_isolation(const std::filesystem::path& plugin_path) {
    plugin::Library lib(plugin_path);
    const auto& api = lib.api();

    check(std::string(api.identity) == "vzlab.pmod.acl/1",
          "plugin identity == vzlab.pmod.acl/1");
    check(lib.extension("unknown") == nullptr, "unknown extension returns nullptr");
    check(lib.extension(nullptr) == nullptr, "null extension name returns nullptr");

    const auto* ext = static_cast<const vzlab_pmod_acl_ext_v1*>(
        lib.extension(VZLAB_PMOD_ACL_EXT_V1));
    check(ext != nullptr, "ACL extension discovered");
    check(ext->struct_bytes == sizeof(vzlab_pmod_acl_ext_v1), "ext struct_bytes matches");
    check(ext->abi_major == 1u, "ext abi_major == 1");
    check(ext->set_kinematics != nullptr && ext->step_sample != nullptr && ext->read_state != nullptr,
          "ext function pointers non-null");

    StubHostCtx ctx{};
    vzlab_host_v1 good_host{
        VZLAB_HEADER(vzlab_host_v1),
        &ctx,
        stub_resolve,
        stub_bind,
        stub_read,
        stub_drive,
        stub_timer_set,
        stub_timer_cancel,
        stub_publish,
        nullptr
    };
    vzlab_instance_v1 good_desc{VZLAB_HEADER(vzlab_instance_v1), 1u, ""};

    void* inst = reinterpret_cast<void*>(0x1234);
    check(api.create(nullptr, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
          "create rejects null host");
    inst = reinterpret_cast<void*>(0x1234);
    check(api.create(&good_host, nullptr, &inst) == VZLAB_E_ABI && inst == nullptr,
          "create rejects null descriptor");
    check(api.create(&good_host, &good_desc, nullptr) == VZLAB_E_ABI,
          "create rejects null out");

    {
        vzlab_host_v1 bad = good_host;
        bad.header.abi_major = 2u;
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&bad, &good_desc, &inst) == VZLAB_E_ABI && inst == nullptr,
              "create rejects bad host abi_major");
    }
    {
        vzlab_instance_v1 bad = good_desc;
        bad.configuration = "i2c_addr=0x44";
        inst = reinterpret_cast<void*>(0x1234);
        check(api.create(&good_host, &bad, &inst) == VZLAB_E_ARGUMENT && inst == nullptr,
              "create rejects invalid i2c_addr config");
    }

    check(api.create(&good_host, &good_desc, &inst) == VZLAB_OK && inst != nullptr,
          "create succeeds with valid ABI tables");
    check(api.connect(inst) == VZLAB_OK, "connect succeeds with stub host");

    /* Verify set_kinematics / step_sample / read_state NEVER call host callbacks */
    ctx.drive_calls = 0u;
    ctx.read_calls = 0u;
    ctx.timer_calls = 0u;
    {
        vzlab_pmod_acl_kinematics_v1 bad_k{};
        bad_k.struct_bytes = 4u;
        check(ext->set_kinematics(inst, &bad_k) == VZLAB_E_ABI,
              "set_kinematics rejects truncated struct_bytes");
        check(ext->set_kinematics(inst, nullptr) == VZLAB_E_ARGUMENT,
              "set_kinematics rejects null in");

        vzlab_pmod_acl_kinematics_v1 k{};
        k.struct_bytes = sizeof(k);
        k.az_g = 1.0;
        check(ext->set_kinematics(inst, &k) == VZLAB_OK, "set_kinematics OK");
        {
            vzlab_pmod_acl_kinematics_v1 nonfinite_k = k;
            nonfinite_k.ax_g = std::numeric_limits<double>::quiet_NaN();
            check(ext->set_kinematics(inst, &nonfinite_k) == VZLAB_E_ARGUMENT,
                  "set_kinematics rejects NaN");
            nonfinite_k = k;
            nonfinite_k.vib_freq_hz = std::numeric_limits<double>::infinity();
            check(ext->set_kinematics(inst, &nonfinite_k) == VZLAB_E_ARGUMENT,
                  "set_kinematics rejects Inf");
        }
        check(ext->step_sample(inst, 0.01) == VZLAB_OK, "step_sample OK");
        check(ext->step_sample(inst, -1.0) == VZLAB_E_ARGUMENT, "step_sample rejects negative dt");
        check(ext->step_sample(inst, std::numeric_limits<double>::quiet_NaN()) == VZLAB_E_ARGUMENT,
              "step_sample rejects NaN dt");
        check(ext->step_sample(inst, std::numeric_limits<double>::infinity()) == VZLAB_E_ARGUMENT,
              "step_sample rejects Inf dt");

        vzlab_pmod_acl_state_v1 st{};
        st.struct_bytes = 4u;
        check(ext->read_state(inst, &st) == VZLAB_E_ABI,
              "read_state rejects truncated struct_bytes");
        st.struct_bytes = sizeof(st);
        check(ext->read_state(inst, &st) == VZLAB_OK && st.devid == 0xE5u,
              "read_state succeeds");
    }
    check(ctx.drive_calls == 0u && ctx.read_calls == 0u && ctx.timer_calls == 0u,
          "extension functions never invoke host callbacks");

    /* dispatch ABI checks */
    check(api.dispatch(inst, nullptr) == VZLAB_E_ABI, "dispatch rejects null batch");
    alignas(8) vzlab_event bad_ev{};
    bad_ev.kind = VZLAB_EVENT_PIN;
    bad_ev.target = 0xDEADBEEFULL;
    vzlab_batch_v1 batch{VZLAB_HEADER(vzlab_batch_v1), &bad_ev, 1u, sizeof(vzlab_event)};
    check(api.dispatch(inst, &batch) == VZLAB_E_ARGUMENT, "dispatch rejects unknown pin target");

    bad_ev.kind = VZLAB_EVENT_TIMER;
    bad_ev.cookie = 99u;
    check(api.dispatch(inst, &batch) == VZLAB_E_ARGUMENT, "dispatch rejects unknown timer cookie");

    vzlab_batch_v1 bad_stride = batch;
    bad_stride.stride = sizeof(vzlab_event) + 4u;
    check(api.dispatch(inst, &bad_stride) == VZLAB_E_ABI, "dispatch rejects non-8-byte stride");

    api.destroy(inst);
}

void test_acl_spi_mode3_devid(const std::filesystem::path& plugin_path) {
    AclHarness h(plugin_path, AclHarness::BusMode::spi);
    h.release_reset();

    /* SDO must be released to Z when CS# == 1 */
    check(h.read_pin(2).z == 1u, "SDO released to Z while CS# == 1");

    /* Verify DEVID == 0xE5 and reset register defaults */
    check(h.spi_read_reg(0x00u) == 0xE5u, "SPI Mode 3 DEVID == 0xE5");
    check(h.spi_read_reg(0x2Cu) == 0x0Au, "default BW_RATE == 0x0A");
    check(h.spi_read_reg(0x2Du) == 0x00u, "default POWER_CTL == 0x00");

    /* RO DEVID ignores writes */
    h.spi_write_reg(0x00u, 0x5Au);
    check(h.spi_read_reg(0x00u) == 0xE5u, "DEVID remains 0xE5 after write");

    /* Single-byte R/W of BW_RATE, DATA_FORMAT, POWER_CTL */
    h.spi_write_reg(0x2Cu, 0x0Fu);
    h.spi_write_reg(0x31u, 0x08u);
    h.spi_write_reg(0x2Du, 0x08u);
    check(h.spi_read_reg(0x2Cu) == 0x0Fu, "BW_RATE readback == 0x0F");
    check(h.spi_read_reg(0x31u) == 0x08u, "DATA_FORMAT readback == 0x08");
    check(h.spi_read_reg(0x2Du) == 0x08u, "POWER_CTL readback == 0x08");

    /* Multi-byte burst read of DATAX0..DATAZ1 with default static gravity (0, 0, +1g) */
    h.step_sample(0.01);
    const auto burst = h.spi_read_burst(0x32u, 6u);
    check(burst.size() == 6u, "6-byte DATAX0..DATAZ1 burst");
    const int16_t rx = decode_le16(burst[0], burst[1]);
    const int16_t ry = decode_le16(burst[2], burst[3]);
    const int16_t rz = decode_le16(burst[4], burst[5]);
    check(rx == 0 && ry == 0 && rz == 256, "SPI burst reads (0, 0, +256) for default +1g");

    /* SDO released again after CS# returns high */
    check(h.read_pin(2).z == 1u, "SDO released to Z after SPI frame");

    for (uint8_t pin : {uint8_t{1}, uint8_t{2}, uint8_t{3}, uint8_t{4}, uint8_t{7}, uint8_t{8}}) {
        check(h.contention(pin) == 0u, "zero contention on JB pin " + std::to_string(pin));
    }

    verify_abi_isolation(plugin_path);
}

void test_acl_i2c_access(const std::filesystem::path& plugin_path) {
    AclHarness h(plugin_path, AclHarness::BusMode::i2c);
    h.release_reset();

    /* Default SDO = 0 -> I2C address 0x53 */
    h.set_i2c_sdo_level(false);
    check(h.i2c_probe(0x53u), "I2C 0x53 ACKs when SDO=0");
    check(!h.i2c_probe(0x1Du), "I2C 0x1D NACKs when SDO=0");

    std::vector<uint8_t> buf;
    check(h.i2c_read_regs(0x53u, 0x00u, buf, 1u) && buf.size() == 1u && buf[0] == 0xE5u,
          "I2C 0x53 DEVID == 0xE5");

    /* Register write + readback over I2C */
    check(h.i2c_write_reg(0x53u, 0x31u, 0x08u), "I2C write DATA_FORMAT=0x08");
    check(h.i2c_read_regs(0x53u, 0x31u, buf, 1u) && buf[0] == 0x08u,
          "I2C readback DATA_FORMAT==0x08");

    /* Sequential 6-byte DATAX0..DATAZ1 read at 0x53 */
    vzlab_pmod_acl_kinematics_v1 kin{};
    kin.ax_g = 0.5;
    kin.ay_g = -0.25;
    kin.az_g = 1.0;
    h.set_kinematics(kin);
    h.step_sample(0.01);

    check(h.i2c_read_regs(0x53u, 0x32u, buf, 6u) && buf.size() == 6u,
          "I2C 0x53 sequential 6-byte read");
    check(decode_le16(buf[0], buf[1]) == 128 &&
          decode_le16(buf[2], buf[3]) == -64 &&
          decode_le16(buf[4], buf[5]) == 256,
          "I2C 0x53 DATAX0..DATAZ1 == (128, -64, 256)");

    /* Switch SDO = 1 -> ALT ADDRESS 0x1D */
    h.set_i2c_sdo_level(true);
    check(h.i2c_probe(0x1Du), "I2C 0x1D ACKs when SDO=1");
    check(!h.i2c_probe(0x53u), "I2C 0x53 NACKs when SDO=1");

    check(h.i2c_read_regs(0x1Du, 0x00u, buf, 1u) && buf[0] == 0xE5u,
          "I2C 0x1D DEVID == 0xE5");
    check(h.i2c_write_reg(0x1Du, 0x2Cu, 0x0Cu), "I2C 0x1D write BW_RATE=0x0C");
    check(h.i2c_read_regs(0x1Du, 0x2Cu, buf, 1u) && buf[0] == 0x0Cu,
          "I2C 0x1D readback BW_RATE==0x0C");

    kin.ax_g = -0.5;
    kin.ay_g = 0.75;
    kin.az_g = 0.5;
    h.set_kinematics(kin);
    h.step_sample(0.01);

    check(h.i2c_read_regs(0x1Du, 0x32u, buf, 6u) && buf.size() == 6u,
          "I2C 0x1D sequential 6-byte read");
    check(decode_le16(buf[0], buf[1]) == -128 &&
          decode_le16(buf[2], buf[3]) == 192 &&
          decode_le16(buf[4], buf[5]) == 128,
          "I2C 0x1D DATAX0..DATAZ1 == (-128, 192, 128)");

    /* Short 1-byte I2C DATAX0 reads advance FIFO entries on NACK/STOP */
    check(h.i2c_write_reg(0x1Du, 0x38u, 0x50u), "I2C enable FIFO mode");
    kin.ax_g = 11.0 / 256.0;
    kin.ay_g = 0.0;
    kin.az_g = 1.0;
    h.set_kinematics(kin);
    h.step_sample(0.01);
    kin.ax_g = 22.0 / 256.0;
    h.set_kinematics(kin);
    h.step_sample(0.01);
    check(h.i2c_read_regs(0x1Du, 0x32u, buf, 1u) && buf[0] == 11u, "I2C short DATAX0 #1 == 11");
    check(h.i2c_read_regs(0x1Du, 0x39u, buf, 1u) && (buf[0] & 0x3Fu) == 1u, "I2C short read #1 pops FIFO");
    check(h.i2c_read_regs(0x1Du, 0x32u, buf, 1u) && buf[0] == 22u, "I2C short DATAX0 #2 == 22");
    check(h.i2c_read_regs(0x1Du, 0x39u, buf, 1u) && (buf[0] & 0x3Fu) == 0u, "I2C short read #2 pops FIFO");

    for (uint8_t pin : {uint8_t{1}, uint8_t{2}, uint8_t{3}, uint8_t{4}}) {
        check(h.contention(pin) == 0u, "zero I2C contention on JB pin " + std::to_string(pin));
    }
}

void test_acl_kinematics_scale(const std::filesystem::path& plugin_path) {
    AclHarness h(plugin_path, AclHarness::BusMode::spi);
    h.release_reset();

    auto read_xyz = [&]() -> std::array<int16_t, 3> {
        const auto b = h.spi_read_burst(0x32u, 6u);
        return {decode_le16(b[0], b[1]), decode_le16(b[2], b[3]), decode_le16(b[4], b[5])};
    };

    /* 1. FULL_RES ±2g: static gravity (0, 0, +1g) -> (0, 0, +256) */
    h.spi_write_reg(0x31u, 0x08u);
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        const auto st = h.read_state();
        check(xyz[0] == 0 && xyz[1] == 0 && xyz[2] == 256,
              "FULL_RES ±2g static gravity -> Z == +256");
        check(st.raw_z == 256, "state raw_z == 256");
    }

    /* 2. Tilted (+1g, 0, 0) and (-1g, 0, 0) */
    vzlab_pmod_acl_kinematics_v1 kin{};
    kin.ax_g = 1.0;
    kin.ay_g = 0.0;
    kin.az_g = 0.0;
    h.set_kinematics(kin);
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == 256 && xyz[1] == 0 && xyz[2] == 0,
              "tilted (+1g, 0, 0) -> (+256, 0, 0)");
    }

    kin.ax_g = -1.0;
    h.set_kinematics(kin);
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == -256 && xyz[1] == 0 && xyz[2] == 0,
              "tilted (-1g, 0, 0) -> (-256, 0, 0)");
    }

    /* 3. 10-bit mode ±4g (1g == 128) and ±16g (1g == 32) */
    kin.ax_g = 0.0;
    kin.ay_g = 0.0;
    kin.az_g = 1.0;
    h.set_kinematics(kin);

    h.spi_write_reg(0x31u, 0x01u); /* FULL_RES=0, Range=±4g */
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == 0 && xyz[1] == 0 && xyz[2] == 128,
              "10-bit ±4g: 1g == 128");
    }

    h.spi_write_reg(0x31u, 0x03u); /* FULL_RES=0, Range=±16g */
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == 0 && xyz[1] == 0 && xyz[2] == 32,
              "10-bit ±16g: 1g == 32");
    }

    /* 4. OFSX/Y/Z offset calibration (15.6 mg/LSB = 4 LSB at 256 LSB/g) */
    h.spi_write_reg(0x31u, 0x08u); /* FULL_RES ±2g */
    h.spi_write_reg(0x1Eu, static_cast<uint8_t>(int8_t{5}));   /* +20 LSB */
    h.spi_write_reg(0x1Fu, static_cast<uint8_t>(int8_t{-4}));  /* -16 LSB */
    h.spi_write_reg(0x20u, static_cast<uint8_t>(int8_t{10}));  /* +40 LSB */
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == 20 && xyz[1] == -16 && xyz[2] == 296,
              "FULL_RES OFSX/Y/Z calibration -> (20, -16, 296)");
    }

    /* Proportional offset scaling in 10-bit ±4g mode (128 LSB/g -> 2 LSB per ofs count) */
    h.spi_write_reg(0x31u, 0x01u);
    h.step_sample(0.01);
    {
        const auto xyz = read_xyz();
        check(xyz[0] == 10 && xyz[1] == -8 && xyz[2] == 148,
              "10-bit ±4g proportional OFSX/Y/Z calibration -> (10, -8, 148)");
    }
}

void test_acl_tap_freefall_irq(const std::filesystem::path& plugin_path) {
    AclHarness h(plugin_path, AclHarness::BusMode::spi);
    h.release_reset();

    /* Configure tap + free-fall detectors and 3200 Hz periodic sampling */
    h.spi_write_reg(0x31u, 0x08u); /* DATA_FORMAT: FULL_RES, active-high INT */
    h.spi_write_reg(0x1Du, 0x30u); /* THRESH_TAP: 48 * 62.5 mg = 3.0 g */
    h.spi_write_reg(0x21u, 0x10u); /* DUR: 16 * 625 us = 10 ms */
    h.spi_write_reg(0x2Au, 0x01u); /* TAP_AXES: Z enabled */
    h.spi_write_reg(0x28u, 0x06u); /* THRESH_FF: 6 * 62.5 mg = 0.375 g */
    h.spi_write_reg(0x29u, 0x02u); /* TIME_FF: 2 * 5 ms = 10 ms */
    h.spi_write_reg(0x2Fu, 0x04u); /* INT_MAP: FREE_FALL -> INT2, SINGLE_TAP -> INT1 */
    h.spi_write_reg(0x2Eu, 0x44u); /* INT_ENABLE: SINGLE_TAP | FREE_FALL */
    h.spi_write_reg(0x2Cu, 0x0Fu); /* BW_RATE: 3200 Hz (312.5 us period) */
    h.spi_write_reg(0x2Du, 0x08u); /* POWER_CTL: Measure = 1 */

    /* Static 1g baseline: timer runs, no tap or free-fall IRQ asserted */
    h.advance_ps(2000000000ULL); /* 2 ms (~6 samples) */
    {
        const auto st = h.read_state();
        check(st.sample_count >= 5u, "timer-driven sampling produced >= 5 samples in 2 ms");
        check(h.read_pin(7).bits == 0u && h.read_pin(7).x == 0u && h.read_pin(7).z == 0u,
              "JB7 (INT1) initially low");
        check(h.read_pin(8).bits == 0u && h.read_pin(8).x == 0u && h.read_pin(8).z == 0u,
              "JB8 (INT2) initially low");
    }

    /* Inject short Z-axis shock pulse (+4.0 g for 3 samples = 937.5 us < 10 ms DUR) */
    vzlab_pmod_acl_kinematics_v1 kin{};
    kin.az_g = 1.0;
    kin.shock_az_g = 4.0;
    kin.shock_samples = 3u;
    h.set_kinematics(kin);
    h.advance_ps(3000000000ULL); /* 3 ms (~9 samples) */

    {
        const auto st = h.read_state();
        check((st.int_source & 0x40u) != 0u, "SINGLE_TAP latched in INT_SOURCE");
        check((st.act_tap_status & 0x01u) != 0u, "ACT_TAP_STATUS records Z-axis tap");
        check(h.read_pin(7).bits == 1u && h.read_pin(7).x == 0u && h.read_pin(7).z == 0u,
              "JB7 (INT1) driven high by SINGLE_TAP");
        check(h.read_pin(8).bits == 0u, "JB8 (INT2) still low before FREE_FALL");
    }

    /* Switch to FREE_FALL kinematic mode and advance 15 ms (> 10 ms TIME_FF) */
    kin = {};
    kin.flags = VZLAB_ACL_KIN_FREE_FALL;
    kin.az_g = 1.0;
    h.set_kinematics(kin);
    h.advance_ps(15000000000ULL); /* 15 ms (~48 samples) */

    {
        const auto st = h.read_state();
        check((st.int_source & 0x04u) != 0u, "FREE_FALL latched in INT_SOURCE");
        check(h.read_pin(7).bits == 1u, "JB7 (INT1) remains high");
        check(h.read_pin(8).bits == 1u && h.read_pin(8).x == 0u && h.read_pin(8).z == 0u,
              "JB8 (INT2) driven high by FREE_FALL");
    }

    /* Return to static 1g and read INT_SOURCE over SPI -> clears latched bits & deasserts JB7/JB8 */
    kin = {};
    kin.az_g = 1.0;
    h.set_kinematics(kin);

    const uint8_t src = h.spi_read_reg(0x30u);
    check((src & 0x44u) == 0x44u, "SPI INT_SOURCE read returns SINGLE_TAP | FREE_FALL");
    check(h.read_pin(7).bits == 0u, "JB7 (INT1) deasserts after reading INT_SOURCE");
    check(h.read_pin(8).bits == 0u, "JB8 (INT2) deasserts after reading INT_SOURCE");

    const uint8_t src_after = h.spi_read_reg(0x30u);
    check((src_after & 0x44u) == 0u, "SINGLE_TAP and FREE_FALL cleared on second INT_SOURCE read");

    /* Per-axis FREE_FALL check: (0.30, 0.30, 0.0) has Euclidean norm ~0.424g > 0.375g,
     * yet every axis is < 0.375g (THRESH_FF = 6), so FREE_FALL must assert. */
    kin = {};
    kin.ax_g = 0.30;
    kin.ay_g = 0.30;
    kin.az_g = 0.0;
    h.set_kinematics(kin);
    h.advance_ps(15000000000ULL); /* 15 ms > 10 ms TIME_FF */
    {
        const uint8_t ff_src = h.spi_read_reg(0x30u);
        check((ff_src & 0x04u) != 0u,
              "per-axis FREE_FALL triggers at (0.30, 0.30, 0.0) with 0.375g threshold");
    }

    /* LATENT == 0 suppresses DOUBLE_TAP while keeping SINGLE_TAP active */
    h.spi_write_reg(0x2Du, 0x00u); /* Standby while stepping deterministically */
    h.spi_write_reg(0x22u, 0x00u); /* LATENT = 0 -> DOUBLE_TAP disabled */
    h.spi_write_reg(0x23u, 0x20u); /* WINDOW = 32 * 1.25 ms = 40 ms */
    h.spi_write_reg(0x2Eu, 0x60u); /* INT_ENABLE: SINGLE_TAP | DOUBLE_TAP */
    (void)h.spi_read_reg(0x30u);

    auto inject_z_tap = [&]() {
        vzlab_pmod_acl_kinematics_v1 tap_k{};
        tap_k.az_g = 4.0;
        h.set_kinematics(tap_k);
        h.step_sample(0.002); /* 2 ms < 10 ms DUR */
        tap_k.az_g = 1.0;
        h.set_kinematics(tap_k);
        h.step_sample(0.002); /* pulse ends -> tap evaluated */
    };
    inject_z_tap();
    h.step_sample(0.005);
    inject_z_tap();
    {
        const uint8_t tap_src = h.spi_read_reg(0x30u);
        check((tap_src & 0x40u) != 0u, "SINGLE_TAP remains active when LATENT == 0");
        check((tap_src & 0x20u) == 0u, "LATENT == 0 suppresses DOUBLE_TAP");
    }
}

void test_acl_fifo_modes(const std::filesystem::path& plugin_path) {
    AclHarness h(plugin_path, AclHarness::BusMode::spi);
    h.release_reset();

    auto push_tagged_sample = [&](int id) {
        vzlab_pmod_acl_kinematics_v1 kin{};
        kin.ax_g = static_cast<double>(id) / 256.0;
        kin.ay_g = static_cast<double>(-id) / 256.0;
        kin.az_g = 1.0;
        h.set_kinematics(kin);
        h.step_sample(0.01);
    };

    /* 1. FIFO mode (Mode 1 = 0x40) with watermark = 16 (0x10) -> FIFO_CTL = 0x50 */
    h.spi_write_reg(0x31u, 0x08u); /* FULL_RES ±2g */
    h.spi_write_reg(0x38u, 0x50u); /* FIFO mode, Samples = 16 */
    (void)h.spi_read_reg(0x30u);   /* clear any prior latched bits */

    for (int i = 1; i <= 15; ++i) {
        push_tagged_sample(i);
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 15u, "FIFO_STATUS entries == 15");
    check((h.spi_read_reg(0x30u) & 0x03u) == 0x00u,
          "WATERMARK and OVERRUN clear at 15 entries (< 16)");

    /* 16th sample triggers WATERMARK */
    push_tagged_sample(16);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 16u, "FIFO_STATUS entries == 16");
    check((h.spi_read_reg(0x30u) & 0x02u) != 0u, "WATERMARK asserted at 16 entries");

    /* Fill up to 32 entries without OVERRUN */
    for (int i = 17; i <= 32; ++i) {
        push_tagged_sample(i);
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 32u, "FIFO_STATUS entries == 32");
    check((h.spi_read_reg(0x30u) & 0x01u) == 0x00u, "no OVERRUN at exactly 32 entries");

    /* 33rd sample overflows FIFO -> sets OVERRUN, entries stay 32 */
    push_tagged_sample(33);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 32u, "FIFO_STATUS remains 32 after 33rd sample");
    check((h.spi_read_reg(0x30u) & 0x01u) != 0u, "OVERRUN asserted on 33rd sample in FIFO mode");

    /* Drain all 32 entries via multi-byte DATAX0..DATAZ1 bursts -> expect 1..32 in order */
    for (int expected = 1; expected <= 32; ++expected) {
        const auto burst = h.spi_read_burst(0x32u, 6u);
        const int16_t rx = decode_le16(burst[0], burst[1]);
        const int16_t ry = decode_le16(burst[2], burst[3]);
        const int16_t rz = decode_le16(burst[4], burst[5]);
        check(rx == expected && ry == -expected && rz == 256,
              "FIFO drain sample mismatch at index " + std::to_string(expected));
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "FIFO_STATUS drained back to 0");
    check((h.spi_read_reg(0x30u) & 0x82u) == 0u, "DATA_READY and WATERMARK clear after drain");

    /* 2. Stream mode (Mode 2 = 0x80) with watermark = 16 -> FIFO_CTL = 0x90 */
    h.spi_write_reg(0x38u, 0x90u);
    (void)h.spi_read_reg(0x30u);

    for (int i = 1; i <= 40; ++i) {
        push_tagged_sample(i);
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 32u, "Stream FIFO_STATUS entries == 32");
    check((h.spi_read_reg(0x30u) & 0x01u) != 0u, "Stream mode sets OVERRUN on overwrite");

    /* Drain all 32 entries -> expect latest 32 samples (9..40) */
    for (int expected = 9; expected <= 40; ++expected) {
        const auto burst = h.spi_read_burst(0x32u, 6u);
        const int16_t rx = decode_le16(burst[0], burst[1]);
        const int16_t ry = decode_le16(burst[2], burst[3]);
        const int16_t rz = decode_le16(burst[4], burst[5]);
        check(rx == expected && ry == -expected && rz == 256,
              "Stream drain sample mismatch at expected " + std::to_string(expected));
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "Stream FIFO_STATUS drained back to 0");

    /* 3. Regression (a): Trigger mode pre-trigger limit=2 retains latest 2 samples (B then C) */
    h.spi_write_reg(0x2Eu, 0x00u); /* disable all IRQs so trigger pin stays low */
    h.spi_write_reg(0x38u, 0xC2u); /* Trigger mode (3), pre-trigger limit = 2 */
    push_tagged_sample(10);        /* A */
    push_tagged_sample(20);        /* B */
    push_tagged_sample(30);        /* C -> ring drops A, retains B then C */
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 2u, "Trigger pre-trigger retains exactly 2 entries");
    {
        const auto b1 = h.spi_read_burst(0x32u, 6u);
        const auto b2 = h.spi_read_burst(0x32u, 6u);
        check(decode_le16(b1[0], b1[1]) == 20 && decode_le16(b1[2], b1[3]) == -20,
              "Trigger pre-trigger first entry is B (20)");
        check(decode_le16(b2[0], b2[1]) == 30 && decode_le16(b2[2], b2[3]) == -30,
              "Trigger pre-trigger second entry is C (30)");
        check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "Trigger FIFO drained to 0");
    }

    /* 4. Regression (b): Two separate short DATAX0-only reads advance FIFO entries */
    h.spi_write_reg(0x38u, 0x50u); /* FIFO mode, watermark = 16 */
    push_tagged_sample(11);
    push_tagged_sample(22);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 2u, "FIFO has 2 entries before short reads");
    {
        const uint8_t x0_first = h.spi_read_reg(0x32u);
        check(x0_first == 11u, "first short DATAX0 read returns 11");
        check((h.spi_read_reg(0x39u) & 0x3Fu) == 1u, "first short DATAX0 read pops entry 1");

        const uint8_t x0_second = h.spi_read_reg(0x32u);
        check(x0_second == 22u, "second short DATAX0 read returns 22");
        check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "second short DATAX0 read pops entry 2");
    }

    /* 5. Regression (c): Stream-mode overwrite during active burst does NOT consume newer head */
    h.spi_write_reg(0x38u, 0x90u); /* Stream mode, watermark = 16 */
    for (int i = 1; i <= 32; ++i) {
        push_tagged_sample(i);
    }
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 32u, "Stream FIFO full at 32 before mid-burst overwrite");
    {
        const auto mid_burst = h.spi_read_burst_with_hook(0x32u, 6u, 2u, [&]() {
            push_tagged_sample(33); /* overwrites head (1) -> new head is 2 */
        });
        check(decode_le16(mid_burst[0], mid_burst[1]) == 1 &&
              decode_le16(mid_burst[2], mid_burst[3]) == -1 &&
              decode_le16(mid_burst[4], mid_burst[5]) == 256,
              "active burst remains coherent with original head sample 1");
        check((h.spi_read_reg(0x39u) & 0x3Fu) == 32u,
              "Stream overwrite during burst must not pop newer head (count stays 32)");

        const auto next_burst = h.spi_read_burst(0x32u, 6u);
        check(decode_le16(next_burst[0], next_burst[1]) == 2 &&
              decode_le16(next_burst[2], next_burst[3]) == -2,
              "next burst reads newer head sample 2 (not skipped)");
    }

    /* 6. Regression (d): Incomplete (< 8-bit) SPI read of DATAX0 must NOT pop the FIFO */
    h.spi_write_reg(0x38u, 0x50u); /* FIFO mode, watermark = 16 */
    push_tagged_sample(41);
    push_tagged_sample(42);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 2u, "FIFO has 2 entries before incomplete read");
    h.spi_partial_read_reg(0x32u, 4u);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 2u, "incomplete 4-bit SPI read of DATAX0 does NOT pop FIFO");
    check(h.spi_read_reg(0x32u) == 41u, "head sample 41 still intact after incomplete read");
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 1u, "subsequent full 8-bit DATAX0 read pops head sample 41");

    /* 7. Regression (e): FIFO_CTL.Samples == 0 sets WATERMARK immediately (even at 0 entries) */
    h.spi_write_reg(0x38u, 0x00u); /* Bypass mode clears FIFO */
    h.spi_write_reg(0x38u, 0x40u); /* FIFO mode, Samples = 0 */
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "FIFO empty immediately after mode write");
    check((h.spi_read_reg(0x30u) & 0x02u) != 0u, "Samples == 0 asserts WATERMARK immediately at 0 entries");

    /* 8. Regression (f): Trigger mode first-sample DATA_READY latches FIFO_TRIG immediately */
    h.spi_write_reg(0x2Fu, 0x00u); /* INT_MAP: DATA_READY -> INT1 */
    h.spi_write_reg(0x2Eu, 0x80u); /* INT_ENABLE: DATA_READY */
    h.spi_write_reg(0x38u, 0xC4u); /* Trigger mode, INT1 trigger, Samples = 4 */
    push_tagged_sample(77);
    {
        const uint8_t fstat = h.spi_read_reg(0x39u);
        check((fstat & 0x80u) != 0u, "Trigger mode latches FIFO_TRIG immediately on first-sample DATA_READY");
        check((fstat & 0x3Fu) == 1u, "Trigger FIFO holds the first sample");
    }

    /* 9. Regression (g): Bypass mode keeps FIFO_STATUS entry count == 0 */
    h.spi_write_reg(0x38u, 0x00u); /* Bypass mode */
    push_tagged_sample(88);
    check((h.spi_read_reg(0x39u) & 0x3Fu) == 0u, "Bypass mode reports FIFO_STATUS entries == 0");
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        sc_core::sc_set_time_resolution(1, sc_core::SC_PS);
        std::filesystem::path plugin_path;
        std::string test_case;

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--plugin" && i + 1 < argc) {
                plugin_path = argv[++i];
            } else if (arg == "--case" && i + 1 < argc) {
                test_case = argv[++i];
            } else {
                throw std::runtime_error("unexpected argument: " + arg);
            }
        }
        check(!plugin_path.empty() && !test_case.empty(),
              "usage: vzlab-pmod-acl-tests --plugin PATH --case CASE");

        if (test_case == "acl-spi-mode3-devid") {
            test_acl_spi_mode3_devid(plugin_path);
        } else if (test_case == "acl-i2c-access") {
            test_acl_i2c_access(plugin_path);
        } else if (test_case == "acl-kinematics-scale") {
            test_acl_kinematics_scale(plugin_path);
        } else if (test_case == "acl-tap-freefall-irq") {
            test_acl_tap_freefall_irq(plugin_path);
        } else if (test_case == "acl-fifo-modes") {
            test_acl_fifo_modes(plugin_path);
        } else {
            throw std::runtime_error("unknown pmod acl test case: " + test_case);
        }

        std::cout << "PASS pmod." << test_case << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL pmod: " << e.what() << '\n';
        return 1;
    }
}
