#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vzlab::gem {

class UniqueFd {
public:
    UniqueFd() noexcept = default;
    explicit UniqueFd(int fd) noexcept : fd_(fd) {}
    ~UniqueFd();

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    UniqueFd(UniqueFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd& operator=(UniqueFd&& other) noexcept;

    void reset(int fd = -1) noexcept;
    [[nodiscard]] int release() noexcept { return std::exchange(fd_, -1); }
    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }

private:
    int fd_{-1};
};

enum class TapMode {
    Auto,
    TapOnly,
    Socketpair,
    Disabled,
};

struct TapConfig {
    TapMode mode{TapMode::Auto};
    std::string device_name{"tap-vz0"};
};

class TapBridge {
public:
    using Config = TapConfig;

    static constexpr std::size_t kMinEthFrame = 14u;
    static constexpr std::size_t kMaxEthFrame = 16384u;

    TapBridge();
    explicit TapBridge(TapConfig cfg);

    TapBridge(const TapBridge&) = delete;
    TapBridge& operator=(const TapBridge&) = delete;
    TapBridge(TapBridge&&) noexcept = default;
    TapBridge& operator=(TapBridge&&) noexcept = default;
    ~TapBridge() = default;

    [[nodiscard]] bool has_rx_ready(int timeout_ms = 0) const;
    bool send_frame(const std::vector<uint8_t>& frame);
    bool try_recv_frame(std::vector<uint8_t>& out_frame);
    std::size_t drain_rx(
        std::size_t max_frames,
        const std::function<bool(std::vector<uint8_t>)>& on_frame);

    [[nodiscard]] int host_fd() const noexcept { return host_fd_.get(); }
    [[nodiscard]] int peer_fd() const noexcept { return peer_fd_.get(); }
    [[nodiscard]] int epoll_fd() const noexcept { return epoll_fd_.get(); }
    [[nodiscard]] bool is_real_tap() const noexcept { return is_real_tap_; }
    [[nodiscard]] bool is_socketpair() const noexcept { return is_socketpair_; }
    [[nodiscard]] const std::string& device_name() const noexcept { return device_name_; }
    [[nodiscard]] uint64_t tx_frames() const noexcept { return tx_frames_; }
    [[nodiscard]] uint64_t rx_frames() const noexcept { return rx_frames_; }
    [[nodiscard]] uint64_t tx_drops() const noexcept { return tx_drops_; }

private:
    bool try_open_tap(const std::string& requested_name, std::string& error_out);
    void open_socketpair();
    void setup_epoll();

    std::string device_name_{"tap-vz0"};
    UniqueFd host_fd_{};
    UniqueFd peer_fd_{};
    UniqueFd epoll_fd_{};
    bool is_real_tap_{false};
    bool is_socketpair_{false};
    uint64_t tx_frames_{0u};
    uint64_t rx_frames_{0u};
    uint64_t tx_drops_{0u};
    std::vector<uint8_t> rx_scratch_{};
};

class LoopbackSwitch {
public:
    using RxDeliver = std::function<bool(std::vector<uint8_t>)>;

    std::size_t add_port(RxDeliver rx_deliver);
    void forward(std::size_t src_port, const std::vector<uint8_t>& frame);
    [[nodiscard]] std::optional<std::size_t> learned_port(const std::array<uint8_t, 6>& mac) const;

private:
    std::vector<RxDeliver> ports_{};
    std::map<std::array<uint8_t, 6>, std::size_t> mac_table_{};
};

}  // namespace vzlab::gem
