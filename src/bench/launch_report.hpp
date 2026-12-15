#pragma once
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cerrno>
#include <string_view>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <fcntl.h>
#include <unistd.h>
namespace vzlab::bench {
inline void quoted_json(std::ostream& out,std::string_view s){out<<'"';constexpr char hex[]="0123456789abcdef";for(unsigned char c:s){if(c=='"'||c=='\\')out<<'\\'<<c;else if(c<32)out<<"\\u00"<<hex[c>>4]<<hex[c&15];else out<<c;}out<<'"';}
inline void quoted_json(std::ostream& out,const char* s){quoted_json(out,s?std::string_view{s}:std::string_view{"unavailable"});}
// JSON has no NaN/Inf; SDL reports 0.0 on failure, so non-finite collapses to 0 too.
inline void json_number(std::ostream& out,float v){out<<(std::isfinite(v)?v:0.0f);}
class ReportFd {
public:
 explicit ReportFd(int fd) noexcept:fd_(fd){}
 ReportFd(const ReportFd&)=delete;
 ReportFd& operator=(const ReportFd&)=delete;
 ~ReportFd(){if(fd_>=0)(void)::close(fd_);}
 int get()const noexcept{return fd_;}
 void close_checked(){const int fd=std::exchange(fd_,-1);if(fd>=0&&::close(fd)<0){const int error=errno;throw std::system_error(error,std::generic_category(),"launch report close failed");}}
private:
 int fd_;
};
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
 const SDL_WindowFlags flags=SDL_GetWindowFlags(window);
 out<<",\"width\":"<<width<<",\"height\":"<<height<<",\"x\":"<<x<<",\"y\":"<<y<<",\"window_flags\":"<<flags;
 // Additive HiDPI telemetry (schema 1 stays backward compatible).
 int logical_width{},logical_height{};SDL_GetWindowSize(window,&logical_width,&logical_height);
 out<<",\"logical_width\":"<<logical_width<<",\"logical_height\":"<<logical_height<<",\"pixel_density\":";json_number(out,SDL_GetWindowPixelDensity(window));
 out<<",\"display_scale\":";json_number(out,SDL_GetWindowDisplayScale(window));
 out<<",\"hpd\":"<<((flags&SDL_WINDOW_HIGH_PIXEL_DENSITY)!=0?"true":"false")<<"}\n";out.close();if(!out)throw std::runtime_error("launch report write failed");
 ReportFd fd(open(temp.c_str(),O_RDONLY|O_CLOEXEC));if(fd.get()<0)throw std::system_error(errno,std::generic_category(),"launch report sync open failed");
 int rc;do{rc=fsync(fd.get());}while(rc<0&&errno==EINTR);
 if(rc<0){const int error=errno;throw std::system_error(error,std::generic_category(),"launch report sync failed");}
 // Linux releases the descriptor even when close reports EINTR; never retry close.
 fd.close_checked();std::filesystem::rename(temp,path);
}
}
