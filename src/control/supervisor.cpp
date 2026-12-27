#include "control/client.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <optional>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;

namespace vzlab::control {
namespace {
using namespace ipc;
struct HeldAck { Message ack{}; uint64_t required_status_seq{0}; };
struct Peer {
    Fd socket; Shared shared;
    std::deque<Message> output;
    std::deque<HeldAck> held_acks;
    size_t pending{};
    uint64_t source_event_ordinal{}, relayed_status_seq{0}, last_visual_epoch{0};
    VisualMapping visual_shared;
    bool visual_attached{false}, vga_attached{false};
};
struct Pending { uint64_t id{}, request{}; size_t peer{}; Op op{}; bool clears_events{}; };

class Supervisor {
public:
    Supervisor(std::filesystem::path path, std::filesystem::path worker, std::filesystem::path model, const ArmConfig& arm)
        : path_(std::move(path)), worker_(std::move(worker)), model_(std::move(model)), listener_(ipc::listen(path_)) {
        sigset_t mask; sigemptyset(&mask); sigaddset(&mask, SIGINT); sigaddset(&mask, SIGTERM);
        if (sigprocmask(SIG_BLOCK, &mask, &old_mask_) < 0) throw Error("signal mask failed");
        signals_ = Fd(signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC));
        if (!signals_) throw Error("signalfd failed");
        if (arm.enabled) arm_ = std::make_unique<ArmPair>(arm);
    }
    ~Supervisor() { stop_child(); ::unlink(path_.c_str()); sigprocmask(SIG_SETMASK, &old_mask_, nullptr); }
    void start() {
        try { start_pair(); }
        catch (...) {
            stop_child();
            if (shared_.memory) store(shared_.region().alive, 0);
            shared_ = Shared{};
            reset_worker_telemetry();
            snapshot_ = {}; snapshot_.generation = generation_;
            snapshot_.state = State::exited; snapshot_.mode = arm_ ? arm_->mode() : 0;
            throw;
        }
    }
private:
    void reset_worker_telemetry() noexcept {
        worker_visual_.reset(); last_worker_visual_epoch_ = 0; retire_worker_vga();
        latest_visual_ = BoardVisualState{}; has_latest_visual_ = false;
        analyzer_status_ = AnalyzerStatus{}; has_analyzer_status_ = false;
    }
    void start_pair() {
        generation_ = ipc::generation(); next_id_ = 1; serial_ = 0; shared_ = create_shared(generation_, 1);
        reset_worker_telemetry();
        const uint32_t vgen = visual_generation_tag(generation_);
        if (std::string err; !create_board_visual_shared(vgen, kBoardVisualRoleWorker, worker_visual_, err)) {
            worker_visual_.reset();
            std::cerr << "vzlabctl: board visual region unavailable (continuing in IPC v11 mode): " << err << '\n';
        }
        if (const char* vga_env = std::getenv("VZLAB_VGA_MONITOR"); !vga_env || (std::string_view(vga_env) != "off" && std::string_view(vga_env) != "0")) {
            if (std::string err; !create_vga_visual_shared(vgen, worker_vga_, err)) {
                worker_vga_.reset();
                std::cerr << "vzlabctl: VGA monitor region unavailable (continuing without VGA): " << err << '\n';
            }
        }
        Fd remote; if (arm_) remote = arm_->start(generation_);
        int pair[2], log_pipe[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) throw Error("worker socketpair failed");
        Fd parent(pair[0]), child(pair[1]);
        if (pipe2(log_pipe, O_CLOEXEC | O_NONBLOCK) < 0) throw Error("worker diagnostic pipe failed");
        Fd log_read(log_pipe[0]), log_write(log_pipe[1]);
        std::vector<Fd> spawn_fd_guards;
        auto relocate = [&](int fd) -> int {
            if (fd < 0 || (fd != STDERR_FILENO && (fd < 198 || fd > 201))) return fd;
            Fd moved(fcntl(fd, F_DUPFD_CLOEXEC, 202));
            if (!moved) throw Error("relocate worker spawn fd failed");
            const int r = moved.value; spawn_fd_guards.push_back(std::move(moved)); return r;
        };
        const int child_fd = relocate(child.value), remote_fd = arm_ ? relocate(remote.value) : -1;
        const int visual_fd = relocate(worker_visual_.fd), vga_fd = relocate(worker_vga_.fd), log_fd = relocate(log_write.value);
        posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, child_fd, 198);
        if (arm_) posix_spawn_file_actions_adddup2(&actions, remote_fd, 199);
        if (visual_fd >= 0) posix_spawn_file_actions_adddup2(&actions, visual_fd, 200);
        if (vga_fd >= 0) posix_spawn_file_actions_adddup2(&actions, vga_fd, 201);
        posix_spawn_file_actions_adddup2(&actions, log_fd, STDERR_FILENO);
        posix_spawnattr_t attr; posix_spawnattr_init(&attr); sigset_t empty; sigemptyset(&empty);
        posix_spawnattr_setsigmask(&attr, &empty); posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
        std::vector<char*> args{const_cast<char*>(worker_.c_str()), const_cast<char*>(arm_ ? "--arm-worker-fd" : "--worker-fd"),
                                const_cast<char*>("198"), const_cast<char*>("--model"), const_cast<char*>(model_.c_str())};
        auto add_arg = [&](const char* k, const char* v) { args.push_back(const_cast<char*>(k)); args.push_back(const_cast<char*>(v)); };
        if (arm_) add_arg("--remote-fd", "199");
        if (visual_fd >= 0) add_arg("--visual-fd", "200");
        if (vga_fd >= 0) add_arg("--vga-fd", "201");
        args.push_back(nullptr);
        static constexpr std::array<std::string_view, 10> kDrop{{
            "VZLAB_ARM_BUS_LOG=", "VZLAB_DMA_MODEL=", "VZLAB_ARM_CPUS=", "VZLAB_SPI_MODEL=", "VZLAB_SPI_DEVICE=",
            "VZLAB_I2C_MODEL=", "VZLAB_I2C_DEVICE=", "VZLAB_GEM_ENABLE=", "VZLAB_GEM_MODE=", "VZLAB_GEM_ECHO="}};
        std::vector<char*> env; std::vector<std::string> ovr; ovr.reserve(12);
        for (char** e = environ; *e; ++e)
            if (std::none_of(kDrop.begin(), kDrop.end(), [sv = std::string_view(*e)](std::string_view p) { return sv.starts_with(p); })) env.push_back(*e);
        if (arm_) {
            if (!arm_->bus_log().empty()) ovr.emplace_back("VZLAB_ARM_BUS_LOG=" + arm_->bus_log().string());
            ovr.emplace_back("VZLAB_ARM_CPUS=" + std::to_string(arm_->cpus()));
            if (!arm_->i2c_model().empty()) { ovr.emplace_back("VZLAB_I2C_MODEL=" + arm_->i2c_model().string()); ovr.emplace_back("VZLAB_I2C_DEVICE=" + arm_->i2c_device().string()); }
            if (!arm_->spi_model().empty()) { ovr.emplace_back("VZLAB_SPI_MODEL=" + arm_->spi_model().string()); ovr.emplace_back("VZLAB_SPI_DEVICE=" + arm_->spi_device().string()); }
            if (!arm_->dma_model().empty()) ovr.emplace_back("VZLAB_DMA_MODEL=" + arm_->dma_model().string());
            if (arm_->gem_profile()) {
                ovr.emplace_back("VZLAB_GEM_ENABLE=1");
                ovr.emplace_back("VZLAB_GEM_MODE=" + (arm_->gem_mode().empty() ? "auto" : arm_->gem_mode()));
                if (arm_->gem_echo()) ovr.emplace_back("VZLAB_GEM_ECHO=1");
            }
        }
        for (auto& e : ovr) env.push_back(e.data());
        env.push_back(nullptr);
        const int result = posix_spawn(&pid_, worker_.c_str(), &actions, &attr, args.data(), env.data());
        posix_spawn_file_actions_destroy(&actions); posix_spawnattr_destroy(&attr);
        if (result) { pid_ = -1; throw Error("cannot spawn simulation worker: " + std::to_string(result)); }
        std::cout << "worker_spawned pid=" << pid_ << " generation=" << generation_ << std::endl;
        log_ = std::move(log_read); log_tail_.clear(); log_forwarded_ = 0; parent_ = std::move(parent);
        pidfd_ = Fd(static_cast<int>(syscall(SYS_pidfd_open, pid_, 0)));
        if (!pidfd_) { stop_child(); throw Error("pidfd_open is required for confirmed worker lifetime"); }
        Message hello; hello.kind = Kind::hello; hello.generation = generation_;
        if (!ipc::send(parent_.value, hello, {shared_.memory.value, shared_.notify.value, shared_.response.value})) throw Error("worker setup backpressure");
        snapshot_ = {}; snapshot_.generation = generation_; snapshot_.worker_pid = pid_; snapshot_.state = State::paused;
        if (arm_) {
            arm_->ready(); snapshot_.uart = arm_->terminal_status(); snapshot_.mode = arm_->mode(); snapshot_.qemu_pid = arm_->pid();
            if (arm_->linux_profile()) std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "Linux/PL: cold session; guest boot not started");
        }
        std::cout << "worker_started pid=" << pid_ << " generation=" << generation_ << std::endl;
    }
