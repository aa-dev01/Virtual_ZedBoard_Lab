#include "bench/3d/board_model.hpp"
#include "bench/3d/gl_renderer.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/controls.hpp"
#include "bench/pmod_widgets.hpp"
#include "bench/waveform.hpp"
#include "bench/workspace.hpp"
#include "control/client.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

using namespace vzlab;
using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

constexpr const char* kCanonicalNetItems[] = {
    "0: clk", "1: reset_n", "2: rom_data", "3: external_ff", "4: stimulus",
    "5: pull_low", "6: sda", "7: addr", "8: comb", "9: captured",
    "10: scl", "11: sda", "12: irq", "13: sync_count", "14: skew_clk",
    "15: loop", "16: switches", "17: buttons", "18: leds", "19: seg_lo",
    "20: seg_hi", "21: spi_sclk", "22: spi_cs_n", "23: spi_mosi",
    "24: spi_miso", "25: spi_reset_n", "26: i2c_reset_n",
    "27: ja1", "28: ja2", "29: ja3", "30: ja4", "31: ja7", "32: ja8", "33: ja9", "34: ja10",
    "35: jb1", "36: jb2", "37: jb3", "38: jb4", "39: jb7", "40: jb8", "41: jb9", "42: jb10",
    "43: jc1", "44: jc2", "45: jc3", "46: jc4", "47: jc7", "48: jc8", "49: jc9", "50: jc10",
    "51: jd1", "52: jd2", "53: jd3", "54: jd4", "55: jd7", "56: jd8", "57: jd9", "58: jd10"
};
static_assert(IM_ARRAYSIZE(kCanonicalNetItems) == 59, "all 59 canonical nets selectable");

void apply_workbench_theme(float dpi_scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = {10.0f, 8.0f};
    style.FramePadding = {8.0f, 5.0f};
    style.ItemSpacing = {8.0f, 6.0f};
    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 6.0f;
    style.TabRounding = 6.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.TabBorderSize = 0.0f;
    style.ScaleAllSizes(std::clamp(dpi_scale, 0.75f, 3.0f));

    auto& c = style.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.055f, 0.071f, 0.090f, 1.00f); // #0E1217
    c[ImGuiCol_ChildBg]          = ImVec4(0.086f, 0.106f, 0.133f, 1.00f); // #161B22
    c[ImGuiCol_PopupBg]          = ImVec4(0.086f, 0.106f, 0.133f, 0.96f);
    c[ImGuiCol_Border]           = ImVec4(0.157f, 0.196f, 0.251f, 1.00f); // #283240
    c[ImGuiCol_FrameBg]          = ImVec4(0.110f, 0.137f, 0.173f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.145f, 0.184f, 0.235f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.176f, 0.224f, 0.286f, 1.00f);
    c[ImGuiCol_TitleBg]          = ImVec4(0.055f, 0.071f, 0.090f, 1.00f);
    c[ImGuiCol_TitleBgActive]    = ImVec4(0.086f, 0.106f, 0.133f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.129f, 0.165f, 0.212f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.169f, 0.220f, 0.282f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.133f, 0.773f, 0.369f, 0.55f); // #22C55E
    c[ImGuiCol_Tab]              = ImVec4(0.098f, 0.122f, 0.157f, 1.00f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.165f, 0.220f, 0.286f, 1.00f);
    c[ImGuiCol_TabSelected]      = ImVec4(0.133f, 0.420f, 0.275f, 1.00f);
    c[ImGuiCol_Header]           = ImVec4(0.133f, 0.420f, 0.275f, 0.65f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(0.220f, 0.741f, 0.973f, 0.35f); // #38BDF8
    c[ImGuiCol_HeaderActive]     = ImVec4(0.133f, 0.773f, 0.369f, 0.65f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.133f, 0.773f, 0.369f, 1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.220f, 0.741f, 0.973f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.133f, 0.773f, 0.369f, 1.00f);
    c[ImGuiCol_Text]             = ImVec4(0.902f, 0.929f, 0.953f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.545f, 0.604f, 0.678f, 1.00f);
}

ImFont* load_workbench_fonts(float dpi_scale, bool builtin_font, ImFont*& out_mono) {
    ImGuiIO& io = ImGui::GetIO();
    const float px_size = std::round(16.0f * std::clamp(dpi_scale, 0.75f, 3.0f));

    if (!builtin_font) {
        constexpr std::array<const char*, 2> kSansPaths{
            "/usr/share/fonts/adwaita-sans-fonts/AdwaitaSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
        };
        constexpr std::array<const char*, 2> kMonoPaths{
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Regular.ttf",
        };

        ImFont* sans_font = nullptr;
        for (const char* path : kSansPaths) {
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) {
                sans_font = io.Fonts->AddFontFromFileTTF(path, px_size);
                if (sans_font != nullptr) {
                    break;
                }
            }
        }
        for (const char* path : kMonoPaths) {
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) {
                out_mono = io.Fonts->AddFontFromFileTTF(path, std::max(12.0f, px_size - 1.0f));
                if (out_mono != nullptr) {
                    break;
                }
            }
        }
        if (sans_font != nullptr) {
            if (out_mono == nullptr) {
                out_mono = sans_font;
            }
            return sans_font;
        }
    }

    ImFontConfig cfg{};
    cfg.SizePixels = px_size;
    ImFont* def = io.Fonts->AddFontDefault(&cfg);
    out_mono = def;
    return def;
}

bool verify_trusted_socket_path(const std::filesystem::path& sock_path, std::string& reason) {
    if (sock_path.empty()) {
        reason = "empty socket path";
        return false;
    }
    const uid_t self_uid = ::geteuid();
    struct stat lst{};
    if (::lstat(sock_path.c_str(), &lst) != 0) {
        reason = "socket does not exist or cannot be lstat'd";
        return false;
    }
    if (!S_ISSOCK(lst.st_mode)) {
        reason = "path is not a Unix domain socket";
        return false;
    }
    if (lst.st_uid != self_uid) {
        reason = "socket is not owned by current user";
        return false;
    }
    std::filesystem::path parent = sock_path.parent_path();
    if (parent.empty()) {
        parent = ".";
    }
    struct stat pst{};
    if (::stat(parent.c_str(), &pst) != 0) {
        reason = "socket parent directory cannot be stat'd";
        return false;
    }
    if (!S_ISDIR(pst.st_mode)) {
        reason = "socket parent is not a directory";
        return false;
    }
    const bool owner_private_dir = (pst.st_uid == self_uid) && ((pst.st_mode & 0022u) == 0u);
    const bool sticky_root_dir = (pst.st_uid == 0u) && ((pst.st_mode & S_ISVTX) != 0u);
    if (!owner_private_dir && !sticky_root_dir) {
        reason = "socket parent directory has unsafe ownership or permissions";
        return false;
    }
    return true;
}

std::filesystem::path default_socket_path() {
    const uid_t uid = ::geteuid();
    const std::string sock_name = "vzlab-" + std::to_string(uid) + ".sock";
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path xdg_dir(xdg);
        if (xdg_dir.is_absolute()) {
            struct stat st{};
            if (::lstat(xdg_dir.c_str(), &st) == 0 &&
                S_ISDIR(st.st_mode) &&
                st.st_uid == uid &&
                (st.st_mode & 0077u) == 0u) {
                const std::filesystem::path xdg_sock = xdg_dir / sock_name;
                std::string reason;
                if (verify_trusted_socket_path(xdg_sock, reason)) {
                    return xdg_sock;
                }
            }
        }
    }
    return std::filesystem::path("/tmp") / sock_name;
}

class Bench3dApp {
public:
    struct Options {
        std::filesystem::path socket_path{};
        bool socket_explicit{false};
        bool demo_mode{false};
        bool force_software{false};
        CameraPreset initial_preset{CameraPreset::IsometricDesk};
        bool builtin_font{false};
        std::filesystem::path smoke_out{};
    };

    explicit Bench3dApp(Options opts)
        : opts_(std::move(opts))
        , renderer_(opts_.force_software) {
        if (opts_.smoke_out.empty() && !opts_.socket_explicit && !opts_.demo_mode) {
            // Auto-detect trusted socket if present; otherwise launch in interactive demo mode.
            std::string reason;
            if (!verify_trusted_socket_path(opts_.socket_path, reason)) {
                opts_.demo_mode = true;
            }
        }
        scene_.camera().apply_preset(opts_.initial_preset, true);
        active_preset_ = static_cast<int>(opts_.initial_preset);

        oled_.load_demo_pattern();
        if (!opts_.smoke_out.empty()) {
            demo_switches_ = 0xA5u;
            demo_press_count_ = 0u;
            demo_eth_link_ = true;
            demo_eth_act_ = true;
            demo_done_led_ = true;
            oled_.step_phosphor(0.05f);
        } else if (opts_.demo_mode) {
            demo_switches_ = 0x05u;
            demo_eth_link_ = true;
            demo_done_led_ = true;
            oled_.step_phosphor(0.05f);
        }

        seed_demo_waveform();
    }

    void init_gl() {
        renderer_.init();
    }

    void shutdown_gl() {
        renderer_.destroy();
    }

    GlRenderer& renderer() noexcept { return renderer_; }
    const GlRenderer& renderer() const noexcept { return renderer_; }

    void set_mono_font(ImFont* f) noexcept { mono_font_ = f; }

