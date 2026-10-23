#pragma once
#include <filesystem>
namespace vzlab::arm {
int worker_main(int control,int remote,const std::filesystem::path& model);
}
