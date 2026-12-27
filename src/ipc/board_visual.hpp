#pragma once
#include "ipc/protocol.hpp"
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <type_traits>

namespace vzlab::ipc {

inline constexpr uint64_t kBoardVisualMagic = 0x565a4c4142564953ULL;       // "VZLABVIS"
inline constexpr uint64_t kBoardVisualAttachMagic = 0x565a4c4142564154ULL; // "VZLABVAT"
inline constexpr uint32_t kBoardVisualVersion = 13u, kBoardVisualSlotCount = 3u, kBoardLedCount = 12u;
inline constexpr uint32_t kPmodPinCount = 32u, kPmodBaseNetId = 27u;
inline constexpr uint32_t kBoardVisualRoleWorker = 1u, kBoardVisualRoleClient = 2u;

inline constexpr uint32_t kVisualFlagValid = 1u << 0u, kVisualFlagPwmActive = 1u << 1u, kVisualFlagPhyValid = 1u << 2u;
inline constexpr uint32_t kVisualFlagOled0Valid = 1u << 3u, kVisualFlagOled1Valid = 1u << 4u, kVisualFlagPmodValid = 1u << 5u;
inline constexpr uint32_t kVisualFlagPmodAclValid = 1u << 6u, kVisualFlagPmodSsdValid = 1u << 7u;

inline constexpr uint8_t kPmodPortDetached = 0xFFu, kPmodPortUnchanged = 0xFEu;
inline constexpr uint8_t kPmodAclVisualFreeFall = 1u << 0u, kPmodAclVisualVibration = 1u << 1u;
inline constexpr uint8_t kPmodAclVisualShock = 1u << 2u, kPmodAclVisualInt1 = 1u << 3u, kPmodAclVisualInt2 = 1u << 4u;

struct PmodAclVisualState {
    int16_t raw_x{0}, raw_y{0}, raw_z{256}, pitch_cdeg{0}, roll_cdeg{0}, yaw_cdeg{0};
    uint8_t acl_port{kPmodPortDetached}, oled_port{kPmodPortDetached}, flags{0}, int_source{0};
    uint32_t sample_count{0}, reserved{0};
};

inline constexpr Op kOpPmodAclSet = static_cast<Op>(14u);
inline constexpr uint32_t kPmodAclCmdVersion = 1u;
inline constexpr uint32_t kPmodAclCmdFreeFall = 1u << 0u, kPmodAclCmdVibration = 1u << 1u;
inline constexpr uint32_t kPmodAclCmdShock = 1u << 2u, kPmodAclCmdKeepKinematics = 1u << 3u;
inline constexpr uint32_t kPmodAclCmdKnownMask = kPmodAclCmdFreeFall | kPmodAclCmdVibration | kPmodAclCmdShock | kPmodAclCmdKeepKinematics;

struct PmodAclCommand {
    uint32_t version{kPmodAclCmdVersion}, flags{0};
    uint8_t acl_port{kPmodPortUnchanged}, oled_port{kPmodPortUnchanged};
    uint16_t reserved0{0};
    int32_t pitch_mdeg{0}, roll_mdeg{0}, yaw_mdeg{0}, vib_amp_mg{0}, vib_freq_mhz{0}, shock_mg{0};
    uint32_t shock_dur_ms{0};
};

namespace detail {
template <Op OpCode, typename Cmd> inline void pack_diag_cmd(Message& msg, const Cmd& cmd) noexcept {
    static_assert(sizeof(Cmd) <= sizeof(Message::diagnostic));
    msg.op = OpCode; msg.value = 0u; msg.extra = 0u;
    std::memset(msg.diagnostic, 0, sizeof(msg.diagnostic));
    std::memcpy(msg.diagnostic, &cmd, sizeof(Cmd));
}
template <Op OpCode, typename Cmd> inline Message make_diag_cmd(const Cmd& cmd) noexcept {
    Message msg{}; pack_diag_cmd<OpCode>(msg, cmd); return msg;
}
template <Op OpCode, typename Cmd> inline bool unpack_diag_raw(const Message& msg, Cmd& out) noexcept {
    if (msg.op != OpCode) return false;
    std::memcpy(&out, msg.diagnostic, sizeof(Cmd));
    return true;
}
} // namespace detail

inline constexpr bool is_valid_pmod_port_cmd(uint8_t port) noexcept {
    return port <= 3u || port == kPmodPortDetached || port == kPmodPortUnchanged;
}
inline void pack_pmod_acl_set(Message& msg, const PmodAclCommand& cmd) noexcept { detail::pack_diag_cmd<kOpPmodAclSet>(msg, cmd); }
inline Message pack_pmod_acl_set(const PmodAclCommand& cmd) noexcept { return detail::make_diag_cmd<kOpPmodAclSet>(cmd); }
inline bool unpack_pmod_acl_set(const Message& msg, PmodAclCommand& out) noexcept {
    PmodAclCommand t{};
    if (!detail::unpack_diag_raw<kOpPmodAclSet>(msg, t)) return false;
    if (t.version != kPmodAclCmdVersion || (t.flags & ~kPmodAclCmdKnownMask) != 0u || t.reserved0 != 0u) return false;
    if (!is_valid_pmod_port_cmd(t.acl_port) || !is_valid_pmod_port_cmd(t.oled_port)) return false;
    if (t.acl_port <= 3u && t.oled_port <= 3u && t.acl_port == t.oled_port) return false;
    if (t.pitch_mdeg < -90000 || t.pitch_mdeg > 90000 || t.roll_mdeg < -90000 || t.roll_mdeg > 90000 ||
        t.yaw_mdeg < -180000 || t.yaw_mdeg > 180000 || t.vib_amp_mg < 0 || t.vib_amp_mg > 16000 ||
        t.vib_freq_mhz < 0 || t.vib_freq_mhz > 500000 || t.shock_mg < 0 || t.shock_mg > 16000 || t.shock_dur_ms > 5000u)
        return false;
    out = t;
    return true;
}

inline constexpr uint8_t kPmodSsdVisualValid = 1u << 0u, kPmodSsdVisualMuxActive = 1u << 1u, kPmodSsdVisualCatHigh = 1u << 2u;
struct PmodSsdVisualState {
    uint8_t port{kPmodPortDetached}, dual_port{kPmodPortDetached}, flags{0u};
    std::array<uint8_t, 2> digit_seg_mask{};
    std::array<uint8_t, 3> reserved0{};
    std::array<uint8_t, 14> seg_glow_q8{};
    std::array<uint8_t, 2> reserved1{};
};

inline constexpr Op kOpPmodSsdSet = static_cast<Op>(15u);
inline constexpr uint16_t kPmodSsdCmdVersion = 1u;
struct PmodSsdCommand {
    uint16_t version{kPmodSsdCmdVersion}, flags{0u};
    uint8_t port{kPmodPortDetached}, dual_port{kPmodPortDetached};
    std::array<uint8_t, 10> reserved{};
};

inline constexpr bool is_valid_pmod_ssd_ports(uint8_t port, uint8_t dual_port) noexcept {
    if (port == kPmodPortDetached) return dual_port == kPmodPortDetached;
    if (port > 3u) return false;
    return dual_port == kPmodPortDetached || (port == 0u && dual_port == 1u) || (port == 2u && dual_port == 3u);
}
inline void pack_pmod_ssd_set(Message& msg, const PmodSsdCommand& cmd) noexcept { detail::pack_diag_cmd<kOpPmodSsdSet>(msg, cmd); }
inline Message pack_pmod_ssd_set(const PmodSsdCommand& cmd) noexcept { return detail::make_diag_cmd<kOpPmodSsdSet>(cmd); }
inline bool unpack_pmod_ssd_set(const Message& msg, PmodSsdCommand& out) noexcept {
    PmodSsdCommand t{};
    if (!detail::unpack_diag_raw<kOpPmodSsdSet>(msg, t) || t.version != kPmodSsdCmdVersion || t.flags != 0u) return false;
    for (uint8_t b : t.reserved) if (b != 0u) return false;
    if (!is_valid_pmod_ssd_ports(t.port, t.dual_port)) return false;
    out = t;
    return true;
}

inline constexpr Op kOpSimPacingSet = static_cast<Op>(16u);
inline constexpr uint16_t kSimPacingCmdVersion = 1u;
inline constexpr uint64_t kMaxSimPacingHz = 10'000'000'000ULL;
enum class SimPacingMode : uint8_t { MaxSpeed = 0u, RealTime1x = 1u, TargetHz = 2u };
struct SimPacingCommand {
    uint16_t version{kSimPacingCmdVersion};
    uint8_t mode{static_cast<uint8_t>(SimPacingMode::MaxSpeed)}, reserved0{0u};
    uint32_t reserved1{0u};
    uint64_t target_hz{0u};
};
inline constexpr bool is_valid_sim_pacing_mode(uint8_t mode) noexcept { return mode <= static_cast<uint8_t>(SimPacingMode::TargetHz); }
inline void pack_sim_pacing_set(Message& msg, const SimPacingCommand& cmd) noexcept { detail::pack_diag_cmd<kOpSimPacingSet>(msg, cmd); }
inline Message pack_sim_pacing_set(const SimPacingCommand& cmd) noexcept { return detail::make_diag_cmd<kOpSimPacingSet>(cmd); }
inline bool unpack_sim_pacing_set(const Message& msg, SimPacingCommand& out) noexcept {
    SimPacingCommand t{};
    if (!detail::unpack_diag_raw<kOpSimPacingSet>(msg, t) || t.version != kSimPacingCmdVersion ||
        t.reserved0 != 0u || t.reserved1 != 0u || !is_valid_sim_pacing_mode(t.mode)) return false;
    if (t.mode == static_cast<uint8_t>(SimPacingMode::TargetHz) && (t.target_hz == 0u || t.target_hz > kMaxSimPacingHz)) return false;
    out = t;
    return true;
}

enum BoardLedChannel : uint32_t {
    kBoardLedLd0 = 0u, kBoardLedLd1 = 1u, kBoardLedLd2 = 2u, kBoardLedLd3 = 3u,
    kBoardLedLd4 = 4u, kBoardLedLd5 = 5u, kBoardLedLd6 = 6u, kBoardLedLd7 = 7u,
    kBoardLedPower = 8u, kBoardLedDone = 9u, kBoardLedEthLink = 10u, kBoardLedEthAct = 11u,
};
inline constexpr uint32_t visual_generation_tag(uint64_t ipc_gen) noexcept {
    const auto lo = static_cast<uint32_t>(ipc_gen);
    if (lo != 0u) return lo;
    const auto hi = static_cast<uint32_t>(ipc_gen >> 32u);
    return hi != 0u ? hi : (ipc_gen != 0u ? 1u : 0u);
}

struct OledVisualFrame {
    uint32_t frame_seq{0};
    uint8_t display_on{0}, inverted{0}, entire_on{0}, contrast{0};
    std::array<uint8_t, 512> gddram{};
};

enum PmodPinDir : uint8_t { kHiZ = 0u, kOutput = 1u, kOpenDrain = 2u, kConflict = 3u };
enum PmodPinLevel : uint8_t { kLow = 0u, kHigh = 1u, kX = 2u, kZ = 3u };
enum PmodPinFault : uint8_t { kNone = 0u, kStuck0 = 1u, kStuck1 = 2u, kOpen = 3u, kStuckX = 4u, kInvert = 5u };
struct PmodPinVisual { uint8_t direction{0}, level{0}, fault{0}, activity_q8{0}; };
inline constexpr bool operator==(const PmodPinVisual& a, const PmodPinVisual& b) noexcept {
    return a.direction == b.direction && a.level == b.level && a.fault == b.fault && a.activity_q8 == b.activity_q8;
}

struct alignas(8) BoardVisualState {
    uint64_t epoch{0}, sim_time_ps{0}, sim_cycles{0};
    uint32_t generation{0}, mode{0}, flags{0};
    uint16_t led_x_mask{0}, led_z_mask{0}, led_fault_mask{0}, reserved0{0};
    std::array<uint16_t, kBoardLedCount> led_duty_q16{};
    uint8_t phy_link_up{0}, phy_speed_code{0}, phy_full_duplex{0}, phy_activity_q8{0};
    uint64_t phy_tx_frames{0}, phy_rx_frames{0};
    std::array<OledVisualFrame, 2> oled{};
    std::array<PmodPinVisual, 32> pmod_pins{};
    PmodAclVisualState pmod_acl{};
    PmodSsdVisualState pmod_ssd{};
};

struct alignas(64) BoardVisualHeader {
    uint64_t magic_value{kBoardVisualMagic};
    uint32_t visual_version{kBoardVisualVersion}, generation{0}, role{0}, slot_count{kBoardVisualSlotCount};
    uint32_t state_bytes{static_cast<uint32_t>(sizeof(BoardVisualState))}, region_bytes{0};
    uint32_t reserved[8]{};
};
struct BoardVisualAttachRequest {
    uint64_t magic_value{kBoardVisualAttachMagic};
    uint32_t visual_version{kBoardVisualVersion}, generation{0};
};
struct BoardVisualAttachReply {
    uint64_t magic_value{kBoardVisualAttachMagic};
    uint32_t visual_version{kBoardVisualVersion}, generation{0}, status{0}, reserved{0};
};

inline constexpr std::size_t kBoardVisualStateWords = sizeof(BoardVisualState) / sizeof(uint64_t);
struct alignas(64) BoardVisualSlot {
    std::atomic<uint64_t> seq{0};
    uint8_t pad[56]{};
    std::atomic<uint64_t> words[kBoardVisualStateWords]{};
};
struct alignas(64) BoardVisualRegion {
    BoardVisualHeader header{};
    alignas(64) std::atomic<uint32_t> active_slot{0};
    std::atomic<uint64_t> published_epoch{0};
    BoardVisualSlot slots[kBoardVisualSlotCount]{};
};

static_assert(std::endian::native == std::endian::little);
static_assert(std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free);
static_assert(sizeof(std::atomic<uint64_t>) == sizeof(uint64_t) && alignof(std::atomic<uint64_t>) == alignof(uint64_t));
static_assert(sizeof(OledVisualFrame) == 520u && std::is_standard_layout_v<OledVisualFrame> && std::is_trivially_copyable_v<OledVisualFrame>);
static_assert(sizeof(PmodPinVisual) == 4u && std::is_standard_layout_v<PmodPinVisual> && std::is_trivially_copyable_v<PmodPinVisual>);
static_assert(sizeof(PmodAclVisualState) == 24u && std::is_standard_layout_v<PmodAclVisualState> && std::is_trivially_copyable_v<PmodAclVisualState>);
static_assert(sizeof(PmodAclCommand) == 40u && sizeof(PmodAclCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<PmodAclCommand> && std::is_trivially_copyable_v<PmodAclCommand>);
static_assert(sizeof(PmodSsdVisualState) == 24u && std::is_standard_layout_v<PmodSsdVisualState> && std::is_trivially_copyable_v<PmodSsdVisualState>);
static_assert(sizeof(PmodSsdCommand) == 16u && sizeof(PmodSsdCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<PmodSsdCommand> && std::is_trivially_copyable_v<PmodSsdCommand>);
static_assert(sizeof(SimPacingCommand) == 16u && sizeof(SimPacingCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<SimPacingCommand> && std::is_trivially_copyable_v<SimPacingCommand>);
static_assert(sizeof(BoardVisualState) == 1304u && alignof(BoardVisualState) == 8u);
static_assert(sizeof(BoardVisualState) % sizeof(uint64_t) == 0u && kBoardVisualStateWords == 163u);
static_assert(offsetof(BoardVisualState, generation) == 24u && offsetof(BoardVisualState, oled) == 88u);
static_assert(offsetof(BoardVisualState, pmod_pins) == 1128u && offsetof(BoardVisualState, pmod_acl) == 1256u && offsetof(BoardVisualState, pmod_ssd) == 1280u);
static_assert(std::is_standard_layout_v<BoardVisualState> && std::is_trivially_copyable_v<BoardVisualState>);
static_assert(sizeof(BoardVisualHeader) == 64u && alignof(BoardVisualHeader) == 64u);
static_assert(std::is_standard_layout_v<BoardVisualHeader> && std::is_trivially_copyable_v<BoardVisualHeader>);
static_assert(sizeof(BoardVisualAttachRequest) == 16u && std::is_standard_layout_v<BoardVisualAttachRequest> && std::is_trivially_copyable_v<BoardVisualAttachRequest>);
static_assert(sizeof(BoardVisualAttachReply) == 24u && std::is_standard_layout_v<BoardVisualAttachReply> && std::is_trivially_copyable_v<BoardVisualAttachReply>);
static_assert(std::is_standard_layout_v<BoardVisualSlot> && alignof(BoardVisualSlot) == 64u);
static_assert(offsetof(BoardVisualSlot, words) == 64u && sizeof(BoardVisualSlot) == 1408u);
static_assert(std::is_standard_layout_v<BoardVisualRegion> && alignof(BoardVisualRegion) == 64u && sizeof(BoardVisualRegion) == 4352u);
static_assert(offsetof(BoardVisualRegion, active_slot) == 64u && offsetof(BoardVisualRegion, slots) == 128u);

inline BoardVisualRegion* init_board_visual_region(void* mem, uint32_t generation, uint32_t role) noexcept {
    if (!mem) return nullptr;
    std::memset(mem, 0, sizeof(BoardVisualRegion));
    auto* r = new (mem) BoardVisualRegion{};
    r->header.generation = generation;
    r->header.role = role;
    r->header.region_bytes = static_cast<uint32_t>(sizeof(BoardVisualRegion));
    return r;
}

inline bool validate_board_visual_header(const BoardVisualHeader& h, uint32_t gen, uint32_t role) noexcept {
    return h.magic_value == kBoardVisualMagic && h.visual_version == kBoardVisualVersion && gen != 0u &&
           h.generation == gen && (role == kBoardVisualRoleWorker || role == kBoardVisualRoleClient) &&
           h.role == role && h.slot_count == kBoardVisualSlotCount &&
           h.state_bytes == sizeof(BoardVisualState) && h.region_bytes == sizeof(BoardVisualRegion);
}

inline bool visual_payload_equal(const BoardVisualState& a, const BoardVisualState& b) noexcept {
    constexpr std::size_t kOff = offsetof(BoardVisualState, generation);
    return std::memcmp(reinterpret_cast<const uint8_t*>(&a) + kOff,
                       reinterpret_cast<const uint8_t*>(&b) + kOff, sizeof(BoardVisualState) - kOff) == 0;
}

namespace detail {
inline void pack_visual_words(const BoardVisualState& state, uint64_t epoch, uint32_t gen,
                              std::array<uint64_t, kBoardVisualStateWords>& out) noexcept {
    std::memcpy(out.data(), &state, sizeof(BoardVisualState));
    auto* bytes = reinterpret_cast<uint8_t*>(out.data());
    std::memcpy(bytes + offsetof(BoardVisualState, epoch), &epoch, sizeof(epoch));
    std::memcpy(bytes + offsetof(BoardVisualState, generation), &gen, sizeof(gen));
}
inline void commit_board_visual_words(BoardVisualRegion& region, uint64_t cur_epoch, uint32_t cur_slot,
                                      const std::array<uint64_t, kBoardVisualStateWords>& next_buf) noexcept {
    const uint32_t next_slot = cur_epoch == 0u ? 0u : ((cur_slot + 1u) % kBoardVisualSlotCount);
    auto& slot = region.slots[next_slot];
    const uint64_t odd_seq = (slot.seq.load(std::memory_order_relaxed) + 1u) | 1ULL;
    slot.seq.store(odd_seq, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    for (std::size_t i = 0u; i < kBoardVisualStateWords; ++i) slot.words[i].store(next_buf[i], std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.seq.store(odd_seq + 1u, std::memory_order_release);
    region.active_slot.store(next_slot, std::memory_order_release);
    region.published_epoch.store(cur_epoch + 1u, std::memory_order_release);
}
} // namespace detail

inline bool publish_board_visual(BoardVisualRegion& region, const BoardVisualState& next, bool force = false) noexcept {
    constexpr std::size_t kStart = offsetof(BoardVisualState, generation) / sizeof(uint64_t);
    static_assert(offsetof(BoardVisualState, generation) % sizeof(uint64_t) == 0u);
    const uint64_t cur_epoch = region.published_epoch.load(std::memory_order_acquire);
    const uint32_t cur_slot = region.active_slot.load(std::memory_order_relaxed) % kBoardVisualSlotCount;
    std::array<uint64_t, kBoardVisualStateWords> next_buf;
    detail::pack_visual_words(next, cur_epoch + 1u, region.header.generation, next_buf);
    if (!force && cur_epoch > 0u) {
        const auto& prev = region.slots[cur_slot];
        bool eq = true;
        for (std::size_t i = kStart; i < kBoardVisualStateWords && eq; ++i)
            eq = (prev.words[i].load(std::memory_order_relaxed) == next_buf[i]);
        if (eq) return false;
    }
    detail::commit_board_visual_words(region, cur_epoch, cur_slot, next_buf);
    return true;
}

inline bool publish_board_visual(BoardVisualRegion& region, const BoardVisualState& candidate,
                                 BoardVisualState& cached_last, bool& has_cached, bool force = false) noexcept {
    const uint64_t cur_epoch = region.published_epoch.load(std::memory_order_acquire);
    const uint32_t gen = region.header.generation;
    if (!force && has_cached && cur_epoch > 0u && cached_last.generation == gen) {
        constexpr std::size_t kAfterGen = offsetof(BoardVisualState, generation) + sizeof(candidate.generation);
        const bool eq = candidate.generation == gen
            ? visual_payload_equal(cached_last, candidate)
            : std::memcmp(reinterpret_cast<const uint8_t*>(&cached_last) + kAfterGen,
                          reinterpret_cast<const uint8_t*>(&candidate) + kAfterGen,
                          sizeof(BoardVisualState) - kAfterGen) == 0;
        if (eq) return false;
    }
    const uint32_t cur_slot = region.active_slot.load(std::memory_order_relaxed) % kBoardVisualSlotCount;
    std::array<uint64_t, kBoardVisualStateWords> next_buf;
    detail::pack_visual_words(candidate, cur_epoch + 1u, gen, next_buf);
    detail::commit_board_visual_words(region, cur_epoch, cur_slot, next_buf);
    cached_last = candidate;
    cached_last.epoch = cur_epoch + 1u;
    cached_last.generation = gen;
    has_cached = true;
    return true;
}

inline bool read_board_visual(const BoardVisualRegion& region, BoardVisualState& out) noexcept {
    if (region.published_epoch.load(std::memory_order_acquire) == 0u) return false;
    for (unsigned attempt = 0u; attempt < 16u; ++attempt) {
        const auto& slot = region.slots[region.active_slot.load(std::memory_order_acquire) % kBoardVisualSlotCount];
        const uint64_t seq1 = slot.seq.load(std::memory_order_acquire);
        if (seq1 == 0u || (seq1 & 1ULL) != 0u) continue;
        uint64_t buf[kBoardVisualStateWords]{};
        for (std::size_t i = 0u; i < kBoardVisualStateWords; ++i) buf[i] = slot.words[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (slot.seq.load(std::memory_order_acquire) != seq1) continue;
        BoardVisualState tmp{};
        std::memcpy(&tmp, buf, sizeof(BoardVisualState));
        if (tmp.epoch == 0u || tmp.generation != region.header.generation ||
            tmp.epoch > region.published_epoch.load(std::memory_order_acquire)) continue;
        out = tmp;
        return true;
    }
    return false;
}

class PwmDutyAccumulator {
public:
    struct U128 {
        uint64_t hi{0}, lo{0};
        constexpr bool is_zero() const noexcept { return hi == 0u && lo == 0u; }
        constexpr void add(uint64_t v) noexcept { const uint64_t n = lo + v; if (n < lo) ++hi; lo = n; }
        constexpr void shr(unsigned bits) noexcept {
            if (!bits) return;
            if (bits >= 128u) { hi = lo = 0u; return; }
            if (bits >= 64u) { lo = hi >> (bits - 64u); hi = 0u; return; }
            lo = (lo >> bits) | (hi << (64u - bits)); hi >>= bits;
        }
        constexpr unsigned bit_width() const noexcept {
            return hi ? 64u + static_cast<unsigned>(std::bit_width(hi)) : static_cast<unsigned>(std::bit_width(lo));
        }
        constexpr bool ge(const U128& o) const noexcept { return hi > o.hi || (hi == o.hi && lo >= o.lo); }
    };
    void reset() noexcept { total_ps_ = {}; high_ps_.fill({}); }
    void accumulate(uint64_t dt_ps, uint16_t on_mask) noexcept {
        if (!dt_ps) return;
        total_ps_.add(dt_ps);
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch) if ((on_mask >> ch) & 1u) high_ps_[ch].add(dt_ps);
    }
    void sample(uint64_t dt_ps, uint16_t on_mask) noexcept { accumulate(dt_ps, on_mask); }
    void accumulate_bulk(uint64_t total_dt_ps, const std::array<uint64_t, kBoardLedCount>& high_dt_ps) noexcept {
        if (!total_dt_ps) return;
        total_ps_.add(total_dt_ps);
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch)
            if (high_dt_ps[ch]) high_ps_[ch].add(high_dt_ps[ch] > total_dt_ps ? total_dt_ps : high_dt_ps[ch]);
    }
    static uint16_t ratio_q16_u128(U128 high_ps, U128 total_ps) noexcept {
        if (total_ps.is_zero() || high_ps.is_zero()) return 0u;
        if (high_ps.ge(total_ps)) return 65535u;
        const unsigned w = total_ps.bit_width(), sh = w > 47u ? w - 47u : 0u;
        high_ps.shr(sh); total_ps.shr(sh);
        if (!total_ps.lo) return 0u;
        const uint64_t q = (high_ps.lo * 65535ULL + total_ps.lo / 2ULL) / total_ps.lo;
        return static_cast<uint16_t>(q > 65535ULL ? 65535ULL : q);
    }
    static uint16_t ratio_q16(uint64_t hi, uint64_t tot) noexcept { return ratio_q16_u128({0u, hi}, {0u, tot}); }
    std::array<uint16_t, kBoardLedCount> compute_duty_q16(uint16_t fallback_mask = 0u) const noexcept {
        std::array<uint16_t, kBoardLedCount> out{};
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch)
            out[ch] = total_ps_.is_zero() ? (((fallback_mask >> ch) & 1u) ? 65535u : 0u) : ratio_q16_u128(high_ps_[ch], total_ps_);
        return out;
    }
    std::array<uint16_t, kBoardLedCount> consume_window_q16(uint16_t fallback_mask = 0u) noexcept {
        const auto d = compute_duty_q16(fallback_mask); reset(); return d;
    }
    uint64_t total_ps() const noexcept { return total_ps_.hi ? UINT64_MAX : total_ps_.lo; }
    uint64_t high_ps(uint32_t ch) const noexcept { return ch < kBoardLedCount ? (high_ps_[ch].hi ? UINT64_MAX : high_ps_[ch].lo) : 0u; }
private:
    U128 total_ps_{};
    std::array<U128, kBoardLedCount> high_ps_{};
};

struct GemNonTapTxCounter {
    bool prev_tgo{false}, prev_comp{false};
    bool sample(bool tgo, bool comp) noexcept {
        const bool fire = (tgo && !prev_tgo) || (!tgo && !prev_tgo && comp && !prev_comp);
        prev_tgo = tgo; prev_comp = comp;
        return fire;
    }
};

class PmodPinActivityTracker {
public:
    void reset() noexcept { prev_level_.fill(0u); prev_fault_.fill(0u); activity_q8_.fill(0u); initialized_ = false; }
    void update(std::array<PmodPinVisual, kPmodPinCount>& pins, bool progressed, uint32_t toggled_mask = 0u) noexcept {
        for (std::size_t i = 0u; i < kPmodPinCount; ++i) {
            if (!initialized_) {
                prev_level_[i] = pins[i].level; prev_fault_[i] = pins[i].fault; activity_q8_[i] = 0u;
            } else if (((toggled_mask >> i) & 1u) || pins[i].level != prev_level_[i] || pins[i].fault != prev_fault_[i]) {
                activity_q8_[i] = 255u; prev_level_[i] = pins[i].level; prev_fault_[i] = pins[i].fault;
            } else if (progressed && activity_q8_[i] > 0u) {
                activity_q8_[i] = activity_q8_[i] >= 32u ? static_cast<uint8_t>((unsigned{activity_q8_[i]} * 3u) / 4u) : 0u;
            }
            pins[i].activity_q8 = activity_q8_[i];
        }
        initialized_ = true;
    }
    uint8_t activity(std::size_t i) const noexcept { return i < kPmodPinCount ? activity_q8_[i] : 0u; }
private:
    std::array<uint8_t, kPmodPinCount> prev_level_{}, prev_fault_{}, activity_q8_{};
    bool initialized_{false};
};

namespace detail {
inline constexpr std::array<uint8_t, 5> oled_glyph_5x7(char c) noexcept {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - ('a' - 'A'));
    struct Entry { char ch; std::array<uint8_t, 5> cols; };
    constexpr Entry kTbl[] = {
        {' ', {0x00,0x00,0x00,0x00,0x00}}, {'0', {0x3E,0x51,0x49,0x45,0x3E}}, {'1', {0x00,0x42,0x7F,0x40,0x00}},
        {'2', {0x42,0x61,0x51,0x49,0x46}}, {'3', {0x21,0x41,0x45,0x4B,0x31}}, {'4', {0x18,0x14,0x12,0x7F,0x10}},
        {'5', {0x27,0x45,0x45,0x45,0x39}}, {'6', {0x3C,0x4A,0x49,0x49,0x30}}, {'7', {0x01,0x71,0x09,0x05,0x03}},
        {'8', {0x36,0x49,0x49,0x49,0x36}}, {'9', {0x06,0x49,0x49,0x29,0x1E}}, {'A', {0x7E,0x11,0x11,0x11,0x7E}},
        {'B', {0x7F,0x49,0x49,0x49,0x36}}, {'C', {0x3E,0x41,0x41,0x41,0x22}}, {'D', {0x7F,0x41,0x41,0x22,0x1C}},
        {'E', {0x7F,0x49,0x49,0x49,0x41}}, {'F', {0x7F,0x09,0x09,0x09,0x01}}, {'G', {0x3E,0x41,0x49,0x49,0x7A}},
        {'H', {0x7F,0x08,0x08,0x08,0x7F}}, {'I', {0x00,0x41,0x7F,0x41,0x00}}, {'J', {0x20,0x40,0x41,0x3F,0x01}},
        {'K', {0x7F,0x08,0x14,0x22,0x41}}, {'L', {0x7F,0x40,0x40,0x40,0x40}}, {'M', {0x7F,0x02,0x0C,0x02,0x7F}},
        {'N', {0x7F,0x04,0x08,0x10,0x7F}}, {'O', {0x3E,0x41,0x41,0x41,0x3E}}, {'P', {0x7F,0x09,0x09,0x09,0x06}},
        {'Q', {0x3E,0x41,0x51,0x21,0x5E}}, {'R', {0x7F,0x09,0x19,0x29,0x46}}, {'S', {0x46,0x49,0x49,0x49,0x31}},
        {'T', {0x01,0x01,0x7F,0x01,0x01}}, {'U', {0x3F,0x40,0x40,0x40,0x3F}}, {'V', {0x1F,0x20,0x40,0x20,0x1F}},
        {'W', {0x3F,0x40,0x38,0x40,0x3F}}, {'X', {0x63,0x14,0x08,0x14,0x63}}, {'Y', {0x07,0x08,0x70,0x08,0x07}},
        {'Z', {0x61,0x51,0x49,0x45,0x43}}, {':', {0x00,0x36,0x36,0x00,0x00}}, {'.', {0x00,0x60,0x60,0x00,0x00}},
        {'-', {0x08,0x08,0x08,0x08,0x08}}, {'/', {0x20,0x10,0x08,0x04,0x02}}, {'%', {0x23,0x13,0x08,0x64,0x62}},
        {'#', {0x14,0x7F,0x14,0x7F,0x14}}, {'[', {0x00,0x7F,0x41,0x41,0x00}}, {']', {0x00,0x41,0x41,0x7F,0x00}},
        {'|', {0x00,0x00,0x7F,0x00,0x00}}, {'+', {0x08,0x08,0x3E,0x08,0x08}}, {'_', {0x40,0x40,0x40,0x40,0x40}},
        {'!', {0x00,0x00,0x5F,0x00,0x00}}, {'=', {0x14,0x14,0x14,0x14,0x14}},
    };
    for (const auto& e : kTbl) if (e.ch == c) return e.cols;
    return {0x2A, 0x14, 0x2A, 0x14, 0x2A};
}
inline void oled_draw_text_page(std::array<uint8_t, 512>& gddram, uint32_t page, const char* text) noexcept {
    if (page >= 4u || !text) return;
    const std::size_t base = static_cast<std::size_t>(page) * 128u;
    for (std::size_t x = 1u; *text && x + 5u <= 128u; ++text, x += 6u) {
        const auto g = oled_glyph_5x7(*text);
        std::memcpy(&gddram[base + x], g.data(), 5u);
    }
}
} // namespace detail

struct Disp1StatusInput {
    uint32_t mode{0}, state{1};
    uint64_t cycles{0};
    uint8_t switches{0}, leds{0}, buttons{0}, phy_link_up{0}, phy_speed_code{0};
    std::array<uint16_t, 8> led_duty_q16{};
    uint8_t display_on{1}, inverted{0}, entire_on{0}, contrast{0xCFu};
};

inline bool render_worker_disp1_oled(OledVisualFrame& frame, const Disp1StatusInput& in) noexcept {
    OledVisualFrame next{};
    next.display_on = in.display_on; next.inverted = in.inverted; next.entire_on = in.entire_on; next.contrast = in.contrast;
    const char* st = in.state == 2u ? "RUN" : (in.state == 3u ? "FLT" : (in.state == 4u ? "EXT" : "PAU"));
    const char* eth = !in.phy_link_up ? "--" : (in.phy_speed_code >= 2u ? "1G" : (in.phy_speed_code == 1u ? "100M" : "10M"));
    char row[32]{};
    std::snprintf(row, sizeof(row), "%s %s CYC:%08llu", in.mode ? "ARM" : "PL ", st, static_cast<unsigned long long>(in.cycles % 100000000ULL));
    detail::oled_draw_text_page(next.gddram, 0u, row);
    std::snprintf(row, sizeof(row), "SW:0X%02X  LD:0X%02X", unsigned{in.switches}, unsigned{in.leds});
    detail::oled_draw_text_page(next.gddram, 1u, row);
    std::snprintf(row, sizeof(row), "BTN:%c%c%c%c%c ETH:%s", (in.buttons & 1u) ? 'C' : '.', (in.buttons & 16u) ? 'U' : '.',
                  (in.buttons & 2u) ? 'D' : '.', (in.buttons & 4u) ? 'L' : '.', (in.buttons & 8u) ? 'R' : '.', eth);
    detail::oled_draw_text_page(next.gddram, 2u, row);
    for (uint32_t slot = 0u; slot < 8u; ++slot) {
        const uint16_t duty = in.led_duty_q16[7u - slot];
        uint8_t bits = 0x80u;
        if (duty > 0u) {
            const uint32_t h = std::min<uint32_t>(8u, static_cast<uint32_t>(1u + (uint64_t{duty} * 7ULL + 32767ULL) / 65535ULL));
            bits = static_cast<uint8_t>((0xFFu << (8u - h)) & 0xFFu);
        }
        std::memset(&next.gddram[3u * 128u + slot * 16u + 2u], bits, 12u);
    }
    if (frame.frame_seq && frame.display_on == next.display_on && frame.inverted == next.inverted &&
        frame.entire_on == next.entire_on && frame.contrast == next.contrast && frame.gddram == next.gddram) return false;
    next.frame_seq = frame.frame_seq + 1u;
    frame = next;
    return true;
}

} // namespace vzlab::ipc
