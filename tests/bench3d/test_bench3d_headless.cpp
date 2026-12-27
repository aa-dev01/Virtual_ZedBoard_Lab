#include "artifacts.hpp"
#include "cli.hpp"
#include "project_launcher.hpp"
#include "rtl_bindings.hpp"
#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_model.hpp"
#include "bench/3d/board_power.hpp"
#include "bench/3d/control_client.hpp"
#include "bench/3d/deck_layout.hpp"
#include "bench/3d/display_metrics.hpp"
#include "bench/3d/highlight_bus.hpp"
#include "bench/3d/hud_layout.hpp"
#include "bench/3d/keymap.hpp"
#include "bench/3d/label_layout.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/onboarding.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/probe_mask_sync.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/scope_markers.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/silkscreen.hpp"
#include "bench/3d/slow_motion.hpp"
#include "bench/3d/studio_settings.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/top_bar_plan.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"
#include "bench/waveform.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"
#include "worker/pmod_card_runtime.hpp"
#include "worker/pmod_visual_bridge.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <linux/memfd.h>
#include <optional>
#include <poll.h>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <systemc>
#include <thread>
#include <utility>
#include <unistd.h>
#include <vector>

namespace {
using namespace vzlab::bench::d3d;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

void req(bool cond, std::string_view msg) { if (!cond) throw std::runtime_error(std::string(msg)); }
bool approx(float a, float b, float eps = 1e-3f) noexcept { return std::abs(a - b) <= eps; }
constexpr uint64_t kExpectedMeshHash = 0x6e840943c63e6b39ULL;
constexpr uint64_t kExpectedSilk512Hash = 0x844eab783870257dULL;

struct ScopedTempDir {
    fs::path path;
    explicit ScopedTempDir(std::string_view prefix = "vzlab_b3d") {
        static std::atomic<uint32_t> seq{0u};
        std::string t = (fs::temp_directory_path() /
            (std::string(prefix) + "_" + std::to_string(::getpid()) + "_" + std::to_string(seq++) + "_XXXXXX")).string();
        req(::mkdtemp(t.data()) != nullptr, "mkdtemp failed");
        path = t;
    }
    ~ScopedTempDir() { if (!path.empty()) { std::error_code ec; fs::remove_all(path, ec); } }
    ScopedTempDir(const ScopedTempDir&) = delete;
    ScopedTempDir& operator=(const ScopedTempDir&) = delete;
};

struct EnvGuard {
    std::vector<std::pair<std::string, std::optional<std::string>>> saved;
    EnvGuard(std::initializer_list<const char*> names) {
        for (const char* n : names) {
            const char* v = std::getenv(n);
            saved.emplace_back(n, v ? std::optional<std::string>(v) : std::nullopt);
        }
    }
    ~EnvGuard() {
        for (const auto& [k, v] : saved) {
            if (v) ::setenv(k.c_str(), v->c_str(), 1); else ::unsetenv(k.c_str());
        }
    }
};

struct JoinGuard {
    std::atomic<bool>* flag;
    std::thread& thr;
    ~JoinGuard() { if (flag) flag->store(true, std::memory_order_release); if (thr.joinable()) thr.join(); }
};

void write_text(const fs::path& p, std::string_view s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary | std::ios::trunc) << s;
}
std::vector<uint8_t> read_bytes(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    return {(std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>()};
}
Vec2 project_to_screen(const Vec3& world, const Mat4& vp_mat, const Rect& vp) noexcept {
    const Vec3 ndc = vp_mat.transform_point(world);
    return {vp.x + (ndc.x * 0.5f + 0.5f) * vp.w, vp.y + (0.5f - ndc.y * 0.5f) * vp.h};
}
Vec2 camera_project(const OrbitCamera& cam, const Vec3& world, const Rect& vp) {
    Mat4 v{}, p{}; Vec3 eye{};
    cam.compute_matrices(vp.w / vp.h, v, p, eye);
    return project_to_screen(world, p * v, vp);
}
void settle_camera(OrbitCamera& cam, float sec = 2.0f) { for (float t = 0; t < sec; t += 0.016f) cam.step(0.016f); }
float safe_area_frac(const WorkbenchRects& r, float w, float h) noexcept { return (r.safe_viewport.w * r.safe_viewport.h) / (w * h); }
bool rect_inside(const Rect& a, const Rect& b) noexcept {
    return a.w > 0 && a.h > 0 && a.x >= b.x - 0.01f && a.y >= b.y - 0.01f && a.x + a.w <= b.x + b.w + 0.01f && a.y + a.h <= b.y + b.h + 0.01f;
}
std::string ar_labels_of(const std::vector<ArBusRun>& runs) {
    std::string o;
    for (const auto& r : runs) { if (!o.empty()) o += " | "; o += r.label; }
    return o;
}
std::size_t count_open_fds() {
    DIR* d = ::opendir("/proc/self/fd"); req(d != nullptr, "opendir");
    std::size_t n = 0;
    while (const dirent* e = ::readdir(d)) if (e->d_name[0] != '.') ++n;
    ::closedir(d);
    return n;
}

// Unified mock supervisor helper for v11 fallback & VGA attach tests.
struct MockSupCfg {
    uint64_t full_gen{0x1122334455667788ULL};
    int expected_accepts{1};
    bool pre_m2_drop_first{false};
    bool attach_board_vis{false};
    uint32_t board_caps{0u};
    enum class VgaBehavior { None, IgnoreTimeoutThenLate, RejectInvalid, AgainThenAttach } vga{VgaBehavior::None};
};

struct MockSupResult {
    int accept_count{0}, vga_req_count{0};
    int64_t ctor_ms{0}, vga_wait_ms{0};
    bool status_handled{false}, visual_attached{false}, vga_attached{false}, fds_equal{true};
};

MockSupResult run_mock_sup(const MockSupCfg& cfg) {
    using namespace vzlab::ipc;
    ScopedTempDir tmp("vzlab_msup");
    const auto sock_path = tmp.path / "ctl.sock";
    Fd listener = vzlab::ipc::listen(sock_path);
    const uint32_t vgen = visual_generation_tag(cfg.full_gen);
    std::string err;

    VisualMapping bvm;
    if (cfg.attach_board_vis) {
        req(create_board_visual_shared(vgen, kBoardVisualRoleClient, bvm, err), "bvm: " + err);
        BoardVisualState init{}; init.epoch = 1u;
        req(publish_board_visual(*bvm.region, init, true), "bvm pub");
    }
    VgaMapping vga_vm;
    Fd vga_ro;
    if (cfg.vga == MockSupCfg::VgaBehavior::IgnoreTimeoutThenLate || cfg.vga == MockSupCfg::VgaBehavior::AgainThenAttach) {
        req(create_vga_visual_shared(vgen, vga_vm, err), "vga: " + err);
        set_vga_source_state(*vga_vm.rw(), VgaSource::Live);
        req(seal_vga_visual_future_write(vga_vm.fd, err) && reopen_vga_fd_readonly(vga_vm.fd, vga_ro, err), "vga seal/ro");
    }

    std::atomic<int> accepts{0}, vga_reqs{0};
    std::atomic<int64_t> vga_req_ns{0};
    std::atomic<bool> status_ok{false}, late_ready{false}, client_done{false};

    std::thread thr([&] {
        for (int ci = 0; ci < cfg.expected_accepts; ++ci) {
            pollfd lp{listener.value, POLLIN, 0};
            if (::poll(&lp, 1, 3000) <= 0) return;
            Fd peer(::accept4(listener.value, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
            if (!peer) return;
            ++accepts;
            Shared sh = create_shared(cfg.full_gen, 2u);
            Snapshot snap{}; snap.generation = cfg.full_gen; snap.serial = 1u; snap.boundary = 1u; snap.state = State::paused;
            constexpr unsigned kW[signal_count]{1,1,8,1,1,1,1,8,8,8,1,1,1,8,1,1,8,5,8,7,7};
            for (std::size_t n = 0; n < signal_count; ++n) snap.signals[n].width = kW[n];
            publish(sh.region(), snap);
            Message hello{}; hello.kind = Kind::hello; hello.generation = cfg.full_gen;
            if (!vzlab::ipc::send(peer.value, hello, {sh.memory.value, sh.notify.value})) return;
            notify(sh.notify.value);

            for (;;) {
                pollfd pp{peer.value, POLLIN, 0};
                if (::poll(&pp, 1, 3000) <= 0 || (pp.revents & (POLLERR | POLLHUP))) break;
                if (cfg.pre_m2_drop_first && ci == 0) {
                    char buf[sizeof(Message)]{};
                    if (::recv(peer.value, buf, sizeof(buf), MSG_DONTWAIT) != static_cast<ssize_t>(sizeof(Message))) {
                        store(sh.region().alive, 0u); break;
                    }
                } else {
                    BoardVisualAttachRequest peek{};
                    const ssize_t pn = ::recv(peer.value, &peek, sizeof(peek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT);
                    if (pn == static_cast<ssize_t>(sizeof(BoardVisualAttachRequest)) && peek.magic_value == kBoardVisualAttachMagic) {
                        BoardVisualAttachRequest r{}; (void)::recv(peer.value, &r, sizeof(r), MSG_DONTWAIT);
                        BoardVisualAttachReply rep{}; rep.magic_value = kBoardVisualAttachMagic; rep.visual_version = kBoardVisualVersion;
                        rep.generation = vgen; rep.status = cfg.attach_board_vis ? 0u : static_cast<uint32_t>(-Status::invalid);
                        rep.reserved = cfg.board_caps;
                        std::string se; (void)send_board_visual_attach_reply(peer.value, rep, cfg.attach_board_vis ? bvm.fd : -1, se);
                        continue;
                    }
                    if (pn == static_cast<ssize_t>(sizeof(VgaVisualAttachRequest)) && peek.magic_value == kVgaAttachMagic) {
                        VgaVisualAttachRequest vr{}; (void)::recv(peer.value, &vr, sizeof(vr), MSG_DONTWAIT);
                        const int nreq = ++vga_reqs;
                        if (cfg.vga == MockSupCfg::VgaBehavior::IgnoreTimeoutThenLate) {
                            int64_t zero = 0, now = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
                            vga_req_ns.compare_exchange_strong(zero, now, std::memory_order_release);
                            continue;
                        }
                        VgaVisualAttachReply vrep{}; vrep.magic_value = kVgaAttachMagic; vrep.version = kVgaVisualVersion; vrep.generation = vgen;
                        std::string se;
                        if (cfg.vga == MockSupCfg::VgaBehavior::RejectInvalid) {
                            vrep.status = static_cast<uint32_t>(-static_cast<int>(Status::invalid));
                            (void)send_vga_visual_attach_reply(peer.value, vrep, -1, se);
                        } else if (cfg.vga == MockSupCfg::VgaBehavior::AgainThenAttach) {
                            if (nreq == 1) { vrep.status = static_cast<uint32_t>(-static_cast<int>(Status::again)); (void)send_vga_visual_attach_reply(peer.value, vrep, -1, se); }
                            else { vrep.status = 0u; (void)send_vga_visual_attach_reply(peer.value, vrep, vga_ro.value, se); }
                        }
                        continue;
                    }
                }
                Message m{};
                if (!vzlab::ipc::receive(peer.value, m)) continue;
                if (m.op == Op::status) {
                    if (cfg.vga == MockSupCfg::VgaBehavior::IgnoreTimeoutThenLate) {
                        VgaVisualAttachReply lr{}; lr.magic_value = kVgaAttachMagic; lr.version = kVgaVisualVersion; lr.generation = vgen; lr.status = 0u;
                        std::string se; (void)send_vga_visual_attach_reply(peer.value, lr, vga_ro.value, se);
                        vga_ro = Fd{};
                    }
                    Message rep = m; rep.kind = Kind::completed; rep.status = Status::ok; rep.generation = cfg.full_gen; rep.value = rep.boundary = 1u;
                    (void)vzlab::ipc::send(peer.value, rep);
                    status_ok.store(true, std::memory_order_release);
                    late_ready.store(true, std::memory_order_release);
                    const auto dl = Clock::now() + std::chrono::milliseconds(2000);
                    while (!client_done.load(std::memory_order_acquire) && Clock::now() < dl) {
                        pollfd wp{peer.value, POLLIN, 0};
                        if (::poll(&wp, 1, 25) > 0) {
                            if (wp.revents & (POLLHUP | POLLERR)) break;
                            char tmpc = 0; const ssize_t rn = ::recv(peer.value, &tmpc, 1, MSG_PEEK | MSG_DONTWAIT);
                            if (rn == 0 || (rn < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) break;
                        }
                    }
                    break;
                }
            }
        }
    });
    JoinGuard jg{&client_done, thr};

    const auto t0 = Clock::now();
    VerifiedControlClient client(sock_path);
    const auto t1 = Clock::now();
    MockSupResult res{};
    res.ctor_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    res.visual_attached = client.visual_attached();
    res.vga_attached = client.vga_attached() && client.vga_region() != nullptr;
    if (const int64_t rns = vga_req_ns.load(std::memory_order_acquire); rns != 0) {
        const int64_t t1ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1.time_since_epoch()).count();
        res.vga_wait_ms = (t1ns - rns) / 1'000'000LL;
    }

    Snapshot snap{};
    req(client.snapshot(snap) && snap.boundary == 1u && snap.serial == 1u, "mock_sup initial snapshot");
    Message sreq{}; sreq.kind = Kind::request; sreq.op = Op::status; sreq.request_id = 88u;
    req(client.send(sreq), "mock_sup send status");
    if (cfg.vga == MockSupCfg::VgaBehavior::IgnoreTimeoutThenLate) {
        const auto wd = Clock::now() + std::chrono::milliseconds(2000);
        while (!late_ready.load(std::memory_order_acquire) && Clock::now() < wd) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        req(late_ready.load(std::memory_order_acquire), "late reply ready");
    }
    const std::size_t fds0 = count_open_fds();
    bool got = false;
    const auto dl = Clock::now() + std::chrono::milliseconds(2000);
    while (Clock::now() < dl && !got) {
        pollfd cp{client.socket_fd(), POLLIN, 0};
        if (::poll(&cp, 1, 25) > 0)
            for (const auto& m : client.receive())
                if (m.request_id == 88u && m.kind == Kind::completed && m.status == Status::ok) got = true;
    }
    res.fds_equal = (count_open_fds() == fds0);
    req(got, "mock_sup status completion");
    client_done.store(true, std::memory_order_release);
    client.close();
    thr.join();
    res.status_handled = status_ok.load(std::memory_order_acquire);
    res.accept_count = accepts.load();
    res.vga_req_count = vga_reqs.load();
    return res;
}

struct LiveWorkerFixture {
    ScopedTempDir tmp;
    fs::path sock_path;
    pid_t pid{-1};
    vzlab::ipc::Fd sock;
    vzlab::ipc::Message hello{};
    vzlab::ipc::Shared shared;
    uint32_t visual_gen{0u};
    vzlab::ipc::VisualMapping visual_mapping;
    uint64_t next_req_id{1u};

    static fs::path resolve_bin(const std::string& ov, std::string_view name) {
        if (!ov.empty()) return ov;
        std::error_code ec;
        const auto self = fs::read_symlink("/proc/self/exe", ec);
        req(!ec && !self.empty(), "read_symlink /proc/self/exe");
        return self.parent_path() / name;
    }
    void terminate() noexcept {
        if (pid <= 0) return;
        ::kill(pid, SIGTERM);
        int st = 0;
        for (int i = 0; i < 150; ++i) {
            const pid_t r = ::waitpid(pid, &st, WNOHANG);
            if (r == pid || (r < 0 && errno != EINTR)) { pid = -1; return; }
            ::poll(nullptr, 0, 10);
        }
        ::kill(pid, SIGKILL);
        while (::waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        pid = -1;
    }
    ~LiveWorkerFixture() { terminate(); }

    LiveWorkerFixture(std::string_view prefix, const std::string& ctl_ov, const std::string& wrk_ov)
        : tmp(prefix), sock_path(tmp.path / "ctl.sock") {
        using namespace vzlab::ipc;
        const auto ctl = resolve_bin(ctl_ov, "vzlabctl"), wrk = resolve_bin(wrk_ov, "vzlab-plsim");
        req(fs::exists(ctl) && fs::exists(wrk), "missing ctl/worker binary");
        pid = ::fork(); req(pid >= 0, "fork");
        if (pid == 0) {
            if (int dn = ::open("/dev/null", O_WRONLY); dn >= 0) { ::dup2(dn, STDOUT_FILENO); ::close(dn); }
            std::string b = ctl.string(), s = sock_path.string(), w = wrk.string();
            char* argv[] = {b.data(), const_cast<char*>("--socket"), s.data(), const_cast<char*>("--worker"), w.data(), const_cast<char*>("serve"), nullptr};
            ::execv(b.c_str(), argv); ::_exit(127);
        }
        const auto dl = Clock::now() + std::chrono::milliseconds(5000);
        while (Clock::now() < dl) {
            try { sock = vzlab::ipc::connect(sock_path); break; } catch (...) {}
            int st = 0; req(::waitpid(pid, &st, WNOHANG) == 0, "vzlabctl exited prematurely");
            ::poll(nullptr, 0, 10);
        }
        req(bool(sock), "connect timeout");
        shared = receive_shared(sock.value, 2u, hello);
        visual_gen = visual_generation_tag(hello.generation);
        std::string err;
        req(visual_gen != 0u && request_board_visual_shared(sock.value, visual_gen, visual_mapping, 2000, err) && visual_mapping.region,
            "visual attach: " + err);
    }

    vzlab::ipc::Message send_msg(vzlab::ipc::Message r, int timeout_ms = 3000) {
        using namespace vzlab::ipc;
        r.kind = Kind::request; r.generation = hello.generation; r.request_id = next_req_id++;
        const auto dl = Clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!vzlab::ipc::send(sock.value, r)) {
            req(Clock::now() < dl, "send timeout");
            pollfd p{sock.value, POLLOUT, 0}; ::poll(&p, 1, 20);
        }
        for (;;) {
            const auto now = Clock::now(); req(now < dl, "reply timeout");
            const int rem = std::max(1, static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(dl - now).count()));
            pollfd p{sock.value, POLLIN, 0}; int pr = 0;
            do { pr = ::poll(&p, 1, rem); } while (pr < 0 && errno == EINTR);
            req(pr > 0, "poll reply");
            Message rep{};
            if (!vzlab::ipc::receive(sock.value, rep)) continue;
            req(rep.generation == hello.generation, "gen mismatch");
            if (rep.request_id != r.request_id || rep.kind == Kind::accepted) continue;
            req(rep.kind == Kind::completed, "unexpected reply kind");
            return rep;
        }
    }
    vzlab::ipc::Message send_cmd(vzlab::ipc::Op op, uint64_t val = 0, uint64_t ext = 0, int t = 3000) {
        vzlab::ipc::Message r{}; r.op = op; r.value = val; r.extra = ext; return send_msg(r, t);
    }
    void wait_snapshot(const vzlab::ipc::Message& rep, vzlab::ipc::Snapshot& out, std::string_view lbl, int t = 3000) {
        const auto dl = Clock::now() + std::chrono::milliseconds(t);
        while (Clock::now() < dl) {
            if (vzlab::ipc::latest(shared.region(), hello.generation, out) && out.serial >= rep.value && out.boundary >= rep.boundary) return;
            if (vzlab::ipc::wait(shared.notify.value, 20)) vzlab::ipc::drain(shared.notify.value);
        }
        req(false, "wait_snapshot timeout: " + std::string(lbl));
    }
    template <typename P>
    void wait_visual(P&& pred, vzlab::ipc::BoardVisualState& out, std::string_view lbl, int t = 3000) {
        const auto dl = Clock::now() + std::chrono::milliseconds(t);
        while (Clock::now() < dl) {
            vzlab::ipc::BoardVisualState s{};
            if (vzlab::ipc::read_board_visual(*visual_mapping.region, s) && pred(s)) { out = s; return; }
            ::poll(nullptr, 0, 10);
        }
        req(false, "wait_visual timeout: " + std::string(lbl));
    }
    void shutdown_cleanly() {
        req(send_cmd(vzlab::ipc::Op::server_stop).status == vzlab::ipc::Status::ok, "server_stop");
        const auto dl = Clock::now() + std::chrono::milliseconds(3000);
        int st = 0; bool exited = false;
        while (Clock::now() < dl) {
            if (::waitpid(pid, &st, WNOHANG) == pid) { pid = -1; exited = true; break; }
            ::poll(nullptr, 0, 10);
        }
        req(exited && WIFEXITED(st) && WEXITSTATUS(st) == 0 && !fs::exists(sock_path), "clean exit & socket cleanup");
    }
};

// --- 1. board-model ---
void test_board_model() {
    req(approx(kBoardWidthMm, 160.0f) && approx(kBoardDepthMm, 134.6f) && approx(kBoardThicknessMm, 1.6f), "board dims");
    const PartSpec* pcb = find_part_by_id(0u);
    req(pcb && pcb->name == "PCB" && pcb->kind == PartKind::PcbSlab && approx(pcb->center_mm.x, 0) &&
            approx(pcb->center_mm.z, 0) && approx(pcb->center_mm.y, 0.8f), "PCB part");

    std::set<uint32_t> ids; std::set<std::string_view> names; std::set<int> btn_bits;
    int sw = 0, ld = 0, btn = 0, pmod = 0, mh = 0;
    for (const auto& p : kBoardParts) {
        req(!p.name.empty() && ids.insert(p.id).second && names.insert(p.name).second &&
                p.size_mm.x > 0 && p.size_mm.y > 0 && p.size_mm.z > 0, "part validity");
        if (p.kind == PartKind::SlideSwitch && p.interactive) { ++sw; req(p.signal_net_id == 16 && p.bit_index >= 0 && p.bit_index < 8, "sw"); }
        if (p.kind == PartKind::LedSmd && p.signal_net_id == 18) { ++ld; req(p.emissive_index == p.bit_index, "ld"); }
        if (p.kind == PartKind::TactButton) {
            ++btn;
            // Regression: TactButton bit_index uniquely maps 0..8 (BTNC..BTNU=0..4, PB1..PS-RST=5..8).
            req(p.bit_index >= 0 && p.bit_index < 9 && btn_bits.insert(p.bit_index).second, "TactButton bit_index 0..8 unique");
        }
        if (p.kind == PartKind::PmodHeader2x6) ++pmod;
        if (p.kind == PartKind::MountingHole) ++mh;
    }
    req(sw == 8 && ld == 8 && btn == 9 && pmod == 5 && mh == 4, "part counts");
    const auto *sw7 = find_part_by_name("SW7"), *sw0 = find_part_by_name("SW0"), *ld7 = find_part_by_name("LD7"), *ld0 = find_part_by_name("LD0");
    req(sw7 && sw0 && ld7 && ld0 && sw7->center_mm.x < sw0->center_mm.x && approx(sw7->center_mm.x, ld7->center_mm.x) &&
            approx(sw0->center_mm.x, ld0->center_mm.x) && sw0->pin_label == "F22" && sw7->pin_label == "M15" &&
            ld0->pin_label == "T22" && ld7->pin_label == "U14", "SW/LD alignment & labels");
    for (std::string_view n : {"DISP1","BTNC","BTND","BTNL","BTNR","BTNU","PB1","PB2","PROG","PS-RST","LD12","LD13","JA","JB","JC","JD","JE",
                               "J20","SW8","J17","J14","J13","J6","J7","J5","J4","J11","ETH_LINK","ETH_ACT","J9","J10","J2","JP7-11","ZYNQ",
                               "IC25","IC26","J1","JTAG","IC6","IC7","IC29","L6","L7","C365","C366","J18"})
        req(find_part_by_name(n) != nullptr, "missing part");
    const auto pins = pmod_pin_specs();
    req(pins.size() == 32u, "32 Pmod pins");
    std::set<uint32_t> nets;
    for (const auto& pin : pins) {
        req(pin.net_id >= 27u && pin.net_id <= 58u && nets.insert(pin.net_id).second &&
                pin.obb.half_extents.x > 0.5f && pin.obb.half_extents.y > 0.5f && pin.obb.half_extents.z > 0.5f, "pin OBB");
        const PartSpec* hdr = find_part_by_name(pin.port_name);
        req(hdr && intersect_ray_obb({{pin.obb.center.x, 30.0f, pin.obb.center.z}, {0, -1, 0}},
                                     OBB::from_center_size_yaw(hdr->center_mm, hdr->size_mm, hdr->yaw_deg)).has_value(), "pin inside header");
    }
    const uint64_t h1 = board_layout_hash();
    req(h1 != 0ULL && h1 == board_layout_hash(), "layout hash");
    std::cout << "PASS bench3d.board-model\n";
}

// --- 2. meshgen-golden ---
void test_meshgen_golden() {
    const MeshData m = generate_zedboard_mesh();
    req(m.total_triangles() >= 15000u && m.total_triangles() < 80000u && !m.vertices.empty() && !m.indices.empty() && m.indices.size() % 3 == 0, "mesh bounds");
    for (const auto& v : m.vertices)
        req(std::isfinite(v.pos.x) && std::isfinite(v.pos.y) && std::isfinite(v.pos.z) &&
                std::isfinite(v.normal.x) && std::isfinite(v.normal.y) && std::isfinite(v.normal.z) && approx(length(v.normal), 1.0f), "vtx");
    for (uint32_t idx : m.indices) req(idx < m.vertices.size(), "idx");
    int cnt[7]{};
    for (const auto& r : m.ranges) {
        req(r.index_count > 0 && r.index_count % 3 == 0 && r.index_offset + r.index_count <= m.indices.size(), "range");
        ++cnt[static_cast<int>(r.kind)];
    }
    req(cnt[static_cast<int>(SubmeshKind::BoardTop)] == 1 && cnt[static_cast<int>(SubmeshKind::StaticParts)] == 1 &&
            cnt[static_cast<int>(SubmeshKind::SwitchLever)] == 9 && cnt[static_cast<int>(SubmeshKind::ButtonPlunger)] == 9 &&
            cnt[static_cast<int>(SubmeshKind::OledGlass)] == 1 && cnt[static_cast<int>(SubmeshKind::DeskPlane)] == 1 &&
            cnt[static_cast<int>(SubmeshKind::LedLens)] == 12, "submesh counts");
    const uint64_t h1 = hash_mesh(m);
    req(h1 == kExpectedMeshHash && h1 == hash_mesh(generate_zedboard_mesh()), "mesh golden hash");
    std::cout << "PASS bench3d.meshgen-golden\n";
}

// --- 3. silkscreen-golden ---
void test_silkscreen_golden() {
    const PcbTextureSet a = bake_pcb_textures(512u), b = bake_pcb_textures(512u);
    const uint64_t ha = a.hash();
    req(a.width == 512u && a.height == 512u && a.albedo_ao_rgba.size() == 512u * 512u * 4u &&
            a.material_normal_rgba.size() == 512u * 512u * 4u && a.albedo_ao_mips.size() == 9u &&
            a.material_normal_mips.size() == 9u && a.albedo_ao_mips.back().width == 1u &&
            a.material_normal_mips.back().height == 1u && ha == b.hash() && ha == kExpectedSilk512Hash, "512 atlas & hash");
    bool w = false, g = false, ao = false, ns = false;
    for (std::size_t i = 0; i < a.albedo_ao_rgba.size(); i += 4u) {
        const uint8_t r = a.albedo_ao_rgba[i], gr = a.albedo_ao_rgba[i + 1], bl = a.albedo_ao_rgba[i + 2], av = a.albedo_ao_rgba[i + 3];
        if (r > 220 && gr > 220 && bl > 220) w = true;
        if (r > 190 && gr > 150 && bl < 100 && a.material_normal_rgba[i + 1] > 180) g = true;
        if (av < 140) ao = true;
        if (a.material_normal_rgba[i + 2] != 128 || a.material_normal_rgba[i + 3] != 128) ns = true;
    }
    req(w && g && ao && ns, "silkscreen features");

    ScopedTempDir tmp("vzlab_silk");
    const auto cdir = tmp.path / "cache", cp = cache_file_path(512u, cdir);
    req(save_pcb_cache(a, cp) && load_pcb_cache(cp, 512u)->hash() == ha, "cache roundtrip");
    PcbTextureSet base{a.width, a.height, a.albedo_ao_rgba, a.material_normal_rgba, {}, {}};
    req(save_pcb_cache(base, cp) && load_pcb_cache(cp, 512u)->hash() == ha, "base-only cache");
    { std::fstream f(cp, std::ios::in | std::ios::out | std::ios::binary); f.seekp(-1, std::ios::end); char bad = static_cast<char>(a.material_normal_rgba.back() ^ 0xFFu); f.write(&bad, 1); }
    req(!load_pcb_cache(cp, 512u).has_value(), "corrupt rejected");
    { struct { uint64_t m; uint32_t v, s; uint64_t lh, ph, len; } leg{0x565A504342303031ULL, 1, 512, board_layout_hash(), ha, 512u * 512u * 4u};
      std::fstream f(cp, std::ios::in | std::ios::out | std::ios::binary); f.seekp(0); f.write(reinterpret_cast<const char*>(&leg), sizeof(leg)); }
    req(!load_pcb_cache(cp, 512u).has_value() && load_or_bake_pcb_textures(512u, cdir).hash() == ha, "VZP1 reject & rebake");

    const auto pdir = tmp.path / "perm", sdir = tmp.path / "sym";
    req(::mkdir(pdir.c_str(), 0700) == 0 && ::mkdir(sdir.c_str(), 0700) == 0, "mkdir");
    const auto pc = cache_file_path(512u, pdir), sc = cache_file_path(512u, sdir);
    req(save_pcb_cache(a, pc) && load_pcb_cache(pc, 512u)->hash() == ha, "perm save/load");
    req(::chmod(pc.c_str(), 0664) == 0 && !load_pcb_cache(pc, 512u).has_value() && ::chmod(pc.c_str(), 0600) == 0 && load_pcb_cache(pc, 512u)->hash() == ha, "file perm");
    req(::chmod(pdir.c_str(), 0777) == 0 && !load_pcb_cache(pc, 512u).has_value() && !save_pcb_cache(a, pc) && ::chmod(pdir.c_str(), 0700) == 0, "dir perm");
    fs::create_symlink(cp, sc);
    req(!load_pcb_cache(sc, 512u).has_value(), "symlink rejected");
    { EnvGuard eg{"XDG_CACHE_HOME", "HOME"}; ::unsetenv("XDG_CACHE_HOME"); ::unsetenv("HOME");
      req(cache_file_path(512u).empty(), "unset env");
      ::setenv("XDG_CACHE_HOME", "rel/dir", 1);
      req(cache_file_path(512u).empty() && cache_file_path(512u, "rel/ov").empty(), "rel rejected"); }
    const PcbTextureSet t2k = bake_pcb_textures(2048u);
    req(t2k.width == 2048u && t2k.albedo_ao_rgba.size() == 2048u * 2048u * 4u && t2k.albedo_ao_mips.size() == 11u && t2k.material_normal_mips.size() == 11u, "2048 bake");
    std::cout << "PASS bench3d.silkscreen-golden\n";
}

// --- 4. scene-picking ---
void test_scene_picking() {
    BenchScene scene;
    const Rect vp{0, 44, 960, 640};
    SceneInput in{};
    SceneFrame f0 = scene.step(in, vp, 0.016f, false);
    req(f0.dynamic_parts.size() == 18u && f0.leds[kEmissivePower].intensity > 0.9f, "init scene");
    for (std::string_view n : {"SW0","SW1","SW2","SW3","SW4","SW5","SW6","SW7","BTNC","BTND","BTNL","BTNR","BTNU","PB1","PB2","PROG","PS-RST","DISP1","ZYNQ","J1","J11","SW8"}) {
        const PartSpec* p = find_part_by_name(n); req(p != nullptr, "part");
        const Vec2 sp = project_to_screen(p->center_mm, f0.view_proj, vp);
        const auto h = scene.pick(sp.x, sp.y, vp);
        req(h && h->kind == PickHit::Kind::Part && h->id == p->id, "pick part");
    }
    const PartSpec* sw8 = find_part_by_name("SW8");
    req(sw8->id == kPartIdPowerSwitch && !sw8->interactive && sw8->signal_net_id != 16, "SW8 invariant");
    for (const auto& pin : pmod_pin_specs()) {
        const Vec2 sp = project_to_screen(pin.obb.center, f0.view_proj, vp);
        const auto h = scene.pick(sp.x, sp.y, vp);
        req(h && h->kind == PickHit::Kind::PmodPin && h->id == pin.net_id, "pick PmodPin");
    }
    const Vec2 off = project_to_screen({-150, 0, -120}, f0.view_proj, vp);
    req(!scene.pick(off.x, off.y, vp).has_value(), "off-board miss");

    scene.camera().apply_preset(CameraPreset::IsometricDesk, false);
    in.switches_val = 0x55u; in.buttons_val = 0x10u; // BTNU bit 4 regression check + spring animation
    in.leds_val = 0x03u; in.leds_x = 0x04u; in.leds_z = 0x08u; in.fault_mask_64 = (1ULL << 18u); in.eth_link = in.eth_act = true;
    SceneFrame mid = scene.step(in, vp, 0.125f, false);
    req(mid.needs_redraw && mid.leds[0].intensity > 0.9f && !mid.leds[0].unknown_x && mid.leds[0].fault &&
            mid.leds[2].unknown_x && mid.leds[3].high_z && mid.leds[kEmissiveEthLink].intensity > 0.9f &&
            mid.leds[kEmissiveEthAct].intensity > 0.9f, "mid anim/LEDs");
    SceneFrame settled{};
    for (int i = 0; i < 40; ++i) settled = scene.step(in, vp, 0.016f, false);
    req(!settled.needs_redraw && approx(scene.camera().target.z, 4.0f, 0.2f) && approx(scene.camera().distance_mm, 474.0f, 0.5f) &&
            approx(scene.camera().pitch_deg, 35.0f, 0.2f) && approx(scene.camera().fov_deg, 27.0f, 0.2f), "settled preset");
    // Regression: buttons_val=0x10 (bit 4) depresses BTNU (id=22) plunger by ~0.75mm while BTNC (id=18) stays unpressed.
    for (const auto& dp : settled.dynamic_parts) {
        if (dp.part_id == 22u) req(approx(dp.model.at(1, 3), kBoardThicknessMm + 2.95f - 0.75f, 0.05f), "BTNU depressed");
        if (dp.part_id == 18u) req(approx(dp.model.at(1, 3), kBoardThicknessMm + 2.95f, 0.05f), "BTNC unpressed");
    }

    // IPC v12 continuous 12-ch PWM + X/Z/fault
    {
        SceneInput vi = in; vi.has_visual_state = true; vi.leds_x = vi.leds_z = 0; vi.fault_mask_64 = 0;
        vi.led_duty = {0.0f, 0.25f, 0.50f, 0.75f, 1.0f, 0.0f, 0.0f, 0.80f, 1.0f, 0.60f, 0.90f, 0.35f};
        vi.led_x_mask = 1u << 5u; vi.led_z_mask = 1u << 6u; vi.led_fault_mask = 1u << 1u;
        SceneFrame vf = scene.step(vi, vp, 0.016f, false);
        req(vf.needs_redraw && vf.leds[1].fault && vf.leds[5].unknown_x && !vf.leds[5].high_z && vf.leds[6].high_z && !vf.leds[6].unknown_x, "vis flags");
        for (std::size_t i : {0u, 1u, 2u, 3u, 4u, 7u, 8u, 9u, 10u, 11u}) req(approx(vf.leds[i].intensity, vi.led_duty[i], 1e-4f), "vis duty");
        (void)scene.step(in, vp, 0.016f, false); (void)scene.step(in, vp, 0.016f, false);
    }
    // M3B Pmod visual + cross-highlight table
    {
        SceneInput mi = in; mi.has_pmod_visual = mi.show_pin_overlays = true; mi.probed_pmod_mask = (1u << 0) | (1u << 8) | (1u << 24);
        for (std::size_t i = 0; i < 32u; ++i)
            mi.pmod_pins[i] = {static_cast<uint8_t>(i < 16 ? 1 : 0), static_cast<uint8_t>(i < 8 ? (i & 1) : 3), static_cast<uint8_t>(i == 24 ? 2 : 0), static_cast<uint8_t>(i * 4)};
        mi.cross_highlight_net = 27u;
        SceneFrame f = scene.step(mi, vp, 0.016f, false);
        req(f.needs_redraw && f.has_pmod_visual && f.show_pin_overlays && f.probed_pmod_mask == mi.probed_pmod_mask &&
                f.pmod_pins == mi.pmod_pins && f.cross_highlight_pmod_index == 0u && f.cross_highlight_part_min > f.cross_highlight_part_max, "JA1 hl");
        mi.cross_highlight_net = 58u;
        req(scene.step(mi, vp, 0.016f, false).cross_highlight_pmod_index == 31u, "JD10 hl");
        for (auto [net, lo, hi] : std::initializer_list<std::tuple<uint32_t, uint32_t, uint32_t>>{
                 {16u, 1u, 8u}, {18u, 9u, 16u}, {17u, 18u, 22u}, {0u, 50u, 50u}, {21u, 29u, 29u}, {10u, 30u, 30u}}) {
            mi.cross_highlight_net = net;
            SceneFrame sf = scene.step(mi, vp, 0.016f, false);
            req(!sf.cross_highlight_pmod_index && sf.cross_highlight_part_min == lo && sf.cross_highlight_part_max == hi, "net hl");
        }
        (void)scene.step(in, vp, 0.016f, false); (void)scene.step(in, vp, 0.016f, false);
    }
    scene.camera().pan(12, -8);
    req(scene.step(in, vp, 0.016f, false).needs_redraw && !scene.step(in, vp, 0.016f, false).needs_redraw, "pan settle");
    scene.camera().ortho_mode = true;
    SceneFrame of = scene.step(in, vp, 0.016f, true);
    const PartSpec* sw3 = find_part_by_name("SW3");
    const Vec2 s3 = project_to_screen(sw3->center_mm, of.view_proj, vp);
    const auto oh = scene.pick(s3.x, s3.y, vp);
    req(of.ortho_mode && oh && oh->kind == PickHit::Kind::Part && oh->id == sw3->id, "ortho pick");

    // Attached/detached Pmod OLED & tilted ACL card picking
    scene.camera().ortho_mode = false; scene.camera().apply_preset(CameraPreset::TopDown, true);
    SceneInput ci = in; ci.pmod_cards.oled_port = 1; ci.pmod_cards.acl_port = 3; ci.pmod_cards.acl_pitch_deg = 28; ci.pmod_cards.acl_roll_deg = -22; ci.pmod_cards.oled_valid = ci.pmod_cards.oled_display_on = true;
    req(scene.frame_board_to_viewport(vp, vp, ci.pmod_cards, true), "card frame");
    SceneFrame cf = scene.step(ci, vp, 0.016f, true);
    const auto otf = pmod_oled_card_transform(1), atf = pmod_acl_card_transform(3, 28, -22);
    const Vec2 osp = project_to_screen(otf->obb.center, cf.view_proj, vp), asp = project_to_screen(atf->obb.center, cf.view_proj, vp);
    const auto olh = scene.pick(osp.x, osp.y, vp), aclh = scene.pick(asp.x, asp.y, vp);
    req(olh && olh->kind == PickHit::Kind::PmodCard && olh->id == kPmodCardPartIdOled && olh->card_port == 1 &&
            aclh && aclh->kind == PickHit::Kind::PmodCard && aclh->id == kPmodCardPartIdAcl && aclh->card_port == 3, "card pick");
    (void)scene.step(in, vp, 0.016f, true);
    const auto om = scene.pick(osp.x, osp.y, vp), am = scene.pick(asp.x, asp.y, vp);
    req((!om || om->kind != PickHit::Kind::PmodCard) && (!am || am->kind != PickHit::Kind::PmodCard), "detached miss");
    std::cout << "PASS bench3d.scene-picking\n";
}

// --- 5. workbench-layout ---
void test_workbench_layout() {
    for (auto [ren, force, exp] : std::initializer_list<std::tuple<const char*, bool, QualityTier>>{
             {"llvmpipe (LLVM 19.1.0)", false, QualityTier::Software}, {"Gallium 0.4 on softpipe", false, QualityTier::Software},
             {"Mesa SWRast", false, QualityTier::Software}, {"Google SwiftShader", false, QualityTier::Software},
             {"Mesa Intel(R) Iris(R) Xe Graphics", false, QualityTier::Gpu}, {"NVIDIA RTX 4080", true, QualityTier::Software}})
        req(select_tier(ren, force) == exp, "tier");
    req(workspace_mode_name(WorkspaceMode::Bench) == "bench" && workspace_mode_name(WorkspaceMode::Scope) == "scope" &&
            workspace_mode_name(WorkspaceMode::Video) == "video" && parse_workspace_mode("video") == WorkspaceMode::Video &&
            parse_workspace_mode("SCOPE") == WorkspaceMode::Scope && parse_workspace_mode("Bench") == WorkspaceMode::Bench &&
            !parse_workspace_mode("foo") && !parse_workspace_mode("") && workspace_mode_from_int(2) == WorkspaceMode::Video &&
            workspace_mode_from_int(9) == WorkspaceMode::Bench, "workspace modes");
    WorkbenchLayoutState def{};
    req(def.mode == WorkspaceMode::Bench && !def.bottom_open && !def.right_open && def.deck_open && !def.vga_popped_out &&
            approx(def.top_bar_px, 48) && approx(def.deck_px, 144) && approx(def.side_stage_px, 560), "defaults");
    auto r = compute_workbench_rects(def, 1920, 1080, 1);
    req(approx(r.top_bar.h, 48) && approx(r.viewport.w, 1920) && approx(r.viewport.h, 1080) && approx(r.deck.h, 144, 0.5f) &&
            approx(r.deck.y + r.deck.h, 1080, 0.5f) && approx(r.safe_viewport.y + r.safe_viewport.h, r.deck.y, 0.5f) &&
            r.top_bar.contains(100, 10) && !r.safe_viewport.contains(100, 10) && r.bottom_drawer.h == 0 && r.right_drawer.w == 0 && r.side_stage.w == 0, "1080 bench");
    def.deck_open = false;
    req(approx(compute_workbench_rects(def, 1920, 1080, 1).safe_viewport.h, 1032), "bare 1080");
    def.bottom_open = def.right_open = true;
    r = compute_workbench_rects(def, 1920, 1080, 1);
    req(approx(r.right_drawer.w, 360, 0.5f) && approx(r.bottom_drawer.h, 470, 0.5f) &&
            approx(r.bottom_drawer.x + r.bottom_drawer.w, r.right_drawer.x, 0.5f) && approx(r.bottom_drawer.y + r.bottom_drawer.h, 1080, 0.5f), "drawers");
    WorkbenchLayoutState fl{}; fl.right_open = true; fl.right_px = 180;
    req(compute_workbench_rects(fl, 1440, 900, 1).right_drawer.w >= 299.5f && approx(compute_workbench_rects(fl, 1280, 720, 1).right_drawer.w, 260, 0.5f), "floors");
    for (auto [w, h] : std::initializer_list<std::pair<float, float>>{{1366, 768}, {1280, 720}, {1100, 700}}) {
        WorkbenchLayoutState st{}; st.right_open = st.bottom_open = true; st.bottom_px = 600;
        const auto pr = compute_workbench_rects(st, w, h, 1);
        req(pr.right_drawer.w > 0 && pr.right_drawer.w <= 0.30f * w + 0.5f && pr.bottom_drawer.h > 0 && pr.bottom_drawer.h <= 0.60f * (h - pr.top_bar.h) + 0.5f, "prop");
    }
    WorkbenchLayoutState bd{}; bd.deck_open = false;
    req(safe_area_frac(compute_workbench_rects(bd, 1440, 900, 1), 1440, 900) >= 0.94f && safe_area_frac(compute_workbench_rects(bd, 1280, 720, 1), 1280, 720) >= 0.93f, "bare frac");
    bd.deck_open = true;
    req(safe_area_frac(compute_workbench_rects(bd, 1440, 900, 1), 1440, 900) >= 0.78f && safe_area_frac(compute_workbench_rects(bd, 1280, 720, 1), 1280, 720) >= 0.72f &&
            approx(compute_workbench_rects(bd, 1024, 720, 1).deck.h, 128, 0.5f) && approx(compute_workbench_rects(bd, 1100, 900, 1).deck.h, 144, 0.5f) &&
            approx(compute_workbench_rects(bd, 2048, 1600, 2).deck.h, 256, 1.0f), "deck budget");
    WorkbenchLayoutState sc{}; sc.mode = WorkspaceMode::Scope; sc.bottom_open = true; sc.deck_open = false;
    auto sr = compute_workbench_rects(sc, 1440, 900, 1);
    req(sr.deck.h == 0 && approx(sr.bottom_drawer.h, 470, 0.5f) && safe_area_frac(sr, 1440, 900) >= 0.40f && !rects_overlap(sr.bottom_drawer, sr.safe_viewport), "scope");
    sc.deck_open = true; sr = compute_workbench_rects(sc, 1440, 900, 1);
    req(sr.deck.h > 0 && sr.bottom_drawer.h > 0 && approx(sr.deck.y, sr.safe_viewport.y + sr.safe_viewport.h, 0.5f) &&
            approx(sr.bottom_splitter.y, sr.deck.y + sr.deck.h, 0.5f) && !rects_overlap(sr.deck, sr.bottom_drawer), "scope+deck");
    for (auto [w, h] : std::initializer_list<std::pair<float, float>>{{1920, 1080}, {1440, 900}, {1280, 720}, {1024, 700}, {960, 620}})
        for (bool ro : {false, true}) {
            WorkbenchLayoutState vs{}; vs.mode = WorkspaceMode::Video; vs.right_open = ro;
            const auto vr = compute_workbench_rects(vs, w, h, 1);
            req(vr.side_stage.w > 0 && vr.safe_viewport.w >= 0.40f * w - 0.5f && !rects_overlap(vr.side_stage, vr.safe_viewport) &&
                    !rects_overlap(vr.side_stage, vr.right_drawer) && approx(vr.side_stage.h, h - vr.top_bar.h, 0.5f) &&
                    vr.deck.h > 0 && !rects_overlap(vr.deck, vr.side_stage) &&
                    vr.safe_viewport.x + vr.safe_viewport.w + vr.side_stage.w + vr.right_splitter.w + vr.right_drawer.w <= w + 0.5f, "video");
        }
    WorkbenchLayoutState vp_st{}; vp_st.mode = WorkspaceMode::Video; vp_st.vga_popped_out = true;
    req(compute_workbench_rects(vp_st, 1440, 900, 1).side_stage.w == 0, "popped out");
    WorkbenchLayoutState sp{}; sp.full_bleed = false;
    auto spr = compute_workbench_rects(sp, 1920, 1080, 1);
    req(approx(spr.viewport.y, spr.safe_viewport.y) && approx(spr.viewport.h, spr.safe_viewport.h), "split mode");
    for (float s : {1.0f, 1.5f, 2.0f}) {
        WorkbenchLayoutState st{}; st.bottom_open = st.right_open = true;
        auto dr = compute_workbench_rects(st, 1920 * s, 1080 * s, s);
        req(approx(dr.top_bar.h, 48 * s, 0.5f) && approx(dr.right_drawer.w, 360 * s, 1) && approx(dr.bottom_drawer.h, 470 * s, 1), "dpi");
    }
    WorkbenchLayoutState cl{}; cl.bottom_open = cl.right_open = true;
    req(compute_workbench_rects(cl, 1440, 900, 2).bottom_drawer.h < 940 && approx(cl.bottom_px, 470) &&
            approx(compute_workbench_rects(cl, 1440, 900, 1).bottom_drawer.h, 470, 0.5f), "clamp preserves prefs");
    for (auto [w, h] : std::initializer_list<std::pair<float, float>>{{640, 480}, {400, 300}})
        for (auto m : {WorkspaceMode::Bench, WorkspaceMode::Scope, WorkspaceMode::Video}) {
            WorkbenchLayoutState st{}; st.mode = m; st.bottom_open = (m == WorkspaceMode::Scope); st.right_open = true;
            auto sm = compute_workbench_rects(st, w, h, 1);
            req(sm.safe_viewport.w >= 320 && sm.safe_viewport.h >= 220, "min safe floor");
        }
    WorkbenchLayoutState cr{}; cr.right_open = true;
    req(compute_workbench_rects(cr, 960, 620, 2).right_drawer.w == 0 && approx(cr.right_px, 360), "960@2x collapse");
    WorkbenchLayoutState sm{}; sm.mode = WorkspaceMode::Scope; sm.bottom_open = true; sm.deck_open = false;
    for (float s : {1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f}) {
        auto rr = compute_workbench_rects(sm, std::max(960.0f, std::ceil(top_bar_min_width() * s)), std::max(620.0f, std::ceil(workbench_min_scope_height_pt() * s)), s);
        req(rr.bottom_drawer.h >= 100 * s - 0.5f && rr.safe_viewport.h >= 220 * s - 0.5f, "min scope height");
    }
    req(compute_workbench_rects(sm, 960, 620, 2).bottom_drawer.h == 0, "cramped scope");
    std::cout << "PASS bench3d.workbench-layout\n";
}

// --- 6. deck-layout ---
void check_deck(const DeckZoneRects& z, float w, float h, float s) {
    constexpr float E = 0.01f;
    req(z.valid, "deck valid");
    const Rect deck{0, 0, w, h};
    const std::array<Rect, 3> zs{z.bits, z.dpad, z.pmod_rack};
    for (std::size_t i = 0; i < 3; ++i) { req(rect_inside(zs[i], deck), "zone in"); for (std::size_t j = i + 1; j < 3; ++j) req(!rects_overlap(zs[i], zs[j]), "zone sep"); }
    req(z.bits.x + z.bits.w <= z.dpad.x + E && z.dpad.x + z.dpad.w <= z.pmod_rack.x + E, "order");
    const std::array<Rect, 4> rows{z.row_ld, z.row_ruler, z.row_sw, z.row_pin};
    const std::array<float, 4> rh = (h / s >= detail_deck::kTallRowsMinH) ? std::array<float, 4>{22, 16, 40, 16} : std::array<float, 4>{16, 14, 28, 14};
    req(z.row_gap >= 2 * s - E && z.row_gap <= 6 * s + E && z.pad_y >= 4 * s - E, "row gap/pad");
    for (std::size_t i = 0; i < 4; ++i) {
        req(rect_inside(rows[i], z.bits) && approx(rows[i].h, rh[i] * s, E) && approx(rows[i].x, z.bits.x, E) && approx(rows[i].w, z.bits.w, E), "row");
        if (i > 0) req(approx(rows[i].y - (rows[i - 1].y + rows[i - 1].h), z.row_gap, E), "row rhythm");
    }
    const float hmin = z.readout_decimal() ? 104.0f : (z.readout_visible() ? 72.0f : 40.0f);
    req(z.bit_col_w >= 20 * s - E && z.nibble_gap >= 6 * s - E && z.switch_w >= 14 * s - E && z.switch_w <= z.bit_col_w + E &&
            z.lamp_r >= 5 * s - E && z.lamp_r * 2 <= z.bit_col_w + E && (!z.legend_visible() || z.bit_legend_w >= hmin * s - E) &&
            (z.legend_visible() || !z.readout_visible()) && (z.bit_col_w >= 28 * s - E || z.rack == DeckRack::Overflow), "cols/legend");
    for (int i = 0; i < 8; ++i) {
        const Rect c = z.bit_column(i);
        req(rect_inside(c, z.bits) && c.x >= z.bits.x + z.bit_legend_w - E && (i == 0 || c.x >= z.bit_column(i - 1).x + z.bit_column(i - 1).w - E), "bitcol");
    }
    req(z.bit_column(4).x - (z.bit_column(3).x + z.bit_column(3).w) >= z.nibble_gap - E, "nibble gap");
    auto shrink = [](Rect r) { return Rect{r.x + E, r.y + E, r.w - 2 * E, r.h - 2 * E}; };
    const Rect ctr{z.dpad.x + z.dpad_lobe, z.dpad.y + z.dpad_lobe, z.dpad_lobe, z.dpad_lobe};
    req(z.dpad_lobe >= 28 * s - E && z.dpad_lobe <= 36 * s + E && approx(z.dpad.w, z.dpad_lobe * 3, E) &&
            approx(z.dpad.h, z.dpad_lobe * 3, E) && z.dpad_center_d >= 22 * s - E && rect_inside(z.dpad_key(0), ctr), "dpad");
    for (int d = 1; d <= 4; ++d) {
        req(rect_inside(z.dpad_key(d), z.dpad) && !rects_overlap(shrink(z.dpad_key(d)), ctr), "lobe");
        for (int o = 1; o < d; ++o) req(!rects_overlap(shrink(z.dpad_key(d)), z.dpad_key(o)), "lobe sep");
    }
    const Rect hc = z.dpad_hit(0), hu = z.dpad_hit(4), hd = z.dpad_hit(1), hl = z.dpad_hit(2), hr = z.dpad_hit(3);
    req(approx(hc.w, z.dpad_lobe, E) && rect_inside(z.dpad_key(0), hc) && approx(hu.y + hu.h, hc.y) &&
            approx(hc.y + hc.h, hd.y) && approx(hl.x + hl.w, hc.x) && approx(hc.x + hc.w, hr.x), "dpad seams");
    if (z.rack == DeckRack::Overflow) { req(z.pmod_rack.w >= 28 * s - E && approx(z.pmod_rack.h, z.dpad.h, E) && z.bay_header(0).w == 0, "overflow"); return; }
    req(z.pin_pitch >= 6 * s - E && z.pin_pitch <= (z.rack == DeckRack::Row ? 13.0f : 8.0f) * s + E, "pitch");
    for (int b = 0; b < 4; ++b) {
        const Rect bay = z.rack_bay(b), hdr = z.bay_header(b);
        req(rect_inside(bay, z.pmod_rack) && rect_inside(hdr, bay) && hdr.y >= bay.y + z.bay_pad + z.bay_label_h - E &&
                hdr.y + hdr.h + z.bay_pad <= bay.y + bay.h + E, "bay");
        for (int o = 0; o < b; ++o) req(!rects_overlap(bay, z.rack_bay(o)), "bay sep");
    }
}
void test_deck_layout() {
    for (float s : {1.0f, 1.5f, 2.0f})
        for (float w : {960.0f, 1120.0f, 1280.0f, 1440.0f, 1920.0f})
            for (float h : {128.0f, 144.0f}) {
                const auto z = compute_deck_zones(w * s, h * s, s);
                check_deck(z, w * s, h * s, s);
                req(z.readout_visible() && z.rack == DeckRack::Row && (z.readout_decimal() || w < 1000), "bench deck");
            }
    const auto z144 = compute_deck_zones(1440, 144, 1);
    req(approx(z144.row_gap, 6, 0.01f) && approx(z144.pad_y, 16, 0.01f) && approx(z144.pin_pitch, 13, 0.01f) && approx(z144.dpad_lobe, 36, 0.01f) && approx(z144.bit_col_w, 46, 0.01f), "full 144");
    DeckReadout prev = DeckReadout::HexDec;
    for (float w : {880.0f, 782.0f, 720.0f, 640.0f, 600.0f})
        for (float s : {1.0f, 2.0f}) {
            const auto z = compute_deck_zones(w * s, 128 * s, s); check_deck(z, w * s, 128 * s, s);
            req(static_cast<int>(z.readout) <= static_cast<int>(prev), "readout mono"); if (s == 2.0f) prev = z.readout;
        }
    req(compute_deck_zones(1120, 128, 1).readout == DeckReadout::HexDec && compute_deck_zones(782, 128, 1).readout == DeckReadout::Hex && compute_deck_zones(560, 128, 1).readout == DeckReadout::Hidden, "readout tiers");
    for (float h : {86.0f, 96.0f, 104.0f}) check_deck(compute_deck_zones(1280, h, 1), 1280, h, 1);
    req(!compute_deck_zones(200, 128, 1).valid && !compute_deck_zones(1440, 80, 1).valid && !compute_deck_zones(std::nanf(""), 144, 1).valid && compute_deck_zones(1440, 144, std::nanf("")).valid, "degenerate");
    for (auto [w, ro, ew, er] : std::initializer_list<std::tuple<float, bool, float, DeckRack>>{
             {960, false, 586.67f, DeckRack::Grid}, {1440, true, 576.0f, DeckRack::Grid}, {1280, true, 512.0f, DeckRack::Overflow}}) {
        WorkbenchLayoutState st{}; st.mode = WorkspaceMode::Video; st.right_open = ro;
        const auto wr = compute_workbench_rects(st, w, 900, 1);
        req(approx(wr.deck.w, ew, 0.5f), "video deck w");
        const auto z = compute_deck_zones(wr.deck.w, wr.deck.h, 1); check_deck(z, wr.deck.w, wr.deck.h, 1);
        req(z.rack == er, "rack");
    }
    int layouts = 0; bool saw_grid = false;
    for (float s : {1.0f, 1.25f, 4.0f / 3.0f, 1.5f, 2.0f})
        for (float w : {960.0f, 1024.0f, 1280.0f, 1366.0f, 1440.0f, 1600.0f, 1920.0f, 2560.0f})
            for (float h : {620.0f, 720.0f, 900.0f, 1080.0f})
                for (auto m : {WorkspaceMode::Bench, WorkspaceMode::Video})
                    for (bool ro : {false, true}) {
                        WorkbenchLayoutState st{}; st.mode = m; st.right_open = ro;
                        const auto wr = compute_workbench_rects(st, w, h, s);
                        if (wr.deck.w <= 0 || wr.deck.h / s < 84.0f) continue;
                        const auto z = compute_deck_zones(wr.deck.w, wr.deck.h, s); check_deck(z, wr.deck.w, wr.deck.h, s);
                        saw_grid |= (z.rack == DeckRack::Grid); ++layouts;
                    }
    req(layouts > 300 && saw_grid, "sweep");
    DeckRack pr = DeckRack::Row;
    for (float w = 900; w >= 316; w -= 4) {
        const auto z = compute_deck_zones(w, 128, 1); check_deck(z, w, 128, 1);
        req(static_cast<int>(z.rack) <= static_cast<int>(pr), "rack mono"); pr = z.rack;
    }
    req(compute_deck_zones(880, 128, 1).rack == DeckRack::Row && compute_deck_zones(640, 128, 1).rack == DeckRack::Grid &&
            compute_deck_zones(440, 128, 1).rack == DeckRack::Overflow && !compute_deck_zones(320, 128, 1).legend_visible(), "tier cuts");
    // Pin styles, port spans, truncation & readout formatting
    using vzlab::ipc::PmodPinVisual; namespace ip = vzlab::ipc;
    req(deck_pmod_pin_style({1, ip::PmodPinLevel::kHigh, 0, 0}, true).body == DeckPinBody::High &&
            deck_pmod_pin_style({1, ip::PmodPinLevel::kLow, 0, 200}, true).rim > 0.7f &&
            deck_pmod_pin_style({0, ip::PmodPinLevel::kZ, 0, 90}, true).body == DeckPinBody::Z &&
            deck_pmod_pin_style({1, ip::PmodPinLevel::kX, ip::PmodPinFault::kStuckX, 0}, true).fault &&
            deck_pmod_pin_style({1, ip::PmodPinLevel::kHigh, 0, 255}, false).body == DeckPinBody::Idle, "pin styles");
    auto bnd = [](const char* p, int bit, ArRange rg = ArRange::Unspecified) { ArPinBit b{}; b.port = p; b.port_bit = bit; b.range = rg; return b; };
    std::array<int, 8> t8{}; t8.fill(8); std::array<ArPinBit, 8> desc{}, asc{}, mix{}, zig{};
    for (int i = 0; i < 8; ++i) { desc[i] = bnd("sw", 7 - i, ArRange::Downto); asc[i] = bnd("sw", i, ArRange::To); }
    req(deck_port_spans(desc, t8)[0].text == "sw(7:0)" && deck_port_spans(asc, t8)[0].text == "sw(0:7)", "spans");
    std::array<int, 8> mt{}; mix[0] = bnd("count", 3); mix[1] = bnd("count", 2); mix[2] = bnd("count", 1); mix[4] = bnd("en", 0); mt[0] = mt[1] = mt[2] = 3; mt[4] = 1;
    const auto ms = deck_port_spans(mix, mt);
    req(ms.size() == 6u && ms[0].text == "count(3:1)" && !ms[1].bound && ms[2].text == "en", "mixed spans");
    zig[0] = bnd("q", 0); zig[1] = bnd("q", 1); zig[2] = bnd("q", 0); std::array<int, 8> zt{}; zt.fill(3);
    req(deck_port_spans(zig, zt)[0].text == "q(1:0)" && deck_port_spans(zig, zt)[1].text == "q(0)", "zig split");
    auto meas = [](const std::string& s) { return static_cast<float>(s.size()) * 7.0f; };
    const auto fit = fit_label_keep_suffix("really_long_port_name(7)", "(7)", 70.0f, meas);
    req(fit.ends_with("(7)") && meas(fit) <= 70.0f && fit_label_keep_suffix("sw(7:0)", "(7:0)", 200, meas) == "sw(7:0)" &&
            fit_label_keep_suffix("abcdefgh(7)", "(7)", 50, meas) != fit_label_keep_suffix("abcdefgh(6)", "(6)", 50, meas), "trunc");
    const auto a5 = format_deck_bus_readout(0xA5, 0, 0), xz = format_deck_bus_readout(0x05, 0x80, 0x02);
    req(std::string(a5.hex) == "0xA5" && std::string(a5.bin) == "1010 0101" && std::string(a5.dec) == "165" &&
            std::string(xz.hex) == "0xXZ" && std::string(xz.bin) == "X000 01Z1" && std::string(xz.dec) == "?", "readout fmt");
    std::cout << "PASS bench3d.deck-layout\n";
}

// --- 7. analyzer-lanes ---
void test_analyzer_lanes() {
    using L = std::vector<uint32_t>;
    const L base{0, 16, 18, 17}, spi{0, 16, 18, 17, 21, 22, 23}, i2c{0, 16, 18, 17, 10, 11}, all{0, 16, 18, 17, 21, 22, 23, 10, 11};
    req(select_default_analyzer_lanes(true, false, false, 0) == base && select_default_analyzer_lanes(true, false, false, 1) == base &&
            select_default_analyzer_lanes(true, true, false, 0) == spi && select_default_analyzer_lanes(true, false, true, 0) == i2c &&
            select_default_analyzer_lanes(true, true, true, 0) == all && select_default_analyzer_lanes(false, false, false, 0) == base &&
            select_default_analyzer_lanes(false, true, false, 0) == spi && select_default_analyzer_lanes(false, false, false, 2) == all &&
            select_default_analyzer_lanes(false, true, true, 3) == all, "lanes");
    for (bool d : {false, true}) for (bool o : {false, true}) for (bool a : {false, true}) for (uint32_t m : {0u, 1u}) {
        const auto l = select_default_analyzer_lanes(d, o, a, m);
        req(l.size() >= 4u && l[0] == 0 && l[1] == 16 && l[2] == 18 && l[3] == 17 && std::set<uint32_t>(l.begin(), l.end()).size() == l.size(), "unique");
    }
    std::cout << "PASS bench3d.analyzer-lanes\n";
}

// --- 8. top-bar-plan ---
void test_top_bar_plan() {
    auto t0 = [](const TopBarPlan& p) { return p.show_mark && p.show_tabs && p.show_run_pause && p.show_step && p.show_reset && p.show_clock && p.show_inspector && p.show_theme && p.show_overflow; };
    const TopBarMetrics m{};
    const auto p1440 = plan_top_bar(1440, 1, m);
    req(p1440.tier == TopBarTier::Full && p1440.show_theme && p1440.show_search && !p1440.search_field && p1440.show_design_name && !p1440.show_wordmark &&
            p1440.free_w >= 0.20f * p1440.effective_w &&
            approx(p1440.right_w, m.project + m.project_gap + m.status_short + m.status_gap + 4 * m.icon_btn + 3 * m.icon_gap + p1440.edge_pad, 0.01f), "1440");
    req(plan_top_bar(1920, 1, m).tier == TopBarTier::Wide && plan_top_bar(1920, 1, m).show_wordmark &&
            plan_top_bar(1280, 1, m).tier == TopBarTier::Medium && !plan_top_bar(1280, 1, m).show_design_name && plan_top_bar(1366, 1, m).show_cycles &&
            plan_top_bar(900, 1, m).tier == TopBarTier::Ultra && !plan_top_bar(900, 1, m).run_label &&
            plan_top_bar(3840, 2, m).tier == TopBarTier::Wide && plan_top_bar(2880, 2, m).tier == TopBarTier::Full &&
            plan_top_bar(1440, 1.5f, m).tier == TopBarTier::Compact && plan_top_bar(1400, 1.5f, m).tier == TopBarTier::Ultra, "tiers");
    auto overlap = [&](const TopBarPlan& p) {
        const float le = p.left_w, rs = std::max(p.effective_w - p.right_w, le + 2 * m.zone_gap + p.center_w);
        const float lo = le + m.zone_gap, hi = rs - m.zone_gap - p.center_w;
        const float cx = hi >= lo ? std::clamp((p.effective_w - p.center_w) * 0.5f, lo, hi) : lo;
        return cx < lo - 0.01f || cx + p.center_w > rs - m.zone_gap + 0.01f || rs + p.right_w > p.effective_w + 0.01f;
    };
    for (float s : {1.0f, 1.25f, 1.5f, 2.0f}) {
        TopBarTier pt = TopBarTier::Ultra; TopBarPlan prev{}; bool hp = false;
        for (float eff = 560; eff <= 2560; eff += 8) {
            const auto p = plan_top_bar(eff * s, s, m);
            req(t0(p) && p.tier >= pt && p.fits == (p.est_total_w <= p.effective_w + 0.01f), "mono/t0");
            if (eff >= top_bar_min_width(m)) req(p.fits && !overlap(p), "fits/no-overlap");
            if (hp && p.tier == prev.tier) req((p.show_design_name || !prev.show_design_name) && (p.show_cycles || !prev.show_cycles) && (p.show_search || !prev.show_search), "slots mono");
            pt = p.tier; prev = p; hp = true;
        }
    }
    const float mp = top_bar_min_width(m);
    req(mp > 480 && mp < 700 && plan_top_bar(mp, 1, m).fits && !plan_top_bar(mp - 8, 1, m).fits && !plan_top_bar(960, 3, m).fits, "min width");
    req(top_bar_status_text(SessionSource::Demo, "Paused", {}, false) == "Demo \xC2\xB7 Paused" &&
            top_bar_status_text(SessionSource::Pl, "Running", "zed_top", false) == "PL \xC2\xB7 Running" &&
            top_bar_status_text(SessionSource::Offline, "Offline", "zed_demo", true) == "Offline" &&
            top_bar_status_text(SessionSource::Demo, "Paused", "zed_demo", true) == "zed_demo \xC2\xB7 Demo \xC2\xB7 Paused" &&
            top_bar_status_text(SessionSource::Pl, "Running", "zed_top", true, false) == "zed_top \xC2\xB7 PL" && kTopBarHeightPt == 48.0f, "status text");
    std::cout << "PASS bench3d.top-bar-plan\n";
}

// --- 9. keymap-uniqueness ---
void test_keymap_uniqueness() {
    req(!keymap_has_duplicates(), "no dups");
    for (const auto& e : kStudioKeymap) {
        req(e.keycap && e.keycap[0] && e.label && e.label[0] && e.sdl_key != keycode::kF2 && ((e.group == nullptr) == (e.group_keycap == nullptr)), "entry");
        bool ok = false; for (const char* c : kStudioKeymapCategories) ok |= (std::string_view(c) == e.category);
        req(ok, "cat");
    }
    for (int a = 0; a <= static_cast<int>(ShortcutAction::ArPinLabels); ++a) req(shortcut_keycap(static_cast<ShortcutAction>(a))[0] != '\0', "bound");
    for (auto [k, mod, act] : std::initializer_list<std::tuple<int, uint8_t, ShortcutAction>>{
             {keycode::kSpace, ModNone, ShortcutAction::RunPause}, {keycode::kSpace, ModShift, ShortcutAction::FreezeAnalyzer},
             {keycode::kS, ModNone, ShortcutAction::Step}, {keycode::kR, ModCtrl, ShortcutAction::Reset},
             {keycode::kF1, ModNone, ShortcutAction::Help}, {keycode::kSlash, ModShift, ShortcutAction::Help},
             {keycode::kK, ModCtrl, ShortcutAction::CommandPalette}, {keycode::kHome, ModNone, ShortcutAction::FitBoard},
             {keycode::kO, ModNone, ShortcutAction::ToggleOrtho}, {keycode::kI, ModNone, ShortcutAction::ToggleInspector},
             {keycode::kA, ModNone, ShortcutAction::ArmTrigger}, {keycode::kF, ModNone, ShortcutAction::FitWaveform},
             {keycode::kP, ModNone, ShortcutAction::ArPinLabels}, {keycode::kF3, ModNone, ShortcutAction::TelemetryHud},
             {keycode::kF9, ModNone, ShortcutAction::RestartSession}, {keycode::k1, ModCtrl, ShortcutAction::WorkspaceBench},
             {keycode::k2, ModCtrl, ShortcutAction::WorkspaceScope}, {keycode::k3, ModCtrl, ShortcutAction::WorkspaceVideo},
             {keycode::k1, ModAlt, ShortcutAction::CameraHero}, {keycode::k5, ModAlt, ShortcutAction::CameraPorts},
             {keycode::kO, ModCtrl, ShortcutAction::OpenProject}, {keycode::kF5, ModNone, ShortcutAction::RebuildProject},
             {keycode::kEquals, ModCtrl, ShortcutAction::TextLarger}, {keycode::kEquals, ModCtrl | ModShift, ShortcutAction::TextLarger},
             {keycode::kKpPlus, ModCtrl, ShortcutAction::TextLarger}, {keycode::kMinus, ModCtrl, ShortcutAction::TextSmaller},
             {keycode::kKpMinus, ModCtrl, ShortcutAction::TextSmaller}, {keycode::k0, ModCtrl, ShortcutAction::TextReset}}) {
        const auto* e = find_shortcut(k, mod); req(e && e->action == act, "shortcut");
    }
    req(find_shortcut(keycode::kF2, ModNone) == nullptr && keycode::kP == 0x70, "F2/P");
    const std::array<int, 8> dk{keycode::k1, keycode::k2, keycode::k3, keycode::k4, keycode::k5, keycode::k6, keycode::k7, keycode::k8};
    for (std::size_t i = 0; i < 8; ++i) req(switch_bit_for_action(find_shortcut(dk[i], ModNone)->action) == static_cast<int>(7 - i), "digits");
    req(dpad_bit_for_key(keycode::kReturn) == 0 && dpad_bit_for_key(keycode::kDown) == 1 && dpad_bit_for_key(keycode::kLeft) == 2 &&
            dpad_bit_for_key(keycode::kRight) == 3 && dpad_bit_for_key(keycode::kUp) == 4 && dpad_bit_for_key(keycode::kS) == -1 &&
            normalize_key_mods(true, false, false) == ModCtrl && normalize_key_mods(false, true, true) == (ModShift | ModAlt), "dpad/mods");
    std::cout << "PASS bench3d.keymap-uniqueness\n";
}

// --- 10. board-framing ---
void test_board_framing() {
    Vec3 t{}; float y{}, p{}, d{}, f{};
    OrbitCamera::preset_params(CameraPreset::TopDown, t, y, p, d, f); req(approx(p, 90) && approx(f, 14), "TopDown");
    OrbitCamera::preset_params(CameraPreset::IsometricDesk, t, y, p, d, f); req(approx(t.z, 4) && approx(d, 474) && approx(p, 35) && approx(f, 27), "Hero");
    for (bool wc : {false, true}) {
        PmodCardsRenderState cards{}; if (wc) { cards.oled_port = 0; cards.ssd_port = 1; }
        for (auto [full, safe] : std::initializer_list<std::pair<Rect, Rect>>{
                 {{0, 0, 1440, 900}, {0, 48, 1440, 852}}, {{0, 0, 1440, 900}, {0, 48, 1440, 561}},
                 {{0, 0, 1440, 900}, {0, 48, 880, 852}}, {{0, 0, 1280, 720}, {0, 48, 1280, 672}}, {{0, 0, 1280, 720}, {0, 48, 782, 672}}})
            for (auto pre : {CameraPreset::IsometricDesk, CameraPreset::TopDown}) {
                BenchScene sc; sc.camera().apply_preset(pre, true);
                req(sc.frame_board_to_viewport(safe, full, cards, true), "solve");
                const SceneFrame fr = sc.step(SceneInput{}, full, 0.016f, true, safe);
                std::array<Vec3, kBoardFramingMaxPoints> pts{}; const std::size_t n = collect_board_framing_points(cards, pts);
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                for (std::size_t i = 0; i < n; ++i) { auto sp = project_to_screen(pts[i], fr.view_proj, full); x0 = std::min(x0, sp.x); y0 = std::min(y0, sp.y); x1 = std::max(x1, sp.x); y1 = std::max(y1, sp.y); }
                const float fill = std::max((x1 - x0) / safe.w, (y1 - y0) / safe.h);
                req(x0 >= safe.x - 1 && x1 <= safe.x + safe.w + 1 && y0 >= safe.y - 1 && y1 <= safe.y + safe.h + 1 && fill >= 0.82f && fill <= 0.90f, "bounds/fill");
            }
    }
    std::array<Vec3, kBoardFramingMaxPoints> pts{}; const std::size_t n = collect_board_framing_points(PmodCardsRenderState{}, pts);
    const Rect tall{0, 0, 400, 900};
    req(!OrbitCamera::solve_framing(pts.data(), n, 0, 90, 10, false, tall, tall, 0.06f, {}).ok, "unbounded fails");
    OrbitCamera cam{}; cam.fov_deg = 10; const float d0 = cam.distance_mm;
    req(!cam.frame_points(pts.data(), n, tall, tall, true) && approx(cam.distance_mm, d0) && !cam.transitioning, "unchanged on fail");
    const auto ok = OrbitCamera::solve_framing(pts.data(), n, 0, 90, 27, false, tall, tall, 0.06f, {});
    req(ok.ok && ok.distance_mm >= 40 && ok.distance_mm <= 1600, "bounded ok");
    std::cout << "PASS bench3d.board-framing\n";
}

// --- 11. scope-truth ---
void test_scope_truth() {
    namespace ipc = vzlab::ipc; using TK = ipc::TriggerKind;
    req(kStudioCyclePs == 10'000u && studio_cycles(0) == 0 && studio_cycles(9'999) == 0 && studio_cycles(10'000) == 1 && studio_cycles(1'234'567'890u) == 123'456u, "cycles");
    req(demo_clock_level(0) && demo_clock_level(4'999) && !demo_clock_level(5'000) && !demo_clock_level(9'999) && demo_clock_level(10'000) &&
            demo_clock_edges_between(0, 10'000) == 2 && demo_clock_edges_between(0, 1'000'000) == 200 &&
            demo_clock_edges_between(500, 500) == 0 && demo_clock_edges_between(9'000, 1'000) == 0, "demo clk");
    req(demo_clock_next_edge(TK::rising_edge, 0) == 10'000u && demo_clock_next_edge(TK::rising_edge, 7'000) == 10'000u &&
            demo_clock_next_edge(TK::falling_edge, 0) == 5'000u && demo_clock_next_edge(TK::falling_edge, 5'000) == 15'000u &&
            demo_clock_next_edge(TK::any_edge, 12'000) == 15'000u && demo_clock_next_edge(TK::value_eq, 2'000, 0) == 5'000u &&
            demo_clock_next_edge(TK::value_eq, 2'000, 1) == 2'001u && demo_clock_next_edge(TK::value_eq, 7'000, 1) == 10'000u &&
            demo_clock_next_edge(TK::value_eq, 7'000, 0) == 7'001u && !demo_clock_next_edge(TK::has_unknown_x, 0) &&
            !demo_clock_next_edge(TK::has_high_z, 0) && !demo_clock_next_edge(TK::none, 0), "next_edge");
    req(net_bus_mask(1) == 1 && net_bus_mask(8) == 0xFF && net_bus_mask(64) == ~0ULL &&
            trigger_needs_bit_selector(TK::rising_edge, 8) && !trigger_needs_bit_selector(TK::rising_edge, 1) &&
            !trigger_needs_bit_selector(TK::any_edge, 8) && trigger_mask_for(TK::rising_edge, 8, 3, 0) == 0x08u &&
            trigger_mask_for(TK::falling_edge, 8, 42, 0) == 0x80u && trigger_mask_for(TK::any_edge, 8, 3, 0) == 0xFFu &&
            trigger_mask_for(TK::has_unknown_x, 5, 0, 0) == 0x1Fu && trigger_mask_for(TK::value_eq, 8, 0, 0x0F) == 0x0Fu &&
            trigger_mask_for(TK::value_eq, 8, 0, 0x100) == 0xFFu && trigger_selected_bit(0x08u) == 3 && trigger_selected_bit(0) == 0, "masks");
    const ScopeLevel lo{0, 0, 0}, b3{8, 0, 0}, xb{0, 8, 0}, hi{1, 0, 0}, xx{1, 1, 0};
    req(scope_trigger_hit(TK::rising_edge, 8, 8, lo, true, b3) && !scope_trigger_hit(TK::rising_edge, 8, 8, lo, false, b3) &&
            !scope_trigger_hit(TK::rising_edge, 1, 1, lo, true, b3) && !scope_trigger_hit(TK::rising_edge, 8, 8, xb, true, b3) &&
            scope_trigger_hit(TK::falling_edge, 8, 8, b3, true, lo) && scope_trigger_hit(TK::any_edge, 0xFF, 0xFF, lo, true, b3) &&
            !scope_trigger_hit(TK::any_edge, 0xFF, 0xFF, b3, true, b3) && scope_trigger_hit(TK::value_eq, 0xFF, 8, lo, false, b3) &&
            !scope_trigger_hit(TK::value_eq, 0xFF, 8, lo, true, xb) && scope_trigger_hit(TK::has_unknown_x, 0xFF, 0xFF, lo, true, xb) &&
            !scope_trigger_hit(TK::none, 0xFF, 0xFF, lo, true, b3) && trigger_retained(500, 500) && !trigger_retained(499, 500), "trig hit");
    req(scope_qualifier_pass(false, 1, 1, false, lo) && scope_qualifier_pass(true, 1, 1, true, hi) &&
            !scope_qualifier_pass(true, 1, 1, true, lo) && !scope_qualifier_pass(true, 1, 1, false, hi) && !scope_qualifier_pass(true, 1, 1, true, xx), "qual");
    // Waveform unavailable columns + exact clip fraction
    std::vector<ipc::EventSlot> evs(2); evs[0].time_ps = 50'000; evs[0].net_id = 7; evs[0].value.bits = 1; evs[1].time_ps = 80'000; evs[1].net_id = 7;
    const auto fst = first_sample_ps(evs, 7);
    req(fst == 50'000u && !first_sample_ps(evs, 9).has_value(), "first_sample");
    const auto mask = waveform_unavailable_columns(fst, 0, 100'000, 10);
    for (std::size_t k = 0; k < 10; ++k) req((mask[k] != 0) == (k < 5), "unavail");
    const auto up = merge_unavailable_columns(mask);
    req(up.size() == vzlab::bench::build_waveform_pyramid(vzlab::bench::build_channel_waveform(evs, 7, 0, 0, 100'000, 10), 2)[1].columns.size() &&
            up[0] && up[1] && !up[2] && merge_unavailable_columns({1, 1, 1}).size() == 2u, "merge mask");
    req(approx(static_cast<float>(view_fraction_at(90'000, 0, 160'000)), 0.5625f, 1e-6f) &&
            view_fraction_at(0, 100, 200) == 0.0 && view_fraction_at(500, 100, 200) == 1.0, "view_fraction");
    // Incremental ring reads, lapping, rejected slot, Clear/skip
    auto sh = ipc::create_shared(ipc::generation(), 1); auto& r = sh.region();
    auto push = [&](ipc::Region& rg, uint64_t i, uint64_t base = 1'000u) {
        ipc::EventSlot e{}; e.time_ps = base + i * 10u; e.sequence = i; e.net_id = static_cast<uint32_t>(i % 27u); e.value.bits = i & 1u;
        ipc::append_analyzer_event(rg, e);
    };
    std::vector<ipc::EventSlot> out; ipc::AnalyzerReadCursor cur;
    for (uint64_t i = 0; i < 100; ++i) push(r, i);
    req(ipc::read_analyzer_events_since(r, cur, out) == 100u && ipc::read_analyzer_events_since(r, cur, out) == 0u, "inc read");
    for (uint64_t i = 100; i < 10'000; ++i) push(r, i);
    ipc::read_analyzer_events_since(r, cur, out);
    req(out.size() == ipc::analyzer_capacity && out.front().time_ps == 1'000u + (10'000u - ipc::analyzer_capacity) * 10u && out.back().time_ps == 1'000u + 9'999u * 10u, "wrap");
    ipc::AnalyzerReadCursor ahead = cur; ahead.next_ord += 50; std::vector<ipc::EventSlot> stale(3);
    ipc::read_analyzer_events_since(r, ahead, stale);
    req(ahead.next_ord == cur.next_ord && stale.size() == ipc::analyzer_capacity, "ahead reset");
    for (uint64_t i = 10'000; i < 10'000 + ipc::analyzer_capacity + 40; ++i) push(r, i);
    ipc::read_analyzer_events_since(r, cur, out);
    req(out.size() == ipc::analyzer_capacity && out.front().time_ps == 1'000u + (10'000u + 40u) * 10u, "lapped drop");
    auto sm = ipc::create_shared(ipc::generation(), 1); auto& sr = sm.region();
    for (uint64_t i = 0; i < 20; ++i) push(sr, i, 5'000);
    std::vector<ipc::EventSlot> hist; ipc::AnalyzerReadCursor sc; ipc::read_analyzer_events_since(sr, sc, hist);
    push(sr, 20, 5'000);
    __atomic_store_n(&sr.analyzer.events[20u % ipc::analyzer_capacity].write_seq, 2u * (20u + ipc::analyzer_capacity) + 1u, __ATOMIC_RELEASE);
    ipc::read_analyzer_events_since(sr, sc, hist);
    req(hist.empty() && sc.next_ord == 21u && !sc.has_last, "rejected slot");
    auto gn = ipc::create_shared(ipc::generation(), 1); auto& gr = gn.region();
    for (uint64_t i = 0; i < 5; ++i) push(gr, i, 1'000);
    std::vector<ipc::EventSlot> gh; ipc::AnalyzerReadCursor gc; ipc::read_analyzer_events_since(gr, gc, gh);
    ipc::clear_analyzer_events(gr);
    for (uint64_t i = 0; i < 7; ++i) push(gr, i, 900'000);
    ipc::read_analyzer_events_since(gr, gc, gh);
    req(gh.size() == 7u && gh.front().time_ps == 900'000u, "refill after clear");
    for (uint64_t i = 7; i < 10; ++i) push(gr, i, 900'000);
    ipc::skip_analyzer_history(gr, gc, gh);
    req(gh.empty() && ipc::read_analyzer_events_since(gr, gc, gh) == 0u, "skip history");
    ipc::clear_analyzer_events(gr);
    for (uint64_t i = 0; i < 12; ++i) push(gr, i, 5'000'000);
    ipc::read_analyzer_events_since(gr, gc, gh);
    req(gh.size() == 12u && gh.front().time_ps == 5'000'000u, "post-skip refill");
    std::cout << "PASS bench3d.scope-truth\n";
}

// --- 12. theme-contrast ---
void test_theme_contrast() {
    const auto blk = ColorRgba::from_hex_string("#000000"), wht = ColorRgba::from_hex_string("#FFFFFF");
    req(approx(relative_luminance(blk), 0, 1e-4f) && approx(relative_luminance(wht), 1, 1e-4f) && approx(contrast_ratio(blk, wht), 21, 0.05f) &&
            approx(composite_over({1, 1, 1, 0.5f}, blk).r, 0.5f, 1e-4f), "wcag math");
    for (ThemeId id : {ThemeId::ObsidianStudio, ThemeId::PrecisionLab}) {
        const auto& t = theme_tokens(id);
        const auto hb = composite_over(t.hover, t.chrome), pb = composite_over(t.pressed, t.chrome), sb = composite_over(t.selected, t.chrome);
        for (const auto& s : {t.chrome, t.raised, t.well, hb, sb}) req(contrast_ratio(t.text_primary, s) >= 7.0f, "7:1");
        for (const auto& s : {t.chrome, hb, pb, t.raised}) req(contrast_ratio(t.text_secondary, s) >= 4.5f, "sec 4.5:1");
        req(contrast_ratio(t.text_tertiary, t.chrome) >= 4.5f && contrast_ratio(t.run_text, t.run_fill) >= 4.5f && contrast_ratio(t.run_fill, t.chrome) >= 3.0f, "tert/run");
        for (const auto& s : {t.chrome, t.raised, t.canvas_center, t.canvas_edge}) req(contrast_ratio(t.focus, s) >= 3.0f, "focus");
        for (const auto& c : {t.live, t.signal, t.fault, t.warn}) req(contrast_ratio(c, t.chrome) >= 4.5f && contrast_ratio(c, t.raised) >= 3.0f, "semantic");
        req(contrast_ratio(t.text_on_live, t.accent_live) >= 4.5f && contrast_ratio(t.amber_tint_text, t.amber_tint) >= 4.5f &&
                contrast_ratio(t.text_muted, t.surface1) >= 4.5f && t.accent_live == t.live &&
                contrast_ratio(t.switch_actuator, t.switch_recess) >= 3.0f &&
                contrast_ratio(t.switch_actuator, composite_over(t.hover, t.switch_recess)) >= 3.0f &&
                contrast_ratio(t.switch_marker, t.switch_actuator) >= 3.0f && contrast_ratio(t.focus_ring, t.surface1) >= 3.0f &&
                relative_luminance(t.well) < relative_luminance(t.raised) && contrast_ratio(t.raised, t.chrome) >= 1.05f && t.hover.a > 0 && t.hover.a < t.pressed.a, "tokens");
    }
    const auto& obs = theme_tokens(ThemeId::ObsidianStudio);
    for (const auto& c : {obs.cyclorama_edge, obs.cyclorama_center}) req(c.r8() < 60 && c.g8() < 65 && c.b8() < 75, "dark cyclorama");
    req(lighting_rig_name(LightingRig::Studio) == "Studio" && lighting_rig_name(LightingRig::KeyShot) == "KeyShot" && lighting_rig_name(LightingRig::DarkLab) == "Low-Key", "rigs");
    std::cout << "PASS bench3d.theme-contrast\n";
}

// --- 13. display-metrics ---
void test_display_metrics() {
    constexpr float kC = kComfortScale;
    static_assert(kC >= 1.2f && derive_display_metrics(2, 2, 1, false).ui_scale == kC &&
                  derive_display_metrics(1.5f, 1, 1, false).ui_scale == 1.5f * kC &&
                  derive_display_metrics(2, 2, 1, true) == DisplayMetrics{1, 1, kC});
    auto n = [](float a, float b) { return std::abs(a - b) <= 1e-5f; };
    req(n(derive_display_metrics(1.5f, 1.5f, 1, false).ui_scale, kC) && n(derive_display_metrics(1, 1, 1.2f, false).ui_scale, 1.2f * kC) &&
            n(derive_display_metrics(1, 1, 5, false).ui_scale, 2 * kC) && n(derive_display_metrics(1, 1, 0.1f, false).ui_scale, 0.75f * kC) &&
            n(derive_display_metrics(2, 1, 2, false).ui_scale, 3) && n(derive_display_metrics(0.25f, 1, 1, false).ui_scale, 0.75f) &&
            n(derive_display_metrics(0, 0, 0, false).ui_scale, kC) && n(derive_display_metrics(-1, 2, -3, false).display_scale, 2) &&
            n(derive_display_metrics(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1, false).ui_scale, kC) &&
            n(derive_display_metrics(1, 1, 1.5f, true).ui_scale, 1.5f * kC) &&
            n(step_user_zoom(1, 1), 1.1f) && n(step_user_zoom(1.1f, -1), 1) && n(step_user_zoom(kMaxUserZoom, 1), kMaxUserZoom) &&
            n(step_user_zoom(kMinUserZoom, -1), kMinUserZoom) && n(step_user_zoom(kMinUserZoom, 1), 0.8f) &&
            n(step_user_zoom(0.95f, -1), 0.9f) && n(step_user_zoom(std::numeric_limits<float>::quiet_NaN(), 0), 1), "metrics");
    std::cout << "PASS bench3d.display-metrics\n";
}

// --- 14. studio-settings ---
void test_studio_settings() {
    StudioSettings s{}; s.text_zoom = 1.3f; s.theme = ThemeId::PrecisionLab; s.rig = LightingRig::DarkLab;
    s.note_project("/work/a.xpr"); s.note_project("/work/b dir/b.xpr.zip");
    req(parse_studio_settings(serialize_studio_settings(s)) == s && s.recent_projects.front() == "/work/b dir/b.xpr.zip", "rt");
    s.note_project("/work/a.xpr"); req(s.recent_projects.size() == 2u && s.recent_projects.front() == "/work/a.xpr", "dedupe");
    for (int i = 0; i < 20; ++i) s.note_project("/work/p" + std::to_string(i));
    s.note_project("evil\ntheme=light"); s.note_project("");
    req(s.recent_projects.size() == kMaxRecentProjects && s.recent_projects.front() == "/work/p19", "cap/sanitize");
    StudioSettings big{}, mix{};
    for (int i = 0; i < 6; ++i) big.note_project("/" + std::string(1500, 'x') + std::to_string(i));
    mix.note_project("/short"); mix.note_project("/" + std::string(kMaxRecentPathBytes - 1, 'y')); mix.note_project("/" + std::string(kMaxRecentPathBytes, 'z'));
    req(serialize_studio_settings(big).size() <= kMaxSettingsBytes && mix.recent_projects.size() == 2u &&
            parse_studio_settings(serialize_studio_settings(mix)).recent_projects.size() == 2u, "size bounds");
    const auto odd = parse_studio_settings("version=9\ntext=banana\ntheme=purple\nrig=7\nfuture=1\nrecent=\ntext=900\r\n");
    req(parse_studio_settings("") == StudioSettings{} && odd.text_zoom == kMaxUserZoom && odd.theme == ThemeId::ObsidianStudio && odd.rig == LightingRig::Studio && odd.recent_projects.empty(), "damaged");
    std::cout << "PASS bench3d.studio-settings\n";
}

// --- 15. project-launcher (+ regression: PID cleared on Ready -> no SIGTERM on dismiss) ---
void test_project_launcher() {
    using namespace vzlab::bench3d_app;
    ScopedTempDir tmp("vzlab_proj");
    const auto& root = tmp.path;
    std::string why;
    write_text(root / "viv" / "lab.xpr", "x\n"); write_text(root / "viv" / "lab.srcs" / "top.vhd", "x\n");
    auto src = classify_project(root / "viv", why);
    req(src && src->vivado && src->path == root / "viv" / "lab.xpr" && src->name == "lab" && classify_project(root / "viv" / "lab.xpr", why)->vivado, "vivado");
    write_text(root / "two" / "a.xpr", "x\n"); write_text(root / "two" / "b.xpr", "x\n");
    req(!classify_project(root / "two", why) && why.find("2 Vivado projects") != std::string::npos, "ambig");
    write_text(root / "rtl" / "counter.v", "x\n"); write_text(root / "rtl" / "pins.xdc", "x\n");
    req(classify_project(root / "rtl", why)->xdc == root / "rtl" / "pins.xdc" &&
            classify_project(root / "rtl" / "counter.v", why)->xdc.filename() == "pins.xdc" &&
            classify_project(root / "rtl" / "pins.xdc", why)->path == root / "rtl", "rtl+xdc");
    write_text(root / "rtl" / "other.xdc", "x\n"); write_text(root / "docs" / "notes.txt", "x\n");
    req(classify_project(root / "rtl", why)->xdc.empty() && !classify_project(root / "docs", why) &&
            !classify_project(root / "docs" / "notes.txt", why) && !classify_project(root / "missing", why) && !classify_project("", why), "neg classify");
    req(project_display_name("/x/tz_lib.xpr.zip") == "tz_lib" && project_display_name("/x/my.rtl/") == "my.rtl" && project_display_name("/x/top.SV") == "top" &&
            normalize_typed_path("  '/a b/c.v' \n") == fs::path("/a b/c.v") && normalize_typed_path("file:///a%20b/c.v") == fs::path("/a b/c.v"), "names");

    req(parse_launcher_output("Virtual ZedBoard Lab\nVZLAB_PROGRESS tool\n").step == 0 &&
            parse_launcher_output("VZLAB_PROGRESS verilator-ast\nVZLAB_PROGRESS verilator-cc\nVZLAB_PROGRESS cxx-").step == 2 &&
            parse_launcher_output("Custom RTL (pl) cached: top=x\nOwned session connected. ok\n").connected, "progress");
    const auto fail_o = parse_launcher_output("Launch failed: [stage: ghdl-analyze] a.vhd:3:1: bad\n  detail\nSession ended: x\n");
    req(fail_o.failed && fail_o.failure == "[stage: ghdl-analyze] a.vhd:3:1: bad\n  detail" &&
            explain_project_failure(fail_o.failure).headline == "The VHDL code has an error" &&
            explain_project_failure("[stage: tool] non-ccache C++20 compiler not found").hint.find("apt install g++") != std::string::npos, "explain");
    for (const char* f : {"", "[stage: tool] GHDL binary not found", "[stage: xdc-parse] p.xdc:4: bad", "[stage: cxx-link] x",
                          "[stage: vivado] Unsupported Xilinx/AMD IP or Block Design: clk_wiz", "GUI exited before first frame", "[stage: ", "other"}) {
        const auto p = explain_project_failure(f); req(!p.headline.empty() && !p.hint.empty() && !p.details.empty(), "explain all");
    }
    req(machine_launch_args({"--top", "t", "--gpu", "amd", "--xdc", "/p.xdc", "--software"}) == std::vector<std::string>{"--gpu", "amd", "--software"}, "machine args");

    const fs::path lab = root / "repo" / "scripts" / "lab.py", sigflag = root / "got_sigterm";
    write_text(lab,
        "import os,signal,sys,time\n"
        "mode=os.path.basename(sys.argv[sys.argv.index('--rtl')+1])\n"
        "assert os.environ['VZLAB_PROGRESS']=='1' and os.getsid(0)==os.getpid()\n"
        "print('VZLAB_PROGRESS verilator-cc',flush=True)\n"
        "if mode=='bad.v':print('Launch failed: [stage: verilator-ast] bad.v:1: oops');sys.exit(1)\n"
        "if mode=='good.v':\n"
        "  def h(s,f): open(r'" + sigflag.string() + "','w').write('term'); sys.exit(9)\n"
        "  signal.signal(signal.SIGTERM,h)\n"
        "  print('Owned session connected. ok',flush=True);time.sleep(0.25);sys.exit(0)\n"
        "time.sleep(20)\n");
    fs::create_directories(root / "repo" / "build" / "p");
    req(find_lab_script(root / "repo" / "build" / "p") == lab && find_lab_script(root / "docs") != lab, "find_lab");
    auto run = [&](ProjectLauncher& l, const char* fn) {
        write_text(root / "repo" / fn, "x\n");
        const auto s = classify_project(root / "repo" / fn, why);
        req(s && l.start(*s, lab, root / "repo" / "build" / "p", {}, 1u), "start");
        for (int i = 0; i < 500 && l.phase() == ProjectLauncher::Phase::Working; ++i) { (void)l.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    };
    {
        ProjectLauncher l;
        run(l, "bad.v");
        req(l.phase() == ProjectLauncher::Phase::Failed && l.problem().headline == "The design does not compile" && l.problem().details == "bad.v:1: oops", "bad.v");
        run(l, "good.v");
        req(l.phase() == ProjectLauncher::Phase::Ready && l.problem().headline.empty(), "good.v");
        // Regression: PID cleared on Ready, so dismiss() must NOT SIGTERM the handed-over session!
        l.dismiss();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        req(!fs::exists(sigflag), "dismiss() after Ready must not SIGTERM child process");
    }
    {
        ProjectLauncher l;
        write_text(root / "repo" / "slow.v", "x\n");
        const auto s = classify_project(root / "repo" / "slow.v", why);
        req(l.start(*s, lab, root, {}, 1u) && l.phase() == ProjectLauncher::Phase::Working, "slow");
        const auto t0 = Clock::now();
        l.dismiss();
        req(l.phase() == ProjectLauncher::Phase::Idle && Clock::now() - t0 < std::chrono::milliseconds(500) &&
                !l.start(*s, {}, root, {}, 1u) && l.phase() == ProjectLauncher::Phase::Failed, "dismiss/missing");
    }
    std::cout << "PASS bench3d.project-launcher\n";
}

// --- 16. board-visual-ipc (+ regression: unpack_sim_pacing_set > 10 GHz) ---
void test_board_visual_ipc() {
    using namespace vzlab::ipc;
    req(sizeof(OledVisualFrame) == 520u && sizeof(PmodPinVisual) == 4u && sizeof(PmodSsdVisualState) == 24u &&
            sizeof(PmodSsdCommand) == 16u && sizeof(BoardVisualState) == 1304u && sizeof(BoardVisualHeader) == 64u &&
            offsetof(BoardVisualState, oled) == 88u && offsetof(BoardVisualState, pmod_pins) == 1128u && offsetof(BoardVisualState, pmod_ssd) == 1280u &&
            int(kBoardLedLd0) == int(kEmissiveLd0) && int(kBoardLedPower) == int(kEmissivePower) && int(kBoardLedEthAct) == int(kEmissiveEthAct), "ABI");

    // Regression: unpack_sim_pacing_set rejects > 10 GHz (kMaxSimPacingHz) and 0 Hz in TargetHz mode.
    {
        SimPacingCommand cmd{}, dec{};
        cmd.mode = static_cast<uint8_t>(SimPacingMode::TargetHz);
        cmd.target_hz = kMaxSimPacingHz;
        req(unpack_sim_pacing_set(pack_sim_pacing_set(cmd), dec) && dec.target_hz == kMaxSimPacingHz, "10 GHz ok");
        cmd.target_hz = kMaxSimPacingHz + 1ULL;
        req(!unpack_sim_pacing_set(pack_sim_pacing_set(cmd), dec), ">10 GHz rejected");
        cmd.target_hz = 0ULL;
        req(!unpack_sim_pacing_set(pack_sim_pacing_set(cmd), dec), "0 Hz rejected");
    }

    VisualMapping vm; std::string err; constexpr uint32_t kGen = 0x12345678u;
    req(create_board_visual_shared(kGen, kBoardVisualRoleWorker, vm, err) && bool(vm) && vm.bytes == sizeof(BoardVisualRegion), "create vm");
    { VisualMapping m2; req(map_board_visual_fd(vm.fd, kGen, kBoardVisualRoleWorker, m2, err) && m2.fd != vm.fd, "dup fd"); }
    auto bad_map = [&](int fd, uint32_t g, uint32_t role) { VisualMapping b; std::string e; req(!map_board_visual_fd(fd, g, role, b, e) && !e.empty() && !bool(b), "rej map"); };
    bad_map(-1, kGen, kBoardVisualRoleWorker); bad_map(vm.fd, 0, kBoardVisualRoleWorker);
    bad_map(vm.fd, kGen + 1, kBoardVisualRoleWorker); bad_map(vm.fd, kGen, kBoardVisualRoleClient);
    const auto hdr0 = vm.region->header;
    vm.region->header.magic_value = 0; bad_map(vm.fd, kGen, kBoardVisualRoleWorker); vm.region->header = hdr0;
    vm.region->header.visual_version = 12; bad_map(vm.fd, kGen, kBoardVisualRoleWorker); vm.region->header = hdr0;
    vm.region->header.slot_count = 2; bad_map(vm.fd, kGen, kBoardVisualRoleWorker); vm.region->header = hdr0;
    vm.region->header.state_bytes = 1296; bad_map(vm.fd, kGen, kBoardVisualRoleWorker); vm.region->header = hdr0;
    for (auto [sz, seal] : std::initializer_list<std::pair<off_t, bool>>{{off_t(sizeof(BoardVisualRegion)), false}, {off_t(sizeof(BoardVisualRegion)) - 64, true}, {off_t(sizeof(BoardVisualRegion)) + 64, true}}) {
        Fd f(memfd_create("vzlab_t", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        req(bool(f) && ::ftruncate(f.value, sz) == 0 && (!seal || ::fcntl(f.value, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) == 0), "mfd");
        bad_map(f.value, kGen, kBoardVisualRoleWorker);
    }

    BoardVisualState st{}, rb{};
    req(!read_board_visual(*vm.region, st), "empty");
    st.generation = kGen; st.flags = kVisualFlagValid | kVisualFlagPwmActive | kVisualFlagPhyValid; st.sim_time_ps = 1000; st.sim_cycles = 10; st.led_duty_q16[0] = 32768; st.phy_link_up = 1; st.phy_speed_code = 2;
    req(publish_board_visual(*vm.region, st, false) && vm.region->published_epoch.load() == 1u, "pub 1");
    st.sim_time_ps = 500000; st.sim_cycles = 5000;
    req(!publish_board_visual(*vm.region, st, false) && publish_board_visual(*vm.region, st, true) && vm.region->published_epoch.load() == 2u, "idemp/force");
    st.led_duty_q16[3] = 65535; req(publish_board_visual(*vm.region, st, false), "led");
    st.phy_tx_frames = 42; req(publish_board_visual(*vm.region, st, false), "phy");
    st.oled[0].frame_seq = 1; st.oled[0].gddram[17] = 0xAA; req(publish_board_visual(*vm.region, st, false) && read_board_visual(*vm.region, rb) && rb.epoch == 5u && rb.phy_tx_frames == 42u, "rb");

    // Default-zero generation & premature slot guard
    VisualMapping zvm; req(create_board_visual_shared(kGen, kBoardVisualRoleWorker, zvm, err), "zvm");
    BoardVisualState zst{}; zst.flags = kVisualFlagValid; zst.led_duty_q16[1] = 16384;
    req(publish_board_visual(*zvm.region, zst, false) && !publish_board_visual(*zvm.region, zst, false) && read_board_visual(*zvm.region, rb) && rb.generation == kGen, "zero gen");
    rb.epoch = 2; rb.led_duty_q16[1] = 49151; uint64_t words[kBoardVisualStateWords]{}; std::memcpy(words, &rb, sizeof(rb));
    auto& sl0 = zvm.region->slots[0]; const uint64_t cs = sl0.seq.load();
    sl0.seq.store((cs + 1) | 1ULL, std::memory_order_release);
    for (std::size_t i = 0; i < kBoardVisualStateWords; ++i) sl0.words[i].store(words[i], std::memory_order_relaxed);
    sl0.seq.store(((cs + 1) | 1ULL) + 1, std::memory_order_release);
    req(!read_board_visual(*zvm.region, rb), "premature rej");
    zvm.region->published_epoch.store(2u, std::memory_order_release);
    req(read_board_visual(*zvm.region, rb) && rb.led_duty_q16[1] == 49151u, "premature ok");

    // SOCK_SEQPACKET attach handshake
    {
        int sp[2]{-1, -1}; req(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sp) == 0, "sp");
        Fd ss(sp[0]), cc(sp[1]); VisualMapping cvm;
        req(create_board_visual_shared(kGen, kBoardVisualRoleClient, cvm, err) && publish_board_visual(*cvm.region, st, true), "cvm");
        std::thread sthr([&] {
            pollfd p{ss.value, POLLIN, 0}; BoardVisualAttachRequest rq{}; std::string se;
            if (::poll(&p, 1, 2000) > 0 && ::recv(ss.value, &rq, sizeof(rq), 0) == sizeof(rq)) {
                BoardVisualAttachReply rp{kBoardVisualAttachMagic, kBoardVisualVersion, kGen, (rq.generation == kGen) ? 0u : 22u, 0u};
                send_board_visual_attach_reply(ss.value, rp, rp.status == 0 ? cvm.fd : -1, se);
            }
            if (::poll(&p, 1, 2000) > 0 && ::recv(ss.value, &rq, sizeof(rq), 0) == sizeof(rq)) {
                BoardVisualAttachReply rp{kBoardVisualAttachMagic, kBoardVisualVersion, kGen, 116u, 0u};
                send_board_visual_attach_reply(ss.value, rp, -1, se);
            }
        });
        JoinGuard jg{nullptr, sthr};
        VisualMapping att, rej; BoardVisualState as{};
        req(request_board_visual_shared(cc.value, kGen, att, 2000, err) && read_board_visual(*att.region, as) && as.phy_tx_frames == 42u, "att");
        req(!request_board_visual_shared(cc.value, kGen + 99, rej, 2000, err) && err.find("status 116") != std::string::npos, "stale");
        cc = Fd{};
    }

    // PwmDutyAccumulator (normal, huge 2^52, 2^62 wrap-safe 50%/40%, mid-window pulse)
    auto near16 = [](uint16_t a, uint16_t b) { return std::abs(int(a) - int(b)) <= 1; };
    for (uint64_t dt : {1000ULL, 1ULL << 52}) {
        PwmDutyAccumulator acc;
        acc.accumulate(dt, 0x1Eu); acc.accumulate(dt, 0x1Cu); acc.accumulate(dt, 0x18u); acc.accumulate(dt, 0x10u);
        const auto d = acc.compute_duty_q16();
        req(d[0] == 0 && near16(d[1], 16384) && near16(d[2], 32768) && near16(d[3], 49151) && d[4] == 65535, "pwm");
    }
    { PwmDutyAccumulator a; for (int i = 0; i < 4; ++i) a.accumulate(1ULL << 62, (i & 1) ? 0u : (1u << 5)); req(near16(a.compute_duty_q16()[5], 32768), "2^62 50%"); }
    { PwmDutyAccumulator a; for (int i = 0; i < 5; ++i) a.accumulate(1ULL << 62, (i == 0 || i == 2) ? (1u << 6) : 0u); req(near16(a.compute_duty_q16()[6], 26214), "2^62 40%"); }
    { PwmDutyAccumulator a; a.accumulate(2500, 0); a.accumulate(5000, 1); a.accumulate(2500, 0); req(near16(a.consume_window_q16(0)[0], 32768), "pulse"); }

    // render_worker_disp1_oled
    {
        OledVisualFrame ol{}; Disp1StatusInput in{}; in.state = 2; in.cycles = 12345; in.switches = 0xA5; in.leds = 0x5A; in.phy_link_up = 1; in.phy_speed_code = 2;
        in.led_duty_q16 = {0, 16384, 32768, 49151, 65535, 8192, 24576, 57344};
        req(render_worker_disp1_oled(ol, in) && ol.frame_seq == 1u && ol.display_on == 1u && !render_worker_disp1_oled(ol, in), "oled");
        const auto px0 = ol.gddram; in.switches = 0xFF;
        req(render_worker_disp1_oled(ol, in) && ol.frame_seq == 2u && ol.gddram != px0, "oled upd");
    }

    // Seqlock stress (1 writer + 2 readers)
    {
        VisualMapping svm; req(create_board_visual_shared(kGen, kBoardVisualRoleWorker, svm, err), "svm");
        std::atomic<bool> done{false}, fail{false}; std::atomic<uint64_t> reads{0};
        constexpr uint32_t kIt = 20000u;
        std::thread wr([&] {
            BoardVisualState ws{}; ws.generation = kGen; ws.flags = kVisualFlagValid;
            for (uint32_t i = 1; i <= kIt; ++i) {
                ws.sim_cycles = i; ws.sim_time_ps = i * 10000ULL; ws.phy_tx_frames = i * 3ULL + 7; ws.oled[0].frame_seq = i;
                for (uint32_t c = 0; c < kBoardLedCount; ++c) ws.led_duty_q16[c] = uint16_t((i & 0xFFFFu) ^ (c * 0x1111u));
                publish_board_visual(*svm.region, ws, true);
            }
            done.store(true, std::memory_order_release);
        });
        auto rfn = [&] {
            uint64_t le = 0, lr = 0; BoardVisualState rs{};
            while (!done.load(std::memory_order_acquire) || lr < 10) {
                if (read_board_visual(*svm.region, rs)) {
                    const uint32_t it = static_cast<uint32_t>(rs.sim_cycles);
                    if (rs.epoch < le || rs.generation != kGen || rs.sim_time_ps != it * 10000ULL || rs.phy_tx_frames != it * 3ULL + 7 || rs.oled[0].frame_seq != it) { fail = true; return; }
                    le = rs.epoch; ++lr;
                } else std::this_thread::yield();
            }
            reads += lr;
        };
        std::thread r1(rfn), r2(rfn); wr.join(); r1.join(); r2.join();
        req(!fail && reads >= 20u && read_board_visual(*svm.region, rb) && rb.epoch == kIt, "stress");
    }

    // VerifiedControlClient v11 fallback (pre-M2 drop & v12 reject)
    for (bool drop : {true, false}) {
        MockSupCfg mc{}; mc.expected_accepts = drop ? 2 : 1; mc.pre_m2_drop_first = drop; mc.attach_board_vis = false;
        const auto mr = run_mock_sup(mc);
        req(!mr.visual_attached && mr.status_handled && mr.accept_count == mc.expected_accepts, "v11 fallback");
    }

    // GemNonTapTxCounter & PmodPinActivityTracker & PmodVisualBridge open-drain X
    {
        auto run_ctr = [](std::initializer_list<std::pair<bool, bool>> seq, int skip = 0) {
            GemNonTapTxCounter c{}; int n = 0, i = 0;
            for (auto [tgo, comp] : seq) { bool r = c.sample(tgo, comp); if (i++ >= skip && r) ++n; }
            return n;
        };
        req(run_ctr({{1,0},{1,0},{0,1}}) == 1 && run_ctr({{0,1},{1,1},{1,0},{0,1}}, 1) == 1 &&
                run_ctr({{0,0},{0,1}}) == 1 && run_ctr({{0,1},{0,1},{0,1}}, 1) == 0, "gem tx ctr");
        PmodPinActivityTracker tr{}; std::array<PmodPinVisual, kPmodPinCount> pins{};
        for (auto& p : pins) p = {0, PmodPinLevel::kZ, 0, 0};
        pins[0] = {1, PmodPinLevel::kLow, 0, 0}; tr.update(pins, false); req(pins[0].activity_q8 == 0, "init act");
        pins[0].level = PmodPinLevel::kHigh; tr.update(pins, true); req(pins[0].activity_q8 == 255, "spike");
        tr.update(pins, false); req(pins[0].activity_q8 == 255, "freeze");
        pins[24].fault = PmodPinFault::kStuck1; tr.update(pins, false); req(pins[24].activity_q8 == 255, "fault spike");
        for (int i = 0; i < 12; ++i) tr.update(pins, true);
        req(pins[0].activity_q8 == 0 && pins[24].activity_q8 == 0, "decay");
        tr.update(pins, true, 1u << 3u); req(pins[3].activity_q8 == 255, "toggled_mask");

        using namespace vzlab;
        req(worker::open_drain_drive_from_logic(Logic::known(0, 1)) == Logic::known(0, 1) &&
                worker::open_drain_drive_from_logic(Logic::known(1, 1)) == Logic::released(1) &&
                worker::open_drain_drive_from_logic(Logic::released(1)) == Logic::released(1) &&
                worker::open_drain_drive_from_logic(Logic::unknown(1)) == Logic::unknown(1), "od logic");
        ActivityGuard ag(256); Capture cap(false);
        Net scl("scl", 10, 1, Pull::up, ag, cap), sda("sda", 11, 1, Pull::up, ag, cap);
        const auto d_scl = scl.bind(0x1001, DriveMode::push_pull, Logic::released(1)), d_sda = sda.bind(0x1001, DriveMode::push_pull, Logic::released(1));
        worker::PmodSourceWiring w{}; w.i2c_scl = &scl; w.i2c_sda = &sda;
        sim::PmodMux mux(ag, cap, worker::pmod_pulls_for_wiring(w));
        worker::PmodVisualBridge br("br", mux, w);
        const auto ext = mux.bind(sim::PmodHeader::JC, 2, 0x2002, DriveMode::open_drain, Logic::released(1));
        sc_core::sc_start(1, sc_core::SC_PS);
        auto v = br.sample_visual(); req(v[16].level == PmodPinLevel::kHigh && v[17].level == PmodPinLevel::kHigh, "JC pullup");
        scl.drive(d_scl, 0x1001, Logic::known(0, 1)); sda.drive(d_sda, 0x1001, Logic::unknown(1)); sc_core::sc_start(1, sc_core::SC_PS);
        v = br.sample_visual(); req(v[16].level == PmodPinLevel::kLow && v[17].level == PmodPinLevel::kX && v[17].direction == PmodPinDir::kConflict, "JC2 X");
        scl.drive(d_scl, 0x1001, Logic::unknown(1)); sda.drive(d_sda, 0x1001, Logic::known(1, 1)); sc_core::sc_start(1, sc_core::SC_PS);
        v = br.sample_visual(); req(v[16].level == PmodPinLevel::kX && v[17].level == PmodPinLevel::kHigh, "JC1 X");
        mux.drive(sim::PmodHeader::JC, 2, ext, 0x2002, Logic::known(0, 1)); sc_core::sc_start(1, sc_core::SC_PS);
        v = br.sample_visual(); req(v[17].level == PmodPinLevel::kLow && v[17].direction == PmodPinDir::kOpenDrain, "ext pull low");
    }
    std::cout << "PASS bench3d.board-visual-ipc\n";
}

// --- 17. ipc-v12-live-worker ---
void test_ipc_v12_live_worker(const std::string& ctl, const std::string& wrk) {
    using namespace vzlab::ipc;
    LiveWorkerFixture fx("vzlab_vis", ctl, wrk);
    BoardVisualState st0{}, st1{}, st2{}, st_pwm{}, st_ld0_clr{};
    fx.wait_visual([](const auto& s) { return s.epoch >= 1u; }, st0, "init");
    req((st0.flags & (kVisualFlagValid | kVisualFlagPwmActive | kVisualFlagOled0Valid)) ==
            (kVisualFlagValid | kVisualFlagPwmActive | kVisualFlagOled0Valid) &&
            st0.mode == 0u && st0.generation == fx.visual_gen && st0.led_duty_q16[kBoardLedPower] == 65535u &&
            st0.led_duty_q16[kBoardLedDone] == 65535u && st0.oled[0].frame_seq >= 1u && st0.oled[0].display_on == 1u &&
            std::any_of(st0.oled[0].gddram.begin(), st0.oled[0].gddram.end(), [](uint8_t b) { return b != 0; }), "init vis");

    req(fx.send_cmd(Op::inputs, 0xA5u).status == Status::ok, "inputs");
    const auto adv = fx.send_cmd(Op::advance, 4u); req(adv.status == Status::ok, "adv");
    Snapshot snap{}; fx.wait_snapshot(adv, snap, "adv");
    req((snap.signals[16].bits & 0xFFu) == 0xA5u, "sw 0xA5");
    fx.wait_visual([&](const auto& s) { return s.epoch > st0.epoch && s.sim_cycles >= snap.cycles && s.oled[0].frame_seq > st0.oled[0].frame_seq; }, st1, "st1");
    req(st1.led_duty_q16[kBoardLedPower] == 65535u && st1.led_duty_q16[kBoardLedDone] == 65535u &&
            st1.led_duty_q16[kBoardLedEthLink] == 0u && st1.led_duty_q16[kBoardLedEthAct] == 0u && st1.oled[0].gddram != st0.oled[0].gddram, "st1");
    const uint8_t leds = static_cast<uint8_t>(snap.signals[18].bits & 0xFFu);
    for (uint32_t b = 0; b < 8; ++b) req(st1.led_duty_q16[b] == (((leds >> b) & 1u) ? 65535u : 0u), "ld duty");
    req(fx.send_cmd(Op::status).status == Status::ok, "status"); ::poll(nullptr, 0, 30);
    req(read_board_visual(*fx.visual_mapping.region, st2) && st2.epoch == st1.epoch && st2.oled[0].frame_seq == st1.oled[0].frame_seq, "no churn");

    req(fx.send_cmd(Op::inputs, 0u, 2u).status == Status::ok, "pwm inp");
    const auto padv = fx.send_cmd(Op::advance, 4u); req(padv.status == Status::ok, "pwm adv");
    Snapshot psnap{}; fx.wait_snapshot(padv, psnap, "pwm snap");
    req((psnap.signals[18].bits & 3u) == 0u, "ld0/1 low");
    fx.wait_visual([&](const auto& s) { return s.sim_time_ps >= psnap.time_ps; }, st_pwm, "pwm vis");
    req(st_pwm.led_duty_q16[0] >= 32760u && st_pwm.led_duty_q16[0] <= 32776u &&
            st_pwm.led_duty_q16[1] >= 32760u && st_pwm.led_duty_q16[1] <= 32776u &&
            st_pwm.led_duty_q16[2] >= 56000u && st_pwm.led_duty_q16[2] <= 58500u &&
            st_pwm.led_duty_q16[3] >= 7500u && st_pwm.led_duty_q16[3] <= 9000u, "pwm duties");

    // Fault inject/clear preserves unaffected LED PWM duties
    req(fx.send_msg(pack_fault_inject({12u, FaultKind::stuck_1, 1u})).status == Status::ok, "irq flt");
    BoardVisualState s{}; req(read_board_visual(*fx.visual_mapping.region, s), "rb irq");
    for (uint32_t c = 0; c < 4; ++c) req(s.led_duty_q16[c] == st_pwm.led_duty_q16[c], "irq preserve");
    req(fx.send_msg(pack_fault_inject({18u, FaultKind::stuck_1, 0x80u})).status == Status::ok, "ld7 flt");
    fx.wait_visual([](const auto& v) { return v.led_fault_mask == 0x80u && v.led_duty_q16[7] == 65535u; }, s, "ld7");
    for (uint32_t c = 0; c < 4; ++c) req(s.led_duty_q16[c] == st_pwm.led_duty_q16[c], "ld7 preserve");
    req(fx.send_msg(pack_fault_clear(18u)).status == Status::ok && fx.send_msg(pack_fault_clear(12u)).status == Status::ok, "clr");
    fx.wait_visual([](const auto& v) { return v.led_fault_mask == 0u && v.led_duty_q16[7] == 0u; }, s, "ld7 clr");
    for (uint32_t c = 0; c < 4; ++c) req(s.led_duty_q16[c] == st_pwm.led_duty_q16[c], "clr preserve");
    req(fx.send_msg(pack_fault_inject({18u, FaultKind::stuck_0, 1u})).status == Status::ok, "ld0 flt");
    fx.wait_visual([](const auto& v) { return v.led_fault_mask == 1u && v.led_duty_q16[0] == 0u; }, s, "ld0");
    for (uint32_t c = 1; c < 4; ++c) req(s.led_duty_q16[c] == st_pwm.led_duty_q16[c], "ld0 preserve");
    req(fx.send_msg(pack_fault_clear(18u)).status == Status::ok, "ld0 clr");
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.led_fault_mask == 0u; }, st_ld0_clr, "ld0 clr vis");
    req(st_ld0_clr.led_duty_q16[0] == 0u, "ld0 stays 0");
    const auto sw_rep = fx.send_cmd(Op::inputs, 1u, 2u); req(sw_rep.status == Status::ok, "post-flt inp");
    fx.wait_visual([&](const auto& v) { return v.epoch > st_ld0_clr.epoch && v.sim_time_ps >= sw_rep.time_ps; }, s, "post-flt vis");
    req(s.led_duty_q16[0] == 0u && s.led_duty_q16[1] == 0u, "ld1 refreshed to 0");
    fx.shutdown_cleanly();
    std::cout << "PASS bench3d.ipc-v12-live-worker\n";
}

// --- 18. pmod-mux-live-worker ---
void test_pmod_mux_live_worker(const std::string& ctl, const std::string& wrk) {
    using namespace vzlab::ipc;
    LiveWorkerFixture fx("vzlab_pmod", ctl, wrk);
    BoardVisualState st0{}, st1{}, sf{}, sc27{}, sca{}, si{};
    fx.wait_visual([](const auto& s) { return s.epoch >= 1u; }, st0, "init");
    req((st0.flags & (kVisualFlagValid | kVisualFlagPmodValid)) == (kVisualFlagValid | kVisualFlagPmodValid), "pmod flag");
    req(fx.send_cmd(Op::inputs, 0xA5u).status == Status::ok, "inp");
    const auto adv = fx.send_cmd(Op::advance, 4u); req(adv.status == Status::ok, "adv");
    Snapshot snap{}; fx.wait_snapshot(adv, snap, "adv");
    req((snap.signals[18].bits & 0xFFu) == 0xA5u, "leds 0xA5");
    fx.wait_visual([&](const auto& s) { return s.epoch > st0.epoch && s.sim_time_ps >= snap.time_ps; }, st1, "st1");
    for (std::size_t b = 0; b < 8; ++b)
        req(st1.pmod_pins[b].level == (((0xA5u >> b) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow) &&
                st1.pmod_pins[b].direction == PmodPinDir::kOutput && st1.pmod_pins[b].fault == PmodPinFault::kNone, "JA");
    for (std::size_t i = 24; i < 32; ++i)
        req(st1.pmod_pins[i].level == PmodPinLevel::kZ && st1.pmod_pins[i].direction == PmodPinDir::kHiZ && st1.pmod_pins[i].fault == PmodPinFault::kNone, "JD");

    req(fx.send_msg(pack_analyzer_control(AnalyzerSubop::clear)).status == Status::ok, "clr");
    TriggerConfig cfg{}; cfg.kind = TriggerKind::any_edge; cfg.net_id = 27; cfg.mask = 1; cfg.post_trigger_limit = 64; cfg.channel_mask = (1ULL << 27) | (1ULL << 51);
    req(fx.send_msg(pack_analyzer_configure(cfg)).status == Status::ok &&
            fx.send_msg(pack_fault_inject({27u, FaultKind::stuck_0, 1u})).status == Status::ok &&
            fx.send_msg(pack_fault_inject({51u, FaultKind::stuck_1, 1u})).status == Status::ok, "cfg/flt");
    const auto adv2 = fx.send_cmd(Op::advance, 2u); req(adv2.status == Status::ok, "adv2");
    fx.wait_visual([&](const auto& s) { return s.sim_time_ps >= adv2.time_ps && s.pmod_pins[0].fault == PmodPinFault::kStuck0 && s.pmod_pins[24].fault == PmodPinFault::kStuck1; }, sf, "flt");
    req(sf.pmod_pins[0].level == PmodPinLevel::kLow && sf.pmod_pins[24].level == PmodPinLevel::kHigh && sf.pmod_pins[0].activity_q8 > 0 && sf.pmod_pins[24].activity_q8 > 0, "flt pins");
    bool s27 = false, s51 = false;
    for (const auto dl = Clock::now() + std::chrono::milliseconds(2000); Clock::now() < dl && (!s27 || !s51); ::poll(nullptr, 0, 10)) {
        std::vector<EventSlot> evs; (void)read_analyzer_events(fx.shared.region(), evs, 256u);
        for (const auto& e : evs) {
            if (e.net_id == 27u && e.value.bits == 0 && !e.value.x && !e.value.z) s27 = true;
            if (e.net_id == 51u && e.value.bits == 1 && !e.value.x && !e.value.z) s51 = true;
        }
    }
    req(s27 && s51, "analyzer 27/51");
    req(fx.send_msg(pack_fault_clear(27u)).status == Status::ok, "clr 27");
    fx.wait_visual([&](const auto& s) { return s.epoch > sf.epoch && s.pmod_pins[0].fault == PmodPinFault::kNone && s.pmod_pins[0].level == PmodPinLevel::kHigh; }, sc27, "clr27");
    req(sc27.pmod_pins[24].fault == PmodPinFault::kStuck1, "JD1 stays faulted");
    req(fx.send_msg(pack_fault_clear(0xFFFFFFFFu)).status == Status::ok, "clr all");
    fx.wait_visual([&](const auto& s) { return s.epoch > sc27.epoch && s.pmod_pins[24].fault == PmodPinFault::kNone && s.pmod_pins[24].level == PmodPinLevel::kZ; }, sca, "clrall");
    req(sca.pmod_pins[24].direction == PmodPinDir::kHiZ && sca.pmod_pins[24].activity_q8 > 0, "JD1 cleared");
    bool decayed = false;
    for (int step = 0; step < 12 && !decayed; ++step) {
        const auto ia = fx.send_cmd(Op::advance, 1u, 0, 1000); req(ia.status == Status::ok, "idle adv");
        fx.wait_visual([&](const auto& s) { return s.sim_time_ps >= ia.time_ps; }, si, "idle", 1000);
        decayed = std::all_of(si.pmod_pins.begin(), si.pmod_pins.end(), [](const auto& p) { return p.activity_q8 == 0; });
    }
    req(decayed, "decayed");
    for (int i = 0; i < 3; ++i) {
        req(fx.send_cmd(Op::status, 0, 0, 1000).status == Status::ok, "idle st"); ::poll(nullptr, 0, 20);
        BoardVisualState sp{}; req(read_board_visual(*fx.visual_mapping.region, sp) && sp.epoch == si.epoch, "no idle churn");
    }
    fx.shutdown_cleanly();
    std::cout << "PASS bench3d.pmod-mux-live-worker\n";
}

// --- 19. probe-mask-sync ---
void test_probe_mask_sync() {
    using A = ProbeMaskSyncAction; constexpr uint64_t kReq = (1ULL << 40) | (1ULL << 41), kNar = 1ULL << 3;
    auto dec = [](uint64_t r, uint64_t seq, uint64_t act, bool pend = false, bool await = false, bool arm = false) {
        ProbeMaskSyncInput in{}; in.required_mask = r; in.status_seq = seq; in.active_mask = act; in.command_pending = pend; in.awaiting_status_poll = await; in.capturing_or_armed = arm;
        return decide_probe_mask_sync(in);
    };
    req(dec(kReq, 0, 0) == A::keep_pending && dec(kReq, 7, kReq, true) == A::keep_pending &&
            dec(kReq, 5, kReq | kNar, false, true) == A::keep_pending && dec(kReq, 5, kNar, false, true) == A::keep_pending &&
            dec(kReq, 6, kReq | kNar) == A::clear && dec(kReq, 6, kReq | kNar, false, false, true) == A::clear &&
            dec(0, 6, 0) == A::clear && dec(kReq, 6, kNar) == A::send && dec(kReq, 6, kNar, false, false, true) == A::keep_pending, "base");
    vzlab::ipc::TriggerConfig act{}; act.kind = vzlab::ipc::TriggerKind::rising_edge; act.net_id = 9; act.mask = 5; act.expected = 4; act.post_trigger_limit = 1234; act.channel_mask = kNar;
    const auto w = widen_probe_config(act, kReq);
    req(w.channel_mask == (kNar | kReq) && w.kind == act.kind && w.net_id == 9 && w.post_trigger_limit == 1234, "widen");
    struct Sim {
        AnalyzerStatusFence f{}; uint64_t seq{}, mask{}; bool q{false}, arm{false};
        A d() const { ProbeMaskSyncInput i{kReq, seq, mask, q, f.awaiting_poll, arm}; return decide_probe_mask_sync(i); }
        void poll(uint64_t s, uint64_t m) { seq = s; mask = m; f.on_status_polled(); }
        void ack() { f.on_command_acked(); q = false; }
    };
    { Sim s{{}, 5, kNar}; req(s.d() == A::send, "a0"); s.q = true; s.poll(6, kNar); req(s.d() == A::keep_pending, "a1"); s.ack(); req(s.f.awaiting_poll && s.d() == A::keep_pending, "a2"); s.mask = kNar | kReq; req(s.d() == A::keep_pending, "a3"); s.poll(7, kNar | kReq); req(!s.f.awaiting_poll && s.d() == A::clear, "b"); }
    { Sim s{{}, 5, kNar, true}; s.poll(6, kNar); s.ack(); s.poll(7, kNar); req(s.d() == A::send, "c"); s.arm = true; req(s.d() == A::keep_pending, "c2"); }
    { Sim s{{}, 5, kNar, true}; s.poll(6, kNar | kReq); s.ack(); req(s.d() == A::keep_pending, "d1"); s.f.on_status_polled(); req(s.d() == A::clear, "d2"); }
    { Sim s{{}, 8, kNar | kReq}; req(s.d() == A::clear, "e0"); s.q = true; s.ack(); req(s.d() == A::keep_pending, "e1"); s.f.reset(); req(!s.f.awaiting_poll, "e2"); }
    std::cout << "probe-mask-sync: OK\n";
}

// --- 20. onboarding-state ---
void test_onboarding_state() {
    using namespace vzlab::bench3d_app;
    ScopedTempDir tmp("vzlab_onb"); EnvGuard eg{"HOME", "XDG_STATE_HOME"};
    ::setenv("XDG_STATE_HOME", (tmp.path / "xdg").c_str(), 1); ::setenv("HOME", (tmp.path / "home").c_str(), 1);
    req(onboarding_state_path() == tmp.path / "xdg" / "vzlab" / "onboarding.state", "xdg wins");
    ::setenv("XDG_STATE_HOME", "rel", 1); req(onboarding_state_path() == tmp.path / "home" / ".local" / "state" / "vzlab" / "onboarding.state", "rel xdg");
    ::unsetenv("XDG_STATE_HOME"); req(onboarding_state_path() == tmp.path / "home" / ".local" / "state" / "vzlab" / "onboarding.state", "home fallback");
    ::setenv("HOME", "rel", 1); req(onboarding_state_path().empty(), "no abs");

    const fs::path dir = tmp.path / "xdg" / "vzlab", stp = dir / "onboarding.state";
    req(write_private_state_file(stp, "version=1\ndismissed=0\nsteps=1\n"), "write");
    struct stat st{}; req(::lstat(dir.c_str(), &st) == 0 && (st.st_mode & 0777u) == 0700u && ::lstat(stp.c_str(), &st) == 0 && (st.st_mode & 0777u) == 0600u, "perms");
    req(read_private_state_file(stp) == "version=1\ndismissed=0\nsteps=1\n" && write_private_state_file(stp, "version=1\ndismissed=1\nsteps=7\n") &&
            read_private_state_file(stp) == "version=1\ndismissed=1\nsteps=7\n" && std::distance(fs::directory_iterator(dir), fs::directory_iterator{}) == 1, "overwrite/clean");
    const fs::path vic = tmp.path / "vic.txt", lnk = dir / "link.state", fifo = dir / "fifo.state", big = dir / "big.state";
    write_text(vic, "keep"); req(::symlink(vic.c_str(), lnk.c_str()) == 0 && !read_private_state_file(lnk) && write_private_state_file(lnk, "x"), "symlink");
    req(read_bytes(vic) == std::vector<uint8_t>{'k', 'e', 'e', 'p'}, "victim untouched");
    req(::mkfifo(fifo.c_str(), 0600) == 0 && !read_private_state_file(fifo), "fifo");
    write_text(big, std::string(5000, 'x'));
    req(!read_private_state_file(big) && !write_private_state_file(stp, std::string(5000, 'x')) && !read_private_state_file("rel") && !write_private_state_file("rel", "x"), "limits");

    OnboardingState s{}, c{};
    req(!s.viewport_hint_dismissed() && s.note_orbit() && !s.note_orbit() && !s.viewport_hint_dismissed() && s.note_part_click() && !s.note_part_click() && s.viewport_hint_dismissed(), "hint");
    c.note_part_click(); req(!c.viewport_hint_dismissed(), "click alone");
    s.quick_start_dismissed = true; s.quick_start_done = {true, false, true};
    const std::string body = serialize_onboarding_state(s);
    const auto back = parse_onboarding_state(body);
    req(body.starts_with("version=1\n") && back.orbited && back.part_clicked && back.quick_start_done == s.quick_start_done &&
            write_private_state_file(stp, body) && parse_onboarding_state(*read_private_state_file(stp)).viewport_hint_dismissed(), "persist");
    const auto leg = parse_onboarding_state("version=1\r\ndismissed=1\r\nsteps=7\r\nfuture=9\r\n");
    req(leg.quick_start_dismissed && leg.quick_start_done == std::array<bool, 3>{true, true, true} && !leg.orbited &&
            parse_onboarding_state("orbited=1\n").orbited && !parse_onboarding_state("").viewport_hint_dismissed(), "legacy");
    std::cout << "PASS bench3d.onboarding-state\n";
}

// --- 21. png-writer ---
void test_png_writer() {
    auto be32 = [](const std::vector<uint8_t>& b, std::size_t o) { return (uint32_t(b[o]) << 24) | (uint32_t(b[o + 1]) << 16) | (uint32_t(b[o + 2]) << 8) | b[o + 3]; };
    auto le16 = [](const std::vector<uint8_t>& b, std::size_t o) { return uint16_t(b[o] | (uint16_t(b[o + 1]) << 8)); };
    auto crc32 = [](const uint8_t* p, std::size_t n) {
        uint32_t c = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < n; ++i) { c ^= p[i]; for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1); }
        return c ^ 0xFFFFFFFFu;
    };
    auto adler = [](const std::vector<uint8_t>& d) {
        uint32_t s1 = 1, s2 = 0; for (uint8_t v : d) { s1 = (s1 + v) % 65521u; s2 = (s2 + s1) % 65521u; } return (s2 << 16) | s1;
    };
    auto verify = [&](const std::vector<uint8_t>& png, uint32_t ew, uint32_t eh, std::vector<uint8_t>& raw, std::size_t& blocks) {
        static constexpr uint8_t kSig[8]{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
        req(png.size() >= 57 && std::memcmp(png.data(), kSig, 8) == 0, "sig");
        std::size_t pos = 8, ci = 0; bool ihdr = false, idat = false, closed = false, iend = false; std::vector<uint8_t> z;
        while (pos < png.size()) {
            req(!iend && pos + 12 <= png.size(), "chunk hdr");
            const uint32_t len = be32(png, pos); req(pos + 12 + len <= png.size(), "chunk len");
            const std::string_view ty(reinterpret_cast<const char*>(png.data() + pos + 4), 4);
            req(be32(png, pos + 8 + len) == crc32(png.data() + pos + 4, 4 + len), "crc");
            if (ty == "IHDR") {
                req(ci == 0 && !ihdr && len == 13 && be32(png, pos + 8) == ew && be32(png, pos + 12) == eh &&
                        png[pos + 16] == 8 && png[pos + 17] == 6 && !png[pos + 18] && !png[pos + 19] && !png[pos + 20], "IHDR");
                ihdr = true;
            } else {
                req(ihdr, "IHDR first");
                if (ty == "IDAT") { req(!closed, "IDAT consec"); idat = true; z.insert(z.end(), png.begin() + pos + 8, png.begin() + pos + 8 + len); }
                else { if (idat) closed = true; if (ty == "IEND") { req(len == 0, "IEND"); iend = true; } }
            }
            pos += 12 + len; ++ci; if (iend) req(pos == png.size(), "trailing");
        }
        req(ihdr && idat && iend && z.size() >= 6 && (z[0] & 0xF) == 8 && ((uint32_t(z[0]) * 256 + z[1]) % 31) == 0, "zlib");
        raw.clear(); blocks = 0; std::size_t zp = 2, ze = z.size() - 4; bool fin = false;
        while (!fin) {
            req(zp + 5 <= ze, "blk hdr"); const uint8_t h = z[zp++]; fin = (h & 1) != 0; req((h & 6) == 0, "stored");
            const uint16_t bl = le16(z, zp), bn = le16(z, zp + 2); zp += 4;
            req(uint16_t(bl ^ bn) == 0xFFFFu && zp + bl <= ze, "blen");
            raw.insert(raw.end(), z.begin() + zp, z.begin() + zp + bl); zp += bl; ++blocks;
        }
        req(zp == ze && be32(z, ze) == adler(raw) && raw.size() == std::size_t{eh} * (1 + std::size_t{ew} * 4), "adler/size");
    };

    std::vector<uint8_t> px(4 * 3 * 4), big(200 * 100 * 4), pn, pf, bp, raw; std::size_t blks = 0;
    for (std::size_t i = 0; i < px.size(); ++i) px[i] = uint8_t(i * 19 + 7);
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = uint8_t(i * 37 + 13);
    req(encode_png_rgba(4, 3, px.data(), pn, false), "enc"); verify(pn, 4, 3, raw, blks); req(blks == 1, "1 blk");
    for (uint32_t y = 0; y < 3; ++y) req(raw[y * 17] == 0 && std::memcmp(&raw[y * 17 + 1], &px[y * 16], 16) == 0, "rows");
    req(encode_png_rgba(4, 3, px.data(), pf, true), "flip"); verify(pf, 4, 3, raw, blks);
    for (uint32_t y = 0; y < 3; ++y) req(std::memcmp(&raw[y * 17 + 1], &px[(2 - y) * 16], 16) == 0, "flip rows");
    req(encode_png_rgba(200, 100, big.data(), bp, false), "big"); verify(bp, 200, 100, raw, blks); req(blks == 2, "2 blks");

    ScopedTempDir tmp("vzlab_png"); std::string err;
    const auto p = tmp.path / "nested" / "c.png", nr = tmp.path / "nested" / "nr.png", ud = tmp.path / "uniq";
    req(write_png_rgba(p, 200, 100, big.data(), err, false) && read_bytes(p) == bp, "write");
    struct stat st{}; req(::lstat(p.c_str(), &st) == 0 && (st.st_mode & 0777u) == 0600u, "0600");
    bool ex = true; req(write_png_rgba(nr, 200, 100, big.data(), err, false, true, &ex) && !ex, "nr fresh");
    req(!write_png_rgba(nr, 4, 3, px.data(), err, false, true, &ex) && ex && read_bytes(nr) == bp, "nr collide");
    req(write_png_rgba(nr, 4, 3, px.data(), err, false, false, &ex) && !ex && read_bytes(nr) == pn, "overwrite");
    fs::path p0, p1, p2, p3;
    req(write_png_rgba_unique(ud, "shot", 200, 100, big.data(), p0, err, false, 10) && p0 == ud / "shot.png" && read_bytes(p0) == bp &&
            write_png_rgba_unique(ud, "shot", 4, 3, px.data(), p1, err, false, 10) && p1 == ud / "shot_1.png" && read_bytes(p1) == pn &&
            write_png_rgba_unique(ud, "shot", 4, 3, px.data(), p2, err, true, 10) && p2 == ud / "shot_2.png" && read_bytes(p2) == pf &&
            !write_png_rgba_unique(ud, "shot", 4, 3, px.data(), p3, err, false, 3) && p3.empty() &&
            !write_png_rgba_unique(ud, "../esc", 4, 3, px.data(), p3, err, false, 3), "unique");
    // Negative chunk ordering (swapped IHDR/IDAT, trailing after IEND, split IDAT)
    auto mk_chk = [&](const char tag[4], const std::vector<uint8_t>& b) {
        std::vector<uint8_t> c; auto ab = [&](uint32_t v) { for (int s = 24; s >= 0; s -= 8) c.push_back(uint8_t(v >> s)); };
        ab(uint32_t(b.size())); c.insert(c.end(), tag, tag + 4); c.insert(c.end(), b.begin(), b.end()); ab(crc32(c.data() + 4, 4 + b.size())); return c;
    };
    const std::size_t io = 8, is = 12 + be32(pn, io), doff = io + is, ds = 12 + be32(pn, doff), eo = doff + ds;
    auto exp_rej = [&](const std::vector<uint8_t>& bad) { bool th = false; try { verify(bad, 4, 3, raw, blks); } catch (...) { th = true; } req(th, "bad png"); };
    { std::vector<uint8_t> sw(pn.begin(), pn.begin() + 8); sw.insert(sw.end(), pn.begin() + doff, pn.begin() + eo); sw.insert(sw.end(), pn.begin() + io, pn.begin() + doff); sw.insert(sw.end(), pn.begin() + eo, pn.end()); exp_rej(sw); }
    const auto txt = mk_chk("tEXt", {'k', 0, 'v'});
    { auto tr = pn; tr.insert(tr.end(), txt.begin(), txt.end()); exp_rej(tr); }
    { const std::size_t dl = be32(pn, doff), mid = dl / 2;
      auto c1 = mk_chk("IDAT", {pn.begin() + doff + 8, pn.begin() + doff + 8 + mid}), c2 = mk_chk("IDAT", {pn.begin() + doff + 8 + mid, pn.begin() + doff + 8 + dl});
      std::vector<uint8_t> sp(pn.begin(), pn.begin() + doff); sp.insert(sp.end(), c1.begin(), c1.end()); sp.insert(sp.end(), txt.begin(), txt.end()); sp.insert(sp.end(), c2.begin(), c2.end()); sp.insert(sp.end(), pn.begin() + eo, pn.end()); exp_rej(sp); }
    std::vector<uint8_t> dum;
    req(!encode_png_rgba(0, 10, px.data(), dum) && !encode_png_rgba(10, 0, px.data(), dum) && !encode_png_rgba(4, 3, nullptr, dum) &&
            !encode_png_rgba(20000, 20000, px.data(), dum) && !write_png_rgba({}, 4, 3, px.data(), err) && !write_png_rgba(tmp.path / "bad.png", 0, 3, px.data(), err), "neg");
    std::cout << "PASS bench3d.png-writer\n";
}

// --- 22. workspace3d ---
void test_workspace3d() {
    vzlab::bench::WorkspaceConfig leg{}; leg.profile = "pl"; leg.switches = 0x5A; leg.buttons = 5; leg.analyzer_armed = true;
    leg.trigger.kind = vzlab::ipc::TriggerKind::rising_edge; leg.trigger.net_id = 18; leg.faults.push_back({27, vzlab::ipc::FaultKind::stuck_1, 1});
    Workspace3dConfig pl{}, cfg{}, rt{}; std::string err;
    req(parse_workspace3d_json(vzlab::bench::serialize_workspace_json(leg), pl, err) && !pl.has_3d_state && pl.base.switches == 0x5A, "legacy");
    cfg.base = leg; cfg.has_3d_state = true;
    cfg.camera = {12.5f, 3.25f, -8.75f, 32.5f, 41.25f, 385.5f, 28.5f, true, 2};
    cfg.layout = {false, true, false, 240, 340, 1, 2, false, true, 2, true, true};
    cfg.probed_pmod_nets = {27, 35, 43, 58, 35};
    cfg.pmod_cards = {1, 3, 22.5f, -18.75f, 45, true, true, 0.75f, 24.5f, 0, -1};
    const std::string j3 = serialize_workspace3d_json(cfg);
    vzlab::bench::WorkspaceConfig bo{};
    req(vzlab::bench::parse_workspace_json(j3, bo, err) && bo.switches == 0x5A && parse_workspace3d_json(j3, rt, err) && rt.has_3d_state &&
            approx(rt.camera.yaw_deg, 32.5f, 0.01f) && rt.camera.ortho_mode && rt.layout.workspace_mode == 2 && rt.layout.vga_popped_out &&
            rt.layout.deck_open && rt.probed_pmod_nets == std::vector<uint32_t>{27, 35, 43, 58} && rt.pmod_cards.oled_port == 1 && rt.pmod_cards.ssd_port == 0, "rt 3d");
    auto erase_sub = [](std::string s, std::string_view sub) { const auto p = s.find(sub); req(p != std::string::npos, "sub"); s.erase(p, sub.size()); return s; };
    { auto c2 = cfg; c2.layout.deck_open = false; Workspace3dConfig r2{}; req(parse_workspace3d_json(serialize_workspace3d_json(c2), r2, err) && !r2.layout.deck_open, "deck_open=false");
      req(parse_workspace3d_json(erase_sub(j3, ",\n      \"deck_open\": true"), r2, err) && r2.layout.deck_open, "deck default"); }
    { auto old = erase_sub(erase_sub(j3, "      \"workspace_mode\": 2,\n"), ",\n      \"vga_popped_out\": true");
      Workspace3dConfig r2{}; req(parse_workspace3d_json(old, r2, err) && r2.layout.workspace_mode == 0 && !r2.layout.vga_popped_out, "old defaults");
      auto cl = cfg; cl.layout.workspace_mode = 7; req(parse_workspace3d_json(serialize_workspace3d_json(cl), r2, err) && r2.layout.workspace_mode == 2, "clamp mode"); }
    { Workspace3dConfig dual = cfg; dual.pmod_cards.oled_port = 2; dual.pmod_cards.ssd_port = 0; dual.pmod_cards.ssd_dual_port = 1;
      Workspace3dConfig r2{}; req(parse_workspace3d_json(serialize_workspace3d_json(dual), r2, err) && r2.pmod_cards.ssd_dual_port == 1, "dual ssd"); }
    { Workspace3dConfig ua{}; ua.has_3d_state = true; ua.has_ssd_port = ua.has_acl_oled_ports = false;
      const auto uj = serialize_workspace3d_json(ua); Workspace3dConfig r2{};
      req(uj.find("\"ssd_port\"") == std::string::npos && parse_workspace3d_json(uj, r2, err) && !r2.has_ssd_port && !r2.has_acl_oled_ports, "unassigned");
      ua.has_ssd_port = ua.has_acl_oled_ports = true;
      req(parse_workspace3d_json(serialize_workspace3d_json(ua), r2, err) && r2.has_ssd_port && r2.pmod_cards.ssd_port == -1, "explicit detach"); }
    { vzlab::ipc::PmodSsdVisualState lv{}; lv.port = 0; lv.dual_port = vzlab::ipc::kPmodPortDetached;
      req(!pmod_ssd_live_ports_match(0, 1, lv) && pmod_ssd_live_ports_match(0, -1, lv) && !pmod_ssd_live_ports_match(-1, -1, lv), "live match");
      lv.dual_port = 1; req(pmod_ssd_live_ports_match(0, 1, lv) && !pmod_ssd_live_ports_match(0, -1, lv), "live dual match"); }
    { Workspace3dConfig h{}; req(parse_workspace3d_json(R"({"schema_version":1,"profile":"pl","switches":12,"bench3d":{"version":1,"camera":{"yaw_deg":26.5},"pmod_cards":{"\u0061cl_port":2,"oled_port":0},"note":"\uD83D\uDE80"}})", h, err) &&
                                 h.base.switches == 12 && approx(h.camera.yaw_deg, 26.5f) && h.pmod_cards.acl_port == 2, "float+unicode"); }

    for (std::string_view bad : {
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":2,"acl_port":2}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":0,"ssd_port":0}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl_port":1,"ssd_port":0,"ssd_dual_port":1}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"ssd_port":0,"ssd_dual_port":2}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"ssd_port":-1,"ssd_dual_port":1}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":4}}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":18446744073709551615}}})",
             R"({"schema_version":1,"bench3d":{"version":1},"bench3d":{"version":1}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl_pitch_deg":95.0}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"pitch_deg":120.0}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":1e309}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"yaw_deg":"NaN"}}})",
             R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[26]}})",
             R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[59]}})",
             R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43]}})",
             R"({"schema_version":1,"bench3d":{"note":"\uD83D"}})",
             R"({"schema_version":1,"bench3d":{"note":"\uD83D\u0041"}})",
             R"({"schema_version":1,"bench3d":{"note":"\uDC00"}})",
             R"({"schema_version":1,"bench3d":{"note":"\u00GG"}})",
             R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl\_port":2}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"target_x_mm":750.0}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"pitch_deg":4.9}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":29.0}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":2001.0}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"fov_deg":9.9}}})",
             R"({"schema_version":1,"bench3d":{"camera":{"fov_deg":90.1}}})"}) {
        Workspace3dConfig bo2{}; std::string be; req(!parse_workspace3d_json(bad, bo2, be) && !be.empty(), "rej bad ws3d");
    }
    { Workspace3dConfig bo2{}; std::string be; req(!parse_workspace3d_json("{\"schema_version\":1,\"bench3d\":{\"note\":\"a\x01" "b\"}}", bo2, be), "ctrl"); }

    ScopedTempDir tmp("vzlab_ws3d");
    const auto wp = tmp.path / "s.json", fifo = tmp.path / "f.fifo", la = tmp.path / "a.json", lb = tmp.path / "b.json", big = tmp.path / "big.json";
    req(save_workspace3d_file(wp, cfg, err) && load_workspace3d_file(wp, rt, err) && rt.pmod_cards.acl_port == 3, "file rt");
    struct stat st{}; req(::lstat(wp.c_str(), &st) == 0 && (st.st_mode & 0777u) == 0600u, "0600");
    req(::mkfifo(fifo.c_str(), 0600) == 0 && !load_workspace3d_file(fifo, rt, err), "fifo");
    req(::symlink("b.json", la.c_str()) == 0 && ::symlink("a.json", lb.c_str()) == 0 && !load_workspace3d_file(la, rt, err), "eloop");
    write_text(big, j3 + std::string(kMaxWorkspace3dBytes + 128 - j3.size(), ' '));
    req(!load_workspace3d_file(big, rt, err) && err.find("exceeds maximum") != std::string::npos, "oversized");
    std::cout << "PASS bench3d.workspace3d\n";
}

