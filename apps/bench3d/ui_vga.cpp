#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/png_writer.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>

namespace vzlab::bench3d_app {

using namespace vzlab::bench::d3d;

namespace {

// One calm header status line: a 6 pt semantic dot + text (no chip). "● Demo signal ·
// 640×480 @ 60 Hz", "● Live · 800×600 @ 72 Hz", "● No signal" (fault while SW8 is off).
struct VgaHeadline {
    std::string text;
    ColorRgba dot;
};

std::string vga_mode_text(const ipc::VgaFrameInfo& info, bool has_frame) {
    if (!has_frame || info.width == 0u || info.height == 0u) {
        return {};
    }
    char buf[64];
    const ipc::VgaModeSpec* mode = ipc::find_vga_mode(info.timing_id);
    unsigned hz = 0u;
    if (mode != nullptr && info.cpp_q8 > 0u) {
        // pixel clock (Hz) / (h_total * v_total), pixel clock = 100 MHz * 256 / cpp_q8.
        const double pclk = 100.0e6 * 256.0 / static_cast<double>(info.cpp_q8);
        hz = static_cast<unsigned>(std::lround(pclk / (static_cast<double>(mode->h_total()) * mode->v_total())));
    }
    if (hz > 0u) {
        std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u @ %u Hz", static_cast<unsigned>(info.width),
                      static_cast<unsigned>(info.height), hz);
    } else {
        std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u", static_cast<unsigned>(info.width), static_cast<unsigned>(info.height));
    }
    return buf;
}

VgaHeadline describe_vga_headline(
    bool demo_mode,
    bool vga_attached,
    uint32_t source,
    uint32_t signal,
    const ipc::VgaFrameInfo& info,
    bool has_frame,
    const ThemeTokens& t,
    bool powered) {
    static constexpr const char* kDot = " \xC2\xB7 ";
    if (!powered) {
        return {"No signal", t.fault}; // SW8 off: the monitor loses its input
    }
    if (demo_mode) {
        const std::string mode = vga_mode_text(info, has_frame);
        return {"Demo signal" + (mode.empty() ? std::string(kDot) + "640\xC3\x97" "480 @ 60 Hz" : std::string(kDot) + mode), t.live};
    }
    if (!vga_attached) {
        return {"No VGA channel", t.text_tertiary};
    }
    const auto src = static_cast<ipc::VgaSource>(source);
    if (src == ipc::VgaSource::NoVgaPorts) {
        return {"No VGA ports", t.text_tertiary};
    }
    if (src == ipc::VgaSource::Retired || src == ipc::VgaSource::Unbound) {
        return {"No signal", t.text_tertiary};
    }
    const auto sig = static_cast<ipc::VgaSignal>(signal);
    if (sig == ipc::VgaSignal::OutOfRange) {
        return {"Out of range", t.fault};
    }
    if (has_frame && (info.flags & ipc::kVgaFramePartial) != 0u && info.height > 0u) {
        const uint32_t pct = std::min<uint32_t>(99u, (info.rows_valid * 100u) / std::max<uint32_t>(1u, info.height));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Scanning %u%%", static_cast<unsigned>(pct));
        return {buf, t.warn};
    }
    if (sig == ipc::VgaSignal::Locked && has_frame && (info.flags & ipc::kVgaFrameComplete) != 0u) {
        const std::string mode = vga_mode_text(info, has_frame);
        return {mode.empty() ? std::string("Live") : "Live" + std::string(kDot) + mode, t.live};
    }
    if (sig == ipc::VgaSignal::HsyncOnly || sig == ipc::VgaSignal::Locking) {
        return {"Syncing", t.warn};
    }
    return {"No signal", t.text_tertiary};
}

const char* vga_pclk_label(char* buf, std::size_t n, uint32_t cpp_q8) {
    const double pclk_mhz = (cpp_q8 > 0u) ? (100.0 * 256.0 / static_cast<double>(cpp_q8)) : 0.0;
    std::snprintf(buf, n, "%.1f MHz", pclk_mhz);
    return buf;
}

} // namespace

void Bench3dApp::draw_vga_monitor(const WorkbenchRects& rects, float win_w, float win_h) {
    if (!layout_.vga_popped_out && rects.side_stage.w > 0.0f && rects.side_stage.h > 0.0f) {
        draw_vga_docked(rects.side_stage);
    } else {
        draw_vga_floating(rects.safe_viewport, win_w, win_h);
    }
}

