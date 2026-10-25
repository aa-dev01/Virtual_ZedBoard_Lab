#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <type_traits>

namespace vzlab::ipc {
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
constexpr uint64_t magic = 0x565a4c4142495043ULL;
constexpr uint32_t version = 8; // optional ARM I2C roles8..11 and SPI roles14/15
constexpr size_t queue_size = 32, signal_count = 21, snapshot_slots = 3;
enum class Kind : uint32_t { hello=1, request, accepted, completed, session_lost };
enum class Op : uint32_t { status, inputs, pause, resume, step, advance, shutdown, restart, server_stop, sda_drive };
enum Status : int32_t { ok=0, again=-11, invalid=-22, stale=-116, lost=-32, fault=-5 };
enum State : uint32_t { paused=1, running=2, faulted=3, exited=4 };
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
struct Header {
    uint64_t magic_value{magic};
    uint32_t layout_version{version}, header_bytes{sizeof(Header)};
    uint64_t region_bytes{}, generation{}, commands_offset{}, acks_offset{}, slots_offset{};
    uint32_t slot_bytes{}, slot_count{snapshot_slots}, capacity{queue_size}, role{};
};
struct alignas(64) Region {
    Header header;
    Atomic alive, dropped;
    Ring<Message> commands, acks;
    std::array<Slot,snapshot_slots> slots;
};
bool publish(Region&,Snapshot);
bool latest(Region&,uint64_t generation,Snapshot&);
void validate(const Region&,uint64_t generation,uint32_t role);
static_assert(std::endian::native==std::endian::little);
static_assert(__atomic_always_lock_free(8,nullptr));
static_assert(sizeof(Atomic)==64 && alignof(Region)==64);
static_assert(sizeof(Message)==272 && sizeof(Value)==32 && sizeof(Header)==72);
static_assert(sizeof(UartStatus)==176 && sizeof(Snapshot)==1144 && offsetof(Snapshot,signals)==104);
static_assert(offsetof(Region,commands)%64==0 && offsetof(Region,slots)%64==0);
static_assert(std::is_trivially_copyable_v<Region> && std::is_standard_layout_v<Region>);
} // namespace vzlab::ipc
