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
inline constexpr uint32_t kBoardVisualVersion = 13u;
inline constexpr uint32_t kBoardVisualSlotCount = 3u;
inline constexpr uint32_t kBoardLedCount = 12u;
inline constexpr uint32_t kPmodPinCount = 32u;
inline constexpr uint32_t kPmodBaseNetId = 27u;

inline constexpr uint32_t kBoardVisualRoleWorker = 1u;
inline constexpr uint32_t kBoardVisualRoleClient = 2u;

inline constexpr uint32_t kVisualFlagValid = 1u << 0u;
inline constexpr uint32_t kVisualFlagPwmActive = 1u << 1u;
inline constexpr uint32_t kVisualFlagPhyValid = 1u << 2u;
inline constexpr uint32_t kVisualFlagOled0Valid = 1u << 3u;
inline constexpr uint32_t kVisualFlagOled1Valid = 1u << 4u;
inline constexpr uint32_t kVisualFlagPmodValid = 1u << 5u;
inline constexpr uint32_t kVisualFlagPmodAclValid = 1u << 6u;
inline constexpr uint32_t kVisualFlagPmodSsdValid = 1u << 7u;

inline constexpr uint8_t kPmodPortDetached = 0xFFu;
inline constexpr uint8_t kPmodPortUnchanged = 0xFEu;

inline constexpr uint8_t kPmodAclVisualFreeFall = 1u << 0u;
inline constexpr uint8_t kPmodAclVisualVibration = 1u << 1u;
inline constexpr uint8_t kPmodAclVisualShock = 1u << 2u;
inline constexpr uint8_t kPmodAclVisualInt1 = 1u << 3u;
inline constexpr uint8_t kPmodAclVisualInt2 = 1u << 4u;

struct PmodAclVisualState {
    int16_t raw_x{0};
    int16_t raw_y{0};
    int16_t raw_z{256};
    int16_t pitch_cdeg{0};
    int16_t roll_cdeg{0};
    int16_t yaw_cdeg{0};
    uint8_t acl_port{kPmodPortDetached};
    uint8_t oled_port{kPmodPortDetached};
    uint8_t flags{0};
    uint8_t int_source{0};
    uint32_t sample_count{0};
    uint32_t reserved{0};
};

inline constexpr Op kOpPmodAclSet = static_cast<Op>(14u);

inline constexpr uint32_t kPmodAclCmdVersion = 1u;
inline constexpr uint32_t kPmodAclCmdFreeFall = 1u << 0u;
inline constexpr uint32_t kPmodAclCmdVibration = 1u << 1u;
inline constexpr uint32_t kPmodAclCmdShock = 1u << 2u;
inline constexpr uint32_t kPmodAclCmdKeepKinematics = 1u << 3u;
inline constexpr uint32_t kPmodAclCmdKnownMask =
    kPmodAclCmdFreeFall | kPmodAclCmdVibration | kPmodAclCmdShock | kPmodAclCmdKeepKinematics;

struct PmodAclCommand {
    uint32_t version{kPmodAclCmdVersion};
    uint32_t flags{0};
    uint8_t acl_port{kPmodPortUnchanged};  // 0..3 (JA..JD), 0xFF detach, 0xFE unchanged
    uint8_t oled_port{kPmodPortUnchanged}; // 0..3 (JA..JD), 0xFF detach, 0xFE unchanged
    uint16_t reserved0{0};
    int32_t pitch_mdeg{0};   // [-90000, +90000]
    int32_t roll_mdeg{0};    // [-90000, +90000]
    int32_t yaw_mdeg{0};     // [-180000, +180000]
    int32_t vib_amp_mg{0};   // [0, 16000]
    int32_t vib_freq_mhz{0}; // [0, 500000]
    int32_t shock_mg{0};     // [0, 16000]
    uint32_t shock_dur_ms{0};// [0, 5000]
};

namespace detail {
template <Op OpCode, typename Cmd>
inline void pack_diag_cmd(Message& msg, const Cmd& cmd) noexcept {
    static_assert(sizeof(Cmd) <= sizeof(Message::diagnostic));
    msg.op = OpCode;
    msg.value = 0u;
    msg.extra = 0u;
    std::memset(msg.diagnostic, 0, sizeof(msg.diagnostic));
    std::memcpy(msg.diagnostic, &cmd, sizeof(Cmd));
}
template <Op OpCode, typename Cmd>
inline Message make_diag_cmd(const Cmd& cmd) noexcept {
    Message msg{};
    pack_diag_cmd<OpCode>(msg, cmd);
    return msg;
}
template <Op OpCode, typename Cmd>
inline bool unpack_diag_raw(const Message& msg, Cmd& out) noexcept {
    if (msg.op != OpCode) return false;
    std::memcpy(&out, msg.diagnostic, sizeof(Cmd));
    return true;
}
} // namespace detail

inline constexpr bool is_valid_pmod_port_cmd(uint8_t port) noexcept {
    return port <= 3u || port == kPmodPortDetached || port == kPmodPortUnchanged;
}

inline void pack_pmod_acl_set(Message& msg, const PmodAclCommand& cmd) noexcept {
    detail::pack_diag_cmd<kOpPmodAclSet>(msg, cmd);
}
inline Message pack_pmod_acl_set(const PmodAclCommand& cmd) noexcept {
    return detail::make_diag_cmd<kOpPmodAclSet>(cmd);
}

