#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace vzlab::ipc {
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
constexpr uint64_t magic = 0x565a4c4142495043ULL;
constexpr uint32_t version = 10; // Phase 4C composable session manifests & pin/protocol fault injection
constexpr size_t queue_size = 32, signal_count = 21, snapshot_slots = 3;
enum class Kind : uint32_t { hello=1, request, accepted, completed, session_lost };
enum class Op : uint32_t { status, inputs, pause, resume, step, advance, shutdown, restart, server_stop, sda_drive, analyzer_configure, analyzer_control, fault_inject, fault_clear };
enum Status : int32_t { ok=0, again=-11, invalid=-22, stale=-116, lost=-32, fault=-5 };
enum State : uint32_t { paused=1, running=2, faulted=3, exited=4 };
enum class FaultKind : uint32_t {
    none = 0,
    stuck_0 = 1,
    stuck_1 = 2,
    force_x = 3,
    open_z = 4,
    invert = 5
};
struct FaultConfig {
    uint32_t net_id{};
    FaultKind kind{FaultKind::none};
    uint64_t bit_mask{0xFFFFFFFFFFFFFFFFULL};
};
inline constexpr std::string_view fault_kind_name(FaultKind k) noexcept {
    switch (k) {
    case FaultKind::none: return "none";
    case FaultKind::stuck_0: return "stuck_0";
    case FaultKind::stuck_1: return "stuck_1";
    case FaultKind::force_x: return "force_x";
    case FaultKind::open_z: return "open_z";
    case FaultKind::invert: return "invert";
    }
    return "unknown";
}
struct Message {
    uint64_t magic_value{magic};
    uint32_t layout_version{version};
    Kind kind{Kind::request};
    uint64_t generation{}, request_id{}, command_id{};
    Op op{Op::status};
    int32_t status{};
    // request.value/extra are operation arguments. A worker completion's value
    // is its snapshot publication serial; boundary alone cannot identify a
    // pause/fault/mode publication that leaves physical time unchanged.
    uint64_t value{}, extra{}, time_ps{}, boundary{};
    char diagnostic[192]{};
};
struct Value { uint64_t bits{}, x{}, z{}; uint32_t width{}, reserved{}; };
struct UartStatus {
    uint64_t generation{},input_accepted{},input_forwarded{},input_discarded{},input_pending{};
    uint64_t output_observed{},output_forwarded{},output_dropped{},output_pending{};
    uint32_t state{},reserved{}; // 0 disabled, 1 live, 2 closed; forwarded != consumed
    char endpoint[96]{};
};
struct Snapshot {
    uint64_t generation{}, serial{}, time_ps{}, delta{}, boundary{}, worker_pid{};
    uint64_t dropped{}, cycles{}, wall_ns{}, telemetry{};
    uint32_t state{State::paused}, sda_o{}, sda_oe{}, mode{}; // 0=PL-only, 1=ARM/PL, 2=single-A9 managed DMA, 3=dual-A9 managed DMA
    uint64_t qemu_pid{};
    std::array<Value, signal_count> signals{};
    char diagnostic[192]{};
    UartStatus uart{};
};
inline unsigned configured_cpus(const Snapshot& s){return s.mode==3?2:s.mode?1:0;}

constexpr size_t analyzer_capacity = 8192;
constexpr size_t analyzer_max_nets = 32;
enum class TriggerKind : uint32_t { none=0, rising_edge=1, falling_edge=2, any_edge=3, value_eq=4, has_unknown_x=5, has_high_z=6 };
enum class AnalyzerState : uint32_t { disarmed=0, freerun=1, armed=2, triggered=3, captured=4 };
enum class AnalyzerSubop : uint32_t { disarm=0, arm=1, clear=2, freerun=3 };
enum EventFlags : uint32_t { event_flag_none=0, event_flag_trigger_hit=1u<<0 };

struct TriggerConfig {
    TriggerKind kind{TriggerKind::none};
    uint32_t net_id{};
    uint64_t mask{1};
    uint64_t expected{1};
    uint32_t qual_enabled{};
    uint32_t qual_net_id{};
    uint64_t qual_mask{1};
    uint64_t qual_expected{1};
    uint32_t post_trigger_limit{4096};
    uint32_t channel_mask{0xFFFFFFFFu};
    uint32_t pause_on_trigger{};
    uint32_t reserved{};
};
static_assert(sizeof(TriggerConfig) == 64);

