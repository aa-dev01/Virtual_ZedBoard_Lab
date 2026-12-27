#include "control/client.hpp"
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace vzlab::ipc;
namespace {
void check(bool v, const std::string& msg) { if (!v) throw Error("ASSERT " + msg); }
template <class F> void rejects(F f, const std::string& msg) {
    bool rej = false; try { f(); } catch (const Error&) { rej = true; } check(rej, msg);
}
void child_ok(pid_t c) { int st{}; check(waitpid(c, &st, 0) == c && st == 0, "child process result"); }

void atomic_handoff() {
    auto shared = create_shared(generation(), 1); auto& region = shared.region(); Message m;
    check(!pop(region.commands, m), "empty queue");
    store(region.commands.head, UINT64_MAX - 15); store(region.commands.tail, UINT64_MAX - 15);
    for (size_t n = 0; n < queue_size; ++n) { m.command_id = n; check(push(region.commands, m), "full capacity admission"); }
    check(!push(region.commands, m), "full queue EAGAIN leaves state");
    for (size_t n = 0; n < queue_size; ++n) check(pop(region.commands, m) && m.command_id == n, "wrapped FIFO");
    const auto pid = fork(); check(pid >= 0, "fork handoff");
    constexpr uint64_t count = 20000;
    if (!pid) {
        try {
            for (uint64_t n = 0; n < count; ++n) {
                while (!pop(region.commands, m)) { check(wait(shared.notify.value, 3000), "consumer wakeup"); drain(shared.notify.value); }
                check(m.command_id == n && m.value == (n ^ 0x5a5a5a5a) && m.extra == ~n, "atomic command payload");
                m.time_ps = n * 3;
                while (!push(region.acks, m)) { check(wait(shared.notify.value, 3000), "ack capacity wakeup"); drain(shared.notify.value); }
                notify(shared.response.value);
            }
            _exit(0);
        } catch (const std::exception& e) { std::cerr << e.what() << '\n'; _exit(1); }
    }
    uint64_t sent = 0, recvd = 0;
    while (recvd < count) {
        while (sent < count) {
            m.command_id = sent; m.value = sent ^ 0x5a5a5a5a; m.extra = ~sent;
            if (!push(region.commands, m)) break;
            ++sent; notify(shared.notify.value);
        }
        while (pop(region.acks, m)) { check(m.command_id == recvd && m.time_ps == recvd * 3, "atomic ack payload/order"); ++recvd; notify(shared.notify.value); }
        if (recvd < count && sent - recvd == queue_size) { check(wait(shared.response.value, 3000), "producer wakeup"); drain(shared.response.value); }
    }
    child_ok(pid);
    std::cout << "cross_process_records=" << count << " counters_wrapped=1\n";
}

void ownership(bool broken) {
    auto shared = create_shared(generation(), 2); auto& r = shared.region();
    for (size_t n = 0; n < snapshot_slots; ++n) {
        r.slots[n].value.generation = r.header.generation; r.slots[n].value.serial = n + 1; r.slots[n].value.time_ps = 123 + n;
        store(r.slots[n].ownership, ready);
    }
    const auto pid = fork(); check(pid >= 0, "fork snapshot reader");
    if (!pid) {
        try {
            for (auto& s : r.slots) check(claim(s.ownership, ready, reading), "reader claims all slots");
            notify(shared.notify.value); check(wait(shared.response.value, 3000), "reader release notification"); drain(shared.response.value);
            for (size_t n = 0; n < snapshot_slots; ++n) check(r.slots[n].value.time_ps == 123 + n, "snapshot ownership prevents overwrite");
            for (auto& s : r.slots) store(s.ownership, free_slot);
            _exit(0);
        } catch (const std::exception& e) { std::cerr << e.what() << '\n'; _exit(1); }
    }
    check(wait(shared.notify.value, 3000), "reader acquisition notification"); drain(shared.notify.value);
    Snapshot snap; snap.generation = r.header.generation; snap.time_ps = 999;
    if (broken) { store(r.slots[0].ownership, free_slot); publish(r, snap); }
    else for (unsigned n = 0; n < 10000; ++n) check(!publish(r, snap), "all owned slots reject overwrite");
    notify(shared.response.value); child_ok(pid);
    check(load(r.dropped) == 10000, "bounded snapshot drops accounted");
    check(publish(r, snap), "reader release restores capacity");
    check(latest(r, r.header.generation, snap) && snap.time_ps == 999, "immutable handoff after release");
}

void malformed() {
    auto shared = create_shared(generation(), 1); auto& r = shared.region(); const auto orig = r.header;
    const std::function<void(Header&)> hdr_muts[] = {
        [](Header& h) { h.magic_value = 0; }, [](Header& h) { h.layout_version++; }, [](Header& h) { h.header_bytes--; },
        [](Header& h) { h.region_bytes++; }, [](Header& h) { h.generation++; }, [](Header& h) { h.commands_offset++; },
        [](Header& h) { h.acks_offset++; }, [](Header& h) { h.slots_offset++; }, [](Header& h) { h.analyzer_offset++; },
        [](Header& h) { h.slot_bytes++; }, [](Header& h) { h.slot_count++; }, [](Header& h) { h.capacity++; }, [](Header& h) { h.role++; },
    };
    for (const auto& mut : hdr_muts) { mut(r.header); rejects([&] { validate(r, orig.generation, 1); }, "malformed header rejected"); r.header = orig; }
    rejects([&] { validate(r, 0, 1); }, "zero generation rejected");
    store(r.commands.head, 99); Message msg; rejects([&] { push(r.commands, msg); }, "corrupt counters rejected");
    const std::pair<const char*, std::function<void(Snapshot&)>> snap_muts[] = {
        {"stale snapshot", [&](Snapshot& s) { s.generation = orig.generation + 1; }},
        {"malformed width", [](Snapshot& s) { s.signals[0].width = 99; }},
        {"overlapping masks", [](Snapshot& s) { s.signals[0] = {1, 1, 0, 1, 0}; }},
        {"unknown platform mode", [](Snapshot& s) { s.mode = 4; }},
        {"QEMU in PL-only", [](Snapshot& s) { s.qemu_pid = 123; }},
        {"invalid ARM peer id", [](Snapshot& s) { s.mode = 1; s.qemu_pid = UINT64_MAX; }},
        {"stale UART gen", [&](Snapshot& s) { s.mode = 1; s.uart.state = 1; s.uart.generation = orig.generation + 1; std::copy_n("/tmp/stale", 11, s.uart.endpoint); }},
        {"unbounded UART queue", [](Snapshot& s) { s.mode = 1; s.uart.state = 1; s.uart.generation = s.generation; s.uart.input_pending = 4097; std::copy_n("/tmp/stale", 11, s.uart.endpoint); }},
    };
    for (const auto& [lbl, mut] : snap_muts) {
        Snapshot s{}; s.generation = orig.generation; mut(s); publish(r, s);
        rejects([&] { latest(r, orig.generation, s); }, lbl);
    }
    int socks[2], pipes[2]; check(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, socks) && !pipe(pipes), "malformed descriptor fixture");
    Fd a(socks[0]), b(socks[1]), rp(pipes[0]), wp(pipes[1]);
    auto client = create_shared(generation(), 2); msg.kind = Kind::hello; msg.generation = client.region().header.generation;
    check(send(a.value, msg, {client.memory.value, rp.value}), "send malformed notification");
    rejects([&] { Message h; receive_shared(b.value, 2, h); }, "non-eventfd descriptor rejected");
    const auto path = std::filesystem::temp_directory_path() / ("vzlab-malformed-" + std::to_string(getpid()) + ".sock");
    auto listener = vzlab::ipc::listen(path);
    const auto child = fork(); check(child >= 0, "fork stale-ack sender");
    if (!child) {
        try {
            check(wait(listener.value, 3000), "fake peer accepts"); Fd peer(accept4(listener.value, nullptr, nullptr, SOCK_CLOEXEC));
            auto setup = create_shared(generation(), 2); Message h; h.kind = Kind::hello; h.generation = setup.region().header.generation;
            check(send(peer.value, h, {setup.memory.value, setup.notify.value}), "fake setup descriptors");
            check(wait(peer.value, 3000), "fake request wakeup"); Message req; check(receive(peer.value, req), "fake request");
            req.generation++; req.kind = Kind::completed; check(send(peer.value, req), "send stale ack"); _exit(0);
        } catch (...) { _exit(1); }
    }
    rejects([&] { vzlab::control::Client peer(path); peer.command(Op::status); }, "stale acknowledgement rejected");
    child_ok(child); std::filesystem::remove(path);
}

