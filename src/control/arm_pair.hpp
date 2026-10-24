#pragma once
#include "ipc/transport.hpp"
#include <filesystem>
#include <string>

namespace vzlab::control {
struct ArmConfig {
    bool enabled{};
    std::filesystem::path qemu,firmware,hardware,evidence;
    bool linux_profile{};
    bool dma_profile{};
    bool smp_profile{};
    std::filesystem::path dma_model;
    std::filesystem::path kernel,guest_dtb,initramfs;
};
// No SystemC dependency. Owns confirmed QEMU lifetime, not PL physical time.
class ArmPair {
public:
    explicit ArmPair(ArmConfig config):config_(std::move(config)){}
    ~ArmPair(){stop();}
    ipc::Fd start(uint64_t generation);
    void ready();
    void pause();
    void resume();
    void stop() noexcept;
    void collect();
    int event()const{return pidfd_.value;}
    int uart_event()const{return uart_.value;}
    int log_event()const{return error_.value;}
    pid_t pid()const{return pid_;}
    const std::filesystem::path& dma_model()const{return config_.dma_model;}
    bool dma_profile()const{return config_.dma_profile;}
    unsigned cpus()const{return config_.smp_profile?2:1;}
    unsigned mode()const{return config_.smp_profile?3:config_.dma_profile?2:1;}
    bool linux_profile()const{return config_.linux_profile;}
    const std::string& uart()const{return uart_tail_;}
    const std::string& diagnostic()const{return error_tail_;}
    const std::string& guest_diagnostic()const{return verdict_;}
    const std::filesystem::path& runtime()const{return runtime_;}
    std::filesystem::path bus_log()const{return evidence_.empty()?std::filesystem::path{}:evidence_/"bus.log";}
private:
    friend struct ArmConsoleTest; // focused pipe/lifetime fixture; no public ABI
    std::string line(int timeout_ms);
    std::string command(const char* operation);
    void console_bytes(const char* bytes,size_t count);
    void reset_console();
    ArmConfig config_;
    std::filesystem::path runtime_,evidence_;
    pid_t pid_{-1};
    ipc::Fd pidfd_,qmp_,uart_,error_;
    std::string pending_,uart_tail_,error_tail_,verdict_;
    std::string console_scan_;
    bool verdict_failed_{},verdict_open_{};
    uint64_t next_id_{1}; size_t captured_{};
    bool boot_started_{};
};
}
