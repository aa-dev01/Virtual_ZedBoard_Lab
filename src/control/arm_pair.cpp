#include "control/arm_pair.hpp"
#include <csignal>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include <thread>
#include <iostream>
#include <algorithm>
#include <cstdio>
#include <charconv>
#include <cctype>
#include <string_view>
extern char** environ;
namespace vzlab::control {
using namespace ipc;
namespace {
Fd connect_stream(const std::filesystem::path& path,int timeout_ms,pid_t pid){
    const auto end=monotonic_ns()+uint64_t(timeout_ms)*1000000;
    do{
        Fd fd(::socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0));sockaddr_un addr{};addr.sun_family=AF_UNIX;
        if(path.string().size()>=sizeof(addr.sun_path))throw Error("ARM runtime socket path too long");
        std::snprintf(addr.sun_path,sizeof(addr.sun_path),"%s",path.c_str());
        if(::connect(fd.value,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0)return fd;
        if(kill(pid,0)<0)break;
        poll(nullptr,0,5);
    }while(monotonic_ns()<end);
    throw Error("QEMU setup socket unavailable: "+path.string());
}
}
Fd ArmPair::start(uint64_t generation){
    stop();
    reset_console();
    try {
    char name[]="/tmp/vzarm-XXXXXX";char* dir=mkdtemp(name);if(!dir)throw Error("ARM runtime directory creation failed");runtime_=dir;
    if(!config_.evidence.empty()){evidence_=config_.evidence/std::to_string(generation);std::filesystem::create_directories(evidence_);}
    if(config_.uart_pty)terminal_.start(runtime_,generation);
    int ip[2];ipc::Fd input_read;
    if(config_.uart_pty){
        if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0,ip))throw Error("UART input socketpair failed");
        input_=Fd(ip[0]);input_read=Fd(ip[1]);int size=8192;
        if(setsockopt(input_.value,SOL_SOCKET,SO_SNDBUF,&size,sizeof(size)))throw Error("UART input capacity setup failed");
    }
    input_running_=false;loss_reported_=false;
    int up[2],ep[2];if(pipe2(up,O_CLOEXEC|O_NONBLOCK))throw Error("ARM UART pipe failed");
    Fd ur(up[0]),uw(up[1]);
    if(pipe2(ep,O_CLOEXEC|O_NONBLOCK))throw Error("ARM diagnostic pipe failed");
    Fd er(ep[0]),ew(ep[1]);
    std::vector<std::string> args{config_.qemu.string(),"-M","arm-generic-fdt,linux=off,ignore-mem-tx-failures=off","-smp",std::to_string(cpus()),"-m","128M",
        "-hw-dtb",config_.hardware.string(),"-kernel",config_.firmware.string(),"-display","none","-serial","stdio","-monitor","none","-nic","none",
        "-machine-path",runtime_.string(),"-sync-quantum","1000","-icount","shift=0,align=off,sleep=off","-S",
        "-qmp","unix:"+(runtime_/"qmp").string()+",server=on,wait=off",
        "-gdb","unix:"+(runtime_/"gdb").string()+",server=on,wait=off",
        "-global","xilinx-zynq_slcr.vzlab-fixed-fclk=on"};
    if(config_.smp_profile)args.insert(args.end(),{"-accel","tcg,thread=single"});
    if(config_.linux_profile) {
        // Actual QEMU generic loaders populate non-overlapping guest RAM;
        // the directly entered ELF shim establishes the ARM Linux protocol.
        for(const auto& [file,address]:std::vector<std::pair<std::filesystem::path,const char*>>{
                {config_.kernel,"0x00008000"},{config_.initramfs,"0x04000000"},{config_.guest_dtb,"0x06000000"}}) {
            if(file.string().find(',')!=std::string::npos) throw Error("Linux image path cannot contain QEMU option separator");
            args.insert(args.end(),{"-device","loader,file="+file.string()+",addr="+address+",force-raw=on"});
        }
    }
    std::vector<char*> raw;for(auto& a:args)raw.push_back(a.data());raw.push_back(nullptr);
    posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions,uw.value,STDOUT_FILENO);posix_spawn_file_actions_adddup2(&actions,ew.value,STDERR_FILENO);
    if(input_read)posix_spawn_file_actions_adddup2(&actions,input_read.value,STDIN_FILENO);
    else posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
    posix_spawnattr_t attr;posix_spawnattr_init(&attr);sigset_t empty;sigemptyset(&empty);posix_spawnattr_setsigmask(&attr,&empty);posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETSIGMASK);
    std::vector<std::string> env_storage;for(char** e=environ;*e;++e)if(!std::string(*e).starts_with("VZLAB_IRQ_TRACE="))env_storage.emplace_back(*e);
    if(!evidence_.empty())env_storage.emplace_back("VZLAB_IRQ_TRACE=1");
    std::vector<char*> env;for(auto& e:env_storage)env.push_back(e.data());env.push_back(nullptr);
    const int rc=posix_spawn(&pid_,config_.qemu.c_str(),&actions,&attr,raw.data(),env.data());
    posix_spawnattr_destroy(&attr);posix_spawn_file_actions_destroy(&actions);
    if(rc){pid_=-1;throw Error("QEMU spawn failed: "+std::to_string(rc));}
    uart_=std::move(ur);error_=std::move(er);pending_.clear();captured_=captured_uart_=0;boot_started_=false;
    pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,pid_,0)));if(!pidfd_)throw Error("QEMU pidfd unavailable");
    std::cout<<"qemu_started pid="<<pid_<<" generation="<<generation<<" gdb="<<(runtime_/"gdb")<<std::endl;
    if(!evidence_.empty()){std::ofstream f(evidence_/"qemu-command.txt");for(const auto& a:args)f<<a<<'\n';}
    return connect_stream(runtime_/"qemu-rport-_amba_cosim@0",3000,pid_);
    } catch(...){stop();throw;}
}
std::string ArmPair::line(int timeout_ms){
    const auto end=monotonic_ns()+uint64_t(timeout_ms)*1000000;
    for(;;){
        auto pos=pending_.find('\n');if(pos!=std::string::npos){auto s=pending_.substr(0,pos);pending_.erase(0,pos+1);return s;}
        if(pending_.size()>16384)throw Error("QMP record exceeds supported bound");
        if(monotonic_ns()>=end)throw Error("QMP response deadline: control is not confirmed");
        pollfd p{qmp_.value,POLLIN,0};poll(&p,1,5);collect();
        char buf[2048];const auto n=read(qmp_.value,buf,sizeof(buf));
        if(n>0)pending_.append(buf,size_t(n));else if(n==0)throw Error("QMP disconnected");else if(errno!=EAGAIN && errno!=EINTR)throw Error("QMP read failed");
    }
}
std::string ArmPair::command(const char* operation,std::string_view confirming_event){
    // Only events caused by this request may confirm it: drop older ones first.
    if(!confirming_event.empty()) {
        char stale[2048];while(read(qmp_.value,stale,sizeof(stale))>0){}
        pending_.clear();
    }
    const std::string event=confirming_event.empty()?std::string():"\"event\": \""+std::string(confirming_event)+"\"";
    const auto id=std::to_string(next_id_++);const std::string request="{\"execute\":\""+std::string(operation)+"\",\"id\":"+id+"}\r\n";
    if(send(qmp_.value,request.data(),request.size(),MSG_NOSIGNAL)!=ssize_t(request.size()))throw Error("QMP command admission failed");
    std::cout<<"qmp_request "<<operation<<" id="<<id<<std::endl;
    const auto end=monotonic_ns()+500000000;
    do{auto response=line(500);std::cout<<"qmp_response "<<response<<std::endl;
        // "cont" releases the vCPU before QEMU writes its return. A guest that reaches the PL first
        // holds that return back until the worker answers, and the worker is only resumed after us.
        // The event is written before the vCPU runs, so it is the confirmation that cannot deadlock.
        if(!event.empty() && response.find(event)!=std::string::npos)return response;
        if(response.find("\"return\"")!=std::string::npos || response.find("\"error\"")!=std::string::npos) {
            auto pos=response.find("\"id\"");if(pos==std::string::npos)throw Error("QMP outcome has no identity");
            pos=response.find(':',pos);if(pos==std::string::npos)throw Error("QMP malformed identity");++pos;
            while(pos<response.size() && std::isspace(static_cast<unsigned char>(response[pos])))++pos;
            uint64_t returned{};const auto parsed=std::from_chars(response.data()+pos,response.data()+response.size(),returned);
            if(parsed.ec!=std::errc{} || returned!=next_id_-1)throw Error("QMP stale outcome identity");
        }
        if(response.find("\"error\"")!=std::string::npos)throw Error("QMP rejected "+std::string(operation)+": "+response);
        if(response.find("\"return\"")!=std::string::npos)return response;}while(monotonic_ns()<end);
    throw Error("QMP completion deadline");
}
void ArmPair::ready(){qmp_=connect_stream(runtime_/"qmp",3000,pid_);if(line(3000).find("\"QMP\"")==std::string::npos)throw Error("bad QMP greeting");command("qmp_capabilities");
    if(config_.smp_profile){const auto cpus=command("query-cpus-fast");size_t count=0,pos=0;while((pos=cpus.find("\"cpu-index\"",pos))!=std::string::npos){++count;pos+=11;}if(count!=2)throw Error("SMP QEMU CPU count mismatch: expected 2");}
    pause();}