void acknowledgement_pressure(const std::filesystem::path& build) {
    auto shared = create_shared(generation(), 1); auto& region = shared.region();
    int pair[2]; check(!socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair), "ack pressure socket");
    Fd parent(pair[0]), child(pair[1]); const auto pid = fork(); check(pid >= 0, "fork real worker");
    if (!pid) {
        if (dup2(child.value, 198) < 0) _exit(126);
        execl((build / "vzlab-plsim").c_str(), "vzlab-plsim", "--worker-fd", "198", "--model", (build / "vzlab_semantic_model.so").c_str(), nullptr);
        _exit(127);
    }
    child = Fd{}; Message hello; hello.kind = Kind::hello; hello.generation = region.header.generation;
    check(send(parent.value, hello, {shared.memory.value, shared.notify.value, shared.response.value}), "SCM_RIGHTS worker setup");
    Message m; m.generation = hello.generation;
    for (uint64_t n = 1; n <= 32; ++n) { m.command_id = n; check(push(region.commands, m), "initial ack pressure requests"); }
    notify(shared.notify.value);
    for (unsigned n = 0; n < 150 && !full(region.acks); ++n) { wait(shared.response.value, 20); drain(shared.response.value); }
    check(full(region.acks), "worker fills ack capacity");
    for (uint64_t n = 33; n <= 64; ++n) { m.command_id = n; check(push(region.commands, m), "second command batch"); }
    notify(shared.notify.value); poll(nullptr, 0, 20);
    check(full(region.commands) && full(region.acks), "worker preserves commands while ack full");
    for (uint64_t n = 1; n <= 32; ++n) check(pop(region.acks, m) && m.command_id == n && m.status == ok, "first acks not overwritten");
    notify(shared.notify.value);
    for (uint64_t n = 33; n <= 64; ++n) {
        while (!pop(region.acks, m)) { check(wait(shared.response.value, 3000), "ack space wakeup"); drain(shared.response.value); }
        check(m.command_id == n && m.status == ok, "pending command completes after ack space returns");
        notify(shared.notify.value);
    }
    m.op = Op::shutdown; m.command_id = 65; m.kind = Kind::request;
    check(push(region.commands, m), "shutdown after pressure"); notify(shared.notify.value); child_ok(pid);
    check(pop(region.acks, m) && m.command_id == 65, "final shutdown completion retained");
}

