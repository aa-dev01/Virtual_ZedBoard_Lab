#pragma once
#include "common/installed_path.hpp"
#include <iostream>
#include <string_view>
#include <vector>
namespace launch_info {
inline void string(std::string_view s){std::cout<<'"';constexpr char hex[]="0123456789abcdef";for(unsigned char c:s){if(c=='"'||c=='\\')std::cout<<'\\'<<c;else if(c<32)std::cout<<"\\u00"<<hex[c>>4]<<hex[c&15];else std::cout<<c;}std::cout<<'"';}
inline void path(const char* built){string(vzlab::installed_path(built).string());}
struct File {const char* kind;const char* path;};
inline int describe(){
 std::cout<<"{\"schema\":1,\"source\":";path(VZLAB_LAUNCH_SOURCE);std::cout<<",\"build\":";path(VZLAB_LAUNCH_BUILD);std::cout<<",\"bench\":";
#ifdef VZLAB_LAUNCH_BENCH
 path(VZLAB_LAUNCH_BENCH);
#else
 std::cout<<"null";
#endif
 std::cout<<",\"bench3d\":";
#ifdef VZLAB_LAUNCH_BENCH3D
 path(VZLAB_LAUNCH_BENCH3D);
#else
 std::cout<<"null";
#endif
 std::cout<<",\"profiles\":{";bool first=true;
 auto profile=[&](const char*name,const char*flag,std::vector<File> files){if(!first)std::cout<<',';first=false;string(name);std::cout<<":{\"args\":[";if(*flag)string(flag);std::cout<<"],\"files\":[";
  files.insert(files.begin(),{{"executable",VZLAB_WORKER},{"library",VZLAB_LAUNCH_ROM},{"library",VZLAB_LAUNCH_OD}});
  for(size_t n=0;n<files.size();++n){if(n)std::cout<<',';std::cout<<"{\"kind\":";string(files[n].kind);std::cout<<",\"path\":";path(files[n].path);std::cout<<'}';}std::cout<<"]}";};
 profile("pl","",{{"library",VZLAB_WORKER_MODEL}});
#ifdef VZLAB_ARM_ENABLED
 profile("bare","--arm",{{"executable",VZLAB_QEMU},{"library",VZLAB_ARM_MODEL},{"file",VZLAB_ARM_FIRMWARE},{"file",VZLAB_ARM_HARDWARE}});
#endif
#ifdef VZLAB_LINUX_ENABLED
 const std::vector<File> linux_common{{"executable",VZLAB_QEMU},{"library",VZLAB_ARM_MODEL},{"file",VZLAB_LINUX_BOOT}};
 auto linux_profile=[&](const char*name,const char*flag,const char*hardware,const char*kernel,const char*dtb,const char*initramfs,std::vector<File> extra={}){
  auto files=linux_common;files.insert(files.end(),{{"file",hardware},{"file",kernel},{"file",dtb},{"file",initramfs}});files.insert(files.end(),extra.begin(),extra.end());profile(name,flag,files);};
 linux_profile("linux","--linux",VZLAB_LINUX_HARDWARE,VZLAB_LINUX_IMAGE,VZLAB_LINUX_GUEST_DTB,VZLAB_LINUX_INITRAMFS);
#ifdef VZLAB_DMA_ENABLED
 linux_profile("dma","--dma",VZLAB_DMA_HARDWARE,VZLAB_DMA_IMAGE,VZLAB_DMA_GUEST_DTB,VZLAB_DMA_INITRAMFS,{{"library",VZLAB_DMA_MODEL}});
#endif
#ifdef VZLAB_SMP_ENABLED
 // --smp selects a distinct boot shim as well as its kernel/DT/initramfs.
 linux_profile("smp","--smp",VZLAB_SMP_HARDWARE,VZLAB_SMP_IMAGE,VZLAB_SMP_GUEST_DTB,VZLAB_SMP_INITRAMFS,{{"library",VZLAB_DMA_MODEL},{"file",VZLAB_SMP_BOOT}});
#endif
#ifdef VZLAB_SPI_ENABLED
 linux_profile("spi","--spi",VZLAB_LINUX_HARDWARE,VZLAB_LINUX_IMAGE,VZLAB_SPI_SINGLE_DTB,VZLAB_SPI_INITRAMFS,{{"library",VZLAB_SPI_MODEL},{"library",VZLAB_SPI_DEVICE}});
#endif
#ifdef VZLAB_I2C_ENABLED
 linux_profile("i2c","--i2c",VZLAB_LINUX_HARDWARE,VZLAB_LINUX_IMAGE,VZLAB_I2C_SINGLE_DTB,VZLAB_I2C_INITRAMFS,{{"library",VZLAB_I2C_MODEL},{"library",VZLAB_I2C_DEVICE}});
#endif
#ifdef VZLAB_GEM_LINUX_ENABLED
 linux_profile("gem","--gem",VZLAB_GEM_HARDWARE,VZLAB_GEM_IMAGE,VZLAB_GEM_GUEST_DTB,VZLAB_GEM_INITRAMFS);
#endif
#endif
 std::cout<<"}}\n";return 0;
}
}
