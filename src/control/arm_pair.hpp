#pragma once
#include "ipc/transport.hpp"
#include "control/uart_pty.hpp"
#include <filesystem>
#include <string>
#include <string_view>

namespace vzlab::control {
struct ArmConfig {
    bool enabled{};
    std::filesystem::path qemu,firmware,hardware,evidence;
    bool linux_profile{};
    bool dma_profile{};
    bool smp_profile{};
    bool uart_pty{},spi_profile{},i2c_profile{},gem_profile{};
    std::string gem_mode{"auto"};
    bool gem_echo{};
    std::filesystem::path dma_model,spi_model,spi_device,i2c_model,i2c_device;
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
    int terminal_event()const{return terminal_.events()?terminal_.event():-1;}
    short terminal_events()const{return terminal_.events();}
    int input_event()const{return input_running_ && terminal_.pending_input()?input_.value:-1;}
    ipc::UartStatus terminal_status()const{return terminal_.status();}
    int log_event()const{return error_.value;}
    pid_t pid()const{return pid_;}
    const std::filesystem::path& dma_model()const{return config_.dma_model;}
    const std::filesystem::path& spi_model()const{return config_.spi_model;}
    const std::filesystem::path& spi_device()const{return config_.spi_device;}
    const std::filesystem::path& i2c_model()const{return config_.i2c_model;}
    const std::filesystem::path& i2c_device()const{return config_.i2c_device;}
    bool dma_profile()const{return config_.dma_profile;}
    unsigned cpus()const{return config_.smp_profile?2:1;}
    unsigned mode()const{return config_.smp_profile?3:config_.dma_profile?2:1;}
    bool linux_profile()const{return config_.linux_profile;}
    bool gem_profile()const{return config_.gem_profile;}
    const std::string& gem_mode()const{return config_.gem_mode;}
    bool gem_echo()const{return config_.gem_echo;}
    const std::string& uart()const{return uart_tail_;}
    static std::string display_bytes(const std::string& bytes){
        std::string out;const char hex[]="0123456789abcdef";
        for(unsigned char c:bytes){if(c>=32 && c<127 && c!='\\')out+=char(c);else{out+="\\x";out+=hex[c>>4];out+=hex[c&15];}}
        return out;
    }
    const std::string& diagnostic()const{return error_tail_;}
    const std::string& guest_diagnostic()const{return verdict_;}
    const std::filesystem::path& runtime()const{return runtime_;}
    std::filesystem::path bus_log()const{return evidence_.empty()?std::filesystem::path{}:evidence_/"bus.log";}
private:
    friend struct ArmConsoleTest; // focused pipe/lifetime fixture; no public ABI
    std::string line(int timeout_ms);
    std::string command(const char* operation,std::string_view confirming_event={});
    void console_bytes(const char* bytes,size_t count);
    void reset_console();
    ArmConfig config_;
    std::filesystem::path runtime_,evidence_;
    pid_t pid_{-1};
    ipc::Fd pidfd_,qmp_,uart_,error_,input_;
    UartPty terminal_;bool input_running_{};bool loss_reported_{};
    std::string pending_,uart_tail_,error_tail_,verdict_;
    std::string console_scan_;
    bool verdict_failed_{},verdict_open_{};
    uint64_t next_id_{1}; size_t captured_{},captured_uart_{};
    bool boot_started_{};
};
}
