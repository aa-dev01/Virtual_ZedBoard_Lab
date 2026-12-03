#pragma once

#include "bench/3d/scene.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/workbench_layout.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace vzlab::bench::d3d {

struct GlRendererStats {
    uint32_t fbo_w{};
    uint32_t fbo_h{};
    uint32_t triangles{};
    uint32_t pcb_tex_res{};
    QualityTier tier{QualityTier::Gpu};
    bool pcb_baked{false};
    bool pcb_bake_done{false};
    uint64_t redraws{0};
    uint32_t msaa_samples{1u};
    bool msaa_fallback{false};
    bool id_mrt_active{false};
    uint32_t shadow_map_res{0u};
    uint64_t shadow_renders{0u};
    float max_anisotropy{1.0f};
};

class GlRenderer final {
public:
    explicit GlRenderer(bool force_software = false);
    ~GlRenderer();

    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;
    GlRenderer(GlRenderer&&) = delete;
    GlRenderer& operator=(GlRenderer&&) = delete;

    void init();
    void destroy();
    void finish_pending_bake();

    void upload_oled_gddram(
        const std::array<uint8_t, 512>& gddram,
        const std::array<float, 128 * 32>& phosphor,
        bool display_on,
        bool inverted,
        bool entire_on,
        float contrast);
    void upload_pmod_oled_gddram(const uint8_t* gddram_512);
    void upload_vga_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool linear_filter);
    void clear_vga() noexcept;
    uint32_t vga_texture_id() const noexcept;

    void set_tier_override(std::optional<QualityTier> override_tier);
    void set_backdrop_theme(ThemeId theme, LightingRig rig);
    void render(const SceneFrame& frame, uint32_t vp_w, uint32_t vp_h);

    uint32_t color_texture_id() const noexcept;
    uint32_t part_id_texture_id() const noexcept;
    bool read_rgba_pixels(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) const;
    const GlRendererStats& stats() const noexcept;
    std::string_view gl_renderer_name() const noexcept;

    static void clear_default_framebuffer(
        uint32_t win_w,
        uint32_t win_h,
        ColorRgba color = theme_tokens(ThemeId::ObsidianStudio).cyclorama_edge) noexcept;
    static bool read_default_framebuffer_rgba(
        uint32_t win_w,
        uint32_t win_h,
        std::vector<uint8_t>& out_rgba);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vzlab::bench::d3d