    void tick(float dt_s) {
        const auto now = monotonic_ns();
        oled_.step_phosphor(dt_s);

        if (opts_.demo_mode) {
            // Standalone interactive simulation model
            return;
        }

        if (!client_ && !connecting_.valid() && now >= retry_connect_ns_) {
            const auto path = opts_.socket_path;
            connecting_ = std::async(std::launch::async, [path]() {
                std::string reason;
                if (!verify_trusted_socket_path(path, reason)) {
                    throw ipc::Error("untrusted or missing socket: " + reason);
                }
                auto c = std::make_unique<control::Client>(path);
                struct ucred cred{};
                socklen_t len = sizeof(cred);
                if (::getsockopt(c->socket(), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
                    len != sizeof(cred) ||
                    cred.uid != ::geteuid()) {
                    throw ipc::Error("untrusted socket peer UID");
                }
                return c;
            });
        }
        if (connecting_.valid() && connecting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                client_ = connecting_.get();
                reset_session_state();
                status_message_ = "Connected; awaiting settled worker snapshot";
            } catch (const std::exception& e) {
                reset_session_state();
                status_message_ = e.what();
                retry_connect_ns_ = now + 500'000'000ULL;
            }
        }

        if (client_) {
            try {
                Snapshot next{};
                if (client_->snapshot(next)) {
                    if (has_snapshot_ && next.wall_ns > snapshot_.wall_ns && next.cycles >= snapshot_.cycles) {
                        throughput_ = static_cast<double>(next.cycles - snapshot_.cycles) * 1e9 /
                                      static_cast<double>(next.wall_ns - snapshot_.wall_ns);
                    }
                    snapshot_ = next;
                    has_snapshot_ = true;
                    if (controls_.queue.empty()) {
                        controls_.switches = static_cast<uint32_t>(next.signals[16].bits);
                        controls_.buttons = static_cast<uint32_t>(next.signals[17].bits);
                    }
                }
                for (const auto& reply : client_->receive()) {
                    if (reply.kind == Kind::session_lost) {
                        throw ipc::Error("worker session lost; pending actions discarded");
                    }
                    if (controls_.queue.empty() || reply.request_id != controls_.queue.front().message.request_id) {
                        continue;
                    }
                    auto& action = controls_.queue.front();
                    if (reply.kind == Kind::completed) {
                        if (reply.status == again) {
                            if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = true;
                            }
                            action.sent = false;
                            action.message.request_id = 0;
                            retry_send_ns_ = now + 10'000'000ULL;
                            status_message_ = "Worker queue full: pending command retained";
                        } else if (reply.status) {
                            if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = false;
                            }
                            ++controls_.rejected;
                            status_message_ = "Command rejected: " + std::to_string(reply.status) + " " + reply.diagnostic;
                            controls_.queue.pop_front();
                        } else {
                            const bool trigger_arm =
                                pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_;
                            if (trigger_arm) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = false;
                            }
                            action.complete = true;
                            action.boundary = reply.boundary;
                            action.snapshot_serial = reply.value;
                            status_message_ = "Confirmed cmd " + std::to_string(reply.command_id) +
                                              " @ " + std::to_string(reply.time_ps) + " ps";
                            if (trigger_arm) {
                                controls_.command(pack_analyzer_control(AnalyzerSubop::arm, pending_arm_channel_mask_));
                            }
                        }
                    }
                }
                if (!controls_.queue.empty()) {
                    auto& action = controls_.queue.front();
                    if (action.complete && has_snapshot_ &&
                        snapshot_.boundary >= action.boundary &&
                        snapshot_.serial >= action.snapshot_serial) {
                        controls_.queue.pop_front();
                    } else if (!action.sent && now >= retry_send_ns_) {
                        if (!action.message.request_id) {
                            action.message.request_id = next_req_id_++;
                        }
                        if (pending_arm_retrying_ && action.message.op == Op::analyzer_configure) {
                            pending_arm_req_id_ = action.message.request_id;
                            pending_arm_retrying_ = false;
                        }
                        action.sent = client_->send(action.message);
                        if (!action.sent) {
                            retry_send_ns_ = now + 10'000'000ULL;
                        }
                    }
                }
                if (has_snapshot_) {
                    analyzer_status_ = latest_analyzer_status(client_->region());
                    read_analyzer_events(client_->region(), analyzer_events_, 2048);
                }
            } catch (const std::exception& e) {
                controls_.lost += controls_.queue.size();
                reset_session_state();
                status_message_ = std::string(e.what()) + "; pending actions discarded";
                client_.reset();
                retry_connect_ns_ = now + 100'000'000ULL;
            }
        }
    }

    void handle_sdl_event(const SDL_Event& ev) {
        if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            keyboard_mask_ = 0u;
            mouse_mask_ = 0u;
            accepted_key_buttons_.fill(false);
            controls_.release();
            if (held_3d_button_.has_value()) {
                press_button(*held_3d_button_, false, false);
                held_3d_button_.reset();
            }
            if (opts_.demo_mode && demo_buttons_ != 0u) {
                demo_buttons_ = 0u;
                append_demo_event(17u, demo_buttons_);
                external_dirty_ = true;
            } else {
                demo_buttons_ = 0u;
            }
            return;
        }
        if (ev.type != SDL_EVENT_KEY_DOWN && ev.type != SDL_EVENT_KEY_UP) {
            return;
        }
        if (ev.key.repeat) {
            return;
        }

        const SDL_Keycode key = ev.key.key;
        const bool down = (ev.type == SDL_EVENT_KEY_DOWN);
        constexpr std::array<SDL_Keycode, 5> kBtnKeys{SDLK_Q, SDLK_W, SDLK_E, SDLK_R, SDLK_T};

        if (ImGui::GetIO().WantTextInput) {
            if (!down) {
                for (unsigned n = 0u; n < 5u; ++n) {
                    if (key == kBtnKeys[n] && accepted_key_buttons_[n]) {
                        accepted_key_buttons_[n] = false;
                        press_button(n, false, true);
                        return;
                    }
                }
            }
            return;
        }

        const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;

        if (down && ctrl && key >= SDLK_1 && key <= SDLK_5) {
            select_preset(static_cast<int>(key - SDLK_1));
            return;
        }
        if (down && key >= SDLK_F1 && key <= SDLK_F5) {
            select_preset(static_cast<int>(key - SDLK_F1));
            return;
        }
        if (down && key == SDLK_O) {
            scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
            external_dirty_ = true;
            return;
        }

        if (!ctrl && key >= SDLK_1 && key <= SDLK_8 && down) {
            toggle_switch(static_cast<unsigned>(key - SDLK_1));
            return;
        }

        for (unsigned n = 0u; n < 5u; ++n) {
            if (key == kBtnKeys[n]) {
                accepted_key_buttons_[n] = down;
                press_button(n, down, true);
                return;
            }
        }

        if (!down) {
            return;
        }
        if (live()) {
            if (key == SDLK_F6 && !snapshot_.mode) {
                controls_.command(Op::advance, 6);
            } else if (key == SDLK_F7 && !snapshot_.mode) {
                controls_.command(Op::step);
            } else if (key == SDLK_F8) {
                controls_.command(Op::pause);
            }
        }
        if (client_) {
            if (key == SDLK_F9) {
                controls_.command(Op::restart);
            } else if (key == SDLK_F10) {
                controls_.command(Op::shutdown);
            }
        }
    }

    void render_frame(SDL_Window* window, float dt_s, bool force_sync_bake = false) {
        int win_w_px = 0;
        int win_h_px = 0;
        SDL_GetWindowSizeInPixels(window, &win_w_px, &win_h_px);
        if (win_w_px <= 0 || win_h_px <= 0) {
            win_w_px = 1280;
            win_h_px = 800;
        }

        const ImGuiIO& io = ImGui::GetIO();
        const float logical_w = (io.DisplaySize.x > 1.0f) ? io.DisplaySize.x : static_cast<float>(win_w_px);
        const float logical_h = (io.DisplaySize.y > 1.0f) ? io.DisplaySize.y : static_cast<float>(win_h_px);
        const float px_scale_x = static_cast<float>(win_w_px) / logical_w;
        const float px_scale_y = static_cast<float>(win_h_px) / logical_h;
        float dpi_scale = SDL_GetWindowDisplayScale(window);
        if (dpi_scale <= 0.0f) {
            dpi_scale = 1.0f;
        }

        const WorkbenchRects rects = compute_workbench_rects(layout_, logical_w, logical_h, dpi_scale);

        // Step scene physics & camera before drawing UI so viewport image & HUD are in sync
        const uint32_t target_fbo_w = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.w * px_scale_x)));
        const uint32_t target_fbo_h = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.h * px_scale_y)));
        update_debounced_fbo_size(target_fbo_w, target_fbo_h);

        if (force_sync_bake) {
            renderer_.finish_pending_bake();
            fbo_w_ = target_fbo_w;
            fbo_h_ = target_fbo_h;
            external_dirty_ = true;
        }

        const SceneInput scene_in = build_scene_input();
        const SceneFrame frame = scene_.step(scene_in, rects.viewport, dt_s, external_dirty_);
        external_dirty_ = false;

        renderer_.upload_oled_gddram(
            oled_.gddram,
            oled_.phosphor,
            oled_.display_on && oled_.vdd_on && oled_.vbat_on,
            oled_.inverted,
            oled_.entire_on,
            static_cast<float>(oled_.contrast) / 255.0f);
        renderer_.render(frame, fbo_w_, fbo_h_);

        // Build ImGui 3-zone workbench layout
        draw_top_bar(rects.top_bar, io);
        draw_viewport(rects.viewport, frame, io, dt_s);
        if (rects.bottom_drawer.h > 0.0f) {
            draw_bottom_splitter(rects.bottom_splitter, logical_h);
            draw_bottom_drawer(rects.bottom_drawer);
        }
        if (rects.right_drawer.w > 0.0f) {
            draw_right_splitter(rects.right_splitter, logical_w);
            draw_right_drawer(rects.right_drawer);
        }
    }

    bool write_smoke_artifacts(const std::filesystem::path& out_dir) const {
        uint32_t w = 0u;
        uint32_t h = 0u;
        std::vector<uint8_t> rgba;
        if (!renderer_.read_rgba_pixels(w, h, rgba) || w == 0u || h == 0u || rgba.size() != static_cast<std::size_t>(w) * h * 4u) {
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        if (ec) {
            return false;
        }

        // Write raw RGBA8 (upright top-to-bottom)
        {
            std::ofstream raw_out(out_dir / "frame.rgba", std::ios::binary | std::ios::trunc);
            if (!raw_out.is_open()) {
                return false;
            }
            raw_out.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
        }

        // Write binary PPM (P6)
        {
            std::ofstream ppm_out(out_dir / "frame.ppm", std::ios::binary | std::ios::trunc);
            if (!ppm_out.is_open()) {
                return false;
            }
            ppm_out << "P6\n" << w << ' ' << h << "\n255\n";
            std::vector<uint8_t> rgb(static_cast<std::size_t>(w) * 3u);
            for (uint32_t y = 0u; y < h; ++y) {
                for (uint32_t x = 0u; x < w; ++x) {
                    const std::size_t s = (static_cast<std::size_t>(y) * w + x) * 4u;
                    rgb[x * 3u + 0u] = rgba[s + 0u];
                    rgb[x * 3u + 1u] = rgba[s + 1u];
                    rgb[x * 3u + 2u] = rgba[s + 2u];
                }
                ppm_out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
            }
        }

        // Compute pixel statistics for summary JSON
        uint64_t emerald_px = 0u;
        uint64_t dark_desk_px = 0u;
        uint64_t bright_led_px = 0u;
        std::array<uint8_t, 3> min_rgb{255u, 255u, 255u};
        std::array<uint8_t, 3> max_rgb{0u, 0u, 0u};
        std::set<uint32_t> quantized_palette;
        double sum_luma = 0.0;
        double sum_luma2 = 0.0;

        const std::size_t pixel_count = static_cast<std::size_t>(w) * h;
        for (std::size_t i = 0; i < pixel_count; ++i) {
            const uint8_t r = rgba[i * 4u + 0u];
            const uint8_t g = rgba[i * 4u + 1u];
            const uint8_t b = rgba[i * 4u + 2u];
            min_rgb[0] = std::min(min_rgb[0], r);
            min_rgb[1] = std::min(min_rgb[1], g);
            min_rgb[2] = std::min(min_rgb[2], b);
            max_rgb[0] = std::max(max_rgb[0], r);
            max_rgb[1] = std::max(max_rgb[1], g);
            max_rgb[2] = std::max(max_rgb[2], b);

            const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            sum_luma += luma;
            sum_luma2 += luma * luma;

            const uint32_t q = (static_cast<uint32_t>(r >> 4u) << 8u) |
                               (static_cast<uint32_t>(g >> 4u) << 4u) |
                               static_cast<uint32_t>(b >> 4u);
            quantized_palette.insert(q);

            if (g > static_cast<uint16_t>(r) + 18u && g > b && g > 40u) {
                ++emerald_px;
            }
            if (r < 60u && g < 65u && b < 75u) {
                ++dark_desk_px;
            }
            if ((g >= 180u && r < 220u) || (r >= 190u && g >= 150u) || (b >= 190u && g >= 130u)) {
                ++bright_led_px;
            }
        }
        const double mean_luma = sum_luma / static_cast<double>(pixel_count);
        const double luma_stddev = std::sqrt(std::max(0.0, sum_luma2 / static_cast<double>(pixel_count) - mean_luma * mean_luma));

        const auto& st = renderer_.stats();
        std::ofstream json_out(out_dir / "summary.json", std::ios::trunc);
        if (!json_out.is_open()) {
            return false;
        }
        json_out << "{\n"
                 << "  \"fbo_w\": " << w << ",\n"
                 << "  \"fbo_h\": " << h << ",\n"
                 << "  \"triangles\": " << st.triangles << ",\n"
                 << "  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n"
                 << "  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false") << ",\n"
                 << "  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software") << "\",\n"
                 << "  \"gl_renderer\": \"" << renderer_.gl_renderer_name() << "\",\n"
                 << "  \"redraws\": " << st.redraws << ",\n"
                 << "  \"pixel_count\": " << pixel_count << ",\n"
                 << "  \"luma_stddev\": " << luma_stddev << ",\n"
                 << "  \"emerald_pixels\": " << emerald_px << ",\n"
                 << "  \"dark_desk_pixels\": " << dark_desk_px << ",\n"
                 << "  \"bright_led_pixels\": " << bright_led_px << ",\n"
                 << "  \"unique_quantized_colors\": " << quantized_palette.size() << "\n"
                 << "}\n";
        return json_out.good();
    }

