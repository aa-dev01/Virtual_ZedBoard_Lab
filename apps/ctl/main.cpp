#include "control/client.hpp"
#include "launch_info.hpp"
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
        if(argc==2 && std::string_view(argv[1])=="--launch-info")return launch_info::describe();
        std::filesystem::path socket="/tmp/vzlab-"+std::to_string(getuid())+".sock",worker=VZLAB_WORKER,model=VZLAB_WORKER_MODEL;
        vzlab::control::ArmConfig arm;
#ifdef VZLAB_ARM_ENABLED
        arm.qemu=VZLAB_QEMU;arm.firmware=VZLAB_ARM_FIRMWARE;arm.hardware=VZLAB_ARM_HARDWARE;
#endif
        [[maybe_unused]] bool model_given=false,firmware_given=false,hardware_given=false;
        std::vector<std::string> arguments;
        for(int n=1;n<argc;++n) {
            std::string arg=argv[n];
            if(arg=="--i2c"){arm.enabled=true;arm.linux_profile=true;arm.i2c_profile=true;continue;}
            if(arg=="--i2c-model" || arg=="--i2c-device"){
                if(++n==argc)throw vzlab::ipc::Error("missing I2C option value");
                (arg=="--i2c-model"?arm.i2c_model:arm.i2c_device)=argv[n];continue;
            }
            if(arg=="--spi"){arm.enabled=true;arm.linux_profile=true;arm.spi_profile=true;continue;}
            if(arg=="--spi-model" || arg=="--spi-device"){
                if(++n==argc)throw vzlab::ipc::Error("missing SPI option value");
                (arg=="--spi-model"?arm.spi_model:arm.spi_device)=argv[n];continue;
            }
            if(arg=="--uart-pty"){arm.uart_pty=true;continue;}
            if(arg=="--arm") {arm.enabled=true;continue;}
            if(arg=="--smp") {arm.enabled=true;arm.linux_profile=true;arm.dma_profile=true;arm.smp_profile=true;continue;}
            if(arg=="--dma") {arm.enabled=true;arm.linux_profile=true;arm.dma_profile=true;continue;}
            if(arg=="--dma-model") {if(++n==argc)throw vzlab::ipc::Error("missing DMA model");arm.dma_model=argv[n];continue;}
            if(arg=="--linux") {arm.enabled=true;arm.linux_profile=true;continue;}
            if(arg=="--linux-image" || arg=="--guest-dtb" || arg=="--initramfs") {
                if(++n==argc)throw vzlab::ipc::Error("missing Linux option value");
                (arg=="--linux-image"?arm.kernel:arg=="--guest-dtb"?arm.guest_dtb:arm.initramfs)=argv[n];continue;
            }
            if(arg=="--qemu" || arg=="--firmware" || arg=="--hardware" || arg=="--arm-evidence") {
                if(++n==argc)throw vzlab::ipc::Error("missing ARM option value");
                if(arg=="--firmware")firmware_given=true;
                if(arg=="--hardware")hardware_given=true;
                (arg=="--qemu"?arm.qemu:arg=="--firmware"?arm.firmware:arg=="--hardware"?arm.hardware:arm.evidence)=argv[n];continue;
            }
            if(arg=="--socket" || arg=="--worker" || arg=="--model") {
                if(++n==argc) throw vzlab::ipc::Error("missing option value");
                if(arg=="--model")model_given=true;
                (arg=="--socket"?socket:arg=="--worker"?worker:model)=argv[n];
            } else arguments.push_back(arg);
        }
        if(arguments.empty() || arguments[0]=="--help") {
            std::cout<<"vzlabctl [--socket PATH] serve [--worker FILE] [--model FILE]\n"
                "vzlabctl [--socket PATH] --arm [--arm-evidence DIR] serve [--uart-pty]\n"
                "vzlabctl [--socket PATH] --linux|--dma|--smp|--spi|--i2c [--arm-evidence DIR] serve\n"
                "vzlabctl [--socket PATH] status|pause|resume|step|advance CYCLES|inputs SWITCHES BUTTONS|sda-drive 0|1|X|Z|restart|shutdown|stop\n"; return 0;
        }
        if((!arm.i2c_model.empty() || !arm.i2c_device.empty()) && !arm.i2c_profile)throw vzlab::ipc::Error("I2C overrides require --i2c");
        if(arm.i2c_profile && arm.spi_profile)throw vzlab::ipc::Error("select one finite guest peripheral demo per session");
        if((!arm.spi_model.empty() || !arm.spi_device.empty()) && !arm.spi_profile)throw vzlab::ipc::Error("SPI overrides require --spi");
        if(!arm.dma_model.empty() && !arm.dma_profile)throw vzlab::ipc::Error("--dma-model requires --dma");
        if(arm.uart_pty && !arm.enabled)throw vzlab::ipc::Error("--uart-pty requires an ARM-family session");
        if(arguments[0]=="serve") {
            if(arm.enabled) {
#ifdef VZLAB_ARM_ENABLED
                if(!model_given)model=VZLAB_ARM_MODEL;
#else
                throw vzlab::ipc::Error("ARM/PL is optional; explicitly bootstrap and enable VZLAB_ARM");
#endif
            }
            if(arm.linux_profile) {
#ifdef VZLAB_LINUX_ENABLED
                if(!firmware_given)arm.firmware=VZLAB_LINUX_BOOT;
                if(!hardware_given)arm.hardware=VZLAB_LINUX_HARDWARE;
                if(arm.kernel.empty())arm.kernel=VZLAB_LINUX_IMAGE;
                if(arm.guest_dtb.empty())arm.guest_dtb=VZLAB_LINUX_GUEST_DTB;
                if(arm.initramfs.empty())arm.initramfs=VZLAB_LINUX_INITRAMFS;
#else
                throw vzlab::ipc::Error("Linux is optional; explicitly bootstrap and enable VZLAB_LINUX");
#endif
            }
            if(arm.dma_profile){
#ifdef VZLAB_DMA_ENABLED
                if(arm.dma_model.empty())arm.dma_model=VZLAB_DMA_MODEL;
                if(!hardware_given)arm.hardware=VZLAB_DMA_HARDWARE;
                if(arm.kernel==VZLAB_LINUX_IMAGE)arm.kernel=VZLAB_DMA_IMAGE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB)arm.guest_dtb=VZLAB_DMA_GUEST_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS)arm.initramfs=VZLAB_DMA_INITRAMFS;