struct Server {
    std::filesystem::path path, build; pid_t pid{-1};
    explicit Server(std::filesystem::path dir, std::filesystem::path model = {}) : build(std::move(dir)) {
        path = build / ("ipc-" + std::to_string(getpid()) + ".sock");
        pid = fork(); check(pid >= 0, "fork supervisor");
        if (!pid) {
            if (model.empty()) execl((build / "vzlabctl").c_str(), "vzlabctl", "--socket", path.c_str(), "serve", nullptr);
            else execl((build / "vzlabctl").c_str(), "vzlabctl", "--socket", path.c_str(), "--model", model.c_str(), "serve", nullptr);
            _exit(127);
        }
        for (unsigned n = 0; n < 150; ++n) { if (std::filesystem::exists(path)) return; poll(nullptr, 0, 20); }
        throw Error("supervisor startup timed out");
    }
    ~Server() {
        if (pid <= 0) return;
        kill(pid, SIGCONT); kill(pid, SIGTERM); int st{};
        for (unsigned n = 0; n < 100; ++n) { if (waitpid(pid, &st, WNOHANG) == pid) return; poll(nullptr, 0, 10); }
        kill(pid, SIGKILL); waitpid(pid, &st, 0);
    }
    void stop() {
        vzlab::control::Client c(path); check(c.command(Op::server_stop).status == ok, "stop supervisor");
        child_ok(pid); pid = -1; check(!std::filesystem::exists(path), "socket cleanup");
    }
};

Snapshot confirmed(vzlab::control::Client& c, uint64_t boundary = 0, uint64_t serial = 0) {
    Snapshot s;
    for (unsigned n = 0; n < 200; ++n) {
        if (c.snapshot(s) && s.boundary >= boundary && s.serial >= serial) return s;
        wait(c.event(), 20);
    }
    throw Error("settled snapshot timeout");
}
Message completed(vzlab::control::Client& c, Op op, uint64_t v = 0, uint64_t e = 0) {
    auto r = c.command(op, v, e); check(r.status == ok, "functional command status " + std::to_string(r.status)); return r;
}

