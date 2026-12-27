#include "worker/pmod_card_runtime.hpp"
#include "model/dso_bridge.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <unistd.h>

namespace vzlab::worker {
namespace {
using detail_pmod_cards::MiniHost;

vzlab_logic64 make_known(uint64_t bit) noexcept { return {bit & 1ULL, 0u, 0u, 1u, 0u}; }
vzlab_logic64 make_released() noexcept { return {0u, 0u, 1u, 1u, 0u}; }
vzlab_logic64 to_vzlab(const Logic& s) noexcept { return {s.bits & 1ULL, s.x & 1ULL, s.z & 1ULL, 1u, 0u}; }
bool logic_eq(const vzlab_logic64& a, const vzlab_logic64& b) noexcept {
    return a.bits == b.bits && a.x_mask == b.x_mask && a.z_mask == b.z_mask && a.width == b.width;
}
bool is_known_high(const vzlab_logic64& v) noexcept { return !v.x_mask && !v.z_mask && (v.bits & 1ULL); }
constexpr bool is_valid_port(uint8_t p) noexcept { return p <= 3u || p == ipc::kPmodPortDetached; }

bool has_port_collision(uint8_t acl_p, uint8_t oled_p, uint8_t ssd_p, uint8_t ssd_dp, std::string& err) {
    if (acl_p <= 3u && oled_p <= 3u && acl_p == oled_p) { err = "Pmod port collision: ACL and OLED cannot attach to the same header"; return true; }
    if (ssd_p <= 3u) {
        if (ssd_p == acl_p || (ssd_dp <= 3u && ssd_dp == acl_p)) { err = "Pmod port collision: SSD and ACL cannot share a header"; return true; }
        if (ssd_p == oled_p || (ssd_dp <= 3u && ssd_dp == oled_p)) { err = "Pmod port collision: SSD and OLED cannot share a header"; return true; }
    }
    return false;
}

vzlab_pmod_acl_kinematics_v1 build_acl_kinematics(int32_t pitch_mdeg, int32_t roll_mdeg, uint32_t cmd_flags,
    int32_t vib_amp_mg, int32_t vib_freq_mhz, bool shock_on, int32_t shock_mg, uint32_t shock_samples) noexcept {
    constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    const double p = pitch_mdeg * 1e-3 * kDegToRad, r = roll_mdeg * 1e-3 * kDegToRad;
    const bool ff = (cmd_flags & ipc::kPmodAclCmdFreeFall) != 0u, vib = (cmd_flags & ipc::kPmodAclCmdVibration) != 0u;
    vzlab_pmod_acl_kinematics_v1 kin{};
    kin.struct_bytes = static_cast<uint32_t>(sizeof(kin));
    kin.flags = (ff ? VZLAB_ACL_KIN_FREE_FALL : 0u) | (vib ? VZLAB_ACL_KIN_VIBRATION : 0u);
    if (!ff) { kin.ax_g = -std::sin(p); kin.ay_g = std::cos(p) * std::sin(r); kin.az_g = std::cos(p) * std::cos(r); }
    kin.vib_amp_g = vib_amp_mg * 1e-3; kin.vib_freq_hz = vib_freq_mhz * 1e-3;
    kin.shock_az_g = (shock_on && !ff) ? (shock_mg * 1e-3) : 0.0;
    kin.shock_samples = (shock_on && !ff) ? shock_samples : 0u;
    return kin;
}

std::filesystem::path resolve_plugin_path(const char* filename) {
    if (const char* env_dir = std::getenv("VZLAB_PMOD_PLUGIN_DIR"); env_dir && env_dir[0])
        return std::filesystem::path(env_dir) / filename;
    std::array<char, 4096> exe{};
    const ssize_t n = ::readlink("/proc/self/exe", exe.data(), exe.size() - 1u);
    return n > 0 ? std::filesystem::path(std::string(exe.data(), static_cast<std::size_t>(n))).parent_path() / filename
                 : std::filesystem::path(filename);
}

void init_host_pins(MiniHost& host, std::initializer_list<MiniHost::PinSlot> pins,
                    std::initializer_list<const char*> drivers, bool reset_time) noexcept {
    host.st.pin_count = 0u; for (const auto& p : pins) host.st.pins[host.st.pin_count++] = p;
    host.st.driver_count = 0u; for (const char* d : drivers) host.st.driver_names[host.st.driver_count++] = d;
    if (reset_time) host.st.current_sim_time_ps = 0u;
    host.st.timers.fill({});
}
void reset_acl_host_pins(MiniHost& h) noexcept {
    init_host_pins(h, {{"reset", make_known(1u)}, {"cs", make_known(1u)}, {"sdo", make_released()},
                       {"sda_sdi", make_known(1u)}, {"scl_sclk", make_known(1u)}}, {"sdo", "sda_sdi", "int1", "int2"}, false);
}
void reset_oled_host_pins(MiniHost& h) noexcept {
    init_host_pins(h, {{"reset", make_known(1u)}, {"cs", make_known(1u)}, {"mosi", make_known(0u)}, {"sclk", make_known(0u)},
                       {"dc", make_known(0u)}, {"res", make_known(1u)}, {"vbat", make_known(1u)}, {"vdd", make_known(1u)}}, {}, true);
}
void reset_ssd_host_pins(MiniHost& h) noexcept {
    init_host_pins(h, {{"aa", make_known(0u)}, {"ab", make_known(0u)}, {"ac", make_known(0u)}, {"ad", make_known(0u)},
                       {"ae", make_known(0u)}, {"af", make_known(0u)}, {"ag", make_known(0u)}, {"cat", make_known(0u)}}, {}, true);
}
bool validate_acl_ext(const void* r) noexcept { auto* e = static_cast<const vzlab_pmod_acl_ext_v1*>(r); return e && e->struct_bytes >= sizeof(*e) && e->abi_major == 1u && e->set_kinematics && e->step_sample && e->read_state; }
bool validate_oled_ext(const void* r) noexcept { auto* e = static_cast<const vzlab_pmod_oled_ext_v1*>(r); return e && e->struct_bytes >= sizeof(*e) && e->abi_major == 1u && e->read_state; }
bool validate_ssd_ext(const void* r) noexcept { auto* e = static_cast<const vzlab_pmod_ssd_ext_v1*>(r); return e && e->struct_bytes >= sizeof(*e) && e->abi_major == 1u && e->read_state && e->advance_time; }
} // namespace

extern "C" {
static vzlab_status vzlab_pmod_host_resolve(void* ctx, const char* name, uint32_t w, uint32_t, vzlab_pin* out) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h || !name || !out || w != 1u) return VZLAB_E_ARGUMENT;
    for (std::size_t i = 0u; i < h->st.pin_count; ++i)
        if (h->st.pins[i].name && std::strcmp(h->st.pins[i].name, name) == 0) { *out = i + 1u; return VZLAB_OK; }
    return VZLAB_E_NOT_FOUND;
}
static vzlab_status vzlab_pmod_host_bind(void* ctx, const char* name, uint32_t w, uint32_t, vzlab_driver* out) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h || !name || !out || w != 1u) return VZLAB_E_ARGUMENT;
    for (std::size_t i = 0u; i < h->st.driver_count; ++i)
        if (h->st.driver_names[i] && std::strcmp(h->st.driver_names[i], name) == 0) { *out = i + 1u; return VZLAB_OK; }
    return VZLAB_E_NOT_FOUND;
}
static vzlab_status vzlab_pmod_host_read(void* ctx, vzlab_pin pin, vzlab_logic64* out) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h || !out || !pin || pin > h->st.pin_count) return VZLAB_E_HANDLE;
    *out = h->st.pins[static_cast<std::size_t>(pin - 1u)].value;
    return VZLAB_OK;
}
static vzlab_status vzlab_pmod_host_drive(void* ctx, vzlab_driver drv, const vzlab_logic64* val) {
    auto* h = static_cast<MiniHost*>(ctx);
    return (!h || !val || !drv || drv > h->st.driver_count) ? VZLAB_E_HANDLE : VZLAB_OK;
}
static vzlab_status vzlab_pmod_host_timer_set(void* ctx, uint64_t cookie, uint64_t delay_ps) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h || delay_ps >= std::numeric_limits<uint64_t>::max() - h->st.current_sim_time_ps) return VZLAB_E_ARGUMENT;
    const uint64_t deadline = h->st.current_sim_time_ps + delay_ps;
    for (auto& s : h->st.timers) if (s.armed && s.cookie == cookie) { s.delay_ps = delay_ps; s.deadline_ps = deadline; return VZLAB_OK; }
    for (auto& s : h->st.timers) if (!s.armed) { s = {cookie, delay_ps, deadline, true}; return VZLAB_OK; }
    return VZLAB_E_CAPACITY;
}
static vzlab_status vzlab_pmod_host_timer_cancel(void* ctx, uint64_t cookie) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h) return VZLAB_E_ARGUMENT;
    for (auto& s : h->st.timers) if (s.armed && s.cookie == cookie) s.armed = false;
    return VZLAB_OK;
}
static vzlab_status vzlab_pmod_host_publish(void* ctx, const vzlab_message* msg) {
    auto* h = static_cast<MiniHost*>(ctx);
    if (!h || !msg) return VZLAB_E_ARGUMENT;
    ++h->published_count;
    return VZLAB_OK;
}
} // extern "C"

