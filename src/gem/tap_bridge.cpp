#include "gem/tap_bridge.hpp"

#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace vzlab::gem {

UniqueFd::~UniqueFd() {
    reset(-1);
}

UniqueFd& UniqueFd::operator=(UniqueFd&& other) noexcept {
    if (this != &other) {
        reset(other.release());
    }
    return *this;
}

void UniqueFd::reset(int fd) noexcept {
    if (fd_ >= 0 && fd_ != fd) {
        ::close(fd_);
    }
    fd_ = fd;
}

TapBridge::TapBridge()
    : TapBridge(TapConfig{}) {}

TapBridge::TapBridge(TapConfig cfg)
    : device_name_(std::move(cfg.device_name)),
      rx_scratch_(kMaxEthFrame, 0u) {
    if (device_name_.empty() || device_name_ == "tap-vz0") {
        const char* env_dev = std::getenv("VZLAB_TAP_DEV");
        if (env_dev != nullptr && env_dev[0] != '\0') {
            device_name_ = env_dev;
        } else if (device_name_.empty()) {
            device_name_ = "tap-vz0";
        }
    }

    switch (cfg.mode) {
    case TapMode::Disabled:
        break;
    case TapMode::TapOnly: {
        std::string err;
        if (!try_open_tap(device_name_, err)) {
            throw std::runtime_error(err);
        }
        setup_epoll();
        break;
    }
    case TapMode::Socketpair:
        open_socketpair();
        setup_epoll();
        break;
    case TapMode::Auto: {
        std::string ignored;
        if (!try_open_tap(device_name_, ignored)) {
            open_socketpair();
        }
        setup_epoll();
        break;
    }
    }
}

bool TapBridge::try_open_tap(const std::string& requested_name, std::string& error_out) {
    UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_NONBLOCK | O_CLOEXEC));
    if (!fd.valid()) {
        error_out = std::string("open(/dev/net/tun) failed: ") + std::strerror(errno);
        return false;
    }

    struct ifreq ifr{};
    ifr.ifr_flags = IFF_TAP | IFF_NO_PI;
    const std::size_t copy_len =
        std::min(requested_name.size(), static_cast<std::size_t>(IFNAMSIZ - 1));
    std::memcpy(ifr.ifr_name, requested_name.data(), copy_len);
    ifr.ifr_name[copy_len] = '\0';

    if (::ioctl(fd.get(), TUNSETIFF, &ifr) < 0) {
        error_out = std::string("ioctl(TUNSETIFF) failed: ") + std::strerror(errno);
        return false;
    }

    host_fd_ = std::move(fd);
    peer_fd_.reset(-1);
    is_real_tap_ = true;
    is_socketpair_ = false;
    device_name_ = ifr.ifr_name;
    return true;
}

void TapBridge::open_socketpair() {
    std::array<int, 2> fds{-1, -1};
    int rc = ::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds.data());
    if (rc < 0 && (errno == EPROTONOSUPPORT || errno == EOPNOTSUPP)) {
        rc = ::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds.data());
    }
    if (rc < 0) {
        throw std::runtime_error(std::string("socketpair(AF_UNIX) failed: ") + std::strerror(errno));
    }

    host_fd_.reset(fds[0]);
    peer_fd_.reset(fds[1]);
    is_real_tap_ = false;
    is_socketpair_ = true;
}

void TapBridge::setup_epoll() {
    if (!host_fd_.valid()) {
        return;
    }
    UniqueFd ep(::epoll_create1(EPOLL_CLOEXEC));
    if (!ep.valid()) {
        throw std::runtime_error(std::string("epoll_create1 failed: ") + std::strerror(errno));
    }
    struct epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = host_fd_.get();
    if (::epoll_ctl(ep.get(), EPOLL_CTL_ADD, host_fd_.get(), &ev) < 0) {
        throw std::runtime_error(std::string("epoll_ctl(ADD) failed: ") + std::strerror(errno));
    }
    epoll_fd_ = std::move(ep);
}