void ArmPair::pause(){
    input_running_=false;
    // QMP stop can wait behind a synchronous Remote-Port vCPU operation. A
    // confirmed process stop is independent of that operation and GDB runstate.
    if(pid_<=0 || kill(pid_,SIGSTOP))throw Error("QEMU process-stop request failed");
    const auto end=monotonic_ns()+200000000;
    do {
        int status{};const auto result=waitpid(pid_,&status,WNOHANG|WUNTRACED);
        if(result==pid_) {
            if(WIFSTOPPED(status))return;
            pid_=-1;throw Error("QEMU exited before pause could be established");
        }
        // Repeated pause has no new wait event; /proc reports the confirmed
        // kernel task state of this still-owned, unreaped process.
        std::ifstream stat("/proc/"+std::to_string(pid_)+"/status");std::string line;
        while(std::getline(stat,line))if(line.starts_with("State:") && line.find("T (stopped)")!=std::string::npos)return;
        poll(nullptr,0,1);
    }while(monotonic_ns()<end);
    throw Error("QEMU stop deadline; platform pause is not confirmed");
}
void ArmPair::resume(){
    if(pid_<=0 || kill(pid_,SIGCONT))throw Error("QEMU process resume failed");
    // Only the cold -S boot needs QMP cont. A process-paused VM retains its
    // internal runstate; issuing QMP here can wait on its suspended RP exchange.
    // A debugger halt remains a debugger halt until GDB explicitly continues.
    if(!boot_started_){command("cont","RESUME");boot_started_=true;}
    input_running_=true;
}
void ArmPair::reset_console(){
    uart_tail_.clear();error_tail_.clear();verdict_.clear();console_scan_.clear();
    verdict_failed_=false;verdict_open_=false;
}
void ArmPair::console_bytes(const char* bytes,size_t count){
    if(!config_.linux_profile)return;
    // Consume before display-tail eviction. A bounded suffix recognizes markers
    // across read/collect boundaries, even within an unterminated long line.
    // Latch the first failure, then retain its bounded first-line diagnostic.
    constexpr std::string_view pass_uio="VZLAB PASS LINUX-UIO",fail_uio="VZLAB FAIL LINUX-UIO";
    constexpr std::string_view pass_gem="VZLAB PASS GEM-LINUX",fail_gem="VZLAB FAIL GEM-LINUX";
    constexpr std::string_view panic="Kernel panic";
    constexpr size_t diagnostic_limit=170;
    for(size_t n=0;n<count;++n){
        const auto c=static_cast<unsigned char>(bytes[n]);
        if(verdict_open_){
            if(c=='\r' || c=='\n')verdict_open_=false;
            else if(verdict_.size()<diagnostic_limit)verdict_+=c>=32 && c<127?char(c):'?';
            if(verdict_.size()==diagnostic_limit)verdict_open_=false;
        }
        console_scan_+=char(c);
        if(console_scan_.size()>fail_uio.size())console_scan_.erase(0,console_scan_.size()-fail_uio.size());
        if(!verdict_failed_ && (console_scan_.ends_with(fail_uio) || console_scan_.ends_with(fail_gem) || console_scan_.ends_with(panic))){
            if(console_scan_.ends_with(fail_uio))verdict_=std::string(fail_uio);
            else if(console_scan_.ends_with(fail_gem))verdict_=std::string(fail_gem);
            else verdict_="VZLAB FAIL LINUX-UIO: "+std::string(panic);
            verdict_failed_=true;verdict_open_=true;
        }else if(!verdict_failed_ && (console_scan_.ends_with(pass_uio) || console_scan_.ends_with(pass_gem))){
            verdict_=console_scan_.ends_with(pass_gem)?std::string(pass_gem):std::string(pass_uio);
            verdict_open_=true;
        }
    }
}
void ArmPair::collect(){
    auto drain=[&](Fd& fd,std::string& tail,const char* name,bool console){if(!fd)return;char buf[512];for(unsigned batch=0;batch<4;++batch){const auto n=read(fd.value,buf,sizeof(buf));if(n<=0){if(!n)fd=Fd{};break;}if(console){console_bytes(buf,size_t(n));terminal_.observe(buf,size_t(n));}tail.append(buf,size_t(n));if(tail.size()>2048)tail.erase(0,tail.size()-2048);
        auto& captured=console?captured_uart_:captured_;
        if(!evidence_.empty() && captured<1048576){std::ofstream f(evidence_/name,std::ios::app);const auto len=std::min(size_t(n),1048576-captured);f.write(buf,ssize_t(len));captured+=len;
            if(captured==1048576)std::cout<<"UART evidence quota reached for "<<name<<"; stream observation continues independently"<<std::endl;}}};
    drain(uart_,uart_tail_,"uart.log",true);drain(error_,error_tail_,"qemu.log",false);
    terminal_.service(input_.value,input_running_);
    if(terminal_.status().output_dropped && !loss_reported_){std::cout<<"uart_mirror_overflow: output dropped; inspect UART counters"<<std::endl;loss_reported_=true;}
}
void ArmPair::stop() noexcept{
    if(pid_>0){kill(pid_,SIGTERM);kill(pid_,SIGCONT);if(!pidfd_ || !ipc::wait(pidfd_.value,200))kill(pid_,SIGKILL);int status{};while(waitpid(pid_,&status,0)<0 && errno==EINTR){};collect();std::cout<<"qemu_reaped pid="<<pid_<<" wait_status="<<status<<std::endl;}
    terminal_.stop();input_=Fd{};input_running_=false;
    pid_=-1;pidfd_=Fd{};qmp_=Fd{};uart_=Fd{};error_=Fd{};
    if(!runtime_.empty()){std::error_code ec;std::filesystem::remove_all(runtime_,ec);runtime_.clear();}
}
}
