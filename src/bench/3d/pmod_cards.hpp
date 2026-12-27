#pragma once

#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/meshgen.hpp"
#include "ipc/board_visual.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr uint16_t kPmodCardPartIdOled = 100u;
inline constexpr uint16_t kPmodCardPartIdAcl = 101u;
inline constexpr uint16_t kPmodCardPartIdSsd = 102u;

struct PmodCardMount {
    uint8_t port{0u};
    uint32_t header_part_id{28u};
    Vec3 origin_mm{};
    Vec3 outward_dir{0.0f, 0.0f, 1.0f};
    float yaw_deg{0.0f};
};

struct PmodCardTransform {
    std::array<float, 16> model_matrix{};
    Mat4 model{Mat4::identity()};
    OBB obb{};
    PmodCardMount mount{};
};

struct PmodCardMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    DrawRange body{};
    DrawRange glass{};
};

struct PmodSsdCardMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    DrawRange body{};
    std::array<DrawRange, 14> seg_ranges{};
};

struct PmodCardHit {
    uint16_t part_id{0u};
    uint8_t port{0u};
    float t_hit{0.0f};
    Vec3 world_pos{};
};

inline constexpr uint8_t ssd_hex_seg_mask(uint8_t nibble) noexcept {
    constexpr std::array<uint8_t, 16> kHex{
        0x3Fu, 0x06u, 0x5Bu, 0x4Fu, 0x66u, 0x6Du, 0x7Du, 0x07u,
        0x7Fu, 0x6Fu, 0x77u, 0x7Cu, 0x39u, 0x5Eu, 0x79u, 0x71u};
    return kHex[nibble & 0x0Fu];
}

inline constexpr char ssd_decode_seg_char(uint8_t mask) noexcept {
    const auto m = static_cast<uint8_t>(mask & 0x7Fu);
    if (m == 0u) return ' ';
    constexpr char kChars[] = "0123456789AbCdEF";
    for (uint8_t i = 0u; i < 16u; ++i) {
        if (ssd_hex_seg_mask(i) == m) return kChars[i];
    }
    if (m == 0x40u) return '-';
    if (m == 0x58u) return 'c';
    return '?';
}

inline constexpr bool pmod_ssd_live_ports_match(
    int ssd_port, int ssd_dual_port, const ipc::PmodSsdVisualState& live) noexcept {
    if (ssd_port < 0 || ssd_port > 3) return false;
    const uint8_t want_dual = (ssd_dual_port >= 0 && ssd_dual_port <= 3)
        ? static_cast<uint8_t>(ssd_dual_port)
        : ipc::kPmodPortDetached;
    return live.port == static_cast<uint8_t>(ssd_port) && live.dual_port == want_dual;
}

struct PmodCardTrackedState {
    int oled_port{-1}, acl_port{-1};
    float acl_pitch_deg{0.0f}, acl_roll_deg{0.0f}, acl_yaw_deg{0.0f};
    bool acl_free_fall{false}, acl_vibration{false};
    float acl_vib_amp_g{0.25f}, acl_vib_freq_hz{12.0f};
    int ssd_port{-1}, ssd_dual_port{-1};
    bool operator==(const PmodCardTrackedState&) const noexcept = default;
};

enum class PmodCardCmdScope : uint8_t { all = 0u, acl_oled = 1u, ssd = 2u };

struct QueuedPmodCardCmd {
    uint64_t acl_oled_rev{0u}, ssd_rev{0u};
    PmodCardTrackedState state{};
    PmodCardCmdScope scope{PmodCardCmdScope::all};
};

struct PmodCardRejectionResult {
    bool should_rollback{false}, request_resync{false};
    bool rollback_acl_oled{false}, rollback_ssd{false};
    bool resync_acl_oled{false}, resync_ssd{false};
    bool acked_acl_oled_detached{false};
    uint64_t acked_acl_oled_rev{0u};
    bool acked_ssd{false}, acked_ssd_detached{false}, more_ssd_queued{false};
    uint64_t acked_ssd_rev{0u};
    PmodCardTrackedState restore_state{};
};

