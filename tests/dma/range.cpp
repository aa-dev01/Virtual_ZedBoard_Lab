#include "dma/range.hpp"
#include <iostream>
#include <stdexcept>
using vzlab::dma::Request;
void check(bool b,const char* what){if(!b)throw std::runtime_error(what);}
int main(){try{
    for(uint32_t n:{4u,16u,1024u})for(uint32_t o=0;o<n;o+=4){
        Request r{0,0x08000000-n,n,o,17,o,0,false};
        check(vzlab::dma::permitted(r),"ASSERT complete first DDR source range accepted");
        r.write=true;r.address=r.dst+o;check(vzlab::dma::permitted(r),"ASSERT last DDR word/range accepted");
        r.dst+=4;r.address+=4;check(!vzlab::dma::permitted(r),"ASSERT full crossing rejected even when current word fits");
    }
    Request r{0x1000,0x4000,1024,0,1,0x1000,0,false};
    check(vzlab::dma::permitted(r),"ASSERT valid request");r.address=0x1004;
    check(!vzlab::dma::permitted(r),"ASSERT beat address must match RTL descriptor offset");
    r.address=0x1000;r.offset=0xffffffff;check(!vzlab::dma::permitted(r),"ASSERT offset arithmetic cannot wrap");
    std::cout<<"PASS complete DDR ranges, end word and widened arithmetic\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
