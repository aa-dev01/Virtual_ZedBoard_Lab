#pragma once
#include "ipc/protocol.hpp"
#include <bit>
#include <deque>
#include <string>

namespace vzlab::bench {
struct Action { ipc::Message message; bool sent{}, complete{}; uint64_t boundary{}, snapshot_serial{}; };
// Every accepted local press reserves space for its later release. A full local
// queue rejects new interactions explicitly; it never coalesces input edges.
class Controls {
public:
    static constexpr size_t capacity=64;
    bool button(unsigned bit,bool down) {
        if(bit>=5) return false;
        const uint32_t next=down?buttons|(1u<<bit):buttons&~(1u<<bit);
        if(next==buttons) return true;
        if(!append(ipc::Op::inputs,switches,next,next)) return false;
        buttons=next; return true;
    }
    bool toggle(unsigned bit) {
        if(bit>=8 || !append(ipc::Op::inputs,switches^(1u<<bit),buttons,buttons)) return false;
        switches^=1u<<bit; return true;
    }
    bool inputs(uint32_t sw,uint32_t btn) {
        if(!append(ipc::Op::inputs,sw,btn,btn)) return false;
        switches=sw; buttons=btn; return true;
    }
    bool command(ipc::Op op,uint64_t value=0) { return append(op,value,0,buttons); }
    bool command(const ipc::Message& msg) {
        if(queue.size()+1+std::popcount(buttons)>capacity) { ++rejected; return false; }
        Action action; action.message=msg;
        queue.push_back(action); return true;
    }
    void release() { for(unsigned n=0;n<5;++n) if(buttons&(1u<<n)) button(n,false); }
    void reset(uint32_t sw=0,uint32_t btn=0) { queue.clear(); switches=sw; buttons=btn; }
    uint32_t switches{},buttons{};
    uint64_t rejected{},lost{};
    std::deque<Action> queue;
private:
    bool append(ipc::Op op,uint64_t value,uint64_t extra,uint32_t held) {
        if(queue.size()+1+std::popcount(held)>capacity) { ++rejected; return false; }
        Action action; action.message.op=op; action.message.value=value; action.message.extra=extra;
        queue.push_back(action); return true;
    }
};
inline std::string value(const ipc::Value& v) {
    if(!v.width || v.width>64) return "unavailable";
    std::string result;
    for(unsigned n=v.width;n>0;--n) result+=(v.x>>(n-1))&1?'X':(v.z>>(n-1))&1?'Z':(v.bits>>(n-1))&1?'1':'0';
    return result;
}
}
