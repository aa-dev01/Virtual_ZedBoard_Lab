#pragma once
#include "ipc/transport.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <termios.h>
#include <sys/stat.h>
#include <unistd.h>
namespace vzlab::control {
// Supervisor-owner-only. The raw PTY is a lossy output mirror, never an observer.
class UartPty {
    struct Queue {
        std::array<char,4096> data{};size_t head{},size{};
        size_t room()const{return data.size()-size;}
        void append(const char* bytes,size_t count){for(size_t n=0;n<count;++n)data[(head+size+n)%data.size()]=bytes[n];size+=count;}
        size_t contiguous()const{return std::min(size,data.size()-head);}
        const char* front()const{return data.data()+head;}
        void retire(size_t n){head=(head+n)%data.size();size-=n;}
        void clear(){head=size=0;}
    } input_,output_;
    ipc::Fd master_,anchor_;std::filesystem::path alias_;
    ipc::UartStatus stats_{};
public:
    ~UartPty(){stop();}
    void start(const std::filesystem::path& directory,uint64_t generation){
        stop();stats_={};stats_.generation=generation;
        master_=ipc::Fd(posix_openpt(O_RDWR|O_NOCTTY|O_NONBLOCK|O_CLOEXEC));
        if(!master_ || grantpt(master_.value) || unlockpt(master_.value))throw ipc::Error("UART PTY allocation failed");
        char slave[128];if(ptsname_r(master_.value,slave,sizeof(slave)))throw ipc::Error("UART PTY name failed");
        anchor_=ipc::Fd(open(slave,O_RDWR|O_NOCTTY|O_NONBLOCK|O_CLOEXEC));
        if(!anchor_ || fchmod(anchor_.value,0600))throw ipc::Error("UART PTY slave setup failed");
        termios raw{};if(tcgetattr(anchor_.value,&raw))throw ipc::Error("UART PTY termios failed");
        cfmakeraw(&raw);raw.c_cflag|=CLOCAL|CREAD;raw.c_cc[VMIN]=1;raw.c_cc[VTIME]=0;
        if(tcsetattr(anchor_.value,TCSANOW,&raw))throw ipc::Error("UART PTY raw mode failed");
        alias_=directory/"uart";
        if(symlink(slave,alias_.c_str()))throw ipc::Error("UART PTY endpoint creation failed");
        std::snprintf(stats_.endpoint,sizeof(stats_.endpoint),"%s",alias_.c_str());stats_.state=1;
    }
    void stop()noexcept{
        stats_.input_discarded+=input_.size;input_.clear();
        // Kernel-slave queued bytes cannot be counted as read/consumed by clients.
        stats_.output_dropped+=output_.size;output_.clear();
        master_=ipc::Fd{};anchor_=ipc::Fd{};
        if(!alias_.empty()){unlink(alias_.c_str());alias_.clear();}
        if(stats_.state){stats_.state=2;}stats_.endpoint[0]=0;
    }
    ipc::UartStatus status()const{auto s=stats_;s.input_pending=input_.size;s.output_pending=output_.size;return s;}
    int event()const{return master_.value;}
    short events()const{return static_cast<short>((input_.room()?POLLIN:0)|(output_.size?POLLOUT:0));}
    bool pending_input()const{return input_.size!=0;}
    void observe(const char* bytes,size_t count){
        if(!master_)return;
        stats_.output_observed+=count;const auto accepted=std::min(count,output_.room());
        output_.append(bytes,accepted);stats_.output_dropped+=count-accepted;
    }
    void service(int backend,bool running){
        if(!master_)return;
        char bytes[512];
        for(unsigned turn=0;turn<4 && input_.room();++turn){
            auto n=read(master_.value,bytes,std::min(sizeof(bytes),input_.room()));
            if(n<0){if(errno==EINTR)continue;if(errno==EAGAIN || errno==EWOULDBLOCK)break;std::fprintf(stderr,"UART PTY IO closed errno=%d\n",errno);stop();return;}
            if(!n){break;}input_.append(bytes,size_t(n));stats_.input_accepted+=size_t(n);
        }
        for(unsigned turn=0;turn<4 && running && input_.size;++turn){
            const auto n=send(backend,input_.front(),input_.contiguous(),MSG_DONTWAIT|MSG_NOSIGNAL);
            if(n<0){if(errno==EINTR)continue;if(errno==EAGAIN || errno==EWOULDBLOCK)break;std::fprintf(stderr,"UART PTY IO closed errno=%d\n",errno);stop();return;}
            if(!n){break;}input_.retire(size_t(n));stats_.input_forwarded+=size_t(n);
        }
        for(unsigned turn=0;turn<4 && output_.size;++turn){
            const auto n=write(master_.value,output_.front(),output_.contiguous());
            if(n<0){if(errno==EINTR)continue;if(errno==EAGAIN || errno==EWOULDBLOCK)break;std::fprintf(stderr,"UART PTY IO closed errno=%d\n",errno);stop();return;}
            if(!n){break;}output_.retire(size_t(n));stats_.output_forwarded+=size_t(n);
        }
    }
};
}