struct AnalyzerStatus {
    AnalyzerState state{AnalyzerState::disarmed};
    uint32_t pause_triggered{};
    uint64_t status_seq{};
    uint64_t config_epoch{};
    uint64_t total_events{};
    uint64_t written_events{};
    uint64_t overwritten_events{};
    uint64_t dropped_after_freeze{};
    uint64_t trigger_sequence{};
    uint64_t trigger_time_ps{};
    uint64_t trigger_delta{};
    uint32_t trigger_net_id{};
    uint32_t trigger_hit{};
    TriggerConfig active_config{};
    uint32_t active_fault_mask{};
    uint32_t fault_generation{};
    std::array<uint8_t, 32> net_fault_kind{};
    std::array<uint64_t, 32> net_fault_mask{};
};
static_assert(sizeof(AnalyzerStatus) == 448);

struct alignas(64) EventSlot {
    uint64_t write_seq{};
    uint64_t time_ps{};
    uint64_t local_delta{};
    uint64_t sequence{};
    uint32_t net_id{};
    uint32_t flags{};
    Value value{};
    uint8_t pad[56]{};
};
static_assert(sizeof(EventSlot) == 128 && alignof(EventSlot) == 64);

// Qualified Linux x86-64 process-shared atomics, not C++ process-local locks.
struct alignas(64) Atomic { uint64_t value{}; };
inline uint64_t load(const Atomic& a) { return __atomic_load_n(&a.value,__ATOMIC_ACQUIRE); }
inline void store(Atomic& a,uint64_t v) { __atomic_store_n(&a.value,v,__ATOMIC_RELEASE); }
inline bool claim(Atomic& a,uint64_t from,uint64_t to) {
    return __atomic_compare_exchange_n(&a.value,&from,to,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
template<class T> struct Ring { Atomic head, tail; std::array<T,queue_size> records{}; };
template<class T> bool full(const Ring<T>& q) {
    const auto used=load(q.head)-load(q.tail);
    if(used>queue_size) throw Error("corrupt SPSC counters");
    return used==queue_size;
}
template<class T> bool push(Ring<T>& q,const T& value) {
    const auto head=load(q.head), used=head-load(q.tail);
    if(used>queue_size) throw Error("corrupt SPSC counters");
    if(used==queue_size) return false;
    q.records[head%queue_size]=value; store(q.head,head+1); return true;
}
template<class T> bool pop(Ring<T>& q,T& value) {
    const auto tail=load(q.tail), used=load(q.head)-tail;
    if(used>queue_size) throw Error("corrupt SPSC counters");
    if(!used) return false;
    value=q.records[tail%queue_size]; store(q.tail,tail+1); return true;
}
enum SlotState : uint64_t { free_slot=0, writing=1, ready=2, reading=3 };
struct alignas(64) Slot { Atomic ownership; Snapshot value; };

struct alignas(64) AnalyzerStatusSlot {
    Atomic ownership;
    AnalyzerStatus value{};
};
static_assert(sizeof(AnalyzerStatusSlot) == 512 && alignof(AnalyzerStatusSlot) == 64);

struct alignas(64) AnalyzerRegion {
    Atomic write_cursor;
    std::array<AnalyzerStatusSlot, snapshot_slots> status_slots{};
    std::array<EventSlot, analyzer_capacity> events{};
};

struct Header {
    uint64_t magic_value{magic};
    uint32_t layout_version{version}, header_bytes{sizeof(Header)};
    uint64_t region_bytes{}, generation{}, commands_offset{}, acks_offset{}, slots_offset{}, analyzer_offset{};
    uint32_t slot_bytes{}, slot_count{snapshot_slots}, capacity{queue_size}, role{};
};
struct alignas(64) Region {
    Header header;
    Atomic alive, dropped;
    Ring<Message> commands, acks;
    std::array<Slot,snapshot_slots> slots;
    AnalyzerRegion analyzer;
};
bool publish(Region&,Snapshot);
bool latest(Region&,uint64_t generation,Snapshot&);
void validate(const Region&,uint64_t generation,uint32_t role);

inline void pack_analyzer_configure(Message& msg, const TriggerConfig& cfg) {
    msg.op = Op::analyzer_configure;
    msg.value = static_cast<uint64_t>(cfg.kind) | (static_cast<uint64_t>(cfg.net_id) << 32);
    msg.extra = cfg.mask;
    msg.time_ps = cfg.expected;
    msg.boundary = static_cast<uint64_t>(cfg.post_trigger_limit) | (static_cast<uint64_t>(cfg.channel_mask) << 32);
    std::memcpy(msg.diagnostic, &cfg, sizeof(TriggerConfig));
}
inline TriggerConfig unpack_analyzer_configure(const Message& msg) {
    TriggerConfig cfg{};
    std::memcpy(&cfg, msg.diagnostic, sizeof(TriggerConfig));
    return cfg;
}
inline void pack_analyzer_control(Message& msg, AnalyzerSubop subop, uint32_t channel_mask = 0xFFFFFFFFu) {
    msg.op = Op::analyzer_control;
    msg.value = static_cast<uint64_t>(subop);
    msg.extra = channel_mask;
}
inline Message pack_analyzer_control(AnalyzerSubop subop, uint32_t channel_mask = 0xFFFFFFFFu) {
    Message msg{};
    pack_analyzer_control(msg, subop, channel_mask);
    return msg;
}
inline Message pack_analyzer_configure(const TriggerConfig& cfg) {
    Message msg{};
    pack_analyzer_configure(msg, cfg);
    return msg;
}
inline std::pair<AnalyzerSubop, uint32_t> unpack_analyzer_control(const Message& msg) {
    return {static_cast<AnalyzerSubop>(msg.value), static_cast<uint32_t>(msg.extra)};
}
inline void clear_analyzer_events(Region& r) {
    store(r.analyzer.write_cursor, 0);
    for (auto& slot : r.analyzer.events) {
        __atomic_store_n(&slot.write_seq, 0, __ATOMIC_RELEASE);
    }
}
inline void pack_fault_inject(Message& msg, const FaultConfig& cfg) {
    msg.op = Op::fault_inject;
    msg.value = static_cast<uint64_t>(cfg.kind) | (static_cast<uint64_t>(cfg.net_id) << 32);
    msg.extra = cfg.bit_mask;
    std::memcpy(msg.diagnostic, &cfg, sizeof(FaultConfig));
}
inline Message pack_fault_inject(const FaultConfig& cfg) {
    Message msg{};
    pack_fault_inject(msg, cfg);
    return msg;
}
inline FaultConfig unpack_fault_inject(const Message& msg) {
    FaultConfig cfg{};
    cfg.net_id = static_cast<uint32_t>(msg.value >> 32);
    cfg.kind = static_cast<FaultKind>(static_cast<uint32_t>(msg.value));
    cfg.bit_mask = msg.extra;
    return cfg;
}
inline void pack_fault_clear(Message& msg, uint32_t net_id = 0xFFFFFFFFu) {
    msg.op = Op::fault_clear;
    msg.value = net_id;
}
inline Message pack_fault_clear(uint32_t net_id = 0xFFFFFFFFu) {
    Message msg{};
    pack_fault_clear(msg, net_id);
    return msg;
}
inline uint32_t unpack_fault_clear(const Message& msg) {
    return static_cast<uint32_t>(msg.value);
}

static_assert(std::endian::native==std::endian::little);
static_assert(__atomic_always_lock_free(8,nullptr));
static_assert(sizeof(Atomic)==64 && alignof(Region)==64);
static_assert(sizeof(Message)==272 && sizeof(Value)==32 && sizeof(Header)==80);
static_assert(sizeof(UartStatus)==176 && sizeof(Snapshot)==1144 && offsetof(Snapshot,signals)==104);
static_assert(offsetof(Region,commands)%64==0 && offsetof(Region,slots)%64==0 && offsetof(Region,analyzer)%64==0);
static_assert(std::is_trivially_copyable_v<Region> && std::is_standard_layout_v<Region>);
} // namespace vzlab::ipc
