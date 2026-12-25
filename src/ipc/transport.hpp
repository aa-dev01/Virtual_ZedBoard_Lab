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
bool read_event_slot(const EventSlot& slot, uint64_t ord, EventSlot& copy, uint64_t* seq_seen = nullptr) noexcept;
size_t read_analyzer_events(Region&, std::vector<EventSlot>& out, size_t max_count = analyzer_capacity);
// Incremental reader cursor. `next_ord` is the next ring ordinal to read; the last consumed
// event's identity lets the reader detect a Clear / worker restart that refilled the ring past
// `next_ord` before the next poll (an ordinal counter alone cannot see that).
struct AnalyzerReadCursor {
    uint64_t next_ord{0u};
    bool has_last{false};
    uint64_t last_time_ps{0u};
    uint64_t last_sequence{0u};
    uint32_t last_net_id{0u};
    void reset() noexcept { *this = AnalyzerReadCursor{}; }
};
// Appends the events published since the cursor (advancing it), keeping at most `keep_max`
// (default: the whole retained ring) of the newest events in `out`. A restarted ring (cursor
// went backwards, or the last consumed event no longer sits in its slot) and a ring overwrite
// that broke continuity both clear `out` so history is never stitched across lost events.
// Returns how many events were appended.
size_t read_analyzer_events_since(Region&, AnalyzerReadCursor& cursor, std::vector<EventSlot>& out, size_t keep_max = analyzer_capacity);
// Discards everything currently in the ring from the consumer's view (user Clear): `out` is
// emptied and the cursor parks at the present write position, so pre-Clear events never reappear
// while the worker has not processed the Clear yet.
void skip_analyzer_history(Region&, AnalyzerReadCursor& cursor, std::vector<EventSlot>& out);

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
    std::string& error,
    uint32_t* out_server_caps = nullptr);
bool request_board_visual_shared(int sock_fd, uint32_t generation, VisualMapping& out, int timeout_ms, std::string& error);

// Phase 7 M4 companion VGA region (src/ipc/vga_visual.hpp). The worker maps the
// memfd read-write; clients receive a read-only reopen of the same memfd.
struct VgaMapping {
    int fd{-1};
    void* base{nullptr};
    std::size_t bytes{0};
    bool writable{false};

    VgaMapping() = default;
    ~VgaMapping() { reset(); }
    VgaMapping(VgaMapping&& other) noexcept
        : fd(std::exchange(other.fd, -1)),
          base(std::exchange(other.base, nullptr)),
          bytes(std::exchange(other.bytes, 0u)),
          writable(std::exchange(other.writable, false)) {}
    VgaMapping& operator=(VgaMapping&& other) noexcept {
        if (this != &other) {
            reset();
            fd = std::exchange(other.fd, -1);
            base = std::exchange(other.base, nullptr);
            bytes = std::exchange(other.bytes, 0u);
            writable = std::exchange(other.writable, false);
        }
        return *this;
    }
    VgaMapping(const VgaMapping&) = delete;
    VgaMapping& operator=(const VgaMapping&) = delete;

    VgaVisualRegion* rw() const noexcept { return writable ? static_cast<VgaVisualRegion*>(base) : nullptr; }
    const VgaVisualRegion* ro() const noexcept { return static_cast<const VgaVisualRegion*>(base); }
    void reset() noexcept;
    explicit operator bool() const noexcept { return fd >= 0 && base != nullptr; }
};

// memfd "vzlab_vga_visual" (CLOEXEC, initially sealed GROW|SHRINK so the spawned
// worker can map RW before sealing), mapped read-write and initialized.
bool create_vga_visual_shared(uint32_t generation, VgaMapping& out, std::string& error);
// Seals the VGA memfd against future writable mappings and file writes
// (F_SEAL_FUTURE_WRITE | F_SEAL_SEAL) once RW mappings are established.
bool seal_vga_visual_future_write(int fd, std::string& error);
// Validates seals (GROW|SHRINK for RW; GROW|SHRINK|FUTURE_WRITE|SEAL for RO),
// regular-file type, size, access mode (read_only requires an O_RDONLY
// descriptor and maps PROT_READ) and header. Duplicates `fd` with FD_CLOEXEC
// on success; never closes the caller's `fd`.
bool map_vga_visual_fd(int fd, uint32_t expected_generation, bool read_only, VgaMapping& out, std::string& error);
// Opens a fresh O_RDONLY description of `rw_fd`'s memfd via /proc/self/fd and
// verifies it names the same inode.
bool reopen_vga_fd_readonly(int rw_fd, Fd& out, std::string& error);
bool send_vga_visual_attach_reply(int sock_fd, const VgaVisualAttachReply& reply, int vga_fd, std::string& error);
BoardVisualAttachOutcome request_vga_visual_shared_ex(
    int sock_fd,
    uint32_t generation,
    VgaMapping& out,
    int timeout_ms,
    std::string& error,
    uint32_t* out_reply_status = nullptr);
} // namespace vzlab::ipc
