#include "ipc/transport.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <linux/memfd.h>
#ifndef F_SEAL_FUTURE_WRITE
#define F_SEAL_FUTURE_WRITE 0x0010U
#endif
#include <cstdio>
#include <new>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace vzlab::ipc {
namespace {
[[noreturn]] void failed(const char* operation) { throw Error(std::string(operation)+": "+std::strerror(errno)); }
sockaddr_un address(const std::filesystem::path& path) {
    sockaddr_un addr{}; addr.sun_family=AF_UNIX;
    if(path.string().size()>=sizeof(addr.sun_path)) throw Error("AF_UNIX path too long");
    std::memcpy(addr.sun_path,path.c_str(),path.string().size()+1); return addr;
}
bool analyzer_status_newer(const AnalyzerStatus& a, const AnalyzerStatus& b) noexcept {
    return a.status_seq > b.status_seq ||
           (a.status_seq == b.status_seq &&
            (a.config_epoch + a.written_events > b.config_epoch + b.written_events));
}
}
Fd::~Fd() { if(value>=0) ::close(value); }
Fd& Fd::operator=(Fd&& other) noexcept { if(this!=&other) { if(value>=0) ::close(value); value=std::exchange(other.value,-1); } return *this; }
Mapping::Mapping(int fd) {
    struct stat st{};
    if(fstat(fd,&st)<0) failed("fstat memfd");
    if(st.st_size!=sizeof(Region)) throw Error("IPC region size mismatch");
    const int seals=fcntl(fd,F_GET_SEALS);
    if(seals<0 || (seals&(F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL))!=(F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL)) throw Error("IPC memfd size is not sealed");
    auto* p=mmap(nullptr,sizeof(Region),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(p==MAP_FAILED) failed("mmap");
    data_=static_cast<Region*>(p);
}
Mapping::~Mapping() { if(data_) munmap(data_,sizeof(Region)); }
Mapping::Mapping(Mapping&& other) noexcept:data_(std::exchange(other.data_,nullptr)){}
Mapping& Mapping::operator=(Mapping&& other) noexcept { if(this!=&other) { if(data_) munmap(data_,sizeof(Region)); data_=std::exchange(other.data_,nullptr); } return *this; }
void validate(const Region& r,uint64_t gen,uint32_t role) {
#if !defined(__linux__) || !defined(__x86_64__)
    throw Error("IPC platform requires qualified Linux x86-64 atomics");
#endif
    const auto& h=r.header;
    if(h.magic_value!=magic || h.layout_version!=version || h.header_bytes!=sizeof(Header) ||
       h.region_bytes!=sizeof(Region) || !gen || h.generation!=gen || h.commands_offset!=offsetof(Region,commands) ||
       h.acks_offset!=offsetof(Region,acks) || h.slots_offset!=offsetof(Region,slots) ||
       h.analyzer_offset!=offsetof(Region,analyzer) ||
       h.slot_bytes!=sizeof(Slot) ||
       h.slot_count!=snapshot_slots || h.capacity!=queue_size || h.role!=role) throw Error("invalid IPC layout or stale generation");
}
Shared create_shared(uint64_t gen,uint32_t role) {
    Shared s; s.memory=Fd(memfd_create("vzlab-ipc-v3",MFD_CLOEXEC|MFD_ALLOW_SEALING));
    if(!s.memory || ftruncate(s.memory.value,sizeof(Region))<0) failed("create memfd");
    if(fcntl(s.memory.value,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL)<0) failed("seal memfd");
    s.mapping=Mapping(s.memory.value); auto& r=*new(&s.region()) Region{};
    r.header.region_bytes=sizeof(Region); r.header.generation=gen; r.header.role=role;
    r.header.commands_offset=offsetof(Region,commands); r.header.acks_offset=offsetof(Region,acks);
    r.header.slots_offset=offsetof(Region,slots); r.header.analyzer_offset=offsetof(Region,analyzer);
    r.header.slot_bytes=sizeof(Slot); store(r.alive,1);
    s.notify=Fd(eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC)); s.response=Fd(eventfd(0,EFD_NONBLOCK|EFD_CLOEXEC));
    if(!s.notify || !s.response) failed("eventfd");
    validate(r,gen,role); return s;
}
bool publish(Region& r,Snapshot value) {
    for(auto& slot:r.slots) {
        bool owned=claim(slot.ownership,free_slot,writing);
        if(!owned && claim(slot.ownership,ready,writing)) {
            store(r.dropped,load(r.dropped)+1); owned=true;
        }
        if(owned) {
            value.dropped=load(r.dropped);
            slot.value=value; store(slot.ownership,ready); return true;
        }
    }
    store(r.dropped,load(r.dropped)+1); return false;
}
bool latest(Region& r,uint64_t gen,Snapshot& out) {
    validate(r,gen,r.header.role); bool found=false;
    for(auto& slot:r.slots) if(claim(slot.ownership,ready,reading)) {
        const auto value=slot.value; store(slot.ownership,free_slot);
        if(value.generation!=gen) throw Error("stale snapshot generation");
        if(value.mode>3 || (!value.mode && value.qemu_pid) || value.qemu_pid>INT32_MAX || value.state<State::paused || value.state>State::exited || value.sda_o>1 || value.sda_oe>1) throw Error("malformed snapshot state");
        const auto& u=value.uart;
        if(u.state>2 || u.reserved || u.endpoint[sizeof(u.endpoint)-1] || u.input_pending>4096 || u.output_pending>4096 ||
            (u.state && (!value.mode || u.generation!=gen)) || (u.state==1 && !u.endpoint[0]) || (u.state!=1 && u.endpoint[0]))throw Error("malformed UART snapshot");
        constexpr unsigned widths[]{1,1,8,1,1,1,1,8,8,8,1,1,1,8,1,1,8,5,8,7,7};
        constexpr unsigned arm_widths[]{1,1,0,0,0,0,0,32,0,0,0,0,1,32,0,0,8,5,8,0,0};
        constexpr unsigned dma_widths[]{1,1,0,0,0,0,0,32,0,0,0,0,1,32,0,0,8,5,8,32,32};
        const bool i2c=value.mode && value.signals[8].width==32;
        if(value.boundary && value.mode && (value.signals[9].width!=(i2c?32:0) || value.signals[10].width!=(i2c?1:0) || value.signals[11].width!=(i2c?1:0)))throw Error("malformed I2C role group");
        const bool spi=value.mode && value.signals[14].width==32;
        if(value.boundary && value.mode && value.signals[15].width!=(spi?32:0))throw Error("malformed SPI role pair");
        for(size_t n=0;n<signal_count;++n) {
            const auto& v=value.signals[n];
            if(v.reserved || (value.boundary && v.width!=((i2c && (n==8 || n==9))?32:(i2c && (n==10 || n==11))?1:(spi && (n==14 || n==15))?32:(value.mode>=2?dma_widths[n]:value.mode?arm_widths[n]:widths[n]))) || v.width>64) throw Error("malformed snapshot signal width");
            const auto mask=v.width==64?UINT64_MAX:v.width?(uint64_t{1}<<v.width)-1:0;
            if(((v.bits|v.x|v.z)&~mask) || (v.bits&v.x) || (v.bits&v.z) || (v.x&v.z)) throw Error("malformed four-state snapshot value");
        }
        if(!found || value.serial>out.serial) { out=value; found=true; }
    }
    return found;
}
bool send(int fd,const Message& message,const std::vector<int>& descriptors) {
    if(descriptors.size()>3) throw Error("too many IPC descriptors");
    iovec data{const_cast<Message*>(&message),sizeof(message)};
    alignas(cmsghdr) char control[CMSG_SPACE(3*sizeof(int))]{};
    msghdr packet{}; packet.msg_iov=&data; packet.msg_iovlen=1;
    if(!descriptors.empty()) {
        packet.msg_control=control; packet.msg_controllen=CMSG_SPACE(descriptors.size()*sizeof(int));
        auto* c=CMSG_FIRSTHDR(&packet); c->cmsg_level=SOL_SOCKET; c->cmsg_type=SCM_RIGHTS;
        c->cmsg_len=CMSG_LEN(descriptors.size()*sizeof(int)); std::memcpy(CMSG_DATA(c),descriptors.data(),descriptors.size()*sizeof(int));
    }
    const auto n=sendmsg(fd,&packet,MSG_DONTWAIT|MSG_NOSIGNAL);
    if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return false;
    if(n<0 && (errno==EPIPE || errno==ECONNRESET || errno==ENOTCONN))
        throw PeerDisconnected(std::string("sendmsg: ")+std::strerror(errno));
    if(n!=sizeof(message)) failed("sendmsg");
    return true;
}
bool receive(int fd,Message& message,std::vector<Fd>* descriptors) {
    iovec data{&message,sizeof(message)};
    alignas(cmsghdr) char control[CMSG_SPACE(8*sizeof(int))]{};
    msghdr packet{}; packet.msg_iov=&data; packet.msg_iovlen=1; packet.msg_control=control; packet.msg_controllen=sizeof(control);
    const auto n=recvmsg(fd,&packet,MSG_DONTWAIT|MSG_CMSG_CLOEXEC);
    if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return false;
    if(n<0) failed("recvmsg");
    std::vector<Fd> received;
    for(auto* c=CMSG_FIRSTHDR(&packet);c;c=CMSG_NXTHDR(&packet,c)) if(c->cmsg_level==SOL_SOCKET && c->cmsg_type==SCM_RIGHTS) {
        const size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
        auto* fds=reinterpret_cast<int*>(CMSG_DATA(c)); for(size_t i=0;i<count;++i) received.emplace_back(fds[i]);
    }
    if(!n) throw Error("peer disconnected: outstanding commands have session-loss outcome");
    if(n!=sizeof(message) || (packet.msg_flags&(MSG_TRUNC|MSG_CTRUNC)) || message.magic_value!=magic || message.layout_version!=version || (!descriptors && !received.empty())) throw Error("malformed IPC packet");
    if(descriptors) *descriptors=std::move(received);
    return true;
}
Shared receive_shared(int socket,uint32_t role,Message& hello) {
    if(!wait(socket,2000)) throw Error("IPC setup timeout");
    std::vector<Fd> descriptors; if(!receive(socket,hello,&descriptors)) throw Error("missing IPC hello");
    if(hello.kind!=Kind::hello || descriptors.size()!=(role==1?3u:2u)) throw Error("invalid IPC setup descriptors");
    Shared s; s.memory=std::move(descriptors[0]); s.notify=std::move(descriptors[1]);
    if(role==1) s.response=std::move(descriptors[2]);
    s.mapping=Mapping(s.memory.value); validate(s.region(),hello.generation,role);
    // eventfds are nonseekable anon-inode descriptors; validate their kernel type.
    for(int fd:{s.notify.value,s.response.value}) if(fd>=0) {
        char path[64]{},target[128]{}; std::snprintf(path,sizeof(path),"/proc/self/fd/%d",fd);
        const auto n=readlink(path,target,sizeof(target)-1);
        if(n<0 || std::string(target,static_cast<size_t>(n))!="anon_inode:[eventfd]" || !(fcntl(fd,F_GETFL)&O_NONBLOCK)) throw Error("IPC notification is not nonblocking eventfd");
    }
    return s;
}
void notify(int fd) { uint64_t one=1; if(::write(fd,&one,8)<0 && errno!=EAGAIN) failed("notify eventfd"); }
void drain(int fd) { uint64_t count; while(::read(fd,&count,8)==8) {} if(errno!=EAGAIN) failed("drain eventfd"); }
bool wait(int fd,int timeout) { pollfd p{fd,POLLIN,0}; int r; do { r=poll(&p,1,timeout); } while(r<0 && errno==EINTR); if(r<0) failed("poll"); return r>0; }
void nonblocking(int fd) { if(fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK)<0) failed("nonblocking socket"); }
Fd connect(const std::filesystem::path& path) {
    Fd fd(socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0));
    if(!fd) failed("socket supervisor");
    const auto addr=address(path);
    const auto deadline=monotonic_ns()+1'000'000'000ULL;
    if(::connect(fd.value,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))==0) return fd;
    // Linux AF_UNIX reports a full listen queue as EAGAIN (no pending connection).
    if(errno!=EINPROGRESS) failed("connect supervisor");
    pollfd p{fd.value,POLLOUT,0};
    for(;;) {
        const auto now=monotonic_ns();
        if(now>=deadline) throw Error("connect supervisor: timed out");
        const int rc=poll(&p,1,static_cast<int>((deadline-now+999999)/1000000));
        if(rc<0 && errno==EINTR) continue;
        if(rc<0) failed("poll supervisor");
        if(!rc) throw Error("connect supervisor: timed out");
        int error=0;
        socklen_t size=sizeof(error);
        if(getsockopt(fd.value,SOL_SOCKET,SO_ERROR,&error,&size)<0) failed("supervisor SO_ERROR");
        if(error) { errno=error; failed("connect supervisor"); }
        return fd;
    }
}
Fd listen(const std::filesystem::path& path) {
    Fd fd(socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC|SOCK_NONBLOCK,0)); const auto addr=address(path);
    if(!fd || bind(fd.value,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))<0) failed("bind supervisor (existing path is never removed)");
    if(chmod(path.c_str(),0600)<0 || ::listen(fd.value,8)<0) failed("listen supervisor");
    return fd;
}
uint64_t generation() { uint64_t gen=0; while(!gen) if(getrandom(&gen,sizeof(gen),0)!=sizeof(gen)) failed("getrandom generation"); return gen; }
uint64_t monotonic_ns() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void publish_analyzer_status(Region& r, const AnalyzerStatus& status) {
    for(unsigned attempt = 0; attempt < 8; ++attempt) {
        // Pass 1: prefer free slots so unread ready slots stay intact.
        for(auto& slot : r.analyzer.status_slots) {
            if(claim(slot.ownership, free_slot, writing)) {
                slot.value = status;
                store(slot.ownership, ready);
                return;
            }
        }
        // Pass 2: evict the strictly oldest ready slot only when >= 2 slots
        // are ready, preserving the sole newest ready slot for the consumer.
        size_t ready_count = 0;
        size_t oldest_idx = 0;
        AnalyzerStatus oldest_val{};
        for(size_t i = 0; i < r.analyzer.status_slots.size(); ++i) {
            auto& slot = r.analyzer.status_slots[i];
            const auto st = load(slot.ownership);
            if(st == free_slot && claim(slot.ownership, free_slot, writing)) {
                slot.value = status;
                store(slot.ownership, ready);
                return;
            }
            if(st == ready) {
                const AnalyzerStatus v = slot.value;
                if(ready_count == 0 || analyzer_status_newer(oldest_val, v)) {
                    oldest_idx = i;
                    oldest_val = v;
                }
                ++ready_count;
            }
        }
        if(ready_count >= 2 &&
           claim(r.analyzer.status_slots[oldest_idx].ownership, ready, writing)) {
            r.analyzer.status_slots[oldest_idx].value = status;
            store(r.analyzer.status_slots[oldest_idx].ownership, ready);
            return;
        }
    }
    // Defensive fallback if an artificial caller pinned >= 2 slots: only use a
    // free slot, never evicting a sole ready slot.
    for(auto& slot : r.analyzer.status_slots) {
        if(claim(slot.ownership, free_slot, writing)) {
            slot.value = status;
            store(slot.ownership, ready);
            return;
        }
    }
}

