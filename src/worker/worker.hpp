#pragma once
#include <filesystem>
namespace vzlab { int worker_main(int socket,const std::filesystem::path& model,const std::filesystem::path& rom,const std::filesystem::path& od,int visual_fd=-1,int vga_fd=-1); }
