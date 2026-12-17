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

namespace {

// FreeType hinting profile for 12-14 px UI text. Full (native/auto) hinting snaps
// stems on both axes, giving full-bodied, crisp glyphs on dark AND light surfaces;
// LightHinting (Y-only) rendered visibly soft/thin at these sizes.
// Override for A/B inspection: VZLAB_BENCH3D_FONT_HINTING=light|none|normal.
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
struct HintingProfile {
    unsigned int flags;
    float rasterizer_multiply;
    const char* backend;
};

HintingProfile select_hinting_profile() {
    const char* env = std::getenv("VZLAB_BENCH3D_FONT_HINTING");
    const std::string_view mode = (env != nullptr) ? std::string_view{env} : std::string_view{};
    if (mode == "light") {
        return {ImGuiFreeTypeLoaderFlags_LightHinting, 1.0f, "freetype-light"};
    }
    if (mode == "none") {
        return {ImGuiFreeTypeLoaderFlags_NoHinting, 1.0f, "freetype-nohint"};
    }
    return {0u, 1.0f, "freetype"};
}
#endif

} // namespace

StudioFonts load_studio_fonts(float ui_scale, bool builtin_font) {
    ImGuiIO& io = ImGui::GetIO();
    // ui_scale comes from derive_display_metrics(): logical UI scale only. Pixel
    // density is handled by ImGui's FontRasterizerDensity (== framebuffer scale), so
    // multiplying by it here would double-scale every glyph on HiDPI.
    const float scale = std::clamp(ui_scale, 0.75f, 3.0f);
    const float base_px = std::round(13.0f * scale);
    StudioFonts out{};

    if (!builtin_font) {
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
        const HintingProfile hinting = select_hinting_profile();
        io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
        io.Fonts->FontLoaderFlags = hinting.flags;
#endif
        constexpr std::array<const char*, 8> kSansPaths{
            "/usr/share/fonts/rsms-inter-fonts/Inter-Regular.ttf",
            "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
            "/usr/share/fonts/inter/Inter-Regular.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Roboto-Medium.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        };
        constexpr std::array<const char*, 8> kSemiboldPaths{
            "/usr/share/fonts/rsms-inter-fonts/Inter-SemiBold.ttf",
            "/usr/share/fonts/truetype/inter/Inter-SemiBold.ttf",
            "/usr/share/fonts/inter/Inter-SemiBold.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Semibold.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Bold.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        };
        constexpr std::array<const char*, 8> kMonoPaths{
            "/usr/share/fonts/jetbrains-mono-fonts/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf",
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Cousine-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        };
        constexpr std::array<const char*, 7> kMonoBoldPaths{
            "/usr/share/fonts/jetbrains-mono-fonts/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/jetbrains-mono/JetBrainsMono-Bold.ttf",
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Bold.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
        };

        auto make_font_cfg = [&]() {
            ImFontConfig cfg{};
            cfg.PixelSnapH = true;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            // FreeType ignores OversampleH/V; glyphs are rasterised at the exact
            // FontRasterizerDensity-scaled size.
            cfg.RasterizerMultiply = hinting.rasterizer_multiply;
#else
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            cfg.RasterizerMultiply = 1.08f;
#endif
            return cfg;
        };

        auto try_load = [&](const std::string& path, float sz) -> ImFont* {
            std::error_code ec;
            if (std::filesystem::is_regular_file(path, ec) &&
                std::ifstream(path, std::ios::binary).good()) {
                ImFontConfig cfg = make_font_cfg();
                cfg.Flags |= ImFontFlags_NoLoadError;
                return io.Fonts->AddFontFromFileTTF(path.c_str(), sz, &cfg);
            }
            return nullptr;
        };

        // Bundled OFL fonts take precedence so the UI renders identically on
        // every host: <exe_dir>/assets/fonts, then the source tree's
        // assets/fonts, then the system font paths below.
        std::vector<std::filesystem::path> bundled_dirs;
        {
            std::error_code ec;
            const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
            if (!ec && exe.has_parent_path()) {
                bundled_dirs.push_back(exe.parent_path() / "assets" / "fonts");
            }
#ifdef VZLAB_BENCH3D_SOURCE_FONTS_DIR
            bundled_dirs.emplace_back(VZLAB_BENCH3D_SOURCE_FONTS_DIR);
#endif
        }

        auto load_first = [&](std::string_view bundled_name, const auto& paths,
                              float sz) -> ImFont* {
            for (const auto& dir : bundled_dirs) {
                if (ImFont* f = try_load((dir / bundled_name).string(), sz)) {
                    return f;
                }
            }
            for (const char* path : paths) {
                if (ImFont* f = try_load(path, sz)) {
                    return f;
                }
            }
            return nullptr;
        };

        out.sans = load_first("Inter-Regular.ttf", kSansPaths, base_px);
        out.semibold = load_first("Inter-SemiBold.ttf", kSemiboldPaths, base_px);
        out.mono = load_first("AdwaitaMono-Regular.ttf", kMonoPaths, base_px);
        out.mono_bold = load_first("AdwaitaMono-Bold.ttf", kMonoBoldPaths, base_px);
        if (out.sans != nullptr) {
            if (out.semibold == nullptr) out.semibold = out.sans;
            if (out.mono == nullptr) out.mono = out.sans;
            if (out.mono_bold == nullptr) out.mono_bold = out.mono;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            out.backend = hinting.backend;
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
