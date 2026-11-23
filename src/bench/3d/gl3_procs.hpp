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

namespace vzlab::bench::d3d {

struct Gl3Procs {
    using TexParameterfvProc = void(APIENTRYP)(GLenum, GLenum, const GLfloat*);

    // Shaders & Programs
    PFNGLCREATESHADERPROC CreateShader{nullptr};
    PFNGLSHADERSOURCEPROC ShaderSource{nullptr};
    PFNGLCOMPILESHADERPROC CompileShader{nullptr};
    PFNGLGETSHADERIVPROC GetShaderiv{nullptr};
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog{nullptr};
    PFNGLDELETESHADERPROC DeleteShader{nullptr};
    PFNGLCREATEPROGRAMPROC CreateProgram{nullptr};
    PFNGLATTACHSHADERPROC AttachShader{nullptr};
    PFNGLLINKPROGRAMPROC LinkProgram{nullptr};
    PFNGLGETPROGRAMIVPROC GetProgramiv{nullptr};
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog{nullptr};
    PFNGLDELETEPROGRAMPROC DeleteProgram{nullptr};
    PFNGLUSEPROGRAMPROC UseProgram{nullptr};
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation{nullptr};
    PFNGLUNIFORM1IPROC Uniform1i{nullptr};
    PFNGLUNIFORM1UIPROC Uniform1ui{nullptr};
    PFNGLUNIFORM1FPROC Uniform1f{nullptr};
    PFNGLUNIFORM2FPROC Uniform2f{nullptr};
    PFNGLUNIFORM3FPROC Uniform3f{nullptr};
    PFNGLUNIFORM3FVPROC Uniform3fv{nullptr};
    PFNGLUNIFORM4FPROC Uniform4f{nullptr};
    PFNGLUNIFORM4FVPROC Uniform4fv{nullptr};
    PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv{nullptr};

    // Buffers & VAOs
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays{nullptr};
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays{nullptr};
    PFNGLBINDVERTEXARRAYPROC BindVertexArray{nullptr};
    PFNGLGENBUFFERSPROC GenBuffers{nullptr};
    PFNGLDELETEBUFFERSPROC DeleteBuffers{nullptr};
    PFNGLBINDBUFFERPROC BindBuffer{nullptr};
    PFNGLBUFFERDATAPROC BufferData{nullptr};
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray{nullptr};
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer{nullptr};
    PFNGLVERTEXATTRIBIPOINTERPROC VertexAttribIPointer{nullptr};

    // Framebuffers, MRT & Renderbuffers
    PFNGLGENFRAMEBUFFERSPROC GenFramebuffers{nullptr};
    PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers{nullptr};
    PFNGLBINDFRAMEBUFFERPROC BindFramebuffer{nullptr};
    PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D{nullptr};
    PFNGLGENRENDERBUFFERSPROC GenRenderbuffers{nullptr};
    PFNGLDELETERENDERBUFFERSPROC DeleteRenderbuffers{nullptr};
    PFNGLBINDRENDERBUFFERPROC BindRenderbuffer{nullptr};
    PFNGLRENDERBUFFERSTORAGEPROC RenderbufferStorage{nullptr};
    PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC RenderbufferStorageMultisample{nullptr};
    PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer{nullptr};
    PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus{nullptr};
    PFNGLBLITFRAMEBUFFERPROC BlitFramebuffer{nullptr};
    PFNGLDRAWBUFFERSPROC DrawBuffers{nullptr};
    PFNGLCLEARBUFFERFVPROC ClearBufferfv{nullptr};
    PFNGLCLEARBUFFERUIVPROC ClearBufferuiv{nullptr};

    // Textures & Extensions
    PFNGLACTIVETEXTUREPROC ActiveTexture{nullptr};
    PFNGLGENERATEMIPMAPPROC GenerateMipmap{nullptr};
    PFNGLTEXIMAGE2DMULTISAMPLEPROC TexImage2DMultisample{nullptr};
    TexParameterfvProc TexParameterfv{nullptr};
    PFNGLGETSTRINGIPROC GetStringi{nullptr};

    template <typename Fn>
    static void load_proc(Fn& out, const char* name) {
        const SDL_FunctionPointer fp = SDL_GL_GetProcAddress(name);
        if (fp == nullptr) {
            throw std::runtime_error(std::string("Missing required OpenGL 3.3 entry point: ") + name);
        }
        out = reinterpret_cast<Fn>(fp);
    }

