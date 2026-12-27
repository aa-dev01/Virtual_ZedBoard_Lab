#include "control/arm_pair.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;

namespace vzlab::control {
using namespace ipc;
namespace {
Fd connect_stream(const std::filesystem::path& path, int timeout_ms, pid_t pid) {
    const auto end = monotonic_ns() + uint64_t(timeout_ms) * 1000000;
    do {
        Fd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
        sockaddr_un addr{}; addr.sun_family = AF_UNIX;
        if (path.string().size() >= sizeof(addr.sun_path)) throw Error("ARM runtime socket path too long");
        std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path.c_str());
        if (::connect(fd.value, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) return fd;
        if (kill(pid, 0) < 0) break;
        poll(nullptr, 0, 5);
    } while (monotonic_ns() < end);
    throw Error("QEMU setup socket unavailable: " + path.string());
}
}
Fd ArmPair::start(uint64_t generation) {
    stop(); reset_console();
    try {
        char name[] = "/tmp/vzarm-XXXXXX";
        char* dir = mkdtemp(name); if (!dir) throw Error("ARM runtime directory creation failed");
        runtime_ = dir;
        if (!config_.evidence.empty()) { evidence_ = config_.evidence / std::to_string(generation); std::filesystem::create_directories(evidence_); }
        ipc::Fd input_read;
        if (config_.uart_pty) {
            terminal_.start(runtime_, generation);
            int ip[2]; if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ip)) throw Error("UART input socketpair failed");
            input_ = Fd(ip[0]); input_read = Fd(ip[1]);
            int sz = 8192; if (setsockopt(input_.value, SOL_SOCKET, SO_SNDBUF, &sz, sizeof(sz))) throw Error("UART input capacity setup failed");
        }
        input_running_ = loss_reported_ = false;
        int up[2], ep[2];
        if (pipe2(up, O_CLOEXEC | O_NONBLOCK)) throw Error("ARM UART pipe failed");
        Fd ur(up[0]), uw(up[1]);
        if (pipe2(ep, O_CLOEXEC | O_NONBLOCK)) throw Error("ARM diagnostic pipe failed");
        Fd er(ep[0]), ew(ep[1]);
        std::vector<std::string> args{config_.qemu.string(), "-M", "arm-generic-fdt,linux=off,ignore-mem-tx-failures=off",
            "-smp", std::to_string(cpus()), "-m", "128M", "-hw-dtb", config_.hardware.string(), "-kernel", config_.firmware.string(),
            "-display", "none", "-serial", "stdio", "-monitor", "none", "-nic", "none",
            "-machine-path", runtime_.string(), "-sync-quantum", "1000", "-icount", "shift=0,align=off,sleep=off", "-S",
            "-qmp", "unix:" + (runtime_ / "qmp").string() + ",server=on,wait=off",
            "-gdb", "unix:" + (runtime_ / "gdb").string() + ",server=on,wait=off",
            "-global", "xilinx-zynq_slcr.vzlab-fixed-fclk=on"};
        if (config_.smp_profile) args.insert(args.end(), {"-accel", "tcg,thread=single"});
        if (config_.linux_profile) {
            for (const auto& [file, addr] : std::array<std::pair<std::filesystem::path, const char*>, 3>{
                     {{config_.kernel, "0x00008000"}, {config_.initramfs, "0x04000000"}, {config_.guest_dtb, "0x06000000"}}}) {
                if (file.string().find(',') != std::string::npos) throw Error("Linux image path cannot contain QEMU option separator");
                args.insert(args.end(), {"-device", "loader,file=" + file.string() + ",addr=" + addr + ",force-raw=on"});
            }
        }
        std::vector<char*> raw; for (auto& a : args) raw.push_back(a.data()); raw.push_back(nullptr);
        posix_spawn_file_actions_t act; posix_spawn_file_actions_init(&act);
        posix_spawn_file_actions_adddup2(&act, uw.value, STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&act, ew.value, STDERR_FILENO);
        if (input_read) posix_spawn_file_actions_adddup2(&act, input_read.value, STDIN_FILENO);
        else posix_spawn_file_actions_addopen(&act, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        posix_spawnattr_t attr; posix_spawnattr_init(&attr); sigset_t empty; sigemptyset(&empty);
        posix_spawnattr_setsigmask(&attr, &empty); posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK);
        std::vector<std::string> env_s;
        for (char** e = environ; *e; ++e) if (!std::string_view(*e).starts_with("VZLAB_IRQ_TRACE=")) env_s.emplace_back(*e);
        if (!evidence_.empty()) env_s.emplace_back("VZLAB_IRQ_TRACE=1");
        std::vector<char*> env; for (auto& e : env_s) env.push_back(e.data()); env.push_back(nullptr);
        const int rc = posix_spawn(&pid_, config_.qemu.c_str(), &act, &attr, raw.data(), env.data());
        posix_spawnattr_destroy(&attr); posix_spawn_file_actions_destroy(&act);
        if (rc) { pid_ = -1; throw Error("QEMU spawn failed: " + std::to_string(rc)); }
        uart_ = std::move(ur); error_ = std::move(er); pending_.clear(); captured_ = captured_uart_ = 0; boot_started_ = false;
        pidfd_ = Fd(static_cast<int>(syscall(SYS_pidfd_open, pid_, 0))); if (!pidfd_) throw Error("QEMU pidfd unavailable");
        std::cout << "qemu_started pid=" << pid_ << " generation=" << generation << " gdb=" << (runtime_ / "gdb") << std::endl;
        if (!evidence_.empty()) { std::ofstream f(evidence_ / "qemu-command.txt"); for (const auto& a : args) f << a << '\n'; }
        return connect_stream(runtime_ / "qemu-rport-_amba_cosim@0", 3000, pid_);
    } catch (...) { stop(); throw; }
}
std::string ArmPair::line(int timeout_ms) {
    const auto end = monotonic_ns() + uint64_t(timeout_ms) * 1000000;
    for (;;) {
        if (auto pos = pending_.find('\n'); pos != std::string::npos) { auto s = pending_.substr(0, pos); pending_.erase(0, pos + 1); return s; }
        if (pending_.size() > 16384) throw Error("QMP record exceeds supported bound");
        if (monotonic_ns() >= end) throw Error("QMP response deadline: control is not confirmed");
        pollfd p{qmp_.value, POLLIN, 0}; poll(&p, 1, 5); collect();
        char buf[2048]; const auto n = read(qmp_.value, buf, sizeof(buf));
        if (n > 0) pending_.append(buf, size_t(n));
        else if (n == 0) throw Error("QMP disconnected");
        else if (errno != EAGAIN && errno != EINTR) throw Error("QMP read failed");
    }
}
std::string ArmPair::command(const char* op, std::string_view confirming_event) {
    if (!confirming_event.empty()) { char stale[2048]; while (read(qmp_.value, stale, sizeof(stale)) > 0) {} pending_.clear(); }
    const std::string event = confirming_event.empty() ? std::string() : "\"event\": \"" + std::string(confirming_event) + "\"";
    const auto id = std::to_string(next_id_++);
    const std::string req = "{\"execute\":\"" + std::string(op) + "\",\"id\":" + id + "}\r\n";
    if (send(qmp_.value, req.data(), req.size(), MSG_NOSIGNAL) != ssize_t(req.size())) throw Error("QMP command admission failed");
    std::cout << "qmp_request " << op << " id=" << id << std::endl;
    const auto end = monotonic_ns() + 500000000;
    do {
        auto r = line(500); std::cout << "qmp_response " << r << std::endl;
        if (!event.empty() && r.find(event) != std::string::npos) return r;
        if (r.find("\"return\"") != std::string::npos || r.find("\"error\"") != std::string::npos) {
            auto pos = r.find("\"id\""); if (pos == std::string::npos) throw Error("QMP outcome has no identity");
            pos = r.find(':', pos); if (pos == std::string::npos) throw Error("QMP malformed identity");
            while (++pos < r.size() && std::isspace(static_cast<unsigned char>(r[pos]))) {}
            uint64_t ret{}; const auto p = std::from_chars(r.data() + pos, r.data() + r.size(), ret);
            if (p.ec != std::errc{} || ret != next_id_ - 1) throw Error("QMP stale outcome identity");
        }
        if (r.find("\"error\"") != std::string::npos) throw Error("QMP rejected " + std::string(op) + ": " + r);
        if (r.find("\"return\"") != std::string::npos) return r;
    } while (monotonic_ns() < end);
    throw Error("QMP completion deadline");
}
void ArmPair::ready() {
    qmp_ = connect_stream(runtime_ / "qmp", 3000, pid_);
    if (line(3000).find("\"QMP\"") == std::string::npos) throw Error("bad QMP greeting");
    command("qmp_capabilities");
    if (config_.smp_profile) {
        const auto cpus = command("query-cpus-fast");
        size_t cnt = 0, pos = 0; while ((pos = cpus.find("\"cpu-index\"", pos)) != std::string::npos) { ++cnt; pos += 11; }
        if (cnt != 2) throw Error("SMP QEMU CPU count mismatch: expected 2");
    }
    pause();
}
void ArmPair::pause() {
    input_running_ = false;
    if (pid_ <= 0 || kill(pid_, SIGSTOP)) throw Error("QEMU process-stop request failed");
    const auto end = monotonic_ns() + 200000000;
    do {
        int st{};
        if (waitpid(pid_, &st, WNOHANG | WUNTRACED) == pid_) {
            if (WIFSTOPPED(st)) return;
            pid_ = -1; throw Error("QEMU exited before pause could be established");
        }
        std::ifstream s("/proc/" + std::to_string(pid_) + "/status");
        for (std::string l; std::getline(s, l);) if (l.starts_with("State:") && l.find("T (stopped)") != std::string::npos) return;
        poll(nullptr, 0, 1);
    } while (monotonic_ns() < end);
    throw Error("QEMU stop deadline; platform pause is not confirmed");
}
void ArmPair::resume() {
    if (pid_ <= 0 || kill(pid_, SIGCONT)) throw Error("QEMU process resume failed");
    if (!boot_started_) { command("cont", "RESUME"); boot_started_ = true; }
    input_running_ = true;
}
void ArmPair::reset_console() { uart_tail_.clear(); error_tail_.clear(); verdict_.clear(); console_scan_.clear(); verdict_failed_ = verdict_open_ = false; }
void ArmPair::console_bytes(const char* bytes, size_t count) {
    if (!config_.linux_profile) return;
    constexpr std::string_view pass_uio = "VZLAB PASS LINUX-UIO", fail_uio = "VZLAB FAIL LINUX-UIO",
                               pass_gem = "VZLAB PASS GEM-LINUX", fail_gem = "VZLAB FAIL GEM-LINUX", panic = "Kernel panic";
    for (size_t n = 0; n < count; ++n) {
        const auto c = static_cast<unsigned char>(bytes[n]);
        if (verdict_open_) {
            if (c == '\r' || c == '\n') verdict_open_ = false;
            else if (verdict_.size() < 170) verdict_ += (c >= 32 && c < 127) ? char(c) : '?';
            if (verdict_.size() == 170) verdict_open_ = false;
        }
        console_scan_ += char(c);
        if (console_scan_.size() > fail_uio.size()) console_scan_.erase(0, console_scan_.size() - fail_uio.size());
        if (!verdict_failed_ && (console_scan_.ends_with(fail_uio) || console_scan_.ends_with(fail_gem) || console_scan_.ends_with(panic))) {
            verdict_ = console_scan_.ends_with(fail_uio) ? std::string(fail_uio)
                     : console_scan_.ends_with(fail_gem) ? std::string(fail_gem) : ("VZLAB FAIL LINUX-UIO: " + std::string(panic));
            verdict_failed_ = verdict_open_ = true;
        } else if (!verdict_failed_ && (console_scan_.ends_with(pass_uio) || console_scan_.ends_with(pass_gem))) {
            verdict_ = console_scan_.ends_with(pass_gem) ? std::string(pass_gem) : std::string(pass_uio);
            verdict_open_ = true;
        }
    }
}
void ArmPair::collect() {
    auto drain = [&](Fd& fd, std::string& tail, const char* name, bool console) {
        if (!fd) return;
        char buf[512];
        for (unsigned b = 0; b < 4; ++b) {
            const auto n = read(fd.value, buf, sizeof(buf));
            if (n <= 0) { if (!n) fd = Fd{}; break; }
            if (console) { console_bytes(buf, size_t(n)); terminal_.observe(buf, size_t(n)); }
            tail.append(buf, size_t(n)); if (tail.size() > 2048) tail.erase(0, tail.size() - 2048);
            auto& cap = console ? captured_uart_ : captured_;
            if (!evidence_.empty() && cap < 1048576) {
                std::ofstream f(evidence_ / name, std::ios::app);
                const auto len = std::min(size_t(n), 1048576 - cap); f.write(buf, ssize_t(len)); cap += len;
                if (cap == 1048576) std::cout << "UART evidence quota reached for " << name << "; stream observation continues independently" << std::endl;
            }
        }
    };
    drain(uart_, uart_tail_, "uart.log", true); drain(error_, error_tail_, "qemu.log", false);
    terminal_.service(input_.value, input_running_);
    if (terminal_.status().output_dropped && !loss_reported_) {
        std::cout << "uart_mirror_overflow: output dropped; inspect UART counters" << std::endl; loss_reported_ = true;
    }
}
void ArmPair::stop() noexcept {
    if (pid_ > 0) {
        kill(pid_, SIGTERM); kill(pid_, SIGCONT);
        if (!pidfd_ || !ipc::wait(pidfd_.value, 200)) kill(pid_, SIGKILL);
        int st{}; while (waitpid(pid_, &st, 0) < 0 && errno == EINTR) {}
        collect(); std::cout << "qemu_reaped pid=" << pid_ << " wait_status=" << st << std::endl;
    }
    terminal_.stop(); input_ = Fd{}; input_running_ = false;
    pid_ = -1; pidfd_ = Fd{}; qmp_ = Fd{}; uart_ = Fd{}; error_ = Fd{};
    if (!runtime_.empty()) { std::error_code ec; std::filesystem::remove_all(runtime_, ec); runtime_.clear(); }
}
}
