#pragma once
#include "ipc/transport.hpp"
#include <filesystem>
#include <string>

namespace vzlab::control {
struct ArmConfig {
    bool enabled{};
    std::filesystem::path qemu,firmware,hardware,evidence;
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
    const std::string& uart()const{return uart_tail_;}
    const std::string& diagnostic()const{return error_tail_;}
    const std::filesystem::path& runtime()const{return runtime_;}
    std::filesystem::path bus_log()const{return evidence_.empty()?std::filesystem::path{}:evidence_/"bus.log";}
private:
    std::string line(int timeout_ms);
    std::string command(const char* operation);
    ArmConfig config_;
    std::filesystem::path runtime_,evidence_;
    pid_t pid_{-1};
    ipc::Fd pidfd_,qmp_,uart_,error_;
    std::string pending_,uart_tail_,error_tail_;
    uint64_t next_id_{1}; size_t captured_{};
    bool boot_started_{};
};
}
