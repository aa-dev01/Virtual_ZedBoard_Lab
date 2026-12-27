// PR #29 regression: supervisor relays analyzer status before delivering command acks.
#include "control/supervisor.cpp"
#include <atomic>
#include <cstdlib>
#include <thread>

namespace vzlab::control {
namespace {
void check(bool v, const char* w) { if (!v) throw Error(std::string("ASSERT ") + w); }

struct Obs { int ctl{-1}; unsigned deliv{0}; bool ack_rx{false}, st_found{false}; Message ack{}; AnalyzerStatus st{}; } obs;

struct SupervisorTest {
    static void on_ack(Supervisor& h, size_t n) {
        ++obs.deliv; obs.ack_rx = receive(obs.ctl, obs.ack);
        obs.st_found = latest_analyzer_status(h.peers_[n]->shared.region(), h.generation_, obs.st);
    }
    static void w_status(Supervisor& h, uint64_t seq, uint32_t net) {
        AnalyzerStatus st{}; st.state = AnalyzerState::armed; st.status_seq = seq; st.active_config.net_id = net;
        publish_analyzer_status(h.shared_.region(), st);
    }
    static void w_ack(Supervisor& h, uint64_t cid, uint64_t rid, uint64_t req_seq) {
        Message a{}; a.kind = Kind::completed; a.status = Status::ok; a.generation = h.generation_; a.command_id = cid; a.extra = req_seq;
        check(push(h.shared_.region().acks, a), "ack cap");
        h.pending_[cid - 1] = Pending{cid, rid, 0, Op::analyzer_configure}; ++h.peers_[0]->pending;
    }
    static void collect(Supervisor& h) { obs = Obs{obs.ctl}; h.collect(); }

    static void run(const std::filesystem::path& path) {
        Supervisor h(path, "unused-worker", "unused-model", ArmConfig{});
        h.generation_ = generation(); h.shared_ = create_shared(h.generation_, 1); h.snapshot_.generation = h.generation_;
        h.pid_ = fork(); check(h.pid_ >= 0, "fork");
        if (!h.pid_) { sigset_t e; sigemptyset(&e); sigprocmask(SIG_SETMASK, &e, nullptr); for (;;) ::pause(); }
        h.pidfd_ = Fd(int(syscall(SYS_pidfd_open, h.pid_, 0))); check(bool(h.pidfd_), "pidfd");
        int sp[2]; check(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sp), "sp");
        Peer p0; p0.socket = Fd(sp[0]); p0.shared = create_shared(h.generation_, 2);
        h.peers_[0] = std::move(p0); Fd ctl(sp[1]); obs.ctl = ctl.value; h.ack_delivered_hook_ = &SupervisorTest::on_ack;
        AnalyzerStatus dr{};

        // 0. Unstable slot stop/retry, clear+refill, overrun resync
        auto &src = h.shared_.region(), &dst = h.peers_[0]->shared.region();
        auto emit = [&](uint64_t t) { EventSlot e{}; e.time_ps = t; append_analyzer_event(src, e); };
        emit(1); emit(2); emit(3);
        auto ws = std::atomic_ref<uint64_t>(src.analyzer.events[1].write_seq);
        ws.store(3); collect(h); check(load(dst.analyzer.write_cursor) == 1, "stop unstable");
        ws.store(4); collect(h); check(load(dst.analyzer.write_cursor) == 3, "retry missing");
        clear_analyzer_events(src); emit(4); emit(5); collect(h);
        std::vector<EventSlot> hist;
        check(read_analyzer_events(dst, hist, analyzer_capacity) == 2 && hist.front().time_ps == 4 && hist.back().time_ps == 5, "clear+refill");
        for (uint64_t i = 0; i <= analyzer_capacity; ++i) emit(6 + i);
        collect(h);
        check(read_analyzer_events(dst, hist, analyzer_capacity) == analyzer_capacity && hist.front().time_ps == 7, "overrun");

        // 1. Status + ack in one collect pass
        w_status(h, 5, 11); w_ack(h, 1, 100, 5); collect(h);
        check(obs.deliv == 1 && obs.ack_rx && obs.ack.request_id == 100 && obs.ack.extra == 0 && obs.st_found && obs.st.status_seq == 5 && obs.st.active_config.net_id == 11, "1");

