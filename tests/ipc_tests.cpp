#include "control/client.hpp"
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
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
    r.header.acks_offset++; bad(); r.header.slots_offset++; bad(); r.header.slot_bytes++; bad();
    r.header.slot_count++; bad(); r.header.capacity++; bad(); r.header.role++; bad();
    rejects([&]{validate(r,0,1);},"zero generation rejected");
    store(r.commands.head,99); Message msg; rejects([&]{push(r.commands,msg);},"corrupt counters rejected");
    Snapshot snapshot; snapshot.generation=original.generation+1; publish(r,snapshot);
    rejects([&]{latest(r,original.generation,snapshot);},"stale snapshot rejected");
    // Actual SCM_RIGHTS setup rejects an ordinary pipe used as an eventfd.
    int sockets[2],pipes[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets) && !pipe(pipes),"malformed descriptor fixture");
    Fd a(sockets[0]),b(sockets[1]),read_pipe(pipes[0]),write_pipe(pipes[1]);
    auto client=create_shared(generation(),2); msg.kind=Kind::hello; msg.generation=client.region().header.generation;
    check(send(a.value,msg,{client.memory.value,read_pipe.value}),"send malformed notification");
    rejects([&]{Message hello; receive_shared(b.value,2,hello);},"non-eventfd descriptor rejected");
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
    explicit Server(std::filesystem::path dir):build(std::move(dir)) {
        path=build/("ipc-"+std::to_string(getpid())+".sock");
        pid=fork(); check(pid>=0,"fork supervisor");
        if(!pid) { execl((build/"vzlabctl").c_str(),"vzlabctl","--socket",path.c_str(),"serve",nullptr); _exit(127); }
        for(unsigned n=0;n<150;++n) { if(std::filesystem::exists(path)) return; poll(nullptr,0,20); }
        throw Error("supervisor startup timed out");
    }
    ~Server() { if(pid>0) { kill(pid,SIGTERM); int status; waitpid(pid,&status,0); } }
    void stop() { vzlab::control::Client client(path); check(client.command(Op::server_stop).status==ok,"stop supervisor"); child_ok(pid); pid=-1; check(!std::filesystem::exists(path),"socket cleanup"); }
};
Snapshot confirmed(vzlab::control::Client& client,uint64_t boundary=0) {
    Snapshot snapshot;
    for(unsigned n=0;n<200;++n) {
        if(client.snapshot(snapshot) && snapshot.boundary>=boundary) return snapshot;
        wait(client.event(),20);
    }
    throw Error("settled snapshot timeout");
}
Message completed(vzlab::control::Client& client,Op op,uint64_t value=0,uint64_t extra=0) {
    auto reply=client.command(op,value,extra); check(reply.status==ok,"functional command status "+std::to_string(reply.status)); return reply;
}
void functional(const std::filesystem::path& build,const std::string& test) {
    Server server(build);
    vzlab::control::Client client(server.path); auto first=completed(client,Op::status);
    auto initial=confirmed(client,first.boundary); check(initial.state==State::paused && initial.time_ps==0,"cold paused snapshot");
    const auto original_generation=client.generation();
    if(test=="responsive") {
        std::vector<uint64_t> pauses;
        for(unsigned n=0;n<20;++n) {
            completed(client,Op::resume); poll(nullptr,0,5);
            const auto start=monotonic_ns(); auto reply=completed(client,Op::pause); pauses.push_back(monotonic_ns()-start);
            check(pauses.back()<1000000000,"responsive free-run pause");
            auto paused_snapshot=confirmed(client,reply.boundary);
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
        vzlab::control::Client other(server.path); size_t accepted=0,rejected=0;
        std::array<std::vector<Message>,2> requests;
        for(size_t n=0;n<40;++n) {
            auto& peer=n%2?other:client; Message request; request.request_id=n+100; request.op=Op::inputs; request.value=n; request.extra=n&1;
            check(peer.send(request),"client socket admission");
            bool observed=false;
            for(unsigned trial=0;trial<150 && !observed;++trial) {
                for(auto reply:peer.receive()) if(reply.request_id==request.request_id) {
                    if(reply.kind==Kind::accepted) { ++accepted; requests[n%2].push_back(reply); }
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
                    check(reply.time_ps>prior,"input transitions receive distinct admission times"); prior=reply.time_ps; ++received;
                }
                if(received<requests[p].size()) check(wait(peer.socket(),3000),"completion wakeup");
            }
        }
        auto snap=confirmed(client,32); check(snap.signals[4].bits==1,"last admitted press transition retained");
    } else if(test=="slow-reader") {
        for(size_t n=0;n<snapshot_slots;++n) {
            completed(client,Op::status);
            bool owned=false;
            for(unsigned trial=0;trial<100 && !owned;++trial) {
                for(auto& slot:client.region().slots) if(claim(slot.ownership,ready,reading)) { owned=true; break; }
                if(!owned) wait(client.event(),10);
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
        auto reply=completed(client,Op::status); auto snap=confirmed(client,reply.boundary);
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
        auto fresh_status=completed(fresh,Op::status); auto snap=confirmed(fresh,fresh_status.boundary);
        check(snap.time_ps==0 && snap.signals[4].bits==0,"pending input not replayed");
        rejects([&]{latest(client.region(),fresh.generation(),snap);},"stale snapshot reference rejected");
        Message old; old.generation=original_generation; old.request_id=456; old.op=Op::resume;
        check(send(fresh.socket(),old),"send old generation command");
        check(wait(fresh.socket(),3000),"stale command outcome"); auto responses=fresh.receive();
        check(responses.size()==1 && responses[0].status==stale,"old command rejected");
    } else if(test=="cycles") {
        const auto fd_count=[&] { return std::distance(std::filesystem::directory_iterator("/proc/"+std::to_string(server.pid)+"/fd"),std::filesystem::directory_iterator{}); };
        const auto before=fd_count(); uint64_t previous=client.generation();
        for(unsigned n=0;n<20;++n) {
            vzlab::control::Client current(server.path); completed(current,Op::status);
            completed(current,Op::restart);
            vzlab::control::Client fresh(server.path); check(fresh.generation()!=previous,"restart generation unique"); previous=fresh.generation(); completed(fresh,Op::status);
        }
        poll(nullptr,0,30); check(fd_count()<=before,"repeated restart descriptor cleanup");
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
}
int main(int argc,char** argv) {
    try {
        check(argc==3,"usage ipc-tests CASE BUILD"); const std::string test=argv[1];
        if(test=="atomic") atomic_handoff(); else if(test=="ownership" || test=="broken-ownership") ownership(test=="broken-ownership");
        else if(test=="malformed") malformed(); else if(test=="ack-pressure") acknowledgement_pressure(argv[2]);
        else functional(argv[2],test);
        std::cout<<"PASS cross-process IPC "<<test<<'\n'; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