inline bool unpack_pmod_acl_set(const Message& msg, PmodAclCommand& out) noexcept {
    PmodAclCommand tmp{};
    if (!detail::unpack_diag_raw<kOpPmodAclSet>(msg, tmp)) return false;
    if (tmp.version != kPmodAclCmdVersion || (tmp.flags & ~kPmodAclCmdKnownMask) != 0u || tmp.reserved0 != 0u) return false;
    if (!is_valid_pmod_port_cmd(tmp.acl_port) || !is_valid_pmod_port_cmd(tmp.oled_port)) return false;
    if (tmp.acl_port <= 3u && tmp.oled_port <= 3u && tmp.acl_port == tmp.oled_port) return false;
    if (tmp.pitch_mdeg < -90000 || tmp.pitch_mdeg > 90000 || tmp.roll_mdeg < -90000 || tmp.roll_mdeg > 90000 ||
        tmp.yaw_mdeg < -180000 || tmp.yaw_mdeg > 180000) return false;
    if (tmp.vib_amp_mg < 0 || tmp.vib_amp_mg > 16000 || tmp.vib_freq_mhz < 0 || tmp.vib_freq_mhz > 500000 ||
        tmp.shock_mg < 0 || tmp.shock_mg > 16000 || tmp.shock_dur_ms > 5000u) return false;
    out = tmp;
    return true;
}

inline constexpr uint8_t kPmodSsdVisualValid = 1u << 0u;
inline constexpr uint8_t kPmodSsdVisualMuxActive = 1u << 1u;
inline constexpr uint8_t kPmodSsdVisualCatHigh = 1u << 2u;

struct PmodSsdVisualState {
    uint8_t port{kPmodPortDetached};
    uint8_t dual_port{kPmodPortDetached};
    uint8_t flags{0u};
    std::array<uint8_t, 2> digit_seg_mask{};
    std::array<uint8_t, 3> reserved0{};
    std::array<uint8_t, 14> seg_glow_q8{};
    std::array<uint8_t, 2> reserved1{};
};

inline constexpr Op kOpPmodSsdSet = static_cast<Op>(15u);
inline constexpr uint16_t kPmodSsdCmdVersion = 1u;

struct PmodSsdCommand {
    uint16_t version{kPmodSsdCmdVersion};
    uint16_t flags{0u};
    uint8_t port{kPmodPortDetached};
    uint8_t dual_port{kPmodPortDetached};
    std::array<uint8_t, 10> reserved{};
};

inline constexpr bool is_valid_pmod_ssd_ports(uint8_t port, uint8_t dual_port) noexcept {
    if (port == kPmodPortDetached) return dual_port == kPmodPortDetached;
    if (port > 3u) return false;
    if (dual_port == kPmodPortDetached) return true;
    return (port == 0u && dual_port == 1u) || (port == 2u && dual_port == 3u);
}

inline void pack_pmod_ssd_set(Message& msg, const PmodSsdCommand& cmd) noexcept {
    detail::pack_diag_cmd<kOpPmodSsdSet>(msg, cmd);
}
inline Message pack_pmod_ssd_set(const PmodSsdCommand& cmd) noexcept {
    return detail::make_diag_cmd<kOpPmodSsdSet>(cmd);
}

inline bool unpack_pmod_ssd_set(const Message& msg, PmodSsdCommand& out) noexcept {
    PmodSsdCommand tmp{};
    if (!detail::unpack_diag_raw<kOpPmodSsdSet>(msg, tmp)) return false;
    if (tmp.version != kPmodSsdCmdVersion || tmp.flags != 0u) return false;
    for (uint8_t b : tmp.reserved) {
        if (b != 0u) return false;
    }
    if (!is_valid_pmod_ssd_ports(tmp.port, tmp.dual_port)) return false;
    out = tmp;
    return true;
}

inline constexpr Op kOpSimPacingSet = static_cast<Op>(16u);
inline constexpr uint16_t kSimPacingCmdVersion = 1u;
inline constexpr uint64_t kMaxSimPacingHz = 10'000'000'000ULL;

enum class SimPacingMode : uint8_t {
    MaxSpeed = 0u,
    RealTime1x = 1u,
    TargetHz = 2u,
};

struct SimPacingCommand {
    uint16_t version{kSimPacingCmdVersion};
    uint8_t mode{static_cast<uint8_t>(SimPacingMode::MaxSpeed)};
    uint8_t reserved0{0u};
    uint32_t reserved1{0u};
    uint64_t target_hz{0u};
};

inline constexpr bool is_valid_sim_pacing_mode(uint8_t mode) noexcept {
    return mode <= static_cast<uint8_t>(SimPacingMode::TargetHz);
}

inline void pack_sim_pacing_set(Message& msg, const SimPacingCommand& cmd) noexcept {
    detail::pack_diag_cmd<kOpSimPacingSet>(msg, cmd);
}
inline Message pack_sim_pacing_set(const SimPacingCommand& cmd) noexcept {
    return detail::make_diag_cmd<kOpSimPacingSet>(cmd);
}

inline bool unpack_sim_pacing_set(const Message& msg, SimPacingCommand& out) noexcept {
    SimPacingCommand tmp{};
    if (!detail::unpack_diag_raw<kOpSimPacingSet>(msg, tmp)) return false;
    if (tmp.version != kSimPacingCmdVersion || tmp.reserved0 != 0u || tmp.reserved1 != 0u) return false;
    if (!is_valid_sim_pacing_mode(tmp.mode)) return false;
    if (tmp.mode == static_cast<uint8_t>(SimPacingMode::TargetHz) &&
        (tmp.target_hz == 0u || tmp.target_hz > kMaxSimPacingHz)) {
        return false;
    }
    out = tmp;
    return true;
}