public:
    int run() {
        start();
        bool finish = false; int held_poll_ms = 1;
        while (!finish) {
            std::array<pollfd, 32> p{};
            p[0] = {listener_.value, POLLIN, 0}; p[1] = {signals_.value, POLLIN, 0}; p[2] = {pidfd_.value, POLLIN, 0};
            p[3] = {shared_.response.value, POLLIN, 0}; p[4] = {log_.value, POLLIN, 0};
            p[5] = {arm_ ? arm_->event() : -1, POLLIN, 0}; p[6] = {arm_ ? arm_->uart_event() : -1, POLLIN, 0};
            p[7] = {arm_ ? arm_->log_event() : -1, POLLIN, 0}; p[8] = {arm_ ? arm_->terminal_event() : -1, arm_ ? arm_->terminal_events() : short(0), 0};
            p[9] = {arm_ ? arm_->input_event() : -1, POLLOUT, 0};
            nfds_t nfds = 10;
            for (auto& peer : peers_)
                p[nfds++] = {peer ? peer->socket.value : -1,
                             static_cast<short>(peer ? ((peer->output.size() + peer->held_acks.size() + 2 * peer->pending < 62 ? POLLIN : 0) | (!peer->output.empty() ? POLLOUT : 0)) : 0), 0};
            const bool holding = pid_ > 0 && has_held_acks();
            if (!holding) held_poll_ms = 1;
            int rc; do { rc = poll(p.data(), nfds, holding ? held_poll_ms : -1); } while (rc < 0 && errno == EINTR);
            if (rc < 0) throw Error("supervisor poll failed");
            if (p[1].revents) { finish = true; continue; }
            if (p[4].revents) collect_log();
            if (arm_) arm_->collect();
            if (p[3].revents) { held_poll_ms = 1; ipc::drain(shared_.response.value); collect(); }
            else if (holding) { collect(); if (has_held_acks()) held_poll_ms = std::min(held_poll_ms * 2, 20); }
            if (pid_ > 0 && p[2].revents) { collect(); exited_child(); }
            if (arm_ && pid_ > 0 && p[5].revents) {
                const auto why = "QEMU peer exited; whole platform lost; " + arm_->diagnostic();
                stop_child(); snapshot_.state = State::exited;
                std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "%s", why.c_str());
                lose_clients(snapshot_.diagnostic, false);
            }
            for (size_t i = 0; i < peers_.size(); ++i) if (peers_[i]) {
                try {
                    const auto ev = p[i + 10].revents;
                    if (ev & (POLLERR | POLLHUP)) { close_peer(i); continue; }
                    if (ev & POLLOUT) flush(*peers_[i]);
                    if ((ev & POLLIN) && !try_handle_attach(i)) {
                        Message req;
                        if (ipc::receive(peers_[i]->socket.value, req)) finish = handle(i, req) || finish;
                    }
                } catch (const std::exception& e) { std::cerr << "client_lost " << e.what() << '\n'; close_peer(i); }
            }
            if (!finish && p[0].revents) accept_peer();
        }
        return 0;
    }