// --- 23. pmod-cards-geometry ---
void test_pmod_cards_geometry() {
    auto chk_mesh = [](const PmodCardMesh& m, uint16_t pid, bool glass) {
        req(!m.vertices.empty() && m.indices.size() % 3 == 0 && m.body.index_count > 0 && m.body.owner_part_id == pid &&
                (glass ? (m.glass.kind == SubmeshKind::OledGlass && m.glass.index_count == 6) : (m.glass.index_count == 0)), "card mesh");
        for (uint32_t idx : m.indices) req(idx < m.vertices.size(), "idx");
        for (const auto& v : m.vertices) req(approx(length(v.normal), 1.0f) && v.part_id == pid, "vtx");
    };
    chk_mesh(generate_pmod_oled_card_mesh(), kPmodCardPartIdOled, true);
    chk_mesh(generate_pmod_acl_card_mesh(), kPmodCardPartIdAcl, false);
    const auto ssd = generate_pmod_ssd_card_mesh();
    req(!ssd.vertices.empty() && ssd.body.owner_part_id == kPmodCardPartIdSsd, "ssd");
    for (const auto& sr : ssd.seg_ranges) req(sr.kind == SubmeshKind::LedLens && sr.index_count > 0 && sr.index_offset + sr.index_count <= ssd.indices.size(), "seg");

    req(!pmod_card_mount(-1) && !pmod_card_mount(4), "bad port");
    for (int p = 0; p < 4; ++p) {
        const auto m = pmod_card_mount(p);
        req(m && m->header_part_id == uint32_t(28 + p) && approx(m->origin_mm.y, 4.35f) &&
                (p <= 1 ? approx(m->outward_dir.z, 1) : approx(m->outward_dir.x, -1)), "mount");
        const auto ot = pmod_oled_card_transform(p), at = pmod_acl_card_transform(p, 30, -20);
        req(ot && at && approx(dot(at->obb.axis_x, at->obb.axis_y), 0) && approx(dot(at->obb.axis_y, at->obb.axis_z), 0), "tf");
    }
    PmodCardHit hit{};
    const auto ojb = pmod_oled_card_transform(1), ajd = pmod_acl_card_transform(3, 35, -25), sja = pmod_ssd_card_transform(0);
    req(pick_pmod_cards({ojb->obb.center.x, 80, ojb->obb.center.z}, {0, -1, 0}, 1, 3, 35, -25, hit) && hit.part_id == kPmodCardPartIdOled &&
            pick_pmod_cards({ajd->obb.center.x, 80, ajd->obb.center.z}, {0, -1, 0}, 1, 3, 35, -25, hit) && hit.part_id == kPmodCardPartIdAcl &&
            pick_pmod_cards({sja->obb.center.x, 80, sja->obb.center.z}, {0, -1, 0}, 1, 3, 35, -25, hit, 0) && hit.part_id == kPmodCardPartIdSsd &&
            !pick_pmod_cards({0, 80, 0}, {0, -1, 0}, 1, 3, 35, -25, hit), "pick cards");
    for (int tp : {1, 2}) {
        const auto ot = pmod_oled_card_transform(tp);
        const Vec3 ep = ot->model.transform_point({16, 0, 1}), cp = ot->model.transform_point({0, 0, 1.25f}), bp = ot->model.transform_point({16, 0, 12.5f});
        req(!pick_pmod_cards({ep.x, 80, ep.z}, {0, -1, 0}, tp, -1, 0, 0, hit) &&
                pick_pmod_cards({cp.x, 80, cp.z}, {0, -1, 0}, tp, -1, 0, 0, hit) &&
                pick_pmod_cards({bp.x, 80, bp.z}, {0, -1, 0}, tp, -1, 0, 0, hit), "dual OBB");
    }
    const float qn = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    req(!pick_pmod_cards({qn, 80, 0}, {0, -1, 0}, 1, 3, 35, -25, hit) && !pick_pmod_cards({0, 80, 0}, {0, -inf, 0}, 1, 3, 35, -25, hit), "nan/inf ray");
    float pit = 0, rol = 0; apply_acl_drag_delta(1000, -1000, pit, rol); req(approx(pit, 85) && approx(rol, 85), "drag +85");
    apply_acl_drag_delta(-2000, 2000, pit, rol); apply_acl_drag_delta(qn, 10, pit, rol); req(approx(pit, -85) && approx(rol, -85), "drag -85/nan");
    req(hash_mesh(generate_zedboard_mesh()) == kExpectedMeshHash && bake_pcb_textures(512u).hash() == kExpectedSilk512Hash, "golden");

    // PmodCardCommandTracker, visual fallback, normalization & reconnect sync plans
    PmodCardCommandTracker tr; const PmodCardTrackedState det{}, ja{-1, 0, 12.5f, -7.25f, 45, false, true, 1.75f, 32.5f}, jb{0, 1, -18, 24.5f, -90, true, false, 0.85f, 60};
    tr.mark_edited(); tr.record_enqueued(ja);
    req(!tr.on_reply(false, true, false, false, det).should_rollback && tr.pending_count() == 1u &&
            !tr.on_reply(true, false, false, false, det).should_rollback && *tr.last_accepted_state() == ja, "ja acc");
    tr.mark_edited(); tr.record_enqueued(jb); req(!tr.on_reply(true, false, false, false, ja).should_rollback && *tr.last_accepted_state() == jb, "jb acc");
    tr.mark_edited(); tr.record_enqueued({3, 2, 55, -40, 135, false, true, 3.25f, 88});
    req(tr.on_reply(false, false, false, false, ja).restore_state == jb, "rollback to jb");
    tr.mark_edited(); tr.record_enqueued({3, 2}); tr.mark_edited();
    req(tr.on_reply(false, false, false, false, ja).request_resync, "unqueued edit -> resync");
    tr.reset(); req(tr.empty() && !tr.last_accepted_state(), "reset");

    vzlab::ipc::BoardVisualState v{}; v.flags = vzlab::ipc::kVisualFlagValid; v.pmod_acl.oled_port = 0; v.pmod_acl.acl_port = 1;
    req(pmod_card_visual_fallback(true, v) == det && pmod_card_visual_fallback(false, v) == det, "unvalidated vis");
    v.flags |= vzlab::ipc::kVisualFlagOled1Valid; v.pmod_acl.oled_port = 1;
    req(pmod_card_visual_fallback(true, v).oled_port == 1 && pmod_card_visual_fallback(true, v).acl_port == -1, "oled-only vis");
    v.flags |= vzlab::ipc::kVisualFlagPmodAclValid; v.pmod_acl.acl_port = 1;
    req(pmod_card_visual_fallback(true, v) == det, "colliding vis");
    v.pmod_acl.acl_port = 3; v.pmod_acl.pitch_cdeg = 9000;
    const auto fb = pmod_card_visual_fallback(true, v);
    req(fb.oled_port == 1 && fb.acl_port == 3 && approx(fb.acl_pitch_deg, 85.0f) && fb == normalize_pmod_card_state(fb), "valid clamped vis");
    const auto nf = normalize_pmod_card_state({-5, 4, qn, inf, -inf, false, true, qn, inf});
    req(nf.oled_port == -1 && nf.acl_port == -1 && approx(nf.acl_vib_amp_g, 0.25f) && approx(nf.acl_vib_freq_hz, 12.0f), "norm nan");

    // Scoped ACL/OLED vs SSD isolation & reconnect sync ordering
    {
        PmodCardCommandTracker st; PmodCardTrackedState comb{0, 3}; comb.ssd_port = 1;
        st.mark_edited(); st.record_enqueued(comb, PmodCardCmdScope::acl_oled); st.record_enqueued(comb, PmodCardCmdScope::ssd);
        req(!st.on_reply(true, false, false, false, det).should_rollback && st.last_accepted_state()->ssd_port == -1, "acl acc");
        const auto rr = st.on_reply(false, false, false, false, det);
        req(rr.should_rollback && rr.rollback_ssd && !rr.rollback_acl_oled && rr.restore_state.oled_port == 0 && rr.restore_state.ssd_port == -1, "ssd rb");
    }
    {
        PmodCardCommandTracker st; PmodCardTrackedState p0{}; p0.ssd_port = 0; PmodCardTrackedState b1{}; b1.ssd_port = 1; PmodCardTrackedState o2{2, -1}; o2.ssd_port = 1;
        st.mark_edited(PmodCardCmdScope::ssd); st.record_enqueued(b1, PmodCardCmdScope::ssd);
        st.mark_edited(PmodCardCmdScope::ssd); st.mark_edited(PmodCardCmdScope::acl_oled); st.record_enqueued(o2, PmodCardCmdScope::acl_oled);
        const auto r = st.on_reply(false, false, false, false, p0);
        req(!r.should_rollback && r.resync_ssd && !r.resync_acl_oled, "scoped resync");
    }
    {
        PmodCardTrackedState sw{0, -1}; sw.ssd_port = 1;
        auto p = plan_pmod_card_reconnect_sync(sw, false);
        req(next_pmod_card_flush_step(p.pending_acl_oled, p.pending_ssd, p.pending_ssd_pre_detach, sw.ssd_port) == PmodCardFlushStep::ssd_pre_detach, "step1");
        p.pending_ssd_pre_detach = false;
        req(next_pmod_card_flush_step(p.pending_acl_oled, p.pending_ssd, p.pending_ssd_pre_detach, sw.ssd_port) == PmodCardFlushStep::acl_oled, "step2");
        p.pending_acl_oled = false;
        req(next_pmod_card_flush_step(p.pending_acl_oled, p.pending_ssd, p.pending_ssd_pre_detach, sw.ssd_port) == PmodCardFlushStep::ssd_attach, "step3");
        const auto pu = plan_pmod_card_reconnect_sync(det, false), pe = plan_pmod_card_reconnect_sync(det, true);
        req(!pu.pending_ssd && pe.pending_ssd && next_pmod_card_flush_step(pe.pending_acl_oled, pe.pending_ssd, pe.pending_ssd_pre_detach, -1) == PmodCardFlushStep::ssd_detach, "exp detach");
    }
    std::cout << "PASS bench3d.pmod-cards-geometry\n";
}

