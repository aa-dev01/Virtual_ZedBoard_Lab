#include "sim/net.hpp"
#include <algorithm>
#include <sstream>

namespace vzlab {
uint64_t now_ps() { return sc_core::sc_time_stamp().value(); }
uint64_t local_delta() {
    // Reserve t=0 ordinal 0 for SystemC's pre-evaluation initialization update.
    // Its first evaluation/update also has kernel delta count 0 (3.0.2).
    return sc_core::sc_delta_count_at_current_time() + (now_ps() == 0 ? 1 : 0);
}
void ActivityGuard::check_owner() const {
    if (std::this_thread::get_id() != owner_) throw Error("SystemC access from non-owner thread");
}
void ActivityGuard::changed(std::string_view net) {
    check_owner();
    if (time_ != now_ps()) { time_ = now_ps(); activity_ = 0; recent_.fill({}); }
    recent_[activity_ % recent_.size()] = net;
    ++activity_;
    maximum_ = std::max(maximum_, activity_);
    if (activity_ > budget_) {
        std::ostringstream out;
        out << "zero-time oscillation: net-activity budget " << budget_ << " exceeded at "
            << time_ << " ps; recent nets:";
        for (auto n : recent_) if (!n.empty()) out << ' ' << n;
        throw Error(out.str());
    }
}
Net::Net(const char* name, uint16_t id, unsigned width, Pull pull, ActivityGuard& guard, Capture& capture)
    : sc_prim_channel(name), id_(id), capture_id_(id), width_(width), pull_(pull), guard_(guard), capture_(&capture),
      label_(name), resolved_(Logic::released(width)) {}
void Net::validate_value(DriveMode mode, Logic value) const {
    value.validate();
    if (value.width != width_) throw Error("driver/net width mismatch on " + label_);
    if (mode == DriveMode::open_drain && (value.bits || value.x))
        throw Error("open-drain driver may only drive 0 or release on " + label_);
}
DriverHandle Net::bind(ActorId owner, DriveMode mode, Logic initial) {
    guard_.check_owner();
    if (sc_core::sc_is_running() || sc_core::sc_start_of_simulation_invoked())
        throw Error("driver bindings are elaboration-only");
    validate_value(mode, initial);
    if (drivers_.size() >= 65536) throw Error("too many drivers");
    // Reserve both backing stores before modifying binding ownership.
    drivers_.reserve(drivers_.size() + 1);
    scratch_.reserve(drivers_.size() + 1);
    const auto slot = static_cast<uint16_t>(drivers_.size());
    drivers_.push_back({owner, mode, initial});
    scratch_.resize(drivers_.size(), Logic::released(width_));
    request_update();
    return (uint64_t{1} << 32) | (uint64_t{id_} << 16) | slot;
}
Net::Driver& Net::validate(DriverHandle h, ActorId owner) {
    const auto net = static_cast<uint16_t>(h >> 16);
    const auto slot = static_cast<uint16_t>(h);
    const auto generation = static_cast<uint32_t>(h >> 32);
    if (net != id_ || slot >= drivers_.size()) throw Error("invalid driver handle on " + label_);
    auto& d = drivers_[slot];
    if (!d.active || generation != d.generation) throw Error("stale driver handle on " + label_);
    if (owner != d.owner) throw Error("unauthorized driver handle on " + label_);
    return d;
}
void Net::drive(DriverHandle h, ActorId owner, Logic value) {
    guard_.check_owner();
    auto& d = validate(h, owner);
    validate_value(d.mode, value);
    if (d.staged == value) return;
    d.staged = value;
    request_update();
}
void Net::release(DriverHandle h, ActorId owner) {
    guard_.check_owner();
    auto& d = validate(h, owner);
    d.active = false; ++d.generation; d.staged = Logic::released(width_);
    request_update();
}
void Net::set_fault(ipc::FaultKind kind, uint64_t bit_mask) {
    guard_.check_owner();
    fault_kind_ = kind;
    fault_mask_ = bit_mask;
    request_update();
}
void Net::clear_fault() {
    guard_.check_owner();
    fault_kind_ = ipc::FaultKind::none;
    fault_mask_ = 0xFFFFFFFFFFFFFFFFULL;
    request_update();
}
uint64_t Net::binary() const {
    if (resolved_.x || resolved_.z)
        throw Error("binary RTL input " + label_ + " received " + resolved_.str() + " at " +
                    std::to_string(now_ps()) + " ps");
    return resolved_.bits;
}
void Net::update() {
    const auto delta = first_update_ && now_ps() == 0 ? 0 : local_delta();
    first_update_ = false;
    for (size_t i = 0; i < drivers_.size(); ++i) scratch_[i] = drivers_[i].staged;
    auto result = resolve(width_, pull_, scratch_);
    if (fault_kind_ != ipc::FaultKind::none) {
        const uint64_t width_mask = (width_ >= 64) ? ~0ULL : ((1ULL << width_) - 1ULL);
        const uint64_t mask = fault_mask_ & width_mask;
        auto& next = result.value;
        switch (fault_kind_) {
        case ipc::FaultKind::stuck_0:
            next.bits &= ~mask; next.x &= ~mask; next.z &= ~mask;
            break;
        case ipc::FaultKind::stuck_1:
            next.bits |= mask; next.x &= ~mask; next.z &= ~mask;
            break;
        case ipc::FaultKind::force_x:
            next.bits &= ~mask; next.z &= ~mask; next.x |= mask; ++result.contention;
            break;
        case ipc::FaultKind::open_z:
            next.bits &= ~mask; next.x &= ~mask; next.z |= mask;
            break;
        case ipc::FaultKind::invert: {
            uint64_t known = ~(next.x | next.z) & mask;
            next.bits ^= known;
            break;
        }
        case ipc::FaultKind::none:
            break;
        }
    }
    if (result.contention && result.contention != contention_)
        diagnostics_.push_back("contention on " + label_ + " at " + std::to_string(now_ps()) + " ps");
    contention_ = result.contention;
    if (result.value == resolved_) return;
    guard_.changed(label_); // Passive: never schedules work of its own.
    resolved_ = result.value;
    capture_->record(now_ps(), delta, capture_id_, label_, resolved_);
    changed_.notify(sc_core::SC_ZERO_TIME);
}
} // namespace vzlab
