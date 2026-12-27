#pragma once
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include "ipc/vga_visual.hpp"
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace vzlab::ipc {
struct PeerDisconnected : Error { using Error::Error; };
struct Fd {
    int value{-1};
    Fd() = default; explicit Fd(int fd) : value(fd) {}
    ~Fd(); Fd(Fd&& o) noexcept : value(std::exchange(o.value, -1)) {}
    Fd& operator=(Fd&& o) noexcept;
    Fd(const Fd&) = delete; Fd& operator=(const Fd&) = delete;
    explicit operator bool() const { return value >= 0; }
};
class Mapping {
public:
    Mapping() = default; explicit Mapping(int fd);
    ~Mapping(); Mapping(Mapping&&) noexcept; Mapping& operator=(Mapping&&) noexcept;
    Mapping(const Mapping&) = delete; Mapping& operator=(const Mapping&) = delete;
    Region& get() const { if (!data_) throw Error("unmapped IPC region"); return *data_; }
private: Region* data_{};
};
struct Shared {
    Fd memory, notify, response;
    Mapping mapping;
    Region& region() const { return mapping.get(); }
};
Shared create_shared(uint64_t generation, uint32_t role);
Shared receive_shared(int socket, uint32_t role, Message& hello);
bool send(int socket, const Message&, const std::vector<int>& fds = {});
bool receive(int socket, Message&, std::vector<Fd>* fds = nullptr);
void notify(int fd);
void drain(int fd);
bool wait(int fd, int timeout_ms);
void nonblocking(int fd);
Fd connect(const std::filesystem::path&);
Fd listen(const std::filesystem::path&);
uint64_t generation();
uint64_t monotonic_ns();
void publish_analyzer_status(Region&, const AnalyzerStatus&);
bool latest_analyzer_status(Region&, uint64_t generation, AnalyzerStatus&);
inline AnalyzerStatus latest_analyzer_status(Region& r) { AnalyzerStatus st{}; latest_analyzer_status(r, r.header.generation, st); return st; }
inline bool latest_analyzer_status(Region& r, AnalyzerStatus& out) { return latest_analyzer_status(r, r.header.generation, out); }
void append_analyzer_event(Region&, const EventSlot&);
bool read_event_slot(const EventSlot& slot, uint64_t ord, EventSlot& copy, uint64_t* seq_seen = nullptr) noexcept;
size_t read_analyzer_events(Region&, std::vector<EventSlot>& out, size_t max_count = analyzer_capacity);
struct AnalyzerReadCursor {
    uint64_t next_ord{0u};
    bool has_last{false};
    uint64_t last_time_ps{0u}, last_sequence{0u};
    uint32_t last_net_id{0u};
    void reset() noexcept { *this = AnalyzerReadCursor{}; }
};
size_t read_analyzer_events_since(Region&, AnalyzerReadCursor& cursor, std::vector<EventSlot>& out, size_t keep_max = analyzer_capacity);
void skip_analyzer_history(Region&, AnalyzerReadCursor& cursor, std::vector<EventSlot>& out);

struct VisualMapping {
    int fd{-1};
    BoardVisualRegion* region{nullptr};
    std::size_t bytes{0};
    VisualMapping() = default; ~VisualMapping() { reset(); }
    VisualMapping(VisualMapping&& o) noexcept : fd(std::exchange(o.fd, -1)), region(std::exchange(o.region, nullptr)), bytes(std::exchange(o.bytes, 0u)) {}
    VisualMapping& operator=(VisualMapping&& o) noexcept {
        if (this != &o) { reset(); fd = std::exchange(o.fd, -1); region = std::exchange(o.region, nullptr); bytes = std::exchange(o.bytes, 0u); }
        return *this;
    }
    VisualMapping(const VisualMapping&) = delete; VisualMapping& operator=(const VisualMapping&) = delete;
    void reset() noexcept;
    explicit operator bool() const noexcept { return fd >= 0 && region != nullptr; }
};

enum class BoardVisualAttachOutcome : uint8_t { Attached = 0, Rejected = 1, PeerDisconnected = 2, TimedOut = 3, TransportError = 4 };
bool create_board_visual_shared(uint32_t generation, uint32_t role, VisualMapping& out, std::string& error);
bool map_board_visual_fd(int fd, uint32_t expected_generation, uint32_t expected_role, VisualMapping& out, std::string& error);
bool send_board_visual_attach_reply(int sock_fd, const BoardVisualAttachReply& reply, int visual_fd, std::string& error);
BoardVisualAttachOutcome request_board_visual_shared_ex(int sock_fd, uint32_t generation, VisualMapping& out,
                                                        int timeout_ms, std::string& error, uint32_t* out_server_caps = nullptr);
bool request_board_visual_shared(int sock_fd, uint32_t generation, VisualMapping& out, int timeout_ms, std::string& error);

struct VgaMapping {
    int fd{-1};
    void* base{nullptr};
    std::size_t bytes{0};
    bool writable{false};
    VgaMapping() = default; ~VgaMapping() { reset(); }
    VgaMapping(VgaMapping&& o) noexcept
        : fd(std::exchange(o.fd, -1)), base(std::exchange(o.base, nullptr)), bytes(std::exchange(o.bytes, 0u)), writable(std::exchange(o.writable, false)) {}
    VgaMapping& operator=(VgaMapping&& o) noexcept {
        if (this != &o) { reset(); fd = std::exchange(o.fd, -1); base = std::exchange(o.base, nullptr); bytes = std::exchange(o.bytes, 0u); writable = std::exchange(o.writable, false); }
        return *this;
    }
    VgaMapping(const VgaMapping&) = delete; VgaMapping& operator=(const VgaMapping&) = delete;
    VgaVisualRegion* rw() const noexcept { return writable ? static_cast<VgaVisualRegion*>(base) : nullptr; }
    const VgaVisualRegion* ro() const noexcept { return static_cast<const VgaVisualRegion*>(base); }
    void reset() noexcept;
    explicit operator bool() const noexcept { return fd >= 0 && base != nullptr; }
};
bool create_vga_visual_shared(uint32_t generation, VgaMapping& out, std::string& error);
bool seal_vga_visual_future_write(int fd, std::string& error);
bool map_vga_visual_fd(int fd, uint32_t expected_generation, bool read_only, VgaMapping& out, std::string& error);
bool reopen_vga_fd_readonly(int rw_fd, Fd& out, std::string& error);
bool send_vga_visual_attach_reply(int sock_fd, const VgaVisualAttachReply& reply, int vga_fd, std::string& error);
BoardVisualAttachOutcome request_vga_visual_shared_ex(int sock_fd, uint32_t generation, VgaMapping& out,
                                                      int timeout_ms, std::string& error, uint32_t* out_reply_status = nullptr);
} // namespace vzlab::ipc
