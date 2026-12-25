#pragma once
#include "arm/axi_signals.hpp"
#include <tlm_utils/simple_initiator_socket.h>
#include <tlm_utils/simple_target_socket.h>
using namespace sc_core;
using namespace sc_dt;
#include "tlm-bridges/tlm2axilite-bridge.h"
#include "plugin/host.hpp"
#include "i2c/model_abi.h"
#include "i2c_registers.h"
#include <fstream>
#include <memory>
namespace vzlab::i2c {
class Engine:public sc_module {
public:
 sc_in<bool> clk{"clk"},reset_n{"reset_n"};
 arm::AxiSignals pins;tlm2axilite_bridge<32,32> bridge{"i2c_axilite",false};
 Capture capture{false};ActivityGuard guard{4096};
 Net scl{"scl",0,1,Pull::up,guard,capture},reset{"resolved_reset_n",1,1,Pull::none,guard,capture},sda{"sda",2,1,Pull::up,guard,capture};
 plugin::Host devices;vzlab_i2c_values values{};
 uint64_t starts{},stops{},rises{},falls{},stretch_waits{};
 SC_HAS_PROCESS(Engine);
 Engine(sc_module_name,const std::filesystem::path&,const std::filesystem::path&,std::ofstream* log=nullptr,unsigned mode=1,unsigned seed=1);
 ~Engine();void cold_start(){devices.cold_start();}
 void attach_capture(Capture* external_capture) {
  if(external_capture) {
   scl.rebind_capture(*external_capture, 10);
   sda.rebind_capture(*external_capture, 11);
   reset.rebind_capture(*external_capture, 26);
  }
 }
 bool inject_fault(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask = ~0ULL) {
  switch (net_id) {
  case 10: scl.set_fault(kind, bit_mask); return true;
  case 11: sda.set_fault(kind, bit_mask); return true;
  case 26: reset.set_fault(kind, bit_mask); return true;
  default: return false;
  }
 }
 void clear_fault(uint32_t net_id = 0xFFFFFFFFu) {
  if (net_id == 0xFFFFFFFFu) {
   scl.clear_fault(); sda.clear_fault(); reset.clear_fault();
  } else {
   switch (net_id) {
   case 10: scl.clear_fault(); break;
   case 11: sda.clear_fault(); break;
   case 26: reset.clear_fault(); break;
   default: break;
   }
  }
 }
private:
 struct ModelDeleter {
  void (*destroy)(void*){nullptr};
  void operator()(void* p) const noexcept { if (p && destroy) destroy(p); }
 };
 void evaluate();void observe();
 DriverHandle scl_driver_,sda_driver_,reset_driver_;
 void* library_{};const vzlab_i2c_api* api_{};
 std::unique_ptr<void, ModelDeleter> model_{nullptr, ModelDeleter{}};
 std::ofstream* log_{};bool faulted_{},previous_clk_{},last_scl_{true},last_sda_{true};std::string diagnostic_;
 uint64_t byte_rises_{},byte_falls_{};
};
}