std::string Bench3dApp::vga_footer_text(bool vga_conn) const {
    if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
        const ipc::VgaModeSpec* mode = ipc::find_vga_mode(vga_.info.timing_id);
        const char* mode_name = (mode != nullptr) ? mode->name : "Custom Raw";
        const char hs_pol = ((vga_.info.flags & ipc::kVgaFrameHsyncPositive) != 0u) ? '+' : '-';
        const char vs_pol = ((vga_.info.flags & ipc::kVgaFrameVsyncPositive) != 0u) ? '+' : '-';
        char pclk[24];
        char ln_buf[40] = "";
        if (vga_.info.rows_valid < vga_.info.height) {
            std::snprintf(
                ln_buf, sizeof(ln_buf), " (%u/%u ln)",
                static_cast<unsigned>(vga_.info.rows_valid), static_cast<unsigned>(vga_.info.height));
        }
        char fps_buf[32] = "";
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) {
            std::snprintf(fps_buf, sizeof(fps_buf), " \xC2\xB7 %.1f fps", vga_.fps_ema);
        }
        char buf[224];
        std::snprintf(
            buf, sizeof(buf),
            "%s \xC2\xB7 %ux%u%s \xC2\xB7 HS%c VS%c \xC2\xB7 %s \xC2\xB7 f#%llu%s",
            mode_name,
            static_cast<unsigned>(vga_.info.width),
            static_cast<unsigned>(vga_.info.height),
            ln_buf, hs_pol, vs_pol,
            vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8),
            static_cast<unsigned long long>(vga_.info.frame_seq),
            fps_buf);
        return buf;
    }
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    if (!opts_.demo_mode && !client_) {
        return "12-bit RGB444 \xC2\xB7 Disconnected";
    }
    if (!opts_.demo_mode && !vga_conn) {
        return "12-bit RGB444 \xC2\xB7 Channel unavailable";
    }
    if (src == ipc::VgaSource::NoVgaPorts) {
        return "12-bit RGB444 \xC2\xB7 No vga_* ports in model";
    }
    if (src == ipc::VgaSource::Retired) {
        return "12-bit RGB444 \xC2\xB7 Session retired";
    }
    return "12-bit RGB444 \xC2\xB7 Waiting for frame";
}

