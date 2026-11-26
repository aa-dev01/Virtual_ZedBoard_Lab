#pragma once

struct ImFont;

namespace vzlab::bench3d_app {

struct StudioFonts {
    ImFont* sans{nullptr};
    ImFont* semibold{nullptr};
    ImFont* mono{nullptr};
    ImFont* mono_bold{nullptr};
    const char* backend{"builtin"};
};

StudioFonts load_studio_fonts(float dpi_scale, bool builtin_font);

} // namespace vzlab::bench3d_app
