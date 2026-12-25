#pragma once
#include <systemc>
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "arm/axi_signals.hpp"
#include "dma/model_abi.h"
#include "dma/range.hpp"
#include <filesystem>
#include <fstream>
#include <memory>
namespace vzlab::dma {
class Engine : public sc_module {
public:
    sc_in<bool> clk{"clk"},reset_n{"reset_n"};
    sc_signal<bool> irq{"dma_irq"};
    arm::AxiSignals pins;
    tlm2axilite_bridge<32,32> bridge{"dma_axilite",false};
    tlm_utils::simple_initiator_socket<Engine> memory{"managed_ddr"};
    vzlab_dma_values values{};
    uint64_t transactions{},writes{},errors{},reset_cancellations{},accepted_jobs{},terminal_jobs{};
    SC_HAS_PROCESS(Engine);
    Engine(sc_module_name,const std::filesystem::path&,std::ofstream* log=nullptr,unsigned mode=1,unsigned seed=1);
    ~Engine();
    bool active() const {return active_.read();}
private:
    struct ModelDeleter {
        void (*destroy)(void*){nullptr};
        void operator()(void* p) const noexcept { if (p && destroy) destroy(p); }
    };
    void evaluate();void transport();void reset_epoch();void reset_drained();
    sc_signal<bool> req_valid_,req_write_,req_ready_,rsp_valid_,rsp_ready_,active_;
    sc_signal<uint32_t> address_,data_,src_,dst_,length_,offset_,tag_,rsp_data_,rsp_error_;
    void* library_{};const vzlab_dma_api* api_{};
    std::unique_ptr<void, ModelDeleter> model_{nullptr, ModelDeleter{}};
    std::ofstream* log_{};
    uint64_t epoch_{},completed_bytes_{};
    bool job_active_{},reset_pending_{};
};
}
