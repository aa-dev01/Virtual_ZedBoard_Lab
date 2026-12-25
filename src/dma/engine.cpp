#include "trace/bounded_log.hpp"
#include "dma/engine.hpp"
#include <dlfcn.h>
#include <stdexcept>
namespace vzlab::dma {
Engine::Engine(sc_module_name name,const std::filesystem::path& model,std::ofstream* log,unsigned mode,unsigned seed):sc_module(name),log_(log) {
    library_=dlopen(model.c_str(),RTLD_NOW|RTLD_LOCAL);if(!library_){const char* err=dlerror();throw std::runtime_error(err?err:"dlopen failed");}
    auto entry=reinterpret_cast<const vzlab_dma_api*(*)()>(dlsym(library_,"vzlab_dma_model_entry_v1"));
    if(!entry || !(api_=entry()) || api_->version!=1 || api_->bytes!=sizeof(vzlab_dma_api) || !api_->create || !api_->destroy || !api_->eval)throw std::runtime_error("incompatible private DMA model");
    model_={api_->create(mode,seed),ModelDeleter{api_->destroy}};if(!model_)throw std::runtime_error("DMA model creation failed");
    bridge.clk(clk);bridge.resetn(reset_n);pins.bind(bridge);
    vzlab_dma_pins cold{};cold.reset_n=1;char error[256];error[0]='\0';
    if(api_->eval(model_.get(),0,&cold,&values,error,sizeof(error)))throw std::runtime_error(error);
    SC_METHOD(evaluate);
    sensitive<<clk<<reset_n<<active_<<pins.awvalid<<pins.awaddr<<pins.wvalid<<pins.wdata<<pins.wstrb
      <<pins.bready<<pins.arvalid<<pins.araddr<<pins.rready<<req_ready_<<rsp_valid_<<rsp_data_<<rsp_error_;
    SC_METHOD(reset_epoch);sensitive<<reset_n.neg();dont_initialize();
    SC_THREAD(transport);
}
Engine::~Engine() = default; /* model_ RAII destroys instance; DSO stays mapped to process exit */
void Engine::reset_epoch(){
    ++epoch_;completed_bytes_=0;
    if(job_active_){job_active_=false;reset_pending_=true;}
    if(!active_.read())reset_drained();
}
void Engine::reset_drained(){
    if(!reset_pending_)return;
    reset_pending_=false;++reset_cancellations;++terminal_jobs;
    trace::bounded_log(log_,[&](auto& row){row<<"DMA_RESET_CANCEL epoch="<<epoch_<<" ps="<<sc_time_stamp().value()<<'\n';});
}
void Engine::evaluate(){
    vzlab_dma_pins in{pins.awaddr.read().to_uint(),pins.wdata.read().to_uint(),pins.wstrb.read().to_uint(),pins.araddr.read().to_uint(),rsp_error_.read(),rsp_data_.read(),
      clk.read(),reset_n.read(),active_.read(),pins.awvalid.read(),pins.wvalid.read(),pins.bready.read(),pins.arvalid.read(),pins.rready.read(),req_ready_.read(),rsp_valid_.read()};
    char error[256];error[0]='\0';
    if(api_->eval(model_.get(),sc_time_stamp().value(),&in,&values,error,sizeof(error)))throw std::runtime_error(error);
    pins.awready=bool(values.awready);pins.wready=bool(values.wready);pins.bvalid=bool(values.bvalid);pins.bresp=values.bresp;
    pins.arready=bool(values.arready);pins.rvalid=bool(values.rvalid);pins.rresp=values.rresp;pins.rdata=values.rdata;
    req_valid_=bool(values.req_valid);req_write_=bool(values.req_write);address_=values.req_address;data_=values.req_data;
    src_=values.src;dst_=values.dst;length_=values.length;offset_=values.offset;tag_=values.tag;rsp_ready_=bool(values.rsp_ready);
    // This diagnoses bad RTL. It does not delay/fix its completion.
    if(reset_n.read() && (values.status&DMA_DONE) && ((values.status&DMA_BUSY) || completed_bytes_!=values.length || values.bytes!=values.length))
      throw std::runtime_error("ASSERT DMA premature completion: successful write responses do not cover length");
    if(reset_n.read()){
        if(!job_active_ && (values.status&DMA_BUSY)){job_active_=true;++accepted_jobs;}
        if(job_active_ && !(values.status&DMA_BUSY) && (values.status&(DMA_DONE|DMA_FAILED|DMA_CANCELLED))){
            job_active_=false;++terminal_jobs;
            trace::bounded_log(log_,[&](auto& row){row<<"DMA_TERMINAL ps="<<sc_time_stamp().value()<<" tag="<<values.tag<<" outcome="<<values.status<<" bytes="<<values.bytes<<'\n';});
        }
    }
    irq=bool(values.irq);
}
void Engine::transport(){
    req_ready_=true;rsp_valid_=false;active_=false;
    for(;;){
        wait(clk.posedge_event());
        if(!reset_n.read() || !req_valid_.read() || !req_ready_.read())continue;
        const Request r{src_.read(),dst_.read(),length_.read(),offset_.read(),tag_.read(),address_.read(),data_.read(),req_write_.read()};
        const auto epoch=epoch_;
        if(!r.write && r.offset==0)completed_bytes_=0;
        active_=true;req_ready_=false;
        uint32_t error=0,result=0;
        #ifdef VZLAB_DMA_BYPASS_GUARD
        if(false)error=DMA_ERR_RANGE; // Test-only deliberate defect, separate executable.
#else
        if(!permitted(r))error=DMA_ERR_RANGE;
#endif
        else{
            // Explicit LE bytes: no host-native scalar layout assumption on the wire.
            unsigned char bytes[4];for(unsigned i=0;i<4;++i)bytes[i]=(r.data>>(8*i))&255;
            tlm::tlm_generic_payload tr;tr.set_address(r.address);tr.set_command(r.write?tlm::TLM_WRITE_COMMAND:tlm::TLM_READ_COMMAND);
            tr.set_data_ptr(bytes);tr.set_data_length(4);tr.set_streaming_width(4);tr.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
            sc_time delay=SC_ZERO_TIME;++transactions;memory->b_transport(tr,delay);if(delay!=SC_ZERO_TIME)wait(delay);
            if(tr.get_response_status()!=tlm::TLM_OK_RESPONSE)error=DMA_ERR_TRANSPORT;
            else if(r.write){++writes;if(epoch==epoch_)completed_bytes_+=4;}
            else for(unsigned i=0;i<4;++i)result|=uint32_t(bytes[i])<<(8*i);
        }
        if(error)++errors;
        trace::bounded_log(log_,[&](auto& row){
          row<<"DMA ps="<<sc_time_stamp().value()<<" tag="<<r.tag<<" offset="<<r.offset<<" op="<<(r.write?'W':'R')
            <<" addr="<<std::hex<<r.address<<" data="<<(r.write?r.data:result)<<std::dec<<" error="<<error<<" epoch="<<epoch<<'\n';
        });
        if(epoch!=epoch_ || !reset_n.read()){
            reset_drained();active_=false;req_ready_=true;continue;
        }
        rsp_data_=result;rsp_error_=error;rsp_valid_=true;
        // Completion payload is immutable through the RTL response handshake.
        do{wait(clk.posedge_event());}while(reset_n.read() && epoch==epoch_ && !rsp_ready_.read());
        if(epoch!=epoch_ || !reset_n.read())reset_drained();
        rsp_valid_=false;active_=false;req_ready_=true;
    }
}
}
