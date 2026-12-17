#include "control/client.hpp"
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace vzlab::ipc;
namespace {
void check(bool value,const std::string& text) { if(!value) throw Error("ASSERT "+text); }
template<class F> void rejects(F f,const std::string& text) { bool rejected=false; try { f(); } catch(const Error&) { rejected=true; } check(rejected,text); }
void child_ok(pid_t child) { int status{}; check(waitpid(child,&status,0)==child && status==0,"child process result"); }
void atomic_handoff() {
    auto shared=create_shared(generation(),1); auto& region=shared.region(); Message message;
    check(!pop(region.commands,message),"empty queue");
    store(region.commands.head,UINT64_MAX-15); store(region.commands.tail,UINT64_MAX-15);
    for(size_t n=0;n<queue_size;++n) { message.command_id=n; check(push(region.commands,message),"full capacity admission"); }
    check(!push(region.commands,message),"full queue EAGAIN leaves state");
    for(size_t n=0;n<queue_size;++n) { check(pop(region.commands,message) && message.command_id==n,"wrapped FIFO"); }
    const auto pid=fork(); check(pid>=0,"fork handoff");
    constexpr uint64_t count=20000;
    if(!pid) {
        try {
            for(uint64_t n=0;n<count;++n) {
                while(!pop(region.commands,message)) { check(wait(shared.notify.value,3000),"consumer wakeup"); drain(shared.notify.value); }
                check(message.command_id==n && message.value==(n^0x5a5a5a5a) && message.extra==~n,"atomic command payload");
                message.time_ps=n*3;
                while(!push(region.acks,message)) { check(wait(shared.notify.value,3000),"ack capacity wakeup"); drain(shared.notify.value); }
                notify(shared.response.value);
            }
            _exit(0);
        } catch(const std::exception& e) { std::cerr<<e.what()<<std::endl; _exit(1); }
    }
    uint64_t sent=0,received=0;
    while(received<count) {
        while(sent<count) {
            message.command_id=sent; message.value=sent^0x5a5a5a5a; message.extra=~sent;
            if(!push(region.commands,message)) break;
            ++sent; notify(shared.notify.value);
        }
        while(pop(region.acks,message)) { check(message.command_id==received && message.time_ps==received*3,"atomic ack payload/order"); ++received; notify(shared.notify.value); }
        if(received<count && sent-received==queue_size) { check(wait(shared.response.value,3000),"producer wakeup"); drain(shared.response.value); }
    }
    child_ok(pid);
    std::cout<<"cross_process_records="<<count<<" counters_wrapped=1\n";
}
void ownership(bool broken) {
    auto shared=create_shared(generation(),2); auto& r=shared.region();
    for(size_t n=0;n<snapshot_slots;++n) { r.slots[n].value.generation=r.header.generation; r.slots[n].value.serial=n+1; r.slots[n].value.time_ps=123+n; store(r.slots[n].ownership,ready); }
    const auto pid=fork(); check(pid>=0,"fork snapshot reader");
    if(!pid) {
        try {
            for(auto& slot:r.slots) check(claim(slot.ownership,ready,reading),"reader claims all slots");
            notify(shared.notify.value); check(wait(shared.response.value,3000),"reader release notification"); drain(shared.response.value);
            for(size_t n=0;n<snapshot_slots;++n) check(r.slots[n].value.time_ps==123+n,"snapshot ownership prevents overwrite");
            for(auto& slot:r.slots) store(slot.ownership,free_slot);
            _exit(0);
        } catch(const std::exception& e) { std::cerr<<e.what()<<std::endl; _exit(1); }
    }
    check(wait(shared.notify.value,3000),"reader acquisition notification"); drain(shared.notify.value);
    Snapshot snapshot; snapshot.generation=r.header.generation; snapshot.time_ps=999;
    if(broken) { store(r.slots[0].ownership,free_slot); publish(r,snapshot); }
    else for(unsigned n=0;n<10000;++n) check(!publish(r,snapshot),"all owned slots reject overwrite");
    notify(shared.response.value); child_ok(pid);
    check(load(r.dropped)==10000,"bounded snapshot drops accounted");
    check(publish(r,snapshot),"reader release restores capacity");
    check(latest(r,r.header.generation,snapshot) && snapshot.time_ps==999,"immutable handoff after release");
}
void malformed() {
    auto shared=create_shared(generation(),1); auto& r=shared.region(); const auto original=r.header;
    const auto bad=[&] { rejects([&]{validate(r,original.generation,1);},"malformed header rejected"); r.header=original; };
    r.header.magic_value=0; bad(); r.header.layout_version++; bad(); r.header.header_bytes--; bad();
    r.header.region_bytes++; bad(); r.header.generation++; bad(); r.header.commands_offset++; bad();
    r.header.acks_offset++; bad(); r.header.slots_offset++; bad(); r.header.analyzer_offset++; bad(); r.header.slot_bytes++; bad();
    r.header.slot_count++; bad(); r.header.capacity++; bad(); r.header.role++; bad();
    rejects([&]{validate(r,0,1);},"zero generation rejected");
    store(r.commands.head,99); Message msg; rejects([&]{push(r.commands,msg);},"corrupt counters rejected");
    Snapshot snapshot; snapshot.generation=original.generation+1; publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"stale snapshot rejected");
    snapshot={}; snapshot.generation=original.generation; snapshot.signals[0].width=99; publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"malformed snapshot width rejected");
    snapshot={}; snapshot.generation=original.generation; snapshot.signals[0]={1,1,0,1,0}; publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"overlapping snapshot masks rejected");
    snapshot={};snapshot.generation=original.generation;snapshot.mode=4;publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"unknown platform mode rejected");
    snapshot={};snapshot.generation=original.generation;snapshot.qemu_pid=123;publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"QEMU identity in PL-only mode rejected");
    snapshot={};snapshot.generation=original.generation;snapshot.mode=1;snapshot.qemu_pid=UINT64_MAX;publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"invalid ARM peer identity rejected");
    snapshot={};snapshot.generation=original.generation;snapshot.mode=1;snapshot.uart.state=1;snapshot.uart.generation=original.generation+1;std::copy_n("/tmp/stale",11,snapshot.uart.endpoint);publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"stale UART generation rejected");
    snapshot.uart.generation=original.generation;snapshot.uart.input_pending=4097;publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"unbounded UART queue rejected");
    // Actual SCM_RIGHTS setup rejects an ordinary pipe used as an eventfd.
    int sockets[2],pipes[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets) && !pipe(pipes),"malformed descriptor fixture");
    Fd a(sockets[0]),b(sockets[1]),read_pipe(pipes[0]),write_pipe(pipes[1]);
    auto client=create_shared(generation(),2); msg.kind=Kind::hello; msg.generation=client.region().header.generation;
    check(send(a.value,msg,{client.memory.value,read_pipe.value}),"send malformed notification");
    rejects([&]{Message hello; receive_shared(b.value,2,hello);},"non-eventfd descriptor rejected");
    const auto path=std::filesystem::temp_directory_path()/("vzlab-malformed-"+std::to_string(getpid())+".sock");
    auto listener=vzlab::ipc::listen(path);
    const auto child=fork(); check(child>=0,"fork stale-ack sender");
    if(!child) {
        try {
            check(wait(listener.value,3000),"fake peer accepts"); Fd peer(accept4(listener.value,nullptr,nullptr,SOCK_CLOEXEC));
            auto setup=create_shared(generation(),2); Message hello; hello.kind=Kind::hello; hello.generation=setup.region().header.generation;
            check(send(peer.value,hello,{setup.memory.value,setup.notify.value}),"fake setup descriptors");
            check(wait(peer.value,3000),"fake request wakeup"); Message request; check(receive(peer.value,request),"fake request");
            request.generation++; request.kind=Kind::completed; check(send(peer.value,request),"send stale acknowledgement"); _exit(0);
        } catch(...) { _exit(1); }
    }
    rejects([&]{vzlab::control::Client peer(path); peer.command(Op::status);},"stale acknowledgement rejected across processes");
    child_ok(child); std::filesystem::remove(path);
}
void acknowledgement_pressure(const std::filesystem::path& build) {
    auto shared=create_shared(generation(),1); auto& region=shared.region();
    int pair[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair),"ack pressure setup socket");
    Fd parent(pair[0]),child(pair[1]); const auto pid=fork(); check(pid>=0,"fork real worker");
    if(!pid) {
        if(dup2(child.value,198)<0) _exit(126);
        execl((build/"vzlab-plsim").c_str(),"vzlab-plsim","--worker-fd","198","--model",(build/"vzlab_semantic_model.so").c_str(),nullptr); _exit(127);
    }
    child=Fd{}; Message hello; hello.kind=Kind::hello; hello.generation=region.header.generation;
    check(send(parent.value,hello,{shared.memory.value,shared.notify.value,shared.response.value}),"SCM_RIGHTS worker setup");
    Message message; message.generation=hello.generation;
    for(uint64_t n=1;n<=32;++n) { message.command_id=n; check(push(region.commands,message),"initial ack pressure requests"); }
    notify(shared.notify.value);
    for(unsigned n=0;n<150 && !full(region.acks);++n) { wait(shared.response.value,20); drain(shared.response.value); }
    check(full(region.acks),"worker fills acknowledgement capacity");
    for(uint64_t n=33;n<=64;++n) { message.command_id=n; check(push(region.commands,message),"second command batch"); }
    notify(shared.notify.value); poll(nullptr,0,20);
    check(full(region.commands) && full(region.acks),"worker preserves commands while ack storage is owned by consumer");
    for(uint64_t n=1;n<=32;++n) check(pop(region.acks,message) && message.command_id==n && message.status==ok,"first acknowledgements not overwritten");
    notify(shared.notify.value);
    for(uint64_t n=33;n<=64;++n) {
        while(!pop(region.acks,message)) { check(wait(shared.response.value,3000),"ack space wakeup"); drain(shared.response.value); }
        check(message.command_id==n && message.status==ok,"pending command completes after ack space returns");
        notify(shared.notify.value);
    }
    message.op=Op::shutdown; message.command_id=65; message.kind=Kind::request;
    check(push(region.commands,message),"shutdown after pressure"); notify(shared.notify.value); child_ok(pid);
    check(pop(region.acks,message) && message.command_id==65,"final shutdown completion retained");
}
struct Server {
    std::filesystem::path path,build; pid_t pid{-1};
    explicit Server(std::filesystem::path dir,std::filesystem::path model={}):build(std::move(dir)) {
        path=build/("ipc-"+std::to_string(getpid())+".sock");
        pid=fork(); check(pid>=0,"fork supervisor");
        if(!pid) {
            if(model.empty()) execl((build/"vzlabctl").c_str(),"vzlabctl","--socket",path.c_str(),"serve",nullptr);
            else execl((build/"vzlabctl").c_str(),"vzlabctl","--socket",path.c_str(),"--model",model.c_str(),"serve",nullptr);
            _exit(127);
        }
        for(unsigned n=0;n<150;++n) { if(std::filesystem::exists(path)) return; poll(nullptr,0,20); }
        throw Error("supervisor startup timed out");
    }
    ~Server() {
        if(pid>0) {
            kill(pid,SIGCONT); kill(pid,SIGTERM); int status{};
            for(unsigned n=0;n<100;++n) { if(waitpid(pid,&status,WNOHANG)==pid) return; poll(nullptr,0,10); }
            kill(pid,SIGKILL); waitpid(pid,&status,0);
        }
    }
    void stop() { vzlab::control::Client client(path); check(client.command(Op::server_stop).status==ok,"stop supervisor"); child_ok(pid); pid=-1; check(!std::filesystem::exists(path),"socket cleanup"); }
};
Snapshot confirmed(vzlab::control::Client& client,uint64_t boundary=0,uint64_t serial=0) {
    Snapshot snapshot;
    for(unsigned n=0;n<200;++n) {
        if(client.snapshot(snapshot) && snapshot.boundary>=boundary && snapshot.serial>=serial) return snapshot;
        wait(client.event(),20);
    }
    throw Error("settled snapshot timeout");
}
Message completed(vzlab::control::Client& client,Op op,uint64_t value=0,uint64_t extra=0) {
    auto reply=client.command(op,value,extra); check(reply.status==ok,"functional command status "+std::to_string(reply.status)); return reply;
}
void test_late_history(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client owner(server.path);
    confirmed(owner);
    check(owner.command(pack_analyzer_control(AnalyzerSubop::freerun, 1)).status == ok, "clock only");
    for (unsigned cycles = 4500; cycles; ) {
        const auto n = std::min(cycles, 250u);
        check(owner.command(Op::advance, n).status == ok, "capture clock edges");
        cycles -= n;
    }
    check(owner.command(pack_analyzer_control(AnalyzerSubop::disarm)).status == ok, "freeze");
    check(load(owner.region().analyzer.write_cursor) == 9000, "9000 source events");
    vzlab::control::Client late(server.path);
    std::vector<EventSlot> expected, actual;
    check(read_analyzer_events(owner.region(), expected, analyzer_capacity) == analyzer_capacity, "wrapped");
    for (int pass = 0; pass < 5; ++pass) {
        check(late.command(Op::status).status == ok, "late status");
        check(load(late.region().analyzer.write_cursor) == analyzer_capacity, "no duplicate appends");
        check(read_analyzer_events(late.region(), actual, analyzer_capacity) == expected.size(), "retained count");
        for (size_t i = 0; i < actual.size(); ++i) {
            check(actual[i].sequence == expected[i].sequence && actual[i].time_ps == expected[i].time_ps,
                  "retained event identity");
            if (i) check(actual[i].sequence > actual[i-1].sequence && actual[i].time_ps > actual[i-1].time_ps,
                         "strictly increasing history");
        }
    }
    check(owner.command(pack_analyzer_control(AnalyzerSubop::clear)).status == ok, "clear history");
    check(owner.command(pack_analyzer_control(AnalyzerSubop::freerun, 1)).status == ok, "rearm");
    check(owner.command(Op::advance, 1).status == ok, "new history");
    check(read_analyzer_events(late.region(), actual, analyzer_capacity) == 2, "only new history");
    server.stop();
}

