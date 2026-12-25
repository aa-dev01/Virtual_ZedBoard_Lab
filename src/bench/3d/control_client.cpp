#include "bench/3d/control_client.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace vzlab::bench::d3d {
namespace {

bool is_cancelled(const std::atomic<bool>* cancel) noexcept {
    return cancel != nullptr && cancel->load(std::memory_order_acquire);
}

// Wait for socket readability in short 25 ms slices when a cancellation token is supplied.
void wait_readable_or_cancel(int fd, const std::atomic<bool>* cancel) {
    if (cancel == nullptr) return;
    for (;;) {
        if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
        pollfd pfd{fd, POLLIN, 0};
        const int rc = ::poll(&pfd, 1, 25);
        if (rc > 0) return;
        if (rc < 0 && errno != EINTR) return;
    }
}

} // namespace

VerifiedControlClient::VerifiedControlClient(const std::filesystem::path& path, const std::atomic<bool>* cancel) {
    ipc::Message hello{};
    connect_v11_session(path, hello, cancel);

    const uint32_t visual_gen = ipc::visual_generation_tag(hello.generation);
    if (visual_gen == 0u || is_cancelled(cancel)) {
        visual_mapping_.reset();
        visual_attached_ = false;
        if (is_cancelled(cancel)) { close(); throw ipc::Error("connection cancelled"); }
        return;
    }

    std::string visual_err;
    uint32_t caps = 0u;
    const auto outcome = ipc::request_board_visual_shared_ex(
        socket_.value, visual_gen, visual_mapping_, 250, visual_err, &caps);
    if (outcome == ipc::BoardVisualAttachOutcome::Attached) {
        visual_attached_ = true;
        if ((caps & ipc::kBoardVisualAttachCapVga) != 0u && !is_cancelled(cancel)) {
            try_attach_vga(visual_gen, cancel);
        }
        return;
    }

    visual_mapping_.reset();
    visual_attached_ = false;
    if (outcome == ipc::BoardVisualAttachOutcome::Rejected) {
        if (!visual_err.empty()) {
            std::cerr << "vzlab-bench-3d: IPC v12 visual channel rejected (" << visual_err << "); continuing in IPC v11 mode\n";
        }
        return;
    }
    if (!visual_err.empty()) {
        std::cerr << "vzlab-bench-3d: IPC v12 visual channel unavailable (" << visual_err << "); reconnecting cleanly in IPC v11 mode\n";
    }
    close();
    shared_ = ipc::Shared{};
    if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
    ipc::Message v11_hello{};
    connect_v11_session(path, v11_hello, cancel);
}

bool VerifiedControlClient::read_visual(ipc::BoardVisualState& out) const noexcept {
    return visual_attached_ && visual_mapping_.region != nullptr && ipc::read_board_visual(*visual_mapping_.region, out);
}

void VerifiedControlClient::close() noexcept {
    vga_mapping_.reset(); vga_attached_ = false;
    visual_mapping_.reset(); visual_attached_ = false;
    socket_ = ipc::Fd{};
}

bool VerifiedControlClient::send(ipc::Message message) {
    message.generation = generation();
    return ipc::send(socket_.value, message);
}

std::vector<ipc::Message> VerifiedControlClient::receive() {
    std::vector<ipc::Message> msgs;
    ipc::Message msg{};
    for (;;) {
        drain_late_visual_attach_replies();
        if (!ipc::receive(socket_.value, msg)) break;
        if (msg.generation != generation()) throw ipc::Error("stale acknowledgement generation");
        msgs.push_back(msg);
    }
    return msgs;
}

bool VerifiedControlClient::snapshot(ipc::Snapshot& out) {
    ipc::drain(event_fd());
    return ipc::latest(region(), generation(), out);
}

void VerifiedControlClient::connect_v11_session(
    const std::filesystem::path& path, ipc::Message& hello_out, const std::atomic<bool>* cancel) {
    if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
    socket_ = ipc::connect(path);
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    if (::getsockopt(socket_.value, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
        len != sizeof(cred) || cred.uid != ::geteuid()) {
        socket_ = ipc::Fd{};
        throw ipc::Error("untrusted socket peer UID");
    }
    wait_readable_or_cancel(socket_.value, cancel);
    hello_out = ipc::Message{};
    shared_ = ipc::receive_shared(socket_.value, 2, hello_out);
}

void VerifiedControlClient::try_attach_vga(uint32_t gen, const std::atomic<bool>* cancel) noexcept {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(250);
    std::string vga_err;
    for (;;) {
        if (is_cancelled(cancel)) break;
        const int rem_ms = std::clamp<int>(
            static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()).count()), 1, 250);
        uint32_t reply_status = 0u;
        vga_err.clear();
        const auto outcome = ipc::request_vga_visual_shared_ex(
            socket_.value, gen, vga_mapping_, rem_ms, vga_err, &reply_status);
        if (outcome == ipc::BoardVisualAttachOutcome::Attached && static_cast<bool>(vga_mapping_)) {
            vga_attached_ = true;
            return;
        }
        if (outcome == ipc::BoardVisualAttachOutcome::Rejected &&
            reply_status == static_cast<uint32_t>(-static_cast<int>(ipc::Status::again))) {
            const auto now = Clock::now();
            if (now < deadline && !is_cancelled(cancel)) {
                std::this_thread::sleep_for(std::min<Clock::duration>(std::chrono::milliseconds(5), deadline - now));
                if (Clock::now() < deadline) continue;
            }
        }
        break;
    }
    vga_mapping_.reset();
    vga_attached_ = false;
    std::cerr << "vzlab-bench-3d: VGA monitor channel unavailable ("
              << (vga_err.empty() ? "attach failed" : vga_err) << "); continuing without VGA\n";
}

void VerifiedControlClient::drain_late_visual_attach_replies() const noexcept {
    static_assert(sizeof(ipc::VgaVisualAttachReply) == sizeof(ipc::BoardVisualAttachReply));
    static_assert(offsetof(ipc::VgaVisualAttachReply, magic_value) == 0u &&
                  offsetof(ipc::BoardVisualAttachReply, magic_value) == 0u);
    if (!socket_) return;
    for (;;) {
        ipc::BoardVisualAttachReply peek{};
        ssize_t pn = -1;
        do { pn = ::recv(socket_.value, &peek, sizeof(peek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT); } while (pn < 0 && errno == EINTR);
        if (pn != static_cast<ssize_t>(sizeof(ipc::BoardVisualAttachReply)) ||
            (peek.magic_value != ipc::kBoardVisualAttachMagic && peek.magic_value != ipc::kVgaAttachMagic)) return;

        ipc::BoardVisualAttachReply discard{};
        iovec data{&discard, sizeof(discard)};
        alignas(cmsghdr) char control[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr pkt{};
        pkt.msg_iov = &data; pkt.msg_iovlen = 1; pkt.msg_control = control; pkt.msg_controllen = sizeof(control);
        ssize_t got = -1;
        do { got = ::recvmsg(socket_.value, &pkt, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); } while (got < 0 && errno == EINTR);
        if (got < 0) return;
        for (auto* c = CMSG_FIRSTHDR(&pkt); c != nullptr; c = CMSG_NXTHDR(&pkt, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const std::size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                for (std::size_t i = 0u; i < n; ++i) {
                    int fd = -1; std::memcpy(&fd, raw + i * sizeof(int), sizeof(int));
                    if (fd >= 0) ::close(fd);
                }
            }
        }
        if (got == 0) return;
    }
}

} // namespace vzlab::bench::d3d
