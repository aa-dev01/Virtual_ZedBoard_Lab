#include "fonts.hpp"

#include "imgui.h"
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
#include "imgui_freetype.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace vzlab::bench3d_app {

StudioFonts load_studio_fonts(float ui_scale, bool builtin_font) {
    ImGuiIO& io = ImGui::GetIO();
    const float base_px = std::round(13.0f * std::clamp(ui_scale, 0.75f, 3.0f));
    StudioFonts out{};

    if (!builtin_font) {
        const char* backend = "stb_truetype";
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
        const char* env = std::getenv("VZLAB_BENCH3D_FONT_HINTING");
        const std::string_view mode = env ? std::string_view{env} : std::string_view{};
        io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
        if (mode == "light") { io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting; backend = "freetype-light"; }
        else if (mode == "none") { io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_NoHinting; backend = "freetype-nohint"; }
        else { io.Fonts->FontLoaderFlags = 0u; backend = "freetype"; }
#endif
        std::vector<std::filesystem::path> bundled_dirs;
        std::error_code ec;
        if (const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec); !ec && exe.has_parent_path()) {
            bundled_dirs.push_back(exe.parent_path() / "assets" / "fonts");
        }
#ifdef VZLAB_BENCH3D_SOURCE_FONTS_DIR
        bundled_dirs.emplace_back(VZLAB_BENCH3D_SOURCE_FONTS_DIR);
#endif
        auto try_load = [&](const std::string& path) -> ImFont* {
            std::error_code fec;
            if (!std::filesystem::is_regular_file(path, fec) || !std::ifstream(path, std::ios::binary).good()) return nullptr;
            ImFontConfig cfg{};
            cfg.PixelSnapH = true;
            cfg.Flags |= ImFontFlags_NoLoadError;
#ifndef VZLAB_BENCH3D_HAS_FREETYPE
            cfg.OversampleH = 2; cfg.OversampleV = 1; cfg.RasterizerMultiply = 1.08f;
#endif
            return io.Fonts->AddFontFromFileTTF(path.c_str(), base_px, &cfg);
        };
        auto load_first = [&](std::string_view bundled, std::initializer_list<const char*> paths) -> ImFont* {
            for (const auto& d : bundled_dirs) if (ImFont* f = try_load((d / bundled).string())) return f;
            for (const char* p : paths) if (ImFont* f = try_load(p)) return f;
            return nullptr;
        };

        out.sans = load_first("Inter-Regular.ttf", {
            "/usr/share/fonts/rsms-inter-fonts/Inter-Regular.ttf", "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
            "/usr/share/fonts/inter/Inter-Regular.ttf", "/usr/share/fonts/open-sans/OpenSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"});
        out.semibold = load_first("Inter-SemiBold.ttf", {
            "/usr/share/fonts/rsms-inter-fonts/Inter-SemiBold.ttf", "/usr/share/fonts/truetype/inter/Inter-SemiBold.ttf",
            "/usr/share/fonts/inter/Inter-SemiBold.ttf", "/usr/share/fonts/open-sans/OpenSans-Semibold.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Bold.ttf", "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"});
        out.mono = load_first("AdwaitaMono-Regular.ttf", {
            "/usr/share/fonts/jetbrains-mono-fonts/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"});
        out.mono_bold = load_first("AdwaitaMono-Bold.ttf", {
            "/usr/share/fonts/jetbrains-mono-fonts/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/jetbrains-mono/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Bold.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"});
        if (out.sans != nullptr) {
            if (!out.semibold) out.semibold = out.sans;
            if (!out.mono) out.mono = out.sans;
            if (!out.mono_bold) out.mono_bold = out.mono;
            out.backend = backend;
            return out;
        }
    }

    ImFontConfig cfg{};
    cfg.SizePixels = base_px; cfg.OversampleH = 2; cfg.OversampleV = 1; cfg.PixelSnapH = true;
    ImFont* def = io.Fonts->AddFontDefault(&cfg);
    return {def, def, def, def, "builtin"};
}

} // namespace vzlab::bench3d_app