// Canonical 12-LED channel order verified against src/bench/3d/board_model.hpp (EmissiveIdx)
// and src/bench/3d/scene.hpp:
//   0..7 = LD0..LD7 (user PL LEDs, net 18 bits 0..7)
//   8    = LD13 POWER (3V3_PG, matches EmissiveIdx::kEmissivePower)
//   9    = LD12 DONE (matches EmissiveIdx::kEmissiveDone)
//   10   = ETH_LINK (matches EmissiveIdx::kEmissiveEthLink)
//   11   = ETH_ACT (matches EmissiveIdx::kEmissiveEthAct)
enum BoardLedChannel : uint32_t {
    kBoardLedLd0 = 0u,
    kBoardLedLd1 = 1u,
    kBoardLedLd2 = 2u,
    kBoardLedLd3 = 3u,
    kBoardLedLd4 = 4u,
    kBoardLedLd5 = 5u,
    kBoardLedLd6 = 6u,
    kBoardLedLd7 = 7u,
    kBoardLedPower = 8u,
    kBoardLedDone = 9u,
    kBoardLedEthLink = 10u,
    kBoardLedEthAct = 11u,
};

inline constexpr uint32_t visual_generation_tag(uint64_t ipc_generation) noexcept {
    const uint32_t lo = static_cast<uint32_t>(ipc_generation);
    if (lo != 0u) {
        return lo;
    }
    const uint32_t hi = static_cast<uint32_t>(ipc_generation >> 32u);
    return hi != 0u ? hi : (ipc_generation != 0u ? 1u : 0u);
}

struct OledVisualFrame {
    uint32_t frame_seq{0};
    uint8_t display_on{0};
    uint8_t inverted{0};
    uint8_t entire_on{0};
    uint8_t contrast{0};
    std::array<uint8_t, 512> gddram{};
};

enum PmodPinDir : uint8_t {
    kHiZ = 0u,
    kOutput = 1u,
    kOpenDrain = 2u,
    kConflict = 3u,
};

enum PmodPinLevel : uint8_t {
    kLow = 0u,
    kHigh = 1u,
    kX = 2u,
    kZ = 3u,
};

enum PmodPinFault : uint8_t {
    kNone = 0u,
    kStuck0 = 1u,
    kStuck1 = 2u,
    kOpen = 3u,
    kStuckX = 4u,
    kInvert = 5u,
};

struct PmodPinVisual {
    uint8_t direction{0};
    uint8_t level{0};
    uint8_t fault{0};
    uint8_t activity_q8{0};
};

inline constexpr bool operator==(const PmodPinVisual& a, const PmodPinVisual& b) noexcept {
    return a.direction == b.direction &&
           a.level == b.level &&
           a.fault == b.fault &&
           a.activity_q8 == b.activity_q8;
}

struct alignas(8) BoardVisualState {
    uint64_t epoch{0};
    uint64_t sim_time_ps{0};
    uint64_t sim_cycles{0};
    uint32_t generation{0};
    uint32_t mode{0};
    uint32_t flags{0};
    uint16_t led_x_mask{0};
    uint16_t led_z_mask{0};
    uint16_t led_fault_mask{0};
    uint16_t reserved0{0};
    std::array<uint16_t, kBoardLedCount> led_duty_q16{};
    uint8_t phy_link_up{0};
    uint8_t phy_speed_code{0};
    uint8_t phy_full_duplex{0};
    uint8_t phy_activity_q8{0};
    uint64_t phy_tx_frames{0};
    uint64_t phy_rx_frames{0};
    std::array<OledVisualFrame, 2> oled{};
    std::array<PmodPinVisual, 32> pmod_pins{};
    PmodAclVisualState pmod_acl{};
    PmodSsdVisualState pmod_ssd{};
};

struct alignas(64) BoardVisualHeader {
    uint64_t magic_value{kBoardVisualMagic};
    uint32_t visual_version{kBoardVisualVersion};
    uint32_t generation{0};
    uint32_t role{0};
    uint32_t slot_count{kBoardVisualSlotCount};
    uint32_t state_bytes{static_cast<uint32_t>(sizeof(BoardVisualState))};
    uint32_t region_bytes{0};
    uint32_t reserved[8]{};
};

struct BoardVisualAttachRequest {
    uint64_t magic_value{kBoardVisualAttachMagic};
    uint32_t visual_version{kBoardVisualVersion};
    uint32_t generation{0};
};