// --- 24. pmod-cards-live-worker ---
void test_pmod_cards_live_worker(const std::string& ctl, const std::string& wrk) {
    using namespace vzlab::ipc;
    // Pack/unpack validation
    {
        PmodAclCommand ok{}; ok.acl_port = 3; ok.oled_port = 1; ok.flags = kPmodAclCmdKeepKinematics; ok.pitch_mdeg = 45000; ok.roll_mdeg = -30000;
        PmodAclCommand dec{}; req(unpack_pmod_acl_set(pack_pmod_acl_set(ok), dec) && dec.pitch_mdeg == 45000, "acl ok");
        auto bad = ok; bad.acl_port = 1; req(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), dec), "acl col");
        bad = ok; bad.pitch_mdeg = 95000; req(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), dec), "acl pitch");
        bad = ok; bad.flags = 1u << 12; req(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), dec), "acl flg");
        bad = ok; bad.version = 99; req(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), dec), "acl ver");
        PmodSsdCommand sok{}, sdec{}; sok.port = 0; sok.dual_port = 1;
        req(unpack_pmod_ssd_set(pack_pmod_ssd_set(sok), sdec) && unpack_pmod_ssd_set(pack_pmod_ssd_set(PmodSsdCommand{}), sdec), "ssd ok");
        auto sb = sok; sb.dual_port = 2; req(!unpack_pmod_ssd_set(pack_pmod_ssd_set(sb), sdec), "ssd pair");
        sb = sok; sb.port = kPmodPortDetached; req(!unpack_pmod_ssd_set(pack_pmod_ssd_set(sb), sdec), "ssd det+dual");
        sb = sok; sb.flags = 1; req(!unpack_pmod_ssd_set(pack_pmod_ssd_set(sb), sdec), "ssd flg");
        sb = sok; sb.reserved[3] = 1; req(!unpack_pmod_ssd_set(pack_pmod_ssd_set(sb), sdec), "ssd rsv");
    }

    LiveWorkerFixture fx("vzlab_pcard", ctl, wrk);
    BoardVisualState s{};
    fx.wait_visual([](const auto& v) { return v.epoch >= 1u; }, s, "init");
    req(!(s.flags & (kVisualFlagPmodAclValid | kVisualFlagOled1Valid)), "init det");

    auto send_acl = [&](PmodAclCommand c) { return fx.send_msg(pack_pmod_acl_set(c)); };
    auto send_ssd = [&](PmodSsdCommand c) { return fx.send_msg(pack_pmod_ssd_set(c)); };
    { PmodAclCommand c{}; c.acl_port = kPmodPortDetached; c.oled_port = 1; req(send_acl(c).status == Status::ok, "oled only"); }
    fx.wait_visual([](const auto& v) { return (v.flags & kVisualFlagOled1Valid) && !(v.flags & kVisualFlagPmodAclValid) && v.pmod_acl.oled_port == 1; }, s, "oled1");
    { PmodAclCommand c{}; c.acl_port = 3; c.oled_port = 1; req(send_acl(c).status == Status::ok, "att"); }
    fx.wait_visual([](const auto& v) { return (v.flags & kVisualFlagPmodAclValid) && v.pmod_acl.acl_port == 3 && v.pmod_acl.oled_port == 1; }, s, "both");
    req(s.pmod_acl.raw_x == 0 && s.pmod_acl.raw_y == 0 && s.pmod_acl.raw_z == 256, "level");
    { PmodAclCommand c{}; c.pitch_mdeg = 45000; c.roll_mdeg = -30000; c.yaw_mdeg = 15000; req(send_acl(c).status == Status::ok, "tilt"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_acl.pitch_cdeg == 4500; }, s, "tilt");
    req(s.pmod_acl.raw_x >= -184 && s.pmod_acl.raw_x <= -178 && s.pmod_acl.raw_y >= -94 && s.pmod_acl.raw_y <= -88 && s.pmod_acl.raw_z >= 154 && s.pmod_acl.raw_z <= 160, "tilt raw");
    { PmodAclCommand c{}; c.flags = kPmodAclCmdKeepKinematics; c.acl_port = kPmodPortUnchanged; c.oled_port = 2; req(send_acl(c).status == Status::ok, "keep kin"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_acl.oled_port == 2; }, s, "keep kin vis");
    req(s.pmod_acl.pitch_cdeg == 4500 && s.pmod_acl.roll_cdeg == -3000 && s.pmod_acl.yaw_cdeg == 1500, "kin preserved");
    { PmodAclCommand c{}; c.flags = kPmodAclCmdKeepKinematics; c.acl_port = kPmodPortUnchanged; c.oled_port = 1; req(send_acl(c).status == Status::ok, "rest oled"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_acl.oled_port == 1; }, s, "rest");
    { PmodAclCommand c{}; c.flags = kPmodAclCmdFreeFall; req(send_acl(c).status == Status::ok, "ff"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && (v.pmod_acl.flags & kPmodAclVisualFreeFall); }, s, "ff vis");
    req(s.pmod_acl.raw_x == 0 && s.pmod_acl.raw_y == 0 && s.pmod_acl.raw_z == 0, "ff 0");
    { PmodAclCommand c{}; c.flags = kPmodAclCmdShock; c.shock_mg = 4000; c.shock_dur_ms = 40; req(send_acl(c).status == Status::ok, "shock"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && (v.pmod_acl.flags & kPmodAclVisualShock); }, s, "shock vis");
    req(s.pmod_acl.raw_z == 511, "shock 511");
    for (int i = 0; i < 5; ++i) {
        const auto a = fx.send_cmd(Op::advance, 20u); req(a.status == Status::ok, "sub-ms adv");
        Snapshot sn{}; fx.wait_snapshot(a, sn, "sn");
        fx.wait_visual([&](const auto& v) { return v.sim_time_ps >= sn.time_ps; }, s, "sub-ms");
        req((s.pmod_acl.flags & kPmodAclVisualShock) && s.pmod_acl.raw_z == 511, "shock persists");
    }
    { PmodAclCommand col{}; col.acl_port = 1; col.oled_port = kPmodPortUnchanged; const auto r = send_acl(col); req(r.status == Status::invalid && r.diagnostic[0], "col"); }
    { PmodAclCommand det{}; det.acl_port = det.oled_port = kPmodPortDetached; req(send_acl(det).status == Status::ok, "det"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && !(v.flags & (kVisualFlagPmodAclValid | kVisualFlagOled1Valid)); }, s, "det vis");
    // SSD JA -> collision -> JC+JD -> detach -> reconnect swap plans
    PmodSsdCommand sja{}; sja.port = 0; sja.dual_port = kPmodPortDetached;
    req(send_ssd(sja).status == Status::ok, "ssd ja");
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && (v.flags & kVisualFlagPmodSsdValid) && v.pmod_ssd.port == 0; }, s, "ssd ja vis");
    { PmodAclCommand col{}; col.acl_port = 0; col.oled_port = kPmodPortDetached; req(send_acl(col).status == Status::invalid, "acl vs ssd col"); }
    { PmodSsdCommand sd{}; sd.port = 2; sd.dual_port = 3; req(send_ssd(sd).status == Status::ok, "ssd dual"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_ssd.port == 2 && v.pmod_ssd.dual_port == 3; }, s, "ssd dual vis");
    req(send_ssd(PmodSsdCommand{}).status == Status::ok && send_ssd(sja).status == Status::ok, "ssd re-ja");
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_ssd.port == 0; }, s, "re-ja");
    auto run_plan = [&](const PmodCardTrackedState& tgt, bool exp_det) {
        auto p = plan_pmod_card_reconnect_sync(tgt, exp_det);
        for (int i = 0; i < 4; ++i) {
            const auto step = next_pmod_card_flush_step(p.pending_acl_oled, p.pending_ssd, p.pending_ssd_pre_detach, tgt.ssd_port);
            if (step == PmodCardFlushStep::none) break;
            if (step == PmodCardFlushStep::ssd_pre_detach) { req(send_ssd(PmodSsdCommand{}).status == Status::ok, "pre"); p.pending_ssd_pre_detach = false; }
            else if (step == PmodCardFlushStep::acl_oled) { PmodAclCommand c{}; c.acl_port = tgt.acl_port >= 0 ? uint8_t(tgt.acl_port) : kPmodPortDetached; c.oled_port = tgt.oled_port >= 0 ? uint8_t(tgt.oled_port) : kPmodPortDetached; req(send_acl(c).status == Status::ok, "acl"); p.pending_acl_oled = false; }
            else { PmodSsdCommand c{}; c.port = tgt.ssd_port >= 0 ? uint8_t(tgt.ssd_port) : kPmodPortDetached; c.dual_port = (tgt.ssd_port >= 0 && tgt.ssd_dual_port >= 0) ? uint8_t(tgt.ssd_dual_port) : kPmodPortDetached; req(send_ssd(c).status == Status::ok, "ssd"); p.pending_ssd = false; }
        }
    };
    PmodCardTrackedState sw{0, -1}; sw.ssd_port = 1; run_plan(sw, false);
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_acl.oled_port == 0 && v.pmod_ssd.port == 1; }, s, "swap");
    { PmodAclCommand d{}; d.acl_port = d.oled_port = kPmodPortDetached; req(send_acl(d).status == Status::ok && send_ssd(sja).status == Status::ok, "rst"); }
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_ssd.port == 0 && !(v.flags & kVisualFlagOled1Valid); }, s, "rst vis");
    run_plan({0, -1}, true);
    fx.wait_visual([&](const auto& v) { return v.epoch > s.epoch && v.pmod_acl.oled_port == 0 && !(v.flags & kVisualFlagPmodSsdValid); }, s, "det+oled");
    fx.shutdown_cleanly();
    std::cout << "PASS bench3d.pmod-cards-live-worker\n";
}

