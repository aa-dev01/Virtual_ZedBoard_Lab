#include "control/arm_pair.hpp"
#include <iostream>
#include <vector>
#include <cstring>
using namespace vzlab;
void check(bool ok,const char* message){if(!ok)throw ipc::Error(std::string("ASSERT ")+message);}
int main(int argc,char**argv){try{
 const std::string mode=argc>1?argv[1]:"binary";
 char name[]="/tmp/vzuart-test-XXXXXX";check(mkdtemp(name),"temporary directory");
 struct Cleanup{char* p;~Cleanup(){rmdir(p);}}cleanup{name};
 control::UartPty p;p.start(name,81);const auto old=std::string(p.status().endpoint);
 ipc::Fd slave(open(old.c_str(),O_RDWR|O_NONBLOCK|O_NOCTTY|O_CLOEXEC));check(bool(slave),"real slave open");
 termios raw{};check(!tcgetattr(slave.value,&raw)&&!(raw.c_iflag&(ICRNL|IXON|ISTRIP))&&!(raw.c_lflag&(ECHO|ICANON|ISIG))&&!(raw.c_oflag&OPOST),"binary raw line discipline");
 int pair[2];check(!socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0,pair),"backend socketpair");ipc::Fd host(pair[0]),guest(pair[1]);
 std::string pattern;for(unsigned i=0;i<8192;++i)pattern+=char((i*71+(i>>4))&255);
 if(mode=="binary"){
  std::string got,mirror;size_t sent=0,produced=0;char buf[137];
  for(unsigned turn=0;turn<20000 && (got.size()<pattern.size()||mirror.size()<pattern.size());++turn){
   if(sent<pattern.size()){auto n=write(slave.value,pattern.data()+sent,std::min(size_t(73),pattern.size()-sent));if(n>0)sent+=size_t(n);}
   if(produced<pattern.size()){auto n=std::min(size_t(61),pattern.size()-produced);p.observe(pattern.data()+produced,n);produced+=n;}
   p.service(host.value,true);
   auto n=read(guest.value,buf,sizeof(buf));if(n>0)got.append(buf,size_t(n));
   n=read(slave.value,buf,sizeof(buf));if(n>0)mirror.append(buf,size_t(n));
  }
  if(argc>2 && std::string(argv[2])=="broken")got[17]^=1;
  check(got==pattern,"host-to-UART binary integrity");check(mirror==pattern,"UART-to-host binary integrity");
  auto s=p.status();check(s.input_accepted==8192&&s.input_forwarded==8192&&!s.input_pending&&!s.output_dropped,"exact binary accounting");
 }else if(mode=="capacity"){
  size_t sent=0;bool blocked=false;for(unsigned turn=0;turn<10000;++turn){
   auto n=write(slave.value,pattern.data(),pattern.size());if(n>0)sent+=size_t(n);else if(errno==EAGAIN){p.service(host.value,false);if(p.status().input_pending==4096){blocked=true;break;}pollfd ready{p.event(),POLLIN,0};poll(&ready,1,1);}
   p.service(host.value,false);
  }
  auto s=p.status();check(blocked&&sent>=4096&&s.input_pending==4096&&!s.input_forwarded,"paused bounded input backpressure");
  std::string got;char buf[512];for(unsigned turn=0;turn<10000 && got.size()<sent;++turn){p.service(host.value,true);auto n=read(guest.value,buf,sizeof(buf));if(n>0)got.append(buf,size_t(n));else {pollfd ready{p.event(),POLLIN,0};poll(&ready,1,1);}}
  check(got.size()==sent,"no accepted input dropped on resume");
  // The repeated writes may be partial; every byte still follows the repeating
  // prefix sequence within each accepted write. Use counts here; binary test
  // above independently checks contents under fragmentation and ring wrap.
  std::string burst(512,'q');for(unsigned n=0;n<1024;++n){p.observe(burst.data(),burst.size());p.service(host.value,true);}
  s=p.status();check(s.output_observed==524288&&s.output_dropped>0&&s.output_pending<=4096,"slow reader explicit bounded output loss");
  check(s.output_observed==s.output_forwarded+s.output_dropped+s.output_pending,"output conservation");
 }else if(mode=="lifecycle"){
  check(write(slave.value,"stale",5)==5,"pending input");p.service(host.value,false);p.observe("lost",4);
  p.stop();auto closed=p.status();check(closed.state==2&&closed.input_discarded==5&&closed.output_dropped==4&&!std::filesystem::exists(old),"closed resources and explicit queued loss");
  p.start(name,82);check(p.status().generation==82&&!p.status().input_accepted,"fresh input generation");
  check(write(slave.value,"old",3)<0&&errno==EIO,"hung-up old descriptor cannot reach replacement");p.service(host.value,true);
  if(argc>2 && std::string(argv[2])=="broken")check(send(host.value,"stale",5,MSG_NOSIGNAL)==5,"defective replay injected");
  char b;check(recv(guest.value,&b,1,MSG_DONTWAIT)<0&&errno==EAGAIN,"stale input not replayed");
 }else if(mode=="display"){
  const std::string bytes("\0\r\n\x1b\x80\xff\\",7);
  check(control::ArmPair::display_bytes(bytes)=="\\x00\\x0d\\x0a\\x1b\\x80\\xff\\x5c","binary UART display escaped without byte substitution in transport");
 }else throw ipc::Error("unknown case");
 std::cout<<"PASS production UART PTY "<<mode<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