private:
    void reset_session_state() noexcept {
        controls_.reset();
        has_snapshot_ = false;
        snapshot_ = Snapshot{};
        analyzer_status_ = AnalyzerStatus{};
        analyzer_events_.clear();
        throughput_ = 0.0;
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = false;
        keyboard_mask_ = 0u;
        mouse_mask_ = 0u;
        accepted_key_buttons_.fill(false);
        external_dirty_ = true;
    }

    bool live() const noexcept {
        return !opts_.demo_mode &&
               client_ &&
               ipc::load(client_->region().alive) &&
               has_snapshot_ &&
               snapshot_.boundary &&
               snapshot_.state != State::faulted &&
               snapshot_.state != State::exited;
    }

    void select_preset(int idx) noexcept {
        const int clamped = std::clamp(idx, 0, 4);
        active_preset_ = clamped;
        scene_.camera().apply_preset(static_cast<CameraPreset>(clamped), false);
        external_dirty_ = true;
    }

    void toggle_switch(unsigned bit) {
        if (bit >= 8u) {
            return;
        }
        if (opts_.demo_mode) {
            demo_switches_ ^= static_cast<uint8_t>(1u << bit);
            append_demo_event(16u, demo_switches_);
            append_demo_event(18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
            external_dirty_ = true;
        } else if (live()) {
            controls_.toggle(bit);
        }
    }

    void press_button(unsigned bit, bool down, bool keyboard) {
        if (opts_.demo_mode) {
            if (bit < 5u) {
                const uint16_t mask = static_cast<uint16_t>(1u << bit);
                const bool was_down = (demo_buttons_ & mask) != 0u;
                if (down && !was_down) {
                    demo_buttons_ |= mask;
                    ++demo_press_count_;
                    append_demo_event(17u, demo_buttons_);
                    append_demo_event(18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
                } else if (!down && was_down) {
                    demo_buttons_ &= static_cast<uint16_t>(~mask);
                    append_demo_event(17u, demo_buttons_);
                }
            } else if (bit < 9u) {
                const uint16_t mask = static_cast<uint16_t>(1u << bit);
                if (down) {
                    demo_buttons_ |= mask;
                    if (bit == 8u) {
                        // PS-RST in demo resets counter & switches
                        demo_switches_ = 0u;
                        demo_press_count_ = 0u;
                    }
                } else {
                    demo_buttons_ &= static_cast<uint16_t>(~mask);
                }
            }
            external_dirty_ = true;
            return;
        }

        if (bit < 5u) {
            auto& src = keyboard ? keyboard_mask_ : mouse_mask_;
            const uint32_t prev = src;
            src = down ? (src | (1u << bit)) : (src & ~(1u << bit));
            if (live() || !down) {
                if (!controls_.button(bit, ((keyboard_mask_ | mouse_mask_) >> bit) & 1u)) {
                    src = prev;
                }
            }
        } else if (bit == 8u && down && client_) {
            controls_.command(Op::restart);
        }
    }

    SceneInput build_scene_input() const noexcept {
        SceneInput in{};
        if (opts_.demo_mode) {
            in.switches_val = demo_switches_;
            in.buttons_val = demo_buttons_;
            in.leds_val = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
            in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
            in.eth_link = demo_eth_link_;
            in.eth_act = demo_eth_act_;
            in.power_good = true;
            in.done_led = demo_done_led_;
            return in;
        }
        in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
        if (!has_snapshot_) {
            return in;
        }
        in.switches_val = static_cast<uint8_t>(snapshot_.signals[16].bits & 0xFFu);
        in.switches_x = static_cast<uint8_t>(snapshot_.signals[16].x & 0xFFu);
        in.switches_z = static_cast<uint8_t>(snapshot_.signals[16].z & 0xFFu);
        in.buttons_val = static_cast<uint16_t>(controls_.buttons & 0x1Fu);
        in.leds_val = static_cast<uint8_t>(snapshot_.signals[18].bits & 0xFFu);
        in.leds_x = static_cast<uint8_t>(snapshot_.signals[18].x & 0xFFu);
        in.leds_z = static_cast<uint8_t>(snapshot_.signals[18].z & 0xFFu);
        in.fault_mask_64 = analyzer_status_.active_fault_mask;
        in.power_good = snapshot_.state != State::exited;
        in.done_led = snapshot_.boundary > 0u;
        in.eth_link = (snapshot_.mode >= 2u);
        in.eth_act = (snapshot_.mode >= 2u) && ((snapshot_.cycles & 0x10u) != 0u);
        return in;
    }

    void update_debounced_fbo_size(uint32_t target_w, uint32_t target_h) noexcept {
        const uint64_t now = monotonic_ns();
        if (fbo_w_ == 0u || fbo_h_ == 0u) {
            fbo_w_ = target_w;
            fbo_h_ = target_h;
            pending_fbo_w_ = target_w;
            pending_fbo_h_ = target_h;
            last_fbo_apply_ns_ = now;
            return;
        }
        if (target_w != pending_fbo_w_ || target_h != pending_fbo_h_) {
            pending_fbo_w_ = target_w;
            pending_fbo_h_ = target_h;
            pending_fbo_since_ns_ = now;
        }
        if (fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) {
            const bool settled = (now - pending_fbo_since_ns_) >= 80'000'000ULL;
            const bool drag_cadence = (now - last_fbo_apply_ns_) >= 100'000'000ULL;
            if (settled || drag_cadence) {
                fbo_w_ = pending_fbo_w_;
                fbo_h_ = pending_fbo_h_;
                last_fbo_apply_ns_ = now;
                external_dirty_ = true;
            }
        }
    }

    void seed_demo_waveform() {
        demo_events_.clear();
        uint64_t t = 0ULL;
        uint64_t seq = 1ULL;
        for (int i = 0; i < 64; ++i) {
            EventSlot clk{};
            clk.time_ps = t;
            clk.sequence = seq++;
            clk.net_id = 0u;
            clk.value.width = 1u;
            clk.value.bits = static_cast<uint64_t>(i & 1);
            demo_events_.push_back(clk);

            if (i % 4 == 0) {
                EventSlot sclk{};
                sclk.time_ps = t;
                sclk.sequence = seq++;
                sclk.net_id = 21u;
                sclk.value.width = 1u;
                sclk.value.bits = static_cast<uint64_t>((i / 4) & 1);
                demo_events_.push_back(sclk);
            }
            if (i == 4 || i == 60) {
                EventSlot cs{};
                cs.time_ps = t;
                cs.sequence = seq++;
                cs.net_id = 22u;
                cs.value.width = 1u;
                cs.value.bits = (i == 4) ? 0u : 1u;
                demo_events_.push_back(cs);
            }
            if (i >= 4 && i < 60 && (i % 8 == 0)) {
                EventSlot mosi{};
                mosi.time_ps = t;
                mosi.sequence = seq++;
                mosi.net_id = 23u;
                mosi.value.width = 1u;
                mosi.value.bits = static_cast<uint64_t>((0xA5u >> ((i / 8) & 7)) & 1u);
                demo_events_.push_back(mosi);
            }
            t += 1'000'000ULL;
        }
        demo_time_ps_ = t;
        view_start_ps_ = 0ULL;
        view_end_ps_ = std::max<uint64_t>(t, 64'000'000ULL);
    }

    void append_demo_event(uint32_t net_id, uint64_t bits) {
        demo_time_ps_ += 500'000ULL;
        EventSlot ev{};
        ev.time_ps = demo_time_ps_;
        ev.sequence = demo_events_.size() + 1u;
        ev.net_id = net_id;
        ev.value.width = 8u;
        ev.value.bits = bits;
        demo_events_.push_back(ev);
        if (demo_events_.size() > 1024u) {
            demo_events_.erase(demo_events_.begin(), demo_events_.begin() + 256);
        }
        if (demo_time_ps_ > view_end_ps_) {
            view_end_ps_ = demo_time_ps_ + 2'000'000ULL;
        }
    }

    void draw_top_bar(const Rect& r, const ImGuiIO& io) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.067f, 0.086f, 0.110f, 1.0f));
        ImGui::Begin(
            "##TopBar", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);

        // Brand badge + mode pill
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.090f, 0.340f, 0.215f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.090f, 0.340f, 0.215f, 1.0f));
        ImGui::Button("ZEDBOARD 3D");
        ImGui::PopStyleColor(2);
        ImGui::SameLine();

        const char* mode_pill = "PL";
        ImVec4 mode_col{0.220f, 0.741f, 0.973f, 1.0f};
        if (opts_.demo_mode) {
            mode_pill = "DEMO";
            mode_col = ImVec4(0.133f, 0.773f, 0.369f, 1.0f);
        } else if (!client_) {
            mode_pill = "OFFLINE";
            mode_col = ImVec4(0.95f, 0.65f, 0.25f, 1.0f);
        } else if (!has_snapshot_) {
            mode_pill = "CONNECTING";
            mode_col = ImVec4(0.95f, 0.80f, 0.25f, 1.0f);
        } else if (snapshot_.mode == 3u) {
            mode_pill = "SMP";
        } else if (snapshot_.mode == 2u) {
            mode_pill = "DMA";
        } else if (snapshot_.mode == 1u) {
            const std::string diag = snapshot_.diagnostic;
            mode_pill = (diag.find("LINUX") != std::string::npos) ? "LINUX" : "ARM";
        }
        ImGui::TextColored(mode_col, "[%s]", mode_pill);
        ImGui::SameLine();

        // Transport controls (Run, Pause, Step, Reset)
        const bool can_ctl = live();
        ImGui::BeginDisabled(!can_ctl);
        if (ImGui::Button("Run")) {
            controls_.command(Op::resume);
        }
        ImGui::SameLine();
        if (ImGui::Button("Pause")) {
            controls_.command(Op::pause);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!has_snapshot_ || snapshot_.mode != 0u);
        if (ImGui::Button("Step")) {
            controls_.command(Op::step);
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!client_ && !opts_.demo_mode);
        if (ImGui::Button("Reset")) {
            if (opts_.demo_mode) {
                demo_switches_ = 0u;
                demo_press_count_ = 0u;
                demo_buttons_ = 0u;
                external_dirty_ = true;
            } else if (client_) {
                controls_.command(Op::restart);
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();

        // Sim clock readout
        const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
        if (clk_ps >= 1'000'000'000ULL) {
            ImGui::Text("%.3f ms", static_cast<double>(clk_ps) * 1e-9);
        } else if (clk_ps >= 1'000ULL) {
            ImGui::Text("%.2f ns", static_cast<double>(clk_ps) * 1e-3);
        } else {
            ImGui::Text("%llu ps", static_cast<unsigned long long>(clk_ps));
        }
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();

        // 5 Camera Preset Pills + Ortho toggle
        constexpr std::array<const char*, 5> kPresetLabels{
            "1 Top", "2 Desk", "3 OLED/IO", "4 Pmod", "5 Ports"
        };
        for (int i = 0; i < 5; ++i) {
            if (i > 0) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const bool active = (active_preset_ == i);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.133f, 0.500f, 0.310f, 1.0f));
            }
            if (ImGui::Button(kPresetLabels[static_cast<std::size_t>(i)])) {
                select_preset(i);
            }
            if (active) {
                ImGui::PopStyleColor();
            }
        }
        ImGui::SameLine();
        const bool ortho = scene_.camera().ortho_mode;
        if (ortho) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.145f, 0.435f, 0.620f, 1.0f));
        }
        if (ImGui::Button("Ortho (O)")) {
            scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
            external_dirty_ = true;
        }
        if (ortho) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();

        // Tier selector + Drawer toggles on right
        ImGui::SetNextItemWidth(74.0f);
        constexpr const char* kTierItems[] = {"Auto", "GPU", "Soft"};
        if (ImGui::Combo("##Tier", &tier_choice_, kTierItems, IM_ARRAYSIZE(kTierItems))) {
            if (tier_choice_ == 0) {
                renderer_.set_tier_override(std::nullopt);
            } else if (tier_choice_ == 1) {
                renderer_.set_tier_override(QualityTier::Gpu);
            } else {
                renderer_.set_tier_override(QualityTier::Software);
            }
            external_dirty_ = true;
        }
        ImGui::SameLine();

        auto toggle_pill = [](const char* label, bool& flag) {
            const bool was_active = flag;
            if (was_active) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.133f, 0.420f, 0.275f, 1.0f));
            }
            if (ImGui::Button(label)) {
                flag = !flag;
            }
            if (was_active) {
                ImGui::PopStyleColor();
            }
        };
        toggle_pill("Analyzer", layout_.bottom_open);
        ImGui::SameLine(0.0f, 4.0f);
        toggle_pill("Inspector", layout_.right_open);

        (void)io;
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }

    void draw_viewport(const Rect& r, const SceneFrame& frame, const ImGuiIO& io, float dt_s) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin(
            "##Viewport3D", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse);

        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const ImVec2 origin = ImGui::GetCursorScreenPos();

        if (renderer_.color_texture_id() != 0u && avail.x > 1.0f && avail.y > 1.0f) {
            ImGui::Image(
                static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.color_texture_id())),
                avail, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        }

        // Transparent interactive overlay matching the exact viewport area
        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton(
            "##ViewportInteract", avail,
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();

        std::optional<PickHit> current_hover;
        if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            current_hover = scene_.pick(io.MousePos.x, io.MousePos.y, r);
        }
        scene_.set_hovered(current_hover);

        // Left button press
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            pressed_hit_ = current_hover;
            left_dragging_ = false;
            pressed_interactive_part_ = false;
            if (current_hover && current_hover->kind == PickHit::Kind::Part) {
                if (const PartSpec* part = find_part_by_id(current_hover->id)) {
                    if (part->kind == PartKind::TactButton && part->bit_index >= 0) {
                        pressed_interactive_part_ = true;
                        held_3d_button_ = static_cast<unsigned>(part->bit_index);
                        press_button(*held_3d_button_, true, false);
                    } else if (part->kind == PartKind::SlideSwitch && part->interactive) {
                        pressed_interactive_part_ = true;
                    }
                }
            }
        }

        // Left drag -> orbit / pan unless holding a button or switch click
        if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && !pressed_interactive_part_) {
            left_dragging_ = true;
            const ImVec2 d = io.MouseDelta;
            if (io.KeyShift) {
                const float pan_s = scene_.camera().distance_mm * 0.0014f;
                scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            } else {
                scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
            }
        }

        // Left release
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            if (held_3d_button_.has_value()) {
                press_button(*held_3d_button_, false, false);
                held_3d_button_.reset();
            }
            if (!left_dragging_ && pressed_hit_.has_value()) {
                scene_.set_selected(pressed_hit_);
                if (pressed_hit_->kind == PickHit::Kind::Part) {
                    if (const PartSpec* part = find_part_by_id(pressed_hit_->id)) {
                        if (part->kind == PartKind::SlideSwitch && part->interactive && part->bit_index >= 0) {
                            toggle_switch(static_cast<unsigned>(part->bit_index));
                        } else if (part->kind == PartKind::OledModule) {
                            right_tab_request_ = 1; // Focus Pmod OLED & ACL tab
                            layout_.right_open = true;
                        }
                    }
                }
            }
            pressed_hit_.reset();
            left_dragging_ = false;
            pressed_interactive_part_ = false;
        }

        // Right or Middle drag -> Orbit or Shift+Pan anywhere
        if ((hovered || active) &&
            (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 1.0f) ||
             ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f))) {
            const ImVec2 d = io.MouseDelta;
            if (io.KeyShift || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f)) {
                const float pan_s = scene_.camera().distance_mm * 0.0014f;
                scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            } else {
                scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
            }
        }

        // Mouse wheel zoom
        if (hovered && std::abs(io.MouseWheel) > 1e-4f) {
            scene_.camera().zoom(io.MouseWheel);
        }

        // Floating Glass HUD overlays
        draw_viewport_hud(r, frame, io);

        ImGui::End();
        ImGui::PopStyleVar();
    }

    void draw_viewport_hud(const Rect& r, const SceneFrame& frame, const ImGuiIO& io) const {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const auto& st = renderer_.stats();

        // Top-right telemetry pill
        char stats_buf[160];
        std::snprintf(
            stats_buf, sizeof(stats_buf),
            "%ux%u | %u tris | PCB %upx%s | %s | %.0f fps",
            st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res,
            st.pcb_baked ? "" : " (baking)",
            (st.tier == QualityTier::Gpu) ? "GPU 4xMSAA" : "SW FXAA",
            io.Framerate);
        const ImVec2 st_sz = ImGui::CalcTextSize(stats_buf);
        const ImVec2 tr_p0(r.x + r.w - st_sz.x - 28.0f, r.y + 10.0f);
        const ImVec2 tr_p1(r.x + r.w - 10.0f, r.y + 10.0f + st_sz.y + 12.0f);
        if (tr_p0.x > r.x + 8.0f) {
            dl->AddRectFilled(tr_p0, tr_p1, IM_COL32(14, 18, 23, 205), 8.0f);
            dl->AddRect(tr_p0, tr_p1, IM_COL32(40, 50, 64, 220), 8.0f);
            dl->AddText(ImVec2(tr_p0.x + 9.0f, tr_p0.y + 6.0f), IM_COL32(196, 214, 230, 255), stats_buf);
        }

        // Bottom-left hover/selection badge + hint
        std::string badge_line = format_pick_badge(frame.hovered ? frame.hovered : frame.selected);
        const char* hint_line = "Drag: Orbit  |  Shift+Drag: Pan  |  Scroll: Zoom  |  Click: Toggle/Press";
        const ImVec2 b_sz = ImGui::CalcTextSize(badge_line.c_str());
        const ImVec2 h_sz = ImGui::CalcTextSize(hint_line);
        const float box_w = std::min(r.w - 20.0f, std::max(b_sz.x, h_sz.x) + 20.0f);
        const float box_h = b_sz.y + h_sz.y + 18.0f;
        const ImVec2 bl_p0(r.x + 10.0f, r.y + r.h - box_h - 10.0f);
        const ImVec2 bl_p1(bl_p0.x + box_w, bl_p0.y + box_h);
        if (bl_p0.y > r.y + 8.0f && box_w > 40.0f) {
            dl->AddRectFilled(bl_p0, bl_p1, IM_COL32(14, 18, 23, 212), 8.0f);
            dl->AddRect(bl_p0, bl_p1, IM_COL32(40, 50, 64, 225), 8.0f);
            dl->AddText(ImVec2(bl_p0.x + 10.0f, bl_p0.y + 7.0f), IM_COL32(56, 189, 248, 255), badge_line.c_str());
            dl->AddText(ImVec2(bl_p0.x + 10.0f, bl_p0.y + 10.0f + b_sz.y), IM_COL32(145, 160, 178, 255), hint_line);
        }
    }

    std::string format_pick_badge(const std::optional<PickHit>& hit) const {
        if (!hit) {
            return "ZedBoard Rev D (XC7Z020-CLG484) - hover a part or Pmod pin";
        }
        if (hit->kind == PickHit::Kind::PmodPin) {
            const auto pins = pmod_pin_specs();
            for (const auto& pin : pins) {
                if (pin.net_id == hit->id) {
                    char buf[96];
                    std::snprintf(
                        buf, sizeof(buf),
                        "%.*s Pin %u  |  Net %u  |  Val=%s",
                        static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                        static_cast<unsigned>(pin.pin_number),
                        pin.net_id,
                        format_net_bit(pin.net_id, 0u).c_str());
                    return buf;
                }
            }
            return "Pmod Pin  |  Net " + std::to_string(hit->id);
        }
        const PartSpec* part = find_part_by_id(hit->id);
        if (part == nullptr) {
            return "Part #" + std::to_string(hit->id);
        }
        std::string out(part->name);
        if (!part->pin_label.empty()) {
            out += " · Pin ";
            out.append(part->pin_label);
        }
        if (part->signal_net_id >= 0) {
            out += " · Net " + std::to_string(part->signal_net_id);
            if (part->bit_index >= 0) {
                out += " · Val=" + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
            }
        }
        return out;
    }

    std::string format_net_bit(uint32_t net_id, uint32_t bit) const {
        if (opts_.demo_mode) {
            if (net_id == 16u) {
                return ((demo_switches_ >> bit) & 1u) ? "1" : "0";
            }
            if (net_id == 17u) {
                return ((demo_buttons_ >> bit) & 1u) ? "1" : "0";
            }
            if (net_id == 18u) {
                return (((demo_switches_ ^ demo_press_count_) >> bit) & 1u) ? "1" : "0";
            }
            return "0";
        }
        if (has_snapshot_ && net_id < ipc::signal_count) {
            const Value& v = snapshot_.signals[net_id];
            if (!v.width) {
                return "?";
            }
            if ((v.x >> bit) & 1ULL) return "X";
            if ((v.z >> bit) & 1ULL) return "Z";
            return ((v.bits >> bit) & 1ULL) ? "1" : "0";
        }
        return "?";
    }

    void draw_bottom_splitter(const Rect& r, float win_h) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin(
            "##BottomSplit", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
        ImGui::InvisibleButton("##BottomSplitBtn", ImVec2(r.w, r.h));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            layout_.bottom_px = std::clamp(layout_.bottom_px - ImGui::GetIO().MouseDelta.y, 100.0f, std::max(120.0f, win_h - 280.0f));
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 col = ImGui::IsItemHovered() || ImGui::IsItemActive()
            ? IM_COL32(56, 189, 248, 220)
            : IM_COL32(40, 50, 64, 255);
        dl->AddRectFilled(ImVec2(r.x, r.y + 2.0f), ImVec2(r.x + r.w, r.y + 4.0f), col);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void draw_right_splitter(const Rect& r, float win_w) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::Begin(
            "##RightSplit", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
        ImGui::InvisibleButton("##RightSplitBtn", ImVec2(r.w, r.h));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            layout_.right_px = std::clamp(layout_.right_px - ImGui::GetIO().MouseDelta.x, 180.0f, std::max(200.0f, win_w - 360.0f));
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 col = ImGui::IsItemHovered() || ImGui::IsItemActive()
            ? IM_COL32(56, 189, 248, 220)
            : IM_COL32(40, 50, 64, 255);
        dl->AddRectFilled(ImVec2(r.x + 2.0f, r.y), ImVec2(r.x + 4.0f, r.y + r.h), col);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void draw_bottom_drawer(const Rect& r) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::Begin(
            "##BottomAnalyzer", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

        // Logic Analyzer control bar
        const char* st_badge = opts_.demo_mode ? "DEMO-TRACE" : "OFFLINE";
        ImVec4 st_col{0.55f, 0.62f, 0.70f, 1.0f};
        if (opts_.demo_mode) {
            st_col = ImVec4(0.133f, 0.773f, 0.369f, 1.0f);
        } else if (!has_snapshot_) {
            st_badge = "OFFLINE";
            st_col = ImVec4(0.95f, 0.65f, 0.25f, 1.0f);
        } else {
            switch (analyzer_status_.state) {
            case AnalyzerState::disarmed:  st_badge = "DISARMED"; break;
            case AnalyzerState::freerun:   st_badge = "FREE-RUN"; st_col = {0.22f, 0.74f, 0.97f, 1.0f}; break;
            case AnalyzerState::armed:     st_badge = "ARMED"; st_col = {1.0f, 0.85f, 0.2f, 1.0f}; break;
            case AnalyzerState::triggered: st_badge = "TRIGGERED"; st_col = {1.0f, 0.50f, 0.12f, 1.0f}; break;
            case AnalyzerState::captured:  st_badge = "CAPTURED"; st_col = {0.133f, 0.773f, 0.369f, 1.0f}; break;
            }
        }
        ImGui::TextColored(st_col, "[%s]", st_badge);
        ImGui::SameLine();

        ImGui::BeginDisabled(!live());
        if (ImGui::Button("Arm")) {
            TriggerConfig cfg{};
            cfg.kind = static_cast<TriggerKind>(selected_kind_);
            cfg.net_id = static_cast<uint32_t>(selected_net_);
            cfg.mask = 1;
            cfg.expected = 1;
            cfg.channel_mask = 0xFFFFFFFFFFFFFFFFULL;
            cfg.post_trigger_limit = 4096;
            cfg.pause_on_trigger = pause_on_trigger_ ? 1u : 0u;
            Message msg{};
            pack_analyzer_configure(msg, cfg);
            msg.request_id = next_req_id_++;
            if (controls_.command(msg)) {
                pending_arm_req_id_ = msg.request_id;
                pending_arm_channel_mask_ = cfg.channel_mask;
                pending_arm_retrying_ = false;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Free-Run")) {
            controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, 0xFFFFFFFFFFFFFFFFULL));
        }
        ImGui::SameLine();
        if (ImGui::Button("Disarm")) {
            pending_arm_req_id_.reset();
            pending_arm_retrying_ = false;
            controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            pending_arm_req_id_.reset();
            pending_arm_retrying_ = false;
            controls_.command(pack_analyzer_control(AnalyzerSubop::clear));
        }
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::SetNextItemWidth(115.0f);
        ImGui::Combo("##TrigNet", &selected_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems));
        ImGui::SameLine();
        static constexpr const char* kKindItems[] = {
            "none", "rising_edge", "falling_edge", "any_edge", "value_eq", "has_x", "has_z"
        };
        ImGui::SetNextItemWidth(100.0f);
        ImGui::Combo("##TrigKind", &selected_kind_, kKindItems, IM_ARRAYSIZE(kKindItems));
        ImGui::SameLine();
        ImGui::Checkbox("Pause", &pause_on_trigger_);
        ImGui::SameLine();

        uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
        const uint64_t mid = view_start_ps_ + span / 2ULL;
        if (ImGui::Button("Fit")) {
            if (!events.empty()) {
                uint64_t mn = events.front().time_ps;
                uint64_t mx = events.back().time_ps;
                for (const auto& ev : events) {
                    mn = std::min(mn, ev.time_ps);
                    mx = std::max(mx, ev.time_ps);
                }
                view_start_ps_ = mn;
                view_end_ps_ = std::max<uint64_t>(mx, mn + 100'000ULL);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("+")) {
            span = std::max<uint64_t>(1000ULL, span / 2ULL);
            view_start_ps_ = (mid > span / 2ULL) ? (mid - span / 2ULL) : 0ULL;
            view_end_ps_ = view_start_ps_ + span;
        }
        ImGui::SameLine();
        if (ImGui::Button("-")) {
            span *= 2ULL;
            view_start_ps_ = (mid > span / 2ULL) ? (mid - span / 2ULL) : 0ULL;
            view_end_ps_ = view_start_ps_ + span;
        }

        // Waveform ImDrawList area
        struct ChannelInfo { uint32_t net_id; const char* name; };
        static constexpr ChannelInfo kChannels[] = {
            {0u, "clk"},
            {16u, "switches"},
            {18u, "leds"},
            {21u, "spi_sclk"},
            {22u, "spi_cs_n"},
            {23u, "spi_mosi"},
            {10u, "i2c_scl"},
            {11u, "i2c_sda"},
        };
        const ImVec2 canvas_avail = ImGui::GetContentRegionAvail();
        const float canvas_w = std::max(200.0f, canvas_avail.x);
        const float canvas_h = std::max(64.0f, canvas_avail.y);
        const float label_w = 78.0f;
        const float wave_w = std::max(24.0f, canvas_w - label_w);
        const float row_h = std::max(14.0f, (canvas_h - 6.0f) / static_cast<float>(IM_ARRAYSIZE(kChannels)));

        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h), IM_COL32(12, 16, 22, 255), 5.0f);
        dl->AddRect(p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h), IM_COL32(40, 50, 64, 255), 5.0f);

        const uint32_t cols = static_cast<uint32_t>(std::clamp(wave_w, 16.0f, 1024.0f));
        const std::optional<uint64_t> trig_ps = analyzer_status_.trigger_hit
            ? std::make_optional(analyzer_status_.trigger_time_ps)
            : std::nullopt;

        if (mono_font_ != nullptr) {
            ImGui::PushFont(mono_font_);
        }
        for (std::size_t ch = 0; ch < IM_ARRAYSIZE(kChannels); ++ch) {
            const float y_top = p0.y + static_cast<float>(ch) * row_h + 2.0f;
            const float y_bot = y_top + row_h - 3.0f;
            const float y_mid = (y_top + y_bot) * 0.5f;
            const float y_hi = y_top + 2.0f;
            const float y_lo = y_bot - 2.0f;

            dl->AddText(ImVec2(p0.x + 6.0f, y_mid - 7.0f), IM_COL32(175, 192, 210, 255), kChannels[ch].name);
            dl->AddLine(
                ImVec2(p0.x + label_w, y_bot + 1.0f),
                ImVec2(p0.x + canvas_w, y_bot + 1.0f),
                IM_COL32(28, 35, 45, 255));

            auto base = vzlab::bench::build_channel_waveform(
                events, kChannels[ch].net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_ps);
            auto pyr = vzlab::bench::build_waveform_pyramid(base, 3);
            const std::size_t lvl = (span > 1'000'000ULL && pyr.size() > 2) ? 2 :
                                    ((span > 100'000ULL && pyr.size() > 1) ? 1 : 0);
            const auto& wave = pyr[lvl];
            const std::size_t n_cols = wave.columns.size();
            const float col_w = (n_cols > 0u) ? (wave_w / static_cast<float>(n_cols)) : wave_w;
            const float x_start = p0.x + label_w;

            for (std::size_t k = 0; k < n_cols; ++k) {
                const auto& c = wave.columns[k];
                const float x0 = x_start + static_cast<float>(k) * col_w;
                const float x1 = x_start + static_cast<float>(k + 1u) * col_w;
                if (c.contains_trigger) {
                    dl->AddLine(ImVec2(x0, p0.y), ImVec2(x0, p0.y + canvas_h), IM_COL32(255, 65, 65, 220), 1.5f);
                }
                if (c.transition_count > 1u) {
                    dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), IM_COL32(36, 96, 152, 140));
                    dl->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_hi), IM_COL32(56, 189, 248, 255));
                    dl->AddLine(ImVec2(x0, y_lo), ImVec2(x1, y_lo), IM_COL32(56, 189, 248, 255));
                } else if (c.state_mask & 0x04u) {
                    dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), IM_COL32(220, 140, 30, 185));
                } else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) {
                    dl->AddLine(ImVec2(x0, y_mid), ImVec2(x1, y_mid), IM_COL32(90, 165, 245, 255), 1.5f);
                } else if (c.transition_count == 0u) {
                    const float yv = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                    dl->AddLine(ImVec2(x0, yv), ImVec2(x1, yv), IM_COL32(34, 197, 94, 255), 1.5f);
                } else {
                    const float y0 = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                    const float y1 = (c.last_state == trace::BitState::one) ? y_hi : y_lo;
                    const float xm = (x0 + x1) * 0.5f;
                    dl->AddLine(ImVec2(x0, y0), ImVec2(xm, y0), IM_COL32(34, 197, 94, 255), 1.5f);
                    dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), IM_COL32(34, 197, 94, 255), 1.5f);
                    dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), IM_COL32(34, 197, 94, 255), 1.5f);
                }
            }
        }
        if (mono_font_ != nullptr) {
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(canvas_w, canvas_h));
        ImGui::End();
    }

    void draw_right_drawer(const Rect& r) {
        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::Begin(
            "##RightInspector", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        if (ImGui::BeginTabBar("RightTabs")) {
            const ImGuiTabItemFlags insp_flags = (right_tab_request_ == 0) ? ImGuiTabItemFlags_SetSelected : 0;
            const ImGuiTabItemFlags pmod_flags = (right_tab_request_ == 1) ? ImGuiTabItemFlags_SetSelected : 0;
            const ImGuiTabItemFlags dec_flags  = (right_tab_request_ == 2) ? ImGuiTabItemFlags_SetSelected : 0;
            const ImGuiTabItemFlags flt_flags  = (right_tab_request_ == 3) ? ImGuiTabItemFlags_SetSelected : 0;
            right_tab_request_ = -1;

            if (ImGui::BeginTabItem("Inspector", nullptr, insp_flags)) {
                draw_tab_inspector();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Pmod", nullptr, pmod_flags)) {
                draw_tab_pmod();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Decoders", nullptr, dec_flags)) {
                draw_tab_decoders();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Faults/WS", nullptr, flt_flags)) {
                draw_tab_faults_ws();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    void draw_tab_inspector() {
        ImGui::SeparatorText("Selection");
        const auto& sel = scene_.selected();
        if (!sel) {
            ImGui::TextDisabled("Click any part or Pmod pin on the 3D board.");
        } else if (sel->kind == PickHit::Kind::PmodPin) {
            const auto pins = pmod_pin_specs();
            for (const auto& pin : pins) {
                if (pin.net_id == sel->id) {
                    ImGui::Text("%.*s Pin %u", static_cast<int>(pin.port_name.size()), pin.port_name.data(), static_cast<unsigned>(pin.pin_number));
                    ImGui::Text("Net ID: %u   Value: %s", pin.net_id, format_net_bit(pin.net_id, 0u).c_str());
                    break;
                }
            }
        } else if (const PartSpec* part = find_part_by_id(sel->id)) {
            ImGui::Text("Part: %.*s (%.*s)",
                static_cast<int>(part->name.size()), part->name.data(),
                static_cast<int>(part->silkscreen.size()), part->silkscreen.data());
            if (!part->pin_label.empty()) {
                ImGui::Text("Zynq Pin: %.*s", static_cast<int>(part->pin_label.size()), part->pin_label.data());
            }
            if (part->signal_net_id >= 0) {
                ImGui::Text("Net: %d   Bit: %d   Val: %s",
                    part->signal_net_id, static_cast<int>(part->bit_index),
                    (part->bit_index >= 0) ? format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)).c_str() : "-");
            }
        }

        ImGui::SeparatorText("LEDs (LD7..LD0)");
        const SceneInput sin = build_scene_input();
        for (int b = 7; b >= 0; --b) {
            if (b != 7) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const bool is_x = ((sin.leds_x >> b) & 1u) != 0u;
            const bool is_z = ((sin.leds_z >> b) & 1u) != 0u;
            const bool on = ((sin.leds_val >> b) & 1u) != 0u;
            ImVec4 col = on ? ImVec4(0.13f, 0.85f, 0.40f, 1.0f) : ImVec4(0.12f, 0.18f, 0.16f, 1.0f);
            if (is_x) col = {0.95f, 0.72f, 0.14f, 1.0f};
            else if (is_z) col = {0.32f, 0.65f, 0.96f, 1.0f};
            ImGui::PushStyleColor(ImGuiCol_Button, col);
            ImGui::Button(("L" + std::to_string(b)).c_str(), ImVec2(32.0f, 24.0f));
            ImGui::PopStyleColor();
        }

        ImGui::SeparatorText("Switches (SW7..SW0)");
        for (int b = 7; b >= 0; --b) {
            if (b != 7) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const bool on = ((sin.switches_val >> b) & 1u) != 0u;
            if (on) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.133f, 0.55f, 0.34f, 1.0f));
            }
            if (ImGui::Button(("S" + std::to_string(b)).c_str(), ImVec2(32.0f, 24.0f))) {
                toggle_switch(static_cast<unsigned>(b));
            }
            if (on) {
                ImGui::PopStyleColor();
            }
        }

        if (!opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u) {
            ImGui::SeparatorText("PL 7-Segment Panel");
            const auto pos = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##SevenSegMini", ImVec2(170.0f, 82.0f));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pos, ImVec2(pos.x + 166.0f, pos.y + 78.0f), IM_COL32(9, 15, 20, 255), 6.0f);
            auto draw_digit = [&](ImVec2 p, const Value& v) {
                const ImVec2 segs[7][2]{
                    {{9, 2}, {40, 7}}, {{41, 8}, {46, 31}}, {{41, 37}, {46, 60}},
                    {{9, 61}, {40, 66}}, {{3, 37}, {8, 60}}, {{3, 8}, {8, 31}}, {{9, 31}, {40, 36}}
                };
                for (unsigned n = 0u; n < 7u; ++n) {
                    const bool is_x = v.width && ((v.x >> n) & 1u);
                    const bool is_z = v.width && ((v.z >> n) & 1u);
                    const bool is_1 = v.width && ((v.bits >> n) & 1u);
                    const ImU32 c = is_x ? IM_COL32(238, 177, 68, 255) :
                                    is_z ? IM_COL32(83, 164, 240, 255) :
                                    is_1 ? IM_COL32(61, 224, 154, 255) : IM_COL32(24, 42, 46, 255);
                    dl->AddRectFilled(
                        ImVec2(p.x + segs[n][0].x, p.y + segs[n][0].y),
                        ImVec2(p.x + segs[n][1].x, p.y + segs[n][1].y), c, 2.0f);
                }
            };
            draw_digit(ImVec2(pos.x + 18.0f, pos.y + 5.0f), snapshot_.signals[20]);
            draw_digit(ImVec2(pos.x + 92.0f, pos.y + 5.0f), snapshot_.signals[19]);
        }

        ImGui::SeparatorText("Session");
        ImGui::TextWrapped("%s", opts_.demo_mode ? "Standalone interactive demo mode (--demo)" : status_message_.c_str());
        if (!opts_.demo_mode && has_snapshot_) {
            ImGui::Text("Throughput: %.0f cyc/s | Dropped: %llu",
                throughput_, static_cast<unsigned long long>(snapshot_.dropped));
        }
    }

    void draw_tab_pmod() {
        ImGui::SeparatorText("Pmod OLED (DISP1 128x32)");
        if (ImGui::Button("Power")) {
            const bool on = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
            oled_.vdd_on = !on;
            oled_.vbat_on = !on;
            oled_.display_on = !on;
        }
        ImGui::SameLine();
        if (ImGui::Button("Invert")) {
            oled_.inverted = !oled_.inverted;
        }
        ImGui::SameLine();
        if (ImGui::Button("Demo")) {
            oled_.load_demo_pattern();
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            oled_.clear();
        }
        int contrast_i = static_cast<int>(oled_.contrast);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderInt("##OledContrast", &contrast_i, 0, 255, "Contrast %d")) {
            oled_.contrast = static_cast<uint8_t>(std::clamp(contrast_i, 0, 255));
        }

        // Interactive 128x32 canvas preview (clicking paints pixels onto live DISP1!)
        const float avail_w = std::max(128.0f, ImGui::GetContentRegionAvail().x - 8.0f);
        const float scale = std::max(1.0f, avail_w / static_cast<float>(bench::OledCanvasModel::kWidth));
        const float cw = static_cast<float>(bench::OledCanvasModel::kWidth) * scale;
        const float ch = static_cast<float>(bench::OledCanvasModel::kHeight) * scale;
        const ImVec2 org = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##OledMini", ImVec2(cw, ch));
        if (ImGui::IsItemHovered() && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            const int px = static_cast<int>((mp.x - org.x) / scale);
            const int py = static_cast<int>((mp.y - org.y) / scale);
            if (px >= 0 && px < 128 && py >= 0 && py < 32) {
                oled_.set_pixel(static_cast<unsigned>(px), static_cast<unsigned>(py), ImGui::IsMouseDown(ImGuiMouseButton_Left));
                oled_.step_phosphor(0.05f);
            }
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(org, ImVec2(org.x + cw, org.y + ch), IM_COL32(6, 12, 16, 255), 4.0f);
        for (unsigned y = 0u; y < bench::OledCanvasModel::kHeight; ++y) {
            for (unsigned x = 0u; x < bench::OledCanvasModel::kWidth; ++x) {
                const float p = oled_.phosphor[y * bench::OledCanvasModel::kWidth + x];
                if (p <= 0.01f) {
                    continue;
                }
                const int r = static_cast<int>(std::clamp(12.0f + p * 82.0f, 0.0f, 255.0f));
                const int g = static_cast<int>(std::clamp(24.0f + p * 220.0f, 0.0f, 255.0f));
                const int b = static_cast<int>(std::clamp(36.0f + p * 219.0f, 0.0f, 255.0f));
                dl->AddRectFilled(
                    ImVec2(org.x + static_cast<float>(x) * scale, org.y + static_cast<float>(y) * scale),
                    ImVec2(org.x + static_cast<float>(x + 1u) * scale, org.y + static_cast<float>(y + 1u) * scale),
                    IM_COL32(r, g, b, 255));
            }
        }
        ImGui::TextDisabled("Click/drag canvas to draw onto 3D DISP1");

        ImGui::Spacing();
        ImGui::SeparatorText("Pmod ACL (ADXL345)");
        const float sbox = 128.0f;
        const float rad = 54.0f;
        const ImVec2 sc = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##AclSphere3D", ImVec2(sbox, sbox));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const ImVec2 d = ImGui::GetIO().MouseDelta;
            acl_.manual_xyz = false;
            acl_.roll_deg = std::clamp(acl_.roll_deg + d.x * 0.6f, -180.0f, 180.0f);
            acl_.pitch_deg = std::clamp(acl_.pitch_deg - d.y * 0.6f, -90.0f, 90.0f);
        }
        const ImVec2 center(sc.x + sbox * 0.5f, sc.y + sbox * 0.5f);
        dl->AddCircleFilled(center, rad + 3.0f, IM_COL32(10, 18, 24, 255), 40);
        dl->AddCircle(center, rad, IM_COL32(75, 105, 120, 255), 40, 1.5f);
        const auto draw_axis = [&](bench::Vec3 ax, ImU32 col, const char* lbl) {
            const auto proj = acl_.project_sphere(acl_.rotate_point(ax), rad * 0.85f);
            const ImVec2 tip(center.x + proj.x, center.y + proj.y);
            dl->AddLine(center, tip, col, 2.0f);
            dl->AddText(ImVec2(tip.x + 3.0f, tip.y - 6.0f), col, lbl);
        };
        draw_axis({1, 0, 0}, IM_COL32(235, 85, 85, 255), "X");
        draw_axis({0, 1, 0}, IM_COL32(85, 225, 115, 255), "Y");
        draw_axis({0, 0, 1}, IM_COL32(85, 165, 245, 255), "Z");

        ImGui::SliderFloat("Pitch##acl", &acl_.pitch_deg, -90.0f, 90.0f, "%.1f");
        ImGui::SliderFloat("Roll##acl", &acl_.roll_deg, -180.0f, 180.0f, "%.1f");
        ImGui::Checkbox("Free-Fall##acl", &acl_.free_fall);
        ImGui::SameLine();
        ImGui::Checkbox("Vibration##acl", &acl_.vibration_enabled);
        if (ImGui::Button("Shock##acl")) {
            acl_.trigger_shock(4u);
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset##acl")) {
            acl_.reset_level();
        }
    }

    void draw_tab_decoders() {
        const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;
        static constexpr const char* kProtoNames[] = {"SPI", "I2C", "UART"};
        ImGui::SetNextItemWidth(100.0f);
        ImGui::Combo("Protocol", &protocol_decoder_, kProtoNames, IM_ARRAYSIZE(kProtoNames));

        std::vector<trace::DecodeAnnotation> anns;
        if (protocol_decoder_ == 0) {
            anns = trace::decode_spi(events);
        } else if (protocol_decoder_ == 1) {
            anns = trace::decode_i2c(events);
        } else {
            const uint64_t bit_ps = 1'000'000'000'000ULL / std::max<uint64_t>(1u, workspace_cfg_.uart_baud);
            anns = trace::decode_uart(events, trace::UartDecodeConfig{workspace_cfg_.uart_rx_net, bit_ps, 0u});
        }

        ImGui::Text("Decoded Frames: %zu", anns.size());
        if (ImGui::BeginTable("##DecTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0.0f, 260.0f))) {
            ImGui::TableSetupColumn("Time(ps)", ImGuiTableColumnFlags_WidthFixed, 76.0f);
            ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            const std::size_t n = std::min<std::size_t>(anns.size(), 64u);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& a = anns[anns.size() - 1u - i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(a.start_time_ps));
                ImGui::TableNextColumn();
                ImGui::Text("%s", trace::decode_event_kind_name(a.kind));
                ImGui::TableNextColumn();
                ImGui::Text("%s", a.label.c_str());
            }
            ImGui::EndTable();
        }
    }

    void draw_tab_faults_ws() {
        ImGui::SeparatorText("Pin / Protocol Faults");
        ImGui::BeginDisabled(!live());
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##FaultNet", &fault_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems));
        static constexpr const char* kFaultKinds[] = {
            "none", "stuck_0", "stuck_1", "force_x", "open_z", "invert"
        };
        ImGui::SetNextItemWidth(110.0f);
        ImGui::Combo("##FaultKind", &fault_kind_, kFaultKinds, IM_ARRAYSIZE(kFaultKinds));
        ImGui::SameLine();
        if (ImGui::Button("Inject")) {
            controls_.command(pack_fault_inject({
                static_cast<uint32_t>(fault_net_),
                static_cast<FaultKind>(fault_kind_),
                0xFFFFFFFFFFFFFFFFULL}));
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear All")) {
            controls_.command(pack_fault_clear(0xFFFFFFFFu));
        }
        ImGui::EndDisabled();

        if (analyzer_status_.active_fault_mask != 0u) {
            for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
                if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                    const auto k = static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]);
                    const auto nm = trace::analyzer_net_name(i);
                    ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nm.size()), nm.data(), fault_kind_name(k).data());
                }
            }
        } else {
            ImGui::TextDisabled("No active faults");
        }

        ImGui::SeparatorText("Workspace JSON");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputText("##WsPath", workspace_path_buf_, sizeof(workspace_path_buf_));
        if (ImGui::Button("Save WS")) {
            bench::WorkspaceConfig cfg = workspace_cfg_;
            cfg.schema_version = 1u;
            cfg.profile = opts_.demo_mode ? "demo" : (snapshot_.mode == 0u ? "pl" : "arm");
            cfg.switches = opts_.demo_mode ? demo_switches_ : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[16].bits) : 0u);
            cfg.buttons = opts_.demo_mode ? static_cast<uint8_t>(demo_buttons_) : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[17].bits) : 0u);
            cfg.view_start_ps = view_start_ps_;
            cfg.view_end_ps = view_end_ps_;
            cfg.active_decoder = static_cast<uint32_t>(protocol_decoder_);
            cfg.faults.clear();
            if (live()) {
                for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
                    if ((analyzer_status_.active_fault_mask & (1ULL << i)) != 0ULL &&
                        analyzer_status_.net_fault_kind[i] != 0u) {
                        cfg.faults.push_back(bench::FaultPresetEntry{
                            i,
                            static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]),
                            analyzer_status_.net_fault_mask[i]});
                    }
                }
                cfg.trigger = analyzer_status_.active_config;
                cfg.channel_mask = analyzer_status_.active_config.channel_mask;
                cfg.analyzer_freerun = (analyzer_status_.state == AnalyzerState::freerun);
                cfg.analyzer_armed =
                    (analyzer_status_.state == AnalyzerState::armed ||
                     analyzer_status_.state == AnalyzerState::triggered);
            }
            std::string err;
            if (bench::save_workspace_file(workspace_path_buf_, cfg, err)) {
                workspace_status_ = std::string("Saved ") + workspace_path_buf_;
            } else {
                workspace_status_ = "Save error: " + err;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Load WS")) {
            bench::WorkspaceConfig cfg{};
            std::string err;
            if (bench::load_workspace_file(workspace_path_buf_, cfg, err)) {
                if (opts_.demo_mode) {
                    demo_switches_ = cfg.switches;
                    demo_buttons_ = cfg.buttons;
                    external_dirty_ = true;
                } else if (live()) {
                    controls_.inputs(cfg.switches, cfg.buttons);
                    controls_.command(pack_fault_clear(0xFFFFFFFFu));
                    for (const auto& f : cfg.faults) {
                        controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}));
                    }
                }
                view_start_ps_ = cfg.view_start_ps;
                view_end_ps_ = cfg.view_end_ps;
                protocol_decoder_ = static_cast<int>(cfg.active_decoder);
                workspace_cfg_ = cfg;
                workspace_status_ = std::string("Loaded ") + workspace_path_buf_;
            } else {
                workspace_status_ = "Load error: " + err;
            }
        }
        if (!workspace_status_.empty()) {
            ImGui::TextDisabled("%s", workspace_status_.c_str());
        }
    }

    Options opts_{};
    GlRenderer renderer_;
    BenchScene scene_{};
    WorkbenchLayoutState layout_{};
    ImFont* mono_font_{nullptr};

    std::unique_ptr<control::Client> client_{};
    std::future<std::unique_ptr<control::Client>> connecting_{};
    bench::Controls controls_{};
    Snapshot snapshot_{};
    bool has_snapshot_{false};
    uint64_t retry_connect_ns_{0u};
    uint64_t retry_send_ns_{0u};
    uint64_t next_req_id_{1u};
    double throughput_{0.0};
    std::string status_message_{"Disconnected"};

    uint32_t keyboard_mask_{0u};
    uint32_t mouse_mask_{0u};
    std::array<bool, 5> accepted_key_buttons_{};
    std::optional<uint64_t> pending_arm_req_id_{};
    uint64_t pending_arm_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pending_arm_retrying_{false};

    // Standalone demo state
    uint8_t demo_switches_{0u};
    uint16_t demo_buttons_{0u};
    uint8_t demo_press_count_{0u};
    bool demo_eth_link_{false};
    bool demo_eth_act_{false};
    bool demo_done_led_{false};
    uint64_t demo_time_ps_{0u};
    std::vector<EventSlot> demo_events_{};

    // Analyzer & Decoders & Faults & Workspace
    AnalyzerStatus analyzer_status_{};
    std::vector<EventSlot> analyzer_events_{};
    int selected_net_{13};
    int selected_kind_{1};
    bool pause_on_trigger_{false};
    uint64_t view_start_ps_{0u};
    uint64_t view_end_ps_{100'000'000ULL};
    int protocol_decoder_{0};
    int fault_net_{0};
    int fault_kind_{1};
    char workspace_path_buf_[256]{"workspace.json"};
    std::string workspace_status_{};
    bench::WorkspaceConfig workspace_cfg_{};

    // Peripherals & Interaction state
    bench::OledCanvasModel oled_{};
    bench::AclTiltModel acl_{};
    int active_preset_{1};
    int tier_choice_{0};
    int right_tab_request_{-1};
    bool external_dirty_{true};

    // Debounced FBO sizing
    uint32_t fbo_w_{0u};
    uint32_t fbo_h_{0u};
    uint32_t pending_fbo_w_{0u};
    uint32_t pending_fbo_h_{0u};
    uint64_t pending_fbo_since_ns_{0u};
    uint64_t last_fbo_apply_ns_{0u};

    // Viewport mouse interaction state
    std::optional<PickHit> pressed_hit_{};
    std::optional<unsigned> held_3d_button_{};
    bool left_dragging_{false};
    bool pressed_interactive_part_{false};
};

