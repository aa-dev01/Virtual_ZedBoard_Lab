#include "app.hpp"
#include "cli.hpp"
#include "fonts.hpp"

#include "bench/3d/display_metrics.hpp"
#include "bench/3d/gl_renderer.hpp"
#include "bench/3d/theme.hpp"
#include "bench/launch_report.hpp"
#include "ui_widgets.hpp"

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

uint64_t display_frame_ns(SDL_Window* window) {
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    const float hz = (m && m->refresh_rate >= 24.0f) ? m->refresh_rate : 60.0f;
    return static_cast<uint64_t>(1e9 / static_cast<double>(hz));
}

bool check_quit_event(const SDL_Event& ev, SDL_Window* win, std::string& reason) {
    if (ev.type == SDL_EVENT_QUIT) { reason = "quit"; return true; }
    if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && ev.window.windowID == SDL_GetWindowID(win)) {
        reason = "window-close"; return true;
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    using namespace vzlab::bench3d_app;
    using namespace vzlab::bench::d3d;

    try {
        Bench3dOptions opts = parse_cli(argc, argv);
        const bool is_smoke = !opts.smoke_out.empty();
        const bool is_window_out = !opts.window_out.empty();
        const bool is_screenshot = !opts.screenshot_out.empty();
        const bool is_capture = is_smoke || is_window_out || is_screenshot;
        const bool is_launch_report = !opts.launch_report.empty() && !opts.display_probe;

        struct Cleanup {
            SDL_Window* win{nullptr};
            SDL_GLContext gl{nullptr};
            bool imgui_ctx{false}, imgui_sdl{false}, imgui_gl{false}, sdl{false};
            ~Cleanup() {
                if (imgui_gl) ImGui_ImplOpenGL3_Shutdown();
                if (imgui_sdl) ImGui_ImplSDL3_Shutdown();
                if (imgui_ctx) ImGui::DestroyContext();
                if (gl) SDL_GL_DestroyContext(gl);
                if (win) SDL_DestroyWindow(win);
                if (sdl) SDL_Quit();
            }
        } cleanup{};

        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        cleanup.sdl = true;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        SDL_WindowFlags win_flags = is_capture ? (SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN)
                                               : (SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
        if (!is_capture && !opts.deterministic) win_flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;

        const std::string title = !opts.profile_label.empty()
            ? ("Virtual ZedBoard Lab / " + opts.profile_label)
            : std::string("Virtual ZedBoard Lab \xE2\x80\x94 3D Studio Workbench");

        if (!is_capture && !opts.size_explicit) {
            SDL_Rect u{};
            if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &u) && u.w > 0 && u.h > 0) {
                opts.window_width = std::clamp(u.w * 9 / 10, std::min(960, u.w), 2400);
                opts.window_height = std::clamp(u.h * 9 / 10, std::min(620, u.h), 1500);
            }
        }

        SDL_Window* window = SDL_CreateWindow(title.c_str(), opts.window_width, opts.window_height, win_flags);
        if (!window) throw std::runtime_error(SDL_GetError());
        cleanup.win = window;
        if (!is_capture) SDL_SetWindowMinimumSize(window, 960, 620);
        if (!opts.launch_report.empty()) {
            SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
            if (!SDL_ShowWindow(window)) throw std::runtime_error(SDL_GetError());
        }

        SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
        if (!gl_ctx) throw std::runtime_error(SDL_GetError());
        cleanup.gl = gl_ctx;
        if (!SDL_GL_MakeCurrent(window, gl_ctx)) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetSwapInterval(is_capture ? 0 : 1);
        int swap_interval = 0;
        const bool vsync_on = !is_capture && SDL_GL_GetSwapInterval(&swap_interval) && swap_interval != 0;

        const DisplayMetrics dm = derive_display_metrics(
            SDL_GetWindowDisplayScale(window), SDL_GetWindowPixelDensity(window), 1.0f, opts.deterministic);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        cleanup.imgui_ctx = true;
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        const StudioFonts fonts = load_studio_fonts(dm.ui_scale, opts.builtin_font);
        ui::apply_studio_theme(theme_tokens(opts.initial_theme), dm.ui_scale);
        if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_ctx)) throw std::runtime_error("ImGui SDL3 initialization failed");
        cleanup.imgui_sdl = true;
        if (!ImGui_ImplOpenGL3_Init("#version 330 core")) throw std::runtime_error("ImGui OpenGL3 initialization failed");
        cleanup.imgui_gl = true;

        if (opts.display_probe) {
            uint64_t rendered = 0u;
            const uint64_t deadline = SDL_GetTicksNS() + 5'000'000'000ULL;
            std::string dummy_reason;
            for (bool running = true; running;) {
                const uint64_t t0 = SDL_GetTicksNS();
                for (SDL_Event ev{}; SDL_PollEvent(&ev);) {
                    ImGui_ImplSDL3_ProcessEvent(&ev);
                    if (check_quit_event(ev, window, dummy_reason)) running = false;
                }
                if (!running) break;
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplSDL3_NewFrame();
                ImGui::NewFrame();
                ImGui::Begin("Display probe");
                ImGui::TextUnformatted("Rendering probe only; no simulation connection. A frame is not desktop visibility proof.");
                ImGui::End();
                ImGui::Render();
                int ww = 0, wh = 0;
                if (!SDL_GetWindowSizeInPixels(window, &ww, &wh)) throw std::runtime_error(SDL_GetError());
                GlRenderer::clear_default_framebuffer(static_cast<uint32_t>(std::max(1, ww)), static_cast<uint32_t>(std::max(1, wh)),
                                                      theme_tokens(opts.initial_theme).cyclorama_edge);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                if (!SDL_GL_SwapWindow(window)) throw std::runtime_error(SDL_GetError());
                if (ww > 0 && wh > 0 && (++rendered == 1u || rendered == 3u)) {
                    vzlab::bench::window_report(opts.launch_report, window, rendered, false, false, true);
                }
                if (rendered >= 3u || SDL_GetTicksNS() >= deadline) running = false;
                else if (const uint64_t el = SDL_GetTicksNS() - t0; el < 16'000'000ULL) SDL_DelayNS(16'000'000ULL - el);
            }
            if (rendered < 3u) {
                std::fprintf(stderr, "vzlab-bench-3d: display probe exited after %u/3 frames\n", static_cast<unsigned>(rendered));
                return 1;
            }
            return 0;
        }

        Bench3dApp app(opts);
        app.set_fonts(fonts);
        app.init_gl();
        struct GlGuard { Bench3dApp& a; ~GlGuard() { a.shutdown_gl(); } } gl_guard{app};

        bool running = true, needs_redraw = true, reported_confirmed = false;
        bool smoke_written = !is_smoke, window_written = !is_window_out, screenshot_written = !is_screenshot;
        const bool wait_live = (is_window_out || is_screenshot) && opts.socket_explicit && !opts.demo_mode;
        const uint64_t t_start = SDL_GetTicksNS();
        uint64_t frame_idx = 0u, rendered = 0u, live_ready_frames = 0u, warmup = is_capture ? 4u : 3u;
        uint64_t prev_ns = t_start, last_report_ns = 0u, last_input_ns = t_start;
        std::string close_reason = "quit";

        while (running) {
            auto process_event = [&](const SDL_Event& ev) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
                app.handle_sdl_event(ev);
                if (check_quit_event(ev, window, close_reason)) running = false;
                needs_redraw = true;
                last_input_ns = SDL_GetTicksNS();
            };
            SDL_Event ev{};
            if (!is_capture && !needs_redraw && warmup == 0u && !app.wants_redraw()) {
                if (SDL_WaitEventTimeout(&ev, app.needs_active_poll() ? 16 : 100)) process_event(ev);
            }
            while (SDL_PollEvent(&ev)) process_event(ev);
            if (!running) break;

            const uint64_t frame_t0 = SDL_GetTicksNS();
            const float dt_s = opts.deterministic
                ? (1.0f / 60.0f)
                : std::clamp(static_cast<float>(frame_t0 - prev_ns) * 1e-9f, 1e-4f, 0.1f);
            prev_ns = frame_t0;

            if (app.tick(dt_s)) needs_redraw = true;
            if (app.quit_requested()) { running = false; close_reason = "project-opened"; break; }
            if ((is_window_out || is_screenshot) && app.workspace_preload_failed()) {
                std::fprintf(stderr, "vzlab-bench-3d: workspace preload failed: %s\n", app.workspace_status().c_str());
                return 1;
            }
            const bool vis_now = app.visibility_confirmed();
            if (is_launch_report && (rendered == 0u || (vis_now && !reported_confirmed) || (frame_t0 - last_report_ns >= 1'000'000'000ULL))) {
                needs_redraw = true;
            }
            if (!is_capture && !needs_redraw && warmup == 0u && !app.wants_redraw()) continue;

            const bool live_ok = !wait_live || app.is_live_ready();
            if (wait_live) live_ready_frames = live_ok ? (live_ready_frames + 1u) : 0u;

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            app.render_frame(window, dt_s, is_capture && frame_idx == 2u);
            ImGui::Render();

            int ww = 0, wh = 0;
            SDL_GetWindowSizeInPixels(window, &ww, &wh);
            const uint32_t uw = static_cast<uint32_t>(std::max(1, ww));
            const uint32_t uh = static_cast<uint32_t>(std::max(1, wh));
            GlRenderer::clear_default_framebuffer(uw, uh, theme_tokens(app.active_theme()).cyclorama_edge);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            if ((!window_written || !screenshot_written) && frame_idx >= 3u) {
                if (!wait_live || (live_ok && live_ready_frames >= 12u)) {
                    if (!window_written && !app.write_window_artifacts(opts.window_out, uw, uh))
                        throw std::runtime_error("Failed to write --window-out verification artifacts");
                    window_written = true;
                    if (!screenshot_written) {
                        std::string err;
                        if (!app.write_screenshot_png(opts.screenshot_out, uw, uh, err))
                            throw std::runtime_error("Failed to write --screenshot PNG: " + err);
                        screenshot_written = true;
                    }
                } else if ((SDL_GetTicksNS() - t_start) >= 10'000'000'000ULL) {
                    throw std::runtime_error("Timed out waiting for settled worker snapshot before capture: " + app.describe_live_not_ready_reason());
                }
            }

            if (!is_capture) {
                if (!SDL_GL_SwapWindow(window)) throw std::runtime_error(SDL_GetError());
                if (ww > 0 && wh > 0) {
                    ++rendered;
                    const bool vis_after = app.visibility_confirmed();
                    if (is_launch_report && (rendered == 1u || (vis_after && !reported_confirmed) || (frame_t0 - last_report_ns >= 1'000'000'000ULL))) {
                        vzlab::bench::window_report(opts.launch_report, window, rendered, vis_after, false, false);
                        reported_confirmed = vis_after;
                        last_report_ns = frame_t0;
                    }
                }
            }

            ++frame_idx;
            if (warmup > 0u) --warmup;
            if (!smoke_written && frame_idx >= 3u) {
                if (!app.write_smoke_artifacts(opts.smoke_out)) throw std::runtime_error("Failed to write --smoke-out verification artifacts");
                smoke_written = true;
            }
            if (is_capture) {
                if (smoke_written && window_written && screenshot_written) running = false;
                else if ((!window_written || !screenshot_written) && wait_live && frame_idx >= 3u && !live_ok) SDL_DelayNS(5'000'000ULL);
            }

            needs_redraw = app.wants_redraw();
            if (!is_capture && needs_redraw) {
                const uint64_t now_ns = SDL_GetTicksNS(), el = now_ns - frame_t0;
                const bool interactive = (now_ns - last_input_ns < 700'000'000ULL) || app.camera_moving();
                const uint64_t budget = interactive ? display_frame_ns(window) : 16'000'000ULL;
                const bool paced = interactive && vsync_on && el * 2u >= budget;
                if (!paced && el < budget) SDL_DelayNS(budget - el);
            }
        }

        if (is_launch_report) {
            vzlab::bench::window_report(opts.launch_report, window, rendered, app.visibility_confirmed(), true, false, close_reason);
        }
        return 0;
    } catch (const CliUsageError& e) {
        std::cerr << "vzlab-bench-3d: " << e.what() << '\n';
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-bench-3d: " << e.what() << '\n';
        return 1;
    }
}
