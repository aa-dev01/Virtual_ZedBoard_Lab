#include "trace/bounded_log.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>
using vzlab::trace::bounded_log;
static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv){try{
    if(argc!=2)return 2;
    const std::filesystem::path directory=argv[1];std::filesystem::create_directories(directory);
    std::ofstream disabled;unsigned formats=0;
    auto format=[&](auto& out){++formats;out<<"must not run\n";};
    check(!bounded_log(nullptr,format) && !bounded_log(&disabled,format) && formats==0,"ASSERT disabled capture is inert");
    std::ofstream first(directory/"exact.log"),second(directory/"independent.log");
    check(bounded_log(&first,[](auto& out){out<<"useful diagnostic\n";}),"ASSERT below-quota record retained");
    const auto remain=vzlab::trace::capture_payload_limit-static_cast<uint64_t>(first.tellp());
    first<<std::string(remain-4,'a');first.flush();
    check(bounded_log(&first,[](auto& out){out<<"row\n";}),"ASSERT exact-fit complete record accepted");
    check(!bounded_log(&first,[](auto& out){out<<"over-limit row\n";}),"ASSERT whole row rejected at boundary");
    check(std::filesystem::file_size(directory/"exact.log")==vzlab::trace::capture_limit,"ASSERT notice fits INSIDE exact total quota");
    for(unsigned n=0;n<4096;++n)check(!bounded_log(&first,format),"ASSERT truncated writer stays retired");
    check(formats==0,"ASSERT no post-truncation formatting or repeat notice");
    check(bounded_log(&second,[](auto& out){out<<"fresh stream\n";}),"ASSERT independent stream gets fresh quota");
    first.close();check(!bounded_log(&first,format),"ASSERT closed stream remains inert");
    std::ofstream full(directory/"externally-full.log");full<<std::string(vzlab::trace::capture_limit,'x');full.flush();
    check(!bounded_log(&full,format),"ASSERT externally full file does not grow");
    check(std::filesystem::file_size(directory/"externally-full.log")==vzlab::trace::capture_limit,"ASSERT no extra notice exceeds full file");
    std::ifstream input(directory/"exact.log");std::string data{std::istreambuf_iterator<char>(input),{}};
    check(data.ends_with(vzlab::trace::truncation_notice) && data.find("TRACE_TRUNCATED")==data.rfind("TRACE_TRUNCATED"),"ASSERT one complete terminal notice");
    std::cout<<"PASS shared capture policy exact-fit, disabled, independent, already-full and retired streams\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
