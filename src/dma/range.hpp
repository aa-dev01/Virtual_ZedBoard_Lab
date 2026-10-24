#pragma once
#include <cstdint>
#include "dma_registers.h"
namespace vzlab::dma {
struct Request {uint32_t src,dst,length,offset,tag,address,data;bool write;};
// Trusted boundary: widened arithmetic, both full descriptor ranges and actual beat.
inline bool permitted(const Request& r) {
    const uint64_t s=r.src,d=r.dst,n=r.length,o=r.offset,a=r.address;
    return n>=4 && n<=DMA_MAX_LENGTH && !(n%4) && !(s%4) && !(d%4) && !(o%4) &&
      s+n<=DMA_DDR_END && d+n<=DMA_DDR_END && (s+n<=d || d+n<=s) &&
      o+4<=n && a==(r.write?d:s)+o && a+4<=DMA_DDR_END && !(a%4);
}
}
