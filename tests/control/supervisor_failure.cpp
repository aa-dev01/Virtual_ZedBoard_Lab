// Focused production failure-path fixture. The only access seam is a friend;
// handle(), loss reconciliation, socket flushing and ArmPair controls are real.
#include "control/supervisor.cpp"
#include <cstdlib>
#include <fstream>

namespace vzlab::control {
namespace {
void check(bool value,const char* what) { if(!value) throw Error(std::string("ASSERT ")+what); }
struct SupervisorTest {
    static void run(const std::filesystem::path& path,Op op) {
        ArmConfig config; config.enabled=true;
        Supervisor host(path,"unused-worker","unused-model",config);
        host.generation_=generation(); host.shared_=create_shared(host.generation_,1);
        host.snapshot_.generation=host.generation_; host.snapshot_.mode=1;
        // A real owned child establishes a live worker lifetime. No SystemC or
        // QEMU execution is claimed by this small failure fixture.
        host.pid_=fork(); check(host.pid_>=0,"owned worker child");
        if(!host.pid_) {
            sigset_t empty; sigemptyset(&empty); sigprocmask(SIG_SETMASK,&empty,nullptr);
            for(;;) ::pause();
        }
        const auto child=host.pid_;
        host.pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,child,0)));
        check(bool(host.pidfd_),"owned child pidfd");
        std::array<Fd,2> controllers;
        for(size_t n=0;n<2;++n) {
            int sockets[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,sockets),"controller socketpair");
            Peer peer; peer.socket=Fd(sockets[0]); peer.shared=create_shared(host.generation_,2);
            peer.pending=1; host.peers_[n]=std::move(peer); controllers[n]=Fd(sockets[1]);
            host.pending_[n]=Pending{n+1,100+n,n,Op::inputs};
        }
        Message queued; queued.kind=Kind::accepted; queued.request_id=100;
        queued.generation=host.generation_; host.peers_[0]->output.push_back(queued);
        controllers[0]=Fd{}; // closed controller with output waiting to flush
        Message request; request.op=op; request.generation=host.generation_; request.request_id=200;
        // ArmPair has no QEMU: its actual pause/resume fails. lose_clients()
        // then flushes the closed peer, destroying the record in this call.
        check(!host.handle(0,request),"failed control keeps supervisor alive");
        check(!host.peers_[0] && bool(host.peers_[1]),"disconnected slot closed, other controller retained");
        check(host.pid_==-1 && host.snapshot_.state==State::exited,"failure reaps child and exits platform");
        check(!std::filesystem::exists("/proc/"+std::to_string(child)),"child is reaped");
        check(!load(host.shared_.region().alive),"failed worker mapping invalidated");
        check(std::none_of(host.pending_.begin(),host.pending_.end(),[](auto& p){return bool(p);}),"pending obligations reconciled");
        check(host.peers_[1]->pending==0,"survivor has zero pending count");
        Message loss; check(receive(controllers[1].value,loss),"survivor receives pending outcome");
        check(loss.kind==Kind::session_lost && loss.status==Status::lost && loss.request_id==101,"correct loss identity");
        host.lose_clients("repeat loss must not duplicate outcomes",false);
        check(!receive(controllers[1].value,loss),"exactly one pending loss outcome");
        request.op=Op::status; request.request_id=201;
        check(!host.handle(1,request),"remaining control channel usable");
        check(receive(controllers[1].value,loss) && loss.kind==Kind::completed && loss.request_id==201 && loss.status==Status::lost,"honest status reply after failure");
        std::cout<<"PASS disconnected failed "<<(op==Op::pause?"pause":"resume")
                 <<" production loss reconciliation; survivor usable; pending outcome once\n";
    }
};
}
}
int main(int argc,char** argv) {
    const auto root=std::getenv("VZLAB_CONTROL_TEST_ROOT");
    std::string name=((root?std::filesystem::path(root):std::filesystem::path("/tmp"))/"vzcontrol-XXXXXX").string();
    const auto dir=mkdtemp(name.data());
    if(!dir) return 2;
    try {
        if(argc!=2 || (std::string(argv[1])!="pause" && std::string(argv[1])!="resume")) throw vzlab::ipc::Error("pause or resume required");
        vzlab::control::SupervisorTest::run(std::filesystem::path(dir)/"control",std::string(argv[1])=="pause"?vzlab::ipc::Op::pause:vzlab::ipc::Op::resume);
        std::filesystem::remove_all(dir); return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; std::filesystem::remove_all(dir); return 1; }
}