bool latest_analyzer_status(Region& r, uint64_t gen, AnalyzerStatus& out) {
    static_assert(snapshot_slots <= 32, "writing_mask requires snapshot_slots <= 32");
    validate(r, gen, r.header.role);
    bool found = false;
    uint32_t prev_writing_mask = 0;
    for(unsigned pass = 0; pass < 8; ++pass) {
        uint32_t writing_mask = 0;
        bool claimed_any = false;
        for(size_t i = 0; i < r.analyzer.status_slots.size(); ++i) {
            auto& slot = r.analyzer.status_slots[i];
            const auto state = load(slot.ownership);
            if(state == writing) {
                writing_mask |= (uint32_t{1} << i);
                continue;
            }
            if(state == ready) {
                if(claim(slot.ownership, ready, reading)) {
                    const auto value = slot.value;
                    store(slot.ownership, free_slot);
                    claimed_any = true;
                    if(!found || analyzer_status_newer(value, out)) {
                        out = value;
                        found = true;
                    }
                } else {
                    // Single consumer: only the producer can transition
                    // ready -> writing, so record this slot as writing to
                    // trigger a re-scan of earlier slots holding newer status.
                    writing_mask |= (uint32_t{1} << i);
                }
            }
        }
        if(writing_mask == 0) break;
        const bool single_slot_writing = (writing_mask & (writing_mask - 1u)) == 0u;
        if(pass > 0 && !claimed_any && single_slot_writing && writing_mask == prev_writing_mask) break;
        prev_writing_mask = writing_mask;
    }
    return found;
}

