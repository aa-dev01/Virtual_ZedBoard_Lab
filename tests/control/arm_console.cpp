// Fresh F1 regression: real nonblocking pipe into production ArmPair::collect.
#include "ipc/transport.hpp"
#include <filesystem>
#include <string>
#ifdef VZLAB_REVIEWED_PRIVATE_ACCESS
#define private public
#endif
#include "control/arm_pair.hpp"
#ifdef VZLAB_REVIEWED_PRIVATE_ACCESS
#undef private
#endif
#include <fcntl.h>
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
namespace vzlab::control {
struct ArmConsoleTest {
    static void check(bool ok,const char* message){if(!ok)throw ipc::Error(std::string("ASSERT ")+message);}
    static void run(const std::string& mode,const std::filesystem::path& build,const std::filesystem::path& root){
        ArmConfig config;config.linux_profile=true;
        ArmPair pair(config);ipc::Fd writer;
        auto pipe=[&]{int fds[2];check(!pipe2(fds,O_NONBLOCK|O_CLOEXEC),"nonblocking UART pipe");pair.uart_=ipc::Fd(fds[0]);writer=ipc::Fd(fds[1]);};
        auto feed=[&](const std::string& bytes){check(write(writer.value,bytes.data(),bytes.size())==ssize_t(bytes.size()),"pipe write");pair.collect();};
        const std::string pass="VZLAB PASS LINUX-UIO {\"result\":\"PASS\"}\n";
        const std::string fail="VZLAB FAIL LINUX-UIO {\"result\":\"FAIL\",\"assertion\":\"monitor_gpio\"}\n";
        pipe();
        if(mode=="burst"){
            feed(pass);feed("VZLAB FAIL LIN");
            auto burst=fail.substr(std::string("VZLAB FAIL LIN").size());burst.resize(2048,'p');feed(burst);
            check(pair.guest_diagnostic().find("monitor_gpio")!=std::string::npos,"split failure survives eviction");
            const auto failure=pair.guest_diagnostic();
            for(unsigned n=0;n<128;++n)feed(std::string(2048,'q'));
            feed(pass);check(pair.guest_diagnostic()==failure,"failure sticky after 256 KiB and later PASS");
            check(pair.uart().size()<=2048 && pair.guest_diagnostic().size()<=170,"bounded tails/diagnostic");
        }else if(mode=="split-markers"){
            for(const auto& record:{pass,fail,std::string("Kernel panic - not syncing: fixture_failure\n")}){
                // Fresh objects isolate each partition; expectations come from
                // the record itself, not parser implementation state.
                for(size_t cut=1;cut<record.size();++cut){
                    ArmPair sample(config);int fds[2];check(!pipe2(fds,O_NONBLOCK|O_CLOEXEC),"split pipe");
                    sample.uart_=ipc::Fd(fds[0]);ipc::Fd out(fds[1]);
                    check(write(out.value,record.data(),cut)==ssize_t(cut),"prefix write");sample.collect();
                    check(write(out.value,record.data()+cut,record.size()-cut)==ssize_t(record.size()-cut),"suffix write");sample.collect();
                    const auto expected=record==pass?"PASS":record==fail?"monitor_gpio":"fixture_failure";
                    check(sample.guest_diagnostic().find(expected)!=std::string::npos,"record across every collection partition");
                }
                for(size_t prefix:{511U,1023U,2047U}){
                    ArmPair sample(config);int fds[2];check(!pipe2(fds,O_NONBLOCK|O_CLOEXEC),"read-boundary pipe");
                    sample.uart_=ipc::Fd(fds[0]);ipc::Fd out(fds[1]);const auto bytes=std::string(prefix,'x')+record;
                    check(write(out.value,bytes.data(),bytes.size())==ssize_t(bytes.size()),"read-boundary write");sample.collect();sample.collect();
                    const auto expected=record==pass?"PASS":record==fail?"monitor_gpio":"fixture_failure";
                    check(sample.guest_diagnostic().find(expected)!=std::string::npos,"record crosses read and batch boundaries");
                }
            }
        }else if(mode=="sticky"){
            feed(pass);feed("Kernel pa");feed("nic - not syncing: actionable_panic\n"+std::string(1900,'x'));
            check(pair.guest_diagnostic().find("actionable_panic")!=std::string::npos,"panic supersedes PASS");
            const auto panic=pair.guest_diagnostic();feed(pass+fail);check(pair.guest_diagnostic()==panic,"first panic cannot be downgraded or replaced");
            ArmPair sample(config);int fds[2];check(!pipe2(fds,O_NONBLOCK|O_CLOEXEC),"same-batch pipe");sample.uart_=ipc::Fd(fds[0]);ipc::Fd out(fds[1]);
            auto burst=pass+fail+"Kernel panic - later\n";burst.resize(2048,'x');check(write(out.value,burst.data(),burst.size())==ssize_t(burst.size()),"burst write");sample.collect();
            check(sample.guest_diagnostic().find("monitor_gpio")!=std::string::npos,"same-batch first failure retained");
        }else if(mode=="generation-reset"){
            feed(fail);check(pair.guest_diagnostic().find("monitor_gpio")!=std::string::npos,"initial failure");
            pair.config_.qemu=root/".deps/phase2a/install/qemu/bin/qemu-system-aarch64";
            pair.config_.firmware=build/"linux_generated/boot.elf";pair.config_.hardware=build/"linux_generated/hardware.dtb";
            pair.config_.kernel=root/".deps/phase2b/install/Image";pair.config_.guest_dtb=build/"linux_generated/guest.dtb";pair.config_.initramfs=build/"linux_generated/initramfs.cpio.gz";
            // Real QEMU cold start, initially -S; no firmware/SystemC run is
            // claimed by this focused stream test. start() must reset all state.
            auto transport=pair.start(123);check(pair.guest_diagnostic().empty() && pair.uart().empty(),"new generation clears failure/tail");
            pair.stop();pipe();feed(pass);check(pair.guest_diagnostic().starts_with("VZLAB PASS"),"fresh generation admits PASS");
            feed("VZLAB FAIL LIN");transport=pair.start(124);pair.stop();pipe();feed("UX-UIO {\"assertion\":\"stale\"}\n");
            check(pair.guest_diagnostic().empty(),"new generation clears partial marker");
            feed(std::string("VZLAB FAIL LINUX-UIO ")+std::string(1000,'a')+"\n");check(pair.guest_diagnostic().size()==170,"long diagnostic bounded");
        }else if(mode=="resume-confirmation"){
            // A guest that reaches the PL first holds back the return of "cont" until the worker
            // runs, and the worker runs only after resume(). The RESUME event must be enough.
            auto resume=[](const std::string& before,const std::string& answer){
                int fds[2];check(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0,fds),"QMP socket pair");
                ArmPair sample(ArmConfig{});sample.qmp_=ipc::Fd(fds[0]);ipc::Fd qemu(fds[1]);
                const pid_t peer=fork();check(peer>=0,"QMP peer fork");
                if(peer==0){
                    std::string request;char c;
                    while(request.find('\n')==std::string::npos)if(read(qemu.value,&c,1)==1)request+=c;else usleep(500);
                    (void)!write(qemu.value,answer.data(),answer.size());for(;;)::pause();
                }
                if(!before.empty())check(write(qemu.value,before.data(),before.size())==ssize_t(before.size()),"stale event write");
                sample.pid_=peer; // stop() reaps it, as it does QEMU
                try{sample.resume();}catch(const ipc::Error&){return false;}
                return sample.input_running_;
            };
            const std::string event="{\"timestamp\": {\"seconds\": 1, \"microseconds\": 2}, \"event\": \"RESUME\"}\r\n";
            check(resume("",event),"RESUME confirms a held-back return");
            check(resume("",event+"{\"return\": {}, \"id\": 1}\r\n"),"ordinary cont outcome");
            check(!resume("","{\"error\": {\"class\": \"GenericError\"}, \"id\": 1}\r\n"),"rejected cont is reported");
            check(!resume(event,""),"an older RESUME confirms nothing");
        }else throw ipc::Error("unknown console fixture");
        std::cout<<"PASS production console "<<mode<<"\n";
    }
};
}
int main(int argc,char**argv){try{if(argc!=4)throw vzlab::ipc::Error("case build root required");vzlab::control::ArmConsoleTest::run(argv[1],argv[2],argv[3]);return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