#else
                throw vzlab::ipc::Error("DMA is optional; explicitly bootstrap and enable VZLAB_DMA");
#endif
            }
            if(arm.smp_profile){
#ifdef VZLAB_SMP_ENABLED
                if(!hardware_given)arm.hardware=VZLAB_SMP_HARDWARE;
                if(!firmware_given)arm.firmware=VZLAB_SMP_BOOT;
                if(arm.kernel==VZLAB_DMA_IMAGE)arm.kernel=VZLAB_SMP_IMAGE;
                if(arm.guest_dtb==VZLAB_DMA_GUEST_DTB)arm.guest_dtb=VZLAB_SMP_GUEST_DTB;
                if(arm.initramfs==VZLAB_DMA_INITRAMFS)arm.initramfs=VZLAB_SMP_INITRAMFS;
#else
                throw vzlab::ipc::Error("SMP is optional; explicitly bootstrap and enable VZLAB_SMP");
#endif
            }
            if(arm.spi_profile){
#ifdef VZLAB_SPI_ENABLED
                if(arm.spi_model.empty())arm.spi_model=VZLAB_SPI_MODEL;
                if(arm.spi_device.empty())arm.spi_device=VZLAB_SPI_DEVICE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb==VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb==VZLAB_SMP_GUEST_DTB
#endif
                )
                    arm.guest_dtb=arm.smp_profile?VZLAB_SPI_SMP_DTB:VZLAB_SPI_SINGLE_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs==VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs==VZLAB_SMP_INITRAMFS
#endif
                )arm.initramfs=VZLAB_SPI_INITRAMFS;
#else
                throw vzlab::ipc::Error("SPI is optional; configure VZLAB_SPI=ON");