// Ghost Save icon: disabled without a frame; "Save last frame #N" when the monitor has no live
// signal (SW8 off / signal lost) but still holds the last frame.
void Bench3dApp::draw_vga_save_button(const char* id, float size_logical) {
    const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
    const bool vga_conn = (client_ && client_->vga_attached());
    const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);
    const bool live_signal = board_power_on_ &&
        (opts_.demo_mode || (vga_conn && static_cast<ipc::VgaSource>(vga_.source) == ipc::VgaSource::Live &&
                             (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));
    std::string tip = "Save PNG \xC2\xB7 no frame yet";
    if (can_save) {
        char buf[96];
        if (live_signal) {
            std::snprintf(buf, sizeof(buf), "Save PNG \xC2\xB7 frame #%llu at native resolution",
                          static_cast<unsigned long long>(vga_.info.frame_seq));
        } else {
            std::snprintf(buf, sizeof(buf), "Save last frame #%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
        }
        tip = buf;
    }
    if (ui::ghost_icon_button(ui_ctx_, id, ui::IconId::Save, tip.c_str(), nullptr, size_logical, false, !can_save)) {
        save_vga_png();
    }
}

void Bench3dApp::save_vga_png() {
    if (!(vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u)) {
        return;
    }
    const auto dir = ensure_private_screenshot_dir();
    if (!dir.has_value()) {
        show_toast("VGA PNG export failed (private cache directory unavailable)", true);
        return;
    }
    const std::time_t now_t = std::time(nullptr);
    std::tm local_tm{};
    localtime_r(&now_t, &local_tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);
    std::filesystem::path saved_path;
    std::string err;
    if (write_png_rgba_unique(
            *dir,
            std::string("vga_") + stamp,
            vga_.info.width,
            vga_.info.height,
            vga_.rgba.data(),
            saved_path,
            err,
            false,
            100)) {
        show_toast("Saved " + saved_path.filename().string());
    } else {
        show_toast("Failed to save VGA PNG: " + err, true);
    }
}

// Borderless one-row toolbar: Fit / Integer (2×) · Crisp / Smooth · 4:3 / Square. Text
// choices (the active one gets the tonal `selected` fill), `·` separators, no frames. Wraps onto
// extra rows when narrow; leaves the cursor below the strip.
void Bench3dApp::draw_vga_controls_row(float content_w, bool raw_raster, bool can_save) {
    (void)can_save; // Save lives in the header icon cluster
    const ThemeTokens& t = *ui_ctx_.theme;
    constexpr float kCtrlH = 28.0f;
    const float h = ui_ctx_.px(kCtrlH);
    const float gap = ui_ctx_.px(2.0f);
    const float group_gap = ui_ctx_.px(6.0f);

    // Integer factor that would apply right now (the screen is measured by draw_vga_screen).
    const bool have_frame = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
    const bool screen_known = vga_last_screen_w_ > 0.0f && vga_last_screen_h_ > 0.0f;
    int k = 0;
    if (have_frame && screen_known) {
        const int kx = static_cast<int>(std::floor(vga_last_screen_w_ / static_cast<float>(vga_.info.width)));
        const int ky = static_cast<int>(std::floor(vga_last_screen_h_ / static_cast<float>(vga_.info.height)));
        k = std::max(0, std::min(kx, ky));
    }
    const bool integer_fits = !have_frame || !screen_known || k >= 1;
    char int_lbl[32];
    if (have_frame && screen_known && k >= 1) {
        std::snprintf(int_lbl, sizeof(int_lbl), "Integer (%d\xC3\x97)", k);
    } else {
        std::snprintf(int_lbl, sizeof(int_lbl), "Integer");
    }

    struct Choice {
        const char* id;
        const char* label;
        const char* tip;
        bool active;
        bool disabled;
        int action; // 0 fit, 1 integer, 2 crisp, 3 smooth, 4 aspect 4:3, 5 square
    };
    const bool scale_int = vga_.integer_scale && integer_fits;
    const std::array<std::array<Choice, 2>, 3> groups{{
        {{{"##VgaFit", "Fit", "Scale the frame to fit the screen", !scale_int, false, 0},
          {"##VgaInt", int_lbl,
           integer_fits ? "Integer pixel scaling (whole multiples of the native frame)"
                        : "The screen is smaller than the native frame \xE2\x80\x94 showing Fit",
           scale_int, !integer_fits, 1}}},
        {{{"##VgaCrisp", "Crisp", "Nearest-neighbour sampling (pixel-exact)", !vga_.linear, false, 2},
          {"##VgaSmooth", "Smooth", "Bilinear sampling", vga_.linear, false, 3}}},
        {{{"##VgaAsp43", "4:3", raw_raster ? "4:3 CRT aspect for custom raw raster" : "Aspect applies to custom raw raster modes",
           vga_.aspect_4x3, !raw_raster, 4},
          {"##VgaAspSq", "Square", raw_raster ? "Square pixels for custom raw raster" : "Aspect applies to custom raw raster modes",
           !vga_.aspect_4x3, !raw_raster, 5}}},
    }};

    const ImVec2 start = ImGui::GetCursorScreenPos();
    // Ghost buttons carry 12 pt of inner padding: pull the strip left by that much so the first
    // label's text (Fit) shares its left edge with the SIGNAL column below.
    const float strip_x0 = start.x - ui_ctx_.px(12.0f);
    float x = strip_x0;
    float y = start.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushFont(ui_ctx_.font_sans, ui_ctx_.font_px(13));
    const float sep_w = ImGui::CalcTextSize("\xC2\xB7").x + group_gap * 2.0f;
    ImGui::PopFont();
    for (std::size_t g = 0; g < groups.size(); ++g) {
        float gw = 0.0f;
        for (const Choice& c : groups[g]) {
            gw += ui::ghost_button_width(ui_ctx_, std::nullopt, c.label, 0.0f) + gap;
        }
        if (g > 0u && x + sep_w + gw > start.x + content_w + 0.5f) {
            x = strip_x0;
            y += h + ui_ctx_.px(4.0f);
        } else if (g > 0u) {
            ImGui::PushFont(ui_ctx_.font_sans, ui_ctx_.font_px(13));
            const ImVec2 ds = ImGui::CalcTextSize("\xC2\xB7");
            dl->AddText(ImVec2(ui_ctx_.snap(x + group_gap), ui_ctx_.snap(y + (h - ds.y) * 0.5f)), ui::to_imu32(t.text_tertiary),
                        "\xC2\xB7");
            ImGui::PopFont();
            x += sep_w;
        }
        for (const Choice& c : groups[g]) {
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            const float w = ui::ghost_button_width(ui_ctx_, std::nullopt, c.label, 0.0f);
            if (ui::ghost_button(ui_ctx_, c.id, std::nullopt, c.label, c.tip, nullptr, kCtrlH, 0.0f,
                                 c.active ? ui::GhostTone::Selected : ui::GhostTone::Ghost, c.disabled) &&
                !c.active) {
                switch (c.action) {
                case 0: vga_.integer_scale = false; break;
                case 1: vga_.integer_scale = true; break;
                case 2: vga_.linear = false; vga_.tex_dirty = true; break;
                case 3: vga_.linear = true; vga_.tex_dirty = true; break;
                case 4: vga_.aspect_4x3 = true; break;
                case 5: vga_.aspect_4x3 = false; break;
                default: break;
                }
                external_dirty_ = true;
            }
            x += w + gap;
        }
    }

    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(ImVec2(content_w, (y + h) - start.y));
}

// Bezel + black screen + "J10 · DE-15" lip. The frame is fitted (or integer-scaled) inside the
// screen and is never cropped.
void Bench3dApp::draw_vga_screen(const ImVec2& bezel_p0, const ImVec2& bezel_p1, bool raw_raster) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Recessed well bezel: one flat `well` fill, 12 pt padding, radius 8, no stroke.
    const float bezel_r = ui_ctx_.px(8.0f);
    ui::crisp_frame(dl, ui_ctx_, bezel_p0, bezel_p1, ui::to_imu32(t.well), IM_COL32(0, 0, 0, 0), bezel_r);

    const float bezel_pad = ui_ctx_.px(12.0f);
    const float lip_h = ui_ctx_.px(20.0f);
    const ImVec2 scr_p0(bezel_p0.x + bezel_pad, bezel_p0.y + bezel_pad);
    const ImVec2 scr_p1(
        std::max(scr_p0.x + 1.0f, bezel_p1.x - bezel_pad),
        std::max(scr_p0.y + 1.0f, bezel_p1.y - lip_h));
    dl->AddRectFilled(scr_p0, scr_p1, IM_COL32(0, 0, 0, 255), ui_ctx_.px(3.0f));

    ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(11));
    const char* silk = "J10 \xC2\xB7 DE-15";
    const ImVec2 silk_sz = ImGui::CalcTextSize(silk);
    dl->AddText(
        ImVec2(std::round((bezel_p0.x + bezel_p1.x - silk_sz.x) * 0.5f), std::round(scr_p1.y + (lip_h - silk_sz.y) * 0.5f)),
        ui::to_imu32(t.text_tertiary),
        silk);
    ImGui::PopFont();

    const bool vga_conn = (client_ && client_->vga_attached());
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);
    const bool show_active_image = board_power_on_ && vga_.has_frame &&
        vga_.info.width > 0u &&
        vga_.info.height > 0u &&
        renderer_.vga_texture_id() != 0u &&
        (opts_.demo_mode ||
         (vga_conn && src == ipc::VgaSource::Live &&
          (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));

    vga_last_screen_w_ = scr_p1.x - scr_p0.x;
    vga_last_screen_h_ = scr_p1.y - scr_p0.y;
    if (show_active_image) {
        const float scr_w = scr_p1.x - scr_p0.x;
        const float scr_h = scr_p1.y - scr_p0.y;
        const float src_aspect = (raw_raster && !vga_.aspect_4x3)
            ? (static_cast<float>(vga_.info.width) / static_cast<float>(vga_.info.height))
            : (4.0f / 3.0f);
        float disp_w = scr_w;
        float disp_h = scr_h;
        bool used_integer = false;
        if (vga_.integer_scale) {
            const uint32_t kx = static_cast<uint32_t>(std::max(0.0f, std::floor(scr_w / static_cast<float>(vga_.info.width))));
            const uint32_t ky = static_cast<uint32_t>(std::max(0.0f, std::floor(scr_h / static_cast<float>(vga_.info.height))));
            const uint32_t k = std::min(kx, ky);
            if (k >= 1u) {
                disp_w = static_cast<float>(vga_.info.width * k);
                disp_h = static_cast<float>(vga_.info.height * k);
                used_integer = true;
            }
        }
        if (!used_integer) {
            if (scr_w / scr_h > src_aspect) {
                disp_h = scr_h;
                disp_w = disp_h * src_aspect;
            } else {
                disp_w = scr_w;
                disp_h = disp_w / src_aspect;
            }
        }
        const float iw = std::clamp(ui_ctx_.snap(disp_w), 1.0f, scr_w);
        const float ih = std::clamp(ui_ctx_.snap(disp_h), 1.0f, scr_h);
        const float ix = ui_ctx_.snap(scr_p0.x + (scr_w - iw) * 0.5f);
        const float iy = ui_ctx_.snap(scr_p0.y + (scr_h - ih) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(ix, iy));
        ImGui::Image(
            static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.vga_texture_id())),
            ImVec2(iw, ih),
            ImVec2(0.0f, 0.0f),
            ImVec2(1.0f, 1.0f));
        return;
    }

    const char* heading = "No Signal";
    const char* subline = "Drive vga_hs / vga_vs / vga_r / vga_g / vga_b on J10";
    if (!opts_.demo_mode && !client_) {
        heading = "Disconnected";
        subline = "Waiting for live simulation session";
    } else if (!opts_.demo_mode && !vga_conn) {
        heading = "VGA Channel Unavailable";
        subline = "Supervisor did not expose VGA monitor SHM";
    } else if (src == ipc::VgaSource::NoVgaPorts) {
        heading = "No VGA Ports";
        subline = "Active bitstream has no vga_* ports on J10";
    } else if (src == ipc::VgaSource::Retired) {
        heading = "Session Retired";
        subline = "Worker exited or restarted";
    } else if (src == ipc::VgaSource::Unbound) {
        heading = "Binding VGA...";
        subline = "Waiting for worker VGA source";
    } else if (sig == ipc::VgaSignal::OutOfRange) {
        heading = "Out of Range";
        subline = "Timing exceeds 1024x768 monitor envelope";
    } else if (sig == ipc::VgaSignal::HsyncOnly) {
        heading = "Syncing...";
        subline = "HSYNC detected; waiting for VSYNC lock";
    } else if (sig == ipc::VgaSignal::Locking) {
        heading = "Locking...";
        subline = "Capturing initial frame";
    }

    const float cx = (scr_p0.x + scr_p1.x) * 0.5f;
    const float cy = (scr_p0.y + scr_p1.y) * 0.5f;
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(15));
    const ImVec2 h_sz = ImGui::CalcTextSize(heading);
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    const ImVec2 s_sz = ImGui::CalcTextSize(subline);
    ImGui::PopFont();
    const float gap_txt = ui_ctx_.px(6.0f);
    const float top_txt_y = cy - (h_sz.y + gap_txt + s_sz.y) * 0.5f;
    dl->PushClipRect(scr_p0, scr_p1, true);
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(15));
    dl->AddText(ImVec2(std::round(cx - h_sz.x * 0.5f), std::round(top_txt_y)), IM_COL32(230, 233, 237, 255), heading);
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    dl->AddText(
        ImVec2(std::round(cx - s_sz.x * 0.5f), std::round(top_txt_y + h_sz.y + gap_txt)), IM_COL32(182, 188, 197, 255), subline);
    ImGui::PopFont();
    dl->PopClipRect();
}