namespace {
template <typename Slot> bool start_plugin_fresh(Slot& slot, MiniHost& host, void (*reset_pins)(MiniHost&) noexcept, bool& mutated) noexcept {
    mutated = true; reset_pins(host); slot.started = false;
    if (slot.api->reset(slot.instance) != VZLAB_OK || slot.api->start(slot.instance) != VZLAB_OK) return false;
    slot.started = true;
    return true;
}
template <typename Slot> bool rollback_plugin(Slot& slot, MiniHost& host, const MiniHost::State& snap, bool prev_started, uint8_t prev_port) noexcept {
    host.st = snap;
    if (prev_port == ipc::kPmodPortDetached) {
        if (slot.started && slot.instance && slot.api && slot.api->stop) (void)slot.api->stop(slot.instance);
        slot.started = false; return true;
    }
    if (!slot.instance || !slot.api) return false;
    if (!slot.started && prev_started) {
        if (slot.api->reset(slot.instance) != VZLAB_OK || slot.api->start(slot.instance) != VZLAB_OK) return false;
        slot.started = true;
    }
    return slot.started;
}
void dispatch_events(const vzlab_plugin_v1* api, void* inst, const vzlab_event* evs, uint32_t count) noexcept {
    if (!count) return;
    vzlab_batch_v1 batch{VZLAB_HEADER(vzlab_batch_v1), evs, count, static_cast<uint32_t>(sizeof(vzlab_event))};
    (void)api->dispatch(inst, &batch);
}
} // namespace

