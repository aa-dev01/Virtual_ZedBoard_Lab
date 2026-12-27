#include "plugin/host.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>

namespace vzlab::plugin {
namespace {
std::atomic<uint32_t> next_generation{1};
ActorId actor(size_t id) { return static_cast<ActorId>(0x10000 + id); }
vzlab_logic64 external(Logic v) { return {v.bits, v.x, v.z, v.width, 0}; }
Logic internal(vzlab_logic64 v) {
    if (v.reserved || v.width < 1 || v.width > 64) throw Error("invalid public logic64");
    Logic r{v.bits, v.x_mask, v.z_mask, static_cast<uint8_t>(v.width)}; r.validate(); return r;
}
}
Host::Host(sc_core::sc_module_name name, Session& session, uint64_t budget)
    : Host(name, [&] {
        Graph g;
        for (unsigned n = 0; n < net_count; ++n) g.nets.push_back(&session.net(static_cast<NetId>(n)));
        g.faulted = [&session] { return session.faulted(); };
        g.fail = [&session](std::string text) { session.fail(std::move(text)); };
        g.diagnostic = [&session] { return session.diagnostic(); };
        return g;
    }(), budget) {}
Host::Host(sc_core::sc_module_name name, Graph graph, uint64_t activity_budget)
    : sc_module(name), graph_(std::move(graph)), owner_(std::this_thread::get_id()), activity_budget_(activity_budget) {
    if (graph_.nets.empty() || graph_.nets.size() > 128 || !graph_.faulted || !graph_.fail || !graph_.diagnostic)
        throw Error("invalid cold plugin graph");
    for (auto* pin : graph_.nets) if (!pin) throw Error("null plugin graph pin");
    instances_.reserve(32);
    invalidate_rom_cache();
    SC_METHOD(wakeup); sensitive << deadline_event_; dont_initialize();
}
void Host::before_end_of_elaboration() {
    std::array<bool, 128> sub{}; bool any = false;
    for (const auto& b : bindings_) if (b.active && !b.driver && (b.rights & VZLAB_SUBSCRIBE)) { sub[static_cast<unsigned>(b.net)] = any = true; }
    if (!any) return;
    SC_METHOD(pins_changed);
    for (size_t n = 0; n < graph_.nets.size(); ++n) if (sub[n]) sensitive << graph_.nets[n]->changed_event();
    dont_initialize();
}
Host::~Host() { shutdown(); }
size_t Host::add(const std::filesystem::path& path, std::string config, std::vector<Grant> grants, Limits limits) {
    if (std::this_thread::get_id() != owner_) throw Error("plugin setup from non-owner thread");
    if (sc_core::sc_start_of_simulation_invoked() || cold_started_) throw Error("plugin replacement/addition requires a cold process restart");
    if (graph_.faulted()) throw Error("cannot connect to faulted session");
    if (instances_.size() == 32 || !limits.operations || limits.operations > 128 || limits.timers > 64 ||
        limits.publications > 128 || !limits.bindings || limits.bindings > 128) throw Error("invalid plugin capacity limits");
    for (size_t n = 0; n < grants.size(); ++n) {
        const auto& g = grants[n];
        if (g.name.empty() || g.name.size() > 127 || static_cast<unsigned>(g.net) >= graph_.nets.size() ||
            (g.rights & ~(VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE)) ||
            ((g.rights & VZLAB_SUBSCRIBE) && !(g.rights & VZLAB_READ)) || g.mode > VZLAB_OPEN_DRAIN) throw Error("invalid plugin grant");
        for (size_t j = 0; j < n; ++j) if (grants[j].name == g.name) throw Error("duplicate plugin grant name");
    }
    auto owned = std::make_unique<Instance>(this, instances_.size(), path);
    auto& i = *owned; i.grants = std::move(grants); i.limits = limits;
    for (const auto& g : i.grants) if (g.rights & VZLAB_READ) {
        const auto idx = static_cast<uint8_t>(g.net);
        if (std::find(i.readable_nets.begin(), i.readable_nets.end(), idx) == i.readable_nets.end()) i.readable_nets.push_back(idx);
    }
    i.services = {VZLAB_HEADER(vzlab_host_v1), &i, resolve, bind, read, drive, timer_set, timer_cancel, publish, extension};
    instances_.push_back(std::move(owned));
    try {
        vzlab_instance_v1 desc{VZLAB_HEADER(vzlab_instance_v1), i.id + 1, config.c_str()};
        invoke(i, Phase::create, [&] { return i.library.api().create(&i.services, &desc, &i.state); }, false);
        if (!i.state) throw Error("plugin create returned OK without instance");
        invoke(i, Phase::connect, [&] { return i.library.api().connect(i.state); }, false);
        for (auto& b : bindings_) if (b.active && b.owner == i.id && b.driver && b.mode == VZLAB_PUSH_PULL)
            net(b.net).drive(b.native, actor(i.id), Logic::known(0, net(b.net).read().width));
        i.connected = true;
    } catch (...) {
        rollback(i);
        if (i.state) { i.library.api().destroy(i.state); i.state = nullptr; }
        i.destroyed = true; throw;
    }
    return i.id;
}
void Host::invoke(Instance& i, Phase phase, const std::function<vzlab_status()>& cb, bool effects) {
    if (current_) throw Error("recursive plugin callback");
    if (activity_time_ != now_ps()) { activity_time_ = now_ps(); activity_ = 0; }
    if (phase == Phase::dispatch && ++activity_ > activity_budget_) {
        graph_.fail("zero-time plugin activity budget exceeded at " + std::to_string(now_ps()) + " ps");
        throw Error(graph_.diagnostic());
    }
    current_ = &i; phase_ = phase; tx_.operations = tx_.drive_count = tx_.message_count = 0; tx_.timers_dirty = false; tx_.sequence = sequence_;
    if (phase != Phase::create && phase != Phase::connect)
        for (uint8_t idx : i.readable_nets) tx_.reads[idx] = graph_.nets[idx]->read();
    vzlab_status status = VZLAB_E_PLUGIN;
    try { status = cb(); }
    catch (...) { current_ = nullptr; phase_ = Phase::none; graph_.fail("plugin violated no-exceptions contract"); throw Error(graph_.diagnostic()); }
    current_ = nullptr; phase_ = Phase::none;
    if (status != VZLAB_OK) {
        const char* lbl = phase == Phase::dispatch ? "dispatch" : phase == Phase::connect ? "connect" :
            phase == Phase::create ? "create" : phase == Phase::reset ? "reset" : phase == Phase::start ? "start" : "stop";
        auto diag = std::string("plugin ") + i.library.api().identity + " " + lbl + " failed status " +
                    std::to_string(status) + " at " + std::to_string(now_ps()) + " ps; staged effects discarded";
        if (phase != Phase::create && phase != Phase::connect) graph_.fail(diag);
        throw Error(diag);
    }
    if (effects) commit(i);
}
void Host::commit(Instance& i) {
    for (size_t n = 0; n < tx_.drive_count; ++n) net(tx_.drives[n].binding->net).drive(tx_.drives[n].binding->native, actor(i.id), tx_.drives[n].value);
    sequence_ = tx_.sequence;
    for (size_t n = 0; n < tx_.message_count; ++n) publications_[publication_count_++] = {now_ps(), i.id, tx_.messages[n]};
    if (tx_.timers_dirty) { timers_ = tx_.timers; rearm(); }
}
void Host::rollback(Instance& i) {
    for (auto& b : bindings_) if (b.active && b.owner == i.id) { if (b.driver) net(b.net).release(b.native, actor(i.id)); b.active = false; }
}
void Host::cold_start() {
    if (cold_started_) throw Error("plugin cold setup already completed");
    if (net(NetId::reset_n).binary() != 0) throw Error("plugin cold setup requires asserted RTL reset");
    invalidate_rom_cache();
    cold_started_ = true;
    for (auto& owned : instances_) {
        auto& i = *owned; if (!i.connected || i.destroyed) continue;
        invoke(i, Phase::reset, [&] { return i.library.api().reset(i.state); }, true);
        invoke(i, Phase::start, [&] { return i.library.api().start(i.state); }, true);
        i.started = true;
    }
}
void Host::dispatch(Instance& i, std::span<const vzlab_event> events) {
    vzlab_batch_v1 batch{VZLAB_HEADER(vzlab_batch_v1), events.data(), static_cast<uint32_t>(events.size()), sizeof(vzlab_event)};
    invoke(i, Phase::dispatch, [&] { return i.library.api().dispatch(i.state, &batch); }, true);
}
void Host::pins_changed() {
    if (graph_.faulted()) return;
    std::array<vzlab_event, 128> events;
    for (auto& owned : instances_) {
        auto& i = *owned; if (!i.started || i.stopped) continue;
        size_t count = 0;
        for (size_t n = 0; n < bindings_.size(); ++n) {
            const auto& b = bindings_[n];
            if (!b.active || b.driver || b.owner != i.id || !(b.rights & VZLAB_SUBSCRIBE) || !net(b.net).changed_event().triggered()) continue;
            events[count++] = {now_ps(), local_delta(), ++sequence_, (uint64_t{b.generation} << 32) | (n + 1),
                               VZLAB_EVENT_PIN, 0, 0, {external(net(b.net).read())}};
        }
        if (count) dispatch(i, {events.data(), count});
    }
}
uint64_t Host::scan_next_deadline() const {
    uint64_t r = UINT64_MAX;
    for (const auto& t : timers_)
        if (t.active && !instances_[t.owner]->stopped && t.generation == instances_[t.owner]->generation) r = std::min(r, t.deadline);
    return r;
}
uint64_t Host::next_deadline() const { return has_active_timers_ ? scan_next_deadline() : UINT64_MAX; }
void Host::rearm() {
    deadline_event_.cancel();
    const auto next = scan_next_deadline();
    has_active_timers_ = (next != UINT64_MAX);
    if (has_active_timers_) deadline_event_.notify(sc_core::sc_time::from_value(next > now_ps() ? next - now_ps() : 0));
}
bool Host::drain_due() {
    if (!has_active_timers_) return false;
    bool activity = false;
    Timer* sel = nullptr;
    for (auto& t : timers_) if (t.active) {
        const auto& i = *instances_[t.owner];
        if (i.stopped || t.generation != i.generation) { t.active = false; ++stale_events_; continue; }
        if (t.deadline <= now_ps() && (!sel || t.deadline < sel->deadline || (t.deadline == sel->deadline && t.sequence < sel->sequence))) sel = &t;
    }
    if (sel) {
        auto tm = *sel; sel->active = false;
        vzlab_event e{now_ps(), local_delta(), ++sequence_, 0, VZLAB_EVENT_TIMER, 0, tm.cookie, {}};
        dispatch(*instances_[tm.owner], {&e, 1});
        activity = true;
    }
    rearm();
    return activity;
}
void Host::stop(size_t id) {
    if (std::this_thread::get_id() != owner_) throw Error("plugin stop from non-owner thread");
    if (current_) throw Error("plugin stop during callback");
    auto& i = *instances_.at(id); if (i.destroyed) return;
    std::string failure;
    if (i.connected && !i.stopped) {
        i.stopped = true; ++i.generation;
        for (auto& t : timers_) if (t.active && t.owner == i.id) { t.active = false; ++stale_events_; }
        try { invoke(i, Phase::stop, [&] { return i.library.api().stop(i.state); }, false); }
        catch (const std::exception& e) { failure = e.what(); }
    }
    rollback(i); rearm(); invalidate_rom_cache();
    if (i.state) i.library.api().destroy(i.state);
    i.state = nullptr; i.destroyed = true;
    if (!failure.empty()) throw Error(failure);
}
void Host::shutdown() noexcept {
    invalidate_rom_cache();
    for (size_t n = instances_.size(); n > 0; --n) try { stop(n - 1); } catch (...) {}
}
bool Host::direct_batch_compatible(bool builtin_rom) const noexcept {
    if (!cold_started_ || current_ != nullptr || has_active_timers_) return false;
    auto is_const_net = [](NetId n) noexcept {
        return n == NetId::reset_n || n == NetId::stimulus || n == NetId::pull_low ||
               n == NetId::switches || n == NetId::buttons || n == NetId::sda;
    };
    auto is_forbidden_drive = [](NetId n) noexcept {
        return n == NetId::addr || n == NetId::rom_data || n == NetId::external_ff ||
               n == NetId::clk || n == NetId::skew_clk;
    };
    size_t rom_count = 0u;
    for (const auto& owned : instances_) {
        const auto& i = *owned;
        if (!i.started || i.stopped || i.destroyed) continue;
        size_t sub_count = 0u, drv_count = 0u;
        bool sub_only_addr = true, drv_only_rom_pp = true, all_subs_const = true, any_forbidden_drv = false;
        for (const auto& b : bindings_) {
            if (!b.active || b.owner != i.id) continue;
            if (b.driver) {
                ++drv_count;
                if (b.net != NetId::rom_data || b.mode != VZLAB_PUSH_PULL) drv_only_rom_pp = false;
                if (is_forbidden_drive(b.net)) any_forbidden_drv = true;
            } else if (b.rights & VZLAB_SUBSCRIBE) {
                ++sub_count;
                if (b.net != NetId::addr) sub_only_addr = false;
                if (!is_const_net(b.net)) all_subs_const = false;
            }
        }
        const bool is_rom = !builtin_rom &&
                            std::strcmp(i.library.api().identity, "vzlab.sample.rom/1") == 0 &&
                            sub_count == 1u && sub_only_addr && drv_count == 1u && drv_only_rom_pp;
        if (is_rom) {
            if (++rom_count > 1u) return false;
            continue;
        }
        if (all_subs_const && !any_forbidden_drv) continue;
        return false;
    }
    return true;
}
bool Host::has_rom_plugin() const noexcept {
    if (!cold_started_) return false;
    for (const auto& owned : instances_) {
        const auto& i = *owned;
        if (!i.started || i.stopped || i.destroyed) continue;
        if (std::strcmp(i.library.api().identity, "vzlab.sample.rom/1") != 0) continue;
        size_t sub_count = 0u, drv_count = 0u;
        bool ok = true;
        for (const auto& b : bindings_) {
            if (!b.active || b.owner != i.id) continue;
            if (b.driver) { ++drv_count; if (b.net != NetId::rom_data || b.mode != VZLAB_PUSH_PULL) ok = false; }
            else if (b.rights & VZLAB_SUBSCRIBE) { ++sub_count; if (b.net != NetId::addr) ok = false; }
        }
        if (ok && sub_count == 1u && drv_count == 1u) return true;
    }
    return false;
}
bool Host::probe_rom_output_miss(uint8_t addr, uint8_t reset_n, uint64_t time_ps, uint8_t& out) {
    if (std::this_thread::get_id() != owner_ || current_ != nullptr || graph_.faulted() || !cold_started_) return false;
    if (!rom_instance_) {
        for (auto& owned : instances_) {
            auto& i = *owned;
            if (!i.started || i.stopped || i.destroyed) continue;
            if (std::strcmp(i.library.api().identity, "vzlab.sample.rom/1") != 0) continue;
            size_t sub_count = 0u, drv_count = 0u;
            uint64_t addr_handle = 0u;
            bool ok = true;
            for (size_t n = 0; n < bindings_.size(); ++n) {
                const auto& b = bindings_[n];
                if (!b.active || b.owner != i.id) continue;
                if (b.driver) { ++drv_count; if (b.net != NetId::rom_data || b.mode != VZLAB_PUSH_PULL) ok = false; }
                else if (b.rights & VZLAB_SUBSCRIBE) {
                    ++sub_count;
                    if (b.net != NetId::addr) ok = false;
                    else addr_handle = (uint64_t{b.generation} << 32) | (n + 1u);
                }
            }
            if (ok && sub_count == 1u && drv_count == 1u && addr_handle != 0u) {
                if (rom_instance_) { rom_instance_ = nullptr; rom_addr_handle_ = 0u; return false; }
                rom_instance_ = &i;
                rom_addr_handle_ = addr_handle;
            }
        }
        if (!rom_instance_) return false;
    }
    auto& i = *rom_instance_;
    current_ = &i;
    phase_ = Phase::dispatch;
    tx_.operations = tx_.drive_count = tx_.message_count = 0u;
    tx_.timers_dirty = false;
    tx_.sequence = sequence_;
    const Logic addr_logic = Logic::known(addr, 8u);
    for (uint8_t idx : i.readable_nets) {
        if (idx == static_cast<uint8_t>(NetId::addr)) tx_.reads[idx] = addr_logic;
        else if (idx == static_cast<uint8_t>(NetId::reset_n)) tx_.reads[idx] = Logic::known(reset_n & 1u, 1u);
        else tx_.reads[idx] = graph_.nets[idx]->read();
    }
    vzlab_event ev{time_ps, 0u, sequence_ + 1u, rom_addr_handle_, VZLAB_EVENT_PIN, 0u, 0u, {external(addr_logic)}};
    vzlab_batch_v1 batch{VZLAB_HEADER(vzlab_batch_v1), &ev, 1u, sizeof(vzlab_event)};
    vzlab_status status = VZLAB_E_PLUGIN;
    try { status = i.library.api().dispatch(i.state, &batch); }
    catch (...) { current_ = nullptr; phase_ = Phase::none; return false; }
    current_ = nullptr;
    phase_ = Phase::none;
    if (status != VZLAB_OK || tx_.drive_count != 1u || tx_.message_count != 0u || tx_.timers_dirty) return false;
    const auto& drv = tx_.drives[0];
    if (!drv.binding || drv.binding->net != NetId::rom_data || drv.value.width != 8u || drv.value.x || drv.value.z) return false;
    out = static_cast<uint8_t>(drv.value.bits & 0xFFu);
    rom_cache_[addr] = out;
    return true;
}
size_t Host::active_bindings() const { return std::count_if(bindings_.begin(), bindings_.end(), [](const auto& b) { return b.active; }); }
size_t Host::timer_count() const {
    return !has_active_timers_ ? 0 : std::count_if(timers_.begin(), timers_.end(), [&](const auto& t) {
        return t.active && !instances_[t.owner]->stopped && t.generation == instances_[t.owner]->generation;
    });
}
const Library& Host::library(size_t id) const { return instances_.at(id)->library; }
void* Host::instance(size_t id) const { return instances_.at(id)->state; }
vzlab_status Host::guard(Instance& i, bool connecting) const {
    if (std::this_thread::get_id() != owner_ || current_ != &i) return VZLAB_E_OWNER;
    if (graph_.faulted()) return VZLAB_E_STATE;
    if (connecting ? phase_ != Phase::connect : (phase_ != Phase::reset && phase_ != Phase::start && phase_ != Phase::dispatch)) return VZLAB_E_STATE;
    return VZLAB_OK;
}
bool Host::capacity(const Instance& i) const { return tx_.operations < i.limits.operations; }
vzlab_status Host::validate(Instance& i, uint64_t handle, bool driver, Binding*& out) const {
    const auto slot = static_cast<uint32_t>(handle);
    if (!slot || slot > bindings_.size()) return VZLAB_E_HANDLE;
    auto& b = const_cast<Binding&>(bindings_[slot - 1]);
    if (!b.active || b.generation != static_cast<uint32_t>(handle >> 32)) return VZLAB_E_STALE;
    if (b.owner != i.id) return VZLAB_E_OWNER;
    if (b.driver != driver || (!driver && !(b.rights & VZLAB_READ))) return VZLAB_E_RIGHTS;
    out = &b; return VZLAB_OK;
}
vzlab_status Host::acquire(Instance& i, const char* name, uint32_t width, uint32_t flags, bool driver, uint64_t* out) {
    if (auto s = guard(i, true); s != VZLAB_OK) return s;
    if (!name || !out || strnlen(name, 128) == 128) return VZLAB_E_ARGUMENT;
    auto grant = std::find_if(i.grants.begin(), i.grants.end(), [&](const auto& g) { return g.name == name; });
    if (grant == i.grants.end()) return VZLAB_E_NOT_FOUND;
    if (width != net(grant->net).read().width) return VZLAB_E_WIDTH;
    if (driver ? (flags > VZLAB_OPEN_DRAIN || flags != grant->mode || !(grant->rights & VZLAB_DRIVE))
               : (!(flags & VZLAB_READ) || (flags & ~(VZLAB_READ | VZLAB_SUBSCRIBE)) || (flags & ~grant->rights))) return VZLAB_E_RIGHTS;
    size_t used = 0;
    for (const auto& b : bindings_) if (b.active) {
        if (b.owner == i.id) ++used;
        if (driver && b.driver && b.net == grant->net && (flags == VZLAB_PUSH_PULL || b.mode == VZLAB_PUSH_PULL)) return VZLAB_E_RIGHTS;
    }
    auto free = std::find_if(bindings_.begin(), bindings_.end(), [](const auto& b) { return !b.active; });
    if (used == i.limits.bindings || free == bindings_.end()) return VZLAB_E_CAPACITY;
    uint32_t gen = next_generation.load(std::memory_order_relaxed);
    do { if (gen == UINT32_MAX) return VZLAB_E_CAPACITY; }
    while (!next_generation.compare_exchange_weak(gen, gen + 1u, std::memory_order_relaxed));
    DriverHandle native = driver ? net(grant->net).bind(actor(i.id), flags == VZLAB_OPEN_DRAIN ? DriveMode::open_drain : DriveMode::push_pull, Logic::released(width)) : 0;
    *free = {true, driver, gen, driver ? uint32_t(VZLAB_DRIVE) : flags, driver ? flags : 0, i.id, grant->net, native};
    *out = (uint64_t{free->generation} << 32) | (static_cast<size_t>(free - bindings_.begin()) + 1);
    return VZLAB_OK;
}
#define VZ_SVC_B if (!context) return VZLAB_E_ARGUMENT; auto& i = *static_cast<Instance*>(context); auto& h = *i.host; try {
#define VZ_SVC_E } catch (const std::bad_alloc&) { return VZLAB_E_CAPACITY; } catch (...) { return VZLAB_E_ARGUMENT; }
vzlab_status Host::resolve(void* context, const char* name, uint32_t w, uint32_t r, vzlab_pin* out) noexcept { VZ_SVC_B return h.acquire(i, name, w, r, false, out); VZ_SVC_E }
vzlab_status Host::bind(void* context, const char* name, uint32_t w, uint32_t m, vzlab_driver* out) noexcept { VZ_SVC_B return h.acquire(i, name, w, m, true, out); VZ_SVC_E }
vzlab_status Host::read(void* context, vzlab_pin pin, vzlab_logic64* out) noexcept {
    VZ_SVC_B
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!out) return VZLAB_E_ARGUMENT;
    Binding* b = nullptr; if (auto s = h.validate(i, pin, false, b); s != VZLAB_OK) return s;
    *out = external(h.tx_.reads[static_cast<unsigned>(b->net)]); return VZLAB_OK;
    VZ_SVC_E
}
vzlab_status Host::drive(void* context, vzlab_driver drv, const vzlab_logic64* val) noexcept {
    VZ_SVC_B
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!val) return VZLAB_E_ARGUMENT;
    Binding* b = nullptr; if (auto s = h.validate(i, drv, true, b); s != VZLAB_OK) return s;
    if (val->width != h.net(b->net).read().width) return VZLAB_E_WIDTH;
    auto logic = internal(*val);
    if (b->mode == VZLAB_OPEN_DRAIN && (logic.bits || logic.x)) return VZLAB_E_ARGUMENT;
    if (!h.capacity(i)) return VZLAB_E_CAPACITY;
    h.tx_.drives[h.tx_.drive_count++] = {b, logic}; ++h.tx_.operations; return VZLAB_OK;
    VZ_SVC_E
}
vzlab_status Host::timer_set(void* context, uint64_t cookie, uint64_t delay) noexcept {
    VZ_SVC_B
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (delay >= UINT64_MAX - now_ps()) return VZLAB_E_ARGUMENT;
    if (!h.capacity(i) || h.tx_.sequence == UINT64_MAX) return VZLAB_E_CAPACITY;
    if (!h.tx_.timers_dirty) { h.tx_.timers = h.timers_; h.tx_.timers_dirty = true; }
    Timer* free = nullptr; size_t count = 0;
    for (auto& t : h.tx_.timers) {
        if (!t.active && !free) free = &t;
        if (t.active && t.owner == i.id && t.generation == i.generation) { ++count; if (t.cookie == cookie) free = &t; }
    }
    if (!free || (!free->active && count >= i.limits.timers)) return VZLAB_E_CAPACITY;
    *free = {true, i.id, i.generation, cookie, now_ps() + delay, ++h.tx_.sequence};
    ++h.tx_.operations; return VZLAB_OK;
    VZ_SVC_E
}
vzlab_status Host::timer_cancel(void* context, uint64_t cookie) noexcept {
    VZ_SVC_B
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!h.tx_.timers_dirty && !h.has_active_timers_) return VZLAB_E_NOT_FOUND;
    const auto& src = h.tx_.timers_dirty ? h.tx_.timers : h.timers_;
    auto it = std::find_if(src.begin(), src.end(), [&](const auto& t) { return t.active && t.owner == i.id && t.generation == i.generation && t.cookie == cookie; });
    if (it == src.end()) return VZLAB_E_NOT_FOUND;
    if (!h.capacity(i)) return VZLAB_E_CAPACITY;
    if (!h.tx_.timers_dirty) { h.tx_.timers = h.timers_; h.tx_.timers_dirty = true; }
    h.tx_.timers[static_cast<size_t>(it - src.begin())].active = false; ++h.tx_.operations; return VZLAB_OK;
    VZ_SVC_E
}
vzlab_status Host::publish(void* context, const vzlab_message* msg) noexcept {
    VZ_SVC_B
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!msg || msg->flags) return VZLAB_E_ARGUMENT;
    const auto used = std::count_if(h.publications_.begin(), h.publications_.begin() + h.publication_count_, [&](const auto& p) { return p.owner == i.id; });
    if (!h.capacity(i) || h.publication_count_ + h.tx_.message_count == h.publications_.size() ||
        static_cast<size_t>(used) + h.tx_.message_count >= i.limits.publications) return VZLAB_E_CAPACITY;
    h.tx_.messages[h.tx_.message_count++] = *msg; ++h.tx_.operations; return VZLAB_OK;
    VZ_SVC_E
}
#undef VZ_SVC_B
#undef VZ_SVC_E
} // namespace vzlab::plugin
