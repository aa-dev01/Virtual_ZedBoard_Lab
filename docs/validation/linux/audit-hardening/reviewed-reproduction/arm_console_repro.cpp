#include "ipc/transport.hpp"
#include <filesystem>
#include <string>
#define private public
#include "control/arm_pair.hpp"
#undef private
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
int main(){
    vzlab::control::ArmConfig cfg;cfg.linux_profile=true;vzlab::control::ArmPair pair(cfg);
    int pipes[2];if(pipe2(pipes,O_NONBLOCK|O_CLOEXEC))return 3;
    pair.uart_=vzlab::ipc::Fd(pipes[0]);vzlab::ipc::Fd writer(pipes[1]);
    auto feed=[&](const std::string& bytes){if(write(writer.value,bytes.data(),bytes.size())!=ssize_t(bytes.size()))throw std::runtime_error("write");pair.collect();};
    feed("VZLAB PASS LINUX-UIO {\"result\":\"PASS\"}\n");
    feed("VZLAB FAIL LIN");
    std::string burst="UX-UIO {\"result\":\"FAIL\",\"assertion\":\"monitor_gpio\"}\n";
    burst.resize(2048,'p');feed(burst);
    std::cout<<"retained_diagnostic="<<pair.guest_diagnostic()<<"\n";
    const bool bug=pair.guest_diagnostic().starts_with("VZLAB PASS");
    std::cout<<(bug?"REPRODUCED F1: FAIL lost before parsing\n":"F1 not reproduced\n");return bug?0:1;
}