void PmodCardRuntime::LoadedPlugin::unload() noexcept {
    if (instance && api) { if (started && api->stop) (void)api->stop(instance); if (api->destroy) api->destroy(instance); }
    instance = nullptr; connected = started = false; api = nullptr;
    if (dl) { ::dlclose(dl); dl = nullptr; }
}
PmodCardRuntime::~PmodCardRuntime() { acl_.unload(); oled_.unload(); ssd_.unload(); }

bool PmodCardRuntime::ensure_plugin_loaded(const char* filename, const char* ext_name, uint32_t instance_id, LoadedPlugin& slot,
    MiniHost& host, ResetPinsFn reset_pins, ValidateExtFn validate_ext, const void*& ext_out, bool* pins_init, std::string& err) {
    if (slot.instance && ext_out) return true;
    slot.unload(); ext_out = nullptr;
    const auto path = resolve_plugin_path(filename);
    void* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) { const char* e = ::dlerror(); err = "dlopen(" + path.string() + ") failed: " + (e ? e : "unknown"); return false; }
    auto entry_fn = dso::load_sym<vzlab_plugin_entry_fn>(handle, "vzlab_plugin_entry_v1");
    if (!entry_fn) { ::dlclose(handle); err = "missing vzlab_plugin_entry_v1 in " + path.string(); return false; }
    const vzlab_plugin_v1* api = entry_fn();
    if (!api || api->header.abi_major != 1u || api->header.struct_bytes < VZLAB_PLUGIN_REQUIRED_BYTES ||
        !api->create || !api->connect || !api->reset || !api->start || !api->dispatch || !api->stop || !api->destroy || !api->extension) {
        ::dlclose(handle); err = "invalid vzlab_plugin_v1 table in " + path.string(); return false;
    }
    slot.dl = handle; slot.api = api;
    const void* ext = api->extension(ext_name);
    if (!validate_ext(ext)) { slot.unload(); err = std::string(filename) + " missing valid " + ext_name; return false; }
    host.table = {VZLAB_HEADER(vzlab_host_v1), &host, &vzlab_pmod_host_resolve, &vzlab_pmod_host_bind,
                  &vzlab_pmod_host_read, &vzlab_pmod_host_drive, &vzlab_pmod_host_timer_set,
                  &vzlab_pmod_host_timer_cancel, &vzlab_pmod_host_publish, nullptr};
    reset_pins(host);
    vzlab_instance_v1 desc{VZLAB_HEADER(vzlab_instance_v1), instance_id, ""};
    if (api->create(&host.table, &desc, &slot.instance) != VZLAB_OK || !slot.instance) { slot.unload(); err = std::string(filename) + " create failed"; return false; }
    if (api->connect(slot.instance) != VZLAB_OK) { slot.unload(); err = std::string(filename) + " connect failed"; return false; }
    slot.connected = true;
    if (api->reset(slot.instance) != VZLAB_OK || api->start(slot.instance) != VZLAB_OK) { slot.unload(); err = std::string(filename) + " reset/start failed"; return false; }
    slot.started = true; ext_out = ext;
    if (pins_init) *pins_init = false;
    return true;
}

