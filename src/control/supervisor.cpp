#include "control/client.hpp"
#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <deque>
#include <iostream>
#include <optional>
#include <poll.h>
#include <spawn.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;

namespace vzlab::control {
namespace {
using namespace ipc;
struct Peer { Fd socket; Shared shared; std::deque<Message> output; size_t pending{}; };
struct Pending { uint64_t id{},request{}; size_t peer{}; Op op{}; };
class Supervisor {
public:
    Supervisor(std::filesystem::path path,std::filesystem::path worker,std::filesystem::path model)
        :path_(std::move(path)),worker_(std::move(worker)),model_(std::move(model)),listener_(ipc::listen(path_)) {
        sigset_t mask; sigemptyset(&mask); sigaddset(&mask,SIGINT); sigaddset(&mask,SIGTERM);
        if(sigprocmask(SIG_BLOCK,&mask,&old_mask_)<0) throw Error("signal mask failed");
        signals_=Fd(signalfd(-1,&mask,SFD_NONBLOCK|SFD_CLOEXEC));
        if(!signals_) throw Error("signalfd failed");
    }
    ~Supervisor() { stop_child(); ::unlink(path_.c_str()); sigprocmask(SIG_SETMASK,&old_mask_,nullptr); }
    void start() {
        generation_=ipc::generation(); next_id_=1; serial_=0; shared_=create_shared(generation_,1);
        int pair[2]; if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)) throw Error("worker socketpair failed");
        Fd parent(pair[0]),child(pair[1]);
        posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,child.value,198);
        posix_spawnattr_t attr; posix_spawnattr_init(&attr); sigset_t empty; sigemptyset(&empty);
        posix_spawnattr_setsigmask(&attr,&empty); posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSIGMASK);
        std::array<char*,6> args{const_cast<char*>(worker_.c_str()),const_cast<char*>("--worker-fd"),const_cast<char*>("198"),const_cast<char*>("--model"),const_cast<char*>(model_.c_str()),nullptr};
        const int result=posix_spawn(&pid_,worker_.c_str(),&actions,&attr,args.data(),environ);
        posix_spawn_file_actions_destroy(&actions); posix_spawnattr_destroy(&attr);
        if(result) { pid_=-1; throw Error("cannot spawn simulation worker: "+std::to_string(result)); }
        parent_=std::move(parent); pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,pid_,0)));
        if(!pidfd_) { stop_child(); throw Error("pidfd_open is required for confirmed worker lifetime"); }
        Message hello; hello.kind=Kind::hello; hello.generation=generation_;
        if(!ipc::send(parent_.value,hello,{shared_.memory.value,shared_.notify.value,shared_.response.value})) throw Error("worker setup backpressure");
        snapshot_={}; snapshot_.generation=generation_; snapshot_.worker_pid=pid_; snapshot_.state=State::paused;
        std::cout<<"worker_started pid="<<pid_<<" generation="<<generation_<<std::endl;
    }
    int run() {
        start(); bool finish=false;
        while(!finish) {
            std::vector<pollfd> pollers{{listener_.value,POLLIN,0},{signals_.value,POLLIN,0},
                {pidfd_.value,POLLIN,0},{shared_.response.value,POLLIN,0}};
            for(auto& peer:peers_) pollers.push_back({peer?peer->socket.value:-1,static_cast<short>(peer?((peer->output.size()+2*peer->pending<62?POLLIN:0)|(!peer->output.empty()?POLLOUT:0)):0),0});
            int rc; do { rc=poll(pollers.data(),pollers.size(),-1); } while(rc<0 && errno==EINTR);
            if(rc<0) throw Error("supervisor poll failed");
            if(pollers[1].revents) { finish=true; continue; }
            if(pollers[3].revents) { ipc::drain(shared_.response.value); collect(); }
            if(pid_>0 && pollers[2].revents) { collect(); exited_child(); }
            if(pollers[0].revents) accept_peer();
            for(size_t i=0;i<peers_.size();++i) if(peers_[i]) {
                try {
                    const auto events=pollers[i+4].revents;
                    if(events&(POLLERR|POLLHUP)) { close_peer(i); continue; }
                    if(events&POLLOUT) flush(*peers_[i]);
                    if(events&POLLIN) {
                        Message request;
                        if(ipc::receive(peers_[i]->socket.value,request)) finish=handle(i,request)||finish;
                    }
                } catch(const std::exception& e) { std::cerr<<"client_lost "<<e.what()<<'\n'; close_peer(i); }
            }
        }
        return 0;
    }
