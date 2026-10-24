#include "arm/platform.hpp"
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace {
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
struct Test:sc_module {
    vzlab::arm::Endpoint endpoint;sc_signal<bool> reset;
    bool read_done{},write_done{};
    SC_HAS_PROCESS(Test);
    Test(sc_module_name n,int fd):sc_module(n),endpoint("endpoint",fd){endpoint.rst(reset);reset=true;SC_THREAD(reader);SC_THREAD(writer);}
    void reader(){uint32_t value=0;endpoint.rp_read(&value,4);check(value==0x67452301,"ASSERT incoming data during write backpressure");read_done=true;sc_pause();}
    void writer(){std::vector<unsigned char> bytes(1024*1024);for(size_t i=0;i<bytes.size();++i)bytes[i]=(i*13+5)&255;endpoint.rp_write(bytes.data(),bytes.size());write_done=true;sc_pause();}
};
}
int sc_main(int,char**){pid_t child=-1;try{
    int pair[2];check(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair),"socketpair");int capacity=4096;setsockopt(pair[0],SOL_SOCKET,SO_SNDBUF,&capacity,sizeof(capacity));
    child=fork();check(child>=0,"fork");
    if(!child){close(pair[0]);usleep(20000);uint32_t value=0x67452301;if(send(pair[1],&value,4,MSG_NOSIGNAL)!=4)_exit(2);usleep(20000);
        size_t count=0;unsigned char bytes[4096];while(count<1024*1024){auto n=recv(pair[1],bytes,sizeof(bytes),0);if(n<=0)_exit(3);for(ssize_t i=0;i<n;++i)if(bytes[i]!=(((count+i)*13+5)&255))_exit(4);count+=n;}close(pair[1]);_exit(0);}
    close(pair[1]);sc_set_time_resolution(1,SC_PS);Test t("test",pair[0]);sc_start(320,SC_NS);
    check(t.endpoint.poll_events()==(POLLIN|POLLOUT),"ASSERT concurrent read/write wakeup interests retained");
    unsigned wakes=0;while(!t.read_done || !t.write_done){
        check(t.endpoint.waiting,"ASSERT blocked transport visible to owner");pollfd p{pair[0],t.endpoint.poll_events(),0};check(poll(&p,1,1000)==1,"ASSERT bounded endpoint wakeup");
        t.endpoint.ready.notify(SC_ZERO_TIME);sc_start(320,SC_NS);++wakes;
    }
    check(!t.endpoint.waiting && t.endpoint.poll_events()==0,"ASSERT endpoint wait flags cleared");
    close(pair[0]);int status=0;check(waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==0,"ASSERT cross-process complete payload and peer cleanup");child=-1;
    std::cout<<"PASS production endpoint cross-process simultaneous read/write backpressure wakes="<<wakes<<'\n';return 0;
}catch(const std::exception& e){if(child>0){kill(child,SIGKILL);waitpid(child,nullptr,0);}std::cerr<<e.what()<<'\n';return 1;}}