bool PmodCardRuntime::apply_command(const ipc::PmodAclCommand& cmd, std::string& err) {
    err.clear();
    const uint8_t next_acl = cmd.acl_port == ipc::kPmodPortUnchanged ? acl_port_ : cmd.acl_port;
    const uint8_t next_oled = cmd.oled_port == ipc::kPmodPortUnchanged ? oled_port_ : cmd.oled_port;
    if (!is_valid_port(next_acl) || !is_valid_port(next_oled)) { err = "invalid Pmod card port assignment"; return false; }
    if (has_port_collision(next_acl, next_oled, ssd_port_, ssd_dual_port_, err)) return false;
    if (next_acl <= 3u) {
        const void* ext = acl_ext_;
        const bool ok = ensure_plugin_loaded("vzlab_pmod_acl.so", VZLAB_PMOD_ACL_EXT_V1, 1u, acl_, acl_host_, &reset_acl_host_pins, &validate_acl_ext, ext, nullptr, err);
        acl_ext_ = static_cast<const vzlab_pmod_acl_ext_v1*>(ext);
        if (!ok) return false;
    }
    if (next_oled <= 3u) {
        const void* ext = oled_ext_;
        const bool ok = ensure_plugin_loaded("vzlab_pmod_oled.so", VZLAB_PMOD_OLED_EXT_V1, 2u, oled_, oled_host_, &reset_oled_host_pins, &validate_oled_ext, ext, &oled_pins_initialized_, err);
        oled_ext_ = static_cast<const vzlab_pmod_oled_ext_v1*>(ext);
        if (!ok) return false;
    }
    const bool acl_chg = next_acl != acl_port_, oled_chg = next_oled != oled_port_, keep_kin = (cmd.flags & ipc::kPmodAclCmdKeepKinematics) != 0u;
    AclKinState staged_acl = acl_kin_;
    bool staged_oled_init = oled_pins_initialized_, staged_oled_has = oled_has_state_;
    ipc::OledVisualFrame staged_oled_frame = oled_frame_;
    const auto prev_acl_snap = acl_host_.st, prev_oled_snap = oled_host_.st;
    const bool prev_acl_started = acl_.started, prev_oled_started = oled_.started;
    bool acl_mut = false, acl_kin_mut = false, oled_mut = false;

    auto rollback_all = [&]() noexcept {
        if (acl_mut || acl_kin_mut) {
            bool ok = rollback_plugin(acl_, acl_host_, prev_acl_snap, prev_acl_started, acl_port_);
            if (ok && acl_port_ <= 3u && acl_ext_) {
                const bool psh = acl_kin_.shock_active && !(acl_kin_.cmd_flags & ipc::kPmodAclCmdFreeFall);
                const auto pkin = build_acl_kinematics(acl_kin_.pitch_mdeg, acl_kin_.roll_mdeg, acl_kin_.cmd_flags,
                    acl_kin_.vib_amp_mg, acl_kin_.vib_freq_mhz, psh, psh ? acl_kin_.shock_mg : 0,
                    psh ? (acl_kin_.shock_remaining_ps ? std::numeric_limits<uint32_t>::max() : 1u) : 0u);
                ok = acl_ext_->set_kinematics(acl_.instance, &pkin) == VZLAB_OK;
            }
            if (!ok && acl_port_ <= 3u) {
                acl_.started = false; acl_port_ = ipc::kPmodPortDetached;
                acl_kin_.has_state = acl_kin_.has_last_time = acl_kin_.shock_active = false;
                acl_kin_.state = {}; acl_kin_.accum_ps = acl_kin_.shock_remaining_ps = 0u; acl_kin_.shock_mg = 0;
            }
        }
        if (oled_mut) {
            if (rollback_plugin(oled_, oled_host_, prev_oled_snap, prev_oled_started, oled_port_)) { if (oled_port_ <= 3u) oled_pins_initialized_ = false; }
            else if (oled_port_ <= 3u) { oled_.started = oled_has_state_ = oled_pins_initialized_ = false; oled_port_ = ipc::kPmodPortDetached; oled_frame_ = {}; }
        }
    };
    auto fail = [&](const char* msg) { rollback_all(); err = msg; return false; };

    if (next_acl == ipc::kPmodPortDetached) {
        staged_acl.has_state = staged_acl.has_last_time = staged_acl.shock_active = false;
        staged_acl.accum_ps = staged_acl.shock_remaining_ps = 0u; staged_acl.shock_mg = 0;
    } else {
        if ((acl_chg || !acl_.started) && !start_plugin_fresh(acl_, acl_host_, &reset_acl_host_pins, acl_mut))
            return fail("failed to reset/start vzlab_pmod_acl plugin instance");
        if (acl_chg || !acl_.started) { staged_acl.has_last_time = false; staged_acl.accum_ps = 0u; }
        if (!keep_kin || acl_chg || !acl_kin_.has_state) {
            if (!keep_kin) {
                staged_acl.pitch_mdeg = cmd.pitch_mdeg; staged_acl.roll_mdeg = cmd.roll_mdeg; staged_acl.yaw_mdeg = cmd.yaw_mdeg;
                staged_acl.vib_amp_mg = cmd.vib_amp_mg; staged_acl.vib_freq_mhz = cmd.vib_freq_mhz;
                staged_acl.cmd_flags = cmd.flags & ~ipc::kPmodAclCmdKeepKinematics;
            }
            const bool ff = (staged_acl.cmd_flags & ipc::kPmodAclCmdFreeFall) != 0u;
            if (!keep_kin && (cmd.flags & ipc::kPmodAclCmdShock) && !ff) {
                staged_acl.shock_remaining_ps = uint64_t{cmd.shock_dur_ms} * 1'000'000'000ULL;
                staged_acl.shock_active = true; staged_acl.shock_mg = cmd.shock_mg;
                staged_acl.has_last_time = false; staged_acl.accum_ps = 0u;
            } else if (!keep_kin) { staged_acl.shock_remaining_ps = 0u; staged_acl.shock_active = false; staged_acl.shock_mg = 0; }
            const bool ash = staged_acl.shock_active && !ff;
            const auto kin = build_acl_kinematics(staged_acl.pitch_mdeg, staged_acl.roll_mdeg, staged_acl.cmd_flags,
                staged_acl.vib_amp_mg, staged_acl.vib_freq_mhz, ash, ash ? staged_acl.shock_mg : 0,
                ash ? (staged_acl.shock_remaining_ps ? std::numeric_limits<uint32_t>::max() : 1u) : 0u);
            if (acl_ext_->set_kinematics(acl_.instance, &kin) != VZLAB_OK) return fail("vzlab_pmod_acl set_kinematics failed");
            acl_kin_mut = true;
            if (acl_ext_->step_sample(acl_.instance, 0.0) != VZLAB_OK) return fail("vzlab_pmod_acl step_sample failed");
            vzlab_pmod_acl_state_v1 nst{}; nst.struct_bytes = static_cast<uint32_t>(sizeof(nst));
            if (acl_ext_->read_state(acl_.instance, &nst) != VZLAB_OK) return fail("vzlab_pmod_acl read_state failed");
            staged_acl.state = nst; staged_acl.has_state = true;
        }
    }
    if (next_oled == ipc::kPmodPortDetached) { staged_oled_has = staged_oled_init = false; staged_oled_frame = {}; }
    else {
        if ((oled_chg || !oled_.started) && !start_plugin_fresh(oled_, oled_host_, &reset_oled_host_pins, oled_mut))
            return fail("failed to reset/start vzlab_pmod_oled plugin instance");
        if (oled_chg || !oled_.started) { staged_oled_init = false; staged_oled_frame = {}; }
        if (!read_oled_frame_into(staged_oled_frame)) return fail("vzlab_pmod_oled read_state failed");
        staged_oled_has = true;
    }
    acl_port_ = next_acl; oled_port_ = next_oled; acl_kin_ = staged_acl;
    oled_pins_initialized_ = staged_oled_init; oled_frame_ = staged_oled_frame; oled_has_state_ = staged_oled_has;
    return true;
}

