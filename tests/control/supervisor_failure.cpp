#include "control/supervisor.cpp"
#include <cstdlib>
#include <fstream>

namespace vzlab::control {
namespace {
void check(bool v, const char* w) { if (!v) throw Error(std::string("ASSERT ") + w); }
struct SupervisorTest {
    static void run(const std::filesystem::path& path, Op op) {
        ArmConfig cfg; cfg.enabled = true;
        Supervisor host(path, "unused-worker", "unused-model", cfg);
        host.generation_ = generation(); host.shared_ = create_shared(host.generation_, 1);
        host.snapshot_.generation = host.generation_; host.snapshot_.mode = 1;
        host.pid_ = fork(); check(host.pid_ >= 0, "owned worker child");
        if (!host.pid_) { sigset_t e; sigemptyset(&e); sigprocmask(SIG_SETMASK, &e, nullptr); for (;;) ::pause(); }
        const auto child = host.pid_;
        host.pidfd_ = Fd(static_cast<int>(syscall(SYS_pidfd_open, child, 0))); check(bool(host.pidfd_), "child pidfd");
        std::array<Fd, 2> ctls;
        for (size_t n = 0; n < 2; ++n) {
            int s[2]; check(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, s), "socketpair");
            Peer peer; peer.socket = Fd(s[0]); peer.shared = create_shared(host.generation_, 2); peer.pending = 1;
            host.peers_[n] = std::move(peer); ctls[n] = Fd(s[1]); host.pending_[n] = Pending{n + 1, 100 + n, n, Op::inputs};
        }
        Message q; q.kind = Kind::accepted; q.request_id = 100; q.generation = host.generation_;
        host.peers_[0]->output.push_back(q); ctls[0] = Fd{};
        Message req; req.op = op; req.generation = host.generation_; req.request_id = 200;
        check(!host.handle(0, req), "failed control keeps supervisor alive");
        check(!host.peers_[0] && bool(host.peers_[1]), "disconnected closed, survivor retained");
        check(host.pid_ == -1 && host.snapshot_.state == State::exited && !std::filesystem::exists("/proc/" + std::to_string(child)), "child reaped");
        check(!load(host.shared_.region().alive) && std::none_of(host.pending_.begin(), host.pending_.end(), [](auto& p) { return bool(p); }) && host.peers_[1]->pending == 0, "reconciled");
        Message loss; check(receive(ctls[1].value, loss) && loss.kind == Kind::session_lost && loss.status == Status::lost && loss.request_id == 101, "loss identity");
        host.lose_clients("repeat loss must not duplicate outcomes", false);
        check(!receive(ctls[1].value, loss), "exactly one loss");
        req.op = Op::status; req.request_id = 201; check(!host.handle(1, req), "survivor usable");
        check(receive(ctls[1].value, loss) && loss.kind == Kind::completed && loss.request_id == 201 && loss.status == Status::lost, "status after failure");
        std::cout << "PASS disconnected failed " << (op == Op::pause ? "pause" : "resume") << " production loss reconciliation; survivor usable; pending outcome once\n";
    }
};
} // namespace
} // namespace vzlab::control
int main(int argc, char** argv) {
    const auto root = std::getenv("VZLAB_CONTROL_TEST_ROOT");
    std::string name = ((root ? std::filesystem::path(root) : std::filesystem::path("/tmp")) / "vzcontrol-XXXXXX").string();
    const auto dir = mkdtemp(name.data()); if (!dir) return 2;
    try {
        if (argc != 2 || (std::string(argv[1]) != "pause" && std::string(argv[1]) != "resume")) throw vzlab::ipc::Error("pause or resume required");
        vzlab::control::SupervisorTest::run(std::filesystem::path(dir) / "control", std::string(argv[1]) == "pause" ? vzlab::ipc::Op::pause : vzlab::ipc::Op::resume);
        std::filesystem::remove_all(dir); return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; std::filesystem::remove_all(dir); return 1; }
}