private:
#ifdef VZLAB_CONTROL_TESTS
    friend struct SupervisorTest;
#endif
    static bool poll_fd_noexcept(int fd, int timeout_ms) noexcept {
        if (fd < 0) return false;
        pollfd p{fd, POLLIN, 0}; int r;
        do { r = ::poll(&p, 1, timeout_ms); } while (r < 0 && errno == EINTR);
        return r > 0;
    }
    template <typename SendFn> static bool send_attach_reply_bounded(int sock_fd, SendFn&& send_fn) {
        const uint64_t deadline = monotonic_ns() + 50'000'000ULL;
        for (;;) {
            if (send_fn()) return true;
            if (errno != EAGAIN && errno != EWOULDBLOCK) return false;
            const uint64_t now = monotonic_ns();
            if (now >= deadline) return false;
            pollfd p{sock_fd, POLLOUT, 0}; int pr;
            do { pr = ::poll(&p, 1, std::max(1, static_cast<int>((deadline - now + 999'999ULL) / 1'000'000ULL))); } while (pr < 0 && errno == EINTR);
            if (pr <= 0) return false;
        }
    }
    template <typename Req> static bool try_recv_attach_request(int sock_fd, uint64_t expected_magic, const char* label, Req& req) {
        Req peek{}; ssize_t pn = -1;
        do { pn = recv(sock_fd, &peek, sizeof(peek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT); } while (pn < 0 && errno == EINTR);
        if (pn != static_cast<ssize_t>(sizeof(Req)) || peek.magic_value != expected_magic) return false;
        iovec data{&req, sizeof(req)}; alignas(cmsghdr) char ctl[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr pkt{}; pkt.msg_iov = &data; pkt.msg_iovlen = 1; pkt.msg_control = ctl; pkt.msg_controllen = sizeof(ctl);
        ssize_t got = -1; do { got = recvmsg(sock_fd, &pkt, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); } while (got < 0 && errno == EINTR);
        std::vector<Fd> unexpected;
        if (got >= 0) for (auto* c = CMSG_FIRSTHDR(&pkt); c; c = CMSG_NXTHDR(&pkt, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len >= CMSG_LEN(0))
                for (size_t i = 0, cnt = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); i < cnt; ++i) {
                    int rfd = -1; std::memcpy(&rfd, reinterpret_cast<const unsigned char*>(CMSG_DATA(c)) + i * sizeof(int), sizeof(int));
                    if (rfd >= 0) unexpected.emplace_back(rfd);
                }
        if (got != static_cast<ssize_t>(sizeof(req)) || (pkt.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) || !unexpected.empty())
            throw Error(std::string("malformed ") + label + " attach packet");
        return true;
    }
    void flush(Peer& peer) { while (!peer.output.empty() && ipc::send(peer.socket.value, peer.output.front())) peer.output.pop_front(); }
    bool try_handle_attach(size_t n) {
        if (!peers_[n]) return false;
        auto& peer = *peers_[n];
        const uint32_t expected_gen = visual_generation_tag(generation_);
        std::string err;
        BoardVisualAttachRequest vreq{};
        if (try_recv_attach_request(peer.socket.value, kBoardVisualAttachMagic, "board visual", vreq)) {
            BoardVisualAttachReply reply{kBoardVisualAttachMagic, kBoardVisualVersion, expected_gen, 0u, 0u};
            auto send_r = [&](int fd) { return send_attach_reply_bounded(peer.socket.value, [&] { return send_board_visual_attach_reply(peer.socket.value, reply, fd, err); }); };
            auto rej = [&](Status s) { reply.status = static_cast<uint32_t>(-s); if (!send_r(-1)) close_peer(n); return true; };
            if (vreq.visual_version != kBoardVisualVersion) return rej(Status::invalid);
            if (!expected_gen || vreq.generation != expected_gen) return rej(Status::stale);
            if (peer.visual_attached || pid_ < 0 || !worker_visual_) return rej(Status::invalid);
            VisualMapping vm;
            if (!create_board_visual_shared(expected_gen, kBoardVisualRoleClient, vm, err)) return rej(Status::fault);
            if (worker_visual_.region) { BoardVisualState seed{}; if (read_board_visual(*worker_visual_.region, seed)) { latest_visual_ = seed; has_latest_visual_ = true; } }
            const bool seeded = has_latest_visual_ && latest_visual_.generation == expected_gen;
            if (seeded) publish_board_visual(*vm.region, latest_visual_, true);
            reply.reserved = worker_vga_ ? kBoardVisualAttachCapVga : 0u;
            if (send_r(vm.fd)) { peer.visual_shared = std::move(vm); peer.visual_attached = true; peer.last_visual_epoch = seeded ? latest_visual_.epoch : 0u; }
            else close_peer(n);
            return true;
        }
        VgaVisualAttachRequest greq{};
        if (try_recv_attach_request(peer.socket.value, kVgaAttachMagic, "VGA", greq)) {
            VgaVisualAttachReply reply{kVgaAttachMagic, kVgaVisualVersion, expected_gen, 0u, 0u};
            auto send_r = [&](int fd) { return send_attach_reply_bounded(peer.socket.value, [&] { return send_vga_visual_attach_reply(peer.socket.value, reply, fd, err); }); };
            auto rej = [&](Status s) { reply.status = static_cast<uint32_t>(-s); if (!send_r(-1)) close_peer(n); return true; };
            if (greq.version != kVgaVisualVersion) return rej(Status::invalid);
            if (!expected_gen || greq.generation != expected_gen) return rej(Status::stale);
            if (peer.vga_attached || pid_ < 0 || !worker_vga_) return rej(Status::invalid);
            Status sf = Status::fault;
            if (!ensure_worker_vga_sealed(sf, err)) return rej(sf);
            Fd ro;
            if (!reopen_vga_fd_readonly(worker_vga_.fd, ro, err)) return rej(Status::fault);
            if (send_r(ro.value)) peer.vga_attached = true; else close_peer(n);
            return true;
        }
        return false;
    }
    bool ensure_worker_vga_sealed(Status& fail_status, std::string& err) {
        if (worker_vga_sealed_) return true;
        if (!worker_vga_ || !worker_vga_.ro() || pid_ < 0) { fail_status = Status::fault; err = "worker VGA region unavailable"; return false; }
        const auto src = ipc::get_vga_source_state(*worker_vga_.ro());
        if (src == ipc::VgaSource::Unbound) {
            siginfo_t si{};
            if (waitid(P_PID, static_cast<id_t>(pid_), &si, WEXITED | WNOHANG | WNOWAIT) == 0 && si.si_pid == pid_) {
                std::cerr << "vzlabctl: VGA attach failed (worker exited)\n"; fail_status = Status::fault; err = "worker exited before binding VGA region";
            } else { fail_status = Status::again; err = "worker VGA region still unbound"; }
            return false;
        }
        if (src != ipc::VgaSource::Live && src != ipc::VgaSource::NoVgaPorts) {
            std::cerr << "vzlabctl: unexpected worker VGA source state " << static_cast<unsigned>(src) << " during attach\n";
            fail_status = Status::fault; err = "unexpected worker VGA source state"; return false;
        }
        if (!ipc::seal_vga_visual_future_write(worker_vga_.fd, err)) {
            std::cerr << "vzlabctl: failed to seal VGA memfd for read-only attach: " << err << '\n';
            fail_status = Status::fault; return false;
        }
        worker_vga_sealed_ = true;
        return true;
    }
    void retire_worker_vga() noexcept {
        if (auto* r = worker_vga_.rw()) set_vga_source_state(*r, VgaSource::Retired);
        worker_vga_.reset(); worker_vga_sealed_ = false;
    }
    void reply_to(size_t n, const Message& reply) { if (!peers_[n]) return; peers_[n]->output.push_back(reply); flush(*peers_[n]); }
    bool read_analyzer_slot(uint64_t ord, EventSlot& out) const { return ipc::read_event_slot(shared_.region().analyzer.events[ord % analyzer_capacity], ord, out); }
    bool has_held_acks() const noexcept {
        return std::any_of(peers_.begin(), peers_.end(), [](const auto& p) { return p && !p->held_acks.empty(); });
    }
    void relay_analyzer_status(const AnalyzerStatus& ast) {
        analyzer_status_ = ast; has_analyzer_status_ = true;
        for (auto& peer : peers_) if (peer) {
            publish_analyzer_status(peer->shared.region(), ast);
            peer->relayed_status_seq = std::max(peer->relayed_status_seq, ast.status_seq);
            notify(peer->shared.notify.value);
        }
    }
    void release_ready_acks() {
        for (size_t n = 0; n < peers_.size(); ++n) {
            if (!peers_[n] || peers_[n]->held_acks.empty()) continue;
            auto& peer = *peers_[n]; bool released = false;
            while (!peer.held_acks.empty() && peer.relayed_status_seq >= peer.held_acks.front().required_status_seq) {
                peer.output.push_back(peer.held_acks.front().ack); peer.held_acks.pop_front(); released = true;
            }
            if (released) {
                try { flush(*peers_[n]); } catch (...) { close_peer(n); }
#ifdef VZLAB_CONTROL_TESTS
                if (ack_delivered_hook_ && peers_[n]) ack_delivered_hook_(*this, n);
#endif
            }
        }
    }
    void relay_events(Peer& peer, bool cleared = false) {
        const uint64_t end = load(shared_.region().analyzer.write_cursor);
        auto& next = peer.source_event_ordinal;
        if (cleared || end < next || end - next > analyzer_capacity) {
            clear_analyzer_events(peer.shared.region());
            next = end > analyzer_capacity ? end - analyzer_capacity : 0;
        }
        while (next < end) {
            EventSlot copy;
            if (!read_analyzer_slot(next, copy)) break;
            append_analyzer_event(peer.shared.region(), copy);
            ++next;
        }
    }
    void accept_peer() {
        Fd socket(accept4(listener_.value, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK)); if (!socket) return;
        size_t idx = 0; while (idx < peers_.size() && peers_[idx]) ++idx;
        if (idx == peers_.size()) return;
        Peer peer; peer.socket = std::move(socket); peer.shared = create_shared(generation_, 2);
        if (pid_ < 0) store(peer.shared.region().alive, 0);
        Message hello; hello.kind = Kind::hello; hello.generation = generation_; hello.value = pid_ > 0 ? pid_ : 0;
        try { if (!ipc::send(peer.socket.value, hello, {peer.shared.memory.value, peer.shared.notify.value})) return; }
        catch (const PeerDisconnected&) { return; }
        publish(peer.shared.region(), snapshot_);
        if (pid_ > 0 && shared_.memory) {
            AnalyzerStatus ast{};
            if (latest_analyzer_status(shared_.region(), generation_, ast)) { relay_analyzer_status(ast); release_ready_acks(); }
            if (has_analyzer_status_) { publish_analyzer_status(peer.shared.region(), analyzer_status_); peer.relayed_status_seq = analyzer_status_.status_seq; }
            relay_events(peer);
        }
        notify(peer.shared.notify.value); peers_[idx] = std::move(peer);
    }
    void close_peer(size_t n) {
        if (peers_[n]) store(peers_[n]->shared.region().alive, 0);
        for (auto& p : pending_) if (p && p->peer == n) p->peer = peers_.size();
        peers_[n].reset();
    }
    bool handle(size_t n, Message request) {
        Message reply = request; reply.generation = generation_; reply.kind = Kind::completed;
        reply.time_ps = snapshot_.time_ps; reply.boundary = snapshot_.boundary;
        if (request.kind != Kind::request || !request.request_id) reply.status = Status::invalid;
        else if (request.generation != generation_) reply.status = Status::stale;
        else if (request.op == Op::restart || request.op == Op::server_stop) {
            stop_child();
            const bool restart = request.op == Op::restart;
            reply.status = Status::ok;
            if (restart) try { start(); } catch (const std::exception& e) {
                snapshot_.state = State::exited;
                std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "restart failed: %s", e.what());
                std::snprintf(reply.diagnostic, sizeof(reply.diagnostic), "%s", snapshot_.diagnostic);
                reply.status = Status::fault;
            }
            reply.extra = generation_;
            invalidate_clients();
            if (peers_[n]) try { ipc::send(peers_[n]->socket.value, reply); } catch (...) {}
            lose_clients("cold restart or supervisor shutdown");
            return !restart;
        } else if (pid_ < 0) {
            reply.status = Status::lost; std::snprintf(reply.diagnostic, sizeof(reply.diagnostic), "%s", snapshot_.diagnostic);
        } else {
            auto slot = std::find_if(pending_.begin(), pending_.end(), [](auto& p) { return !p; });
            const bool plat_ctl = request.op == Op::pause || request.op == Op::resume || request.op == Op::shutdown;
            const bool trans = arm_ && plat_ctl && std::any_of(pending_.begin(), pending_.end(), [](const auto& p) {
                return p && (p->op == Op::pause || p->op == Op::resume || p->op == Op::shutdown);
            });
            if (slot == pending_.end() || peers_[n]->output.size() + peers_[n]->held_acks.size() + 2 * peers_[n]->pending >= 60 ||
                next_id_ == UINT64_MAX || full(shared_.region().commands) || trans) {
                reply.status = Status::again;
                if (trans) std::snprintf(reply.diagnostic, sizeof(reply.diagnostic), "ARM platform transition pending; no effects admitted; retry explicitly after its completion");
            } else {
                if (arm_ && (request.op == Op::pause || request.op == Op::resume)) {
                    try { if (request.op == Op::pause) arm_->pause(); else arm_->resume(); }
                    catch (const std::exception& e) {
                        const auto why = std::string("ARM platform control failed: ") + e.what();
                        stop_child(); snapshot_.state = State::exited;
                        std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "%s", why.c_str());
                        lose_clients(why, false); reply.status = Status::lost;
                        std::snprintf(reply.diagnostic, sizeof(reply.diagnostic), "%s", why.c_str());
                        reply_to(n, reply); return false;
                    }
                }
                request.command_id = next_id_++; request.generation = generation_;
                if (!push(shared_.region().commands, request)) throw Error("reserved command capacity changed");
                const bool clears = request.op == Op::analyzer_control && unpack_analyzer_control(request).first == AnalyzerSubop::clear;
                *slot = Pending{request.command_id, request.request_id, n, request.op, clears};
                ++peers_[n]->pending; reply.kind = Kind::accepted; reply.command_id = request.command_id; notify(shared_.notify.value);
            }
        }
        reply_to(n, reply);
        return false;
    }
    void collect() {
        if (pid_ < 0) return;
        bool events_cleared = false; Message ack;
        while (pop(shared_.region().acks, ack)) {
            if (ack.generation != generation_) throw Error("stale worker acknowledgement");
            auto it = std::find_if(pending_.begin(), pending_.end(), [&](auto& p) { return p && p->id == ack.command_id; });
            if (it == pending_.end()) throw Error("unknown worker acknowledgement");
            const auto p = **it; it->reset();
            if (p.clears_events && ack.status == Status::ok) events_cleared = true;
            if (p.peer < peers_.size() && peers_[p.peer]) {
                auto& peer = *peers_[p.peer]; --peer.pending; ack.request_id = p.request;
                const uint64_t req_seq = std::exchange(ack.extra, 0);
                peer.held_acks.push_back(HeldAck{ack, req_seq});
            }
        }
        notify(shared_.notify.value);
        const bool got_snap = latest(shared_.region(), generation_, snapshot_);
        AnalyzerStatus ast{};
        if (latest_analyzer_status(shared_.region(), generation_, ast)) relay_analyzer_status(ast);
        for (auto& peer : peers_) if (peer) relay_events(*peer, events_cleared);
        if (got_snap) {
            if (arm_) {
                snapshot_.uart = arm_->terminal_status(); snapshot_.mode = arm_->mode(); snapshot_.qemu_pid = arm_->pid() > 0 ? arm_->pid() : 0;
                const auto& uart = arm_->uart(); const auto pos = uart.rfind("VZLAB PASS"), fail = uart.rfind("VZLAB FAIL");
                if (arm_->linux_profile()) {
                    if (!arm_->guest_diagnostic().empty()) std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "%s", arm_->guest_diagnostic().c_str());
                    else std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "Linux/PL: guest running; UART tail: %s", ArmPair::display_bytes(uart.substr(uart.size() > 40 ? uart.size() - 40 : 0)).c_str());
                } else if (pos != std::string::npos || fail != std::string::npos)
                    std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "%s", ArmPair::display_bytes(uart.substr(fail != std::string::npos ? fail : pos, 170)).c_str());
            }
            serial_ = snapshot_.serial;
            for (auto& peer : peers_) if (peer) { publish(peer->shared.region(), snapshot_); notify(peer->shared.notify.value); }
        }
        if (worker_visual_.region) {
            const uint64_t we = worker_visual_.region->published_epoch.load(std::memory_order_acquire);
            if (we && we != last_worker_visual_epoch_) {
                BoardVisualState vst{};
                if (read_board_visual(*worker_visual_.region, vst)) {
                    last_worker_visual_epoch_ = vst.epoch; latest_visual_ = vst; has_latest_visual_ = true;
                    for (auto& peer : peers_) if (peer && peer->visual_attached && peer->visual_shared.region &&
                        peer->visual_shared.region->header.generation == vst.generation && peer->last_visual_epoch != vst.epoch) {
                        publish_board_visual(*peer->visual_shared.region, vst, true); peer->last_visual_epoch = vst.epoch;
                    }
                }
            }
        }
        release_ready_acks();
    }
    void invalidate_clients() {
        for (auto& peer : peers_) if (peer) {
            store(peer->shared.region().alive, 0);
            if (peer->visual_attached && peer->visual_shared.region) {
                BoardVisualState cleared{}; cleared.generation = peer->visual_shared.region->header.generation;
                publish_board_visual(*peer->visual_shared.region, cleared, true);
                peer->last_visual_epoch = peer->visual_shared.region->published_epoch.load(std::memory_order_acquire);
            }
        }
    }
    void lose_clients(const std::string& why, bool close = true) {
        invalidate_clients();
        auto make_lost = [&](uint64_t gen, uint64_t cid, uint64_t rid) {
            Message r; r.kind = Kind::session_lost; r.status = Status::lost; r.generation = gen; r.command_id = cid; r.request_id = rid;
            std::snprintf(r.diagnostic, sizeof(r.diagnostic), "%s", why.c_str()); return r;
        };
        if (!close) for (auto& peer : peers_) if (peer) while (!peer->held_acks.empty()) {
            const auto h = peer->held_acks.front(); peer->held_acks.pop_front();
            peer->output.push_back(make_lost(h.ack.generation, h.ack.command_id, h.ack.request_id));
        }
        for (auto& p : pending_) {
            if (p && p->peer < peers_.size() && peers_[p->peer]) {
                auto& peer = *peers_[p->peer]; --peer.pending;
                peer.output.push_back(make_lost(peer.shared.region().header.generation, p->id, p->request));
            }
            p.reset();
        }
        if (!close) snapshot_.serial = ++serial_;
        for (size_t n = 0; n < peers_.size(); ++n) if (peers_[n]) {
            try { if (!close) { publish(peers_[n]->shared.region(), snapshot_); notify(peers_[n]->shared.notify.value); } flush(*peers_[n]); }
            catch (...) { close_peer(n); }
            if (close) close_peer(n);
        }
    }
    void exited_child() {
        int status{}; if (waitpid(pid_, &status, WNOHANG) != pid_) return;
        std::cout << "worker_exit pid=" << pid_ << " wait_status=" << status << std::endl;
        collect_log(); snapshot_.state = State::exited;
        const auto err = log_tail_.rfind("vzlab-plsim:");
        const auto tail = err != std::string::npos ? log_tail_.substr(err, 140) : log_tail_.substr(log_tail_.size() > 120 ? log_tail_.size() - 120 : 0);
        std::snprintf(snapshot_.diagnostic, sizeof(snapshot_.diagnostic), "worker exited, wait status %d; %s", status, tail.c_str());
        store(shared_.region().alive, 0); pid_ = -1; pidfd_ = Fd{}; parent_ = Fd{}; log_ = Fd{};
        reset_worker_telemetry();
        if (arm_) { arm_->stop(); snapshot_.uart = arm_->terminal_status(); }
        lose_clients(snapshot_.diagnostic, false);
    }
    void stop_child() noexcept {
        if (pid_ <= 0) { if (arm_) { arm_->stop(); snapshot_.uart = arm_->terminal_status(); } return; }
        bool graceful = false;
        try {
            const auto pend = std::count_if(pending_.begin(), pending_.end(), [](const auto& p) { return bool(p); });
            if (shared_.memory && pend < static_cast<ptrdiff_t>(queue_size) && !full(shared_.region().commands)) {
                Message sd; sd.op = Op::shutdown; sd.generation = generation_; sd.command_id = UINT64_MAX;
                graceful = push(shared_.region().commands, sd);
                if (graceful) notify(shared_.notify.value);
            }
        } catch (...) {}
        if (!graceful) kill(pid_, SIGTERM);
        if (!poll_fd_noexcept(pidfd_.value, graceful ? 500 : 100)) {
            kill(pid_, SIGTERM);
            if (!poll_fd_noexcept(pidfd_.value, 100)) kill(pid_, SIGKILL);
        }
        int status{}; while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {}
        std::cout << "worker_reaped pid=" << pid_ << " wait_status=" << status << " graceful=" << graceful << std::endl;
        if (shared_.memory) { store(shared_.region().alive, 0); Message disc; while (pop(shared_.region().acks, disc)) {} }
        pid_ = -1; pidfd_ = Fd{}; parent_ = Fd{}; log_ = Fd{};
        reset_worker_telemetry();
        if (arm_) { arm_->stop(); snapshot_.uart = arm_->terminal_status(); }
    }
    void collect_log() {
        if (!log_) return;
        char bytes[512]; ssize_t n = -1;
        for (unsigned b = 0; b < 4 && (n = read(log_.value, bytes, sizeof(bytes))) > 0; ++b) {
            log_tail_.append(bytes, static_cast<size_t>(n));
            if (log_tail_.size() > 2048) log_tail_.erase(0, log_tail_.size() - 2048);
            const auto fwd = std::min(static_cast<size_t>(n), 2048 - log_forwarded_);
            if (fwd) std::cerr.write(bytes, fwd);
            log_forwarded_ += fwd;
        }
        if (n == 0) log_ = Fd{};
    }
    std::filesystem::path path_, worker_, model_;
    Fd listener_, signals_, pidfd_, parent_, log_;
    std::string log_tail_; size_t log_forwarded_{}; sigset_t old_mask_{}; pid_t pid_{-1};
    Shared shared_; uint64_t generation_{}, next_id_{1}, serial_{}; Snapshot snapshot_;
    VisualMapping worker_visual_; uint64_t last_worker_visual_epoch_{0};
    VgaMapping worker_vga_; bool worker_vga_sealed_{false};
    BoardVisualState latest_visual_{}; bool has_latest_visual_{false};
    AnalyzerStatus analyzer_status_{}; bool has_analyzer_status_{false};
#ifdef VZLAB_CONTROL_TESTS
    void (*ack_delivered_hook_)(Supervisor&, size_t){nullptr};
#endif
    std::unique_ptr<ArmPair> arm_;
    std::array<std::optional<Peer>, 8> peers_;
    std::array<std::optional<Pending>, queue_size> pending_;
};
} // namespace
int supervise(const std::filesystem::path& socket, const std::filesystem::path& worker, const std::filesystem::path& model, const ArmConfig& arm) {
    return Supervisor(socket, worker, model, arm).run();
}
} // namespace vzlab::control
