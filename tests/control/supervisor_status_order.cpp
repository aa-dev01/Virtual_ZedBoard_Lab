// PR #29 review regression: the supervisor must relay the analyzer status a
// command produced to the peer region no later than it delivers that command's
// acknowledgement. The production collect() runs unchanged; the only seams are
// the friend and a test-only hook invoked at the instant each ack is delivered.
// At that instant the hook acts as the client: it reads the ack from its
// socket and performs exactly one non-blocking peer-region status poll.
#include "control/supervisor.cpp"
#include <cstdlib>

namespace vzlab::control {
namespace {
void check(bool value,const char* what) { if(!value) throw Error(std::string("ASSERT ")+what); }

struct Observation {
    int controller{-1};
    unsigned deliveries{0};
    bool ack_received{false};
    Message ack{};
    bool status_found{false};
    AnalyzerStatus status{};
};
Observation observed;

struct SupervisorTest {
    static void on_ack_delivered(Supervisor& host,size_t n) {
        ++observed.deliveries;
        observed.ack_received=receive(observed.controller,observed.ack);
        observed.status_found=latest_analyzer_status(host.peers_[n]->shared.region(),host.generation_,observed.status);
    }
    static void worker_status(Supervisor& host,uint64_t seq,uint32_t net) {
        AnalyzerStatus st{}; st.state=AnalyzerState::armed; st.status_seq=seq; st.active_config.net_id=net;
        publish_analyzer_status(host.shared_.region(),st);
    }
    static void worker_ack(Supervisor& host,uint64_t command_id,uint64_t request_id) {
        Message ack; ack.kind=Kind::completed; ack.status=Status::ok;
        ack.generation=host.generation_; ack.command_id=command_id;
        check(push(host.shared_.region().acks,ack),"ack ring capacity");
        host.pending_[command_id-1]=Pending{command_id,request_id,0,Op::analyzer_configure};
        ++host.peers_[0]->pending;
    }
    static void collect_once(Supervisor& host) { observed=Observation{observed.controller}; host.collect(); }
    static void run(const std::filesystem::path& path) {
        Supervisor host(path,"unused-worker","unused-model",ArmConfig{});
        host.generation_=generation(); host.shared_=create_shared(host.generation_,1);
        host.snapshot_.generation=host.generation_;
        // A real owned child keeps the worker lifetime live (collect() is a
        // no-op for a dead generation). No SystemC execution is claimed.
        host.pid_=fork(); check(host.pid_>=0,"owned worker child");
        if(!host.pid_) {
            sigset_t empty; sigemptyset(&empty); sigprocmask(SIG_SETMASK,&empty,nullptr);
            for(;;) ::pause();
        }
        host.pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,host.pid_,0)));
        check(bool(host.pidfd_),"owned child pidfd");
        int sockets[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,sockets),"controller socketpair");
        Peer peer; peer.socket=Fd(sockets[0]); peer.shared=create_shared(host.generation_,2);
        host.peers_[0]=std::move(peer); Fd controller(sockets[1]);
        observed.controller=controller.value;
        host.ack_delivered_hook_=&SupervisorTest::on_ack_delivered;
        AnalyzerStatus drained{};

        // 1. Worker order: status published, then ack pushed; one collect()
        //    pass sees both. The client's first post-ack poll must find it.
        worker_status(host,5,11); worker_ack(host,1,100);
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received,"ack delivered once");
        check(observed.ack.kind==Kind::completed && observed.ack.request_id==100,"ack identity");
        check(observed.status_found,"status visible in peer region when the ack is delivered");
        check(observed.status.status_seq==5 && observed.status.active_config.net_id==11,"relayed status is the command's");

        // 2. Idle worker, status already relayed by an earlier pass: the ack
        //    is still delivered (no deadlock waiting for a new status).
        worker_status(host,6,12);
        collect_once(host); // relays seq 6 without any ack
        check(observed.deliveries==0,"no ack, no delivery");
        check(latest_analyzer_status(host.peers_[0]->shared.region(),host.generation_,drained) && drained.status_seq==6,"pre-ack status relayed");
        worker_ack(host,2,101);
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==101,"idle-worker ack delivered");
        check(!observed.status_found,"no duplicate status fabricated");

        // 3. A worker status write that never completes is waited for only
        //    boundedly: the ack is still delivered, and the status is relayed
        //    by the pass after the write lands.
        auto& slot=host.shared_.region().analyzer.status_slots[0];
        check(claim(slot.ownership,free_slot,writing),"simulate in-flight worker status write");
        worker_ack(host,3,102);
        const uint64_t t0=monotonic_ns();
        collect_once(host);
        check(monotonic_ns()-t0<500'000'000u,"bounded wait for in-flight status write");
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==102,"ack delivered despite stuck write");
        AnalyzerStatus late{}; late.state=AnalyzerState::armed; late.status_seq=7; late.active_config.net_id=13;
        slot.value=late; store(slot.ownership,ready);
        collect_once(host);
        check(latest_analyzer_status(host.peers_[0]->shared.region(),host.generation_,drained) && drained.status_seq==7,"late status relayed next pass");

        check(std::none_of(host.pending_.begin(),host.pending_.end(),[](auto& p){return bool(p);}),"pending obligations settled");
        check(host.peers_[0]->pending==0 && host.peers_[0]->output.empty(),"no undelivered acks");
        std::cout<<"PASS supervisor relays analyzer status before delivering command acks\n";
    }
};
}
}
int main() {
    const auto root=std::getenv("VZLAB_CONTROL_TEST_ROOT");
    std::string name=((root?std::filesystem::path(root):std::filesystem::path("/tmp"))/"vzstatus-XXXXXX").string();
    const auto dir=mkdtemp(name.data());
    if(!dir) return 2;
    try {
        vzlab::control::SupervisorTest::run(std::filesystem::path(dir)/"control");
        std::filesystem::remove_all(dir); return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; std::filesystem::remove_all(dir); return 1; }
}