namespace {

// Event-slot payload protocol (a seqlock over the untouched v12 EventSlot layout): the writer
// publishes an odd write_seq, writes every payload word with relaxed atomic stores, then
// publishes the even completed seq with release. Readers copy the same words with relaxed
// atomic loads framed by an acquire load of write_seq before and an acquire fence + re-load
// after. Every concurrent access is therefore atomic (no C++ data race), and a reader that
// overlapped a writer lap rejects the copy because the two sequence loads disagree.
template <typename T>
void relaxed_store(T& field, T v) noexcept {
    std::atomic_ref<T>(field).store(v, std::memory_order_relaxed);
}
template <typename T>
T relaxed_load(const T& field) noexcept {
    return std::atomic_ref<T>(const_cast<T&>(field)).load(std::memory_order_relaxed);
}

// Copies slot (ordinal `ord`) into `copy`; false if the slot is not (or no longer) the
// completed event for `ord`. `seq_seen` reports the stable sequence observed (0 if unstable).
bool read_event_slot(const EventSlot& slot, uint64_t ord, EventSlot& copy, uint64_t* seq_seen = nullptr) noexcept {
    std::atomic_ref<uint64_t> seq(const_cast<uint64_t&>(slot.write_seq));
    const uint64_t seq1 = seq.load(std::memory_order_acquire);
    copy.write_seq = seq1;
    copy.time_ps = relaxed_load(slot.time_ps);
    copy.local_delta = relaxed_load(slot.local_delta);
    copy.sequence = relaxed_load(slot.sequence);
    copy.net_id = relaxed_load(slot.net_id);
    copy.flags = relaxed_load(slot.flags);
    copy.value.bits = relaxed_load(slot.value.bits);
    copy.value.x = relaxed_load(slot.value.x);
    copy.value.z = relaxed_load(slot.value.z);
    copy.value.width = relaxed_load(slot.value.width);
    copy.value.reserved = relaxed_load(slot.value.reserved);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t seq2 = seq.load(std::memory_order_relaxed);
    if(seq_seen != nullptr) *seq_seen = (seq1 == seq2) ? seq1 : 0u;
    return seq1 == seq2 && seq1 == 2 * (ord + 1);
}

bool same_event(const AnalyzerReadCursor& c, const EventSlot& e) noexcept {
    return c.last_time_ps == e.time_ps && c.last_sequence == e.sequence && c.last_net_id == e.net_id;
}

void remember_last(AnalyzerReadCursor& c, const EventSlot& e) noexcept {
    c.has_last = true;
    c.last_time_ps = e.time_ps;
    c.last_sequence = e.sequence;
    c.last_net_id = e.net_id;
}

} // namespace

