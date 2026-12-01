#pragma once
#include <filesystem>
namespace vzlab::arm {
int worker_main(int control,int remote,const std::filesystem::path& model,int visual_fd=-1,int vga_fd=-1);
}