bool TapBridge::has_rx_ready(int timeout_ms) const {
    if (!epoll_fd_.valid() || !host_fd_.valid()) {
        return false;
    }
    struct epoll_event ev{};
    int n = -1;
    do {
        n = ::epoll_wait(epoll_fd_.get(), &ev, 1, timeout_ms);
    } while (n < 0 && errno == EINTR);
    return n > 0 && (ev.events & EPOLLIN) != 0u;
}

bool TapBridge::send_frame(const std::vector<uint8_t>& frame) {
    if (!host_fd_.valid() || frame.size() < kMinEthFrame || frame.size() > kMaxEthFrame) {
        return false;
    }
    ssize_t written = -1;
    do {
        if (is_socketpair_) {
            written = ::send(host_fd_.get(), frame.data(), frame.size(), MSG_NOSIGNAL);
        } else {
            written = ::write(host_fd_.get(), frame.data(), frame.size());
        }
    } while (written < 0 && errno == EINTR);

    if (written < 0) {
        ++tx_drops_;
        return false;
    }
    if (static_cast<std::size_t>(written) != frame.size()) {
        ++tx_drops_;
        return false;
    }
    ++tx_frames_;
    return true;
}

bool TapBridge::try_recv_frame(std::vector<uint8_t>& out_frame) {
    if (!host_fd_.valid()) {
        return false;
    }
    if (rx_scratch_.size() < kMaxEthFrame) {
        rx_scratch_.resize(kMaxEthFrame);
    }
    ssize_t n = -1;
    do {
        n = ::read(host_fd_.get(), rx_scratch_.data(), rx_scratch_.size());
    } while (n < 0 && errno == EINTR);

    if (n <= 0) {
        return false;
    }
    const auto bytes = static_cast<std::size_t>(n);
    if (bytes < kMinEthFrame) {
        return false;
    }
    out_frame.assign(rx_scratch_.begin(), rx_scratch_.begin() + static_cast<std::ptrdiff_t>(bytes));
    ++rx_frames_;
    return true;
}

std::size_t TapBridge::drain_rx(
    std::size_t max_frames,
    const std::function<bool(std::vector<uint8_t>)>& on_frame) {
    std::size_t drained = 0u;
    std::vector<uint8_t> frame;
    while (drained < max_frames && try_recv_frame(frame)) {
        if (on_frame && !on_frame(std::move(frame))) {
            break;
        }
        ++drained;
    }
    return drained;
}

std::size_t LoopbackSwitch::add_port(RxDeliver rx_deliver) {
    const std::size_t id = ports_.size();
    ports_.push_back(std::move(rx_deliver));
    return id;
}

void LoopbackSwitch::forward(std::size_t src_port, const std::vector<uint8_t>& frame) {
    if (src_port >= ports_.size() ||
        frame.size() < TapBridge::kMinEthFrame ||
        frame.size() > TapBridge::kMaxEthFrame) {
        return;
    }

    const std::array<uint8_t, 6> dst_mac{
        frame[0], frame[1], frame[2], frame[3], frame[4], frame[5]};
    const std::array<uint8_t, 6> src_mac{
        frame[6], frame[7], frame[8], frame[9], frame[10], frame[11]};
    mac_table_[src_mac] = src_port;

    const bool is_multicast_or_bcast = (dst_mac[0] & 0x01u) != 0u;
    if (!is_multicast_or_bcast) {
        const auto it = mac_table_.find(dst_mac);
        if (it != mac_table_.end()) {
            const std::size_t dst_port = it->second;
            if (dst_port != src_port && dst_port < ports_.size() && ports_[dst_port]) {
                (void)ports_[dst_port](frame);
            }
            return;
        }
    }

    for (std::size_t p = 0u; p < ports_.size(); ++p) {
        if (p != src_port && ports_[p]) {
            (void)ports_[p](frame);
        }
    }
}

std::optional<std::size_t> LoopbackSwitch::learned_port(const std::array<uint8_t, 6>& mac) const {
    const auto it = mac_table_.find(mac);
    if (it == mac_table_.end()) {
        return std::nullopt;
    }
    return it->second;
}

}  // namespace vzlab::gem
