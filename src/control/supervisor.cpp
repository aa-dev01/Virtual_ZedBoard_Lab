#include "control/client.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fcntl.h>
#include <iostream>
#include <optional>
#include <memory>
#include <poll.h>
#include <spawn.h>
#include <string_view>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;

namespace vzlab::control {
namespace {
using namespace ipc;
struct HeldAck {
    Message ack{};
    uint64_t required_status_seq{0};
};
struct Peer {
    Fd socket;
    Shared shared;
    std::deque<Message> output;
    std::deque<HeldAck> held_acks;
    size_t pending{};
    uint64_t relayed_status_seq{0};
    VisualMapping visual_shared;
    bool visual_attached{false};
    uint64_t last_visual_epoch{0};
    bool vga_attached{false};
};
struct Pending { uint64_t id{},request{}; size_t peer{}; Op op{}; };
class Supervisor {
public:
    Supervisor(std::filesystem::path path,std::filesystem::path worker,std::filesystem::path model,const ArmConfig& arm)
        :path_(std::move(path)),worker_(std::move(worker)),model_(std::move(model)),listener_(ipc::listen(path_)) {
        sigset_t mask; sigemptyset(&mask); sigaddset(&mask,SIGINT); sigaddset(&mask,SIGTERM);
        if(sigprocmask(SIG_BLOCK,&mask,&old_mask_)<0) throw Error("signal mask failed");
        signals_=Fd(signalfd(-1,&mask,SFD_NONBLOCK|SFD_CLOEXEC));
        if(!signals_) throw Error("signalfd failed");
        if(arm.enabled) arm_=std::make_unique<ArmPair>(arm);
    }
    ~Supervisor() { stop_child(); ::unlink(path_.c_str()); sigprocmask(SIG_SETMASK,&old_mask_,nullptr); }
    void start() {
        // A generation is not usable until every setup step succeeds. This
        // rollback also covers caught restart failures, where no destructor runs.
        try { start_pair(); }
        catch(...) {
            stop_child();
            if(shared_.memory) store(shared_.region().alive,0);
            shared_=Shared{};
            worker_visual_.reset(); last_worker_visual_epoch_=0; retire_worker_vga();
            latest_visual_=BoardVisualState{}; has_latest_visual_=false;
            analyzer_status_=AnalyzerStatus{}; has_analyzer_status_=false;
            snapshot_={}; snapshot_.generation=generation_;
            snapshot_.state=State::exited; snapshot_.mode=arm_?(arm_->mode()):0;
            throw; // retain the original setup diagnostic
        }
    }
private:
    void start_pair() {
        generation_=ipc::generation(); next_id_=1; serial_=0; shared_=create_shared(generation_,1);
        worker_visual_.reset(); last_worker_visual_epoch_=0;
        latest_visual_=BoardVisualState{}; has_latest_visual_=false;
        analyzer_status_=AnalyzerStatus{}; has_analyzer_status_=false;
        {
            std::string visual_err;
            const uint32_t vgen=visual_generation_tag(generation_);
            if(!create_board_visual_shared(vgen,kBoardVisualRoleWorker,worker_visual_,visual_err)) {
                worker_visual_.reset();
                std::cerr<<"vzlabctl: board visual region unavailable (continuing in IPC v11 mode): "<<visual_err<<'\n';
            }
        }
        worker_vga_.reset();
        worker_vga_sealed_=false;
        // VZLAB_VGA_MONITOR=off opts out of the companion VGA region (no fd 201, no capability bit).
        if(const char* vga_env=std::getenv("VZLAB_VGA_MONITOR"); !vga_env || (std::string_view(vga_env)!="off" && std::string_view(vga_env)!="0")) {
            std::string vga_err;
            if(!create_vga_visual_shared(visual_generation_tag(generation_),worker_vga_,vga_err)) {
                worker_vga_.reset();
                std::cerr<<"vzlabctl: VGA monitor region unavailable (continuing without VGA): "<<vga_err<<'\n';
            }
        }
        Fd remote; if(arm_) remote=arm_->start(generation_);
        int pair[2]; if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair)) throw Error("worker socketpair failed");
        Fd parent(pair[0]),child(pair[1]);
        int log_pipe[2]; if(pipe2(log_pipe,O_CLOEXEC|O_NONBLOCK)<0) throw Error("worker diagnostic pipe failed");
        Fd log_read(log_pipe[0]),log_write(log_pipe[1]);
        std::vector<Fd> spawn_fd_guards;
        auto relocate_spawn_fd=[&](int fd) -> int {
            if(fd<0) return fd;
            if(fd==STDERR_FILENO || (fd>=198 && fd<=201)) {
                Fd moved(fcntl(fd,F_DUPFD_CLOEXEC,202));
                if(!moved) throw Error("relocate worker spawn fd failed");
                const int relocated=moved.value;
                spawn_fd_guards.push_back(std::move(moved));
                return relocated;
            }
            return fd;
        };
        const int child_src_fd=relocate_spawn_fd(child.value);
        const int remote_src_fd=arm_?relocate_spawn_fd(remote.value):-1;
        const int visual_src_fd=relocate_spawn_fd(worker_visual_.fd);
        const int vga_src_fd=relocate_spawn_fd(worker_vga_.fd);
        const int log_write_src_fd=relocate_spawn_fd(log_write.value);
        posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,child_src_fd,198);
        if(arm_) posix_spawn_file_actions_adddup2(&actions,remote_src_fd,199);
        if(visual_src_fd>=0) posix_spawn_file_actions_adddup2(&actions,visual_src_fd,200);
        if(vga_src_fd>=0) posix_spawn_file_actions_adddup2(&actions,vga_src_fd,201);
        posix_spawn_file_actions_adddup2(&actions,log_write_src_fd,STDERR_FILENO);
        posix_spawnattr_t attr; posix_spawnattr_init(&attr); sigset_t empty; sigemptyset(&empty);
        posix_spawnattr_setsigmask(&attr,&empty); posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSIGMASK);
        std::vector<char*> args{const_cast<char*>(worker_.c_str()),const_cast<char*>(arm_?"--arm-worker-fd":"--worker-fd"),const_cast<char*>("198"),const_cast<char*>("--model"),const_cast<char*>(model_.c_str())};
        if(arm_) {args.push_back(const_cast<char*>("--remote-fd"));args.push_back(const_cast<char*>("199"));}
        if(visual_src_fd>=0) {args.push_back(const_cast<char*>("--visual-fd"));args.push_back(const_cast<char*>("200"));}
        if(vga_src_fd>=0) {args.push_back(const_cast<char*>("--vga-fd"));args.push_back(const_cast<char*>("201"));}
        args.push_back(nullptr);
        std::vector<std::string> env_storage;for(char** e=environ;*e;++e)if(!std::string(*e).starts_with("VZLAB_ARM_BUS_LOG=") && !std::string(*e).starts_with("VZLAB_DMA_MODEL=") && !std::string(*e).starts_with("VZLAB_ARM_CPUS=") && !std::string(*e).starts_with("VZLAB_SPI_MODEL=") && !std::string(*e).starts_with("VZLAB_SPI_DEVICE=") && !std::string(*e).starts_with("VZLAB_I2C_MODEL=") && !std::string(*e).starts_with("VZLAB_I2C_DEVICE=") && !std::string(*e).starts_with("VZLAB_GEM_ENABLE=") && !std::string(*e).starts_with("VZLAB_GEM_MODE=") && !std::string(*e).starts_with("VZLAB_GEM_ECHO="))env_storage.emplace_back(*e);
        if(arm_ && !arm_->bus_log().empty())env_storage.emplace_back("VZLAB_ARM_BUS_LOG="+arm_->bus_log().string());
        if(arm_)env_storage.emplace_back("VZLAB_ARM_CPUS="+std::to_string(arm_->cpus()));
        if(arm_ && !arm_->i2c_model().empty()){
            env_storage.emplace_back("VZLAB_I2C_MODEL="+arm_->i2c_model().string());
            env_storage.emplace_back("VZLAB_I2C_DEVICE="+arm_->i2c_device().string());
        }
        if(arm_ && !arm_->spi_model().empty()){
            env_storage.emplace_back("VZLAB_SPI_MODEL="+arm_->spi_model().string());
            env_storage.emplace_back("VZLAB_SPI_DEVICE="+arm_->spi_device().string());
        }
        if(arm_ && !arm_->dma_model().empty())env_storage.emplace_back("VZLAB_DMA_MODEL="+arm_->dma_model().string());
        if(arm_ && arm_->gem_profile()){
            env_storage.emplace_back("VZLAB_GEM_ENABLE=1");
            env_storage.emplace_back("VZLAB_GEM_MODE="+(arm_->gem_mode().empty()?"auto":arm_->gem_mode()));
            if(arm_->gem_echo())env_storage.emplace_back("VZLAB_GEM_ECHO=1");
        }
        std::vector<char*> env;for(auto& e:env_storage)env.push_back(e.data());env.push_back(nullptr);
        const int result=posix_spawn(&pid_,worker_.c_str(),&actions,&attr,args.data(),env.data());
        posix_spawn_file_actions_destroy(&actions); posix_spawnattr_destroy(&attr);
        if(result) { pid_=-1; throw Error("cannot spawn simulation worker: "+std::to_string(result)); }
        std::cout<<"worker_spawned pid="<<pid_<<" generation="<<generation_<<std::endl;
        log_=std::move(log_read); log_tail_.clear(); log_forwarded_=0;
        parent_=std::move(parent); pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,pid_,0)));
        if(!pidfd_) { stop_child(); throw Error("pidfd_open is required for confirmed worker lifetime"); }
        Message hello; hello.kind=Kind::hello; hello.generation=generation_;
        if(!ipc::send(parent_.value,hello,{shared_.memory.value,shared_.notify.value,shared_.response.value})) throw Error("worker setup backpressure");
        snapshot_={}; snapshot_.generation=generation_; snapshot_.worker_pid=pid_; snapshot_.state=State::paused;
        if(arm_) {arm_->ready();snapshot_.uart=arm_->terminal_status();snapshot_.mode=arm_->mode();snapshot_.qemu_pid=arm_->pid();
            if(arm_->linux_profile())std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"Linux/PL: cold session; guest boot not started");}
        std::cout<<"worker_started pid="<<pid_<<" generation="<<generation_<<std::endl;
    }