private:
    void flush(Peer& peer) { while(!peer.output.empty() && ipc::send(peer.socket.value,peer.output.front())) peer.output.pop_front(); }
    void accept_peer() {
        Fd socket(accept4(listener_.value,nullptr,nullptr,SOCK_CLOEXEC|SOCK_NONBLOCK)); if(!socket) return;
        size_t index=0; while(index<peers_.size() && peers_[index]) ++index;
        if(index==peers_.size()) return;
        Peer peer; peer.socket=std::move(socket); peer.shared=create_shared(generation_,2);
        if(pid_<0) store(peer.shared.region().alive,0);
        Message hello; hello.kind=Kind::hello; hello.generation=generation_; hello.value=pid_>0?pid_:0;
        if(!ipc::send(peer.socket.value,hello,{peer.shared.memory.value,peer.shared.notify.value})) return;
        publish(peer.shared.region(),snapshot_); notify(peer.shared.notify.value); peers_[index]=std::move(peer);
    }
    void close_peer(size_t n) {
        if(peers_[n]) store(peers_[n]->shared.region().alive,0);
        // Pending entries keep an outcome obligation until the worker completes,
        // but must never be delivered to a new client reusing this array slot.
        for(auto& p:pending_) if(p && p->peer==n) p->peer=peers_.size();
        peers_[n].reset();
    }
    bool handle(size_t n,Message request) {
        auto& peer=*peers_[n];
        Message reply=request; reply.generation=generation_; reply.kind=Kind::completed;
        reply.time_ps=snapshot_.time_ps; reply.boundary=snapshot_.boundary;
        if(request.kind!=Kind::request || !request.request_id) reply.status=Status::invalid;
        else if(request.generation!=generation_) reply.status=Status::stale;
        else if(request.op==Op::restart || request.op==Op::server_stop) {
            stop_child(); // Confirmed death before any descriptor/generation reuse.
            const bool restart=request.op==Op::restart;
            if(restart) start();
            reply.extra=generation_; reply.status=Status::ok;
            // This connection receives a final response where possible. EOF is
            // an explicit session-loss outcome for every other old request.
            try { ipc::send(peer.socket.value,reply); } catch(...) {}
            lose_clients("cold restart or supervisor shutdown"); return !restart;
        } else if(pid_<0) {
            reply.status=Status::lost; std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",snapshot_.diagnostic);
        } else {
            auto slot=std::find_if(pending_.begin(),pending_.end(),[](auto& p){return !p;});
            if(slot==pending_.end() || peer.output.size()+2*peer.pending>=60 || next_id_==UINT64_MAX || full(shared_.region().commands)) reply.status=Status::again;
            else {
                request.command_id=next_id_++; request.generation=generation_;
                if(!push(shared_.region().commands,request)) throw Error("reserved command capacity changed");
                *slot=Pending{request.command_id,request.request_id,n,request.op}; ++peer.pending;
                reply.kind=Kind::accepted; reply.command_id=request.command_id; notify(shared_.notify.value);
            }
        }
        peer.output.push_back(reply); flush(peer); return false;
    }
    void collect() {
        Message ack;
        while(pop(shared_.region().acks,ack)) {
            if(ack.generation!=generation_) throw Error("stale worker acknowledgement");
            auto it=std::find_if(pending_.begin(),pending_.end(),[&](auto& p){return p && p->id==ack.command_id;});
            if(it==pending_.end()) throw Error("unknown worker acknowledgement");
            const auto p=**it; it->reset();
            if(p.peer<peers_.size() && peers_[p.peer]) {
                auto& peer=*peers_[p.peer]; --peer.pending; ack.request_id=p.request;
                peer.output.push_back(ack);
                try { flush(peer); } catch(...) { close_peer(p.peer); }
            }
        }
        notify(shared_.notify.value); // Also wakes a worker blocked on ack capacity.
        if(latest(shared_.region(),generation_,snapshot_)) {
            snapshot_.serial=++serial_;
            for(auto& peer:peers_) if(peer) { publish(peer->shared.region(),snapshot_); notify(peer->shared.notify.value); }
        }
    }
    void lose_clients(const std::string& why) {
        for(auto& peer:peers_) if(peer) store(peer->shared.region().alive,0);
        for(auto& pending:pending_) {
            if(pending && pending->peer<peers_.size() && peers_[pending->peer]) {
                Message reply; reply.kind=Kind::session_lost; reply.status=Status::lost;
                reply.generation=peers_[pending->peer]->shared.region().header.generation;
                reply.command_id=pending->id; reply.request_id=pending->request;
                std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",why.c_str());
                try { ipc::send(peers_[pending->peer]->socket.value,reply); } catch(...) {}
            }
            pending.reset();
        }
        for(size_t n=0;n<peers_.size();++n) close_peer(n);
    }
    void exited_child() {
        int status{}; if(waitpid(pid_,&status,WNOHANG)!=pid_) return;
        std::cout<<"worker_exit pid="<<pid_<<" wait_status="<<status<<std::endl;
        snapshot_.state=State::exited;
        std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"worker exited, wait status %d; cold restart required",status);
        store(shared_.region().alive,0); pid_=-1; pidfd_=Fd{}; parent_=Fd{};
        lose_clients(snapshot_.diagnostic);
    }
    void stop_child() noexcept {
        if(pid_<=0) return;
        kill(pid_,SIGTERM);
        if(!ipc::wait(pidfd_.value,500)) kill(pid_,SIGKILL);
        int status{}; while(waitpid(pid_,&status,0)<0 && errno==EINTR) {}
        if(shared_.memory) store(shared_.region().alive,0);
        pid_=-1; pidfd_=Fd{}; parent_=Fd{};
    }
    std::filesystem::path path_,worker_,model_;
    Fd listener_,signals_,pidfd_,parent_; sigset_t old_mask_{}; pid_t pid_{-1};
    Shared shared_; uint64_t generation_{},next_id_{1},serial_{}; Snapshot snapshot_;
    std::array<std::optional<Peer>,8> peers_;
    std::array<std::optional<Pending>,queue_size> pending_;
};
}
int supervise(const std::filesystem::path& socket,const std::filesystem::path& worker,const std::filesystem::path& model) { return Supervisor(socket,worker,model).run(); }
} // namespace vzlab::control
