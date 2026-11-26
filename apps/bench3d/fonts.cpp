#include "fonts.hpp"

#include "imgui.h"
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
#include "imgui_freetype.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace vzlab::bench3d_app {

StudioFonts load_studio_fonts(float dpi_scale, bool builtin_font) {
    ImGuiIO& io = ImGui::GetIO();
    const float scale = std::clamp(dpi_scale, 0.75f, 3.0f);
    const float base_px = std::round(13.0f * scale);
    StudioFonts out{};

    if (!builtin_font) {
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
        io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
        io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
#endif
        constexpr std::array<const char*, 4> kSansPaths{
            "/usr/share/fonts/open-sans/OpenSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Roboto-Medium.ttf",
        };
        constexpr std::array<const char*, 4> kSemiboldPaths{
            "/usr/share/fonts/open-sans/OpenSans-Semibold.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Bold.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        };
        constexpr std::array<const char*, 4> kMonoPaths{
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Cousine-Regular.ttf",
        };
        constexpr std::array<const char*, 3> kMonoBoldPaths{
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Bold.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
        };

        auto make_font_cfg = []() {
            ImFontConfig cfg{};
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            cfg.PixelSnapH = true;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            cfg.RasterizerMultiply = 1.0f;
#else
            cfg.RasterizerMultiply = 1.08f;
#endif
            return cfg;
        };

        auto load_first = [&](const auto& paths, float sz) -> ImFont* {
            for (const char* path : paths) {
                std::error_code ec;
                if (std::filesystem::exists(path, ec) &&
                    std::ifstream(path, std::ios::binary).good()) {
                    ImFontConfig cfg = make_font_cfg();
                    cfg.Flags |= ImFontFlags_NoLoadError;
                    if (ImFont* f = io.Fonts->AddFontFromFileTTF(path, sz, &cfg)) {
                        return f;
                    }
                }
            }
            return nullptr;
        };

        out.sans = load_first(kSansPaths, base_px);
        out.semibold = load_first(kSemiboldPaths, base_px);
        out.mono = load_first(kMonoPaths, base_px);
        out.mono_bold = load_first(kMonoBoldPaths, base_px);
        if (out.sans != nullptr) {
            if (out.semibold == nullptr) out.semibold = out.sans;
            if (out.mono == nullptr) out.mono = out.sans;
            if (out.mono_bold == nullptr) out.mono_bold = out.mono;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            out.backend = "freetype-light";
#else
            out.backend = "stb_truetype";
#endif
            return out;
        }
    }

    ImFontConfig cfg{};
    cfg.SizePixels = base_px;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    ImFont* def = io.Fonts->AddFontDefault(&cfg);
    out.sans = def;
    out.semibold = def;
    out.mono = def;
    out.mono_bold = def;
    out.backend = "builtin";
    return out;
}

} // namespace vzlab::bench3d_app
