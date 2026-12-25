#pragma once
#include "arm/axi_signals.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "plugin/host.hpp"
#include "spi/model_abi.h"
#include "spi_registers.h"
#include <fstream>
#include <memory>
namespace vzlab::spi {
class Engine:public sc_core::sc_module {
public:
 sc_core::sc_in<bool> clk{"clk"},reset_n{"reset_n"};
 arm::AxiSignals pins;tlm2axilite_bridge<32,32> bridge{"spi_axilite",false};
 Capture capture{false};ActivityGuard guard{4096};
 Net sclk{"sclk",0,1,Pull::none,guard,capture},reset{"resolved_reset_n",1,1,Pull::none,guard,capture},
 cs{"cs_n",2,1,Pull::none,guard,capture},mosi{"mosi",3,1,Pull::none,guard,capture},miso{"miso",4,1,Pull::none,guard,capture};
 plugin::Host devices;
 vzlab_spi_values values{};
 SC_HAS_PROCESS(Engine);
 Engine(sc_core::sc_module_name,const std::filesystem::path& model,const std::filesystem::path& device,std::ofstream* log=nullptr,unsigned mode=1,unsigned seed=1);
 ~Engine();
 void cold_start(){devices.cold_start();}
 void attach_capture(Capture* external_capture) {
  if(external_capture) {
   sclk.rebind_capture(*external_capture, 21);
   cs.rebind_capture(*external_capture, 22);
   mosi.rebind_capture(*external_capture, 23);
   miso.rebind_capture(*external_capture, 24);
   reset.rebind_capture(*external_capture, 25);
  }
 }
 bool inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = ~0ULL) {
  switch (net_id) {
  case 21: sclk.set_fault(kind, bit_mask); return true;
  case 22: cs.set_fault(kind, bit_mask); return true;
  case 23: mosi.set_fault(kind, bit_mask); return true;
  case 24: miso.set_fault(kind, bit_mask); return true;
  case 25: reset.set_fault(kind, bit_mask); return true;
  default: return false;
  }
 }
 void clear_fault(uint32_t net_id = 0xFFFFFFFFu) {
  if (net_id == 0xFFFFFFFFu) {
   sclk.clear_fault(); cs.clear_fault(); mosi.clear_fault(); miso.clear_fault(); reset.clear_fault();
  } else {
   switch (net_id) {
   case 21: sclk.clear_fault(); break;
   case 22: cs.clear_fault(); break;
   case 23: mosi.clear_fault(); break;
   case 24: miso.clear_fault(); break;
   case 25: reset.clear_fault(); break;
   default: break;
   }
  }
 }
private:
 struct ModelDeleter {
  void (*destroy)(void*){nullptr};
  void operator()(void* p) const noexcept { if (p && destroy) destroy(p); }
 };
 void evaluate();
 DriverHandle clock_driver_,reset_driver_,cs_driver_,mosi_driver_;
 void* library_{};const vzlab_spi_api* api_{};
 std::unique_ptr<void, ModelDeleter> model_{nullptr, ModelDeleter{}};
 std::ofstream* log_{};bool faulted_{};std::string diagnostic_;
 bool previous_clk_{};unsigned rises_{},falls_{};uint64_t records_{};
};
}