// --- 25. pmod-card-runtime ---
void test_pmod_card_runtime() {
    using namespace vzlab; using namespace vzlab::ipc;
    ActivityGuard ag(256); Capture cap(false); worker::PmodSourceWiring w{};
    sim::PmodMux mux(ag, cap, worker::pmod_pulls_for_wiring(w));
    worker::PmodCardRuntime rt; std::string err; BoardVisualState vst{};
    { PmodAclCommand c{}; c.acl_port = 3; c.oled_port = kPmodPortDetached; req(rt.apply_command(c, err), err);
      rt.populate_visual(vst); req((vst.flags & kVisualFlagPmodAclValid) && vst.pmod_acl.raw_z == 256 && vst.pmod_acl.sample_count == 1, "init acl"); }
    { PmodAclCommand v{}; v.acl_port = v.oled_port = kPmodPortUnchanged; v.flags = kPmodAclCmdVibration; v.vib_amp_mg = 1000; v.vib_freq_mhz = 25000;
      for (int i = 0; i < 5; ++i) { req(rt.apply_command(v, err), err); rt.populate_visual(vst); req(vst.pmod_acl.raw_z == 256, "dt=0 no adv"); }
      rt.step(mux, 1'000'000ULL); rt.step(mux, 10'001'000'000ULL); rt.populate_visual(vst); req(vst.pmod_acl.raw_z == 511, "10ms vib"); }
    { PmodAclCommand sh{}; sh.acl_port = sh.oled_port = kPmodPortUnchanged; sh.flags = kPmodAclCmdShock; sh.shock_mg = 4000; sh.shock_dur_ms = 40;
      req(rt.apply_command(sh, err), err);
      const uint64_t t0 = 50'000'000'000ULL;
      for (uint64_t dt : {0ULL, 200'000ULL, 1'000'000ULL, 10'000'000'000ULL, 39'000'000'000ULL}) {
          rt.step(mux, t0 + dt); rt.populate_visual(vst); req((vst.pmod_acl.flags & kPmodAclVisualShock) && vst.pmod_acl.raw_z == 511, "40ms shock");
      }
      rt.step(mux, t0 + 40'500'000'000ULL); rt.populate_visual(vst); req(!(vst.pmod_acl.flags & kPmodAclVisualShock) && vst.pmod_acl.raw_z == 256, "shock exp");
      sh.shock_dur_ms = 5; req(rt.apply_command(sh, err), err);
      rt.step(mux, 100'000'000'000ULL); rt.step(mux, 102'000'000'000ULL); rt.populate_visual(vst); req(vst.pmod_acl.raw_z == 511, "5ms mid");
      rt.step(mux, 106'000'000'000ULL); rt.populate_visual(vst); req(!(vst.pmod_acl.flags & kPmodAclVisualShock) && vst.pmod_acl.raw_z == 256, "5ms exp"); }
    { PmodAclCommand t{}; t.acl_port = 3; t.oled_port = kPmodPortDetached; t.pitch_mdeg = 30000; t.roll_mdeg = -15000; req(rt.apply_command(t, err), err);
      ScopedTempDir empty("vzlab_emp");
      { EnvGuard eg{"VZLAB_PMOD_PLUGIN_DIR"}; ::setenv("VZLAB_PMOD_PLUGIN_DIR", empty.path.c_str(), 1);
        PmodAclCommand f{}; f.acl_port = 2; f.oled_port = 1; req(!rt.apply_command(f, err) && rt.acl_port() == 3 && rt.oled_port() == kPmodPortDetached, "fail preserve");
        worker::PmodCardRuntime brt; PmodAclCommand ba{}; ba.acl_port = 2; ba.oled_port = kPmodPortDetached;
        req(!brt.apply_command(ba, err) && brt.acl_port() == kPmodPortDetached, "fresh fail"); }
      PmodAclCommand ok{}; ok.flags = kPmodAclCmdKeepKinematics; ok.acl_port = kPmodPortUnchanged; ok.oled_port = 1; req(rt.apply_command(ok, err), err);
      PmodAclCommand col{}; col.acl_port = 1; col.oled_port = kPmodPortUnchanged; req(!rt.apply_command(col, err), "col");
      PmodSsdCommand sbad{}; sbad.port = 0; sbad.dual_port = 1; req(!rt.apply_ssd_command(sbad, err), "ssd col");
      PmodSsdCommand sja{}; sja.port = 0; sja.dual_port = kPmodPortDetached; req(rt.apply_ssd_command(sja, err), err);
      std::array<DriverHandle, 8> d{};
      for (std::size_t i = 0; i < 8; ++i) d[i] = mux.bind(sim::PmodHeader::JA, i < 4 ? i + 1 : i + 3, 99, DriveMode::push_pull, Logic::known(0));
      auto drv = [&](uint8_t m, uint8_t cat, uint64_t tp) {
          for (std::size_t i = 0; i < 7; ++i) mux.drive(sim::PmodHeader::JA, i < 4 ? i + 1 : i + 3, d[i], 99, Logic::known((m >> i) & 1u));
          mux.drive(sim::PmodHeader::JA, 10, d[7], 99, Logic::known(cat)); sc_core::sc_start(sc_core::SC_ZERO_TIME); rt.on_pmod_pins_changed(mux, tp, 0xFFu);
      };
      uint64_t ts = 200'000'000'000ULL;
      for (int c = 0; c < 10; ++c) { drv(0x3F, 0, ts); ts += 500'000'000ULL; drv(0x06, 1, ts); ts += 500'000'000ULL; }
      rt.step(mux, ts); rt.populate_visual(vst);
      req((vst.pmod_ssd.flags & kPmodSsdVisualMuxActive) && vst.pmod_ssd.digit_seg_mask[0] == 0x3F && vst.pmod_ssd.digit_seg_mask[1] == 0x06 && vst.pmod_ssd.seg_glow_q8[0] >= 230, "ssd pov");
      drv(0, 0, ts); rt.step(mux, ts + 220'000'000'000ULL); rt.populate_visual(vst);
      for (uint8_t g : vst.pmod_ssd.seg_glow_q8) req(g == 0, "ssd decay"); }
    std::cout << "PASS bench3d.pmod-card-runtime\n";
}

// --- 26. cli ---
void test_cli() {
    auto pv = [](std::vector<std::string> a) {
        a.insert(a.begin(), "vzlab-bench-3d"); std::vector<char*> av; for (auto& s : a) av.push_back(s.data());
        return vzlab::bench3d_app::parse_cli(static_cast<int>(av.size()), av.data());
    };
    const auto def = pv({}), ort = pv({"--preset", "ortho"}), h2 = pv({"--preset", "ortho", "--preset", "hero"});
    req(!def.vga_monitor && def.initial_workspace == WorkspaceMode::Bench && !def.workspace_explicit && def.rtl_bindings_path.empty() && def.text_zoom == 0, "defaults");
    req(ort.initial_ortho && ort.initial_preset == CameraPreset::TopDown && !ort.initial_acl_tilt_explicit && !h2.initial_ortho && h2.initial_preset == CameraPreset::IsometricDesk, "presets");
    for (const char* p : {"top", "io", "pmod", "ports", "0", "1", "2", "3", "4"}) req(!pv({"--preset", "ortho", "--preset", p}).initial_ortho, "clr ortho");
    req(pv({"--acl-tilt", "0,0"}).initial_acl_tilt_explicit && pv({"--pmod-ssd", "jb"}).initial_pmod_ssd_port == 1 &&
            pv({"--pmod-ssd", "JC+jd"}).initial_pmod_ssd_dual_port == 3 && pv({"--vga-monitor"}).vga_monitor && !pv({"--vga-monitor"}).workspace_explicit, "misc");
    req(pv({"--workspace", "video"}).initial_workspace == WorkspaceMode::Video && pv({"--workspace", "Scope"}).initial_workspace == WorkspaceMode::Scope &&
            pv({"--vga-monitor", "--workspace", "bench"}).workspace_explicit && pv({"--workspace", "./lab.json"}).workspace_preload == fs::path("./lab.json") &&
            pv({"--workspace", "scope", "--workspace", "s/l.json"}).workspace_preload == fs::path("s/l.json") &&
            pv({"--rtl-bindings", "./b.tsv", "--demo"}).rtl_bindings_path == fs::path("./b.tsv"), "ws/rb");
    const auto o = pv({"--text-size", "130", "--show", "help", "--project", "/p/t.v", "--project-arg", "--top", "--project-arg", "t", "--open", "/p/n.xpr"});
    req(o.text_zoom == 1.3f && o.open_panel == "help" && o.project_path == "/p/t.v" && o.open_project == "/p/n.xpr" && o.project_args == std::vector<std::string>{"--top", "t"}, "handover");
    for (const auto& bad : std::vector<std::vector<std::string>>{
             {"--workspace"}, {"--workspace", "foo"}, {"--workspace", "vidoe"}, {"--workspace", "-x"}, {"--workspace", ""},
             {"--rtl-bindings"}, {"--rtl-bindings", ""}, {"--rtl-bindings", "-x"}, {"--rtl-bindings", "--demo"},
             {"--text-size"}, {"--text-size", "74"}, {"--text-size", "201"}, {"--text-size", "1.5"}, {"--text-size", "big"},
             {"--show"}, {"--show", "everything"}, {"--project"}, {"--project", ""}, {"--open", ""}, {"--project-arg"}}) {
        bool th = false; try { (void)pv(bad); } catch (const vzlab::bench3d_app::CliUsageError&) { th = true; }
        req(th, "bad cli");
    }
    std::cout << "PASS bench3d.cli\n";
}

// --- 27. ar-label-layout ---
void test_ar_label_layout() {
    { std::vector<ArPinBit> b; for (int i = 0; i < 6; ++i) b.push_back({ArPinGroup::Led, i, "led", i, true, false});
      b.push_back({ArPinGroup::Switch, 0, "en", 0, false, false}); b.push_back({ArPinGroup::Switch, 1, "dir", 0, false, false});
      b.push_back({ArPinGroup::Button, 0, "reset", 0, false, false}); b.push_back({ArPinGroup::Clock, 0, "clk", 0, false, false});
      req(ar_labels_of(infer_ar_bus_runs(b)) == "en | dir | led(5:0) | reset | clk", "runs 1"); }
    { std::vector<ArPinBit> b{{ArPinGroup::Led,0,"q",0,true,false},{ArPinGroup::Led,1,"q",1,true,false},{ArPinGroup::Led,3,"q",3,true,false},{ArPinGroup::Led,4,"q",4,true,false},
                              {ArPinGroup::Switch,0,"s",3,false,false},{ArPinGroup::Switch,1,"s",2,false,false},{ArPinGroup::Switch,2,"s",1,false,false},{ArPinGroup::Switch,3,"s",0,false,false},
                              {ArPinGroup::Switch,4,"mode",0,false,false},{ArPinGroup::Switch,5,"go",0,false,false}};
      req(ar_labels_of(infer_ar_bus_runs(b)) == "s(3:0) | mode | go | q(1:0) | q(4:3)", "runs 2"); }
    { std::vector<ArPinBit> b; for (int i = 0; i < 8; ++i) { b.push_back({ArPinGroup::Switch, i, "", 0, false, false}); b.push_back({ArPinGroup::Led, i, "", 0, true, false}); }
      for (int i = 0; i < 4; ++i) b.push_back({ArPinGroup::Pmod, 1, "jb", i, false, false});
      b.push_back({ArPinGroup::Pmod, 0, "", 0, false, false});
      for (int i = 0; i < 12; ++i) b.push_back({ArPinGroup::Vga, 0, "rgb", i, true, false});
      b.push_back({ArPinGroup::Vga, 0, "hs", 0, true, true});
      req(ar_labels_of(infer_ar_bus_runs(b)) == "SW7\xE2\x80\x93SW0 | LD7\xE2\x80\x93LD0 | JA | jb(3:0) | VGA 12-bit", "all runs"); }

    const std::array<const char*, 8> swp{"en","dir","load","clear","mode","speed","hold","test"}, ldp{"q0","q1","q2","q3","q4","q5","busy","done"};
    const std::array<const char*, 5> btp{"reset","down","left","right","up"};
    const std::array<ArSide, 5> ds{ArSide::Right, ArSide::Below, ArSide::Left, ArSide::Right, ArSide::Above};
    for (auto [full, safe, pre] : std::initializer_list<std::tuple<Rect, Rect, CameraPreset>>{
             {{0,0,1440,900},{0,48,1440,852},CameraPreset::IsometricDesk}, {{0,0,1280,720},{0,48,1280,672},CameraPreset::IsometricDesk},
             {{0,0,1440,900},{0,48,1440,852},CameraPreset::TopDown}, {{0,0,1280,720},{0,48,1280,672},CameraPreset::TopDown}}) {
        BenchScene sc; sc.camera().apply_preset(pre, true); req(sc.frame_board_to_viewport(safe, full, {}, true), "frame");
        const auto fr = sc.step(SceneInput{}, full, 0.016f, true, safe);
        std::vector<ArLabelRequest> rq;
        auto add = [&](ArPinGroup g, int pos, const char* port, ArSide pref) {
            const PartSpec* p = find_part_by_id(ar_part_for(g, pos));
            const Vec2 a = project_to_screen({p->center_mm.x, p->center_mm.y + p->size_mm.y * 0.5f, p->center_mm.z}, fr.view_proj, full);
            const float w = 16.0f + 6.6f * static_cast<float>(std::strlen(port) + 10);
            rq.push_back(ArLabelRequest{.id = static_cast<uint32_t>(rq.size()), .ax = a.x, .ay = a.y, .span_x0 = a.x, .span_x1 = a.x, .w = w, .h = 20.0f, .prefer = pref, .priority = g == ArPinGroup::Button ? 0 : 1});
        };
        for (int b = 0; b < 8; ++b) { add(ArPinGroup::Switch, b, swp[b], ArSide::Below); add(ArPinGroup::Led, b, ldp[b], ArSide::Above); }
        for (int b = 0; b < 5; ++b) add(ArPinGroup::Button, b, btp[b], ds[b]);
        const ArRect sr{safe.x + 8, safe.y + 8, safe.x + safe.w - 8, safe.y + safe.h - 8};
        const std::vector<ArRect> hud{{safe.x + 12, safe.y + safe.h - 52, safe.x + 300, safe.y + safe.h - 12},
                                      {full.w * 0.5f - 170, safe.y + safe.h - 44, full.w * 0.5f + 170, safe.y + safe.h - 12},
                                      {safe.x + 12, safe.y + 12, safe.x + 260, safe.y + 40}};
        const auto pl = solve_ar_labels(rq, sr, hud), ag = solve_ar_labels(rq, sr, hud);
        std::size_t vis = 0;
        for (std::size_t i = 0; i < pl.size(); ++i) {
            req(ag[i].visible == pl[i].visible && ag[i].rect.x0 == pl[i].rect.x0, "det");
            if (!pl[i].visible) continue;
            ++vis; req(sr.contains(pl[i].rect), "in safe");
            for (const auto& h : hud) req(!pl[i].rect.overlaps(h), "hud");
            for (std::size_t j = 0; j < pl.size(); ++j) {
                if (j != i && pl[j].visible) req(!pl[i].rect.overlaps(pl[j].rect), "overlap");
                req(!pl[i].rect.contains_point(rq[j].ax, rq[j].ay), "anchor");
            }
        }
        req(vis >= 18u, "vis >= 18");
    }
    // Cap 24 + margin callouts + leader avoidance + overflow + tight fallback + wrap
    { std::vector<ArLabelRequest> many; for (uint32_t i = 0; i < 40; ++i) many.push_back(ArLabelRequest{.id = i, .ax = 40 + 60.0f * (i % 20), .ay = 200 + 300.0f * (i / 20), .span_x0 = 40 + 60.0f * (i % 20), .span_x1 = 40 + 60.0f * (i % 20), .w = 40, .h = 18, .prefer = ArSide::Above, .priority = 0});
      const auto o = solve_ar_labels(many, {0, 0, 1400, 800}, {});
      req(std::count_if(o.begin(), o.end(), [](const auto& a) { return a.visible; }) == 24 &&
              std::none_of(solve_ar_labels(many, {}, {}).begin(), solve_ar_labels(many, {}, {}).end(), [](const auto& a) { return a.visible; }), "cap24"); }
    { const ArRect safe{0, 48, 1440, 852}, board{420, 200, 1020, 700}; const std::vector<ArRect> hud{{0, 780, 1440, 852}, {1360, 64, 1424, 128}};
      const ArMarginParams mp{}; std::vector<ArMarginRequest> rq;
      for (uint32_t i = 0; i < 16; ++i) {
          const float ax = (i % 2 == 0) ? 460 + 10.0f * i : 980 - 10.0f * i, ay = 660 - 28.0f * i;
          ArMarginRequest q{}; q.id = i; q.ax = ax; q.ay = ay; q.w = 96; q.h = 26; q.priority = int(i); q.part = {ax - 6, ay - 6, ax + 6, ay + 6}; rq.push_back(q);
      }
      const auto out = solve_ar_margin_labels(rq, safe, board, hud, mp);
      req(std::count_if(out.begin(), out.end(), [](const auto& a) { return a.visible && a.margin; }) == 16, "16 margin");
      ArMarginRequest q{}; q.ax = 700; q.ay = 400; q.span_x0 = q.span_x1 = 700; q.w = 80; q.h = 20; q.part = {694, 394, 706, 406};
      ArMarginParams cp{}; req(solve_ar_margin_labels({q}, safe, board, {}, cp)[0].side == ArSide::Left, "near left");
      cp.interactive = {{500, 380, 540, 420}, q.part}; req(solve_ar_margin_labels({q}, safe, board, {}, cp)[0].side == ArSide::Right, "avoid part");
      cp.interactive.push_back({800, 390, 840, 410}); req(solve_ar_margin_labels({q}, safe, board, {}, cp)[0].side == ArSide::Left, "tie");
      std::vector<ArMarginRequest> cr; for (uint32_t i = 0; i < 40; ++i) { ArMarginRequest x{}; x.id = i; x.ax = 500; x.ay = 300 + float(i); x.w = 96; x.h = 26; x.priority = int(i); cr.push_back(x); }
      const auto co = solve_ar_margin_labels(cr, safe, board, {}, mp);
      req(co[0].visible && std::count_if(co.begin(), co.end(), [](const auto& a) { return a.visible; }) < 40, "overflow");
      const auto fbo = solve_ar_margin_labels({q}, safe, {100, 120, 1340, 780}, {}, mp); req(fbo[0].visible && !fbo[0].margin, "tight fb");
      ArMarginRequest wr{}; wr.ax = 400; wr.ay = 350; wr.span_x0 = wr.span_x1 = 400; wr.w = 230; wr.h = 18; wr.w2 = 120; wr.h2 = 34; wr.part = {392, 342, 408, 358};
      const auto wo = solve_ar_margin_labels({wr}, {16, 12, 1424, 888}, {200, 200, 1240, 700}, {}, mp);
      req(wo[0].visible && wo[0].margin && wo[0].wrapped && approx(wo[0].rect.w(), 120, 0.01f), "wrap"); }
    std::cout << "PASS bench3d.ar-label-layout\n";
}

// --- 28. rtl-bindings ---
void test_rtl_bindings() {
    using namespace vzlab::bench3d_app;
    const std::string good =
        "# vzlab-rtl-bindings v1 top=counter_top\nball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n"
        "Y9\tclk\t0\tclk\t0\tINPUT\t0\nP16\tbuttons\t0\treset\t0\tINPUT\t0\nF22\tswitches\t0\ten\t0\tINPUT\t0\n"
        "G22\tswitches\t1\tdir\t0\tINPUT\t0\nT22\tleds\t0\tled\t0\tOUTPUT\t0\nT21\tleds\t1\tled\t1\tOUTPUT\t0\n"
        "U22\tleds\t2\tled\t2\tOUTPUT\t0\n-\tleds\t3\tled\t3\tOUTPUT\t0\nW12\tpmod\t8\tjb_in\t0\tINPUT\t0\n"
        "-\treset_n\t0\trst_n\t0\tINPUT\t0\nF22\tleds\t0\tbogus\t0\tOUTPUT\t0\nH22\tswitches\t2\tx\t0\tOUTPUT\t0\n"
        "U21\tleds\t3\tdup\t0\tOUTPUT\t0\nZZ9\tbogus\t0\tq\t0\tOUTPUT\t0\nT18\tbuttons\t4\tup\tx\tINPUT\t0\n"
        "T18\tbuttons\t4\tup\t0\tINPUT\t0\textra\nV22\tleds\t4\tled\t4\tOUTPUT\n";
    RtlBindings rb; std::string err;
    req(RtlBindings::parse("ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n# range\tsw\tto\n# range\thigh\tdownto\n# range\tsparse\tto\n"
                           "-\tswitches\t0\tsw\t0\tINPUT\t0\n-\tswitches\t1\tsw\t1\tINPUT\t0\n-\tswitches\t2\thigh\t15\tINPUT\t0\n"
                           "-\tswitches\t3\thigh\t14\tINPUT\t0\n-\tswitches\t4\thigh\t8\tINPUT\t0\n-\tswitches\t5\tsparse\t0\tINPUT\t0\n", rb, err) &&
            ar_labels_of(infer_ar_bus_runs(rb.pin_bits(false))) == "sw(0:1) | high(15:14) | high(8) | sparse(0)", "declared ranges");
    req(RtlBindings::parse("ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n# unbound\tclk_x\n# unbound\tmode[1]\n# deadclock\tclk_x\n-\tleds\t0\tled\t0\tOUTPUT\t0\n", rb, err) &&
            rb.unbound_inputs() == std::vector<std::string>{"clk_x", "mode[1]"} && rb.dead_clock() == "clk_x", "unbound");
    req(RtlBindings::parse(good, rb, err) && rb.top_module() == "counter_top" && rb.size() == 10u && rb.skipped_rows() == 7u &&
            rb.switch_bit(0)->part_id == 8u && rb.led_bit(3)->ball == "U21" && rb.clock()->part_id == 50u && rb.pmod_bay_count(1) == 1u &&
            rb.board_pin_count() == 9u && ar_labels_of(infer_ar_bus_runs(rb.pin_bits(false))) == "en | dir | led(3:0) | reset | jb_in | clk" &&
            ar_labels_of(infer_ar_bus_runs(rb.pin_bits(true))) == "en | dir | SW7\xE2\x80\x93SW2 | led(3:0) | LD7\xE2\x80\x93LD4 | reset | BTND | BTNL | BTNR | BTNU | JA | jb_in | JC | JD | J10 VGA | clk", "good");
    RtlBindings fb; req(RtlBindings::parse("ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\r\nM15\tsw_custom\t9\tmode\t0\tINPUT\t0\r\n", fb, err) && fb.switch_bit(7)->part_id == 1u, "crlf");
    req(!RtlBindings::parse("# c\n", rb, err) && !RtlBindings::parse("ball,signal\nF22,switches\n", rb, err), "bad hdr");

    ScopedTempDir tmp("vzlab_rb"); const auto f = tmp.path / "b.tsv"; write_text(f, good);
    req(load_rtl_bindings(f, rb, err) && rb.size() == 10u, "load");
    fs::create_symlink(f, tmp.path / "l.tsv"); req(::mkfifo((tmp.path / "f.tsv").c_str(), 0600) == 0, "fifo");
    write_text(tmp.path / "big.tsv", "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n" + std::string(kRtlBindingsMaxBytes, '#'));
    req(!load_rtl_bindings(tmp.path / "l.tsv", rb, err) && !load_rtl_bindings(tmp.path / "f.tsv", rb, err) &&
            !load_rtl_bindings(tmp.path, rb, err) && !load_rtl_bindings(tmp.path / "big.tsv", rb, err) && !load_rtl_bindings(tmp.path / "none", rb, err), "rejections");
    std::cout << "PASS bench3d.rtl-bindings\n";
}

// --- 29. highlight-bus ---
void test_highlight_bus() {
    for (int b = 0; b < 8; ++b)
        req(highlight_from_deck_sw(b).lights_part(uint32_t(8 - b)) && highlight_from_part(uint32_t(8 - b)) == highlight_from_deck_sw(b, HighlightSource::Board3d) &&
                highlight_from_deck_led(b).lights_part(uint32_t(16 - b)) && highlight_from_part(uint32_t(16 - b)) == highlight_from_deck_led(b, HighlightSource::Board3d), "sw/ld");
    for (int b = 0; b < 5; ++b) req(highlight_from_deck_btn(b).lights_part(uint32_t(18 + b)) && highlight_from_deck_btn(b).lights_net(17u), "btn");
    for (int bay = 0; bay < 4; ++bay) {
        const auto pm = highlight_from_deck_pmod(bay); const uint32_t n0 = 27u + 8u * bay;
        req(pm.lights_part(uint32_t(28 + bay)) && pm.net_min == n0 && pm.net_max == n0 + 7u, "bay");
        for (uint32_t n = n0; n <= n0 + 7; ++n) req(highlight_from_net(n).lights_pmod_bay(bay), "pin net");
    }
    req(highlight_from_net(16).sw_mask == 0xFF && highlight_from_net(18).led_mask == 0xFF && highlight_from_net(17).btn_mask == 0x1F &&
            highlight_from_net(0).lights_part(50) && highlight_from_net(22).lights_pmod_bay(1) && highlight_from_net(11).lights_pmod_bay(2) &&
            highlight_from_deck_pmod(1).lights_net(21) && !highlight_from_deck_pmod(1).lights_net(11) &&
            highlight_from_deck_pmod(2).lights_net(10) && !highlight_from_net(21).lights_net(22) &&
            !highlight_from_net(5).valid() && !highlight_from_part(0).valid() && highlight_from_part(17).has_parts() && !highlight_from_part(17).has_nets(), "maps");
    BenchScene sc; const Rect r{0, 0, 1280, 720}; SceneInput in{}; in.cross_highlight_net = 18;
    req(sc.step(in, r, 0.016f, true, r).cross_highlight_part_min == 9u, "net 18");
    in.cross_highlight_part_min = in.cross_highlight_part_max = 3;
    req(sc.step(in, r, 0.016f, true, r).cross_highlight_part_min == 3u && sc.step(SceneInput{}, r, 0.016f, true, r).cross_highlight_part_min > 0, "override");
    std::cout << "PASS bench3d.highlight-bus\n";
}

// --- 30. slow-motion ---
void test_slow_motion() {
    req(kSpeedMenuOrder.size() == 6u && !is_slow_motion(SpeedMode::RealTime1x) && is_slow_motion(SpeedMode::Slow100Hz) &&
            std::string_view(speed_mode_menu_label(SpeedMode::Slow0_5Hz)).find("Watch Counter") != std::string_view::npos, "meta");
    SlowMotionClock clk;
    req(!clk.active() && clk.set_mode(SpeedMode::Slow0_5Hz) && !clk.set_mode(SpeedMode::Slow0_5Hz), "mode");
    clk.accumulate(0.75); req(clk.take(false) == 0u && std::fabs(clk.pending_cycles() - 0.375) < 1e-9, "0.75s");
    clk.accumulate(0.75); req(clk.take(false) == 0u, "1.5s");
    clk.accumulate(0.5); req(clk.take(false) == 1u && clk.pending_cycles() < 1e-9, "2.0s");
    uint32_t tot = 0; for (int i = 0; i < 600; ++i) { clk.accumulate(1.0 / 60.0); tot += clk.take(false); } req(tot == 5u, "10s=5");
    req(clk.set_mode(SpeedMode::Slow100Hz) && clk.pending_cycles() == 0, "switch");
    clk.accumulate(30.0); req(clk.pending_cycles() <= 200.0 + 1e-9, "dt clamp");
    for (int i = 0; i < 3; ++i) clk.accumulate(1.0);
    req(clk.take(false) == kSlowMotionMaxCyclesPerDispatch && clk.take(false) <= 256u, "chunk");
    clk.reset(); clk.accumulate(0.05); req(clk.take(true) == 0u, "busy"); clk.accumulate(0.03);
    const uint32_t g = clk.take(false); req(g == 8u, "8"); clk.refund(g); req(clk.take(false) == 8u, "refund");
    for (int i = 0; i < 100; ++i) clk.accumulate(2.0);
    req(clk.pending_cycles() <= kSlowMotionMaxBacklog + 1e-9 && clk.set_mode(SpeedMode::MaxSpeed) && !clk.active() &&
            slow_motion_hz(SpeedMode::Slow2Hz) == 2.0 && slow_motion_hz(SpeedMode::Slow10Hz) == 10.0 && slow_motion_hz(SpeedMode::RealTime1x) == 0.0, "cap/off");
    std::cout << "PASS bench3d.slow-motion\n";
}

// --- 31. input-markers ---
void test_input_markers() {
    std::deque<InputMarker> ring; for (uint64_t i = 0; i < 40; ++i) push_input_marker(ring, {i * 1000, "SW0", 16});
    req(ring.size() == kInputMarkerCap && ring.front().time_ps == 8000 && ring.back().time_ps == 39000 &&
            format_effect_delta(0) == "0 ns (comb)" && format_effect_delta(800) == "+800 ps (comb)" &&
            format_effect_delta(30'000) == "+3 cyc (30 ns)" && format_effect_delta(12'500) == "+1 cyc (12.5 ns)", "ring/fmt");
    auto ev = [](uint64_t t, uint32_t n, uint64_t b) { vzlab::ipc::EventSlot e{}; e.time_ps = t; e.net_id = n; e.value.bits = b; e.value.width = 8; return e; };
    const std::vector<vzlab::ipc::EventSlot> evs{ev(0,18,0), ev(0,16,0), ev(50'000,16,1), ev(50'000,18,0), ev(80'000,18,1), ev(200'000,16,0), ev(200'000,18,0)};
    req(first_net_change_at_or_after(evs, 18, 50'000) == 80'000u && first_net_change_at_or_after(evs, 18, 200'000) == 200'000u &&
            !first_net_change_at_or_after(evs, 18, 50'000, 70'000) && !first_net_change_at_or_after(evs, 18, 0) && !first_net_change_at_or_after(evs, 18, 300'000), "delta");
    std::cout << "PASS bench3d.input-markers\n";
}

// --- 32-34. vga-caps-gating / vga-attach-timeout / vga-attach-rejected ---
void test_vga_caps_gating() {
    MockSupCfg c{}; c.attach_board_vis = true; c.board_caps = 0u;
    const auto r = run_mock_sup(c);
    req(r.visual_attached && !r.vga_attached && r.vga_req_count == 0 && r.status_handled && r.accept_count == 1, "caps gating");
    std::cout << "PASS bench3d.vga-caps-gating\n";
}
void test_vga_attach_timeout() {
    MockSupCfg c{}; c.attach_board_vis = true; c.board_caps = vzlab::ipc::kBoardVisualAttachCapVga; c.vga = MockSupCfg::VgaBehavior::IgnoreTimeoutThenLate;
    const auto r = run_mock_sup(c);
    req(r.visual_attached && !r.vga_attached && r.vga_wait_ms >= 230 && r.vga_wait_ms < 350 && r.ctor_ms < 1500 && r.fds_equal && r.status_handled, "timeout/fd");
    std::cout << "PASS bench3d.vga-attach-timeout\n";
}
void test_vga_attach_rejected() {
    MockSupCfg c{}; c.attach_board_vis = true; c.board_caps = vzlab::ipc::kBoardVisualAttachCapVga; c.vga = MockSupCfg::VgaBehavior::RejectInvalid;
    auto r = run_mock_sup(c); req(r.visual_attached && !r.vga_attached && r.status_handled, "rej invalid");
    c.vga = MockSupCfg::VgaBehavior::AgainThenAttach;
    r = run_mock_sup(c); req(r.visual_attached && r.vga_attached && r.vga_req_count == 2 && r.status_handled, "again then attach");
    std::cout << "PASS bench3d.vga-attach-rejected\n";
}

// --- 35. camera-zoom (+ regression: shortest-yaw wrap past +-540 deg) ---
void test_camera_zoom() {
    const Rect vp{0, 44, 1440, 856};
    // Regression: OrbitCamera::apply_preset shortest-yaw wrap past +-540 deg.
    for (float start_yaw : {740.0f, -740.0f, 545.0f, -545.0f}) {
        OrbitCamera cam{}; cam.apply_preset(CameraPreset::IsometricDesk, true);
        cam.yaw_deg = start_yaw;
        cam.apply_preset(CameraPreset::IsometricDesk, false);
        req(cam.transitioning && std::abs(cam.goal_yaw_deg - cam.start_yaw_deg) <= 180.0f + 1e-3f, "shortest-yaw wrap past +-540");
    }
    { OrbitCamera c{}; c.apply_preset(CameraPreset::IsometricDesk, true);
      c.zoom(1, nullptr, true); req(approx(c.distance_mm, 474 * 0.85f, 0.05f), "15%");
      c.zoom(-1, nullptr, true); req(approx(c.distance_mm, 474, 0.05f), "inv");
      c.zoom(7.7f, nullptr, true); req(approx(c.distance_mm, 135, 2) && !c.zoom_tracking, "7.7");
      c.apply_preset(CameraPreset::IsometricDesk, true); Vec3 pv{10, 0, 10}; c.zoom(1, &pv, false); const float g1 = c.zoom_goal_mm;
      c.zoom(1, nullptr, false); req(!c.zoom_has_pivot && c.zoom_goal_mm < g1, "drop pivot");
      c.zoom(500, nullptr, true); req(approx(c.distance_mm, 40), "min 40"); c.zoom(-500, nullptr, true); req(approx(c.distance_mm, 1600), "max 1600");
      c.zoom(500); settle_camera(c, 3); req(approx(c.distance_mm, 40, 0.01f) && OrbitCamera::kMinDistanceMm == 40 && OrbitCamera::kMaxDistanceMm == 1600, "smooth clamp"); }
    for (bool o : {false, true}) for (bool inst : {false, true}) {
        OrbitCamera c{}; c.apply_preset(CameraPreset::IsometricDesk, true); c.ortho_mode = o;
        const Vec3 pv{38, kBoardThicknessMm, -22}; const Vec2 b = camera_project(c, pv, vp);
        c.zoom(4, &pv, inst); settle_camera(c); const Vec2 a = camera_project(c, pv, vp);
        req(c.distance_mm < 474 * 0.6f && std::abs(a.x - b.x) < 0.1f && std::abs(a.y - b.y) < 0.1f, "pivot in");
        c.zoom(-4, &pv, inst); settle_camera(c); const Vec2 bk = camera_project(c, pv, vp);
        req(std::abs(bk.x - b.x) < 0.1f && std::abs(bk.y - b.y) < 0.1f, "pivot out");
    }
    { BenchScene sc; sc.camera().apply_preset(CameraPreset::IsometricDesk, true); const auto f = sc.step(SceneInput{}, vp, 0, true);
      const PartSpec* sw3 = find_part_by_name("SW3"); const Vec2 sp = project_to_screen(sw3->center_mm, f.view_proj, vp);
      req(std::abs(sc.cursor_pivot(sp.x, sp.y, vp)->x - sw3->center_mm.x) < 8 &&
              approx(sc.cursor_pivot(project_to_screen({-150, 0, -120}, f.view_proj, vp).x, project_to_screen({-150, 0, -120}, f.view_proj, vp).y, vp)->y, kBoardThicknessMm, 0.01f) &&
              !sc.cursor_pivot(-10, -10, vp), "cursor_pivot"); }
    for (bool o : {false, true}) for (auto pre : {CameraPreset::TopDown, CameraPreset::IsometricDesk}) {
        OrbitCamera c{}; c.apply_preset(pre, true); c.ortho_mode = o; const Vec3 p{10, kBoardThicknessMm, 6};
        const Vec2 s0 = camera_project(c, p, vp); c.pan_screen(0, 30, vp.h); const Vec2 s1 = camera_project(c, p, vp);
        c.pan_screen(30, 0, vp.h); const Vec2 s2 = camera_project(c, p, vp);
        req(s1.y > s0.y + 20 && s1.y < s0.y + 40 && s2.x > s1.x + 20 && s2.x < s1.x + 40, "pan");
    }
    { BenchScene sc; auto stl = [&] { for (int i = 0; i < 600 && sc.wants_redraw(); ++i) (void)sc.step(SceneInput{}, vp, 0.016f, false); };
      stl(); req(!sc.wants_redraw(), "idle"); sc.camera().zoom(1); req(sc.wants_redraw(), "zoom"); stl();
      sc.camera().orbit(2, 1); req(sc.wants_redraw(), "orbit"); stl(); sc.camera().pan(5, 5); req(sc.wants_redraw(), "pan"); stl();
      sc.camera().apply_preset(CameraPreset::PmodEdge, false); req(sc.wants_redraw(), "preset"); stl(); req(!sc.wants_redraw(), "settled"); }
    for (float yaw : {0.0f, 90.0f, 180.0f, 270.0f, 33.0f}) {
        Vec3 r{}, u{}, f{}; OrbitCamera::view_basis(yaw, 90, r, u, f);
        req(approx(length(r), 1) && std::abs(dot(r, u)) < 1e-4f && std::abs(dot(u, f)) < 1e-4f, "basis");
        OrbitCamera c{}; c.apply_preset(CameraPreset::TopDown, true); c.yaw_deg = yaw;
        req(camera_project(c, c.target + r * 10, vp).x > camera_project(c, c.target, vp).x + 1 &&
                camera_project(c, c.target + u * 10, vp).y < camera_project(c, c.target, vp).y - 1, "basis proj");
    }
    { OrbitCamera c{}; c.apply_preset(CameraPreset::TopDown, true); c.yaw_deg = 5; c.orbit(10, 0); req(approx(c.yaw_deg, 10), "halved");
      c.yaw_deg = 94; req(c.release_orbit() && c.yaw_magnet_active, "magnet"); settle_camera(c, 0.3f); req(approx(c.yaw_deg, 90) && !c.yaw_magnet_active, "snap 90");
      c.yaw_deg = 20; req(!c.release_orbit(), "no snap");
      c.target = {OrbitCamera::kPanLimitX - 1, c.target.y, OrbitCamera::kPanLimitZ - 1}; Vec3 pv{-OrbitCamera::kPanLimitX, kBoardThicknessMm, -OrbitCamera::kPanLimitZ};
      for (int i = 0; i < 12; ++i) { c.zoom(-4, &pv, true); settle_camera(c); req(std::abs(c.target.x) <= OrbitCamera::kPanLimitX + 1e-3f && std::abs(c.target.z) <= OrbitCamera::kPanLimitZ + 1e-3f, "pan lim"); } }
    std::cout << "PASS bench3d.camera-zoom\n";
}

// --- 36. top-lighting ---
void test_top_lighting() {
    req(top_lamp_blend(35) == 0 && top_lamp_blend(62) == 0 && top_lamp_blend(84) == 1 && top_lamp_blend(90) == 1 && top_lamp_blend(73) > 0 && top_lamp_blend(73) < 1, "blend");
    float prev = -1; for (float p = 30; p <= 90; p += 1) { const float w = top_lamp_blend(p); req(w >= prev, "mono"); prev = w; }
    const Vec3 sl = normalized({-0.46f, 0.83f, 0.32f}), kl = normalized({-0.58f, 0.72f, 0.38f});
    for (float yaw : {0.0f, 26.0f, 90.0f, 180.0f, 270.0f}) {
        const auto s = key_light_direction(LightingRig::Studio, yaw, 35), k = key_light_direction(LightingRig::KeyShot, yaw, 35);
        req(s.x == sl.x && s.y == sl.y && k.x == kl.x && k.y == kl.y, "hero legacy");
    }
    for (auto rig : {LightingRig::Studio, LightingRig::KeyShot, LightingRig::DarkLab})
        for (float yaw : {0.0f, 90.0f, 180.0f, 270.0f, 45.0f}) {
            const auto l = key_light_direction(rig, yaw, 90); Vec3 r{}, u{}, f{}; OrbitCamera::view_basis(yaw, 90, r, u, f);
            req(dot(l, r) < -0.3f && dot(l, u) > 0.1f && l.y > 0.8f && l.y < 0.95f && approx(length(l), 1, 1e-4f), "plan light");
        }
    const auto qa = quantized_key_light_direction(LightingRig::Studio, 10.01f, 90), qb = quantized_key_light_direction(LightingRig::Studio, 10.05f, 90),
               qc = quantized_key_light_direction(LightingRig::Studio, 10.30f, 90), h0 = quantized_key_light_direction(LightingRig::Studio, 0, 35),
               h1 = quantized_key_light_direction(LightingRig::Studio, 123, 35);
    req(qa.x == qb.x && qa.z == qb.z && !(qa.x == qc.x && qa.z == qc.z) && h0.x == h1.x && h0.z == h1.z, "quant");
    std::cout << "PASS bench3d.top-lighting\n";
}

// --- 37. board-power ---
void test_board_power() {
    SceneInput lit{}; lit.leds_val = 0xFF; lit.leds_x = 1; lit.leds_z = 2; lit.power_good = lit.done_led = lit.eth_link = lit.eth_act = lit.oled_active = lit.has_visual_state = lit.has_pmod_visual = true;
    lit.led_duty.fill(1); lit.led_x_mask = 0xF; lit.led_z_mask = 0x30; lit.led_fault_mask = 0x40; lit.pmod_cards.oled_valid = lit.pmod_cards.oled_display_on = true;
    lit.pmod_cards.ssd_seg_glow.fill(1); lit.switches_val = 0xA5; lit.pmod_pins[3] = {1, vzlab::ipc::PmodPinLevel::kHigh, 0, 200};
    SceneInput off = lit; apply_board_power(off, false, true);
    req(!off.has_pmod_visual && !off.board_power_on && !off.power_good && !off.done_led && off.leds_val == 0 && !off.oled_active &&
            off.switches_val == 0xA5 && !vga_signal_visible(false, true) && vga_signal_visible(true, true) &&
            std::string_view(board_power_status_label(false)) == "Powered off", "power off");
    for (float d : off.led_duty) req(d == 0, "duty 0");
    for (float g : off.pmod_cards.ssd_seg_glow) req(g == 0, "ssd 0");
    SceneInput bt = lit; bt.power_good = false; bt.led_duty[vzlab::ipc::kBoardLedPower] = 0; apply_board_power(bt, true, false);
    req(bt.board_power_on && bt.power_good && !bt.done_led && bt.led_duty[vzlab::ipc::kBoardLedDone] == 0, "booting");
    BoardBootSequence b; req(b.done_ready() && !b.active(), "b0"); b.begin(false); b.step(0.59f); req(!b.done_ready(), "590ms");
    b.step(0.02f); req(b.done_ready() && !b.active(), "610ms"); b.begin(true); req(b.done_ready(), "det");
    BenchScene sc; const Rect vp{0, 44, 960, 640}; const PartSpec* sw8 = find_part_by_id(kPartIdPowerSwitch);
    auto sx = [&](const SceneFrame& f) { for (const auto& d : f.dynamic_parts) if (d.part_id == kPartIdPowerSwitch) return d.model.at(0, 3); req(false, "sw8"); return 0.0f; };
    SceneInput in{}; in.done_led = true; SceneFrame fr{};
    for (int i = 0; i < 60; ++i) fr = sc.step(in, vp, 0.016f, false);
    req(approx(sx(fr), sw8->center_mm.x - 1.65f, 0.05f) && fr.leds[kEmissivePower].intensity > 0.9f, "ON");
    SceneInput oi = in; apply_board_power(oi, false, true);
    for (int i = 0; i < 90; ++i) fr = sc.step(oi, vp, 0.016f, false);
    req(approx(sx(fr), sw8->center_mm.x + 1.65f, 0.05f) && fr.leds[kEmissivePower].intensity == 0, "OFF");
    for (int i = 0; i < 90; ++i) fr = sc.step(in, vp, 0.016f, false);
    req(approx(sx(fr), sw8->center_mm.x - 1.65f, 0.05f), "back ON");
    std::cout << "PASS bench3d.board-power\n";
}

// --- 38. overlay-zorder ---
void test_overlay_zorder() {
    for (const HudRect& sr : {HudRect::from_size(0, 44, 1440, 856), HudRect::from_size(0, 44, 880, 676)}) {
        HudRegionAllocator al(sr, 10);
        const HudRect dock = HudRect::from_size(sr.x0 + 12, sr.y1 - 52, 470, 40), toast = HudRect::from_size(sr.x1 - 340, sr.y1 - 52, 326, 36),
                      hint = HudRect::from_size(sr.x1 - 540, sr.y1 - 96, 526, 28), telem = HudRect::from_size(sr.x1 - 420, sr.y0 + 12, 406, 28);
        for (const auto& r : {dock, toast, hint, telem, HudRect{}}) al.reserve(r);
        req(al.reserved().size() == 4u, "4 reserved");
        int pl = 0, tot = 0;
        for (float ay = sr.y0; ay <= sr.y1; ay += 37) for (float ax = sr.x0; ax <= sr.x1; ax += 53) for (float j : {0.0f, 9.0f, -14.0f}) {
            ++tot; const HudPoint a{ax, ay}, c{ax + j, ay + j * 0.5f};
            if (const auto cd = al.place_card(280, 96, a, c)) {
                ++pl; req(!al.overlaps_reserved(*cd) && cd->x0 >= sr.x0 && cd->x1 <= sr.x1 && cd->y0 >= sr.y0 && cd->y1 <= sr.y1 &&
                          approx(cd->width(), 280) && !cd->contains(c.x, c.y) && !cd->contains(a.x, a.y), "card");
            }
        }
        req(pl * 100 >= tot * 95, "95% placed");
    }
    HudRegionAllocator tiny(HudRect::from_size(0, 0, 100, 80), 10);
    req(!tiny.place_card(300, 90, {50, 40}, {50, 40}) && !tiny.place_card(0, 0, {50, 40}, {50, 40}), "drop");
    HudRegionAllocator a(HudRect::from_size(0, 0, 800, 600), 10);
    const auto fc = a.place_card(200, 80, {300, 300}, {300, 300}); req(fc.has_value(), "free");
    a.reserve(*fc); const auto mv = a.place_card(200, 80, {300, 300}, {300, 300});
    req(mv && !mv->overlaps(*fc), "moved");
    std::cout << "PASS bench3d.overlay-zorder\n";
}
} // namespace

int sc_main(int argc, char** argv) {
    try {
        std::string sel, ctl, wrk;
        for (int i = 1; i < argc; ++i) {
            const std::string_view a = argv[i];
            if (a == "--case" && i + 1 < argc) sel = argv[++i];
            else if (a == "--vzlabctl" && i + 1 < argc) ctl = argv[++i];
            else if (a == "--worker" && i + 1 < argc) wrk = argv[++i];
            else sel = argv[i];
        }
        if (sel == "--board-visual-ipc") sel = "board-visual-ipc";
        struct Entry { std::string_view name; std::function<void()> fn; };
        const std::vector<Entry> cases{
            {"board-model", test_board_model}, {"meshgen-golden", test_meshgen_golden}, {"silkscreen-golden", test_silkscreen_golden},
            {"scene-picking", test_scene_picking}, {"workbench-layout", test_workbench_layout}, {"deck-layout", test_deck_layout},
            {"analyzer-lanes", test_analyzer_lanes}, {"theme-contrast", test_theme_contrast}, {"scope-truth", test_scope_truth},
            {"display-metrics", test_display_metrics}, {"studio-settings", test_studio_settings}, {"project-launcher", test_project_launcher},
            {"board-visual-ipc", test_board_visual_ipc}, {"probe-mask-sync", test_probe_mask_sync}, {"png-writer", test_png_writer},
            {"onboarding-state", test_onboarding_state}, {"workspace3d", test_workspace3d}, {"pmod-cards-geometry", test_pmod_cards_geometry},
            {"ipc-v12-live-worker", [&] { test_ipc_v12_live_worker(ctl, wrk); }}, {"pmod-mux-live-worker", [&] { test_pmod_mux_live_worker(ctl, wrk); }},
            {"pmod-card-runtime", test_pmod_card_runtime}, {"pmod-cards-live-worker", [&] { test_pmod_cards_live_worker(ctl, wrk); }},
            {"cli", test_cli}, {"top-bar-plan", test_top_bar_plan}, {"keymap-uniqueness", test_keymap_uniqueness},
            {"board-framing", test_board_framing}, {"vga-caps-gating", test_vga_caps_gating}, {"vga-attach-timeout", test_vga_attach_timeout},
            {"vga-attach-rejected", test_vga_attach_rejected}, {"ar-label-layout", test_ar_label_layout}, {"rtl-bindings", test_rtl_bindings},
            {"highlight-bus", test_highlight_bus}, {"slow-motion", test_slow_motion}, {"input-markers", test_input_markers},
            {"camera-zoom", test_camera_zoom}, {"top-lighting", test_top_lighting}, {"board-power", test_board_power},
            {"overlay-zorder", test_overlay_zorder},
        };
        bool matched = false;
        for (const auto& c : cases) {
            if (sel.empty() || sel == c.name) { matched = true; c.fn(); }
        }
        if (!sel.empty() && !matched) { std::cerr << "Unknown test case: " << sel << "\n"; return 2; }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "FAIL: " << ex.what() << "\n";
        return 1;
    }
}