public:
    int run() {
        start(); bool finish=false;
        while(!finish) {
            std::vector<pollfd> pollers{{listener_.value,POLLIN,0},{signals_.value,POLLIN,0},
                {pidfd_.value,POLLIN,0},{shared_.response.value,POLLIN,0},{log_.value,POLLIN,0},
                {arm_?arm_->event():-1,POLLIN,0},{arm_?arm_->uart_event():-1,POLLIN,0},{arm_?arm_->log_event():-1,POLLIN,0},{arm_?arm_->terminal_event():-1,arm_?arm_->terminal_events():short(0),0},
                {arm_?arm_->input_event():-1,POLLOUT,0}};
            for(auto& peer:peers_) pollers.push_back({peer?peer->socket.value:-1,static_cast<short>(peer?((peer->output.size()+peer->held_acks.size()+2*peer->pending<62?POLLIN:0)|(!peer->output.empty()?POLLOUT:0)):0),0});
            const bool holding = pid_ > 0 && has_held_acks();
            int rc; do { rc=poll(pollers.data(),pollers.size(),holding?1:-1); } while(rc<0 && errno==EINTR);
            if(rc<0) throw Error("supervisor poll failed");
            if(pollers[1].revents) { finish=true; continue; }
            if(pollers[4].revents) collect_log();
            if(arm_) arm_->collect();
            if(pollers[3].revents) { ipc::drain(shared_.response.value); collect(); }
            else if(holding) { collect(); }
            if(pid_>0 && pollers[2].revents) { collect(); exited_child(); }
            if(arm_ && pid_>0 && pollers[5].revents) {
                const auto why="QEMU peer exited; whole platform lost; "+arm_->diagnostic();
                stop_child();snapshot_.state=State::exited;
                std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"%s",why.c_str());lose_clients(snapshot_.diagnostic,false);
            }
            if(pollers[0].revents) accept_peer();
            for(size_t i=0;i<peers_.size();++i) if(peers_[i]) {
                try {
                    const auto events=pollers[i+10].revents;
                    if(events&(POLLERR|POLLHUP)) { close_peer(i); continue; }
                    if(events&POLLOUT) flush(*peers_[i]);
                    if(events&POLLIN) {
                        if(!try_handle_visual_attach(i) && !try_handle_vga_attach(i)) {
                            Message request;
                            if(ipc::receive(peers_[i]->socket.value,request)) finish=handle(i,request)||finish;
                        }
                    }
                } catch(const std::exception& e) { std::cerr<<"client_lost "<<e.what()<<'\n'; close_peer(i); }
            }
        }
        return 0;
    }