    void load() {
        load_proc(CreateShader, "glCreateShader");
        load_proc(ShaderSource, "glShaderSource");
        load_proc(CompileShader, "glCompileShader");
        load_proc(GetShaderiv, "glGetShaderiv");
        load_proc(GetShaderInfoLog, "glGetShaderInfoLog");
        load_proc(DeleteShader, "glDeleteShader");
        load_proc(CreateProgram, "glCreateProgram");
        load_proc(AttachShader, "glAttachShader");
        load_proc(LinkProgram, "glLinkProgram");
        load_proc(GetProgramiv, "glGetProgramiv");
        load_proc(GetProgramInfoLog, "glGetProgramInfoLog");
        load_proc(DeleteProgram, "glDeleteProgram");
        load_proc(UseProgram, "glUseProgram");
        load_proc(GetUniformLocation, "glGetUniformLocation");
        load_proc(Uniform1i, "glUniform1i");
        load_proc(Uniform1ui, "glUniform1ui");
        load_proc(Uniform1f, "glUniform1f");
        load_proc(Uniform2f, "glUniform2f");
        load_proc(Uniform3f, "glUniform3f");
        load_proc(Uniform3fv, "glUniform3fv");
        load_proc(Uniform4f, "glUniform4f");
        load_proc(Uniform4fv, "glUniform4fv");
        load_proc(UniformMatrix4fv, "glUniformMatrix4fv");

        load_proc(GenVertexArrays, "glGenVertexArrays");
        load_proc(DeleteVertexArrays, "glDeleteVertexArrays");
        load_proc(BindVertexArray, "glBindVertexArray");
        load_proc(GenBuffers, "glGenBuffers");
        load_proc(DeleteBuffers, "glDeleteBuffers");
        load_proc(BindBuffer, "glBindBuffer");
        load_proc(BufferData, "glBufferData");
        load_proc(EnableVertexAttribArray, "glEnableVertexAttribArray");
        load_proc(VertexAttribPointer, "glVertexAttribPointer");
        load_proc(VertexAttribIPointer, "glVertexAttribIPointer");

        load_proc(GenFramebuffers, "glGenFramebuffers");
        load_proc(DeleteFramebuffers, "glDeleteFramebuffers");
        load_proc(BindFramebuffer, "glBindFramebuffer");
        load_proc(FramebufferTexture2D, "glFramebufferTexture2D");
        load_proc(GenRenderbuffers, "glGenRenderbuffers");
        load_proc(DeleteRenderbuffers, "glDeleteRenderbuffers");
        load_proc(BindRenderbuffer, "glBindRenderbuffer");
        load_proc(RenderbufferStorage, "glRenderbufferStorage");
        load_proc(RenderbufferStorageMultisample, "glRenderbufferStorageMultisample");
        load_proc(FramebufferRenderbuffer, "glFramebufferRenderbuffer");
        load_proc(CheckFramebufferStatus, "glCheckFramebufferStatus");
        load_proc(BlitFramebuffer, "glBlitFramebuffer");
        load_proc(DrawBuffers, "glDrawBuffers");
        load_proc(ClearBufferfv, "glClearBufferfv");
        load_proc(ClearBufferuiv, "glClearBufferuiv");

        load_proc(ActiveTexture, "glActiveTexture");
        load_proc(GenerateMipmap, "glGenerateMipmap");
        load_proc(TexImage2DMultisample, "glTexImage2DMultisample");
        if (const SDL_FunctionPointer fp = SDL_GL_GetProcAddress("glTexParameterfv"); fp != nullptr) {
            TexParameterfv = reinterpret_cast<TexParameterfvProc>(fp);
        } else {
            TexParameterfv = &::glTexParameterfv;
        }
        load_proc(GetStringi, "glGetStringi");
    }

    bool has_extension(const char* ext_name) const noexcept {
        if (GetStringi == nullptr || ext_name == nullptr) {
            return false;
        }
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const GLubyte* raw = GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
            if (raw != nullptr && std::strcmp(reinterpret_cast<const char*>(raw), ext_name) == 0) {
                return true;
            }
        }
        return false;
    }

    float query_max_anisotropy(float cap = 16.0f) const noexcept {
        if (!has_extension("GL_EXT_texture_filter_anisotropic") &&
            !has_extension("GL_ARB_texture_filter_anisotropic")) {
            return 1.0f;
        }
        GLfloat max_aniso = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &max_aniso);
        return std::clamp(static_cast<float>(max_aniso), 1.0f, std::max(1.0f, cap));
    }
};

} // namespace vzlab::bench::d3d