#endif
            }
            if(arm.i2c_profile){
#ifdef VZLAB_I2C_ENABLED
                if(arm.i2c_model.empty())arm.i2c_model=VZLAB_I2C_MODEL;
                if(arm.i2c_device.empty())arm.i2c_device=VZLAB_I2C_DEVICE;
                if(arm.guest_dtb==VZLAB_LINUX_GUEST_DTB
#ifdef VZLAB_DMA_ENABLED
                    || arm.guest_dtb==VZLAB_DMA_GUEST_DTB
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.guest_dtb==VZLAB_SMP_GUEST_DTB
#endif
                )arm.guest_dtb=arm.smp_profile?VZLAB_I2C_SMP_DTB:VZLAB_I2C_SINGLE_DTB;
                if(arm.initramfs==VZLAB_LINUX_INITRAMFS
#ifdef VZLAB_DMA_ENABLED
                    || arm.initramfs==VZLAB_DMA_INITRAMFS
#endif
#ifdef VZLAB_SMP_ENABLED
                    || arm.initramfs==VZLAB_SMP_INITRAMFS
#endif
                )arm.initramfs=VZLAB_I2C_INITRAMFS;
#else
                throw vzlab::ipc::Error("I2C is optional; configure VZLAB_I2C=ON");
#endif
            }
            return vzlab::control::supervise(socket,worker,model,arm);
        }
        const std::map<std::string,vzlab::ipc::Op> operations{{"status",vzlab::ipc::Op::status},{"inputs",vzlab::ipc::Op::inputs},
            {"pause",vzlab::ipc::Op::pause},{"resume",vzlab::ipc::Op::resume},{"step",vzlab::ipc::Op::step},
            {"advance",vzlab::ipc::Op::advance},{"restart",vzlab::ipc::Op::restart},{"shutdown",vzlab::ipc::Op::shutdown},{"stop",vzlab::ipc::Op::server_stop},{"sda-drive",vzlab::ipc::Op::sda_drive}};
        const auto op=operations.at(arguments[0]);
        const size_t expected=op==vzlab::ipc::Op::inputs?3:op==vzlab::ipc::Op::advance || op==vzlab::ipc::Op::sda_drive?2:1;
        if(arguments.size()!=expected) throw vzlab::ipc::Error("wrong command argument count");
        const auto value=expected>1?(arguments[1]=="X"?2:arguments[1]=="Z"?3:number(arguments[1])):0;
        vzlab::control::Client client(socket); auto reply=client.command(op,value,expected>2?number(arguments[2]):0);
        std::cout<<"generation="<<reply.generation<<" request="<<reply.request_id<<" command="<<reply.command_id
            <<" status="<<reply.status<<" time_ps="<<reply.time_ps<<" boundary="<<reply.boundary
            <<(op==vzlab::ipc::Op::restart?" new_generation=":" extra=")<<reply.extra<<'\n';
        vzlab::ipc::Snapshot snapshot; bool snapshot_ready=false;
        if(op!=vzlab::ipc::Op::restart && op!=vzlab::ipc::Op::server_stop) {
            for(unsigned n=0;n<100 && !snapshot_ready;++n) {
                snapshot_ready=client.snapshot(snapshot) && (!reply.command_id || (snapshot.serial>=reply.value && snapshot.boundary>=reply.boundary));
                if(!snapshot_ready) vzlab::ipc::wait(client.event(),10);
            }
        }
        if(snapshot_ready) {
            std::cout<<"snapshot state="<<snapshot.state<<" time_ps="<<snapshot.time_ps<<" pid="<<snapshot.worker_pid<<" mode="<<snapshot.mode<<" cpus="<<vzlab::ipc::configured_cpus(snapshot)<<" qemu_pid="<<snapshot.qemu_pid<<" telemetry="<<snapshot.telemetry<<" dropped="<<snapshot.dropped<<'\n';
            const auto& u=snapshot.uart;
            std::cout<<"uart availability="<<u.state<<" epoch="<<u.generation<<" endpoint="<<u.endpoint
                <<" input_accepted="<<u.input_accepted<<" input_forwarded="<<u.input_forwarded<<" input_pending="<<u.input_pending<<" input_discarded="<<u.input_discarded
                <<" output_observed="<<u.output_observed<<" output_forwarded="<<u.output_forwarded<<" output_pending="<<u.output_pending<<" output_dropped="<<u.output_dropped<<'\n';
            for(size_t n=0;n<snapshot.signals.size();++n) std::cout<<"signal="<<n<<" bits="<<snapshot.signals[n].bits<<" x="<<snapshot.signals[n].x<<" z="<<snapshot.signals[n].z<<'\n';
            if(*snapshot.diagnostic)std::cout<<"diagnostic: "<<snapshot.diagnostic<<'\n';
        }
        if(*reply.diagnostic) std::cerr<<reply.diagnostic<<'\n';
        return reply.status?vzlab::ipc::again==reply.status?2:1:0;
    } catch(const std::exception& e) { std::cerr<<"vzlabctl: "<<e.what()<<'\n'; return 1; }
}
