#include "control/client.hpp"
#include <csignal>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <set>
#include <unistd.h>

using namespace vzlab;
namespace {
void check(bool value,const std::string& what) { if(!value) throw ipc::Error("ASSERT "+what); }
bool stopped(uint64_t pid) {
    std::ifstream f("/proc/"+std::to_string(pid)+"/status"); std::string line;
    while(std::getline(f,line)) if(line.starts_with("State:")) return line.find("T (stopped)")!=std::string::npos;
    throw ipc::Error("ASSERT expected live owned process");
}
void wait_state(uint64_t pid,bool stop) {
    const auto end=ipc::monotonic_ns()+1000000000;
    while(stopped(pid)!=stop) { check(ipc::monotonic_ns()<end,"process state deadline"); poll(nullptr,0,1); }
}
ipc::Snapshot snapshot(control::Client& c,const ipc::Message& ack) {
    ipc::Snapshot s; const auto end=ipc::monotonic_ns()+2000000000;
    do {
        if(c.snapshot(s) && s.serial>=ack.value && s.boundary>=ack.boundary) return s;
        check(ipc::monotonic_ns()<end,"assigned publication deadline"); ipc::wait(c.event(),5);
    } while(true);
}
struct Thaw { uint64_t pid{}; ~Thaw(){if(pid) kill(pid_t(pid),SIGCONT);} };
void ordering(const char* path) {
    control::Client first(path),other(path);
    for(const bool two_clients:{false,true}) for(const auto earlier:{ipc::Op::pause,ipc::Op::resume}) {
        const auto later=earlier==ipc::Op::pause?ipc::Op::resume:ipc::Op::pause;
        const auto setup=first.command(later); check(setup.status==ipc::ok,"initial opposite mode");
        const auto initial=snapshot(first,setup); check(initial.mode==1,"real ARM production session");
        check(!kill(pid_t(initial.worker_pid),SIGSTOP),"delay real kernel owner");
        Thaw thaw{initial.worker_pid}; wait_state(initial.worker_pid,true);
        // Both records are submitted before consuming any acceptance/completion.
        // With two clients wait for first acceptance to establish broker order.
        control::Client& second=two_clients?other:first;
        ipc::Message a; a.request_id=1000+unsigned(two_clients)*100+unsigned(earlier)*10; a.op=earlier;
        ipc::Message b; b.request_id=a.request_id+1; b.op=later;
        check(first.send(a),"first pipelined admission");
        bool accepted=false,rejected=false,completed=false;
        auto consume=[&](control::Client& c) {
            for(const auto& m:c.receive()) {
                if(m.request_id==a.request_id) {
                    check(m.kind==ipc::Kind::accepted && !accepted,"first transition accepted exactly once while owner held"); accepted=true;
                } else if(m.request_id==b.request_id) {
                    check(m.kind==ipc::Kind::completed && m.status==ipc::again && m.command_id==0 && !rejected,"overlapping transition rejected before effects"); rejected=true;
                } else throw ipc::Error("ASSERT unexpected response identity");
            }
        };
        if(two_clients) {
            const auto end=ipc::monotonic_ns()+1000000000;
            while(!accepted) { consume(first); check(ipc::monotonic_ns()<end,"first acceptance deadline"); ipc::wait(first.socket(),2); }
        }
        check(second.send(b),"second pipelined request");
        const auto end=ipc::monotonic_ns()+2000000000;
        while(!accepted || !rejected) {
            consume(first); if(two_clients) consume(other);
            check(ipc::monotonic_ns()<end,"pipelined outcome deadline"); poll(nullptr,0,1);
        }
        wait_state(initial.qemu_pid,earlier==ipc::Op::pause);
        // The delayed owner cannot have completed the first transition. QEMU
        // must retain its first state throughout this independent wall window.
        for(unsigned n=0;n<20;++n) {
            check(stopped(initial.qemu_pid)==(earlier==ipc::Op::pause),"later control did not bypass worker FIFO");
            consume(first); if(two_clients) consume(other); poll(nullptr,0,1);
        }
        check(!kill(pid_t(initial.worker_pid),SIGCONT),"release real owner"); thaw.pid=0;
        ipc::Message ack; const auto completion_end=ipc::monotonic_ns()+2000000000;
        while(!completed) {
            for(const auto& m:first.receive()) {
                check(m.request_id==a.request_id && m.kind==ipc::Kind::completed && m.status==ipc::ok && !completed,"one successful transition completion");
                ack=m;completed=true;
            }
            check(ipc::monotonic_ns()<completion_end,"worker transition completion deadline"); if(!completed)ipc::wait(first.socket(),2);
        }
        const auto state=snapshot(first,ack);
        check(state.state==(earlier==ipc::Op::pause?ipc::paused:ipc::running),"assigned worker mode publication");
        check(stopped(initial.qemu_pid)==(earlier==ipc::Op::pause),"joint QEMU/PL state at acknowledged boundary");
        if(earlier==ipc::Op::pause) {
            poll(nullptr,0,10);const auto status=first.command(ipc::Op::status);
            check(snapshot(first,status).time_ps==state.time_ps,"paused boundary does not advance");
        }
        // Explicit retry is a new request; the rejected request was not queued
        // for hidden replay. It can now change the joint state successfully.
        const auto retry=second.command(later);check(retry.status==ipc::ok,"explicit later retry succeeds");
        const auto final=snapshot(second,retry);
        check(final.state==(later==ipc::Op::pause?ipc::paused:ipc::running),"retry worker state");
        wait_state(initial.qemu_pid,later==ipc::Op::pause);
        std::cout<<"PASS production FIFO clients="<<(two_clients?2:1)<<" first="<<unsigned(earlier)<<" later="<<unsigned(later)
                 <<" boundary="<<ack.boundary<<" time_ps="<<ack.time_ps<<" rejected-before-effects=1 joint-state=1\n";
    }
    const auto setup=first.command(ipc::Op::resume);check(setup.status==ipc::ok,"disconnect setup");
    const auto initial=snapshot(first,setup);
    check(!kill(pid_t(initial.worker_pid),SIGSTOP),"hold owner for disconnected initiator");
    Thaw thaw{initial.worker_pid};wait_state(initial.worker_pid,true);
    {
        control::Client departing(path);ipc::Message pause;pause.op=ipc::Op::pause;pause.request_id=9000;
        check(departing.send(pause),"departing initiator sends transition");
        const auto end=ipc::monotonic_ns()+1000000000;bool accepted=false;
        while(!accepted) {
            for(const auto& m:departing.receive()) {check(m.kind==ipc::Kind::accepted && m.request_id==9000,"departing transition acceptance");accepted=true;}
            check(ipc::monotonic_ns()<end,"departing admission deadline");if(!accepted)ipc::wait(departing.socket(),2);
        }
    }
    // A new connection may reuse the departed slot. Its existence cannot erase
    // the earlier transition or acquire that controller's pending outcome.
    control::Client replacement(path);
    const auto rejected=replacement.command(ipc::Op::resume);check(rejected.status==ipc::again,"disconnect retains mode barrier");
    wait_state(initial.qemu_pid,true);
    check(!kill(pid_t(initial.worker_pid),SIGCONT),"release disconnected transition owner");thaw.pid=0;
    const auto end=ipc::monotonic_ns()+2000000000;ipc::Message resumed;
    do {
        resumed=other.command(ipc::Op::resume);
        check(resumed.status==ipc::ok || resumed.status==ipc::again,"explicit retry after disconnected transition");
        check(ipc::monotonic_ns()<end,"orphaned mode completion releases barrier");
        if(resumed.status==ipc::again)poll(nullptr,0,1);
    }while(resumed.status==ipc::again);
    check(snapshot(other,resumed).state==ipc::running,"later transition completes after departed initiator");
    check(replacement.receive().empty(),"old completion not routed to reused slot");
    std::cout<<"PASS production transition barrier survives client disconnect and slot reuse\n";
}
void failed_restart(const char* path,const char* diagnostic) {
    control::Client old(path); const auto generation=old.generation();
    const auto reply=old.command(ipc::Op::restart,0,0,10000);
    check(reply.kind==ipc::Kind::completed && reply.status==ipc::fault,"restart failure is explicit");
    check(std::string(reply.diagnostic).find(diagnostic)!=std::string::npos,"root failure diagnostic preserved");
    check(reply.extra && reply.extra!=generation && !ipc::load(old.region().alive),"old generation invalidated");
    std::cout<<"PASS restart rollback response generation="<<reply.extra<<" diagnostic="<<reply.diagnostic<<'\n';
}
void failed_state(const char* path) {
    control::Client retry(path);
    const auto status=retry.command(ipc::Op::status); check(status.status==ipc::lost,"failed platform cannot accept ordinary work");
    ipc::Snapshot s;check(retry.snapshot(s) && s.state==ipc::exited,"failed startup is published as exited");
    check(!ipc::load(retry.region().alive),"failed new client mapping invalid");
    check(!s.worker_pid && !s.qemu_pid,"failure publication has no surviving peer identities");
    std::cout<<"PASS listener usable; failed generation="<<retry.generation()<<" worker_pid="<<s.worker_pid<<" qemu_pid="<<s.qemu_pid<<'\n';
}
}
int main(int argc,char** argv) {
    try {
        check(argc>=3,"socket and case required");
        if(std::string(argv[2])=="ordering") ordering(argv[1]);
        else if(std::string(argv[2])=="failed-state") failed_state(argv[1]);
        else {check(argc==4,"root diagnostic required");failed_restart(argv[1],argv[3]);}
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
