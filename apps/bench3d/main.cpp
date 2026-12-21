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

// One refresh period of the display the window is on (60 Hz when SDL does not know).
uint64_t display_frame_ns(SDL_Window* window) {
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    const float hz = (mode != nullptr && mode->refresh_rate >= 24.0f) ? mode->refresh_rate : 60.0f;
    return static_cast<uint64_t>(1e9 / static_cast<double>(hz));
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

        struct CleanupGuard {
            SDL_Window* window{nullptr};
            SDL_GLContext gl_ctx{nullptr};
            bool imgui_ctx{false};
            bool imgui_sdl3{false};
            bool imgui_gl3{false};
            bool sdl_init{false};

            ~CleanupGuard() {
                if (imgui_gl3) {
                    ImGui_ImplOpenGL3_Shutdown();
                }
                if (imgui_sdl3) {
                    ImGui_ImplSDL3_Shutdown();
                }
                if (imgui_ctx) {
                    ImGui::DestroyContext();
                }
                if (gl_ctx != nullptr) {
                    SDL_GL_DestroyContext(gl_ctx);
                }
                if (window != nullptr) {
                    SDL_DestroyWindow(window);
                }
                if (sdl_init) {
                    SDL_Quit();
                }
            }
        } cleanup{};

        if (!SDL_Init(SDL_INIT_VIDEO)) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.sdl_init = true;

        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        // Native HiDPI framebuffer for interactive windows and --display-probe only.
        // Captures (--screenshot/--window-out/--smoke-out) and --deterministic keep a
        // 1x framebuffer so golden 1440x900 capture contracts stay byte-stable.
        const bool high_pixel_density = !is_capture && !opts.deterministic;
        SDL_WindowFlags win_flags = is_capture
            ? (SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN)
            : (SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
        if (high_pixel_density) {
            win_flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
        }

        const std::string title = !opts.profile_label.empty()
            ? ("Virtual ZedBoard Lab / " + opts.profile_label)
            : std::string("Virtual ZedBoard Lab \xE2\x80\x94 3D Studio Workbench");

        if (!is_capture && !opts.size_explicit) {
            // Open large on the current desktop instead of at a fixed laptop-era size.
            SDL_Rect usable{};
            if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable) && usable.w > 0 && usable.h > 0) {
                opts.window_width = std::clamp(usable.w * 9 / 10, std::min(960, usable.w), 2400);
                opts.window_height = std::clamp(usable.h * 9 / 10, std::min(620, usable.h), 1500);
            }
        }

        SDL_Window* window = SDL_CreateWindow(
            title.c_str(),
            opts.window_width, opts.window_height, win_flags);
        if (window == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.window = window;
        if (!is_capture) {
            SDL_SetWindowMinimumSize(window, 960, 620);
        }
        if (!opts.launch_report.empty()) {
            SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
            if (!SDL_ShowWindow(window)) {
                throw std::runtime_error(SDL_GetError());
            }
        }

        SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
        if (gl_ctx == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.gl_ctx = gl_ctx;
        if (!SDL_GL_MakeCurrent(window, gl_ctx)) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SetSwapInterval(is_capture ? 0 : 1);
        int swap_interval = 0;
        const bool vsync_on = !is_capture && SDL_GL_GetSwapInterval(&swap_interval) && swap_interval != 0;

        const DisplayMetrics dm = derive_display_metrics(
            SDL_GetWindowDisplayScale(window),
            SDL_GetWindowPixelDensity(window),
            1.0f,
            opts.deterministic);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        cleanup.imgui_ctx = true;
        ImGuiIO& imgui_io = ImGui::GetIO();
        imgui_io.IniFilename = nullptr;
        imgui_io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        const StudioFonts fonts = load_studio_fonts(dm.ui_scale, opts.builtin_font);
        ui::apply_studio_theme(theme_tokens(opts.initial_theme), dm.ui_scale);

        if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_ctx)) {
            throw std::runtime_error("ImGui SDL3 initialization failed");
        }
        cleanup.imgui_sdl3 = true;
        if (!ImGui_ImplOpenGL3_Init("#version 330 core")) {
            throw std::runtime_error("ImGui OpenGL3 initialization failed");
        }
        cleanup.imgui_gl3 = true;

        if (opts.display_probe) {
            bool probe_running = true;
            uint64_t rendered = 0u;
            const uint64_t probe_deadline_ns = SDL_GetTicksNS() + 5'000'000'000ULL;
            while (probe_running) {
                const uint64_t frame_start_ns = SDL_GetTicksNS();
                SDL_Event ev{};
                while (SDL_PollEvent(&ev)) {
                    ImGui_ImplSDL3_ProcessEvent(&ev);
                    if (ev.type == SDL_EVENT_QUIT ||
                        (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                         ev.window.windowID == SDL_GetWindowID(window))) {
                        probe_running = false;
                    }
                }
                if (!probe_running) {
                    break;
                }

                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplSDL3_NewFrame();
                ImGui::NewFrame();
                ImGui::Begin("Display probe");
                ImGui::TextUnformatted(
                    "Rendering probe only; no simulation connection. A frame is not desktop visibility proof.");
                ImGui::End();
                ImGui::Render();

                int win_w = 0;
                int win_h = 0;
                if (!SDL_GetWindowSizeInPixels(window, &win_w, &win_h)) {
                    throw std::runtime_error(SDL_GetError());
                }
                const uint32_t uw = static_cast<uint32_t>(std::max(1, win_w));
                const uint32_t uh = static_cast<uint32_t>(std::max(1, win_h));
                GlRenderer::clear_default_framebuffer(uw, uh, theme_tokens(opts.initial_theme).cyclorama_edge);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                if (!SDL_GL_SwapWindow(window)) {
                    throw std::runtime_error(SDL_GetError());
                }
                if (win_w > 0 && win_h > 0) {
                    ++rendered;
                    if (rendered == 1u || rendered == 3u) {
                        vzlab::bench::window_report(opts.launch_report, window, rendered, false, false, true);
                    }
                }
                if (rendered >= 3u) {
                    probe_running = false;
                } else if (SDL_GetTicksNS() >= probe_deadline_ns) {
                    probe_running = false;
                } else {
                    const uint64_t elapsed_ns = SDL_GetTicksNS() - frame_start_ns;
                    if (elapsed_ns < 16'000'000ULL) {
                        SDL_DelayNS(16'000'000ULL - elapsed_ns);
                    }
                }
            }
            if (rendered < 3u) {
                std::fprintf(
                    stderr,
                    "vzlab-bench-3d: display probe exited after %u/3 frames\n",
                    static_cast<unsigned>(rendered));
                return 1;
            }
            return 0;
        }

        Bench3dApp app(opts);
        app.set_fonts(fonts);
        app.init_gl();
        struct AppGlGuard {
            Bench3dApp& app;
            ~AppGlGuard() { app.shutdown_gl(); }
        } app_gl_guard{app};

        bool running = true;
        bool needs_redraw = true;
        bool smoke_written = !is_smoke;
        bool window_written = !is_window_out;
        bool screenshot_written = !is_screenshot;
        const bool wait_for_live_window = (is_window_out || is_screenshot) && opts.socket_explicit && !opts.demo_mode;
        constexpr uint64_t kLiveCaptureTimeoutNs = 10'000'000'000ULL;
        const uint64_t capture_start_ns = SDL_GetTicksNS();
        uint64_t frame_idx = 0u;
        uint64_t rendered = 0u;
        uint64_t live_ready_frames = 0u;
        uint64_t warmup_frames = is_capture ? 4u : 3u;
        uint64_t prev_ticks_ns = capture_start_ns;
        uint64_t last_report_ns = 0u;
        bool reported_confirmed = false;
        std::string close_reason = "quit";
        // Camera moves and hover fades run at the panel's refresh rate; a simulation that is only
        // blinking its LEDs is redrawn at about 60 Hz, which looks the same and costs far less.
        constexpr uint64_t kInteractiveNs = 700'000'000ULL;
        constexpr uint64_t kBackgroundFrameNs = 16'000'000ULL;
        uint64_t last_input_ns = capture_start_ns;

        while (running) {
            SDL_Event ev{};
            if (!is_capture && !needs_redraw && warmup_frames == 0u && !app.wants_redraw()) {
                const int timeout_ms = app.needs_active_poll() ? 16 : 100;
                if (SDL_WaitEventTimeout(&ev, timeout_ms)) {
                    ImGui_ImplSDL3_ProcessEvent(&ev);
                    app.handle_sdl_event(ev);
                    if (ev.type == SDL_EVENT_QUIT) {
                        running = false;
                        close_reason = "quit";
                    } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                               ev.window.windowID == SDL_GetWindowID(window)) {
                        running = false;
                        close_reason = "window-close";
                    }
                    needs_redraw = true;
                    last_input_ns = SDL_GetTicksNS();
                }
            }

            while (SDL_PollEvent(&ev)) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
                app.handle_sdl_event(ev);
                if (ev.type == SDL_EVENT_QUIT) {
                    running = false;
                    close_reason = "quit";
                } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                           ev.window.windowID == SDL_GetWindowID(window)) {
                    running = false;
                    close_reason = "window-close";
                }
                needs_redraw = true;
                last_input_ns = SDL_GetTicksNS();
            }
            if (!running) {
                break;
            }

            const uint64_t frame_start_ns = SDL_GetTicksNS();
            const float dt_s = opts.deterministic
                ? (1.0f / 60.0f)
                : std::clamp(static_cast<float>(frame_start_ns - prev_ticks_ns) * 1e-9f, 1e-4f, 0.1f);
            prev_ticks_ns = frame_start_ns;

            if (app.tick(dt_s)) {
                needs_redraw = true;
            }
            if (app.quit_requested()) { // the opened project now runs in its own window
                running = false;
                close_reason = "project-opened";
                break;
            }
            if ((is_window_out || is_screenshot) && app.workspace_preload_failed()) {
                std::fprintf(stderr, "vzlab-bench-3d: workspace preload failed: %s\n", app.workspace_status().c_str());
                return 1;
            }

            const bool vis_now = app.visibility_confirmed();
            const bool report_heartbeat_due = is_launch_report &&
                (rendered == 0u ||
                 (vis_now && !reported_confirmed) ||
                 (frame_start_ns - last_report_ns >= 1'000'000'000ULL));
            if (report_heartbeat_due) {
                needs_redraw = true;
            }

            if (!is_capture && !needs_redraw && warmup_frames == 0u && !app.wants_redraw()) {
                continue;
            }

            const bool live_ready_this_frame = !wait_for_live_window || app.is_live_ready();
            if (wait_for_live_window) {
                if (live_ready_this_frame) {
                    ++live_ready_frames;
                } else {
                    live_ready_frames = 0u;
                }
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();

            const bool sync_bake = is_capture && (frame_idx == 2u);
            app.render_frame(window, dt_s, sync_bake);

            ImGui::Render();
            int win_w = 0;
            int win_h = 0;
            SDL_GetWindowSizeInPixels(window, &win_w, &win_h);
            const uint32_t uw = static_cast<uint32_t>(std::max(1, win_w));
            const uint32_t uh = static_cast<uint32_t>(std::max(1, win_h));
            GlRenderer::clear_default_framebuffer(uw, uh, theme_tokens(app.active_theme()).cyclorama_edge);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            if ((!window_written || !screenshot_written) && frame_idx >= 3u) {
                const bool ready_to_capture = !wait_for_live_window || (live_ready_this_frame && live_ready_frames >= 12u);
                if (ready_to_capture) {
                    if (!window_written) {
                        if (!app.write_window_artifacts(opts.window_out, uw, uh)) {
                            throw std::runtime_error("Failed to write --window-out verification artifacts");
                        }
                        window_written = true;
                    }
                    if (!screenshot_written) {
                        std::string png_err;
                        if (!app.write_screenshot_png(opts.screenshot_out, uw, uh, png_err)) {
                            throw std::runtime_error("Failed to write --screenshot PNG: " + png_err);
                        }
                        screenshot_written = true;
                    }
                } else if ((SDL_GetTicksNS() - capture_start_ns) >= kLiveCaptureTimeoutNs) {
                    throw std::runtime_error(
                        "Timed out waiting for settled worker snapshot before capture: " +
                        app.describe_live_not_ready_reason());
                }
            }

            if (!is_capture) {
                if (!SDL_GL_SwapWindow(window)) {
                    throw std::runtime_error(SDL_GetError());
                }
                if (win_w > 0 && win_h > 0) {
                    ++rendered;
                    if (is_launch_report) {
                        const bool vis_after = app.visibility_confirmed();
                        if (rendered == 1u ||
                            (vis_after && !reported_confirmed) ||
                            (frame_start_ns - last_report_ns >= 1'000'000'000ULL)) {
                            vzlab::bench::window_report(opts.launch_report, window, rendered, vis_after, false, false);
                            reported_confirmed = vis_after;
                            last_report_ns = frame_start_ns;
                        }
                    }
                }
            }

            ++frame_idx;
            if (warmup_frames > 0u) {
                --warmup_frames;
            }
            if (!smoke_written && frame_idx >= 3u) {
                if (!app.write_smoke_artifacts(opts.smoke_out)) {
                    throw std::runtime_error("Failed to write --smoke-out verification artifacts");
                }
                smoke_written = true;
            }
            if (is_capture) {
                if (smoke_written && window_written && screenshot_written) {
                    running = false;
                } else if ((!window_written || !screenshot_written) && wait_for_live_window && frame_idx >= 3u && !live_ready_this_frame) {
                    SDL_DelayNS(5'000'000ULL);
                }
            }

            needs_redraw = app.wants_redraw();
            if (!is_capture && needs_redraw) {
                const uint64_t now_ns = SDL_GetTicksNS();
                const uint64_t elapsed_ns = now_ns - frame_start_ns;
                const bool interactive = now_ns - last_input_ns < kInteractiveNs || app.camera_moving();
                const uint64_t frame_budget_ns = interactive ? display_frame_ns(window) : kBackgroundFrameNs;
                // Vsync paces interactive frames, unless the swap returned at once (hidden window or a
                // driver that ignores the interval): then pace here instead of spinning a core.
                const bool paced_by_swap = interactive && vsync_on && elapsed_ns * 2u >= frame_budget_ns;
                if (!paced_by_swap && elapsed_ns < frame_budget_ns) {
                    SDL_DelayNS(frame_budget_ns - elapsed_ns);
                }
            }
        }

        if (is_launch_report) {
            vzlab::bench::window_report(
                opts.launch_report, window, rendered, app.visibility_confirmed(), true, false, close_reason);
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