private:
#ifdef VZLAB_CONTROL_TESTS
    friend struct SupervisorTest;
#endif
    void flush(Peer& peer) { while(!peer.output.empty() && ipc::send(peer.socket.value,peer.output.front())) peer.output.pop_front(); }
    bool try_handle_visual_attach(size_t n) {
        if(!peers_[n]) return false;
        auto& peer=*peers_[n];
        BoardVisualAttachRequest peek{};
        ssize_t peek_n=-1;
        do {
            peek_n=recv(peer.socket.value,&peek,sizeof(peek),MSG_PEEK|MSG_TRUNC|MSG_DONTWAIT);
        } while(peek_n<0 && errno==EINTR);
        if(peek_n!=static_cast<ssize_t>(sizeof(BoardVisualAttachRequest)) || peek.magic_value!=kBoardVisualAttachMagic) {
            return false;
        }

        BoardVisualAttachRequest req{};
        iovec data{&req,sizeof(req)};
        alignas(cmsghdr) char control[CMSG_SPACE(8*sizeof(int))]{};
        msghdr packet{};
        packet.msg_iov=&data;
        packet.msg_iovlen=1;
        packet.msg_control=control;
        packet.msg_controllen=sizeof(control);
        ssize_t got=-1;
        do {
            got=recvmsg(peer.socket.value,&packet,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);
        } while(got<0 && errno==EINTR);
        std::vector<Fd> unexpected_fds;
        if(got>=0) {
            for(auto* c=CMSG_FIRSTHDR(&packet);c!=nullptr;c=CMSG_NXTHDR(&packet,c)) {
                if(c->cmsg_level==SOL_SOCKET && c->cmsg_type==SCM_RIGHTS) {
                    const size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
                    const auto* raw=reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                    for(size_t i=0;i<count;++i) {
                        int rfd=-1;
                        std::memcpy(&rfd,raw+i*sizeof(int),sizeof(int));
                        if(rfd>=0) unexpected_fds.emplace_back(rfd);
                    }
                }
            }
        }
        if(got!=static_cast<ssize_t>(sizeof(req)) || (packet.msg_flags&(MSG_TRUNC|MSG_CTRUNC))!=0 || !unexpected_fds.empty()) {
            throw Error("malformed board visual attach packet");
        }

        const uint32_t expected_gen=visual_generation_tag(generation_);
        BoardVisualAttachReply reply{};
        reply.magic_value=kBoardVisualAttachMagic;
        reply.visual_version=kBoardVisualVersion;
        reply.generation=expected_gen;
        std::string err;

        if(req.visual_version!=kBoardVisualVersion) {
            reply.status=static_cast<uint32_t>(-Status::invalid);
            if(!send_board_visual_attach_reply(peer.socket.value,reply,-1,err)) close_peer(n);
            return true;
        }
        if(expected_gen==0u || req.generation!=expected_gen) {
            reply.status=static_cast<uint32_t>(-Status::stale);
            if(!send_board_visual_attach_reply(peer.socket.value,reply,-1,err)) close_peer(n);
            return true;
        }
        if(peer.visual_attached || pid_<0 || !worker_visual_) {
            reply.status=static_cast<uint32_t>(-Status::invalid);
            if(!send_board_visual_attach_reply(peer.socket.value,reply,-1,err)) close_peer(n);
            return true;
        }

        VisualMapping vm;
        if(!create_board_visual_shared(expected_gen,kBoardVisualRoleClient,vm,err)) {
            reply.status=static_cast<uint32_t>(-Status::fault);
            if(!send_board_visual_attach_reply(peer.socket.value,reply,-1,err)) close_peer(n);
            return true;
        }
        if(worker_visual_.region!=nullptr) {
            BoardVisualState seed{};
            if(read_board_visual(*worker_visual_.region,seed)) {
                latest_visual_=seed;
                has_latest_visual_=true;
            }
        }
        const bool seeded=(has_latest_visual_ && latest_visual_.generation==expected_gen);
        if(seeded) {
            publish_board_visual(*vm.region,latest_visual_,true);
        }
        reply.status=0u;
        reply.reserved=worker_vga_?kBoardVisualAttachCapVga:0u;
        if(send_board_visual_attach_reply(peer.socket.value,reply,vm.fd,err)) {
            peer.visual_shared=std::move(vm);
            peer.visual_attached=true;
            peer.last_visual_epoch=seeded?latest_visual_.epoch:0u;
        } else {
            close_peer(n);
        }
        return true;
    }
    bool try_handle_vga_attach(size_t n) {
        if(!peers_[n]) return false;
        auto& peer=*peers_[n];
        VgaVisualAttachRequest peek{};
        ssize_t peek_n=-1;
        do {
            peek_n=recv(peer.socket.value,&peek,sizeof(peek),MSG_PEEK|MSG_TRUNC|MSG_DONTWAIT);
        } while(peek_n<0 && errno==EINTR);
        if(peek_n!=static_cast<ssize_t>(sizeof(VgaVisualAttachRequest)) || peek.magic_value!=kVgaAttachMagic) {
            return false;
        }
        VgaVisualAttachRequest req{};
        iovec data{&req,sizeof(req)};
        alignas(cmsghdr) char control[CMSG_SPACE(8*sizeof(int))]{};
        msghdr packet{};
        packet.msg_iov=&data;
        packet.msg_iovlen=1;
        packet.msg_control=control;
        packet.msg_controllen=sizeof(control);
        ssize_t got=-1;
        do {
            got=recvmsg(peer.socket.value,&packet,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);
        } while(got<0 && errno==EINTR);
        std::vector<Fd> unexpected_fds;
        if(got>=0) {
            for(auto* c=CMSG_FIRSTHDR(&packet);c!=nullptr;c=CMSG_NXTHDR(&packet,c)) {
                if(c->cmsg_level==SOL_SOCKET && c->cmsg_type==SCM_RIGHTS) {
                    const size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
                    const auto* raw=reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                    for(size_t i=0;i<count;++i) {
                        int rfd=-1;
                        std::memcpy(&rfd,raw+i*sizeof(int),sizeof(int));
                        if(rfd>=0) unexpected_fds.emplace_back(rfd);
                    }
                }
            }
        }
        if(got!=static_cast<ssize_t>(sizeof(req)) || (packet.msg_flags&(MSG_TRUNC|MSG_CTRUNC))!=0 || !unexpected_fds.empty()) {
            throw Error("malformed VGA attach packet");
        }
        const uint32_t expected_gen=visual_generation_tag(generation_);
        VgaVisualAttachReply reply{};
        reply.generation=expected_gen;
        std::string err;
        auto reject=[&](Status status) {
            reply.status=static_cast<uint32_t>(-status);
            if(!send_vga_visual_attach_reply(peer.socket.value,reply,-1,err)) close_peer(n);
            return true;
        };
        if(req.version!=kVgaVisualVersion) return reject(Status::invalid);
        if(expected_gen==0u || req.generation!=expected_gen) return reject(Status::stale);
        if(peer.vga_attached || pid_<0 || !worker_vga_) return reject(Status::invalid);
        Status seal_fail=Status::fault;
        if(!ensure_worker_vga_sealed(seal_fail,err)) return reject(seal_fail);
        Fd read_only;
        if(!reopen_vga_fd_readonly(worker_vga_.fd,read_only,err)) return reject(Status::fault);
        reply.status=0u;
        if(send_vga_visual_attach_reply(peer.socket.value,reply,read_only.value,err)) {
            peer.vga_attached=true;
        } else {
            close_peer(n);
        }
        return true;
    }
    bool ensure_worker_vga_sealed(Status& fail_status,std::string& err) {
        if(worker_vga_sealed_) return true;
        if(!worker_vga_ || worker_vga_.ro()==nullptr || pid_<0) {
            fail_status=Status::fault;
            err="worker VGA region unavailable";
            return false;
        }
        const uint64_t deadline_ns=ipc::monotonic_ns()+500'000'000ULL;
        bool worker_dead=false;
        auto src=ipc::get_vga_source_state(*worker_vga_.ro());
        while(src==ipc::VgaSource::Unbound) {
            siginfo_t si{};
            if(waitid(P_PID,static_cast<id_t>(pid_),&si,WEXITED|WNOHANG|WNOWAIT)==0 && si.si_pid==pid_) {
                worker_dead=true;
                break;
            }
            if(ipc::monotonic_ns()>=deadline_ns) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            src=ipc::get_vga_source_state(*worker_vga_.ro());
        }
        if(src==ipc::VgaSource::Unbound) {
            if(!worker_dead) {
                siginfo_t si{};
                if(waitid(P_PID,static_cast<id_t>(pid_),&si,WEXITED|WNOHANG|WNOWAIT)==0 && si.si_pid==pid_) {
                    worker_dead=true;
                }
            }
            std::cerr<<"vzlabctl: VGA attach "<<(worker_dead?"failed (worker exited)":"deferred (worker still Unbound after 500 ms)")<<'\n';
            fail_status=worker_dead?Status::fault:Status::again;
            err=worker_dead?"worker exited before binding VGA region":"worker VGA region still unbound";
            return false;
        }
        if(src!=ipc::VgaSource::Live && src!=ipc::VgaSource::NoVgaPorts) {
            std::cerr<<"vzlabctl: unexpected worker VGA source state "<<static_cast<unsigned>(src)<<" during attach\n";
            fail_status=Status::fault;
            err="unexpected worker VGA source state";
            return false;
        }
        if(!ipc::seal_vga_visual_future_write(worker_vga_.fd,err)) {
            std::cerr<<"vzlabctl: failed to seal VGA memfd for read-only attach: "<<err<<'\n';
            fail_status=Status::fault;
            return false;
        }
        worker_vga_sealed_=true;
        return true;
    }
    void retire_worker_vga() noexcept {
        if(auto* r=worker_vga_.rw()) set_vga_source_state(*r,VgaSource::Retired);
        worker_vga_.reset();
        worker_vga_sealed_=false;
    }
    void reply_to(size_t n,const Message& reply) {
        // Loss reconciliation may close this slot while flushing other outcomes.
        // Never keep a Peer reference across that operation.
        if(!peers_[n]) return;
        peers_[n]->output.push_back(reply); flush(*peers_[n]);
    }
    bool read_analyzer_slot(uint64_t ord, EventSlot& out_slot) const {
        auto& slot = shared_.region().analyzer.events[ord % analyzer_capacity];
        std::atomic_ref<uint64_t> seq(const_cast<uint64_t&>(slot.write_seq));
        const uint64_t seq1 = seq.load(std::memory_order_acquire);
        if (seq1 % 2 != 0) return false;
        EventSlot copy;
        copy.write_seq = seq1;
        copy.time_ps = slot.time_ps;
        copy.local_delta = slot.local_delta;
        copy.sequence = slot.sequence;
        copy.net_id = slot.net_id;
        copy.flags = slot.flags;
        copy.value = slot.value;
        const uint64_t seq2 = seq.load(std::memory_order_acquire);
        if (seq1 == seq2 && seq1 == 2 * (ord + 1)) {
            out_slot = copy;
            return true;
        }
        return false;
    }
    bool has_held_acks() const noexcept {
        for(const auto& peer:peers_) if(peer && !peer->held_acks.empty()) return true;
        return false;
    }
    void relay_analyzer_status(const AnalyzerStatus& ast) {
        analyzer_status_ = ast;
        has_analyzer_status_ = true;
        for(auto& peer:peers_) if(peer) {
            publish_analyzer_status(peer->shared.region(), ast);
            if(ast.status_seq > peer->relayed_status_seq) peer->relayed_status_seq = ast.status_seq;
            notify(peer->shared.notify.value);
        }
    }
    void release_ready_acks() {
        for(size_t n=0; n<peers_.size(); ++n) {
            if(!peers_[n] || peers_[n]->held_acks.empty()) continue;
            auto& peer=*peers_[n];
            bool released=false;
            while(!peer.held_acks.empty() &&
                  peer.relayed_status_seq >= peer.held_acks.front().required_status_seq) {
                peer.output.push_back(peer.held_acks.front().ack);
                peer.held_acks.pop_front();
                released=true;
            }
            if(released) {
                try { flush(*peers_[n]); } catch(...) { close_peer(n); }
#ifdef VZLAB_CONTROL_TESTS
                if(ack_delivered_hook_ && peers_[n]) ack_delivered_hook_(*this,n);
#endif
            }
        }
    }
    void accept_peer() {
        Fd socket(accept4(listener_.value,nullptr,nullptr,SOCK_CLOEXEC|SOCK_NONBLOCK)); if(!socket) return;
        size_t index=0; while(index<peers_.size() && peers_[index]) ++index;
        if(index==peers_.size()) return;
        Peer peer; peer.socket=std::move(socket); peer.shared=create_shared(generation_,2);
        if(pid_<0) store(peer.shared.region().alive,0);
        Message hello; hello.kind=Kind::hello; hello.generation=generation_; hello.value=pid_>0?pid_:0;
        if(!ipc::send(peer.socket.value,hello,{peer.shared.memory.value,peer.shared.notify.value})) return;
        publish(peer.shared.region(),snapshot_);
        if(pid_>0 && shared_.memory) {
            AnalyzerStatus ast{};
            if(latest_analyzer_status(shared_.region(),generation_,ast)) {
                relay_analyzer_status(ast);
                release_ready_acks();
            }
            if(has_analyzer_status_) {
                publish_analyzer_status(peer.shared.region(),analyzer_status_);
                peer.relayed_status_seq = analyzer_status_.status_seq;
            }
            const uint64_t w_cursor = load(shared_.region().analyzer.write_cursor);
            const uint64_t start = w_cursor > analyzer_capacity ? (w_cursor - analyzer_capacity) : 0;
            for(uint64_t ord = start; ord < w_cursor; ++ord) {
                EventSlot copy;
                if(read_analyzer_slot(ord, copy)) {
                    append_analyzer_event(peer.shared.region(), copy);
                }
            }
        }
        notify(peer.shared.notify.value); peers_[index]=std::move(peer);
    }
    void close_peer(size_t n) {
        if(peers_[n]) store(peers_[n]->shared.region().alive,0);
        // Pending entries keep an outcome obligation until the worker completes,
        // but must never be delivered to a new client reusing this array slot.
        for(auto& p:pending_) if(p && p->peer==n) p->peer=peers_.size();
        peers_[n].reset();
    }
    bool handle(size_t n,Message request) {
        Message reply=request; reply.generation=generation_; reply.kind=Kind::completed;
        reply.time_ps=snapshot_.time_ps; reply.boundary=snapshot_.boundary;
        if(request.kind!=Kind::request || !request.request_id) reply.status=Status::invalid;
        else if(request.generation!=generation_) reply.status=Status::stale;
        else if(request.op==Op::restart || request.op==Op::server_stop) {
            stop_child(); // Confirmed death before any descriptor/generation reuse.
            const bool restart=request.op==Op::restart;
            reply.status=Status::ok;
            if(restart) try { start(); }
            catch(const std::exception& e) {
                snapshot_.state=State::exited;
                std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"restart failed: %s",e.what());
                std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",snapshot_.diagnostic);
                reply.status=Status::fault;
            }
            reply.extra=generation_;
            // This connection receives a final response where possible. EOF is
            // an explicit session-loss outcome for every other old request.
            // Invalidate before publishing that response: a fast reader must
            // never see a completed restart with its old mapping still live.
            invalidate_clients();
            if(peers_[n]) try { ipc::send(peers_[n]->socket.value,reply); } catch(...) {}
            lose_clients("cold restart or supervisor shutdown"); return !restart;
        } else if(pid_<0) {
            reply.status=Status::lost; std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",snapshot_.diagnostic);
        } else {
            auto slot=std::find_if(pending_.begin(),pending_.end(),[](auto& p){return !p;});
            // A platform mode effect spans QEMU confirmation and a worker
            // completion. Keep the barrier even if its originating client left.
            // Rejections occur BEFORE either a QEMU effect or worker admission.
            const bool platform_control=request.op==Op::pause || request.op==Op::resume || request.op==Op::shutdown;
            const bool transition_pending=arm_ && platform_control && std::any_of(pending_.begin(),pending_.end(),[](const auto& p){
                return p && (p->op==Op::pause || p->op==Op::resume || p->op==Op::shutdown);
            });
            if(slot==pending_.end() || peers_[n]->output.size()+peers_[n]->held_acks.size()+2*peers_[n]->pending>=60 || next_id_==UINT64_MAX || full(shared_.region().commands) || transition_pending) {
                reply.status=Status::again;
                if(transition_pending) std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"ARM platform transition pending; no effects admitted; retry explicitly after its completion");
            }
            else {
                if(arm_ && (request.op==Op::pause || request.op==Op::resume)) {
                    try {if(request.op==Op::pause)arm_->pause();else arm_->resume();}
                    catch(const std::exception& e) {
                        const auto why=std::string("ARM platform control failed: ")+e.what();
                        stop_child();snapshot_.state=State::exited;
                        std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"%s",why.c_str());
                        lose_clients(why,false);reply.status=Status::lost;
                        std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",why.c_str());
                        reply_to(n,reply);return false;
                    }
                }
                request.command_id=next_id_++; request.generation=generation_;
                if(!push(shared_.region().commands,request)) throw Error("reserved command capacity changed");
                *slot=Pending{request.command_id,request.request_id,n,request.op}; ++peers_[n]->pending;
                reply.kind=Kind::accepted; reply.command_id=request.command_id; notify(shared_.notify.value);
            }
        }
        reply_to(n,reply); return false;
    }
    void collect() {
        if(pid_<0) return; // dead-generation publications cannot revive a session
        // The worker publishes snapshot and analyzer status BEFORE pushing a
        // command's acknowledgement, stamping ack.extra with the required
        // analyzer status_seq. Preserve that order end-to-end: pop the acks
        // first (their acquire makes every earlier worker publication visible),
        // queue them in per-peer FIFO held_acks with ack.extra stripped, relay
        // worker publications to the peer regions, and only release held acks
        // once relayed_status_seq >= required_status_seq.
        Message ack;
        while(pop(shared_.region().acks,ack)) {
            if(ack.generation!=generation_) throw Error("stale worker acknowledgement");
            auto it=std::find_if(pending_.begin(),pending_.end(),[&](auto& p){return p && p->id==ack.command_id;});
            if(it==pending_.end()) throw Error("unknown worker acknowledgement");
            const auto p=**it; it->reset();
            if(p.peer<peers_.size() && peers_[p.peer]) {
                auto& peer=*peers_[p.peer]; --peer.pending; ack.request_id=p.request;
                const uint64_t required_status_seq = ack.extra;
                ack.extra = 0;
                peer.held_acks.push_back(HeldAck{ack, required_status_seq});
            }
        }
        notify(shared_.notify.value); // Also wakes a worker blocked on ack capacity.
        if(latest(shared_.region(),generation_,snapshot_)) {
            if(arm_) {
                snapshot_.uart=arm_->terminal_status();snapshot_.mode=arm_->mode();snapshot_.qemu_pid=arm_->pid()>0?arm_->pid():0;
                const auto& uart=arm_->uart();const auto pos=uart.rfind("VZLAB PASS");const auto fail=uart.rfind("VZLAB FAIL");
                if(arm_->linux_profile()) {
                    if(!arm_->guest_diagnostic().empty())std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"%s",arm_->guest_diagnostic().c_str());
                    else std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"Linux/PL: guest running; UART tail: %s",ArmPair::display_bytes(uart.substr(uart.size()>40?uart.size()-40:0)).c_str());
                } else if(pos!=std::string::npos || fail!=std::string::npos)std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"%s",ArmPair::display_bytes(uart.substr(fail!=std::string::npos?fail:pos,170)).c_str());
            }
            serial_=snapshot_.serial;
            for(auto& peer:peers_) if(peer) { publish(peer->shared.region(),snapshot_); notify(peer->shared.notify.value); }
        }
        AnalyzerStatus ast{};
        if(latest_analyzer_status(shared_.region(),generation_,ast)) {
            relay_analyzer_status(ast);
        }
        const uint64_t w_cursor = load(shared_.region().analyzer.write_cursor);
        for(auto& peer:peers_) if(peer) {
            const uint64_t p_cursor = load(peer->shared.region().analyzer.write_cursor);
            if(w_cursor < p_cursor) {
                clear_analyzer_events(peer->shared.region());
            } else if(w_cursor > p_cursor) {
                uint64_t start = (w_cursor - p_cursor > analyzer_capacity) ? (w_cursor - analyzer_capacity) : p_cursor;
                for(uint64_t ord = start; ord < w_cursor; ++ord) {
                    EventSlot copy;
                    if(read_analyzer_slot(ord, copy)) {
                        append_analyzer_event(peer->shared.region(), copy);
                    }
                }
            }
        }
        if(worker_visual_.region!=nullptr) {
            const uint64_t w_epoch=worker_visual_.region->published_epoch.load(std::memory_order_acquire);
            if(w_epoch!=0u && w_epoch!=last_worker_visual_epoch_) {
                BoardVisualState vst{};
                if(read_board_visual(*worker_visual_.region,vst)) {
                    last_worker_visual_epoch_=vst.epoch;
                    latest_visual_=vst;
                    has_latest_visual_=true;
                    for(auto& peer:peers_) if(peer && peer->visual_attached && peer->visual_shared.region!=nullptr &&
                        peer->visual_shared.region->header.generation==vst.generation &&
                        peer->last_visual_epoch!=vst.epoch) {
                        publish_board_visual(*peer->visual_shared.region,vst,true);
                        peer->last_visual_epoch=vst.epoch;
                    }
                }
            }
        }
        release_ready_acks();
    }
    void invalidate_peer_visuals() noexcept {
        for(auto& peer:peers_) if(peer && peer->visual_attached && peer->visual_shared.region!=nullptr) {
            BoardVisualState cleared{};
            cleared.generation=peer->visual_shared.region->header.generation;
            cleared.flags=0u;
            publish_board_visual(*peer->visual_shared.region,cleared,true);
            peer->last_visual_epoch=peer->visual_shared.region->published_epoch.load(std::memory_order_acquire);
        }
    }
    void invalidate_clients() {
        for(auto& peer:peers_) if(peer) store(peer->shared.region().alive,0);
        invalidate_peer_visuals();
    }
    void lose_clients(const std::string& why,bool close=true) {
        invalidate_clients();
        if(!close) {
            for(auto& peer:peers_) if(peer && !peer->held_acks.empty()) {
                while(!peer->held_acks.empty()) {
                    const auto held=peer->held_acks.front();
                    peer->held_acks.pop_front();
                    Message reply; reply.kind=Kind::session_lost; reply.status=Status::lost;
                    reply.generation=held.ack.generation;
                    reply.command_id=held.ack.command_id;
                    reply.request_id=held.ack.request_id;
                    std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",why.c_str());
                    peer->output.push_back(reply);
                }
            }
        }
        for(auto& pending:pending_) {
            if(pending && pending->peer<peers_.size() && peers_[pending->peer]) {
                Message reply; reply.kind=Kind::session_lost; reply.status=Status::lost;
                reply.generation=peers_[pending->peer]->shared.region().header.generation;
                reply.command_id=pending->id; reply.request_id=pending->request;
                std::snprintf(reply.diagnostic,sizeof(reply.diagnostic),"%s",why.c_str());
                auto& peer=*peers_[pending->peer]; --peer.pending; peer.output.push_back(reply);
            }
            pending.reset();
        }
        if(!close) snapshot_.serial=++serial_;
        for(size_t n=0;n<peers_.size();++n) if(peers_[n]) {
            try {
                if(!close) { publish(peers_[n]->shared.region(),snapshot_); notify(peers_[n]->shared.notify.value); }
                flush(*peers_[n]);
            } catch(...) { close_peer(n); }
            if(close) close_peer(n);
        }
    }
    void exited_child() {
        int status{}; if(waitpid(pid_,&status,WNOHANG)!=pid_) return;
        std::cout<<"worker_exit pid="<<pid_<<" wait_status="<<status<<std::endl;
        collect_log(); snapshot_.state=State::exited;
        const auto error=log_tail_.rfind("vzlab-plsim:");
        const auto tail=error!=std::string::npos?log_tail_.substr(error,140):log_tail_.substr(log_tail_.size()>120?log_tail_.size()-120:0);
        std::snprintf(snapshot_.diagnostic,sizeof(snapshot_.diagnostic),"worker exited, wait status %d; %s",status,tail.c_str());
        store(shared_.region().alive,0); pid_=-1; pidfd_=Fd{}; parent_=Fd{}; log_=Fd{};
        worker_visual_.reset(); last_worker_visual_epoch_=0; retire_worker_vga();
        latest_visual_=BoardVisualState{}; has_latest_visual_=false;
        analyzer_status_=AnalyzerStatus{}; has_analyzer_status_=false;
        if(arm_) {arm_->stop();snapshot_.uart=arm_->terminal_status();}
        // The supervisor connection outlives its worker. In particular, a
        // queued local restart/stop request must survive a simultaneous exit.
        lose_clients(snapshot_.diagnostic,false);
    }
    void stop_child() noexcept {
        if(pid_<=0) {if(arm_){arm_->stop();snapshot_.uart=arm_->terminal_status();}return;}
        // Normal cold restart also deserves plugin stop/destroy callbacks.
        // Reserve one ack beyond existing external obligations; if the pools
        // are saturated or the worker is stuck, use bounded process termination.
        bool graceful=false;
        try {
            const auto pending=std::count_if(pending_.begin(),pending_.end(),[](const auto& p){return bool(p);});
            if(shared_.memory && pending<static_cast<ptrdiff_t>(queue_size) && !full(shared_.region().commands)) {
                Message shutdown; shutdown.op=Op::shutdown; shutdown.generation=generation_; shutdown.command_id=UINT64_MAX;
                graceful=push(shared_.region().commands,shutdown);
                if(graceful) notify(shared_.notify.value);
            }
        } catch(...) {}
        if(!graceful) kill(pid_,SIGTERM);
        if(!pidfd_ || !ipc::wait(pidfd_.value,graceful?500:100)) {
            kill(pid_,SIGTERM);
            if(!pidfd_ || !ipc::wait(pidfd_.value,100)) kill(pid_,SIGKILL);
        }
        int status{}; while(waitpid(pid_,&status,0)<0 && errno==EINTR) {}
        std::cout<<"worker_reaped pid="<<pid_<<" wait_status="<<status<<" graceful="<<graceful<<std::endl;
        if(shared_.memory) {
            store(shared_.region().alive,0); Message discarded; while(pop(shared_.region().acks,discarded)) {}
        }
        pid_=-1; pidfd_=Fd{}; parent_=Fd{}; log_=Fd{};
        worker_visual_.reset(); last_worker_visual_epoch_=0; retire_worker_vga();
        latest_visual_=BoardVisualState{}; has_latest_visual_=false;
        analyzer_status_ = AnalyzerStatus{}; has_analyzer_status_ = false;
        if(arm_){arm_->stop();snapshot_.uart=arm_->terminal_status();}
    }
    void collect_log() {
        if(!log_) return;
        char bytes[512]; ssize_t count=-1;
        // Bound both retained data and work per event-loop turn. A noisy child
        // must not monopolize control admission by keeping this pipe readable.
        for(unsigned batch=0;batch<4 && (count=read(log_.value,bytes,sizeof(bytes)))>0;++batch) {
            log_tail_.append(bytes,static_cast<size_t>(count));
            if(log_tail_.size()>2048) log_tail_.erase(0,log_tail_.size()-2048);
            const auto forwarded=std::min(static_cast<size_t>(count),2048-log_forwarded_);
            if(forwarded) std::cerr.write(bytes,forwarded);
            log_forwarded_+=forwarded;
        }
        if(count==0) log_=Fd{};
    }
    std::filesystem::path path_,worker_,model_;
    Fd listener_,signals_,pidfd_,parent_,log_; std::string log_tail_; size_t log_forwarded_{}; sigset_t old_mask_{}; pid_t pid_{-1};
    Shared shared_; uint64_t generation_{},next_id_{1},serial_{}; Snapshot snapshot_;
    VisualMapping worker_visual_; uint64_t last_worker_visual_epoch_{0};
    VgaMapping worker_vga_;
    bool worker_vga_sealed_{false};
    BoardVisualState latest_visual_{}; bool has_latest_visual_{false};
    AnalyzerStatus analyzer_status_{}; bool has_analyzer_status_{false};
#ifdef VZLAB_CONTROL_TESTS
    void (*ack_delivered_hook_)(Supervisor&,size_t){nullptr};
#endif
    std::unique_ptr<ArmPair> arm_;
    std::array<std::optional<Peer>,8> peers_;
    std::array<std::optional<Pending>,queue_size> pending_;
};
}
int supervise(const std::filesystem::path& socket,const std::filesystem::path& worker,const std::filesystem::path& model,const ArmConfig& arm) { return Supervisor(socket,worker,model,arm).run(); }
} // namespace vzlab::control