struct BoardVisualAttachReply {
    uint64_t magic_value{kBoardVisualAttachMagic};
    uint32_t visual_version{kBoardVisualVersion};
    uint32_t generation{0};
    uint32_t status{0};
    uint32_t reserved{0};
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
static_assert(std::atomic<uint64_t>::is_always_lock_free);
static_assert(std::atomic<uint32_t>::is_always_lock_free);
static_assert(sizeof(std::atomic<uint64_t>) == sizeof(uint64_t) && alignof(std::atomic<uint64_t>) == alignof(uint64_t));
static_assert(sizeof(OledVisualFrame) == 520u);
static_assert(std::is_standard_layout_v<OledVisualFrame> && std::is_trivially_copyable_v<OledVisualFrame>);
static_assert(sizeof(PmodPinVisual) == 4u);
static_assert(std::is_standard_layout_v<PmodPinVisual> && std::is_trivially_copyable_v<PmodPinVisual>);
static_assert(sizeof(PmodAclVisualState) == 24u);
static_assert(std::is_standard_layout_v<PmodAclVisualState> && std::is_trivially_copyable_v<PmodAclVisualState>);
static_assert(sizeof(PmodAclCommand) == 40u && sizeof(PmodAclCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<PmodAclCommand> && std::is_trivially_copyable_v<PmodAclCommand>);
static_assert(sizeof(PmodSsdVisualState) == 24u);
static_assert(std::is_standard_layout_v<PmodSsdVisualState> && std::is_trivially_copyable_v<PmodSsdVisualState>);
static_assert(sizeof(PmodSsdCommand) == 16u && sizeof(PmodSsdCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<PmodSsdCommand> && std::is_trivially_copyable_v<PmodSsdCommand>);
static_assert(sizeof(SimPacingCommand) == 16u && sizeof(SimPacingCommand) <= sizeof(Message::diagnostic));
static_assert(std::is_standard_layout_v<SimPacingCommand> && std::is_trivially_copyable_v<SimPacingCommand>);
static_assert(sizeof(BoardVisualState) == 1304u && alignof(BoardVisualState) == 8u);
static_assert(sizeof(BoardVisualState) % sizeof(uint64_t) == 0u && kBoardVisualStateWords == 163u);
static_assert(offsetof(BoardVisualState, generation) == 24u);
static_assert(offsetof(BoardVisualState, oled) == 88u);
static_assert(offsetof(BoardVisualState, pmod_pins) == 1128u);
static_assert(offsetof(BoardVisualState, pmod_acl) == 1256u);
static_assert(offsetof(BoardVisualState, pmod_ssd) == 1280u);
static_assert(std::is_standard_layout_v<BoardVisualState> && std::is_trivially_copyable_v<BoardVisualState>);
static_assert(sizeof(BoardVisualHeader) == 64u && alignof(BoardVisualHeader) == 64u);
static_assert(std::is_standard_layout_v<BoardVisualHeader> && std::is_trivially_copyable_v<BoardVisualHeader>);
static_assert(sizeof(BoardVisualAttachRequest) == 16u);
static_assert(std::is_standard_layout_v<BoardVisualAttachRequest> && std::is_trivially_copyable_v<BoardVisualAttachRequest>);
static_assert(sizeof(BoardVisualAttachReply) == 24u);
static_assert(std::is_standard_layout_v<BoardVisualAttachReply> && std::is_trivially_copyable_v<BoardVisualAttachReply>);
static_assert(std::is_standard_layout_v<BoardVisualSlot> && alignof(BoardVisualSlot) == 64u);
static_assert(offsetof(BoardVisualSlot, words) == 64u && sizeof(BoardVisualSlot) == 1408u);
static_assert(std::is_standard_layout_v<BoardVisualRegion> && alignof(BoardVisualRegion) == 64u);
static_assert(sizeof(BoardVisualRegion) == 4352u);
static_assert(offsetof(BoardVisualRegion, active_slot) == 64u);
static_assert(offsetof(BoardVisualRegion, slots) == 128u);

inline BoardVisualRegion* init_board_visual_region(void* mem, uint32_t generation, uint32_t role) noexcept {
    if (mem == nullptr) {
        return nullptr;
    }
    std::memset(mem, 0, sizeof(BoardVisualRegion));
    auto* region = new (mem) BoardVisualRegion{};
    region->header.magic_value = kBoardVisualMagic;
    region->header.visual_version = kBoardVisualVersion;
    region->header.generation = generation;
    region->header.role = role;
    region->header.slot_count = kBoardVisualSlotCount;
    region->header.state_bytes = static_cast<uint32_t>(sizeof(BoardVisualState));
    region->header.region_bytes = static_cast<uint32_t>(sizeof(BoardVisualRegion));
    region->active_slot.store(0u, std::memory_order_relaxed);
    region->published_epoch.store(0u, std::memory_order_relaxed);
    for (uint32_t i = 0u; i < kBoardVisualSlotCount; ++i) {
        region->slots[i].seq.store(0u, std::memory_order_relaxed);
        for (std::size_t w = 0u; w < kBoardVisualStateWords; ++w) {
            region->slots[i].words[w].store(0u, std::memory_order_relaxed);
        }
    }
    return region;
}

inline bool validate_board_visual_header(
    const BoardVisualHeader& hdr,
    uint32_t expected_generation,
    uint32_t expected_role) noexcept {
    return hdr.magic_value == kBoardVisualMagic &&
           hdr.visual_version == kBoardVisualVersion &&
           expected_generation != 0u &&
           hdr.generation == expected_generation &&
           (expected_role == kBoardVisualRoleWorker || expected_role == kBoardVisualRoleClient) &&
           hdr.role == expected_role &&
           hdr.slot_count == kBoardVisualSlotCount &&
           hdr.state_bytes == sizeof(BoardVisualState) &&
           hdr.region_bytes == sizeof(BoardVisualRegion);
}

inline bool visual_payload_equal(const BoardVisualState& a, const BoardVisualState& b) noexcept {
    // Compare all visual payload bytes strictly after (epoch, sim_time_ps, sim_cycles).
    // BoardVisualState has zero internal padding bytes from offset 24 through 1304.
    constexpr std::size_t kPayloadOffset = offsetof(BoardVisualState, generation);
    constexpr std::size_t kPayloadBytes = sizeof(BoardVisualState) - kPayloadOffset;
    const auto* pa = reinterpret_cast<const uint8_t*>(&a) + kPayloadOffset;
    const auto* pb = reinterpret_cast<const uint8_t*>(&b) + kPayloadOffset;
    return std::memcmp(pa, pb, kPayloadBytes) == 0;
}

namespace detail {
inline void pack_visual_words(
    const BoardVisualState& state,
    uint64_t epoch,
    uint32_t gen,
    std::array<uint64_t, kBoardVisualStateWords>& out) noexcept {
    std::memcpy(out.data(), &state, sizeof(BoardVisualState));
    auto* bytes = reinterpret_cast<uint8_t*>(out.data());
    std::memcpy(bytes + offsetof(BoardVisualState, epoch), &epoch, sizeof(epoch));
    std::memcpy(bytes + offsetof(BoardVisualState, generation), &gen, sizeof(gen));
}

inline void commit_board_visual_words(
    BoardVisualRegion& region,
    uint64_t cur_epoch,
    uint32_t cur_slot,
    const std::array<uint64_t, kBoardVisualStateWords>& next_buf) noexcept {
    const uint32_t next_slot = (cur_epoch == 0u) ? 0u : ((cur_slot + 1u) % kBoardVisualSlotCount);
    auto& slot = region.slots[next_slot];
    const uint64_t prev_seq = slot.seq.load(std::memory_order_relaxed);
    const uint64_t odd_seq = (prev_seq + 1u) | 1ULL;
    slot.seq.store(odd_seq, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_acq_rel);
    for (std::size_t i = 0u; i < kBoardVisualStateWords; ++i) {
        slot.words[i].store(next_buf[i], std::memory_order_relaxed);
    }
    std::atomic_thread_fence(std::memory_order_release);
    slot.seq.store(odd_seq + 1u, std::memory_order_release);

    region.active_slot.store(next_slot, std::memory_order_release);
    region.published_epoch.store(cur_epoch + 1u, std::memory_order_release);
}
} // namespace detail

inline bool publish_board_visual(
    BoardVisualRegion& region,
    const BoardVisualState& next,
    bool force = false) noexcept {
    constexpr std::size_t kPayloadWordStart = offsetof(BoardVisualState, generation) / sizeof(uint64_t);
    static_assert(offsetof(BoardVisualState, generation) % sizeof(uint64_t) == 0u);

    const uint64_t cur_epoch = region.published_epoch.load(std::memory_order_acquire);
    const uint32_t cur_slot = region.active_slot.load(std::memory_order_relaxed) % kBoardVisualSlotCount;
    std::array<uint64_t, kBoardVisualStateWords> next_buf;
    detail::pack_visual_words(next, cur_epoch + 1u, region.header.generation, next_buf);

    if (!force && cur_epoch > 0u) {
        const auto& prev_slot = region.slots[cur_slot];
        bool equal = true;
        for (std::size_t i = kPayloadWordStart; i < kBoardVisualStateWords; ++i) {
            if (prev_slot.words[i].load(std::memory_order_relaxed) != next_buf[i]) {
                equal = false;
                break;
            }
        }
        if (equal) {
            return false;
        }
    }

    detail::commit_board_visual_words(region, cur_epoch, cur_slot, next_buf);
    return true;
}

inline bool publish_board_visual(
    BoardVisualRegion& region,
    const BoardVisualState& candidate,
    BoardVisualState& cached_last,
    bool& has_cached,
    bool force = false) noexcept {
    const uint64_t cur_epoch = region.published_epoch.load(std::memory_order_acquire);
    const uint32_t gen = region.header.generation;
    if (!force && has_cached && cur_epoch > 0u && cached_last.generation == gen) {
        bool equal = false;
        if (candidate.generation == gen) {
            equal = visual_payload_equal(cached_last, candidate);
        } else {
            constexpr std::size_t kAfterGen = offsetof(BoardVisualState, generation) + sizeof(candidate.generation);
            constexpr std::size_t kAfterGenBytes = sizeof(BoardVisualState) - kAfterGen;
            equal = std::memcmp(reinterpret_cast<const uint8_t*>(&cached_last) + kAfterGen,
                                reinterpret_cast<const uint8_t*>(&candidate) + kAfterGen,
                                kAfterGenBytes) == 0;
        }
        if (equal) {
            return false;
        }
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
    if (region.published_epoch.load(std::memory_order_acquire) == 0u) {
        return false;
    }
    for (unsigned attempt = 0u; attempt < 16u; ++attempt) {
        const uint32_t idx = region.active_slot.load(std::memory_order_acquire) % kBoardVisualSlotCount;
        const auto& slot = region.slots[idx];
        const uint64_t seq1 = slot.seq.load(std::memory_order_acquire);
        if (seq1 == 0u || (seq1 & 1ULL) != 0u) {
            continue;
        }
        uint64_t buf[kBoardVisualStateWords]{};
        for (std::size_t i = 0u; i < kBoardVisualStateWords; ++i) {
            buf[i] = slot.words[i].load(std::memory_order_relaxed);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t seq2 = slot.seq.load(std::memory_order_acquire);
        if (seq1 != seq2) {
            continue;
        }
        BoardVisualState tmp{};
        std::memcpy(&tmp, buf, sizeof(BoardVisualState));
        if (tmp.epoch == 0u || tmp.generation != region.header.generation) {
            continue;
        }
        // Confirm publication order: because the writer stores active_slot before
        // published_epoch with release semantics, requiring tmp.epoch <= pub_epoch
        // guarantees no reader can observe a not-yet-published slot and then fall
        // back to an earlier epoch on a subsequent read.
        const uint64_t pub_epoch = region.published_epoch.load(std::memory_order_acquire);
        if (tmp.epoch > pub_epoch) {
            continue;
        }
        out = tmp;
        return true;
    }
    return false;
}

class PwmDutyAccumulator {
public:
    struct U128 {
        uint64_t hi{0};
        uint64_t lo{0};

        constexpr bool is_zero() const noexcept { return hi == 0u && lo == 0u; }

        constexpr void add(uint64_t v) noexcept {
            const uint64_t next_lo = lo + v;
            if (next_lo < lo) {
                ++hi;
            }
            lo = next_lo;
        }

        constexpr void shr(unsigned bits) noexcept {
            if (bits == 0u) {
                return;
            }
            if (bits >= 128u) {
                hi = 0u;
                lo = 0u;
                return;
            }
            if (bits >= 64u) {
                lo = hi >> (bits - 64u);
                hi = 0u;
                return;
            }
            lo = (lo >> bits) | (hi << (64u - bits));
            hi >>= bits;
        }

        constexpr unsigned bit_width() const noexcept {
            if (hi != 0u) {
                return 64u + static_cast<unsigned>(std::bit_width(hi));
            }
            return static_cast<unsigned>(std::bit_width(lo));
        }

        constexpr bool ge(const U128& other) const noexcept {
            return (hi > other.hi) || (hi == other.hi && lo >= other.lo);
        }
    };

    void reset() noexcept {
        total_ps_ = U128{};
        high_ps_.fill(U128{});
    }

    void accumulate(uint64_t dt_ps, uint16_t on_mask) noexcept {
        if (dt_ps == 0u) {
            return;
        }
        total_ps_.add(dt_ps);
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch) {
            if (((on_mask >> ch) & 1u) != 0u) {
                high_ps_[ch].add(dt_ps);
            }
        }
    }

    void sample(uint64_t dt_ps, uint16_t on_mask) noexcept {
        accumulate(dt_ps, on_mask);
    }

    void accumulate_bulk(uint64_t total_dt_ps,
                         const std::array<uint64_t, kBoardLedCount>& high_dt_ps) noexcept {
        if (total_dt_ps == 0u) {
            return;
        }
        total_ps_.add(total_dt_ps);
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch) {
            if (high_dt_ps[ch] != 0u) {
                const uint64_t clamped = high_dt_ps[ch] > total_dt_ps ? total_dt_ps : high_dt_ps[ch];
                high_ps_[ch].add(clamped);
            }
        }
    }

    static uint16_t ratio_q16_u128(U128 high_ps, U128 total_ps) noexcept {
        if (total_ps.is_zero() || high_ps.is_zero()) {
            return 0u;
        }
        if (high_ps.ge(total_ps)) {
            return 65535u;
        }
        // Pure ISO C++20 128-bit uniform scaling: shift both operands down by the same
        // bit count so den <= 2^47 and (num * 65535ULL + den / 2ULL) stays < 2^63.
        const unsigned width = total_ps.bit_width();
        const unsigned shift = (width > 47u) ? (width - 47u) : 0u;
        high_ps.shr(shift);
        total_ps.shr(shift);
        const uint64_t num = high_ps.lo;
        const uint64_t den = total_ps.lo;
        if (den == 0u) {
            return 0u;
        }
        const uint64_t q = (num * 65535ULL + (den / 2ULL)) / den;
        return static_cast<uint16_t>(q > 65535ULL ? 65535ULL : q);
    }

    static uint16_t ratio_q16(uint64_t high_ps, uint64_t total_ps) noexcept {
        return ratio_q16_u128(U128{0u, high_ps}, U128{0u, total_ps});
    }

    std::array<uint16_t, kBoardLedCount> compute_duty_q16(uint16_t fallback_mask = 0u) const noexcept {
        std::array<uint16_t, kBoardLedCount> out{};
        if (total_ps_.is_zero()) {
            for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch) {
                out[ch] = (((fallback_mask >> ch) & 1u) != 0u) ? 65535u : 0u;
            }
            return out;
        }
        for (uint32_t ch = 0u; ch < kBoardLedCount; ++ch) {
            out[ch] = ratio_q16_u128(high_ps_[ch], total_ps_);
        }
        return out;
    }

    std::array<uint16_t, kBoardLedCount> consume_window_q16(uint16_t fallback_mask = 0u) noexcept {
        const auto duty = compute_duty_q16(fallback_mask);
        reset();
        return duty;
    }

    uint64_t total_ps() const noexcept { return total_ps_.hi != 0u ? UINT64_MAX : total_ps_.lo; }
    uint64_t high_ps(uint32_t ch) const noexcept {
        if (ch >= kBoardLedCount) {
            return 0u;
        }
        return high_ps_[ch].hi != 0u ? UINT64_MAX : high_ps_[ch].lo;
    }

private:
    U128 total_ps_{};
    std::array<U128, kBoardLedCount> high_ps_{};
};

struct GemNonTapTxCounter {
    bool prev_tgo{false};
    bool prev_comp{false};

    bool sample(bool tgo, bool comp) noexcept {
        const bool tgo_rising = tgo && !prev_tgo;
        const bool sub_tick_comp_rising = !tgo && !prev_tgo && comp && !prev_comp;
        prev_tgo = tgo;
        prev_comp = comp;
        return tgo_rising || sub_tick_comp_rising;
    }
};

class PmodPinActivityTracker {
public:
    void reset() noexcept {
        prev_level_.fill(0u);
        prev_fault_.fill(0u);
        activity_q8_.fill(0u);
        initialized_ = false;
    }

    void update(
        std::array<PmodPinVisual, kPmodPinCount>& pins,
        bool simulation_progressed,
        uint32_t toggled_mask = 0u) noexcept {
        if (!initialized_) {
            for (std::size_t i = 0u; i < kPmodPinCount; ++i) {
                prev_level_[i] = pins[i].level;
                prev_fault_[i] = pins[i].fault;
                activity_q8_[i] = 0u;
                pins[i].activity_q8 = 0u;
            }
            initialized_ = true;
            return;
        }
        for (std::size_t i = 0u; i < kPmodPinCount; ++i) {
            const bool toggled = ((toggled_mask >> i) & 1u) != 0u;
            const bool changed = toggled || (pins[i].level != prev_level_[i]) || (pins[i].fault != prev_fault_[i]);
            if (changed) {
                activity_q8_[i] = 255u;
                prev_level_[i] = pins[i].level;
                prev_fault_[i] = pins[i].fault;
            } else if (simulation_progressed && activity_q8_[i] > 0u) {
                const uint8_t a = activity_q8_[i];
                activity_q8_[i] = (a >= 32u) ? static_cast<uint8_t>((static_cast<unsigned>(a) * 3u) / 4u) : 0u;
            }
            pins[i].activity_q8 = activity_q8_[i];
        }
    }

    uint8_t activity(std::size_t index) const noexcept {
        return index < kPmodPinCount ? activity_q8_[index] : 0u;
    }

private:
    std::array<uint8_t, kPmodPinCount> prev_level_{};
    std::array<uint8_t, kPmodPinCount> prev_fault_{};
    std::array<uint8_t, kPmodPinCount> activity_q8_{};
    bool initialized_{false};
};

namespace detail {

// 5x7 column-major bitmap glyphs (LSB = top row bit 0, MSB bit 6 = bottom row)
inline constexpr std::array<uint8_t, 5> oled_glyph_5x7(char c) noexcept {
    if (c >= 'a' && c <= 'z') {
        c = static_cast<char>(c - ('a' - 'A'));
    }
    switch (c) {
    case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00};
    case '0': return {0x3E, 0x51, 0x49, 0x45, 0x3E};
    case '1': return {0x00, 0x42, 0x7F, 0x40, 0x00};
    case '2': return {0x42, 0x61, 0x51, 0x49, 0x46};
    case '3': return {0x21, 0x41, 0x45, 0x4B, 0x31};
    case '4': return {0x18, 0x14, 0x12, 0x7F, 0x10};
    case '5': return {0x27, 0x45, 0x45, 0x45, 0x39};
    case '6': return {0x3C, 0x4A, 0x49, 0x49, 0x30};
    case '7': return {0x01, 0x71, 0x09, 0x05, 0x03};
    case '8': return {0x36, 0x49, 0x49, 0x49, 0x36};
    case '9': return {0x06, 0x49, 0x49, 0x29, 0x1E};
    case 'A': return {0x7E, 0x11, 0x11, 0x11, 0x7E};
    case 'B': return {0x7F, 0x49, 0x49, 0x49, 0x36};
    case 'C': return {0x3E, 0x41, 0x41, 0x41, 0x22};
    case 'D': return {0x7F, 0x41, 0x41, 0x22, 0x1C};
    case 'E': return {0x7F, 0x49, 0x49, 0x49, 0x41};
    case 'F': return {0x7F, 0x09, 0x09, 0x09, 0x01};
    case 'G': return {0x3E, 0x41, 0x49, 0x49, 0x7A};
    case 'H': return {0x7F, 0x08, 0x08, 0x08, 0x7F};
    case 'I': return {0x00, 0x41, 0x7F, 0x41, 0x00};
    case 'J': return {0x20, 0x40, 0x41, 0x3F, 0x01};
    case 'K': return {0x7F, 0x08, 0x14, 0x22, 0x41};
    case 'L': return {0x7F, 0x40, 0x40, 0x40, 0x40};
    case 'M': return {0x7F, 0x02, 0x0C, 0x02, 0x7F};
    case 'N': return {0x7F, 0x04, 0x08, 0x10, 0x7F};
    case 'O': return {0x3E, 0x41, 0x41, 0x41, 0x3E};
    case 'P': return {0x7F, 0x09, 0x09, 0x09, 0x06};
    case 'Q': return {0x3E, 0x41, 0x51, 0x21, 0x5E};
    case 'R': return {0x7F, 0x09, 0x19, 0x29, 0x46};
    case 'S': return {0x46, 0x49, 0x49, 0x49, 0x31};
    case 'T': return {0x01, 0x01, 0x7F, 0x01, 0x01};
    case 'U': return {0x3F, 0x40, 0x40, 0x40, 0x3F};
    case 'V': return {0x1F, 0x20, 0x40, 0x20, 0x1F};
    case 'W': return {0x3F, 0x40, 0x38, 0x40, 0x3F};
    case 'X': return {0x63, 0x14, 0x08, 0x14, 0x63};
    case 'Y': return {0x07, 0x08, 0x70, 0x08, 0x07};
    case 'Z': return {0x61, 0x51, 0x49, 0x45, 0x43};
    case ':': return {0x00, 0x36, 0x36, 0x00, 0x00};
    case '.': return {0x00, 0x60, 0x60, 0x00, 0x00};
    case '-': return {0x08, 0x08, 0x08, 0x08, 0x08};
    case '/': return {0x20, 0x10, 0x08, 0x04, 0x02};
    case '%': return {0x23, 0x13, 0x08, 0x64, 0x62};
    case '#': return {0x14, 0x7F, 0x14, 0x7F, 0x14};
    case '[': return {0x00, 0x7F, 0x41, 0x41, 0x00};
    case ']': return {0x00, 0x41, 0x41, 0x7F, 0x00};
    case '|': return {0x00, 0x00, 0x7F, 0x00, 0x00};
    case '+': return {0x08, 0x08, 0x3E, 0x08, 0x08};
    case '_': return {0x40, 0x40, 0x40, 0x40, 0x40};
    case '!': return {0x00, 0x00, 0x5F, 0x00, 0x00};
    case '=': return {0x14, 0x14, 0x14, 0x14, 0x14};
    default:  return {0x2A, 0x14, 0x2A, 0x14, 0x2A};
    }
}

inline void oled_draw_text_page(
    std::array<uint8_t, 512>& gddram,
    uint32_t page,
    const char* text) noexcept {
    if (page >= 4u || text == nullptr) {
        return;
    }
    const std::size_t base = static_cast<std::size_t>(page) * 128u;
    std::size_t x = 1u;
    for (const char* p = text; *p != '\0' && x + 5u <= 128u; ++p) {
        const auto glyph = oled_glyph_5x7(*p);
        for (std::size_t col = 0u; col < 5u; ++col) {
            gddram[base + x + col] = glyph[col];
        }
        x += 6u;
    }
}

} // namespace detail

struct Disp1StatusInput {
    uint32_t mode{0};           // 0 = PL, >=1 = ARM
    uint32_t state{1};          // ipc::State: 1=paused, 2=running, 3=faulted, 4=exited
    uint64_t cycles{0};
    uint8_t switches{0};
    uint8_t leds{0};
    uint8_t buttons{0};         // bits 0..4: BTNC, BTND, BTNL, BTNR, BTNU
    uint8_t phy_link_up{0};
    uint8_t phy_speed_code{0};  // 0=10M, 1=100M, 2=1G
    std::array<uint16_t, 8> led_duty_q16{};
    uint8_t display_on{1};
    uint8_t inverted{0};
    uint8_t entire_on{0};
    uint8_t contrast{0xCFu};
};

inline bool render_worker_disp1_oled(
    OledVisualFrame& frame,
    const Disp1StatusInput& in) noexcept {
    OledVisualFrame next{};
    next.display_on = in.display_on;
    next.inverted = in.inverted;
    next.entire_on = in.entire_on;
    next.contrast = in.contrast;

    const char* mode_str = (in.mode == 0u) ? "PL " : "ARM";
    const char* state_str = "PAU";
    if (in.state == 2u) {
        state_str = "RUN";
    } else if (in.state == 3u) {
        state_str = "FLT";
    } else if (in.state == 4u) {
        state_str = "EXT";
    }

    char row0[32]{};
    std::snprintf(
        row0, sizeof(row0), "%s %s CYC:%08llu",
        mode_str,
        state_str,
        static_cast<unsigned long long>(in.cycles % 100000000ULL));
    detail::oled_draw_text_page(next.gddram, 0u, row0);

    char row1[32]{};
    std::snprintf(
        row1, sizeof(row1), "SW:0X%02X  LD:0X%02X",
        static_cast<unsigned>(in.switches),
        static_cast<unsigned>(in.leds));
    detail::oled_draw_text_page(next.gddram, 1u, row1);

    const char btn_c = ((in.buttons & (1u << 0u)) != 0u) ? 'C' : '.';
    const char btn_u = ((in.buttons & (1u << 4u)) != 0u) ? 'U' : '.';
    const char btn_d = ((in.buttons & (1u << 1u)) != 0u) ? 'D' : '.';
    const char btn_l = ((in.buttons & (1u << 2u)) != 0u) ? 'L' : '.';
    const char btn_r = ((in.buttons & (1u << 3u)) != 0u) ? 'R' : '.';
    const char* eth_str = "--";
    if (in.phy_link_up != 0u) {
        if (in.phy_speed_code >= 2u) {
            eth_str = "1G";
        } else if (in.phy_speed_code == 1u) {
            eth_str = "100M";
        } else {
            eth_str = "10M";
        }
    }

    char row2[32]{};
    std::snprintf(
        row2, sizeof(row2), "BTN:%c%c%c%c%c ETH:%s",
        btn_c, btn_u, btn_d, btn_l, btn_r, eth_str);
    detail::oled_draw_text_page(next.gddram, 2u, row2);

    // Row 3 (page 3): 8-bar LED duty meter (LD7 leftmost .. LD0 rightmost, matching ZedBoard silkscreen)
    const std::size_t p3_base = 3u * 128u;
    for (uint32_t slot = 0u; slot < 8u; ++slot) {
        const uint32_t led_idx = 7u - slot;
        const uint16_t duty = in.led_duty_q16[led_idx];
        const std::size_t x0 = static_cast<std::size_t>(slot) * 16u + 2u;
        uint8_t col_bits = 0x80u; // 1-pixel baseline even at 0% duty
        if (duty > 0u) {
            const uint32_t height = static_cast<uint32_t>(
                1u + (static_cast<uint64_t>(duty) * 7u + 32767ULL) / 65535ULL);
            const uint32_t clamped = height > 8u ? 8u : height;
            col_bits = static_cast<uint8_t>((0xFFu << (8u - clamped)) & 0xFFu);
        }
        for (std::size_t dx = 0u; dx < 12u; ++dx) {
            next.gddram[p3_base + x0 + dx] = col_bits;
        }
    }

    const bool unchanged =
        frame.frame_seq != 0u &&
        frame.display_on == next.display_on &&
        frame.inverted == next.inverted &&
        frame.entire_on == next.entire_on &&
        frame.contrast == next.contrast &&
        frame.gddram == next.gddram;
    if (unchanged) {
        return false;
    }

    next.frame_seq = frame.frame_seq + 1u;
    frame = next;
    return true;
}

} // namespace vzlab::ipc
