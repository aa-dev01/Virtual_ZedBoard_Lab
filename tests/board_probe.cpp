#include "control/client.hpp"
#include <csignal>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

using namespace vzlab::ipc;
int main(int argc,char** argv) {
    pid_t server=-1;
    try {
        if(argc!=5) throw Error("usage board-probe BUILD SCENARIO OUTPUT MODEL");
        const std::filesystem::path build=argv[1],path=build/("board-"+std::to_string(getpid())+".sock");
        server=fork(); if(server<0) throw Error("fork supervisor failed");
        if(!server) { execl((build/"vzlabctl").c_str(),"vzlabctl","--socket",path.c_str(),"--model",argv[4],"serve",nullptr); _exit(127); }
        for(unsigned n=0;!std::filesystem::exists(path) && n<200;++n) poll(nullptr,0,10);
        vzlab::control::Client client(path);
        std::ifstream scenario(argv[2]); std::ofstream output(argv[3]);
        if(!scenario || !output) throw Error("board probe files unavailable");
        output<<"time_ps,switches,buttons,leds,segments_lo,segments_hi,addr,rom_data,comb,captured,external_ff,cross_capture,stim_capture,sync_count,sda,sda_read,sda_o,sda_oe,telemetry\n";
        std::string line;
        while(std::getline(scenario,line)) {
            std::istringstream row(line); std::string op; uint64_t value=0,extra=0; row>>op>>value>>extra;
            const auto command=op=="inputs"?Op::inputs:op=="advance"?Op::advance:Op::status;
            auto ack=client.command(command,value,extra); if(ack.status) throw Error("board command failed "+std::to_string(ack.status));
            Snapshot snapshot; bool found=false;
            for(unsigned n=0;n<200 && !found;++n) {
                found=client.snapshot(snapshot) && snapshot.boundary>=ack.boundary && snapshot.serial>=ack.value;
                if(!found) wait(client.event(),10);
            }
            if(!found || snapshot.state==State::faulted) throw Error("board settled snapshot unavailable");
            output<<snapshot.time_ps;
            for(unsigned id:{16,17,18,19,20,7,2,8,9,3,10,11,13,6,12}) {
                const auto& signal=snapshot.signals[id];
                if(signal.x || signal.z || !signal.width) throw Error("unexpected unknown in expected-known board observation");
                output<<','<<signal.bits;
            }
            output<<','<<snapshot.sda_o<<','<<snapshot.sda_oe<<','<<snapshot.telemetry<<'\n';
        }
        auto stop=client.command(Op::server_stop); if(stop.status) throw Error("board supervisor stop failed");
        int status{}; waitpid(server,&status,0); server=-1;
        if(status) throw Error("board supervisor failed");
        return 0;
    } catch(const std::exception& e) {
        if(server>0) { kill(server,SIGTERM); int status{}; waitpid(server,&status,0); }
        std::cerr<<e.what()<<'\n'; return 1;
    }
}