bool PmodCardRuntime::apply_ssd_command(const ipc::PmodSsdCommand& cmd, std::string& err) {
    err.clear();
    if (cmd.version != ipc::kPmodSsdCmdVersion || cmd.flags != 0u) { err = "invalid PmodSsdCommand header"; return false; }
    for (uint8_t b : cmd.reserved) if (b) { err = "non-zero reserved field in PmodSsdCommand"; return false; }
    if (!ipc::is_valid_pmod_ssd_ports(cmd.port, cmd.dual_port)) { err = "invalid Pmod SSD port assignment"; return false; }
    if (has_port_collision(acl_port_, oled_port_, cmd.port, cmd.dual_port, err)) return false;
    if (cmd.port <= 3u) {
        const void* ext = ssd_ext_;
        const bool ok = ensure_plugin_loaded("vzlab_pmod_ssd.so", VZLAB_PMOD_SSD_EXT_V1, 3u, ssd_, ssd_host_, &reset_ssd_host_pins, &validate_ssd_ext, ext, &ssd_pins_initialized_, err);
        ssd_ext_ = static_cast<const vzlab_pmod_ssd_ext_v1*>(ext);
        if (!ok) return false;
    }
    const bool chg = cmd.port != ssd_port_ || cmd.dual_port != ssd_dual_port_;
    bool s_init = ssd_pins_initialized_, s_has = ssd_has_state_, mutated = false;
    vzlab_pmod_ssd_state_v1 s_st = ssd_state_;
    const auto prev_snap = ssd_host_.st; const bool prev_started = ssd_.started;
    auto rollback_ssd = [&]() noexcept {
        if (!mutated) return;
        if (rollback_plugin(ssd_, ssd_host_, prev_snap, prev_started, ssd_port_)) { if (ssd_port_ <= 3u) ssd_pins_initialized_ = false; }
        else if (ssd_port_ <= 3u) { ssd_.started = ssd_has_state_ = ssd_pins_initialized_ = false; ssd_port_ = ssd_dual_port_ = ipc::kPmodPortDetached; ssd_state_ = {}; }
    };
    if (cmd.port == ipc::kPmodPortDetached) { s_has = s_init = false; s_st = {}; }
    else {
        if (chg || !ssd_.started) {
            if (!start_plugin_fresh(ssd_, ssd_host_, &reset_ssd_host_pins, mutated)) { rollback_ssd(); err = "failed to reset/start vzlab_pmod_ssd plugin instance"; return false; }
            s_init = false;
        }
        vzlab_pmod_ssd_state_v1 nst{}; nst.struct_bytes = static_cast<uint32_t>(sizeof(nst));
        if (ssd_ext_->read_state(ssd_.instance, &nst) != VZLAB_OK) { rollback_ssd(); err = "vzlab_pmod_ssd read_state failed"; return false; }
        s_st = nst; s_has = true;
    }
    ssd_port_ = cmd.port; ssd_dual_port_ = cmd.dual_port;
    ssd_pins_initialized_ = s_init; ssd_has_state_ = s_has; ssd_state_ = s_st;
    return true;
}