Bench3dApp::Options parse_cli(int argc, char** argv) {
    Bench3dApp::Options opts{};
    opts.socket_path = default_socket_path();
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--socket" && i + 1 < argc) {
            opts.socket_path = argv[++i];
            opts.socket_explicit = true;
        } else if (arg == "--demo") {
            opts.demo_mode = true;
        } else if (arg == "--software") {
            opts.force_software = true;
        } else if (arg == "--preset" && i + 1 < argc) {
            const int p = std::stoi(argv[++i]);
            if (p < 0 || p > 4) {
                throw std::runtime_error("Invalid --preset (expected 0..4)");
            }
            opts.initial_preset = static_cast<CameraPreset>(p);
        } else if (arg == "--builtin-font") {
            opts.builtin_font = true;
        } else if (arg == "--smoke-out" && i + 1 < argc) {
            opts.smoke_out = argv[++i];
        } else {
            throw std::runtime_error(
                "usage: vzlab-bench-3d [--socket PATH] [--demo] [--software] [--preset 0..4] [--builtin-font] [--smoke-out PATH]");
        }
    }
    if (!opts.smoke_out.empty()) {
        opts.demo_mode = true;
        opts.force_software = true;
        opts.builtin_font = true;
    }
    return opts;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Bench3dApp::Options opts = parse_cli(argc, argv);
        const bool is_smoke = !opts.smoke_out.empty();

        if (!SDL_Init(SDL_INIT_VIDEO)) {
            throw std::runtime_error(SDL_GetError());
        }

        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        const SDL_WindowFlags win_flags = is_smoke
            ? (SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN)
            : (SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);

        SDL_Window* window = SDL_CreateWindow(
            "Virtual ZedBoard Lab — 3D Hardware Workbench",
            1440, 900, win_flags);
        if (window == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        if (!is_smoke) {
            SDL_SetWindowMinimumSize(window, 960, 620);
        }

        SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
        if (gl_ctx == nullptr) {
            SDL_DestroyWindow(window);
            throw std::runtime_error(SDL_GetError());
        }
        if (!SDL_GL_MakeCurrent(window, gl_ctx)) {
            SDL_GL_DestroyContext(gl_ctx);
            SDL_DestroyWindow(window);
            throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SetSwapInterval(is_smoke ? 0 : 1);

        float dpi_scale = SDL_GetWindowDisplayScale(window);
        if (dpi_scale <= 0.0f) {
            dpi_scale = 1.0f;
        }

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImFont* mono_font = nullptr;
        load_workbench_fonts(dpi_scale, opts.builtin_font, mono_font);
        apply_workbench_theme(dpi_scale);

        if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_ctx) ||
            !ImGui_ImplOpenGL3_Init("#version 330 core")) {
            ImGui::DestroyContext();
            SDL_GL_DestroyContext(gl_ctx);
            SDL_DestroyWindow(window);
            throw std::runtime_error("ImGui OpenGL3/SDL3 initialization failed");
        }

        Bench3dApp app(opts);
        app.set_mono_font(mono_font);
        app.init_gl();

        bool running = true;
        uint64_t frame_idx = 0u;
        uint64_t prev_ticks_ns = SDL_GetTicksNS();

        while (running) {
            const uint64_t frame_start_ns = SDL_GetTicksNS();
            const float dt_s = std::clamp(
                static_cast<float>(frame_start_ns - prev_ticks_ns) * 1e-9f,
                1e-4f, 0.1f);
            prev_ticks_ns = frame_start_ns;

            SDL_Event ev{};
            while (SDL_PollEvent(&ev)) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
                app.handle_sdl_event(ev);
                if (ev.type == SDL_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                           ev.window.windowID == SDL_GetWindowID(window)) {
                    running = false;
                }
            }

            app.tick(dt_s);

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();

            const bool sync_bake = is_smoke && (frame_idx == 2u);
            app.render_frame(window, dt_s, sync_bake);

            ImGui::Render();
            int win_w = 0;
            int win_h = 0;
            SDL_GetWindowSizeInPixels(window, &win_w, &win_h);
            GlRenderer::clear_default_framebuffer(
                static_cast<uint32_t>(std::max(1, win_w)),
                static_cast<uint32_t>(std::max(1, win_h)));
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            if (!is_smoke) {
                if (!SDL_GL_SwapWindow(window)) {
                    throw std::runtime_error(SDL_GetError());
                }
            }

            ++frame_idx;
            if (is_smoke && frame_idx >= 3u) {
                if (!app.write_smoke_artifacts(opts.smoke_out)) {
                    throw std::runtime_error("Failed to write --smoke-out verification artifacts");
                }
                running = false;
            }

            if (!is_smoke) {
                const uint64_t elapsed_ns = SDL_GetTicksNS() - frame_start_ns;
                if (elapsed_ns < 16'000'000ULL) {
                    SDL_DelayNS(16'000'000ULL - elapsed_ns);
                }
            }
        }

        app.shutdown_gl();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(gl_ctx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-bench-3d: " << e.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
