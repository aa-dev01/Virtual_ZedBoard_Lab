#pragma once

#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace vzlab::bench::d3d {

class VerifiedControlClient {
public:
    explicit VerifiedControlClient(
        const std::filesystem::path& path,
        const std::atomic<bool>* cancel = nullptr);

    uint64_t generation() const { return shared_.region().header.generation; }
    int socket_fd() const { return socket_.value; }
    int event_fd() const { return shared_.notify.value; }
    ipc::Region& region() { return shared_.region(); }

    bool visual_attached() const noexcept { return visual_attached_ && visual_mapping_.region != nullptr; }
    bool read_visual(ipc::BoardVisualState& out) const noexcept;
    bool vga_attached() const noexcept { return vga_attached_ && static_cast<bool>(vga_mapping_); }
    const ipc::VgaVisualRegion* vga_region() const noexcept { return vga_attached() ? vga_mapping_.ro() : nullptr; }

    void close() noexcept;
    bool send(ipc::Message message);
    std::vector<ipc::Message> receive();
    bool snapshot(ipc::Snapshot& out);

private:
    void connect_v11_session(const std::filesystem::path& path, ipc::Message& hello_out, const std::atomic<bool>* cancel);
    void try_attach_vga(uint32_t gen, const std::atomic<bool>* cancel) noexcept;
    void drain_late_visual_attach_replies() const noexcept;

    ipc::Fd socket_;
    ipc::Shared shared_;
    ipc::VisualMapping visual_mapping_{};
    bool visual_attached_{false};
    ipc::VgaMapping vga_mapping_{};
    bool vga_attached_{false};
};

} // namespace vzlab::bench::d3d
