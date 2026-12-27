#pragma once
#include "plugin/loader.hpp"
#include "sim/session.hpp"
#include <array>
#include <functional>
#include <span>

namespace vzlab::plugin {
struct Grant {
    std::string name;
    NetId net;
    uint32_t rights;
    uint32_t mode{VZLAB_PUSH_PULL};
};
struct Limits { size_t operations{64}, timers{64}, publications{128}, bindings{128}; };
struct Publication { uint64_t time_ps, owner; vzlab_message message; };

class Host final : public sc_core::sc_module {
public:
    SC_HAS_PROCESS(Host);
    Host(sc_core::sc_module_name name, Session& session, uint64_t activity_budget);
    // Fixed, cold graph view; same transactional host for the ARM SPI graph.
    struct Graph {
        std::vector<Net*> nets;
        std::function<bool()> faulted;
        std::function<void(std::string)> fail;
        std::function<std::string()> diagnostic;
    };
    Host(sc_core::sc_module_name name, Graph graph, uint64_t activity_budget);
    ~Host() override;
    size_t add(const std::filesystem::path&, std::string configuration, std::vector<Grant>, Limits = {});
    void cold_start();
    void stop(size_t id);
    void shutdown() noexcept;
    uint64_t next_deadline() const;
    bool drain_due();
    size_t active_bindings() const;
    size_t timer_count() const;
    size_t stale_events() const { return stale_events_; }
    std::span<const Publication> publications() const { return {publications_.data(), publication_count_}; }
    const Library& library(size_t id) const;
    void* instance(size_t id) const;
    bool idle() const { return current_ == nullptr; }
    bool direct_batch_compatible(bool builtin_rom) const noexcept;
    bool has_rom_plugin() const noexcept;
    bool probe_rom_output(uint8_t addr, uint8_t reset_n, uint64_t time_ps, uint8_t& out) {
        const uint16_t cached = rom_cache_[addr];
        if (cached <= 0xFFu) { out = static_cast<uint8_t>(cached); return true; }
        return probe_rom_output_miss(addr, reset_n, time_ps, out);
    }
private:
    enum class Phase { none, create, connect, reset, start, dispatch, stop, destroy };
    struct Instance {
        Host* host{}; size_t id{}; uint32_t generation{1};
        Library library;
        void* state{};
        vzlab_host_v1 services{};
        std::vector<Grant> grants;
        std::vector<uint8_t> readable_nets;
        Limits limits;
        bool connected{}, started{}, stopped{}, destroyed{};
        Instance(Host* h, size_t n, const std::filesystem::path& p) : host(h), id(n), library(p) {}
    };
    struct Binding {
        bool active{}, driver{}; uint32_t generation{}, rights{}, mode{};
        size_t owner{}; NetId net{}; DriverHandle native{};
    };
    struct Timer { bool active{}; size_t owner{}; uint32_t generation{}; uint64_t cookie{}, deadline{}, sequence{}; };
    struct Drive { Binding* binding{}; Logic value; };
    struct Transaction {
        std::array<Timer, 64> timers;
        std::array<Drive, 128> drives;
        std::array<vzlab_message, 128> messages;
        std::array<Logic, 128> reads;
        size_t operations{}, drive_count{}, message_count{};
        uint64_t sequence{};
        bool timers_dirty{};
    };
    void before_end_of_elaboration() override;
    void pins_changed();
    void dispatch(Instance&, std::span<const vzlab_event>);
    void invoke(Instance&, Phase, const std::function<vzlab_status()>&, bool effects);
    void rollback(Instance&);
    void commit(Instance&);
    vzlab_status guard(Instance&, bool connecting) const;
    vzlab_status acquire(Instance&, const char*, uint32_t, uint32_t, bool, uint64_t*);
    vzlab_status validate(Instance&, uint64_t, bool driver, Binding*&) const;
    bool capacity(const Instance&) const;
    uint64_t scan_next_deadline() const;
    static vzlab_status resolve(void*, const char*, uint32_t, uint32_t, vzlab_pin*) noexcept;
    static vzlab_status bind(void*, const char*, uint32_t, uint32_t, vzlab_driver*) noexcept;
    static vzlab_status read(void*, vzlab_pin, vzlab_logic64*) noexcept;
    static vzlab_status drive(void*, vzlab_driver, const vzlab_logic64*) noexcept;
    static vzlab_status timer_set(void*, uint64_t, uint64_t) noexcept;
    static vzlab_status timer_cancel(void*, uint64_t) noexcept;
    static vzlab_status publish(void*, const vzlab_message*) noexcept;
    static const void* extension(void*, const char*) noexcept { return nullptr; }
    Graph graph_;
    Net& net(NetId id) const { return *graph_.nets.at(static_cast<unsigned>(id)); }
    std::thread::id owner_;
    uint64_t activity_budget_, activity_time_{UINT64_MAX}, activity_{}, sequence_{};
    std::vector<std::unique_ptr<Instance>> instances_;
    std::array<Binding, 128> bindings_{};
    std::array<Timer, 64> timers_{};
    std::array<Publication, 128> publications_{};
    size_t publication_count_{}, stale_events_{};
    Instance* current_{};
    Phase phase_{Phase::none};
    Transaction tx_{};
    bool cold_started_{};
    bool has_active_timers_{};
    Instance* rom_instance_{};
    uint64_t rom_addr_handle_{};
    std::array<uint16_t, 256> rom_cache_{};
    sc_core::sc_event deadline_event_;
    void invalidate_rom_cache() noexcept { rom_cache_.fill(0xFFFFu); rom_instance_ = nullptr; rom_addr_handle_ = 0u; }
    bool probe_rom_output_miss(uint8_t addr, uint8_t reset_n, uint64_t time_ps, uint8_t& out);
    void rearm();
    // A callback may arm an earlier deadline while sc_start is progressing.
    // Return to the owner; it drains clock work before admitting timer effects.
    void wakeup() { sc_core::sc_pause(); }
};
} // namespace vzlab::plugin