        // 2. Idle worker, pre-relayed status
        w_status(h, 6, 12); collect(h);
        check(obs.deliv == 0 && latest_analyzer_status(dst, h.generation_, dr) && dr.status_seq == 6, "2a");
        w_ack(h, 2, 101, 6); collect(h);
        check(obs.deliv == 1 && obs.ack_rx && obs.ack.request_id == 101 && !obs.st_found, "2b");

        // 3. Held ack while required status slot is writing; 3b. unrelated writing slot doesn't block
        auto& sl0 = src.analyzer.status_slots[0];
        check(claim(sl0.ownership, free_slot, writing), "3 pin");
        w_ack(h, 3, 102, 7); const uint64_t t0 = monotonic_ns(); collect(h);
        Message prem{};
        check(monotonic_ns() - t0 < 50'000'000u && obs.deliv == 0 && h.peers_[0]->held_acks.size() == 1 && !receive(ctl.value, prem), "3 held");
        AnalyzerStatus late{}; late.state = AnalyzerState::armed; late.status_seq = 7; late.active_config.net_id = 13;
        sl0.value = late; store(sl0.ownership, ready); collect(h);
        check(obs.deliv == 1 && obs.ack_rx && obs.ack.request_id == 102 && obs.st_found && obs.st.status_seq == 7 && h.peers_[0]->held_acks.empty(), "3 rel");

        check(claim(sl0.ownership, free_slot, writing), "3b pin");
        w_ack(h, 4, 103, 7); const uint64_t t1 = monotonic_ns(); collect(h);
        check(monotonic_ns() - t1 < 50'000'000u && obs.deliv == 1 && obs.ack.request_id == 103 && !obs.st_found, "3b");
        store(sl0.ownership, free_slot);

        // 4. Slot replacement policy (free first, else oldest ready, never sole newest) + 4d end-to-end
        {
            const uint64_t sg = generation(); Shared s = create_shared(sg, 1); auto& sl = s.region().analyzer.status_slots;
            auto mk = [](uint64_t q) { AnalyzerStatus a{}; a.state = AnalyzerState::armed; a.status_seq = q; return a; };
            publish_analyzer_status(s.region(), mk(10)); publish_analyzer_status(s.region(), mk(11));
            check(sl[0].value.status_seq == 10 && sl[1].value.status_seq == 11 && load(sl[2].ownership) == free_slot, "4a");
            publish_analyzer_status(s.region(), mk(12)); publish_analyzer_status(s.region(), mk(13));
            check(sl[0].value.status_seq == 13 && sl[1].value.status_seq == 11 && sl[2].value.status_seq == 12, "4b");
            check(claim(sl[1].ownership, ready, reading), "4c claim");
            publish_analyzer_status(s.region(), mk(14));
            check(sl[2].value.status_seq == 14 && sl[0].value.status_seq == 13 && load(sl[1].ownership) == reading, "4c");
            store(sl[1].ownership, free_slot);
            AnalyzerStatus o{}; check(latest_analyzer_status(s.region(), sg, o) && o.status_seq == 14, "4c latest");
        }
        w_status(h, 20, 40); w_status(h, 21, 41); w_ack(h, 5, 104, 21);
        auto& sl2 = src.analyzer.status_slots[2]; check(claim(sl2.ownership, free_slot, writing), "4d pin");
        collect(h); check(obs.deliv == 1 && obs.ack.request_id == 104 && obs.st_found && obs.st.status_seq == 21, "4d");
        store(sl2.ownership, free_slot);

