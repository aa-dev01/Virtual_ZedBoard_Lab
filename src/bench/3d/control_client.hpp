#pragma once

#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace vzlab::bench::d3d {

class VerifiedControlClient {
public:
    explicit VerifiedControlClient(const std::filesystem::path& path) {
        ipc::Message hello{};
        connect_v11_session(path, hello);

        std::string visual_err;
        const uint32_t visual_gen = ipc::visual_generation_tag(hello.generation);
        if (visual_gen == 0u) {
            visual_mapping_.reset();
            visual_attached_ = false;
            return;
        }

        uint32_t caps = 0u;
        const auto outcome = ipc::request_board_visual_shared_ex(
            socket_.value,
            visual_gen,
            visual_mapping_,
            250,
            visual_err,
            &caps);
        if (outcome == ipc::BoardVisualAttachOutcome::Attached) {
            visual_attached_ = true;
            if ((caps & ipc::kBoardVisualAttachCapVga) != 0u) {
                try_attach_vga(visual_gen);
            }
            return;
        }

        visual_mapping_.reset();
        visual_attached_ = false;

        if (outcome == ipc::BoardVisualAttachOutcome::Rejected) {
            // Supervisor supports IPC v12 and explicitly rejected attach while keeping
            // the v11 session alive; preserve the existing socket & shared mapping.
            if (!visual_err.empty()) {
                std::cerr << "vzlab-bench-3d: IPC v12 visual channel rejected ("
                          << visual_err << "); continuing in IPC v11 mode\n";
            }
            return;
        }

        // Peer dropped the socket (e.g. older pre-M2 v11-only supervisor that treats a
        // 16-byte BoardVisualAttachRequest as malformed), timed out (late reply may still
        // be in flight), or encountered a transport/protocol error. Reset and reconnect
        // cleanly in pure IPC v11 mode without sending BoardVisualAttachRequest.
        if (!visual_err.empty()) {
            std::cerr << "vzlab-bench-3d: IPC v12 visual channel unavailable ("
                      << visual_err << "); reconnecting cleanly in IPC v11 mode\n";
        }
        close();
        shared_ = ipc::Shared{};
        ipc::Message v11_hello{};
        connect_v11_session(path, v11_hello);
    }

    uint64_t generation() const { return shared_.region().header.generation; }
    int socket_fd() const { return socket_.value; }
    int event_fd() const { return shared_.notify.value; }
    ipc::Region& region() { return shared_.region(); }

    bool visual_attached() const noexcept {
        return visual_attached_ && visual_mapping_.region != nullptr;
    }

    bool read_visual(ipc::BoardVisualState& out) const noexcept {
        if (!visual_attached_ || visual_mapping_.region == nullptr) {
            return false;
        }
        return ipc::read_board_visual(*visual_mapping_.region, out);
    }

    bool vga_attached() const noexcept {
        return vga_attached_ && static_cast<bool>(vga_mapping_);
    }

    const ipc::VgaVisualRegion* vga_region() const noexcept {
        return vga_attached() ? vga_mapping_.ro() : nullptr;
    }

    void close() noexcept {
        vga_mapping_.reset();
        vga_attached_ = false;
        visual_mapping_.reset();
        visual_attached_ = false;
        socket_ = ipc::Fd{};
    }

    bool send(ipc::Message message) {
        message.generation = generation();
        return ipc::send(socket_.value, message);
    }

    std::vector<ipc::Message> receive() {
        std::vector<ipc::Message> messages;
        ipc::Message message{};
        for (;;) {
            drain_late_visual_attach_replies();
            if (!ipc::receive(socket_.value, message)) {
                break;
            }
            if (message.generation != generation()) {
                throw ipc::Error("stale acknowledgement generation");
            }
            messages.push_back(message);
        }
        return messages;
    }

