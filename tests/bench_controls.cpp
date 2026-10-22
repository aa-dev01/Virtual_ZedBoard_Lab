#include "bench/controls.hpp"
#include <iostream>
int main() {
    try {
        using namespace vzlab; bench::Controls controls;
        for(unsigned n=0;n<5;++n) if(!controls.button(n,true)) throw ipc::Error("press admission");
        while(controls.toggle(0)) {}
        if(controls.queue.size()!=59 || controls.buttons!=31) throw ipc::Error("release reservations");
        controls.release();
        if(controls.queue.size()!=64 || controls.buttons) throw ipc::Error("release transitions lost under full pressure");
        for(unsigned n=0;n<5;++n) {
            const auto& action=controls.queue[59+n];
            if(action.message.extra!=(31u&~((1u<<(n+1))-1))) throw ipc::Error("release order changed");
        }
        if(controls.toggle(1) || controls.command(ipc::Op::resume)) throw ipc::Error("full queue not rejected");
        ipc::Value unknown{0,1,2,2,0}; if(bench::value(unknown)!="ZX") throw ipc::Error("four-state presentation");
        controls.lost+=controls.queue.size(); controls.reset();
        if(controls.lost!=64 || !controls.queue.empty() || controls.switches || controls.buttons) throw ipc::Error("restart must discard, never replay, old pending actions");
        std::cout<<"PASS native control queue, ordered reserved releases, explicit rejection and X/Z presentation\n"; return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
