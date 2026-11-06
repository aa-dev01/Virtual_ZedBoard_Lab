#include "control/client.hpp"
#include <poll.h>

namespace vzlab::control {
Client::Client(const std::filesystem::path& path):socket_(ipc::connect(path)) {
    ipc::Message hello; shared_=ipc::receive_shared(socket_.value,2,hello);
}
bool Client::send(ipc::Message message) { message.generation=generation(); return ipc::send(socket_.value,message); }
std::vector<ipc::Message> Client::receive() {
    std::vector<ipc::Message> messages; ipc::Message message;
    while(ipc::receive(socket_.value,message)) {
        if(message.generation!=generation()) throw ipc::Error("stale acknowledgement generation");
        messages.push_back(message);
    }
    return messages;
}
bool Client::snapshot(ipc::Snapshot& out) { ipc::drain(event()); return ipc::latest(region(),generation(),out); }
ipc::Message Client::command(ipc::Op op,uint64_t value,uint64_t extra,int timeout_ms) {
    ipc::Message request; request.op=op; request.value=value; request.extra=extra;
    return command(request,timeout_ms);
}
ipc::Message Client::command(ipc::Message request,int timeout_ms) {
    if(!request.request_id) request.request_id=next_request_++;
    if(!send(request)) { request.kind=ipc::Kind::completed; request.status=ipc::again; return request; }
    const auto end=ipc::monotonic_ns()+uint64_t(timeout_ms)*1000000;
    for(;;) {
        ipc::Message reply;
        // Read individually: a completed reply remains usable even if the peer
        // closes immediately afterwards (shutdown/restart).
        while(ipc::receive(socket(),reply)) {
            if(reply.generation!=generation()) throw ipc::Error("stale acknowledgement generation");
            if(reply.request_id==request.request_id && (reply.kind==ipc::Kind::completed || reply.kind==ipc::Kind::session_lost)) return reply;
        }
        if(ipc::monotonic_ns()>=end) throw ipc::Error("command outcome pending at timeout; do not replay into a restarted session");
        pollfd p{socket(),POLLIN,0}; poll(&p,1,10);
    }
}
} // namespace vzlab::control