struct PmodCardSyncPlan {
    bool pending_acl_oled{false}, pending_ssd{false}, pending_ssd_pre_detach{false};
};

enum class PmodCardFlushStep : uint8_t {
    none = 0u, ssd_pre_detach = 1u, ssd_detach = 2u, acl_oled = 3u, ssd_attach = 4u,
};

std::optional<PmodCardMount> pmod_card_mount(int port) noexcept;
std::optional<PmodCardTransform> pmod_oled_card_transform(int oled_port) noexcept;
std::optional<PmodCardTransform> pmod_acl_card_transform(int acl_port, float pitch_deg, float roll_deg) noexcept;
std::optional<PmodCardTransform> pmod_ssd_card_transform(int ssd_port) noexcept;
PmodCardMesh generate_pmod_oled_card_mesh();
PmodCardMesh generate_pmod_acl_card_mesh();
PmodSsdCardMesh generate_pmod_ssd_card_mesh();
bool pick_pmod_cards(
    const Vec3& ray_origin, const Vec3& ray_dir,
    int oled_port, int acl_port, float acl_pitch_deg, float acl_roll_deg,
    PmodCardHit& out_hit, int ssd_port = -1) noexcept;
void apply_acl_drag_delta(
    float dx_px, float dy_px, float& pitch_deg, float& roll_deg,
    float sensitivity_deg_per_px = 0.45f) noexcept;
PmodCardTrackedState normalize_pmod_card_state(PmodCardTrackedState s) noexcept;
PmodCardTrackedState pmod_card_visual_fallback(bool has_visual_state, const ipc::BoardVisualState& visual) noexcept;
PmodCardSyncPlan plan_pmod_card_reconnect_sync(
    const PmodCardTrackedState& target, bool ssd_explicit_detach_intent,
    bool acl_oled_explicit_detach_intent = false) noexcept;
PmodCardFlushStep next_pmod_card_flush_step(
    bool pending_acl_oled, bool pending_ssd, bool pending_ssd_pre_detach, int target_ssd_port) noexcept;

class PmodCardCommandTracker {
public:
    uint64_t config_rev() const noexcept { return std::max(acl_oled_rev_, ssd_rev_); }
    uint64_t acl_oled_rev() const noexcept { return acl_oled_rev_; }
    uint64_t ssd_rev() const noexcept { return ssd_rev_; }
    bool empty() const noexcept { return queued_.empty(); }
    std::size_t pending_count() const noexcept { return queued_.size(); }
    const std::optional<PmodCardTrackedState>& last_accepted_state() const noexcept { return last_accepted_state_; }

    uint64_t mark_edited(PmodCardCmdScope scope = PmodCardCmdScope::all) noexcept;
    void record_enqueued(const PmodCardTrackedState& state, PmodCardCmdScope scope = PmodCardCmdScope::all);
    PmodCardRejectionResult on_reply(
        bool accepted, bool again, bool acl_oled_pending_sync, bool ssd_pending_sync,
        const PmodCardTrackedState& visual_fallback_state = {}) noexcept;
    void reset() noexcept;

private:
    static constexpr bool scope_has_acl_oled(PmodCardCmdScope s) noexcept {
        return s == PmodCardCmdScope::all || s == PmodCardCmdScope::acl_oled;
    }
    static constexpr bool scope_has_ssd(PmodCardCmdScope s) noexcept {
        return s == PmodCardCmdScope::all || s == PmodCardCmdScope::ssd;
    }
    bool has_more_queued(PmodCardCmdScope domain) const noexcept;
    bool has_current_rev_queued(PmodCardCmdScope domain) const noexcept;

    uint64_t acl_oled_rev_{1u}, ssd_rev_{1u};
    std::deque<QueuedPmodCardCmd> queued_{};
    std::optional<PmodCardTrackedState> last_accepted_state_{};
    bool pending_acl_oled_rollback_{false}, pending_ssd_rollback_{false};
    uint64_t rejected_acl_oled_rev_{0u}, rejected_ssd_rev_{0u};
};

} // namespace vzlab::bench::d3d
