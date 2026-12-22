#include "plugin/host.hpp"
#include "vzlab/combinational_rom_ext_v1.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace vzlab::plugin {
namespace {
uint32_t next_generation = 1; // One owner thread/graph; never reuse a handle generation.
ActorId actor(size_t id) { return static_cast<ActorId>(0x10000 + id); }
vzlab_logic64 external(Logic v) { return {v.bits, v.x, v.z, v.width, 0}; }
Logic internal(vzlab_logic64 v) {
    if (v.reserved || v.width < 1 || v.width > 64) throw Error("invalid public logic64");
    Logic result{v.bits, v.x_mask, v.z_mask, static_cast<uint8_t>(v.width)};
    result.validate(); return result;
}
}
Host::Host(sc_core::sc_module_name name, Session& session, uint64_t budget)
    : Host(name, [&] {
        Graph g;
        for(unsigned n=0;n<net_count;++n)g.nets.push_back(&session.net(static_cast<NetId>(n)));
        g.faulted=[&session]{return session.faulted();};
        g.fail=[&session](std::string text){session.fail(std::move(text));};
        g.diagnostic=[&session]{return session.diagnostic();};return g;
    }(), budget) {}
Host::Host(sc_core::sc_module_name name, Graph graph, uint64_t activity_budget)
    : sc_module(name), graph_(std::move(graph)), owner_(std::this_thread::get_id()), activity_budget_(activity_budget) {
    if(graph_.nets.empty() || graph_.nets.size()>128 || !graph_.faulted || !graph_.fail || !graph_.diagnostic)
        throw Error("invalid cold plugin graph");
    instances_.reserve(32);
    for(auto* pin:graph_.nets)if(!pin)throw Error("null plugin graph pin");
    SC_METHOD(wakeup); sensitive << deadline_event_; dont_initialize();
}
Host::~Host() { shutdown(); }
size_t Host::add(const std::filesystem::path& path, std::string config, std::vector<Grant> grants, Limits limits) {
    if (std::this_thread::get_id() != owner_) throw Error("plugin setup from non-owner thread");
    if (sc_core::sc_start_of_simulation_invoked() || cold_started_)
        throw Error("plugin replacement/addition requires a cold process restart");
    if (graph_.faulted()) throw Error("cannot connect to faulted session");
    if (instances_.size() == 32 || !limits.operations || limits.operations > 128 || limits.timers > 64 ||
        limits.publications > 128 || !limits.bindings || limits.bindings > 128) throw Error("invalid plugin capacity limits");
    for (size_t n = 0; n < grants.size(); ++n) {
        const auto& g = grants[n];
        if (g.name.empty() || g.name.size() > 127 || static_cast<unsigned>(g.net) >= graph_.nets.size() ||
            (g.rights & ~(VZLAB_READ | VZLAB_SUBSCRIBE | VZLAB_DRIVE)) ||
            ((g.rights & VZLAB_SUBSCRIBE) && !(g.rights & VZLAB_READ)) || g.mode > VZLAB_OPEN_DRAIN)
            throw Error("invalid plugin grant");
        for (size_t j = 0; j < n; ++j) if (grants[j].name == g.name) throw Error("duplicate plugin grant name");
    }
    auto owned = std::make_unique<Instance>(this, instances_.size(), path);
    auto& i = *owned;
    i.grants = std::move(grants); i.limits = limits;
    i.services = {VZLAB_HEADER(vzlab_host_v1), &i, resolve, bind, read, drive, timer_set, timer_cancel, publish, extension};
    instances_.push_back(std::move(owned)); // Stable contexts survive retirement.
    try {
        vzlab_instance_v1 descriptor{VZLAB_HEADER(vzlab_instance_v1), i.id + 1, config.c_str()};
        invoke(i, Phase::create, [&] { return i.library.api().create(&i.services, &descriptor, &i.state); }, false);
        if (!i.state) throw Error("plugin create returned OK without instance");
        invoke(i, Phase::connect, [&] { return i.library.api().connect(i.state); }, false);
        // Only successful connect acquires visible rights. Initial push-pull
        // zero is a declared port setup value, never initialization of RTL state.
        for (auto& b : bindings_) if (b.active && b.owner == i.id && b.driver && b.mode == VZLAB_PUSH_PULL)
            net(b.net).drive(b.native, actor(i.id), Logic::known(0, net(b.net).read().width));
        i.connected = true;
    } catch (...) {
        rollback(i);
        if (i.state) { i.library.api().destroy(i.state); i.state = nullptr; }
        i.destroyed = true;
        throw;
    }
    return i.id;
}
void Host::invoke(Instance& i, Phase phase, const std::function<vzlab_status()>& callback, bool effects) {
    if (current_) throw Error("recursive plugin callback");
    if (activity_time_ != now_ps()) { activity_time_ = now_ps(); activity_ = 0; }
    if (phase == Phase::dispatch && ++activity_ > activity_budget_) {
        graph_.fail("zero-time plugin activity budget exceeded at " + std::to_string(now_ps()) + " ps");
        throw Error(graph_.diagnostic());
    }
    current_ = &i; phase_ = phase;
    tx_.operations = tx_.drive_count = tx_.message_count = 0;
    tx_.timers_staged = false; tx_.sequence = sequence_;
    vzlab_status status = VZLAB_E_PLUGIN;
    try { status = callback(); }
    catch (...) { current_ = nullptr; phase_ = Phase::none; graph_.fail("plugin violated no-exceptions contract"); throw Error(graph_.diagnostic()); }
    current_ = nullptr; phase_ = Phase::none;
    if (status != VZLAB_OK) {
        const char* label = phase == Phase::dispatch ? "dispatch" : phase == Phase::connect ? "connect" :
            phase == Phase::create ? "create" : phase == Phase::reset ? "reset" : phase == Phase::start ? "start" : "stop";
        auto diagnostic = std::string("plugin ") + i.library.api().identity + " " + label + " failed status " +
            std::to_string(status) + " at " + std::to_string(now_ps()) + " ps; staged effects discarded";
        if (phase != Phase::create && phase != Phase::connect) graph_.fail(diagnostic);
        throw Error(diagnostic);
    }
    if (effects) commit(i);
}
void Host::commit(Instance& i) {
    // All logical checks/capacity reservations completed in the service calls.
    // Fixed storage and immutable callback rights make commit allocation-free
    // in the host; the existing Net channel owns deferred kernel updates.
    for (size_t n = 0; n < tx_.drive_count; ++n) {
        const auto& d = tx_.drives[n];
        net(d.binding->net).drive(d.binding->native, actor(i.id), d.value);
    }
    sequence_ = tx_.sequence;
    if (tx_.timers_staged) timers_ = tx_.timers;
    for (size_t n = 0; n < tx_.message_count; ++n)
        publications_[publication_count_++] = {now_ps(), i.id, tx_.messages[n]};
    if (tx_.timers_staged) rearm();
}
std::array<Host::Timer, 64>& Host::staged_timers() {
    if (!tx_.timers_staged) { tx_.timers = timers_; tx_.timers_staged = true; }
    return tx_.timers;
}
void Host::rollback(Instance& i) {
    for (auto& b : bindings_) if (b.active && b.owner == i.id) {
        if (b.driver) net(b.net).release(b.native, actor(i.id));
        b.active = false;
    }
}
void Host::cold_start() {
    if (cold_started_) throw Error("plugin cold setup already completed");
    if (net(NetId::reset_n).binary() != 0) throw Error("plugin cold setup requires asserted RTL reset");
    cold_started_ = true;
    // Bindings are final now. Waking only on subscribed pins keeps the clock,
    // which changes most often, from running a scan that finds no event.
    sc_core::sc_spawn_options options;
    options.spawn_method();
    options.dont_initialize();
    bool subscribed = false;
    for (size_t n = 0; n < graph_.nets.size(); ++n)
        if (std::any_of(bindings_.begin(), bindings_.end(), [n](const auto& b) {
                return b.active && !b.driver && (b.rights & VZLAB_SUBSCRIBE) && static_cast<size_t>(b.net) == n; })) {
            options.set_sensitivity(&graph_.nets[n]->changed_event());
            subscribed = true;
        }
    if (subscribed) sc_core::sc_spawn([this] { pins_changed(); }, sc_core::sc_gen_unique_name("pins_changed"), &options);
    for (auto& owned : instances_) {
        auto& i = *owned;
        if (!i.connected || i.destroyed) continue;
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
    for (auto& owned : instances_) {
        auto& i = *owned;
        if (!i.started || i.stopped) continue;
        size_t count = 0;
        for (size_t n = 0; n < bindings_.size(); ++n) {
            const auto& b = bindings_[n];
            if (!b.active || b.driver || b.owner != i.id || !(b.rights & VZLAB_SUBSCRIBE) ||
                !net(b.net).changed_event().triggered()) continue;
            auto& e = events_[count++];
            e = {};
            e.time_ps = now_ps(); e.local_delta = local_delta(); e.sequence = ++sequence_;
            e.target = (uint64_t{b.generation} << 32) | (n + 1); e.kind = VZLAB_EVENT_PIN;
            e.value.logic = external(net(b.net).read());
        }
        if (count) dispatch(i, {events_.data(), count});
    }
}
uint64_t Host::next_deadline() const {
    uint64_t result = UINT64_MAX;
    for (const auto& t : timers_) if (t.active && !instances_[t.owner]->stopped &&
        t.generation == instances_[t.owner]->generation) result = std::min(result, t.deadline);
    return result;
}
void Host::rearm() {
    deadline_event_.cancel();
    const auto next = next_deadline();
    if (next != UINT64_MAX) deadline_event_.notify(sc_core::sc_time::from_value(next > now_ps() ? next - now_ps() : 0));
}
bool Host::drain_due() {
    bool activity = false;
    for (;;) {
        Timer* selected = nullptr;
        for (auto& t : timers_) if (t.active) {
            const auto& i = *instances_[t.owner];
            if (i.stopped || t.generation != i.generation) { t.active = false; ++stale_events_; continue; }
            if (t.deadline <= now_ps() && (!selected || t.deadline < selected->deadline ||
                (t.deadline == selected->deadline && t.sequence < selected->sequence))) selected = &t;
        }
        if (!selected) break;
        auto timer = *selected; selected->active = false;
        vzlab_event e{}; e.time_ps = now_ps(); e.local_delta = local_delta(); e.sequence = ++sequence_;
        e.kind = VZLAB_EVENT_TIMER; e.cookie = timer.cookie;
        dispatch(*instances_[timer.owner], {&e, 1});
        activity = true;
        // Return to the kernel after each callback: zero-delay drives settle
        // before another timer reads its committed boundary.
        break;
    }
    rearm(); return activity;
}
void Host::stop(size_t id) {
    if (std::this_thread::get_id() != owner_) throw Error("plugin stop from non-owner thread");
    if (current_) throw Error("plugin stop during callback");
    auto& i = *instances_.at(id);
    if (i.destroyed) return;
    std::string failure;
    if (i.connected && !i.stopped) {
        i.stopped = true; ++i.generation;
        // Retire storage now: a resumed pin callback may need these slots
        // inside sc_start, before the owner can call drain_due again. This
        // cleanup survives stop callback failure and counts each stale entry once.
        for (auto& t : timers_) if (t.active && t.owner == i.id) {
            t.active = false; ++stale_events_;
        }
        try { invoke(i, Phase::stop, [&] { return i.library.api().stop(i.state); }, false); }
        catch (const std::exception& e) { failure = e.what(); }
    }
    rollback(i); rearm();
    if (i.state) i.library.api().destroy(i.state);
    i.state = nullptr; i.destroyed = true;
    if (!failure.empty()) throw Error(failure);
}
void Host::shutdown() noexcept {
    for (size_t n = instances_.size(); n > 0; --n) {
        try { stop(n - 1); } catch (...) { /* Fault is retained; never resume. */ }
    }
}
size_t Host::active_bindings() const { return std::count_if(bindings_.begin(), bindings_.end(), [](const auto& b) { return b.active; }); }
uint8_t (*Host::combinational_rom() const)(uint8_t) {
    uint8_t (*lookup)(uint8_t) = nullptr;
    for (const auto& b : bindings_) {
        if (!b.active || b.net == NetId::sda) continue;
        const auto* ext = static_cast<const vzlab_combinational_rom_ext_v1*>(
            instances_[b.owner]->library.extension(VZLAB_COMBINATIONAL_ROM_EXT));
        if (!ext || ext->header.abi_major != 1 || ext->header.struct_bytes < sizeof(*ext)) return nullptr;
        if (b.driver ? b.net != NetId::rom_data : b.net != NetId::addr && b.net != NetId::reset_n) return nullptr;
        if (b.driver) lookup = ext->lookup;
    }
    return lookup;
}
size_t Host::timer_count() const {
    return std::count_if(timers_.begin(), timers_.end(), [&](const auto& t) {
        return t.active && !instances_[t.owner]->stopped && t.generation == instances_[t.owner]->generation;
    });
}
const Library& Host::library(size_t id) const { return instances_.at(id)->library; }
void* Host::instance(size_t id) const { return instances_.at(id)->state; }
vzlab_status Host::guard(Instance& i, bool connecting) const {
    if (std::this_thread::get_id() != owner_ || current_ != &i) return VZLAB_E_OWNER;
    if (graph_.faulted()) return VZLAB_E_STATE;
    if (connecting ? phase_ != Phase::connect : (phase_ != Phase::reset && phase_ != Phase::start && phase_ != Phase::dispatch))
        return VZLAB_E_STATE;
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
    if (driver ? (flags > VZLAB_OPEN_DRAIN || flags != grant->mode || !(grant->rights & VZLAB_DRIVE)) :
        (!(flags & VZLAB_READ) || (flags & ~(VZLAB_READ | VZLAB_SUBSCRIBE)) || (flags & ~grant->rights))) return VZLAB_E_RIGHTS;
    size_t used = 0;
    for (const auto& b : bindings_) if (b.active) {
        if (b.owner == i.id) ++used;
        if (driver && b.driver && b.net == grant->net && (flags == VZLAB_PUSH_PULL || b.mode == VZLAB_PUSH_PULL)) return VZLAB_E_RIGHTS;
    }
    auto free = std::find_if(bindings_.begin(), bindings_.end(), [](const auto& b) { return !b.active; });
    if (used == i.limits.bindings || free == bindings_.end() || next_generation == UINT32_MAX) return VZLAB_E_CAPACITY;
    DriverHandle native = 0;
    if (driver) native = net(grant->net).bind(actor(i.id), flags == VZLAB_OPEN_DRAIN ? DriveMode::open_drain : DriveMode::push_pull,
                                                     Logic::released(width));
    *free = {true, driver, next_generation++, driver ? uint32_t(VZLAB_DRIVE) : flags, driver ? flags : 0, i.id, grant->net, native};
    *out = (uint64_t{free->generation} << 32) | (static_cast<size_t>(free - bindings_.begin()) + 1);
    return VZLAB_OK;
}
#define VZLAB_SERVICE_BEGIN if (!context) return VZLAB_E_ARGUMENT; auto& i = *static_cast<Instance*>(context); auto& h = *i.host; try {
#define VZLAB_SERVICE_END } catch (const std::bad_alloc&) { return VZLAB_E_CAPACITY; } catch (...) { return VZLAB_E_ARGUMENT; }
vzlab_status Host::resolve(void* context, const char* name, uint32_t width, uint32_t rights, vzlab_pin* out) noexcept {
    VZLAB_SERVICE_BEGIN return h.acquire(i, name, width, rights, false, out); VZLAB_SERVICE_END
}
vzlab_status Host::bind(void* context, const char* name, uint32_t width, uint32_t mode, vzlab_driver* out) noexcept {
    VZLAB_SERVICE_BEGIN return h.acquire(i, name, width, mode, true, out); VZLAB_SERVICE_END
}
vzlab_status Host::read(void* context, vzlab_pin pin, vzlab_logic64* out) noexcept {
    VZLAB_SERVICE_BEGIN
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!out) return VZLAB_E_ARGUMENT;
    Binding* b = nullptr; if (auto s = h.validate(i, pin, false, b); s != VZLAB_OK) return s;
    *out = external(h.net(b->net).read()); return VZLAB_OK; // drives commit after the callback, so this is its entry state
    VZLAB_SERVICE_END
}
vzlab_status Host::drive(void* context, vzlab_driver driver, const vzlab_logic64* value) noexcept {
    VZLAB_SERVICE_BEGIN
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!value) return VZLAB_E_ARGUMENT;
    Binding* b = nullptr; if (auto s = h.validate(i, driver, true, b); s != VZLAB_OK) return s;
    if (value->width != h.net(b->net).read().width) return VZLAB_E_WIDTH;
    auto logic = internal(*value);
    if (b->mode == VZLAB_OPEN_DRAIN && (logic.bits || logic.x)) return VZLAB_E_ARGUMENT;
    if (!h.capacity(i)) return VZLAB_E_CAPACITY;
    h.tx_.drives[h.tx_.drive_count++] = {b, logic}; ++h.tx_.operations; return VZLAB_OK;
    VZLAB_SERVICE_END
}
vzlab_status Host::timer_set(void* context, uint64_t cookie, uint64_t delay) noexcept {
    VZLAB_SERVICE_BEGIN
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (delay >= UINT64_MAX - now_ps()) return VZLAB_E_ARGUMENT; // UINT64_MAX is the no-deadline sentinel.
    if (!h.capacity(i) || h.tx_.sequence == UINT64_MAX) return VZLAB_E_CAPACITY;
    Timer* free = nullptr; size_t count = 0;
    for (auto& t : h.staged_timers()) {
        if (!t.active && !free) free = &t;
        if (t.active && t.owner == i.id && t.generation == i.generation) {
            ++count; if (t.cookie == cookie) free = &t;
        }
    }
    if (!free || ((!free->active) && count >= i.limits.timers)) return VZLAB_E_CAPACITY;
    *free = {true, i.id, i.generation, cookie, now_ps() + delay, ++h.tx_.sequence};
    ++h.tx_.operations; return VZLAB_OK;
    VZLAB_SERVICE_END
}
vzlab_status Host::timer_cancel(void* context, uint64_t cookie) noexcept {
    VZLAB_SERVICE_BEGIN
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    auto& timers = h.staged_timers();
    auto found = std::find_if(timers.begin(), timers.end(), [&](const auto& t) {
        return t.active && t.owner == i.id && t.generation == i.generation && t.cookie == cookie;
    });
    if (found == timers.end()) return VZLAB_E_NOT_FOUND;
    if (!h.capacity(i)) return VZLAB_E_CAPACITY;
    found->active = false; ++h.tx_.operations; return VZLAB_OK;
    VZLAB_SERVICE_END
}
vzlab_status Host::publish(void* context, const vzlab_message* message) noexcept {
    VZLAB_SERVICE_BEGIN
    if (auto s = h.guard(i, false); s != VZLAB_OK) return s;
    if (!message || message->flags) return VZLAB_E_ARGUMENT;
    const auto used = std::count_if(h.publications_.begin(), h.publications_.begin() + h.publication_count_,
        [&](const auto& p) { return p.owner == i.id; });
    if (!h.capacity(i) || h.publication_count_ + h.tx_.message_count == h.publications_.size() ||
        static_cast<size_t>(used) + h.tx_.message_count >= i.limits.publications) return VZLAB_E_CAPACITY;
    h.tx_.messages[h.tx_.message_count++] = *message; ++h.tx_.operations; return VZLAB_OK;
    VZLAB_SERVICE_END
}
#undef VZLAB_SERVICE_BEGIN
#undef VZLAB_SERVICE_END
} // namespace vzlab::plugin