template <typename PinReader>
void PmodCardRuntime::dispatch_pmod_pins(PinReader&& read_pin, uint64_t sim_time_ps, uint32_t changed_mask) noexcept {
    if (oled_port_ <= 3u && oled_.started && oled_.instance && oled_ext_) {
        if (!oled_pins_initialized_ || (changed_mask & (0xFFu << (oled_port_ * 8u)))) step_oled_pins_with(read_pin, sim_time_ps);
    }
    if (ssd_port_ <= 3u && ssd_.started && ssd_.instance && ssd_ext_) {
        uint32_t mask = 0xFFu << (ssd_port_ * 8u);
        if (ssd_dual_port_ <= 3u) mask |= 0xFFu << (ssd_dual_port_ * 8u);
        if (!ssd_pins_initialized_ || (changed_mask & mask)) step_ssd_pins_with(read_pin, sim_time_ps);
    }
}
void PmodCardRuntime::on_pmod_pins_changed(const sim::PmodMux& mux, uint64_t t, uint32_t m) noexcept {
    dispatch_pmod_pins([&mux](std::size_t i) noexcept { return to_vzlab(mux.net_by_index(i).read()); }, t, m);
}
void PmodCardRuntime::on_pmod_pins_changed_bits(uint32_t out, uint32_t oe, uint64_t t, uint32_t m) noexcept {
    dispatch_pmod_pins([out, oe](std::size_t i) noexcept { return ((oe >> i) & 1u) ? make_known((out >> i) & 1u) : make_released(); }, t, m);
}

void PmodCardRuntime::step(const sim::PmodMux& mux, uint64_t sim_time_ps) noexcept {
    if (acl_port_ == ipc::kPmodPortDetached && oled_port_ == ipc::kPmodPortDetached && ssd_port_ == ipc::kPmodPortDetached) return;
    if (acl_port_ <= 3u && acl_.started && acl_.instance && acl_ext_) {
        if (!acl_kin_.has_last_time) { last_acl_time_ps_ = sim_time_ps; acl_kin_.has_last_time = true; }
        else if (sim_time_ps < last_acl_time_ps_) { last_acl_time_ps_ = sim_time_ps; acl_kin_.accum_ps = 0u; }
        else if (sim_time_ps > last_acl_time_ps_) {
            const uint64_t dt = sim_time_ps - last_acl_time_ps_;
            last_acl_time_ps_ = sim_time_ps; acl_kin_.accum_ps += dt;
            bool expired = false;
            if (acl_kin_.shock_active) {
                if (dt >= acl_kin_.shock_remaining_ps) { acl_kin_.shock_remaining_ps = 0u; acl_kin_.shock_active = false; expired = true; }
                else acl_kin_.shock_remaining_ps -= dt;
            }
            if (expired) {
                const auto base = build_acl_kinematics(acl_kin_.pitch_mdeg, acl_kin_.roll_mdeg, acl_kin_.cmd_flags, acl_kin_.vib_amp_mg, acl_kin_.vib_freq_mhz, false, 0, 0u);
                (void)acl_ext_->set_kinematics(acl_.instance, &base);
            }
            uint32_t ran = 0u;
            while (acl_kin_.accum_ps >= kAclSamplePeriodPs && ran < kMaxAclSamplesPerStep) {
                acl_kin_.accum_ps -= kAclSamplePeriodPs; ++ran;
                if (acl_ext_->step_sample(acl_.instance, 0.01) != VZLAB_OK) break;
            }
            if (acl_kin_.accum_ps >= kAclSamplePeriodPs) acl_kin_.accum_ps %= kAclSamplePeriodPs;
            if (ran || (expired && acl_ext_->step_sample(acl_.instance, 0.0) == VZLAB_OK)) {
                vzlab_pmod_acl_state_v1 nst{}; nst.struct_bytes = static_cast<uint32_t>(sizeof(nst));
                if (acl_ext_->read_state(acl_.instance, &nst) == VZLAB_OK) { acl_kin_.state = nst; acl_kin_.has_state = true; }
            }
        }
    }
    auto mux_reader = [&mux](std::size_t i) noexcept { return to_vzlab(mux.net_by_index(i).read()); };
    if (oled_port_ <= 3u && oled_.started && oled_.instance && oled_ext_) {
        step_oled_pins_with(mux_reader, sim_time_ps);
        ipc::OledVisualFrame next{};
        if (read_oled_frame_into(next)) { oled_frame_ = next; oled_has_state_ = true; }
    }
    if (ssd_port_ <= 3u && ssd_.started && ssd_.instance && ssd_ext_) {
        step_ssd_pins_with(mux_reader, sim_time_ps);
        if (sim_time_ps > ssd_host_.st.current_sim_time_ps) ssd_host_.st.current_sim_time_ps = sim_time_ps;
        (void)ssd_ext_->advance_time(ssd_.instance, sim_time_ps);
        vzlab_pmod_ssd_state_v1 next{}; next.struct_bytes = static_cast<uint32_t>(sizeof(next));
        if (ssd_ext_->read_state(ssd_.instance, &next) == VZLAB_OK) { ssd_state_ = next; ssd_has_state_ = true; }
    }
}