void test_hello_disconnect(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client owner(server.path);
    const auto initial = confirmed(owner);
    check(owner.command(Op::resume).status == ok, "resume");
    check(kill(server.pid, SIGSTOP) == 0, "hold accept");
    int status{};
    check(waitpid(server.pid, &status, WUNTRACED) == server.pid && WIFSTOPPED(status), "accept held");
    // Queue and close before the supervisor can send its descriptor-bearing hello.
    { auto gone = vzlab::ipc::connect(server.path); }
    check(kill(server.pid, SIGCONT) == 0, "release accept");
    vzlab::control::Client fresh(server.path);
    check(fresh.generation() == initial.generation, "generation preserved");
    const auto reply = owner.command(Op::status);
    check(reply.status == ok, "owner still responsive");
    const auto current = confirmed(owner, reply.boundary, reply.value);
    check(current.worker_pid == initial.worker_pid && current.state == State::running, "worker uninterrupted");
    check(owner.command(Op::pause).status == ok, "owner retains control");
    server.stop();
}

void test_command_pause(const std::filesystem::path& build) {
    Server server(build);
    vzlab::control::Client client(server.path);
    confirmed(client);
    const auto edge = client.command(Op::step);
    check(edge.time_ps == 5000 && confirmed(client, edge.boundary, edge.value).cycles == 0, "first half period");
    const auto period = client.command(Op::advance, 1);
    check(period.time_ps == edge.time_ps + 10000 &&
          confirmed(client, period.boundary, period.value).cycles == 1, "one completed period");
    for (const auto op : {Op::inputs, Op::sda_drive}) {
        for (const auto post : {0u, 32u}) {
            const bool sda = op == Op::sda_drive;
            check(client.command(op, sda ? 3 : 0).status == ok, "restore idle input");
            TriggerConfig cfg{};
            cfg.kind = TriggerKind::any_edge;
            cfg.net_id = sda ? 6 : 16;
            cfg.channel_mask = 1ULL << cfg.net_id;
            cfg.post_trigger_limit = post;
            cfg.pause_on_trigger = 1;
            check(client.command(pack_analyzer_configure(cfg)).status == ok, "arm manual trigger");
            check(client.command(Op::resume).status == ok, "resume before manual trigger");
            const auto hit = client.command(op, sda ? 0 : 1);
            check(hit.status == ok, "manual drive");
            const auto snap = confirmed(client, hit.boundary, hit.value);
            const auto st = latest_analyzer_status(client.region());
            check(st.pause_triggered && st.trigger_time_ps == hit.time_ps, "trigger at drive boundary");
            check(st.state == (post ? AnalyzerState::triggered : AnalyzerState::captured), "post-trigger state");
            check(snap.state == State::paused && snap.time_ps == hit.time_ps, "paused by acknowledgment");
            check(client.command(Op::status).time_ps == hit.time_ps, "time stays frozen");
        }
    }
    server.stop();
}

