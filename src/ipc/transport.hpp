#pragma once
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace vzlab::ipc {
struct Fd {
    int value{-1};
    Fd()=default; explicit Fd(int fd):value(fd){}
    ~Fd(); Fd(Fd&& other) noexcept:value(std::exchange(other.value,-1)){}
    Fd& operator=(Fd&& other) noexcept;
    Fd(const Fd&)=delete; Fd& operator=(const Fd&)=delete;
    explicit operator bool() const { return value>=0; }
};
class Mapping {
public:
    Mapping()=default; explicit Mapping(int fd);
    ~Mapping(); Mapping(Mapping&&) noexcept; Mapping& operator=(Mapping&&) noexcept;
    Mapping(const Mapping&)=delete; Mapping& operator=(const Mapping&)=delete;
    Region& get() const { if(!data_) throw Error("unmapped IPC region"); return *data_; }
private: Region* data_{};
};
struct Shared {
    Fd memory, notify, response;
    Mapping mapping;
    Region& region() const { return mapping.get(); }
};
Shared create_shared(uint64_t generation,uint32_t role);
Shared receive_shared(int socket,uint32_t role,Message& hello);
bool send(int socket,const Message&,const std::vector<int>& fds={});
bool receive(int socket,Message&,std::vector<Fd>* fds=nullptr);
void notify(int fd);
void drain(int fd);
bool wait(int fd,int timeout_ms);
void nonblocking(int fd);
Fd connect(const std::filesystem::path&);
Fd listen(const std::filesystem::path&);
uint64_t generation();
uint64_t monotonic_ns();
void publish_analyzer_status(Region&, const AnalyzerStatus&);
bool latest_analyzer_status(Region&, uint64_t generation, AnalyzerStatus&);
inline AnalyzerStatus latest_analyzer_status(Region& r) {
    AnalyzerStatus st{};
    latest_analyzer_status(r, r.header.generation, st);
    return st;
}
inline bool latest_analyzer_status(Region& r, AnalyzerStatus& out) {
    return latest_analyzer_status(r, r.header.generation, out);
}
void append_analyzer_event(Region&, const EventSlot&);
size_t read_analyzer_events(Region&, std::vector<EventSlot>& out, size_t max_count = analyzer_capacity);

// Additive IPC v12 BoardVisualRegion transport (preserves v11 wire protocol intact).
struct VisualMapping {
    int fd{-1};
    BoardVisualRegion* region{nullptr};
    std::size_t bytes{0};

    VisualMapping() = default;
    ~VisualMapping() { reset(); }
    VisualMapping(VisualMapping&& other) noexcept
        : fd(std::exchange(other.fd, -1)),
          region(std::exchange(other.region, nullptr)),
          bytes(std::exchange(other.bytes, 0u)) {}
    VisualMapping& operator=(VisualMapping&& other) noexcept {
        if (this != &other) {
            reset();
            fd = std::exchange(other.fd, -1);
            region = std::exchange(other.region, nullptr);
            bytes = std::exchange(other.bytes, 0u);
        }
        return *this;
    }
    VisualMapping(const VisualMapping&) = delete;
    VisualMapping& operator=(const VisualMapping&) = delete;

    void reset() noexcept;
    explicit operator bool() const noexcept { return fd >= 0 && region != nullptr; }
};

enum class BoardVisualAttachOutcome : uint8_t {
    Attached = 0,
    Rejected = 1,
    PeerDisconnected = 2,
    TimedOut = 3,
    TransportError = 4,
};

bool create_board_visual_shared(uint32_t generation, uint32_t role, VisualMapping& out, std::string& error);
// Validates seals, size, and header on `fd` and maps it into `out`.
// Duplicates `fd` with FD_CLOEXEC on success; never closes the caller's `fd`.
bool map_board_visual_fd(int fd, uint32_t expected_generation, uint32_t expected_role, VisualMapping& out, std::string& error);
bool send_board_visual_attach_reply(int sock_fd, const BoardVisualAttachReply& reply, int visual_fd, std::string& error);
BoardVisualAttachOutcome request_board_visual_shared_ex(
    int sock_fd,
    uint32_t generation,
    VisualMapping& out,
    int timeout_ms,
    std::string& error);
bool request_board_visual_shared(int sock_fd, uint32_t generation, VisualMapping& out, int timeout_ms, std::string& error);
} // namespace vzlab::ipc
