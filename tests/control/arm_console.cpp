#include "ipc/transport.hpp"
#include <filesystem>
#include <string>
#ifdef VZLAB_REVIEWED_PRIVATE_ACCESS
#define private public
#endif
#include "control/arm_pair.hpp"
#ifdef VZLAB_REVIEWED_PRIVATE_ACCESS
#undef private
#endif
#include <fcntl.h>
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>

namespace vzlab::control {
struct ArmConsoleTest {
    static void check(bool ok, const char* msg) { if (!ok) throw ipc::Error(std::string("ASSERT ") + msg); }
    static ipc::Fd make_pipe(ArmPair& pair) {
        int fds[2]; check(!pipe2(fds, O_NONBLOCK | O_CLOEXEC), "nonblocking UART pipe");
        pair.uart_ = ipc::Fd(fds[0]); return ipc::Fd(fds[1]);
    }
    static void write_all(int fd, std::string_view s) { check(write(fd, s.data(), s.size()) == ssize_t(s.size()), "pipe write"); }
    static void run(const std::string& mode, const std::filesystem::path& build, const std::filesystem::path& root) {
        ArmConfig cfg; cfg.linux_profile = true; ArmPair pair(cfg);
        ipc::Fd writer = make_pipe(pair);
        auto feed = [&](std::string_view s) { write_all(writer.value, s); pair.collect(); };
        const std::string pass = "VZLAB PASS LINUX-UIO {\"result\":\"PASS\"}\n";
        const std::string fail = "VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"monitor_gpio\"}\n";
        if (mode == "burst") {
            feed(pass); feed("VZLAB FAIL LIN");
            auto burst = fail.substr(14); burst.resize(2048, 'p'); feed(burst);
            check(pair.guest_diagnostic().find("monitor_gpio") != std::string::npos, "split failure survives eviction");
            const auto failure = pair.guest_diagnostic();
            for (unsigned n = 0; n < 128; ++n) feed(std::string(2048, 'q'));
            feed(pass); check(pair.guest_diagnostic() == failure, "failure sticky");
            check(pair.uart().size() <= 2048 && pair.guest_diagnostic().size() <= 170, "bounded");
        } else if (mode == "split-markers") {
            for (const auto& [rec, exp] : std::array<std::pair<std::string, const char*>, 3>{
                     {{pass, "PASS"}, {fail, "monitor_gpio"}, {"Kernel panic - not syncing: fixture_failure\n", "fixture_failure"}}}) {
                for (size_t cut = 1; cut < rec.size(); ++cut) {
                    ArmPair s(cfg); auto out = make_pipe(s);
                    write_all(out.value, rec.substr(0, cut)); s.collect();
                    write_all(out.value, rec.substr(cut)); s.collect();
                    check(s.guest_diagnostic().find(exp) != std::string::npos, "split partition");
                }
                for (size_t pre : {511u, 1023u, 2047u}) {
                    ArmPair s(cfg); auto out = make_pipe(s);
                    write_all(out.value, std::string(pre, 'x') + rec); s.collect(); s.collect();
                    check(s.guest_diagnostic().find(exp) != std::string::npos, "read boundary");
                }
            }
        } else if (mode == "sticky") {
            feed(pass); feed("Kernel pa"); feed("nic - not syncing: actionable_panic\n" + std::string(1900, 'x'));
            check(pair.guest_diagnostic().find("actionable_panic") != std::string::npos, "panic supersedes PASS");
            const auto panic = pair.guest_diagnostic(); feed(pass + fail); check(pair.guest_diagnostic() == panic, "panic sticky");
            ArmPair s(cfg); auto out = make_pipe(s); auto burst = pass + fail + "Kernel panic - later\n"; burst.resize(2048, 'x');
            write_all(out.value, burst); s.collect(); check(s.guest_diagnostic().find("monitor_gpio") != std::string::npos, "first failure retained");
        } else if (mode == "generation-reset") {
            feed(fail); check(pair.guest_diagnostic().find("monitor_gpio") != std::string::npos, "initial failure");
            pair.config_.qemu = root / ".deps/phase2a/install/qemu/bin/qemu-system-aarch64";
            pair.config_.firmware = build / "linux_generated/boot.elf"; pair.config_.hardware = build / "linux_generated/hardware.dtb";
            pair.config_.kernel = root / ".deps/phase2b/install/Image"; pair.config_.guest_dtb = build / "linux_generated/guest.dtb";
            pair.config_.initramfs = build / "linux_generated/initramfs.cpio.gz";
            auto tr = pair.start(123); check(pair.guest_diagnostic().empty() && pair.uart().empty(), "new gen clears state");
            pair.stop(); writer = make_pipe(pair); feed(pass); check(pair.guest_diagnostic().starts_with("VZLAB PASS"), "fresh PASS");
            feed("VZLAB FAIL LIN"); tr = pair.start(124); pair.stop(); writer = make_pipe(pair);
            feed("UX-UIO {\"assertion\":\"stale\"}\n"); check(pair.guest_diagnostic().empty(), "clears partial marker");
            feed("VZLAB FAIL LINUX-UIO " + std::string(1000, 'a') + "\n"); check(pair.guest_diagnostic().size() == 170, "bounded diag");
        } else if (mode == "resume-confirmation") {
            auto resume = [](const std::string& before, const std::string& answer) {
                int fds[2]; check(!socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds), "QMP socketpair");
                ArmPair s(ArmConfig{}); s.qmp_ = ipc::Fd(fds[0]); ipc::Fd qemu(fds[1]);
                const pid_t peer = fork(); check(peer >= 0, "fork");
                if (peer == 0) {
                    std::string req; char c;
                    while (req.find('\n') == std::string::npos) if (read(qemu.value, &c, 1) == 1) req += c; else usleep(500);
                    (void)!write(qemu.value, answer.data(), answer.size()); for (;;) ::pause();
                }
                if (!before.empty()) write_all(qemu.value, before);
                s.pid_ = peer;
                try { s.resume(); } catch (const ipc::Error&) { return false; }
                return s.input_running_;
            };
            const std::string ev = "{\"timestamp\": {\"seconds\": 1, \"microseconds\": 2}, \"event\": \"RESUME\"}\r\n";
            check(resume("", ev), "RESUME confirms held-back return");
            check(resume("", ev + "{\"return\": {}, \"id\": 1}\r\n"), "ordinary cont");
            check(!resume("", "{\"error\": {\"class\": \"GenericError\"}, \"id\": 1}\r\n"), "rejected cont");
            check(!resume(ev, ""), "stale RESUME rejected");
        } else throw ipc::Error("unknown console fixture");
        std::cout << "PASS production console " << mode << '\n';
    }
};
} // namespace vzlab::control
int main(int argc, char** argv) {
    try { if (argc != 4) throw vzlab::ipc::Error("case build root required"); vzlab::control::ArmConsoleTest::run(argv[1], argv[2], argv[3]); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
