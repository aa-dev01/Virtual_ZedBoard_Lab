#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
#ifndef GL_MAX_COLOR_TEXTURE_SAMPLES
#define GL_MAX_COLOR_TEXTURE_SAMPLES 0x910E
#endif
#ifndef GL_MAX_DEPTH_TEXTURE_SAMPLES
#define GL_MAX_DEPTH_TEXTURE_SAMPLES 0x910F
#endif
#ifndef GL_MAX_INTEGER_SAMPLES
#define GL_MAX_INTEGER_SAMPLES 0x9110
#endif

#define VZ_GL3_PROCS(X) \
    X(CREATESHADER, CreateShader) X(SHADERSOURCE, ShaderSource) X(COMPILESHADER, CompileShader) \
    X(GETSHADERIV, GetShaderiv) X(GETSHADERINFOLOG, GetShaderInfoLog) X(DELETESHADER, DeleteShader) \
    X(CREATEPROGRAM, CreateProgram) X(ATTACHSHADER, AttachShader) X(LINKPROGRAM, LinkProgram) \
    X(GETPROGRAMIV, GetProgramiv) X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(DELETEPROGRAM, DeleteProgram) \
    X(USEPROGRAM, UseProgram) X(GETUNIFORMLOCATION, GetUniformLocation) \
    X(UNIFORM1I, Uniform1i) X(UNIFORM1UI, Uniform1ui) X(UNIFORM1F, Uniform1f) X(UNIFORM2F, Uniform2f) \
    X(UNIFORM3F, Uniform3f) X(UNIFORM3FV, Uniform3fv) X(UNIFORM4F, Uniform4f) X(UNIFORM4FV, Uniform4fv) \
    X(UNIFORMMATRIX4FV, UniformMatrix4fv) \
    X(GENVERTEXARRAYS, GenVertexArrays) X(DELETEVERTEXARRAYS, DeleteVertexArrays) X(BINDVERTEXARRAY, BindVertexArray) \
    X(GENBUFFERS, GenBuffers) X(DELETEBUFFERS, DeleteBuffers) X(BINDBUFFER, BindBuffer) \
    X(BUFFERDATA, BufferData) X(BUFFERSUBDATA, BufferSubData) X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) \
    X(VERTEXATTRIBPOINTER, VertexAttribPointer) X(VERTEXATTRIBIPOINTER, VertexAttribIPointer) \
    X(VERTEXATTRIBDIVISOR, VertexAttribDivisor) X(DRAWARRAYSINSTANCED, DrawArraysInstanced) \
    X(GENFRAMEBUFFERS, GenFramebuffers) X(DELETEFRAMEBUFFERS, DeleteFramebuffers) X(BINDFRAMEBUFFER, BindFramebuffer) \
    X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) X(GENRENDERBUFFERS, GenRenderbuffers) \
    X(DELETERENDERBUFFERS, DeleteRenderbuffers) X(BINDRENDERBUFFER, BindRenderbuffer) \
    X(RENDERBUFFERSTORAGE, RenderbufferStorage) X(RENDERBUFFERSTORAGEMULTISAMPLE, RenderbufferStorageMultisample) \
    X(FRAMEBUFFERRENDERBUFFER, FramebufferRenderbuffer) X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) \
    X(BLITFRAMEBUFFER, BlitFramebuffer) X(DRAWBUFFERS, DrawBuffers) X(CLEARBUFFERFV, ClearBufferfv) \
    X(CLEARBUFFERUIV, ClearBufferuiv) X(ACTIVETEXTURE, ActiveTexture) X(GENERATEMIPMAP, GenerateMipmap) \
    X(TEXIMAGE2DMULTISAMPLE, TexImage2DMultisample) X(GETSTRINGI, GetStringi)

namespace vzlab::bench::d3d {

struct Gl3Procs {
    using TexParameterfvProc = void(APIENTRYP)(GLenum, GLenum, const GLfloat*);
#define VZ_DECL(T, N) PFNGL##T##PROC N{nullptr};
    VZ_GL3_PROCS(VZ_DECL)
#undef VZ_DECL
    TexParameterfvProc TexParameterfv{nullptr};

    template <typename Fn>
    static void load_proc(Fn& out, const char* name) {
        const SDL_FunctionPointer fp = SDL_GL_GetProcAddress(name);
        if (!fp) throw std::runtime_error(std::string("Missing OpenGL 3.3 proc: ") + name);
        out = reinterpret_cast<Fn>(fp);
    }
    void load() {
#define VZ_LOAD(T, N) load_proc(N, "gl" #N);
        VZ_GL3_PROCS(VZ_LOAD)
#undef VZ_LOAD
        const SDL_FunctionPointer fp = SDL_GL_GetProcAddress("glTexParameterfv");
        TexParameterfv = fp ? reinterpret_cast<TexParameterfvProc>(fp) : &::glTexParameterfv;
    }
    bool has_extension(const char* ext) const noexcept {
        if (!GetStringi || !ext) return false;
        GLint n = 0; glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; ++i)
            if (const GLubyte* s = GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)); s && std::strcmp(reinterpret_cast<const char*>(s), ext) == 0) return true;
        return false;
    }
    float query_max_anisotropy(float cap = 16.0f) const noexcept {
        if (!has_extension("GL_EXT_texture_filter_anisotropic") && !has_extension("GL_ARB_texture_filter_anisotropic")) return 1.0f;
        GLfloat m = 1.0f; glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m);
        return std::clamp(static_cast<float>(m), 1.0f, std::max(1.0f, cap));
    }
};

} // namespace vzlab::bench::d3d
#undef VZ_GL3_PROCS
