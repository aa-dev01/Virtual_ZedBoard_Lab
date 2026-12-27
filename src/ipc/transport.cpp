#include "ipc/transport.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/memfd.h>
#ifndef F_SEAL_FUTURE_WRITE
#define F_SEAL_FUTURE_WRITE 0x0010U
#endif
#include <new>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace vzlab::ipc {
namespace {
[[noreturn]] void failed(const char* op) { throw Error(std::string(op) + ": " + std::strerror(errno)); }
sockaddr_un address(const std::filesystem::path& path) {
    sockaddr_un addr{}; addr.sun_family = AF_UNIX;
    if (path.string().size() >= sizeof(addr.sun_path)) throw Error("AF_UNIX path too long");
    std::memcpy(addr.sun_path, path.c_str(), path.string().size() + 1);
    return addr;
}
bool analyzer_status_newer(const AnalyzerStatus& a, const AnalyzerStatus& b) noexcept {
    return a.status_seq > b.status_seq ||
           (a.status_seq == b.status_seq && (a.config_epoch + a.written_events > b.config_epoch + b.written_events));
}
void collect_scm_rights(msghdr& pkt, std::vector<Fd>& out) {
    for (auto* c = CMSG_FIRSTHDR(&pkt); c; c = CMSG_NXTHDR(&pkt, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len >= CMSG_LEN(0)) {
            const std::size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
            const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
            for (std::size_t i = 0; i < n; ++i) {
                int rfd = -1; std::memcpy(&rfd, raw + i * sizeof(int), sizeof(int));
                if (rfd >= 0) out.emplace_back(rfd);
            }
        }
    }
}
template <typename T> void relaxed_store(T& f, T v) noexcept { std::atomic_ref<T>(f).store(v, std::memory_order_relaxed); }
template <typename T> T relaxed_load(const T& f) noexcept { return std::atomic_ref<T>(const_cast<T&>(f)).load(std::memory_order_relaxed); }
bool same_event(const AnalyzerReadCursor& c, const EventSlot& e) noexcept {
    return c.last_time_ps == e.time_ps && c.last_sequence == e.sequence && c.last_net_id == e.net_id;
}
void remember_last(AnalyzerReadCursor& c, const EventSlot& e) noexcept {
    c.has_last = true; c.last_time_ps = e.time_ps; c.last_sequence = e.sequence; c.last_net_id = e.net_id;
}
bool fail_err(std::string& error, std::string msg) { error = std::move(msg); return false; }

bool create_sealed_memfd(const char* name, std::size_t size, int seals, const char* label,
                         Fd& out_fd, void*& out_map, std::string& error) {
    Fd mem(memfd_create(name, MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (!mem) return fail_err(error, std::string("memfd_create ") + label + " failed: " + std::strerror(errno));
    if (ftruncate(mem.value, static_cast<off_t>(size)) < 0)
        return fail_err(error, std::string("ftruncate ") + label + " failed: " + std::strerror(errno));
    if (fcntl(mem.value, F_ADD_SEALS, seals) < 0)
        return fail_err(error, std::string("seal ") + label + " memfd failed: " + std::strerror(errno));
    void* mapped = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, mem.value, 0);
    if (mapped == MAP_FAILED)
        return fail_err(error, std::string("mmap ") + label + " failed: " + std::strerror(errno));
    out_fd = std::move(mem); out_map = mapped;
    return true;
}

template <typename ValidateFn>
bool map_sealed_memfd(int fd, std::size_t size, int req_seals, const char* seals_err, int req_accmode,
                      const char* acc_err, int prot, const char* label, ValidateFn&& validate_hdr,
                      int& out_dup_fd, void*& out_map, std::string& error) {
    const int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & req_seals) != req_seals) return fail_err(error, seals_err);
    struct stat st{};
    if (fstat(fd, &st) < 0) return fail_err(error, std::string("fstat ") + label + " fd failed: " + std::strerror(errno));
    if (!S_ISREG(st.st_mode)) return fail_err(error, std::string(label) + " fd is not a regular memfd");
    if (st.st_size != static_cast<off_t>(size)) return fail_err(error, std::string(label) + " region size mismatch");
    if (req_accmode >= 0) {
        const int fl = fcntl(fd, F_GETFL);
        if (fl < 0) return fail_err(error, std::string("F_GETFL ") + label + " fd failed: " + std::strerror(errno));
        if ((fl & O_ACCMODE) != req_accmode) return fail_err(error, acc_err);
    }
    void* mapped = mmap(nullptr, size, prot, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) return fail_err(error, std::string("mmap ") + label + " fd failed: " + std::strerror(errno));
    if (!validate_hdr(mapped)) { ::munmap(mapped, size); return fail_err(error, std::string(label) + " header validation failed"); }
    const int dup_fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (dup_fd < 0) { ::munmap(mapped, size); return fail_err(error, std::string("dup ") + label + " fd failed: " + std::strerror(errno)); }
    out_dup_fd = dup_fd; out_map = mapped;
    return true;
}