// Key/value telemetry card under the docked screen.
void Bench3dApp::draw_vga_telemetry_card(const ImVec2& p0, float w, float max_h, bool vga_conn) {
    const ThemeTokens& t = *ui_ctx_.theme;
    std::array<std::pair<const char*, std::string>, 7> rows{};
    std::size_t n = 0;
    char buf[96];
    const char* source = "Live RTL";
    if (opts_.demo_mode) {
        source = "Demo \xC2\xB7 SMPTE test pattern";
    } else if (!client_) {
        source = "Disconnected";
    } else if (!vga_conn) {
        source = "Channel unavailable";
    }
    rows[n++] = {"Source", source};
    if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
        const ipc::VgaModeSpec* mode = ipc::find_vga_mode(vga_.info.timing_id);
        rows[n++] = {"Mode", (mode != nullptr) ? mode->name : "Custom raw raster"};
        if (vga_.info.rows_valid < vga_.info.height) {
            std::snprintf(
                buf, sizeof(buf), "%u \xC3\x97 %u (%u/%u lines)", static_cast<unsigned>(vga_.info.width),
                static_cast<unsigned>(vga_.info.height), static_cast<unsigned>(vga_.info.rows_valid),
                static_cast<unsigned>(vga_.info.height));
        } else {
            std::snprintf(
                buf, sizeof(buf), "%u \xC3\x97 %u", static_cast<unsigned>(vga_.info.width),
                static_cast<unsigned>(vga_.info.height));
        }
        rows[n++] = {"Raster", buf};
        char pclk[24];
        rows[n++] = {"Pixel clock", vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8)};
        std::snprintf(
            buf, sizeof(buf), "HS%c  VS%c",
            ((vga_.info.flags & ipc::kVgaFrameHsyncPositive) != 0u) ? '+' : '-',
            ((vga_.info.flags & ipc::kVgaFrameVsyncPositive) != 0u) ? '+' : '-');
        rows[n++] = {"Sync", buf};
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) {
            std::snprintf(
                buf, sizeof(buf), "#%llu \xC2\xB7 %.1f fps", static_cast<unsigned long long>(vga_.info.frame_seq), vga_.fps_ema);
        } else {
            std::snprintf(buf, sizeof(buf), "#%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
        }
        rows[n++] = {"Frame", buf};
    } else {
        rows[n++] = {"Signal", vga_footer_text(vga_conn)};
    }
    rows[n++] = {"Colour", "12-bit RGB444 \xC2\xB7 nearest-neighbour"};
    if (vga_.linear) {
        rows[n - 1].second = "12-bit RGB444 \xC2\xB7 bilinear";
    }

    // Unframed two-column telemetry under a tracked 11 pt "SIGNAL" caps label.
    const float title_h = ui_ctx_.px(24.0f);
    const float row_h = ui_ctx_.px(22.0f);
    // Rows are in priority order: drop the tail (colour, frame, ...) before giving up the table.
    const float rows_fit = std::floor((max_h - title_h) / row_h);
    if (rows_fit >= 3.0f) {
        n = std::min(n, static_cast<std::size_t>(rows_fit));
    }
    const float block_h = title_h + row_h * static_cast<float>(n);
    if (rows_fit < 3.0f || block_h > max_h) {
        // Not enough room for the table: a single wrapped telemetry line instead.
        ImGui::SetCursorScreenPos(p0);
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w); // window-local wrap position
        ImGui::TextUnformatted(vga_footer_text(vga_conn).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_label_px(11));
        ui::draw_tracked_text(dl, ui_ctx_, ImVec2(p0.x, p0.y + ui_ctx_.px(4.0f)), ui::to_imu32(t.text_tertiary), "SIGNAL",
                              ui_ctx_.px(0.6f));
        ImGui::PopFont();
    }
    const float key_w = ui_ctx_.px(92.0f);
    float y = p0.y + title_h;
    for (std::size_t i = 0; i < n; ++i) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const float ky = y + (row_h - ImGui::GetTextLineHeight()) * 0.5f;
        dl->AddText(ImVec2(ui_ctx_.snap(p0.x), ui_ctx_.snap(ky)), ui::to_imu32(t.text_tertiary), rows[i].first);
        ImGui::PopFont();
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        const float vy = y + (row_h - ImGui::GetTextLineHeight()) * 0.5f;
        dl->PushClipRect(ImVec2(p0.x + key_w, y), ImVec2(p0.x + w, y + row_h), true);
        dl->AddText(ImVec2(ui_ctx_.snap(p0.x + key_w), ui_ctx_.snap(vy)), ui::to_imu32(t.text_primary), rows[i].second.c_str());
        dl->PopClipRect();
        ImGui::PopFont();
        y += row_h;
    }
    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(w, block_h));
}