void PmodCardRuntime::populate_visual(ipc::BoardVisualState& out) const noexcept {
    out.pmod_acl = {}; out.pmod_ssd = {};
    const bool acl_live = acl_port_ <= 3u && acl_.started, oled_live = oled_port_ <= 3u && oled_.started, ssd_live = ssd_port_ <= 3u && ssd_.started;
    out.pmod_acl.acl_port = acl_live ? acl_port_ : ipc::kPmodPortDetached;
    out.pmod_acl.oled_port = oled_live ? oled_port_ : ipc::kPmodPortDetached;
    if (acl_live && acl_kin_.has_state) {
        out.pmod_acl.raw_x = acl_kin_.state.raw_x; out.pmod_acl.raw_y = acl_kin_.state.raw_y; out.pmod_acl.raw_z = acl_kin_.state.raw_z;
        out.pmod_acl.pitch_cdeg = static_cast<int16_t>(std::clamp(acl_kin_.pitch_mdeg / 10, -9000, 9000));
        out.pmod_acl.roll_cdeg = static_cast<int16_t>(std::clamp(acl_kin_.roll_mdeg / 10, -9000, 9000));
        out.pmod_acl.yaw_cdeg = static_cast<int16_t>(std::clamp(acl_kin_.yaw_mdeg / 10, -18000, 18000));
        out.pmod_acl.flags = static_cast<uint8_t>(((acl_kin_.cmd_flags & ipc::kPmodAclCmdFreeFall) ? ipc::kPmodAclVisualFreeFall : 0u) |
            ((acl_kin_.cmd_flags & ipc::kPmodAclCmdVibration) ? ipc::kPmodAclVisualVibration : 0u) |
            (acl_kin_.shock_active ? ipc::kPmodAclVisualShock : 0u) |
            (acl_kin_.state.int1_level ? ipc::kPmodAclVisualInt1 : 0u) | (acl_kin_.state.int2_level ? ipc::kPmodAclVisualInt2 : 0u));
        out.pmod_acl.int_source = acl_kin_.state.int_source; out.pmod_acl.sample_count = acl_kin_.state.sample_count;
        out.flags |= ipc::kVisualFlagPmodAclValid;
    }
    if (oled_live && oled_has_state_) { out.oled[1] = oled_frame_; out.flags |= ipc::kVisualFlagOled1Valid; }
    if (ssd_live && ssd_has_state_) {
        out.pmod_ssd.port = ssd_port_; out.pmod_ssd.dual_port = ssd_dual_port_;
        out.pmod_ssd.flags = static_cast<uint8_t>(ssd_state_.flags & 0x07u);
        out.pmod_ssd.digit_seg_mask[0] = ssd_state_.digit_seg_mask[0]; out.pmod_ssd.digit_seg_mask[1] = ssd_state_.digit_seg_mask[1];
        for (std::size_t d = 0u; d < 2u; ++d)
            for (std::size_t s = 0u; s < 7u; ++s)
                out.pmod_ssd.seg_glow_q8[d * 7u + s] = static_cast<uint8_t>((uint32_t{ssd_state_.seg_intensity_q16[d][s]} * 255u + 32767u) / 65535u);
        out.flags |= ipc::kVisualFlagPmodSsdValid;
    }
}

bool PmodCardRuntime::read_oled_frame_into(ipc::OledVisualFrame& out) const noexcept {
    if (!oled_.started || !oled_.instance || !oled_ext_) return false;
    vzlab_pmod_oled_state_v1 st{}; st.struct_bytes = static_cast<uint32_t>(sizeof(st));
    if (oled_ext_->read_state(oled_.instance, &st) != VZLAB_OK) return false;
    out.frame_seq = static_cast<uint32_t>(st.frame_seq);
    out.display_on = st.display_on ? 1u : 0u; out.inverted = st.inverted ? 1u : 0u;
    out.entire_on = st.entire_on ? 1u : 0u; out.contrast = static_cast<uint8_t>(st.contrast & 0xFFu);
    std::memcpy(out.gddram.data(), st.gddram, out.gddram.size());
    return true;
}