template <typename Reply>
bool send_attach_reply_impl(int sock_fd, const Reply& reply, int attach_fd, const char* label, std::string& error) {
    error.clear();
    if (sock_fd < 0) { errno = EBADF; return fail_err(error, std::string("invalid socket descriptor for ") + label + " attach reply"); }
    iovec data{const_cast<Reply*>(&reply), sizeof(reply)};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    msghdr pkt{}; pkt.msg_iov = &data; pkt.msg_iovlen = 1;
    if (attach_fd >= 0 && reply.status == 0u) {
        pkt.msg_control = control; pkt.msg_controllen = CMSG_SPACE(sizeof(int));
        auto* c = CMSG_FIRSTHDR(&pkt);
        c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(c), &attach_fd, sizeof(int));
    }
    ssize_t n = -1;
    do { n = sendmsg(sock_fd, &pkt, MSG_DONTWAIT | MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    if (n != static_cast<ssize_t>(sizeof(reply))) {
        const int e = n < 0 ? errno : EIO;
        errno = e;
        return fail_err(error, std::string("sendmsg ") + label + " attach reply failed: " + std::strerror(e));
    }
    return true;
}

template <typename Req, typename Reply>
BoardVisualAttachOutcome exchange_attach_handshake(int sock_fd, const Req& req, Reply& reply,
                                                   std::vector<Fd>& fds, int timeout_ms, const char* label, std::string& error) {
    using Out = BoardVisualAttachOutcome;
    fds.clear();
    const uint64_t deadline = monotonic_ns() + static_cast<uint64_t>(std::max(0, timeout_ms)) * 1'000'000ULL;
    auto rem_ms = [deadline]() -> int {
        const uint64_t now = monotonic_ns();
        if (now >= deadline) return 0;
        const uint64_t d = (deadline - now + 999'999ULL) / 1'000'000ULL;
        return d > static_cast<uint64_t>(INT32_MAX) ? INT32_MAX : static_cast<int>(d);
    };
    auto wait_ev = [&](short ev) -> int {
        for (;;) {
            const int r = rem_ms();
            if (r <= 0) return 0;
            pollfd p{sock_fd, ev, 0};
            const int pr = poll(&p, 1, r);
            if (pr < 0 && errno == EINTR) continue;
            return pr < 0 ? -1 : (pr == 0 ? 0 : 1);
        }
    };
    iovec siov{const_cast<Req*>(&req), sizeof(req)};
    msghdr spkt{}; spkt.msg_iov = &siov; spkt.msg_iovlen = 1;
    for (;;) {
        const ssize_t sent = sendmsg(sock_fd, &spkt, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (sent == static_cast<ssize_t>(sizeof(req))) break;
        if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            const int w = errno == EINTR ? (rem_ms() > 0 ? 1 : 0) : wait_ev(POLLOUT);
            if (w == 0) { error = std::string("timed out sending ") + label + " attach request"; return Out::TimedOut; }
            if (w < 0) { error = std::string("poll POLLOUT failed: ") + std::strerror(errno); return Out::TransportError; }
            continue;
        }
        const int e = sent < 0 ? errno : EIO;
        error = std::string("sendmsg ") + label + " attach request failed: " + std::strerror(e);
        return (sent < 0 && (e == EPIPE || e == ECONNRESET)) ? Out::PeerDisconnected : Out::TransportError;
    }
    for (;;) {
        const int w = wait_ev(POLLIN);
        if (w == 0) { error = std::string("timed out waiting for ") + label + " attach reply"; return Out::TimedOut; }
        if (w < 0) { error = std::string("poll POLLIN ") + label + " attach reply failed: " + std::strerror(errno); return Out::TransportError; }
        iovec riov{&reply, sizeof(reply)};
        alignas(cmsghdr) char ctl[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr rpkt{}; rpkt.msg_iov = &riov; rpkt.msg_iovlen = 1; rpkt.msg_control = ctl; rpkt.msg_controllen = sizeof(ctl);
        ssize_t n = -1;
        do { n = recvmsg(sock_fd, &rpkt, MSG_CMSG_CLOEXEC | MSG_DONTWAIT); } while (n < 0 && errno == EINTR);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (rem_ms() <= 0) { error = std::string("timed out waiting for ") + label + " attach reply"; return Out::TimedOut; }
            continue;
        }
        if (n < 0) {
            const int e = errno;
            error = std::string("recvmsg ") + label + " attach reply failed: " + std::strerror(e);
            return (e == ECONNRESET || e == EPIPE) ? Out::PeerDisconnected : Out::TransportError;
        }
        collect_scm_rights(rpkt, fds);
        if (n == 0) { error = std::string("peer closed socket during ") + label + " attach handshake"; return Out::PeerDisconnected; }
        if (n != static_cast<ssize_t>(sizeof(reply)) || (rpkt.msg_flags & (MSG_TRUNC | MSG_CTRUNC))) {
            error = std::string("malformed ") + label + " attach reply packet"; return Out::TransportError;
        }
        return Out::Attached;
    }
}
} // namespace

Fd::~Fd() { if (value >= 0) ::close(value); }
Fd& Fd::operator=(Fd&& o) noexcept { if (this != &o) { if (value >= 0) ::close(value); value = std::exchange(o.value, -1); } return *this; }
Mapping::Mapping(int fd) {
    struct stat st{};
    if (fstat(fd, &st) < 0) failed("fstat memfd");
    if (st.st_size != sizeof(Region)) throw Error("IPC region size mismatch");
    const int seals = fcntl(fd, F_GET_SEALS);
    if (seals < 0 || (seals & (F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL)) != (F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL))
        throw Error("IPC memfd size is not sealed");
    auto* p = mmap(nullptr, sizeof(Region), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) failed("mmap");
    data_ = static_cast<Region*>(p);
}
Mapping::~Mapping() { if (data_) munmap(data_, sizeof(Region)); }
Mapping::Mapping(Mapping&& o) noexcept : data_(std::exchange(o.data_, nullptr)) {}
Mapping& Mapping::operator=(Mapping&& o) noexcept {
    if (this != &o) { if (data_) munmap(data_, sizeof(Region)); data_ = std::exchange(o.data_, nullptr); }
    return *this;
}
void validate(const Region& r, uint64_t gen, uint32_t role) {
#if !defined(__linux__) || !defined(__x86_64__)
    throw Error("IPC platform requires qualified Linux x86-64 atomics");
#endif
    const auto& h = r.header;
    if (h.magic_value != magic || h.layout_version != version || h.header_bytes != sizeof(Header) ||
        h.region_bytes != sizeof(Region) || !gen || h.generation != gen || h.commands_offset != offsetof(Region, commands) ||
        h.acks_offset != offsetof(Region, acks) || h.slots_offset != offsetof(Region, slots) ||
        h.analyzer_offset != offsetof(Region, analyzer) || h.slot_bytes != sizeof(Slot) ||
        h.slot_count != snapshot_slots || h.capacity != queue_size || h.role != role)
        throw Error("invalid IPC layout or stale generation");
}
Shared create_shared(uint64_t gen, uint32_t role) {
    Shared s; s.memory = Fd(memfd_create("vzlab-ipc-v3", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (!s.memory || ftruncate(s.memory.value, sizeof(Region)) < 0) failed("create memfd");
    if (fcntl(s.memory.value, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) < 0) failed("seal memfd");
    s.mapping = Mapping(s.memory.value);
    auto& r = *new (&s.region()) Region{};
    r.header.region_bytes = sizeof(Region); r.header.generation = gen; r.header.role = role;
    r.header.commands_offset = offsetof(Region, commands); r.header.acks_offset = offsetof(Region, acks);
    r.header.slots_offset = offsetof(Region, slots); r.header.analyzer_offset = offsetof(Region, analyzer);
    r.header.slot_bytes = sizeof(Slot); store(r.alive, 1);
    s.notify = Fd(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
    s.response = Fd(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
    if (!s.notify || !s.response) failed("eventfd");
    validate(r, gen, role);
    return s;
}
bool publish(Region& r, Snapshot value) {
    for (auto& slot : r.slots) {
        bool owned = claim(slot.ownership, free_slot, writing);
        if (!owned && claim(slot.ownership, ready, writing)) { store(r.dropped, load(r.dropped) + 1); owned = true; }
        if (owned) { value.dropped = load(r.dropped); slot.value = value; store(slot.ownership, ready); return true; }
    }
    store(r.dropped, load(r.dropped) + 1);
    return false;
}
bool latest(Region& r, uint64_t gen, Snapshot& out) {
    validate(r, gen, r.header.role);
    bool found = false;
    for (auto& slot : r.slots) if (claim(slot.ownership, ready, reading)) {
        const auto value = slot.value; store(slot.ownership, free_slot);
        if (value.generation != gen) throw Error("stale snapshot generation");
        if (value.mode > 3 || (!value.mode && value.qemu_pid) || value.qemu_pid > INT32_MAX ||
            value.state < State::paused || value.state > State::exited || value.sda_o > 1 || value.sda_oe > 1)
            throw Error("malformed snapshot state");
        const auto& u = value.uart;
        if (u.state > 2 || u.reserved || u.endpoint[sizeof(u.endpoint) - 1] || u.input_pending > 4096 || u.output_pending > 4096 ||
            (u.state && (!value.mode || u.generation != gen)) || (u.state == 1 && !u.endpoint[0]) || (u.state != 1 && u.endpoint[0]))
            throw Error("malformed UART snapshot");
        constexpr unsigned widths[]{1,1,8,1,1,1,1,8,8,8,1,1,1,8,1,1,8,5,8,7,7};
        constexpr unsigned arm_w[]{1,1,0,0,0,0,0,32,0,0,0,0,1,32,0,0,8,5,8,0,0};
        constexpr unsigned dma_w[]{1,1,0,0,0,0,0,32,0,0,0,0,1,32,0,0,8,5,8,32,32};
        const bool i2c = value.mode && value.signals[8].width == 32;
        if (value.boundary && value.mode && (value.signals[9].width != (i2c ? 32 : 0) || value.signals[10].width != (i2c ? 1 : 0) || value.signals[11].width != (i2c ? 1 : 0)))
            throw Error("malformed I2C role group");
        const bool spi = value.mode && value.signals[14].width == 32;
        if (value.boundary && value.mode && value.signals[15].width != (spi ? 32 : 0)) throw Error("malformed SPI role pair");
        for (size_t n = 0; n < signal_count; ++n) {
            const auto& v = value.signals[n];
            const unsigned exp = (i2c && (n == 8 || n == 9)) ? 32 : (i2c && (n == 10 || n == 11)) ? 1 : (spi && (n == 14 || n == 15)) ? 32 : (value.mode >= 2 ? dma_w[n] : value.mode ? arm_w[n] : widths[n]);
            if (v.reserved || (value.boundary && v.width != exp) || v.width > 64) throw Error("malformed snapshot signal width");
            const auto mask = v.width == 64 ? UINT64_MAX : v.width ? (uint64_t{1} << v.width) - 1 : 0;
            if (((v.bits | v.x | v.z) & ~mask) || (v.bits & v.x) || (v.bits & v.z) || (v.x & v.z))
                throw Error("malformed four-state snapshot value");
        }
        if (!found || value.serial > out.serial) { out = value; found = true; }
    }
    return found;
}
bool send(int fd, const Message& message, const std::vector<int>& descriptors) {
    if (descriptors.size() > 3) throw Error("too many IPC descriptors");
    iovec data{const_cast<Message*>(&message), sizeof(message)};
    alignas(cmsghdr) char control[CMSG_SPACE(3 * sizeof(int))]{};
    msghdr packet{}; packet.msg_iov = &data; packet.msg_iovlen = 1;
    if (!descriptors.empty()) {
        packet.msg_control = control; packet.msg_controllen = CMSG_SPACE(descriptors.size() * sizeof(int));
        auto* c = CMSG_FIRSTHDR(&packet);
        c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(descriptors.size() * sizeof(int));
        std::memcpy(CMSG_DATA(c), descriptors.data(), descriptors.size() * sizeof(int));
    }
    ssize_t n = -1;
    do { n = sendmsg(fd, &packet, MSG_DONTWAIT | MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return false;
    if (n < 0 && (errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN))
        throw PeerDisconnected(std::string("sendmsg: ") + std::strerror(errno));
    if (n != static_cast<ssize_t>(sizeof(message))) failed("sendmsg");
    return true;
}
bool receive(int fd, Message& message, std::vector<Fd>* descriptors) {
    iovec data{&message, sizeof(message)};
    alignas(cmsghdr) char control[CMSG_SPACE(8 * sizeof(int))]{};
    msghdr packet{}; packet.msg_iov = &data; packet.msg_iovlen = 1; packet.msg_control = control; packet.msg_controllen = sizeof(control);
    ssize_t n = -1;
    do { n = recvmsg(fd, &packet, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); } while (n < 0 && errno == EINTR);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return false;
    if (n < 0) failed("recvmsg");
    std::vector<Fd> received;
    collect_scm_rights(packet, received);
    if (!n) throw Error("peer disconnected: outstanding commands have session-loss outcome");
    if (n != static_cast<ssize_t>(sizeof(message)) || (packet.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) ||
        message.magic_value != magic || message.layout_version != version || (!descriptors && !received.empty()))
        throw Error("malformed IPC packet");
    if (descriptors) *descriptors = std::move(received);
    return true;
}
Shared receive_shared(int socket, uint32_t role, Message& hello) {
    if (!wait(socket, 2000)) throw Error("IPC setup timeout");
    std::vector<Fd> descriptors;
    if (!receive(socket, hello, &descriptors)) throw Error("missing IPC hello");
    if (hello.kind != Kind::hello || descriptors.size() != (role == 1 ? 3u : 2u)) throw Error("invalid IPC setup descriptors");
    Shared s; s.memory = std::move(descriptors[0]); s.notify = std::move(descriptors[1]);
    if (role == 1) s.response = std::move(descriptors[2]);
    s.mapping = Mapping(s.memory.value); validate(s.region(), hello.generation, role);
    for (int fd : {s.notify.value, s.response.value}) if (fd >= 0) {
        char path[64]{}, target[128]{};
        std::snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
        const auto n = readlink(path, target, sizeof(target) - 1);
        if (n < 0 || std::string(target, static_cast<size_t>(n)) != "anon_inode:[eventfd]" || !(fcntl(fd, F_GETFL) & O_NONBLOCK))
            throw Error("IPC notification is not nonblocking eventfd");
    }
    return s;
}
void notify(int fd) {
    uint64_t one = 1; ssize_t n;
    do { n = ::write(fd, &one, 8); } while (n < 0 && errno == EINTR);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) failed("notify eventfd");
}
void drain(int fd) {
    uint64_t count;
    for (;;) {
        const ssize_t n = ::read(fd, &count, 8);
        if (n == 8 || (n < 0 && errno == EINTR)) continue;
        if (n == 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) return;
        failed("drain eventfd");
    }
}
bool wait(int fd, int timeout) {
    pollfd p{fd, POLLIN, 0}; int r;
    do { r = poll(&p, 1, timeout); } while (r < 0 && errno == EINTR);
    if (r < 0) failed("poll");
    return r > 0;
}
void nonblocking(int fd) { if (fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) failed("nonblocking socket"); }
Fd connect(const std::filesystem::path& path) {
    Fd fd(socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!fd) failed("socket supervisor");
    const auto addr = address(path);
    const auto deadline = monotonic_ns() + 1'000'000'000ULL;
    if (::connect(fd.value, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) return fd;
    if (errno != EINPROGRESS) failed("connect supervisor");
    pollfd p{fd.value, POLLOUT, 0};
    for (;;) {
        const auto now = monotonic_ns();
        if (now >= deadline) throw Error("connect supervisor: timed out");
        const int rc = poll(&p, 1, static_cast<int>((deadline - now + 999999) / 1000000));
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) failed("poll supervisor");
        if (!rc) throw Error("connect supervisor: timed out");
        int err = 0; socklen_t sz = sizeof(err);
        if (getsockopt(fd.value, SOL_SOCKET, SO_ERROR, &err, &sz) < 0) failed("supervisor SO_ERROR");
        if (err) { errno = err; failed("connect supervisor"); }
        return fd;
    }
}
Fd listen(const std::filesystem::path& path) {
    Fd fd(socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    const auto addr = address(path);
    if (!fd || bind(fd.value, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0)
        failed("bind supervisor (existing path is never removed)");
    if (chmod(path.c_str(), 0600) < 0 || ::listen(fd.value, 8) < 0) failed("listen supervisor");
    return fd;
}
uint64_t generation() { uint64_t g = 0; while (!g) if (getrandom(&g, sizeof(g), 0) != sizeof(g)) failed("getrandom generation"); return g; }
uint64_t monotonic_ns() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void publish_analyzer_status(Region& r, const AnalyzerStatus& status) {
    auto write_slot = [&](auto& slot) { slot.value = status; store(slot.ownership, ready); };
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        for (auto& slot : r.analyzer.status_slots) if (claim(slot.ownership, free_slot, writing)) { write_slot(slot); return; }
        size_t ready_count = 0, oldest_idx = 0;
        AnalyzerStatus oldest_val{};
        for (size_t i = 0; i < r.analyzer.status_slots.size(); ++i) {
            auto& slot = r.analyzer.status_slots[i];
            const auto st = load(slot.ownership);
            if (st == free_slot && claim(slot.ownership, free_slot, writing)) { write_slot(slot); return; }
            if (st == ready) {
                const AnalyzerStatus v = slot.value;
                if (!ready_count || analyzer_status_newer(oldest_val, v)) { oldest_idx = i; oldest_val = v; }
                ++ready_count;
            }
        }
        if (ready_count >= 2 && claim(r.analyzer.status_slots[oldest_idx].ownership, ready, writing)) {
            write_slot(r.analyzer.status_slots[oldest_idx]); return;
        }
    }
    for (auto& slot : r.analyzer.status_slots) if (claim(slot.ownership, free_slot, writing)) { write_slot(slot); return; }
}

bool latest_analyzer_status(Region& r, uint64_t gen, AnalyzerStatus& out) {
    static_assert(snapshot_slots <= 32, "writing_mask requires snapshot_slots <= 32");
    validate(r, gen, r.header.role);
    bool found = false; uint32_t prev_mask = 0;
    for (unsigned pass = 0; pass < 8; ++pass) {
        uint32_t mask = 0; bool claimed_any = false;
        for (size_t i = 0; i < r.analyzer.status_slots.size(); ++i) {
            auto& slot = r.analyzer.status_slots[i];
            const auto st = load(slot.ownership);
            if (st == writing) { mask |= (uint32_t{1} << i); continue; }
            if (st == ready) {
                if (claim(slot.ownership, ready, reading)) {
                    const auto val = slot.value; store(slot.ownership, free_slot); claimed_any = true;
                    if (!found || analyzer_status_newer(val, out)) { out = val; found = true; }
                } else mask |= (uint32_t{1} << i);
            }
        }
        if (!mask || (pass > 0 && !claimed_any && (mask & (mask - 1u)) == 0u && mask == prev_mask)) break;
        prev_mask = mask;
    }
    return found;
}

bool read_event_slot(const EventSlot& s, uint64_t ord, EventSlot& c, uint64_t* seq_seen) noexcept {
    std::atomic_ref<uint64_t> seq(const_cast<uint64_t&>(s.write_seq));
    const uint64_t s1 = seq.load(std::memory_order_acquire);
    c.write_seq = s1; c.time_ps = relaxed_load(s.time_ps); c.local_delta = relaxed_load(s.local_delta);
    c.sequence = relaxed_load(s.sequence); c.net_id = relaxed_load(s.net_id); c.flags = relaxed_load(s.flags);
    c.value.bits = relaxed_load(s.value.bits); c.value.x = relaxed_load(s.value.x); c.value.z = relaxed_load(s.value.z);
    c.value.width = relaxed_load(s.value.width); c.value.reserved = relaxed_load(s.value.reserved);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t s2 = seq.load(std::memory_order_relaxed);
    if (seq_seen) *seq_seen = (s1 == s2) ? s1 : 0u;
    return s1 == s2 && s1 == 2 * (ord + 1);
}

void append_analyzer_event(Region& r, const EventSlot& s) {
    const uint64_t ord = load(r.analyzer.write_cursor);
    auto& t = r.analyzer.events[ord % analyzer_capacity];
    std::atomic_ref<uint64_t> seq(t.write_seq);
    seq.store(2 * ord + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    relaxed_store(t.time_ps, s.time_ps); relaxed_store(t.local_delta, s.local_delta);
    relaxed_store(t.sequence, s.sequence); relaxed_store(t.net_id, s.net_id); relaxed_store(t.flags, s.flags);
    relaxed_store(t.value.bits, s.value.bits); relaxed_store(t.value.x, s.value.x); relaxed_store(t.value.z, s.value.z);
    relaxed_store(t.value.width, s.value.width); relaxed_store(t.value.reserved, s.value.reserved);
    seq.store(2 * (ord + 1), std::memory_order_release);
    store(r.analyzer.write_cursor, ord + 1);
}

size_t read_analyzer_events(Region& r, std::vector<EventSlot>& out, size_t max_count) {
    out.clear();
    const uint64_t cursor = load(r.analyzer.write_cursor);
    uint64_t start = cursor > analyzer_capacity ? (cursor - analyzer_capacity) : 0;
    if (cursor - start > max_count) start = cursor - max_count;
    out.reserve(cursor - start);
    for (uint64_t ord = start; ord < cursor; ++ord) {
        EventSlot copy;
        if (read_event_slot(r.analyzer.events[ord % analyzer_capacity], ord, copy)) out.push_back(copy);
    }
    return out.size();
}

size_t read_analyzer_events_since(Region& r, AnalyzerReadCursor& cur, std::vector<EventSlot>& out, size_t keep_max) {
    const uint64_t cursor = load(r.analyzer.write_cursor);
    const uint64_t ring_start = cursor > analyzer_capacity ? (cursor - analyzer_capacity) : 0;
    bool restarted = cursor < cur.next_ord;
    if (!restarted && cur.next_ord > 0u && cur.has_last && cur.next_ord - 1u >= ring_start) {
        const uint64_t last_ord = cur.next_ord - 1u;
        EventSlot probe; uint64_t seq_seen = 0u;
        if (read_event_slot(r.analyzer.events[last_ord % analyzer_capacity], last_ord, probe, &seq_seen))
            restarted = !same_event(cur, probe);
        else if (seq_seen != 0u && seq_seen < 2 * (last_ord + 1)) restarted = true;
    }
    if (restarted) { out.clear(); cur.reset(); }
    if (cur.next_ord < ring_start) { out.clear(); cur.next_ord = ring_start; }
    size_t appended = 0; bool lost = false;
    for (uint64_t ord = cur.next_ord; ord < cursor; ++ord) {
        EventSlot copy;
        if (read_event_slot(r.analyzer.events[ord % analyzer_capacity], ord, copy)) { out.push_back(copy); ++appended; }
        else { lost = true; out.clear(); appended = 0u; }
    }
    cur.next_ord = cursor;
    if (appended > 0u) remember_last(cur, out.back());
    else if (lost) cur.has_last = false;
    const size_t cap = keep_max == 0 ? analyzer_capacity : keep_max;
    if (out.size() > cap) out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(out.size() - cap));
    return appended;
}

void skip_analyzer_history(Region& r, AnalyzerReadCursor& cur, std::vector<EventSlot>& out) {
    out.clear(); cur.reset();
    const uint64_t cursor = load(r.analyzer.write_cursor);
    cur.next_ord = cursor;
    if (cursor > 0u) {
        EventSlot probe;
        if (read_event_slot(r.analyzer.events[(cursor - 1u) % analyzer_capacity], cursor - 1u, probe)) remember_last(cur, probe);
    }
}

void VisualMapping::reset() noexcept {
    if (region && bytes > 0u) ::munmap(region, bytes);
    region = nullptr; bytes = 0u;
    if (fd >= 0) { ::close(fd); fd = -1; }
}
void VgaMapping::reset() noexcept {
    if (base && bytes > 0u) ::munmap(base, bytes);
    base = nullptr; bytes = 0u; writable = false;
    if (fd >= 0) { ::close(fd); fd = -1; }
}

bool create_board_visual_shared(uint32_t gen, uint32_t role, VisualMapping& out, std::string& error) {
    out.reset(); error.clear();
    if (!gen) return fail_err(error, "board visual generation must be non-zero");
    if (role != kBoardVisualRoleWorker && role != kBoardVisualRoleClient) return fail_err(error, "invalid board visual role");
    Fd mem; void* mapped = nullptr;
    if (!create_sealed_memfd("vzlab_board_visual", sizeof(BoardVisualRegion),
                             F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL, "board visual", mem, mapped, error)) return false;
    auto* reg = init_board_visual_region(mapped, gen, role);
    if (!reg || !validate_board_visual_header(reg->header, gen, role)) {
        ::munmap(mapped, sizeof(BoardVisualRegion)); return fail_err(error, "initialized board visual header failed validation");
    }
    out.fd = std::exchange(mem.value, -1); out.region = reg; out.bytes = sizeof(BoardVisualRegion);
    return true;
}

bool map_board_visual_fd(int fd, uint32_t gen, uint32_t role, VisualMapping& out, std::string& error) {
    out.reset(); error.clear();
    if (fd < 0) return fail_err(error, "invalid board visual file descriptor");
    if (!gen) return fail_err(error, "expected board visual generation must be non-zero");
    if (role != kBoardVisualRoleWorker && role != kBoardVisualRoleClient) return fail_err(error, "invalid expected board visual role");
    int dup_fd = -1; void* mapped = nullptr;
    if (!map_sealed_memfd(fd, sizeof(BoardVisualRegion), F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL,
                          "board visual memfd lacks required size seals", -1, nullptr, PROT_READ | PROT_WRITE, "board visual",
                          [&](const void* p) { return validate_board_visual_header(static_cast<const BoardVisualRegion*>(p)->header, gen, role); },
                          dup_fd, mapped, error)) return false;
    out.fd = dup_fd; out.region = static_cast<BoardVisualRegion*>(mapped); out.bytes = sizeof(BoardVisualRegion);
    return true;
}

bool send_board_visual_attach_reply(int sock_fd, const BoardVisualAttachReply& reply, int visual_fd, std::string& error) {
    return send_attach_reply_impl(sock_fd, reply, visual_fd, "board visual", error);
}

BoardVisualAttachOutcome request_board_visual_shared_ex(
    int sock_fd, uint32_t gen, VisualMapping& out, int timeout_ms, std::string& error, uint32_t* out_server_caps) {
    using Out = BoardVisualAttachOutcome;
    out.reset(); error.clear();
    if (out_server_caps) *out_server_caps = 0u;
    if (sock_fd < 0) { error = "invalid socket descriptor for visual attach request"; return Out::TransportError; }
    if (!gen) { error = "visual attach request generation must be non-zero"; return Out::TransportError; }
    BoardVisualAttachRequest req{kBoardVisualAttachMagic, kBoardVisualVersion, gen};
    BoardVisualAttachReply reply{}; std::vector<Fd> fds;
    const auto io = exchange_attach_handshake(sock_fd, req, reply, fds, timeout_ms, "board visual", error);
    if (io != Out::Attached) return io;
    if (reply.magic_value != kBoardVisualAttachMagic || reply.visual_version != kBoardVisualVersion) {
        error = "invalid board visual attach reply magic or version"; return Out::TransportError;
    }
    if (reply.status != 0u) { error = "board visual attach rejected with status " + std::to_string(reply.status); return Out::Rejected; }
    if (reply.generation != gen) { error = "board visual attach reply generation mismatch"; return Out::TransportError; }
    if (fds.size() != 1u) { error = "board visual attach reply did not carry exactly one SCM_RIGHTS descriptor"; return Out::TransportError; }
    if (!map_board_visual_fd(fds[0].value, gen, kBoardVisualRoleClient, out, error)) return Out::TransportError;
    if (out_server_caps) *out_server_caps = reply.reserved;
    return Out::Attached;
}

bool request_board_visual_shared(int sock_fd, uint32_t gen, VisualMapping& out, int timeout_ms, std::string& error) {
    return request_board_visual_shared_ex(sock_fd, gen, out, timeout_ms, error) == BoardVisualAttachOutcome::Attached;
}

bool create_vga_visual_shared(uint32_t gen, VgaMapping& out, std::string& error) {
    out.reset(); error.clear();
    if (!gen) return fail_err(error, "VGA visual generation must be non-zero");
    Fd mem; void* mapped = nullptr;
    if (!create_sealed_memfd("vzlab_vga_visual", sizeof(VgaVisualRegion),
                             F_SEAL_GROW | F_SEAL_SHRINK, "VGA visual", mem, mapped, error)) return false;
    auto* reg = init_vga_visual_region(mapped, gen);
    if (!reg || !validate_vga_visual_header(reg->header, gen)) {
        ::munmap(mapped, sizeof(VgaVisualRegion)); return fail_err(error, "initialized VGA visual header failed validation");
    }
    out.fd = std::exchange(mem.value, -1); out.base = reg; out.bytes = sizeof(VgaVisualRegion); out.writable = true;
    return true;
}

bool seal_vga_visual_future_write(int fd, std::string& error) {
    error.clear();
    if (fd < 0) return fail_err(error, "invalid VGA visual file descriptor to seal");
    if (fcntl(fd, F_ADD_SEALS, static_cast<int>(F_SEAL_FUTURE_WRITE | F_SEAL_SEAL)) < 0)
        return fail_err(error, std::string("seal VGA visual memfd future-write failed: ") + std::strerror(errno));
    return true;
}

bool map_vga_visual_fd(int fd, uint32_t gen, bool read_only, VgaMapping& out, std::string& error) {
    out.reset(); error.clear();
    if (fd < 0) return fail_err(error, "invalid VGA visual file descriptor");
    if (!gen) return fail_err(error, "expected VGA visual generation must be non-zero");
    const int req_seals = read_only ? static_cast<int>(F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_FUTURE_WRITE | F_SEAL_SEAL)
                                    : (F_SEAL_GROW | F_SEAL_SHRINK);
    int dup_fd = -1; void* mapped = nullptr;
    if (!map_sealed_memfd(fd, sizeof(VgaVisualRegion), req_seals,
                          read_only ? "VGA visual memfd lacks required read-only seals" : "VGA visual memfd lacks required size seals",
                          read_only ? O_RDONLY : O_RDWR,
                          read_only ? "VGA visual client descriptor is not read-only" : "VGA visual worker descriptor is not read-write",
                          read_only ? PROT_READ : (PROT_READ | PROT_WRITE), "VGA visual",
                          [&](const void* p) { return validate_vga_visual_header(static_cast<const VgaVisualRegion*>(p)->header, gen); },
                          dup_fd, mapped, error)) return false;
    out.fd = dup_fd; out.base = mapped; out.bytes = sizeof(VgaVisualRegion); out.writable = !read_only;
    return true;
}

bool reopen_vga_fd_readonly(int rw_fd, Fd& out, std::string& error) {
    out = Fd{}; error.clear();
    if (rw_fd < 0) return fail_err(error, "invalid VGA visual descriptor to reopen");
    char path[64]{}; std::snprintf(path, sizeof(path), "/proc/self/fd/%d", rw_fd);
    Fd ro(::open(path, O_RDONLY | O_CLOEXEC));
    if (!ro) return fail_err(error, std::string("reopen VGA visual read-only failed: ") + std::strerror(errno));
    struct stat a{}, b{};
    if (fstat(rw_fd, &a) < 0 || fstat(ro.value, &b) < 0)
        return fail_err(error, std::string("fstat VGA visual reopen failed: ") + std::strerror(errno));
    if (a.st_dev != b.st_dev || a.st_ino != b.st_ino)
        return fail_err(error, "VGA visual read-only reopen resolved to a different inode");
    out = std::move(ro);
    return true;
}

bool send_vga_visual_attach_reply(int sock_fd, const VgaVisualAttachReply& reply, int vga_fd, std::string& error) {
    return send_attach_reply_impl(sock_fd, reply, vga_fd, "VGA", error);
}

BoardVisualAttachOutcome request_vga_visual_shared_ex(
    int sock_fd, uint32_t gen, VgaMapping& out, int timeout_ms, std::string& error, uint32_t* out_reply_status) {
    using Out = BoardVisualAttachOutcome;
    out.reset(); error.clear();
    if (out_reply_status) *out_reply_status = 0u;
    if (sock_fd < 0) { error = "invalid socket descriptor for VGA attach request"; return Out::TransportError; }
    if (!gen) { error = "VGA attach request generation must be non-zero"; return Out::TransportError; }
    VgaVisualAttachRequest req{kVgaAttachMagic, kVgaVisualVersion, gen};
    VgaVisualAttachReply reply{}; std::vector<Fd> fds;
    const auto io = exchange_attach_handshake(sock_fd, req, reply, fds, timeout_ms, "VGA", error);
    if (io != Out::Attached) return io;
    if (reply.magic_value != kVgaAttachMagic || reply.version != kVgaVisualVersion) {
        error = "invalid VGA attach reply magic or version"; return Out::TransportError;
    }
    if (out_reply_status) *out_reply_status = reply.status;
    if (reply.status != 0u) { error = "VGA attach rejected with status " + std::to_string(reply.status); return Out::Rejected; }
    if (reply.generation != gen) { error = "VGA attach reply generation mismatch"; return Out::TransportError; }
    if (fds.size() != 1u) { error = "VGA attach reply did not carry exactly one SCM_RIGHTS descriptor"; return Out::TransportError; }
    if (!map_vga_visual_fd(fds[0].value, gen, true, out, error)) return Out::TransportError;
    return Out::Attached;
}
} // namespace vzlab::ipc