    bool snapshot(ipc::Snapshot& out) {
        ipc::drain(event_fd());
        return ipc::latest(region(), generation(), out);
    }

private:
    void connect_v11_session(const std::filesystem::path& path, ipc::Message& hello_out) {
        socket_ = ipc::connect(path);
        struct ucred cred{};
        socklen_t len = sizeof(cred);
        if (::getsockopt(socket_.value, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
            len != sizeof(cred) ||
            cred.uid != ::geteuid()) {
            socket_ = ipc::Fd{};
            throw ipc::Error("untrusted socket peer UID");
        }
        hello_out = ipc::Message{};
        shared_ = ipc::receive_shared(socket_.value, 2, hello_out);
    }

    void try_attach_vga(uint32_t gen) noexcept {
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now() + std::chrono::milliseconds(250);
        std::string vga_err;
        for (;;) {
            const auto now = Clock::now();
            const int rem_ms = std::clamp<int>(
                static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count()),
                1,
                250);
            uint32_t reply_status = 0u;
            vga_err.clear();
            const auto vga_outcome = ipc::request_vga_visual_shared_ex(
                socket_.value,
                gen,
                vga_mapping_,
                rem_ms,
                vga_err,
                &reply_status);
            if (vga_outcome == ipc::BoardVisualAttachOutcome::Attached && static_cast<bool>(vga_mapping_)) {
                vga_attached_ = true;
                return;
            }
            if (vga_outcome == ipc::BoardVisualAttachOutcome::Rejected &&
                reply_status == static_cast<uint32_t>(-static_cast<int>(ipc::Status::again))) {
                const auto after = Clock::now();
                if (after < deadline) {
                    const auto rem = deadline - after;
                    std::this_thread::sleep_for(
                        std::min<Clock::duration>(std::chrono::milliseconds(5), rem));
                    if (Clock::now() < deadline) {
                        continue;
                    }
                }
            }
            break;
        }
        vga_mapping_.reset();
        vga_attached_ = false;
        std::cerr << "vzlab-bench-3d: VGA monitor channel unavailable ("
                  << (vga_err.empty() ? "attach failed" : vga_err)
                  << "); continuing without VGA\n";
    }

    void drain_late_visual_attach_replies() const noexcept {
        static_assert(sizeof(ipc::VgaVisualAttachReply) == sizeof(ipc::BoardVisualAttachReply));
        static_assert(offsetof(ipc::VgaVisualAttachReply, magic_value) == 0u &&
                      offsetof(ipc::BoardVisualAttachReply, magic_value) == 0u);
        if (!socket_) {
            return;
        }
        for (;;) {
            ipc::BoardVisualAttachReply peek{};
            ssize_t peek_n = -1;
            do {
                peek_n = ::recv(
                    socket_.value,
                    &peek,
                    sizeof(peek),
                    MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT);
            } while (peek_n < 0 && errno == EINTR);
            if (peek_n != static_cast<ssize_t>(sizeof(ipc::BoardVisualAttachReply)) ||
                (peek.magic_value != ipc::kBoardVisualAttachMagic &&
                 peek.magic_value != ipc::kVgaAttachMagic)) {
                return;
            }
            ipc::BoardVisualAttachReply discard{};
            iovec data{&discard, sizeof(discard)};
            alignas(cmsghdr) char control[CMSG_SPACE(8 * sizeof(int))]{};
            msghdr packet{};
            packet.msg_iov = &data;
            packet.msg_iovlen = 1;
            packet.msg_control = control;
            packet.msg_controllen = sizeof(control);
            ssize_t got = -1;
            do {
                got = ::recvmsg(socket_.value, &packet, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
            } while (got < 0 && errno == EINTR);
            if (got < 0) {
                return;
            }
            for (auto* c = CMSG_FIRSTHDR(&packet); c != nullptr; c = CMSG_NXTHDR(&packet, c)) {
                if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                    const std::size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                    const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                    for (std::size_t i = 0u; i < count; ++i) {
                        int fd = -1;
                        std::memcpy(&fd, raw + i * sizeof(int), sizeof(int));
                        if (fd >= 0) {
                            ::close(fd);
                        }
                    }
                }
            }
            if (got == 0) {
                return;
            }
        }
    }

    ipc::Fd socket_;
    ipc::Shared shared_;
    ipc::VisualMapping visual_mapping_{};
    bool visual_attached_{false};
    ipc::VgaMapping vga_mapping_{};
    bool vga_attached_{false};
};

} // namespace vzlab::bench::d3d
