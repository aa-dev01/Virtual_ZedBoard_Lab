#include "plugin/host.hpp"
#include <iostream>
int sc_main(int argc,char** argv) {
    sc_core::sc_set_time_resolution(1,sc_core::SC_PS);
    vzlab::Session s(argv[1]);
    try {
        auto fill=s.devices().add(argv[2],"fill",{});
        s.devices().add(argv[2],"observe",{{"clk",vzlab::NetId::clk,VZLAB_READ|VZLAB_SUBSCRIBE}});
        s.initialize();
        std::cout<<"before stop timers="<<s.devices().timer_count()<<'\n';
        s.devices().stop(fill);
        std::cout<<"after stop timers="<<s.devices().timer_count()<<'\n';
        if(argc>3)s.run_until(vzlab::now_ps());
        s.run_until(8);
        auto messages=s.devices().publications();
        if(messages.size()!=1||messages[0].message.cookie!=7)throw vzlab::Error("expected observer timer at 7 ps");
        std::cout<<"PASS observer reclaimed timer capacity and fired at 7 ps\n";
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"FAIL at "<<vzlab::now_ps()<<" ps: "<<e.what()<<"; faulted="<<s.faulted()<<'\n';
        return 1;
    }
}