        // 5. 2-thread SPSC concurrency stress (8,000 pubs / 800 acks)
        {
            constexpr uint64_t kPub = 8000, kStr = 10, kAcks = kPub / kStr;
            const uint64_t sg = generation(); Shared st = create_shared(sg, 1);
            std::atomic<bool> done{false}, ab{false};
            std::thread prod([&] {
                for (uint64_t q = 1; q <= kPub && !ab.load(std::memory_order_acquire); ++q) {
                    AnalyzerStatus a{}; a.state = AnalyzerState::armed; a.status_seq = q; a.active_config.net_id = uint32_t(q & 63u);
                    publish_analyzer_status(st.region(), a);
                    if (q % kStr == 0) {
                        Message a2{}; a2.kind = Kind::completed; a2.status = Status::ok; a2.generation = sg; a2.command_id = q / kStr; a2.value = q;
                        while (!push(st.region().acks, a2) && !ab.load(std::memory_order_acquire)) std::this_thread::yield();
                    }
                }
                done.store(true, std::memory_order_release);
            });
            struct JG { std::thread& t; std::atomic<bool>& f; ~JG() { f = true; if (t.joinable()) t.join(); } } jg{prod, ab};
            uint64_t seen = 0, max_q = 0;
            while (seen < kAcks) {
                Message a{};
                if (pop(st.region().acks, a)) {
                    ++seen;
                    while (max_q < a.value) {
                        const bool d0 = done.load(std::memory_order_acquire);
                        AnalyzerStatus x{};
                        if (latest_analyzer_status(st.region(), sg, x) && x.status_seq > max_q) max_q = x.status_seq;
                        if (max_q < a.value) { check(!d0, "5 missing seq"); std::this_thread::yield(); }
                    }
                } else { check(!done.load(std::memory_order_acquire) || pop(st.region().acks, a), "5 short"); std::this_thread::yield(); }
            }
            prod.join(); check(seen == kAcks && max_q == kPub, "5 done");
        }

        // 6. Peer onboarding relays fresh status to all peers once without duplication
        {
            w_status(h, 25, 55); w_ack(h, 6, 105, 25);
            Fd p2c = connect(path); h.accept_peer();
            check(h.peers_[1] && h.peers_[0]->relayed_status_seq == 25 && h.peers_[1]->relayed_status_seq == 25, "6 acc");
            Message h2{}; Shared p2s = receive_shared(p2c.value, 2, h2); AnalyzerStatus ps{};
            check(latest_analyzer_status(p2s.region(), h.generation_, ps) && ps.status_seq == 25 && ps.active_config.net_id == 55 &&
                  !latest_analyzer_status(p2s.region(), h.generation_, ps), "6 p2 once");
            collect(h); check(obs.deliv == 1 && obs.ack.request_id == 105 && obs.st_found && obs.st.status_seq == 25 &&
                              !latest_analyzer_status(dst, h.generation_, dr), "6 p0 once");
            collect(h); check(obs.deliv == 0 && !latest_analyzer_status(dst, h.generation_, dr), "6 idle");
            h.close_peer(1); check(!h.peers_[1], "6 close");
        }

        // 7. lose_clients settles held acks as session_lost; 8. exited_child clears status cache
        check(claim(sl0.ownership, free_slot, writing), "7 pin"); w_ack(h, 7, 106, 99); collect(h);
        check(obs.deliv == 0 && h.peers_[0]->held_acks.size() == 1, "7 held");
        h.lose_clients("sim loss", false); Message lost{};
        check(h.peers_[0]->held_acks.empty() && receive(ctl.value, lost) && lost.kind == Kind::session_lost && lost.request_id == 106, "7 lost");
        store(sl0.ownership, free_slot);
        check(h.has_analyzer_status_ && h.analyzer_status_.status_seq == 25 && kill(h.pid_, SIGTERM) == 0 && ipc::wait(h.pidfd_.value, 2000), "8 term");
        h.exited_child();
        check(h.pid_ < 0 && !h.has_analyzer_status_ && h.analyzer_status_.status_seq == 0 &&
              std::none_of(h.pending_.begin(), h.pending_.end(), [](auto& p) { return bool(p); }) &&
              h.peers_[0]->pending == 0 && h.peers_[0]->output.empty() && h.peers_[0]->held_acks.empty(), "8 clean");
        std::cout << "PASS supervisor relays analyzer status before delivering command acks\n";
    }
};
} // namespace
} // namespace vzlab::control

int main() {
    const auto root = std::getenv("VZLAB_CONTROL_TEST_ROOT");
    std::string name = ((root ? std::filesystem::path(root) : std::filesystem::path("/tmp")) / "vzstatus-XXXXXX").string();
    const auto dir = mkdtemp(name.data());
    if (!dir) return 2;
    try { vzlab::control::SupervisorTest::run(std::filesystem::path(dir) / "control"); std::filesystem::remove_all(dir); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; std::filesystem::remove_all(dir); return 1; }
}
