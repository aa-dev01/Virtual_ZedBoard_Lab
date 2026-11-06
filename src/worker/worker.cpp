#include "worker/worker.hpp"
#include "trace/analyzer.hpp"
#include "ipc/transport.hpp"
#include "plugin/host.hpp"
#include <cstdio>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <unistd.h>

namespace vzlab {
int worker_main(int socket,const std::filesystem::path& model,const std::filesystem::path& rom,const std::filesystem::path& od) {
    ipc::Fd parent(socket); ipc::Message hello;
    auto shared=ipc::receive_shared(socket,1,hello); auto& region=shared.region();
    Config config; config.half_period_ps=5000; config.reset_release_ps=2000; config.builtin_rom=false;
    auto initialization=[](const char* name,uint32_t fallback) {
        const char* text=std::getenv(name); if(!text) return fallback;
        uint32_t value{}; const auto parsed=std::from_chars(text,text+std::strlen(text),value);
        if(parsed.ec!=std::errc{} || *parsed.ptr) throw ipc::Error("invalid worker initialization profile");
        return value;
    };
    config.initialization=ModelInitialization{initialization("VZLAB_INIT_MODE",1),initialization("VZLAB_INIT_SEED",1)};
    Session session(model,config);
    trace::Analyzer analyzer;
    analyzer.bind_region(&region, &ipc::append_analyzer_event, &ipc::publish_analyzer_status);
    session.capture().attach_analyzer(&analyzer);
    session.devices().add(rom,"",{{"addr",NetId::addr,VZLAB_READ|VZLAB_SUBSCRIBE},{"reset_n",NetId::reset_n,VZLAB_READ},{"rom_data",NetId::rom_data,VZLAB_DRIVE}});
    session.devices().add(od,"",{{"sda",NetId::sda,VZLAB_READ|VZLAB_SUBSCRIBE|VZLAB_DRIVE,VZLAB_OPEN_DRAIN}});
    auto boundary=session.initialize();
    session.seed_analyzer(analyzer);
    bool running=false; uint64_t serial=0; const auto start=ipc::monotonic_ns();
    ipc::Snapshot snapshot; snapshot.generation=hello.generation; snapshot.worker_pid=getpid();
    auto publish=[&] {
        snapshot.serial=++serial; snapshot.time_ps=boundary.stamp.time_ps; snapshot.delta=boundary.stamp.local_delta;
        snapshot.boundary=boundary.boundary; snapshot.state=session.faulted()?ipc::State::faulted:running?ipc::State::running:ipc::State::paused;
        snapshot.wall_ns=ipc::monotonic_ns()-start; snapshot.cycles=(snapshot.time_ps+5000)/10000;
        snapshot.telemetry=session.devices().publications().size();
        snapshot.sda_o=boundary.sda_o; snapshot.sda_oe=boundary.sda_oe;
        static_assert(net_count==ipc::signal_count);
        for(unsigned n=0;!session.faulted() && n<net_count;++n) {
            const auto value=session.net(static_cast<NetId>(n)).read(); snapshot.signals[n]={value.bits,value.x,value.z,value.width,0};
        }
        std::snprintf(snapshot.diagnostic,sizeof(snapshot.diagnostic),"%s",session.diagnostic().c_str());
        ipc::publish(region,snapshot); ipc::notify(shared.response.value);
    };
    publish();
    for(;;) {
        ipc::Message command;
        while(!ipc::full(region.acks) && ipc::pop(region.commands,command)) {
            ipc::Message ack=command; ack.kind=ipc::Kind::completed; ack.status=ipc::ok;
            bool shutdown=false;
            try {
                if(command.magic_value!=ipc::magic || command.layout_version!=ipc::version || command.kind!=ipc::Kind::request) ack.status=ipc::Status::invalid;
                else if(command.generation!=hello.generation) ack.status=ipc::Status::stale;
                else if(command.op==ipc::Op::shutdown) { running=false; shutdown=true; }
                else if(command.op==ipc::Op::status) {}
                else if(session.faulted()) ack.status=ipc::Status::fault;
                else switch(command.op) {
                    case ipc::Op::inputs:
                        if(command.value>255 || command.extra>31 || now_ps()==UINT64_MAX) { ack.status=ipc::Status::invalid; break; }
                        session.schedule(now_ps()+1,Input::stimulus,Logic::known(command.extra&1));
                        session.schedule(now_ps()+1,Input::switches,Logic::known(command.value,8));
                        session.schedule(now_ps()+1,Input::buttons,Logic::known(command.extra,5));
                        boundary=session.run_until(now_ps()+1); break;
                    case ipc::Op::pause: running=false; boundary=session.pause(); break;
                    case ipc::Op::sda_drive:
                        if(command.value>3 || now_ps()==UINT64_MAX) { ack.status=ipc::invalid; break; }
                        session.schedule(now_ps()+1,Input::external_sda,command.value==2?Logic::unknown():command.value==3?Logic::released():Logic::known(command.value));
                        boundary=session.run_until(now_ps()+1); break;
                    case ipc::Op::resume: running=true; break;
                    case ipc::Op::step: running=false; boundary=session.step_edge(); break;
                    case ipc::Op::advance:
                        if(!command.value || command.value>256 || now_ps()>UINT64_MAX-command.value*10000) { ack.status=ipc::Status::invalid; break; }
                        running=false; boundary=session.run_until(now_ps()+command.value*10000); break;
                    case ipc::Op::analyzer_configure: {
                        const auto cfg = ipc::unpack_analyzer_configure(command);
                        session.seed_analyzer(analyzer);
                        analyzer.configure(cfg);
                        break;
                    }
                    case ipc::Op::analyzer_control: {
                        const auto [subop, ch_mask] = ipc::unpack_analyzer_control(command);
                        session.seed_analyzer(analyzer);
                        if(subop == ipc::AnalyzerSubop::clear) {
                            analyzer.control(subop, ch_mask);
                            ipc::clear_analyzer_events(region);
                        } else {
                            analyzer.control(subop, ch_mask);
                        }
                        break;
                    }
                    case ipc::Op::fault_inject: {
                        const auto cfg = ipc::unpack_fault_inject(command);
                        if (!session.inject_fault(cfg.net_id, cfg.kind, cfg.bit_mask)) {
                            ack.status = ipc::Status::invalid;
                            break;
                        }
                        analyzer.set_fault_state(cfg.net_id, cfg.kind, cfg.bit_mask);
                        if (now_ps() != UINT64_MAX) {
                            boundary = session.run_until(now_ps() + 1);
                        }
                        break;
                    }
                    case ipc::Op::fault_clear: {
                        const auto net_id = ipc::unpack_fault_clear(command);
                        if (!session.clear_fault(net_id)) {
                            ack.status = ipc::Status::invalid;
                            break;
                        }
                        analyzer.clear_fault_state(net_id);
                        if (now_ps() != UINT64_MAX) {
                            boundary = session.run_until(now_ps() + 1);
                        }
                        break;
                    }
                    default: ack.status=ipc::Status::invalid; break;
                }
            } catch(const std::exception& e) {
                session.fail(e.what()); running=false; ack.status=ipc::Status::fault;
            }
            publish(); ack.value=snapshot.serial; ack.time_ps=now_ps(); ack.boundary=boundary.boundary;
            std::snprintf(ack.diagnostic,sizeof(ack.diagnostic),"%s",session.diagnostic().c_str());
            if(!ipc::push(region.acks,ack)) throw ipc::Error("reserved acknowledgement capacity changed");
            ipc::notify(shared.response.value);
            if(shutdown) return 0;
        }
        pollfd fds[]{{parent.value,POLLIN,0},{shared.notify.value,POLLIN,0}};
        const int timeout=running && !ipc::full(region.acks)?0:-1;
        int result; do { result=poll(fds,2,timeout); } while(result<0 && errno==EINTR);
        if(result<0) throw ipc::Error("worker poll failed");
        if(fds[0].revents) return 2; // Confirmed control-channel loss, not a heartbeat timeout.
        if(fds[1].revents) { ipc::drain(shared.notify.value); continue; }
        if(running) {
            if(analyzer.pause_on_trigger_armed()) {
                try { boundary=session.step_edge(); }
                catch(const std::exception& e) { session.fail(e.what()); running=false; }
                if(analyzer.consume_pause_trigger()) {
                    running=false;
                }
                publish();
            } else {
                try { boundary=session.run_until(now_ps()+320000); }
                catch(const std::exception& e) { session.fail(e.what()); running=false; }
                publish();
            }
        }
    }
}
} // namespace vzlab
