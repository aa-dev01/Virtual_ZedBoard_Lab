#pragma once
#include "common/logic.hpp"
#include "ipc/protocol.hpp"
#include "trace/capture.hpp"
#include <systemc>
#include <array>
#include <string_view>
#include <thread>
#include <vector>

namespace vzlab {
using ActorId = uint32_t;
using DriverHandle = uint64_t;
uint64_t now_ps();
uint64_t local_delta();

class ActivityGuard {
public:
    explicit ActivityGuard(uint64_t budget) : budget_(budget), owner_(std::this_thread::get_id()) {}
    void check_owner() const;
    void changed(std::string_view net);
    uint64_t max_activity() const { return maximum_; }
private:
    uint64_t budget_, time_{UINT64_MAX}, activity_{}, maximum_{};
    std::array<std::string_view, 16> recent_{};
    std::thread::id owner_;
};

class Net final : public sc_core::sc_prim_channel {
public:
    Net(const char* name, uint16_t id, unsigned width, Pull pull, ActivityGuard& guard, Capture& capture);
    DriverHandle bind(ActorId owner, DriveMode mode, Logic initial);
    void drive(DriverHandle handle, ActorId owner, Logic value);
    void release(DriverHandle handle, ActorId owner);
    Logic read() const { return resolved_; }
    uint64_t binary() const;
    const sc_core::sc_event& changed_event() const { return changed_; }
    uint64_t contention() const { return contention_; }
    const std::vector<std::string>& diagnostics() const { return diagnostics_; }
    void rebind_capture(Capture& capture, uint32_t capture_id) { capture_ = &capture; capture_id_ = capture_id; }
    void set_fault(ipc::FaultKind kind, uint64_t bit_mask = 0xFFFFFFFFFFFFFFFFULL);
    void clear_fault();
    ipc::FaultKind fault_kind() const noexcept { return fault_kind_; }
    uint64_t fault_mask() const noexcept { return fault_mask_; }
private:
    struct Driver { ActorId owner; DriveMode mode; Logic staged; uint32_t generation{1}; bool active{true}; };
    Driver& validate(DriverHandle handle, ActorId owner);
    void validate_value(DriveMode mode, Logic value) const;
    void update() override;
    uint16_t id_;
    uint32_t capture_id_{};
    unsigned width_;
    Pull pull_;
    ActivityGuard& guard_;
    Capture* capture_;
    std::string label_;
    Logic resolved_;
    uint64_t contention_{};
    bool first_update_{true};
    ipc::FaultKind fault_kind_{ipc::FaultKind::none};
    uint64_t fault_mask_{0xFFFFFFFFFFFFFFFFULL};
    sc_core::sc_event changed_;
    std::vector<Driver> drivers_;
    std::vector<Logic> scratch_;
    std::vector<std::string> diagnostics_;
};
} // namespace vzlab
