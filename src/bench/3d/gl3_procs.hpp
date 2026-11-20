#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <stdexcept>
#include <string>

namespace vzlab::bench::d3d {

struct Gl3Procs {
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

    // Framebuffers & Renderbuffers (MSAA + Resolve)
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

    // Textures
    PFNGLACTIVETEXTUREPROC ActiveTexture{nullptr};
    PFNGLGENERATEMIPMAPPROC GenerateMipmap{nullptr};
    PFNGLTEXIMAGE2DMULTISAMPLEPROC TexImage2DMultisample{nullptr};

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

        load_proc(ActiveTexture, "glActiveTexture");
        load_proc(GenerateMipmap, "glGenerateMipmap");
        load_proc(TexImage2DMultisample, "glTexImage2DMultisample");
    }
};

} // namespace vzlab::bench::d3d
