#include "bench/3d/vga_texture.hpp"

#include <SDL3/SDL_opengl.h>

namespace vzlab::bench::d3d {

void VgaTexture::upload_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool linear) {
    if (rgba == nullptr || w == 0u || h == 0u) {
        return;
    }

    if (tex_ == 0u) {
        glGenTextures(1, &tex_);
        glBindTexture(GL_TEXTURE_2D, tex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    } else {
        glBindTexture(GL_TEXTURE_2D, tex_);
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (w != w_ || h != h_) {
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_RGBA8,
            static_cast<GLsizei>(w),
            static_cast<GLsizei>(h),
            0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            rgba);
        w_ = w;
        h_ = h;
    } else {
        glTexSubImage2D(
            GL_TEXTURE_2D,
            0,
            0,
            0,
            static_cast<GLsizei>(w),
            static_cast<GLsizei>(h),
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            rgba);
    }

    const int want_filter = linear ? GL_LINEAR : GL_NEAREST;
    if (filter_ != want_filter) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, want_filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, want_filter);
        filter_ = want_filter;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
}

void VgaTexture::release() noexcept {
    if (tex_ != 0u) {
        glDeleteTextures(1, &tex_);
    }
    tex_ = 0u;
    w_ = 0u;
    h_ = 0u;
    filter_ = -1;
}

} // namespace vzlab::bench::d3d
