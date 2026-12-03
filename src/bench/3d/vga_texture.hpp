#pragma once

#include <cstdint>

namespace vzlab::bench::d3d {

class VgaTexture final {
public:
    VgaTexture() = default;
    ~VgaTexture() = default;

    VgaTexture(const VgaTexture&) = delete;
    VgaTexture& operator=(const VgaTexture&) = delete;

    void upload_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool linear);
    void release() noexcept;

    uint32_t id() const noexcept { return tex_; }
    uint32_t width() const noexcept { return w_; }
    uint32_t height() const noexcept { return h_; }

private:
    uint32_t tex_{0u};
    uint32_t w_{0u};
    uint32_t h_{0u};
    int filter_{-1};
};

} // namespace vzlab::bench::d3d