void PmodCardRuntime::pump_ssd_timers(uint64_t sim_time_ps) noexcept {
    for (uint32_t pumped = 0u; pumped < 256u; ++pumped) {
        std::size_t best = MiniHost::kMaxTimers; uint64_t best_dl = std::numeric_limits<uint64_t>::max();
        for (std::size_t i = 0u; i < ssd_host_.st.timers.size(); ++i) {
            const auto& s = ssd_host_.st.timers[i];
            if (s.armed && s.deadline_ps <= sim_time_ps && (best == MiniHost::kMaxTimers || s.deadline_ps < best_dl)) {
                best_dl = s.deadline_ps; best = i;
            }
        }
        if (best == MiniHost::kMaxTimers) break;
        auto& s = ssd_host_.st.timers[best];
        const uint64_t fire = s.deadline_ps, cookie = s.cookie;
        ssd_host_.st.current_sim_time_ps = fire; s.armed = false;
        vzlab_event ev{fire, 0u, ++ssd_event_seq_, 0u, VZLAB_EVENT_TIMER, 0u, cookie, {}};
        dispatch_events(ssd_.api, ssd_.instance, &ev, 1u);
    }
    constexpr uint64_t kMaxU64 = std::numeric_limits<uint64_t>::max();
    for (auto& s : ssd_host_.st.timers) if (s.armed && s.deadline_ps <= sim_time_ps) {
        const uint64_t step = std::max<uint64_t>(s.delay_ps, 1ULL);
        s.deadline_ps = (step >= kMaxU64 - sim_time_ps) ? kMaxU64 : (sim_time_ps + step);
    }
}

template <typename PinReader> void PmodCardRuntime::step_oled_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept {
    if (!oled_.started || !oled_.instance || !oled_.api || oled_port_ > 3u) return;
    const std::size_t base = static_cast<std::size_t>(oled_port_) * sim::kPinsPerHeader;
    alignas(8) std::array<vzlab_event, 8> evs{}; uint32_t n = 0u;
    auto push = [&](std::size_t idx, const vzlab_logic64& next) noexcept {
        if (!oled_pins_initialized_ || !logic_eq(oled_host_.st.pins[idx].value, next)) {
            oled_host_.st.pins[idx].value = next;
            evs[n++] = {sim_time_ps, 0u, ++oled_event_seq_, static_cast<vzlab_pin>(idx + 1u), VZLAB_EVENT_PIN, 0u, 0u, {next}};
        }
    };
    const auto cs = read_pin(base), mosi = read_pin(base + 1u), sclk = read_pin(base + 3u),
               dc = read_pin(base + 4u), res = read_pin(base + 5u), vbat = read_pin(base + 6u), vdd = read_pin(base + 7u);
    push(0u, make_known(1u));
    if (is_known_high(vdd)) { push(6u, vbat); push(7u, vdd); } else { push(7u, vdd); push(6u, vbat); }
    push(5u, res); push(1u, cs); push(4u, dc); push(2u, mosi); push(3u, sclk);
    oled_pins_initialized_ = true;
    dispatch_events(oled_.api, oled_.instance, evs.data(), n);
}

template <typename PinReader> void PmodCardRuntime::step_ssd_pins_with(PinReader&& read_pin, uint64_t sim_time_ps) noexcept {
    if (!ssd_.started || !ssd_.instance || !ssd_.api || ssd_port_ > 3u) return;
    if (sim_time_ps < ssd_host_.st.current_sim_time_ps) {
        reset_ssd_host_pins(ssd_host_); (void)ssd_.api->reset(ssd_.instance); (void)ssd_.api->start(ssd_.instance);
        ssd_pins_initialized_ = false;
    }
    pump_ssd_timers(sim_time_ps); ssd_host_.st.current_sim_time_ps = sim_time_ps;
    const std::size_t prim = static_cast<std::size_t>(ssd_port_) * sim::kPinsPerHeader;
    const std::size_t sec = ssd_dual_port_ <= 3u ? static_cast<std::size_t>(ssd_dual_port_) * sim::kPinsPerHeader : prim + 4u;
    alignas(8) std::array<vzlab_event, 8> evs{}; uint32_t n = 0u;
    auto push = [&](std::size_t idx, const vzlab_logic64& next) noexcept {
        if (!ssd_pins_initialized_ || !logic_eq(ssd_host_.st.pins[idx].value, next)) {
            ssd_host_.st.pins[idx].value = next;
            evs[n++] = {sim_time_ps, 0u, ++ssd_event_seq_, static_cast<vzlab_pin>(idx + 1u), VZLAB_EVENT_PIN, 0u, 0u, {next}};
        }
    };
    for (std::size_t i = 0u; i < 4u; ++i) push(i, read_pin(prim + i));
    for (std::size_t i = 0u; i < 4u; ++i) push(4u + i, read_pin(sec + i));
    ssd_pins_initialized_ = true;
    dispatch_events(ssd_.api, ssd_.instance, evs.data(), n);
}

} // namespace vzlab::worker
