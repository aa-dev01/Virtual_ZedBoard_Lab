#include "control/client.hpp"
#include <csignal>
#include <iostream>
#include <set>
#include <poll.h>
#include <fstream>
using namespace vzlab;
int main(int argc,char**argv){
    try{
        if(argc!=3)return 2;control::Client client(argv[1]);
        client.command(ipc::Op::resume);ipc::Snapshot snapshot;
        for(unsigned n=0;n<100 && !client.snapshot(snapshot);++n)ipc::wait(client.event(),5);
        if(!snapshot.qemu_pid || !snapshot.worker_pid)throw ipc::Error("ASSERT paired PID metadata");
        // Freeze the actual owner before admission so at least one accepted
        // action is provably pending at peer death, independent of host speed.
        if(kill(pid_t(snapshot.worker_pid),SIGSTOP))throw ipc::Error("ASSERT freeze owner");
        bool stopped=false;
        for(unsigned n=0;n<200 && !stopped;++n){
            std::ifstream status("/proc/"+std::to_string(snapshot.worker_pid)+"/status");std::string line;
            while(std::getline(status,line))if(line.starts_with("State:") && line.find("T (stopped)")!=std::string::npos)stopped=true;
            if(!stopped)poll(nullptr,0,1);
        }
        if(!stopped)throw ipc::Error("ASSERT owner stop unconfirmed");
        std::set<uint64_t> accepted,finished;unsigned sent=0;
        for(unsigned n=0;n<32;++n){ipc::Message m;m.request_id=100+n;m.op=ipc::Op::inputs;m.value=n;if(client.send(m))++sent;}
        const auto end=ipc::monotonic_ns()+2000000000;bool killed=false;unsigned lost=0;
        while(ipc::monotonic_ns()<end && finished.size()<sent){
            try{
                for(const auto& m:client.receive()){
                    if(m.kind==ipc::Kind::accepted)accepted.insert(m.request_id);
                    else if(m.kind==ipc::Kind::completed || m.kind==ipc::Kind::session_lost){
                        if(!finished.insert(m.request_id).second)throw ipc::Error("ASSERT duplicate command outcome");
                        if(m.kind==ipc::Kind::session_lost)++lost;
                    }
                }
            }catch(const ipc::Error& e){if(!killed || std::string(e.what()).find("peer disconnected")==std::string::npos)throw;for(unsigned n=0;n<sent;++n)if(!finished.count(100+n)){finished.insert(100+n);++lost;}break;}
            if(!killed && !accepted.empty()){
                const auto pid=std::string(argv[2])=="qemu"?snapshot.qemu_pid:snapshot.worker_pid;
                if(kill(pid_t(pid),SIGKILL))throw ipc::Error("ASSERT peer kill failed");killed=true;
            }
            pollfd f{client.socket(),POLLIN,0};poll(&f,1,5);
        }
        if(!killed || accepted.empty() || finished.size()!=sent || lost<accepted.size())throw ipc::Error("ASSERT pending paired outcomes unresolved");
        std::cout<<"PASS pending peer-loss sent="<<sent<<" accepted="<<accepted.size()<<" outcomes="<<finished.size()<<" lost="<<lost<<'\n';return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