void test_late_history(const std::filesystem::path& build) {
    Server server(build); vzlab::control::Client owner(server.path); confirmed(owner);
    check(owner.command(pack_analyzer_control(AnalyzerSubop::freerun, 1)).status == ok, "clock only");
    for (unsigned cyc = 4500; cyc;) { const auto n = std::min(cyc, 250u); check(owner.command(Op::advance, n).status == ok, "capture"); cyc -= n; }
    check(owner.command(pack_analyzer_control(AnalyzerSubop::disarm)).status == ok, "freeze");
    check(load(owner.region().analyzer.write_cursor) == 9000, "9000 source events");
    vzlab::control::Client late(server.path);
    std::vector<EventSlot> exp, act;
    check(read_analyzer_events(owner.region(), exp, analyzer_capacity) == analyzer_capacity, "wrapped");
    for (int pass = 0; pass < 5; ++pass) {
        check(late.command(Op::status).status == ok, "late status");
        check(load(late.region().analyzer.write_cursor) == analyzer_capacity, "no duplicate appends");
        check(read_analyzer_events(late.region(), act, analyzer_capacity) == exp.size(), "retained count");
        for (size_t i = 0; i < act.size(); ++i) {
            check(act[i].sequence == exp[i].sequence && act[i].time_ps == exp[i].time_ps, "retained event identity");
            if (i) check(act[i].sequence > act[i - 1].sequence && act[i].time_ps > act[i - 1].time_ps, "strictly increasing");
        }
    }
    check(owner.command(pack_analyzer_control(AnalyzerSubop::clear)).status == ok, "clear");
    check(owner.command(pack_analyzer_control(AnalyzerSubop::freerun, 1)).status == ok, "rearm");
    check(owner.command(Op::advance, 1).status == ok, "new history");
    check(read_analyzer_events(late.region(), act, analyzer_capacity) == 2, "only new history");
    server.stop();
}

void test_hello_disconnect(const std::filesystem::path& build) {
    Server server(build); vzlab::control::Client owner(server.path); const auto init = confirmed(owner);
    check(owner.command(Op::resume).status == ok, "resume");
    check(kill(server.pid, SIGSTOP) == 0, "hold accept");
    int st{}; check(waitpid(server.pid, &st, WUNTRACED) == server.pid && WIFSTOPPED(st), "accept held");
    { auto gone = vzlab::ipc::connect(server.path); }
    check(kill(server.pid, SIGCONT) == 0, "release accept");
    vzlab::control::Client fresh(server.path); check(fresh.generation() == init.generation, "generation preserved");
    const auto r = owner.command(Op::status); check(r.status == ok, "owner responsive");
    const auto cur = confirmed(owner, r.boundary, r.value);
    check(cur.worker_pid == init.worker_pid && cur.state == State::running, "worker uninterrupted");
    check(owner.command(Op::pause).status == ok, "owner retains control");
    server.stop();
}

void test_command_pause(const std::filesystem::path& build) {
    Server server(build); vzlab::control::Client client(server.path); confirmed(client);
    const auto edge = client.command(Op::step);
    check(edge.time_ps == 5000 && confirmed(client, edge.boundary, edge.value).cycles == 0, "first half period");
    const auto per = client.command(Op::advance, 1);
    check(per.time_ps == edge.time_ps + 10000 && confirmed(client, per.boundary, per.value).cycles == 1, "one period");
    for (const auto op : {Op::inputs, Op::sda_drive}) for (const auto post : {0u, 32u}) {
        const bool sda = op == Op::sda_drive;
        check(client.command(op, sda ? 3 : 0).status == ok, "restore idle input");
        TriggerConfig cfg{}; cfg.kind = TriggerKind::any_edge; cfg.net_id = sda ? 6 : 16;
        cfg.channel_mask = 1ULL << cfg.net_id; cfg.post_trigger_limit = post; cfg.pause_on_trigger = 1;
        check(client.command(pack_analyzer_configure(cfg)).status == ok, "arm manual trigger");
        check(client.command(Op::resume).status == ok, "resume");
        const auto hit = client.command(op, sda ? 0 : 1); check(hit.status == ok, "manual drive");
        const auto snap = confirmed(client, hit.boundary, hit.value);
        const auto st = latest_analyzer_status(client.region());
        check(st.pause_triggered && st.trigger_time_ps == hit.time_ps, "trigger at drive boundary");
        check(st.state == (post ? AnalyzerState::triggered : AnalyzerState::captured), "post-trigger state");
        check(snap.state == State::paused && snap.time_ps == hit.time_ps, "paused by ack");
        check(client.command(Op::status).time_ps == hit.time_ps, "time stays frozen");
    }
    server.stop();
}

