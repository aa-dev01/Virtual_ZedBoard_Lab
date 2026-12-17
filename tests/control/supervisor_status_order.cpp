// PR #29 review regression: the supervisor must relay the analyzer status a
// command produced to the peer region no later than it delivers that command's
// acknowledgement. The production collect() runs unchanged; the only seams are
// the friend and a test-only hook invoked at the instant each ack is delivered.
// At that instant the hook acts as the client: it reads the ack from its
// socket and performs exactly one non-blocking peer-region status poll.
#include "control/supervisor.cpp"
#include <atomic>
#include <cstdlib>
#include <thread>

namespace vzlab::control {
namespace {
void check(bool value,const char* what) { if(!value) throw Error(std::string("ASSERT ")+what); }

struct Observation {
    int controller{-1};
    unsigned deliveries{0};
    bool ack_received{false};
    Message ack{};
    bool status_found{false};
    AnalyzerStatus status{};
};
Observation observed;

struct SupervisorTest {
    static void on_ack_delivered(Supervisor& host,size_t n) {
        ++observed.deliveries;
        observed.ack_received=receive(observed.controller,observed.ack);
        observed.status_found=latest_analyzer_status(host.peers_[n]->shared.region(),host.generation_,observed.status);
    }
    static void worker_status(Supervisor& host,uint64_t seq,uint32_t net) {
        AnalyzerStatus st{}; st.state=AnalyzerState::armed; st.status_seq=seq; st.active_config.net_id=net;
        publish_analyzer_status(host.shared_.region(),st);
    }
    static void worker_ack(Supervisor& host,uint64_t command_id,uint64_t request_id,uint64_t required_status_seq) {
        Message ack; ack.kind=Kind::completed; ack.status=Status::ok;
        ack.generation=host.generation_; ack.command_id=command_id;
        ack.extra=required_status_seq;
        check(push(host.shared_.region().acks,ack),"ack ring capacity");
        host.pending_[command_id-1]=Pending{command_id,request_id,0,Op::analyzer_configure};
        ++host.peers_[0]->pending;
    }
    static void collect_once(Supervisor& host) { observed=Observation{observed.controller}; host.collect(); }
    static void run(const std::filesystem::path& path) {
        Supervisor host(path,"unused-worker","unused-model",ArmConfig{});
        host.generation_=generation(); host.shared_=create_shared(host.generation_,1);
        host.snapshot_.generation=host.generation_;
        // A real owned child keeps the worker lifetime live (collect() is a
        // no-op for a dead generation). No SystemC execution is claimed.
        host.pid_=fork(); check(host.pid_>=0,"owned worker child");
        if(!host.pid_) {
            sigset_t empty; sigemptyset(&empty); sigprocmask(SIG_SETMASK,&empty,nullptr);
            for(;;) ::pause();
        }
        host.pidfd_=Fd(static_cast<int>(syscall(SYS_pidfd_open,host.pid_,0)));
        check(bool(host.pidfd_),"owned child pidfd");
        int sockets[2]; check(!socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0,sockets),"controller socketpair");
        Peer peer; peer.socket=Fd(sockets[0]); peer.shared=create_shared(host.generation_,2);
        host.peers_[0]=std::move(peer); Fd controller(sockets[1]);
        observed.controller=controller.value;
        host.ack_delivered_hook_=&SupervisorTest::on_ack_delivered;
        AnalyzerStatus drained{};

        // A transiently unstable ordinal must not be skipped, even if later slots are stable.
        auto& source = host.shared_.region();
        auto& destination = host.peers_[0]->shared.region();
        auto emit = [&](uint64_t time) {
            EventSlot event{};
            event.time_ps = time;
            append_analyzer_event(source, event);
        };
        emit(1); emit(2); emit(3);
        auto writing_seq = std::atomic_ref<uint64_t>(source.analyzer.events[1].write_seq);
        writing_seq.store(3);
        collect_once(host);
        check(load(destination.analyzer.write_cursor)==1, "stop at unstable slot");
        writing_seq.store(4);
        collect_once(host);
        check(load(destination.analyzer.write_cursor)==3, "retry missing slot");
        clear_analyzer_events(source);
        emit(4); emit(5);
        collect_once(host);
        std::vector<EventSlot> history;
        check(read_analyzer_events(destination,history,analyzer_capacity)==2 &&
              history.front().time_ps==4 && history.back().time_ps==5, "clear and refill in one pass");
        for(uint64_t i=0; i<=analyzer_capacity; ++i) emit(6+i);
        collect_once(host);
        check(read_analyzer_events(destination,history,analyzer_capacity)==analyzer_capacity &&
              history.front().time_ps==7 && history.back().time_ps==6+analyzer_capacity, "resync after overrun");