void Bench3dApp::draw_vga_docked(const Rect& stage) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(stage.x, stage.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(stage.w, stage.h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome, 1.0f));
    const bool visible = ImGui::Begin(
        "##VgaMonitorDocked", nullptr,
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    if (visible) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // Hairline separating the stage from the board viewport.
        ui::crisp_vline(dl, ui_ctx_, ui_ctx_.snap(stage.x), stage.y, stage.y + stage.h, ui::to_imu32(t.hairline));

        const bool vga_conn = (client_ && client_->vga_attached());
        const VgaHeadline head = describe_vga_headline(
            opts_.demo_mode, vga_conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
        const float inset = ui_ctx_.px(14.0f);
        const float edge = ui_ctx_.px(6.0f);
        const float header_h = ui_ctx_.px(44.0f);
        const float mid_y = stage.y + header_h * 0.5f;

        // ---- Header: "VGA · J10   ● Demo signal · 640×480 @ 60 Hz" ... Save  Pop out  Close ----
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
        const char* title = "VGA \xC2\xB7 J10";
        const ImVec2 title_sz = ImGui::CalcTextSize(title);
        dl->AddText(ImVec2(ui_ctx_.snap(stage.x + inset), ui_ctx_.snap(mid_y - title_sz.y * 0.5f)), ui::to_imu32(t.text_primary), title);
        ImGui::PopFont();
        const float icon_sz = 28.0f;
        const float icon_gap = ui_ctx_.px(4.0f);
        const float icons_w = ui_ctx_.px(icon_sz) * 3.0f + icon_gap * 2.0f;
        const float icons_x = stage.x + stage.w - inset + ui_ctx_.px(4.0f) - icons_w;
        const float status_x = stage.x + inset + title_sz.x + ui_ctx_.px(16.0f);
        {
            const float dot_slot = ui_ctx_.px(12.0f);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 st_sz = ImGui::CalcTextSize(head.text.c_str());
            const float avail = icons_x - ui_ctx_.px(8.0f) - status_x;
            if (avail > dot_slot + ui_ctx_.px(24.0f)) {
                dl->AddCircleFilled(ui_ctx_.snap(ImVec2(status_x + ui_ctx_.px(3.0f), mid_y)), ui_ctx_.px(3.0f),
                                    ui::to_imu32(head.dot), 12);
                dl->PushClipRect(ImVec2(status_x, stage.y), ImVec2(status_x + avail, stage.y + header_h), true);
                dl->AddText(ImVec2(ui_ctx_.snap(status_x + dot_slot), ui_ctx_.snap(mid_y - st_sz.y * 0.5f)),
                            ui::to_imu32(t.text_secondary), head.text.c_str());
                dl->PopClipRect();
            }
            ImGui::PopFont();
        }
        float ix = icons_x;
        const float icon_y = std::round(mid_y - ui_ctx_.px(icon_sz) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(ix, icon_y));
        draw_vga_save_button("##VgaSavePng", icon_sz);
        ix += ui_ctx_.px(icon_sz) + icon_gap;
        ImGui::SetCursorScreenPos(ImVec2(ix, icon_y));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaPopOut", ui::IconId::PopOut,
                                  "Pop out \xC2\xB7 float the monitor over the board", nullptr, icon_sz)) {
            layout_.vga_popped_out = true;
            set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
            vga_.open = true;
            external_dirty_ = true;
        }
        ix += ui_ctx_.px(icon_sz) + icon_gap;
        ImGui::SetCursorScreenPos(ImVec2(ix, icon_y));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaDockClose", ui::IconId::Close, "Close the VGA monitor (back to Bench)",
                                  nullptr, icon_sz)) {
            close_vga_monitor();
        }

        // ---- Controls strip ----
        const float content_w = std::max(ui_ctx_.px(120.0f), stage.w - inset * 2.0f);
        ImGui::SetCursorScreenPos(ImVec2(stage.x + inset - ui_ctx_.px(4.0f), stage.y + header_h));
        const bool raw_raster = vga_.has_frame && ((vga_.info.flags & ipc::kVgaFrameRawRaster) != 0u);
        const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
        draw_vga_controls_row(content_w, raw_raster, can_save);
        const float strip_bottom = ImGui::GetItemRectMax().y;

        // ---- 4:3 screen sized to the stage width (bezel never crops the frame) ----
        const float bezel_x0 = stage.x + inset;
        const float bezel_w = std::max(ui_ctx_.px(80.0f), stage.w - inset * 2.0f);
        const float bezel_pad = ui_ctx_.px(12.0f);
        const float lip_h = ui_ctx_.px(20.0f);
        const float bezel_y0 = strip_bottom + ui_ctx_.px(8.0f);
        const float stage_bottom = stage.y + stage.h - edge;
        const float screen_w = bezel_w - bezel_pad * 2.0f;
        const float max_screen_h = std::max(ui_ctx_.px(60.0f), stage_bottom - bezel_y0 - bezel_pad - lip_h - ui_ctx_.px(40.0f));
        const float screen_h = std::min(std::round(screen_w * 0.75f), max_screen_h);
        const ImVec2 bezel_p0(bezel_x0, bezel_y0);
        const ImVec2 bezel_p1(bezel_x0 + bezel_w, bezel_y0 + bezel_pad + screen_h + lip_h);
        draw_vga_screen(bezel_p0, bezel_p1, raw_raster);

        // ---- Unframed telemetry ----
        const ImVec2 card_p0(stage.x + inset, bezel_p1.y + ui_ctx_.px(16.0f));
        draw_vga_telemetry_card(card_p0, content_w, stage_bottom - card_p0.y, vga_conn);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void Bench3dApp::draw_vga_floating(const Rect& safe_r, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(10.0f);
    const float dock_clear = ui_ctx_.px(64.0f); // keep the bottom-left Camera Dock reachable
    const Rect bounds = (safe_r.w > ui_ctx_.px(64.0f) && safe_r.h > ui_ctx_.px(64.0f))
        ? safe_r
        : Rect{0.0f, 0.0f, std::max(1.0f, win_w), std::max(1.0f, win_h)};

    const float avail_w = std::max(ui_ctx_.px(160.0f), bounds.w - pad * 2.0f);
    const float avail_h = std::max(ui_ctx_.px(140.0f), bounds.h - pad * 2.0f);
    const float min_w = std::min(ui_ctx_.px(320.0f), avail_w);
    const float min_h = std::min(ui_ctx_.px(260.0f), avail_h);
    const float avail_default_h = std::max(min_h, std::min(avail_h, bounds.h - pad - dock_clear));
    const float def_w = std::clamp(ui_ctx_.px(536.0f), min_w, avail_w);
    const float def_h = std::clamp(ui_ctx_.px(488.0f), min_h, avail_default_h);

    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, min_h), ImVec2(avail_w, avail_h));
    ImGui::SetNextWindowSize(ImVec2(def_w, def_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2(std::round(bounds.x + bounds.w - def_w - pad), std::round(bounds.y + pad)),
        ImGuiCond_FirstUseEver);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(10.0f), ui_ctx_.px(8.0f)));
    // Floating surface: `raised` with the 1 px floating-edge hairline (its only stroke).
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.raised, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.hairline_float));

    bool keep_open = true;
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
    const bool visible = ImGui::Begin(
        "VGA \xC2\xB7 J10##VgaMonitorFloat",
        &keep_open,
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopFont();

    if (visible) {
        ImVec2 cur_pos = ImGui::GetWindowPos();
        ImVec2 cur_sz = ImGui::GetWindowSize();
        const ImVec2 clamped_sz(std::clamp(cur_sz.x, min_w, avail_w), std::clamp(cur_sz.y, min_h, avail_h));
        if (std::abs(clamped_sz.x - cur_sz.x) > 0.5f || std::abs(clamped_sz.y - cur_sz.y) > 0.5f) {
            ImGui::SetWindowSize(clamped_sz);
            cur_sz = clamped_sz;
        }
        const float min_x = bounds.x + pad;
        const float min_y = bounds.y + pad;
        const float max_x = std::max(min_x, bounds.x + bounds.w - cur_sz.x - pad);
        const float max_y = std::max(min_y, bounds.y + bounds.h - cur_sz.y - pad);
        const ImVec2 clamped_pos(
            std::round(std::clamp(cur_pos.x, min_x, max_x)),
            std::round(std::clamp(cur_pos.y, min_y, max_y)));
        if (std::abs(clamped_pos.x - cur_pos.x) > 0.5f || std::abs(clamped_pos.y - cur_pos.y) > 0.5f) {
            ImGui::SetWindowPos(clamped_pos);
        }

        const bool vga_conn = (client_ && client_->vga_attached());
        const VgaHeadline head = describe_vga_headline(
            opts_.demo_mode, vga_conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
        const float content_w = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x);

        // Row 1: "● Demo signal · 640×480 @ 60 Hz" ... Save  Dock (ghost).
        const ImVec2 row0 = ImGui::GetCursorScreenPos();
        const float row_h = ui_ctx_.px(28.0f);
        const float dock_w = ui::ghost_button_width(ui_ctx_, std::nullopt, "Dock", 0.0f);
        const float save_x = row0.x + content_w - dock_w - ui_ctx_.px(4.0f) - ui_ctx_.px(28.0f);
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 st_sz = ImGui::CalcTextSize(head.text.c_str());
            const float my = row0.y + row_h * 0.5f;
            dl->AddCircleFilled(ui_ctx_.snap(ImVec2(row0.x + ui_ctx_.px(3.0f), my)), ui_ctx_.px(3.0f), ui::to_imu32(head.dot), 12);
            dl->PushClipRect(ImVec2(row0.x, row0.y), ImVec2(save_x - ui_ctx_.px(6.0f), row0.y + row_h), true);
            dl->AddText(ImVec2(ui_ctx_.snap(row0.x + ui_ctx_.px(12.0f)), ui_ctx_.snap(my - st_sz.y * 0.5f)),
                        ui::to_imu32(t.text_secondary), head.text.c_str());
            dl->PopClipRect();
            ImGui::PopFont();
        }
        ImGui::SetCursorScreenPos(ImVec2(save_x, row0.y));
        draw_vga_save_button("##VgaSavePngFloat", 28.0f);
        ImGui::SetCursorScreenPos(ImVec2(row0.x + content_w - dock_w, row0.y));
        if (ui::ghost_button(ui_ctx_, "##VgaDock", std::nullopt, "Dock",
                             "Dock the monitor beside the board (Video workspace, Ctrl+3)", nullptr, 28.0f, 0.0f)) {
            layout_.vga_popped_out = false;
            set_workspace_mode(WorkspaceMode::Video);
        }
        ImGui::SetCursorScreenPos(ImVec2(row0.x, row0.y + row_h + ui_ctx_.px(4.0f)));

        const bool raw_raster = vga_.has_frame && ((vga_.info.flags & ipc::kVgaFrameRawRaster) != 0u);
        const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
        draw_vga_controls_row(content_w, raw_raster, can_save);

        const std::string footer_text = vga_footer_text(vga_conn);
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        const float footer_line_h = ImGui::GetTextLineHeight();
        const float footer_wrapped_h = ImGui::CalcTextSize(footer_text.c_str(), nullptr, false, content_w).y;
        ImGui::PopFont();
        const float footer_reserve_h = ui_ctx_.px(3.0f) + ImGui::GetStyle().ItemSpacing.y + std::max(footer_line_h, footer_wrapped_h);

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
        const float avail_bezel_h = std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - footer_reserve_h);
        const ImVec2 bezel_p0 = ImGui::GetCursorScreenPos();
        const ImVec2 bezel_p1(bezel_p0.x + content_w, bezel_p0.y + avail_bezel_h);
        draw_vga_screen(bezel_p0, bezel_p1, raw_raster);

        ImGui::SetCursorScreenPos(ImVec2(bezel_p0.x, bezel_p1.y));
        ImGui::Dummy(ImVec2(content_w, ui_ctx_.px(3.0f)));
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::TextWrapped("%s", footer_text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    if (!keep_open) {
        close_vga_monitor();
    }
}

} // namespace vzlab::bench3d_app
