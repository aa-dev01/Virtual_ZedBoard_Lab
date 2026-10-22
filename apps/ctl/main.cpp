#include "control/client.hpp"
#include <charconv>
#include <iostream>
#include <map>
#include <unistd.h>

namespace {
uint64_t number(const std::string& text) {
    uint64_t n{}; const auto r=std::from_chars(text.data(),text.data()+text.size(),n);
    if(r.ec!=std::errc{} || r.ptr!=text.data()+text.size()) throw vzlab::ipc::Error("invalid unsigned integer");
    return n;
}
}
int main(int argc,char** argv) {
    try {
        std::filesystem::path socket="/tmp/vzlab-"+std::to_string(getuid())+".sock",worker=VZLAB_WORKER,model=VZLAB_WORKER_MODEL;
        std::vector<std::string> arguments;
        for(int n=1;n<argc;++n) {
            std::string arg=argv[n];
            if(arg=="--socket" || arg=="--worker" || arg=="--model") {
                if(++n==argc) throw vzlab::ipc::Error("missing option value");
                (arg=="--socket"?socket:arg=="--worker"?worker:model)=argv[n];
            } else arguments.push_back(arg);
        }
        if(arguments.empty() || arguments[0]=="--help") {
            std::cout<<"vzlabctl [--socket PATH] serve [--worker FILE] [--model FILE]\n"
                "vzlabctl [--socket PATH] status|pause|resume|step|advance CYCLES|inputs SWITCHES BUTTONS|restart|shutdown|stop\n"; return 0;
        }
        if(arguments[0]=="serve") return vzlab::control::supervise(socket,worker,model);
        const std::map<std::string,vzlab::ipc::Op> operations{{"status",vzlab::ipc::Op::status},{"inputs",vzlab::ipc::Op::inputs},
            {"pause",vzlab::ipc::Op::pause},{"resume",vzlab::ipc::Op::resume},{"step",vzlab::ipc::Op::step},
            {"advance",vzlab::ipc::Op::advance},{"restart",vzlab::ipc::Op::restart},{"shutdown",vzlab::ipc::Op::shutdown},{"stop",vzlab::ipc::Op::server_stop}};
        const auto op=operations.at(arguments[0]);
        const size_t expected=op==vzlab::ipc::Op::inputs?3:op==vzlab::ipc::Op::advance?2:1;
        if(arguments.size()!=expected) throw vzlab::ipc::Error("wrong command argument count");
        vzlab::control::Client client(socket); auto reply=client.command(op,expected>1?number(arguments[1]):0,expected>2?number(arguments[2]):0);
        std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
            <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary<<" new_generation="<<reply.extra<<'\n';
        vzlab::ipc::Snapshot snapshot; if(op!=vzlab::ipc::Op::restart && op!=vzlab::ipc::Op::server_stop && client.snapshot(snapshot)) {
            std::cout<<"snapshot state="<<snapshot.state<<" time_ps="<<snapshot.time_ps<<" pid="<<snapshot.worker_pid<<" telemetry="<<snapshot.telemetry<<" dropped="<<snapshot.dropped<<'\n';
            for(size_t n=0;n<snapshot.signals.size();++n) std::cout<<"signal="<<n<<" bits="<<snapshot.signals[n].bits<<" x="<<snapshot.signals[n].x<<" z="<<snapshot.signals[n].z<<'\n';
        }
        if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
        return reply.status?vzlab::ipc::again==reply.status?2:1:0;
    } catch(const std::exception& e) { std::cerr<<"vzlabctl: "<<e.what()<<'\n'; return 1; }
}