        // 1. Worker order: status published, then ack pushed; one collect()
        //    pass sees both. The client's first post-ack poll must find it.
        worker_status(host,5,11); worker_ack(host,1,100,5);
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received,"ack delivered once");
        check(observed.ack.kind==Kind::completed && observed.ack.request_id==100 && observed.ack.extra==0,"ack identity and stripped extra");
        check(observed.status_found,"status visible in peer region when the ack is delivered");
        check(observed.status.status_seq==5 && observed.status.active_config.net_id==11,"relayed status is the command's");

        // 2. Idle worker, status already relayed by an earlier pass: the ack
        //    is still delivered (no deadlock waiting for a new status).
        worker_status(host,6,12);
        collect_once(host); // relays seq 6 without any ack
        check(observed.deliveries==0,"no ack, no delivery");
        check(latest_analyzer_status(host.peers_[0]->shared.region(),host.generation_,drained) && drained.status_seq==6,"pre-ack status relayed");
        worker_ack(host,2,101,6);
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==101 && observed.ack.extra==0,"idle-worker ack delivered");
        check(!observed.status_found,"no duplicate status fabricated");

        // 3. Held ack until required status arrives (PRRT_kwDOVTY2g86775dE):
        //    if the required status_seq has not yet been relayed (e.g. its slot
        //    is still in writing), collect() returns promptly without spinning
        //    and holds the ack until a status with status_seq >= required is
        //    relayed to that peer.
        auto& slot=host.shared_.region().analyzer.status_slots[0];
        check(claim(slot.ownership,free_slot,writing),"simulate in-flight worker status write");
        worker_ack(host,3,102,7);
        const uint64_t t0=monotonic_ns();
        collect_once(host);
        check(monotonic_ns()-t0<50'000'000u,"no spin-wait for stuck writing slot");
        check(observed.deliveries==0,"ack held while required status seq=7 is not yet relayed");
        check(host.peers_[0]->held_acks.size()==1,"one held ack queued");
        check(host.peers_[0]->output.empty(),"held ack not queued into peer output");
        Message premature{};
        check(!receive(controller.value,premature),"peer socket receives nothing while ack is held");
        AnalyzerStatus late{}; late.state=AnalyzerState::armed; late.status_seq=7; late.active_config.net_id=13;
        slot.value=late; store(slot.ownership,ready);
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==102 && observed.ack.extra==0,"held ack released after required status relayed");
        check(observed.status_found && observed.status.status_seq==7 && observed.status.active_config.net_id==13,"required status visible when held ack delivered");
        check(host.peers_[0]->held_acks.empty(),"held_acks drained after release");

        // 3b. Unrelated stuck writing slot when required_status_seq is already
        //     relayed: ack is delivered immediately without blocking.
        check(claim(slot.ownership,free_slot,writing),"3b: pin slot[0] to writing");
        worker_ack(host,4,103,7);
        const uint64_t t1=monotonic_ns();
        collect_once(host);
        check(monotonic_ns()-t1<50'000'000u,"3b: no spin-wait for unrelated stuck writing slot");
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==103 && observed.ack.extra==0,"3b: ack delivered immediately when required status already relayed");
        check(!observed.status_found,"3b: no duplicate status fabricated");
        store(slot.ownership,free_slot);

        // 4. Slot replacement policy & PRRT_kwDOVTY2g867n8cc regression:
        //    publish_analyzer_status() prefers free slots, otherwise evicts
        //    strictly the oldest ready slot when >= 2 slots are ready, never
        //    overwriting the sole newest ready slot.
        {
            const uint64_t sgen=generation();
            Shared s=create_shared(sgen,1);
            auto& slots=s.region().analyzer.status_slots;
            auto make_status=[](uint64_t seq,uint32_t net=0) {
                AnalyzerStatus st{};
                st.state=AnalyzerState::armed;
                st.status_seq=seq;
                st.active_config.net_id=net;
                return st;
            };

            // 4a. Free slots preferred over overwriting ready slots.
            publish_analyzer_status(s.region(),make_status(10));
            publish_analyzer_status(s.region(),make_status(11));
            check(load(slots[0].ownership)==ready && slots[0].value.status_seq==10,"4a: slot[0] holds seq=10");
            check(load(slots[1].ownership)==ready && slots[1].value.status_seq==11,"4a: slot[1] holds seq=11");
            check(load(slots[2].ownership)==free_slot,"4a: slot[2] remains free");

            // 4b. When all 3 slots are ready, evict strictly the oldest ready slot.
            publish_analyzer_status(s.region(),make_status(12));
            check(load(slots[2].ownership)==ready && slots[2].value.status_seq==12,"4b: slot[2] holds seq=12");
            publish_analyzer_status(s.region(),make_status(13));
            check(load(slots[0].ownership)==ready && slots[0].value.status_seq==13,"4b: oldest slot[0] replaced by seq=13");
            check(load(slots[1].ownership)==ready && slots[1].value.status_seq==11,"4b: slot[1] untouched");
            check(load(slots[2].ownership)==ready && slots[2].value.status_seq==12,"4b: slot[2] untouched");

            // 4c. With one slot reading, evict the older of the two remaining ready slots.
            check(claim(slots[1].ownership,ready,reading),"4c: claim slot[1] for reading");
            publish_analyzer_status(s.region(),make_status(14));
            check(load(slots[2].ownership)==ready && slots[2].value.status_seq==14,"4c: older ready slot[2] replaced by seq=14");
            check(load(slots[0].ownership)==ready && slots[0].value.status_seq==13,"4c: newest slot[0] untouched");
            check(load(slots[1].ownership)==reading,"4c: reading slot[1] untouched");
            store(slots[1].ownership,free_slot);
            AnalyzerStatus out{};
            check(latest_analyzer_status(s.region(),sgen,out) && out.status_seq==14,"4c: latest returns seq=14");
        }

        // 4d. Supervisor end-to-end: older status + command status in slots 0 and 1,
        //     slot 2 pinned to writing (active newer write); collect() relays seq=21
        //     alongside the command ack without waiting on slot 2.
        worker_status(host,20,40);
        worker_status(host,21,41);
        worker_ack(host,5,104,21);
        auto& slot2=host.shared_.region().analyzer.status_slots[2];
        check(claim(slot2.ownership,free_slot,writing),"4d: pin slot[2] to writing");
        collect_once(host);
        check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==104 && observed.ack.extra==0,"4d: ack delivered");
        check(observed.status_found && observed.status.status_seq==21 && observed.status.active_config.net_id==41,
              "4d: command status seq=21 relayed despite active newer write in slot[2]");
        store(slot2.ownership,free_slot);

        // 5. 2-thread SPSC concurrency stress test: producer publishes 8,000
        //    monotonic status_seq values and pushes an ack every 10 publications;
        //    consumer asserts max_seen_seq >= ack.value on every single ack.
        {
            constexpr uint64_t kTotalPubs=8000;
            constexpr uint64_t kAckStride=10;
            constexpr uint64_t kTotalAcks=kTotalPubs/kAckStride;
            const uint64_t stress_gen=generation();
            Shared stress=create_shared(stress_gen,1);
            std::atomic<bool> producer_done{false};
            std::atomic<bool> abort_producer{false};
            std::thread producer([&]() {
                for(uint64_t seq=1;seq<=kTotalPubs;++seq) {
                    if(abort_producer.load(std::memory_order_acquire)) break;
                    AnalyzerStatus st{};
                    st.state=AnalyzerState::armed;
                    st.status_seq=seq;
                    st.active_config.net_id=static_cast<uint32_t>(seq&0x3Fu);
                    publish_analyzer_status(stress.region(),st);
                    if(seq%kAckStride==0) {
                        Message ack{};
                        ack.kind=Kind::completed;
                        ack.status=Status::ok;
                        ack.generation=stress_gen;
                        ack.command_id=seq/kAckStride;
                        ack.value=seq;
                        while(!push(stress.region().acks,ack)) {
                            if(abort_producer.load(std::memory_order_acquire)) break;
                            std::this_thread::yield();
                        }
                    }
                }
                producer_done.store(true,std::memory_order_release);
            });
            struct ThreadGuard {
                std::thread& t;
                std::atomic<bool>& abort_flag;
                ~ThreadGuard() {
                    abort_flag.store(true,std::memory_order_release);
                    if(t.joinable()) t.join();
                }
            } guard{producer,abort_producer};

            uint64_t acks_seen=0;
            uint64_t max_seen_seq=0;
            auto handle_ack=[&](const Message& ack) {
                ++acks_seen;
                while(max_seen_seq<ack.value) {
                    const bool done_before=producer_done.load(std::memory_order_acquire);
                    AnalyzerStatus st{};
                    if(latest_analyzer_status(stress.region(),stress_gen,st) && st.status_seq>max_seen_seq) {
                        max_seen_seq=st.status_seq;
                    }
                    if(max_seen_seq<ack.value) {
                        check(!done_before,"5: SPSC status_seq missing after producer finished");
                        std::this_thread::yield();
                    }
                }
            };
            while(acks_seen<kTotalAcks) {
                Message ack{};
                if(pop(stress.region().acks,ack)) {
                    handle_ack(ack);
                } else if(producer_done.load(std::memory_order_acquire)) {
                    check(pop(stress.region().acks,ack),"5: producer exited before all acks observed");
                    handle_ack(ack);
                } else {
                    std::this_thread::yield();
                }
            }
            producer.join();
            check(acks_seen==kTotalAcks && max_seen_seq==kTotalPubs,"5: SPSC stress observed all 800 acks and final status");
        }

        // 6. Peer onboarding: accept_peer() consuming a fresh worker status
        //    must relay it to ALL existing peers (as well as the new peer)
        //    without duplicating it on subsequent idle collect() passes.
        {
            worker_status(host,25,55);
            worker_ack(host,6,105,25);
            Fd peer2_client=connect(path);
            host.accept_peer();
            check(host.peers_[1].has_value(),"6: second peer accepted into slot 1");
            check(host.peers_[0]->relayed_status_seq==25,"6: existing peer 0 relayed_status_seq updated to 25");
            check(host.peers_[1]->relayed_status_seq==25,"6: new peer 1 relayed_status_seq initialized to 25");
            Message hello2{};
            Shared peer2_shared=receive_shared(peer2_client.value,2,hello2);
            AnalyzerStatus p2_status{};
            check(latest_analyzer_status(peer2_shared.region(),host.generation_,p2_status) &&
                  p2_status.status_seq==25 && p2_status.active_config.net_id==55,
                  "6: new peer 2 observes seq=25 on first poll");
            check(!latest_analyzer_status(peer2_shared.region(),host.generation_,p2_status),
                  "6: new peer 2 receives seq=25 exactly once");

            collect_once(host);
            check(observed.deliveries==1 && observed.ack_received && observed.ack.request_id==105 && observed.ack.extra==0,
                  "6: existing peer 0 ack delivered on collect() with idle worker");
            check(observed.status_found && observed.status.status_seq==25 && observed.status.active_config.net_id==55,
                  "6: existing peer 0 observes seq=25 relayed during accept_peer()");
            check(!latest_analyzer_status(host.peers_[0]->shared.region(),host.generation_,drained),
                  "6: existing peer 0 received seq=25 exactly once (no duplicate)");

            collect_once(host);
            check(observed.deliveries==0,"6: idle follow-up collect delivers no ack");
            check(!latest_analyzer_status(host.peers_[0]->shared.region(),host.generation_,drained),
                  "6: idle follow-up collect does not duplicate status to peer 0");

            host.close_peer(1);
            check(!host.peers_[1].has_value(),"6: peer 1 closed cleanly");
        }

        // 7. lose_clients(..., false) settles held acks as session_lost on
        //    worker death so clients never hang waiting for an unreachable seq.
        {
            check(claim(slot.ownership,free_slot,writing),"7: pin slot[0] to writing");
            worker_ack(host,7,106,99);
            collect_once(host);
            check(observed.deliveries==0 && host.peers_[0]->held_acks.size()==1,"7: ack held while seq=99 unavailable");
            host.lose_clients("simulated worker loss",false);
            check(host.peers_[0]->held_acks.empty(),"7: lose_clients cleared held_acks");
            check(host.peers_[0]->pending==0,"7: peer pending count remains 0");
            Message lost{};
            check(receive(controller.value,lost),"7: peer received session_lost reply for held ack");
            check(lost.kind==Kind::session_lost && lost.status==Status::lost && lost.request_id==106 && lost.command_id==7,
                  "7: session_lost preserves request_id and command_id");
            store(slot.ownership,free_slot);
        }

        // 8. Natural worker exit (exited_child()) resets cached analyzer status
        //    so a dead generation cannot leak stale status metadata.
        {
            check(host.has_analyzer_status_ && host.analyzer_status_.status_seq==25,
                  "8: analyzer status cache populated prior to worker exit");
            check(kill(host.pid_,SIGTERM)==0,"8: signal owned worker child");
            check(ipc::wait(host.pidfd_.value,2000),"8: wait for owned worker child exit");
            host.exited_child();
            check(host.pid_<0,"8: exited_child reaped worker pid");
            check(!host.has_analyzer_status_ && host.analyzer_status_.status_seq==0,
                  "8: exited_child clears analyzer status cache");
        }

        check(std::none_of(host.pending_.begin(),host.pending_.end(),[](auto& p){return bool(p);}),"pending obligations settled");
        check(host.peers_[0]->pending==0 && host.peers_[0]->output.empty() && host.peers_[0]->held_acks.empty(),"no undelivered acks");
        std::cout<<"PASS supervisor relays analyzer status before delivering command acks\n";
    }
};
}
}
int main() {
    const auto root=std::getenv("VZLAB_CONTROL_TEST_ROOT");
    std::string name=((root?std::filesystem::path(root):std::filesystem::path("/tmp"))/"vzstatus-XXXXXX").string();
    const auto dir=mkdtemp(name.data());
    if(!dir) return 2;
    try {
        vzlab::control::SupervisorTest::run(std::filesystem::path(dir)/"control");
        std::filesystem::remove_all(dir); return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; std::filesystem::remove_all(dir); return 1; }
}
