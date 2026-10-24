#include "arm/platform.hpp"
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <unistd.h>
#include <iostream>
#include <cstdlib>
int sc_main(int argc,char** argv) {
    try {
        if(argc!=4) throw std::runtime_error("entry MODEL SOCKET LOG");
        sc_set_time_resolution(1,SC_PS);
        tlm_utils::tlm_quantumkeeper::set_global_quantum(sc_time(1000,SC_NS));
        int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);sockaddr_un addr{};addr.sun_family=AF_UNIX;
        if(std::strlen(argv[2])>=sizeof(addr.sun_path))throw std::runtime_error("socket path too long");
        std::strcpy(addr.sun_path,argv[2]);
        if(connect(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)))throw std::runtime_error("RP connect failed");
        const char* dma=std::getenv("VZLAB_DMA_MODEL");
        vzlab::arm::Platform platform("platform",fd,argv[1],argv[3],1,1,dma?dma:"");
        platform.endpoint_reset=true;sc_start(1,SC_PS);platform.endpoint_reset=false;
        for(;;){
            if(platform.rp.waiting){
                pollfd p{fd,platform.rp.poll_events(),0};
                if(poll(&p,1,1000)<=0)continue;
                platform.rp.ready.notify(SC_ZERO_TIME);
            }
            sc_start(320,SC_NS);
        }
    }catch(const std::exception& e){std::cerr<<"ARM entry: "<<e.what()<<'\n';return 1;}
}