void append_analyzer_event(Region& r, const EventSlot& slot) {
    const uint64_t ord = load(r.analyzer.write_cursor);
    auto& target = r.analyzer.events[ord % analyzer_capacity];
    std::atomic_ref<uint64_t> seq(target.write_seq);
    seq.store(2 * ord + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release); // odd seq is visible before the payload
    relaxed_store(target.time_ps, slot.time_ps);
    relaxed_store(target.local_delta, slot.local_delta);
    relaxed_store(target.sequence, slot.sequence);
    relaxed_store(target.net_id, slot.net_id);
    relaxed_store(target.flags, slot.flags);
    relaxed_store(target.value.bits, slot.value.bits);
    relaxed_store(target.value.x, slot.value.x);
    relaxed_store(target.value.z, slot.value.z);
    relaxed_store(target.value.width, slot.value.width);
    relaxed_store(target.value.reserved, slot.value.reserved);
    seq.store(2 * (ord + 1), std::memory_order_release);
    store(r.analyzer.write_cursor, ord + 1);
}

size_t read_analyzer_events(Region& r, std::vector<EventSlot>& out, size_t max_count) {
    out.clear();
    const uint64_t cursor = load(r.analyzer.write_cursor);
    const uint64_t ring_start = cursor > analyzer_capacity ? (cursor - analyzer_capacity) : 0;
    uint64_t start = ring_start;
    if(cursor - start > max_count) start = cursor - max_count;
    out.reserve(cursor - start);
    for(uint64_t ord = start; ord < cursor; ++ord) {
        EventSlot copy;
        if(read_event_slot(r.analyzer.events[ord % analyzer_capacity], ord, copy)) {
            out.push_back(copy);
        }
    }
    return out.size();
}

size_t read_analyzer_events_since(Region& r, AnalyzerReadCursor& cur, std::vector<EventSlot>& out, size_t keep_max) {
    const uint64_t cursor = load(r.analyzer.write_cursor);
    bool restarted = cursor < cur.next_ord; // the ring restarted (Clear / new worker generation)
    if(!restarted && cur.next_ord > 0u && cur.has_last) {
        // Continuity probe: the slot of the last event already consumed must still hold it.
        // After a Clear / worker restart refills the ring past our cursor, the same ordinal holds
        // a different event (or a reset slot), which the ordinal counter alone cannot reveal.
        const uint64_t last_ord = cur.next_ord - 1u;
        const uint64_t ring_start_now = cursor > analyzer_capacity ? (cursor - analyzer_capacity) : 0;
        if(last_ord >= ring_start_now) {
            EventSlot probe;
            uint64_t seq_seen = 0u;
            const bool ok = read_event_slot(r.analyzer.events[last_ord % analyzer_capacity], last_ord, probe, &seq_seen);
            if(ok) {
                restarted = !same_event(cur, probe);
            } else if(seq_seen != 0u && seq_seen < 2 * (last_ord + 1)) {
                restarted = true; // reset (0) or older-ordinal slot: not the history we consumed
            }
            // seq_seen > expected / unstable: the writer is lapping that slot -> already consumed.
        }
    }
    if(restarted) {
        out.clear();
        cur.reset();
    }
    const uint64_t ring_start = cursor > analyzer_capacity ? (cursor - analyzer_capacity) : 0;
    if(cur.next_ord < ring_start) {
        // Overwritten while unread: ordinals [next_ord, ring_start) are gone, so everything we
        // retained now has a hole after it. Drop the stale prefix instead of stitching across it.
        out.clear();
        cur.next_ord = ring_start;
    }
    size_t appended = 0;
    bool lost = false;
    for(uint64_t ord = cur.next_ord; ord < cursor; ++ord) {
        EventSlot copy;
        if(read_event_slot(r.analyzer.events[ord % analyzer_capacity], ord, copy)) {
            out.push_back(copy);
            ++appended;
        } else {
            lost = true;
            // The cursor is published after the slot completes, so a mismatch means the writer
            // already lapped this ordinal: it (and everything before it) is no longer retained.
            out.clear();
            appended = 0u;
        }
    }
    cur.next_ord = cursor;
    if(appended > 0u) {
        remember_last(cur, out.back());
    } else if(lost) {
        cur.has_last = false; // nothing verifiable survived; the next call re-syncs via the gap path
    }
    const size_t cap = keep_max == 0 ? analyzer_capacity : keep_max;
    if(out.size() > cap) out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(out.size() - cap));
    return appended;
}

void skip_analyzer_history(Region& r, AnalyzerReadCursor& cur, std::vector<EventSlot>& out) {
    out.clear();
    cur.reset();
    const uint64_t cursor = load(r.analyzer.write_cursor);
    cur.next_ord = cursor;
    if(cursor > 0u) {
        EventSlot probe;
        if(read_event_slot(r.analyzer.events[(cursor - 1u) % analyzer_capacity], cursor - 1u, probe)) {
            remember_last(cur, probe);
        }
    }
}