void test_full_listener(const std::filesystem::path& build) {
    const auto path = build / ("ipc-backlog-" + std::to_string(getpid()) + ".sock");
    auto listener = vzlab::ipc::listen(path);
    std::vector<Fd> clients;
    const auto start = monotonic_ns();
    rejects([&]{
        for (int i = 0; i < 16; ++i) clients.push_back(vzlab::ipc::connect(path));
    }, "full listener returns an error");
    std::filesystem::remove(path);
    check(!clients.empty() && monotonic_ns() - start < 2'000'000'000ULL, "bounded connect");
}

void functional(const std::filesystem::path& build,const std::string& test) {
    Server server(build);
    vzlab::control::Client client(server.path); auto first=completed(client,Op::status);
    auto initial=confirmed(client,first.boundary,first.value); check(initial.state==State::paused && initial.time_ps==0,"cold paused snapshot");
    const auto original_generation=client.generation();
    if(test=="supervisor-exit-order") {
        vzlab::control::Client controller(server.path);
        Fd worker_pidfd(static_cast<int>(syscall(SYS_pidfd_open,initial.worker_pid,0)));
        check(bool(worker_pidfd),"observe worker lifetime independently");
        check(!kill(server.pid,SIGSTOP),"freeze broker before simultaneous events");
        int stopped{}; check(waitpid(server.pid,&stopped,WUNTRACED)==server.pid && WIFSTOPPED(stopped),"broker stopped confirmation");
        check(!kill(initial.worker_pid,SIGKILL) && wait(worker_pidfd.value,3000),"worker exit queued while broker stopped");
        Message request; request.op=Op::server_stop; request.request_id=100;
        check(controller.send(request),"supervisor-local stop queued before exit reconciliation");
        check(!kill(server.pid,SIGCONT),"resume broker with both events ready");
        check(wait(controller.socket(),3000),"local stop completion wakeup");
        Message reply; check(receive(controller.socket(),reply) && reply.kind==Kind::completed && reply.request_id==100 && reply.status==ok,"worker exit must not discard pending supervisor-local control");
        child_ok(server.pid); server.pid=-1;
        check(!std::filesystem::exists(server.path),"supervisor exit socket cleanup");
        return;
    } else if(test=="responsive") {
        std::vector<uint64_t> pauses;
        for(unsigned n=0;n<20;++n) {
            completed(client,Op::resume); poll(nullptr,0,5);
            const auto start=monotonic_ns(); auto reply=completed(client,Op::pause); pauses.push_back(monotonic_ns()-start);
            check(pauses.back()<1000000000,"responsive free-run pause");
            auto paused_snapshot=confirmed(client,reply.boundary,reply.value);
            check(paused_snapshot.state==State::paused && paused_snapshot.time_ps>0,"pause committed");
            auto status=completed(client,Op::status); check(status.time_ps==reply.time_ps,"paused time stable");
            auto step=completed(client,Op::step); check(step.time_ps>reply.time_ps && step.time_ps-reply.time_ps<=5000,"single next source edge");
        }
        std::sort(pauses.begin(),pauses.end());
        std::cout<<"pause_latency_ns min="<<pauses.front()<<" median="<<pauses[10]<<" max="<<pauses.back()<<'\n';
        completed(client,Op::resume); const auto start=monotonic_ns(); completed(client,Op::shutdown);
        std::cout<<"shutdown_latency_ns="<<monotonic_ns()-start<<'\n';
    } else if(test=="pressure") {
        // Freeze the real worker so the supervisor must exercise bounded admission.
        check(!kill(initial.worker_pid,SIGSTOP),"stop worker for pressure control");
        vzlab::control::Client other(server.path); size_t accepted=0,rejected=0; uint64_t expected_time=0,last_serial=0,last_boundary=0;
        std::array<std::vector<Message>,2> requests;
        for(size_t n=0;n<40;++n) {
            auto& peer=n%2?other:client; Message request; request.request_id=n+100;
            request.op=n%2?Op::advance:Op::inputs; request.value=n%2?6:n; request.extra=n%4==0?1:0;
            check(peer.send(request),"client socket admission");
            bool observed=false;
            for(unsigned trial=0;trial<150 && !observed;++trial) {
                for(auto reply:peer.receive()) if(reply.request_id==request.request_id) {
                    if(reply.kind==Kind::accepted) {
                        ++accepted; expected_time+=request.op==Op::inputs?1:60000;
                        reply.time_ps=expected_time; requests[n%2].push_back(reply);
                    }
                    else { check(reply.status==again,"full command queue returns EAGAIN"); ++rejected; }
                    observed=true;
                }
                if(!observed) wait(peer.socket(),20);
            }
            check(observed,"admission outcome");
        }
        check(accepted==32 && rejected==8,"bounded shared queue, two brokered producers");
        check(!kill(initial.worker_pid,SIGCONT),"resume worker after pressure");
        for(size_t p=0;p<2;++p) {
            auto& peer=p?other:client; size_t received=0; uint64_t prior=0;
            while(received<requests[p].size()) {
                for(const auto& reply:peer.receive()) {
                    check(reply.kind==Kind::completed && reply.status==ok,"accepted command completes");
                    check(reply.request_id==requests[p][received].request_id && reply.command_id==requests[p][received].command_id,"command identity/order retained");
                    check(reply.time_ps==requests[p][received].time_ps,"global press/advance/release order retained");
                    check(reply.time_ps>prior,"input transitions receive distinct admission times"); prior=reply.time_ps; ++received;
                    last_serial=std::max(last_serial,reply.value); last_boundary=std::max(last_boundary,reply.boundary);
                }
                if(received<requests[p].size()) check(wait(peer.socket(),3000),"completion wakeup");
            }
        }
        auto snap=confirmed(client,last_boundary,last_serial);
        check(snap.time_ps==960016 && snap.signals[16].bits==30 && snap.signals[17].bits==0 && snap.signals[4].bits==0,"all admitted transitions applied, final release retained");
        check(snap.signals[7].bits==96,"queued advances reach RTL clock edges");
#ifdef VZLAB_TEST_BENCH
        check(snap.signals[13].bits==8 && snap.signals[18].bits==22,"eight distinct debounced presses survive queue pressure");
#endif
    } else if(test=="slow-reader") {
        for(size_t n=0;n<snapshot_slots;++n) {
            completed(client,Op::status);
            bool owned=false;
            for(unsigned trial=0;trial<100 && !owned;++trial) {
                for(auto& slot:client.region().slots) if(claim(slot.ownership,ready,reading)) { owned=true; break; }
                if(!owned && wait(client.event(),10)) drain(client.event());
            }
            check(owned,"claim client snapshot");
        }
        std::array<Snapshot,snapshot_slots> held;
        for(size_t n=0;n<snapshot_slots;++n) held[n]=client.region().slots[n].value;
        for(unsigned n=0;n<100;++n) completed(client,Op::inputs,n,n&1);
        for(size_t n=0;n<snapshot_slots;++n) {
            check(client.region().slots[n].value.serial==held[n].serial && client.region().slots[n].value.time_ps==held[n].time_ps,"slow reader immutable slots");
            store(client.region().slots[n].ownership,free_slot);
        }
        auto reply=completed(client,Op::status); auto snap=confirmed(client,reply.boundary,reply.value);
        check(snap.dropped>0,"slow-reader overflow counted without blocking commands");
    } else if(test=="failure-restart") {
        completed(client,Op::resume); check(!kill(initial.worker_pid,SIGSTOP),"freeze active worker");
        Message request; request.op=Op::inputs; request.request_id=123; request.value=255; check(client.send(request),"pending input request");
        bool accepted=false;
        for(unsigned n=0;n<100 && !accepted;++n) { for(auto reply:client.receive()) if(reply.kind==Kind::accepted) accepted=true; if(!accepted) wait(client.socket(),20); }
        check(accepted,"pending command accepted before confirmed death");
        check(!kill(initial.worker_pid,SIGKILL),"kill active worker");
        bool loss=false;
        for(unsigned n=0;n<100 && !loss;++n) {
            try { for(auto reply:client.receive()) if(reply.kind==Kind::session_lost && reply.request_id==123) loss=true; }
            catch(const Error&) { loss=true; }
            if(!loss) wait(client.socket(),20);
        }
        check(loss,"accepted pending command gets explicit session loss");
        check(load(client.region().alive)==0,"old mapping invalidated after confirmed exit");
        vzlab::control::Client reconnect(server.path); auto reply=reconnect.command(Op::restart); check(reply.status==ok,"cold restart after worker failure");
        vzlab::control::Client fresh(server.path); check(fresh.generation()!=original_generation,"replacement has new generation");
        auto fresh_status=completed(fresh,Op::status); auto snap=confirmed(fresh,fresh_status.boundary,fresh_status.value);
        check(snap.time_ps==0 && snap.signals[4].bits==0,"pending input not replayed");
        rejects([&]{latest(client.region(),fresh.generation(),snap);},"stale snapshot reference rejected");
        Message old; old.generation=original_generation; old.request_id=456; old.op=Op::resume;
        check(send(fresh.socket(),old),"send old generation command");
        check(wait(fresh.socket(),3000),"stale command outcome"); auto responses=fresh.receive();
        check(responses.size()==1 && responses[0].status==stale,"old command rejected");
    } else if(test=="fault-cleanup") {
        auto reply=client.command(Op::sda_drive,2);
        check(reply.status==fault,"unknown SDA drive faults production worker session");
        auto snap=confirmed(client,reply.boundary,reply.value);
        check(snap.state==State::faulted && std::string(snap.diagnostic).find("binary RTL input sda received X")!=std::string::npos,"fault retained with specific diagnostic");
        const auto time=reply.time_ps;
        check(client.command(Op::resume).status==fault && client.command(Op::inputs,255,31).status==fault,"fault stops normal advancement and admission");
        check(client.command(Op::status).time_ps==time,"fault preserves last committed sample");
        completed(client,Op::shutdown);
    } else if(test=="cycles") {
        const auto fd_count=[&] { return std::distance(std::filesystem::directory_iterator("/proc/"+std::to_string(server.pid)+"/fd"),std::filesystem::directory_iterator{}); };
        const auto before=fd_count(); uint64_t previous=client.generation();
        const auto maps=[&] { std::ifstream stream("/proc/"+std::to_string(server.pid)+"/maps"); std::string line; unsigned count=0; while(std::getline(stream,line)) if(line.find("memfd:vzlab-ipc")!=std::string::npos) ++count; return count; };
        const auto before_maps=maps();
        for(unsigned n=0;n<20;++n) {
            vzlab::control::Client current(server.path); completed(current,Op::status);
            completed(current,Op::restart);
            vzlab::control::Client fresh(server.path); check(fresh.generation()!=previous,"restart generation unique"); previous=fresh.generation(); completed(fresh,Op::status);
        }
        poll(nullptr,0,30); check(fd_count()<=before,"repeated restart descriptor cleanup");
        check(maps()<=before_maps,"repeated restart mapping cleanup");
        std::ifstream children("/proc/"+std::to_string(server.pid)+"/task/"+std::to_string(server.pid)+"/children");
        std::vector<int> pids; int child; while(children>>child) pids.push_back(child);
        check(pids.size()==1,"exactly one current worker, no unreaped old children");
    } else if(test=="disconnect") {
        for(unsigned n=0;n<20;++n) {
            { vzlab::control::Client transient(server.path); Message request; request.request_id=1; request.op=Op::inputs; request.value=n; transient.send(request); }
            vzlab::control::Client replacement(server.path); auto reply=completed(replacement,Op::status);
            check(reply.op==Op::status,"client slot reuse cannot receive old acknowledgement");
        }
        check(completed(client,Op::status).status==ok,"other client survives disconnect churn");
    } else throw Error("unknown IPC functional test");
    server.stop();
}
void startup_failure(const std::filesystem::path& build) {
    const auto alias=build/("missing-model-"+std::to_string(getpid())+".so");
    Server server(build,alias); bool observed=false; uint64_t old_generation=0;
    for(unsigned n=0;n<100 && !observed;++n) {
        try {
            vzlab::control::Client client(server.path); old_generation=client.generation(); auto reply=client.command(Op::status);
            observed=reply.status==lost && std::string(reply.diagnostic).find("cannot load compiled model")!=std::string::npos;
        } catch(const Error&) {}
        if(!observed) poll(nullptr,0,10);
    }
    check(observed,"worker startup failure retains root diagnostic");
    std::filesystem::create_symlink(build/"vzlab_semantic_model.so",alias);
    try {
        vzlab::control::Client retry(server.path); completed(retry,Op::restart);
        vzlab::control::Client fresh(server.path); check(fresh.generation()!=old_generation,"startup recovery uses a fresh generation"); completed(fresh,Op::status);
    } catch(...) { std::filesystem::remove(alias); throw; }
    std::filesystem::remove(alias); server.stop();
}
}
int main(int argc,char** argv) {
    try {
        check(argc==3,"usage ipc-tests CASE BUILD"); const std::string test=argv[1];
        if(test=="atomic") atomic_handoff(); else if(test=="ownership" || test=="broken-ownership") ownership(test=="broken-ownership");
        else if(test=="malformed") malformed(); else if(test=="ack-pressure") acknowledgement_pressure(argv[2]);
        else if(test=="startup-failure") startup_failure(argv[2]);
        else if(test=="late-history") test_late_history(argv[2]);
        else if(test=="hello-disconnect") test_hello_disconnect(argv[2]);
        else if(test=="command-pause") test_command_pause(argv[2]);
        else if(test=="full-listener") test_full_listener(argv[2]);
        else functional(argv[2],test);
        std::cout<<"PASS cross-process IPC "<<test<<'\n'; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
