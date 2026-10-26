#pragma once
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <stdexcept>
#include <fcntl.h>
#include <unistd.h>
namespace vzlab::bench {
inline void quoted_json(std::ostream& out,std::string_view s){out<<'"';constexpr char hex[]="0123456789abcdef";for(unsigned char c:s){if(c=='"'||c=='\\')out<<'\\'<<c;else if(c<32)out<<"\\u00"<<hex[c>>4]<<hex[c&15];else out<<c;}out<<'"';}
inline void window_report(const std::filesystem::path& path,SDL_Window* window,uint64_t frames,bool confirmed,bool closed,bool probe,std::string_view reason=""){
 if(path.empty())return;
 auto temp=path;temp+=".tmp";std::ofstream out(temp);if(!out)throw std::runtime_error("cannot create launch window report");
 int width{},height{},x{},y{};SDL_GetWindowSizeInPixels(window,&width,&height);SDL_GetWindowPosition(window,&x,&y);
 out<<"{\"schema\":1,\"pid\":"<<getpid()<<",\"frames\":"<<frames<<",\"visibility_confirmed\":"<<(confirmed?"true":"false")<<",\"phase\":";
 quoted_json(out,closed?"closed":confirmed?"visible-confirmed":"first-frame");out<<",\"kind\":";quoted_json(out,probe?"render-probe":"lab-window");
 out<<",\"title\":";quoted_json(out,SDL_GetWindowTitle(window));out<<",\"driver\":";quoted_json(out,SDL_GetCurrentVideoDriver());
 const auto renderer=glGetString(GL_RENDERER),version=glGetString(GL_VERSION);
 out<<",\"renderer\":";quoted_json(out,renderer?reinterpret_cast<const char*>(renderer):"unavailable");out<<",\"opengl\":";quoted_json(out,version?reinterpret_cast<const char*>(version):"unavailable");
 out<<",\"close_reason\":";quoted_json(out,reason);
 out<<",\"width\":"<<width<<",\"height\":"<<height<<",\"x\":"<<x<<",\"y\":"<<y<<",\"window_flags\":"<<SDL_GetWindowFlags(window)<<"}\n";out.close();if(!out)throw std::runtime_error("launch report write failed");
 int fd=open(temp.c_str(),O_RDONLY|O_CLOEXEC);if(fd<0)throw std::runtime_error("launch report sync open failed");int rc=fsync(fd);close(fd);if(rc)throw std::runtime_error("launch report sync failed");std::filesystem::rename(temp,path);
}
}