void test_full_listener(const std::filesystem::path& build) {
    const auto path = build / ("ipc-backlog-" + std::to_string(getpid()) + ".sock");
    auto listener = vzlab::ipc::listen(path); std::vector<Fd> clients; const auto start = monotonic_ns();
    rejects([&] { for (int i = 0; i < 16; ++i) clients.push_back(vzlab::ipc::connect(path)); }, "full listener errors");
    std::filesystem::remove(path);
    check(!clients.empty() && monotonic_ns() - start < 2'000'000'000ULL, "bounded connect");
}

void functional(const std::filesystem::path& build, const std::string& test) {
    Server server(build); vzlab::control::Client client(server.path);
    auto first = completed(client, Op::status); auto init = confirmed(client, first.boundary, first.value);
    check(init.state == State::paused && init.time_ps == 0, "cold paused snapshot");
    const auto orig_gen = client.generation();
    if (test == "supervisor-exit-order") {
        vzlab::control::Client ctl(server.path);
        Fd wpid(static_cast<int>(syscall(SYS_pidfd_open, init.worker_pid, 0))); check(bool(wpid), "worker pidfd");
        check(!kill(server.pid, SIGSTOP), "freeze broker");
        int st{}; check(waitpid(server.pid, &st, WUNTRACED) == server.pid && WIFSTOPPED(st), "broker stopped");
        check(!kill(init.worker_pid, SIGKILL) && wait(wpid.value, 3000), "worker exit queued");
        Message req; req.op = Op::server_stop; req.request_id = 100; check(ctl.send(req), "local stop queued");
        check(!kill(server.pid, SIGCONT), "resume broker"); check(wait(ctl.socket(), 3000), "stop wakeup");
        Message rep; check(receive(ctl.socket(), rep) && rep.kind == Kind::completed && rep.request_id == 100 && rep.status == ok, "local control survives exit");
        child_ok(server.pid); server.pid = -1; check(!std::filesystem::exists(server.path), "socket cleanup");
        return;
    } else if (test == "responsive") {
        std::vector<uint64_t> pauses;
        for (unsigned n = 0; n < 20; ++n) {
            completed(client, Op::resume); poll(nullptr, 0, 5);
            const auto t0 = monotonic_ns(); auto r = completed(client, Op::pause); pauses.push_back(monotonic_ns() - t0);
            check(pauses.back() < 1'000'000'000, "responsive pause");
            auto ps = confirmed(client, r.boundary, r.value); check(ps.state == State::paused && ps.time_ps > 0, "pause committed");
            check(completed(client, Op::status).time_ps == r.time_ps, "paused time stable");
            auto st = completed(client, Op::step); check(st.time_ps > r.time_ps && st.time_ps - r.time_ps <= 5000, "single edge");
        }
        std::sort(pauses.begin(), pauses.end());
        std::cout << "pause_latency_ns min=" << pauses.front() << " median=" << pauses[10] << " max=" << pauses.back() << '\n';
        completed(client, Op::resume); const auto t0 = monotonic_ns(); completed(client, Op::shutdown);
        std::cout << "shutdown_latency_ns=" << monotonic_ns() - t0 << '\n';
    } else if (test == "pressure") {
        check(!kill(init.worker_pid, SIGSTOP), "stop worker");
        vzlab::control::Client other(server.path); size_t acc = 0, rej = 0; uint64_t exp_t = 0, last_ser = 0, last_bnd = 0;
        std::array<std::vector<Message>, 2> reqs;
        for (size_t n = 0; n < 40; ++n) {
            auto& peer = n % 2 ? other : client; Message req; req.request_id = n + 100;
            req.op = n % 2 ? Op::advance : Op::inputs; req.value = n % 2 ? 6 : n; req.extra = n % 4 == 0 ? 1 : 0;
            check(peer.send(req), "client admission");
            bool obs = false;
            for (unsigned t = 0; t < 150 && !obs; ++t) {
                for (auto r : peer.receive()) if (r.request_id == req.request_id) {
                    if (r.kind == Kind::accepted) { ++acc; exp_t += req.op == Op::inputs ? 1 : 60000; r.time_ps = exp_t; reqs[n % 2].push_back(r); }
                    else { check(r.status == again, "EAGAIN on full queue"); ++rej; }
                    obs = true;
                }
                if (!obs) wait(peer.socket(), 20);
            }
            check(obs, "admission outcome");
        }
        check(acc == 32 && rej == 8, "bounded shared queue");
        check(!kill(init.worker_pid, SIGCONT), "resume worker");
        for (size_t p = 0; p < 2; ++p) {
            auto& peer = p ? other : client; size_t got = 0; uint64_t prior = 0;
            while (got < reqs[p].size()) {
                for (const auto& r : peer.receive()) {
                    check(r.kind == Kind::completed && r.status == ok, "accepted completes");
                    check(r.request_id == reqs[p][got].request_id && r.command_id == reqs[p][got].command_id, "order retained");
                    check(r.time_ps == reqs[p][got].time_ps && r.time_ps > prior, "distinct admission times");
                    prior = r.time_ps; ++got; last_ser = std::max(last_ser, r.value); last_bnd = std::max(last_bnd, r.boundary);
                }
                if (got < reqs[p].size()) check(wait(peer.socket(), 3000), "completion wakeup");
            }
        }
        auto snap = confirmed(client, last_bnd, last_ser);
        check(snap.time_ps == 960016 && snap.signals[16].bits == 30 && snap.signals[17].bits == 0 && snap.signals[4].bits == 0, "transitions applied");
        check(snap.signals[7].bits == 96, "advances reach RTL");
#ifdef VZLAB_TEST_BENCH
        check(snap.signals[13].bits == 8 && snap.signals[18].bits == 22, "eight debounced presses");
#endif
    } else if (test == "slow-reader") {
        for (size_t n = 0; n < snapshot_slots; ++n) {
            completed(client, Op::status); bool owned = false;
            for (unsigned t = 0; t < 100 && !owned; ++t) {
                for (auto& sl : client.region().slots) if (claim(sl.ownership, ready, reading)) { owned = true; break; }
                if (!owned && wait(client.event(), 10)) drain(client.event());
            }
            check(owned, "claim client snapshot");
        }
        std::array<Snapshot, snapshot_slots> held;
        for (size_t n = 0; n < snapshot_slots; ++n) held[n] = client.region().slots[n].value;
        for (unsigned n = 0; n < 100; ++n) completed(client, Op::inputs, n, n & 1);
        for (size_t n = 0; n < snapshot_slots; ++n) {
            check(client.region().slots[n].value.serial == held[n].serial && client.region().slots[n].value.time_ps == held[n].time_ps, "immutable slots");
            store(client.region().slots[n].ownership, free_slot);
        }
        auto r = completed(client, Op::status); check(confirmed(client, r.boundary, r.value).dropped > 0, "overflow counted");
    } else if (test == "failure-restart") {
        completed(client, Op::resume); check(!kill(init.worker_pid, SIGSTOP), "freeze worker");
        Message req; req.op = Op::inputs; req.request_id = 123; req.value = 255; check(client.send(req), "pending input");
        bool acc = false;
        for (unsigned n = 0; n < 100 && !acc; ++n) { for (auto r : client.receive()) if (r.kind == Kind::accepted) acc = true; if (!acc) wait(client.socket(), 20); }
        check(acc, "pending accepted"); check(!kill(init.worker_pid, SIGKILL), "kill worker");
        bool loss = false;
        for (unsigned n = 0; n < 100 && !loss; ++n) {
            try { for (auto r : client.receive()) if (r.kind == Kind::session_lost && r.request_id == 123) loss = true; } catch (const Error&) { loss = true; }
            if (!loss) wait(client.socket(), 20);
        }
        check(loss && load(client.region().alive) == 0, "explicit session loss & invalidated mapping");
        vzlab::control::Client recon(server.path); check(recon.command(Op::restart).status == ok, "cold restart");
        vzlab::control::Client fresh(server.path); check(fresh.generation() != orig_gen, "new generation");
        auto fs = completed(fresh, Op::status); auto sn = confirmed(fresh, fs.boundary, fs.value);
        check(sn.time_ps == 0 && sn.signals[4].bits == 0, "pending not replayed");
        rejects([&] { latest(client.region(), fresh.generation(), sn); }, "stale snapshot rejected");
        Message old; old.generation = orig_gen; old.request_id = 456; old.op = Op::resume;
        check(send(fresh.socket(), old) && wait(fresh.socket(), 3000), "stale command");
        auto res = fresh.receive(); check(res.size() == 1 && res[0].status == stale, "old command rejected");
    } else if (test == "fault-cleanup") {
        auto r = client.command(Op::sda_drive, 2); check(r.status == fault, "unknown SDA faults worker");
        auto sn = confirmed(client, r.boundary, r.value);
        check(sn.state == State::faulted && std::string(sn.diagnostic).find("binary RTL input sda received X") != std::string::npos, "fault diagnostic");
        check(client.command(Op::resume).status == fault && client.command(Op::inputs, 255, 31).status == fault, "fault stops control");
        check(client.command(Op::status).time_ps == r.time_ps, "fault preserves time");
        completed(client, Op::shutdown);
    } else if (test == "cycles") {
        auto fd_cnt = [&] { return std::distance(std::filesystem::directory_iterator("/proc/" + std::to_string(server.pid) + "/fd"), std::filesystem::directory_iterator{}); };
        auto maps = [&] { std::ifstream s("/proc/" + std::to_string(server.pid) + "/maps"); unsigned c = 0; for (std::string l; std::getline(s, l);) if (l.find("memfd:vzlab-ipc") != std::string::npos) ++c; return c; };
        const auto bf = fd_cnt(); const auto bm = maps(); uint64_t prev = client.generation();
        for (unsigned n = 0; n < 20; ++n) {
            vzlab::control::Client cur(server.path); completed(cur, Op::status); completed(cur, Op::restart);
            vzlab::control::Client fresh(server.path); check(fresh.generation() != prev, "unique gen"); prev = fresh.generation(); completed(fresh, Op::status);
        }
        poll(nullptr, 0, 30); check(fd_cnt() <= bf && maps() <= bm, "restart cleanup");
        std::ifstream ch("/proc/" + std::to_string(server.pid) + "/task/" + std::to_string(server.pid) + "/children");
        std::vector<int> pids; for (int c; ch >> c;) pids.push_back(c);
        check(pids.size() == 1, "one current worker");
    } else if (test == "disconnect") {
        for (unsigned n = 0; n < 20; ++n) {
            { vzlab::control::Client tr(server.path); Message rq; rq.request_id = 1; rq.op = Op::inputs; rq.value = n; tr.send(rq); }
            vzlab::control::Client rep(server.path); check(completed(rep, Op::status).op == Op::status, "slot reuse clean");
        }
        check(completed(client, Op::status).status == ok, "survivor intact");
    } else throw Error("unknown IPC functional test");
    server.stop();
}

void startup_failure(const std::filesystem::path& build) {
    const auto alias = build / ("missing-model-" + std::to_string(getpid()) + ".so");
    Server server(build, alias); bool obs = false; uint64_t old_gen = 0;
    for (unsigned n = 0; n < 100 && !obs; ++n) {
        try {
            vzlab::control::Client c(server.path); old_gen = c.generation(); auto r = c.command(Op::status);
            obs = r.status == lost && std::string(r.diagnostic).find("cannot load compiled model") != std::string::npos;
        } catch (const Error&) {}
        if (!obs) poll(nullptr, 0, 10);
    }
    check(obs, "startup failure diagnostic");
    std::filesystem::create_symlink(build / "vzlab_semantic_model.so", alias);
    try {
        vzlab::control::Client retry(server.path); completed(retry, Op::restart);
        vzlab::control::Client fresh(server.path); check(fresh.generation() != old_gen, "fresh gen"); completed(fresh, Op::status);
    } catch (...) { std::filesystem::remove(alias); throw; }
    std::filesystem::remove(alias); server.stop();
}
} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3, "usage ipc-tests CASE BUILD");
        const std::string t = argv[1];
        if (t == "atomic") atomic_handoff();
        else if (t == "ownership" || t == "broken-ownership") ownership(t == "broken-ownership");
        else if (t == "malformed") malformed();
        else if (t == "ack-pressure") acknowledgement_pressure(argv[2]);
        else if (t == "startup-failure") startup_failure(argv[2]);
        else if (t == "late-history") test_late_history(argv[2]);
        else if (t == "hello-disconnect") test_hello_disconnect(argv[2]);
        else if (t == "command-pause") test_command_pause(argv[2]);
        else if (t == "full-listener") test_full_listener(argv[2]);
        else functional(argv[2], t);
        std::cout << "PASS cross-process IPC " << t << '\n';
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
