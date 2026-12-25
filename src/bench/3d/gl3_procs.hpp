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

    PFNGLGENVERTEXARRAYSPROC GenVertexArrays{nullptr};
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays{nullptr};
    PFNGLBINDVERTEXARRAYPROC BindVertexArray{nullptr};
    PFNGLGENBUFFERSPROC GenBuffers{nullptr};
    PFNGLDELETEBUFFERSPROC DeleteBuffers{nullptr};
    PFNGLBINDBUFFERPROC BindBuffer{nullptr};
    PFNGLBUFFERDATAPROC BufferData{nullptr};
    PFNGLBUFFERSUBDATAPROC BufferSubData{nullptr};
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray{nullptr};
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer{nullptr};
    PFNGLVERTEXATTRIBIPOINTERPROC VertexAttribIPointer{nullptr};
    PFNGLVERTEXATTRIBDIVISORPROC VertexAttribDivisor{nullptr};
    PFNGLDRAWARRAYSINSTANCEDPROC DrawArraysInstanced{nullptr};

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

    PFNGLACTIVETEXTUREPROC ActiveTexture{nullptr};
    PFNGLGENERATEMIPMAPPROC GenerateMipmap{nullptr};
    PFNGLTEXIMAGE2DMULTISAMPLEPROC TexImage2DMultisample{nullptr};
    TexParameterfvProc TexParameterfv{nullptr};
    PFNGLGETSTRINGIPROC GetStringi{nullptr};

    template <typename Fn>
    static void load_proc(Fn& out, const char* name) {
        const SDL_FunctionPointer fp = SDL_GL_GetProcAddress(name);
        if (fp == nullptr) throw std::runtime_error(std::string("Missing required OpenGL 3.3 entry point: ") + name);
        out = reinterpret_cast<Fn>(fp);
    }

    void load() {
#define VZ_GL_LOAD(fn) load_proc(fn, "gl" #fn)
        VZ_GL_LOAD(CreateShader); VZ_GL_LOAD(ShaderSource); VZ_GL_LOAD(CompileShader);
        VZ_GL_LOAD(GetShaderiv); VZ_GL_LOAD(GetShaderInfoLog); VZ_GL_LOAD(DeleteShader);
        VZ_GL_LOAD(CreateProgram); VZ_GL_LOAD(AttachShader); VZ_GL_LOAD(LinkProgram);
        VZ_GL_LOAD(GetProgramiv); VZ_GL_LOAD(GetProgramInfoLog); VZ_GL_LOAD(DeleteProgram);
        VZ_GL_LOAD(UseProgram); VZ_GL_LOAD(GetUniformLocation);
        VZ_GL_LOAD(Uniform1i); VZ_GL_LOAD(Uniform1ui); VZ_GL_LOAD(Uniform1f);
        VZ_GL_LOAD(Uniform2f); VZ_GL_LOAD(Uniform3f); VZ_GL_LOAD(Uniform3fv);
        VZ_GL_LOAD(Uniform4f); VZ_GL_LOAD(Uniform4fv); VZ_GL_LOAD(UniformMatrix4fv);
        VZ_GL_LOAD(GenVertexArrays); VZ_GL_LOAD(DeleteVertexArrays); VZ_GL_LOAD(BindVertexArray);
        VZ_GL_LOAD(GenBuffers); VZ_GL_LOAD(DeleteBuffers); VZ_GL_LOAD(BindBuffer);
        VZ_GL_LOAD(BufferData); VZ_GL_LOAD(BufferSubData);
        VZ_GL_LOAD(EnableVertexAttribArray); VZ_GL_LOAD(VertexAttribPointer); VZ_GL_LOAD(VertexAttribIPointer);
        VZ_GL_LOAD(VertexAttribDivisor); VZ_GL_LOAD(DrawArraysInstanced);
        VZ_GL_LOAD(GenFramebuffers); VZ_GL_LOAD(DeleteFramebuffers); VZ_GL_LOAD(BindFramebuffer);
        VZ_GL_LOAD(FramebufferTexture2D); VZ_GL_LOAD(GenRenderbuffers); VZ_GL_LOAD(DeleteRenderbuffers);
        VZ_GL_LOAD(BindRenderbuffer); VZ_GL_LOAD(RenderbufferStorage); VZ_GL_LOAD(RenderbufferStorageMultisample);
        VZ_GL_LOAD(FramebufferRenderbuffer); VZ_GL_LOAD(CheckFramebufferStatus); VZ_GL_LOAD(BlitFramebuffer);
        VZ_GL_LOAD(DrawBuffers); VZ_GL_LOAD(ClearBufferfv); VZ_GL_LOAD(ClearBufferuiv);
        VZ_GL_LOAD(ActiveTexture); VZ_GL_LOAD(GenerateMipmap); VZ_GL_LOAD(TexImage2DMultisample);
        VZ_GL_LOAD(GetStringi);
#undef VZ_GL_LOAD
        if (const SDL_FunctionPointer fp = SDL_GL_GetProcAddress("glTexParameterfv"); fp != nullptr)
            TexParameterfv = reinterpret_cast<TexParameterfvProc>(fp);
        else
            TexParameterfv = &::glTexParameterfv;
    }

    bool has_extension(const char* ext_name) const noexcept {
        if (GetStringi == nullptr || ext_name == nullptr) return false;
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const GLubyte* raw = GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i));
            if (raw != nullptr && std::strcmp(reinterpret_cast<const char*>(raw), ext_name) == 0) return true;
        }
        return false;
    }

    float query_max_anisotropy(float cap = 16.0f) const noexcept {
        if (!has_extension("GL_EXT_texture_filter_anisotropic") && !has_extension("GL_ARB_texture_filter_anisotropic"))
            return 1.0f;
        GLfloat max_aniso = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &max_aniso);
        return std::clamp(static_cast<float>(max_aniso), 1.0f, std::max(1.0f, cap));
    }
};

} // namespace vzlab::bench::d3d
