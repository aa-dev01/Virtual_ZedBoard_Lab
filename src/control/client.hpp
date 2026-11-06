#pragma once
#include "ipc/transport.hpp"
#include "control/arm_pair.hpp"
#include <optional>

namespace vzlab::control {
class Client {
public:
    explicit Client(const std::filesystem::path& path);
    uint64_t generation() const { return shared_.region().header.generation; }
    int socket() const { return socket_.value; }
    int event() const { return shared_.notify.value; }
    ipc::Region& region() { return shared_.region(); }
    bool send(ipc::Message message);
    std::vector<ipc::Message> receive();
    bool snapshot(ipc::Snapshot&);
    ipc::Message command(ipc::Op,uint64_t value=0,uint64_t extra=0,int timeout_ms=3000);
    ipc::Message command(ipc::Message request,int timeout_ms=3000);
private:
    ipc::Fd socket_;
    ipc::Shared shared_;
    uint64_t next_request_{1};
};
int supervise(const std::filesystem::path& socket,const std::filesystem::path& worker,const std::filesystem::path& model,const ArmConfig& arm={});
} // namespace vzlab::control