void VisualMapping::reset() noexcept {
    if (region != nullptr && bytes > 0u) {
        ::munmap(region, bytes);
    }
    region = nullptr;
    bytes = 0u;
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool create_board_visual_shared(uint32_t gen, uint32_t role, VisualMapping& out, std::string& error) {
    out.reset();
    error.clear();
    if (gen == 0u) {
        error = "board visual generation must be non-zero";
        return false;
    }
    if (role != kBoardVisualRoleWorker && role != kBoardVisualRoleClient) {
        error = "invalid board visual role";
        return false;
    }
    Fd mem(memfd_create("vzlab_board_visual", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (!mem) {
        error = std::string("memfd_create board visual failed: ") + std::strerror(errno);
        return false;
    }
    if (ftruncate(mem.value, static_cast<off_t>(sizeof(BoardVisualRegion))) < 0) {
        error = std::string("ftruncate board visual failed: ") + std::strerror(errno);
        return false;
    }
    if (fcntl(mem.value, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) < 0) {
        error = std::string("seal board visual memfd failed: ") + std::strerror(errno);
        return false;
    }
    void* mapped = mmap(nullptr, sizeof(BoardVisualRegion), PROT_READ | PROT_WRITE, MAP_SHARED, mem.value, 0);
    if (mapped == MAP_FAILED) {
        error = std::string("mmap board visual failed: ") + std::strerror(errno);
        return false;
    }
    BoardVisualRegion* reg = init_board_visual_region(mapped, gen, role);
    if (reg == nullptr || !validate_board_visual_header(reg->header, gen, role)) {
        ::munmap(mapped, sizeof(BoardVisualRegion));
        error = "initialized board visual header failed validation";
        return false;
    }
    out.fd = std::exchange(mem.value, -1);
    out.region = reg;
    out.bytes = sizeof(BoardVisualRegion);
    return true;
}

bool map_board_visual_fd(int fd, uint32_t expected_generation, uint32_t expected_role, VisualMapping& out, std::string& error) {
    out.reset();
    error.clear();
    if (fd < 0) {
        error = "invalid board visual file descriptor";
        return false;
    }
    if (expected_generation == 0u) {
        error = "expected board visual generation must be non-zero";
        return false;
    }
    if (expected_role != kBoardVisualRoleWorker && expected_role != kBoardVisualRoleClient) {
        error = "invalid expected board visual role";
        return false;
    }
    const int seals = fcntl(fd, F_GET_SEALS);
    constexpr int kRequiredSeals = F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    if (seals < 0 || (seals & kRequiredSeals) != kRequiredSeals) {
        error = "board visual memfd lacks required size seals";
        return false;
    }
    struct stat st{};
    if (fstat(fd, &st) < 0) {
        error = std::string("fstat board visual fd failed: ") + std::strerror(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        error = "board visual fd is not a regular memfd";
        return false;
    }
    if (st.st_size != static_cast<off_t>(sizeof(BoardVisualRegion))) {
        error = "board visual region size mismatch";
        return false;
    }
    void* mapped = mmap(nullptr, sizeof(BoardVisualRegion), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        error = std::string("mmap board visual fd failed: ") + std::strerror(errno);
        return false;
    }
    auto* reg = static_cast<BoardVisualRegion*>(mapped);
    if (!validate_board_visual_header(reg->header, expected_generation, expected_role)) {
        ::munmap(mapped, sizeof(BoardVisualRegion));
        error = "board visual header validation failed";
        return false;
    }
    const int dup_fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (dup_fd < 0) {
        ::munmap(mapped, sizeof(BoardVisualRegion));
        error = std::string("dup board visual fd failed: ") + std::strerror(errno);
        return false;
    }
    out.fd = dup_fd;
    out.region = reg;
    out.bytes = sizeof(BoardVisualRegion);
    return true;
}

bool send_board_visual_attach_reply(int sock_fd, const BoardVisualAttachReply& reply, int visual_fd, std::string& error) {
    error.clear();
    if (sock_fd < 0) {
        error = "invalid socket descriptor for visual attach reply";
        return false;
    }
    iovec data{const_cast<BoardVisualAttachReply*>(&reply), sizeof(reply)};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    msghdr packet{};
    packet.msg_iov = &data;
    packet.msg_iovlen = 1;
    if (visual_fd >= 0 && reply.status == 0u) {
        packet.msg_control = control;
        packet.msg_controllen = CMSG_SPACE(sizeof(int));
        auto* c = CMSG_FIRSTHDR(&packet);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(c), &visual_fd, sizeof(int));
    }
    ssize_t n = -1;
    do {
        n = sendmsg(sock_fd, &packet, MSG_DONTWAIT | MSG_NOSIGNAL);
    } while (n < 0 && errno == EINTR);
    if (n != static_cast<ssize_t>(sizeof(reply))) {
        error = std::string("sendmsg board visual attach reply failed: ") + std::strerror(n < 0 ? errno : EIO);
        return false;
    }
    return true;
}

BoardVisualAttachOutcome request_board_visual_shared_ex(
    int sock_fd,
    uint32_t gen,
    VisualMapping& out,
    int timeout_ms,
    std::string& error,
    uint32_t* out_server_caps) {
    out.reset();
    error.clear();
    if (out_server_caps != nullptr) {
        *out_server_caps = 0u;
    }
    if (sock_fd < 0) {
        error = "invalid socket descriptor for visual attach request";
        return BoardVisualAttachOutcome::TransportError;
    }
    if (gen == 0u) {
        error = "visual attach request generation must be non-zero";
        return BoardVisualAttachOutcome::TransportError;
    }
    if (timeout_ms < 0) {
        timeout_ms = 0;
    }

    const uint64_t deadline_ns = monotonic_ns() + static_cast<uint64_t>(timeout_ms) * 1000000ULL;
    auto remaining_ms = [deadline_ns]() -> int {
        const uint64_t now = monotonic_ns();
        if (now >= deadline_ns) {
            return 0;
        }
        const uint64_t diff_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        return diff_ms > static_cast<uint64_t>(INT32_MAX) ? INT32_MAX : static_cast<int>(diff_ms);
    };

    BoardVisualAttachRequest req{};
    req.magic_value = kBoardVisualAttachMagic;
    req.visual_version = kBoardVisualVersion;
    req.generation = gen;

    iovec send_iov{&req, sizeof(req)};
    msghdr send_pkt{};
    send_pkt.msg_iov = &send_iov;
    send_pkt.msg_iovlen = 1;
    for (;;) {
        const ssize_t sent = sendmsg(sock_fd, &send_pkt, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (sent == static_cast<ssize_t>(sizeof(req))) {
            break;
        }
        if (sent < 0 && errno == EINTR) {
            if (remaining_ms() <= 0) {
                error = "timed out sending board visual attach request";
                return BoardVisualAttachOutcome::TimedOut;
            }
            continue;
        }
        if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            pollfd p{sock_fd, POLLOUT, 0};
            int pr = 0;
            do {
                const int rem = remaining_ms();
                if (rem <= 0) {
                    error = "timed out sending board visual attach request";
                    return BoardVisualAttachOutcome::TimedOut;
                }
                pr = poll(&p, 1, rem);
            } while (pr < 0 && errno == EINTR);
            if (pr == 0) {
                error = "timed out waiting for socket writability";
                return BoardVisualAttachOutcome::TimedOut;
            }
            if (pr < 0) {
                error = std::string("poll POLLOUT failed: ") + std::strerror(errno);
                return BoardVisualAttachOutcome::TransportError;
            }
            continue;
        }
        const int err_no = sent < 0 ? errno : EIO;
        error = std::string("sendmsg board visual attach request failed: ") + std::strerror(err_no);
        if (sent < 0 && (err_no == EPIPE || err_no == ECONNRESET)) {
            return BoardVisualAttachOutcome::PeerDisconnected;
        }
        return BoardVisualAttachOutcome::TransportError;
    }

    for (;;) {
        pollfd p{sock_fd, POLLIN, 0};
        int pr = 0;
        do {
            const int rem = remaining_ms();
            if (rem <= 0) {
                error = "timed out waiting for board visual attach reply";
                return BoardVisualAttachOutcome::TimedOut;
            }
            pr = poll(&p, 1, rem);
        } while (pr < 0 && errno == EINTR);
        if (pr == 0) {
            error = "timed out waiting for board visual attach reply";
            return BoardVisualAttachOutcome::TimedOut;
        }
        if (pr < 0) {
            error = std::string("poll POLLIN board visual attach reply failed: ") + std::strerror(errno);
            return BoardVisualAttachOutcome::TransportError;
        }

        BoardVisualAttachReply reply{};
        iovec recv_iov{&reply, sizeof(reply)};
        alignas(cmsghdr) char control[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr recv_pkt{};
        recv_pkt.msg_iov = &recv_iov;
        recv_pkt.msg_iovlen = 1;
        recv_pkt.msg_control = control;
        recv_pkt.msg_controllen = sizeof(control);

        ssize_t n = -1;
        for (;;) {
            n = recvmsg(sock_fd, &recv_pkt, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
            if (n < 0 && errno == EINTR) {
                if (remaining_ms() <= 0) {
                    error = "timed out waiting for board visual attach reply";
                    return BoardVisualAttachOutcome::TimedOut;
                }
                continue;
            }
            break;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (remaining_ms() <= 0) {
                error = "timed out waiting for board visual attach reply";
                return BoardVisualAttachOutcome::TimedOut;
            }
            continue;
        }

        std::vector<Fd> received_fds;
        if (n >= 0) {
            for (auto* c = CMSG_FIRSTHDR(&recv_pkt); c != nullptr; c = CMSG_NXTHDR(&recv_pkt, c)) {
                if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                    const std::size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                    const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                    for (std::size_t i = 0u; i < count; ++i) {
                        int rfd = -1;
                        std::memcpy(&rfd, raw + i * sizeof(int), sizeof(int));
                        if (rfd >= 0) {
                            received_fds.emplace_back(rfd);
                        }
                    }
                }
            }
        }

        if (n < 0) {
            const int err_no = errno;
            error = std::string("recvmsg board visual attach reply failed: ") + std::strerror(err_no);
            if (err_no == ECONNRESET || err_no == EPIPE) {
                return BoardVisualAttachOutcome::PeerDisconnected;
            }
            return BoardVisualAttachOutcome::TransportError;
        }
        if (n == 0) {
            error = "peer closed socket during board visual attach handshake";
            return BoardVisualAttachOutcome::PeerDisconnected;
        }
        if (n != static_cast<ssize_t>(sizeof(reply)) || (recv_pkt.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0) {
            error = "malformed board visual attach reply packet";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (reply.magic_value != kBoardVisualAttachMagic || reply.visual_version != kBoardVisualVersion) {
            error = "invalid board visual attach reply magic or version";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (reply.status != 0u) {
            error = "board visual attach rejected with status " + std::to_string(reply.status);
            return BoardVisualAttachOutcome::Rejected;
        }
        if (reply.generation != gen) {
            error = "board visual attach reply generation mismatch";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (received_fds.size() != 1u) {
            error = "board visual attach reply did not carry exactly one SCM_RIGHTS descriptor";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (!map_board_visual_fd(received_fds[0].value, gen, kBoardVisualRoleClient, out, error)) {
            return BoardVisualAttachOutcome::TransportError;
        }
        if (out_server_caps != nullptr) {
            *out_server_caps = reply.reserved;
        }
        return BoardVisualAttachOutcome::Attached;
    }
}

bool request_board_visual_shared(int sock_fd, uint32_t gen, VisualMapping& out, int timeout_ms, std::string& error) {
    return request_board_visual_shared_ex(sock_fd, gen, out, timeout_ms, error) == BoardVisualAttachOutcome::Attached;
}
void VgaMapping::reset() noexcept {
    if (base != nullptr && bytes > 0u) {
        ::munmap(base, bytes);
    }
    base = nullptr;
    bytes = 0u;
    writable = false;
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool create_vga_visual_shared(uint32_t gen, VgaMapping& out, std::string& error) {
    out.reset();
    error.clear();
    if (gen == 0u) {
        error = "VGA visual generation must be non-zero";
        return false;
    }
    Fd mem(memfd_create("vzlab_vga_visual", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (!mem) {
        error = std::string("memfd_create VGA visual failed: ") + std::strerror(errno);
        return false;
    }
    if (ftruncate(mem.value, static_cast<off_t>(sizeof(VgaVisualRegion))) < 0) {
        error = std::string("ftruncate VGA visual failed: ") + std::strerror(errno);
        return false;
    }
    if (fcntl(mem.value, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK) < 0) {
        error = std::string("seal VGA visual memfd failed: ") + std::strerror(errno);
        return false;
    }
    void* mapped = mmap(nullptr, sizeof(VgaVisualRegion), PROT_READ | PROT_WRITE, MAP_SHARED, mem.value, 0);
    if (mapped == MAP_FAILED) {
        error = std::string("mmap VGA visual failed: ") + std::strerror(errno);
        return false;
    }
    VgaVisualRegion* reg = init_vga_visual_region(mapped, gen);
    if (reg == nullptr || !validate_vga_visual_header(reg->header, gen)) {
        ::munmap(mapped, sizeof(VgaVisualRegion));
        error = "initialized VGA visual header failed validation";
        return false;
    }
    out.fd = std::exchange(mem.value, -1);
    out.base = reg;
    out.bytes = sizeof(VgaVisualRegion);
    out.writable = true;
    return true;
}

bool seal_vga_visual_future_write(int fd, std::string& error) {
    error.clear();
    if (fd < 0) {
        error = "invalid VGA visual file descriptor to seal";
        return false;
    }
    const int seals = static_cast<int>(F_SEAL_FUTURE_WRITE | F_SEAL_SEAL);
    if (fcntl(fd, F_ADD_SEALS, seals) < 0) {
        error = std::string("seal VGA visual memfd future-write failed: ") + std::strerror(errno);
        return false;
    }
    return true;
}

bool map_vga_visual_fd(int fd, uint32_t expected_generation, bool read_only, VgaMapping& out, std::string& error) {
    out.reset();
    error.clear();
    if (fd < 0) {
        error = "invalid VGA visual file descriptor";
        return false;
    }
    if (expected_generation == 0u) {
        error = "expected VGA visual generation must be non-zero";
        return false;
    }
    const int seals = fcntl(fd, F_GET_SEALS);
    const int required_seals = read_only
        ? static_cast<int>(F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_FUTURE_WRITE | F_SEAL_SEAL)
        : (F_SEAL_GROW | F_SEAL_SHRINK);
    if (seals < 0 || (seals & required_seals) != required_seals) {
        error = read_only
            ? "VGA visual memfd lacks required read-only seals"
            : "VGA visual memfd lacks required size seals";
        return false;
    }
    struct stat st{};
    if (fstat(fd, &st) < 0) {
        error = std::string("fstat VGA visual fd failed: ") + std::strerror(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        error = "VGA visual fd is not a regular memfd";
        return false;
    }
    if (st.st_size != static_cast<off_t>(sizeof(VgaVisualRegion))) {
        error = "VGA visual region size mismatch";
        return false;
    }
    const int fl = fcntl(fd, F_GETFL);
    if (fl < 0) {
        error = std::string("F_GETFL VGA visual fd failed: ") + std::strerror(errno);
        return false;
    }
    if (read_only && (fl & O_ACCMODE) != O_RDONLY) {
        error = "VGA visual client descriptor is not read-only";
        return false;
    }
    if (!read_only && (fl & O_ACCMODE) != O_RDWR) {
        error = "VGA visual worker descriptor is not read-write";
        return false;
    }
    const int prot = read_only ? PROT_READ : (PROT_READ | PROT_WRITE);
    void* mapped = mmap(nullptr, sizeof(VgaVisualRegion), prot, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        error = std::string("mmap VGA visual fd failed: ") + std::strerror(errno);
        return false;
    }
    const auto* reg = static_cast<const VgaVisualRegion*>(mapped);
    if (!validate_vga_visual_header(reg->header, expected_generation)) {
        ::munmap(mapped, sizeof(VgaVisualRegion));
        error = "VGA visual header validation failed";
        return false;
    }
    const int dup_fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (dup_fd < 0) {
        ::munmap(mapped, sizeof(VgaVisualRegion));
        error = std::string("dup VGA visual fd failed: ") + std::strerror(errno);
        return false;
    }
    out.fd = dup_fd;
    out.base = mapped;
    out.bytes = sizeof(VgaVisualRegion);
    out.writable = !read_only;
    return true;
}

bool reopen_vga_fd_readonly(int rw_fd, Fd& out, std::string& error) {
    out = Fd{};
    error.clear();
    if (rw_fd < 0) {
        error = "invalid VGA visual descriptor to reopen";
        return false;
    }
    char path[64]{};
    std::snprintf(path, sizeof(path), "/proc/self/fd/%d", rw_fd);
    Fd ro(::open(path, O_RDONLY | O_CLOEXEC));
    if (!ro) {
        error = std::string("reopen VGA visual read-only failed: ") + std::strerror(errno);
        return false;
    }
    struct stat a{}, b{};
    if (fstat(rw_fd, &a) < 0 || fstat(ro.value, &b) < 0) {
        error = std::string("fstat VGA visual reopen failed: ") + std::strerror(errno);
        return false;
    }
    if (a.st_dev != b.st_dev || a.st_ino != b.st_ino) {
        error = "VGA visual read-only reopen resolved to a different inode";
        return false;
    }
    out = std::move(ro);
    return true;
}

bool send_vga_visual_attach_reply(int sock_fd, const VgaVisualAttachReply& reply, int vga_fd, std::string& error) {
    error.clear();
    if (sock_fd < 0) {
        error = "invalid socket descriptor for VGA attach reply";
        return false;
    }
    iovec data{const_cast<VgaVisualAttachReply*>(&reply), sizeof(reply)};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    msghdr packet{};
    packet.msg_iov = &data;
    packet.msg_iovlen = 1;
    if (vga_fd >= 0 && reply.status == 0u) {
        packet.msg_control = control;
        packet.msg_controllen = CMSG_SPACE(sizeof(int));
        auto* c = CMSG_FIRSTHDR(&packet);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(c), &vga_fd, sizeof(int));
    }
    ssize_t n = -1;
    do {
        n = sendmsg(sock_fd, &packet, MSG_DONTWAIT | MSG_NOSIGNAL);
    } while (n < 0 && errno == EINTR);
    if (n != static_cast<ssize_t>(sizeof(reply))) {
        error = std::string("sendmsg VGA attach reply failed: ") + std::strerror(n < 0 ? errno : EIO);
        return false;
    }
    return true;
}

BoardVisualAttachOutcome request_vga_visual_shared_ex(
    int sock_fd,
    uint32_t gen,
    VgaMapping& out,
    int timeout_ms,
    std::string& error,
    uint32_t* out_reply_status) {
    out.reset();
    error.clear();
    if (out_reply_status != nullptr) {
        *out_reply_status = 0u;
    }
    if (sock_fd < 0) {
        error = "invalid socket descriptor for VGA attach request";
        return BoardVisualAttachOutcome::TransportError;
    }
    if (gen == 0u) {
        error = "VGA attach request generation must be non-zero";
        return BoardVisualAttachOutcome::TransportError;
    }
    if (timeout_ms < 0) {
        timeout_ms = 0;
    }
    const uint64_t deadline_ns = monotonic_ns() + static_cast<uint64_t>(timeout_ms) * 1000000ULL;
    auto remaining_ms = [deadline_ns]() -> int {
        const uint64_t now = monotonic_ns();
        if (now >= deadline_ns) {
            return 0;
        }
        const uint64_t diff_ms = (deadline_ns - now + 999999ULL) / 1000000ULL;
        return diff_ms > static_cast<uint64_t>(INT32_MAX) ? INT32_MAX : static_cast<int>(diff_ms);
    };
    // Waits for `events`; returns 1 ready, 0 timed out, -1 poll error (errno set).
    auto wait_for = [&](short events) -> int {
        for (;;) {
            const int rem = remaining_ms();
            if (rem <= 0) {
                return 0;
            }
            pollfd p{sock_fd, events, 0};
            const int pr = poll(&p, 1, rem);
            if (pr < 0 && errno == EINTR) {
                continue;
            }
            return pr < 0 ? -1 : (pr == 0 ? 0 : 1);
        }
    };

    VgaVisualAttachRequest req{};
    req.generation = gen;
    iovec send_iov{&req, sizeof(req)};
    msghdr send_pkt{};
    send_pkt.msg_iov = &send_iov;
    send_pkt.msg_iovlen = 1;
    for (;;) {
        const ssize_t sent = sendmsg(sock_fd, &send_pkt, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (sent == static_cast<ssize_t>(sizeof(req))) {
            break;
        }
        if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            const int w = (errno == EINTR) ? (remaining_ms() > 0 ? 1 : 0) : wait_for(POLLOUT);
            if (w == 0) {
                error = "timed out sending VGA attach request";
                return BoardVisualAttachOutcome::TimedOut;
            }
            if (w < 0) {
                error = std::string("poll POLLOUT failed: ") + std::strerror(errno);
                return BoardVisualAttachOutcome::TransportError;
            }
            continue;
        }
        const int err_no = sent < 0 ? errno : EIO;
        error = std::string("sendmsg VGA attach request failed: ") + std::strerror(err_no);
        return (sent < 0 && (err_no == EPIPE || err_no == ECONNRESET)) ? BoardVisualAttachOutcome::PeerDisconnected
                                                                      : BoardVisualAttachOutcome::TransportError;
    }

    for (;;) {
        const int w = wait_for(POLLIN);
        if (w == 0) {
            error = "timed out waiting for VGA attach reply";
            return BoardVisualAttachOutcome::TimedOut;
        }
        if (w < 0) {
            error = std::string("poll POLLIN VGA attach reply failed: ") + std::strerror(errno);
            return BoardVisualAttachOutcome::TransportError;
        }
        VgaVisualAttachReply reply{};
        iovec recv_iov{&reply, sizeof(reply)};
        alignas(cmsghdr) char control[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr recv_pkt{};
        recv_pkt.msg_iov = &recv_iov;
        recv_pkt.msg_iovlen = 1;
        recv_pkt.msg_control = control;
        recv_pkt.msg_controllen = sizeof(control);
        ssize_t n = -1;
        do {
            n = recvmsg(sock_fd, &recv_pkt, MSG_CMSG_CLOEXEC | MSG_DONTWAIT);
        } while (n < 0 && errno == EINTR);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        if (n < 0) {
            const int err_no = errno;
            error = std::string("recvmsg VGA attach reply failed: ") + std::strerror(err_no);
            return (err_no == ECONNRESET || err_no == EPIPE) ? BoardVisualAttachOutcome::PeerDisconnected
                                                             : BoardVisualAttachOutcome::TransportError;
        }
        std::vector<Fd> received_fds;
        for (auto* c = CMSG_FIRSTHDR(&recv_pkt); c != nullptr; c = CMSG_NXTHDR(&recv_pkt, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const std::size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                for (std::size_t i = 0u; i < count; ++i) {
                    int rfd = -1;
                    std::memcpy(&rfd, raw + i * sizeof(int), sizeof(int));
                    if (rfd >= 0) {
                        received_fds.emplace_back(rfd);
                    }
                }
            }
        }
        if (n == 0) {
            error = "peer closed socket during VGA attach handshake";
            return BoardVisualAttachOutcome::PeerDisconnected;
        }
        if (n != static_cast<ssize_t>(sizeof(reply)) || (recv_pkt.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) != 0) {
            error = "malformed VGA attach reply packet";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (reply.magic_value != kVgaAttachMagic || reply.version != kVgaVisualVersion) {
            error = "invalid VGA attach reply magic or version";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (out_reply_status != nullptr) {
            *out_reply_status = reply.status;
        }
        if (reply.status != 0u) {
            error = "VGA attach rejected with status " + std::to_string(reply.status);
            return BoardVisualAttachOutcome::Rejected;
        }
        if (reply.generation != gen) {
            error = "VGA attach reply generation mismatch";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (received_fds.size() != 1u) {
            error = "VGA attach reply did not carry exactly one SCM_RIGHTS descriptor";
            return BoardVisualAttachOutcome::TransportError;
        }
        if (!map_vga_visual_fd(received_fds[0].value, gen, true, out, error)) {
            return BoardVisualAttachOutcome::TransportError;
        }
        return BoardVisualAttachOutcome::Attached;
    }
}
} // namespace vzlab::ipc
